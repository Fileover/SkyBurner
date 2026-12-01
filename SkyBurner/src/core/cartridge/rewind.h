#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t *buffer;
    size_t slot_size;
    size_t capacity;
    size_t head;
    size_t count;
    uint32_t stride;
    uint32_t frame_mod;
    bool enabled;
} SkyburnerRewind;

bool rewind_init(SkyburnerRewind *rw, size_t capacity, uint32_t stride);
void rewind_shutdown(SkyburnerRewind *rw);
void rewind_clear(SkyburnerRewind *rw);

bool rewind_push_current(SkyburnerRewind *rw, bool force);
bool rewind_pop_and_restore(SkyburnerRewind *rw, char *err_buf, size_t err_cap);

size_t rewind_count(const SkyburnerRewind *rw);
size_t rewind_capacity(const SkyburnerRewind *rw);
uint32_t rewind_stride(const SkyburnerRewind *rw);
size_t rewind_memory_bytes(const SkyburnerRewind *rw);
double rewind_buffered_seconds(const SkyburnerRewind *rw);

#ifdef __cplusplus
}
#endif
