#ifndef TRACKER2nd_H
#define TRACKER2nd_H

/*
 * CS-MemViz, 2nd year tracker (linked lists, binary trees, ...).
 *
 * Include this as the LAST include of every .c file that uses malloc/free.
 * It keeps a table of the blocks that are currently allocated and saves their
 * contents to a log. The visualizer finds the real pointers (next, left,
 * right, ...) by looking for addresses of other blocks inside those contents.
 *
 * The log is rewritten on every malloc/free, when the program exits and when it
 * crashes. To save it at any other moment, call MEMVIZ_SNAPSHOT();
 *
 * New memory is filled with 0xCD bytes, so a pointer you forgot to set shows up
 * as "not set" instead of random garbage.
 */

#include <inttypes.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#include <malloc.h> /* declares malloc/free again, so it must come before the macros below */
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

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996) /* _fileno / _chsize warnings */
#endif

#define MEMVIZ_FILL 0xCD
#define MEMVIZ_MAX_BYTES 1024 /* bytes saved per block */
#define MEMVIZ_LIVE_LIMIT 512 /* above this many blocks, save less often */

typedef struct
{
    void *ptr;
    size_t size;
    const char *expr; /* the text inside malloc(...), e.g. "sizeof(Node)" */
    const char *file;
    int line;
    unsigned long id; /* 1 = first malloc of the program */
} memviz_block;

typedef struct
{
    memviz_block *blocks;
    size_t count, capacity;
    unsigned long allocs, frees, events;
    const char *state; /* NULL until the first event */
    FILE *log;         /* stays open: reopening it on every malloc is slow */
    long rows;         /* where the rows start in the log, after PROGRAM */
} memviz_table;

/* One table for the whole program, even if many .c files include this header. */
#ifdef _WIN32
__declspec(selectany) memviz_table memviz = {NULL, 0, 0, 0, 0, 0, NULL, NULL, 0};
#else
__attribute__((weak)) memviz_table memviz = {NULL, 0, 0, 0, 0, 0, NULL, NULL, 0};
#endif

static inline void memviz_save(void)
{
    static int warned = 0;
    static char hex[2 * MEMVIZ_MAX_BYTES + 1];
    size_t i, b;
    const char *c;
    FILE *log;

    if (memviz.log == NULL)
    {
        memviz.log = memviz_open_log(L"nodes");
        if (memviz.log != NULL)
            memviz.rows = ftell(memviz.log);
    }
    log = memviz.log;
    if (log == NULL)
    {
        if (!warned)
            fprintf(stderr, "[CS-MemViz] cannot write the log\n");
        warned = 1;
        return;
    }

    fseek(log, memviz.rows, SEEK_SET);

    /* RUN,state,mallocs,frees,pointer size */
    fprintf(log, "RUN,%s,%lu,%lu,%d\n", memviz.state, memviz.allocs, memviz.frees, (int)sizeof(void *));

    /* BLOCK,id,address,size,line,contents in hex,malloc argument,file */
    for (i = 0; i < memviz.count; i++)
    {
        const memviz_block *k = &memviz.blocks[i];
        const unsigned char *bytes = (const unsigned char *)k->ptr;
        size_t n = k->size < MEMVIZ_MAX_BYTES ? k->size : MEMVIZ_MAX_BYTES;

        for (b = 0; b < n; b++)
        {
            hex[2 * b] = "0123456789abcdef"[bytes[b] >> 4];
            hex[2 * b + 1] = "0123456789abcdef"[bytes[b] & 15];
        }
        hex[2 * n] = '\0';
        fprintf(log, "BLOCK,%lu,%" PRIxPTR ",%lu,%d,%s,", k->id, (uintptr_t)k->ptr, (unsigned long)k->size, k->line, hex);
        for (c = k->expr; *c; c++)
            fputc((*c == ',' || *c == '\n') ? ' ' : *c, log);
        fprintf(log, ",%s\n", k->file);
    }

    /* the previous save may have been longer: cut off what is left of it */
    fflush(log);
#ifdef _WIN32
    _chsize(_fileno(log), ftell(log));
#endif
}

static inline void memviz_on_exit(void)
{
    memviz.state = "exited";
    memviz_save();
}

