#include "graph_queries.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <stdexcept>
#include <utility>

namespace
{
class Statement
{
public:
    Statement(sqlite3 *db, const char *sql) : database(db)
    {
        const int result =
            sqlite3_prepare_v2(db, sql, -1, &handle, nullptr);
        if (result != SQLITE_OK)
            throw std::runtime_error(
                "Preparing graph query failed: " +
                std::string(sqlite3_errmsg(db)));
    }

    ~Statement()
    {
        sqlite3_finalize(handle);
    }

    void bindText(int index, const std::string &value)
    {
        if (value.size() > static_cast<std::size_t>(
                               std::numeric_limits<int>::max()))
        {
            throw std::invalid_argument("Graph query text value is too large");
        }

        if (sqlite3_bind_text(
                handle,
                index,
                value.c_str(),
                static_cast<int>(value.size()),
                SQLITE_TRANSIENT) != SQLITE_OK)
        {
            throw std::runtime_error(
                "Binding graph query parameter failed: " +
                std::string(sqlite3_errmsg(database)));
        }
    }

    void bindLimit(int index, std::size_t value)
    {
        if (value > static_cast<std::size_t>(
                        std::numeric_limits<sqlite3_int64>::max()))
        {
            throw std::invalid_argument("Graph query limit is too large");
        }

        if (sqlite3_bind_int64(
                handle, index, static_cast<sqlite3_int64>(value)) != SQLITE_OK)
        {
            throw std::runtime_error(
                "Binding graph query limit failed: " +
                std::string(sqlite3_errmsg(database)));
        }
    }

    void bindInteger(int index, sqlite3_int64 value)
    {
        if (sqlite3_bind_int64(handle, index, value) != SQLITE_OK)
        {
            throw std::runtime_error(
                "Binding graph query parameter failed: " +
                std::string(sqlite3_errmsg(database)));
        }
    }

    int step()
    {
        const int result = sqlite3_step(handle);
        if (result != SQLITE_ROW && result != SQLITE_DONE)
            throw std::runtime_error(
                "Executing graph query failed: " +
                std::string(sqlite3_errmsg(database)));
        return result;
    }

    std::string text(int column) const
    {
        const auto *value =
            reinterpret_cast<const char *>(sqlite3_column_text(handle, column));
        return value ? value : "";
    }

    sqlite3_int64 integer(int column) const
    {
        return sqlite3_column_int64(handle, column);
    }

private:
    sqlite3 *database;
    sqlite3_stmt *handle = nullptr;
};

GraphQueryNode readNode(const Statement &statement, int firstColumn)
{
    return {
        statement.text(firstColumn),
        statement.text(firstColumn + 1),
        statement.text(firstColumn + 2),
        0};
}

void requirePositiveNodeLimit(std::size_t maxNodes)
{
    if (maxNodes == 0)
        throw std::invalid_argument("max-nodes must be greater than zero");
}

std::string normalizeGraphPath(std::string path)
{
    std::replace(path.begin(), path.end(), '\\', '/');
    return path;
}

std::string graphFileId(const std::string &path)
{
    return "file:" + path;
}

std::string graphSymbolId(const std::string &symbolId)
{
    return "symbol:" + symbolId;
}

std::string graphContainmentEdgeId(
    const std::string &sourceId,
    const std::string &targetId)
{
    return "edge:CONTAINS:" + std::to_string(sourceId.size()) + ":" +
           sourceId + ":" + targetId;
}

struct UnifiedGraphIndex
{
    explicit UnifiedGraphIndex(const UnifiedGraphSnapshot &source)
        : snapshot(source),
          outgoing(source.nodes.size()),
          incoming(source.nodes.size()),
          edgeSources(source.edges.size()),
          edgeTargets(source.edges.size())
    {
        for (std::size_t i = 0; i < snapshot.nodes.size(); ++i)
        {
            if (snapshot.nodes[i].id.empty() ||
                !nodeIndexes.emplace(snapshot.nodes[i].id, i).second)
            {
                throw std::invalid_argument(
                    "Unified graph contains an empty or duplicate node ID");
            }
        }

        std::set<std::string> edgeIds;
        for (std::size_t i = 0; i < snapshot.edges.size(); ++i)
        {
            const UnifiedGraphEdge &edge = snapshot.edges[i];
            if (edge.id.empty() || !edgeIds.insert(edge.id).second)
            {
                throw std::invalid_argument(
                    "Unified graph contains an empty or duplicate edge ID");
            }

            const auto sourceNode = nodeIndexes.find(edge.sourceId);
            const auto targetNode = nodeIndexes.find(edge.targetId);
            if (sourceNode == nodeIndexes.end() ||
                targetNode == nodeIndexes.end())
            {
                throw std::invalid_argument(
                    "Unified graph edge has a missing endpoint");
            }

            edgeSources[i] = sourceNode->second;
            edgeTargets[i] = targetNode->second;
            outgoing[sourceNode->second].push_back(i);
            incoming[targetNode->second].push_back(i);
        }

        const auto sortEdgesById = [this](std::vector<std::size_t> &edges) {
            std::sort(
                edges.begin(),
                edges.end(),
                [this](std::size_t left, std::size_t right) {
                    return snapshot.edges[left].id <
                           snapshot.edges[right].id;
                });
        };
        for (std::vector<std::size_t> &edges : outgoing)
            sortEdgesById(edges);
        for (std::vector<std::size_t> &edges : incoming)
            sortEdgesById(edges);
    }

    const UnifiedGraphSnapshot &snapshot;
    std::map<std::string, std::size_t> nodeIndexes;
    std::vector<std::vector<std::size_t>> outgoing;
    std::vector<std::vector<std::size_t>> incoming;
    std::vector<std::size_t> edgeSources;
    std::vector<std::size_t> edgeTargets;
};

struct UnifiedGraphFilterSet
{
    explicit UnifiedGraphFilterSet(const UnifiedGraphFilters &filters)
        : nodeTypes(filters.nodeTypes.begin(), filters.nodeTypes.end()),
          edgeKinds(filters.edgeKinds.begin(), filters.edgeKinds.end())
    {
        if (nodeTypes.find("") != nodeTypes.end() ||
            edgeKinds.find("") != edgeKinds.end())
        {
            throw std::invalid_argument("Graph filters cannot contain empty values");
        }
    }

