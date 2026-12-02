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
    const std::string minimal = R"cs(
namespace Sample;
public class Account
{
    public string Name { get; set; }
}
)cs";
    const ParserResult minimalResult =
        parseCSharpSource(minimal, "Account.cs");
    require(minimalResult.symbols.size() >= 1,
            "Minimal C# class was not extracted");

    const std::string source = R"cs(
using System;
using Example.Models;

namespace Sample.Service;

public class Account
{
    public string Name { get; set; }
    private int balance;

    public Account(string name)
    {
        Name = name;
        Console.WriteLine(name);
    }

    public string Load(string id)
    {
        return Helper.Load(id);
    }

    public string Load(string id, int limit)
    {
        return Helper.Load(id);
    }
}

public interface IRepository
{
    Account Find(string id);
}

public enum Status
{
    Active,
    Disabled
}
)cs";

    const ParserResult result =
        parseCSharpSource(source, "Sample/Service/Account.cs");
    require(!result.hasSyntaxErrors, "C# fixture has syntax errors");
    require(findSymbol(result, "CLASS", "Sample.Service.Account") != nullptr &&
                findSymbol(result, "PROPERTY", "Sample.Service.Account.Name") != nullptr &&
                findSymbol(result, "FIELD", "Sample.Service.Account.balance") != nullptr,
            "C# classes, properties, or fields were not extracted");
    require(findSymbol(result, "CONSTRUCTOR", "Sample.Service.Account.Account") != nullptr &&
                findSymbol(result, "METHOD", "Sample.Service.Account.Load") != nullptr &&
                findSymbol(result, "INTERFACE", "Sample.Service.IRepository") != nullptr &&
                findSymbol(result, "ENUM", "Sample.Service.Status") != nullptr &&
                findSymbol(result, "ENUMERATOR", "Sample.Service.Status.Active") != nullptr,
            "C# constructors, methods, interfaces, or enums were not extracted");
    require(result.includes.size() == 2 &&
                result.includes[0].path == "System" &&
                result.includes[1].path == "Example/Models",
            "C# using directives were not extracted");

    const Symbol *load = findSymbol(
        result,
        "METHOD",
        "Sample.Service.Account.Load");
    const Symbol *constructor = findSymbol(
        result,
        "CONSTRUCTOR",
        "Sample.Service.Account.Account");
    require(load != nullptr && constructor != nullptr,
            "C# caller symbols were not extracted");
    bool consoleCallFound = false;
    bool helperCallFound = false;
    for (const CallSite &call : result.callSites)
    {
        if (call.calleeExpression == "Console.WriteLine" &&
            call.callerSymbolId == constructor->id)
            consoleCallFound = true;
        if (call.calleeExpression == "Helper.Load" &&
            call.callerSymbolId == load->id)
            helperCallFound = true;
    }
    require(consoleCallFound && helperCallFound,
            "C# call sites were not associated with callers");

    const ParserResult repeated =
        parseCSharpSource(source, "Sample/Service/Account.cs");
    require(repeated.symbols.size() == result.symbols.size(),
            "Repeated C# parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(repeated.symbols[i].id == result.symbols[i].id,
                "C# symbol IDs were not deterministic");
    }

    const ParserResult shifted =
        parseCSharpSource("\n\n" + source, "Sample/Service/Account.cs");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(shifted.symbols[i].id == result.symbols[i].id,
                "C# symbol IDs changed after a line-only shift");
    }

    const ParserResult malformed =
        parseCSharpSource("namespace Broken { class Account { void Load( { }", "Broken.cs");
    require(malformed.hasSyntaxErrors,
            "Malformed C# syntax was not diagnosed");

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
