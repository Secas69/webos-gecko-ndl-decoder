/*
 * WebOS NDL hardware video decoder module for Gecko (Firefox ESR 153).
 *
 * This file is part of the webos-gecko-ndl-decoder project.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#if !defined(WebOSNDLDecoderModule_h_)
#  define WebOSNDLDecoderModule_h_

#  include "PlatformDecoderModule.h"

namespace mozilla {

/*
 * Platform decoder module that hands H.264/HEVC access units to LG's NDL
 * DirectMedia pipeline (libNDL_directmedia.so.1) instead of decoding them in
 * software. NDL decodes on the TV's video decoder and draws into a hardware
 * video plane; Gecko receives transparent placeholder frames (see
 * WebOSNDLVideoDecoder) so that the page layout matches the NDL plane.
 *
 * The module stays inert when libNDL_directmedia.so.1 is missing, when the
 * prefs disable it or after repeated hardware failures; the FFmpeg PDM then
 * decodes in software.
 */
class WebOSNDLDecoderModule final : public PlatformDecoderModule {
 public:
  static already_AddRefed<PlatformDecoderModule> Create();

  nsresult Startup() override;
  const char* Name() const override { return "WebOS NDL hardware decoder"; }

  media::DecodeSupportSet SupportsMimeType(
      const nsACString& aMimeType,
      DecoderDoctorDiagnostics* aDiagnostics) const override;
  media::DecodeSupportSet Supports(
      const SupportDecoderParams& aParams,
      DecoderDoctorDiagnostics* aDiagnostics) const override;

  already_AddRefed<MediaDataDecoder> CreateVideoDecoder(
      const CreateDecoderParams& aParams) override;
  already_AddRefed<MediaDataDecoder> CreateAudioDecoder(
      const CreateDecoderParams& aParams) override;

  /* Failure accounting, bounded by media.webos.ndl.failed-count-threshold. */
  static void ReportHardwareFailure();
  static void ReportHardwareSuccess();

 protected:
  bool SupportsColorDepth(gfx::ColorDepth aColorDepth,
                          DecoderDoctorDiagnostics* aDiagnostics) const override;

 private:
  WebOSNDLDecoderModule() = default;
  ~WebOSNDLDecoderModule() override = default;
};

}  // namespace mozilla

#endif /* WebOSNDLDecoderModule_h_ */
