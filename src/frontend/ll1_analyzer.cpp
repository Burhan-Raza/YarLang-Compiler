#include "ll1_analyzer.h"
#include <algorithm>
#include <iomanip>
#include <iostream>
#include <sstream>

// ---------------------------------------------------------------------------
// YaarLang grammar in LL(1) form.
//   Left recursion removed : StmtList, every binary-operator level (Expr .. MulE)
//   Left factored          : IdStmt/IdTail, Primary/PrimTail, ElsePart/ElseTail
//   Dangling else          : blocks are mandatory ({ }), so an 'warna' always
//                            belongs to the nearest 'agar'; ElsePart -> warna ...
//                            | eps is conflict-free because 'warna' is not in
//                            FOLLOW(ElsePart).
// ---------------------------------------------------------------------------
const char* yaarLL1Grammar() {
    return
        "Program   -> sun yaar { StmtList } khatam yaar\n"
        "StmtList  -> Stmt StmtList | eps\n"
        "Stmt      -> VarDecl | ArrDecl | IdStmt | IoStmt | IfStmt | SwitchStmt | WhileStmt"
                    " | ForStmt | DoStmt | BreakStmt | ContStmt | FuncDecl | ReturnStmt | Block\n"
        "Block     -> { StmtList }\n"
        "Type      -> number | float | char | string | bool\n"
        "VarDecl   -> rakh yaar Type ID = Expr ;\n"
        "ArrDecl   -> list yaar Type ID [ INTLIT ] ;\n"
        "IdStmt    -> ID IdTail\n"
        "IdTail    -> = Expr ; | [ Expr ] = Expr ;\n"
        "IoStmt    -> bol yaar ( Expr ) ; | puch yaar ( ID ) ;\n"
        "IfStmt    -> agar yaar ( Expr ) Block ElsePart\n"
        "ElsePart  -> warna ElseTail | eps\n"
        "ElseTail  -> agar ( Expr ) Block ElsePart | Block\n"
        "SwitchStmt -> dekh yaar ( Expr ) { CaseList }\n"
        "CaseList  -> sardi Literal : StmtList CaseList | garmi : StmtList | eps\n"
        "WhileStmt -> jab tak yaar ( Expr ) Block\n"
        "ForStmt   -> ghoom yaar ( ForInit ; Expr ; ForStep ) Block\n"
        "ForInit   -> rakh yaar Type ID = Expr | ID = Expr | eps\n"
        "ForStep   -> ID = Expr | eps\n"
        "DoStmt    -> chala yaar Block jab tak yaar ( Expr ) ;\n"
        "BreakStmt -> bas kar yaar ;\n"
        "ContStmt  -> agay chal yaar ;\n"
        "FuncDecl  -> jugaad Type ID ( Params ) Block\n"
        "Params    -> Type ID ParamsTail | eps\n"
        "ParamsTail -> , Type ID ParamsTail | eps\n"
        "ReturnStmt -> de yaar Expr ;\n"
        "Expr      -> AndE OrP\n"
        "OrP       -> || AndE OrP | eps\n"
        "AndE      -> EqE AndP\n"
        "AndP      -> && EqE AndP | eps\n"
        "EqE       -> RelE EqP\n"
        "EqP       -> == RelE EqP | != RelE EqP | eps\n"
        "RelE      -> AddE RelP\n"
        "RelP      -> < AddE RelP | > AddE RelP | <= AddE RelP | >= AddE RelP | eps\n"
        "AddE      -> MulE AddP\n"
        "AddP      -> + MulE AddP | - MulE AddP | eps\n"
        "MulE      -> Unary MulP\n"
        "MulP      -> * Unary MulP | / Unary MulP | % Unary MulP | eps\n"
        "Unary     -> ! Unary | - Unary | Primary\n"
        "Primary   -> ID PrimTail | Literal | ( Expr )\n"
        "PrimTail  -> [ Expr ] | ( Args ) | eps\n"
        "Args      -> Expr ArgsTail | eps\n"
        "ArgsTail  -> , Expr ArgsTail | eps\n"
        "Literal   -> INTLIT | FLOATLIT | CHARLIT | STRLIT | pakka | topi\n";
}

static const std::string EPS = "eps";
static const std::string END = "$";

bool LL1Analyzer::isNonterminal(const std::string& s) const {
    return nullable_.count(s) > 0;
}

bool LL1Analyzer::load(const std::string& text, std::string* error) {
    productions.clear();
    nonterminals.clear();
    terminals.clear();
    nullable_.clear();
    first_.clear();
    follow_.clear();
    table.clear();
    conflicts.clear();

    std::istringstream in(text);
    std::string line;
    int lineno = 0;
    while (std::getline(in, line)) {
        ++lineno;
        std::istringstream ls(line);
        std::vector<std::string> toks;
        std::string t;
        while (ls >> t) toks.push_back(t);
        if (toks.empty()) continue;
        if (toks.size() < 2 || toks[1] != "->") {
            if (error) *error = "line " + std::to_string(lineno) + ": expected 'A -> ...'";
            return false;
        }
        const std::string lhs = toks[0];
        if (!nullable_.count(lhs)) {
            nullable_[lhs] = false;
            nonterminals.push_back(lhs);
        }
        Production p{lhs, {}};
        for (size_t i = 2; i <= toks.size(); ++i) {
            if (i == toks.size() || toks[i] == "|") {
                productions.push_back(p);
                p.rhs.clear();
            } else if (toks[i] != EPS) {
                p.rhs.push_back(toks[i]);
            }
        }
    }
    for (const auto& p : productions)
        for (const auto& s : p.rhs)
            if (!isNonterminal(s)) terminals.insert(s);
    return !productions.empty();
}

