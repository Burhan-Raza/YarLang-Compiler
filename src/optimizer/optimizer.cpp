#include "optimizer.h"
#include "dag.h"
#include "dataflow.h"
#include <iostream>
#include <iomanip>
#include <cctype>
#include <sstream>
#include <unordered_set>
#include <algorithm>

bool Optimizer::isInteger(const std::string& s) const {
    if (s.empty()) return false;
    size_t start = (s[0] == '-' || s[0] == '+') ? 1 : 0;
    if (start == s.length()) return false;
    for (size_t i = start; i < s.length(); ++i) {
        if (!std::isdigit(s[i])) return false;
    }
    return true;
}

bool Optimizer::isFloat(const std::string& s) const {
    if (s.empty()) return false;
    size_t start = (s[0] == '-' || s[0] == '+') ? 1 : 0;
    bool has_dot = false;
    if (start == s.length()) return false;
    for (size_t i = start; i < s.length(); ++i) {
        if (s[i] == '.') {
            if (has_dot) return false;
            has_dot = true;
        } else if (!std::isdigit(s[i])) {
            return false;
        }
    }
    return has_dot;
}

bool Optimizer::isConstant(const std::string& s) const {
    if (s.empty()) return false;
    if (s.front() == '"' && s.back() == '"') return true;
    if (s.front() == '\'' && s.back() == '\'') return true;
    return isInteger(s) || isFloat(s);
}

bool Optimizer::passConstantFoldingAndPropagation(std::vector<TACInstruction>& instrs) {
    bool changed = false;
    std::unordered_map<std::string, std::string> const_map;

    for (auto& instr : instrs) {
        // Clear constant map across jump labels to remain safe across blocks
        if (instr.op == "LABEL" || instr.op == "GOTO" || instr.op == "IF_FALSE" ||
            instr.op == "IF_TRUE" || instr.op == "CALL") {
            const_map.clear();
            continue;
        }

        // Propagate known constants into arg1 and arg2
        if (const_map.find(instr.arg1) != const_map.end()) {
            instr.arg1 = const_map[instr.arg1];
            changed = true;
        }
        if (const_map.find(instr.arg2) != const_map.end()) {
            instr.arg2 = const_map[instr.arg2];
            changed = true;
        }

        // Fold binary integer/float operations
        if (isInteger(instr.arg1) && isInteger(instr.arg2)) {
            long long v1 = std::stoll(instr.arg1);
            long long v2 = std::stoll(instr.arg2);
            long long res = 0;
            bool folded = true;

            if (instr.op == "+") res = v1 + v2;
            else if (instr.op == "-") res = v1 - v2;
            else if (instr.op == "*") res = v1 * v2;
            else if (instr.op == "/" && v2 != 0) res = v1 / v2;
            else if (instr.op == "%" && v2 != 0) res = v1 % v2;
            else if (instr.op == "<") res = (v1 < v2) ? 1 : 0;
            else if (instr.op == "<=") res = (v1 <= v2) ? 1 : 0;
            else if (instr.op == ">") res = (v1 > v2) ? 1 : 0;
            else if (instr.op == ">=") res = (v1 >= v2) ? 1 : 0;
            else if (instr.op == "==") res = (v1 == v2) ? 1 : 0;
            else if (instr.op == "!=") res = (v1 != v2) ? 1 : 0;
            else if (instr.op == "&&") res = (v1 && v2) ? 1 : 0;
            else if (instr.op == "||") res = (v1 || v2) ? 1 : 0;
            else folded = false;

            if (folded) {
                instr.op = "=";
                instr.arg1 = std::to_string(res);
                instr.arg2 = "";
                const_map[instr.result] = instr.arg1;
                changed = true;
                continue;
            }
        }

        // Record simple assignment constants
        if ((instr.op == "=" || instr.op == "ASSIGN") && isConstant(instr.arg1)) {
            const_map[instr.result] = instr.arg1;
        } else {
            // Invalidate if target is reassigned non-constant
            const_map.erase(instr.result);
        }
    }

    return changed;
}

