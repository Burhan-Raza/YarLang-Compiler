#ifndef YAAR_OP_PRECEDENCE_H
#define YAAR_OP_PRECEDENCE_H

#include <iosfwd>
#include <map>
#include <set>
#include <string>
#include <vector>

// Operator-precedence (bottom-up) parser generator and driver.
//
// For an *operator grammar* (no epsilon productions, no two adjacent
// non-terminals on any right-hand side) it computes
//   LEADING(A) / TRAILING(A),
//   the precedence relations between terminals  a <. b,  a =. b,  a .> b,
//   the linear precedence functions f and g (when they exist),
// and runs the classic shift-reduce algorithm that uses only the relation
// between the top-most terminal of the stack and the next input terminal.
//
// Ambiguous operator grammars (E -> E + E | E * E ...) give cells that are
// both <. and .>; as in Yacc/Bison they are resolved with declarations
//     %left + -
//     %left * /
// written in the grammar text, lowest precedence first.
//
// Grammar text: "A -> x y | z" per line (first rule = start symbol); symbols
// separated by spaces; a symbol that is never a left-hand side is a terminal.
class OperatorPrecedence {
public:
    bool load(const std::string& grammar_text, std::string* error = nullptr);
    void build();

    bool isOperatorPrecedence() const { return conflicts_.empty(); }
    const std::vector<std::string>& conflicts() const { return conflicts_; }

    void print(std::ostream& os) const;

    // Parses a sequence of terminal names, printing stack / input / action.
    bool parse(const std::vector<std::string>& tokens, std::ostream& trace) const;

    static const char* builtinGrammar(const std::string& name);
    static std::vector<std::string> builtinNames();

private:
    struct Prod { int lhs; std::vector<int> rhs; };
    enum Assoc { LEFT, RIGHT, NONASSOC };
    struct Decl { int level; Assoc assoc; };

    std::vector<std::string> names_;
    std::vector<bool> is_term_;
    std::map<std::string, int> id_;
    std::vector<Prod> prods_;
    std::vector<int> terminals_;              // includes '$' (last)
    std::vector<int> nonterminals_;
    int end_ = 0;
    int start_ = -1;
    std::map<int, Decl> decls_;               // terminal -> precedence declaration

    std::map<int, std::set<int>> leading_, trailing_;
    std::map<std::pair<int, int>, char> rel_; // '<', '=', '>'  (absent = error)
    std::vector<std::string> conflicts_;
    int resolved_ = 0;                        // cells settled by %left/%right declarations

    std::map<int, int> f_, g_;                // precedence functions
    bool have_functions_ = false;

    char relation(int a, int b) const;
    void computeLeadingTrailing();
    void computeRelations();
    void computeFunctions();
    std::string prodToString(const Prod& p) const;
};

#endif // YAAR_OP_PRECEDENCE_H
