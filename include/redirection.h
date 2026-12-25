#ifndef REDIRECTION_H
#define REDIRECTION_H

#define MAX_REDIR 16

/* redirection kinds */
typedef enum {
    R_IN,       /* < */
    R_OUT,      /* > */
    R_APPEND,   /* >> */
    R_DUP       /* N>&M */
} RedirType;

typedef struct {
    RedirType type;
    int fd;         /* fd to redirect */
    int src_fd;     /* R_DUP: fd to copy */
    char *file;     /* target file */
} Redir;

/* apply in order; call only in the child */
int apply_redirections(const Redir *redirs, int n);

#endif
