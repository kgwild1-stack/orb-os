// The alarm's sound. See alarm_sound.h.
#include "alarm_sound.h"
#include "theme_select.h"   // activeSlug(): which theme folder the chime lives in
#include "theme_style.h"    // hasAsset(): only a chime the theme still declares
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef ARDUINO
#include <Arduino.h>
#include <SD.h>
#include <esp_heap_caps.h>
#include "audio.h"
#include "theme_sd.h"       // lock(): the card is shared with the audio task
extern int host_get_volume();   // main.cpp: the volume the person chose
#define SLOG(...) Serial.printf(__VA_ARGS__)
#else
#include <SDL.h>
#define SLOG(...) printf(__VA_ARGS__)
#endif

namespace {

// Same format as every sound on the Orb: 16 kHz, 16-bit signed, stereo interleaved.
constexpr int    RATE           = 16000;
constexpr size_t BYTES_PER_SEC  = RATE * 2 * 2;
constexpr uint32_t BELL_PERIOD_MS = 1500;   // one ring-ring every second and a half
constexpr uint32_t CHIME_GAP_MS   = 1500;   // pause between repeats of a theme chime
// Louder than first built (2026-12-02, Kevin: "could be louder"): it started at 10% and took a
// minute to arrive, so a test ring, or a short one, never got past quiet.
constexpr int    START_LEVEL    = 40;       // percent: clearly there from the first ring
constexpr uint32_t RISE_MS      = 20000;    // reaches full volume after twenty seconds

int16_t *s_bell      = nullptr;   // one bell period, silence at the end included
size_t   s_bellBytes = 0;
bool     s_chime     = false;
bool     s_active    = false;

const char *s_want = nullptr;     // the slug start() was given, for platform_start()
char s_wantBuf[40];

// `want` "" is the worn look's chime, which it must still declare (a push never deletes an
// old chime.pcm from the card). Any other look's chime is taken if its file is there: the
// phone only offers the ones chime_library found in their looks' manifests.
bool chime_path(char *out, size_t n, const char *want = "") {
    if (!want) return false;
    const char *slug = want;
    if (!*slug) {
        slug = theme_select::activeSlug();
        if (!slug || !*slug || !theme_style::hasAsset("chime.pcm")) return false;
    }
    if (strchr(slug, '/') || strstr(slug, "..")) return false;
#ifdef ARDUINO
    snprintf(out, n, "/themes/%s/chime.pcm", slug);
    if (*want) {
        theme_sd::lock();
        const bool there = SD.exists(out);
        theme_sd::unlock();
        return there;
    }
#else
    snprintf(out, n, "sim/sdcard/themes/%s/chime.pcm", slug);
    if (*want) {
        FILE *f = fopen(out, "rb");
        if (!f) return false;
        fclose(f);
    }
#endif
    return true;
}

void *alloc_big(size_t bytes) {
#ifdef ARDUINO
    return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return malloc(bytes);
#endif
}
void free_big(void *p) {
#ifdef ARDUINO
    heap_caps_free(p);
#else
    free(p);
#endif
}

// A small desk bell struck twice: a bright fundamental with two overtones, each fading away
// quickly, then a pause. Made once, the first time the alarm rings, rather than stored.
bool ensure_bell() {
    if (s_bell) return true;
    const size_t frames = (size_t)RATE * BELL_PERIOD_MS / 1000;
    s_bellBytes = frames * 2 * sizeof(int16_t);
    s_bell = (int16_t *)alloc_big(s_bellBytes);
    if (!s_bell) { s_bellBytes = 0; SLOG("[alarm] no memory for the bell\n"); return false; }
    memset(s_bell, 0, s_bellBytes);
    const float strikes[2] = { 0.00f, 0.42f };   // seconds into the period
    const float strikeLen = 0.38f;
    const float PI2 = 6.2831853f;
    for (float at : strikes) {
        const size_t f0 = (size_t)(at * RATE);
        const size_t n  = (size_t)(strikeLen * RATE);
        for (size_t i = 0; i < n && f0 + i < frames; ++i) {
            const float t = (float)i / RATE;
            const float attack = t < 0.004f ? t / 0.004f : 1.0f;     // no click at the start
            const float env = attack * expf(-t / 0.16f);              // a little longer ring: more sound from a small speaker
            const float v = 0.62f * sinf(PI2 * 1046.5f * t)          // C6
                          + 0.25f * sinf(PI2 * 2093.0f * t) * expf(-t / 0.05f)
                          + 0.13f * sinf(PI2 * 3139.5f * t) * expf(-t / 0.03f);
            // Near full scale: this waveform peaks at about 0.72, so 42000 lands at -0.7 dBFS.
            // Zion's beeps use 17000, which was too quiet to wake anyone.
            const int16_t s = (int16_t)(v * env * 42000.0f);
            const size_t k = (f0 + i) * 2;
            s_bell[k] = s; s_bell[k + 1] = s;
        }
    }
    return true;
}

void free_bell() {
    if (s_bell) { free_big(s_bell); s_bell = nullptr; s_bellBytes = 0; }
}

#ifdef ARDUINO
// ---- the Orb: through Zion's audio.h ---------------------------------------------------------
uint32_t s_nextAtMs   = 0;
uint32_t s_chimeMs    = 0;
char     s_chimePath[64];
uint8_t  s_stopToken  = 0;   // any non-null pointer: audio_release_pcm() on it cuts playback

uint32_t chime_length_ms(const char *path) {
    theme_sd::lock();
    File f = SD.open(path, FILE_READ);
    const size_t bytes = f ? f.size() : 0;
    if (f) f.close();
    theme_sd::unlock();
    return (uint32_t)((uint64_t)bytes * 1000 / BYTES_PER_SEC);
}

void platform_start() {
    s_nextAtMs = 0;
    if (s_chime) {
        if (!chime_path(s_chimePath, sizeof(s_chimePath), s_want)) s_chime = false;
        else {
            s_chimeMs = chime_length_ms(s_chimePath);
            if (s_chimeMs == 0) s_chime = false;
        }
    }
    if (!s_chime) ensure_bell();
}

void platform_update(uint32_t elapsedMs) {
    if (elapsedMs < s_nextAtMs) return;
    // Zion's player fixes the volume when a sound starts, so the rise happens one ring at a
    // time: each repeat starts a little louder than the last.
    audio_set_volume(alarm_sound::levelAt(elapsedMs));
    if (s_chime) {
        audio_play_file(s_chimePath, true);                  // true: plays even when muted
        s_nextAtMs = elapsedMs + s_chimeMs + CHIME_GAP_MS;
    } else if (s_bell) {
        audio_play_pcm((const uint8_t *)s_bell, s_bellBytes, true /* ignore mute */, 100);
        s_nextAtMs = elapsedMs + BELL_PERIOD_MS;
    }
}

void platform_stop() {
    // Cut whatever is playing (bell or chime) and wait until the player has let go of the
    // bell, so it can be freed. Then put back the volume the person chose.
    audio_release_pcm(s_bell ? (const uint8_t *)s_bell : &s_stopToken);
    free_bell();
    audio_set_volume(host_get_volume());
}

#else
// ---- the simulator: through SDL, out of the Mac's speakers ----------------------------------
SDL_AudioDeviceID s_dev = 0;
int16_t *s_src      = nullptr;   // what loops: the bell, or the whole chime
size_t   s_srcFrames = 0;
size_t   s_gapFrames = 0;        // silence after each pass of the source
size_t   s_pos       = 0;        // frame cursor through source + gap
bool     s_srcOwned  = false;    // the chime is ours to free; the bell belongs to ensure_bell

bool open_device() {
    if (s_dev) return true;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        SLOG("[alarm] no sound in the simulator: %s\n", SDL_GetError());
        return false;
    }
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = RATE; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
    s_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!s_dev) { SLOG("[alarm] could not open the Mac's speakers: %s\n", SDL_GetError()); return false; }
    SDL_PauseAudioDevice(s_dev, 0);
    return true;
}

