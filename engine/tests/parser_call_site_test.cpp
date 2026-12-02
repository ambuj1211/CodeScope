#include <stdexcept>
#include <string>

#include "cpp_parser.hpp"

int main()
{
    const std::string source = R"cpp(
namespace sample
{
int helper()
{
    return 1;
}

struct Worker
{
    int run(int value)
    {
        return value;
    }
};

int caller(Worker &worker)
{
    return helper() + worker.run(2);
}
}
)cpp";

    const ParserResult result =
        parseCppSource(source, "calls.cpp");
    if (result.hasSyntaxErrors || result.callSites.size() != 2)
        throw std::runtime_error("Expected two extracted function call sites");

    std::string callerId;
    for (const Symbol &symbol : result.symbols)
    {
        if (symbol.qualifiedName == "sample::caller")
            callerId = symbol.id;
    }
    if (callerId.empty())
        throw std::runtime_error("Caller function symbol was not extracted");

    bool foundHelper = false;
    bool foundMethod = false;
    for (const CallSite &callSite : result.callSites)
    {
        if (callSite.callerSymbolId != callerId)
            throw std::runtime_error("Call site has the wrong caller symbol");

        if (callSite.calleeExpression == "helper" &&
            callSite.argumentCount == 0)
        {
            foundHelper = true;
        }
        else if (callSite.calleeExpression == "worker.run" &&
                 callSite.argumentCount == 1)
        {
            foundMethod = true;
        }
    }

    if (!foundHelper || !foundMethod)
        throw std::runtime_error(
            "Direct or member call expression was not extracted");

    const ParserResult repeated =
        parseCppSource(source, "calls.cpp");
    if (result.callSites.size() != repeated.callSites.size())
        throw std::runtime_error("Repeated parse changed call site count");

    for (std::size_t i = 0; i < result.callSites.size(); ++i)
    {
        if (result.callSites[i].id != repeated.callSites[i].id)
            throw std::runtime_error(
                "Call site IDs are not deterministic across parses");
    }

    return 0;
}
