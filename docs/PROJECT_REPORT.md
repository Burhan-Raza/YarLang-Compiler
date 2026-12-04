# YaarLang Compiler (`yaarc`) — Project Report

**Course:** CS 4031 — Compiler Construction, FAST-NUCES
**Group members:** `<Name 1 — Roll No>`, `<Name 2 — Roll No>`, `<Name 3 — Roll No>`  *(fill in before submission)*

All command outputs quoted here were produced by the real compiler and are stored
unedited in [`docs/generated/`](generated/). Re-create any of them with the command shown.

---

## 1. Overview and architecture

YaarLang is a small statically-typed language with Roman-Urdu keywords. `yaarc` is written
in C++17 (Flex + Bison for the generated front end) and implements every compiler phase.

```
source ─► Lexer ─► Parser (LALR) ─► AST ─► Semantic analysis ─► TAC ─► Optimizer ─► MIPS32 / VM
          flex      bison                    symbol tables            8 passes      reg-alloc + cost
```

| Phase | Source | Notes |
|---|---|---|
| Lexical analysis | `src/frontend/lexer.l` | Flex; keywords, literals, comments, line numbers |
| Syntax analysis | `src/frontend/parser.y` | Bison LALR(1); error recovery via `error` productions |
| AST | `src/ast/` | one node class per construct, `print()` for tree dump |
| Semantic analysis | `src/semantics/` | scoped symbol tables, type checking, function checks |
| Intermediate code | `src/ir/tac_generator.cpp` | three-address code |
| Optimization | `src/optimizer/` | see §6 |
| Code generation | `src/backend/mips_codegen.cpp` | MIPS32, linear-scan register allocation, cost model |
| Execution | `src/backend/vm_engine.cpp` | TAC virtual machine (used to verify optimizations) |

The course asks to *understand* parsing theory, so the repository also contains stand-alone
implementations of each technique (they operate on small grammars and on YaarLang itself):

| Technique | File | Command |
|---|---|---|
| Hand-written scanner + recursive-descent parser | `src/frontend/rd_parser.cpp` | `--tokens`, `--rdp`, `--rdp-tree` |
| LL(1): FIRST/FOLLOW/parse table | `src/frontend/ll1_analyzer.cpp` | `--ll1` |
| LR(0)/SLR(1)/LALR(1)/CLR(1) generator | `src/frontend/lr_generator.cpp` | `--lr <grammar> --lr-method …` |
| Operator-precedence parser | `src/frontend/op_precedence.cpp` | `--opp <grammar>` |
| SDD / SDT demo | `src/semantics/sdt_demo.cpp` | `--sdt "<expr>"` |

---

## 2. Lexical analysis

Token classes (see `docs/language_spec.md` for the full table): keywords (`sun yaar`,
`rakh yaar`, `bol yaar`, `agar yaar`, …), identifiers `[A-Za-z_][A-Za-z0-9_]*`, integer
`[0-9]+`, float `[0-9]+\.[0-9]+`, string `"…"`, char `'.'`, operators `+ - * / % == != < <= > >= && || !`,
punctuation `( ) { } [ ] ; , =`, and comments `// …`.

Longest-match (maximal munch) with rule priority is how Flex resolves `<=` vs `<` and
keywords vs identifiers; the hand-written scanner in `rd_parser.cpp` does the same by hand.
A real token dump: [`generated/tokens_01.txt`](generated/tokens_01.txt)
(`./bin/yaarc --tokens tests/valid/01_arithmetic.yaar`).

## 3. Syntax analysis

### 3.1 Grammar
The full BNF is in [`grammar_bnf.md`](grammar_bnf.md). YaarLang is a Type-2 (context-free)
language: nesting of blocks and expressions needs a stack, so no regular grammar suffices.

### 3.2 LL(1) analysis — `--ll1`
For top-down parsing the expression grammar is rewritten to remove left recursion
(`E → E + T | T` becomes `E → T E'`, `E' → + T E' | ε`) and the `if/else` rule is left-factored
into `ElsePart`. The analyzer computes FIRST, FOLLOW and the predictive table for the
resulting grammar (99 productions, 44 non-terminals) and reports **no conflicts**.
Output: [`generated/ll1_first_follow_table.txt`](generated/ll1_first_follow_table.txt).
`FOLLOW(ElsePart)` does not contain `warna`, which is what makes the dangling-else
deterministic (an `else` always binds to the nearest `if`).