    bool acceptsNode(const UnifiedGraphNode &node) const
    {
        return nodeTypes.empty() || nodeTypes.find(node.type) != nodeTypes.end();
    }

    bool acceptsEdge(const UnifiedGraphEdge &edge) const
    {
        return edgeKinds.empty() || edgeKinds.find(edge.kind) != edgeKinds.end();
    }

    std::set<std::string> nodeTypes;
    std::set<std::string> edgeKinds;
};

void requirePositiveUnifiedGraphLimits(
    std::size_t maxNodes,
    std::size_t maxEdges)
{
    if (maxNodes == 0)
        throw std::invalid_argument("max-nodes must be greater than zero");
    if (maxEdges == 0)
        throw std::invalid_argument("max-edges must be greater than zero");
}

void requireValidUnifiedGraphDirection(UnifiedGraphDirection direction)
{
    if (direction != UnifiedGraphDirection::OUTGOING &&
        direction != UnifiedGraphDirection::INCOMING)
    {
        throw std::invalid_argument("Invalid unified graph direction");
    }
}

const std::vector<std::size_t> &edgesForDirection(
    const UnifiedGraphIndex &index,
    std::size_t nodeIndex,
    UnifiedGraphDirection direction)
{
    requireValidUnifiedGraphDirection(direction);
    if (direction == UnifiedGraphDirection::OUTGOING)
        return index.outgoing[nodeIndex];
    return index.incoming[nodeIndex];
}

std::size_t neighborForDirection(
    const UnifiedGraphIndex &index,
    std::size_t edgeIndex,
    UnifiedGraphDirection direction)
{
    return direction == UnifiedGraphDirection::OUTGOING
               ? index.edgeTargets[edgeIndex]
               : index.edgeSources[edgeIndex];
}
}

