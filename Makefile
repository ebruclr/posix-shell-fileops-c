CC = gcc
CFLAGS = -Wall -Wextra -Wpedantic -Iinclude

OBJS = obj/main.o obj/shell.o obj/redirection.o obj/dir_manager.o obj/file_ops.o
HEADERS = include/shell.h include/redirection.h include/dir_manager.h include/file_ops.h

all: minishell

minishell: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

obj/%.o: src/%.c $(HEADERS)
	@mkdir -p obj
	$(CC) $(CFLAGS) -c $< -o $@

test: minishell
	bash tests/test_suite.sh

clean:
	rm -rf obj minishell exp.*

.PHONY: all test clean
