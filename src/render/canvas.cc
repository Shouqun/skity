// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <skity/graphic/path_builder.hpp>
#include <skity/io/pixmap.hpp>

#if defined(SKITY_CPP_ALLOCATION_RECOVERY)
#include <optional>
#endif
#include <skity/render/canvas.hpp>
#include <skity/text/font.hpp>
#include <skity/text/text_blob.hpp>
#include <skity/text/utf.hpp>

#include "src/geometry/math.hpp"
#include "src/graphic/path_priv.hpp"
#include "src/logging.hpp"
#include "src/render/canvas_state.hpp"

namespace skity {

Canvas::Canvas(Rect cull_rect) {
  canvas_state_ = std::make_unique<CanvasState>();
  global_clip_bounds_stack_.push_back(cull_rect);
}

Canvas::~Canvas() = default;

int Canvas::Save() {
#if defined(SKITY_CPP_ALLOCATION_RECOVERY)
  // Each backend save commits only after its own allocation succeeds. Keep
  // the common stacks transactional if any later preparation refuses.
  const int previous = save_count_;
  bool clip_saved = false;
  bool matrix_saved = false;
  try {
    if (tracing_canvas_state_) {
      global_clip_bounds_stack_.push_back(global_clip_bounds_stack_.back());
      clip_saved = true;
      canvas_state_->Save();
      matrix_saved = true;
    }
    ++save_count_;
    this->InternalSave();
  } catch (...) {
    save_count_ = previous;
    if (matrix_saved) canvas_state_->Restore();
    if (clip_saved) global_clip_bounds_stack_.pop_back();
    throw;
  }
  return previous;
#else
  save_count_ += 1;

  if (tracing_canvas_state_) {
    global_clip_bounds_stack_.push_back(global_clip_bounds_stack_.back());
    canvas_state_->Save();
  }

  this->InternalSave();
  return this->GetSaveCount() - 1;
#endif
}

void Canvas::Restore() {
  if (save_count_ > 1) {
    save_count_ -= 1;
    if (tracing_canvas_state_) {
      global_clip_bounds_stack_.pop_back();
      canvas_state_->Restore();
    }
    this->InternalRestore();
  }
}

int Canvas::GetSaveCount() const { return save_count_; }

void Canvas::RestoreToCount(int count) {
  if (count < 1) {
    count = 1;
  }

  if (count >= save_count_) {
    return;
  }

  if (count < 1) {
    count = 1;
  }

  int n = save_count_ - count;
  for (int i = 0; i < n; ++i) {
    this->Restore();
  }
}

void Canvas::Translate(float dx, float dy) {
  if (tracing_canvas_state_) {
    canvas_state_->Translate(dx, dy);
  }
  OnTranslate(dx, dy);
}

void Canvas::Scale(float sx, float sy) {
  if (tracing_canvas_state_) {
    canvas_state_->Scale(sx, sy);
  }
  OnScale(sx, sy);
}

void Canvas::Rotate(float degrees) {
  if (tracing_canvas_state_) {
    canvas_state_->Rotate(degrees);
  }
  OnRotate(degrees);
}

void Canvas::Rotate(float degrees, float px, float py) {
  if (tracing_canvas_state_) {
    canvas_state_->Rotate(degrees, px, py);
  }
  OnRotate(degrees, px, py);
}

void Canvas::Skew(float sx, float sy) {
  if (tracing_canvas_state_) {
    canvas_state_->Skew(sx, sy);
  }
  OnSkew(sx, sy);
}

void Canvas::Concat(const Matrix &matrix) {
  if (tracing_canvas_state_) {
    canvas_state_->Concat(matrix);
  }
  OnConcat(matrix);
}

void Canvas::SetMatrix(const Matrix &matrix) {
  if (tracing_canvas_state_) {
    canvas_state_->SetMatrix(matrix);
  }
  OnSetMatrix(matrix);
}

void Canvas::ResetMatrix() {
  if (tracing_canvas_state_) {
    canvas_state_->ResetMatrix();
  }
  OnResetMatrix();
}

Matrix Canvas::GetTotalMatrix() const {
  return GetCanvasState()->GetTotalMatrix();
}

void Canvas::ClipRect(const Rect &rect, ClipOp op) {
  if (tracing_canvas_state_) {
    CalculateGlobalClipBounds(rect, op);
  }
  this->OnClipRect(rect, op);
}

void Canvas::ClipRRect(const RRect &rrect, ClipOp op) {
  if (tracing_canvas_state_) {
    CalculateGlobalClipBounds(rrect.GetBounds(), op);
  }
  this->OnClipRRect(rrect, op);
}

void Canvas::OnClipRect(const Rect &rect, ClipOp op) {
  PathBuilder builder;
  builder.AddRect(rect);
  Path path = builder.Detach();
  path.SetConvexityType(Path::ConvexityType::kConvex);

  this->OnClipPath(path, op);
}

void Canvas::OnClipRRect(const RRect &rrect, ClipOp op) {
  PathBuilder builder;
  builder.AddRRect(rrect);
  Path path = builder.Detach();
  path.SetConvexityType(Path::ConvexityType::kConvex);
  this->OnClipPath(path, op);
}

void Canvas::ClipPath(const Path &path, ClipOp op) {
  if (tracing_canvas_state_) {
    CalculateGlobalClipBounds(path.GetBounds(), op);
  }
  this->OnClipPath(path, op);
}

void Canvas::DrawLine(float x0, float y0, float x1, float y1,
                      const Paint &paint) {
  // specify call draw line can only have stroke style.
  // If pass default paint need to force change paint.style to stroke
  Paint wp{paint};
  if (wp.GetStyle() != Paint::kStroke_Style) {
    wp.SetStyle(Paint::kStroke_Style);
  }

  this->OnDrawLine(x0, y0, x1, y1, wp);
}

void Canvas::DrawCircle(float cx, float cy, float radius, Paint const &paint) {
  this->OnDrawCircle(cx, cy, radius, paint);
}

void Canvas::DrawArc(Rect const &oval, float startAngle, float sweepAngle,
                     bool useCenter, Paint const &paint) {
  if (FloatNearlyZero(sweepAngle)) {
    return;
  }

  if (FloatNearlyZero(oval.Width()) || FloatNearlyZero(oval.Height())) {
    return;
  }

  PathBuilder builder;
  bool isFillNoPathEffect =
      paint.GetStyle() == Paint::kFill_Style && !paint.GetPathEffect();

  PathPriv::CreateDrawArcPath(&builder, oval, startAngle, sweepAngle, useCenter,
                              isFillNoPathEffect);

  this->OnDrawPath(builder.Detach(), paint);
}

void Canvas::DrawOval(Rect const &oval, Paint const &paint) {
  this->OnDrawOval(oval, paint);
}

void Canvas::DrawRect(Rect const &rect, Paint const &paint) {
  this->OnDrawRect(rect, paint);
}

void Canvas::DrawRRect(RRect const &rrect, Paint const &paint) {
  this->OnDrawRRect(rrect, paint);
}

void Canvas::DrawRoundRect(Rect const &rect, float rx, float ry,
                           Paint const &paint) {
  this->OnDrawRoundRect(rect, rx, ry, paint);
}

void Canvas::DrawDRRect(RRect const &outer, RRect const &inner,
                        Paint const &paint) {
  if (outer.GetBounds().IsEmpty()) {
    return;
  }

  if (inner.GetBounds().IsEmpty()) {
    this->DrawRRect(outer, paint);
    return;
  }

  if (!outer.GetBounds().Contains(inner.GetBounds())) {
    return;
  }

  this->OnDrawDRRect(outer, inner, paint);
}

void Canvas::DrawPath(const Path &path, const Paint &paint) {
  // A path with a NaN or infinite point has empty bounds, so a recording
  // could not index it, while the stroker would still draw its finite
  // segments. Draw nothing for it on every canvas.
  if (!path.IsFinite()) {
    return;
  }

  this->OnDrawPath(path, paint);
}

void Canvas::DrawColor(Color color, BlendMode mode) {
  this->DrawColor(Color4fFromColor(color), mode);
}

void Canvas::DrawColor(Color4f color, BlendMode mode) {
  Paint paint;
  paint.SetFillColor(color);
  paint.SetBlendMode(mode);

  this->DrawPaint(paint);
}

void Canvas::DrawPaint(const Paint &paint) { this->OnDrawPaint(paint); }

int Canvas::SaveLayer(const Rect &bounds, const Paint &paint) {
#if defined(SKITY_CPP_ALLOCATION_RECOVERY)
  const Rect saved_bounds = bounds;
  const Paint saved_paint = paint;
  if (saved_bounds.IsEmpty() || QuickReject(saved_bounds)) {
    const int previous = Save();
    try {
      ClipRect(Rect::MakeEmpty());
    } catch (...) {
      Restore();
      throw;
    }
    return previous;
  }
  const int previous = save_count_;
  std::optional<LayerState> prepared;
  bool clip_saved = false;
  try {
    if (tracing_canvas_state_) {
      prepared.emplace(canvas_state_->PrepareLayerSave());
      global_clip_bounds_stack_.push_back(global_clip_bounds_stack_.back());
      clip_saved = true;
      CalculateGlobalClipBounds(saved_bounds, ClipOp::kIntersect);
    }
    ++save_count_;
    OnSaveLayer(saved_bounds, saved_paint);
  } catch (...) {
    save_count_ = previous;
    if (clip_saved) global_clip_bounds_stack_.pop_back();
    throw;
  }
  if (prepared) canvas_state_->CommitLayerSave(std::move(*prepared));
  return previous;
#else

  if (bounds.IsEmpty() || QuickReject(bounds)) {
    LOGW(
        "Bounds of saving layer is empty or outside global clip bounds, no "
        "layer is saving and no other draw "
        "will effect until restore() is called");

    int depth = Save();
    ClipRect(Rect::MakeEmpty());
    return depth;
  }

  save_count_++;
  if (tracing_canvas_state_) {
    global_clip_bounds_stack_.push_back(global_clip_bounds_stack_.back());
    CalculateGlobalClipBounds(bounds, ClipOp::kIntersect);
  }

  OnSaveLayer(bounds, paint);
  if (tracing_canvas_state_) {
    canvas_state_->SaveLayer(bounds, paint);
  }
  return save_count_ - 1;
#endif
}

void Canvas::Flush() { this->OnFlush(); }

void Canvas::DrawSimpleText(const char *text, float x, float y,
                            Paint const &paint) {
  this->DrawSimpleText2(text, x, y, paint);
}

void Canvas::DrawSimpleText2(const char *text, float x, float y,
                             const Paint &paint) {
  auto typeface = Typeface::GetDefaultTypeface();
  if (paint.GetTypeface()) {
    typeface = paint.GetTypeface();
  }
  if (!typeface) {
    return;
  }

  Paint work_paint{paint};
  work_paint.SetTypeface(typeface);

  skity::TextBlobBuilder builder;

  auto blob = builder.BuildTextBlob(text, work_paint);

  this->DrawTextBlob(blob, x, y, work_paint);
}

Vec2 Canvas::SimpleTextBounds(const char *text, const Paint &paint) {
  std::vector<const GlyphData *> glyphs;
  std::vector<Unichar> code_points;
  if (!UTF::UTF8ToCodePoint(text, std::strlen(text), code_points)) {
    return {0.f, 0.f};
  }

  auto typeface = paint.GetTypeface() ? paint.GetTypeface()
                                      : Typeface::GetDefaultTypeface();
  if (!typeface) {
    return {0.f, 0.f};
  }

  std::vector<GlyphID> glyph_id(code_points.size());
  typeface->UnicharsToGlyphs(code_points.data(), code_points.size(),
                             glyph_id.data());

  glyphs.resize(glyph_id.size());

  Font font(typeface, paint.GetTextSize());
  font.LoadGlyphMetrics(glyph_id.data(), glyph_id.size(), glyphs.data(), paint);
  float total_width = 0.f;
  float max_height = 0.f;
  for (auto &glyph : glyphs) {
    total_width += glyph->AdvanceX();
    max_height = std::max(max_height, glyph->GetHeight());
  }
  return {total_width, max_height};
}

void Canvas::DrawTextBlob(const TextBlob *blob, float x, float y,
                          const Paint &paint) {
  if (blob == nullptr) {
    // prevent null pointer abort when text renderer is not enable
    return;
  }

  this->OnDrawBlob(blob, x, y, paint);
}

void Canvas::DrawTextBlob(const std::shared_ptr<TextBlob> &blob, float x,
                          float y, const Paint &paint) {
  if (!blob) {
    return;
  }
  this->OnDrawBlob(blob, x, y, paint);
}

void Canvas::OnDrawBlob(const std::shared_ptr<TextBlob> &blob, float x, float y,
                        const Paint &paint) {
  this->OnDrawBlob(blob.get(), x, y, paint);
}

void Canvas::DrawImage(const std::shared_ptr<Image> &image, float x, float y) {
  this->DrawImage(image, x, y, SamplingOptions());
}

void Canvas::DrawImage(const std::shared_ptr<Image> &image, float x, float y,
                       const SamplingOptions &sampling, const Paint *paint) {
  if (!image) {
    return;
  }
  auto src = Rect::MakeWH(image->Width(), image->Height());
  auto dst = Rect::MakeXYWH(x, y, src.Width(), src.Height());
  this->DrawImageRect(image, src, dst, sampling, paint);
}

void Canvas::DrawImage(const std::shared_ptr<Image> &image, const Rect &rect,
                       const Paint *paint) {
  this->DrawImage(image, rect, SamplingOptions{}, paint);
}

void Canvas::DrawImage(const std::shared_ptr<Image> &image, const Rect &rect,
                       const SamplingOptions &sampling, const Paint *paint) {
  if (!image) {
    return;
  }
  auto src = Rect::MakeWH(image->Width(), image->Height());
  this->OnDrawImageRect(image, src, rect, sampling, paint);
}

void Canvas::DrawImageRect(const std::shared_ptr<Image> &image, const Rect &src,
                           const Rect &dst, const SamplingOptions &sampling,
                           const Paint *paint) {
  if (!image) {
    return;
  }
  this->OnDrawImageRect(image, src, dst, sampling, paint);
}

void Canvas::DrawGlyphs(int count, const GlyphID *glyphs,
                        const float *position_x, const float *position_y,
                        const Font &font, const Paint &paint) {
  // Recording canvases preserve zero-count glyph operations for playback.
  if (count < 0) {
    return;
  }
  this->OnDrawGlyphs(count, glyphs, position_x, position_y, font, paint);
}

bool Canvas::CanDrawGlyphRaster(const GlyphRaster &raster, const Rect &bounds,
                                FilterMode sampling, const Paint &paint,
                                size_t maximum) const {
  if (sampling != FilterMode::kNearest && sampling != FilterMode::kLinear)
    return false;
  if (paint.GetStyle() != Paint::kFill_Style || paint.GetTypeface() ||
      paint.GetMaskFilter() || paint.GetImageFilter() ||
      paint.GetPathEffect() ||
      (raster.GetFormat() == GlyphRaster::Format::kA8 && paint.GetShader()))
    return false;
  const auto color = paint.GetFillColor();
  if (!std::isfinite(color.r) || !std::isfinite(color.g) ||
      !std::isfinite(color.b) || !std::isfinite(color.a) ||
      paint.GetBlendMode() < BlendMode::kClear ||
      paint.GetBlendMode() > BlendMode::kLastMode)
    return false;
  const auto &matrix = GetTotalMatrix();
  if (!matrix.IsFinite() || matrix.HasPersp()) return false;
  auto finite = [](const Rect &r) {
    return std::isfinite(r.Left()) && std::isfinite(r.Top()) &&
           std::isfinite(r.Right()) && std::isfinite(r.Bottom()) &&
           r.Width() >= 0 && r.Height() >= 0;
  };
  if (!finite(bounds) || !finite(matrix.MapRect(bounds))) return false;
  if (bounds.IsEmpty()) return true;
  const size_t bytes = raster.PixelBytes();
  const size_t multiple =
      raster.GetFormat() == GlyphRaster::Format::kA8 ? 4 : 1;
  if (bytes > std::numeric_limits<size_t>::max() / multiple ||
      bytes * multiple > maximum)
    return false;
  return OnCanDrawGlyphRaster(raster);
}
bool Canvas::DrawGlyphRaster(const GlyphRaster &raster, const Rect &bounds,
                             FilterMode sampling, const Paint &paint,
                             size_t maximum) {
  if (!CanDrawGlyphRaster(raster, bounds, sampling, paint, maximum))
    return false;
  return bounds.IsEmpty() || OnDrawGlyphRaster(raster, bounds, sampling, paint);
}
bool Canvas::OnDrawGlyphRaster(const GlyphRaster &raster, const Rect &bounds,
                               FilterMode sampling, const Paint &paint) {
  const bool coverage = raster.GetFormat() == GlyphRaster::Format::kA8;
  const auto type = raster.GetFormat() == GlyphRaster::Format::kBGRA8
                        ? ColorType::kBGRA
                        : ColorType::kRGBA;
  const auto alpha =
      coverage || raster.GetAlpha() == GlyphRaster::Alpha::kUnpremultiplied
          ? AlphaType::kUnpremul_AlphaType
          : AlphaType::kPremul_AlphaType;
  auto pixmap =
      std::make_shared<Pixmap>(raster.Width(), raster.Height(), alpha, type);
  auto *dst = static_cast<uint8_t *>(pixmap->WritableAddr());
  if (!dst) return false;
  const auto color = paint.GetColor();
  for (uint32_t y = 0; y < raster.Height(); ++y) {
    const auto *row = raster.Pixels() + size_t(y) * raster.RowBytes();
    auto *output = dst + size_t(y) * pixmap->RowBytes();
    if (!coverage) {
      std::memcpy(output, row, raster.RowBytes());
      continue;
    }
    for (uint32_t x = 0; x < raster.Width(); ++x) {
      if (!row[x]) continue;
      output[4 * x] = ColorGetR(color);
      output[4 * x + 1] = ColorGetG(color);
      output[4 * x + 2] = ColorGetB(color);
      output[4 * x + 3] =
          uint8_t((unsigned(ColorGetA(color)) * row[x] + 127) / 255);
    }
  }
  auto image = Image::MakeImage(pixmap);
  if (!image) return false;
  Paint composite;
  composite.SetColor(Color_WHITE);
  if (!coverage) composite.SetAlphaF(paint.GetAlphaF());
  composite.SetBlendMode(paint.GetBlendMode());
  composite.SetColorFilter(paint.GetColorFilter());
  DrawImage(image, bounds, SamplingOptions(sampling, MipmapMode::kNone),
            &composite);
  return true;
}

uint32_t Canvas::Width() const { return this->OnGetWidth(); }

uint32_t Canvas::Height() const { return this->OnGetHeight(); }

void Canvas::InternalSave() { this->OnSave(); }

void Canvas::InternalRestore() { this->OnRestore(); }

void Canvas::OnDrawLine(float x0, float y0, float x1, float y1,
                        Paint const &paint) {
  PathBuilder builder;
  builder.MoveTo(x0, y0).LineTo(x1, y1);

  this->OnDrawPath(builder.Detach(), paint);
}

void Canvas::OnDrawCircle(float cx, float cy, float radius,
                          Paint const &paint) {
  if (radius < 0) {
    radius = 0;
  }

  Rect r;
  r.SetLTRB(cx - radius, cy - radius, cx + radius, cy + radius);
  this->DrawOval(r, paint);
}

void Canvas::OnDrawOval(Rect const &oval, Paint const &paint) {
  RRect rrect;
  rrect.SetOval(oval);
  this->DrawRRect(rrect, paint);
}

void Canvas::OnDrawRRect(RRect const &rrect, Paint const &paint) {
  PathBuilder builder;
  builder.AddRRect(rrect);
  Path path = builder.Detach();
  path.SetConvexityType(Path::ConvexityType::kConvex);

  this->DrawPath(path, paint);
}

void Canvas::OnDrawRect(Rect const &rect, Paint const &paint) {
  PathBuilder builder;
  builder.AddRect(rect);

  this->DrawPath(builder.Detach(), paint);
}

void Canvas::OnDrawRoundRect(Rect const &rect, float rx, float ry,
                             Paint const &paint) {
  if (rx > 0 && ry > 0) {
    RRect rrect;
    rrect.SetRectXY(rect, rx, ry);
    this->DrawRRect(rrect, paint);
  } else {
    this->DrawRect(rect, paint);
  }
}

void Canvas::OnDrawDRRect(RRect const &outer, RRect const &inner,
                          Paint const &paint) {
  PathBuilder builder;
  builder.AddRRect(outer).AddRRect(inner);
  builder.SetFillType(Path::PathFillType::kEvenOdd);
  this->DrawPath(builder.Detach(), paint);
}

bool Canvas::NeedGlyphPath(Paint const &paint) {
  return paint.GetStyle() != Paint::kFill_Style;
}

void Canvas::CalculateGlobalClipBounds(const Rect &local_clip_bounds,
                                       ClipOp op) {
  if (!tracing_canvas_state_) {
    return;
  }

  if (op == ClipOp::kIntersect) {
    Rect mapped_rect;
    GetTotalMatrix().MapRect(&mapped_rect, local_clip_bounds);
    if (!global_clip_bounds_stack_.back().Intersect(mapped_rect)) {
      global_clip_bounds_stack_.back().SetEmpty();
    }
  }
}

bool Canvas::QuickReject(const Rect &local_rect) const {
  if (!tracing_canvas_state_) {
    return false;
  }

  Rect mapped_rect;
  GetTotalMatrix().MapRect(&mapped_rect, local_rect);
  return !Rect::Intersect(mapped_rect, GetGlobalClipBounds());
}

Rect Canvas::GetLocalClipBounds() const {
  auto &global_clip_bounds = GetGlobalClipBounds();
  if (global_clip_bounds.IsEmpty()) {
    return Rect::MakeEmpty();
  }

  Matrix inverse;
  if (!GetTotalMatrix().Invert(&inverse)) {
    return Rect::MakeEmpty();
  }

  Rect bounds;
  inverse.MapRect(&bounds, global_clip_bounds);
  return bounds;
}

}  // namespace skity