UnifiedGraphSnapshot loadCoreGraphSnapshot(
    sqlite3 *db,
    sqlite3_int64 projectId)
{
    if (!db)
        throw std::invalid_argument("Database handle is null");
    if (projectId <= 0)
        throw std::invalid_argument("project ID must be positive");

    UnifiedGraphSnapshot snapshot;
    std::map<sqlite3_int64, std::string> fileIds;
    std::map<std::string, sqlite3_int64> fileIdsByPath;
    {
        Statement files(
            db,
            "SELECT id, relative_path, language "
            "FROM files WHERE project_id = ? "
            "ORDER BY relative_path, id;");
        files.bindInteger(1, projectId);
        while (files.step() == SQLITE_ROW)
        {
            const sqlite3_int64 fileId = files.integer(0);
            const std::string path = normalizeGraphPath(files.text(1));
            const std::string insertedId = graphFileId(path);
            const auto insertedPath = fileIdsByPath.emplace(path, fileId);
            if (!insertedPath.second)
            {
                throw std::runtime_error(
                    "Multiple indexed files share a normalized graph path: " +
                    path);
            }

            fileIds.emplace(fileId, insertedId);
            snapshot.nodes.push_back({
                insertedId,
                "FILE",
                files.text(2),
                path,
                path});
        }
    }

    {
        Statement symbols(
            db,
            "SELECT s.id, s.kind, s.qualified_name, f.id, f.relative_path "
            "FROM symbols AS s "
            "JOIN files AS f ON f.id = s.file_id "
            "WHERE f.project_id = ? "
            "ORDER BY s.id;");
        symbols.bindInteger(1, projectId);
        while (symbols.step() == SQLITE_ROW)
        {
            const std::string symbolId = graphSymbolId(symbols.text(0));
            const std::string path = normalizeGraphPath(symbols.text(4));
            const auto file = fileIds.find(symbols.integer(3));
            if (file == fileIds.end())
                continue;

            snapshot.nodes.push_back({
                symbolId,
                "SYMBOL",
                symbols.text(1),
                symbols.text(2),
                path});
            snapshot.edges.push_back({
                graphContainmentEdgeId(file->second, symbolId),
                "CONTAINS",
                file->second,
                symbolId});
        }
    }

    {
        Statement relationships(
            db,
            "SELECT r.id, r.kind, r.source_symbol_id, r.target_symbol_id "
            "FROM relationships AS r "
            "JOIN symbols AS source ON source.id = r.source_symbol_id "
            "JOIN files AS source_file ON source_file.id = source.file_id "
            "JOIN symbols AS target ON target.id = r.target_symbol_id "
            "JOIN files AS target_file ON target_file.id = target.file_id "
            "WHERE source_file.project_id = ? "
            "AND target_file.project_id = ? "
            "ORDER BY r.id;");
        relationships.bindInteger(1, projectId);
        relationships.bindInteger(2, projectId);
        while (relationships.step() == SQLITE_ROW)
        {
            const std::string relationshipId = relationships.text(0);
            snapshot.edges.push_back({
                "edge:symbol-relationship:" + relationshipId,
                relationships.text(1),
                graphSymbolId(relationships.text(2)),
                graphSymbolId(relationships.text(3))});
        }
    }

    {
        Statement dependencies(
            db,
            "SELECT d.id, d.kind, d.source_file_id, d.target_file_id "
            "FROM file_dependencies AS d "
            "JOIN files AS source ON source.id = d.source_file_id "
            "JOIN files AS target ON target.id = d.target_file_id "
            "WHERE source.project_id = ? AND target.project_id = ? "
            "ORDER BY d.id;");
        dependencies.bindInteger(1, projectId);
        dependencies.bindInteger(2, projectId);
        while (dependencies.step() == SQLITE_ROW)
        {
            const auto source = fileIds.find(dependencies.integer(2));
            const auto target = fileIds.find(dependencies.integer(3));
            if (source == fileIds.end() || target == fileIds.end())
                continue;

            snapshot.edges.push_back({
                "edge:file-dependency:" + dependencies.text(0),
                dependencies.text(1),
                source->second,
                target->second});
        }
    }

    std::map<std::string, std::string> buildTargetIds;
    {
        Statement targets(
            db,
            "SELECT target.id, target.name, target.kind, "
            "config_file.relative_path "
            "FROM build_targets AS target "
            "JOIN files AS config_file "
            "ON config_file.id = target.config_file_id "
            "AND config_file.project_id = target.project_id "
            "WHERE target.project_id = ? "
            "ORDER BY target.id;");
        targets.bindInteger(1, projectId);
        while (targets.step() == SQLITE_ROW)
        {
            const std::string nativeId = targets.text(0);
            const std::string graphId = "build-target:" + nativeId;
            buildTargetIds.emplace(nativeId, graphId);
            snapshot.nodes.push_back({
                graphId,
                "BUILD_TARGET",
                targets.text(2),
                targets.text(1),
                normalizeGraphPath(targets.text(3))});
        }
    }

    {
        Statement sources(
            db,
            "SELECT source.id, source.build_target_id, source.source_path, "
            "source.source_file_id "
            "FROM build_target_sources AS source "
            "JOIN build_targets AS target "
            "ON target.id = source.build_target_id "
            "WHERE target.project_id = ? "
            "ORDER BY source.id;");
        sources.bindInteger(1, projectId);
        while (sources.step() == SQLITE_ROW)
        {
            const auto target = buildTargetIds.find(sources.text(1));
            if (target == buildTargetIds.end())
                continue;

            const std::string nativeId = sources.text(0);
            const std::string graphId = "build-target-source:" + nativeId;
            const std::string path = normalizeGraphPath(sources.text(2));
            snapshot.nodes.push_back({
                graphId,
                "BUILD_TARGET_SOURCE",
                "",
                path,
                path});
            snapshot.edges.push_back({
                "edge:build-target-source:" + nativeId + ":declared",
                "DECLARES_SOURCE",
                target->second,
                graphId});

            const auto file = fileIds.find(sources.integer(3));
            if (file != fileIds.end())
            {
                snapshot.edges.push_back({
                    "edge:build-target-source:" + nativeId + ":resolved",
                    "RESOLVES_TO_FILE",
                    graphId,
                    file->second});
            }
        }
    }

    {
        Statement invocations(
            db,
            "SELECT invocation.id, invocation.tool, "
            "invocation.source_file_id, source_file.relative_path, "
            "invocation.build_target_id, target.id "
            "FROM build_invocations AS invocation "
            "JOIN files AS source_file "
            "ON source_file.id = invocation.source_file_id "
            "AND source_file.project_id = invocation.project_id "
            "LEFT JOIN build_targets AS target "
            "ON target.id = invocation.build_target_id "
            "AND target.project_id = invocation.project_id "
            "WHERE invocation.project_id = ? "
            "ORDER BY invocation.id;");
        invocations.bindInteger(1, projectId);
        while (invocations.step() == SQLITE_ROW)
        {
            const auto sourceFile = fileIds.find(invocations.integer(2));
            if (sourceFile == fileIds.end())
                continue;

            const std::string nativeId = invocations.text(0);
            const std::string graphId = "build-invocation:" + nativeId;
            snapshot.nodes.push_back({
                graphId,
                "BUILD_INVOCATION",
                invocations.text(1),
                invocations.text(1),
                normalizeGraphPath(invocations.text(3))});
            snapshot.edges.push_back({
                "edge:build-invocation:" + nativeId + ":source",
                "DECLARES_BUILD_INVOCATION",
                sourceFile->second,
                graphId});

            const auto target = buildTargetIds.find(invocations.text(4));
            if (target != buildTargetIds.end() &&
                !invocations.text(5).empty())
            {
                snapshot.edges.push_back({
                    "edge:build-invocation:" + nativeId + ":target",
                    "ASSOCIATED_WITH_TARGET",
                    graphId,
                    target->second});
            }
        }
    }

    std::set<std::string> processLaunchIds;
    {
        Statement launches(
            db,
            "SELECT launch.id, launch.source_file_id, "
            "source_file.relative_path, target.id, target.name "
            "FROM process_launches AS launch "
            "JOIN files AS source_file "
            "ON source_file.id = launch.source_file_id "
            "AND source_file.project_id = launch.project_id "
            "JOIN build_targets AS target "
            "ON target.id = launch.build_target_id "
            "AND target.project_id = launch.project_id "
            "AND target.kind = 'EXECUTABLE' "
            "WHERE launch.project_id = ? "
            "ORDER BY launch.id;");
        launches.bindInteger(1, projectId);
        while (launches.step() == SQLITE_ROW)
        {
            const auto sourceFile = fileIds.find(launches.integer(1));
            const auto target = buildTargetIds.find(launches.text(3));
            if (sourceFile == fileIds.end() ||
                target == buildTargetIds.end())
                continue;

            const std::string nativeId = launches.text(0);
            const std::string graphId = "process-launch:" + nativeId;
            processLaunchIds.insert(nativeId);
            snapshot.nodes.push_back({
                graphId,
                "PROCESS_LAUNCH",
                "EXECUTABLE",
                launches.text(4),
                normalizeGraphPath(launches.text(2))});
            snapshot.edges.push_back({
                "edge:process-launch:" + nativeId + ":source",
                "DECLARES_PROCESS_LAUNCH",
                sourceFile->second,
                graphId});
            snapshot.edges.push_back({
                "edge:process-launch:" + nativeId + ":target",
                "LAUNCHES_TARGET",
                graphId,
                target->second});
        }
    }

    {
        Statement accesses(
            db,
            "SELECT access.id, access.process_launch_id, access.file_id, "
            "access.file_path, access.access_kind, access.access_mode "
            "FROM process_file_accesses AS access "
            "JOIN process_launches AS launch "
            "ON launch.id = access.process_launch_id "
            "AND launch.project_id = access.project_id "
            "WHERE access.project_id = ? "
            "ORDER BY access.id;");
        accesses.bindInteger(1, projectId);
        while (accesses.step() == SQLITE_ROW)
        {
            const std::string launchId = accesses.text(1);
            if (processLaunchIds.find(launchId) == processLaunchIds.end())
                continue;

            const std::string nativeId = accesses.text(0);
            const std::string graphId = "process-file-access:" + nativeId;
            const std::string path = normalizeGraphPath(accesses.text(3));
            snapshot.nodes.push_back({
                graphId,
                "PROCESS_FILE_ACCESS",
                accesses.text(4) + ":" + accesses.text(5),
                path,
                path});
            snapshot.edges.push_back({
                "edge:process-file-access:" + nativeId + ":launch",
                "DECLARES_FILE_ACCESS",
                "process-launch:" + launchId,
                graphId});

            const auto file = fileIds.find(accesses.integer(2));
            if (file != fileIds.end())
            {
                snapshot.edges.push_back({
                    "edge:process-file-access:" + nativeId + ":file",
                    "RESOLVES_TO_FILE",
                    graphId,
                    file->second});
            }
        }
    }

    std::sort(
        snapshot.nodes.begin(),
        snapshot.nodes.end(),
        [](const UnifiedGraphNode &left, const UnifiedGraphNode &right) {
            return left.id < right.id;
        });
    std::sort(
        snapshot.edges.begin(),
        snapshot.edges.end(),
        [](const UnifiedGraphEdge &left, const UnifiedGraphEdge &right) {
            return left.id < right.id;
        });
    return snapshot;
}

