
cmake_minimum_required(VERSION 3.20)

project(CodeScopeEngine VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(unofficial-sqlite3 CONFIG REQUIRED)
find_package(unofficial-tree-sitter CONFIG REQUIRED)
set(OPENSSL_ROOT_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/../vcpkg_installed/x64-windows"
)

set(OPENSSL_INCLUDE_DIR
    "${OPENSSL_ROOT_DIR}/include"
)

set(OPENSSL_CRYPTO_LIBRARY
    "${OPENSSL_ROOT_DIR}/lib/libcrypto.lib"
)

set(OPENSSL_SSL_LIBRARY
    "${OPENSSL_ROOT_DIR}/lib/libssl.lib"
)

find_package(OpenSSL REQUIRED)

add_executable(codescope-engine
    src/main.cpp
    src/cmake_target_parser.cpp
    src/build_invocation_parser.cpp
    src/graph_queries.cpp
)

set(TREE_SITTER_CPP_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-cpp"
)

set(TREE_SITTER_C_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-c"
)

set(TREE_SITTER_TYPESCRIPT_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-typescript"
)

set(TREE_SITTER_JAVASCRIPT_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-javascript"
)

set(TREE_SITTER_PYTHON_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-python"
)

set(TREE_SITTER_JAVA_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-java"
)

set(TREE_SITTER_GO_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-go"
)

set(TREE_SITTER_CSHARP_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-c-sharp"
)

set(TREE_SITTER_RUST_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-rust"
)

set(TREE_SITTER_PHP_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-php"
)

set(TREE_SITTER_PERL_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-perl"
)

set(TREE_SITTER_RUBY_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-ruby"
)

set(TREE_SITTER_BASH_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-bash"
)

set(TREE_SITTER_POWERSHELL_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-powershell"
)

add_library(codescope-tree-sitter-cpp STATIC
    "${TREE_SITTER_CPP_DIR}/src/parser.c"
    "${TREE_SITTER_CPP_DIR}/src/scanner.c"
)

target_include_directories(codescope-tree-sitter-cpp
    PUBLIC
        "${TREE_SITTER_CPP_DIR}/bindings/c"
    PRIVATE
        "${TREE_SITTER_CPP_DIR}/src"
)

set_target_properties(codescope-tree-sitter-cpp PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

add_library(codescope-tree-sitter-c STATIC
    "${TREE_SITTER_C_DIR}/src/parser.c"
)

target_include_directories(codescope-tree-sitter-c
    PUBLIC
        "${TREE_SITTER_C_DIR}/bindings/c"
    PRIVATE
        "${TREE_SITTER_C_DIR}/src"
)

set_target_properties(codescope-tree-sitter-c PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

add_library(codescope-tree-sitter-typescript STATIC
    "${TREE_SITTER_TYPESCRIPT_DIR}/typescript/src/parser.c"
    "${TREE_SITTER_TYPESCRIPT_DIR}/typescript/src/scanner.c"
    "${TREE_SITTER_TYPESCRIPT_DIR}/tsx/src/parser.c"
    "${TREE_SITTER_TYPESCRIPT_DIR}/tsx/src/scanner.c"
)

add_library(codescope-tree-sitter-javascript STATIC
    "${TREE_SITTER_JAVASCRIPT_DIR}/src/parser.c"
    "${TREE_SITTER_JAVASCRIPT_DIR}/src/scanner.c"
)

add_library(codescope-tree-sitter-python STATIC
    "${TREE_SITTER_PYTHON_DIR}/src/parser.c"
    "${TREE_SITTER_PYTHON_DIR}/src/scanner.c"
)

add_library(codescope-tree-sitter-java STATIC
    "${TREE_SITTER_JAVA_DIR}/src/parser.c"
)

add_library(codescope-tree-sitter-go STATIC
    "${TREE_SITTER_GO_DIR}/src/parser.c"
)

add_library(codescope-tree-sitter-csharp STATIC
    "${TREE_SITTER_CSHARP_DIR}/src/parser.c"
    "${TREE_SITTER_CSHARP_DIR}/src/scanner.c"
)

add_library(codescope-tree-sitter-rust STATIC
    "${TREE_SITTER_RUST_DIR}/src/parser.c"
    "${TREE_SITTER_RUST_DIR}/src/scanner.c"
)

target_include_directories(codescope-tree-sitter-rust
    PUBLIC
        "${TREE_SITTER_RUST_DIR}/bindings/c"
    PRIVATE
        "${TREE_SITTER_RUST_DIR}/src"
)

set_target_properties(codescope-tree-sitter-rust PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

add_library(codescope-tree-sitter-php STATIC
    "${TREE_SITTER_PHP_DIR}/php_only/src/parser.c"
    "${TREE_SITTER_PHP_DIR}/php_only/src/scanner.c"
)

target_include_directories(codescope-tree-sitter-php
    PUBLIC
        "${TREE_SITTER_PHP_DIR}/bindings/c"
    PRIVATE
        "${TREE_SITTER_PHP_DIR}/php_only/src"
)

set_target_properties(codescope-tree-sitter-php PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

add_library(codescope-tree-sitter-perl STATIC
    "${TREE_SITTER_PERL_DIR}/src/parser.c"
    "${TREE_SITTER_PERL_DIR}/src/scanner.c"
)

target_include_directories(codescope-tree-sitter-perl
    PUBLIC
        "${TREE_SITTER_PERL_DIR}/bindings/c"
    PRIVATE
        "${TREE_SITTER_PERL_DIR}/src"
)

set_target_properties(codescope-tree-sitter-perl PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

add_library(codescope-tree-sitter-ruby STATIC
    "${TREE_SITTER_RUBY_DIR}/src/parser.c"
    "${TREE_SITTER_RUBY_DIR}/src/scanner.c"
)

target_include_directories(codescope-tree-sitter-ruby
    PUBLIC
        "${TREE_SITTER_RUBY_DIR}/bindings/c"
    PRIVATE
        "${TREE_SITTER_RUBY_DIR}/src"
)

set_target_properties(codescope-tree-sitter-ruby PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

add_library(codescope-tree-sitter-bash STATIC
    "${TREE_SITTER_BASH_DIR}/src/parser.c"
    "${TREE_SITTER_BASH_DIR}/src/scanner.c"
)

target_include_directories(codescope-tree-sitter-bash
    PUBLIC
        "${TREE_SITTER_BASH_DIR}/bindings/c"
    PRIVATE
        "${TREE_SITTER_BASH_DIR}/src"
)

set_target_properties(codescope-tree-sitter-bash PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

add_library(codescope-tree-sitter-powershell STATIC
    "${TREE_SITTER_POWERSHELL_DIR}/src/parser.c"
    "${TREE_SITTER_POWERSHELL_DIR}/src/scanner.c"
)

target_include_directories(codescope-tree-sitter-powershell
    PUBLIC
        "${TREE_SITTER_POWERSHELL_DIR}/bindings/c"
    PRIVATE
        "${TREE_SITTER_POWERSHELL_DIR}/src"
)

set_target_properties(codescope-tree-sitter-powershell PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

target_include_directories(codescope-tree-sitter-csharp
    PUBLIC
        "${TREE_SITTER_CSHARP_DIR}/bindings/c"
    PRIVATE
        "${TREE_SITTER_CSHARP_DIR}/src"
)

set_target_properties(codescope-tree-sitter-csharp PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

target_include_directories(codescope-tree-sitter-go
    PUBLIC
        "${TREE_SITTER_GO_DIR}/bindings/c"
    PRIVATE
        "${TREE_SITTER_GO_DIR}/src"
)

set_target_properties(codescope-tree-sitter-go PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

target_include_directories(codescope-tree-sitter-java
    PUBLIC
        "${TREE_SITTER_JAVA_DIR}/bindings/c"
    PRIVATE
        "${TREE_SITTER_JAVA_DIR}/src"
)

set_target_properties(codescope-tree-sitter-java PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

target_include_directories(codescope-tree-sitter-python
    PUBLIC
        "${TREE_SITTER_PYTHON_DIR}/bindings/c"
    PRIVATE
        "${TREE_SITTER_PYTHON_DIR}/src"
)

set_target_properties(codescope-tree-sitter-python PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

target_include_directories(codescope-tree-sitter-javascript
    PUBLIC
        "${TREE_SITTER_JAVASCRIPT_DIR}/bindings/c"
    PRIVATE
        "${TREE_SITTER_JAVASCRIPT_DIR}/src"
)

set_target_properties(codescope-tree-sitter-javascript PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

target_include_directories(codescope-tree-sitter-typescript
    PUBLIC
        "${TREE_SITTER_TYPESCRIPT_DIR}/bindings/c"
    PRIVATE
        "${TREE_SITTER_TYPESCRIPT_DIR}/typescript/src"
        "${TREE_SITTER_TYPESCRIPT_DIR}/tsx/src"
        "${TREE_SITTER_TYPESCRIPT_DIR}/common"
)

set_target_properties(codescope-tree-sitter-typescript PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

add_library(codescope-cpp-parser STATIC
    src/cpp_parser.cpp
)

target_include_directories(codescope-cpp-parser
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_link_libraries(codescope-cpp-parser PUBLIC
    unofficial::tree-sitter::tree-sitter
    codescope-tree-sitter-c
    codescope-tree-sitter-cpp
    codescope-tree-sitter-typescript
    codescope-tree-sitter-javascript
    codescope-tree-sitter-python
    codescope-tree-sitter-java
    codescope-tree-sitter-go
    codescope-tree-sitter-csharp
    codescope-tree-sitter-rust
    codescope-tree-sitter-php
    codescope-tree-sitter-perl
    codescope-tree-sitter-ruby
    codescope-tree-sitter-bash
    codescope-tree-sitter-powershell
)

target_link_libraries(codescope-engine PRIVATE
    unofficial::sqlite3::sqlite3
    codescope-cpp-parser
    OpenSSL::Crypto
)

if(MSVC)
    target_compile_options(codescope-engine PRIVATE /W4 /EHsc)
endif()

add_executable(codescope-parser-test
    tests/parser_test.cpp
)

target_link_libraries(codescope-parser-test PRIVATE
    codescope-cpp-parser
)

add_executable(codescope-parser-id-test
    tests/parser_id_test.cpp
)

target_link_libraries(codescope-parser-id-test PRIVATE
    codescope-cpp-parser
)

add_executable(codescope-parser-include-test
    tests/parser_include_test.cpp
)

target_link_libraries(codescope-parser-include-test PRIVATE
    codescope-cpp-parser
)

add_executable(codescope-parser-call-site-test
    tests/parser_call_site_test.cpp
)

target_link_libraries(codescope-parser-call-site-test PRIVATE
    codescope-cpp-parser
)

add_executable(codescope-parser-reference-test
    tests/parser_reference_test.cpp
)

target_link_libraries(codescope-parser-reference-test PRIVATE
    codescope-cpp-parser
)

add_executable(codescope-parser-semantic-test
    tests/parser_semantic_test.cpp
)

target_link_libraries(codescope-parser-semantic-test PRIVATE
    codescope-cpp-parser
)

add_executable(codescope-parser-c-test
    tests/parser_c_test.cpp
)

target_link_libraries(codescope-parser-c-test PRIVATE
    codescope-cpp-parser
)

add_executable(codescope-parser-typescript-test
    tests/parser_typescript_test.cpp
)

add_executable(codescope-parser-javascript-test
    tests/parser_javascript_test.cpp
)

add_executable(codescope-parser-python-test
    tests/parser_python_test.cpp
)

add_executable(codescope-parser-java-test
    tests/parser_java_test.cpp
)

add_executable(codescope-parser-go-test
    tests/parser_go_test.cpp
)

add_executable(codescope-parser-csharp-test
    tests/parser_csharp_test.cpp
)

add_executable(codescope-parser-rust-test
    tests/parser_rust_test.cpp
)

add_executable(codescope-parser-php-test
    tests/parser_php_test.cpp
)

add_executable(codescope-parser-perl-test
    tests/parser_perl_test.cpp
)

add_executable(codescope-parser-ruby-test
    tests/parser_ruby_test.cpp
)

add_executable(codescope-parser-shell-test
    tests/parser_shell_test.cpp
)

add_executable(codescope-parser-powershell-test
    tests/parser_powershell_test.cpp
)

target_link_libraries(codescope-parser-rust-test PRIVATE
    codescope-cpp-parser
)

target_link_libraries(codescope-parser-php-test PRIVATE
    codescope-cpp-parser
)

target_link_libraries(codescope-parser-perl-test PRIVATE
    codescope-cpp-parser
)

target_link_libraries(codescope-parser-ruby-test PRIVATE
    codescope-cpp-parser
)

target_link_libraries(codescope-parser-shell-test PRIVATE
    codescope-cpp-parser
)

target_link_libraries(codescope-parser-powershell-test PRIVATE
    codescope-cpp-parser
)

target_link_libraries(codescope-parser-csharp-test PRIVATE
    codescope-cpp-parser
)

target_link_libraries(codescope-parser-go-test PRIVATE
    codescope-cpp-parser
)

target_link_libraries(codescope-parser-java-test PRIVATE
    codescope-cpp-parser
)

target_link_libraries(codescope-parser-python-test PRIVATE
    codescope-cpp-parser
)

target_link_libraries(codescope-parser-javascript-test PRIVATE
    codescope-cpp-parser
)

target_link_libraries(codescope-parser-typescript-test PRIVATE
    codescope-cpp-parser
)

add_executable(codescope-engine-index-test
    tests/engine_index_test.cpp
    src/graph_queries.cpp
)

target_include_directories(codescope-engine-index-test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_link_libraries(codescope-engine-index-test PRIVATE
    unofficial::sqlite3::sqlite3
)

add_dependencies(codescope-engine-index-test codescope-engine)

add_executable(codescope-graph-query-test
    tests/graph_queries_test.cpp
    src/graph_queries.cpp
)

target_include_directories(codescope-graph-query-test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_link_libraries(codescope-graph-query-test PRIVATE
    unofficial::sqlite3::sqlite3
)

add_executable(codescope-cmake-target-parser-test
    tests/cmake_target_parser_test.cpp
    src/cmake_target_parser.cpp
)

target_include_directories(codescope-cmake-target-parser-test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

add_executable(codescope-build-invocation-parser-test
    tests/build_invocation_parser_test.cpp
    src/build_invocation_parser.cpp
)

target_include_directories(codescope-build-invocation-parser-test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

enable_testing()

add_test(
    NAME parser-bank-inheritance-ids
    COMMAND "${CMAKE_COMMAND}"
        "-DPARSER_EXECUTABLE=$<TARGET_FILE:codescope-parser-test>"
        "-DSOURCE_FILE=${CMAKE_CURRENT_SOURCE_DIR}/tests/bank_sample.cpp"
        "-DEXPECTED_EDGES=SavingsAccount|BankAccount,PremiumSavings|SavingsAccount,CurrentAccount|BankAccount"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/verify_relationships.cmake"
)

add_test(
    NAME parser-namespace-inheritance-ids
    COMMAND "${CMAKE_COMMAND}"
        "-DPARSER_EXECUTABLE=$<TARGET_FILE:codescope-parser-test>"
        "-DSOURCE_FILE=${CMAKE_CURRENT_SOURCE_DIR}/tests/namespace_inheritance.cpp"
        "-DEXPECTED_EDGES=alpha::Derived|alpha::Base,beta::Derived|beta::Base,consumer::Derived|alpha::Base"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/verify_relationships.cmake"
)

add_test(
    NAME parser-qualified-names
    COMMAND "${CMAKE_COMMAND}"
        "-DPARSER_EXECUTABLE=$<TARGET_FILE:codescope-parser-test>"
        "-DSOURCE_FILE=${CMAKE_CURRENT_SOURCE_DIR}/tests/qualified_names.cpp"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/verify_qualified_names.cmake"
)

add_test(
    NAME parser-malformed-source
    COMMAND "${CMAKE_COMMAND}"
        "-DPARSER_EXECUTABLE=$<TARGET_FILE:codescope-parser-test>"
        "-DSOURCE_FILE=${CMAKE_CURRENT_SOURCE_DIR}/tests/malformed.cpp"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/verify_malformed_source.cmake"
)

add_test(
    NAME parser-symbol-ids
    COMMAND codescope-parser-id-test
)

add_test(
    NAME parser-include-dependencies
    COMMAND codescope-parser-include-test
)

add_test(
    NAME parser-call-site-extraction
    COMMAND codescope-parser-call-site-test
)

add_test(
    NAME parser-symbol-reference-extraction
    COMMAND codescope-parser-reference-test
)

add_test(
    NAME parser-cpp-semantic-coverage
    COMMAND codescope-parser-semantic-test
)

add_test(
    NAME parser-c-language
    COMMAND codescope-parser-c-test
)

add_test(
    NAME parser-typescript-language
    COMMAND codescope-parser-typescript-test
)

add_test(
    NAME parser-javascript-language
    COMMAND codescope-parser-javascript-test
)

add_test(
    NAME parser-python-language
    COMMAND codescope-parser-python-test
)

add_test(
    NAME parser-java-language
    COMMAND codescope-parser-java-test
)

add_test(
    NAME parser-go-language
    COMMAND codescope-parser-go-test
)

add_test(
    NAME parser-csharp-language
    COMMAND codescope-parser-csharp-test
)

add_test(
    NAME parser-rust-language
    COMMAND codescope-parser-rust-test
)

add_test(
    NAME parser-php-language
    COMMAND codescope-parser-php-test
)

add_test(
    NAME parser-perl-language
    COMMAND codescope-parser-perl-test
)

add_test(
    NAME parser-ruby-language
    COMMAND codescope-parser-ruby-test
)

add_test(
    NAME parser-shell-language
    COMMAND codescope-parser-shell-test
)

add_test(
    NAME parser-powershell-language
    COMMAND codescope-parser-powershell-test
)

add_test(
    NAME engine-symbol-sqlite-integration
    COMMAND codescope-engine-index-test
        "$<TARGET_FILE:codescope-engine>"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/bank_sample.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/declaration_matching.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/declaration_matching.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/declaration_matching_duplicate.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/c_sample.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/typescript_sample.ts"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/typescript_helper.ts"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/typescript_language_guard.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/javascript_sample.js"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/javascript_helper.js"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/javascript_panel.jsx"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/javascript_module.mjs"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/javascript_common.cjs"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/python_sample.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/python_helper.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/python_package_init.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/python_stub.pyi"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/java_sample.java"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/java_helper.java"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/go_sample.go"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/go_helper.go"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/csharp_sample.cs"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/csharp_helper.cs"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/rust_sample.rs"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/rust_helper.rs"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/php_sample.php"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/php_helper.php"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/perl_sample.pl"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/perl_helper.pm"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/ruby_sample.rb"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/ruby_helper.rb"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/shell_sample.sh"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/shell_helper.sh"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/powershell_sample.ps1"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/powershell_helper.psm1"
)

add_test(
    NAME engine-graph-queries
    COMMAND codescope-graph-query-test
)

add_executable(codescope-graph-cli-test
    tests/graph_cli_test.cpp
)

target_link_libraries(codescope-graph-cli-test PRIVATE
    unofficial::sqlite3::sqlite3
)

add_dependencies(codescope-graph-cli-test codescope-engine)

add_test(
    NAME engine-unified-graph-cli
    COMMAND codescope-graph-cli-test "$<TARGET_FILE:codescope-engine>"
)

add_test(
    NAME cmake-target-parser
    COMMAND codescope-cmake-target-parser-test
)

add_test(
    NAME build-invocation-parser
    COMMAND codescope-build-invocation-parser-test
)