#include <iostream>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "ast/ast.h"
#include "semantics/semantic_analyzer.h"
#include "ir/tac_generator.h"
#include "optimizer/basic_block.h"
#include "optimizer/optimizer.h"
#include "backend/mips_codegen.h"
#include "backend/vm_engine.h"
#include "frontend/rd_parser.h"
#include "frontend/ll1_analyzer.h"
#include "frontend/lr_generator.h"
#include "frontend/op_precedence.h"
#include "optimizer/dag.h"
#include "optimizer/dataflow.h"
#include "semantics/sdt_demo.h"
#include <fstream>
#include <sstream>

extern FILE* yyin;
extern int yyparse();
extern int syntax_errors;
extern ProgramNode* root_ast;

void printBanner() {
    std::cout << "========================================" << std::endl;
    std::cout << "        YaarLang Compiler (yaarc)       " << std::endl;
    std::cout << "  Course: CS 4031 Compiler Construction " << std::endl;
    std::cout << "========================================" << std::endl;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        printBanner();
        std::cerr << "Usage: " << argv[0] << " [options] <source_file.yaar>" << std::endl;
        std::cerr << "Options:" << std::endl;
        std::cerr << "  --tokens    Print the token stream of the hand-written scanner" << std::endl;
        std::cerr << "  --ll1       Print FIRST/FOLLOW sets and the LL(1) table of the grammar" << std::endl;
        std::cerr << "  --lr <g>    LR(0)/SLR/LALR/CLR tables for grammar <g> (expr, slr-fail, lalr-fail," << std::endl;
        std::cerr << "              dangling-else, yaar-expr, or a grammar file); needs no source file" << std::endl;
        std::cerr << "              with --lr-method lr0|slr|lalr|clr, --lr-input \"tok tok ...\", --lr-states" << std::endl;
        std::cerr << "  --opp <g>   Operator-precedence parser for grammar <g> (expr, ambiguous, yaar-expr or a file);" << std::endl;
        std::cerr << "              with --opp-input \"tok tok ...\"; needs no source file" << std::endl;
        std::cerr << "  --rdp       Also parse with the recursive-descent (LL(1)) parser" << std::endl;
        std::cerr << "  --rdp-tree  Like --rdp, and print the parse tree" << std::endl;
        std::cerr << "  --dag       Print the DAG of every basic block of the TAC" << std::endl;
        std::cerr << "  --dagcode   DAG-based target code generation per basic block" << std::endl;
        std::cerr << "  --dataflow  Liveness and reaching-definitions of every basic block" << std::endl;
        std::cerr << "  --sdt \"3 + 4 * 2\"  SDD/SDT demo: S-attributed and L-attributed evaluation (no file needed)" << std::endl;
        std::cerr << "  --no-opt    Skip the optimizer (VM and MIPS use the raw TAC) for comparison" << std::endl;
        std::cerr << "  --ast       Print the Abstract Syntax Tree (AST)" << std::endl;
        std::cerr << "  --symbols   Print the Scoped Symbol Table Dumps" << std::endl;
        std::cerr << "  --tac       Print the Three-Address Code (TAC / IR)" << std::endl;
        std::cerr << "  --cfg       Print Basic Blocks & Control Flow Graph (CFG)" << std::endl;
        std::cerr << "  --opt       Run Optimization Passes & print metrics" << std::endl;
        std::cerr << "  --mips      Generate and print MIPS32 Target Assembly" << std::endl;
        std::cerr << "  --run       Execute program interactively via VM Engine" << std::endl;
        std::cerr << "  --all       Run complete pipeline and display all stages" << std::endl;
        return 1;
    }

    bool show_ast = false;
    bool show_symbols = false;
    bool show_tac = false;
    bool show_cfg = false;
    bool show_opt = false;
    bool show_mips = false;
    bool run_vm = false;
    bool show_tokens = false;
    bool show_ll1 = false;
    bool run_rdp = false;
    bool show_rdp_tree = false;
    bool show_dag = false;
    bool show_dagcode = false;
    bool show_dataflow = false;
    bool no_opt = false;
    bool show_sdt = false;
    std::string sdt_expr;
    int tool_status = 0;
    bool show_lr = false;
    bool show_lr_states = false;
    std::string lr_grammar, lr_method = "lalr", lr_input;
    bool lr_has_input = false;
    bool show_opp = false, opp_has_input = false;
    std::string opp_grammar, opp_input;
    std::string filename = "";

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--ast") show_ast = true;
        else if (arg == "--symbols") show_symbols = true;
        else if (arg == "--tac") show_tac = true;
        else if (arg == "--cfg") show_cfg = true;
        else if (arg == "--opt") show_opt = true;
        else if (arg == "--mips") show_mips = true;
        else if (arg == "--run") run_vm = true;
        else if (arg == "--lr" && i + 1 < argc) { show_lr = true; lr_grammar = argv[++i]; }
        else if (arg == "--lr-method" && i + 1 < argc) lr_method = argv[++i];
        else if (arg == "--lr-input" && i + 1 < argc) { lr_input = argv[++i]; lr_has_input = true; }
        else if (arg == "--lr-states") show_lr_states = true;
        else if (arg == "--opp" && i + 1 < argc) { show_opp = true; opp_grammar = argv[++i]; }
        else if (arg == "--opp-input" && i + 1 < argc) { opp_input = argv[++i]; opp_has_input = true; }
        else if (arg == "--tokens") show_tokens = true;
        else if (arg == "--ll1") show_ll1 = true;
        else if (arg == "--rdp") run_rdp = true;
        else if (arg == "--rdp-tree") { run_rdp = true; show_rdp_tree = true; }
        else if (arg == "--dag") show_dag = true;
        else if (arg == "--dagcode") show_dagcode = true;
        else if (arg == "--dataflow") show_dataflow = true;
        else if (arg == "--no-opt") no_opt = true;
        else if (arg == "--sdt" && i + 1 < argc) { show_sdt = true; sdt_expr = argv[++i]; }
        else if (arg == "--all") {
            run_rdp = true;
            show_dag = true;
            show_dagcode = true;
            show_dataflow = true;
            show_ast = true;
            show_symbols = true;
            show_tac = true;
            show_cfg = true;
            show_opt = true;
            show_mips = true;
            run_vm = true;
        } else if (arg[0] != '-') {
            filename = arg;
        }
    }

    if (show_ll1) {
        LL1Analyzer ll1;
        std::string err;
        if (!ll1.load(yaarLL1Grammar(), &err)) {
            std::cerr << "Internal error: " << err << std::endl;
            return 1;
        }
        ll1.analyze();
        ll1.print(std::cout);
        tool_status |= ll1.isLL1() ? 0 : 1;
    }

    if (show_lr) {
        std::string text;
        if (const char* builtin = LRGenerator::builtinGrammar(lr_grammar)) {
            text = builtin;
        } else {
            std::ifstream gin(lr_grammar);
            if (!gin) {
                std::cerr << "Error: '" << lr_grammar << "' is neither a built-in grammar (";
                for (const auto& n : LRGenerator::builtinNames()) std::cerr << n << " ";
                std::cerr << ") nor a readable grammar file." << std::endl;
                return 1;
            }
            std::stringstream gs;
            gs << gin.rdbuf();
            text = gs.str();
        }
        LRGenerator::Method method;
        if (!LRGenerator::methodFromString(lr_method, &method)) {
            std::cerr << "Error: unknown --lr-method '" << lr_method << "' (use lr0, slr, lalr or clr)." << std::endl;
            return 1;
        }
        LRGenerator lr;
        std::string err;
        if (!lr.load(text, &err)) {
            std::cerr << "Grammar error: " << err << std::endl;
            return 1;
        }
        std::cout << "========================================" << std::endl;
        std::cout << "   LR PARSER GENERATOR: " << lr_grammar << std::endl;
        std::cout << "========================================" << std::endl;
        lr.printGrammar(std::cout);
        LRGenerator::printComparison(text, std::cout);
        lr.build(method);
        if (show_lr_states) lr.printStates(std::cout);
        lr.printTable(std::cout);
        bool accepted = true;
        if (lr_has_input) {
            std::vector<std::string> toks;
            std::istringstream is(lr_input);
            std::string t;
            while (is >> t) toks.push_back(t);
            accepted = lr.parse(toks, std::cout);
            std::cout << (accepted ? "Input ACCEPTED." : "Input REJECTED.") << std::endl;
        }
        tool_status |= accepted ? 0 : 1;
    }

    if (show_opp) {
        std::string text;
        if (const char* builtin = OperatorPrecedence::builtinGrammar(opp_grammar)) {
            text = builtin;
        } else {
            std::ifstream gin(opp_grammar);
            if (!gin) {
                std::cerr << "Error: '" << opp_grammar << "' is neither a built-in grammar (";
                for (const auto& n : OperatorPrecedence::builtinNames()) std::cerr << n << " ";
                std::cerr << ") nor a readable grammar file." << std::endl;
                return 1;
            }
            std::stringstream gs;
            gs << gin.rdbuf();
            text = gs.str();
        }
        OperatorPrecedence opp;
        std::string err;
        if (!opp.load(text, &err)) {
            std::cerr << "Grammar error: " << err << std::endl;
            return 1;
        }
        std::cout << "========================================" << std::endl;
        std::cout << "   OPERATOR-PRECEDENCE PARSER: " << opp_grammar << std::endl;
        std::cout << "========================================" << std::endl;
        opp.build();
        opp.print(std::cout);
        bool accepted = opp.isOperatorPrecedence();
        if (opp_has_input) {
            std::vector<std::string> toks;
            std::istringstream is(opp_input);
            std::string t;
            while (is >> t) toks.push_back(t);
            accepted = opp.parse(toks, std::cout);
            std::cout << (accepted ? "Input ACCEPTED." : "Input REJECTED.") << std::endl;
        }
        tool_status |= accepted ? 0 : 1;
    }

    if (show_sdt) {
        tool_status |= runSDTDemo(sdt_expr, std::cout) ? 0 : 1;
    }

    if (filename.empty() && (show_ll1 || show_lr || show_opp || show_sdt)) return tool_status;

    if (filename.empty()) {
        std::cerr << "Error: No input file specified." << std::endl;
        return 1;
    }

    FILE* file = fopen(filename.c_str(), "r");
    if (!file) {
        std::cerr << "Error: Could not open source file '" << filename << "'." << std::endl;
        return 1;
    }

    printBanner();
    std::cout << "Compiling: " << filename << " ...\n" << std::endl;

    // Hand-written front end (scanner + recursive-descent parser), independent of Flex/Bison
    if (show_tokens || run_rdp) {
        std::ifstream src_in(filename);
        std::stringstream buffer;
        buffer << src_in.rdbuf();
        const std::string source = buffer.str();

        if (show_tokens) {
            std::cout << "========================================" << std::endl;
            std::cout << "      TOKEN STREAM (hand-written scanner)" << std::endl;
            std::cout << "========================================" << std::endl;
            std::cout << rdDumpTokens(source) << std::endl;
        }
        if (run_rdp) {
            RDResult rd = rdParse(source, show_rdp_tree);
            for (const auto& m : rd.messages) std::cerr << "[RDP] " << m << std::endl;
            if (show_rdp_tree && !rd.tree.empty()) {
                std::cout << "========================================" << std::endl;
                std::cout << "   PARSE TREE (recursive-descent LL(1))  " << std::endl;
                std::cout << "========================================" << std::endl;
                std::cout << rd.tree << std::endl;
            }
            if (rd.ok) std::cout << "[RDP] Recursive-descent parser: program accepted (0 errors)." << std::endl;
            else std::cout << "[RDP] Recursive-descent parser: " << rd.messages.size() << " error(s) found." << std::endl;
        }
    }

    yyin = file;
    int parse_result = yyparse();
    fclose(file);

    if (parse_result != 0 || syntax_errors > 0 || root_ast == nullptr) {
        std::cerr << "\n[FAILURE] Compilation Aborted: Syntax Errors Detected." << std::endl;
        delete root_ast;
        return 1;
    }

    std::cout << "[SUCCESS] Phase 1 Complete: 0 Syntax Errors Detected." << std::endl;

    // AST Display
    if (show_ast) {
        std::cout << "\n========================================" << std::endl;
        std::cout << "       ABSTRACT SYNTAX TREE (AST)       " << std::endl;
        std::cout << "========================================" << std::endl;
        root_ast->print(0);
    }

    // Phase 2: Semantic Analysis & Symbol Tables
    std::cout << "\n--- Starting Semantic Analysis & Type Checking ---" << std::endl;
    SemanticAnalyzer analyzer;
    bool semantic_success = analyzer.analyze(root_ast);

    if (show_symbols) {
        analyzer.printAllSymbolTables();
    }

    if (!semantic_success) {
        std::cerr << "\n[FAILURE] Compilation Aborted: Semantic Verification Failed." << std::endl;
        delete root_ast;
        return 1;
    }

    std::cout << "[SUCCESS] Phase 2.1 Complete: Semantic Analysis & Type Safety Verified." << std::endl;

    // Phase 2: TAC Generation
    std::cout << "\n--- Generating Three-Address Code (TAC) ---" << std::endl;
    TACGenerator tac_gen;
    tac_gen.generate(root_ast);
    const auto& raw_tac = tac_gen.getInstructions();

    if (show_tac || (!show_ast && !show_symbols && !show_cfg && !show_opt && !show_mips && !run_vm)) {
        tac_gen.printTAC();
    }
    std::cout << "[SUCCESS] Phase 2.2 Complete: TAC Intermediate Code Generated." << std::endl;

    if (show_dag) {
        printBlockDAGs(raw_tac, std::cout);
    }
    if (show_dagcode) {
        printDAGCodeGen(raw_tac, std::cout);
    }
    if (show_dataflow) {
        printDataFlow(raw_tac, std::cout);
    }

    // Phase 3.1: Control Flow Graph & Basic Blocks
    ControlFlowGraph cfg;
    cfg.build(raw_tac);

    if (show_cfg) {
        cfg.printBlocks();
        cfg.printDOT();
    }

    // Phase 3.2: Optimization Passes
    Optimizer optimizer;
    std::vector<TACInstruction> opt_tac = no_opt ? raw_tac : optimizer.optimize(raw_tac);

    if (show_opt) {
        optimizer.printComparison(raw_tac, opt_tac);
    }

    // Phase 3.3: MIPS32 Target Code Generation
    MIPSCodeGenerator mips_gen;
    std::string mips_asm = mips_gen.generate(opt_tac);

    if (show_mips) {
        mips_gen.printMIPS(mips_asm);

        // Same program without register allocation, for the cost comparison
        MIPSCodeGenerator naive_gen(false);
        naive_gen.generate(opt_tac);
        mips_gen.printReport(naive_gen.getStats());
    }

    // Phase 3.4: VM Runtime Execution
    if (run_vm) {
        VMEngine vm;
        vm.execute(opt_tac);
    }

    std::cout << "[SUCCESS] All Compiler Phases Completed Successfully." << std::endl;

    delete root_ast;
    return 0;
}
