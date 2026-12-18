/* yyh_open.c - the program as it is given away: it holds nothing of the game. At the first start it asks for the player's
 * own cartridge file, checks it, keeps a copy in the folder "game" and has the game's logic made from it on this computer
 * (folder "make": tools/lift816/native.py writes it as C, clang compiles it) into game/logic-BUILD. Every start takes it
 * from there (logic_load.c). Started under a name beginning with "Studio" it opens the studio.
 *
 *   --prepare FILE    the first start without a window: 0 ready, 3 not the game's file, 4 not made
 * With other words (--scale 4 in a shortcut) it starts the same way, in its own folder; only when they or yyh.cfg name a cartridge file is it
 * the tool of the development build, in the caller's folder: yyh_app.h. Holds no game data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include "eng_rom.h"
#include "game.h"
#include "options.h"
#include "report.h"
#include "yyh_app.h"
#include "build.h"                      /* YYH_VERSION, YYH_BUILD, YYH_FLAGS: tools/release/package.py */

#define NAME L"Yu Yu Hakusho"
#define CARTRIDGE "game/cartridge.sfc"
#define LOGIC "game/logic-" YYH_BUILD
#define WIDE2(s) L##s
#define WIDE(s) WIDE2(s)
#define WLOGIC L"game\\logic-" WIDE(YYH_BUILD)
enum { PATH_MOST = 32768 };             /* what the system allows; every path here is made once */

static int there(const wchar_t *p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }
static const wchar_t *say(const wchar_t *ar, const wchar_t *en) { return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ARABIC ? ar : en; }
static UINT rtl(void) { return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ARABIC ? MB_RTLREADING | MB_RIGHT : 0; }
static int box(const wchar_t *text, UINT kind) { return MessageBoxW(NULL, text, NAME, kind | rtl() | MB_SETFOREGROUND); }
static void utf8(const wchar_t *w, char *out, int n) { if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, NULL, NULL)) out[0] = 0; }

/* ---- the cartridge ---------------------------------------------------------------------------------------------------- */
static char trouble[400];
static int take(const char *path) {     /* 0 taken, 3 not the game, 5 the folder cannot be written to */
  EngRomInfo info;
  if (eng_rom_open(path, &info, trouble, sizeof trouble) != ENG_ROM_OK) return 3;
  uint32_t n = 0;
  const uint8_t *b = eng_rom_image(&n);
  CreateDirectoryW(L"game", NULL);
  FILE *f = fopen(CARTRIDGE, "wb");
  int ok = f && fwrite(b, 1, n, f) == n;
  if (f) ok = !fclose(f) && ok;
  eng_rom_close();
  if (!ok) { DeleteFileA(CARTRIDGE); return 5; }
  return 0;
}
static int has_cartridge(void) {
  EngRomInfo info;
  const int ok = eng_rom_open(CARTRIDGE, &info, trouble, sizeof trouble) == ENG_ROM_OK;
  eng_rom_close();
  return ok;
}
static int choose(void) {
  const wchar_t *text = say(L"أهلًا بك!\n\nاختر ملف لعبتك الأصلية (smc أو sfc):\nYuu Yuu Hakusho, Super Famicom, 1993\n\nتختاره مرة واحدة فقط، ولا يغادر جهازك.",
                            L"Welcome!\n\nChoose your own copy of the original game (.smc or .sfc):\nYuu Yuu Hakusho, Super Famicom, 1993\n\nYou do this once. It never leaves this computer.");
  for (;;) {
    static wchar_t path[PATH_MOST];
    static char u[PATH_MOST * 3];
    path[0] = 0;
    OPENFILENAMEW o = {.lStructSize = sizeof o};
    if (box(text, MB_OKCANCEL | MB_ICONINFORMATION) != IDOK) return 0;
    o.lpstrFilter = L"Super Famicom (*.smc, *.sfc)\0*.smc;*.sfc\0*.*\0*.*\0";
    o.lpstrFile = path;
    o.nMaxFile = PATH_MOST;
    o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&o)) return 0;
    utf8(path, u, sizeof u);
    const int rc = take(u);
    if (!rc) return 1;
    text = rc == 5 ? say(L"لا يمكن الكتابة في مجلد اللعبة. انقله إلى مكان آخر، مثل سطح المكتب، ثم اختر الملف مرة أخرى.", L"This folder cannot be written to. Move it, for example to the desktop, and choose the file again.")
                   : say(L"هذا الملف ليس اللعبة المطلوبة، أو ليس نسختها اليابانية الأصلية دون تعديل. اختر ملفًا آخر.", L"This file is not the game, or not its unmodified Japanese original. Choose another one.");
  }
}

