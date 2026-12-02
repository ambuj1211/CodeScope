# Project progress

Overall status: A Windows x64 VSIX candidate was locally installed and smoke-tested; a clean second-computer test and Marketplace publication remain pending. Phase 11.3c automated VS Code cancellation and watcher recovery tests pass; interactive Cancel-button verification remains pending. Watcher-triggered scans remain full scans.

Current milestone: Phase 12 - Windows x64 release preparation - In Progress, pending clean-computer validation and release review. Phase 11.3c also remains In Progress.
Next action: Test the VSIX on a clean Windows x64 computer and review runtime compatibility before any Marketplace upload; complete the Phase 11.3c interactive cancellation check separately.

## Current milestone record - 2026-11-28: Windows x64 VSIX preparation

- Objective: prepare a local release candidate for publisher `BrilliantAmbuj` with a Release engine and a restrictive package allowlist; do not publish without authorization.
- Changed: `package.json`, `.vscodeignore`, `LICENSE`, `scripts/prepare-release.cjs`, `README.md`, `requirement.md`, `architecture.md`, `security_checks.md`, `project_plan.md`, and this file.
- `vsce package --target win32-x64 --no-dependencies --allow-missing-repository --no-rewrite-relative-links` succeeded. The actual archive contained 31 entries, including the Release executable, SQLite/OpenSSL DLLs, bundled Mermaid notices, all 14 grammar licenses, and three vcpkg license notices; it contained no `.codescope` index, Debug build, PDB, or source map. The archive identity was `BrilliantAmbuj.codescope` version `0.0.1`, target `win32-x64`, with MIT project license.
- The extracted engine scanned a synthetic three-file C++ workspace and returned the expected files, symbols and include relationship via `--explore` and `--graph-snapshot`. VS Code installed the VSIX in an isolated profile, then an extension-host test loaded that installed copy and successfully ran Analyze Workspace and exported HTML for a synthetic project. An initial host-test fixture placed outside the extension API context could not intercept the save dialog; placing it inside the isolated installed copy fixed the test. This is not a clean-machine test.
- Candidate: `codescope-win32-x64-final.vsix`, SHA-256 `3D941213849B9BBFA2B20AB3BFAC0BDD6DC71B5FB5C7D6E7986529F4153DE295`. After updating the README, the final package was rebuilt; all 31 entry names and the bytes of every entry except the updated README matched the locally tested package.
- `npm test` passed 21 tests with two isolated-fixture placeholders skipped, plus TypeScript compilation, webpack, and ESLint. Production packaging passed with three Mermaid bundle-size warnings. The native Release build used MSVC 14.53.36930 Preview; a compatible Visual C++ x64 runtime is required and clean-machine/runtime compatibility remains unverified. Earlier `npm audit` found six moderate development-tool advisories; comprehensive bundled dependency and native redistributability reviews remain open.
- Status: In Progress. No Marketplace upload, clean-laptop test, signing, or final release review was performed. Phase 11.3c's actual Cancel-button test is still pending.

## Current milestone record - 2026-11-28: Interactive HTML dependency visualization

- Objective: replace the Markdown export with a self-contained offline HTML/Mermaid visualization, with a project overview and a one-hop focused file view (FR-054). This user-requested work does not resolve or expand Phase 11.3c.
- Changed: `src/extension.ts`, `src/relationshipReport.ts`, `src/relationshipGraph.ts`, `src/relationshipHtml.ts`, `src/relationshipWebview.ts`, `src/test/extension.test.ts`, `src/test/relationshipExport.test.ts`, `src/test/run-cancellation-test.cjs`, `package.json`, `package-lock.json`, `tsconfig.json`, `webpack.config.js`, `README.md`, `requirement.md`, `architecture.md`, `security_checks.md`, `project_plan.md`, and this file.
- The existing command saves local `.html` with replacement confirmation; the standalone file embeds Mermaid, while the webview loads the local extension bundle to avoid oversized inline content. Both include the same graph and third-party license notices. Overview includes projected indexed file/target relationships; focus includes all symbols in the selected file and symbol edges incident to them, including direct incoming and outgoing external symbols but no external-to-external expansion. Mermaid labels and embedded JSON are escaped, CSP restricts scripts, and Mermaid strict mode is enabled.
- Verification: `npm run test:relationship` passed one isolated Windows extension-host test that indexed synthetic files, saved HTML, rendered a real webview and selected a file. `npm test` passed 21 tests, TypeScript, webpack and ESLint; two isolated-fixture placeholders were intentionally skipped. A local browser opened the standalone HTML with HTTP(S) blocked and verified overview, keyboard selection, internal and direct-external symbols, absence of an unrelated external symbol, and Back navigation. An initial browser test exposed a Mermaid SVG ID mismatch, corrected before retesting. Webview tests initially timed out with Electron errors when the large JavaScript bundle was inlined; a minimal webview control passed. Switching the webview to its local bundled script resolved the tested failure without changing the self-contained HTML export.
- `npm run package` passed with three webpack performance warnings for the 5.2 MiB production Mermaid bundle; `node src\test\run-cancellation-test.cjs "Interactive relationship export"` then passed against that production bundle. Native CTest was not rerun because native code did not change.
- Security: isolated fixture only, no live project index; CSP and escaping tests ran. `npm audit` reported six moderate development-tool advisories through `@vscode/test-cli` with no npm-reported fix. `npm audit --omit=dev` reported zero but does not assess bundled Mermaid, which is a dev dependency. Broad XSS, dependency, symlink/replacement-race, and large-graph denial-of-service reviews remain unassessed.
- Limitations: the HTML contains the complete graph, may include sensitive paths/names, and can be large or slow to render. Relationships reflect indexed static evidence only; many language call sites are unresolved. Actual interactive Cancel-button verification for Phase 11.3c remains pending.
- Status: Completed for the user-requested HTML export. Next action: resume Phase 11.3c interactive cancellation verification when the user is able.

## Current milestone record - 2026-11-28: VS Code cancellation and watcher recovery

- Objective: FR-049 and FR-052; verify cancellation, process lifetime, watcher retention and retry with full watcher scans.
- Changed: `src/extension.ts`, `src/test/cancellation.test.ts`, `src/test/run-cancellation-test.cjs`, `.vscode-test.mjs`, `package.json`, `README.md`, `requirement.md`, `architecture.md`, `security_checks.md`, `project_plan.md`, and this file.
- Cancellation handles an already-cancelled token, reports failed process termination instead of successful cancellation, and retains the run guard until the child closes. Termination failures are logged and reported once. Watcher behavior remains unchanged.
- Verification: `npm run test:cancellation` passed 5 isolated Windows VS Code extension-host tests. Real watcher events and a real engine exercised cancellation, a busy request, retained-work warning, paused retry, a later successful full scan, and the expected three files and symbols in `--explore`. Tests also cover a pre-cancelled token and simulated `kill()` false, throw, and asynchronous error cases with the guard held until exit. Initial fixture setup attempts failed due to Windows drive-letter case and a test spy descriptor; both were corrected before the successful run.
- `npm test` passed 19 tests, TypeScript compilation, webpack, and ESLint; one isolated-fixture integration placeholder was intentionally skipped because the dedicated command was not used. Native CTest was not rerun because native code was unchanged.
- Security: the integration runner creates a unique synthetic temporary workspace and profile, uses exclusive creation for test files, checks the active workspace and fixture before writing, and cleans only its own generated directory. Cancellation targets the child spawned by the test extension. Forced interruption can leave the temporary directory behind. Other operating systems, concurrent engines, symlink races, broad security and dependency audits remain unassessed.
- Limitations: the test injects a real VS Code cancellation token rather than clicking the notification's Cancel button; the actual interactive button and notification UX remain unverified. The user was unable to perform the requested interactive check. Timing depends on a sufficiently long-running engine scan. Watcher events remain in memory and watcher scans remain full scans.
- Status: In Progress, awaiting interactive verification. Exact next action: when available, have the user verify the real Cancel button and watcher retry in a fresh synthetic workspace as described in `project_plan.md`; record the result before marking this milestone complete.

## Current milestone record - 2026-11-28: Real interrupted-analysis recovery

- Objective: FR-053; interrupt an actual analysis in an isolated workspace while it holds a SQLite write lock, verify persisted state and integrity, and verify recovery. Existing VS Code cancellation and watcher integration were not changed.
- Changed: `engine/src/main.cpp`, `engine/tests/engine_index_test.cpp`, `README.md`, `requirement.md`, `architecture.md`, `security_checks.md`, `project_plan.md`, and this file.
- Fixed existing-project metadata being updated before the scan transaction: project name and update timestamp now commit with the scan instead. A newly created project row and the `running` analysis record are still created before the scan transaction.
- The native test starts its own engine process, observes a persisted `running` record and SQLite write lock, terminates only that process, and checks SQLite integrity, foreign keys, last committed files/symbols and project metadata. An incremental request then falls back to a clean full scan and indexes a changed file, a new file and a deletion, including changes omitted from the request.
- Verification: the first targeted run failed on the pre-fix implementation; after the fix, `ctest --test-dir engine\build -C Debug -R '^engine-symbol-sqlite-integration$' --repeat until-fail:3 --output-on-failure` passed three times. Following the final assertion update, `cmake --build engine\build --config Debug` passed and full CTest passed 27/27. `npm test` passed 19 tests plus TypeScript, webpack and ESLint.
- Security: the termination test targets only the process it spawned and uses a synthetic temporary workspace, not a live index. SQLite integrity and foreign-key checks passed after termination and after recovery. Unexpected OS termination at other phases, power loss, independent concurrent engines, and a broad security/dependency audit remain unassessed.
- Limitations: the test verifies a Windows `--verify-hashes` process terminated while holding a write lock, not every possible instruction or commit boundary. It does not exercise the VS Code cancel button, watcher retry UI, or other operating systems.
- Status: Completed for the native interruption fixture. Exact next action: Phase 11.3c VS Code cancellation and watcher recovery verification; do not restore watcher-triggered incremental scans without separate end-to-end verification.

## Current milestone record - 2026-11-28: Synthetic performance baseline

- Objective: measure repeatable full, unchanged, hash-verified, affected-file, explorer and graph workloads with verified output. Phase 11.3 was split so actual process interruption and recovery can be independently verified in Phase 11.3b.
- Changed: `engine/tests/benchmark_workspace.cjs`, `README.md`, `requirement.md`, `architecture.md`, `security_checks.md`, `project_plan.md`, and this file. No production optimization was made: the measurements identify first-read hashing as significant, but do not establish its underlying cause or justify a safe change.
- On the Windows x64 Debug build, AMD Ryzen 7 7840HS, 1,000 synthetic C++ files with 999 include edges, three end-to-end runs measured initial scans 8,838-9,055 ms, unchanged scans 1,418-1,433 ms, hash-verified scans 1,738-1,840 ms, one-file incremental scans 1,099-1,129 ms, explorer queries 79-90 ms, and full-chain graph traversal 259-280 ms. One 2,000-file run measured 19,886, 2,873, 3,611, 2,247, 125, and 537 ms respectively. These are local observations, not guarantees; generated files are small and do not represent every language or project.
- Temporary diagnostic instrumentation in a separate 1,000-file run measured roughly 4,477 ms hashing newly discovered files, 584 ms reading/parsing source, 1,320 ms parse-result persistence and 1,078 ms file-metadata persistence. The instrumentation was removed and the production engine rebuilt; these timings are not independent attribution of every scan cost and may include I/O and instrumentation effects.
- Verification: `node engine\tests\benchmark_workspace.cjs engine\build\Debug\codescope-engine.exe 3`, three runs with `1000`, and one run with `2000` passed exact file/symbol counts, changed-symbol replacement, scan modes and non-truncated full-chain graph results. `node --check` passed; invalid count and failing-engine cases were rejected, and the failing-engine fixture was cleaned. Native Debug build passed, `ctest --test-dir engine\build -C Debug --output-on-failure` passed 27/27, and `npm test` passed 19 tests plus TypeScript, webpack and ESLint.
- Security: the benchmark uses synthetic data, creates a uniquely named temporary workspace, invokes only the executable supplied by the user without a shell, limits its generated file count, and cleans the generated directory on normal success or failure. Forced termination can leave it behind. No real project index was used; resource exhaustion, concurrent independent engines, and a broad security/dependency review remain unassessed.
- Limitations: no performance threshold or release-build claim; no real cancellation, process kill, crash recovery, larger-than-2,000 workload, heterogeneous language workload, or user-facing watcher incremental integration was tested.
- Status: Completed for the benchmarking submilestone. Exact next action: Phase 11.3b real interrupted-analysis and recovery verification, using isolated fixtures and targeting only the test process.

## Current milestone record - 2026-11-28: Native incremental recovery

- Objective: FR-053; establish a clean baseline before incremental processing, validate and normalize affected paths, preserve last-good records on errors, and recover after interrupted scans. Automatic watchers remain on full scans.
- Changed: `engine/src/main.cpp`, `engine/tests/engine_index_test.cpp`, `README.md`, `requirement.md`, `architecture.md`, `security_checks.md`, `project_plan.md`, and this file.
- Schema v11 records scan trust and mode; ordinary metadata-reusing full scans are unverified, and unverified, legacy, warning, missing, or running baselines trigger a fully hash-verified full scan. Affected files are hashed even when their metadata is unchanged. Successful scan completion and project timestamp commit with the index; deletions are deferred if indexing reports errors.
- Windows legacy backslash paths are normalized transactionally while preserving file IDs. Conflicting case-insensitive paths fail instead of merging records. Empty, absolute, escaping and existing-directory affected paths are rejected before opening the index.
- Verification: `cmake --build engine\build --config Debug` passed; `ctest --test-dir engine\build -C Debug --output-on-failure` passed 27/27; `npm test` passed 19 tests plus TypeScript, webpack and ESLint. An isolated CLI fixture parsed JSON and verified `incremental`, `incrementalFallback`, and `affectedFiles` for fresh fallback, incremental, normal full, unverified fallback, and hash-verified baseline scans.
- Native integration tests cover a fresh baseline, v10 migration and legacy fallback, unverified ordinary full scans, create/change/delete, equal-size/equal-timestamp changes, malformed-source and deletion recovery, simulated interrupted runs, path migration and collision preservation, Windows case matching, and invalid path rejection.
- Security: inspected and tested lexical workspace boundaries and validation before index access; symlink races, broad filesystem traversal, dependency audits, and concurrent independent engine processes remain unassessed. No live project index was used for these tests.
- Limitations: callers must supply every changed path since the clean baseline; ordinary full scans still reuse unchanged metadata unless hash verification is requested. Windows path comparison assumes case-insensitive paths. Watcher queues remain in-memory and watcher scans remain full scans. No real process-kill/cancellation or large-workspace test was performed.
- Status: Completed for this milestone's focused acceptance cases. Exact next action: Phase 11.3 large-workspace performance and recovery verification; restoring watcher incremental mode requires a separate end-to-end change and verification.

