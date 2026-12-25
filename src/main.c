#include <stdio.h>
#include <string.h>
#include "shell.h"

int main(int argc, char **argv)
{
    /* -c runs a single command */
    if (argc == 3 && strcmp(argv[1], "-c") == 0)
        return run_line(argv[2]);

    if (argc != 1) {
        fprintf(stderr, "usage: %s [-c \"command\"]\n", argv[0]);
        return 2;
    }
    return shell_loop();
}
