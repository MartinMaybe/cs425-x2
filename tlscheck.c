#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <errno.h>
#include <getopt.h>
#include <limits.h>
#include <netdb.h>
#include <openssl/bio.h>
#include <openssl/buffer.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_PORT "443"
#ifndef NI_MAXHOST
#define NI_MAXHOST 1025
#endif
#ifndef NI_MAXSERV
#define NI_MAXSERV 32
#endif

struct target {
    char *host;
    char *port;
};

struct samples {
    double *connect_ms;
    size_t connect_count;
    double *handshake_ms;
    size_t handshake_count;
};

static void
usage(FILE *stream, const char *program)
{
    fprintf(stream,
            "Usage: %s [-4 | -6] [-n trials] host[:port] ...\n"
            "  -4          use IPv4 only\n"
            "  -6          use IPv6 only\n"
            "  -n trials   repeat each connection (default: 1)\n"
            "IPv6 literals may be written as [address]:port.\n",
            program);
}

static int
parse_positive_int(const char *text, int *value)
{
    char *end = NULL;
    long parsed;

    errno = 0;
    parsed = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || parsed < 1 ||
        parsed > INT_MAX) {
        return -1;
    }
    *value = (int)parsed;
    return 0;
}

static int
valid_port(const char *port)
{
    char *end = NULL;
    long parsed;

    errno = 0;
    parsed = strtol(port, &end, 10);
    return errno == 0 && end != port && *end == '\0' && parsed >= 1 &&
           parsed <= 65535;
}

static int
parse_target(const char *text, struct target *target)
{
    const char *port = NULL;
    const char *host_start = text;
    size_t host_length;

    if (text[0] == '[') {
        const char *close = strchr(text + 1, ']');
        if (close == NULL || close == text + 1 ||
            (close[1] != '\0' && close[1] != ':')) {
            return -1;
        }
        host_start = text + 1;
        host_length = (size_t)(close - host_start);
        if (close[1] == ':') {
            port = close + 2;
        }
    } else {
        const char *first_colon = strchr(text, ':');
        const char *last_colon = strrchr(text, ':');
        if (first_colon != NULL && first_colon == last_colon) {
            host_length = (size_t)(first_colon - text);
            port = first_colon + 1;
        } else {
            host_length = strlen(text);
        }
    }

    if (host_start == text && port != NULL) {
        host_length = (size_t)(strchr(text, ':') - text);
    } else if (host_start == text && port == NULL) {
        host_length = strlen(text);
    }
    if (host_length == 0 || (port != NULL && !valid_port(port))) {
        return -1;
    }

    target->host = strndup(host_start, host_length);
    target->port = strdup(port == NULL ? DEFAULT_PORT : port);
    if (target->host == NULL || target->port == NULL) {
        free(target->host);
        free(target->port);
        return -2;
    }
    return 0;
}

static double
elapsed_ms(const struct timespec *start, const struct timespec *end)
{
    return (double)(end->tv_sec - start->tv_sec) * 1000.0 +
           (double)(end->tv_nsec - start->tv_nsec) / 1000000.0;
}

static int
numeric_endpoint(const struct sockaddr *address, socklen_t address_length,
                 char *host, size_t host_size, char *service,
                 size_t service_size)
{
    return getnameinfo(address, address_length, host, (socklen_t)host_size,
                       service, (socklen_t)service_size,
                       NI_NUMERICHOST | NI_NUMERICSERV);
}

static int
is_ip_address(const char *host)
{
    struct in_addr ipv4;
    struct in6_addr ipv6;

    return inet_pton(AF_INET, host, &ipv4) == 1 ||
           inet_pton(AF_INET6, host, &ipv6) == 1;
}

static X509 *
get_peer_certificate_ref(SSL *ssl)
{
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
    return SSL_get1_peer_certificate(ssl);
#else
    return SSL_get_peer_certificate(ssl);
#endif
}

static const char *
get_group_name(SSL *ssl, int group_id, char *buffer, size_t buffer_size)
{
    if (group_id == 0) {
        return NULL;
    }
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
    (void)buffer;
    (void)buffer_size;
    return SSL_group_to_name(ssl, group_id);
#else
    (void)ssl;
    snprintf(buffer, buffer_size, "0x%04x", group_id);
    return buffer;
#endif
}