UnifiedGraphTraversalResult traverseUnifiedGraph(
    const UnifiedGraphSnapshot &snapshot,
    const std::string &rootId,
    UnifiedGraphDirection direction,
    std::size_t maxDepth,
    std::size_t maxNodes,
    std::size_t maxEdges,
    const UnifiedGraphFilters &filters)
{
    requirePositiveUnifiedGraphLimits(maxNodes, maxEdges);
    requireValidUnifiedGraphDirection(direction);
    UnifiedGraphIndex index(snapshot);
    UnifiedGraphFilterSet filterSet(filters);

    UnifiedGraphTraversalResult result;
    const auto root = index.nodeIndexes.find(rootId);
    if (root == index.nodeIndexes.end())
        return result;

    result.rootFound = true;

    std::vector<bool> includedNodes(snapshot.nodes.size(), false);
    std::vector<bool> includedEdges(snapshot.edges.size(), false);
    std::vector<std::size_t> depths(snapshot.nodes.size(), 0);
    std::vector<std::size_t> pending{root->second};
    includedNodes[root->second] = true;
    std::size_t includedNodeCount = 1;
    std::size_t examinedEdgeCount = 0;
    bool stop = false;

    for (std::size_t cursor = 0; cursor < pending.size() && !stop; ++cursor)
    {
        const std::size_t current = pending[cursor];
        const std::vector<std::size_t> &adjacent =
            edgesForDirection(index, current, direction);
        for (const std::size_t edgeIndex : adjacent)
        {
            if (examinedEdgeCount == maxEdges)
            {
                result.truncated = true;
                stop = true;
                break;
            }
            ++examinedEdgeCount;

            const UnifiedGraphEdge &edge = snapshot.edges[edgeIndex];
            if (!filterSet.acceptsEdge(edge))
                continue;

            const std::size_t neighbor =
                neighborForDirection(index, edgeIndex, direction);
            if (!filterSet.acceptsNode(snapshot.nodes[neighbor]))
                continue;

            if (!includedNodes[neighbor])
            {
                if (depths[current] >= maxDepth ||
                    includedNodeCount == maxNodes)
                {
                    result.truncated = true;
                    continue;
                }

                includedNodes[neighbor] = true;
                depths[neighbor] = depths[current] + 1;
                ++includedNodeCount;
                pending.push_back(neighbor);
            }
            includedEdges[edgeIndex] = true;
        }
    }

    for (std::size_t i = 0; i < includedNodes.size(); ++i)
    {
        if (includedNodes[i])
            result.nodes.push_back(snapshot.nodes[i]);
    }
    for (std::size_t i = 0; i < includedEdges.size(); ++i)
    {
        if (includedEdges[i])
            result.edges.push_back(snapshot.edges[i]);
    }
    std::sort(
        result.nodes.begin(),
        result.nodes.end(),
        [](const UnifiedGraphNode &left, const UnifiedGraphNode &right) {
            return left.id < right.id;
        });
    std::sort(
        result.edges.begin(),
        result.edges.end(),
        [](const UnifiedGraphEdge &left, const UnifiedGraphEdge &right) {
            return left.id < right.id;
        });
    return result;
}

UnifiedGraphImpactResult queryUnifiedGraphImpact(
    const UnifiedGraphSnapshot &snapshot,
    const std::string &rootId,
    std::size_t maxDepth,
    std::size_t maxNodes,
    std::size_t maxEdges,
    const UnifiedGraphFilters &filters)
{
    const UnifiedGraphTraversalResult traversal = traverseUnifiedGraph(
        snapshot,
        rootId,
        UnifiedGraphDirection::INCOMING,
        maxDepth,
        maxNodes,
        maxEdges,
        filters);

    UnifiedGraphImpactResult result;
    result.rootFound = traversal.rootFound;
    result.truncated = traversal.truncated;
    result.edges = traversal.edges;
    if (!result.rootFound)
        return result;

    std::map<std::string, std::vector<std::string>> incoming;
    for (const UnifiedGraphEdge &edge : traversal.edges)
        incoming[edge.targetId].push_back(edge.sourceId);

    std::map<std::string, std::size_t> depths;
    std::vector<std::string> pending{rootId};
    depths.emplace(rootId, 0);
    for (std::size_t cursor = 0; cursor < pending.size(); ++cursor)
    {
        const auto adjacent = incoming.find(pending[cursor]);
        if (adjacent == incoming.end())
            continue;

        const std::size_t nextDepth = depths.at(pending[cursor]) + 1;
        for (const std::string &neighbor : adjacent->second)
        {
            if (depths.emplace(neighbor, nextDepth).second)
                pending.push_back(neighbor);
        }
    }

    for (const UnifiedGraphNode &node : traversal.nodes)
    {
        if (node.id == rootId)
            continue;

        const auto depth = depths.find(node.id);
        if (depth == depths.end())
            throw std::logic_error(
                "Impact traversal returned a node without a root path");

        UnifiedGraphImpactNode impactNode{node, depth->second};
        if (depth->second == 1)
            result.directImpacts.push_back(std::move(impactNode));
        else
            result.indirectImpacts.push_back(std::move(impactNode));
    }
    return result;
}

