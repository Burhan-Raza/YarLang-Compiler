#include "op_precedence.h"
#include <algorithm>
#include <functional>
#include <iomanip>
#include <iostream>
#include <sstream>

// ---------------------------------------------------------------------------
// Built-in grammars
// ---------------------------------------------------------------------------
const char* OperatorPrecedence::builtinGrammar(const std::string& name) {
    if (name == "expr")        // ambiguous grammar, resolved by precedence declarations
        return "%left +\n"
               "%left *\n"
               "E -> E + E | E * E | ( E ) | id\n";
    if (name == "ambiguous")   // same grammar WITHOUT declarations: shows the conflicts
        return "E -> E + E | E * E | ( E ) | id\n";
    if (name == "yaar-expr")   // YaarLang operators; unary minus is the separate terminal 'neg'
        return "%left ||\n"
               "%left &&\n"
               "%left == !=\n"
               "%left < > <= >=\n"
               "%left + -\n"
               "%left * / %\n"
               "%right ! neg\n"
               "E -> E || E | E && E | E == E | E != E\n"
               "E -> E < E | E > E | E <= E | E >= E\n"
               "E -> E + E | E - E | E * E | E / E | E % E\n"
               "E -> ! E | neg E | ( E )\n"
               "E -> ID | INTLIT | FLOATLIT | CHARLIT | STRLIT | pakka | topi\n"
               "E -> ID [ E ] | ID ( ) | ID ( A )\n"
               "A -> A , E | E\n";
    return nullptr;
}

std::vector<std::string> OperatorPrecedence::builtinNames() {
    return {"expr", "ambiguous", "yaar-expr"};
}

