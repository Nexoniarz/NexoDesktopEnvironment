// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

#include "bits.hpp"
#include "expression.hpp"
#include "units.hpp"

using namespace nexo;

namespace {

int failures = 0;

void check(bool ok, const std::string &what, int line) {
  if (ok) return;
  std::printf("line %d: %s\n", line, what.c_str());
  ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

std::string result(const std::string &text, Angle angle = Angle::Radians, const Variables &variables = {}, bool comma = false) {
  try {
    return Expression(text, comma).value(variables, angle).text(comma ? ',' : '.');
  } catch (const CalcError &error) {
    return "error " + std::to_string(static_cast<int>(error.problem)) + (error.name.empty() ? "" : " " + error.name);
  }
}
std::string error(Problem problem, const std::string &name = {}) {
  return "error " + std::to_string(static_cast<int>(problem)) + (name.empty() ? "" : " " + name);
}

struct Case {
  const char *text;
  std::string expected;
};
template <std::size_t N>
void check_all(const Case (&cases)[N], int line, Angle angle = Angle::Radians, bool comma = false) {
  for (const Case &c : cases) {
    const std::string got = result(c.text, angle, {}, comma);
    check(got == c.expected, std::string(c.text) + " is " + got + ", not " + c.expected, line);
  }
}

void test_arithmetic() {
  const Case cases[] = {{"0.1+0.2", "0.3"}, {"1/3", "0.33333333333333333333333333333333"}, {"2/3", "0.66666666666666666666666666666667"},
                        {"1/3*3", "1"}, {"-2^2", "-4"}, {"2^3^2", "512"}, {"2^-1", "0.5"}, {"2-3-4", "-5"}, {"2+3*4", "14"},
                        {"(2+3)*4", "20"}, {"(2+3", "5"}, {"2(3+4)", "14"}, {"(1+1)(2+2)", "8"}, {"6/2(1+2)", "9"}, {"3!", "6"},
                        {"3!^2", "36"}, {"2³", "8"}, {"√16", "4"}, {"2√9", "6"}, {"∛27", "3"}, {"7 mod 3", "1"}, {"-7 mod 3", "2"},
                        {"mod(-7;3)", "2"}, {"200+10%", "220"}, {"200-10%", "180"}, {"200*10%", "20"}, {"50%", "0.5"},
                        {"1 000 000 + 1", "1000001"}, {"1e3", "1000"}, {"2e-3", "0.002"}, {"6×7÷2−1", "20"}, {"--5", "5"},
                        {"30!", "2.6525285981219105863630848e32"}, {"0^0", "1"}, {"1e40", "1e40"}, {"-1.5e-20", "-1.5e-20"},
                        {"123456789012345678901234567890+1", "123456789012345678901234567891"}, {"0.000000001", "0.000000001"},
                        {"1e31", "10000000000000000000000000000000"}, {"1e32", "1e32"}, {"100!/98!", "9900"}, {"10**2", "100"}};
  check_all(cases, __LINE__);
}

// From mpmath, which has nothing in common with this.
void test_functions() {
  const Case cases[] = {{"sin(1)", "0.8414709848078965066525023216303"},
                        {"cos(1e20)", "0.76397040444172830040014680273788"},
                        {"tan(1.5)", "14.101419947171719387646083651988"},
                        {"asin(0.999999)", "1.5693821131146723674682498958671"},
                        {"acos(0.3)", "1.2661036727794991112593187304122"},
                        {"atan(5)", "1.373400766945015860861271926445"},
                        {"sinh(0.001)", "0.0010000001666666750000001984127012"},
                        {"cosh(3)", "10.067661995777765841953936035116"},
                        {"tanh(0.5)", "0.46211715726000975850231848364367"},
                        {"asinh(0.00001)", "0.0000099999999998333333333408333333329"},
                        {"asinh(-4)", "-2.0947125472611012942448228460655"},
                        {"acosh(1.0001)", "0.014142017775252324244063474842788"},
                        {"atanh(0.09)", "0.090244187856146829609238133600352"},
                        {"atanh(-0.9)", "-1.4722194895832202300045137159439"},
                        {"log(2;3)", "0.63092975357145743709952711434276"},
                        {"log2(10)", "3.3219280948873623478703194294894"},
                        {"root(10;7)", "1.389495494373137637129985217353"},
                        {"2^0.5", "1.4142135623730950488016887242097"},
                        {"exp(-3.3)", "0.036883167401240005445603704741515"},
                        {"(-2)^-3", "-0.125"},
                        {"phi", "1.6180339887498948482045868343656"},
                        {"sin(1e-30)", "1e-30"},
                        {"sin(3.14159265358979)", "3.2384626433832795028841971693937e-15"},
                        // what has to come out even
                        {"sin(pi)", "0"}, {"cos(pi/2)", "0"}, {"√2^2-2", "0"}, {"√2√2", "2"}, {"ln(e)", "1"}, {"ln(e^5)", "5"},
                        {"log(1000)", "3"}, {"log(8;2)", "3"}, {"log2(1024)", "10"}, {"cbrt(-27)", "-3"}, {"root(-32;5)", "-2"},
                        {"sin(1)^2+cos(1)^2", "1"}, {"asin(1)*2-pi", "0"}, {"tanh(1000)", "1"}, {"exp(0)", "1"}, {"sin 0", "0"},
                        {"round(2.5)", "3"}, {"round(-2.5)", "-3"}, {"round(3.14159;2)", "3.14"}, {"round(1250;-2)", "1300"},
                        {"floor(-1.5)", "-2"}, {"ceil(-1.5)", "-1"}, {"trunc(-1.5)", "-1"}, {"frac(-1.25)", "-0.25"},
                        {"ncr(49;6)", "13983816"}, {"npr(5;2)", "20"}, {"ncr(3;5)", "0"}, {"gcd(12;18)", "6"}, {"lcm(4;6)", "12"},
                        {"min(3;1;2)", "1"}, {"max(3;1;2)", "3"}, {"avg(1;2;6)", "3"}, {"sum(1,2,3)", "6"}, {"ABS(-3)", "3"}};
  check_all(cases, __LINE__);
  const Case degrees[] = {{"sin(30)", "0.5"}, {"sin 30°", "0.5"}, {"cos(60)", "0.5"}, {"sin(180)", "0"}, {"tan(45)", "1"},
                          {"tg(45)", "1"}, {"asin(0.5)", "30"}, {"atan(1)", "45"}, {"acos(-1)", "180"}, {"sin(-750)", "-0.5"},
                          {"floor(2sin(30))", "1"}, {"tan(90)", error(Problem::OutOfDomain, "tan")}};
  check_all(degrees, __LINE__, Angle::Degrees);
  CHECK(result("sin(30°)", Angle::Radians) == "0.5" && result("sin(100)", Angle::Gradians) == "1" && result("90°", Angle::Gradians) == "100");
  for (const Function &f : all_functions()) CHECK(find_function(f.name) == &f);
}

void test_locale_and_names() {
  const Case comma[] = {{"1,5+1.5", "3"}, {"1/4", "0,25"}, {"max(1,5;2)", "2"}, {"1 234,5", "1234,5"}};
  check_all(comma, __LINE__, Angle::Radians, true);
  Variables v{{"a", 5}, {"ans", 7}, {"rate", Real("0.23")}};
  CHECK(result("2a+ans", Angle::Radians, v) == "17" && result("100rate", Angle::Radians, v) == "23");
  CHECK(result("b", Angle::Radians, v) == error(Problem::UnknownName, "b"));
  const Expression e("b2 = a*2", false);
  CHECK(e.assigns() == "b2" && e.value(v, Angle::Radians).text() == "10");
  CHECK(result("pi = 3") == error(Problem::UnknownName, "pi") && result("sin = 3") == error(Problem::UnknownName, "sin"));
  CHECK(may_be_assigned("x") && !may_be_assigned("") && !may_be_assigned("1a") && !may_be_assigned("ans") && !may_be_assigned("Mod"));
}

void test_errors() {
  const Case cases[] = {{"", error(Problem::Syntax)}, {"1+", error(Problem::Syntax)}, {"1 2", error(Problem::Syntax)}, {")", error(Problem::Syntax)},
                        {"1..2", error(Problem::Syntax)}, {"\xff", error(Problem::Syntax)}, {"2+*3", error(Problem::Syntax)}, {"a=", error(Problem::Syntax)},
                        {"1/0", error(Problem::DivisionByZero)}, {"0/0", error(Problem::DivisionByZero)}, {"5 mod 0", error(Problem::DivisionByZero)},
                        {"0^-1", error(Problem::DivisionByZero)}, {"√(-1)", error(Problem::OutOfDomain, "sqrt")}, {"ln(0)", error(Problem::OutOfDomain, "ln")},
                        {"ln(-1)", error(Problem::OutOfDomain, "ln")}, {"asin(2)", error(Problem::OutOfDomain, "asin")},
                        {"(-8)^0.5", error(Problem::OutOfDomain)}, {"atanh(1)", error(Problem::OutOfDomain, "atanh")},
                        {"10^10^10", error(Problem::TooLarge)}, {"exp(1e9)", error(Problem::TooLarge, "exp")}, {"1e999999", error(Problem::TooLarge)},
                        {"1e99999999999999999999999", error(Problem::TooLarge)}, {"100000!", error(Problem::TooLarge)}, {"1.5!", error(Problem::WholeNumbersOnly)},
                        {"(-1)!", error(Problem::OutOfDomain)}, {"sin(1e40)", error(Problem::TooLarge, "sin")}, {"sin()", error(Problem::Arguments, "sin")},
                        {"max()", error(Problem::Arguments, "max")}, {"log(1;2;3)", error(Problem::Arguments, "log")}, {"ncr(1e12;5e11)", error(Problem::TooLarge, "ncr")}};
  check_all(cases, __LINE__);
  CHECK(result(std::string(1500, '(')) == error(Problem::TooDeep));
  CHECK(result(std::string(1500, '-') + "1") == error(Problem::TooDeep));
  CHECK(result(std::string(5000, '1')) == error(Problem::TooDeep));
  std::string sum = "1";
  for (int i = 1; i < 900; ++i) sum += "+1";
  CHECK(result(sum) == "900");
  try {
    (void)Expression("12+)", false);
    CHECK(false);
  } catch (const CalcError &e) {
    CHECK(e.at == 3);
  }
}

void test_numbers() {
  const auto fraction = [](const char *text) {
    const std::optional<Fraction> f = as_fraction(Expression(text, false).value({}, Angle::Radians));
    return f ? std::to_string(f->above) + "/" + std::to_string(f->below) : "";
  };
  CHECK(fraction("0.375") == "3/8" && fraction("1/3+1/7") == "10/21" && fraction("-2.5") == "-5/2" && fraction("355/113") == "355/113");
  CHECK(fraction("pi").empty() && fraction("5").empty() && fraction("√2").empty() && fraction("1e-9").empty());
  const auto same = [](const char *text, double value) {
    const double got = Real(std::string_view(text)).plain();
    return std::abs(got - value) <= std::abs(value) * 1e-15;
  };
  CHECK(same("0.1", 0.1) && same("-12345.678", -12345.678) && same("1e300", 1e300) && same("1.5e-300", 1.5e-300) && same("0", 0));
  CHECK(std::isinf(Real("1e5000").plain()) && Real("1e-5000").plain() == 0);
  CHECK(Real(7).exact() && !(Real(1) / Real(3)).exact() && (Real(1) / Real(4)).exact());
}

void test_graph() {
  const Expression f("x^2/2 + sin(x) - 10%", false);
  f.check_for_graph();
  constexpr double kX = 1.7;
  const double left = kX * kX / 2 + std::sin(kX);
  CHECK(std::abs(f.at(kX, Angle::Radians) - left * 0.9) < 1e-12);
  CHECK(std::isnan(Expression("√x", false).at(-1, Angle::Radians)) && std::isinf(Expression("1/x", false).at(0, Angle::Radians)));
  // Both ways of calculating say the same.
  for (const char *text : {"cot(x)", "acot(x)", "sinh(x)", "tanh x", "asinh(x)", "acosh(x)", "atanh(x/2)", "cbrt(-x)", "root(-x;3)", "log(x;3)", "log2(x)",
                           "frac(-x)", "round(x;1)", "x mod 0.4", "-x mod 0.4", "sec x + csc x", "sign(-x)", "avg(x;1;2)", "x² + 30°", "3! x", "2^x^2"}) {
    const Expression e(text, false);
    const double exact = e.value({{"x", Real("1.7")}}, Angle::Radians).plain(), quick = e.at(kX, Angle::Radians);
    check(std::abs(exact - quick) < 1e-12, std::string(text) + ": " + std::to_string(exact) + " and " + std::to_string(quick), __LINE__);
  }
  try {
    Expression("a x", false).check_for_graph();
    CHECK(false);
  } catch (const CalcError &e) {
    CHECK(e.problem == Problem::UnknownName && e.name == "a");
  }
}

std::string bits(const char *text, int base = 10, int width = 64, int out = 10, std::uint64_t ans = 0) {
  try {
    return bits_text(calculate_bits(text, base, {width}, ans), out, {width});
  } catch (const CalcError &e) {
    return error(e.problem);
  }
}

void test_bits() {
  CHECK(bits("0xFF & ~3 << 2") == "240" && bits("1 | 2 ^ 3 & 1") == "3" && bits("2+3*4") == "14" && bits("(2+3)*4") == "20");
  CHECK(bits("FF and 0F", 16, 64, 16) == "F" && bits("dead beef", 16, 64, 16) == "DEADBEEF" && bits("add", 16) == "2781" && bits("0b", 16) == "11");
  CHECK(bits("1010 xor 0110", 2, 64, 2) == "1100" && bits("0b101 + 0o17 + 0x10") == "36" && bits("17", 8) == "15");
  CHECK(bits("-1", 10, 8, 16) == "FF" && bits("127+1", 10, 8) == "-128" && bits("255", 10, 8) == "-1" && bits("256", 10, 8) == error(Problem::TooLarge));
  CHECK(bits("-128/-1", 10, 8) == "-128" && bits("-7/2") == "-3" && bits("-7%2") == "-1" && bits("7 mod -2") == "1");
  CHECK(bits("-9223372036854775808/-1") == "-9223372036854775808" && bits("18446744073709551615") == "-1");
  CHECK(bits("18446744073709551616") == error(Problem::TooLarge) && bits("1/0") == error(Problem::DivisionByZero));
  CHECK(bits("-16>>2") == "-4" && bits("1<<64") == "0" && bits("-1>>99") == "-1" && bits("1<<7", 10, 8) == "-128" && bits("5>>99") == "0");
  CHECK(bits("not 0", 10, 16, 16) == "FFFF" && bits("ans+1", 16, 64, 10, 41) == "42" && bits("1 ans", 16) == error(Problem::Syntax));
  for (const char *wrong : {"", "1+", "12 z", "9 9)", "&", "0x", "1.5"}) check(bits(wrong) == error(Problem::Syntax), wrong, __LINE__);
  CHECK(bits("8", 8) == error(Problem::Syntax) && bits(std::string(1500, '(').c_str()) == error(Problem::TooDeep));
  CHECK(bits_text(0xDEADBEEF, 16, {}, " ") == "DEAD BEEF" && bits_text(~std::uint64_t{0} - 1233, 10, {}, " ") == "-1 234" && bits_text(10, 2, {}, " ") == "1010");
  CHECK(bits_text(~std::uint64_t{0}, 2, {}).size() == 64 && bits_text(0, 16, {}) == "0");
}

std::string converted(const char *amount, const std::string &from, const std::string &to) {
  for (const UnitKind &kind : unit_kinds())
    for (const Unit &a : kind.units)
      for (const Unit &b : kind.units)
        if (from == a.symbol && to == b.symbol) return convert(Real(std::string_view(amount)), a, b).text();
  return "?";
}

void test_units() {
  CHECK(converted("1", "in", "cm") == "2.54" && converted("26.2", "mi", "km") == "42.1648128" && converted("100", "km/h", "m/s").starts_with("27.7777"));
  CHECK(converted("100", "°C", "°F") == "212" && converted("32", "°F", "°C") == "0" && converted("-40", "°F", "°C") == "-40" && converted("0", "K", "°C") == "-273.15");
  CHECK(converted("1", "GiB", "MiB") == "1024" && converted("8", "bit", "B") == "1" && converted("180", "°", "rad") == "3.1415926535897932384626433832795");
  CHECK(converted("36", "km/h", "m/s") == "10" && converted("1", "kWh", "kJ") == "3600" && converted("3", "ha", "m²") == "30000");
  for (const UnitKind &kind : unit_kinds()) {
    CHECK(!kind.units.empty() && std::string(kind.units[0].factor).starts_with("1"));
    for (const Unit &unit : kind.units) {  // there and back
      const Real back = convert(convert(Real("12.5"), unit, kind.units[0]), kind.units[0], unit);
      check(back.text() == "12.5", std::string(unit.name) + " " + back.text(), __LINE__);
    }
  }
}

}  // namespace

int main() {
  test_arithmetic();
  test_functions();
  test_locale_and_names();
  test_errors();
  test_numbers();
  test_graph();
  test_bits();
  test_units();
  return failures == 0 ? 0 : 1;
}
