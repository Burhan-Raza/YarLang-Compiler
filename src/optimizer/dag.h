#ifndef YAAR_DAG_H
#define YAAR_DAG_H

#include "../ir/tac.h"
#include <iosfwd>
#include <map>
#include <string>
#include <vector>

// Directed Acyclic Graph of one basic block (value numbering).
//
//   * a leaf is the initial value of a variable or a constant,
//   * an interior node is an operator applied to its child nodes,
//   * identical sub-expressions (same operator, same children) share ONE node,
//     which is how the DAG exposes common sub-expressions,
//   * every node carries the list of variables that hold its value ("labels").
//
// The DAG is used in two ways:
//   print()   - shows the graph of a block (viva / debugging),
//   rewrite() - DAG-based local optimization: an instruction whose value is
//               already held by a live variable is replaced by a copy of it.
class BlockDAG {
public:
    struct Node {
        int id = 0;
        std::string op;                    // "leaf", "const" or an operator
        std::string value;                 // leaf name / constant text
        int left = -1, right = -1;
        std::vector<std::string> labels;   // variables assigned this value
        int uses = 0;                      // number of parents / consumers
    };

    // Builds the DAG for `block` (straight-line code) and, when `out` is given,
    // writes the rewritten block to it. Returns the number of instructions that
    // were replaced by a copy because their value already existed.
    int process(const std::vector<TACInstruction>& block, std::vector<TACInstruction>* out);

    const std::vector<Node>& nodes() const { return nodes_; }
    int sharedNodes() const { return shared_; }   // times an existing node was reused

    void print(std::ostream& os, const std::string& title) const;

    // DAG-based code generation for the block processed last: every interior
    // node is computed exactly once into a register, shared nodes stay in their
    // register until their last parent has used them, and each variable that
    // holds a node's value at the end of the block is stored. Returns the
    // number of target instructions emitted.
    int emitCode(std::ostream& os) const;

private:
    std::vector<Node> nodes_;
    std::map<std::string, int> index_;            // structural key -> node id
    std::map<std::string, int> current_;          // variable -> node holding its value now
    int shared_ = 0;
    int unique_counter_ = 0;

    int leaf(const std::string& operand);
    int make(const std::string& op, int l, int r, bool shareable, bool* reused);
    void assign(const std::string& var, int node);
    bool holdsValue(const std::string& var, int node) const;
    void reset();
};

// Splits TAC into basic blocks and prints the DAG of each one.
void printBlockDAGs(const std::vector<TACInstruction>& instrs, std::ostream& os);

// Prints DAG-generated target code (abstract load/store ISA with registers R0-R7)
// for every basic block, with the instruction count next to the TAC count.
void printDAGCodeGen(const std::vector<TACInstruction>& instrs, std::ostream& os);

// DAG-based optimization of a whole TAC program (block by block).
// `shared` receives the number of redundant computations replaced by copies.
std::vector<TACInstruction> dagOptimize(const std::vector<TACInstruction>& instrs, int* shared);

#endif // YAAR_DAG_H
