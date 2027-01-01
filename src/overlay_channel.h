/*
 * Rectangle channel between the decoder side (NDL plane area) and a compositor
 * side that punches the transparent hole into the window surface.
 *
 * NDL DirectMedia draws into a hardware video plane behind the application
 * window; the window itself has to keep a transparent rectangle where the
 * plane shows through. Neither Gecko's decode API nor the adapter library expose
 * that rectangle, so it is exchanged through two small text files whose paths
 * come from the environment:
 *
 *   WEBOS_NDL_HOLE  decoder -> compositor: "x y w h visible"
 *   WEBOS_NDL_AREA  compositor -> decoder: "x y w h visible"
 *
 * Because both sides may be in different processes, each file is rewritten
 * atomically (temp file + rename).
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef WEBOS_NDL_OVERLAY_CHANNEL_H_
#define WEBOS_NDL_OVERLAY_CHANNEL_H_

#include <string>

namespace webos_ndl {

struct OverlayRect {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
  bool visible = false;

  bool valid() const { return width > 0 && height > 0; }
  std::string ToString() const;
};

/* Parses "x y w h [visible]" or "x,y,w,h[,visible]"; visible is 0/1/true/false. */
bool ParseOverlayRect(const std::string& text, OverlayRect* out);

std::string FormatOverlayRect(const OverlayRect& rect);

/* Writes the rectangle atomically to path (no-op when path is empty). */
bool WriteOverlayRect(const std::string& path, const OverlayRect& rect);

/*
 * Reads the rectangle from path. Returns false when the file is missing or
 * malformed; a well-formed rectangle with zero width or height is returned with
 * visible == false ("nothing to show").
 */
bool ReadOverlayRect(const std::string& path, OverlayRect* out);

/*
 * Rectangle for the NDL video plane when nothing else is known:
 *   WEBOS_NDL_AREA   "x,y,w,h" or "x y w h" (explicit area)
 *   WEBOS_XDG_SIZE   "WxH" (window size of the browser, becomes 0,0,W,H)
 *   fallback         0,0,1920,1080
 */
OverlayRect DefaultVideoArea();

}  // namespace webos_ndl

#endif /* WEBOS_NDL_OVERLAY_CHANNEL_H_ */
