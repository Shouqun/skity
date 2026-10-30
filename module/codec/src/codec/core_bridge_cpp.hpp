// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MODULE_CODEC_SRC_CODEC_CORE_BRIDGE_CPP_HPP
#define MODULE_CODEC_SRC_CODEC_CORE_BRIDGE_CPP_HPP
#include <algorithm>
#include <iterator>
#include <memory>
#include <skity/graphic/color_space.hpp>
#include <skity/io/data.hpp>
#include <skity/io/pixmap.hpp>
#include <utility>

// Recovery mode reaches the core through C++ only and does not put the C ABI
// headers on the codec include path. Mirror the plain color space descriptor
// that the shared codec sources exchange with the bridge (skity_types.h).
typedef enum {
  SKITY_COLOR_SPACE_SRGB = 0,
  SKITY_COLOR_SPACE_SRGB_LINEAR,
  SKITY_COLOR_SPACE_DISPLAY_P3,
  SKITY_COLOR_SPACE_PARAMETRIC,
  SKITY_COLOR_SPACE_ADOBE_RGB,
} skity_color_space_kind;

typedef struct skity_color_space_info {
  skity_color_space_kind kind;
  float transfer_fn[7];
  float gamut_xyz[9];
} skity_color_space_info;

namespace skity {
namespace core_bridge {
inline std::shared_ptr<Data> MakeDataWithCopy(const void* data, size_t length) {
  return Data::MakeWithCopy(data, length);
}
inline std::shared_ptr<Data> MakeDataFromMalloc(void* data, size_t length) {
  return Data::MakeFromMalloc(data, length);
}
inline std::shared_ptr<Pixmap> MakePixmap(std::shared_ptr<Data> data,
                                          size_t row_bytes, uint32_t width,
                                          uint32_t height, AlphaType alpha_type,
                                          ColorType color_type) {
  if (!data || !width || !height) return nullptr;
  return std::make_shared<Pixmap>(std::move(data), row_bytes, width, height,
                                  alpha_type, color_type);
}
inline std::shared_ptr<Pixmap> MakePixmapAlloc(uint32_t width, uint32_t height,
                                               AlphaType alpha_type,
                                               ColorType color_type) {
  if (!width || !height) return nullptr;
  return std::make_shared<Pixmap>(width, height, alpha_type, color_type);
}
inline bool SetPixmapColorInfo(Pixmap* pixmap, AlphaType alpha_type,
                               ColorType color_type) {
  return pixmap && pixmap->SetColorInfo(alpha_type, color_type);
}

// Same results as skity_pixmap_set_color_space: metadata only, no pixel
// conversion; an invalid parametric description is refused.
inline bool SetPixmapColorSpace(Pixmap* pixmap,
                                const skity_color_space_info& info) {
  if (pixmap == nullptr ||
      (info.kind == SKITY_COLOR_SPACE_PARAMETRIC &&
       !ColorSpace::MakeRGB(info.transfer_fn, info.gamut_xyz))) {
    return false;
  }
  std::shared_ptr<const ColorSpace> space;
  switch (info.kind) {
    case SKITY_COLOR_SPACE_SRGB:
      space = ColorSpace::SRGB();
      break;
    case SKITY_COLOR_SPACE_SRGB_LINEAR:
      space = ColorSpace::SRGBLinear();
      break;
    case SKITY_COLOR_SPACE_DISPLAY_P3:
      space = ColorSpace::DisplayP3();
      break;
    case SKITY_COLOR_SPACE_ADOBE_RGB:
      space = ColorSpace::AdobeRGB();
      break;
    case SKITY_COLOR_SPACE_PARAMETRIC:
    default:
      space = ColorSpace::MakeRGB(info.transfer_fn, info.gamut_xyz);
      if (!space) {
        space = ColorSpace::SRGB();
      }
      break;
  }
  return pixmap->SetColorInfo(pixmap->GetAlphaType(), pixmap->GetColorType(),
                              std::move(space));
}

// Same results as skity_pixmap_get_color_space: an undeclared space reads
// back as the canonical sRGB values.
inline bool GetPixmapColorSpace(Pixmap* pixmap,
                                skity_color_space_info* out_info) {
  if (pixmap == nullptr || out_info == nullptr) {
    return false;
  }
  const auto& space =
      pixmap->GetColorSpace() ? pixmap->GetColorSpace() : ColorSpace::SRGB();
  switch (space->kind) {
    case ColorSpace::Kind::kSRGB:
      out_info->kind = SKITY_COLOR_SPACE_SRGB;
      break;
    case ColorSpace::Kind::kSRGBLinear:
      out_info->kind = SKITY_COLOR_SPACE_SRGB_LINEAR;
      break;
    case ColorSpace::Kind::kDisplayP3:
      out_info->kind = SKITY_COLOR_SPACE_DISPLAY_P3;
      break;
    case ColorSpace::Kind::kAdobeRGB:
      out_info->kind = SKITY_COLOR_SPACE_ADOBE_RGB;
      break;
    case ColorSpace::Kind::kParametric:
      out_info->kind = SKITY_COLOR_SPACE_PARAMETRIC;
      break;
  }
  std::copy(std::begin(space->transfer_fn), std::end(space->transfer_fn),
            out_info->transfer_fn);
  std::copy(std::begin(space->gamut_xyz), std::end(space->gamut_xyz),
            out_info->gamut_xyz);
  return true;
}

inline bool GamutFromChromaticities(const float chromaticities[8],
                                    float gamut_xyz[9]) {
  return ColorSpace::GamutFromChromaticities(chromaticities, gamut_xyz);
}

inline bool ChromaticitiesFromGamut(const float gamut_xyz[9],
                                    float chromaticities[8]) {
  return ColorSpace::ChromaticitiesFromGamut(gamut_xyz, chromaticities);
}
}  // namespace core_bridge
}  // namespace skity
#endif
