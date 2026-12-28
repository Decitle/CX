#include "cx/script.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx {
namespace {

std::string lowerText(std::string_view text) {
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return result;
}

std::string trimText(std::string_view text) {
    std::size_t first = 0;
    while (first < text.size() && std::isspace(static_cast<unsigned char>(text[first]))) ++first;
    std::size_t last = text.size();
    while (last > first && std::isspace(static_cast<unsigned char>(text[last - 1]))) --last;
    return std::string(text.substr(first, last - first));
}

bool startsWith(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && lowerText(text.substr(0, prefix.size())) == lowerText(prefix);
}

bool isIdentifier(std::string_view text) {
    if (text.empty() || !(std::isalpha(static_cast<unsigned char>(text.front())) || text.front() == '_'))
        return false;
    return std::all_of(text.begin() + 1, text.end(), [](unsigned char ch) {
        return std::isalnum(ch) || ch == '_';
    });
}

bool validVariableToken(std::string_view raw, int nesting = 0) {
    if (nesting > 8) return false;
    std::string name = trimText(raw);
    if (name.empty()) return false;
    if (name.ends_with("::*")) name.resize(name.size() - 1);
    const auto first = static_cast<unsigned char>(name.front());
    if (!(std::isalpha(first) || first == '_' || first == '

bool isLoopAlias(std::string_view raw) {
    std::string value = lowerText(trimText(raw));
    if (startsWith(value, "the ")) value = trimText(std::string_view(value).substr(4));
    std::replace(value.begin(), value.end(), '-', ' ');
    value = trimText(value);
    return value == "loop number" || value == "loop counter" ||
           value == "loop iteration" || value == "loop value" || value == "loop index";
}

std::size_t matchingBrace(std::string_view text, std::size_t opening) {
    if (opening >= text.size() || text[opening] != '{') return std::string_view::npos;
    int depth = 0;
    bool quoted = false;
    bool escaped = false;
    for (std::size_t i = opening; i < text.size(); ++i) {
        const char ch = text[i];
        if (escaped) { escaped = false; continue; }
        if (ch == '\\' && quoted) { escaped = true; continue; }
        if (ch == '"') { quoted = !quoted; continue; }
        if (quoted) continue;
        if (ch == '{') ++depth;
        else if (ch == '}' && --depth == 0) return i;
    }
    return std::string_view::npos;
}

bool balancedExpression(std::string_view expression, std::string& error) {
    int braces = 0, parentheses = 0, brackets = 0;
    bool quoted = false, escaped = false;
    for (const char ch : expression) {
        if (escaped) { escaped = false; continue; }
        if (ch == '\\' && quoted) { escaped = true; continue; }
        if (ch == '"') { quoted = !quoted; continue; }
        if (quoted) continue;
        if (ch == '{') ++braces;
        else if (ch == '}') {
            if (--braces < 0) { error = "There is a closing brace without a matching opening brace."; return false; }
        } else if (ch == '(') ++parentheses;
        else if (ch == ')') {
            if (--parentheses < 0) { error = "There is a closing parenthesis without a matching opening parenthesis."; return false; }
        } else if (ch == '[') ++brackets;
        else if (ch == ']') {
            if (--brackets < 0) { error = "There is a closing bracket without a matching opening bracket."; return false; }
        }
    }
    if (quoted) { error = "A quoted text value is missing its closing double quote."; return false; }
    if (braces != 0) { error = "A variable reference has an unmatched brace."; return false; }
    if (parentheses != 0) { error = "A grouped expression or function call has an unmatched parenthesis."; return false; }
    if (brackets != 0) { error = "An expression has an unmatched square bracket."; return false; }
    return true;
}

std::optional<std::size_t> findTopLevel(std::string_view expression,
                                        const std::vector<std::string_view>& tokens) {
    const std::string lowered = lowerText(expression);
    bool quoted = false, escaped = false;
    int braces = 0, parentheses = 0, brackets = 0;
    for (std::size_t i = 0; i < lowered.size(); ++i) {
        const char ch = expression[i];
        if (escaped) { escaped = false; continue; }
        if (ch == '\\' && quoted) { escaped = true; continue; }
        if (ch == '"') { quoted = !quoted; continue; }
        if (quoted) continue;
        if (ch == '{') { ++braces; continue; }
        if (ch == '}' && braces > 0) { --braces; continue; }
        if (braces > 0) continue;
        if (ch == '(') { ++parentheses; continue; }
        if (ch == ')' && parentheses > 0) { --parentheses; continue; }
        if (parentheses > 0) continue;
        if (ch == '[') { ++brackets; continue; }
        if (ch == ']' && brackets > 0) { --brackets; continue; }
        if (brackets > 0) continue;
        for (const auto token : tokens) {
            if (i + token.size() > lowered.size() ||
                lowered.compare(i, token.size(), lowerText(token)) != 0) continue;
            // "Or" is part of the comparison phrases "greater than or equal to"
            // and "less than or equal to", not a boolean separator.
            if (lowerText(token) == " or ") {
                const auto prefix = lowerText(expression.substr(0, i));
                const auto suffix = lowerText(expression.substr(i + token.size()));
                if ((prefix.ends_with("greater than") || prefix.ends_with("less than")) &&
                    startsWith(suffix, "equal to ")) continue;
            }
            return i;
        }
    }
    return std::nullopt;
}

std::vector<std::string> splitTopLevel(std::string_view text, char separator = ',') {
    std::vector<std::string> parts;
    std::size_t start = 0;
    bool quoted = false, escaped = false;
    int braces = 0, parentheses = 0, brackets = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i < text.size()) {
            const char ch = text[i];
            if (escaped) { escaped = false; continue; }
            if (ch == '\\' && quoted) { escaped = true; continue; }
            if (ch == '"') { quoted = !quoted; continue; }
            if (!quoted) {
                if (ch == '{') ++braces;
                else if (ch == '}' && braces > 0) --braces;
                else if (ch == '(') ++parentheses;
                else if (ch == ')' && parentheses > 0) --parentheses;
                else if (ch == '[') ++brackets;
                else if (ch == ']' && brackets > 0) --brackets;
                if (ch != separator || braces != 0 || parentheses != 0 || brackets != 0) continue;
            } else continue;
        }
        parts.push_back(trimText(text.substr(start, i - start)));
        start = i + 1;
    }
    return parts;
}

std::string stripOuterParentheses(std::string expression) {
    expression = trimText(expression);
    while (expression.size() >= 2 && expression.front() == '(' && expression.back() == ')') {
        bool quoted = false, escaped = false, wrapsAll = true;
        int depth = 0;
        for (std::size_t i = 0; i < expression.size(); ++i) {
            const char ch = expression[i];
            if (escaped) { escaped = false; continue; }
            if (ch == '\\' && quoted) { escaped = true; continue; }
            if (ch == '"') { quoted = !quoted; continue; }
            if (quoted) continue;
            if (ch == '(') ++depth;
            else if (ch == ')') --depth;
            if (depth == 0 && i + 1 < expression.size()) { wrapsAll = false; break; }
        }
        if (!wrapsAll) break;
        expression = trimText(std::string_view(expression).substr(1, expression.size() - 2));
    }
    return expression;
}

std::optional<std::size_t> findArithmeticSplit(std::string_view text) {
    bool quoted = false, escaped = false;
    int braces = 0, parentheses = 0;
    std::optional<std::size_t> addSubtract, multiplyDivide, exponent;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if (escaped) { escaped = false; continue; }
        if (ch == '\\' && quoted) { escaped = true; continue; }
        if (ch == '"') { quoted = !quoted; continue; }
        if (quoted) continue;
        if (ch == '{') { ++braces; continue; }
        if (ch == '}' && braces > 0) { --braces; continue; }
        if (braces > 0) continue;
        if (ch == '(') { ++parentheses; continue; }
        if (ch == ')' && parentheses > 0) { --parentheses; continue; }
        if (parentheses > 0) continue;
        if (ch != '+' && ch != '-' && ch != '*' && ch != '/' && ch != '%' && ch != '^') continue;
        if (i == 0) continue;
        std::size_t previous = i;
        while (previous > 0 && std::isspace(static_cast<unsigned char>(text[previous - 1]))) --previous;
        if (previous == 0) continue;
        const char before = text[previous - 1];
        if (before == '+' || before == '-' || before == '*' || before == '/' ||
            before == '%' || before == '^' || before == '(') continue;
        if (ch == '+' || ch == '-') addSubtract = i;
        else if (ch == '^') { if (!exponent) exponent = i; }
        else multiplyDivide = i;
    }
    return addSubtract ? addSubtract : (multiplyDivide ? multiplyDivide : exponent);
}

const std::vector<std::string_view>& comparisonTokens() {
    static const std::vector<std::string_view> tokens = {
        " is greater than or equal to ", " is less than or equal to ",
        " greater than or equal to ", " less than or equal to ",
        " is not equal to ", " does not equal ", " is not in ",
        " is greater than ", " is higher than ", " is bigger than ", " is larger than ",
        " are greater than ", " are more than ", " are higher than ", " are bigger than ", " are larger than ",
        " is less than ", " is lower than ", " is smaller than ",
        " are less than ", " are lower than ", " are smaller than ",
        " is more than ", " is at least ", " is at most ", " is above ", " is below ",
        " greater than ", " higher than ", " bigger than ", " larger than ", " less than ",
        " lower than ", " smaller than ", " more than ", " at least ", " at most ", " above ", " below ",
        " is equal to ", " equal to ", " is in ", " in ", " is not ", " does not contain ",
        " contains ", " equals ", " >= ", " <= ", " != ", " == ", " > ", " < ", " is "
    };
    return tokens;
}

bool isNumberLiteral(std::string_view text) {
    const std::string value = trimText(text);
    if (value.empty()) return false;
    try {
        std::size_t consumed = 0;
        (void)std::stod(value, &consumed);
        return consumed == value.size();
    } catch (...) { return false; }
}

bool isListWildcard(std::string_view expression) {
    const std::string value = trimText(expression);
    return value.size() >= 4 && value.front() == '{' && value.back() == '}' &&
           value.find("::*") != std::string::npos;
}

class ExpressionValidator {
public:
    explicit ExpressionValidator(const ScriptProgram& program) : program_(program) {}

