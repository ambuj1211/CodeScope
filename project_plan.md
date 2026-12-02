# CodeScope - Project Blueprint and Handoff

**Project:** CodeScope - Code Intelligence and Dependency Analyzer  
**Status:** In development  
**Current position:** Windows x64 VSIX candidate locally installed and smoke-tested; clean-computer validation and Phase 11.3c interactive cancellation verification remain pending  
**Completed:** Phases 1-9, Phase 10's implemented UI, and focused Phase 11 milestones through 11.3b, subject to the limitations below.  
**Platform:** Windows x64 development and testing  
**Native compiler:** MSVC, C++20  
**IDE:** Visual Studio Code  
**Primary technologies:** TypeScript, VS Code Extension API, C++20, CMake, Tree-sitter, SQLite, OpenSSL SHA-256, vcpkg

**Current exception:** Phase 11.3c passes isolated Windows extension-host cancellation and watcher tests with an injected cancellation token; the actual Cancel button remains unverified. Watcher-triggered scans remain full scans. See `progress.md`.

This document is the project blueprint and handoff. `progress.md` is the authoritative milestone and verification record; reconcile it with the actual code before making changes. Preserve verified behavior and complete one small milestone at a time. Static evidence must not be presented as compiler or runtime certainty.

---

# 1. Project Vision

CodeScope is a VS Code extension backed by a standalone C++ analysis engine. It indexes a workspace, extracts source-level symbols and relationships, inventories build and process declarations, projects the index into a unified graph, and can report direct and transitive impacts.

The final product should enable a developer to:

1. Open a workspace.
2. Run CodeScope analysis.
3. Build a persistent local index.
4. Explore files and symbols.
5. Navigate dependencies and relationships.
6. Trace build targets and process declarations.
7. Inspect direct and transitive change impacts.
8. Reanalyze changes incrementally.
9. Receive clear diagnostics for incomplete or failed analysis.

Supported graph concepts include files, symbols, namespaces, CMake targets, build invocations, executable launches, process-file accesses, and relationships such as containment, includes, imports, inheritance, calls, references, declarations, definitions, build artifacts, launches, reads, and writes.

---

# 2. Final End Goal

Build a reliable, extensible code-intelligence platform rather than a standalone parser.

The final system should:

- Persist a local workspace index in `.codescope/index.db`.
- Scan supported source files and update changed data incrementally.
- Preserve stable IDs across line-only edits.
- Preserve the last good index for malformed or failed files.
- Expose bounded graph queries and evidence-aware impact reports.
- Navigate from graph results back to source locations.
- Identify direct and transitive impacted code and build/process components.
- Clearly distinguish static indexed evidence from compiler or runtime behavior.
- Provide extension UI views and actionable diagnostics.
- Package and document a usable VS Code extension.

Example desired analysis:

```text
main.cpp
  calls Student::calculateResult()

Student.cpp
  defines Student::calculateResult()

Student.h
  declares Student

run_analysis.py
  executes analyzer.exe

analyzer.exe
  reads input.json
  writes results.txt

student_service.ts
  invokes run_analysis.py
```

---

# 3. Technology Stack

| Component | Technology | Responsibility |
|---|---|---|
| VS Code extension | TypeScript | Commands, engine orchestration, activity-bar UI, progress, diagnostics |
| Analysis engine | C++20 | Scanning, parsing, indexing, graph queries, impact reporting |
| Compiler | MSVC | Compile the native engine on Windows |
| Source parsing | Tree-sitter | Syntax-aware extraction |
| Database | SQLite | Persistent workspace index |
| Hashing | OpenSSL SHA-256 | Detect file content changes |
| Build system | CMake | Build the native engine and tests |
| Native dependencies | vcpkg | Install SQLite, Tree-sitter, and OpenSSL dependencies |
| Engine protocol | JSON on stdout | Structured extension-engine communication |
| Native tests | CTest | Native parser, index, migration, graph, and CLI tests |
| Extension tests | npm, Mocha, VS Code Test CLI | Extension and TypeScript tests |
| Development IDE | Visual Studio Code | Extension and native development |

---

# 4. Architecture

## 4.1 VS Code extension

The TypeScript extension is responsible for:

- Registering commands and activity-bar views.
- Selecting the active workspace.
- Launching `codescope-engine`.
- Parsing engine JSON.
- Reporting progress and failures.
- Displaying project, file, symbol, relationship, and impact views.
- Navigating results back to workspace files.

The extension must not reimplement source parsing or graph analysis.

Implemented entry points:

