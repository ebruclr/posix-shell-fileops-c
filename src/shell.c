#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include "shell.h"
#include "dir_manager.h"
#include "file_ops.h"

/* exit status of the last command */
static int last_status = 0;
static int exit_requested = 0;

/* built-in table entry */
typedef struct {
    const char *name;
    int (*func)(int argc, char **argv);
} Builtin;

/* commands run inside the shell */
static const Builtin builtins[] = {
    { "myls",        cmd_myls },
    { "mydu",        cmd_mydu },
    { "mylink",      cmd_mylink },
    { "mysymlink",   cmd_mysymlink },
    { "myreadlink",  cmd_myreadlink },
    { "mychmod",     cmd_mychmod },
    { "myunlink",    cmd_myunlink },
    { "unlinktest",  cmd_unlinktest },
    { "mycat_bench", cmd_mycat_bench },
    { NULL, NULL }
};

/* space, tab or newline */
static int is_blank(char c)
{
    return c == ' ' || c == '\t' || c == '\n';
}

/* read one word; quotes group characters */
static int read_word(const char **pp, char *buf, int *quoted)
{
    const char *p = *pp;
    int len = 0;

    *quoted = 0;
    while (*p != '\0' && !is_blank(*p) && *p != '<' && *p != '>') {
        if (*p == '\'' || *p == '"') {
            char q = *p++;
            *quoted = 1;
            while (*p != '\0' && *p != q)
                buf[len++] = *p++;
            if (*p == '\0') {
                fprintf(stderr, "syntax error: unclosed quote\n");
                return -1;
            }
            p++;
        } else {
            buf[len++] = *p++;
        }
    }
    buf[len] = '\0';
    *pp = p;
    return 0;
}

/* true if s is only digits */
static int all_digits(const char *s)
{
    if (*s == '\0')
        return 0;
    for (; *s != '\0'; s++)
        if (*s < '0' || *s > '9')
            return 0;
    return 1;
}

/* text to fd number, -1 if invalid */
static int to_fd(const char *s)
{
    long v;

    if (!all_digits(s) || strlen(s) > 4)
        return -1;
    v = strtol(s, NULL, 10);
    return v > 1023 ? -1 : (int) v;
}

/* parse one < or > operator */
static int parse_redirection(const char **pp, int fd, Command *cmd)
{
    const char *p = *pp;
    char buf[MAX_LINE];
    int quoted;
    Redir *r;

    if (cmd->nredir >= MAX_REDIR) {
        fprintf(stderr, "error: too many redirections\n");
        return -1;
    }
    r = &cmd->redirs[cmd->nredir];
    r->file = NULL;
    r->src_fd = -1;

    if (*p == '<') {
        r->type = R_IN;
        r->fd = (fd == -1) ? 0 : fd;
        p++;
    } else {
        r->fd = (fd == -1) ? 1 : fd;
        p++;
        if (*p == '>') {
            r->type = R_APPEND;
            p++;
        } else if (*p == '&') {
            r->type = R_DUP;
            p++;
        } else {
            r->type = R_OUT;
        }
    }

    while (is_blank(*p))
        p++;

    if (read_word(&p, buf, &quoted) < 0)
        return -1;
    if (buf[0] == '\0') {
        fprintf(stderr, "syntax error: missing redirection target\n");
        return -1;
    }

    if (r->type == R_DUP) {
        r->src_fd = to_fd(buf);
        if (r->src_fd < 0) {
            fprintf(stderr, "syntax error: a number must follow >&\n");
            return -1;
        }
    } else {
        r->file = strdup(buf);
        if (r->file == NULL) {
            perror("strdup");
            return -1;
        }
    }

    cmd->nredir++;
    *pp = p;
    return 0;
}

/* split a line into argv and redirections */
int parse_line(const char *line, Command *cmd)
{
    const char *p = line;
    char buf[MAX_LINE];
    int quoted, fd;

    cmd->argc = 0;
    cmd->nredir = 0;
    cmd->argv[0] = NULL;

    if (strlen(line) >= MAX_LINE) {
        fprintf(stderr, "error: line too long\n");
        return -1;
    }

    while (1) {
        while (is_blank(*p))
            p++;
        if (*p == '\0')
            break;

        if (*p == '<' || *p == '>') {
            if (parse_redirection(&p, -1, cmd) < 0)
                goto fail;
            continue;
        }

        if (read_word(&p, buf, &quoted) < 0)
            goto fail;

        if (!quoted && all_digits(buf) && (*p == '<' || *p == '>')) {
            fd = to_fd(buf);
            if (fd < 0) {
                fprintf(stderr, "error: invalid file descriptor: %s\n", buf);
                goto fail;
            }
            if (parse_redirection(&p, fd, cmd) < 0)
                goto fail;
            continue;
        }

        if (cmd->argc >= MAX_ARGS) {
            fprintf(stderr, "error: too many arguments\n");
            goto fail;
        }
        cmd->argv[cmd->argc] = strdup(buf);
        if (cmd->argv[cmd->argc] == NULL) {
            perror("strdup");
            goto fail;
        }
        cmd->argc++;
        cmd->argv[cmd->argc] = NULL;
    }
    return 0;

fail:
    free_command(cmd);
    return -1;
}

