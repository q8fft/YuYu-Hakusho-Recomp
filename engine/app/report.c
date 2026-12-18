/* report.c - report.h. A thread of its own waits for both cases: one that has crashed may have no stack left to write with, and one that does not
 * come back cannot say so. The one that crashed may hold the heap's lock or a file's: nothing here asks for memory or prints through a FILE, the file is
 * opened by the system's own call, and nobody waits for the report for ever. Holds no game data. */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <winternl.h>
#include <io.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "eng_rt.h"
#include "game.h"
#include "game_mem.h"
#include "game_state.h"
#include "options.h"
#include "pack.h"
#include "report.h"

enum { PADS = 600, LONG_MS = 2000, LOOK_MS = 250, DEEP = 40, PATH = 33000, WAIT_MS = 5000 };
static wchar_t folder[PATH];                               /* as the system's own calls name it; "": none */
static char program[100], file_name[60];
static struct { uint32_t at; u16 pad[2]; } pads[PADS];     /* what the last steps were given, each with the number --input knows it by */
static uint32_t pads_n;                                    /* remembered so far */
static volatile LONG64 since;                              /* when the step that runs began; 0: none runs */
static HANDLE ask, usable, written, game_thread;
static DWORD watcher_id, crashed_id;
static EXCEPTION_POINTERS *crash;
static const char *crash_text;
static char text[48000];
static size_t len;
void (*report_crashed)(void);
const char *(*report_name)(const void *at, size_t *off);
const char *report_file(void) { return file_name; }