- `src/extension.ts`
- `src/projectOverview.ts`
- `src/explorer.ts`
- `src/impactView.ts`
- `src/relationshipReport.ts`
- `src/relationshipGraph.ts`, `src/relationshipHtml.ts`, and `src/relationshipWebview.ts`
- `src/watcherScheduler.ts`
- `src/test/extension.test.ts`, `src/test/cancellation.test.ts`, `src/test/relationshipExport.test.ts`, and `src/test/run-cancellation-test.cjs`

## 4.2 C++ analysis engine

The standalone engine is responsible for:

- Recursively scanning files.
- Detecting supported languages.
- Hashing file contents.
- Maintaining analysis-run and file records.
- Running language-specific Tree-sitter parsers.
- Extracting symbols and relationships.
- Resolving supported cross-file relationships conservatively.
- Parsing CMake and static build/process declarations.
- Persisting records in SQLite.
- Building an in-memory unified graph.
- Serving bounded graph and impact JSON queries.

Implemented source areas:

- `engine/src/main.cpp`
- `engine/src/cpp_parser.cpp`
- `engine/src/cpp_parser.hpp`
- `engine/src/cmake_target_parser.cpp`
- `engine/src/cmake_target_parser.hpp`
- `engine/src/build_invocation_parser.cpp`
- `engine/src/build_invocation_parser.hpp`
- `engine/src/graph_queries.cpp`
- `engine/src/graph_queries.hpp`

## 4.3 SQLite index

The local database is stored at:

```text
project-root/
  .codescope/
    index.db
```

The index stores project and file metadata, analysis runs, symbols, relationships, dependencies, call sites, CMake targets, build invocations, compiler outputs, process launches, process-file accesses, and related resolution evidence.

The current schema version is 11. New schema changes must use sequential atomic migrations. Do not rewrite released migrations or change them in place.

CodeScope must exclude `.codescope`, build directories, dependency directories, and other configured ignored areas from normal scanning.

---

# 5. Unified Code Graph

Every graph entity and relationship should use stable, scoped IDs.

## 5.1 Core node types

| Node type | Description |
|---|---|
| `FILE` | Workspace source or supported build file |
| `SYMBOL` | Extracted language symbol |
| `BUILD_TARGET` | CMake executable or library target |
| `BUILD_TARGET_SOURCE` | CMake target source declaration |
| `BUILD_INVOCATION` | Static build command observation |
| `PROCESS_LAUNCH` | Static script/target launch observation |
| `PROCESS_FILE_ACCESS` | Static process I/O declaration |

Projects scope the snapshot, and compiler output paths are metadata on build invocations; neither is currently a separate graph node. Additional node types may be introduced with focused schema/graph tests.

## 5.2 Core relationship kinds

The graph currently projects file containment, resolved file dependencies and symbol relationships, and build/process declaration links. Observed kinds include:

- `CONTAINS`
- `INCLUDES`
- `DEFINES`
- `INHERITS`
- `CALLS`
- `REFERENCES`
- `RESOLVES_TO_FILE`
- `DECLARES_SOURCE`
- `DECLARES_BUILD_INVOCATION`
- `ASSOCIATED_WITH_TARGET`
- `DECLARES_PROCESS_LAUNCH`
- `LAUNCHES_TARGET`
- `DECLARES_FILE_ACCESS`

Process access kinds such as `READS_FILE` and `WRITES_FILE` are recorded as access-node metadata, not necessarily direct graph edges. Imports are recorded as file dependencies using the current `INCLUDES` graph kind. Not every relationship kind is available for every language. Relationship IDs and graph endpoints must use stable IDs, not ambiguous display names.

## 5.3 Identity rules

Symbol IDs are derived from normalized source identity, kind, qualified name, and canonical signature. Source line numbers are not included. Relationship IDs use relationship type and stable endpoint IDs.

Symbol IDs and relationship IDs use 64-bit FNV-1a values formatted as 16 lowercase hexadecimal characters. These are deterministic identifiers, not cryptographic hashes or collision-proof security tokens.

Graph node and edge IDs use domain prefixes to prevent collisions between entity types.

---

# 6. Current Implementation

## 6.1 Supported languages

