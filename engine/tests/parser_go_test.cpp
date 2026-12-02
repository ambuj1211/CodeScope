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
    const std::string source = R"go(
package service

import (
    "fmt"
    users "example.com/app/users"
)

const Limit = 10
var DefaultName = "guest"

type Account struct {
    Name string
    Balance float64
}

type Loader interface {
    Load(string) (Account, error)
}

type ID = string

func (a *Account) Load(id string) (Account, error) {
    fmt.Println(id)
    return *a, nil
}

func Normalize(value string) string {
    return LoadValue(value)
}

func LoadValue(value string) string {
    return value
}
)go";

    const ParserResult result =
        parseGoSource(source, "pkg/service/account.go");
    require(!result.hasSyntaxErrors, "Go fixture has syntax errors");
    require(findSymbol(result, "STRUCT", "service.Account") != nullptr &&
                findSymbol(result, "FIELD", "service.Account.Name") != nullptr &&
                findSymbol(result, "FIELD", "service.Account.Balance") != nullptr,
            "Go structs or fields were not extracted");
    require(findSymbol(result, "INTERFACE", "service.Loader") != nullptr &&
                findSymbol(result, "METHOD", "service.Loader.Load") != nullptr &&
                findSymbol(result, "TYPE_ALIAS", "service.ID") != nullptr,
            "Go interfaces or aliases were not extracted");
    require(findSymbol(result, "CONSTANT", "service.Limit") != nullptr &&
                findSymbol(result, "VARIABLE", "service.DefaultName") != nullptr &&
                findSymbol(result, "METHOD", "service.Account.Load") != nullptr &&
                findSymbol(result, "FUNCTION", "service.Normalize") != nullptr &&
                findSymbol(result, "FUNCTION", "service.LoadValue") != nullptr,
            "Go functions, methods, constants, or variables were not extracted");
    require(result.includes.size() == 2 &&
                result.includes[0].path == "fmt" &&
                result.includes[1].path == "example.com/app/users",
            "Go imports were not extracted");

    const Symbol *method =
        findSymbol(result, "METHOD", "service.Account.Load");
    const Symbol *normalize =
        findSymbol(result, "FUNCTION", "service.Normalize");
    require(method != nullptr && normalize != nullptr,
            "Go caller symbols were not extracted");
    bool printlnFound = false;
    bool normalizeCallFound = false;
    for (const CallSite &call : result.callSites)
    {
        if (call.calleeExpression == "fmt.Println" &&
            call.callerSymbolId == method->id)
        {
            printlnFound = true;
        }
        if (call.calleeExpression == "LoadValue" &&
            call.callerSymbolId == normalize->id)
        {
            normalizeCallFound = true;
        }
    }
    require(printlnFound && normalizeCallFound,
            "Go call sites were not associated with their callers");

    const ParserResult repeated =
        parseGoSource(source, "pkg/service/account.go");
    require(repeated.symbols.size() == result.symbols.size(),
            "Repeated Go parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(repeated.symbols[i].id == result.symbols[i].id,
                "Go symbol IDs were not deterministic");
    }

    const ParserResult shifted =
        parseGoSource("\n\n" + source, "pkg/service/account.go");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(shifted.symbols[i].id == result.symbols[i].id,
                "Go symbol IDs changed after a line-only shift");
    }

    const ParserResult malformed =
        parseGoSource("package service\nfunc broken( {\n", "broken.go");
    require(malformed.hasSyntaxErrors,
            "Malformed Go syntax was not diagnosed");

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
