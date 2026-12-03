#ifndef SPL_PARSER_H
#define SPL_PARSER_H

#include "ast.h"
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool had_error;
    int error_line;
    int error_col;
    char error_msg[512];
} SplParseResult;

/* Parse SPL source code into an AST_PROGRAM node, using filename for diagnostics.
 * Returns NULL on parse error (and populates result->error_msg if result != NULL).
 * Caller owns the returned AST and must free it with spl_ast_free().
 */
SplAstNode *spl_parse_with_file(const char *source, const char *filename, SplParseResult *result);

/* Parse SPL source code into an AST_PROGRAM node (uses "<spl>" as filename). */
SplAstNode *spl_parse(const char *source, SplParseResult *result);

#ifdef __cplusplus
}
#endif

#endif /* SPL_PARSER_H */