## Current milestone record - 2026-11-28: Watcher event retention

- Objective: FR-052; retain events during active scans and failed automatic runs, and temporarily use full watcher scans so a missing incremental baseline does not omit unrelated files. Scope: watcher scheduling and its direct analysis-command integration.
- Changed: `src/watcherScheduler.ts`, `src/extension.ts`, `src/test/extension.test.ts`, `README.md`, `requirement.md`, `architecture.md`, `security_checks.md`, `project_plan.md`, and this file.
- `npm test` passed 19 extension tests, TypeScript compilation, webpack, and ESLint. Focused scheduler tests cover busy analysis and dispatch races, events during runs, retained failures, no immediate retry loop, workspace reset, and scheduled resumption.
- A temporary isolated fresh-workspace fixture exercised the scheduler with the real native engine: two events around an active run produced two clean full scans and both source files appeared in `--explore`. The fixture was removed. The user confirmed in VS Code that automatic analysis ran and both test files appeared; an interactive overlap test was not specifically confirmed.
- Security: inspected existing workspace-relative and ignored-path filtering and use of the existing full scan without path arguments; no new dependencies or network. Broad security review and full-scan resource limits remain unassessed.
- Limitations: pending events are in memory and reset on workspace change or extension restart; failures pause automatic retry until another event or manual scan. Full scans may be slower. Native `--incremental` still has baseline, path migration, and deletion-on-error risks and must not be trusted as complete; no native behavior was changed.
- Status: Completed. Exact next action: Phase 11.2b native incremental baseline, Windows path migration, and deletion/error recovery, with focused integration tests.

## Current milestone record - 2026-11-28: Indexed relationship report

- Objective: FR-054; export indexed inter-file and executable/library target evidence to a user-selected Markdown file. Project cross-file symbol relationships to files and omit intra-file edges. Dependency: an existing workspace index. No AI or runtime behavior inference.
- Changed: `engine/src/main.cpp`, `engine/tests/graph_cli_test.cpp`, `src/relationshipReport.ts`, `src/extension.ts`, `src/test/extension.test.ts`, `package.json`, `README.md`, `requirement.md`, `architecture.md`, `security_checks.md`, and this file.
- Native Debug build passed. `ctest --test-dir engine\build -C Debug -R '^engine-unified-graph-cli$' --output-on-failure` passed 1/1 after fixing an initial snapshot argument dispatch crash. The initial selector `graph_cli` matched no tests; it was corrected.
- The user verified both the initial save/preview workflow and the inter-file projection, then requested one complete diagram without batching plus one flowchart per independent starting file. On 2026-11-28 the user confirmed that the final diagrams render and that cancel and replacement confirmation work.
- Final `npm test` passed 12 extension tests, TypeScript compilation, webpack, and ESLint, including a 101-edge unsplit overview, shared dependencies and cycles; the targeted native CLI test passed 1/1. The sample project's index contained 82 files/targets but zero projected dependencies: its 335 graph edges were containment, which is intentionally excluded. The final report generated one complete diagram plus 82 individual file diagrams and cannot invent missing cross-file, executable, or library links.
- Security: snapshot read-only behavior, absence of process arguments, text escaping, local `.md` selection, confirmation and exclusive new-file creation were inspected/tested as described in `security_checks.md`. General audit, replacement races and symlinks remain unassessed.
- Limitations: the report includes only indexed static evidence; unresolved relationships, Python calls, general cross-language calls, library links, runtime behavior and inferred architecture are absent. Large reports and Mermaid diagrams are unbounded in total size, and viewers may refuse diagrams exceeding their limits.
- Known prior risks: pending watcher events can be lost when an analysis is active; incremental scans may run without a full baseline; path normalization/migration and deletion-on-failure need targeted verification. Prior Phase 10.3/10.4 completeness claims also require reassessment.
- Status: Completed. Exact next action: investigate and test Phase 11 incremental correctness, including lost watcher events and baseline handling, before Phase 11.3 performance work. This invocation updated documentation only; tests were not rerun.

## Phase 10.2 handoff

Phase 10.2 is complete and should remain isolated from later exploration milestones:

- [x] Show analysis progress during workspace indexing.
- [x] Prevent duplicate concurrent analysis requests.
- [x] Add cancellation and consistently distinguish cancellation from success/failure.
- [x] Surface engine launch, protocol, and JSON failures in VS Code notifications and the output channel.
- [x] Preserve the clean overview during warning scans.
- [x] Preserve or clear overview state according to workspace changes and failed/cancelled runs.
- [x] Add focused TypeScript and extension tests.

Acceptance must preserve the working Phase 10.1 activity-bar overview and must not begin Phase 10.3 file/symbol exploration or Phase 10.4 graph/impact UI work in the same change.

## Current milestone record - 2026-11-28: Analysis interaction and diagnostics

- Implemented Phase 10.2 only.
- Added a cancellable notification progress session for workspace analysis.
- Added a single-active-run guard that rejects duplicate concurrent `codescope.analyzeWorkspace` requests.
- Added strict TypeScript validation of engine summary JSON.
- Added engine summary status and indexing-warning count fields to workspace scan output.
- Preserved the latest clean project overview when a scan returns `completed_with_errors`.
- Added output-channel and VS Code notification handling for cancellation, launch failure, non-zero exit, invalid JSON, warnings, and success.
- Added focused guard and summary-validation tests.
- Verification: native build passed; CTest passed 27/27; `npm test` passed 5 extension tests.
- Milestone status: Completed.
- Exact next action: Phase 10.3 - Add file and symbol exploration, counts, search, and source navigation.

| Milestone | Goal | Status | Verification |
|---|---|---|---|
| Phase 11.2a | Retain watcher changes and use a safe full-scan fallback. | Completed | 19 extension tests and fresh-index native fixture passed; user confirmed watcher analysis and indexed files. |
| Phase 11.2b | Repair native incremental baseline, paths, and recovery. | Completed | Native CTest 27/27, 19 extension tests, and isolated JSON contract checks passed; watcher incremental mode remains disabled. |
| Phase 11.3a | Establish repeatable synthetic workspace performance measurements. | Completed | Verified 3-, 1,000-, and 2,000-file fixtures; native CTest 27/27 and 19 extension tests passed. |
| Phase 11.3b | Verify real interrupted analysis and recovery. | Completed | Spawned-engine interruption with a SQLite write lock, integrity checks and recovery passed; native CTest 27/27 and 19 extension tests passed. |
| Phase 11.3c | Verify VS Code cancellation and watcher recovery. | In Progress | 5 isolated extension-host tests and 19 regular tests passed; actual Cancel-button interaction pending. |
| Interactive HTML visualization | Replace Markdown export with two-level offline HTML/Mermaid visualization. | Completed | Browser interaction, one isolated webview rendering and export test, and 21 regular tests passed. |
| Relationship report export | Export indexed file and build-target dependencies to Markdown with Mermaid diagrams. | Completed | Native CLI and projection tests passed; user confirmed final preview, cancel and replacement confirmation. |
| Phase 2 | Scan workspace files and update the local index incrementally. | Completed | Already marked complete in `project_plan.md`; native indexing integration remains passing in the full CTest suite. |
| Phase 3 | Complete and verify C++ symbol extraction and relationship persistence. | Completed | All Phase 3 functional and non-functional requirements are verified; native build passed and CTest passed 6/6. |
| Phase 4 | Add formal SQLite schema versioning and transactional migrations. | Completed | Legacy upgrade, record preservation, migration rollback, and newer-version rejection verified; native build passed and CTest passed 6/6. |
| Phase 5.1 | Extract, resolve, and persist C++ include dependencies. | Completed | Parser identity tests, schema v2 migration, workspace-bounded resolution, target deletion/recreation, and stale-record tests passed; native build and CTest passed 7/7. |
| Phase 5.2 | Extract and persist C++ call sites with caller symbol identities. | Completed | Direct/member call extraction, caller foreign keys, malformed-source rollback, v2-to-v3 migration, and stale-record replacement verified; native build and CTest passed 8/8. |
| Phase 5.3 | Resolve explicitly qualified call sites to unique indexed definitions. | Completed | Native build passed; CTest passed 8/8, including cross-file resolution, ambiguity rejection, malformed-source preservation, and stable relationship IDs. |
| Phase 5.4 | Add qualified symbol references and cross-file inheritance. | Completed | Native build passed; CTest passed 9/9, including parser extraction, v2-to-v4 migration, cross-file unique targets, ambiguity rejection, and stale-record refresh. |
| Phase 5.5 | Add graph queries, bounded traversal, and cycle detection. | Completed | Native build passed; CTest passed 10/10, including query bounds, missing symbols, cycles, and updated graph contents. CLI JSON responses were manually parsed and checked. |
| Phase 5.6 | Improve C++ semantic coverage. | Completed | Native build passed; CTest passed 11/11, including scoped/unscoped enums, aliases, template specializations, and deterministic IDs. |
| Phase 6.1 | Parse and persist C source symbols. | Completed | Native build passed; CTest passed 12/12, including C grammar fixtures and C workspace persistence for symbols, includes, and call sites. |
| Phase 6.2 | Parse and persist TypeScript and TSX symbols, dependencies, and call sites. | Completed | Native build passed; CTest passed 13/13, including TypeScript/TSX parser and workspace integration tests for symbol persistence, relative imports, repeat scans, and cross-language resolver isolation. |
| Phase 6.3 | Parse and persist JavaScript and JSX symbols, dependencies, and call sites. | Completed | Native build passed; CTest passed 14/14, including JavaScript/JSX parser and workspace integration tests for `.js`, `.jsx`, `.mjs`, `.cjs`, relative imports, call sites, and repeated scans. |
| Phase 6.4 | Parse and persist Python source and stub symbols, imports, and call sites. | Completed | Native build passed; CTest passed 15/15, including Python parser and workspace tests for `.py`, `.pyi`, relative imports, nested functions, calls, and repeated scans. |
| Phase 6.5 | Parse and persist Java symbols, package imports, and call sites. | Completed | Native Debug build passed; CTest passed 16/16, including Java parser overload/ID stability and Java workspace import resolution, call-site persistence, foreign keys, and repeat scans. |
| Phase 6.6 | Parse and persist Go symbols, package imports, and call sites. | Completed | Native Debug build passed; CTest passed 17/17, including Go parser extraction/ID stability and Go workspace package resolution, call-site persistence, foreign keys, and repeat scans. |
| Phase 6.7 | Parse and persist C# symbols, namespace imports, and call sites. | Completed | Native Debug build passed; CTest passed 18/18, including C# parser namespace/ID stability and C# workspace namespace resolution, call-site persistence, foreign keys, and repeat scans. |
| Phase 6.8 | Parse and persist Rust symbols, module/use dependencies, and call sites. | Completed | Native Debug build passed; CTest passed 19/19, including Rust parser extraction/ID stability and Rust workspace module resolution, call-site persistence, foreign keys, and repeat scans. |
| Phase 6.9 | Parse and persist PHP symbols, namespace imports, and call sites. | Completed | Native Debug build passed; CTest passed 20/20, including PHP parser identity/line-shift/syntax tests and PHP workspace import resolution, call-site persistence, foreign keys, and repeat scans. |
| Phase 6.10 | Parse and persist Perl symbols, dependencies, and call sites. | Completed | Native Debug build passed; CTest passed 21/21, including Perl package/class/role extraction, deterministic IDs, line-shift stability, static dependency resolution, call-site persistence, foreign keys, and repeat scans. |
| Phase 6.11 | Parse and persist Ruby symbols, require dependencies, and call sites. | Completed | Native Debug build passed; CTest passed 22/22, including Ruby module/class/method extraction, deterministic IDs, line-shift stability, bounded require resolution, call-site persistence, foreign keys, and repeat scans. |
| Phase 6.12 | Parse and persist Shell and PowerShell source. | Completed | Native Debug build passed; CTest passed 24/24, including Shell and PowerShell parser tests and workspace indexing for `.sh`, `.ps1`, `.psm1`, and `.psd1` with static relative dependency resolution, call sites, foreign keys, and repeat scans. |
| Phase 7.1 | Discover CMake configuration and persist statically declared targets and source paths. | Completed | Native Debug build passed; CTest passed 25/25, including CMake parser and SQLite workspace integration coverage for migration, nested configs, path bounds, stable IDs, malformed input preservation, cleanup, and foreign keys. |
| Phase 7.2a | Inventory direct static build-tool invocations in Shell, PowerShell, and Makefile-family files. | Completed | Native Debug build passed; CTest passed 26/26, including parser and workspace tests for direct command recognition, dynamic/wrapped-command rejection, schema v6 migration, deterministic line-shift IDs, and stale-record cleanup. |
| Phase 7.2b | Persist explicit static compiler output paths from build command files. | Completed | Native Debug build passed; CTest passed 26/26, including supported compiler output flags, path bounds, schema v7 migration, line-shift identity stability, and stale-record cleanup. |
| Phase 7.2c | Associate CMake targets with artifacts only when output paths are statically unambiguous. | Completed | Native Debug build passed; CTest passed 26/26, including schema v8 migration, exact unique output-path association, dynamic/conditional and duplicate-path rejection, workspace bounds, repeat/line-shift stability, stale cleanup, and foreign keys. |
| Phase 7.3a | Inventory direct static Shell/PowerShell launches of uniquely matched CMake executable targets. | Completed | Native Debug build passed; CTest passed 26/26, including schema v9 migration, parser and workspace launch coverage, exact target resolution, static argument storage, distinct IDs for repeated identical launches, line-shift identity stability, stale cleanup, and foreign keys. |
| Phase 7.3b | Relate statically declared process I/O to workspace files. | Completed | Native Debug build passed; CTest passed 26/26, including schema v10 migration, redirection and operand extraction, canonical path bounds, input/output linking, line-shift identity stability, stale cleanup, and foreign keys. |
| Phase 8.1 | Project core file and symbol entities into a deterministic typed graph snapshot. | Completed | Native Debug build passed; CTest passed 26/26, including graph snapshot tests for type-namespaced IDs, normalized paths, project isolation, resolved dependencies, containment and symbol edges, deterministic ordering, and duplicate normalized-path rejection. |
| Phase 8.2 | Project build and process records into the unified graph. | Completed | Native Debug build passed; CTest passed 26/26, including typed node/edge projection, selected-project endpoint filtering, unresolved links, normalized paths, and deterministic ordering. |
| Phase 8.3 | Add bounded traversal, filtering, path discovery, and cycle queries across unified entities. | Completed | Native Debug build passed; CTest passed 26/26, including cross-type forward/reverse paths, exact filters, depth/node/edge truncation, multi-node cycles, and self-loops. |
| Phase 8.4 | Expose graph queries through deterministic CLI serialization and validate performance. | Completed | Native Debug build passed; CTest passed 27/27, including all unified CLI commands, deterministic JSON, invalid-input handling, read-only database verification, and the 1,000-node performance baseline. |
| Phase 9.1 | Report bounded direct/transitive impacts through incoming unified graph relationships. | Completed | Native Debug build passed; full CTest passed 27/27, including direct/transitive classification, bounds, missing-root handling, determinism, and database read-only verification. |
| Phase 9.2a | Add named impact profiles with entity-specific relationship semantics. | Completed | Native Debug build passed; CTest passed 27/27, including file/symbol/caller/subclass profile behavior and rejection of mismatched root types. |
| Phase 9.2b | Distinguish unresolved or unavailable evidence from no indexed matches. | Completed | Native Debug build and full CTest passed 27/27; tests cover clean, incomplete, unavailable, legacy, and missing-root evidence states. |
| Phase 9.3a | Trace changed source files to affected statically declared CMake targets. | Completed | Native Debug build and full CTest passed 27/27; tests verify bounded paths, node order, original edge evidence, unresolved-source coverage, and CLI serialization. |
| Phase 9.3b | Trace affected executable targets to recorded process evidence. | Completed | Native Debug build and full CTest passed 27/27; tests verify deterministic launch/access paths, endpoint status, and depth/node/edge truncation. |
| Phase 10.1 | Add an activity-bar project overview for scan results. | Completed | `npm test` passed, including TypeScript compilation, webpack compilation, ESLint, and VS Code extension tests; the package manifest and activity icon also validated. |
| Phase 10.2 | Improve analysis interaction, progress, cancellation, and diagnostics. | Completed | Native build and CTest passed 27/27; `npm test` passed 5 extension tests. |
| Phase 10.3 | Add file and symbol exploration, counts, search, and navigation. | Completed | Native build and CTest passed 27/27; `npm test` passed 6 extension tests. |
| Phase 10.4 | Add relationship, graph, and impact exploration. | Completed | Native build and CTest passed 27/27; `npm test` passed 7 extension tests. |
| Phase 11.1 | Add workspace file-system watcher and ignored-path filtering. | Completed | Native build and CTest passed 27/27; `npm test` passed 8 extension tests. |
| Phase 11.2 | Add affected-file native incremental reanalysis. | Completed | Native build and CTest passed 27/27; incremental CLI and migration fixture verified. |

