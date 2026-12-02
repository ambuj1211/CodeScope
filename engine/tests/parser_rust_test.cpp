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
    const std::string source = R"rust(
mod models;
use crate::models::User;

const LIMIT: u32 = 10;
static mut FLAG: bool = false;

struct Account {
    name: String,
    balance: u64,
}

enum Status {
    Active,
    Disabled,
}

trait DisplayName {
    fn display_name(&self) -> String;
}

type AccountId = u64;

impl Account {
    fn load(id: u64) -> Account {
        Helper::load(id);
        Account { name: String::from("guest"), balance: 0 }
    }
}

fn normalize(value: String) -> String {
    value
}
)rust";

    const ParserResult result =
        parseRustSource(source, "src/account.rs");
    require(!result.hasSyntaxErrors, "Rust fixture has syntax errors");
    require(findSymbol(result, "STRUCT", "Account") != nullptr &&
                findSymbol(result, "FIELD", "Account.name") != nullptr &&
                findSymbol(result, "FIELD", "Account.balance") != nullptr,
            "Rust structs or fields were not extracted");
    require(findSymbol(result, "ENUM", "Status") != nullptr &&
                findSymbol(result, "ENUMERATOR", "Status.Active") != nullptr &&
                findSymbol(result, "INTERFACE", "DisplayName") != nullptr &&
                findSymbol(result, "TYPE_ALIAS", "AccountId") != nullptr &&
                findSymbol(result, "CONSTANT", "LIMIT") != nullptr &&
                findSymbol(result, "VARIABLE", "FLAG") != nullptr,
            "Rust enums, traits, aliases, constants, or statics were not extracted");
    require(findSymbol(result, "FUNCTION", "Account.load") != nullptr &&
                findSymbol(result, "FUNCTION", "normalize") != nullptr,
            "Rust impl or free functions were not extracted");
    require(result.includes.size() == 2 &&
                result.includes[0].path == "models" &&
                result.includes[1].path == "crate::models::User",
            "Rust mod/use declarations were not extracted");

    const Symbol *load =
        findSymbol(result, "FUNCTION", "Account.load");
    const Symbol *normalize =
        findSymbol(result, "FUNCTION", "normalize");
    require(load != nullptr && normalize != nullptr,
            "Rust caller symbols were not extracted");
    bool helperCallFound = false;
    for (const CallSite &call : result.callSites)
    {
        if (call.calleeExpression == "Helper::load" &&
            call.callerSymbolId == load->id)
        {
            helperCallFound = true;
        }
    }
    require(helperCallFound,
            "Rust call sites were not associated with callers");

    const ParserResult repeated =
        parseRustSource(source, "src/account.rs");
    require(repeated.symbols.size() == result.symbols.size(),
            "Repeated Rust parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(repeated.symbols[i].id == result.symbols[i].id,
                "Rust symbol IDs were not deterministic");
    }

    const ParserResult shifted =
        parseRustSource("\n\n" + source, "src/account.rs");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(shifted.symbols[i].id == result.symbols[i].id,
                "Rust symbol IDs changed after a line-only shift");
    }

    const ParserResult malformed =
        parseRustSource("fn broken( {\n", "broken.rs");
    require(malformed.hasSyntaxErrors,
            "Malformed Rust syntax was not diagnosed");

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