    std::vector<Diagnostic> run() {
        validateStatements(program_.bootstrap);
        for (const auto& handler : program_.handlers) validateStatements(handler.body);
        for (const auto& [name, function] : program_.functions) {
            (void)name;
            for (const auto& parameter : function.parameters) {
                if (!parameter.hasDefault) continue;
                std::string error;
                if (!validateValue(parameter.defaultExpression, error, 0))
                    addDiagnostic(function.file, function.line, function.name,
                                  "Invalid default expression: " + error);
            }
            validateStatements(function.body);
        }
        return std::move(diagnostics_);
    }

private:
    const ScriptProgram& program_;
    std::vector<Diagnostic> diagnostics_;

    void addDiagnostic(const std::filesystem::path& file, int line,
                       std::string_view source, std::string message) {
        diagnostics_.emplace_back(false, file, line,
            "Invalid expression: " + std::move(message),
            "Complete the value or condition expression. Quote multi-word text, balance each delimiter, and check function names and argument lists.",
            1, static_cast<int>(std::max<std::size_t>(1, source.size())), std::string(source));
    }

    bool validateQuoted(std::string_view expression, std::string& error, int depth) {
        if (expression.size() < 2 || expression.front() != '"' || expression.back() != '"') {
            error = "A quoted text value is missing its closing double quote.";
            return false;
        }
        const auto inside = expression.substr(1, expression.size() - 2);
        bool escaped = false;
        for (std::size_t i = 0; i < inside.size(); ++i) {
            const char ch = inside[i];
            if (escaped) { escaped = false; continue; }
            if (ch == '\\') { escaped = true; continue; }
            if (ch == '{') {
                const auto end = matchingBrace(inside, i);
                if (end == std::string_view::npos) continue;
                if (!validVariableToken(inside.substr(i + 1, end - i - 1))) {
                    error = "A text interpolation contains an invalid variable reference.";
                    return false;
                }
                i = end;
            } else if (ch == '%') {
                const auto end = inside.find('%', i + 1);
                if (end == std::string_view::npos || end == i + 1) continue;
                const auto token = trimText(inside.substr(i + 1, end - i - 1));
                if (token.size() >= 2 && token.front() == '{' && token.back() == '}') {
                    if (!validVariableToken(std::string_view(token).substr(1, token.size() - 2))) {
                        error = "A text interpolation contains an invalid variable reference.";
                        return false;
                    }
                } else if (lowerText(token) != "loop-number" && lowerText(token) != "loop-value" &&
                           lowerText(token) != "loop-index" && !isLoopAlias(token)) {
                    if (!validateValue(token, error, depth + 1)) return false;
                }
                i = end;
            }
        }
        return true;
    }

    bool validateValue(std::string_view raw, std::string& error, int depth) {
        if (depth > 64) { error = "Expression nesting exceeds 64 levels."; return false; }
        const std::string expression = trimText(raw);
        if (expression.empty()) { error = "A value is missing after the command or operator."; return false; }
        if (!balancedExpression(expression, error)) return false;
        if (expression.front() == '"' || expression.back() == '"')
            return validateQuoted(expression, error, depth);
        if (expression.front() == '*' || expression.front() == '/' ||
            expression.front() == '%' || expression.front() == '^') {
            error = "An arithmetic expression cannot begin with this operator.";
            return false;
        }

        const std::string stripped = stripOuterParentheses(expression);
        if (stripped != expression) return validateValue(stripped, error, depth + 1);

        if (expression.front() == '{' && expression.back() == '}' &&
            matchingBrace(expression, 0) == expression.size() - 1) {
            if (!validVariableToken(std::string_view(expression).substr(1, expression.size() - 2))) {
                error = "The variable reference has an invalid name.";
                return false;
            }
            return true;
        }

        const std::string lowered = lowerText(expression);
        if (lowered == "true" || lowered == "false" || lowered == "none" ||
            lowered == "null" || lowered == "loop-number" || lowered == "loop-value" ||
            lowered == "loop-index" || isLoopAlias(lowered) || isNumberLiteral(expression))
            return true;

        static const std::regex objectProperty(
            R"EXPR(^\s*(?:the\s+)?(x-coordinate|y-coordinate|x|y|width|height|texture|rotation|speed|visible|visibility|health|max(?:imum)?[ _-]health|kind|team)\s+of\s+(?:(?:sprite|entity|object)\s+)?(.+?)\s*$)EXPR",
            std::regex::icase);
        std::smatch match;
        if (std::regex_match(expression, match, objectProperty))
            return validateValue(match[2].str(), error, depth + 1);

        static const std::regex objectReference(
            R"EXPR(^\s*(sprite|entity|object)\s+(.+?)\s*$)EXPR", std::regex::icase);
        if (std::regex_match(expression, match, objectReference))
            return validateValue(match[2].str(), error, depth + 1);

        static const std::array<std::string_view, 30> naturalPrefixes{{
            "the absolute value of ", "absolute value of ", "the square root of ", "square root of ",
            "the floor of ", "floor of ", "the ceiling of ", "ceiling of ", "the sine of ", "sine of ",
            "the cosine of ", "cosine of ", "the tangent of ", "tangent of ", "the square of ", "square of ",
            "the average of ", "average of ", "the mean of ", "mean of ", "the median of ", "median of ",
            "the sum of ", "sum of ", "the product of ", "product of ", "the minimum of ", "minimum of ",
            "the maximum of ", "maximum of "
        }};
        for (const auto prefix : naturalPrefixes) {
            if (!startsWith(expression, prefix)) continue;
            const auto operand = trimText(std::string_view(expression).substr(prefix.size()));
            if (operand.empty()) { error = "A natural math expression needs a value."; return false; }
            return validateValue(operand, error, depth + 1);
        }

        if (startsWith(expression, "clamp ")) {
            const auto operands = trimText(std::string_view(expression).substr(6));
            const auto between = findTopLevel(operands, {" between "});
            if (!between) { error = "Use clamp value between minimum and maximum."; return false; }
            const auto value = trimText(std::string_view(operands).substr(0, *between));
            const auto bounds = trimText(std::string_view(operands).substr(*between + 9));
            const auto andPosition = findTopLevel(bounds, {" and "});
            if (!andPosition) { error = "A natural clamp expression needs and between its minimum and maximum."; return false; }
            const auto minimum = trimText(std::string_view(bounds).substr(0, *andPosition));
            const auto maximum = trimText(std::string_view(bounds).substr(*andPosition + 5));
            return validateValue(value, error, depth + 1) &&
                   validateValue(minimum, error, depth + 1) &&
                   validateValue(maximum, error, depth + 1);
        }

        static const std::regex naturalRound(
            R"EXPR(^round\s+(.+?)\s+to\s+(-?\d+)\s+decimal\s+places?$)EXPR", std::regex::icase);
        if (std::regex_match(expression, match, naturalRound))
            return validateValue(match[1].str(), error, depth + 1);
        if (startsWith(expression, "round "))
            return validateValue(trimText(std::string_view(expression).substr(6)), error, depth + 1);

        std::string randomText = expression;
        const auto streamClause = findTopLevel(randomText, {" using random stream "});
        if (streamClause) {
            const auto stream = trimText(std::string_view(randomText).substr(*streamClause + 21));
            randomText = trimText(std::string_view(randomText).substr(0, *streamClause));
            if (stream.empty()) { error = "The random stream name is missing after using random stream."; return false; }
            if (!validateValue(stream, error, depth + 1)) return false;
        }
        static const std::array<std::string_view, 8> randomPrefixes{{
            "a random integer between ", "random integer between ",
            "a random integer from ", "random integer from ",
            "a random number between ", "random number between ",
            "a random number from ", "random number from "
        }};
        for (const auto prefix : randomPrefixes) {
            if (!startsWith(randomText, prefix)) continue;
            const bool between = prefix.find("between") != std::string_view::npos;
            const auto bounds = trimText(std::string_view(randomText).substr(prefix.size()));
            const auto separator = findTopLevel(bounds, {between ? " and " : " to "});
            if (!separator) {
                error = between ? "A random between expression needs and between its two bounds."
                                 : "A random from expression needs to between its two bounds.";
                return false;
            }
            const auto first = trimText(std::string_view(bounds).substr(0, *separator));
            const auto second = trimText(std::string_view(bounds).substr(*separator + (between ? 5 : 4)));
            return validateValue(first, error, depth + 1) && validateValue(second, error, depth + 1);
        }
        static const std::array<std::string_view, 8> randomItemPrefixes{{
            "a random item out of ", "random item out of ", "a random item of ", "random item of ",
            "a random element out of ", "random element out of ", "a random element of ", "random element of "
        }};
        for (const auto prefix : randomItemPrefixes) {
            if (!startsWith(randomText, prefix)) continue;
            const auto list = trimText(std::string_view(randomText).substr(prefix.size()));
            if (!isListWildcard(list)) {
                error = "A random item or element expression needs a list variable ending in ::*.";
                return false;
            }
            return validateValue(list, error, depth + 1);
        }

        if (findTopLevel(expression, comparisonTokens()))
            return validateCondition(expression, error, depth + 1);

        if (const auto arithmetic = findArithmeticSplit(expression)) {
            const auto left = trimText(std::string_view(expression).substr(0, *arithmetic));
            const auto right = trimText(std::string_view(expression).substr(*arithmetic + 1));
            if (right.empty() && expression.size() > 1) {
                error = "The expression ends with an arithmetic operator and is missing its right-hand value.";
                return false;
            }
            if (left.empty()) {
                error = "An arithmetic expression cannot begin with this operator.";
                return false;
            }
            if (right.empty() || (right.size() == 1 &&
                (right.front() == '+' || right.front() == '-' || right.front() == '*' ||
                 right.front() == '/' || right.front() == '%' || right.front() == '^'))) {
                error = "The expression ends with an arithmetic operator and is missing its right-hand value.";
                return false;
            }
            return validateValue(left, error, depth + 1) && validateValue(right, error, depth + 1);
        }

        const auto openParen = expression.find('(');
        if (openParen != std::string::npos && expression.back() == ')') {
            const std::string function = lowerText(trimText(std::string_view(expression).substr(0, openParen)));
            if (!isIdentifier(function)) {
                error = "The text before a function call opening parenthesis must be a function name.";
                return false;
            }
            auto arguments = splitTopLevel(std::string_view(expression).substr(openParen + 1, expression.size() - openParen - 2));
            if (arguments.size() == 1 && arguments.front().empty()) arguments.clear();
            if (std::any_of(arguments.begin(), arguments.end(), [](const std::string& item) { return item.empty(); })) {
                error = "A function argument is empty. Check the commas and closing parenthesis.";
                return false;
            }
            const auto custom = program_.functions.find(function);
            if (custom != program_.functions.end()) {
                const auto& definition = custom->second;
                const auto required = static_cast<std::size_t>(std::count_if(
                    definition.parameters.begin(), definition.parameters.end(),
                    [](const ScriptParameter& parameter) { return !parameter.hasDefault; }));
                if (arguments.size() < required || arguments.size() > definition.parameters.size()) {
                    error = "Function " + function + " has the wrong number of arguments.";
                    return false;
                }
            } else if (!validateBuiltinArity(function, arguments.size(), error)) {
                return false;
            }
            for (const auto& argument : arguments)
                if (!validateValue(argument, error, depth + 1)) return false;
            return true;
        }

        if (expression.find_first_of(" \t\r\n") != std::string::npos) {
            error = "Unquoted text with spaces (" + expression + ") is not a valid expression. Enclose multi-word text in double quotes.";
            return false;
        }
        if (expression.find_first_of("{}") != std::string::npos) {
            error = "Variables must be written as {name}, and text containing variables must be inside quotes.";
            return false;
        }
        return true;
    }

