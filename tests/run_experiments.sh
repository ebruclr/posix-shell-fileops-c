#!/bin/bash

# experiments E1-E4; results go to results/
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SH="$ROOT/minishell"
OUT="$ROOT/results"
WORK="$(mktemp -d "$ROOT/exp.XXXXXX")" || exit 1
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$OUT"
export LC_ALL=C
TIMEFORMAT='%R,%U,%S'

[ -x "$SH" ] || { echo "run make first"; exit 1; }

{
    uname -a
    df -T "$ROOT"
    lscpu | grep -E 'Model name|^CPU\(s\)'
    free -h
    gcc --version | head -1
} > "$OUT/environment.txt"

# print "real,user,sys" of one minishell command
measure() {
    { time "$SH" -c "$1" > "$WORK/output" 2> "$WORK/errors"; } 2>&1
}

# E1: redirection order
mkdir "$WORK/e1"
e1() {
    ( cd "$WORK/e1" && rm -f ./* && : > exists && echo input_line > input.txt &&
      if [ "$2" = append.txt ]; then echo old > append.txt; fi &&
      "$SH" -c "$1" > term_out 2> term_err
      echo "command: $1"
      for f in term_out term_err "$2"; do
          [ "$f" = - ] && continue
          echo "  [$f] $(tr '\n' ';' < "$f")"
      done )
}
{
    e1 'ls exists missing' -
    e1 'ls exists missing > o.txt' o.txt
    e1 'ls exists missing >> append.txt' append.txt
    e1 'ls exists missing 2> e.txt' e.txt
    e1 'ls exists missing > a.txt 2>&1' a.txt
    e1 'ls exists missing 2>&1 > b.txt' b.txt
    e1 'cat < input.txt' -
    e1 'sh -c "echo three >&3" 3> fd3.txt' fd3.txt
    e1 'sh -c "echo nine >&9" 9> fd9.txt' fd9.txt
} > "$OUT/e1.txt"
echo "E1 done"

# make_tree DIR FILES DEPTH: empty files spread over nested dirs
make_tree() {
    local base="$1" n="$2" depth="$3" per i j d
    per=$((n / depth))
    d="$base"
    for ((i = 0; i < depth; i++)); do
        d="$d/d"
        mkdir -p "$d"
        for ((j = 0; j < per; j++)); do : > "$d/f$j"; done
    done
}

# E2: files and depth
echo "files,depth,run,real,user,sys,summary" > "$OUT/e2.csv"
for n in 1000 5000 20000; do
    for depth in 1 10 50; do
        t="$WORK/t_${n}_$depth"
        make_tree "$t" "$n" "$depth"
        for r in 1 2 3; do
            times=$(measure "mydu $t")
            echo "$n,$depth,$r,$times,$(tail -1 "$WORK/output")" >> "$OUT/e2.csv"
        done
    done
done
awk -F, 'NR > 1 { k = $1 "," $2; if (!(k in n)) o[++c] = k; n[k]++; r[k] += $4; u[k] += $5; s[k] += $6 }
         END { print "files,depth,real_mean,user_mean,sys_mean"
               for (i = 1; i <= c; i++) { k = o[i]
                   printf "%s,%.4f,%.4f,%.4f\n", k, r[k]/n[k], u[k]/n[k], s[k]/n[k] } }' \
    "$OUT/e2.csv" > "$OUT/e2_mean.csv"

# E2: errors from unreadable dirs
echo "unreadable_dirs,run,real,user,sys,summary" > "$OUT/e2_errors.csv"
for k in 0 1 5; do
    t="$WORK/err_$k"
    make_tree "$t" 1000 10
    for ((i = 1; i <= k; i++)); do mkdir "$t/closed$i"; chmod 000 "$t/closed$i"; done
    for r in 1 2 3; do
        times=$(measure "mydu $t")
        echo "$k,$r,$times,$(tail -1 "$WORK/output")" >> "$OUT/e2_errors.csv"
    done
    for ((i = 1; i <= k; i++)); do chmod 755 "$t/closed$i"; done
done
echo "E2 done"

# E3: inode tracking on/off
mkdir "$WORK/e3_linked" "$WORK/e3_plain"
head -c 1048576 /dev/zero > "$WORK/e3_linked/orig"
for i in 1 2 3 4; do ln "$WORK/e3_linked/orig" "$WORK/e3_linked/link$i"; done
head -c 1048576 /dev/zero > "$WORK/e3_plain/orig"
{
    for tree in linked plain; do
        echo "== $tree, tracking on";  "$SH" -c "mydu $WORK/e3_$tree"
        echo "== $tree, tracking off"; "$SH" -c "mydu -n $WORK/e3_$tree"
    done
} > "$OUT/e3.txt"
echo "E3 done"

# E4: copy methods (20 MiB source)
head -c 20971520 /dev/urandom > "$WORK/source"
echo "method,buffer,run,real,user,sys,correct" > "$OUT/e4.csv"
for exp in A:1 B:128 B:1024 B:8192 B:65536 C:1 D:128 D:1024 D:8192 D:65536; do
    m=${exp%:*}
    b=${exp#*:}
    for r in 1 2 3; do
        rm -f "$WORK/target"
        times=$(measure "mycat_bench -m $m -b $b $WORK/source $WORK/target")
        if cmp -s "$WORK/source" "$WORK/target"; then ok=yes; else ok=NO; fi
        if [ "$m" = C ]; then label=-; else label=$b; fi
        echo "$m,$label,$r,$times,$ok" >> "$OUT/e4.csv"
    done
    echo "E4 $m $b done"
done

awk -F, 'NR > 1 { k = $1 "," $2; if (!(k in n)) order[++c] = k
                  n[k]++; r[k] += $4; u[k] += $5; s[k] += $6 }
         END { print "method,buffer,real_mean,user_mean,sys_mean"
               for (i = 1; i <= c; i++) { k = order[i]
                   printf "%s,%.3f,%.3f,%.3f\n", k, r[k]/n[k], u[k]/n[k], s[k]/n[k] } }' \
    "$OUT/e4.csv" > "$OUT/e4_mean.csv"
echo "Results: $OUT"
