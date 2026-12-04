#include "lr_generator.h"
#include <algorithm>
#include <deque>
#include <iomanip>
#include <iostream>
#include <sstream>

// ---------------------------------------------------------------------------
// Built-in demo grammars
// ---------------------------------------------------------------------------
const char* LRGenerator::builtinGrammar(const std::string& name) {
    if (name == "expr")          // textbook expression grammar: SLR(1)
        return "E -> E + T | T\n"
               "T -> T * F | F\n"
               "F -> ( E ) | id\n";
    if (name == "slr-fail")      // LALR(1) but NOT SLR(1): FOLLOW(R) contains '='
        return "S -> L = R | R\n"
               "L -> * R | id\n"
               "R -> L\n";
    if (name == "lalr-fail")     // LR(1) but NOT LALR(1): merging creates a reduce/reduce conflict
        return "S -> a A d | b B d | a B e | b A e\n"
               "A -> c\n"
               "B -> c\n";
    if (name == "dangling-else") // ambiguous: shift/reduce conflict on 'warna'
        return "S -> agar ( c ) S | agar ( c ) S warna S | x ;\n";
    if (name == "yaar-expr")     // the expression part of the YaarLang BNF (left-recursive, as in Bison)
        return "Expr    -> Expr || AndE | AndE\n"
               "AndE    -> AndE && EqE | EqE\n"
               "EqE     -> EqE == RelE | EqE != RelE | RelE\n"
               "RelE    -> RelE < AddE | RelE > AddE | RelE <= AddE | RelE >= AddE | AddE\n"
               "AddE    -> AddE + MulE | AddE - MulE | MulE\n"
               "MulE    -> MulE * Unary | MulE / Unary | MulE % Unary | Unary\n"
               "Unary   -> ! Unary | - Unary | Primary\n"
               "Primary -> ID | ID [ Expr ] | ID ( Args ) | Literal | ( Expr )\n"
               "Args    -> ArgList | eps\n"
               "ArgList -> ArgList , Expr | Expr\n"
               "Literal -> INTLIT | FLOATLIT | CHARLIT | STRLIT | pakka | topi\n";
    return nullptr;
}

std::vector<std::string> LRGenerator::builtinNames() {
    return {"expr", "slr-fail", "lalr-fail", "dangling-else", "yaar-expr"};
}

const char* LRGenerator::methodName(Method m) {
    switch (m) {
        case LR0: return "LR(0)";
        case SLR1: return "SLR(1)";
        case LALR1: return "LALR(1)";
        default: return "CLR(1)";
    }
}

bool LRGenerator::methodFromString(const std::string& s, Method* out) {
    std::string l;
    for (char c : s) l += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (l == "lr0" || l == "lr(0)") *out = LR0;
    else if (l == "slr" || l == "slr1" || l == "slr(1)") *out = SLR1;
    else if (l == "lalr" || l == "lalr1" || l == "lalr(1)") *out = LALR1;
    else if (l == "clr" || l == "clr1" || l == "clr(1)" || l == "lr1" || l == "lr(1)") *out = CLR1;
    else return false;
    return true;
}

