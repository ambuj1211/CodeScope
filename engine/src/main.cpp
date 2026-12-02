#include <fstream>
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <limits>
#include <memory>
#include <openssl/evp.h>
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <chrono>
#include <ctime>
#include <sstream>
#include <iomanip>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "cpp_parser.hpp"
#include "graph_queries.hpp"
#include "cmake_target_parser.hpp"
#include "build_invocation_parser.hpp"
#include <sqlite3.h>

namespace fs = std::filesystem;

const std::set<std::string> IGNORED_DIRS = {
    ".git", ".vscode", ".codescope", "node_modules",
    "build", "dist", "target", ".venv", "vendor", "out"};

std::string detectLanguage(const fs::path &path)
{
    static const std::map<std::string, std::string> languages = {
        {".c", "C"}, {".h", "C/C++ Header"}, {".cpp", "C++"}, {".cc", "C++"}, {".cxx", "C++"}, {".hpp", "C++"}, {".ts", "TypeScript"}, {".tsx", "TypeScript"}, {".mts", "TypeScript"}, {".cts", "TypeScript"}, {".js", "JavaScript"}, {".jsx", "JavaScript"}, {".mjs", "JavaScript"}, {".cjs", "JavaScript"}, {".py", "Python"}, {".pyi", "Python"}, {".java", "Java"}, {".go", "Go"}, {".cs", "C#"}, {".rs", "Rust"}, {".pl", "Perl"}, {".pm", "Perl"}, {".php", "PHP"}, {".rb", "Ruby"}, {".swift", "Swift"}, {".kt", "Kotlin"}, {".sh", "Shell"}, {".ps1", "PowerShell"}, {".psm1", "PowerShell"}, {".psd1", "PowerShell"}};

    auto it = languages.find(path.extension().string());
    return it == languages.end() ? "Unknown" : it->second;
}

fs::path fromUtf8(const std::string &value)
{
    return fs::path(
        std::u8string(value.begin(), value.end()));
}

std::string toUtf8(const fs::path &path)
{
    const auto value = path.u8string();
    return std::string(value.begin(), value.end());
}

struct RelativePathLess
{
    bool operator()(const std::string &left, const std::string &right) const
    {
#ifdef _WIN32
        const std::wstring leftWide = fromUtf8(left).native();
        const std::wstring rightWide = fromUtf8(right).native();
        const int result = CompareStringOrdinal(
            leftWide.c_str(), static_cast<int>(leftWide.size()),
            rightWide.c_str(), static_cast<int>(rightWide.size()), TRUE);
        if (result == 0)
            throw std::runtime_error("Comparing workspace paths failed");
        return result == CSTR_LESS_THAN;
#else
        return left < right;
#endif
    }
};

std::string sha256File(const fs::path &filePath)
{
    std::ifstream input(filePath, std::ios::binary);

    if (!input)
    {
        throw std::runtime_error(
            "Cannot open file for hashing: " + toUtf8(filePath));
    }

    using EvpContext =
        std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;

    EvpContext context(EVP_MD_CTX_new(), EVP_MD_CTX_free);

    if (!context)
    {
        throw std::runtime_error("Cannot create SHA-256 context");
    }

    if (EVP_DigestInit_ex(
            context.get(), EVP_sha256(), nullptr) != 1)
    {
        throw std::runtime_error("SHA-256 initialization failed");
    }

    std::array<char, 65536> buffer{};

    while (input)
    {
        input.read(buffer.data(), buffer.size());

        const std::streamsize bytesRead = input.gcount();

        if (bytesRead > 0)
        {
            if (EVP_DigestUpdate(
                    context.get(),
                    buffer.data(),
                    static_cast<size_t>(bytesRead)) != 1)
            {
                throw std::runtime_error("SHA-256 update failed");
            }
        }
    }

    if (!input.eof())
    {
        throw std::runtime_error(
            "Error reading file for hashing: " + toUtf8(filePath));
    }

    std::array<unsigned char, EVP_MAX_MD_SIZE> digest{};
    unsigned int digestLength = 0;

    if (EVP_DigestFinal_ex(
            context.get(),
            digest.data(),
            &digestLength) != 1)
    {
        throw std::runtime_error("SHA-256 finalization failed");
    }

    std::ostringstream result;
    result << std::hex << std::setfill('0');

    for (unsigned int i = 0; i < digestLength; ++i)
    {
        result << std::setw(2)
               << static_cast<unsigned int>(digest[i]);
    }

    return result.str();
}

std::string escapeJson(const std::string &value)
{
    std::string result;

    for (unsigned char ch : value)
    {
        switch (ch)
        {
        case '"':
            result += "\\\"";
            break;
        case '\\':
            result += "\\\\";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default:
            if (ch < 0x20)
            {
                const char hex[] = "0123456789abcdef";
                result += "\\u00";
                result += hex[ch >> 4];
                result += hex[ch & 0x0f];
            }
            else
            {
                result += static_cast<char>(ch);
            }
        }
    }

    return result;
}

void executeSql(sqlite3 *db, const char *sql);

std::size_t parseQueryLimit(const std::string &value, bool allowZero)
{
    unsigned long long parsed = 0;
    const char *begin = value.data();
    const char *end = begin + value.size();
    const auto result = std::from_chars(begin, end, parsed);
    if (result.ec != std::errc{} || result.ptr != end ||
        (!allowZero && parsed == 0) ||
        parsed > std::numeric_limits<std::size_t>::max())
    {
        throw std::invalid_argument("Invalid graph query limit: " + value);
    }

    return static_cast<std::size_t>(parsed);
}

std::vector<std::string> parseGraphFilterList(const std::string &value)
{
    if (value == "-")
        return {};
    if (value.empty())
        throw std::invalid_argument("Graph filters cannot be empty");

    std::vector<std::string> filters;
    std::size_t start = 0;
    while (start <= value.size())
    {
        const std::size_t comma = value.find(',', start);
        const std::size_t end =
            comma == std::string::npos ? value.size() : comma;
        std::size_t first = start;
        std::size_t last = end;
        while (first < last &&
               std::isspace(static_cast<unsigned char>(value[first])))
            ++first;
        while (last > first &&
               std::isspace(static_cast<unsigned char>(value[last - 1])))
            --last;
        if (first == last)
            throw std::invalid_argument(
                "Graph filter lists cannot contain empty values");
        filters.push_back(value.substr(first, last - first));
        if (comma == std::string::npos)
            break;
        start = comma + 1;
    }

    std::sort(filters.begin(), filters.end());
    filters.erase(std::unique(filters.begin(), filters.end()), filters.end());
    return filters;
}

struct GraphImpactProfile
{
    std::string name;
    std::string rootType;
    UnifiedGraphFilters filters;
};

struct UnifiedGraphImpactEvidence
{
    std::string status = "unavailable";
    std::string analysisRunStatus = "not_checked";
    long long unparsedSourceFiles = 0;
    long long unresolvedFileDependencies = 0;
    long long unresolvedBuildTargetSources = 0;
    long long unresolvedProcessFileAccesses = 0;
    long long callSiteResolutionUnavailable = 0;
    long long inheritanceResolutionUnavailable = 0;
    long long symbolReferenceResolutionUnavailable = 0;
    bool unclassifiedEdgeKinds = false;
};

GraphImpactProfile parseGraphImpactProfile(const std::string &value)
{
    if (value == "file-dependents")
        return {value, "FILE", {{"FILE"}, {"INCLUDES"}}};
    if (value == "symbol-dependents")
        return {
            value,
            "SYMBOL",
            {{"SYMBOL"}, {"CALLS", "INHERITS", "REFERENCES"}}};
    if (value == "callers")
        return {value, "SYMBOL", {{"SYMBOL"}, {"CALLS"}}};
    if (value == "subclasses")
        return {value, "SYMBOL", {{"SYMBOL"}, {"INHERITS"}}};
    if (value == "build-targets")
        return {
            value,
            "FILE",
            {{"BUILD_TARGET", "BUILD_TARGET_SOURCE"},
             {"DECLARES_SOURCE", "RESOLVES_TO_FILE"}}};
    if (value == "process-impact")
        return {
            value,
            "FILE",
            {{"BUILD_TARGET",
              "BUILD_TARGET_SOURCE",
              "PROCESS_LAUNCH"},
             {"DECLARES_SOURCE",
              "RESOLVES_TO_FILE",
              "LAUNCHES_TARGET"}}};
    throw std::invalid_argument(
        "Invalid impact profile: expected file-dependents, "
        "symbol-dependents, callers, subclasses, build-targets, "
        "or process-impact");
}

UnifiedGraphDirection parseUnifiedGraphDirection(const std::string &value)
{
    if (value == "outgoing")
        return UnifiedGraphDirection::OUTGOING;
    if (value == "incoming")
        return UnifiedGraphDirection::INCOMING;
    throw std::invalid_argument(
        "Invalid graph direction: expected outgoing or incoming");
}

const char *unifiedGraphDirectionName(UnifiedGraphDirection direction)
{
    return direction == UnifiedGraphDirection::OUTGOING
               ? "outgoing"
               : "incoming";
}

void printStringArrayJson(const std::vector<std::string> &values)
{
    std::cout << "[";
    bool first = true;
    for (const std::string &value : values)
    {
        if (!first)
            std::cout << ",";
        first = false;
        std::cout << "\"" << escapeJson(value) << "\"";
    }
    std::cout << "]";
}

void printUnifiedGraphFiltersJson(const UnifiedGraphFilters &filters)
{
    std::cout << ",\"nodeTypes\":";
    printStringArrayJson(filters.nodeTypes);
    std::cout << ",\"edgeKinds\":";
    printStringArrayJson(filters.edgeKinds);
}

void printUnifiedGraphNodesJson(
    const std::vector<UnifiedGraphNode> &nodes)
{
    std::cout << "[";
    bool first = true;
    for (const UnifiedGraphNode &node : nodes)
    {
        if (!first)
            std::cout << ",";
        first = false;
        std::cout << "{\"id\":\"" << escapeJson(node.id)
                  << "\",\"type\":\"" << escapeJson(node.type)
                  << "\",\"kind\":\"" << escapeJson(node.kind)
                  << "\",\"label\":\"" << escapeJson(node.label)
                  << "\",\"path\":\"" << escapeJson(node.path) << "\"}";
    }
    std::cout << "]";
}

void printUnifiedGraphImpactNodesJson(
    const std::vector<UnifiedGraphImpactNode> &nodes)
{
    std::cout << "[";
    bool first = true;
    for (const UnifiedGraphImpactNode &impact : nodes)
    {
        if (!first)
            std::cout << ",";
        first = false;
        const UnifiedGraphNode &node = impact.node;
        std::cout << "{\"id\":\"" << escapeJson(node.id)
                  << "\",\"type\":\"" << escapeJson(node.type)
                  << "\",\"kind\":\"" << escapeJson(node.kind)
                  << "\",\"label\":\"" << escapeJson(node.label)
                  << "\",\"path\":\"" << escapeJson(node.path)
                  << "\",\"depth\":" << impact.depth << "}";
    }
    std::cout << "]";
}

void printUnifiedGraphEdgesJson(
    const std::vector<UnifiedGraphEdge> &edges)
{
    std::cout << "[";
    bool first = true;
    for (const UnifiedGraphEdge &edge : edges)
    {
        if (!first)
            std::cout << ",";
        first = false;
        std::cout << "{\"id\":\"" << escapeJson(edge.id)
                  << "\",\"kind\":\"" << escapeJson(edge.kind)
                  << "\",\"sourceId\":\"" << escapeJson(edge.sourceId)
                  << "\",\"targetId\":\"" << escapeJson(edge.targetId)
                  << "\"}";
    }
    std::cout << "]";
}

void printDependentsJson(
    const std::string &rootId,
    std::size_t maxDepth,
    std::size_t maxNodes,
    const DependentsQueryResult &result)
{
    std::cout << "{\"query\":\"dependents\",\"status\":\""
              << (result.rootFound ? "ok" : "not_found")
              << "\",\"root\":\"" << escapeJson(rootId)
              << "\",\"maxDepth\":" << maxDepth
              << ",\"maxNodes\":" << maxNodes
              << ",\"truncated\":"
              << (result.truncated ? "true" : "false")
              << ",\"nodes\":[";

    bool first = true;
    for (const GraphQueryNode &node : result.nodes)
    {
        if (!first)
            std::cout << ",";
        first = false;
        std::cout << "{\"id\":\"" << escapeJson(node.id)
                  << "\",\"kind\":\"" << escapeJson(node.kind)
                  << "\",\"qualifiedName\":\""
                  << escapeJson(node.qualifiedName)
                  << "\",\"depth\":" << node.depth << "}";
    }

    std::cout << "],\"edges\":[";
    first = true;
    for (const GraphQueryEdge &edge : result.edges)
    {
        if (!first)
            std::cout << ",";
        first = false;
        std::cout << "{\"id\":\"" << escapeJson(edge.id)
                  << "\",\"kind\":\"" << escapeJson(edge.kind)
                  << "\",\"sourceId\":\"" << escapeJson(edge.sourceId)
                  << "\",\"targetId\":\"" << escapeJson(edge.targetId)
                  << "\"}";
    }
    std::cout << "]}\n";
}

void printCyclesJson(
    std::size_t maxNodes,
    const CyclesQueryResult &result)
{
    std::cout << "{\"query\":\"cycles\",\"status\":\"ok\""
              << ",\"maxNodes\":" << maxNodes
              << ",\"truncated\":"
              << (result.truncated ? "true" : "false")
              << ",\"cycles\":[";

    bool firstCycle = true;
    for (const std::vector<std::string> &cycle : result.cycles)
    {
        if (!firstCycle)
            std::cout << ",";
        firstCycle = false;
        std::cout << "[";

        bool firstNode = true;
        for (const std::string &nodeId : cycle)
        {
            if (!firstNode)
                std::cout << ",";
            firstNode = false;
            std::cout << "\"" << escapeJson(nodeId) << "\"";
        }
        std::cout << "]";
    }
    std::cout << "]}\n";
}

void printUnifiedTraversalJson(
    long long projectId,
    const std::string &rootId,
    UnifiedGraphDirection direction,
    std::size_t maxDepth,
    std::size_t maxNodes,
    std::size_t maxEdges,
    const UnifiedGraphFilters &filters,
    const UnifiedGraphTraversalResult &result)
{
    std::cout << "{\"query\":\"graph-traverse\",\"status\":\""
              << (result.rootFound ? "ok" : "not_found")
              << "\",\"projectId\":" << projectId
              << ",\"root\":\"" << escapeJson(rootId)
              << "\",\"direction\":\""
              << unifiedGraphDirectionName(direction)
              << "\",\"maxDepth\":" << maxDepth
              << ",\"maxNodes\":" << maxNodes
              << ",\"maxEdges\":" << maxEdges;
    printUnifiedGraphFiltersJson(filters);
    std::cout << ",\"truncated\":"
              << (result.truncated ? "true" : "false")
              << ",\"nodes\":";
    printUnifiedGraphNodesJson(result.nodes);
    std::cout << ",\"edges\":";
    printUnifiedGraphEdgesJson(result.edges);
    std::cout << "}\n";
}

void printUnifiedPathJson(
    long long projectId,
    const std::string &sourceId,
    const std::string &targetId,
    UnifiedGraphDirection direction,
    std::size_t maxDepth,
    std::size_t maxNodes,
    std::size_t maxEdges,
    const UnifiedGraphFilters &filters,
    const UnifiedGraphPathResult &result)
{
    const char *status = "unreachable";
    if (!result.sourceFound || !result.targetFound)
        status = "not_found";
    else if (result.found)
        status = "found";
    else if (result.truncated)
        status = "truncated";

    std::cout << "{\"query\":\"graph-path\",\"status\":\"" << status
              << "\",\"projectId\":" << projectId
              << ",\"source\":\"" << escapeJson(sourceId)
              << "\",\"target\":\"" << escapeJson(targetId)
              << "\",\"direction\":\""
              << unifiedGraphDirectionName(direction)
              << "\",\"sourceFound\":"
              << (result.sourceFound ? "true" : "false")
              << ",\"targetFound\":"
              << (result.targetFound ? "true" : "false")
              << ",\"pathFound\":" << (result.found ? "true" : "false")
              << ",\"maxDepth\":" << maxDepth
              << ",\"maxNodes\":" << maxNodes
              << ",\"maxEdges\":" << maxEdges;
    printUnifiedGraphFiltersJson(filters);
    std::cout << ",\"truncated\":"
              << (result.truncated ? "true" : "false")
              << ",\"nodes\":";
    printUnifiedGraphNodesJson(result.nodes);
    std::cout << ",\"edges\":";
    printUnifiedGraphEdgesJson(result.edges);
    std::cout << "}\n";
}

void printUnifiedImpactJson(
    long long projectId,
    const std::string &rootId,
    const std::string &profileName,
    std::size_t maxDepth,
    std::size_t maxNodes,
    std::size_t maxEdges,
    const UnifiedGraphFilters &filters,
    const UnifiedGraphImpactEvidence &evidence,
    const std::vector<UnifiedGraphImpactPath> &targetPaths,
    const UnifiedGraphProcessImpactPathResult &processPaths,
    const UnifiedGraphImpactResult &result)
{
    std::cout << "{\"query\":\"graph-impact\",\"status\":\""
              << (result.rootFound ? "ok" : "not_found")
              << "\",\"projectId\":" << projectId
              << ",\"root\":\"" << escapeJson(rootId)
              << "\",\"profile\":\"" << escapeJson(profileName)
              << "\",\"maxDepth\":" << maxDepth
              << ",\"maxNodes\":" << maxNodes
              << ",\"maxEdges\":" << maxEdges;
    printUnifiedGraphFiltersJson(filters);
    std::cout << ",\"truncated\":"
              << (result.truncated ? "true" : "false")
              << ",\"evidence\":{\"status\":\""
              << escapeJson(evidence.status)
              << "\",\"scope\":\"project_indexed_static\""
              << ",\"analysisRunStatus\":\""
              << escapeJson(evidence.analysisRunStatus)
              << "\",\"unparsedSourceFiles\":"
              << evidence.unparsedSourceFiles
              << ",\"unresolvedFileDependencies\":"
              << evidence.unresolvedFileDependencies
              << ",\"unresolvedBuildTargetSources\":"
              << evidence.unresolvedBuildTargetSources
              << ",\"unresolvedProcessFileAccesses\":"
              << evidence.unresolvedProcessFileAccesses
              << ",\"callSiteResolutionUnavailable\":"
              << evidence.callSiteResolutionUnavailable
              << ",\"inheritanceResolutionUnavailable\":"
              << evidence.inheritanceResolutionUnavailable
              << ",\"symbolReferenceResolutionUnavailable\":"
              << evidence.symbolReferenceResolutionUnavailable
              << ",\"unclassifiedEdgeKinds\":"
              << (evidence.unclassifiedEdgeKinds ? "true" : "false")
              << "}";
    if (profileName == "build-targets")
    {
        std::cout << ",\"targetPaths\":[";
        bool firstPath = true;
        for (const UnifiedGraphImpactPath &path : targetPaths)
        {
            if (!firstPath)
                std::cout << ',';
            firstPath = false;
            std::cout << "{\"targetId\":\""
                      << escapeJson(path.target.id)
                      << "\",\"depth\":" << path.depth << ",\"nodes\":";
            printUnifiedGraphNodesJson(path.nodes);
            std::cout << ",\"edges\":";
            printUnifiedGraphEdgesJson(path.edges);
            std::cout << '}';
        }
        std::cout << ']';
    }
    if (profileName == "process-impact")
    {
        std::cout << ",\"processPaths\":[";
        bool firstPath = true;
        for (const UnifiedGraphProcessImpactPath &path : processPaths.paths)
        {
            if (!firstPath)
                std::cout << ',';
            firstPath = false;
            std::cout << "{\"launchId\":\""
                      << escapeJson(path.launchId)
                      << "\",\"accessId\":";
            if (path.accessId.empty())
                std::cout << "null";
            else
                std::cout << '"' << escapeJson(path.accessId) << '"';
            std::cout << ",\"fileId\":";
            if (path.fileId.empty())
                std::cout << "null";
            else
                std::cout << '"' << escapeJson(path.fileId) << '"';
            std::cout << ",\"fileResolution\":\""
                      << escapeJson(path.fileResolution) << "\",\"nodes\":";
            printUnifiedGraphNodesJson(path.nodes);
            std::cout << ",\"edges\":";
            printUnifiedGraphEdgesJson(path.edges);
            std::cout << '}';
        }
        std::cout << ']';
    }
    std::cout << ",\"direct\":";
    printUnifiedGraphImpactNodesJson(result.directImpacts);
    std::cout << ",\"indirect\":";
    printUnifiedGraphImpactNodesJson(result.indirectImpacts);
    std::cout << ",\"edges\":";
    printUnifiedGraphEdgesJson(result.edges);
    std::cout << "}\n";
}

void printUnifiedCyclesJson(
    long long projectId,
    std::size_t maxNodes,
    std::size_t maxEdges,
    const UnifiedGraphFilters &filters,
    const UnifiedGraphCyclesResult &result)
{
    std::cout << "{\"query\":\"graph-cycles\",\"status\":\"ok\""
              << ",\"projectId\":" << projectId
              << ",\"maxNodes\":" << maxNodes
              << ",\"maxEdges\":" << maxEdges;
    printUnifiedGraphFiltersJson(filters);
    std::cout << ",\"truncated\":"
              << (result.truncated ? "true" : "false")
              << ",\"cycles\":[";
    bool firstCycle = true;
    for (const std::vector<std::string> &cycle : result.cycles)
    {
        if (!firstCycle)
            std::cout << ",";
        firstCycle = false;
        printStringArrayJson(cycle);
    }
    std::cout << "]}\n";
}

