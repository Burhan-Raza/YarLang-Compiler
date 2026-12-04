#include "dag.h"
#include <cctype>
#include <algorithm>
#include <iostream>
#include <set>
#include <sstream>

static bool isIntLiteral(const std::string& s) {
    if (s.empty()) return false;
    size_t i = (s[0] == '-' || s[0] == '+') ? 1 : 0;
    if (i == s.size()) return false;
    for (; i < s.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    return true;
}

static bool isConstText(const std::string& s) {
    if (s.empty()) return false;
    if (s[0] == '"' || s[0] == '\'') return true;
    if (isIntLiteral(s)) return true;
    // float literal
    bool dot = false;
    size_t i = (s[0] == '-' || s[0] == '+') ? 1 : 0;
    if (i == s.size()) return false;
    for (; i < s.size(); ++i) {
        if (s[i] == '.') { if (dot) return false; dot = true; }
        else if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    return dot;
}

static bool isPureBinary(const std::string& op) {
    return op == "+" || op == "-" || op == "*" || op == "/" || op == "%" || op == "<" ||
           op == "<=" || op == ">" || op == ">=" || op == "==" || op == "!=" ||
           op == "&&" || op == "||";
}

void BlockDAG::reset() {
    nodes_.clear();
    index_.clear();
    current_.clear();
    shared_ = 0;
    unique_counter_ = 0;
}

int BlockDAG::leaf(const std::string& operand) {
    if (isConstText(operand)) {
        std::string key = "const:" + operand;
        auto it = index_.find(key);
        if (it != index_.end()) return it->second;
        Node n; n.id = static_cast<int>(nodes_.size()); n.op = "const"; n.value = operand;
        nodes_.push_back(n);
        index_[key] = n.id;
        return n.id;
    }
    auto cur = current_.find(operand);
    if (cur != current_.end()) return cur->second;
    // First use of a variable in this block: a leaf holding its incoming value
    Node n; n.id = static_cast<int>(nodes_.size()); n.op = "leaf"; n.value = operand;
    nodes_.push_back(n);
    current_[operand] = n.id;
    return n.id;
}

int BlockDAG::make(const std::string& op, int l, int r, bool shareable, bool* reused) {
    std::string key = op + "|" + std::to_string(l) + "|" + std::to_string(r);
    if (!shareable) key += "|#" + std::to_string(unique_counter_++);
    auto it = index_.find(key);
    if (it != index_.end()) {
        if (reused) *reused = true;
        shared_++;
        return it->second;
    }
    Node n; n.id = static_cast<int>(nodes_.size()); n.op = op; n.left = l; n.right = r;
    nodes_.push_back(n);
    if (l >= 0) nodes_[l].uses++;
    if (r >= 0 && r != l) nodes_[r].uses++;
    index_[key] = n.id;
    if (reused) *reused = false;
    return n.id;
}

void BlockDAG::assign(const std::string& var, int node) {
    current_[var] = node;
    auto& labels = nodes_[node].labels;
    for (const auto& l : labels) if (l == var) return;
    labels.push_back(var);
}

bool BlockDAG::holdsValue(const std::string& var, int node) const {
    auto it = current_.find(var);
    return it != current_.end() && it->second == node;
}

int BlockDAG::process(const std::vector<TACInstruction>& block, std::vector<TACInstruction>* out) {
    reset();
    int replaced = 0;

    for (const auto& in : block) {
        TACInstruction emit = in;
        const std::string& op = in.op;

        if (op == "=" || op == "ASSIGN") {
            int n = leaf(in.arg1);
            assign(in.result, n);
        } else if ((isPureBinary(op) && !in.arg2.empty()) || (op == "!" ) || (op == "-" && in.arg2.empty())) {
            int l = leaf(in.arg1);
            int r = in.arg2.empty() ? -1 : leaf(in.arg2);
            std::string nop = op;
            if (op == "-" && in.arg2.empty()) nop = "neg";
            // Commutative operators: order the operands so a*b and b*a share a node.
            // '+' is only reordered when one side is a number (strings concatenate).
            bool commutes = op == "*" || op == "==" || op == "!=" || op == "&&" || op == "||" ||
                            (op == "+" && (isIntLiteral(in.arg1) || isIntLiteral(in.arg2)));
            if (commutes && r >= 0 && r < l) std::swap(l, r);

            bool reused = false;
            int n = make(nop, l, r, true, &reused);
            if (reused) {
                // The value already exists: reuse a variable that still holds it.
                std::string holder;
                for (const auto& v : nodes_[n].labels)
                    if (holdsValue(v, n)) { holder = v; break; }
                if (!holder.empty()) {
                    emit = TACInstruction("=", holder, "", in.result);
                    replaced++;
                }
            }
            assign(in.result, n);
        } else if (op == "READ") {
            // New, unknown value
            int n = make("read", -1, -1, false, nullptr);
            assign(in.result, n);
        } else if (op == "ARRAY_LOAD") {
            int idx = leaf(in.arg2);
            int n = make("load " + in.arg1, idx, -1, false, nullptr);   // memory may change: never shared
            assign(in.result, n);
        } else if (op == "CALL") {
            // A call may change any variable
            current_.clear();
            int n = make("call " + in.arg1, -1, -1, false, nullptr);
            if (!in.result.empty()) assign(in.result, n);
        } else {
            // PRINT, PARAM, IF_*, RETURN, ARRAY_STORE ... only read variables
            if (!in.arg1.empty() && op != "GOTO" && op != "LABEL" && op != "ALLOC_ARRAY" && op != "ARRAY_STORE")
                leaf(in.arg1);
            if (op == "ARRAY_STORE") { leaf(in.arg2); leaf(in.result); }
        }

        if (out) out->push_back(emit);
    }
    return replaced;
}

void BlockDAG::print(std::ostream& os, const std::string& title) const {
    os << title << "\n";
    if (nodes_.empty()) { os << "  (no computations)\n"; return; }
    for (const auto& n : nodes_) {
        os << "  n" << n.id << ": ";
        if (n.op == "leaf") os << "leaf " << n.value;
        else if (n.op == "const") os << "const " << n.value;
        else {
            os << n.op << "(";
            if (n.left >= 0) os << "n" << n.left;
            if (n.right >= 0) os << ", n" << n.right;
            os << ")";
        }
        if (!n.labels.empty()) {
            os << "   labels: ";
            for (size_t i = 0; i < n.labels.size(); ++i) os << (i ? ", " : "") << n.labels[i];
        }
        if (n.uses > 1) os << "   [shared by " << n.uses << " parents]";
        os << "\n";
    }
}

// ---------------------------------------------------------------------------
// DAG-based code generation (abstract target: LD/ST + three-address ALU ops)
// ---------------------------------------------------------------------------
int BlockDAG::emitCode(std::ostream& os) const {
    static const std::map<std::string, std::string> mnemonic = {
        {"+", "ADD"}, {"-", "SUB"}, {"*", "MUL"}, {"/", "DIV"}, {"%", "MOD"}, {"<", "SLT"},
        {"<=", "SLE"}, {">", "SGT"}, {">=", "SGE"}, {"==", "SEQ"}, {"!=", "SNE"},
        {"&&", "AND"}, {"||", "OR"}, {"!", "NOT"}, {"neg", "NEG"}};

    // variables whose final value is an interior node must be stored
    std::map<int, std::vector<std::string>> stores;
    for (const auto& kv : current_)
        if (nodes_[kv.second].op != "leaf" && nodes_[kv.second].op != "const") stores[kv.second].push_back(kv.first);

    std::vector<int> remaining(nodes_.size(), 0);
    for (const auto& n : nodes_) remaining[n.id] = n.uses;
    for (const auto& s : stores) remaining[s.first] += static_cast<int>(s.second.size());   // each store is a consumer

    std::vector<std::string> reg(nodes_.size());
    std::vector<bool> reg_used(8, false);
    int count = 0;

    auto alloc = [&]() -> std::string {
        for (int i = 0; i < 8; ++i)
            if (!reg_used[i]) { reg_used[i] = true; return "R" + std::to_string(i); }
        return "R?";   // more than 8 simultaneously live values
    };
    auto release = [&](int node) {
        if (--remaining[node] <= 0 && !reg[node].empty() && reg[node] != "R?" && reg[node][0] == 'R')
            reg_used[std::stoi(reg[node].substr(1))] = false;
    };
    auto line = [&](const std::string& s) { os << "    " << s << "\n"; ++count; };

    // operand: immediate, register, or a temporary load
    auto operand = [&](int node, std::vector<int>& temp_regs) -> std::string {
        const Node& n = nodes_[node];
        if (n.op == "const") return "#" + n.value;
        if (n.op == "leaf") {
            std::string r = alloc();
            line("LD   " + r + ", " + n.value);
            if (r != "R?") temp_regs.push_back(std::stoi(r.substr(1)));
            return r;
        }
        return reg[node];
    };

    for (const auto& n : nodes_) {
        if (n.op == "leaf" || n.op == "const") continue;
        std::vector<int> temp_regs;
        std::string a = n.left >= 0 ? operand(n.left, temp_regs) : "";
        std::string b = (n.right >= 0 && n.right != n.left) ? operand(n.right, temp_regs) : a;
        if (n.left >= 0 && nodes_[n.left].op != "leaf" && nodes_[n.left].op != "const") release(n.left);
        if (n.right >= 0 && n.right != n.left && nodes_[n.right].op != "leaf" && nodes_[n.right].op != "const") release(n.right);
        for (int t : temp_regs) reg_used[t] = false;
        std::string d = alloc();
        reg[n.id] = d;
        if (n.op == "read") line("IN   " + d);
        else if (n.op.rfind("load ", 0) == 0) line("LDX  " + d + ", " + n.op.substr(5) + "[" + a + "]");
        else if (n.op.rfind("call ", 0) == 0) line("CALL " + n.op.substr(5) + "   ; result in " + d);
        else {
            auto m = mnemonic.find(n.op);
            std::string mn = m == mnemonic.end() ? n.op : m->second;
            if (n.right >= 0) line(mn + std::string(5 - std::min<size_t>(mn.size(), 4), ' ') + d + ", " + a + ", " + b);
            else line(mn + std::string(5 - std::min<size_t>(mn.size(), 4), ' ') + d + ", " + a);
        }
        auto st = stores.find(n.id);
        if (st != stores.end())
            for (const auto& v : st->second) { line("ST   " + v + ", " + d); release(n.id); }
        if (st == stores.end() && remaining[n.id] <= 0 && d != "R?") reg_used[std::stoi(d.substr(1))] = false;
    }
    return count;
}

// ---------------------------------------------------------------------------
// Basic-block splitting: a block starts at the first instruction, at every
// LABEL, and after every jump or RETURN.
// ---------------------------------------------------------------------------
static std::vector<std::pair<size_t, size_t>> splitBlocks(const std::vector<TACInstruction>& v) {
    std::vector<std::pair<size_t, size_t>> blocks;
    size_t start = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i].op == "LABEL" && i > start) { blocks.push_back({start, i}); start = i; }
        bool ends = v[i].op == "GOTO" || v[i].op == "IF_FALSE" || v[i].op == "IF_TRUE" || v[i].op == "RETURN";
        if (ends) { blocks.push_back({start, i + 1}); start = i + 1; }
    }
    if (start < v.size()) blocks.push_back({start, v.size()});
    return blocks;
}

