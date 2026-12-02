# Architecture

## Current status

Interactive HTML relationship export replaces the earlier Markdown export. A standalone browser interaction and VS Code webview rendering and selection were tested. The existing index may be stale or incomplete.

Phases 1-9, Phase 10, Phase 11.1 through 11.2b, and Phase 11.3a-b are implemented. Phase 10.4's broader graph navigation remains unfinished. Phase 11.3c automated VS Code cancellation and watcher recovery verification passed; interactive verification is pending.

## Implemented components

- `src/extension.ts` registers the VS Code workspace-analysis command and CodeScope activity-bar view, launches the native engine, and updates the overview after successful analysis.
- `src/projectOverview.ts` provides the activity-bar project summary tree from the most recent successful analysis in the current extension session.
- `src/explorer.ts` provides the indexed file and symbol tree and strict explorer JSON parsing.
- `src/impactView.ts` provides relationship and impact tree data and strict graph-impact JSON parsing.
- `src/relationshipReport.ts` validates the native graph snapshot and projects evidence to files and build targets; its prior Markdown renderer remains available internally. `src/relationshipGraph.ts` selects a file's symbols and directly connected external symbols without recursive traversal. `src/relationshipHtml.ts` creates standalone HTML; `src/relationshipWebview.ts` renders the two Mermaid views. `src/extension.ts` saves the HTML and opens it in a webview.
- `src/extension.ts` registers workspace file-system watchers with ignored-path filtering and debounced reanalysis.
- `src/watcherScheduler.ts` coalesces pending watcher paths, waits for active analyses, and schedules follow-up scans. Failed automatic runs retain pending work in memory for a later user action or file event; workspace changes clear the queue.
- `engine/src/main.cpp` scans a workspace, hashes files with OpenSSL, and persists project, file, analysis-run, symbol, and relationship records in SQLite under `.codescope`.
- `engine/src/cpp_parser.cpp` and `engine/src/cpp_parser.hpp` provide the shared Tree-sitter C, C++, TypeScript, TSX, JavaScript, JSX, Python, Java, Go, C#, Rust, PHP, Perl, Ruby, Bash/Shell, and PowerShell parsers used by the workspace engine and standalone parser tests.
- `engine/src/cmake_target_parser.cpp` statically extracts simple `add_executable` and `add_library` declarations from workspace CMake configuration files; it never invokes CMake.
- `engine/src/build_invocation_parser.cpp` extracts supported direct build-tool command lines from Shell, PowerShell, and Makefile-family files without executing them.
- `engine/tests/parser_test.cpp` is the parser CLI harness. It prints symbol and relationship records for a supplied source file.
- Inheritance relationships are collected as pending qualified-name pairs, then resolved after symbol extraction so declaration order does not affect endpoint lookup.
- `engine/third_party/tree-sitter-cpp` contains the C++ grammar used by the parser harness.
- `engine/third_party/tree-sitter-c` contains the C grammar used for `.c` workspace files.
- `engine/third_party/tree-sitter-typescript` contains the TypeScript and TSX grammars used for `.ts`, `.tsx`, `.mts`, and `.cts` files.
- `engine/third_party/tree-sitter-javascript` contains the JavaScript grammar used for `.js`, `.jsx`, `.mjs`, and `.cjs` files.
- `engine/third_party/tree-sitter-python` contains the Python grammar used for `.py` and `.pyi` files.
- `engine/third_party/tree-sitter-java` contains the Java grammar used for `.java` files.
- `engine/third_party/tree-sitter-go` contains the Go grammar used for `.go` files.
- `engine/third_party/tree-sitter-c-sharp` contains the C# grammar used for `.cs` files.
- `engine/third_party/tree-sitter-rust` contains the Rust grammar used for `.rs` files.
- `engine/third_party/tree-sitter-php` contains the PHP-only grammar and shared external scanner used for `.php` files.
- `engine/third_party/tree-sitter-perl` contains the Tree-sitter Perl grammar used for `.pl` and `.pm` files.
- `engine/third_party/tree-sitter-ruby` contains the Tree-sitter Ruby grammar used for `.rb` files.
- `engine/third_party/tree-sitter-bash` contains the Tree-sitter Bash grammar used for `.sh` files.
- `engine/third_party/tree-sitter-powershell` contains the Tree-sitter PowerShell grammar used for `.ps1`, `.psm1`, and `.psd1` files.

The parser builds qualified symbol names from namespace scope and the full enclosing class-scope stack. Symbols in anonymous namespaces use `(anonymous namespace)` as a scope component. Callable and class symbols record whether they are definitions and a canonical matching signature separate from their displayed/source signature. Function parameter names and default values are excluded from that matching signature; parameter types and method cv/ref qualifiers remain.

## Data flow

Report export reads a project-scoped snapshot using `--graph-snapshot` in a read-only SQLite transaction. The overview retains file-to-file edges, projects cross-file symbol edges to their files, and collapses indexed target-to-source, script-to-launch-target and script-to-associated-build-target paths. Selecting a file displays its indexed symbols and symbol edges with at least one endpoint in that file; other connected external symbols appear but are not expanded. The saved export embeds the snapshot, bundled Mermaid code and third-party license notices into one HTML file. The VS Code webview uses equivalent data and a local extension bundle instead of inlining the large script; its local resource access is restricted to the extension's `dist` directory. A nonce-based CSP blocks other script sources, graph data is escaped, and Mermaid runs in strict mode. No scan or AI inference is performed. Large graphs can consume significant browser resources; indexed labels and paths may be sensitive, and unresolved or unindexed relationships are absent.

