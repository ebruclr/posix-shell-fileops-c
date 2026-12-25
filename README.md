# Mini-Shell and File System Analysis Tool

## Build and run
    make                      # builds minishell
    ./minishell               # interactive shell (leave with exit or Ctrl-D)
    ./minishell -c "mydu ."   # run a single command
    make test                 # automated tests
    bash tests/run_experiments.sh   # experiments E1-E4 (written to results/)
    make clean

Requirements: Linux, gcc and make (on Ubuntu: `sudo apt install build-essential`).
On Windows use WSL and keep the project in the Linux home directory, not under /mnt/c.

## Commands
| Command | Purpose |
|---|---|
| `cd [dir]`, `exit [code]` | shell built-ins |
| `myls [-F] [dir]` | sorted listing; with -F the suffixes `/ @ *` are appended |
| `mydu [-n] [dir]` | total logical size; -n disables hard link tracking |
| `mylink source target` | create a hard link |
| `mysymlink target link_name` | create a symbolic link |
| `myreadlink link_name` | print the target of a link |
| `mychmod mode file` | change permissions (octal mode) |
| `myumask [mask]` | show or change the umask |
| `myunlink file` | remove a file name |
| `unlinktest file` | demonstrate unlink() on an open file (deletes the file!) |
| `mycat_bench source target` | copy with four methods and verify the copies |
| `mycat_bench -m B -b 1024 source target` | run a single method (for timing) |

All other commands are run with `execvp`.

## Tests
`make test` runs `tests/test_suite.sh` in a temporary directory and prints PASS/FAIL for
each scenario. The unreadable-directory test is skipped when running as root (SKIP).
Run the experiment script as a non-root user as well; otherwise the E2 error counts are 0.
`make clean` removes build output and temporary files but keeps the measurements in `results/`.

## Redirection examples
    echo test > out.txt
    echo more >> out.txt
    cat < out.txt
    ls missing 2> err.txt
    ls . missing > all.txt 2>&1     # both go to the file
    ls . missing 2>&1 > out.txt     # error to the terminal, output to the file
    sh -c "echo three >&3" 3> fd3.txt

## Known limitations
- `mydu` reports "is not a directory" if its argument is a symbolic link to a directory.
- `mycat_bench -m C` also requires `-b`; the value is not used.
- No pipes (`|`), background execution (`&`), variable expansion (`$X`) or wildcards (`*`).
- Backslash escapes are not supported.
- A line holds at most 1023 characters, 64 arguments and 16 redirections.
- `cd`, `exit` and `myumask` do not accept redirections.
- `myls` does not show hidden files; the order is `strcmp` order (upper case first).
- `mydu` does not follow symbolic links and does not count their size.
- Use `myumask` instead of the `umask` shell command.
