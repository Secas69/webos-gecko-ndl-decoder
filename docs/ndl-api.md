# libNDL_directmedia API (DirectMedia v2)

## Overview

`libNDL_directmedia.so.1` is the LG webOS "NDL DirectMedia" native library that exposes
the TV's hardware media pipeline directly to web app processes. It lets an application
hand compressed video (and audio) bitstream buffers to the platform decoders and be
notified by the library when it is done with them. It is not a documented public SDK;
the interface below is described from reverse-engineered headers.

This project targets **API version 2 only** (the version present on webOS 5 and later).
API v1 (pre-webOS 5) uses a completely different set of entry points
(`NDL_DirectVideoOpen`, `NDL_DirectVideoClose`, `NDL_DirectVideoStop`, ...) and is out of
scope here. In the upstream headers, v2 is selected by defining
`NDL_DIRECTMEDIA_API_VERSION 2` before including `NDL_directmedia.h` (the default in the
umbrella header is 1, so the v2 header `NDL_directmedia_v2.h` must be included explicitly or
the macro must be set).

Symbols relevant to hardware video decoding:

- Lifecycle: `NDL_DirectMediaInit`, `NDL_DirectMediaQuit`, `NDL_DirectMediaSetAppState`
- Pipeline setup: `NDL_DirectVideoSetArea`, `NDL_DirectMediaLoad`, `NDL_DirectMediaUnload`
- Streaming / pacing: `NDL_DirectVideoPlay`, `NDL_DirectVideoGetRenderBufferLength`,
  `NDL_DirectVideoFlushRenderBuffer`, `NDL_DirectVideoSetFrameDropThreshold`
- HDR metadata: `NDL_DirectVideoSetHDRInfo`
- Diagnostics: `NDL_DirectMediaGetError`

