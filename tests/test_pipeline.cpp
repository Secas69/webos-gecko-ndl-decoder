/*
 * Tests for the NDL pipeline state machine against the fake NDL library.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include <dlfcn.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "../src/ndl_pipeline.h"
#include "test_harness.h"

using webos_ndl::FeedResult;
using webos_ndl::NdlLibrary;
using webos_ndl::NdlVideoPipeline;
using webos_ndl::PipelineConfig;
using webos_ndl::PipelineListener;

namespace {

/* Observation functions of the fake library, resolved at runtime. */
struct Fake {
  void (*reset)() = nullptr;
  int (*play_count)() = nullptr;
  long long (*pts)(int) = nullptr;
  int (*refused_count)() = nullptr;
  int (*unload_count)() = nullptr;
  int (*quit_count)() = nullptr;
  int (*threshold)() = nullptr;
  int (*app_state)() = nullptr;
  int (*area)(int) = nullptr;
  const char* (*app_id)() = nullptr;
  void (*set_queue_length)(int) = nullptr;
  bool ok = false;
};

template <typename T>
void Bind(void* handle, const char* name, T* out) {
  void* symbol = dlsym(handle, name);
  if (symbol) {
    std::memcpy(out, &symbol, sizeof(void*));
  }
}

Fake& GetFake() {
  static Fake fake;
  static bool tried = false;
  if (!tried) {
    tried = true;
    void* handle = dlopen(FAKE_NDL_PATH, RTLD_NOW | RTLD_GLOBAL);
    if (!handle) {
      std::fprintf(stderr, "cannot dlopen fake library: %s\n", dlerror());
      return fake;
    }
    Bind(handle, "fake_ndl_reset", &fake.reset);
    Bind(handle, "fake_ndl_play_count", &fake.play_count);
    Bind(handle, "fake_ndl_pts", &fake.pts);
    Bind(handle, "fake_ndl_refused_count", &fake.refused_count);
    Bind(handle, "fake_ndl_unload_count", &fake.unload_count);
    Bind(handle, "fake_ndl_quit_count", &fake.quit_count);
    Bind(handle, "fake_ndl_threshold", &fake.threshold);
    Bind(handle, "fake_ndl_app_state", &fake.app_state);
    Bind(handle, "fake_ndl_area", &fake.area);
    Bind(handle, "fake_ndl_app_id", &fake.app_id);
    Bind(handle, "fake_ndl_set_queue_length", &fake.set_queue_length);
    fake.ok = fake.reset && fake.play_count && fake.pts && fake.refused_count &&
              fake.unload_count && fake.quit_count && fake.threshold &&
              fake.app_state && fake.area && fake.app_id &&
              fake.set_queue_length;
  }
  return fake;
}

class RecordingListener : public PipelineListener {
 public:
  struct Event {
    int type;
    long long num;
    std::string str;
  };

  void OnPipelineEvent(int type, long long num, const char* str) override {
    std::lock_guard<std::mutex> lock(mutex_);
    events_.push_back(Event{type, num, str ? str : ""});
  }
  void OnPipelineError(int code, const std::string& message) override {
    std::lock_guard<std::mutex> lock(mutex_);
    errors_.push_back({code, message});
  }
  size_t EventCount() {
    std::lock_guard<std::mutex> lock(mutex_);
    return events_.size();
  }
  size_t ErrorCount() {
    std::lock_guard<std::mutex> lock(mutex_);
    return errors_.size();
  }
  int LastErrorCode() {
    std::lock_guard<std::mutex> lock(mutex_);
    return errors_.empty() ? 0 : errors_.back().first;
  }
  std::string LastErrorMessage() {
    std::lock_guard<std::mutex> lock(mutex_);
    return errors_.empty() ? std::string() : errors_.back().second;
  }
  bool HasEvent(int type) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const Event& event : events_) {
      if (event.type == type) {
        return true;
      }
    }
    return false;
  }

 private:
  std::mutex mutex_;
  std::vector<Event> events_;
  std::vector<std::pair<int, std::string>> errors_;
};

const uint8_t kAu[] = {0, 0, 0, 1, 0x65, 0x88, 0x84, 0x21};
const size_t kAuSize = sizeof(kAu);

