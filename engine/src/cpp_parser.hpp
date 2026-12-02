#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct Symbol
{
    std::string id;
    std::string kind;
    std::string name;
    std::string qualifiedName;
    std::string signature;
    std::string access;
    std::string matchingSignature;
    bool isDefinition = false;

    std::uint32_t startLine = 0;
    std::uint32_t startColumn = 0;
    std::uint32_t endLine = 0;
    std::uint32_t endColumn = 0;
};

struct Relationship
{
    std::string id;
    std::string kind;
    std::string sourceId;
    std::string targetId;
    std::string sourceName;
    std::string targetName;
};

struct IncludeDependency
{
    std::string id;
    std::string path;
    std::string style;
    std::uint32_t line = 0;
};

struct CallSite
{
    std::string id;
    std::string callerSymbolId;
    std::string calleeExpression;
    std::uint32_t argumentCount = 0;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
};

struct InheritanceReference
{
    std::string id;
    std::string sourceSymbolId;
    std::string targetName;
};

struct SymbolReferenceSite
{
    std::string id;
    std::string sourceSymbolId;
    std::string targetExpression;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
};

struct ParserResult
{
    bool hasSyntaxErrors = false;
    std::vector<Symbol> symbols;
    std::vector<Relationship> relationships;
    std::vector<IncludeDependency> includes;
    std::vector<CallSite> callSites;
    std::vector<InheritanceReference> inheritanceReferences;
    std::vector<SymbolReferenceSite> symbolReferenceSites;
    std::vector<std::string> declarations;
    std::vector<std::string> diagnostics;
};

ParserResult parseCppSource(
    const std::string &source,
    const std::string &sourceFile);

ParserResult parseCSource(
    const std::string &source,
    const std::string &sourceFile);

ParserResult parseTypeScriptSource(
    const std::string &source,
    const std::string &sourceFile);

ParserResult parseTsxSource(
    const std::string &source,
    const std::string &sourceFile);

ParserResult parseJavaScriptSource(
    const std::string &source,
    const std::string &sourceFile);

ParserResult parsePythonSource(
    const std::string &source,
    const std::string &sourceFile);

ParserResult parseJavaSource(
    const std::string &source,
    const std::string &sourceFile);

ParserResult parseGoSource(
    const std::string &source,
    const std::string &sourceFile);

ParserResult parseCSharpSource(
    const std::string &source,
    const std::string &sourceFile);

ParserResult parseRustSource(
    const std::string &source,
    const std::string &sourceFile);

ParserResult parsePhpSource(
    const std::string &source,
    const std::string &sourceFile);

ParserResult parsePerlSource(
    const std::string &source,
    const std::string &sourceFile);

ParserResult parseRubySource(
    const std::string &source,
    const std::string &sourceFile);

ParserResult parseShellSource(
    const std::string &source,
    const std::string &sourceFile);

ParserResult parsePowerShellSource(
    const std::string &source,
    const std::string &sourceFile);

std::string generateRelationshipId(const Relationship &relationship);
std::string generateStableId(const std::string &identity);