```text
VS Code command
    -> native workspace indexer
        -> workspace file scan and SHA-256
        -> Tree-sitter C, C++, TypeScript, TSX, JavaScript, JSX, Python, Java, Go, C#, Rust, PHP, Perl, Ruby, Bash/Shell, or PowerShell parser for new/changed supported source files
        -> workspace-wide declaration, call, inheritance, and reference resolution
        -> static CMake target and explicitly declared artifact-path extraction
        -> static build invocation inventory and exact unique output-path association
        -> static Shell/PowerShell executable launch inventory
        -> local SQLite index (files, symbols, relationships, build targets, invocations, process launches)
        -> JSON summary to extension output channel

Parser CLI harness
    -> source file
    -> Tree-sitter syntax tree for the selected source language
    -> symbol / relationship records and deterministic symbol IDs
    -> console output
```

The activity-bar overview currently displays project name, file totals, unknown-file count, and language counts from the successful analysis response. Its summary is held in memory and resets when the workspace changes or the extension restarts; it does not independently query the SQLite index. Symbol and relationship records remain unexposed in the UI.

## Symbol identity

The C, C++, TypeScript, TSX, JavaScript, JSX, Python, Java, Go, C#, Rust, PHP, Perl, Ruby, Shell, and PowerShell parsers combine source file path, symbol kind, qualified name, and signature with separators, then compute a 64-bit FNV-1a hash. Windows backslashes in the input path are normalized to `/`. Source coordinates are intentionally excluded, so line-only edits do not affect symbol IDs. The 16-digit result is for deterministic identification, not cryptographic use.

## C source parsing

Files with the `.c` extension use the vendored Tree-sitter C grammar. The parser reuses the common extraction and persistence pipeline for C structs, unions, enums and enumerators, typedef aliases, functions, include directives, and function call sites. C call sites and includes use the existing shared database tables; the workspace currently uses SQLite schema version 11. C function declarations and definitions can participate in the common declaration-to-definition matching where the existing textual signature matcher finds a unique match.

The parser does not perform compiler-level C type checking, macro expansion, or semantic call resolution. Only `.c` files use the C grammar at this stage; `.h` files retain the existing C++ header classification and parser path.

## TypeScript and TSX parsing

Files ending in `.ts`, `.tsx`, `.mts`, or `.cts` use the vendored Tree-sitter TypeScript grammar; `.tsx` files use its TSX grammar variant. Extraction covers common classes, interfaces, methods and fields, functions, arrow functions assigned to variables, top-level variables, type aliases, enums and members, namespace declarations, import/export module specifiers, and call sites. Symbols and call sites use the existing persistence tables without a schema migration.

Module imports and re-exports are stored as `file_dependencies` with style `module`. Relative specifiers resolve against indexed workspace files by exact path or a bounded set of TypeScript extensions and `index` candidates. Package and other non-relative specifiers remain unresolved. The current call resolver is C++-specific and does not create TypeScript `CALLS` edges. Type and module resolution are syntactic, not compiler-level semantic analysis.

The TypeScript grammar is vendored at the revision documented in `engine/third_party/tree-sitter-typescript/UPSTREAM.md`, under its included MIT license.

## JavaScript and JSX parsing

Files ending in `.js`, `.jsx`, `.mjs`, or `.cjs` use the vendored Tree-sitter JavaScript grammar, which supports JSX syntax. Extraction covers common classes, methods and fields, function declarations, arrow functions assigned to variables, top-level variables, imports/re-exports, and call sites. Symbols and call sites use the existing persistence tables without a schema migration.

Relative module imports and re-exports are stored as `file_dependencies` and resolve to indexed workspace paths by exact spelling or a bounded set of JavaScript and TypeScript extensions and `index` candidates. Package and other non-relative specifiers remain unresolved. JavaScript call sites do not currently create `CALLS` edges; module and type resolution are syntactic.

The JavaScript grammar is vendored at the revision documented in `engine/third_party/tree-sitter-javascript/UPSTREAM.md`, under its included MIT license.

## Python parsing

Files ending in `.py` or `.pyi` use the vendored Tree-sitter Python grammar. Extraction covers common classes, methods, functions (including nested functions), module/class assignments, imports, and call sites. Symbols and call sites use the existing persistence tables without a schema migration.

Python imports are stored as `file_dependencies` with style `module`. Relative imports resolve against indexed workspace files using `.py`, `.pyi`, and package `__init__` candidates; absolute imports remain unresolved. Python call sites do not currently create `CALLS` edges. Parsing and import resolution are syntactic and do not implement Python package execution or type analysis.

The Python grammar is vendored at the revision documented in `engine/third_party/tree-sitter-python/UPSTREAM.md`, under its included MIT license.

## Java parsing

Files ending in `.java` use the vendored Tree-sitter Java grammar. Extraction covers package-qualified classes, interfaces, enums, records, annotation types, constructors, methods, fields, enum constants, imports, and syntactic method/object-construction call sites. Java symbols and call sites use the existing persistence tables without a schema migration.

Java imports are stored as `file_dependencies` with style `module`. Explicit package/type imports are matched to indexed `.java` files under the workspace root. Wildcard imports and static-member imports remain unresolved; the resolver does not model Java classpaths, modules, or compiler semantics. Java call sites are not resolved into `CALLS` relationships.