/* ---- making the logic -------------------------------------------------------------------------------------------------- */
static HANDLE job;
static volatile LONG step_now, step_all = 1, stop_making, made = -1;

static HANDLE start_child(const wchar_t *line) {
  wchar_t text[2400];
  STARTUPINFOW si = {.cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES};
  PROCESS_INFORMATION pi;
  SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
  HANDLE log = CreateFileW(WLOGIC L"\\log.txt", FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_ALWAYS, 0, NULL);
  si.hStdOutput = si.hStdError = log;
  _snwprintf(text, 2400, L"%ls", line);
  text[2399] = 0;
  /* its whole name when that is longer than 260: CreateProcess finds it by no other */
  static wchar_t exe[PATH_MOST];
  wchar_t name[200];
  _snwprintf(name, 200, L"%.*ls", (int)wcscspn(line, L" "), line);
  wcscpy(exe, L"\\\\?\\");
  const DWORD n = GetFullPathNameW(name, PATH_MOST - 4, exe + 4, NULL);
  const BOOL ok = CreateProcessW(n >= MAX_PATH && n < PATH_MOST - 4 && exe[5] == ':' ? exe : NULL, text, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS, NULL, NULL, &si, &pi);
  if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
  if (!ok) return NULL;
  AssignProcessToJobObject(job, pi.hProcess);               /* whatever happens to this program, they end with it */
  ResumeThread(pi.hThread);
  CloseHandle(pi.hThread);
  return pi.hProcess;
}
static int ended(HANDLE h) {                                /* 1 well, 0 not */
  DWORD code = 1;
  if (!h) return 0;
  while (WaitForSingleObject(h, 200) == WAIT_TIMEOUT) if (stop_making) { TerminateProcess(h, 1); }
  GetExitCodeProcess(h, &code);
  CloseHandle(h);
  return code == 0;
}
static int make(void) {                                     /* each piece is kept: it goes on where it was left */
  wchar_t (*files)[MAX_PATH] = NULL, line[2400];
  int n = 0, room = 0, ok = 1;
  CreateDirectoryW(L"game", NULL);
  CreateDirectoryW(WLOGIC, NULL);
  if (!there(WLOGIC L"\\c\\all")) {
    CreateDirectoryW(WLOGIC L"\\c", NULL);
    ok = ended(start_child(L"make\\python\\python.exe -I -B make\\tools\\lift816\\native.py build --rom game/cartridge.sfc --out-dir " WLOGIC L"\\c"));
    if (!ok) return 0;
    fclose(_wfopen(WLOGIC L"\\c\\all", L"wb"));
  }
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW(WLOGIC L"\\c\\*.c", &fd);
  if (h == INVALID_HANDLE_VALUE) return 0;
  do {
    if (n == room) { void *q = realloc(files, (size_t)(room = 2 * room + 16) * sizeof *files); if (!q) { ok = 0; break; } files = q; }
    wcscpy(files[n++], fd.cFileName);
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  step_all = n + 3;
  step_now = 3;
  SYSTEM_INFO si;
  GetSystemInfo(&si);
  const int most = si.dwNumberOfProcessors < 2 ? 1 : si.dwNumberOfProcessors > 8 ? 8 : (int)si.dwNumberOfProcessors;
  HANDLE run[8];
  int which[8], running = 0, next = 0;
  while (ok && (next < n || running)) {
    while (running < most && next < n) {
      wchar_t part[MAX_PATH + 80];
      _snwprintf(part, MAX_PATH + 80, WLOGIC L"\\%ls.o", files[next]);
      if (there(part)) { next++; InterlockedIncrement(&step_now); continue; }
      _snwprintf(line, 2400, L"make\\clang.exe " WIDE(YYH_FLAGS) L" -Imake -I" WLOGIC L"\\c -c " WLOGIC L"\\c\\%ls -o %ls.part", files[next], part);
      which[running] = next++;
      run[running] = start_child(line);
      if (!run[running]) { ok = 0; break; }
      running++;
    }
    if (!running) break;
    const DWORD d = WaitForMultipleObjects((DWORD)running, run, FALSE, INFINITE) - WAIT_OBJECT_0;
    if (d >= (DWORD)running) { ok = 0; break; }
    wchar_t a[MAX_PATH + 90], b[MAX_PATH + 80];
    _snwprintf(b, MAX_PATH + 80, WLOGIC L"\\%ls.o", files[which[d]]);
    _snwprintf(a, MAX_PATH + 90, L"%ls.part", b);
    ok = ended(run[d]) && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING);
    InterlockedIncrement(&step_now);
    running--;
    run[d] = run[running];
    which[d] = which[running];
  }
  while (running) { TerminateProcess(run[--running], 1); CloseHandle(run[running]); }
  FILE *f = ok ? _wfopen(WLOGIC L"\\done", L"wb") : NULL;
  ok = f && fprintf(f, "%016llx", (unsigned long long)logic_sum(LOGIC)) > 0;
  if (f && fclose(f)) ok = 0;
  for (int k = 0; ok && k < n; k++) { _snwprintf(line, 2400, WLOGIC L"\\c\\%ls", files[k]); DeleteFileW(line); }
  free(files);
  if (!ok) return 0;
  DeleteFileW(WLOGIC L"\\c\\game_code.h");
  DeleteFileW(WLOGIC L"\\c\\all");
  RemoveDirectoryW(WLOGIC L"\\c");
  return 1;
}
static DWORD WINAPI make_thread(void *p) { (void)p; InterlockedExchange(&made, make()); return 0; }