## Current milestone record - 2026-11-28: File-system watcher

- Implemented Phase 11.1 only.
- Added workspace create/change/delete watchers with a 750 ms debounce.
- Excluded `.codescope`, `.git`, `.vscode`, `.vscode-test`, dependencies, build, dist, output, target, virtual environment, and vendor paths.
- Reused `codescope.analyzeWorkspace`, the duplicate-run guard, cancellable progress, and native incremental hashing.
- Verification: native CTest passed 27/27; `npm test` passed 8 extension tests.
- Milestone status: Completed.
- Exact next action: Phase 11.2 - Add a more direct affected-file reanalysis path while preserving cross-file relationship rebuilding.

## Current milestone record - 2026-11-28: Affected-file incremental reanalysis

- Implemented Phase 11.2 only.
- Added native `--incremental <workspace> <relative-path> ...` processing.
- Supplied deleted paths are removed; existing affected paths are parsed through their existing savepoints.
- Unaffected files are marked seen and skip savepoint/parse work.
- Stale cleanup and cross-file relationship rebuild behavior remains transactional.
- Analysis JSON reports `incremental` and `affectedFiles`.
- Watcher events pass relative paths to the duplicate-protected analysis command.
- Verification: native build passed; CTest passed 27/27; incremental live scan passed and `npm test` passed 8 extension tests.
- Milestone status: Completed.
- Exact next action: Phase 11.3 - large-workspace performance, recovery, and cancellation verification.

## Current milestone record - 2026-11-28: File and symbol exploration

- Implemented Phase 10.3 only.
- Added a read-only native `--explore <workspace>` JSON command for indexed files and symbols.
- Added a `Files and Symbols` activity-bar tree with file counts, language labels, symbol counts, and kind grouping.
- Added `CodeScope: Search Indexed Symbols` and source-location navigation through VS Code editors.
- Added refresh after successful and warning analysis runs.
- Added strict explorer JSON validation and focused extension tests.
- Native build passed; CTest passed 27/27.
- `npm test` passed 6 extension tests.
- Milestone status: Completed.
- Exact next action: Phase 10.4 - Add relationship, graph, and impact exploration.

## Current milestone record - 2026-11-28: Relationship and impact exploration

- Implemented Phase 10.4 only.
- Added a `Relationships and Impact` activity-bar view backed by native `--graph-impact` JSON.
- Added file/symbol root selection and profile-specific file/symbol choices.
- Displayed direct and indirect dependents, relationship evidence, evidence coverage, CMake target paths, and process paths.
- Added source navigation for impacted nodes that expose workspace paths.
- Added strict impact JSON validation and focused extension tests.
- Verification: native build passed; CTest passed 27/27; `npm test` passed 7 extension tests.
- Milestone status: Completed.
- Exact next action: Phase 11 - Integrate incremental file-system watching and affected-file reanalysis.

## Current milestone record - 2026-11-28: Activity bar project overview

- Implemented Phase 10.1 only. Added the CodeScope activity-bar container and Project Overview tree, with an Analyze Workspace title action.
- The view shows an actionable analysis prompt before a successful scan. After analysis, it displays the project name, file totals, unknown-file count, and alphabetically ordered language counts. It refreshes on scan success and clears when workspace folders change.
- Updated the UI roadmap into Phase 10.1 through Phase 10.4. Symbol counts and explorers, analysis progress/cancellation/diagnostics, and graph/impact views remain planned for later milestones.
- Files changed: `package.json`, `resources/codescope.svg`, `src/extension.ts`, `src/projectOverview.ts`, `src/test/extension.test.ts`, `README.md`, `requirement.md`, `architecture.md`, `project_plan.md`, `security_checks.md`, and `progress.md`.
- Requirements completed: FR-048.
- Verification executed:
  - `npm test` - passed; TypeScript test compilation, webpack compile, ESLint, and VS Code test runner exited successfully.
  - Parsed `package.json` and `resources/codescope.svg` successfully.
- Security checks: The overview uses VS Code tree items, not a webview, and displays only native-engine summary fields. No new dependencies or external network access were added. Broader security and dependency audits remain unassessed.
- Known limitations: The overview summary is held in memory and resets when the extension restarts; it does not read the previous summary from SQLite. It does not yet show symbol counts or exploration views.
- Milestone status: Completed.
- Exact next action: Phase 10.2 - Add analysis progress, cancellation, duplicate-run handling, and actionable diagnostics.

## Milestone record - 2026-11-28: Downstream process impact paths

- Implemented Phase 9.3b only. Added the `process-impact` profile for a `FILE` root. It follows resolved CMake source declarations to affected targets, then incoming `LAUNCHES_TARGET` relationships to recorded process launches.
- Added `processPaths` containing a bounded path for each affected launch and its declared process-file accesses. Paths include ordered nodes and original edge evidence; resolved access links include their indexed `FILE` node. Access links without an indexed same-project file are labeled `unresolved`; links omitted by depth/node/edge limits are labeled `truncated`. Overall query truncation is reported.
- Added project-wide `unresolvedProcessFileAccesses` evidence for process-impact queries. Unresolved target-source and process-file-access evidence marks coverage `incomplete`. Process arguments are not emitted.
- Updated the Phase 9.3 roadmap and requirements; Phase 9 is complete. The next milestone is the VS Code UI.
- Files changed: `engine/src/graph_queries.hpp`, `engine/src/graph_queries.cpp`, `engine/src/main.cpp`, `engine/tests/graph_queries_test.cpp`, `engine/tests/graph_cli_test.cpp`, `README.md`, `requirement.md`, `architecture.md`, `project_plan.md`, `security_checks.md`, and `progress.md`.
- Requirements completed: FR-047.
- Verification executed:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 27/27.
- Security checks: The profile uses fixed filters, validates a `FILE` root, executes no scripts or binaries, and reads the database in the existing read-only transaction. Tests cover deterministic output, cross-project and unresolved endpoints, query bounds, and omission of process arguments. Broader security and dependency audits remain unassessed.
- Known limitations: The profile reports only indexed static target launches and declared process file accesses. It does not establish that a process runs or accesses a file at runtime. Unresolved access counts are project-wide, and launcher scripts are not interpreted as runtime execution evidence.
- Milestone status: Completed.
- Exact next action: Phase 10 - Implement the VS Code activity view and project overview.

## Milestone record - 2026-11-28: Source-to-build target impact paths

- Implemented Phase 9.3a only. Added the `build-targets` impact profile for a `FILE` root. It follows incoming `RESOLVES_TO_FILE` and `DECLARES_SOURCE` relationships and returns one deterministic shortest path per affected CMake `BUILD_TARGET`.
- Each path provides ordered node IDs and preserves original typed edge direction/evidence. Traversal respects the existing depth, node, and edge limits; targets outside the bounded result are omitted and the query retains its `truncated` indicator.
- Unresolved CMake target-source records are reported as `unresolvedBuildTargetSources` in evidence and set status to `incomplete`. Path results reflect resolved static source declarations only; no build or runtime behavior is inferred.
- Split the remaining work into Phase 9.3a and Phase 9.3b. Downstream executable-launch and process-file-access propagation remains planned.
- Files changed: `engine/src/graph_queries.hpp`, `engine/src/graph_queries.cpp`, `engine/src/main.cpp`, `engine/tests/graph_queries_test.cpp`, `engine/tests/graph_cli_test.cpp`, `README.md`, `requirement.md`, `architecture.md`, `project_plan.md`, `security_checks.md`, and `progress.md`.
- Requirements completed: FR-046. FR-047 remains planned.
- Verification executed:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 27/27.
- Security checks: The profile uses fixed graph filters, validates a `FILE` root, and reconstructs paths in memory from the bounded graph result. It performs no external process execution or database writes. Tests cover bounds and unresolved-source evidence. Broader security and dependency audits remain unassessed.
- Known limitations: Paths include only resolved, statically indexed CMake source declarations. Unresolved declaration evidence is project-wide. Target impact does not yet propagate to process launches or process-file accesses, and does not guarantee that targets build or execute.
- Milestone status: Completed.
- Exact next action: Phase 9.3b - Trace affected executable targets to statically recorded process launches and process-file accesses.

## Milestone record - 2026-11-28: Impact evidence coverage

- Implemented Phase 9.2b only. Impact JSON now reports an `evidence` object with `no_known_gaps`, `incomplete`, `unavailable`, or `not_applicable` status, scoped to indexed static project evidence.
- The engine records `completed_clean` versus `completed_with_errors` in the existing analysis-run status field. It reports source parse-hash mismatches and unresolved file-dependency endpoints as known gaps. Legacy `completed` runs remain `unknown` and are never treated as clean.
- Call-site, inheritance-reference, and symbol-reference records are reported as resolution-unavailable because the current schema does not record per-site linkage to resolved relationships. These are counts of persisted records, not claims that every site is unresolved. For custom impact filters, unclassified edge kinds produce unavailable coverage.
- Added integration coverage for empty results with no detected gaps, incomplete indexing, unavailable resolver evidence, legacy run statuses, missing roots, and recovery from a malformed-source scan.
- Files changed: `engine/src/main.cpp`, `engine/tests/graph_cli_test.cpp`, `engine/tests/engine_index_test.cpp`, `README.md`, `requirement.md`, `architecture.md`, `project_plan.md`, `security_checks.md`, and `progress.md`.
- Requirements completed: FR-045.
- Verification executed:
  - `cmake --build engine\build --config Debug --target codescope-engine codescope-graph-cli-test codescope-engine-index-test` - passed.
  - `ctest --test-dir engine\build -C Debug -R "engine-unified-graph-cli|engine-symbol-sqlite-integration" --output-on-failure` - passed, 2/2.
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 27/27.
- Security checks: Evidence uses fixed SQL and a bound project ID inside the existing read-only transaction; no schema migration or external execution was added. Tests verify status distinctions and that legacy state is not treated as complete. Broader security and dependency audits remain unassessed.
- Known limitations: Evidence counts are project-wide and conservative. `no_known_gaps` means only that tracked gaps were not detected; it is not proof of complete parser coverage, compiler semantics, or runtime absence. Per-site call/reference/inheritance resolution remains unavailable in the persisted schema.
- Milestone status: Completed.
- Exact next action at the time: Phase 9.3a - Source-to-build target impact paths.

## Current milestone record - 2026-11-27: Entity-specific impact profiles

- Implemented Phase 9.2a only. Added named `file-dependents`, `symbol-dependents`, `callers`, and `subclasses` modes to `--graph-impact`, with fixed node/relationship filters and validation of existing root entity types. The original filter-based syntax remains available and is labeled `custom` in JSON.
- Profile semantics are: file dependents use `FILE`/`INCLUDES`; symbol dependents use `SYMBOL`/`CALLS`, `INHERITS`, and `REFERENCES`; callers use `SYMBOL`/`CALLS`; subclasses use `SYMBOL`/`INHERITS`.
- Added CLI fixture relationships and integration checks for each profile and for a wrong-type root. Updated user and architecture documentation and split the remaining evidence-coverage work into Phase 9.2b.
- Files changed: `engine/src/main.cpp`, `engine/tests/graph_cli_test.cpp`, `README.md`, `requirement.md`, `architecture.md`, `project_plan.md`, `security_checks.md`, and `progress.md`.
- Requirements completed: FR-044. FR-045 remains planned.
- Verification executed:
  - `cmake --build engine\build --config Debug --target codescope-engine codescope-graph-cli-test` - passed.
  - `ctest --test-dir engine\build -C Debug -R engine-unified-graph-cli --output-on-failure` - passed, 1/1.
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 27/27.
- Security checks: Reviewed profile parsing and fixed in-memory filters; a found root with a different entity type is rejected. Tests cover expected profile edge filters and wrong-root validation. Query execution remains read-only. Broader security and dependency audits remain unassessed.
- Known limitations: Profile output reflects only relationships currently persisted in the static graph. The index does not yet communicate when unresolved or unavailable evidence could make an empty result incomplete; that is the next milestone.
- Milestone status: Completed.
- Exact next action: Phase 9.2b - Impact evidence coverage; inspect persisted parse/resolver state and add explicit evidence status without claiming runtime certainty.

## Current milestone record - 2026-11-27: Bounded direct/transitive impacts

