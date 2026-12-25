#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include "dir_manager.h"

/* hash table buckets */
#define TABLE_SIZE 1024

/* growable list of strings */
typedef struct {
    char **items;
    int count;
    int cap;
} StrList;

/* append, growing if needed */
static int list_add(StrList *l, char *s)
{
    if (l->count == l->cap) {
        int cap = (l->cap == 0) ? 16 : l->cap * 2;
        char **tmp = realloc(l->items, cap * sizeof(char *));

        if (tmp == NULL) {
            perror("realloc");
            return -1;
        }
        l->items = tmp;
        l->cap = cap;
    }
    l->items[l->count++] = s;
    return 0;
}

/* free items and the list */
static void list_free(StrList *l)
{
    int i;

    for (i = 0; i < l->count; i++)
        free(l->items[i]);
    free(l->items);
}

/* build dir/name */
static char *join_path(const char *dir, const char *name)
{
    size_t len = strlen(dir) + strlen(name) + 2;
    char *path = malloc(len);

    if (path == NULL) {
        perror("malloc");
        return NULL;
    }
    snprintf(path, len, "%s/%s", dir, name);
    return path;
}

/* qsort comparator */
static int compare_names(const void *a, const void *b)
{
    return strcmp(*(char *const *) a, *(char *const *) b);
}

/* -F suffix for a file mode */
static const char *suffix_for(mode_t mode)
{
    if (S_ISDIR(mode))
        return "/";
    if (S_ISLNK(mode))
        return "@";
    if (S_ISREG(mode) && (mode & (S_IXUSR | S_IXGRP | S_IXOTH)))
        return "*";
    return "";
}

/* myls [-F] [dir] */
int cmd_myls(int argc, char **argv)
{
    const char *dirname = ".";
    int classify = 0;
    int status = 0;
    int i;
    DIR *d;
    struct dirent *de;
    StrList names = { NULL, 0, 0 };

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-F") == 0)
            classify = 1;
        else
            dirname = argv[i];
    }

    d = opendir(dirname);
    if (d == NULL) {
        perror(dirname);
        return 1;
    }

    errno = 0;
    while ((de = readdir(d)) != NULL) {
        char *copy;

        /* hide dotfiles */
        if (de->d_name[0] == '.')
            continue;
        copy = strdup(de->d_name);
        if (copy == NULL || list_add(&names, copy) < 0) {
            free(copy);
            status = 1;
            break;
        }
        errno = 0;
    }
    if (de == NULL && errno != 0) {
        perror(dirname);
        status = 1;
    }
    closedir(d);

    if (names.count > 0)
        qsort(names.items, names.count, sizeof(char *), compare_names);

    for (i = 0; i < names.count; i++) {
        const char *suffix = "";

        if (classify) {
            struct stat buf;
            char *path = join_path(dirname, names.items[i]);

            if (path == NULL) {
                status = 1;
                continue;
            }
            if (lstat(path, &buf) < 0) {
                perror(path);
                status = 1;
            } else {
                suffix = suffix_for(buf.st_mode);
            }
            free(path);
        }
        printf("%s%s\n", names.items[i], suffix);
    }

    list_free(&names);
    return status;
}

/* visited (dev, inode) pair */
typedef struct node {
    dev_t dev;
    ino_t ino;
    struct node *next;
} Node;

/* 1 if seen, 0 and record if new, -1 on error */
static int seen_before(Node **table, dev_t dev, ino_t ino)
{
    unsigned long h = (unsigned long) ino % TABLE_SIZE;
    Node *n;

    for (n = table[h]; n != NULL; n = n->next)
        if (n->dev == dev && n->ino == ino)
            return 1;

    n = malloc(sizeof(Node));
    if (n == NULL) {
        perror("malloc");
        return -1;
    }
    n->dev = dev;
    n->ino = ino;
    n->next = table[h];
    table[h] = n;
    return 0;
}

/* free all hash table nodes */
static void free_table(Node **table)
{
    int i;

    for (i = 0; i < TABLE_SIZE; i++) {
        Node *n = table[i];

        while (n != NULL) {
            Node *next = n->next;
            free(n);
            n = next;
        }
    }
}

/* traversal totals and options */
typedef struct {
    long long total;
    long files;
    long dirs;
    long skipped;
    long errors;
    int track_links;
    Node *table[TABLE_SIZE];
} DuInfo;

/* scan dir; subdirs are visited after closedir */
static void walk(const char *path, DuInfo *info)
{
    DIR *d;
    struct dirent *de;
    struct stat buf;
    StrList subdirs = { NULL, 0, 0 };
    int i;

    d = opendir(path);
    if (d == NULL) {
        perror(path);
        info->errors++;
        return;
    }
    info->dirs++;

    errno = 0;
    while ((de = readdir(d)) != NULL) {
        char *child;

        /* skip . and .. */
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;

        child = join_path(path, de->d_name);
        if (child == NULL) {
            info->errors++;
        } else if (lstat(child, &buf) < 0) {
            perror(child);
            info->errors++;
            free(child);
        } else if (S_ISDIR(buf.st_mode)) {
            int seen = seen_before(info->table, buf.st_dev, buf.st_ino);

            if (seen == 0 && list_add(&subdirs, child) == 0) {
                child = NULL;
            } else if (seen != 1) {
                info->errors++;
            }
            free(child);
        } else {
            if (S_ISREG(buf.st_mode)) {
                int seen = 0;

                /* -n disables this check */
                if (info->track_links)
                    seen = seen_before(info->table, buf.st_dev, buf.st_ino);
                if (seen == 0) {
                    info->total += buf.st_size;
                    info->files++;
                } else if (seen == 1) {
                    info->skipped++;
                } else {
                    info->errors++;
                }
            }
            free(child);
        }
        errno = 0;
    }
    if (errno != 0) {
        perror(path);
        info->errors++;
    }
    closedir(d);

    for (i = 0; i < subdirs.count; i++)
        walk(subdirs.items[i], info);
    list_free(&subdirs);
}

/* mydu [-n] [dir] */
int cmd_mydu(int argc, char **argv)
{
    static DuInfo info;
    const char *dirname = ".";
    struct stat buf;
    int i;

    memset(&info, 0, sizeof(info));
    info.track_links = 1;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0)
            info.track_links = 0;
        else
            dirname = argv[i];
    }

    if (lstat(dirname, &buf) < 0) {
        perror(dirname);
        return 1;
    }
    if (!S_ISDIR(buf.st_mode)) {
        fprintf(stderr, "mydu: %s is not a directory\n", dirname);
        return 1;
    }

    if (seen_before(info.table, buf.st_dev, buf.st_ino) < 0)
        return 1;
    walk(dirname, &info);

    printf("Total: %lld bytes (%.2f KiB, %.2f MiB)\n", info.total,
           info.total / 1024.0, info.total / (1024.0 * 1024.0));
    printf("Files: %ld  Directories: %ld  Skipped hard links: %ld  Errors: %ld\n",
           info.files, info.dirs, info.skipped, info.errors);

    free_table(info.table);
    return info.errors > 0 ? 1 : 0;
}
