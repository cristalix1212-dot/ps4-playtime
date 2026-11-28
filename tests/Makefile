# Host-side tests; no PS4 toolchain required.
CC      ?= cc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra -Wno-unused-parameter
ROOT    := ..
SHARED  := $(ROOT)/shared
PLUGIN  := $(ROOT)/plugin/source

.PHONY: test clean

test: test_storage test_session test_recover
	./test_storage
	./test_session
	./test_recover

test_storage: test_storage.c host_platform.c $(SHARED)/pt_crc.c $(SHARED)/pt_sfo.c $(SHARED)/pt_storage.c
	$(CC) $(CFLAGS) -I$(SHARED) -o $@ $^

test_session: test_session.c host_platform_session.c $(SHARED)/pt_crc.c $(SHARED)/pt_storage.c $(PLUGIN)/pt_session.c
	$(CC) $(CFLAGS) -Ifake_orbis -I$(SHARED) -I$(PLUGIN) -o $@ $^

test_recover: test_recover.c host_platform_session.c $(SHARED)/pt_crc.c $(SHARED)/pt_storage.c $(SHARED)/pt_recover.c $(PLUGIN)/pt_session.c
	$(CC) $(CFLAGS) -Ifake_orbis -I$(SHARED) -I$(PLUGIN) -o $@ $^

clean:
	rm -f test_storage test_session test_recover

.SECONDARY:
