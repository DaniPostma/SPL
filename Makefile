# SPL bootstrap compiler + language server — pure C11, no external dependencies
CC      = cc
CFLAGS  = -std=c11 -O2 -Wall -Wextra -D_POSIX_C_SOURCE=200809L
SHA     = $(shell git rev-parse --short HEAD 2>/dev/null || echo unknown)
CFLAGS += -DSPL_BUILD_SHA=\"$(SHA)\"
SRC     = src/main.c src/lexer.c src/parser.c src/value.c src/interp.c
LSP_SRC = lsp/main.c
BIN     = bin
PREFIX ?= /usr/local

all: splc spl-lsp

splc: $(SRC) src/spl.h
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -o $(BIN)/splc $(SRC) -lm

spl-lsp: $(LSP_SRC) $(SRC) src/spl.h
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -o $(BIN)/spl-lsp $(LSP_SRC) $(filter-out src/main.c,$(SRC)) -lm

# install both binaries to PREFIX (override: make install PREFIX=$HOME/.local)
install: all
	install -m 755 $(BIN)/splc $(PREFIX)/bin/splc
	install -m 755 $(BIN)/spl-lsp $(PREFIX)/bin/spl-lsp
	@echo "installed: $(PREFIX)/bin/splc $(PREFIX)/bin/spl-lsp"

uninstall:
	rm -f $(PREFIX)/bin/splc $(PREFIX)/bin/spl-lsp

test: splc spl-lsp
	@bash tests/run_tests.sh
	@python3 tests/lsp_test.py

clean:
	rm -rf $(BIN)

.PHONY: all test install uninstall clean

# run the full installer (binaries + docs + examples + Zed extension)
setup: install.sh
	@sh install.sh