    bool validateBuiltinArity(const std::string& function, std::size_t count, std::string& error) const {
        static const std::vector<std::string> builtins = {
            "abs", "absolute", "sqrt", "floor", "ceil", "ceiling", "round", "exp", "ln", "log", "log10",
            "root", "pow", "factorial", "combinations", "permutations", "tobase", "frombase", "formatnumber",
            "concat", "min", "max", "mean", "median", "sum", "product", "mod", "isnan", "isfinite",
            "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sin_radians", "cos_radians",
            "tan_radians", "sine", "noise2d", "fbm2d", "random_float", "random_int", "random_choice",
            "clamp", "lerp", "square"
        };
        if (std::find(builtins.begin(), builtins.end(), function) == builtins.end()) {
            error = "Unknown function " + function + ". Check the spelling or define it with a function declaration.";
            return false;
        }
        const auto exact = [&](std::size_t expected) {
            if (count == expected) return true;
            error = "Function " + function + " expects " + std::to_string(expected) + " argument(s).";
            return false;
        };
        if (function == "random_float" || function == "isnan" || function == "isfinite" ||
            function == "abs" || function == "absolute" || function == "sqrt" || function == "floor" ||
            function == "ceil" || function == "ceiling" || function == "exp" || function == "ln" ||
            function == "factorial" || function == "sin" || function == "cos" || function == "tan" ||
            function == "asin" || function == "acos" || function == "atan" || function == "sin_radians" ||
            function == "cos_radians" || function == "tan_radians" || function == "sine" || function == "square")
            return exact(1);
        if (function == "random_int") return exact(3);
        if (function == "random_choice") {
            if (count >= 2 && count <= 257) return true;
            error = "random_choice needs a stream and between one and 256 options.";
            return false;
        }
        if (function == "lerp" || function == "clamp") return exact(3);
        if (function == "frombase" || function == "mod" || function == "atan2" ||
            function == "root" || function == "pow" || function == "combinations" ||
            function == "permutations" || function == "tobase" || function == "noise2d")
            return exact(2);
        if (function == "formatnumber" || function == "round" || function == "log" || function == "log10") {
            if (count == 1 || count == 2) return true;
            error = "Function " + function + " expects one or two arguments.";
            return false;
        }
        if (function == "concat") return true;
        if (function == "min" || function == "max" || function == "mean" || function == "median" ||
            function == "sum" || function == "product" || function == "fbm2d") {
            if (count >= 1) return true;
            error = "Function " + function + " needs at least one argument.";
            return false;
        }
        return true;
    }

