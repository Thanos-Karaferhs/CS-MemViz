#ifndef TRACKER1st_H
#define TRACKER1st_H

/*
 * CS-MemViz, 1st year tracker (pointers).
 *
 * TRACK_PTR(p); saves where p is, where it points to and the value there.
 */

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#ifdef _WIN32
#include <direct.h>
#endif

/* ---------------------------------------------------------------------------
 * Where the logs go. Every program has its own, so a tree does not overwrite the
 * list that was run before it:
 *   %LOCALAPPDATA%\CS-MemViz\logs\<exe name>-<hash of the full exe path>.<kind>.csv
 * This part is the same in tracker1st.h and tracker2nd.h, so that each of them
 * also works alone. If you change it, change it in both.
 */
#ifndef MEMVIZ_LOG_FILE
#define MEMVIZ_LOG_FILE

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996) /* _wfopen "unsafe" warning */
#endif

#ifdef _WIN32
#define MEMVIZ_PATH 1024

/* Written by hand, because windows.h would add thousands of names to the student's
 * code. The types are the same as in windows.h, so including that too is fine. */
#ifdef __cplusplus
extern "C" {
#endif
struct HINSTANCE__;
__declspec(dllimport) unsigned long __stdcall GetModuleFileNameW(struct HINSTANCE__ *, wchar_t *, unsigned long);
__declspec(dllimport) unsigned long __stdcall GetEnvironmentVariableW(const wchar_t *, wchar_t *, unsigned long);
__declspec(dllimport) int __stdcall LCMapStringW(unsigned long, unsigned long, const wchar_t *, int, wchar_t *, int);
__declspec(dllimport) int __stdcall WideCharToMultiByte(unsigned int, unsigned long, const wchar_t *, int, char *, int, const char *, int *);
#ifdef __cplusplus
}
#endif

/* Wide characters everywhere: folders and usernames may be Greek. */
static inline void memviz_log_path(wchar_t *path, const wchar_t *kind)
{
    wchar_t base[MEMVIZ_PATH], exe[MEMVIZ_PATH] = L"", upper[MEMVIZ_PATH] = L"";
    wchar_t *name, *dot, *c;
    unsigned int hash = 2166136261u; /* FNV-1a */
    unsigned long n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MEMVIZ_PATH);

    if (n == 0 || n >= MEMVIZ_PATH)
        wcscpy(base, L".");

    /* Hash the path in capitals (0x7F = any language, 0x200 = to upper case),
     * because for Windows C:\List.exe and c:\list.exe are the same file. */
    GetModuleFileNameW(NULL, exe, MEMVIZ_PATH - 1);
    LCMapStringW(0x7F, 0x200, exe, -1, upper, MEMVIZ_PATH);
    for (c = upper; *c; c++)
        hash = (hash ^ *c) * 16777619u;

    name = wcsrchr(exe, L'\\');
    name = name ? name + 1 : exe;
    dot = wcsrchr(name, L'.');
    if (dot)
        *dot = L'\0';

    /* _wmkdir fails harmlessly if the folder already exists */
    swprintf(path, MEMVIZ_PATH, L"%ls\\CS-MemViz", base);
    _wmkdir(path);
    swprintf(path, MEMVIZ_PATH, L"%ls\\CS-MemViz\\logs", base);
    _wmkdir(path);
    swprintf(path, MEMVIZ_PATH, L"%ls\\CS-MemViz\\logs\\%.80ls-%08x.%ls.csv", base, name, hash, kind);
}

/* Starts an empty log. The first row says which program it belongs to. */
static inline FILE *memviz_open_log(const wchar_t *kind)
{
    wchar_t path[MEMVIZ_PATH], exe[MEMVIZ_PATH] = L"";
    char utf8[3 * MEMVIZ_PATH] = "";
    FILE *log;

    memviz_log_path(path, kind);
    log = _wfopen(path, L"wb");
    if (log == NULL)
        return NULL;

    GetModuleFileNameW(NULL, exe, MEMVIZ_PATH - 1);
    WideCharToMultiByte(65001 /* UTF-8 */, 0, exe, -1, utf8, sizeof(utf8), NULL, NULL);
    fprintf(log, "PROGRAM,%s\n", utf8);
    fflush(log);
    return log;
}

/* Runs before main: deletes the logs of the previous run. Otherwise a program that
 * no longer calls malloc would keep showing the old ones. */
#ifdef __GNUC__
__attribute__((constructor))
#endif
static void memviz_delete_old_logs(void)
{
    wchar_t path[MEMVIZ_PATH];
    memviz_log_path(path, L"nodes");
    _wremove(path);
    memviz_log_path(path, L"ptrs");
    _wremove(path);
}
#if defined(_MSC_VER) && !defined(__GNUC__)
/* Visual Studio has no "constructor": it calls the functions listed in this section */
#pragma section(".CRT$XCU", read)
__declspec(allocate(".CRT$XCU")) static void(__cdecl *memviz_before_main)(void) = memviz_delete_old_logs;
#endif

#else /* the visualizer is for Windows: elsewhere the program runs without a log */
static inline FILE *memviz_open_log(const wchar_t *kind)
{
    (void)kind;
    return NULL;
}
#endif

#ifdef _MSC_VER
#pragma warning(pop)
#endif
#endif /* MEMVIZ_LOG_FILE */
/* ------------------------------------------------------------------------- */

/* One log for the whole program, even if many .c files include this header.
 * It stays open: reopening it on every TRACK_PTR is slow. */
#ifdef _WIN32
__declspec(selectany) FILE *memviz_ptr_log = NULL;
#else
__attribute__((weak)) FILE *memviz_ptr_log = NULL;
#endif

static inline void track_ptr(const char *name, int **ptr_var, size_t size, const char *file, int line)
{
    int *target = *ptr_var; // what ptr_var holds
    FILE *log;

    if (memviz_ptr_log == NULL)
        memviz_ptr_log = memviz_open_log(L"ptrs");
    log = memviz_ptr_log;
    if (log == NULL)
        return;

    if (target != NULL)
    {
        fprintf(log, "PTR,%s,%p,%p,%d,%zu,%s,%d\n", name, (void *)ptr_var, (void *)target, *target, size, file, line); // SOS: 2 takes (void *)ptr_var, the address of the pointer variable.3 takes (void *)target, the address it points to .4 takes *target, the value there.
    }
    else
    {
        fprintf(log, "PTR,%s,%p,NULL,-,%zu,%s,%d\n", name, (void *)ptr_var, size, file, line);
    }

    fflush(log); // so that nothing is lost if the program crashes later
}

// These macros intercept the student's code and inject __FILE__ and __LINE__
#define TRACK_PTR(p) track_ptr(#p, &(p), sizeof(*(p)), __FILE__, __LINE__)

#endif /* TRACKER1st_H */
