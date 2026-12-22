// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/overlay/video_overlay_pinch_geometry.h"

#include <cmath>

#include "testing/gtest/include/gtest/gtest.h"

namespace {

constexpr gfx::Rect kWorkArea(0, 25, 1512, 875);
constexpr gfx::Size kMinSize(284, 160);
constexpr gfx::Size kMaxSize(1209, 700);
constexpr gfx::Size kVideoSize(1920, 1080);

PinchGeometry MakeGeometry(const gfx::Rect& start,
                           const gfx::Rect& work_area = kWorkArea,
                           const gfx::Size& video_size = kVideoSize) {
  return {start, work_area, video_size, kMinSize, kMaxSize};
}

// The short side must be the long side's exact match, as
// VideoOverlayWindowViews::UpdateLayerBoundsWithLetterboxing() expects.
void ExpectProportions(const gfx::Size& size, const gfx::Size& video) {
  const float ratio = static_cast<float>(video.width()) / video.height();
  if (ratio > 1) {
    EXPECT_EQ(std::lround(size.width() / ratio), size.height())
        << size.ToString();
  } else {
    EXPECT_EQ(std::lround(size.height() * ratio), size.width())
        << size.ToString();
  }
}

TEST(VideoOverlayPinchGeometryTest, NoPinchKeepsBounds) {
  const gfx::Rect start(1000, 600, 480, 270);
  const PinchGeometry geometry = MakeGeometry(start);
  EXPECT_EQ(start, GetPinchedBounds(geometry, 1));
  EXPECT_EQ(1, AccumulatePinchScale(geometry, 1, 0));
}

TEST(VideoOverlayPinchGeometryTest, KeepsProportionsAndLimits) {
  for (const gfx::Size& video :
       {gfx::Size(1920, 1080), gfx::Size(640, 480), gfx::Size(1080, 1920),
        gfx::Size(2560, 1080)}) {
    const int height = 320 * video.height() / video.width();
    const PinchGeometry geometry =
        MakeGeometry(gfx::Rect(1100, 300, 320, height), kWorkArea, video);
    for (double scale = 0.1; scale < 10; scale *= 1.01) {
      const gfx::Rect bounds = GetPinchedBounds(geometry, scale);
      ExpectProportions(bounds.size(), video);
      EXPECT_GE(bounds.width(), kMinSize.width());
      EXPECT_GE(bounds.height(), kMinSize.height());
      EXPECT_LE(bounds.width(), kMaxSize.width());
      EXPECT_LE(bounds.height(), kMaxSize.height());
      EXPECT_TRUE(kWorkArea.Contains(bounds)) << bounds.ToString();
    }
  }
}

TEST(VideoOverlayPinchGeometryTest, LetterboxesVideoThatFitsNeitherLimit) {
  const PinchGeometry geometry = MakeGeometry(gfx::Rect(1200, 150, 284, 700),
                                              kWorkArea, gfx::Size(100, 1000));
  for (double scale : {0.1, 1.0, 10.0}) {
    EXPECT_EQ(gfx::Size(284, 700), GetPinchedBounds(geometry, scale).size());
  }
}

TEST(VideoOverlayPinchGeometryTest, UsesWindowProportionsWithoutVideoSize) {
  const PinchGeometry geometry =
      MakeGeometry(gfx::Rect(100, 100, 400, 200), kWorkArea, gfx::Size());
  EXPECT_EQ(gfx::Size(600, 300), GetPinchedBounds(geometry, 1.5).size());
}

TEST(VideoOverlayPinchGeometryTest, StaysAnchoredToNearestCorner) {
  constexpr gfx::Size kSize(320, 180);
  const gfx::Rect top_left(gfx::Point(20, 45), kSize);
  const gfx::Rect top_right(gfx::Point(1172, 45), kSize);
  const gfx::Rect bottom_left(gfx::Point(20, 700), kSize);
  const gfx::Rect bottom_right(gfx::Point(1172, 700), kSize);

  for (double scale : {0.9, 1.3, 2.0, 5.0}) {
    gfx::Rect bounds = GetPinchedBounds(MakeGeometry(top_left), scale);
    EXPECT_EQ(top_left.origin(), bounds.origin());

    bounds = GetPinchedBounds(MakeGeometry(top_right), scale);
    EXPECT_EQ(top_right.top_right(), bounds.top_right());

    bounds = GetPinchedBounds(MakeGeometry(bottom_left), scale);
    EXPECT_EQ(bottom_left.bottom_left(), bounds.bottom_left());

    bounds = GetPinchedBounds(MakeGeometry(bottom_right), scale);
    EXPECT_EQ(bottom_right.bottom_right(), bounds.bottom_right());
  }
}

TEST(VideoOverlayPinchGeometryTest, MovesOnlyAsNeededToStayOnScreen) {
  // Near the middle, the largest size doesn't fit next to either edge.
  const gfx::Rect start(620, 380, 320, 180);
  const PinchGeometry geometry = MakeGeometry(start);
  gfx::Rect bounds = GetPinchedBounds(geometry, 1.2);
  EXPECT_EQ(start.bottom_right(), bounds.bottom_right());

  bounds = GetPinchedBounds(geometry, 10);
  EXPECT_TRUE(kWorkArea.Contains(bounds)) << bounds.ToString();
  EXPECT_EQ(kWorkArea.x(), bounds.x());

  // Going back takes the same way, to exactly where the pinch began.
  EXPECT_EQ(start, GetPinchedBounds(geometry, 1));
}

TEST(VideoOverlayPinchGeometryTest, GoesBackAcrossSeparatePinches) {
  for (const gfx::Point& origin :
       {gfx::Point(1172, 700), gfx::Point(620, 380), gfx::Point(1000, 380),
        gfx::Point(200, 560)}) {
    const gfx::Rect start(origin, gfx::Size(320, 180));
    const PinchGeometry first = MakeGeometry(start);
    for (double magnification : {0.5, 1.5, 9.0}) {
      const double scale = AccumulatePinchScale(first, 1, magnification);
      const gfx::Rect grown = GetPinchedBounds(first, scale);
      ASSERT_TRUE(CanContinuePinch(first, scale, MakeGeometry(grown)));
      EXPECT_EQ(start,
                GetPinchedBounds(
                    first, AccumulatePinchScale(first, scale, 1 / scale - 1)));
    }
  }
}

TEST(VideoOverlayPinchGeometryTest, StartsOverOnceMovedOrResized) {
  const PinchGeometry first = MakeGeometry(gfx::Rect(620, 380, 320, 180));
  const gfx::Rect grown = GetPinchedBounds(first, 2);

  EXPECT_FALSE(
      CanContinuePinch(first, 2, MakeGeometry(grown + gfx::Vector2d(30, 0))));
  EXPECT_FALSE(CanContinuePinch(
      first, 2, MakeGeometry(gfx::Rect(grown.origin(), kMinSize))));
  // The Dock was shown, or the display's resolution changed.
  EXPECT_FALSE(CanContinuePinch(
      first, 2, MakeGeometry(grown, gfx::Rect(0, 25, 1512, 800))));
  // Another video with other proportions started playing.
  EXPECT_FALSE(CanContinuePinch(
      MakeGeometry(first.start_bounds, kWorkArea, gfx::Size(640, 480)), 2,
      MakeGeometry(grown, kWorkArea, gfx::Size(640, 480))));
}

TEST(VideoOverlayPinchGeometryTest, DoesNotJumpWhenPartlyOffScreen) {
  const gfx::Rect start(1300, 780, 320, 180);
  const PinchGeometry geometry = MakeGeometry(start);
  EXPECT_EQ(start, GetPinchedBounds(geometry, 1));
  EXPECT_EQ(start.bottom_right(), GetPinchedBounds(geometry, 2).bottom_right());
}

TEST(VideoOverlayPinchGeometryTest, DoesNotDriftOverLongPinch) {
  const gfx::Rect start(1172, 700, 320, 180);
  const PinchGeometry geometry = MakeGeometry(start);
  double scale = 1;
  int last_width = start.width();
  // Steps that are far too small to change the size by a whole DIP each.
  for (int i = 0; i < 20000; ++i) {
    scale = AccumulatePinchScale(geometry, scale, 0.00005);
    const gfx::Rect bounds = GetPinchedBounds(geometry, scale);
    EXPECT_EQ(start.bottom_right(), bounds.bottom_right());
    EXPECT_GE(bounds.width(), last_width);
    EXPECT_LE(bounds.width(), last_width + 1);
    last_width = bounds.width();
  }
  EXPECT_NEAR(320 * std::exp(1.0), last_width, 1);

  for (int i = 0; i < 20000; ++i) {
    scale = AccumulatePinchScale(geometry, scale, 1 / 1.00005 - 1);
    EXPECT_EQ(start.bottom_right(),
              GetPinchedBounds(geometry, scale).bottom_right());
  }
  EXPECT_EQ(start, GetPinchedBounds(geometry, scale));
}

TEST(VideoOverlayPinchGeometryTest, ReversesAtOnceAtLimits) {
  const PinchGeometry geometry = MakeGeometry(gfx::Rect(1172, 700, 320, 180));

  double scale = 1;
  for (int i = 0; i < 200; ++i) {
    scale = AccumulatePinchScale(geometry, scale, 0.05);
  }
  const gfx::Size largest = GetPinchedBounds(geometry, scale).size();
  EXPECT_EQ(gfx::Size(1209, 680), largest);
  scale = AccumulatePinchScale(geometry, scale, -0.01);
  EXPECT_NEAR(largest.width() * 0.99, GetPinchedBounds(geometry, scale).width(),
              1);

  for (int i = 0; i < 200; ++i) {
    scale = AccumulatePinchScale(geometry, scale, -0.05);
  }
  const gfx::Size smallest = GetPinchedBounds(geometry, scale).size();
  EXPECT_EQ(gfx::Size(284, 160), smallest);
  scale = AccumulatePinchScale(geometry, scale, 0.01);
  EXPECT_NEAR(smallest.width() * 1.01,
              GetPinchedBounds(geometry, scale).width(), 1);
}

TEST(VideoOverlayPinchGeometryTest, ClampsBogusMagnification) {
  const PinchGeometry geometry = MakeGeometry(gfx::Rect(1172, 700, 320, 180));
  EXPECT_EQ(
      gfx::Size(284, 160),
      GetPinchedBounds(geometry, AccumulatePinchScale(geometry, 1, -3)).size());
}

TEST(VideoOverlayPinchGeometryTest, UsesWorkAreaOfOtherDisplays) {
  // One display to the left of the primary one, and one above it.
  for (const gfx::Rect& work_area : {gfx::Rect(-1920, -100, 1920, 1055),
                                     gfx::Rect(-200, -1440, 2560, 1415)}) {
    const gfx::Size size(384, 216);
    const gfx::Rect left(work_area.origin() + gfx::Vector2d(16, 16), size);
    const gfx::Rect right(
        work_area.bottom_right() -
            gfx::Vector2d(16 + size.width(), 16 + size.height()),
        size);
    for (double scale : {0.8, 1.5, 10.0}) {
      gfx::Rect bounds = GetPinchedBounds(MakeGeometry(left, work_area), scale);
      EXPECT_EQ(left.origin(), bounds.origin());
      EXPECT_TRUE(work_area.Contains(bounds)) << bounds.ToString();

      bounds = GetPinchedBounds(MakeGeometry(right, work_area), scale);
      EXPECT_EQ(right.bottom_right(), bounds.bottom_right());
      EXPECT_TRUE(work_area.Contains(bounds)) << bounds.ToString();
    }
  }
}

}  // namespace
