/*
 * Scriptable stand-in for libNDL_directmedia.so.1, used by the host tests.
 * Build with -fPIC -shared and point WEBOS_NDL_LIBRARY at the result.
 *
 * Environment knobs:
 *   FAKE_NDL_INIT_RC            return value of NDL_DirectMediaInit (default 0)
 *   FAKE_NDL_LOAD_RC            return value of NDL_DirectMediaLoad (default 0)
 *   FAKE_NDL_PLAY_REFUSE_FIRST  refuse this many NDL_DirectVideoPlay calls
 *   FAKE_NDL_PLAY_ALWAYS_REFUSE refuse every NDL_DirectVideoPlay call
 *   FAKE_NDL_ERROR_AFTER_PLAYS  deliver 0x12 error 600 after this many plays
 *   FAKE_NDL_LOAD_DELAY_MS      delay the LOADCOMPLETED event (0 = immediate)
 *   FAKE_NDL_NEVER_LOADCOMPLETE never send LOADCOMPLETED
 *   FAKE_NDL_ERROR_TEXT         last error string returned by GetError
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/ndl_abi.h"

#define MAX_PLAY 4096

static NdlLoadCallback g_callback;
static int g_play_count;
static int g_refused;
static long long g_pts[MAX_PLAY];
static unsigned int g_sizes[MAX_PLAY];
static bool g_initialized;
static bool g_loaded;
static int g_queue_length;
static int g_area[4];
static int g_threshold = -1;
static int g_app_state = -1;
static char g_app_id[128];
static char g_last_error[256] = "";
static int g_unload_count;
static int g_quit_count;

static int env_int(const char* name, int fallback) {
  const char* value = getenv(name);
  if (!value || !*value) {
    return fallback;
  }
  return atoi(value);
}

/* Test helpers. */
void fake_ndl_reset(void) {
  g_play_count = 0;
  g_refused = 0;
  g_queue_length = 0;
  g_threshold = -1;
  g_app_state = -1;
  g_unload_count = 0;
  g_quit_count = 0;
  g_last_error[0] = '\0';
  memset(g_pts, 0, sizeof(g_pts));
  memset(g_sizes, 0, sizeof(g_sizes));
  memset(g_area, 0, sizeof(g_area));
}
int fake_ndl_play_count(void) { return g_play_count; }
long long fake_ndl_pts(int index) { return g_pts[index]; }
unsigned int fake_ndl_size(int index) { return g_sizes[index]; }
int fake_ndl_refused_count(void) { return g_refused; }
int fake_ndl_unload_count(void) { return g_unload_count; }
int fake_ndl_quit_count(void) { return g_quit_count; }
int fake_ndl_threshold(void) { return g_threshold; }
int fake_ndl_app_state(void) { return g_app_state; }
int fake_ndl_area(int index) { return g_area[index]; }
const char* fake_ndl_app_id(void) { return g_app_id; }
bool fake_ndl_initialized(void) { return g_initialized; }
void fake_ndl_set_queue_length(int length) { g_queue_length = length; }

static void* load_completed_thread(void* argument) {
  int delay = (int)(long)argument;
  if (delay > 0) {
    usleep((useconds_t)delay * 1000);
  }
  if (g_callback) {
    g_callback(0x16, 0, "LOADCOMPLETED");
  }
  return NULL;
}

int NDL_DirectMediaInit(const char* app_id, NdlResourceReleased cb) {
  (void)cb;
  snprintf(g_app_id, sizeof(g_app_id), "%s", app_id ? app_id : "(null)");
  int rc = env_int("FAKE_NDL_INIT_RC", 0);
  if (rc != 0) {
    snprintf(g_last_error, sizeof(g_last_error), "fake init failure");
    return rc;
  }
  g_initialized = true;
  return 0;
}

int NDL_DirectMediaQuit(void) {
  g_quit_count++;
  g_initialized = false;
  return 0;
}

