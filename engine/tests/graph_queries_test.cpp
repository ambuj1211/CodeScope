#include "graph_queries.hpp"

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace
{
void execute(sqlite3 *db, const char *sql)
{
    char *error = nullptr;
    const int result = sqlite3_exec(db, sql, nullptr, nullptr, &error);
    if (result != SQLITE_OK)
    {
        const std::string message = error ? error : sqlite3_errmsg(db);
        sqlite3_free(error);
        throw std::runtime_error(message);
    }
}

void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

class TestDatabase
{
public:
    TestDatabase()
    {
        if (sqlite3_open(":memory:", &handle) != SQLITE_OK)
            throw std::runtime_error("Could not open in-memory database");
        execute(handle, R"sql(
            CREATE TABLE symbols (
                id TEXT PRIMARY KEY,
                kind TEXT NOT NULL,
                qualified_name TEXT NOT NULL
            );
            CREATE TABLE relationships (
                id TEXT PRIMARY KEY,
                kind TEXT NOT NULL,
                source_symbol_id TEXT NOT NULL,
                target_symbol_id TEXT NOT NULL
            );
            INSERT INTO symbols VALUES
                ('root', 'FUNCTION', 'root'),
                ('middle', 'FUNCTION', 'middle'),
                ('leaf', 'FUNCTION', 'leaf'),
                ('other', 'FUNCTION', 'other'),
                ('cycle-a', 'CLASS', 'CycleA'),
                ('cycle-b', 'CLASS', 'CycleB'),
                ('self', 'CLASS', 'SelfCycle'),
                ('unused', 'CLASS', 'Unused');
            INSERT INTO relationships VALUES
                ('edge-middle-root', 'CALLS', 'middle', 'root'),
                ('edge-leaf-middle', 'CALLS', 'leaf', 'middle'),
                ('edge-other-root', 'REFERENCES', 'other', 'root'),
                ('edge-a-b', 'INHERITS', 'cycle-a', 'cycle-b'),
                ('edge-b-a', 'INHERITS', 'cycle-b', 'cycle-a'),
                ('edge-self', 'REFERENCES', 'self', 'self');
        )sql");
    }

    ~TestDatabase()
    {
        if (handle)
            sqlite3_close(handle);
    }

    sqlite3 *get() const
    {
        return handle;
    }

private:
    sqlite3 *handle = nullptr;
};

class CoreGraphDatabase
{
public:
    CoreGraphDatabase()
    {
        if (sqlite3_open(":memory:", &handle) != SQLITE_OK)
            throw std::runtime_error("Could not open core graph database");
        execute(handle, R"sql(
            CREATE TABLE files (
                id INTEGER PRIMARY KEY,
                project_id INTEGER NOT NULL,
                relative_path TEXT NOT NULL,
                language TEXT NOT NULL
            );
            CREATE TABLE symbols (
                id TEXT PRIMARY KEY,
                file_id INTEGER NOT NULL,
                kind TEXT NOT NULL,
                qualified_name TEXT NOT NULL
            );
            CREATE TABLE relationships (
                id TEXT PRIMARY KEY,
                kind TEXT NOT NULL,
                source_symbol_id TEXT NOT NULL,
                target_symbol_id TEXT NOT NULL
            );
            CREATE TABLE file_dependencies (
                id TEXT PRIMARY KEY,
                source_file_id INTEGER NOT NULL,
                target_file_id INTEGER,
                kind TEXT NOT NULL
            );
            CREATE TABLE build_targets (
                id TEXT PRIMARY KEY,
                project_id INTEGER NOT NULL,
                config_file_id INTEGER NOT NULL,
                name TEXT NOT NULL,
                kind TEXT NOT NULL,
                artifact_path TEXT NOT NULL
            );
            CREATE TABLE build_target_sources (
                id TEXT PRIMARY KEY,
                build_target_id TEXT NOT NULL,
                source_path TEXT NOT NULL,
                source_file_id INTEGER,
                source_line INTEGER NOT NULL
            );
            CREATE TABLE build_invocations (
                id TEXT PRIMARY KEY,
                project_id INTEGER NOT NULL,
                source_file_id INTEGER NOT NULL,
                tool TEXT NOT NULL,
                build_directory TEXT NOT NULL,
                target TEXT NOT NULL,
                configuration TEXT NOT NULL,
                source_line INTEGER NOT NULL,
                output_path TEXT NOT NULL,
                build_target_id TEXT
            );
            CREATE TABLE process_launches (
                id TEXT PRIMARY KEY,
                project_id INTEGER NOT NULL,
                source_file_id INTEGER NOT NULL,
                build_target_id TEXT NOT NULL,
                arguments_json TEXT NOT NULL,
                source_line INTEGER NOT NULL
            );
            CREATE TABLE process_file_accesses (
                id TEXT PRIMARY KEY,
                project_id INTEGER NOT NULL,
                process_launch_id TEXT NOT NULL,
                file_id INTEGER,
                file_path TEXT NOT NULL,
                access_kind TEXT NOT NULL,
                access_mode TEXT NOT NULL
            );
            INSERT INTO files VALUES
                (1, 1, 'src\main.cpp', 'C++'),
                (2, 1, 'include/api.hpp', 'C/C++ Header'),
                (3, 2, 'src/main.cpp', 'C++');
            INSERT INTO symbols VALUES
                ('src/main.cpp', 1, 'FUNCTION', 'main'),
                ('api-symbol', 2, 'CLASS', 'api::Service'),
                ('other-symbol', 3, 'FUNCTION', 'other');
            INSERT INTO relationships VALUES
                ('relationship-core', 'CALLS', 'src/main.cpp', 'api-symbol'),
                ('relationship-cross-project', 'CALLS',
                    'src/main.cpp', 'other-symbol');
            INSERT INTO file_dependencies VALUES
                ('dependency-core', 1, 2, 'INCLUDES'),
                ('dependency-unresolved', 1, NULL, 'IMPORTS'),
                ('dependency-other-project', 3, 3, 'INCLUDES');
            INSERT INTO build_targets VALUES
                ('target-core', 1, 2, 'app', 'EXECUTABLE', 'bin/app'),
                ('target-other-project', 2, 3, 'other', 'EXECUTABLE', 'bin/other');
            INSERT INTO build_target_sources VALUES
                ('source-core', 'target-core', 'src\main.cpp', 1, 4),
                ('source-cross-project', 'target-core', 'foreign.cpp', 3, 5);
            INSERT INTO build_invocations VALUES
                ('invocation-core', 1, 1, 'cmake', 'build', 'app', '', 8, '', 'target-core'),
                ('invocation-cross-project', 1, 1, 'ninja', 'build', '', '', 9, '', 'target-other-project');
            INSERT INTO process_launches VALUES
                ('launch-core', 1, 1, 'target-core', '["--safe"]', 12),
                ('launch-cross-project', 1, 1, 'target-other-project', '[]', 13);
            INSERT INTO process_file_accesses VALUES
                ('access-input', 1, 'launch-core', 1, 'src/main.cpp', 'STDIN_FROM', 'READ'),
                ('access-output', 1, 'launch-core', NULL, 'generated/output.dat', 'STDOUT_TO', 'TRUNCATE'),
                ('access-foreign-file', 1, 'launch-core', 3, 'foreign.cpp', 'READS_FILE', 'READ'),
                ('access-cross-project-launch', 1, 'launch-cross-project', 1, 'src/main.cpp', 'STDIN_FROM', 'READ');
        )sql");
    }

    ~CoreGraphDatabase()
    {
        if (handle)
            sqlite3_close(handle);
    }

    sqlite3 *get() const
    {
        return handle;
    }

private:
    sqlite3 *handle = nullptr;
};

void testUnifiedGraphQueries(const UnifiedGraphSnapshot &snapshot)
{
    UnifiedGraphFilters pathFilters;
    pathFilters.nodeTypes = {
        "PROCESS_LAUNCH",
        "BUILD_TARGET",
        "BUILD_TARGET_SOURCE",
        "FILE"};
    pathFilters.edgeKinds = {
        "LAUNCHES_TARGET",
        "DECLARES_SOURCE",
        "RESOLVES_TO_FILE"};

    const UnifiedGraphPathResult path = findUnifiedGraphPath(
        snapshot,
        "process-launch:launch-core",
        "file:src/main.cpp",
        UnifiedGraphDirection::OUTGOING,
        3,
        8,
        10,
        pathFilters);
    require(
        path.sourceFound && path.targetFound && path.found &&
            !path.truncated && path.nodes.size() == 4 &&
            path.edges.size() == 3 &&
            path.nodes.front().id == "process-launch:launch-core" &&
            path.nodes.back().id == "file:src/main.cpp",
        "Filtered cross-type path was not found deterministically");
    const UnifiedGraphPathResult reversePath = findUnifiedGraphPath(
        snapshot,
        "file:src/main.cpp",
        "process-launch:launch-core",
        UnifiedGraphDirection::INCOMING,
        3,
        8,
        10,
        pathFilters);
    require(
        reversePath.found && reversePath.nodes.size() == 4 &&
            reversePath.nodes.front().id == "file:src/main.cpp" &&
            reversePath.nodes.back().id == "process-launch:launch-core" &&
            reversePath.edges.front().targetId == "file:src/main.cpp",
        "Reverse path did not preserve original edge orientation");
    const UnifiedGraphPathResult zeroDepthPath = findUnifiedGraphPath(
        snapshot,
        "file:src/main.cpp",
        "file:src/main.cpp",
        UnifiedGraphDirection::OUTGOING,
        0,
        1,
        1,
        pathFilters);
    require(
        zeroDepthPath.found && !zeroDepthPath.truncated &&
            zeroDepthPath.nodes.size() == 1 && zeroDepthPath.edges.empty(),
        "Zero-depth path from a node to itself was not handled");
    const UnifiedGraphPathResult depthLimitedPath = findUnifiedGraphPath(
        snapshot,
        "process-launch:launch-core",
        "file:src/main.cpp",
        UnifiedGraphDirection::OUTGOING,
        1,
        8,
        10,
        pathFilters);
    require(
        !depthLimitedPath.found && depthLimitedPath.truncated,
        "Path search did not report depth-bound truncation");
    const UnifiedGraphPathResult missingTarget = findUnifiedGraphPath(
        snapshot,
        "process-launch:launch-core",
        "missing",
        UnifiedGraphDirection::OUTGOING,
        3,
        8,
        10,
        pathFilters);
    require(
        missingTarget.sourceFound && !missingTarget.targetFound &&
            !missingTarget.found && !missingTarget.truncated,
        "Missing path endpoint was not reported accurately");

    const UnifiedGraphTraversalResult depthBounded = traverseUnifiedGraph(
        snapshot,
        "process-launch:launch-core",
        UnifiedGraphDirection::OUTGOING,
        1,
        8,
        10,
        pathFilters);
    require(
        depthBounded.rootFound && depthBounded.truncated &&
            depthBounded.nodes.size() == 2 &&
            depthBounded.edges.size() == 1,
        "Unified traversal did not enforce or report its depth bound");

    const UnifiedGraphTraversalResult edgeBounded = traverseUnifiedGraph(
        snapshot,
        "process-launch:launch-core",
        UnifiedGraphDirection::OUTGOING,
        5,
        8,
        1,
        pathFilters);
    require(
        edgeBounded.truncated && edgeBounded.edges.size() <= 1,
        "Unified traversal did not enforce its edge bound");
    const UnifiedGraphTraversalResult boundedByNodeLimit =
        traverseUnifiedGraph(
            snapshot,
            "process-launch:launch-core",
            UnifiedGraphDirection::OUTGOING,
            5,
            1,
            10,
            pathFilters);
    require(
        boundedByNodeLimit.truncated &&
            boundedByNodeLimit.nodes.size() == 1 &&
            boundedByNodeLimit.edges.empty(),
        "Unified traversal did not enforce its node bound");
    bool zeroNodeLimitRejected = false;
    try
    {
        traverseUnifiedGraph(
            snapshot,
            "process-launch:launch-core",
            UnifiedGraphDirection::OUTGOING,
            1,
            0,
            1,
            pathFilters);
    }
    catch (const std::invalid_argument &)
    {
        zeroNodeLimitRejected = true;
    }
    require(zeroNodeLimitRejected, "A zero node limit was accepted");

    UnifiedGraphFilters reverseFilters;
    reverseFilters.nodeTypes = {"BUILD_TARGET_SOURCE"};
    reverseFilters.edgeKinds = {"RESOLVES_TO_FILE"};
    const UnifiedGraphTraversalResult reverse = traverseUnifiedGraph(
        snapshot,
        "file:src/main.cpp",
        UnifiedGraphDirection::INCOMING,
        1,
        4,
        4,
        reverseFilters);
    require(
        reverse.rootFound && reverse.nodes.size() == 2 &&
            reverse.nodes.front().id ==
                "build-target-source:source-core" &&
            reverse.edges.size() == 1,
        "Reverse traversal or node/edge filters were incorrect");

    UnifiedGraphSnapshot cycles;
    cycles.nodes = {
        {"build-target:loop", "BUILD_TARGET", "EXECUTABLE", "loop", ""},
        {"file:loop", "FILE", "C++", "loop.cpp", "loop.cpp"},
        {"process-launch:self", "PROCESS_LAUNCH", "EXECUTABLE", "self", ""}};
    cycles.edges = {
        {"cycle-a", "DECLARES_SOURCE", "build-target:loop", "file:loop"},
        {"cycle-b", "RESOLVES_TO_FILE", "file:loop", "build-target:loop"},
        {"cycle-self", "LAUNCHES_TARGET", "process-launch:self",
         "process-launch:self"}};

    const UnifiedGraphCyclesResult allCycles =
        queryUnifiedGraphCycles(cycles, 3, 3, UnifiedGraphFilters{});
    require(
        !allCycles.truncated && allCycles.cycles.size() == 2 &&
            allCycles.cycles[0] ==
                std::vector<std::string>{
                    "build-target:loop", "file:loop"} &&
            allCycles.cycles[1] ==
                std::vector<std::string>{"process-launch:self"},
        "Unified cycle detection missed a cross-type or self-cycle");

    UnifiedGraphFilters cycleFilters;
    cycleFilters.nodeTypes = {"BUILD_TARGET", "FILE"};
    const UnifiedGraphCyclesResult filteredCycles =
        queryUnifiedGraphCycles(cycles, 3, 3, cycleFilters);
    require(
        !filteredCycles.truncated && filteredCycles.cycles.size() == 1 &&
            filteredCycles.cycles.front() ==
                std::vector<std::string>{
                    "build-target:loop", "file:loop"},
        "Unified cycle type filtering was incorrect");
    const UnifiedGraphCyclesResult nodeBounded =
        queryUnifiedGraphCycles(cycles, 2, 3, UnifiedGraphFilters{});
    require(
        nodeBounded.truncated && nodeBounded.cycles.size() == 1 &&
            nodeBounded.cycles.front() ==
                std::vector<std::string>{
                    "build-target:loop", "file:loop"},
        "Unified cycle detection did not report node-bound truncation");

    const UnifiedGraphCyclesResult edgeBoundedCycles =
        queryUnifiedGraphCycles(cycles, 3, 2, UnifiedGraphFilters{});
    require(
        edgeBoundedCycles.truncated &&
            edgeBoundedCycles.cycles.size() == 1,
        "Unified cycle detection did not report edge-bound truncation");

    UnifiedGraphSnapshot impactSnapshot;
    impactSnapshot.nodes = {
        {"file:root.cpp", "FILE", "C++", "root.cpp", "root.cpp"},
        {"file:direct.cpp", "FILE", "C++", "direct.cpp", "direct.cpp"},
        {"file:indirect.cpp", "FILE", "C++", "indirect.cpp", "indirect.cpp"},
        {"file:far.cpp", "FILE", "C++", "far.cpp", "far.cpp"},
        {"symbol:ignored", "SYMBOL", "FUNCTION", "ignored", "ignored.cpp"}};
    impactSnapshot.edges = {
        {"dependency-direct", "INCLUDES", "file:direct.cpp", "file:root.cpp"},
        {"dependency-indirect", "INCLUDES", "file:indirect.cpp", "file:direct.cpp"},
        {"dependency-far", "INCLUDES", "file:far.cpp", "file:indirect.cpp"},
        {"contains-symbol", "CONTAINS", "file:root.cpp", "symbol:ignored"}};

    UnifiedGraphFilters impactFilters;
    impactFilters.nodeTypes = {"FILE"};
    impactFilters.edgeKinds = {"INCLUDES"};
    const UnifiedGraphImpactResult impact = queryUnifiedGraphImpact(
        impactSnapshot,
        "file:root.cpp",
        2,
        10,
        10,
        impactFilters);
    require(
        impact.rootFound && impact.truncated &&
            impact.directImpacts.size() == 1 &&
            impact.directImpacts.front().node.id == "file:direct.cpp" &&
            impact.directImpacts.front().depth == 1 &&
            impact.indirectImpacts.size() == 1 &&
            impact.indirectImpacts.front().node.id == "file:indirect.cpp" &&
            impact.indirectImpacts.front().depth == 2 &&
            impact.edges.size() == 2,
        "Impact analysis did not separate bounded direct and indirect nodes");

    const UnifiedGraphImpactResult nodeLimitedImpact =
        queryUnifiedGraphImpact(
            impactSnapshot,
            "file:root.cpp",
            4,
            2,
            10,
            impactFilters);
    require(
        nodeLimitedImpact.truncated &&
            nodeLimitedImpact.directImpacts.size() == 1 &&
            nodeLimitedImpact.indirectImpacts.empty(),
        "Impact analysis did not enforce its node bound");

    const UnifiedGraphImpactResult edgeLimitedImpact =
        queryUnifiedGraphImpact(
            impactSnapshot,
            "file:root.cpp",
            4,
            10,
            1,
            impactFilters);
    require(
        edgeLimitedImpact.truncated &&
            edgeLimitedImpact.directImpacts.size() == 1 &&
            edgeLimitedImpact.indirectImpacts.empty() &&
            edgeLimitedImpact.edges.size() == 1,
        "Impact analysis did not enforce its edge bound");

    const UnifiedGraphImpactResult missingImpact = queryUnifiedGraphImpact(
        impactSnapshot,
        "file:missing.cpp",
        4,
        10,
        10,
        impactFilters);
    require(
        !missingImpact.rootFound && !missingImpact.truncated &&
            missingImpact.directImpacts.empty() &&
            missingImpact.indirectImpacts.empty() &&
            missingImpact.edges.empty(),
        "Impact analysis returned results for a missing root");
}

void testCoreGraphSnapshot()
{
    CoreGraphDatabase database;
    const UnifiedGraphSnapshot snapshot =
        loadCoreGraphSnapshot(database.get(), 1);
    require(
        snapshot.nodes.size() == 13,
        "Core graph snapshot included the wrong project or entity count");
    require(
        snapshot.edges.size() == 16,
        "Core graph snapshot included the wrong relationship count");
    require(
        std::is_sorted(
            snapshot.nodes.begin(),
            snapshot.nodes.end(),
            [](const UnifiedGraphNode &left, const UnifiedGraphNode &right) {
                return left.id < right.id;
            }),
        "Graph nodes were not sorted by ID");
    require(
        std::is_sorted(
            snapshot.edges.begin(),
            snapshot.edges.end(),
            [](const UnifiedGraphEdge &left, const UnifiedGraphEdge &right) {
                return left.id < right.id;
            }),
        "Graph edges were not sorted by ID");

    const auto fileNode = std::find_if(
        snapshot.nodes.begin(),
        snapshot.nodes.end(),
        [](const UnifiedGraphNode &node) {
            return node.id == "file:src/main.cpp";
        });
    const auto symbolNode = std::find_if(
        snapshot.nodes.begin(),
        snapshot.nodes.end(),
        [](const UnifiedGraphNode &node) {
            return node.id == "symbol:src/main.cpp";
        });
    require(
        fileNode != snapshot.nodes.end() &&
            fileNode->type == "FILE" &&
            fileNode->label == "src/main.cpp" &&
            fileNode->path == "src/main.cpp",
        "File graph node was not normalized or labeled correctly");
    require(
        symbolNode != snapshot.nodes.end() &&
            symbolNode->type == "SYMBOL" &&
            symbolNode->kind == "FUNCTION" &&
            symbolNode->label == "main",
        "Symbol graph node was not namespaced or labeled correctly");
    require(
        fileNode->id != symbolNode->id,
        "File and symbol identifiers collided across entity types");

    const auto contains = std::find_if(
        snapshot.edges.begin(),
        snapshot.edges.end(),
        [](const UnifiedGraphEdge &edge) {
            return edge.kind == "CONTAINS" &&
                   edge.sourceId == "file:src/main.cpp" &&
                   edge.targetId == "symbol:src/main.cpp";
        });
    const auto dependency = std::find_if(
        snapshot.edges.begin(),
        snapshot.edges.end(),
        [](const UnifiedGraphEdge &edge) {
            return edge.id == "edge:file-dependency:dependency-core";
        });
    const auto relationship = std::find_if(
        snapshot.edges.begin(),
        snapshot.edges.end(),
        [](const UnifiedGraphEdge &edge) {
            return edge.id ==
                   "edge:symbol-relationship:relationship-core";
        });
    require(
        contains != snapshot.edges.end(),
        "File containment edge was not projected");
    require(
        dependency != snapshot.edges.end() &&
            dependency->sourceId == "file:src/main.cpp" &&
            dependency->targetId == "file:include/api.hpp",
        "Resolved file dependency edge was not projected");
    require(
        relationship != snapshot.edges.end() &&
            relationship->sourceId == "symbol:src/main.cpp" &&
            relationship->targetId == "symbol:api-symbol",
        "Symbol relationship edge was not projected");
    const auto sourceDeclaration = std::find_if(
        snapshot.nodes.begin(),
        snapshot.nodes.end(),
        [](const UnifiedGraphNode &node) {
            return node.id == "build-target-source:source-core";
        });
    const auto sourceResolution = std::find_if(
        snapshot.edges.begin(),
        snapshot.edges.end(),
        [](const UnifiedGraphEdge &edge) {
            return edge.id ==
                   "edge:build-target-source:source-core:resolved";
        });
    const auto buildAssociation = std::find_if(
        snapshot.edges.begin(),
        snapshot.edges.end(),
        [](const UnifiedGraphEdge &edge) {
            return edge.id ==
                   "edge:build-invocation:invocation-core:target";
        });
    const auto targetNode = std::find_if(
        snapshot.nodes.begin(),
        snapshot.nodes.end(),
        [](const UnifiedGraphNode &node) {
            return node.id == "build-target:target-core";
        });
    const auto invocationNode = std::find_if(
        snapshot.nodes.begin(),
        snapshot.nodes.end(),
        [](const UnifiedGraphNode &node) {
            return node.id == "build-invocation:invocation-core";
        });
    const auto launchNode = std::find_if(
        snapshot.nodes.begin(),
        snapshot.nodes.end(),
        [](const UnifiedGraphNode &node) {
            return node.id == "process-launch:launch-core";
        });
    const auto outputAccess = std::find_if(
        snapshot.nodes.begin(),
        snapshot.nodes.end(),
        [](const UnifiedGraphNode &node) {
            return node.id == "process-file-access:access-output";
        });
    const auto accessResolution = std::find_if(
        snapshot.edges.begin(),
        snapshot.edges.end(),
        [](const UnifiedGraphEdge &edge) {
            return edge.id == "edge:process-file-access:access-input:file";
        });
    const auto accessLaunch = std::find_if(
        snapshot.edges.begin(),
        snapshot.edges.end(),
        [](const UnifiedGraphEdge &edge) {
            return edge.id ==
                   "edge:process-file-access:access-input:launch";
        });
    require(
        sourceDeclaration != snapshot.nodes.end() &&
            sourceDeclaration->type == "BUILD_TARGET_SOURCE" &&
            sourceDeclaration->path == "src/main.cpp" &&
            sourceResolution != snapshot.edges.end() &&
            sourceResolution->targetId == "file:src/main.cpp",
        "CMake target source declaration or file resolution was not projected");
    require(
        targetNode != snapshot.nodes.end() &&
            targetNode->type == "BUILD_TARGET" &&
            targetNode->label == "app" &&
            invocationNode != snapshot.nodes.end() &&
            invocationNode->type == "BUILD_INVOCATION" &&
            invocationNode->kind == "cmake" &&
            invocationNode->path == "src/main.cpp" &&
            buildAssociation != snapshot.edges.end() &&
            buildAssociation->targetId == "build-target:target-core",
        "Build target or invocation projection was incorrect");
    UnifiedGraphFilters buildImpactFilters;
    buildImpactFilters.nodeTypes = {
        "BUILD_TARGET", "BUILD_TARGET_SOURCE"};
    buildImpactFilters.edgeKinds = {
        "DECLARES_SOURCE", "RESOLVES_TO_FILE"};
    const UnifiedGraphImpactResult buildImpact = queryUnifiedGraphImpact(
        snapshot,
        "file:src/main.cpp",
        3,
        20,
        20,
        buildImpactFilters);
    const std::vector<UnifiedGraphImpactPath> buildImpactPaths =
        collectUnifiedGraphImpactPaths(
            snapshot,
            "file:src/main.cpp",
            buildImpact,
            "BUILD_TARGET");
    require(
        buildImpactPaths.size() == 1 &&
            buildImpactPaths.front().target.id == "build-target:target-core" &&
            buildImpactPaths.front().depth == 2 &&
            buildImpactPaths.front().nodes.size() == 3 &&
            buildImpactPaths.front().nodes[0].id == "file:src/main.cpp" &&
            buildImpactPaths.front().nodes[1].id ==
                "build-target-source:source-core" &&
            buildImpactPaths.front().nodes[2].id ==
                "build-target:target-core" &&
            buildImpactPaths.front().edges.size() == 2 &&
            buildImpactPaths.front().edges[0].kind == "RESOLVES_TO_FILE" &&
            buildImpactPaths.front().edges[0].sourceId ==
                "build-target-source:source-core" &&
            buildImpactPaths.front().edges[0].targetId ==
                "file:src/main.cpp" &&
            buildImpactPaths.front().edges[1].kind == "DECLARES_SOURCE" &&
            buildImpactPaths.front().edges[1].sourceId ==
                "build-target:target-core" &&
            buildImpactPaths.front().edges[1].targetId ==
                "build-target-source:source-core",
        "Build impact path did not preserve the source declaration evidence");
    UnifiedGraphFilters processImpactFilters;
    processImpactFilters.nodeTypes = {
        "BUILD_TARGET", "BUILD_TARGET_SOURCE", "PROCESS_LAUNCH"};
    processImpactFilters.edgeKinds = {
        "DECLARES_SOURCE", "RESOLVES_TO_FILE", "LAUNCHES_TARGET"};
    const UnifiedGraphImpactResult processImpact =
        queryUnifiedGraphImpact(
            snapshot,
            "file:src/main.cpp",
            5,
            20,
            20,
            processImpactFilters);
    const UnifiedGraphProcessImpactPathResult processImpactPaths =
        collectUnifiedGraphProcessImpactPaths(
            snapshot,
            "file:src/main.cpp",
            processImpact,
            5,
            20,
            20);
    require(
        !processImpactPaths.truncated &&
            processImpactPaths.paths.size() == 3,
        "Process impact path count or bounds were incorrect");
    require(
        processImpactPaths.paths[0].launchId ==
                "process-launch:launch-core" &&
            processImpactPaths.paths[0].accessId ==
                "process-file-access:access-foreign-file" &&
            processImpactPaths.paths[0].fileResolution == "unresolved" &&
            processImpactPaths.paths[1].accessId ==
                "process-file-access:access-input" &&
            processImpactPaths.paths[1].fileId == "file:src/main.cpp" &&
            processImpactPaths.paths[1].fileResolution == "resolved" &&
            processImpactPaths.paths[1].edges.back().kind ==
                "RESOLVES_TO_FILE" &&
            processImpactPaths.paths[2].accessId ==
                "process-file-access:access-output" &&
            processImpactPaths.paths[2].fileId.empty() &&
            processImpactPaths.paths[2].fileResolution == "unresolved",
        "Process impact paths did not preserve resolved and unresolved accesses");
    const UnifiedGraphProcessImpactPathResult boundedProcessImpactPaths =
        collectUnifiedGraphProcessImpactPaths(
            snapshot,
            "file:src/main.cpp",
            processImpact,
            3,
            20,
            20);
    require(
        boundedProcessImpactPaths.truncated &&
            boundedProcessImpactPaths.paths.size() == 1 &&
            boundedProcessImpactPaths.paths.front().accessId.empty() &&
            boundedProcessImpactPaths.paths.front().nodes.back().id ==
                "process-launch:launch-core",
        "Process impact paths did not enforce the total depth bound");
    const UnifiedGraphProcessImpactPathResult nodeBoundProcessPaths =
        collectUnifiedGraphProcessImpactPaths(
            snapshot,
            "file:src/main.cpp",
            processImpact,
            5,
            4,
            20);
    require(
        nodeBoundProcessPaths.truncated &&
            nodeBoundProcessPaths.paths.size() == 1 &&
            nodeBoundProcessPaths.paths.front().accessId.empty(),
        "Process impact paths did not enforce the total node bound");
    const UnifiedGraphProcessImpactPathResult edgeBoundProcessPaths =
        collectUnifiedGraphProcessImpactPaths(
            snapshot,
            "file:src/main.cpp",
            processImpact,
            5,
            20,
            3);
    require(
        edgeBoundProcessPaths.truncated &&
            edgeBoundProcessPaths.paths.size() == 1 &&
            edgeBoundProcessPaths.paths.front().accessId.empty(),
        "Process impact paths did not enforce the total edge bound");
    const UnifiedGraphProcessImpactPathResult fileDepthBoundPaths =
        collectUnifiedGraphProcessImpactPaths(
            snapshot,
            "file:src/main.cpp",
            processImpact,
            4,
            20,
            20);
    require(
        fileDepthBoundPaths.truncated &&
            fileDepthBoundPaths.paths.size() == 3 &&
            fileDepthBoundPaths.paths[1].accessId ==
                "process-file-access:access-input" &&
            fileDepthBoundPaths.paths[1].fileId.empty() &&
            fileDepthBoundPaths.paths[1].fileResolution == "truncated",
        "Process impact did not label a depth-truncated file resolution");
    require(
        launchNode != snapshot.nodes.end() &&
            launchNode->type == "PROCESS_LAUNCH" &&
            launchNode->label == "app" &&
            launchNode->path == "src/main.cpp",
        "Process launch node was not projected with its source and target");
    require(
        outputAccess != snapshot.nodes.end() &&
            outputAccess->type == "PROCESS_FILE_ACCESS" &&
            outputAccess->kind == "STDOUT_TO:TRUNCATE" &&
            outputAccess->path == "generated/output.dat" &&
            accessResolution != snapshot.edges.end() &&
            accessResolution->targetId == "file:src/main.cpp" &&
            accessLaunch != snapshot.edges.end() &&
            accessLaunch->sourceId == "process-launch:launch-core",
        "Process file-access projection was incorrect");
    require(
        std::none_of(
            snapshot.nodes.begin(),
            snapshot.nodes.end(),
            [](const UnifiedGraphNode &node) {
                return node.id == "build-target:target-other-project" ||
                       node.id == "process-launch:launch-cross-project";
            }),
        "Cross-project build or process entities were projected");
    require(
        std::none_of(
            snapshot.edges.begin(),
            snapshot.edges.end(),
            [](const UnifiedGraphEdge &edge) {
                return edge.id ==
                           "edge:build-target-source:source-cross-project:resolved" ||
                       edge.id ==
                           "edge:build-invocation:invocation-cross-project:target" ||
                       edge.id ==
                           "edge:process-file-access:access-foreign-file:file" ||
                       edge.id ==
                           "edge:process-file-access:access-cross-project-launch:launch";
            }),
        "Unresolved or cross-project build/process endpoints were connected");
    const UnifiedGraphSnapshot repeated =
        loadCoreGraphSnapshot(database.get(), 1);
    require(
        repeated.nodes.size() == snapshot.nodes.size() &&
            repeated.edges.size() == snapshot.edges.size(),
        "Repeated graph snapshot changed its contents");
    for (std::size_t i = 0; i < snapshot.nodes.size(); ++i)
    {
        require(
            repeated.nodes[i].id == snapshot.nodes[i].id,
            "Repeated graph snapshot changed node ordering or IDs");
    }
    for (std::size_t i = 0; i < snapshot.edges.size(); ++i)
    {
        require(
            repeated.edges[i].id == snapshot.edges[i].id,
            "Repeated graph snapshot changed edge ordering or IDs");
    }
    testUnifiedGraphQueries(snapshot);

    execute(
        database.get(),
        "INSERT INTO files VALUES (4, 1, 'src/main.cpp', 'C++');");
    bool duplicatePathRejected = false;
    try
    {
        loadCoreGraphSnapshot(database.get(), 1);
    }
    catch (const std::runtime_error &)
    {
        duplicatePathRejected = true;
    }
    require(
        duplicatePathRejected,
        "Duplicate normalized project paths were not rejected");
}
}

