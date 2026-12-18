/* files.c - files.h. Holds no game data. */
#include "files.h"

#include <stdlib.h>
#include <string.h>
#include <windows.h>

char *file_path(const char *dir, const char *name) {
  const size_t a = strlen(dir), b = strlen(name);
  char *s = malloc(a + b + 2);
  if (!s) return NULL;
  memcpy(s, dir, a);
  s[a] = '/';
  memcpy(s + a + 1, name, b + 1);
  return s;
}
/* as the system wants it: a long one whole from the drive on, and said to be long. tail: "\\*" for a folder's list */
static wchar_t *wide(const char *path, const wchar_t *tail) {
  enum { SHORT = 240 };                                    /* a folder's own limit is 248 */
  const int n = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
  const size_t t = wcslen(tail);
  wchar_t *w = n > 0 ? malloc(((size_t)n + t) * sizeof *w) : NULL;
  if (!w) return NULL;
  MultiByteToWideChar(CP_UTF8, 0, path, -1, w, n);
  const DWORD all = GetFullPathNameW(w, 0, NULL, NULL);
  if (all >= SHORT && wcsncmp(w, L"\\\\?\\", 4)) {
    wchar_t *f = malloc((all + 8 + t) * sizeof *f), *at = f;
    if (!f) { free(w); return NULL; }
    const int net = (w[0] == '\\' || w[0] == '/') && (w[1] == '\\' || w[1] == '/');
    wcscpy(f, net ? L"\\\\?\\UNC" : L"\\\\?\\");
    at += wcslen(f) - (net ? 1 : 0);
    const wchar_t over = *at;
    GetFullPathNameW(w, all, at, NULL);
    if (net) *at = over;                                   /* \\server\x -> \\?\UNC\server\x: its first \ gives way to the C */
    free(w);
    w = f;
  }
  wcscat(w, tail);
  return w;
}
FILE *file_open(const char *path, const char *mode) {
  wchar_t m[8] = {0}, *w = wide(path, L"");
  for (int i = 0; i < 7 && mode[i]; i++) m[i] = (wchar_t)mode[i];
  FILE *f = w ? _wfopen(w, m) : NULL;
  free(w);
  return f;
}
int file_there(const char *path) {
  wchar_t *w = wide(path, L"");
  const DWORD a = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
  free(w);
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
char *file_read(const char *path, size_t *n) {
  FILE *f = file_open(path, "rb");
  if (!f) return NULL;
  _fseeki64(f, 0, SEEK_END);
  const long long len = _ftelli64(f);
  _fseeki64(f, 0, SEEK_SET);
  char *b = len >= 0 ? malloc((size_t)len + 1) : NULL;
  if (b && len && fread(b, (size_t)len, 1, f) != 1) { free(b); b = NULL; }
  fclose(f);
  if (b) { b[len] = 0; *n = (size_t)len; }
  return b;
}
int files_in(const char *dir, void (*one)(void *to, const char *name), void *to) {
  WIN32_FIND_DATAW d;
  wchar_t *w = wide(dir, L"\\*");
  HANDLE h = w ? FindFirstFileW(w, &d) : INVALID_HANDLE_VALUE;
  free(w);
  if (h == INVALID_HANDLE_VALUE) return -1;
  do {
    char name[4 * MAX_PATH];
    if (d.cFileName[0] == '.' || !WideCharToMultiByte(CP_UTF8, 0, d.cFileName, -1, name, sizeof name, NULL, NULL)) continue;
    one(to, name);
  } while (FindNextFileW(h, &d));
  FindClose(h);
  return 0;
}
uint64_t memory_there(void) {
  MEMORYSTATUSEX m = {.dwLength = sizeof m};
  return GlobalMemoryStatusEx(&m) ? m.ullAvailPhys : UINT64_MAX;
}
