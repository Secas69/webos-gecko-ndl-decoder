/*
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include <string>
#include <vector>

#include "../src/annexb.h"
#include "test_harness.h"

using webos_ndl::IsAnnexB;
using webos_ndl::IsKeyframe;
using webos_ndl::LengthPrefixedToAnnexB;
using webos_ndl::ParameterSets;
using webos_ndl::ParseAVCConfig;
using webos_ndl::ParseHEVCConfig;
using webos_ndl::PrepareAccessUnit;
using webos_ndl::SampleKind;
using webos_ndl::SplitAnnexB;

namespace {

std::vector<uint8_t> Bytes(std::initializer_list<int> values) {
  std::vector<uint8_t> out;
  for (int value : values) {
    out.push_back(static_cast<uint8_t>(value));
  }
  return out;
}

/* Builds an access unit buffer from NAL unit payloads (Annex-B). */
std::vector<uint8_t> AnnexB(
    std::initializer_list<std::vector<uint8_t>> nals) {
  std::vector<uint8_t> out;
  for (const std::vector<uint8_t>& nal : nals) {
    out.push_back(0);
    out.push_back(0);
    out.push_back(0);
    out.push_back(1);
    out.insert(out.end(), nal.begin(), nal.end());
  }
  return out;
}

/* Length-prefixed variant, 4 byte lengths. */
std::vector<uint8_t> LengthPrefixed(
    std::initializer_list<std::vector<uint8_t>> nals) {
  std::vector<uint8_t> out;
  for (const std::vector<uint8_t>& nal : nals) {
    const uint32_t length = static_cast<uint32_t>(nal.size());
    out.push_back(static_cast<uint8_t>(length >> 24));
    out.push_back(static_cast<uint8_t>(length >> 16));
    out.push_back(static_cast<uint8_t>(length >> 8));
    out.push_back(static_cast<uint8_t>(length));
    out.insert(out.end(), nal.begin(), nal.end());
  }
  return out;
}

/* Minimal avcC with one SPS and one PPS. */
std::vector<uint8_t> AvcC(const std::vector<uint8_t>& sps,
                          const std::vector<uint8_t>& pps) {
  std::vector<uint8_t> out = Bytes({0x01, 0x64, 0x00, 0x28, 0xff, 0xe1});
  out.push_back(static_cast<uint8_t>(sps.size() >> 8));
  out.push_back(static_cast<uint8_t>(sps.size()));
  out.insert(out.end(), sps.begin(), sps.end());
  out.push_back(0x01);
  out.push_back(static_cast<uint8_t>(pps.size() >> 8));
  out.push_back(static_cast<uint8_t>(pps.size()));
  out.insert(out.end(), pps.begin(), pps.end());
  return out;
}

/* Minimal hvcC with one VPS, SPS and PPS array. */
std::vector<uint8_t> HvcC(const std::vector<uint8_t>& vps,
                          const std::vector<uint8_t>& sps,
                          const std::vector<uint8_t>& pps) {
  std::vector<uint8_t> out(22, 0);
  out[0] = 0x01;
  out[21] = 0x03; /* nal_length_size = 4 */
  out.push_back(0x03);
  const std::vector<std::vector<uint8_t>> sets = {vps, sps, pps};
  const uint8_t types[3] = {32, 33, 34};
  for (int i = 0; i < 3; ++i) {
    out.push_back(types[i]);
    out.push_back(0x00);
    out.push_back(0x01);
    out.push_back(static_cast<uint8_t>(sets[i].size() >> 8));
    out.push_back(static_cast<uint8_t>(sets[i].size()));
    out.insert(out.end(), sets[i].begin(), sets[i].end());
  }
  return out;
}

void TestIsAnnexB() {
  CHECK(IsAnnexB(Bytes({0, 0, 1, 0x67}).data(), 4));
  CHECK(IsAnnexB(Bytes({0, 0, 0, 1, 0x67}).data(), 5));
  CHECK(!IsAnnexB(Bytes({0, 0, 0, 2, 0x67}).data(), 5));
  CHECK(!IsAnnexB(Bytes({0x65, 0x88}).data(), 2));
}