PipelineConfig DefaultConfig() {
  PipelineConfig config;
  config.video_type = NDL_VIDEO_TYPE_H264;
  config.width = 1920;
  config.height = 1080;
  config.frame_rate = 25;
  config.feed_wait_ms = 200;
  config.load_wait_ms = 2000;
  return config;
}

void ClearEnvironment() {
  unsetenv("FAKE_NDL_INIT_RC");
  unsetenv("FAKE_NDL_LOAD_RC");
  unsetenv("FAKE_NDL_PLAY_REFUSE_FIRST");
  unsetenv("FAKE_NDL_PLAY_ALWAYS_REFUSE");
  unsetenv("FAKE_NDL_ERROR_AFTER_PLAYS");
  unsetenv("FAKE_NDL_LOAD_DELAY_MS");
  unsetenv("FAKE_NDL_NEVER_LOADCOMPLETE");
  unsetenv("FAKE_NDL_ERROR_TEXT");
}

void TestBasicFlow() {
  Fake& fake = GetFake();
  fake.reset();
  RecordingListener listener;
  NdlLibrary* library = NdlLibrary::Get();
  CHECK(library != nullptr);
  if (!library) {
    return;
  }

  webos_ndl::NdlVideoPipelinePtr pipeline =
      NdlVideoPipeline::Create(library, &listener);
  CHECK(pipeline != nullptr);
  if (!pipeline) {
    return;
  }
  CHECK(pipeline->Initialize("com.example.test"));
  CHECK_EQ(std::string(fake.app_id()), std::string("com.example.test"));
  CHECK_EQ(fake.app_state(), static_cast<int>(NDL_DIRECTMEDIA_APP_STATE_FOREGROUND));

  PipelineConfig config = DefaultConfig();
  config.drop_threshold_frames = 3;
  CHECK(pipeline->Load(config));
  CHECK_EQ(fake.threshold(), 3);
  CHECK(pipeline->loaded());
  CHECK(pipeline->load_completed());
  CHECK(listener.HasEvent(NDL_EVENT_LOADCOMPLETED));
  CHECK(listener.HasEvent(NDL_EVENT_PLAYING));

  CHECK(pipeline->SetArea(0, 0, 1920, 1080));
  CHECK_EQ(fake.area(2), 1920);
  CHECK(!pipeline->SetArea(0, 0, 0, 1080));

  CHECK(pipeline->Feed(kAu, kAuSize, 0) == FeedResult::kOk);
  CHECK(pipeline->Feed(kAu, kAuSize, 40000) == FeedResult::kOk);
  CHECK(pipeline->Feed(kAu, kAuSize, 80000) == FeedResult::kOk);
  CHECK_EQ(fake.play_count(), 3);
  CHECK_EQ(fake.pts(0), 0);
  CHECK_EQ(fake.pts(1), 40);
  CHECK_EQ(fake.pts(2), 80);

  const webos_ndl::PipelineStats stats = pipeline->Stats();
  CHECK_EQ(stats.access_units_fed, 3ULL);
  CHECK_EQ(stats.bytes_fed, static_cast<unsigned long long>(3 * kAuSize));
  CHECK_EQ(stats.callback_events, 2ULL);

  /* Flush restarts the timeline: a lower timestamp is accepted again and is
   * not clamped to last_pts + 1. */
  CHECK(pipeline->Flush());
  CHECK(pipeline->Feed(kAu, kAuSize, 10000) == FeedResult::kOk);
  CHECK_EQ(fake.pts(3), 10);

  CHECK_EQ(pipeline->QueueLength(), 0);
  CHECK(pipeline->Feed(nullptr, 0, 0) == FeedResult::kInvalidArgument);

  fake.reset();
  pipeline.reset();
  CHECK_EQ(fake.unload_count(), 1);
  CHECK_EQ(fake.quit_count(), 1);
}

