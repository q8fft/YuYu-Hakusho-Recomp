/* eng_rom.c - the player's ROM file (eng_rom.h). Opened read-only, hashed, kept in memory; nothing of it is written
 * anywhere. Holds no game data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eng_rom.h"
#include "eng_rom_identity.h"   /* generated from port/rom_identity.txt: ENG_ROM_SHA256, ENG_ROM_SIZE, ENG_ROM_TITLE */
#include "options.h"

static uint8_t *image;

/* zero a block that is about to be freed: a plain memset before free is a dead store the compiler may drop, so the
 * stores go through a volatile pointer */
static void wipe(void *p, size_t n) {
  volatile uint8_t *v = (volatile uint8_t *)p;
  while (n--) *v++ = 0;
}

const char *eng_rom_title(void) { return ENG_ROM_TITLE; }
const char *eng_rom_expected_sha256(void) { return ENG_ROM_SHA256; }
const uint8_t *eng_rom_image(uint32_t *size) { if (size) *size = image ? ENG_ROM_SIZE : 0; return image; }
const uint8_t *eng_rom_bank(int bank) {
  if (!image || bank < 0 || bank > 255 || bank == 0x7E || bank == 0x7F) return NULL;
  return image + ((uint32_t)(bank & 0x7F) * 0x8000u) % ENG_ROM_SIZE;
}

void eng_rom_close(void) {
  if (image) wipe(image, ENG_ROM_SIZE);
  free(image);
  image = NULL;
}

static int fail(int code, char *err, size_t errn, const char *msg, const char *path) {
  if (err && errn) snprintf(err, errn, "%s: %s", path, msg);
  return code;
}

int eng_rom_open(const char *path, EngRomInfo *info, char *err, size_t errn) {
  EngRomInfo tmp;
  if (!info) info = &tmp;
  memset(info, 0, sizeof *info);
  eng_rom_close();
  if (!path || !*path) return fail(ENG_ROM_E_OPEN, err, errn, "no ROM file given", "(none)");
  snprintf(info->path, sizeof info->path, "%s", path);
  FILE *f = fopen(path, "rb");
  if (!f) return fail(ENG_ROM_E_OPEN, err, errn, "cannot open the ROM file", path);
  if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return fail(ENG_ROM_E_READ, err, errn, "cannot seek", path); }
  long len = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (len != ENG_ROM_SIZE && len != ENG_ROM_SIZE + 512) {
    fclose(f);
    char m[160];
    snprintf(m, sizeof m, "size %ld bytes; %s is %u bytes (or %u with a copier header)", len, ENG_ROM_TITLE,
             (unsigned)ENG_ROM_SIZE, (unsigned)ENG_ROM_SIZE + 512);
    return fail(ENG_ROM_E_SIZE, err, errn, m, path);
  }
  uint8_t *file = malloc((size_t)len);
  if (!file) { fclose(f); return fail(ENG_ROM_E_NOMEM, err, errn, "out of memory", path); }
  size_t got = fread(file, 1, (size_t)len, f);
  fclose(f);
  if (got != (size_t)len) { free(file); return fail(ENG_ROM_E_READ, err, errn, "short read", path); }
  info->file_size = (uint32_t)len;
  info->copier_header = len == ENG_ROM_SIZE + 512;
  const uint8_t *img = file + (info->copier_header ? 512 : 0);
  uint32_t ilen = ENG_ROM_SIZE;
  info->image_size = ilen;
  eng_sha256(img, ilen, info->sha256);
  char hex[65];
  eng_hex(info->sha256, 32, hex);
  if (strcmp(hex, ENG_ROM_SHA256) != 0) {
    wipe(file, (size_t)len);
    free(file);
    char m[256];
    snprintf(m, sizeof m, "not the expected %s image (sha256 %s, expected %s)", ENG_ROM_TITLE, hex, ENG_ROM_SHA256);
    return fail(ENG_ROM_E_IDENTITY, err, errn, m, path);
  }
  if (info->copier_header) memmove(file, img, ilen);
  image = file;
  return ENG_ROM_OK;
}

static int ends_with(const char *s, const char *suf) {
  size_t n = strlen(s), m = strlen(suf);
  if (n < m) return 0;
  for (size_t k = 0; k < m; k++) {
    char c = s[n - m + k];
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (c != suf[k]) return 0;
  }
  return 1;
}

const char *eng_rom_path_from_args(int argc, char **argv) {
  for (int k = 1; k < argc; k++) {
    if (!strcmp(argv[k], "--rom") && k + 1 < argc) return argv[k + 1];
    if (!strncmp(argv[k], "--rom=", 6)) return argv[k] + 6;
  }
  for (int k = 1; k < argc; k++) {
    if (argv[k][0] == '-') continue;
    if (ends_with(argv[k], ".smc") || ends_with(argv[k], ".sfc")) return argv[k];
  }
  return *opt_s(OPT_rom) ? opt_s(OPT_rom) : NULL;
}