static LRESULT CALLBACK window(HWND w, UINT m, WPARAM a, LPARAM b) {
  if (m == WM_CLOSE) { stop_making = 1; return 0; }
  return DefWindowProcW(w, m, a, b);
}
static HWND open_window(const wchar_t *text, int height) {
  static int known;
  WNDCLASSW c = {.lpfnWndProc = window, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"yyh_window", .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1)};
  c.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
  c.hIcon = LoadIconW(GetModuleHandleW(NULL), L"APP");
  if (!known) RegisterClassW(&c);
  known = 1;
  const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, ex = rtl() ? WS_EX_LAYOUTRTL : 0;
  RECT r = {0, 0, 460, height};
  AdjustWindowRectEx(&r, style, FALSE, ex);
  const int ww = r.right - r.left, wh = r.bottom - r.top;
  HWND w = CreateWindowExW(ex, L"yyh_window", NAME, style, (GetSystemMetrics(SM_CXSCREEN) - ww) / 2, (GetSystemMetrics(SM_CYSCREEN) - wh) / 2, ww, wh, NULL, NULL, c.hInstance, NULL);
  HWND t = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE, 20, 16, 420, 64, w, NULL, c.hInstance, NULL);
  static HFONT font;
  if (!font) font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
  SendMessageW(t, WM_SETFONT, (WPARAM)font, TRUE);
  return w;
}
static int prepare(int show) {          /* 1 ready */
  if (there(WLOGIC L"\\done")) return 1;
  made = -1;
  step_now = stop_making = 0;
  HANDLE one = CreateMutexW(NULL, TRUE, NAME L" makes " WIDE(YYH_BUILD));
  if (GetLastError() == ERROR_ALREADY_EXISTS) {              /* the other window is at it */
    WaitForSingleObject(one, INFINITE);
    if (there(WLOGIC L"\\done")) { CloseHandle(one); return 1; }
  }
  job = CreateJobObjectW(NULL, NULL);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim;
  memset(&lim, 0, sizeof lim);
  lim.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  SetInformationJobObject(job, JobObjectExtendedLimitInformation, &lim, sizeof lim);
  if (!show) made = make();
  else {
    InitCommonControls();
    HWND w = open_window(say(L"تُجهَّز اللعبة من نسختك على هذا الجهاز.\nيحدث هذا مرة واحدة، ويأخذ نحو دقيقة.", L"The game is being made ready from your copy, on this computer.\nThis happens once and takes about a minute."), 130);
    HWND bar = CreateWindowExW(0, PROGRESS_CLASSW, NULL, WS_CHILD | WS_VISIBLE, 20, 88, 420, 20, w, NULL, GetModuleHandleW(NULL), NULL);
    SendMessageW(bar, PBM_SETRANGE32, 0, 1000);
    ShowWindow(w, SW_SHOWNORMAL);
    HANDLE th = CreateThread(NULL, 0, make_thread, NULL, 0, NULL);
    const DWORD t0 = GetTickCount();
    while (made < 0) {
      MSG m;
      while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
      const DWORD t = GetTickCount() - t0;
      const int first = (int)(t * 330 / 40000);             /* the first part does not say how far it is */
      SendMessageW(bar, PBM_SETPOS, (WPARAM)(step_now ? 330 + 670 * (step_now - 3) / (step_all - 3) : first > 320 ? 320 : first), 0);
      Sleep(40);
    }
    WaitForSingleObject(th, 2000);
    DestroyWindow(w);
  }
  CloseHandle(job);
  ReleaseMutex(one);
  CloseHandle(one);
  if (made < 1 && show && !stop_making)
    box(say(L"لم يكتمل تجهيز اللعبة. تأكد أن في القرص مساحة (نحو 100 ميغابايت) وأن برنامج الحماية لا يمنع الملفين make\\clang.exe و make\\python\\python.exe، ثم شغّلها مرة أخرى. التفاصيل في game\\logic-" WIDE(YYH_BUILD) L"\\log.txt",
            L"The game could not be made ready. Check that the disk has room (about 100 MB) and that no protection program stops make\\clang.exe or make\\python\\python.exe, then start again. Details: game\\logic-" WIDE(YYH_BUILD) L"\\log.txt"), MB_ICONERROR);
  return made == 1;
}

