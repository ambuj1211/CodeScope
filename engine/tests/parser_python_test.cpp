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
    const std::string source = R"py(
from .models import User, load_user
from ..common import normalize
import os.path

class AccountService:
    cache: dict = {}

    def load(self, identifier: str) -> User:
        return load_user(identifier)

def normalize_name(value: str) -> str:
    return value.strip()

def run():
    service = AccountService()
    return normalize_name(service.load("account"))

VALUE: int = 2

def outer():
    def inner():
        return normalize_name("nested")
    return inner()
)py";

    const ParserResult result =
        parsePythonSource(source, "pkg/service.py");
    require(!result.hasSyntaxErrors, "Python fixture has syntax errors");
    require(findSymbol(result, "CLASS", "AccountService") != nullptr &&
                findSymbol(result, "FIELD", "AccountService.cache") != nullptr &&
                findSymbol(result, "METHOD", "AccountService.load") != nullptr,
            "Python class members were not extracted");
    require(findSymbol(result, "FUNCTION", "normalize_name") != nullptr &&
                findSymbol(result, "FUNCTION", "run") != nullptr &&
                findSymbol(result, "FUNCTION", "outer.inner") != nullptr,
            "Python functions were not extracted");
    require(findSymbol(result, "VARIABLE", "VALUE") != nullptr,
            "Python module variables were not extracted");
    require(result.includes.size() == 3 &&
                result.includes[0].path == "./models" &&
                result.includes[1].path == "../common" &&
                result.includes[2].path == "os.path",
            "Python imports were not extracted or normalized");

    const Symbol *method =
        findSymbol(result, "METHOD", "AccountService.load");
    const Symbol *outer = findSymbol(result, "FUNCTION", "outer");
    const Symbol *inner = findSymbol(result, "FUNCTION", "outer.inner");
    require(method != nullptr && outer != nullptr && inner != nullptr,
            "Python caller symbols were not extracted");
    bool methodCallFound = false;
    bool outerCallFound = false;
    bool innerCallFound = false;
    for (const CallSite &call : result.callSites)
    {
        if (call.calleeExpression == "load_user" &&
            call.callerSymbolId == method->id)
        {
            methodCallFound = true;
        }
        if (call.calleeExpression == "inner" &&
            call.callerSymbolId == outer->id)
        {
            outerCallFound = true;
        }
        if (call.calleeExpression == "normalize_name" &&
            call.callerSymbolId == inner->id)
        {
            innerCallFound = true;
        }
    }
    require(methodCallFound && outerCallFound && innerCallFound,
            "Python call sites were not associated with their callers");

    const ParserResult repeated =
        parsePythonSource(source, "pkg/service.py");
    require(repeated.symbols.size() == result.symbols.size(),
            "Repeated Python parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(repeated.symbols[i].id == result.symbols[i].id,
                "Python symbol IDs were not deterministic");
    }

    const ParserResult shifted =
        parsePythonSource("\n\n" + source, "pkg/service.py");
    require(shifted.symbols.size() == result.symbols.size(),
            "Line-shifted Python parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(shifted.symbols[i].id == result.symbols[i].id,
                "Python symbol IDs changed after a line-only shift");
    }

    const ParserResult stub =
        parsePythonSource(
            "def typed_api(value: int) -> str: ...\n",
            "pkg/api.pyi");
    require(!stub.hasSyntaxErrors &&
                findSymbol(stub, "FUNCTION", "typed_api") != nullptr,
            "Python stub declarations were not parsed");

    const ParserResult malformed =
        parsePythonSource("def broken(:\n    pass\n", "pkg/broken.py");
    require(malformed.hasSyntaxErrors,
            "Malformed Python syntax was not diagnosed");

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