The Java grammar is vendored at the revision documented in `engine/third_party/tree-sitter-java/UPSTREAM.md`, under its included MIT license.

## Go parsing

Files ending in `.go` use the vendored Tree-sitter Go grammar. Extraction covers the package name, structs, interfaces, type aliases, fields, interface methods, methods, functions, constants, variables, imports, and syntactic call expressions. Package-qualified names use the declared Go package name for package symbols and receiver type scopes for methods.

Go import declarations are stored as `file_dependencies` with style `module`. Workspace resolution normalizes import paths to slash-separated candidates and conservatively binds a package directory only when exactly one indexed `.go` file is in that directory. Module cache resolution, build constraints, and compiler-level package loading are not implemented. Go call sites are persisted but do not currently create `CALLS` relationships.

The Go grammar is vendored at the revision documented in `engine/third_party/tree-sitter-go/UPSTREAM.md`, under its included MIT license.

## C# parsing

Files ending in `.cs` use the vendored Tree-sitter C# grammar and external scanner. Extraction covers namespace-qualified classes, structs, interfaces, records, enums and enumerators, fields, properties, constructors, methods, delegates, using directives, and syntactic invocations/object creation. Symbols and call sites use the existing persistence tables without a schema migration.

C# `using` directives are stored as `file_dependencies` with style `module`. Workspace resolution normalizes namespace names to slash-separated candidates and conservatively binds a namespace directory only when exactly one indexed `.cs` file is in that directory. Project references, assemblies, NuGet packages, and compiler-level type resolution are not implemented. C# call sites do not create `CALLS` relationships.

The C# grammar is vendored at the revision documented in `engine/third_party/tree-sitter-c-sharp/UPSTREAM.md`, under its included MIT license.

## Rust parsing

Files ending in `.rs` use the vendored Tree-sitter Rust grammar and external scanner. Extraction covers modules, structs, unions, enums and variants, traits, type aliases, fields, functions/signatures, impl-associated functions, constants, statics, let bindings, `use` declarations, and syntactic call expressions. Module scopes and impl type names qualify associated symbols where available.

Rust `mod` and `use` declarations are stored as `file_dependencies` with style `module`. Workspace resolution supports relative module candidate files and `mod.rs` directories; Rust crate roots, Cargo resolution, macros, traits, and compiler-level type resolution are not implemented. Rust call sites are persisted but do not currently create `CALLS` relationships.

The Rust grammar is vendored at the revision documented in `engine/third_party/tree-sitter-rust/UPSTREAM.md`, under its included MIT license.

## PHP parsing

Files ending in `.php` use the vendored PHP-only Tree-sitter grammar and its shared external scanner. Extraction covers namespace-qualified classes, interfaces, traits, enums, functions and methods, properties, constants, enum cases, `use` declarations, and syntactic function/method/object-construction call sites. Symbols and call sites use the existing persistence tables without a schema migration. Both bracketed and semicolon-style namespace declarations are handled.

Namespace imports are stored as `file_dependencies` with style `module`. Resolution maps explicit PHP namespace names to exact `.php` paths under the workspace root; aliases are removed for candidate construction. Composer autoload maps, PSR-4 roots, namespace-relative imports, grouped imports, dynamic loading, external packages, and case-insensitive filesystem behavior are not inferred. PHP call sites are persisted but do not currently create `CALLS` relationships.

The PHP-only grammar and shared scanner are pinned and documented in `engine/third_party/tree-sitter-php/UPSTREAM.md`, under the included MIT license.

## Perl parsing

Files ending in `.pl` or `.pm` use the vendored Tree-sitter Perl grammar. Extraction covers package declarations, modern class and role declarations, subroutines and methods, package-level variables and class fields, static `use` statements, quoted `require` paths, and syntactic function/method calls. Symbols and call sites use the existing persistence tables without a schema migration.

Perl dependencies are stored as `file_dependencies`: `use` package names use the `module` style and static quoted `require` paths use the `quoted` style. Package names are normalized from `::` to path separators and resolve only to indexed `.pm` candidates under the workspace root; quoted paths resolve only to indexed workspace candidates. CPAN modules, `@INC`, runtime/dynamic loading, and Perl compiler semantics are not modeled. Perl call sites are persisted but do not currently create `CALLS` relationships.

The Perl grammar is pinned and documented in `engine/third_party/tree-sitter-perl/UPSTREAM.md`, under its included MIT license.

## Ruby parsing

Files ending in `.rb` use the vendored Tree-sitter Ruby grammar. Extraction covers modules, classes, instance and singleton methods, top-level methods, constants, instance/class variables, static `require` and `require_relative` string literals, and syntactic calls. Symbols and call sites use the existing persistence tables without a schema migration.

Ruby dependencies are stored in `file_dependencies`: literal `require` uses style `quoted` and tries workspace-root candidates; literal `require_relative` uses style `relative` and resolves from the requiring file's directory. Extensionless paths also try `.rb`. Interpolated or escaped strings, dynamic loading, gem/load-path resolution, and compiler/runtime semantics are not modeled. Ruby call sites are persisted but do not currently create `CALLS` relationships.

The Ruby grammar is pinned and documented in `engine/third_party/tree-sitter-ruby/UPSTREAM.md`, under its included MIT license.

