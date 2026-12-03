#ifndef SPL_STDLIB_H
#define SPL_STDLIB_H

#include "vm.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Register all standard library modules and globals with the VM. */
void spl_stdlib_register(SplVM *vm);

/* Set command-line arguments exposed via sys.args(). */
void spl_stdlib_set_args(int argc, char **argv);

/* Import a baked-in library (e.g. "spl.backgrounds") into the VM.
 * Returns 0 on success, -1 if lib_name is unknown. */
int spl_stdlib_import(SplVM *vm, const char *lib_name);

#ifdef __cplusplus
}
#endif

#endif /* SPL_STDLIB_H */