| Language | Extensions | Extraction coverage |
|---|---|---|
| C++ | `.cpp`, `.cc`, `.cxx`, `.hpp`, `.h` | Symbols, namespaces, inheritance, includes, calls, references, declarations/definitions |
| C | `.c` | Structs, unions, enums, typedefs, functions, includes, call sites |
| TypeScript | `.ts`, `.tsx`, `.mts`, `.cts` | Classes, interfaces, members, functions, aliases, enums, imports, call sites |
| JavaScript | `.js`, `.jsx`, `.mjs`, `.cjs` | Classes, methods, fields, functions, variables, imports, call sites |
| Python | `.py`, `.pyi` | Classes, methods, functions, assignments, imports, call sites |
| Java | `.java` | Packages, types, constructors, methods, fields, imports, call sites |
| Go | `.go` | Package symbols, types, fields, methods, functions, constants, imports, call sites |
| C# | `.cs` | Namespaces, types, members, properties, using directives, call sites |
| Rust | `.rs` | Modules, types, traits, fields, functions, constants, use declarations, call sites |
| PHP | `.php` | Namespaces, types, functions, members, constants, imports, call sites |
| Perl | `.pl`, `.pm` | Packages, roles/classes, subroutines, variables, static dependencies, call sites |
| Ruby | `.rb` | Modules, classes, methods, constants, fields, static require dependencies, call sites |
| Shell | `.sh` | Functions, variables, static source dependencies, command call sites |
| PowerShell | `.ps1`, `.psm1`, `.psd1` | Functions, classes, members, variables, static module dependencies, command call sites |

This is syntactic/static analysis. Compiler-level type checking, full semantic lookup, macros, runtime module resolution, dynamic loading, alias expansion, and complete overload selection are not general features. `.swift` and `.kt` are recognized for file metadata/language counts but do not have integrated symbol parsers. `.hh` and `.hxx` are not currently recognized as C++ by the workspace language detector.

## 6.2 C++ coverage

Implemented C++ behavior includes:

- Namespace-aware and nested-class qualified names.
- Anonymous namespace scopes.
- Declaration/definition matching.
- Stable overload identities.
- Named enums and enumerators.
- Using and typedef aliases.
- Templates and template specialization identities.
- Direct/member call-site persistence.
- Conservative qualified-call resolution.
- Qualified symbol-reference extraction.
- Cross-file namespace-aware inheritance resolution.
- Malformed-source preservation of the last good index.

## 6.3 Build and process coverage

The engine statically inventories:

- Simple CMake `add_executable` and `add_library` declarations.
- Literal in-workspace CMake source declarations.
- Direct `cmake --build`, `make`/`gmake`, and `ninja` invocations.
- Explicit compiler output paths.
- Conservatively associated CMake executable artifact paths.
- Direct Shell and PowerShell launches of uniquely matched CMake executables.
- Supported Shell and PowerShell redirects.
- Explicit input/output file operands.

It never executes CMake, build tools, scripts, or executables during analysis. It does not prove that an artifact exists or that a process ran.

## 6.4 Unified graph and impact analysis

Native CLI capabilities include:

- Bounded forward/reverse graph traversal.
- Shortest directed paths.
- Cycle detection.
- Direct and transitive impact reports.
- Named impact profiles:
  - `file-dependents`
  - `symbol-dependents`
  - `callers`
  - `subclasses`
  - `build-targets`
  - `process-impact`
- Evidence coverage reporting.

Impact evidence uses:

- `no_known_gaps`
- `incomplete`
- `unavailable`
- `not_applicable`

The evidence fields describe tracked static-index gaps. They do not prove absence of compiler or runtime effects.

## 6.5 Extension and interactive HTML relationship report

- The activity-bar views provide the session overview, files and symbols, and relationship/impact results. Commands support analysis, symbol search, impact selection, and report export.
- **CodeScope: Export Interactive Relationship Report** loads the existing graph without scanning, asks where to save a self-contained `.html` file, confirms replacement, and opens it in a VS Code webview. The saved file also works offline in a browser.
- The overview shows indexed files, targets and projected relationships. Selecting a file shows its symbols, internal relationships and directly connected external symbols only; external symbols are not recursively expanded. A button returns to the overview.
- The report contains only indexed static evidence, bundled Mermaid and third-party licenses. Unresolved links and runtime behavior are not inferred; large diagrams can exhaust browser resources. The embedded complete graph may contain sensitive names and paths.

## 6.6 Incremental scans and recovery

- The extension watcher debounces create/change/delete events, retains events arriving during a scan, and runs full scans. Pending changes are in memory and are cleared on workspace change or extension restart; failed automatic runs wait for another event or manual analysis rather than retrying immediately.
- Native `--incremental` requires all changed workspace-relative file paths since the verified baseline. Missing, legacy, unverified, warning, or interrupted baselines cause a hash-verified full fallback. Ordinary full scans can reuse metadata and are not marked as verified baselines; `--verify-hashes` establishes one when clean.
- Affected files are hashed even when their size and timestamp match. On indexing warnings, stale cleanup is skipped and the failed file's previous records are preserved. Windows legacy path normalization preserves IDs and rejects case-insensitive collisions.
- Run completion, existing-project metadata changes, and index updates commit together; a new project row and the running record are created before the scan transaction. The 11.3b test terminated an isolated Windows engine while it held a SQLite write lock and verified database integrity and full-fallback recovery.
- Native independent-process concurrency, arbitrary crash/power-loss points, VS Code cancel-button behavior, and watcher recovery have not been comprehensively verified. Do not enable watcher-triggered incremental scans without separate end-to-end verification.

