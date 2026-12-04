#include "sdt_demo.h"
#include "../frontend/lr_generator.h"
#include <cctype>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace {

struct Value {
    bool is_float = false;
    long long i = 0;
    double d = 0.0;
    bool error = false;
    std::string text() const {
        std::ostringstream os;
        if (is_float) os << d << ":float"; else os << i << ":int";
        return os.str();
    }
    double asDouble() const { return is_float ? d : static_cast<double>(i); }
};

Value parseValue(const std::string& s) {
    Value v;
    size_t colon = s.rfind(':');
    std::string num = s.substr(0, colon);
    v.is_float = colon != std::string::npos && s.substr(colon + 1) == "float";
    if (v.is_float) v.d = std::stod(num); else v.i = std::stoll(num);
    return v;
}

Value lexemeValue(const std::string& lexeme) {
    Value v;
    if (lexeme.find('.') != std::string::npos) { v.is_float = true; v.d = std::stod(lexeme); }
    else v.i = std::stoll(lexeme);
    return v;
}

// result of  a op b  with int -> float conversion; sets `conv` when a conversion happened
Value apply(char op, const Value& a, const Value& b, bool* conv, std::string* err) {
    Value r;
    bool f = a.is_float || b.is_float;
    if (f && (a.is_float != b.is_float) && conv) *conv = true;
    if (f) {
        r.is_float = true;
        double x = a.asDouble(), y = b.asDouble();
        switch (op) {
            case '+': r.d = x + y; break;
            case '-': r.d = x - y; break;
            case '*': r.d = x * y; break;
            case '/': if (y == 0) { *err = "division by zero"; r.error = true; } else r.d = x / y; break;
            case '%': if (y == 0) { *err = "division by zero"; r.error = true; } else r.d = std::fmod(x, y); break;
        }
    } else {
        switch (op) {
            case '+': r.i = a.i + b.i; break;
            case '-': r.i = a.i - b.i; break;
            case '*': r.i = a.i * b.i; break;
            case '/': if (b.i == 0) { *err = "division by zero"; r.error = true; } else r.i = a.i / b.i; break;
            case '%': if (b.i == 0) { *err = "division by zero"; r.error = true; } else r.i = a.i % b.i; break;
        }
    }
    return r;
}

struct Tok { std::string kind, lexeme; };

bool tokenize(const std::string& s, std::vector<Tok>& out, std::string* err) {
    for (size_t i = 0; i < s.size();) {
        char c = s[i];
        if (std::isspace(static_cast<unsigned char>(c))) { ++i; continue; }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            size_t j = i;
            while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) ++j;
            if (j + 1 < s.size() && s[j] == '.' && std::isdigit(static_cast<unsigned char>(s[j + 1]))) {
                ++j;
                while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) ++j;
            }
            out.push_back({"num", s.substr(i, j - i)});
            i = j;
        } else if (std::string("+-*/%()").find(c) != std::string::npos) {
            out.push_back({std::string(1, c), std::string(1, c)});
            ++i;
        } else {
            *err = std::string("unexpected character '") + c + "'";
            return false;
        }
    }
    return true;
}

// ------------------------- L-attributed (top-down) evaluation --------------------
class TopDown {
public:
    TopDown(const std::vector<Tok>& t, std::ostream& o) : toks(t), os(o) {}
    bool run(Value* result, std::string* err) {
        Value v = E(0);
        if (failed) { *err = message; return false; }
        if (pos != toks.size()) { *err = "unexpected '" + toks[pos].lexeme + "' after the expression"; return false; }
        *result = v;
        return true;
    }

private:
    const std::vector<Tok>& toks;
    std::ostream& os;
    size_t pos = 0;
    bool failed = false;
    std::string message;

    bool at(const char* k) const { return pos < toks.size() && toks[pos].kind == k; }
    std::string pad(int d) const { return std::string(static_cast<size_t>(d) * 2, ' '); }
    void fail(const std::string& m) { if (!failed) { failed = true; message = m; } }

