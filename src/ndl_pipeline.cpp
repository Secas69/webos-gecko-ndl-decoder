/*
 * State machine around the NDL DirectMedia video pipeline.
 *
 * NDL DirectMedia is process-global state: one video pipeline per process.
 * NdlVideoPipeline therefore allows only one live instance at a time and routes
 * the NDL callbacks (which carry no user data pointer) to that instance.
 *
 * NDL delivers callbacks from its own threads and can still deliver them while
 * the pipeline is being torn down. The instance therefore lives in static
 * storage and its destructor first detaches the callback routing, then waits for
 * callbacks that are already in flight before it releases anything.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include "ndl_pipeline.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <new>
#include <thread>

namespace webos_ndl {
namespace {

std::atomic<NdlVideoPipeline*> g_active{nullptr};
/* Callbacks that entered a trampoline; the destructor waits until it is zero. */
std::atomic<int> g_callbacks{0};

/* Static storage: a late NDL callback must never touch freed memory. */
alignas(NdlVideoPipeline) unsigned char g_storage[sizeof(NdlVideoPipeline)];
std::atomic<bool> g_storage_busy{false};

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

/*
 * The counter is incremented before the instance pointer is read and the
 * destructor clears the pointer before it waits for the counter, so a callback
 * either sees a live instance or does nothing.
 */
void LoadCallbackTrampoline(int type, long long num, const char* str) {
  g_callbacks.fetch_add(1, std::memory_order_seq_cst);
  NdlVideoPipeline* pipeline = g_active.load(std::memory_order_seq_cst);
  if (pipeline) {
    pipeline->HandleLoadEvent(type, num, str);
  }
  g_callbacks.fetch_sub(1, std::memory_order_seq_cst);
}

void ResourceReleasedTrampoline(const char* type) {
  g_callbacks.fetch_add(1, std::memory_order_seq_cst);
  NdlVideoPipeline* pipeline = g_active.load(std::memory_order_seq_cst);
  if (pipeline) {
    pipeline->HandleResourceReleased(type);
  }
  g_callbacks.fetch_sub(1, std::memory_order_seq_cst);
}

}  // namespace

void DestroyPipelineInstance(NdlVideoPipeline* pipeline) {
  if (pipeline) {
    pipeline->~NdlVideoPipeline();
  }
  g_storage_busy.store(false, std::memory_order_release);
}

NdlVideoPipelinePtr NdlVideoPipeline::Create(NdlLibrary* library,
                                             PipelineListener* listener) {
  if (!library) {
    return NdlVideoPipelinePtr(nullptr, &DestroyPipelineInstance);
  }
  bool expected = false;
  if (!g_storage_busy.compare_exchange_strong(expected, true,
                                              std::memory_order_acq_rel)) {
    return NdlVideoPipelinePtr(nullptr, &DestroyPipelineInstance);
  }
  NdlVideoPipeline* pipeline =
      new (&g_storage) NdlVideoPipeline(library, listener);
  g_active.store(pipeline, std::memory_order_release);
  return NdlVideoPipelinePtr(pipeline, &DestroyPipelineInstance);
}

NdlVideoPipeline::NdlVideoPipeline(NdlLibrary* library,
                                   PipelineListener* listener)
    : library_(library), fn_(&library->fn()), listener_(listener) {}

bool NdlVideoPipeline::InUse() {
  return g_storage_busy.load(std::memory_order_acquire);
}

NdlVideoPipeline::~NdlVideoPipeline() {
  /* Unload while callbacks are still routed to this instance, so the pipeline
   * can still answer with UNLOADCOMPLETED. */
  Unload();
  /* Stop routing callbacks, then wait until every callback that may already
   * have read the pointer has left. */
  g_active.store(nullptr, std::memory_order_seq_cst);
  while (g_callbacks.load(std::memory_order_seq_cst) > 0) {
    std::this_thread::yield();
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    listener_ = nullptr;
  }
  if (initialized_) {
    fn_->MediaQuit();
    initialized_ = false;
  }
}

bool NdlVideoPipeline::Initialize(const std::string& app_id) {
  if (initialized_) {
    return true;
  }
  app_id_ = app_id;
  /* The shared v2 header declares a second argument (resource released
   * callback); a one-argument implementation ignores it. */
  if (fn_->MediaInit(app_id.c_str(), &ResourceReleasedTrampoline) != 0) {
    std::lock_guard<std::mutex> lock(mutex_);
    last_error_ = "NDL_DirectMediaInit failed: " + library_->LastError();
    return false;
  }
  initialized_ = true;
  fn_->MediaSetAppState(NDL_DIRECTMEDIA_APP_STATE_FOREGROUND);
  return true;
}

