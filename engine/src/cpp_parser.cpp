
#include <algorithm>
#include <cstdint>
#include <cctype>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <cstring>

#include "cpp_parser.hpp"
#include <tree_sitter/api.h>
#include <tree_sitter/tree-sitter-c.h>
#include <tree_sitter/tree-sitter-java.h>
#include <tree_sitter/tree-sitter-go.h>
#include <tree-sitter-c-sharp.h>
#include <tree-sitter-rust.h>
#include <tree_sitter/tree-sitter-php_only.h>
#include <tree_sitter/tree-sitter-perl.h>
#include <tree_sitter/tree-sitter-ruby.h>
#include <tree_sitter/tree-sitter-bash.h>
#include <tree_sitter/tree-sitter-powershell.h>
#include <tree_sitter/tree-sitter-javascript.h>
#include <tree_sitter/tree-sitter-python.h>
#include "tree-sitter-typescript.h"
#include "tree-sitter-tsx.h"
#include "tree-sitter-cpp.h"

struct SymbolContext
{
    std::string nameSpace;
    std::vector<std::string> classNames;
    std::string access = "global";
    bool isC = false;
};

struct PendingRelationship
{
    std::string kind;
    std::string sourceName;
    std::string targetName;
    std::string sourceSymbolId;
};
std::vector<Relationship> extractedRelationships;
std::vector<PendingRelationship> pendingRelationships;
std::vector<IncludeDependency> extractedIncludes;
std::vector<CallSite> extractedCallSites;
std::vector<InheritanceReference> extractedInheritanceReferences;
std::vector<SymbolReferenceSite> extractedSymbolReferenceSites;
std::vector<std::string> extractedDeclarations;
std::vector<std::string> parserDiagnostics;
std::vector<Symbol> extractedSymbols;
std::string currentSourceFile;

std::string nodeText(TSNode node, const std::string &source)
{
    if (ts_node_is_null(node))
        return "";

    uint32_t start = ts_node_start_byte(node);
    uint32_t end = ts_node_end_byte(node);

    if (start > end || end > source.size())
        return "";

    return source.substr(start, end - start);
}

std::string qualifiedName(
    const SymbolContext &context,
    const std::string &name)
{
    std::string result;

    if (!context.nameSpace.empty())
        result = context.nameSpace;

    for (const std::string &className : context.classNames)
    {
        if (!result.empty())
            result += "::";

        result += className;
    }

    if (!result.empty())
        result += "::";

    return result + name;
}

std::string locationText(TSNode node)
{
    TSPoint start = ts_node_start_point(node);

    std::ostringstream result;
    result << start.row + 1 << ":" << start.column + 1;
    return result.str();
}

bool isNameNode(const char *type)
{
    return strcmp(type, "identifier") == 0 ||
           strcmp(type, "field_identifier") == 0 ||
           strcmp(type, "type_identifier") == 0 ||
           strcmp(type, "qualified_identifier") == 0 ||
           strcmp(type, "operator_name") == 0 ||
           strcmp(type, "destructor_name") == 0;
}

TSNode findDeclaratorName(TSNode node)
{
    if (ts_node_is_null(node))
        return node;

    const char *type = ts_node_type(node);

    if (isNameNode(type))
        return node;

    // Follow the declarator field through pointer,
    // reference, function and parenthesized declarators.
    TSNode nested = ts_node_child_by_field_name(
        node, "declarator", 10);

    if (!ts_node_is_null(nested))
        return findDeclaratorName(nested);

    // Fallback: inspect named children.
    uint32_t count = ts_node_named_child_count(node);

    for (uint32_t i = 0; i < count; ++i)
    {
        TSNode result = findDeclaratorName(
            ts_node_named_child(node, i));

        if (!ts_node_is_null(result))
            return result;
    }

    return node;
}

TSNode findFunctionDeclarator(TSNode node)
{
    if (ts_node_is_null(node))
        return node;

    const char *type = ts_node_type(node);

    if (strcmp(type, "function_declarator") == 0 ||
        strcmp(type, "function_field_declarator") == 0)
    {
        return node;
    }

    TSNode nested = ts_node_child_by_field_name(
        node, "declarator", 10);

    if (!ts_node_is_null(nested))
    {
        TSNode found = findFunctionDeclarator(nested);
        if (!ts_node_is_null(found))
            return found;
    }

    uint32_t count = ts_node_named_child_count(node);

    for (uint32_t i = 0; i < count; ++i)
    {
        TSNode found = findFunctionDeclarator(
            ts_node_named_child(node, i));
        if (!ts_node_is_null(found))
            return found;
    }

    return TSNode{};
}

TSNode findParameterName(TSNode node)
{
    if (ts_node_is_null(node))
        return node;

    const char *type = ts_node_type(node);

    if (strcmp(type, "identifier") == 0 ||
        strcmp(type, "field_identifier") == 0)
    {
        return node;
    }

    TSNode nested = ts_node_child_by_field_name(
        node, "declarator", 10);
    if (!ts_node_is_null(nested))
    {
        TSNode found = findParameterName(nested);
        if (!ts_node_is_null(found))
            return found;
    }

    uint32_t count = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < count; ++i)
    {
        TSNode found = findParameterName(
            ts_node_named_child(node, i));
        if (!ts_node_is_null(found))
            return found;
    }

    return TSNode{};
}

std::string normalizeSignaturePart(const std::string &value)
{
    std::string normalized;
    bool pendingWhitespace = false;

    for (unsigned char ch : value)
    {
        if (std::isspace(ch))
        {
            pendingWhitespace = true;
            continue;
        }

        if (pendingWhitespace &&
            !normalized.empty() &&
            (std::isalnum(static_cast<unsigned char>(normalized.back())) ||
             normalized.back() == '_') &&
            (std::isalnum(ch) || ch == '_'))
        {
            normalized += ' ';
        }

        normalized += static_cast<char>(ch);
        pendingWhitespace = false;
    }

    return normalized;
}

std::string canonicalParameter(
    TSNode parameter,
    const std::string &source)
{
    const uint32_t start = ts_node_start_byte(parameter);
    uint32_t end = ts_node_end_byte(parameter);

    TSNode defaultValue = ts_node_child_by_field_name(
        parameter, "default_value", 13);
    if (!ts_node_is_null(defaultValue))
        end = ts_node_start_byte(defaultValue);

    if (start > end || end > source.size())
        return "";

    std::string text = source.substr(start, end - start);
    TSNode declarator = ts_node_child_by_field_name(
        parameter, "declarator", 10);

    if (!ts_node_is_null(declarator))
    {
        TSNode nameNode = findParameterName(declarator);
        if (!ts_node_is_null(nameNode) &&
            ts_node_start_byte(nameNode) >= start &&
            ts_node_end_byte(nameNode) <= end)
        {
            text.erase(
                ts_node_start_byte(nameNode) - start,
                ts_node_end_byte(nameNode) -
                    ts_node_start_byte(nameNode));
        }
    }

    return normalizeSignaturePart(text);
}

std::string canonicalFunctionSignature(
    TSNode declarator,
    const std::string &source)
{
    TSNode functionDeclarator =
        findFunctionDeclarator(declarator);
    if (ts_node_is_null(functionDeclarator))
        return "";

    TSNode parameters = ts_node_child_by_field_name(
        functionDeclarator, "parameters", 10);
    if (ts_node_is_null(parameters))
        return "";

    std::string result = "(";
    bool first = true;

    const uint32_t childCount = ts_node_child_count(parameters);
    for (uint32_t i = 0; i < childCount; ++i)
    {
        TSNode child = ts_node_child(parameters, i);
        const char *type = ts_node_type(child);

        if (strcmp(type, "(") == 0 ||
            strcmp(type, ")") == 0 ||
            strcmp(type, ",") == 0)
        {
            continue;
        }

        std::string parameter;
        if (ts_node_is_named(child))
        {
            parameter = canonicalParameter(child, source);
        }
        else if (nodeText(child, source) == "...")
        {
            parameter = "...";
        }

        if (parameter.empty())
            continue;

        if (!first)
            result += ",";

        result += parameter;
        first = false;
    }

    result += ")";

    const uint32_t suffixStart = ts_node_end_byte(parameters);
    const uint32_t functionEnd = ts_node_end_byte(functionDeclarator);
    if (suffixStart <= functionEnd && functionEnd <= source.size())
    {
        result += normalizeSignaturePart(
            source.substr(suffixStart, functionEnd - suffixStart));
    }

    return result;
}

bool containsText(
    TSNode node,
    const std::string &source,
    const std::string &wanted)
{
    return nodeText(node, source).find(wanted) != std::string::npos;
}

std::string functionKind(
    const std::string &name,
    TSNode node,
    const std::string &source,
    const SymbolContext &context)
{
    if (name.rfind("operator", 0) == 0)
        return "OPERATOR";

    if (!context.classNames.empty())
    {
        const std::string &className = context.classNames.back();

        if (name == className)
            return "CONSTRUCTOR";

        if (name == "~" + className)
            return "DESTRUCTOR";

        if (containsText(node, source, "override"))
            return "OVERRIDE_METHOD";

        if (containsText(node, source, "= 0"))
            return "PURE_VIRTUAL_METHOD";

        if (containsText(node, source, "virtual"))
            return "VIRTUAL_METHOD";

        return "METHOD";
    }

    return "FUNCTION";
}

std::string generateStableId(const std::string &identity)
{
    // FNV-1a 64-bit hash.
    const uint64_t offsetBasis = 14695981039346656037ULL;
    const uint64_t prime = 1099511628211ULL;

    uint64_t hash = offsetBasis;

    for (unsigned char ch : identity)
    {
        hash ^= ch;
        hash *= prime;
    }

    std::ostringstream result;
    result << std::hex << std::setfill('0') << std::setw(16) << hash;

    return result.str();
}

std::string generateSymbolId(const Symbol &symbol)
{
    const std::string identity =
        currentSourceFile + "|" +
        symbol.kind + "|" +
        symbol.qualifiedName + "|" +
        symbol.signature;

    return generateStableId(identity);
}

std::string generateRelationshipId(const Relationship &relationship)
{
    const std::string identity =
        relationship.kind + "|" +
        relationship.sourceId + "|" +
        relationship.targetId;

    return generateStableId(identity);
}

void extractIncludeDependencies(TSNode node, const std::string &source)
{
    if (strcmp(ts_node_type(node), "preproc_include") == 0)
    {
        const TSNode pathNode =
            ts_node_child_by_field_name(node, "path", 4);

        if (!ts_node_is_null(pathNode))
        {
            std::string path = nodeText(pathNode, source);
            const char *pathType = ts_node_type(pathNode);
            std::string style = "macro";

            if (strcmp(pathType, "string_literal") == 0)
            {
                style = "quoted";
                if (path.size() >= 2 &&
                    path.front() == '"' && path.back() == '"')
                {
                    path = path.substr(1, path.size() - 2);
                }
            }
            else if (strcmp(pathType, "system_lib_string") == 0)
            {
                style = "system";
                if (path.size() >= 2 &&
                    path.front() == '<' && path.back() == '>')
                {
                    path = path.substr(1, path.size() - 2);
                }
            }

            IncludeDependency include;
            include.path = std::move(path);
            include.style = std::move(style);
            include.line = ts_node_start_point(node).row + 1;
            include.id = generateStableId(
                currentSourceFile + "|INCLUDES|" +
                include.style + "|" + include.path);
            extractedIncludes.push_back(std::move(include));
        }
    }

    const uint32_t childCount = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < childCount; ++i)
    {
        extractIncludeDependencies(
            ts_node_named_child(node, i),
            source);
    }
}

const Symbol *findFunctionSymbol(TSNode node)
{
    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);

    for (const Symbol &symbol : extractedSymbols)
    {
        if (symbol.isDefinition &&
            symbol.kind != "CLASS" &&
            symbol.kind != "NAMESPACE" &&
            symbol.startLine == start.row + 1 &&
            symbol.startColumn == start.column + 1 &&
            symbol.endLine == end.row + 1 &&
            symbol.endColumn == end.column + 1)
        {
            return &symbol;
        }
    }

    return nullptr;
}

std::uint32_t countCallArguments(TSNode argumentsNode)
{
    std::uint32_t count = 0;
    const uint32_t childCount =
        ts_node_named_child_count(argumentsNode);

    for (uint32_t i = 0; i < childCount; ++i)
    {
        const TSNode argument = ts_node_named_child(argumentsNode, i);
        if (strcmp(ts_node_type(argument), "comment") != 0)
            ++count;
    }

    return count;
}

std::string trim(const std::string &value);

void extractCallSites(
    TSNode node,
    const std::string &source,
    const std::string &enclosingFunctionId = "")
{
    std::string callerId = enclosingFunctionId;
    const char *nodeType = ts_node_type(node);

    if (strcmp(nodeType, "function_definition") == 0)
    {
        const Symbol *function = findFunctionSymbol(node);
        callerId = function ? function->id : "";
    }

    if (strcmp(nodeType, "call_expression") == 0 &&
        !callerId.empty())
    {
        const TSNode functionNode =
            ts_node_child_by_field_name(node, "function", 8);
        const TSNode argumentsNode =
            ts_node_child_by_field_name(node, "arguments", 9);

        if (!ts_node_is_null(functionNode))
        {
            const TSPoint start = ts_node_start_point(node);
            CallSite callSite;
            callSite.callerSymbolId = callerId;
            callSite.calleeExpression = nodeText(functionNode, source);
            callSite.argumentCount =
                ts_node_is_null(argumentsNode)
                    ? 0
                    : countCallArguments(argumentsNode);
            callSite.line = start.row + 1;
            callSite.column = start.column + 1;
            callSite.id = generateStableId(
                "CALLSITE|" + callSite.callerSymbolId + "|" +
                callSite.calleeExpression + "|" +
                std::to_string(callSite.line) + "|" +
                std::to_string(callSite.column));
            extractedCallSites.push_back(std::move(callSite));
        }
    }

    const uint32_t childCount = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < childCount; ++i)
    {
        extractCallSites(
            ts_node_named_child(node, i),
            source,
            callerId);
    }
}

void extractReferencesInFunctionBody(
    TSNode node,
    const std::string &source,
    const std::string &callerId)
{
    const char *nodeType = ts_node_type(node);
    if (strcmp(nodeType, "call_expression") == 0)
    {
        const TSNode functionNode =
            ts_node_child_by_field_name(node, "function", 8);
        const uint32_t childCount = ts_node_named_child_count(node);
        for (uint32_t i = 0; i < childCount; ++i)
        {
            const TSNode child = ts_node_named_child(node, i);
            if (!ts_node_is_null(functionNode) &&
                ts_node_start_byte(child) ==
                    ts_node_start_byte(functionNode) &&
                ts_node_end_byte(child) ==
                    ts_node_end_byte(functionNode))
            {
                continue;
            }

            extractReferencesInFunctionBody(child, source, callerId);
        }
        return;
    }

    if (strcmp(nodeType, "qualified_identifier") == 0)
    {
        std::string targetExpression = trim(nodeText(node, source));
        if (targetExpression.find("::") != std::string::npos &&
            targetExpression.find_first_of("<>.") == std::string::npos &&
            targetExpression.find("->") == std::string::npos)
        {
            const TSPoint start = ts_node_start_point(node);
            SymbolReferenceSite reference;
            reference.sourceSymbolId = callerId;
            reference.targetExpression = std::move(targetExpression);
            reference.line = start.row + 1;
            reference.column = start.column + 1;
            reference.id = generateStableId(
                "REFERENCE|" + reference.sourceSymbolId + "|" +
                reference.targetExpression + "|" +
                std::to_string(reference.line) + "|" +
                std::to_string(reference.column));
            extractedSymbolReferenceSites.push_back(std::move(reference));
        }
        return;
    }

    const uint32_t childCount = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < childCount; ++i)
    {
        extractReferencesInFunctionBody(
            ts_node_named_child(node, i),
            source,
            callerId);
    }
}

void extractSymbolReferences(TSNode node, const std::string &source)
{
    const char *nodeType = ts_node_type(node);
    if (strcmp(nodeType, "function_definition") == 0)
    {
        const Symbol *function = findFunctionSymbol(node);
        const TSNode body = ts_node_child_by_field_name(node, "body", 4);
        if (function && !ts_node_is_null(body))
        {
            extractReferencesInFunctionBody(body, source, function->id);
        }
        return;
    }

    const uint32_t childCount = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < childCount; ++i)
    {
        extractSymbolReferences(ts_node_named_child(node, i), source);
    }
}

void printSymbol(
    const std::string &kind,
    const std::string &name,
    TSNode node,
    const SymbolContext &context,
    const std::string &signature = "",
    bool isDefinition = false,
    const std::string &matchingSignature = "")
{
    TSPoint start = ts_node_start_point(node);
    TSPoint end = ts_node_end_point(node);

    Symbol symbol;

    symbol.kind = kind;
    symbol.name = name;
    symbol.qualifiedName = qualifiedName(context, name);
    symbol.signature = signature;
    symbol.access = context.access;
    symbol.matchingSignature = matchingSignature;
    symbol.isDefinition = isDefinition;

    symbol.startLine = start.row + 1;
    symbol.startColumn = start.column + 1;
    symbol.endLine = end.row + 1;
    symbol.endColumn = end.column + 1;

    symbol.id = generateSymbolId(symbol);

    extractedSymbols.push_back(symbol);
}

std::string trim(const std::string &value)
{
    const size_t first = value.find_first_not_of(" \t\r\n");

    if (first == std::string::npos)
        return "";

    const size_t last = value.find_last_not_of(" \t\r\n");

    return value.substr(first, last - first + 1);
}

std::string extractBaseName(
    TSNode node,
    const std::string &source)
{
    std::string base = trim(nodeText(node, source));

    // Remove C++ inheritance modifiers.
    const std::vector<std::string> modifiers = {
        "public",
        "protected",
        "private",
        "virtual"};

    for (const auto &modifier : modifiers)
    {
        size_t pos = 0;

        while ((pos = base.find(modifier, pos)) != std::string::npos)
        {
            bool leftBoundary =
                pos == 0 ||
                base[pos - 1] == ' ' ||
                base[pos - 1] == '\t';

            size_t end = pos + modifier.length();

            bool rightBoundary =
                end == base.length() ||
                base[end] == ' ' ||
                base[end] == '\t';

            if (leftBoundary && rightBoundary)
            {
                base.erase(pos, modifier.length());
            }
            else
            {
                pos = end;
            }
        }
    }

    return trim(base);
}

