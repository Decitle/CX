#include "cx/runtime.hpp"
#include "cx/script.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
int failures = 0;
void expect(bool condition, const std::string& message) {
    if (condition) return;
    ++failures;
    std::cerr << "FAIL: " << message << '\n';
}
void write(const std::filesystem::path& path, const std::string& contents) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << contents;
    if (!out) throw std::runtime_error("could not write script fixture");
}
}

int main() {
    const std::string script = R"CX(
set {score} to 4
increase {score} by 3
decrease {score} by 2
set {items::*} to "potion", "key", "potion", 2
remove "potion" from {items::*}
remove all "potion" from {items::*}
add "gem" to {items::*}
give 2 to {score}
give "coin" to {items::*}
remove every "key" from {items::*}
set {temporary} to "discard"
reset {temporary}
log "canonical developer log"
broadcast "legacy broadcast alias"
send "legacy send alias"
)CX";
    const auto parsed = cx::ScriptParser{}.parseText(script);
    expect(parsed.diagnostics.empty(), "Skript-style variable effects should parse without diagnostics");
    expect(parsed.bootstrap.size() == 15, "every variable and output effect should produce one statement");
    if (parsed.bootstrap.size() == 15) {
        expect(parsed.bootstrap[1].type == cx::StatementType::Add, "increase maps to the numeric/list add effect");
        expect(parsed.bootstrap[2].type == cx::StatementType::Subtract, "decrease maps to the numeric/list subtract effect");
        expect(parsed.bootstrap[4].type == cx::StatementType::Subtract, "remove maps to the list subtraction effect");
        expect(parsed.bootstrap[5].property == "all", "remove all preserves the all-matches intent");
        expect(parsed.bootstrap[6].type == cx::StatementType::Add, "add to list remains supported");
        expect(parsed.bootstrap[7].type == cx::StatementType::Add, "give amount to variable aliases add");
        expect(parsed.bootstrap[8].type == cx::StatementType::Add, "give value to list aliases add");
        expect(parsed.bootstrap[9].property == "all", "remove every aliases remove all");
        expect(parsed.bootstrap[11].type == cx::StatementType::DeleteVariable, "reset aliases clearing a variable");
        expect(parsed.bootstrap[11].target == "temporary", "reset must preserve the complete target variable name");
        expect(parsed.bootstrap[12].type == cx::StatementType::Broadcast &&
               parsed.bootstrap[12].expression == "\"canonical developer log\"",
               "log is the canonical developer-output effect");
        expect(parsed.bootstrap[13].type == cx::StatementType::Broadcast &&
               parsed.bootstrap[13].expression == "\"legacy broadcast alias\"",
               "broadcast remains a compatibility alias for log");
        expect(parsed.bootstrap[14].type == cx::StatementType::Broadcast &&
               parsed.bootstrap[14].expression == "\"legacy send alias\"",
               "send remains a compatibility alias for log");
    }

    const auto root = std::filesystem::temp_directory_path() / "cx-variable-effect-syntax";
    std::filesystem::remove_all(root);
    write(root / "scripts" / "main.cx", script);
    cx::Runtime runtime(root);
    expect(runtime.loadScripts(), "the variable effect fixture should execute");
    expect(!runtime.hasErrors(), "valid variable effects should not produce runtime errors");
    expect(runtime.getGlobal("score").numberOr(-1.0) == 7.0,
           "increase/decrease and give should produce the expected numeric result");
    const std::string report = runtime.variableReport();
    expect(report.find("potion") == std::string::npos && report.find("key") == std::string::npos,
           "remove all and remove every should remove all matching list entries");
    expect(report.find("gem") != std::string::npos && report.find("coin") != std::string::npos,
           "add and give should append values to the list");
    expect(runtime.getGlobal("temporary").isNull(), "reset should clear an assigned variable");
    const auto hasLogMessage = [&](const std::string& message) {
        return std::find(runtime.logs().begin(), runtime.logs().end(), message) != runtime.logs().end();
    };
    expect(hasLogMessage("canonical developer log") &&
           hasLogMessage("legacy broadcast alias") &&
           hasLogMessage("legacy send alias"),
           "log, broadcast, and send should all append their evaluated text to the developer log");
    std::filesystem::remove_all(root);

    if (failures != 0) {
        std::cerr << "CX_VARIABLE_EFFECT_SYNTAX_TESTS_FAILED failures=" << failures << '\n';
        return 1;
    }
    std::cout << "CX_VARIABLE_EFFECT_SYNTAX_TESTS_OK\n";
    return 0;
}
