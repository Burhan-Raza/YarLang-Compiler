#ifndef YAAR_LR_GENERATOR_H
#define YAAR_LR_GENERATOR_H

#include <functional>
#include <iosfwd>
#include <map>
#include <set>
#include <string>
#include <vector>

// Bottom-up (LR) parser-table generator.
//
// Builds, for any context-free grammar, the item-set automaton and the
// ACTION / GOTO tables of
//   LR(0)   - canonical LR(0) items, reduce on every terminal,
//   SLR(1)  - LR(0) items, reduce A -> a only on FOLLOW(A),
//   CLR(1)  - canonical LR(1) items (lookahead carried in every item),
//   LALR(1) - CLR(1) states that have the same core merged,
// reports shift/reduce and reduce/reduce conflicts, and drives a table-based
// shift-reduce parser that prints its stack, input and action at every step.
//
// Grammar text format (same as the LL(1) analyzer): one rule per line,
// "A -> x y | z | eps"; symbols are separated by spaces; any symbol that is
// never a left-hand side is a terminal. The first rule defines the start symbol.
class LRGenerator {
public:
    enum Method { LR0, SLR1, LALR1, CLR1 };

    bool load(const std::string& grammar_text, std::string* error = nullptr);
    void build(Method m);

    int stateCount() const { return static_cast<int>(states_.size()); }
    const std::vector<std::string>& conflicts() const { return conflicts_; }
    Method method() const { return method_; }

    void printGrammar(std::ostream& os) const;
    void printStates(std::ostream& os) const;
    void printTable(std::ostream& os) const;

    // Shift-reduce parse of a sequence of terminal names; prints the trace.
    // A cell with a conflict is resolved in favour of shift.
    // With `action`, every reduction computes a semantic value from the values
    // of the right-hand-side symbols (S-attributed evaluation); `lexemes` gives
    // the value of every input terminal.
    typedef std::function<std::string(int prod, const std::vector<std::string>& rhs_values)> ReduceAction;
    bool parse(const std::vector<std::string>& tokens, std::ostream& trace,
               const std::vector<std::string>* lexemes = nullptr, ReduceAction action = nullptr) const;
    std::string productionString(int prod) const;

    static const char* methodName(Method m);
    static bool methodFromString(const std::string& s, Method* out);

    // Built-in demo grammars ("expr", "slr-fail", "lalr-fail", "dangling-else", "yaar-expr").
    static const char* builtinGrammar(const std::string& name);
    static std::vector<std::string> builtinNames();

    // Builds all four automata for the grammar and prints a comparison table.
    static void printComparison(const std::string& grammar_text, std::ostream& os);

private:
    struct Item {
        int prod, dot, la;   // la = -1 for LR(0) items
        bool operator<(const Item& o) const {
            if (prod != o.prod) return prod < o.prod;
            if (dot != o.dot) return dot < o.dot;
            return la < o.la;
        }
        bool operator==(const Item& o) const { return prod == o.prod && dot == o.dot && la == o.la; }
    };
    typedef std::set<Item> ItemSet;
    struct Action {
        char type;   // 's' shift, 'r' reduce, 'a' accept
        int target;  // state or production
        bool operator<(const Action& o) const {
            static const std::string order = "asr";
            size_t a = order.find(type), b = order.find(o.type);
            if (a != b) return a < b;
            return target < o.target;
        }
        bool operator==(const Action& o) const { return type == o.type && target == o.target; }
    };
    struct Prod { int lhs; std::vector<int> rhs; };

    // grammar
    std::vector<std::string> names_;
    std::vector<bool> is_term_;
    std::map<std::string, int> id_;
    std::vector<Prod> prods_;                  // prods_[0] is the augmented production
    std::vector<std::vector<int>> prods_of_;   // symbol -> productions
    std::vector<bool> nullable_;
    std::vector<std::set<int>> first_, follow_;
    int end_ = 0;                              // id of '$'
    std::vector<int> terminals_, nonterminals_;

    // automaton + tables
    Method method_ = LALR1;
    std::vector<ItemSet> states_;
    std::vector<std::map<int, int>> trans_;
    std::vector<std::map<int, std::vector<Action>>> action_;
    std::vector<std::map<int, int>> goto_;
    std::vector<std::string> conflicts_;

    void computeSets();
    std::set<int> firstOfSeq(const std::vector<int>& seq, size_t from, int la) const;
    void closure(ItemSet& s, bool lr1) const;
    ItemSet gotoSet(const ItemSet& s, int sym, bool lr1) const;
    void buildCollection(bool lr1);
    void mergeLALR();
    void fillTables();
    std::string itemToString(const Item& it) const;
    std::string actionToString(const std::vector<Action>& cell) const;
};

#endif // YAAR_LR_GENERATOR_H
