// See memviz_runner.h. Windows only.
//
// 1. gcc runs hidden and its messages come back through a pipe.
// 2. The program runs in a new console window. cmd.exe starts it, writes its exit
//    code to a file and then waits for a key, so the window does not vanish.
// Update() only looks at how far these are, so the UI never waits.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "memviz_runner.h"

#include <windows.h>
#include <commdlg.h>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <system_error>

#ifdef _MSC_VER
#pragma comment(lib, "comdlg32.lib")
#endif

namespace fs = std::filesystem;

static const size_t MAX_OUTPUT = 200000; // more text than this only slows the UI down

struct ProgramRunner::Impl {
    RunnerState state = RunnerState::Idle;
    std::string output;
    fs::path folder;   // of the first source, both gcc and the program run in it
    fs::path program;
    fs::path compiled; // what gcc writes, renamed to program afterwards
    fs::path codeFile; // cmd.exe writes the program's exit code here
    int exitCode = 0;

    HANDLE process = nullptr; // gcc or cmd.exe
    HANDLE job = nullptr;     // that process and everything it started
    HANDLE pipe = nullptr;    // what gcc prints

    bool Launch(std::wstring command, DWORD flags, HANDLE printTo);
    void ReadPipe();
    void CloseAll();
    void Fail(const std::string& message);
    void RunProgram();
    bool ReadExitCode();
};

// ---- small helpers ---------------------------------------------------------

static std::string ToUtf8(const std::wstring& text) {
    int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string result(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), &result[0], size, nullptr, nullptr);
    return result;
}

// New versions of gcc print file names in UTF-8, old ones in the Windows code page.
static std::string GccTextToUtf8(const std::string& text) {
    int length = (int)text.size();
    if (length == 0 || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, nullptr, 0) > 0)
        return text;
    std::wstring wide(MultiByteToWideChar(CP_ACP, 0, text.data(), length, nullptr, 0), L'\0');
    MultiByteToWideChar(CP_ACP, 0, text.data(), length, &wide[0], (int)wide.size());
    return ToUtf8(wide);
}

static std::wstring GetEnv(const wchar_t* name) {
    std::wstring value(GetEnvironmentVariableW(name, nullptr, 0), L'\0');
    value.resize(GetEnvironmentVariableW(name, &value[0], (DWORD)value.size()));
    return value;
}

// Not fs::absolute + lexically_normal: with g++ those break \\server\share paths.
static fs::path FullPath(const fs::path& path) {
    std::wstring buffer(32768, L'\0');
    buffer.resize(GetFullPathNameW(path.c_str(), (DWORD)buffer.size(), &buffer[0], nullptr));
    return buffer;
}

// The linker of gcc cannot open paths with letters outside the Windows code page, for
// example Greek on an English Windows. The short form (C:\Users\1234~1) is plain ASCII.
// Same path back if the drive has no short names.
static fs::path ShortPath(const fs::path& path) {
    std::wstring buffer(32768, L'\0');
    buffer.resize(GetShortPathNameW(path.c_str(), &buffer[0], (DWORD)buffer.size()));
    return buffer.empty() ? path : fs::path(buffer);
}

// Adds one argument to a command line. File names cannot contain a quote, so the only
// special case is a \ at the end, which would escape the closing quote.
static void AddArg(std::wstring& command, const std::wstring& arg) {
    if (!command.empty())
        command += L' ';
    command += L'"' + arg;
    if (!arg.empty() && arg.back() == L'\\')
        command += L'\\';
    command += L'"';
}

static bool FileExists(const fs::path& path) {
    std::error_code error;
    return fs::is_regular_file(path, error);
}

// Looks for "tracker" next to the app, then in the folders above it: the app is in
// build\ or in Visual Studio's x64\Debug\ while it is being developed.
static fs::path FindTracker() {
    std::wstring exe(32768, L'\0');
    exe.resize(GetModuleFileNameW(nullptr, &exe[0], (DWORD)exe.size()));

    for (fs::path dir = fs::path(exe).parent_path(); ; dir = dir.parent_path()) {
        if (FileExists(dir / "tracker" / "tracker1st.h") && FileExists(dir / "tracker" / "tracker2nd.h"))
            return dir / "tracker";
        if (dir == dir.parent_path())
            return {};
    }
}