- Implemented Phase 9.1 only. Added `queryUnifiedGraphImpact` over incoming graph relationships and the `--graph-impact` command.
- Impact results separate shortest-depth-one dependents (`direct`) from deeper dependents (`indirect`), preserve typed node and edge evidence, and carry depth, missing-root, and truncation information. Query bounds and exact node/edge filters reuse the existing unified traversal behavior.
- Updated the Phase 9 roadmap into independently verifiable 9.1, 9.2, and 9.3 milestones. Phase 9.2 will define entity-specific semantics; build/process propagation and explicit uncertainty reporting remain future work.
- Files changed: `engine/src/graph_queries.hpp`, `engine/src/graph_queries.cpp`, `engine/src/main.cpp`, `engine/tests/graph_queries_test.cpp`, `engine/tests/graph_cli_test.cpp`, `README.md`, `requirement.md`, `architecture.md`, `project_plan.md`, `security_checks.md`, and `progress.md`.
- Requirements completed: FR-043.
- Verification executed:
  - `cmake --build engine\build --config Debug --target codescope-graph-query-test codescope-graph-cli-test` - passed.
  - `ctest --test-dir engine\build -C Debug -R "engine-graph-queries|engine-unified-graph-cli" --output-on-failure` - passed, 2/2.
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 27/27 tests.
- Security checks: Impact analysis uses the existing in-memory snapshot and read-only CLI; it executes no scripts or commands and introduces no SQL construction or schema change. Focused tests cover exact filters, direct/transitive classification, missing roots, and bound truncation. Broader security and dependency audits remain unassessed.
- Known limitations: Report meaning is based on stored static graph edge direction; it does not establish compiler/runtime causality. Entity-specific interpretation, build/process path semantics, and explicit unresolved-evidence reporting remain in Phase 9.2/9.3.
- Milestone status: Completed.
- Exact next action: Phase 9.2 - Entity-specific impact semantics is planned; begin only after an explicit continuation request.

## Milestone record - 2026-11-27: Bounded unified traversal

- Implemented Phase 8.3 only; added in-memory unified graph traversal, path discovery, filtering, and cycle-query APIs without changing the database schema or CLI.
- Added outgoing/incoming bounded breadth-first traversal with exact node-type/edge-kind filters. Roots are retained when found; depth is measured in hops. Node and edge limits are validated and omitted eligible work is reported as truncated.
- Added shortest directed path discovery in either direction. Results preserve node path order and original edge orientation; missing endpoints and limit truncation are reported separately.
- Added iterative strongly connected component detection for typed graph nodes, including self-loops. Node/edge bounds select deterministic ID-ordered input subsets and cycle components are sorted.
- Added tests for filtered cross-type forward/reverse paths, missing endpoints, depth/node/edge truncation, filtered reverse traversal, multi-type cycles, self-loops, and deterministic cycle bounds.
- Files changed: `engine/src/graph_queries.hpp`, `engine/src/graph_queries.cpp`, `engine/tests/graph_queries_test.cpp`, `requirement.md`, `project_plan.md`, `architecture.md`, `README.md`, `security_checks.md`, and `progress.md`.
- Requirements completed: FR-041 and NFR-017.
- Verification executed:
  - `cmake --build engine\\build --config Debug --target codescope-graph-query-test` - passed.
  - `ctest --test-dir engine\\build -C Debug -R engine-graph-queries --output-on-failure` - passed, 1/1.
  - `cmake --build engine\\build --config Debug` - passed.
  - `ctest --test-dir engine\\build -C Debug --output-on-failure` - 26/26 tests passed.
- Security checks: Reviewed in-memory-only query processing, exact filters, direction and limit validation, dangling/duplicate graph identity rejection, and iterative SCC/path traversal. Tests exercise depth/node/edge bounds and truncation. No SQL, file access, external command execution, schema change, or dependency change is introduced. Broader security and dependency audits remain unassessed.
- Known limitations: Each query builds a temporary adjacency index in O(V+E) before bounded graph processing; index caching and performance measurements are deferred to Phase 8.4. The APIs remain internal and current CLI queries are still symbol-only.
- Milestone status: Completed.
- Exact next action: Begin Phase 8.4 - Graph CLI serialization and performance - only after an explicit continuation request.

## Milestone record - 2026-11-27: Build and process graph projection

- Implemented Phase 8.2 only; extended the existing read-only project snapshot API without changing schema or CLI behavior.
- Added namespaced nodes for CMake targets, declared target-source records, build invocations, process launches, and process-file accesses. Added edges for target source declarations and resolved files, build invocation source/target association, process launch source/executable target, and process access launch/resolved file.
- Restricted every projected endpoint to the selected project. Missing or cross-project source files/targets do not receive graph edges; process launches whose source or executable target is outside the project are excluded. Unindexed declared source/output paths remain descriptive nodes without file edges.
- Normalized projected paths and deterministically sorted all nodes and edges. Process access node kinds preserve access kind and mode; process argument JSON is intentionally omitted from the snapshot.
- Added in-memory fixture coverage for core and build/process nodes/edges, repeated ordering, cross-project targets/files/launches, unresolved output paths, and missing endpoint edges.
- Files changed: `engine/src/graph_queries.cpp`, `engine/tests/graph_queries_test.cpp`, `project_plan.md`, `README.md`, `architecture.md`, `security_checks.md`, and `progress.md`.
- Requirements completed: FR-040.
- Verification executed:
  - `cmake --build engine\\build --config Debug --target codescope-graph-query-test` - passed.
  - `ctest --test-dir engine\\build -C Debug -R engine-graph-queries --output-on-failure` - passed, 1/1.
  - `cmake --build engine\\build --config Debug` - passed.
  - `ctest --test-dir engine\\build -C Debug --output-on-failure` - 26/26 tests passed.
- Security checks: Reviewed project-scoped prepared queries, endpoint filtering, absence of command execution/database mutation, and omission of static process arguments from graph labels. Fixture tests verify cross-project and unresolved endpoints are not linked. No schema or dependency changes were made. Broader security and dependency audits remain unassessed.
- Known limitations: The snapshot remains an internal API; current CLI graph commands are symbol-only. Unified traversal, filters, path discovery, cycle detection, and serialization remain unimplemented.
- Milestone status: Completed.
- Exact next action: Begin Phase 8.3 - Bounded unified traversal - only after an explicit continuation request.

## Milestone record - 2026-11-27: Core unified graph snapshot

- Implemented Phase 8.1 only; split the former monolithic Phase 8 scope into four independently verifiable milestones.
- Added `UnifiedGraphNode`, `UnifiedGraphEdge`, and `UnifiedGraphSnapshot`, plus a read-only `loadCoreGraphSnapshot` API scoped to a positive project ID.
- Projected file nodes with normalized relative paths and `file:` IDs, symbol nodes with `symbol:` IDs, file-to-symbol `CONTAINS` edges, resolved file-dependency edges, and persisted symbol-relationship edges. Unresolved dependencies and relationships crossing project boundaries are excluded. Results are sorted by graph ID, and duplicate normalized file paths fail explicitly.
- Added focused in-memory database tests for entity namespace separation, path normalization, project filtering, relationship and dependency projection, unresolved dependency exclusion, deterministic sorted repeat output, and duplicate-path rejection.
- Files changed: `engine/src/graph_queries.hpp`, `engine/src/graph_queries.cpp`, `engine/tests/graph_queries_test.cpp`, `project_plan.md`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, and `progress.md`.
- Requirements completed: FR-039 and NFR-016.
- Verification executed:
  - `cmake --build engine\\build --config Debug --target codescope-graph-query-test` - passed.
  - `ctest --test-dir engine\\build -C Debug -R engine-graph-queries --output-on-failure` - passed, 1/1.
  - `cmake --build engine\\build --config Debug` - passed.
  - `ctest --test-dir engine\\build -C Debug --output-on-failure` - 26/26 tests passed.
- Security checks: Reviewed read-only prepared queries, positive project-ID validation, namespaced identities, normalized-path collision rejection, selected-project endpoint joins, and stable sorting. The test fixture confirms cross-project rows and unresolved dependencies are excluded. No new dependency or database schema change was introduced. Broader security and dependency audits remain unassessed.
- Known limitations: The snapshot API is internal and does not change current symbol-only graph CLI behavior. CMake target/build/process entities, unified traversal, filters, path discovery, cycle detection, and serialization remain future Phase 8 milestones.
- Milestone status: Completed.
- Exact next action: Begin Phase 8.2 - Build and process entity projection - only after an explicit continuation request.

## Current milestone record - 2026-11-27: Process I/O and file relationships

- Implemented Phase 7.3b only.
- Extended Shell and PowerShell direct-launch parsing to recognize supported literal redirects. Shell supports stdin, stdout, append, and stderr forms; PowerShell supports stdout/stderr forms. Recognized explicit file operands are `--input`, `--input-file`, `-i`, `--output`, `--output-file`, and `-o`, including `--input=path` and `--output=path`.
- Added SQLite schema v10 `process_file_accesses`, linking deterministic access IDs to launches and normalized workspace-relative paths, with an optional foreign key to an indexed file. Inputs are saved only when linked to an indexed file; output paths can be stored before a file exists.
- Restricted resolution to absolute paths whose weakly canonical path remains inside the canonical workspace. Relative paths, outside paths, pipes, unsupported redirections, dynamic paths, unknown file operands, and inferred runtime accesses remain unresolved.
- File-access records are rebuilt with process launches and cascade when launch records are removed. CodeScope never opens declared process files and does not execute scripts or executables.
- Added parser and workspace integration tests for supported redirects/operands, append/truncate/read/write modes, indexed and not-yet-existing files, relative/outside path rejection, ambiguous executable rejection, migration, repeated launch identity, line-shift stability, stale cleanup, and foreign keys.
- Files changed: `engine/src/build_invocation_parser.hpp`, `engine/src/build_invocation_parser.cpp`, `engine/src/main.cpp`, `engine/tests/build_invocation_parser_test.cpp`, `engine/tests/engine_index_test.cpp`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-038 and NFR-015.
- Verification executed:
  - `cmake --build engine\\build --config Debug` - passed.
  - `ctest --test-dir engine\\build -C Debug -R "engine-symbol-sqlite-integration|build-invocation-parser" --output-on-failure` - passed, 2/2.
  - `ctest --test-dir engine\\build -C Debug --output-on-failure` - 26/26 tests passed.
- Security checks: Reviewed static-only parsing, canonical workspace containment, indexed-file requirements for reads, optional file links for declared outputs, bound SQLite parameters, deterministic IDs, migration, and cascade cleanup. Tests reject relative/out-of-workspace paths and verify no process files are opened. Symlink runtime behavior, shell/PowerShell semantics, and broader security/dependency audits remain unassessed.
- Known limitations: PowerShell stdin redirection, shell pipelines/here-documents, relative paths, other script languages, unrecognized CLI option conventions, runtime-generated file paths, and graph traversal of file-access records are unsupported.
- Milestone status: Completed.
- Exact next action at the time: Begin Phase 8.1 - Core graph snapshot - only after an explicit continuation request.

## Current milestone record - 2026-11-27: Static executable launch inventory

- Split Phase 7.3 into Phase 7.3a (static executable launch inventory) and Phase 7.3b (process I/O and file relationships); implemented only Phase 7.3a.
- Added static parsing for direct Shell executable commands/`exec` and PowerShell call-operator launches in `.sh`, `.ps1`, and `.psm1` files. Launches are recorded only when an absolute workspace-local path matches exactly one eligible CMake executable target artifact. Static arguments are stored as JSON; wrappers, relative paths, dynamic arguments, redirections, and ambiguous/unmatched targets are ignored.
- Added schema migration v9 with `process_launches`, including source-file and CMake-target foreign keys. Launch IDs do not depend on source lines and repeated identical launches receive deterministic occurrence numbers.
- Added parser and workspace integration tests for supported launch forms, rejection cases, exact CMake target matching, argument preservation, distinct IDs for repeated identical launches, line shifts, stale cleanup, migration, and foreign-key integrity.
- Files changed: `engine/src/build_invocation_parser.hpp`, `engine/src/build_invocation_parser.cpp`, `engine/src/main.cpp`, `engine/tests/build_invocation_parser_test.cpp`, `engine/tests/engine_index_test.cpp`, `project_plan.md`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, and `progress.md`.
- Requirements completed: FR-037 and NFR-014.
- Verification executed:
  - `cmake --build engine\\build --config Debug` - passed.
  - `cmake --build engine\\build --config Debug --target codescope-engine-index-test` - passed.
  - `ctest --test-dir engine\\build -C Debug -R engine-symbol-sqlite-integration --output-on-failure` - passed.
  - `ctest --test-dir engine\\build -C Debug --output-on-failure` - 26/26 tests passed. The first run exposed an outdated expected launch count in the new duplicate-launch assertion; the expectation was corrected and the targeted and full suites then passed.
- Security checks: Reviewed static-only parsing, absolute workspace path matching, duplicate target rejection, parameterized SQLite writes, foreign-key cleanup, and line-independent IDs. No script or executable is launched by CodeScope, and no dependency was added. Symlink behavior, shell/PowerShell runtime semantics, and broader security/dependency audits remain unassessed.
- Known limitations: Only direct Shell paths/`exec` and PowerShell call-operator forms are recognized. Relative launch paths, other script languages, `Start-Process`, wrappers, runtime-generated commands, and process I/O are unsupported.
- Milestone status: Completed.
- Exact next action: Begin Phase 7.3b - Process I/O and file relationships, only after an explicit continuation request.

## Current milestone record - 2026-11-27: CMake target artifact association

- Implemented conservative parsing of unconditional `set_target_properties` declarations for executable targets. `RUNTIME_OUTPUT_DIRECTORY` must use the exact constant `$<1:literal-path>` form to prevent multi-config directory suffixes; `OUTPUT_NAME`, `PREFIX`, and `SUFFIX` must be explicit static values. The output directory must be absolute and lexically inside the workspace. Other dynamic values, conditional declarations, known output-property variants and `set_property` overrides are excluded.
- Added schema migration v8: `build_targets.artifact_path` stores a workspace-relative declared path, and `build_invocations.build_target_id` is a nullable foreign key.
- Compiler invocations link to a CMake target only when their explicit output path exactly matches one unique declared target path. No generated-file existence or causal build relationship is asserted.
- Added parser and workspace integration coverage for property parsing, dynamic/conditional overrides, workspace escape, duplicate target paths, exact matches, line-shift identity stability, stale association cleanup, schema migration, and foreign-key integrity.
- Files changed: `engine/src/cmake_target_parser.hpp`, `engine/src/cmake_target_parser.cpp`, `engine/src/main.cpp`, `engine/tests/cmake_target_parser_test.cpp`, `engine/tests/engine_index_test.cpp`, `project_plan.md`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, and `progress.md`.
- Requirements completed: FR-036.
- Verification executed:
  - `cmake --build engine\\build --config Debug` - passed.
  - `ctest --test-dir engine\\build -C Debug --output-on-failure` - 26/26 tests passed.
- Security checks: Reviewed static-only CMake parsing, workspace-relative artifact path validation, ambiguous/duplicate path rejection, parameterized SQLite writes, nullable foreign-key behavior, and cleanup. CMake/compiler/build tools are never executed. No dependency was added. Symlink resolution, indirect CMake property mutation, and broader security/dependency audits remain unassessed.
- Known limitations: Only executable targets with the complete supported property set are eligible. Configuration-specific and platform-dependent behavior, indirect property changes, other CMake output properties, artifact existence, and actual causal build relationships are not analyzed.
- Milestone status: Completed.
- Exact next action: Begin Phase 7.3 - Script execution and process I/O, only after an explicit continuation request.