bool Optimizer::passCopyPropagation(std::vector<TACInstruction>& instrs) {
    bool changed = false;
    std::unordered_map<std::string, std::string> copy_map;

    for (auto& instr : instrs) {
        if (instr.op == "LABEL" || instr.op == "GOTO" || instr.op == "IF_FALSE" ||
            instr.op == "IF_TRUE" || instr.op == "CALL") {
            copy_map.clear();
            continue;
        }

        // Replace uses
        if (copy_map.find(instr.arg1) != copy_map.end()) {
            instr.arg1 = copy_map[instr.arg1];
            changed = true;
        }
        if (copy_map.find(instr.arg2) != copy_map.end()) {
            instr.arg2 = copy_map[instr.arg2];
            changed = true;
        }

        // Redefining a variable invalidates every copy that reads it
        // (e.g. after "x = y; y = y + 1;" x must no longer be replaced by y).
        if (!instr.result.empty()) {
            for (auto it = copy_map.begin(); it != copy_map.end();) {
                if (it->second == instr.result) it = copy_map.erase(it);
                else ++it;
            }
        }

        // Record copies
        if ((instr.op == "=" || instr.op == "ASSIGN") && !instr.arg1.empty() && instr.arg1[0] != '"' && instr.arg1[0] != '\'') {
            copy_map[instr.result] = instr.arg1;
        } else {
            copy_map.erase(instr.result);
        }
    }

    return changed;
}

bool Optimizer::passCommonSubexpressionElimination(std::vector<TACInstruction>& instrs) {
    bool changed = false;
    // Map expression "op arg1 arg2" -> temporary result variable
    std::unordered_map<std::string, std::string> expr_map;

    for (auto& instr : instrs) {
        if (instr.op == "LABEL" || instr.op == "GOTO" || instr.op == "IF_FALSE" ||
            instr.op == "IF_TRUE" || instr.op == "CALL" || instr.op == "RETURN") {
            expr_map.clear();
            continue;
        }

        // If target was used in an expression, invalidate
        if (!instr.result.empty()) {
            for (auto it = expr_map.begin(); it != expr_map.end();) {
                if (it->first.find(instr.result) != std::string::npos) {
                    it = expr_map.erase(it);
                } else {
                    ++it;
                }
            }
        }

        // Check binary expressions
        if (!instr.arg1.empty() && !instr.arg2.empty() && instr.op != "ARRAY_LOAD" && instr.op != "ARRAY_STORE") {
            std::string expr_key = instr.op + " " + instr.arg1 + " " + instr.arg2;
            if (expr_map.find(expr_key) != expr_map.end()) {
                // Reuse previously computed temporary
                instr.op = "=";
                instr.arg1 = expr_map[expr_key];
                instr.arg2 = "";
                changed = true;
            } else {
                expr_map[expr_key] = instr.result;
            }
        }
    }

    return changed;
}

bool Optimizer::passDeadCodeElimination(std::vector<TACInstruction>& instrs) {
    bool changed = false;
    std::unordered_map<std::string, int> use_count;

    // Count uses of all variables and temporaries
    for (const auto& instr : instrs) {
        if (!instr.arg1.empty() && !isConstant(instr.arg1)) {
            use_count[instr.arg1]++;
        }
        if (!instr.arg2.empty() && !isConstant(instr.arg2)) {
            use_count[instr.arg2]++;
        }
        // ARRAY_STORE keeps the stored value in its result field: that is a use
        if (instr.op == "ARRAY_STORE" && !instr.result.empty() && !isConstant(instr.result)) {
            use_count[instr.result]++;
        }
    }

    std::vector<TACInstruction> live_instrs;
    for (const auto& instr : instrs) {
        // Can eliminate temporary variable assignments if unused
        if ((instr.op == "=" || instr.op == "ASSIGN" || instr.op == "+" || instr.op == "-" ||
             instr.op == "*" || instr.op == "/" || instr.op == "%") &&
            !instr.result.empty() && instr.result[0] == 't') {
            if (use_count[instr.result] == 0) {
                // Unused temporary definition eliminated
                changed = true;
                continue;
            }
        }
        live_instrs.push_back(instr);
    }

    if (changed) {
        instrs = live_instrs;
    }
    return changed;
}

