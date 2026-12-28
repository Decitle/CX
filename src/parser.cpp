#include "cx/script.hpp"
#include "cx/diagnostics.hpp"
#include "cx/value.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iterator>
#include <optional>
#include <regex>
#include <sstream>
#include <system_error>
#include <unordered_set>

namespace cx {
namespace {

// Parser overview: source text is normalized into numbered logical lines, each line
// becomes a Statement (or a declaration such as an event/function/canvas), and the
// finished ScriptProgram is handed to Runtime. Parsing never executes game commands.

struct SourceLine {
    int indent{};
    int number{};
    std::string text;
    bool usedTab{false};
};

// A # starts a comment only outside quoted text. This small state machine matters
// because a player can legitimately write `broadcast "#welcome"` in a script.
std::string stripComment(std::string_view line) {
    bool inString = false;
    bool escaped = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (escaped) { escaped = false; continue; }
        if (c == '\\' && inString) { escaped = true; continue; }
        if (c == '"') { inString = !inString; continue; }
        if (c == '#' && !inString) return trim(line.substr(0, i));
    }
    return trim(line);
}

// Normalize indentation before parsing blocks. We preserve the original source line
// number for diagnostics, but turn both 2-space and 4-space authoring styles (and tabs)
// into the same internal indentation levels so the rest of the parser has one rule.
std::vector<SourceLine> prepareLines(const std::string& text) {
    struct RawSourceLine {
        int number{};
        int spaces{};
        bool usedTab{false};
        std::string raw;
        std::string cleaned;
    };
    std::vector<RawSourceLine> rawLines;
    std::istringstream input(text);
    std::string raw;
    int lineNumber = 0;
    bool useTwoSpaceStyle = false;
    while (std::getline(input, raw)) {
        ++lineNumber;
        int pureSpaces = 0;
        bool sawTab = false;
        for (char c : raw) {
            if (c == ' ') {
                if (!sawTab) ++pureSpaces;
            } else if (c == '\t') {
                sawTab = true;
            } else break;
        }
        const auto cleaned = stripComment(raw);
        if (cleaned.empty()) continue;
        // If this file uses two-space indentation, also treat each tab as two spaces.
        // Detect it from a pure-space prefix that cannot belong to a 4-space grid.
        if (pureSpaces > 0 && (pureSpaces % 4) != 0 && (pureSpaces % 2) == 0)
            useTwoSpaceStyle = true;
        rawLines.push_back({lineNumber, pureSpaces, sawTab, raw, cleaned});
    }

    const int indentUnit = useTwoSpaceStyle ? 2 : 4;
    std::vector<SourceLine> result;
    result.reserve(rawLines.size());
    for (auto& line : rawLines) {
        int rawWidth = 0;
        for (char c : line.raw) {
            if (c == ' ') ++rawWidth;
            else if (c == '\t') rawWidth += indentUnit;
            else break;
        }
        // Round mildly inconsistent whitespace to the nearest detected logical level.
        // A conventional 2-space level and a conventional 4-space/tab level both become
        // four parser columns, so block parsing is independent from the author's style.
        int levels = 0;
        if (rawWidth > 0) levels = std::max(1, (rawWidth + indentUnit / 2) / indentUnit);
        result.push_back({levels * 4, line.number, std::move(line.cleaned), line.usedTab});
    }
    return result;
}

bool startsWithInsensitive(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && lower(text.substr(0, prefix.size())) == lower(prefix);
}

bool endsWithColon(std::string_view text) {
    return !text.empty() && text.back() == ':';
}

std::size_t findPhraseOutsideQuotes(std::string_view text, std::string_view phrase) {
    bool inString = false;
    bool escaped = false;
    int braceDepth = 0;
    int parenDepth = 0;
    const auto lowered = lower(text);
    const auto wanted = lower(phrase);
    for (std::size_t i = 0; i + wanted.size() <= text.size(); ++i) {
        const char c = text[i];
        if (escaped) { escaped = false; continue; }
        if (c == '\\' && inString) { escaped = true; continue; }
        if (c == '"') { inString = !inString; continue; }
        if (inString) continue;
        if (c == '{') ++braceDepth;
        else if (c == '}' && braceDepth > 0) --braceDepth;
        else if (c == '(') ++parenDepth;
        else if (c == ')' && parenDepth > 0) --parenDepth;
        if (braceDepth != 0 || parenDepth != 0) continue;
        if (lowered.compare(i, wanted.size(), wanted) == 0) {
            const bool leftOkay = i == 0 || std::isspace(static_cast<unsigned char>(text[i - 1]));
            const auto after = i + wanted.size();
            const bool rightOkay = after == text.size() || std::isspace(static_cast<unsigned char>(text[after]));
            if (leftOkay && rightOkay) return i;
        }
    }
    return std::string_view::npos;
}

std::string unquote(std::string text) {
    text = trim(text);
    if (text.size() < 2 || text.front() != '"' || text.back() != '"') return text;
    std::string out;
    out.reserve(text.size() - 2);
    bool escaped = false;
    for (std::size_t i = 1; i + 1 < text.size(); ++i) {
        const char c = text[i];
        if (escaped) {
            switch (c) {
                case 'n': out.push_back('\n'); break;
                case 't': out.push_back('\t'); break;
                case 'r': out.push_back('\r'); break;
                default: out.push_back(c); break;
            }
            escaped = false;
        } else if (c == '\\') escaped = true;
        else out.push_back(c);
    }
    if (escaped) out.push_back('\\');
    return out;
}

std::vector<std::string> splitComma(std::string_view text) {
    std::vector<std::string> result;
    std::size_t start = 0;
    bool inString = false;
    bool escaped = false;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i < text.size()) {
            const char c = text[i];
            if (escaped) { escaped = false; continue; }
            if (c == '\\' && inString) { escaped = true; continue; }
            if (c == '"') inString = !inString;
            if (c != ',' || inString) continue;
        }
        result.push_back(trim(text.substr(start, i - start)));
        start = i + 1;
    }
    return result;
}

std::vector<std::string> splitTopLevelComma(std::string_view text) {
    std::vector<std::string> result;
    std::size_t start = 0;
    bool inString = false;
    bool escaped = false;
    int parentheses = 0;
    int braces = 0;
    int brackets = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i < text.size()) {
            const char c = text[i];
            if (escaped) { escaped = false; continue; }
            if (c == '\\' && inString) { escaped = true; continue; }
            if (c == '"') { inString = !inString; continue; }
            if (!inString) {
                if (c == '(') ++parentheses;
                else if (c == ')' && parentheses > 0) --parentheses;
                else if (c == '{') ++braces;
                else if (c == '}' && braces > 0) --braces;
                else if (c == '[') ++brackets;
                else if (c == ']' && brackets > 0) --brackets;
            }
            if (c != ',' || inString || parentheses != 0 || braces != 0 || brackets != 0) continue;
        }
        result.push_back(trim(text.substr(start, i - start)));
        start = i + 1;
    }
    return result;
}

std::size_t findTopLevelCharacter(std::string_view text, char wanted) {
    bool inString = false;
    bool escaped = false;
    int parentheses = 0;
    int braces = 0;
    int brackets = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (escaped) { escaped = false; continue; }
        if (c == '\\' && inString) { escaped = true; continue; }
        if (c == '"') { inString = !inString; continue; }
        if (inString) continue;
        if (c == wanted && parentheses == 0 && braces == 0 && brackets == 0) return i;
        if (c == '(') ++parentheses;
        else if (c == ')' && parentheses > 0) --parentheses;
        else if (c == '{') ++braces;
        else if (c == '}' && braces > 0) --braces;
        else if (c == '[') ++brackets;
        else if (c == ']' && brackets > 0) --brackets;
    }
    return std::string_view::npos;
}

// A default-argument separator is a lone top-level '='. Do not split comparison
// operators (==, !=, <=, >=) that may appear inside a default expression.
std::size_t findTopLevelDefaultEquals(std::string_view text) {
    bool inString = false;
    bool escaped = false;
    int parentheses = 0;
    int braces = 0;
    int brackets = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (escaped) { escaped = false; continue; }
        if (c == '\\' && inString) { escaped = true; continue; }
        if (c == '"') { inString = !inString; continue; }
        if (inString) continue;
        if (c == '=' && parentheses == 0 && braces == 0 && brackets == 0) {
            const char previous = i > 0 ? text[i - 1] : '\0';
            const char following = i + 1 < text.size() ? text[i + 1] : '\0';
            if (previous != '=' && previous != '!' && previous != '<' && previous != '>' &&
                following != '=') return i;
        }
        if (c == '(') ++parentheses;
        else if (c == ')' && parentheses > 0) --parentheses;
        else if (c == '{') ++braces;
        else if (c == '}' && braces > 0) --braces;
        else if (c == '[') ++brackets;
        else if (c == ']' && brackets > 0) --brackets;
    }
    return std::string_view::npos;
}

std::string normalizeFunctionType(std::string type) {
    type = lower(trim(type));
    if (type == "string") return "text";
    if (type == "bool") return "boolean";
    if (type == "value") return "any";
    if (type == "int" || type == "integer" || type == "real" ||
        type == "float" || type == "double") return "number";
    if (type == "void") return "none";
    return type;
}

bool isSupportedFunctionType(std::string_view type) {
    return type == "any" || type == "number" || type == "text" || type == "boolean" ||
           type == "object" || type == "sprite" || type == "entity" || type == "none";
}

struct FunctionHeaderParts {
    std::string name;
    std::string parameters;
    std::string suffix;
};

bool parseFunctionHeader(std::string_view raw, FunctionHeaderParts& parts) {
    const std::string line = trim(raw);
    if (!startsWithInsensitive(line, "function ")) return false;
    std::size_t cursor = std::string_view("function ").size();
    while (cursor < line.size() && std::isspace(static_cast<unsigned char>(line[cursor]))) ++cursor;
    const std::size_t nameStart = cursor;
    if (cursor >= line.size() ||
        !(std::isalpha(static_cast<unsigned char>(line[cursor])) || line[cursor] == '_')) return false;
    ++cursor;
    while (cursor < line.size() &&
           (std::isalnum(static_cast<unsigned char>(line[cursor])) || line[cursor] == '_')) ++cursor;
    parts.name = lower(std::string_view(line).substr(nameStart, cursor - nameStart));
    while (cursor < line.size() && std::isspace(static_cast<unsigned char>(line[cursor]))) ++cursor;
    if (cursor >= line.size() || line[cursor] != '(') return false;

    const std::size_t parametersStart = ++cursor;
    int depth = 1;
    bool inString = false;
    bool escaped = false;
    std::size_t closing = std::string::npos;
    for (; cursor < line.size(); ++cursor) {
        const char c = line[cursor];
        if (escaped) { escaped = false; continue; }
        if (c == '\\' && inString) { escaped = true; continue; }
        if (c == '"') { inString = !inString; continue; }
        if (inString) continue;
        if (c == '(') ++depth;
        else if (c == ')' && --depth == 0) { closing = cursor; break; }
    }
    if (closing == std::string::npos) return false;
    parts.parameters = trim(std::string_view(line).substr(parametersStart, closing - parametersStart));
    parts.suffix = trim(std::string_view(line).substr(closing + 1));
    if (parts.suffix.empty() || parts.suffix.back() != ':') return false;
    parts.suffix.pop_back();
    parts.suffix = trim(parts.suffix);
    return true;
}

bool parseNumber(std::string_view text, float& value) {
    const std::string cleaned = trim(text);
    if (cleaned.empty()) return false;
    try {
        std::size_t consumed = 0;
        value = std::stof(cleaned, &consumed);
        return consumed == cleaned.size() && std::isfinite(value);
    } catch (...) { return false; }
}

bool parseUnsigned(std::string_view text, unsigned int& value) {
    const std::string cleaned = trim(text);
    if (cleaned.empty()) return false;
    try {
        std::size_t consumed = 0;
        const auto parsed = std::stoul(cleaned, &consumed);
        if (consumed != cleaned.size() || parsed > 10000UL) return false;
        value = static_cast<unsigned int>(parsed);
        return true;
    } catch (...) { return false; }
}

bool parseTuple(std::string_view tuple, std::vector<std::string>& parts, std::size_t expected) {
    parts = splitComma(tuple);
    return parts.size() == expected;
}

int editDistance(std::string_view a, std::string_view b) {
    std::vector<int> previous(b.size() + 1), current(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) previous[j] = static_cast<int>(j);
    for (std::size_t i = 1; i <= a.size(); ++i) {
        current[0] = static_cast<int>(i);
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const int cost = std::tolower(static_cast<unsigned char>(a[i - 1])) ==
                             std::tolower(static_cast<unsigned char>(b[j - 1])) ? 0 : 1;
            current[j] = std::min({previous[j] + 1, current[j - 1] + 1, previous[j - 1] + cost});
        }
        std::swap(previous, current);
    }
    return previous.back();
}

std::string normalizeCommandWords(std::string value) {
    value = lower(trim(value));
    std::string normalized;
    normalized.reserve(value.size());
    bool pendingSeparator = false;
    for (const char raw : value) {
        const auto ch = static_cast<unsigned char>(raw);
        if (std::isspace(ch) || ch == '-') { pendingSeparator = !normalized.empty(); continue; }
        if (pendingSeparator && !normalized.empty()) normalized.push_back('_');
        pendingSeparator = false;
        normalized.push_back(static_cast<char>(ch));
    }
    return normalized;
}

bool containsEventLocalReference(std::string_view source) {
    for (std::size_t i = 0; i < source.size(); ++i) {
        if (source[i] != '{') continue;
        std::size_t j = i + 1;
        while (j < source.size() && std::isspace(static_cast<unsigned char>(source[j]))) ++j;
        if (j < source.size() && source[j] == '_') return true;
    }
    return false;
}

bool referencesEventLocal(const Statement& statement) {
    return statement.target.starts_with("_") ||
           containsEventLocalReference(statement.target) ||
           containsEventLocalReference(statement.expression) ||
           containsEventLocalReference(statement.secondaryExpression) ||
           containsEventLocalReference(statement.detailExpression);
}

std::string commandHint(std::string_view line) {
    static const std::vector<std::string> commands = {
        "set {variable} to value", "add amount to {variable}", "give amount to {variable}",
        "subtract amount from {variable}", "reset {variable}", "toggle {variable}",
        "log \"message\"", "broadcast \"message\"", "if condition:", "open canvas \"Name\"",
        "close canvas \"Name\"", "set {entrance1::room1} to an entrance point at (0, 0)",
        "load room \"room_name\"", "unload room \"room_name\"", "reload room \"room_name\"",
        "enter room \"room_name\" at {entrance1::room1}", "create light \"torch\" at (8, 5)",
        "set light \"torch\" radius to 180", "remove light \"torch\"",
        "create sprite \"player\" with texture {$crate}", "create entity \"player\" with texture {$hero}", "set sprite \"player\" position to (640, 360)",
        "set sprite \"player\" size to (48, 48)", "move sprite \"player\" by (0, -3)",
        "tween entity \"boulder\" to (640, 240) over 0.8 seconds easing ease_in_out with arc height 96",
        "cancel tween for entity \"boulder\"", "delete sprite \"player\"", "stop", "on load:", "on tick:",
        "on press key \"SPACE\":" , "on click button \"button_id\":",
        "on file attach:", "create wave \"tone\" duration 0.25 sample_rate 44100",
        "add sine wave to \"tone\" frequency 440 amplitude 0.5", "play sound \"tone\""
    };
    std::string input = trim(line);
    const auto firstSpace = input.find(' ');
    const auto firstWord = lower(input.substr(0, firstSpace));
    const std::vector<std::string> topWords = {"set", "add", "give", "subtract", "remove", "reset", "toggle", "log", "broadcast", "send", "if", "loop", "while", "wait", "open", "close", "stop", "on", "canvas", "function", "return", "delete", "clear", "call"};
    int bestDistance = 99;
    std::string closest;
    for (const auto& word : topWords) {
        const int distance = editDistance(firstWord, word);
        if (distance < bestDistance) { bestDistance = distance; closest = word; }
    }
    if (bestDistance <= 2 && !closest.empty() && closest != firstWord) {
        for (const auto& pattern : commands) if (lower(pattern).starts_with(closest + " ") || lower(pattern) == closest) return "Did you mean `" + pattern + "`?";
    }
    return "Use one of these command forms:\n      set {variable} to value\n      add amount to {variable}\n      subtract amount from {variable}\n      toggle {variable}\n      log \"message\"\n      if condition:\n      open canvas \"Name\"\n      close canvas \"Name\"\n      stop";
}