## Current milestone record - 2026-11-27: CMake configuration and target inventory

- Implemented conservative discovery and parsing for workspace `CMakeLists.txt` and `.cmake` files. The parser inventories simple `add_executable` and `add_library` declarations without executing CMake.
- Added schema migration v5 with `build_targets` and `build_target_sources`, stable IDs independent of target/source line positions, normalized declared paths, and nullable links to indexed files only when paths remain inside the workspace.
- Target inventory rebuild is all-or-nothing across discovered CMake files. Syntax errors preserve the last good target inventory and suppress stale cleanup for that scan.
- Added parser and workspace integration tests for supported target kinds, ignored dynamic/imported/alias declarations, nested configurations, in-workspace source links, path traversal exclusion, line-shift/repeated-scan identity stability, malformed configuration preservation, stale cleanup, schema upgrade, and foreign-key integrity.
- Files changed or created: `engine/src/cmake_target_parser.hpp`, `engine/src/cmake_target_parser.cpp`, `engine/src/cpp_parser.hpp`, `engine/src/main.cpp`, `engine/tests/cmake_target_parser_test.cpp`, `engine/tests/engine_index_test.cpp`, `engine/CMakeLists.txt`, `project_plan.md`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, and `progress.md`.
- Requirements completed: FR-033 and NFR-011.
- Verification executed:
  - `cmake --build engine\\build --config Debug` - passed.
  - `ctest --test-dir engine\\build -C Debug --output-on-failure` - 25/25 tests passed.
- Security checks: Reviewed parser bounds, prepared SQLite writes, stable-ID usage, workspace-relative source containment, malformed-config preservation, and foreign-key integrity. Escaping paths are excluded from target sources. No CMake execution or external command invocation was added. SEC-011, SEC-013, and SEC-020 remain Not Assessed for broader threat surfaces.
- Known limitations: CMake variables, generator expressions, conditional evaluation, build toolchains, target properties, imported/alias targets, and generated artifact paths are not analyzed. Source declarations are syntactic; paths unresolved to indexed files remain without a file link.
- Milestone status: Completed.
- Exact next action: Begin Phase 7.2a - Static build invocation inventory, only after an explicit continuation request.

## Current milestone record - 2026-11-27: Static build invocation inventory

- Split the former broad Phase 7.2 into independently verifiable Phase 7.2a (static build invocation inventory), Phase 7.2b (static compiler output paths), and Phase 7.2c (CMake target-to-artifact association).
- Added a conservative parser for direct literal `cmake --build`, `make`/`gmake`, and `ninja` commands in Shell, PowerShell, and Makefile-family files. It ignores comments, expansion, wrappers, shell operators, and unrecognized option forms; it never executes commands.
- Added SQLite schema migration v6 and `build_invocations` persistence for tool, source file/line, build directory, target, configuration, and deterministic command identity. Rebuilds occur only after a successful workspace scan, and source deletion/editing removes stale records.
- Added parser and workspace integration tests for supported commands, rejected dynamic/wrapped forms, Makefile recipe scope, repeat scans, stable IDs across line changes, source locations, foreign keys, schema upgrade, and stale-record cleanup.
- Files changed or created: `engine/src/build_invocation_parser.hpp`, `engine/src/build_invocation_parser.cpp`, `engine/tests/build_invocation_parser_test.cpp`, `engine/src/main.cpp`, `engine/tests/engine_index_test.cpp`, `engine/CMakeLists.txt`, `project_plan.md`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, and `progress.md`.
- Requirements completed: FR-034 and NFR-012.
- Verification executed:
  - `cmake --build engine\\build --config Debug` - passed.
  - `ctest --test-dir engine\\build -C Debug --output-on-failure` - 26/26 tests passed.
- Security checks: Verified that command recognition is static and no build command is executed; dynamic expansions/operators/wrappers are rejected. SQLite persistence uses bound statements and foreign-key constraints. No new dependency was introduced. Broader security and dependency audits remain unassessed.
- Known limitations: Compiler commands and their output paths, build-system contents, wrappers, environment expansion, Make variables, and generated artifacts are not analyzed.
- Milestone status: Completed.
- Exact next action: Begin Phase 7.2b - Static compiler output artifacts, only after an explicit continuation request.

## Current milestone record - 2026-11-27: Static compiler output artifacts

- Refined Phase 7.2 into separate, independently verifiable milestones: 7.2a build invocation inventory, 7.2b static compiler output paths, and 7.2c CMake target-to-artifact association.
- Extended direct command parsing for `gcc`, `g++`, `clang`, `clang++`, `cc`, `c++`, `cl`, and `clang-cl` when an explicit `-o` or `/Fe` output is supplied.
- Added schema migration v7 to store `output_path` on build invocation records. Only static relative output paths that remain inside the workspace after lexical normalization are persisted; the engine does not infer a process working directory, check output existence, or associate compiler outputs with CMake targets.
- Added parser and workspace tests covering supported flags, dynamic/wrapped commands, escaping output paths, stable identity after line shifts, schema upgrade, repeated scans, and stale-record cleanup.
- Files changed or created: `engine/src/build_invocation_parser.hpp`, `engine/src/build_invocation_parser.cpp`, `engine/tests/build_invocation_parser_test.cpp`, `engine/src/main.cpp`, `engine/tests/engine_index_test.cpp`, `project_plan.md`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, and `progress.md`.
- Requirements completed: FR-035 and NFR-013.
- Verification executed:
  - `cmake --build engine\\build --config Debug` - passed.
  - `ctest --test-dir engine\\build -C Debug --output-on-failure` - 26/26 tests passed.
- Security checks: Compiler commands are parsed as text only and never executed. Absolute and workspace-escaping output paths are discarded; SQLite writes are parameterized. No dependency was added. Target association and broader security/dependency audits remain unassessed.
- Known limitations: Only direct supported compiler commands with explicit output flags are inventoried. Relative output paths are normalized from the workspace root because execution working directories are unknown; paths are declarations, not proof of generated files.
- Milestone status: Completed.
- Exact next action: Begin Phase 7.2c - CMake target artifact association, only after an explicit continuation request.

## Completed Phase 3 work

- Added deterministic symbol IDs based on source path, kind, qualified name, and signature.
- Added stable inheritance relationship IDs with `sourceId` and `targetId`.
- Added namespace-aware inheritance resolution and readable qualified endpoints.
- Unresolved or ambiguous inheritance endpoints are reported to standard error, not guessed.
- Added a shared parser module and persisted C++ symbols and resolved relationships in SQLite.
- Added complete namespace/class qualified names, workspace-wide declaration/definition edges, and malformed-source rollback that preserves the last good index.

## Inheritance relationship ID milestone record - 2026-11-26

- Files changed or created: `engine/tests/parser_test.cpp`, `engine/CMakeLists.txt`, `engine/tests/namespace_inheritance.cpp`, `engine/tests/verify_relationships.cmake`, `project_plan.md`, `README.md`, `requirement.md`, `architecture.md`, `security_checks.md`, and `progress.md`.
- Requirements completed for this step: FR-005, FR-006, NFR-004.
- Verification executed:
  - `cmake --build engine\build --config Debug --target codescope-parser-test` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - 2/2 tests passed.
  - Bank sample verified all three inheritance edges resolve to the expected class IDs.
  - Namespace fixture verified `alpha::Base` and `beta::Base` are distinguished, and a qualified `alpha::Base` edge resolves correctly from another namespace.
  - Each automated test runs the parser twice and verifies output, including relationship IDs, is deterministic.
- Security checks: Relationship IDs use the existing non-cryptographic FNV-1a helper. They are not security tokens. No broader security or dependency audit was performed.
- Known limitations: Resolution is limited to symbols in the parsed file. The parser is not integrated into SQLite or the VS Code workspace-analysis flow. Remaining Phase 3 tasks include better qualified names, declaration/definition matching, malformed-file handling, and persistence.
- Milestone status: The inheritance-to-symbol-ID step is complete; Phase 3 remains In Progress.
- Exact next action: Implement SQLite persistence for extracted symbols and relationships, after reviewing the schema and migration approach.

## SQLite integration milestone record - 2026-11-26

- Files changed or created: `engine/src/cpp_parser.hpp`, `engine/src/cpp_parser.cpp`, `engine/tests/parser_test.cpp`, `engine/src/main.cpp`, `engine/CMakeLists.txt`, `engine/tests/engine_index_test.cpp`, `project_plan.md`, `README.md`, `requirement.md`, `architecture.md`, `security_checks.md`, and `progress.md`.
- Requirements completed for this step: FR-007, NFR-005.
- Verification executed:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - 3/3 tests passed.
  - Integration test migrated a legacy SQLite schema, persisted bank-sample symbols and all three inheritance edges, verified foreign keys, confirmed unchanged and metadata-only scans preserve records, replaced records after a source edit, and removed records after file deletion.
  - Ran the engine on a temporary C++ workspace and parsed its standard output as JSON; the existing workspace summary shape remained valid.
- Security checks: New writes use prepared SQLite statements and file-level savepoints; no broader security or dependency audit was performed.
- Known limitations: C++ only; inheritance resolution is within a parsed file. The parser uses module-level state and must be called serially. The extension UI does not yet expose symbols. Qualified-name completeness, declaration/definition matching, and malformed-file handling remain.
- Milestone status: SQLite integration is complete; Phase 3 remains In Progress.
- Exact next action: Improve qualified-name extraction and add focused C++ parser tests.

## Current milestone record - 2026-11-26: Qualified-name handling

- Implemented full enclosing-class scope tracking so nested class names and their members retain all outer class scopes.
- Represented anonymous namespace scope as `(anonymous namespace)` in qualified names.
- Extracted named nested class/struct definitions wrapped by Tree-sitter declaration nodes instead of treating them as generic declarations.
- Added parser coverage for nested namespaces/classes, nested methods, anonymous namespaces, and out-of-class definitions.
- Files changed or created: `engine/src/cpp_parser.cpp`, `engine/CMakeLists.txt`, `engine/tests/qualified_names.cpp`, `engine/tests/verify_qualified_names.cmake`, `requirement.md`, `architecture.md`, `README.md`, `project_plan.md`, and `progress.md`.
- Requirements completed for this step: FR-008.
- Verification executed:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - 4/4 tests passed.
- Security checks: Reviewed the parser scope changes and added regression tests; no new dependencies or external inputs were introduced. No broader security or dependency audit was performed.
- Known limitations: Declaration/definition matching and malformed or partially written source handling remain. Local classes and other non-namespace lexical scopes are not yet modeled as qualified-name components.
- Milestone status: Qualified-name handling is implemented and verified; Phase 3 remains In Progress.
- Exact next action: Implement declaration/definition matching with focused tests.

## Current milestone record - 2026-11-26: Declaration/definition matching

- Implemented workspace-wide matching for C++ class, free-function, and method declarations and definitions.
- Added canonical matching signatures that omit parameter names and default values while retaining parameter types and function cv/ref suffixes. Display signatures and deterministic symbol IDs remain based on their existing source signature.
- Persisted `matching_signature` and `is_definition` on symbols. Existing databases receive additive columns and have C++ parse hashes invalidated so records are refreshed.
- Added stable `DEFINES` relationships from declaration symbols to uniquely matching definition symbols. Ambiguous candidates are reported and not guessed.
- Added integration fixtures for overloaded methods, free functions, and class forward declarations across header/source files; verified stale relationships are regenerated after content edits and file deletion.
- Files changed or created: `engine/src/cpp_parser.hpp`, `engine/src/cpp_parser.cpp`, `engine/src/main.cpp`, `engine/tests/parser_test.cpp`, `engine/tests/engine_index_test.cpp`, `engine/tests/declaration_matching.hpp`, `engine/tests/declaration_matching.cpp`, `engine/CMakeLists.txt`, `requirement.md`, `architecture.md`, `README.md`, `project_plan.md`, `security_checks.md`, and `progress.md`.
- Requirements completed for this step: FR-009.
- Verification executed:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - 4/4 tests passed.
  - The SQLite integration test verified migration from the legacy symbol schema, distinct overload matches despite changed parameter names, cross-file method/free-function/class matches, referential integrity, repeat scans, and cleanup after file changes/deletion.
- Security checks: Matching queries use bound SQLite parameters; the integration test exercises additive migration and foreign-key integrity. No adversarial SQL tests or broader security/dependency audit were performed.
- Known limitations: Matching uses canonicalized source text rather than compiler semantic analysis; aliases and complex template constraints may not normalize equivalently. Multiple candidate definitions are skipped. Malformed-source handling remains.
- Milestone status: Declaration/definition matching is implemented and verified; Phase 3 remains In Progress.
- Exact next action: Handle malformed and partially written C++ source files with focused parser and indexing tests.

## Current milestone record - 2026-11-26: Malformed-source handling

- Added source-located Tree-sitter diagnostics for syntax-error regions and missing syntax nodes. The parser CLI clearly distinguishes successful parses from recovered parses with syntax errors and may still display recovered symbols.
- Prevented the workspace engine from persisting recovered symbols or marking malformed content as parsed. The per-file savepoint rolls back file metadata and symbol changes, preserving that file's last successfully indexed records and allowing a later retry.
- The engine continues indexing other files, but skips stale-file cleanup and workspace-wide declaration/definition regeneration when any file indexing error occurs.
- Added a malformed parser fixture and test for error status, diagnostic locations, and recoverable preceding symbols. Extended the SQLite integration test to modify a previously indexed file into malformed source and verify the last good database records remain until a valid edit is parsed.
- Files changed or created: `engine/src/cpp_parser.cpp`, `engine/src/main.cpp`, `engine/tests/parser_test.cpp`, `engine/tests/malformed.cpp`, `engine/tests/verify_malformed_source.cmake`, `engine/tests/engine_index_test.cpp`, `engine/CMakeLists.txt`, `requirement.md`, `architecture.md`, `README.md`, `project_plan.md`, and `progress.md`.
- Requirements completed for this step: FR-010.
- Verification executed:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - 5/5 tests passed.
  - Integration test confirmed malformed content does not replace the previous file metadata, symbols, or relationships; a later valid edit is indexed successfully.
- Security checks: Per-file SQLite rollback and prepared persistence paths were reviewed; no broader security or dependency audit was performed.
- Known limitations: The standalone parser exposes recovered symbols together with `hasSyntaxErrors` and diagnostics; callers must honor that status. Definition resolution and stale cleanup are skipped for the entire workspace scan when any file fails indexing.
- Milestone status: Malformed-source handling is implemented and verified; Phase 3 remains In Progress pending final acceptance review.
- Exact next action: Review all Phase 3 acceptance criteria against the implementation and test evidence before marking Phase 3 complete; do not start Phase 4 yet.

## Phase 3 final acceptance review - 2026-11-26

