CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -Wpedantic
OPENSSL_PREFIX ?= $(shell brew --prefix openssl@3 2>/dev/null)
OPENSSL_CFLAGS ?= $(shell pkg-config --cflags openssl 2>/dev/null) $(if $(OPENSSL_PREFIX),-I$(OPENSSL_PREFIX)/include)
OPENSSL_LIBS ?= $(shell pkg-config --libs openssl 2>/dev/null || echo -lssl -lcrypto) $(if $(OPENSSL_PREFIX),-L$(OPENSSL_PREFIX)/lib)

.PHONY: all clean

all: tlscheck

tlscheck: tlscheck.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(OPENSSL_CFLAGS) -o $@ $< $(LDFLAGS) $(OPENSSL_LIBS)

clean:
	rm -f tlscheck
