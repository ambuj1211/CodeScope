#include "cmake_target_parser.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <utility>

namespace
{
enum class TokenKind
{
    Word,
    OpenParen,
    CloseParen
};

struct Token
{
    TokenKind kind;
    std::string text;
    std::uint32_t line;
};

bool isWhitespace(char ch)
{
    return std::isspace(static_cast<unsigned char>(ch)) != 0;
}

bool bracketOpener(
    const std::string &source,
    std::size_t position,
    std::size_t &contentStart,
    std::size_t &equalsCount)
{
    if (position >= source.size() || source[position] != '[')
        return false;

    std::size_t cursor = position + 1;
    while (cursor < source.size() && source[cursor] == '=')
        ++cursor;
    if (cursor >= source.size() || source[cursor] != '[')
        return false;

    equalsCount = cursor - position - 1;
    contentStart = cursor + 1;
    return true;
}

std::size_t bracketCloser(
    const std::string &source,
    std::size_t position,
    std::size_t equalsCount)
{
    const std::string close =
        "]" + std::string(equalsCount, '=') + "]";
    return source.find(close, position);
}

void addSyntaxError(
    CMakeTargetParseResult &result,
    std::uint32_t line,
    const std::string &message)
{
    result.hasSyntaxErrors = true;
    result.diagnostics.push_back(
        "line " + std::to_string(line) + ": " + message);
}

std::vector<Token> tokenize(
    const std::string &source,
    CMakeTargetParseResult &result)
{
    std::vector<Token> tokens;
    std::size_t position = 0;
    std::uint32_t line = 1;

    while (position < source.size())
    {
        const char ch = source[position];
        if (isWhitespace(ch))
        {
            if (ch == '\n')
                ++line;
            ++position;
            continue;
        }

        if (ch == '#')
        {
            std::size_t contentStart = 0;
            std::size_t equalsCount = 0;
            if (bracketOpener(
                    source,
                    position + 1,
                    contentStart,
                    equalsCount))
            {
                const std::size_t closingPosition =
                    bracketCloser(source, contentStart, equalsCount);
                if (closingPosition == std::string::npos)
                {
                    addSyntaxError(result, line, "unterminated bracket comment");
                    return tokens;
                }
                for (std::size_t i = position;
                     i < closingPosition + equalsCount + 2;
                     ++i)
                {
                    if (source[i] == '\n')
                        ++line;
                }
                position = closingPosition + equalsCount + 2;
            }
            else
            {
                while (position < source.size() && source[position] != '\n')
                    ++position;
            }
            continue;
        }

        if (ch == '(' || ch == ')')
        {
            tokens.push_back({
                ch == '(' ? TokenKind::OpenParen : TokenKind::CloseParen,
                std::string(1, ch),
                line});
            ++position;
            continue;
        }

        if (ch == '"')
        {
            const std::uint32_t tokenLine = line;
            std::string value;
            ++position;
            bool closed = false;
            while (position < source.size())
            {
                const char current = source[position++];
                if (current == '"')
                {
                    closed = true;
                    break;
                }
                if (current == '\\' && position < source.size())
                {
                    const char escaped = source[position++];
                    if (escaped == '\n')
                    {
                        ++line;
                        continue;
                    }
                    value.push_back(escaped);
                    continue;
                }
                if (current == '\n')
                    ++line;
                value.push_back(current);
            }
            if (!closed)
            {
                addSyntaxError(result, tokenLine, "unterminated quoted argument");
                return tokens;
            }
            tokens.push_back({TokenKind::Word, std::move(value), tokenLine});
            continue;
        }

        std::size_t contentStart = 0;
        std::size_t equalsCount = 0;
        if (ch == '[' &&
            bracketOpener(source, position, contentStart, equalsCount))
        {
            const std::uint32_t tokenLine = line;
            const std::size_t closingPosition =
                bracketCloser(source, contentStart, equalsCount);
            if (closingPosition == std::string::npos)
            {
                addSyntaxError(result, tokenLine, "unterminated bracket argument");
                return tokens;
            }
            const std::string value = source.substr(
                contentStart,
                closingPosition - contentStart);
            for (std::size_t i = position;
                 i < closingPosition + equalsCount + 2;
                 ++i)
            {
                if (source[i] == '\n')
                    ++line;
            }
            tokens.push_back({TokenKind::Word, value, tokenLine});
            position = closingPosition + equalsCount + 2;
            continue;
        }

        const std::uint32_t tokenLine = line;
        const std::size_t tokenStart = position;
        while (position < source.size() &&
               !isWhitespace(source[position]) &&
               source[position] != '(' &&
               source[position] != ')')
        {
            if (source[position] == '#' && position == tokenStart)
                break;
            ++position;
        }
        if (position == tokenStart)
            continue;

        tokens.push_back({
            TokenKind::Word,
            source.substr(tokenStart, position - tokenStart),
            tokenLine});
    }

    return tokens;
}

std::string lowercase(std::string value)
{
    for (char &ch : value)
    {
        ch = static_cast<char>(
            std::tolower(static_cast<unsigned char>(ch)));
    }
    return value;
}

bool isDynamicArgument(const std::string &value)
{
    return value.empty() ||
           value.find('$') != std::string::npos ||
           value.find('*') != std::string::npos ||
           value.find('?') != std::string::npos;
}

bool isTargetOption(const std::string &value)
{
    static const std::set<std::string> options = {
        "alias",
        "exclude_from_all",
        "global",
        "imported",
        "interface",
        "macosx_bundle",
        "module",
        "object",
        "shared",
        "static",
        "unknown",
        "win32"};
    return options.find(lowercase(value)) != options.end();
}

bool isBuildTargetCommand(const std::string &command)
{
    return command == "add_executable" || command == "add_library";
}

bool isConditionalStart(const std::string &command)
{
    return command == "if" ||
           command == "foreach" ||
           command == "while" ||
           command == "function" ||
           command == "macro";
}

bool isConditionalEnd(const std::string &command)
{
    return command == "endif" ||
           command == "endforeach" ||
           command == "endwhile" ||
           command == "endfunction" ||
           command == "endmacro";
}

bool isArtifactProperty(const std::string &name)
{
    const std::string property = lowercase(name);
    return property == "runtime_output_directory" ||
           property.rfind("runtime_output_directory_", 0) == 0 ||
           property == "output_name" ||
           property.rfind("output_name_", 0) == 0 ||
           property == "prefix" ||
           property == "suffix";
}

void setArtifactProperty(
    CMakeTargetDefinition &target,
    const std::string &name,
    const std::string &value,
    bool unconditional)
{
    if (!isArtifactProperty(name))
        return;

    if (!unconditional)
    {
        target.artifactPropertiesAmbiguous = true;
        return;
    }

    const std::string property = lowercase(name);
    if (property == "runtime_output_directory")
    {
        const std::string prefix = "$<1:";
        if (value.size() <= prefix.size() ||
            value.compare(0, prefix.size(), prefix) != 0 ||
            value.back() != '>')
        {
            target.artifactPropertiesAmbiguous = true;
            return;
        }
        const std::string literalPath =
            value.substr(prefix.size(), value.size() - prefix.size() - 1);
        if (literalPath.empty() ||
            literalPath.find_first_of("$<>*?;") != std::string::npos)
        {
            target.artifactPropertiesAmbiguous = true;
            return;
        }
        target.runtimeOutputDirectory = literalPath;
        target.hasRuntimeOutputDirectory = true;
    }
    else if (value.find_first_of("$*?;") != std::string::npos)
    {
        target.artifactPropertiesAmbiguous = true;
        return;
    }
    else if (property == "output_name")
    {
        target.outputName = value;
        target.hasOutputName = true;
    }
    else if (property == "prefix")
    {
        target.prefix = value;
        target.hasPrefix = true;
    }
    else if (property == "suffix")
    {
        target.suffix = value;
        target.hasSuffix = true;
    }
    else
    {
        target.artifactPropertiesAmbiguous = true;
    }
}

void applyTargetProperties(
    const std::vector<Token> &arguments,
    CMakeTargetParseResult &result,
    bool unconditional)
{
    std::size_t propertiesIndex = arguments.size();
    for (std::size_t i = 1; i < arguments.size(); ++i)
    {
        if (arguments[i].kind == TokenKind::Word &&
            lowercase(arguments[i].text) == "properties")
        {
            propertiesIndex = i;
            break;
        }
    }

    if (propertiesIndex == arguments.size())
        return;

    std::vector<CMakeTargetDefinition *> targets;
    bool hasDynamicTarget = false;
    for (std::size_t i = 0; i < propertiesIndex; ++i)
    {
        if (arguments[i].kind != TokenKind::Word)
            continue;
        if (isDynamicArgument(arguments[i].text))
        {
            hasDynamicTarget = true;
            continue;
        }

        for (CMakeTargetDefinition &target : result.targets)
        {
            if (target.name == arguments[i].text)
                targets.push_back(&target);
        }
    }
    if (hasDynamicTarget)
    {
        for (CMakeTargetDefinition &target : result.targets)
            target.artifactPropertiesAmbiguous = true;
    }

    for (std::size_t i = propertiesIndex + 1; i < arguments.size();)
    {
        if (i + 1 >= arguments.size())
        {
            for (CMakeTargetDefinition *target : targets)
                target->artifactPropertiesAmbiguous = true;
            return;
        }

        if (arguments[i].kind != TokenKind::Word ||
            arguments[i + 1].kind != TokenKind::Word)
        {
            for (CMakeTargetDefinition *target : targets)
                target->artifactPropertiesAmbiguous = true;
            i += 2;
            continue;
        }

        const std::string &propertyName = arguments[i].text;
        const std::string &value = arguments[i + 1].text;
        if (isArtifactProperty(propertyName))
        {
            for (CMakeTargetDefinition *target : targets)
                setArtifactProperty(
                    *target, propertyName, value, unconditional);
        }
        else if (isDynamicArgument(propertyName))
        {
            for (CMakeTargetDefinition *target : targets)
                target->artifactPropertiesAmbiguous = true;
        }
        i += 2;
    }
}

void markSetPropertyArtifactsAmbiguous(
    const std::vector<Token> &arguments,
    CMakeTargetParseResult &result)
{
    std::size_t targetIndex = arguments.size();
    std::size_t propertyIndex = arguments.size();
    for (std::size_t i = 0; i < arguments.size(); ++i)
    {
        if (arguments[i].kind != TokenKind::Word)
            continue;
        const std::string keyword = lowercase(arguments[i].text);
        if (keyword == "target")
            targetIndex = i;
        else if (keyword == "property")
            propertyIndex = i;
    }

    if (targetIndex == arguments.size() ||
        propertyIndex == arguments.size() ||
        propertyIndex <= targetIndex)
        return;

    bool affectsArtifact = propertyIndex + 1 >= arguments.size() ||
        arguments[propertyIndex + 1].kind != TokenKind::Word ||
        isArtifactProperty(arguments[propertyIndex + 1].text);
    if (!affectsArtifact)
        return;

    bool hasDynamicTarget = false;
    for (std::size_t i = targetIndex + 1; i < propertyIndex; ++i)
    {
        if (arguments[i].kind != TokenKind::Word)
            continue;
        if (isDynamicArgument(arguments[i].text))
        {
            hasDynamicTarget = true;
            continue;
        }
        for (CMakeTargetDefinition &target : result.targets)
        {
            if (target.name == arguments[i].text)
                target.artifactPropertiesAmbiguous = true;
        }
    }
    if (hasDynamicTarget)
    {
        for (CMakeTargetDefinition &target : result.targets)
            target.artifactPropertiesAmbiguous = true;
    }
}

void appendSourceArguments(
    CMakeTargetDefinition &target,
    const std::vector<Token> &arguments,
    std::size_t firstSource)
{
    std::set<std::string> seenPaths;
    for (std::size_t i = firstSource; i < arguments.size(); ++i)
    {
        const Token &argument = arguments[i];
        if (argument.kind != TokenKind::Word ||
            isDynamicArgument(argument.text) ||
            isTargetOption(argument.text) ||
            argument.text.front() == '-')
            continue;

        std::size_t start = 0;
        while (start <= argument.text.size())
        {
            const std::size_t separator = argument.text.find(';', start);
            const std::string path = argument.text.substr(
                start,
                separator == std::string::npos
                    ? std::string::npos
                    : separator - start);
            if (!isDynamicArgument(path) &&
                path.front() != '-' &&
                seenPaths.insert(path).second)
            {
                target.sources.push_back({path, argument.line});
            }
            if (separator == std::string::npos)
                break;
            start = separator + 1;
        }
    }
}

void appendTarget(
    const std::string &command,
    const std::vector<Token> &arguments,
    CMakeTargetParseResult &result,
    bool unconditional)
{
    if (arguments.empty() || arguments.front().kind != TokenKind::Word)
        return;

    const std::string name = arguments.front().text;
    if (isDynamicArgument(name) || name.front() == '-')
        return;

    for (std::size_t i = 1; i < arguments.size(); ++i)
    {
        const std::string option = lowercase(arguments[i].text);
        if (option == "alias" || option == "imported")
            return;
    }

    CMakeTargetDefinition target;
    target.name = name;
    target.artifactPropertiesAmbiguous = !unconditional;
    std::size_t firstSource = 1;
    if (command == "add_executable")
    {
        target.kind = "EXECUTABLE";
    }
    else
    {
        target.kind = "LIBRARY";
        for (std::size_t i = 1; i < arguments.size(); ++i)
        {
            const std::string option = lowercase(arguments[i].text);
            if (option == "static")
                target.kind = "STATIC_LIBRARY";
            else if (option == "shared")
                target.kind = "SHARED_LIBRARY";
            else if (option == "module")
                target.kind = "MODULE_LIBRARY";
            else if (option == "object")
                target.kind = "OBJECT_LIBRARY";
            else if (option == "interface")
                target.kind = "INTERFACE_LIBRARY";
            else if (option == "unknown")
                target.kind = "UNKNOWN_LIBRARY";
        }
    }

    while (firstSource < arguments.size() &&
           isTargetOption(arguments[firstSource].text))
        ++firstSource;
    appendSourceArguments(target, arguments, firstSource);
    result.targets.push_back(std::move(target));
}
}

