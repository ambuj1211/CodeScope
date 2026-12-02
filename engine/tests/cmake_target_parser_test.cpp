#include "cmake_target_parser.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}
}

int main() try
{
    const std::string source = R"cmake(
# add_executable(commented ignored.cpp)
#[=[ add_library(bracket_comment STATIC ignored.cpp) ]=]
project(sample)
add_executable(app
    src/main.cpp
    "src/with space.cpp"
    ${GENERATED_SOURCE}
    $<$<CONFIG:Debug>:debug.cpp>
)
add_library(core STATIC src/core.cpp)
add_library(interface_target INTERFACE)
add_library(imported UNKNOWN IMPORTED)
add_executable(alias_target ALIAS app)
)cmake";

    const CMakeTargetParseResult result = parseCMakeTargets(source);
    require(!result.hasSyntaxErrors, "Valid CMake input was rejected");
    require(result.targets.size() == 3,
            "CMake target extraction included unsupported declarations");
    require(
        result.targets[0].name == "app" &&
            result.targets[0].kind == "EXECUTABLE" &&
            result.targets[0].sources.size() == 2 &&
            result.targets[0].sources[0].path == "src/main.cpp" &&
            result.targets[0].sources[1].path == "src/with space.cpp",
        "Executable target or static source arguments were not parsed");
    require(
        result.targets[1].name == "core" &&
            result.targets[1].kind == "STATIC_LIBRARY" &&
            result.targets[1].sources.size() == 1 &&
            result.targets[1].sources[0].path == "src/core.cpp",
        "Static library target was not parsed");
    require(
        result.targets[2].name == "interface_target" &&
            result.targets[2].kind == "INTERFACE_LIBRARY" &&
            result.targets[2].sources.empty(),
        "Interface library target was not parsed");

    const CMakeTargetParseResult artifactProperties = parseCMakeTargets(R"cmake(
add_executable(tool)
set_target_properties(tool PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "$<1:C:/workspace/bin>"
    OUTPUT_NAME "tool"
    PREFIX ""
    SUFFIX ".exe"
)
add_executable(dynamic)
set_target_properties(dynamic PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "$<1:C:/workspace/bin>"
    OUTPUT_NAME ${DYNAMIC_NAME}
    PREFIX ""
    SUFFIX ".exe"
)
add_executable(conditional)
if(WIN32)
    set_target_properties(conditional PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "$<1:C:/workspace/bin>"
        OUTPUT_NAME "conditional"
        PREFIX ""
        SUFFIX ".exe"
    )
endif()
add_executable(overridden)
set_target_properties(overridden PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "$<1:C:/workspace/bin>"
    OUTPUT_NAME "overridden"
    PREFIX ""
    SUFFIX ".exe"
)
set_property(TARGET overridden PROPERTY OUTPUT_NAME changed)
add_executable(bare_directory)
set_target_properties(bare_directory PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "C:/workspace/bin"
    OUTPUT_NAME "bare"
    PREFIX ""
    SUFFIX ".exe"
)
)cmake");
    require(!artifactProperties.hasSyntaxErrors &&
                artifactProperties.targets.size() == 5,
            "CMake artifact property declarations were not parsed");
    const CMakeTargetDefinition &tool = artifactProperties.targets[0];
    require(
        tool.hasRuntimeOutputDirectory &&
            tool.runtimeOutputDirectory == "C:/workspace/bin" &&
            tool.hasOutputName && tool.outputName == "tool" &&
            tool.hasPrefix && tool.prefix.empty() &&
            tool.hasSuffix && tool.suffix == ".exe" &&
            !tool.artifactPropertiesAmbiguous,
        "Complete literal executable output properties were not preserved");
    require(
        artifactProperties.targets[1].artifactPropertiesAmbiguous &&
            !artifactProperties.targets[1].hasOutputName,
        "Dynamic target output properties were treated as static");
    require(
        artifactProperties.targets[2].artifactPropertiesAmbiguous,
        "Conditional target output properties were treated as unconditional");
    require(
        artifactProperties.targets[3].artifactPropertiesAmbiguous,
        "set_property output override did not invalidate the static artifact");
    require(
        artifactProperties.targets[4].artifactPropertiesAmbiguous,
        "Bare output directory was treated as configuration-independent");

    const CMakeTargetParseResult unclosedQuote =
        parseCMakeTargets("add_executable(app \"main.cpp\n");
    require(unclosedQuote.hasSyntaxErrors,
            "Unterminated CMake quoted argument was not diagnosed");

    const CMakeTargetParseResult unclosedCommand =
        parseCMakeTargets("add_library(core STATIC core.cpp\n");
    require(unclosedCommand.hasSyntaxErrors,
            "Unterminated CMake command was not diagnosed");

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
