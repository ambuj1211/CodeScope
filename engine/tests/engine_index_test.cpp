#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <algorithm>
#include <process.h>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "graph_queries.hpp"
#include <sqlite3.h>
#define NOMINMAX
#include <windows.h>

namespace fs = std::filesystem;

class Database
{
public:
    explicit Database(const fs::path &path)
    {
        const int result = sqlite3_open(path.string().c_str(), &handle);

        if (result != SQLITE_OK)
        {
            const std::string message =
                handle ? sqlite3_errmsg(handle) : "could not allocate database";
            if (handle)
                sqlite3_close(handle);
            throw std::runtime_error("Opening test database failed: " + message);
        }
    }

    ~Database()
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

void executeSql(sqlite3 *db, const char *sql)
{
    char *errorMessage = nullptr;
    const int result =
        sqlite3_exec(db, sql, nullptr, nullptr, &errorMessage);

    if (result != SQLITE_OK)
    {
        const std::string message =
            errorMessage ? errorMessage : sqlite3_errmsg(db);
        sqlite3_free(errorMessage);
        throw std::runtime_error("Preparing test database failed: " + message);
    }
}

class TemporaryWorkspace
{
public:
    TemporaryWorkspace()
    {
        const auto nonce =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() /
               ("codescope-engine-index-test-" + std::to_string(nonce));
        fs::create_directories(path);
    }

    ~TemporaryWorkspace()
    {
        std::error_code error;
        fs::remove_all(path, error);
    }

