#include "rd_parser.h"
#include <cctype>
#include <iomanip>
#include <memory>
#include <set>
#include <sstream>
#include <unordered_set>

// ===========================================================================
// Scanner
// ===========================================================================
static const std::unordered_set<std::string>& keywords() {
    static const std::unordered_set<std::string> k = {
        "sun", "khatam", "yaar", "rakh", "number", "float", "char", "string", "bool",
        "pakka", "topi", "bol", "puch", "agar", "warna", "dekh", "sardi", "garmi",
        "ghoom", "jab", "tak", "chala", "bas", "kar", "agay", "chal", "jugaad", "de", "list"};
    return k;
}

std::vector<RDToken> rdScan(const std::string& src, std::vector<std::string>* errors) {
    std::vector<RDToken> out;
    size_t i = 0;
    int line = 1, col = 1;

    auto adv = [&](size_t n) {
        for (size_t k = 0; k < n && i < src.size(); ++k, ++i) {
            if (src[i] == '\n') { ++line; col = 1; } else ++col;
        }
    };
    auto err = [&](const std::string& m, int l, int c) {
        if (errors) errors->push_back("Lexical error at " + std::to_string(l) + ":" + std::to_string(c) + ": " + m);
    };

    while (i < src.size()) {
        char c = src[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { adv(1); continue; }

        // comments
        if (c == '/' && i + 1 < src.size() && src[i + 1] == '/') {
            while (i < src.size() && src[i] != '\n') adv(1);
            continue;
        }
        if (c == '/' && i + 1 < src.size() && src[i + 1] == '*') {
            int sl = line, sc = col;
            adv(2);
            bool closed = false;
            while (i < src.size()) {
                if (src[i] == '*' && i + 1 < src.size() && src[i + 1] == '/') { adv(2); closed = true; break; }
                adv(1);
            }
            if (!closed) err("unterminated comment", sl, sc);
            continue;
        }

        RDToken t;
        t.line = line; t.col = col;

        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            // identifier / keyword: [A-Za-z_][A-Za-z0-9_]*
            size_t j = i;
            while (j < src.size() && (std::isalnum(static_cast<unsigned char>(src[j])) || src[j] == '_')) ++j;
            t.text = src.substr(i, j - i);
            t.kind = keywords().count(t.text) ? t.text : "ID";
            adv(j - i);
        } else if (std::isdigit(static_cast<unsigned char>(c))) {
            // INTLIT: digit+   FLOATLIT: digit+ '.' digit+
            size_t j = i;
            while (j < src.size() && std::isdigit(static_cast<unsigned char>(src[j]))) ++j;
            t.kind = "INTLIT";
            if (j + 1 < src.size() && src[j] == '.' && std::isdigit(static_cast<unsigned char>(src[j + 1]))) {
                ++j;
                while (j < src.size() && std::isdigit(static_cast<unsigned char>(src[j]))) ++j;
                t.kind = "FLOATLIT";
            }
            t.text = src.substr(i, j - i);
            adv(j - i);
        } else if (c == '"') {
            size_t j = i + 1;
            bool closed = false;
            while (j < src.size() && src[j] != '\n') {
                if (src[j] == '\\' && j + 1 < src.size()) { j += 2; continue; }
                if (src[j] == '"') { closed = true; ++j; break; }
                ++j;
            }
            t.text = src.substr(i, j - i);
            t.kind = "STRLIT";
            if (!closed) err("unterminated string literal", line, col);
            adv(j - i);
        } else if (c == '\'') {
            size_t j = i + 1;
            if (j < src.size() && src[j] == '\\') j += 2; else if (j < src.size()) j += 1;
            if (j < src.size() && src[j] == '\'') {
                ++j;
                t.kind = "CHARLIT";
                t.text = src.substr(i, j - i);
                adv(j - i);
            } else {
                err("malformed character literal", line, col);
                adv(1);
                continue;
            }
        } else {
            // operators and delimiters: try the two-character forms first
            static const char* two[] = {"==", "!=", "<=", ">=", "&&", "||"};
            std::string op;
            for (const char* o : two)
                if (src.compare(i, 2, o) == 0) { op = o; break; }
            if (op.empty() && std::string("=<>!+-*/%(){}[];,:").find(c) != std::string::npos) op = std::string(1, c);
            if (op.empty()) {
                err(std::string("unrecognized character '") + c + "'", line, col);
                adv(1);
                continue;
            }
            t.kind = t.text = op;
            adv(op.size());
        }
        out.push_back(t);
    }
    RDToken e; e.kind = "EOF"; e.text = "<end of file>"; e.line = line; e.col = col;
    out.push_back(e);
    return out;
}

