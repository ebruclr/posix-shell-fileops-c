#!/bin/bash

# automated tests; run in a temp dir, no root needed
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SH="$ROOT/minishell"
WORK="$(mktemp -d)" || exit 1
trap 'rm -rf "$WORK"' EXIT
cd "$WORK" || exit 1
umask 022

# counters
PASS=0
FAIL=0

# check NAME CMD...: PASS if CMD succeeds
check() {
    local name="$1"
    shift
    if "$@" >/dev/null 2>&1; then
        echo "PASS  $name"
        PASS=$((PASS + 1))
    else
        echo "FAIL  $name"
        FAIL=$((FAIL + 1))
    fi
}

# feed lines to minishell
run() {
    printf '%s\n' "$@" | "$SH"
}

# 1 external command and waitpid
out=$(run 'sh -c "sleep 1; echo child"' 'echo parent')
check "1 external command and waitpid" test "$out" = $'child\nparent'

# 2 > and >>
run 'echo test > out.txt' 'echo more >> out.txt'
check "2 write and append" test "$(cat out.txt)" = $'test\nmore'

# 3 <
out=$(run "cat < $ROOT/tests/testdata/input.txt")
check "3 input redirection" test "$out" = "$(cat "$ROOT/tests/testdata/input.txt")"

# 4a > file 2>&1 : both in the file
touch exists
run 'ls exists missing > a.txt 2>&1' > term_out 2> term_err
check "4a stdout is in the file" grep -qx exists a.txt
check "4a stderr is in the file" grep -q missing a.txt
check "4a terminal is empty" test ! -s term_out -a ! -s term_err

# 4b 2>&1 > file : error to old stdout
run 'ls exists missing 2>&1 > b.txt' > term_out 2> term_err
check "4b only stdout is in the file" test "$(cat b.txt)" = "exists"
check "4b error went to the old stdout" grep -q missing term_out
check "4b stderr is empty" test ! -s term_err

# 5 N> redirection
run 'sh -c "echo three >&3" 3> fd3.txt' 'sh -c "echo nine >&9" 9> fd9.txt'
check "5 3> redirection" test "$(cat fd3.txt)" = "three"
check "5 9> redirection" test "$(cat fd9.txt)" = "nine"

# quotes and syntax errors
out=$(run 'echo "a   b" '\''c > d'\''')
check "quoted argument" test "$out" = "a   b c > d"
out=$(run 'echo >' 'echo "open' '' 'echo continue' 2>/dev/null)
check "continues after an error" test "$out" = "continue"
run 'nosuchcommand' 2>/dev/null
check "command not found 127" test $? -eq 127

# 6 myls -F
mkdir ls_test ls_test/dir
touch ls_test/file ls_test/prog
chmod +x ls_test/prog
ln -s file ls_test/link
run 'myls -F ls_test' > myls.txt
check "6 myls -F" cmp myls.txt "$ROOT/tests/expected/myls.txt"

# 7 mydu with a hard link and a symlink
mkdir -p tree/sub/deep
head -c 100 /dev/zero > tree/f1
head -c 200 /dev/zero > tree/sub/deep/f2
ln tree/f1 tree/sub/f1_link
ln -s .. tree/sub/loop
check "7 mydu" grep -q '^Total: 300 bytes' <(run 'mydu tree')
check "7 mydu -n" grep -q '^Total: 400 bytes' <(run 'mydu -n tree')

# 7 tree without hard links
mkdir -p plain/sub
head -c 100 /dev/zero > plain/f1
head -c 200 /dev/zero > plain/sub/f2
check "7 mydu without hard links" grep -q '^Total: 300 bytes' <(run 'mydu plain')
check "7 mydu -n without hard links" grep -q '^Total: 300 bytes' <(run 'mydu -n plain')

# 8 links, chmod, umask
echo data > orig
run 'mylink orig hard' 'mysymlink orig soft'
check "8 hard link has the same inode" test orig -ef hard
check "8 hard link count" test "$(stat -c %h orig)" = 2
check "8 myreadlink" test "$(run 'myreadlink soft')" = "orig"
run 'mychmod 600 orig'
check "8 chmod" test "$(stat -c %a orig)" = 600
run 'myumask 077' 'echo x > secret' > /dev/null
check "8 umask" test "$(stat -c %a secret)" = 600
run 'myunlink hard'
check "8 myunlink" test ! -e hard -a -e orig

# 9 unlink on an open file
echo "still readable" > open_file
out=$(run 'unlinktest open_file')
check "9 name removed" grep -q "name is gone from the directory" <<< "$out"
check "9 data read" grep -q "still readable" <<< "$out"
check "9 file is gone" test ! -e open_file

# 10 copy methods on a small file
head -c 300000 /dev/urandom > source
out=$(run 'mycat_bench source copy')
check "10 all ten copies are identical" test "$(grep -c ': OK$' <<< "$out")" = 10
run 'mycat_bench -m B -b 1024 source single'
check "10 single method" cmp source single

# 10 timings are recorded for every method
TIMEFORMAT='%R,%U,%S'
for d in A:1 B:128 B:1024 B:8192 B:65536 C:1 D:128 D:1024 D:8192 D:65536; do
    t=$( { time "$SH" -c "mycat_bench -m ${d%:*} -b ${d#*:} source measure_target" >/dev/null 2>&1; } 2>&1 )
    cmp -s source measure_target && echo "${d%:*},${d#*:},$t" >> timings.csv
done
check "10 timings recorded" test "$(grep -cE '^[ABCD],[0-9]+,[0-9.,]+$' timings.csv)" = 10

# error cases
run 'cat < missing_file' >/dev/null 2>h1
check "error: missing input file" grep -q missing_file h1
echo 'echo x' > noexec && chmod 644 noexec
run './noexec' >/dev/null 2>&1
check "error: no execute permission 126" test $? -eq 126
run 'mylink no_source new' >/dev/null 2>h2
check "error: mylink missing source" grep -q no_source h2
run 'mydu no_dir' >/dev/null 2>h3
check "error: mydu missing directory" grep -q no_dir h3
if [ "$(id -u)" -ne 0 ]; then
    mkdir -p perm/closed && echo abc > perm/g && chmod 000 perm/closed
    out=$(run 'mydu perm' 2>/dev/null)
    check "error: mydu continues past an unreadable directory" grep -q 'Errors: 1' <<< "$out"
    chmod 755 perm/closed
else
    echo "SKIP  unreadable directory test (running as root)"
fi

echo "-----"
echo "PASS: $PASS  FAIL: $FAIL"
test "$FAIL" -eq 0
