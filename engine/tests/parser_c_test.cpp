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
    const std::string source = R"c(
#include <stddef.h>

typedef struct Node
{
    int value;
    struct Node *next;
} Node;

enum Status { STATUS_READY, STATUS_DONE };
typedef enum Status Status;

union Value
{
    int integer;
    double real;
};

int sum(int left, int right);

int sum(int left, int right)
{
    return left + right;
}

int main(void)
{
    Node node = (Node){ .value = sum(1, 2), .next = NULL };
    int values[] = { [2] = node.value };
    return values[2];
}
)c";

    const ParserResult result = parseCSource(source, "sample.c");
    require(!result.hasSyntaxErrors, "C fixture has syntax errors");
    require(findSymbol(result, "STRUCT", "Node") != nullptr,
            "C struct definition was not extracted");
    require(findSymbol(result, "UNION", "Value") != nullptr,
            "C union definition was not extracted");
    require(findSymbol(result, "ENUM", "Status") != nullptr,
            "C enum definition was not extracted");
    require(findSymbol(result, "ENUMERATOR", "STATUS_READY") != nullptr &&
                findSymbol(result, "ENUMERATOR", "STATUS_DONE") != nullptr,
            "C enum entries were not extracted");
    require(findSymbol(result, "TYPE_ALIAS", "Node") != nullptr &&
                findSymbol(result, "TYPE_ALIAS", "Status") != nullptr,
            "C typedef aliases were not extracted");
    require(findSymbol(result, "FUNCTION", "sum") != nullptr &&
                findSymbol(result, "FUNCTION", "main") != nullptr,
            "C functions were not extracted");
    require(result.includes.size() == 1 &&
                result.includes.front().style == "system",
            "C include directive was not extracted");

    bool sumCallFound = false;
    for (const CallSite &call : result.callSites)
    {
        if (call.calleeExpression == "sum" &&
            call.argumentCount == 2 &&
            call.callerSymbolId ==
                findSymbol(result, "FUNCTION", "main")->id)
        {
            sumCallFound = true;
        }
    }
    require(sumCallFound, "C function call site was not extracted");

    const ParserResult repeated = parseCSource(source, "sample.c");
    require(repeated.symbols.size() == result.symbols.size(),
            "Repeated C parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(repeated.symbols[i].id == result.symbols[i].id,
                "C symbol IDs were not deterministic");
    }

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
