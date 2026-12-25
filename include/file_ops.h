#ifndef FILE_OPS_H
#define FILE_OPS_H

/* file, link and benchmark commands */
int cmd_mylink(int argc, char **argv);
int cmd_mysymlink(int argc, char **argv);
int cmd_myreadlink(int argc, char **argv);
int cmd_mychmod(int argc, char **argv);
int cmd_myumask(int argc, char **argv);
int cmd_myunlink(int argc, char **argv);
int cmd_unlinktest(int argc, char **argv);
int cmd_mycat_bench(int argc, char **argv);

#endif