## Shell and PowerShell parsing

Files ending in `.sh` use the pinned Tree-sitter Bash grammar. Extraction covers function definitions, variable assignments, static `source`/`.` dependencies, and command call sites inside functions. Files ending in `.ps1`, `.psm1`, or `.psd1` use the pinned Tree-sitter PowerShell grammar. Extraction covers functions, classes, methods, class properties, top-level variables, static `Import-Module` dependencies, and command call sites inside functions or methods. Both parsers use the existing symbol, file-dependency, and call-site persistence tables without a schema migration.

Script dependency resolution is deliberately restricted to explicit static relative paths and indexed workspace files. Shell source paths resolve only to indexed `.sh` files; PowerShell module paths resolve only to indexed PowerShell script/module/manifest files, trying `.psm1`, `.psd1`, and `.ps1` for extensionless relative paths. Dynamic/interpolated strings, bare module names, `PATH` lookup, PowerShell module search paths, and runtime semantics are not inferred. Script call sites remain syntactic and do not create `CALLS` relationships.

The Bash grammar is pinned in `engine/third_party/tree-sitter-bash/UPSTREAM.md`; the PowerShell grammar is pinned in `engine/third_party/tree-sitter-powershell/UPSTREAM.md`. Both include their MIT license notices.

## Inheritance relationships

The parser retains each class's base-name expression and emits same-file resolved relationships for the standalone parser. During a successful workspace scan, the engine resolves stored base references against indexed class definitions across all workspace files. Unqualified bases are searched from the derived class's innermost namespace/class scope outward; qualified bases are matched by qualified name. A relationship stores stable symbol-ID endpoints and its ID is derived from relationship kind and endpoint IDs. Missing or ambiguous class definitions are reported and not guessed. Class declarations without definitions are not treated as inheritance targets.

## Declaration and definition matching

After a successful workspace scan, the engine compares indexed declarations and definitions by qualified name and canonical matching signature. An unambiguous match produces a stable `DEFINES` relationship from the declaration symbol to the definition symbol; symbol IDs remain file-specific. If more than one definition matches, the engine reports the ambiguity and emits no edge. Matching is textual rather than a full C++ semantic analysis, so aliases and complex template constraints may not be equivalent even when the compiler treats them as such.

## Symbol persistence

The engine stores symbols with their source file foreign key, kind, names, displayed signature, matching signature, definition status, access, and source range. Relationships retain their ID, kind, and symbol-ID endpoints, and are associated with their source file. On a changed supported source file, the engine replaces that file's symbols, parser-produced relationships, call sites, dependencies, inheritance inputs, and symbol-reference sites in the same file-level savepoint. After a successful scan it regenerates supported workspace-wide `DEFINES`, `CALLS`, `INHERITS`, and `REFERENCES` edges. File deletion cascades to its symbols and source-owned records. The existing `cpp_parse_hash` marker is reused to avoid reparsing successfully parsed unchanged supported source files.

The database schema version is stored in SQLite's `PRAGMA user_version`. Startup applies sequential migrations in `BEGIN IMMEDIATE` transactions and updates the version only after the migration succeeds. Version 1 creates the symbol-index schema or upgrades an unversioned legacy database; version 2 adds file-level include dependencies; version 3 adds call-site records; version 4 adds inheritance-reference and symbol-reference-site records; version 5 adds CMake build-target and declared-source tables; version 6 adds static build invocation records; version 7 adds compiler output path metadata; version 8 adds explicitly declared target artifact paths and a nullable invocation-to-target foreign key; version 9 adds static process launches with source-file and CMake-target foreign keys; version 10 adds process file-access records and optional links to indexed files; version 11 records analysis run mode, treating old runs as legacy. If a migration fails, its transaction is rolled back; a database with a newer or invalid version is rejected before indexing begins. Future schema changes should add a new sequential migration rather than modifying an already released migration.

## CMake target inventory

The workspace scanner discovers files named `CMakeLists.txt` and files with the `.cmake` extension. A bounded tokenizer parses literal target names and statically recognizable sources from `add_executable` and `add_library`, storing target records in `build_targets` and source declarations in `build_target_sources`. For executable targets only, it derives `artifact_path` when unconditional `RUNTIME_OUTPUT_DIRECTORY` in the exact constant `$<1:literal-path>` form plus literal `OUTPUT_NAME`, `PREFIX`, and `SUFFIX` declarations provide a complete path and the absolute output directory is inside the workspace. The constant generator expression prevents multi-config generators from appending a configuration subdirectory; other generator expressions, bare output directories, conditional properties, known output-property overrides, relative output directories, and default/platform-dependent paths remain unresolved. Target and source-reference IDs are deterministic and do not depend on source line numbers. Source paths are normalized relative to the declaring configuration file; only paths that remain inside the workspace are retained, and a source-file foreign key is set only when the normalized path matches an indexed file. Unresolved in-workspace source paths remain recorded without a file link.

The scan rebuilds the target inventory only after all discovered CMake files parse without syntax errors. If any CMake configuration is malformed, the previous target inventory is retained and workspace stale cleanup is skipped. CMake is never executed; variables, generator expressions, condition evaluation, imported/alias targets, toolchains, generated artifacts, and output properties other than the narrow explicit set above are not resolved.

## Static build invocation inventory

