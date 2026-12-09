#!/usr/bin/env bash

TARGETS=(
    "boise-state|www.boisestate.edu|hosting company|handshake"
    "cdn|example.com|content delivery network|handshake"
    "utah|mirrors.xmission.com|Salt Lake City, UT|handshake"
    "california|mirrors.ocf.berkeley.edu|Berkeley, CA|handshake"
    "new-york|mirrors.rit.edu|Rochester, NY|handshake"
    "germany|ftp.fau.de|Erlangen, Germany|handshake"
    "japan|ftp.jaist.ac.jp|Nomi, Japan|handshake"
    "expired|expired.badssl.com|badssl.com|badssl"
    "wrong-host|wrong.host.badssl.com|badssl.com|badssl"
    "self-signed|self-signed.badssl.com|badssl.com|badssl"
    "untrusted-root|untrusted-root.badssl.com|badssl.com|badssl"
    "revoked|revoked.badssl.com|badssl.com|badssl"
)

DOWNLOAD_TARGETS=("utah" "japan")
ROUTE_TARGETS=("utah" "japan")

usage() {
    printf 'Usage: %s {laptop|onyx|codespace}\n' "$0" >&2
}

if [[ $# -ne 1 ]]; then
    usage
    exit 1
fi

VANTAGE=$1
case "$VANTAGE" in
    laptop|onyx|codespace) ;;
    *)
        usage
        exit 1
        ;;
esac

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
cd "$SCRIPT_DIR" || exit 1

exec > >(tee "measurements-${VANTAGE}.txt") 2>&1

SECONDS=0
make
BUILD_STATUS=$?
if [[ $BUILD_STATUS -ne 0 ]]; then
    printf 'Build failed (exit status %d); stopping without measurements.\n' "$BUILD_STATUS"
    exit "$BUILD_STATUS"
fi

HANDSHAKE_FAILURES=0
DOWNLOAD_FAILURES=0

marker() {
    printf '\n=== %s  %s ===\n' "$1" "$(date +%H:%M:%S)"
}

target_host() {
    local wanted_id=$1
    local entry id host location kind
    for entry in "${TARGETS[@]}"; do
        IFS='|' read -r id host location kind <<< "$entry"
        if [[ $id == "$wanted_id" ]]; then
            printf '%s\n' "$host"
            return 0
        fi
    done
    return 1
}

network_state() {
    if command -v ip >/dev/null 2>&1; then
        ip -4 addr
        printf '\n'
        ip route
        printf '\n'
        ip neigh
    else
        printf '%s\n' 'IPv4 addresses and prefixes (ifconfig):'
        ifconfig
        printf '\nDefault route (route -n get default):\n'
        route -n get default
        printf '\nNeighbor table (arp -an):\n'
        arp -an
    fi
}

laptop_link() {
    local os interface port
    os=$(uname -s)

    case "$os" in
        Darwin)
            interface=$(route -n get default 2>/dev/null |
                awk '/^[[:space:]]*interface:/{print $2; exit}')
            if [[ -z $interface ]]; then
                printf 'Unable to determine the active network interface.\n'
                return
            fi
            port=$(networksetup -listallhardwareports 2>/dev/null |
                awk -v device="$interface" '
                    /^Hardware Port:/ {port=$0}
                    /^Device:/ && $2 == device {print port; exit}')
            printf 'Active interface: %s (%s)\n' "$interface" "${port:-unknown hardware port}"
            if [[ $port == *Wi-Fi* || $port == *AirPort* ]]; then
                system_profiler SPAirPortDataType
            else
                ifconfig "$interface" | grep -E '^[[:space:]]*media:' ||
                    printf 'Ethernet media speed/duplex unavailable from ifconfig.\n'
            fi
            ;;
        Linux)
            interface=$(ip route show default 2>/dev/null |
                awk '{for (i=1; i<=NF; i++) if ($i=="dev") {print $(i+1); exit}}')
            if [[ -z $interface ]]; then
                printf 'Unable to determine the active network interface.\n'
                return
            fi
            printf 'Active interface: %s\n' "$interface"
            if command -v iw >/dev/null 2>&1 &&
                iw dev "$interface" info >/dev/null 2>&1; then
                iw dev "$interface" info
                iw dev "$interface" link
            elif command -v ethtool >/dev/null 2>&1; then
                ethtool "$interface"
            else
                printf 'No available iw or ethtool command for link details.\n'
            fi
            ;;
        *)
            printf 'Link details are not configured for %s.\n' "$os"
            ;;
    esac
}

