/*
 * Dynamic binding to libNDL_directmedia.so.1 and optional runtime capability
 * queries.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef WEBOS_NDL_API_H_
#define WEBOS_NDL_API_H_

#include <string>

#include "ndl_abi.h"

namespace webos_ndl {

/* Resolved NDL entry points. Required ones are non-null once Get() succeeded. */
struct NdlFunctions {
  int (*MediaInit)(const char* app_id, NdlResourceReleased cb) = nullptr;
  int (*MediaQuit)() = nullptr;
  int (*MediaSetAppState)(int state) = nullptr;
  const char* (*MediaGetError)() = nullptr;
  int (*MediaLoad)(NdlDirectMediaDataInfo* info, NdlLoadCallback cb) = nullptr;
  int (*MediaUnload)() = nullptr;
  int (*VideoSetArea)(int left, int top, int width, int height) = nullptr;
  int (*VideoPlay)(void* buffer, unsigned int size, long long pts) = nullptr;
  int (*VideoGetRenderBufferLength)(int* length) = nullptr;
  int (*VideoFlushRenderBuffer)() = nullptr;
  int (*VideoSetFrameDropThreshold)(int threshold) = nullptr;

  /* Optional: absent on some webOS versions. */
  int (*MediaSetWindowId)(const char* window_id) = nullptr;
  int (*VideoSetHDRInfo)(int, int, int, int, int, int, int, int, int, int,
                         int, int) = nullptr;

  bool has_window_id() const { return MediaSetWindowId != nullptr; }
  bool has_hdr_info() const { return VideoSetHDRInfo != nullptr; }
};

/*
 * Process-wide NDL library. NDL DirectMedia is global state (one video and one
 * audio pipeline per process), so the library is loaded exactly once.
 */
class NdlLibrary {
 public:
  /* Returns the loaded library, or nullptr when NDL is not available. */
  static NdlLibrary* Get();

  const NdlFunctions& fn() const { return functions_; }
  const std::string& path() const { return path_; }
  const std::string& error() const { return error_; }

  /* Human readable last NDL error (NDL_DirectMediaGetError), never null. */
  std::string LastError() const;

 private:
  NdlLibrary() = default;
  bool Load();

  void* handle_ = nullptr;
  NdlFunctions functions_;
  std::string path_;
  std::string error_;
  bool loaded_ = false;
};

struct NdlCodecLimits {
  int width = 0;
  int height = 0;
  int framerate = 0;
};

/*
 * Asks the TV's media resource calculator for the decoder limits of a codec.
 * Returns false when the library or the codec query is unavailable.
 */
bool QueryMaxVideoResolution(int video_type, NdlCodecLimits* out);

/* Codec helpers. */
const char* VideoTypeName(int video_type);
int VideoTypeFromMime(const char* mime_type); /* -1 when unknown */

}  // namespace webos_ndl

#endif /* WEBOS_NDL_API_H_ */
