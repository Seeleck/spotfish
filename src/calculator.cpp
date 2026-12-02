// SPDX-FileCopyrightText: 2026 Cutefish Spotlight Contributors
// SPDX-License-Identifier: BSD-3-Clause

#include "calculator.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <sstream>
#include <vector>

namespace spotlight {

namespace {

enum class TokenKind {
    Number,
    Ident,
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    Caret,
    LParen,
    RParen,
    Comma,
    KeywordOf,
    End,
};

struct Token
{
    TokenKind kind = TokenKind::End;
    double number = 0.0;
    std::string text;
};

std::string toLowerAscii(std::string_view sv)
{
    std::string out;
    out.reserve(sv.size());
    for (unsigned char c : sv)
        out.push_back(static_cast<char>(std::tolower(c)));
    return out;
}

bool startsWithUtf8(std::string_view s, std::string_view prefix)
{
    return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

struct TokenizeResult
{
    std::vector<Token> tokens;
    bool hasOperatorOrFunction = false;
    bool hasExplicitEquals = false;
    bool hasHexOrConstant = false;
    bool valid = false;
};

TokenizeResult tokenize(std::string_view input)
{
    TokenizeResult res;

    // Trim leading/trailing whitespace.
    while (!input.empty() && std::isspace(static_cast<unsigned char>(input.front())))
        input.remove_prefix(1);
    while (!input.empty() && std::isspace(static_cast<unsigned char>(input.back())))
        input.remove_suffix(1);

    if (input.empty())
        return res;

    if (input.front() == '=') {
        res.hasExplicitEquals = true;
        input.remove_prefix(1);
        while (!input.empty() && std::isspace(static_cast<unsigned char>(input.front())))
            input.remove_prefix(1);
        if (input.empty())
            return res;
    }

    size_t i = 0;
    const size_t n = input.size();
    int parenDepth = 0;

    while (i < n) {
        unsigned char ch = static_cast<unsigned char>(input[i]);
        if (std::isspace(ch)) {
            ++i;
            continue;
        }

        // UTF-8 operators: × (C3 97), ÷ (C3 B7), − (E2 88 92), π (CF 80)
        std::string_view rest = input.substr(i);
        if (startsWithUtf8(rest, "\xC3\x97")) { // ×
            res.tokens.push_back({TokenKind::Star, 0.0, "*"});
            res.hasOperatorOrFunction = true;
            i += 2;
            continue;
        }
        if (startsWithUtf8(rest, "\xC3\xB7")) { // ÷
            res.tokens.push_back({TokenKind::Slash, 0.0, "/"});
            res.hasOperatorOrFunction = true;
            i += 2;
            continue;
        }
        if (startsWithUtf8(rest, "\xE2\x88\x92")) { // −
            res.tokens.push_back({TokenKind::Minus, 0.0, "-"});
            res.hasOperatorOrFunction = true;
            i += 3;
            continue;
        }
        if (startsWithUtf8(rest, "\xCF\x80")) { // π
            res.tokens.push_back({TokenKind::Ident, 0.0, "pi"});
            res.hasHexOrConstant = true;
            i += 2;
            continue;
        }

        // Hexadecimal literal 0x...
        if (i + 2 < n && input[i] == '0' && (input[i + 1] == 'x' || input[i + 1] == 'X') &&
            std::isxdigit(static_cast<unsigned char>(input[i + 2]))) {
            size_t start = i + 2;
            size_t end = start;
            while (end < n && std::isxdigit(static_cast<unsigned char>(input[end])))
                ++end;
            uint64_t val = 0;
            for (size_t k = start; k < end; ++k) {
                char c = input[k];
                uint64_t digit = 0;
                if (c >= '0' && c <= '9')
                    digit = static_cast<uint64_t>(c - '0');
                else if (c >= 'a' && c <= 'f')
                    digit = static_cast<uint64_t>(c - 'a' + 10);
                else
                    digit = static_cast<uint64_t>(c - 'A' + 10);
                val = (val << 4) | digit;
            }
            res.tokens.push_back({TokenKind::Number, static_cast<double>(val), {}});
            res.hasHexOrConstant = true;
            i = end;
            continue;
        }

        // Number literal (supports '.' or ',' as decimal separator outside top-level function arg lists).
        if (std::isdigit(ch) ||
            ((ch == '.' || ch == ',') && i + 1 < n && std::isdigit(static_cast<unsigned char>(input[i + 1])))) {
            std::string numStr;
            bool seenDot = false;
            size_t j = i;
            while (j < n) {
                char c = input[j];
                if (std::isdigit(static_cast<unsigned char>(c))) {
                    numStr.push_back(c);
                    ++j;
                } else if (c == '.' || (c == ',' && parenDepth == 0 && j + 1 < n &&
                                        std::isdigit(static_cast<unsigned char>(input[j + 1])))) {
                    if (seenDot)
                        return res;
                    seenDot = true;
                    numStr.push_back('.');
                    ++j;
                } else {
                    break;
                }
            }
            // Scientific notation e.g. 1e5, 2.5e-3
            if (j < n && (input[j] == 'e' || input[j] == 'E')) {
                size_t expPos = j + 1;
                if (expPos < n && (input[expPos] == '+' || input[expPos] == '-'))
                    ++expPos;
                if (expPos < n && std::isdigit(static_cast<unsigned char>(input[expPos]))) {
                    numStr.push_back('e');
                    ++j;
                    if (input[j] == '+' || input[j] == '-') {
                        numStr.push_back(input[j]);
                        ++j;
                    }
                    while (j < n && std::isdigit(static_cast<unsigned char>(input[j]))) {
                        numStr.push_back(input[j]);
                        ++j;
                    }
                    res.hasOperatorOrFunction = true;
                }
            }
            char* endPtr = nullptr;
            double val = std::strtod(numStr.c_str(), &endPtr);
            if (endPtr == numStr.c_str() || !std::isfinite(val))
                return res;
            res.tokens.push_back({TokenKind::Number, val, {}});
            i = j;
            continue;
        }

        // Identifiers (functions, constants, "of"/"de")
        if (std::isalpha(ch) || ch == '_') {
            size_t start = i;
            while (i < n && (std::isalnum(static_cast<unsigned char>(input[i])) || input[i] == '_'))
                ++i;
            std::string ident = toLowerAscii(input.substr(start, i - start));
            if (ident == "of" || ident == "de") {
                res.tokens.push_back({TokenKind::KeywordOf, 0.0, ident});
                res.hasOperatorOrFunction = true;
            } else {
                res.tokens.push_back({TokenKind::Ident, 0.0, ident});
                if (ident == "pi" || ident == "e" || ident == "tau")
                    res.hasHexOrConstant = true;
                else
                    res.hasOperatorOrFunction = true;
            }
            continue;
        }

        switch (ch) {
        case '+':
            res.tokens.push_back({TokenKind::Plus, 0.0, "+"});
            res.hasOperatorOrFunction = true;
            ++i;
            break;
        case '-':
            res.tokens.push_back({TokenKind::Minus, 0.0, "-"});
            ++i;
            break;
        case '*':
            if (i + 1 < n && input[i + 1] == '*') {
                res.tokens.push_back({TokenKind::Caret, 0.0, "**"});
                i += 2;
            } else {
                res.tokens.push_back({TokenKind::Star, 0.0, "*"});
                ++i;
            }
            res.hasOperatorOrFunction = true;
            break;
        case '/':
            res.tokens.push_back({TokenKind::Slash, 0.0, "/"});
            res.hasOperatorOrFunction = true;
            ++i;
            break;
        case '%':
            res.tokens.push_back({TokenKind::Percent, 0.0, "%"});
            res.hasOperatorOrFunction = true;
            ++i;
            break;
        case '^':
            res.tokens.push_back({TokenKind::Caret, 0.0, "^"});
            res.hasOperatorOrFunction = true;
            ++i;
            break;
        case '(':
        case '[':
            res.tokens.push_back({TokenKind::LParen, 0.0, "("});
            ++parenDepth;
            ++i;
            break;
        case ')':
        case ']':
            if (parenDepth == 0)
                return res;
            res.tokens.push_back({TokenKind::RParen, 0.0, ")"});
            --parenDepth;
            ++i;
            break;
        case ',':
            res.tokens.push_back({TokenKind::Comma, 0.0, ","});
            ++i;
            break;
        default:
            return res;
        }
    }

    if (parenDepth != 0 || res.tokens.empty())
        return res;

    // Avoid treating bare numbers like "2026" or "-5" as calculator expressions.
    // Binary '-' counts as an operator, unary '-' before a single number does not unless '=' was given.
    if (!res.hasOperatorOrFunction && !res.hasExplicitEquals && !res.hasHexOrConstant) {
        if (res.tokens.size() == 1 && res.tokens[0].kind == TokenKind::Number)
            return res;
        if (res.tokens.size() == 2 && res.tokens[0].kind == TokenKind::Minus &&
            res.tokens[1].kind == TokenKind::Number)
            return res;
        // If there are multiple tokens (e.g., "2(3)"), mark valid.
        bool hasBinaryOp = false;
        for (size_t k = 1; k < res.tokens.size(); ++k) {
            if (res.tokens[k].kind == TokenKind::Minus || res.tokens[k].kind == TokenKind::LParen) {
                hasBinaryOp = true;
                break;
            }
        }
        if (!hasBinaryOp)
            return res;
    }

    res.tokens.push_back({TokenKind::End, 0.0, {}});
    res.valid = true;
    return res;
}

class Parser
{
public:
    explicit Parser(const std::vector<Token>& tokens)
        : m_tokens(tokens)
    {
    }

    std::optional<double> parse()
    {
        double val = 0.0;
        if (!parseAddSub(val))
            return std::nullopt;
        if (peek().kind != TokenKind::End || !std::isfinite(val))
            return std::nullopt;
        return val;
    }

private:
    struct TermResult
    {
        double value = 0.0;
        bool isTrailingPercent = false;
    };

    const Token& peek(size_t offset = 0) const
    {
        size_t idx = std::min(m_pos + offset, m_tokens.size() - 1);
        return m_tokens[idx];
    }

    Token consume()
    {
        Token t = peek();
        if (m_pos + 1 < m_tokens.size())
            ++m_pos;
        return t;
    }

    static bool startsImplicitMul(TokenKind k)
    {
        return k == TokenKind::LParen || k == TokenKind::Ident || k == TokenKind::Number;
    }

    bool parseAddSub(double& out)
    {
        TermResult lhs;
        if (!parseMulDiv(lhs))
            return false;
        double acc = lhs.value;

        while (peek().kind == TokenKind::Plus || peek().kind == TokenKind::Minus) {
            TokenKind op = consume().kind;
            TermResult rhs;
            if (!parseMulDiv(rhs))
                return false;

            if (rhs.isTrailingPercent) {
                // Support "200 + 15%" -> 230 and "200 - 15%" -> 170.
                double delta = acc * rhs.value;
                acc = (op == TokenKind::Plus) ? (acc + delta) : (acc - delta);
            } else {
                acc = (op == TokenKind::Plus) ? (acc + rhs.value) : (acc - rhs.value);
            }
        }

        out = acc;
        return true;
    }

    bool parseMulDiv(TermResult& out)
    {
        bool isPct = false;
        double acc = 0.0;
        if (!parsePower(acc, isPct))
            return false;

        bool singleFactorPct = isPct;

        while (true) {
            TokenKind k = peek().kind;
            if (k == TokenKind::Star || k == TokenKind::Slash || k == TokenKind::KeywordOf) {
                consume();
                double rhs = 0.0;
                bool rhsPct = false;
                if (!parsePower(rhs, rhsPct))
                    return false;
                singleFactorPct = false;
                if (k == TokenKind::Slash) {
                    if (rhs == 0.0)
                        return false;
                    acc /= rhs;
                } else {
                    acc *= rhs;
                }
            } else if (k == TokenKind::Percent) {
                // Modulo only if followed by a factor; postfix % was already consumed in parsePostfix.
                return false;
            } else if (startsImplicitMul(k)) {
                double rhs = 0.0;
                bool rhsPct = false;
                if (!parsePower(rhs, rhsPct))
                    return false;
                singleFactorPct = false;
                acc *= rhs;
            } else {
                break;
            }
        }

        out.value = acc;
        out.isTrailingPercent = singleFactorPct;
        return true;
    }

    bool parsePower(double& out, bool& isPct)
    {
        if (!parseUnary(out, isPct))
            return false;

        if (peek().kind == TokenKind::Caret) {
            consume();
            double exp = 0.0;
            bool expPct = false;
            if (!parsePower(exp, expPct))
                return false;
            isPct = false;
            out = std::pow(out, exp);
            if (!std::isfinite(out))
                return false;
        }
        return true;
    }

    bool parseUnary(double& out, bool& isPct)
    {
        if (peek().kind == TokenKind::Plus) {
            consume();
            return parseUnary(out, isPct);
        }
        if (peek().kind == TokenKind::Minus) {
            consume();
            if (!parseUnary(out, isPct))
                return false;
            out = -out;
            return true;
        }
        return parsePostfix(out, isPct);
    }

    bool parsePostfix(double& out, bool& isPct)
    {
        isPct = false;
        if (!parsePrimary(out))
            return false;

        while (peek().kind == TokenKind::Percent) {
            // If followed by a factor (excluding 'of'/'de'), treat as modulo only when not followed by 'of'/'de' or end/op.
            TokenKind next = peek(1).kind;
            if (next == TokenKind::Number || next == TokenKind::LParen || next == TokenKind::Ident) {
                // e.g. 10 % 3
                consume();
                double rhs = 0.0;
                bool rhsPct = false;
                if (!parseUnary(rhs, rhsPct) || rhs == 0.0)
                    return false;
                out = std::fmod(out, rhs);
                isPct = false;
            } else {
                consume();
                out /= 100.0;
                isPct = true;
            }
        }
        return true;
    }

    bool parsePrimary(double& out)
    {
        const Token& t = peek();
        if (t.kind == TokenKind::Number) {
            out = consume().number;
            return true;
        }

        if (t.kind == TokenKind::LParen) {
            consume();
            if (!parseAddSub(out))
                return false;
            if (peek().kind != TokenKind::RParen)
                return false;
            consume();
            return true;
        }

        if (t.kind == TokenKind::Ident) {
            std::string name = consume().text;

            if (peek().kind == TokenKind::LParen) {
                consume();
                std::vector<double> args;
                if (peek().kind != TokenKind::RParen) {
                    while (true) {
                        double arg = 0.0;
                        if (!parseAddSub(arg))
                            return false;
                        args.push_back(arg);
                        if (peek().kind == TokenKind::Comma) {
                            consume();
                            continue;
                        }
                        break;
                    }
                }
                if (peek().kind != TokenKind::RParen)
                    return false;
                consume();
                return evalFunction(name, args, out);
            }

            if (name == "pi") {
                out = std::numbers::pi;
                return true;
            }
            if (name == "tau") {
                out = 2.0 * std::numbers::pi;
                return true;
            }
            if (name == "e") {
                out = std::numbers::e;
                return true;
            }
            return false;
        }

        return false;
    }

    static bool evalFunction(const std::string& name, const std::vector<double>& args, double& out)
    {
        if (args.size() == 1) {
            double x = args[0];
            if (name == "sqrt" || name == "raiz") {
                if (x < 0.0)
                    return false;
                out = std::sqrt(x);
                return std::isfinite(out);
            }
            if (name == "cbrt") {
                out = std::cbrt(x);
                return std::isfinite(out);
            }
            if (name == "abs") {
                out = std::abs(x);
                return std::isfinite(out);
            }
            if (name == "sin" || name == "sen") {
                out = std::sin(x);
                return std::isfinite(out);
            }
            if (name == "cos") {
                out = std::cos(x);
                return std::isfinite(out);
            }
            if (name == "tan") {
                out = std::tan(x);
                return std::isfinite(out);
            }
            if (name == "asin" || name == "asen") {
                if (x < -1.0 || x > 1.0)
                    return false;
                out = std::asin(x);
                return std::isfinite(out);
            }
            if (name == "acos") {
                if (x < -1.0 || x > 1.0)
                    return false;
                out = std::acos(x);
                return std::isfinite(out);
            }
            if (name == "atan") {
                out = std::atan(x);
                return std::isfinite(out);
            }
            if (name == "ln") {
                if (x <= 0.0)
                    return false;
                out = std::log(x);
                return std::isfinite(out);
            }
            if (name == "log" || name == "log10") {
                if (x <= 0.0)
                    return false;
                out = std::log10(x);
                return std::isfinite(out);
            }
            if (name == "log2") {
                if (x <= 0.0)
                    return false;
                out = std::log2(x);
                return std::isfinite(out);
            }
            if (name == "exp") {
                out = std::exp(x);
                return std::isfinite(out);
            }
            if (name == "floor") {
                out = std::floor(x);
                return std::isfinite(out);
            }
            if (name == "ceil") {
                out = std::ceil(x);
                return std::isfinite(out);
            }
            if (name == "round") {
                out = std::round(x);
                return std::isfinite(out);
            }
        } else if (args.size() == 2) {
            if (name == "pow") {
                out = std::pow(args[0], args[1]);
                return std::isfinite(out);
            }
            if (name == "min") {
                out = std::min(args[0], args[1]);
                return std::isfinite(out);
            }
            if (name == "max") {
                out = std::max(args[0], args[1]);
                return std::isfinite(out);
            }
            if (name == "mod") {
                if (args[1] == 0.0)
                    return false;
                out = std::fmod(args[0], args[1]);
                return std::isfinite(out);
            }
        } else if (args.size() >= 3) {
            if (name == "min") {
                out = *std::min_element(args.begin(), args.end());
                return std::isfinite(out);
            }
            if (name == "max") {
                out = *std::max_element(args.begin(), args.end());
                return std::isfinite(out);
            }
        }
        return false;
    }

    const std::vector<Token>& m_tokens;
    size_t m_pos = 0;
};

} // namespace

std::string formatNumber(double value)
{
    if (!std::isfinite(value))
        return {};

    // Snap tiny floating-point noise near zero (e.g. sin(pi)) to 0.
    if (std::abs(value) < 1e-13)
        value = 0.0;

    // Snap numbers extremely close to integers (e.g. 0.1 + 0.2 = 0.30000000000000004? no, 2.9999999999999996 -> 3)
    double rounded = std::round(value);
    if (std::abs(value - rounded) < 1e-12 * std::max(1.0, std::abs(rounded)))
        value = rounded;

    if (value == 0.0)
        return "0";

    char buf[64];
    if (std::abs(value) >= 1e12 || (std::abs(value) > 0.0 && std::abs(value) < 1e-7)) {
        std::snprintf(buf, sizeof(buf), "%.10g", value);
        return buf;
    }

    std::snprintf(buf, sizeof(buf), "%.10f", value);
    std::string s(buf);
    auto dot = s.find('.');
    if (dot != std::string::npos) {
        while (!s.empty() && s.back() == '0')
            s.pop_back();
        if (!s.empty() && s.back() == '.')
            s.pop_back();
    }
    if (s == "-0")
        s = "0";
    return s;
}

std::optional<CalculationResult> evaluateExpression(std::string_view input)
{
    TokenizeResult tok = tokenize(input);
    if (!tok.valid)
        return std::nullopt;

    Parser parser(tok.tokens);
    std::optional<double> value = parser.parse();
    if (!value)
        return std::nullopt;

    std::string formatted = formatNumber(*value);
    if (formatted.empty())
        return std::nullopt;

    return CalculationResult{*value, std::move(formatted)};
}

} // namespace spotlight
