#include "build_invocation_parser.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace
{
enum class Quote
{
    None,
    Single,
    Double
};

std::string trim(const std::string &value)
{
    std::size_t first = 0;
    while (first < value.size() &&
           std::isspace(static_cast<unsigned char>(value[first])))
        ++first;

    std::size_t last = value.size();
    while (last > first &&
           std::isspace(static_cast<unsigned char>(value[last - 1])))
        --last;

    return value.substr(first, last - first);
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

bool tokenize(
    const std::string &line,
    std::vector<std::string> &tokens,
    bool allowRedirections = false)
{
    Quote quote = Quote::None;
    std::string token;
    bool tokenStarted = false;

    for (std::size_t i = 0; i < line.size(); ++i)
    {
        const char ch = line[i];
        if (quote == Quote::Single)
        {
            if (ch == '\'')
                quote = Quote::None;
            else
                token.push_back(ch);
            continue;
        }

        if (quote == Quote::Double)
        {
            if (ch == '"')
            {
                quote = Quote::None;
                continue;
            }
            if (ch == '\\' && i + 1 < line.size() &&
                (line[i + 1] == '"' || line[i + 1] == '\\'))
            {
                token.push_back(line[++i]);
                continue;
            }
            if (ch == '$' || ch == '`')
                return false;
            token.push_back(ch);
            continue;
        }

        if (allowRedirections && ch >= '0' && ch <= '9' &&
            !tokenStarted && i + 1 < line.size() &&
            line[i + 1] == '>')
        {
            if (ch != '1' && ch != '2')
                return false;
            std::string redirection(1, ch);
            redirection.push_back('>');
            ++i;
            if (i + 1 < line.size() && line[i + 1] == '>')
            {
                redirection.push_back('>');
                ++i;
            }
            tokens.push_back(std::move(redirection));
            continue;
        }

        if (std::isspace(static_cast<unsigned char>(ch)))
        {
            if (tokenStarted)
            {
                tokens.push_back(token);
                token.clear();
                tokenStarted = false;
            }
            continue;
        }

        if (ch == '#' && !tokenStarted)
            break;
        if (ch == '<' || ch == '>')
        {
            if (!allowRedirections)
                return false;
            if (ch == '<' && i + 1 < line.size() && line[i + 1] == '<')
                return false;

            if (tokenStarted)
            {
                tokens.push_back(token);
                token.clear();
                tokenStarted = false;
            }

            std::string redirection(1, ch);
            if (ch == '>' && i + 1 < line.size() && line[i + 1] == '>')
            {
                redirection.push_back('>');
                ++i;
            }
            tokens.push_back(std::move(redirection));
            continue;
        }
        if (ch == '$' || ch == '`' || ch == ';' || ch == '|' ||
            ch == '&' || ch == '(' || ch == ')')
            return false;

        if (ch == '\'' || ch == '"')
        {
            quote = ch == '\'' ? Quote::Single : Quote::Double;
            tokenStarted = true;
            continue;
        }

        if (ch == '\\' && i + 1 < line.size() &&
            (std::isspace(static_cast<unsigned char>(line[i + 1])) ||
             line[i + 1] == '\'' || line[i + 1] == '"' ||
             line[i + 1] == '\\'))
        {
            token.push_back(line[++i]);
            tokenStarted = true;
            continue;
        }

        token.push_back(ch);
        tokenStarted = true;
    }

    if (quote != Quote::None)
        return false;
    if (tokenStarted)
        tokens.push_back(token);
    return true;
}

bool isStaticValue(const std::string &value)
{
    return !value.empty() &&
           value.find('$') == std::string::npos &&
           value.find('`') == std::string::npos;
}

std::string executableName(const std::string &path)
{
    const std::size_t separator = path.find_last_of("/\\");
    std::string name = lowercase(
        separator == std::string::npos
            ? path
            : path.substr(separator + 1));
    if (name.size() > 4 && name.substr(name.size() - 4) == ".exe")
        name.resize(name.size() - 4);
    return name;
}

std::optional<BuildInvocation> parseCommand(
    std::vector<std::string> tokens)
{
    if (tokens.empty())
        return std::nullopt;

    std::string command = executableName(tokens.front());
    if (command == "cmake")
    {
        if (tokens.size() < 3 || tokens[1] != "--build" ||
            !isStaticValue(tokens[2]) || tokens[2].front() == '-')
            return std::nullopt;

        BuildInvocation invocation;
        invocation.tool = "cmake";
        invocation.buildDirectory = tokens[2];
        for (std::size_t i = 3; i < tokens.size(); ++i)
        {
            const std::string &option = tokens[i];
            if (option == "--target" || option == "--config")
            {
                if (i + 1 >= tokens.size() ||
                    !isStaticValue(tokens[i + 1]) ||
                    tokens[i + 1].front() == '-')
                    return std::nullopt;
                std::string &value =
                    option == "--target"
                        ? invocation.target
                        : invocation.configuration;
                if (!value.empty())
                    return std::nullopt;
                value = tokens[++i];
            }
            else if (option == "--parallel")
            {
                if (i + 1 < tokens.size() &&
                    !tokens[i + 1].empty() &&
                    tokens[i + 1].front() != '-')
                    ++i;
            }
            else if (option == "--verbose" || option == "--clean-first" ||
                     option == "--use-stderr")
            {
            }
            else
            {
                return std::nullopt;
            }
        }
        return invocation;
    }

    if (command == "gcc" || command == "g++" ||
        command == "clang" || command == "clang++" ||
        command == "cc" || command == "c++" ||
        command == "cl" || command == "clang-cl")
    {
        BuildInvocation invocation;
        invocation.tool = command;
        for (std::size_t i = 1; i < tokens.size(); ++i)
        {
            std::string option = lowercase(tokens[i]);
            if (option == "-o")
            {
                if (i + 1 >= tokens.size() ||
                    !isStaticValue(tokens[i + 1]) ||
                    tokens[i + 1].front() == '-')
                    return std::nullopt;
                if (!invocation.outputPath.empty())
                    return std::nullopt;
                invocation.outputPath = tokens[++i];
            }
            else if (option == "/fe")
            {
                if (i + 1 >= tokens.size() ||
                    !isStaticValue(tokens[i + 1]) ||
                    tokens[i + 1].front() == '-')
                    return std::nullopt;
                if (!invocation.outputPath.empty())
                    return std::nullopt;
                invocation.outputPath = tokens[++i];
            }
            else if (option.size() > 3 && option.substr(0, 3) == "/fe")
            {
                if (!invocation.outputPath.empty())
                    return std::nullopt;
                invocation.outputPath = tokens[i].substr(3);
            }
        }
        if (invocation.outputPath.empty())
            return std::nullopt;
        return invocation;
    }

    if (command != "make" && command != "gmake" && command != "ninja")
        return std::nullopt;

    BuildInvocation invocation;
    invocation.tool = command;
    for (std::size_t i = 1; i < tokens.size(); ++i)
    {
        const std::string &option = tokens[i];
        if (option == "-C" || option == "--directory")
        {
            if (i + 1 >= tokens.size() ||
                !isStaticValue(tokens[i + 1]) ||
                tokens[i + 1].front() == '-' ||
                !invocation.buildDirectory.empty())
                return std::nullopt;
            invocation.buildDirectory = tokens[++i];
        }
        else if (option == "-n" || option == "--dry-run" ||
                 option == "-B" || option == "--always-make" ||
                 option == "-k" || option == "--keep-going" ||
                 option == "-v" || option == "--verbose")
        {
        }
        else if (option == "-j" || option == "--jobs")
        {
            if (i + 1 < tokens.size() &&
                !tokens[i + 1].empty() &&
                tokens[i + 1].front() != '-')
                ++i;
        }
        else if (option.size() > 2 &&
                 (option.substr(0, 2) == "-j" ||
                  option.substr(0, 7) == "--jobs="))
        {
        }
        else if (!option.empty() && option.front() == '-')
        {
            return std::nullopt;
        }
        else if (isStaticValue(option) && invocation.target.empty())
        {
            invocation.target = option;
        }
        else
        {
            return std::nullopt;
        }
    }
    return invocation;
}

bool isRedirectionToken(const std::string &token)
{
    return token == "<" || token == ">" || token == ">>" ||
           token == "1>" || token == "1>>" ||
           token == "2>" || token == "2>>";
}

void addOperandAccesses(ProcessLaunch &launch)
{
    for (std::size_t i = 0; i < launch.arguments.size(); ++i)
    {
        const std::string &argument = launch.arguments[i];
        std::string kind;
        std::string path;

        if (argument == "--input" || argument == "--input-file" ||
            argument == "-i")
        {
            if (i + 1 >= launch.arguments.size())
                continue;
            kind = "READS_FILE";
            path = launch.arguments[++i];
        }
        else if (argument == "--output" || argument == "--output-file" ||
                 argument == "-o")
        {
            if (i + 1 >= launch.arguments.size())
                continue;
            kind = "WRITES_FILE";
            path = launch.arguments[++i];
        }
        else if (argument.rfind("--input=", 0) == 0 ||
                 argument.rfind("--input-file=", 0) == 0)
        {
            kind = "READS_FILE";
            path = argument.substr(argument.find('=') + 1);
        }
        else if (argument.rfind("--output=", 0) == 0 ||
                 argument.rfind("--output-file=", 0) == 0)
        {
            kind = "WRITES_FILE";
            path = argument.substr(argument.find('=') + 1);
        }

        if (!kind.empty() && !path.empty() && path.front() != '-')
        {
            const std::string mode =
                kind == "READS_FILE" ? "READ" : "WRITE";
            const auto existing = std::find_if(
                launch.fileAccesses.begin(),
                launch.fileAccesses.end(),
                [&](const ProcessFileAccess &access) {
                    return access.kind == kind && access.path == path &&
                           access.mode == mode;
                });
            if (existing == launch.fileAccesses.end())
                launch.fileAccesses.push_back({kind, path, mode});
        }
    }
}
}

std::vector<BuildInvocation> parseBuildInvocations(
    const std::string &source,
    BuildInvocationFileKind fileKind)
{
    std::vector<BuildInvocation> invocations;
    std::size_t position = 0;
    std::uint32_t lineNumber = 1;

    while (position <= source.size())
    {
        const std::size_t newline = source.find('\n', position);
        const std::size_t end =
            newline == std::string::npos ? source.size() : newline;
        std::string line = source.substr(position, end - position);
        if (!line.empty() && line.back() == '\r')
            line.pop_back();

        const bool makefile = fileKind == BuildInvocationFileKind::Makefile;
        if (makefile)
        {
            if (!line.empty() && line.front() == '\t')
            {
                line.erase(0, 1);
                if (!line.empty() && line.front() == '@')
                    line.erase(0, 1);
                else if (!line.empty() && line.front() == '-')
                    line.clear();
            }
            else
            {
                line.clear();
            }
        }

        line = trim(line);
        if (!line.empty() && line.back() != '\\' && line.back() != '`')
        {
            std::vector<std::string> tokens;
            if (tokenize(line, tokens))
            {
                std::optional<BuildInvocation> invocation =
                    parseCommand(std::move(tokens));
                if (invocation)
                {
                    invocation->line = lineNumber;
                    invocations.push_back(std::move(*invocation));
                }
            }
        }

        if (newline == std::string::npos)
            break;
        position = newline + 1;
        ++lineNumber;
    }

    return invocations;
}

std::vector<ProcessLaunch> parseProcessLaunches(
    const std::string &source,
    BuildInvocationFileKind fileKind)
{
    std::vector<ProcessLaunch> launches;
    if (fileKind == BuildInvocationFileKind::Makefile)
        return launches;

    std::size_t position = 0;
    std::uint32_t lineNumber = 1;
    while (position <= source.size())
    {
        const std::size_t newline = source.find('\n', position);
        const std::size_t end =
            newline == std::string::npos ? source.size() : newline;
        std::string line = source.substr(position, end - position);
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        line = trim(line);

        if (!line.empty() && line.back() != '\\' && line.back() != '`')
        {
            bool powershellCallOperator = false;
            if (fileKind == BuildInvocationFileKind::PowerShell)
            {
                if (line.front() == '&' &&
                    line.size() > 1 &&
                    std::isspace(static_cast<unsigned char>(line[1])))
                {
                    line = trim(line.substr(1));
                    powershellCallOperator = true;
                }
                else
                {
                    line.clear();
                }
            }

            std::vector<std::string> tokens;
            if (!line.empty() &&
                tokenize(line, tokens, true) &&
                !tokens.empty())
            {
                std::size_t executableIndex = 0;
                if (fileKind == BuildInvocationFileKind::Shell &&
                    tokens[0] == "exec")
                {
                    const bool unquotedExec =
                        line.rfind("exec ", 0) == 0 ||
                        line.rfind("exec\t", 0) == 0;
                    executableIndex = unquotedExec ? 1 : tokens.size();
                }
                else if (fileKind == BuildInvocationFileKind::PowerShell &&
                         !powershellCallOperator)
                {
                    executableIndex = tokens.size();
                }

                if (executableIndex < tokens.size())
                {
                    const std::string &executablePath =
                        tokens[executableIndex];
                    const bool looksLikePath =
                        executablePath.find_first_of("/\\") !=
                        std::string::npos;
                    const bool hasExpansionOrGlob =
                        executablePath.find_first_of("$`~*?[]{}") !=
                        std::string::npos;
                    if (looksLikePath && !executablePath.empty() &&
                        !hasExpansionOrGlob)
                    {
                        ProcessLaunch launch;
                        launch.executablePath = executablePath;
                        std::vector<std::string> arguments;
                        std::set<std::string> redirectedStreams;
                        bool validRedirections = true;
                        for (std::size_t i = executableIndex + 1;
                             i < tokens.size();
                             ++i)
                        {
                            const std::string &token = tokens[i];
                            if (!isRedirectionToken(token))
                            {
                                arguments.push_back(token);
                                continue;
                            }

                            if ((token == "<" &&
                                 fileKind != BuildInvocationFileKind::Shell) ||
                                i + 1 >= tokens.size() ||
                                isRedirectionToken(tokens[i + 1]))
                            {
                                validRedirections = false;
                                break;
                            }

                            ProcessFileAccess access;
                            if (token == "<")
                            {
                                access.kind = "STDIN_FROM";
                                access.mode = "READ";
                            }
                            else if (token == "2>" || token == "2>>")
                            {
                                access.kind = "STDERR_TO";
                                access.mode =
                                    token == "2>>" ? "APPEND" : "TRUNCATE";
                            }
                            else
                            {
                                access.kind = "STDOUT_TO";
                                access.mode =
                                    token == ">>" || token == "1>>"
                                        ? "APPEND"
                                        : "TRUNCATE";
                            }
                            access.path = tokens[++i];
                            if (access.path.empty())
                            {
                                validRedirections = false;
                                break;
                            }
                            if (!redirectedStreams.insert(access.kind).second)
                            {
                                validRedirections = false;
                                break;
                            }
                            launch.fileAccesses.push_back(std::move(access));
                        }
                        launch.arguments = std::move(arguments);
                        launch.line = lineNumber;
                        const bool dynamicArgument = std::any_of(
                            launch.arguments.begin(),
                            launch.arguments.end(),
                            [](const std::string &argument) {
                                return argument.find_first_of(
                                           "$`~*?[]{}") !=
                                       std::string::npos;
                            });
                        const bool dynamicAccessPath = std::any_of(
                            launch.fileAccesses.begin(),
                            launch.fileAccesses.end(),
                            [](const ProcessFileAccess &access) {
                                return access.path.find_first_of(
                                           "$`~*?[]{}") !=
                                       std::string::npos;
                            });
                        if (!dynamicArgument && !dynamicAccessPath &&
                            validRedirections)
                        {
                            addOperandAccesses(launch);
                            launches.push_back(std::move(launch));
                        }
                    }
                }
            }
        }

        if (newline == std::string::npos)
            break;
        position = newline + 1;
        ++lineNumber;
    }

    return launches;
}
