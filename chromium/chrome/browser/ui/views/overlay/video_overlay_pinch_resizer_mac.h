// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_OVERLAY_VIDEO_OVERLAY_PINCH_RESIZER_MAC_H_
#define CHROME_BROWSER_UI_VIEWS_OVERLAY_VIDEO_OVERLAY_PINCH_RESIZER_MAC_H_

#import <Cocoa/Cocoa.h>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/vector2d.h"

class VideoOverlayWindowViews;

// Resizes the video picture-in-picture window when the user pinches over it on
// a trackpad, and moves it when they slide two fingers over it.
//
// Overriding -magnifyWithEvent: isn't enough for pinches. AppKit drops pinches
// over windows that are neither key nor main, which this window isn't until
// it's clicked, and the window server only sends pinches to the active app.
class VideoOverlayPinchResizer {
 public:
  explicit VideoOverlayPinchResizer(VideoOverlayWindowViews* overlay_window);
  VideoOverlayPinchResizer(const VideoOverlayPinchResizer&) = delete;
  VideoOverlayPinchResizer& operator=(const VideoOverlayPinchResizer&) = delete;
  ~VideoOverlayPinchResizer();

 private:
  // Listens for pinches that the window server sends to other apps.
  void StartBackgroundMonitor();
  void OnBackgroundEventsAvailable();

  // Returns whether `event` is part of a pinch over the window.
  bool HandleMagnifyEvent(NSEvent* event);

  // Returns whether `event` is part of a two-finger slide over the window, or
  // of the momentum after it.
  bool HandleScrollEvent(NSEvent* event);

  bool CanStartGesture() const;

  // This may delete `this`.
  void SetWindowBounds(const gfx::Rect& bounds);

  const raw_ptr<VideoOverlayWindowViews> overlay_window_;

  // Whether the user is pinching over the window.
  bool is_pinching_ = false;

  // Where the pinch began, how much it has scaled the window since, and where
  // that left the window. The next pinch carries on from there if the window
  // hasn't been moved or resized in between.
  gfx::Rect start_bounds_;
  gfx::Rect work_area_;
  double scale_ = 1;
  gfx::Rect pinched_bounds_;

  // Whether the user is sliding two fingers over the window.
  bool is_moving_ = false;

  // Where the slide has moved the window, before rounding, the area that it
  // can't leave, and where the pointer is relative to the window's origin.
  gfx::RectF moved_bounds_;
  gfx::RectF move_area_;
  gfx::Vector2d pointer_offset_;

  // Until when momentum events belong to the slide, or 0.
  NSTimeInterval glide_deadline_ = 0;

  // When the fingers were lifted.
  NSTimeInterval slide_end_ = 0;

  id __strong local_monitor_ = nil;

  uint32_t background_connection_ = 0;
  dispatch_source_t __strong background_source_ = nil;

  base::WeakPtrFactory<VideoOverlayPinchResizer> weak_factory_{this};
};

#endif  // CHROME_BROWSER_UI_VIEWS_OVERLAY_VIDEO_OVERLAY_PINCH_RESIZER_MAC_H_