void printBlockDAGs(const std::vector<TACInstruction>& instrs, std::ostream& os) {
    os << "\n========================================================\n";
    os << "        DIRECTED ACYCLIC GRAPHS (one per basic block)    \n";
    os << "========================================================\n";
    int id = 0;
    for (const auto& range : splitBlocks(instrs)) {
        std::vector<TACInstruction> block(instrs.begin() + range.first, instrs.begin() + range.second);
        BlockDAG dag;
        dag.process(block, nullptr);
        std::string name = "Block B" + std::to_string(id++);
        if (!block.empty() && block.front().op == "LABEL") name += " (" + block.front().result + ")";
        name += "  - " + std::to_string(block.size()) + " TAC instructions, " +
                std::to_string(dag.sharedNodes()) + " shared sub-expression(s)";
        dag.print(os, name);
    }
}

void printDAGCodeGen(const std::vector<TACInstruction>& instrs, std::ostream& os) {
    os << "\n========================================================\n";
    os << "   DAG-BASED CODE GENERATION (abstract ISA, R0-R7)      \n";
    os << "========================================================\n";
    int id = 0, total_tac = 0, total_code = 0;
    for (const auto& range : splitBlocks(instrs)) {
        std::vector<TACInstruction> block(instrs.begin() + range.first, instrs.begin() + range.second);
        BlockDAG dag;
        dag.process(block, nullptr);
        std::string name = "Block B" + std::to_string(id++);
        if (!block.empty() && block.front().op == "LABEL") name += " (" + block.front().result + ")";
        os << name << ":\n";
        std::ostringstream body;
        int n = dag.emitCode(body);
        os << (n ? body.str() : "    ; (nothing to compute)\n");
        total_tac += static_cast<int>(block.size());
        total_code += n;
    }
    os << "\nTAC instructions: " << total_tac << "   DAG-generated ALU/load/store instructions: " << total_code << "\n";
}

std::vector<TACInstruction> dagOptimize(const std::vector<TACInstruction>& instrs, int* shared) {
    std::vector<TACInstruction> result;
    result.reserve(instrs.size());
    int total = 0;
    for (const auto& range : splitBlocks(instrs)) {
        std::vector<TACInstruction> block(instrs.begin() + range.first, instrs.begin() + range.second);
        BlockDAG dag;
        total += dag.process(block, &result);
    }
    if (shared) *shared = total;
    return result;
}
