#include "mips_codegen.h"
#include <iostream>
#include <iomanip>
#include <sstream>
#include <cctype>
#include <algorithm>

MIPSCodeGenerator::MIPSCodeGenerator(bool use_register_allocation)
    : use_regalloc(use_register_allocation), str_counter(0) {}

bool MIPSCodeGenerator::isNumber(const std::string& s) const {
    if (s.empty()) return false;
    size_t start = (s[0] == '-' || s[0] == '+') ? 1 : 0;
    if (start == s.length()) return false;
    for (size_t i = start; i < s.length(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    return true;
}

bool MIPSCodeGenerator::isTemp(const std::string& s) const {
    if (s.size() < 2 || s[0] != 't') return false;
    for (size_t i = 1; i < s.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    return true;
}

bool MIPSCodeGenerator::isCharLiteral(const std::string& s) const {
    return s.size() >= 3 && s.front() == '\'' && s.back() == '\'';
}

int MIPSCodeGenerator::charValue(const std::string& s) const {
    if (s.size() == 3) return static_cast<unsigned char>(s[1]);
    if (s.size() == 4 && s[1] == '\\') {
        switch (s[2]) {
            case 'n': return '\n';
            case 't': return '\t';
            case '0': return 0;
            case '\\': return '\\';
            case '\'': return '\'';
            default: return static_cast<unsigned char>(s[2]);
        }
    }
    return 0;
}

void MIPSCodeGenerator::collectData(const std::vector<TACInstruction>& instrs) {
    string_literals.clear();
    declared_vars.clear();
    array_sizes.clear();
    str_counter = 0;

    for (const auto& instr : instrs) {
        // Find string literals in PRINT or assignments
        if (instr.op == "PRINT" && !instr.arg1.empty() && instr.arg1.front() == '"') {
            if (string_literals.find(instr.arg1) == string_literals.end()) {
                string_literals[instr.arg1] = "str_" + std::to_string(str_counter++);
            }
        }
        if (instr.op == "=" && !instr.arg1.empty() && instr.arg1.front() == '"') {
            if (string_literals.find(instr.arg1) == string_literals.end()) {
                string_literals[instr.arg1] = "str_" + std::to_string(str_counter++);
            }
        }

        // Collect array allocations
        if (instr.op == "ALLOC_ARRAY") {
            int sz = std::stoi(instr.arg1);
            array_sizes[instr.result] = sz;
            continue;
        }

        // CALL's operands are a label and an argument count, RECEIVE's is an ARGn slot
        if (instr.op == "CALL") {
            if (!instr.result.empty()) declared_vars.insert(instr.result);
            continue;
        }
        if (instr.op == "RECEIVE") {
            declared_vars.insert(instr.result);
            continue;
        }

        // Collect variables and temporaries
        if (!instr.result.empty() && instr.op != "LABEL" && instr.op != "GOTO" &&
            instr.op != "IF_FALSE" && instr.op != "IF_TRUE") {
            declared_vars.insert(instr.result);
        }
        if (!instr.arg1.empty() && !isNumber(instr.arg1) && instr.arg1.front() != '"' &&
            instr.arg1.front() != '\'') {
            declared_vars.insert(instr.arg1);
        }
        if (!instr.arg2.empty() && !isNumber(instr.arg2) && instr.arg2.front() != '"' &&
            instr.arg2.front() != '\'') {
            declared_vars.insert(instr.arg2);
        }
    }
}

// ---------------------------------------------------------------------------
// Register allocation: linear scan over live intervals of TAC temporaries.
// ---------------------------------------------------------------------------
void MIPSCodeGenerator::allocateRegisters(const std::vector<TACInstruction>& instrs) {
    reg_of.clear();
    spilled.clear();

    struct Interval { std::string name; int start; int end; };
    std::map<std::string, Interval> intervals;

    auto touch = [&](const std::string& name, int idx) {
        if (!isTemp(name)) return;
        auto it = intervals.find(name);
        if (it == intervals.end()) intervals[name] = {name, idx, idx};
        else it->second.end = std::max(it->second.end, idx);
    };

    std::vector<int> call_positions;
    std::map<std::string, int> label_pos;
    for (size_t i = 0; i < instrs.size(); ++i) {
        const auto& in = instrs[i];
        if (in.op == "LABEL") { label_pos[in.result] = static_cast<int>(i); continue; }
        if (in.op == "GOTO") continue;
        touch(in.arg1, static_cast<int>(i));
        touch(in.arg2, static_cast<int>(i));
        if (in.op != "IF_FALSE" && in.op != "IF_TRUE") touch(in.result, static_cast<int>(i));
        if (in.op == "CALL") call_positions.push_back(static_cast<int>(i));
    }

    // A temporary that is live when control returns to a loop head must stay
    // live until the end of the loop (the back edge).
    bool grew = true;
    while (grew) {
        grew = false;
        for (size_t j = 0; j < instrs.size(); ++j) {
            const auto& in = instrs[j];
            if (in.op != "GOTO" && in.op != "IF_FALSE" && in.op != "IF_TRUE") continue;
            auto it = label_pos.find(in.result);
            if (it == label_pos.end() || it->second >= static_cast<int>(j)) continue;
            int head = it->second, tail = static_cast<int>(j);
            for (auto& kv : intervals) {
                Interval& iv = kv.second;
                if (iv.start < head && iv.end >= head && iv.end < tail) {
                    iv.end = tail;
                    grew = true;
                }
            }
        }
    }

    stats.temps_total = static_cast<int>(intervals.size());
    if (!use_regalloc) {
        for (auto& kv : intervals) spilled.insert(kv.first);
        return;
    }

    // A call can clobber every register, so temporaries live across one are spilled.
    std::vector<Interval> work;
    for (auto& kv : intervals) {
        const Interval& iv = kv.second;
        bool across_call = false;
        for (int c : call_positions)
            if (iv.start < c && c < iv.end) { across_call = true; break; }
        if (across_call) spilled.insert(iv.name);
        else work.push_back(iv);
    }

    std::sort(work.begin(), work.end(), [](const Interval& a, const Interval& b) {
        if (a.start != b.start) return a.start < b.start;
        return a.name < b.name;
    });

    const std::vector<std::string> pool = {
        "$t0", "$t1", "$t2", "$t3", "$t4", "$t5", "$t6", "$t7",
        "$s0", "$s1", "$s2", "$s3", "$s4", "$s5", "$s6", "$s7"};
    std::vector<std::string> free_regs(pool.rbegin(), pool.rend()); // back() = lowest
    std::vector<Interval> active;

    for (const Interval& cur : work) {
        // Expire intervals that ended before this one starts
        for (auto it = active.begin(); it != active.end();) {
            if (it->end < cur.start) {
                free_regs.push_back(reg_of[it->name]);
                it = active.erase(it);
            } else ++it;
        }

        if (!free_regs.empty()) {
            reg_of[cur.name] = free_regs.back();
            free_regs.pop_back();
            active.push_back(cur);
            continue;
        }

        // No register free: spill whichever interval ends last
        auto victim = std::max_element(active.begin(), active.end(),
            [](const Interval& a, const Interval& b) { return a.end < b.end; });
        if (victim != active.end() && victim->end > cur.end) {
            reg_of[cur.name] = reg_of[victim->name];
            reg_of.erase(victim->name);
            spilled.insert(victim->name);
            *victim = cur;
        } else {
            spilled.insert(cur.name);
        }
    }
}

std::string MIPSCodeGenerator::srcReg(const std::string& operand, const std::string& scratch,
                                      std::ostringstream& ss) {
    if (isNumber(operand)) {
        ss << "    li " << scratch << ", " << operand << "\n";
        return scratch;
    }
    if (isCharLiteral(operand)) {
        ss << "    li " << scratch << ", " << charValue(operand) << "\n";
        return scratch;
    }
    auto it = reg_of.find(operand);
    if (it != reg_of.end()) return it->second;
    ss << "    lw " << scratch << ", " << operand << "\n";
    return scratch;
}

std::string MIPSCodeGenerator::dstReg(const std::string& result, const std::string& scratch) const {
    auto it = reg_of.find(result);
    return it != reg_of.end() ? it->second : scratch;
}

void MIPSCodeGenerator::finishDst(const std::string& result, const std::string& reg,
                                  std::ostringstream& ss) {
    if (reg_of.find(result) == reg_of.end()) {
        ss << "    sw " << reg << ", " << result << "\n";
    }
}

std::string MIPSCodeGenerator::generate(const std::vector<TACInstruction>& instrs) {
    collectData(instrs);
    allocateRegisters(instrs);
    std::ostringstream ss;

    ss << "# ========================================================\n";
    ss << "#  MIPS32 Assembly generated by YaarLang Compiler (yaarc)\n";
    ss << "#  Compatible with MARS 4.5 and SPIM Simulators\n";
    if (use_regalloc)
        ss << "#  Register allocation: linear scan ($t0-$t7, $s0-$s7)\n";
    else
        ss << "#  Register allocation: disabled (every value in memory)\n";
    ss << "# ========================================================\n\n";

    // Data section
    ss << ".data\n";
    ss << "newline: .asciiz \"\\n\"\n";

    for (const auto& pair : string_literals) {
        ss << pair.second << ": .asciiz " << pair.first << "\n";
    }

    for (const auto& pair : array_sizes) {
        ss << pair.first << ": .space " << (pair.second * 4) << "\n";
    }

    for (const auto& var : declared_vars) {
        if (array_sizes.find(var) != array_sizes.end()) continue;
        if (reg_of.find(var) != reg_of.end()) continue; // lives in a register
        ss << var << ": .word 0\n";
    }

    // Text section
    ss << "\n.text\n";
    ss << ".globl main\n\n";

    const std::string S0 = "$t8", S1 = "$t9";
    int param_index = 0;

    for (const auto& instr : instrs) {
        if (instr.op == "LABEL") {
            ss << instr.result << ":\n";
            continue;
        }

        if (instr.op == "=" || instr.op == "ASSIGN") {
            std::string d = dstReg(instr.result, S0);
            if (!instr.arg1.empty() && instr.arg1.front() == '"') {
                ss << "    la " << d << ", " << string_literals[instr.arg1] << "\n";
            } else {
                std::string s = srcReg(instr.arg1, d, ss);
                if (s != d) ss << "    move " << d << ", " << s << "\n";
            }
            finishDst(instr.result, d, ss);
            continue;
        }

        // Unary minus: "-" with a single operand
        if (instr.op == "-" && instr.arg2.empty()) {
            std::string a = srcReg(instr.arg1, S0, ss);
            std::string d = dstReg(instr.result, S0);
            ss << "    sub " << d << ", $zero, " << a << "\n";
            finishDst(instr.result, d, ss);
            continue;
        }

        if (instr.op == "+" || instr.op == "-" || instr.op == "*" ||
            instr.op == "/" || instr.op == "%") {
            std::string a = srcReg(instr.arg1, S0, ss);
            std::string b = srcReg(instr.arg2, S1, ss);
            std::string d = dstReg(instr.result, S0);
            if (instr.op == "+") ss << "    add " << d << ", " << a << ", " << b << "\n";
            else if (instr.op == "-") ss << "    sub " << d << ", " << a << ", " << b << "\n";
            else if (instr.op == "*") ss << "    mul " << d << ", " << a << ", " << b << "\n";
            else if (instr.op == "/") ss << "    div " << a << ", " << b << "\n    mflo " << d << "\n";
            else ss << "    rem " << d << ", " << a << ", " << b << "\n";
            finishDst(instr.result, d, ss);
            continue;
        }

        if (instr.op == "==" || instr.op == "!=" || instr.op == "<" ||
            instr.op == "<=" || instr.op == ">" || instr.op == ">=") {
            std::string a = srcReg(instr.arg1, S0, ss);
            std::string b = srcReg(instr.arg2, S1, ss);
            std::string d = dstReg(instr.result, S0);
            std::string m = instr.op == "==" ? "seq" : instr.op == "!=" ? "sne" :
                            instr.op == "<" ? "slt" : instr.op == "<=" ? "sle" :
                            instr.op == ">" ? "sgt" : "sge";
            ss << "    " << m << " " << d << ", " << a << ", " << b << "\n";
            finishDst(instr.result, d, ss);
            continue;
        }

        if (instr.op == "&&" || instr.op == "||") {
            std::string a = srcReg(instr.arg1, S0, ss);
            std::string b = srcReg(instr.arg2, S1, ss);
            std::string d = dstReg(instr.result, S0);
            ss << "    " << (instr.op == "&&" ? "and" : "or") << " " << d << ", " << a << ", " << b << "\n";
            finishDst(instr.result, d, ss);
            continue;
        }

        if (instr.op == "!") {
            std::string a = srcReg(instr.arg1, S0, ss);
            std::string d = dstReg(instr.result, S0);
            ss << "    xori " << d << ", " << a << ", 1\n";
            finishDst(instr.result, d, ss);
            continue;
        }

        if (instr.op == "IF_FALSE") {
            std::string a = srcReg(instr.arg1, S0, ss);
            ss << "    beqz " << a << ", " << instr.result << "\n";
            continue;
        }

        if (instr.op == "IF_TRUE") {
            std::string a = srcReg(instr.arg1, S0, ss);
            ss << "    bnez " << a << ", " << instr.result << "\n";
            continue;
        }

        if (instr.op == "GOTO") {
            ss << "    j " << instr.result << "\n";
            continue;
        }

        if (instr.op == "PRINT") {
            if (!instr.arg1.empty() && instr.arg1.front() == '"') {
                ss << "    la $a0, " << string_literals[instr.arg1] << "\n";
                ss << "    li $v0, 4\n    syscall\n";
            } else {
                std::string a = srcReg(instr.arg1, "$a0", ss);
                if (a != "$a0") ss << "    move $a0, " << a << "\n";
                ss << "    li $v0, 1\n    syscall\n";
            }
            // print newline
            ss << "    la $a0, newline\n    li $v0, 4\n    syscall\n";
            continue;
        }

        if (instr.op == "READ") {
            ss << "    li $v0, 5\n    syscall\n";
            std::string d = dstReg(instr.result, "$v0");
            if (d != "$v0") ss << "    move " << d << ", $v0\n";
            finishDst(instr.result, d, ss);
            continue;
        }

        if (instr.op == "ARRAY_STORE") {
            std::string v = srcReg(instr.result, S0, ss); // value
            std::string idx = srcReg(instr.arg2, S1, ss); // index
            ss << "    sll " << S1 << ", " << idx << ", 2\n";
            ss << "    sw " << v << ", " << instr.arg1 << "(" << S1 << ")\n";
            continue;
        }

        if (instr.op == "ARRAY_LOAD") {
            std::string idx = srcReg(instr.arg2, S1, ss);
            ss << "    sll " << S1 << ", " << idx << ", 2\n";
            std::string d = dstReg(instr.result, S0);
            ss << "    lw " << d << ", " << instr.arg1 << "(" << S1 << ")\n";
            finishDst(instr.result, d, ss);
            continue;
        }

        if (instr.op == "PARAM") {
            // first four arguments travel in $a0-$a3
            if (param_index < 4) {
                std::string a = srcReg(instr.arg1, S0, ss);
                ss << "    move $a" << param_index << ", " << a << "\n";
            }
            param_index++;
            continue;
        }

        if (instr.op == "RECEIVE") {
            int k = std::stoi(instr.arg1.substr(3));
            if (k < 4) {
                ss << "    sw $a" << k << ", " << instr.result << "\n";
            }
            continue;
        }

        if (instr.op == "CALL") {
            param_index = 0;
            ss << "    jal " << instr.arg1 << "\n";
            if (!instr.result.empty()) {
                std::string d = dstReg(instr.result, "$v0");
                if (d != "$v0") ss << "    move " << d << ", $v0\n";
                finishDst(instr.result, d, ss);
            }
            continue;
        }

        if (instr.op == "RETURN") {
            if (!instr.arg1.empty()) {
                std::string a = srcReg(instr.arg1, "$v0", ss);
                if (a != "$v0") ss << "    move $v0, " << a << "\n";
            }
            ss << "    jr $ra\n";
            continue;
        }
    }

    // Program exit syscall
    ss << "    li $v0, 10\n    syscall\n";

    std::string out = ss.str();
    computeStats(out);
    return out;
}

// ---------------------------------------------------------------------------
// Static instruction cost model
//   1 : register-only ALU ops, li, move, shifts, set-on-compare, jumps/branches, syscall
//   2 : instructions that touch memory (lw, sw, la) and jal
//   3 : mul
//   6 : div, rem
// ---------------------------------------------------------------------------
int MIPSCodeGenerator::instructionCost(const std::string& m) {
    if (m == "lw" || m == "sw" || m == "la" || m == "jal") return 2;
    if (m == "mul") return 3;
    if (m == "div" || m == "rem") return 6;
    return 1;
}

void MIPSCodeGenerator::computeStats(const std::string& asm_code) {
    stats.instr_count = 0;
    stats.cost = 0;

    std::istringstream in(asm_code);
    std::string line;
    bool in_text = false;
    while (std::getline(in, line)) {
        size_t b = line.find_first_not_of(" \t");
        if (b == std::string::npos) continue;
        line = line.substr(b);
        if (line[0] == '#') continue;
        if (line == ".text") { in_text = true; continue; }
        if (!in_text || line[0] == '.' || line.back() == ':') continue;
        std::string mnemonic = line.substr(0, line.find_first_of(" \t"));
        stats.instr_count++;
        stats.cost += instructionCost(mnemonic);
    }

    stats.temps_spilled = static_cast<int>(spilled.size());
    stats.temps_in_regs = static_cast<int>(reg_of.size());
    std::set<std::string> used;
    for (const auto& kv : reg_of) used.insert(kv.second);
    stats.regs_used = static_cast<int>(used.size());
}

void MIPSCodeGenerator::printMIPS(const std::string& asm_code) const {
    std::cout << "\n========================================================" << std::endl;
    std::cout << "         MIPS32 TARGET ASSEMBLY CODE (.asm)             " << std::endl;
    std::cout << "========================================================" << std::endl;
    std::cout << asm_code << std::endl;
}

void MIPSCodeGenerator::printReport(const Stats& baseline) const {
    std::cout << "\n========================================================" << std::endl;
    std::cout << "   REGISTER ALLOCATION & INSTRUCTION COST REPORT        " << std::endl;
    std::cout << "========================================================" << std::endl;
    std::cout << "Allocator: linear scan, pool = $t0-$t7, $s0-$s7 ($t8/$t9 = scratch)" << std::endl;
    std::cout << "Temporaries: " << stats.temps_total
              << "   in registers: " << stats.temps_in_regs
              << "   spilled to memory: " << stats.temps_spilled
              << "   registers used: " << stats.regs_used << std::endl;

    if (!reg_of.empty()) {
        std::cout << "\nRegister assignment (temporary -> register):" << std::endl;
        int col = 0;
        for (const auto& kv : reg_of) {
            std::cout << "  " << std::left << std::setw(6) << kv.first << "-> " << std::setw(5) << kv.second;
            if (++col % 4 == 0) std::cout << std::endl;
        }
        if (col % 4 != 0) std::cout << std::endl;
    }
    if (!spilled.empty()) {
        std::cout << "Spilled: ";
        for (const auto& s : spilled) std::cout << s << " ";
        std::cout << std::endl;
    }

    std::cout << "\nCost model: reg-only op/li/move/branch = 1, lw/sw/la/jal = 2, mul = 3, div/rem = 6" << std::endl;
    std::cout << "--------------------------------------------------------" << std::endl;
    std::cout << std::left << std::setw(28) << "" << std::setw(14) << "No reg-alloc" << "With reg-alloc" << std::endl;
    std::cout << std::setw(28) << "Static instruction count" << std::setw(14) << baseline.instr_count << stats.instr_count << std::endl;
    std::cout << std::setw(28) << "Static instruction cost" << std::setw(14) << baseline.cost << stats.cost << std::endl;
    if (baseline.cost > 0) {
        double saving = 100.0 * (baseline.cost - stats.cost) / baseline.cost;
        std::cout << "Cost reduction from register allocation: "
                  << std::fixed << std::setprecision(2) << saving << " %" << std::endl;
    }
}
