# Code walkthrough

This guide traces the Ternfold C17 syntax analyzer from the CLI entry point in `src/compiler_main.c` through lexical scanning, serialized Symbol Table streaming, recursive-descent and Pratt parsing, AST arena allocation, and diagnostic formatting.

## Repository layout

| Path | Role |
|---|---|
| `include/ternfold/` | Public C17 headers (`lexer.h`, `symbol_table.h`, `parser.h`, `ast.h`, `ast_dump.h`, `visual_trace.h`, `diagnostics.h`, `source_manager.h`, `token_dump.h`, `allocator.h`). |
| `src/compiler_main.c` | CLI driver dispatching `tokens`, `parse-table`, `ast`, `check`, `plan`, `core`, `run`, `emit-c`, `build`, `repl`, `replay`, `fmt`, and `lsp`. |
| `src/source.c`, `src/source_manager.c` | UTF-8 validation, line/column indexing, canonical path resolution, and source caching. |
| `src/lexer.c`, `src/name_dfa.inc`, `src/report.c`, `src/token_dump.c` | Handwritten lexical scanner, 215-state trie DFA, two-column `Symbol Table.txt` writer, and token dumper. |
| `src/symbol_table.c` | Lossless `ternfold-symbol-table` v1 writer and sequential one-token-at-a-time reader (`tf_symbol_table_next()`). |
| `src/parser.c`, `src/ast.c`, `src/ast_dump.c`, `src/visual_trace.c` | Handwritten recursive-descent and Pratt parser, arena-backed AST nodes, AST text/JSON serializer, and visual tree/DFA printer. |
| `src/diagnostics.c` | Diagnostic bag, validation rules, text underline renderer, and JSON schema v2 serializer. |
| `examples/syntax/` | Coursework `.tfd` programs covering valid constructs (`complete.tfd`, `input-output.tfd`, `declarations.tfd`, `expressions.tfd`, `conditions.tfd`, `loops.tfd`) and invalid cases (`invalid-recovery.tfd`, `invalid-expressions.tfd`, `invalid-declarations.tfd`). |
| `tests/` | C17 unit, CLI, fuzz, OOM, and end-to-end test suites (`test_symbol_table.c`, `test_parser.c`, `test_tokens_cli.c`, `test_ast_dump.c`, `test_diagnostics.c`, `test_examples.c`). |
| `scripts/`, `tools/` | Native C17 build driver (`tools/tfdev.c`), repo/course audits (`tools/audit.c`, `scripts/course_audit.c`), demo runners, and cross-platform packaging scripts. |
| `docs/syntax-analyzer/` | Grammar, predictive parsing table, Mermaid transition diagrams, error recovery notes, demo row index, and negative test catalog. |

## End-to-end execution flow

The two-step syntax pipeline separates lexical analysis from parsing with an on-disk Symbol Table file (`symbol-table.json`):

```text
source.tfd
  -> ternfold tokens ... --classroom-table OUT_DIR --parser-input symbol-table.json
     1. tf_source_manager_load()        [src/source_manager.c:501]
     2. tf_lex()                        [src/lexer.c:448]
     3. tf_report_publish_classroom()   [src/report.c:280]  -> Symbol Table.txt
     4. tf_symbol_table_publish()       [src/symbol_table.c:388] -> symbol-table.json

symbol-table.json
  -> ternfold parse-table symbol-table.json [--json] [--diagnostics-json] [--trace-tokens]
     1. parse_symbol_table_mode()       [src/compiler_main.c:173-246]
     2. tf_symbol_table_load()          [src/symbol_table.c:1817]
          calls tf_symbol_table_reader_open()  [src/symbol_table.c:1316]
          loops tf_symbol_table_next()         [src/symbol_table.c:1332]
          calls tf_symbol_table_finish()       [src/symbol_table.c:1701]
     3. tf_parse()                      [src/parser.c:509-529]
     4. tf_ast_dump_write()             [src/ast_dump.c:81]
     5. tf_diagnostic_bag_write()       [src/diagnostics.c:410]
```

