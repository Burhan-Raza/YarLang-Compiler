#ifndef YAAR_RD_PARSER_H
#define YAAR_RD_PARSER_H

#include <string>
#include <vector>

// Hand-written scanner and recursive-descent (top-down, predictive, LL(1))
// parser for YaarLang. It is independent of the Flex/Bison front end and
// implements the LL(1) grammar analysed in ll1_analyzer.cpp: one function per
// non-terminal, one token of look-ahead, no backtracking.

struct RDToken {
    std::string kind;   // keyword/operator text, or ID, INTLIT, FLOATLIT, CHARLIT, STRLIT, EOF
    std::string text;   // the lexeme
    int line = 1;
    int col = 1;
};

struct RDResult {
    bool ok = true;
    int lexical_errors = 0;
    int syntax_errors = 0;
    std::vector<std::string> messages;
    std::string tree;   // indented parse tree (only when requested)
};

// Scanner: the whole source is read into one buffer and scanned with
// maximal munch (longest match, keywords before identifiers).
std::vector<RDToken> rdScan(const std::string& source, std::vector<std::string>* errors);

// Prints "token / lexeme / line:col" for every token.
std::string rdDumpTokens(const std::string& source);

RDResult rdParse(const std::string& source, bool build_tree);

#endif // YAAR_RD_PARSER_H
