#include "ternfold/visual_trace.h"
#include "internal.h"

#include <stdlib.h>
#include <string.h>

enum { VISUAL_MAX_DEPTH = 192 };

typedef struct {
    TfNodeId id;
    const char *role;
} ChildRef;

static bool write_escaped(FILE *f, const unsigned char *bytes, size_t length, size_t limit) {
    size_t at = 0, emitted = 0;
    if (bytes == NULL) return true;
    while (at < length && emitted < limit) {
        uint32_t scalar = 0;
        size_t end = 0;
        unsigned char c = bytes[at];
        if (c == '\n') {
            if (fputs("\\n", f) == EOF) return false;
            ++at;
        } else if (c == '\r') {
            if (fputs("\\r", f) == EOF) return false;
            ++at;
        } else if (c == '\t') {
            if (fputs("\\t", f) == EOF) return false;
            ++at;
        } else if (c < 32 || c == 127) {
            if (fprintf(f, "\\x%02X", (unsigned)c) < 0) return false;
            ++at;
        } else {
            if (!tf_decode(bytes, length, at, &scalar, &end)) return false;
            if (fwrite(bytes + at, 1, end - at, f) != end - at) return false;
            at = end;
        }
        ++emitted;
    }
    if (at < length && fputs("...", f) == EOF) return false;
    return true;
}

static bool write_text_field(FILE *f, const char *prefix, TfAstText text) {
    if (fputs(prefix, f) == EOF) return false;
    return write_escaped(f, text.data, text.length, 48);
}

static bool write_span(FILE *f, const TfAst *ast, TfSpan span) {
    const TfSource *src = tf_ast_source(ast);
    TfLocation start = {0}, end = {0};
    if (src != NULL && src->valid &&
        tf_source_location(src, span.start, &start) &&
        tf_source_location(src, span.end, &end)) {
        return fprintf(f, " [L%zu:C%zu..L%zu:C%zu]",
                       start.line, start.column, end.line, end.column) >= 0;
    }
    return fprintf(f, " [%zu..%zu)", span.start, span.end) >= 0;
}

