// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "expression.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace nexo {

namespace {

// Bytes of text. 1+1+1+… is as deep a tree as it is long, and the stack has an end.
constexpr std::size_t kLongest = 2000;
constexpr int kDeepest = 200;

struct Token {
  enum Kind { End, Number, Word, Sign };
  Kind kind = End;
  std::string text;  // signs are one character: ×, · and the like are already * here
  std::size_t at = 0;
};

[[noreturn]] void syntax(std::size_t at) { throw CalcError{Problem::Syntax, {}, at}; }

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }

struct Written {
  std::string_view text, means;
};
// What keyboards, other programs and our keys write.
constexpr Written kSigns[] = {{"×", "*"}, {"·", "*"}, {"⋅", "*"}, {"∙", "*"}, {"÷", "/"}, {"∕", "/"}, {":", "/"},  {"−", "-"}, {"–", "-"},
                              {"**", "^"}, {"²", "²"}, {"³", "³"}, {"√", "√"}, {"∛", "∛"}, {"°", "°"}};
constexpr Written kWords[] = {{"π", "pi"}, {"τ", "tau"}, {"φ", "phi"}, {"ϕ", "phi"}, {"∞", "?"}};
constexpr std::string_view kSpaces[] = {" ", "\t", "\u00A0", "\u202F", "\u2009"};

class Reader {
 public:
  Reader(std::string_view text, bool comma) : text_(text), comma_(comma) {}

  std::vector<Token> all() {
    if (text_.size() > kLongest) throw CalcError{Problem::TooDeep, {}};
    std::vector<Token> out;
    do out.push_back(next());
    while (out.back().kind != Token::End);
    return out;
  }

 private:
  bool starts(std::string_view with) const { return text_.substr(at_).starts_with(with); }
  char here(std::size_t ahead = 0) const { return at_ + ahead < text_.size() ? text_[at_ + ahead] : '\0'; }
  std::size_t space() const {
    for (const std::string_view s : kSpaces)
      if (starts(s)) return s.size();
    return 0;
  }
  bool is_point(char c) const { return c == '.' || (comma_ && c == ','); }

  Token next() {
    while (const std::size_t length = space()) at_ += length;
    Token out;
    out.at = at_;
    if (at_ >= text_.size()) return out;
    if (is_digit(here()) || (is_point(here()) && is_digit(here(1)))) {
      out.kind = Token::Number;
      out.text = number();
      return out;
    }
    if (is_letter(here())) {
      out.kind = Token::Word;
      while (is_letter(here()) || is_digit(here())) out.text += text_[at_++];
      return out;
    }
    for (const Written &w : kWords)
      if (starts(w.text)) {
        at_ += w.text.size();
        out.kind = Token::Word;
        out.text = w.means;
        return out;
      }
    out.kind = Token::Sign;
    for (const Written &s : kSigns)
      if (starts(s.text)) {
        at_ += s.text.size();
        out.text = s.means;
        return out;
      }
    constexpr std::string_view kPlain = "+-*/^()!%=;";
    const char c = here();
    if (kPlain.find(c) == std::string_view::npos && !(c == ',' && !comma_)) syntax(at_);
    ++at_;
    out.text = c == ',' ? ';' : c;
    return out;
  }

  std::string number() {
    std::string out;
    bool point = false;
    for (;;) {
      if (is_digit(here())) {
        out += text_[at_++];
      } else if (!point && is_point(here())) {
        point = true;
        out += '.';
        ++at_;
      } else if (const std::size_t gap = space(); gap > 0 && !point && group_after(gap)) {
        at_ += gap;  // "1 000 000"
      } else {
        break;
      }
    }
    const bool sign = here(1) == '-' || here(1) == '+';
    if ((here() == 'e' || here() == 'E') && is_digit(here(sign ? 2 : 1))) {
      out += 'e';
      ++at_;
      if (sign) out += text_[at_++];
      while (is_digit(here())) out += text_[at_++];
    }
    return out;
  }

  bool group_after(std::size_t gap) const {
    constexpr std::size_t kGroup = 3;
    for (std::size_t i = 0; i < kGroup; ++i)
      if (!is_digit(here(gap + i))) return false;
    return !is_digit(here(gap + kGroup));
  }

  std::string_view text_;
  bool comma_;
  std::size_t at_ = 0;
};

const Real *constant(std::string_view name) {
  static const Real tau = Real::pi() * 2, phi = (square_root(5) + 1) / 2;
  if (name == "pi") return &Real::pi();
  if (name == "e") return &Real::e();
  if (name == "tau") return &tau;
  if (name == "phi") return &phi;
  return nullptr;
}

std::string lower(std::string text) {
  for (char &c : text)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return text;
}

using NodePointer = std::unique_ptr<Node>;