    // E -> T E'      { E'.inh = T.val ; E.val = E'.syn }
    Value E(int d) {
        os << pad(d) << "E -> T E'\n";
        Value t = T(d + 1);
        if (failed) return t;
        os << pad(d) << "E'.inh = T.val = " << t.text() << "\n";
        Value r = Eprime(t, d + 1);
        os << pad(d) << "E.val = E'.syn = " << r.text() << "\n";
        return r;
    }
    // E' -> + T E'1  { E'1.inh = E'.inh + T.val ; E'.syn = E'1.syn }
    //     | - T E'1  { ... }
    //     | eps      { E'.syn = E'.inh }
    Value Eprime(Value inh, int d) {
        if (at("+") || at("-")) {
            char op = toks[pos].kind[0];
            ++pos;
            os << pad(d) << "E' -> " << op << " T E'   (E'.inh = " << inh.text() << ")\n";
            Value t = T(d + 1);
            if (failed) return inh;
            bool conv = false; std::string err;
            Value n = apply(op, inh, t, &conv, &err);
            if (n.error) { fail(err); return inh; }
            os << pad(d) << "E'1.inh = E'.inh " << op << " T.val = " << n.text() << (conv ? "   (int converted to float)" : "") << "\n";
            Value r = Eprime(n, d + 1);
            os << pad(d) << "E'.syn = E'1.syn = " << r.text() << "\n";
            return r;
        }
        os << pad(d) << "E' -> eps   E'.syn = E'.inh = " << inh.text() << "\n";
        return inh;
    }
    // T -> F T'
    Value T(int d) {
        os << pad(d) << "T -> F T'\n";
        Value f = F(d + 1);
        if (failed) return f;
        os << pad(d) << "T'.inh = F.val = " << f.text() << "\n";
        Value r = Tprime(f, d + 1);
        os << pad(d) << "T.val = T'.syn = " << r.text() << "\n";
        return r;
    }
    Value Tprime(Value inh, int d) {
        if (at("*") || at("/") || at("%")) {
            char op = toks[pos].kind[0];
            ++pos;
            os << pad(d) << "T' -> " << op << " F T'   (T'.inh = " << inh.text() << ")\n";
            Value f = F(d + 1);
            if (failed) return inh;
            bool conv = false; std::string err;
            Value n = apply(op, inh, f, &conv, &err);
            if (n.error) { fail(err); return inh; }
            os << pad(d) << "T'1.inh = T'.inh " << op << " F.val = " << n.text() << (conv ? "   (int converted to float)" : "") << "\n";
            Value r = Tprime(n, d + 1);
            os << pad(d) << "T'.syn = T'1.syn = " << r.text() << "\n";
            return r;
        }
        os << pad(d) << "T' -> eps   T'.syn = T'.inh = " << inh.text() << "\n";
        return inh;
    }
    // F -> ( E ) | num
    Value F(int d) {
        if (at("(")) {
            ++pos;
            os << pad(d) << "F -> ( E )\n";
            Value v = E(d + 1);
            if (failed) return v;
            if (!at(")")) { fail("expected ')'"); return v; }
            ++pos;
            os << pad(d) << "F.val = E.val = " << v.text() << "\n";
            return v;
        }
        if (at("num")) {
            Value v = lexemeValue(toks[pos].lexeme);
            ++pos;
            os << pad(d) << "F -> num   F.val = " << v.text() << "   (num.lexval = " << toks[pos - 1].lexeme << ")\n";
            return v;
        }
        fail(pos < toks.size() ? "unexpected '" + toks[pos].lexeme + "'" : "unexpected end of expression");
        return Value();
    }
};

} // namespace