static size_t collect_children(const TfAstNode *n, ChildRef *out, size_t cap) {
    size_t count = 0;
#define ADD_ONE(child_id, label) do { \
    if ((child_id).index != 0 && count < cap) { \
        out[count++] = (ChildRef){(child_id), (label)}; \
    } \
} while (0)
#define ADD_LIST(node_list, label) do { \
    for (size_t i = 0; i < (node_list).count && count < cap; ++i) { \
        if ((node_list).items[i].index != 0) { \
            out[count++] = (ChildRef){(node_list).items[i], (label)}; \
        } \
    } \
} while (0)

    switch (n->kind) {
    case TF_AST_PROGRAM:
        ADD_LIST(n->as.program.declarations, NULL);
        break;
    case TF_AST_FUNCTION:
        ADD_LIST(n->as.function.parameters, "param");
        ADD_ONE(n->as.function.result_type, "returns");
        ADD_ONE(n->as.function.body, "body");
        break;
    case TF_AST_RECORD:
    case TF_AST_ENUM:
        ADD_LIST(n->as.aggregate.members, NULL);
        break;
    case TF_AST_MACHINE:
        ADD_ONE(n->as.machine.parameter, "param");
        ADD_ONE(n->as.machine.yields, "yields");
        ADD_ONE(n->as.machine.rejects, "rejects");
        ADD_LIST(n->as.machine.sections, NULL);
        break;
    case TF_AST_PARAMETER:
        ADD_ONE(n->as.parameter.type, "type");
        break;
    case TF_AST_VARIANT:
        ADD_LIST(n->as.variant.types, NULL);
        break;
    case TF_AST_TYPE_PATH:
        ADD_LIST(n->as.type_path.segments, NULL);
        ADD_LIST(n->as.type_path.arguments, "arg");
        break;
    case TF_AST_TYPE_FUNCTION:
        ADD_LIST(n->as.type_function.parameters, "param");
        ADD_ONE(n->as.type_function.result, "returns");
        break;
    case TF_AST_PATH:
        ADD_LIST(n->as.path.segments, NULL);
        break;
    case TF_AST_GROUP:
        ADD_ONE(n->as.group.expression, NULL);
        break;
    case TF_AST_LIST:
        ADD_LIST(n->as.list.elements, NULL);
        break;
    case TF_AST_UNARY:
        ADD_ONE(n->as.unary.operand, "operand");
        break;
    case TF_AST_BINARY:
        ADD_ONE(n->as.binary.left, "left");
        ADD_ONE(n->as.binary.right, "right");
        break;
    case TF_AST_CALL:
        ADD_ONE(n->as.call.callee, "callee");
        ADD_LIST(n->as.call.arguments, "arg");
        break;
    case TF_AST_ARGUMENT:
        ADD_ONE(n->as.argument.value, NULL);
        break;
    case TF_AST_PROJECT:
        ADD_ONE(n->as.project.base, "base");
        break;
    case TF_AST_BLOCK:
        ADD_LIST(n->as.block.statements, "stmt");
        ADD_ONE(n->as.block.final_expression, "final");
        break;
    case TF_AST_LET:
        ADD_ONE(n->as.binding.type, "type");
        ADD_ONE(n->as.binding.value, "value");
        break;
    case TF_AST_IF:
        ADD_ONE(n->as.conditional.condition, "cond");
        ADD_ONE(n->as.conditional.then_block, "then");
        ADD_ONE(n->as.conditional.else_block, "else");
        break;
    case TF_AST_MATCH:
        ADD_ONE(n->as.matching.value, "value");
        ADD_LIST(n->as.matching.arms, "arm");
        break;
    case TF_AST_ARM:
        ADD_ONE(n->as.arm.pattern, "pattern");
        ADD_ONE(n->as.arm.body, "body");
        break;
    case TF_AST_CLOSURE:
        ADD_LIST(n->as.closure.parameters, "param");
        ADD_ONE(n->as.closure.result_type, "returns");
        ADD_ONE(n->as.closure.body, "body");
        break;
    case TF_AST_FOR:
        ADD_ONE(n->as.loop.iterable, "in");
        ADD_ONE(n->as.loop.body, "body");
        break;
    case TF_AST_INPUT:
        ADD_ONE(n->as.input.type, "type");
        break;
    case TF_AST_OUTPUT:
        ADD_ONE(n->as.output.value, NULL);
        break;
    case TF_AST_STATE:
        ADD_ONE(n->as.state.type, "type");
        ADD_ONE(n->as.state.value, "init");
        break;
    case TF_AST_WRITER:
        ADD_ONE(n->as.writer.value, "value");
        break;
    case TF_AST_GUARD:
        ADD_ONE(n->as.guard.condition, "cond");
        ADD_ONE(n->as.guard.rejection, "else");
        break;
    case TF_AST_EMIT:
        ADD_ONE(n->as.emission.value, NULL);
        break;
    case TF_AST_PATTERN_VARIANT:
        ADD_ONE(n->as.pattern_variant.path, "path");
        ADD_LIST(n->as.pattern_variant.arguments, "arg");
        break;
    default:
        break;
    }
#undef ADD_ONE
#undef ADD_LIST
    return count;
}

