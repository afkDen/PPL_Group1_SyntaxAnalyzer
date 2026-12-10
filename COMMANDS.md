# Command reference

This reference separates commands for prebuilt release bundles (no compiler required) from commands for building and testing from source.

## Prebuilt bundles (no compiler required)

Applies to `Ternfold_Syntax_Analyzer_All_In_One_2026-11-27.zip` (Windows x64, macOS ARM64, macOS Intel) and `Ternfold_Syntax_Analyzer_Windows_x64_2026-11-27.zip` (Windows x64). Extract the full archive to any folder or USB drive root before running commands from that extracted folder.

### Windows Command Prompt (CMD)

```bat
:: Run the default valid + invalid-recovery demonstration (pauses at end)
Run-Windows.cmd

:: Run non-interactively in batch mode
Run-Windows.cmd --batch

:: Run a custom .tfd file through the two-step Symbol Table pipeline
Run-Windows.cmd path\to\program.tfd
```

Inside `Ternfold_Syntax_Analyzer_Windows_x64_2026-11-27.zip`, `Run-Demo.cmd` accepts the same `--batch` and `<path.tfd>` arguments as `Run-Windows.cmd`.

### Windows PowerShell

```powershell
# Non-interactive demo (writes demo-output/)
./Run-Windows.cmd --batch

# Custom .tfd file
./Run-Windows.cmd .\source\examples\syntax\conditions.tfd

# Direct two-step CLI calls using the bundled Windows executable
./bin/windows-x64/ternfold.exe tokens source/examples/syntax/complete.tfd --classroom-table demo-output --parser-input demo-output/symbol-table.json > demo-output/tokens.txt
./bin/windows-x64/ternfold.exe parse-table demo-output/symbol-table.json --trace-tokens --json --diagnostics-json > demo-output/ast.json 2> demo-output/diagnostics.json
```

### macOS Terminal (Apple Silicon and Intel)

If macOS blocks double-clicking `Run-Mac.command` because binaries are unsigned, run it directly from Terminal in the extracted directory:

```sh
# Run default valid + invalid-recovery demo
./Run-Mac.command --batch

# Run a custom .tfd file
./Run-Mac.command path/to/program.tfd

# Verify every bundled file checksum
shasum -a 256 -c SHA256SUMS
```

Direct calls with the bundled macOS binary (`macos-arm64` or `macos-x64`):

```sh
./bin/macos-arm64/ternfold tokens source/examples/syntax/complete.tfd --classroom-table demo-output --parser-input demo-output/symbol-table.json > demo-output/tokens.txt
./bin/macos-arm64/ternfold parse-table demo-output/symbol-table.json --trace-tokens > demo-output/ast.txt 2> demo-output/token-stream-trace.txt
```

## Source builds and tests

Clone the repository or extract `Ternfold_Syntax_Analyzer_Source_2026-11-27.zip`.

### Windows PowerShell

Pass `-Compiler 'C:\path\to\clang.exe'` if Clang or GCC is not on `PATH`:

```powershell
# Check compiler and host environment
./scripts/build.ps1 environment

# Build bin/library + run full C17 unit, integration, and audit suites
./scripts/build.ps1 check

# Run AddressSanitizer + UndefinedBehaviorSanitizer suites
./scripts/build.ps1 sanitize

# Build build/ternfold.exe only
./scripts/build.ps1 build

# Run only the syntax/lexical/parser/Symbol Table/audit suites
./scripts/build.ps1 syntax-check
./scripts/build.ps1 syntax-sanitize
```

### Windows Command Prompt (CMD)

```bat
build.bat environment
build.bat check
build.bat sanitize
```

### macOS and Linux Terminal (`Clang` or `GCC`)

Set `CC=clang` or `CC=gcc` if the default `cc` points elsewhere:

```sh
sh scripts/build.sh environment
sh scripts/build.sh syntax-check
sh scripts/build.sh syntax-sanitize
sh scripts/build.sh build
```

## Demo runners and single-stage CLI commands

### One-command demo runners

```powershell
# Windows PowerShell: complete.tfd + invalid-recovery.tfd + token stream trace
./scripts/run-syntax-demo.ps1 -IncludeInvalid -TraceTokens

# Custom input and output directory
./scripts/run-syntax-demo.ps1 -InputFile path/to/program.tfd -OutDir custom-out -TraceTokens
```

```sh
# macOS / Linux
sh scripts/run-syntax-demo.sh examples/syntax/complete.tfd demo-output
```

### Decoupled two-step pipeline

Step 1 exports the classroom table (`Symbol Table.txt`) and the lossless parser input (`symbol-table.json`):

```sh
./build/ternfold tokens examples/syntax/complete.tfd \
  --classroom-table demo-output \
  --parser-input demo-output/symbol-table.json
```

Step 2 reads only `symbol-table.json` one token at a time and emits the AST and diagnostics:

```sh
./build/ternfold parse-table demo-output/symbol-table.json --trace-tokens
./build/ternfold parse-table demo-output/symbol-table.json --json --diagnostics-json
./build/ternfold ast --from-symbol-table demo-output/symbol-table.json --json
```

### Individual inspection and formatting commands

| Command | Purpose |
|---|---|
| `ternfold tokens FILE [--json] [--diagnostics-json] [--classroom-table DIR] [--parser-input FILE] [--trace-dfa]` | Scan tokens, optionally publish classroom/lossless tables, and stream DFA transitions on `stderr`. |
| `ternfold tokens --dfa-summary` | Print the 215-state keyword/reserved trie summary and sample transitions. |
| `ternfold parse-table FILE [--json \| --tree] [--diagnostics-json] [--trace-tokens]` | Stream tokens sequentially from `FILE` and emit text, JSON, or a visual box-drawing AST tree without touching `.tfd`. |
| `ternfold ast --from-symbol-table FILE [--json \| --tree] [--diagnostics-json] [--trace-tokens]` | Alias for `parse-table`. |
| `ternfold ast FILE [--json \| --tree] [--diagnostics-json]` | Lex and parse `FILE` directly in one step. |
| `ternfold fmt FILE [--check]` | Print canonically formatted source or verify formatting (`exit 1` if different). |
| `ternfold --help` | Print full CLI usage and exit codes. |

### CLI exit codes

| Exit code | Meaning |
|---:|---|
| `0` | Valid source or valid Symbol Table parsed with zero errors. |
| `1` | Diagnosed source, lexical, or syntax error (AST recovery tree still emitted). |
| `2` | Invalid CLI usage, missing/unreadable file, host I/O error, or tampered/corrupt Symbol Table JSON. |

## Targeted C test compilation

To compile and run a single test file directly (example on Windows PowerShell with `clang`):

```powershell
$cc = 'clang'
& $cc -std=c17 -Wall -Wextra -Werror -pedantic -Wconversion -Wshadow -g -Iinclude `
  src/source.c src/lexer.c src/report.c src/token_dump.c src/symbol_table.c `
  tests/test_symbol_table.c -o build/test-symbol-table-one.exe
./build/test-symbol-table-one.exe
```

```powershell
& $cc -std=c17 -Wall -Wextra -Werror -pedantic -Wconversion -Wshadow -g -Iinclude `
  src/source.c src/lexer.c src/report.c src/diagnostics.c src/ast.c src/parser.c `
  tests/test_parser.c -o build/test-parser-one.exe
./build/test-parser-one.exe
```

On POSIX (`macOS` / `Linux`), drop `.exe` and add `-D_POSIX_C_SOURCE=200809L` when compiling `tests/test_resolution.c` or `tests/test_source_manager.c` (plus `-D_DARWIN_C_SOURCE` on macOS).