void extractInheritance(
    TSNode classNode,
    const std::string &source,
    const std::string &sourceQualifiedName,
    const std::string &sourceSymbolId)
{
    uint32_t count = ts_node_named_child_count(classNode);

    for (uint32_t i = 0; i < count; ++i)
    {
        TSNode child = ts_node_named_child(classNode, i);

        if (strcmp(ts_node_type(child), "base_class_clause") != 0)
            continue;

        uint32_t baseCount = ts_node_named_child_count(child);

        for (uint32_t j = 0; j < baseCount; ++j)
        {
            TSNode baseNode = ts_node_named_child(child, j);

            std::string baseName =
                extractBaseName(baseNode, source);

            if (!baseName.empty())
            {
                pendingRelationships.push_back(
                    {"INHERITS", sourceQualifiedName, baseName, sourceSymbolId});

                InheritanceReference reference;
                reference.sourceSymbolId = sourceSymbolId;
                reference.targetName = baseName;
                reference.id = generateStableId(
                    "INHERITANCE_REFERENCE|" + sourceSymbolId + "|" +
                    baseName);
                extractedInheritanceReferences.push_back(
                    std::move(reference));
            }
        }
    }
}

const Symbol *findClassSymbol(
    const std::string &classQualifiedName,
    bool &ambiguous)
{
    const Symbol *match = nullptr;
    ambiguous = false;

    for (const Symbol &symbol : extractedSymbols)
    {
        if (symbol.kind != "CLASS" ||
            symbol.qualifiedName != classQualifiedName)
        {
            continue;
        }

        if (match && match->id != symbol.id)
        {
            ambiguous = true;
            return nullptr;
        }

        match = &symbol;
    }

    return match;
}

const Symbol *resolveClassSymbol(
    const std::string &baseName,
    const std::string &sourceQualifiedName,
    bool &ambiguous)
{
    ambiguous = false;

    std::string normalizedBaseName = trim(baseName);
    const bool globallyQualified =
        normalizedBaseName.rfind("::", 0) == 0;

    while (normalizedBaseName.rfind("::", 0) == 0)
        normalizedBaseName.erase(0, 2);

    if (globallyQualified)
        return findClassSymbol(normalizedBaseName, ambiguous);

    std::string scope = sourceQualifiedName;
    const size_t lastSeparator = scope.rfind("::");

    if (lastSeparator == std::string::npos)
        scope.clear();
    else
        scope.erase(lastSeparator);

    while (!scope.empty())
    {
        const Symbol *match = findClassSymbol(
            scope + "::" + normalizedBaseName,
            ambiguous);

        if (match || ambiguous)
            return match;

        const size_t scopeSeparator = scope.rfind("::");

        if (scopeSeparator == std::string::npos)
            scope.clear();
        else
            scope.erase(scopeSeparator);
    }

    return findClassSymbol(normalizedBaseName, ambiguous);
}

void resolveInheritanceRelationships()
{
    for (const PendingRelationship &pending : pendingRelationships)
    {
        bool sourceAmbiguous = false;
        const Symbol *source = findClassSymbol(
            pending.sourceName,
            sourceAmbiguous);

        bool targetAmbiguous = false;
        const Symbol *target = resolveClassSymbol(
            pending.targetName,
            pending.sourceName,
            targetAmbiguous);

        if (source && !sourceAmbiguous && !target && !targetAmbiguous)
            continue;

        if (!source || !target || sourceAmbiguous || targetAmbiguous)
        {
            std::ostringstream diagnostic;
            diagnostic
                << "Could not resolve "
                << pending.kind << " relationship: "
                << pending.sourceName << " -> "
                << pending.targetName;

            if (sourceAmbiguous || targetAmbiguous)
                diagnostic << " (ambiguous symbol)";

            parserDiagnostics.push_back(diagnostic.str());
            continue;
        }

        Relationship relationship;
        relationship.kind = pending.kind;
        relationship.sourceId = source->id;
        relationship.targetId = target->id;
        relationship.sourceName = source->qualifiedName;
        relationship.targetName = target->qualifiedName;
        relationship.id = generateRelationshipId(relationship);

        extractedRelationships.push_back(relationship);
    }
}

void extractFriendDeclaration(
    TSNode node,
    const std::string &source,
    const SymbolContext &context)
{
    uint32_t count = ts_node_named_child_count(node);

    for (uint32_t i = 0; i < count; ++i)
    {
        TSNode child = ts_node_named_child(node, i);

        TSNode declarator =
            ts_node_child_by_field_name(child, "declarator", 10);

        if (ts_node_is_null(declarator))
            continue;

        TSNode nameNode = findDeclaratorName(declarator);

        if (ts_node_is_null(nameNode))
            continue;

        std::string name = nodeText(nameNode, source);

        if (name.empty())
            continue;

        SymbolContext friendContext = context;
        friendContext.classNames.clear();

        printSymbol(
            "FRIEND_FUNCTION",
            name,
            node,
            friendContext,
            nodeText(node, source),
            false,
            canonicalFunctionSignature(declarator, source));

        return;
    }
}

bool extractStaticMemberDefinition(
    TSNode node,
    const std::string &source)
{
    uint32_t count = ts_node_named_child_count(node);

    for (uint32_t i = 0; i < count; ++i)
    {
        TSNode child = ts_node_named_child(node, i);

        if (strcmp(ts_node_type(child), "init_declarator") != 0)
            continue;

        TSNode declarator =
            ts_node_child_by_field_name(child, "declarator", 10);

        if (ts_node_is_null(declarator))
            continue;

        TSNode nameNode = findDeclaratorName(declarator);

        if (ts_node_is_null(nameNode))
            continue;

        std::string name = nodeText(nameNode, source);

        // Only report qualified names such as ClassName::member.
        if (name.find("::") == std::string::npos)
            continue;

        SymbolContext context;

        printSymbol(
            "STATIC_FIELD_DEFINITION",
            name,
            node,
            context,
            nodeText(node, source));
        return true;
    }

    return false;
}

void extractDeclaration(
    TSNode node,
    const std::string &source,
    const SymbolContext &context)
{
    // A class declaration can contain a function declaration
    // (including pure virtual methods) or a data field.
    std::string declarationText = nodeText(node, source);

    TSNode declarator = ts_node_child_by_field_name(
        node, "declarator", 10);

    if (ts_node_is_null(declarator))
    {
        uint32_t count = ts_node_named_child_count(node);

        for (uint32_t i = 0; i < count; ++i)
        {
            TSNode child = ts_node_named_child(node, i);

            if (strcmp(ts_node_type(child), "function_declarator") == 0 ||
                strcmp(ts_node_type(child), "pointer_declarator") == 0 ||
                strcmp(ts_node_type(child), "reference_declarator") == 0 ||
                strcmp(ts_node_type(child), "init_declarator") == 0)
            {
                declarator = child;
                break;
            }
        }
    }

    if (ts_node_is_null(declarator))
    {
        std::ostringstream declaration;
        declaration << "DECLARATION: "
                    << qualifiedName(context, declarationText)
                    << " | Access: " << context.access
                    << " | Line: " << locationText(node);
        extractedDeclarations.push_back(declaration.str());
        return;
    }

    std::string declaratorType = ts_node_type(declarator);

    bool isFunction =
        declaratorType == "function_declarator" ||
        declarationText.find("operator") != std::string::npos ||
        declarationText.find("virtual") != std::string::npos;

    TSNode nameNode = findDeclaratorName(declarator);
    std::string name = nodeText(nameNode, source);

    if (name.empty())
        return;

    if (isFunction)
    {
        std::string kind = functionKind(
            name, node, source, context);

        printSymbol(
            kind,
            name,
            node,
            context,
            declarationText,
            false,
            canonicalFunctionSignature(declarator, source));
    }
    else
    {
        std::string kind =
            declarationText.find("static") != std::string::npos
                ? "STATIC_FIELD"
                : "FIELD";

        printSymbol(
            kind,
            name,
            node,
            context,
            declarationText);
    }
}

void extractEnumerators(
    TSNode node,
    const std::string &source,
    const SymbolContext &context)
{
    if (strcmp(ts_node_type(node), "enumerator") == 0)
    {
        TSNode nameNode = ts_node_child_by_field_name(node, "name", 4);
        if (ts_node_is_null(nameNode))
            return;

        TSNode valueNode = ts_node_child_by_field_name(node, "value", 5);
        const std::string value =
            ts_node_is_null(valueNode) ? "" : nodeText(valueNode, source);
        printSymbol(
            "ENUMERATOR",
            nodeText(nameNode, source),
            node,
            context,
            value,
            true);
        return;
    }

    const uint32_t count = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < count; ++i)
    {
        extractEnumerators(
            ts_node_named_child(node, i),
            source,
            context);
    }
}

void extractEnum(
    TSNode node,
    const std::string &source,
    const SymbolContext &parentContext)
{
    TSNode nameNode = ts_node_child_by_field_name(node, "name", 4);
    if (ts_node_is_null(nameNode))
        return;

    const std::string name = nodeText(nameNode, source);
    TSNode body = ts_node_child_by_field_name(node, "body", 4);
    printSymbol(
        "ENUM",
        name,
        node,
        parentContext,
        "",
        !ts_node_is_null(body));

    if (ts_node_is_null(body))
        return;

    SymbolContext enumeratorContext = parentContext;
    const uint32_t childCount = ts_node_child_count(node);
    bool scoped = false;
    for (uint32_t i = 0; i < childCount; ++i)
    {
        const std::string childText =
            nodeText(ts_node_child(node, i), source);
        if (childText == "class" || childText == "struct")
        {
            scoped = true;
            break;
        }
    }

    if (scoped)
        enumeratorContext.classNames.push_back(name);
    extractEnumerators(body, source, enumeratorContext);
}

void extractEnumSpecifiers(
    TSNode node,
    const std::string &source,
    const SymbolContext &context)
{
    if (strcmp(ts_node_type(node), "enum_specifier") == 0)
    {
        extractEnum(node, source, context);
        return;
    }

    const uint32_t count = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < count; ++i)
    {
        extractEnumSpecifiers(
            ts_node_named_child(node, i),
            source,
            context);
    }
}

void extractTypeSpecifiers(
    TSNode node,
    const std::string &source,
    const SymbolContext &context);

void extractClass(
    TSNode node,
    const std::string &source,
    const SymbolContext &parentContext);

void extractTypeAlias(
    TSNode node,
    const std::string &source,
    const SymbolContext &context)
{
    const std::string nodeType = ts_node_type(node);
    if (nodeType == "alias_declaration")
    {
        TSNode nameNode = ts_node_child_by_field_name(node, "name", 4);
        if (ts_node_is_null(nameNode))
            return;

        const std::string declaration = nodeText(node, source);
        printSymbol(
            "TYPE_ALIAS",
            nodeText(nameNode, source),
            node,
            context,
            declaration,
            true);
        return;
    }

    const std::string declaration = nodeText(node, source);
    extractTypeSpecifiers(node, source, context);
    const uint32_t childCount = ts_node_child_count(node);
    for (uint32_t i = 0; i < childCount; ++i)
    {
        const char *field = ts_node_field_name_for_child(node, i);
        if (!field || strcmp(field, "declarator") != 0)
            continue;

        TSNode declarator = ts_node_child(node, i);
        TSNode nameNode = findDeclaratorName(declarator);
        if (ts_node_is_null(nameNode))
            continue;

        printSymbol(
            "TYPE_ALIAS",
            nodeText(nameNode, source),
            node,
            context,
            declaration,
            true);
    }
}

void extractTypeSpecifiers(
    TSNode node,
    const std::string &source,
    const SymbolContext &context)
{
    const char *type = ts_node_type(node);
    if (strcmp(type, "class_specifier") == 0 ||
        strcmp(type, "struct_specifier") == 0 ||
        strcmp(type, "union_specifier") == 0)
    {
        extractClass(node, source, context);
        return;
    }
    if (strcmp(type, "enum_specifier") == 0)
    {
        extractEnum(node, source, context);
        return;
    }

    const uint32_t count = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < count; ++i)
    {
        extractTypeSpecifiers(
            ts_node_named_child(node, i),
            source,
            context);
    }
}

bool extractNestedClasses(
    TSNode node,
    const std::string &source,
    const SymbolContext &context);

void extractClass(
    TSNode node,
    const std::string &source,
    const SymbolContext &parentContext)
{
    TSNode nameNode = ts_node_child_by_field_name(
        node, "name", 4);

    if (ts_node_is_null(nameNode))
        return;

    std::string className = nodeText(nameNode, source);
    TSNode body = ts_node_child_by_field_name(
        node, "body", 4);

    SymbolContext context = parentContext;
    context.classNames.push_back(className);
    context.access = parentContext.isC ? "global" : "private";

    const char *aggregateType = ts_node_type(node);
    std::string kind = "CLASS";
    if (parentContext.isC &&
        strcmp(aggregateType, "struct_specifier") == 0)
    {
        kind = "STRUCT";
    }
    else if (parentContext.isC &&
             strcmp(aggregateType, "union_specifier") == 0)
    {
        kind = "UNION";
    }

    printSymbol(
        kind,
        className,
        node,
        parentContext,
        "",
        !ts_node_is_null(body),
        "type");

    extractInheritance(
        node,
        source,
        qualifiedName(parentContext, className),
        extractedSymbols.back().id);

    if (ts_node_is_null(body))
        return;

    uint32_t count = ts_node_named_child_count(body);

    for (uint32_t i = 0; i < count; ++i)
    {
        TSNode child = ts_node_named_child(body, i);
        const char *type = ts_node_type(child);

        if (strcmp(type, "access_specifier") == 0)
        {
            context.access = nodeText(child, source);
        }
        else if (strcmp(type, "function_definition") == 0)
        {
            TSNode declarator = ts_node_child_by_field_name(
                child, "declarator", 10);

            TSNode name = findDeclaratorName(declarator);
            std::string functionName = nodeText(name, source);

            if (!functionName.empty())
            {
                std::string kind = functionKind(
                    functionName, child, source, context);

                printSymbol(
                    kind,
                    functionName,
                    child,
                    context,
                    nodeText(declarator, source),
                    true,
                    canonicalFunctionSignature(declarator, source));
            }
        }
        else if (strcmp(type, "friend_declaration") == 0)
        {
            extractFriendDeclaration(child, source, context);
        }
        else if (strcmp(type, "enum_specifier") == 0)
        {
            extractEnum(child, source, context);
        }
        else if (strcmp(type, "alias_declaration") == 0 ||
                 strcmp(type, "type_definition") == 0)
        {
            extractTypeAlias(child, source, context);
        }
        else if (strcmp(type, "field_declaration") == 0 ||
                 strcmp(type, "declaration") == 0)
        {
            if (!extractNestedClasses(child, source, context))
            {
                extractEnumSpecifiers(child, source, context);
                extractDeclaration(child, source, context);
            }
        }
        else if (strcmp(type, "class_specifier") == 0 ||
                 strcmp(type, "struct_specifier") == 0 ||
                 strcmp(type, "union_specifier") == 0)
        {
            extractClass(child, source, context);
        }
    }
}

bool extractNestedClasses(
    TSNode node,
    const std::string &source,
    const SymbolContext &context)
{
    const char *type = ts_node_type(node);

    if (strcmp(type, "class_specifier") == 0 ||
        strcmp(type, "struct_specifier") == 0 ||
        strcmp(type, "union_specifier") == 0)
    {
        TSNode nameNode = ts_node_child_by_field_name(
            node, "name", 4);
        TSNode body = ts_node_child_by_field_name(
            node, "body", 4);

        if (ts_node_is_null(nameNode) || ts_node_is_null(body))
            return false;

        extractClass(node, source, context);
        return true;
    }

    bool found = false;
    uint32_t count = ts_node_named_child_count(node);

    for (uint32_t i = 0; i < count; ++i)
    {
        if (extractNestedClasses(
                ts_node_named_child(node, i),
                source,
                context))
        {
            found = true;
        }
    }

    return found;
}

void extractSymbols(
    TSNode node,
    const std::string &source,
    SymbolContext context)
{
    const char *type = ts_node_type(node);

    if (strcmp(type, "namespace_definition") == 0)
    {
        TSNode nameNode = ts_node_child_by_field_name(
            node, "name", 4);

        if (!ts_node_is_null(nameNode))
        {
            std::string name = nodeText(nameNode, source);

            printSymbol("NAMESPACE", name, node, context);

            if (!context.nameSpace.empty())
                context.nameSpace += "::";

            context.nameSpace += name;
        }
        else
        {
            if (!context.nameSpace.empty())
                context.nameSpace += "::";

            context.nameSpace += "(anonymous namespace)";
        }
    }

    if (strcmp(type, "class_specifier") == 0 ||
        strcmp(type, "struct_specifier") == 0 ||
        strcmp(type, "union_specifier") == 0)
    {
        extractClass(node, source, context);
        return;
    }
    if (strcmp(type, "enum_specifier") == 0)
    {
        extractEnum(node, source, context);
        return;
    }
    if (strcmp(type, "alias_declaration") == 0 ||
        strcmp(type, "type_definition") == 0)
    {
        extractTypeAlias(node, source, context);
        return;
    }
    if (strcmp(type, "declaration") == 0)
    {
        if (!extractStaticMemberDefinition(node, source))
            extractDeclaration(node, source, context);
    }
    if (strcmp(type, "function_definition") == 0)
    {
        TSNode declarator = ts_node_child_by_field_name(
            node, "declarator", 10);

        TSNode nameNode = findDeclaratorName(declarator);
        std::string name = nodeText(nameNode, source);

        if (!name.empty())
        {
            printSymbol(
                "FUNCTION",
                name,
                node,
                context,
                nodeText(declarator, source),
                true,
                canonicalFunctionSignature(declarator, source));
        }

        return;
    }

    uint32_t count = ts_node_named_child_count(node);

    for (uint32_t i = 0; i < count; ++i)
    {
        extractSymbols(
            ts_node_named_child(node, i),
            source,
            context);
    }
}

void collectSyntaxDiagnostics(
    TSNode node,
    bool parentIsError,
    const std::string &languageName)
{
    const bool isError = ts_node_is_error(node);
    const bool isMissing = ts_node_is_missing(node);

    if (isMissing || (isError && !parentIsError))
    {
        const TSPoint start = ts_node_start_point(node);
        const TSPoint end = ts_node_end_point(node);
        std::ostringstream diagnostic;
        if (isMissing)
        {
            diagnostic << "Missing " << languageName << " syntax node "
                       << ts_node_type(node)
                       << " at line " << start.row + 1
                       << ", column " << start.column + 1;
        }
        else
        {
            diagnostic
                << languageName << " syntax error region starts at line "
                << start.row + 1 << ", column " << start.column + 1
                << " and ends at line " << end.row + 1
                << ", column " << end.column + 1;
        }
        parserDiagnostics.push_back(diagnostic.str());
    }

    const uint32_t childCount = ts_node_child_count(node);
    for (uint32_t i = 0; i < childCount; ++i)
    {
        collectSyntaxDiagnostics(
            ts_node_child(node, i),
            parentIsError || isError,
            languageName);
    }
}