- Reviewed FR-003 through FR-010 and NFR-001 through NFR-005 against the parser, workspace indexer, schema migration, and automated tests.
- Requirements completed: FR-003 through FR-010 and NFR-001 through NFR-005.
- Added `parser-symbol-ids` coverage for repeatability across parses, Windows path normalization, line-only source shifts, 16-character lowercase hexadecimal IDs, and distinct overload IDs.
- Added an extra same-signature method definition fixture to verify ambiguous declaration matches are skipped rather than guessed. The workspace integration test also verifies unique method, free-function, and class matches across files.
- Files changed or created: `engine/CMakeLists.txt`, `engine/tests/parser_id_test.cpp`, `engine/tests/engine_index_test.cpp`, `engine/tests/declaration_matching_duplicate.cpp`, `project_plan.md`, `README.md`, `security_checks.md`, and `progress.md`.
- Final verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - 6/6 tests passed.
  - CTest covers bank and namespace inheritance endpoints/determinism, qualified names, malformed-source diagnostics and rollback, deterministic/overload symbol IDs, SQLite migration, unique workspace-wide matches, and ambiguous-match rejection.
- NFR-003 check: no dependency-manifest changes or new external dependencies were introduced for Phase 3.
- Security status remains unchanged: relevant database writes and matching queries use prepared statements and tests cover referential integrity; no comprehensive security or dependency audit was performed.
- Known limitations: C++ matching is based on canonicalized source signatures rather than compiler semantic analysis; aliases and complex template constraints may not normalize equivalently. Local-class scopes and cross-file inheritance are not implemented. Recovered symbols are exposed by the parser API with `hasSyntaxErrors` and must not be persisted by callers.
- Milestone status: Phase 3 acceptance criteria are met and verified; Phase 3 is Completed.
- Exact next action: Phase 4 is schema versioning and general-purpose database migrations; do not begin it until explicitly requested.

## Roadmap

| Milestone | Goal | Status | Verification |
|---|---|---|---|
| Phase 2 | Scan workspace files and update the local index incrementally. | Completed | Already marked complete in `project_plan.md`; native indexing integration remains passing in the full CTest suite. |
| Phase 3 | Complete C++ symbol extraction, relationship resolution, and persistence. | Completed | Native build passed; all 6 CTest tests passed and the documented Phase 3 requirements were reviewed. |
| Phase 4 | Add formal schema versioning and general-purpose database migrations. | Completed | Version 1 migration, legacy data preservation, atomic rollback, and future-version rejection verified; native build passed and CTest passed 6/6. |
| Phase 5.1 | Index local C++ include dependencies. | Completed | Quoted/system/macro extraction, stable IDs, schema v2 upgrade, local resolution, path containment, and target lifecycle verified; native build passed and CTest passed 7/7. |
| Phase 5.2 | Index C++ call sites. | Completed | Direct/member calls, deterministic parser output, schema v3 migration, caller linkage, malformed-source preservation, and stale cleanup verified; native build passed and CTest passed 8/8. |
| Phase 5.3 | Resolve explicitly qualified calls to unique indexed definitions. | Completed | Native build passed; CTest passed 8/8, including cross-file resolution, ambiguity rejection, malformed-source preservation, and stable relationship IDs. |
| Phase 5.4 | Add qualified symbol references and cross-file inheritance. | Completed | Native build passed; CTest passed 9/9, including parser extraction, v2-to-v4 migration, cross-file unique targets, ambiguity rejection, and stale-record refresh. |
| Phase 5.5 | Add graph queries, bounded traversal, and cycle detection. | Completed | Native build passed; CTest passed 10/10, including query bounds, missing symbols, cycles, and updated graph contents. CLI JSON responses were manually parsed and checked. |
| Phase 5.6 | Improve C++ semantic coverage. | Completed | Native build passed; CTest passed 11/11, including scoped/unscoped enums, aliases, template specializations, and deterministic IDs. |
| Phase 6.1 | Parse and persist C source symbols. | Completed | Native build passed; CTest passed 12/12, including C grammar fixtures and C workspace persistence for symbols, includes, and call sites. |
| Phase 6.2 | Parse and persist TypeScript and TSX symbols, dependencies, and call sites. | Completed | Native build passed; CTest passed 13/13, including TypeScript/TSX parser and workspace integration tests for symbol persistence, relative imports, repeat scans, and cross-language resolver isolation. |
| Phase 6.3 | Parse and persist JavaScript and JSX symbols, dependencies, and call sites. | Completed | Native build passed; CTest passed 14/14, including JavaScript/JSX parser and workspace integration tests for module extensions, imports, calls, and repeated scans. |
| Phase 6.4 | Parse and persist Python source and stub symbols, imports, and call sites. | Completed | Native build passed; CTest passed 15/15, including Python parser and workspace tests for syntax diagnostics, imports, call sites, `.pyi`, and repeat scans. |
| Phases 6.5-6.12 | Add Java, Go, C#, Rust, PHP, Perl, Ruby, Shell, and PowerShell support. | Completed | Native parser and workspace integration coverage passed through the full CTest suite; the latest completed language milestone was 6.12. |
| Phases 7-9 | Add build/process analysis, unified graph queries, and impact profiles. | Completed | Native build and CTest passed 27/27, including graph and impact integration coverage. |
| Phase 10.1 | Add the activity-bar project overview. | Completed | `npm test` passed and the extension overview was verified. |
| Phase 10.2 | Add analysis progress, cancellation, duplicate-run protection, and diagnostics. | Completed | Native build and CTest passed 27/27; `npm test` passed 5 extension tests. |
| Phase 10.3 | Add file/symbol exploration, counts, search, and source navigation. | Completed | Native build and CTest passed 27/27; `npm test` passed 6 extension tests. |
| Phase 10.4 | Add relationship, graph, and impact UI. | Completed | Native build and CTest passed 27/27; `npm test` passed 7 extension tests. |

## Phase 4 completion record - 2026-11-26

- Implemented SQLite `PRAGMA user_version` tracking with schema version 1 and a sequential migration dispatcher in `engine/src/main.cpp`.
- Moved initial schema creation and legacy column upgrades into a `BEGIN IMMEDIATE` transaction. The schema version advances only after the migration succeeds; failures roll back and surface an error.
- Legacy databases retain their existing file and symbol rows, receive defaulted hash/matching columns, and refresh C++ parse hashes when the matching metadata is introduced. Newer or invalid schema versions are rejected before indexing.
- Added integration coverage for the legacy v0-to-v1 upgrade, preservation of pre-existing records, migration rollback on an invalid legacy schema, and rejection of a future schema version without schema mutation.
- Files changed: `engine/src/main.cpp`, `engine/tests/engine_index_test.cpp`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-011 and NFR-006.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - 6/6 passed.
- Security checks: Migration-specific rollback, legacy-data preservation, and future-version rejection tests passed. Database permissions, backup behavior, dependency auditing, and comprehensive security assessment remain unassessed.
- Known limitation: Schema version 1 is the only migration currently registered. Future changes require adding sequential migration steps; automatic downgrade is intentionally unsupported.
- Milestone status: Phase 4 is Completed.
- Exact next action: Phase 5 is C++ dependency analysis; do not begin it until explicitly requested.

## Phase 5.1 completion record - 2026-11-26

- Added Tree-sitter extraction for quoted, system, and macro-based C++ include directives. Include IDs are stable for the source path, include style, and path, and do not depend on line positions.
- Added schema version 2 and a `file_dependencies` table. Migration 2 clears stored C++ parse hashes to ensure previously indexed files are reparsed for include records.
- The engine resolves quoted includes relative to the source file and workspace root only when the target is a file in the indexed workspace. System and macro includes, missing targets, and paths outside the workspace remain unresolved with their include spelling retained.
- Successful scans recompute target references, so deleted headers become unresolved and recreated headers are linked again. Changed files replace stale dependency records; malformed parses retain last-good records.
- Files changed or created: `engine/src/cpp_parser.hpp`, `engine/src/cpp_parser.cpp`, `engine/src/main.cpp`, `engine/tests/parser_test.cpp`, `engine/tests/parser_include_test.cpp`, `engine/tests/engine_index_test.cpp`, `engine/tests/declaration_matching.cpp`, `engine/CMakeLists.txt`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-012 and NFR-007.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - 7/7 passed.
- Security checks: A regression test confirms include paths escaping the workspace do not resolve to indexed targets. General parser path/symlink behavior, database permissions/backups, dependency auditing, and comprehensive security assessment remain unassessed.
- Known limitations: Preprocessor conditions are not evaluated; macro include paths and compiler-specific include directories are not resolved. Cross-file inheritance, calls, references, and graph traversal remain planned.
- Milestone status: Phase 5.1 is Completed; Phase 5 overall remains In Progress.
- Exact next action: Phase 5.2 is C++ symbol-level dependency extraction; do not begin it until explicitly requested.

## Phase 5.2 completion record - 2026-11-26

- Added Tree-sitter call-site extraction for direct and member calls inside function definitions. Each record identifies its caller symbol, callee expression, argument count, source location, and deterministic ID.
- Added SQLite schema version 3 and a `call_sites` table with source-file and caller-symbol foreign keys. Migration 3 invalidates C++ parse hashes so existing indexed sources are reparsed.
- Changed source files replace their call-site records. Malformed source preserves the last good call sites through the existing per-file savepoint.
- Call-site target resolution and `CALLS` relationships are explicitly not implemented; this milestone stores syntactic observations only.
- Files changed or created: `engine/src/cpp_parser.hpp`, `engine/src/cpp_parser.cpp`, `engine/src/main.cpp`, `engine/tests/parser_test.cpp`, `engine/tests/parser_call_site_test.cpp`, `engine/tests/engine_index_test.cpp`, `engine/tests/declaration_matching.cpp`, `engine/CMakeLists.txt`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-013 and NFR-008.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - 8/8 passed.
- Security checks: Call-site writes use prepared statements and caller foreign keys; integration tests cover referential integrity and malformed-source preservation. No comprehensive security or dependency audit was performed.
- Known limitations: Calls outside function definitions are skipped. Callee expressions are not resolved to target symbols; overload selection, indirect-call semantics, and compiler-level C++ name lookup remain future work.
- Milestone status: Phase 5.2 is Completed; Phase 5 overall remains In Progress.
- Exact next action: Phase 5.3 is conservative qualified-call resolution.

## Phase 5.3 completion record - 2026-11-26: Conservative qualified-call resolution

- Implemented workspace-wide resolution for explicitly qualified call expressions when the qualified name and argument count match exactly one indexed definition. Resolved calls are stored as deterministic `CALLS` relationships using the existing relationship table and ID generator.
- Unsupported unqualified/member-receiver/template expressions are left unresolved. Same-name/same-arity candidates are reported and skipped rather than guessed. This deliberately does not attempt compiler-level type-based overload selection.
- Added integration coverage for unique cross-file resolution, ambiguous same-arity rejection, referential integrity, stable relationship IDs after rescanning, and preservation of the last-good call graph when a source file is malformed.
- No SQLite migration was required; schema version remains 3.
- Files changed: `engine/src/main.cpp`, `engine/tests/declaration_matching.hpp`, `engine/tests/declaration_matching.cpp`, `engine/tests/declaration_matching_duplicate.cpp`, `engine/tests/engine_index_test.cpp`, `requirement.md`, `README.md`, `architecture.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-014 and NFR-009.
- Verification:
  - `cmake --build engine\\build --config Debug` - passed.
  - `ctest --test-dir engine\\build -C Debug --output-on-failure` - passed, 8/8 tests.
- Security checks: The new workspace-resolution queries use bound project-ID parameters and prepared relationship inserts. Integration tests verify ambiguous calls do not produce edges and relationship endpoints remain valid. No comprehensive security or dependency audit was performed.
- Known limitations: Call resolution is syntax/name/arity based, not compiler semantic analysis; references, cross-file inheritance, bounded graph traversal, cycle detection, and broader template support remain planned.
- Milestone status: Phase 5.3 is Completed; Phase 5 overall remains In Progress.
- Exact next action: Phase 5.4 is symbol references and cross-file inheritance; do not begin it until explicitly requested.

## Phase 5.4 completion record - 2026-11-26: Symbol references and cross-file inheritance

- Added parser extraction for explicitly qualified identifiers inside function bodies, excluding call callees, and retained inheritance base-name inputs for workspace resolution.
- Added SQLite schema version 4 with `symbol_reference_sites` and `inheritance_references`; migration invalidates C++ parse hashes so existing indexed sources are reprocessed.
- Added workspace-wide resolution for unique qualified symbol targets and class definitions. Namespace/class scope fallback is preserved; ambiguous or unavailable targets are reported and skipped.
- Successful scans now regenerate workspace-wide `INHERITS` and `REFERENCES` relationships. Source edits replace raw sites; malformed files preserve their last-good sites and relationships.
- Files changed or created: `engine/src/cpp_parser.hpp`, `engine/src/cpp_parser.cpp`, `engine/src/main.cpp`, `engine/tests/parser_test.cpp`, `engine/tests/parser_reference_test.cpp`, `engine/tests/engine_index_test.cpp`, `engine/tests/declaration_matching.hpp`, `engine/tests/declaration_matching.cpp`, `engine/tests/declaration_matching_duplicate.cpp`, `engine/CMakeLists.txt`, `requirement.md`, `README.md`, `architecture.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-015 and FR-016.
- Verification:
  - `cmake --build engine\\build --config Debug` - passed.
  - `ctest --test-dir engine\\build -C Debug --output-on-failure` - passed, 9/9 tests.
  - Integration coverage includes v2-to-v4 migration and reparsing, unique cross-file inheritance/reference targets, ambiguity rejection, malformed-source preservation, stale-record removal, and SQLite referential integrity.
- Security checks: New writes and workspace queries use prepared statements; integration tests cover referential integrity and conservative ambiguity handling. No comprehensive security or dependency audit was performed.
- Known limitations: Symbol-reference extraction is limited to explicit qualified identifiers in function bodies; unqualified/reference semantics and full compiler name lookup are not implemented. Graph traversal, cycle detection, and broader C++ semantic coverage remain planned.
- Milestone status: Phase 5.4 is Completed; Phase 5 overall remains In Progress.
- Exact next action: Phase 5.5 is graph queries and dependency traversal; do not begin it until explicitly requested.

## Phase 5.5 completion record - 2026-11-26: Graph queries and dependency traversal

