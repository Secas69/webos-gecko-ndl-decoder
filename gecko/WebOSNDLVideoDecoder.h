/*
 * WebOS NDL hardware video decoder for Gecko (Firefox ESR 153).
 *
 * The decoder feeds Annex-B access units into NDL DirectMedia, which decodes
 * them in hardware and presents them on the TV's video plane. Gecko gets one
 * fully transparent placeholder frame per access unit so that the page layout,
 * the frame timing and the media state machine behave like with a normal
 * decoder; the real picture is visible through the transparent hole in the
 * window (see WebOSNDLVideoOverlay).
 *
 * This file is part of the webos-gecko-ndl-decoder project.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#if !defined(WebOSNDLVideoDecoder_h_)
#  define WebOSNDLVideoDecoder_h_

#  include <atomic>
#  include <cstdint>
#  include <memory>
#  include <vector>

#  include "MediaData.h"
#  include "PlatformDecoderModule.h"
#  include "mozilla/Mutex.h"
#  include "mozilla/TaskQueue.h"
#  include "nsTArray.h"

#  include "ndl_pipeline.h"
#  include "overlay_channel.h"

namespace mozilla {

namespace layers {
class Image;
}  // namespace layers

DDLoggedTypeDeclNameAndBase(WebOSNDLVideoDecoder, MediaDataDecoder);

class WebOSNDLVideoDecoder final
    : public MediaDataDecoder,
      public DecoderDoctorLifeLogger<WebOSNDLVideoDecoder> {
 public:
  NS_INLINE_DECL_THREADSAFE_REFCOUNTING(WebOSNDLVideoDecoder, final);

  WebOSNDLVideoDecoder(const CreateDecoderParams& aParams, int aVideoType,
                       int aMaxFrameRate);

  RefPtr<InitPromise> Init() override;
  RefPtr<DecodePromise> Decode(MediaRawData* aSample) override;
  RefPtr<DecodePromise> Drain() override;
  RefPtr<FlushPromise> Flush() override;
  RefPtr<ShutdownPromise> Shutdown() override;
  bool IsHardwareAccelerated(nsACString& aFailureReason) const override;
  nsCString GetDescriptionName() const override;
  nsCString GetCodecName() const override;
  void SetSeekThreshold(const media::TimeUnit& aTime) override;
  bool SupportDecoderRecycling() const override { return false; }
  bool ShouldDecoderAlwaysBeRecycled() const override { return false; }
  ConversionRequired NeedsConversion() const override {
    return ConversionRequired::kNeedAnnexB;
  }

 private:
  class Listener;

  /* Defined in the .cpp: unique_ptr<Listener> needs the complete Listener. */
  virtual ~WebOSNDLVideoDecoder();

  RefPtr<DecodePromise> ProcessDecode(MediaRawData* aSample);
  already_AddRefed<VideoData> CreatePlaceholderFrame(MediaRawData* aSample);
  void UpdateOverlayArea(bool aForce);
  void Fail(const nsACString& aReason);

  static constexpr int64_t kNoSeekThreshold = INT64_MIN;

  const VideoInfo mInfo;
  const RefPtr<TaskQueue> mTaskQueue;
  const int mVideoType;
  const int mMaxFrameRate;

  /* Created in Init(), only touched on mTaskQueue. */
  std::unique_ptr<Listener> mListener;
  webos_ndl::NdlVideoPipelinePtr mPipeline;
  webos_ndl::ParameterSets mParameterSets;
  RefPtr<layers::Image> mPlaceholderImage;
  std::vector<uint8_t> mAnnexBBuffer;
  webos_ndl::OverlayRect mArea;
  std::atomic<int64_t> mSeekThresholdUs{kNoSeekThreshold};
  uint64_t mFrameCount = 0;
  std::atomic<bool> mInitialized{false};

  mutable Mutex mMutex;
  bool mFailed = false;
  nsCString mFailureReason;
};

}  // namespace mozilla

#endif /* WebOSNDLVideoDecoder_h_ */