static void
format_endpoint(const char *host, const char *port, char *endpoint,
                size_t endpoint_size)
{
    if (strchr(host, ':') != NULL) {
        snprintf(endpoint, endpoint_size, "[%s]:%s", host, port);
    } else {
        snprintf(endpoint, endpoint_size, "%s:%s", host, port);
    }
}

static int
compare_doubles(const void *left, const void *right)
{
    double a = *(const double *)left;
    double b = *(const double *)right;
    return (a > b) - (a < b);
}

static int
timing_stats(double *samples, size_t count, double *minimum, double *median)
{
    if (count == 0) {
        return 0;
    }
    qsort(samples, count, sizeof(*samples), compare_doubles);
    *minimum = samples[0];
    *median = count % 2 == 0
                  ? (samples[count / 2 - 1] + samples[count / 2]) / 2.0
                  : samples[count / 2];
    return 1;
}

static int
ascii_lower(unsigned char value)
{
    if (value >= 'A' && value <= 'Z') {
        return value - 'A' + 'a';
    }
    return value;
}

static int
dns_name_matches(const unsigned char *pattern, size_t pattern_length,
                 const char *host)
{
    size_t host_length = strlen(host);
    size_t i;

    if (pattern_length == host_length) {
        for (i = 0; i < host_length; i++) {
            if (ascii_lower(pattern[i]) !=
                ascii_lower((unsigned char)host[i])) {
                return 0;
            }
        }
        return 1;
    }

    if (pattern_length < 3 || pattern[0] != '*' || pattern[1] != '.' ||
        memchr(pattern + 2, '*', pattern_length - 2) != NULL) {
        return 0;
    }
    size_t suffix_length = pattern_length - 1;
    if (host_length <= suffix_length) {
        return 0;
    }
    size_t label_length = host_length - suffix_length;
    if (memchr(host, '.', label_length) != NULL) {
        return 0;
    }
    for (i = 0; i < suffix_length; i++) {
        if (ascii_lower((unsigned char)host[label_length + i]) !=
            ascii_lower(pattern[i + 1])) {
            return 0;
        }
    }
    return 1;
}

static STACK_OF(X509) *
get_server_chain(SSL *ssl)
{
    STACK_OF(X509) *sent_chain;
    const STACK_OF(X509) *peer_chain;
    X509 *leaf;
    int i;

    if (ssl == NULL) {
        return NULL;
    }
    leaf = get_peer_certificate_ref(ssl);
    if (leaf == NULL) {
        return NULL;
    }
    sent_chain = sk_X509_new_null();
    if (sent_chain == NULL) {
        X509_free(leaf);
        return NULL;
    }
    if (sk_X509_push(sent_chain, leaf) == 0) {
        X509_free(leaf);
        sk_X509_free(sent_chain);
        return NULL;
    }

    peer_chain = SSL_get_peer_cert_chain(ssl);
    for (i = 0; peer_chain != NULL && i < sk_X509_num(peer_chain); i++) {
        X509 *certificate = sk_X509_value(peer_chain, i);
        if (X509_cmp(certificate, leaf) == 0) {
            continue;
        }
        if (X509_up_ref(certificate) != 1) {
            sk_X509_pop_free(sent_chain, X509_free);
            return NULL;
        }
        if (sk_X509_push(sent_chain, certificate) == 0) {
            X509_free(certificate);
            sk_X509_pop_free(sent_chain, X509_free);
            return NULL;
        }
    }
    return sent_chain;
}

static char *
name_to_string(const X509_NAME *name)
{
    BIO *bio = BIO_new(BIO_s_mem());
    BUF_MEM *memory = NULL;
    char *result = NULL;

    if (bio != NULL) {
        int valid = 1;
        for (int i = 0; i < X509_NAME_entry_count(name); i++) {
            X509_NAME_ENTRY *entry = X509_NAME_get_entry(name, i);
            ASN1_OBJECT *object = X509_NAME_ENTRY_get_object(entry);
            int nid = OBJ_obj2nid(object);
            const char *field = nid == NID_undef ? NULL : OBJ_nid2sn(nid);
            char object_name[128];

            if (field == NULL) {
                OBJ_obj2txt(object_name, sizeof(object_name), object, 1);
                field = object_name;
            }
            if (BIO_printf(bio, "/%s=", field) <= 0 ||
                ASN1_STRING_print_ex(
                    bio, X509_NAME_ENTRY_get_data(entry),
                    ASN1_STRFLGS_ESC_2253 | ASN1_STRFLGS_UTF8_CONVERT) < 0) {
                valid = 0;
                break;
            }
        }
        if (valid) {
            BIO_get_mem_ptr(bio, &memory);
            if (memory != NULL) {
                result = strndup(memory->data, memory->length);
            }
        }
    }
    BIO_free(bio);
    return result;
}

