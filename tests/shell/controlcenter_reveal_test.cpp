// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <gtest/gtest.h>

#include <cmath>

#include "shell/controlcenter/control_center_reveal.h"

namespace reveal = cutefish::shell::reveal;

namespace {

bool near(double a, double b, double within = 0.000001)
{
    return std::abs(a - b) <= within;
}

// The body the panel draws at its most crowded: every group it can have.
constexpr size_t kSections = 10;

} // namespace

// The sections come in one after another, in the order they are drawn, and the
// last of them is in place exactly when the panel's glass is whole. One clock,
// which is what keeps a section from still arriving after the panel has settled.
TEST(ControlCenterReveal, TheSectionsArriveOneAfterAnother)
{
    double start = -1;
    for (size_t i = 0; i < kSections; ++i) {
        ASSERT_LT(start, reveal::sectionStart(i, kSections)) << "section " << i;
        start = reveal::sectionStart(i, kSections);
        // Each run is the same length, so the sequence has a pace rather than
        // the top hurrying and the bottom dawdling, and the last of them ends
        // where the panel is whole.
        EXPECT_NEAR(reveal::sectionSpan(kSections), 1.0 / (1.0 + reveal::kStagger * (kSections - 1)), 1e-12)
                << "section " << i;
        EXPECT_LE(start + reveal::sectionSpan(kSections), 1.0 + 1e-12) << "section " << i;
    }
    EXPECT_TRUE(near(reveal::sectionStart(0, kSections), 0.0));
    EXPECT_TRUE(near(reveal::sectionStart(kSections - 1, kSections) + reveal::sectionSpan(kSections), 1.0));

    // Half way through, the sections above are further gone than the ones below,
    // and none of them is already whole while another has not started.
    double behind = 1.0;
    for (size_t i = 0; i < kSections; ++i) {
        const double gone = reveal::sectionProgress(0.5, i, kSections);
        EXPECT_LE(gone, behind + 1e-9) << "section " << i;
        EXPECT_GE(gone, 0.0) << "section " << i;
        EXPECT_LE(gone, 1.0) << "section " << i;
        behind = gone;
    }
    EXPECT_LT(reveal::sectionProgress(0.5, kSections - 1, kSections),
              reveal::sectionProgress(0.5, 0, kSections));
}

// Whole means whole: nothing in the body is still fading when the panel is
// there, and nothing of it is left when the panel has gone.
TEST(ControlCenterReveal, TheBodyIsAssembledWhenThePanelIsWhole)
{
    for (size_t i = 0; i < kSections; ++i) {
        EXPECT_TRUE(near(reveal::sectionProgress(1.0, i, kSections), 1.0)) << "section " << i;
        EXPECT_TRUE(near(reveal::sectionProgress(0.0, i, kSections), 0.0)) << "section " << i;
        // Where it is at rest, it is at rest in every way the panel moves it.
        EXPECT_TRUE(near(reveal::riseOf(reveal::sectionProgress(1.0, i, kSections)), 0.0)) << "section " << i;
        EXPECT_TRUE(near(reveal::scaleOf(reveal::sectionProgress(1.0, i, kSections)), 1.0)) << "section " << i;
    }
    // Going out is the same sequence run backwards, so the body leaves from the
    // bottom up - the way it came.
    for (size_t i = 1; i < kSections; ++i) {
        EXPECT_GE(reveal::sectionProgress(0.4, i - 1, kSections), reveal::sectionProgress(0.4, i, kSections))
                << "section " << i;
    }
}

// A body of one group has nothing to be in sequence with, and a body with no
// groups is not a body.
TEST(ControlCenterReveal, OneSectionIsTheWholePanel)
{
    EXPECT_TRUE(near(reveal::sectionStart(0, 1), 0.0));
    EXPECT_TRUE(near(reveal::sectionSpan(1), 1.0));
    EXPECT_TRUE(near(reveal::sectionProgress(0.0, 0, 1), 0.0));
    EXPECT_TRUE(near(reveal::sectionProgress(0.5, 0, 1), 0.5));
    EXPECT_TRUE(near(reveal::sectionProgress(1.0, 0, 1), 1.0));
    EXPECT_TRUE(near(reveal::sectionProgress(0.0, 0, 0), 0.0));
    EXPECT_TRUE(near(reveal::sectionProgress(1.0, 0, 0), 1.0));
}

