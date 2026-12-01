#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SKYBURNER_EXPECTED_PRG_SIZE 131072u
#define SKYBURNER_EXPECTED_CHR_SIZE 262144u
#define SKYBURNER_EXPECTED_MAPPER   68u
#define SKYBURNER_EXPECTED_PRG_CRC32  0x88F202F0u
#define SKYBURNER_EXPECTED_CHR_CRC32  0xA75CB06Du
#define SKYBURNER_EXPECTED_BODY_CRC32 0xF2CE3641u
#define SKYBURNER_EXPECTED_FILE_SHA256 \
    "39ebf799007a0aee2c73c664026c711dc7f78c17f108962b9aef834dd69e0f50"

typedef struct {
    uint8_t *prg;
    uint8_t *chr;
    size_t prg_size;
    size_t chr_size;
    uint32_t mapper;
    uint32_t submapper;
    uint8_t mirroring;
    bool nes2;
    bool battery;
    bool trainer;
    uint32_t file_crc32;
    uint32_t body_crc32;
    uint32_t prg_crc32;
    uint32_t chr_crc32;
    char file_sha256[65];
    bool verified_japan_rev;
} SkyburnerRom;

uint32_t skyburner_crc32(const uint8_t *data, size_t len);
void skyburner_sha256_hex(const uint8_t *data, size_t len, char out_hex[65]);

bool skyburner_rom_load(const char *path, bool allow_unverified, SkyburnerRom *out_rom,
                        char *err_buf, size_t err_cap);
void skyburner_rom_free(SkyburnerRom *rom);

#ifdef __cplusplus
}
#endif
