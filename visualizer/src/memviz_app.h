#pragma once
// What the app knows and does: the saved runs, the run that is open and the program
// that is running. No drawing in here, memviz_ui.h shows it.

#include "memviz_draw.h"
#include "memviz_graph.h"
#include "memviz_layout.h"
#include "memviz_pointers.h"
#include "memviz_runner.h"
#include "memviz_runs.h"
#include "memviz_theme.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// Windows keeps paths in UTF-16, ImGui wants UTF-8.
inline std::string Utf8(const std::filesystem::path& path)
{
    const std::wstring wide = path.wstring();
    const int length = static_cast<int>(wide.size());
    std::string text(WideCharToMultiByte(CP_UTF8, 0, wide.data(), length, nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), length, &text[0], static_cast<int>(text.size()), nullptr, nullptr);
    return text;
}

inline bool SamePath(const std::filesystem::path& a, const std::filesystem::path& b)
{
    return _wcsicmp(a.c_str(), b.c_str()) == 0; // Windows paths ignore case
}

// The few facts about a run that the list on the left shows.
struct RunSummary {
    std::string state;               // running, exited, crashed
    unsigned long left = 0;          // blocks that are not freed
};

// The run on the paper.
struct OpenRun {
    std::filesystem::path program;   // empty: no run is open
    SavedRun files;
    MemLog log;
    Analysis analysis;
    Scene scene;
    std::vector<int> structureOf;    // for every block, its index in analysis.structures or -1
    std::vector<PtrSnapshot> steps;
    bool hasNodes = false;           // there is a tracker2nd.h log
    size_t nodesHash = 0, ptrsHash = 0;
    int badReads = 0;                // reads in a row that looked half written

    bool showPointers = false;
    ViewMode mode = ViewMode::Auto;
    int selectedBlock = -1, selectedStep = -1;
    View nodeView, pointerView;
    bool fitNow = true;              // fit without gliding, for a run that was just opened

    bool Has() const { return hasNodes || !steps.empty(); }
    bool Ended() const { return log.state != "running"; }
    View& CurrentView() { return showPointers ? pointerView : nodeView; }
};

class App {
public:
    ProgramRunner runner;
    std::vector<SavedRun> runs;
    std::map<std::filesystem::path, RunSummary> summaries;  // by node log
    OpenRun open;
    std::string notice;              // a short message in the top bar
    bool showOutput = false;         // the compiler messages cover the paper
    bool stopped = false;            // the last program was ended with the Stop button
    bool noData = false;             // the last program ended without saving anything

    bool Busy() const { return runner.State() == RunnerState::Compiling || runner.State() == RunnerState::Running; }
    bool CanRunAgain() const { return !lastSources.empty() && !Busy(); }
    std::string ProgramName() const { return Utf8(runner.Program().stem()); }

    void OpenFiles(const std::vector<std::filesystem::path>& files)
    {
        std::vector<std::filesystem::path> sources;
        for (const auto& file : files)
            if (_wcsicmp(file.extension().c_str(), L".c") == 0) sources.push_back(file);

        if (files.empty()) return;
        if (sources.empty()) return Say("Only .c files can be opened");
        if (Busy()) return Say("Stop the running program first");
        lastSources = sources;
        RunAgain();
    }

    void RunAgain()
    {
        notice.clear();
        stopped = noData = showOutput = false;
        runner.Start(lastSources);
    }

    void Stop()
    {
        stopped = true;
        runner.Stop();
    }

    // The student picked a run from the list.
    void Choose(const SavedRun& run)
    {
        Open(run);
        followLatest = SamePath(run.program, runs[0].program);
    }

    void Delete(const SavedRun& run)
    {
        if (!DeleteRun(run)) Say(run.name + " is still running, so it cannot be deleted yet");
        else if (SamePath(run.program, open.program)) open = OpenRun();
        LookForChanges();
    }

    void SetMode(ViewMode mode)
    {
        open.mode = mode;
        Analyse();
        open.nodeView.touched = false;
    }

    // Long lists continue on the next row, so the layout depends on the window.
    void SetRowWidth(float width)
    {
        if (width == rowWidth) return;
        rowWidth = width;
        MakeScene();
    }

    // Selects a block and moves the paper so that it is in the middle.
    void SelectBlock(int block)
    {
        open.selectedBlock = block;
        for (const SceneBox& box : open.scene.boxes) {
            if (box.block != block) continue;
            open.nodeView.LookAt(ImVec2(box.pos.x + box.size.x / 2, box.pos.y + box.size.y / 2));
            return;
        }
    }

    // Called every frame. The files are checked once a second, or right after the
    // program started or ended.
    void Update()
    {
        runner.Update();
        const RunnerState state = runner.State();
        const auto now = Clock::now();
        const bool changed = state != lastState;
        lastState = state;
        if (changed) {
            showOutput = state == RunnerState::CompileFailed;
            selectProgram = state == RunnerState::Running || state == RunnerState::Finished;
        }

        if (!notice.empty() && now > noticeEnd) notice.clear();
        if (!changed && now - lastLook < std::chrono::seconds(1)) return;
        lastLook = now;
        LookForChanges();
        if (changed && state == RunnerState::Finished && selectProgram) ShowNoData();
    }

private:
    using Clock = std::chrono::steady_clock;

    std::vector<std::filesystem::path> lastSources;
    RunnerState lastState = RunnerState::Idle;
    Clock::time_point lastLook, noticeEnd;
    bool selectProgram = false;      // open the run of the program as soon as it is saved
    float rowWidth = 900.0f;         // in paper units
    bool followLatest = true;        // open new runs, until the student picks an older one

