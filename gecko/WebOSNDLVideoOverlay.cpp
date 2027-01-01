/*
 * This file is part of the webos-gecko-ndl-decoder project.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include "WebOSNDLVideoOverlay.h"

#include <cstdlib>

namespace mozilla {
namespace {

const char* AreaPath() {
  const char* path = getenv("WEBOS_NDL_AREA");
  return path && *path ? path : nullptr;
}

const char* HolePath() {
  const char* path = getenv("WEBOS_NDL_HOLE");
  return path && *path ? path : nullptr;
}

}  // namespace

webos_ndl::OverlayRect WebOSNDLVideoOverlay::ResolveArea() {
  const char* path = AreaPath();
  webos_ndl::OverlayRect rect;
  if (path && webos_ndl::ReadOverlayRect(path, &rect)) {
    /* An existing file wins, including "nothing to show" (zero size or
     * visible=0). */
    return rect;
  }
  return webos_ndl::DefaultVideoArea();
}

void WebOSNDLVideoOverlay::PublishHole(const webos_ndl::OverlayRect& aRect,
                                       bool aVisible) {
  const char* path = HolePath();
  if (!path) {
    return;
  }
  webos_ndl::OverlayRect rect = aRect;
  rect.visible = aVisible;
  webos_ndl::WriteOverlayRect(path, rect);
}

}  // namespace mozilla
