/*
 * NDL DirectMedia ABI declarations (API version 2, webOS 5 and later).
 *
 * Self-contained copy of the types and function prototypes that
 * libNDL_directmedia.so.1 exports. Layouts follow the reverse-engineered public
 * headers (webosbrew/tv-native-apis, libndl-media/include/NDL_directmedia_*.h)
 * and are plain C so that the same header works in C and C++.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef WEBOS_NDL_ABI_H_
#define WEBOS_NDL_ABI_H_

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --- callbacks ----------------------------------------------------------- */

/* Called when the TV takes the media resources away from the application. */
typedef void (*NdlResourceReleased)(const char* type);

/*
 * Pipeline event callback of NDL_DirectMediaLoad().
 * type: Starfish pipeline event id (0x16 LOADCOMPLETED, 0x1a PLAYING,
 *       0x17 UNLOADCOMPLETED, 0x12 INT_ERROR, 0x13 STR_ERROR, ...)
 * num:  event specific number (frame count for 0x31, error code for 0x12)
 * str:  event specific string, may be NULL
 */
typedef void (*NdlLoadCallback)(int type, long long num, const char* str);

/* --- enums --------------------------------------------------------------- */

typedef enum NdlVideoType {
  NDL_VIDEO_TYPE_H264 = 1,
  NDL_VIDEO_TYPE_H265 = 2,
  NDL_VIDEO_TYPE_VP9 = 3,
  NDL_VIDEO_TYPE_AV1 = 4,
} NdlVideoType;

typedef enum NdlAudioType {
  NDL_AUDIO_TYPE_PCM = 1,
  NDL_AUDIO_TYPE_MP3 = 2,
  NDL_AUDIO_TYPE_OPUS = 3,
} NdlAudioType;

typedef enum NdlAppState {
  NDL_DIRECTMEDIA_APP_STATE_FOREGROUND = 0,
  NDL_DIRECTMEDIA_APP_STATE_BACKGROUND = 1,
} NdlAppState;

/* --- structs ------------------------------------------------------------- */

typedef struct NdlDirectMediaVideoInfo {
  int width;
  int height;
  int type;     /* NdlVideoType */
  int unknown1;
} NdlDirectMediaVideoInfo;

/* Audio part of the load info; unused (zeroed) for video-only loads. */
typedef struct NdlDirectMediaDataInfo {
  NdlDirectMediaVideoInfo video;
  union {
    int type; /* NdlAudioType */
    double opus_sample_rate; /* keeps the union 8-byte aligned */
    char padding[32];
  } audio;
} NdlDirectMediaDataInfo;

/* --- function prototypes ------------------------------------------------- */

int NDL_DirectMediaInit(const char* app_id, NdlResourceReleased cb);
int NDL_DirectMediaQuit(void);
int NDL_DirectMediaSetAppState(int state);
const char* NDL_DirectMediaGetError(void);

int NDL_DirectMediaLoad(NdlDirectMediaDataInfo* info, NdlLoadCallback callback);
int NDL_DirectMediaUnload(void);
int NDL_DirectMediaSetWindowId(const char* window_id); /* optional */

int NDL_DirectVideoSetArea(int left, int top, int width, int height);
int NDL_DirectVideoPlay(void* buffer, unsigned int size, long long pts);
int NDL_DirectVideoGetRenderBufferLength(int* length);
int NDL_DirectVideoFlushRenderBuffer(void);
int NDL_DirectVideoSetFrameDropThreshold(int threshold);
int NDL_DirectVideoSetHDRInfo(int display_primaries_x0,
                              int display_primaries_y0,
                              int display_primaries_x1,
                              int display_primaries_y1,
                              int display_primaries_x2,
                              int display_primaries_y2,
                              int white_point_x,
                              int white_point_y,
                              int max_display_mastering_luminance,
                              int min_display_mastering_luminance,
                              int max_content_light_level,
                              int max_pic_average_light_level);

/* Pipeline event ids delivered to NdlLoadCallback. */
#define NDL_EVENT_FRAMEREADY 0x00
#define NDL_EVENT_INT_ERROR 0x12
#define NDL_EVENT_STR_ERROR 0x13
#define NDL_EVENT_LOADCOMPLETED 0x16
#define NDL_EVENT_UNLOADCOMPLETED 0x17
#define NDL_EVENT_PLAYING 0x1a
#define NDL_EVENT_PAUSED 0x1b
#define NDL_EVENT_ENDOFSTREAM 0x1c
#define NDL_EVENT_NEED_DATA 0x26
#define NDL_EVENT_ENOUGH_DATA 0x27
#define NDL_EVENT_BUFFERFULL 0x2d
#define NDL_EVENT_BUFFERLOW 0x2e
#define NDL_EVENT_DROPPED_FRAME 0x30
#define NDL_EVENT_FRAMES_SHOWN 0x31

/* Error code 0x12 carries one of these numbers. */
#define NDL_ERROR_RESOURCE_RELEASED 600
#define NDL_ERROR_SUB_SCALER 601

#ifdef __cplusplus
}
#endif

#endif /* WEBOS_NDL_ABI_H_ */