bool load_chime() {
    char path[96];
    if (!chime_path(path, sizeof(path), s_want)) return false;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    const long bytes = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (bytes < 4) { fclose(f); return false; }
    s_src = (int16_t *)malloc((size_t)bytes);
    const size_t got = s_src ? fread(s_src, 1, (size_t)bytes, f) : 0;
    fclose(f);
    if (got != (size_t)bytes) { free(s_src); s_src = nullptr; return false; }
    s_srcFrames = (size_t)bytes / 4;
    s_gapFrames = (size_t)RATE * CHIME_GAP_MS / 1000;
    s_srcOwned = true;
    return true;
}

void platform_start() {
    s_pos = 0;
    if (s_chime && !load_chime()) s_chime = false;
    if (!s_chime) {
        if (!ensure_bell()) return;
        s_src = s_bell; s_srcFrames = s_bellBytes / 4; s_gapFrames = 0; s_srcOwned = false;
    }
    if (open_device()) SDL_ClearQueuedAudio(s_dev);
}

// Keep about a quarter of a second queued, scaled to the current level, so the rise is smooth.
void platform_update(uint32_t elapsedMs) {
    if (!s_dev || !s_src) return;
    const float gain = alarm_sound::levelAt(elapsedMs) / 100.0f;
    const size_t period = s_srcFrames + s_gapFrames;
    int16_t chunk[1024 * 2];
    while (SDL_GetQueuedAudioSize(s_dev) < BYTES_PER_SEC / 4) {
        for (size_t i = 0; i < 1024; ++i) {
            const size_t p = s_pos % period;
            int16_t l = 0, r = 0;
            if (p < s_srcFrames) {
                l = (int16_t)(s_src[p * 2] * gain);
                r = (int16_t)(s_src[p * 2 + 1] * gain);
            }
            chunk[i * 2] = l; chunk[i * 2 + 1] = r;
            ++s_pos;
        }
        SDL_QueueAudio(s_dev, chunk, sizeof(chunk));
    }
}

