#include "rom_identity.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32u - n));
}

uint32_t skyburner_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static const uint32_t SHA256_K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static void sha256_transform(uint32_t state[8], const uint8_t block[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
        w[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) | (uint32_t)block[i * 4 + 3];
    }
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
    for (int i = 0; i < 64; ++i) {
        uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + S1 + ch + SHA256_K[i] + w[i];
        uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;
        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }
    state[0] += a; state[1] += b; state[2] += c; state[3] += d;
    state[4] += e; state[5] += f; state[6] += g; state[7] += h;
}

void skyburner_sha256_hex(const uint8_t *data, size_t len, char out_hex[65]) {
    uint32_t state[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    uint8_t block[64];
    size_t pos = 0;
    while (len - pos >= 64) {
        sha256_transform(state, data + pos);
        pos += 64;
    }
    size_t rem = len - pos;
    memset(block, 0, sizeof(block));
    if (rem > 0) memcpy(block, data + pos, rem);
    block[rem] = 0x80u;
    if (rem >= 56) {
        sha256_transform(state, block);
        memset(block, 0, sizeof(block));
    }
    uint64_t bits = (uint64_t)len * 8u;
    for (int i = 0; i < 8; ++i) {
        block[56 + i] = (uint8_t)(bits >> (56 - i * 8));
    }
    sha256_transform(state, block);
    static const char HEX[] = "0123456789abcdef";
    for (int i = 0; i < 8; ++i) {
        for (int n = 7; n >= 0; --n) {
            out_hex[i * 8 + (7 - n)] = HEX[(state[i] >> (n * 4)) & 0xFu];
        }
    }
    out_hex[64] = '\0';
}

static void set_err(char *err_buf, size_t err_cap, const char *msg) {
    if (err_buf && err_cap > 0) {
        snprintf(err_buf, err_cap, "%s", msg);
    }
}

bool skyburner_rom_load(const char *path, bool allow_unverified, SkyburnerRom *out_rom,
                        char *err_buf, size_t err_cap) {
    if (!path || !out_rom) {
        set_err(err_buf, err_cap, "Invalid ROM loader argument.");
        return false;
    }
    memset(out_rom, 0, sizeof(*out_rom));

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap, "Unable to open ROM file: %s", path);
        }
        return false;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        set_err(err_buf, err_cap, "Failed to seek ROM file.");
        return false;
    }
    long fsize_long = ftell(fp);
    if (fsize_long < 16 || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        set_err(err_buf, err_cap, "ROM file is too small or unreadable.");
        return false;
    }
    size_t fsize = (size_t)fsize_long;
    uint8_t *buf = (uint8_t *)malloc(fsize);
    if (!buf) {
        fclose(fp);
        set_err(err_buf, err_cap, "Out of memory reading ROM.");
        return false;
    }
    if (fread(buf, 1, fsize, fp) != fsize) {
        free(buf);
        fclose(fp);
        set_err(err_buf, err_cap, "Short read while loading ROM.");
        return false;
    }
    fclose(fp);

    if (buf[0] != 'N' || buf[1] != 'E' || buf[2] != 'S' || buf[3] != 0x1Au) {
        free(buf);
        set_err(err_buf, err_cap, "Invalid iNES magic header.");
        return false;
    }

    const uint8_t *hdr = buf;
    bool nes2 = (hdr[7] & 0x0Cu) == 0x08u;
    size_t prg_banks = hdr[4];
    size_t chr_banks = hdr[5];
    if (nes2) {
        prg_banks |= (size_t)(hdr[9] & 0x0Fu) << 8;
        chr_banks |= (size_t)((hdr[9] >> 4) & 0x0Fu) << 8;
    }
    size_t prg_size = prg_banks * 16384u;
    size_t chr_size = chr_banks * 8192u;
    bool trainer = (hdr[6] & 0x04u) != 0;
    size_t trainer_size = trainer ? 512u : 0u;
    size_t expected_size = 16u + trainer_size + prg_size + chr_size;
    if (prg_size == 0 || fsize < expected_size) {
        free(buf);
        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap, "Truncated ROM: expected at least %zu bytes, got %zu.",
                     expected_size, fsize);
        }
        return false;
    }

    uint32_t mapper = ((uint32_t)(hdr[6] >> 4) & 0x0Fu) | ((uint32_t)hdr[7] & 0xF0u);
    uint32_t submapper = 0;
    if (nes2) {
        mapper |= ((uint32_t)(hdr[8] & 0x0Fu)) << 8;
        submapper = (hdr[8] >> 4) & 0x0Fu;
    }

    out_rom->prg_size = prg_size;
    out_rom->chr_size = chr_size;
    out_rom->mapper = mapper;
    out_rom->submapper = submapper;
    out_rom->mirroring = (hdr[6] & 0x08u) ? 2u : (uint8_t)(hdr[6] & 0x01u);
    out_rom->nes2 = nes2;
    out_rom->battery = (hdr[6] & 0x02u) != 0;
    out_rom->trainer = trainer;

    const uint8_t *body = buf + 16u + trainer_size;
    const uint8_t *prg_src = body;
    const uint8_t *chr_src = body + prg_size;

    out_rom->file_crc32 = skyburner_crc32(buf, fsize);
    out_rom->body_crc32 = skyburner_crc32(buf + 16u, fsize - 16u);
    out_rom->prg_crc32 = skyburner_crc32(prg_src, prg_size);
    out_rom->chr_crc32 = chr_size ? skyburner_crc32(chr_src, chr_size) : 0u;
    skyburner_sha256_hex(buf, fsize, out_rom->file_sha256);

    bool matches_japan =
        (mapper == SKYBURNER_EXPECTED_MAPPER) &&
        (prg_size == SKYBURNER_EXPECTED_PRG_SIZE) &&
        (chr_size == SKYBURNER_EXPECTED_CHR_SIZE) &&
        (out_rom->prg_crc32 == SKYBURNER_EXPECTED_PRG_CRC32) &&
        (out_rom->chr_crc32 == SKYBURNER_EXPECTED_CHR_CRC32) &&
        (out_rom->body_crc32 == SKYBURNER_EXPECTED_BODY_CRC32) &&
        (strcmp(out_rom->file_sha256, SKYBURNER_EXPECTED_FILE_SHA256) == 0);

    out_rom->verified_japan_rev = matches_japan;

    if (!matches_japan && !allow_unverified) {
        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap,
                     "ROM revision mismatch: got SHA-256=%s (mapper=%u, PRG CRC32=%08X), "
                     "expected verified After Burner (Japan) (En).nes SHA-256=%s (PRG CRC32=%08X).",
                     out_rom->file_sha256, mapper, out_rom->prg_crc32,
                     SKYBURNER_EXPECTED_FILE_SHA256, SKYBURNER_EXPECTED_PRG_CRC32);
        }
        free(buf);
        memset(out_rom, 0, sizeof(*out_rom));
        return false;
    }

    out_rom->prg = (uint8_t *)malloc(prg_size);
    if (chr_size > 0) {
        out_rom->chr = (uint8_t *)malloc(chr_size);
    }
    if (!out_rom->prg || (chr_size > 0 && !out_rom->chr)) {
        free(buf);
        skyburner_rom_free(out_rom);
        set_err(err_buf, err_cap, "Out of memory allocating PRG/CHR buffers.");
        return false;
    }
    memcpy(out_rom->prg, prg_src, prg_size);
    if (chr_size > 0) {
        memcpy(out_rom->chr, chr_src, chr_size);
    }

    free(buf);
    return true;
}

void skyburner_rom_free(SkyburnerRom *rom) {
    if (!rom) return;
    free(rom->prg);
    free(rom->chr);
    memset(rom, 0, sizeof(*rom));
}
