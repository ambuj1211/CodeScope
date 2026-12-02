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
    const std::string source = R"ps1(
$Global:Banner = "hello"

function Get-Greeting {
    param([string]$Name)
    Write-Output $Name
}

class Widget {
    [string]$Name
    [string] GetName() {
        return $this.Name
    }
    [string] GetName([int]$index) {
        return "$index"
    }
}

Import-Module .\powershell_helper
Import-Module "$PSScriptRoot\Dynamic.psm1"
Import-Module ..\outside.psm1
)ps1";
    const ParserResult result =
        parsePowerShellSource(source, "scripts/service.ps1");
    require(!result.hasSyntaxErrors, "PowerShell fixture has syntax errors");
    const Symbol *function =
        findSymbol(result, "FUNCTION", "Get-Greeting");
    const Symbol *method =
        findSymbol(result, "METHOD", "Widget::GetName");
    std::size_t methodOverloadCount = 0;
    bool overloadIdsDiffer = false;
    for (const Symbol &symbol : result.symbols)
    {
        if (symbol.kind == "METHOD" &&
            symbol.qualifiedName == "Widget::GetName")
        {
            ++methodOverloadCount;
            overloadIdsDiffer |= method != nullptr && method->id != symbol.id;
        }
    }
    require(
        function != nullptr &&
            findSymbol(result, "VARIABLE", "$Global:Banner") != nullptr &&
            findSymbol(result, "CLASS", "Widget") != nullptr &&
            findSymbol(result, "FIELD", "Widget::$Name") != nullptr &&
            method != nullptr &&
            methodOverloadCount == 2 &&
            overloadIdsDiffer,
        "PowerShell functions, classes, fields, or variables were not extracted");
    require(
        result.includes.size() == 2 &&
            result.includes[0].path == "./powershell_helper" &&
            result.includes[0].style == "relative" &&
            result.includes[1].path == "../outside.psm1" &&
            result.includes[1].style == "relative",
        "PowerShell static module dependencies were not extracted");

    bool callFound = false;
    for (const CallSite &call : result.callSites)
    {
        require(
            call.callerSymbolId == function->id ||
                call.callerSymbolId == method->id,
            "PowerShell call site was not associated with its function");
        callFound |= call.calleeExpression == "Write-Output";
    }
    require(callFound, "PowerShell command calls were not extracted");

    const ParserResult repeated =
        parsePowerShellSource(source, "scripts/service.ps1");
    require(repeated.symbols.size() == result.symbols.size(),
            "Repeated PowerShell parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
        require(repeated.symbols[i].id == result.symbols[i].id,
                "PowerShell symbol IDs were not deterministic");

    const ParserResult shifted =
        parsePowerShellSource("\n\n" + source, "scripts/service.ps1");
    require(shifted.symbols.size() == result.symbols.size(),
            "Line-shifted PowerShell parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
        require(shifted.symbols[i].id == result.symbols[i].id,
                "PowerShell symbol IDs changed after a line-only shift");

    const ParserResult malformed =
        parsePowerShellSource("function Broken {\n", "broken.ps1");
    require(malformed.hasSyntaxErrors,
            "Malformed PowerShell syntax was not diagnosed");

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