static bool write_node_details(FILE *f, const TfAstNode *n) {
    switch (n->kind) {
    case TF_AST_MISSING:
        return fprintf(f, " expected=%s", tf_token_name(n->as.missing.expected)) >= 0;
    case TF_AST_IMPORT:
        return write_text_field(f, " \"", n->as.import_decl.path) &&
               write_text_field(f, "\" as ", n->as.import_decl.alias);
    case TF_AST_FUNCTION:
        return fputs(n->as.function.public_decl ? " pub " : " ", f) != EOF &&
               write_escaped(f, n->as.function.name.data, n->as.function.name.length, 48);
    case TF_AST_RECORD:
    case TF_AST_ENUM:
        return fputs(n->as.aggregate.public_decl ? " pub " : " ", f) != EOF &&
               write_escaped(f, n->as.aggregate.name.data, n->as.aggregate.name.length, 48);
    case TF_AST_MACHINE:
        return fputs(n->as.machine.public_decl ? " pub " : " ", f) != EOF &&
               write_escaped(f, n->as.machine.name.data, n->as.machine.name.length, 48);
    case TF_AST_PARAMETER:
        return write_text_field(f, " ", n->as.parameter.name);
    case TF_AST_VARIANT:
        return write_text_field(f, " ", n->as.variant.name);
    case TF_AST_PATH:
        if (n->as.path.name.length != 0) return write_text_field(f, " ", n->as.path.name);
        return true;
    case TF_AST_LITERAL:
    case TF_AST_PATTERN_LITERAL:
        if (fputs(" ", f) == EOF) return false;
        if (n->as.literal.negative && fputc('-', f) == EOF) return false;
        return write_escaped(f, n->as.literal.value.data, n->as.literal.value.length, 40) &&
               fprintf(f, " (%s)", tf_token_name(n->as.literal.token)) >= 0;
    case TF_AST_UNARY:
        return fprintf(f, " op=%s", tf_token_name(n->as.unary.op)) >= 0;
    case TF_AST_BINARY:
        return fprintf(f, " op=%s", tf_token_name(n->as.binary.op)) >= 0;
    case TF_AST_ARGUMENT:
        if (n->as.argument.named) return write_text_field(f, " ", n->as.argument.name) && fputc(':', f) != EOF;
        return fputs(" (positional)", f) != EOF;
    case TF_AST_PROJECT:
        return write_text_field(f, " .", n->as.project.name);
    case TF_AST_NEXT:
        return write_text_field(f, " next.", n->as.next.name);
    case TF_AST_LET:
        return n->as.binding.discard ? fputs(" _", f) != EOF : write_text_field(f, " ", n->as.binding.name);
    case TF_AST_FOR:
        return write_text_field(f, " ", n->as.loop.name);
    case TF_AST_INPUT:
        return write_text_field(f, " ", n->as.input.name) &&
               fputs(n->as.input.from_stdin ? " from stdin" : "", f) != EOF;
    case TF_AST_OUTPUT:
        return fputs(n->as.output.to_stdout ? " to stdout" : "", f) != EOF;
    case TF_AST_STATE:
        return write_text_field(f, " ", n->as.state.name);
    case TF_AST_WRITER:
        return write_text_field(f, " ", n->as.writer.name);
    case TF_AST_PATTERN_BINDER:
        return write_text_field(f, " ", n->as.binder.name);
    default:
        return true;
    }
}

static bool write_tree_node(FILE *f, const TfAst *ast, TfNodeId id, const char *role,
                            size_t depth, bool is_last, bool *more_at_depth) {
    const TfAstNode *n = tf_ast_get(ast, id);
    ChildRef stack_children[64];
    ChildRef *children = stack_children;
    size_t child_count = 0;
    bool ok = true;
    if (n == NULL) return false;

    for (size_t d = 1; d < depth; ++d) {
        if (fputs(more_at_depth[d] ? "|   " : "    ", f) == EOF) return false;
    }
    if (depth > 0) {
        if (fputs(is_last ? "\\-- " : "|-- ", f) == EOF) return false;
    }
    if (role != NULL && fprintf(f, "%s: ", role) < 0) return false;
    if (fprintf(f, "#%zu %s", n->id.index, tf_ast_kind_name(n->kind)) < 0) return false;
    if (!write_node_details(f, n)) return false;
    if (!write_span(f, ast, n->span)) return false;
    if (fputc('\n', f) == EOF) return false;

    if (depth >= VISUAL_MAX_DEPTH) {
        for (size_t d = 1; d <= depth; ++d) {
            if (fputs(more_at_depth[d] ? "|   " : "    ", f) == EOF) return false;
        }
        return fputs("\\-- [visual depth limit]\n", f) != EOF;
    }

    child_count = collect_children(n, stack_children, 64);
    if (child_count == 64 && tf_ast_count(ast) > 64) {
        size_t cap = tf_ast_count(ast) + 1;
        children = malloc(cap * sizeof *children);
        if (children == NULL) return false;
        child_count = collect_children(n, children, cap);
    }
    more_at_depth[depth] = depth == 0 ? false : !is_last;
    for (size_t i = 0; i < child_count; ++i) {
        if (!write_tree_node(f, ast, children[i].id, children[i].role,
                             depth + 1, i + 1 == child_count, more_at_depth)) {
            ok = false;
            break;
        }
    }
    if (children != stack_children) free(children);
    return ok;
}

