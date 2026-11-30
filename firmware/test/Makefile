# PC-side unit tests for the hardware-independent firmware code: `make -C firmware/test`
CC ?= gcc
CFLAGS ?= -std=gnu11 -O2 -Wall -Wextra -Werror -I../main
SRC = host_test.c ../main/aweight.c ../main/sensor_math.c ../main/ld2410_parser.c

host_test: $(SRC) $(wildcard ../main/*.h)
	$(CC) $(CFLAGS) -o $@ $(SRC) -lm
	./$@

clean:
	rm -f host_test

.PHONY: clean