## Module-by-module guide

### 1. CLI dispatch (`src/compiler_main.c`)

- `main()` (`src/compiler_main.c:248-447`) parses subcommands and flags. Lines `302-325` handle `parse-table FILE` and `ast --from-symbol-table FILE`, calling `parse_symbol_table_mode()`.
- `parse_symbol_table_mode()` (`src/compiler_main.c:173-246`) allocates a `TfDiagnosticBag`, loads the Symbol Table file through `tf_symbol_table_load()` (never opening the `.tfd` source or calling `tf_lex()`), handles source-invalid tables (`E001`-`E003`) at lines `194-212`, rejects malformed or tampered tables with exit code `2` at lines `213-225`, and otherwise invokes `tf_parse()`, `tf_ast_dump_write()`, and `tf_diagnostic_bag_write()`.
- Lines `402-446` implement direct `tokens` and `ast` modes, writing `Symbol Table.txt` (`--classroom-table`) and `symbol-table.json` (`--parser-input`).

### 2. Source loading and UTF-8 validation (`src/source.c`, `src/source_manager.c`)

- `TfSource` (`include/ternfold/lexer.h:34-44`) holds immutable raw bytes, `scalar_offsets`, `line_scalars`, `valid` status, and any `TfDiagnostic` (`E001` invalid UTF-8, `E002` BOM, `E003` lone CR).
- `tf_source_init()` (`src/source.c:163`) and `tf_source_load()` (`src/source.c:187`) validate input bytes once in `validate_source()` (`src/source.c:121`).
- `tf_source_location()` (`src/source.c:245`) maps a byte offset to 1-based `line`, `column`, and tab-expanded `display_column` (`TfLocation`, `include/ternfold/lexer.h:25`).
- `tf_source_manager_load()` (`src/source_manager.c:501`) caches loaded files and guards path canonicalization in `resolved_path()` (`src/source_manager.c:65` on Windows, `:219` on POSIX).

### 3. Lexical scanning and classroom table (`src/lexer.c`, `src/name_dfa.inc`, `src/report.c`)

- `tf_lex()` (`src/lexer.c:448`) delegates to `tf_lex_trace()` (`src/lexer.c:299`) without a trace stream.
- Identifiers, keywords, reserved words, and `_` transition character by character through `tf_name_dfa_step()` over the 215-state trie in `src/name_dfa.inc` without calling `strcmp` or `strncmp`.
- Numbers use the explicit `NumberState` DFA (`number_step()` at `src/lexer.c:76`, `number_accept()` at `:97`). Quoted strings and characters decode UTF-8 escape sequences in `quoted()` (`src/lexer.c:206`). Operators match via `operator_pair()` (`:264`) and `operator_single()` (`:283`).
- `tf_report_publish_classroom()` (`src/report.c:280`) writes the two-column `Symbol Table.txt` (`TOKEN TYPE` and `LEXEME`) atomically via a sibling temporary file.

### 4. Lossless Symbol Table streaming (`include/ternfold/symbol_table.h`, `src/symbol_table.c`)

- `tf_symbol_table_write()` (`src/symbol_table.c:249`) and `tf_symbol_table_publish()` (`:388`) serialize `ternfold-symbol-table` schema v1, partitioning every byte of the source across `(gap, lexeme)` entries and recording `source_length` and `source_sha256`.
- `TfSymbolTableReader` (`src/symbol_table.c:435`) maintains a streaming JSON parser state, live `(byte, scalar, line, column, display_column)` counters, and an incremental SHA-256 context.
- `tf_symbol_table_reader_open()` (`:1316`) validates only the header keys up to `tokens:[` without pre-reading the token list.
- `tf_symbol_table_next()` (`:1332`) reads one `{...}` token record per call, verifies monotonic `index`, gap whitespace, DFA classification, UTF-8 payload, and live coordinates, and updates the SHA-256 accumulator.
- `tf_symbol_table_finish()` (`:1701`) checks closing `]}`, `TF_EOF`, exact `token_count`, `source_length`, and SHA-256 equality before initializing `TfSource` and `TfLexResult`.