struct TypeScriptContext
{
    std::vector<std::string> scopes;
    bool inClass = false;
    bool inInterface = false;
};

TSNode typeScriptField(TSNode node, const char *name)
{
    return ts_node_child_by_field_name(
        node,
        name,
        static_cast<std::uint32_t>(std::strlen(name)));
}

std::string typeScriptQualifiedName(
    const TypeScriptContext &context,
    const std::string &name)
{
    std::string result;
    for (const std::string &scope : context.scopes)
    {
        if (!result.empty())
            result += ".";
        result += scope;
    }

    if (!result.empty())
        result += ".";
    return result + name;
}

void printTypeScriptSymbol(
    const std::string &kind,
    const std::string &name,
    TSNode node,
    const TypeScriptContext &context,
    const std::string &signature = "",
    bool isDefinition = false,
    const std::string &matchingSignature = "")
{
    if (name.empty())
        return;

    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);

    Symbol symbol;
    symbol.kind = kind;
    symbol.name = name;
    symbol.qualifiedName = typeScriptQualifiedName(context, name);
    symbol.signature = signature;
    symbol.access = "global";
    symbol.matchingSignature = matchingSignature;
    symbol.isDefinition = isDefinition;
    symbol.startLine = start.row + 1;
    symbol.startColumn = start.column + 1;
    symbol.endLine = end.row + 1;
    symbol.endColumn = end.column + 1;
    symbol.id = generateSymbolId(symbol);
    extractedSymbols.push_back(std::move(symbol));
}

std::pair<std::string, std::string> typeScriptCallableSignatures(
    TSNode node,
    const std::string &source)
{
    const TSNode typeParameters =
        typeScriptField(node, "type_parameters");
    const TSNode parameters = typeScriptField(node, "parameters");
    const TSNode parameter = typeScriptField(node, "parameter");
    const TSNode returnType = typeScriptField(node, "return_type");

    std::string matchingSignature;
    if (!ts_node_is_null(parameters))
    {
        matchingSignature = nodeText(parameters, source);
    }
    else if (!ts_node_is_null(parameter))
    {
        matchingSignature =
            "(" + nodeText(parameter, source) + ")";
    }
    else
    {
        matchingSignature = "()";
    }

    std::string signature;
    if (!ts_node_is_null(typeParameters))
        signature += nodeText(typeParameters, source);
    signature += matchingSignature;
    if (!ts_node_is_null(returnType))
        signature += nodeText(returnType, source);
    return {signature, matchingSignature};
}

bool isTypeScriptNodeType(TSNode node, const char *type)
{
    return !ts_node_is_null(node) &&
           std::strcmp(ts_node_type(node), type) == 0;
}

void extractTypeScriptVariable(
    TSNode declarator,
    const std::string &source,
    const TypeScriptContext &context)
{
    const TSNode nameNode = typeScriptField(declarator, "name");
    if (!isTypeScriptNodeType(nameNode, "identifier"))
        return;

    const std::string name = nodeText(nameNode, source);
    const TSNode value = typeScriptField(declarator, "value");
    if (isTypeScriptNodeType(value, "arrow_function") ||
        isTypeScriptNodeType(value, "function_expression"))
    {
        const auto signatures =
            typeScriptCallableSignatures(value, source);
        printTypeScriptSymbol(
            "FUNCTION",
            name,
            value,
            context,
            signatures.first,
            true,
            signatures.second);
        return;
    }

    const TSNode annotation = typeScriptField(declarator, "type");
    printTypeScriptSymbol(
        "VARIABLE",
        name,
        declarator,
        context,
        nodeText(annotation, source),
        true);
}

void extractTypeScriptSymbols(
    TSNode node,
    const std::string &source,
    TypeScriptContext context)
{
    const char *type = ts_node_type(node);

    if (std::strcmp(type, "class_declaration") == 0 ||
        std::strcmp(type, "interface_declaration") == 0)
    {
        const bool isClass = std::strcmp(type, "class_declaration") == 0;
        const TSNode nameNode = typeScriptField(node, "name");
        const std::string name = nodeText(nameNode, source);
        const TSNode typeParameters = typeScriptField(node, "type_parameters");
        printTypeScriptSymbol(
            isClass ? "CLASS" : "INTERFACE",
            name,
            node,
            context,
            nodeText(typeParameters, source),
            true);

        if (!name.empty())
        {
            context.scopes.push_back(name);
            context.inClass = isClass;
            context.inInterface = !isClass;
            const TSNode body = typeScriptField(node, "body");
            if (!ts_node_is_null(body))
                extractTypeScriptSymbols(body, source, context);
        }
        return;
    }

    if (std::strcmp(type, "internal_module") == 0 ||
        std::strcmp(type, "module") == 0)
    {
        const TSNode nameNode = typeScriptField(node, "name");
        std::string name = trim(nodeText(nameNode, source));
        if (name.size() >= 2 &&
            (name.front() == '"' || name.front() == '\'') &&
            name.back() == name.front())
        {
            name = name.substr(1, name.size() - 2);
        }
        printTypeScriptSymbol("NAMESPACE", name, node, context);
        if (!name.empty())
        {
            context.scopes.push_back(name);
            const TSNode body = typeScriptField(node, "body");
            if (!ts_node_is_null(body))
                extractTypeScriptSymbols(body, source, context);
        }
        return;
    }

    if (std::strcmp(type, "function_declaration") == 0 ||
        std::strcmp(type, "generator_function_declaration") == 0 ||
        std::strcmp(type, "function_signature") == 0)
    {
        const TSNode nameNode = typeScriptField(node, "name");
        const auto signatures =
            typeScriptCallableSignatures(node, source);
        const bool isDefinition =
            !ts_node_is_null(typeScriptField(node, "body"));
        printTypeScriptSymbol(
            "FUNCTION",
            nodeText(nameNode, source),
            node,
            context,
            signatures.first,
            isDefinition,
            signatures.second);
        return;
    }

    if (std::strcmp(type, "method_definition") == 0 ||
        std::strcmp(type, "method_signature") == 0)
    {
        if ((std::strcmp(type, "method_definition") == 0 &&
             !context.inClass) ||
            (std::strcmp(type, "method_signature") == 0 &&
             !context.inInterface))
        {
            return;
        }

        const TSNode nameNode = typeScriptField(node, "name");
        const auto signatures =
            typeScriptCallableSignatures(node, source);
        const bool isDefinition =
            !ts_node_is_null(typeScriptField(node, "body"));
        printTypeScriptSymbol(
            "METHOD",
            nodeText(nameNode, source),
            node,
            context,
            signatures.first,
            isDefinition,
            signatures.second);
        return;
    }

    if (std::strcmp(type, "public_field_definition") == 0 ||
        std::strcmp(type, "field_definition") == 0 ||
        std::strcmp(type, "property_signature") == 0)
    {
        const bool isClassField =
            std::strcmp(type, "public_field_definition") == 0 ||
            std::strcmp(type, "field_definition") == 0;
        if ((isClassField && !context.inClass) ||
            (!isClassField && !context.inInterface))
        {
            return;
        }
        TSNode nameNode = typeScriptField(node, "name");
        if (ts_node_is_null(nameNode) && isClassField)
            nameNode = typeScriptField(node, "property");
        const TSNode annotation = typeScriptField(node, "type");
        printTypeScriptSymbol(
            "FIELD",
            nodeText(nameNode, source),
            node,
            context,
            nodeText(annotation, source),
            true);
        return;
    }

    if (std::strcmp(type, "type_alias_declaration") == 0)
    {
        printTypeScriptSymbol(
            "TYPE_ALIAS",
            nodeText(typeScriptField(node, "name"), source),
            node,
            context,
            nodeText(typeScriptField(node, "value"), source),
            true);
        return;
    }

    if (std::strcmp(type, "enum_declaration") == 0)
    {
        const TSNode nameNode = typeScriptField(node, "name");
        const std::string name = nodeText(nameNode, source);
        printTypeScriptSymbol("ENUM", name, node, context, "", true);
        const TSNode body = typeScriptField(node, "body");
        if (!name.empty() && !ts_node_is_null(body))
        {
            TypeScriptContext enumContext = context;
            enumContext.scopes.push_back(name);
            const uint32_t childCount = ts_node_named_child_count(body);
            for (uint32_t i = 0; i < childCount; ++i)
            {
                const TSNode member = ts_node_named_child(body, i);
                TSNode memberName = member;
                if (isTypeScriptNodeType(member, "enum_assignment"))
                    memberName = typeScriptField(member, "name");
                printTypeScriptSymbol(
                    "ENUMERATOR",
                    nodeText(memberName, source),
                    member,
                    enumContext,
                    "",
                    true);
            }
        }
        return;
    }

    if (std::strcmp(type, "lexical_declaration") == 0 ||
        std::strcmp(type, "variable_declaration") == 0)
    {
        if (!context.inClass && !context.inInterface)
        {
            const uint32_t childCount = ts_node_named_child_count(node);
            for (uint32_t i = 0; i < childCount; ++i)
            {
                const TSNode child = ts_node_named_child(node, i);
                if (isTypeScriptNodeType(child, "variable_declarator"))
                    extractTypeScriptVariable(child, source, context);
                else
                {
                    const uint32_t declarationChildCount =
                        ts_node_named_child_count(child);
                    for (uint32_t j = 0; j < declarationChildCount; ++j)
                    {
                        const TSNode declarator =
                            ts_node_named_child(child, j);
                        if (isTypeScriptNodeType(
                                declarator,
                                "variable_declarator"))
                        {
                            extractTypeScriptVariable(
                                declarator,
                                source,
                                context);
                        }
                    }
                }
            }
        }
        return;
    }

    const uint32_t childCount = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < childCount; ++i)
    {
        extractTypeScriptSymbols(
            ts_node_named_child(node, i),
            source,
            context);
    }
}

void extractTypeScriptImports(TSNode node, const std::string &source)
{
    const char *type = ts_node_type(node);
    if (std::strcmp(type, "import_statement") == 0 ||
        std::strcmp(type, "export_statement") == 0)
    {
        const TSNode sourceNode = typeScriptField(node, "source");
        if (!ts_node_is_null(sourceNode))
        {
            std::string path = nodeText(sourceNode, source);
            if (path.size() >= 2 &&
                (path.front() == '"' || path.front() == '\'') &&
                path.back() == path.front())
            {
                path = path.substr(1, path.size() - 2);
            }

            IncludeDependency dependency;
            dependency.path = std::move(path);
            dependency.style = "module";
            dependency.line = ts_node_start_point(node).row + 1;
            dependency.id = generateStableId(
                currentSourceFile + "|IMPORTS|" + dependency.path);
            extractedIncludes.push_back(std::move(dependency));
        }
    }

    const uint32_t childCount = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < childCount; ++i)
    {
        extractTypeScriptImports(ts_node_named_child(node, i), source);
    }
}

const Symbol *findTypeScriptFunctionSymbol(TSNode node)
{
    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    for (const Symbol &symbol : extractedSymbols)
    {
        if (symbol.isDefinition &&
            (symbol.kind == "FUNCTION" || symbol.kind == "METHOD") &&
            symbol.startLine == start.row + 1 &&
            symbol.startColumn == start.column + 1 &&
            symbol.endLine == end.row + 1 &&
            symbol.endColumn == end.column + 1)
        {
            return &symbol;
        }
    }
    return nullptr;
}

void extractTypeScriptCallSites(
    TSNode node,
    const std::string &source,
    const std::string &enclosingFunctionId = "")
{
    std::string callerId = enclosingFunctionId;
    const char *type = ts_node_type(node);
    if (std::strcmp(type, "function_declaration") == 0 ||
        std::strcmp(type, "generator_function_declaration") == 0 ||
        std::strcmp(type, "method_definition") == 0 ||
        std::strcmp(type, "arrow_function") == 0 ||
        std::strcmp(type, "function_expression") == 0)
    {
        const Symbol *function = findTypeScriptFunctionSymbol(node);
        if (function)
            callerId = function->id;
    }

    if (std::strcmp(type, "call_expression") == 0 &&
        !callerId.empty())
    {
        const TSNode functionNode = typeScriptField(node, "function");
        const TSNode argumentsNode = typeScriptField(node, "arguments");
        if (!ts_node_is_null(functionNode))
        {
            const TSPoint start = ts_node_start_point(node);
            CallSite callSite;
            callSite.callerSymbolId = callerId;
            callSite.calleeExpression = nodeText(functionNode, source);
            callSite.argumentCount =
                ts_node_is_null(argumentsNode)
                    ? 0
                    : countCallArguments(argumentsNode);
            callSite.line = start.row + 1;
            callSite.column = start.column + 1;
            callSite.id = generateStableId(
                "CALLSITE|" + callSite.callerSymbolId + "|" +
                callSite.calleeExpression + "|" +
                std::to_string(callSite.line) + "|" +
                std::to_string(callSite.column));
            extractedCallSites.push_back(std::move(callSite));
        }
    }

    const uint32_t childCount = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < childCount; ++i)
    {
        extractTypeScriptCallSites(
            ts_node_named_child(node, i),
            source,
            callerId);
    }
}

struct PythonContext
{
    std::vector<std::string> scopes;
    bool inClass = false;
    bool inFunction = false;
};

TSNode pythonField(TSNode node, const char *name)
{
    return ts_node_child_by_field_name(
        node,
        name,
        static_cast<std::uint32_t>(std::strlen(name)));
}

bool isPythonNodeType(TSNode node, const char *type)
{
    return !ts_node_is_null(node) &&
           std::strcmp(ts_node_type(node), type) == 0;
}

std::string pythonQualifiedName(
    const PythonContext &context,
    const std::string &name)
{
    std::string result;
    for (const std::string &scope : context.scopes)
    {
        if (!result.empty())
            result += ".";
        result += scope;
    }

    if (!result.empty())
        result += ".";
    return result + name;
}

void printPythonSymbol(
    const std::string &kind,
    const std::string &name,
    TSNode node,
    const PythonContext &context,
    const std::string &signature = "",
    bool isDefinition = false,
    const std::string &matchingSignature = "")
{
    if (name.empty())
        return;

    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);

    Symbol symbol;
    symbol.kind = kind;
    symbol.name = name;
    symbol.qualifiedName = pythonQualifiedName(context, name);
    symbol.signature = signature;
    symbol.access = "global";
    symbol.matchingSignature = matchingSignature;
    symbol.isDefinition = isDefinition;
    symbol.startLine = start.row + 1;
    symbol.startColumn = start.column + 1;
    symbol.endLine = end.row + 1;
    symbol.endColumn = end.column + 1;
    symbol.id = generateSymbolId(symbol);
    extractedSymbols.push_back(std::move(symbol));
}

void collectPythonBindingNames(
    TSNode node,
    const std::string &source,
    std::vector<std::string> &names)
{
    if (isPythonNodeType(node, "identifier"))
    {
        names.push_back(nodeText(node, source));
        return;
    }

    const char *type = ts_node_type(node);
    if (std::strcmp(type, "pattern") != 0 &&
        std::strcmp(type, "pattern_list") != 0 &&
        std::strcmp(type, "list_pattern") != 0 &&
        std::strcmp(type, "tuple_pattern") != 0)
    {
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        collectPythonBindingNames(
            ts_node_named_child(node, i),
            source,
            names);
    }
}

void addPythonModuleDependency(
    const std::string &path,
    std::uint32_t line)
{
    if (path.empty())
        return;

    IncludeDependency dependency;
    dependency.path = path;
    dependency.style = "module";
    dependency.line = line;
    dependency.id = generateStableId(
        currentSourceFile + "|IMPORTS|" + dependency.path);
    extractedIncludes.push_back(std::move(dependency));
}

std::string pythonImportPath(TSNode moduleNode, const std::string &source)
{
    std::string path = trim(nodeText(moduleNode, source));
    if (path.empty() || path.front() != '.')
        return path;

    std::size_t relativeLevel = 0;
    while (relativeLevel < path.size() && path[relativeLevel] == '.')
        ++relativeLevel;

    std::string normalized;
    if (relativeLevel == 1)
    {
        normalized = "./";
    }
    else
    {
        for (std::size_t i = 1; i < relativeLevel; ++i)
            normalized += "../";
    }

    for (std::size_t i = relativeLevel; i < path.size(); ++i)
        normalized += path[i] == '.' ? '/' : path[i];
    return normalized;
}

