// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#import "chrome/browser/ui/views/overlay/video_overlay_pinch_resizer_mac.h"

#include <algorithm>
#include <cmath>

#include "base/apple/scoped_cftyperef.h"
#include "base/logging.h"
#include "base/numerics/safe_conversions.h"
#include "chrome/browser/ui/views/overlay/video_overlay_window_views.h"
#import "components/remote_cocoa/app_shim/native_widget_ns_window_bridge.h"
#include "ui/gfx/geometry/point_conversions.h"
#include "ui/gfx/geometry/size_conversions.h"
#import "ui/gfx/mac/coordinate_conversion.h"

// Undocumented CoreGraphics functions. AppKit's global event monitors are built
// on the same ones, but don't support gestures. The ones that Chromium doesn't
// need anyway are weak, so that it still starts if macOS ever drops them.
extern "C" {
using CGSConnectionID = uint32_t;
CGError CGSNewConnection(const void* attributes,
                         CGSConnectionID* connection) WEAK_IMPORT_ATTRIBUTE;
CGError CGSReleaseConnection(CGSConnectionID connection) WEAK_IMPORT_ATTRIBUTE;
CGError CGSSetGestureEventSubmask(CGSConnectionID connection,
                                  uint64_t submask) WEAK_IMPORT_ATTRIBUTE;
CGError CGSSetBackgroundEventMask(CGSConnectionID connection,
                                  uint32_t mask) WEAK_IMPORT_ATTRIBUTE;
CGError CGSGetEventPort(CGSConnectionID connection, mach_port_t* port);
CGEventRef CGEventCreateNextEvent(CGSConnectionID connection);
}

namespace {

// The bit for kIOHIDEventTypeZoom, so that no other gestures are received.
constexpr uint64_t kZoomGestureSubmask = 1 << 8;

// Scroll events are made for pages. This lets one slide cross the screen.
constexpr float kMoveSpeed = 1.5;

// Momentum events come at once after a slide, and then with every frame. After
// a longer pause, they're from a slide over something else.
constexpr NSTimeInterval kMaxMomentumPause = 0.25;

// The system's momentum is made for long pages. This fades it out sooner: every
// 0.2 seconds, its speed drops to about a third of what it would be.
constexpr NSTimeInterval kGlideTime = 0.2;

// Returns the bounds of the window once a pinch that began at `start_bounds`
// has scaled it by `scale`. All coordinates are in screen DIPs, with the origin
// at the top left.
//
// The window keeps the proportions of `video_size` and grows from its corner
// closest to a corner of `work_area`. This only depends on where the pinch
// began, so rounding doesn't add up over a long pinch. `scale` is clamped to
// the range that the size limits allow, so that reversing a pinch at a limit
// takes effect right away.
gfx::Rect GetPinchedBounds(const gfx::Rect& start_bounds,
                           const gfx::Rect& work_area,
                           const gfx::Size& video_size,
                           const gfx::Size& min_size,
                           const gfx::Size& max_size,
                           double& scale) {
  const float aspect_ratio =
      static_cast<float>(video_size.width()) / video_size.height();
  const double max_width =
      std::min<double>(max_size.width(), max_size.height() * aspect_ratio);
  // Very wide or tall videos may not fit both limits. The maximum wins then,
  // and the video is letterboxed up to the minimum below.
  const double min_width = std::min(
      max_width,
      std::max<double>(min_size.width(), min_size.height() * aspect_ratio));
  scale = std::clamp(scale, min_width / start_bounds.width(),
                     max_width / start_bounds.width());

  const double width = start_bounds.width() * scale;
  gfx::Size size(base::ClampRound(width),
                 base::ClampRound(width / aspect_ratio));
  // Derive the short side from the rounded long side. VideoOverlayWindowViews
  // relies on this to fill the window without black stripes.
  if (aspect_ratio > 1) {
    size.set_height(base::ClampRound(size.width() / aspect_ratio));
  } else {
    size.set_width(base::ClampRound(size.height() * aspect_ratio));
  }
  size.SetToMin(max_size);
  size.SetToMax(min_size);

  gfx::Rect bounds(start_bounds.origin(), size);
  if (start_bounds.CenterPoint().x() >= work_area.CenterPoint().x()) {
    bounds.set_x(start_bounds.right() - size.width());
  }
  if (start_bounds.CenterPoint().y() >= work_area.CenterPoint().y()) {
    bounds.set_y(start_bounds.bottom() - size.height());
  }

  // Keep the window on screen. If it was partly off screen to begin with, don't
  // make it jump back.
  bounds.AdjustToFit(gfx::UnionRects(work_area, start_bounds));
  return bounds;
}

// Moves `bounds` by the `delta` of a scroll event, following the fingers, and
// keeps it within `area`. Returns the result in whole DIPs. `bounds` itself
// isn't rounded, so that slow slides don't lose any movement.
gfx::Rect GetMovedBounds(gfx::RectF& bounds,
                         const gfx::RectF& area,
                         const gfx::Vector2dF& delta,
                         bool inverted_from_device) {
  bounds.Offset(inverted_from_device ? delta : -delta);
  bounds.AdjustToFit(area);
  return gfx::Rect(gfx::ToRoundedPoint(bounds.origin()),
                   gfx::ToRoundedSize(bounds.size()));
}

}  // namespace

