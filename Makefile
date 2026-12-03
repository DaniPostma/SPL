CC := gcc
CFLAGS := -std=c11 -O3 -march=native -flto -Wall -Wextra -Iinclude
LDFLAGS := -flto -lm -ldl
PREFIX ?= $(HOME)/.local

GUI_CFLAGS := $(shell pkg-config --cflags gtk+-3.0 2>/dev/null)
GUI_LIBS := $(shell pkg-config --libs gtk+-3.0 2>/dev/null)

CFLAGS += $(GUI_CFLAGS)
LDFLAGS += $(GUI_LIBS)

SRC := $(wildcard src/*.c)
OBJ := $(patsubst src/%.c,build/%.o,$(SRC))
BIN := bin/spl

.PHONY: all clean install test test

all: $(BIN)

test: $(BIN)
	$(MAKE) -C lsp
	$(CC) $(CFLAGS) tests/test_unit.c build/lexer.o build/parser.o build/vm.o build/gui.o build/stdlib.o build/pkg.o build/coord_debug.o -o build/test_unit $(LDFLAGS)
	./build/test_unit
	$(CC) $(CFLAGS) tests/test_pkg_coord.c build/lexer.o build/parser.o build/vm.o build/gui.o build/stdlib.o build/pkg.o build/coord_debug.o -o build/test_pkg_coord $(LDFLAGS)
	./build/test_pkg_coord
	./tests/test_integration.sh
	./tests/test_coord.sh

$(BIN): $(OBJ)
	@mkdir -p $(dir $@)
	$(CC) $(OBJ) -o $@ $(LDFLAGS)

build/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -rf build bin

install: all
	$(MAKE) -C lsp
	install -d $(PREFIX)/bin
	install -m 0755 bin/spl $(PREFIX)/bin/spl
	install -m 0755 bin/spl-lsp $(PREFIX)/bin/spl-lsp
