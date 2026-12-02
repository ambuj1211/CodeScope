#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "cpp_parser.hpp"

int main(int argc, char *argv[])
{
    if (argc != 2)
    {
        std::cerr
            << "Usage: codescope-parser-test <source-file>\n";
        return 1;
    }

    std::ifstream file(argv[1], std::ios::binary);

    if (!file)
    {
        std::cerr << "Could not open file: " << argv[1] << '\n';
        return 1;
    }

    std::stringstream buffer;
    buffer << file.rdbuf();

    try
    {
        const ParserResult result =
            parseCppSource(buffer.str(), argv[1]);

        std::cout
            << (result.hasSyntaxErrors
                    ? "C++ parsing completed with syntax errors.\n"
                    : "C++ parsing successful!\n");
        std::cout << "Has syntax errors: "
                  << (result.hasSyntaxErrors ? "Yes" : "No")
                  << "\n\n";

        std::cout << "Structured symbols:\n";

        for (const std::string &declaration : result.declarations)
            std::cout << declaration << '\n';

        std::cout << "\nCollected symbol records:\n";

        for (const Symbol &symbol : result.symbols)
        {
            std::cout
                << symbol.kind << ": "
                << symbol.qualifiedName
                << " | ID: " << symbol.id
                << " | Access: " << symbol.access
                << " | Start: "
                << symbol.startLine << ":" << symbol.startColumn
                << " | End: "
                << symbol.endLine << ":" << symbol.endColumn;

            if (!symbol.signature.empty())
            {
                std::cout
                    << " | Signature: "
                    << symbol.signature;
            }

            if (!symbol.matchingSignature.empty())
            {
                std::cout
                    << " | "
                    << (symbol.isDefinition ? "Definition" : "Declaration")
                    << " | Matching signature: "
                    << symbol.matchingSignature;
            }

            std::cout << '\n';
        }

        std::cout << "\nCollected relationships:\n";

        for (const Relationship &relationship : result.relationships)
        {
            std::cout
                << relationship.kind << ": "
                << "ID: " << relationship.id
                << " | Source: " << relationship.sourceName
                << " [" << relationship.sourceId << "]"
                << " -> "
                << relationship.targetName
                << " [" << relationship.targetId << "]"
                << '\n';
        }

        std::cout << "\nCollected include dependencies:\n";

        for (const IncludeDependency &include : result.includes)
        {
            std::cout
                << include.style << ": "
                << include.path
                << " | ID: " << include.id
                << " | Line: " << include.line
                << '\n';
        }

        std::cout << "\nCollected call sites:\n";

        for (const CallSite &callSite : result.callSites)
        {
            std::cout
                << callSite.calleeExpression
                << " | Caller: " << callSite.callerSymbolId
                << " | Arguments: " << callSite.argumentCount
                << " | ID: " << callSite.id
                << " | Location: " << callSite.line << ":"
                << callSite.column
                << '\n';
        }

        std::cout << "\nCollected inheritance base references:\n";
        for (const InheritanceReference &reference :
             result.inheritanceReferences)
        {
            std::cout
                << reference.sourceSymbolId
                << " -> " << reference.targetName
                << " | ID: " << reference.id
                << '\n';
        }

        std::cout << "\nCollected symbol reference sites:\n";
        for (const SymbolReferenceSite &reference :
             result.symbolReferenceSites)
        {
            std::cout
                << reference.targetExpression
                << " | Source: " << reference.sourceSymbolId
                << " | ID: " << reference.id
                << " | Location: " << reference.line << ":"
                << reference.column
                << '\n';
        }

        for (const std::string &diagnostic : result.diagnostics)
            std::cerr << diagnostic << '\n';
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }

    return 0;
}
