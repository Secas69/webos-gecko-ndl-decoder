/*
 * ndl_demo: feeds an Annex-B H.264/HEVC elementary stream into LG's NDL
 * DirectMedia pipeline. Standalone probe (no browser) to check that the NDL
 * API assumptions of this project hold on a TV:
 *   - NDL_DirectMediaInit/Load accept the app id and the video info,
 *   - NDL_DirectVideoPlay takes access units and paces them,
 *   - the accepted pts unit can be compared between ms and us runs,
 *   - GetRenderBufferLength/FlushRenderBuffer behave as expected.
 *
 * Build (host):   make
 * Build (webOS):  make CXX=<arm webos g++>   (dynamic binary, see README)
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "annexb.h"
#include "ndl_abi.h"
#include "ndl_api.h"
#include "ndl_pipeline.h"
#include "overlay_channel.h"

using webos_ndl::FeedResult;
using webos_ndl::NdlCodecLimits;
using webos_ndl::NdlLibrary;
using webos_ndl::NdlVideoPipeline;
using webos_ndl::NdlVideoPipelinePtr;
using webos_ndl::OverlayRect;
using webos_ndl::PipelineConfig;
using webos_ndl::PipelineListener;

namespace {

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

struct Options {
  std::string input;
  std::string app_id;
  int video_type = NDL_VIDEO_TYPE_H264;
  int width = 1920;
  int height = 1080;
  int frame_rate = 30;
  bool have_area = false;
  OverlayRect area;
  bool pts_microseconds = false;
  bool loop = false;
  bool pace = false;
  bool set_area = true;
  int drop_threshold = 0;
  bool quiet = false;
  int max_frames = 0;
};

void Usage(const char* program) {
  std::printf(
      "usage: %s [options] <elementary-stream.h264|.h265>\n"
      "  --app-id <id>        webOS application id (default: $APPID)\n"
      "  --codec h264|hevc    stream codec (default: h264)\n"
      "  --size WxH           stream resolution (default: 1920x1080)\n"
      "  --fps N              stream frame rate (default: 30)\n"
      "  --area x,y,w,h       NDL video plane area in app coordinates\n"
      "  --pts-unit ms|us     unit passed to NDL_DirectVideoPlay (default: ms)\n"
      "  --drop-threshold N   NDL_DirectVideoSetFrameDropThreshold value\n"
      "  --no-setarea         do not call NDL_DirectVideoSetArea\n"
      "  --loop               start over at the end of the stream\n"
      "  --pace               sleep between access units instead of feeding as\n"
      "                       fast as NDL accepts them\n"
      "  --max-frames N       stop after N access units\n"
      "  --quiet              no per-event output\n",
      program);
}

bool ParseInt(const std::string& text, int* out) {
  char* end = nullptr;
  const long value = std::strtol(text.c_str(), &end, 10);
  if (!end || *end != '\0') {
    return false;
  }
  *out = static_cast<int>(value);
  return true;
}

bool ParseOptions(int argc, char** argv, Options* options) {
  for (int i = 1; i < argc; ++i) {
    const std::string argument = argv[i];
    if (argument == "--app-id" && i + 1 < argc) {
      options->app_id = argv[++i];
    } else if (argument == "--codec" && i + 1 < argc) {
      const std::string codec = argv[++i];
      if (codec == "h264" || codec == "avc") {
        options->video_type = NDL_VIDEO_TYPE_H264;
      } else if (codec == "hevc" || codec == "h265") {
        options->video_type = NDL_VIDEO_TYPE_H265;
      } else {
        std::fprintf(stderr, "unknown codec: %s\n", codec.c_str());
        return false;
      }
    } else if (argument == "--size" && i + 1 < argc) {
      if (std::sscanf(argv[++i], "%dx%d", &options->width,
                      &options->height) != 2 ||
          options->width <= 0 || options->height <= 0 ||
          options->width > 8192 || options->height > 8192) {
        std::fprintf(stderr, "invalid --size\n");
        return false;
      }
    } else if (argument == "--fps" && i + 1 < argc) {
      if (!ParseInt(argv[++i], &options->frame_rate) ||
          options->frame_rate <= 0) {
        std::fprintf(stderr, "invalid --fps\n");
        return false;
      }
    } else if (argument == "--area" && i + 1 < argc) {
      if (!webos_ndl::ParseOverlayRect(argv[++i], &options->area)) {
        std::fprintf(stderr, "invalid --area\n");
        return false;
      }
      options->have_area = true;
    } else if (argument == "--pts-unit" && i + 1 < argc) {
      const std::string unit = argv[++i];
      if (unit == "us") {
        options->pts_microseconds = true;
      } else if (unit == "ms") {
        options->pts_microseconds = false;
      } else {
        std::fprintf(stderr, "invalid --pts-unit\n");
        return false;
      }
    } else if (argument == "--drop-threshold" && i + 1 < argc) {
      if (!ParseInt(argv[++i], &options->drop_threshold)) {
        std::fprintf(stderr, "invalid --drop-threshold\n");
        return false;
      }
    } else if (argument == "--max-frames" && i + 1 < argc) {
      if (!ParseInt(argv[++i], &options->max_frames)) {
        std::fprintf(stderr, "invalid --max-frames\n");
        return false;
      }
    } else if (argument == "--no-setarea") {
      options->set_area = false;
    } else if (argument == "--loop") {
      options->loop = true;
    } else if (argument == "--pace") {
      options->pace = true;
    } else if (argument == "--quiet") {
      options->quiet = true;
    } else if (argument == "--help" || argument == "-h") {
      Usage(argv[0]);
      return false;
    } else if (argument.size() > 0 && argument[0] == '-') {
      std::fprintf(stderr, "unknown option: %s\n", argument.c_str());
      return false;
    } else if (options->input.empty()) {
      options->input = argument;
    } else {
      std::fprintf(stderr, "unexpected argument: %s\n", argument.c_str());
      return false;
    }
  }
  return !options->input.empty();
}

bool ReadFile(const std::string& path, std::vector<uint8_t>* out) {
  FILE* file = std::fopen(path.c_str(), "rb");
  if (!file) {
    std::fprintf(stderr, "cannot open %s\n", path.c_str());
    return false;
  }
  if (std::fseek(file, 0, SEEK_END) != 0) {
    std::fclose(file);
    return false;
  }
  const long size = std::ftell(file);
  if (size < 0) {
    std::fclose(file);
    return false;
  }
  std::rewind(file);
  out->resize(static_cast<size_t>(size));
  const size_t read =
      size > 0 ? std::fread(out->data(), 1, out->size(), file) : 0;
  std::fclose(file);
  return read == out->size();
}

const char* EventName(int type) {
  switch (type) {
    case NDL_EVENT_FRAMEREADY:
      return "FRAMEREADY";
    case NDL_EVENT_INT_ERROR:
      return "INT_ERROR";
    case NDL_EVENT_STR_ERROR:
      return "STR_ERROR";
    case NDL_EVENT_LOADCOMPLETED:
      return "LOADCOMPLETED";
    case NDL_EVENT_UNLOADCOMPLETED:
      return "UNLOADCOMPLETED";
    case NDL_EVENT_PLAYING:
      return "PLAYING";
    case NDL_EVENT_PAUSED:
      return "PAUSED";
    case NDL_EVENT_ENDOFSTREAM:
      return "ENDOFSTREAM";
    case NDL_EVENT_NEED_DATA:
      return "NEED_DATA";
    case NDL_EVENT_ENOUGH_DATA:
      return "ENOUGH_DATA";
    case NDL_EVENT_BUFFERFULL:
      return "BUFFERFULL";
    case NDL_EVENT_BUFFERLOW:
      return "BUFFERLOW";
    case NDL_EVENT_DROPPED_FRAME:
      return "DROPPED_FRAME";
    case NDL_EVENT_FRAMES_SHOWN:
      return "FRAMES_SHOWN";
    default:
      return "UNKNOWN";
  }
}

class ConsoleListener : public PipelineListener {
 public:
  explicit ConsoleListener(bool quiet) : quiet_(quiet) {}
  void OnPipelineEvent(int type, long long num, const char* str) override {
    if (quiet_) {
      return;
    }
    std::printf("event 0x%02x %-16s num=%lld %s\n", type, EventName(type), num,
                str ? str : "");
    std::fflush(stdout);
  }
  void OnPipelineError(int code, const std::string& message) override {
    std::fprintf(stderr, "pipeline error %d: %s\n", code, message.c_str());
  }

 private:
  bool quiet_;
};

int Run(const Options& options, const std::vector<uint8_t>& stream) {
  NdlLibrary* library = NdlLibrary::Get();
  if (!library) {
    std::fprintf(stderr, "libNDL_directmedia.so.1 is not available\n");
    return 2;
  }
  if (!options.quiet) {
    std::printf("NDL library: %s\n", library->path().c_str());
    NdlCodecLimits limits;
    if (webos_ndl::QueryMaxVideoResolution(options.video_type, &limits)) {
      std::printf("codec limits: %dx%d@%d\n", limits.width, limits.height,
                  limits.framerate);
    } else {
      std::printf("codec limits: not available\n");
    }
  }

  ConsoleListener listener(options.quiet);
  NdlVideoPipelinePtr pipeline = NdlVideoPipeline::Create(library, &listener);
  if (!pipeline) {
    std::fprintf(stderr, "another NDL pipeline is already active\n");
    return 2;
  }

  const char* app_id_from_env = std::getenv("APPID");
  std::string app_id = options.app_id;
  if (app_id.empty() && app_id_from_env) {
    app_id = app_id_from_env;
  }
  if (app_id.empty()) {
    app_id = "com.webos.app.browser";
    std::printf("APPID not set, using %s\n", app_id.c_str());
  }

  if (!pipeline->Initialize(app_id)) {
    std::fprintf(stderr, "initialize failed: %s\n",
                 pipeline->last_error().c_str());
    return 3;
  }

  PipelineConfig config;
  config.video_type = options.video_type;
  config.width = options.width;
  config.height = options.height;
  config.frame_rate = options.frame_rate;
  config.drop_threshold_frames = options.drop_threshold;
  config.pts_microseconds = options.pts_microseconds;
  if (!pipeline->Load(config)) {
    std::fprintf(stderr, "load failed: %s\n", pipeline->last_error().c_str());
    return 4;
  }

  OverlayRect area = options.have_area ? options.area
                                       : webos_ndl::DefaultVideoArea();
  if (options.set_area) {
    if (!pipeline->SetArea(area.x, area.y, area.width, area.height)) {
      std::fprintf(stderr, "SetArea failed: %s\n",
                   pipeline->last_error().c_str());
    } else if (!options.quiet) {
      std::printf("area: %d,%d %dx%d\n", area.x, area.y, area.width,
                  area.height);
    }
  }

  const char* hole_path = std::getenv("WEBOS_NDL_HOLE");
  if (hole_path && *hole_path) {
    webos_ndl::WriteOverlayRect(hole_path, area);
  }

  const int64_t frame_period_us = 1000000 / options.frame_rate;
  const auto period = std::chrono::microseconds(frame_period_us);
  const auto run_start = std::chrono::steady_clock::now();
  int64_t frames = 0;
  int64_t started_ms = NowMs();
  const int64_t run_start_ms = started_ms;
  bool failed = false;
  bool finished = false;

  do {
    webos_ndl::SplitAnnexB(options.video_type, stream.data(), stream.size(),
                           [&](const uint8_t* au, size_t size, bool) {
                           if (failed || finished) {
                             return;
                           }
                           if (options.max_frames > 0 &&
                               frames >= options.max_frames) {
                             finished = true;
                             return;
                           }
                           if (options.pace) {
                             std::this_thread::sleep_until(run_start +
                                                           period * frames);
                           }
                           const int64_t pts_us = frames * frame_period_us;
                           const FeedResult result = pipeline->Feed(au, size, pts_us);
                           if (result != FeedResult::kOk) {
                             std::fprintf(stderr,
                                          "feed failed at frame %lld: %s\n",
                                          static_cast<long long>(frames),
                                          pipeline->last_error().c_str());
                             failed = true;
                             return;
                           }
                           ++frames;
                           if (frames % options.frame_rate == 0) {
                             const int64_t now = NowMs();
                             if (now - started_ms >= 1000) {
                               started_ms = now;
                               if (!options.quiet) {
                                 const webos_ndl::PipelineStats stats =
                                     pipeline->Stats();
                                 std::printf(
                                     "frames=%lld queue=%d max=%d fed=%llu "
                                     "retried=%llu shown=%llu elapsed=%.1fs "
                                     "fps=%.1f\n",
                                     static_cast<long long>(frames),
                                     pipeline->QueueLength(),
                                     stats.max_queue_length,
                                     stats.access_units_fed,
                                     stats.access_units_retried,
                                     stats.frames_shown,
                                     (now - run_start_ms) / 1000.0,
                                     frames * 1000.0 /
                                         static_cast<double>(now - run_start_ms +
                                                             1));
                                 std::fflush(stdout);
                               }
                             }
                           }
                           });
    if (failed || finished) {
      break;
    }
  } while (options.loop && !pipeline->has_error());

  const bool drained = pipeline->WaitForQueueDrained(500);
  const webos_ndl::PipelineStats stats = pipeline->Stats();
  const int64_t elapsed_ms = NowMs() - run_start_ms;
  std::printf(
      "result: frames=%lld fed=%llu retried=%llu bytes=%llu shown=%llu "
      "max_queue=%d drained=%s elapsed=%.2fs fps=%.1f error=%s\n",
      static_cast<long long>(frames), stats.access_units_fed,
      stats.access_units_retried, stats.bytes_fed, stats.frames_shown,
      stats.max_queue_length, drained ? "yes" : "no", elapsed_ms / 1000.0,
      elapsed_ms > 0 ? frames * 1000.0 / static_cast<double>(elapsed_ms) : 0.0,
      pipeline->has_error() ? pipeline->error_message().c_str() : "none");

  pipeline->Unload();
  const bool ok = !failed && !pipeline->has_error();
  return ok ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  Options options;
  if (!ParseOptions(argc, argv, &options)) {
    Usage(argv[0]);
    return 64;
  }
  std::vector<uint8_t> stream;
  if (!ReadFile(options.input, &stream)) {
    return 66;
  }
  return Run(options, stream);
}
