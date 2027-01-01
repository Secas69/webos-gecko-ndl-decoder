/*
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include "annexb.h"

#include <algorithm>
#include <cstring>

namespace webos_ndl {
namespace {

constexpr uint8_t kStartCode[4] = {0, 0, 0, 1};

void AppendStartCode(std::vector<uint8_t>* out) {
  out->insert(out->end(), kStartCode, kStartCode + sizeof(kStartCode));
}

void AppendNal(std::vector<uint8_t>* out, const uint8_t* data, size_t size) {
  AppendStartCode(out);
  out->insert(out->end(), data, data + size);
}

struct NalInfo {
  size_t start_code = 0; /* offset of the start code of this NAL unit */
  size_t header = 0;     /* offset of the first byte after the start code */
  size_t end = 0;        /* offset where the next start code begins (or size) */
  uint8_t type = 0;
  bool vcl = false;
  bool boundary = false;
  bool keyframe = false;
};

bool FindStartCode(const uint8_t* data, size_t size, size_t from,
                   size_t* start_code, size_t* header) {
  if (size < 3) {
    return false;
  }
  for (size_t i = from; i + 3 <= size; ++i) {
    if (data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 0x01) {
      size_t sc = i;
      if (i > from && data[i - 1] == 0) {
        sc = i - 1; /* four byte start code */
      }
      *start_code = sc;
      *header = i + 3;
      return true;
    }
  }
  return false;
}

/* Fills NalInfo from the start codes found in the buffer. */
std::vector<NalInfo> CollectNals(const uint8_t* data, size_t size,
                                 bool hevc) {
  std::vector<NalInfo> nals;
  size_t sc = 0;
  size_t header = 0;
  size_t search_from = 0;
  while (FindStartCode(data, size, search_from, &sc, &header)) {
    NalInfo nal;
    nal.start_code = sc;
    nal.header = header;
    nal.end = size;
    size_t payload = size - header;
    bool valid = false;
    if (hevc) {
      if (payload >= 2) {
        nal.type = static_cast<uint8_t>((data[header] >> 1) & 0x3f);
        nal.vcl = nal.type <= 31;
        nal.keyframe = nal.type >= 16 && nal.type <= 21;
        if (nal.vcl && payload >= 3) {
          nal.boundary = (data[header + 2] & 0x80) != 0;
        }
        valid = true;
      }
    } else {
      if (payload >= 1) {
        nal.type = static_cast<uint8_t>(data[header] & 0x1f);
        nal.vcl = nal.type >= 1 && nal.type <= 5;
        nal.keyframe = nal.type == 5;
        if (nal.vcl && payload >= 2) {
          /* first_mb_in_slice == 0: first bit of the slice header is set */
          nal.boundary = (data[header + 1] & 0x80) != 0;
        }
        valid = true;
      }
    }
    if (!nals.empty()) {
      nals.back().end = sc;
    }
    if (valid) {
      nals.push_back(nal);
    }
    search_from = header;
  }
  return nals;
}

bool ReadU16(const uint8_t* data, size_t size, size_t offset, uint32_t* value) {
  if (offset + 2 > size) {
    return false;
  }
  *value = (static_cast<uint32_t>(data[offset]) << 8) | data[offset + 1];
  return true;
}

}  // namespace

bool IsAnnexB(const uint8_t* data, size_t size) {
  if (size >= 4 && data[0] == 0 && data[1] == 0 && data[2] == 0 &&
      data[3] == 1) {
    return true;
  }
  if (size >= 3 && data[0] == 0 && data[1] == 0 && data[2] == 1) {
    return true;
  }
  return false;
}

