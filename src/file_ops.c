#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include "file_ops.h"

/* mylink source target */
int cmd_mylink(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: mylink source target\n");
        return 2;
    }
    if (link(argv[1], argv[2]) < 0) {
        fprintf(stderr, "mylink %s -> %s: %s\n", argv[1], argv[2],
                strerror(errno));
        return 1;
    }
    return 0;
}

/* mysymlink target link_name */
int cmd_mysymlink(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: mysymlink target link_name\n");
        return 2;
    }
    if (symlink(argv[1], argv[2]) < 0) {
        perror(argv[2]);
        return 1;
    }
    return 0;
}

/* myreadlink link_name */
int cmd_myreadlink(int argc, char **argv)
{
    char target[PATH_MAX];
    ssize_t n;

    if (argc != 2) {
        fprintf(stderr, "usage: myreadlink link_name\n");
        return 2;
    }
    n = readlink(argv[1], target, sizeof(target) - 1);
    if (n < 0) {
        perror(argv[1]);
        return 1;
    }
    target[n] = '\0';
    printf("%s\n", target);
    return 0;
}

/* parse octal, -1 if invalid */
static long parse_octal(const char *s)
{
    char *end;
    long v;

    if (*s < '0' || *s > '7')
        return -1;
    v = strtol(s, &end, 8);
    if (*end != '\0' || v > 07777)
        return -1;
    return v;
}

/* mychmod mode file */
int cmd_mychmod(int argc, char **argv)
{
    long mode;

    if (argc != 3 || (mode = parse_octal(argv[1])) < 0) {
        fprintf(stderr, "usage: mychmod octal_mode file\n");
        return 2;
    }
    if (chmod(argv[2], (mode_t) mode) < 0) {
        perror(argv[2]);
        return 1;
    }
    return 0;
}

/* myumask [mask] */
int cmd_myumask(int argc, char **argv)
{
    long mask;
    mode_t old;

    if (argc == 1) {
        old = umask(0);
        umask(old);
        printf("%04o\n", (unsigned) old);
        return 0;
    }
    if (argc != 2 || (mask = parse_octal(argv[1])) < 0 || mask > 0777) {
        fprintf(stderr, "usage: myumask [octal_mask]\n");
        return 2;
    }
    old = umask((mode_t) mask);
    printf("old mask: %04o, new mask: %04lo\n", (unsigned) old,
           (unsigned long) mask);
    return 0;
}

/* myunlink file */
int cmd_myunlink(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: myunlink file\n");
        return 2;
    }
    if (unlink(argv[1]) < 0) {
        perror(argv[1]);
        return 1;
    }
    return 0;
}

/* open, unlink, then read through the fd */
int cmd_unlinktest(int argc, char **argv)
{
    char buf[128];
    struct stat st;
    ssize_t n;
    int fd;

    if (argc != 2) {
        fprintf(stderr, "usage: unlinktest file\n");
        return 2;
    }
    fd = open(argv[1], O_RDONLY);
    if (fd < 0) {
        perror(argv[1]);
        return 1;
    }
    if (unlink(argv[1]) < 0) {
        perror("unlink");
        close(fd);
        return 1;
    }

    /* is the name gone from the directory? */
    if (lstat(argv[1], &st) < 0 && errno == ENOENT)
        printf("name is gone from the directory\n");
    else
        printf("name is still present\n");

    if (fstat(fd, &st) == 0)
        printf("remaining link count: %lu\n", (unsigned long) st.st_nlink);

    /* data is still readable through the fd */
    n = read(fd, buf, sizeof(buf) - 1);
    if (n < 0) {
        perror("read");
        close(fd);
        return 1;
    }
    buf[n] = '\0';
    printf("read from open fd: %s", buf);

    if (close(fd) < 0) {
        perror("close");
        return 1;
    }
    printf("fd closed, resource released\n");
    return 0;
}

/* write all bytes, handling short writes */
static int write_all(int fd, const char *buf, ssize_t n)
{
    ssize_t done = 0, w;

    while (done < n) {
        w = write(fd, buf + done, n - done);
        if (w < 0) {
            perror("write");
            return -1;
        }
        done += w;
    }
    return 0;
}

/* methods A and B: read/write copy */
static int copy_syscall(const char *src, const char *dst, size_t size)
{
    int in = -1, out = -1, result = -1;
    char *buf;
    ssize_t n;

    buf = malloc(size);
    if (buf == NULL) {
        perror("malloc");
        return -1;
    }
    in = open(src, O_RDONLY);
    if (in < 0) {
        perror(src);
        goto done;
    }
    out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out < 0) {
        perror(dst);
        goto done;
    }

    while ((n = read(in, buf, size)) > 0)
        if (write_all(out, buf, n) < 0)
            goto done;
    if (n < 0) {
        perror("read");
        goto done;
    }
    result = 0;