/* free argv and file names */
void free_command(Command *cmd)
{
    int i;

    for (i = 0; i < cmd->argc; i++)
        free(cmd->argv[i]);
    for (i = 0; i < cmd->nredir; i++)
        free(cmd->redirs[i].file);
    cmd->argc = 0;
    cmd->nredir = 0;
    cmd->argv[0] = NULL;
}

/* look up a built-in by name */
static const Builtin *find_builtin(const char *name)
{
    int i;

    for (i = 0; builtins[i].name != NULL; i++)
        if (strcmp(builtins[i].name, name) == 0)
            return &builtins[i];
    return NULL;
}

/* cd, exit, myumask change the shell itself */
static int run_in_parent(Command *cmd)
{
    const char *name = cmd->argv[0];

    if (strcmp(name, "cd") != 0 && strcmp(name, "exit") != 0 &&
        strcmp(name, "myumask") != 0)
        return 0;

    if (cmd->nredir > 0) {
        fprintf(stderr, "%s: redirection is not supported for this command\n", name);
        last_status = 1;
        return 1;
    }

    if (strcmp(name, "exit") == 0) {
        if (cmd->argc > 1)
            last_status = atoi(cmd->argv[1]);
        exit_requested = 1;
    } else if (strcmp(name, "myumask") == 0) {
        last_status = cmd_myumask(cmd->argc, cmd->argv);
    } else {
        const char *dir = cmd->argc > 1 ? cmd->argv[1] : getenv("HOME");

        last_status = 0;
        if (dir == NULL || chdir(dir) < 0) {
            perror("cd");
            last_status = 1;
        }
    }
    return 1;
}

/* free memory, then leave the child */
static void child_exit(Command *cmd, int code)
{
    free_command(cmd);
    _exit(code);
}

/* child: redirect, then run the command */
static void run_child(Command *cmd)
{
    const Builtin *b;
    int status, code;

    signal(SIGINT, SIG_DFL);
    signal(SIGQUIT, SIG_DFL);

    if (apply_redirections(cmd->redirs, cmd->nredir) < 0)
        child_exit(cmd, 1);

    if (cmd->argc == 0)
        child_exit(cmd, 0);

    b = find_builtin(cmd->argv[0]);
    if (b != NULL) {
        status = b->func(cmd->argc, cmd->argv);
        if (fflush(stdout) != 0) {
            perror("stdout");
            status = 1;
        }
        child_exit(cmd, status);
    }

    execvp(cmd->argv[0], cmd->argv);

    /* only reached if execvp failed */
    code = (errno == ENOENT) ? 127 : 126;
    perror(cmd->argv[0]);
    child_exit(cmd, code);
}

/* fork, run the command, wait for it */
static void execute(Command *cmd)
{
    pid_t pid;
    int status;

    if (cmd->argc == 0 && cmd->nredir == 0)
        return;

    if (cmd->argc > 0 && run_in_parent(cmd))
        return;

    /* avoid duplicated buffered output */
    fflush(stdout);
    pid = fork();
    if (pid < 0) {
        perror("fork");
        last_status = 1;
        return;
    }
    if (pid == 0)
        run_child(cmd);

    if (waitpid(pid, &status, 0) < 0) {
        perror("waitpid");
        last_status = 1;
        return;
    }
    if (WIFEXITED(status))
        last_status = WEXITSTATUS(status);
    else if (WIFSIGNALED(status))
        last_status = 128 + WTERMSIG(status);
}

/* parse and run one line */
int run_line(const char *line)
{
    Command cmd;

    if (parse_line(line, &cmd) < 0) {
        last_status = 2;
        return last_status;
    }
    execute(&cmd);
    free_command(&cmd);
    return last_status;
}

/* interactive read-run loop */
int shell_loop(void)
{
    char line[MAX_LINE];
    int interactive = isatty(STDIN_FILENO);
    int c;

    /* Ctrl-C must not kill the shell */
    signal(SIGINT, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);

    while (!exit_requested) {
        if (interactive) {
            printf("minishell> ");
            fflush(stdout);
        }
        if (fgets(line, sizeof(line), stdin) == NULL)
            break;

        if (strchr(line, '\n') == NULL && !feof(stdin)) {
            while ((c = getchar()) != '\n' && c != EOF)
                ;
            fprintf(stderr, "error: line too long\n");
            last_status = 2;
            continue;
        }
        run_line(line);
    }
    return last_status;
}