The scanner examines `.sh`, PowerShell script/module/manifest files, `Makefile`, `makefile`, `GNUmakefile`, and `.mk` files for direct, literal `cmake --build`, `make`/`gmake`, and `ninja` commands. It also recognizes direct `gcc`, `g++`, `clang`, `clang++`, `cc`, `c++`, `cl`, and `clang-cl` compiler commands only when they specify an output with `-o` or `/Fe`. It stores tool, source file and line, static build options, and any explicit compiler output path in `build_invocations`. Relative output paths are normalized from the workspace root and retained only when they remain workspace-relative; the scanner does not infer a process working directory or claim that an output exists. A compiler invocation's `build_target_id` is set only when the explicit output path exactly matches one unique CMake target `artifact_path`. IDs derive from the invoking file and command identity, not the source line; duplicate identical commands are distinguished by occurrence order. The scanner ignores comments, variable/command expansion, shell operators, wrapped invocations, and unrecognized option forms. It records observations only and never invokes a build tool or compiler. The association identifies matching declarations, not proof of a generated file or causal build relationship.

## Static executable launches

The scanner recognizes direct absolute executable paths in `.sh`, `.ps1`, and `.psm1` files. Shell direct commands and `exec`, plus PowerShell call-operator commands, are accepted only when their static path matches exactly one eligible CMake executable target artifact. `process_launches` stores the script file ID, target ID, JSON-encoded static argument vector, source line, and deterministic ID. IDs exclude line numbers and distinguish repeated identical launch occurrences by order. The engine does not execute scripts, verify that the artifact exists, or infer the script's working directory.

## Static process file access

For an accepted launch, the parser recognizes Shell `<`, `>`, `>>`, `1>`, `1>>`, `2>`, and `2>>`, and PowerShell `>`, `>>`, `1>`, `1>>`, `2>`, and `2>>` redirections. It also recognizes explicit `--input`, `--input-file`, `-i`, `--output`, `--output-file`, and `-o` file operands, including `--input=path` and `--output=path` forms. These conventions produce `STDIN_FROM`, `STDOUT_TO`, `STDERR_TO`, `READS_FILE`, or `WRITES_FILE` access kinds, with read, truncate, append, or write modes.

`process_file_accesses` stores a deterministic ID, launch ID, access kind/mode, normalized workspace-relative path, project ID, and an optional indexed-file ID, with indexes for project, launch, and file lookups. Paths must be absolute and `weakly_canonical`-contained in the canonical workspace. Inputs must identify an indexed file; declared outputs may point to a not-yet-existing file and then have no file foreign key. Relative paths are not resolved because the script's process working directory is unknown. Pipelines, here-documents, dynamic/ambiguous redirections, unsupported PowerShell input syntax, unrecognized CLI options, and inferred runtime file access are not modeled. Process file-access rows cascade with their launch. These records are persisted separately and are not yet part of unified graph traversal.

## C, C++, TypeScript, JavaScript, Python, and Java dependencies

The C/C++ parsers extract Tree-sitter `preproc_include` nodes into include records with stable IDs derived from the source path, include style, and include path. The TypeScript and JavaScript parsers extract import and re-export module specifiers; the Python and Java parsers extract import module names. The workspace engine stores these records in `file_dependencies`, separate from symbol-to-symbol relationships. Quoted C/C++ includes resolve first relative to the including file and then relative to the workspace root. Relative TypeScript and JavaScript module specifiers resolve using supported extension and `index` candidates; Python relative imports resolve using `.py`, `.pyi`, and package `__init__` candidates. Explicit Java imports try the corresponding workspace-root `.java` path. All resolved targets must already be indexed inside the workspace. System and macro includes, wildcard/static-member Java imports, and non-relative package imports remain unresolved. Unresolved spellings remain persisted so later scans can resolve them if a target is added; deleting a target sets its file reference to null, and successful scans recompute targets. Replacing a source removes stale dependency records within the file savepoint.

The parser does not evaluate conditional compilation, expand macro include paths, or model compiler-specific include search directories. Such entries remain unresolved rather than being guessed.

## C, C++, TypeScript, JavaScript, Python, and Java call-site indexing

The parsers record syntactic call nodes found inside supported function definitions. Each record links to the caller's extracted symbol ID and stores the callee expression, argument count, and source location. The workspace engine persists these observations in `call_sites`; they are replaced with the source file's parse result and cascade when their caller symbol is deleted. C, TypeScript, JavaScript, Python, and Java call sites are persisted, but the current resolver does not create C `CALLS` edges for unqualified C function names or TypeScript/JavaScript/Python/Java `CALLS` edges. Schema version 3 clears C++ parse hashes to backfill call sites for previously indexed files.

After a successful workspace scan, the engine conservatively resolves call sites whose callee expression is explicitly qualified (contains `::`) and is not a member-receiver or template expression. It matches the qualified name and argument count against indexed function definitions across the workspace. Exactly one candidate produces a `CALLS` relationship from the caller symbol to the target symbol; ambiguous candidates are reported and skipped. Relationship IDs reuse the deterministic relationship-ID generator and are independent of call-site line positions. Repeated calls between the same caller and target collapse to one graph edge.

This is not compiler-level overload resolution: argument types, using-directives, aliases, implicit conversions, and contextual name lookup are not analyzed. Unqualified calls, member-receiver expressions, templates, indirect calls, and calls outside function definitions remain unresolved. No schema migration was needed because `CALLS` uses the existing `relationships` table. Resolution runs only after a scan with no file-indexing errors, like workspace-wide declaration matching.

