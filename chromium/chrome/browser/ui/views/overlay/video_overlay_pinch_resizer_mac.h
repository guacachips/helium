// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_OVERLAY_VIDEO_OVERLAY_PINCH_RESIZER_MAC_H_
#define CHROME_BROWSER_UI_VIEWS_OVERLAY_VIDEO_OVERLAY_PINCH_RESIZER_MAC_H_

#import <Cocoa/Cocoa.h>

#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/views/overlay/video_overlay_pinch_geometry.h"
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
  struct Pinch {
    gfx::Rect start_bounds;
    gfx::Rect work_area;
    double scale = 1;
  };

  // Listens for pinches that the window server sends to other apps.
  void StartBackgroundMonitor();
  void OnBackgroundEventsAvailable();

  // Returns whether `event` is part of a pinch over the window.
  bool HandleMagnifyEvent(NSEvent* event);

  bool CanStartPinch() const;

  // Everything but where the pinch began may change along the way.
  PinchGeometry GetGeometry(const Pinch& pinch) const;

  const raw_ptr<VideoOverlayWindowViews> overlay_window_;

  // The current pinch, or the last one if `is_pinching_` is false.
  std::optional<Pinch> pinch_;

  // Whether the user is pinching over the window.
  bool is_pinching_ = false;

  id __strong local_monitor_ = nil;

  uint32_t background_connection_ = 0;
  dispatch_source_t __strong background_source_ = nil;

  base::WeakPtrFactory<VideoOverlayPinchResizer> weak_factory_{this};
};

#endif  // CHROME_BROWSER_UI_VIEWS_OVERLAY_VIDEO_OVERLAY_PINCH_RESIZER_MAC_H_
