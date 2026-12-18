/* eng_rom.h - the player's ROM file: opened read-only, checked against the identity of port/rom_identity.txt (generated
 * into eng_rom_identity.h at configure time) and kept in memory as read-only game data. Holds no game data. */
#ifndef ENG_ROM_H
#define ENG_ROM_H
#include <stddef.h>
#include <stdint.h>

enum { ENG_ROM_OK = 0, ENG_ROM_E_OPEN, ENG_ROM_E_READ, ENG_ROM_E_SIZE, ENG_ROM_E_IDENTITY, ENG_ROM_E_NOMEM };

typedef struct {
  char path[520];
  uint32_t file_size, image_size;
  int copier_header;            /* 512-byte header stripped */
  uint8_t sha256[32];           /* of the bare image */
} EngRomInfo;

/* 0 = ENG_ROM_OK; else an ENG_ROM_E_* code with a sentence in err */
int eng_rom_open(const char *path, EngRomInfo *info, char *err, size_t errn);
void eng_rom_close(void);                       /* wipes and frees the image */
const uint8_t *eng_rom_bank(int bank);          /* the 32 KiB a data bank 0-255 shows; NULL: none loaded, or work memory */
const uint8_t *eng_rom_image(uint32_t *size);   /* the bare image (tools, the studio's preview); NULL when none */
const char *eng_rom_title(void);                /* display name from the identity file */
const char *eng_rom_expected_sha256(void);      /* hex */
/* the ROM path from --rom PATH / --rom=PATH, else the first argument ending in .smc/.sfc, else the option
 * "rom"; NULL when none */
const char *eng_rom_path_from_args(int argc, char **argv);

void eng_sha256(const uint8_t *data, size_t n, uint8_t out[32]);
void eng_hex(const uint8_t *b, size_t n, char *out);   /* out holds 2n+1 */
#endif