    fs::path path;
};

long long queryInteger(sqlite3 *db, const char *sql)
{
    sqlite3_stmt *statement = nullptr;
    int result = sqlite3_prepare_v2(db, sql, -1, &statement, nullptr);

    if (result != SQLITE_OK)
        throw std::runtime_error(
            "Preparing test query failed: " + std::string(sqlite3_errmsg(db)));

    result = sqlite3_step(statement);

    if (result != SQLITE_ROW)
    {
        const std::string message = sqlite3_errmsg(db);
        sqlite3_finalize(statement);
        throw std::runtime_error("Executing test query failed: " + message);
    }

    const long long value = sqlite3_column_int64(statement, 0);
    sqlite3_finalize(statement);
    return value;
}

std::string queryText(sqlite3 *db, const char *sql)
{
    sqlite3_stmt *statement = nullptr;
    int result = sqlite3_prepare_v2(db, sql, -1, &statement, nullptr);

    if (result != SQLITE_OK)
        throw std::runtime_error(
            "Preparing test query failed: " + std::string(sqlite3_errmsg(db)));

    result = sqlite3_step(statement);
    if (result != SQLITE_ROW)
    {
        const std::string message = sqlite3_errmsg(db);
        sqlite3_finalize(statement);
        throw std::runtime_error("Executing test query failed: " + message);
    }

    const auto *text =
        reinterpret_cast<const char *>(sqlite3_column_text(statement, 0));
    const std::string value = text ? text : "";
    sqlite3_finalize(statement);
    return value;
}

bool queryHasRows(sqlite3 *db, const char *sql)
{
    sqlite3_stmt *statement = nullptr;
    int result = sqlite3_prepare_v2(db, sql, -1, &statement, nullptr);

    if (result != SQLITE_OK)
        throw std::runtime_error(
            "Preparing test query failed: " + std::string(sqlite3_errmsg(db)));

    result = sqlite3_step(statement);
    if (result != SQLITE_ROW && result != SQLITE_DONE)
    {
        const std::string message = sqlite3_errmsg(db);
        sqlite3_finalize(statement);
        throw std::runtime_error("Executing test query failed: " + message);
    }

    const bool hasRows = result == SQLITE_ROW;
    sqlite3_finalize(statement);
    return hasRows;
}

void runEngine(const fs::path &engine, const fs::path &workspace)
{
    const wchar_t *arguments[] = {
        engine.c_str(),
        workspace.c_str(),
        nullptr};

    if (_wspawnv(_P_WAIT, engine.c_str(), arguments) != 0)
        throw std::runtime_error("CodeScope engine returned a failure status");
}

int runIncremental(
    const fs::path &engine,
    const fs::path &workspace,
    const std::vector<std::wstring> &paths)
{
    const std::wstring command = L"--incremental";
    std::vector<const wchar_t *> arguments = {
        engine.c_str(), command.c_str(), workspace.c_str()};
    for (const std::wstring &path : paths)
        arguments.push_back(path.c_str());
    arguments.push_back(nullptr);
    return static_cast<int>(_wspawnv(_P_WAIT, engine.c_str(), arguments.data()));
}

void expectEngineFailure(
    const fs::path &engine,
    const fs::path &workspace)
{
    const wchar_t *arguments[] = {
        engine.c_str(),
        workspace.c_str(),
        nullptr};

    if (_wspawnv(_P_WAIT, engine.c_str(), arguments) == 0)
        throw std::runtime_error(
            "CodeScope engine unexpectedly accepted an invalid schema");
}

void writeSource(const fs::path &path, const std::string &source)
{
    std::ofstream output(path, std::ios::binary | std::ios::trunc);

    if (!output)
        throw std::runtime_error("Could not write C++ test source");

    output << source;

    if (!output)
        throw std::runtime_error("Failed while writing C++ test source");
}

void createLegacyDatabase(const fs::path &path)
{
    fs::create_directories(path.parent_path());
    Database database(path);
    executeSql(database.get(), R"sql(
        CREATE TABLE projects (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            root_path TEXT NOT NULL UNIQUE,
            project_name TEXT NOT NULL,
            created_at TEXT NOT NULL,
            updated_at TEXT NOT NULL
        );
        CREATE TABLE files (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            project_id INTEGER NOT NULL,
            relative_path TEXT NOT NULL,
            extension TEXT,
            language TEXT NOT NULL,
            file_size INTEGER NOT NULL,
            last_modified INTEGER NOT NULL,
            indexed_at TEXT NOT NULL,
            UNIQUE(project_id, relative_path),
            FOREIGN KEY(project_id) REFERENCES projects(id)
                ON DELETE CASCADE
        );
        CREATE TABLE symbols (
            id TEXT PRIMARY KEY NOT NULL,
            file_id INTEGER NOT NULL,
            kind TEXT NOT NULL,
            name TEXT NOT NULL,
            qualified_name TEXT NOT NULL,
            signature TEXT NOT NULL,
            access TEXT NOT NULL,
            start_line INTEGER NOT NULL,
            start_column INTEGER NOT NULL,
            end_line INTEGER NOT NULL,
            end_column INTEGER NOT NULL,
            FOREIGN KEY(file_id) REFERENCES files(id)
                ON DELETE CASCADE
        );
        CREATE TABLE relationships (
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
        CREATE TABLE analysis_runs (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            project_id INTEGER NOT NULL,
            started_at TEXT NOT NULL,
            completed_at TEXT,
            total_files INTEGER NOT NULL DEFAULT 0,
            status TEXT NOT NULL,
            FOREIGN KEY(project_id) REFERENCES projects(id)
                ON DELETE CASCADE
        );
        INSERT INTO projects
            (id, root_path, project_name, created_at, updated_at)
        VALUES
            (1, 'legacy-preserved-root', 'legacy-preserved',
             '2026-01-01T00:00:00Z', '2026-01-01T00:00:00Z');
        INSERT INTO files
            (id, project_id, relative_path, extension, language,
             file_size, last_modified, indexed_at)
        VALUES
            (1, 1, 'legacy.cpp', '.cpp', 'C++', 10, 1,
             '2026-01-01T00:00:00Z');
        INSERT INTO symbols
            (id, file_id, kind, name, qualified_name, signature, access,
             start_line, start_column, end_line, end_column)
        VALUES
            ('legacy-symbol', 1, 'CLASS', 'Legacy', 'Legacy', '',
             'global', 1, 1, 1, 1);
    )sql");
}

void verifyIncrementalRecovery(const fs::path &engine)
{
    TemporaryWorkspace workspace;
    const fs::path sourceDir = workspace.path / "src";
    fs::create_directories(sourceDir);
    const fs::path a = sourceDir / "a.cpp";
    const fs::path b = sourceDir / "b.cpp";
    const fs::path c = sourceDir / "c.cpp";
    const fs::path d = sourceDir / "d.cpp";
    const fs::path deleted = sourceDir / "deleted.cpp";
    const fs::path databasePath = workspace.path / ".codescope" / "index.db";
    writeSource(a, "int alpha() { return 1; }\n");
    writeSource(b, "int beta() { return 1; }\n");

    if (runIncremental(engine, workspace.path, {L"src\\a.cpp"}) != 0)
        throw std::runtime_error("Fresh incremental fallback failed");
    std::string originalHash;
    {
        Database database(databasePath);
        if (queryInteger(database.get(), "SELECT COUNT(*) FROM files;") != 2 ||
            queryInteger(database.get(), "SELECT COUNT(*) FROM symbols;") != 2 ||
            queryText(database.get(),
                      "SELECT scan_mode FROM analysis_runs ORDER BY id DESC LIMIT 1;") != "full")
            throw std::runtime_error("Fresh incremental request did not establish a full baseline");
        originalHash = queryText(
            database.get(), "SELECT content_hash FROM files WHERE relative_path = 'src/a.cpp';");
    }

    const auto previousTime = fs::last_write_time(a);
    writeSource(a, "int alpha() { return 2; }\n");
    fs::last_write_time(a, previousTime);
    if (runIncremental(engine, workspace.path, {L"SRC\\A.CPP"}) != 0)
        throw std::runtime_error("Incremental changed-file scan failed");
    {
        Database database(databasePath);
        if (queryText(database.get(),
                      "SELECT scan_mode FROM analysis_runs ORDER BY id DESC LIMIT 1;") != "incremental" ||
            queryText(database.get(),
                      "SELECT content_hash FROM files WHERE relative_path = 'src/a.cpp';") == originalHash)
            throw std::runtime_error("Affected path was not hashed with unchanged metadata and different casing");
    }

    writeSource(c, "int gamma() { return 3; }\n");
    if (runIncremental(engine, workspace.path, {L"src/./c.cpp"}) != 0)
        throw std::runtime_error("Incremental new-file scan failed");
    {
        Database database(databasePath);
        if (queryInteger(database.get(),
                         "SELECT COUNT(*) FROM symbols WHERE qualified_name = 'gamma';") != 1)
            throw std::runtime_error("New affected file was not indexed");
    }
    writeSource(deleted, "int removed() { return 0; }\n");
    if (runIncremental(engine, workspace.path, {L"src/deleted.cpp"}) != 0)
        throw std::runtime_error("Incremental delete fixture creation failed");
    fs::remove(deleted);
    if (runIncremental(engine, workspace.path, {L"src/deleted.cpp"}) != 0)
        throw std::runtime_error("Incremental deletion scan failed");
    {
        Database database(databasePath);
        if (queryText(database.get(),
                      "SELECT scan_mode FROM analysis_runs ORDER BY id DESC LIMIT 1;") != "incremental" ||
            queryInteger(database.get(),
                         "SELECT COUNT(*) FROM files WHERE relative_path = 'src/deleted.cpp';") != 0 ||
            queryInteger(database.get(),
                         "SELECT COUNT(*) FROM symbols WHERE qualified_name = 'removed';") != 0)
            throw std::runtime_error("Clean incremental deletion did not remove the indexed file and symbols");
    }

    const auto lastGoodTime = fs::last_write_time(a);
    std::string lastGoodHash;
    {
        Database database(databasePath);
        lastGoodHash = queryText(
            database.get(), "SELECT content_hash FROM files WHERE relative_path = 'src/a.cpp';");
    }
    fs::remove(b);
    writeSource(a, "int broken(");
    if (runIncremental(engine, workspace.path, {L"src/a.cpp", L"src/b.cpp"}) != 0)
        throw std::runtime_error("Incremental warning scan returned a process failure");
    {
        Database database(databasePath);
        if (queryText(database.get(),
                      "SELECT status FROM analysis_runs ORDER BY id DESC LIMIT 1;") != "completed_with_errors" ||
            queryInteger(database.get(),
                         "SELECT COUNT(*) FROM files WHERE relative_path = 'src/b.cpp';") != 1 ||
            queryInteger(database.get(),
                         "SELECT COUNT(*) FROM symbols WHERE qualified_name = 'alpha';") != 1)
            throw std::runtime_error("Warning scan did not preserve the last good deleted or malformed files");
    }

    writeSource(a, "int alpha() { return 3; }\n");
    fs::last_write_time(a, lastGoodTime);
    if (runIncremental(engine, workspace.path, {L"src/a.cpp"}) != 0)
        throw std::runtime_error("Incremental recovery scan failed");
    {
        Database database(databasePath);
        if (queryText(database.get(),
                      "SELECT scan_mode FROM analysis_runs ORDER BY id DESC LIMIT 1;") != "full" ||
            queryInteger(database.get(),
                         "SELECT COUNT(*) FROM files WHERE relative_path = 'src/b.cpp';") != 0 ||
            queryText(database.get(),
                      "SELECT content_hash FROM files WHERE relative_path = 'src/a.cpp';") == lastGoodHash)
            throw std::runtime_error("Recovery did not run a full scan and remove the deleted file");
        executeSql(database.get(), R"sql(
            INSERT INTO analysis_runs(project_id, started_at, status, scan_mode)
            SELECT id, '2026-01-01T00:00:00Z', 'running', 'incremental'
            FROM projects LIMIT 1;
        )sql");
    }
    writeSource(d, "int delta() { return 4; }\n");
    if (runIncremental(engine, workspace.path, {L"src/a.cpp"}) != 0)
        throw std::runtime_error("Interrupted-run recovery failed");
    {
        Database database(databasePath);
        if (queryText(database.get(),
                      "SELECT scan_mode FROM analysis_runs ORDER BY id DESC LIMIT 1;") != "full" ||
            queryInteger(database.get(),
                         "SELECT COUNT(*) FROM symbols WHERE qualified_name = 'delta';") != 1)
            throw std::runtime_error("Interrupted-run recovery did not rebuild the baseline");
    }

    const auto cTime = fs::last_write_time(c);
    std::string cHash;
    {
        Database database(databasePath);
        cHash = queryText(
            database.get(), "SELECT content_hash FROM files WHERE relative_path = 'src/c.cpp';");
    }
    writeSource(c, "int gamma() { return 9; }\n");
    fs::last_write_time(c, cTime);
    runEngine(engine, workspace.path);
    {
        Database database(databasePath);
        if (queryText(database.get(),
                      "SELECT scan_mode FROM analysis_runs ORDER BY id DESC LIMIT 1;") != "unverified")
            throw std::runtime_error("Metadata-only full scan was incorrectly marked verified");
    }
    if (runIncremental(engine, workspace.path, {L"src/a.cpp"}) != 0)
        throw std::runtime_error("Unverified full-scan recovery failed");
    {
        Database database(databasePath);
        if (queryText(database.get(),
                      "SELECT scan_mode FROM analysis_runs ORDER BY id DESC LIMIT 1;") != "full" ||
            queryText(database.get(),
                      "SELECT content_hash FROM files WHERE relative_path = 'src/c.cpp';") == cHash)
            throw std::runtime_error("Unverified full scan did not force a hash-verified baseline");
    }

    long long preservedId;
    {
        Database database(databasePath);
        preservedId = queryInteger(database.get(),
                                   "SELECT id FROM files WHERE relative_path = 'src/c.cpp';");
        executeSql(database.get(), R"sql(
            UPDATE files SET relative_path = 'src' || char(92) || 'c.cpp'
            WHERE relative_path = 'src/c.cpp';
            ALTER TABLE analysis_runs DROP COLUMN scan_mode;
            PRAGMA user_version = 10;
        )sql");
    }
    if (runIncremental(engine, workspace.path, {L"src/a.cpp"}) != 0)
        throw std::runtime_error("Legacy baseline and path migration failed");
    {
        Database database(databasePath);
        if (queryInteger(database.get(), "PRAGMA user_version;") != 11 ||
            queryText(database.get(),
                      "SELECT scan_mode FROM analysis_runs ORDER BY id DESC LIMIT 1;") != "full" ||
            queryInteger(database.get(),
                         "SELECT id FROM files WHERE relative_path = 'src/c.cpp';") != preservedId ||
            queryInteger(database.get(),
                         "SELECT COUNT(*) FROM symbols WHERE qualified_name = 'gamma';") != 1)
            throw std::runtime_error("Legacy migration did not preserve the normalized file and symbols");
    }

    long long runsBefore;
    {
        Database database(databasePath);
        runsBefore = queryInteger(database.get(), "SELECT COUNT(*) FROM analysis_runs;");
    }
    if (runIncremental(engine, workspace.path, {}) == 0 ||
        runIncremental(engine, workspace.path, {L""}) == 0 ||
        runIncremental(engine, workspace.path, {L"../outside.cpp"}) == 0 ||
        runIncremental(engine, workspace.path, {a.wstring()}) == 0 ||
        runIncremental(engine, workspace.path, {L"src"}) == 0)
        throw std::runtime_error("Invalid incremental path was accepted");
    {
        Database database(databasePath);
        if (queryInteger(database.get(), "SELECT COUNT(*) FROM analysis_runs;") != runsBefore)
            throw std::runtime_error("Invalid incremental input modified analysis history");
        executeSql(database.get(), R"sql(
            INSERT INTO files
                (project_id, relative_path, extension, language, file_size,
                 last_modified, indexed_at, content_hash, cpp_parse_hash)
            SELECT project_id, 'SRC' || char(92) || 'C.CPP', extension, language,
                   file_size, last_modified, indexed_at, content_hash, cpp_parse_hash
            FROM files WHERE relative_path = 'src/c.cpp';
        )sql");
    }
    if (runIncremental(engine, workspace.path, {L"src/a.cpp"}) == 0)
        throw std::runtime_error("Conflicting legacy paths were silently accepted");
    {
        Database database(databasePath);
        if (queryInteger(database.get(),
                         "SELECT COUNT(*) FROM files WHERE "
                         "lower(replace(relative_path, char(92), '/')) = 'src/c.cpp';") != 2 ||
            queryInteger(database.get(),
                         "SELECT COUNT(*) FROM symbols WHERE qualified_name = 'gamma';") != 1)
            throw std::runtime_error("Conflicting path normalization did not preserve indexed records");
    }
}

class InterruptedEngine
{
public:
    InterruptedEngine(const fs::path &engine, const fs::path &workspace)
    {
        const std::wstring quotedEngine = L"\"" + engine.wstring() + L"\"";
        const std::wstring quotedWorkspace = L"\"" + workspace.wstring() + L"\"";
        const wchar_t *arguments[] = {
            quotedEngine.c_str(), L"--verify-hashes", quotedWorkspace.c_str(), nullptr};
        const intptr_t result = _wspawnv(_P_NOWAIT, engine.c_str(), arguments);
        if (result == -1)
            throw std::runtime_error("Could not start interruption test engine");
        process = reinterpret_cast<HANDLE>(result);
    }

    ~InterruptedEngine()
    {
        if (process)
        {
            if (WaitForSingleObject(process, 0) == WAIT_TIMEOUT)
            {
                if (!TerminateProcess(process, 99) ||
                    WaitForSingleObject(process, 5000) != WAIT_OBJECT_0)
                    std::cerr << "Could not terminate interruption test engine\n";
            }
            CloseHandle(process);
        }
    }

    void requireRunning() const
    {
        if (WaitForSingleObject(process, 0) != WAIT_TIMEOUT)
            throw std::runtime_error("Interruption test engine exited before it could be stopped");
    }

    void terminate()
    {
        requireRunning();
        if (!TerminateProcess(process, 99))
            throw std::runtime_error("Could not stop interruption test engine");
        if (WaitForSingleObject(process, 5000) != WAIT_OBJECT_0)
            throw std::runtime_error("Interrupted engine did not exit");
        DWORD exitCode = 0;
        if (!GetExitCodeProcess(process, &exitCode) || exitCode != 99)
            throw std::runtime_error("Interrupted engine did not report the expected exit code");
    }

    InterruptedEngine(const InterruptedEngine &) = delete;
    InterruptedEngine &operator=(const InterruptedEngine &) = delete;

private:
    HANDLE process = nullptr;
};

void verifyRealInterruptionRecovery(const fs::path &engine)
{
    TemporaryWorkspace workspace;
    const fs::path sourceDir = workspace.path / "src";
    fs::create_directories(sourceDir);
    const fs::path keep = sourceDir / "keep.cpp";
    const fs::path deleted = sourceDir / "deleted.cpp";
    const fs::path databasePath = workspace.path / ".codescope" / "index.db";
    writeSource(keep, "int beforeKeep() { return 1; }\n");
    writeSource(deleted, "int beforeDelete() { return 2; }\n");
    if (runIncremental(engine, workspace.path, {L"src/keep.cpp"}) != 0)
        throw std::runtime_error("Could not establish interruption test baseline");

    long long baselineRunId;
    {
        Database database(databasePath);
        baselineRunId = queryInteger(database.get(), "SELECT MAX(id) FROM analysis_runs;");
        executeSql(database.get(),
                   "UPDATE projects SET project_name = 'previous name', "
                   "updated_at = '2001-01-01T00:00:00Z';");
    }
    writeSource(keep, "int afterKeep() { return 3; }\n");
    fs::remove(deleted);
    writeSource(sourceDir / "new.cpp", "int newFile() { return 4; }\n");
    for (int i = 0; i < 400; ++i)
        writeSource(sourceDir / ("data" + std::to_string(i) + ".txt"),
                    "Interruption test fixture data.\n");

    {
        InterruptedEngine child(engine, workspace.path);
        Database database(databasePath);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        bool observedRunning = false;
        bool observedWriteLock = false;
        while (std::chrono::steady_clock::now() < deadline)
        {
            child.requireRunning();
            if (queryInteger(database.get(),
                             "SELECT COUNT(*) FROM analysis_runs WHERE status = 'running';") > 0)
            {
                observedRunning = true;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                child.requireRunning();
                char *error = nullptr;
                const int result = sqlite3_exec(database.get(), "BEGIN IMMEDIATE;", nullptr, nullptr, &error);
                const std::string message = error ? error : "";
                sqlite3_free(error);
                if (result == SQLITE_BUSY)
                {
                    observedWriteLock = true;
                    break;
                }
                if (result != SQLITE_OK)
                    throw std::runtime_error("Checking test write lock failed: " + message);
                executeSql(database.get(), "ROLLBACK;");
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        if (!observedRunning || !observedWriteLock)
            throw std::runtime_error("Did not observe a running scan with a database write lock");
        child.terminate();
    }

    {
        Database database(databasePath);
        if (queryText(database.get(), "PRAGMA integrity_check;") != "ok" ||
            queryHasRows(database.get(), "PRAGMA foreign_key_check;") ||
            queryInteger(database.get(), "SELECT MAX(id) FROM analysis_runs;") <= baselineRunId ||
            queryText(database.get(),
                      "SELECT status FROM analysis_runs ORDER BY id DESC LIMIT 1;") != "running" ||
            queryInteger(database.get(), "SELECT COUNT(*) FROM files;") != 2 ||
            queryInteger(database.get(),
                         "SELECT COUNT(*) FROM symbols WHERE qualified_name IN ('beforeKeep', 'beforeDelete');") != 2 ||
            queryInteger(database.get(),
                         "SELECT COUNT(*) FROM symbols WHERE qualified_name IN ('afterKeep', 'newFile');") != 0)
            throw std::runtime_error("Interrupted scan did not preserve the last committed index");
        if (queryText(database.get(), "SELECT updated_at FROM projects LIMIT 1;") != "2001-01-01T00:00:00Z" ||
            queryText(database.get(), "SELECT project_name FROM projects LIMIT 1;") != "previous name")
            throw std::runtime_error("Interrupted scan changed last committed project metadata");
    }

    if (runIncremental(engine, workspace.path, {L"src/keep.cpp"}) != 0)
        throw std::runtime_error("Recovery after actual process interruption failed");
    {
        Database database(databasePath);
        if (queryText(database.get(), "PRAGMA integrity_check;") != "ok" ||
            queryHasRows(database.get(), "PRAGMA foreign_key_check;") ||
            queryText(database.get(),
                      "SELECT status FROM analysis_runs ORDER BY id DESC LIMIT 1;") != "completed_clean" ||
            queryText(database.get(),
                      "SELECT scan_mode FROM analysis_runs ORDER BY id DESC LIMIT 1;") != "full" ||
            queryInteger(database.get(), "SELECT COUNT(*) FROM files;") != 402 ||
            queryInteger(database.get(),
                         "SELECT COUNT(*) FROM symbols WHERE qualified_name IN ('afterKeep', 'newFile');") != 2 ||
            queryInteger(database.get(),
                         "SELECT COUNT(*) FROM symbols WHERE qualified_name IN ('beforeKeep', 'beforeDelete');") != 0 ||
            queryText(database.get(), "SELECT updated_at FROM projects LIMIT 1;") == "2001-01-01T00:00:00Z" ||
            queryText(database.get(), "SELECT project_name FROM projects LIMIT 1;") != workspace.path.filename().string())
            throw std::runtime_error("Interrupted scan did not recover with a clean full baseline");
    }
}

void verifySchemaMigrationFailures(
    const fs::path &engine,
    const fs::path &root)
{
    const fs::path futureWorkspace = root / "future-schema";
    const fs::path futureDatabase =
        futureWorkspace / ".codescope" / "index.db";
    fs::create_directories(futureDatabase.parent_path());
    {
        Database database(futureDatabase);
        executeSql(database.get(), "PRAGMA user_version = 99;");
    }

    expectEngineFailure(engine, futureWorkspace);
    {
        Database database(futureDatabase);
        if (queryInteger(database.get(), "PRAGMA user_version;") != 99 ||
            queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM sqlite_master "
                "WHERE type = 'table' AND name = 'projects';") != 0)
        {
            throw std::runtime_error(
                "Future schema rejection modified the database");
        }
    }

    const fs::path invalidWorkspace = root / "invalid-schema";
    const fs::path invalidDatabase =
        invalidWorkspace / ".codescope" / "index.db";
    fs::create_directories(invalidDatabase.parent_path());
    {
        Database database(invalidDatabase);
        executeSql(database.get(), "PRAGMA user_version = -1;");
    }

    expectEngineFailure(engine, invalidWorkspace);
    {
        Database database(invalidDatabase);
        if (queryInteger(database.get(), "PRAGMA user_version;") != -1 ||
            queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM sqlite_master "
                "WHERE type = 'table' AND name = 'projects';") != 0)
        {
            throw std::runtime_error(
                "Invalid schema rejection modified the database");
        }
    }

    const fs::path failedWorkspace = root / "failed-migration";
    const fs::path failedDatabase =
        failedWorkspace / ".codescope" / "index.db";
    fs::create_directories(failedDatabase.parent_path());
    {
        Database database(failedDatabase);
        executeSql(database.get(), "CREATE TABLE symbols (id TEXT);");
    }

    expectEngineFailure(engine, failedWorkspace);
    {
        Database database(failedDatabase);
        if (queryInteger(database.get(), "PRAGMA user_version;") != 0 ||
            queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM sqlite_master "
                "WHERE type = 'table' AND name = 'projects';") != 0)
        {
            throw std::runtime_error(
                "Failed schema migration was not rolled back atomically");
        }
    }
}

void verifyVersionTwoUpgrade(
    const fs::path &engine,
    const fs::path &root)
{
    const fs::path workspace = root / "version-two-upgrade";
    fs::create_directories(workspace / "src");
    fs::create_directories(workspace / "include");
    writeSource(
        workspace / "src" / "sibling.hpp",
        "namespace lib { struct Base {}; struct Target {}; }\n");
    writeSource(workspace / "include" / "root.hpp", "struct RootHeader {};\n");
    writeSource(
        workspace / "src" / "source.cpp",
        "#include \"sibling.hpp\"\n"
        "#include \"include/root.hpp\"\n"
        "namespace lib { struct Derived : Base {}; }\n"
        "int useTarget() { lib::Target *target = nullptr; (void)target; return 0; }\n"
        "int helper() { return 0; }\n"
        "int main() { return helper(); }\n");

    runEngine(engine, workspace);
    const fs::path databasePath =
        workspace / ".codescope" / "index.db";
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM files "
                "WHERE cpp_parse_hash = content_hash "
                "AND cpp_parse_hash <> '';") != 3)
        {
            throw std::runtime_error(
                "Version-one upgrade fixture was not initially indexed");
        }

        executeSql(database.get(), R"sql(
            DROP TABLE call_sites;
            DROP TABLE inheritance_references;
            DROP TABLE symbol_reference_sites;
            DROP TABLE process_file_accesses;
            DROP TABLE process_launches;
            DROP TABLE build_invocations;
            DROP TABLE build_target_sources;
            DROP TABLE build_targets;
            PRAGMA user_version = 2;
            UPDATE files SET cpp_parse_hash = content_hash
            WHERE language IN ('C++', 'C/C++ Header');
        )sql");
    }

    runEngine(engine, workspace);
    {
        Database database(databasePath);
        if (queryInteger(database.get(), "PRAGMA user_version;") != 11 ||
            queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM sqlite_master "
                "WHERE type = 'table' AND name = 'process_file_accesses';") != 1 ||
            queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE replace(source.relative_path, char(92), '/') "
                "= 'src/source.cpp' "
                "AND replace(target.relative_path, char(92), '/') "
                "= 'src/sibling.hpp';") != 1 ||
            queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE replace(source.relative_path, char(92), '/') "
                "= 'src/source.cpp' "
                "AND replace(target.relative_path, char(92), '/') "
                "= 'include/root.hpp';") != 1 ||
            queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM relationships AS r "
                "JOIN symbols AS derived ON derived.id = r.source_symbol_id "
                "JOIN symbols AS base ON base.id = r.target_symbol_id "
                "WHERE r.kind = 'INHERITS' "
                "AND derived.qualified_name = 'lib::Derived' "
                "AND base.qualified_name = 'lib::Base';") != 1 ||
            queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM relationships AS r "
                "JOIN symbols AS caller ON caller.id = r.source_symbol_id "
                "JOIN symbols AS target ON target.id = r.target_symbol_id "
                "WHERE r.kind = 'REFERENCES' "
                "AND caller.qualified_name = 'useTarget' "
                "AND target.qualified_name = 'lib::Target';") != 1)
        {
            throw std::runtime_error(
                "Version-two migration did not reparse graph references");
        }

        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "WHERE caller.qualified_name = 'main' "
                "AND c.callee_expression = 'helper';") != 1)
        {
            throw std::runtime_error(
                "Version-two migration did not reparse call sites");
        }
    }
}

void verifyDatabase(
    const fs::path &databasePath,
    long long expectedFiles,
    long long expectedSymbols,
    long long expectedRelationships,
    long long expectedDefinitions)
{
    Database database(databasePath);
    sqlite3 *db = database.get();

    if (queryInteger(db, "SELECT COUNT(*) FROM files;") != expectedFiles)
        throw std::runtime_error("Unexpected indexed file count");

    if (queryInteger(db, "SELECT COUNT(*) FROM symbols;") != expectedSymbols)
        throw std::runtime_error("Unexpected persisted symbol count");

    if (queryInteger(
            db,
            "SELECT COUNT(*) FROM relationships "
            "WHERE kind = 'INHERITS';") != expectedRelationships)
    {
        throw std::runtime_error("Unexpected persisted inheritance count");
    }

    if (queryInteger(
            db,
            "SELECT COUNT(*) FROM relationships "
            "WHERE kind = 'DEFINES';") != expectedDefinitions)
    {
        throw std::runtime_error(
            "Unexpected declaration-definition relationship count");
    }

    if (queryInteger(
            db,
            "SELECT COUNT(*) FROM relationships AS r "
            "LEFT JOIN symbols AS s ON s.id = r.source_symbol_id "
            "LEFT JOIN symbols AS t ON t.id = r.target_symbol_id "
            "WHERE s.id IS NULL OR t.id IS NULL;") != 0)
    {
        throw std::runtime_error("Persisted relationship has a missing endpoint");
    }

    if (queryHasRows(db, "PRAGMA foreign_key_check;"))
        throw std::runtime_error("SQLite foreign key check failed");
}