    bool validateCondition(std::string_view raw, std::string& error, int depth) {
        if (depth > 64) { error = "Condition nesting exceeds 64 levels."; return false; }
        const std::string original = trimText(raw);
        if (original.empty()) { error = "The condition is empty."; return false; }
        if (!balancedExpression(original, error)) return false;
        const std::string expression = stripOuterParentheses(original);
        std::smatch match;

        static const std::regex keyState(
            R"EXPR(^key\s+"?([A-Za-z0-9_]+)"?\s+is\s+(not\s+)?(pressed|down|up)$)EXPR", std::regex::icase);
        if (std::regex_match(expression, match, keyState)) {
            if (!isSupportedEventKeyName(match[1].str())) {
                error = "Unknown key name " + match[1].str() + " in held-key condition.";
                return false;
            }
            return true;
        }
        static const std::regex mouseButton(
            R"EXPR(^mouse\s+button\s+"?([A-Za-z0-9_]+)"?\s+is\s+(not\s+)?(down|held)$)EXPR", std::regex::icase);
        if (std::regex_match(expression, match, mouseButton)) {
            const auto button = canonicalMouseButton(match[1].str());
            if (button != "LEFT" && button != "RIGHT" && button != "MIDDLE" &&
                button != "EXTRA1" && button != "EXTRA2") {
                error = "Unknown mouse button " + match[1].str() + " in held-button condition.";
                return false;
            }
            return true;
        }
        static const std::regex mouseOver(
            R"EXPR(^mouse\s+cursor\s+is\s+over\s+button\s+"([^"\n]+)"$)EXPR", std::regex::icase);
        if (std::regex_match(expression, mouseOver)) return true;
        static const std::regex entityTag(
            R"EXPR(^\s*entity\s+"([^"\n]+)"\s+has\s+tag\s+"([^"\n]+)"\s*$)EXPR", std::regex::icase);
        if (std::regex_match(expression, entityTag)) return true;
        static const std::regex entityKind(
            R"EXPR(^\s*entity\s+"([^"\n]+)"\s+(kind|team)\s+is\s+"([^"\n]+)"\s*$)EXPR", std::regex::icase);
        if (std::regex_match(expression, entityKind)) return true;
        static const std::regex focused(
            R"EXPR(^\s*entity\s+"([^"\n]+)"\s+is\s+focused\s+on\s+entity\s+"([^"\n]+)"\s*$)EXPR", std::regex::icase);
        if (std::regex_match(expression, focused)) return true;
        static const std::regex overlap(
            R"EXPR(^\s*(?:entity|sprite)\s+"([^"\n]+)"\s+(?:overlaps|collides\s+with)\s+(?:entity|sprite)\s+"([^"\n]+)"\s*$)EXPR", std::regex::icase);
        if (std::regex_match(expression, overlap)) return true;
        static const std::regex proximity(
            R"EXPR(^\s*entity\s+"([^"\n]+)"\s+is\s+within\s+(.+?)\s+pixels\s+of\s+entity\s+"([^"\n]+)"\s*$)EXPR", std::regex::icase);
        if (std::regex_match(expression, match, proximity))
            return validateValue(match[2].str(), error, depth + 1);

        static const std::regex between(
            R"EXPR(^(.+?)\s+is\s+(not\s+)?between\s+(.+)$)EXPR", std::regex::icase);
        if (std::regex_match(expression, match, between)) {
            const auto bounds = trimText(match[3].str());
            const auto separator = findTopLevel(bounds, {" and "});
            if (!separator) { error = "A between condition needs two bounds separated by and."; return false; }
            return validateValue(match[1].str(), error, depth + 1) &&
                   validateValue(std::string_view(bounds).substr(0, *separator), error, depth + 1) &&
                   validateValue(std::string_view(bounds).substr(*separator + 5), error, depth + 1);
        }
        static const std::regex predicate(
            R"EXPR(^(.+?)\s+is\s+(not\s+)?(even|odd|positive|negative|zero|a\s+number|number|a\s+text|text|a\s+string|string|a\s+boolean|boolean|empty|a\s+list|list)$)EXPR",
            std::regex::icase);
        if (std::regex_match(expression, match, predicate)) {
            const auto subject = trimText(match[1].str());
            return validateValue(subject, error, depth + 1);
        }
        static const std::regex setState(R"EXPR(^(.+?)\s+is\s+(not\s+)?set$)EXPR", std::regex::icase);
        if (std::regex_match(expression, match, setState))
            return validateValue(match[1].str(), error, depth + 1);

        const std::string lowered = lowerText(expression);
        if (const auto position = findTopLevel(expression, {" or "})) {
            const auto left = trimText(std::string_view(expression).substr(0, *position));
            const auto right = trimText(std::string_view(expression).substr(*position + 4));
            const bool comparisonGlue = (lowerText(left).ends_with("greater than") ||
                lowerText(left).ends_with("less than")) && startsWith(right, "equal to ");
            if (!comparisonGlue) {
                if (left.empty() || right.empty()) { error = "A logical or condition is missing one side."; return false; }
                return validateCondition(left, error, depth + 1) && validateCondition(right, error, depth + 1);
            }
        }
        if (const auto position = findTopLevel(expression, {" and "})) {
            const auto left = trimText(std::string_view(expression).substr(0, *position));
            const auto right = trimText(std::string_view(expression).substr(*position + 5));
            if (left.empty() || right.empty()) { error = "A logical and condition is missing one side."; return false; }
            return validateCondition(left, error, depth + 1) && validateCondition(right, error, depth + 1);
        }
        if (startsWith(lowered, "not ")) {
            const auto operand = trimText(std::string_view(expression).substr(4));
            if (operand.empty()) { error = "The not condition needs another condition."; return false; }
            return validateCondition(operand, error, depth + 1);
        }
        if (const auto comparison = findTopLevel(expression, comparisonTokens())) {
            std::string_view token;
            for (const auto candidate : comparisonTokens()) {
                if (*comparison + candidate.size() <= expression.size() &&
                    lowerText(std::string_view(expression).substr(*comparison, candidate.size())) == lowerText(candidate)) {
                    token = candidate; break;
                }
            }
            if (token.empty()) { error = "The comparison operator could not be parsed."; return false; }
            const auto left = trimText(std::string_view(expression).substr(0, *comparison));
            const auto right = trimText(std::string_view(expression).substr(*comparison + token.size()));
            if (left.empty() || right.empty()) { error = "A comparison is missing its left or right value."; return false; }
            return validateValue(left, error, depth + 1) && validateValue(right, error, depth + 1);
        }
        return validateValue(expression, error, depth + 1);
    }

    bool validatePair(std::string_view raw, std::string& error, bool encoded = false) {
        const auto value = trimText(raw);
        if (encoded) {
            const auto split = value.find('|');
            if (split == std::string::npos) { error = "The encoded coordinate pair is incomplete."; return false; }
            return validatePair(std::string_view(value).substr(0, split), error) &&
                   validatePair(std::string_view(value).substr(split + 1), error);
        }
        std::string pair = value;
        if (pair.size() >= 2 && pair.front() == '(' && pair.back() == ')')
            pair = trimText(std::string_view(pair).substr(1, pair.size() - 2));
        const auto parts = splitTopLevel(pair);
        if (parts.size() != 2 || parts[0].empty() || parts[1].empty()) {
            error = "A coordinate or size pair needs exactly two values separated by a comma.";
            return false;
        }
        return validateValue(parts[0], error, 0) && validateValue(parts[1], error, 0);
    }

    bool validateCountedRandom(std::string_view raw, std::string& error) {
        const std::string expression = trimText(raw);
        static const std::array<std::pair<std::string_view, std::string_view>, 8> forms{{
            {" random integer between ", "between"}, {" random integers between ", "between"},
            {" random number between ", "between"}, {" random numbers between ", "between"},
            {" random integer from ", "from"}, {" random integers from ", "from"},
            {" random number from ", "from"}, {" random numbers from ", "from"}
        }};
        for (const auto& [phrase, rangeKind] : forms) {
            const auto position = findTopLevel(expression, {phrase});
            if (!position) continue;
            const auto count = trimText(std::string_view(expression).substr(0, *position));
            if (count.empty() || lowerText(count) == "a" || lowerText(count) == "an") continue;
            const auto rest = trimText(std::string_view(expression).substr(*position + phrase.size()));
            const bool numberForm = phrase.find("number") != std::string_view::npos;
            const auto scalar = std::string(numberForm ? "a random number " : "a random integer ") +
                                std::string(rangeKind) + " " + rest;
            return validateValue(count, error, 0) && validateValue(scalar, error, 0);
        }
        return false;
    }

    bool validateAssignmentValue(std::string_view raw, std::string& error) {
        if (validateCountedRandom(raw, error)) return true;
        const auto values = splitTopLevel(raw);
        if (values.empty()) { error = "The assignment has no value."; return false; }
        for (const auto& item : values)
            if (!validateValue(item, error, 0)) return false;
        return true;
    }

    bool validateStatement(const Statement& statement) {
        std::string error;
        auto value = [&](std::string_view expression) {
            return expression.empty() || validateValue(expression, error, 0);
        };
        auto condition = [&](std::string_view expression) {
            return expression.empty() || validateCondition(expression, error, 0);
        };
        bool valid = true;
        switch (statement.type) {
            case StatementType::Set:
                valid = validateAssignmentValue(statement.expression, error);
                break;
            case StatementType::SeedRandomStream:
                valid = value(statement.target) && value(statement.expression);
                break;
            case StatementType::EnterRoom: {
                const auto expr = trimText(statement.expression);
                if (expr.size() >= 2 && expr.front() == '(' && expr.back() == ')')
                    valid = validatePair(expr, error);
                else valid = value(expr);
                break;
            }
            case StatementType::SetLight:
            case StatementType::SetBeam:
            case StatementType::CreateSprite:
            case StatementType::Add:
            case StatementType::Subtract:
            case StatementType::Broadcast:
            case StatementType::LoopTimes:
            case StatementType::Wait:
            case StatementType::Return:
            case StatementType::PlaySound:
            case StatementType::SetScreenOpacity:
            case StatementType::MoveEntityInput:
                valid = value(statement.expression);
                break;
            case StatementType::SetEntityPath:
                valid = value(statement.property);
                break;
            case StatementType::TweenEntity:
                valid = validatePair(statement.expression, error) &&
                        value(statement.secondaryExpression) && value(statement.detailExpression);
                break;
            case StatementType::MoveSprite:
                valid = validatePair(statement.expression, error);
                break;
            case StatementType::SetSprite:
                if (startsWith(statement.target, "sprite ") || startsWith(statement.target, "entity ") ||
                    startsWith(statement.target, "object "))
                    valid = value(statement.target);
                if (valid && (statement.property == "position" || statement.property == "size"))
                    valid = validatePair(statement.expression, error);
                else if (valid && (statement.property == "x-coordinate" || statement.property == "y-coordinate" ||
                                   statement.property == "rotation" || statement.property == "speed" ||
                                   statement.property == "texture" || statement.property == "visible" ||
                                   statement.property == "visibility" || statement.property == "health" ||
                                   statement.property == "max_health" || statement.property == "kind" ||
                                   statement.property == "team"))
                    valid = value(statement.expression);
                break;
            case StatementType::SetEntityProperty:
                if (statement.property == "velocity")
                    valid = validatePair(statement.expression, error);
                else if (statement.property == "velocity_x" || statement.property == "velocity_y" ||
                         statement.property == "gravity_scale" || statement.property == "interaction_range")
                    valid = value(statement.expression);
                else if (statement.property == "hitbox")
                    valid = validatePair(statement.expression, error, true);
                break;
            case StatementType::AddWaveLayer: {
                static const std::regex layerArguments(
                    R"ARGS(^(?:frequency\s+(.+?)\s+)?amplitude\s+(.+?)(?:\s+phase\s+(.+?))?(?:\s+seed\s+(.+?))?\s*$)ARGS",
                    std::regex::icase);
                std::smatch match;
                if (!std::regex_match(statement.expression, match, layerArguments)) {
                    error = "Wave layer parameters could not be read.";
                    valid = false;
                } else {
                    for (int capture = 1; capture <= 4 && valid; ++capture) {
                        if (match[capture].matched)
                            valid = value(trimText(match[capture].str()));
                    }
                }
                break;
            }
            case StatementType::If:
            case StatementType::While:
                valid = condition(statement.expression);
                break;
            case StatementType::FadeScreen:
                if (statement.property == "to_opacity")
                    valid = value(statement.expression) && value(statement.secondaryExpression);
                else {
                    static const std::regex durationPattern(
                        R"EXPR(^\s*(.+?)\s*(milliseconds?|msecs?|ms|seconds?|secs?|s|ticks?|tick|minutes?|mins?|m|hours?|hrs?|h)\s*$)EXPR",
                        std::regex::icase);
                    std::smatch match;
                    if (std::regex_match(statement.expression, match, durationPattern))
                        valid = value(match[1].str());
                    else { error = "A screen fade duration needs a value and a time unit."; valid = false; }
                }
                break;
            case StatementType::ShakeScreen: {
                static const std::regex durationPattern(
                    R"EXPR(^\s*(.+?)\s*(milliseconds?|msecs?|ms|seconds?|secs?|s|ticks?|tick|minutes?|mins?|m|hours?|hrs?|h)\s*$)EXPR",
                    std::regex::icase);
                std::smatch match;
                if (std::regex_match(statement.expression, match, durationPattern))
                    valid = value(match[1].str()) && value(statement.secondaryExpression);
                else { error = "A screen shake duration needs a value and a time unit."; valid = false; }
                break;
            }
            default:
                break;
        }
        if (!valid) {
            addDiagnostic(statement.source, statement.line, statement.sourceLineText,
                          error.empty() ? "The expression is incomplete or invalid." : error);
            return false;
        }
        return true;
    }

    void validateStatements(const std::vector<Statement>& statements) {
        for (const auto& statement : statements) {
            (void)validateStatement(statement);
            validateStatements(statement.body);
            validateStatements(statement.elseBody);
        }
    }
};

} // namespace

std::vector<Diagnostic> validateScriptProgramExpressions(const ScriptProgram& program) {
    return ExpressionValidator(program).run();
}

} // namespace cx
 || first == '^' || first == '@'))
        return false;

    for (std::size_t i = 1; i < name.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(name[i]);
        if (std::isalnum(ch) || ch == '_' || ch == ':') continue;
        // Runtime::resolveVariableName expands %{name}% inside a variable name
        // before looking up the resulting global/local/list key.
        if (ch == '%' && i + 1 < name.size() && name[i + 1] == '{') {
            const auto end = name.find("}%", i + 2);
            if (end == std::string::npos || end == i + 2 ||
                !validVariableToken(std::string_view(name).substr(i + 2, end - i - 2), nesting + 1))
                return false;
            i = end + 1; // Skip the closing brace and percent marker.
            continue;
        }
        return false;
    }
    return true;
}