int runGraphQuery(int argc, char *argv[])
{
    const std::string command = argv[1];
    const bool isDependents = command == "--dependents";
    const int expectedArgc = isDependents ? 6 : 4;
    if (argc != expectedArgc)
    {
        std::cerr
            << "Usage: codescope-engine --dependents <workspace-path> "
            << "<symbol-id> <max-depth> <max-nodes>\n"
            << "   or: codescope-engine --cycles <workspace-path> "
            << "<max-nodes>\n"
            << "   or: codescope-engine --graph-traverse <workspace-path> "
            << "<root-id> <outgoing|incoming> <max-depth> <max-nodes> "
            << "<max-edges> <node-types|-> <edge-kinds|->\n"
            << "   or: codescope-engine --graph-path <workspace-path> "
            << "<source-id> <target-id> <outgoing|incoming> <max-depth> "
            << "<max-nodes> <max-edges> <node-types|-> <edge-kinds|->\n"
            << "   or: codescope-engine --graph-cycles <workspace-path> "
            << "<max-nodes> <max-edges> <node-types|-> <edge-kinds|->\n"
            << "   or: codescope-engine --graph-impact <workspace-path> "
            << "<root-id> <max-depth> <max-nodes> <max-edges> "
            << "<node-types|-> <edge-kinds|->\n";
        return 1;
    }

    sqlite3 *db = nullptr;
    bool transactionStarted = false;
    try
    {
        const fs::path workspace = fromUtf8(argv[2]);
        if (!fs::exists(workspace) || !fs::is_directory(workspace))
            throw std::runtime_error("Invalid workspace directory");

        const fs::path canonicalWorkspace = fs::canonical(workspace);
        const fs::path databasePath =
            canonicalWorkspace / ".codescope" / "index.db";
        const std::string databasePathUtf8 = toUtf8(databasePath);

        const int openResult = sqlite3_open_v2(
            databasePathUtf8.c_str(),
            &db,
            SQLITE_OPEN_READONLY,
            nullptr);
        if (openResult != SQLITE_OK)
        {
            const std::string message =
                db ? sqlite3_errmsg(db) : "could not allocate database";
            throw std::runtime_error(
                "Opening CodeScope database failed: " + message);
        }

        executeSql(db, "BEGIN;");
        transactionStarted = true;

        if (isDependents)
        {
            const std::string rootId = argv[3];
            const std::size_t maxDepth =
                parseQueryLimit(argv[4], true);
            const std::size_t maxNodes =
                parseQueryLimit(argv[5], false);
            const DependentsQueryResult result =
                queryDependents(db, rootId, maxDepth, maxNodes);
            printDependentsJson(rootId, maxDepth, maxNodes, result);
        }
        else
        {
            const std::size_t maxNodes =
                parseQueryLimit(argv[3], false);
            const CyclesQueryResult result = queryCycles(db, maxNodes);
            printCyclesJson(maxNodes, result);
        }

        executeSql(db, "COMMIT;");
        transactionStarted = false;

        const int closeResult = sqlite3_close(db);
        db = nullptr;
        if (closeResult != SQLITE_OK)
            throw std::runtime_error("Closing graph query database failed");
        return 0;
    }
    catch (const std::exception &error)
    {
        if (transactionStarted && db)
            sqlite3_exec(db, "ROLLBACK;", nullptr, nullptr, nullptr);
        if (db)
            sqlite3_close(db);
        std::cerr << "CodeScope graph query error: "
                  << error.what() << '\n';
        return 3;
    }
}

void checkSqlite(int result, sqlite3 *db, const std::string &operation)
{
    if (result != SQLITE_OK &&
        result != SQLITE_DONE &&
        result != SQLITE_ROW)
    {
        throw std::runtime_error(
            operation + ": " + sqlite3_errmsg(db));
    }
}

void executeSql(sqlite3 *db, const char *sql)
{
    char *errorMessage = nullptr;

    const int result = sqlite3_exec(
        db, sql, nullptr, nullptr, &errorMessage);

    if (result != SQLITE_OK)
    {
        std::string message =
            errorMessage ? errorMessage : sqlite3_errmsg(db);

        sqlite3_free(errorMessage);
        throw std::runtime_error("SQLite error: " + message);
    }
}

class Statement
{
public:
    sqlite3_stmt *handle = nullptr;

    Statement(sqlite3 *db, const char *sql)
    {
        checkSqlite(
            sqlite3_prepare_v2(db, sql, -1, &handle, nullptr),
            db,
            "Preparing SQL statement");
    }

    ~Statement()
    {
        if (handle)
        {
            sqlite3_finalize(handle);
        }
    }

    Statement(const Statement &) = delete;
    Statement &operator=(const Statement &) = delete;
};

std::string currentTimestamp()
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t time = std::chrono::system_clock::to_time_t(now);

    std::tm utcTime{};
    gmtime_s(&utcTime, &time);

    std::ostringstream output;
    output << std::put_time(&utcTime, "%Y-%m-%dT%H:%M:%SZ");
    return output.str();
}

long long getLastModified(const fs::path &path)
{
    const auto fileTime = fs::last_write_time(path);

    const auto systemTime =
        std::chrono::time_point_cast<std::chrono::system_clock::duration>(
            fileTime - fs::file_time_type::clock::now() + std::chrono::system_clock::now());

    return std::chrono::duration_cast<std::chrono::seconds>(
               systemTime.time_since_epoch())
        .count();
}

long long getProjectId(sqlite3 *db, const std::string &rootPath,
                       const std::string &projectName)
{
    {
        Statement insert(db,
                         "INSERT INTO projects "
                         "(root_path, project_name, created_at, updated_at) "
                         "VALUES (?, ?, ?, ?) "
                         "ON CONFLICT(root_path) DO NOTHING;");

        const std::string timestamp = currentTimestamp();

        sqlite3_bind_text(insert.handle, 1, rootPath.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert.handle, 2, projectName.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert.handle, 3, timestamp.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert.handle, 4, timestamp.c_str(), -1, SQLITE_TRANSIENT);

        checkSqlite(sqlite3_step(insert.handle), db, "Saving project");
    }

    Statement select(db,
                     "SELECT id FROM projects WHERE root_path = ?;");

    sqlite3_bind_text(select.handle, 1, rootPath.c_str(), -1, SQLITE_TRANSIENT);

    const int result = sqlite3_step(select.handle);
    checkSqlite(result, db, "Reading project ID");

    if (result != SQLITE_ROW)
    {
        throw std::runtime_error("Could not retrieve project ID");
    }

    return sqlite3_column_int64(select.handle, 0);
}

long long readProjectId(sqlite3 *db, const std::string &rootPath)
{
    Statement select(db, "SELECT id FROM projects WHERE root_path = ?;");
    checkSqlite(
        sqlite3_bind_text(
            select.handle, 1, rootPath.c_str(), -1, SQLITE_TRANSIENT),
        db,
        "Binding graph query project path");
    const int result = sqlite3_step(select.handle);
    checkSqlite(result, db, "Reading graph query project ID");
    if (result != SQLITE_ROW)
        throw std::runtime_error("Workspace has not been indexed");

    const long long projectId = sqlite3_column_int64(select.handle, 0);
    if (projectId <= 0)
        throw std::runtime_error("Indexed workspace has an invalid project ID");
    return projectId;
}

void createSchema(sqlite3 *db)
{
    executeSql(db, R"sql(
        CREATE TABLE IF NOT EXISTS projects (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            root_path TEXT NOT NULL UNIQUE,
            project_name TEXT NOT NULL,
            created_at TEXT NOT NULL,
            updated_at TEXT NOT NULL
        );

        CREATE TABLE IF NOT EXISTS files (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            project_id INTEGER NOT NULL,
            relative_path TEXT NOT NULL,
            extension TEXT,
            language TEXT NOT NULL,
            file_size INTEGER NOT NULL,
            last_modified INTEGER NOT NULL,
            indexed_at TEXT NOT NULL,
            content_hash TEXT NOT NULL DEFAULT '',
            cpp_parse_hash TEXT NOT NULL DEFAULT '',
            UNIQUE(project_id, relative_path),
            FOREIGN KEY(project_id) REFERENCES projects(id)
                ON DELETE CASCADE
        );

        CREATE TABLE IF NOT EXISTS symbols (
            id TEXT PRIMARY KEY NOT NULL,
            file_id INTEGER NOT NULL,
            kind TEXT NOT NULL,
            name TEXT NOT NULL,
            qualified_name TEXT NOT NULL,
            signature TEXT NOT NULL,
            matching_signature TEXT NOT NULL DEFAULT '',
            is_definition INTEGER NOT NULL DEFAULT 0,
            access TEXT NOT NULL,
            start_line INTEGER NOT NULL,
            start_column INTEGER NOT NULL,
            end_line INTEGER NOT NULL,
            end_column INTEGER NOT NULL,
            FOREIGN KEY(file_id) REFERENCES files(id)
                ON DELETE CASCADE
        );

        CREATE INDEX IF NOT EXISTS idx_symbols_file_id
            ON symbols(file_id);
        CREATE INDEX IF NOT EXISTS idx_symbols_qualified_name
            ON symbols(qualified_name);

        CREATE TABLE IF NOT EXISTS relationships (
            id TEXT PRIMARY KEY NOT NULL,
            file_id INTEGER NOT NULL,
            kind TEXT NOT NULL,
            source_symbol_id TEXT NOT NULL,
            target_symbol_id TEXT NOT NULL,
            FOREIGN KEY(file_id) REFERENCES files(id)
                ON DELETE CASCADE,
            FOREIGN KEY(source_symbol_id) REFERENCES symbols(id)
                ON DELETE CASCADE,
            FOREIGN KEY(target_symbol_id) REFERENCES symbols(id)
                ON DELETE CASCADE
        );

        CREATE INDEX IF NOT EXISTS idx_relationships_file_id
            ON relationships(file_id);
        CREATE INDEX IF NOT EXISTS idx_relationships_source_symbol_id
            ON relationships(source_symbol_id);
        CREATE INDEX IF NOT EXISTS idx_relationships_target_symbol_id
            ON relationships(target_symbol_id);

        CREATE TABLE IF NOT EXISTS analysis_runs (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            project_id INTEGER NOT NULL,
            started_at TEXT NOT NULL,
            completed_at TEXT,
            total_files INTEGER NOT NULL DEFAULT 0,
            status TEXT NOT NULL,
            FOREIGN KEY(project_id) REFERENCES projects(id)
                ON DELETE CASCADE
        );
    )sql");
}

bool tableHasColumn(
    sqlite3 *db,
    const std::string &tableName,
    const std::string &columnName)
{
    Statement statement(
        db, ("PRAGMA table_info(" + tableName + ");").c_str());
    int result = SQLITE_OK;
    while ((result = sqlite3_step(statement.handle)) == SQLITE_ROW)
    {
        const auto *columnNameValue =
            reinterpret_cast<const char *>(
                sqlite3_column_text(statement.handle, 1));

        if (columnNameValue &&
            columnName == columnNameValue)
            return true;
    }

    checkSqlite(result, db, "Reading table columns");
    return false;
}

bool ensureColumn(
    sqlite3 *db,
    const std::string &tableName,
    const std::string &columnName,
    const std::string &definition)
{
    if (tableHasColumn(db, tableName, columnName))
        return false;

    executeSql(
        db,
        ("ALTER TABLE " + tableName + " ADD COLUMN " + definition + ";")
            .c_str());
    return true;
}

void migrateToVersionOne(sqlite3 *db)
{
    createSchema(db);

    ensureColumn(
        db,
        "files",
        "content_hash",
        "content_hash TEXT NOT NULL DEFAULT ''");
    ensureColumn(
        db,
        "files",
        "cpp_parse_hash",
        "cpp_parse_hash TEXT NOT NULL DEFAULT ''");

    const bool matchingSignatureAdded = ensureColumn(
        db,
        "symbols",
        "matching_signature",
        "matching_signature TEXT NOT NULL DEFAULT ''");
    const bool definitionAdded = ensureColumn(
        db,
        "symbols",
        "is_definition",
        "is_definition INTEGER NOT NULL DEFAULT 0");

    if (matchingSignatureAdded || definitionAdded)
    {
        executeSql(db, R"sql(
            UPDATE files SET cpp_parse_hash = ''
            WHERE language IN ('C++', 'C/C++ Header');
        )sql");
    }

    executeSql(db, R"sql(
        CREATE INDEX IF NOT EXISTS idx_symbols_matching
        ON symbols(qualified_name, matching_signature, is_definition);
    )sql");
}

void migrateToVersionTwo(sqlite3 *db)
{
    executeSql(db, R"sql(
        CREATE TABLE IF NOT EXISTS file_dependencies (
            id TEXT PRIMARY KEY NOT NULL,
            source_file_id INTEGER NOT NULL,
            target_file_id INTEGER,
            kind TEXT NOT NULL,
            include_path TEXT NOT NULL,
            include_style TEXT NOT NULL,
            source_line INTEGER NOT NULL,
            UNIQUE(source_file_id, kind, include_path, include_style),
            FOREIGN KEY(source_file_id) REFERENCES files(id)
                ON DELETE CASCADE,
            FOREIGN KEY(target_file_id) REFERENCES files(id)
                ON DELETE SET NULL
        );

        CREATE INDEX IF NOT EXISTS idx_file_dependencies_source
            ON file_dependencies(source_file_id);
        CREATE INDEX IF NOT EXISTS idx_file_dependencies_target
            ON file_dependencies(target_file_id);

        UPDATE files SET cpp_parse_hash = ''
        WHERE language IN ('C++', 'C/C++ Header');
    )sql");
}

void migrateToVersionThree(sqlite3 *db)
{
    executeSql(db, R"sql(
        CREATE TABLE IF NOT EXISTS call_sites (
            id TEXT PRIMARY KEY NOT NULL,
            source_file_id INTEGER NOT NULL,
            caller_symbol_id TEXT NOT NULL,
            callee_expression TEXT NOT NULL,
            argument_count INTEGER NOT NULL,
            start_line INTEGER NOT NULL,
            start_column INTEGER NOT NULL,
            FOREIGN KEY(source_file_id) REFERENCES files(id)
                ON DELETE CASCADE,
            FOREIGN KEY(caller_symbol_id) REFERENCES symbols(id)
                ON DELETE CASCADE
        );

        CREATE INDEX IF NOT EXISTS idx_call_sites_source_file
            ON call_sites(source_file_id);
        CREATE INDEX IF NOT EXISTS idx_call_sites_caller
            ON call_sites(caller_symbol_id);

        UPDATE files SET cpp_parse_hash = ''
        WHERE language IN ('C++', 'C/C++ Header');
    )sql");
}

void migrateToVersionFour(sqlite3 *db)
{
    executeSql(db, R"sql(
        CREATE TABLE IF NOT EXISTS inheritance_references (
            id TEXT PRIMARY KEY NOT NULL,
            source_file_id INTEGER NOT NULL,
            source_symbol_id TEXT NOT NULL,
            target_name TEXT NOT NULL,
            FOREIGN KEY(source_file_id) REFERENCES files(id)
                ON DELETE CASCADE,
            FOREIGN KEY(source_symbol_id) REFERENCES symbols(id)
                ON DELETE CASCADE
        );

        CREATE INDEX IF NOT EXISTS idx_inheritance_references_source
            ON inheritance_references(source_symbol_id);

        CREATE TABLE IF NOT EXISTS symbol_reference_sites (
            id TEXT PRIMARY KEY NOT NULL,
            source_file_id INTEGER NOT NULL,
            source_symbol_id TEXT NOT NULL,
            target_expression TEXT NOT NULL,
            start_line INTEGER NOT NULL,
            start_column INTEGER NOT NULL,
            FOREIGN KEY(source_file_id) REFERENCES files(id)
                ON DELETE CASCADE,
            FOREIGN KEY(source_symbol_id) REFERENCES symbols(id)
                ON DELETE CASCADE
        );

        CREATE INDEX IF NOT EXISTS idx_symbol_reference_sites_source_file
            ON symbol_reference_sites(source_file_id);
        CREATE INDEX IF NOT EXISTS idx_symbol_reference_sites_source_symbol
            ON symbol_reference_sites(source_symbol_id);

        UPDATE files SET cpp_parse_hash = ''
        WHERE language IN ('C++', 'C/C++ Header');
    )sql");
}

void migrateToVersionFive(sqlite3 *db)
{
    executeSql(db, R"sql(
        CREATE TABLE IF NOT EXISTS build_targets (
            id TEXT PRIMARY KEY NOT NULL,
            project_id INTEGER NOT NULL,
            config_file_id INTEGER NOT NULL,
            name TEXT NOT NULL,
            kind TEXT NOT NULL,
            UNIQUE(project_id, config_file_id, name, kind),
            FOREIGN KEY(project_id) REFERENCES projects(id)
                ON DELETE CASCADE,
            FOREIGN KEY(config_file_id) REFERENCES files(id)
                ON DELETE CASCADE
        );

        CREATE INDEX IF NOT EXISTS idx_build_targets_project
            ON build_targets(project_id);
        CREATE INDEX IF NOT EXISTS idx_build_targets_config
            ON build_targets(config_file_id);

        CREATE TABLE IF NOT EXISTS build_target_sources (
            id TEXT PRIMARY KEY NOT NULL,
            build_target_id TEXT NOT NULL,
            source_path TEXT NOT NULL,
            source_file_id INTEGER,
            source_line INTEGER NOT NULL,
            UNIQUE(build_target_id, source_path),
            FOREIGN KEY(build_target_id) REFERENCES build_targets(id)
                ON DELETE CASCADE,
            FOREIGN KEY(source_file_id) REFERENCES files(id)
                ON DELETE SET NULL
        );

        CREATE INDEX IF NOT EXISTS idx_build_target_sources_target
            ON build_target_sources(build_target_id);
        CREATE INDEX IF NOT EXISTS idx_build_target_sources_file
            ON build_target_sources(source_file_id);
    )sql");
}

void migrateToVersionSix(sqlite3 *db)
{
    executeSql(db, R"sql(
        CREATE TABLE IF NOT EXISTS build_invocations (
            id TEXT PRIMARY KEY NOT NULL,
            project_id INTEGER NOT NULL,
            source_file_id INTEGER NOT NULL,
            tool TEXT NOT NULL,
            build_directory TEXT NOT NULL,
            target TEXT NOT NULL,
            configuration TEXT NOT NULL,
            source_line INTEGER NOT NULL,
            FOREIGN KEY(project_id) REFERENCES projects(id)
                ON DELETE CASCADE,
            FOREIGN KEY(source_file_id) REFERENCES files(id)
                ON DELETE CASCADE
        );

        CREATE INDEX IF NOT EXISTS idx_build_invocations_project
            ON build_invocations(project_id);
        CREATE INDEX IF NOT EXISTS idx_build_invocations_source
            ON build_invocations(source_file_id);
    )sql");
}

void migrateToVersionSeven(sqlite3 *db)
{
    executeSql(db, R"sql(
        ALTER TABLE build_invocations
            ADD COLUMN output_path TEXT NOT NULL DEFAULT '';

        CREATE INDEX IF NOT EXISTS idx_build_invocations_output
            ON build_invocations(output_path);
    )sql");
}

void migrateToVersionEight(sqlite3 *db)
{
    executeSql(db, R"sql(
        ALTER TABLE build_targets
            ADD COLUMN artifact_path TEXT NOT NULL DEFAULT '';

        CREATE INDEX IF NOT EXISTS idx_build_targets_artifact
            ON build_targets(project_id, artifact_path);

        ALTER TABLE build_invocations
            ADD COLUMN build_target_id TEXT
            REFERENCES build_targets(id) ON DELETE SET NULL;

        CREATE INDEX IF NOT EXISTS idx_build_invocations_target
            ON build_invocations(build_target_id);
    )sql");
}

void migrateToVersionNine(sqlite3 *db)
{
    executeSql(db, R"sql(
        CREATE TABLE process_launches (
            id TEXT PRIMARY KEY NOT NULL,
            project_id INTEGER NOT NULL,
            source_file_id INTEGER NOT NULL,
            build_target_id TEXT NOT NULL,
            arguments_json TEXT NOT NULL,
            source_line INTEGER NOT NULL,
            FOREIGN KEY(project_id) REFERENCES projects(id)
                ON DELETE CASCADE,
            FOREIGN KEY(source_file_id) REFERENCES files(id)
                ON DELETE CASCADE,
            FOREIGN KEY(build_target_id) REFERENCES build_targets(id)
                ON DELETE CASCADE
        );

        CREATE INDEX idx_process_launches_project
            ON process_launches(project_id);
        CREATE INDEX idx_process_launches_source
            ON process_launches(source_file_id);
        CREATE INDEX idx_process_launches_target
            ON process_launches(build_target_id);
    )sql");
}