void verifyTypeScriptWorkspaceIndex(
    const fs::path &engine,
    const fs::path &sourceFixture,
    const fs::path &helperFixture,
    const fs::path &languageGuardFixture)
{
    TemporaryWorkspace workspace;
    const fs::path sourcePath = workspace.path / "typescript_sample.ts";
    const fs::path helperPath = workspace.path / "typescript_helper.ts";
    const fs::path languageGuardPath =
        workspace.path / "typescript_language_guard.cpp";
    const fs::path databasePath =
        workspace.path / ".codescope" / "index.db";
    fs::copy_file(sourceFixture, sourcePath);
    fs::copy_file(helperFixture, helperPath);
    fs::copy_file(languageGuardFixture, languageGuardPath);

    runEngine(engine, workspace.path);
    std::string sourceSymbolId;
    long long symbolCount = 0;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM files "
                "WHERE language = 'TypeScript';") != 2 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'typescript_sample.ts' "
                "AND s.kind = 'CLASS' "
                "AND s.qualified_name = 'UserService';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'typescript_helper.ts' "
                "AND s.kind = 'FUNCTION' "
                "AND s.qualified_name = 'loadUser';") != 1)
        {
            throw std::runtime_error(
                "TypeScript symbols were not persisted during workspace indexing");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE source.relative_path = 'typescript_sample.ts' "
                "AND d.kind = 'INCLUDES' "
                "AND d.include_path = './typescript_helper' "
                "AND d.include_style = 'module' "
                "AND target.relative_path = 'typescript_helper.ts';") != 1)
        {
            throw std::runtime_error(
                "TypeScript relative module import did not resolve locally");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'typescript_language_guard.cpp' "
                "AND s.kind = 'CLASS' "
                "AND s.qualified_name = 'DerivedFromTypeScript';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'typescript_helper.ts' "
                "AND s.kind = 'CLASS' "
                "AND s.qualified_name = 'SharedBase';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM relationships AS r "
                "JOIN symbols AS source ON source.id = r.source_symbol_id "
                "JOIN files AS source_file ON source_file.id = source.file_id "
                "JOIN symbols AS target ON target.id = r.target_symbol_id "
                "JOIN files AS target_file ON target_file.id = target.file_id "
                "WHERE r.kind IN ('INHERITS', 'DEFINES') "
                "AND source_file.language <> target_file.language;") != 0)
        {
            throw std::runtime_error(
                "C++ resolvers created cross-language symbol relationships");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE source.relative_path = 'typescript_sample.ts' "
                "AND caller.qualified_name = 'UserService.load' "
                "AND c.callee_expression = 'loadUser';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE source.relative_path = 'typescript_sample.ts' "
                "AND caller.qualified_name = 'loadCurrent' "
                "AND c.callee_expression = 'loadUser';") != 1)
        {
            throw std::runtime_error(
                "TypeScript call sites were not persisted against their callers");
        }

        sourceSymbolId = queryText(
            db,
            "SELECT s.id FROM symbols AS s "
            "JOIN files AS f ON f.id = s.file_id "
            "WHERE f.relative_path = 'typescript_sample.ts' "
            "AND s.qualified_name = 'UserService';");
        symbolCount = queryInteger(db, "SELECT COUNT(*) FROM symbols;");
        if (sourceSymbolId.size() != 16)
            throw std::runtime_error("TypeScript symbol ID has an invalid format");
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "TypeScript workspace index has a foreign-key violation");
    }

    runEngine(engine, workspace.path);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM symbols;") != symbolCount ||
            queryText(
                database.get(),
                "SELECT s.id FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'typescript_sample.ts' "
                "AND s.qualified_name = 'UserService';") != sourceSymbolId)
        {
            throw std::runtime_error(
                "Repeated TypeScript workspace scan changed persisted symbols");
        }
    }
}

void verifyJavaScriptWorkspaceIndex(
    const fs::path &engine,
    const fs::path &sourceFixture,
    const fs::path &helperFixture,
    const fs::path &jsxFixture,
    const fs::path &moduleFixture,
    const fs::path &commonJsFixture)
{
    TemporaryWorkspace workspace;
    const fs::path sourcePath = workspace.path / "javascript_sample.js";
    const fs::path helperPath = workspace.path / "javascript_helper.js";
    const fs::path jsxPath = workspace.path / "javascript_panel.jsx";
    const fs::path modulePath = workspace.path / "javascript_module.mjs";
    const fs::path commonJsPath = workspace.path / "javascript_common.cjs";
    const fs::path databasePath =
        workspace.path / ".codescope" / "index.db";
    fs::copy_file(sourceFixture, sourcePath);
    fs::copy_file(helperFixture, helperPath);
    fs::copy_file(jsxFixture, jsxPath);
    fs::copy_file(moduleFixture, modulePath);
    fs::copy_file(commonJsFixture, commonJsPath);

    runEngine(engine, workspace.path);
    std::string sourceSymbolId;
    long long symbolCount = 0;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM files "
                "WHERE language = 'JavaScript';") != 5 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'javascript_sample.js' "
                "AND s.kind = 'CLASS' "
                "AND s.qualified_name = 'UserService';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'javascript_panel.jsx' "
                "AND s.kind = 'FUNCTION' "
                "AND s.qualified_name = 'Panel';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'javascript_common.cjs' "
                "AND s.kind = 'CLASS' "
                "AND s.qualified_name = 'LegacyService';") != 1)
        {
            throw std::runtime_error(
                "JavaScript/JSX symbols were not persisted during workspace indexing");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE source.relative_path = 'javascript_sample.js' "
                "AND d.kind = 'INCLUDES' "
                "AND d.include_path = './javascript_helper' "
                "AND d.include_style = 'module' "
                "AND target.relative_path = 'javascript_helper.js';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE source.relative_path = 'javascript_module.mjs' "
                "AND target.relative_path = 'javascript_helper.js';") != 1)
        {
            throw std::runtime_error(
                "JavaScript relative module imports did not resolve locally");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE source.relative_path = 'javascript_sample.js' "
                "AND caller.qualified_name = 'UserService.load' "
                "AND c.callee_expression = 'loadUser';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE source.relative_path = 'javascript_sample.js' "
                "AND caller.qualified_name = 'execute' "
                "AND c.callee_expression = 'loadUser';") != 1)
        {
            throw std::runtime_error(
                "JavaScript call sites were not persisted against their callers");
        }

        sourceSymbolId = queryText(
            db,
            "SELECT s.id FROM symbols AS s "
            "JOIN files AS f ON f.id = s.file_id "
            "WHERE f.relative_path = 'javascript_sample.js' "
            "AND s.qualified_name = 'UserService';");
        symbolCount = queryInteger(db, "SELECT COUNT(*) FROM symbols;");
        if (sourceSymbolId.size() != 16)
            throw std::runtime_error(
                "JavaScript symbol ID has an invalid format");
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "JavaScript workspace index has a foreign-key violation");
    }

    runEngine(engine, workspace.path);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM symbols;") != symbolCount ||
            queryText(
                database.get(),
                "SELECT s.id FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'javascript_sample.js' "
                "AND s.qualified_name = 'UserService';") != sourceSymbolId)
        {
            throw std::runtime_error(
                "Repeated JavaScript workspace scan changed persisted symbols");
        }
    }
}

void verifyPythonWorkspaceIndex(
    const fs::path &engine,
    const fs::path &sourceFixture,
    const fs::path &helperFixture,
    const fs::path &packageInitFixture,
    const fs::path &stubFixture)
{
    TemporaryWorkspace workspace;
    const fs::path packagePath = workspace.path / "pkg";
    fs::create_directories(packagePath);
    const fs::path sourcePath = packagePath / "service.py";
    const fs::path helperPath = packagePath / "helper.py";
    const fs::path packageInitPath = packagePath / "__init__.py";
    const fs::path stubPath = packagePath / "api.pyi";
    const fs::path databasePath =
        workspace.path / ".codescope" / "index.db";
    fs::copy_file(sourceFixture, sourcePath);
    fs::copy_file(helperFixture, helperPath);
    fs::copy_file(packageInitFixture, packageInitPath);
    fs::copy_file(stubFixture, stubPath);

    runEngine(engine, workspace.path);
    std::string sourceSymbolId;
    long long symbolCount = 0;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM files "
                "WHERE language = 'Python';") != 4 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = 'pkg/service.py' "
                "AND s.kind = 'CLASS' "
                "AND s.qualified_name = 'AccountService';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = 'pkg/service.py' "
                "AND s.kind = 'FIELD' "
                "AND s.qualified_name = 'AccountService.cache';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = 'pkg/api.pyi' "
                "AND s.kind = 'FUNCTION' "
                "AND s.qualified_name = 'typed_api';") != 1)
        {
            throw std::runtime_error(
                "Python symbols were not persisted during workspace indexing");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = 'pkg/service.py' "
                "AND d.kind = 'INCLUDES' "
                "AND d.include_path = './helper' "
                "AND d.include_style = 'module' "
                "AND replace(target.relative_path, char(92), '/') = 'pkg/helper.py';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = 'pkg/__init__.py' "
                "AND replace(target.relative_path, char(92), '/') = 'pkg/helper.py';") != 1)
        {
            throw std::runtime_error(
                "Python relative imports did not resolve within the workspace");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = 'pkg/service.py' "
                "AND caller.qualified_name = 'AccountService.load' "
                "AND c.callee_expression = 'load_user';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = 'pkg/service.py' "
                "AND caller.qualified_name = 'run' "
                "AND c.callee_expression = 'service.load';") != 1)
        {
            throw std::runtime_error(
                "Python call sites were not persisted against their callers");
        }

        sourceSymbolId = queryText(
            db,
            "SELECT s.id FROM symbols AS s "
            "JOIN files AS f ON f.id = s.file_id "
            "WHERE replace(f.relative_path, char(92), '/') = 'pkg/service.py' "
            "AND s.qualified_name = 'AccountService';");
        symbolCount = queryInteger(db, "SELECT COUNT(*) FROM symbols;");
        if (sourceSymbolId.size() != 16)
            throw std::runtime_error(
                "Python symbol ID has an invalid format");
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "Python workspace index has a foreign-key violation");
    }

    runEngine(engine, workspace.path);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM symbols;") != symbolCount ||
            queryText(
                database.get(),
                "SELECT s.id FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = 'pkg/service.py' "
                "AND s.qualified_name = 'AccountService';") != sourceSymbolId)
        {
            throw std::runtime_error(
                "Repeated Python workspace scan changed persisted symbols");
        }
    }
}

void verifyJavaWorkspaceIndex(
    const fs::path &engine,
    const fs::path &sourceFixture,
    const fs::path &helperFixture)
{
    TemporaryWorkspace workspace;
    const fs::path sourceDirectory =
        workspace.path / "sample" / "service";
    const fs::path helperDirectory =
        workspace.path / "sample" / "model";
    fs::create_directories(sourceDirectory);
    fs::create_directories(helperDirectory);
    const fs::path sourcePath =
        sourceDirectory / "AccountService.java";
    const fs::path helperPath = helperDirectory / "User.java";
    const fs::path databasePath =
        workspace.path / ".codescope" / "index.db";
    fs::copy_file(sourceFixture, sourcePath);
    fs::copy_file(helperFixture, helperPath);

    runEngine(engine, workspace.path);
    std::string sourceSymbolId;
    long long symbolCount = 0;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM files WHERE language = 'Java';") != 2 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'sample/service/AccountService.java' "
                "AND s.kind = 'CLASS' "
                "AND s.qualified_name = 'sample.service.AccountService';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'sample/model/User.java' "
                "AND s.kind = 'CLASS' "
                "AND s.qualified_name = 'sample.model.User';") != 1)
        {
            throw std::runtime_error(
                "Java symbols were not persisted during workspace indexing");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = "
                "'sample/service/AccountService.java' "
                "AND d.kind = 'INCLUDES' "
                "AND d.include_path = 'sample/model/User' "
                "AND d.include_style = 'module' "
                "AND replace(target.relative_path, char(92), '/') = "
                "'sample/model/User.java';") != 1)
        {
            throw std::runtime_error(
                "Java package import did not resolve to an indexed source file");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = "
                "'sample/service/AccountService.java' "
                "AND caller.qualified_name = 'sample.service.AccountService.load' "
                "AND c.callee_expression = 'Utility.load';") != 1)
        {
            throw std::runtime_error(
                "Java method calls were not persisted against their callers");
        }

        sourceSymbolId = queryText(
            db,
            "SELECT s.id FROM symbols AS s "
            "JOIN files AS f ON f.id = s.file_id "
            "WHERE replace(f.relative_path, char(92), '/') = "
            "'sample/service/AccountService.java' "
            "AND s.qualified_name = 'sample.service.AccountService';");
        symbolCount = queryInteger(db, "SELECT COUNT(*) FROM symbols;");
        if (sourceSymbolId.size() != 16)
            throw std::runtime_error("Java symbol ID has an invalid format");
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "Java workspace index has a foreign-key violation");
    }

    runEngine(engine, workspace.path);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM symbols;") != symbolCount ||
            queryText(
                database.get(),
                "SELECT s.id FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'sample/service/AccountService.java' "
                "AND s.qualified_name = 'sample.service.AccountService';") !=
                sourceSymbolId)
        {
            throw std::runtime_error(
                "Repeated Java workspace scan changed persisted symbols");
        }
    }
}

void verifyGoWorkspaceIndex(
    const fs::path &engine,
    const fs::path &sourceFixture,
    const fs::path &helperFixture)
{
    TemporaryWorkspace workspace;
    const fs::path sourceDirectory =
        workspace.path / "pkg" / "service";
    const fs::path helperDirectory =
        workspace.path / "example" / "com" / "app" / "users";
    fs::create_directories(sourceDirectory);
    fs::create_directories(helperDirectory);
    const fs::path sourcePath = sourceDirectory / "account.go";
    const fs::path helperPath = helperDirectory / "user.go";
    const fs::path databasePath =
        workspace.path / ".codescope" / "index.db";
    fs::copy_file(sourceFixture, sourcePath);
    fs::copy_file(helperFixture, helperPath);

    runEngine(engine, workspace.path);
    std::string sourceSymbolId;
    long long symbolCount = 0;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM files WHERE language = 'Go';") != 2 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'pkg/service/account.go' "
                "AND s.kind = 'STRUCT' "
                "AND s.qualified_name = 'service.Account';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'example/com/app/users/user.go' "
                "AND s.kind = 'STRUCT' "
                "AND s.qualified_name = 'users.User';") != 1)
        {
            throw std::runtime_error(
                "Go symbols were not persisted during workspace indexing");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = "
                "'pkg/service/account.go' "
                "AND d.kind = 'INCLUDES' "
                "AND d.include_path = 'example.com/app/users' "
                "AND d.include_style = 'module' "
                "AND replace(target.relative_path, char(92), '/') = "
                "'example/com/app/users/user.go';") != 1)
        {
            throw std::runtime_error(
                "Go package import did not resolve to an indexed source file");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = "
                "'pkg/service/account.go' "
                "AND caller.qualified_name = 'service.Normalize' "
                "AND c.callee_expression = 'LoadValue';") != 1)
        {
            throw std::runtime_error(
                "Go call sites were not persisted against their callers");
        }

        sourceSymbolId = queryText(
            db,
            "SELECT s.id FROM symbols AS s "
            "JOIN files AS f ON f.id = s.file_id "
            "WHERE replace(f.relative_path, char(92), '/') = "
            "'pkg/service/account.go' "
            "AND s.qualified_name = 'service.Account';");
        symbolCount = queryInteger(db, "SELECT COUNT(*) FROM symbols;");
        if (sourceSymbolId.size() != 16)
            throw std::runtime_error("Go symbol ID has an invalid format");
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "Go workspace index has a foreign-key violation");
    }

    runEngine(engine, workspace.path);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM symbols;") != symbolCount ||
            queryText(
                database.get(),
                "SELECT s.id FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'pkg/service/account.go' "
                "AND s.qualified_name = 'service.Account';") !=
                sourceSymbolId)
        {
            throw std::runtime_error(
                "Repeated Go workspace scan changed persisted symbols");
        }
    }
}