int main()
{
    try
    {
        TestDatabase database;
        const DependentsQueryResult depthLimited =
            queryDependents(database.get(), "root", 1, 10);
        require(depthLimited.rootFound, "Existing root was not found");
        require(depthLimited.nodes.size() == 3, "Unexpected depth result size");
        require(depthLimited.edges.size() == 2, "Unexpected depth edge count");
        require(depthLimited.truncated, "Depth boundary was not reported");

        const DependentsQueryResult nodeLimited =
            queryDependents(database.get(), "root", 10, 2);
        require(nodeLimited.nodes.size() == 2, "Node bound was not enforced");
        require(nodeLimited.truncated, "Node bound was not reported");

        const DependentsQueryResult missing =
            queryDependents(database.get(), "missing", 10, 10);
        require(!missing.rootFound, "Missing root was reported as found");
        require(missing.nodes.empty(), "Missing root returned nodes");
        require(missing.edges.empty(), "Missing root returned edges");

        const CyclesQueryResult cycles = queryCycles(database.get(), 8);
        require(!cycles.truncated, "Complete cycle query was truncated");
        require(cycles.cycles.size() == 2, "Cycle detection count was wrong");
        require(
            cycles.cycles[0] == std::vector<std::string>{"cycle-a", "cycle-b"},
            "Multi-node cycle membership was wrong");
        require(
            cycles.cycles[1] == std::vector<std::string>{"self"},
            "Self-cycle was not detected");

        const CyclesQueryResult boundedCycles =
            queryCycles(database.get(), 3);
        require(boundedCycles.truncated, "Cycle node bound was not reported");
        require(
            boundedCycles.cycles.size() == 1 &&
                boundedCycles.cycles[0] ==
                    std::vector<std::string>{"cycle-a", "cycle-b"},
            "Bounded cycle results were unexpected");

        execute(
            database.get(),
            "DELETE FROM relationships WHERE id = 'edge-middle-root';");
        const DependentsQueryResult refreshed =
            queryDependents(database.get(), "root", 10, 10);
        require(refreshed.nodes.size() == 2, "Updated graph was not observed");
        require(
            refreshed.edges.size() == 1 &&
                refreshed.edges.front().id == "edge-other-root",
            "Stale relationship was returned");
        testCoreGraphSnapshot();
        return 0;
    }
    catch (const std::exception &error)
    {
        fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
