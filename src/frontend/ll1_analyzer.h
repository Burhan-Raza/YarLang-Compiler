#ifndef YAAR_LL1_ANALYZER_H
#define YAAR_LL1_ANALYZER_H

#include <iosfwd>
#include <map>
#include <set>
#include <string>
#include <vector>

// Computes nullable / FIRST / FOLLOW sets and the predictive-parsing (LL(1))
// table of a context-free grammar, and reports LL(1) conflicts.
//
// The grammar of YaarLang after
//   * left-recursion elimination (expression levels, statement lists) and
//   * left factoring (identifier statements, if/else-if chains, calls/indexing)
// is built in (see yaarLL1Grammar()). It is the grammar that the hand-written
// recursive-descent parser in rd_parser.cpp implements, one function per
// non-terminal.
class LL1Analyzer {
public:
    struct Production {
        std::string lhs;
        std::vector<std::string> rhs;   // empty = epsilon
    };

    // Grammar text: one rule per line, "A -> x y | z | eps". Symbols are
    // separated by spaces; a symbol that appears as a left-hand side is a
    // non-terminal, every other symbol is a terminal.
    bool load(const std::string& grammar_text, std::string* error = nullptr);
    void analyze();

    bool isLL1() const { return conflicts.empty(); }
    const std::set<std::string>& first(const std::string& nt) const;
    const std::set<std::string>& follow(const std::string& nt) const;
    bool nullable(const std::string& nt) const;

    void print(std::ostream& os) const;

private:
    std::vector<Production> productions;
    std::vector<std::string> nonterminals;               // in order of appearance
    std::set<std::string> terminals;
    std::map<std::string, bool> nullable_;
    std::map<std::string, std::set<std::string>> first_, follow_;
    // table[A][a] = indices of the productions predicted for (A, a)
    std::map<std::string, std::map<std::string, std::vector<int>>> table;
    std::vector<std::string> conflicts;

    bool isNonterminal(const std::string& s) const;
    std::set<std::string> firstOfSequence(const std::vector<std::string>& seq, size_t from,
                                          bool* all_nullable) const;
    std::string prodToString(int idx) const;
};

// The built-in LL(1) form of the YaarLang grammar.
const char* yaarLL1Grammar();

#endif // YAAR_LL1_ANALYZER_H
