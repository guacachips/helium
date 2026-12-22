// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/overlay/video_overlay_pinch_geometry.h"

#include <algorithm>

#include "base/numerics/safe_conversions.h"
#include "ui/gfx/geometry/size_f.h"

namespace {

float GetAspectRatio(const PinchGeometry& geometry) {
  const gfx::Size& size = geometry.video_size.IsEmpty()
                              ? geometry.start_bounds.size()
                              : geometry.video_size;
  return static_cast<float>(size.width()) / size.height();
}

// Returns the unrounded window size at a scale of 1.
gfx::SizeF GetBaseSize(const PinchGeometry& geometry) {
  const float width = geometry.start_bounds.width();
  return gfx::SizeF(width, width / GetAspectRatio(geometry));
}

double ClampScale(const PinchGeometry& geometry, double scale) {
  const gfx::SizeF base = GetBaseSize(geometry);
  const double max_scale =
      std::min(static_cast<double>(geometry.max_size.width()) / base.width(),
               static_cast<double>(geometry.max_size.height()) / base.height());
  // Very wide or tall videos may not fit both limits. The maximum wins then,
  // and GetPinchedBounds() letterboxes the video up to the minimum.
  const double min_scale = std::min(
      max_scale,
      std::max(
          static_cast<double>(geometry.min_size.width()) / base.width(),
          static_cast<double>(geometry.min_size.height()) / base.height()));
  return std::clamp(scale, min_scale, max_scale);
}

}  // namespace

double AccumulatePinchScale(const PinchGeometry& geometry,
                            double scale,
                            double magnification) {
  return ClampScale(geometry, scale * (1 + magnification));
}

gfx::Rect GetPinchedBounds(const PinchGeometry& geometry, double scale) {
  scale = ClampScale(geometry, scale);

  const gfx::SizeF base = GetBaseSize(geometry);
  gfx::Size size(base::ClampRound(base.width() * scale),
                 base::ClampRound(base.height() * scale));
  // Derive the short side from the rounded long side. VideoOverlayWindowViews
  // relies on this to fill the window without black stripes.
  const float aspect_ratio = GetAspectRatio(geometry);
  if (aspect_ratio > 1) {
    size.set_height(base::ClampRound(size.width() / aspect_ratio));
  } else {
    size.set_width(base::ClampRound(size.height() * aspect_ratio));
  }
  size.SetToMin(geometry.max_size);
  size.SetToMax(geometry.min_size);

  const gfx::Rect& start = geometry.start_bounds;
  const gfx::Point center = start.CenterPoint();
  const gfx::Point work_area_center = geometry.work_area.CenterPoint();
  gfx::Rect bounds(start.origin(), size);
  if (center.x() >= work_area_center.x()) {
    bounds.set_x(start.right() - size.width());
  }
  if (center.y() >= work_area_center.y()) {
    bounds.set_y(start.bottom() - size.height());
  }

  // Keep the window on screen. If it was partly off screen to begin with, don't
  // make it jump back.
  bounds.AdjustToFit(gfx::UnionRects(geometry.work_area, start));
  return bounds;
}

bool CanContinuePinch(const PinchGeometry& last,
                      double last_scale,
                      const PinchGeometry& current) {
  return last.work_area == current.work_area &&
         GetPinchedBounds(last, last_scale) == current.start_bounds;
}
