#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include <sqlite3.h>
#include <windows.h>

namespace fs = std::filesystem;

namespace
{
void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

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

std::string pathToUtf8(const fs::path &path)
{
    const auto value = path.u8string();
    return std::string(value.begin(), value.end());
}

enum class ImpactEvidenceFixture
{
   CLEAN,
   INCOMPLETE,
   RESOLUTION_UNAVAILABLE,
   LEGACY_RUN_STATUS
};

class TestWorkspace
{
public:
   explicit TestWorkspace(
       ImpactEvidenceFixture evidenceFixture = ImpactEvidenceFixture::CLEAN)
    {
        const auto timestamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() /
               ("codescope graph cli test " + std::to_string(timestamp));
        fs::create_directories(path / ".codescope");

        sqlite3 *db = nullptr;
        const fs::path databasePath = path / ".codescope" / "index.db";
        if (sqlite3_open(databasePath.string().c_str(), &db) != SQLITE_OK)
        {
            const std::string message =
                db ? sqlite3_errmsg(db) : "Could not open graph CLI fixture";
            if (db)
                sqlite3_close(db);
            throw std::runtime_error(message);
        }

        try
        {
            execute(db, R"sql(
                CREATE TABLE projects (
                    id INTEGER PRIMARY KEY,
                    root_path TEXT NOT NULL
                );
                CREATE TABLE files (
                    id INTEGER PRIMARY KEY,
                    project_id INTEGER NOT NULL,
                    relative_path TEXT NOT NULL,
                    language TEXT NOT NULL,
                    content_hash TEXT NOT NULL DEFAULT '',
                    cpp_parse_hash TEXT NOT NULL DEFAULT ''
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
                CREATE TABLE call_sites (
                    id TEXT PRIMARY KEY,
                    source_file_id INTEGER NOT NULL,
                    caller_symbol_id TEXT NOT NULL,
                    callee_expression TEXT NOT NULL,
                    argument_count INTEGER NOT NULL,
                    start_line INTEGER NOT NULL,
                    start_column INTEGER NOT NULL
                );
                CREATE TABLE inheritance_references (
                    id TEXT PRIMARY KEY,
                    source_file_id INTEGER NOT NULL,
                    source_symbol_id TEXT NOT NULL,
                    target_name TEXT NOT NULL
                );
                CREATE TABLE symbol_reference_sites (
                    id TEXT PRIMARY KEY,
                    source_file_id INTEGER NOT NULL,
                    source_symbol_id TEXT NOT NULL,
                    target_expression TEXT NOT NULL,
                    start_line INTEGER NOT NULL,
                    start_column INTEGER NOT NULL
                );
                CREATE TABLE analysis_runs (
                    id INTEGER PRIMARY KEY,
                    project_id INTEGER NOT NULL,
                    status TEXT NOT NULL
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
            )sql");

            const std::string rootPath = pathToUtf8(fs::canonical(path));
            sqlite3_stmt *insertProject = nullptr;
            if (sqlite3_prepare_v2(
                    db,
                    "INSERT INTO projects (id, root_path) VALUES (1, ?);",
                    -1,
                    &insertProject,
                    nullptr) != SQLITE_OK)
                throw std::runtime_error(sqlite3_errmsg(db));
            sqlite3_bind_text(
                insertProject, 1, rootPath.c_str(), -1, SQLITE_TRANSIENT);
            const int insertResult = sqlite3_step(insertProject);
            sqlite3_finalize(insertProject);
            if (insertResult != SQLITE_DONE)
                throw std::runtime_error(sqlite3_errmsg(db));

            execute(db, R"sql(
                INSERT INTO files (id, project_id, relative_path, language)
                VALUES (1, 1, 'src/main.cpp', 'C++');
                INSERT INTO analysis_runs VALUES (1, 1, 'completed_clean');
                INSERT INTO symbols VALUES ('symbol-main', 1, 'FUNCTION', 'main');
                INSERT INTO symbols VALUES
                    ('symbol-caller', 1, 'FUNCTION', 'caller'),
                    ('symbol-base', 1, 'CLASS', 'Base'),
                    ('symbol-derived', 1, 'CLASS', 'Derived');
                INSERT INTO relationships VALUES
                    ('relationship-call', 'CALLS', 'symbol-caller', 'symbol-main'),
                    ('relationship-inheritance', 'INHERITS',
                     'symbol-derived', 'symbol-base');
                INSERT INTO file_dependencies VALUES
                    ('dependency-self', 1, 1, 'INCLUDES');
                INSERT INTO build_targets VALUES
                    ('target-app', 1, 1, 'app', 'EXECUTABLE', 'bin/app');
                INSERT INTO build_target_sources VALUES
                    ('source-main', 'target-app', 'src/main.cpp', 1, 1);
                INSERT INTO build_invocations VALUES
                    ('build-main', 1, 1, 'cmake', 'build', 'app', '', 2, '', 'target-app');
                INSERT INTO process_launches VALUES
                    ('launch-app', 1, 1, 'target-app', '["--private-arg"]', 3);
                INSERT INTO process_file_accesses VALUES
                    ('access-output', 1, 'launch-app', NULL, 'out.txt',
                     'STDOUT_TO', 'TRUNCATE');
                WITH RECURSIVE sequence(value) AS (
                    VALUES (0)
                    UNION ALL
                    SELECT value + 1 FROM sequence WHERE value < 999
                )
                INSERT INTO files (id, project_id, relative_path, language)
                SELECT value + 2, 1,
                       'bench/' || printf('%05d', value) || '.cpp', 'C++'
                FROM sequence;
                WITH RECURSIVE sequence(value) AS (
                    VALUES (0)
                    UNION ALL
                    SELECT value + 1 FROM sequence WHERE value < 998
                )
                INSERT INTO file_dependencies
                    (id, source_file_id, target_file_id, kind)
                SELECT 'bench-edge-' || printf('%05d', value),
                       value + 2, value + 3, 'INCLUDES'
                FROM sequence;
            )sql");

            if (evidenceFixture == ImpactEvidenceFixture::INCOMPLETE)
            {
                execute(db, R"sql(
                    UPDATE files
                    SET content_hash = 'current-hash',
                        cpp_parse_hash = 'previous-hash'
                    WHERE id = 1;
                    INSERT INTO file_dependencies
                        VALUES ('dependency-unresolved', 1, NULL, 'INCLUDES');
                    INSERT INTO build_target_sources
                        VALUES ('source-unresolved', 'target-app',
                                'missing.cpp', NULL, 4);
                    UPDATE analysis_runs
                    SET status = 'completed_with_errors';
                )sql");
            }
            else if (
                evidenceFixture ==
                ImpactEvidenceFixture::RESOLUTION_UNAVAILABLE)
            {
                execute(db, R"sql(
                    INSERT INTO call_sites VALUES
                        ('call-unresolved', 1, 'symbol-main', 'opaque_call', 0, 4, 1);
                    INSERT INTO inheritance_references VALUES
                        ('inheritance-unresolved', 1, 'symbol-derived', 'UnknownBase');
                    INSERT INTO symbol_reference_sites VALUES
                        ('reference-unresolved', 1, 'symbol-main', 'unknown::symbol', 5, 1);
                )sql");
            }
            else if (evidenceFixture == ImpactEvidenceFixture::LEGACY_RUN_STATUS)
            {
                execute(
                    db,
                    "UPDATE analysis_runs SET status = 'completed';");
            }
        }
        catch (...)
        {
            sqlite3_close(db);
            throw;
        }

        sqlite3_close(db);
    }

    ~TestWorkspace()
    {
        std::error_code error;
        fs::remove_all(path, error);
    }

    fs::path path;
};

struct CliResult
{
    int exitCode = -1;
    std::string standardOutput;
    std::string standardError;
};

class ScopedHandle
{
public:
    explicit ScopedHandle(HANDLE value = INVALID_HANDLE_VALUE) : handle(value) {}

    ~ScopedHandle()
    {
        reset();
    }

    ScopedHandle(const ScopedHandle &) = delete;
    ScopedHandle &operator=(const ScopedHandle &) = delete;

    HANDLE get() const
    {
        return handle;
    }

    void reset(HANDLE value = INVALID_HANDLE_VALUE)
    {
        if (handle != INVALID_HANDLE_VALUE && handle != nullptr)
            CloseHandle(handle);
        handle = value;
    }

private:
    HANDLE handle;
};

std::wstring toWide(const std::string &value)
{
    const int length = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1, nullptr, 0);
    if (length == 0)
        throw std::runtime_error("Could not convert a CLI argument to UTF-16");

    std::wstring result(static_cast<std::size_t>(length), L'\0');
    if (MultiByteToWideChar(
            CP_UTF8,
            MB_ERR_INVALID_CHARS,
            value.c_str(),
            -1,
            result.data(),
            length) == 0)
        throw std::runtime_error("Could not convert a CLI argument to UTF-16");
    result.resize(static_cast<std::size_t>(length - 1));
    return result;
}

std::wstring quoteWindowsArgument(const std::wstring &value)
{
    std::wstring result = L"\"";
    std::size_t backslashes = 0;
    for (wchar_t character : value)
    {
        if (character == L'\\')
        {
            ++backslashes;
        }
        else if (character == L'"')
        {
            result.append(backslashes * 2 + 1, L'\\');
            result += L'"';
            backslashes = 0;
        }
        else
        {
            result.append(backslashes, L'\\');
            result += character;
            backslashes = 0;
        }
    }
    result.append(backslashes * 2, L'\\');
    result += L'"';
    return result;
}

std::string readFile(const fs::path &path)
{
    std::ifstream file(path, std::ios::binary);
    return std::string(
        std::istreambuf_iterator<char>(file),
        std::istreambuf_iterator<char>());
}

CliResult runCli(
    const fs::path &engine,
    const TestWorkspace &workspace,
    const std::vector<std::string> &arguments,
    const std::string &name)
{
    const fs::path outputPath = workspace.path / (name + ".stdout");
    const fs::path errorPath = workspace.path / (name + ".stderr");
    SECURITY_ATTRIBUTES securityAttributes = {};
    securityAttributes.nLength = sizeof(securityAttributes);
    securityAttributes.bInheritHandle = TRUE;
    ScopedHandle outputHandle(CreateFileW(
        outputPath.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        &securityAttributes,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr));
    ScopedHandle errorHandle(CreateFileW(
        errorPath.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        &securityAttributes,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr));
    ScopedHandle inputHandle(CreateFileW(
        L"NUL",
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        &securityAttributes,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr));
    if (outputHandle.get() == INVALID_HANDLE_VALUE ||
        errorHandle.get() == INVALID_HANDLE_VALUE ||
        inputHandle.get() == INVALID_HANDLE_VALUE)
        throw std::runtime_error("Could not create graph CLI output files");

    std::wstring command = quoteWindowsArgument(engine.wstring());
    for (const std::string &argument : arguments)
        command += L" " + quoteWindowsArgument(toWide(argument));
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');

    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = inputHandle.get();
    startup.hStdOutput = outputHandle.get();
    startup.hStdError = errorHandle.get();

    PROCESS_INFORMATION process = {};
    if (!CreateProcessW(
            engine.c_str(),
            mutableCommand.data(),
            nullptr,
            nullptr,
            TRUE,
            CREATE_NO_WINDOW,
            nullptr,
            nullptr,
            &startup,
            &process))
        throw std::runtime_error("Could not start graph CLI process");

    ScopedHandle processHandle(process.hProcess);
    ScopedHandle threadHandle(process.hThread);
    if (WaitForSingleObject(processHandle.get(), INFINITE) != WAIT_OBJECT_0)
        throw std::runtime_error("Could not wait for graph CLI process");

    CliResult result;
    DWORD exitCode = 0;
    if (!GetExitCodeProcess(processHandle.get(), &exitCode))
        throw std::runtime_error("Could not read graph CLI exit code");
    result.exitCode = static_cast<int>(exitCode);
    outputHandle.reset();
    errorHandle.reset();
    result.standardOutput = readFile(outputPath);
    result.standardError = readFile(errorPath);
    return result;
}

void requireJsonLine(const std::string &output)
{
    require(
        !output.empty() && output.front() == '{' && output.back() == '\n' &&
            output.find('\n') == output.size() - 1,
        "Graph CLI did not emit exactly one JSON line on stdout");
}

void testUnifiedGraphCli(const fs::path &engine)
{
    TestWorkspace workspace;
    const fs::path databasePath =
        workspace.path / ".codescope" / "index.db";
    const std::string databaseBefore = readFile(databasePath);
    require(!databaseBefore.empty(), "Graph CLI fixture database is empty");
    const std::vector<std::string> snapshotArguments = {
        "--graph-snapshot", pathToUtf8(workspace.path)};
    const CliResult snapshot = runCli(engine, workspace, snapshotArguments, "snapshot");
    const CliResult repeatedSnapshot =
        runCli(engine, workspace, snapshotArguments, "snapshot-repeat");
    require(snapshot.exitCode == 0 && snapshot.standardError.empty() &&
                snapshot.standardOutput == repeatedSnapshot.standardOutput,
            "Graph snapshot failed or was nondeterministic");
    requireJsonLine(snapshot.standardOutput);
    require(snapshot.standardOutput.find("\"query\":\"graph-snapshot\",\"status\":\"ok\"") != std::string::npos &&
                snapshot.standardOutput.find("\"id\":\"file:src/main.cpp\"") != std::string::npos &&
                snapshot.standardOutput.find("\"kind\":\"CALLS\"") != std::string::npos &&
                snapshot.standardOutput.find("\"private-arg\"") == std::string::npos,
            "Graph snapshot omitted indexed data or exposed process arguments");
    const CliResult invalidSnapshot = runCli(
        engine, workspace, {"--graph-snapshot", pathToUtf8(workspace.path), "extra"}, "snapshot-invalid");
    require(invalidSnapshot.exitCode != 0 && invalidSnapshot.standardOutput.empty(),
            "Graph snapshot accepted invalid arguments");
    const std::vector<std::string> traverseArguments = {
        "--graph-traverse",
        pathToUtf8(workspace.path),
        "process-launch:launch-app",
        "outgoing",
        "3",
        "20",
        "20",
        "PROCESS_LAUNCH,BUILD_TARGET,BUILD_TARGET_SOURCE,FILE",
        "LAUNCHES_TARGET,DECLARES_SOURCE,RESOLVES_TO_FILE"};
    const CliResult traverse = runCli(
        engine, workspace, traverseArguments, "traverse");
    const CliResult repeatedTraverse = runCli(
        engine, workspace, traverseArguments, "traverse-repeat");
    if (traverse.exitCode != 0 || !traverse.standardError.empty() ||
        traverse.standardOutput != repeatedTraverse.standardOutput)
    {
        throw std::runtime_error(
            "Unified traversal CLI failed or was nondeterministic; exit=" +
            std::to_string(traverse.exitCode) + "; stdout=" +
            traverse.standardOutput + "; stderr=" + traverse.standardError);
    }
    requireJsonLine(traverse.standardOutput);
    require(
        traverse.standardOutput.find(
            "\"query\":\"graph-traverse\",\"status\":\"ok\"") !=
                std::string::npos &&
            traverse.standardOutput.find("\"truncated\":false") !=
                std::string::npos &&
            traverse.standardOutput.find(
                "\"nodeTypes\":[\"BUILD_TARGET\",\"BUILD_TARGET_SOURCE\","
                "\"FILE\",\"PROCESS_LAUNCH\"]") != std::string::npos &&
            traverse.standardOutput.find("\"private-arg\"") ==
                std::string::npos,
        "Unified traversal JSON omitted fields or exposed process arguments");

    const std::vector<std::string> pathArguments = {
        "--graph-path",
        pathToUtf8(workspace.path),
        "process-launch:launch-app",
        "file:src/main.cpp",
        "outgoing",
        "3",
        "20",
        "20",
        "PROCESS_LAUNCH,BUILD_TARGET,BUILD_TARGET_SOURCE,FILE",
        "LAUNCHES_TARGET,DECLARES_SOURCE,RESOLVES_TO_FILE"};
    const CliResult path = runCli(engine, workspace, pathArguments, "path");
    const CliResult repeatedPath =
        runCli(engine, workspace, pathArguments, "path-repeat");
    require(
        path.exitCode == 0 && path.standardError.empty() &&
            path.standardOutput == repeatedPath.standardOutput,
        "Unified path CLI failed or was nondeterministic");
    requireJsonLine(path.standardOutput);
    require(
        path.standardOutput.find(
            "\"query\":\"graph-path\",\"status\":\"found\"") !=
                std::string::npos &&
            path.standardOutput.find("\"pathFound\":true") !=
                std::string::npos,
        "Unified path CLI returned an incorrect result");

    const std::vector<std::string> cycleArguments = {
        "--graph-cycles",
        pathToUtf8(workspace.path),
        "2000",
        "2000",
        "FILE",
        "INCLUDES"};
    const CliResult cycles =
        runCli(engine, workspace, cycleArguments, "cycles");
    const CliResult repeatedCycles =
        runCli(engine, workspace, cycleArguments, "cycles-repeat");
    require(
        cycles.exitCode == 0 && cycles.standardError.empty() &&
            cycles.standardOutput == repeatedCycles.standardOutput,
        "Unified cycles CLI failed or was nondeterministic");
    requireJsonLine(cycles.standardOutput);
    require(
        cycles.standardOutput.find(
            "\"cycles\":[[\"file:src/main.cpp\"]]") !=
                std::string::npos,
        "Unified cycles CLI did not serialize its self-cycle");

    const std::vector<std::string> impactArguments = {
        "--graph-impact",
        pathToUtf8(workspace.path),
        "file:bench/00999.cpp",
        "2",
        "20",
        "20",
        "FILE",
        "INCLUDES"};
    const CliResult impact =
        runCli(engine, workspace, impactArguments, "impact");
    const CliResult repeatedImpact =
        runCli(engine, workspace, impactArguments, "impact-repeat");
    require(
        impact.exitCode == 0 && impact.standardError.empty() &&
            impact.standardOutput == repeatedImpact.standardOutput,
        "Unified impact CLI failed or was nondeterministic");
    requireJsonLine(impact.standardOutput);
    require(
        impact.standardOutput.find(
            "\"query\":\"graph-impact\",\"status\":\"ok\"") !=
                std::string::npos &&
            impact.standardOutput.find(
                "\"direct\":[{\"id\":\"file:bench/00998.cpp\"") !=
                std::string::npos &&
            impact.standardOutput.find(
                "\"indirect\":[{\"id\":\"file:bench/00997.cpp\"") !=
                std::string::npos &&
            impact.standardOutput.find(
                "\"evidence\":{\"status\":\"no_known_gaps\"") !=
                std::string::npos &&
            impact.standardOutput.find("\"depth\":2}") !=
                std::string::npos &&
            impact.standardOutput.find("\"truncated\":true") !=
                std::string::npos,
        "Impact CLI did not classify bounded direct and indirect dependents");

    const CliResult callers = runCli(
        engine,
        workspace,
        {"--graph-impact",
         pathToUtf8(workspace.path),
         "symbol:symbol-main",
         "callers",
         "2",
         "20",
         "20"},
        "callers-impact");
    require(
        callers.exitCode == 0 && callers.standardError.empty(),
        "Callers impact profile failed");
    requireJsonLine(callers.standardOutput);
    require(
        callers.standardOutput.find("\"profile\":\"callers\"") !=
                std::string::npos &&
            callers.standardOutput.find("\"edgeKinds\":[\"CALLS\"]") !=
                std::string::npos &&
            callers.standardOutput.find(
                "\"direct\":[{\"id\":\"symbol:symbol-caller\"") !=
                std::string::npos,
        "Callers profile did not restrict impacts to incoming CALLS edges");

    const CliResult symbolDependents = runCli(
        engine,
        workspace,
        {"--graph-impact",
         pathToUtf8(workspace.path),
         "symbol:symbol-main",
         "symbol-dependents",
         "2",
         "20",
         "20"},
        "symbol-dependents-impact");
    require(
        symbolDependents.exitCode == 0 &&
            symbolDependents.standardError.empty() &&
            symbolDependents.standardOutput.find(
                "\"profile\":\"symbol-dependents\"") != std::string::npos &&
            symbolDependents.standardOutput.find(
                "\"edgeKinds\":[\"CALLS\",\"INHERITS\",\"REFERENCES\"]") !=
                std::string::npos &&
            symbolDependents.standardOutput.find(
                "\"direct\":[{\"id\":\"symbol:symbol-caller\"") !=
                std::string::npos,
        "Symbol dependents profile did not use its documented relationship set");

    const CliResult subclasses = runCli(
        engine,
        workspace,
        {"--graph-impact",
         pathToUtf8(workspace.path),
         "symbol:symbol-base",
         "subclasses",
         "2",
         "20",
         "20"},
        "subclasses-impact");
    require(
        subclasses.exitCode == 0 && subclasses.standardError.empty(),
        "Subclasses impact profile failed");
    requireJsonLine(subclasses.standardOutput);
    require(
        subclasses.standardOutput.find("\"edgeKinds\":[\"INHERITS\"]") !=
                std::string::npos &&
            subclasses.standardOutput.find(
                "\"direct\":[{\"id\":\"symbol:symbol-derived\"") !=
                std::string::npos,
        "Subclasses profile did not restrict impacts to incoming INHERITS edges");

    const CliResult fileDependents = runCli(
        engine,
        workspace,
        {"--graph-impact",
         pathToUtf8(workspace.path),
         "file:bench/00999.cpp",
         "file-dependents",
         "2",
         "20",
         "20"},
        "file-dependents-impact");
    require(
        fileDependents.exitCode == 0 &&
            fileDependents.standardError.empty() &&
            fileDependents.standardOutput.find(
                "\"direct\":[{\"id\":\"file:bench/00998.cpp\"") !=
                std::string::npos &&
            fileDependents.standardOutput.find(
                "\"edgeKinds\":[\"INCLUDES\"]") != std::string::npos,
        "File dependents profile did not use incoming INCLUDES edges");

    const CliResult emptyKnownCoverage = runCli(
        engine,
        workspace,
        {"--graph-impact",
         pathToUtf8(workspace.path),
         "file:bench/00000.cpp",
         "file-dependents",
         "1",
         "20",
         "20"},
        "empty-known-coverage");
    require(
        emptyKnownCoverage.exitCode == 0 &&
            emptyKnownCoverage.standardError.empty() &&
            emptyKnownCoverage.standardOutput.find(
                "\"direct\":[],\"indirect\":[],\"edges\":[]") !=
                std::string::npos &&
            emptyKnownCoverage.standardOutput.find(
                "\"evidence\":{\"status\":\"no_known_gaps\"") !=
                std::string::npos,
        "Empty impact without detected coverage gaps was not distinguished");

    const CliResult buildTargetImpact = runCli(
        engine,
        workspace,
        {"--graph-impact",
         pathToUtf8(workspace.path),
         "file:src/main.cpp",
         "build-targets",
         "4",
         "50",
         "50"},
        "build-target-impact");
    require(
        buildTargetImpact.exitCode == 0 &&
            buildTargetImpact.standardError.empty() &&
            buildTargetImpact.standardOutput.find(
                "\"profile\":\"build-targets\"") != std::string::npos &&
            buildTargetImpact.standardOutput.find(
                "\"indirect\":[{\"id\":\"build-target:target-app\"") !=
                std::string::npos &&
            buildTargetImpact.standardOutput.find(
                "\"targetPaths\":[{\"targetId\":\"build-target:target-app\","
                "\"depth\":2") != std::string::npos &&
            buildTargetImpact.standardOutput.find(
                "\"id\":\"file:src/main.cpp\"") != std::string::npos &&
            buildTargetImpact.standardOutput.find(
                "\"id\":\"build-target-source:source-main\"") !=
                std::string::npos,
        "Build target impact did not preserve the source-to-target path");

    const CliResult boundedBuildTargetImpact = runCli(
        engine,
        workspace,
        {"--graph-impact",
         pathToUtf8(workspace.path),
         "file:src/main.cpp",
         "build-targets",
         "1",
         "50",
         "50"},
        "bounded-build-target-impact");
    require(
        boundedBuildTargetImpact.exitCode == 0 &&
            boundedBuildTargetImpact.standardError.empty() &&
            boundedBuildTargetImpact.standardOutput.find(
                "\"truncated\":true") != std::string::npos &&
            boundedBuildTargetImpact.standardOutput.find(
                "\"targetPaths\":[]") != std::string::npos,
        "Build target impact paths exceeded the requested depth bound");

    const std::vector<std::string> processImpactArguments = {
        "--graph-impact",
        pathToUtf8(workspace.path),
        "file:src/main.cpp",
        "process-impact",
        "5",
        "50",
        "50"};
    const CliResult processImpact = runCli(
        engine,
        workspace,
        processImpactArguments,
        "process-impact");
    const CliResult repeatedProcessImpact = runCli(
        engine,
        workspace,
        processImpactArguments,
        "process-impact-repeat");
    require(
        processImpact.exitCode == 0 &&
            processImpact.standardError.empty() &&
            processImpact.standardOutput ==
                repeatedProcessImpact.standardOutput &&
            processImpact.standardOutput.find(
                "\"profile\":\"process-impact\"") != std::string::npos &&
            processImpact.standardOutput.find(
                "\"unresolvedProcessFileAccesses\":1") !=
                std::string::npos &&
            processImpact.standardOutput.find(
                "\"evidence\":{\"status\":\"incomplete\"") !=
                std::string::npos &&
            processImpact.standardOutput.find(
                "\"processPaths\":[{\"launchId\":\"process-launch:launch-app\","
                "\"accessId\":\"process-file-access:access-output\","
                "\"fileId\":null,\"fileResolution\":\"unresolved\"") !=
                std::string::npos &&
            processImpact.standardOutput.find("\"private-arg\"") ==
                std::string::npos,
        "Process impact did not return deterministic static access evidence");

    const CliResult boundedProcessImpact = runCli(
        engine,
        workspace,
        {"--graph-impact",
         pathToUtf8(workspace.path),
         "file:src/main.cpp",
         "process-impact",
         "3",
         "50",
         "50"},
        "bounded-process-impact");
    require(
        boundedProcessImpact.exitCode == 0 &&
            boundedProcessImpact.standardError.empty() &&
            boundedProcessImpact.standardOutput.find(
                "\"truncated\":true") != std::string::npos &&
            boundedProcessImpact.standardOutput.find(
                "\"accessId\":null") != std::string::npos,
        "Process impact did not report access paths beyond the depth bound");

    const CliResult wrongProfileRoot = runCli(
        engine,
        workspace,
        {"--graph-impact",
         pathToUtf8(workspace.path),
         "file:src/main.cpp",
         "callers",
         "2",
         "20",
         "20"},
        "wrong-profile-root");
    require(
        wrongProfileRoot.exitCode != 0 &&
            wrongProfileRoot.standardOutput.empty() &&
            wrongProfileRoot.standardError.find(
                "requires a SYMBOL root") != std::string::npos,
        "Impact profile accepted a root of the wrong entity type");

    const CliResult wrongProcessImpactRoot = runCli(
        engine,
        workspace,
        {"--graph-impact",
         pathToUtf8(workspace.path),
         "symbol:symbol-main",
         "process-impact",
         "5",
         "50",
         "50"},
        "wrong-process-impact-root");
    require(
        wrongProcessImpactRoot.exitCode != 0 &&
            wrongProcessImpactRoot.standardOutput.empty() &&
            wrongProcessImpactRoot.standardError.find(
                "requires a FILE root") != std::string::npos,
        "Process impact profile accepted a root of the wrong entity type");

    TestWorkspace incompleteWorkspace(ImpactEvidenceFixture::INCOMPLETE);
    const CliResult incompleteEvidence = runCli(
        engine,
        incompleteWorkspace,
        {"--graph-impact",
         pathToUtf8(incompleteWorkspace.path),
         "file:bench/00000.cpp",
         "file-dependents",
         "1",
         "20",
         "20"},
        "incomplete-impact-evidence");
    require(
        incompleteEvidence.exitCode == 0 &&
            incompleteEvidence.standardError.empty() &&
            incompleteEvidence.standardOutput.find(
                "\"direct\":[],\"indirect\":[]") != std::string::npos &&
            incompleteEvidence.standardOutput.find(
                "\"evidence\":{\"status\":\"incomplete\"") !=
                std::string::npos &&
            incompleteEvidence.standardOutput.find(
                "\"analysisRunStatus\":\"errors\"") != std::string::npos &&
            incompleteEvidence.standardOutput.find(
                "\"unparsedSourceFiles\":1") != std::string::npos &&
            incompleteEvidence.standardOutput.find(
                "\"unresolvedFileDependencies\":1") != std::string::npos,
        "Empty impact with known indexing gaps was not marked incomplete");
    const CliResult unresolvedBuildSourceEvidence = runCli(
        engine,
        incompleteWorkspace,
        {"--graph-impact",
         pathToUtf8(incompleteWorkspace.path),
         "file:src/main.cpp",
         "build-targets",
         "2",
         "20",
         "20"},
        "unresolved-build-source-evidence");
    require(
        unresolvedBuildSourceEvidence.exitCode == 0 &&
            unresolvedBuildSourceEvidence.standardError.empty() &&
            unresolvedBuildSourceEvidence.standardOutput.find(
                "\"unresolvedBuildTargetSources\":1") != std::string::npos &&
            unresolvedBuildSourceEvidence.standardOutput.find(
                "\"evidence\":{\"status\":\"incomplete\"") !=
                std::string::npos,
        "Unresolved CMake source declarations were not reported");

    TestWorkspace unavailableWorkspace(
        ImpactEvidenceFixture::RESOLUTION_UNAVAILABLE);
    const CliResult unavailableEvidence = runCli(
        engine,
        unavailableWorkspace,
        {"--graph-impact",
         pathToUtf8(unavailableWorkspace.path),
         "symbol:symbol-main",
         "symbol-dependents",
         "1",
         "20",
         "20"},
        "unavailable-impact-evidence");
    require(
        unavailableEvidence.exitCode == 0 &&
            unavailableEvidence.standardError.empty() &&
            unavailableEvidence.standardOutput.find(
                "\"evidence\":{\"status\":\"unavailable\"") !=
                std::string::npos &&
            unavailableEvidence.standardOutput.find(
                "\"callSiteResolutionUnavailable\":1") !=
                std::string::npos &&
            unavailableEvidence.standardOutput.find(
                "\"inheritanceResolutionUnavailable\":1") !=
                std::string::npos &&
            unavailableEvidence.standardOutput.find(
                "\"symbolReferenceResolutionUnavailable\":1") !=
                std::string::npos,
        "Unresolved symbol evidence was not reported as unavailable");

    TestWorkspace legacyWorkspace(ImpactEvidenceFixture::LEGACY_RUN_STATUS);
    const CliResult legacyEvidence = runCli(
        engine,
        legacyWorkspace,
        {"--graph-impact",
         pathToUtf8(legacyWorkspace.path),
         "file:bench/00000.cpp",
         "file-dependents",
         "1",
         "20",
         "20"},
        "legacy-impact-evidence");
    require(
        legacyEvidence.exitCode == 0 &&
            legacyEvidence.standardError.empty() &&
            legacyEvidence.standardOutput.find(
                "\"evidence\":{\"status\":\"unavailable\"") !=
                std::string::npos &&
            legacyEvidence.standardOutput.find(
                "\"analysisRunStatus\":\"unknown\"") !=
                std::string::npos,
        "Legacy analysis status was incorrectly treated as complete coverage");

    const CliResult missingImpact = runCli(
        engine,
        workspace,
        {"--graph-impact",
         pathToUtf8(workspace.path),
         "file:absent.cpp",
         "2",
         "20",
         "20",
         "FILE",
         "INCLUDES"},
        "missing-impact");
    require(
        missingImpact.exitCode == 0 && missingImpact.standardError.empty() &&
            missingImpact.standardOutput.find(
                "\"query\":\"graph-impact\",\"status\":\"not_found\"") !=
                std::string::npos &&
            missingImpact.standardOutput.find(
                "\"direct\":[],\"indirect\":[],\"edges\":[]") !=
                std::string::npos &&
            missingImpact.standardOutput.find(
                "\"evidence\":{\"status\":\"not_applicable\"") !=
                std::string::npos,
        "Missing impact root was not represented as an empty report");

    const CliResult existingDependents = runCli(
        engine,
        workspace,
        {"--dependents",
         pathToUtf8(workspace.path),
         "symbol-main",
         "2",
         "10"},
        "existing-dependents");
    require(
        existingDependents.exitCode == 0 &&
            existingDependents.standardError.empty() &&
            existingDependents.standardOutput.find(
                "\"query\":\"dependents\",\"status\":\"ok\"") !=
                std::string::npos,
        "Existing symbol dependents CLI behavior regressed");

    const CliResult existingCycles = runCli(
        engine,
        workspace,
        {"--cycles", pathToUtf8(workspace.path), "10"},
        "existing-cycles");
    require(
        existingCycles.exitCode == 0 && existingCycles.standardError.empty() &&
            existingCycles.standardOutput.find("\"query\":\"cycles\"") !=
                std::string::npos,
        "Existing symbol cycles CLI behavior regressed");

    const CliResult invalidDirection = runCli(
        engine,
        workspace,
        {"--graph-traverse",
         pathToUtf8(workspace.path),
         "file:src/main.cpp",
         "sideways",
         "1",
         "10",
         "10",
         "-",
         "-"},
        "invalid-direction");
    require(
        invalidDirection.exitCode != 0 &&
            invalidDirection.standardOutput.empty() &&
            invalidDirection.standardError.find("Invalid graph direction") !=
                std::string::npos,
        "Invalid graph directions were not reported only on stderr");

    const CliResult invalidLimit = runCli(
        engine,
        workspace,
        {"--graph-traverse",
         pathToUtf8(workspace.path),
         "file:src/main.cpp",
         "outgoing",
         "1",
         "0",
         "10",
         "-",
         "-"},
        "invalid-limit");
    require(
        invalidLimit.exitCode != 0 &&
            invalidLimit.standardOutput.empty() &&
            invalidLimit.standardError.find("Invalid graph query limit") !=
                std::string::npos,
        "Invalid graph limits were not reported only on stderr");

    const CliResult invalidFilter = runCli(
        engine,
        workspace,
        {"--graph-traverse",
         pathToUtf8(workspace.path),
         "file:src/main.cpp",
         "outgoing",
         "1",
         "10",
         "10",
         "FILE,,SYMBOL",
         "-"},
        "invalid-filter");
    require(
        invalidFilter.exitCode != 0 &&
            invalidFilter.standardOutput.empty() &&
            invalidFilter.standardError.find("empty values") !=
                std::string::npos,
        "Malformed graph filters were not reported only on stderr");

    const auto benchmarkStart = std::chrono::steady_clock::now();
    const CliResult benchmark = runCli(
        engine,
        workspace,
        {"--graph-traverse",
         pathToUtf8(workspace.path),
         "file:bench/00000.cpp",
         "outgoing",
         "1000",
         "1000",
         "1000",
         "FILE",
         "INCLUDES"},
        "benchmark");
    const auto benchmarkDuration = std::chrono::duration_cast<
        std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - benchmarkStart);
    require(
        benchmark.exitCode == 0 &&
            benchmark.standardError.empty() &&
            benchmark.standardOutput.find("\"truncated\":false") !=
                std::string::npos &&
            benchmark.standardOutput.find("file:bench/00999.cpp") !=
                std::string::npos,
        "Representative graph traversal benchmark did not return the full chain");
    requireJsonLine(benchmark.standardOutput);
    std::cout << "Unified graph CLI 1,000-node chain: "
              << benchmarkDuration.count() << " ms end-to-end\n";
    require(
        readFile(databasePath) == databaseBefore,
        "Unified graph CLI modified the indexed database");
}
}

int main(int argc, char *argv[])
{
    try
    {
        if (argc != 2)
            throw std::runtime_error("Expected the engine executable path");
        testUnifiedGraphCli(argv[1]);
        return 0;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
