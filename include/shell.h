#ifndef SHELL_H
#define SHELL_H

#include "redirection.h"

#define MAX_LINE 1024
#define MAX_ARGS 64

/* one parsed command line */
typedef struct {
    char *argv[MAX_ARGS + 1];   /* NULL-terminated */
    int argc;
    Redir redirs[MAX_REDIR];    /* in written order */
    int nredir;
} Command;

int parse_line(const char *line, Command *cmd);
void free_command(Command *cmd);
int run_line(const char *line);
int shell_loop(void);

#endif