void extractPythonImports(TSNode node, const std::string &source)
{
    const char *type = ts_node_type(node);
    if (std::strcmp(type, "import_statement") == 0)
    {
        const std::uint32_t childCount = ts_node_named_child_count(node);
        for (std::uint32_t i = 0; i < childCount; ++i)
        {
            TSNode imported = ts_node_named_child(node, i);
            if (isPythonNodeType(imported, "aliased_import"))
                imported = pythonField(imported, "name");
            addPythonModuleDependency(
                nodeText(imported, source),
                ts_node_start_point(node).row + 1);
        }
    }
    else if (std::strcmp(type, "import_from_statement") == 0)
    {
        addPythonModuleDependency(
            pythonImportPath(pythonField(node, "module_name"), source),
            ts_node_start_point(node).row + 1);
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractPythonImports(ts_node_named_child(node, i), source);
}

void extractPythonSymbols(
    TSNode node,
    const std::string &source,
    PythonContext context)
{
    const char *type = ts_node_type(node);

    if (std::strcmp(type, "decorated_definition") == 0)
    {
        const TSNode definition = pythonField(node, "definition");
        if (!ts_node_is_null(definition))
            extractPythonSymbols(definition, source, context);
        return;
    }

    if (std::strcmp(type, "class_definition") == 0)
    {
        const std::string name =
            nodeText(pythonField(node, "name"), source);
        std::string signature =
            nodeText(pythonField(node, "type_parameters"), source);
        signature += nodeText(pythonField(node, "superclasses"), source);
        printPythonSymbol("CLASS", name, node, context, signature, true);

        if (!name.empty())
        {
            context.scopes.push_back(name);
            context.inClass = true;
            context.inFunction = false;
            extractPythonSymbols(pythonField(node, "body"), source, context);
        }
        return;
    }

    if (std::strcmp(type, "function_definition") == 0)
    {
        const std::string name =
            nodeText(pythonField(node, "name"), source);
        const TSNode parameters = pythonField(node, "parameters");
        const TSNode returnType = pythonField(node, "return_type");
        std::string signature = nodeText(
            pythonField(node, "type_parameters"),
            source);
        const std::string parameterSignature =
            nodeText(parameters, source);
        signature += parameterSignature;
        if (!ts_node_is_null(returnType))
            signature += " -> " + nodeText(returnType, source);

        const bool isMethod = context.inClass && !context.inFunction;
        printPythonSymbol(
            isMethod ? "METHOD" : "FUNCTION",
            name,
            node,
            context,
            signature,
            true,
            parameterSignature);

        if (!name.empty())
        {
            context.scopes.push_back(name);
            context.inFunction = true;
            extractPythonSymbols(pythonField(node, "body"), source, context);
        }
        return;
    }

    if (std::strcmp(type, "assignment") == 0 && !context.inFunction)
    {
        std::vector<std::string> names;
        collectPythonBindingNames(
            pythonField(node, "left"),
            source,
            names);
        const std::string signature =
            nodeText(pythonField(node, "type"), source);
        for (const std::string &name : names)
        {
            printPythonSymbol(
                context.inClass ? "FIELD" : "VARIABLE",
                name,
                node,
                context,
                signature,
                true);
        }
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractPythonSymbols(ts_node_named_child(node, i), source, context);
}

const Symbol *findPythonFunctionSymbol(TSNode node)
{
    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    for (const Symbol &symbol : extractedSymbols)
    {
        if (symbol.isDefinition &&
            (symbol.kind == "FUNCTION" || symbol.kind == "METHOD") &&
            symbol.startLine == start.row + 1 &&
            symbol.startColumn == start.column + 1 &&
            symbol.endLine == end.row + 1 &&
            symbol.endColumn == end.column + 1)
        {
            return &symbol;
        }
    }
    return nullptr;
}

void extractPythonCallSites(
    TSNode node,
    const std::string &source,
    const std::string &enclosingFunctionId = "")
{
    std::string callerId = enclosingFunctionId;
    if (isPythonNodeType(node, "function_definition"))
    {
        const Symbol *function = findPythonFunctionSymbol(node);
        if (function)
            callerId = function->id;

        const TSNode body = pythonField(node, "body");
        if (!ts_node_is_null(body))
            extractPythonCallSites(body, source, callerId);
        return;
    }

    if (isPythonNodeType(node, "call") && !callerId.empty())
    {
        const TSNode functionNode = pythonField(node, "function");
        const TSNode argumentsNode = pythonField(node, "arguments");
        if (!ts_node_is_null(functionNode))
        {
            const TSPoint start = ts_node_start_point(node);
            CallSite callSite;
            callSite.callerSymbolId = callerId;
            callSite.calleeExpression = nodeText(functionNode, source);
            callSite.argumentCount =
                ts_node_is_null(argumentsNode)
                    ? 0
                    : countCallArguments(argumentsNode);
            callSite.line = start.row + 1;
            callSite.column = start.column + 1;
            callSite.id = generateStableId(
                "CALLSITE|" + callSite.callerSymbolId + "|" +
                callSite.calleeExpression + "|" +
                std::to_string(callSite.line) + "|" +
                std::to_string(callSite.column));
            extractedCallSites.push_back(std::move(callSite));
        }
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        extractPythonCallSites(
            ts_node_named_child(node, i),
            source,
            callerId);
    }
}

struct JavaContext
{
    std::string packageName;
    std::vector<std::string> scopes;
    bool inType = false;
};

TSNode javaField(TSNode node, const char *name)
{
    return ts_node_child_by_field_name(
        node,
        name,
        static_cast<std::uint32_t>(std::strlen(name)));
}

bool isJavaNodeType(TSNode node, const char *type)
{
    return !ts_node_is_null(node) &&
           std::strcmp(ts_node_type(node), type) == 0;
}

std::string javaQualifiedName(
    const JavaContext &context,
    const std::string &name)
{
    std::string result = context.packageName;
    for (const std::string &scope : context.scopes)
    {
        if (!result.empty())
            result += ".";
        result += scope;
    }

    if (!result.empty())
        result += ".";
    return result + name;
}

void printJavaSymbol(
    const std::string &kind,
    const std::string &name,
    TSNode node,
    const JavaContext &context,
    const std::string &signature = "",
    bool isDefinition = false,
    const std::string &matchingSignature = "")
{
    if (name.empty())
        return;

    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);

    Symbol symbol;
    symbol.kind = kind;
    symbol.name = name;
    symbol.qualifiedName = javaQualifiedName(context, name);
    symbol.signature = signature;
    symbol.access = "global";
    symbol.matchingSignature = matchingSignature;
    symbol.isDefinition = isDefinition;
    symbol.startLine = start.row + 1;
    symbol.startColumn = start.column + 1;
    symbol.endLine = end.row + 1;
    symbol.endColumn = end.column + 1;
    symbol.id = generateSymbolId(symbol);
    extractedSymbols.push_back(std::move(symbol));
}

std::string javaPackageName(TSNode root, const std::string &source)
{
    const std::uint32_t childCount = ts_node_named_child_count(root);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        const TSNode child = ts_node_named_child(root, i);
        if (isJavaNodeType(child, "package_declaration"))
        {
            const std::uint32_t packageChildCount =
                ts_node_named_child_count(child);
            for (std::uint32_t j = 0; j < packageChildCount; ++j)
            {
                const TSNode packageName =
                    ts_node_named_child(child, j);
                if (isJavaNodeType(packageName, "scoped_identifier") ||
                    isJavaNodeType(packageName, "identifier"))
                {
                    return nodeText(packageName, source);
                }
            }
        }
    }
    return "";
}

void addJavaModuleDependency(
    const std::string &importText,
    std::uint32_t line)
{
    std::string path = trim(importText);
    if (path.compare(0, 6, "import") == 0)
        path = trim(path.substr(6));
    if (path.compare(0, 7, "static ") == 0)
        path = trim(path.substr(7));
    if (!path.empty() && path.back() == ';')
        path.pop_back();
    path = trim(path);
    if (path.empty())
        return;

    for (char &ch : path)
    {
        if (ch == '.')
            ch = '/';
    }

    IncludeDependency dependency;
    dependency.path = std::move(path);
    dependency.style = "module";
    dependency.line = line;
    dependency.id = generateStableId(
        currentSourceFile + "|IMPORTS|" + dependency.path);
    extractedIncludes.push_back(std::move(dependency));
}