---

# 7. Verified Completion Status

## 7.1 Completed milestones

| Milestone | Status |
|---|---|
| Phase 1 - Development foundation | Completed |
| Phase 2 - Workspace scanning and incremental indexing | Completed |
| Phase 3 - C++ parsing and symbol extraction | Completed |
| Phase 4 - SQLite schema versioning | Completed |
| Phase 5.1 - C++ include indexing | Completed |
| Phase 5.2 - C++ call-site indexing | Completed |
| Phase 5.3 - Qualified call resolution | Completed |
| Phase 5.4 - References and cross-file inheritance | Completed |
| Phase 5.5 - Symbol graph queries | Completed |
| Phase 5.6 - Broader C++ semantic coverage | Completed |
| Phases 6.1-6.12 - C, TS/TSX, JS/JSX, Python, Java, Go, C#, Rust, PHP, Perl, Ruby, Shell, PowerShell | Completed |
| Phase 7.1 - CMake target inventory | Completed |
| Phase 7.2a - Static build invocations | Completed |
| Phase 7.2b - Static compiler outputs | Completed |
| Phase 7.2c - CMake artifact association | Completed |
| Phase 7.3a - Static executable launches | Completed |
| Phase 7.3b - Process I/O evidence | Completed |
| Phase 8.1 - Core unified graph snapshot | Completed |
| Phase 8.2 - Build/process graph projection | Completed |
| Phase 8.3 - Bounded traversal/path/cycles | Completed |
| Phase 8.4 - Graph CLI serialization | Completed |
| Phase 9.1 - Bounded impact queries | Completed |
| Phase 9.2a - Named impact profiles | Completed |
| Phase 9.2b - Impact evidence coverage | Completed |
| Phase 9.3a - File-to-CMake-target paths | Completed |
| Phase 9.3b - Downstream process-impact paths | Completed |
| Phase 10.1 - Activity-bar project overview | Completed |
| Phase 10.2 - Analysis interaction and diagnostics | Completed; interactive cancellation recovery remains to be verified |
| Phase 10.3 - File and symbol exploration | Completed |
| Phase 10.4 - Relationship and impact exploration | Completed for implemented impact views; broader graph navigation remains |
| Relationship report export | Completed; user confirmed save, preview, cancel and replacement workflow |
| Phase 11.1 / 11.2a - Watchers and retained events | Completed with full-scan fallback |
| Phase 11.2b - Native incremental correctness | Completed for focused baseline, path and recovery cases |
| Phase 11.3a - Synthetic performance baseline | Completed |
| Phase 11.3b - Native interruption recovery | Completed for the tested Windows fixture |

SQLite schema version 11 and the sequential migrations to it are implemented.

## 7.2 Current development status

Current implementation:

- Native engine and VS Code extension foundation are integrated.
- Workspace scanning, SHA-256 hashing, incremental parse reuse, and deletion cleanup are implemented.
- 14 language/parser categories are implemented, with intentionally narrow semantic resolution.
- CMake targets, static build invocations, compiler outputs, launches, and file accesses are indexed.
- Unified graph snapshots and native graph/impact CLI commands are implemented.
- The activity-bar overview, file/symbol explorer, relationship/impact view, and interactive Mermaid HTML export are implemented.
- Watcher-triggered analyses use full scans; the native incremental CLI is separately available with a verified-baseline check.
- Most recent native verification: Debug build and CTest 27/27 in Phase 11.3b. Most recent extension verification: `npm test` with 21 tests and two intentionally skipped isolated-fixture placeholders, plus `npm run test:relationship` with one passing isolated export integration test.

The extension currently stores the overview summary in memory for the current extension session. It does not yet persist or independently reload the summary from SQLite.

---

# 8. Current Project Structure