static inline void memviz_on_crash(int sig)
{
    signal(sig, SIG_DFL); /* returning repeats the crash, this time for real */
    memviz.state = "crashed";
    memviz_save();
}

static inline void memviz_event(void)
{
    memviz.events++;
    if (memviz.count <= MEMVIZ_LIVE_LIMIT || memviz.events % MEMVIZ_LIVE_LIMIT == 0)
        memviz_save();
}

static inline void memviz_start(void)
{
    if (memviz.state != NULL)
        return;
    memviz.state = "running";
    atexit(memviz_on_exit);
    signal(SIGSEGV, memviz_on_crash);
    signal(SIGABRT, memviz_on_crash);
}

static inline void memviz_add(void *ptr, size_t size, const char *expr, const char *file, int line)
{
    memviz_block *k;

    if (memviz.count == memviz.capacity)
    {
        size_t bigger = memviz.capacity ? memviz.capacity * 2 : 64;
        memviz_block *grown = (memviz_block *)realloc(memviz.blocks, bigger * sizeof(memviz_block));
        if (grown == NULL)
            return; /* this block is not shown, the program keeps working */
        memviz.blocks = grown;
        memviz.capacity = bigger;
    }

    k = &memviz.blocks[memviz.count++];
    k->ptr = ptr;
    k->size = size;
    k->expr = expr;
    k->file = file;
    k->line = line;
    k->id = ++memviz.allocs;
}

/* Position of ptr in the table, or memviz.count if it is not there. */
static inline size_t memviz_find(const void *ptr)
{
    size_t i = 0;
    while (i < memviz.count && memviz.blocks[i].ptr != ptr)
        i++;
    return i;
}

static inline void *memviz_malloc(size_t size, const char *expr, const char *file, int line)
{
    void *ptr = malloc(size);
    if (ptr == NULL)
        return NULL;
    memset(ptr, MEMVIZ_FILL, size);

    memviz_start();
    memviz_add(ptr, size, expr, file, line);
    memviz_event();
    return ptr;
}

static inline void *memviz_calloc(size_t n, size_t each, const char *expr, const char *file, int line)
{
    void *ptr = calloc(n, each);
    if (ptr == NULL)
        return NULL;

    memviz_start();
    memviz_add(ptr, n * each, expr, file, line);
    memviz_event();
    return ptr;
}

static inline void memviz_free(void *ptr)
{
    size_t i;

    if (ptr != NULL)
    {
        memviz_start();
        i = memviz_find(ptr);
        if (i < memviz.count) /* not found: e.g. memory from strdup */
        {
            memmove(&memviz.blocks[i], &memviz.blocks[i + 1], (memviz.count - i - 1) * sizeof(memviz_block));
            memviz.count--;
            memviz.frees++;
            memviz_event();
        }
    }
    free(ptr);
}

static inline void *memviz_realloc(void *old, size_t size, const char *expr, const char *file, int line)
{
    size_t i;
    void *ptr;

    if (old == NULL)
        return memviz_malloc(size, expr, file, line);
    if (size == 0)
    {
        memviz_free(old);
        return NULL;
    }

    i = memviz_find(old);
    ptr = realloc(old, size);
    if (ptr == NULL)
        return NULL;

    if (i < memviz.count)
    {
        memviz_block *k = &memviz.blocks[i];
        if (size > k->size)
            memset((char *)ptr + k->size, MEMVIZ_FILL, size - k->size);
        k->ptr = ptr;
        k->size = size;
        k->expr = expr;
        k->file = file;
        k->line = line;
        memviz_event();
    }
    return ptr;
}

static inline void memviz_snapshot(void)
{
    memviz_start();
    memviz_save();
}

#ifdef _MSC_VER
#pragma warning(pop)
#endif

/* From here on, the student's calls go through the tracker. */
#define malloc(...) memviz_malloc((__VA_ARGS__), #__VA_ARGS__, __FILE__, __LINE__)
#define calloc(n, ...) memviz_calloc((n), (__VA_ARGS__), #__VA_ARGS__, __FILE__, __LINE__)
#define realloc(ptr, ...) memviz_realloc((ptr), (__VA_ARGS__), #__VA_ARGS__, __FILE__, __LINE__)
#define free(ptr) memviz_free(ptr)
#define MEMVIZ_SNAPSHOT() memviz_snapshot()

#endif