// ---------------------------------------------------------------------------
// Grammar loading and FIRST/FOLLOW
// ---------------------------------------------------------------------------
bool LRGenerator::load(const std::string& text, std::string* error) {
    names_.clear(); is_term_.clear(); id_.clear(); prods_.clear(); prods_of_.clear();
    terminals_.clear(); nonterminals_.clear();
    states_.clear(); trans_.clear(); action_.clear(); goto_.clear(); conflicts_.clear();

    std::vector<std::vector<std::string>> lines;
    std::istringstream in(text);
    std::string line;
    int lineno = 0;
    std::vector<std::string> lhs_order;
    std::set<std::string> lhs_set;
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
        if (lhs_set.insert(toks[0]).second) lhs_order.push_back(toks[0]);
        lines.push_back(toks);
    }
    if (lines.empty()) { if (error) *error = "empty grammar"; return false; }

    auto intern = [&](const std::string& s, bool term) {
        auto it = id_.find(s);
        if (it != id_.end()) return it->second;
        int id = static_cast<int>(names_.size());
        names_.push_back(s);
        is_term_.push_back(term);
        id_[s] = id;
        return id;
    };
    end_ = intern("$", true);
    const std::string start = lines.front()[0];
    const std::string aug = start + "'";
    int aug_id = intern(aug, false);
    for (const auto& n : lhs_order) intern(n, false);

    prods_.push_back({aug_id, {intern(start, false)}});
    for (const auto& toks : lines) {
        int lhs = intern(toks[0], false);
        Prod p{lhs, {}};
        for (size_t i = 2; i <= toks.size(); ++i) {
            if (i == toks.size() || toks[i] == "|") {
                prods_.push_back(p);
                p.rhs.clear();
            } else if (toks[i] != "eps") {
                p.rhs.push_back(intern(toks[i], lhs_set.count(toks[i]) == 0));
            }
        }
    }

    prods_of_.assign(names_.size(), {});
    for (size_t i = 0; i < prods_.size(); ++i) prods_of_[prods_[i].lhs].push_back(static_cast<int>(i));
    for (size_t i = 0; i < names_.size(); ++i) {
        if (static_cast<int>(i) == end_) continue;
        (is_term_[i] ? terminals_ : nonterminals_).push_back(static_cast<int>(i));
    }
    terminals_.push_back(end_);
    computeSets();
    return true;
}

std::set<int> LRGenerator::firstOfSeq(const std::vector<int>& seq, size_t from, int la) const {
    std::set<int> r;
    for (size_t i = from; i < seq.size(); ++i) {
        int s = seq[i];
        if (is_term_[s]) { r.insert(s); return r; }
        r.insert(first_[s].begin(), first_[s].end());
        if (!nullable_[s]) return r;
    }
    if (la >= 0) r.insert(la);
    return r;
}