static void
print_names(X509 *leaf)
{
    GENERAL_NAMES *names = X509_get_ext_d2i(
        leaf, NID_subject_alt_name, NULL, NULL);
    int printed = 0;

    printf("  names     ");
    for (int i = 0; names != NULL && i < sk_GENERAL_NAME_num(names); i++) {
        GENERAL_NAME *name = sk_GENERAL_NAME_value(names, i);
        if (name->type == GEN_DNS) {
            const unsigned char *value = ASN1_STRING_get0_data(name->d.dNSName);
            int length = ASN1_STRING_length(name->d.dNSName);
            if (printed++) {
                printf(", ");
            }
            if (length >= 0) {
                printf("%.*s", length, value);
            }
        }
    }
    if (printed == 0) {
        printf("(none)");
    }
    putchar('\n');
    GENERAL_NAMES_free(names);
}

static void
print_leaf_validity(X509 *leaf)
{
    int total_days, total_seconds, left_days, left_seconds;
    ASN1_TIME *now = ASN1_TIME_set(NULL, time(NULL));

    if (now == NULL ||
        ASN1_TIME_diff(&total_days, &total_seconds,
                       X509_get0_notBefore(leaf),
                       X509_get0_notAfter(leaf)) != 1 ||
        ASN1_TIME_diff(&left_days, &left_seconds, now,
                       X509_get0_notAfter(leaf)) != 1) {
        printf("  valid     unavailable\n");
        ASN1_TIME_free(now);
        return;
    }
    (void)total_seconds;
    (void)left_seconds;
    printf("  valid     %d days, %d left\n", total_days, left_days);
    ASN1_TIME_free(now);
}

static int
check_dates(const STACK_OF(X509) *chain, char *reason, size_t reason_size)
{
    ASN1_TIME *now = ASN1_TIME_set(NULL, time(NULL));
    if (now == NULL) {
        snprintf(reason, reason_size, "unable to read current time");
        return 0;
    }
    for (int i = 0; i < sk_X509_num(chain); i++) {
        X509 *certificate = sk_X509_value(chain, i);
        int starts = ASN1_TIME_compare(X509_get0_notBefore(certificate), now);
        int ends = ASN1_TIME_compare(X509_get0_notAfter(certificate), now);
        if (starts == -2 || ends == -2) {
            snprintf(reason, reason_size,
                     "chain %d has an invalid validity time", i);
            ASN1_TIME_free(now);
            return 0;
        }
        if (starts > 0) {
            int days, seconds;
            ASN1_TIME_diff(&days, &seconds, now,
                           X509_get0_notBefore(certificate));
            (void)seconds;
            snprintf(reason, reason_size,
                     "chain %d is not valid for %d days", i, days);
            ASN1_TIME_free(now);
            return 0;
        }
        if (ends < 0) {
            int days, seconds;
            ASN1_TIME_diff(&days, &seconds, now,
                           X509_get0_notAfter(certificate));
            (void)seconds;
            snprintf(reason, reason_size, "chain %d expired %d days ago",
                     i, -days);
            ASN1_TIME_free(now);
            return 0;
        }
    }
    ASN1_TIME_free(now);
    return 1;
}

static int
check_name(X509 *leaf, const char *host, char *matched_name,
           size_t matched_name_size, char *reason, size_t reason_size)
{
    GENERAL_NAMES *names = X509_get_ext_d2i(
        leaf, NID_subject_alt_name, NULL, NULL);
    int matched = 0;

    for (int i = 0; names != NULL && i < sk_GENERAL_NAME_num(names); i++) {
        GENERAL_NAME *name = sk_GENERAL_NAME_value(names, i);
        if (name->type == GEN_DNS) {
            const unsigned char *value = ASN1_STRING_get0_data(name->d.dNSName);
            int length = ASN1_STRING_length(name->d.dNSName);
            if (length >= 0 &&
                dns_name_matches(value, (size_t)length, host)) {
                snprintf(matched_name, matched_name_size, "%.*s", length,
                         value);
                matched = 1;
                break;
            }
        }
    }
    GENERAL_NAMES_free(names);
    if (!matched) {
        snprintf(reason, reason_size,
                 "host does not match any leaf DNS name");
    }
    return matched;
}

