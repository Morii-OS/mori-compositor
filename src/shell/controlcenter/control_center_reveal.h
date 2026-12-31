// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_SHELL_CONTROLCENTER_CONTROL_CENTER_REVEAL_H_
#define CUTEFISH_SHELL_CONTROLCENTER_CONTROL_CENTER_REVEAL_H_

#include <algorithm>
#include <cstddef>

namespace cutefish::shell::reveal {

// The body's sections do not arrive all at once. Each one comes in on the same
// short run, started a little after the one above it, so the panel reads as
// something assembled from the top down rather than a picture switched on - and
// going out again from the bottom up, which is the way it came.
//
// The panel's own glass is not part of this: it comes and goes as the look's
// presence has it, and the sections are timed against that same value, so there
// is one clock in the window and nothing to fall out of step with it.

// How much later a section starts, as a share of a section's own run. None at
// all and the body arrives as one; this is the point at which the sections are
// clearly a sequence without the last of them arriving after the panel has
// already settled.
constexpr double kStagger = 0.30;

// A section still on its way sits this many logical pixels below its place, and
// is drawn this much smaller than it will be. Both are small: the panel hangs
// under the bar and does not travel, and a section that flew in has to be caught
// again before it can be clicked.
constexpr double kRise = 7.0;
constexpr double kShrink = 0.035;

// Where a section's run begins on the body's own 0 to 1. The last section ends
// exactly at the end of it, so the whole body is assembled by the time the
// panel's glass is - which is the coordination asked for, in one number.
inline double sectionStart(size_t index, size_t count, double stagger = kStagger)
{
    if (count <= 1)
        return 0;
    const double runs = 1.0 + stagger * double(count - 1);
    return stagger * double(index) / runs;
}

// The span of one section's run on the same scale.
inline double sectionSpan(size_t count, double stagger = kStagger)
{
    return 1.0 / (1.0 + stagger * double(count > 0 ? count - 1 : 0));
}

// Smooth in, smooth out. Its slope is nil at both ends, which is what keeps a
// section that has just arrived, or is about to leave, from appearing to stop.
inline double ease(double t)
{
    const double x = std::clamp(t, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

// How far a section has gone, 0 not started and 1 in place. `value` is the
// panel's presence: 0 gone, 1 whole.
inline double sectionProgress(double value, size_t index, size_t count, double stagger = kStagger)
{
    if (count <= 1)
        return ease(value);
    const double start = sectionStart(index, count, stagger);
    return ease((std::clamp(value, 0.0, 1.0) - start) / sectionSpan(count, stagger));
}

// How far below its place a section at `progress` sits.
inline double riseOf(double progress)
{
    return (1 - std::clamp(progress, 0.0, 1.0)) * kRise;
}

// And how much smaller it is drawn.
inline double scaleOf(double progress)
{
    return 1 - (1 - std::clamp(progress, 0.0, 1.0)) * kShrink;
}

} // namespace cutefish::shell::reveal

#endif // CUTEFISH_SHELL_CONTROLCENTER_CONTROL_CENTER_REVEAL_H_