void migrateToVersionTen(sqlite3 *db)
{
    executeSql(db, R"sql(
        CREATE TABLE process_file_accesses (
            id TEXT PRIMARY KEY NOT NULL,
            project_id INTEGER NOT NULL,
            process_launch_id TEXT NOT NULL,
            file_id INTEGER,
            file_path TEXT NOT NULL,
            access_kind TEXT NOT NULL CHECK (
                access_kind IN (
                    'STDIN_FROM', 'STDOUT_TO', 'STDERR_TO',
                    'READS_FILE', 'WRITES_FILE'
                )
            ),
            access_mode TEXT NOT NULL CHECK (
                access_mode IN ('READ', 'TRUNCATE', 'APPEND', 'WRITE')
            ),
            UNIQUE(process_launch_id, access_kind, file_path, access_mode),
            FOREIGN KEY(project_id) REFERENCES projects(id)
                ON DELETE CASCADE,
            FOREIGN KEY(process_launch_id) REFERENCES process_launches(id)
                ON DELETE CASCADE,
            FOREIGN KEY(file_id) REFERENCES files(id)
                ON DELETE SET NULL
        );

        CREATE INDEX idx_process_file_accesses_project
            ON process_file_accesses(project_id);
        CREATE INDEX idx_process_file_accesses_launch
            ON process_file_accesses(process_launch_id);
        CREATE INDEX idx_process_file_accesses_file
            ON process_file_accesses(file_id);
    )sql");
}

void migrateToVersionEleven(sqlite3 *db)
{
    ensureColumn(
        db, "analysis_runs", "scan_mode",
        "scan_mode TEXT NOT NULL DEFAULT 'legacy' "
        "CHECK(scan_mode IN ('legacy', 'unverified', 'full', 'incremental'))");
}

void applySchemaMigration(sqlite3 *db, int targetVersion)
{
    switch (targetVersion)
    {
    case 1:
        migrateToVersionOne(db);
        return;
    case 2:
        migrateToVersionTwo(db);
        return;
    case 3:
        migrateToVersionThree(db);
        return;
    case 4:
        migrateToVersionFour(db);
        return;
    case 5:
        migrateToVersionFive(db);
        return;
    case 6:
        migrateToVersionSix(db);
        return;
    case 7:
        migrateToVersionSeven(db);
        return;
    case 8:
        migrateToVersionEight(db);
        return;
    case 9:
        migrateToVersionNine(db);
        return;
    case 10:
        migrateToVersionTen(db);
        return;
    case 11:
        migrateToVersionEleven(db);
        return;
    default:
        throw std::runtime_error(
            "No database migration is registered for schema version " +
            std::to_string(targetVersion));
    }
}

int getSchemaVersion(sqlite3 *db)
{
    Statement statement(db, "PRAGMA user_version;");
    const int result = sqlite3_step(statement.handle);
    checkSqlite(result, db, "Reading database schema version");

    if (result != SQLITE_ROW)
        throw std::runtime_error("Could not read database schema version");

    return sqlite3_column_int(statement.handle, 0);
}

void migrateSchema(sqlite3 *db)
{
    constexpr int currentSchemaVersion = 11;

    executeSql(db, "PRAGMA foreign_keys = ON;");
    int version = getSchemaVersion(db);

    if (version < 0)
    {
        throw std::runtime_error(
            "Database schema version cannot be negative");
    }

    if (version > currentSchemaVersion)
    {
        throw std::runtime_error(
            "Database schema version " + std::to_string(version) +
            " is newer than supported version " +
            std::to_string(currentSchemaVersion));
    }

    while (version < currentSchemaVersion)
    {
        const int targetVersion = version + 1;
        executeSql(db, "BEGIN IMMEDIATE;");

        try
        {
            applySchemaMigration(db, targetVersion);
            executeSql(
                db,
                ("PRAGMA user_version = " +
                 std::to_string(targetVersion) + ";")
                    .c_str());
            executeSql(db, "COMMIT;");
        }
        catch (const std::exception &migrationError)
        {
            try
            {
                executeSql(db, "ROLLBACK;");
            }
            catch (const std::exception &rollbackError)
            {
                throw std::runtime_error(
                    std::string(migrationError.what()) +
                    "; schema migration rollback failed: " +
                    rollbackError.what());
            }
            throw;
        }
        catch (...)
        {
            executeSql(db, "ROLLBACK;");
            throw;
        }

        version = targetVersion;
    }
}

bool hasIncrementalBaseline(sqlite3 *db, long long projectId)
{
    Statement statement(db, R"sql(
        SELECT status, scan_mode FROM analysis_runs
        WHERE project_id = ? ORDER BY id DESC LIMIT 1;
    )sql");
    sqlite3_bind_int64(statement.handle, 1, projectId);
    const int result = sqlite3_step(statement.handle);
    if (result == SQLITE_DONE)
        return false;
    checkSqlite(result, db, "Reading incremental baseline");
    const auto *status = reinterpret_cast<const char *>(
        sqlite3_column_text(statement.handle, 0));
    const auto *mode = reinterpret_cast<const char *>(
        sqlite3_column_text(statement.handle, 1));
    return status && mode && std::string(status) == "completed_clean" &&
           (std::string(mode) == "full" || std::string(mode) == "incremental");
}

