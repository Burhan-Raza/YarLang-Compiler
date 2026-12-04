#ifndef YAAR_OPTIMIZER_H
#define YAAR_OPTIMIZER_H

#include "../ir/tac.h"
#include <vector>
#include <string>
#include <unordered_map>

class Optimizer {
private:
    bool passConstantFoldingAndPropagation(std::vector<TACInstruction>& instrs);
    bool passCopyPropagation(std::vector<TACInstruction>& instrs);
    bool passCommonSubexpressionElimination(std::vector<TACInstruction>& instrs);
    bool passDeadCodeElimination(std::vector<TACInstruction>& instrs);
    // Machine-dependent / local clean-ups (algebraic simplification,
    // strength reduction, redundant jumps and constant branches).
    bool passPeephole(std::vector<TACInstruction>& instrs);
    // Loop optimization: hoists loop-invariant computations out of loops.
    bool passLoopInvariantCodeMotion(std::vector<TACInstruction>& instrs);
    // Global optimization: reaching-definitions constant propagation and
    // liveness-based dead-code elimination across basic blocks.
    bool passGlobalDataFlow(std::vector<TACInstruction>& instrs);
    // DAG-based optimization (value numbering per basic block).
    bool passDAGValueNumbering(std::vector<TACInstruction>& instrs);
    bool hoistFromLoop(std::vector<TACInstruction>& instrs, size_t head, size_t tail);

    bool isInteger(const std::string& s) const;
    bool isFloat(const std::string& s) const;
    bool isConstant(const std::string& s) const;

public:
    Optimizer() = default;

    // Per-technique counters, filled in by optimize() and shown by printComparison().
    struct Stats {
        int peephole_algebraic = 0;   // x+0, x*1, x/1, x-0 -> copy
        int peephole_strength = 0;    // x*2 -> x+x
        int peephole_jumps = 0;       // redundant GOTO / constant branch / self copy
        int licm_hoisted = 0;         // instructions moved out of loops
        int dag_shared = 0;           // computations replaced via DAG node sharing
        int global_const = 0;         // uses replaced by constants (reaching definitions)
        int global_dead = 0;          // dead definitions removed (liveness)
    };
    Stats stats;

    std::vector<TACInstruction> optimize(const std::vector<TACInstruction>& input);
    void printComparison(const std::vector<TACInstruction>& original,
                         const std::vector<TACInstruction>& optimized) const;
};

#endif // YAAR_OPTIMIZER_H
