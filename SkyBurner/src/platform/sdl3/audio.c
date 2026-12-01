#include "platform_sdl3.h"

#include <stdio.h>
#include <string.h>

bool sdl3_audio_init(Sdl3Audio *aud, uint32_t sample_rate, bool muted) {
    if (!aud) return false;
    memset(aud, 0, sizeof(*aud));
    aud->sample_rate = sample_rate ? sample_rate : 48000u;
    aud->muted = muted;

    SDL_AudioSpec spec;
    spec.format = SDL_AUDIO_F32;
    spec.channels = 1;
    spec.freq = (int)aud->sample_rate;

    aud->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (!aud->stream) {
        fprintf(stderr, "[sdl3/audio] SDL_OpenAudioDeviceStream failed: %s\n", SDL_GetError());
        return false;
    }

    if (!SDL_ResumeAudioStreamDevice(aud->stream)) {
        fprintf(stderr, "[sdl3/audio] SDL_ResumeAudioStreamDevice failed: %s\n", SDL_GetError());
        sdl3_audio_destroy(aud);
        return false;
    }
    return true;
}

void sdl3_audio_set_muted(Sdl3Audio *aud, bool muted) {
    if (!aud) return;
    aud->muted = muted;
    if (muted && aud->stream) {
        SDL_ClearAudioStream(aud->stream);
    }
}

void sdl3_audio_clear(Sdl3Audio *aud) {
    if (aud && aud->stream) {
        SDL_ClearAudioStream(aud->stream);
    }
}

void sdl3_audio_push(Sdl3Audio *aud, const float *samples, size_t count) {
    if (!aud || !aud->stream || !samples || count == 0 || aud->muted) return;

    /* Prevent unbounded queue latency (~100 ms cap at 48 kHz mono float). */
    int max_queued_bytes = (int)((aud->sample_rate / 10u) * sizeof(float));
    if (SDL_GetAudioStreamQueued(aud->stream) > max_queued_bytes) {
        SDL_ClearAudioStream(aud->stream);
    }
    SDL_PutAudioStreamData(aud->stream, samples, (int)(count * sizeof(float)));
}

void sdl3_audio_destroy(Sdl3Audio *aud) {
    if (!aud) return;
    if (aud->stream) {
        SDL_DestroyAudioStream(aud->stream);
        aud->stream = NULL;
    }
}