// ---------------------------------------------------------------------------
// Peephole optimization (machine-dependent / local clean-ups)
//   * algebraic simplification : x+0, 0+x, x-0, x*1, 1*x, x/1  ->  copy of x
//   * strength reduction       : x*2, 2*x                       ->  x+x
//   * self copy                : x = x                          ->  removed
//   * constant branch          : IF_FALSE 0 L -> GOTO L, IF_FALSE 1 L -> removed
//   * redundant jump           : GOTO L directly followed by LABEL L -> removed
// ---------------------------------------------------------------------------
bool Optimizer::passPeephole(std::vector<TACInstruction>& instrs) {
    bool changed = false;

    for (auto& in : instrs) {
        bool arith = (in.op == "+" || in.op == "-" || in.op == "*" || in.op == "/");
        if (!arith || in.arg2.empty() || in.result.empty()) continue;

        auto toCopy = [&](const std::string& src) {
            in.op = "=";
            in.arg1 = src;
            in.arg2 = "";
            stats.peephole_algebraic++;
            changed = true;
        };

        if (in.op == "+" && in.arg2 == "0" && !isConstant(in.arg1)) toCopy(in.arg1);
        else if (in.op == "+" && in.arg1 == "0" && !isConstant(in.arg2)) toCopy(in.arg2);
        else if (in.op == "-" && in.arg2 == "0" && !isConstant(in.arg1)) toCopy(in.arg1);
        else if (in.op == "*" && in.arg2 == "1" && !isConstant(in.arg1)) toCopy(in.arg1);
        else if (in.op == "*" && in.arg1 == "1" && !isConstant(in.arg2)) toCopy(in.arg2);
        else if (in.op == "/" && in.arg2 == "1" && !isConstant(in.arg1)) toCopy(in.arg1);
        else if (in.op == "*" && in.arg2 == "2" && !isConstant(in.arg1)) {
            in.op = "+"; in.arg2 = in.arg1;
            stats.peephole_strength++; changed = true;
        } else if (in.op == "*" && in.arg1 == "2" && !isConstant(in.arg2)) {
            in.op = "+"; in.arg1 = in.arg2;
            stats.peephole_strength++; changed = true;
        }
    }

    std::vector<TACInstruction> out;
    out.reserve(instrs.size());
    for (size_t i = 0; i < instrs.size(); ++i) {
        const TACInstruction& in = instrs[i];

        // x = x
        if ((in.op == "=" || in.op == "ASSIGN") && in.arg1 == in.result) {
            stats.peephole_jumps++; changed = true;
            continue;
        }

        // Branch on a constant condition
        if ((in.op == "IF_FALSE" || in.op == "IF_TRUE") && isInteger(in.arg1)) {
            bool cond_true = std::stoll(in.arg1) != 0;
            bool taken = (in.op == "IF_TRUE") ? cond_true : !cond_true;
            stats.peephole_jumps++; changed = true;
            if (taken) out.emplace_back("GOTO", "", "", in.result);
            continue;
        }

        // GOTO L immediately followed (possibly through other labels) by LABEL L
        if (in.op == "GOTO") {
            size_t j = i + 1;
            bool redundant = false;
            while (j < instrs.size() && instrs[j].op == "LABEL") {
                if (instrs[j].result == in.result) { redundant = true; break; }
                ++j;
            }
            if (redundant) {
                stats.peephole_jumps++; changed = true;
                continue;
            }
        }

        out.push_back(in);
    }
    if (out.size() != instrs.size()) instrs = out;
    return changed;
}

