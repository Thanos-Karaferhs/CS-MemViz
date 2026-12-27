#pragma once
// Compiles and runs a student's .c files from any folder, with the trackers added
// automatically (gcc -include), so the code needs no #include and no copied headers.
// No ImGui in here.

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

enum class RunnerState { Idle, Compiling, CompileFailed, Running, Finished };

class ProgramRunner {
public:
    ProgramRunner();
    ~ProgramRunner();

    // Never blocks. Returns false if something is already compiling or running.
    bool Start(const std::vector<std::filesystem::path>& sources);

    // Call once per frame.
    void Update();

    // Stops the program that is running, if any.
    void Stop();

    RunnerState State() const;
    std::string Output() const;            // compiler errors and warnings, UTF-8
    std::filesystem::path Program() const; // the exe, matches SavedRun::program
    int ExitCode() const;                  // valid when Finished

    // Windows file dialog for one or more .c files. Empty if cancelled.
    static std::vector<std::filesystem::path> PickSources(void* ownerWindow);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