void platform_stop() {
    if (s_dev) SDL_ClearQueuedAudio(s_dev);
    if (s_srcOwned) free(s_src);
    s_src = nullptr; s_srcFrames = 0; s_srcOwned = false;
    free_bell();
}
#endif

}  // namespace

namespace alarm_sound {

bool themeChimeAvailable() {
    char path[96];
    return chime_path(path, sizeof(path));
}

int levelAt(uint32_t elapsedMs) {
    if (elapsedMs >= RISE_MS) return 100;
    return START_LEVEL + (int)((100 - START_LEVEL) * (uint64_t)elapsedMs / RISE_MS);
}

bool chimeAvailable(const char *slug) {
    char path[96];
    return chime_path(path, sizeof(path), slug ? slug : "");
}

void start(const char *chimeSlug) {
    if (s_active) stop();
    s_active = true;
    s_chime = chimeSlug != nullptr;
    snprintf(s_wantBuf, sizeof(s_wantBuf), "%s", chimeSlug ? chimeSlug : "");
    s_want = s_wantBuf;
    platform_start();
    update(0);
}

void preview(const char *chimeSlug) {
    if (s_active) return;            // it is ringing: that is the sound already
#ifdef ARDUINO
    char path[96];
    if (chimeSlug && chime_path(path, sizeof(path), chimeSlug)) {
        audio_play_file(path, true);                         // true: plays even when muted
    } else if (ensure_bell()) {
        // The bell stays allocated afterwards: stop() frees it, and freeing it here could
        // pull it from under the player.
        audio_play_pcm((const uint8_t *)s_bell, s_bellBytes, true /* ignore mute */, 100);
    }
#else
    SLOG("[alarm] preview %s (no sound in the simulator outside an alarm)\n", chimeSlug ? chimeSlug : "bell");
#endif
}

void update(uint32_t elapsedMs) {
    if (s_active) platform_update(elapsedMs);
}

void stop() {
    if (!s_active) return;
    s_active = false;
    platform_stop();
}

}  // namespace alarm_sound