// ---------------------------------------------------------------------------
// Loop optimization: loop-invariant code motion (LICM)
//
// A loop is a LABEL (head) that is the target of a backward jump (tail).
// A computation is hoisted to just before the head when
//   * it is a side-effect free operation producing a temporary (no division by
//     a non-constant, no memory access, no call),
//   * its result temporary is defined exactly once in the whole program,
//   * every operand is a constant, is never assigned inside the loop, or has
//     itself been hoisted already,
//   * the loop is entered only by falling into its head (no outside jump
//     targets a label inside the loop) and contains no CALL.
// ---------------------------------------------------------------------------
static bool isTempName(const std::string& s) {
    if (s.size() < 2 || s[0] != 't') return false;
    for (size_t i = 1; i < s.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    return true;
}

static bool isJumpOp(const TACInstruction& in) {
    return in.op == "GOTO" || in.op == "IF_FALSE" || in.op == "IF_TRUE";
}

static bool definesResult(const TACInstruction& in) {
    return !in.result.empty() &&
           in.op != "LABEL" && in.op != "GOTO" && in.op != "IF_FALSE" &&
           in.op != "IF_TRUE" && in.op != "PARAM" && in.op != "PRINT" &&
           in.op != "RETURN" && in.op != "ARRAY_STORE";
}

bool Optimizer::hoistFromLoop(std::vector<TACInstruction>& instrs, size_t head, size_t tail) {
    std::unordered_map<std::string, size_t> label_pos;
    for (size_t i = 0; i < instrs.size(); ++i)
        if (instrs[i].op == "LABEL") label_pos[instrs[i].result] = i;

    // No calls inside, and nothing may jump into the middle of the loop.
    for (size_t i = head; i <= tail; ++i) {
        if (instrs[i].op == "CALL") return false;
        if (instrs[i].op == "LABEL" && instrs[i].result.rfind("func_", 0) == 0) return false;
    }
    for (size_t i = 0; i < instrs.size(); ++i) {
        if (!isJumpOp(instrs[i])) continue;
        auto it = label_pos.find(instrs[i].result);
        if (it == label_pos.end()) continue;
        bool target_in_loop = it->second >= head && it->second <= tail;
        bool source_in_loop = i >= head && i <= tail;
        if (target_in_loop && !source_in_loop) return false;
    }

    // Definitions inside the loop and across the whole program
    std::unordered_map<std::string, int> loop_defs, all_defs;
    for (size_t i = 0; i < instrs.size(); ++i) {
        bool def = definesResult(instrs[i]) || instrs[i].op == "ALLOC_ARRAY";
        if (!def) continue;
        all_defs[instrs[i].result]++;
        if (i >= head && i <= tail) loop_defs[instrs[i].result]++;
    }

    std::unordered_set<std::string> hoisted_results;
    std::vector<size_t> hoist_idx;

    auto invariantOperand = [&](const std::string& a) {
        if (a.empty() || isConstant(a)) return true;
        if (hoisted_results.count(a)) return true;
        return loop_defs.find(a) == loop_defs.end();
    };

    bool progress = true;
    while (progress) {
        progress = false;
        for (size_t i = head + 1; i <= tail; ++i) {
            const TACInstruction& in = instrs[i];
            if (hoisted_results.count(in.result)) continue;
            if (!isTempName(in.result) || all_defs[in.result] != 1) continue;

            bool pure = (in.op == "+" || in.op == "-" || in.op == "*" || in.op == "%" ||
                         in.op == "/" || in.op == "<" || in.op == "<=" || in.op == ">" ||
                         in.op == ">=" || in.op == "==" || in.op == "!=" || in.op == "&&" ||
                         in.op == "||" || in.op == "!" || in.op == "=");
            if (!pure) continue;
            if ((in.op == "/" || in.op == "%") && !(isInteger(in.arg2) && std::stoll(in.arg2) != 0))
                continue;
            if (in.arg1.empty() || !invariantOperand(in.arg1) || !invariantOperand(in.arg2))
                continue;
            if (in.arg1.front() == '"') continue; // leave string handling untouched

            hoisted_results.insert(in.result);
            hoist_idx.push_back(i);
            progress = true;
        }
    }
    if (hoist_idx.empty()) return false;

    std::sort(hoist_idx.begin(), hoist_idx.end());
    std::vector<TACInstruction> out;
    out.reserve(instrs.size());
    for (size_t i = 0; i < head; ++i) out.push_back(instrs[i]);
    for (size_t idx : hoist_idx) out.push_back(instrs[idx]);
    size_t k = 0;
    for (size_t i = head; i < instrs.size(); ++i) {
        if (k < hoist_idx.size() && hoist_idx[k] == i) { ++k; continue; }
        out.push_back(instrs[i]);
    }
    stats.licm_hoisted += static_cast<int>(hoist_idx.size());
    instrs.swap(out);
    return true;
}

bool Optimizer::passLoopInvariantCodeMotion(std::vector<TACInstruction>& instrs) {
    bool changed = false;
    bool again = true;
    int guard = 0;
    while (again && guard++ < 50) {
        again = false;
        std::unordered_map<std::string, size_t> label_pos;
        for (size_t i = 0; i < instrs.size(); ++i)
            if (instrs[i].op == "LABEL") label_pos[instrs[i].result] = i;

        for (size_t t = 0; t < instrs.size() && !again; ++t) {
            if (!isJumpOp(instrs[t])) continue;
            auto it = label_pos.find(instrs[t].result);
            if (it == label_pos.end() || it->second >= t) continue; // not a back edge
            size_t head = it->second;
            size_t tail = t;                       // furthest back edge to this head
            for (size_t u = t + 1; u < instrs.size(); ++u)
                if (isJumpOp(instrs[u]) && instrs[u].result == instrs[t].result) tail = u;
            if (hoistFromLoop(instrs, head, tail)) { again = true; changed = true; }
        }
    }
    return changed;
}

// DAG-based local optimization: build the DAG of every basic block; an
// instruction whose value is already held by a live variable becomes a copy.
// (Also catches a+b vs b+a and values reached through copies.)
bool Optimizer::passDAGValueNumbering(std::vector<TACInstruction>& instrs) {
    int shared = 0;
    std::vector<TACInstruction> rewritten = dagOptimize(instrs, &shared);
    if (shared == 0) return false;
    instrs.swap(rewritten);
    stats.dag_shared += shared;
    return true;
}

bool Optimizer::passGlobalDataFlow(std::vector<TACInstruction>& instrs) {
    DataFlowStats ds;
    std::vector<TACInstruction> out = dataflowOptimize(instrs, &ds);
    if (ds.constants_propagated == 0 && ds.dead_removed == 0) return false;
    instrs.swap(out);
    stats.global_const += ds.constants_propagated;
    stats.global_dead += ds.dead_removed;
    return true;
}

std::vector<TACInstruction> Optimizer::optimize(const std::vector<TACInstruction>& input) {
    std::vector<TACInstruction> result = input;
    stats = Stats();
    bool iterating = true;
    int iteration = 0;

    while (iterating && iteration < 10) {
        bool c1 = passConstantFoldingAndPropagation(result);
        bool c2 = passCopyPropagation(result);
        bool c3 = passCommonSubexpressionElimination(result);
        bool c4 = passDeadCodeElimination(result);
        bool c5 = passPeephole(result);
        bool c6 = passLoopInvariantCodeMotion(result);
        bool c7 = passDAGValueNumbering(result);
        bool c8 = passGlobalDataFlow(result);

        iterating = (c1 || c2 || c3 || c4 || c5 || c6 || c7 || c8);
        iteration++;
    }

    return result;
}

void Optimizer::printComparison(const std::vector<TACInstruction>& original,
                                const std::vector<TACInstruction>& optimized) const {
    std::cout << "\n========================================================" << std::endl;
    std::cout << "           CODE OPTIMIZATION METRICS REPORT             " << std::endl;
    std::cout << "========================================================" << std::endl;

    size_t orig_sz = original.size();
    size_t opt_sz = optimized.size();
    double reduction = 0.0;
    if (orig_sz > 0) {
        reduction = ((double)(orig_sz - opt_sz) / (double)orig_sz) * 100.0;
    }

    std::cout << "Original Instructions:  " << orig_sz << std::endl;
    std::cout << "Optimized Instructions: " << opt_sz << std::endl;
    std::cout << "Instructions Removed:   " << (orig_sz - opt_sz) << std::endl;
    std::cout << "Code Size Reduction:    " << std::fixed << std::setprecision(2) << reduction << " %" << std::endl;
    std::cout << "--------------------------------------------------------" << std::endl;
    std::cout << "Peephole  - algebraic simplifications: " << stats.peephole_algebraic << std::endl;
    std::cout << "Peephole  - strength reductions:       " << stats.peephole_strength << std::endl;
    std::cout << "Peephole  - jump/branch clean-ups:     " << stats.peephole_jumps << std::endl;
    std::cout << "Loop opt  - invariants hoisted:        " << stats.licm_hoisted << std::endl;
    std::cout << "DAG       - shared sub-expressions:    " << stats.dag_shared << std::endl;
    std::cout << "Global    - constants propagated:      " << stats.global_const << std::endl;
    std::cout << "Global    - dead definitions removed:  " << stats.global_dead << std::endl;
    std::cout << "--------------------------------------------------------" << std::endl;

    std::cout << "\n--- Optimized Three-Address Code ---" << std::endl;
    for (const auto& instr : optimized) {
        std::cout << instr.toString() << std::endl;
    }
}