bool NdlVideoPipeline::Load(const PipelineConfig& config) {
  if (!initialized_) {
    std::lock_guard<std::mutex> lock(mutex_);
    last_error_ = "NDL_DirectMediaLoad: pipeline not initialized";
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    loaded_ = false;
    load_completed_ = false;
    playing_ = false;
    unloaded_ = false;
    end_of_stream_ = false;
    error_ = false;
    error_code_ = 0;
    error_message_.clear();
    last_pts_ = -1;
    pts_microseconds_ = config.pts_microseconds;
    feed_wait_ms_ = config.feed_wait_ms > 0 ? config.feed_wait_ms : 2000;
    load_wait_ms_ = config.load_wait_ms > 0 ? config.load_wait_ms : 5000;
    stats_ = PipelineStats();
  }

  NdlDirectMediaDataInfo info;
  std::memset(&info, 0, sizeof(info));
  info.video.width = config.width;
  info.video.height = config.height;
  info.video.type = config.video_type;

  if (fn_->MediaLoad(&info, &LoadCallbackTrampoline) != 0) {
    std::lock_guard<std::mutex> lock(mutex_);
    last_error_ = "NDL_DirectMediaLoad failed: " + library_->LastError();
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    loaded_ = true;
    condition_.notify_all();
  }

  if (config.drop_threshold_frames > 0) {
    fn_->VideoSetFrameDropThreshold(config.drop_threshold_frames);
  }
  return true;
}

bool NdlVideoPipeline::SetArea(int left, int top, int width, int height) {
  if (width <= 0 || height <= 0) {
    return false;
  }
  if (fn_->VideoSetArea(left, top, width, height) != 0) {
    const std::string error = library_->LastError();
    std::lock_guard<std::mutex> lock(mutex_);
    last_error_ = "NDL_DirectVideoSetArea failed: " + error;
    return false;
  }
  return true;
}

void NdlVideoPipeline::WaitForLoadCompleted() {
  std::unique_lock<std::mutex> lock(mutex_);
  if (!loaded_ || load_completed_ || error_) {
    return;
  }
  condition_.wait_for(lock, std::chrono::milliseconds(load_wait_ms_), [this] {
    return load_completed_ || error_ || !loaded_;
  });
}

FeedResult NdlVideoPipeline::Feed(const uint8_t* data, size_t size,
                                  int64_t pts_us) {
  if (!data || size == 0) {
    return FeedResult::kInvalidArgument;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!loaded_) {
      return FeedResult::kNotLoaded;
    }
    if (error_) {
      return FeedResult::kError;
    }
  }

  WaitForLoadCompleted();

  int64_t pts = 0;
  int feed_wait_ms = 2000;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (error_) {
      return FeedResult::kError;
    }
    pts = pts_microseconds_ ? pts_us : pts_us / 1000;
    if (pts <= last_pts_) {
      pts = last_pts_ + 1; /* NDL treats a backwards timestamp as a seek */
    }
    last_pts_ = pts;
    feed_wait_ms = feed_wait_ms_;
  }

  const int64_t deadline = NowMs() + feed_wait_ms;
  for (;;) {
    const int rc = fn_->VideoPlay(const_cast<uint8_t*>(data),
                                  static_cast<unsigned int>(size),
                                  static_cast<long long>(pts));
    if (rc == 0) {
      std::lock_guard<std::mutex> lock(mutex_);
      ++stats_.access_units_fed;
      stats_.bytes_fed += size;
      return FeedResult::kOk;
    }
    bool failed = false;
    bool still_loaded = true;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      ++stats_.access_units_retried;
      failed = error_;
      still_loaded = loaded_;
    }
    if (failed) {
      return FeedResult::kError;
    }
    if (!still_loaded) {
      return FeedResult::kNotLoaded;
    }
    if (NowMs() >= deadline) {
      const std::string error = library_->LastError();
      std::lock_guard<std::mutex> lock(mutex_);
      last_error_ = "NDL_DirectVideoPlay refused the access unit: " + error;
      return FeedResult::kRefused;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
}

bool NdlVideoPipeline::Flush() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    /* Flushing before LOADCOMPLETED, or draining the queue too eagerly, is
     * reported to break NDL pacing for the rest of the session. */
    if (!loaded_ || !load_completed_ || error_) {
      return false;
    }
    /* Gecko only flushes on seek or before shutdown, so the timeline restarts
     * and the monotonic PTS guard has to start over as well. */
    last_pts_ = -1;
  }
  return fn_->VideoFlushRenderBuffer() == 0;
}