std::vector<UnifiedGraphImpactPath> collectUnifiedGraphImpactPaths(
    const UnifiedGraphSnapshot &snapshot,
    const std::string &rootId,
    const UnifiedGraphImpactResult &impact,
    const std::string &targetNodeType)
{
    if (!impact.rootFound)
        return {};
    if (targetNodeType.empty())
        throw std::invalid_argument("Impact path target type cannot be empty");

    std::map<std::string, const UnifiedGraphNode *> nodesById;
    for (const UnifiedGraphNode &node : snapshot.nodes)
        nodesById.emplace(node.id, &node);

    const auto root = nodesById.find(rootId);
    if (root == nodesById.end())
        throw std::logic_error("Impact root is missing from its graph snapshot");

    std::map<std::string, std::vector<const UnifiedGraphEdge *>> incomingEdges;
    for (const UnifiedGraphEdge &edge : impact.edges)
        incomingEdges[edge.targetId].push_back(&edge);
    for (auto &[nodeId, edges] : incomingEdges)
    {
        std::sort(
            edges.begin(),
            edges.end(),
            [](const UnifiedGraphEdge *left, const UnifiedGraphEdge *right) {
                return left->id < right->id;
            });
    }

    struct ParentLink
    {
        std::string parentId;
        const UnifiedGraphEdge *edge;
    };
    std::map<std::string, ParentLink> parents;
    std::vector<std::string> pending{rootId};
    std::map<std::string, bool> visited{{rootId, true}};
    for (std::size_t cursor = 0; cursor < pending.size(); ++cursor)
    {
        const auto adjacent = incomingEdges.find(pending[cursor]);
        if (adjacent == incomingEdges.end())
            continue;

        for (const UnifiedGraphEdge *edge : adjacent->second)
        {
            if (visited.emplace(edge->sourceId, true).second)
            {
                parents.emplace(
                    edge->sourceId,
                    ParentLink{pending[cursor], edge});
                pending.push_back(edge->sourceId);
            }
        }
    }

    std::vector<UnifiedGraphImpactNode> targets;
    const auto addTargets = [&targets, &targetNodeType](
                                const std::vector<UnifiedGraphImpactNode> &nodes)
    {
        for (const UnifiedGraphImpactNode &node : nodes)
        {
            if (node.node.type == targetNodeType)
                targets.push_back(node);
        }
    };
    addTargets(impact.directImpacts);
    addTargets(impact.indirectImpacts);
    std::sort(
        targets.begin(),
        targets.end(),
        [](const UnifiedGraphImpactNode &left,
           const UnifiedGraphImpactNode &right) {
            return left.node.id < right.node.id;
        });

    std::vector<UnifiedGraphImpactPath> paths;
    paths.reserve(targets.size());
    for (const UnifiedGraphImpactNode &target : targets)
    {
        std::vector<UnifiedGraphNode> reverseNodes;
        std::vector<UnifiedGraphEdge> reverseEdges;
        std::string currentId = target.node.id;
        while (currentId != rootId)
        {
            const auto node = nodesById.find(currentId);
            const auto parent = parents.find(currentId);
            if (node == nodesById.end() || parent == parents.end())
                throw std::logic_error(
                    "Impact target does not have a path to its root");
            reverseNodes.push_back(*node->second);
            reverseEdges.push_back(*parent->second.edge);
            currentId = parent->second.parentId;
        }
        reverseNodes.push_back(*root->second);
        std::reverse(reverseNodes.begin(), reverseNodes.end());
        std::reverse(reverseEdges.begin(), reverseEdges.end());
        paths.push_back({
            target.node,
            target.depth,
            std::move(reverseNodes),
            std::move(reverseEdges)});
    }
    return paths;
}

