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
    const std::string source = R"java(
package sample.service;

import sample.model.User;
import static sample.model.Utility.normalize;

public class AccountService<T> {
    private User current;
    private static final int LIMIT = 10;

    public AccountService(User user) {
        this.current = user;
        new User();
    }

    public User load(String id) {
        return Utility.load(id);
    }

    public User load(String id, int limit) {
        return Utility.load(id);
    }

    class Nested {
        void run() {
            normalize("value");
        }
    }
}

interface Lookup {
    User find(String id);
}

@interface Marker {}

enum Status { ACTIVE, DISABLED }

record Pair(String left, String right) {}
)java";

    const ParserResult result =
        parseJavaSource(source, "src/AccountService.java");
    require(!result.hasSyntaxErrors, "Java fixture has syntax errors");
    require(findSymbol(result, "CLASS", "sample.service.AccountService") != nullptr &&
                findSymbol(result, "FIELD", "sample.service.AccountService.current") != nullptr &&
                findSymbol(result, "FIELD", "sample.service.AccountService.LIMIT") != nullptr,
            "Java class or fields were not extracted");
    require(findSymbol(
                result,
                "CONSTRUCTOR",
                "sample.service.AccountService.AccountService") != nullptr &&
                findSymbol(
                    result,
                    "METHOD",
                    "sample.service.AccountService.load") != nullptr,
            "Java constructors or methods were not extracted");
    const Symbol *firstLoad = nullptr;
    bool distinctLoadOverloadFound = false;
    for (const Symbol &symbol : result.symbols)
    {
        if (symbol.kind == "METHOD" &&
            symbol.qualifiedName == "sample.service.AccountService.load")
        {
            if (firstLoad != nullptr)
            {
                require(firstLoad->id != symbol.id,
                        "Overloaded Java methods have identical symbol IDs");
                distinctLoadOverloadFound = true;
                break;
            }
            firstLoad = &symbol;
        }
    }
    require(distinctLoadOverloadFound,
            "Java overloads were not both extracted");
    require(findSymbol(
                result,
                "CLASS",
                "sample.service.AccountService.Nested") != nullptr &&
                findSymbol(
                    result,
                    "METHOD",
                    "sample.service.AccountService.Nested.run") != nullptr,
            "Nested Java types were not qualified correctly");
    require(findSymbol(result, "INTERFACE", "sample.service.Lookup") != nullptr &&
                findSymbol(result, "ENUM", "sample.service.Status") != nullptr &&
                findSymbol(result, "CLASS", "sample.service.Marker") != nullptr &&
                findSymbol(
                    result,
                    "ENUMERATOR",
                    "sample.service.Status.ACTIVE") != nullptr &&
                findSymbol(result, "CLASS", "sample.service.Pair") != nullptr &&
                findSymbol(
                    result,
                    "FIELD",
                    "sample.service.Pair.left") != nullptr,
            "Java interfaces, enums, or records were not extracted");
    require(result.includes.size() == 2 &&
                result.includes[0].path == "sample/model/User" &&
                result.includes[0].style == "module" &&
                result.includes[1].path == "sample/model/Utility/normalize",
            "Java imports were not extracted");

    const Symbol *constructor = findSymbol(
        result,
        "CONSTRUCTOR",
        "sample.service.AccountService.AccountService");
    const Symbol *load = findSymbol(
        result,
        "METHOD",
        "sample.service.AccountService.load");
    const Symbol *nestedRun = findSymbol(
        result,
        "METHOD",
        "sample.service.AccountService.Nested.run");
    require(constructor != nullptr && load != nullptr && nestedRun != nullptr,
            "Java call-site owners were not extracted");
    bool constructorCallFound = false;
    bool methodCallFound = false;
    bool nestedCallFound = false;
    for (const CallSite &call : result.callSites)
    {
        if (call.calleeExpression == "new User" &&
            call.callerSymbolId == constructor->id)
        {
            constructorCallFound = true;
        }
        if (call.calleeExpression == "Utility.load" &&
            call.callerSymbolId == load->id)
        {
            methodCallFound = true;
        }
        if (call.calleeExpression == "normalize" &&
            call.callerSymbolId == nestedRun->id)
        {
            nestedCallFound = true;
        }
    }
    require(constructorCallFound && methodCallFound && nestedCallFound,
            "Java method or constructor call sites were not extracted");

    const ParserResult repeated =
        parseJavaSource(source, "src/AccountService.java");
    require(repeated.symbols.size() == result.symbols.size(),
            "Repeated Java parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(repeated.symbols[i].id == result.symbols[i].id,
                "Java symbol IDs were not deterministic");
    }

    const ParserResult shifted =
        parseJavaSource("\n\n" + source, "src/AccountService.java");
    require(shifted.symbols.size() == result.symbols.size(),
            "Line-shifted Java parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(shifted.symbols[i].id == result.symbols[i].id,
                "Java symbol IDs changed after a line-only shift");
    }

    const ParserResult malformed =
        parseJavaSource("class Broken { void f( { }", "Broken.java");
    require(malformed.hasSyntaxErrors,
            "Malformed Java syntax was not diagnosed");

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
