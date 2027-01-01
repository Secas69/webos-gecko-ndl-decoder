/*
 * This file is part of the webos-gecko-ndl-decoder project.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include "WebOSNDLVideoDecoder.h"

#include <cstdio>
#include <cstdlib>

#include "ImageContainer.h"
#include "VideoUtils.h"
#include "WebOSNDLDecoderModule.h"
#include "WebOSNDLVideoOverlay.h"
#include "annexb.h"
#include "mozilla/StaticPrefs_media.h"
#include "mozilla/gfx/2D.h"
#include "ndl_api.h"
#include "nsPrintfCString.h"

namespace mozilla {
namespace {

const char* NdlAppId() {
  const char* app_id = getenv("APPID");
  return app_id && *app_id ? app_id : "com.webos.app.browser";
}

#define NDL_LOG(fmt, ...)                                     \
  do {                                                        \
    if (StaticPrefs::media_webos_ndl_debug()) {               \
      fprintf(stderr, "webos-ndl: " fmt "\n", ##__VA_ARGS__); \
      fflush(stderr);                                         \
    }                                                         \
  } while (0)

}  // namespace

class WebOSNDLVideoDecoder::Listener final
    : public webos_ndl::PipelineListener {
 public:
  void OnPipelineEvent(int aType, long long aNum, const char* aStr) override {
    NDL_LOG("event 0x%02x num=%lld %s", aType, aNum, aStr ? aStr : "");
  }
  void OnPipelineError(int aCode, const std::string& aMessage) override {
    fprintf(stderr, "webos-ndl: pipeline error %d: %s\n", aCode,
            aMessage.c_str());
    fflush(stderr);
  }
};

WebOSNDLVideoDecoder::WebOSNDLVideoDecoder(const CreateDecoderParams& aParams,
                                           int aVideoType, int aMaxFrameRate)
    : mInfo(aParams.VideoConfig()),
      mTaskQueue(TaskQueue::Create(
          GetMediaThreadPool(MediaThreadType::PLATFORM_DECODER),
          "WebOSNDLVideoDecoder")),
      mVideoType(aVideoType),
      mMaxFrameRate(aMaxFrameRate),
      mMutex("WebOSNDLVideoDecoder") {}

WebOSNDLVideoDecoder::~WebOSNDLVideoDecoder() = default;

RefPtr<MediaDataDecoder::InitPromise> WebOSNDLVideoDecoder::Init() {
  if (mInitialized) {
    return InitPromise::CreateAndResolve(TrackInfo::kVideoTrack, __func__);
  }

  webos_ndl::NdlLibrary* library = webos_ndl::NdlLibrary::Get();
  if (!library) {
    return InitPromise::CreateAndReject(
        MediaResult(NS_ERROR_DOM_MEDIA_FATAL_ERR,
                    RESULT_DETAIL("NDL library not available")),
        __func__);
  }

  mListener = std::make_unique<Listener>();
  mPipeline = webos_ndl::NdlVideoPipeline::Create(library, mListener.get());
  if (!mPipeline) {
    /* NDL has one video pipeline per process; another stream owns it. This is
     * not a hardware failure (Supports() already declines in that case). */
    return InitPromise::CreateAndReject(
        MediaResult(NS_ERROR_DOM_MEDIA_FATAL_ERR,
                    RESULT_DETAIL("another NDL video pipeline is active")),
        __func__);
  }

  if (!mPipeline->Initialize(NdlAppId())) {
    WebOSNDLDecoderModule::ReportHardwareFailure();
    const std::string error = mPipeline->last_error();
    return InitPromise::CreateAndReject(
        MediaResult(NS_ERROR_DOM_MEDIA_FATAL_ERR,
                    RESULT_DETAIL("NDL_DirectMediaInit failed: %s",
                                  error.c_str())),
        __func__);
  }

  webos_ndl::PipelineConfig config;
  config.video_type = mVideoType;
  config.width = mInfo.mDisplay.width;
  config.height = mInfo.mDisplay.height;
  config.frame_rate = mMaxFrameRate;
  config.drop_threshold_frames = StaticPrefs::media_webos_ndl_drop_threshold();
  config.pts_microseconds = StaticPrefs::media_webos_ndl_pts_microseconds();
  config.feed_wait_ms = StaticPrefs::media_webos_ndl_feed_wait_ms();
  config.load_wait_ms = StaticPrefs::media_webos_ndl_load_wait_ms();
  if (!mPipeline->Load(config)) {
    WebOSNDLDecoderModule::ReportHardwareFailure();
    const std::string error = mPipeline->last_error();
    return InitPromise::CreateAndReject(
        MediaResult(NS_ERROR_DOM_MEDIA_FATAL_ERR,
                    RESULT_DETAIL("NDL_DirectMediaLoad failed: %s",
                                  error.c_str())),
        __func__);
  }

  if (mInfo.mExtraData && mInfo.mExtraData->Length() > 0) {
    if (!webos_ndl::ParseExtraData(mVideoType, mInfo.mExtraData->Elements(),
                                   mInfo.mExtraData->Length(),
                                   &mParameterSets)) {
      NDL_LOG("cannot parse the parameter sets (%zu bytes of extra data)",
              mInfo.mExtraData->Length());
    }
  }

  mInitialized = true;
  mFrameCount = 0;
  WebOSNDLDecoderModule::ReportHardwareSuccess();
  UpdateOverlayArea(true);
  NDL_LOG("init finished: %s %dx%d (%s)", webos_ndl::VideoTypeName(mVideoType),
          mInfo.mDisplay.width, mInfo.mDisplay.height, NdlAppId());
  return InitPromise::CreateAndResolve(TrackInfo::kVideoTrack, __func__);
}