    void Say(const std::string& text)
    {
        notice = text;
        noticeEnd = Clock::now() + std::chrono::seconds(6);
    }

    void Open(const SavedRun& run)
    {
        if (SamePath(run.program, open.program)) return;
        open = OpenRun();
        open.program = run.program;
        open.files = run;
        Reload();
        open.showPointers = !open.hasNodes && !open.steps.empty();
    }

    // The program ended and there is no log of it. Its old drawing would be wrong now.
    void ShowNoData()
    {
        selectProgram = false;
        noData = true;
        open = OpenRun();
        open.program = runner.Program();
        open.files.modified = runs.empty() ? 0 : runs[0].modified; // the runs before it are not news
    }

    void LookForChanges()
    {
        runs = ListRuns();
        for (const SavedRun& run : runs) ReadSummary(run);

        if (const SavedRun* fresh = selectProgram ? Find(runner.Program()) : nullptr) {
            selectProgram = false;
            followLatest = true;
            Open(*fresh);
        }
        else if (!runs.empty() && (open.program.empty() || (followLatest && runs[0].modified > open.files.modified))) {
            Open(runs[0]);
        }

        // A program deletes its old log when it starts, so its run is missing until it
        // calls malloc. Until then the last drawing stays.
        if (const SavedRun* current = Find(open.program)) {
            open.files = *current;
            Reload();
        }
    }

    const SavedRun* Find(const std::filesystem::path& program) const
    {
        for (const SavedRun& run : runs)
            if (!program.empty() && SamePath(run.program, program)) return &run;
        return nullptr;
    }

    // Only the first two rows: PROGRAM,... and RUN,state,mallocs,frees,...
    void ReadSummary(const SavedRun& run)
    {
        if (run.nodesLog.empty()) return;
        std::ifstream file(run.nodesLog);
        std::string row, tag, state, allocs, frees;
        std::getline(file, row);
        std::getline(file, row);
        std::stringstream ss(row);
        std::getline(ss, tag, ',');
        std::getline(ss, state, ',');
        std::getline(ss, allocs, ',');
        std::getline(ss, frees, ',');
        if (tag != "RUN") return;
        try {
            summaries[run.nodesLog] = { state, std::stoul(allocs) - std::stoul(frees) };
        }
        catch (...) {} // half written, the next look will get it
    }

    // A hash and not the time of the file: Windows may not update the time while the
    // program still has the log open. 0 = could not be read.
    static size_t HashOf(const std::filesystem::path& path)
    {
        if (path.empty()) return 0;
        std::ifstream file(path, std::ios::binary);
        if (!file) return 0;
        const std::string all((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        return std::hash<std::string>()(all);
    }

    void Reload()
    {
        const size_t nodes = HashOf(open.files.nodesLog), ptrs = HashOf(open.files.ptrsLog);
        if (nodes != 0 && nodes != open.nodesHash && ReloadNodes()) open.nodesHash = nodes;
        if (ptrs != 0 && ptrs != open.ptrsHash && ReloadSteps()) open.ptrsHash = ptrs;

        // the new run of this program saved only one of the two
        if (nodes == 0 && ptrs != 0 && open.files.nodesLog.empty() && open.hasNodes) ForgetNodes();
        if (ptrs == 0 && nodes != 0 && open.files.ptrsLog.empty() && !open.steps.empty()) ForgetSteps();
    }

    void ForgetNodes()
    {
        open.log = MemLog();
        open.hasNodes = false;
        open.nodesHash = 0;
        open.selectedBlock = -1;
        open.showPointers = true;
        Analyse();
    }

    void ForgetSteps()
    {
        open.steps.clear();
        open.ptrsHash = 0;
        open.selectedStep = -1;
        open.showPointers = false;
    }

    bool ReloadNodes()
    {
        MemLog log;
        if (!ParseNodeLog(open.files.nodesLog, log)) return false;

        // The log is rewritten in place, so a read can catch it half way. Keep the last good
        // one, but not for ever: a strange log is better than nothing.
        const bool complete = !log.state.empty() && log.blocks.size() == log.allocs - log.frees;
        if (!complete && ++open.badReads < 4) return false;
        open.badReads = 0;

        const int id = open.selectedBlock >= 0 ? open.log.blocks[open.selectedBlock].id : -1;
        open.log = std::move(log);
        open.hasNodes = true;
        open.selectedBlock = -1;
        for (size_t i = 0; i < open.log.blocks.size(); ++i)
            if (open.log.blocks[i].id == id) open.selectedBlock = static_cast<int>(i);
        Analyse();
        return true;
    }

    bool ReloadSteps()
    {
        if (!ParsePtrLogFile(open.files.ptrsLog, open.steps)) return false;
        if (open.selectedStep >= static_cast<int>(open.steps.size())) open.selectedStep = -1;
        return true;
    }

    void Analyse()
    {
        open.analysis = Analyze(open.log, open.mode);
        MakeScene();
        open.structureOf.assign(open.log.blocks.size(), -1);
        for (size_t i = 0; i < open.analysis.structures.size(); ++i)
            for (int node : open.analysis.structures[i].nodes) open.structureOf[node] = static_cast<int>(i);
    }

    void MakeScene() { open.scene = SceneBuilder(open.log, open.analysis, rowWidth).Build(); }
};
