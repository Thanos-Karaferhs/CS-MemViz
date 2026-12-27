// See memviz_runs.h for the folder and the file names.
#include "memviz_runs.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <sys/types.h>
#include <sys/stat.h>

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX // g++ already defines it
#define NOMINMAX
#endif
#include <windows.h>

namespace fs = std::filesystem;

// Not fs::u8path / u8string: those throw if a damaged log has invalid text.
static std::wstring FromUtf8(const std::string& s)
{
    const int size = static_cast<int>(s.size());
    std::wstring wide(MultiByteToWideChar(CP_UTF8, 0, s.data(), size, nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), size, wide.data(), static_cast<int>(wide.size()));
    return wide;
}

static std::string ToUtf8(const std::wstring& s)
{
    const int size = static_cast<int>(s.size());
    std::string utf8(WideCharToMultiByte(CP_UTF8, 0, s.data(), size, nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), size, utf8.data(), static_cast<int>(utf8.size()), nullptr, nullptr);
    return utf8;
}

// The path in the first row, or empty if this is not one of our logs.
static fs::path ReadProgram(const fs::path& log)
{
    char row[4096] = "";
    std::ifstream file(log);
    file.getline(row, sizeof(row));

    const std::string line = row;
    if (!file || line.rfind("PROGRAM,", 0) != 0) return {};

    const fs::path program = FromUtf8(line.substr(8));
    return program.is_absolute() ? program : fs::path();
}

static std::int64_t ModifiedTime(const fs::path& file)
{
    struct _stat64 info;
    return _wstat64(file.c_str(), &info) == 0 ? info.st_mtime : 0;
}

fs::path LogFolder()
{
    // Not getenv: it loses the Greek letters of a username on a non-Greek Windows.
    wchar_t base[1024];
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, 1024);
    return fs::path(n > 0 && n < 1024 ? base : L".") / L"CS-MemViz" / L"logs";
}

std::vector<SavedRun> ListRuns()
{
    const std::wstring nodesEnd = L".nodes.csv", ptrsEnd = L".ptrs.csv";
    std::map<std::wstring, SavedRun> found; // by file name without the ending: pairs the two logs

    // The error codes instead of exceptions: the folder does not exist before the
    // first run, and a log can disappear while we are looking.
    std::error_code error;
    for (fs::directory_iterator it(LogFolder(), error), end; !error && it != end; it.increment(error)) {
        const std::wstring file = it->path().filename().wstring();
        const auto endsWith = [&](const std::wstring& s) {
            return file.size() > s.size() && file.compare(file.size() - s.size(), s.size(), s) == 0;
        };

        const bool nodes = endsWith(nodesEnd);
        if (!nodes && !endsWith(ptrsEnd)) continue;

        const fs::path program = ReadProgram(it->path());
        if (program.empty()) continue;

        SavedRun& run = found[file.substr(0, file.size() - (nodes ? nodesEnd : ptrsEnd).size())];
        run.program = program;
        run.name = ToUtf8(program.stem().wstring());
        (nodes ? run.nodesLog : run.ptrsLog) = it->path();
        run.modified = std::max(run.modified, ModifiedTime(it->path()));
    }

    std::vector<SavedRun> runs;
    for (auto& entry : found)
        runs.push_back(std::move(entry.second));
    std::stable_sort(runs.begin(), runs.end(), [](const SavedRun& a, const SavedRun& b) {
        return a.modified > b.modified;
    });
    return runs;
}

bool DeleteRun(const SavedRun& run)
{
    bool deleted = true;
    for (const fs::path& log : { run.nodesLog, run.ptrsLog }) {
        std::error_code error;
        if (!log.empty()) fs::remove(log, error); // already gone is not an error
        if (error) deleted = false;               // e.g. the program is still running
    }
    return deleted;
}