RefPtr<MediaDataDecoder::DecodePromise> WebOSNDLVideoDecoder::Decode(
    MediaRawData* aSample) {
  RefPtr<WebOSNDLVideoDecoder> self = this;
  return InvokeAsync(mTaskQueue, __func__, [self, aSample]() {
    return self->ProcessDecode(aSample);
  });
}

RefPtr<MediaDataDecoder::DecodePromise> WebOSNDLVideoDecoder::ProcessDecode(
    MediaRawData* aSample) {
  MOZ_ASSERT(mTaskQueue->IsCurrentThreadIn());

  {
    MutexAutoLock lock(mMutex);
    if (mFailed) {
      return DecodePromise::CreateAndReject(
          MediaResult(NS_ERROR_DOM_MEDIA_DECODE_ERR,
                      RESULT_DETAIL("NDL decoder failed: %s",
                                    mFailureReason.get())),
          __func__);
    }
  }
  if (!mInitialized || !mPipeline) {
    return DecodePromise::CreateAndReject(
        MediaResult(NS_ERROR_DOM_MEDIA_DECODE_ERR,
                    RESULT_DETAIL("NDL decoder is not initialized")),
        __func__);
  }

  const int64_t seekThresholdUs =
      mSeekThresholdUs.load(std::memory_order_relaxed);
  if (seekThresholdUs != kNoSeekThreshold &&
      aSample->mTime.ToMicroseconds() < seekThresholdUs) {
    /* Before the seek target: drop and ask for more input. */
    return DecodePromise::CreateAndResolve(DecodedData(), __func__);
  }

  mAnnexBBuffer.clear();
  /* Trust the sample flag, but also accept an IDR/IRAP slice the demuxer did
   * not flag: parameter sets have to precede every keyframe. */
  const bool keyframe = aSample->mKeyframe ||
                        webos_ndl::IsKeyframe(mVideoType, aSample->Data(),
                                              aSample->Size());
  const webos_ndl::SampleKind kind = webos_ndl::PrepareAccessUnit(
      aSample->Data(), aSample->Size(), keyframe, mParameterSets,
      &mAnnexBBuffer);
  if (kind == webos_ndl::SampleKind::kInvalid) {
    return DecodePromise::CreateAndReject(
        MediaResult(NS_ERROR_DOM_MEDIA_DECODE_ERR,
                    RESULT_DETAIL("malformed access unit (%zu bytes)",
                                  aSample->Size())),
        __func__);
  }

  const int64_t ptsUs = aSample->mTime.ToMicroseconds();
  const webos_ndl::FeedResult result = mPipeline->Feed(
      mAnnexBBuffer.data(), mAnnexBBuffer.size(), ptsUs);
  if (result != webos_ndl::FeedResult::kOk) {
    std::string error = mPipeline->error_message();
    if (error.empty()) {
      error = mPipeline->last_error();
    }
    const nsCString reason =
        nsPrintfCString("NDL_DirectVideoPlay did not accept the access unit: %s",
                        error.c_str());
    Fail(reason);
    return DecodePromise::CreateAndReject(
        MediaResult(NS_ERROR_DOM_MEDIA_DECODE_ERR,
                    RESULT_DETAIL("%s", reason.get())),
        __func__);
  }

  RefPtr<VideoData> video = CreatePlaceholderFrame(aSample);
  if (!video) {
    Fail("cannot allocate the placeholder frame"_ns);
    return DecodePromise::CreateAndReject(
        MediaResult(NS_ERROR_DOM_MEDIA_DECODE_ERR,
                    RESULT_DETAIL("cannot allocate the placeholder frame")),
        __func__);
  }

  ++mFrameCount;
  if ((mFrameCount % 30) == 1) {
    UpdateOverlayArea(false);
  }

  DecodedData results;
  results.AppendElement(std::move(video));
  return DecodePromise::CreateAndResolve(std::move(results), __func__);
}