UnifiedGraphProcessImpactPathResult collectUnifiedGraphProcessImpactPaths(
    const UnifiedGraphSnapshot &snapshot,
    const std::string &rootId,
    const UnifiedGraphImpactResult &impact,
    std::size_t maxDepth,
    std::size_t maxNodes,
    std::size_t maxEdges)
{
    UnifiedGraphProcessImpactPathResult result;
    result.truncated = impact.truncated;
    if (!impact.rootFound)
        return result;

    std::map<std::string, const UnifiedGraphNode *> nodesById;
    for (const UnifiedGraphNode &node : snapshot.nodes)
        nodesById.emplace(node.id, &node);

    std::vector<UnifiedGraphImpactPath> launchPaths =
        collectUnifiedGraphImpactPaths(
            snapshot,
            rootId,
            impact,
            "PROCESS_LAUNCH");

    std::map<std::string, std::vector<const UnifiedGraphEdge *>> accessEdges;
    for (const UnifiedGraphEdge &edge : snapshot.edges)
    {
        if (edge.kind == "DECLARES_FILE_ACCESS" &&
            nodesById.find(edge.targetId) != nodesById.end() &&
            nodesById.at(edge.targetId)->type == "PROCESS_FILE_ACCESS")
        {
            accessEdges[edge.sourceId].push_back(&edge);
        }
    }
    for (auto &[launchId, edges] : accessEdges)
    {
        std::sort(
            edges.begin(),
            edges.end(),
            [](const UnifiedGraphEdge *left, const UnifiedGraphEdge *right) {
                return left->id < right->id;
            });
    }

    std::map<std::string, std::vector<const UnifiedGraphEdge *>>
        fileResolutionEdges;
    for (const UnifiedGraphEdge &edge : snapshot.edges)
    {
        if (edge.kind == "RESOLVES_TO_FILE")
            fileResolutionEdges[edge.sourceId].push_back(&edge);
    }
    for (auto &[accessId, edges] : fileResolutionEdges)
    {
        std::sort(
            edges.begin(),
            edges.end(),
            [](const UnifiedGraphEdge *left, const UnifiedGraphEdge *right) {
                return left->id < right->id;
            });
    }

    std::set<std::string> includedNodeIds{rootId};
    for (const UnifiedGraphImpactNode &node : impact.directImpacts)
        includedNodeIds.insert(node.node.id);
    for (const UnifiedGraphImpactNode &node : impact.indirectImpacts)
        includedNodeIds.insert(node.node.id);
    std::set<std::string> includedEdgeIds;
    for (const UnifiedGraphEdge &edge : impact.edges)
        includedEdgeIds.insert(edge.id);

    for (const UnifiedGraphImpactPath &launchPath : launchPaths)
    {
        const auto adjacent = accessEdges.find(launchPath.target.id);
        const bool hasAccesses =
            adjacent != accessEdges.end() && !adjacent->second.empty();
        bool emittedPath = false;

        if (hasAccesses)
        {
            for (const UnifiedGraphEdge *accessEdge : adjacent->second)
            {
                const auto accessNode = nodesById.find(accessEdge->targetId);
                if (accessNode == nodesById.end())
                    throw std::logic_error(
                        "Process file-access edge has no target node");

                if (launchPath.depth >= maxDepth)
                {
                    result.truncated = true;
                    continue;
                }

                const bool newAccessNode =
                    includedNodeIds.find(accessNode->first) ==
                    includedNodeIds.end();
                const bool newAccessEdge =
                    includedEdgeIds.find(accessEdge->id) ==
                    includedEdgeIds.end();
                if ((newAccessNode &&
                     includedNodeIds.size() >= maxNodes) ||
                    (newAccessEdge &&
                     includedEdgeIds.size() >= maxEdges))
                {
                    result.truncated = true;
                    continue;
                }

                if (newAccessNode)
                    includedNodeIds.insert(accessNode->first);
                if (newAccessEdge)
                    includedEdgeIds.insert(accessEdge->id);

                UnifiedGraphProcessImpactPath path;
                path.launchId = launchPath.target.id;
                path.accessId = accessNode->first;
                path.fileResolution = "unresolved";
                path.nodes = launchPath.nodes;
                path.nodes.push_back(*accessNode->second);
                path.edges = launchPath.edges;
                path.edges.push_back(*accessEdge);

                const auto resolutions =
                    fileResolutionEdges.find(accessNode->first);
                if (resolutions != fileResolutionEdges.end() &&
                    !resolutions->second.empty())
                {
                    const UnifiedGraphEdge *resolution =
                        resolutions->second.front();
                    const auto fileNode = nodesById.find(resolution->targetId);
                    if (fileNode == nodesById.end())
                        throw std::logic_error(
                            "Process file resolution has no target node");

                    if (maxDepth - launchPath.depth < 2)
                    {
                        path.fileResolution = "truncated";
                        result.truncated = true;
                    }
                    else
                    {
                        const bool newFileNode =
                            includedNodeIds.find(fileNode->first) ==
                            includedNodeIds.end();
                        const bool newResolutionEdge =
                            includedEdgeIds.find(resolution->id) ==
                            includedEdgeIds.end();
                        if ((newFileNode &&
                             includedNodeIds.size() >= maxNodes) ||
                            (newResolutionEdge &&
                             includedEdgeIds.size() >= maxEdges))
                        {
                            path.fileResolution = "truncated";
                            result.truncated = true;
                        }
                        else
                        {
                            if (newFileNode)
                                includedNodeIds.insert(fileNode->first);
                            if (newResolutionEdge)
                                includedEdgeIds.insert(resolution->id);
                            path.fileId = fileNode->first;
                            path.fileResolution = "resolved";
                            path.nodes.push_back(*fileNode->second);
                            path.edges.push_back(*resolution);
                        }
                    }
                }

                result.paths.push_back(std::move(path));
                emittedPath = true;
            }
        }

        if (!emittedPath)
        {
            result.paths.push_back({
                launchPath.target.id,
                "",
                "",
                "not_applicable",
                launchPath.nodes,
                launchPath.edges});
        }
    }

    return result;
}

UnifiedGraphPathResult findUnifiedGraphPath(
    const UnifiedGraphSnapshot &snapshot,
    const std::string &sourceId,
    const std::string &targetId,
    UnifiedGraphDirection direction,
    std::size_t maxDepth,
    std::size_t maxNodes,
    std::size_t maxEdges,
    const UnifiedGraphFilters &filters)
{
    requirePositiveUnifiedGraphLimits(maxNodes, maxEdges);
    requireValidUnifiedGraphDirection(direction);
    UnifiedGraphIndex index(snapshot);
    UnifiedGraphFilterSet filterSet(filters);

    UnifiedGraphPathResult result;
    const auto source = index.nodeIndexes.find(sourceId);
    const auto target = index.nodeIndexes.find(targetId);
    result.sourceFound = source != index.nodeIndexes.end();
    result.targetFound = target != index.nodeIndexes.end();
    if (!result.sourceFound || !result.targetFound)
        return result;
    if (!filterSet.acceptsNode(snapshot.nodes[source->second]) ||
        !filterSet.acceptsNode(snapshot.nodes[target->second]))
    {
        return result;
    }

    const std::size_t notVisited = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> parentNodes(snapshot.nodes.size(), notVisited);
    std::vector<std::size_t> parentEdges(snapshot.nodes.size(), notVisited);
    std::vector<std::size_t> depths(snapshot.nodes.size(), 0);
    std::vector<std::size_t> pending{source->second};
    parentNodes[source->second] = source->second;
    std::size_t discoveredNodeCount = 1;
    std::size_t examinedEdgeCount = 0;
    std::size_t reachedTarget = notVisited;
    bool stop = false;

    if (source->second == target->second)
    {
        reachedTarget = source->second;
    }

    for (std::size_t cursor = 0;
         cursor < pending.size() && reachedTarget == notVisited && !stop;
         ++cursor)
    {
        const std::size_t current = pending[cursor];
        const std::vector<std::size_t> &adjacent =
            edgesForDirection(index, current, direction);
        for (const std::size_t edgeIndex : adjacent)
        {
            if (examinedEdgeCount == maxEdges)
            {
                result.truncated = true;
                stop = true;
                break;
            }
            ++examinedEdgeCount;

            const UnifiedGraphEdge &edge = snapshot.edges[edgeIndex];
            if (!filterSet.acceptsEdge(edge))
                continue;

            const std::size_t neighbor =
                neighborForDirection(index, edgeIndex, direction);
            if (parentNodes[neighbor] != notVisited ||
                !filterSet.acceptsNode(snapshot.nodes[neighbor]))
            {
                continue;
            }
            if (depths[current] >= maxDepth ||
                discoveredNodeCount == maxNodes)
            {
                result.truncated = true;
                continue;
            }

            parentNodes[neighbor] = current;
            parentEdges[neighbor] = edgeIndex;
            depths[neighbor] = depths[current] + 1;
            ++discoveredNodeCount;
            pending.push_back(neighbor);
            if (neighbor == target->second)
            {
                reachedTarget = neighbor;
                break;
            }
        }
    }

    if (reachedTarget == notVisited)
        return result;

    result.found = true;
    std::vector<std::size_t> pathNodes;
    for (std::size_t current = reachedTarget;; current = parentNodes[current])
    {
        pathNodes.push_back(current);
        if (current == source->second)
            break;
    }
    std::reverse(pathNodes.begin(), pathNodes.end());

    for (std::size_t i = 0; i < pathNodes.size(); ++i)
    {
        result.nodes.push_back(snapshot.nodes[pathNodes[i]]);
        if (i > 0)
            result.edges.push_back(snapshot.edges[parentEdges[pathNodes[i]]]);
    }
    return result;
}