void extractJavaImports(TSNode node, const std::string &source)
{
    if (isJavaNodeType(node, "import_declaration"))
    {
        addJavaModuleDependency(
            nodeText(node, source),
            ts_node_start_point(node).row + 1);
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractJavaImports(ts_node_named_child(node, i), source);
}

bool isJavaTypeDeclaration(const char *type)
{
    return std::strcmp(type, "class_declaration") == 0 ||
           std::strcmp(type, "interface_declaration") == 0 ||
           std::strcmp(type, "enum_declaration") == 0 ||
           std::strcmp(type, "record_declaration") == 0 ||
           std::strcmp(type, "annotation_type_declaration") == 0;
}

void extractJavaSymbols(
    TSNode node,
    const std::string &source,
    JavaContext context)
{
    const char *type = ts_node_type(node);

    if (isJavaTypeDeclaration(type))
    {
        const std::string name =
            nodeText(javaField(node, "name"), source);
        const std::string kind =
            std::strcmp(type, "interface_declaration") == 0
                ? "INTERFACE"
                : std::strcmp(type, "enum_declaration") == 0
                      ? "ENUM"
                      : "CLASS";
        printJavaSymbol(
            kind,
            name,
            node,
            context,
            nodeText(javaField(node, "type_parameters"), source),
            true);

        if (!name.empty())
        {
            context.scopes.push_back(name);
            context.inType = true;
            if (std::strcmp(type, "record_declaration") == 0)
            {
                const TSNode parameters = javaField(node, "parameters");
                const std::uint32_t parameterCount =
                    ts_node_named_child_count(parameters);
                for (std::uint32_t i = 0; i < parameterCount; ++i)
                {
                    const TSNode parameter =
                        ts_node_named_child(parameters, i);
                    if (isJavaNodeType(parameter, "formal_parameter"))
                    {
                        printJavaSymbol(
                            "FIELD",
                            nodeText(javaField(parameter, "name"), source),
                            parameter,
                            context,
                            nodeText(javaField(parameter, "type"), source),
                            true);
                    }
                }
            }
            extractJavaSymbols(javaField(node, "body"), source, context);
        }
        return;
    }

    if (std::strcmp(type, "enum_constant") == 0 && context.inType)
    {
        printJavaSymbol(
            "ENUMERATOR",
            nodeText(javaField(node, "name"), source),
            node,
            context,
            "",
            true);
        return;
    }

    if (std::strcmp(type, "method_declaration") == 0 ||
        std::strcmp(type, "constructor_declaration") == 0)
    {
        const bool isConstructor =
            std::strcmp(type, "constructor_declaration") == 0;
        const TSNode parameters = javaField(node, "parameters");
        const std::string parameterSignature =
            nodeText(parameters, source);
        std::string signature =
            nodeText(javaField(node, "type_parameters"), source);
        signature += parameterSignature;
        if (!isConstructor)
            signature += " -> " + nodeText(javaField(node, "type"), source);
        signature += nodeText(javaField(node, "throws"), source);
        const bool isDefinition =
            !ts_node_is_null(javaField(node, "body"));
        printJavaSymbol(
            isConstructor ? "CONSTRUCTOR" : "METHOD",
            nodeText(javaField(node, "name"), source),
            node,
            context,
            signature,
            isDefinition,
            parameterSignature);
        return;
    }

    if (std::strcmp(type, "field_declaration") == 0 && context.inType)
    {
        const std::string fieldType =
            nodeText(javaField(node, "type"), source);
        const std::uint32_t declaratorCount =
            ts_node_child_count(node);
        for (std::uint32_t i = 0; i < declaratorCount; ++i)
        {
            const TSNode declarator = ts_node_child(node, i);
            if (!isJavaNodeType(declarator, "variable_declarator"))
                continue;
            printJavaSymbol(
                "FIELD",
                nodeText(javaField(declarator, "name"), source),
                declarator,
                context,
                fieldType + nodeText(
                                javaField(declarator, "dimensions"),
                                source),
                true);
        }
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractJavaSymbols(ts_node_named_child(node, i), source, context);
}

const Symbol *findJavaFunctionSymbol(TSNode node)
{
    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    for (const Symbol &symbol : extractedSymbols)
    {
        if (symbol.isDefinition &&
            (symbol.kind == "METHOD" || symbol.kind == "CONSTRUCTOR") &&
            symbol.startLine == start.row + 1 &&
            symbol.startColumn == start.column + 1 &&
            symbol.endLine == end.row + 1 &&
            symbol.endColumn == end.column + 1)
        {
            return &symbol;
        }
    }
    return nullptr;
}

void appendJavaCallSite(
    const std::string &callee,
    std::uint32_t argumentCount,
    TSNode node,
    const std::string &callerId)
{
    if (callerId.empty() || callee.empty())
        return;

    const TSPoint start = ts_node_start_point(node);
    CallSite callSite;
    callSite.callerSymbolId = callerId;
    callSite.calleeExpression = callee;
    callSite.argumentCount = argumentCount;
    callSite.line = start.row + 1;
    callSite.column = start.column + 1;
    callSite.id = generateStableId(
        "CALLSITE|" + callSite.callerSymbolId + "|" +
        callSite.calleeExpression + "|" +
        std::to_string(callSite.line) + "|" +
        std::to_string(callSite.column));
    extractedCallSites.push_back(std::move(callSite));
}

void extractJavaCallSites(
    TSNode node,
    const std::string &source,
    const std::string &enclosingFunctionId = "")
{
    std::string callerId = enclosingFunctionId;
    if (isJavaNodeType(node, "method_declaration") ||
        isJavaNodeType(node, "constructor_declaration"))
    {
        const Symbol *function = findJavaFunctionSymbol(node);
        if (function)
            callerId = function->id;

        const TSNode body = javaField(node, "body");
        if (!ts_node_is_null(body))
            extractJavaCallSites(body, source, callerId);
        return;
    }

    if (isJavaNodeType(node, "method_invocation"))
    {
        const TSNode name = javaField(node, "name");
        const TSNode object = javaField(node, "object");
        std::string callee = nodeText(name, source);
        if (!ts_node_is_null(object))
            callee = nodeText(object, source) + "." + callee;
        appendJavaCallSite(
            callee,
            countCallArguments(javaField(node, "arguments")),
            node,
            callerId);
    }
    else if (isJavaNodeType(node, "object_creation_expression"))
    {
        appendJavaCallSite(
            "new " + nodeText(javaField(node, "type"), source),
            countCallArguments(javaField(node, "arguments")),
            node,
            callerId);
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        extractJavaCallSites(
            ts_node_named_child(node, i),
            source,
            callerId);
    }
}

struct GoContext
{
    std::string packageName;
    std::vector<std::string> scopes;
};

TSNode goField(TSNode node, const char *field)
{
    return ts_node_child_by_field_name(
        node,
        field,
        static_cast<uint32_t>(std::strlen(field)));
}

bool isGoNodeType(TSNode node, const char *type)
{
    return !ts_node_is_null(node) &&
           std::strcmp(ts_node_type(node), type) == 0;
}

std::string goQualifiedName(
    const GoContext &context,
    const std::string &name)
{
    std::string result = context.packageName;
    for (const std::string &scope : context.scopes)
    {
        if (!result.empty())
            result += ".";
        result += scope;
    }
    if (!result.empty())
        result += ".";
    return result + name;
}

std::string printGoSymbol(
    const std::string &kind,
    const std::string &name,
    TSNode node,
    const GoContext &context,
    const std::string &signature = "",
    bool isDefinition = false,
    const std::string &matchingSignature = "")
{
    if (name.empty())
        return "";

    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    Symbol symbol;
    symbol.kind = kind;
    symbol.name = name;
    symbol.qualifiedName = goQualifiedName(context, name);
    symbol.signature = signature;
    symbol.access = "global";
    symbol.matchingSignature = matchingSignature;
    symbol.isDefinition = isDefinition;
    symbol.startLine = start.row + 1;
    symbol.startColumn = start.column + 1;
    symbol.endLine = end.row + 1;
    symbol.endColumn = end.column + 1;
    symbol.id = generateSymbolId(symbol);
    const std::string id = symbol.id;
    extractedSymbols.push_back(std::move(symbol));
    return id;
}

std::string goPackageName(TSNode root, const std::string &source)
{
    const std::uint32_t childCount = ts_node_named_child_count(root);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        const TSNode child = ts_node_named_child(root, i);
        if (isGoNodeType(child, "package_clause"))
        {
            for (std::uint32_t j = 0;
                 j < ts_node_named_child_count(child);
                 ++j)
            {
                const TSNode name = ts_node_named_child(child, j);
                if (isGoNodeType(name, "package_identifier"))
                    return nodeText(name, source);
            }
        }
    }
    return "";
}

void extractGoImports(TSNode node, const std::string &source)
{
    if (isGoNodeType(node, "import_spec"))
    {
        std::string path = trim(nodeText(goField(node, "path"), source));
        if (path.size() >= 2 &&
            (path.front() == '"' || path.front() == '`') &&
            path.back() == path.front())
        {
            path = path.substr(1, path.size() - 2);
        }
        if (!path.empty())
        {
            IncludeDependency dependency;
            dependency.path = path;
            dependency.style = "module";
            dependency.line = ts_node_start_point(node).row + 1;
            dependency.id = generateStableId(
                currentSourceFile + "|IMPORTS|" + dependency.path);
            extractedIncludes.push_back(std::move(dependency));
        }
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractGoImports(ts_node_named_child(node, i), source);
}

std::string findGoReceiverName(TSNode node, const std::string &source)
{
    if (isGoNodeType(node, "type_identifier"))
        return nodeText(node, source);

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        const std::string name =
            findGoReceiverName(ts_node_named_child(node, i), source);
        if (!name.empty())
            return name;
    }
    return "";
}

void extractGoSymbols(
    TSNode node,
    const std::string &source,
    GoContext context)
{
    const char *type = ts_node_type(node);

    if (std::strcmp(type, "type_spec") == 0)
    {
        const std::string name =
            nodeText(goField(node, "name"), source);
        const TSNode underlying = goField(node, "type");
        std::string kind = "TYPE_ALIAS";
        if (isGoNodeType(underlying, "struct_type"))
            kind = "STRUCT";
        else if (isGoNodeType(underlying, "interface_type"))
            kind = "INTERFACE";

        printGoSymbol(
            kind,
            name,
            node,
            context,
            nodeText(goField(node, "type_parameters"), source) +
                nodeText(underlying, source),
            true);

        if (!name.empty() &&
            (kind == "STRUCT" || kind == "INTERFACE"))
        {
            context.scopes.push_back(name);
            extractGoSymbols(underlying, source, context);
        }
        return;
    }

    if (std::strcmp(type, "type_alias") == 0)
    {
        printGoSymbol(
            "TYPE_ALIAS",
            nodeText(goField(node, "name"), source),
            node,
            context,
            nodeText(goField(node, "type"), source),
            true);
        return;
    }

    if (std::strcmp(type, "field_declaration") == 0)
    {
        const TSNode name = goField(node, "name");
        const std::string fieldName = nodeText(name, source);
        const std::string signature =
            nodeText(goField(node, "type"), source);
        if (!fieldName.empty())
        {
            printGoSymbol(
                "FIELD",
                fieldName,
                node,
                context,
                signature,
                true);
        }
        return;
    }

    if (std::strcmp(type, "method_elem") == 0)
    {
        const std::string name =
            nodeText(goField(node, "name"), source);
        const std::string parameters =
            nodeText(goField(node, "parameters"), source);
        const TSNode result = goField(node, "result");
        std::string signature = parameters;
        if (!ts_node_is_null(result))
            signature += " -> " + nodeText(result, source);
        printGoSymbol(
            "METHOD",
            name,
            node,
            context,
            signature,
            true,
            parameters);
        return;
    }

    if (std::strcmp(type, "function_declaration") == 0)
    {
        const std::string name =
            nodeText(goField(node, "name"), source);
        const std::string parameters =
            nodeText(goField(node, "parameters"), source);
        std::string signature = parameters;
        const TSNode result = goField(node, "result");
        if (!ts_node_is_null(result))
            signature += " -> " + nodeText(result, source);
        printGoSymbol(
            "FUNCTION",
            name,
            node,
            context,
            signature,
            true,
            parameters);
        return;
    }

    if (std::strcmp(type, "method_declaration") == 0)
    {
        const std::string receiver =
            findGoReceiverName(goField(node, "receiver"), source);
        if (!receiver.empty())
            context.scopes.push_back(receiver);
        const std::string name =
            nodeText(goField(node, "name"), source);
        const std::string parameters =
            nodeText(goField(node, "parameters"), source);
        std::string signature = parameters;
        const TSNode result = goField(node, "result");
        if (!ts_node_is_null(result))
            signature += " -> " + nodeText(result, source);
        printGoSymbol(
            "METHOD",
            name,
            node,
            context,
            signature,
            true,
            parameters);
        return;
    }

    if (std::strcmp(type, "var_spec") == 0 ||
        std::strcmp(type, "const_spec") == 0)
    {
        const std::string name =
            nodeText(goField(node, "name"), source);
        if (!name.empty())
        {
            printGoSymbol(
                std::strcmp(type, "const_spec") == 0
                    ? "CONSTANT"
                    : "VARIABLE",
                name,
                node,
                context,
                nodeText(goField(node, "type"), source),
                true);
        }
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractGoSymbols(ts_node_named_child(node, i), source, context);
}

const Symbol *findGoFunctionSymbol(TSNode node)
{
    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    for (const Symbol &symbol : extractedSymbols)
    {
        if (symbol.isDefinition &&
            (symbol.kind == "FUNCTION" || symbol.kind == "METHOD") &&
            symbol.startLine == start.row + 1 &&
            symbol.startColumn == start.column + 1 &&
            symbol.endLine == end.row + 1 &&
            symbol.endColumn == end.column + 1)
        {
            return &symbol;
        }
    }
    return nullptr;
}

std::uint32_t countGoArguments(TSNode arguments)
{
    if (ts_node_is_null(arguments))
        return 0;
    return ts_node_named_child_count(arguments);
}

void extractGoCallSites(
    TSNode node,
    const std::string &source,
    const std::string &callerId = "")
{
    std::string currentCaller = callerId;
    if (isGoNodeType(node, "function_declaration") ||
        isGoNodeType(node, "method_declaration"))
    {
        const Symbol *function = findGoFunctionSymbol(node);
        if (function)
            currentCaller = function->id;

        const TSNode body = goField(node, "body");
        if (!ts_node_is_null(body))
            extractGoCallSites(body, source, currentCaller);
        return;
    }

    if (isGoNodeType(node, "call_expression") &&
        !currentCaller.empty())
    {
        const TSNode function = goField(node, "function");
        const TSNode arguments = goField(node, "arguments");
        CallSite callSite;
        callSite.callerSymbolId = currentCaller;
        callSite.calleeExpression = nodeText(function, source);
        callSite.argumentCount = countGoArguments(arguments);
        const TSPoint start = ts_node_start_point(node);
        callSite.line = start.row + 1;
        callSite.column = start.column + 1;
        callSite.id = generateStableId(
            "CALLSITE|" + callSite.callerSymbolId + "|" +
            callSite.calleeExpression + "|" +
            std::to_string(callSite.line) + "|" +
            std::to_string(callSite.column));
        extractedCallSites.push_back(std::move(callSite));
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        extractGoCallSites(
            ts_node_named_child(node, i),
            source,
            currentCaller);
    }
}

struct CSharpContext
{
    std::vector<std::string> scopes;
};

TSNode csharpField(TSNode node, const char *field)
{
    return ts_node_child_by_field_name(
        node,
        field,
        static_cast<uint32_t>(std::strlen(field)));
}

bool isCSharpNodeType(TSNode node, const char *type)
{
    return !ts_node_is_null(node) &&
           std::strcmp(ts_node_type(node), type) == 0;
}

std::string csharpNamespaceName(TSNode root, const std::string &source)
{
    std::string namespaceName;
    const std::uint32_t childCount = ts_node_named_child_count(root);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        const TSNode child = ts_node_named_child(root, i);
        if (isCSharpNodeType(child, "namespace_declaration") ||
            isCSharpNodeType(child, "file_scoped_namespace_declaration"))
        {
            const TSNode name = csharpField(child, "name");
            namespaceName = nodeText(name, source);
            if (namespaceName.empty())
            {
                const std::uint32_t nameCount =
                    ts_node_named_child_count(child);
                for (std::uint32_t j = 0; j < nameCount; ++j)
                {
                    const TSNode candidate =
                        ts_node_named_child(child, j);
                    const char *candidateType =
                        ts_node_type(candidate);
                    if (std::strcmp(candidateType, "identifier") == 0 ||
                        std::strcmp(candidateType, "qualified_name") == 0 ||
                        std::strcmp(candidateType, "alias_qualified_name") == 0)
                    {
                        namespaceName = nodeText(candidate, source);
                        break;
                    }
                }
            }
            break;
        }
    }
    return namespaceName;
}

std::string csharpQualifiedName(
    const CSharpContext &context,
    const std::string &name)
{
    std::string result;
    for (const std::string &scope : context.scopes)
    {
        if (!result.empty())
            result += ".";
        result += scope;
    }
    if (!result.empty())
        result += ".";
    return result + name;
}

std::string printCSharpSymbol(
    const std::string &kind,
    const std::string &name,
    TSNode node,
    const CSharpContext &context,
    const std::string &signature = "",
    bool isDefinition = false,
    const std::string &matchingSignature = "")
{
    if (name.empty())
        return "";

    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    Symbol symbol;
    symbol.kind = kind;
    symbol.name = name;
    symbol.qualifiedName = csharpQualifiedName(context, name);
    symbol.signature = signature;
    symbol.access = "global";
    symbol.matchingSignature = matchingSignature;
    symbol.isDefinition = isDefinition;
    symbol.startLine = start.row + 1;
    symbol.startColumn = start.column + 1;
    symbol.endLine = end.row + 1;
    symbol.endColumn = end.column + 1;
    symbol.id = generateSymbolId(symbol);
    const std::string id = symbol.id;
    extractedSymbols.push_back(std::move(symbol));
    return id;
}

void extractCSharpImports(TSNode node, const std::string &source)
{
    if (isCSharpNodeType(node, "using_directive"))
    {
        const TSNode name = csharpField(node, "name");
        std::string path =
            !ts_node_is_null(name)
                ? nodeText(name, source)
                : nodeText(node, source);
        path = trim(path);
        if (path.compare(0, 5, "using") == 0)
            path = trim(path.substr(5));
        if (!path.empty() && path.back() == ';')
            path.pop_back();
        path = trim(path);

        if (!path.empty())
        {
            for (char &ch : path)
            {
                if (ch == '.')
                    ch = '/';
            }
            IncludeDependency dependency;
            dependency.path = path;
            dependency.style = "module";
            dependency.line = ts_node_start_point(node).row + 1;
            dependency.id = generateStableId(
                currentSourceFile + "|USINGS|" + dependency.path);
            extractedIncludes.push_back(std::move(dependency));
        }
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractCSharpImports(ts_node_named_child(node, i), source);
}

void collectCSharpNames(
    TSNode node,
    const std::string &source,
    std::vector<std::string> &names)
{
    if (isCSharpNodeType(node, "identifier"))
    {
        names.push_back(nodeText(node, source));
        return;
    }
    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        collectCSharpNames(
            ts_node_named_child(node, i),
            source,
            names);
}

void extractCSharpSymbols(
    TSNode node,
    const std::string &source,
    CSharpContext context)
{
    const char *type = ts_node_type(node);

    if (isCSharpNodeType(node, "namespace_declaration") ||
        isCSharpNodeType(node, "file_scoped_namespace_declaration"))
    {
        std::string namespaceName =
            nodeText(csharpField(node, "name"), source);
        if (namespaceName.empty())
        {
            const std::uint32_t childCount =
                ts_node_named_child_count(node);
            for (std::uint32_t i = 0; i < childCount; ++i)
            {
                const TSNode child = ts_node_named_child(node, i);
                const char *childType = ts_node_type(child);
                if (std::strcmp(childType, "identifier") == 0 ||
                    std::strcmp(childType, "qualified_name") == 0 ||
                    std::strcmp(childType, "alias_qualified_name") == 0)
                {
                    namespaceName = nodeText(child, source);
                    break;
                }
            }
        }
        if (!namespaceName.empty())
        {
            if (context.scopes.empty() ||
                context.scopes.back() != namespaceName)
                context.scopes.push_back(namespaceName);
        }
        const TSNode body = csharpField(node, "body");
        if (!ts_node_is_null(body))
            extractCSharpSymbols(body, source, context);
        else
        {
            const std::uint32_t childCount =
                ts_node_named_child_count(node);
            for (std::uint32_t i = 0; i < childCount; ++i)
                extractCSharpSymbols(
                    ts_node_named_child(node, i),
                    source,
                    context);
        }
        return;
    }

    if (isCSharpNodeType(node, "class_declaration") ||
        isCSharpNodeType(node, "struct_declaration") ||
        isCSharpNodeType(node, "interface_declaration") ||
        isCSharpNodeType(node, "record_declaration"))
    {
        const std::string name =
            nodeText(csharpField(node, "name"), source);
        const std::string kind =
            isCSharpNodeType(node, "interface_declaration")
                ? "INTERFACE"
                : isCSharpNodeType(node, "struct_declaration")
                      ? "STRUCT"
                      : "CLASS";
        printCSharpSymbol(
            kind,
            name,
            node,
            context,
            nodeText(csharpField(node, "type_parameters"), source),
            true);
        if (!name.empty())
        {
            context.scopes.push_back(name);
            const TSNode body = csharpField(node, "body");
            extractCSharpSymbols(body, source, context);
        }
        return;
    }

    if (isCSharpNodeType(node, "enum_declaration"))
    {
        const std::string name =
            nodeText(csharpField(node, "name"), source);
        printCSharpSymbol(
            "ENUM",
            name,
            node,
            context,
            "",
            true);
        if (!name.empty())
        {
            context.scopes.push_back(name);
            const TSNode body = csharpField(node, "body");
            const std::uint32_t memberCount =
                ts_node_named_child_count(body);
            for (std::uint32_t i = 0; i < memberCount; ++i)
            {
                const TSNode member =
                    ts_node_named_child(body, i);
                if (isCSharpNodeType(member, "enum_member_declaration"))
                {
                    printCSharpSymbol(
                        "ENUMERATOR",
                        nodeText(csharpField(member, "name"), source),
                        member,
                        context,
                        "",
                        true);
                }
            }
        }
        return;
    }

    if (isCSharpNodeType(node, "constructor_declaration"))
    {
        const std::string name =
            nodeText(csharpField(node, "name"), source);
        const std::string parameters =
            nodeText(csharpField(node, "parameters"), source);
        printCSharpSymbol(
            "CONSTRUCTOR",
            name,
            node,
            context,
            parameters,
            true,
            parameters);
        return;
    }

    if (isCSharpNodeType(node, "method_declaration"))
    {
        const std::string name =
            nodeText(csharpField(node, "name"), source);
        const std::string parameters =
            nodeText(csharpField(node, "parameters"), source);
        std::string signature =
            nodeText(csharpField(node, "type_parameters"), source) +
            parameters;
        const TSNode returns = csharpField(node, "returns");
        if (!ts_node_is_null(returns))
            signature += " -> " + nodeText(returns, source);
        printCSharpSymbol(
            "METHOD",
            name,
            node,
            context,
            signature,
            true,
            parameters);
        return;
    }

    if (isCSharpNodeType(node, "property_declaration"))
    {
        printCSharpSymbol(
            "PROPERTY",
            nodeText(csharpField(node, "name"), source),
            node,
            context,
            nodeText(csharpField(node, "type"), source),
            true);
        return;
    }

    if (isCSharpNodeType(node, "field_declaration"))
    {
        TSNode declaration;
        const std::uint32_t childCount = ts_node_named_child_count(node);
        for (std::uint32_t i = 0; i < childCount; ++i)
        {
            TSNode child = ts_node_named_child(node, i);
            if (isCSharpNodeType(child, "variable_declaration"))
            {
                declaration = child;
                break;
            }
        }
        if (!ts_node_is_null(declaration))
        {
            const std::string fieldType =
                nodeText(csharpField(declaration, "type"), source);
            const std::uint32_t declaratorCount =
                ts_node_named_child_count(declaration);
            for (std::uint32_t i = 0; i < declaratorCount; ++i)
            {
                TSNode declarator =
                    ts_node_named_child(declaration, i);
                if (!isCSharpNodeType(declarator, "variable_declarator"))
                    continue;
                const std::string name =
                    nodeText(csharpField(declarator, "name"), source);
                printCSharpSymbol(
                    "FIELD",
                    name,
                    node,
                    context,
                    fieldType,
                    true);
            }
        }
        return;
    }

    if (isCSharpNodeType(node, "delegate_declaration"))
    {
        printCSharpSymbol(
            "TYPE_ALIAS",
            nodeText(csharpField(node, "name"), source),
            node,
            context,
            nodeText(csharpField(node, "parameters"), source),
            true);
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractCSharpSymbols(
            ts_node_named_child(node, i),
            source,
            context);
}

const Symbol *findCSharpFunctionSymbol(TSNode node)
{
    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    for (const Symbol &symbol : extractedSymbols)
    {
        if (symbol.isDefinition &&
            (symbol.kind == "METHOD" || symbol.kind == "CONSTRUCTOR") &&
            symbol.startLine == start.row + 1 &&
            symbol.startColumn == start.column + 1 &&
            symbol.endLine == end.row + 1 &&
            symbol.endColumn == end.column + 1)
            return &symbol;
    }
    return nullptr;
}

void extractCSharpCallSites(
    TSNode node,
    const std::string &source,
    const std::string &callerId = "")
{
    std::string currentCaller = callerId;
    if (isCSharpNodeType(node, "method_declaration") ||
        isCSharpNodeType(node, "constructor_declaration"))
    {
        const Symbol *function = findCSharpFunctionSymbol(node);
        if (function)
            currentCaller = function->id;
    }

    if (isCSharpNodeType(node, "invocation_expression") &&
        !currentCaller.empty())
    {
        CallSite callSite;
        callSite.callerSymbolId = currentCaller;
        callSite.calleeExpression =
            nodeText(csharpField(node, "function"), source);
        const TSNode arguments = csharpField(node, "arguments");
        callSite.argumentCount =
            ts_node_is_null(arguments)
                ? 0
                : ts_node_named_child_count(arguments);
        const TSPoint start = ts_node_start_point(node);
        callSite.line = start.row + 1;
        callSite.column = start.column + 1;
        callSite.id = generateStableId(
            "CALLSITE|" + callSite.callerSymbolId + "|" +
            callSite.calleeExpression + "|" +
            std::to_string(callSite.line) + "|" +
            std::to_string(callSite.column));
        extractedCallSites.push_back(std::move(callSite));
    }
    else if (isCSharpNodeType(node, "object_creation_expression") &&
             !currentCaller.empty())
    {
        CallSite callSite;
        callSite.callerSymbolId = currentCaller;
        callSite.calleeExpression =
            "new " + nodeText(csharpField(node, "type"), source);
        const TSNode arguments = csharpField(node, "arguments");
        callSite.argumentCount =
            ts_node_is_null(arguments)
                ? 0
                : ts_node_named_child_count(arguments);
        const TSPoint start = ts_node_start_point(node);
        callSite.line = start.row + 1;
        callSite.column = start.column + 1;
        callSite.id = generateStableId(
            "CALLSITE|" + callSite.callerSymbolId + "|" +
            callSite.calleeExpression + "|" +
            std::to_string(callSite.line) + "|" +
            std::to_string(callSite.column));
        extractedCallSites.push_back(std::move(callSite));
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        extractCSharpCallSites(
            ts_node_named_child(node, i),
            source,
            currentCaller);
    }
}

struct RustContext
{
    std::vector<std::string> scopes;
};

TSNode rustField(TSNode node, const char *field)
{
    return ts_node_child_by_field_name(
        node,
        field,
        static_cast<uint32_t>(std::strlen(field)));
}

bool isRustNodeType(TSNode node, const char *type)
{
    return !ts_node_is_null(node) &&
           std::strcmp(ts_node_type(node), type) == 0;
}

std::string rustQualifiedName(
    const RustContext &context,
    const std::string &name)
{
    std::string result;
    for (const std::string &scope : context.scopes)
    {
        if (!result.empty())
            result += ".";
        result += scope;
    }
    if (!result.empty())
        result += ".";
    return result + name;
}

void printRustSymbol(
    const std::string &kind,
    const std::string &name,
    TSNode node,
    const RustContext &context,
    const std::string &signature = "",
    bool isDefinition = false,
    const std::string &matchingSignature = "")
{
    if (name.empty())
        return;

    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    Symbol symbol;
    symbol.kind = kind;
    symbol.name = name;
    symbol.qualifiedName = rustQualifiedName(context, name);
    symbol.signature = signature;
    symbol.access = "global";
    symbol.matchingSignature = matchingSignature;
    symbol.isDefinition = isDefinition;
    symbol.startLine = start.row + 1;
    symbol.startColumn = start.column + 1;
    symbol.endLine = end.row + 1;
    symbol.endColumn = end.column + 1;
    symbol.id = generateSymbolId(symbol);
    extractedSymbols.push_back(std::move(symbol));
}

void extractRustImports(TSNode node, const std::string &source)
{
    if (isRustNodeType(node, "mod_item"))
    {
        const std::string name =
            nodeText(rustField(node, "name"), source);
        if (!name.empty())
        {
            IncludeDependency dependency;
            dependency.path = name;
            dependency.style = "module";
            dependency.line = ts_node_start_point(node).row + 1;
            dependency.id = generateStableId(
                currentSourceFile + "|MOD|" + dependency.path);
            extractedIncludes.push_back(std::move(dependency));
        }
    }
    if (isRustNodeType(node, "use_declaration"))
    {
        std::string path =
            nodeText(rustField(node, "argument"), source);
        path = trim(path);
        if (!path.empty())
        {
            if (path.back() == ';')
                path.pop_back();
            path = trim(path);
            IncludeDependency dependency;
            dependency.path = path;
            dependency.style = "module";
            dependency.line = ts_node_start_point(node).row + 1;
            dependency.id = generateStableId(
                currentSourceFile + "|USE|" + dependency.path);
            extractedIncludes.push_back(std::move(dependency));
        }
        return;
    }
    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractRustImports(ts_node_named_child(node, i), source);
}

void collectRustIdentifiers(
    TSNode node,
    const std::string &source,
    std::vector<std::string> &names)
{
    if (isRustNodeType(node, "identifier") ||
        isRustNodeType(node, "field_identifier"))
    {
        names.push_back(nodeText(node, source));
        return;
    }
    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        collectRustIdentifiers(
            ts_node_named_child(node, i),
            source,
            names);
}

void extractRustSymbols(
    TSNode node,
    const std::string &source,
    RustContext context)
{
    const char *type = ts_node_type(node);

    if (isRustNodeType(node, "mod_item"))
    {
        const std::string name =
            nodeText(rustField(node, "name"), source);
        if (!name.empty())
            context.scopes.push_back(name);
        const TSNode body = rustField(node, "body");
        if (!ts_node_is_null(body))
            extractRustSymbols(body, source, context);
        return;
    }

    if (isRustNodeType(node, "struct_item") ||
        isRustNodeType(node, "union_item"))
    {
        const std::string name =
            nodeText(rustField(node, "name"), source);
        printRustSymbol(
            isRustNodeType(node, "union_item") ? "UNION" : "STRUCT",
            name,
            node,
            context,
            nodeText(rustField(node, "type_parameters"), source),
            true);
        if (!name.empty())
        {
            context.scopes.push_back(name);
            const TSNode body = rustField(node, "body");
            const std::uint32_t childCount =
                ts_node_named_child_count(body);
            for (std::uint32_t i = 0; i < childCount; ++i)
            {
                const TSNode child =
                    ts_node_named_child(body, i);
                if (isRustNodeType(child, "field_declaration"))
                {
                    printRustSymbol(
                        "FIELD",
                        nodeText(rustField(child, "name"), source),
                        child,
                        context,
                        nodeText(rustField(child, "type"), source),
                        true);
                }
            }
        }
        return;
    }

    if (isRustNodeType(node, "enum_item"))
    {
        const std::string name =
            nodeText(rustField(node, "name"), source);
        printRustSymbol(
            "ENUM",
            name,
            node,
            context,
            nodeText(rustField(node, "type_parameters"), source),
            true);
        if (!name.empty())
        {
            context.scopes.push_back(name);
            const TSNode body = rustField(node, "body");
            const std::uint32_t childCount =
                ts_node_named_child_count(body);
            for (std::uint32_t i = 0; i < childCount; ++i)
            {
                const TSNode variant =
                    ts_node_named_child(body, i);
                if (isRustNodeType(variant, "enum_variant"))
                {
                    printRustSymbol(
                        "ENUMERATOR",
                        nodeText(rustField(variant, "name"), source),
                        variant,
                        context,
                        "",
                        true);
                }
            }
        }
        return;
    }

    if (isRustNodeType(node, "type_item"))
    {
        printRustSymbol(
            "TYPE_ALIAS",
            nodeText(rustField(node, "name"), source),
            node,
            context,
            nodeText(rustField(node, "type"), source),
            true);
        return;
    }

    if (isRustNodeType(node, "trait_item"))
    {
        const std::string name =
            nodeText(rustField(node, "name"), source);
        printRustSymbol(
            "INTERFACE",
            name,
            node,
            context,
            nodeText(rustField(node, "type_parameters"), source),
            true);
        if (!name.empty())
        {
            context.scopes.push_back(name);
            const TSNode body = rustField(node, "body");
            extractRustSymbols(body, source, context);
        }
        return;
    }

    if (isRustNodeType(node, "function_item") ||
        isRustNodeType(node, "function_signature_item"))
    {
        const std::string name =
            nodeText(rustField(node, "name"), source);
        const std::string parameters =
            nodeText(rustField(node, "parameters"), source);
        std::string signature =
            nodeText(rustField(node, "type_parameters"), source) +
            parameters;
        const TSNode returnType = rustField(node, "return_type");
        if (!ts_node_is_null(returnType))
            signature += " -> " + nodeText(returnType, source);
        printRustSymbol(
            "FUNCTION",
            name,
            node,
            context,
            signature,
            true,
            parameters);
        return;
    }

    if (isRustNodeType(node, "impl_item"))
    {
        const TSNode type = rustField(node, "type");
        const std::string implName = nodeText(type, source);
        if (!implName.empty())
            context.scopes.push_back(implName);
        const TSNode body = rustField(node, "body");
        if (!ts_node_is_null(body))
            extractRustSymbols(body, source, context);
        return;
    }

    if (isRustNodeType(node, "const_item") ||
        isRustNodeType(node, "static_item"))
    {
        std::vector<std::string> names;
        collectRustIdentifiers(rustField(node, "name"), source, names);
        for (const std::string &name : names)
        {
            printRustSymbol(
                isRustNodeType(node, "const_item")
                    ? "CONSTANT"
                    : "VARIABLE",
                name,
                node,
                context,
                nodeText(rustField(node, "type"), source),
                true);
        }
        return;
    }

    if (isRustNodeType(node, "let_declaration"))
    {
        std::vector<std::string> names;
        collectRustIdentifiers(rustField(node, "pattern"), source, names);
        for (const std::string &name : names)
        {
            printRustSymbol(
                "VARIABLE",
                name,
                node,
                context,
                nodeText(rustField(node, "type"), source),
                true);
        }
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractRustSymbols(
            ts_node_named_child(node, i),
            source,
            context);
}

const Symbol *findRustFunctionSymbol(TSNode node)
{
    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    for (const Symbol &symbol : extractedSymbols)
    {
        if (symbol.isDefinition &&
            symbol.kind == "FUNCTION" &&
            symbol.startLine == start.row + 1 &&
            symbol.startColumn == start.column + 1 &&
            symbol.endLine == end.row + 1 &&
            symbol.endColumn == end.column + 1)
            return &symbol;
    }
    return nullptr;
}

void extractRustCallSites(
    TSNode node,
    const std::string &source,
    const std::string &callerId = "")
{
    std::string currentCaller = callerId;
    if (isRustNodeType(node, "function_item"))
    {
        const Symbol *function = findRustFunctionSymbol(node);
        if (function)
            currentCaller = function->id;
        const TSNode body = rustField(node, "body");
        if (!ts_node_is_null(body))
            extractRustCallSites(body, source, currentCaller);
        return;
    }

    if (isRustNodeType(node, "call_expression") &&
        !currentCaller.empty())
    {
        const TSNode function = rustField(node, "function");
        const TSNode arguments = rustField(node, "arguments");
        CallSite callSite;
        callSite.callerSymbolId = currentCaller;
        callSite.calleeExpression = nodeText(function, source);
        callSite.argumentCount =
            ts_node_is_null(arguments)
                ? 0
                : ts_node_named_child_count(arguments);
        const TSPoint start = ts_node_start_point(node);
        callSite.line = start.row + 1;
        callSite.column = start.column + 1;
        callSite.id = generateStableId(
            "CALLSITE|" + callSite.callerSymbolId + "|" +
            callSite.calleeExpression + "|" +
            std::to_string(callSite.line) + "|" +
            std::to_string(callSite.column));
        extractedCallSites.push_back(std::move(callSite));
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractRustCallSites(
            ts_node_named_child(node, i),
            source,
            currentCaller);
}

struct RubyContext
{
    std::string scope;
    bool insideMethod = false;
};

TSNode rubyField(TSNode node, const char *field)
{
    return ts_node_child_by_field_name(
        node,
        field,
        static_cast<uint32_t>(std::strlen(field)));
}

bool isRubyNodeType(TSNode node, const char *type)
{
    return !ts_node_is_null(node) &&
           std::strcmp(ts_node_type(node), type) == 0;
}

std::string rubyQualifiedName(
    const RubyContext &context,
    const std::string &name)
{
    std::string normalized = trim(name);
    if (normalized.compare(0, 2, "::") == 0)
        normalized.erase(0, 2);
    if (context.scope.empty() ||
        normalized.find("::") != std::string::npos)
        return normalized;
    return context.scope + "::" + normalized;
}

void printRubySymbol(
    const std::string &kind,
    const std::string &name,
    TSNode node,
    const RubyContext &context,
    const std::string &signature = "",
    bool isDefinition = false)
{
    if (name.empty())
        return;

    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    Symbol symbol;
    symbol.kind = kind;
    symbol.name = name;
    symbol.qualifiedName = rubyQualifiedName(context, name);
    symbol.signature = signature;
    symbol.access = "global";
    symbol.matchingSignature = signature;
    symbol.isDefinition = isDefinition;
    symbol.startLine = start.row + 1;
    symbol.startColumn = start.column + 1;
    symbol.endLine = end.row + 1;
    symbol.endColumn = end.column + 1;
    symbol.id = generateSymbolId(symbol);

    const auto duplicate = std::find_if(
        extractedSymbols.begin(),
        extractedSymbols.end(),
        [&symbol](const Symbol &existing)
        {
            return existing.id == symbol.id;
        });
    if (duplicate == extractedSymbols.end())
        extractedSymbols.push_back(std::move(symbol));
}

std::string rubyStaticString(TSNode node, const std::string &source)
{
    if (!isRubyNodeType(node, "string") ||
        ts_node_named_child_count(node) != 1)
        return "";

    const std::string literal = trim(nodeText(node, source));
    if (literal.size() < 2 ||
        (literal.front() != '\'' && literal.front() != '"') ||
        literal.back() != literal.front())
        return "";

    const std::string value =
        literal.substr(1, literal.size() - 2);
    if (value.find("#{") != std::string::npos ||
        value.find('\\') != std::string::npos)
        return "";
    return value;
}

void addRubyDependency(
    TSNode node,
    const std::string &path,
    const std::string &style)
{
    if (path.empty())
        return;

    IncludeDependency dependency;
    dependency.path = path;
    dependency.style = style;
    dependency.line = ts_node_start_point(node).row + 1;
    dependency.id = generateStableId(
        currentSourceFile + "|RUBY_REQUIRE|" +
        dependency.style + "|" + dependency.path);

    const auto duplicate = std::find_if(
        extractedIncludes.begin(),
        extractedIncludes.end(),
        [&dependency](const IncludeDependency &existing)
        {
            return existing.id == dependency.id;
        });
    if (duplicate == extractedIncludes.end())
        extractedIncludes.push_back(std::move(dependency));
}

void extractRubyImports(TSNode node, const std::string &source)
{
    if (isRubyNodeType(node, "call"))
    {
        const std::string method =
            trim(nodeText(rubyField(node, "method"), source));
        if (method == "require" || method == "require_relative")
        {
            const TSNode arguments = rubyField(node, "arguments");
            if (ts_node_named_child_count(arguments) == 1)
            {
                const std::string path = rubyStaticString(
                    ts_node_named_child(arguments, 0),
                    source);
                addRubyDependency(
                    node,
                    path,
                    method == "require_relative" ? "relative" : "quoted");
            }
            return;
        }
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractRubyImports(ts_node_named_child(node, i), source);
}

void extractRubySymbols(
    TSNode node,
    const std::string &source,
    RubyContext context)
{
    const bool isClass = isRubyNodeType(node, "class");
    const bool isModule = isRubyNodeType(node, "module");
    if (isClass || isModule)
    {
        const std::string name =
            trim(nodeText(rubyField(node, "name"), source));
        const std::string signature =
            nodeText(rubyField(node, "superclass"), source);
        printRubySymbol(
            isClass ? "CLASS" : "NAMESPACE",
            name,
            node,
            context,
            signature,
            true);

        if (!name.empty())
        {
            context.scope = rubyQualifiedName(context, name);
            const TSNode body = rubyField(node, "body");
            if (!ts_node_is_null(body))
                extractRubySymbols(body, source, context);
        }
        return;
    }

    const bool isMethod = isRubyNodeType(node, "method");
    const bool isSingletonMethod =
        isRubyNodeType(node, "singleton_method");
    if (isMethod || isSingletonMethod)
    {
        const std::string name =
            trim(nodeText(rubyField(node, "name"), source));
        std::string signature =
            nodeText(rubyField(node, "parameters"), source);
        if (isSingletonMethod)
        {
            signature =
                "singleton " +
                nodeText(rubyField(node, "object"), source) +
                signature;
        }

        printRubySymbol(
            context.scope.empty() && !isSingletonMethod
                ? "FUNCTION"
                : "METHOD",
            name,
            node,
            context,
            signature,
            !ts_node_is_null(rubyField(node, "body")));
        const TSNode body = rubyField(node, "body");
        if (!ts_node_is_null(body))
        {
            context.insideMethod = true;
            extractRubySymbols(body, source, context);
        }
        return;
    }

    if (isRubyNodeType(node, "assignment"))
    {
        const TSNode left = rubyField(node, "left");
        const bool constant =
            !context.insideMethod && isRubyNodeType(left, "constant");
        const bool topLevelLocal =
            !context.insideMethod &&
            context.scope.empty() &&
            isRubyNodeType(left, "identifier");
        const bool instanceField =
            !context.scope.empty() &&
            isRubyNodeType(left, "instance_variable");
        const bool scopedClassVariable =
            !context.scope.empty() &&
            isRubyNodeType(left, "class_variable");
        const bool topLevelClassVariable =
            !context.insideMethod &&
            context.scope.empty() &&
            isRubyNodeType(left, "class_variable");
        if (constant || instanceField || scopedClassVariable ||
            topLevelClassVariable || topLevelLocal)
        {
            const std::string name = trim(nodeText(left, source));
            const std::string kind =
                constant ? "CONSTANT" :
                ((instanceField || scopedClassVariable) ? "FIELD" :
                 "VARIABLE");
            printRubySymbol(
                kind,
                name,
                node,
                context,
                "",
                true);
        }
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractRubySymbols(
            ts_node_named_child(node, i),
            source,
            context);
}

const Symbol *findRubyFunctionSymbol(TSNode node)
{
    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    for (const Symbol &symbol : extractedSymbols)
    {
        if (symbol.isDefinition &&
            (symbol.kind == "FUNCTION" || symbol.kind == "METHOD") &&
            symbol.startLine == start.row + 1 &&
            symbol.startColumn == start.column + 1 &&
            symbol.endLine == end.row + 1 &&
            symbol.endColumn == end.column + 1)
        {
            return &symbol;
        }
    }
    return nullptr;
}

void extractRubyCallSites(
    TSNode node,
    const std::string &source,
    const std::string &enclosingFunctionId = "")
{
    std::string callerId = enclosingFunctionId;
    if (isRubyNodeType(node, "method") ||
        isRubyNodeType(node, "singleton_method"))
    {
        const Symbol *function = findRubyFunctionSymbol(node);
        if (function)
            callerId = function->id;
        const TSNode body = rubyField(node, "body");
        if (!ts_node_is_null(body))
            extractRubyCallSites(body, source, callerId);
        return;
    }

    if (isRubyNodeType(node, "call") && !callerId.empty())
    {
        CallSite callSite;
        callSite.callerSymbolId = callerId;
        const std::string receiver =
            nodeText(rubyField(node, "receiver"), source);
        const std::string method =
            nodeText(rubyField(node, "method"), source);
        const std::string operatorText =
            nodeText(rubyField(node, "operator"), source);
        callSite.calleeExpression =
            receiver.empty()
                ? method
                : receiver + operatorText + method;

        const TSNode arguments = rubyField(node, "arguments");
        callSite.argumentCount =
            ts_node_is_null(arguments)
                ? 0
                : ts_node_named_child_count(arguments);
        const TSPoint start = ts_node_start_point(node);
        callSite.line = start.row + 1;
        callSite.column = start.column + 1;
        callSite.id = generateStableId(
            "CALLSITE|" + callSite.callerSymbolId + "|" +
            callSite.calleeExpression + "|" +
            std::to_string(callSite.line) + "|" +
            std::to_string(callSite.column));
        extractedCallSites.push_back(std::move(callSite));
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractRubyCallSites(
            ts_node_named_child(node, i),
            source,
            callerId);
}

struct PerlContext
{
    std::string packageName = "main";
    bool inClass = false;
    bool insideCallable = false;
};

TSNode perlField(TSNode node, const char *field)
{
    return ts_node_child_by_field_name(
        node,
        field,
        static_cast<uint32_t>(std::strlen(field)));
}

std::vector<TSNode> perlFields(TSNode node, const char *field)
{
    std::vector<TSNode> result;
    const std::uint32_t childCount = ts_node_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        const char *fieldName = ts_node_field_name_for_child(node, i);
        if (fieldName && std::strcmp(fieldName, field) == 0)
            result.push_back(ts_node_child(node, i));
    }
    return result;
}

bool isPerlNodeType(TSNode node, const char *type)
{
    return !ts_node_is_null(node) &&
           std::strcmp(ts_node_type(node), type) == 0;
}

TSNode perlBlock(TSNode node)
{
    TSNode block = perlField(node, "block");
    if (!ts_node_is_null(block))
        return block;

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        const TSNode child = ts_node_named_child(node, i);
        if (isPerlNodeType(child, "block"))
            return child;
    }

    return block;
}

std::string perlQualifiedName(
    const PerlContext &context,
    const std::string &name)
{
    if (context.packageName.empty() ||
        context.packageName == "main")
    {
        return name;
    }

    return context.packageName + "::" + name;
}

void printPerlSymbol(
    const std::string &kind,
    const std::string &name,
    TSNode node,
    const PerlContext &context,
    const std::string &signature = "",
    bool isDefinition = false)
{
    if (name.empty())
        return;

    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    Symbol symbol;
    symbol.kind = kind;
    symbol.name = name;
    symbol.qualifiedName = perlQualifiedName(context, name);
    symbol.signature = signature;
    symbol.access = "global";
    symbol.matchingSignature = signature;
    symbol.isDefinition = isDefinition;
    symbol.startLine = start.row + 1;
    symbol.startColumn = start.column + 1;
    symbol.endLine = end.row + 1;
    symbol.endColumn = end.column + 1;
    symbol.id = generateSymbolId(symbol);

    const auto duplicate = std::find_if(
        extractedSymbols.begin(),
        extractedSymbols.end(),
        [&symbol](const Symbol &existing)
        {
            return existing.id == symbol.id;
        });
    if (duplicate == extractedSymbols.end())
        extractedSymbols.push_back(std::move(symbol));
}

void addPerlDependency(
    TSNode node,
    const std::string &path,
    const std::string &style,
    const std::string &kind)
{
    if (path.empty())
        return;

    IncludeDependency dependency;
    dependency.path = path;
    dependency.style = style;
    dependency.line = ts_node_start_point(node).row + 1;
    dependency.id = generateStableId(
        currentSourceFile + "|" + kind + "|" + dependency.path);

    const auto duplicate = std::find_if(
        extractedIncludes.begin(),
        extractedIncludes.end(),
        [&dependency](const IncludeDependency &existing)
        {
            return existing.id == dependency.id;
        });
    if (duplicate == extractedIncludes.end())
        extractedIncludes.push_back(std::move(dependency));
}

void extractPerlImports(TSNode node, const std::string &source)
{
    if (isPerlNodeType(node, "use_statement"))
    {
        addPerlDependency(
            node,
            trim(nodeText(perlField(node, "module"), source)),
            "module",
            "USE");
        return;
    }

    if (isPerlNodeType(node, "require_expression"))
    {
        const std::uint32_t childCount =
            ts_node_named_child_count(node);
        if (childCount == 1)
        {
            std::string path = trim(
                nodeText(ts_node_named_child(node, 0), source));
            if (path.size() >= 2 &&
                ((path.front() == '\'' && path.back() == '\'') ||
                 (path.front() == '"' && path.back() == '"')))
            {
                path = path.substr(1, path.size() - 2);
                addPerlDependency(node, path, "quoted", "REQUIRE");
            }
        }
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractPerlImports(ts_node_named_child(node, i), source);
}

void emitPerlPackage(TSNode node, const std::string &source)
{
    const std::string packageName =
        trim(nodeText(perlField(node, "name"), source));
    if (!packageName.empty())
    {
        printPerlSymbol(
            "PACKAGE",
            packageName,
            node,
            PerlContext{""},
            "",
            true);
    }
}

void collectPerlVariableNames(
    TSNode node,
    const std::string &source,
    std::vector<std::string> &names)
{
    if (isPerlNodeType(node, "scalar") ||
        isPerlNodeType(node, "array") ||
        isPerlNodeType(node, "hash") ||
        isPerlNodeType(node, "refalias_variable"))
    {
        const std::string name = trim(nodeText(node, source));
        if (!name.empty())
            names.push_back(name);
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        collectPerlVariableNames(
            ts_node_named_child(node, i),
            source,
            names);
}

std::string perlDeclarationSignature(TSNode node, const std::string &source)
{
    std::string signature;
    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        const TSNode child = ts_node_named_child(node, i);
        if (isPerlNodeType(child, "prototype") ||
            isPerlNodeType(child, "signature"))
        {
            if (!signature.empty())
                signature += " ";
            signature += nodeText(child, source);
        }
    }
    return signature;
}

void extractPerlSymbols(
    TSNode node,
    const std::string &source,
    PerlContext context)
{
    if (isPerlNodeType(node, "package_statement"))
    {
        emitPerlPackage(node, source);
        const std::string packageName =
            trim(nodeText(perlField(node, "name"), source));
        const TSNode body = perlBlock(node);
        if (!packageName.empty() && !ts_node_is_null(body))
        {
            context.packageName = packageName;
            context.inClass = false;
            context.insideCallable = false;
            extractPerlSymbols(body, source, context);
        }
        return;
    }

    if (isPerlNodeType(node, "class_statement") ||
        isPerlNodeType(node, "role_statement"))
    {
        const std::string name =
            trim(nodeText(perlField(node, "name"), source));
        const bool isRole = isPerlNodeType(node, "role_statement");
        printPerlSymbol(
            isRole ? "TRAIT" : "CLASS",
            name,
            node,
            context,
            nodeText(perlField(node, "version"), source),
            true);

        const TSNode body = perlBlock(node);
        if (!name.empty() && !ts_node_is_null(body))
        {
            context.packageName = perlQualifiedName(context, name);
            context.inClass = true;
            context.insideCallable = false;
            extractPerlSymbols(body, source, context);
        }
        return;
    }

    const bool isSubroutine =
        isPerlNodeType(node, "subroutine_declaration_statement");
    const bool isMethod =
        isPerlNodeType(node, "method_declaration_statement");
    if (isSubroutine || isMethod)
    {
        const std::string name =
            trim(nodeText(perlField(node, "name"), source));
        const TSNode body = perlField(node, "body");
        printPerlSymbol(
            (isMethod || context.inClass) ? "METHOD" : "FUNCTION",
            name,
            node,
            context,
            perlDeclarationSignature(node, source),
            !ts_node_is_null(body));
        if (!ts_node_is_null(body))
        {
            context.insideCallable = true;
            extractPerlSymbols(body, source, context);
        }
        return;
    }

    if (isPerlNodeType(node, "variable_declaration") &&
        !context.insideCallable)
    {
        std::vector<std::string> names;
        for (const TSNode variable : perlFields(node, "variable"))
            collectPerlVariableNames(variable, source, names);
        for (const TSNode variable : perlFields(node, "variables"))
            collectPerlVariableNames(variable, source, names);

        const std::string kind =
            context.inClass ? "FIELD" : "VARIABLE";
        const std::string signature =
            nodeText(perlField(node, "type"), source);
        for (const std::string &name : names)
        {
            printPerlSymbol(
                kind,
                name,
                node,
                context,
                signature,
                true);
        }
        return;
    }

    PerlContext childContext = context;
    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        const TSNode child = ts_node_named_child(node, i);
        if (isPerlNodeType(child, "package_statement") &&
            ts_node_is_null(perlBlock(child)))
        {
            emitPerlPackage(child, source);
            const std::string packageName =
                trim(nodeText(perlField(child, "name"), source));
            if (!packageName.empty())
            {
                childContext.packageName = packageName;
                childContext.inClass = false;
                childContext.insideCallable = false;
            }
            continue;
        }

        extractPerlSymbols(child, source, childContext);
    }
}

const Symbol *findPerlFunctionSymbol(TSNode node)
{
    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    for (const Symbol &symbol : extractedSymbols)
    {
        if (symbol.isDefinition &&
            (symbol.kind == "FUNCTION" || symbol.kind == "METHOD") &&
            symbol.startLine == start.row + 1 &&
            symbol.startColumn == start.column + 1 &&
            symbol.endLine == end.row + 1 &&
            symbol.endColumn == end.column + 1)
        {
            return &symbol;
        }
    }
    return nullptr;
}

void extractPerlCallSites(
    TSNode node,
    const std::string &source,
    const std::string &enclosingFunctionId = "")
{
    std::string callerId = enclosingFunctionId;
    if (isPerlNodeType(node, "subroutine_declaration_statement") ||
        isPerlNodeType(node, "method_declaration_statement"))
    {
        const Symbol *function = findPerlFunctionSymbol(node);
        if (function)
            callerId = function->id;
        const TSNode body = perlField(node, "body");
        if (!ts_node_is_null(body))
            extractPerlCallSites(body, source, callerId);
        return;
    }

    const bool isFunctionCall =
        isPerlNodeType(node, "function_call_expression") ||
        isPerlNodeType(node, "ambiguous_function_call_expression");
    const bool isMethodCall =
        isPerlNodeType(node, "method_call_expression");
    if ((isFunctionCall || isMethodCall) && !callerId.empty())
    {
        CallSite callSite;
        callSite.callerSymbolId = callerId;
        if (isMethodCall)
        {
            callSite.calleeExpression =
                nodeText(perlField(node, "invocant"), source) + "->" +
                nodeText(perlField(node, "method"), source);
        }
        else
        {
            callSite.calleeExpression =
                nodeText(perlField(node, "function"), source);
        }

        const std::uint32_t childCount = ts_node_child_count(node);
        for (std::uint32_t i = 0; i < childCount; ++i)
        {
            const char *fieldName =
                ts_node_field_name_for_child(node, i);
            if (fieldName && std::strcmp(fieldName, "arguments") == 0)
                ++callSite.argumentCount;
        }

        const TSPoint start = ts_node_start_point(node);
        callSite.line = start.row + 1;
        callSite.column = start.column + 1;
        callSite.id = generateStableId(
            "CALLSITE|" + callSite.callerSymbolId + "|" +
            callSite.calleeExpression + "|" +
            std::to_string(callSite.line) + "|" +
            std::to_string(callSite.column));
        extractedCallSites.push_back(std::move(callSite));
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractPerlCallSites(
            ts_node_named_child(node, i),
            source,
            callerId);
}

struct ScriptContext
{
    std::string scope;
    bool insideCallable = false;
};

TSNode scriptField(TSNode node, const char *field)
{
    return ts_node_child_by_field_name(
        node,
        field,
        static_cast<uint32_t>(std::strlen(field)));
}

std::vector<TSNode> scriptFields(TSNode node, const char *field)
{
    std::vector<TSNode> result;
    const std::uint32_t childCount = ts_node_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        const char *fieldName = ts_node_field_name_for_child(node, i);
        if (fieldName && std::strcmp(fieldName, field) == 0)
            result.push_back(ts_node_child(node, i));
    }
    return result;
}

bool isScriptNodeType(TSNode node, const char *type)
{
    return !ts_node_is_null(node) &&
           std::strcmp(ts_node_type(node), type) == 0;
}

TSNode firstScriptNodeOfType(TSNode node, const char *type)
{
    if (isScriptNodeType(node, type))
        return node;

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        const TSNode found = firstScriptNodeOfType(
            ts_node_named_child(node, i),
            type);
        if (!ts_node_is_null(found))
            return found;
    }
    return TSNode{};
}

void printScriptSymbol(
    const std::string &kind,
    const std::string &name,
    const std::string &qualifiedName,
    TSNode node,
    const std::string &signature = "",
    bool isDefinition = false)
{
    if (name.empty() || qualifiedName.empty())
        return;

    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    Symbol symbol;
    symbol.kind = kind;
    symbol.name = name;
    symbol.qualifiedName = qualifiedName;
    symbol.signature = signature;
    symbol.access = "global";
    symbol.matchingSignature = signature;
    symbol.isDefinition = isDefinition;
    symbol.startLine = start.row + 1;
    symbol.startColumn = start.column + 1;
    symbol.endLine = end.row + 1;
    symbol.endColumn = end.column + 1;
    symbol.id = generateSymbolId(symbol);

    const auto duplicate = std::find_if(
        extractedSymbols.begin(),
        extractedSymbols.end(),
        [&symbol](const Symbol &existing)
        {
            return existing.id == symbol.id;
        });
    if (duplicate == extractedSymbols.end())
        extractedSymbols.push_back(std::move(symbol));
}

void addScriptDependency(
    TSNode node,
    const std::string &path,
    const std::string &style,
    const std::string &language)
{
    if (path.empty())
        return;

    IncludeDependency dependency;
    dependency.path = path;
    dependency.style = style;
    dependency.line = ts_node_start_point(node).row + 1;
    dependency.id = generateStableId(
        currentSourceFile + "|" + language + "_SOURCE|" +
        dependency.style + "|" + dependency.path);

    const auto duplicate = std::find_if(
        extractedIncludes.begin(),
        extractedIncludes.end(),
        [&dependency](const IncludeDependency &existing)
        {
            return existing.id == dependency.id;
        });
    if (duplicate == extractedIncludes.end())
        extractedIncludes.push_back(std::move(dependency));
}

std::string staticScriptPath(const std::string &token)
{
    std::string value = trim(token);
    if (value.empty())
        return "";

    if (value.front() == '\'' || value.front() == '"')
    {
        if (value.size() < 2 || value.back() != value.front())
            return "";
        value = value.substr(1, value.size() - 2);
    }
    else if (value.find_first_of(" \t\r\n\"'") != std::string::npos)
    {
        return "";
    }

    if (value.empty() ||
        value.find_first_of("$`*?") != std::string::npos)
        return "";

    for (char &ch : value)
    {
        if (ch == '\\')
            ch = '/';
    }
    return value;
}

std::string scriptDependencyStyle(const std::string &path)
{
    return !path.empty() && path.front() == '.' ? "relative" : "quoted";
}

void extractShellImports(TSNode node, const std::string &source)
{
    if (isScriptNodeType(node, "command"))
    {
        const std::string command =
            trim(nodeText(scriptField(node, "name"), source));
        if (command == "source" || command == ".")
        {
            const std::vector<TSNode> arguments =
                scriptFields(node, "argument");
            if (!arguments.empty())
            {
                const std::string path =
                    staticScriptPath(nodeText(arguments.front(), source));
                if (!path.empty())
                {
                    addScriptDependency(
                        node,
                        path,
                        scriptDependencyStyle(path),
                        "SHELL");
                }
            }
        }
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractShellImports(ts_node_named_child(node, i), source);
}

void extractShellSymbols(
    TSNode node,
    const std::string &source,
    ScriptContext context)
{
    if (isScriptNodeType(node, "function_definition"))
    {
        const std::string name =
            trim(nodeText(scriptField(node, "name"), source));
        printScriptSymbol("FUNCTION", name, name, node, "", true);
        context.scope = name;
        context.insideCallable = true;
        const TSNode body = scriptField(node, "body");
        if (!ts_node_is_null(body))
            extractShellSymbols(body, source, context);
        return;
    }

    if (isScriptNodeType(node, "variable_assignment"))
    {
        const std::string name =
            trim(nodeText(scriptField(node, "name"), source));
        const std::string qualifiedName =
            context.scope.empty() ? name : context.scope + "::" + name;
        printScriptSymbol(
            "VARIABLE",
            name,
            qualifiedName,
            node,
            "",
            true);
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractShellSymbols(
            ts_node_named_child(node, i),
            source,
            context);
}

const Symbol *findShellFunctionSymbol(TSNode node)
{
    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    for (const Symbol &symbol : extractedSymbols)
    {
        if (symbol.kind == "FUNCTION" &&
            symbol.startLine == start.row + 1 &&
            symbol.startColumn == start.column + 1 &&
            symbol.endLine == end.row + 1 &&
            symbol.endColumn == end.column + 1)
            return &symbol;
    }
    return nullptr;
}

void extractShellCallSites(
    TSNode node,
    const std::string &source,
    const std::string &enclosingFunctionId = "")
{
    std::string callerId = enclosingFunctionId;
    if (isScriptNodeType(node, "function_definition"))
    {
        const Symbol *function = findShellFunctionSymbol(node);
        if (function)
            callerId = function->id;
        const TSNode body = scriptField(node, "body");
        if (!ts_node_is_null(body))
            extractShellCallSites(body, source, callerId);
        return;
    }

    if (isScriptNodeType(node, "command") && !callerId.empty())
    {
        CallSite callSite;
        callSite.callerSymbolId = callerId;
        callSite.calleeExpression =
            trim(nodeText(scriptField(node, "name"), source));
        callSite.argumentCount =
            static_cast<std::uint32_t>(
                scriptFields(node, "argument").size());
        const TSPoint start = ts_node_start_point(node);
        callSite.line = start.row + 1;
        callSite.column = start.column + 1;
        callSite.id = generateStableId(
            "CALLSITE|" + callerId + "|" +
            callSite.calleeExpression + "|" +
            std::to_string(callSite.line) + "|" +
            std::to_string(callSite.column));
        extractedCallSites.push_back(std::move(callSite));
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractShellCallSites(
            ts_node_named_child(node, i),
            source,
            callerId);
}

std::string firstPowerShellStaticPath(
    TSNode node,
    const std::string &source)
{
    if (isScriptNodeType(node, "command_parameter"))
        return "";

    const std::string path = staticScriptPath(nodeText(node, source));
    if (!path.empty() &&
        path.front() != '-' &&
        (isScriptNodeType(node, "generic_token") ||
         isScriptNodeType(node, "string_literal")))
        return path;

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        const std::string found = firstPowerShellStaticPath(
            ts_node_named_child(node, i),
            source);
        if (!found.empty())
            return found;
    }
    return "";
}

void extractPowerShellImports(TSNode node, const std::string &source)
{
    if (isScriptNodeType(node, "command"))
    {
        std::string command =
            trim(nodeText(scriptField(node, "command_name"), source));
        for (char &ch : command)
            ch = static_cast<char>(
                std::tolower(static_cast<unsigned char>(ch)));

        if (command == "import-module")
        {
            const std::string path = firstPowerShellStaticPath(
                scriptField(node, "command_elements"),
                source);
            if (!path.empty())
            {
                addScriptDependency(
                    node,
                    path,
                    scriptDependencyStyle(path),
                    "POWERSHELL");
            }
        }
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractPowerShellImports(ts_node_named_child(node, i), source);
}

void extractPowerShellSymbols(
    TSNode node,
    const std::string &source,
    ScriptContext context)
{
    if (isScriptNodeType(node, "class_statement"))
    {
        const std::string name = trim(nodeText(
            firstScriptNodeOfType(node, "simple_name"),
            source));
        const std::string qualifiedName =
            context.scope.empty() ? name : context.scope + "::" + name;
        printScriptSymbol(
            "CLASS",
            name,
            qualifiedName,
            node,
            "",
            true);
        if (!name.empty())
            context.scope = qualifiedName;

        const std::uint32_t childCount = ts_node_named_child_count(node);
        for (std::uint32_t i = 0; i < childCount; ++i)
            extractPowerShellSymbols(
                ts_node_named_child(node, i),
                source,
                context);
        return;
    }

    if (isScriptNodeType(node, "function_statement"))
    {
        const std::string name = trim(nodeText(
            firstScriptNodeOfType(node, "function_name"),
            source));
        const TSNode parameters =
            firstScriptNodeOfType(node, "function_parameter_declaration");
        const TSNode body =
            firstScriptNodeOfType(node, "script_block");
        const std::string qualifiedName =
            context.scope.empty() ? name : context.scope + "::" + name;
        printScriptSymbol(
            context.scope.empty() ? "FUNCTION" : "METHOD",
            name,
            qualifiedName,
            node,
            nodeText(parameters, source),
            !ts_node_is_null(body));
        if (!ts_node_is_null(body))
        {
            context.insideCallable = true;
            extractPowerShellSymbols(body, source, context);
        }
        return;
    }

    if (isScriptNodeType(node, "class_method_definition"))
    {
        const std::string name = trim(nodeText(
            firstScriptNodeOfType(node, "simple_name"),
            source));
        const TSNode parameters =
            firstScriptNodeOfType(node, "class_method_parameter_list");
        const TSNode body =
            firstScriptNodeOfType(node, "script_block");
        const std::string qualifiedName =
            context.scope.empty() ? name : context.scope + "::" + name;
        printScriptSymbol(
            "METHOD",
            name,
            qualifiedName,
            node,
            nodeText(parameters, source),
            !ts_node_is_null(body));
        if (!ts_node_is_null(body))
        {
            context.insideCallable = true;
            extractPowerShellSymbols(body, source, context);
        }
        return;
    }

    if (isScriptNodeType(node, "class_property_definition"))
    {
        const std::string name = trim(nodeText(
            firstScriptNodeOfType(node, "variable"),
            source));
        const std::string qualifiedName =
            context.scope.empty() ? name : context.scope + "::" + name;
        printScriptSymbol(
            "FIELD",
            name,
            qualifiedName,
            node,
            "",
            true);
        return;
    }

    if (isScriptNodeType(node, "assignment_expression") &&
        !context.insideCallable)
    {
        const std::string name = trim(nodeText(
            firstScriptNodeOfType(node, "variable"),
            source));
        const std::string qualifiedName =
            context.scope.empty() ? name : context.scope + "::" + name;
        printScriptSymbol(
            "VARIABLE",
            name,
            qualifiedName,
            node,
            "",
            true);
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractPowerShellSymbols(
            ts_node_named_child(node, i),
            source,
            context);
}

const Symbol *findPowerShellFunctionSymbol(TSNode node)
{
    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    for (const Symbol &symbol : extractedSymbols)
    {
        if (symbol.isDefinition &&
            (symbol.kind == "FUNCTION" || symbol.kind == "METHOD") &&
            symbol.startLine == start.row + 1 &&
            symbol.startColumn == start.column + 1 &&
            symbol.endLine == end.row + 1 &&
            symbol.endColumn == end.column + 1)
            return &symbol;
    }
    return nullptr;
}

void extractPowerShellCallSites(
    TSNode node,
    const std::string &source,
    const std::string &enclosingFunctionId = "")
{
    std::string callerId = enclosingFunctionId;
    if (isScriptNodeType(node, "function_statement") ||
        isScriptNodeType(node, "class_method_definition"))
    {
        const Symbol *function = findPowerShellFunctionSymbol(node);
        if (function)
            callerId = function->id;
        const TSNode body =
            firstScriptNodeOfType(node, "script_block");
        if (!ts_node_is_null(body))
            extractPowerShellCallSites(body, source, callerId);
        return;
    }

    if (isScriptNodeType(node, "command") && !callerId.empty())
    {
        CallSite callSite;
        callSite.callerSymbolId = callerId;
        callSite.calleeExpression =
            trim(nodeText(scriptField(node, "command_name"), source));
        const TSNode elements = scriptField(node, "command_elements");
        const std::uint32_t elementCount =
            ts_node_named_child_count(elements);
        for (std::uint32_t i = 0; i < elementCount; ++i)
        {
            const TSNode child = ts_node_named_child(elements, i);
            if (!isScriptNodeType(child, "command_argument_sep") &&
                !isScriptNodeType(child, "command_parameter") &&
                !isScriptNodeType(child, "redirection"))
                ++callSite.argumentCount;
        }
        const TSPoint start = ts_node_start_point(node);
        callSite.line = start.row + 1;
        callSite.column = start.column + 1;
        callSite.id = generateStableId(
            "CALLSITE|" + callerId + "|" +
            callSite.calleeExpression + "|" +
            std::to_string(callSite.line) + "|" +
            std::to_string(callSite.column));
        extractedCallSites.push_back(std::move(callSite));
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractPowerShellCallSites(
            ts_node_named_child(node, i),
            source,
            callerId);
}

struct PhpContext
{
    std::vector<std::string> scopes;
};

TSNode phpField(TSNode node, const char *field)
{
    return ts_node_child_by_field_name(
        node,
        field,
        static_cast<uint32_t>(std::strlen(field)));
}

bool isPhpNodeType(TSNode node, const char *type)
{
    return !ts_node_is_null(node) &&
           std::strcmp(ts_node_type(node), type) == 0;
}

std::string phpQualifiedName(
    const PhpContext &context,
    const std::string &name)
{
    std::string result;
    for (const std::string &scope : context.scopes)
    {
        if (!result.empty())
            result += "\\";
        result += scope;
    }
    if (!result.empty())
        result += "\\";
    return result + name;
}

void printPhpSymbol(
    const std::string &kind,
    const std::string &name,
    TSNode node,
    const PhpContext &context,
    const std::string &signature = "",
    bool isDefinition = false,
    const std::string &matchingSignature = "")
{
    if (name.empty())
        return;

    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    Symbol symbol;
    symbol.kind = kind;
    symbol.name = name;
    symbol.qualifiedName = phpQualifiedName(context, name);
    symbol.signature = signature;
    symbol.access = "global";
    symbol.matchingSignature = matchingSignature;
    symbol.isDefinition = isDefinition;
    symbol.startLine = start.row + 1;
    symbol.startColumn = start.column + 1;
    symbol.endLine = end.row + 1;
    symbol.endColumn = end.column + 1;
    symbol.id = generateSymbolId(symbol);
    extractedSymbols.push_back(std::move(symbol));
}

void extractPhpImports(TSNode node, const std::string &source)
{
    if (isPhpNodeType(node, "namespace_use_declaration") ||
        isPhpNodeType(node, "namespace_use_clause"))
    {
        std::string path = trim(nodeText(node, source));
        if (path.compare(0, 4, "use ") == 0)
            path = trim(path.substr(4));
        if (path.compare(0, 9, "function ") == 0)
            path = trim(path.substr(9));
        if (path.compare(0, 7, "const ") == 0)
            path = trim(path.substr(7));
        if (!path.empty() && path.back() == ';')
            path.pop_back();
        path = trim(path);
        if (!path.empty())
        {
            IncludeDependency dependency;
            dependency.path = path;
            dependency.style = "module";
            dependency.line = ts_node_start_point(node).row + 1;
            dependency.id = generateStableId(
                currentSourceFile + "|USE|" + dependency.path);
            extractedIncludes.push_back(std::move(dependency));
        }
        return;
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractPhpImports(ts_node_named_child(node, i), source);
}

void extractPhpSymbols(
    TSNode node,
    const std::string &source,
    PhpContext context)
{
    const char *type = ts_node_type(node);

    if (isPhpNodeType(node, "namespace_definition"))
    {
        const std::string name =
            nodeText(phpField(node, "name"), source);
        if (!name.empty())
            context.scopes.push_back(name);
        const std::uint32_t childCount =
            ts_node_named_child_count(node);
        for (std::uint32_t i = 0; i < childCount; ++i)
            extractPhpSymbols(
                ts_node_named_child(node, i),
                source,
                context);
        return;
    }

    if (isPhpNodeType(node, "class_declaration") ||
        isPhpNodeType(node, "interface_declaration") ||
        isPhpNodeType(node, "trait_declaration") ||
        isPhpNodeType(node, "enum_declaration"))
    {
        const std::string name =
            nodeText(phpField(node, "name"), source);
        std::string kind = "CLASS";
        if (isPhpNodeType(node, "interface_declaration"))
            kind = "INTERFACE";
        else if (isPhpNodeType(node, "trait_declaration"))
            kind = "TRAIT";
        else if (isPhpNodeType(node, "enum_declaration"))
            kind = "ENUM";
        printPhpSymbol(kind, name, node, context, "", true);
        if (!name.empty())
        {
            context.scopes.push_back(name);
            const TSNode body = phpField(node, "body");
            if (!ts_node_is_null(body))
                extractPhpSymbols(body, source, context);
        }
        return;
    }

    if (isPhpNodeType(node, "method_declaration") ||
        isPhpNodeType(node, "function_definition"))
    {
        const std::string name =
            nodeText(phpField(node, "name"), source);
        const std::string parameters =
            nodeText(phpField(node, "parameters"), source);
        std::string signature = parameters;
        const TSNode returnType =
            phpField(node, "return_type");
        if (!ts_node_is_null(returnType))
            signature += " -> " + nodeText(returnType, source);
        const bool isMethod =
            isPhpNodeType(node, "method_declaration");
        printPhpSymbol(
            isMethod ? "METHOD" : "FUNCTION",
            name,
            node,
            context,
            signature,
            true,
            parameters);
        return;
    }

    if (isPhpNodeType(node, "property_declaration"))
    {
        const TSNode type = phpField(node, "type");
        const std::string propertyType =
            nodeText(type, source);
        const std::uint32_t childCount =
            ts_node_named_child_count(node);
        for (std::uint32_t i = 0; i < childCount; ++i)
        {
            const TSNode child =
                ts_node_named_child(node, i);
            if (isPhpNodeType(child, "property_element"))
            {
                const TSNode variable =
                    phpField(child, "name");
                printPhpSymbol(
                    "FIELD",
                    nodeText(variable, source),
                    child,
                    context,
                    propertyType,
                    true);
            }
        }
        return;
    }

    if (isPhpNodeType(node, "const_declaration"))
    {
        const std::uint32_t childCount =
            ts_node_named_child_count(node);
        for (std::uint32_t i = 0; i < childCount; ++i)
        {
            const TSNode child =
                ts_node_named_child(node, i);
            if (isPhpNodeType(child, "const_element"))
            {
                printPhpSymbol(
                    "CONSTANT",
                    nodeText(phpField(child, "name"), source),
                    child,
                    context,
                    "",
                    true);
            }
        }
        return;
    }

    if (isPhpNodeType(node, "enum_case"))
    {
        printPhpSymbol(
            "ENUMERATOR",
            nodeText(phpField(node, "name"), source),
            node,
            context,
            "",
            true);
        return;
    }

    PhpContext childContext = context;
    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
    {
        const TSNode child = ts_node_named_child(node, i);
        if (isPhpNodeType(child, "namespace_definition") &&
            ts_node_is_null(phpField(child, "body")))
        {
            childContext.scopes.clear();
            const std::string name =
                nodeText(phpField(child, "name"), source);
            if (!name.empty())
                childContext.scopes.push_back(name);
            continue;
        }

        extractPhpSymbols(child, source, childContext);
    }
}

const Symbol *findPhpFunctionSymbol(TSNode node)
{
    const TSPoint start = ts_node_start_point(node);
    const TSPoint end = ts_node_end_point(node);
    for (const Symbol &symbol : extractedSymbols)
    {
        if (symbol.isDefinition &&
            (symbol.kind == "METHOD" || symbol.kind == "FUNCTION") &&
            symbol.startLine == start.row + 1 &&
            symbol.startColumn == start.column + 1 &&
            symbol.endLine == end.row + 1 &&
            symbol.endColumn == end.column + 1)
            return &symbol;
    }
    return nullptr;
}

void extractPhpCallSites(
    TSNode node,
    const std::string &source,
    const std::string &callerId = "")
{
    std::string currentCaller = callerId;
    if (isPhpNodeType(node, "method_declaration") ||
        isPhpNodeType(node, "function_definition"))
    {
        const Symbol *function = findPhpFunctionSymbol(node);
        if (function)
            currentCaller = function->id;
        const TSNode body = phpField(node, "body");
        if (!ts_node_is_null(body))
            extractPhpCallSites(body, source, currentCaller);
        return;
    }

    if ((isPhpNodeType(node, "function_call_expression") ||
         isPhpNodeType(node, "member_call_expression") ||
         isPhpNodeType(node, "scoped_call_expression") ||
         isPhpNodeType(node, "object_creation_expression")) &&
        !currentCaller.empty())
    {
        CallSite callSite;
        callSite.callerSymbolId = currentCaller;
        if (isPhpNodeType(node, "object_creation_expression"))
            callSite.calleeExpression =
                "new " + nodeText(phpField(node, "name"), source);
        else
            callSite.calleeExpression =
                nodeText(phpField(node, "function"), source);
        if (callSite.calleeExpression.empty())
            callSite.calleeExpression =
                nodeText(node, source);
        const TSNode arguments = phpField(node, "arguments");
        callSite.argumentCount =
            ts_node_is_null(arguments)
                ? 0
                : ts_node_named_child_count(arguments);
        const TSPoint start = ts_node_start_point(node);
        callSite.line = start.row + 1;
        callSite.column = start.column + 1;
        callSite.id = generateStableId(
            "CALLSITE|" + callSite.callerSymbolId + "|" +
            callSite.calleeExpression + "|" +
            std::to_string(callSite.line) + "|" +
            std::to_string(callSite.column));
        extractedCallSites.push_back(std::move(callSite));
    }

    const std::uint32_t childCount = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < childCount; ++i)
        extractPhpCallSites(
            ts_node_named_child(node, i),
            source,
            currentCaller);
}

ParserResult parseSource(
    const std::string &source,
    const std::string &sourceFile,
    const TSLanguage *language,
    const std::string &languageName,
    bool isC,
    bool isTypeScript = false,
    bool isPython = false,
    bool isJava = false,
    bool isGo = false,
    bool isCSharp = false,
    bool isRust = false,
    bool isPhp = false,
    bool isPerl = false,
    bool isRuby = false,
    bool isShell = false,
    bool isPowerShell = false)
{
    extractedSymbols.clear();
    extractedRelationships.clear();
    pendingRelationships.clear();
    extractedIncludes.clear();
    extractedCallSites.clear();
    extractedInheritanceReferences.clear();
    extractedSymbolReferenceSites.clear();
    extractedDeclarations.clear();
    parserDiagnostics.clear();

    currentSourceFile = sourceFile;
    for (char &ch : currentSourceFile)
    {
        if (ch == '\\')
            ch = '/';
    }

    std::unique_ptr<TSParser, decltype(&ts_parser_delete)> parser(
        ts_parser_new(),
        &ts_parser_delete);

    if (!parser)
    {
        throw std::runtime_error("Could not create Tree-sitter parser");
    }

    if (!ts_parser_set_language(parser.get(), language))
    {
        throw std::runtime_error(
            "Could not load Tree-sitter " + languageName + " grammar");
    }

    std::unique_ptr<TSTree, decltype(&ts_tree_delete)> tree(
        ts_parser_parse_string(
            parser.get(),
            nullptr,
            source.c_str(),
            static_cast<uint32_t>(source.size())),
        &ts_tree_delete);

    if (!tree)
    {
        throw std::runtime_error("Parsing failed");
    }

    TSNode root = ts_tree_root_node(tree.get());
    ParserResult result;
    result.hasSyntaxErrors = ts_node_has_error(root);

    if (result.hasSyntaxErrors)
    {
        const size_t diagnosticCount = parserDiagnostics.size();
        collectSyntaxDiagnostics(root, false, languageName);

        if (parserDiagnostics.size() == diagnosticCount)
        {
            parserDiagnostics.push_back(
                "Tree-sitter reported syntax errors without a recoverable error node");
        }
    }

    SymbolContext context;
    context.isC = isC;
    if (isJava)
    {
        JavaContext context;
        context.packageName = javaPackageName(root, source);
        extractJavaImports(root, source);
        extractJavaSymbols(root, source, context);
        extractJavaCallSites(root, source);
    }
    else if (isGo)
    {
        GoContext context;
        context.packageName = goPackageName(root, source);
        extractGoImports(root, source);
        extractGoSymbols(root, source, context);
        extractGoCallSites(root, source);
    }
    else if (isCSharp)
    {
        CSharpContext context;
        const std::string namespaceName =
            csharpNamespaceName(root, source);
        if (!namespaceName.empty())
            context.scopes.push_back(namespaceName);
        extractCSharpImports(root, source);
        extractCSharpSymbols(root, source, context);
        extractCSharpCallSites(root, source);
    }
    else if (isRust)
    {
        RustContext context;
        extractRustImports(root, source);
        extractRustSymbols(root, source, context);
        extractRustCallSites(root, source);
    }
    else if (isShell)
    {
        extractShellImports(root, source);
        extractShellSymbols(root, source, ScriptContext{});
        extractShellCallSites(root, source);
    }
    else if (isPowerShell)
    {
        extractPowerShellImports(root, source);
        extractPowerShellSymbols(root, source, ScriptContext{});
        extractPowerShellCallSites(root, source);
    }
    else if (isRuby)
    {
        extractRubyImports(root, source);
        extractRubySymbols(root, source, RubyContext{});
        extractRubyCallSites(root, source);
    }
    else if (isPerl)
    {
        extractPerlImports(root, source);
        extractPerlSymbols(root, source, PerlContext{});
        extractPerlCallSites(root, source);
    }
    else if (isPhp)
    {
        PhpContext context;
        extractPhpImports(root, source);
        extractPhpSymbols(root, source, context);
        extractPhpCallSites(root, source);
    }
    else if (isPython)
    {
        extractPythonImports(root, source);
        extractPythonSymbols(root, source, PythonContext{});
        extractPythonCallSites(root, source);
    }
    else if (isTypeScript)
    {
        extractTypeScriptImports(root, source);
        extractTypeScriptSymbols(root, source, TypeScriptContext{});
        extractTypeScriptCallSites(root, source);
    }
    else
    {
        extractIncludeDependencies(root, source);
        extractSymbols(root, source, context);
        resolveInheritanceRelationships();
        extractCallSites(root, source);
        extractSymbolReferences(root, source);
    }

    result.symbols = std::move(extractedSymbols);
    result.relationships = std::move(extractedRelationships);
    result.includes = std::move(extractedIncludes);
    result.callSites = std::move(extractedCallSites);
    result.inheritanceReferences =
        std::move(extractedInheritanceReferences);
    result.symbolReferenceSites =
        std::move(extractedSymbolReferenceSites);
    result.declarations = std::move(extractedDeclarations);
    result.diagnostics = std::move(parserDiagnostics);
    return result;
}

ParserResult parseCppSource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_cpp(),
        "C++",
        false);
}

ParserResult parseCSource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_c(),
        "C",
        true);
}

ParserResult parseTypeScriptSource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_typescript(),
        "TypeScript",
        false,
        true);
}

ParserResult parseTsxSource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_tsx(),
        "TSX",
        false,
        true);
}

ParserResult parseJavaScriptSource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_javascript(),
        "JavaScript",
        false,
        true);
}

ParserResult parsePythonSource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_python(),
        "Python",
        false,
        false,
        true);
}

ParserResult parseJavaSource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_java(),
        "Java",
        false,
        false,
        false,
        true);
}

ParserResult parseGoSource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_go(),
        "Go",
        false,
        false,
        false,
        false,
        true);
}

ParserResult parseCSharpSource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_c_sharp(),
        "C#",
        false,
        false,
        false,
        false,
        false,
        true);
}

ParserResult parseRustSource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_rust(),
        "Rust",
        false,
        false,
        false,
        false,
        false,
        false,
        true);
}

ParserResult parsePhpSource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_php_only(),
        "PHP",
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        true);
}

ParserResult parsePerlSource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_perl(),
        "Perl",
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        true);
}

ParserResult parseRubySource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_ruby(),
        "Ruby",
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        true);
}

ParserResult parseShellSource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_bash(),
        "Shell",
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        true);
}

ParserResult parsePowerShellSource(
    const std::string &source,
    const std::string &sourceFile)
{
    return parseSource(
        source,
        sourceFile,
        tree_sitter_powershell(),
        "PowerShell",
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        true);
}