print_command_output() {
    local status=$?
    if [[ $status -ne 0 ]]; then
        printf 'Command exit status: %d\n' "$status"
    fi
    return 0
}

extract_asns() {
    if command -v python3 >/dev/null 2>&1; then
        python3 -c '
import json
import re
import sys

data = json.load(sys.stdin).get("data", {})
values = data.get("asns", [])
if isinstance(values, (str, int)):
    values = [values]
for value in values:
    if isinstance(value, dict):
        value = value.get("asn")
    if value is not None:
        match = re.search(r"\d+", str(value))
        if match:
            print(match.group(0))
' 2>/dev/null
    fi
}

add_unique_asn() {
    local candidate=$1 existing
    [[ -n $candidate ]] || return
    for existing in "${ASNS[@]}"; do
        [[ $existing == "$candidate" ]] && return
    done
    ASNS+=("$candidate")
}

ASNS=()
RESOURCE_ADDRESSES=()
RESOURCE_LABELS=()
add_resource() {
    RESOURCE_LABELS+=("$1")
    RESOURCE_ADDRESSES+=("$2")
}

marker "x2 measure.sh  vantage=$VANTAGE"
printf 'date      %s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
printf 'hostname  %s\n' "$(hostname)"
printf 'uname     %s\n' "$(uname -a)"
printf 'commit    %s\n' "$(git rev-parse --short HEAD 2>&1)"
printf 'openssl   '
openssl version
printf 'curl --version\n'
curl --version
printf '\nNetwork interfaces, routes, and neighbors:\n'
network_state
if [[ $VANTAGE == laptop ]]; then
    printf '\nLaptop link:\n'
    laptop_link
fi

