# Host unit tests for the pure-C parts (TIC parser, water logic).
#   make -C test/host        (builds and runs)
ROOT := ../..
CFLAGS := -std=gnu11 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
          -I$(ROOT)/components/tic/include -I$(ROOT)/components/water/include -I$(ROOT)/components/web/include \
          -Istub -I$(ROOT)/components/history -I$(ROOT)/components/history/include
SRCS := test_main.c test_tic.c test_water.c test_sha.c test_temp.c test_guard.c test_resume.c $(ROOT)/components/history/history_resume.c $(ROOT)/components/web/sha256.c $(ROOT)/components/web/web_guard.c \
        $(ROOT)/components/tic/tic_parser.c $(ROOT)/components/water/water_logic.c $(ROOT)/components/water/temp_logic.c

all: run
build/tests: $(SRCS) test.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRCS) -o $@
run: build/tests
	./build/tests
clean:
	rm -rf build
.PHONY: all run clean
