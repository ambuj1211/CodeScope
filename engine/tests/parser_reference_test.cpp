#include <stdexcept>
#include <string>

#include "cpp_parser.hpp"

int main()
{
    const std::string source = R"cpp(
namespace sample
{
class Target
{
};

class Derived : public Target
{
};

void targetFunction()
{
}

int caller()
{
    sample::Target *target = nullptr;
    sample::targetFunction();
    return target ? 1 : 0;
}
}
)cpp";

    const ParserResult result =
        parseCppSource(source, "references.cpp");
    if (result.hasSyntaxErrors)
        throw std::runtime_error("Reference fixture has syntax errors");

    if (result.inheritanceReferences.size() != 1 ||
        result.inheritanceReferences.front().targetName != "Target")
    {
        throw std::runtime_error(
            "Inheritance base names were not retained for workspace resolution");
    }

    if (result.symbolReferenceSites.size() != 1 ||
        result.symbolReferenceSites.front().targetExpression !=
            "sample::Target")
    {
        throw std::runtime_error(
            "Explicit qualified symbol reference was not extracted");
    }

    const std::string callerId =
        result.symbolReferenceSites.front().sourceSymbolId;
    bool callerFound = false;
    for (const Symbol &symbol : result.symbols)
    {
        if (symbol.id == callerId &&
            symbol.qualifiedName == "sample::caller")
        {
            callerFound = true;
        }
    }
    if (!callerFound)
        throw std::runtime_error("Reference source caller was not identified");

    const ParserResult repeated =
        parseCppSource(source, "references.cpp");
    if (repeated.inheritanceReferences.size() !=
            result.inheritanceReferences.size() ||
        repeated.inheritanceReferences.front().id !=
            result.inheritanceReferences.front().id ||
        repeated.symbolReferenceSites.size() !=
            result.symbolReferenceSites.size() ||
        repeated.symbolReferenceSites.front().id !=
            result.symbolReferenceSites.front().id)
    {
        throw std::runtime_error(
            "Reference-site identities are not deterministic");
    }

    return 0;
}