### 5. Recursive-descent and Pratt parser (`src/parser.c`, `src/ast.c`, `src/ast_dump.c`)

- `Parser` (`src/parser.c:13-20`) wraps the `TfLexResult` cursor (`at`, `end`, `depth`, `failed`, `saw_error`, `interior_error`).
- `peek()` (`:23-26`) skips `TF_COMMENT_LINE` and `TF_COMMENT_BLOCK`. `eat()` (`:33`) matches optional tokens; `expect()` (`:58-65`) inserts a zero-width `TF_AST_MISSING` node and logs `E110` when a required token is absent.
- `recover()` (`:95-119`) implements non-interactive panic-mode synchronization, recording `TF_AST_ERROR` until `top_boundary()` (`:81-90`), `}`, `;`, or (`!top`) `let`/`input`/`output`, while closing unmatched `(`, `[`, `{` frames up to `options.nesting_limit`.
- Grammar routines:
  - `parse_module()` (`:493-507`) enforces imports before declarations and builds `TF_AST_PROGRAM`.
  - `declaration()` (`:396-469`) parses `import`, `fn` (enabling `io` only for root zero-arg `pub fn main`), `record`, `enum`, and `machine` (calling `machine_section()` at `:382-395` and checking `state -> next -> guard -> emit` order).
  - `block()` (`:350-381`) parses statements (`let`, `input`, `output`) via `statement()` (`:320-349`) followed by a mandatory final expression without a trailing semicolon.
  - `primary()` (`:205-260`) handles literals, paths, `next.cell`, `()`, `(expr)`, `[...]`, `{...}`, `if ... else`, `for ... in`, `fn` closures, and `match` arms.
  - `expression()` (`:278-319`) handles unary `-`/`!`, postfix calls (`(...)` with 2-token `named_argument()` lookahead at `:272-277`) and `.field` projections, and infix operators ordered by `binding_power()` (`:261-270`), diagnosing `E111` on chained comparisons and `E112` on mixed argument modes.
- `TfAst` (`src/ast.c:8`) arena-allocates `TfAstNode` values (`include/ternfold/ast.h:31-72`), and `tf_ast_dump_write()` (`src/ast_dump.c:81`) emits text or schema v1 JSON.

### 6. Diagnostics (`include/ternfold/diagnostics.h`, `src/diagnostics.c`)

- `tf_diagnostic_bag_create()` (`src/diagnostics.c:131`), `tf_diagnostic_bag_add()` (`:151`), and `tf_diagnostic_bag_lexer()` (`:225`) retain deep-copied records up to `diagnostic_cap` (default `100`).
- `tf_diagnostic_bag_write()` (`:410`) formats either human-readable lines with 1-based line numbers, column spans, and caret underlines (`TF_DIAG_TEXT`) or structured JSON schema v2 (`TF_DIAG_JSON`).

## Five-minute live code review route

1. Open `include/ternfold/symbol_table.h:24-79` and `src/compiler_main.c:173-246` to confirm `parse_symbol_table_mode()` reads only the Symbol Table JSON file via `tf_symbol_table_load()`.
2. Open `src/symbol_table.c:1332` (`tf_symbol_table_next()`) and `src/symbol_table.c:1701` (`tf_symbol_table_finish()`) to trace per-token coordinate and SHA-256 verification.
3. Open `src/parser.c` at `parse_module()` (`:493`), `declaration()` (`:396`), `statement()` (`:320`), `block()` (`:350`), `primary()` (`:205`), `expression()` (`:278`), and `recover()` (`:95`).
4. Cross-check `tests/test_symbol_table.c` and `tests/test_parser.c` to inspect automated non-bypass, tampering, recovery, and OOM tests.
