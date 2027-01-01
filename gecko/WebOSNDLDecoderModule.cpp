/*
 * This file is part of the webos-gecko-ndl-decoder project.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include "WebOSNDLDecoderModule.h"

#include <cstdio>
#include <cstdlib>
#include <mutex>

#include "WebOSNDLVideoDecoder.h"
#include "mozilla/StaticPrefs_media.h"
#include "nsPrintfCString.h"

/* Portable NDL core, copied next to this file by scripts/apply-to-gecko.sh. */
#include "ndl_abi.h"
#include "ndl_api.h"
#include "ndl_pipeline.h"

namespace mozilla {
namespace {

std::mutex sFailureMutex;
int sFailureCount = 0;

struct CodecCapability {
  bool supported = false;
  int maxWidth = 0;
  int maxHeight = 0;
  int maxFrameRate = 0;
};

bool DeviceDecodingEnabled() {
  if (!StaticPrefs::media_webos_ndl_enabled() ||
      StaticPrefs::media_webos_ndl_force_software()) {
    return false;
  }
  const int threshold = StaticPrefs::media_webos_ndl_failed_count_threshold();
  if (threshold <= 0) {
    return true;
  }
  std::lock_guard<std::mutex> lock(sFailureMutex);
  return sFailureCount < threshold;
}

/* NDL DirectMedia has one video pipeline per process; while a stream owns it,
 * further streams have to use the software decoder. */
bool PipelineInUse() { return webos_ndl::NdlVideoPipeline::InUse(); }

/*
 * Capabilities of the TV's hardware decoder for one codec. The media resource
 * calculator of the firmware reports the limits for H.264 and HEVC; H.264 is
 * the baseline every webOS 5+ device decodes, so it stays enabled when the
 * calculator is missing. VP9 and AV1 have no runtime probe and stay disabled.
 */
CodecCapability QueryCodecCapability(int aVideoType) {
  CodecCapability capability;
  webos_ndl::NdlCodecLimits limits;
  if (webos_ndl::QueryMaxVideoResolution(aVideoType, &limits)) {
    capability.supported = true;
    capability.maxWidth = limits.width;
    capability.maxHeight = limits.height;
    capability.maxFrameRate = limits.framerate;
    return capability;
  }
  if (aVideoType == NDL_VIDEO_TYPE_H264) {
    capability.supported = true;
    capability.maxWidth = StaticPrefs::media_webos_ndl_max_width();
    capability.maxHeight = StaticPrefs::media_webos_ndl_max_height();
    return capability;
  }
  return capability;
}

bool NdlLibraryAvailable() {
  return webos_ndl::NdlLibrary::Get() != nullptr;
}

}  // namespace

already_AddRefed<PlatformDecoderModule> WebOSNDLDecoderModule::Create() {
  RefPtr<PlatformDecoderModule> module = new WebOSNDLDecoderModule();
  return module.forget();
}

nsresult WebOSNDLDecoderModule::Startup() {
  webos_ndl::NdlLibrary* library = webos_ndl::NdlLibrary::Get();
  if (!library) {
    fprintf(stderr, "webos-ndl: NDL library unavailable, module inactive\n");
    return NS_OK;
  }
  const char* app_id = getenv("APPID");
  fprintf(stderr, "webos-ndl: NDL %s, app id %s\n", library->path().c_str(),
          app_id && *app_id ? app_id : "(APPID not set)");
  return NS_OK;
}

void WebOSNDLDecoderModule::ReportHardwareFailure() {
  std::lock_guard<std::mutex> lock(sFailureMutex);
  ++sFailureCount;
}

void WebOSNDLDecoderModule::ReportHardwareSuccess() {
  std::lock_guard<std::mutex> lock(sFailureMutex);
  sFailureCount = 0;
}

bool WebOSNDLDecoderModule::SupportsColorDepth(
    gfx::ColorDepth aColorDepth, DecoderDoctorDiagnostics* aDiagnostics) const {
  /* 10-bit and HDR need NDL_DirectVideoSetHDRInfo, which is not exercised yet. */
  return aColorDepth == gfx::ColorDepth::COLOR_8;
}

media::DecodeSupportSet WebOSNDLDecoderModule::SupportsMimeType(
    const nsACString& aMimeType, DecoderDoctorDiagnostics* aDiagnostics) const {
  if (!DeviceDecodingEnabled() || !NdlLibraryAvailable()) {
    return media::DecodeSupportSet{};
  }
  const int videoType =
      webos_ndl::VideoTypeFromMime(PromiseFlatCString(aMimeType).get());
  if (videoType < 0) {
    return media::DecodeSupportSet{};
  }
  if (!QueryCodecCapability(videoType).supported) {
    return media::DecodeSupportSet{};
  }
  return media::DecodeSupport::HardwareDecode;
}

media::DecodeSupportSet WebOSNDLDecoderModule::Supports(
    const SupportDecoderParams& aParams,
    DecoderDoctorDiagnostics* aDiagnostics) const {
  if (!DeviceDecodingEnabled() || !NdlLibraryAvailable() || PipelineInUse()) {
    return media::DecodeSupportSet{};
  }
  if (aParams.mOptions.contains(
          SupportDecoderParams::Option::HardwareDecoderNotAllowed)) {
    return media::DecodeSupportSet{};
  }
  const VideoInfo* video = aParams.mConfig.GetAsVideoInfo();
  if (!video) {
    return media::DecodeSupportSet{};
  }
  const int videoType =
      webos_ndl::VideoTypeFromMime(aParams.mConfig.mMimeType.get());
  if (videoType < 0 || !SupportsColorDepth(video->mColorDepth, aDiagnostics) ||
      video->mStereoMode != StereoMode::MONO) {
    return media::DecodeSupportSet{};
  }
  const CodecCapability capability = QueryCodecCapability(videoType);
  if (!capability.supported) {
    return media::DecodeSupportSet{};
  }
  const gfx::IntSize size = video->mDisplay;
  if (size.width <= 0 || size.height <= 0) {
    return media::DecodeSupportSet{};
  }
  if (capability.maxWidth > 0 && (size.width > capability.maxWidth ||
                                  size.height > capability.maxHeight)) {
    return media::DecodeSupportSet{};
  }
  return media::DecodeSupport::HardwareDecode;
}

already_AddRefed<MediaDataDecoder> WebOSNDLDecoderModule::CreateVideoDecoder(
    const CreateDecoderParams& aParams) {
  /* Returning nullptr without setting *aParams.mError lets PDMFactory fall
   * back to the software decoder. */
  if (!DeviceDecodingEnabled() || !NdlLibraryAvailable() || PipelineInUse() ||
      !aParams.IsVideo()) {
    return nullptr;
  }
  const VideoInfo& video = aParams.VideoConfig();
  if (aParams.mOptions.contains(
          CreateDecoderParams::Option::HardwareDecoderNotAllowed)) {
    return nullptr;
  }
  const int videoType =
      webos_ndl::VideoTypeFromMime(video.mMimeType.get());
  if (videoType < 0 ||
      video.mColorDepth != gfx::ColorDepth::COLOR_8 ||
      video.mStereoMode != StereoMode::MONO) {
    return nullptr;
  }
  const CodecCapability capability = QueryCodecCapability(videoType);
  if (!capability.supported) {
    return nullptr;
  }
  const gfx::IntSize size = video.mDisplay;
  if (size.width <= 0 || size.height <= 0) {
    return nullptr;
  }
  if (capability.maxWidth > 0 && (size.width > capability.maxWidth ||
                                  size.height > capability.maxHeight)) {
    return nullptr;
  }
  RefPtr<WebOSNDLVideoDecoder> decoder =
      new WebOSNDLVideoDecoder(aParams, videoType, capability.maxFrameRate);
  return decoder.forget();
}

already_AddRefed<MediaDataDecoder> WebOSNDLDecoderModule::CreateAudioDecoder(
    const CreateDecoderParams& aParams) {
  /* Audio stays with the FFmpeg decoder (AAC/MP3/Opus). */
  return nullptr;
}

}  // namespace mozilla
