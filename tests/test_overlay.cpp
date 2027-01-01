/*
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include <cstdio>
#include <cstdlib>
#include <string>

#include "../src/overlay_channel.h"
#include "test_harness.h"

using webos_ndl::DefaultVideoArea;
using webos_ndl::FormatOverlayRect;
using webos_ndl::OverlayRect;
using webos_ndl::ParseOverlayRect;
using webos_ndl::ReadOverlayRect;
using webos_ndl::WriteOverlayRect;

namespace {

void TestParse() {
  OverlayRect rect;
  CHECK(ParseOverlayRect("10 20 640 360 1", &rect));
  CHECK_EQ(rect.x, 10);
  CHECK_EQ(rect.y, 20);
  CHECK_EQ(rect.width, 640);
  CHECK_EQ(rect.height, 360);
  CHECK(rect.visible);
  CHECK(rect.valid());

  CHECK(ParseOverlayRect("1,2,3,4,0", &rect));
  CHECK_EQ(rect.width, 3);
  CHECK(!rect.visible);

  CHECK(ParseOverlayRect("0,0,1920,1080", &rect));
  CHECK(rect.visible);
  CHECK_EQ(rect.width, 1920);

  /* Visibility flag also accepts words. */
  CHECK(ParseOverlayRect("1 2 640 360 false", &rect));
  CHECK(!rect.visible);
  CHECK(ParseOverlayRect("1 2 640 360 true", &rect));
  CHECK(rect.visible);
  CHECK(ParseOverlayRect("1 2 640 360 yes", &rect));
  CHECK(rect.visible);
  CHECK(!ParseOverlayRect("1 2 640 360 maybe", &rect));

  /* A zero-size rectangle is a valid "nothing to show" mark. */
  CHECK(ParseOverlayRect("0 0 0 0 1", &rect));
  CHECK(!rect.visible);
  CHECK(!rect.valid());
  CHECK(ParseOverlayRect("0 0 640 0", &rect));
  CHECK(!rect.visible);

  CHECK(!ParseOverlayRect("", &rect));
  CHECK(!ParseOverlayRect("1 2 3", &rect));
  CHECK(!ParseOverlayRect("0 0 -5 1080", &rect));
  CHECK(!ParseOverlayRect("0 0 99999 1080", &rect));
  CHECK(ParseOverlayRect(FormatOverlayRect(rect), &rect));
}

void TestFileRoundTrip() {
  const std::string path = "/tmp/webos_ndl_test_rect";
  std::remove(path.c_str());
  OverlayRect missing;
  CHECK(!ReadOverlayRect(path, &missing));

  OverlayRect rect;
  rect.x = 128;
  rect.y = 72;
  rect.width = 1280;
  rect.height = 720;
  rect.visible = true;
  CHECK(WriteOverlayRect(path, rect));
  CHECK(!WriteOverlayRect("", rect));

  OverlayRect read;
  CHECK(ReadOverlayRect(path, &read));
  CHECK_EQ(read.x, 128);
  CHECK_EQ(read.y, 72);
  CHECK_EQ(read.width, 1280);
  CHECK_EQ(read.height, 720);
  CHECK(read.visible);

  rect.visible = false;
  CHECK(WriteOverlayRect(path, rect));
  CHECK(ReadOverlayRect(path, &read));
  CHECK(!read.visible);
  std::remove(path.c_str());
  CHECK(!ReadOverlayRect(path, &read));
}

void TestDefaultArea() {
  unsetenv("WEBOS_NDL_AREA");
  unsetenv("WEBOS_XDG_SIZE");
  OverlayRect rect = DefaultVideoArea();
  CHECK_EQ(rect.x, 0);
  CHECK_EQ(rect.width, 1920);
  CHECK_EQ(rect.height, 1080);
  CHECK(rect.visible);

  setenv("WEBOS_XDG_SIZE", "1280x720", 1);
  rect = DefaultVideoArea();
  CHECK_EQ(rect.width, 1280);
  CHECK_EQ(rect.height, 720);

  setenv("WEBOS_NDL_AREA", "100,50,640,360", 1);
  rect = DefaultVideoArea();
  CHECK_EQ(rect.x, 100);
  CHECK_EQ(rect.y, 50);
  CHECK_EQ(rect.width, 640);
  CHECK_EQ(rect.height, 360);

  setenv("WEBOS_NDL_AREA", "garbage", 1);
  rect = DefaultVideoArea();
  CHECK_EQ(rect.x, 0);
  CHECK_EQ(rect.width, 1280);

  /* An explicit zero-size area hides the plane instead of falling back. */
  setenv("WEBOS_NDL_AREA", "0,0,0,0", 1);
  rect = DefaultVideoArea();
  CHECK(!rect.visible);

  unsetenv("WEBOS_NDL_AREA");
  unsetenv("WEBOS_XDG_SIZE");
}

}  // namespace

int main() {
  RUN_TEST(TestParse);
  RUN_TEST(TestFileRoundTrip);
  RUN_TEST(TestDefaultArea);
  RETURN_RESULT();
}