NodePointer node(Node::Kind kind, NodePointer a = nullptr, NodePointer b = nullptr) {
  auto out = std::make_unique<Node>();
  out->kind = kind;
  if (a) out->parts.push_back(std::move(a));
  if (b) out->parts.push_back(std::move(b));
  return out;
}

class Parser {
 public:
  explicit Parser(std::vector<Token> tokens) : tokens_(std::move(tokens)) {}

  NodePointer all(std::string &assigns) {
    if (tokens_.size() > 2 && tokens_[0].kind == Token::Word && tokens_[1].text == "=") {
      assigns = tokens_[0].text;
      if (!may_be_assigned(assigns)) throw CalcError{Problem::UnknownName, assigns, tokens_[0].at};
      at_ = 2;
    }
    NodePointer out = sum();
    if (now().kind != Token::End) syntax(now().at);
    return out;
  }

 private:
  // Each level of brackets, signs and powers is a few calls in here.
  class Deeper {
   public:
    explicit Deeper(int &depth) : depth_(depth) {
      if (++depth_ > kDeepest) {
        --depth_;
        throw CalcError{Problem::TooDeep, {}};
      }
    }
    ~Deeper() { --depth_; }
    Deeper(const Deeper &) = delete;
    Deeper &operator=(const Deeper &) = delete;

   private:
    int &depth_;
  };

  const Token &now() const { return tokens_[at_]; }
  bool take(std::string_view sign) {
    if (now().kind != Token::Sign || now().text != sign) return false;
    ++at_;
    return true;
  }

  NodePointer sum() {
    const Deeper deeper(depth_);
    NodePointer left = product();
    for (;;) {
      if (take("+")) left = node(Node::Add, std::move(left), product());
      else if (take("-")) left = node(Node::Subtract, std::move(left), product());
      else return left;
    }
  }

  // Also "2pi" and "2(3+4)"; as strong as a written ×, so 1/2pi is π/2.
  NodePointer product() {
    NodePointer left = signed_one();
    for (;;) {
      if (take("*")) left = node(Node::Multiply, std::move(left), signed_one());
      else if (take("/")) left = node(Node::Divide, std::move(left), signed_one());
      else if (now().kind == Token::Word && lower(now().text) == "mod" && tokens_[at_ + 1].text != "(") {
        ++at_;
        left = node(Node::Modulo, std::move(left), signed_one());
      } else if (now().kind == Token::Word || now().text == "(" || now().text == "√" || now().text == "∛") {
        left = node(Node::Multiply, std::move(left), powered());
      } else {
        return left;
      }
    }
  }

  NodePointer signed_one() {
    const Deeper deeper(depth_);
    if (take("-")) return node(Node::Negate, signed_one());
    if (take("+")) return signed_one();
    return powered();
  }

  NodePointer powered() {
    const Deeper deeper(depth_);
    NodePointer base = with_marks();
    return take("^") ? node(Node::Power, std::move(base), signed_one()) : std::move(base);  // 2^3^2 is 2^9
  }

  NodePointer with_marks() {
    NodePointer out = single();
    for (;;) {
      if (take("!")) out = node(Node::Factorial, std::move(out));
      else if (take("%")) out = node(Node::Percent, std::move(out));
      else if (take("°")) out = node(Node::Degrees, std::move(out));
      else if (take("²")) out = node(Node::Power, std::move(out), whole(2));
      else if (take("³")) out = node(Node::Power, std::move(out), whole(3));
      else return out;
    }
  }

  static NodePointer whole(int value) {
    NodePointer out = node(Node::Number);
    out->number = value;
    out->quick = value;
    return out;
  }

  NodePointer single() {
    const Token token = now();
    if (token.kind == Token::Number) {
      ++at_;
      NodePointer out = node(Node::Number);
      out->number = Real(token.text);
      out->quick = out->number.plain();
      return out;
    }
    if (take("(")) {
      NodePointer out = sum();
      close();
      return out;
    }
    if (take("√")) return call(find_function("sqrt"), token.at);
    if (take("∛")) return call(find_function("cbrt"), token.at);
    if (token.kind != Token::Word) syntax(token.at);
    ++at_;
    if (const Function *function = find_function(lower(token.text))) return call(function, token.at);
    NodePointer out = node(Node::Name);
    out->name = token.text;
    const Real *value = constant(lower(token.text));
    out->quick = value ? value->plain() : std::nan("");
    return out;
  }

  // The last ones may be left out, as people do.
  void close() {
    if (!take(")") && now().kind != Token::End) syntax(now().at);
  }

  NodePointer call(const Function *function, std::size_t at) {
    NodePointer out = node(Node::Call);
    out->function = function;
    if (take("(")) {
      if (now().text != ")" && now().kind != Token::End) {
        do out->parts.push_back(sum());
        while (take(";"));
      }
      close();
    } else if (function->most > 0) {
      out->parts.push_back(powered());  // "sin 30", "√2"
    }
    const int count = static_cast<int>(out->parts.size());
    if (count < function->least || count > function->most) throw CalcError{Problem::Arguments, std::string(function->name), at};
    return out;
  }