long long startAnalysisRun(sqlite3 *db, long long projectId, const char *scanMode)
{
    Statement statement(db,
                        "INSERT INTO analysis_runs "
                        "(project_id, started_at, status, scan_mode) "
                        "VALUES (?, ?, 'running', ?);");

    const std::string timestamp = currentTimestamp();

    sqlite3_bind_int64(statement.handle, 1, projectId);
    sqlite3_bind_text(statement.handle, 2, timestamp.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(
        statement.handle, 3, scanMode,
        -1, SQLITE_STATIC);

    checkSqlite(sqlite3_step(statement.handle), db, "Starting analysis run");

    return sqlite3_last_insert_rowid(db);
}

enum class FileChangeStatus
{
    Unchanged,
    MetadataChanged,
    ContentChanged,
    NewFile
};

FileChangeStatus checkFileChanges(
    sqlite3 *db,
    long long projectId,
    const std::string &relativePath,
    const fs::path &filePath,
    bool forceHash,
    std::string &calculatedHash)
{
    const auto currentSize = fs::file_size(filePath);
    const auto currentModified = getLastModified(filePath);

    Statement statement(db, R"sql(
        SELECT file_size, last_modified, content_hash
        FROM files
        WHERE project_id = ?
          AND relative_path = ?;
    )sql");

    sqlite3_bind_int64(statement.handle, 1, projectId);

    sqlite3_bind_text(
        statement.handle,
        2,
        relativePath.c_str(),
        -1,
        SQLITE_TRANSIENT);

    const int result = sqlite3_step(statement.handle);

    if (result == SQLITE_DONE)
    {
        return FileChangeStatus::NewFile;
    }

    checkSqlite(result, db, "Checking existing file metadata");

    const auto storedSize = sqlite3_column_int64(statement.handle, 0);
    const auto storedModified = sqlite3_column_int64(statement.handle, 1);

    const auto *hashText =
        reinterpret_cast<const char *>(
            sqlite3_column_text(statement.handle, 2));

    const std::string storedHash = hashText ? hashText : "";

    const bool metadataMatches =
        storedSize == static_cast<sqlite3_int64>(currentSize) &&
        storedModified == currentModified;

    if (metadataMatches && !forceHash && !storedHash.empty())
    {
        return FileChangeStatus::Unchanged;
    }

    calculatedHash = sha256File(filePath);

    if (!storedHash.empty() && calculatedHash == storedHash)
    {
        return metadataMatches
                   ? FileChangeStatus::Unchanged
                   : FileChangeStatus::MetadataChanged;
    }

    return FileChangeStatus::ContentChanged;
}

void saveFile(sqlite3 *db, long long projectId,
              const fs::path &workspace,
              const fs::path &filePath,
              const std::string &contentHash)
{
    std::string relativePath =
        toUtf8(fs::relative(filePath, workspace));
    std::replace(
        relativePath.begin(),
        relativePath.end(),
        '\\',
        '/');

    const std::string extension = toUtf8(filePath.extension());
    const std::string language = detectLanguage(filePath);

    const auto fileSize = fs::file_size(filePath);
    const auto modified = getLastModified(filePath);
    const std::string indexedAt = currentTimestamp();

    Statement statement(db, R"sql(
    INSERT INTO files (
        project_id, relative_path, extension, language,
        file_size, last_modified, indexed_at, content_hash
    )
    VALUES (?, ?, ?, ?, ?, ?, ?, ?)
    ON CONFLICT(project_id, relative_path) DO UPDATE SET
        extension = excluded.extension,
        language = excluded.language,
        file_size = excluded.file_size,
        last_modified = excluded.last_modified,
        indexed_at = excluded.indexed_at,
        content_hash = excluded.content_hash;
)sql");

    sqlite3_bind_int64(statement.handle, 1, projectId);
    sqlite3_bind_text(statement.handle, 2, relativePath.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement.handle, 3, extension.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement.handle, 4, language.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(statement.handle, 5, static_cast<sqlite3_int64>(fileSize));
    sqlite3_bind_int64(statement.handle, 6, modified);
    sqlite3_bind_text(statement.handle, 7, indexedAt.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement.handle, 8, contentHash.c_str(), -1, SQLITE_TRANSIENT);
    checkSqlite(sqlite3_step(statement.handle), db, "Saving file metadata");
}

long long getFileId(
    sqlite3 *db,
    long long projectId,
    const std::string &relativePath)
{
    Statement statement(db,
                        "SELECT id FROM files "
                        "WHERE project_id = ? AND relative_path = ?;");

    sqlite3_bind_int64(statement.handle, 1, projectId);
    sqlite3_bind_text(
        statement.handle,
        2,
        relativePath.c_str(),
        -1,
        SQLITE_TRANSIENT);

    const int result = sqlite3_step(statement.handle);
    checkSqlite(result, db, "Reading file ID");

    if (result != SQLITE_ROW)
        throw std::runtime_error("Could not retrieve file ID");

    return sqlite3_column_int64(statement.handle, 0);
}

bool needsSourceParsing(
    sqlite3 *db,
    long long projectId,
    const std::string &relativePath,
    std::string &contentHash)
{
    Statement statement(db, R"sql(
        SELECT content_hash, cpp_parse_hash
        FROM files
        WHERE project_id = ? AND relative_path = ?;
    )sql");

    sqlite3_bind_int64(statement.handle, 1, projectId);
    sqlite3_bind_text(
        statement.handle,
        2,
        relativePath.c_str(),
        -1,
        SQLITE_TRANSIENT);

    const int result = sqlite3_step(statement.handle);
    checkSqlite(result, db, "Checking source parse status");

    if (result != SQLITE_ROW)
        throw std::runtime_error("Could not retrieve source parse status");

    const auto *contentHashText =
        reinterpret_cast<const char *>(
            sqlite3_column_text(statement.handle, 0));
    const auto *parseHashText =
        reinterpret_cast<const char *>(
            sqlite3_column_text(statement.handle, 1));

    contentHash = contentHashText ? contentHashText : "";
    const std::string parseHash = parseHashText ? parseHashText : "";
    return contentHash != parseHash;
}

void markSourceFileParsed(
    sqlite3 *db,
    long long projectId,
    const std::string &relativePath,
    const std::string &contentHash)
{
    Statement statement(db, R"sql(
        UPDATE files SET cpp_parse_hash = ?
        WHERE project_id = ? AND relative_path = ?;
    )sql");

    sqlite3_bind_text(
        statement.handle,
        1,
        contentHash.c_str(),
        -1,
        SQLITE_TRANSIENT);
    sqlite3_bind_int64(statement.handle, 2, projectId);
    sqlite3_bind_text(
        statement.handle,
        3,
        relativePath.c_str(),
        -1,
        SQLITE_TRANSIENT);

    checkSqlite(sqlite3_step(statement.handle), db, "Marking source file parsed");
}

bool hasSameSymbolIdentity(const Symbol &left, const Symbol &right)
{
    return left.kind == right.kind &&
           left.name == right.name &&
           left.qualifiedName == right.qualifiedName &&
           left.signature == right.signature;
}

void persistParseResult(
    sqlite3 *db,
    long long projectId,
    const std::string &relativePath,
    const ParserResult &result)
{
    const long long fileId =
        getFileId(db, projectId, relativePath);

    {
        Statement statement(
            db, "DELETE FROM file_dependencies WHERE source_file_id = ?;");
        sqlite3_bind_int64(statement.handle, 1, fileId);
        checkSqlite(
            sqlite3_step(statement.handle),
            db,
            "Deleting stale C++ file dependencies");
    }

    {
        Statement statement(
            db, "DELETE FROM call_sites WHERE source_file_id = ?;");
        sqlite3_bind_int64(statement.handle, 1, fileId);
        checkSqlite(
            sqlite3_step(statement.handle),
            db,
            "Deleting stale C++ call sites");
    }

    {
        Statement statement(
            db,
            "DELETE FROM inheritance_references WHERE source_file_id = ?;");
        sqlite3_bind_int64(statement.handle, 1, fileId);
        checkSqlite(
            sqlite3_step(statement.handle),
            db,
            "Deleting stale C++ inheritance references");
    }

    {
        Statement statement(
            db,
            "DELETE FROM symbol_reference_sites WHERE source_file_id = ?;");
        sqlite3_bind_int64(statement.handle, 1, fileId);
        checkSqlite(
            sqlite3_step(statement.handle),
            db,
            "Deleting stale C++ symbol reference sites");
    }

    {
        Statement statement(
            db, "DELETE FROM relationships WHERE file_id = ?;");
        sqlite3_bind_int64(statement.handle, 1, fileId);
        checkSqlite(
            sqlite3_step(statement.handle),
            db,
            "Deleting stale file relationships");
    }

    {
        Statement statement(db, "DELETE FROM symbols WHERE file_id = ?;");
        sqlite3_bind_int64(statement.handle, 1, fileId);
        checkSqlite(
            sqlite3_step(statement.handle),
            db,
            "Deleting stale file symbols");
    }

    std::map<std::string, Symbol> symbolsById;

    for (const Symbol &symbol : result.symbols)
    {
        const auto inserted = symbolsById.emplace(symbol.id, symbol);

        if (!inserted.second)
        {
            if (!hasSameSymbolIdentity(inserted.first->second, symbol))
                throw std::runtime_error("Symbol ID collision in parser output");

            if (symbol.isDefinition)
                inserted.first->second = symbol;
        }
    }

    Statement insertSymbol(db, R"sql(
        INSERT INTO symbols (
            id, file_id, kind, name, qualified_name, signature,
            matching_signature, is_definition, access, start_line,
            start_column, end_line, end_column
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);
    )sql");

    for (const auto &[id, symbol] : symbolsById)
    {
        sqlite3_bind_text(
            insertSymbol.handle, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(insertSymbol.handle, 2, fileId);
        sqlite3_bind_text(
            insertSymbol.handle, 3, symbol.kind.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(
            insertSymbol.handle, 4, symbol.name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(
            insertSymbol.handle,
            5,
            symbol.qualifiedName.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_text(
            insertSymbol.handle,
            6,
            symbol.signature.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_text(
            insertSymbol.handle,
            7,
            symbol.matchingSignature.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_int(
            insertSymbol.handle,
            8,
            symbol.isDefinition ? 1 : 0);
        sqlite3_bind_text(
            insertSymbol.handle, 9, symbol.access.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(insertSymbol.handle, 10, symbol.startLine);
        sqlite3_bind_int64(insertSymbol.handle, 11, symbol.startColumn);
        sqlite3_bind_int64(insertSymbol.handle, 12, symbol.endLine);
        sqlite3_bind_int64(insertSymbol.handle, 13, symbol.endColumn);
        checkSqlite(
            sqlite3_step(insertSymbol.handle),
            db,
            "Saving C++ symbol");
        checkSqlite(
            sqlite3_reset(insertSymbol.handle),
            db,
            "Resetting symbol insert");
        checkSqlite(
            sqlite3_clear_bindings(insertSymbol.handle),
            db,
            "Clearing symbol insert bindings");
    }

    std::map<std::string, const Relationship *> relationshipsById;

    for (const Relationship &relationship : result.relationships)
    {
        if (symbolsById.find(relationship.sourceId) == symbolsById.end() ||
            symbolsById.find(relationship.targetId) == symbolsById.end())
        {
            throw std::runtime_error(
                "Relationship endpoint is missing from parser output");
        }

        const auto inserted =
            relationshipsById.emplace(relationship.id, &relationship);

        if (!inserted.second)
        {
            const Relationship &existing = *inserted.first->second;

            if (existing.kind != relationship.kind ||
                existing.sourceId != relationship.sourceId ||
                existing.targetId != relationship.targetId)
            {
                throw std::runtime_error(
                    "Relationship ID collision in parser output");
            }
        }
    }

    Statement insertRelationship(db, R"sql(
        INSERT INTO relationships (
            id, file_id, kind, source_symbol_id, target_symbol_id
        ) VALUES (?, ?, ?, ?, ?);
    )sql");

    for (const auto &[id, relationship] : relationshipsById)
    {
        sqlite3_bind_text(
            insertRelationship.handle, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(insertRelationship.handle, 2, fileId);
        sqlite3_bind_text(
            insertRelationship.handle,
            3,
            relationship->kind.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_text(
            insertRelationship.handle,
            4,
            relationship->sourceId.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_text(
            insertRelationship.handle,
            5,
            relationship->targetId.c_str(),
            -1,
            SQLITE_TRANSIENT);
        checkSqlite(
            sqlite3_step(insertRelationship.handle),
            db,
            "Saving C++ relationship");
        checkSqlite(
            sqlite3_reset(insertRelationship.handle),
            db,
            "Resetting relationship insert");
        checkSqlite(
            sqlite3_clear_bindings(insertRelationship.handle),
            db,
            "Clearing relationship insert bindings");
    }

    std::map<std::string, const IncludeDependency *> includesById;
    for (const IncludeDependency &include : result.includes)
    {
        const auto inserted = includesById.emplace(include.id, &include);
        if (!inserted.second)
        {
            const IncludeDependency &existing = *inserted.first->second;
            if (existing.path != include.path ||
                existing.style != include.style)
            {
                throw std::runtime_error(
                    "Include dependency ID collision in parser output");
            }
        }
    }

    Statement insertInclude(db, R"sql(
        INSERT INTO file_dependencies (
            id, source_file_id, target_file_id, kind, include_path,
            include_style, source_line
        ) VALUES (?, ?, NULL, 'INCLUDES', ?, ?, ?);
    )sql");

    for (const auto &[id, include] : includesById)
    {
        sqlite3_bind_text(
            insertInclude.handle, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(insertInclude.handle, 2, fileId);
        sqlite3_bind_text(
            insertInclude.handle,
            3,
            include->path.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_text(
            insertInclude.handle,
            4,
            include->style.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_int64(insertInclude.handle, 5, include->line);
        checkSqlite(
            sqlite3_step(insertInclude.handle),
            db,
            "Saving C++ include dependency");
        checkSqlite(
            sqlite3_reset(insertInclude.handle),
            db,
            "Resetting include dependency insert");
        checkSqlite(
            sqlite3_clear_bindings(insertInclude.handle),
            db,
            "Clearing include dependency bindings");
    }

    std::map<std::string, const CallSite *> callSitesById;
    for (const CallSite &callSite : result.callSites)
    {
        if (symbolsById.find(callSite.callerSymbolId) == symbolsById.end())
        {
            throw std::runtime_error(
                "Call site caller is missing from parser output");
        }

        const auto inserted =
            callSitesById.emplace(callSite.id, &callSite);
        if (!inserted.second)
        {
            const CallSite &existing = *inserted.first->second;
            if (existing.callerSymbolId != callSite.callerSymbolId ||
                existing.calleeExpression != callSite.calleeExpression ||
                existing.argumentCount != callSite.argumentCount)
            {
                throw std::runtime_error(
                    "Call site ID collision in parser output");
            }
        }
    }

    Statement insertCallSite(db, R"sql(
        INSERT INTO call_sites (
            id, source_file_id, caller_symbol_id, callee_expression,
            argument_count, start_line, start_column
        ) VALUES (?, ?, ?, ?, ?, ?, ?);
    )sql");

    for (const auto &[id, callSite] : callSitesById)
    {
        sqlite3_bind_text(
            insertCallSite.handle, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(insertCallSite.handle, 2, fileId);
        sqlite3_bind_text(
            insertCallSite.handle,
            3,
            callSite->callerSymbolId.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_text(
            insertCallSite.handle,
            4,
            callSite->calleeExpression.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_int64(
            insertCallSite.handle, 5, callSite->argumentCount);
        sqlite3_bind_int64(insertCallSite.handle, 6, callSite->line);
        sqlite3_bind_int64(insertCallSite.handle, 7, callSite->column);
        checkSqlite(
            sqlite3_step(insertCallSite.handle),
            db,
            "Saving C++ call site");
        checkSqlite(
            sqlite3_reset(insertCallSite.handle),
            db,
            "Resetting call site insert");
        checkSqlite(
            sqlite3_clear_bindings(insertCallSite.handle),
            db,
            "Clearing call site insert bindings");
    }

    std::map<std::string, const InheritanceReference *>
        inheritanceReferencesById;
    for (const InheritanceReference &reference :
         result.inheritanceReferences)
    {
        if (symbolsById.find(reference.sourceSymbolId) == symbolsById.end())
        {
            throw std::runtime_error(
                "Inheritance reference source is missing from parser output");
        }

        const auto inserted =
            inheritanceReferencesById.emplace(reference.id, &reference);
        if (!inserted.second)
        {
            const InheritanceReference &existing = *inserted.first->second;
            if (existing.sourceSymbolId != reference.sourceSymbolId ||
                existing.targetName != reference.targetName)
            {
                throw std::runtime_error(
                    "Inheritance reference ID collision in parser output");
            }
        }
    }

    Statement insertInheritanceReference(db, R"sql(
        INSERT INTO inheritance_references (
            id, source_file_id, source_symbol_id, target_name
        ) VALUES (?, ?, ?, ?);
    )sql");

    for (const auto &[id, reference] : inheritanceReferencesById)
    {
        sqlite3_bind_text(
            insertInheritanceReference.handle,
            1,
            id.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_int64(insertInheritanceReference.handle, 2, fileId);
        sqlite3_bind_text(
            insertInheritanceReference.handle,
            3,
            reference->sourceSymbolId.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_text(
            insertInheritanceReference.handle,
            4,
            reference->targetName.c_str(),
            -1,
            SQLITE_TRANSIENT);
        checkSqlite(
            sqlite3_step(insertInheritanceReference.handle),
            db,
            "Saving C++ inheritance reference");
        checkSqlite(
            sqlite3_reset(insertInheritanceReference.handle),
            db,
            "Resetting inheritance reference insert");
        checkSqlite(
            sqlite3_clear_bindings(insertInheritanceReference.handle),
            db,
            "Clearing inheritance reference bindings");
    }

    std::map<std::string, const SymbolReferenceSite *>
        symbolReferenceSitesById;
    for (const SymbolReferenceSite &reference :
         result.symbolReferenceSites)
    {
        if (symbolsById.find(reference.sourceSymbolId) == symbolsById.end())
        {
            throw std::runtime_error(
                "Symbol reference source is missing from parser output");
        }

        const auto inserted =
            symbolReferenceSitesById.emplace(reference.id, &reference);
        if (!inserted.second)
        {
            const SymbolReferenceSite &existing = *inserted.first->second;
            if (existing.sourceSymbolId != reference.sourceSymbolId ||
                existing.targetExpression != reference.targetExpression ||
                existing.line != reference.line ||
                existing.column != reference.column)
            {
                throw std::runtime_error(
                    "Symbol reference ID collision in parser output");
            }
        }
    }

    Statement insertSymbolReference(db, R"sql(
        INSERT INTO symbol_reference_sites (
            id, source_file_id, source_symbol_id, target_expression,
            start_line, start_column
        ) VALUES (?, ?, ?, ?, ?, ?);
    )sql");

    for (const auto &[id, reference] : symbolReferenceSitesById)
    {
        sqlite3_bind_text(
            insertSymbolReference.handle, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(insertSymbolReference.handle, 2, fileId);
        sqlite3_bind_text(
            insertSymbolReference.handle,
            3,
            reference->sourceSymbolId.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_text(
            insertSymbolReference.handle,
            4,
            reference->targetExpression.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_int64(insertSymbolReference.handle, 5, reference->line);
        sqlite3_bind_int64(
            insertSymbolReference.handle, 6, reference->column);
        checkSqlite(
            sqlite3_step(insertSymbolReference.handle),
            db,
            "Saving C++ symbol reference site");
        checkSqlite(
            sqlite3_reset(insertSymbolReference.handle),
            db,
            "Resetting symbol reference insert");
        checkSqlite(
            sqlite3_clear_bindings(insertSymbolReference.handle),
            db,
            "Clearing symbol reference bindings");
    }
}

void resolveCppDefinitions(sqlite3 *db, long long projectId)
{
    {
        Statement remove(db, R"sql(
            DELETE FROM relationships
            WHERE kind = 'DEFINES'
              AND file_id IN (
                  SELECT id FROM files WHERE project_id = ?
              );
        )sql");
        sqlite3_bind_int64(remove.handle, 1, projectId);
        checkSqlite(
            sqlite3_step(remove.handle),
            db,
            "Removing stale declaration-definition relationships");
    }

    Statement matches(db, R"sql(
        SELECT declaration.id, declaration.file_id, MIN(definition.id),
               declaration.qualified_name, COUNT(definition.id)
        FROM symbols AS declaration
        JOIN files AS declaration_file
          ON declaration_file.id = declaration.file_id
        JOIN symbols AS definition
          ON definition.qualified_name = declaration.qualified_name
         AND definition.matching_signature = declaration.matching_signature
         AND definition.is_definition = 1
         AND definition.id <> declaration.id
        JOIN files AS definition_file
          ON definition_file.id = definition.file_id
        WHERE declaration_file.project_id = ?
          AND definition_file.project_id = ?
          AND (
              (
                  declaration_file.language IN ('C++', 'C/C++ Header')
                  AND definition_file.language IN ('C++', 'C/C++ Header')
              )
              OR (
                  declaration_file.language = 'C'
                  AND definition_file.language = 'C'
              )
              OR (
                  declaration_file.language = 'TypeScript'
                  AND definition_file.language = 'TypeScript'
              )
          )
          AND declaration.is_definition = 0
          AND declaration.matching_signature <> ''
        GROUP BY declaration.id, declaration.file_id,
                 declaration.qualified_name
        ORDER BY declaration.id;
    )sql");

    sqlite3_bind_int64(matches.handle, 1, projectId);
    sqlite3_bind_int64(matches.handle, 2, projectId);

    Statement insert(db, R"sql(
        INSERT INTO relationships (
            id, file_id, kind, source_symbol_id, target_symbol_id
        ) VALUES (?, ?, 'DEFINES', ?, ?);
    )sql");

    int result;
    while ((result = sqlite3_step(matches.handle)) == SQLITE_ROW)
    {
        const auto *declarationId =
            reinterpret_cast<const char *>(
                sqlite3_column_text(matches.handle, 0));
        const long long declarationFileId =
            sqlite3_column_int64(matches.handle, 1);
        const auto *definitionId =
            reinterpret_cast<const char *>(
                sqlite3_column_text(matches.handle, 2));
        const auto *qualifiedNameText =
            reinterpret_cast<const char *>(
                sqlite3_column_text(matches.handle, 3));
        const long long definitionCount =
            sqlite3_column_int64(matches.handle, 4);

        if (!declarationId || !definitionId)
            throw std::runtime_error(
                "Missing symbol ID while resolving C++ definitions");

        if (definitionCount != 1)
        {
            std::cerr << "Ambiguous C++ definition match for "
                      << (qualifiedNameText ? qualifiedNameText : "")
                      << "; no DEFINES relationship was created.\n";
            continue;
        }

        Relationship relationship;
        relationship.kind = "DEFINES";
        relationship.sourceId = declarationId;
        relationship.targetId = definitionId;
        relationship.id = generateRelationshipId(relationship);

        sqlite3_bind_text(
            insert.handle,
            1,
            relationship.id.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_int64(insert.handle, 2, declarationFileId);
        sqlite3_bind_text(
            insert.handle,
            3,
            relationship.sourceId.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_text(
            insert.handle,
            4,
            relationship.targetId.c_str(),
            -1,
            SQLITE_TRANSIENT);
        checkSqlite(
            sqlite3_step(insert.handle),
            db,
            "Saving C++ declaration-definition relationship");
        checkSqlite(
            sqlite3_reset(insert.handle),
            db,
            "Resetting definition relationship insert");
        checkSqlite(
            sqlite3_clear_bindings(insert.handle),
            db,
            "Clearing definition relationship bindings");
    }

    checkSqlite(result, db, "Resolving C++ declaration-definition pairs");
}

int countFunctionParameters(const std::string &signature)
{
    if (signature.size() < 2 || signature.front() != '(' ||
        signature.find("...") != std::string::npos)
    {
        return -1;
    }

    int nestedParentheses = 0;
    int templateDepth = 0;
    int bracketDepth = 0;
    int braceDepth = 0;
    int commaCount = 0;
    bool hasParameter = false;

    for (std::size_t i = 1; i < signature.size(); ++i)
    {
        const char ch = signature[i];
        if (ch == ')' && nestedParentheses == 0 &&
            templateDepth == 0 && bracketDepth == 0 &&
            braceDepth == 0)
        {
            return hasParameter ? commaCount + 1 : 0;
        }

        if (ch == '(')
            ++nestedParentheses;
        else if (ch == ')' && nestedParentheses > 0)
            --nestedParentheses;
        else if (ch == '<')
            ++templateDepth;
        else if (ch == '>' && templateDepth > 0)
            --templateDepth;
        else if (ch == '[')
            ++bracketDepth;
        else if (ch == ']' && bracketDepth > 0)
            --bracketDepth;
        else if (ch == '{')
            ++braceDepth;
        else if (ch == '}' && braceDepth > 0)
            --braceDepth;
        else if (ch == ',' && nestedParentheses == 0 &&
                 templateDepth == 0 && bracketDepth == 0 &&
                 braceDepth == 0)
            ++commaCount;
        else if (std::isspace(static_cast<unsigned char>(ch)) == 0)
            hasParameter = true;
    }

    return -1;
}

void resolveCppCalls(sqlite3 *db, long long projectId)
{
    {
        Statement remove(db, R"sql(
            DELETE FROM relationships
            WHERE kind = 'CALLS'
              AND file_id IN (
                  SELECT id FROM files WHERE project_id = ?
              );
        )sql");
        sqlite3_bind_int64(remove.handle, 1, projectId);
        checkSqlite(
            sqlite3_step(remove.handle),
            db,
            "Removing stale C++ call relationships");
    }

    using CallTargetKey = std::pair<std::string, int>;
    std::map<CallTargetKey, std::vector<std::string>> definitionsByNameAndArity;
    {
        Statement definitions(db, R"sql(
            SELECT s.id, s.qualified_name, s.matching_signature
            FROM symbols AS s
            JOIN files AS f ON f.id = s.file_id
            WHERE f.project_id = ?
              AND f.language IN ('C++', 'C/C++ Header')
              AND s.is_definition = 1
              AND s.matching_signature LIKE '(%';
        )sql");
        sqlite3_bind_int64(definitions.handle, 1, projectId);

        int result;
        while ((result = sqlite3_step(definitions.handle)) == SQLITE_ROW)
        {
            const auto *id =
                reinterpret_cast<const char *>(
                    sqlite3_column_text(definitions.handle, 0));
            const auto *qualifiedName =
                reinterpret_cast<const char *>(
                    sqlite3_column_text(definitions.handle, 1));
            const auto *signature =
                reinterpret_cast<const char *>(
                    sqlite3_column_text(definitions.handle, 2));
            if (!id || !qualifiedName || !signature)
                throw std::runtime_error(
                    "Missing function definition data during C++ call resolution");

            const int arity = countFunctionParameters(signature);
            if (arity >= 0)
            {
                definitionsByNameAndArity[
                    {qualifiedName, arity}].push_back(id);
            }
        }
        checkSqlite(result, db, "Reading C++ function definitions");
    }

    struct ResolvedCall
    {
        long long sourceFileId;
        std::string callerId;
        std::string targetId;
    };
    std::map<std::string, ResolvedCall> resolvedCallsById;

    Statement callSites(db, R"sql(
        SELECT c.source_file_id, c.caller_symbol_id,
               c.callee_expression, c.argument_count
        FROM call_sites AS c
        JOIN files AS f ON f.id = c.source_file_id
        WHERE f.project_id = ?
          AND f.language IN ('C++', 'C/C++ Header');
    )sql");
    sqlite3_bind_int64(callSites.handle, 1, projectId);

    int result;
    while ((result = sqlite3_step(callSites.handle)) == SQLITE_ROW)
    {
        const auto *callerId =
            reinterpret_cast<const char *>(
                sqlite3_column_text(callSites.handle, 1));
        const auto *calleeExpression =
            reinterpret_cast<const char *>(
                sqlite3_column_text(callSites.handle, 2));
        if (!callerId || !calleeExpression)
            throw std::runtime_error(
                "Missing call-site data during C++ call resolution");

        std::string qualifiedName(calleeExpression);
        if (qualifiedName.rfind("::", 0) == 0)
            qualifiedName.erase(0, 2);

        if (qualifiedName.find("::") == std::string::npos ||
            qualifiedName.find_first_of("<>") != std::string::npos ||
            qualifiedName.find_first_of(".->") != std::string::npos)
        {
            continue;
        }

        const int argumentCount =
            sqlite3_column_int(callSites.handle, 3);
        const auto candidates = definitionsByNameAndArity.find(
            {qualifiedName, argumentCount});
        if (candidates == definitionsByNameAndArity.end())
            continue;

        if (candidates->second.size() != 1)
        {
            std::cerr << "Ambiguous C++ call target for "
                      << qualifiedName
                      << " with " << argumentCount
                      << " arguments; no CALLS relationship was created.\n";
            continue;
        }

        Relationship relationship;
        relationship.kind = "CALLS";
        relationship.sourceId = callerId;
        relationship.targetId = candidates->second.front();
        relationship.id = generateRelationshipId(relationship);

        const auto inserted = resolvedCallsById.emplace(
            relationship.id,
            ResolvedCall{
                sqlite3_column_int64(callSites.handle, 0),
                relationship.sourceId,
                relationship.targetId});
        if (!inserted.second &&
            (inserted.first->second.sourceFileId !=
                 sqlite3_column_int64(callSites.handle, 0) ||
             inserted.first->second.callerId != relationship.sourceId ||
             inserted.first->second.targetId != relationship.targetId))
        {
            throw std::runtime_error(
                "CALLS relationship ID collision during C++ call resolution");
        }
    }
    checkSqlite(result, db, "Resolving fully qualified C++ call sites");

    Statement insert(db, R"sql(
        INSERT INTO relationships (
            id, file_id, kind, source_symbol_id, target_symbol_id
        ) VALUES (?, ?, 'CALLS', ?, ?);
    )sql");

    for (const auto &[id, call] : resolvedCallsById)
    {
        sqlite3_bind_text(insert.handle, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(insert.handle, 2, call.sourceFileId);
        sqlite3_bind_text(
            insert.handle, 3, call.callerId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(
            insert.handle, 4, call.targetId.c_str(), -1, SQLITE_TRANSIENT);
        checkSqlite(
            sqlite3_step(insert.handle),
            db,
            "Saving C++ call relationship");
        checkSqlite(sqlite3_reset(insert.handle), db, "Resetting call insert");
        checkSqlite(
            sqlite3_clear_bindings(insert.handle),
            db,
            "Clearing call insert bindings");
    }
}

void resolveCppInheritance(sqlite3 *db, long long projectId)
{
    {
        Statement remove(db, R"sql(
            DELETE FROM relationships
            WHERE kind = 'INHERITS'
              AND file_id IN (
                  SELECT id FROM files WHERE project_id = ?
              );
        )sql");
        sqlite3_bind_int64(remove.handle, 1, projectId);
        checkSqlite(
            sqlite3_step(remove.handle),
            db,
            "Removing stale C++ inheritance relationships");
    }

    std::map<std::string, std::vector<std::string>> classDefinitions;
    {
        Statement classes(db, R"sql(
            SELECT s.id, s.qualified_name
            FROM symbols AS s
            JOIN files AS f ON f.id = s.file_id
            WHERE f.project_id = ?
              AND f.language IN ('C++', 'C/C++ Header')
              AND s.kind = 'CLASS'
              AND s.is_definition = 1;
        )sql");
        sqlite3_bind_int64(classes.handle, 1, projectId);

        int result;
        while ((result = sqlite3_step(classes.handle)) == SQLITE_ROW)
        {
            const auto *id =
                reinterpret_cast<const char *>(
                    sqlite3_column_text(classes.handle, 0));
            const auto *qualifiedName =
                reinterpret_cast<const char *>(
                    sqlite3_column_text(classes.handle, 1));
            if (!id || !qualifiedName)
                throw std::runtime_error(
                    "Missing class data during C++ inheritance resolution");
            classDefinitions[qualifiedName].push_back(id);
        }
        checkSqlite(result, db, "Reading workspace C++ class definitions");
    }

    struct ResolvedInheritance
    {
        long long sourceFileId;
        Relationship relationship;
    };
    std::map<std::string, ResolvedInheritance> resolvedById;

    Statement references(db, R"sql(
        SELECT r.source_file_id, r.source_symbol_id, r.target_name,
               source.qualified_name
        FROM inheritance_references AS r
        JOIN files AS f ON f.id = r.source_file_id
        JOIN symbols AS source ON source.id = r.source_symbol_id
        WHERE f.project_id = ?;
    )sql");
    sqlite3_bind_int64(references.handle, 1, projectId);

    int result;
    while ((result = sqlite3_step(references.handle)) == SQLITE_ROW)
    {
        const auto *sourceId =
            reinterpret_cast<const char *>(
                sqlite3_column_text(references.handle, 1));
        const auto *baseNameText =
            reinterpret_cast<const char *>(
                sqlite3_column_text(references.handle, 2));
        const auto *sourceName =
            reinterpret_cast<const char *>(
                sqlite3_column_text(references.handle, 3));
        if (!sourceId || !baseNameText || !sourceName)
            throw std::runtime_error(
                "Missing inheritance reference data during resolution");

        std::string baseName(baseNameText);
        const bool globallyQualified = baseName.rfind("::", 0) == 0;
        while (baseName.rfind("::", 0) == 0)
            baseName.erase(0, 2);

        const std::vector<std::string> *candidates = nullptr;
        bool ambiguous = false;
        const auto findCandidates = [&classDefinitions](
                                       const std::string &name)
            -> const std::vector<std::string> *
        {
            const auto found = classDefinitions.find(name);
            return found == classDefinitions.end()
                       ? nullptr
                       : &found->second;
        };

        if (globallyQualified)
        {
            candidates = findCandidates(baseName);
        }
        else
        {
            std::string scope(sourceName);
            const size_t lastSeparator = scope.rfind("::");
            if (lastSeparator == std::string::npos)
                scope.clear();
            else
                scope.erase(lastSeparator);

            while (!scope.empty())
            {
                candidates = findCandidates(scope + "::" + baseName);
                if (candidates)
                    break;

                const size_t scopeSeparator = scope.rfind("::");
                if (scopeSeparator == std::string::npos)
                    scope.clear();
                else
                    scope.erase(scopeSeparator);
            }

            if (!candidates)
                candidates = findCandidates(baseName);
        }

        if (candidates && candidates->size() == 1)
        {
            Relationship relationship;
            relationship.kind = "INHERITS";
            relationship.sourceId = sourceId;
            relationship.targetId = candidates->front();
            relationship.id = generateRelationshipId(relationship);

            const long long sourceFileId =
                sqlite3_column_int64(references.handle, 0);
            const auto inserted = resolvedById.emplace(
                relationship.id,
                ResolvedInheritance{sourceFileId, relationship});
            if (!inserted.second &&
                (inserted.first->second.sourceFileId != sourceFileId ||
                 inserted.first->second.relationship.sourceId !=
                     relationship.sourceId ||
                 inserted.first->second.relationship.targetId !=
                     relationship.targetId))
            {
                throw std::runtime_error(
                    "INHERITS relationship ID collision during resolution");
            }
        }
        else
        {
            ambiguous = candidates && candidates->size() > 1;
            std::cerr << "Could not resolve C++ inheritance relationship: "
                      << sourceName << " -> " << baseName
                      << (ambiguous ? " (ambiguous class definition)" : "")
                      << "; no INHERITS relationship was created.\n";
        }
    }
    checkSqlite(result, db, "Resolving workspace C++ inheritance");

    Statement insert(db, R"sql(
        INSERT INTO relationships (
            id, file_id, kind, source_symbol_id, target_symbol_id
        ) VALUES (?, ?, 'INHERITS', ?, ?);
    )sql");
    for (const auto &[id, resolved] : resolvedById)
    {
        sqlite3_bind_text(insert.handle, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(insert.handle, 2, resolved.sourceFileId);
        sqlite3_bind_text(
            insert.handle,
            3,
            resolved.relationship.sourceId.c_str(),
            -1,
            SQLITE_TRANSIENT);
        sqlite3_bind_text(
            insert.handle,
            4,
            resolved.relationship.targetId.c_str(),
            -1,
            SQLITE_TRANSIENT);
        checkSqlite(
            sqlite3_step(insert.handle),
            db,
            "Saving C++ inheritance relationship");
        checkSqlite(sqlite3_reset(insert.handle), db, "Resetting inheritance insert");
        checkSqlite(
            sqlite3_clear_bindings(insert.handle),
            db,
            "Clearing inheritance insert bindings");
    }
}

void resolveCppSymbolReferences(sqlite3 *db, long long projectId)
{
    {
        Statement remove(db, R"sql(
            DELETE FROM relationships
            WHERE kind = 'REFERENCES'
              AND file_id IN (
                  SELECT id FROM files WHERE project_id = ?
              );
        )sql");
        sqlite3_bind_int64(remove.handle, 1, projectId);
        checkSqlite(
            sqlite3_step(remove.handle),
            db,
            "Removing stale C++ symbol-reference relationships");
    }

    struct IndexedSymbol
    {
        std::string id;
        bool isDefinition;
    };
    std::map<std::string, std::vector<IndexedSymbol>> symbolsByName;
    {
        Statement symbols(db, R"sql(
            SELECT s.id, s.qualified_name, s.is_definition
            FROM symbols AS s
            JOIN files AS f ON f.id = s.file_id
            WHERE f.project_id = ?
              AND f.language IN ('C++', 'C/C++ Header');
        )sql");
        sqlite3_bind_int64(symbols.handle, 1, projectId);

        int result;
        while ((result = sqlite3_step(symbols.handle)) == SQLITE_ROW)
        {
            const auto *id =
                reinterpret_cast<const char *>(
                    sqlite3_column_text(symbols.handle, 0));
            const auto *qualifiedName =
                reinterpret_cast<const char *>(
                    sqlite3_column_text(symbols.handle, 1));
            if (!id || !qualifiedName)
                throw std::runtime_error(
                    "Missing symbol data during C++ reference resolution");
            symbolsByName[qualifiedName].push_back(
                {id, sqlite3_column_int(symbols.handle, 2) != 0});
        }
        checkSqlite(result, db, "Reading symbols for C++ reference resolution");
    }

    struct ResolvedReference
    {
        long long sourceFileId;
        std::string sourceId;
        std::string targetId;
    };
    std::map<std::string, ResolvedReference> resolvedById;

    Statement references(db, R"sql(
        SELECT r.source_file_id, r.source_symbol_id, r.target_expression,
               source.qualified_name
        FROM symbol_reference_sites AS r
        JOIN files AS f ON f.id = r.source_file_id
        JOIN symbols AS source ON source.id = r.source_symbol_id
        WHERE f.project_id = ?
          AND f.language IN ('C++', 'C/C++ Header');
    )sql");
    sqlite3_bind_int64(references.handle, 1, projectId);

    int result;
    while ((result = sqlite3_step(references.handle)) == SQLITE_ROW)
    {
        const auto *sourceId =
            reinterpret_cast<const char *>(
                sqlite3_column_text(references.handle, 1));
        const auto *targetExpression =
            reinterpret_cast<const char *>(
                sqlite3_column_text(references.handle, 2));
        const auto *sourceName =
            reinterpret_cast<const char *>(
                sqlite3_column_text(references.handle, 3));
        if (!sourceId || !targetExpression || !sourceName)
            throw std::runtime_error(
                "Missing symbol reference data during resolution");

        std::string targetName(targetExpression);
        const bool globallyQualified = targetName.rfind("::", 0) == 0;
        while (targetName.rfind("::", 0) == 0)
            targetName.erase(0, 2);

        const std::vector<IndexedSymbol> *candidates = nullptr;
        const auto findCandidates = [&symbolsByName](
                                       const std::string &name)
            -> const std::vector<IndexedSymbol> *
        {
            const auto found = symbolsByName.find(name);
            return found == symbolsByName.end() ? nullptr : &found->second;
        };

        if (globallyQualified)
        {
            candidates = findCandidates(targetName);
        }
        else
        {
            std::string scope(sourceName);
            const size_t lastSeparator = scope.rfind("::");
            if (lastSeparator == std::string::npos)
                scope.clear();
            else
                scope.erase(lastSeparator);

            while (!scope.empty())
            {
                candidates = findCandidates(scope + "::" + targetName);
                if (candidates)
                    break;

                const size_t scopeSeparator = scope.rfind("::");
                if (scopeSeparator == std::string::npos)
                    scope.clear();
                else
                    scope.erase(scopeSeparator);
            }
            if (!candidates)
                candidates = findCandidates(targetName);
        }

        const IndexedSymbol *target = nullptr;
        bool ambiguous = false;
        if (candidates)
        {
            std::vector<const IndexedSymbol *> definitions;
            for (const IndexedSymbol &candidate : *candidates)
            {
                if (candidate.isDefinition)
                    definitions.push_back(&candidate);
            }

            if (definitions.size() == 1)
                target = definitions.front();
            else if (definitions.size() > 1 || candidates->size() > 1)
                ambiguous = true;
            else if (candidates->size() == 1)
                target = &candidates->front();
        }

        if (!target)
        {
            std::cerr << "Could not resolve C++ symbol reference: "
                      << sourceName << " -> " << targetName
                      << (ambiguous ? " (ambiguous symbol)" : "")
                      << "; no REFERENCES relationship was created.\n";
            continue;
        }

        Relationship relationship;
        relationship.kind = "REFERENCES";
        relationship.sourceId = sourceId;
        relationship.targetId = target->id;
        relationship.id = generateRelationshipId(relationship);

        const long long sourceFileId =
            sqlite3_column_int64(references.handle, 0);
        const auto inserted = resolvedById.emplace(
            relationship.id,
            ResolvedReference{
                sourceFileId,
                relationship.sourceId,
                relationship.targetId});
        if (!inserted.second &&
            (inserted.first->second.sourceFileId != sourceFileId ||
             inserted.first->second.sourceId != relationship.sourceId ||
             inserted.first->second.targetId != relationship.targetId))
        {
            throw std::runtime_error(
                "REFERENCES relationship ID collision during resolution");
        }
    }
    checkSqlite(result, db, "Resolving workspace C++ symbol references");

    Statement insert(db, R"sql(
        INSERT INTO relationships (
            id, file_id, kind, source_symbol_id, target_symbol_id
        ) VALUES (?, ?, 'REFERENCES', ?, ?);
    )sql");
    for (const auto &[id, reference] : resolvedById)
    {
        sqlite3_bind_text(insert.handle, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(insert.handle, 2, reference.sourceFileId);
        sqlite3_bind_text(
            insert.handle, 3, reference.sourceId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(
            insert.handle, 4, reference.targetId.c_str(), -1, SQLITE_TRANSIENT);
        checkSqlite(
            sqlite3_step(insert.handle),
            db,
            "Saving C++ symbol-reference relationship");
        checkSqlite(sqlite3_reset(insert.handle), db, "Resetting reference insert");
        checkSqlite(
            sqlite3_clear_bindings(insert.handle),
            db,
            "Clearing reference insert bindings");
    }
}

std::string normalizedRelativePath(const fs::path &path)
{
    const auto utf8Path = path.lexically_normal().generic_u8string();
    return std::string(utf8Path.begin(), utf8Path.end());
}

bool isWorkspaceRelativePath(const fs::path &path)
{
    if (path.is_absolute() || path.has_root_name())
        return false;

    const auto first = path.begin();
    return first == path.end() || *first != fs::path("..");
}

void normalizeStoredFilePaths(sqlite3 *db, long long projectId)
{
#ifdef _WIN32
    Statement paths(db, "SELECT relative_path FROM files WHERE project_id = ?;");
    sqlite3_bind_int64(paths.handle, 1, projectId);
    std::set<std::string, RelativePathLess> normalizedPaths;
    int result;
    while ((result = sqlite3_step(paths.handle)) == SQLITE_ROW)
    {
        std::string path(reinterpret_cast<const char *>(
            sqlite3_column_text(paths.handle, 0)));
        std::replace(path.begin(), path.end(), '\\', '/');
        if (!normalizedPaths.insert(path).second)
            throw std::runtime_error(
                "Cannot normalize indexed paths: multiple records resolve to the "
                "same path. Inspect the index before retrying.");
    }
    checkSqlite(result, db, "Checking indexed path conflicts");

    Statement normalize(db, R"sql(
        UPDATE files SET relative_path = replace(relative_path, char(92), '/')
        WHERE project_id = ? AND instr(relative_path, char(92)) > 0;
    )sql");
    sqlite3_bind_int64(normalize.handle, 1, projectId);
    checkSqlite(sqlite3_step(normalize.handle), db, "Normalizing indexed paths");
#else
    (void)db;
    (void)projectId;
#endif
}

std::string artifactPathForTarget(
    const CMakeTargetDefinition &target,
    const fs::path &workspace)
{
    if (target.kind != "EXECUTABLE" ||
        target.artifactPropertiesAmbiguous ||
        !target.hasRuntimeOutputDirectory ||
        !target.hasOutputName ||
        !target.hasPrefix ||
        !target.hasSuffix ||
        target.outputName.empty())
        return {};

    const auto isSingleFilenamePart = [](const std::string &value) {
        return value.find_first_of("/\\") == std::string::npos &&
               value.find_first_of("$*?;") == std::string::npos &&
               value != "." && value != "..";
    };
    if (!isSingleFilenamePart(target.outputName) ||
        !isSingleFilenamePart(target.prefix) ||
        !isSingleFilenamePart(target.suffix))
        return {};

    const fs::path outputDirectory =
        fromUtf8(target.runtimeOutputDirectory).lexically_normal();
    if (!outputDirectory.is_absolute() || outputDirectory.has_root_name() !=
            workspace.has_root_name())
        return {};

    const fs::path relativeDirectory =
        outputDirectory.lexically_relative(workspace.lexically_normal());
    if (relativeDirectory.empty() ||
        !isWorkspaceRelativePath(relativeDirectory))
        return {};

    const fs::path relativeArtifact =
        (relativeDirectory /
         fromUtf8(target.prefix + target.outputName + target.suffix))
            .lexically_normal();
    if (!isWorkspaceRelativePath(relativeArtifact) ||
        relativeArtifact == fs::path("."))
        return {};

    return normalizedRelativePath(relativeArtifact);
}

void resolveCppIncludes(sqlite3 *db, long long projectId)
{
    std::map<std::string, long long> fileIdsByPath;
    {
        Statement files(db, R"sql(
            SELECT id, relative_path FROM files WHERE project_id = ?;
        )sql");
        sqlite3_bind_int64(files.handle, 1, projectId);

        int result;
        while ((result = sqlite3_step(files.handle)) == SQLITE_ROW)
        {
            const auto *relativePath =
                reinterpret_cast<const char *>(
                    sqlite3_column_text(files.handle, 1));
            if (relativePath)
            {
                fileIdsByPath.emplace(
                    normalizedRelativePath(fromUtf8(relativePath)),
                    sqlite3_column_int64(files.handle, 0));
            }
        }
        checkSqlite(result, db, "Reading workspace files for include resolution");
    }

    {
        Statement clearTargets(db, R"sql(
            UPDATE file_dependencies SET target_file_id = NULL
            WHERE source_file_id IN (
                SELECT id FROM files WHERE project_id = ?
            );
        )sql");
        sqlite3_bind_int64(clearTargets.handle, 1, projectId);
        checkSqlite(
            sqlite3_step(clearTargets.handle),
            db,
            "Clearing stale include targets");
    }

    Statement includes(db, R"sql(
        SELECT d.id, d.include_path, d.include_style, f.relative_path
        FROM file_dependencies AS d
        JOIN files AS f ON f.id = d.source_file_id
        WHERE f.project_id = ? AND d.kind = 'INCLUDES';
    )sql");
    sqlite3_bind_int64(includes.handle, 1, projectId);

    Statement setTarget(db, R"sql(
        UPDATE file_dependencies SET target_file_id = ? WHERE id = ?;
    )sql");

    int result;
    while ((result = sqlite3_step(includes.handle)) == SQLITE_ROW)
    {
        const auto *id =
            reinterpret_cast<const char *>(
                sqlite3_column_text(includes.handle, 0));
        const auto *includePathText =
            reinterpret_cast<const char *>(
                sqlite3_column_text(includes.handle, 1));
        const auto *includeStyle =
            reinterpret_cast<const char *>(
                sqlite3_column_text(includes.handle, 2));
        const auto *sourcePathText =
            reinterpret_cast<const char *>(
                sqlite3_column_text(includes.handle, 3));

        if (!id || !includePathText || !includeStyle || !sourcePathText)
        {
            continue;
        }

        const std::string style(includeStyle);
        const bool isModuleImport = style == "module";
        const bool isRelativeImport = style == "relative";
        if (style != "quoted" && !isModuleImport && !isRelativeImport)
            continue;

        std::string includePath(includePathText);
        for (char &ch : includePath)
        {
            if (ch == '\\')
                ch = '/';
        }

        const fs::path sourcePath = fromUtf8(sourcePathText);
        const bool isPythonModule =
            sourcePath.extension() == ".py" ||
            sourcePath.extension() == ".pyi";
        const bool isJavaModule = sourcePath.extension() == ".java";
        const bool isGoModule = sourcePath.extension() == ".go";
        const bool isCSharpModule = sourcePath.extension() == ".cs";
        const bool isRustModule = sourcePath.extension() == ".rs";
        const bool isPhpModule = sourcePath.extension() == ".php";
        const bool isPerlModule =
            sourcePath.extension() == ".pl" ||
            sourcePath.extension() == ".pm";
        const bool isRubyModule = sourcePath.extension() == ".rb";
        const bool isShellModule = sourcePath.extension() == ".sh";
        const bool isPowerShellModule =
            sourcePath.extension() == ".ps1" ||
            sourcePath.extension() == ".psm1" ||
            sourcePath.extension() == ".psd1";
        const bool isScriptModule =
            isShellModule || isPowerShellModule;
        if (isScriptModule && !isRelativeImport)
            continue;
        if (isRelativeImport && !isRubyModule && !isScriptModule)
            continue;
        const bool isPerlPackageImport =
            isPerlModule && isModuleImport;
        if (isPhpModule)
        {
            const std::string functionPrefix = "function ";
            const std::string constPrefix = "const ";
            if (includePath.compare(0, functionPrefix.size(), functionPrefix) == 0)
                includePath.erase(0, functionPrefix.size());
            else if (includePath.compare(0, constPrefix.size(), constPrefix) == 0)
                includePath.erase(0, constPrefix.size());

            const std::size_t alias = includePath.find(" as ");
            if (alias != std::string::npos)
                includePath.erase(alias);

            if (includePath.find_first_of("{},") != std::string::npos ||
                includePath.compare(0, 10, "namespace\\") == 0)
            {
                continue;
            }

            while (!includePath.empty() && includePath.front() == '\\')
                includePath.erase(includePath.begin());
            for (char &ch : includePath)
            {
                if (ch == '\\')
                    ch = '/';
            }
        }
        if (isPerlPackageImport)
        {
            std::size_t separator = 0;
            while ((separator = includePath.find("::", separator)) !=
                   std::string::npos)
            {
                includePath.replace(separator, 2, "/");
                ++separator;
            }
        }
        if (isModuleImport &&
            (includePath.empty() ||
             (includePath.front() != '.' &&
              !isJavaModule &&
              !isGoModule &&
              !isCSharpModule &&
              !isRustModule &&
              !isPhpModule &&
              !isPerlModule)))
        {
            continue;
        }

        const fs::path requestedPath = fromUtf8(includePath);
        const fs::path relativeCandidate =
            ((isJavaModule || isGoModule || isCSharpModule || isPhpModule ||
              isPerlPackageImport ||
              (isRubyModule && !isRelativeImport))
                 ? requestedPath
                 : sourcePath.parent_path() / requestedPath)
                .lexically_normal();
        std::vector<fs::path> candidates =
            ((isRubyModule || isScriptModule) && isRelativeImport)
            ? std::vector<fs::path>{relativeCandidate}
            : std::vector<fs::path>{
                  relativeCandidate,
                  requestedPath.lexically_normal()};

        if ((isModuleImport || isRubyModule ||
             (isScriptModule && isRelativeImport)) &&
            requestedPath.extension().empty())
        {
            if (isPythonModule)
            {
                if (!requestedPath.filename().empty())
                {
                    for (const char *extension : {".py", ".pyi"})
                    {
                        fs::path candidate = relativeCandidate;
                        candidate += extension;
                        candidates.push_back(std::move(candidate));
                    }
                }
                candidates.push_back(
                    (relativeCandidate / "__init__.py").lexically_normal());
                candidates.push_back(
                    (relativeCandidate / "__init__.pyi").lexically_normal());
            }
            else if (isJavaModule)
            {
                if (includePath.find('*') == std::string::npos)
                {
                    fs::path candidate = requestedPath;
                    candidate += ".java";
                    candidates.push_back(std::move(candidate));
                }
            }
            else if (isGoModule)
            {
                fs::path candidate = relativeCandidate;
                candidate += ".go";
                candidates.push_back(std::move(candidate));
                candidate = requestedPath;
                candidate += ".go";
                candidates.push_back(std::move(candidate));
                std::string normalizedImportPath = includePath;
                for (char &ch : normalizedImportPath)
                {
                    if (ch == '.')
                        ch = '/';
                }
                candidates.push_back(
                    fs::path(normalizedImportPath));
                candidate = fs::path(normalizedImportPath);
                candidate += ".go";
                candidates.push_back(std::move(candidate));
            }
            else if (isCSharpModule)
            {
                fs::path candidate = relativeCandidate;
                candidate += ".cs";
                candidates.push_back(std::move(candidate));
                candidate = requestedPath;
                candidate += ".cs";
                candidates.push_back(std::move(candidate));
            }
            else if (isRustModule)
            {
                candidates.push_back(
                    (relativeCandidate / "mod.rs").lexically_normal());
                fs::path candidate = relativeCandidate;
                candidate += ".rs";
                candidates.push_back(std::move(candidate));
                candidates.push_back(relativeCandidate.lexically_normal());
            }
            else if (isPhpModule)
            {
                fs::path candidate = requestedPath;
                candidate += ".php";
                candidates.push_back(std::move(candidate));
            }
            else if (isPerlPackageImport)
            {
                fs::path candidate = requestedPath;
                candidate += ".pm";
                candidates.push_back(std::move(candidate));
            }
            else if (isRubyModule)
            {
                fs::path candidate = relativeCandidate;
                candidate += ".rb";
                candidates.push_back(std::move(candidate));
            }
            else if (isScriptModule)
            {
                const std::vector<const char *> extensions =
                    isShellModule
                        ? std::vector<const char *>{".sh"}
                        : std::vector<const char *>{
                              ".psm1", ".psd1", ".ps1"};
                for (const char *extension : extensions)
                {
                    fs::path candidate = relativeCandidate;
                    candidate += extension;
                    candidates.push_back(std::move(candidate));
                }
            }
            else
            {
                for (const char *extension : {
                         ".ts", ".tsx", ".mts", ".cts",
                         ".js", ".jsx", ".mjs", ".cjs"})
                {
                    fs::path candidate = relativeCandidate;
                    candidate += extension;
                    candidates.push_back(std::move(candidate));
                }

                for (const char *indexName : {
                         "index.ts", "index.tsx", "index.mts", "index.cts",
                         "index.js", "index.jsx", "index.mjs", "index.cjs"})
                {
                    candidates.push_back(
                        (relativeCandidate / indexName).lexically_normal());
                }
            }
        }

        long long targetFileId = 0;
        for (const fs::path &candidate : candidates)
        {
            if (!isWorkspaceRelativePath(candidate))
                continue;

            const auto target = fileIdsByPath.find(
                normalizedRelativePath(candidate));
            if (target != fileIdsByPath.end())
            {
                targetFileId = target->second;
                break;
            }
        }

        if (targetFileId == 0 && isGoModule)
        {
            long long packageFileId = 0;
            std::size_t packageGoFileCount = 0;
            std::string normalizedImportPath = includePath;
            for (char &ch : normalizedImportPath)
            {
                if (ch == '.')
                    ch = '/';
            }
            for (const auto &[indexedPath, indexedFileId] : fileIdsByPath)
            {
                const fs::path normalizedIndexed =
                    fromUtf8(normalizedRelativePath(
                        fs::path(indexedPath)));
                if (normalizedIndexed.extension() != ".go")
                    continue;
                const std::string packageDirectory =
                    normalizedIndexed.parent_path().generic_string();
                if (packageDirectory == normalizedRelativePath(relativeCandidate) ||
                    packageDirectory == normalizedImportPath)
                {
                    packageFileId = indexedFileId;
                    ++packageGoFileCount;
                }
            }
            if (packageGoFileCount == 1)
                targetFileId = packageFileId;
        }

        if (targetFileId == 0 && isCSharpModule)
        {
            long long packageFileId = 0;
            std::size_t packageCSharpFileCount = 0;
            for (const auto &[indexedPath, indexedFileId] : fileIdsByPath)
            {
                const fs::path normalizedIndexed =
                    fromUtf8(normalizedRelativePath(
                        fs::path(indexedPath)));
                if (normalizedIndexed.extension() != ".cs")
                    continue;
                if (normalizedRelativePath(normalizedIndexed.parent_path()) ==
                    normalizedRelativePath(relativeCandidate))
                {
                    packageFileId = indexedFileId;
                    ++packageCSharpFileCount;
                }
            }
            if (packageCSharpFileCount == 1)
                targetFileId = packageFileId;
        }

        if (targetFileId == 0)
            continue;

        sqlite3_bind_int64(setTarget.handle, 1, targetFileId);
        sqlite3_bind_text(
            setTarget.handle, 2, id, -1, SQLITE_TRANSIENT);
        checkSqlite(
            sqlite3_step(setTarget.handle),
            db,
            "Resolving local C++ include");
        checkSqlite(
            sqlite3_reset(setTarget.handle),
            db,
            "Resetting include target update");
        checkSqlite(
            sqlite3_clear_bindings(setTarget.handle),
            db,
            "Clearing include target bindings");
    }
    checkSqlite(result, db, "Resolving local C++ includes");
}

bool isCSourceLanguage(const std::string &language)
{
    return language == "C";
}

bool isCppSourceLanguage(const std::string &language)
{
    return language == "C++" || language == "C/C++ Header";
}

bool isTypeScriptSourceLanguage(const std::string &language)
{
    return language == "TypeScript";
}

bool isJavaScriptSourceLanguage(const std::string &language)
{
    return language == "JavaScript";
}

bool isPythonSourceLanguage(const std::string &language)
{
    return language == "Python";
}

bool isJavaSourceLanguage(const std::string &language)
{
    return language == "Java";
}

bool isGoSourceLanguage(const std::string &language)
{
    return language == "Go";
}

bool isCSharpSourceLanguage(const std::string &language)
{
    return language == "C#";
}

bool isRustSourceLanguage(const std::string &language)
{
    return language == "Rust";
}

bool isPhpSourceLanguage(const std::string &language)
{
    return language == "PHP";
}

bool isPerlSourceLanguage(const std::string &language)
{
    return language == "Perl";
}

bool isRubySourceLanguage(const std::string &language)
{
    return language == "Ruby";
}

bool isShellSourceLanguage(const std::string &language)
{
    return language == "Shell";
}

bool isPowerShellSourceLanguage(const std::string &language)
{
    return language == "PowerShell";
}

bool isIndexedSourceLanguage(const std::string &language)
{
    return isCSourceLanguage(language) ||
           isCppSourceLanguage(language) ||
           isTypeScriptSourceLanguage(language) ||
           isJavaScriptSourceLanguage(language) ||
           isPythonSourceLanguage(language) ||
           isJavaSourceLanguage(language) ||
           isGoSourceLanguage(language) ||
           isCSharpSourceLanguage(language) ||
           isRustSourceLanguage(language) ||
           isPhpSourceLanguage(language) ||
           isPerlSourceLanguage(language) ||
           isRubySourceLanguage(language) ||
           isShellSourceLanguage(language) ||
           isPowerShellSourceLanguage(language);
}

std::string readSource(const fs::path &filePath)
{
    std::ifstream input(filePath, std::ios::binary);

    if (!input)
        throw std::runtime_error(
            "Cannot open source file: " + toUtf8(filePath));

    std::stringstream buffer;
    buffer << input.rdbuf();

    if (input.bad())
        throw std::runtime_error(
            "Error reading source file: " + toUtf8(filePath));

    return buffer.str();
}

bool isCMakeConfigurationFile(const fs::path &path)
{
    return path.filename() == "CMakeLists.txt" ||
           path.extension() == ".cmake";
}

bool rebuildCMakeTargetIndex(
    sqlite3 *db,
    long long projectId,
    const fs::path &workspace)
{
    struct Configuration
    {
        long long fileId;
        std::string relativePath;
        std::vector<CMakeTargetDefinition> targets;
    };

    std::vector<Configuration> configurations;
    Statement configFiles(db, R"sql(
        SELECT f.id, f.relative_path
        FROM files AS f
        JOIN seen_files AS seen ON seen.relative_path = f.relative_path
        WHERE f.project_id = ?
        ORDER BY f.relative_path;
    )sql");
    sqlite3_bind_int64(configFiles.handle, 1, projectId);

    int result = SQLITE_OK;
    while ((result = sqlite3_step(configFiles.handle)) == SQLITE_ROW)
    {
        const auto *relativePathText =
            reinterpret_cast<const char *>(
                sqlite3_column_text(configFiles.handle, 1));
        if (!relativePathText)
            continue;

        const fs::path relativePath =
            fromUtf8(relativePathText).lexically_normal();
        if (!isCMakeConfigurationFile(relativePath))
            continue;

        const std::string normalizedPath =
            normalizedRelativePath(relativePath);
        const CMakeTargetParseResult parsed =
            parseCMakeTargets(readSource(workspace / relativePath));
        if (parsed.hasSyntaxErrors)
        {
            for (const std::string &diagnostic : parsed.diagnostics)
                std::cerr << normalizedPath << ": " << diagnostic << '\n';
            std::cerr << normalizedPath
                      << ": retaining the previous CMake target index\n";
            return false;
        }

        configurations.push_back({
            sqlite3_column_int64(configFiles.handle, 0),
            normalizedPath,
            parsed.targets});
    }
    checkSqlite(result, db, "Reading CMake configuration files");

    std::map<std::string, long long> indexedFilesByPath;
    Statement files(db, R"sql(
        SELECT f.id, f.relative_path
        FROM files AS f
        JOIN seen_files AS seen ON seen.relative_path = f.relative_path
        WHERE f.project_id = ?;
    )sql");
    sqlite3_bind_int64(files.handle, 1, projectId);
    while ((result = sqlite3_step(files.handle)) == SQLITE_ROW)
    {
        const auto *relativePathText =
            reinterpret_cast<const char *>(sqlite3_column_text(files.handle, 1));
        if (relativePathText)
        {
            indexedFilesByPath.emplace(
                normalizedRelativePath(fromUtf8(relativePathText)),
                sqlite3_column_int64(files.handle, 0));
        }
    }
    checkSqlite(result, db, "Reading indexed files for CMake targets");

    Statement deleteTargets(
        db, "DELETE FROM build_targets WHERE project_id = ?;");
    sqlite3_bind_int64(deleteTargets.handle, 1, projectId);
    checkSqlite(
        sqlite3_step(deleteTargets.handle),
        db,
        "Deleting stale CMake targets");

    Statement insertTarget(db, R"sql(
        INSERT INTO build_targets (
            id, project_id, config_file_id, name, kind, artifact_path
        ) VALUES (?, ?, ?, ?, ?, ?);
    )sql");
    Statement insertSource(db, R"sql(
        INSERT INTO build_target_sources (
            id, build_target_id, source_path, source_file_id, source_line
        ) VALUES (?, ?, ?, ?, ?);
    )sql");

    for (const Configuration &configuration : configurations)
    {
        const fs::path configurationPath =
            fromUtf8(configuration.relativePath);
        for (const CMakeTargetDefinition &target : configuration.targets)
        {
            const std::string targetId = generateStableId(
                "CMAKE_TARGET|" + configuration.relativePath + "|" +
                target.kind + "|" + target.name);
            const std::string artifactPath =
                artifactPathForTarget(target, workspace);
            sqlite3_bind_text(
                insertTarget.handle,
                1,
                targetId.c_str(),
                -1,
                SQLITE_TRANSIENT);
            sqlite3_bind_int64(insertTarget.handle, 2, projectId);
            sqlite3_bind_int64(
                insertTarget.handle,
                3,
                configuration.fileId);
            sqlite3_bind_text(
                insertTarget.handle,
                4,
                target.name.c_str(),
                -1,
                SQLITE_TRANSIENT);
            sqlite3_bind_text(
                insertTarget.handle,
                5,
                target.kind.c_str(),
                -1,
                SQLITE_TRANSIENT);
            sqlite3_bind_text(
                insertTarget.handle,
                6,
                artifactPath.c_str(),
                -1,
                SQLITE_TRANSIENT);
            checkSqlite(
                sqlite3_step(insertTarget.handle),
                db,
                "Saving CMake build target");
            checkSqlite(
                sqlite3_reset(insertTarget.handle),
                db,
                "Resetting CMake target insert");
            checkSqlite(
                sqlite3_clear_bindings(insertTarget.handle),
                db,
                "Clearing CMake target insert bindings");

            std::set<std::string> insertedSourcePaths;
            for (const CMakeTargetSource &source : target.sources)
            {
                std::string sourceSpelling = source.path;
                for (char &ch : sourceSpelling)
                {
                    if (ch == '\\')
                        ch = '/';
                }

                const fs::path requestedPath = fromUtf8(sourceSpelling);
                if (!isWorkspaceRelativePath(requestedPath))
                    continue;

                const fs::path candidate =
                    (configurationPath.parent_path() / requestedPath)
                        .lexically_normal();
                if (!isWorkspaceRelativePath(candidate))
                    continue;

                const std::string normalizedPath =
                    normalizedRelativePath(candidate);
                if (!insertedSourcePaths.insert(normalizedPath).second)
                    continue;

                const auto indexedFile =
                    indexedFilesByPath.find(normalizedPath);
                const std::string sourceId = generateStableId(
                    targetId + "|SOURCE|" + normalizedPath);
                sqlite3_bind_text(
                    insertSource.handle,
                    1,
                    sourceId.c_str(),
                    -1,
                    SQLITE_TRANSIENT);
                sqlite3_bind_text(
                    insertSource.handle,
                    2,
                    targetId.c_str(),
                    -1,
                    SQLITE_TRANSIENT);
                sqlite3_bind_text(
                    insertSource.handle,
                    3,
                    normalizedPath.c_str(),
                    -1,
                    SQLITE_TRANSIENT);
                if (indexedFile == indexedFilesByPath.end())
                    sqlite3_bind_null(insertSource.handle, 4);
                else
                    sqlite3_bind_int64(
                        insertSource.handle,
                        4,
                        indexedFile->second);
                sqlite3_bind_int64(
                    insertSource.handle,
                    5,
                    source.line);
                checkSqlite(
                    sqlite3_step(insertSource.handle),
                    db,
                    "Saving CMake target source");
                checkSqlite(
                    sqlite3_reset(insertSource.handle),
                    db,
                    "Resetting CMake target source insert");
                checkSqlite(
                    sqlite3_clear_bindings(insertSource.handle),
                    db,
                    "Clearing CMake target source insert bindings");
            }
        }
    }

    return true;
}

bool getBuildInvocationFileKind(
    const fs::path &path,
    BuildInvocationFileKind &kind)
{
    const std::string filename = path.filename().string();
    const std::string extension = path.extension().string();
    if (filename == "Makefile" ||
        filename == "makefile" ||
        filename == "GNUmakefile" ||
        extension == ".mk")
    {
        kind = BuildInvocationFileKind::Makefile;
        return true;
    }

    if (extension == ".sh")
    {
        kind = BuildInvocationFileKind::Shell;
        return true;
    }

    if (extension == ".ps1" ||
        extension == ".psm1" ||
        extension == ".psd1")
    {
        kind = BuildInvocationFileKind::PowerShell;
        return true;
    }

    return false;
}

void rebuildBuildInvocationIndex(
    sqlite3 *db,
    long long projectId,
    const fs::path &workspace)
{
    struct InvocationFile
    {
        long long fileId;
        std::string relativePath;
        std::vector<BuildInvocation> invocations;
    };

    std::vector<InvocationFile> invocationFiles;
    Statement files(db, R"sql(
        SELECT f.id, f.relative_path
        FROM files AS f
        JOIN seen_files AS seen ON seen.relative_path = f.relative_path
        WHERE f.project_id = ?
        ORDER BY f.relative_path;
    )sql");
    sqlite3_bind_int64(files.handle, 1, projectId);

    int result = SQLITE_OK;
    while ((result = sqlite3_step(files.handle)) == SQLITE_ROW)
    {
        const auto *relativePathText =
            reinterpret_cast<const char *>(sqlite3_column_text(files.handle, 1));
        if (!relativePathText)
            continue;

        const fs::path relativePath = fromUtf8(relativePathText);
        BuildInvocationFileKind kind;
        if (!getBuildInvocationFileKind(relativePath, kind))
            continue;

        std::vector<BuildInvocation> parsedInvocations =
            parseBuildInvocations(
                readSource(workspace / relativePath),
                kind);
        std::vector<BuildInvocation> inWorkspaceInvocations;
        for (BuildInvocation &invocation : parsedInvocations)
        {
            if (!invocation.outputPath.empty())
            {
                const fs::path outputPath =
                    fromUtf8(invocation.outputPath).lexically_normal();
                if (!isWorkspaceRelativePath(outputPath) ||
                    outputPath == fs::path("."))
                    continue;
                invocation.outputPath =
                    normalizedRelativePath(outputPath);
            }
            inWorkspaceInvocations.push_back(std::move(invocation));
        }

        invocationFiles.push_back({
            sqlite3_column_int64(files.handle, 0),
            normalizedRelativePath(relativePath),
            std::move(inWorkspaceInvocations)});
    }
    checkSqlite(result, db, "Reading build invocation source files");

    std::map<std::string, std::string> targetIdsByArtifact;
    std::set<std::string> ambiguousArtifactPaths;
    Statement targets(db, R"sql(
        SELECT id, artifact_path
        FROM build_targets
        WHERE project_id = ? AND artifact_path <> '';
    )sql");
    sqlite3_bind_int64(targets.handle, 1, projectId);
    while ((result = sqlite3_step(targets.handle)) == SQLITE_ROW)
    {
        const auto *targetIdText =
            reinterpret_cast<const char *>(
                sqlite3_column_text(targets.handle, 0));
        const auto *artifactPathText =
            reinterpret_cast<const char *>(
                sqlite3_column_text(targets.handle, 1));
        if (!targetIdText || !artifactPathText)
            continue;

        const std::string artifactPath = artifactPathText;
        if (ambiguousArtifactPaths.find(artifactPath) !=
            ambiguousArtifactPaths.end())
            continue;
        const auto inserted = targetIdsByArtifact.emplace(
            artifactPath, targetIdText);
        if (!inserted.second)
        {
            targetIdsByArtifact.erase(artifactPath);
            ambiguousArtifactPaths.insert(artifactPath);
        }
    }
    checkSqlite(result, db, "Reading CMake target artifact paths");

    Statement deleteInvocations(
        db, "DELETE FROM build_invocations WHERE project_id = ?;");
    sqlite3_bind_int64(deleteInvocations.handle, 1, projectId);
    checkSqlite(
        sqlite3_step(deleteInvocations.handle),
        db,
        "Deleting stale build invocations");

    Statement insert(db, R"sql(
        INSERT INTO build_invocations (
            id, project_id, source_file_id, tool,
            build_directory, target, configuration, output_path,
            build_target_id, source_line
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?);
    )sql");

    for (const InvocationFile &file : invocationFiles)
    {
        std::map<std::string, std::uint32_t> occurrenceCounts;
        for (const BuildInvocation &invocation : file.invocations)
        {
            std::string buildDirectory;
            if (!invocation.buildDirectory.empty())
                buildDirectory = normalizedRelativePath(
                    fromUtf8(invocation.buildDirectory));

            const std::string identity =
                file.relativePath + "|" +
                invocation.tool + "|" +
                buildDirectory + "|" +
                invocation.target + "|" +
                invocation.configuration;
            const std::string artifactIdentity =
                invocation.outputPath.empty()
                    ? identity
                    : identity + "|OUTPUT|" + invocation.outputPath;
            const std::uint32_t occurrence =
                ++occurrenceCounts[artifactIdentity];
            const std::string id = generateStableId(
                "BUILD_INVOCATION|" + artifactIdentity + "|" +
                std::to_string(occurrence));
            const auto targetId = targetIdsByArtifact.find(
                invocation.outputPath);

            sqlite3_bind_text(
                insert.handle,
                1,
                id.c_str(),
                -1,
                SQLITE_TRANSIENT);
            sqlite3_bind_int64(insert.handle, 2, projectId);
            sqlite3_bind_int64(insert.handle, 3, file.fileId);
            sqlite3_bind_text(
                insert.handle,
                4,
                invocation.tool.c_str(),
                -1,
                SQLITE_TRANSIENT);
            sqlite3_bind_text(
                insert.handle,
                5,
                buildDirectory.c_str(),
                -1,
                SQLITE_TRANSIENT);
            sqlite3_bind_text(
                insert.handle,
                6,
                invocation.target.c_str(),
                -1,
                SQLITE_TRANSIENT);
            sqlite3_bind_text(
                insert.handle,
                7,
                invocation.configuration.c_str(),
                -1,
                SQLITE_TRANSIENT);
            sqlite3_bind_text(
                insert.handle,
                8,
                invocation.outputPath.c_str(),
                -1,
                SQLITE_TRANSIENT);
            if (targetId == targetIdsByArtifact.end())
                sqlite3_bind_null(insert.handle, 9);
            else
                sqlite3_bind_text(
                    insert.handle,
                    9,
                    targetId->second.c_str(),
                    -1,
                    SQLITE_TRANSIENT);
            sqlite3_bind_int64(
                insert.handle,
                10,
                invocation.line);
            checkSqlite(
                sqlite3_step(insert.handle),
                db,
                "Saving build invocation");
            checkSqlite(
                sqlite3_reset(insert.handle),
                db,
                "Resetting build invocation insert");
            checkSqlite(
                sqlite3_clear_bindings(insert.handle),
                db,
                "Clearing build invocation insert bindings");
        }
    }

}

void rebuildProcessLaunchIndex(
    sqlite3 *db,
    long long projectId,
    const fs::path &workspace)
{
    struct ResolvedLaunch
    {
        struct FileAccess
        {
            std::string kind;
            std::string path;
            std::string mode;
            std::optional<long long> fileId;
        };

        std::string targetId;
        std::string argumentsJson;
        std::vector<FileAccess> fileAccesses;
        std::uint32_t line;
    };
    struct LaunchFile
    {
        long long fileId;
        std::string relativePath;
        std::vector<ResolvedLaunch> launches;
    };

    std::map<std::string, std::string> targetIdsByArtifactPath;
    std::set<std::string> ambiguousArtifactPaths;
    Statement targets(db, R"sql(
        SELECT id, artifact_path
        FROM build_targets
        WHERE project_id = ? AND kind = 'EXECUTABLE'
            AND artifact_path <> '';
    )sql");
    sqlite3_bind_int64(targets.handle, 1, projectId);

    int result = SQLITE_OK;
    while ((result = sqlite3_step(targets.handle)) == SQLITE_ROW)
    {
        const auto *targetIdText =
            reinterpret_cast<const char *>(
                sqlite3_column_text(targets.handle, 0));
        const auto *artifactPathText =
            reinterpret_cast<const char *>(
                sqlite3_column_text(targets.handle, 1));
        if (!targetIdText || !artifactPathText)
            continue;

        const fs::path artifactPath = fromUtf8(artifactPathText);
        if (!isWorkspaceRelativePath(artifactPath))
            continue;
        const std::string normalizedPath =
            normalizedRelativePath(artifactPath);
        if (ambiguousArtifactPaths.find(normalizedPath) !=
            ambiguousArtifactPaths.end())
            continue;
        const auto inserted = targetIdsByArtifactPath.emplace(
            normalizedPath, targetIdText);
        if (!inserted.second)
        {
            targetIdsByArtifactPath.erase(normalizedPath);
            ambiguousArtifactPaths.insert(normalizedPath);
        }
    }
    checkSqlite(result, db, "Reading executable targets for process launches");

    std::map<std::string, long long> indexedFileIdsByPath;
    Statement indexedFiles(db, R"sql(
        SELECT f.id, f.relative_path
        FROM files AS f
        JOIN seen_files AS seen ON seen.relative_path = f.relative_path
        WHERE f.project_id = ?;
    )sql");
    sqlite3_bind_int64(indexedFiles.handle, 1, projectId);
    while ((result = sqlite3_step(indexedFiles.handle)) == SQLITE_ROW)
    {
        const auto *relativePathText =
            reinterpret_cast<const char *>(
                sqlite3_column_text(indexedFiles.handle, 1));
        if (relativePathText)
        {
            indexedFileIdsByPath.emplace(
                normalizedRelativePath(fromUtf8(relativePathText)),
                sqlite3_column_int64(indexedFiles.handle, 0));
        }
    }
    checkSqlite(result, db, "Reading indexed files for process I/O");

    std::vector<LaunchFile> launchFiles;
    Statement files(db, R"sql(
        SELECT f.id, f.relative_path
        FROM files AS f
        JOIN seen_files AS seen ON seen.relative_path = f.relative_path
        WHERE f.project_id = ?
        ORDER BY f.relative_path;
    )sql");
    sqlite3_bind_int64(files.handle, 1, projectId);
    while ((result = sqlite3_step(files.handle)) == SQLITE_ROW)
    {
        const auto *relativePathText =
            reinterpret_cast<const char *>(
                sqlite3_column_text(files.handle, 1));
        if (!relativePathText)
            continue;

        const fs::path relativePath = fromUtf8(relativePathText);
        BuildInvocationFileKind fileKind;
        if (!getBuildInvocationFileKind(relativePath, fileKind) ||
            fileKind == BuildInvocationFileKind::Makefile ||
            relativePath.extension() == ".psd1")
            continue;

        std::vector<ProcessLaunch> parsedLaunches =
            parseProcessLaunches(
                readSource(workspace / relativePath),
                fileKind);
        LaunchFile file{
            sqlite3_column_int64(files.handle, 0),
            normalizedRelativePath(relativePath),
            {}};
        for (const ProcessLaunch &launch : parsedLaunches)
        {
            const fs::path executablePath =
                fromUtf8(launch.executablePath).lexically_normal();
            if (!executablePath.is_absolute())
                continue;
            const fs::path relativeExecutable =
                executablePath.lexically_relative(workspace);
            if (relativeExecutable.empty() ||
                !isWorkspaceRelativePath(relativeExecutable))
                continue;

            const std::string artifactPath =
                normalizedRelativePath(relativeExecutable);
            const auto target =
                targetIdsByArtifactPath.find(artifactPath);
            if (target == targetIdsByArtifactPath.end())
                continue;

            std::ostringstream argumentsJson;
            argumentsJson << "[";
            for (std::size_t i = 0; i < launch.arguments.size(); ++i)
            {
                if (i != 0)
                    argumentsJson << ",";
                argumentsJson << "\""
                              << escapeJson(launch.arguments[i]) << "\"";
            }
            argumentsJson << "]";

            std::vector<ResolvedLaunch::FileAccess> resolvedAccesses;
            for (const ProcessFileAccess &access : launch.fileAccesses)
            {
                const fs::path accessPath = fromUtf8(access.path);
                if (!accessPath.is_absolute())
                    continue;

                std::error_code canonicalError;
                const fs::path canonicalAccessPath =
                    fs::weakly_canonical(accessPath, canonicalError);
                if (canonicalError)
                    continue;

                const fs::path relativeAccessPath =
                    canonicalAccessPath.lexically_relative(workspace);
                if (relativeAccessPath.empty() ||
                    !isWorkspaceRelativePath(relativeAccessPath) ||
                    relativeAccessPath == fs::path("."))
                    continue;

                std::error_code existenceError;
                const bool accessPathExists =
                    fs::exists(canonicalAccessPath, existenceError);
                if (existenceError)
                    continue;
                if (accessPathExists)
                {
                    std::error_code directoryError;
                    if (fs::is_directory(
                            canonicalAccessPath,
                            directoryError) ||
                        directoryError)
                        continue;
                }

                const std::string normalizedAccessPath =
                    normalizedRelativePath(relativeAccessPath);
                const auto indexedFile =
                    indexedFileIdsByPath.find(normalizedAccessPath);
                const bool readsExistingFile =
                    access.kind == "STDIN_FROM" ||
                    access.kind == "READS_FILE";
                if (readsExistingFile &&
                    indexedFile == indexedFileIdsByPath.end())
                    continue;

                ResolvedLaunch::FileAccess resolvedAccess{
                    access.kind,
                    normalizedAccessPath,
                    access.mode,
                    std::nullopt};
                if (indexedFile != indexedFileIdsByPath.end())
                    resolvedAccess.fileId = indexedFile->second;
                resolvedAccesses.push_back(std::move(resolvedAccess));
            }

            file.launches.push_back({
                target->second,
                argumentsJson.str(),
                std::move(resolvedAccesses),
                launch.line});
        }
        launchFiles.push_back(std::move(file));
    }
    checkSqlite(result, db, "Reading process launch source files");

    Statement deleteLaunches(
        db, "DELETE FROM process_launches WHERE project_id = ?;");
    sqlite3_bind_int64(deleteLaunches.handle, 1, projectId);
    checkSqlite(
        sqlite3_step(deleteLaunches.handle),
        db,
        "Deleting stale process launches");

    Statement insertLaunch(db, R"sql(
        INSERT INTO process_launches (
            id, project_id, source_file_id, build_target_id,
            arguments_json, source_line
        ) VALUES (?, ?, ?, ?, ?, ?);
    )sql");
    Statement insertFileAccess(db, R"sql(
        INSERT INTO process_file_accesses (
            id, project_id, process_launch_id, file_id, file_path,
            access_kind, access_mode
        ) VALUES (?, ?, ?, ?, ?, ?, ?);
    )sql");
    for (const LaunchFile &file : launchFiles)
    {
        std::map<std::string, std::uint32_t> occurrenceCounts;
        for (const ResolvedLaunch &launch : file.launches)
        {
            const std::string identity =
                file.relativePath + "|" + launch.targetId + "|" +
                launch.argumentsJson;
            const std::uint32_t occurrence =
                ++occurrenceCounts[identity];
            const std::string id = generateStableId(
                "PROCESS_LAUNCH|" + identity + "|" +
                std::to_string(occurrence));

            sqlite3_bind_text(
                insertLaunch.handle,
                1,
                id.c_str(),
                -1,
                SQLITE_TRANSIENT);
            sqlite3_bind_int64(insertLaunch.handle, 2, projectId);
            sqlite3_bind_int64(insertLaunch.handle, 3, file.fileId);
            sqlite3_bind_text(
                insertLaunch.handle,
                4,
                launch.targetId.c_str(),
                -1,
                SQLITE_TRANSIENT);
            sqlite3_bind_text(
                insertLaunch.handle,
                5,
                launch.argumentsJson.c_str(),
                -1,
                SQLITE_TRANSIENT);
            sqlite3_bind_int64(
                insertLaunch.handle,
                6,
                launch.line);
            checkSqlite(
                sqlite3_step(insertLaunch.handle),
                db,
                "Saving process launch");
            checkSqlite(
                sqlite3_reset(insertLaunch.handle),
                db,
                "Resetting process launch insert");
            checkSqlite(
                sqlite3_clear_bindings(insertLaunch.handle),
                db,
                "Clearing process launch insert bindings");

            for (const ResolvedLaunch::FileAccess &access :
                 launch.fileAccesses)
            {
                const std::string accessId = generateStableId(
                    "PROCESS_FILE_ACCESS|" + id + "|" + access.kind + "|" +
                    access.mode + "|" + access.path);
                sqlite3_bind_text(
                    insertFileAccess.handle,
                    1,
                    accessId.c_str(),
                    -1,
                    SQLITE_TRANSIENT);
                sqlite3_bind_int64(insertFileAccess.handle, 2, projectId);
                sqlite3_bind_text(
                    insertFileAccess.handle,
                    3,
                    id.c_str(),
                    -1,
                    SQLITE_TRANSIENT);
                if (access.fileId)
                {
                    sqlite3_bind_int64(
                        insertFileAccess.handle,
                        4,
                        *access.fileId);
                }
                else
                {
                    sqlite3_bind_null(insertFileAccess.handle, 4);
                }
                sqlite3_bind_text(
                    insertFileAccess.handle,
                    5,
                    access.path.c_str(),
                    -1,
                    SQLITE_TRANSIENT);
                sqlite3_bind_text(
                    insertFileAccess.handle,
                    6,
                    access.kind.c_str(),
                    -1,
                    SQLITE_TRANSIENT);
                sqlite3_bind_text(
                    insertFileAccess.handle,
                    7,
                    access.mode.c_str(),
                    -1,
                    SQLITE_TRANSIENT);
                checkSqlite(
                    sqlite3_step(insertFileAccess.handle),
                    db,
                    "Saving process file access");
                checkSqlite(
                    sqlite3_reset(insertFileAccess.handle),
                    db,
                    "Resetting process file access insert");
                checkSqlite(
                    sqlite3_clear_bindings(insertFileAccess.handle),
                    db,
                    "Clearing process file access insert bindings");
            }
        }
    }
}

void parseAndSaveSourceFile(
    sqlite3 *db,
    long long projectId,
    const fs::path &filePath,
    const std::string &relativePath,
    const std::string &contentHash,
    const std::string &language)
{
    const std::string source = readSource(filePath);
    ParserResult result;
    if (isCSourceLanguage(language))
    {
        result = parseCSource(source, relativePath);
    }
    else if (isTypeScriptSourceLanguage(language))
    {
        result = filePath.extension() == ".tsx"
                     ? parseTsxSource(source, relativePath)
                     : parseTypeScriptSource(source, relativePath);
    }
    else if (isJavaScriptSourceLanguage(language))
    {
        result = parseJavaScriptSource(source, relativePath);
    }
    else if (isPythonSourceLanguage(language))
    {
        result = parsePythonSource(source, relativePath);
    }
    else if (isJavaSourceLanguage(language))
    {
        result = parseJavaSource(source, relativePath);
    }
    else if (isGoSourceLanguage(language))
    {
        result = parseGoSource(source, relativePath);
    }
    else if (isCSharpSourceLanguage(language))
    {
        result = parseCSharpSource(source, relativePath);
    }
    else if (isRustSourceLanguage(language))
    {
        result = parseRustSource(source, relativePath);
    }
    else if (isPhpSourceLanguage(language))
    {
        result = parsePhpSource(source, relativePath);
    }
    else if (isPerlSourceLanguage(language))
    {
        result = parsePerlSource(source, relativePath);
    }
    else if (isRubySourceLanguage(language))
    {
        result = parseRubySource(source, relativePath);
    }
    else if (isShellSourceLanguage(language))
    {
        result = parseShellSource(source, relativePath);
    }
    else if (isPowerShellSourceLanguage(language))
    {
        result = parsePowerShellSource(source, relativePath);
    }
    else
    {
        result = parseCppSource(source, relativePath);
    }

    for (const std::string &diagnostic : result.diagnostics)
        std::cerr << relativePath << ": " << diagnostic << '\n';

    if (result.hasSyntaxErrors)
    {
        throw std::runtime_error(
            language + " syntax errors detected; recovered symbols were not indexed");
    }

    persistParseResult(db, projectId, relativePath, result);
    markSourceFileParsed(db, projectId, relativePath, contentHash);
}

void markFileAsSeen(sqlite3 *db, const std::string &relativePath)
{
    Statement statement(db,
                        "INSERT OR IGNORE INTO seen_files (relative_path) VALUES (?);");

    sqlite3_bind_text(
        statement.handle,
        1,
        relativePath.c_str(),
        -1,
        SQLITE_TRANSIENT);

    checkSqlite(
        sqlite3_step(statement.handle),
        db,
        "Marking file as seen");
}

void deleteStaleFiles(sqlite3 *db, long long projectId)
{
    Statement statement(db, R"sql(
        DELETE FROM files
        WHERE project_id = ?
          AND relative_path NOT IN (
              SELECT relative_path FROM seen_files
          );
    )sql");

    sqlite3_bind_int64(statement.handle, 1, projectId);

    checkSqlite(
        sqlite3_step(statement.handle),
        db,
        "Deleting stale file records");

    std::cout.flush();
}

void completeAnalysisRun(
    sqlite3 *db,
    long long runId,
    int totalFiles,
    bool scanHadErrors)
{
    Statement statement(db,
                        "UPDATE analysis_runs SET "
                        "completed_at = ?, total_files = ?, status = ? "
                        "WHERE id = ?;");

    const std::string timestamp = currentTimestamp();
    const std::string status =
        scanHadErrors ? "completed_with_errors" : "completed_clean";

    sqlite3_bind_text(statement.handle, 1, timestamp.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(statement.handle, 2, totalFiles);
    sqlite3_bind_text(statement.handle, 3, status.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(statement.handle, 4, runId);

    checkSqlite(sqlite3_step(statement.handle), db, "Completing analysis run");
}

long long queryImpactEvidenceCount(
    sqlite3 *db,
    long long projectId,
    const char *sql,
    const char *context)
{
    Statement statement(db, sql);
    sqlite3_bind_int64(statement.handle, 1, projectId);

    const int result = sqlite3_step(statement.handle);
    if (result != SQLITE_ROW)
        throw std::runtime_error(
            std::string(context) + ": " + sqlite3_errmsg(db));
    return sqlite3_column_int64(statement.handle, 0);
}

UnifiedGraphImpactEvidence loadUnifiedGraphImpactEvidence(
    sqlite3 *db,
    long long projectId,
    const std::string &profileName,
    const UnifiedGraphFilters &filters,
    bool rootFound)
{
    UnifiedGraphImpactEvidence evidence;
    if (!rootFound)
    {
        evidence.status = "not_applicable";
        return evidence;
    }

    bool needsFileDependencies = profileName == "file-dependents";
    bool needsCalls = profileName == "callers" ||
                      profileName == "symbol-dependents";
    bool needsInheritance = profileName == "subclasses" ||
                            profileName == "symbol-dependents";
    bool needsSymbolReferences = profileName == "symbol-dependents";
    bool needsBuildTargetSources = profileName == "build-targets" ||
                                   profileName == "process-impact";
    const bool needsProcessFileAccesses =
        profileName == "process-impact";

    if (profileName == "custom")
    {
        if (filters.edgeKinds.empty())
            evidence.unclassifiedEdgeKinds = true;
        for (const std::string &kind : filters.edgeKinds)
        {
            if (kind == "INCLUDES")
                needsFileDependencies = true;
            else if (kind == "CALLS")
                needsCalls = true;
            else if (kind == "INHERITS")
                needsInheritance = true;
            else if (kind == "REFERENCES")
                needsSymbolReferences = true;
            else if (kind == "DECLARES_SOURCE" ||
                     kind == "RESOLVES_TO_FILE")
                needsBuildTargetSources = true;
            else
                evidence.unclassifiedEdgeKinds = true;
        }
    }

    {
        Statement latestRun(db, R"sql(
            SELECT status
            FROM analysis_runs
            WHERE project_id = ?
            ORDER BY id DESC
            LIMIT 1;
        )sql");
        sqlite3_bind_int64(latestRun.handle, 1, projectId);
        const int result = sqlite3_step(latestRun.handle);
        if (result == SQLITE_ROW)
        {
            const auto *statusText =
                reinterpret_cast<const char *>(
                    sqlite3_column_text(latestRun.handle, 0));
            const std::string status = statusText ? statusText : "";
            if (status == "completed_clean")
                evidence.analysisRunStatus = "clean";
            else if (status == "completed_with_errors")
                evidence.analysisRunStatus = "errors";
            else
                evidence.analysisRunStatus = "unknown";
        }
        else if (result == SQLITE_DONE)
        {
            evidence.analysisRunStatus = "missing";
        }
        else
        {
            throw std::runtime_error(
                "Reading latest analysis run failed: " +
                std::string(sqlite3_errmsg(db)));
        }
    }

    {
        Statement sourceFiles(db, R"sql(
            SELECT language, content_hash, cpp_parse_hash
            FROM files
            WHERE project_id = ?;
        )sql");
        sqlite3_bind_int64(sourceFiles.handle, 1, projectId);

        int result = SQLITE_OK;
        while ((result = sqlite3_step(sourceFiles.handle)) == SQLITE_ROW)
        {
            const auto *languageText =
                reinterpret_cast<const char *>(
                    sqlite3_column_text(sourceFiles.handle, 0));
            const auto *contentHashText =
                reinterpret_cast<const char *>(
                    sqlite3_column_text(sourceFiles.handle, 1));
            const auto *parseHashText =
                reinterpret_cast<const char *>(
                    sqlite3_column_text(sourceFiles.handle, 2));
            const std::string language = languageText ? languageText : "";
            const std::string contentHash =
                contentHashText ? contentHashText : "";
            const std::string parseHash =
                parseHashText ? parseHashText : "";
            if (isIndexedSourceLanguage(language) &&
                contentHash != parseHash)
            {
                ++evidence.unparsedSourceFiles;
            }
        }
        if (result != SQLITE_DONE)
            throw std::runtime_error(
                "Reading source parse coverage failed: " +
                std::string(sqlite3_errmsg(db)));
    }

    if (needsFileDependencies)
    {
        evidence.unresolvedFileDependencies = queryImpactEvidenceCount(
            db,
            projectId,
            R"sql(
                SELECT COUNT(*)
                FROM file_dependencies AS d
                JOIN files AS f ON f.id = d.source_file_id
                WHERE f.project_id = ? AND d.target_file_id IS NULL;
            )sql",
            "Counting unresolved file dependencies");
    }
    if (needsBuildTargetSources)
    {
        evidence.unresolvedBuildTargetSources = queryImpactEvidenceCount(
            db,
            projectId,
            R"sql(
                SELECT COUNT(*)
                FROM build_target_sources AS source
                JOIN build_targets AS target
                  ON target.id = source.build_target_id
                WHERE target.project_id = ?
                  AND source.source_file_id IS NULL;
            )sql",
            "Counting unresolved build target sources");
    }
    if (needsProcessFileAccesses)
    {
        evidence.unresolvedProcessFileAccesses = queryImpactEvidenceCount(
            db,
            projectId,
            R"sql(
                SELECT COUNT(*)
                FROM process_file_accesses AS access
                JOIN process_launches AS launch
                  ON launch.id = access.process_launch_id
                 AND launch.project_id = access.project_id
                WHERE access.project_id = ?
                  AND (
                      access.file_id IS NULL
                      OR NOT EXISTS (
                          SELECT 1
                          FROM files AS file
                          WHERE file.id = access.file_id
                            AND file.project_id = access.project_id
                      )
                  );
            )sql",
            "Counting unresolved process file accesses");
    }
    if (needsCalls)
    {
        evidence.callSiteResolutionUnavailable = queryImpactEvidenceCount(
            db,
            projectId,
            R"sql(
                SELECT COUNT(*)
                FROM call_sites AS c
                JOIN files AS f ON f.id = c.source_file_id
                WHERE f.project_id = ?;
            )sql",
            "Counting call-site evidence");
    }
    if (needsInheritance)
    {
        evidence.inheritanceResolutionUnavailable =
            queryImpactEvidenceCount(
                db,
                projectId,
                R"sql(
                    SELECT COUNT(*)
                    FROM inheritance_references AS r
                    JOIN files AS f ON f.id = r.source_file_id
                    WHERE f.project_id = ?;
                )sql",
                "Counting inheritance evidence");
    }
    if (needsSymbolReferences)
    {
        evidence.symbolReferenceResolutionUnavailable =
            queryImpactEvidenceCount(
                db,
                projectId,
                R"sql(
                    SELECT COUNT(*)
                    FROM symbol_reference_sites AS r
                    JOIN files AS f ON f.id = r.source_file_id
                    WHERE f.project_id = ?;
                )sql",
                "Counting symbol-reference evidence");
    }

    const bool knownIncomplete =
        evidence.analysisRunStatus == "errors" ||
        evidence.unparsedSourceFiles > 0 ||
        evidence.unresolvedFileDependencies > 0 ||
        evidence.unresolvedBuildTargetSources > 0 ||
        evidence.unresolvedProcessFileAccesses > 0;
    const bool resolutionUnavailable =
        evidence.analysisRunStatus == "unknown" ||
        evidence.analysisRunStatus == "missing" ||
        evidence.unclassifiedEdgeKinds ||
        evidence.callSiteResolutionUnavailable > 0 ||
        evidence.inheritanceResolutionUnavailable > 0 ||
        evidence.symbolReferenceResolutionUnavailable > 0;

    if (knownIncomplete)
        evidence.status = "incomplete";
    else if (resolutionUnavailable)
        evidence.status = "unavailable";
    else
        evidence.status = "no_known_gaps";
    return evidence;
}

int runUnifiedGraphQuery(int argc, char *argv[])
{
    const std::string command = argv[1];
    const bool isTraversal = command == "--graph-traverse";
    const bool isPath = command == "--graph-path";
    const bool isImpact = command == "--graph-impact";
    const bool isSnapshot = command == "--graph-snapshot";
    const bool isImpactProfile = isImpact && argc == 8;
    const int expectedArgc = isSnapshot ? 3 : isTraversal
                                 ? 10
                                 : (isPath ? 11
                                           : (isImpact
                                                  ? (isImpactProfile ? 8 : 9)
                                                  : 7));
    if (argc != expectedArgc)
    {
        std::cerr
            << "Usage: codescope-engine --graph-snapshot <workspace-path>\n"
            << "   or: codescope-engine --graph-traverse <workspace-path> "
            << "<root-id> <outgoing|incoming> <max-depth> <max-nodes> "
            << "<max-edges> <node-types|-> <edge-kinds|->\n"
            << "   or: codescope-engine --graph-path <workspace-path> "
            << "<source-id> <target-id> <outgoing|incoming> <max-depth> "
            << "<max-nodes> <max-edges> <node-types|-> <edge-kinds|->\n"
            << "   or: codescope-engine --graph-cycles <workspace-path> "
            << "<max-nodes> <max-edges> <node-types|-> <edge-kinds|->\n"
            << "   or: codescope-engine --graph-impact <workspace-path> "
            << "<root-id> <max-depth> <max-nodes> <max-edges> "
            << "<node-types|-> <edge-kinds|->\n"
            << "   or: codescope-engine --graph-impact <workspace-path> "
            << "<root-id> <file-dependents|symbol-dependents|callers|"
            << "subclasses|build-targets|process-impact> "
            << "<max-depth> <max-nodes> <max-edges>\n";
        return 1;
    }

    sqlite3 *db = nullptr;
    bool transactionStarted = false;
    long long projectId = 0;
    std::string rootId;
    std::string sourceId;
    std::string targetId;
    std::string impactProfileName = "custom";
    std::string impactRootType;
    UnifiedGraphDirection direction = UnifiedGraphDirection::OUTGOING;
    std::size_t maxDepth = 0;
    std::size_t maxNodes = 0;
    std::size_t maxEdges = 0;
    UnifiedGraphFilters filters;
    UnifiedGraphTraversalResult traversalResult;
    UnifiedGraphImpactResult impactResult;
    UnifiedGraphImpactEvidence impactEvidence;
    std::vector<UnifiedGraphImpactPath> targetPaths;
    UnifiedGraphProcessImpactPathResult processPaths;
    UnifiedGraphPathResult pathResult;
    UnifiedGraphCyclesResult cyclesResult;
    UnifiedGraphSnapshot snapshot;

    try
    {
        if (isTraversal)
        {
            rootId = argv[3];
            direction = parseUnifiedGraphDirection(argv[4]);
            maxDepth = parseQueryLimit(argv[5], true);
            maxNodes = parseQueryLimit(argv[6], false);
            maxEdges = parseQueryLimit(argv[7], false);
            filters.nodeTypes = parseGraphFilterList(argv[8]);
            filters.edgeKinds = parseGraphFilterList(argv[9]);
        }
        else if (isPath)
        {
            sourceId = argv[3];
            targetId = argv[4];
            direction = parseUnifiedGraphDirection(argv[5]);
            maxDepth = parseQueryLimit(argv[6], true);
            maxNodes = parseQueryLimit(argv[7], false);
            maxEdges = parseQueryLimit(argv[8], false);
            filters.nodeTypes = parseGraphFilterList(argv[9]);
            filters.edgeKinds = parseGraphFilterList(argv[10]);
        }
        else if (isImpact)
        {
            rootId = argv[3];
            if (isImpactProfile)
            {
                const GraphImpactProfile profile =
                    parseGraphImpactProfile(argv[4]);
                impactProfileName = profile.name;
                impactRootType = profile.rootType;
                filters = profile.filters;
                maxDepth = parseQueryLimit(argv[5], true);
                maxNodes = parseQueryLimit(argv[6], false);
                maxEdges = parseQueryLimit(argv[7], false);
            }
            else
            {
                maxDepth = parseQueryLimit(argv[4], true);
                maxNodes = parseQueryLimit(argv[5], false);
                maxEdges = parseQueryLimit(argv[6], false);
                filters.nodeTypes = parseGraphFilterList(argv[7]);
                filters.edgeKinds = parseGraphFilterList(argv[8]);
            }
        }
        else if (!isSnapshot)
        {
            maxNodes = parseQueryLimit(argv[3], false);
            maxEdges = parseQueryLimit(argv[4], false);
            filters.nodeTypes = parseGraphFilterList(argv[5]);
            filters.edgeKinds = parseGraphFilterList(argv[6]);
        }

        const fs::path workspace = fromUtf8(argv[2]);
        if (!fs::exists(workspace) || !fs::is_directory(workspace))
            throw std::runtime_error("Invalid workspace directory");
        const fs::path canonicalWorkspace = fs::canonical(workspace);
        const fs::path databasePath =
            canonicalWorkspace / ".codescope" / "index.db";
        const std::string databasePathUtf8 = toUtf8(databasePath);

        const int openResult = sqlite3_open_v2(
            databasePathUtf8.c_str(),
            &db,
            SQLITE_OPEN_READONLY,
            nullptr);
        if (openResult != SQLITE_OK)
        {
            const std::string message =
                db ? sqlite3_errmsg(db) : "could not allocate database";
            throw std::runtime_error(
                "Opening CodeScope database failed: " + message);
        }

        executeSql(db, "BEGIN;");
        transactionStarted = true;
        projectId = readProjectId(db, toUtf8(canonicalWorkspace));
        snapshot = loadCoreGraphSnapshot(db, projectId);

        if (isTraversal)
        {
            traversalResult = traverseUnifiedGraph(
                snapshot,
                rootId,
                direction,
                maxDepth,
                maxNodes,
                maxEdges,
                filters);
        }
        else if (isPath)
        {
            pathResult = findUnifiedGraphPath(
                snapshot,
                sourceId,
                targetId,
                direction,
                maxDepth,
                maxNodes,
                maxEdges,
                filters);
        }
        else if (isImpact)
        {
            if (isImpactProfile)
            {
                const auto root = std::find_if(
                    snapshot.nodes.begin(),
                    snapshot.nodes.end(),
                    [&rootId](const UnifiedGraphNode &node) {
                        return node.id == rootId;
                    });
                if (root != snapshot.nodes.end() &&
                    root->type != impactRootType)
                {
                    throw std::invalid_argument(
                        "Impact profile '" + impactProfileName +
                        "' requires a " + impactRootType + " root");
                }
            }
            impactResult = queryUnifiedGraphImpact(
                snapshot,
                rootId,
                maxDepth,
                maxNodes,
                maxEdges,
                filters);
            impactEvidence = loadUnifiedGraphImpactEvidence(
                db,
                projectId,
                impactProfileName,
                filters,
                impactResult.rootFound);
            if (impactProfileName == "build-targets")
            {
                targetPaths = collectUnifiedGraphImpactPaths(
                    snapshot,
                    rootId,
                    impactResult,
                    "BUILD_TARGET");
            }
            else if (impactProfileName == "process-impact")
            {
                processPaths = collectUnifiedGraphProcessImpactPaths(
                    snapshot,
                    rootId,
                    impactResult,
                    maxDepth,
                    maxNodes,
                    maxEdges);
                impactResult.truncated = processPaths.truncated;
            }
        }
        else if (!isSnapshot)
        {
            cyclesResult = queryUnifiedGraphCycles(
                snapshot, maxNodes, maxEdges, filters);
        }

        executeSql(db, "COMMIT;");
        transactionStarted = false;

        const int closeResult = sqlite3_close(db);
        if (closeResult != SQLITE_OK)
            throw std::runtime_error("Closing graph query database failed");
        db = nullptr;
    }
    catch (const std::exception &error)
    {
        if (transactionStarted && db)
            sqlite3_exec(db, "ROLLBACK;", nullptr, nullptr, nullptr);
        if (db)
            sqlite3_close(db);
        std::cerr << "CodeScope graph query error: "
                  << error.what() << '\n';
        return 3;
    }

    if (isSnapshot)
    {
        std::cout << "{\"query\":\"graph-snapshot\",\"status\":\"ok\""
                  << ",\"projectId\":" << projectId << ",\"nodes\":";
        printUnifiedGraphNodesJson(snapshot.nodes);
        std::cout << ",\"edges\":";
        printUnifiedGraphEdgesJson(snapshot.edges);
        std::cout << "}\n";
    }
    else if (isTraversal)
    {
        printUnifiedTraversalJson(
            projectId,
            rootId,
            direction,
            maxDepth,
            maxNodes,
            maxEdges,
            filters,
            traversalResult);
    }
    else if (isPath)
    {
        printUnifiedPathJson(
            projectId,
            sourceId,
            targetId,
            direction,
            maxDepth,
            maxNodes,
            maxEdges,
            filters,
            pathResult);
    }
    else if (isImpact)
    {
        printUnifiedImpactJson(
            projectId,
            rootId,
            impactProfileName,
            maxDepth,
            maxNodes,
            maxEdges,
            filters,
            impactEvidence,
            targetPaths,
            processPaths,
            impactResult);
    }
    else
    {
        printUnifiedCyclesJson(
            projectId, maxNodes, maxEdges, filters, cyclesResult);
    }
    return 0;
}

int runExplorerQuery(int argc, char *argv[])
{
    if (argc != 3)
    {
        std::cerr
            << "Usage: codescope-engine --explore <workspace-path>\n";
        return 1;
    }

    const fs::path workspace = fs::canonical(fromUtf8(argv[2]));
    if (!fs::exists(workspace) || !fs::is_directory(workspace))
    {
        std::cerr << "Invalid workspace directory\n";
        return 2;
    }

    const fs::path databasePath =
        fs::canonical(workspace) / ".codescope" / "index.db";
    const std::string databasePathUtf8 = toUtf8(databasePath);

    sqlite3 *db = nullptr;
    const int openResult = sqlite3_open_v2(
        databasePathUtf8.c_str(),
        &db,
        SQLITE_OPEN_READONLY,
        nullptr);
    if (openResult != SQLITE_OK)
    {
        const std::string message =
            db != nullptr ? sqlite3_errmsg(db) : "unknown SQLite error";
        if (db != nullptr)
            sqlite3_close(db);
        std::cerr << "Cannot open CodeScope index: " << message << "\n";
        return 3;
    }

    try
    {
        const std::string rootPath = toUtf8(fs::canonical(workspace));
        const long long projectId = readProjectId(db, rootPath);

        std::cout << "{\"query\":\"explore\",\"status\":\"ok\",\"projectId\":"
                  << projectId;

        Statement fileRows(db, R"sql(
            SELECT relative_path, language
            FROM files
            WHERE project_id = ?
            ORDER BY relative_path COLLATE NOCASE, relative_path;
        )sql");
        sqlite3_bind_int64(fileRows.handle, 1, projectId);

        std::cout << ",\"files\":[";
        bool first = true;
        while (sqlite3_step(fileRows.handle) == SQLITE_ROW)
        {
            if (!first)
                std::cout << ",";
            first = false;
            std::cout << "{\"path\":\""
                      << escapeJson(reinterpret_cast<const char *>(
                             sqlite3_column_text(fileRows.handle, 0)))
                      << "\",\"language\":\""
                      << escapeJson(reinterpret_cast<const char *>(
                             sqlite3_column_text(fileRows.handle, 1)))
                      << "\"}";
        }
        std::cout << "]";

        Statement symbolRows(db, R"sql(
            SELECT s.id, s.kind, s.name, s.qualified_name,
                   s.signature, s.is_definition, s.access,
                   s.start_line, s.start_column, s.end_line, s.end_column,
                   f.relative_path
            FROM symbols AS s
            JOIN files AS f ON f.id = s.file_id
            WHERE f.project_id = ?
            ORDER BY s.kind COLLATE NOCASE, s.qualified_name COLLATE NOCASE,
                     s.id, f.relative_path COLLATE NOCASE;
        )sql");
        sqlite3_bind_int64(symbolRows.handle, 1, projectId);

        std::cout << ",\"symbols\":[";
        first = true;
        while (sqlite3_step(symbolRows.handle) == SQLITE_ROW)
        {
            if (!first)
                std::cout << ",";
            first = false;
            std::cout << "{\"id\":\""
                      << escapeJson(reinterpret_cast<const char *>(
                             sqlite3_column_text(symbolRows.handle, 0)))
                      << "\",\"kind\":\""
                      << escapeJson(reinterpret_cast<const char *>(
                             sqlite3_column_text(symbolRows.handle, 1)))
                      << "\",\"name\":\""
                      << escapeJson(reinterpret_cast<const char *>(
                             sqlite3_column_text(symbolRows.handle, 2)))
                      << "\",\"qualifiedName\":\""
                      << escapeJson(reinterpret_cast<const char *>(
                             sqlite3_column_text(symbolRows.handle, 3)))
                      << "\",\"signature\":\""
                      << escapeJson(reinterpret_cast<const char *>(
                             sqlite3_column_text(symbolRows.handle, 4)))
                      << "\",\"isDefinition\":"
                      << (sqlite3_column_int(symbolRows.handle, 5) ? "true" : "false")
                      << ",\"access\":\""
                      << escapeJson(reinterpret_cast<const char *>(
                             sqlite3_column_text(symbolRows.handle, 6)))
                      << "\",\"startLine\":"
                      << sqlite3_column_int(symbolRows.handle, 7)
                      << ",\"startColumn\":"
                      << sqlite3_column_int(symbolRows.handle, 8)
                      << ",\"endLine\":"
                      << sqlite3_column_int(symbolRows.handle, 9)
                      << ",\"endColumn\":"
                      << sqlite3_column_int(symbolRows.handle, 10)
                      << ",\"path\":\""
                      << escapeJson(reinterpret_cast<const char *>(
                             sqlite3_column_text(symbolRows.handle, 11)))
                      << "\"}";
        }
        std::cout << "]}\n";
    }
    catch (const std::exception &error)
    {
        sqlite3_close(db);
        std::cerr << "Explorer query failed: " << error.what() << "\n";
        return 3;
    }

    sqlite3_close(db);
    return 0;
}

int main(int argc, char *argv[])
{
    if (argc >= 3 &&
        std::string(argv[1]) == "--incremental")
    {
        // Parsed by the main workspace scan below.
    }
    else if (argc > 1 &&
             (std::string(argv[1]) == "--dependents" ||
              std::string(argv[1]) == "--cycles"))
    {
        return runGraphQuery(argc, argv);
    }
    else if (argc > 1 &&
             std::string(argv[1]) == "--explore")
    {
        return runExplorerQuery(argc, argv);
    }
    else if (argc > 1 &&
             (std::string(argv[1]) == "--graph-traverse" ||
              std::string(argv[1]) == "--graph-snapshot" ||
              std::string(argv[1]) == "--graph-path" ||
              std::string(argv[1]) == "--graph-cycles" ||
              std::string(argv[1]) == "--graph-impact"))
    {
        return runUnifiedGraphQuery(argc, argv);
    }
    bool forceHash = false;
    bool incrementalMode = false;
    std::set<std::string, RelativePathLess> affectedPaths;
    fs::path workspace;

    if (argc >= 3 &&
        std::string(argv[1]) == "--incremental")
    {
        incrementalMode = true;
        workspace = fromUtf8(argv[2]);
        for (int index = 3; index < argc; ++index)
        {
            std::string relativePath(argv[index]);
            std::replace(
                relativePath.begin(),
                relativePath.end(),
                '\\',
                '/');
            affectedPaths.insert(relativePath);
        }
    }
    else if (argc == 2)
    {
        workspace = fromUtf8(argv[1]);
    }
    else if (argc == 3 && std::string(argv[1]) == "--verify-hashes")
    {
        forceHash = true;
        workspace = fromUtf8(argv[2]);
    }
    else
    {
        std::cerr
            << "Usage: codescope-engine [--verify-hashes] <workspace-path>\n"
            << "   or: codescope-engine --explore <workspace-path>\n"
            << "   or: codescope-engine --graph-snapshot <workspace-path>\n"
            << "   or: codescope-engine --incremental <workspace-path> "
            << "<relative-path> [<relative-path> ...]\n"
            << "   or: codescope-engine --dependents <workspace-path> "
            << "<symbol-id> <max-depth> <max-nodes>\n"
            << "   or: codescope-engine --cycles <workspace-path> "
            << "<max-nodes>\n"
            << "   or: codescope-engine --graph-traverse <workspace-path> "
            << "<root-id> <outgoing|incoming> <max-depth> <max-nodes> "
            << "<max-edges> <node-types|-> <edge-kinds|->\n"
            << "   or: codescope-engine --graph-path <workspace-path> "
            << "<source-id> <target-id> <outgoing|incoming> <max-depth> "
            << "<max-nodes> <max-edges> <node-types|-> <edge-kinds|->\n"
            << "   or: codescope-engine --graph-cycles <workspace-path> "
            << "<max-nodes> <max-edges> <node-types|-> <edge-kinds|->\n"
            << "   or: codescope-engine --graph-impact <workspace-path> "
            << "<root-id> <max-depth> <max-nodes> <max-edges> "
            << "<node-types|-> <edge-kinds|->\n";
        return 1;
    }

    if (!fs::exists(workspace) || !fs::is_directory(workspace))
    {
        std::cerr << "Invalid workspace directory\n";
        return 2;
    }

    sqlite3 *db = nullptr;
    bool transactionStarted = false;

    try
    {
        workspace = fs::canonical(workspace);

        if (incrementalMode)
        {
            if (affectedPaths.empty())
                throw std::invalid_argument(
                    "Incremental analysis requires at least one relative file path");

            std::set<std::string, RelativePathLess> normalizedPaths;
            for (const std::string &affectedPath : affectedPaths)
            {
                const fs::path requested = fromUtf8(affectedPath).lexically_normal();
                if (requested.empty() || requested == fs::path(".") ||
                    !isWorkspaceRelativePath(requested))
                    throw std::invalid_argument(
                        "Incremental path must be a workspace-relative file path: " +
                        affectedPath);
                const fs::path absolute = fs::weakly_canonical(workspace / requested);
                const fs::path relative = absolute.lexically_relative(workspace);
                if (relative.empty() || relative == fs::path(".") ||
                    !isWorkspaceRelativePath(relative))
                    throw std::invalid_argument(
                        "Incremental path resolves outside the workspace: " +
                        affectedPath);
                if (fs::is_directory(absolute))
                    throw std::invalid_argument(
                        "Incremental path must identify a file, not a directory: " +
                        affectedPath);
                normalizedPaths.insert(normalizedRelativePath(relative));
            }
            affectedPaths = std::move(normalizedPaths);
        }

        const fs::path databaseDirectory = workspace / ".codescope";
        fs::create_directories(databaseDirectory);

        const fs::path databasePath = databaseDirectory / "index.db";
        const std::string databasePathUtf8 = toUtf8(databasePath);

        checkSqlite(
            sqlite3_open(databasePathUtf8.c_str(), &db),
            db,
            "Opening CodeScope database");

        migrateSchema(db);
        executeSql(db, "PRAGMA journal_mode = WAL;");

        const std::string projectName = toUtf8(workspace.filename());
        const std::string rootPath = toUtf8(workspace);

        const long long projectId =
            getProjectId(db, rootPath, projectName);

        const bool incrementalRequested = incrementalMode;
        if (incrementalMode && !hasIncrementalBaseline(db, projectId))
        {
            incrementalMode = false;
            std::cerr << "No clean verified incremental baseline; running a full scan.\n";
        }

        const char *scanMode = incrementalMode ? "incremental"
                               : (forceHash || incrementalRequested) ? "full"
                                                                     : "unverified";
        const long long runId = startAnalysisRun(db, projectId, scanMode);

        executeSql(db, "BEGIN TRANSACTION;");
        transactionStarted = true;

        normalizeStoredFilePaths(db, projectId);

        executeSql(db, R"sql(CREATE TEMP TABLE IF NOT EXISTS seen_files (
                    relative_path TEXT PRIMARY KEY
                );
                DELETE FROM seen_files;
            )sql");

        std::map<std::string, int> languageCounts;
        int totalFiles = 0;
        int unknownFiles = 0;
        long long unchangedFiles = 0;
        bool scanHadErrors = false;
        int indexingWarningCount = 0;

        for (fs::recursive_directory_iterator it(workspace), end; it != end; ++it)
        {

            if (it->is_directory())
            {
                if (IGNORED_DIRS.find(
                        it->path().filename().string()) != IGNORED_DIRS.end())
                {
                    it.disable_recursion_pending();
                }
                continue;
            }

            if (!it->is_regular_file())
            {
                continue;
            }

            std::string relativePath =
                toUtf8(fs::relative(it->path(), workspace));
            std::replace(
                relativePath.begin(),
                relativePath.end(),
                '\\',
                '/');

            if (incrementalMode &&
                affectedPaths.find(relativePath) == affectedPaths.end())
            {
                const std::string language = detectLanguage(it->path());
                markFileAsSeen(db, relativePath);
                languageCounts[language]++;
                totalFiles++;
                if (language == "Unknown")
                {
                    unknownFiles++;
                }
                unchangedFiles++;
                continue;
            }

            bool fileSavepointStarted = false;

            try
            {
                executeSql(db, "SAVEPOINT index_file;");
                fileSavepointStarted = true;

                const std::string language = detectLanguage(it->path());

                // Check whether the file has changed.
                std::string calculatedHash;

                const FileChangeStatus changeStatus =
                    checkFileChanges(
                        db,
                        projectId,
                        relativePath,
                        it->path(),
                        forceHash || incrementalRequested,
                        calculatedHash);

                if (changeStatus == FileChangeStatus::Unchanged)
                {
                    if (isIndexedSourceLanguage(language))
                    {
                        std::string contentHash;
                        if (needsSourceParsing(
                                db,
                                projectId,
                                relativePath,
                                contentHash))
                        {
                            parseAndSaveSourceFile(
                                db,
                                projectId,
                                it->path(),
                                relativePath,
                                contentHash,
                                language);
                        }
                    }

                    markFileAsSeen(db, relativePath);
                    unchangedFiles++;
                }
                else
                {
                    if (calculatedHash.empty())
                    {
                        calculatedHash = sha256File(it->path());
                    }

                    saveFile(
                        db,
                        projectId,
                        workspace,
                        it->path(),
                        calculatedHash);

                    if (isIndexedSourceLanguage(language))
                    {
                        std::string contentHash;
                        if (needsSourceParsing(
                                db,
                                projectId,
                                relativePath,
                                contentHash))
                        {
                            parseAndSaveSourceFile(
                                db,
                                projectId,
                                it->path(),
                                relativePath,
                                contentHash,
                                language);
                        }
                    }

                    markFileAsSeen(db, relativePath);
                }

                executeSql(db, "RELEASE index_file;");
                fileSavepointStarted = false;

                languageCounts[language]++;
                totalFiles++;

                if (language == "Unknown")
                {
                    unknownFiles++;
                }
            }
            catch (const std::exception &error)
            {
                if (fileSavepointStarted)
                {
                    executeSql(db, "ROLLBACK TO index_file;");
                    executeSql(db, "RELEASE index_file;");
                }

                scanHadErrors = true;
                indexingWarningCount++;
                std::cerr << "File indexing warning: "
                          << toUtf8(it->path()) << ": "
                          << error.what() << '\n';
            }
        }

        std::cerr << "Unchanged files skipped: " << unchangedFiles << '\n';

        if (!scanHadErrors &&
            !rebuildCMakeTargetIndex(db, projectId, workspace))
        {
            scanHadErrors = true;
            indexingWarningCount++;
        }

        if (!scanHadErrors)
        {
            rebuildBuildInvocationIndex(db, projectId, workspace);
            rebuildProcessLaunchIndex(db, projectId, workspace);
        }

        if (!scanHadErrors)
        {
            deleteStaleFiles(db, projectId);
            resolveCppIncludes(db, projectId);
            resolveCppDefinitions(db, projectId);
            resolveCppCalls(db, projectId);
            resolveCppInheritance(db, projectId);
            resolveCppSymbolReferences(db, projectId);
            std::cerr << "Stale file cleanup completed.\n";
        }
        else
        {
            std::cerr << "Stale file cleanup skipped because indexing errors occurred.\n";
        }

        completeAnalysisRun(db, runId, totalFiles, scanHadErrors);

        {
            Statement updateProject(
                db, "UPDATE projects SET project_name = ?, updated_at = ? WHERE id = ?;");

            const std::string timestamp = currentTimestamp();

            sqlite3_bind_text(updateProject.handle, 1, projectName.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(updateProject.handle, 2, timestamp.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(updateProject.handle, 3, projectId);

            checkSqlite(sqlite3_step(updateProject.handle), db, "Updating project");
        }

        executeSql(db, "COMMIT;");
        transactionStarted = false;

        std::cout << "{";
        std::cout << "\"project\":\""
                  << escapeJson(projectName) << "\",";
        std::cout << "\"totalFiles\":" << totalFiles << ",";
        std::cout << "\"unknownFiles\":" << unknownFiles << ",";
        std::cout << "\"status\":\""
                  << (scanHadErrors ? "completed_with_errors" : "completed_clean")
                  << "\",";
        std::cout << "\"indexingWarnings\":" << indexingWarningCount << ",";
        std::cout << "\"incremental\":" << (incrementalMode ? "true" : "false") << ",";
        std::cout << "\"incrementalFallback\":"
                  << (incrementalRequested && !incrementalMode ? "true" : "false")
                  << ",";
        std::cout << "\"affectedFiles\":" << affectedPaths.size() << ",";
        std::cout << "\"projectId\":" << projectId << ",";
        std::cout << "\"analysisRunId\":" << runId << ",";
        std::cout << "\"databasePath\":\""
                  << escapeJson(databasePathUtf8) << "\",";
        std::cout << "\"languages\":{";

        bool first = true;

        for (const auto &[language, count] : languageCounts)
        {
            if (!first)
                std::cout << ",";
            first = false;

            std::cout << "\""
                      << escapeJson(language)
                      << "\":" << count;
        }

        std::cout << "}}\n";

        sqlite3_close(db);
        return 0;
    }
    catch (const std::exception &error)
    {
        if (transactionStarted && db)
        {
            char *rollbackError = nullptr;
            if (sqlite3_exec(db, "ROLLBACK;", nullptr, nullptr, &rollbackError) != SQLITE_OK)
                std::cerr << "CodeScope rollback failed: "
                          << (rollbackError ? rollbackError : sqlite3_errmsg(db)) << '\n';
            sqlite3_free(rollbackError);
        }

        std::cerr << "CodeScope engine error: "
                  << error.what() << '\n';

        if (db)
        {
            sqlite3_close(db);
        }

        return 3;
    }
}
