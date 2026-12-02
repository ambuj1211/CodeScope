#include "cpp_parser.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
const Symbol *findSymbol(
    const ParserResult &result,
    const std::string &kind,
    const std::string &qualifiedName)
{
    for (const Symbol &symbol : result.symbols)
    {
        if (symbol.kind == kind && symbol.qualifiedName == qualifiedName)
            return &symbol;
    }
    return nullptr;
}

void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}
}

int main() try
{
    const std::string source = R"sh(
MESSAGE="hello"

greet() {
    local name="$1"
    printf '%s %s\n' "$MESSAGE" "$name"
}

source ./shell_helper
. ./dot_helper
source ../outside.sh
source "$SCRIPT_DIR/dynamic.sh"
)sh";
    const ParserResult result =
        parseShellSource(source, "scripts/service.sh");
    require(!result.hasSyntaxErrors, "Shell fixture has syntax errors");
    const Symbol *greet = findSymbol(result, "FUNCTION", "greet");
    require(
        greet != nullptr &&
            findSymbol(result, "VARIABLE", "MESSAGE") != nullptr &&
            findSymbol(result, "VARIABLE", "greet::name") != nullptr,
        "Shell function or variable symbols were not extracted");
    require(
        result.includes.size() == 3 &&
            result.includes[0].path == "./shell_helper" &&
            result.includes[0].style == "relative" &&
            result.includes[1].path == "./dot_helper" &&
            result.includes[1].style == "relative" &&
            result.includes[2].path == "../outside.sh" &&
            result.includes[2].style == "relative",
        "Shell static source dependencies were not extracted");

    bool callFound = false;
    for (const CallSite &call : result.callSites)
    {
        require(greet != nullptr && call.callerSymbolId == greet->id,
                "Shell call site was not associated with its function");
        callFound |= call.calleeExpression == "printf";
    }
    require(callFound, "Shell command calls were not extracted");

    const ParserResult repeated =
        parseShellSource(source, "scripts/service.sh");
    require(repeated.symbols.size() == result.symbols.size(),
            "Repeated Shell parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
        require(repeated.symbols[i].id == result.symbols[i].id,
                "Shell symbol IDs were not deterministic");

    const ParserResult shifted =
        parseShellSource("\n\n" + source, "scripts/service.sh");
    require(shifted.symbols.size() == result.symbols.size(),
            "Line-shifted Shell parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
        require(shifted.symbols[i].id == result.symbols[i].id,
                "Shell symbol IDs changed after a line-only shift");

    const ParserResult malformed =
        parseShellSource("greet() {\n  printf 'broken'\n", "broken.sh");
    require(malformed.hasSyntaxErrors,
            "Malformed Shell syntax was not diagnosed");

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