std::string rdDumpTokens(const std::string& source) {
    std::vector<std::string> errs;
    auto toks = rdScan(source, &errs);
    std::ostringstream os;
    os << std::left << std::setw(10) << "TOKEN" << std::setw(28) << "LEXEME" << "LINE:COL\n";
    os << "--------------------------------------------------\n";
    for (const auto& t : toks) {
        std::string kind;
        if (t.kind == "ID" || t.kind == "EOF" || t.kind.find("LIT") != std::string::npos) kind = t.kind;
        else if (std::isalpha(static_cast<unsigned char>(t.kind[0]))) kind = "KEYWORD";
        else kind = "OPERATOR";
        os << std::setw(10) << kind << std::setw(28) << t.text << t.line << ":" << t.col << "\n";
    }
    for (const auto& e : errs) os << e << "\n";
    return os.str();
}

// ===========================================================================
// Recursive-descent parser
// ===========================================================================
namespace {

struct ParseError {};

struct Node {
    std::string label;
    std::vector<std::unique_ptr<Node>> kids;
};

class Parser {
public:
    Parser(std::vector<RDToken> t, bool tree) : toks(std::move(t)), want_tree(tree) {
        root.label = "<root>";
        stack.push_back(&root);
    }

    RDResult run() {
        try { program(); } catch (ParseError&) { /* already recorded */ }
        RDResult r;
        r.syntax_errors = static_cast<int>(errors.size());
        r.messages = errors;
        r.ok = errors.empty();
        if (want_tree && !root.kids.empty()) {
            std::ostringstream os;
            print(*root.kids.front(), "", true, os);
            r.tree = os.str();
        }
        return r;
    }

private:
    std::vector<RDToken> toks;
    size_t pos = 0;
    bool want_tree;
    Node root;
    std::vector<Node*> stack;
    std::vector<std::string> errors;

    // ---- parse-tree support -------------------------------------------------
    struct Scope {
        Parser& p;
        bool active;
        Scope(Parser& parser, const char* name) : p(parser), active(parser.want_tree) {
            if (!active) return;
            auto n = std::make_unique<Node>();
            n->label = name;
            Node* raw = n.get();
            p.stack.back()->kids.push_back(std::move(n));
            p.stack.push_back(raw);
        }
        ~Scope() { if (active) p.stack.pop_back(); }
    };

    static void print(const Node& n, const std::string& prefix, bool last, std::ostringstream& os) {
        os << prefix << (prefix.empty() ? "" : (last ? "`-- " : "|-- ")) << n.label << "\n";
        std::string child_prefix = prefix.empty() ? " " : prefix + (last ? "    " : "|   ");
        for (size_t i = 0; i < n.kids.size(); ++i)
            print(*n.kids[i], child_prefix, i + 1 == n.kids.size(), os);
    }

    // ---- token helpers --------------------------------------------------------
    const RDToken& cur() const { return toks[pos]; }
    bool is(const char* k) const { return cur().kind == k; }
    bool isAny(std::initializer_list<const char*> ks) const {
        for (auto k : ks) if (cur().kind == k) return true;
        return false;
    }

    void error(const std::string& expected) {
        const RDToken& t = cur();
        errors.push_back("Syntax error at " + std::to_string(t.line) + ":" + std::to_string(t.col) +
                         ": expected " + expected + " but found '" + t.text + "'");
        throw ParseError();
    }

    void match(const char* kind) {
        if (!is(kind)) error(std::string("'") + kind + "'");
        if (want_tree) {
            auto n = std::make_unique<Node>();
            n->label = "'" + cur().text + "'";
            stack.back()->kids.push_back(std::move(n));
        }
        if (pos + 1 < toks.size()) ++pos;
    }

    // ---- grammar --------------------------------------------------------------
    // Program -> sun yaar { StmtList } khatam yaar
    void program() {
        Scope s(*this, "Program");
        match("sun"); match("yaar"); match("{");
        stmtList();
        match("}"); match("khatam"); match("yaar");
        if (!is("EOF")) error("end of file");
    }

    bool startsStmt() const {
        return isAny({"rakh", "list", "ID", "bol", "puch", "agar", "dekh", "jab", "ghoom",
                      "chala", "bas", "agay", "jugaad", "de", "{"});
    }