std::set<std::string> LL1Analyzer::firstOfSequence(const std::vector<std::string>& seq, size_t from,
                                                   bool* all_nullable) const {
    std::set<std::string> result;
    bool nullable_all = true;
    for (size_t i = from; i < seq.size(); ++i) {
        const std::string& s = seq[i];
        if (!isNonterminal(s)) {
            result.insert(s);
            nullable_all = false;
            break;
        }
        const auto& f = first_.at(s);
        result.insert(f.begin(), f.end());
        if (!nullable_.at(s)) { nullable_all = false; break; }
    }
    if (all_nullable) *all_nullable = nullable_all;
    return result;
}

void LL1Analyzer::analyze() {
    for (const auto& nt : nonterminals) { first_[nt]; follow_[nt]; }

    // nullable
    bool changed = true;
    while (changed) {
        changed = false;
        for (const auto& p : productions) {
            if (nullable_[p.lhs]) continue;
            bool all = true;
            for (const auto& s : p.rhs)
                if (!isNonterminal(s) || !nullable_[s]) { all = false; break; }
            if (all) { nullable_[p.lhs] = true; changed = true; }
        }
    }

    // FIRST
    changed = true;
    while (changed) {
        changed = false;
        for (const auto& p : productions) {
            bool dummy;
            auto f = firstOfSequence(p.rhs, 0, &dummy);
            auto& dst = first_[p.lhs];
            for (const auto& x : f)
                if (dst.insert(x).second) changed = true;
        }
    }

    // FOLLOW
    follow_[nonterminals.front()].insert(END);
    changed = true;
    while (changed) {
        changed = false;
        for (const auto& p : productions) {
            for (size_t i = 0; i < p.rhs.size(); ++i) {
                const std::string& b = p.rhs[i];
                if (!isNonterminal(b)) continue;
                bool rest_nullable;
                auto f = firstOfSequence(p.rhs, i + 1, &rest_nullable);
                auto& dst = follow_[b];
                for (const auto& x : f)
                    if (dst.insert(x).second) changed = true;
                if (rest_nullable)
                    for (const auto& x : follow_[p.lhs])
                        if (dst.insert(x).second) changed = true;
            }
        }
    }

    // Predictive table
    for (size_t idx = 0; idx < productions.size(); ++idx) {
        const auto& p = productions[idx];
        bool all_nullable;
        auto f = firstOfSequence(p.rhs, 0, &all_nullable);
        for (const auto& a : f) table[p.lhs][a].push_back(static_cast<int>(idx));
        if (all_nullable)
            for (const auto& b : follow_[p.lhs]) table[p.lhs][b].push_back(static_cast<int>(idx));
    }
    for (const auto& row : table)
        for (const auto& cell : row.second)
            if (cell.second.size() > 1) {
                std::string msg = "M[" + row.first + ", " + cell.first + "] has " +
                                  std::to_string(cell.second.size()) + " productions:";
                for (int i : cell.second) msg += "  (" + prodToString(i) + ")";
                conflicts.push_back(msg);
            }
}

const std::set<std::string>& LL1Analyzer::first(const std::string& nt) const { return first_.at(nt); }
const std::set<std::string>& LL1Analyzer::follow(const std::string& nt) const { return follow_.at(nt); }
bool LL1Analyzer::nullable(const std::string& nt) const { return nullable_.at(nt); }

std::string LL1Analyzer::prodToString(int idx) const {
    const auto& p = productions[idx];
    std::string s = p.lhs + " -> ";
    if (p.rhs.empty()) return s + "eps";
    for (size_t i = 0; i < p.rhs.size(); ++i) s += (i ? " " : "") + p.rhs[i];
    return s;
}

static std::string setToString(const std::set<std::string>& s) {
    std::string r = "{ ";
    bool firstItem = true;
    for (const auto& x : s) { if (!firstItem) r += ", "; r += x; firstItem = false; }
    return r + " }";
}

void LL1Analyzer::print(std::ostream& os) const {
    os << "\n========================================================\n";
    os << "   LL(1) ANALYSIS OF THE YAARLANG GRAMMAR (FIRST/FOLLOW)\n";
    os << "========================================================\n";
    os << "Productions after left-recursion elimination & left factoring ("
       << productions.size() << " productions, " << nonterminals.size() << " non-terminals):\n";
    for (size_t i = 0; i < productions.size(); ++i)
        os << "  (" << std::setw(2) << i + 1 << ") " << prodToString(static_cast<int>(i)) << "\n";

    os << "\nNullable non-terminals: ";
    for (const auto& nt : nonterminals) if (nullable_.at(nt)) os << nt << " ";
    os << "\n\nFIRST sets:\n";
    for (const auto& nt : nonterminals)
        os << "  FIRST(" << nt << ") = " << setToString(first_.at(nt)) << (nullable_.at(nt) ? " + eps" : "") << "\n";
    os << "\nFOLLOW sets:\n";
    for (const auto& nt : nonterminals)
        os << "  FOLLOW(" << nt << ") = " << setToString(follow_.at(nt)) << "\n";

    os << "\nLL(1) parsing table  M[non-terminal, terminal] = production number:\n";
    for (const auto& nt : nonterminals) {
        auto it = table.find(nt);
        if (it == table.end()) continue;
        os << "  " << nt << ":";
        for (const auto& cell : it->second) {
            os << "  [" << cell.first << "]=";
            for (size_t k = 0; k < cell.second.size(); ++k) os << (k ? "/" : "") << cell.second[k] + 1;
        }
        os << "\n";
    }

    os << "\n";
    if (conflicts.empty()) {
        os << "RESULT: no table cell has more than one production -> the grammar is LL(1).\n";
    } else {
        os << "RESULT: grammar is NOT LL(1). Conflicts:\n";
        for (const auto& c : conflicts) os << "  " << c << "\n";
    }
}
