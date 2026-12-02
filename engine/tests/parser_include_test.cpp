#include <stdexcept>
#include <string>

#include "cpp_parser.hpp"

int main()
{
    const std::string source =
        "#include \"local/header.hpp\"\n"
        "#include <vector>\n"
        "#include HEADER_PATH\n"
        "class Sample {};\n";

    const ParserResult result =
        parseCppSource(source, "src/sample.cpp");
    if (result.hasSyntaxErrors || result.includes.size() != 3)
        throw std::runtime_error("Expected three parsed include directives");

    if (result.includes[0].path != "local/header.hpp" ||
        result.includes[0].style != "quoted" ||
        result.includes[0].line != 1)
    {
        throw std::runtime_error("Quoted include was not extracted correctly");
    }

    if (result.includes[1].path != "vector" ||
        result.includes[1].style != "system")
    {
        throw std::runtime_error("System include was not extracted correctly");
    }

    if (result.includes[2].path != "HEADER_PATH" ||
        result.includes[2].style != "macro")
    {
        throw std::runtime_error("Macro include was not retained correctly");
    }

    const ParserResult repeated =
        parseCppSource(source, "src/sample.cpp");
    const ParserResult shifted =
        parseCppSource("\n" + source, "src/sample.cpp");

    for (std::size_t i = 0; i < result.includes.size(); ++i)
    {
        if (result.includes[i].id != repeated.includes[i].id ||
            result.includes[i].id != shifted.includes[i].id)
        {
            throw std::runtime_error(
                "Include IDs must be deterministic and line-independent");
        }
    }

    return 0;
}