### 3.3 Recursive-descent parser — `--rdp`
One function per non-terminal, predicted by the next token; panic-mode recovery
synchronises on `;` and `}`. It accepts the 7 valid programs, rejects the syntactically
invalid ones, and (correctly) accepts programs that are only *semantically* wrong — those
are caught in the next phase.

### 3.4 LR parsing — `--lr`
`lr_generator.cpp` builds canonical collections of items, closure/goto, and the
ACTION/GOTO tables for four methods and compares them:

| Grammar | LR(0) | SLR(1) | LALR(1) | CLR(1) | Lesson |
|---|---|---|---|---|---|
| `expr` (E→E+T\|T …) | 12 states, conflicts | **12 states OK** | 12 OK | 22 states | LALR merges CLR's 22 states into 12 |
| `slr-fail` (L = R, *R) | conflict | **conflict** | OK | OK (14 states) | SLR's FOLLOW sets are too coarse |
| `lalr-fail` | conflict | conflict | **conflict** | OK | merging states can create reduce/reduce |
| `dangling-else` | – | shift/reduce | – | – | needs precedence or grammar change |

Real outputs: `generated/lr_*.txt`. Shift-reduce trace of `id + id * id`:
[`generated/lr_expr_trace.txt`](generated/lr_expr_trace.txt).
The compiler's own parser (Bison) is LALR(1) — the same algorithm as `--lr-method lalr`.

### 3.5 Operator-precedence parsing — `--opp`
Computes LEADING/TRAILING, the precedence relation table (`<.`, `=.`, `.>`) and precedence
functions *f/g* from `%left/%right` declarations. For `E → E+E | E*E | (E) | id` the table
resolves the ambiguity (`*` binds tighter than `+`). Unary minus is a distinct terminal
(`neg`), the standard trick, because `-` is both binary and unary. Output:
[`generated/opp_expr.txt`](generated/opp_expr.txt), [`generated/opp_yaar_expr.txt`](generated/opp_yaar_expr.txt).

## 4. Semantic analysis

* **Symbol table:** a stack of scopes (`symbol_table.cpp`), each mapping name → type/kind;
  redeclaration in the same scope and use-before-declaration are errors.
* **Type checking rules** (`semantic_analyzer.cpp`):
  * *Type equivalence* is **name equivalence of primitive types** (`number`, `float`, `bool`, `string`, `char`): two types are equal only if identical.
  * *Implicit conversion:* only `number → float` widening in arithmetic/assignment; everything else (e.g. `string` to `number`) is an error.
  * Conditions of `agar/jab tak` must be `bool`; operands of `&& || !` must be `bool`; `%` needs integers.
  * Calls: function must exist, argument count and types must match; `de yaar` must return the declared type; `bas kar`/`agay chal` only inside loops.
  * There is no overloading and no polymorphism in YaarLang (documented design choice).
* **Syntax-directed definition / translation** — `./bin/yaarc --sdt "2 + 3 * (4 - 1) / 2.5"`:
  one grammar carries a *synthesized* attribute (`val`, `type`) evaluated bottom-up on the LALR parser (**S-attributed**), and the same translation is evaluated top-down by the
  recursive-descent parser with an inherited accumulator (**L-attributed**). Both orders give `5.6 : float`
  (int is widened to float where the types differ). Output: [`generated/sdt_demo.txt`](generated/sdt_demo.txt).
* Invalid programs (`tests/invalid/`) are rejected with line numbers: [`generated/invalid_tests.txt`](generated/invalid_tests.txt).

## 5. Intermediate code

Three-address code with temporaries `t0, t1, …`; instructions: `=`, binary/unary ops,
`LABEL/GOTO/IF_FALSE/IF_TRUE`, `PARAM/CALL/RETURN`, `RECEIVE` (binds the *i*-th actual argument
to a formal parameter at function entry), `ARRAY_LOAD/ARRAY_STORE`, `PRINT/READ`.
Basic blocks and the control-flow graph (with Graphviz export) are built in `basic_block.cpp`.

## 6. Optimization

