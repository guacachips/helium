// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_OVERLAY_VIDEO_OVERLAY_PINCH_RESIZER_MAC_H_
#define CHROME_BROWSER_UI_VIEWS_OVERLAY_VIDEO_OVERLAY_PINCH_RESIZER_MAC_H_

#import <Cocoa/Cocoa.h>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "ui/gfx/geometry/rect.h"

class VideoOverlayWindowViews;

// Resizes the video picture-in-picture window when the user pinches over it on
// a trackpad.
//
// Overriding -magnifyWithEvent: isn't enough for this. AppKit drops pinches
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

  bool CanStartPinch() const;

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

  id __strong local_monitor_ = nil;

  uint32_t background_connection_ = 0;
  dispatch_source_t __strong background_source_ = nil;

  base::WeakPtrFactory<VideoOverlayPinchResizer> weak_factory_{this};
};

#endif  // CHROME_BROWSER_UI_VIEWS_OVERLAY_VIDEO_OVERLAY_PINCH_RESIZER_MAC_H_
