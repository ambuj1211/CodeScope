#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include <sqlite3.h>

struct GraphQueryNode
{
    std::string id;
    std::string kind;
    std::string qualifiedName;
    std::size_t depth = 0;
};

struct GraphQueryEdge
{
    std::string id;
    std::string kind;
    std::string sourceId;
    std::string targetId;
};

struct UnifiedGraphNode
{
    std::string id;
    std::string type;
    std::string kind;
    std::string label;
    std::string path;
};

struct UnifiedGraphEdge
{
    std::string id;
    std::string kind;
    std::string sourceId;
    std::string targetId;
};

struct UnifiedGraphSnapshot
{
    std::vector<UnifiedGraphNode> nodes;
    std::vector<UnifiedGraphEdge> edges;
};

enum class UnifiedGraphDirection
{
    OUTGOING,
    INCOMING
};

struct UnifiedGraphFilters
{
    std::vector<std::string> nodeTypes;
    std::vector<std::string> edgeKinds;
};

struct UnifiedGraphTraversalResult
{
    bool rootFound = false;
    bool truncated = false;
    std::vector<UnifiedGraphNode> nodes;
    std::vector<UnifiedGraphEdge> edges;
};

struct UnifiedGraphImpactNode
{
    UnifiedGraphNode node;
    std::size_t depth = 0;
};

struct UnifiedGraphImpactResult
{
    bool rootFound = false;
    bool truncated = false;
    std::vector<UnifiedGraphImpactNode> directImpacts;
    std::vector<UnifiedGraphImpactNode> indirectImpacts;
    std::vector<UnifiedGraphEdge> edges;
};

struct UnifiedGraphImpactPath
{
    UnifiedGraphNode target;
    std::size_t depth = 0;
    std::vector<UnifiedGraphNode> nodes;
    std::vector<UnifiedGraphEdge> edges;
};

struct UnifiedGraphProcessImpactPath
{
    std::string launchId;
    std::string accessId;
    std::string fileId;
    std::string fileResolution;
    std::vector<UnifiedGraphNode> nodes;
    std::vector<UnifiedGraphEdge> edges;
};

struct UnifiedGraphProcessImpactPathResult
{
    bool truncated = false;
    std::vector<UnifiedGraphProcessImpactPath> paths;
};

struct UnifiedGraphPathResult
{
    bool sourceFound = false;
    bool targetFound = false;
    bool found = false;
    bool truncated = false;
    std::vector<UnifiedGraphNode> nodes;
    std::vector<UnifiedGraphEdge> edges;
};

struct UnifiedGraphCyclesResult
{
    bool truncated = false;
    std::vector<std::vector<std::string>> cycles;
};

struct DependentsQueryResult
{
    bool rootFound = false;
    bool truncated = false;
    std::vector<GraphQueryNode> nodes;
    std::vector<GraphQueryEdge> edges;
};

struct CyclesQueryResult
{
    bool truncated = false;
    std::vector<std::vector<std::string>> cycles;
};

DependentsQueryResult queryDependents(
    sqlite3 *db,
    const std::string &symbolId,
    std::size_t maxDepth,
    std::size_t maxNodes);

CyclesQueryResult queryCycles(
    sqlite3 *db,
    std::size_t maxNodes);

UnifiedGraphSnapshot loadCoreGraphSnapshot(
    sqlite3 *db,
    sqlite3_int64 projectId);

UnifiedGraphTraversalResult traverseUnifiedGraph(
    const UnifiedGraphSnapshot &snapshot,
    const std::string &rootId,
    UnifiedGraphDirection direction,
    std::size_t maxDepth,
    std::size_t maxNodes,
    std::size_t maxEdges,
    const UnifiedGraphFilters &filters);

UnifiedGraphImpactResult queryUnifiedGraphImpact(
    const UnifiedGraphSnapshot &snapshot,
    const std::string &rootId,
    std::size_t maxDepth,
    std::size_t maxNodes,
    std::size_t maxEdges,
    const UnifiedGraphFilters &filters);

std::vector<UnifiedGraphImpactPath> collectUnifiedGraphImpactPaths(
    const UnifiedGraphSnapshot &snapshot,
    const std::string &rootId,
    const UnifiedGraphImpactResult &impact,
    const std::string &targetNodeType);

UnifiedGraphProcessImpactPathResult collectUnifiedGraphProcessImpactPaths(
    const UnifiedGraphSnapshot &snapshot,
    const std::string &rootId,
    const UnifiedGraphImpactResult &impact,
    std::size_t maxDepth,
    std::size_t maxNodes,
    std::size_t maxEdges);

UnifiedGraphPathResult findUnifiedGraphPath(
    const UnifiedGraphSnapshot &snapshot,
    const std::string &sourceId,
    const std::string &targetId,
    UnifiedGraphDirection direction,
    std::size_t maxDepth,
    std::size_t maxNodes,
    std::size_t maxEdges,
    const UnifiedGraphFilters &filters);

UnifiedGraphCyclesResult queryUnifiedGraphCycles(
    const UnifiedGraphSnapshot &snapshot,
    std::size_t maxNodes,
    std::size_t maxEdges,
    const UnifiedGraphFilters &filters);