UnifiedGraphCyclesResult queryUnifiedGraphCycles(
    const UnifiedGraphSnapshot &snapshot,
    std::size_t maxNodes,
    std::size_t maxEdges,
    const UnifiedGraphFilters &filters)
{
    requirePositiveUnifiedGraphLimits(maxNodes, maxEdges);
    UnifiedGraphIndex index(snapshot);
    UnifiedGraphFilterSet filterSet(filters);

    UnifiedGraphCyclesResult result;
    std::vector<std::size_t> selectedNodes;
    for (std::size_t i = 0; i < snapshot.nodes.size(); ++i)
    {
        if (filterSet.acceptsNode(snapshot.nodes[i]))
            selectedNodes.push_back(i);
    }
    std::sort(
        selectedNodes.begin(),
        selectedNodes.end(),
        [&snapshot](std::size_t left, std::size_t right) {
            return snapshot.nodes[left].id < snapshot.nodes[right].id;
        });
    if (selectedNodes.size() > maxNodes)
    {
        result.truncated = true;
        selectedNodes.resize(maxNodes);
    }

    std::vector<std::size_t> selectedNodeIndexes(
        snapshot.nodes.size(),
        std::numeric_limits<std::size_t>::max());
    for (std::size_t i = 0; i < selectedNodes.size(); ++i)
        selectedNodeIndexes[selectedNodes[i]] = i;

    std::vector<std::vector<std::size_t>> adjacency(selectedNodes.size());
    std::vector<std::vector<std::size_t>> reverseAdjacency(selectedNodes.size());
    std::vector<std::size_t> edgeOrder(snapshot.edges.size());
    for (std::size_t i = 0; i < edgeOrder.size(); ++i)
        edgeOrder[i] = i;
    std::sort(
        edgeOrder.begin(),
        edgeOrder.end(),
        [&snapshot](std::size_t left, std::size_t right) {
            return snapshot.edges[left].id < snapshot.edges[right].id;
        });

    std::size_t selectedEdgeCount = 0;
    for (const std::size_t edgeIndex : edgeOrder)
    {
        const UnifiedGraphEdge &edge = snapshot.edges[edgeIndex];
        if (!filterSet.acceptsEdge(edge))
            continue;

        const std::size_t source =
            selectedNodeIndexes[index.edgeSources[edgeIndex]];
        const std::size_t target =
            selectedNodeIndexes[index.edgeTargets[edgeIndex]];
        if (source == std::numeric_limits<std::size_t>::max() ||
            target == std::numeric_limits<std::size_t>::max())
        {
            continue;
        }
        if (selectedEdgeCount == maxEdges)
        {
            result.truncated = true;
            break;
        }

        ++selectedEdgeCount;
        adjacency[source].push_back(target);
        reverseAdjacency[target].push_back(source);
    }

    std::vector<bool> visited(selectedNodes.size(), false);
    std::vector<std::size_t> finishOrder;
    finishOrder.reserve(selectedNodes.size());
    for (std::size_t start = 0; start < selectedNodes.size(); ++start)
    {
        if (visited[start])
            continue;

        std::vector<std::pair<std::size_t, std::size_t>> stack;
        visited[start] = true;
        stack.emplace_back(start, 0);
        while (!stack.empty())
        {
            std::size_t &nextEdge = stack.back().second;
            const std::size_t node = stack.back().first;
            if (nextEdge < adjacency[node].size())
            {
                const std::size_t neighbor = adjacency[node][nextEdge++];
                if (!visited[neighbor])
                {
                    visited[neighbor] = true;
                    stack.emplace_back(neighbor, 0);
                }
            }
            else
            {
                finishOrder.push_back(node);
                stack.pop_back();
            }
        }
    }

    std::fill(visited.begin(), visited.end(), false);
    for (auto order = finishOrder.rbegin();
         order != finishOrder.rend();
         ++order)
    {
        if (visited[*order])
            continue;

        std::vector<std::size_t> component;
        std::vector<std::size_t> stack{*order};
        visited[*order] = true;
        while (!stack.empty())
        {
            const std::size_t node = stack.back();
            stack.pop_back();
            component.push_back(node);
            for (const std::size_t neighbor : reverseAdjacency[node])
            {
                if (!visited[neighbor])
                {
                    visited[neighbor] = true;
                    stack.push_back(neighbor);
                }
            }
        }

        bool isCycle = component.size() > 1;
        if (!isCycle)
        {
            const std::size_t node = component.front();
            isCycle = std::find(
                          adjacency[node].begin(),
                          adjacency[node].end(),
                          node) != adjacency[node].end();
        }
        if (!isCycle)
            continue;

        std::vector<std::string> cycle;
        cycle.reserve(component.size());
        for (const std::size_t node : component)
            cycle.push_back(snapshot.nodes[selectedNodes[node]].id);
        std::sort(cycle.begin(), cycle.end());
        result.cycles.push_back(std::move(cycle));
    }

    std::sort(result.cycles.begin(), result.cycles.end());
    return result;
}