void verifyCSharpWorkspaceIndex(
    const fs::path &engine,
    const fs::path &sourceFixture,
    const fs::path &helperFixture)
{
    TemporaryWorkspace workspace;
    const fs::path sourceDirectory =
        workspace.path / "Sample" / "Service";
    const fs::path helperDirectory =
        workspace.path / "Example" / "Models";
    fs::create_directories(sourceDirectory);
    fs::create_directories(helperDirectory);
    const fs::path sourcePath = sourceDirectory / "Account.cs";
    const fs::path helperPath = helperDirectory / "Helper.cs";
    const fs::path databasePath =
        workspace.path / ".codescope" / "index.db";
    fs::copy_file(sourceFixture, sourcePath);
    fs::copy_file(helperFixture, helperPath);

    runEngine(engine, workspace.path);
    std::string sourceSymbolId;
    long long symbolCount = 0;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM files WHERE language = 'C#';") != 2 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'Sample/Service/Account.cs' "
                "AND s.kind = 'CLASS' "
                "AND s.qualified_name = 'Sample.Service.Account';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'Example/Models/Helper.cs' "
                "AND s.kind = 'CLASS' "
                "AND s.qualified_name = 'Example.Models.Helper';") != 1)
        {
            throw std::runtime_error(
                "C# symbols were not persisted during workspace indexing");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = "
                "'Sample/Service/Account.cs' "
                "AND d.kind = 'INCLUDES' "
                "AND d.include_path = 'Example/Models' "
                "AND d.include_style = 'module' "
                "AND replace(target.relative_path, char(92), '/') = "
                "'Example/Models/Helper.cs';") != 1)
        {
            throw std::runtime_error(
                "C# namespace using did not resolve to an indexed source file");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = "
                "'Sample/Service/Account.cs' "
                "AND caller.qualified_name = 'Sample.Service.Account.Load' "
                "AND c.callee_expression = 'Helper.Load';") != 1)
        {
            throw std::runtime_error(
                "C# call sites were not persisted against their callers");
        }

        sourceSymbolId = queryText(
            db,
            "SELECT s.id FROM symbols AS s "
            "JOIN files AS f ON f.id = s.file_id "
            "WHERE replace(f.relative_path, char(92), '/') = "
            "'Sample/Service/Account.cs' "
            "AND s.qualified_name = 'Sample.Service.Account';");
        symbolCount = queryInteger(db, "SELECT COUNT(*) FROM symbols;");
        if (sourceSymbolId.size() != 16)
            throw std::runtime_error("C# symbol ID has an invalid format");
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "C# workspace index has a foreign-key violation");
    }

    runEngine(engine, workspace.path);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM symbols;") != symbolCount ||
            queryText(
                database.get(),
                "SELECT s.id FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'Sample/Service/Account.cs' "
                "AND s.qualified_name = 'Sample.Service.Account';") !=
                sourceSymbolId)
        {
            throw std::runtime_error(
                "Repeated C# workspace scan changed persisted symbols");
        }
    }
}

void verifyRustWorkspaceIndex(
    const fs::path &engine,
    const fs::path &sourceFixture,
    const fs::path &helperFixture)
{
    TemporaryWorkspace workspace;
    const fs::path sourceDirectory =
        workspace.path / "src";
    const fs::path helperDirectory =
        workspace.path / "src" / "models";
    fs::create_directories(sourceDirectory);
    fs::create_directories(helperDirectory);
    const fs::path sourcePath = sourceDirectory / "account.rs";
    const fs::path helperPath = helperDirectory / "mod.rs";
    const fs::path databasePath =
        workspace.path / ".codescope" / "index.db";
    fs::copy_file(sourceFixture, sourcePath);
    fs::copy_file(helperFixture, helperPath);

    runEngine(engine, workspace.path);
    std::string sourceSymbolId;
    long long symbolCount = 0;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM files WHERE language = 'Rust';") != 2 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'src/account.rs' "
                "AND s.kind = 'STRUCT' "
                "AND s.qualified_name = 'Account';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'src/models/mod.rs' "
                "AND s.kind = 'STRUCT' "
                "AND s.qualified_name = 'User';") != 1)
        {
            throw std::runtime_error(
                "Rust symbols were not persisted during workspace indexing");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = "
                "'src/account.rs' "
                "AND d.kind = 'INCLUDES' "
                "AND d.include_path = 'models' "
                "AND d.include_style = 'module' "
                "AND replace(target.relative_path, char(92), '/') = "
                "'src/models/mod.rs';") != 1)
        {
            throw std::runtime_error(
                "Rust mod declaration did not resolve to an indexed source file");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = "
                "'src/account.rs' "
                "AND caller.qualified_name = 'Account.load' "
                "AND c.callee_expression = 'Helper::load';") != 1)
        {
            throw std::runtime_error(
                "Rust call sites were not persisted against their callers");
        }

        sourceSymbolId = queryText(
            db,
            "SELECT s.id FROM symbols AS s "
            "JOIN files AS f ON f.id = s.file_id "
            "WHERE replace(f.relative_path, char(92), '/') = "
            "'src/account.rs' "
            "AND s.qualified_name = 'Account';");
        symbolCount = queryInteger(db, "SELECT COUNT(*) FROM symbols;");
        if (sourceSymbolId.size() != 16)
            throw std::runtime_error("Rust symbol ID has an invalid format");
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "Rust workspace index has a foreign-key violation");
    }

    runEngine(engine, workspace.path);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM symbols;") != symbolCount ||
            queryText(
                database.get(),
                "SELECT s.id FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'src/account.rs' "
                "AND s.qualified_name = 'Account';") !=
                sourceSymbolId)
        {
            throw std::runtime_error(
                "Repeated Rust workspace scan changed persisted symbols");
        }
    }
}

void verifyPhpWorkspaceIndex(
    const fs::path &engine,
    const fs::path &sourceFixture,
    const fs::path &helperFixture)
{
    TemporaryWorkspace workspace;
    const fs::path sourceDirectory =
        workspace.path / "App" / "Service";
    const fs::path helperDirectory =
        workspace.path / "App" / "Models";
    fs::create_directories(sourceDirectory);
    fs::create_directories(helperDirectory);
    const fs::path sourcePath =
        sourceDirectory / "AccountService.php";
    const fs::path helperPath =
        helperDirectory / "User.php";
    const fs::path databasePath =
        workspace.path / ".codescope" / "index.db";
    fs::copy_file(sourceFixture, sourcePath);
    fs::copy_file(helperFixture, helperPath);

    runEngine(engine, workspace.path);
    std::string sourceSymbolId;
    long long symbolCount = 0;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM files WHERE language = 'PHP';") != 2 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'App/Service/AccountService.php' "
                "AND s.kind = 'CLASS' "
                "AND s.qualified_name = 'App\\Service\\AccountService';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'App/Models/User.php' "
                "AND s.kind = 'CLASS' "
                "AND s.qualified_name = 'App\\Models\\User';") != 1)
        {
            throw std::runtime_error(
                "PHP symbols were not persisted during workspace indexing");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = "
                "'App/Service/AccountService.php' "
                "AND d.kind = 'INCLUDES' "
                "AND d.include_path = 'App\\Models\\User' "
                "AND d.include_style = 'module' "
                "AND replace(target.relative_path, char(92), '/') = "
                "'App/Models/User.php';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = "
                "'App/Service/AccountService.php' "
                "AND d.include_path = 'Vendor\\Package\\External' "
                "AND d.target_file_id IS NULL;") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = "
                "'App/Service/AccountService.php' "
                "AND d.include_path = "
                "'App\\Support\\Logger as AuditLogger' "
                "AND d.target_file_id IS NULL;") != 1)
        {
            throw std::runtime_error(
                "PHP workspace imports resolved incorrectly");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE replace(source.relative_path, char(92), '/') = "
                "'App/Service/AccountService.php' "
                "AND caller.qualified_name = "
                "'App\\Service\\AccountService\\load';") < 1)
        {
            throw std::runtime_error(
                "PHP call sites were not persisted against their callers");
        }

        sourceSymbolId = queryText(
            db,
            "SELECT s.id FROM symbols AS s "
            "JOIN files AS f ON f.id = s.file_id "
            "WHERE replace(f.relative_path, char(92), '/') = "
            "'App/Service/AccountService.php' "
            "AND s.qualified_name = "
            "'App\\Service\\AccountService';");
        symbolCount = queryInteger(db, "SELECT COUNT(*) FROM symbols;");
        if (sourceSymbolId.size() != 16)
            throw std::runtime_error("PHP symbol ID has an invalid format");
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "PHP workspace index has a foreign-key violation");
    }

    runEngine(engine, workspace.path);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM symbols;") != symbolCount ||
            queryText(
                database.get(),
                "SELECT s.id FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'App/Service/AccountService.php' "
                "AND s.qualified_name = "
                "'App\\Service\\AccountService';") != sourceSymbolId)
        {
            throw std::runtime_error(
                "Repeated PHP workspace scan changed persisted symbols");
        }
    }
}

void verifyPerlWorkspaceIndex(
    const fs::path &engine,
    const fs::path &sourceFixture,
    const fs::path &helperFixture)
{
    TemporaryWorkspace workspace;
    const fs::path helperDirectory =
        workspace.path / "Store" / "Model";
    fs::create_directories(helperDirectory);
    const fs::path sourcePath = workspace.path / "service.pl";
    const fs::path helperPath =
        helperDirectory / "Item.pm";
    const fs::path databasePath =
        workspace.path / ".codescope" / "index.db";
    fs::copy_file(sourceFixture, sourcePath);
    fs::copy_file(helperFixture, helperPath);

    runEngine(engine, workspace.path);
    std::string sourceSymbolId;
    long long symbolCount = 0;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM files WHERE language = 'Perl';") != 2 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'service.pl' "
                "AND s.kind = 'PACKAGE' "
                "AND s.qualified_name = 'Store::Service';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE replace(f.relative_path, char(92), '/') = "
                "'Store/Model/Item.pm' "
                "AND s.kind = 'PACKAGE' "
                "AND s.qualified_name = 'Store::Model::Item';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'service.pl' "
                "AND s.kind = 'FUNCTION' "
                "AND s.qualified_name = 'Store::Service::fetch_item';") != 1)
        {
            throw std::runtime_error(
                "Perl symbols were not persisted during workspace indexing");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE source.relative_path = 'service.pl' "
                "AND d.kind = 'INCLUDES' "
                "AND d.include_path = 'Store::Model::Item' "
                "AND d.include_style = 'module' "
                "AND replace(target.relative_path, char(92), '/') = "
                "'Store/Model/Item.pm';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE source.relative_path = 'service.pl' "
                "AND d.include_path = 'Store/Model/Item.pm' "
                "AND d.include_style = 'quoted' "
                "AND replace(target.relative_path, char(92), '/') = "
                "'Store/Model/Item.pm';") != 1)
        {
            throw std::runtime_error(
                "Perl local module or require dependency did not resolve");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "WHERE source.relative_path = 'service.pl' "
                "AND d.include_path = '../outside.pm' "
                "AND d.include_style = 'quoted' "
                "AND d.target_file_id IS NULL;") != 1)
        {
            throw std::runtime_error(
                "Perl require path outside the workspace was resolved");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE source.relative_path = 'service.pl' "
                "AND caller.qualified_name = "
                "'Store::Service::fetch_item';") < 3)
        {
            throw std::runtime_error(
                "Perl call sites were not persisted against their callers");
        }

        sourceSymbolId = queryText(
            db,
            "SELECT s.id FROM symbols AS s "
            "JOIN files AS f ON f.id = s.file_id "
            "WHERE f.relative_path = 'service.pl' "
            "AND s.qualified_name = 'Store::Service';");
        symbolCount = queryInteger(db, "SELECT COUNT(*) FROM symbols;");
        if (sourceSymbolId.size() != 16)
            throw std::runtime_error("Perl symbol ID has an invalid format");
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "Perl workspace index has a foreign-key violation");
    }

    runEngine(engine, workspace.path);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM symbols;") != symbolCount ||
            queryText(
                database.get(),
                "SELECT s.id FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'service.pl' "
                "AND s.qualified_name = 'Store::Service';") != sourceSymbolId)
        {
            throw std::runtime_error(
                "Repeated Perl workspace scan changed persisted symbols");
        }
    }
}

void verifyRubyWorkspaceIndex(
    const fs::path &engine,
    const fs::path &sourceFixture,
    const fs::path &helperFixture)
{
    TemporaryWorkspace workspace;
    const fs::path sourcePath = workspace.path / "service.rb";
    const fs::path helperPath = workspace.path / "ruby_helper.rb";
    const fs::path databasePath =
        workspace.path / ".codescope" / "index.db";
    fs::copy_file(sourceFixture, sourcePath);
    fs::copy_file(helperFixture, helperPath);

    runEngine(engine, workspace.path);
    std::string sourceSymbolId;
    long long symbolCount = 0;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM files WHERE language = 'Ruby';") != 2 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'service.rb' "
                "AND s.kind = 'CLASS' "
                "AND s.qualified_name = 'Store::Service';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'service.rb' "
                "AND s.kind = 'FUNCTION' "
                "AND s.qualified_name = 'Store::Service::fetch';") != 0 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'service.rb' "
                "AND s.kind = 'METHOD' "
                "AND s.qualified_name = 'Store::Service::fetch';") != 1)
        {
            throw std::runtime_error(
                "Ruby symbols were not persisted during workspace indexing");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE source.relative_path = 'service.rb' "
                "AND d.include_path = 'ruby_helper' "
                "AND d.include_style = 'relative' "
                "AND target.relative_path = 'ruby_helper.rb';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE source.relative_path = 'service.rb' "
                "AND d.include_path = 'ruby_helper' "
                "AND d.include_style = 'quoted' "
                "AND target.relative_path = 'ruby_helper.rb';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "WHERE source.relative_path = 'service.rb' "
                "AND d.include_path = '../outside' "
                "AND d.include_style = 'relative' "
                "AND d.target_file_id IS NULL;") != 1)
        {
            throw std::runtime_error(
                "Ruby require resolution did not respect local path semantics");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE source.relative_path = 'service.rb' "
                "AND caller.qualified_name = 'Store::Service::fetch';") < 2)
        {
            throw std::runtime_error(
                "Ruby call sites were not persisted against their methods");
        }

        sourceSymbolId = queryText(
            db,
            "SELECT s.id FROM symbols AS s "
            "JOIN files AS f ON f.id = s.file_id "
            "WHERE f.relative_path = 'service.rb' "
            "AND s.qualified_name = 'Store::Service';");
        symbolCount = queryInteger(db, "SELECT COUNT(*) FROM symbols;");
        if (sourceSymbolId.size() != 16)
            throw std::runtime_error("Ruby symbol ID has an invalid format");
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "Ruby workspace index has a foreign-key violation");
    }

    runEngine(engine, workspace.path);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM symbols;") != symbolCount ||
            queryText(
                database.get(),
                "SELECT s.id FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'service.rb' "
                "AND s.qualified_name = 'Store::Service';") != sourceSymbolId)
        {
            throw std::runtime_error(
                "Repeated Ruby workspace scan changed persisted symbols");
        }
    }
}

