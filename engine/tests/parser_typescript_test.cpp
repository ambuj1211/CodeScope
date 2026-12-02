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
    const std::string source = R"ts(
import { User, loadUser } from "./models";
export interface Identified
{
    id: string;
    label(value: string): string;
}
export type UserId = string | number;
export enum UserState { Active, Disabled = 2 }
declare function crossLanguageFunction(): void;
export class UserService
{
    private cache: Map<string, User> = new Map();

    load(id: UserId): User
    {
        return loadUser(String(id));
    }
}
export function normalize(id: string): string
{
    return id.trim();
}
export const execute = (id: string): User => loadUser(id);
export { User as Person } from "./models";
)ts";

    const ParserResult result =
        parseTypeScriptSource(source, "src/service.ts");
    require(!result.hasSyntaxErrors, "TypeScript fixture has syntax errors");
    require(findSymbol(result, "INTERFACE", "Identified") != nullptr &&
                findSymbol(result, "METHOD", "Identified.label") != nullptr,
            "TypeScript interface declarations were not extracted");
    require(findSymbol(result, "TYPE_ALIAS", "UserId") != nullptr,
            "TypeScript type aliases were not extracted");
    require(findSymbol(result, "ENUM", "UserState") != nullptr,
            "TypeScript enums were not extracted");
    require(findSymbol(result, "ENUMERATOR", "UserState.Active") != nullptr &&
                findSymbol(result, "ENUMERATOR", "UserState.Disabled") != nullptr,
            "TypeScript enum members were not extracted");
    require(findSymbol(result, "CLASS", "UserService") != nullptr &&
                findSymbol(result, "FIELD", "UserService.cache") != nullptr &&
                findSymbol(result, "METHOD", "UserService.load") != nullptr,
            "TypeScript class members were not extracted");

    const Symbol *normalize =
        findSymbol(result, "FUNCTION", "normalize");
    const Symbol *execute =
        findSymbol(result, "FUNCTION", "execute");
    require(normalize != nullptr && execute != nullptr,
            "TypeScript functions were not extracted");
    const Symbol *crossLanguageFunction =
        findSymbol(result, "FUNCTION", "crossLanguageFunction");
    require(crossLanguageFunction != nullptr &&
                !crossLanguageFunction->isDefinition,
            "TypeScript ambient function declarations were not extracted");
    require(result.includes.size() == 2 &&
                result.includes[0].style == "module" &&
                result.includes[0].path == "./models",
            "TypeScript imports or re-exports were not extracted");

    bool methodCallFound = false;
    bool arrowCallFound = false;
    for (const CallSite &call : result.callSites)
    {
        if (call.calleeExpression == "loadUser" &&
            call.callerSymbolId ==
                findSymbol(result, "METHOD", "UserService.load")->id)
        {
            methodCallFound = true;
        }
        if (call.calleeExpression == "loadUser" &&
            call.callerSymbolId == execute->id)
        {
            arrowCallFound = true;
        }
    }
    require(methodCallFound && arrowCallFound,
            "TypeScript function call sites were not associated with callers");

    const ParserResult repeated =
        parseTypeScriptSource(source, "src/service.ts");
    require(repeated.symbols.size() == result.symbols.size(),
            "Repeated TypeScript parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(repeated.symbols[i].id == result.symbols[i].id,
                "TypeScript symbol IDs were not deterministic");
    }

    const ParserResult shifted =
        parseTypeScriptSource("\n\n" + source, "src/service.ts");
    require(shifted.symbols.size() == result.symbols.size(),
            "Line-shifted TypeScript parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(shifted.symbols[i].id == result.symbols[i].id,
                "TypeScript symbol IDs changed after a line-only shift");
    }

    const std::string tsxSource = R"tsx(
import React from "react";
export const Panel = (props: {title: string}) =>
    <section>{props.title}</section>;
)tsx";
    const ParserResult tsx = parseTsxSource(tsxSource, "src/panel.tsx");
    require(!tsx.hasSyntaxErrors, "TSX fixture has syntax errors");
    require(findSymbol(tsx, "FUNCTION", "Panel") != nullptr &&
                tsx.includes.size() == 1 &&
                tsx.includes.front().path == "react",
            "TSX function or import was not extracted");

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
