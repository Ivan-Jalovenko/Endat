CC = gcc
CPPFLAGS += -I. -D_POSIX_C_SOURCE=200809L
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Werror -pthread
LDLIBS += -pthread -lrt

CODEC = endat_pack.c
SIM = endat_transport.c endat_parameter.c endat_io_linux.c encoder.c
HEADERS = endat_pack.h endat_transport.h
SIM_HEADERS = $(HEADERS) endat_io.h endat_parameter.h simulation.h
CLI = cli.c
CLI_HEADERS = $(SIM_HEADERS) cli.h

.PHONY: all run test clean
all: endat_sim

endat_sim: main.c $(CLI) $(CODEC) $(SIM) $(CLI_HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) main.c $(CLI) $(CODEC) $(SIM) $(LDLIBS) -o $@

tests/test_endat: tests/test_endat.c $(CODEC) $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) tests/test_endat.c $(CODEC) -o $@

tests/test_transport: tests/test_transport.c $(CODEC) $(SIM) $(SIM_HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) tests/test_transport.c $(CODEC) $(SIM) $(LDLIBS) -o $@

run: endat_sim
	./endat_sim

tests/test_cli: tests/test_cli.c $(CLI) $(CODEC) $(SIM) $(CLI_HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) tests/test_cli.c $(CLI) $(CODEC) $(SIM) $(LDLIBS) -o $@

test: endat_sim tests/test_endat tests/test_transport tests/test_cli
	./tests/test_endat
	./tests/test_transport
	./tests/test_cli
	sh tests/test_cli.sh

clean:
	rm -f endat_sim tests/test_endat tests/test_transport tests/test_cli