void verifyShellWorkspaceIndex(
    const fs::path &engine,
    const fs::path &sourceFixture,
    const fs::path &helperFixture)
{
    TemporaryWorkspace workspace;
    const fs::path sourcePath = workspace.path / "service.sh";
    const fs::path helperPath = workspace.path / "shell_helper.sh";
    const fs::path databasePath =
        workspace.path / ".codescope" / "index.db";
    fs::copy_file(sourceFixture, sourcePath);
    fs::copy_file(helperFixture, helperPath);

    runEngine(engine, workspace.path);
    std::string sourceSymbolId;
    long long symbolCount = 0;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM files WHERE language = 'Shell';") != 2 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'service.sh' "
                "AND s.kind = 'FUNCTION' AND s.qualified_name = 'greet';") != 1)
        {
            throw std::runtime_error(
                "Shell symbols were not persisted during workspace indexing");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE source.relative_path = 'service.sh' "
                "AND d.include_path = './shell_helper' "
                "AND d.include_style = 'relative' "
                "AND target.relative_path = 'shell_helper.sh';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "WHERE source.relative_path = 'service.sh' "
                "AND d.include_path = '../outside.sh' "
                "AND d.include_style = 'relative' "
                "AND d.target_file_id IS NULL;") != 1)
        {
            throw std::runtime_error(
                "Shell source resolution escaped or missed local files");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE source.relative_path = 'service.sh' "
                "AND caller.qualified_name = 'greet';") < 1)
        {
            throw std::runtime_error(
                "Shell call sites were not persisted against their functions");
        }

        sourceSymbolId = queryText(
            db,
            "SELECT s.id FROM symbols AS s "
            "JOIN files AS f ON f.id = s.file_id "
            "WHERE f.relative_path = 'service.sh' "
            "AND s.qualified_name = 'greet';");
        symbolCount = queryInteger(db, "SELECT COUNT(*) FROM symbols;");
        if (sourceSymbolId.size() != 16)
            throw std::runtime_error("Shell symbol ID has an invalid format");
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "Shell workspace index has a foreign-key violation");
    }

    runEngine(engine, workspace.path);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM symbols;") != symbolCount ||
            queryText(
                database.get(),
                "SELECT s.id FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'service.sh' "
                "AND s.qualified_name = 'greet';") != sourceSymbolId)
        {
            throw std::runtime_error(
                "Repeated Shell workspace scan changed persisted symbols");
        }
    }
}

void verifyPowerShellWorkspaceIndex(
    const fs::path &engine,
    const fs::path &sourceFixture,
    const fs::path &helperFixture)
{
    TemporaryWorkspace workspace;
    const fs::path sourcePath = workspace.path / "service.ps1";
    const fs::path helperPath = workspace.path / "powershell_helper.psm1";
    const fs::path manifestPath = workspace.path / "manifest.psd1";
    const fs::path databasePath =
        workspace.path / ".codescope" / "index.db";
    fs::copy_file(sourceFixture, sourcePath);
    fs::copy_file(helperFixture, helperPath);
    writeSource(
        manifestPath,
        "@{ RootModule = 'powershell_helper.psm1' }\n");

    runEngine(engine, workspace.path);
    std::string sourceSymbolId;
    long long symbolCount = 0;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM files WHERE language = 'PowerShell';") != 3 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'service.ps1' "
                "AND s.kind = 'FUNCTION' "
                "AND s.qualified_name = 'Get-Greeting';") != 1)
        {
            throw std::runtime_error(
                "PowerShell files or symbols were not indexed");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "JOIN files AS target ON target.id = d.target_file_id "
                "WHERE source.relative_path = 'service.ps1' "
                "AND d.include_path = './powershell_helper' "
                "AND d.include_style = 'relative' "
                "AND target.relative_path = 'powershell_helper.psm1';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "WHERE source.relative_path = 'service.ps1' "
                "AND d.include_path = '../outside.psm1' "
                "AND d.include_style = 'relative' "
                "AND d.target_file_id IS NULL;") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM file_dependencies AS d "
                "JOIN files AS source ON source.id = d.source_file_id "
                "WHERE source.relative_path = 'service.ps1' "
                "AND d.include_path LIKE '%Dynamic.psm1%';") != 0)
        {
            throw std::runtime_error(
                "PowerShell module resolution did not remain static and bounded");
        }

        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM call_sites AS c "
                "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                "JOIN files AS source ON source.id = c.source_file_id "
                "WHERE source.relative_path = 'service.ps1' "
                "AND caller.qualified_name = 'Get-Greeting';") < 1)
        {
            throw std::runtime_error(
                "PowerShell call sites were not persisted against functions");
        }

        sourceSymbolId = queryText(
            db,
            "SELECT s.id FROM symbols AS s "
            "JOIN files AS f ON f.id = s.file_id "
            "WHERE f.relative_path = 'service.ps1' "
            "AND s.qualified_name = 'Get-Greeting';");
        symbolCount = queryInteger(db, "SELECT COUNT(*) FROM symbols;");
        if (sourceSymbolId.size() != 16)
            throw std::runtime_error(
                "PowerShell symbol ID has an invalid format");
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "PowerShell workspace index has a foreign-key violation");
    }

    runEngine(engine, workspace.path);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM symbols;") != symbolCount ||
            queryText(
                database.get(),
                "SELECT s.id FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'service.ps1' "
                "AND s.qualified_name = 'Get-Greeting';") != sourceSymbolId)
        {
            throw std::runtime_error(
                "Repeated PowerShell scan changed persisted symbols");
        }
    }
}

void verifyCMakeTargetWorkspaceIndex(
    const fs::path &engine,
    const fs::path &root)
{
    const fs::path workspace = root / "cmake-target-workspace";
    fs::create_directories(workspace / "src");
    writeSource(
        workspace / "CMakeLists.txt",
        "project(sample)\n"
        "add_executable(app src/main.cpp)\n");
    writeSource(
        workspace / "src" / "CMakeLists.txt",
        "add_library(core STATIC core.cpp ../../outside.cpp ${GENERATED})\n");
    writeSource(workspace / "src" / "main.cpp", "int main() { return 0; }\n");
    writeSource(workspace / "src" / "core.cpp", "int core() { return 1; }\n");

    const fs::path databasePath =
        workspace / ".codescope" / "index.db";
    runEngine(engine, workspace);

    std::string appId;
    std::string coreId;
    std::string appSourceId;
    std::string coreSourceId;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM build_targets;") != 2 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM build_target_sources;") != 2 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM build_target_sources "
                "WHERE source_path = '../outside.cpp';") != 0 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM build_target_sources "
                "WHERE source_file_id IS NOT NULL;") != 2)
        {
            throw std::runtime_error(
                "CMake target inventory or workspace path bounds are incorrect");
        }

        appId = queryText(
            db,
            "SELECT id FROM build_targets WHERE name = 'app';");
        coreId = queryText(
            db,
            "SELECT id FROM build_targets WHERE name = 'core';");
        appSourceId = queryText(
            db,
            "SELECT s.id FROM build_target_sources AS s "
            "JOIN build_targets AS t ON t.id = s.build_target_id "
            "WHERE t.name = 'app';");
        coreSourceId = queryText(
            db,
            "SELECT s.id FROM build_target_sources AS s "
            "JOIN build_targets AS t ON t.id = s.build_target_id "
            "WHERE t.name = 'core';");
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM build_target_sources AS s "
                "JOIN files AS f ON f.id = s.source_file_id "
                "WHERE s.source_path = replace(f.relative_path, char(92), '/') "
                "AND s.source_path IN ('src/main.cpp', 'src/core.cpp');") != 2)
        {
            throw std::runtime_error(
                "CMake sources were not linked to the matching indexed files");
        }
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "CMake target index contains a foreign-key violation");
    }

    writeSource(
        workspace / "CMakeLists.txt",
        "# shifted line numbers must not change target identity\n"
        "project(sample)\n"
        "add_executable(app src/main.cpp)\n");
    runEngine(engine, workspace);
    {
        Database database(databasePath);
        if (queryText(
                database.get(),
                "SELECT id FROM build_targets WHERE name = 'app';") != appId ||
            queryText(
                database.get(),
                "SELECT id FROM build_targets WHERE name = 'core';") != coreId ||
            queryText(
                database.get(),
                "SELECT s.id FROM build_target_sources AS s "
                "JOIN build_targets AS t ON t.id = s.build_target_id "
                "WHERE t.name = 'app';") != appSourceId ||
            queryText(
                database.get(),
                "SELECT s.id FROM build_target_sources AS s "
                "JOIN build_targets AS t ON t.id = s.build_target_id "
                "WHERE t.name = 'core';") != coreSourceId ||
            queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM build_target_sources;") != 2)
        {
            throw std::runtime_error(
                "CMake target identity changed after a line shift or rescan");
        }
    }

    writeSource(
        workspace / "src" / "CMakeLists.txt",
        "add_library(core STATIC \"unterminated.cpp\n");
    runEngine(engine, workspace);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM build_targets;") != 2 ||
            queryText(
                database.get(),
                "SELECT id FROM build_targets WHERE name = 'core';") != coreId)
        {
            throw std::runtime_error(
                "Invalid CMake syntax replaced the last good target index");
        }
    }

    fs::remove(workspace / "src" / "CMakeLists.txt");
    runEngine(engine, workspace);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM build_targets;") != 1 ||
            queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM build_target_sources;") != 1)
        {
            throw std::runtime_error(
                "Removing a CMake configuration left stale target records");
        }
    }
}

void verifyBuildInvocationWorkspaceIndex(
    const fs::path &engine,
    const fs::path &root)
{
    const fs::path workspace = root / "build-invocation-workspace";
    fs::create_directories(workspace / "scripts");
    writeSource(
        workspace / "scripts" / "build.sh",
        "#!/bin/sh\n"
        "# cmake --build ignored\n"
        "cmake --build \"build output\" --target app --config Debug\n"
        "make -C build lib\n"
        "ninja -C build all\n"
        "cmake --build $BUILD_DIR --target dynamic\n"
        "g++ main.cpp -o app\n"
        "g++ main.cpp -o ../outside\n");
    writeSource(
        workspace / "scripts" / "build.ps1",
        "cmake.exe --build build --target app\n"
        "& cmake --build build\n"
        "cl /Fe app.exe main.cpp\n");
    writeSource(
        workspace / "Makefile",
        "all:\n"
        "\t@cmake --build build --target app\n"
        "\tninja -C build app\n"
        "\tg++ main.cpp -o bin/tool\n"
        "\tg++ main.cpp -o ../../outside\n"
        "cmake --build ignored\n");

    const fs::path databasePath =
        workspace / ".codescope" / "index.db";
    runEngine(engine, workspace);

    std::string shellCmakeId;
    std::string shellCompilerId;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM build_invocations;") != 9 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM build_invocations "
                "WHERE tool = 'cmake' AND build_directory = 'build output' "
                "AND target = 'app' AND configuration = 'Debug';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM build_invocations "
                "WHERE tool = 'make' AND build_directory = 'build' "
                "AND target = 'lib';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM build_invocations "
                "WHERE tool = 'ninja' AND build_directory = 'build';") != 2)
        {
            throw std::runtime_error(
                "Static build-tool invocation inventory was incorrect");
        }
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM build_invocations "
                "WHERE output_path IN ('app', 'app.exe', 'bin/tool');") != 3 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM build_invocations "
                "WHERE output_path LIKE '%outside%';") != 0)
        {
            throw std::runtime_error(
                "Compiler output inventory included invalid paths or missed outputs");
        }

        shellCmakeId = queryText(
            db,
            "SELECT i.id FROM build_invocations AS i "
            "JOIN files AS f ON f.id = i.source_file_id "
            "WHERE replace(f.relative_path, char(92), '/') = 'scripts/build.sh' "
            "AND i.tool = 'cmake' AND i.target = 'app';");
        shellCompilerId = queryText(
            db,
            "SELECT i.id FROM build_invocations AS i "
            "JOIN files AS f ON f.id = i.source_file_id "
            "WHERE replace(f.relative_path, char(92), '/') = 'scripts/build.sh' "
            "AND i.tool = 'g++' AND i.output_path = 'app';");
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "Build invocation index contains a foreign-key violation");
    }

    writeSource(
        workspace / "scripts" / "build.sh",
        "# inserted line must not change invocation identity\n"
        "#!/bin/sh\n"
        "# cmake --build ignored\n"
        "cmake --build \"build output\" --target app --config Debug\n"
        "make -C build lib\n"
        "ninja -C build all\n"
        "cmake --build $BUILD_DIR --target dynamic\n"
        "g++ main.cpp -o app\n"
        "g++ main.cpp -o ../outside\n");
    runEngine(engine, workspace);
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryText(
                db,
                "SELECT i.id FROM build_invocations AS i "
                "JOIN files AS f ON f.id = i.source_file_id "
                "WHERE replace(f.relative_path, char(92), '/') = 'scripts/build.sh' "
                "AND i.tool = 'cmake' AND i.target = 'app';") !=
                shellCmakeId ||
            queryText(
                db,
                "SELECT i.id FROM build_invocations AS i "
                "JOIN files AS f ON f.id = i.source_file_id "
                "WHERE replace(f.relative_path, char(92), '/') = 'scripts/build.sh' "
                "AND i.tool = 'g++' AND i.output_path = 'app';") !=
                shellCompilerId ||
            queryInteger(
                db,
                "SELECT source_line FROM build_invocations AS i "
                "JOIN files AS f ON f.id = i.source_file_id "
                "WHERE replace(f.relative_path, char(92), '/') = 'scripts/build.sh' "
                "AND i.tool = 'cmake' AND i.target = 'app';") != 4 ||
            queryInteger(
                db,
                "SELECT source_line FROM build_invocations AS i "
                "JOIN files AS f ON f.id = i.source_file_id "
                "WHERE replace(f.relative_path, char(92), '/') = 'scripts/build.sh' "
                "AND i.tool = 'g++' AND i.output_path = 'app';") != 8 ||
            queryInteger(db, "SELECT COUNT(*) FROM build_invocations;") != 9)
        {
            throw std::runtime_error(
                "Build invocation identity changed after a line shift or rescan");
        }
    }

    fs::remove(workspace / "scripts" / "build.ps1");
    runEngine(engine, workspace);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM build_invocations;") != 7)
        {
            throw std::runtime_error(
                "Removing a build script left stale invocation records");
        }
    }

    writeSource(
        workspace / "Makefile",
        "all:\n"
        "\t@cmake --build build --target app\n");
    runEngine(engine, workspace);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM build_invocations;") != 5)
        {
            throw std::runtime_error(
                "Changing a Makefile left stale invocation records");
        }
    }
}