## C++ symbol references

The parser records explicitly qualified identifiers inside function bodies as reference sites, retaining the caller symbol ID, expression, and source location. The function expression of a call is excluded because calls have their own call-site records. Schema version 4 persists these sites so the engine can resolve them across files after indexing. Resolution uses namespace/class scope fallback and exact qualified names; when a unique definition exists it is preferred over declarations. Ambiguous overloads or duplicate symbols and unsupported/unqualified expressions remain unresolved. `REFERENCES` edges use stable endpoint-based relationship IDs and are deduplicated per source-target pair.

## C++ templates and common type declarations

The Tree-sitter traversal extracts primary and specialized class/function templates using their parsed names and signatures; it does not instantiate templates or perform compiler-level type resolution. Template syntax remains in class names or callable signatures so distinct specializations keep distinct symbol IDs.

Named enums are emitted as `ENUM` symbols, and their entries as `ENUMERATOR` symbols. Scoped enumerators include the enum in their qualified name; unscoped enumerators use the enclosing namespace or class scope. `using` and `typedef` declarations are emitted as `TYPE_ALIAS` symbols. Alias targets are retained in the source signature but are not resolved to canonical types. Local declarations inside function bodies and anonymous enum types remain outside the parser's indexed scope.

## Native graph query CLI

The engine exposes read-only graph queries against the workspace's existing `.codescope/index.db`; query commands do not run a scan, create a database, or change the schema. They use the symbol-ID endpoint indexes on `relationships` and a read transaction so each query sees one consistent database snapshot. File-level `file_dependencies` are not part of this symbol graph.

```text
codescope-engine --dependents <workspace-path> <symbol-id> <max-depth> <max-nodes>
codescope-engine --cycles <workspace-path> <max-nodes>
```

`--dependents` follows incoming symbol relationships from the supplied root. The root has depth zero and counts toward `max-nodes`. Its JSON response contains `query`, `status`, `root`, the supplied limits, `truncated`, `nodes`, and `edges`. A missing root is a valid query result with `status: "not_found"` and empty arrays; it exits successfully so callers can consume the JSON. Results are ordered by stable IDs.

`--cycles` analyzes symbol relationships of all kinds and returns cyclic strongly connected components as sorted arrays of symbol IDs. A self-loop is reported as a one-symbol component. It considers symbols in ID order up to `max-nodes`; `truncated` indicates that additional symbols were not analyzed, so cycles outside the selected subset are not ruled out.

Both commands emit one JSON object on stdout. Errors and usage diagnostics go to stderr. The existing workspace scan and `--verify-hashes` commands remain unchanged.

## Unified graph snapshot

Phases 8.1 and 8.2 add an in-memory, read-only `loadCoreGraphSnapshot` projection for a selected project. File node IDs use the `file:` namespace and normalized relative paths; symbol node IDs use `symbol:` and the existing stable symbol ID. File nodes carry language and path; symbol nodes carry symbol kind, qualified name, and source path. `CONTAINS` edges link each file to its symbols, resolved `file_dependencies` become file-to-file edges, and persisted symbol relationships become symbol-to-symbol edges.

The snapshot also contains namespaced `BUILD_TARGET`, `BUILD_TARGET_SOURCE`, `BUILD_INVOCATION`, `PROCESS_LAUNCH`, and `PROCESS_FILE_ACCESS` nodes. Target-source declarations connect to their CMake target and connect to a file only when the source file is indexed in the selected project. Build invocations connect to their source file and to an associated target only when that target belongs to the project. Process launches connect their source script to a uniquely indexed executable target. Process-file-access nodes connect to their launch and connect to a file only when the persisted file link is in the selected project; unresolved output paths remain represented by their normalized path without a file edge. Their node kind preserves both access kind and mode. Static process arguments are intentionally not copied into the graph snapshot.

All graph node and edge IDs use domain prefixes and stable underlying identities; containment and derived relation IDs are deterministic. Nodes and edges are sorted by graph ID. Unresolved file dependencies and relationships with endpoints outside the selected project are excluded. The projection reads existing tables without migration or mutation.

Phase 8.3 adds in-memory query APIs over a supplied snapshot:

- `traverseUnifiedGraph` supports outgoing or incoming traversal, exact node-type/edge-kind filters, `max-depth`, `max-nodes`, and `max-edges`. The root is always included when it exists; node-type filters apply to discovered nodes. `max-depth` counts hops from depth zero.
- `findUnifiedGraphPath` performs breadth-first search for a shortest directed path in the requested direction. Path nodes are returned in traversal order; edge records keep their original source/target orientation. Both endpoints must satisfy node-type filters.
- `queryUnifiedGraphCycles` finds cyclic strongly connected components, including self-loops, on the bounded, filtered graph.

Node/edge limits must be positive; depth zero is valid. Traversal results and cycle components are sorted deterministically. Path results preserve path order. Limits report `truncated` when eligible work is excluded. Cycle bounds select nodes and edges in ID order, so repeated queries over the same snapshot are stable. Each API call builds a temporary adjacency index in O(V+E); the limits bound traversal/SCC processing and result sizes, not that index-construction pass.

The native CLI exposes:

- `--graph-traverse <workspace> <root-id> <outgoing|incoming> <max-depth> <max-nodes> <max-edges> <node-types|-> <edge-kinds|->`
- `--graph-path <workspace> <source-id> <target-id> <outgoing|incoming> <max-depth> <max-nodes> <max-edges> <node-types|-> <edge-kinds|->`
- `--graph-cycles <workspace> <max-nodes> <max-edges> <node-types|-> <edge-kinds|->`
- `--graph-impact <workspace> <root-id> <max-depth> <max-nodes> <max-edges> <node-types|-> <edge-kinds|->`
- `--graph-impact <workspace> <root-id> <profile> <max-depth> <max-nodes> <max-edges>`

Filters are case-sensitive, comma-delimited, trimmed, sorted, and deduplicated; `-` disables a filter and empty entries are rejected. The commands open the existing project database read-only, serialize one JSON object to stdout after successful query completion, and report errors to stderr. Traversal/path JSON contains typed nodes and edges, query bounds and filters, and truncation status. Path JSON also reports source/target presence and whether a path was found; cycle JSON reports cyclic components. Existing `--dependents` and `--cycles` remain symbol-only commands.

`queryUnifiedGraphImpact` traverses incoming indexed edges from a selected node, reports shortest-depth-one dependents as direct and deeper dependents as indirect, and returns the traversed edges with their original orientation. It reuses the bounded traversal behavior, including positive node/edge limits, zero-allowed depth, exact filters, deterministic ordering, and truncation reporting. The CLI reports a missing root with `status: "not_found"` and empty direct/indirect/edge arrays. The report describes only recorded static relationships; it does not claim compiler-semantic or runtime causality.

The profile form applies fixed entity and relationship filters: `file-dependents` requires a `FILE` root and selects `FILE` dependents over `INCLUDES`; `symbol-dependents` requires a `SYMBOL` root and selects `SYMBOL` dependents over `CALLS`, `INHERITS`, and `REFERENCES`; `callers` selects `SYMBOL` dependents over `CALLS`; `subclasses` selects `SYMBOL` dependents over `INHERITS`; `build-targets` requires a `FILE` root and follows incoming `RESOLVES_TO_FILE` then `DECLARES_SOURCE` edges to CMake targets; and `process-impact` requires a `FILE` root and follows those source relationships plus incoming `LAUNCHES_TARGET` edges to statically recorded process launches. `DEFINES` is intentionally excluded from symbol dependency profiles because it records a declaration/definition association rather than a use/dependency relationship. A found root with the wrong entity type is an input error; missing roots retain the normal `not_found` response. Profile output names the selected profile, while the original customizable-filter form remains supported and is labeled `custom`.

For `build-targets`, impact output includes `targetPaths`, one shortest bounded path for each affected `BUILD_TARGET`. Path node order starts at the changed file and ends at the target, following incoming-impact traversal; edge records keep their original graph orientation. Only resolved CMake source declarations form paths. Project-wide declarations without an indexed file are counted as `unresolvedBuildTargetSources` and make evidence `incomplete`.

For `process-impact`, output includes `processPaths` from the changed file through a target to each associated `PROCESS_LAUNCH`, then to recorded `PROCESS_FILE_ACCESS` nodes and, when available within the query bounds, their resolved `FILE` nodes. The target-to-launch relationship is traversed in impact direction; later access relationships extend the path while edge records preserve their original graph orientation. `fileResolution` identifies `resolved`, `unresolved`, `truncated`, or `not_applicable` endpoints. Project-wide process accesses without a same-project indexed file link are counted as `unresolvedProcessFileAccesses` and make evidence `incomplete`. These records reflect static launch and I/O declarations only, not process execution or runtime file use.

Impact JSON includes an `evidence` object scoped to `project_indexed_static`. `no_known_gaps` means the latest scan is known clean and no tracked gap was found; it is not confirmation that the result is complete or that no runtime impact exists. `incomplete` indicates known indexing errors, source parse-hash mismatches, or unresolved file-dependency endpoints. `unavailable` indicates a legacy/unknown analysis-run state, unclassified custom edge kinds, or persisted call/inheritance/reference sites for which the schema does not record a per-site resolution outcome. The corresponding fields report project-wide counts; site counts are records whose resolution state cannot be determined, not a claim that every site is unresolved. A missing root reports `not_applicable`.

The Debug CLI integration fixture measured a 1,000-node dependency-chain traversal at 190–224 ms end-to-end over three runs on the development Windows environment. This includes process startup, SQLite snapshot loading, adjacency-index construction, traversal, and JSON serialization; it is an observation rather than a performance target. No caching optimization was justified by this small baseline. Release-build performance remains unmeasured.

The separate synthetic workspace benchmark creates small C++ files forming an include chain and validates scan modes, persisted symbols and complete graph traversal. On a Windows x64 Debug build with a Ryzen 7 7840HS, three 1,000-file runs took 8.84-9.06 s for initial indexing, 1.42-1.43 s unchanged, 1.74-1.84 s with hash verification, 1.10-1.13 s for one affected file, 79-90 ms for explorer and 259-280 ms for graph traversal. One 2,000-file run took 19.89 s, 2.87 s, 3.61 s, 2.25 s, 125 ms and 537 ms respectively. End-to-end times include process startup and all scan/query work. A separate instrumented run identified first-read hashing as a significant component; no production optimization was made without evidence of its underlying cause. These observations are not performance guarantees, and larger, heterogeneous and Release workloads remain unmeasured.