bool isLoopAlias(std::string_view raw) {
    std::string value = lowerText(trimText(raw));
    if (startsWith(value, "the ")) value = trimText(std::string_view(value).substr(4));
    std::replace(value.begin(), value.end(), '-', ' ');
    value = trimText(value);
    return value == "loop number" || value == "loop counter" ||
           value == "loop iteration" || value == "loop value" || value == "loop index";
}

std::size_t matchingBrace(std::string_view text, std::size_t opening) {
    if (opening >= text.size() || text[opening] != '{') return std::string_view::npos;
    int depth = 0;
    bool quoted = false;
    bool escaped = false;
    for (std::size_t i = opening; i < text.size(); ++i) {
        const char ch = text[i];
        if (escaped) { escaped = false; continue; }
        if (ch == '\\' && quoted) { escaped = true; continue; }
        if (ch == '"') { quoted = !quoted; continue; }
        if (quoted) continue;
        if (ch == '{') ++depth;
        else if (ch == '}' && --depth == 0) return i;
    }
    return std::string_view::npos;
}

bool balancedExpression(std::string_view expression, std::string& error) {
    int braces = 0, parentheses = 0, brackets = 0;
    bool quoted = false, escaped = false;
    for (const char ch : expression) {
        if (escaped) { escaped = false; continue; }
        if (ch == '\\' && quoted) { escaped = true; continue; }
        if (ch == '"') { quoted = !quoted; continue; }
        if (quoted) continue;
        if (ch == '{') ++braces;
        else if (ch == '}') {
            if (--braces < 0) { error = "There is a closing brace without a matching opening brace."; return false; }
        } else if (ch == '(') ++parentheses;
        else if (ch == ')') {
            if (--parentheses < 0) { error = "There is a closing parenthesis without a matching opening parenthesis."; return false; }
        } else if (ch == '[') ++brackets;
        else if (ch == ']') {
            if (--brackets < 0) { error = "There is a closing bracket without a matching opening bracket."; return false; }
        }
    }
    if (quoted) { error = "A quoted text value is missing its closing double quote."; return false; }
    if (braces != 0) { error = "A variable reference has an unmatched brace."; return false; }
    if (parentheses != 0) { error = "A grouped expression or function call has an unmatched parenthesis."; return false; }
    if (brackets != 0) { error = "An expression has an unmatched square bracket."; return false; }
    return true;
}

std::optional<std::size_t> findTopLevel(std::string_view expression,
                                        const std::vector<std::string_view>& tokens) {
    const std::string lowered = lowerText(expression);
    bool quoted = false, escaped = false;
    int braces = 0, parentheses = 0, brackets = 0;
    for (std::size_t i = 0; i < lowered.size(); ++i) {
        const char ch = expression[i];
        if (escaped) { escaped = false; continue; }
        if (ch == '\\' && quoted) { escaped = true; continue; }
        if (ch == '"') { quoted = !quoted; continue; }
        if (quoted) continue;
        if (ch == '{') { ++braces; continue; }
        if (ch == '}' && braces > 0) { --braces; continue; }
        if (braces > 0) continue;
        if (ch == '(') { ++parentheses; continue; }
        if (ch == ')' && parentheses > 0) { --parentheses; continue; }
        if (parentheses > 0) continue;
        if (ch == '[') { ++brackets; continue; }
        if (ch == ']' && brackets > 0) { --brackets; continue; }
        if (brackets > 0) continue;
        for (const auto token : tokens) {
            if (i + token.size() > lowered.size() ||
                lowered.compare(i, token.size(), lowerText(token)) != 0) continue;
            // "Or" is part of the comparison phrases "greater than or equal to"
            // and "less than or equal to", not a boolean separator.
            if (lowerText(token) == " or ") {
                const auto prefix = lowerText(expression.substr(0, i));
                const auto suffix = lowerText(expression.substr(i + token.size()));
                if ((prefix.ends_with("greater than") || prefix.ends_with("less than")) &&
                    startsWith(suffix, "equal to ")) continue;
            }
            return i;
        }
    }
    return std::nullopt;
}

std::vector<std::string> splitTopLevel(std::string_view text, char separator = ',') {
    std::vector<std::string> parts;
    std::size_t start = 0;
    bool quoted = false, escaped = false;
    int braces = 0, parentheses = 0, brackets = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i < text.size()) {
            const char ch = text[i];
            if (escaped) { escaped = false; continue; }
            if (ch == '\\' && quoted) { escaped = true; continue; }
            if (ch == '"') { quoted = !quoted; continue; }
            if (!quoted) {
                if (ch == '{') ++braces;
                else if (ch == '}' && braces > 0) --braces;
                else if (ch == '(') ++parentheses;
                else if (ch == ')' && parentheses > 0) --parentheses;
                else if (ch == '[') ++brackets;
                else if (ch == ']' && brackets > 0) --brackets;
                if (ch != separator || braces != 0 || parentheses != 0 || brackets != 0) continue;
            } else continue;
        }
        parts.push_back(trimText(text.substr(start, i - start)));
        start = i + 1;
    }
    return parts;
}

std::string stripOuterParentheses(std::string expression) {
    expression = trimText(expression);
    while (expression.size() >= 2 && expression.front() == '(' && expression.back() == ')') {
        bool quoted = false, escaped = false, wrapsAll = true;
        int depth = 0;
        for (std::size_t i = 0; i < expression.size(); ++i) {
            const char ch = expression[i];
            if (escaped) { escaped = false; continue; }
            if (ch == '\\' && quoted) { escaped = true; continue; }
            if (ch == '"') { quoted = !quoted; continue; }
            if (quoted) continue;
            if (ch == '(') ++depth;
            else if (ch == ')') --depth;
            if (depth == 0 && i + 1 < expression.size()) { wrapsAll = false; break; }
        }
        if (!wrapsAll) break;
        expression = trimText(std::string_view(expression).substr(1, expression.size() - 2));
    }
    return expression;
}

std::optional<std::size_t> findArithmeticSplit(std::string_view text) {
    bool quoted = false, escaped = false;
    int braces = 0, parentheses = 0;
    std::optional<std::size_t> addSubtract, multiplyDivide, exponent;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if (escaped) { escaped = false; continue; }
        if (ch == '\\' && quoted) { escaped = true; continue; }
        if (ch == '"') { quoted = !quoted; continue; }
        if (quoted) continue;
        if (ch == '{') { ++braces; continue; }
        if (ch == '}' && braces > 0) { --braces; continue; }
        if (braces > 0) continue;
        if (ch == '(') { ++parentheses; continue; }
        if (ch == ')' && parentheses > 0) { --parentheses; continue; }
        if (parentheses > 0) continue;
        if (ch != '+' && ch != '-' && ch != '*' && ch != '/' && ch != '%' && ch != '^') continue;
        if (i == 0) continue;
        std::size_t previous = i;
        while (previous > 0 && std::isspace(static_cast<unsigned char>(text[previous - 1]))) --previous;
        if (previous == 0) continue;
        const char before = text[previous - 1];
        if (before == '+' || before == '-' || before == '*' || before == '/' ||
            before == '%' || before == '^' || before == '(') continue;
        if (ch == '+' || ch == '-') addSubtract = i;
        else if (ch == '^') { if (!exponent) exponent = i; }
        else multiplyDivide = i;
    }
    return addSubtract ? addSubtract : (multiplyDivide ? multiplyDivide : exponent);
}

const std::vector<std::string_view>& comparisonTokens() {
    static const std::vector<std::string_view> tokens = {
        " is greater than or equal to ", " is less than or equal to ",
        " greater than or equal to ", " less than or equal to ",
        " is not equal to ", " does not equal ", " is not in ",
        " is greater than ", " is higher than ", " is bigger than ", " is larger than ",
        " are greater than ", " are more than ", " are higher than ", " are bigger than ", " are larger than ",
        " is less than ", " is lower than ", " is smaller than ",
        " are less than ", " are lower than ", " are smaller than ",
        " is more than ", " is at least ", " is at most ", " is above ", " is below ",
        " greater than ", " higher than ", " bigger than ", " larger than ", " less than ",
        " lower than ", " smaller than ", " more than ", " at least ", " at most ", " above ", " below ",
        " is equal to ", " equal to ", " is in ", " in ", " is not ", " does not contain ",
        " contains ", " equals ", " >= ", " <= ", " != ", " == ", " > ", " < ", " is "
    };
    return tokens;
}

bool isNumberLiteral(std::string_view text) {
    const std::string value = trimText(text);
    if (value.empty()) return false;
    try {
        std::size_t consumed = 0;
        (void)std::stod(value, &consumed);
        return consumed == value.size();
    } catch (...) { return false; }
}