VideoOverlayPinchResizer::VideoOverlayPinchResizer(
    VideoOverlayWindowViews* overlay_window)
    : overlay_window_(overlay_window) {
  auto weak_this = weak_factory_.GetWeakPtr();
  local_monitor_ = [NSEvent
      addLocalMonitorForEventsMatchingMask:NSEventMaskMagnify |
                                           NSEventMaskScrollWheel
                                   handler:^NSEvent*(NSEvent* event) {
                                     if (weak_this &&
                                         event.type == NSEventTypeScrollWheel) {
                                       return weak_this->HandleScrollEvent(
                                                  event)
                                                  ? nil
                                                  : event;
                                     }
                                     // While the app is inactive, the
                                     // background monitor sees all pinches.
                                     if (!weak_this || !NSApp.active) {
                                       return event;
                                     }
                                     return weak_this->HandleMagnifyEvent(event)
                                                ? nil
                                                : event;
                                   }];
  StartBackgroundMonitor();
}

VideoOverlayPinchResizer::~VideoOverlayPinchResizer() {
  [NSEvent removeMonitor:local_monitor_];
  if (background_source_) {
    // This releases the connection as well.
    dispatch_source_cancel(background_source_);
  }
}

void VideoOverlayPinchResizer::StartBackgroundMonitor() {
  // Use a separate connection, so that AppKit doesn't get to see these events.
  CGSConnectionID connection = 0;
  if (!CGSNewConnection || !CGSReleaseConnection ||
      !CGSSetGestureEventSubmask || !CGSSetBackgroundEventMask ||
      CGSNewConnection(nullptr, &connection) != kCGErrorSuccess) {
    LOG(WARNING) << "Can't monitor pinches while in the background";
    return;
  }

  mach_port_t port = MACH_PORT_NULL;
  if (CGSSetGestureEventSubmask(connection, kZoomGestureSubmask) !=
          kCGErrorSuccess ||
      CGSSetBackgroundEventMask(connection, NSEventMaskGesture) !=
          kCGErrorSuccess ||
      CGSGetEventPort(connection, &port) != kCGErrorSuccess ||
      port == MACH_PORT_NULL) {
    LOG(WARNING) << "Can't monitor pinches while in the background";
    CGSReleaseConnection(connection);
    return;
  }

  background_connection_ = connection;
  background_source_ = dispatch_source_create(
      DISPATCH_SOURCE_TYPE_MACH_RECV, port, 0, dispatch_get_main_queue());
  auto weak_this = weak_factory_.GetWeakPtr();
  dispatch_source_set_event_handler(background_source_, ^{
    if (weak_this) {
      weak_this->OnBackgroundEventsAvailable();
    }
  });
  // The connection owns the port, so it must outlive the source.
  dispatch_source_set_cancel_handler(background_source_, ^{
    CGSReleaseConnection(connection);
  });
  dispatch_resume(background_source_);
}

void VideoOverlayPinchResizer::OnBackgroundEventsAvailable() {
  auto weak_this = weak_factory_.GetWeakPtr();
  while (weak_this) {
    base::apple::ScopedCFTypeRef<CGEventRef> cg_event(
        CGEventCreateNextEvent(background_connection_));
    // The queue is empty once this returns nothing or a null event.
    if (!cg_event || CGEventGetType(cg_event.get()) == kCGEventNull) {
      return;
    }
    // While the app is active, the local monitor sees all pinches.
    if (NSApp.active) {
      continue;
    }
    NSEvent* event = [NSEvent eventWithCGEvent:cg_event.get()];
    if (event.type == NSEventTypeMagnify) {
      HandleMagnifyEvent(event);
    }
  }
}