    // StmtList -> Stmt StmtList | eps        (right recursion written as a loop,
    // with panic-mode recovery: skip to the next ';' or statement start)
    void stmtList() {
        Scope s(*this, "StmtList");
        while (!isAny({"}", "sardi", "garmi", "EOF"})) {
            size_t start = pos;
            try {
                if (!startsStmt()) error("a statement");
                stmt();
            } catch (ParseError&) {
                synchronize(start);
            }
        }
    }

    void synchronize(size_t start) {
        while (!is("EOF")) {
            if (is(";")) { ++pos; return; }
            if (is("}")) return;
            if (pos > start && (startsStmt() || isAny({"sardi", "garmi"}))) return;
            ++pos;
        }
    }

    void stmt() {
        Scope s(*this, "Stmt");
        if (is("rakh")) varDecl();
        else if (is("list")) arrDecl();
        else if (is("ID")) idStmt();
        else if (is("bol") || is("puch")) ioStmt();
        else if (is("agar")) ifStmt();
        else if (is("dekh")) switchStmt();
        else if (is("jab")) whileStmt();
        else if (is("ghoom")) forStmt();
        else if (is("chala")) doStmt();
        else if (is("bas")) { Scope t(*this, "BreakStmt"); match("bas"); match("kar"); match("yaar"); match(";"); }
        else if (is("agay")) { Scope t(*this, "ContStmt"); match("agay"); match("chal"); match("yaar"); match(";"); }
        else if (is("jugaad")) funcDecl();
        else if (is("de")) { Scope t(*this, "ReturnStmt"); match("de"); match("yaar"); expr(); match(";"); }
        else block();
    }

    void block() {
        Scope s(*this, "Block");
        match("{"); stmtList(); match("}");
    }

    void type() {
        Scope s(*this, "Type");
        if (isAny({"number", "float", "char", "string", "bool"})) {
            match(cur().kind.c_str());
        } else error("a type (number, float, char, string, bool)");
    }

    void varDecl() {
        Scope s(*this, "VarDecl");
        match("rakh"); match("yaar"); type(); match("ID"); match("="); expr(); match(";");
    }

    void arrDecl() {
        Scope s(*this, "ArrDecl");
        match("list"); match("yaar"); type(); match("ID"); match("["); match("INTLIT"); match("]"); match(";");
    }

    // IdStmt -> ID IdTail ;  IdTail -> = Expr ; | [ Expr ] = Expr ;   (left-factored)
    void idStmt() {
        Scope s(*this, "IdStmt");
        match("ID");
        Scope t(*this, "IdTail");
        if (is("=")) { match("="); expr(); match(";"); }
        else if (is("[")) { match("["); expr(); match("]"); match("="); expr(); match(";"); }
        else error("'=' or '['");
    }

    void ioStmt() {
        Scope s(*this, "IoStmt");
        if (is("bol")) { match("bol"); match("yaar"); match("("); expr(); match(")"); match(";"); }
        else { match("puch"); match("yaar"); match("("); match("ID"); match(")"); match(";"); }
    }

    // IfStmt -> agar yaar ( Expr ) Block ElsePart
    void ifStmt() {
        Scope s(*this, "IfStmt");
        match("agar"); match("yaar"); match("("); expr(); match(")"); block();
        elsePart();
    }

    // ElsePart -> warna ElseTail | eps ;  ElseTail -> agar ( Expr ) Block ElsePart | Block
    // Dangling else: the else always attaches to the closest 'agar' because both
    // branches are mandatory blocks, so there is nothing ambiguous to resolve.
    void elsePart() {
        if (!is("warna")) return;
        Scope s(*this, "ElsePart");
        match("warna");
        Scope t(*this, "ElseTail");
        if (is("agar")) { match("agar"); match("("); expr(); match(")"); block(); elsePart(); }
        else block();
    }

    void switchStmt() {
        Scope s(*this, "SwitchStmt");
        match("dekh"); match("yaar"); match("("); expr(); match(")"); match("{");
        caseList();
        match("}");
    }

    // CaseList -> sardi Literal : StmtList CaseList | garmi : StmtList | eps
    void caseList() {
        if (is("sardi")) {
            Scope s(*this, "CaseList");
            match("sardi"); literal(); match(":"); stmtList();
            caseList();
        } else if (is("garmi")) {
            Scope s(*this, "CaseList");
            match("garmi"); match(":"); stmtList();
        }
    }