int NdlVideoPipeline::QueueLength() {
  int length = 0;
  if (fn_->VideoGetRenderBufferLength(&length) != 0) {
    return -1;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  stats_.last_queue_length = length;
  if (length > stats_.max_queue_length) {
    stats_.max_queue_length = length;
  }
  return length;
}

bool NdlVideoPipeline::WaitForQueueDrained(int timeout_ms) {
  const int64_t deadline = NowMs() + (timeout_ms > 0 ? timeout_ms : 0);
  for (;;) {
    const int length = QueueLength();
    if (length == 0) {
      return true;
    }
    if (NowMs() >= deadline) {
      return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
}

bool NdlVideoPipeline::SetAppState(int state) {
  return fn_->MediaSetAppState(state) == 0;
}

void NdlVideoPipeline::Unload() {
  bool do_unload = false;
  bool wait_for_event = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    do_unload = loaded_;
    wait_for_event = loaded_ && load_completed_ && !unloaded_;
    loaded_ = false;
    load_completed_ = false;
    condition_.notify_all();
  }
  if (!do_unload) {
    return;
  }
  fn_->MediaUnload();
  if (wait_for_event) {
    /* Give the pipeline a moment to confirm the unload before MediaQuit. */
    std::unique_lock<std::mutex> lock(mutex_);
    condition_.wait_for(lock, std::chrono::milliseconds(500),
                        [this] { return unloaded_; });
  }
}

bool NdlVideoPipeline::initialized() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return initialized_;
}

bool NdlVideoPipeline::loaded() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return loaded_;
}

bool NdlVideoPipeline::load_completed() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return load_completed_;
}

bool NdlVideoPipeline::has_error() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return error_;
}

int NdlVideoPipeline::error_code() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return error_code_;
}

std::string NdlVideoPipeline::error_message() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return error_message_;
}

std::string NdlVideoPipeline::last_error() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return last_error_;
}

PipelineStats NdlVideoPipeline::Stats() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return stats_;
}

int64_t NdlVideoPipeline::last_pts() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return last_pts_;
}

void NdlVideoPipeline::HandleLoadEvent(int type, long long num,
                                       const char* str) {
  PipelineListener* listener = nullptr;
  std::string error_message;
  int error_code = 0;
  bool report_error = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    ++stats_.callback_events;
    switch (type) {
      case NDL_EVENT_LOADCOMPLETED:
        load_completed_ = true;
        condition_.notify_all();
        break;
      case NDL_EVENT_PLAYING:
        playing_ = true;
        break;
      case NDL_EVENT_PAUSED:
        playing_ = false;
        break;
      case NDL_EVENT_UNLOADCOMPLETED:
        unloaded_ = true;
        condition_.notify_all();
        break;
      case NDL_EVENT_ENDOFSTREAM:
        end_of_stream_ = true;
        break;
      case NDL_EVENT_FRAMES_SHOWN:
        if (num > 0) {
          stats_.frames_shown += static_cast<unsigned long long>(num);
        }
        break;
      case NDL_EVENT_INT_ERROR:
        error_ = true;
        error_code_ = static_cast<int>(num);
        error_message = "NDL pipeline error " + std::to_string(num);
        if (str && *str) {
          error_message += ": ";
          error_message += str;
        }
        error_code = error_code_;
        report_error = true;
        condition_.notify_all();
        break;
      case NDL_EVENT_STR_ERROR:
        error_ = true;
        error_message = "NDL pipeline error";
        if (str && *str) {
          error_message += ": ";
          error_message += str;
        }
        error_code = error_code_;
        report_error = true;
        condition_.notify_all();
        break;
      default:
        break;
    }
    listener = listener_;
  }

  if (listener) {
    listener->OnPipelineEvent(type, num, str);
    if (report_error) {
      listener->OnPipelineError(error_code, error_message);
    }
  }
}

void NdlVideoPipeline::HandleResourceReleased(const char* type) {
  PipelineListener* listener = nullptr;
  std::string message = "NDL media resource released";
  if (type && *type) {
    message += " (";
    message += type;
    message += ")";
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    error_ = true;
    error_code_ = NDL_ERROR_RESOURCE_RELEASED;
    error_message_ = message;
    listener = listener_;
    condition_.notify_all();
  }
  if (listener) {
    listener->OnPipelineError(NDL_ERROR_RESOURCE_RELEASED, message);
  }
}

}  // namespace webos_ndl