static int
check_links(const STACK_OF(X509) *chain, char *reason, size_t reason_size)
{
    int count = sk_X509_num(chain);

    for (int i = 0; i + 1 < count; i++) {
        X509 *certificate = sk_X509_value(chain, i);
        X509 *issuer = sk_X509_value(chain, i + 1);
        if (X509_NAME_cmp(X509_get_issuer_name(certificate),
                          X509_get_subject_name(issuer)) != 0) {
            snprintf(reason, reason_size,
                     "chain %d issuer does not match chain %d subject",
                     i, i + 1);
            return 0;
        }
        EVP_PKEY *public_key = X509_get_pubkey(issuer);
        if (public_key == NULL) {
            snprintf(reason, reason_size,
                     "unable to read chain %d public key", i + 1);
            return 0;
        }
        int verified = X509_verify(certificate, public_key);
        EVP_PKEY_free(public_key);
        if (verified != 1) {
            snprintf(reason, reason_size,
                     "chain %d signature does not verify with chain %d",
                     i, i + 1);
            return 0;
        }
    }
    return 1;
}

static int
check_root(const STACK_OF(X509) *chain, X509_STORE *store,
           char *reason, size_t reason_size)
{
    int count = sk_X509_num(chain);

    for (int i = 0; i < count; i++) {
        X509 *certificate = sk_X509_value(chain, i);
        X509_STORE_CTX *store_context = X509_STORE_CTX_new();
        X509 *trusted_issuer = NULL;
        int found;

        if (store_context == NULL ||
            X509_STORE_CTX_init(store_context, store, certificate, NULL) != 1) {
            X509_STORE_CTX_free(store_context);
            snprintf(reason, reason_size,
                     "unable to initialize the system trust-store lookup");
            return 0;
        }
        found = X509_STORE_CTX_get1_issuer(
            &trusted_issuer, store_context, certificate);
        X509_STORE_CTX_free(store_context);
        if (found == 1 && trusted_issuer != NULL) {
            EVP_PKEY *public_key = X509_get_pubkey(trusted_issuer);
            int verified = public_key != NULL &&
                           X509_verify(certificate, public_key) == 1;
            EVP_PKEY_free(public_key);
            if (verified) {
                char *issuer_name =
                    name_to_string(X509_get_subject_name(trusted_issuer));
                snprintf(reason, reason_size, "chain %d is signed by %s", i,
                         issuer_name == NULL ? "(unknown issuer)"
                                             : issuer_name);
                free(issuer_name);
                X509_free(trusted_issuer);
                return 1;
            }
        }
        X509_free(trusted_issuer);
    }
    snprintf(reason, reason_size,
             "no certificate in the sent chain is signed by a certificate in the system trust store");
    return 0;
}

static void
print_check(const char *name, int passed, const char *detail)
{
    printf("  %-9s %s", name, passed ? "ok" : "FAIL");
    if (detail != NULL && detail[0] != '\0') {
        printf("  %s", detail);
    }
    putchar('\n');
}

