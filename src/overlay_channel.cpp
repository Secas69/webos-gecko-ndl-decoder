/*
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include "overlay_channel.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace webos_ndl {
namespace {

/* Replaces ',' and '\t' with spaces so that one parser handles both forms. */
std::string Normalise(const std::string& text) {
  std::string out = text;
  for (char& c : out) {
    if (c == ',' || c == '\t' || c == '\r' || c == '\n') {
      c = ' ';
    }
  }
  return out;
}

}  // namespace

std::string OverlayRect::ToString() const {
  char buffer[128];
  std::snprintf(buffer, sizeof(buffer), "%d %d %d %d %d", x, y, width, height,
                visible ? 1 : 0);
  return std::string(buffer);
}

std::string FormatOverlayRect(const OverlayRect& rect) {
  return rect.ToString();
}

bool ParseOverlayRect(const std::string& text, OverlayRect* out) {
  if (!out) {
    return false;
  }
  std::istringstream stream(Normalise(text));
  long long x = 0;
  long long y = 0;
  long long width = 0;
  long long height = 0;
  if (!(stream >> x >> y >> width >> height)) {
    return false;
  }
  /* Same bounds as the compositor side (webos-xdg hole reader). */
  if (x < -8192 || x > 8192 || y < -8192 || y > 8192 || width < 0 ||
      width > 8192 || height < 0 || height > 8192) {
    return false;
  }
  /* Optional visibility flag: 1/0 or true/false, default visible. */
  bool visible = true;
  std::string flag;
  if (stream >> flag) {
    if (flag == "0" || flag == "false" || flag == "no") {
      visible = false;
    } else if (flag == "1" || flag == "true" || flag == "yes") {
      visible = true;
    } else {
      return false;
    }
  }
  out->x = static_cast<int>(x);
  out->y = static_cast<int>(y);
  out->width = static_cast<int>(width);
  out->height = static_cast<int>(height);
  /* A zero-size rectangle means "nothing to show", the same reading the
   * compositor side applies. */
  out->visible = visible && width > 0 && height > 0;
  return true;
}

bool WriteOverlayRect(const std::string& path, const OverlayRect& rect) {
  if (path.empty()) {
    return false;
  }
  const std::string temporary = path + ".tmp";
  FILE* file = std::fopen(temporary.c_str(), "wb");
  if (!file) {
    return false;
  }
  const std::string text = FormatOverlayRect(rect) + "\n";
  const size_t written = std::fwrite(text.data(), 1, text.size(), file);
  const int closed = std::fclose(file);
  if (written != text.size() || closed != 0) {
    std::remove(temporary.c_str());
    return false;
  }
#if defined(_WIN32)
  std::remove(path.c_str()); /* Windows rename() does not replace */
#endif
  if (std::rename(temporary.c_str(), path.c_str()) != 0) {
    std::remove(temporary.c_str());
    return false;
  }
  return true;
}

bool ReadOverlayRect(const std::string& path, OverlayRect* out) {
  if (path.empty() || !out) {
    return false;
  }
  FILE* file = std::fopen(path.c_str(), "rb");
  if (!file) {
    return false;
  }
  char buffer[256];
  const size_t length = std::fread(buffer, 1, sizeof(buffer) - 1, file);
  std::fclose(file);
  buffer[length] = '\0';
  if (length == 0) {
    return false;
  }
  return ParseOverlayRect(std::string(buffer, length), out);
}

OverlayRect DefaultVideoArea() {
  OverlayRect rect;
  const char* area = std::getenv("WEBOS_NDL_AREA");
  if (area && *area) {
    OverlayRect parsed;
    if (ParseOverlayRect(area, &parsed)) {
      return parsed;
    }
  }
  rect.x = 0;
  rect.y = 0;
  rect.visible = true;
  const char* size = std::getenv("WEBOS_XDG_SIZE");
  if (size && *size) {
    int width = 0;
    int height = 0;
    if (std::sscanf(size, "%dx%d", &width, &height) == 2 && width > 0 &&
        height > 0 && width <= 8192 && height <= 8192) {
      rect.width = width;
      rect.height = height;
      return rect;
    }
  }
  rect.width = 1920;
  rect.height = 1080;
  return rect;
}

}  // namespace webos_ndl
