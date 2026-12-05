# SPL v2 bootstrap compiler — pure C11, no external dependencies
CC      = cc
CFLAGS  = -std=c11 -O2 -Wall -Wextra -D_POSIX_C_SOURCE=200809L
SRC     = src/main.c src/lexer.c src/parser.c src/value.c src/interp.c
BIN     = bin

all: splc

splc: $(SRC) src/spl.h
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -o $(BIN)/splc $(SRC) -lm

test: splc
	@bash tests/run_tests.sh

clean:
	rm -rf $(BIN)

.PHONY: all test clean
