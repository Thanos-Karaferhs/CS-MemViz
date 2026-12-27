#pragma once
// The saved runs: every tracked program has its own log, so running a tree does not
// overwrite the list that was run before it. No ImGui in here.
//
// Folder:  %LOCALAPPDATA%\CS-MemViz\logs
// Files:   <exe name>-<hash of the full exe path>.nodes.csv   (tracker2nd.h)
//          <exe name>-<hash of the full exe path>.ptrs.csv    (tracker1st.h)
// The first row of both is:  PROGRAM,<full exe path>
// Running the same program again replaces its own files only.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct SavedRun {
    std::string name;                  // "test_tree", UTF-8, for display
    std::filesystem::path program;     // full path of the exe
    std::filesystem::path nodesLog;    // empty if the program did not use tracker2nd.h
    std::filesystem::path ptrsLog;     // empty if the program did not use tracker1st.h
    std::int64_t modified = 0;         // last save, seconds since 1970
};

std::filesystem::path LogFolder();

// All saved runs, newest first.
std::vector<SavedRun> ListRuns();

// Deletes the log files of one run (never the program itself).
bool DeleteRun(const SavedRun& run);