| # | Technique | Where | Scope |
|---|---|---|---|
| 1 | Constant folding & propagation | `optimizer.cpp` | local |
| 2 | Copy propagation | `optimizer.cpp` | local |
| 3 | Common-sub-expression elimination | `optimizer.cpp` | local |
| 4 | Dead-code elimination | `optimizer.cpp` | local |
| 5 | Peephole: algebraic identities (`x+0`, `x*1`), strength reduction (`x*2 → x+x`), constant branches, redundant `GOTO` | `optimizer.cpp` | machine-independent peephole |
| 6 | Loop-invariant code motion | `optimizer.cpp` | loops (back-edge detection) |
| 7 | DAG value numbering per basic block (+ DAG code generation, `--dag`, `--dagcode`) | `dag.cpp` | local |
| 8 | Global data-flow: liveness + reaching definitions → global constant propagation, dead-store removal (`--dataflow`) | `dataflow.cpp` | global (CFG) |

The passes run to a fixed point. Safety: LICM never hoists out of loops containing a `CALL`;
with a `CALL` in the program, the global pass only touches temporaries.

**Worked example** — `tests/valid/08_optimizations.yaar` (folding `2*3+4`, repeated `a+b`,
`n*2+0`, and the invariant `a*b` inside a loop):

```
Original Instructions:  37
Optimized Instructions: 20      (-45.95 %)
LICM: 1 invariant hoisted   Global: 7 constants propagated, 9 dead definitions removed
```
Both versions print `10 22 33 10 118` (checked with `--no-opt`). Full dump:
[`generated/all_phases_08_optimizations.txt`](generated/all_phases_08_optimizations.txt).

## 7. Target machine and code generation

**Target:** MIPS32 (SPIM/MARS syntax) — 32-bit RISC, load/store architecture, 32 registers.
Used subset: `li la lw sw move add sub mul div mflo rem sll slt/sle/sgt/sge/seq/sne beq bne j jal jr syscall`.
Registers: `$t0–$t7`, `$s0–$s7` allocatable; `$t8/$t9` scratch; `$a0–$a3` arguments; `$v0` result and syscall code.

**Register allocation** — linear scan over live intervals of temporaries
(interval extended across loop back-edges; temporaries live across a `CALL` are spilled because the
callee may clobber registers; when registers run out the interval ending last is spilled).
Named variables live in memory (`.data`).

**Instruction cost model** (static): register ops / `li` / `move` / branches = 1; `lw sw la jal` = 2; `mul` = 3; `div rem` = 6.
`--mips` prints the register assignment and the cost with and without allocation, e.g. for `04_loops.yaar`:
8 temporaries, all in registers, cost **138 → 107 (−22.5 %)**. For `08_optimizations.yaar`: cost 81 → 67.
Output: [`generated/mips_07_fibonacci.txt`](generated/mips_07_fibonacci.txt).

**Calling convention:** caller evaluates all arguments, then moves the first four into `$a0–$a3`
and `jal`s; the callee's first instructions (`RECEIVE`) store them into its parameter variables;
the result comes back in `$v0`. (Limits: ≤4 arguments in MIPS output; variables are static, so recursion keeps no per-call locals.)

## 8. Testing

```
make && make test
```
* 8 valid programs run end-to-end; for each, **optimized and unoptimized VM output are identical**, and the
  MIPS output (with and without register allocation) was cross-checked against the VM with a small
  throw-away MIPS interpreter used only during development (not part of the repository; load the `.s` file in MARS/SPIM to check it yourself).
* 5 invalid programs must be rejected with exit code 1 (`make test` fails otherwise).
* Textbook results reproduced: expression grammar 12/12/12/22 LR(0)-SLR-LALR-CLR states,
  `slr-fail` conflicts under SLR but not LALR, `lalr-fail` conflicts under LALR but not CLR.

## 9. Known limitations (honest list)
* The browser workbench (`web/`) uses a separate JavaScript re-implementation of the pipeline; the CLI `yaarc` is the reference and contains all optimizations of §6.
* At most 4 function arguments in MIPS output (`$a0–$a3`).
* Variables are static (no stack frames), so a recursive function that modifies its own parameters or locals can overwrite its caller's values; the VM keeps the *arguments* per call, but locals are global.
* The SDT demo handles arithmetic expressions only (it demonstrates the method; the full compiler does attribute evaluation in `semantic_analyzer.cpp`).

## 10. Tools, references and AI assistance
See [`../ACKNOWLEDGEMENTS.md`](../ACKNOWLEDGEMENTS.md).