DependentsQueryResult queryDependents(
    sqlite3 *db,
    const std::string &symbolId,
    std::size_t maxDepth,
    std::size_t maxNodes)
{
    requirePositiveNodeLimit(maxNodes);
    if (!db)
        throw std::invalid_argument("Database handle is null");

    DependentsQueryResult result;
    {
        Statement root(
            db,
            "SELECT id, kind, qualified_name FROM symbols WHERE id = ?;");
        root.bindText(1, symbolId);
        if (root.step() == SQLITE_DONE)
            return result;

        result.rootFound = true;
        result.nodes.push_back(readNode(root, 0));
    }

    std::map<std::string, std::size_t> nodeIndexes;
    nodeIndexes.emplace(result.nodes.front().id, 0);
    std::map<std::string, bool> seenEdges;

    for (std::size_t currentIndex = 0;
         currentIndex < result.nodes.size();
         ++currentIndex)
    {
        const GraphQueryNode current = result.nodes[currentIndex];
        Statement incoming(
            db,
            "SELECT s.id, s.kind, s.qualified_name, "
            "r.id, r.kind, r.source_symbol_id, r.target_symbol_id "
            "FROM relationships AS r "
            "JOIN symbols AS s ON s.id = r.source_symbol_id "
            "WHERE r.target_symbol_id = ? "
            "ORDER BY s.id, r.id;");
        incoming.bindText(1, current.id);

        while (incoming.step() == SQLITE_ROW)
        {
            GraphQueryNode dependent = readNode(incoming, 0);
            GraphQueryEdge edge{
                incoming.text(3),
                incoming.text(4),
                incoming.text(5),
                incoming.text(6)};

            const auto existing = nodeIndexes.find(dependent.id);
            if (existing != nodeIndexes.end())
            {
                if (seenEdges.emplace(edge.id, true).second)
                    result.edges.push_back(std::move(edge));
                continue;
            }

            if (current.depth >= maxDepth || result.nodes.size() >= maxNodes)
            {
                result.truncated = true;
                continue;
            }

            dependent.depth = current.depth + 1;
            nodeIndexes.emplace(dependent.id, result.nodes.size());
            result.nodes.push_back(std::move(dependent));
            if (seenEdges.emplace(edge.id, true).second)
                result.edges.push_back(std::move(edge));
        }
    }

    std::sort(
        result.nodes.begin(),
        result.nodes.end(),
        [](const GraphQueryNode &left, const GraphQueryNode &right)
        {
            return left.id < right.id;
        });
    std::sort(
        result.edges.begin(),
        result.edges.end(),
        [](const GraphQueryEdge &left, const GraphQueryEdge &right)
        {
            return left.id < right.id;
        });

    return result;
}

CyclesQueryResult queryCycles(sqlite3 *db, std::size_t maxNodes)
{
    requirePositiveNodeLimit(maxNodes);
    if (!db)
        throw std::invalid_argument("Database handle is null");
    if (maxNodes >= static_cast<std::size_t>(
                        std::numeric_limits<sqlite3_int64>::max()))
    {
        throw std::invalid_argument("max-nodes is too large");
    }

    CyclesQueryResult result;
    std::vector<std::string> nodeIds;
    std::map<std::string, std::size_t> nodeIndexes;
    {
        Statement nodes(
            db,
            "SELECT id FROM symbols ORDER BY id LIMIT ?;");
        nodes.bindLimit(1, maxNodes + 1);
        while (nodes.step() == SQLITE_ROW)
        {
            if (nodeIds.size() == maxNodes)
            {
                result.truncated = true;
                break;
            }
            nodeIndexes.emplace(nodes.text(0), nodeIds.size());
            nodeIds.push_back(nodes.text(0));
        }
    }

    if (nodeIds.empty())
        return result;

    std::vector<std::vector<std::size_t>> adjacency(nodeIds.size());
    std::vector<std::vector<std::size_t>> reverseAdjacency(nodeIds.size());
    {
        Statement edges(
            db,
            "WITH selected(id) AS ("
            "  SELECT id FROM symbols ORDER BY id LIMIT ?"
            ") "
            "SELECT r.source_symbol_id, r.target_symbol_id "
            "FROM relationships AS r "
            "JOIN selected AS source ON source.id = r.source_symbol_id "
            "JOIN selected AS target ON target.id = r.target_symbol_id "
            "ORDER BY r.source_symbol_id, r.target_symbol_id, r.id;");
        edges.bindLimit(1, maxNodes);
        while (edges.step() == SQLITE_ROW)
        {
            const auto source = nodeIndexes.find(edges.text(0));
            const auto target = nodeIndexes.find(edges.text(1));
            if (source == nodeIndexes.end() || target == nodeIndexes.end())
                continue;
            adjacency[source->second].push_back(target->second);
            reverseAdjacency[target->second].push_back(source->second);
        }
    }

    std::vector<bool> visited(nodeIds.size(), false);
    std::vector<std::size_t> finishOrder;
    finishOrder.reserve(nodeIds.size());

    for (std::size_t start = 0; start < nodeIds.size(); ++start)
    {
        if (visited[start])
            continue;

        std::vector<std::pair<std::size_t, std::size_t>> stack;
        visited[start] = true;
        stack.emplace_back(start, 0);

        while (!stack.empty())
        {
            std::size_t &nextEdge = stack.back().second;
            const std::size_t node = stack.back().first;
            if (nextEdge < adjacency[node].size())
            {
                const std::size_t neighbor = adjacency[node][nextEdge++];
                if (!visited[neighbor])
                {
                    visited[neighbor] = true;
                    stack.emplace_back(neighbor, 0);
                }
            }
            else
            {
                finishOrder.push_back(node);
                stack.pop_back();
            }
        }
    }

    std::fill(visited.begin(), visited.end(), false);
    for (auto order = finishOrder.rbegin();
         order != finishOrder.rend();
         ++order)
    {
        if (visited[*order])
            continue;

        std::vector<std::size_t> component;
        std::vector<std::size_t> stack{*order};
        visited[*order] = true;
        while (!stack.empty())
        {
            const std::size_t node = stack.back();
            stack.pop_back();
            component.push_back(node);
            for (const std::size_t neighbor : reverseAdjacency[node])
            {
                if (!visited[neighbor])
                {
                    visited[neighbor] = true;
                    stack.push_back(neighbor);
                }
            }
        }

        bool isCycle = component.size() > 1;
        if (!isCycle)
        {
            const std::size_t node = component.front();
            isCycle = std::find(
                          adjacency[node].begin(),
                          adjacency[node].end(),
                          node) != adjacency[node].end();
        }

        if (isCycle)
        {
            std::vector<std::string> cycle;
            cycle.reserve(component.size());
            for (const std::size_t node : component)
                cycle.push_back(nodeIds[node]);
            std::sort(cycle.begin(), cycle.end());
            result.cycles.push_back(std::move(cycle));
        }
    }

    std::sort(result.cycles.begin(), result.cycles.end());
    return result;
}