bool isListWildcard(std::string_view expression) {
    const std::string value = trimText(expression);
    return value.size() >= 4 && value.front() == '{' && value.back() == '}' &&
           value.find("::*") != std::string::npos;
}

class ExpressionValidator {
public:
    explicit ExpressionValidator(const ScriptProgram& program) : program_(program) {}

    std::vector<Diagnostic> run() {
        validateStatements(program_.bootstrap);
        for (const auto& handler : program_.handlers) validateStatements(handler.body);
        for (const auto& [name, function] : program_.functions) {
            (void)name;
            for (const auto& parameter : function.parameters) {
                if (!parameter.hasDefault) continue;
                std::string error;
                if (!validateValue(parameter.defaultExpression, error, 0))
                    addDiagnostic(function.file, function.line, function.name,
                                  "Invalid default expression: " + error);
            }
            validateStatements(function.body);
        }
        return std::move(diagnostics_);
    }

private:
    const ScriptProgram& program_;
    std::vector<Diagnostic> diagnostics_;

    void addDiagnostic(const std::filesystem::path& file, int line,
                       std::string_view source, std::string message) {
        diagnostics_.emplace_back(false, file, line,
            "Invalid expression: " + std::move(message),
            "Complete the value or condition expression. Quote multi-word text, balance each delimiter, and check function names and argument lists.",
            1, static_cast<int>(std::max<std::size_t>(1, source.size())), std::string(source));
    }

    bool validateQuoted(std::string_view expression, std::string& error, int depth) {
        if (expression.size() < 2 || expression.front() != '"' || expression.back() != '"') {
            error = "A quoted text value is missing its closing double quote.";
            return false;
        }
        const auto inside = expression.substr(1, expression.size() - 2);
        bool escaped = false;
        for (std::size_t i = 0; i < inside.size(); ++i) {
            const char ch = inside[i];
            if (escaped) { escaped = false; continue; }
            if (ch == '\\') { escaped = true; continue; }
            if (ch == '{') {
                const auto end = matchingBrace(inside, i);
                if (end == std::string_view::npos) continue;
                if (!validVariableToken(inside.substr(i + 1, end - i - 1))) {
                    error = "A text interpolation contains an invalid variable reference.";
                    return false;
                }
                i = end;
            } else if (ch == '%') {
                const auto end = inside.find('%', i + 1);
                if (end == std::string_view::npos || end == i + 1) continue;
                const auto token = trimText(inside.substr(i + 1, end - i - 1));
                if (token.size() >= 2 && token.front() == '{' && token.back() == '}') {
                    if (!validVariableToken(std::string_view(token).substr(1, token.size() - 2))) {
                        error = "A text interpolation contains an invalid variable reference.";
                        return false;
                    }
                } else if (lowerText(token) != "loop-number" && lowerText(token) != "loop-value" &&
                           lowerText(token) != "loop-index" && !isLoopAlias(token)) {
                    if (!validateValue(token, error, depth + 1)) return false;
                }
                i = end;
            }
        }
        return true;
    }

    bool validateValue(std::string_view raw, std::string& error, int depth) {
        if (depth > 64) { error = "Expression nesting exceeds 64 levels."; return false; }
        const std::string expression = trimText(raw);
        if (expression.empty()) { error = "A value is missing after the command or operator."; return false; }
        if (!balancedExpression(expression, error)) return false;
        if (expression.front() == '"' || expression.back() == '"')
            return validateQuoted(expression, error, depth);
        if (expression.front() == '*' || expression.front() == '/' ||
            expression.front() == '%' || expression.front() == '^') {
            error = "An arithmetic expression cannot begin with this operator.";
            return false;
        }

        const std::string stripped = stripOuterParentheses(expression);
        if (stripped != expression) return validateValue(stripped, error, depth + 1);

        if (expression.front() == '{' && expression.back() == '}' &&
            matchingBrace(expression, 0) == expression.size() - 1) {
            if (!validVariableToken(std::string_view(expression).substr(1, expression.size() - 2))) {
                error = "The variable reference has an invalid name.";
                return false;
            }
            return true;
        }

        const std::string lowered = lowerText(expression);
        if (lowered == "true" || lowered == "false" || lowered == "none" ||
            lowered == "null" || lowered == "loop-number" || lowered == "loop-value" ||
            lowered == "loop-index" || isLoopAlias(lowered) || isNumberLiteral(expression))
            return true;

        static const std::regex objectProperty(
            R"EXPR(^\s*(?:the\s+)?(x-coordinate|y-coordinate|x|y|width|height|texture|rotation|speed|visible|visibility|health|max(?:imum)?[ _-]health|kind|team)\s+of\s+(?:(?:sprite|entity|object)\s+)?(.+?)\s*$)EXPR",
            std::regex::icase);
        std::smatch match;
        if (std::regex_match(expression, match, objectProperty))
            return validateValue(match[2].str(), error, depth + 1);

        static const std::regex objectReference(
            R"EXPR(^\s*(sprite|entity|object)\s+(.+?)\s*$)EXPR", std::regex::icase);
        if (std::regex_match(expression, match, objectReference))
            return validateValue(match[2].str(), error, depth + 1);

        static const std::array<std::string_view, 30> naturalPrefixes{{
            "the absolute value of ", "absolute value of ", "the square root of ", "square root of ",
            "the floor of ", "floor of ", "the ceiling of ", "ceiling of ", "the sine of ", "sine of ",
            "the cosine of ", "cosine of ", "the tangent of ", "tangent of ", "the square of ", "square of ",
            "the average of ", "average of ", "the mean of ", "mean of ", "the median of ", "median of ",
            "the sum of ", "sum of ", "the product of ", "product of ", "the minimum of ", "minimum of ",
            "the maximum of ", "maximum of "
        }};
        for (const auto prefix : naturalPrefixes) {
            if (!startsWith(expression, prefix)) continue;
            const auto operand = trimText(std::string_view(expression).substr(prefix.size()));
            if (operand.empty()) { error = "A natural math expression needs a value."; return false; }
            return validateValue(operand, error, depth + 1);
        }

        if (startsWith(expression, "clamp ")) {
            const auto operands = trimText(std::string_view(expression).substr(6));
            const auto between = findTopLevel(operands, {" between "});
            if (!between) { error = "Use clamp value between minimum and maximum."; return false; }
            const auto value = trimText(std::string_view(operands).substr(0, *between));
            const auto bounds = trimText(std::string_view(operands).substr(*between + 9));
            const auto andPosition = findTopLevel(bounds, {" and "});
            if (!andPosition) { error = "A natural clamp expression needs and between its minimum and maximum."; return false; }
            const auto minimum = trimText(std::string_view(bounds).substr(0, *andPosition));
            const auto maximum = trimText(std::string_view(bounds).substr(*andPosition + 5));
            return validateValue(value, error, depth + 1) &&
                   validateValue(minimum, error, depth + 1) &&
                   validateValue(maximum, error, depth + 1);
        }

        static const std::regex naturalRound(
            R"EXPR(^round\s+(.+?)\s+to\s+(-?\d+)\s+decimal\s+places?$)EXPR", std::regex::icase);
        if (std::regex_match(expression, match, naturalRound))
            return validateValue(match[1].str(), error, depth + 1);
        if (startsWith(expression, "round "))
            return validateValue(trimText(std::string_view(expression).substr(6)), error, depth + 1);

        std::string randomText = expression;
        const auto streamClause = findTopLevel(randomText, {" using random stream "});
        if (streamClause) {
            const auto stream = trimText(std::string_view(randomText).substr(*streamClause + 21));
            randomText = trimText(std::string_view(randomText).substr(0, *streamClause));
            if (stream.empty()) { error = "The random stream name is missing after using random stream."; return false; }
            if (!validateValue(stream, error, depth + 1)) return false;
        }
        static const std::array<std::string_view, 8> randomPrefixes{{
            "a random integer between ", "random integer between ",
            "a random integer from ", "random integer from ",
            "a random number between ", "random number between ",
            "a random number from ", "random number from "
        }};
        for (const auto prefix : randomPrefixes) {
            if (!startsWith(randomText, prefix)) continue;
            const bool between = prefix.find("between") != std::string_view::npos;
            const auto bounds = trimText(std::string_view(randomText).substr(prefix.size()));
            const auto separator = findTopLevel(bounds, {between ? " and " : " to "});
            if (!separator) {
                error = between ? "A random between expression needs and between its two bounds."
                                 : "A random from expression needs to between its two bounds.";
                return false;
            }
            const auto first = trimText(std::string_view(bounds).substr(0, *separator));
            const auto second = trimText(std::string_view(bounds).substr(*separator + (between ? 5 : 4)));
            return validateValue(first, error, depth + 1) && validateValue(second, error, depth + 1);
        }
        static const std::array<std::string_view, 8> randomItemPrefixes{{
            "a random item out of ", "random item out of ", "a random item of ", "random item of ",
            "a random element out of ", "random element out of ", "a random element of ", "random element of "
        }};
        for (const auto prefix : randomItemPrefixes) {
            if (!startsWith(randomText, prefix)) continue;
            const auto list = trimText(std::string_view(randomText).substr(prefix.size()));
            if (!isListWildcard(list)) {
                error = "A random item or element expression needs a list variable ending in ::*.";
                return false;
            }
            return validateValue(list, error, depth + 1);
        }

        if (findTopLevel(expression, comparisonTokens()))
            return validateCondition(expression, error, depth + 1);

        if (const auto arithmetic = findArithmeticSplit(expression)) {
            const auto left = trimText(std::string_view(expression).substr(0, *arithmetic));
            const auto right = trimText(std::string_view(expression).substr(*arithmetic + 1));
            if (right.empty() && expression.size() > 1) {
                error = "The expression ends with an arithmetic operator and is missing its right-hand value.";
                return false;
            }
            if (left.empty()) {
                error = "An arithmetic expression cannot begin with this operator.";
                return false;
            }
            if (right.empty() || (right.size() == 1 &&
                (right.front() == '+' || right.front() == '-' || right.front() == '*' ||
                 right.front() == '/' || right.front() == '%' || right.front() == '^'))) {
                error = "The expression ends with an arithmetic operator and is missing its right-hand value.";
                return false;
            }
            return validateValue(left, error, depth + 1) && validateValue(right, error, depth + 1);
        }

        const auto openParen = expression.find('(');
        if (openParen != std::string::npos && expression.back() == ')') {
            const std::string function = lowerText(trimText(std::string_view(expression).substr(0, openParen)));
            if (!isIdentifier(function)) {
                error = "The text before a function call opening parenthesis must be a function name.";
                return false;
            }
            auto arguments = splitTopLevel(std::string_view(expression).substr(openParen + 1, expression.size() - openParen - 2));
            if (arguments.size() == 1 && arguments.front().empty()) arguments.clear();
            if (std::any_of(arguments.begin(), arguments.end(), [](const std::string& item) { return item.empty(); })) {
                error = "A function argument is empty. Check the commas and closing parenthesis.";
                return false;
            }
            const auto custom = program_.functions.find(function);
            if (custom != program_.functions.end()) {
                const auto& definition = custom->second;
                const auto required = static_cast<std::size_t>(std::count_if(
                    definition.parameters.begin(), definition.parameters.end(),
                    [](const ScriptParameter& parameter) { return !parameter.hasDefault; }));
                if (arguments.size() < required || arguments.size() > definition.parameters.size()) {
                    error = "Function " + function + " has the wrong number of arguments.";
                    return false;
                }
            } else if (!validateBuiltinArity(function, arguments.size(), error)) {
                return false;
            }
            for (const auto& argument : arguments)
                if (!validateValue(argument, error, depth + 1)) return false;
            return true;
        }

        if (expression.find_first_of(" \t\r\n") != std::string::npos) {
            error = "Unquoted text with spaces (" + expression + ") is not a valid expression. Enclose multi-word text in double quotes.";
            return false;
        }
        if (expression.find_first_of("{}") != std::string::npos) {
            error = "Variables must be written as {name}, and text containing variables must be inside quotes.";
            return false;
        }
        return true;
    }