bool ParseAVCConfig(const uint8_t* extra, size_t size, ParameterSets* out) {
  if (!extra || size < 7 || !out) {
    return false;
  }
  out->nals.clear();
  out->nal_length_size = (extra[4] & 0x03) + 1;
  out->valid = false;

  size_t offset = 5;
  uint8_t sps_count = extra[offset++] & 0x1f;
  for (uint8_t i = 0; i < sps_count; ++i) {
    uint32_t length = 0;
    if (!ReadU16(extra, size, offset, &length)) {
      return false;
    }
    offset += 2;
    if (length == 0 || offset > size || length > size - offset) {
      return false;
    }
    std::vector<uint8_t> nal;
    AppendNal(&nal, extra + offset, length);
    out->nals.push_back(std::move(nal));
    offset += length;
  }

  if (offset >= size) {
    return false;
  }
  uint8_t pps_count = extra[offset++];
  for (uint8_t i = 0; i < pps_count; ++i) {
    uint32_t length = 0;
    if (!ReadU16(extra, size, offset, &length)) {
      return false;
    }
    offset += 2;
    if (length == 0 || offset > size || length > size - offset) {
      return false;
    }
    std::vector<uint8_t> nal;
    AppendNal(&nal, extra + offset, length);
    out->nals.push_back(std::move(nal));
    offset += length;
  }

  out->valid = !out->nals.empty();
  return out->valid;
}

bool ParseHEVCConfig(const uint8_t* extra, size_t size, ParameterSets* out) {
  if (!extra || size < 23 || !out) {
    return false;
  }
  out->nals.clear();
  out->nal_length_size = (extra[21] & 0x03) + 1;
  out->valid = false;

  size_t offset = 22;
  uint8_t array_count = extra[offset++];
  for (uint8_t array = 0; array < array_count; ++array) {
    if (offset + 3 > size) {
      return false;
    }
    offset++; /* array_completeness + NAL_unit_type */
    uint16_t count = static_cast<uint16_t>((extra[offset] << 8) |
                                           extra[offset + 1]);
    offset += 2;
    for (uint16_t i = 0; i < count; ++i) {
      uint32_t length = 0;
      if (!ReadU16(extra, size, offset, &length)) {
        return false;
      }
      offset += 2;
      if (length == 0 || offset > size || length > size - offset) {
        return false;
      }
      std::vector<uint8_t> nal;
      AppendNal(&nal, extra + offset, length);
      out->nals.push_back(std::move(nal));
      offset += length;
    }
  }

  out->valid = !out->nals.empty();
  return out->valid;
}

bool ParseExtraData(int video_type, const uint8_t* extra, size_t size,
                    ParameterSets* out) {
  if (!out) {
    return false;
  }
  out->nals.clear();
  out->nal_length_size = 4;
  out->valid = false;
  if (!extra || size == 0) {
    return false;
  }
  if (video_type == NDL_VIDEO_TYPE_H264) {
    return ParseAVCConfig(extra, size, out);
  }
  if (video_type == NDL_VIDEO_TYPE_H265) {
    return ParseHEVCConfig(extra, size, out);
  }
  return false;
}

bool LengthPrefixedToAnnexB(const uint8_t* data, size_t size,
                            int nal_length_size, std::vector<uint8_t>* out) {
  if (!data || !out || nal_length_size < 1 || nal_length_size > 4) {
    return false;
  }
  out->clear();
  size_t offset = 0;
  const size_t length_size = static_cast<size_t>(nal_length_size);
  while (offset < size) {
    if (offset > size || length_size > size - offset) {
      out->clear();
      return false;
    }
    uint32_t length = 0;
    for (int i = 0; i < nal_length_size; ++i) {
      length = (length << 8) | data[offset + i];
    }
    offset += length_size;
    if (length == 0 || offset > size || static_cast<size_t>(length) > size - offset) {
      out->clear();
      return false;
    }
    AppendNal(out, data + offset, length);
    offset += length;
  }
  if (out->empty()) {
    return false;
  }
  return true;
}

