#pragma once

#include <cstdint>
#include <string>
#include <vector>

enum class BuildInvocationFileKind
{
    Shell,
    PowerShell,
    Makefile
};

struct BuildInvocation
{
    std::string tool;
    std::string buildDirectory;
    std::string target;
    std::string configuration;
    std::string outputPath;
    std::uint32_t line = 0;
};

struct ProcessFileAccess
{
    std::string kind;
    std::string path;
    std::string mode;
};

struct ProcessLaunch
{
    std::string executablePath;
    std::vector<std::string> arguments;
    std::vector<ProcessFileAccess> fileAccesses;
    std::uint32_t line = 0;
};

std::vector<BuildInvocation> parseBuildInvocations(
    const std::string &source,
    BuildInvocationFileKind fileKind);

std::vector<ProcessLaunch> parseProcessLaunches(
    const std::string &source,
    BuildInvocationFileKind fileKind);