/* ---- the studio's window: where it is, and how it is closed ------------------------------------------------------------ */
static DWORD WINAPI studio_window(void *p) {
  wchar_t text[400];
  _snwprintf(text, 400, say(L"الاستوديو مفتوح في متصفحك:\n%hs\nأغلق هذه النافذة عندما تنتهي. عملك محفوظ دائمًا.", L"The studio is open in your browser:\n%hs\nClose this window when you are done. Your work is always saved."), (const char *)p);
  HWND w = open_window(text, 96);
  ShowWindow(w, SW_SHOWMINNOACTIVE);
  stop_making = 0;
  while (!stop_making) {
    MSG m;
    if (GetMessageW(&m, NULL, 0, 0) <= 0) break;
    TranslateMessage(&m);
    DispatchMessageW(&m);
  }
  ExitProcess(0);
}
static void studio_open(const char *url) { static char u[80]; snprintf(u, sizeof u, "%s", url); CloseHandle(CreateThread(NULL, 0, studio_window, u, 0, NULL)); }

static uint64_t whole(const wchar_t *dir) {                 /* what the pieces added up to when they were made */
  static wchar_t p[PATH_MOST];
  unsigned long long v = 0;
  _snwprintf(p, PATH_MOST, L"%ls\\done", dir);
  FILE *f = _wfopen(p, L"rb");
  if (f) { if (fscanf(f, "%llx", &v) != 1) v = 0; fclose(f); }
  return v;
}
static void forget(const wchar_t *dir) {
  static wchar_t p[PATH_MOST];
  WIN32_FIND_DATAW fd;
  _snwprintf(p, PATH_MOST, L"%ls\\done", dir);
  DeleteFileW(p);
  _snwprintf(p, PATH_MOST, L"%ls\\*.o", dir);
  HANDLE h = FindFirstFileW(p, &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  do { _snwprintf(p, PATH_MOST, L"%ls\\%ls", dir, fd.cFileName); DeleteFileW(p); } while (FindNextFileW(h, &fd));
  FindClose(h);
}

/* ---- what is the player's ------------------------------------------------------------------------------------------------ */
/* The zip holds his settings and the example pack only under "defaults", so a newer one unpacked over the folder replaces neither.
 * They are put in their places when nothing is there: yyh.cfg, and the folder packs as a whole (a pack he deleted stays deleted) */
static int copy_all(const wchar_t *from, const wchar_t *to) {
  wchar_t a[1200], b[1200];
  WIN32_FIND_DATAW fd;
  int ok = CreateDirectoryW(to, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
  _snwprintf(a, 1200, L"%ls\\*", from);
  HANDLE h = ok ? FindFirstFileW(a, &fd) : INVALID_HANDLE_VALUE;
  if (h == INVALID_HANDLE_VALUE) return 0;
  do {
    if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
    if (_snwprintf(a, 1200, L"%ls\\%ls", from, fd.cFileName) < 0 || _snwprintf(b, 1200, L"%ls\\%ls", to, fd.cFileName) < 0) { ok = 0; break; }
    ok = fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? copy_all(a, b) : CopyFileW(a, b, FALSE);
  } while (ok && FindNextFileW(h, &fd));
  FindClose(h);
  return ok;
}
static void first_copies(const wchar_t *dir) {
  static wchar_t from[PATH_MOST], to[PATH_MOST], part[PATH_MOST];
#define AT(p, what) _snwprintf(p, PATH_MOST, L"%ls\\" what, dir)
  AT(from, L"defaults\\yyh.cfg"); AT(to, L"yyh.cfg");
  if (there(from)) CopyFileW(from, to, TRUE);              /* TRUE: not over one that is there */
  AT(from, L"defaults\\packs"); AT(to, L"packs"); AT(part, L"packs.new");
  if (there(from) && !there(to) && copy_all(from, part)) MoveFileW(part, to);   /* whole or not at all */
#undef AT
}

/* ---- the log ----------------------------------------------------------------------------------------------------------------- */
/* game/last.log and the four before it, last-2.log to last-5.log. The log of a program that still runs cannot be moved: the next free name then */
static const wchar_t *log_open(const wchar_t *dir) {
  static wchar_t p[PATH_MOST], q[PATH_MOST];
  static const wchar_t *const NAMES[] = {L"last.log", L"last-2.log", L"last-3.log", L"last-4.log", L"last-5.log"};
  _snwprintf(p, PATH_MOST, L"%ls\\game", dir);
  CreateDirectoryW(p, NULL);
  _snwprintf(p, PATH_MOST, L"%ls\\game\\%ls", dir, NAMES[4]);
  DeleteFileW(p);
  for (int k = 3; k >= 0; k--) {
    _snwprintf(p, PATH_MOST, L"%ls\\game\\%ls", dir, NAMES[k]);
    _snwprintf(q, PATH_MOST, L"%ls\\game\\%ls", dir, NAMES[k + 1]);
    MoveFileW(p, q);
  }
  for (int k = 0; k < 5; k++) {
    _snwprintf(p, PATH_MOST, L"%ls\\game\\%ls", dir, NAMES[k]);
    if (there(p) || !_wfreopen(p, L"w", stderr)) continue;
    setvbuf(stderr, NULL, _IONBF, 0);
    return NAMES[k];
  }
  return L"";
}
static const wchar_t *log_name = L"";                      /* "": whoever started it reads what it says */
static int shows;                                          /* somebody looks at a window: what ends it is said in one */
static void stopped(int rc, const char *what) {
  wchar_t t[900];
  if (!shows) return;
  _snwprintf(t, 900, say(L"توقفت اللعبة بخطأ (%d).\n%hs\nالتفاصيل في game\\%hs%ls", L"The game stopped with an error (%d).\n%hs\nDetails: game\\%hs%ls"),
             rc, what, report_file(), *report_file() ? L"" : log_name);
  t[899] = 0;
  box(t, MB_ICONERROR);
}
static void crashed(void) { stopped(7, ""); }

static int has(int argc, char **argv, const char *w) { for (int k = 1; k < argc; k++) if (!strcmp(argv[k], w)) return 1; return 0; }

int main(int argc, char **argv) {
  static wchar_t dir[PATH_MOST], full[PATH_MOST], w[PATH_MOST];
  static char u[PATH_MOST * 3], logic[PATH_MOST * 3];
  GetModuleFileNameW(NULL, dir, PATH_MOST);
  wchar_t *name = wcsrchr(dir, L'\\');
  const int studio = !_wcsnicmp(name + 1, L"studio", 6);
  *name = 0;
  if (argc == 3 && !strcmp(argv[1], "--prepare")) {          /* a path given from elsewhere */
    MultiByteToWideChar(CP_UTF8, 0, argv[2], -1, w, PATH_MOST);
    GetFullPathNameW(w, PATH_MOST, full, NULL);
    utf8(full, u, sizeof u);
    SetCurrentDirectoryW(dir);
    const int rc = take(u);
    if (rc) { fprintf(stderr, "yyh: %s\n", trouble); return rc; }
    return prepare(0) ? 0 : 4;
  }
  const int asks = has(argc, argv, "--help") || has(argc, argv, "-h") || has(argc, argv, "--options");
  const int tool = asks || (argc > 1 && yyh_rom_named(argc, argv) != NULL);   /* else it is the player who starts it */
  const int silent = asks || has(argc, argv, "--headless") || has(argc, argv, "--hidden") || has(argc, argv, "--serve");
  if (!GetStdHandle(STD_ERROR_HANDLE)) {
    const int to_file = GetStdHandle(STD_OUTPUT_HANDLE) != NULL;   /* asked first: AttachConsole fills in what is missing, but not the two streams */
    if (tool && AttachConsole(ATTACH_PARENT_PROCESS)) { if (!to_file && !freopen("CONOUT$", "w", stdout)) return 5; if (!freopen("CONOUT$", "w", stderr)) return 5; }
    else if (!asks) { log_name = log_open(dir); shows = !silent; }
  } else shows = !tool && !silent;
  if (asks) return yyh_run(argc, argv, NULL);
  _snwprintf(w, PATH_MOST, L"%ls\\game", dir);
  utf8(w, u, sizeof u);
  report_open(there(w) ? u : NULL, YYH_VERSION ", build " YYH_BUILD);
  report_name = logic_name;
  report_crashed = crashed;
  first_copies(dir);
  if (!tool) {
    SetCurrentDirectoryW(dir);
    if (!has_cartridge() && (silent || !choose())) { fprintf(stderr, "yyh: no copy of the game was chosen yet\n"); return silent ? 2 : 0; }
    if (!prepare(!silent)) return 4;
  }
  _snwprintf(full, PATH_MOST, L"%ls\\" WLOGIC, dir);
  utf8(full, logic, sizeof logic);
  const void *l = logic_load(logic, whole(full));
  if (!l && !tool) {                                         /* a piece is gone or damaged: all are made again */
    forget(full);
    if (!prepare(!silent)) return 4;
    l = logic_load(logic, whole(full));
  }
  if (!l) {
    fprintf(stderr, "yyh: the game's logic was not loaded: %s\n", logic_why());
    if (!tool) forget(full);
    if (shows) box(say(L"تعذر تشغيل اللعبة. شغّلها مرة أخرى وحدها لتُجهَّز من جديد. إن تكرر ذلك ففك الملف المضغوط كاملًا فوق مجلدها؛ إعداداتك وحزمك تبقى كما هي.",
                  L"The game could not be started. Start it again by itself to make it ready anew. If that does not help, unpack the whole zip over its folder again; your settings and packs stay as they are."), MB_ICONERROR);
    return 4;
  }
  game_set_logic(l);
  char **play = calloc((size_t)argc + 4, sizeof *play);
  if (!play) return 4;
  memcpy(play, argv, (size_t)argc * sizeof *play);
  int n = argc;
  if (!tool) {
    play[n++] = "--rom";
    play[n++] = CARTRIDGE;
    if (studio && !has(argc, argv, "--studio")) play[n++] = "--studio";
    studio_opened = studio_open;
  }
  const int rc = yyh_run(n, play, NULL);
  if (rc) stopped(rc, game_fault_text());
  free(play);
  return rc;
}
