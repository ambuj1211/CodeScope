#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct CMakeTargetSource
{
    std::string path;
    std::uint32_t line = 0;
};

struct CMakeTargetDefinition
{
    std::string name;
    std::string kind;
    std::vector<CMakeTargetSource> sources;
    std::string runtimeOutputDirectory;
    std::string outputName;
    std::string prefix;
    std::string suffix;
    bool hasRuntimeOutputDirectory = false;
    bool hasOutputName = false;
    bool hasPrefix = false;
    bool hasSuffix = false;
    bool artifactPropertiesAmbiguous = false;
};

struct CMakeTargetParseResult
{
    bool hasSyntaxErrors = false;
    std::vector<CMakeTargetDefinition> targets;
    std::vector<std::string> diagnostics;
};

CMakeTargetParseResult parseCMakeTargets(const std::string &source);