static int
print_certificate_report(SSL *ssl, const char *host, X509_STORE *store,
                         int handshake_succeeded)
{
    STACK_OF(X509) *chain = get_server_chain(ssl);
    X509 *leaf = chain == NULL || sk_X509_num(chain) == 0
                     ? NULL
                     : sk_X509_value(chain, 0);
    char reason[512];
    int failures = 0;

    if (leaf == NULL) {
        printf("  names     (no certificate)\n");
        printf("  valid     unavailable\n");
        printf("  chain     (no certificate received)\n");
    } else {
        print_names(leaf);
        print_leaf_validity(leaf);
        for (int i = 0; i < sk_X509_num(chain); i++) {
            X509 *certificate = sk_X509_value(chain, i);
            char *subject = name_to_string(X509_get_subject_name(certificate));
            char *issuer = name_to_string(X509_get_issuer_name(certificate));
            printf("  chain %d   s: %s\n", i,
                   subject == NULL ? "(unable to format)" : subject);
            printf("            i: %s\n",
                   issuer == NULL ? "(unable to format)" : issuer);
            free(subject);
            free(issuer);
        }
    }

    if (leaf == NULL) {
        snprintf(reason, sizeof(reason), "no server certificate was received");
        print_check("dates", 0, reason);
        failures++;
        print_check("name", 0, reason);
        failures++;
        print_check("links", 0, reason);
        failures++;
        print_check("root", 0, reason);
        failures++;
    } else {
        int passed;
        reason[0] = '\0';
        passed = check_dates(chain, reason, sizeof(reason));
        print_check("dates", passed, reason);
        failures += !passed;

        char matched_name[NI_MAXHOST];
        reason[0] = '\0';
        passed = check_name(leaf, host, matched_name, sizeof(matched_name),
                            reason, sizeof(reason));
        if (passed) {
            snprintf(reason, sizeof(reason), "%s matches %s", host,
                     matched_name);
        }
        print_check("name", passed, reason);
        failures += !passed;

        reason[0] = '\0';
        passed = check_links(chain, reason, sizeof(reason));
        if (passed) {
            snprintf(reason, sizeof(reason),
                     "%d certificates, every signature checks",
                     sk_X509_num(chain));
        }
        print_check("links", passed, reason);
        failures += !passed;

        reason[0] = '\0';
        passed = check_root(chain, store, reason, sizeof(reason));
        print_check("root", passed, reason);
        failures += !passed;
    }
    if (ssl == NULL) {
        printf("  openssl   unavailable (no TLS session)\n");
    } else {
        long verify_result = SSL_get_verify_result(ssl);
        if (leaf == NULL) {
            printf("  openssl   unavailable (%s; no peer certificate)\n",
                   X509_verify_cert_error_string(verify_result));
        } else if (verify_result == X509_V_OK) {
            printf("  openssl   ok\n");
        } else {
            printf("  openssl   %s\n",
                   X509_verify_cert_error_string(verify_result));
        }
    }
    printf("  result    %s\n",
           handshake_succeeded && failures == 0 ? "PASS" : "FAIL");
    sk_X509_pop_free(chain, X509_free);
    return failures;
}

