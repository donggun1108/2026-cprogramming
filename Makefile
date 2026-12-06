CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -Wpedantic -O2
LDLIBS  := $(shell pkg-config --libs libcurl 2>/dev/null || echo -lcurl)
CURL_CF := $(shell pkg-config --cflags libcurl 2>/dev/null)

LIB_SRC    = strbuf.c parser.c util.c
CLIENT_SRC = $(LIB_SRC) http_client.c auth_flow.c main.c

all: auth_client

auth_client: $(CLIENT_SRC) auth.h
	$(CC) $(CFLAGS) $(CURL_CF) -o $@ $(CLIENT_SRC) $(LDLIBS)

test_parser: tests/test_parser.c $(LIB_SRC) auth.h
	$(CC) $(CFLAGS) -o $@ tests/test_parser.c $(LIB_SRC)

test: test_parser
	./test_parser

clean:
	rm -f auth_client auth_client.exe test_parser test_parser.exe inicis_cookies.txt test_audit.tmp.log

.PHONY: all test clean
