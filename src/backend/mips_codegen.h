#ifndef YAAR_MIPS_CODEGEN_H
#define YAAR_MIPS_CODEGEN_H

#include "../ir/tac.h"
#include <vector>
#include <string>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

// MIPS32 target code generator.
//
// Instruction selection : each TAC quadruple maps to a short MIPS sequence
//                         (see generate()).
// Register allocation   : linear scan over live intervals of the TAC
//                         temporaries (t0, t1, ...) using $t0-$t7 and $s0-$s7.
//                         $t8/$t9 are reserved as scratch registers, so a
//                         temporary that does not get a register is "spilled"
//                         to a .word in memory. Named variables always live
//                         in memory.
// Instruction cost      : a static cost model (see instructionCost()) is used
//                         to compare allocated code with the naive
//                         memory-only code.
class MIPSCodeGenerator {
public:
    struct Stats {
        int instr_count = 0;    // static number of emitted instructions
        int cost = 0;           // static cost (sum of per-instruction costs)
        int temps_total = 0;    // distinct TAC temporaries
        int temps_in_regs = 0;  // temporaries kept in registers
        int temps_spilled = 0;  // temporaries that live in memory
        int regs_used = 0;      // distinct registers handed out
    };

    explicit MIPSCodeGenerator(bool use_register_allocation = true);

    std::string generate(const std::vector<TACInstruction>& instrs);
    void printMIPS(const std::string& asm_code) const;

    // Prints register assignment, spills and instruction cost. `baseline` is the
    // Stats of the same program generated without register allocation.
    void printReport(const Stats& baseline) const;
    const Stats& getStats() const { return stats; }

    // Cost of one MIPS mnemonic in the static cost model.
    static int instructionCost(const std::string& mnemonic);

private:
    bool use_regalloc;
    std::unordered_map<std::string, std::string> string_literals; // string -> label
    std::set<std::string> declared_vars;
    std::unordered_map<std::string, int> array_sizes;
    int str_counter;

    std::map<std::string, std::string> reg_of;  // temporary -> register
    std::set<std::string> spilled;              // temporaries kept in memory
    Stats stats;

    bool isNumber(const std::string& s) const;
    bool isTemp(const std::string& s) const;
    bool isCharLiteral(const std::string& s) const;
    int charValue(const std::string& s) const;

    void collectData(const std::vector<TACInstruction>& instrs);
    void allocateRegisters(const std::vector<TACInstruction>& instrs);
    void computeStats(const std::string& asm_code);

    // Returns the register holding `operand`, loading it into `scratch` if needed.
    std::string srcReg(const std::string& operand, const std::string& scratch, std::ostringstream& ss);
    // Register that will receive `result` (its own register or `scratch`).
    std::string dstReg(const std::string& result, const std::string& scratch) const;
    // Stores `reg` to memory when `result` has no register.
    void finishDst(const std::string& result, const std::string& reg, std::ostringstream& ss);
};

#endif // YAAR_MIPS_CODEGEN_H