marker "public address"
PUBLIC_ADDRESS=$(curl -4 -fsS https://checkip.amazonaws.com/)
PUBLIC_STATUS=$?
if [[ $PUBLIC_STATUS -eq 0 ]]; then
    PUBLIC_ADDRESS=$(printf '%s' "$PUBLIC_ADDRESS" | tr -d '\r\n')
    printf '%s\n' "$PUBLIC_ADDRESS"
    add_resource public "$PUBLIC_ADDRESS"
else
    printf 'Could not fetch the public address (curl exit status %d).\n' "$PUBLIC_STATUS"
fi

marker "who owns"
for entry in "${TARGETS[@]}"; do
    IFS='|' read -r id host location kind <<< "$entry"
    marker "resolve $id ($host)"
    RESOLVE_OUTPUT=$(./tlscheck -4 "$host" 2>&1)
    RESOLVE_STATUS=$?
    printf '%s\n' "$RESOLVE_OUTPUT"
    printf 'tlscheck exit status: %d\n' "$RESOLVE_STATUS"
    ADDRESS=$(printf '%s\n' "$RESOLVE_OUTPUT" |
        sed -nE 's/.* -> ([0-9.]+):[0-9]+ \(IPv4\).*/\1/p' |
        head -n 1)
    if [[ -n $ADDRESS ]]; then
        add_resource "$id ($host)" "$ADDRESS"
    else
        printf 'Could not extract an IPv4 address for %s.\n' "$host"
    fi
done

for index in "${!RESOURCE_ADDRESSES[@]}"; do
    LABEL=${RESOURCE_LABELS[$index]}
    ADDRESS=${RESOURCE_ADDRESSES[$index]}
    marker "who owns $LABEL $ADDRESS"
    JSON=$(curl -4 -sS --get \
        --data-urlencode "resource=$ADDRESS" \
        'https://stat.ripe.net/data/network-info/data.json')
    CURL_STATUS=$?
    if [[ $CURL_STATUS -eq 0 ]]; then
        printf '%s\n' "$JSON"
        while IFS= read -r ASN; do
            add_unique_asn "$ASN"
        done < <(printf '%s\n' "$JSON" | extract_asns)
    else
        printf 'RIPEstat network-info request failed (curl exit status %d).\n' "$CURL_STATUS"
    fi
done

for ASN in "${ASNS[@]}"; do
    marker "AS overview AS$ASN"
    curl -4 -sS --get \
        --data-urlencode "resource=AS$ASN" \
        'https://stat.ripe.net/data/as-overview/data.json'
    print_command_output
done

for entry in "${TARGETS[@]}"; do
    IFS='|' read -r id host location kind <<< "$entry"
    [[ $kind == handshake ]] || continue
    marker "handshake $id"
    ./tlscheck -4 -n 5 "$host"
    STATUS=$?
    printf 'tlscheck exit status: %d\n' "$STATUS"
    if [[ $STATUS -ne 0 ]]; then
        HANDSHAKE_FAILURES=$((HANDSHAKE_FAILURES + 1))
    fi
done

for entry in "${TARGETS[@]}"; do
    IFS='|' read -r id host location kind <<< "$entry"
    [[ $kind == badssl ]] || continue
    marker "bad certificate $id"
    ./tlscheck -4 "$host"
    STATUS=$?
    printf 'tlscheck exit status: %d\n' "$STATUS"
    if [[ $STATUS -eq 1 ]]; then
        printf 'Retrying once because tlscheck exited with status 1.\n'
        ./tlscheck -4 "$host"
        STATUS=$?
        printf 'tlscheck retry exit status: %d\n' "$STATUS"
    fi
done

for entry in "${DOWNLOAD_TARGETS[@]}"; do
    id=$entry
    host=$(target_host "$id")
    TARGET_FAILED=0
    marker "download $id"
    URL="https://${host}/debian/dists/trixie/main/binary-amd64/Packages.gz"
    for trial in 1 2; do
        printf 'Trial %d/2: %s\n' "$trial" "$URL"
        WRITE_OUT=$'time_namelookup=%{time_namelookup}s\n time_connect=%{time_connect}s\n time_appconnect=%{time_appconnect}s\n time_starttransfer=%{time_starttransfer}s\n time_total=%{time_total}s\n tuple=%{local_ip}:%{local_port} -> %{remote_ip}:%{remote_port}\n HTTP_status=%{http_code}\n bytes=%{size_download}\n speed_bytes_per_second=%{speed_download}\n'
        WRITE_RESULT=$(curl -4 -sS -o /dev/null -w "$WRITE_OUT" "$URL")
        STATUS=$?
        printf '%s' "$WRITE_RESULT"
        printf 'curl exit status: %d\n' "$STATUS"
        if [[ $STATUS -ne 0 ]]; then
            TARGET_FAILED=1
        fi
        HTTP_CODE=$(printf '%s\n' "$WRITE_RESULT" |
            sed -n 's/^ HTTP_status=//p')
        case "$HTTP_CODE" in
            2[0-9][0-9]) ;;
            *) TARGET_FAILED=1 ;;
        esac
    done
    if [[ $TARGET_FAILED -ne 0 ]]; then
        DOWNLOAD_FAILURES=$((DOWNLOAD_FAILURES + 1))
    fi
done

for entry in "${ROUTE_TARGETS[@]}"; do
    id=$entry
    host=$(target_host "$id")
    marker "route $host"
    if [[ $VANTAGE == laptop || $VANTAGE == codespace ]]; then
        printf 'Note: mtr may be unavailable or may require elevated privileges here; this script will not use sudo.\n'
    fi
    if command -v mtr >/dev/null 2>&1; then
        mtr -n -z -T -P 443 -r -c 3 "$host"
        STATUS=$?
        if [[ $STATUS -ne 0 ]]; then
            printf 'mtr could not complete (exit status %d); it may require elevated privileges.\n' "$STATUS"
        fi
    else
        printf 'mtr is not installed or available; route measurement skipped (it may require elevated privileges).\n'
    fi
done

marker "neighbors"
if command -v ip >/dev/null 2>&1; then
    ip neigh
else
    arp -an
fi

printf '\n=== done in %d s, %d handshake targets failed, %d download targets failed ===\n' \
    "$SECONDS" "$HANDSHAKE_FAILURES" "$DOWNLOAD_FAILURES"