void verifyCMakeArtifactAssociationWorkspaceIndex(
    const fs::path &engine,
    const fs::path &root)
{
    const fs::path workspace = root / "cmake-artifact-workspace";
    fs::create_directories(workspace / "bin");
    const std::string binDirectory =
        (workspace / "bin").generic_string();
    const std::string outsideDirectory =
        (root / "cmake-artifact-outside").generic_string();

    const std::string cmakeSource =
        "add_executable(tool)\n"
        "set_target_properties(tool PROPERTIES\n"
        "  RUNTIME_OUTPUT_DIRECTORY \"$<1:" + binDirectory + ">\"\n"
        "  OUTPUT_NAME \"tool\"\n"
        "  PREFIX \"\"\n"
        "  SUFFIX \".exe\")\n"
        "add_executable(dynamic)\n"
        "set_target_properties(dynamic PROPERTIES\n"
        "  RUNTIME_OUTPUT_DIRECTORY \"" + binDirectory + "\"\n"
        "  OUTPUT_NAME ${DYNAMIC_NAME}\n"
        "  PREFIX \"\"\n"
        "  SUFFIX \".exe\")\n"
        "add_executable(conditional)\n"
        "if(WIN32)\n"
        "  set_target_properties(conditional PROPERTIES\n"
        "    RUNTIME_OUTPUT_DIRECTORY \"" + binDirectory + "\"\n"
        "    OUTPUT_NAME \"conditional\"\n"
        "    PREFIX \"\"\n"
        "    SUFFIX \".exe\")\n"
        "endif()\n"
        "add_executable(shared_a)\n"
        "set_target_properties(shared_a PROPERTIES\n"
        "  RUNTIME_OUTPUT_DIRECTORY \"" + binDirectory + "\"\n"
        "  OUTPUT_NAME \"shared\"\n"
        "  PREFIX \"\"\n"
        "  SUFFIX \".exe\")\n"
        "add_executable(shared_b)\n"
        "set_target_properties(shared_b PROPERTIES\n"
        "  RUNTIME_OUTPUT_DIRECTORY \"" + binDirectory + "\"\n"
        "  OUTPUT_NAME \"shared\"\n"
        "  PREFIX \"\"\n"
        "  SUFFIX \".exe\")\n"
        "add_executable(outside)\n"
        "set_target_properties(outside PROPERTIES\n"
        "  RUNTIME_OUTPUT_DIRECTORY \"$<1:" + outsideDirectory + ">\"\n"
        "  OUTPUT_NAME \"outside\"\n"
        "  PREFIX \"\"\n"
        "  SUFFIX \".exe\")\n";
    writeSource(workspace / "CMakeLists.txt", cmakeSource);
    writeSource(
        workspace / "build.sh",
        "g++ main.cpp -o bin/tool.exe\n"
        "g++ main.cpp -o bin/dynamic.exe\n"
        "g++ main.cpp -o bin/conditional.exe\n"
        "g++ main.cpp -o bin/shared.exe\n"
        "g++ main.cpp -o bin/unmatched.exe\n");

    const fs::path databasePath =
        workspace / ".codescope" / "index.db";
    runEngine(engine, workspace);

    std::string toolTargetId;
    std::string toolInvocationId;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        if (queryInteger(
                db,
                "SELECT COUNT(*) FROM build_targets "
                "WHERE name = 'tool' AND artifact_path = 'bin/tool.exe';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM build_invocations AS i "
                "JOIN build_targets AS t ON t.id = i.build_target_id "
                "WHERE i.tool = 'g++' AND i.output_path = 'bin/tool.exe' "
                "AND t.name = 'tool';") != 1 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM build_targets "
                "WHERE name IN ('dynamic', 'conditional', 'outside') "
                "AND artifact_path <> '';") != 0 ||
            queryInteger(
                db,
                "SELECT COUNT(*) FROM build_invocations "
                "WHERE output_path IN "
                "('bin/dynamic.exe', 'bin/conditional.exe', "
                "'bin/shared.exe') AND build_target_id IS NOT NULL;") != 0 ||
            queryHasRows(db, "PRAGMA foreign_key_check;"))
        {
            throw std::runtime_error(
                "CMake artifact association was not conservative or workspace-bounded");
        }

        toolTargetId = queryText(
            db,
            "SELECT id FROM build_targets WHERE name = 'tool';");
        toolInvocationId = queryText(
            db,
            "SELECT id FROM build_invocations "
            "WHERE tool = 'g++' AND output_path = 'bin/tool.exe';");
    }

    writeSource(
        workspace / "CMakeLists.txt",
        "# line shifts do not change target identity\n" + cmakeSource);
    writeSource(
        workspace / "build.sh",
        "# line shifts do not change invocation identity\n"
        "g++ main.cpp -o bin/tool.exe\n"
        "g++ main.cpp -o bin/dynamic.exe\n"
        "g++ main.cpp -o bin/conditional.exe\n"
        "g++ main.cpp -o bin/shared.exe\n"
        "g++ main.cpp -o bin/unmatched.exe\n");
    runEngine(engine, workspace);
    {
        Database database(databasePath);
        if (queryText(
                database.get(),
                "SELECT id FROM build_targets WHERE name = 'tool';") !=
                toolTargetId ||
            queryText(
                database.get(),
                "SELECT id FROM build_invocations "
                "WHERE tool = 'g++' AND output_path = 'bin/tool.exe';") !=
                toolInvocationId ||
            queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM build_invocations AS i "
                "JOIN build_targets AS t ON t.id = i.build_target_id "
                "WHERE t.name = 'tool';") != 1)
        {
            throw std::runtime_error(
                "CMake artifact IDs or associations changed after line shifts");
        }
    }

    fs::remove(workspace / "build.sh");
    runEngine(engine, workspace);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM build_invocations;") != 0 ||
            queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM build_targets "
                "WHERE name = 'tool' AND artifact_path = 'bin/tool.exe';") != 1)
        {
            throw std::runtime_error(
                "Removing compiler output declarations left stale artifact associations");
        }
    }
}

void verifyProcessLaunchWorkspaceIndex(
    const fs::path &engine,
    const fs::path &root)
{
    const fs::path workspace = root / "process-launch-workspace";
    fs::create_directories(workspace / "bin");
    fs::create_directories(workspace / "data");
    const std::string binDirectory =
        (workspace / "bin").generic_string();
    const std::string toolPath =
        (workspace / "bin" / "tool.exe").generic_string();
    const std::string duplicatePath =
        (workspace / "bin" / "duplicate.exe").generic_string();
    const std::string inputPath =
        (workspace / "data" / "input.txt").generic_string();
    const std::string outputPath =
        (workspace / "data" / "output.json").generic_string();
    const std::string errorPath =
        (workspace / "data" / "errors.log").generic_string();
    const std::string operandOutputPath =
        (workspace / "data" / "operand-output.json").generic_string();
    const std::string powershellOutputPath =
        (workspace / "data" / "powershell-output.txt").generic_string();
    const std::string powershellErrorPath =
        (workspace / "data" / "powershell-errors.txt").generic_string();
    const std::string outsidePath =
        (root / "outside-process-output.txt").generic_string();
    const std::string cmakeSource =
        "add_executable(tool)\n"
        "set_target_properties(tool PROPERTIES\n"
        "  RUNTIME_OUTPUT_DIRECTORY \"$<1:" + binDirectory + ">\"\n"
        "  OUTPUT_NAME \"tool\" PREFIX \"\" SUFFIX \".exe\")\n"
        "add_executable(duplicate_a)\n"
        "set_target_properties(duplicate_a PROPERTIES\n"
        "  RUNTIME_OUTPUT_DIRECTORY \"$<1:" + binDirectory + ">\"\n"
        "  OUTPUT_NAME \"duplicate\" PREFIX \"\" SUFFIX \".exe\")\n"
        "add_executable(duplicate_b)\n"
        "set_target_properties(duplicate_b PROPERTIES\n"
        "  RUNTIME_OUTPUT_DIRECTORY \"$<1:" + binDirectory + ">\"\n"
        "  OUTPUT_NAME \"duplicate\" PREFIX \"\" SUFFIX \".exe\")\n";
    writeSource(workspace / "CMakeLists.txt", cmakeSource);
    writeSource(workspace / "data" / "input.txt", "input");
    writeSource(workspace / "data" / "errors.log", "previous output");
    writeSource(
        workspace / "launch.sh",
        "\"" + toolPath + "\" --mode fast \"two words\" < \"" +
            inputPath + "\" > \"" + outputPath + "\" 2>> \"" +
            errorPath + "\" # static\n"
        "\"" + toolPath + "\" --mode fast \"two words\" < \"" +
            inputPath + "\" > \"" + outputPath + "\" 2>> \"" +
            errorPath + "\" # repeated\n"
        "exec \"" + toolPath + "\" --second yes --input-file \"" +
            inputPath + "\" --output-file \"" + operandOutputPath +
            "\" --output-file relative-output.json > \"" +
            outsidePath + "\"\n"
        "./bin/tool.exe --relative\n"
        "env \"" + toolPath + "\" --wrapped\n"
        "\"" + toolPath + "\" --value $DYNAMIC\n"
        "\"" + duplicatePath + "\" --ambiguous\n");
    writeSource(
        workspace / "launch.ps1",
        "& \"" + toolPath + "\" -mode \"fast path\" > \"" +
            powershellOutputPath + "\" 2> \"" +
            powershellErrorPath + "\"\n"
        "& \"" + duplicatePath + "\" -ambiguous\n"
        "& $env:TOOL -dynamic\n"
        "Start-Process -FilePath \"" + toolPath + "\"\n");

    const fs::path databasePath =
        workspace / ".codescope" / "index.db";
    runEngine(engine, workspace);

    std::string shellLaunchIds;
    std::string shellAccessIds;
    std::string powershellAccessIds;
    std::string shellExecId;
    std::string powershellLaunchId;
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        const auto requireCount =
            [&](const char *sql, long long expected, const char *message) {
                const long long actual = queryInteger(db, sql);
                if (actual != expected)
                    throw std::runtime_error(
                        std::string(message) + ": got " +
                        std::to_string(actual));
            };
        requireCount(
            "SELECT COUNT(*) FROM process_launches;",
            4,
            "Unexpected process launch count");
        requireCount(
            "SELECT COUNT(DISTINCT p.id) FROM process_launches AS p "
            "JOIN files AS f ON f.id = p.source_file_id "
            "WHERE replace(f.relative_path, char(92), '/') = 'launch.sh' "
            "AND p.arguments_json = '[\"--mode\",\"fast\",\"two words\"]';",
            2,
            "Repeated identical launches did not receive distinct IDs");
        requireCount(
            "SELECT COUNT(*) FROM process_launches AS p "
            "JOIN build_targets AS t ON t.id = p.build_target_id "
            "JOIN files AS f ON f.id = p.source_file_id "
            "WHERE t.name = 'tool' "
            "AND replace(f.relative_path, char(92), '/') = 'launch.sh';",
            3,
            "Shell launch target matching was not exact");
        requireCount(
            "SELECT COUNT(*) FROM process_launches AS p "
            "JOIN build_targets AS t ON t.id = p.build_target_id "
            "JOIN files AS f ON f.id = p.source_file_id "
            "WHERE t.name = 'tool' "
            "AND replace(f.relative_path, char(92), '/') = 'launch.ps1' "
            "AND p.arguments_json = '[\"-mode\",\"fast path\"]';",
            1,
            "PowerShell launch target matching was not exact");
        requireCount(
            "SELECT COUNT(*) FROM process_launches "
            "WHERE arguments_json LIKE '%ambiguous%';",
            0,
            "Ambiguous executable target was indexed");
        requireCount(
            "SELECT COUNT(*) FROM process_file_accesses;",
            10,
            "Unexpected process file access count");
        requireCount(
            "SELECT COUNT(*) FROM process_file_accesses "
            "WHERE access_kind = 'STDIN_FROM' AND file_id IS NOT NULL;",
            2,
            "Static stdin paths did not resolve to indexed files");
        requireCount(
            "SELECT COUNT(*) FROM process_file_accesses "
            "WHERE access_kind = 'READS_FILE' AND file_id IS NOT NULL;",
            1,
            "Explicit input operand did not resolve to an indexed file");
        requireCount(
            "SELECT COUNT(*) FROM process_file_accesses "
            "WHERE access_kind IN ('STDOUT_TO', 'STDERR_TO', 'WRITES_FILE') "
            "AND file_id IS NULL;",
            5,
            "Missing output paths were linked to unexpected files");
        requireCount(
            "SELECT COUNT(*) FROM process_file_accesses "
            "WHERE file_path LIKE '%outside-process-output.txt';",
            0,
            "Out-of-workspace process output was indexed");
        requireCount(
            "SELECT COUNT(*) FROM process_file_accesses "
            "WHERE file_path = 'relative-output.json';",
            0,
            "Relative process output was resolved without a working directory");
        requireCount(
            "SELECT COUNT(*) FROM process_file_accesses "
            "WHERE access_kind = 'STDERR_TO' AND access_mode = 'APPEND';",
            2,
            "Append mode was not preserved");
        requireCount(
            "SELECT COUNT(*) FROM process_file_accesses AS a "
            "JOIN files AS f ON f.id = a.file_id "
            "WHERE replace(f.relative_path, char(92), '/') = "
            "'data/input.txt' "
            "AND a.access_kind IN ('STDIN_FROM', 'READS_FILE');",
            3,
            "Input accesses did not point to the expected workspace file");
        requireCount(
            "SELECT COUNT(*) FROM process_file_accesses "
            "WHERE file_path = 'data/output.json' "
            "AND access_kind = 'STDOUT_TO' "
            "AND access_mode = 'TRUNCATE';",
            2,
            "Stdout redirection paths were not normalized");
        requireCount(
            "SELECT COUNT(*) FROM process_file_accesses AS a "
            "JOIN files AS f ON f.id = a.file_id "
            "WHERE replace(f.relative_path, char(92), '/') = 'data/errors.log' "
            "AND a.access_kind = 'STDERR_TO';",
            2,
            "Existing stderr output did not link to its indexed file");
        if (queryHasRows(db, "PRAGMA foreign_key_check;"))
            throw std::runtime_error(
                "Process file access foreign keys are invalid");

        shellLaunchIds = queryText(
            db,
            "SELECT group_concat(id, ',') FROM ("
            "SELECT p.id FROM process_launches AS p "
            "JOIN files AS f ON f.id = p.source_file_id "
            "WHERE replace(f.relative_path, char(92), '/') = 'launch.sh' "
            "AND p.arguments_json = '[\"--mode\",\"fast\",\"two words\"]' "
            "ORDER BY p.id);");
        shellAccessIds = queryText(
            db,
            "SELECT group_concat(id, ',') FROM ("
            "SELECT a.id FROM process_file_accesses AS a "
            "JOIN process_launches AS p ON p.id = a.process_launch_id "
            "JOIN files AS f ON f.id = p.source_file_id "
            "WHERE replace(f.relative_path, char(92), '/') = 'launch.sh' "
            "ORDER BY a.id);");
        powershellAccessIds = queryText(
            db,
            "SELECT group_concat(id, ',') FROM ("
            "SELECT a.id FROM process_file_accesses AS a "
            "JOIN process_launches AS p ON p.id = a.process_launch_id "
            "JOIN files AS f ON f.id = p.source_file_id "
            "WHERE replace(f.relative_path, char(92), '/') = 'launch.ps1' "
            "ORDER BY a.id);");
        const std::string shellExecQuery =
            "SELECT p.id FROM process_launches AS p "
            "JOIN files AS f ON f.id = p.source_file_id "
            "WHERE replace(f.relative_path, char(92), '/') = 'launch.sh' "
            "AND p.arguments_json = '[\"--second\",\"yes\",\"--input-file\",\"" +
                inputPath + "\",\"--output-file\",\"" + operandOutputPath +
                "\",\"--output-file\",\"relative-output.json\"]';";
        shellExecId = queryText(db, shellExecQuery.c_str());
        powershellLaunchId = queryText(
            db,
            "SELECT p.id FROM process_launches AS p "
            "JOIN files AS f ON f.id = p.source_file_id "
            "WHERE replace(f.relative_path, char(92), '/') = 'launch.ps1' "
            "AND p.arguments_json = '[\"-mode\",\"fast path\"]';");
    }

    writeSource(
        workspace / "launch.sh",
        "# line shifts do not change launch identity\n"
        "\"" + toolPath + "\" --mode fast \"two words\" < \"" +
            inputPath + "\" > \"" + outputPath + "\" 2>> \"" +
            errorPath + "\" # static\n"
        "\"" + toolPath + "\" --mode fast \"two words\" < \"" +
            inputPath + "\" > \"" + outputPath + "\" 2>> \"" +
            errorPath + "\" # repeated\n"
        "exec \"" + toolPath + "\" --second yes --input-file \"" +
            inputPath + "\" --output-file \"" + operandOutputPath +
            "\" --output-file relative-output.json > \"" +
            outsidePath + "\"\n"
        "./bin/tool.exe --relative\n"
        "env \"" + toolPath + "\" --wrapped\n"
        "\"" + toolPath + "\" --value $DYNAMIC\n"
        "\"" + duplicatePath + "\" --ambiguous\n");
    writeSource(
        workspace / "launch.ps1",
        "# line shifts do not change launch identity\n"
        "& \"" + toolPath + "\" -mode \"fast path\" > \"" +
            powershellOutputPath + "\" 2> \"" +
            powershellErrorPath + "\"\n"
        "& \"" + duplicatePath + "\" -ambiguous\n"
        "& $env:TOOL -dynamic\n"
        "Start-Process -FilePath \"" + toolPath + "\"\n");
    runEngine(engine, workspace);
    {
        Database database(databasePath);
        sqlite3 *db = database.get();
        const std::string shellExecQuery =
            "SELECT p.id FROM process_launches AS p "
            "JOIN files AS f ON f.id = p.source_file_id "
            "WHERE replace(f.relative_path, char(92), '/') = 'launch.sh' "
            "AND p.arguments_json = '[\"--second\",\"yes\",\"--input-file\",\"" +
                inputPath + "\",\"--output-file\",\"" +
                operandOutputPath +
                "\",\"--output-file\",\"relative-output.json\"]';";
        if (queryText(
                db,
                "SELECT group_concat(id, ',') FROM ("
                "SELECT a.id FROM process_file_accesses AS a "
                "JOIN process_launches AS p ON p.id = a.process_launch_id "
                "JOIN files AS f ON f.id = p.source_file_id "
                "WHERE replace(f.relative_path, char(92), '/') = 'launch.sh' "
                "ORDER BY a.id);") != shellAccessIds ||
            queryText(
                db,
                "SELECT group_concat(id, ',') FROM ("
                "SELECT a.id FROM process_file_accesses AS a "
                "JOIN process_launches AS p ON p.id = a.process_launch_id "
                "JOIN files AS f ON f.id = p.source_file_id "
                "WHERE replace(f.relative_path, char(92), '/') = 'launch.ps1' "
                "ORDER BY a.id);") != powershellAccessIds ||
            queryText(
                db,
                "SELECT group_concat(id, ',') FROM ("
                "SELECT p.id FROM process_launches AS p "
                "JOIN files AS f ON f.id = p.source_file_id "
                "WHERE replace(f.relative_path, char(92), '/') = 'launch.sh' "
                "AND p.arguments_json = '[\"--mode\",\"fast\",\"two words\"]' "
                "ORDER BY p.id);") != shellLaunchIds ||
            queryText(db, shellExecQuery.c_str()) != shellExecId ||
            queryText(
                db,
                "SELECT p.id FROM process_launches AS p "
                "JOIN files AS f ON f.id = p.source_file_id "
                "WHERE replace(f.relative_path, char(92), '/') = 'launch.ps1' "
                "AND p.arguments_json = '[\"-mode\",\"fast path\"]';") !=
                powershellLaunchId)
        {
            throw std::runtime_error(
                "Process launch identity changed after a line shift");
        }
    }

    fs::remove(workspace / "launch.sh");
    runEngine(engine, workspace);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM process_launches;") != 1 ||
            queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM process_file_accesses;") != 2)
        {
            throw std::runtime_error(
                "Removing a Shell script left stale process launches");
        }
    }

    fs::remove(workspace / "launch.ps1");
    runEngine(engine, workspace);
    {
        Database database(databasePath);
        if (queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM process_launches;") != 0 ||
            queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM process_file_accesses;") != 0)
        {
            throw std::runtime_error(
                "Removing a PowerShell script left stale process launches");
        }
    }
}

