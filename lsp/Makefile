CC := gcc
CFLAGS := -std=c11 -Wall -Wextra -O3 -march=native -flto -I../include
TARGET := ../bin/spl-lsp
SRCS := main.c json.c pkg_complete.c ../src/lexer.c ../src/parser.c ../src/pkg.c

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SRCS) lsp.h
	@mkdir -p ../bin
	$(CC) $(CFLAGS) -o $(TARGET) $(SRCS)

clean:
	rm -f $(TARGET)