    void whileStmt() {
        Scope s(*this, "WhileStmt");
        match("jab"); match("tak"); match("yaar"); match("("); expr(); match(")"); block();
    }

    void forStmt() {
        Scope s(*this, "ForStmt");
        match("ghoom"); match("yaar"); match("(");
        {
            Scope t(*this, "ForInit");
            if (is("rakh")) { match("rakh"); match("yaar"); type(); match("ID"); match("="); expr(); }
            else if (is("ID")) { match("ID"); match("="); expr(); }
        }
        match(";"); expr(); match(";");
        {
            Scope t(*this, "ForStep");
            if (is("ID")) { match("ID"); match("="); expr(); }
        }
        match(")"); block();
    }

    void doStmt() {
        Scope s(*this, "DoStmt");
        match("chala"); match("yaar"); block();
        match("jab"); match("tak"); match("yaar"); match("("); expr(); match(")"); match(";");
    }

    void funcDecl() {
        Scope s(*this, "FuncDecl");
        match("jugaad"); type(); match("ID"); match("(");
        {
            Scope t(*this, "Params");
            if (isAny({"number", "float", "char", "string", "bool"})) {
                type(); match("ID");
                while (is(",")) { match(","); type(); match("ID"); }   // ParamsTail
            }
        }
        match(")"); block();
    }

    // ---- expressions: one function pair per precedence level --------------------
    //   Level -> Next LevelP ;  LevelP -> op Next LevelP | eps   (no left recursion)
    static constexpr int LEVELS = 6;
    const char* level_name(int l) const {
        static const char* n[LEVELS] = {"Expr", "AndE", "EqE", "RelE", "AddE", "MulE"};
        return n[l];
    }
    const char* prime_name(int l) const {
        static const char* n[LEVELS] = {"OrP", "AndP", "EqP", "RelP", "AddP", "MulP"};
        return n[l];
    }
    bool atOp(int l) const {
        switch (l) {
            case 0: return is("||");
            case 1: return is("&&");
            case 2: return isAny({"==", "!="});
            case 3: return isAny({"<", ">", "<=", ">="});
            case 4: return isAny({"+", "-"});
            default: return isAny({"*", "/", "%"});
        }
    }

    void expr() { level(0); }

    void level(int l) {
        if (l == LEVELS) { unary(); return; }
        Scope s(*this, level_name(l));
        level(l + 1);
        prime(l);
    }

    void prime(int l) {
        if (!atOp(l)) return;
        Scope s(*this, prime_name(l));
        match(cur().kind.c_str());
        level(l + 1);
        prime(l);
    }

    // Unary -> ! Unary | - Unary | Primary
    void unary() {
        Scope s(*this, "Unary");
        if (is("!")) { match("!"); unary(); }
        else if (is("-")) { match("-"); unary(); }
        else primary();
    }

    // Primary -> ID PrimTail | Literal | ( Expr )     PrimTail -> [ Expr ] | ( Args ) | eps
    void primary() {
        Scope s(*this, "Primary");
        if (is("ID")) {
            match("ID");
            if (is("[")) { Scope t(*this, "PrimTail"); match("["); expr(); match("]"); }
            else if (is("(")) {
                Scope t(*this, "PrimTail");
                match("(");
                if (!is(")")) {
                    Scope a(*this, "Args");
                    expr();
                    while (is(",")) { match(","); expr(); }              // ArgsTail
                }
                match(")");
            }
        } else if (is("(")) {
            match("("); expr(); match(")");
        } else if (isAny({"INTLIT", "FLOATLIT", "CHARLIT", "STRLIT", "pakka", "topi"})) {
            literal();
        } else {
            error("an expression");
        }
    }

    void literal() {
        Scope s(*this, "Literal");
        if (isAny({"INTLIT", "FLOATLIT", "CHARLIT", "STRLIT", "pakka", "topi"})) match(cur().kind.c_str());
        else error("a literal");
    }
};

} // namespace

RDResult rdParse(const std::string& source, bool build_tree) {
    std::vector<std::string> lex_errors;
    auto toks = rdScan(source, &lex_errors);
    Parser p(std::move(toks), build_tree);
    RDResult r = p.run();
    r.lexical_errors = static_cast<int>(lex_errors.size());
    r.messages.insert(r.messages.begin(), lex_errors.begin(), lex_errors.end());
    r.ok = r.ok && lex_errors.empty();
    return r;
}