```text
codescope/
|-- .vscode/
|   |-- extensions.json
|   |-- launch.json
|   |-- settings.json
|   `-- tasks.json
|-- src/
|   |-- extension.ts
|   |-- projectOverview.ts
|   |-- explorer.ts
|   |-- impactView.ts
|   |-- relationshipReport.ts
|   |-- relationshipGraph.ts
|   |-- relationshipHtml.ts
|   |-- relationshipWebview.ts
|   |-- watcherScheduler.ts
|   `-- test/
|       |-- extension.test.ts
|       |-- cancellation.test.ts
|       |-- relationshipExport.test.ts
|       `-- run-cancellation-test.cjs
|-- resources/
|   `-- codescope.svg
|-- engine/
|   |-- CMakeLists.txt
|   |-- src/
|   |   |-- main.cpp
|   |   |-- cpp_parser.cpp
|   |   |-- cpp_parser.hpp
|   |   |-- cmake_target_parser.cpp
|   |   |-- cmake_target_parser.hpp
|   |   |-- build_invocation_parser.cpp
|   |   |-- build_invocation_parser.hpp
|   |   |-- graph_queries.cpp
|   |   `-- graph_queries.hpp
|   |-- tests/
|   |   |-- parser_test.cpp
|   |   |-- parser_*_test.cpp
|   |   |-- engine_index_test.cpp
|   |   |-- graph_queries_test.cpp
|   |   |-- graph_cli_test.cpp
|   |   |-- benchmark_workspace.cjs
|   |   |-- cmake_target_parser_test.cpp
|   |   |-- build_invocation_parser_test.cpp
|   |   `-- language and fixture files
|   |-- third_party/
|   |   `-- pinned Tree-sitter language grammars
|   `-- build/
|-- dist/
|-- out/
|-- node_modules/
|-- vcpkg_installed/
|-- package.json
|-- package-lock.json
|-- .vscode-test.mjs
|-- .vscodeignore
|-- .gitignore
|-- tsconfig.json
|-- eslint.config.mjs
|-- webpack.config.js
|-- vcpkg.json
|-- README.md
|-- CHANGELOG.md
|-- architecture.md
|-- requirement.md
|-- progress.md
|-- security_checks.md
|-- project_plan.md
`-- verify_hashes.py
```

Generated local artifacts such as `.codescope/`, `.vscode-test/`, `engine/build/`, `dist/`, `out/`, `node_modules/`, and `vcpkg_installed/` may be present. They are not source-of-truth documentation and should not be deleted or modified without appropriate scope and authorization.

---

# 9. Development Roadmap

Complete and verify one milestone at a time. Do not implement several unrelated features together.

## Phase 10 - VS Code User Interface

### Phase 10.1 - Activity-bar project overview

Status: Completed.

- Added the CodeScope activity-bar container and project overview tree.
- Added an actionable empty state.
- Added project name, file totals, unknown-file count, and language distribution.
- Refreshes after successful analysis and clears stale data on workspace change.
- Verified with `npm test`.

### Phase 10.2 - Analysis interaction and diagnostics

Status: Completed.

Required tasks:

- [x] Show analysis progress during workspace indexing.
- [x] Disable or guard duplicate analysis requests.
- [x] Add cancellation for in-progress analysis.
- [x] Surface engine launch failures with actionable messages.
- [x] Display engine JSON/protocol failures and output-channel diagnostics.
- [x] Preserve the clean overview during warning scans.
- [x] Prevent stale UI state after a failed or cancelled run.
- [x] Add focused TypeScript and extension tests.

Acceptance criteria:

- A second analysis cannot silently create overlapping work.
- Cancellation stops or detaches cleanly and reports cancellation, not success.
- Engine failures appear through VS Code notifications and the output channel.
- Successful, failed, cancelled, and stale-workspace states remain distinguishable.
- Existing project overview behavior remains working.

### Phase 10.3 - File and symbol exploration

Status: Completed.

- [x] Display indexed file and symbol counts.
- [x] Add file and symbol tree views.
- [x] Add symbol search.
- [x] Add source-location navigation.
- [x] Group symbols by kind for focused exploration.
- [x] Query engine/database-backed records rather than reimplementing analysis.

### Phase 10.4 - Relationship and impact exploration

Status: Completed.

- [x] Add relationship and evidence tree items.
- [x] Add direct and indirect impact views.
- [x] Add file and symbol root selection.
- [x] Add file/symbol profile-specific Quick Pick actions.
- [x] Add CMake target and process-impact path display.
- [x] Link impacted nodes with source paths to VS Code source navigation.
- [x] Query native graph-impact CLI and parse evidence deterministically.

- [ ] Add dependency, inheritance, and call-hierarchy views.
- [x] Add an interactive two-level HTML graph visualization; broader graph navigation remains planned.
- [ ] Add dependency navigation.
- [x] Add an impact command and results view.
- [x] Link impact results with source paths to source locations.
- [x] Present impact evidence status and report limitations.

## Phase 11 - Incremental Analysis and Performance

### Phase 11.1 - File-system watcher

Status: Completed for watcher retention and full-scan fallback.

- [x] Integrate file-system watchers.
- [x] Debounce create/change/delete events.
- [x] Exclude generated, dependency, and index directories.
- [x] Reuse the existing analysis command and duplicate-run guard.

### Remaining Phase 11 tasks
- [x] Measure synthetic 1,000- and 2,000-file workspace behavior; these observations are not performance guarantees.
- [x] Remove stale indexed files and their dependent records on clean scans; retain last-good records on warning scans.
- [x] Rebuild supported cross-file relationships after clean scans.
- [x] Guard duplicate analyses in the extension; independently concurrent engine processes remain unverified.
- [ ] Verify cancellation and watcher recovery end to end in VS Code.
- [ ] Verify large, heterogeneous and Release workloads and address measured bottlenecks when justified.
- [ ] Separately verify and restore watcher-triggered native incremental mode.

### Phase 11.2 - Affected-file incremental reanalysis

Status: Native CLI completed for focused cases; watcher-triggered incremental integration remains planned.

- [x] Add a native `--incremental <workspace> <relative-path> ...` mode.
- [x] Process supplied changed paths and remove supplied deleted paths.
- [x] Skip savepoints/parsing for unaffected existing files.
- [x] Preserve full stale cleanup and cross-file relationship rebuilding.
- [x] Emit incremental and affected-path fields in analysis JSON.
- [ ] Restore watcher-triggered native incremental mode only after baseline and recovery risks are resolved.

### Phase 11.2a - Watcher event retention and full-scan fallback

Status: Completed.

Objective: retain debounced changes during active, failed, or cancelled scans; temporarily use full scans to avoid an unverified incremental baseline. Scope: `src/extension.ts`, `src/watcherScheduler.ts`, extension tests, and directly related documentation. Dependency: existing analysis command and duplicate-run guard. Acceptance: coalesce events, run a follow-up after active scans, retain failures without an automatic retry loop, clear state on workspace changes, and use full analysis for watcher events. Verify with extension tests, a fresh-index native fixture, and an interactive VS Code watcher check. Security: avoid new network access and keep pending paths session-local.

### Phase 11.2b - Native incremental correctness

Status: Completed for focused native cases. Baseline detection, Windows path normalization/migration, deletion/error recovery, and interrupted-run fallback are covered by isolated integration tests. Watcher-triggered incremental scans remain disabled pending a separate end-to-end change. The caller must supply all changes since the baseline.

### Phase 11.3a - Synthetic performance baseline

Status: Completed. A reproducible synthetic C++ workspace benchmark validates index and graph results and reports end-to-end initial, unchanged, hash-verified, incremental, explorer and graph timings. See `progress.md` for measured results and limitations. No optimization was justified by the current evidence.

### Phase 11.3b - Real interruption and recovery

Status: Completed for an isolated Windows write-lock fixture. The test stops its own engine process, checks SQLite integrity and last committed data, and verifies a subsequent full-fallback recovery. Existing project metadata now updates in the scan transaction. VS Code cancellation and other interruption boundaries were not verified.

### Phase 11.3c - VS Code cancellation and watcher recovery

Status: In Progress. Five isolated Windows extension-host tests passed with a real engine, real watcher events and an injected VS Code cancellation token, including pre-cancellation and simulated termination failures. The user was unable to perform the requested actual Cancel-button check, which remains pending. Watcher-triggered incremental mode remains disabled.

## Phase 12 - Testing, Reliability, and Release

- [ ] Expand unit and integration test coverage.
- [ ] Test multiple supported languages in one workspace.
- [ ] Test large projects and long paths.
- [ ] Test Windows paths and Unicode paths.
- [ ] Test inaccessible/corrupted files.
- [ ] Test interrupted and cancelled analysis.
- [ ] Improve structured logging and diagnostics.
- [x] Add Windows x64 VSIX packaging and release configuration; local isolated smoke test passed.
- [x] Add installation and usage documentation, including Analyze Workspace first.
- [ ] Test the VSIX on a clean Windows x64 computer, including Visual C++ runtime, analysis, watcher, HTML export, and offline navigation.
- [ ] Review native redistribution and dependency risks, then publish only after explicit authorization.
- [ ] Prepare signed/release build instructions where applicable.

---

# 10. Known Limitations

The following limitations are intentional and must remain visible:

- C parsing covers `.c`; `.h` files continue through C++.
- C++ call resolution is limited to explicitly qualified names and unambiguous argument counts.
- Symbol references cover explicitly qualified identifiers inside C++ function bodies.
- Declaration/definition matching is textual/conservative, not compiler semantic matching.
- Include resolution does not execute macros or evaluate preprocessor branches.
- TypeScript, JavaScript, Python, Java, Go, C#, Rust, PHP, Perl, Ruby, Shell, and PowerShell call sites are currently not resolved to `CALLS` relationships.
- Module/import resolution is mostly workspace-local and syntactic.
- CMake parsing does not execute CMake or generally evaluate variables, conditions, toolchains, macros, or generator expressions; the documented constant `$<1:literal-path>` artifact form is a narrow exception.
- Static build and launch records do not prove commands ran or outputs exist.
- Process I/O records do not prove runtime reads/writes.
- Impact reports describe indexed static relationships only.
- Graph and impact CLI queries open the existing database read-only.
- The project overview is session-scoped and not restored from SQLite.
- File/symbol exploration, impact views, watchers and interactive HTML dependency export exist; broader graph visualization and dependency/call hierarchy navigation remain planned.
- Watchers currently invoke full scans and keep pending events only in memory. Native incremental callers must supply all changes since the verified baseline.
- Windows case-sensitive directories, symlink races, independent concurrent native processes, power loss, and interactive cancellation recovery remain unverified.
- HTML reports embed the complete indexed graph, paths and names; review before sharing. Large Mermaid graphs can exhaust rendering resources.
- The project uses the MIT license; third-party components have their own notices. No contribution policy is defined.
- The VSIX is limited to Windows x64 and was built with a preview MSVC compiler; a compatible Visual C++ runtime and clean-computer validation are required. No Marketplace upload has occurred.

---

# 11. Development and Verification Commands

## Build and test native engine

From the repository root:

```powershell
cmake --build engine\build --config Debug
ctest --test-dir engine\build -C Debug --output-on-failure
```

Build selected targets:

```powershell
cmake --build engine\build --config Debug --target codescope-engine codescope-graph-cli-test codescope-engine-index-test
```

Run the parser harness:

```powershell
engine\build\Debug\codescope-parser-test.exe engine\tests\bank_sample.cpp
```

## Build and test extension

```powershell
npm install
npm test
npm run compile
npm run lint
```

`npm test` runs test compilation, webpack compilation, ESLint, and the VS Code test runner. It requires an environment capable of launching VS Code.

## Native workspace indexing

```powershell
engine\build\Debug\codescope-engine.exe <workspace-path>
engine\build\Debug\codescope-engine.exe --verify-hashes <workspace-path>
engine\build\Debug\codescope-engine.exe --incremental <workspace-path> <relative-file-path> [additional-relative-file-paths...]
```

The engine writes `.codescope\index.db` inside the workspace. An incremental caller must provide all changed paths, including deletions, since its last verified baseline; the JSON `incrementalFallback` field identifies a full fallback.

## Synthetic performance benchmark

```powershell
node engine\tests\benchmark_workspace.cjs engine\build\Debug\codescope-engine.exe 1000
```

The benchmark generates an isolated temporary workspace of 2-5,000 small C++ files, validates the resulting index and graph, and reports timings. It does not scan a user project. Forced termination can leave the temporary fixture behind.

## Graph and impact CLI

```powershell
engine\build\Debug\codescope-engine.exe --explore <workspace>
engine\build\Debug\codescope-engine.exe --graph-snapshot <workspace>
engine\build\Debug\codescope-engine.exe --graph-traverse <workspace> <root-id> <outgoing|incoming> <max-depth> <max-nodes> <max-edges> <node-types|-> <edge-kinds|->
engine\build\Debug\codescope-engine.exe --graph-path <workspace> <source-id> <target-id> <outgoing|incoming> <max-depth> <max-nodes> <max-edges> <node-types|-> <edge-kinds|->
engine\build\Debug\codescope-engine.exe --graph-cycles <workspace> <max-nodes> <max-edges> <node-types|-> <edge-kinds|->
engine\build\Debug\codescope-engine.exe --graph-impact <workspace> <root-id> <max-depth> <max-nodes> <max-edges> <node-types|-> <edge-kinds|->
engine\build\Debug\codescope-engine.exe --graph-impact <workspace> <root-id> <file-dependents|symbol-dependents|callers|subclasses|build-targets|process-impact> <max-depth> <max-nodes> <max-edges>
```

CLI limits must be positive except that graph traversal depth may be zero. Filters are comma-delimited and case-sensitive. Use `-` to disable a filter.

Queries emit one JSON object on stdout and keep diagnostics on stderr.

---

# 12. Working Instructions

## Copilot must

- Read this file before proposing major changes.
- Inspect the current project structure and relevant source files.
- Preserve existing architecture and public behavior.
- Reuse existing helpers and types.
- Prefer minimal, testable changes.
- Explain the implementation and affected files before substantial edits.
- Use C++20 and MSVC-compatible code.
- Use RAII and appropriate error handling.
- Use prepared SQLite statements.
- Use transactions/savepoints for related database changes.
- Use stable deterministic IDs.
- Use Tree-sitter syntax-aware node types from actual vendored grammars.
- Keep the C++ engine independent of VS Code APIs.
- Keep the TypeScript extension responsible for UI and orchestration.
- Add focused tests for every behavior change.
- Report exact build and test commands.
- Update this plan and `progress.md` only after verification.

## Copilot must not

- Replace the architecture without explicit approval.
- Delete working code merely to simplify an implementation.
- Invent APIs or Tree-sitter node types.
- Store relationship endpoints using ambiguous names when IDs are available.
- Scan `.codescope`, `node_modules`, build directories, or ignored dependency areas.
- Recalculate SHA-256 hashes unnecessarily.
- Introduce duplicate database records.
- Ignore deleted files or stale entities.
- Silently swallow parser or database errors.
- Implement several languages or unrelated milestones simultaneously.
- Claim complete semantic or runtime analysis for static observations.
- Execute CMake, build tools, scripts, or binaries as part of indexing.

---

# 13. Development Approach

For every feature:

1. Read the requirement and relevant current implementation.
2. Inspect the exact affected files and tests.
3. Identify dependencies and compatibility constraints.
4. Implement the smallest complete milestone.
5. Compile the native engine or extension.
6. Run focused tests.
7. Run integration tests and inspect failures.
8. Verify unrelated existing functionality still passes.
9. Update requirements and documentation.
10. Update the roadmap and progress record.
11. Report exact verification evidence and remaining limitations.

Prefer reviewable changes over broad rewrites.

---

# 14. Definition of Done

The project is complete when a developer can:

- Open a supported project in VS Code.
- Run analysis successfully.
- Build a persistent SQLite index.
- Explore files and symbols.
- Navigate dependencies and relationships.
- Understand build and process declarations.
- Identify direct and transitive indexed impacts.
- Navigate results to source code.
- Reanalyze changes incrementally.
- Cancel or recover from analysis safely.
- Receive actionable diagnostics for incomplete or failed analysis.
- Work across supported languages through one unified graph.
- Package and install a documented extension release.

The final result must be a reliable, extensible code-intelligence platform, not only a collection of source parsers.

---

# 15. Immediate Next Action

Test the Windows x64 VSIX on a clean second computer before publication. Verify VS Code installation, Visual C++ runtime compatibility, initial analysis, watcher behavior, HTML export and offline interaction. Do not publish without explicit authorization. The separate Phase 11.3c interactive cancellation check below also remains outstanding.

Finish Phase 11.3c VS Code cancellation and watcher recovery verification; do not restore watcher-triggered incremental scans without separate end-to-end verification.

Objective: verify cancellation reporting, child-process termination, retained watcher events and eventual recovery with the existing full-scan watcher policy. Dependencies: completed Phase 11.2a scheduling and Phase 11.3b native recovery. Relevant files: `src/extension.ts`, `src/watcherScheduler.ts`, `src/test/extension.test.ts`, and the native index integration tests.

Acceptance: a cancelled run is reported as cancelled rather than successful; its child exits and duplicate-run guard is released; watcher events remain queued across cancellation or a busy run; a later eligible retry completes and the isolated index reflects all changes. No watcher incremental integration, unrelated UI, or performance optimization belongs in this milestone.

1. Automated isolated extension-host verification and the regular extension suite passed; see `progress.md` for exact results.
2. When the user is able, exercise the actual VS Code Cancel button, retained-work warning, and subsequent watcher retry in a separate synthetic workspace.
3. Record the user's outcome, resolve any issue within this milestone, update the project documentation, and stop.

For the pending manual check, create a uniquely named temporary workspace in PowerShell:

```powershell
$fixture = Join-Path $env:TEMP ('codescope-manual-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $fixture | Out-Null
1..1200 | ForEach-Object { Set-Content -LiteralPath (Join-Path $fixture "seed$_.cpp") -Value "int seed$_() { return $_; }" -Encoding ascii }
Write-Host $fixture
```

In the extension development host (F5 from this repository), open the printed folder and select the CodeScope activity-bar icon. Create `trigger.cpp` with `int trigger() { return 1; }`. Once the watcher starts analysis, create `during.cpp` with `int during() { return 2; }` and click the analysis notification's Cancel button before completion. Confirm the cancellation and retained-changes warning. Create `retry.cpp` with `int retry() { return 3; }`; after automatic analysis succeeds, confirm all three files and symbols in Files and Symbols. If the first scan finishes too quickly, repeat in a fresh synthetic folder. The user may remove the temporary folder afterward. Do not test against an existing project index.
