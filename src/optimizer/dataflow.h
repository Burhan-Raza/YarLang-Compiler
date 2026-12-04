#ifndef YAAR_DATAFLOW_H
#define YAAR_DATAFLOW_H

#include "../ir/tac.h"
#include <iosfwd>
#include <vector>

// Global (whole-program, across basic blocks) data-flow analysis on TAC.
//
//   Liveness (backward, may):   IN[B]  = USE[B] u (OUT[B] - DEF[B])
//                               OUT[B] = u IN[S] over successors S
//   Reaching definitions (forward, may):
//                               IN[B]  = u OUT[P] over predecessors P
//                               OUT[B] = GEN[B] u (IN[B] - KILL[B])
// both solved by iterating to a fixed point over the control-flow graph.
//
// Optimizations built on them:
//   * global constant propagation : a use whose every reaching definition is
//     the same constant assignment is replaced by that constant,
//   * global dead-code elimination: a side-effect-free definition whose
//     result is not live afterwards is removed.
//
// Safety: when the program contains a CALL, a callee may read or write any
// named variable, so only compiler temporaries are touched.

struct DataFlowStats {
    int constants_propagated = 0;
    int dead_removed = 0;
};

std::vector<TACInstruction> dataflowOptimize(const std::vector<TACInstruction>& instrs,
                                             DataFlowStats* stats);

// Prints, for every basic block: successors, USE/DEF, live-in/live-out and the
// definitions of each variable that reach the block entry.
void printDataFlow(const std::vector<TACInstruction>& instrs, std::ostream& os);

#endif // YAAR_DATAFLOW_H
