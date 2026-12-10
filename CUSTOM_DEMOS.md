# Custom demos and ad-hoc testing

You can test any `.tfd` program through the syntax analyzer without modifying `examples/syntax/complete.tfd` or `examples/syntax/invalid-recovery.tfd`.

## 1. Create a custom valid `.tfd` program

Save a file such as `my_program.tfd` anywhere on disk (file extension must be `.tfd`, UTF-8 without BOM, and LF `\n` line endings):

```text
// my_program.tfd
fn square(n: Int) -> Int {
    n * n
}

pub fn main() -> List[Text] {
    input user_name: Text from stdin;
    let seed: Int = 4;
    let total = square(seed) + 5;
    let label = if total > 10 { "large" } else { "small" };
    let grid = for row in [1, 2] {
        for col in [10, 20] { row + col }
    };
    output "User: " ++ user_name to stdout;
    output label to stdout;
    []
}
```

### Run it with a prebuilt bundle

From an extracted `All-In-One` or `Windows x64` archive:

```powershell
# Windows
./Run-Windows.cmd C:\path\to\my_program.tfd
```

```sh
# macOS
./Run-Mac.command /path/to/my_program.tfd
```

Both launchers write `Symbol Table.txt`, `symbol-table.json`, `token-stream-trace.txt`, `ast.txt`, `ast.json`, and `diagnostics.json` into `demo-output/` and exit `0`.

### Run it from a source build

```powershell
# Windows PowerShell
./scripts/run-syntax-demo.ps1 -InputFile C:\path\to\my_program.tfd -OutDir my-output -TraceTokens
```

```sh
# macOS / Linux
sh scripts/run-syntax-demo.sh /path/to/my_program.tfd my-output
```

## 2. Test custom syntax errors and recovery

Create `my_broken.tfd` containing deliberate syntax mistakes followed by a valid function:

```text
// my_broken.tfd
fn bad_header(x: Int -> Int {
    let a = ;
    if true { 1 }
}

fn surviving_fn(v: Int) -> Int {
    v + 1
}
```

Run the two-step pipeline directly:

```powershell
New-Item -ItemType Directory -Force my-broken-out | Out-Null
./build/ternfold.exe tokens my_broken.tfd --classroom-table my-broken-out --parser-input my-broken-out/symbol-table.json
./build/ternfold.exe parse-table my-broken-out/symbol-table.json --json > my-broken-out/ast.json 2> my-broken-out/diagnostics.txt
Get-Content my-broken-out/diagnostics.txt
```

Expected behavior:
- `parse-table` exits `1`.
- `my-broken-out/diagnostics.txt` prints 1-based line numbers (`2`, `3`, `4`) and descriptions (`error[E110]`).
- `my-broken-out/ast.json` contains `has_errors: true` and still preserves `surviving_fn` in `declarations` after `recover()` synchronizes at the top-level `fn` boundary.

## 3. Prove non-bypass Symbol Table consumption on a custom file

Verify that `parse-table` never reads `.tfd` bytes from disk:

```powershell
Copy-Item my_program.tfd temp_copy.tfd
./build/ternfold.exe tokens temp_copy.tfd --parser-input temp_table.json
Remove-Item temp_copy.tfd
./build/ternfold.exe parse-table temp_table.json --trace-tokens --json > temp_ast.json
```

`parse-table` succeeds (`exit 0`) even though `temp_copy.tfd` no longer exists.

To verify tampering detection, open a copy of `temp_table.json`, change any `"kind"` string (for example `"FN"` to `"LET"`) or alter `"source_sha256"`, and re-run `parse-table`: it exits `2` with an explicit integrity rejection.

## 4. Run a custom check on Windows line endings (CRLF vs LF)

Ternfold source validation rejects lone `\r` (`E003`), while `\r\n` (CRLF) is accepted. If an editor saves a `.tfd` file with a UTF-8 BOM (`E002`), re-save it as UTF-8 without BOM before running `tokens`.

## 5. Run targeted C unit tests

When modifying or verifying only the parser or Symbol Table reader, run the focused C suites instead of the full compiler build:

```powershell
# Syntax, Symbol Table, parser, AST dump, CLI, and audit only
./scripts/build.ps1 syntax-check
./scripts/build.ps1 syntax-sanitize
```
