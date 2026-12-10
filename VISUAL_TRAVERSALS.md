# Visual traversals and algorithm traces

This guide pairs Mermaid state and parse diagrams with live CLI trace outputs so you can follow each stage of the Ternfold syntax analyzer step by step.

## 1. Lexical 215-state trie DFA

The scanner in `src/lexer.c` classifies identifiers, 28 keywords, 25 reserved names, and `_` character by character using the deterministic trie table in `src/name_dfa.inc`. It never calls `strcmp` or `strncmp`.

```mermaid
flowchart LR
    S0((State 0: start)) -->|'f'| S16((16: f))
    S0 -->|'m'| S46((46: m))
    S0 -->|'_'| S214((214: TF_UNDERSCORE))
    S16 -->|'n'| S21((21: TF_FN))
    S16 -->|'o'| S22((22: fo))
    S22 -->|'r'| S23((23: TF_FOR))
    S16 -->|'r'| S24((24: fr))
    S24 -->|'o'| S25((25: fro))
    S25 -->|'m'| S26((26: TF_FROM))
    S46 -->|'a'| S47((47: ma))
    S47 -->|'t'| S53((53: mat))
    S53 -->|'c'| S54((54: matc))
    S54 -->|'h'| S55((55: TF_MATCH))
    S47 -->|'c'| S48((48: mac))
    S48 -->|'h i n e'| S52((52: TF_MACHINE))
    S21 -->|"[a-zA-Z0-9_]"| SINK((IDENT_SINK))
    S23 -->|"[a-zA-Z0-9_]"| SINK
```

Run the live DFA trace on any `.tfd` file:

```powershell
./build/ternfold.exe tokens examples/syntax/complete.tfd --trace-dfa > demo-output/tokens.txt 2> demo-output/dfa-trace.txt
```

Excerpt from `demo-output/dfa-trace.txt` showing character-by-character transitions and `FINAL` classifications:

```text
DFA name offset=0 end=1 state=0 next=16 accept character="f" bytes=66
DFA name metadata vocabulary-terminal=false kind=IDENT reserved=false
DFA name offset=1 end=2 state=16 next=21 accept character="n" bytes=6E
DFA name metadata vocabulary-terminal=true kind=FN reserved=false
DFA name FINAL [0,2) FN reserved=false error= reason=terminal metadata at maximal name boundary
...
DFA name offset=10 end=11 state=0 next=102 accept character="I" bytes=49
DFA name offset=11 end=12 state=102 next=103 accept character="n" bytes=6E
DFA name offset=12 end=13 state=103 next=104 accept character="t" bytes=74
DFA name metadata vocabulary-terminal=true kind=IDENT reserved=true
DFA name FINAL [10,13) IDENT reserved=true error= reason=terminal metadata at maximal name boundary
```

You can also inspect the built-in 215-state trie summary and sample transitions directly:

```powershell
./build/ternfold.exe tokens --dfa-summary
```

## 2. Sequential Symbol Table state machine

The parser never opens `.tfd` files when invoked via `parse-table`. `TfSymbolTableReader` (`src/symbol_table.c`) steps through `symbol-table.json` one token object at a time:

```mermaid
stateDiagram-v2
    [*] --> OpenHeader: tf_symbol_table_reader_open()
    OpenHeader --> StreamToken: header keys verified up to tokens:[
    StreamToken --> StreamToken: tf_symbol_table_next() verifies index, gap, DFA, location, SHA-256
    StreamToken --> FinishVerify: "]" reached after TF_EOF
    FinishVerify --> [*]: tf_symbol_table_finish() confirms token_count, source_length, SHA-256
    OpenHeader --> RejectExit2: invalid format or schema_version
    StreamToken --> RejectExit2: tampered kind, reserved, gap, or coordinates
    FinishVerify --> RejectExit2: SHA-256 mismatch or missing TF_EOF
```

View the live token-by-token consumption trace:

```powershell
./build/ternfold.exe parse-table demo-output/symbol-table.json --trace-tokens > demo-output/ast.txt 2> demo-output/token-stream-trace.txt
Get-Content demo-output/token-stream-trace.txt -TotalCount 12
```

Each `[symbol-table #N]` line on `stderr` corresponds to one `tf_symbol_table_next()` call.

## 3. Visual AST box-drawing tree

Run `parse-table` or `ast` with `--tree` to print a hierarchical box-drawing tree with node IDs, operators, names, literals, and `L:C..L:C` source spans:

```powershell
./build/ternfold.exe parse-table demo-output/symbol-table.json --tree > demo-output/ast-tree.txt
```

Actual output excerpt from `examples/syntax/complete.tfd` (`fn square(x: Int) -> Int { x ^ 2 }`):

```text
AST Visual Tree (root=1, has_errors=false, nodes=469)
#1 PROGRAM [L1:C1..L124:C1]
|-- #2 FUNCTION square [L10:C1..L12:C2]
|   |-- param: #3 PARAMETER x [L10:C11..L10:C17]
|   |   \-- type: #4 TYPE_PATH [L10:C14..L10:C17]
|   |       \-- #5 PATH Int [L10:C14..L10:C17]
|   |-- returns: #6 TYPE_PATH [L10:C22..L10:C25]
|   |   \-- #7 PATH Int [L10:C22..L10:C25]
|   \-- body: #8 BLOCK [L10:C26..L12:C2]
|       \-- final: #11 BINARY op=CARET [L11:C5..L11:C10]
|           |-- left: #9 PATH [L11:C5..L11:C6]
|           |   \-- #10 PATH x [L11:C5..L11:C6]
|           \-- right: #12 LITERAL 2 (INT) [L11:C9..L11:C10]
```

## 4. Pratt precedence climbing trace

`expression(p, minimum)` (`src/parser.c:278-319`) parses prefix operators and primary nodes, then climbs while `binding_power(kind) >= minimum`. Exponent `^` uses power `8` on the left and recurses with `7`, making `^` right-associative while `*`, `div`, `/`, `%`, `+`, `-`, `++` recurse with `power + 1` (left-associative).

Trace for `2 ^ 3 ^ 2 + 10 * 3`:

```text
expression(min=0)
  left = 2
  peek '^' (power=8 >= 0) -> recurse expression(min=7)
    left = 3
    peek '^' (power=8 >= 7) -> recurse expression(min=7)
      left = 2
      peek '+' (power=5 < 7) -> stop
    inner = (3 ^ 2)
    peek '+' (power=5 < 7) -> stop
  left = (2 ^ (3 ^ 2))
  peek '+' (power=5 >= 0) -> recurse expression(min=6)
    left = 10
    peek '*' (power=6 >= 6) -> recurse expression(min=7) -> 3
    right = (10 * 3)
  result = ((2 ^ (3 ^ 2)) + (10 * 3))
```

## 5. Panic-mode error recovery traversal

When a statement or declaration fails, `expect()` (`src/parser.c:58-65`) emits a zero-width `MISSING` node and `recover()` (`src/parser.c:95-119`) wraps broken tokens in an `ERROR` node until reaching a safe boundary:

```mermaid
flowchart TD
    ERR[Unexpected token in declaration or block] --> REC[Start TF_AST_ERROR span]
    REC --> CHK{At top_boundary or EOF?}
    CHK -->|Yes| CLOSE[Emit zero-width MISSING for open brackets]
    CHK -->|No| DEP{Depth == 0 and at ';', '}', or let/input/output?}
    DEP -->|Yes| CLOSE
    DEP -->|No| BRK[Track '(', '[', '{' stack and consume token]
    BRK --> REC
    CLOSE --> CONT[Resume parsing next valid declaration or statement]
```

Inspect a recovered tree directly with `--tree`:

```powershell
./build/ternfold.exe parse-table demo-output/invalid-recovery/symbol-table.json --tree
```

The output shows `MISSING expected=RPAREN` inside broken functions alongside the intact `FUNCTION surviving_helper` subtree recovered afterward.