static int
run_trial(const struct target *target, int family, int trial,
          SSL_CTX *context, int final_trial, struct samples *samples)
{
    struct addrinfo hints = {0};
    struct addrinfo *addresses = NULL;
    struct timespec start, end;
    struct sockaddr_storage local_address, remote_address;
    socklen_t local_length = sizeof(local_address);
    socklen_t remote_length = sizeof(remote_address);
    char resolved_host[NI_MAXHOST], local_host[NI_MAXHOST];
    char remote_host[NI_MAXHOST], local_port[NI_MAXSERV];
    char remote_port[NI_MAXSERV];
    char resolved_endpoint[NI_MAXHOST + NI_MAXSERV + 4];
    char local_endpoint[NI_MAXHOST + NI_MAXSERV + 4];
    char remote_endpoint[NI_MAXHOST + NI_MAXSERV + 4];
    double dns_ms, connect_ms, handshake_ms;
    int fd = -1;
    int gai_error, result = 1;
    int handshake_succeeded = 0;
    SSL *ssl = NULL;

    printf("%s  trial %d\n", target->host, trial);
    hints.ai_family = family;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    clock_gettime(CLOCK_MONOTONIC, &start);
    gai_error = getaddrinfo(target->host, target->port, &hints, &addresses);
    clock_gettime(CLOCK_MONOTONIC, &end);
    dns_ms = elapsed_ms(&start, &end);
    if (gai_error != 0) {
        printf("  dns       %6.1f ms  FAIL: %s\n", dns_ms,
               gai_strerror(gai_error));
        goto cleanup;
    }
    if (addresses == NULL) {
        printf("  dns       %6.1f ms  FAIL: no addresses returned\n", dns_ms);
        goto cleanup;
    }
    if (numeric_endpoint(addresses->ai_addr, addresses->ai_addrlen,
                        resolved_host, sizeof(resolved_host),
                        remote_port, sizeof(remote_port)) != 0) {
        printf("  dns       %6.1f ms  FAIL: unable to format resolved address\n",
               dns_ms);
        goto cleanup;
    }
    format_endpoint(resolved_host, remote_port, resolved_endpoint,
                    sizeof(resolved_endpoint));
    printf("  dns       %6.1f ms  %s -> %s (%s)\n",
           dns_ms, target->host, resolved_endpoint,
           addresses->ai_family == AF_INET6 ? "IPv6" : "IPv4");

    fd = socket(addresses->ai_family, addresses->ai_socktype,
                addresses->ai_protocol);
    if (fd < 0) {
        printf("  connect   FAIL: socket: %s\n", strerror(errno));
        goto cleanup;
    }
    clock_gettime(CLOCK_MONOTONIC, &start);
    int connect_result = connect(fd, addresses->ai_addr,
                                 addresses->ai_addrlen);
    int connect_errno = errno;
    clock_gettime(CLOCK_MONOTONIC, &end);
    connect_ms = elapsed_ms(&start, &end);
    samples->connect_ms[samples->connect_count++] = connect_ms;
    if (connect_result != 0) {
        printf("  connect   %6.1f ms  FAIL: %s\n",
               connect_ms, strerror(connect_errno));
        goto cleanup;
    }
    if (getsockname(fd, (struct sockaddr *)&local_address, &local_length) != 0 ||
        getpeername(fd, (struct sockaddr *)&remote_address, &remote_length) != 0 ||
        numeric_endpoint((struct sockaddr *)&local_address, local_length,
                        local_host, sizeof(local_host), local_port,
                        sizeof(local_port)) != 0 ||
        numeric_endpoint((struct sockaddr *)&remote_address, remote_length,
                        remote_host, sizeof(remote_host), remote_port,
                        sizeof(remote_port)) != 0) {
        printf("  connect   %6.1f ms  FAIL: unable to read socket tuple\n",
               connect_ms);
        goto cleanup;
    }
    format_endpoint(local_host, local_port, local_endpoint,
                    sizeof(local_endpoint));
    format_endpoint(remote_host, remote_port, remote_endpoint,
                    sizeof(remote_endpoint));
    printf("  connect   %6.1f ms  %s -> %s\n",
           connect_ms, local_endpoint, remote_endpoint);

    ssl = SSL_new(context);
    if (ssl == NULL || SSL_set_fd(ssl, fd) != 1) {
        printf("  handshake FAIL: TLS setup failed\n");
        ERR_print_errors_fp(stderr);
        goto cleanup;
    }
    if (SSL_set1_host(ssl, target->host) != 1) {
        printf("  handshake FAIL: unable to set OpenSSL certificate hostname\n");
        ERR_print_errors_fp(stderr);
        goto cleanup;
    }
    if (!is_ip_address(target->host) &&
        SSL_set_tlsext_host_name(ssl, target->host) != 1) {
        printf("  handshake FAIL: unable to set TLS SNI\n");
        ERR_print_errors_fp(stderr);
        goto cleanup;
    }
    clock_gettime(CLOCK_MONOTONIC, &start);
    int tls_result = SSL_connect(ssl);
    clock_gettime(CLOCK_MONOTONIC, &end);
    handshake_ms = elapsed_ms(&start, &end);
    samples->handshake_ms[samples->handshake_count++] = handshake_ms;
    if (tls_result != 1) {
        int tls_error = SSL_get_error(ssl, tls_result);
        printf("  handshake %6.1f ms  FAIL: TLS handshake error",
               handshake_ms);
        if (tls_error == SSL_ERROR_SSL || tls_error == SSL_ERROR_SYSCALL) {
            unsigned long error = ERR_get_error();
            if (error != 0) {
                printf(": %s", ERR_error_string(error, NULL));
            }
        }
        putchar('\n');
        goto cleanup;
    }

    int group_id = SSL_get_negotiated_group(ssl);
    char group_buffer[32];
    const char *group = get_group_name(
        ssl, group_id, group_buffer, sizeof(group_buffer));
    printf("  handshake %6.1f ms  %s %s %s\n",
           handshake_ms, SSL_get_version(ssl), SSL_get_cipher_name(ssl),
           group == NULL ? "unknown" : group);
    result = 0;
    handshake_succeeded = 1;

cleanup:
    if (final_trial) {
        int check_failures = print_certificate_report(
            ssl, target->host, SSL_CTX_get_cert_store(context),
            handshake_succeeded);
        if (handshake_succeeded && check_failures != 0) {
            result = 2;
        }
    }
    if (ssl != NULL) {
        SSL_free(ssl);
    }
    if (fd >= 0) {
        close(fd);
    }
    if (addresses != NULL) {
        freeaddrinfo(addresses);
    }
    return result;
}

