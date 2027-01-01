/*
 * H.264/HEVC Annex-B helpers: parameter set parsing from avcC/hvcC, conversion
 * of length-prefixed samples, and splitting of an Annex-B elementary stream
 * into access units.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef WEBOS_NDL_ANNEXB_H_
#define WEBOS_NDL_ANNEXB_H_

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "ndl_abi.h"

namespace webos_ndl {

/* True when the buffer begins with an Annex-B start code (00 00 01 / 00 00 00 01). */
bool IsAnnexB(const uint8_t* data, size_t size);

/*
 * Parameter sets (VPS/SPS/PPS) of a stream, each entry already framed as an
 * Annex-B NAL unit (start code included).
 */
struct ParameterSets {
  int nal_length_size = 4;
  std::vector<std::vector<uint8_t>> nals;
  bool valid = false;
};

/* Parse an AVCDecoderConfigurationRecord (avcC, H.264). */
bool ParseAVCConfig(const uint8_t* extra, size_t size, ParameterSets* out);

/* Parse an HEVCDecoderConfigurationRecord (hvcC, HEVC). */
bool ParseHEVCConfig(const uint8_t* extra, size_t size, ParameterSets* out);

/* Parse extra data for the given NdlVideoType. */
bool ParseExtraData(int video_type, const uint8_t* extra, size_t size,
                    ParameterSets* out);

/*
 * Convert length-prefixed NAL units (MP4/AVCC style) to Annex-B.
 * Returns false when the buffer is malformed (length outside the buffer).
 */
bool LengthPrefixedToAnnexB(const uint8_t* data, size_t size,
                            int nal_length_size, std::vector<uint8_t>* out);

enum class SampleKind {
  kAnnexB,    /* passed through unchanged (keyframes get the parameter sets) */
  kConverted, /* length-prefixed input, converted to Annex-B */
  kInvalid,   /* malformed buffer */
};

/*
 * Builds the buffer that is handed to NDL_DirectVideoPlay(): Annex-B access
 * unit. Parameter sets are prepended to keyframes.
 */
SampleKind PrepareAccessUnit(const uint8_t* data, size_t size, bool keyframe,
                             const ParameterSets& params,
                             std::vector<uint8_t>* out);

/* True when the access unit contains an IDR (H.264) or IRAP (HEVC) slice. */
bool IsKeyframe(int video_type, const uint8_t* data, size_t size);

/*
 * Splits an Annex-B elementary stream into access units and invokes
 * on_au(au_start, au_size, keyframe) for each of them. The callback pointer
 * stays valid for the duration of the call.
 */
void SplitAnnexB(int video_type, const uint8_t* data, size_t size,
                 const std::function<void(const uint8_t*, size_t, bool)>& on_au);

}  // namespace webos_ndl

#endif /* WEBOS_NDL_ANNEXB_H_ */
