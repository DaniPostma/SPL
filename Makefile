# SPL bootstrap compiler + language server — pure C11, no external dependencies
CC      = cc
CFLAGS  = -std=c11 -O2 -Wall -Wextra -D_POSIX_C_SOURCE=200809L
SRC     = src/main.c src/lexer.c src/parser.c src/value.c src/interp.c
LSP_SRC = lsp/main.c
BIN     = bin

all: splc spl-lsp

splc: $(SRC) src/spl.h
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -o $(BIN)/splc $(SRC) -lm

spl-lsp: $(LSP_SRC) $(SRC) src/spl.h
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -o $(BIN)/spl-lsp $(LSP_SRC) $(filter-out src/main.c,$(SRC)) -lm

test: splc spl-lsp
	@bash tests/run_tests.sh
	@bash tests/run_lsp_tests.sh

clean:
	rm -rf $(BIN)

.PHONY: all test clean
