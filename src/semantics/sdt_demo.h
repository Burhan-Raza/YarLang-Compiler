#ifndef YAAR_SDT_DEMO_H
#define YAAR_SDT_DEMO_H

#include <iosfwd>
#include <string>

// Syntax-directed definition / translation demo on arithmetic expressions.
//
//   1. prints the SDD (grammar + semantic rules) of both versions,
//   2. S-attributed evaluation: bottom-up (LALR(1) shift-reduce) parse in which
//      every reduction computes the synthesized attributes  val  and  type,
//   3. L-attributed evaluation: top-down (LL(1)) parse of the left-factored
//      grammar in which E'.inh / T'.inh carry the left operand to the right
//      (inherited attribute) and E'.syn / T'.syn return the result,
//   4. checks that both evaluation orders agree.
//
// Type rule used by both: int op int -> int, otherwise the int operand is
// converted to float (implicit widening, the same rule the semantic analyzer
// applies to 'number' -> 'float').
bool runSDTDemo(const std::string& expression, std::ostream& os);

#endif // YAAR_SDT_DEMO_H
