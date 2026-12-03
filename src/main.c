#include "cli.h"
#include "coord_debug.h"
#include "gui.h"
#include "stdlib_spl.h"
#include "vm.h"

#include <stdio.h>
#include <string.h>

static int eval_spl_file(const char *path, int argc, char **argv) {
    SplVM *vm = spl_vm_new();
    if (!vm) {
        fprintf(stderr, "spl: failed to initialize VM\n");
        return 1;
    }

    spl_stdlib_set_args(argc, argv);
    spl_stdlib_register(vm);
    spl_gui_register(vm);

    SplValue out = spl_val_null();
    int rc = spl_eval_file(vm, path, &out);
    spl_val_release(out);

    int exit_code = 0;
    if (rc != 0 || spl_vm_had_error(vm)) {
        const char *err = spl_vm_error(vm);
        if (err && err[0] != '\0') {
            fprintf(stderr, "spl: %s\n", err);
        }
        exit_code = 1;
    }

    spl_vm_free(vm);
    return exit_code;
}

int main(int argc, char **argv) {
    bool has_debug = false;
    bool has_coord = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--debug") == 0) {
            has_debug = true;
        } else if (strcmp(argv[i], "--coord") == 0) {
            has_coord = true;
        }
    }
    if (has_debug && has_coord) {
        coord_debug_set_enabled(true);
    }
    return spl_cli_run(argc, argv, eval_spl_file);
}