std::optional<CanvasElement> parseCanvasElement(const SourceLine& line, const std::filesystem::path& source,
                                                  std::vector<Diagnostic>& diagnostics) {
    static const std::regex panelPattern(R"REGEX(^create\s+panel\s+at\s+\(([^)]*)\)\s+size\s+\(([^)]*)\)\s+color\s+\(([^)]*)\)\s*$)REGEX", std::regex::icase);
    static const std::regex namedPanelPattern(R"REGEX(^create\s+panel\s+"([^"\n]+)"\s+at\s+\(([^)]*)\)\s+size\s+\(([^)]*)\)\s+color\s+\(([^)]*)\)\s*$)REGEX", std::regex::icase);
    static const std::regex gridPanelPattern(R"REGEX(^create\s+panel\s+"([^"\n]+)"\s+at\s+grid\s+\(([^)]*)\)(?:\s+anchor\s+([a-z_]+(?:\s+[a-z_]+)?))?\s+size\s+\(([^)]*)\)\s+color\s+\(([^)]*)\)\s*$)REGEX", std::regex::icase);
    static const std::regex relativePanelPattern(R"REGEX(^create\s+panel\s+"([^"\n]+)"\s+(?:to\s+the\s+)?(left|right|above|below)(?:\s+of)?\s+(button|panel)\s+"([^"\n]+)"\s+gap\s+([0-9]+(?:\.[0-9]+)?)\s+size\s+\(([^)]*)\)\s+color\s+\(([^)]*)\)\s*$)REGEX", std::regex::icase);
    static const std::regex gridButtonPattern(R"REGEX(^create\s+button\s+"([^"\n]+)"\s+at\s+grid\s+\(([^)]*)\)(?:\s+anchor\s+([a-z_]+(?:\s+[a-z_]+)?))?\s+size\s+\(([^)]*)\)\s+label\s+("(?:\\.|[^"])*")\s*$)REGEX", std::regex::icase);
    static const std::regex relativeButtonPattern(R"REGEX(^create\s+button\s+"([^"\n]+)"\s+(?:to\s+the\s+)?(left|right|above|below)(?:\s+of)?\s+(button|panel)\s+"([^"\n]+)"\s+gap\s+([0-9]+(?:\.[0-9]+)?)\s+size\s+\(([^)]*)\)\s+label\s+("(?:\\.|[^"])*")\s*$)REGEX", std::regex::icase);
    static const std::regex textPattern(R"REGEX(^create\s+text\s+("(?:\\.|[^"])*")\s+at\s+\(([^)]*)\)\s+font(?:_|\s+)size\s+(\d+)\s*$)REGEX", std::regex::icase);
    static const std::regex buttonPattern(R"REGEX(^create\s+button\s+"([^"\n]+)"\s+at\s+\(([^)]*)\)\s+size\s+\(([^)]*)\)\s+label\s+("(?:\\.|[^"])*")\s*$)REGEX", std::regex::icase);
    std::smatch match;
    CanvasElement element;
    element.line = line.number;
    auto bad = [&](std::string message, std::string suggestion, int column = 1, int length = 1) -> std::optional<CanvasElement> {
        appendDiagnostic(diagnostics, {false, source, line.number, std::move(message), std::move(suggestion), column, length});
        return std::nullopt;
    };
    auto parseColor = [&](const std::string& colorText, CanvasElement& target) -> bool {
        std::vector<std::string> color;
        if (!parseTuple(colorText, color, 4)) return false;
        float r{}, g{}, b{}, a{};
        if (!parseNumber(color[0], r) || !parseNumber(color[1], g) || !parseNumber(color[2], b) || !parseNumber(color[3], a)) return false;
        target.red=static_cast<unsigned char>(std::clamp(r,0.0F,255.0F));
        target.green=static_cast<unsigned char>(std::clamp(g,0.0F,255.0F));
        target.blue=static_cast<unsigned char>(std::clamp(b,0.0F,255.0F));
        target.alpha=static_cast<unsigned char>(std::clamp(a,0.0F,255.0F));
        return true;
    };
    auto parseSize = [&](const std::string& sizeText, CanvasElement& target) -> bool {
        std::vector<std::string> size;
        return parseTuple(sizeText, size, 2) && parseNumber(size[0], target.width) && parseNumber(size[1], target.height) && target.width > 0.0F && target.height > 0.0F;
    };
    const std::unordered_set<std::string> validAnchors = {"auto", "top_left", "top_center", "top_right", "center_left", "center", "center_right", "bottom_left", "bottom_center", "bottom_right"};
    if (std::regex_match(line.text, match, gridPanelPattern)) {
        std::vector<std::string> position;
        float gx{}, gy{};
        if (!parseTuple(match[2].str(), position, 2) || !parseNumber(position[0], gx) || !parseNumber(position[1], gy) || gx < 0 || gx > 128 || gy < 0 || gy > 128)
            return bad("Grid positions must be coordinates from 0 to 128.", "Use `at grid (1, 1)` near the top-left or `at grid (127, 127) anchor bottom_right` near the bottom-right.");
        element.type = CanvasElementType::Panel; element.id = match[1].str(); element.layoutMode = CanvasLayoutMode::Grid;
        element.gridX = gx; element.gridY = gy; element.anchor = match[3].matched ? normalizeCommandWords(match[3].str()) : "auto";
        if (!validAnchors.contains(element.anchor)) return bad("Unknown UI anchor `" + element.anchor + "`.", "Use auto, top_left, top_center, top_right, center_left, center, center_right, bottom_left, bottom_center, or bottom_right.");
        if (!parseSize(match[4].str(), element) || !parseColor(match[5].str(), element)) return bad("Grid panel size or color is invalid.", "Example: create panel \"panel1\" at grid (1, 1) size (400, 240) color (40, 40, 40, 220)");
        return element;
    }
    if (std::regex_match(line.text, match, relativePanelPattern)) {
        element.type = CanvasElementType::Panel; element.id = match[1].str(); element.layoutMode = CanvasLayoutMode::Relative;
        element.relativeSide = lower(match[2].str()); element.relativeToId = match[4].str();
        try { element.gap = std::stof(match[5].str()); } catch (...) { return bad("Relative panel gap must be numeric.", "Use `gap 8` between the relative target and the panel."); }
        if (element.gap < 0 || element.gap > 1000 || !parseSize(match[6].str(), element) || !parseColor(match[7].str(), element))
            return bad("Relative panel size, gap, or color is invalid.", "Example: create panel \"panel4\" to the left of button \"button1\" gap 8 size (180, 40) color (40, 40, 40, 220)");
        return element;
    }
    if (std::regex_match(line.text, match, gridButtonPattern)) {
        std::vector<std::string> position;
        float gx{}, gy{};
        if (!parseTuple(match[2].str(), position, 2) || !parseNumber(position[0], gx) || !parseNumber(position[1], gy) || gx < 0 || gx > 128 || gy < 0 || gy > 128)
            return bad("Grid positions must be coordinates from 0 to 128.", "Use `at grid (127, 127) anchor bottom_right` to pin a button to the lower-right corner.");
        element.type = CanvasElementType::Button; element.id = match[1].str(); element.text = unquote(match[5].str());
        element.layoutMode = CanvasLayoutMode::Grid; element.gridX = gx; element.gridY = gy;
        element.anchor = match[3].matched ? normalizeCommandWords(match[3].str()) : "auto";
        if (!validAnchors.contains(element.anchor)) return bad("Unknown UI anchor `" + element.anchor + "`.", "Use top_left, top_center, top_right, center_left, center, center_right, bottom_left, bottom_center, or bottom_right.");
        if (!parseSize(match[4].str(), element)) return bad("Grid button size is invalid.", "Use a positive width and height, e.g. size (180, 44).");
        element.red=55; element.green=66; element.blue=86; element.alpha=245;
        return element;
    }
    if (std::regex_match(line.text, match, relativeButtonPattern)) {
        element.type = CanvasElementType::Button; element.id = match[1].str(); element.text = unquote(match[7].str());
        element.layoutMode = CanvasLayoutMode::Relative; element.relativeSide = lower(match[2].str()); element.relativeToId = match[4].str();
        try { element.gap = std::stof(match[5].str()); } catch (...) { return bad("Relative button gap must be numeric.", "Use gap 8 or gap 12."); }
        if (element.gap < 0 || element.gap > 1000 || !parseSize(match[6].str(), element)) return bad("Relative button size or gap is invalid.", "Example: create button \"inventory_btn\" to the left of button \"map_btn\" gap 8 size (120, 44) label \"Inventory\"");
        element.red=55; element.green=66; element.blue=86; element.alpha=245;
        return element;
    }
    if (std::regex_match(line.text, match, namedPanelPattern)) {
        std::vector<std::string> position;
        if (!parseTuple(match[2].str(), position, 2) || !parseNumber(position[0],element.x) || !parseNumber(position[1],element.y) ||
            !parseSize(match[3].str(), element) || !parseColor(match[4].str(), element))
            return bad("Named panel position, size, or color is invalid.", "Example: create panel \"dialog_panel\" at (200, 150) size (400, 300) color (40, 40, 40, 220)");
        element.type = CanvasElementType::Panel; element.id=match[1].str();
        return element;
    }
    if (std::regex_match(line.text, match, panelPattern)) {
        std::vector<std::string> position, size, color;
        if (!parseTuple(match[1].str(), position, 2) || !parseTuple(match[2].str(), size, 2) || !parseTuple(match[3].str(), color, 4))
            return bad("Panel coordinates, size, or color have the wrong number of values.",
                       "Use: create panel at (x, y) size (width, height) color (red, green, blue, alpha)");
        float x{}, y{}, w{}, h{}, r{}, g{}, b{}, a{};
        if (!parseNumber(position[0], x) || !parseNumber(position[1], y) || !parseNumber(size[0], w) ||
            !parseNumber(size[1], h) || !parseNumber(color[0], r) || !parseNumber(color[1], g) ||
            !parseNumber(color[2], b) || !parseNumber(color[3], a) || w <= 0.0F || h <= 0.0F)
            return bad("Panel values must be valid numbers and width/height must be positive.",
                       "Example: create panel at (200, 150) size (400, 300) color (40, 40, 40, 200)");
        element.type = CanvasElementType::Panel;
        element.x=x; element.y=y; element.width=w; element.height=h;
        element.red=static_cast<unsigned char>(std::clamp(r,0.0F,255.0F));
        element.green=static_cast<unsigned char>(std::clamp(g,0.0F,255.0F));
        element.blue=static_cast<unsigned char>(std::clamp(b,0.0F,255.0F));
        element.alpha=static_cast<unsigned char>(std::clamp(a,0.0F,255.0F));
        return element;
    }
    if (std::regex_match(line.text, match, textPattern)) {
        std::vector<std::string> position;
        unsigned int size{};
        float x{}, y{};
        if (!parseTuple(match[2].str(), position, 2) || !parseNumber(position[0],x) || !parseNumber(position[1],y) || !parseUnsigned(match[3].str(),size) || size == 0)
            return bad("Text position or font size is invalid.", "Example: create text \"Game Paused\" at (300, 180) font_size 24");
        element.type=CanvasElementType::Text; element.text=unquote(match[1].str());
        element.x=x; element.y=y; element.fontSize=size;
        return element;
    }
    if (std::regex_match(line.text, match, buttonPattern)) {
        std::vector<std::string> position, size;
        float x{}, y{}, w{}, h{};
        if (!parseTuple(match[2].str(), position, 2) || !parseTuple(match[3].str(), size, 2) ||
            !parseNumber(position[0],x) || !parseNumber(position[1],y) || !parseNumber(size[0],w) || !parseNumber(size[1],h) || w <= 0.0F || h <= 0.0F)
            return bad("Button coordinates or dimensions are invalid.", "Example: create button \"resume_btn\" at (300, 240) size (200, 40) label \"Resume Game\"");
        element.type=CanvasElementType::Button; element.id=match[1].str(); element.text=unquote(match[4].str());
        element.x=x; element.y=y; element.width=w; element.height=h;
        element.red=55; element.green=66; element.blue=86; element.alpha=245;
        return element;
    }
    static const std::regex progressBarPattern(R"BAR(^create\s+progress\s+bar\s+"([^"\n]+)"\s+at\s+grid\s+\(([^)]+)\)\s+size\s+\(([^)]+)\)\s+value\s+\{([^{}]+)\}\s+max\s+\{([^{}]+)\}\s+color\s+\(([^)]+)\)\s+background\s+\(([^)]+)\)\s*$)BAR", std::regex::icase);
    if (std::regex_match(line.text, match, progressBarPattern)) {
        std::vector<std::string> pos,size,color,bg;
        if(!parseTuple(match[2].str(),pos,2)||!parseTuple(match[3].str(),size,2)||!parseTuple(match[6].str(),color,4)||!parseTuple(match[7].str(),bg,4))
            return bad("Progress-bar grid, size, or colors are invalid.","Use: create progress bar \"boss_hp\" at grid (64, 6) size (500, 18) value {boss_hp} max {boss_max} color (230, 60, 75, 255) background (24, 24, 32, 230)");
        float gx=0,gy=0,w=0,h=0,r=0,g=0,b=0,a=0,br=0,bgcol=0,bb=0,ba=0;
        if(!parseNumber(pos[0],gx)||!parseNumber(pos[1],gy)||gx<0||gx>128||gy<0||gy>128||!parseNumber(size[0],w)||!parseNumber(size[1],h)||w<=0||h<=0||
           !parseNumber(color[0],r)||!parseNumber(color[1],g)||!parseNumber(color[2],b)||!parseNumber(color[3],a)||
           !parseNumber(bg[0],br)||!parseNumber(bg[1],bgcol)||!parseNumber(bg[2],bb)||!parseNumber(bg[3],ba))
            return bad("Progress-bar values must be valid; size must be positive and the grid must range from 0 to 128.","Check the example for the full syntax.");
        element.type=CanvasElementType::ProgressBar; element.id=match[1].str(); element.layoutMode=CanvasLayoutMode::Grid; element.gridX=gx; element.gridY=gy; element.anchor="auto"; element.width=w; element.height=h;
        element.valueVariable=canonicalVariableName(match[4].str()); element.maxVariable=canonicalVariableName(match[5].str());
        element.red=static_cast<unsigned char>(std::clamp(r,0.0F,255.0F)); element.green=static_cast<unsigned char>(std::clamp(g,0.0F,255.0F)); element.blue=static_cast<unsigned char>(std::clamp(b,0.0F,255.0F)); element.alpha=static_cast<unsigned char>(std::clamp(a,0.0F,255.0F));
        element.backgroundRed=static_cast<unsigned char>(std::clamp(br,0.0F,255.0F)); element.backgroundGreen=static_cast<unsigned char>(std::clamp(bgcol,0.0F,255.0F)); element.backgroundBlue=static_cast<unsigned char>(std::clamp(bb,0.0F,255.0F)); element.backgroundAlpha=static_cast<unsigned char>(std::clamp(ba,0.0F,255.0F));
        return element;
    }
    return bad("I couldn't understand this canvas element.",
               "Supported forms include absolute coordinates, grid anchors, and relative placement.\n      create button \"id\" at grid (127, 127) anchor bottom_right size (180, 44) label \"Play\"\n      create panel \"details\" to the left of button \"Play\" gap 8 size (180, 44) color (40, 40, 40, 220)");
}


