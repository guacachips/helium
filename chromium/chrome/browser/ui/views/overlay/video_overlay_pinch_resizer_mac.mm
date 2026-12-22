// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#import "chrome/browser/ui/views/overlay/video_overlay_pinch_resizer_mac.h"

#include "base/apple/scoped_cftyperef.h"
#include "base/logging.h"
#include "chrome/browser/ui/views/overlay/video_overlay_window_views.h"
#import "components/remote_cocoa/app_shim/native_widget_ns_window_bridge.h"
#import "ui/gfx/mac/coordinate_conversion.h"

// Undocumented CoreGraphics functions. AppKit's global event monitors are built
// on the same ones, but don't support gestures.
extern "C" {
using CGSConnectionID = uint32_t;
CGError CGSNewConnection(const void* attributes, CGSConnectionID* connection);
CGError CGSReleaseConnection(CGSConnectionID connection);
CGError CGSSetGestureEventSubmask(CGSConnectionID connection, uint64_t submask);
CGError CGSSetBackgroundEventMask(CGSConnectionID connection, uint32_t mask);
CGError CGSGetEventPort(CGSConnectionID connection, mach_port_t* port);
CGEventRef CGEventCreateNextEvent(CGSConnectionID connection);
}

namespace {

// The bit for kIOHIDEventTypeZoom, so that no other gestures are received.
constexpr uint64_t kZoomGestureSubmask = 1 << 8;

}  // namespace

VideoOverlayPinchResizer::VideoOverlayPinchResizer(
    VideoOverlayWindowViews* overlay_window)
    : overlay_window_(overlay_window) {
  auto weak_this = weak_factory_.GetWeakPtr();
  local_monitor_ = [NSEvent
      addLocalMonitorForEventsMatchingMask:NSEventMaskMagnify
                                   handler:^NSEvent*(NSEvent* event) {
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
  if (CGSNewConnection(nullptr, &connection) != kCGErrorSuccess) {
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
    if (!cg_event) {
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
    is_pinching_ = CanStartPinch();
    if (is_pinching_) {
      const Pinch pinch = {
          .start_bounds = overlay_window_->GetWindowBoundsInScreen(),
          .work_area = overlay_window_->GetWorkAreaBoundsInScreen()};
      if (!pinch_ || !CanContinuePinch(GetGeometry(*pinch_), pinch_->scale,
                                       GetGeometry(pinch))) {
        pinch_ = pinch;
      }
    }
  }
  if (!is_pinching_) {
    return false;
  }

  const PinchGeometry geometry = GetGeometry(*pinch_);
  pinch_->scale =
      AccumulatePinchScale(geometry, pinch_->scale, event.magnification);
  const gfx::Rect bounds = GetPinchedBounds(geometry, pinch_->scale);

  if (event.phase & (NSEventPhaseEnded | NSEventPhaseCancelled)) {
    is_pinching_ = false;
  }

  // Resize like a drag of the window's edge does: once the compositor has a
  // frame of the new size, and skipping sizes that it can't keep up with.
  // This may delete `this`.
  if (auto* bridge = remote_cocoa::NativeWidgetNSWindowBridge::GetFromNSWindow(
          overlay_window_->GetNativeWindow().GetNativeNSWindow())) {
    bridge->OnLiveResizeToFrame(gfx::ScreenRectToNSRect(bounds));
  }
  return true;
}

PinchGeometry VideoOverlayPinchResizer::GetGeometry(const Pinch& pinch) const {
  return {.start_bounds = pinch.start_bounds,
          .work_area = pinch.work_area,
          .video_size = overlay_window_->GetNaturalSize(),
          .min_size = overlay_window_->GetMinimumSize(),
          .max_size = overlay_window_->GetMaximumSize()};
}

bool VideoOverlayPinchResizer::CanStartPinch() const {
  // Don't interfere with the window being dragged.
  if (NSEvent.pressedMouseButtons) {
    return false;
  }
  NSWindow* window = overlay_window_->GetNativeWindow().GetNativeNSWindow();
  return window.visible &&
         [NSWindow windowNumberAtPoint:NSEvent.mouseLocation
             belowWindowWithWindowNumber:0] == window.windowNumber;
}