// A section that has not started is not half-there: it is nothing, and it starts
// showing only when its own turn comes.
TEST(ControlCenterReveal, ASectionWaitsForItsTurn)
{
    const double start = reveal::sectionStart(3, kSections);
    EXPECT_TRUE(near(reveal::sectionProgress(start * 0.5, 3, kSections), 0.0));
    EXPECT_TRUE(near(reveal::sectionProgress(start, 3, kSections), 0.0));
    EXPECT_GT(reveal::sectionProgress(start + reveal::sectionSpan(kSections) * 0.5, 3, kSections), 0.0);
    // And it never overshoots its place, whatever it is asked.
    for (double value : {-1.0, 0.0, 0.3, 0.7, 1.0, 4.0}) {
        for (size_t i = 0; i < kSections; ++i) {
            const double gone = reveal::sectionProgress(value, i, kSections);
            EXPECT_GE(gone, 0.0) << value << " " << i;
            EXPECT_LE(gone, 1.0) << value << " " << i;
        }
    }
}

// It comes in smoothly and stops smoothly: no jerk at either end of a section's
// run, which is what a panel that flickers on looks like when it is not eased.
TEST(ControlCenterReveal, EachRunStartsAndStopsGently)
{
    EXPECT_TRUE(near(reveal::ease(0.0), 0.0));
    EXPECT_TRUE(near(reveal::ease(0.5), 0.5));
    EXPECT_TRUE(near(reveal::ease(1.0), 1.0));
    EXPECT_TRUE(near(reveal::ease(-3.0), 0.0));
    EXPECT_TRUE(near(reveal::ease(7.0), 1.0));
    // The slope at the ends is nil, and the middle moves faster than either end.
    const double step = 0.001;
    EXPECT_LT(reveal::ease(step) - reveal::ease(0.0), reveal::ease(0.5 + step) - reveal::ease(0.5));
    EXPECT_LT(reveal::ease(1.0) - reveal::ease(1.0 - step), reveal::ease(0.5 + step) - reveal::ease(0.5));
    for (double t = 0.0; t < 1.0; t += 0.05) {
        EXPECT_LE(reveal::ease(t), reveal::ease(t + 0.05) + 1e-12) << t;
    }
}

// The position and the size follow the same progress as the opacity, so a
// section's three properties cannot drift apart mid-run.
TEST(ControlCenterReveal, ItRisesAndGrowsOnTheSameProgress)
{
    EXPECT_TRUE(near(reveal::riseOf(0.0), reveal::kRise));
    EXPECT_TRUE(near(reveal::riseOf(1.0), 0.0));
    EXPECT_TRUE(near(reveal::scaleOf(0.0), 1 - reveal::kShrink));
    EXPECT_TRUE(near(reveal::scaleOf(1.0), 1.0));
    double rise = reveal::riseOf(0.0);
    double scale = reveal::scaleOf(0.0);
    for (double p = 0.0; p <= 1.0001; p += 0.1) {
        EXPECT_LE(reveal::riseOf(p), rise + 1e-12) << p;
        EXPECT_GE(reveal::scaleOf(p), scale - 1e-12) << p;
        rise = reveal::riseOf(p);
        scale = reveal::scaleOf(p);
    }
    // Small enough that a control is where it looks like it is, large enough to
    // read as movement rather than a rounding error.
    EXPECT_LE(reveal::kRise, 12.0);
    EXPECT_GE(reveal::kRise, 2.0);
    EXPECT_LE(reveal::kShrink, 0.08);
    EXPECT_GE(reveal::kShrink, 0.01);
}