CMakeTargetParseResult parseCMakeTargets(const std::string &source)
{
    CMakeTargetParseResult result;
    const std::vector<Token> tokens = tokenize(source, result);
    if (result.hasSyntaxErrors)
        return result;

    std::size_t conditionalDepth = 0;
    for (std::size_t i = 0; i + 1 < tokens.size();)
    {
        if (tokens[i].kind != TokenKind::Word ||
            tokens[i + 1].kind != TokenKind::OpenParen)
        {
            ++i;
            continue;
        }

        const std::string command = lowercase(tokens[i].text);
        std::vector<Token> arguments;
        std::size_t depth = 1;
        std::size_t cursor = i + 2;
        for (; cursor < tokens.size(); ++cursor)
        {
            const Token &token = tokens[cursor];
            if (token.kind == TokenKind::OpenParen)
            {
                ++depth;
            }
            else if (token.kind == TokenKind::CloseParen)
            {
                if (--depth == 0)
                    break;
            }
            else if (depth == 1)
            {
                arguments.push_back(token);
            }
        }

        if (depth != 0)
        {
            addSyntaxError(
                result,
                tokens[i].line,
                "unterminated command invocation");
            return result;
        }

        if (isConditionalEnd(command) && conditionalDepth > 0)
            --conditionalDepth;

        const bool unconditional = conditionalDepth == 0;
        if (isBuildTargetCommand(command))
            appendTarget(command, arguments, result, unconditional);
        else if (command == "set_target_properties")
            applyTargetProperties(arguments, result, unconditional);
        else if (command == "set_property")
            markSetPropertyArtifactsAmbiguous(arguments, result);

        if (isConditionalStart(command))
            ++conditionalDepth;
        i = cursor + 1;
    }

    return result;
}
