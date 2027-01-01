/*
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include "ndl_api.h"

#include <dlfcn.h>

#include <cstdlib>
#include <cstring>
#include <mutex>

namespace webos_ndl {
namespace {

const char* const kLibraryPaths[] = {
    "/usr/lib/libNDL_directmedia.so.1",
    "/usr/lib/libNDL_directmedia.so",
    "libNDL_directmedia.so.1",
};

template <typename T>
bool Resolve(void* handle, const char* name, T* out) {
  void* symbol = dlsym(handle, name);
  if (!symbol) {
    return false;
  }
  std::memcpy(out, &symbol, sizeof(void*));
  return true;
}

}  // namespace

NdlLibrary* NdlLibrary::Get() {
  static std::mutex mutex;
  static NdlLibrary* instance = nullptr;
  static bool tried = false;
  std::lock_guard<std::mutex> lock(mutex);
  if (!tried) {
    tried = true;
    NdlLibrary* library = new NdlLibrary();
    if (library->Load()) {
      instance = library;
    } else {
      delete library;
    }
  }
  return instance;
}

bool NdlLibrary::Load() {
  std::string candidates;
  const char* override_path = std::getenv("WEBOS_NDL_LIBRARY");

  if (override_path && *override_path) {
    candidates = override_path;
  } else {
    for (const char* path : kLibraryPaths) {
      if (!candidates.empty()) {
        candidates += ", ";
      }
      candidates += path;
    }
  }

  if (override_path && *override_path) {
    handle_ = dlopen(override_path, RTLD_NOW | RTLD_LOCAL);
    if (handle_) {
      path_ = override_path;
    } else {
      const char* reason = dlerror();
      error_ = std::string("dlopen(") + override_path + ") failed: " +
               (reason ? reason : "unknown error");
    }
  } else {
    for (const char* path : kLibraryPaths) {
      handle_ = dlopen(path, RTLD_NOW | RTLD_LOCAL);
      if (handle_) {
        path_ = path;
        break;
      }
    }
    if (!handle_) {
      error_ = "libNDL_directmedia.so.1 not found (tried " + candidates + ")";
    }
  }

  if (!handle_) {
    return false;
  }

  struct Required {
    const char* name;
    void* slot;
  };
  const Required required[] = {
      {"NDL_DirectMediaInit", &functions_.MediaInit},
      {"NDL_DirectMediaQuit", &functions_.MediaQuit},
      {"NDL_DirectMediaSetAppState", &functions_.MediaSetAppState},
      {"NDL_DirectMediaGetError", &functions_.MediaGetError},
      {"NDL_DirectMediaLoad", &functions_.MediaLoad},
      {"NDL_DirectMediaUnload", &functions_.MediaUnload},
      {"NDL_DirectVideoSetArea", &functions_.VideoSetArea},
      {"NDL_DirectVideoPlay", &functions_.VideoPlay},
      {"NDL_DirectVideoGetRenderBufferLength",
       &functions_.VideoGetRenderBufferLength},
      {"NDL_DirectVideoFlushRenderBuffer",
       &functions_.VideoFlushRenderBuffer},
      {"NDL_DirectVideoSetFrameDropThreshold",
       &functions_.VideoSetFrameDropThreshold},
  };
  for (const Required& symbol : required) {
    void* resolved = dlsym(handle_, symbol.name);
    if (!resolved) {
      error_ = std::string("symbol missing in ") + path_ + ": " + symbol.name;
      dlclose(handle_);
      handle_ = nullptr;
      path_.clear();
      return false;
    }
    std::memcpy(symbol.slot, &resolved, sizeof(void*));
  }

  /* Optional symbols; a missing one is not an error. */
  Resolve(handle_, "NDL_DirectMediaSetWindowId", &functions_.MediaSetWindowId);
  Resolve(handle_, "NDL_DirectVideoSetHDRInfo", &functions_.VideoSetHDRInfo);
  loaded_ = true;
  return loaded_;
}

std::string NdlLibrary::LastError() const {
  if (!functions_.MediaGetError) {
    return std::string();
  }
  const char* message = functions_.MediaGetError();
  return message ? std::string(message) : std::string();
}

bool QueryMaxVideoResolution(int video_type, NdlCodecLimits* out) {
  if (!out) {
    return false;
  }
  /* The calculator addresses codecs by bit, not by NdlVideoType. */
  int codec_bit = 0;
  switch (video_type) {
    case NDL_VIDEO_TYPE_H264:
      codec_bit = 1 << 1;
      break;
    case NDL_VIDEO_TYPE_H265:
      codec_bit = 1 << 2;
      break;
    default:
      return false;
  }

  using MaxResFn = int (*)(int, int*, int*, int*);
  /* Function-local static: the initialisation is thread-safe, the handle is
   * intentionally kept open for the lifetime of the process. */
  static const MaxResFn query = []() -> MaxResFn {
    void* handle = dlopen("libmedia-resource-calculator.so.1", RTLD_LAZY);
    if (!handle) {
      return nullptr;
    }
    MaxResFn function = nullptr;
    if (!Resolve(handle, "MRCGetMaxVideoResolution", &function)) {
      dlclose(handle);
      return nullptr;
    }
    return function;
  }();
  if (!query) {
    return false;
  }
  int width = 0;
  int height = 0;
  int framerate = 0;
  /* webOS 6.3.2 returns 1 instead of 0 while still filling the limits, so the
   * limits count whenever they are plausible. */
  query(codec_bit, &width, &height, &framerate);
  if (width <= 0 || height <= 0 || width > 16384 || height > 16384 ||
      framerate < 0 || framerate > 1000) {
    return false;
  }
  out->width = width;
  out->height = height;
  out->framerate = framerate;
  return true;
}

const char* VideoTypeName(int video_type) {
  switch (video_type) {
    case NDL_VIDEO_TYPE_H264:
      return "h264";
    case NDL_VIDEO_TYPE_H265:
      return "hevc";
    case NDL_VIDEO_TYPE_VP9:
      return "vp9";
    case NDL_VIDEO_TYPE_AV1:
      return "av1";
    default:
      return "unknown";
  }
}

int VideoTypeFromMime(const char* mime_type) {
  if (!mime_type) {
    return -1;
  }
  if (std::strcmp(mime_type, "video/avc") == 0 ||
      std::strcmp(mime_type, "video/mp4v-es") == 0) {
    return NDL_VIDEO_TYPE_H264;
  }
  if (std::strcmp(mime_type, "video/hevc") == 0 ||
      std::strcmp(mime_type, "video/h265") == 0) {
    return NDL_VIDEO_TYPE_H265;
  }
  if (std::strcmp(mime_type, "video/vp9") == 0) {
    return NDL_VIDEO_TYPE_VP9;
  }
  if (std::strcmp(mime_type, "video/av1") == 0) {
    return NDL_VIDEO_TYPE_AV1;
  }
  return -1;
}

}  // namespace webos_ndl
