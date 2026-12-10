# Source provenance and project continuity

## Related Ternfold repositories

This repository packages the standalone ISO C17 syntax analyzer deliverable (`COSC 303: Programming Language Design`, `BSCS 3-2`, Group 1, [afkDen/PPL_Group1_SyntaxAnalyzer](https://github.com/afkDen/PPL_Group1_SyntaxAnalyzer)) so it builds, runs, and packages independently while staying aligned with both sibling Ternfold repositories:

| Repository | Role | Reference checkpoint |
|---|---|---|
| [afkDen/PPL_Group1_LexicalAnalyzer](https://github.com/afkDen/PPL_Group1_LexicalAnalyzer) | Standalone Lexical Analyzer coursework (`Symbol Table.txt`, 28 keywords, 25 reserved names, 7+9 operators, 215-state trie DFA) | Release `lexical-submission-clean-2026-10-30`, commit `d44447034f3c0ef7de404a424dedc929843b4650` |
| [afkDen/PPL_Group1_SyntaxAnalyzer](https://github.com/afkDen/PPL_Group1_SyntaxAnalyzer) | Standalone Syntax Analyzer coursework (lossless `ternfold-symbol-table` v1 sequential token reader and recursive-descent/Pratt parser) | This repository (`COSC 303`, `BSCS 3-2`, Group 1) |
| [afkDen/ternfold](https://github.com/afkDen/ternfold) | Complete Ternfold 0.2.1 ISO C17 language, compiler, verified Core interpreter, runtime, and native C17 backend | Public release `v0.2.1` (`27a7b91300787704860c2caa653815ca450f81c9`), local `c17-foundation` (`fc54ce151b7ce31c713c0279a77639d4810aaa40`) |

Both upstream repositories (`afkDen/ternfold` and `afkDen/PPL_Group1_LexicalAnalyzer`) remain unchanged by coursework packaging here.

## Unmodified C17 core syntax and lexical files (SHA-256 verified)

The recursive-descent parser, AST arena, AST dumper, handwritten scanner, and name DFA retain their exact upstream C17 implementation bytes:

| File | Role | SHA-256 |
|---|---|---|
| `src/parser.c` | Recursive-descent and Pratt parser with panic recovery | `57448a0878d9e929eb2e538bb95394deee688f980e305660970da5bcc422982e` |
| `src/ast.c` | Arena allocator and owner-checked AST nodes | `3f2387a464590d353130b0ac998d3bdb7953a0504d4891f9d93b3a5a26a83653` |
| `src/ast_dump.c` | Deterministic schema v1 AST JSON and text writer | `1d6bbf8db7cfc7de399bb2134dc9c1d77e45175687f76b297034271fb56332f6` |
| `src/lexer.c` | Handwritten C17 lexical scanner | `56f95b1afba7ac2af47a03c27d74e6d53c932f59989dd22e79f7b34aeea07918` |
| `src/name_dfa.inc` | Fixed 215-state deterministic keyword/reserved trie | `62e5666caa33905f7d7fd63820bd419956bcfe43c0b3c6e9736f97494f882c41` |
| `src/source.c` | UTF-8 validation, line/scalar index, and allocator helpers | `a5762b2bfc8979094ab01f00f2f38c6adfa6fcfb2bac81d9703e379bb47b9c73` |
| `src/report.c` | Classroom and lossless two-column `Symbol Table.txt` writer | `aafae40099f67acdc2d454e5d579ca49db5dcd2eb5bf1ec4dd1e810d2aa8adfc` |
| `src/token_dump.c` | Schema v1 token stream inspection serializer | `2524aea27765d7e711cf71ff8ee9a51a5602bb403c1c927d33e333152127404a` |
| `src/diagnostics.c` | Diagnostic bag and schema v2 JSON/text renderer | `4fb746f48db50785034e8c9c661eb520cc2e0a332195c7138a515b22c05a7242` |

## Cross-platform C17 portability adaptations

Four strict ISO C17 portability fixes were applied relative to the upstream Windows-focused `v0.2.1` snapshot so GCC 13 (`ubuntu-24.04`) and Apple Clang (`macos-15`, `macos-15-intel`) build cleanly under `-std=c17 -Wall -Wextra -Werror -pedantic -Wconversion -Wshadow`:

| File | SHA-256 | Adaptation |
|---|---|---|
| `src/source_manager.c` | `121a0d2780caffa9b480307e8b32a7eb2ddec3f20c87c975579945502ab1389e` | Guard trailing `/`, `/.`, `.`, and `stat(...) != 0 || !S_ISREG(info.st_mode)` in POSIX `resolved_path()` before calling `realpath()`. |
| `src/machine_plan.c` | `4ffcd109f0c67508fcae767a0fee36f022e775e14fde4af4913652d9a8bc07ca` | Zero-initialize `TfDiagnosticLabel labels[2] = {0};` before assigning `labels[0]` for GCC `-Wmissing-braces`. |
| `src/resolve.c` | `3e633ab24e7e1b26346c10899a4d08c7a1a77b6ad9efa86afd4a09b2b11a6d39` | Place `return s->id;` on its own line for GCC `-Wmisleading-indentation`. |
| `src/backend/native_build.c`, `tests/test_native_build.c`, `tests/test_resolution.c`, `tests/test_type_store.c` | (`0ae18212...` in `native_build.c`) | Define `_DARWIN_C_SOURCE` alongside `_POSIX_C_SOURCE` / `_XOPEN_SOURCE` on `__APPLE__` so `mkdtemp` is declared under strict C17. |

## Coursework additions

- Added `include/ternfold/symbol_table.h` and `src/symbol_table.c`: lossless `ternfold-symbol-table` writer/atomic publisher and sequential one-token-at-a-time reader (`tf_symbol_table_next()`) with SHA-256 verification.
- Added `include/ternfold/visual_trace.h` and `src/visual_trace.c`: ASCII box-drawing AST tree formatter (`tf_visual_ast_tree_write()`) and 215-state trie DFA traversal inspector (`tf_visual_dfa_summary_write()`).
- Updated `src/compiler_main.c`: added `tokens --classroom-table DIR --parser-input FILE`, `tokens --trace-dfa`, `tokens --dfa-summary`, `parse-table FILE`, `ast --from-symbol-table FILE`, `--trace-tokens`, and `--tree`.
- Added `tests/test_symbol_table.c` and `tests/test_visual_trace.c`, extended `tests/test_tokens_cli.c`, and updated `tools/tfdev.c`, `tools/audit.c`, and `scripts/course_audit.c` for standalone coursework checks.
- Added `examples/syntax/*`, `scripts/run-syntax-demo.ps1`, `scripts/run-syntax-demo.sh`, `scripts/Run-Windows.cmd`, `scripts/Run-Mac.command`, cross-platform All-In-One packaging scripts (`package-syntax-analyzer.ps1`, `package-mac-payload.sh`, `assemble-all-in-one.sh`, `verify-*-*`), CI workflows, `CODE_WALKTHROUGH.md`, `COMMANDS.md`, `CUSTOM_DEMOS.md`, `VISUAL_TRAVERSALS.md`, and `docs/syntax-analyzer/*`.
- Removed internal development logs, historical Python scripts, and proposal PDFs from the standalone submission tree while keeping compiler documentation links self-contained.
