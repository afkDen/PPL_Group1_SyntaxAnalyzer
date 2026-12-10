#ifndef TERNFOLD_VISUAL_TRACE_H
#define TERNFOLD_VISUAL_TRACE_H

#include "ternfold/ast.h"

/* Writes an ASCII box-drawing tree representation of an immutable TfAst to
 * stream (LF line endings). Caller owns stream, flush, and close. */
TfStatus tf_visual_ast_tree_write(FILE *stream, const TfAst *ast, bool has_errors);

/* Writes a live inspection summary and sample state-transition traces of the
 * 215-state keyword/reserved trie DFA using tf_name_dfa_*() accessors. */
TfStatus tf_visual_dfa_summary_write(FILE *stream);

#endif