void TestParseAvcC() {
  const std::vector<uint8_t> sps = Bytes({0x67, 0x64, 0x00, 0x28, 0xac});
  const std::vector<uint8_t> pps = Bytes({0x68, 0xee, 0x3c, 0x80});
  const std::vector<uint8_t> config = AvcC(sps, pps);
  ParameterSets sets;
  CHECK(ParseAVCConfig(config.data(), config.size(), &sets));
  CHECK(sets.valid);
  CHECK_EQ(sets.nal_length_size, 4);
  CHECK_EQ(sets.nals.size(), static_cast<size_t>(2));
  const std::vector<uint8_t> expected_sps =
      AnnexB({sps});
  const std::vector<uint8_t> expected_pps =
      AnnexB({pps});
  CHECK(sets.nals[0] == expected_sps);
  CHECK(sets.nals[1] == expected_pps);

  /* Length size 2 and truncated input. */
  std::vector<uint8_t> two_byte = AvcC(sps, pps);
  two_byte[4] = 0xfd;
  CHECK(ParseAVCConfig(two_byte.data(), two_byte.size(), &sets));
  CHECK_EQ(sets.nal_length_size, 2);
  std::vector<uint8_t> truncated(config.begin(), config.begin() + 8);
  CHECK(!ParseAVCConfig(truncated.data(), truncated.size(), &sets));
}

void TestParseHvcC() {
  const std::vector<uint8_t> vps = Bytes({0x40, 0x01, 0x0c, 0x01});
  const std::vector<uint8_t> sps = Bytes({0x42, 0x01, 0x01, 0x01, 0x60});
  const std::vector<uint8_t> pps = Bytes({0x44, 0x01, 0xc1});
  const std::vector<uint8_t> config = HvcC(vps, sps, pps);
  ParameterSets sets;
  CHECK(ParseHEVCConfig(config.data(), config.size(), &sets));
  CHECK(sets.valid);
  CHECK_EQ(sets.nal_length_size, 4);
  CHECK_EQ(sets.nals.size(), static_cast<size_t>(3));
  CHECK(sets.nals[0] == AnnexB({vps}));
  CHECK(sets.nals[2] == AnnexB({pps}));
}

void TestLengthPrefixedToAnnexB() {
  const std::vector<uint8_t> idr = Bytes({0x65, 0x88, 0x84, 0x21});
  const std::vector<uint8_t> slice = Bytes({0x41, 0x9a, 0x22});
  const std::vector<uint8_t> input = LengthPrefixed({idr, slice});
  std::vector<uint8_t> output;
  CHECK(LengthPrefixedToAnnexB(input.data(), input.size(), 4, &output));
  const std::vector<uint8_t> expected = AnnexB({idr, slice});
  CHECK(output == expected);

  /* Length pointing beyond the buffer is rejected. */
  std::vector<uint8_t> broken = input;
  broken[3] = 0xff;
  CHECK(!LengthPrefixedToAnnexB(broken.data(), broken.size(), 4, &output));
  CHECK(!LengthPrefixedToAnnexB(input.data(), input.size(), 0, &output));
}

