/*
 * Tests for the NDL library loader and codec helpers, without a device.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include <cstdlib>
#include <cstring>
#include <string>

#include "../src/ndl_api.h"
#include "test_harness.h"

using webos_ndl::NdlCodecLimits;
using webos_ndl::NdlLibrary;
using webos_ndl::QueryMaxVideoResolution;
using webos_ndl::VideoTypeFromMime;
using webos_ndl::VideoTypeName;

namespace {

void TestMissingLibrary() {
  setenv("WEBOS_NDL_LIBRARY", "/nonexistent/libNDL_directmedia.so.1", 1);
  NdlLibrary* library = NdlLibrary::Get();
  CHECK(library == nullptr);
  /* Second call keeps returning the cached result. */
  CHECK(NdlLibrary::Get() == nullptr);
}

void TestCodecMapping() {
  CHECK_EQ(VideoTypeFromMime("video/avc"), static_cast<int>(NDL_VIDEO_TYPE_H264));
  CHECK_EQ(VideoTypeFromMime("video/hevc"), static_cast<int>(NDL_VIDEO_TYPE_H265));
  CHECK_EQ(VideoTypeFromMime("video/vp9"), static_cast<int>(NDL_VIDEO_TYPE_VP9));
  CHECK_EQ(VideoTypeFromMime("video/av1"), static_cast<int>(NDL_VIDEO_TYPE_AV1));
  CHECK_EQ(VideoTypeFromMime("audio/mp4a-latm"), -1);
  CHECK_EQ(VideoTypeFromMime(nullptr), -1);

  CHECK_EQ(std::string(VideoTypeName(NDL_VIDEO_TYPE_H264)), std::string("h264"));
  CHECK_EQ(std::string(VideoTypeName(NDL_VIDEO_TYPE_H265)), std::string("hevc"));
  CHECK_EQ(std::string(VideoTypeName(NDL_VIDEO_TYPE_VP9)), std::string("vp9"));
  CHECK_EQ(std::string(VideoTypeName(NDL_VIDEO_TYPE_AV1)), std::string("av1"));
  CHECK_EQ(std::string(VideoTypeName(99)), std::string("unknown"));
}

void TestCapabilityQueryWithoutLibrary() {
  NdlCodecLimits limits;
  /* No media-resource-calculator on the build machine: must fail cleanly. */
  CHECK(!QueryMaxVideoResolution(NDL_VIDEO_TYPE_H264, &limits));
  CHECK(!QueryMaxVideoResolution(NDL_VIDEO_TYPE_VP9, &limits));
  CHECK(!QueryMaxVideoResolution(NDL_VIDEO_TYPE_H264, nullptr));
}

}  // namespace

int main() {
  RUN_TEST(TestMissingLibrary);
  RUN_TEST(TestCodecMapping);
  RUN_TEST(TestCapabilityQueryWithoutLibrary);
  RETURN_RESULT();
}