  std::vector<Token> tokens_;
  std::size_t at_ = 0;
  int depth_ = 0;
};

Real calculate(const Node &n, const Variables &variables, Angle angle);

// "200 + 10%" is 220, as on every calculator on a desk.
Real addend(const Node &n, const Real &left, const Variables &variables, Angle angle) {
  const Real value = calculate(n, variables, angle);
  return n.kind == Node::Percent ? left * value : value;
}

Real calculate(const Node &n, const Variables &variables, Angle angle) {
  constexpr int kHundred = 100, kDegrees = 360;
  const auto part = [&](std::size_t i) { return calculate(*n.parts[i], variables, angle); };
  switch (n.kind) {
    case Node::Number: return n.number;
    case Node::Name: {
      if (const auto it = variables.find(n.name); it != variables.end()) return it->second;
      if (const Real *value = constant(lower(n.name))) return *value;
      throw CalcError{Problem::UnknownName, n.name};
    }
    case Node::Negate: return -part(0);
    case Node::Add: {
      const Real left = part(0);
      return left + addend(*n.parts[1], left, variables, angle);
    }
    case Node::Subtract: {
      const Real left = part(0);
      return left - addend(*n.parts[1], left, variables, angle);
    }
    case Node::Multiply: return part(0) * part(1);
    case Node::Divide: return part(0) / part(1);
    case Node::Modulo: return remainder(part(0), part(1));
    case Node::Power: return power(part(0), part(1));
    case Node::Percent: return part(0) / Real(kHundred);
    case Node::Factorial: return factorial(part(0));
    case Node::Degrees: {  // an angle written so is one in whatever is set
      const Real value = part(0);
      return angle == Angle::Degrees    ? value
             : angle == Angle::Gradians ? value * Real(10) / Real(9)
                                        : value * Real::pi() * Real(2) / Real(kDegrees);
    }
    case Node::Call: {
      std::vector<Real> arguments;
      arguments.reserve(n.parts.size());
      for (std::size_t i = 0; i < n.parts.size(); ++i) arguments.push_back(part(i));
      try {
        return n.function->real(arguments, angle);
      } catch (CalcError &error) {
        if (error.name.empty()) error.name = n.function->name;
        throw;
      }
    }
  }
  return 0;
}

double plain(const Node &n, double x, Angle angle) {
  constexpr double kHundred = 100, kHalfTurn = 180, kGradians = 200;
  const auto part = [&](std::size_t i) { return plain(*n.parts[i], x, angle); };
  const auto second = [&](double left) { return n.parts[1]->kind == Node::Percent ? left * part(1) : part(1); };
  switch (n.kind) {
    case Node::Number: return n.quick;
    case Node::Name: return n.name == "x" || n.name == "X" ? x : n.quick;
    case Node::Negate: return -part(0);
    case Node::Add: { const double left = part(0); return left + second(left); }
    case Node::Subtract: { const double left = part(0); return left - second(left); }
    case Node::Multiply: return part(0) * part(1);
    case Node::Divide: return part(0) / part(1);
    case Node::Modulo: { const double a = part(0), b = part(1); return a - b * std::floor(a / b); }
    case Node::Power: return std::pow(part(0), part(1));
    case Node::Percent: return part(0) / kHundred;
    case Node::Factorial: return factorial(part(0));
    case Node::Degrees:
      return angle == Angle::Degrees ? part(0) : angle == Angle::Gradians ? part(0) * kGradians / kHalfTurn : part(0) * std::numbers::pi / kHalfTurn;
    case Node::Call: {
      std::array<double, Function::kAny> arguments{};
      for (std::size_t i = 0; i < n.parts.size(); ++i) arguments[i] = part(i);
      return n.function->plain({arguments.data(), n.parts.size()}, angle);
    }
  }
  return std::nan("");
}

void check_names(const Node &n) {
  if (n.kind == Node::Name && n.name != "x" && n.name != "X" && !constant(lower(n.name))) throw CalcError{Problem::UnknownName, n.name};
  for (const auto &part : n.parts) check_names(*part);
}

}  // namespace

bool may_be_assigned(std::string_view name) {
  const std::string small = lower(std::string(name));
  return !name.empty() && is_letter(name[0]) && std::ranges::all_of(name, [](char c) { return is_letter(c) || is_digit(c); }) &&
         !find_function(small) && !constant(small) && small != "ans" && small != "mod";
}

Expression::Expression(std::string_view text, bool comma_is_point) : root_(Parser(Reader(text, comma_is_point).all()).all(assigns_)) {}

Real Expression::value(const Variables &variables, Angle angle) const { return kept(calculate(*root_, variables, angle)); }
double Expression::at(double x, Angle angle) const { return plain(*root_, x, angle); }
void Expression::check_for_graph() const { check_names(*root_); }

}  // namespace nexo