    bool validateBuiltinArity(const std::string& function, std::size_t count, std::string& error) const {
        static const std::vector<std::string> builtins = {
            "abs", "absolute", "sqrt", "floor", "ceil", "ceiling", "round", "exp", "ln", "log", "log10",
            "root", "pow", "factorial", "combinations", "permutations", "tobase", "frombase", "formatnumber",
            "concat", "min", "max", "mean", "median", "sum", "product", "mod", "isnan", "isfinite",
            "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sin_radians", "cos_radians",
            "tan_radians", "sine", "noise2d", "fbm2d", "random_float", "random_int", "random_choice",
            "clamp", "lerp", "square"
        };
        if (std::find(builtins.begin(), builtins.end(), function) == builtins.end()) {
            error = "Unknown function " + function + ". Check the spelling or define it with a function declaration.";
            return false;
        }
        const auto exact = [&](std::size_t expected) {
            if (count == expected) return true;
            error = "Function " + function + " expects " + std::to_string(expected) + " argument(s).";
            return false;
        };
        if (function == "random_float" || function == "isnan" || function == "isfinite" ||
            function == "abs" || function == "absolute" || function == "sqrt" || function == "floor" ||
            function == "ceil" || function == "ceiling" || function == "exp" || function == "ln" ||
            function == "factorial" || function == "sin" || function == "cos" || function == "tan" ||
            function == "asin" || function == "acos" || function == "atan" || function == "sin_radians" ||
            function == "cos_radians" || function == "tan_radians" || function == "sine" || function == "square")
            return exact(1);
        if (function == "random_int") return exact(3);
        if (function == "random_choice") {
            if (count >= 2 && count <= 257) return true;
            error = "random_choice needs a stream and between one and 256 options.";
            return false;
        }
        if (function == "lerp" || function == "clamp") return exact(3);
        if (function == "frombase" || function == "mod" || function == "atan2" ||
            function == "root" || function == "pow" || function == "combinations" ||
            function == "permutations" || function == "tobase" || function == "noise2d")
            return exact(2);
        if (function == "formatnumber" || function == "round" || function == "log" || function == "log10") {
            if (count == 1 || count == 2) return true;
            error = "Function " + function + " expects one or two arguments.";
            return false;
        }
        if (function == "concat") return true;
        if (function == "min" || function == "max" || function == "mean" || function == "median" ||
            function == "sum" || function == "product" || function == "fbm2d") {
            if (count >= 1) return true;
            error = "Function " + function + " needs at least one argument.";
            return false;
        }
        return true;
    }