int
main(int argc, char **argv)
{
    int family = AF_UNSPEC;
    int trials = 1;
    int option;
    SSL_CTX *context;

    setvbuf(stdout, NULL, _IOLBF, 0);
    while ((option = getopt(argc, argv, "46n:")) != -1) {
        switch (option) {
        case '4':
            if (family == AF_INET6) {
                fprintf(stderr, "-4 and -6 cannot be used together\n");
                usage(stderr, argv[0]);
                return 1;
            }
            family = AF_INET;
            break;
        case '6':
            if (family == AF_INET) {
                fprintf(stderr, "-4 and -6 cannot be used together\n");
                usage(stderr, argv[0]);
                return 1;
            }
            family = AF_INET6;
            break;
        case 'n':
            if (parse_positive_int(optarg, &trials) != 0) {
                fprintf(stderr, "invalid trial count: %s\n", optarg);
                usage(stderr, argv[0]);
                return 1;
            }
            break;
        default:
            usage(stderr, argv[0]);
            return 1;
        }
    }
    if (optind == argc) {
        fprintf(stderr, "at least one target is required\n");
        usage(stderr, argv[0]);
        return 1;
    }

    SSL_library_init();
    SSL_load_error_strings();
    OpenSSL_add_ssl_algorithms();
    context = SSL_CTX_new(TLS_client_method());
    if (context == NULL) {
        fprintf(stderr, "unable to create TLS context\n");
        ERR_print_errors_fp(stderr);
        return 1;
    }
    SSL_CTX_set_verify(context, SSL_VERIFY_NONE, NULL);
    if (SSL_CTX_set_default_verify_paths(context) != 1) {
        fprintf(stderr, "unable to load the system certificate trust store\n");
        ERR_print_errors_fp(stderr);
        SSL_CTX_free(context);
        return 1;
    }

    int overall_status = 0;
    for (int target_index = optind; target_index < argc; target_index++) {
        struct target target = {0};
        int parsed = parse_target(argv[target_index], &target);
        if (parsed != 0) {
            if (parsed == -2) {
                fprintf(stderr, "out of memory while parsing target\n");
            } else {
                fprintf(stderr, "invalid target: %s\n", argv[target_index]);
            }
            overall_status = 1;
            continue;
        }
        struct samples samples = {0};
        if ((size_t)trials > SIZE_MAX / sizeof(*samples.connect_ms)) {
            fprintf(stderr, "%s: trial count is too large for timing samples\n",
                    target.host);
            free(target.host);
            free(target.port);
            overall_status = 1;
            continue;
        }
        samples.connect_ms = malloc((size_t)trials *
                                    sizeof(*samples.connect_ms));
        samples.handshake_ms = malloc((size_t)trials *
                                      sizeof(*samples.handshake_ms));
        if (samples.connect_ms == NULL || samples.handshake_ms == NULL) {
            fprintf(stderr, "%s: unable to allocate timing samples\n",
                    target.host);
            free(samples.connect_ms);
            free(samples.handshake_ms);
            free(target.host);
            free(target.port);
            overall_status = 1;
            continue;
        }
        for (int trial = 1; ; trial++) {
            int trial_status = run_trial(&target, family, trial,
                                         context, trial == trials, &samples);
            if (trial_status == 1) {
                overall_status = 1;
            } else if (trial_status == 2 && overall_status == 0) {
                overall_status = 2;
            }
            if (trial == trials) {
                break;
            }
        }
        double connect_min, connect_median;
        double handshake_min, handshake_median;
        int have_connect = timing_stats(samples.connect_ms,
                                        samples.connect_count,
                                        &connect_min, &connect_median);
        int have_handshake = timing_stats(samples.handshake_ms,
                                          samples.handshake_count,
                                          &handshake_min, &handshake_median);
        printf("%s  connect min ", target.host);
        if (have_connect) {
            printf("%.1f ms, median %.1f ms", connect_min, connect_median);
        } else {
            printf("n/a, median n/a");
        }
        printf("; handshake min ");
        if (have_handshake) {
            printf("%.1f ms, median %.1f ms",
                   handshake_min, handshake_median);
        } else {
            printf("n/a, median n/a");
        }
        putchar('\n');
        free(samples.connect_ms);
        free(samples.handshake_ms);
        free(target.host);
        free(target.port);
    }

    SSL_CTX_free(context);
    return overall_status;
}