void TestPrepareAccessUnit() {
  ParameterSets sets;
  const std::vector<uint8_t> sps = Bytes({0x67, 0x64, 0x00, 0x28, 0xac});
  const std::vector<uint8_t> pps = Bytes({0x68, 0xee, 0x3c, 0x80});
  const std::vector<uint8_t> config = AvcC(sps, pps);
  CHECK(webos_ndl::ParseExtraData(NDL_VIDEO_TYPE_H264, config.data(),
                                  config.size(), &sets));

  const std::vector<uint8_t> idr_payload = Bytes({0x65, 0x88, 0x84});
  const std::vector<uint8_t> idr = AnnexB({idr_payload});

  /* Annex-B input on a keyframe: parameter sets are prepended. */
  std::vector<uint8_t> out;
  CHECK(PrepareAccessUnit(idr.data(), idr.size(), true, sets, &out) ==
        SampleKind::kAnnexB);
  std::vector<uint8_t> expected = AnnexB({sps});
  const std::vector<uint8_t> expected_pps = AnnexB({pps});
  expected.insert(expected.end(), expected_pps.begin(), expected_pps.end());
  expected.insert(expected.end(), idr.begin(), idr.end());
  CHECK(out == expected);

  /* Annex-B input on a non keyframe stays untouched. */
  CHECK(PrepareAccessUnit(idr.data(), idr.size(), false, sets, &out) ==
        SampleKind::kAnnexB);
  CHECK(out == idr);

  /* Length-prefixed input is converted; keyframes get the parameter sets. */
  const std::vector<uint8_t> prefixed = LengthPrefixed({idr_payload});
  CHECK(PrepareAccessUnit(prefixed.data(), prefixed.size(), true, sets, &out) ==
        SampleKind::kConverted);
  CHECK(out == expected);
  CHECK(PrepareAccessUnit(prefixed.data(), prefixed.size(), false, sets, &out) ==
        SampleKind::kConverted);
  CHECK(out == idr);

  /* Malformed length-prefixed input. */
  std::vector<uint8_t> broken = prefixed;
  broken[3] = 0xff;
  CHECK(PrepareAccessUnit(broken.data(), broken.size(), false, sets, &out) ==
        SampleKind::kInvalid);
  CHECK(PrepareAccessUnit(nullptr, 10, false, sets, &out) ==
        SampleKind::kInvalid);
}

void TestIsKeyframe() {
  const std::vector<uint8_t> idr = AnnexB({Bytes({0x65, 0x88})});
  const std::vector<uint8_t> slice = AnnexB({Bytes({0x41, 0x9a})});
  CHECK(IsKeyframe(NDL_VIDEO_TYPE_H264, idr.data(), idr.size()));
  CHECK(!IsKeyframe(NDL_VIDEO_TYPE_H264, slice.data(), slice.size()));

  const std::vector<uint8_t> hevc_idr =
      AnnexB({Bytes({0x26, 0x01, 0xaf, 0x10})});
  const std::vector<uint8_t> hevc_trail =
      AnnexB({Bytes({0x02, 0x01, 0xd0, 0x11})});
  CHECK(IsKeyframe(NDL_VIDEO_TYPE_H265, hevc_idr.data(), hevc_idr.size()));
  CHECK(!IsKeyframe(NDL_VIDEO_TYPE_H265, hevc_trail.data(), hevc_trail.size()));
}

void TestSplitH264() {
  const std::vector<uint8_t> sps = Bytes({0x67, 0x64, 0x00, 0x28});
  const std::vector<uint8_t> pps = Bytes({0x68, 0xee, 0x3c, 0x80});
  const std::vector<uint8_t> idr = Bytes({0x65, 0x88, 0x84, 0x21});
  /* non-IDR slices: first_mb_in_slice == 0 (0x80 set), second slice of the
   * same picture has a non-zero first_mb_in_slice (0x9a = 1001 1010). */
  const std::vector<uint8_t> slice_a = Bytes({0x41, 0x9a, 0x22});
  const std::vector<uint8_t> slice_b = Bytes({0x41, 0x22, 0x33});
  const std::vector<uint8_t> slice_c = Bytes({0x41, 0x9a, 0x44});
  const std::vector<uint8_t> payload =
      AnnexB({sps, pps, idr, slice_a, slice_b, slice_c});

  int count = 0;
  std::vector<size_t> sizes;
  std::vector<bool> keyframes;
  SplitAnnexB(NDL_VIDEO_TYPE_H264, payload.data(), payload.size(),
              [&](const uint8_t*, size_t size, bool keyframe) {
                ++count;
                sizes.push_back(size);
                keyframes.push_back(keyframe);
              });
  CHECK_EQ(count, 3);
  CHECK_EQ(sizes[0], AnnexB({sps, pps, idr}).size());
  CHECK_EQ(sizes[1], AnnexB({slice_a, slice_b}).size());
  CHECK_EQ(sizes[2], AnnexB({slice_c}).size());
  CHECK(keyframes[0]);
  CHECK(!keyframes[1]);
  CHECK(!keyframes[2]);
}