int NDL_DirectMediaSetAppState(int state) {
  g_app_state = state;
  return 0;
}

const char* NDL_DirectMediaGetError(void) {
  const char* text = getenv("FAKE_NDL_ERROR_TEXT");
  if (text && *text) {
    snprintf(g_last_error, sizeof(g_last_error), "%s", text);
  }
  return g_last_error;
}

int NDL_DirectMediaLoad(NdlDirectMediaDataInfo* info, NdlLoadCallback callback) {
  int rc = env_int("FAKE_NDL_LOAD_RC", 0);
  if (rc != 0) {
    snprintf(g_last_error, sizeof(g_last_error), "fake load failure");
    return rc;
  }
  if (!info || info->video.width <= 0 || info->video.height <= 0 ||
      info->video.type < 1 || info->video.type > 4) {
    snprintf(g_last_error, sizeof(g_last_error), "invalid load info");
    return -1;
  }
  g_callback = callback;
  g_loaded = true;

  if (!env_int("FAKE_NDL_NEVER_LOADCOMPLETE", 0)) {
    int delay = env_int("FAKE_NDL_LOAD_DELAY_MS", 0);
    if (delay <= 0) {
      if (g_callback) {
        g_callback(0x16, 0, "LOADCOMPLETED");
        g_callback(0x1a, 0, "PLAYING");
      }
    } else {
      pthread_t thread;
      if (pthread_create(&thread, NULL, load_completed_thread,
                         (void*)(long)delay) == 0) {
        pthread_detach(thread);
      }
    }
  }
  return 0;
}

int NDL_DirectMediaUnload(void) {
  if (!g_loaded) {
    return -1;
  }
  g_unload_count++;
  g_loaded = false;
  if (g_callback) {
    g_callback(0x17, 0, "UNLOADCOMPLETED");
  }
  g_callback = NULL;
  return 0;
}

int NDL_DirectMediaSetWindowId(const char* window_id) {
  (void)window_id;
  return 0;
}

int NDL_DirectVideoSetArea(int left, int top, int width, int height) {
  g_area[0] = left;
  g_area[1] = top;
  g_area[2] = width;
  g_area[3] = height;
  return 0;
}

int NDL_DirectVideoPlay(void* buffer, unsigned int size, long long pts) {
  if (!g_loaded) {
    snprintf(g_last_error, sizeof(g_last_error), "not loaded");
    return -1;
  }
  if (!buffer || size == 0) {
    snprintf(g_last_error, sizeof(g_last_error), "empty buffer");
    return -1;
  }
  if (env_int("FAKE_NDL_PLAY_ALWAYS_REFUSE", 0) ||
      g_refused < env_int("FAKE_NDL_PLAY_REFUSE_FIRST", 0)) {
    g_refused++;
    snprintf(g_last_error, sizeof(g_last_error), "buffer full");
    return -1;
  }
  int index = g_play_count % MAX_PLAY;
  g_pts[index] = pts;
  g_sizes[index] = size;
  g_play_count++;

  int error_after = env_int("FAKE_NDL_ERROR_AFTER_PLAYS", 0);
  if (error_after > 0 && g_play_count == error_after && g_callback) {
    g_callback(0x12, 600, "resource is released by policy action");
  }
  return 0;
}

int NDL_DirectVideoGetRenderBufferLength(int* length) {
  if (!length) {
    return -1;
  }
  *length = g_queue_length;
  return 0;
}

int NDL_DirectVideoFlushRenderBuffer(void) {
  g_queue_length = 0;
  return 0;
}

int NDL_DirectVideoSetFrameDropThreshold(int threshold) {
  g_threshold = threshold;
  return 0;
}

int NDL_DirectVideoSetHDRInfo(int a, int b, int c, int d, int e, int f, int g,
                              int h, int i, int j, int k, int l) {
  (void)a, (void)b, (void)c, (void)d, (void)e, (void)f;
  (void)g, (void)h, (void)i, (void)j, (void)k, (void)l;
  return 0;
}
