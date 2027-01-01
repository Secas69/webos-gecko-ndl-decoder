/*
 * Punch-through bookkeeping for the NDL video plane.
 *
 * NDL draws the decoded picture into a hardware video plane behind the
 * application window; Gecko only paints transparent placeholder frames. The
 * plane area and the transparent hole in the window have to agree, and neither
 * Gecko's decoder API nor the compositor adapter exposes that rectangle, so it
 * is exchanged through the small files described in src/overlay_channel.h:
 *
 *   WEBOS_NDL_AREA  "x y w h visible" written by the compositor side (wins)
 *   WEBOS_NDL_HOLE  "x y w h visible" written here for the compositor side
 *
 * Without a compositor side the area defaults to the whole app window
 * (WEBOS_NDL_AREA environment value, else WEBOS_XDG_SIZE, else 1920x1080).
 *
 * This file is part of the webos-gecko-ndl-decoder project.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#if !defined(WebOSNDLVideoOverlay_h_)
#  define WebOSNDLVideoOverlay_h_

#  include "overlay_channel.h"

namespace mozilla {

class WebOSNDLVideoOverlay {
 public:
  /* Area for NDL_DirectVideoSetArea() and the hole rectangle. */
  static webos_ndl::OverlayRect ResolveArea();

  /* Publishes the hole rectangle for the compositor adapter. */
  static void PublishHole(const webos_ndl::OverlayRect& aRect, bool aVisible);
};

}  // namespace mozilla

#endif /* WebOSNDLVideoOverlay_h_ */
