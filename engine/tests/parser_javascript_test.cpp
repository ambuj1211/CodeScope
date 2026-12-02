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
    const std::string source = R"js(
import { loadUser } from "./javascript_helper";
export class UserService {
    cache = new Map();

    load(id) {
        return loadUser(id);
    }
}
export function normalize(value) {
    return value.trim();
}
export const execute = id => loadUser(id);
export { loadUser as loadPerson } from "./javascript_helper";
)js";

    const ParserResult result =
        parseJavaScriptSource(source, "src/service.js");
    require(!result.hasSyntaxErrors, "JavaScript fixture has syntax errors");
    require(findSymbol(result, "CLASS", "UserService") != nullptr &&
                findSymbol(result, "FIELD", "UserService.cache") != nullptr &&
                findSymbol(result, "METHOD", "UserService.load") != nullptr,
            "JavaScript class members were not extracted");
    require(findSymbol(result, "FUNCTION", "normalize") != nullptr &&
                findSymbol(result, "FUNCTION", "execute") != nullptr,
            "JavaScript functions were not extracted");
    require(result.includes.size() == 2 &&
                result.includes[0].style == "module" &&
                result.includes[0].path == "./javascript_helper" &&
                result.includes[1].path == "./javascript_helper",
            "JavaScript imports or re-exports were not extracted");

    const Symbol *method = findSymbol(result, "METHOD", "UserService.load");
    const Symbol *arrow = findSymbol(result, "FUNCTION", "execute");
    require(method != nullptr && arrow != nullptr,
            "JavaScript caller symbols were not extracted");
    bool methodCallFound = false;
    bool arrowCallFound = false;
    for (const CallSite &call : result.callSites)
    {
        if (call.calleeExpression == "loadUser" &&
            call.callerSymbolId == method->id)
        {
            methodCallFound = true;
        }
        if (call.calleeExpression == "loadUser" &&
            call.callerSymbolId == arrow->id)
        {
            arrowCallFound = true;
        }
    }
    require(methodCallFound && arrowCallFound,
            "JavaScript call sites were not associated with their callers");

    const ParserResult repeated =
        parseJavaScriptSource(source, "src/service.js");
    require(repeated.symbols.size() == result.symbols.size(),
            "Repeated JavaScript parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(repeated.symbols[i].id == result.symbols[i].id,
                "JavaScript symbol IDs were not deterministic");
    }

    const ParserResult shifted =
        parseJavaScriptSource("\n\n" + source, "src/service.js");
    require(shifted.symbols.size() == result.symbols.size(),
            "Line-shifted JavaScript parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(shifted.symbols[i].id == result.symbols[i].id,
                "JavaScript symbol IDs changed after a line-only shift");
    }

    const std::string jsxSource = R"jsx(
import React from "react";
export const Panel = ({title}) => <section>{title}</section>;
)jsx";
    const ParserResult jsx =
        parseJavaScriptSource(jsxSource, "src/panel.jsx");
    require(!jsx.hasSyntaxErrors, "JSX fixture has syntax errors");
    require(findSymbol(jsx, "FUNCTION", "Panel") != nullptr &&
                jsx.includes.size() == 1 &&
                jsx.includes.front().path == "react",
            "JSX function or import was not extracted");

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
