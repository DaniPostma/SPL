#ifndef SPL_CLI_H
#define SPL_CLI_H

#define SPL_VERSION "0.1.0"

typedef int (*spl_eval_file_fn)(const char *path, int argc, char **argv);

int spl_cli_run(int argc, char **argv, spl_eval_file_fn eval_file);
void spl_cli_print_help(void);
void spl_cli_print_version(void);
int spl_cli_initialize(const char *dir);
int spl_cli_update_core(void);

#endif /* SPL_CLI_H */