void TestPtsMonotonic() {
  Fake& fake = GetFake();
  fake.reset();
  NdlLibrary* library = NdlLibrary::Get();
  RecordingListener listener;
  webos_ndl::NdlVideoPipelinePtr pipeline =
      NdlVideoPipeline::Create(library, &listener);
  CHECK(pipeline != nullptr);
  if (!pipeline) {
    return;
  }
  CHECK(pipeline->Initialize("com.example.test"));
  CHECK(pipeline->Load(DefaultConfig()));
  CHECK(pipeline->Feed(kAu, kAuSize, 40000) == FeedResult::kOk);
  CHECK(pipeline->Feed(kAu, kAuSize, 40000) == FeedResult::kOk);
  CHECK(pipeline->Feed(kAu, kAuSize, 1000) == FeedResult::kOk);
  CHECK_EQ(fake.pts(0), 40);
  CHECK(fake.pts(1) > fake.pts(0));
  CHECK(fake.pts(2) > fake.pts(1));
}

void TestMicrosecondPts() {
  Fake& fake = GetFake();
  fake.reset();
  NdlLibrary* library = NdlLibrary::Get();
  RecordingListener listener;
  webos_ndl::NdlVideoPipelinePtr pipeline =
      NdlVideoPipeline::Create(library, &listener);
  CHECK(pipeline != nullptr);
  if (!pipeline) {
    return;
  }
  PipelineConfig config = DefaultConfig();
  config.pts_microseconds = true;
  CHECK(pipeline->Initialize("com.example.test"));
  CHECK(pipeline->Load(config));
  CHECK(pipeline->Feed(kAu, kAuSize, 40000) == FeedResult::kOk);
  CHECK_EQ(fake.pts(0), 40000);
}

void TestRetryAndRefusal() {
  Fake& fake = GetFake();
  fake.reset();
  NdlLibrary* library = NdlLibrary::Get();
  RecordingListener listener;
  webos_ndl::NdlVideoPipelinePtr pipeline =
      NdlVideoPipeline::Create(library, &listener);
  CHECK(pipeline != nullptr);
  if (!pipeline) {
    return;
  }
  CHECK(pipeline->Initialize("com.example.test"));
  CHECK(pipeline->Load(DefaultConfig()));

  setenv("FAKE_NDL_PLAY_REFUSE_FIRST", "2", 1);
  CHECK(pipeline->Feed(kAu, kAuSize, 0) == FeedResult::kOk);
  CHECK_EQ(fake.refused_count(), 2);
  CHECK_EQ(fake.play_count(), 1);
  CHECK_EQ(pipeline->Stats().access_units_retried, 2ULL);
  unsetenv("FAKE_NDL_PLAY_REFUSE_FIRST");

  setenv("FAKE_NDL_PLAY_ALWAYS_REFUSE", "1", 1);
  setenv("FAKE_NDL_ERROR_TEXT", "buffer full", 1);
  PipelineConfig fast = DefaultConfig();
  pipeline.reset();
  pipeline = NdlVideoPipeline::Create(library, &listener);
  CHECK(pipeline != nullptr);
  if (!pipeline) {
    return;
  }
  fast.feed_wait_ms = 30;
  CHECK(pipeline->Initialize("com.example.test"));
  CHECK(pipeline->Load(fast));
  CHECK(pipeline->Feed(kAu, kAuSize, 0) == FeedResult::kRefused);
  CHECK(pipeline->last_error().find("NDL_DirectVideoPlay refused") !=
        std::string::npos);
  unsetenv("FAKE_NDL_PLAY_ALWAYS_REFUSE");
  unsetenv("FAKE_NDL_ERROR_TEXT");
}

void TestPipelineError() {
  Fake& fake = GetFake();
  fake.reset();
  NdlLibrary* library = NdlLibrary::Get();
  RecordingListener listener;
  webos_ndl::NdlVideoPipelinePtr pipeline =
      NdlVideoPipeline::Create(library, &listener);
  CHECK(pipeline != nullptr);
  if (!pipeline) {
    return;
  }
  CHECK(pipeline->Initialize("com.example.test"));
  setenv("FAKE_NDL_ERROR_AFTER_PLAYS", "2", 1);
  CHECK(pipeline->Load(DefaultConfig()));
  CHECK(pipeline->Feed(kAu, kAuSize, 0) == FeedResult::kOk);
  CHECK(pipeline->Feed(kAu, kAuSize, 40000) == FeedResult::kOk);
  CHECK(pipeline->has_error());
  CHECK_EQ(pipeline->error_code(), 600);
  CHECK_EQ(listener.LastErrorCode(), 600);
  CHECK(listener.LastErrorMessage().find("600") != std::string::npos);
  CHECK(pipeline->Feed(kAu, kAuSize, 80000) == FeedResult::kError);
  unsetenv("FAKE_NDL_ERROR_AFTER_PLAYS");
}