static fs::path FindGcc() {
    std::wstring path = GetEnv(L"PATH");
    std::wstring found(32768, L'\0');
    found.resize(SearchPathW(path.c_str(), L"gcc.exe", nullptr, (DWORD)found.size(), &found[0], nullptr));
    if (!found.empty())
        return found;

    for (const wchar_t* bin : { L"C:\\msys64\\ucrt64\\bin", L"C:\\msys64\\mingw64\\bin", L"C:\\MinGW\\bin" }) {
        if (FileExists(fs::path(bin) / "gcc.exe")) {
            // gcc, and maybe the student's program, load DLLs from this folder.
            SetEnvironmentVariableW(L"PATH", (bin + (L";" + path)).c_str());
            return fs::path(bin) / "gcc.exe";
        }
    }
    return {};
}

// %LOCALAPPDATA%\CS-MemViz\programs\<hash of the source path>\<source name>.exe
// Never next to the source: that folder may be read-only or have an exe with this name.
// The same source always gets the same path, because the logs are kept per exe path.
static fs::path ProgramPath(const fs::path& source) {
    std::wstring text = source.wstring();
    CharLowerBuffW(&text[0], (DWORD)text.size()); // Windows paths ignore case

    std::uint64_t hash = 14695981039346656037ull; // FNV-1a
    for (wchar_t c : text)
        hash = (hash ^ c) * 1099511628211ull;
    wchar_t folder[17];
    swprintf(folder, 17, L"%016llx", (unsigned long long)hash);

    std::error_code error;
    fs::path base = GetEnv(L"LOCALAPPDATA");
    if (base.empty())
        base = fs::temp_directory_path(error);
    return base / "CS-MemViz" / "programs" / folder / (source.stem().wstring() + L".exe");
}

// ---- processes -------------------------------------------------------------

bool ProgramRunner::Impl::Launch(std::wstring command, DWORD flags, HANDLE printTo) {
    // Closing the job ends every process in it, even if CS-MemViz itself crashes.
    job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));

    std::wstring title = L"CS-MemViz: " + program.stem().wstring();
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    startup.lpTitle = &title[0];
    if (printTo) {
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdOutput = printTo;
        startup.hStdError = printTo;
    }

    // Suspended, so that it cannot start anything before it is in the job.
    PROCESS_INFORMATION info = {};
    if (!CreateProcessW(nullptr, &command[0], nullptr, nullptr, printTo != nullptr, flags | CREATE_SUSPENDED,
                        nullptr, folder.c_str(), &startup, &info))
        return false;
    AssignProcessToJobObject(job, info.hProcess);
    ResumeThread(info.hThread);
    CloseHandle(info.hThread);
    process = info.hProcess;
    return true;
}

// Takes what gcc has printed so far. gcc stops when the pipe is full, so the text over
// the limit is read too and thrown away.
void ProgramRunner::Impl::ReadPipe() {
    char buffer[4096];
    DWORD waiting = 0, got = 0;
    while (PeekNamedPipe(pipe, nullptr, 0, nullptr, &waiting, nullptr) && waiting > 0 &&
           ReadFile(pipe, buffer, sizeof(buffer), &got, nullptr)) {
        if (output.size() <= MAX_OUTPUT)
            output.append(buffer, got);
    }
}

void ProgramRunner::Impl::CloseAll() {
    for (HANDLE* handle : { &job, &process, &pipe }) {
        if (*handle)
            CloseHandle(*handle);
        *handle = nullptr;
    }
}

void ProgramRunner::Impl::Fail(const std::string& message) {
    CloseAll();
    output += message;
    state = RunnerState::CompileFailed;
}