done:
    if (in >= 0)
        close(in);
    if (out >= 0 && close(out) < 0) {
        perror("close");
        result = -1;
    }
    free(buf);
    return result;
}

/* methods C and D: stdio copy */
static int copy_stdio(const char *src, const char *dst, size_t size)
{
    FILE *in, *out;
    char *buf = NULL;
    size_t n;
    int c;
    int result = -1;

    in = fopen(src, "rb");
    if (in == NULL) {
        perror(src);
        return -1;
    }
    out = fopen(dst, "wb");
    if (out == NULL) {
        perror(dst);
        fclose(in);
        return -1;
    }

    /* size 0 means fgetc/fputc */
    if (size == 0) {
        while ((c = fgetc(in)) != EOF)
            if (fputc(c, out) == EOF)
                break;
    } else {
        buf = malloc(size);
        if (buf == NULL) {
            perror("malloc");
            goto done;
        }
        while ((n = fread(buf, 1, size, in)) > 0)
            if (fwrite(buf, 1, n, out) != n)
                break;
    }

    if (ferror(in))
        perror(src);
    else if (fflush(out) != 0 || ferror(out))
        perror(dst);
    else
        result = 0;

done:
    free(buf);
    fclose(in);
    if (fclose(out) != 0) {
        perror(dst);
        result = -1;
    }
    return result;
}

/* pick the method by letter */
static int copy_file(char method, size_t size, const char *src,
                     const char *dst)
{
    switch (method) {
    case 'A': return copy_syscall(src, dst, 1);
    case 'B': return copy_syscall(src, dst, size);
    case 'C': return copy_stdio(src, dst, 0);
    case 'D': return copy_stdio(src, dst, size);
    default:  return -1;
    }
}

/* compare two files byte by byte */
static int same_content(const char *a, const char *b)
{
    FILE *fa, *fb;
    char ba[4096], bb[4096];
    size_t na, nb;
    int same = 1;

    fa = fopen(a, "rb");
    if (fa == NULL)
        return 0;
    fb = fopen(b, "rb");
    if (fb == NULL) {
        fclose(fa);
        return 0;
    }
    do {
        na = fread(ba, 1, sizeof(ba), fa);
        nb = fread(bb, 1, sizeof(bb), fb);
        if (na != nb || memcmp(ba, bb, na) != 0)
            same = 0;
    } while (same && na > 0);

    if (ferror(fa) || ferror(fb))
        same = 0;
    fclose(fa);
    fclose(fb);
    return same;
}

/* same device and inode? */
static int same_file(const char *a, const char *b)
{
    struct stat sa, sb;

    if (stat(a, &sa) < 0 || stat(b, &sb) < 0)
        return 0;
    return sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

/* mycat_bench [-m M -b N] source target */
int cmd_mycat_bench(int argc, char **argv)
{
    static const struct { char method; size_t size; } tests[] = {
        { 'A', 1 },
        { 'B', 128 }, { 'B', 1024 }, { 'B', 8192 }, { 'B', 65536 },
        { 'C', 0 },
        { 'D', 128 }, { 'D', 1024 }, { 'D', 8192 }, { 'D', 65536 }
    };
    int ntests = (int) (sizeof(tests) / sizeof(tests[0]));
    int i, status = 0;
    char name[PATH_MAX];

    if (argc == 7 && strcmp(argv[1], "-m") == 0 &&
        strcmp(argv[3], "-b") == 0) {
        char method = argv[2][0];
        long size = atol(argv[4]);

        if (strlen(argv[2]) != 1 || strchr("ABCD", method) == NULL ||
            size <= 0 || size > 1048576) {
            fprintf(stderr, "mycat_bench: invalid method or size\n");
            return 2;
        }
        if (same_file(argv[5], argv[6])) {
            fprintf(stderr, "mycat_bench: source and target are the same file\n");
            return 2;
        }
        return copy_file(method, (size_t) size, argv[5], argv[6]) < 0;
    }

    if (argc != 3) {
        fprintf(stderr, "usage: mycat_bench [-m A|B|C|D -b size] "
                        "source target\n");
        return 2;
    }

    for (i = 0; i < ntests; i++) {
        int ok;

        snprintf(name, sizeof(name), "%s.%c%zu", argv[2], tests[i].method,
                 tests[i].size);
        if (same_file(argv[1], name)) {
            fprintf(stderr, "mycat_bench: source and target are the same file\n");
            return 2;
        }
        /* recreate a leftover target */
        if (unlink(name) < 0 && errno != ENOENT) {
            perror(name);
            status = 1;
            continue;
        }
        ok = copy_file(tests[i].method, tests[i].size, argv[1], name) == 0 &&
             same_content(argv[1], name);
        printf("method %c, buffer %zu: %s\n", tests[i].method,
               tests[i].size, ok ? "OK" : "FAIL");
        if (!ok)
            status = 1;
    }
    return status;
}