- Added reusable read-only graph query functions in `engine/src/graph_queries.hpp` and `engine/src/graph_queries.cpp`, separate from CLI argument parsing and JSON serialization.
- Added `--dependents <workspace-path> <symbol-id> <max-depth> <max-nodes>` for bounded reverse traversal and `--cycles <workspace-path> <max-nodes>` for bounded cyclic strongly connected component detection. Query mode reads the existing schema-v4 index in a read transaction and does not create or modify the database.
- Both query modes emit a single JSON object on stdout; diagnostics remain on stderr. Missing symbols return `status: "not_found"` with empty result arrays. The existing scan and `--verify-hashes` paths are preserved.
- Added graph query tests covering reverse traversal, depth and node limits, missing IDs, multi-node and self-cycles, and observing relationship changes after deletion.
- Files changed or created: `engine/src/graph_queries.hpp`, `engine/src/graph_queries.cpp`, `engine/src/main.cpp`, `engine/tests/graph_queries_test.cpp`, `engine/CMakeLists.txt`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-017, FR-018, and NFR-010.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 10/10 tests.
  - Manually scanned a temporary workspace and parsed the dependents success response, missing-symbol response, and cycles response as JSON; all checks passed.
- Security checks: Reviewed read-only database opening, read-transaction use, bound SQLite parameters, strict numeric limit parsing, and stdout/stderr separation. `SEC-003`, `SEC-004`, and `SEC-020` remain Not Assessed overall because broader adversarial input and security testing were not performed.
- Known limitations: Queries cover symbol relationships only, not file-level include dependencies. Cycle results are cyclic strongly connected components (not enumerated simple paths); when limited, only the selected ID-ordered symbol subset is analyzed and `truncated` is set.
- Milestone status: Phase 5.5 is Completed; Phase 5 overall remains In Progress.
- Exact next action: Phase 5.6 is broader C++ semantic coverage; do not begin it until explicitly requested.

## Phase 5.6 completion record - 2026-11-26: Broader C++ semantic coverage

- Added `ENUM` and `ENUMERATOR` symbols for named enums. Scoped enumerators include the enum in their qualified name; unscoped enumerators use the enclosing namespace or class scope.
- Added `TYPE_ALIAS` symbols for `using` and `typedef` declarations, including class-scope aliases.
- Added focused regression coverage for primary, partial, and explicit class-template specializations; primary and explicit function templates; enum scope; both alias forms; unique symbol IDs; and repeat-parse determinism.
- Files changed or created: `engine/src/cpp_parser.cpp`, `engine/tests/parser_semantic_test.cpp`, `engine/CMakeLists.txt`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-019.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 11/11 tests.
- Security checks: Reviewed the parser changes and confirmed no new dependencies, file access, or external inputs were introduced. No broader security assessment was performed; SEC-020 remains Not Assessed.
- Known limitations: Template support is syntactic, not compiler instantiation or type resolution. Alias targets are not canonicalized. Anonymous enums and function-local declarations remain unindexed.
- Milestone status: Phase 5.6 is Completed; Phase 5 overall remains In Progress.
- Exact next action: Phase 6 is additional programming-language support; do not begin it until explicitly requested.

## Phase 6.1 completion record - 2026-11-26: C source parsing

- Vendored the Tree-sitter C grammar at the upstream revision documented in `engine/third_party/tree-sitter-c/UPSTREAM.md`, including its license.
- Added C parsing for `.c` files while keeping existing C++ parsing and `.h` handling unchanged.
- Reused common extraction and persistence for C structs, unions, enums, enumerators, typedef aliases, functions, includes, and call sites. C function declaration/definition matching also uses the existing workspace resolver when a unique textual match exists.
- Added parser-level coverage for C-only syntax (compound literals and array designators), C symbol extraction, includes, call sites, and deterministic IDs. Added workspace integration coverage for `.c` language dispatch and SQLite persistence.
- Files added or changed: `engine/third_party/tree-sitter-c/`, `engine/src/cpp_parser.cpp`, `engine/src/cpp_parser.hpp`, `engine/src/main.cpp`, `engine/CMakeLists.txt`, `engine/tests/parser_c_test.cpp`, `engine/tests/c_sample.c`, `engine/tests/engine_index_test.cpp`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-020.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 12/12 tests.
- Security checks: Reviewed parser routing and vendored grammar provenance/license. No network access, credential handling, or new runtime package dependency was introduced. No dependency vulnerability audit or comprehensive security audit was performed; SEC-013 and SEC-020 remain Not Assessed.
- Known limitations: Only `.c` files use the C grammar; `.h` files still follow the C++ parser path. C parsing is syntactic and does not provide compiler-level type checking, macro expansion, or semantic call resolution. The existing common `cpp_parse_hash` database column is reused; no schema migration was required.
- Milestone status: Phase 6.1 is Completed; Phase 6 overall remains In Progress.
- Exact next action: Phase 6.2 is TypeScript support; do not begin it until explicitly requested.

## Phase 6.2 completion record - 2026-11-26: TypeScript and TSX support

- Vendored the Tree-sitter TypeScript and TSX grammars at the upstream revision documented in `engine/third_party/tree-sitter-typescript/UPSTREAM.md`, including the upstream license.
- Added parsing for `.ts`, `.tsx`, `.mts`, and `.cts` files and extraction of common declarations, imports/re-exports, and call sites.
- Persisted TypeScript symbols, call sites, and module dependencies through the existing SQLite schema. Relative imports resolve to indexed TypeScript workspace files using supported paths and extensions; package imports remain unresolved.
- Kept C++ call, reference, inheritance, and declaration/definition resolution isolated from symbols in other languages.
- Added parser and workspace integration tests for TypeScript/TSX extraction, deterministic IDs, line-shift stability, persistence, relative import resolution, repeated scans, and cross-language relationship isolation.
- Files added or changed: `engine/third_party/tree-sitter-typescript/`, `engine/src/cpp_parser.cpp`, `engine/src/cpp_parser.hpp`, `engine/src/main.cpp`, `engine/CMakeLists.txt`, `engine/tests/parser_typescript_test.cpp`, TypeScript integration fixtures, `engine/tests/engine_index_test.cpp`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-021; NFR-005 now also explicitly covers unchanged supported-language files.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 13/13 tests.
  - `git diff --check` - passed.
- Security checks: Reviewed parser dispatch, local import extraction/resolution boundaries, and vendored grammar provenance/license. No network access, credentials, or runtime dependency was introduced. No full dependency vulnerability audit or comprehensive security audit was performed; SEC-013 and SEC-020 remain Not Assessed.
- Known limitations: Parsing is syntactic; only relative local module imports can resolve, JavaScript and JSX are not included, and TypeScript call sites do not create `CALLS` edges.
- Milestone status: Phase 6.2 is Completed; Phase 6 overall remains In Progress.
- Exact next action: Phase 6.3 is JavaScript support; begin it only when explicitly requested.

## Phase 2 completion status reconciliation - 2026-11-26

- Phase 2's recursive workspace scanning, ignored-directory handling, language detection, SHA-256 metadata, SQLite file records, incremental change detection, and forced hash verification were already marked complete in `project_plan.md`.
- No Phase 2 implementation changes were needed in this invocation. The complete native build and CTest suite passed after adding JavaScript support.
- Milestone status: Phase 2 remains Completed.

## Phase 6.3 completion record - 2026-11-26: JavaScript and JSX support

- Vendored the Tree-sitter JavaScript grammar at the upstream revision documented in `engine/third_party/tree-sitter-javascript/UPSTREAM.md`, including its MIT license.
- Added parsing for `.js`, `.jsx`, `.mjs`, and `.cjs` files. Common classes, methods, fields, functions, variables, imports/re-exports, and call sites are extracted and persisted.
- Relative module specifiers resolve to indexed workspace files using supported JavaScript and TypeScript extensions and `index` candidates; package imports remain unresolved.
- Added parser and workspace tests for deterministic IDs, line-only shifts, JavaScript and JSX syntax, `.mjs`/`.cjs` routing, relative imports, call-site persistence, and unchanged repeat scans.
- Files added or changed: `engine/third_party/tree-sitter-javascript/`, `engine/src/cpp_parser.cpp`, `engine/src/cpp_parser.hpp`, `engine/src/main.cpp`, `engine/CMakeLists.txt`, `engine/tests/parser_javascript_test.cpp`, JavaScript/JSX fixtures, `engine/tests/engine_index_test.cpp`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-022; NFR-005 covers unchanged JavaScript files as part of the supported-source set.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 14/14 tests.
- Security checks: Reviewed parser routing, local relative-module resolution bounds, and the vendored grammar provenance/license. No network access, credentials, or runtime dependency was introduced. No full dependency vulnerability or comprehensive security audit was performed; SEC-013 and SEC-020 remain Not Assessed.
- Known limitations: Parsing is syntactic; only relative local module imports can resolve, and JavaScript call sites do not create `CALLS` edges. Python, Java, Go, C#, Rust, PHP, Perl, Ruby, and Shell/PowerShell remain planned.
- Milestone status: Phase 6.3 is Completed; Phase 6 overall remains In Progress.
- Exact next action: Phase 6.4 is Python support; begin it only when explicitly requested.

## Phase 6.4 completion record - 2026-11-26: Python support

- Vendored the Tree-sitter Python grammar at the upstream revision documented in `engine/third_party/tree-sitter-python/UPSTREAM.md`, including its MIT license.
- Added parsing for `.py` and `.pyi` files. Common classes, methods, nested functions, module/class assignments, imports, and function call sites are extracted and persisted.
- Relative imports resolve to indexed Python files and package `__init__` modules within the workspace; non-relative imports remain unresolved.
- Added parser and workspace tests for deterministic IDs, line-only shifts, syntax diagnostics, nested functions, relative imports, `.pyi` declarations, call-site persistence, and unchanged repeat scans.
- Files added or changed: `engine/third_party/tree-sitter-python/`, `engine/src/cpp_parser.cpp`, `engine/src/cpp_parser.hpp`, `engine/src/main.cpp`, `engine/CMakeLists.txt`, `engine/tests/parser_python_test.cpp`, Python fixtures, `engine/tests/engine_index_test.cpp`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-023; NFR-005 covers unchanged Python source and stub files.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 15/15 tests.
- Security checks: Reviewed parser routing, relative-import path normalization/workspace containment, and vendored grammar provenance/license. No network access, credentials, or runtime dependency was introduced. No full dependency vulnerability or comprehensive security audit was performed; SEC-013 and SEC-020 remain Not Assessed.
- Known limitations: Parsing is syntactic; only relative imports are resolved, and Python call sites do not create `CALLS` edges. Java, Go, C#, Rust, PHP, Perl, Ruby, and Shell/PowerShell remain planned.
- Milestone status: Phase 6.4 is Completed; Phase 6 overall remains In Progress.
- Exact next action: Phase 6.5 is Java support; begin it only when explicitly requested.

## Phase 6.5 completion record - 2026-11-27: Java support

- Vendored the Tree-sitter Java grammar at revision `e10607b45ff745f5f876bfa3e94fbcc6b44bdc11`, with its upstream MIT license and provenance documented in `engine/third_party/tree-sitter-java/UPSTREAM.md`.
- Added `.java` parser routing and workspace indexing. Extracted package-qualified classes, interfaces, enums, records, annotation types, fields, enum constants, constructors, methods, imports, and method/object-construction call sites.
- Explicit package/type imports resolve to matching indexed workspace `.java` files. Wildcard and static-member imports remain unresolved. Java call sites are stored but are not resolved into `CALLS` relationships.
- Added parser checks for type/member extraction, overload IDs, deterministic IDs across repeated parses and line-only shifts, imports, calls, and malformed syntax; added workspace checks for Java file classification, package import resolution, persisted call sites, foreign keys, and repeat scans.
- Files added or changed: `engine/third_party/tree-sitter-java/`, `engine/src/cpp_parser.cpp`, `engine/src/cpp_parser.hpp`, `engine/src/main.cpp`, `engine/CMakeLists.txt`, `engine/tests/parser_java_test.cpp`, Java fixtures, `engine/tests/engine_index_test.cpp`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-024; NFR-001, NFR-002, and NFR-005 apply to Java deterministic identity, line-shift stability, and unchanged-file scans.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 16/16 tests.
  - `git diff --check` - passed; note that the workspace files are currently untracked in Git, so this check does not inspect their contents as a tracked diff.
- Security checks: Reviewed Java parser routing, explicit package-import candidate construction and indexed-workspace resolution, and vendored grammar provenance/license. No network access, credentials, or runtime dependency was introduced. No full dependency vulnerability or comprehensive security audit was performed; SEC-013 and SEC-020 remain Not Assessed.
- Known limitations: Parsing/import resolution are syntactic; Java wildcard and static-member imports remain unresolved, and Java call sites do not create `CALLS` edges. Go, C#, Rust, PHP, Perl, Ruby, and Shell/PowerShell remain planned.
- Milestone status: Phase 6.5 is Completed; Phase 6 overall remains In Progress.
- Exact next action: Go support is the next planned milestone; begin it only when explicitly requested.

## TypeScript configuration repair - 2026-11-27

- Updated `tsconfig.json` to include only `src/**/*.ts` and exclude native-engine fixtures plus generated directories, preventing `.ts` files under `engine/tests` from being checked against the extension `rootDir`.
- Added `"type": "commonjs"` to `package.json` to make the extension package module mode explicit for Node16 TypeScript module resolution.
- Fixed the lint warning in `src/extension.ts` by bracing the `if (settled)` guard.
- Verification:
  - `npx tsc -p tsconfig.json --noEmit` - passed.
  - `npm run lint` - passed with zero errors and no warnings after the guard fix.
  - `npm run compile` - passed.

## Phase 6.6 completion record - 2026-11-27: Go support

- Vendored the Tree-sitter Go grammar at revision `2346a3ab1bb3857b48b29d779a1ef9799a248cd7`, with its upstream MIT license and provenance documented in `engine/third_party/tree-sitter-go/UPSTREAM.md`.
- Added `.go` parser routing and workspace indexing. Extracted package-qualified structs, interfaces, type aliases, fields, interface methods, receiver methods, functions, constants, variables, imports, and call sites.
- Go import paths are stored as module dependencies and resolve to workspace package directories only when exactly one indexed `.go` file exists in the normalized directory candidate.
- Added parser checks for package/type/member extraction, receiver-qualified methods, overload-independent IDs, repeated-parse stability, line-only shifts, imports, calls, and malformed syntax; added workspace checks for Go file classification, package import resolution, persisted call sites, foreign keys, and repeat scans.
- Files added or changed: `engine/third_party/tree-sitter-go/`, `engine/src/cpp_parser.cpp`, `engine/src/cpp_parser.hpp`, `engine/src/main.cpp`, `engine/CMakeLists.txt`, `engine/tests/parser_go_test.cpp`, Go fixtures, `engine/tests/engine_index_test.cpp`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-025; NFR-001, NFR-002, and NFR-005 apply to Go deterministic identity, line-shift stability, and unchanged-file scans.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 17/17 tests.
  - `git diff --check` - passed; note that workspace files are currently untracked in Git, so tracked-diff checks do not cover the untracked additions.