already_AddRefed<VideoData> WebOSNDLVideoDecoder::CreatePlaceholderFrame(
    MediaRawData* aSample) {
  if (!mPlaceholderImage) {
    const gfx::IntSize size = mInfo.mDisplay;
    if (size.width <= 0 || size.height <= 0 || size.width > 8192 ||
        size.height > 8192) {
      return nullptr;
    }
    /* Zeroed RGBA surface: every pixel is transparent. */
    RefPtr<gfx::DataSourceSurface> surface = gfx::Factory::CreateDataSourceSurface(
        size, gfx::SurfaceFormat::R8G8B8A8, /* aZero = */ true);
    if (!surface) {
      return nullptr;
    }
    mPlaceholderImage = new layers::SourceSurfaceImage(size, surface);
  }
  return VideoData::CreateFromImage(mInfo.mDisplay, 0, aSample->mTime,
                                    aSample->mDuration, mPlaceholderImage,
                                    aSample->mKeyframe, aSample->mTimecode);
}

RefPtr<MediaDataDecoder::DecodePromise> WebOSNDLVideoDecoder::Drain() {
  RefPtr<WebOSNDLVideoDecoder> self = this;
  return InvokeAsync(mTaskQueue, __func__, [self]() {
    MOZ_ASSERT(self->mTaskQueue->IsCurrentThreadIn());
    if (self->mPipeline) {
      /* NDL DirectMedia v2 cannot be told that the stream ended; the closest
       * equivalent is waiting until the render queue drained. */
      self->mPipeline->WaitForQueueDrained(300);
    }
    return DecodePromise::CreateAndResolve(DecodedData(), __func__);
  });
}

RefPtr<MediaDataDecoder::FlushPromise> WebOSNDLVideoDecoder::Flush() {
  RefPtr<WebOSNDLVideoDecoder> self = this;
  return InvokeAsync(mTaskQueue, __func__, [self]() {
    MOZ_ASSERT(self->mTaskQueue->IsCurrentThreadIn());
    /* The seek threshold is not cleared here: MediaFormatReader calls
     * SetSeekThreshold() right after requesting the flush, and this task may
     * run later. It calls SetSeekThreshold(TimeUnit::Invalid()) to clear it. */
    if (self->mPipeline) {
      self->mPipeline->Flush();
    }
    return FlushPromise::CreateAndResolve(true, __func__);
  });
}

RefPtr<ShutdownPromise> WebOSNDLVideoDecoder::Shutdown() {
  RefPtr<WebOSNDLVideoDecoder> self = this;
  return InvokeAsync(mTaskQueue, __func__, [self]() {
    MOZ_ASSERT(self->mTaskQueue->IsCurrentThreadIn());
    if (self->mPipeline) {
      /* Only a decoder that owned the pipeline may clear the shared hole. */
      WebOSNDLVideoOverlay::PublishHole(self->mArea, /* aVisible = */ false);
      self->mPipeline->Unload();
      self->mPipeline.reset();
    }
    self->mListener.reset();
    self->mInitialized = false;
    return self->mTaskQueue->BeginShutdown();
  });
}

bool WebOSNDLVideoDecoder::IsHardwareAccelerated(
    nsACString& aFailureReason) const {
  MutexAutoLock lock(mMutex);
  if (mFailed) {
    aFailureReason = mFailureReason;
    return false;
  }
  return mInitialized;
}

nsCString WebOSNDLVideoDecoder::GetDescriptionName() const {
  return "webos ndl video decoder"_ns;
}

nsCString WebOSNDLVideoDecoder::GetCodecName() const {
  return nsCString(webos_ndl::VideoTypeName(mVideoType));
}

void WebOSNDLVideoDecoder::SetSeekThreshold(const media::TimeUnit& aTime) {
  mSeekThresholdUs.store(aTime.IsValid() ? aTime.ToMicroseconds()
                                         : kNoSeekThreshold,
                         std::memory_order_relaxed);
}

void WebOSNDLVideoDecoder::UpdateOverlayArea(bool aForce) {
  if (!mPipeline) {
    return;
  }
  const webos_ndl::OverlayRect rect = WebOSNDLVideoOverlay::ResolveArea();
  if (!aForce && rect.x == mArea.x && rect.y == mArea.y &&
      rect.width == mArea.width && rect.height == mArea.height &&
      rect.visible == mArea.visible) {
    return;
  }
  mArea = rect;
  if (rect.visible && rect.valid() &&
      !mPipeline->SetArea(rect.x, rect.y, rect.width, rect.height)) {
    NDL_LOG("NDL_DirectVideoSetArea failed: %s",
            mPipeline->last_error().c_str());
  }
  WebOSNDLVideoOverlay::PublishHole(rect, rect.visible);
  NDL_LOG("video area %d,%d %dx%d visible=%d", rect.x, rect.y, rect.width,
          rect.height, rect.visible ? 1 : 0);
}

void WebOSNDLVideoDecoder::Fail(const nsACString& aReason) {
  {
    MutexAutoLock lock(mMutex);
    if (mFailed) {
      return;
    }
    mFailed = true;
    mFailureReason = aReason;
  }
  WebOSNDLDecoderModule::ReportHardwareFailure();
  fprintf(stderr, "webos-ndl: decoder failure: %s\n",
          nsCString(aReason).get());
  fflush(stderr);
}

#undef NDL_LOG

}  // namespace mozilla
