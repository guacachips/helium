// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_OVERLAY_VIDEO_OVERLAY_PINCH_GEOMETRY_H_
#define CHROME_BROWSER_UI_VIEWS_OVERLAY_VIDEO_OVERLAY_PINCH_GEOMETRY_H_

#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"

// What a pinch on the video picture-in-picture window is resized from and
// within. All coordinates are in screen DIPs, with the origin at the top left.
struct PinchGeometry {
  // The window's bounds and its display's work area when the pinch began.
  gfx::Rect start_bounds;
  gfx::Rect work_area;

  // The video's size, of which only the proportions matter. If it's empty, the
  // proportions of `start_bounds` are kept instead.
  gfx::Size video_size;

  gfx::Size min_size;
  gfx::Size max_size;
};

// Applies one magnification step to `scale`, the window's size relative to
// `start_bounds`. The result never leaves the range that the size limits allow,
// so that reversing a pinch at a limit takes effect right away.
double AccumulatePinchScale(const PinchGeometry& geometry,
                            double scale,
                            double magnification);

// Returns the bounds of the window at `scale`. The window grows from its corner
// closest to a corner of the work area. This only depends on where the pinch
// began, so rounding doesn't add up over a long pinch.
gfx::Rect GetPinchedBounds(const PinchGeometry& geometry, double scale);

// Returns whether a pinch that starts at `current` should carry on from where
// the last one left the window at `last_scale`, which is when the window hasn't
// been moved or resized in between. Growing the window can bring it closer to
// another corner, and starting over would then shrink it towards that one
// instead of back to where it was.
bool CanContinuePinch(const PinchGeometry& last,
                      double last_scale,
                      const PinchGeometry& current);

#endif  // CHROME_BROWSER_UI_VIEWS_OVERLAY_VIDEO_OVERLAY_PINCH_GEOMETRY_H_