int main(int argc, char *argv[])
{
    if (argc != 37)
    {
        std::cerr
            << "Usage: codescope-engine-index-test <engine> <bank-fixture> "
            << "<declaration-header> <declaration-implementation> "
            << "<duplicate-definition> <c-fixture> "
            << "<typescript-fixture> <typescript-helper> "
            << "<typescript-language-guard> <javascript-fixture> "
            << "<javascript-helper> <jsx-fixture> <mjs-fixture> "
            << "<cjs-fixture> <python-fixture> <python-helper> "
            << "<python-package-init> <python-stub> "
            << "<java-fixture> <java-helper> "
            << "<go-fixture> <go-helper> "
            << "<csharp-fixture> <csharp-helper> "
            << "<rust-fixture> <rust-helper> "
            << "<php-fixture> <php-helper> "
            << "<perl-fixture> <perl-helper> "
            << "<ruby-fixture> <ruby-helper> "
            << "<shell-fixture> <shell-helper> "
            << "<powershell-fixture> <powershell-helper>\n";
        return 1;
    }

    std::string crossFileCallRelationshipId;
    std::string crossFileCallTargetId;
    std::string crossFileCallCallerId;

    try
    {
        TemporaryWorkspace workspace;
        const fs::path sourcePath = workspace.path / "bank_sample.cpp";
        const fs::path headerPath = workspace.path / "matching.hpp";
        const fs::path implementationPath = workspace.path / "matching.cpp";
        const fs::path duplicatePath =
            workspace.path / "matching_duplicate.cpp";
        const fs::path cSourcePath = workspace.path / "sample.c";
        const fs::path databasePath =
            workspace.path / ".codescope" / "index.db";

        fs::copy_file(argv[2], sourcePath);
        fs::copy_file(argv[3], headerPath);
        fs::copy_file(argv[4], implementationPath);
        fs::copy_file(argv[5], duplicatePath);
        fs::copy_file(argv[6], cSourcePath);
        createLegacyDatabase(databasePath);
        runEngine(argv[1], workspace.path);

        long long firstSymbolCount = 0;
        {
            Database database(databasePath);
            sqlite3 *db = database.get();

            firstSymbolCount =
                queryInteger(db, "SELECT COUNT(*) FROM symbols;");

            if (firstSymbolCount == 0)
                throw std::runtime_error("No C++ symbols were persisted");

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM files "
                    "WHERE relative_path = 'sample.c' AND language = 'C';") != 1 ||
                queryInteger(
                    db,
                    "SELECT COUNT(*) FROM symbols AS s "
                    "JOIN files AS f ON f.id = s.file_id "
                    "WHERE f.relative_path = 'sample.c' "
                    "AND s.kind = 'STRUCT' AND s.qualified_name = 'Node';") != 1 ||
                queryInteger(
                    db,
                    "SELECT COUNT(*) FROM symbols AS s "
                    "JOIN files AS f ON f.id = s.file_id "
                    "WHERE f.relative_path = 'sample.c' "
                    "AND s.kind = 'UNION' AND s.qualified_name = 'Value';") != 1 ||
                queryInteger(
                    db,
                    "SELECT COUNT(*) FROM symbols AS s "
                    "JOIN files AS f ON f.id = s.file_id "
                    "WHERE f.relative_path = 'sample.c' "
                    "AND s.kind = 'FUNCTION' AND s.qualified_name = 'main';") != 1)
            {
                throw std::runtime_error(
                    "C symbols were not parsed and persisted during workspace indexing");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM file_dependencies AS d "
                    "JOIN files AS f ON f.id = d.source_file_id "
                    "WHERE f.relative_path = 'sample.c' "
                    "AND d.include_path = 'stddef.h' "
                    "AND d.include_style = 'system' "
                    "AND d.target_file_id IS NULL;") != 1 ||
                queryInteger(
                    db,
                    "SELECT COUNT(*) FROM call_sites AS c "
                    "JOIN files AS f ON f.id = c.source_file_id "
                    "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                    "WHERE f.relative_path = 'sample.c' "
                    "AND caller.qualified_name = 'main' "
                    "AND c.callee_expression = 'sum' "
                    "AND c.argument_count = 2;") != 1 ||
                queryInteger(
                    db,
                    "SELECT COUNT(*) FROM symbols AS s "
                    "JOIN files AS f ON f.id = s.file_id "
                    "WHERE f.relative_path = 'sample.c' "
                    "AND length(s.id) = 16;") < 1)
            {
                throw std::runtime_error(
                    "C include, call-site, or stable symbol records were not persisted");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM relationships AS r "
                    "JOIN symbols AS declaration "
                    "ON declaration.id = r.source_symbol_id "
                    "JOIN symbols AS definition "
                    "ON definition.id = r.target_symbol_id "
                    "JOIN files AS declaration_file "
                    "ON declaration_file.id = declaration.file_id "
                    "JOIN files AS definition_file "
                    "ON definition_file.id = definition.file_id "
                    "WHERE r.kind = 'DEFINES' "
                    "AND declaration_file.relative_path = 'sample.c' "
                    "AND definition_file.relative_path = 'sample.c' "
                    "AND declaration.qualified_name = 'sum' "
                    "AND declaration.is_definition = 0 "
                    "AND definition.is_definition = 1;") != 1)
            {
                throw std::runtime_error(
                    "C function declaration was not matched to its definition");
            }

            if (queryInteger(db, "PRAGMA user_version;") != 11)
                throw std::runtime_error(
                    "Legacy database was not upgraded to schema version 11");

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM symbols "
                    "WHERE id = 'legacy-symbol' "
                    "AND matching_signature = '' AND is_definition = 0;") != 1)
            {
                throw std::runtime_error(
                    "Legacy symbol data was not preserved by migration");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM files "
                    "WHERE id = 1 AND content_hash = '' "
                    "AND cpp_parse_hash = '';") != 1)
            {
                throw std::runtime_error(
                    "Legacy file columns were not migrated with defaults");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM file_dependencies AS d "
                    "JOIN files AS source ON source.id = d.source_file_id "
                    "JOIN files AS target ON target.id = d.target_file_id "
                    "WHERE source.relative_path = 'matching.cpp' "
                    "AND target.relative_path = 'matching.hpp' "
                    "AND d.kind = 'INCLUDES' "
                    "AND d.include_path = 'matching.hpp' "
                    "AND d.include_style = 'quoted';") != 1)
            {
                throw std::runtime_error(
                    "Quoted local include was not resolved to its header");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM file_dependencies AS d "
                    "JOIN files AS source ON source.id = d.source_file_id "
                    "WHERE source.relative_path = 'matching.cpp' "
                    "AND d.include_path = 'vector' "
                    "AND d.include_style = 'system' "
                    "AND d.target_file_id IS NULL;") != 1)
            {
                throw std::runtime_error(
                    "System include should be stored without a local target");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM file_dependencies AS d "
                    "JOIN files AS source ON source.id = d.source_file_id "
                    "WHERE source.relative_path = 'matching.cpp' "
                    "AND d.include_path = '../outside.hpp' "
                    "AND d.include_style = 'quoted' "
                    "AND d.target_file_id IS NULL;") != 1)
            {
                throw std::runtime_error(
                    "Include paths escaping the workspace must not resolve");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM call_sites AS c "
                    "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                    "WHERE caller.qualified_name = 'matching::callExample';") != 4 ||
                queryInteger(
                    db,
                    "SELECT COUNT(*) FROM call_sites AS c "
                    "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                    "WHERE caller.qualified_name = 'matching::callExample' "
                    "AND c.callee_expression = 'service.calculate' "
                    "AND c.argument_count = 1;") != 1 ||
                queryInteger(
                    db,
                    "SELECT COUNT(*) FROM call_sites AS c "
                    "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                    "WHERE caller.qualified_name = 'matching::callExample' "
                    "AND c.callee_expression = 'transform' "
                    "AND c.argument_count = 1;") != 1)
            {
                throw std::runtime_error(
                    "C++ call sites were not persisted against their caller");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM relationships AS r "
                    "JOIN symbols AS derived ON derived.id = r.source_symbol_id "
                    "JOIN symbols AS base ON base.id = r.target_symbol_id "
                    "JOIN files AS base_file ON base_file.id = base.file_id "
                    "WHERE r.kind = 'INHERITS' "
                    "AND derived.qualified_name = "
                    "'matching::ExternalDerived' "
                    "AND base.qualified_name = 'matching::BaseForExternal' "
                    "AND base_file.relative_path = 'matching.hpp';") != 1 ||
                queryInteger(
                    db,
                    "SELECT COUNT(*) FROM relationships AS r "
                    "JOIN symbols AS derived ON derived.id = r.source_symbol_id "
                    "JOIN symbols AS base ON base.id = r.target_symbol_id "
                    "WHERE r.kind = 'INHERITS' "
                    "AND derived.qualified_name = "
                    "'matching::AmbiguousDerived' "
                    "AND base.qualified_name = 'matching::AmbiguousBase';") != 0)
            {
                throw std::runtime_error(
                    "Cross-file inheritance resolution or ambiguity handling failed");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM relationships AS r "
                    "JOIN symbols AS caller ON caller.id = r.source_symbol_id "
                    "JOIN symbols AS target ON target.id = r.target_symbol_id "
                    "JOIN files AS target_file ON target_file.id = target.file_id "
                    "WHERE r.kind = 'REFERENCES' "
                    "AND caller.qualified_name = 'matching::callExample' "
                    "AND target.qualified_name = 'matching::ReferenceTarget' "
                    "AND target_file.relative_path = 'matching.hpp';") != 1 ||
                queryInteger(
                    db,
                    "SELECT COUNT(*) FROM relationships AS r "
                    "JOIN symbols AS caller ON caller.id = r.source_symbol_id "
                    "JOIN symbols AS target ON target.id = r.target_symbol_id "
                    "WHERE r.kind = 'REFERENCES' "
                    "AND caller.qualified_name = 'matching::callExample' "
                    "AND target.qualified_name = 'matching::AmbiguousBase';") != 0)
            {
                throw std::runtime_error(
                    "Cross-file symbol reference resolution or ambiguity handling failed");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM relationships AS r "
                    "JOIN symbols AS caller ON caller.id = r.source_symbol_id "
                    "JOIN symbols AS target ON target.id = r.target_symbol_id "
                    "JOIN files AS target_file ON target_file.id = target.file_id "
                    "WHERE r.kind = 'CALLS' "
                    "AND caller.qualified_name = 'matching::callExample' "
                    "AND target.qualified_name = 'matching::uniqueTarget' "
                    "AND target_file.relative_path = 'matching_duplicate.cpp' "
                    "AND target.is_definition = 1;") != 1)
            {
                throw std::runtime_error(
                    "Qualified call did not resolve to its unique cross-file definition");
            }

            const long long ambiguousCallCount = queryInteger(
                db,
                "SELECT COUNT(*) FROM relationships AS r "
                "JOIN symbols AS caller ON caller.id = r.source_symbol_id "
                "JOIN symbols AS target ON target.id = r.target_symbol_id "
                "WHERE r.kind = 'CALLS' "
                "AND caller.qualified_name = 'matching::callExample' "
                "AND target.qualified_name = 'matching::duplicateTarget';");
            const long long totalCallRelationshipCount = queryInteger(
                db,
                "SELECT COUNT(*) FROM relationships WHERE kind = 'CALLS';");
            if (ambiguousCallCount != 0 || totalCallRelationshipCount != 2)
            {
                throw std::runtime_error(
                    "Ambiguous or unsupported calls were incorrectly resolved "
                    "(ambiguous=" + std::to_string(ambiguousCallCount) +
                    ", total=" +
                    std::to_string(totalCallRelationshipCount) + ")");
            }

            crossFileCallRelationshipId = queryText(
                db,
                "SELECT r.id FROM relationships AS r "
                "JOIN symbols AS caller ON caller.id = r.source_symbol_id "
                "JOIN symbols AS target ON target.id = r.target_symbol_id "
                "WHERE r.kind = 'CALLS' "
                "AND caller.qualified_name = 'matching::callExample' "
                "AND target.qualified_name = 'matching::uniqueTarget';");
            crossFileCallTargetId = queryText(
                db,
                "SELECT id FROM symbols "
                "WHERE qualified_name = 'matching::uniqueTarget' "
                "AND is_definition = 1;");
            crossFileCallCallerId = queryText(
                db,
                "SELECT id FROM symbols "
                "WHERE qualified_name = 'matching::callExample';");

            writeSource(
                implementationPath,
                "#include \"matching.hpp\"\n"
                "class Broken { void unfinished(");
            runEngine(argv[1], workspace.path);
            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM file_dependencies AS d "
                    "JOIN files AS source ON source.id = d.source_file_id "
                    "WHERE source.relative_path = 'matching.cpp';") != 3 ||
                queryInteger(
                    db,
                    "SELECT COUNT(*) FROM file_dependencies AS d "
                    "JOIN files AS source ON source.id = d.source_file_id "
                    "JOIN files AS target ON target.id = d.target_file_id "
                    "WHERE source.relative_path = 'matching.cpp' "
                    "AND target.relative_path = 'matching.hpp';") != 1)
            {
                throw std::runtime_error(
                    "Malformed source replaced last-good include dependencies");
            }
            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM call_sites AS c "
                    "JOIN symbols AS caller ON caller.id = c.caller_symbol_id "
                    "WHERE caller.qualified_name = 'matching::callExample';") != 4 ||
                queryInteger(
                    db,
                    "SELECT COUNT(*) FROM relationships "
                    "WHERE kind = 'CALLS';") != 2)
            {
                throw std::runtime_error(
                    "Malformed source replaced last-good call data");
            }
            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM relationships "
                    "WHERE kind = 'INHERITS';") != 4 ||
                queryInteger(
                    db,
                    "SELECT COUNT(*) FROM relationships "
                    "WHERE kind = 'REFERENCES';") != 1 ||
                queryInteger(
                    db,
                    "SELECT COUNT(*) FROM symbol_reference_sites AS r "
                    "JOIN files AS f ON f.id = r.source_file_id "
                    "WHERE f.relative_path = 'matching.cpp';") != 2)
            {
                throw std::runtime_error(
                    "Malformed source replaced last-good reference relationships");
            }

            fs::remove(implementationPath);
            fs::copy_file(argv[4], implementationPath);
            runEngine(argv[1], workspace.path);

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM relationships "
                    "WHERE kind = 'INHERITS';") != 4)
            {
                throw std::runtime_error(
                    "Expected bank and cross-file inheritance edges");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM files "
                    "WHERE cpp_parse_hash = content_hash "
                    "AND language IN ('C++', 'C/C++ Header') "
                    "AND cpp_parse_hash <> '';") != 4)
            {
                throw std::runtime_error(
                    "C++ parse hash was not saved for the indexed file");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM files "
                    "WHERE relative_path = 'sample.c' "
                    "AND cpp_parse_hash = content_hash "
                    "AND cpp_parse_hash <> '';") != 1)
            {
                throw std::runtime_error(
                    "C parse hash was not saved for the indexed file");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM relationships AS r "
                    "JOIN symbols AS declaration "
                    "ON declaration.id = r.source_symbol_id "
                    "JOIN symbols AS definition "
                    "ON definition.id = r.target_symbol_id "
                    "JOIN files AS declaration_file "
                    "ON declaration_file.id = declaration.file_id "
                    "JOIN files AS definition_file "
                    "ON definition_file.id = definition.file_id "
                    "WHERE r.kind = 'DEFINES' "
                    "AND declaration_file.relative_path = 'matching.hpp' "
                    "AND definition_file.relative_path = 'matching.cpp' "
                    "AND declaration.is_definition = 0 "
                    "AND definition.is_definition = 1 "
                    "AND declaration.qualified_name = "
                    "'matching::Service::calculate' "
                    "AND declaration.matching_signature = "
                    "'(double)const';") != 1)
            {
                throw std::runtime_error(
                    "Unique overloaded declaration did not match its definition");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM relationships AS r "
                    "JOIN symbols AS declaration "
                    "ON declaration.id = r.source_symbol_id "
                    "WHERE r.kind = 'DEFINES' "
                    "AND declaration.qualified_name = "
                    "'matching::Service::calculate' "
                    "AND declaration.matching_signature = '(int)const';") != 0)
            {
                throw std::runtime_error(
                    "Ambiguous overloaded declaration was matched to a definition");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM symbols AS s "
                    "JOIN files AS f ON f.id = s.file_id "
                    "WHERE f.relative_path = 'matching_duplicate.cpp' "
                    "AND s.qualified_name = "
                    "'matching::Service::calculate' "
                    "AND s.matching_signature = '(int)const' "
                    "AND s.is_definition = 1;") != 1)
            {
                throw std::runtime_error(
                    "Duplicate definition fixture was not indexed");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM relationships AS r "
                    "JOIN symbols AS declaration "
                    "ON declaration.id = r.source_symbol_id "
                    "JOIN symbols AS definition "
                    "ON definition.id = r.target_symbol_id "
                    "JOIN files AS declaration_file "
                    "ON declaration_file.id = declaration.file_id "
                    "JOIN files AS definition_file "
                    "ON definition_file.id = definition.file_id "
                    "WHERE r.kind = 'DEFINES' "
                    "AND declaration_file.relative_path = 'matching.hpp' "
                    "AND definition_file.relative_path = 'matching.cpp' "
                    "AND declaration.qualified_name = 'matching::transform' "
                    "AND declaration.matching_signature = "
                    "definition.matching_signature;") != 1)
            {
                throw std::runtime_error(
                    "Free-function declaration was not matched to its definition");
            }

            if (queryInteger(
                    db,
                    "SELECT COUNT(*) FROM relationships AS r "
                    "JOIN symbols AS declaration "
                    "ON declaration.id = r.source_symbol_id "
                    "JOIN symbols AS definition "
                    "ON definition.id = r.target_symbol_id "
                    "JOIN files AS declaration_file "
                    "ON declaration_file.id = declaration.file_id "
                    "JOIN files AS definition_file "
                    "ON definition_file.id = definition.file_id "
                    "WHERE r.kind = 'DEFINES' "
                    "AND declaration_file.relative_path = 'matching.hpp' "
                    "AND definition_file.relative_path = 'matching.cpp' "
                    "AND declaration.qualified_name = 'matching::Utility' "
                    "AND declaration.is_definition = 0 "
                    "AND definition.is_definition = 1;") != 1)
            {
                throw std::runtime_error(
                    "Forward class declaration was not matched to its definition");
            }
        }

        long long matchingSymbolCount = 0;
        long long cSymbolCount = 0;
        {
            Database database(databasePath);
            matchingSymbolCount = queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path IN "
                "('matching.hpp', 'matching.cpp', 'matching_duplicate.cpp');");
            cSymbolCount = queryInteger(
                database.get(),
                "SELECT COUNT(*) FROM symbols AS s "
                "JOIN files AS f ON f.id = s.file_id "
                "WHERE f.relative_path = 'sample.c';");
        }

        verifyDatabase(databasePath, 6, firstSymbolCount, 4, 6);

        fs::last_write_time(
            sourcePath,
            fs::last_write_time(sourcePath) + std::chrono::seconds(5));
        runEngine(argv[1], workspace.path);
        verifyDatabase(databasePath, 6, firstSymbolCount, 4, 6);
        {
            Database database(databasePath);
            const std::string repeatedCallRelationshipId = queryText(
                database.get(),
                "SELECT r.id FROM relationships AS r "
                "JOIN symbols AS caller ON caller.id = r.source_symbol_id "
                "JOIN symbols AS target ON target.id = r.target_symbol_id "
                "WHERE r.kind = 'CALLS' "
                "AND caller.qualified_name = 'matching::callExample' "
                "AND target.qualified_name = 'matching::uniqueTarget';");
            if (repeatedCallRelationshipId != crossFileCallRelationshipId)
            {
                throw std::runtime_error(
                    "CALLS relationship ID changed after a repeated scan");
            }
        }

        runEngine(argv[1], workspace.path);
        verifyDatabase(databasePath, 6, firstSymbolCount, 4, 6);

        writeSource(
            sourcePath,
            "class Broken { void unfinished(");
        runEngine(argv[1], workspace.path);
        verifyDatabase(databasePath, 6, firstSymbolCount, 4, 6);

        {
            Database database(databasePath);
            if (queryInteger(
                    database.get(),
                    "SELECT file_size FROM files "
                    "WHERE relative_path = 'bank_sample.cpp';") ==
                static_cast<long long>(fs::file_size(sourcePath)))
            {
                throw std::runtime_error(
                    "Malformed source metadata replaced the last good index");
            }
            if (queryText(
                    database.get(),
                    "SELECT status FROM analysis_runs "
                    "ORDER BY id DESC LIMIT 1;") !=
                "completed_with_errors")
            {
                throw std::runtime_error(
                    "Malformed source was not reflected in analysis status");
            }
        }

        writeSource(sourcePath, "class Replacement {};\n");
        runEngine(argv[1], workspace.path);
        {
            Database database(databasePath);
            if (queryText(
                    database.get(),
                    "SELECT status FROM analysis_runs "
                    "ORDER BY id DESC LIMIT 1;") != "completed_clean")
            {
                throw std::runtime_error(
                    "Successful recovery scan was not marked clean");
            }
        }
        verifyDatabase(
            databasePath,
            6,
            matchingSymbolCount + cSymbolCount + 2,
            1,
            5);

        fs::remove(sourcePath);
        runEngine(argv[1], workspace.path);
        verifyDatabase(
            databasePath,
            5,
            matchingSymbolCount + cSymbolCount + 1,
            1,
            5);

        fs::remove(headerPath);
        runEngine(argv[1], workspace.path);
        {
            Database database(databasePath);
            if (queryInteger(
                    database.get(),
                    "SELECT COUNT(*) FROM file_dependencies AS d "
                    "JOIN files AS source ON source.id = d.source_file_id "
                    "WHERE source.relative_path = 'matching.cpp' "
                    "AND d.include_path = 'matching.hpp' "
                    "AND d.target_file_id IS NULL;") != 1)
            {
                throw std::runtime_error(
                    "Deleting an included header should retain an unresolved dependency");
            }
        }

        fs::copy_file(argv[3], headerPath);
        runEngine(argv[1], workspace.path);
        {
            Database database(databasePath);
            if (queryInteger(
                    database.get(),
                    "SELECT COUNT(*) FROM file_dependencies AS d "
                    "JOIN files AS source ON source.id = d.source_file_id "
                    "JOIN files AS target ON target.id = d.target_file_id "
                    "WHERE source.relative_path = 'matching.cpp' "
                    "AND target.relative_path = 'matching.hpp' "
                    "AND d.include_path = 'matching.hpp';") != 1)
            {
                throw std::runtime_error(
                    "Recreated included header was not resolved on rescan");
            }
        }

        writeSource(
            implementationPath,
            "#include <vector>\nint main() { return 0; }\n");
        runEngine(argv[1], workspace.path);
        {
            Database database(databasePath);
            if (queryInteger(
                    database.get(),
                    "SELECT COUNT(*) FROM file_dependencies AS d "
                    "JOIN files AS source ON source.id = d.source_file_id "
                    "WHERE source.relative_path = 'matching.cpp';") != 1 ||
                queryInteger(
                    database.get(),
                    "SELECT COUNT(*) FROM file_dependencies AS d "
                    "JOIN files AS source ON source.id = d.source_file_id "
                    "WHERE source.relative_path = 'matching.cpp' "
                    "AND d.include_path = 'vector' "
                    "AND d.include_style = 'system';") != 1)
            {
                throw std::runtime_error(
                    "Changed source left stale include dependencies");
            }
            if (queryInteger(
                    database.get(),
                    "SELECT COUNT(*) FROM call_sites AS c "
                    "JOIN files AS source ON source.id = c.source_file_id "
                    "WHERE source.relative_path = 'matching.cpp';") != 0)
            {
                throw std::runtime_error(
                    "Changed source left stale C++ call sites");
            }
            if (queryInteger(
                    database.get(),
                    "SELECT COUNT(*) FROM inheritance_references AS r "
                    "JOIN files AS source ON source.id = r.source_file_id "
                    "WHERE source.relative_path = 'matching.cpp';") != 0 ||
                queryInteger(
                    database.get(),
                    "SELECT COUNT(*) FROM symbol_reference_sites AS r "
                    "JOIN files AS source ON source.id = r.source_file_id "
                    "WHERE source.relative_path = 'matching.cpp';") != 0 ||
                queryInteger(
                    database.get(),
                    "SELECT COUNT(*) FROM relationships "
                    "WHERE kind IN ('INHERITS', 'REFERENCES');") != 0)
            {
                throw std::runtime_error(
                    "Changed source left stale inheritance or reference records");
            }

            const DependentsQueryResult updatedGraph = queryDependents(
                database.get(),
                crossFileCallTargetId,
                10,
                100);
            const bool staleCallerPresent = std::any_of(
                updatedGraph.nodes.begin(),
                updatedGraph.nodes.end(),
                [&crossFileCallCallerId](const GraphQueryNode &node)
                {
                    return node.id == crossFileCallCallerId;
                });
            const bool staleEdgePresent = std::any_of(
                updatedGraph.edges.begin(),
                updatedGraph.edges.end(),
                [&crossFileCallRelationshipId](const GraphQueryEdge &edge)
                {
                    return edge.id == crossFileCallRelationshipId;
                });
            if (!updatedGraph.rootFound ||
                staleCallerPresent ||
                staleEdgePresent)
            {
                throw std::runtime_error(
                    "Graph query returned a stale call relationship after reindexing");
            }
        }

        verifyIncrementalRecovery(argv[1]);
        verifyRealInterruptionRecovery(argv[1]);
        verifySchemaMigrationFailures(argv[1], workspace.path);
        verifyVersionTwoUpgrade(argv[1], workspace.path);
        verifyTypeScriptWorkspaceIndex(
            argv[1],
            argv[7],
            argv[8],
            argv[9]);
        verifyJavaScriptWorkspaceIndex(
            argv[1],
            argv[10],
            argv[11],
            argv[12],
            argv[13],
            argv[14]);
        verifyPythonWorkspaceIndex(
            argv[1],
            argv[15],
            argv[16],
            argv[17],
            argv[18]);
        verifyJavaWorkspaceIndex(
            argv[1],
            argv[19],
            argv[20]);
        verifyGoWorkspaceIndex(
            argv[1],
            argv[21],
            argv[22]);
        verifyCSharpWorkspaceIndex(
            argv[1],
            argv[23],
            argv[24]);
        verifyRustWorkspaceIndex(
            argv[1],
            argv[25],
            argv[26]);
        verifyPhpWorkspaceIndex(
            argv[1],
            argv[27],
            argv[28]);
        verifyPerlWorkspaceIndex(
            argv[1],
            argv[29],
            argv[30]);
        verifyRubyWorkspaceIndex(
            argv[1],
            argv[31],
            argv[32]);
        verifyShellWorkspaceIndex(
            argv[1],
            argv[33],
            argv[34]);
        verifyPowerShellWorkspaceIndex(
            argv[1],
            argv[35],
            argv[36]);
        verifyCMakeTargetWorkspaceIndex(argv[1], workspace.path);
        verifyBuildInvocationWorkspaceIndex(argv[1], workspace.path);
        verifyCMakeArtifactAssociationWorkspaceIndex(argv[1], workspace.path);
        verifyProcessLaunchWorkspaceIndex(argv[1], workspace.path);
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }

    return 0;
}
