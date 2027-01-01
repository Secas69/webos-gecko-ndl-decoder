/*
 * State machine around the NDL DirectMedia video pipeline.
 *
 * NDL DirectMedia is process-global state: one video pipeline per process.
 * NdlVideoPipeline therefore allows only one instance at a time and routes the
 * NDL callbacks (which have no user data pointer) to that instance.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef WEBOS_NDL_PIPELINE_H_
#define WEBOS_NDL_PIPELINE_H_

#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "ndl_abi.h"
#include "ndl_api.h"

namespace webos_ndl {

struct PipelineConfig {
  int video_type = NDL_VIDEO_TYPE_H264;
  int width = 0;
  int height = 0;
  int frame_rate = 0; /* frames per second, 0 when unknown */
  /* > 0: pass to NDL_DirectVideoSetFrameDropThreshold (render queue frames). */
  int drop_threshold_frames = 0;
  /* Unit of the pts argument of NDL_DirectVideoPlay. See docs/ndl-api.md. */
  bool pts_microseconds = false;
  /* How long a refused NDL_DirectVideoPlay is retried, in milliseconds. */
  int feed_wait_ms = 2000;
  /* How long the first feed waits for LOADCOMPLETED, in milliseconds. */
  int load_wait_ms = 5000;
};

struct PipelineStats {
  unsigned long long access_units_fed = 0;
  unsigned long long access_units_retried = 0;
  unsigned long long bytes_fed = 0;
  unsigned long long frames_shown = 0; /* sum of the 0x31 frame counter */
  unsigned long long callback_events = 0;
  int last_queue_length = 0;
  int max_queue_length = 0;
};

class PipelineListener {
 public:
  virtual ~PipelineListener() = default;
  /* Called from an NDL thread for every pipeline callback event. */
  virtual void OnPipelineEvent(int, long long, const char*) {}
  /* Called from an NDL thread when the pipeline reports an error. */
  virtual void OnPipelineError(int, const std::string&) {}
};

enum class FeedResult {
  kOk,
  kInvalidArgument, /* null data or zero size */
  kNotLoaded,       /* Load() was not called or failed */
  kRefused,         /* NDL kept refusing the access unit until the deadline */
  kError,           /* pipeline reported an error */
};

class NdlVideoPipeline;
using NdlVideoPipelineDeleter = void (*)(NdlVideoPipeline*);
using NdlVideoPipelinePtr = std::unique_ptr<NdlVideoPipeline, NdlVideoPipelineDeleter>;

class NdlVideoPipeline final {
 public:
  /* Returns null when another pipeline already owns the process singleton. */
  static NdlVideoPipelinePtr Create(NdlLibrary* library,
                                    PipelineListener* listener);

  /* True while some pipeline instance owns the process singleton. */
  static bool InUse();
  ~NdlVideoPipeline();

  NdlVideoPipeline(const NdlVideoPipeline&) = delete;
  NdlVideoPipeline& operator=(const NdlVideoPipeline&) = delete;

  /*
   * NDL_DirectMediaInit() plus foreground app state. Must be called before
   * Load(). app_id should be the application id of the running webOS app
   * ($APPID); NDL refuses to play without a plausible value.
   */
  bool Initialize(const std::string& app_id);

  /* NDL_DirectMediaLoad() for a video-only pipeline. */
  bool Load(const PipelineConfig& config);

  bool SetArea(int left, int top, int width, int height);

  /*
   * Hands one Annex-B access unit to NDL_DirectVideoPlay(). pts_us is the
   * presentation time in microseconds; it is converted to the unit configured
   * in PipelineConfig and made strictly monotonic.
   */
  FeedResult Feed(const uint8_t* data, size_t size, int64_t pts_us);

  /* Drops queued pictures (NDL_DirectVideoFlushRenderBuffer). */
  bool Flush();

  /* NDL_DirectVideoGetRenderBufferLength(): frames waiting in NDL. */
  int QueueLength();

  /* Polls QueueLength() until it reaches zero or timeout_ms elapsed. */
  bool WaitForQueueDrained(int timeout_ms);

  /* NDL_DirectMediaSetAppState(); switches the pipeline to background. */
  bool SetAppState(int state);

  /* NDL_DirectMediaUnload(); safe to call repeatedly. */
  void Unload();

  bool initialized() const;
  bool loaded() const;
  bool load_completed() const;
  bool has_error() const;
  int error_code() const;
  std::string error_message() const;
  std::string last_error() const;
  PipelineStats Stats() const;
  int64_t last_pts() const;

  /* Entry points for the NDL callback trampolines (no user data pointer). */
  void HandleLoadEvent(int type, long long num, const char* str);
  void HandleResourceReleased(const char* type);

 private:
  NdlVideoPipeline(NdlLibrary* library, PipelineListener* listener);

  void WaitForLoadCompleted();

  NdlLibrary* library_;
  const NdlFunctions* fn_;
  PipelineListener* listener_;

  mutable std::mutex mutex_;
  std::condition_variable condition_;

  bool initialized_ = false;
  bool loaded_ = false;
  bool load_completed_ = false;
  bool playing_ = false;
  bool unloaded_ = false;
  bool end_of_stream_ = false;
  bool error_ = false;
  int error_code_ = 0;
  std::string error_message_;
  std::string last_error_;
  std::string app_id_;
  bool pts_microseconds_ = false;
  int feed_wait_ms_ = 2000;
  int load_wait_ms_ = 5000;
  int64_t last_pts_ = -1;
  PipelineStats stats_;
};

}  // namespace webos_ndl

#endif /* WEBOS_NDL_PIPELINE_H_ */