SampleKind PrepareAccessUnit(const uint8_t* data, size_t size, bool keyframe,
                             const ParameterSets& params,
                             std::vector<uint8_t>* out) {
  if (!data || size == 0 || !out) {
    return SampleKind::kInvalid;
  }
  if (IsAnnexB(data, size)) {
    out->assign(data, data + size);
    if (keyframe && params.valid && !params.nals.empty()) {
      std::vector<uint8_t> prefixed;
      prefixed.reserve(size + 64);
      for (const std::vector<uint8_t>& nal : params.nals) {
        prefixed.insert(prefixed.end(), nal.begin(), nal.end());
      }
      prefixed.insert(prefixed.end(), data, data + size);
      out->swap(prefixed);
    }
    return SampleKind::kAnnexB;
  }

  if (!LengthPrefixedToAnnexB(data, size, params.nal_length_size, out)) {
    return SampleKind::kInvalid;
  }
  if (keyframe && params.valid && !params.nals.empty()) {
    std::vector<uint8_t> prefixed;
    prefixed.reserve(out->size() + 64);
    for (const std::vector<uint8_t>& nal : params.nals) {
      prefixed.insert(prefixed.end(), nal.begin(), nal.end());
    }
    prefixed.insert(prefixed.end(), out->begin(), out->end());
    out->swap(prefixed);
  }
  return SampleKind::kConverted;
}

bool IsKeyframe(int video_type, const uint8_t* data, size_t size) {
  bool hevc = video_type == NDL_VIDEO_TYPE_H265;
  std::vector<NalInfo> nals = CollectNals(data, size, hevc);
  for (const NalInfo& nal : nals) {
    if (nal.keyframe) {
      return true;
    }
  }
  return false;
}

void SplitAnnexB(int video_type, const uint8_t* data, size_t size,
                 const std::function<void(const uint8_t*, size_t, bool)>& on_au) {
  if (!data || size == 0 || !on_au) {
    return;
  }
  bool hevc = video_type == NDL_VIDEO_TYPE_H265;
  uint8_t aud_type = hevc ? 35 : 9;
  std::vector<NalInfo> nals = CollectNals(data, size, hevc);
  if (nals.empty()) {
    return;
  }

  size_t begin = 0;
  while (begin < nals.size()) {
    size_t index = begin;
    bool has_vcl = false;
    size_t last_vcl = static_cast<size_t>(-1);
    bool keyframe = false;

    while (index < nals.size()) {
      const NalInfo& nal = nals[index];
      if (index > begin) {
        if (nal.vcl && has_vcl && nal.boundary) {
          break; /* a new picture starts here */
        }
        if (has_vcl && nal.type == aud_type) {
          break; /* access unit delimiter starts a new access unit */
        }
      }
      if (nal.vcl) {
        has_vcl = true;
        last_vcl = index;
      }
      if (nal.keyframe) {
        keyframe = true;
      }
      ++index;
    }

    /* Non-VCL NAL units that follow the last slice of this access unit belong
     * to the next one (parameter sets, SEI, delimiter). */
    size_t next_begin = index;
    if (has_vcl && last_vcl != static_cast<size_t>(-1) &&
        index < nals.size() && nals[index].vcl) {
      next_begin = last_vcl + 1;
    }
    if (next_begin <= begin) {
      next_begin = begin + 1; /* guarantee progress */
    }

    size_t au_start = nals[begin].start_code;
    size_t au_end = next_begin < nals.size() ? nals[next_begin].start_code : size;
    if (au_end <= au_start) {
      au_end = nals[begin].end;
    }
    if (au_end > size) {
      au_end = size;
    }
    /* The access unit keeps the original bytes up to the next start code;
     * zero bytes in front of a start code (trailing_zero_8bits or a CABAC zero
     * word) are left untouched so no payload is lost. */
    if (au_end > au_start) {
      on_au(data + au_start, au_end - au_start, keyframe);
    }
    begin = next_begin;
  }
}

}  // namespace webos_ndl