bool runSDTDemo(const std::string& expression, std::ostream& os) {
    os << "\n========================================================\n";
    os << "   SYNTAX-DIRECTED DEFINITION / TRANSLATION DEMO\n";
    os << "========================================================\n";
    os << "Expression: " << expression << "\n";

    std::vector<Tok> toks;
    std::string err;
    if (!tokenize(expression, toks, &err)) { os << "Error: " << err << "\n"; return false; }

    os << "\n--- SDD 1: S-attributed (bottom-up, every attribute is synthesized) ---\n";
    os << "  Production          Semantic rule\n";
    os << "  E -> E1 + T         E.val = E1.val + T.val ; E.type = widen(E1.type, T.type)\n";
    os << "  E -> E1 - T         E.val = E1.val - T.val ; E.type = widen(E1.type, T.type)\n";
    os << "  E -> T              E.val = T.val          ; E.type = T.type\n";
    os << "  T -> T1 * F         T.val = T1.val * F.val ; T.type = widen(T1.type, F.type)\n";
    os << "  T -> T1 / F         T.val = T1.val / F.val ; (integer division when both are int)\n";
    os << "  T -> T1 % F         T.val = T1.val % F.val\n";
    os << "  T -> F              T.val = F.val          ; T.type = F.type\n";
    os << "  F -> ( E )          F.val = E.val          ; F.type = E.type\n";
    os << "  F -> num            F.val = num.lexval     ; F.type = int or float from the lexeme\n";

    os << "\n--- SDD 2: L-attributed (top-down, after left-recursion elimination) ---\n";
    os << "  E  -> T E'          E'.inh = T.val ; E.val = E'.syn\n";
    os << "  E' -> + T E'1       E'1.inh = E'.inh + T.val ; E'.syn = E'1.syn\n";
    os << "  E' -> - T E'1       E'1.inh = E'.inh - T.val ; E'.syn = E'1.syn\n";
    os << "  E' -> eps           E'.syn = E'.inh\n";
    os << "  T  -> F T'          T'.inh = F.val ; T.val = T'.syn\n";
    os << "  T' -> * F T'1       T'1.inh = T'.inh * F.val ; T'.syn = T'1.syn   (same for / and %)\n";
    os << "  T' -> eps           T'.syn = T'.inh\n";
    os << "  F  -> ( E ) | num   F.val = E.val | num.lexval\n";
    os << "  Each inherited attribute depends only on the parent's inherited attribute or on\n";
    os << "  siblings to its LEFT, which is exactly the L-attributed condition.\n";

    // ---- S-attributed evaluation with the LALR(1) parser ---------------------------
    LRGenerator lr;
    lr.load("E -> E + T | E - T | T\n"
            "T -> T * F | T / F | T % F | F\n"
            "F -> ( E ) | num\n");
    lr.build(LRGenerator::LALR1);

    std::vector<std::string> kinds, lexemes;
    for (const auto& t : toks) { kinds.push_back(t.kind); lexemes.push_back(t.lexeme); }

    std::string eval_error;
    bool any_conv = false;
    auto action = [&](int prod, const std::vector<std::string>& rhs) -> std::string {
        std::string p = lr.productionString(prod);
        if (p == "E -> E + T" || p == "E -> E - T" || p == "T -> T * F" || p == "T -> T / F" || p == "T -> T % F") {
            Value a = parseValue(rhs[0]), b = parseValue(rhs[2]);
            Value r = apply(rhs[1][0], a, b, &any_conv, &eval_error);
            return r.error ? "error" : r.text();
        }
        if (p == "F -> ( E )") return rhs[1];
        if (p == "F -> num") return lexemeValue(rhs[0]).text();
        return rhs[0];   // unit productions E -> T, T -> F
    };

    os << "\n--- S-attributed evaluation (LALR(1) shift-reduce parse, {val} printed at each reduction) ---";
    std::ostringstream trace;
    bool ok = lr.parse(kinds, trace, &lexemes, action);
    os << trace.str();
    if (!ok || !eval_error.empty()) {
        os << "S-attributed evaluation failed" << (eval_error.empty() ? "" : ": " + eval_error) << "\n";
        return false;
    }
    // the value of E is on the stack when the parse accepts: recompute via top-down for comparison
    os << "\n--- L-attributed evaluation (recursive descent, inherited + synthesized attributes) ---\n";
    TopDown td(toks, os);
    Value top;
    if (!td.run(&top, &err)) { os << "L-attributed evaluation failed: " << err << "\n"; return false; }

    // final value of the bottom-up run = value attached to the last reduction of the start production
    std::string bottom_up = trace.str();
    size_t last = bottom_up.rfind(".val = ");
    std::string bu_val;
    if (last != std::string::npos) {
        size_t end = bottom_up.find('}', last);
        bu_val = bottom_up.substr(last + 7, end - last - 7);
    }
    os << "\nResult:  S-attributed (bottom-up) = " << bu_val << "    L-attributed (top-down) = " << top.text() << "\n";
    bool agree = bu_val == top.text();
    os << (agree ? "Both evaluation orders agree.\n" : "WARNING: the two evaluation orders disagree!\n");
    if (any_conv) os << "Type conversion: an int operand was widened to float during evaluation.\n";
    return agree;
}
