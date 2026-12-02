#include <map>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include "cpp_parser.hpp"

using SymbolKey = std::tuple<std::string, std::string, std::string>;

std::map<SymbolKey, std::string> symbolIds(const ParserResult &result)
{
    std::map<SymbolKey, std::string> ids;

    for (const Symbol &symbol : result.symbols)
    {
        ids.emplace(
            SymbolKey{
                symbol.kind,
                symbol.qualifiedName,
                symbol.signature},
            symbol.id);
    }

    return ids;
}

int main()
{
    const std::string source =
        "class BankAccount {\n"
        "public:\n"
        "    void showDetails() const;\n"
        "    void showDetails(bool showBalance) const;\n"
        "};\n";
    const std::string sourcePath = "workspace\\BankAccount.cpp";

    const ParserResult original =
        parseCppSource(source, sourcePath);
    const ParserResult repeated =
        parseCppSource(source, "workspace/BankAccount.cpp");
    const ParserResult shifted =
        parseCppSource("\n\n" + source, sourcePath);

    const auto originalIds = symbolIds(original);
    if (originalIds != symbolIds(repeated))
        throw std::runtime_error("Symbol IDs changed across repeated parses");

    if (originalIds != symbolIds(shifted))
        throw std::runtime_error("Symbol IDs changed after a line-only shift");

    std::vector<std::string> overloadIds;
    for (const Symbol &symbol : original.symbols)
    {
        if (symbol.qualifiedName == "BankAccount::showDetails")
            overloadIds.push_back(symbol.id);
    }

    if (overloadIds.size() != 2 || overloadIds[0] == overloadIds[1])
        throw std::runtime_error("Overload symbol IDs are not distinct");

    for (const std::string &id : overloadIds)
    {
        if (id.size() != 16)
            throw std::runtime_error("Symbol ID is not 16 hexadecimal digits");

        for (char ch : id)
        {
            if (!((ch >= '0' && ch <= '9') ||
                  (ch >= 'a' && ch <= 'f')))
            {
                throw std::runtime_error(
                    "Symbol ID contains a non-lowercase hexadecimal digit");
            }
        }
    }

    return 0;
}