void ProgramRunner::Impl::RunProgram() {
    if (!MoveFileExW(compiled.c_str(), program.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        Fail("Cannot replace " + ToUtf8(program.wstring()) + "\nIs the program still running?\n");
        return;
    }
    std::error_code error;
    fs::remove(codeFile, error); // from the previous run

    // cmd.exe never reads the paths as commands: it takes them from variables, and the
    // value of a !variable! is not parsed. pushd is for network folders (\\server\...),
    // which cmd.exe does not accept as its working directory.
    SetEnvironmentVariableW(L"MEMVIZ_EXE", program.c_str());
    SetEnvironmentVariableW(L"MEMVIZ_DIR", folder.c_str());
    SetEnvironmentVariableW(L"MEMVIZ_CODE_FILE", codeFile.c_str());
    folder = program.parent_path();

    wchar_t system[MAX_PATH] = L"";
    GetSystemDirectoryW(system, MAX_PATH);
    std::wstring command;
    AddArg(command, std::wstring(system) + L"\\cmd.exe");
    command += L" /d /v:on /s /c \""
               L"pushd \"!MEMVIZ_DIR!\" & \"!MEMVIZ_EXE!\" & set MEMVIZ_CODE=!errorlevel!"
               L"& (echo !MEMVIZ_CODE!)>\"!MEMVIZ_CODE_FILE!\""
               L"& popd & echo."
               L"& echo Program ended with code !MEMVIZ_CODE!. Press any key to close."
               L"& pause >nul\"";

    // Ctrl+C can be switched off by whatever started CS-MemViz, and programs inherit that.
    SetConsoleCtrlHandler(nullptr, FALSE);
    if (Launch(command, CREATE_NEW_CONSOLE, nullptr))
        state = RunnerState::Running;
    else
        Fail("The program was compiled but Windows could not start it.\n");
}

// False until the whole line is in the file.
bool ProgramRunner::Impl::ReadExitCode() {
    std::ifstream file(codeFile);
    return file >> exitCode && file.get() == '\n';
}

// ---- public ----------------------------------------------------------------

ProgramRunner::ProgramRunner() : impl(new Impl) {}
ProgramRunner::~ProgramRunner() { impl->CloseAll(); }

RunnerState ProgramRunner::State() const { return impl->state; }
std::string ProgramRunner::Output() const { return impl->state == RunnerState::Compiling ? "" : impl->output; }
fs::path ProgramRunner::Program() const { return impl->program; }
int ProgramRunner::ExitCode() const { return impl->exitCode; }

bool ProgramRunner::Start(const std::vector<fs::path>& sources) {
    if (sources.empty() || impl->state == RunnerState::Compiling || impl->state == RunnerState::Running)
        return false;
    impl->CloseAll(); // also closes the last window if it still waits for a key

    fs::path first = FullPath(sources[0]);
    impl->folder = first.parent_path();
    impl->program = ProgramPath(first);
    impl->codeFile = impl->program.parent_path() / "exit_code.txt";
    impl->output.clear();
    impl->exitCode = 0;

    fs::path gcc = FindGcc();
    if (gcc.empty()) {
        impl->Fail("gcc was not found, so the program cannot be compiled.\n\n"
                   "1. Install MSYS2 from https://www.msys2.org (keep the folder C:\\msys64)\n"
                   "2. Open \"MSYS2 UCRT64\" from the Start menu and run:\n"
                   "       pacman -S mingw-w64-ucrt-x86_64-gcc\n"
                   "3. Try again here.\n");
        return true;
    }
    fs::path tracker = FindTracker();
    if (tracker.empty()) {
        impl->Fail("tracker1st.h and tracker2nd.h were not found.\n"
                   "They must be in a folder named \"tracker\" next to CS_MemViz.exe.\n");
        return true;
    }
    std::error_code error;
    fs::create_directories(impl->program.parent_path(), error);
    if (error) {
        impl->Fail("Cannot create the folder " + ToUtf8(impl->program.parent_path().wstring()) + "\n");
        return true;
    }

    // The linker problem again: plain name here, and gcc's own temporary files.
    impl->compiled = ShortPath(impl->program.parent_path()) / "compiled.exe";
    std::wstring temp = GetEnv(L"TMP");
    if (!temp.empty())
        SetEnvironmentVariableW(L"TMP", ShortPath(temp).c_str());

    std::wstring command;
    AddArg(command, gcc.wstring());
    command += L" -g -Wall";
    AddArg(command, L"-I" + tracker.wstring());
    for (const wchar_t* header : { L"tracker1st.h", L"tracker2nd.h" }) {
        AddArg(command, L"-include");
        AddArg(command, (tracker / header).wstring());
    }
    for (const fs::path& source : sources) {
        // Relative to the working directory, so __FILE__ in the log is just "list.c".
        // On another drive this gives the full path.
        std::wstring name = FullPath(source).lexically_proximate(impl->folder).wstring();
        if (name[0] == L'-' || name[0] == L'@') // gcc would read these as options
            name = L".\\" + name;
        AddArg(command, name);
    }
    AddArg(command, L"-o");
    AddArg(command, impl->compiled.wstring());

    // gcc inherits the writing end. Ours is closed right after, only gcc keeps it open.
    HANDLE writeEnd = nullptr;
    SECURITY_ATTRIBUTES inherit = { sizeof(inherit), nullptr, TRUE };
    CreatePipe(&impl->pipe, &writeEnd, &inherit, 1 << 20);
    SetHandleInformation(impl->pipe, HANDLE_FLAG_INHERIT, 0);
    bool started = impl->Launch(command, CREATE_NO_WINDOW, writeEnd);
    CloseHandle(writeEnd);

    if (started)
        impl->state = RunnerState::Compiling;
    else
        impl->Fail("Could not start " + ToUtf8(gcc.wstring()) + "\n");
    return true;
}

void ProgramRunner::Update() {
    if (impl->state == RunnerState::Compiling) {
        // Ask first and read after, so the last lines are not missed.
        bool done = WaitForSingleObject(impl->process, 0) == WAIT_OBJECT_0;
        impl->ReadPipe();
        if (!done)
            return;

        DWORD code = 1;
        GetExitCodeProcess(impl->process, &code);
        impl->CloseAll();

        std::string& output = impl->output;
        if (output.size() > MAX_OUTPUT) {
            output.resize(output.rfind('\n', MAX_OUTPUT) + 1);
            output += "... there are more messages, fix these first.\n";
        }
        output.erase(std::remove(output.begin(), output.end(), '\r'), output.end());
        output = GccTextToUtf8(output);

        if (code == 0)
            impl->RunProgram();
        else
            impl->Fail("");
    } else if (impl->state == RunnerState::Running) {
        bool closed = WaitForSingleObject(impl->process, 0) == WAIT_OBJECT_0;
        if (impl->ReadExitCode()) {
            impl->state = RunnerState::Finished; // the window stays open until a key is pressed
        } else if (closed) {
            // The window was closed, or Ctrl+C was pressed, before the program ended.
            DWORD code = 0;
            GetExitCodeProcess(impl->process, &code);
            impl->exitCode = code ? (int)code : 1;
            impl->CloseAll(); // ends the program too, if it is still there
            impl->state = RunnerState::Finished;
        }
    }
}

void ProgramRunner::Stop() {
    if (impl->state == RunnerState::Compiling) {
        impl->CloseAll();
        impl->output.clear();
        impl->state = RunnerState::Idle;
    } else if (impl->state == RunnerState::Running) {
        impl->CloseAll();
        impl->exitCode = 1;
        impl->state = RunnerState::Finished;
    }
}

std::vector<fs::path> ProgramRunner::PickSources(void* ownerWindow) {
    std::wstring buffer(32768, L'\0');
    OPENFILENAMEW dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = (HWND)ownerWindow;
    dialog.lpstrTitle = L"Open C files (Ctrl+click to select more than one)";
    dialog.lpstrFilter = L"C source files (*.c)\0*.c\0";
    dialog.lpstrFile = &buffer[0];
    dialog.nMaxFile = (DWORD)buffer.size();
    dialog.Flags = OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog))
        return {};

    // One file:   full path \0 \0
    // More files: folder \0 name \0 name \0 \0
    fs::path first = buffer.c_str();
    std::vector<fs::path> files;
    for (const wchar_t* name = buffer.c_str() + first.wstring().size() + 1; *name; name += wcslen(name) + 1)
        files.push_back(first / name);
    if (files.empty())
        files.push_back(first);
    // The first file names the program, so do not depend on the order of the clicks.
    std::sort(files.begin(), files.end());
    return files;
}