static void put(const char *f, ...) {
  va_list v;
  va_start(v, f);
  const int n = vsnprintf(text + len, sizeof text - len, f, v);
  va_end(v);
  if (n > 0) len = len + (size_t)n < sizeof text ? len + (size_t)n : sizeof text - 1;
}
/* what was put together so far: to the log, which is open already, and to the report's file */
static HANDLE file;
static void out(void) {
  const int e = _fileno(stderr);
  DWORD done;
  for (size_t at = 0; e >= 0 && at < len;) { const int n = _write(e, text + at, (unsigned)(len - at)); if (n <= 0) break; at += (size_t)n; }
  if (*folder && !file) {
    static wchar_t p[PATH + 80];
    SYSTEMTIME t;
    UNICODE_STRING s = {.Buffer = p};
    OBJECT_ATTRIBUTES o;
    IO_STATUS_BLOCK b;
    size_t n = wcslen(folder);
    GetLocalTime(&t);
    snprintf(file_name, sizeof file_name, "report-%04d%02d%02d-%02d%02d%02d.txt", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    memcpy(p, folder, n * sizeof *p);
    for (const char *c = file_name; *c; c++) p[n++] = (wchar_t)*c;
    s.Length = s.MaximumLength = (USHORT)(n * sizeof *p);
    InitializeObjectAttributes(&o, &s, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (n * sizeof *p > 65000 || NtCreateFile(&file, FILE_GENERIC_WRITE, &o, &b, NULL, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, FILE_OVERWRITE_IF, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0) < 0) {
      file = NULL;
      file_name[0] = 0;
    }
  }
  for (const char *l = text, *n; file && l < text + len; l = n + 1) {
    if (!(n = memchr(l, '\n', (size_t)(text + len - l)))) n = text + len;
    WriteFile(file, l, (DWORD)(n - l), &done, NULL);
    WriteFile(file, "\r\n", 2, &done, NULL);
  }
  len = 0;
}
static void finish(void) { out(); if (file) CloseHandle(file); file = NULL; }
static void place(const char *how, DWORD64 at) {           /* module and offset: the same on every computer */
  static wchar_t w[PATH];
  static char p[300];
  void *m = NULL;
  size_t off = 0;
  const char *name = report_name ? report_name((const void *)(uintptr_t)at, &off) : NULL;
  if (name) { put("  %s%s + %zX\n", how, name, off); return; }
  RtlPcToFileHeader((void *)(uintptr_t)at, &m);
  if (!m) { put("  %sno module\n", how); return; }
  w[0] = 0;
  GetModuleFileNameW(m, w, PATH);
  const wchar_t *b = wcsrchr(w, L'\\');
  if (!WideCharToMultiByte(CP_UTF8, 0, b ? b + 1 : w, -1, p, sizeof p, NULL, NULL)) *p = 0;
  put("  %s%s + %llX\n", how, p, (unsigned long long)(at - (DWORD64)(uintptr_t)m));
}
static int readable(DWORD64 at) {                          /* some way on from there */
  MEMORY_BASIC_INFORMATION i;
  return VirtualQuery((void *)(uintptr_t)at, &i, sizeof i) && i.State == MEM_COMMIT && !(i.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && (DWORD64)(uintptr_t)i.BaseAddress + i.RegionSize - at >= 64;
}
static void stack(CONTEXT c) {                             /* of a thread that stands still */
  for (int k = 0; k < DEEP && c.Rip; k++) {
    DWORD64 base, frame;
    void *data;
    place(k ? "from " : "in   ", c.Rip);
    if (!readable(c.Rsp)) return;
    PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &base, NULL);
    const DWORD64 was = c.Rsp;
    if (f) RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &data, &frame, NULL);
    else { c.Rip = *(const DWORD64 *)(uintptr_t)c.Rsp; c.Rsp += 8; }
    if (c.Rsp <= was) return;
  }
}
static void situation(void) {
  put("program: %s, game's logic %016llx\n", program, (unsigned long long)game_logic_id());
  len += opt_text(text + len, sizeof text - len, 0);
  put("packs:");
  for (int i = 0; i < packs_count(); i++) put(" %s", packs_at(i)->id);
  put("\ngame: tick %u, seed %u, screen %d.%d.%d\n", (unsigned)game_ticks(), (unsigned)game_seed(), W(0), W(2), W(4));
  if (!pads_n) return;
  put("pads of the last %u steps, as --input takes them:\n", (unsigned)(pads_n < PADS ? pads_n : PADS));
  const uint32_t first = pads_n > PADS ? pads_n - PADS : 0;
  for (uint32_t t = first; t < pads_n; t++)
    if (t == first || memcmp(pads[t % PADS].pad, pads[(t - 1) % PADS].pad, sizeof pads->pad)) put("%u %04X %04X\n", (unsigned)pads[t % PADS].at, pads[t % PADS].pad[0], pads[t % PADS].pad[1]);
}

static void long_step(void) {
  DWORD64 at[5];
  int n = 0;
  for (int k = 0; k < 5; k++) {
    CONTEXT c = {.ContextFlags = CONTEXT_CONTROL};
    if (SuspendThread(game_thread) == (DWORD)-1) break;    /* nothing is called while it stands: it may hold a lock */
    const BOOL ok = GetThreadContext(game_thread, &c);
    ResumeThread(game_thread);
    if (ok) at[n++] = c.Rip;
    Sleep(20);
  }
  put("yyh: a step of the game takes longer than %d seconds; it is left to go on\nwhere it is, looked at %d times:\n", LONG_MS / 1000, n);
  for (int k = 0; k < n; k++) place("in   ", at[k]);
  situation();
  finish();
  file_name[0] = 0;                                        /* not the report of what ends the program later */
}
static DWORD WINAPI watch(void *p) {
  (void)p;
  LONG64 told = 0;
  for (;;) {
    if (WaitForSingleObject(ask, LOOK_MS) == WAIT_OBJECT_0) {
      put("yyh: the program has crashed: %s\n", crash_text);
      if (crash) {
        const EXCEPTION_RECORD *e = crash->ExceptionRecord;
        put("code %08lX", (unsigned long)e->ExceptionCode);
        if (e->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && e->NumberParameters > 1) put(", %s %llX", e->ExceptionInformation[0] ? "writing" : "reading", (unsigned long long)e->ExceptionInformation[1]);
        put(" on the %s thread\n", crashed_id == GetThreadId(game_thread) ? "game's" : "other");
      }
      situation();
      out();
      if (crash) stack(*crash->ContextRecord);             /* last: a damaged one may end this thread too */
      finish();
      if (HeapLock(GetProcessHeap())) HeapUnlock(GetProcessHeap());   /* who shows a window needs memory: if this does not come back, there is none */
      SetEvent(usable);
      if (report_crashed) report_crashed();
      SetEvent(written);
      return 0;
    }
    const LONG64 s = since;
    if (s && s != told && (LONG64)GetTickCount64() - s > LONG_MS) { told = s; long_step(); }
  }
}
static void handed_over(void) {                            /* the report, and a window as long as somebody reads it; but never for ever */
  SetEvent(ask);
  if (WaitForSingleObject(usable, WAIT_MS) == WAIT_OBJECT_0) WaitForSingleObject(written, INFINITE);
}
static volatile LONG once;
static LONG WINAPI on_crash(EXCEPTION_POINTERS *e) {       /* hardly any stack may be left here */
  if (GetCurrentThreadId() == watcher_id) return EXCEPTION_EXECUTE_HANDLER;
  if (!InterlockedExchange(&once, 1)) {
    crash = e;
    crash_text = e->ExceptionRecord->ExceptionCode == EXCEPTION_STACK_OVERFLOW ? "its stack is full" : e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION ? "memory that is not its own" : "a fault";
    crashed_id = GetCurrentThreadId();
  }
  handed_over();
  return EXCEPTION_EXECUTE_HANDLER;
}
static void on_abort(int sig) {
  (void)sig;
  if (GetCurrentThreadId() == watcher_id) return;
  if (!InterlockedExchange(&once, 1)) crash_text = "it ended itself (abort)";
  handed_over();
}
void report_open(const char *to, const char *what) {
  if (ask) return;                                         /* the first one counts */
  if (to) {
    const int unc = to[0] == '\\' && to[1] == '\\', n = unc ? 7 : 4;
    memcpy(folder, unc ? L"\\??\\UNC" : L"\\??\\", (size_t)n * sizeof *folder);
    const int m = MultiByteToWideChar(CP_UTF8, 0, to + unc, -1, folder + n, PATH - n - 1);
    if (m) wcscpy(folder + n + m - 1, L"\\"); else folder[0] = 0;
    for (wchar_t *c = folder; *c; c++) if (*c == '/') *c = '\\';
  }
  snprintf(program, sizeof program, "%s", what);
  setvbuf(stderr, NULL, _IONBF, 0);                        /* what was said before a crash is worth most */
  ask = CreateEventW(NULL, FALSE, FALSE, NULL);
  usable = CreateEventW(NULL, TRUE, FALSE, NULL);
  written = CreateEventW(NULL, TRUE, FALSE, NULL);
  DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &game_thread, 0, FALSE, DUPLICATE_SAME_ACCESS);
  HANDLE t = ask && usable && written ? CreateThread(NULL, 0, watch, NULL, 0, &watcher_id) : NULL;
  if (!t) return;
  CloseHandle(t);
  SetUnhandledExceptionFilter(on_crash);
  signal(SIGABRT, on_abort);
}
void report_write(const char *what) { put("yyh: the game stopped: %s\n", what); situation(); finish(); }

void report_step_begin(uint32_t at) {
  pads[pads_n % PADS].at = at;
  memcpy(pads[pads_n++ % PADS].pad, eng_input.pad, sizeof pads->pad);
  since = (LONG64)GetTickCount64();
}
void report_step_end(void) {
  const LONG64 ms = (LONG64)GetTickCount64() - since;
  since = 0;
  if (ms > LONG_MS) fprintf(stderr, "yyh: that step has ended, after %.1f seconds\n", (double)ms / 1000);
}
