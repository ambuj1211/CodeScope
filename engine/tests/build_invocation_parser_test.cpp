#include "build_invocation_parser.hpp"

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
    const std::string shell = R"sh(
# cmake --build ignored
cmake --build "out build" --target app --config Debug --parallel 4
make -C build core
ninja -C out all
cmake --build $BUILD_DIR --target dynamic
env cmake --build build
cmake --build build && make
g++ main.cpp -o app
)sh";
    const std::vector<BuildInvocation> shellInvocations =
        parseBuildInvocations(shell, BuildInvocationFileKind::Shell);
    require(shellInvocations.size() == 4,
            "Shell parser accepted dynamic or wrapped build commands");
    require(
        shellInvocations[0].tool == "cmake" &&
            shellInvocations[0].buildDirectory == "out build" &&
            shellInvocations[0].target == "app" &&
            shellInvocations[0].configuration == "Debug" &&
            shellInvocations[0].line == 3,
        "CMake build invocation was not parsed correctly");
    require(
        shellInvocations[1].tool == "make" &&
            shellInvocations[1].buildDirectory == "build" &&
            shellInvocations[1].target == "core" &&
            shellInvocations[1].line == 4,
        "Make invocation was not parsed correctly");
    require(
        shellInvocations[2].tool == "ninja" &&
            shellInvocations[2].buildDirectory == "out" &&
            shellInvocations[2].target == "all" &&
            shellInvocations[2].line == 5,
        "Ninja invocation was not parsed correctly");
    require(
        shellInvocations[3].tool == "g++" &&
            shellInvocations[3].outputPath == "app" &&
            shellInvocations[3].line == 9,
        "GNU compiler output path was not parsed correctly");

    const std::string powershell =
        "cmake.exe --build build --target app\n"
        "& cmake --build build\n"
        "cmake --build $env:BUILD_DIR\n"
        "cl /Fe app.exe main.cpp\n"
        "clang-cl /Feother.exe main.cpp\n";
    const std::vector<BuildInvocation> powershellInvocations =
        parseBuildInvocations(
            powershell,
            BuildInvocationFileKind::PowerShell);
    require(
        powershellInvocations.size() == 3 &&
            powershellInvocations[0].tool == "cmake" &&
            powershellInvocations[0].target == "app" &&
            powershellInvocations[1].tool == "cl" &&
            powershellInvocations[1].outputPath == "app.exe" &&
            powershellInvocations[2].tool == "clang-cl" &&
            powershellInvocations[2].outputPath == "other.exe",
        "PowerShell parser accepted a dynamic or call-operator command");

    const std::string makefile =
        "all:\n"
        "\t@cmake --build build --target app\n"
        "\tmake -C build core\n"
        "\tg++ main.cpp -o bin/app\n"
        "cmake --build ignored\n";
    const std::vector<BuildInvocation> makeInvocations =
        parseBuildInvocations(makefile, BuildInvocationFileKind::Makefile);
    require(
        makeInvocations.size() == 3 &&
            makeInvocations[0].line == 2 &&
            makeInvocations[1].line == 3 &&
            makeInvocations[2].outputPath == "bin/app" &&
            makeInvocations[2].line == 4,
        "Makefile parser did not restrict detection to recipe lines");

    const std::string shellLaunchSource = R"sh(