- Security checks: Reviewed Go parser routing, slash-normalized package import candidates, single-file package ambiguity handling, and vendored grammar provenance/license. No network access, credentials, or runtime dependency was introduced. No full dependency vulnerability or comprehensive security audit was performed; SEC-013 and SEC-020 remain Not Assessed.
- Known limitations: Parsing/import resolution are syntactic; Go modules, build constraints, package loading, and compiler-level type resolution are unsupported, and Go call sites do not create `CALLS` edges. C#, Rust, PHP, Perl, Ruby, and Shell/PowerShell remain planned.
- Milestone status: Phase 6.6 is Completed; Phase 6 overall remains In Progress.
- Exact next action: C# support is the next planned milestone; begin it only when explicitly requested.

## Phase 6.7 completion record - 2026-11-27: C# support

- Vendored the Tree-sitter C# grammar and external scanner at revision `e3971fcb53bf5573a7e0d4ff6db46d2a77a4bf71`, with the upstream MIT license and provenance documented in `engine/third_party/tree-sitter-c-sharp/UPSTREAM.md`.
- Added `.cs` parser routing and workspace indexing. Extracted namespace-qualified classes, structs, interfaces, records, enums, enumerators, fields, properties, constructors, methods, delegates, using directives, invocations, and object creation call sites.
- C# namespace using directives resolve to workspace namespace directories only when exactly one indexed `.cs` file exists in the normalized directory candidate.
- Added parser checks for namespace/type/member extraction, overloaded methods, deterministic IDs, repeated parses, line-only shifts, imports, calls, and malformed syntax; added workspace checks for C# file classification, namespace import resolution, persisted call sites, foreign keys, and repeat scans.
- Files added or changed: `engine/third_party/tree-sitter-c-sharp/`, `engine/src/cpp_parser.cpp`, `engine/src/cpp_parser.hpp`, `engine/src/main.cpp`, `engine/CMakeLists.txt`, `engine/tests/parser_csharp_test.cpp`, C# fixtures, `engine/tests/engine_index_test.cpp`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-026; NFR-001, NFR-002, and NFR-005 apply to C# deterministic identity, line-shift stability, and unchanged-file scans.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 18/18 tests.
  - `git diff --check` - passed; workspace files are still untracked, so tracked-diff checks do not cover untracked additions.
- Security checks: Reviewed C# parser routing, namespace using normalization, single-file namespace ambiguity handling, external scanner linkage, and vendored grammar provenance/license. No network access, credentials, or runtime dependency was introduced. No full dependency vulnerability or comprehensive security audit was performed; SEC-013 and SEC-020 remain Not Assessed.
- Known limitations: Parsing/import resolution are syntactic; project references, assemblies, NuGet dependencies, build properties, and compiler-level type resolution are unsupported, and C# call sites do not create `CALLS` edges. Rust, PHP, Perl, Ruby, and Shell/PowerShell remain planned.
- Milestone status: Phase 6.7 is Completed; Phase 6 overall remains In Progress.
- Exact next action: Rust support is the next planned milestone; begin it only when explicitly requested.

## Phase 6.8 completion record - 2026-11-27: Rust support

- Vendored the Tree-sitter Rust grammar and external scanner at revision `77a3747266f4d621d0757825e6b11edcbf991ca5`, with the upstream MIT license and provenance documented in `engine/third_party/tree-sitter-rust/UPSTREAM.md`.
- Added `.rs` parser routing and workspace indexing. Extracted modules, structs, unions, enums, variants, traits, type aliases, fields, functions, impl-associated functions, constants, statics, let bindings, use declarations, and call sites.
- Rust module/use dependencies are stored and local module candidates resolve to indexed `.rs` files or `mod.rs` directories.
- Added parser checks for Rust type/member extraction, impl-qualified functions, deterministic IDs, repeated parses, line-only shifts, imports, calls, and malformed syntax; added workspace checks for Rust file classification, module resolution, call-site persistence, foreign keys, and repeat scans.
- Files added or changed: `engine/third_party/tree-sitter-rust/`, `engine/src/cpp_parser.cpp`, `engine/src/cpp_parser.hpp`, `engine/src/main.cpp`, `engine/CMakeLists.txt`, `engine/tests/parser_rust_test.cpp`, Rust fixtures, `engine/tests/engine_index_test.cpp`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-027; NFR-001, NFR-002, and NFR-005 apply to Rust deterministic identity, line-shift stability, and unchanged-file scans.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 19/19 tests.
  - `git diff --check` - passed; workspace files are untracked, so tracked-diff checks do not cover untracked additions.
- Security checks: Reviewed Rust parser routing, local module/use candidate construction, external scanner linkage, and vendored grammar provenance/license. No network access, credentials, or runtime dependency was introduced. No full dependency vulnerability or comprehensive security audit was performed; SEC-013 and SEC-020 remain Not Assessed.
- Known limitations: Parsing/module resolution are syntactic; Cargo resolution, macros, traits, lifetimes, ownership, and compiler-level type resolution are unsupported, and Rust call sites do not create `CALLS` edges. PHP, Perl, Ruby, and Shell/PowerShell remain planned.
- Milestone status: Phase 6.8 is Completed; Phase 6 overall remains In Progress.
- Exact next action: PHP support is the next planned milestone; begin it only when explicitly requested.

## Phase 6.9 completion record - 2026-11-27: PHP support

- Completed the PHP-only Tree-sitter grammar integration, including the shared external scanner header missing from the partial vendor copy, and documented the pinned upstream revision and MIT license.
- Added `.php` parser routing and workspace indexing for namespace-qualified classes, interfaces, traits, enums, functions, methods, properties, constants, enum cases, imports, and syntactic calls. Both semicolon-style and bracketed namespaces are handled.
- Added conservative namespace-import resolution to exact indexed `.php` file paths under the workspace root. Aliases are stripped only for candidate construction; grouped and namespace-relative imports, external packages, and unmatched candidates remain unresolved.
- Added parser fixtures and tests for extraction, deterministic IDs, line-only shifts, syntax errors, imports, and call-site callers. Added workspace integration coverage for symbols, import resolution and unresolved imports, call sites, repeat scans, and foreign-key integrity.
- Files added or changed: `engine/third_party/tree-sitter-php/` (including `common/scanner.h`), `engine/src/cpp_parser.cpp`, `engine/src/main.cpp`, `engine/CMakeLists.txt`, `engine/tests/parser_php_test.cpp`, `engine/tests/php_sample.php`, `engine/tests/php_helper.php`, `engine/tests/engine_index_test.cpp`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-028; NFR-001, NFR-002, and NFR-005 apply to deterministic identity, line-shift stability, and unchanged-file scans.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 20/20 tests.
  - `git diff --check` - passed; the repository worktree is mostly untracked, so this check does not inspect untracked file contents.
- Security checks: Reviewed parser routing, import normalization, workspace-root path bounds, scanner linkage, and grammar provenance/license. No network access, credentials, or runtime dependency was introduced. No full dependency vulnerability or comprehensive security audit was performed; SEC-013 and SEC-020 remain Not Assessed.
- Known limitations: Parsing and import resolution are syntactic. Composer autoloading, PSR-4 mappings, grouped and namespace-relative imports, dynamic loading, case-insensitive filesystem behavior, compiler/runtime semantics, and PHP `CALLS` relationships are unsupported.
- Milestone status: Phase 6.9 is Completed; Phase 6 overall remains In Progress.
- Exact next action: Perl support is the next planned milestone; begin it only after an explicit continuation request.

## Phase 6.10 completion record - 2026-11-27: Perl support

- Added the pinned Tree-sitter Perl release grammar and documented upstream revision `42f05ca7d82fddc9ef3fb58b4d287bda46bebc96` and its MIT license.
- Added `.pl` and `.pm` parser routing and workspace indexing for packages, modern classes and roles, subroutines, methods, package variables, class fields, static `use` and quoted `require` dependencies, and syntactic function/method calls.
- Added conservative local resolution: `use` package names map from `::` to workspace-root `.pm` paths; quoted `require` paths are resolved only against indexed workspace files. CPAN modules, `@INC`, dynamic loading, and external runtime semantics are not inferred.
- Added parser fixtures and tests for symbols, dependencies, calls, syntax diagnostics, deterministic IDs, and line-only shifts. Added workspace integration coverage for dependency resolution, call-site persistence, foreign-key integrity, and repeated scans.
- Fixed Perl block traversal to account for class, role, and package blocks represented as unnamed-field `block` children in the grammar.
- Files added or changed: `engine/third_party/tree-sitter-perl/` (including `UPSTREAM.md`), `engine/src/cpp_parser.cpp`, `engine/src/cpp_parser.hpp`, `engine/src/main.cpp`, `engine/CMakeLists.txt`, `engine/tests/parser_perl_test.cpp`, `engine/tests/perl_sample.pl`, `engine/tests/perl_helper.pm`, `engine/tests/engine_index_test.cpp`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-029; NFR-001, NFR-002, and NFR-005 apply to deterministic identity, line-shift stability, and unchanged-file scans.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 21/21 tests.
  - Perl parser and workspace integration tests passed independently before the full suite.
- Security checks: Reviewed parser dispatch, static dependency candidate construction and workspace-index resolution, and the vendored grammar revision/license. No network access, credentials, or runtime dependency was introduced. No full dependency vulnerability or comprehensive security audit was performed; SEC-013 and SEC-020 remain Not Assessed.
- Known limitations: Parsing and import resolution are syntactic; CPAN, `@INC`, dynamic `require`, runtime evaluation, and Perl compiler semantics are unsupported. Perl call sites are persisted but do not create `CALLS` relationships. MSVC emitted warnings in the vendored grammar's `tsp_unicode.h`; the native build completed successfully.
- Milestone status: Phase 6.10 is Completed; Phase 6 overall remains In Progress.
- Exact next action: Phase 6.11 is Ruby support; stop here and begin it only after an explicit continuation request.

## Phase 6.11 completion record - 2026-11-27: Ruby support

- Added the pinned Tree-sitter Ruby grammar and documented upstream revision `ad907a69da0c8a4f7a943a7fe012712208da6dee` and its MIT license.
- Added `.rb` parser routing and workspace indexing for modules, classes, methods, singleton methods, constants, instance/class variables, static `require` and `require_relative` string literals, and syntactic calls.
- Added bounded local dependency resolution: `require_relative` resolves from the requiring file's directory; `require` tries workspace-root candidates. Extensionless paths try `.rb`; dynamic, interpolated, and escaped strings remain unresolved.
- Added parser fixtures and tests for symbols, calls, static dependencies, syntax diagnostics, deterministic IDs, and line-only shifts. Added workspace integration coverage for dependency resolution and path containment, call-site persistence, foreign-key integrity, and repeated scans.
- Files added or changed: `engine/third_party/tree-sitter-ruby/` (including `UPSTREAM.md`), `engine/src/cpp_parser.cpp`, `engine/src/cpp_parser.hpp`, `engine/src/main.cpp`, `engine/CMakeLists.txt`, `engine/tests/parser_ruby_test.cpp`, `engine/tests/ruby_sample.rb`, `engine/tests/ruby_helper.rb`, `engine/tests/engine_index_test.cpp`, `requirement.md`, `architecture.md`, `README.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-030; NFR-001, NFR-002, and NFR-005 apply to deterministic identity, line-shift stability, and unchanged-file scans.
- Verification:
  - `cmake --build engine\build --config Debug` - passed.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 22/22 tests.
  - Ruby parser and workspace indexing tests passed independently before the full suite.
- Security checks: Reviewed parser dispatch, static literal filtering, require candidate construction, workspace containment, and the pinned grammar/license. No runtime dependency was introduced. No full dependency vulnerability or comprehensive security audit was performed; SEC-013 and SEC-020 remain Not Assessed.
- Known limitations: Parsing and dependency resolution are syntactic; gem/load-path resolution, `load`, dynamic/interpolated requires, escaped path strings, Ruby runtime semantics, and Ruby `CALLS` relationships are unsupported.
- Milestone status: Phase 6.11 is Completed; Phase 6 overall remains In Progress.
- Exact next action: Phase 6.12 is Shell and PowerShell support; stop here and begin it only after an explicit continuation request.

## Phase 6.12 completion record - 2026-11-27: Shell and PowerShell support

- Added pinned Bash and PowerShell Tree-sitter grammars with MIT licenses and upstream revision records.
- Added `.sh`, `.ps1`, `.psm1`, and `.psd1` routing to Shell and PowerShell parsers.
- Added Shell extraction for functions, assignments, static `source`/`.` paths, and command call sites.
- Added PowerShell extraction for functions, classes, methods, class properties, top-level variables, static `Import-Module` paths, and command call sites.
- Added conservative dependency resolution: only explicit static relative paths resolve, and only to indexed `.sh` or PowerShell files within the workspace. Extensionless paths try supported language-specific extensions; dynamic expressions and search-path/module-name behavior remain unresolved.
- Added parser tests for symbols, calls, static dependencies, syntax errors, deterministic IDs, and line-shift stability. Added workspace tests for `.sh`, `.ps1`, `.psm1`, and `.psd1` detection, dependency resolution, unresolved paths, call-site persistence, foreign-key integrity, and repeated scans.
- Files added or changed: `engine/third_party/tree-sitter-bash/` (including `UPSTREAM.md`), `engine/third_party/tree-sitter-powershell/` (including `UPSTREAM.md`), `engine/src/cpp_parser.cpp`, `engine/src/cpp_parser.hpp`, `engine/src/main.cpp`, `engine/CMakeLists.txt`, `engine/tests/parser_shell_test.cpp`, `engine/tests/parser_powershell_test.cpp`, `engine/tests/shell_sample.sh`, `engine/tests/shell_helper.sh`, `engine/tests/powershell_sample.ps1`, `engine/tests/powershell_helper.psm1`, `engine/tests/engine_index_test.cpp`, `README.md`, `requirement.md`, `architecture.md`, `security_checks.md`, `project_plan.md`, and `progress.md`.
- Requirements completed: FR-031 and FR-032; NFR-001, NFR-002, and NFR-005 apply to deterministic identity, line-shift stability, and unchanged-file scans.
- Verification:
  - `cmake --build engine\build --config Debug --parallel 4` - passed.
  - Targeted Shell and PowerShell CTest selection - passed, 2/2 tests.
  - Targeted workspace SQLite integration test - passed, 1/1 test.
  - `ctest --test-dir engine\build -C Debug --output-on-failure` - passed, 24/24 tests.
- Security checks: Reviewed parser dispatch, literal path filtering, relative candidate construction, indexed-file matching, workspace-relative path checks, and pinned grammar/license records. Dynamic paths and search-path/module-name resolution remain unresolved. No runtime dependency was introduced. No full dependency vulnerability or comprehensive security audit was performed; SEC-013 and SEC-020 remain Not Assessed.
- Known limitations: Parsing is syntactic; shell expansion, `PATH` lookup, PowerShell module search paths, dynamic/imported values, runtime semantics, and Shell/PowerShell `CALLS` relationships are unsupported.
- Milestone status: Phase 6.12 is Completed; Phase 6 overall remains In Progress.
- Exact next action: Phase 7 is build and execution relationship analysis; stop here and begin it only after an explicit continuation request.
