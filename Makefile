CC = gcc
CPPFLAGS += -I. -D_POSIX_C_SOURCE=200809L
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Werror -pthread
LDLIBS += -pthread -lrt

CODEC = endat_pack.c
SIM = endat_transport.c encoder.c
HEADERS = endat_pack.h endat_transport.h
SIM_HEADERS = $(HEADERS) simulation.h

.PHONY: all run test clean
all: endat_sim

endat_sim: main.c $(CODEC) $(SIM) $(SIM_HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) main.c $(CODEC) $(SIM) $(LDLIBS) -o $@

tests/test_endat: tests/test_endat.c $(CODEC) $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) tests/test_endat.c $(CODEC) -o $@

tests/test_transport: tests/test_transport.c $(CODEC) $(SIM) $(SIM_HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) tests/test_transport.c $(CODEC) $(SIM) $(LDLIBS) -o $@

run: endat_sim
	./endat_sim

test: endat_sim tests/test_endat tests/test_transport
	./tests/test_endat
	./tests/test_transport
	./endat_sim --quiet

clean:
	rm -f endat_sim tests/test_endat tests/test_transport