"/workspace/bin/tool" --mode fast "two words" # static launch
exec /workspace/bin/tool second
./bin/tool relative
env /workspace/bin/tool wrapped
/workspace/bin/tool --value $DYNAMIC
/workspace/bin/tool > result.txt
)sh";
    const std::vector<ProcessLaunch> shellLaunches =
        parseProcessLaunches(
            shellLaunchSource,
            BuildInvocationFileKind::Shell);
    require(
        shellLaunches.size() == 4 &&
            shellLaunches[0].executablePath == "/workspace/bin/tool" &&
            shellLaunches[0].arguments ==
                std::vector<std::string>{"--mode", "fast", "two words"} &&
            shellLaunches[0].line == 2 &&
            shellLaunches[1].executablePath == "/workspace/bin/tool" &&
            shellLaunches[1].arguments ==
                std::vector<std::string>{"second"} &&
            shellLaunches[3].fileAccesses.size() == 1 &&
            shellLaunches[3].fileAccesses[0].kind == "STDOUT_TO" &&
            shellLaunches[3].fileAccesses[0].path == "result.txt" &&
            shellLaunches[3].fileAccesses[0].mode == "TRUNCATE",
        "Shell parser did not preserve direct launch arguments");

    const std::vector<ProcessLaunch> shellIoLaunches = parseProcessLaunches(
        "/workspace/bin/tool < input.json > output.json "
        "2>> errors.log --input-file /workspace/data.txt "
        "--output=/workspace/report.txt\n",
        BuildInvocationFileKind::Shell);
    require(
        shellIoLaunches.size() == 1 &&
            shellIoLaunches[0].arguments ==
                std::vector<std::string>{
                    "--input-file",
                    "/workspace/data.txt",
                    "--output=/workspace/report.txt"} &&
            shellIoLaunches[0].fileAccesses.size() == 5 &&
            shellIoLaunches[0].fileAccesses[0].kind == "STDIN_FROM" &&
            shellIoLaunches[0].fileAccesses[0].mode == "READ" &&
            shellIoLaunches[0].fileAccesses[1].kind == "STDOUT_TO" &&
            shellIoLaunches[0].fileAccesses[1].mode == "TRUNCATE" &&
            shellIoLaunches[0].fileAccesses[2].kind == "STDERR_TO" &&
            shellIoLaunches[0].fileAccesses[2].mode == "APPEND" &&
            shellIoLaunches[0].fileAccesses[3].kind == "READS_FILE" &&
            shellIoLaunches[0].fileAccesses[4].kind == "WRITES_FILE",
        "Shell parser did not extract supported process file access");
    const std::vector<ProcessLaunch> attachedRedirection =
        parseProcessLaunches(
            "/workspace/bin/tool>out.log\n",
            BuildInvocationFileKind::Shell);
    require(
        attachedRedirection.size() == 1 &&
            attachedRedirection[0].fileAccesses.size() == 1 &&
            attachedRedirection[0].fileAccesses[0].path == "out.log",
        "Shell parser did not recognize an attached redirection");

    const std::string powershellLaunchSource =
        "& 'C:/workspace/bin/tool.exe' -mode 'two words'\n"
        "'C:/workspace/bin/tool.exe' -mode ignored\n"
        "& $env:TOOL -mode dynamic\n"
        "& 'C:/workspace/bin/tool.exe' -mode fast 2>&1\n"
        "Start-Process -FilePath 'C:/workspace/bin/tool.exe'\n";
    const std::vector<ProcessLaunch> powershellLaunches =
        parseProcessLaunches(
            powershellLaunchSource,
            BuildInvocationFileKind::PowerShell);
    require(
        powershellLaunches.size() == 1 &&
            powershellLaunches[0].executablePath ==
                "C:/workspace/bin/tool.exe" &&
            powershellLaunches[0].arguments ==
                std::vector<std::string>{"-mode", "two words"} &&
            powershellLaunches[0].line == 1,
        "PowerShell parser accepted dynamic or indirect launches");
    const std::vector<ProcessLaunch> powershellIoLaunches =
        parseProcessLaunches(
            "& 'C:/workspace/bin/tool.exe' > 'C:/workspace/out file.txt' "
            "2> C:/workspace/error.txt\n",
            BuildInvocationFileKind::PowerShell);
    require(
        powershellIoLaunches.size() == 1 &&
            powershellIoLaunches[0].fileAccesses.size() == 2 &&
            powershellIoLaunches[0].fileAccesses[0].kind == "STDOUT_TO" &&
            powershellIoLaunches[0].fileAccesses[0].path ==
                "C:/workspace/out file.txt" &&
            powershellIoLaunches[0].fileAccesses[1].kind == "STDERR_TO",
        "PowerShell parser did not extract output and error redirections");
    require(
        parseProcessLaunches(
            "/workspace/bin/tool > first.log > second.log\n"
            "/workspace/bin/tool | another-command\n"
            "/workspace/bin/tool > *.log\n"
            "/workspace/bin/tool > \"\"\n",
            BuildInvocationFileKind::Shell)
            .empty(),
        "Shell parser accepted duplicate stream redirection or a pipeline");
    require(
        parseProcessLaunches(
            shellLaunchSource,
            BuildInvocationFileKind::Makefile)
            .empty(),
        "Process launch parser treated Makefile recipes as scripts");

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