void LRGenerator::computeSets() {
    size_t n = names_.size();
    nullable_.assign(n, false);
    first_.assign(n, {});
    follow_.assign(n, {});
    for (int t : terminals_) first_[t].insert(t);

    bool changed = true;
    while (changed) {
        changed = false;
        for (const auto& p : prods_) {
            bool all = true;
            for (int s : p.rhs) if (!nullable_[s]) { all = false; break; }
            if (all && !nullable_[p.lhs]) { nullable_[p.lhs] = true; changed = true; }
            auto f = firstOfSeq(p.rhs, 0, -1);
            for (int x : f) if (first_[p.lhs].insert(x).second) changed = true;
        }
    }
    follow_[prods_[0].lhs].insert(end_);
    changed = true;
    while (changed) {
        changed = false;
        for (const auto& p : prods_) {
            for (size_t i = 0; i < p.rhs.size(); ++i) {
                int b = p.rhs[i];
                if (is_term_[b]) continue;
                bool rest_nullable = true;
                for (size_t j = i + 1; j < p.rhs.size(); ++j) if (!nullable_[p.rhs[j]]) { rest_nullable = false; break; }
                auto f = firstOfSeq(p.rhs, i + 1, -1);
                for (int x : f) if (follow_[b].insert(x).second) changed = true;
                if (rest_nullable)
                    for (int x : follow_[p.lhs]) if (follow_[b].insert(x).second) changed = true;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Item-set construction
// ---------------------------------------------------------------------------
void LRGenerator::closure(ItemSet& s, bool lr1) const {
    std::deque<Item> work(s.begin(), s.end());
    while (!work.empty()) {
        Item it = work.front(); work.pop_front();
        const Prod& p = prods_[it.prod];
        if (it.dot >= static_cast<int>(p.rhs.size())) continue;
        int b = p.rhs[it.dot];
        if (is_term_[b]) continue;
        std::set<int> las;
        if (lr1) las = firstOfSeq(p.rhs, it.dot + 1, it.la);
        else las.insert(-1);
        for (int q : prods_of_[b])
            for (int a : las) {
                Item ni{q, 0, a};
                if (s.insert(ni).second) work.push_back(ni);
            }
    }
}

LRGenerator::ItemSet LRGenerator::gotoSet(const ItemSet& s, int sym, bool lr1) const {
    ItemSet r;
    for (const auto& it : s) {
        const Prod& p = prods_[it.prod];
        if (it.dot < static_cast<int>(p.rhs.size()) && p.rhs[it.dot] == sym)
            r.insert({it.prod, it.dot + 1, it.la});
    }
    if (!r.empty()) closure(r, lr1);
    return r;
}

void LRGenerator::buildCollection(bool lr1) {
    states_.clear();
    trans_.clear();
    std::map<ItemSet, int> index;
    ItemSet start;
    start.insert({0, 0, lr1 ? end_ : -1});
    closure(start, lr1);
    states_.push_back(start);
    trans_.emplace_back();
    index[start] = 0;
    for (size_t i = 0; i < states_.size(); ++i) {
        std::set<int> syms;
        for (const auto& it : states_[i]) {
            const Prod& p = prods_[it.prod];
            if (it.dot < static_cast<int>(p.rhs.size())) syms.insert(p.rhs[it.dot]);
        }
        for (int x : syms) {
            ItemSet g = gotoSet(states_[i], x, lr1);
            auto f = index.find(g);
            int target;
            if (f == index.end()) {
                target = static_cast<int>(states_.size());
                index[g] = target;
                states_.push_back(g);
                trans_.emplace_back();
            } else target = f->second;
            trans_[i][x] = target;
        }
    }
}

// Merge canonical LR(1) states that have identical cores (item sets without lookaheads).
void LRGenerator::mergeLALR() {
    std::map<std::set<std::pair<int, int>>, int> core_index;
    std::vector<int> remap(states_.size());
    std::vector<ItemSet> merged;
    for (size_t i = 0; i < states_.size(); ++i) {
        std::set<std::pair<int, int>> core;
        for (const auto& it : states_[i]) core.insert({it.prod, it.dot});
        auto f = core_index.find(core);
        if (f == core_index.end()) {
            core_index[core] = static_cast<int>(merged.size());
            remap[i] = static_cast<int>(merged.size());
            merged.push_back(states_[i]);
        } else {
            remap[i] = f->second;
            merged[f->second].insert(states_[i].begin(), states_[i].end());
        }
    }
    std::vector<std::map<int, int>> nt(merged.size());
    for (size_t i = 0; i < states_.size(); ++i)
        for (const auto& kv : trans_[i]) nt[remap[i]][kv.first] = remap[kv.second];
    states_ = merged;
    trans_ = nt;
}

void LRGenerator::fillTables() {
    action_.assign(states_.size(), {});
    goto_.assign(states_.size(), {});
    conflicts_.clear();

    for (size_t s = 0; s < states_.size(); ++s) {
        auto add = [&](int term, Action a) {
            auto& cell = action_[s][term];
            if (std::find(cell.begin(), cell.end(), a) == cell.end()) cell.push_back(a);
        };
        for (const auto& kv : trans_[s]) {
            if (is_term_[kv.first]) add(kv.first, {'s', kv.second});
            else goto_[s][kv.first] = kv.second;
        }
        for (const auto& it : states_[s]) {
            const Prod& p = prods_[it.prod];
            if (it.dot < static_cast<int>(p.rhs.size())) continue;
            if (it.prod == 0) { add(end_, {'a', 0}); continue; }
            if (method_ == LR0) {
                for (int t : terminals_) add(t, {'r', it.prod});
            } else if (method_ == SLR1) {
                for (int t : follow_[p.lhs]) add(t, {'r', it.prod});
            } else {
                add(it.la, {'r', it.prod});
            }
        }
        for (auto& kv : action_[s]) {
            std::sort(kv.second.begin(), kv.second.end());
            if (kv.second.size() > 1) {
                bool has_shift = false;
                int reduces = 0;
                for (const auto& a : kv.second) { if (a.type == 's') has_shift = true; if (a.type == 'r') ++reduces; }
                std::string kind = (has_shift && reduces) ? "shift/reduce" : "reduce/reduce";
                conflicts_.push_back("state " + std::to_string(s) + " on '" + names_[kv.first] + "': " +
                                     kind + " conflict (" + actionToString(kv.second) + ")");
            }
        }
    }
}

void LRGenerator::build(Method m) {
    method_ = m;
    bool lr1 = (m == LALR1 || m == CLR1);
    buildCollection(lr1);
    if (m == LALR1) mergeLALR();
    fillTables();
}

// ---------------------------------------------------------------------------
// Printing
// ---------------------------------------------------------------------------
std::string LRGenerator::itemToString(const Item& it) const {
    const Prod& p = prods_[it.prod];
    std::string s = names_[p.lhs] + " ->";
    for (int i = 0; i <= static_cast<int>(p.rhs.size()); ++i) {
        if (i == it.dot) s += " .";
        if (i < static_cast<int>(p.rhs.size())) s += " " + names_[p.rhs[i]];
    }
    return s;
}

std::string LRGenerator::actionToString(const std::vector<Action>& cell) const {
    std::string s;
    for (size_t i = 0; i < cell.size(); ++i) {
        if (i) s += "/";
        if (cell[i].type == 'a') s += "acc";
        else s += std::string(1, cell[i].type) + std::to_string(cell[i].target);
    }
    return s;
}

void LRGenerator::printGrammar(std::ostream& os) const {
    os << "Augmented grammar (" << prods_.size() << " productions):\n";
    for (size_t i = 0; i < prods_.size(); ++i) {
        os << "  (" << std::setw(2) << i << ") " << names_[prods_[i].lhs] << " ->";
        if (prods_[i].rhs.empty()) os << " eps";
        for (int s : prods_[i].rhs) os << " " << names_[s];
        os << "\n";
    }
}

void LRGenerator::printStates(std::ostream& os) const {
    os << "\n" << methodName(method_) << " item sets (" << states_.size() << " states):\n";
    for (size_t i = 0; i < states_.size(); ++i) {
        os << "I" << i << ":\n";
        // group lookaheads of items that share (prod, dot)
        std::map<std::pair<int, int>, std::vector<int>> grouped;
        for (const auto& it : states_[i]) grouped[{it.prod, it.dot}].push_back(it.la);
        for (const auto& g : grouped) {
            os << "    " << itemToString({g.first.first, g.first.second, -1});
            if (g.second.front() >= 0) {
                os << " , ";
                for (size_t k = 0; k < g.second.size(); ++k) os << (k ? "/" : "") << names_[g.second[k]];
            }
            os << "\n";
        }
        for (const auto& kv : trans_[i]) os << "    on " << names_[kv.first] << " -> I" << kv.second << "\n";
    }
}

void LRGenerator::printTable(std::ostream& os) const {
    os << "\n" << methodName(method_) << " ACTION / GOTO table (s = shift, r = reduce by production #, acc = accept):\n";
    std::vector<int> cols = terminals_;
    for (int nt : nonterminals_) if (nt != prods_[0].lhs) cols.push_back(nt);
    std::vector<size_t> width;
    for (int c : cols) width.push_back(std::max<size_t>(names_[c].size(), 5) + 1);

    os << std::setw(6) << "state";
    for (size_t i = 0; i < cols.size(); ++i) os << std::setw(static_cast<int>(width[i])) << names_[cols[i]];
    os << "\n";
    for (size_t s = 0; s < states_.size(); ++s) {
        os << std::setw(6) << s;
        for (size_t i = 0; i < cols.size(); ++i) {
            std::string cell;
            if (is_term_[cols[i]]) {
                auto f = action_[s].find(cols[i]);
                if (f != action_[s].end()) cell = actionToString(f->second);
            } else {
                auto f = goto_[s].find(cols[i]);
                if (f != goto_[s].end()) cell = std::to_string(f->second);
            }
            os << std::setw(static_cast<int>(width[i])) << cell;
        }
        os << "\n";
    }
    os << "\n";
    if (conflicts_.empty()) {
        os << "RESULT: no conflicts -> the grammar is " << methodName(method_) << ".\n";
    } else {
        os << "RESULT: " << conflicts_.size() << " conflict(s) -> the grammar is NOT " << methodName(method_) << ":\n";
        for (const auto& c : conflicts_) os << "  " << c << "\n";
    }
}

void LRGenerator::printComparison(const std::string& text, std::ostream& os) {
    os << "\nComparison of the four LR constructions on this grammar:\n";
    os << std::left << std::setw(10) << "method" << std::setw(10) << "states" << std::setw(12) << "conflicts" << "verdict\n";
    os << "------------------------------------------------\n";
    for (Method m : {LR0, SLR1, LALR1, CLR1}) {
        LRGenerator g;
        g.load(text);
        g.build(m);
        os << std::setw(10) << methodName(m) << std::setw(10) << g.stateCount()
           << std::setw(12) << g.conflicts().size()
           << (g.conflicts().empty() ? "grammar is " + std::string(methodName(m)) : "not " + std::string(methodName(m)))
           << "\n";
    }
}

// ---------------------------------------------------------------------------
// Table-driven shift-reduce parser
// ---------------------------------------------------------------------------
std::string LRGenerator::productionString(int prod) const {
    const Prod& p = prods_[prod];
    std::string s = names_[p.lhs] + " ->";
    if (p.rhs.empty()) s += " eps";
    for (int x : p.rhs) s += " " + names_[x];
    return s;
}

bool LRGenerator::parse(const std::vector<std::string>& tokens, std::ostream& trace,
                        const std::vector<std::string>* lexemes, ReduceAction action) const {
    std::vector<int> input;
    for (const auto& t : tokens) {
        auto f = id_.find(t);
        if (f == id_.end() || !is_term_[f->second]) {
            trace << "Error: '" << t << "' is not a terminal of the grammar.\n";
            return false;
        }
        input.push_back(f->second);
    }
    input.push_back(end_);

    std::vector<int> states{0};
    std::vector<int> symbols;
    std::vector<std::string> values;   // semantic value (attribute) of every symbol on the stack
    size_t pos = 0;
    int step = 0;

    trace << "\nShift-reduce parse with the " << methodName(method_) << " table:\n";
    trace << std::left << std::setw(5) << "step" << std::setw(34) << "stack" << std::setw(30) << "input" << "action\n";
    trace << std::string(90, '-') << "\n";

    while (true) {
        std::string stack_s = "0";
        for (size_t i = 0; i < symbols.size(); ++i) stack_s += " " + names_[symbols[i]] + " " + std::to_string(states[i + 1]);
        std::string input_s;
        for (size_t i = pos; i < input.size(); ++i) input_s += (i > pos ? " " : "") + names_[input[i]];

        int s = states.back();
        auto f = action_[s].find(input[pos]);
        if (stack_s.size() > 33) stack_s = "..." + stack_s.substr(stack_s.size() - 30);   // keep the top of the stack visible
        trace << std::setw(5) << ++step << std::setw(34) << stack_s << std::setw(30) << input_s.substr(0, 29);
        if (f == action_[s].end() || f->second.empty()) {
            trace << "ERROR: unexpected '" << names_[input[pos]] << "' in state " << s << "\n";
            return false;
        }
        const Action& a = f->second.front();   // shift is preferred when a cell has a conflict
        std::string note = f->second.size() > 1 ? "  (conflict: " + actionToString(f->second) + ", took first)" : "";
        if (a.type == 'a') { trace << "accept\n"; return true; }
        if (a.type == 's') {
            trace << "shift " << a.target << note << "\n";
            values.push_back(lexemes && pos < lexemes->size() ? (*lexemes)[pos] : names_[input[pos]]);
            symbols.push_back(input[pos]);
            states.push_back(a.target);
            ++pos;
        } else {
            const Prod& p = prods_[a.target];
            trace << "reduce " << a.target << ": " << names_[p.lhs] << " ->";
            if (p.rhs.empty()) trace << " eps";
            for (int x : p.rhs) trace << " " << names_[x];
            std::vector<std::string> rhs_values(values.end() - static_cast<long>(p.rhs.size()), values.end());
            std::string result_value = action ? action(a.target, rhs_values) : names_[p.lhs];
            trace << note;
            if (action) trace << "    {" << names_[p.lhs] << ".val = " << result_value << "}";
            trace << "\n";
            for (size_t i = 0; i < p.rhs.size(); ++i) { states.pop_back(); symbols.pop_back(); values.pop_back(); }
            values.push_back(result_value);
            auto g = goto_[states.back()].find(p.lhs);
            if (g == goto_[states.back()].end()) { trace << "ERROR: missing GOTO entry\n"; return false; }
            symbols.push_back(p.lhs);
            states.push_back(g->second);
        }
    }
}
