#include "rewind.h"
#include "savestate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool rewind_init(SkyburnerRewind *rw, size_t capacity, uint32_t stride) {
    if (!rw) return false;
    memset(rw, 0, sizeof(*rw));
    rw->slot_size = savestate_serialized_size();
    rw->stride = stride ? stride : 1u;

    if (capacity == 0 || rw->slot_size == 0) {
        rw->enabled = false;
        return true;
    }

    if (capacity > SIZE_MAX / rw->slot_size) {
        return false;
    }

    rw->buffer = (uint8_t *)calloc(capacity, rw->slot_size);
    if (!rw->buffer) {
        return false;
    }
    rw->capacity = capacity;
    rw->enabled = true;
    return true;
}

void rewind_shutdown(SkyburnerRewind *rw) {
    if (!rw) return;
    free(rw->buffer);
    memset(rw, 0, sizeof(*rw));
}

void rewind_clear(SkyburnerRewind *rw) {
    if (!rw) return;
    rw->head = 0;
    rw->count = 0;
    rw->frame_mod = 0;
}

bool rewind_push_current(SkyburnerRewind *rw, bool force) {
    if (!rw || !rw->enabled || !rw->buffer || rw->capacity == 0) {
        return false;
    }
    if (!force) {
        rw->frame_mod++;
        if (rw->frame_mod < rw->stride) {
            return true;
        }
    }
    rw->frame_mod = 0;

    uint8_t *slot = rw->buffer + (rw->head * rw->slot_size);
    size_t written = 0;
    if (!savestate_save_buffer(slot, rw->slot_size, &written) || written != rw->slot_size) {
        return false;
    }
    rw->head = (rw->head + 1u) % rw->capacity;
    if (rw->count < rw->capacity) {
        rw->count++;
    }
    return true;
}

bool rewind_pop_and_restore(SkyburnerRewind *rw, char *err_buf, size_t err_cap) {
    if (!rw || !rw->enabled || !rw->buffer || rw->count == 0) {
        if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Rewind buffer is empty.");
        return false;
    }

    rw->head = (rw->head == 0) ? (rw->capacity - 1u) : (rw->head - 1u);
    rw->count--;
    rw->frame_mod = 0;

    const uint8_t *slot = rw->buffer + (rw->head * rw->slot_size);
    return savestate_load_buffer(slot, rw->slot_size, err_buf, err_cap);
}

size_t rewind_count(const SkyburnerRewind *rw) {
    return rw ? rw->count : 0u;
}

size_t rewind_capacity(const SkyburnerRewind *rw) {
    return rw ? rw->capacity : 0u;
}

uint32_t rewind_stride(const SkyburnerRewind *rw) {
    return rw ? rw->stride : 0u;
}

size_t rewind_memory_bytes(const SkyburnerRewind *rw) {
    if (!rw || !rw->enabled) return 0u;
    return rw->capacity * rw->slot_size;
}

double rewind_buffered_seconds(const SkyburnerRewind *rw) {
    if (!rw || !rw->enabled || rw->count == 0) return 0.0;
    return ((double)rw->count * (double)rw->stride) / 60.0988;
}
