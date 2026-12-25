#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include "redirection.h"

/* open a file and dup2 it onto the fd */
static int redirect_file(const Redir *r)
{
    int flags, fd;

    if (r->type == R_IN)
        flags = O_RDONLY;
    else if (r->type == R_APPEND)
        flags = O_WRONLY | O_CREAT | O_APPEND;
    else
        flags = O_WRONLY | O_CREAT | O_TRUNC;

    /* real mode is 0666 & ~umask */
    fd = open(r->file, flags, 0666);
    if (fd < 0) {
        perror(r->file);
        return -1;
    }

    /* skip if open returned the wanted fd */
    if (fd != r->fd) {
        if (dup2(fd, r->fd) < 0) {
            perror("dup2");
            close(fd);
            return -1;
        }
        close(fd);
    }
    return 0;
}

/* apply left to right, child only */
int apply_redirections(const Redir *redirs, int n)
{
    int i;

    for (i = 0; i < n; i++) {
        if (redirs[i].type == R_DUP) {
            if (dup2(redirs[i].src_fd, redirs[i].fd) < 0) {
                perror("dup2");
                return -1;
            }
        } else if (redirect_file(&redirs[i]) < 0) {
            return -1;
        }
    }
    return 0;
}
