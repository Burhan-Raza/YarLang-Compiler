#include "dataflow.h"
#include <algorithm>
#include <cctype>
#include <iostream>
#include <map>
#include <set>
#include <string>

namespace {

bool isIdent(const std::string& s) {
    if (s.empty()) return false;
    if (!(std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_')) return false;
    for (char c : s)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) return false;
    return s != "pakka" && s != "topi";
}

bool isTempName(const std::string& s) {
    if (s.size() < 2 || s[0] != 't') return false;
    for (size_t i = 1; i < s.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    return true;
}

// numeric / character constants (strings are deliberately not propagated)
bool isNumConst(const std::string& s) {
    if (s.empty()) return false;
    if (s.size() >= 3 && s.front() == '\'' && s.back() == '\'') return true;
    size_t i = (s[0] == '-' || s[0] == '+') ? 1 : 0;
    if (i == s.size()) return false;
    bool dot = false;
    for (; i < s.size(); ++i) {
        if (s[i] == '.') { if (dot) return false; dot = true; }
        else if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    return true;
}

bool definesVar(const TACInstruction& in) {
    if (in.result.empty()) return false;
    const std::string& op = in.op;
    return !(op == "LABEL" || op == "GOTO" || op == "IF_FALSE" || op == "IF_TRUE" || op == "PARAM" ||
             op == "PRINT" || op == "RETURN" || op == "ARRAY_STORE" || op == "ALLOC_ARRAY");
}

bool isPure(const TACInstruction& in) {
    const std::string& op = in.op;
    return op == "=" || op == "ASSIGN" || op == "+" || op == "-" || op == "*" || op == "/" || op == "%" ||
           op == "<" || op == "<=" || op == ">" || op == ">=" || op == "==" || op == "!=" ||
           op == "&&" || op == "||" || op == "!" || op == "ARRAY_LOAD";
}

// Calls f(std::string&) for every operand slot that is READ by the instruction.
template <typename F>
void forEachUse(TACInstruction& in, F f) {
    const std::string& op = in.op;
    if (op == "CALL" || op == "LABEL" || op == "GOTO" || op == "ALLOC_ARRAY" || op == "READ") return;
    if (op == "ARRAY_STORE") { f(in.arg2); f(in.result); return; }
    if (op == "ARRAY_LOAD") { f(in.arg2); return; }
    if (op == "IF_FALSE" || op == "IF_TRUE" || op == "PRINT" || op == "PARAM" || op == "RETURN") { f(in.arg1); return; }
    f(in.arg1);
    f(in.arg2);
}

struct Block {
    size_t begin = 0, end = 0;           // [begin, end)
    std::vector<int> succ, pred;
    std::set<std::string> use, def, live_in, live_out;
    std::map<std::string, std::set<int>> rin, rout;   // var -> defining instruction (-1 = program entry)
    bool entry = false, reached = false;
};

class Analysis {
public:
    explicit Analysis(const std::vector<TACInstruction>& code) : instrs(code) {
        for (const auto& in : instrs) if (in.op == "CALL") has_call = true;
        buildBlocks();
        liveness();
        reaching();
    }

    std::vector<TACInstruction> instrs;
    std::vector<Block> blocks;
    bool has_call = false;
    std::set<std::string> vars;

    void print(std::ostream& os) const;

private:
    void buildBlocks();
    void liveness();
    void reaching();
};

void Analysis::buildBlocks() {
    size_t n = instrs.size();
    std::vector<bool> leader(n + 1, false);
    if (n) leader[0] = true;
    for (size_t i = 0; i < n; ++i) {
        const std::string& op = instrs[i].op;
        if (op == "LABEL") leader[i] = true;
        if (op == "GOTO" || op == "IF_FALSE" || op == "IF_TRUE" || op == "RETURN") leader[i + 1] = true;
    }
    std::map<std::string, int> label_block;
    for (size_t i = 0; i < n;) {
        size_t j = i + 1;
        while (j < n && !leader[j]) ++j;
        Block b;
        b.begin = i; b.end = j;
        if (instrs[i].op == "LABEL") label_block[instrs[i].result] = static_cast<int>(blocks.size());
        blocks.push_back(b);
        i = j;
    }
    for (size_t bi = 0; bi < blocks.size(); ++bi) {
        Block& b = blocks[bi];
        const TACInstruction& last = instrs[b.end - 1];
        auto add = [&](int t) { b.succ.push_back(t); blocks[t].pred.push_back(static_cast<int>(bi)); };
        bool falls = bi + 1 < blocks.size();
        if (last.op == "GOTO") {
            auto f = label_block.find(last.result);
            if (f != label_block.end()) add(f->second);
        } else if (last.op == "IF_FALSE" || last.op == "IF_TRUE") {
            auto f = label_block.find(last.result);
            if (f != label_block.end()) add(f->second);
            if (falls) add(static_cast<int>(bi + 1));
        } else if (last.op == "RETURN") {
            // control returns to the caller
        } else if (falls) {
            add(static_cast<int>(bi + 1));
        }
    }
    for (size_t bi = 0; bi < blocks.size(); ++bi) {
        const TACInstruction& first = instrs[blocks[bi].begin];
        bool func = first.op == "LABEL" && first.result.rfind("func_", 0) == 0;
        if (bi == 0 || func || blocks[bi].pred.empty()) blocks[bi].entry = true;
    }
    for (auto& in : instrs) if (definesVar(in) && isIdent(in.result)) vars.insert(in.result);
}

void Analysis::liveness() {
    for (auto& b : blocks) {
        for (size_t i = b.begin; i < b.end; ++i) {
            TACInstruction in = instrs[i];
            forEachUse(in, [&](std::string& s) { if (isIdent(s) && !b.def.count(s)) b.use.insert(s); });
            if (definesVar(in) && isIdent(in.result)) b.def.insert(in.result);
        }
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t k = blocks.size(); k-- > 0;) {
            Block& b = blocks[k];
            std::set<std::string> out;
            for (int s : b.succ) out.insert(blocks[s].live_in.begin(), blocks[s].live_in.end());
            std::set<std::string> in = b.use;
            for (const auto& v : out) if (!b.def.count(v)) in.insert(v);
            if (out != b.live_out || in != b.live_in) { b.live_out = out; b.live_in = in; changed = true; }
        }
    }
}

void Analysis::reaching() {
    for (auto& b : blocks) if (b.entry) {
        b.reached = true;
        for (const auto& v : vars) b.rin[v] = {-1};
    }
    auto transfer = [&](Block& b, std::map<std::string, std::set<int>> st) {
        for (size_t i = b.begin; i < b.end; ++i)
            if (definesVar(instrs[i]) && isIdent(instrs[i].result)) st[instrs[i].result] = {static_cast<int>(i)};
        return st;
    };
    bool changed = true;
    int guard = 0;
    while (changed && guard++ < 1000) {
        changed = false;
        for (auto& b : blocks) {
            std::map<std::string, std::set<int>> in;
            bool any = false;
            if (b.entry) { for (const auto& v : vars) in[v] = {-1}; any = true; }
            for (int p : b.pred) {
                if (!blocks[p].reached) continue;
                any = true;
                for (const auto& kv : blocks[p].rout) in[kv.first].insert(kv.second.begin(), kv.second.end());
            }
            if (!any) continue;
            if (!b.reached) { b.reached = true; changed = true; }
            auto out = transfer(b, in);
            if (in != b.rin || out != b.rout) { b.rin = in; b.rout = out; changed = true; }
        }
    }
}

std::string setStr(const std::set<std::string>& s) {
    std::string r = "{";
    bool first = true;
    for (const auto& x : s) { r += (first ? "" : ",") + x; first = false; }
    return r + "}";
}

void Analysis::print(std::ostream& os) const {
    os << "\n========================================================\n";
    os << "   GLOBAL DATA-FLOW ANALYSIS (liveness + reaching defs)  \n";
    os << "========================================================\n";
    if (has_call)
        os << "(program contains CALLs: only temporaries are optimized, named variables are kept)\n";
    for (size_t bi = 0; bi < blocks.size(); ++bi) {
        const Block& b = blocks[bi];
        os << "B" << bi << " [instr " << b.begin << ".." << b.end - 1 << "]";
        if (instrs[b.begin].op == "LABEL") os << " " << instrs[b.begin].result << ":";
        os << "  succ:";
        for (int s : b.succ) os << " B" << s;
        os << "\n    USE=" << setStr(b.use) << "  DEF=" << setStr(b.def) << "\n";
        os << "    live-in=" << setStr(b.live_in) << "  live-out=" << setStr(b.live_out) << "\n";
        os << "    reaching definitions at entry:";
        bool any = false;
        for (const auto& kv : b.rin) {
            // show only variables that have a real definition reaching the block
            bool real = false;
            for (int d : kv.second) if (d >= 0) real = true;
            if (!real) continue;
            any = true;
            os << " " << kv.first << "<-{";
            bool f = true;
            for (int d : kv.second) { os << (f ? "" : ",") << (d < 0 ? std::string("entry") : "i" + std::to_string(d)); f = false; }
            os << "}";
        }
        if (!any) os << " none";
        os << "\n";
    }
}

} // namespace

std::vector<TACInstruction> dataflowOptimize(const std::vector<TACInstruction>& code, DataFlowStats* stats) {
    DataFlowStats local;
    if (code.empty()) { if (stats) *stats = local; return code; }

    // ---- global constant propagation (reaching definitions) -------------------
    {
        Analysis a(code);
        if (!a.has_call) {
            for (auto& b : a.blocks) {
                if (!b.reached) continue;
                std::map<std::string, std::set<int>> st = b.rin;
                for (size_t i = b.begin; i < b.end; ++i) {
                    forEachUse(a.instrs[i], [&](std::string& s) {
                        if (!isIdent(s)) return;
                        auto f = st.find(s);
                        if (f == st.end() || f->second.empty()) return;
                        std::string value;
                        for (int d : f->second) {
                            if (d < 0) return;
                            const TACInstruction& def = a.instrs[d];
                            if (!((def.op == "=" || def.op == "ASSIGN") && isNumConst(def.arg1))) return;
                            if (value.empty()) value = def.arg1;
                            else if (value != def.arg1) return;
                        }
                        s = value;
                        local.constants_propagated++;
                    });
                    if (definesVar(a.instrs[i]) && isIdent(a.instrs[i].result))
                        st[a.instrs[i].result] = {static_cast<int>(i)};
                }
            }
        }
        // continue with the rewritten code
        std::vector<TACInstruction> propagated = a.instrs;

        // ---- global dead-code elimination (liveness) ---------------------------
        bool changed = true;
        int guard = 0;
        std::vector<TACInstruction> cur = propagated;
        while (changed && guard++ < 50) {
            changed = false;
            Analysis b(cur);
            std::vector<bool> remove(cur.size(), false);
            for (auto& blk : b.blocks) {
                std::set<std::string> live = blk.live_out;
                for (size_t i = blk.end; i-- > blk.begin;) {
                    TACInstruction in = b.instrs[i];
                    bool dead = isPure(in) && definesVar(in) && isIdent(in.result) &&
                                !live.count(in.result) && (isTempName(in.result) || !b.has_call);
                    if (dead) { remove[i] = true; continue; }
                    if (definesVar(in) && isIdent(in.result)) live.erase(in.result);
                    forEachUse(in, [&](std::string& s) { if (isIdent(s)) live.insert(s); });
                }
            }
            std::vector<TACInstruction> next;
            for (size_t i = 0; i < cur.size(); ++i) {
                if (remove[i]) { local.dead_removed++; changed = true; }
                else next.push_back(cur[i]);
            }
            cur.swap(next);
        }
        if (stats) *stats = local;
        return cur;
    }
}

void printDataFlow(const std::vector<TACInstruction>& instrs, std::ostream& os) {
    if (instrs.empty()) return;
    Analysis a(instrs);
    a.print(os);
}
