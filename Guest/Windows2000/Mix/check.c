/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * DirectSound playback diagnostic. Never change the preferred device. */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include "mixreg.h"

static const WCHAR title[] = L"NP2A-RS  •  RS-Mix";
static GUID device;
static BOOL found;
static DSCAPS caps = {.dwSize = sizeof caps};
static IDirectSound *ds;
static IDirectSoundBuffer *buffer;
static DWORD advance[3];
static HRESULT result;
static unsigned failed;
#define CHECK(expr)                                                                                     \
    do {                                                                                                \
        if (!(expr)) {                                                                                  \
            failed = __LINE__;                                                                          \
            return;                                                                                     \
        }                                                                                               \
    } while (0)
#define CALL(expr) CHECK(SUCCEEDED(result = (expr)))

static BOOL CALLBACK select_device(LPGUID id, LPCSTR name, LPCSTR module, LPVOID context)
{
    (void)module;
    (void)context;
    if (!id || lstrcmpiA(name, "NP2A RS-Mix")) return TRUE;
    found = TRUE;
    device = *id;
    return FALSE;
}

enum { BYTES = 16384 };

static void check(HWND window)
{
    CALL(DirectSoundCreate(&device, &ds, NULL));
    CALL(IDirectSound_SetCooperativeLevel(ds, window, DSSCL_NORMAL));
    CALL(IDirectSound_GetCaps(ds, &caps));
    CHECK(caps.dwMaxHwMixingAllBuffers == MIX_SLOTS && caps.dwFreeHwMixingAllBuffers);
    WAVEFORMATEX pcm = {WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0};
    DSBUFFERDESC desc = {.dwSize = sizeof desc,
                         .dwFlags = DSBCAPS_LOCHARDWARE | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN |
                                    DSBCAPS_CTRLFREQUENCY | DSBCAPS_GLOBALFOCUS |
                                    DSBCAPS_GETCURRENTPOSITION2,
                         .dwBufferBytes = BYTES,
                         .lpwfxFormat = &pcm};
    CALL(IDirectSound_CreateSoundBuffer(ds, &desc, &buffer, NULL));
    DSBCAPS info = {.dwSize = sizeof info};
    CALL(IDirectSoundBuffer_GetCaps(buffer, &info));
    CHECK(info.dwFlags & DSBCAPS_LOCHARDWARE);
    void *data = NULL;
    DWORD size = 0;
    CALL(IDirectSoundBuffer_Lock(buffer, 0, BYTES, &data, &size, NULL, NULL, 0));
    // Low-level bipolar calibration pulses, no sample files or music.
    if (data && size == BYTES)
        for (DWORD i = 0; i < BYTES / 2; ++i)
            ((short *)data)[i] = (i & 32) ? -1024 : 1024;
    CALL(IDirectSoundBuffer_Unlock(buffer, data, size, NULL, 0));
    CHECK(data && size == BYTES);
    for (unsigned phase = 0; phase < 3; ++phase) {
        const LONG pan = phase == 0 ? DSBPAN_LEFT : phase == 1 ? DSBPAN_RIGHT : 0;
        const LONG volume = phase == 2 ? -602 : 0;
        const DWORD hz = phase == 2 ? 11025 : 22050;
        CALL(IDirectSoundBuffer_SetPan(buffer, pan));
        CALL(IDirectSoundBuffer_SetVolume(buffer, volume));
        CALL(IDirectSoundBuffer_SetFrequency(buffer, hz));
        if (!phase) CALL(IDirectSoundBuffer_Play(buffer, 0, 0, DSBPLAY_LOOPING));
        LONG p, v;
        DWORD rate, last;
        CALL(IDirectSoundBuffer_GetPan(buffer, &p));
        CALL(IDirectSoundBuffer_GetVolume(buffer, &v));
        CALL(IDirectSoundBuffer_GetFrequency(buffer, &rate));
        CHECK(p == pan && v == volume && rate == hz);
        Sleep(150);
        CALL(IDirectSoundBuffer_GetCurrentPosition(buffer, &last, NULL));
        DWORD start = GetTickCount();
        for (unsigned i = 0; i < 18; ++i) {
            DWORD next;
            Sleep(45);
            CALL(IDirectSoundBuffer_GetCurrentPosition(buffer, &next, NULL));
            CHECK(next < BYTES && !(next & 1));
            advance[phase] += (next + BYTES - last) % BYTES;
            last = next;
        }
        DWORD ms = GetTickCount() - start;
        CHECK(ms > 0 && ms < 5000);
        advance[phase] = advance[phase] * 500 / ms;
        CHECK(advance[phase] > hz * 8 / 10 && advance[phase] < hz * 12 / 10);
    }
    CALL(IDirectSoundBuffer_Stop(buffer));
}

void start(void)
{
    DirectSoundEnumerateA(select_device, NULL);
    if (!found) {
        MessageBoxW(NULL, L"NP2A RS-Mix が見つかりません。", title, MB_ICONEXCLAMATION);
        ExitProcess(1);
    }
    HWND window = CreateWindowExA(0, "STATIC", "RS-Mix", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    check(window);
    if (buffer) IDirectSoundBuffer_Release(buffer);
    if (ds) IDirectSound_Release(ds);
    if (window) DestroyWindow(window);
    WCHAR message[256];
    if (!failed)
        wsprintfW(message,
                  L"DirectSound OK  (%lu / %lu)\n\n"
                  L"左 %lu Hz、右 %lu Hz、中央 %lu Hz\n"
                  L"左右を順番に再生した後、中央で音量と周波数を半分にしました。",
                  caps.dwFreeHwMixingAllBuffers, caps.dwMaxHwMixingAllBuffers, advance[0], advance[1],
                  advance[2]);
    else
        wsprintfW(message, L"DirectSound の確認に失敗しました。\n行 %u / 0x%08lx\n%lu, %lu, %lu Hz",
                  failed, result, advance[0], advance[1], advance[2]);
    MessageBoxW(NULL, message, title, failed ? MB_ICONEXCLAMATION : MB_ICONINFORMATION);
    ExitProcess(failed != 0);
}