void TestSplitH264ParameterSetsBetweenFrames() {
  const std::vector<uint8_t> idr = Bytes({0x65, 0x88, 0x84});
  const std::vector<uint8_t> sps = Bytes({0x67, 0x64, 0x00});
  const std::vector<uint8_t> pps = Bytes({0x68, 0xee, 0x3c});
  /* PPS follows the slice of frame 1 and precedes the next picture: it has to
   * land in the second access unit. */
  const std::vector<uint8_t> payload = AnnexB({idr, pps, sps, idr});
  std::vector<size_t> sizes;
  std::vector<size_t> offsets;
  SplitAnnexB(NDL_VIDEO_TYPE_H264, payload.data(), payload.size(),
              [&](const uint8_t* au, size_t size, bool) {
                offsets.push_back(static_cast<size_t>(au - payload.data()));
                sizes.push_back(size);
              });
  CHECK_EQ(sizes.size(), static_cast<size_t>(2));
  CHECK_EQ(sizes[0], AnnexB({idr}).size());
  CHECK_EQ(sizes[1], AnnexB({pps, sps, idr}).size());
  CHECK_EQ(offsets[1], AnnexB({idr}).size());
}

void TestSplitHevc() {
  const std::vector<uint8_t> vps = Bytes({0x40, 0x01, 0x0c, 0x01});
  const std::vector<uint8_t> sps = Bytes({0x42, 0x01, 0x01, 0x01});
  const std::vector<uint8_t> pps = Bytes({0x44, 0x01, 0xc1});
  const std::vector<uint8_t> idr = Bytes({0x26, 0x01, 0xaf, 0x10});
  const std::vector<uint8_t> slice = Bytes({0x02, 0x01, 0xd0, 0x11});
  const std::vector<uint8_t> payload = AnnexB({vps, sps, pps, idr, slice});
  int count = 0;
  std::vector<bool> keyframes;
  SplitAnnexB(NDL_VIDEO_TYPE_H265, payload.data(), payload.size(),
              [&](const uint8_t*, size_t, bool keyframe) {
                ++count;
                keyframes.push_back(keyframe);
              });
  CHECK_EQ(count, 2);
  CHECK(keyframes[0]);
  CHECK(!keyframes[1]);
}

void TestSplitRobustness() {
  /* No start code at all: nothing is emitted. */
  const std::vector<uint8_t> garbage = Bytes({1, 2, 3, 4, 5});
  int count = 0;
  SplitAnnexB(NDL_VIDEO_TYPE_H264, garbage.data(), garbage.size(),
              [&](const uint8_t*, size_t, bool) { ++count; });
  CHECK_EQ(count, 0);

  /* Start code with no payload. */
  const std::vector<uint8_t> empty = Bytes({0, 0, 0, 1});
  SplitAnnexB(NDL_VIDEO_TYPE_H264, empty.data(), empty.size(),
              [&](const uint8_t*, size_t, bool) { ++count; });
  CHECK_EQ(count, 0);
}

}  // namespace

int main() {
  RUN_TEST(TestIsAnnexB);
  RUN_TEST(TestParseAvcC);
  RUN_TEST(TestParseHvcC);
  RUN_TEST(TestLengthPrefixedToAnnexB);
  RUN_TEST(TestPrepareAccessUnit);
  RUN_TEST(TestIsKeyframe);
  RUN_TEST(TestSplitH264);
  RUN_TEST(TestSplitH264ParameterSetsBetweenFrames);
  RUN_TEST(TestSplitHevc);
  RUN_TEST(TestSplitRobustness);
  RETURN_RESULT();
}
