# Acknowledgements and declarations

## External tools and libraries
| Tool | Used for | Licence / source |
|---|---|---|
| GNU Flex 2.6.4 | generates the lexer from `lexer.l` | BSD-style |
| GNU Bison 3.8.2 | generates the LALR(1) parser from `parser.y` | GPL with parser exception |
| GCC / g++ (C++17), GNU Make | build | GPL |
| SPIM / MARS | optional: run the generated MIPS `.s` files | free simulators |
| Three.js (web workbench only) | 3D/visual part of the browser UI in `web/` | MIT |

## Textbook / course references
Aho, Lam, Sethi, Ullman — *Compilers: Principles, Techniques, and Tools* (2nd ed.):
LR/LALR/CLR construction (ch. 4), SDD/SDT (ch. 5), basic blocks and DAGs (ch. 8), data-flow analysis and
loop optimization (ch. 9), register allocation and peephole optimization (ch. 8).
The grammars `slr-fail` and `lalr-fail` are the classic textbook examples.

## AI assistance
An AI coding assistant (Claude) was used as a learning/debugging aid and to help draft parts of the code and
documentation. All group members are responsible for the whole project and must be able to explain
and defend every part of it. **Group members: please read the code, run the commands in README.md and
edit this statement so that it accurately describes your own use of AI.**