## Persistence and error handling

The native indexer uses SQLite project, file, and analysis-run records. Clean scans are recorded with status `completed_clean`; scans that encounter indexing errors are recorded as `completed_with_errors`. Earlier `completed` rows do not distinguish these cases and are treated as unknown by impact coverage reporting. A C++ parse with Tree-sitter syntax errors emits diagnostics and is not persisted; the per-file savepoint rolls back metadata, symbols, relationships, include dependencies, call sites, inheritance inputs, and reference sites, preserving that file's last good index and leaving it eligible for a retry. Workspace stale-file cleanup and cross-file relationship resolution are skipped when any file indexing error occurs. The standalone parser reports syntax-error regions and may display recovered symbols marked as incomplete. The extension expects JSON on standard output and reports launch, engine, and invalid-output errors through VS Code messages and its output channel.

## Windows x64 release packaging

The local VSIX candidate is targeted to `win32-x64`. `vscode:prepublish` builds the JavaScript bundles and invokes `scripts/prepare-release.cjs`, which builds the native Release engine and stages SQLite and OpenSSL DLLs beside it. The `.vscodeignore` allowlist includes the extension assets, native engine and required third-party notices, rather than the workspace index, Debug binaries or development dependencies. The extension's existing engine lookup selects the packaged Release executable because the Debug build is absent.

The archive was installed in an isolated VS Code profile; its installed extension successfully analyzed a synthetic workspace and exported HTML. A clean second computer, watcher behavior in the installed package, other platforms and full redistribution compatibility have not been verified. This candidate uses a preview MSVC toolchain and requires a compatible Visual C++ x64 runtime. No Marketplace deployment has occurred.

## Current limitations and planned evolution

- C, C++, TypeScript, TSX, JavaScript, JSX, Python, Java, Go, C#, Rust, PHP, Perl, Ruby, Shell, and PowerShell symbol extraction is integrated with workspace indexing; CMake is handled separately as static build configuration, not as a source language.
- Graph traversal, path discovery, cycle detection, and impact reporting are available through native CLI commands. The Relationships and Impact view presents direct/indirect impact, evidence coverage, CMake target paths, process paths, relationship edges, and source navigation. Template extraction is syntactic only, and alias targets are not semantically resolved. Symbol references are limited to explicitly qualified identifiers inside function bodies; full compiler name lookup is not implemented. Syntax recovery is diagnostic-only for indexing: recovered symbols and reference inputs from malformed files are not committed.
- C parsing currently covers `.c` files only; `.h` headers continue through the C++ grammar. C extraction is syntactic and does not implement compiler-level type resolution or semantic call resolution.
- TypeScript and TSX support covers `.ts`, `.tsx`, `.mts`, and `.cts`; JavaScript and JSX support covers `.js`, `.jsx`, `.mjs`, and `.cjs`; Python support covers `.py` and `.pyi`; Java support covers `.java`; Go support covers `.go`; C# support covers `.cs`. Module resolution is syntactic and workspace-local; Java wildcard/static imports remain unresolved. TypeScript, JavaScript, Python, Java, Go, and C# call sites are not converted into `CALLS` relationships.
- The parser uses per-process module-level collection state and must be called serially; parallel parsing will require per-invocation parser state.
- Phase 10.2 is implemented: progress, cancellation, duplicate-run protection, strict JSON validation, warning-preserving overview behavior, and actionable engine/JSON diagnostics are present.
- Phase 10.3 is implemented: indexed files/symbols are exposed through a read-only native `--explore` command and VS Code trees/search/navigation.
- Phase 10.4 is implemented: the Relationships and Impact view invokes native graph-impact queries and presents direct/indirect results, edges, evidence, target/process paths, and source navigation.
- Phase 11.1 watches create/change/delete events, excludes generated paths, and retains events that arrive during analysis. Watcher-triggered scans currently use full analysis, not the native incremental CLI; this avoids requiring a pre-existing baseline at the cost of more work. Pending changes are not persisted across extension restarts.
- Phase 11.2b native `--incremental` validates affected relative file paths and requires the caller to supply all changes since a clean, hash-verified baseline. Missing, legacy, unverified, error, and interrupted baselines force a full scan that re-hashes all files. Ordinary full scans reuse metadata and are recorded as unverified; `--verify-hashes` scans and successful incremental fallbacks establish verified full baselines. Affected files are always hashed; unaffected files skip parsing. Run completion and index changes commit together, while a separately persisted running record makes interruption force recovery. Warning scans skip stale deletion; Windows legacy backslash paths are normalized transactionally, with case-insensitive collision rejection. Native concurrent processes, symlink races, and Windows case-sensitive directories are not verified. Automatic watcher scans remain full scans.
- Phase 11.3b verifies a real Windows engine termination while a scan holds a SQLite write lock. Existing project name and update timestamp are changed only inside the scan transaction; an initial project row and the running record are created before it. The isolated test checks database integrity, retained pre-scan data and metadata, and a subsequent hash-verified full fallback. It does not verify the VS Code cancellation UI or all interruption and commit boundaries.
- Phase 11.3c handles pre-cancelled tokens and termination failures, logs cancellation failures, and holds the analysis guard until the child exits. An isolated extension-host test injects a cancellation token while exercising real watcher events and engine processes; it verifies retained work and full-scan recovery. Actual Cancel-button interaction remains unverified.