The library is **not linked** at build time. It is loaded at runtime with `dlopen`
(`libNDL_directmedia.so.1`), each entry point is resolved with `dlsym`, and calls are made
through function pointers. This avoids a hard link dependency on a library that only
exists on the TV firmware. (The v2 header also declares
`NDL_DirectMedia_DL_Initialize` / `NDL_DirectMedia_DL_Finalize` / `NDL_DirectMedia_DL_IsInitialized`
for the library's internal dynamic-loading wrapper; this project does not use them.)

## Function reference (API v2, video-relevant)

All integer entry points return `0` on success and `-1` on failure unless noted otherwise.
`NDL_DirectMediaGetError` returns a NUL-terminated string describing the last error.

### `NDL_DirectMediaGetError`

```c
const char *NDL_DirectMediaGetError(void);
```

Returns the last error message. Never returns an integer status.

### `NDL_DirectMediaInit`

```c
int NDL_DirectMediaInit(const char *app_id, ResourceReleased cb);
```

Initializes the NDL library. `app_id` is the application ID; `cb` may be `NULL`
(the upstream sample passes `NULL`).

### `NDL_DirectMediaQuit`

```c
int NDL_DirectMediaQuit(void);
```

De-initializes the NDL library and releases its resources.

### `NDL_DirectMediaSetAppState`

```c
int NDL_DirectMediaSetAppState(NDL_DIRECTMEDIA_APP_STATE state);
```

Sets the application foreground/background state (see `NDL_DIRECTMEDIA_APP_STATE`).

### `NDL_DirectVideoSetArea`

```c
int NDL_DirectVideoSetArea(int left, int top, int width, int height);
```

Defines the video output rectangle. The unit of the coordinates (assumed pixels, but not
documented) is noted in *Open points*.

### `NDL_DirectMediaLoad`

```c
int NDL_DirectMediaLoad(NDL_DIRECTMEDIA_DATA_INFO_T *data, NDLMediaLoadCallback callback);
```

Loads the media pipeline described by `data` and registers `callback` (see
`NDL_DIRECTMEDIA_DATA_INFO_T` and `NDLMediaLoadCallback`).

### `NDL_DirectMediaUnload`

```c
int NDL_DirectMediaUnload(void);
```

Unloads SMP and cleans up DA/DV/DE (audio/video/effect) resources.

### `NDL_DirectVideoPlay`

```c
int NDL_DirectVideoPlay(void *buffer, unsigned int size, long long pts);
```

Submits a compressed video buffer of `size` bytes with presentation timestamp `pts`.
The unit of `pts` is **not documented** in the headers.

### `NDL_DirectVideoGetRenderBufferLength`

```c
int NDL_DirectVideoGetRenderBufferLength(int *length);
```

Writes the current render buffer length into `*length`. The unit (bytes, frames, time)
is **not documented**.

### `NDL_DirectVideoFlushRenderBuffer`

```c
int NDL_DirectVideoFlushRenderBuffer(void);
```

Flushes the video render buffer.

### `NDL_DirectVideoSetFrameDropThreshold`

```c
int NDL_DirectVideoSetFrameDropThreshold(int threshold);
```

Sets the frame-drop threshold. The unit/range of `threshold` is **not documented**.

### `NDL_DirectVideoSetHDRInfo`

```c
int NDL_DirectVideoSetHDRInfo(int displayPrimariesX0, int displayPrimariesY0, int displayPrimariesX1,
                              int displayPrimariesY1, int displayPrimariesX2, int displayPrimariesY2,
                              int whitePointX, int whitePointY,
                              int maxDisplayMasteringLuminance, int minDisplayMasteringLuminance,
                              int maxContentLightLevel, int maxPicAverageLightLevel);
```

Sets HDR mastering/CLL metadata (same 12 values that `NDL_DIRECTVIDEO_HDR_INFO_T` carries).
The numeric encoding/units of these values are **not documented**.

Unit summary:

| Field / parameter | Unit documented in headers? |
|---|---|
| `NDL_DirectVideoPlay` `pts` | No |
| `NDL_DirectVideoGetRenderBufferLength` `*length` | No |
| `NDL_DirectVideoSetFrameDropThreshold` `threshold` | No |
| `NDL_DirectVideoSetArea` `left/top/width/height` | No |
| `NDL_DirectVideoSetHDRInfo` values | No |
| `NDL_DirectVideoPlay` `size` | Yes - bytes ("Buffer size") |
| `NDL_DirectMediaLoad` `data` | Struct fields listed below |

## Struct and enum reference

All declarations below are copied verbatim from the upstream v2 headers. Note the mixed
naming: some types carry both an exposed struct/union/enum name and a `_T` typedef alias,
and the v2 types are only visible when `NDL_DIRECTMEDIA_API_VERSION >= 2`.

### Callback typedefs

```c
typedef void (*ResourceReleased)(const char *type);
```

```c
typedef void (*NDLMediaLoadCallback)(int, long long, const char *);
```

### `NDL_DIRECTMEDIA_APP_STATE`

```c
typedef enum NDL_DIRECTMEDIA_APP_STATE_ {
    NDL_DIRECTMEDIA_APP_STATE_FOREGROUND = 0,
    NDL_DIRECTMEDIA_APP_STATE_BACKGROUND = 1,
} NDL_DIRECTMEDIA_APP_STATE;
```

### `NDL_VIDEO_TYPE`

```c
typedef enum NDL_VIDEO_TYPE_ {
    NDL_VIDEO_TYPE_H264 = 1,
    NDL_VIDEO_TYPE_H265 = 2,
    NDL_VIDEO_TYPE_VP9 = 3,
    NDL_VIDEO_TYPE_AV1 = 4,
    NDL_VIDEO_TYPE_MAX = 0x7FFFFFFF,
} NDL_VIDEO_TYPE;
```

### `NDL_AUDIO_TYPE`

```c
typedef enum NDL_AUDIO_TYPE_ {
    NDL_AUDIO_TYPE_PCM = 1,
    NDL_AUDIO_TYPE_MP3 = 2,
    NDL_AUDIO_TYPE_OPUS = 3,
    NDL_AUDIO_TYPE_MAX = 0x7FFFFFFF,
} NDL_AUDIO_TYPE;
```

### `NDL_DIRECTMEDIA_AUDIO_PCM_SAMPLE_RATE` (referenced by the PCM struct)

```c
typedef enum NDL_DIRECTMEDIA_AUDIO_PCM_SAMPLE_RATE_ {
    /* I'm pretty sure the app will crash on this value */
    NDL_DIRECTMEDIA_AUDIO_PCM_SAMPLE_RATE_NONE = 0,
    NDL_DIRECTMEDIA_AUDIO_PCM_SAMPLE_RATE_48KHZ = 1,
    NDL_DIRECTMEDIA_AUDIO_PCM_SAMPLE_RATE_44KHZ = 2,
    NDL_DIRECTMEDIA_AUDIO_PCM_SAMPLE_RATE_32KHZ = 3,
    NDL_DIRECTMEDIA_AUDIO_PCM_SAMPLE_RATE_24KHZ = 4,
    NDL_DIRECTMEDIA_AUDIO_PCM_SAMPLE_RATE_22KHZ = 5,
    NDL_DIRECTMEDIA_AUDIO_PCM_SAMPLE_RATE_16KHZ = 6,
    NDL_DIRECTMEDIA_AUDIO_PCM_SAMPLE_RATE_12KHZ = 7,
    NDL_DIRECTMEDIA_AUDIO_PCM_SAMPLE_RATE_8KHZ = 8,
} NDL_DIRECTMEDIA_AUDIO_PCM_SAMPLE_RATE;
```

String constants used with the PCM layout fields:

```c
#define NDL_DIRECTMEDIA_AUDIO_PCM_FORMAT_S16LE "S16LE"
#define NDL_DIRECTMEDIA_AUDIO_PCM_MODE_STEREO "stereo"
```

### `NDL_DIRECTAUDIO_PCM_INFO_T`

```c
/* name confirmed: struct NDL_DIRECTAUDIO_PCM_INFO_ */
typedef struct NDL_DIRECTAUDIO_PCM_INFO_ {
    NDL_AUDIO_TYPE type;
    int unknown1;
    const char *format;
    const char *layout;
    const char *channelMode;
    NDL_DIRECTMEDIA_AUDIO_PCM_SAMPLE_RATE sampleRate;
} NDL_DIRECTAUDIO_PCM_INFO_T;
```

### `NDL_DIRECTMEDIA_AUDIO_OPUS_INFO_T`

```c
typedef struct NDL_DIRECTMEDIA_AUDIO_OPUS_INFO {
    NDL_AUDIO_TYPE type;
    int unknown1;
    int channels;
    int unknown2;
    double sampleRate;
    const char *streamHeader;
} NDL_DIRECTMEDIA_AUDIO_OPUS_INFO_T;
```

### `NDL_DIRECTMEDIA_DATA_INFO` (with nested video struct and audio union)

```c
/* name confirmed: struct NDL_DIRECTMEDIA_DATA_INFO */
typedef struct NDL_DIRECTMEDIA_DATA_INFO {
    struct NDL_DIRECTMEDIA_VIDEO_INFO {
        int width;
        int height;
        NDL_VIDEO_TYPE type;
        int unknown1;
    } video;
    union {
        NDL_AUDIO_TYPE type;
        NDL_DIRECTAUDIO_PCM_INFO_T pcm;
        NDL_DIRECTMEDIA_AUDIO_OPUS_INFO_T opus;
        char padding[32];
    } audio;
} NDL_DIRECTMEDIA_DATA_INFO_T;
```

### `NDL_DIRECTVIDEO_HDR_INFO`

```c
/* name confirmed: struct NDL_DIRECTVIDEO_HDR_INFO */
typedef struct NDL_DIRECTVIDEO_HDR_INFO {
    int displayPrimariesX0;
    int displayPrimariesY0;
    int displayPrimariesX1;
    int displayPrimariesY1;
    int displayPrimariesX2;
    int displayPrimariesY2;
    int whitePointX;
    int whitePointY;
    int maxDisplayMasteringLuminance;
    int minDisplayMasteringLuminance;
    int maxContentLightLevel;
    int maxPicAverageLightLevel;
} NDL_DIRECTVIDEO_HDR_INFO_T;
```

### Padding and ABI notes

- The library is a 32-bit ARM (armv7) **softfp** binary; pointers are 4 bytes,
  `int` is 4 bytes, `long long` is 8 bytes, `double` is 8 bytes.
- Layout is the compiler's natural alignment. On armv7:
  - `NDL_DIRECTVIDEO_DATA_INFO_T` (v1) = 3 x 4 = 12 bytes; the v2 nested video struct
    `NDL_DIRECTMEDIA_VIDEO_INFO` = `int`, `int`, `enum` (4), `int` = **16 bytes**.
  - `NDL_DIRECTAUDIO_PCM_INFO_T` = 6 fields x 4 = **24 bytes**.
  - `NDL_DIRECTMEDIA_AUDIO_OPUS_INFO_T`: `type`(0) `unknown1`(4) `channels`(8)
    `unknown2`(12) then `double sampleRate` at offset 16 (already 8-aligned), then
    `streamHeader` at 24, padded to **32 bytes** (alignment 8).
  - The audio union is therefore **32 bytes** (`char padding[32]` is the largest member),
    alignment 8.
  - `NDL_DIRECTMEDIA_DATA_INFO_T` = 16 + 32 = **48 bytes**, alignment 8. The first
    union member `NDL_AUDIO_TYPE type` lets a caller tag the audio type without filling
    the other members; `padding[32]` exists to fix the union size.
  - `NDL_DIRECTVIDEO_HDR_INFO_T` = 12 x 4 = **48 bytes**, all `int`.
- `NDLMediaLoadCallback` has an unnamed `long long` second parameter. When calling it
  through a function pointer on 32-bit ARM, the 64-bit argument is passed in a register
  pair and (per AAPCS) the argument is aligned to an even register. The function pointer
  type must use the exact `long long` prototype, not `int` or `long`.
- `NDL_DirectVideoPlay` likewise takes a `long long pts` as its third argument, so the
  `dlsym` function-pointer typedef in the C example must match exactly.
- `NDL_DIRECTMEDIA_DATA_INFO_T` is a typedef to `struct NDL_DIRECTMEDIA_DATA_INFO`;
  the video member is an anonymous-tag *named* struct type (`struct NDL_DIRECTMEDIA_VIDEO_INFO`),
  declared inline. Do not reorder fields: the library reads them by offset.

## Minimal video-only load sequence (C, API v2)

The calls below are in the order implied by the headers and the API lifecycle. The
`dlsym` typedefs mirror the exact prototypes. Checking of every return value and the
meaning of the load callback are deliberately left as TODOs; see *Open points*.

```c
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define NDL_DIRECTMEDIA_API_VERSION 2
#include "NDL_directmedia_v2.h"

typedef int  (*fn_init)(const char *, ResourceReleased);
typedef int  (*fn_quit)(void);
typedef int  (*fn_set_area)(int, int, int, int);
typedef int  (*fn_load)(NDL_DIRECTMEDIA_DATA_INFO_T *, NDLMediaLoadCallback);
typedef int  (*fn_unload)(void);
typedef int  (*fn_play)(void *, unsigned int, long long);
typedef int  (*fn_buf_len)(int *);
typedef int  (*fn_flush)(void);
typedef const char *(*fn_err)(void);

static void on_load(int event, long long arg, const char *type)
{
    /* TODO: event semantics are not documented in the headers. */
    (void)event; (void)arg; (void)type;
}

int main(void)
{
    void *lib = dlopen("libNDL_directmedia.so.1", RTLD_NOW | RTLD_GLOBAL);
    if (!lib) return 1;

    fn_init      p_init   = (fn_init)     dlsym(lib, "NDL_DirectMediaInit");
    fn_quit      p_quit   = (fn_quit)     dlsym(lib, "NDL_DirectMediaQuit");
    fn_set_area  p_area   = (fn_set_area) dlsym(lib, "NDL_DirectVideoSetArea");
    fn_load      p_load   = (fn_load)     dlsym(lib, "NDL_DirectMediaLoad");
    fn_unload    p_unload = (fn_unload)   dlsym(lib, "NDL_DirectMediaUnload");
    fn_play      p_play   = (fn_play)     dlsym(lib, "NDL_DirectVideoPlay");
    fn_buf_len   p_buflen = (fn_buf_len)  dlsym(lib, "NDL_DirectVideoGetRenderBufferLength");
    fn_flush     p_flush  = (fn_flush)    dlsym(lib, "NDL_DirectVideoFlushRenderBuffer");
    fn_err       p_err    = (fn_err)      dlsym(lib, "NDL_DirectMediaGetError");
    if (!p_init || !p_quit || !p_area || !p_load || !p_unload ||
        !p_play || !p_buflen || !p_flush) {
        dlclose(lib);
        return 1;
    }

    /* 1. Initialise the library. */
    if (p_init("com.example.ndltest", NULL) != 0) {
        fprintf(stderr, "init failed: %s\n", p_err ? p_err() : "?");
        dlclose(lib);
        return 1;
    }

    /* 2. Optional: declare foreground state (see Open points on requirement). */
    /* NDL_DirectMediaSetAppState(NDL_DIRECTMEDIA_APP_STATE_FOREGROUND); */

    /* 3. Define the video display area (1920x1080 at 0,0 as an example). */
    p_area(0, 0, 1920, 1080);

    /* 4. Describe the stream: H.264 video, no audio. */
    NDL_DIRECTMEDIA_DATA_INFO_T info;
    memset(&info, 0, sizeof(info));
    info.video.width  = 1920;
    info.video.height = 1080;
    info.video.type   = NDL_VIDEO_TYPE_H264;
    info.audio.type   = 0; /* zero-filled: no audio configured here */

    /* 5. Load the pipeline. */
    if (p_load(&info, on_load) != 0) {
        fprintf(stderr, "load failed: %s\n", p_err ? p_err() : "?");
        p_quit();
        dlclose(lib);
        return 1;
    }

    /* 6. Feed compressed buffers (one per submitted access unit).
     *    pts unit is not documented; 0 is used here only as a placeholder. */
    extern unsigned char *next_frame(unsigned int *size, long long *pts);
    for (;;) {
        unsigned int size = 0;
        long long pts = 0;
        unsigned char *buf = next_frame(&size, &pts);
        if (!buf) break;

        /* Back-pressure: query the render buffer length and wait until it is
         * below a high-water mark. The unit of *length is not documented. */
        int len = 0;
        if (p_buflen(&len) == 0) {
            /* TODO: compare len against threshold once unit is verified. */
        }

        if (p_play(buf, size, pts) != 0)
            fprintf(stderr, "play failed: %s\n", p_err ? p_err() : "?");
    }

    /* 7. On seek/discontinuity flush pending frames. */
    p_flush();

    /* 8. Tear down in reverse order. */
    p_unload();
    p_quit();
    dlclose(lib);
    return 0;
}
```

Notes on the sequence:

1. `NDL_DirectMediaInit` must come first and `NDL_DirectMediaQuit` last.
2. `NDL_DirectVideoSetArea` is called before `NDL_DirectMediaLoad`; the headers do not
   state whether it may also be called later.
3. `NDL_DirectMediaLoad` starts the pipeline; `NDL_DirectVideoPlay` is only valid while
   the pipeline is loaded.
4. `NDL_DirectMediaUnload` tears down the pipeline; `NDL_DirectMediaQuit` tears down the
   library. `NDL_DirectVideoSetHDRInfo`, `NDL_DirectVideoSetFrameDropThreshold` and
   `NDL_DirectVideoFlushRenderBuffer` can be called between load and unload.
5. The upstream sample (`samples/media/ndl/main.c`) in the same repository uses the
   **v1** API (`NDL_DirectVideoOpen` / `NDL_DirectVideoPlay(buf, size)` /
   `NDL_DirectVideoClose`), so it shows the window/app lifecycle (SDL fullscreen window,
   `NDL_DirectMediaInit(APPID, NULL)`, `NDL_DirectMediaQuit()` on exit) but is not a
   v2 call sequence.

## Open points / unverified

The headers do not document the following. This project must not assume values; they are
listed as open points to be verified empirically on a device:

1. **`pts` unit** in `NDL_DirectVideoPlay` (and `NDL_DirectAudioPlay`). The parameter is
   only named `pts` (`long long`); microseconds, nanoseconds, 90 kHz ticks or
   milliseconds are all plausible and none is stated.
2. **Render buffer length unit** returned by `NDL_DirectVideoGetRenderBufferLength`
   (`int *length`): bytes, frames or time are all possible; the header only says "length".
3. **`NDLMediaLoadCallback` arguments** `(int, long long, const char *)` are unnamed and
   undocumented: what the `int` event code values are, what the `long long` carries
   (pts? frame count? userdata?), what the `const char *` string is (type name? error?)
   and when the callback fires (buffer consumed? load done? EOS? error?).
4. **`ResourceReleased` callback**: the `const char *type` strings are undocumented;
   the sample passes `NULL`, so whether the callback is mandatory is unknown.
5. **`NDL_DirectVideoSetArea` units**: assumed pixels but not documented; behaviour with
   negative values, scaling, or whether it must precede `NDL_DirectMediaLoad` is unknown.
6. **`NDL_DirectVideoSetFrameDropThreshold`**: unit and valid range unknown.
7. **`NDL_DirectVideoFlushRenderBuffer`**: when it should be called (seek? stop?) and
   whether it blocks until the pipeline is empty is unknown.
8. **`NDL_DirectVideoSetHDRInfo` / `NDL_DIRECTVIDEO_HDR_INFO_T`**: encoding of primaries
   and white point (CIE xy in what fixed-point scale?), and luminance units (nits,
   fixed-point) are not documented.
9. **`unknown1` / `unknown2` fields** in the video, PCM and Opus structs: purpose and
   required values unknown; zero-filling is the only safe default but unverified.
10. **Codec bitstream format**: the headers only name `H264`, `H265`, `VP9`, `AV1`
    (`NDL_VIDEO_TYPE`) and, for v1 audio, mention ADTS for AAC. They do **not** state
    whether H.264 must be Annex-B (with SPS/PPS in-band) or avcC/Annex-B-out-of-band,
    whether extradata must be supplied in `NDL_DIRECTMEDIA_DATA_INFO_T` (there is no
    extradata field), nor whether SPS/PPS must be prepended to keyframes.
11. **Audio `padding[32]` union member**: whether it is only a size reserve or has a
    documented layout in some original header is unknown. Setting `audio.type = 0` for a
    video-only pipeline is assumed, not documented.
12. **App state / window requirements**: `NDL_DirectMediaSetAppState` exists with
    FOREGROUND/BACKGROUND, but the headers do not say whether the app must set
    FOREGROUND before `NDL_DirectMediaLoad`, nor whether a window (the upstream sample
    creates an SDL fullscreen window) is required for video output, nor what happens on
    background transition.
13. **`NDL_DirectMediaLoad` / `NDL_DirectMediaUnload` ordering and restrictions**:
    whether multiple loads are allowed, whether `NDL_DirectMediaUnload` may be called
    when load failed, and whether `NDL_DirectMediaQuit` is required after a failed init
    are undocumented.
14. **`NDL_DIRECTMEDIA_AUDIO_PCM_SAMPLE_RATE_NONE`**: header comment says the app will
    likely crash with value 0; avoid it.
15. **Threading**: the headers make no statement about which functions are safe to call
    from which threads, nor whether callbacks run on a library thread.
16. **Error strings**: format/content of `NDL_DirectMediaGetError` is unspecified; only
    that it returns a string.

## What public webOS projects report (status of the open points)

The following is what working NDL DirectMedia clients (webosbrew samples, ss4s / Moonlight, client-webos, hotaru-webos, WPE ports) report. It is not LG documentation and stays marked where it conflicts.

| Point | Status |
|---|---|
| `pts` unit | **Conflicting.** webosbrew/samples and the `hwmedia` crate pass microseconds; ss4s, client-webos, hotaru-webos and aurora-tv pass milliseconds. The project defaults to milliseconds (`media.webos.ndl.pts-microseconds=false`) and can switch to microseconds. |
| Render buffer length | Frame count (webos-userland header comment: "Frame count, not bytes"). Observed values 0-5; several projects see it stay at 0-1. |
| Load callback ids | Starfish `PF_EVENT_T` values: `0x16` LOADCOMPLETED, `0x1a` PLAYING, `0x17` UNLOADCOMPLETED, `0x12` INT_ERROR (number 600 = resource released by policy, 601 = no sub scaler), `0x13` STR_ERROR, `0x1c` ENDOFSTREAM (not delivered for buffer-fed streams), `0x31` displayed-frame counter. |
| `NDL_DirectMediaInit` | The v2 header declares `int NDL_DirectMediaInit(const char *app_id)` (one argument); the sample still passes a second callback argument. This project passes two arguments (`app_id` and a resource-released callback), which is harmless for a one-argument implementation. `app_id` is taken from the launcher's `APPID` environment variable. |
| Annex-B | All known clients feed Annex-B access units with start codes and prepend parameter sets to keyframes. AVCC acceptance is untested. |
| Limits | No limit in the header. ss4s queries `MRCGetMaxVideoResolution` from `libmedia-resource-calculator.so.1` (H.264/HEVC only); this project does the same for capability checks. Measured on a 2021 OLED (webOS 6.3.2): the call returns 1 (not 0) while filling the limits: codec 1 (Etc) 1920x1088@60, codec 2 (H.264, `1 << 1`) 4096x2304@60, codec 4 (HEVC, `1 << 2`) 7680x4320@60. The code therefore accepts the limits whenever they are filled. |
| Singleton | One video pipeline per process (`DirectMedia` is global state). A second stream has to fall back to software decoding. |
| Window | NDL writes to a hardware video plane behind the application window; the window needs a transparent rectangle above the plane. `wl_webos_foreign` is not required. Measured on webOS 6.3.2: from a plain SSH shell `NDL_DirectMediaInit` succeeds, `NDL_DirectMediaSetAppState(FOREGROUND)` returns -1 and `NDL_DirectMediaLoad` blocks - the pipeline needs the launched foreground app. |
| Flush | `NDL_DirectVideoFlushRenderBuffer` drops queued pictures; client-webos reports that flushing before LOADCOMPLETED or draining the queue mid-stream breaks NDL pacing. This project only flushes after LOADCOMPLETED. |

## Sources

- https://github.com/webosbrew/tv-native-apis - `libndl-media` headers
  (`NDL_directmedia.h`, `NDL_directmedia_common.h`, `NDL_directmedia_types.h`,
  `NDL_directmedia_v1.h`, `NDL_directmedia_v2.h`) and the sample
  `samples/media/ndl/main.c`. That repository is released into the public domain under
  the Unlicense. The prototypes and structures above are quoted verbatim from those
  headers; the prose is a paraphrase and not a copy of the header text.
- https://github.com/webosbrew/webos-userland - context on the webOS userland/NDL stack.

No local paths, IP addresses or private data.