TfStatus tf_visual_ast_tree_write(FILE *stream, const TfAst *ast, bool has_errors) {
    bool more_at_depth[VISUAL_MAX_DEPTH + 1] = {0};
    TfNodeId root;
    if (stream == NULL || ast == NULL || ferror(stream)) return TF_HOST_ERROR;
    root = tf_ast_root(ast);
    if (fprintf(stream, "AST Visual Tree (root=%zu, has_errors=%s, nodes=%zu)\n",
                root.index, has_errors ? "true" : "false", tf_ast_count(ast)) < 0) {
        return TF_HOST_ERROR;
    }
    if (root.index == 0) return ferror(stream) ? TF_HOST_ERROR : TF_OK;
    if (!write_tree_node(stream, ast, root, NULL, 0, true, more_at_depth)) {
        return TF_HOST_ERROR;
    }
    bool printed_missing_header = false;
    for (size_t i = 0; i < tf_ast_count(ast); ++i) {
        const TfAstNode *n = tf_ast_at(ast, i);
        if (n != NULL && n->kind == TF_AST_MISSING) {
            if (!printed_missing_header) {
                if (fputs("Recovered Missing Tokens:\n", stream) == EOF) return TF_HOST_ERROR;
                printed_missing_header = true;
            }
            if (fprintf(stream, "  |-- #%zu MISSING expected=%s",
                        n->id.index, tf_token_name(n->as.missing.expected)) < 0 ||
                !write_span(stream, ast, n->span) ||
                fputc('\n', stream) == EOF) {
                return TF_HOST_ERROR;
            }
        }
    }
    return ferror(stream) ? TF_HOST_ERROR : TF_OK;
}

static bool trace_sample_word(FILE *f, const char *word) {
    size_t state = 0;
    size_t len = strlen(word);
    TfNameDfaState info = {0};
    if (fprintf(f, "  %-10s : 0", word) < 0) return false;
    for (size_t i = 0; i < len; ++i) {
        state = tf_name_dfa_step(state, (unsigned char)word[i]);
        if (state == SIZE_MAX) {
            if (fprintf(f, " -'%c'-> IDENT_SINK", word[i]) < 0) return false;
        } else {
            if (fprintf(f, " -'%c'-> %zu", word[i], state) < 0) return false;
        }
    }
    if (state == SIZE_MAX || !tf_name_dfa_state(state, &info)) {
        return fputs(" => IDENT\n", f) != EOF;
    }
    if (info.terminal) {
        return fprintf(f, " => %s (reserved=%s)\n",
                       tf_token_name(info.kind),
                       info.reserved ? "true" : "false") >= 0;
    }
    return fprintf(f, " => IDENT (non-terminal prefix state %zu)\n", state) >= 0;
}

TfStatus tf_visual_dfa_summary_write(FILE *stream) {
    size_t total = tf_name_dfa_state_count();
    size_t keywords = 0, reserved = 0, non_terminal = 0;
    static const char *const samples[] = {
        "fn", "for", "from", "if", "else", "match", "machine",
        "next", "input", "output", "_", "while", "counter"
    };
    if (stream == NULL || ferror(stream)) return TF_HOST_ERROR;
    for (size_t i = 1; i < total; ++i) {
        TfNameDfaState s = {0};
        if (!tf_name_dfa_state(i, &s)) return TF_HOST_ERROR;
        if (!s.terminal) ++non_terminal;
        else if (s.reserved) ++reserved;
        else ++keywords;
    }
    if (fprintf(stream,
                "Name Trie DFA Summary: states=%zu (start=0, non_terminal=%zu, keyword_terminals=%zu, reserved_terminals=%zu)\n"
                "Sample Name Trie Transitions:\n",
                total, non_terminal, keywords, reserved) < 0) {
        return TF_HOST_ERROR;
    }
    for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); ++i) {
        if (!trace_sample_word(stream, samples[i])) return TF_HOST_ERROR;
    }
    return ferror(stream) ? TF_HOST_ERROR : TF_OK;
}