void TestLoadCompletedTiming() {
  Fake& fake = GetFake();
  fake.reset();
  NdlLibrary* library = NdlLibrary::Get();
  RecordingListener listener;
  webos_ndl::NdlVideoPipelinePtr pipeline =
      NdlVideoPipeline::Create(library, &listener);
  CHECK(pipeline != nullptr);
  if (!pipeline) {
    return;
  }
  setenv("FAKE_NDL_LOAD_DELAY_MS", "300", 1);
  PipelineConfig config = DefaultConfig();
  config.load_wait_ms = 2000;
  CHECK(pipeline->Initialize("com.example.test"));
  CHECK(pipeline->Load(config));
  CHECK(!pipeline->load_completed());
  const auto start = std::chrono::steady_clock::now();
  CHECK(pipeline->Feed(kAu, kAuSize, 0) == FeedResult::kOk);
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
  CHECK(elapsed >= 100);
  CHECK(pipeline->load_completed());
  unsetenv("FAKE_NDL_LOAD_DELAY_MS");
}

void TestNeverLoadCompleted() {
  Fake& fake = GetFake();
  fake.reset();
  NdlLibrary* library = NdlLibrary::Get();
  RecordingListener listener;
  webos_ndl::NdlVideoPipelinePtr pipeline =
      NdlVideoPipeline::Create(library, &listener);
  CHECK(pipeline != nullptr);
  if (!pipeline) {
    return;
  }
  setenv("FAKE_NDL_NEVER_LOADCOMPLETE", "1", 1);
  PipelineConfig config = DefaultConfig();
  config.load_wait_ms = 40;
  CHECK(pipeline->Initialize("com.example.test"));
  CHECK(pipeline->Load(config));
  CHECK(!pipeline->load_completed());
  /* Flush before LOADCOMPLETED is refused on purpose. */
  CHECK(!pipeline->Flush());
  const auto start = std::chrono::steady_clock::now();
  CHECK(pipeline->Feed(kAu, kAuSize, 0) == FeedResult::kOk);
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
  CHECK(elapsed >= 30);
  CHECK_EQ(fake.play_count(), 1);
  unsetenv("FAKE_NDL_NEVER_LOADCOMPLETE");
}

void TestQueueHandling() {
  Fake& fake = GetFake();
  fake.reset();
  NdlLibrary* library = NdlLibrary::Get();
  RecordingListener listener;
  webos_ndl::NdlVideoPipelinePtr pipeline =
      NdlVideoPipeline::Create(library, &listener);
  CHECK(pipeline != nullptr);
  if (!pipeline) {
    return;
  }
  CHECK(pipeline->Initialize("com.example.test"));
  CHECK(pipeline->Load(DefaultConfig()));
  fake.set_queue_length(2);
  CHECK_EQ(pipeline->QueueLength(), 2);
  CHECK_EQ(pipeline->Stats().max_queue_length, 2);
  CHECK(!pipeline->WaitForQueueDrained(15));
  fake.set_queue_length(0);
  CHECK(pipeline->WaitForQueueDrained(50));
  CHECK_EQ(pipeline->QueueLength(), 0);
}

void TestSingleton() {
  Fake& fake = GetFake();
  fake.reset();
  NdlLibrary* library = NdlLibrary::Get();
  RecordingListener listener;
  webos_ndl::NdlVideoPipelinePtr first =
      NdlVideoPipeline::Create(library, &listener);
  CHECK(first != nullptr);
  if (!first) {
    return;
  }
  CHECK(NdlVideoPipeline::InUse());
  webos_ndl::NdlVideoPipelinePtr second =
      NdlVideoPipeline::Create(library, &listener);
  CHECK(second == nullptr);
  first.reset();
  CHECK(!NdlVideoPipeline::InUse());
  webos_ndl::NdlVideoPipelinePtr third =
      NdlVideoPipeline::Create(library, &listener);
  CHECK(third != nullptr);
  CHECK(NdlVideoPipeline::InUse());
}

