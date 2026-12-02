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
    const std::string source = R"php(<?php
namespace App\Service;

use App\Models\User;
use App\Support\Logger as AuditLogger;
use Vendor\Package\External;

class AccountService
{
    private User $user;

    public function load(int $id): User
    {
        AuditLogger::info("loading");
        return new User();
    }
}

function normalize(string $value): string
{
    return trim($value);
}
)php";

    const ParserResult result =
        parsePhpSource(source, "src/Service.php");
    require(!result.hasSyntaxErrors, "PHP fixture has syntax errors");
    require(
        findSymbol(result, "CLASS", "App\\Service\\AccountService") != nullptr,
        "PHP namespaced class was not extracted");
    require(
        findSymbol(
            result,
            "FIELD",
            "App\\Service\\AccountService\\$user") != nullptr,
        "PHP class field was not extracted");
    require(
        findSymbol(
            result,
            "METHOD",
            "App\\Service\\AccountService\\load") != nullptr,
        "PHP class method was not extracted");
    require(
        findSymbol(result, "FUNCTION", "App\\Service\\normalize") != nullptr,
        "PHP namespaced function was not extracted");
    require(result.includes.size() == 3 &&
                result.includes[0].path == "App\\Models\\User" &&
                result.includes[1].path ==
                    "App\\Support\\Logger as AuditLogger" &&
                result.includes[2].path == "Vendor\\Package\\External",
            "PHP namespace imports were not extracted");

    const Symbol *load = findSymbol(
        result,
        "METHOD",
        "App\\Service\\AccountService\\load");
    const Symbol *normalize =
        findSymbol(result, "FUNCTION", "App\\Service\\normalize");
    require(load != nullptr && normalize != nullptr &&
                !result.callSites.empty(),
            "PHP method calls were not extracted");
    for (const CallSite &call : result.callSites)
    {
        require(call.callerSymbolId == load->id ||
                    call.callerSymbolId == normalize->id,
                "PHP call site was not associated with its function");
    }

    const ParserResult repeated =
        parsePhpSource(source, "src/Service.php");
    require(repeated.symbols.size() == result.symbols.size(),
            "Repeated PHP parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(repeated.symbols[i].id == result.symbols[i].id,
                "PHP symbol IDs were not deterministic");
    }

    const ParserResult shifted =
        parsePhpSource("\n\n" + source, "src/Service.php");
    require(shifted.symbols.size() == result.symbols.size(),
            "Line-shifted PHP parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(shifted.symbols[i].id == result.symbols[i].id,
                "PHP symbol IDs changed after a line-only shift");
    }

    const ParserResult malformed =
        parsePhpSource("<?php function broken( {\n", "broken.php");
    require(malformed.hasSyntaxErrors,
            "Malformed PHP syntax was not diagnosed");

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