// Parse one non-block statement by recognizing the language's supported command
// forms. `parseStatements` handles nested blocks around this function; keeping the two
// jobs separate makes it easier to add syntax without rewriting indentation logic.
std::optional<std::string> findUnsupportedKeyStateName(std::string_view condition) {
    bool inString = false;
    bool escaped = false;
    const auto isWord = [](unsigned char ch) { return std::isalnum(ch) || ch == '_'; };
    for (std::size_t i = 0; i < condition.size(); ++i) {
        const char ch = condition[i];
        if (escaped) { escaped = false; continue; }
        if (ch == '\\' && inString) { escaped = true; continue; }
        if (ch == '"') { inString = !inString; continue; }
        if (inString) continue;
        if (i > 0 && isWord(static_cast<unsigned char>(condition[i - 1]))) continue;
        if (i + 3 > condition.size() || lower(condition.substr(i, 3)) != "key") continue;
        if (i + 3 < condition.size() && isWord(static_cast<unsigned char>(condition[i + 3]))) continue;

        std::size_t cursor = i + 3;
        const auto skipSpaces = [&]() {
            while (cursor < condition.size() && std::isspace(static_cast<unsigned char>(condition[cursor]))) ++cursor;
        };
        skipSpaces();
        std::string keyName;
        if (cursor < condition.size() && condition[cursor] == '"') {
            const std::size_t start = ++cursor;
            while (cursor < condition.size() && condition[cursor] != '"') ++cursor;
            if (cursor >= condition.size()) continue;
            keyName = std::string(condition.substr(start, cursor - start));
            ++cursor;
        } else {
            const std::size_t start = cursor;
            while (cursor < condition.size() && isWord(static_cast<unsigned char>(condition[cursor]))) ++cursor;
            if (cursor == start) continue;
            keyName = std::string(condition.substr(start, cursor - start));
        }
        skipSpaces();
        if (cursor + 2 > condition.size() || lower(condition.substr(cursor, 2)) != "is") continue;
        if (cursor + 2 < condition.size() && isWord(static_cast<unsigned char>(condition[cursor + 2]))) continue;
        cursor += 2;
        skipSpaces();
        if (cursor + 3 <= condition.size() && lower(condition.substr(cursor, 3)) == "not" &&
            (cursor + 3 == condition.size() || !isWord(static_cast<unsigned char>(condition[cursor + 3])))) {
            cursor += 3;
            skipSpaces();
        }
        const std::size_t stateStart = cursor;
        while (cursor < condition.size() && std::isalpha(static_cast<unsigned char>(condition[cursor]))) ++cursor;
        const std::string state = lower(condition.substr(stateStart, cursor - stateStart));
        if ((state == "down" || state == "up" || state == "pressed") &&
            (cursor == condition.size() || !isWord(static_cast<unsigned char>(condition[cursor]))) &&
            !isSupportedEventKeyName(keyName)) {
            return keyName;
        }
    }
    return std::nullopt;
}