void TestLoadAndInitFailure() {
  Fake& fake = GetFake();
  fake.reset();
  NdlLibrary* library = NdlLibrary::Get();
  RecordingListener listener;
  webos_ndl::NdlVideoPipelinePtr pipeline =
      NdlVideoPipeline::Create(library, &listener);
  CHECK(pipeline != nullptr);
  if (!pipeline) {
    return;
  }
  setenv("FAKE_NDL_INIT_RC", "-1", 1);
  CHECK(!pipeline->Initialize("com.example.test"));
  unsetenv("FAKE_NDL_INIT_RC");
  CHECK(pipeline->Initialize("com.example.test"));

  setenv("FAKE_NDL_LOAD_RC", "-1", 1);
  CHECK(!pipeline->Load(DefaultConfig()));
  CHECK(pipeline->last_error().find("NDL_DirectMediaLoad failed") !=
        std::string::npos);
  CHECK(pipeline->Feed(kAu, kAuSize, 0) == FeedResult::kNotLoaded);
  unsetenv("FAKE_NDL_LOAD_RC");

  /* Loading with an empty config is refused by the device, mirrored here. */
  PipelineConfig invalid = DefaultConfig();
  invalid.width = 0;
  CHECK(!pipeline->Load(invalid));
}

void TestAppState() {
  Fake& fake = GetFake();
  fake.reset();
  NdlLibrary* library = NdlLibrary::Get();
  RecordingListener listener;
  webos_ndl::NdlVideoPipelinePtr pipeline =
      NdlVideoPipeline::Create(library, &listener);
  CHECK(pipeline != nullptr);
  if (!pipeline) {
    return;
  }
  CHECK(pipeline->Initialize("com.example.test"));
  CHECK(pipeline->SetAppState(NDL_DIRECTMEDIA_APP_STATE_BACKGROUND));
  CHECK_EQ(fake.app_state(), static_cast<int>(NDL_DIRECTMEDIA_APP_STATE_BACKGROUND));
  CHECK(pipeline->SetAppState(NDL_DIRECTMEDIA_APP_STATE_FOREGROUND));
  CHECK_EQ(fake.app_state(), static_cast<int>(NDL_DIRECTMEDIA_APP_STATE_FOREGROUND));
}

void TestUnloadIsRepeatable() {
  Fake& fake = GetFake();
  fake.reset();
  NdlLibrary* library = NdlLibrary::Get();
  RecordingListener listener;
  webos_ndl::NdlVideoPipelinePtr pipeline =
      NdlVideoPipeline::Create(library, &listener);
  CHECK(pipeline != nullptr);
  if (!pipeline) {
    return;
  }
  CHECK(pipeline->Initialize("com.example.test"));
  CHECK(pipeline->Load(DefaultConfig()));
  pipeline->Unload();
  pipeline->Unload();
  CHECK_EQ(fake.unload_count(), 1);
  CHECK(!pipeline->loaded());
}

}  // namespace

int main() {
  setenv("WEBOS_NDL_LIBRARY", FAKE_NDL_PATH, 1);
  ClearEnvironment();
  if (!GetFake().ok) {
    std::fprintf(stderr, "fake library helpers missing\n");
    return 1;
  }
  RUN_TEST(TestBasicFlow);
  RUN_TEST(TestPtsMonotonic);
  RUN_TEST(TestMicrosecondPts);
  RUN_TEST(TestRetryAndRefusal);
  RUN_TEST(TestPipelineError);
  RUN_TEST(TestLoadCompletedTiming);
  RUN_TEST(TestNeverLoadCompleted);
  RUN_TEST(TestQueueHandling);
  RUN_TEST(TestSingleton);
  RUN_TEST(TestLoadAndInitFailure);
  RUN_TEST(TestAppState);
  RUN_TEST(TestUnloadIsRepeatable);
  RETURN_RESULT();
}