    bool validateCondition(std::string_view raw, std::string& error, int depth) {
        if (depth > 64) { error = "Condition nesting exceeds 64 levels."; return false; }
        const std::string original = trimText(raw);
        if (original.empty()) { error = "The condition is empty."; return false; }
        if (!balancedExpression(original, error)) return false;
        const std::string expression = stripOuterParentheses(original);
        std::smatch match;

        static const std::regex keyState(
            R"EXPR(^key\s+"?([A-Za-z0-9_]+)"?\s+is\s+(not\s+)?(pressed|down|up)$)EXPR", std::regex::icase);
        if (std::regex_match(expression, match, keyState)) {
            if (!isSupportedEventKeyName(match[1].str())) {
                error = "Unknown key name " + match[1].str() + " in held-key condition.";
                return false;
            }
            return true;
        }
        static const std::regex mouseButton(
            R"EXPR(^mouse\s+button\s+"?([A-Za-z0-9_]+)"?\s+is\s+(not\s+)?(down|held)$)EXPR", std::regex::icase);
        if (std::regex_match(expression, match, mouseButton)) {
            const auto button = canonicalMouseButton(match[1].str());
            if (button != "LEFT" && button != "RIGHT" && button != "MIDDLE" &&
                button != "EXTRA1" && button != "EXTRA2") {
                error = "Unknown mouse button " + match[1].str() + " in held-button condition.";
                return false;
            }
            return true;
        }
        static const std::regex mouseOver(
            R"EXPR(^mouse\s+cursor\s+is\s+over\s+button\s+"([^"\n]+)"$)EXPR", std::regex::icase);
        if (std::regex_match(expression, mouseOver)) return true;
        static const std::regex entityTag(
            R"EXPR(^\s*entity\s+"([^"\n]+)"\s+has\s+tag\s+"([^"\n]+)"\s*$)EXPR", std::regex::icase);
        if (std::regex_match(expression, entityTag)) return true;
        static const std::regex entityKind(
            R"EXPR(^\s*entity\s+"([^"\n]+)"\s+(kind|team)\s+is\s+"([^"\n]+)"\s*$)EXPR", std::regex::icase);
        if (std::regex_match(expression, entityKind)) return true;
        static const std::regex focused(
            R"EXPR(^\s*entity\s+"([^"\n]+)"\s+is\s+focused\s+on\s+entity\s+"([^"\n]+)"\s*$)EXPR", std::regex::icase);
        if (std::regex_match(expression, focused)) return true;
        static const std::regex overlap(
            R"EXPR(^\s*(?:entity|sprite)\s+"([^"\n]+)"\s+(?:overlaps|collides\s+with)\s+(?:entity|sprite)\s+"([^"\n]+)"\s*$)EXPR", std::regex::icase);
        if (std::regex_match(expression, overlap)) return true;
        static const std::regex proximity(
            R"EXPR(^\s*entity\s+"([^"\n]+)"\s+is\s+within\s+(.+?)\s+pixels\s+of\s+entity\s+"([^"\n]+)"\s*$)EXPR", std::regex::icase);
        if (std::regex_match(expression, match, proximity))
            return validateValue(match[2].str(), error, depth + 1);

        static const std::regex between(
            R"EXPR(^(.+?)\s+is\s+(not\s+)?between\s+(.+)$)EXPR", std::regex::icase);
        if (std::regex_match(expression, match, between)) {
            const auto bounds = trimText(match[3].str());
            const auto separator = findTopLevel(bounds, {" and "});
            if (!separator) { error = "A between condition needs two bounds separated by and."; return false; }
            return validateValue(match[1].str(), error, depth + 1) &&
                   validateValue(std::string_view(bounds).substr(0, *separator), error, depth + 1) &&
                   validateValue(std::string_view(bounds).substr(*separator + 5), error, depth + 1);
        }
        static const std::regex predicate(
            R"EXPR(^(.+?)\s+is\s+(not\s+)?(even|odd|positive|negative|zero|a\s+number|number|a\s+text|text|a\s+string|string|a\s+boolean|boolean|empty|a\s+list|list)$)EXPR",
            std::regex::icase);
        if (std::regex_match(expression, match, predicate)) {
            const auto subject = trimText(match[1].str());
            return validateValue(subject, error, depth + 1);
        }
        static const std::regex setState(R"EXPR(^(.+?)\s+is\s+(not\s+)?set$)EXPR", std::regex::icase);
        if (std::regex_match(expression, match, setState))
            return validateValue(match[1].str(), error, depth + 1);

        const std::string lowered = lowerText(expression);
        if (const auto position = findTopLevel(expression, {" or "})) {
            const auto left = trimText(std::string_view(expression).substr(0, *position));
            const auto right = trimText(std::string_view(expression).substr(*position + 4));
            const bool comparisonGlue = (lowerText(left).ends_with("greater than") ||
                lowerText(left).ends_with("less than")) && startsWith(right, "equal to ");
            if (!comparisonGlue) {
                if (left.empty() || right.empty()) { error = "A logical or condition is missing one side."; return false; }
                return validateCondition(left, error, depth + 1) && validateCondition(right, error, depth + 1);
            }
        }
        if (const auto position = findTopLevel(expression, {" and "})) {
            const auto left = trimText(std::string_view(expression).substr(0, *position));
            const auto right = trimText(std::string_view(expression).substr(*position + 5));
            if (left.empty() || right.empty()) { error = "A logical and condition is missing one side."; return false; }
            return validateCondition(left, error, depth + 1) && validateCondition(right, error, depth + 1);
        }
        if (startsWith(lowered, "not ")) {
            const auto operand = trimText(std::string_view(expression).substr(4));
            if (operand.empty()) { error = "The not condition needs another condition."; return false; }
            return validateCondition(operand, error, depth + 1);
        }
        if (const auto comparison = findTopLevel(expression, comparisonTokens())) {
            std::string_view token;
            for (const auto candidate : comparisonTokens()) {
                if (*comparison + candidate.size() <= expression.size() &&
                    lowerText(std::string_view(expression).substr(*comparison, candidate.size())) == lowerText(candidate)) {
                    token = candidate; break;
                }
            }
            if (token.empty()) { error = "The comparison operator could not be parsed."; return false; }
            const auto left = trimText(std::string_view(expression).substr(0, *comparison));
            const auto right = trimText(std::string_view(expression).substr(*comparison + token.size()));
            if (left.empty() || right.empty()) { error = "A comparison is missing its left or right value."; return false; }
            return validateValue(left, error, depth + 1) && validateValue(right, error, depth + 1);
        }
        return validateValue(expression, error, depth + 1);
    }

    bool validatePair(std::string_view raw, std::string& error, bool encoded = false) {
        const auto value = trimText(raw);
        if (encoded) {
            const auto split = value.find('|');
            if (split == std::string::npos) { error = "The encoded coordinate pair is incomplete."; return false; }
            return validatePair(std::string_view(value).substr(0, split), error) &&
                   validatePair(std::string_view(value).substr(split + 1), error);
        }
        std::string pair = value;
        if (pair.size() >= 2 && pair.front() == '(' && pair.back() == ')')
            pair = trimText(std::string_view(pair).substr(1, pair.size() - 2));
        const auto parts = splitTopLevel(pair);
        if (parts.size() != 2 || parts[0].empty() || parts[1].empty()) {
            error = "A coordinate or size pair needs exactly two values separated by a comma.";
            return false;
        }
        return validateValue(parts[0], error, 0) && validateValue(parts[1], error, 0);
    }

    bool validateCountedRandom(std::string_view raw, std::string& error) {
        const std::string expression = trimText(raw);
        static const std::array<std::pair<std::string_view, std::string_view>, 8> forms{{
            {" random integer between ", "between"}, {" random integers between ", "between"},
            {" random number between ", "between"}, {" random numbers between ", "between"},
            {" random integer from ", "from"}, {" random integers from ", "from"},
            {" random number from ", "from"}, {" random numbers from ", "from"}
        }};
        for (const auto& [phrase, rangeKind] : forms) {
            const auto position = findTopLevel(expression, {phrase});
            if (!position) continue;
            const auto count = trimText(std::string_view(expression).substr(0, *position));
            if (count.empty() || lowerText(count) == "a" || lowerText(count) == "an") continue;
            const auto rest = trimText(std::string_view(expression).substr(*position + phrase.size()));
            const bool numberForm = phrase.find("number") != std::string_view::npos;
            const auto scalar = std::string(numberForm ? "a random number " : "a random integer ") +
                                std::string(rangeKind) + " " + rest;
            return validateValue(count, error, 0) && validateValue(scalar, error, 0);
        }
        return false;
    }

    bool validateAssignmentValue(std::string_view raw, std::string& error) {
        if (validateCountedRandom(raw, error)) return true;
        const auto values = splitTopLevel(raw);
        if (values.empty()) { error = "The assignment has no value."; return false; }
        for (const auto& item : values)
            if (!validateValue(item, error, 0)) return false;
        return true;
    }

    bool validateStatement(const Statement& statement) {
        std::string error;
        auto value = [&](std::string_view expression) {
            return expression.empty() || validateValue(expression, error, 0);
        };
        auto condition = [&](std::string_view expression) {
            return expression.empty() || validateCondition(expression, error, 0);
        };
        bool valid = true;
        switch (statement.type) {
            case StatementType::Set:
                valid = validateAssignmentValue(statement.expression, error);
                break;
            case StatementType::SeedRandomStream:
                valid = value(statement.target) && value(statement.expression);
                break;
            case StatementType::EnterRoom: {
                const auto expr = trimText(statement.expression);
                if (expr.size() >= 2 && expr.front() == '(' && expr.back() == ')')
                    valid = validatePair(expr, error);
                else valid = value(expr);
                break;
            }
            case StatementType::SetLight:
            case StatementType::SetBeam:
            case StatementType::CreateSprite:
            case StatementType::Add:
            case StatementType::Subtract:
            case StatementType::Broadcast:
            case StatementType::LoopTimes:
            case StatementType::Wait:
            case StatementType::Return:
            case StatementType::PlaySound:
            case StatementType::SetScreenOpacity:
            case StatementType::MoveEntityInput:
                valid = value(statement.expression);
                break;
            case StatementType::SetEntityPath:
                valid = value(statement.property);
                break;
            case StatementType::TweenEntity:
                valid = validatePair(statement.expression, error) &&
                        value(statement.secondaryExpression) && value(statement.detailExpression);
                break;
            case StatementType::MoveSprite:
                valid = validatePair(statement.expression, error);
                break;
            case StatementType::SetSprite:
                if (startsWith(statement.target, "sprite ") || startsWith(statement.target, "entity ") ||
                    startsWith(statement.target, "object "))
                    valid = value(statement.target);
                if (valid && (statement.property == "position" || statement.property == "size"))
                    valid = validatePair(statement.expression, error);
                else if (valid && (statement.property == "x-coordinate" || statement.property == "y-coordinate" ||
                                   statement.property == "rotation" || statement.property == "speed" ||
                                   statement.property == "texture" || statement.property == "visible" ||
                                   statement.property == "visibility" || statement.property == "health" ||
                                   statement.property == "max_health" || statement.property == "kind" ||
                                   statement.property == "team"))
                    valid = value(statement.expression);
                break;
            case StatementType::SetEntityProperty:
                if (statement.property == "velocity")
                    valid = validatePair(statement.expression, error);
                else if (statement.property == "velocity_x" || statement.property == "velocity_y" ||
                         statement.property == "gravity_scale" || statement.property == "interaction_range")
                    valid = value(statement.expression);
                else if (statement.property == "hitbox")
                    valid = validatePair(statement.expression, error, true);
                break;
            case StatementType::AddWaveLayer: {
                static const std::regex layerArguments(
                    R"ARGS(^(?:frequency\s+(.+?)\s+)?amplitude\s+(.+?)(?:\s+phase\s+(.+?))?(?:\s+seed\s+(.+?))?\s*$)ARGS",
                    std::regex::icase);
                std::smatch match;
                if (!std::regex_match(statement.expression, match, layerArguments)) {
                    error = "Wave layer parameters could not be read.";
                    valid = false;
                } else {
                    for (int capture = 1; capture <= 4 && valid; ++capture) {
                        if (match[capture].matched)
                            valid = value(trimText(match[capture].str()));
                    }
                }
                break;
            }
            case StatementType::If:
            case StatementType::While:
                valid = condition(statement.expression);
                break;
            case StatementType::FadeScreen:
                if (statement.property == "to_opacity")
                    valid = value(statement.expression) && value(statement.secondaryExpression);
                else {
                    static const std::regex durationPattern(
                        R"EXPR(^\s*(.+?)\s*(milliseconds?|msecs?|ms|seconds?|secs?|s|ticks?|tick|minutes?|mins?|m|hours?|hrs?|h)\s*$)EXPR",
                        std::regex::icase);
                    std::smatch match;
                    if (std::regex_match(statement.expression, match, durationPattern))
                        valid = value(match[1].str());
                    else { error = "A screen fade duration needs a value and a time unit."; valid = false; }
                }
                break;
            case StatementType::ShakeScreen: {
                static const std::regex durationPattern(
                    R"EXPR(^\s*(.+?)\s*(milliseconds?|msecs?|ms|seconds?|secs?|s|ticks?|tick|minutes?|mins?|m|hours?|hrs?|h)\s*$)EXPR",
                    std::regex::icase);
                std::smatch match;
                if (std::regex_match(statement.expression, match, durationPattern))
                    valid = value(match[1].str()) && value(statement.secondaryExpression);
                else { error = "A screen shake duration needs a value and a time unit."; valid = false; }
                break;
            }
            default:
                break;
        }
        if (!valid) {
            addDiagnostic(statement.source, statement.line, statement.sourceLineText,
                          error.empty() ? "The expression is incomplete or invalid." : error);
            return false;
        }
        return true;
    }

    void validateStatements(const std::vector<Statement>& statements) {
        for (const auto& statement : statements) {
            (void)validateStatement(statement);
            validateStatements(statement.body);
            validateStatements(statement.elseBody);
        }
    }
};

} // namespace

std::vector<Diagnostic> validateScriptProgramExpressions(const ScriptProgram& program) {
    return ExpressionValidator(program).run();
}

} // namespace cx