bool VideoOverlayPinchResizer::HandleMagnifyEvent(NSEvent* event) {
  if (event.phase == NSEventPhaseBegan) {
    is_pinching_ = !is_moving_ && CanStartGesture();
    if (is_pinching_) {
      glide_deadline_ = 0;
      const gfx::Rect bounds = overlay_window_->GetWindowBoundsInScreen();
      const gfx::Rect work_area = overlay_window_->GetWorkAreaBoundsInScreen();
      // Growing the window can bring it closer to another corner, and starting
      // over would then shrink it towards that one instead of back to where it
      // was. So only start over if the window was moved or resized in between.
      if (bounds != pinched_bounds_ || work_area != work_area_) {
        start_bounds_ = bounds;
        work_area_ = work_area;
        scale_ = 1;
      }
    }
  }
  if (!is_pinching_) {
    return false;
  }

  // Everything but where the pinch began may change along the way.
  scale_ *= 1 + event.magnification;
  pinched_bounds_ = GetPinchedBounds(start_bounds_, work_area_,
                                     overlay_window_->GetNaturalSize(),
                                     overlay_window_->GetMinimumSize(),
                                     overlay_window_->GetMaximumSize(), scale_);

  if (event.phase & (NSEventPhaseEnded | NSEventPhaseCancelled)) {
    is_pinching_ = false;
  }

  SetWindowBounds(pinched_bounds_);
  return true;
}

bool VideoOverlayPinchResizer::HandleScrollEvent(NSEvent* event) {
  // Resting fingers "may begin" to slide or pinch. That also ends a slide whose
  // own end went elsewhere.
  if (event.phase & (NSEventPhaseMayBegin | NSEventPhaseBegan)) {
    is_moving_ =
        event.phase == NSEventPhaseBegan && !is_pinching_ && CanStartGesture();
    if (is_moving_) {
      const gfx::Rect bounds = overlay_window_->GetWindowBoundsInScreen();
      moved_bounds_ = gfx::RectF(bounds);
      move_area_ = gfx::RectF(gfx::UnionRects(
          overlay_window_->GetWorkAreaBoundsInScreen(), bounds));
    }
  }
  const bool is_gliding = event.momentumPhase &&
                          event.timestamp < glide_deadline_ &&
                          !NSEvent.pressedMouseButtons;
  // Mouse wheels and momentum events have no phase. Any event that isn't part
  // of the slide ends its glide.
  if (!is_gliding && (!is_moving_ || event.phase == NSEventPhaseNone)) {
    glide_deadline_ = 0;
    return false;
  }
  glide_deadline_ = event.timestamp + kMaxMomentumPause;
  if (event.phase & (NSEventPhaseEnded | NSEventPhaseCancelled)) {
    is_moving_ = false;
    slide_end_ = event.timestamp;
  }

  const gfx::Point origin = gfx::ToRoundedPoint(moved_bounds_.origin());
  // Only fingers on the trackpad hold the pointer still. If it's moved during
  // the glide, take it along from there instead of pulling it back.
  if (is_gliding || event.phase == NSEventPhaseBegan) {
    pointer_offset_ =
        gfx::ScreenPointFromNSPoint(NSEvent.mouseLocation) - origin;
  }
  // The video may have changed its shape along the way.
  moved_bounds_.set_size(
      gfx::SizeF(overlay_window_->GetWindowBoundsInScreen().size()));
  const double fade =
      is_gliding ? std::exp((slide_end_ - event.timestamp) / kGlideTime) : 1;
  const gfx::Rect bounds = GetMovedBounds(
      moved_bounds_, move_area_,
      gfx::ScaleVector2d(
          gfx::Vector2dF(event.scrollingDeltaX, event.scrollingDeltaY),
          kMoveSpeed * fade),
      event.directionInvertedFromDevice);
  if (bounds.origin() == origin) {
    return true;
  }

  // Take the pointer along. Otherwise the window slides away from under it, and
  // the rest of the slide scrolls whatever is behind. Leave it alone once it
  // was moved off the video during the glide.
  if (!is_gliding ||
      gfx::Rect(bounds.size())
          .Contains(gfx::PointAtOffsetFromOrigin(pointer_offset_))) {
    CGWarpMouseCursorPosition((bounds.origin() + pointer_offset_).ToCGPoint());
    // Without this, the pointer ignores the trackpad for a moment after a warp.
    CGAssociateMouseAndMouseCursorPosition(true);
  }

  SetWindowBounds(bounds);
  return true;
}

void VideoOverlayPinchResizer::SetWindowBounds(const gfx::Rect& bounds) {
  // Resize like a drag of the window's edge does: once the compositor has a
  // frame of the new size, and skipping sizes that it can't keep up with.
  if (auto* bridge = remote_cocoa::NativeWidgetNSWindowBridge::GetFromNSWindow(
          overlay_window_->GetNativeWindow().GetNativeNSWindow())) {
    bridge->OnLiveResizeToFrame(gfx::ScreenRectToNSRect(bounds));
  }
}

bool VideoOverlayPinchResizer::CanStartGesture() const {
  // Don't interfere with the window being dragged.
  if (NSEvent.pressedMouseButtons) {
    return false;
  }
  NSWindow* window = overlay_window_->GetNativeWindow().GetNativeNSWindow();
  return window.visible && !overlay_window_->GetNaturalSize().IsEmpty() &&
         [NSWindow windowNumberAtPoint:NSEvent.mouseLocation
             belowWindowWithWindowNumber:0] == window.windowNumber;
}