std::optional<Statement> parseStatement(const SourceLine& line, const std::filesystem::path& source,
                                        std::vector<Diagnostic>& diagnostics) {
    const auto text = trim(line.text);
    const auto lowered = lower(text);
    Statement stmt;
    stmt.line = line.number;
    stmt.source = source.string();
    stmt.sourceLineText = text;
    auto error = [&](std::string message, std::string suggestion, int column = 1, int length = 1) {
        appendDiagnostic(diagnostics, {false, source, line.number, std::move(message), std::move(suggestion), column, length});
    };

    static const std::regex createWavePattern(R"REGEX(^create\s+wave\s+"([^"\n]+)"\s+duration\s+([0-9]+(?:\.[0-9]+)?)\s+sample(?:_|\s+)rate\s+(\d+)\s*$)REGEX", std::regex::icase);
    static const std::regex addWaveLayerPattern(R"REGEX(^add\s+(sine|square|triangle|saw|noise)\s+wave\s+to\s+"([^"\n]+)"\s+(.+?)\s*$)REGEX", std::regex::icase);
    static const std::regex setWaveEnvelopePattern(R"REGEX(^set\s+wave\s+"([^"\n]+)"\s+envelope\s+attack\s+([0-9]+(?:\.[0-9]+)?)\s+decay\s+([0-9]+(?:\.[0-9]+)?)\s+sustain\s+([0-9]+(?:\.[0-9]+)?)\s+release\s+([0-9]+(?:\.[0-9]+)?)\s*$)REGEX", std::regex::icase);
    static const std::regex namedWavePattern(R"REGEX(^(normalize\s+wave|save\s+wave|visualize\s+wave|play\s+sound)\s+(.+?)\s*$)REGEX", std::regex::icase);
    static const std::regex waveOutputPattern(R"REGEX(^(save|visualize)\s+wave\s+"([^"\n]+)"\s+to\s+"([^"\n]+)"\s*$)REGEX", std::regex::icase);
    std::smatch audioMatch;
    if (std::regex_match(text, audioMatch, createWavePattern)) {
        stmt.type = StatementType::CreateWave; stmt.target = lower(trim(audioMatch[1].str()));
        stmt.expression = audioMatch[2].str(); stmt.property = audioMatch[3].str(); return stmt;
    }
    if (std::regex_match(text, audioMatch, addWaveLayerPattern)) {
        stmt.type = StatementType::AddWaveLayer; stmt.property = lower(audioMatch[1].str());
        stmt.target = lower(trim(audioMatch[2].str())); stmt.expression = trim(audioMatch[3].str()); return stmt;
    }
    if (std::regex_match(text, audioMatch, setWaveEnvelopePattern)) {
        stmt.type = StatementType::SetWaveEnvelope; stmt.target = lower(trim(audioMatch[1].str()));
        stmt.expression = audioMatch[2].str() + "," + audioMatch[3].str() + "," + audioMatch[4].str() + "," + audioMatch[5].str(); return stmt;
    }
    if (std::regex_match(text, audioMatch, waveOutputPattern)) {
        stmt.type = lower(audioMatch[1].str()) == "save" ? StatementType::SaveWave : StatementType::VisualizeWave;
        stmt.target = lower(trim(audioMatch[2].str())); stmt.expression = audioMatch[3].str(); return stmt;
    }
    if (std::regex_match(text, audioMatch, namedWavePattern)) {
        const auto action = lower(trim(audioMatch[1].str()));
        if (action == "normalize wave") {
            stmt.type = StatementType::NormalizeWave; stmt.target = lower(unquote(trim(audioMatch[2].str()))); return stmt;
        }
        if (action == "play sound") {
            stmt.type = StatementType::PlaySound; stmt.expression = trim(audioMatch[2].str()); return stmt;
        }
    }

    static const std::regex entranceSetPattern(R"REGEX(^set\s+(\{[^{}]+\})\s+to\s+an\s+entrance\s+point\s+at\s+\(\s*(-?\d+)\s*,\s*(-?\d+)\s*\)\s*$)REGEX", std::regex::icase);
    static const std::regex roomActionPattern(R"REGEX(^(load|unload|reload)\s+room\s+"([^"\n]+)"\s*$)REGEX", std::regex::icase);
    static const std::regex enterRoomPattern(R"REGEX(^(?:enter|go\s+to|switch\s+to)\s+room\s+"([^"\n]+)"\s+at\s+(\{[^{}]+\}|\(\s*.+\s*\))\s*$)REGEX", std::regex::icase);
    std::smatch roomMatch;
    if (std::regex_match(text, roomMatch, entranceSetPattern)) {
        stmt.type = StatementType::SetEntrance;
        stmt.target = canonicalVariableName(roomMatch[1].str());
        stmt.expression = "(" + roomMatch[2].str() + ", " + roomMatch[3].str() + ")";
        if (stmt.target.starts_with("_") || stmt.target.starts_with("$")) {
            error("An entrance point must be stored in a normal global variable, not an event-local or texture variable.",
                  "Example: set {entrance1::room1} to an entrance point at (0, 0)");
            return std::nullopt;
        }
        return stmt;
    }
    if (std::regex_match(text, roomMatch, roomActionPattern)) {
        const auto action = lower(roomMatch[1].str());
        stmt.type = action == "load" ? StatementType::LoadRoom : (action == "unload" ? StatementType::UnloadRoom : StatementType::ReloadRoom);
        stmt.target = roomMatch[2].str();
        return stmt;
    }
    if (std::regex_match(text, roomMatch, enterRoomPattern)) {
        stmt.type = StatementType::EnterRoom;
        stmt.target = roomMatch[1].str();
        stmt.expression = roomMatch[2].str();
        if (containsEventLocalReference(stmt.expression)) {
            error("An entrance point used to enter a room must be stored in a global variable.",
                  "Use {entrance::room_name::entrance_name} or set a global such as {entrance1::room1}.");
            return std::nullopt;
        }
        const auto entry = trim(stmt.expression);
        if (!entry.empty() && entry.front() == '(' && entry.back() == ')') {
            const auto coordinates = splitComma(std::string_view(entry).substr(1, entry.size() - 2));
            if (coordinates.size() != 2) {
                error("A room entry coordinate pair needs exactly an x and y tile coordinate.",
                      "Use: enter room \"cave\" at (5, 3)");
                return std::nullopt;
            }
        }
        return stmt;
    }

    static const std::regex createLightPattern(R"REGEX(^create\s+light\s+"([^"\n]+)"\s+at\s+\(\s*(-?\d+(?:\.\d+)?)\s*,\s*(-?\d+(?:\.\d+)?)\s*\)\s*$)REGEX", std::regex::icase);
    static const std::regex removeLightPattern(R"REGEX(^remove\s+light\s+"([^"\n]+)"\s*$)REGEX", std::regex::icase);
    static const std::regex setLightPattern(R"REGEX(^set\s+light\s+"([^"\n]+)"\s+([a-z_]+)\s+to\s+(.+?)\s*$)REGEX", std::regex::icase);
    if (std::regex_match(text, roomMatch, createLightPattern)) {
        stmt.type = StatementType::CreateLight;
        stmt.target = lower(trim(roomMatch[1].str()));
        stmt.expression = "(" + roomMatch[2].str() + ", " + roomMatch[3].str() + ")";
        return stmt;
    }
    if (std::regex_match(text, roomMatch, removeLightPattern)) {
        stmt.type = StatementType::RemoveLight;
        stmt.target = lower(trim(roomMatch[1].str()));
        return stmt;
    }
    if (std::regex_match(text, roomMatch, setLightPattern)) {
        stmt.type = StatementType::SetLight;
        stmt.target = lower(trim(roomMatch[1].str()));
        stmt.property = lower(trim(roomMatch[2].str()));
        stmt.expression = trim(roomMatch[3].str());
        static const std::unordered_set<std::string> lightProperties = {"radius", "intensity", "direction", "beam", "color"};
        if (!lightProperties.contains(stmt.property)) {
            error("Unknown light property: `" + stmt.property + "`.",
                  "Use radius, intensity, direction, beam, or color. Example: set light \"torch\" beam to 55");
            return std::nullopt;
        }
        return stmt;
    }

    static const std::regex createBeamPattern(R"REGEX(^create\s+beam\s+"([^"\n]+)"\s+from\s+\(\s*(-?\d+(?:\.\d+)?)\s*,\s*(-?\d+(?:\.\d+)?)\s*\)\s+to\s+\(\s*(-?\d+(?:\.\d+)?)\s*,\s*(-?\d+(?:\.\d+)?)\s*\)\s+using\s+(\{\$[^{}]+\})\s*$)REGEX", std::regex::icase);
    static const std::regex removeBeamPattern(R"REGEX(^remove\s+beam\s+"([^"\n]+)"\s*$)REGEX", std::regex::icase);
    static const std::regex setBeamPattern(R"REGEX(^set\s+beam\s+"([^"\n]+)"\s+([a-z_]+(?:\s+[a-z_]+)*)\s+to\s+(.+?)\s*$)REGEX", std::regex::icase);
    if (std::regex_match(text, roomMatch, createBeamPattern)) {
        stmt.type = StatementType::CreateBeam;
        stmt.target = lower(trim(roomMatch[1].str()));
        stmt.expression = "(" + roomMatch[2].str() + ", " + roomMatch[3].str() + ")";
        stmt.secondaryExpression = "(" + roomMatch[4].str() + ", " + roomMatch[5].str() + ")";
        stmt.property = lower(trim(roomMatch[6].str()));
        return stmt;
    }
    if (std::regex_match(text, roomMatch, removeBeamPattern)) {
        stmt.type = StatementType::RemoveBeam;
        stmt.target = lower(trim(roomMatch[1].str()));
        return stmt;
    }
    if (std::regex_match(text, roomMatch, setBeamPattern)) {
        stmt.type = StatementType::SetBeam;
        stmt.target = lower(trim(roomMatch[1].str()));
        stmt.property = normalizeCommandWords(roomMatch[2].str());
        stmt.expression = trim(roomMatch[3].str());
        static const std::unordered_set<std::string> beamProperties = {
            "start", "end", "width", "opacity", "tint", "layer", "lifetime",
            "texture_repeat", "endpoint_light", "endpoint_light_radius",
            "endpoint_light_intensity", "endpoint_light_color"
        };
        if (!beamProperties.contains(stmt.property)) {
            error("Unknown beam property: `" + stmt.property + "`.",
                  "Use start, end, width, opacity, tint, layer, lifetime, texture_repeat, endpoint_light, endpoint_light_radius, endpoint_light_intensity, or endpoint_light_color.");
            return std::nullopt;
        }
        return stmt;
    }

    std::smatch tileMatch;
    static const std::regex placeOverlayTilePattern(R"TILE(^place\s+overlay\s+tile\s+(\{\$[^{}]+\})\s+at\s+\((-?\d+)\s*,\s*(-?\d+)\)(?:\s+layer\s+"(background|foreground|above_entities)")?\s*$)TILE", std::regex::icase);
    if (std::regex_match(text, tileMatch, placeOverlayTilePattern)) {
        stmt.type = StatementType::PlaceOverlayTile;
        stmt.target = lower(trim(tileMatch[1].str()));
        stmt.expression = tileMatch[2].str() + "|" + tileMatch[3].str();
        stmt.property = tileMatch[4].matched ? lower(trim(tileMatch[4].str())) : "foreground";
        return stmt;
    }
    static const std::regex clearOverlayTilePattern(R"TILE(^clear\s+overlay\s+tile\s+at\s+\((-?\d+)\s*,\s*(-?\d+)\)(?:\s+layer\s+"(background|foreground|above_entities)")?\s*$)TILE", std::regex::icase);
    if (std::regex_match(text, tileMatch, clearOverlayTilePattern)) {
        stmt.type = StatementType::ClearOverlayTile;
        stmt.expression = tileMatch[1].str() + "|" + tileMatch[2].str();
        stmt.property = tileMatch[3].matched ? lower(trim(tileMatch[3].str())) : "foreground";
        return stmt;
    }
    static const std::regex placeTilePattern(R"TILE(^place\s+tile\s+(\{\$[^{}]+\})\s+at\s+\((-?\d+)\s*,\s*(-?\d+)\)\s*$)TILE", std::regex::icase);
    if(std::regex_match(text, tileMatch, placeTilePattern)) {
        stmt.type=StatementType::PlaceTile; stmt.target=lower(trim(tileMatch[1].str())); stmt.expression=tileMatch[2].str()+"|"+tileMatch[3].str(); return stmt;
    }
    static const std::regex clearTilePattern(R"TILE(^clear\s+tile\s+at\s+\((-?\d+)\s*,\s*(-?\d+)\)\s*$)TILE", std::regex::icase);
    if(std::regex_match(text, tileMatch, clearTilePattern)) {
        stmt.type=StatementType::ClearTile; stmt.expression=tileMatch[1].str()+"|"+tileMatch[2].str(); return stmt;
    }

    // Entity/path/projectile commands share the renderer-neutral sprite container.
    std::smatch entityMatch;
    static const std::regex createPathPattern(R"PATH(^create\s+path\s+"([^"\n]+)"\s+through\s+tiles?\s+(.+?)\s*$)PATH", std::regex::icase);
    if (std::regex_match(text, entityMatch, createPathPattern)) {
        stmt.type = StatementType::CreatePath;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.expression = trim(entityMatch[2].str());
        if (stmt.expression.find('(') == std::string::npos || stmt.expression.find(')') == std::string::npos) {
            error("A path needs at least one tile coordinate.", "Use: create path \"guard_route\" through tiles (10, 7), (20, 7), (20, 12)");
            return std::nullopt;
        }
        return stmt;
    }
    static const std::regex setPathPattern(R"PATH(^set\s+path\s+of\s+(?:entity\s+)?"([^"\n]+)"\s+to\s+path\s+"([^"\n]+)"\s+with\s+speed\s+(?:"([0-9]+(?:\.[0-9]+)?)"|(.+?))\s*$)PATH", std::regex::icase);
    if (std::regex_match(text, entityMatch, setPathPattern)) {
        stmt.type = StatementType::SetEntityPath;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.expression = lower(trim(entityMatch[2].str()));
        // Quoted numeric literals remain accepted for compatibility. New scripts
        // can use an ordinary numeric expression, variable, or arithmetic expression.
        stmt.property = trim(entityMatch[3].matched ? entityMatch[3].str() : entityMatch[4].str());
        return stmt;
    }
    static const std::regex addEntityTagPattern(R"TAG(^add\s+(?:the\s+)?tag\s+"([^"\n]+)"\s+to\s+(?:the\s+)?entity\s+"([^"\n]+)"\s*$)TAG", std::regex::icase);
    if (std::regex_match(text, entityMatch, addEntityTagPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[2].str()));
        stmt.property = "add_tag";
        stmt.expression = trim(entityMatch[1].str());
        return stmt;
    }
    static const std::regex removeEntityTagPattern(R"TAG(^remove\s+(?:the\s+)?tag\s+"([^"\n]+)"\s+from\s+(?:the\s+)?entity\s+"([^"\n]+)"\s*$)TAG", std::regex::icase);
    if (std::regex_match(text, entityMatch, removeEntityTagPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[2].str()));
        stmt.property = "remove_tag";
        stmt.expression = trim(entityMatch[1].str());
        return stmt;
    }
    static const std::regex clearEntityTagsPattern(R"TAG(^clear\s+(?:the\s+)?tags\s+of\s+(?:the\s+)?entity\s+"([^"\n]+)"\s*$)TAG", std::regex::icase);
    if (std::regex_match(text, entityMatch, clearEntityTagsPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = "clear_tags";
        return stmt;
    }
    static const std::regex setEntityInteractionFlagPattern(R"INTERACT(^set\s+entity\s+"([^"\n]+)"\s+interactable\s+to\s+(true|false)\s*$)INTERACT", std::regex::icase);
    if (std::regex_match(text, entityMatch, setEntityInteractionFlagPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = "interactable";
        stmt.expression = lower(trim(entityMatch[2].str()));
        return stmt;
    }
    static const std::regex setEntityInteractionRangePattern(R"INTERACT(^set\s+entity\s+"([^"\n]+)"\s+interaction\s+range\s+to\s+(.+)$)INTERACT", std::regex::icase);
    if (std::regex_match(text, entityMatch, setEntityInteractionRangePattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = "interaction_range";
        stmt.expression = trim(entityMatch[2].str());
        return stmt;
    }
    static const std::regex setEntityPhysicsPattern(R"ENTITY(^set\s+entity\s+"([^"\n]+)"\s+physics\s+to\s+(true|false)\s*$)ENTITY", std::regex::icase);
    if (std::regex_match(text, entityMatch, setEntityPhysicsPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = "physics_enabled";
        stmt.expression = lower(trim(entityMatch[2].str()));
        return stmt;
    }
    static const std::regex setEntityVelocityPattern(R"ENTITY(^set\s+entity\s+"([^"\n]+)"\s+velocity\s+to\s+(.+)$)ENTITY", std::regex::icase);
    if (std::regex_match(text, entityMatch, setEntityVelocityPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = "velocity";
        stmt.expression = trim(entityMatch[2].str());
        return stmt;
    }
    static const std::regex setEntityHorizontalVelocityPattern(R"ENTITY(^set\s+entity\s+"([^"\n]+)"\s+horizontal\s+velocity\s+to\s+(.+)$)ENTITY", std::regex::icase);
    if (std::regex_match(text, entityMatch, setEntityHorizontalVelocityPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = "velocity_x";
        stmt.expression = trim(entityMatch[2].str());
        return stmt;
    }
    static const std::regex setEntityVerticalVelocityPattern(R"ENTITY(^set\s+entity\s+"([^"\n]+)"\s+vertical\s+velocity\s+to\s+(.+)$)ENTITY", std::regex::icase);
    if (std::regex_match(text, entityMatch, setEntityVerticalVelocityPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = "velocity_y";
        stmt.expression = trim(entityMatch[2].str());
        return stmt;
    }
    static const std::regex setEntityGravityScalePattern(R"ENTITY(^set\s+entity\s+"([^"\n]+)"\s+gravity\s+scale\s+to\s+(.+)$)ENTITY", std::regex::icase);
    if (std::regex_match(text, entityMatch, setEntityGravityScalePattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = "gravity_scale";
        stmt.expression = trim(entityMatch[2].str());
        return stmt;
    }
    static const std::regex setEntityBlocksMovementPattern(R"ENTITY(^set\s+entity\s+"([^"\n]+)"\s+blocks\s+movement\s+to\s+(true|false)\s*$)ENTITY", std::regex::icase);
    if (std::regex_match(text, entityMatch, setEntityBlocksMovementPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = "blocks_movement";
        stmt.expression = lower(trim(entityMatch[2].str()));
        return stmt;
    }
    static const std::regex setEntityTweenCollisionResponsePattern(R"ENTITY(^set\s+entity\s+"([^"\n]+)"\s+tween\s+collision\s+response\s+to\s+"(ignore|stop|slide)"\s*$)ENTITY", std::regex::icase);
    if (std::regex_match(text, entityMatch, setEntityTweenCollisionResponsePattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = "tween_collision_response";
        stmt.expression = lower(trim(entityMatch[2].str()));
        return stmt;
    }
    static const std::regex setEntityFlagsPattern(R"ENTITY(^set\s+entity\s+"([^"\n]+)"\s+(avoids\s+solid\s+tiles|collision)\s+to\s+(true|false)\s*$)ENTITY", std::regex::icase);
    if (std::regex_match(text, entityMatch, setEntityFlagsPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        const auto prop = lower(trim(entityMatch[2].str()));
        stmt.property = prop.starts_with("avoids") ? "avoid_solid_tiles" : "collision";
        stmt.expression = lower(trim(entityMatch[3].str()));
        return stmt;
    }
    static const std::regex setEntityHitboxPattern(R"ENTITY(^set\s+entity\s+"([^"\n]+)"\s+hitbox\s+to\s+\(([^)]+)\)\s+offset\s+\(([^)]+)\)\s*$)ENTITY", std::regex::icase);
    if (std::regex_match(text, entityMatch, setEntityHitboxPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = "hitbox";
        stmt.expression = "(" + trim(entityMatch[2].str()) + ")|(" + trim(entityMatch[3].str()) + ")";
        return stmt;
    }
    static const std::regex setEntityClassificationPattern(R"ENTITY(^set\s+entity\s+"([^"\n]+)"\s+(kind|team|tags)\s+to\s+"([^"\n]*)"\s*$)ENTITY", std::regex::icase);
    if (std::regex_match(text, entityMatch, setEntityClassificationPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = lower(trim(entityMatch[2].str()));
        stmt.expression = trim(entityMatch[3].str());
        return stmt;
    }
    static const std::regex setEntityCollisionChannelsPattern(R"ENTITY(^set\s+entity\s+"([^"\n]+)"\s+collision\s+(layer|mask|projectile\s+mask)\s+to\s+"([^"\n]+)"\s*$)ENTITY", std::regex::icase);
    if (std::regex_match(text, entityMatch, setEntityCollisionChannelsPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        const std::string property = lower(trim(entityMatch[2].str()));
        stmt.property = property == "projectile mask" ? "projectile_collision_mask" : "collision_" + property;
        stmt.expression = trim(entityMatch[3].str());
        return stmt;
    }
    static const std::regex setEntityNumberPattern(R"ENTITY(^set\s+entity\s+"([^"\n]+)"\s+(health|max_health)\s+to\s+([0-9]+)\s*$)ENTITY", std::regex::icase);
    if (std::regex_match(text, entityMatch, setEntityNumberPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = lower(trim(entityMatch[2].str()));
        stmt.expression = trim(entityMatch[3].str());
        return stmt;
    }
    static const std::regex setAnimationSheetPattern(R"ENTITY(^set\s+entity\s+"([^"\n]+)"\s+animation\s+sheet\s+to\s+\(([^)]+)\)\s+columns\s+(\d+)\s+rows\s+(\d+)\s*$)ENTITY", std::regex::icase);
    if (std::regex_match(text, entityMatch, setAnimationSheetPattern)) {
        stmt.type = StatementType::SetEntityProperty;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = "animation_sheet";
        stmt.expression = "(" + trim(entityMatch[2].str()) + ")|" + entityMatch[3].str() + "|" + entityMatch[4].str();
        return stmt;
    }
    static const std::regex defineAnimationPattern(
        R"ANIM(^define\s+animation\s+"([^"\n]+)"\s+for\s+entity\s+"([^"\n]+)"\s+frames\s+(\d+)\s+to\s+(\d+)\s+row\s+(facing|\d+)\s+at\s+([0-9]+(?:\.[0-9]+)?)\s+fps\s+(once|looping)\s*$)ANIM",
        std::regex::icase);
    if (std::regex_match(text, entityMatch, defineAnimationPattern)) {
        stmt.type = StatementType::DefineAnimation;
        stmt.property = lower(trim(entityMatch[1].str())); // clip name
        stmt.target = lower(trim(entityMatch[2].str()));   // entity name
        stmt.expression = entityMatch[3].str() + "|" + entityMatch[4].str();
        stmt.secondaryExpression = lower(trim(entityMatch[5].str())); // row or "facing"
        stmt.detailExpression = entityMatch[6].str() + "|" + lower(trim(entityMatch[7].str()));
        return stmt;
    }
    static const std::regex playAnimationPattern(
        R"ANIM(^play\s+animation\s+"([^"\n]+)"\s+for\s+entity\s+"([^"\n]+)"\s*$)ANIM",
        std::regex::icase);
    if (std::regex_match(text, entityMatch, playAnimationPattern)) {
        stmt.type = StatementType::PlayAnimation;
        stmt.property = lower(trim(entityMatch[1].str())); // clip name
        stmt.target = lower(trim(entityMatch[2].str()));   // entity name
        return stmt;
    }
    static const std::regex stopAnimationPattern(
        R"ANIM(^stop\s+animation\s+for\s+entity\s+"([^"\n]+)"\s*$)ANIM",
        std::regex::icase);
    if (std::regex_match(text, entityMatch, stopAnimationPattern)) {
        stmt.type = StatementType::StopAnimation;
        stmt.target = lower(trim(entityMatch[1].str()));
        return stmt;
    }
    if (startsWithInsensitive(text, "define animation ")) {
        error("I couldn't parse this animation definition.",
              "Use: define animation \"wake\" for entity \"player\" frames 0 to 3 row facing at 8 fps once");
        return std::nullopt;
    }
    if (startsWithInsensitive(text, "play animation ")) {
        error("I couldn't parse this animation playback command.",
              "Use: play animation \"wake\" for entity \"player\"");
        return std::nullopt;
    }
    if (startsWithInsensitive(text, "stop animation ")) {
        error("I couldn't parse this animation stop command.",
              "Use: stop animation for entity \"player\"");
        return std::nullopt;
    }
    static const std::regex tweenEntityPattern(
        R"TWEEN(^tween\s+entity\s+"([^"\n]+)"\s+to\s+\((.*)\)\s+over\s+(.+?)\s+seconds?\s+easing\s+(linear|ease(?:_|\s+)in(?:_|\s+)out|ease(?:_|\s+)in|ease(?:_|\s+)out)(?:\s+with\s+arc\s+height\s+(.+?))?\s*$)TWEEN",
        std::regex::icase);
    if (std::regex_match(text, entityMatch, tweenEntityPattern)) {
        stmt.type = StatementType::TweenEntity;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.expression = "(" + trim(entityMatch[2].str()) + ")";
        stmt.secondaryExpression = trim(entityMatch[3].str());
        stmt.property = normalizeCommandWords(entityMatch[4].str());
        if (entityMatch[5].matched) stmt.detailExpression = trim(entityMatch[5].str());
        return stmt;
    }
    static const std::regex cancelEntityTweenPattern(
        R"TWEEN(^cancel\s+tween\s+for\s+entity\s+"([^"\n]+)"\s*$)TWEEN", std::regex::icase);
    if (std::regex_match(text, entityMatch, cancelEntityTweenPattern)) {
        stmt.type = StatementType::CancelEntityTween;
        stmt.target = lower(trim(entityMatch[1].str()));
        return stmt;
    }
    if (startsWithInsensitive(text, "tween entity ")) {
        error("I couldn't parse this entity tween.",
              R"HINT(Use: tween entity "boulder" to (640, 240) over 0.8 seconds easing ease_in_out, optionally followed by `with arc height 96`. Easing can be linear, ease_in, ease_out, or ease_in_out.)HINT");
        return std::nullopt;
    }
    if (startsWithInsensitive(text, "cancel tween ")) {
        error("I couldn't parse this tween cancellation.",
              "Use: cancel tween for entity \"boulder\"");
        return std::nullopt;
    }
    static const std::regex moveEntityInputPattern(R"INPUT(^move\s+entity\s+"([^"\n]+)"\s+using\s+(wasd|arrows)\s+at\s+speed\s+(.+?)\s*$)INPUT", std::regex::icase);
    if (std::regex_match(text, entityMatch, moveEntityInputPattern)) {
        stmt.type = StatementType::MoveEntityInput;
        stmt.target = lower(trim(entityMatch[1].str()));
        stmt.property = lower(trim(entityMatch[2].str()));
        stmt.expression = trim(entityMatch[3].str());
        return stmt;
    }
    // Pattern syntax is deliberately compact: the shape chooses an angular layout,
    // while count/speed/damage stay explicit so beginners can reason about cost.
    static const std::regex projectilePatternPattern(R"PATTERN(^fire\s+projectile\s+pattern\s+(radial|fan)\s+from\s+(?:entity\s+)?"([^"\n]+)"\s+toward\s+(?:entity\s+)?"([^"\n]+)"\s+with\s+texture\s+(\{\$[^{}]+\})\s+count\s+(\d+)(?:\s+spread\s+([0-9]+(?:\.[0-9]+)?))?\s+speed\s+([0-9]+(?:\.[0-9]+)?)\s+damage\s+(\d+)\s*$)PATTERN", std::regex::icase);
    std::smatch patternMatch;
    if (std::regex_match(text, patternMatch, projectilePatternPattern)) {
        const std::string kind = lower(trim(patternMatch[1].str()));
        unsigned int count = 0, damage = 0;
        float spread = 0.0F, speed = 0.0F;
        if (!parseUnsigned(patternMatch[5].str(), count) || count < 1 || count > 64) {
            error("Projectile pattern count must be between 1 and 64.",
                  "Use a modest count such as `count 8`; one command may create at most 64 projectiles.");
            return std::nullopt;
        }
        if (kind == "fan") {
            if (!patternMatch[6].matched || !parseNumber(patternMatch[6].str(), spread) || spread < 0.0F || spread > 180.0F) {
                error("A fan pattern needs a spread between 0 and 180 degrees.",
                      R"HINT(Example: fire projectile pattern fan from "boss" toward "player" with texture {$orb} count 5 spread 60 speed 4 damage 1)HINT");
                return std::nullopt;
            }
        } else if (patternMatch[6].matched) {
            error("Radial patterns do not use a spread value.",
                  "Use `count 8 speed 4 damage 1` for a full-circle radial burst.");
            return std::nullopt;
        }
        if (!parseNumber(patternMatch[7].str(), speed) || speed <= 0.0F || speed > 100.0F ||
            !parseUnsigned(patternMatch[8].str(), damage) || damage < 1 || damage > 10000) {
            error("Projectile pattern speed or damage is outside the supported range.",
                  "Use speed greater than 0 and at most 100 tiles per second, and damage from 1 to 10000.");
            return std::nullopt;
        }
        stmt.type = StatementType::SpawnProjectilePattern;
        stmt.target = lower(trim(patternMatch[2].str())); // entity that emits the pattern
        stmt.property = lower(trim(patternMatch[3].str())); // entity the projectiles are allowed to damage
        const std::string textureToken = lower(trim(patternMatch[4].str()));
        const std::string textureId = textureToken.substr(2, textureToken.size() - 3);
        // Store a compact, delimiter-separated record like other command statements.
        // All fields are parser-validated and cannot contain the delimiter.
        stmt.expression = textureId + "|" + kind + "|" + std::to_string(count) + "|" +
                          std::to_string(spread) + "|" + std::to_string(speed) + "|" + std::to_string(damage);
        return stmt;
    }
    if (startsWithInsensitive(text, "fire projectile pattern ")) {
        error("I couldn't parse this projectile pattern.",
              R"HINT(Use `fire projectile pattern radial from "boss" toward "player" with texture {$orb} count 8 speed 4 damage 1` or a fan with `count 5 spread 60`.)HINT");
        return std::nullopt;
    }

    static const std::regex fireProjectilePattern(R"PROJECTILE(^(?:fire|spawn)\s+projectile\s+from\s+(?:entity\s+)?"([^"\n]+)"\s+toward\s+(?:entity\s+)?"([^"\n]+)"\s+with\s+texture\s+(\{\$[^{}]+\})\s+speed\s+([0-9]+(?:\.[0-9]+)?)\s+damage\s+(\d+)\s*$)PROJECTILE", std::regex::icase);
    if (std::regex_match(text, entityMatch, fireProjectilePattern)) {
        stmt.type = StatementType::SpawnProjectile;
        stmt.target = lower(trim(entityMatch[1].str())); // owner
        stmt.property = lower(trim(entityMatch[2].str())); // target
        const std::string textureToken = lower(trim(entityMatch[3].str()));
        stmt.expression = textureToken.substr(2, textureToken.size() - 3);
        stmt.expression += "|" + trim(entityMatch[4].str()) + "|" + trim(entityMatch[5].str());
        return stmt;
    }

    // Minimal renderer-neutral sprite objects. Coordinates and sizes are in pixels.
    static const std::regex createSpritePattern(R"SPRITE(^create\s+(sprite|entity)\s+"([^"\n]+)"\s+with\s+texture\s+(\{\$[^{}]+\})\s*$)SPRITE", std::regex::icase);
    static const std::regex setSpritePropertyPattern(R"PROPERTY(^set\s+(?:the\s+)?(x-coordinate|y-coordinate|position|size|rotation|texture|visible|visibility|speed|health|max(?:imum)?[ _-]health|kind|team)\s+of\s+((?:sprite|entity|object)\s+)?("[^"\n]+"|\{[^{}]+\})\s+to\s+(.+?)\s*$)PROPERTY", std::regex::icase);
    static const std::regex setSpritePossessivePattern(R"PROPERTY(^set\s+(?:the\s+)?((?:sprite|entity|object)\s+)?("[^"\n]+"|\{[^{}]+\})'s\s+(x-coordinate|y-coordinate|position|size|rotation|texture|visible|visibility|speed|health|max(?:imum)?[ _-]health|kind|team)\s+to\s+(.+?)\s*$)PROPERTY", std::regex::icase);
    std::string normalizedPropertyText = text;
    if (std::regex_match(text, roomMatch, setSpritePossessivePattern)) {
        const std::string objectKind = roomMatch[1].matched ? lower(trim(roomMatch[1].str())) : "object";
        normalizedPropertyText = "set " + trim(roomMatch[3].str()) + " of " + objectKind + " " +
            trim(roomMatch[2].str()) + " to " + trim(roomMatch[4].str());
    }
    static const std::regex setSpritePattern(R"SPRITE(^set\s+(sprite|entity)\s+"([^"\n]+)"\s+(position|size|texture|visible|speed)\s+to\s+(.+?)\s*$)SPRITE", std::regex::icase);
    static const std::regex moveSpritePattern(R"SPRITE(^move\s+(sprite|entity)\s+"([^"\n]+)"\s+by\s+\((.*)\)\s*$)SPRITE", std::regex::icase);
    static const std::regex deleteSpritePattern(R"SPRITE(^(?:delete|remove)\s+(?:sprite|entity)\s+"([^"\n]+)"\s*$)SPRITE", std::regex::icase);
    if (std::regex_match(normalizedPropertyText, roomMatch, setSpritePropertyPattern)) {
        stmt.type = StatementType::SetSprite;
        const std::string objectKind = roomMatch[2].matched ? lower(trim(roomMatch[2].str())) : "object";
        stmt.target = objectKind + " " + trim(roomMatch[3].str());
        stmt.property = lower(trim(roomMatch[1].str()));
        if (stmt.property == "visibility") stmt.property = "visible";
        else if (stmt.property == "max health" || stmt.property == "max-health" ||
                 stmt.property == "max_health" || stmt.property == "maximum health" ||
                 stmt.property == "maximum-health" || stmt.property == "maximum_health")
            stmt.property = "max_health";
        stmt.expression = trim(roomMatch[4].str());
        if ((stmt.property == "position" || stmt.property == "size") &&
            (stmt.expression.size() < 5 || stmt.expression.front() != '(' || stmt.expression.back() != ')')) {
            error("Sprite position and size need a coordinate pair.",
                  "Use: set position of sprite \"player\" to (640, 360), or size to (48, 48)");
            return std::nullopt;
        }
        return stmt;
    }
    if (std::regex_match(text, roomMatch, createSpritePattern)) {
        stmt.type = StatementType::CreateSprite;
        stmt.target = lower(trim(roomMatch[2].str()));
        stmt.expression = trim(roomMatch[3].str());
        stmt.property = lower(trim(roomMatch[1].str())) == "entity" ? "entity" : "sprite";
        return stmt;
    }
    if (std::regex_match(text, roomMatch, setSpritePattern)) {
        stmt.type = StatementType::SetSprite;
        stmt.target = lower(trim(roomMatch[2].str()));
        stmt.property = lower(trim(roomMatch[3].str()));
        stmt.expression = trim(roomMatch[4].str());
        if (stmt.property == "position" || stmt.property == "size") {
            if (stmt.expression.size() < 5 || stmt.expression.front() != '(' || stmt.expression.back() != ')') {
                error("Sprite position and size need a coordinate pair.",
                      "Use: set sprite \"player\" position to (640, 360), or size to (48, 48)");
                return std::nullopt;
            }
        } else if (stmt.property == "texture" &&
                   !(stmt.expression.size() >= 4 && stmt.expression.front() == '{' && stmt.expression[1] == '$' && stmt.expression.back() == '}')) {
            error("A sprite texture must refer to an automatic texture variable.",
                  "Use: set sprite \"player\" texture to {$crate}, with crate.png inside assets/textures/");
            return std::nullopt;
        } else if (stmt.property == "visible" && lower(stmt.expression) != "true" && lower(stmt.expression) != "false") {
            error("Sprite visibility must be true or false.",
                  "Use: set sprite \"player\" visible to false");
            return std::nullopt;
        }
        return stmt;
    }
    if (std::regex_match(text, roomMatch, moveSpritePattern)) {
        stmt.type = StatementType::MoveSprite;
        stmt.target = lower(trim(roomMatch[2].str()));
        stmt.property = lower(trim(roomMatch[1].str()));
        stmt.expression = "(" + trim(roomMatch[3].str()) + ")";
        return stmt;
    }
    if (std::regex_match(text, roomMatch, deleteSpritePattern)) {
        stmt.type = StatementType::DeleteSprite;
        stmt.target = lower(trim(roomMatch[1].str()));
        return stmt;
    }

    static const std::regex loopTimesPattern(R"LOOP(^(?:loop|repeat)\s+(.+?)\s+times\s*:$)LOOP", std::regex::icase);
    std::smatch controlMatch;
    if (std::regex_match(text, controlMatch, loopTimesPattern)) {
        stmt.type = StatementType::LoopTimes;
        stmt.expression = trim(controlMatch[1].str());
        if (stmt.expression.empty()) {
            error("A counted loop needs the number of repetitions.", "Use: loop 5 times:");
            return std::nullopt;
        }
        return stmt;
    }
    // Named list-loop variables follow Skript's grammar. The key/value bindings
    // are local variables whose previous values are restored after the loop.
    static const std::regex keyValueLoopPattern(
        R"FOREACH(^(?:for|loop)\s+(?:each\s+)?(?:key|index)\s+(\{[^{}]+\})\s+(?:and\s+)?(?:value\s+)?(\{[^{}]+\})\s+in\s+(\{[^{}]+\})\s*:$)FOREACH",
        std::regex::icase);
    static const std::regex keyOnlyLoopPattern(
        R"FOREACH(^(?:for|loop)\s+(?:each\s+)?(?:key|index)\s+(\{[^{}]+\})\s+in\s+(\{[^{}]+\})\s*:$)FOREACH",
        std::regex::icase);
    static const std::regex keyValueCommaLoopPattern(
        R"FOREACH(^(?:for|loop)\s+(?:each\s+)?(\{[^{}]+\})\s*,\s*(?:value\s+)?(\{[^{}]+\})\s+in\s+(\{[^{}]+\})\s*:$)FOREACH",
        std::regex::icase);
    static const std::regex namedValueLoopPattern(
        R"FOREACH(^(?:for|loop)\s+(?:each\s+)?(?:value\s+)?(\{[^{}]+\})\s+in\s+(\{[^{}]+\})\s*:$)FOREACH",
        std::regex::icase);
    std::smatch listLoopMatch;
    auto acceptListLoop = [&](const std::string& valueVariable, const std::string& indexVariable,
                              const std::string& listExpression) -> bool {
        const std::string listName = canonicalVariableName(listExpression);
        const std::string valueName = valueVariable.empty() ? std::string{} : canonicalVariableName(valueVariable);
        const std::string indexName = indexVariable.empty() ? std::string{} : canonicalVariableName(indexVariable);
        if (!listName.ends_with("::*")) {
            error("A for-each loop needs a list variable ending in double-colon star.",
                  "Use: for each {_item} in {inventory::*}:");
            return false;
        }
        const auto isLocalBinding = [](const std::string& name) {
            return name.empty() || (name.size() > 1 && name.front() == '_' && name.find("::*") == std::string::npos);
        };
        if (!isLocalBinding(valueName) || !isLocalBinding(indexName)) {
            error("List loop variables must be local variables such as {_item} and {_index}.",
                  "Use: for each {_item} in {inventory::*}: or for each key {_index} and value {_item} in {inventory::*}:");
            return false;
        }
        if (!valueName.empty() && valueName == indexName) {
            error("A list loop's key variable and value variable must be different.",
                  "Use separate local variables, for example {_index} and {_item}.");
            return false;
        }
        stmt.type = StatementType::LoopList;
        stmt.target = valueName;
        stmt.property = indexName;
        stmt.expression = listName;
        return true;
    };
    if (std::regex_match(text, listLoopMatch, keyValueLoopPattern)) {
        if (!acceptListLoop(listLoopMatch[2].str(), listLoopMatch[1].str(), listLoopMatch[3].str()))
            return std::nullopt;
        return stmt;
    }
    if (std::regex_match(text, listLoopMatch, keyOnlyLoopPattern)) {
        if (!acceptListLoop({}, listLoopMatch[1].str(), listLoopMatch[2].str()))
            return std::nullopt;
        return stmt;
    }
    if (std::regex_match(text, listLoopMatch, keyValueCommaLoopPattern)) {
        if (!acceptListLoop(listLoopMatch[2].str(), listLoopMatch[1].str(), listLoopMatch[3].str()))
            return std::nullopt;
        return stmt;
    }
    if (std::regex_match(text, listLoopMatch, namedValueLoopPattern)) {
        if (!acceptListLoop(listLoopMatch[1].str(), {}, listLoopMatch[2].str()))
            return std::nullopt;
        return stmt;
    }

    // Compatibility aliases for the earlier prototype grammar.
    static const std::regex forEachLoopPattern(
        R"FOREACH(^for\s+each\s+(?:item|element|value)\s+in\s+(\{[^{}]+\})\s*:$)FOREACH",
        std::regex::icase);
    if (std::regex_match(text, listLoopMatch, forEachLoopPattern)) {
        if (!acceptListLoop({}, {}, listLoopMatch[1].str()))
            return std::nullopt;
        return stmt;
    }
    if (startsWithInsensitive(text, "loop ") && endsWithColon(text)) {
        std::string listExpression = trim(std::string_view(text).substr(5, text.size() - 6));
        const std::string loweredListExpression = lower(listExpression);
        if (startsWithInsensitive(loweredListExpression, "over ") ||
            startsWithInsensitive(loweredListExpression, "through ")) {
            const auto space = listExpression.find(' ');
            listExpression = trim(std::string_view(listExpression).substr(space + 1));
        }
        if (listExpression.size() >= 4 && listExpression.front() == '{' && listExpression.back() == '}' &&
            listExpression.find("::*") != std::string::npos) {
            if (!acceptListLoop({}, {}, listExpression))
                return std::nullopt;
            return stmt;
        }
        error("This loop form is not supported yet. Use a counted loop or a list wildcard.",
              "Examples: loop 5 times:, loop over {inventory::*}:, and for each {_item} in {inventory::*}:");
        return std::nullopt;
    }
    if (startsWithInsensitive(text, "while ") && endsWithColon(text)) {
        stmt.type = StatementType::While;
        stmt.expression = trim(std::string_view(text).substr(6, text.size() - 7));
        if (stmt.expression.empty()) {
            error("A while loop needs a condition.", "Use: while {_count} > 0:");
            return std::nullopt;
        }
        if (const auto unknownKey = findUnsupportedKeyStateName(stmt.expression)) {
            error("Unknown key name `" + *unknownKey + "` in held-key condition.",
                  "Use a supported key such as `SPACE`, `W`, `LEFT`, `ENTER`, or `F1`.");
            return std::nullopt;
        }
        return stmt;
    }
    static const std::regex waitPattern(R"WAIT(^(?:wait|halt)(?:\s+for)?\s+(.+?)\s*(milliseconds?|msecs?|ms|seconds?|secs?|s|ticks?|tick|minutes?|mins?|m|hours?|hrs?|h)\s*$)WAIT", std::regex::icase);
    if (std::regex_match(text, controlMatch, waitPattern)) {
        stmt.type = StatementType::Wait;
        stmt.expression = trim(controlMatch[1].str());
        stmt.property = lower(trim(controlMatch[2].str()));
        if (stmt.expression.empty()) {
            error("Wait needs a duration.", "Use: wait 1 second");
            return std::nullopt;
        }
        return stmt;
    }
    if (lowered == "exit loop" || lowered == "stop loop") {
        stmt.type = StatementType::ExitLoop;
        return stmt;
    }
    if (lowered == "continue" || lowered == "continue loop" || lowered == "continue this loop") {
        stmt.type = StatementType::ContinueLoop;
        return stmt;
    }

    if (startsWithInsensitive(text, "if ") && endsWithColon(text)) {
        stmt.type = StatementType::If;
        stmt.expression = trim(std::string_view(text).substr(3, text.size() - 4));
        if (stmt.expression.empty()) {
            error("The if condition is empty.", "Example: if {score} > 10:", 4, 1);
            return stmt;
        }
        if (const auto unknownKey = findUnsupportedKeyStateName(stmt.expression)) {
            error("Unknown key name `" + *unknownKey + "` in held-key condition.",
                  "Use a supported key such as `SPACE`, `W`, `LEFT`, `ENTER`, or `F1`.");
            return std::nullopt;
        }
        return stmt;
    }
    if (startsWithInsensitive(text, "seed random stream ")) {
        const auto rest = std::string_view(text).substr(std::string_view("seed random stream ").size());
        const auto with = findPhraseOutsideQuotes(rest, "with");
        if (with == std::string_view::npos) {
            error("A random stream seed needs the word `with` between its name and seed.",
                  "Example: seed random stream \"loot\" with 12345");
            return std::nullopt;
        }
        stmt.type = StatementType::SeedRandomStream;
        stmt.target = trim(rest.substr(0, with));
        stmt.expression = trim(rest.substr(with + 4));
        if (stmt.target.empty() || stmt.expression.empty()) {
            error("A random stream seed needs a stream name and an integer seed.",
                  "Example: seed random stream \"loot\" with 12345");
            return std::nullopt;
        }
        return stmt;
    }

    if (startsWithInsensitive(text, "set ") && !startsWithInsensitive(text, "set screen opacity to ")) {
        const auto rest = std::string_view(text).substr(4);
        const auto to = findPhraseOutsideQuotes(rest, "to");
        if (to == std::string_view::npos) {
            error("A set command needs the word `to` between the variable and its value.",
                  "Example: set {score} to 10", 1, static_cast<int>(text.size()));
            return std::nullopt;
        }
        stmt.type = StatementType::Set;
        stmt.target = canonicalVariableName(rest.substr(0, to));
        stmt.expression = trim(rest.substr(to + 2));
        if (stmt.target.starts_with("$")) {
            error("Texture variables are automatic, read-only names created from files in assets/textures/.",
                  "Place a file such as assets/textures/stone_up.png, then read it as {$stone_up}.");
            return std::nullopt;
        }
        if (stmt.target.empty() || stmt.expression.empty()) {
            error("The variable name or value is missing.", "Example: set {score} to 10, or set {inventory::*} to \"key\", \"potion\"", 1, static_cast<int>(text.size()));
            return std::nullopt;
        }
        if (stmt.target.find("*") != std::string::npos && !stmt.target.ends_with("::*")) {
            error("A list wildcard must end with `::*`.", "Use: set {inventory::*} to \"key\", \"potion\"");
            return std::nullopt;
        }
        const auto rawTarget = lower(trim(rest.substr(0, to)));
        const bool engineSetting = rawTarget.starts_with("engine::");
        if (engineSetting && !isSupportedEngineSettingName(rawTarget)) {
            error("Unknown engine setting `" + rawTarget + "`.",
                  "Check the supported setting names in docs/engine-settings.md.");
            return std::nullopt;
        }
        if (!engineSetting && (rawTarget.find('{') == std::string::npos || rawTarget.find('}') == std::string::npos)) {
            error("Variables must be wrapped in curly braces. Engine settings are the one exception.",
                  "Use: set {score} to 10   (or set engine::vsync to true for a built-in engine setting)",
                  5, std::max(1, static_cast<int>(to)));
            return std::nullopt;
        }
        return stmt;
    }
    const bool addToVariable = startsWithInsensitive(text, "add ") || startsWithInsensitive(text, "give ");
    const bool increaseVariable = startsWithInsensitive(text, "increase ");
    const bool subtractFromVariable = startsWithInsensitive(text, "subtract ");
    const bool decreaseVariable = startsWithInsensitive(text, "decrease ");
    const bool removeFromList = startsWithInsensitive(text, "remove ");
    if (addToVariable || increaseVariable || subtractFromVariable || decreaseVariable || removeFromList) {
        const bool adding = addToVariable || increaseVariable;
        const bool reverseOrder = increaseVariable || decreaseVariable;
        const bool removeEvery = startsWithInsensitive(text, "remove every ");
        const bool removeAll = startsWithInsensitive(text, "remove all ") || removeEvery;
        const std::size_t prefix = addToVariable ? 4U : increaseVariable ? 9U :
            subtractFromVariable ? 9U : decreaseVariable ? 9U :
            (removeAll ? (removeEvery ? 13U : 11U) : 7U);
        const std::string_view rest(text.data() + prefix, text.size() - prefix);
        const std::string_view markerText = reverseOrder ? "by" : (adding ? "to" : (removeFromList ? "from" : "from"));
        const auto marker = findPhraseOutsideQuotes(rest, markerText);
        if (marker == std::string_view::npos) {
            error(adding ? (reverseOrder ? "The increase command is missing `by`." : "The add command is missing `to`.") :
                  (reverseOrder ? "The decrease command is missing `by`." : "This command is missing `from`."),
                  adding ? "Use `add 1 to {score}` or `increase {score} by 1`." :
                  "Use `subtract 1 from {score}`, `decrease {score} by 1`, or `remove \"potion\" from {inventory::*}`.",
                  static_cast<int>(prefix + 1U), static_cast<int>(rest.size()));
            return std::nullopt;
        }
        stmt.type = adding ? StatementType::Add : StatementType::Subtract;
        if (reverseOrder) {
            const std::string rawTarget = trim(rest.substr(0, marker));
            stmt.target = canonicalVariableName(rawTarget);
            stmt.expression = trim(rest.substr(marker + markerText.size()));
            if (rawTarget.find('{') == std::string::npos || rawTarget.find('}') == std::string::npos) {
                error("The variable being increased or decreased must be written inside curly braces.",
                      "Use `increase {score} by 1` or `decrease {score} by 1`.");
                return std::nullopt;
            }
        } else {
            stmt.expression = trim(rest.substr(0, marker));
            const auto rawTarget = trim(rest.substr(marker + markerText.size()));
            stmt.target = canonicalVariableName(rawTarget);
            if (rawTarget.find('{') == std::string::npos || rawTarget.find('}') == std::string::npos) {
                error("The destination must be a variable written inside curly braces.",
                      adding ? "Use: add 1 to {score}" : "Use: subtract 1 from {score} or remove \"potion\" from {inventory::*}");
                return std::nullopt;
            }
        }
        if (removeAll) stmt.property = "all";
        if (stmt.target.empty() || stmt.expression.empty()) {
            error("The amount or destination variable is missing.",
                  "Use `add 1 to {score}`, `increase {score} by 1`, or `remove \"item\" from {items::*}`.");
            return std::nullopt;
        }
        if (removeFromList && !stmt.target.ends_with("::*")) {
            error("The `remove` effect removes matching values from a list variable.",
                  "Use: remove \"potion\" from {inventory::*}. Use `subtract amount from {score}` for numeric subtraction.");
            return std::nullopt;
        }
        return stmt;
    }
    if (startsWithInsensitive(text, "toggle ")) {
        stmt.type = StatementType::Toggle;
        const auto rawTarget = trim(std::string_view(text).substr(7));
        stmt.target = canonicalVariableName(rawTarget);
        if (stmt.target.empty()) { error("Toggle needs a variable.", "Example: toggle {paused}"); return std::nullopt; }
        if (lower(rawTarget).starts_with("engine::") && !isSupportedEngineSettingName(rawTarget)) {
            error("Unknown engine setting `" + rawTarget + "`.",
                  "Check the supported setting names in docs/engine-settings.md.");
            return std::nullopt;
        }
        if (!lower(rawTarget).starts_with("engine::") && (rawTarget.find('{') == std::string::npos || rawTarget.find('}') == std::string::npos)) {
            error("The target must be a variable wrapped in curly braces.", "Use: toggle {paused} (or toggle engine::vsync for a built-in setting)", 8, static_cast<int>(rawTarget.size()));
            return std::nullopt;
        }
        return stmt;
    }
    if (startsWithInsensitive(text, "log ") || startsWithInsensitive(text, "broadcast ") || startsWithInsensitive(text, "send ")) {
        stmt.type = StatementType::Broadcast;
        const std::size_t prefixLength = startsWithInsensitive(text, "log ") ? 4U :
            startsWithInsensitive(text, "broadcast ") ? 10U : 5U;
        stmt.expression = trim(std::string_view(text).substr(prefixLength));
        if (stmt.expression.empty()) { error("Log/broadcast/send needs a message or value.", "Example: log \"Hello, world!\""); return std::nullopt; }
        return stmt;
    }
    if (startsWithInsensitive(text, "open canvas ")) {
        stmt.type = StatementType::OpenCanvas;
        stmt.target = unquote(trim(std::string_view(text).substr(12)));
        if (stmt.target.empty()) { error("Open canvas needs a name.", "Example: open canvas \"PauseMenu\""); return std::nullopt; }
        return stmt;
    }
    if (startsWithInsensitive(text, "close canvas ")) {
        stmt.type = StatementType::CloseCanvas;
        stmt.target = unquote(trim(std::string_view(text).substr(13)));
        if (stmt.target.empty()) { error("Close canvas needs a name.", "Example: close canvas \"PauseMenu\""); return std::nullopt; }
        return stmt;
    }
    if (startsWithInsensitive(text, "delete ") || startsWithInsensitive(text, "clear ") ||
        startsWithInsensitive(text, "reset ")) {
        stmt.type = StatementType::DeleteVariable;
        const std::size_t prefix = startsWithInsensitive(text, "delete ") ? 7U :
            startsWithInsensitive(text, "clear ") ? 6U : 6U;
        stmt.target = canonicalVariableName(trim(std::string_view(text).substr(prefix)));
        if (stmt.target.empty() || stmt.target.front() == '$' || stmt.target.front() == '@') {
            error("Delete/clear needs a writable variable or list.", "Use `delete {old_value}` or `clear {inventory::*}`.");
            return std::nullopt;
        }
        return stmt;
    }
    if (lowered == "return" || startsWithInsensitive(text, "return ")) {
        stmt.type = StatementType::Return;
        stmt.expression = lowered == "return" ? "none" : trim(std::string_view(text).substr(7));
        return stmt;
    }
    static const std::regex setScreenOpacityPattern(
        R"SCREEN(^set\s+screen\s+opacity\s+to\s+(.+?)\s*$)SCREEN", std::regex::icase);
    std::smatch screenMatch;
    if (std::regex_match(text, screenMatch, setScreenOpacityPattern)) {
        stmt.type = StatementType::SetScreenOpacity;
        stmt.expression = trim(screenMatch[1].str());
        return stmt;
    }

    static const std::regex fadeScreenPattern(
        R"SCREEN(^fade\s+screen\s+(to\s+black|from\s+black|to\s+(?:clear|transparent)|in|out)\s+over\s+(.+?)\s*$)SCREEN",
        std::regex::icase);
    if (std::regex_match(text, screenMatch, fadeScreenPattern)) {
        stmt.type = StatementType::FadeScreen;
        const std::string mode = lower(trim(screenMatch[1].str()));
        stmt.property = mode == "to black" ? "to_black" :
            mode == "from black" || mode == "in" ? "from_black" : mode == "out" ? "to_black" : "to_clear";
        stmt.expression = trim(screenMatch[2].str());
        return stmt;
    }
    static const std::regex fadeScreenOpacityPattern(
        R"SCREEN(^fade\s+screen\s+to\s+opacity\s+(.+?)\s+over\s+(.+?)\s*$)SCREEN", std::regex::icase);
    if (std::regex_match(text, screenMatch, fadeScreenOpacityPattern)) {
        stmt.type = StatementType::FadeScreen;
        stmt.property = "to_opacity";
        stmt.expression = trim(screenMatch[1].str());
        stmt.secondaryExpression = trim(screenMatch[2].str());
        return stmt;
    }

    static const std::regex shakeScreenPattern(
        R"SCREEN(^shake\s+screen\s+for\s+(.+?)\s+with\s+amplitude\s+(.+?)\s*$)SCREEN", std::regex::icase);
    if (std::regex_match(text, screenMatch, shakeScreenPattern)) {
        stmt.type = StatementType::ShakeScreen;
        stmt.expression = trim(screenMatch[1].str());
        stmt.secondaryExpression = trim(screenMatch[2].str());
        return stmt;
    }
    static const std::regex shakeScreenDefaultPattern(
        R"SCREEN(^shake\s+screen\s+for\s+(.+?)\s*$)SCREEN", std::regex::icase);
    if (std::regex_match(text, screenMatch, shakeScreenDefaultPattern)) {
        stmt.type = StatementType::ShakeScreen;
        stmt.expression = trim(screenMatch[1].str());
        stmt.secondaryExpression = "0.25";
        return stmt;
    }

    if (lowered == "stop") { stmt.type = StatementType::Stop; return stmt; }

    if (startsWithInsensitive(text, "if ") && !endsWithColon(text))
        error("An if statement must end with a colon (`:`).", "Example: if {score} > 10:", static_cast<int>(text.size()), 1);
    else
        error("Unknown or unsupported statement: `" + text + "`.", commandHint(text), 1, static_cast<int>(std::max<std::size_t>(1, text.size())));
    return std::nullopt;
}

// Parse statements until indentation returns to this block's parent level. When a
// statement opens a block, this function calls itself to build that block's body; this
// is a simple recursive-descent approach and mirrors how nested if/loop code is written.
void parseConditionalBranches(Statement& statement, const std::vector<SourceLine>& lines, std::size_t& index,
                               const SourceLine& parentLine, const std::filesystem::path& source,
                               std::vector<Diagnostic>& diagnostics);

std::vector<Statement> parseStatements(const std::vector<SourceLine>& lines, std::size_t& index,
                                       int parentIndent, const std::filesystem::path& source,
                                       std::vector<Diagnostic>& diagnostics) {
    std::vector<Statement> statements;
    const int expectedIndent = parentIndent + 4;
    while (index < lines.size() && lines[index].indent > parentIndent) {
        const SourceLine line = lines[index];
        if (lower(line.text) == "else:") break;
        if (line.indent != expectedIndent) {
            appendDiagnostic(diagnostics, {false, source, line.number,
                line.indent < expectedIndent ? "This line is indented less than the current block requires." : "This line is indented too far for the current block.",
                "CX auto-detects 2-space or 4-space indentation per file and treats each tab as one indentation unit. Align sibling statements and use one consistent style within each file.", 1, 1});
        }
        std::vector<Diagnostic> statementDiagnostics;
        auto maybeStatement = parseStatement(line, source, statementDiagnostics);
        appendDiagnostics(diagnostics, std::move(statementDiagnostics));
        ++index;
        if (!maybeStatement) continue;
        Statement statement = std::move(*maybeStatement);
        if (statement.type == StatementType::If || statement.type == StatementType::LoopTimes || statement.type == StatementType::LoopList || statement.type == StatementType::While) {
            statement.body = parseStatements(lines, index, line.indent, source, diagnostics);
            if (statement.body.empty()) {
                const std::string label = statement.type == StatementType::If ? "if" : ((statement.type == StatementType::LoopTimes || statement.type == StatementType::LoopList) ? "loop" : "while loop");
                appendDiagnostic(diagnostics, {true, source, line.number, "This " + label + " block is empty.", "Indent at least one statement beneath the block header.", 1, 1});
            }
            parseConditionalBranches(statement, lines, index, line, source, diagnostics);
        }
        statements.push_back(std::move(statement));
    }
    return statements;
}

void parseConditionalBranches(Statement& statement, const std::vector<SourceLine>& lines, std::size_t& index,
                              const SourceLine& parentLine, const std::filesystem::path& source,
                              std::vector<Diagnostic>& diagnostics) {
    if (statement.type != StatementType::If) return;

    // The same chain parser is used for top-level bootstrap blocks and nested blocks.
    // Each else-if is represented as one nested If in the preceding elseBody.
    Statement* currentBranch = &statement;
    while (index < lines.size() && lines[index].indent == parentLine.indent) {
        const SourceLine branchLine = lines[index];
        const std::string branchText = lower(trim(branchLine.text));
        if (branchText == "else:") {
            ++index;
            currentBranch->elseBody = parseStatements(lines, index, branchLine.indent, source, diagnostics);
            if (currentBranch->elseBody.empty())
                appendDiagnostic(diagnostics, {true, source, branchLine.number, "This else block is empty.",
                    "Indent at least one statement beneath else:.", 1, 1});
            break;
        }
        if (!startsWithInsensitive(branchText, "else if ") || !endsWithColon(branchText)) break;

        ++index;
        SourceLine nestedHeader = branchLine;
        nestedHeader.text = "if " + trim(std::string_view(branchLine.text).substr(8));
        std::vector<Diagnostic> nestedDiagnostics;
        auto nestedStatement = parseStatement(nestedHeader, source, nestedDiagnostics);
        appendDiagnostics(diagnostics, std::move(nestedDiagnostics));
        if (!nestedStatement || nestedStatement->type != StatementType::If) continue;
        nestedStatement->sourceLineText = branchLine.text;
        nestedStatement->body = parseStatements(lines, index, branchLine.indent, source, diagnostics);
        if (nestedStatement->body.empty())
            appendDiagnostic(diagnostics, {true, source, branchLine.number, "This else-if block is empty.",
                "Indent at least one statement beneath else if condition:.", 1, 1});
        currentBranch->elseBody.push_back(std::move(*nestedStatement));
        currentBranch = &currentBranch->elseBody.back();
    }
}

bool parseEventHeader(const std::string& header, EventHandler& event) {
    const auto text = lower(trim(header));
    const auto canonicalSelector = [](const std::string& raw) {
        return lower(trim(raw));
    };
    // Startup aliases are equivalent: all run once when the project becomes active.
    if (text == "on load:" || text == "on start:" || text == "on startup:" ||
        text == "on project start:" || text == "on project load:" || text == "on initialize:") {
        event.type = EventType::Load;
        return true;
    }
    // A tick is one fixed logic update, not a rendered frame.
    if (text == "on tick:" || text == "every tick:" || text == "on every tick:" ||
        text == "each tick:" || text == "on each tick:") {
        event.type = EventType::Tick;
        return true;
    }
    static const std::regex periodicPattern(R"PERIODIC(^(?:on\s+)?every\s+(\d+(?:\.\d+)?)\s*(milliseconds?|msecs?|ms|seconds?|secs?|s|ticks?|tick|minutes?|mins?|m|hours?|hrs?|h)\s*:$)PERIODIC", std::regex::icase);
    std::smatch periodicMatch;
    if (std::regex_match(text, periodicMatch, periodicPattern)) {
        try {
            const double amount = std::stod(periodicMatch[1].str());
            const std::string unit = lower(periodicMatch[2].str());
            const bool tickInterval = unit == "t" || unit.starts_with("tick");
            double seconds = amount;
            if (tickInterval) {
                // The real duration depends on engine::tick_rate, which may be set
                // by project config or bootstrap code. The setting is capped at
                // 1000 Hz, so reject only raw counts that cannot fit seven days at
                // any supported rate; Runtime validates against the active rate.
                if (!std::isfinite(amount) || amount <= 0.0 || amount > 604800000.0) return false;
            } else {
                if (unit == "ms" || unit.starts_with("msec") || unit.starts_with("millisecond")) seconds *= 0.001;
                else if (unit == "m" || unit.starts_with("min")) seconds *= 60.0;
                else if (unit == "h" || unit.starts_with("hour") || unit.starts_with("hr")) seconds *= 3600.0;
                if (!std::isfinite(seconds) || seconds <= 0.0 || seconds > 604800.0) return false;
            }
            event.type = EventType::Periodic;
            event.intervalValue = amount;
            event.intervalUnit = unit;
            return true;
        } catch (...) { return false; }
    }
    if (text == "on file drop:" || text == "on file dropped:" ||
        text == "on file attach:" || text == "on file attached:") {
        event.type = EventType::FileAttach;
        return true;
    }
    static const std::regex projectileHitPattern(R"HIT(^on\s+projectile\s+hit\s+entity\s+"([^"\n]+)"\s*:$)HIT", std::regex::icase);
    std::smatch projectileHitMatch;
    if (std::regex_match(header, projectileHitMatch, projectileHitPattern)) {
        const auto selector = canonicalSelector(projectileHitMatch[1].str());
        if (selector.empty()) return false;
        event.type = EventType::ProjectileHit;
        event.selector = selector;
        return true;
    }
    static const std::regex tweenCompletePattern(
        R"TWEEN(^on\s+tween\s+complete\s+for\s+entity\s+"([^"\n]+)"\s*:$)TWEEN",
        std::regex::icase);
    std::smatch tweenCompleteMatch;
    if (std::regex_match(header, tweenCompleteMatch, tweenCompletePattern)) {
        const auto selector = canonicalSelector(tweenCompleteMatch[1].str());
        if (selector.empty()) return false;
        event.type = EventType::TweenComplete;
        event.selector = selector;
        return true;
    }
    static const std::regex animationCompletePattern(
        R"ANIM(^on\s+animation\s+complete\s+"([^"\n]+)"\s+for\s+entity\s+"([^"\n]+)"\s*:$)ANIM",
        std::regex::icase);
    std::smatch animationCompleteMatch;
    if (std::regex_match(header, animationCompleteMatch, animationCompletePattern)) {
        const auto clipName = canonicalSelector(animationCompleteMatch[1].str());
        const auto entityName = canonicalSelector(animationCompleteMatch[2].str());
        if (clipName.empty() || entityName.empty()) return false;
        event.type = EventType::AnimationComplete;
        event.secondarySelector = clipName;  // clip name
        event.selector = entityName;         // entity name
        return true;
    }
    static const std::regex interactionFocusPattern(
        R"FOCUS(^on\s+entity\s+"([^"\n]+)"\s+focus\s+(enter|exit)\s+entity\s+"([^"\n]+)"\s*:$)FOCUS",
        std::regex::icase);
    std::smatch interactionFocusMatch;
    if (std::regex_match(header, interactionFocusMatch, interactionFocusPattern)) {
        const auto actorName = canonicalSelector(interactionFocusMatch[1].str());
        const auto targetName = canonicalSelector(interactionFocusMatch[3].str());
        if (actorName.empty() || targetName.empty()) return false;
        event.type = lower(interactionFocusMatch[2].str()) == "enter"
            ? EventType::FocusEnter : EventType::FocusExit;
        event.selector = actorName;
        event.secondarySelector = targetName;
        return true;
    }
    static const std::regex triggerPattern(
        R"TRIGGER(^on\s+entity\s+"([^"\n]+)"\s+(enter|exit)\s+trigger\s+"([^"\n]+)"\s*:$)TRIGGER",
        std::regex::icase);
    std::smatch triggerMatch;
    if (std::regex_match(header, triggerMatch, triggerPattern)) {
        const auto actorName = canonicalSelector(triggerMatch[1].str());
        const auto triggerName = canonicalSelector(triggerMatch[3].str());
        if (actorName.empty() || triggerName.empty()) return false;
        event.type = lower(triggerMatch[2].str()) == "enter"
            ? EventType::TriggerEnter : EventType::TriggerExit;
        event.selector = actorName;
        event.secondarySelector = triggerName;
        return true;
    }
    if (text == "on press escape:" || text == "on press key escape:" ||
        text == "when escape is pressed:") {
        event.type = EventType::KeyPress;
        event.selector = "ESCAPE";
        return true;
    }
    if (text == "on release escape:" || text == "when escape is released:") {
        event.type = EventType::KeyRelease;
        event.selector = "ESCAPE";
        return true;
    }
    static const std::regex keyPattern(R"REGEX(^on\s+(?:press\s+key|key\s+press)\s+(?:"([^"\s:]+)"|([^"\s:]+))\s*:$)REGEX", std::regex::icase);
    static const std::regex keyPressedPattern(R"REGEX(^on\s+key\s+"([^"\n]+)"\s+pressed\s*:$)REGEX", std::regex::icase);
    static const std::regex whenKeyPressedPattern(R"REGEX(^when\s+key\s+"([^"\n]+)"\s+is\s+pressed\s*:$)REGEX", std::regex::icase);
    static const std::regex keyReleasePattern(R"REGEX(^on\s+(?:release\s+key|key\s+release)\s+(?:"([^"\s:]+)"|([^"\s:]+))\s*:$)REGEX", std::regex::icase);
    static const std::regex mousePressPattern(R"REGEX(^on\s+press\s+mouse\s+button\s+(?:"([^"\n]+)"|([^"\s:]+))\s*:$)REGEX", std::regex::icase);
    static const std::regex mousePressedPattern(R"REGEX(^on\s+mouse\s+button\s+(?:"([^"\n]+)"|([^"\s:]+))\s+pressed\s*:$)REGEX", std::regex::icase);
    static const std::regex whenMousePressedPattern(R"REGEX(^when\s+mouse\s+button\s+(?:"([^"\n]+)"|([^"\s:]+))\s+is\s+pressed\s*:$)REGEX", std::regex::icase);
    static const std::regex mouseReleasePattern(R"REGEX(^on\s+release\s+mouse\s+button\s+(?:"([^"\n]+)"|([^"\s:]+))\s*:$)REGEX", std::regex::icase);
    static const std::regex mouseReleasedPattern(R"REGEX(^on\s+mouse\s+button\s+(?:"([^"\n]+)"|([^"\s:]+))\s+released\s*:$)REGEX", std::regex::icase);
    static const std::regex whenMouseReleasedPattern(R"REGEX(^when\s+mouse\s+button\s+(?:"([^"\n]+)"|([^"\s:]+))\s+is\s+released\s*:$)REGEX", std::regex::icase);
    static const std::regex keyReleasedPattern(R"REGEX(^on\s+key\s+"([^"\n]+)"\s+released\s*:$)REGEX", std::regex::icase);
    static const std::regex whenKeyReleasedPattern(R"REGEX(^when\s+key\s+"([^"\n]+)"\s+is\s+released\s*:$)REGEX", std::regex::icase);
    static const std::regex buttonPattern(R"REGEX(^on\s+click\s+button\s+"([^"\n]+)"\s*:$)REGEX", std::regex::icase);
    static const std::regex buttonClickPattern(R"REGEX(^on\s+button\s+click\s+"([^"\n]+)"\s*:$)REGEX", std::regex::icase);
    static const std::regex buttonClickedPattern(R"REGEX(^on\s+button\s+"([^"\n]+)"\s+(?:click|clicked)\s*:$)REGEX", std::regex::icase);
    static const std::regex whenButtonClickedPattern(R"REGEX(^when\s+button\s+"([^"\n]+)"\s+is\s+clicked\s*:$)REGEX", std::regex::icase);
    std::smatch match;
    if (text == "on mouse move:" || text == "on mouse moved:") {
        event.type = EventType::MouseMove;
        return true;
    }
    const auto parseMouseButtonEvent = [&](EventType type) {
        const auto rawButton = trim(match[1].matched ? match[1].str() : match[2].str());
        const auto button = canonicalMouseButton(rawButton);
        if (button != "LEFT" && button != "RIGHT" && button != "MIDDLE" &&
            button != "EXTRA1" && button != "EXTRA2") return false;
        event.type = type;
        event.selector = button;
        return true;
    };
    if (std::regex_match(header, match, mousePressPattern) ||
        std::regex_match(header, match, mousePressedPattern) ||
        std::regex_match(header, match, whenMousePressedPattern))
        return parseMouseButtonEvent(EventType::MousePress);
    if (std::regex_match(header, match, mouseReleasePattern) ||
        std::regex_match(header, match, mouseReleasedPattern) ||
        std::regex_match(header, match, whenMouseReleasedPattern))
        return parseMouseButtonEvent(EventType::MouseRelease);
    if (std::regex_match(header, match, keyPattern)) {
        const auto rawKey = trim(match[1].matched ? match[1].str() : match[2].str());
        if (rawKey.empty()) return false;
        event.type = EventType::KeyPress;
        event.selector = canonicalEventKey(rawKey);
        if (!isSupportedEventKeyName(event.selector)) return false;
        return true;
    }
    if (std::regex_match(header, match, keyPressedPattern) ||
        std::regex_match(header, match, whenKeyPressedPattern)) {
        const auto rawKey = trim(match[1].str());
        if (rawKey.empty()) return false;
        event.type = EventType::KeyPress;
        event.selector = canonicalEventKey(rawKey);
        if (!isSupportedEventKeyName(event.selector)) return false;
        return true;
    }
    if (std::regex_match(header, match, keyReleasePattern)) {
        const auto rawKey = trim(match[1].matched ? match[1].str() : match[2].str());
        if (rawKey.empty()) return false;
        event.type = EventType::KeyRelease;
        event.selector = canonicalEventKey(rawKey);
        if (!isSupportedEventKeyName(event.selector)) return false;
        return true;
    }
    if (std::regex_match(header, match, keyReleasedPattern) ||
        std::regex_match(header, match, whenKeyReleasedPattern)) {
        const auto rawKey = trim(match[1].str());
        if (rawKey.empty()) return false;
        event.type = EventType::KeyRelease;
        event.selector = canonicalEventKey(rawKey);
        if (!isSupportedEventKeyName(event.selector)) return false;
        return true;
    }
    if (std::regex_match(header, match, buttonPattern) ||
        std::regex_match(header, match, buttonClickPattern) ||
        std::regex_match(header, match, buttonClickedPattern) ||
        std::regex_match(header, match, whenButtonClickedPattern)) {
        const auto buttonId = canonicalSelector(match[1].str());
        if (buttonId.empty()) return false;
        event.type = EventType::ButtonClick;
        event.selector = buttonId;
        return true;
    }
    return false;
}

std::string eventHeaderHint(const std::string& line) {
    if (lower(line).find("load") != std::string::npos || lower(line).find("start") != std::string::npos)
        return "Use `on load:` or its aliases `on start:` and `on startup:`.";
    if (lower(line).find("every") != std::string::npos) return "Use `every 1 second:` or `every 250 milliseconds:`. The interval must be positive and no longer than 7 days.";
    if (lower(line).find("tick") != std::string::npos) return "Use `on tick:` for every logic tick, or `every 1 second:` for a scheduled interval.";
    if (lower(line).find("mouse") != std::string::npos && lower(line).find("release") != std::string::npos)
        return "Use `on release mouse button \"LEFT\":`, `on mouse button \"LEFT\" released:`, or `when mouse button \"LEFT\" is released:`.";
    if (lower(line).find("mouse") != std::string::npos && lower(line).find("press") != std::string::npos)
        return "Use `on press mouse button \"LEFT\":`, `on mouse button \"LEFT\" pressed:`, or `when mouse button \"LEFT\" is pressed:`.";
    if (lower(line).find("mouse") != std::string::npos)
        return "Use `on mouse move:` for pointer movement, or press/release mouse button events for button edges.";
    if (lower(line).find("release") != std::string::npos &&
        (lower(line).find("key") != std::string::npos || lower(line).find("escape") != std::string::npos))
        return "Use `on release key \"SPACE\":`, `on key \"SPACE\" released:`, or `when key \"SPACE\" is released:`.";
    if (lower(line).find("press") != std::string::npos || lower(line).find("key") != std::string::npos)
        return "Use `on press key \"SPACE\":`, `on key \"SPACE\" pressed:`, or `when key \"SPACE\" is pressed:`.";
    if (lower(line).find("click") != std::string::npos || lower(line).find("button") != std::string::npos)
        return "Use `on click button \"resume_btn\":`, `on button click \"resume_btn\":`, or `when button \"resume_btn\" is clicked:`.";
    if (lower(line).find("file") != std::string::npos || lower(line).find("attach") != std::string::npos)
        return "Use `on file drop:`; `on file dropped:`, `on file attach:`, and `on file attached:` are accepted aliases.";
    if (lower(line).find("tween") != std::string::npos)
        return "Use: on tween complete for entity \"boulder\":";
    if (lower(line).find("focus") != std::string::npos)
        return "Use: on entity \"player\" focus enter entity \"chest\": or on entity \"player\" focus exit entity \"chest\":";
    if (lower(line).find("trigger") != std::string::npos || lower(line).find("enter") != std::string::npos || lower(line).find("exit") != std::string::npos)
        return "Use: on entity \"player\" enter trigger \"door_area\": or on entity \"player\" exit trigger \"door_area\":";
    return "Valid event headers include: on load:, on tick:, every 1 second:, on press/release key \"SPACE\":, on press/release mouse button \"LEFT\":, on mouse move:, on click button \"button_id\":, on file attach:, named trigger enter/exit events, and named tween completion events.";
}

} // namespace

std::string canonicalVariableName(std::string_view raw) {
    auto name = trim(raw);
    if (name.size() >= 2 && name.front() == '{' && name.back() == '}') name = trim(std::string_view(name).substr(1, name.size() - 2));
    return lower(name);
}

std::string canonicalEventKey(std::string_view raw) {
    const auto key = upper(trim(raw));
    if (key == "RETURN") return "ENTER";
    if (key == "ESC") return "ESCAPE";
    return key.empty() ? "UNKNOWN" : key;
}

bool isSupportedEventKeyName(std::string_view raw) {
    const std::string key = canonicalEventKey(raw);
    if (key.size() == 1 && ((key[0] >= 'A' && key[0] <= 'Z') || (key[0] >= '0' && key[0] <= '9')))
        return true;
    static constexpr std::array<std::string_view, 25> specialKeys{{
        "SPACE", "ESCAPE", "ENTER", "TAB", "BACKSPACE",
        "LEFT", "RIGHT", "UP", "DOWN", "ADD", "SUBTRACT", "SHIFT", "CTRL",
        "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"
    }};
    return std::find(specialKeys.begin(), specialKeys.end(), key) != specialKeys.end();
}

bool isSupportedEngineSettingName(std::string_view raw) {
    std::string name = lower(trim(raw));
    if (name.starts_with("engine::")) name.erase(0, 8);
    static constexpr std::array<std::string_view, 22> settingNames{{
        "window_title", "window_width", "window_height", "vsync", "target_fps", "tick_rate",
        "gravity", "console_enabled", "show_debug_overlay", "texture_filter", "pixel_perfect",
        "lighting_enabled", "screen_flash", "ambient_light", "lighting_quality", "ui_scale",
        "ui_reference_width", "ui_reference_height", "world_view_height_tiles", "camera_follow",
        "resolution_mode", "font_path"
    }};
    return std::find(settingNames.begin(), settingNames.end(), name) != settingNames.end();
}

std::string canonicalMouseButton(std::string_view raw) {
    const auto button = upper(trim(raw));
    if (button == "LEFT" || button == "LMB" || button == "PRIMARY" || button == "BUTTON1" || button == "MOUSE1") return "LEFT";
    if (button == "RIGHT" || button == "RMB" || button == "SECONDARY" || button == "BUTTON2" || button == "MOUSE2") return "RIGHT";
    if (button == "MIDDLE" || button == "MMB" || button == "BUTTON3" || button == "MOUSE3") return "MIDDLE";
    if (button == "EXTRA1" || button == "X1" || button == "BUTTON4" || button == "MOUSE4") return "EXTRA1";
    if (button == "EXTRA2" || button == "X2" || button == "BUTTON5" || button == "MOUSE5") return "EXTRA2";
    return button.empty() ? "UNKNOWN" : button;
}

// Load project scripts in a stable filename order. Stable ordering makes startup
// behavior reproducible and keeps diagnostics consistent from one run to the next.
ScriptProgram ScriptParser::parseDirectory(const std::filesystem::path& directory) const {
    ScriptProgram combined;
    std::error_code ec;
    if (!std::filesystem::exists(directory, ec) || !std::filesystem::is_directory(directory, ec)) {
        appendDiagnostic(combined.diagnostics, {false, directory, 0, "The scripts directory could not be found.",
                                        "This check is read-only. Launch `cx-engine <project-folder>` or interactive `cx-cli <project-folder>` once to scaffold an empty project, or create `scripts/` and add a `.cx` file.", 1, 1});
        return combined;
    }
    std::vector<std::filesystem::path> files;
    for (std::filesystem::recursive_directory_iterator it(directory, ec), end; it != end && !ec; it.increment(ec)) {
        if (it->is_regular_file(ec) && lower(it->path().extension().string()) == ".cx") files.push_back(it->path());
    }
    if (ec) appendDiagnostic(combined.diagnostics, {true, directory, 0, "Some script files could not be scanned: " + ec.message(),
                                            "Check that the scripts folder is readable.", 1, 1});
    std::sort(files.begin(), files.end());
    for (const auto& file : files) {
        auto part = parseFile(file);
        ++combined.filesLoaded;
        combined.bootstrap.insert(combined.bootstrap.end(), std::make_move_iterator(part.bootstrap.begin()), std::make_move_iterator(part.bootstrap.end()));
        combined.handlers.insert(combined.handlers.end(), std::make_move_iterator(part.handlers.begin()), std::make_move_iterator(part.handlers.end()));
        combined.canvases.insert(combined.canvases.end(), std::make_move_iterator(part.canvases.begin()), std::make_move_iterator(part.canvases.end()));
        for (auto& [name, function] : part.functions) {
            if (!combined.functions.emplace(name, std::move(function)).second) {
                appendDiagnostic(combined.diagnostics, {false, function.file, function.line,
                    "Duplicate function definition `" + name + "` across script files.",
                    "Rename one of the functions; function names must be unique across scripts.", 1, static_cast<int>(name.size())});
            }
        }
        appendDiagnostics(combined.diagnostics, std::move(part.diagnostics));
    }
    if (files.empty()) appendDiagnostic(combined.diagnostics, {true, directory, 0, "No `.cx` files were found in the scripts folder.",
                                                       "Place one or more `.cx` files under scripts/. The interactive runtime can scaffold a new empty project folder.", 1, 1});
    std::unordered_set<std::string> canvasNames;
    for (const auto& canvas : combined.canvases) {
        if (!canvasNames.insert(lower(canvas.name)).second)
            appendDiagnostic(combined.diagnostics, {false, canvas.file, canvas.line, "Duplicate canvas name: `" + canvas.name + "`.",
                                            "Each canvas must have a unique name. Rename one of the canvas declarations.", 1, static_cast<int>(canvas.name.size())});
    }
    appendDiagnostics(combined.diagnostics, validateScriptProgramExpressions(combined));
    return combined;
}

ScriptProgram ScriptParser::parseFile(const std::filesystem::path& file) const {
    std::ifstream input(file);
    if (!input) {
        ScriptProgram program;
        appendDiagnostic(program.diagnostics, {false, file, 0, "The script file could not be opened.",
                                       "Check that the file exists and that the engine has permission to read it.", 1, 1});
        return program;
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return parseText(buffer.str(), file);
}

// This is the main parsing entry point. It handles top-level declarations and attaches
// parsed bodies to a ScriptProgram; it collects diagnostics so the caller can show all
// detected problems at once instead of stopping at the first typo.
ScriptProgram ScriptParser::parseText(const std::string& text, const std::filesystem::path& sourceName) const {
    ScriptProgram program;
    if (sourceName != "<memory>" && sourceName != "<console>") program.filesLoaded = 1;
    const auto lines = prepareLines(text);
    std::size_t index = 0;
    while (index < lines.size()) {
        const auto line = lines[index];
        if (line.indent != 0) {
            appendDiagnostic(program.diagnostics, {false, sourceName, line.number, "Unexpected indentation at the top level.",
                                           "Top-level declarations start at the far left. Only statements inside an event, if, or canvas are indented.", 1, 1});
            ++index;
            continue;
        }
        FunctionHeaderParts functionHeader;
        if (parseFunctionHeader(line.text, functionHeader)) {
            ScriptFunction function;
            function.name = functionHeader.name;
            function.file = sourceName;
            function.line = line.number;

            if (!functionHeader.suffix.empty()) {
                std::string writtenReturnType;
                if (startsWithInsensitive(functionHeader.suffix, "returns ")) {
                    writtenReturnType = trim(std::string_view(functionHeader.suffix).substr(8));
                } else if (startsWithInsensitive(functionHeader.suffix, "::")) {
                    // Skript's traditional return-type marker is retained alongside
                    // the more readable "returns type" spelling.
                    writtenReturnType = trim(std::string_view(functionHeader.suffix).substr(2));
                } else {
                    appendDiagnostic(program.diagnostics, {false, sourceName, line.number,
                        "Unknown function signature clause: " + functionHeader.suffix,
                        "Use an optional return declaration such as returns number or :: number before the colon.",
                        1, static_cast<int>(line.text.size())});
                }
                if (!writtenReturnType.empty()) {
                    function.returnType = normalizeFunctionType(writtenReturnType);
                    function.hasReturnType = true;
                    if (!isSupportedFunctionType(function.returnType)) {
                        appendDiagnostic(program.diagnostics, {false, sourceName, line.number,
                            "Unsupported function return type: " + writtenReturnType,
                            "Use any, number/integer, text/string, boolean, object, sprite, entity, or none.",
                            1, static_cast<int>(line.text.size())});
                        function.returnType = "any";
                    }
                } else if (functionHeader.suffix == "::") {
                    appendDiagnostic(program.diagnostics, {false, sourceName, line.number,
                        "A function return-type marker needs a type.",
                        "Write `:: number`, `returns text`, or another supported return type.", 1, static_cast<int>(line.text.size())});
                }
            }

            std::unordered_set<std::string> seen;
            bool optionalParameterSeen = false;
            if (!functionHeader.parameters.empty()) {
                for (const auto& rawParameter : splitTopLevelComma(functionHeader.parameters)) {
                    const std::size_t defaultMarker = findTopLevelDefaultEquals(rawParameter);
                    const bool hasDefault = defaultMarker != std::string::npos;
                    const std::string declaration = trim(hasDefault ?
                        std::string_view(rawParameter).substr(0, defaultMarker) : std::string_view(rawParameter));
                    const std::string defaultExpression = hasDefault ?
                        trim(std::string_view(rawParameter).substr(defaultMarker + 1)) : std::string{};

                    const std::size_t typeMarker = findTopLevelCharacter(declaration, ':');
                    std::string parameterName = trim(typeMarker == std::string::npos ?
                        std::string_view(declaration) : std::string_view(declaration).substr(0, typeMarker));
                    std::string parameterType = typeMarker == std::string::npos ? "any" :
                        normalizeFunctionType(trim(std::string_view(declaration).substr(typeMarker + 1)));

                    if (parameterName.size() >= 2 && parameterName.front() == '{' && parameterName.back() == '}')
                        parameterName = trim(std::string_view(parameterName).substr(1, parameterName.size() - 2));
                    if (parameterName.starts_with("_")) parameterName.erase(parameterName.begin());
                    if (parameterName.empty() ||
                        !(std::isalpha(static_cast<unsigned char>(parameterName.front())) || parameterName.front() == '_') ||
                        !std::all_of(parameterName.begin() + 1, parameterName.end(), [](unsigned char c) { return std::isalnum(c) || c == '_'; })) {
                        appendDiagnostic(program.diagnostics, {false, sourceName, line.number,
                            "Function parameter names must be simple identifiers.",
                            "Use function clamp(value: number, maximum: number): and read them as local variables.", 1, static_cast<int>(line.text.size())});
                        continue;
                    }
                    if (typeMarker != std::string::npos && !isSupportedFunctionType(parameterType)) {
                        appendDiagnostic(program.diagnostics, {false, sourceName, line.number,
                            "Unsupported function parameter type: " + parameterType,
                            "Use any, number, text/string, boolean, object, sprite, entity, or none.", 1, static_cast<int>(line.text.size())});
                        continue;
                    }
                    if (hasDefault && defaultExpression.empty()) {
                        appendDiagnostic(program.diagnostics, {false, sourceName, line.number,
                            "A function default argument needs a value.",
                            "Give the parameter a default expression, such as name: text = \"friend\".", 1, static_cast<int>(line.text.size())});
                        continue;
                    }
                    if (!hasDefault && optionalParameterSeen) {
                        appendDiagnostic(program.diagnostics, {false, sourceName, line.number,
                            "A required function parameter cannot follow a parameter with a default.",
                            "Move required parameters before optional parameters, or give this parameter a default too.", 1, static_cast<int>(line.text.size())});
                        continue;
                    }
                    if (hasDefault) optionalParameterSeen = true;
                    const std::string normalizedName = lower(parameterName);
                    if (!seen.insert(normalizedName).second) {
                        appendDiagnostic(program.diagnostics, {false, sourceName, line.number,
                            "Duplicate function parameter: " + parameterName,
                            "Give every parameter a unique name.", 1, static_cast<int>(line.text.size())});
                        continue;
                    }
                    function.parameters.push_back({normalizedName, parameterType, defaultExpression, hasDefault});
                }
            }

            ++index;
            function.body = parseStatements(lines, index, 0, sourceName, program.diagnostics);
            if (function.body.empty()) appendDiagnostic(program.diagnostics, {true, sourceName, line.number,
                "This function has no statements.", "Indent at least one statement beneath the function header.", 1, 1});
            if (!program.functions.emplace(function.name, std::move(function)).second)
                appendDiagnostic(program.diagnostics, {false, sourceName, line.number,
                    "A function with that name is already defined.", "Rename the function so each script function has a unique name.", 1, static_cast<int>(line.text.size())});
            continue;
        }
        EventHandler event;
        if (parseEventHeader(line.text, event)) {
            event.file = sourceName; event.line = line.number;
            ++index;
            event.body = parseStatements(lines, index, 0, sourceName, program.diagnostics);
            if (event.body.empty()) appendDiagnostic(program.diagnostics, {true, sourceName, line.number, "This event has no statements.", "Indent at least one statement under the event header.", 1, 1});
            program.handlers.push_back(std::move(event));
            continue;
        }
        static const std::regex canvasPattern(R"REGEX(^canvas\s+"([^"\n]+)"\s*:$)REGEX", std::regex::icase);
        std::smatch match;
        if (std::regex_match(line.text, match, canvasPattern)) {
            CanvasDefinition canvas;
            canvas.name = match[1].str(); canvas.file = sourceName; canvas.line = line.number;
            ++index;
            bool sawLine = false;
            while (index < lines.size() && lines[index].indent > 0) {
                sawLine = true;
                if (lines[index].indent != 4) appendDiagnostic(program.diagnostics, {false, sourceName, lines[index].number,
                    "Canvas elements must be indented exactly one level.", "Use one indentation level (two spaces, four spaces, or one tab depending on this file's detected style).", 1, 1});
                auto element = parseCanvasElement(lines[index], sourceName, program.diagnostics);
                if (element) {
                    if (!element->id.empty()) {
                        for (const auto& existing : canvas.elements) {
                            if (!existing.id.empty() && lower(existing.id) == lower(element->id))
                                appendDiagnostic(program.diagnostics, {false, sourceName, lines[index].number, "Duplicate button id: `" + element->id + "`.",
                                    "Button ids must be unique within their canvas. Give this button a different id.", 1, static_cast<int>(element->id.size())});
                        }
                    }
                    canvas.elements.push_back(std::move(*element));
                }
                ++index;
            }
            if (!sawLine) appendDiagnostic(program.diagnostics, {true, sourceName, line.number, "This canvas has no elements.", "Add an indented create panel, create text, or create button line.", 1, 1});
            for (std::size_t elementIndex = 0; elementIndex < canvas.elements.size(); ++elementIndex) {
                const auto& element = canvas.elements[elementIndex];
                if (element.layoutMode != CanvasLayoutMode::Relative) continue;
                const bool hasEarlierTarget = std::any_of(canvas.elements.begin(), canvas.elements.begin() + static_cast<std::ptrdiff_t>(elementIndex), [&](const CanvasElement& prior) {
                    return lower(prior.id) == lower(element.relativeToId);
                });
                if (!hasEarlierTarget) {
                    appendDiagnostic(program.diagnostics, {false, sourceName, element.line,
                        "Relative UI element `" + element.id + "` references `" + element.relativeToId + "`, which must be defined earlier in the same canvas.",
                        "Create the target button/panel first, then place dependent elements to its left, right, above, or below.", 1, static_cast<int>(element.id.size())});
                }
            }
            program.canvases.push_back(std::move(canvas));
            continue;
        }
        if (startsWithInsensitive(line.text, "on ") || startsWithInsensitive(line.text, "every ")) {
            appendDiagnostic(program.diagnostics, {false, sourceName, line.number, "I couldn't understand this event header: `" + line.text + "`.",
                                           eventHeaderHint(line.text), 1, static_cast<int>(line.text.size())});
            ++index;
            // Consume the event's indented block so it doesn't produce a cascade of misleading top-level errors.
            while (index < lines.size() && lines[index].indent > 0) ++index;
            continue;
        }
        if (((startsWithInsensitive(line.text, "if ") || startsWithInsensitive(line.text, "loop ") ||
              startsWithInsensitive(line.text, "while ")) && endsWithColon(line.text))) {
            std::vector<Diagnostic> statementDiagnostics;
            auto maybeStatement = parseStatement(line, sourceName, statementDiagnostics);
            appendDiagnostics(program.diagnostics, std::move(statementDiagnostics));
            ++index;
            if (maybeStatement) {
                Statement statement = std::move(*maybeStatement);
                statement.body = parseStatements(lines, index, line.indent, sourceName, program.diagnostics);
                if (statement.body.empty()) {
                    const std::string label = statement.type == StatementType::If ? "if" : ((statement.type == StatementType::LoopTimes || statement.type == StatementType::LoopList) ? "loop" : "while loop");
                    appendDiagnostic(program.diagnostics, {true, sourceName, line.number,
                        "This top-level " + label + " block is empty.", "Indent at least one statement beneath the block header.", 1, 1});
                }
                parseConditionalBranches(statement, lines, index, line, sourceName, program.diagnostics);
                if (referencesEventLocal(statement)) {
                    appendDiagnostic(program.diagnostics, {false, sourceName, line.number,
                        "Event-local variables (for example, {_score}) are only available while an event is running.",
                        "Move this block inside an event such as `on load:` or use a global variable such as {score}.",
                        1, static_cast<int>(line.text.size()), line.text});
                } else {
                    program.bootstrap.push_back(std::move(statement));
                }
            }
            continue;
        }
        if (startsWithInsensitive(line.text, "set ") || startsWithInsensitive(line.text, "add ") ||
            startsWithInsensitive(line.text, "give ") || startsWithInsensitive(line.text, "subtract ") ||
            startsWithInsensitive(line.text, "remove ") || startsWithInsensitive(line.text, "toggle ") ||
            startsWithInsensitive(line.text, "log ") || startsWithInsensitive(line.text, "broadcast ") || startsWithInsensitive(line.text, "send ") ||
            startsWithInsensitive(line.text, "delete ") || startsWithInsensitive(line.text, "clear ") ||
            startsWithInsensitive(line.text, "reset ") || startsWithInsensitive(line.text, "return")) {
            std::vector<Diagnostic> statementDiagnostics;
            auto statement = parseStatement(line, sourceName, statementDiagnostics);
            appendDiagnostics(program.diagnostics, std::move(statementDiagnostics));
            if (statement) {
                if (referencesEventLocal(*statement)) {
                    appendDiagnostic(program.diagnostics, {false, sourceName, line.number,
                        "Event-local variables (for example, {_score}) are only available while an event is running.",
                        "Move this command inside an event such as `on load:` or use a global variable such as {score}.",
                        1, static_cast<int>(line.text.size()), line.text});
                } else {
                    program.bootstrap.push_back(std::move(*statement));
                }
            }
            ++index;
            continue;
        }
        if (startsWithInsensitive(line.text, "canvas") && !std::regex_match(line.text, match, canvasPattern)) {
            appendDiagnostic(program.diagnostics, {false, sourceName, line.number, "Canvas declarations use a quoted name and end with a colon.",
                                           "Example: canvas \"PauseMenu\":", 1, static_cast<int>(line.text.size())});
            ++index;
            continue;
        }
        std::vector<Diagnostic> statementDiagnostics;
        auto possibleStatement = parseStatement(line, sourceName, statementDiagnostics);
        if (possibleStatement) {
            if (referencesEventLocal(*possibleStatement)) {
                appendDiagnostic(program.diagnostics, {false, sourceName, line.number,
                    "Event-local variables (for example, {_score}) are only available while an event is running.",
                    "Move this command inside an event such as `on load:` or use a global variable such as {score}.",
                    1, static_cast<int>(line.text.size()), line.text});
            } else {
                program.bootstrap.push_back(std::move(*possibleStatement));
            }
            ++index;
            continue;
        }
        if (!statementDiagnostics.empty()) {
            appendDiagnostics(program.diagnostics, std::move(statementDiagnostics));
        } else {
            appendDiagnostic(program.diagnostics, {false, sourceName, line.number, "Unknown top-level declaration: `" + line.text + "`.",
                "At the top level, use an event header, a `canvas \"Name\":` declaration, or a global command such as `set {score} to 0`.",
                1, static_cast<int>(line.text.size())});
        }
        ++index;
    }
    return program;
}

} // namespace cx