// ---------------------------------------------------------------------------
// Loading
// ---------------------------------------------------------------------------
bool OperatorPrecedence::load(const std::string& text, std::string* error) {
    names_.clear(); is_term_.clear(); id_.clear(); prods_.clear();
    terminals_.clear(); nonterminals_.clear(); decls_.clear();
    leading_.clear(); trailing_.clear(); rel_.clear(); conflicts_.clear();
    f_.clear(); g_.clear();
    have_functions_ = false; resolved_ = 0;

    std::vector<std::vector<std::string>> rules;
    std::vector<std::pair<Assoc, std::vector<std::string>>> directives;
    std::set<std::string> lhs_set;
    std::vector<std::string> lhs_order;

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
        if (toks[0] == "%left" || toks[0] == "%right" || toks[0] == "%nonassoc") {
            Assoc a = toks[0] == "%left" ? LEFT : toks[0] == "%right" ? RIGHT : NONASSOC;
            directives.push_back({a, std::vector<std::string>(toks.begin() + 1, toks.end())});
            continue;
        }
        if (toks.size() < 2 || toks[1] != "->") {
            if (error) *error = "line " + std::to_string(lineno) + ": expected 'A -> ...'";
            return false;
        }
        if (lhs_set.insert(toks[0]).second) lhs_order.push_back(toks[0]);
        rules.push_back(toks);
    }
    if (rules.empty()) { if (error) *error = "empty grammar"; return false; }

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
    for (const auto& n : lhs_order) intern(n, false);
    start_ = id_[rules.front()[0]];

    for (const auto& toks : rules) {
        int lhs = intern(toks[0], false);
        Prod p{lhs, {}};
        for (size_t i = 2; i <= toks.size(); ++i) {
            if (i == toks.size() || toks[i] == "|") {
                // operator grammar check
                if (p.rhs.empty()) {
                    if (error) *error = "not an operator grammar: epsilon production for " + toks[0];
                    return false;
                }
                for (size_t k = 0; k + 1 < p.rhs.size(); ++k)
                    if (!is_term_[p.rhs[k]] && !is_term_[p.rhs[k + 1]]) {
                        if (error) *error = "not an operator grammar: two adjacent non-terminals in a production of " + toks[0];
                        return false;
                    }
                prods_.push_back(p);
                p.rhs.clear();
            } else if (toks[i] != "eps") {
                p.rhs.push_back(intern(toks[i], lhs_set.count(toks[i]) == 0));
            }
        }
    }

    for (size_t i = 0; i < names_.size(); ++i) {
        if (static_cast<int>(i) == end_) continue;
        (is_term_[i] ? terminals_ : nonterminals_).push_back(static_cast<int>(i));
    }
    terminals_.push_back(end_);

    int level = 0;
    for (const auto& d : directives) {
        ++level;
        for (const auto& name : d.second) {
            auto f = id_.find(name);
            if (f != id_.end() && is_term_[f->second]) decls_[f->second] = {level, d.first};
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// LEADING / TRAILING
//   LEADING(A)  = { a | A =>+ a...  or  A =>+ B a... }
//   TRAILING(A) = { a | A =>+ ...a  or  A =>+ ...a B }
// ---------------------------------------------------------------------------
void OperatorPrecedence::computeLeadingTrailing() {
    for (int nt : nonterminals_) { leading_[nt]; trailing_[nt]; }
    bool changed = true;
    while (changed) {
        changed = false;
        for (const auto& p : prods_) {
            const auto& r = p.rhs;
            // leading
            if (is_term_[r[0]]) changed |= leading_[p.lhs].insert(r[0]).second;
            else {
                for (int a : std::set<int>(leading_[r[0]])) changed |= leading_[p.lhs].insert(a).second;
                if (r.size() > 1 && is_term_[r[1]]) changed |= leading_[p.lhs].insert(r[1]).second;
            }
            // trailing
            int last = r.back();
            if (is_term_[last]) changed |= trailing_[p.lhs].insert(last).second;
            else {
                for (int a : std::set<int>(trailing_[last])) changed |= trailing_[p.lhs].insert(a).second;
                if (r.size() > 1 && is_term_[r[r.size() - 2]]) changed |= trailing_[p.lhs].insert(r[r.size() - 2]).second;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Precedence relations
// ---------------------------------------------------------------------------
void OperatorPrecedence::computeRelations() {
    std::map<std::pair<int, int>, std::set<char>> raw;
    for (const auto& p : prods_) {
        const auto& r = p.rhs;
        for (size_t i = 0; i < r.size(); ++i) {
            if (i + 1 < r.size()) {
                if (is_term_[r[i]] && is_term_[r[i + 1]]) raw[{r[i], r[i + 1]}].insert('=');
                if (is_term_[r[i]] && !is_term_[r[i + 1]])
                    for (int b : leading_[r[i + 1]]) raw[{r[i], b}].insert('<');
                if (!is_term_[r[i]] && is_term_[r[i + 1]])
                    for (int a : trailing_[r[i]]) raw[{a, r[i + 1]}].insert('>');
            }
            if (i + 2 < r.size() && is_term_[r[i]] && !is_term_[r[i + 1]] && is_term_[r[i + 2]])
                raw[{r[i], r[i + 2]}].insert('=');
        }
    }
    for (int a : leading_[start_]) raw[{end_, a}].insert('<');
    for (int a : trailing_[start_]) raw[{a, end_}].insert('>');

    for (const auto& cell : raw) {
        int a = cell.first.first, b = cell.first.second;
        const std::set<char>& s = cell.second;
        if (s.size() == 1) { rel_[cell.first] = *s.begin(); continue; }

        // Ambiguity: resolve with declarations when it is a plain <. / .> clash
        auto da = decls_.find(a), db = decls_.find(b);
        if (s == std::set<char>{'<', '>'} && da != decls_.end() && db != decls_.end()) {
            char r = 0;
            if (da->second.level > db->second.level) r = '>';
            else if (da->second.level < db->second.level) r = '<';
            else if (da->second.assoc == LEFT) r = '>';
            else if (da->second.assoc == RIGHT) r = '<';
            if (r) { rel_[cell.first] = r; ++resolved_; continue; }
        }
        std::string kinds;
        for (char c : s) kinds += (kinds.empty() ? "" : " and ") + std::string(c == '<' ? "<." : c == '>' ? ".>" : "=.");
        conflicts_.push_back("'" + names_[a] + "' vs '" + names_[b] + "': " + kinds +
                             (da != decls_.end() && db != decls_.end() ? " (same level, %nonassoc)" : " (no precedence declaration)"));
    }
    rel_[{end_, end_}] = '=';   // accept
}

char OperatorPrecedence::relation(int a, int b) const {
    auto f = rel_.find({a, b});
    return f == rel_.end() ? 0 : f->second;
}

// ---------------------------------------------------------------------------
// Precedence functions f, g (Dragon Book 4.6): a <. b => f(a) < g(b),
// a =. b => f(a) = g(b), a .> b => f(a) > g(b).
// ---------------------------------------------------------------------------
void OperatorPrecedence::computeFunctions() {
    have_functions_ = false;
    f_.clear(); g_.clear();
    if (!conflicts_.empty()) return;

    // nodes: f_a = 2*idx, g_a = 2*idx+1 ; union those related by =.
    std::map<int, int> idx;
    for (size_t i = 0; i < terminals_.size(); ++i) idx[terminals_[i]] = static_cast<int>(i);
    int n = static_cast<int>(terminals_.size()) * 2;
    std::vector<int> parent(n);
    for (int i = 0; i < n; ++i) parent[i] = i;
    std::function<int(int)> find = [&](int x) { return parent[x] == x ? x : parent[x] = find(parent[x]); };
    auto fnode = [&](int t) { return 2 * idx[t]; };
    auto gnode = [&](int t) { return 2 * idx[t] + 1; };
    for (const auto& kv : rel_)
        if (kv.second == '=') parent[find(fnode(kv.first.first))] = find(gnode(kv.first.second));

    std::vector<std::set<int>> edges(n);
    for (const auto& kv : rel_) {
        int a = kv.first.first, b = kv.first.second;
        if (kv.second == '<') edges[find(gnode(b))].insert(find(fnode(a)));
        else if (kv.second == '>') edges[find(fnode(a))].insert(find(gnode(b)));
    }

    std::vector<int> memo(n, -1), state(n, 0);
    bool cyclic = false;
    std::function<int(int)> longest = [&](int u) -> int {
        if (memo[u] >= 0) return memo[u];
        if (state[u] == 1) { cyclic = true; return 0; }
        state[u] = 1;
        int best = 0;
        for (int v : edges[u]) best = std::max(best, 1 + longest(v));
        state[u] = 2;
        return memo[u] = best;
    };
    for (int t : terminals_) {
        f_[t] = longest(find(fnode(t)));
        g_[t] = longest(find(gnode(t)));
    }
    have_functions_ = !cyclic;
}

void OperatorPrecedence::build() {
    computeLeadingTrailing();
    computeRelations();
    computeFunctions();
}

std::string OperatorPrecedence::prodToString(const Prod& p) const {
    std::string s = names_[p.lhs] + " ->";
    for (int x : p.rhs) s += " " + names_[x];
    return s;
}

// ---------------------------------------------------------------------------
// Printing
// ---------------------------------------------------------------------------
void OperatorPrecedence::print(std::ostream& os) const {
    os << "Operator grammar (" << prods_.size() << " productions):\n";
    for (size_t i = 0; i < prods_.size(); ++i) os << "  (" << std::setw(2) << i + 1 << ") " << prodToString(prods_[i]) << "\n";

    if (!decls_.empty()) {
        os << "\nPrecedence declarations (lowest first):\n";
        std::map<int, std::vector<int>> by_level;
        for (const auto& d : decls_) by_level[d.second.level].push_back(d.first);
        for (const auto& lv : by_level) {
            Assoc a = decls_.at(lv.second.front()).assoc;
            os << "  " << (a == LEFT ? "%left     " : a == RIGHT ? "%right    " : "%nonassoc ");
            for (int t : lv.second) os << names_[t] << " ";
            os << "\n";
        }
    }

    os << "\nLEADING / TRAILING sets:\n";
    for (int nt : nonterminals_) {
        os << "  LEADING(" << names_[nt] << ") = { ";
        bool first = true;
        for (int a : leading_.at(nt)) { os << (first ? "" : ", ") << names_[a]; first = false; }
        os << " }\n  TRAILING(" << names_[nt] << ") = { ";
        first = true;
        for (int a : trailing_.at(nt)) { os << (first ? "" : ", ") << names_[a]; first = false; }
        os << " }\n";
    }

    os << "\nPrecedence relation table  (row a, column b:  < means a <. b,  = means a =. b,  > means a .> b,  ? = unresolved conflict):\n";
    std::vector<size_t> width;
    for (int t : terminals_) width.push_back(std::max<size_t>(names_[t].size(), 3) + 1);
    os << std::setw(10) << "";
    for (size_t i = 0; i < terminals_.size(); ++i) os << std::setw(static_cast<int>(width[i])) << names_[terminals_[i]];
    os << "\n";
    for (int a : terminals_) {
        os << std::setw(10) << names_[a];
        for (size_t i = 0; i < terminals_.size(); ++i) {
            int b = terminals_[i];
            char r = relation(a, b);
            std::string cell = r ? std::string(1, r) : "";
            os << std::setw(static_cast<int>(width[i])) << cell;
        }
        os << "\n";
    }

    if (have_functions_) {
        os << "\nPrecedence functions (a <. b  <=>  f(a) < g(b),  a =. b  <=>  f(a) = g(b),  a .> b  <=>  f(a) > g(b)):\n";
        os << std::setw(10) << "";
        for (int t : terminals_) os << std::setw(static_cast<int>(std::max<size_t>(names_[t].size(), 3) + 1)) << names_[t];
        os << "\n" << std::setw(10) << "f";
        for (int t : terminals_) os << std::setw(static_cast<int>(std::max<size_t>(names_[t].size(), 3) + 1)) << f_.at(t);
        os << "\n" << std::setw(10) << "g";
        for (int t : terminals_) os << std::setw(static_cast<int>(std::max<size_t>(names_[t].size(), 3) + 1)) << g_.at(t);
        os << "\n";
    } else if (conflicts_.empty()) {
        os << "\nNo precedence functions exist for this table (the constraint graph has a cycle).\n";
    }

    os << "\n";
    if (resolved_) os << resolved_ << " <. / .> clash(es) were resolved with the %left/%right declarations.\n";
    if (conflicts_.empty()) {
        os << "RESULT: every cell holds at most one relation -> operator-precedence grammar.\n";
    } else {
        os << "RESULT: NOT an operator-precedence grammar as written; " << conflicts_.size() << " conflicting cell(s):\n";
        for (const auto& c : conflicts_) os << "  " << c << "\n";
    }
}

// ---------------------------------------------------------------------------
// Parser driver
// ---------------------------------------------------------------------------
bool OperatorPrecedence::parse(const std::vector<std::string>& tokens, std::ostream& trace) const {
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

    std::vector<int> stack{end_};
    size_t pos = 0;
    int step = 0;
    trace << "\nOperator-precedence parse:\n";
    trace << std::left << std::setw(5) << "step" << std::setw(30) << "stack" << std::setw(8) << "rel"
          << std::setw(30) << "input" << "action\n";
    trace << std::string(90, '-') << "\n";

    auto topTerminal = [&]() {
        for (size_t i = stack.size(); i-- > 0;) if (is_term_[stack[i]]) return static_cast<int>(i);
        return 0;
    };

    while (true) {
        int ti = topTerminal();
        int a = stack[ti], b = input[pos];
        char r = relation(a, b);

        std::string stack_s, input_s;
        for (int s : stack) stack_s += (stack_s.empty() ? "" : " ") + names_[s];
        for (size_t i = pos; i < input.size(); ++i) input_s += (i > pos ? " " : "") + names_[input[i]];
        if (stack_s.size() > 28) stack_s = "..." + stack_s.substr(stack_s.size() - 25);
        std::string rel_s = r == '<' ? "<." : r == '>' ? ".>" : r == '=' ? "=." : "-";
        trace << std::setw(5) << ++step << std::setw(30) << stack_s << std::setw(8) << rel_s
              << std::setw(30) << input_s.substr(0, 29);

        if (a == end_ && b == end_) {
            if (stack.size() == 2 && !is_term_[stack[1]]) { trace << "accept\n"; return true; }
            trace << "ERROR: input ended but the stack does not hold a single " << names_[start_] << "\n";
            return false;
        }
        if (!r) {
            trace << "ERROR: no relation between '" << names_[a] << "' and '" << names_[b] << "'\n";
            return false;
        }
        if (r == '<' || r == '=') {
            trace << "shift " << names_[b] << "\n";
            stack.push_back(b);
            ++pos;
            continue;
        }

        // r == '>' : reduce. The handle starts just above the terminal that is <. its successor.
        int p = ti;
        int start = -1;
        while (true) {
            int q = p - 1;
            while (q >= 0 && !is_term_[stack[q]]) --q;
            if (q < 0) break;
            char rr = relation(stack[q], stack[p]);
            if (rr == '<') { start = q + 1; break; }
            if (rr != '=') break;
            p = q;
        }
        if (start < 0) { trace << "ERROR: cannot find the left end of a handle\n"; return false; }

        std::vector<int> handle(stack.begin() + start, stack.end());
        const Prod* chosen = nullptr;
        for (const auto& pr : prods_) {
            if (pr.rhs.size() != handle.size()) continue;
            bool ok = true, exact = true;
            for (size_t k = 0; k < handle.size(); ++k) {
                if (is_term_[handle[k]] != is_term_[pr.rhs[k]]) { ok = false; break; }
                if (is_term_[handle[k]] ? handle[k] != pr.rhs[k] : handle[k] != pr.rhs[k]) exact = false;
                if (is_term_[handle[k]] && handle[k] != pr.rhs[k]) { ok = false; break; }
            }
            if (!ok) continue;
            if (exact) { chosen = &pr; break; }
            if (!chosen) chosen = &pr;
        }
        if (!chosen) {
            trace << "ERROR: handle";
            for (int h : handle) trace << " " << names_[h];
            trace << " matches no production\n";
            return false;
        }
        trace << "reduce " << prodToString(*chosen) << "\n";
        stack.resize(start);
        stack.push_back(chosen->lhs);
    }
}
