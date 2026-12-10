#include "ternfold/visual_trace.h"
#include "ternfold/parser.h"
#include "ternfold/lexer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t checks = 0;
static void check(bool ok, const char *expr, int line) {
    ++checks;
    if (!ok) {
        fprintf(stderr, "test_visual_trace.c:%d: failed: %s\n", line, expr);
        exit(1);
    }
}
#define CHECK(x) check((x), #x, __LINE__)

static char *read_stream(FILE *f) {
    long len;
    char *buf;
    CHECK(fflush(f) == 0);
    CHECK(fseek(f, 0, SEEK_END) == 0);
    len = ftell(f);
    CHECK(len >= 0 && (size_t)len < (size_t)1048576);
    buf = malloc((size_t)len + 1);
    CHECK(buf != NULL);
    CHECK(fseek(f, 0, SEEK_SET) == 0);
    CHECK(fread(buf, 1, (size_t)len, f) == (size_t)len);
    buf[len] = '\0';
    return buf;
}

static void test_valid_ast_tree(void) {
    static const char src_text[] =
        "fn add_one(x: Int) -> Int {\n"
        "    let y = x + 1;\n"
        "    if y > 0 { y } else { 0 }\n"
        "}\n";
    TfSource source = {0};
    TfLexResult lex = {0};
    TfParseResult *parsed = NULL;
    FILE *out = tmpfile();
    char *rendered;
    CHECK(out != NULL);
    CHECK(tf_source_init(&source, "sample.tfd", src_text, sizeof(src_text) - 1, NULL) == TF_OK);
    CHECK(tf_lex(&lex, &source, 100, NULL) == TF_OK);
    CHECK(tf_parse(&parsed, &lex, NULL, NULL) == TF_OK);
    CHECK(tf_visual_ast_tree_write(out, tf_parse_ast(parsed), false) == TF_OK);
    rendered = read_stream(out);
    CHECK(strstr(rendered, "AST Visual Tree (root=1, has_errors=false") != NULL);
    CHECK(strstr(rendered, "#1 PROGRAM") != NULL);
    CHECK(strstr(rendered, "FUNCTION add_one") != NULL);
    CHECK(strstr(rendered, "LET y") != NULL);
    CHECK(strstr(rendered, "BINARY op=PLUS") != NULL);
    CHECK(strstr(rendered, "IF [L3:") != NULL);
    free(rendered);
    CHECK(fclose(out) == 0);
    tf_parse_destroy(parsed);
    tf_lex_destroy(&lex);
    tf_source_destroy(&source);
}

static void test_recovery_ast_tree(void) {
    static const char src_text[] =
        "fn broken(x: Int -> Int {\n"
        "    let a = ;\n"
        "    if true { 1 }\n"
        "}\n"
        "fn ok() -> Int { 1 }\n";
    TfSource source = {0};
    TfLexResult lex = {0};
    TfParseResult *parsed = NULL;
    FILE *out = tmpfile();
    char *rendered;
    CHECK(out != NULL);
    CHECK(tf_source_init(&source, "broken.tfd", src_text, sizeof(src_text) - 1, NULL) == TF_OK);
    CHECK(tf_lex(&lex, &source, 100, NULL) == TF_OK);
    CHECK(tf_parse(&parsed, &lex, NULL, NULL) == TF_OK);
    CHECK(tf_diagnostic_bag_has_errors(tf_parse_diagnostics(parsed)));
    CHECK(tf_visual_ast_tree_write(out, tf_parse_ast(parsed), true) == TF_OK);
    rendered = read_stream(out);
    CHECK(strstr(rendered, "has_errors=true") != NULL);
    CHECK(strstr(rendered, "MISSING expected=RPAREN") != NULL);
    CHECK(strstr(rendered, "ERROR") != NULL);
    CHECK(strstr(rendered, "FUNCTION ok") != NULL);
    free(rendered);
    CHECK(fclose(out) == 0);
    tf_parse_destroy(parsed);
    tf_lex_destroy(&lex);
    tf_source_destroy(&source);
}

static void test_dfa_summary_and_errors(void) {
    FILE *out = tmpfile();
    char *rendered;
    CHECK(out != NULL);
    CHECK(tf_visual_dfa_summary_write(out) == TF_OK);
    rendered = read_stream(out);
    CHECK(strstr(rendered, "Name Trie DFA Summary: states=215") != NULL);
    CHECK(strstr(rendered, "=> FN (reserved=false)") != NULL);
    CHECK(strstr(rendered, "while") != NULL);
    CHECK(strstr(rendered, "=> IDENT (non-terminal prefix state") != NULL || strstr(rendered, "=> IDENT") != NULL);
    free(rendered);
    CHECK(fclose(out) == 0);

    CHECK(tf_visual_ast_tree_write(NULL, NULL, false) == TF_HOST_ERROR);
    CHECK(tf_visual_dfa_summary_write(NULL) == TF_HOST_ERROR);
}

int main(void) {
    test_valid_ast_tree();
    test_recovery_ast_tree();
    test_dfa_summary_and_errors();
    printf("visual_trace: %zu checks passed\n", checks);
    return 0;
}
