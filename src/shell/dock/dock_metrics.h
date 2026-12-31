// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_SHELL_DOCK_DOCK_METRICS_H_
#define CUTEFISH_SHELL_DOCK_DOCK_METRICS_H_

#include <algorithm>
#include <cmath>

namespace cutefish::shell {

struct DockMetrics {
    static constexpr int kBaseIconSize = 54;
    // What the base icon size drew before the background had a setting of its own:
    // edgePadding 4 + dotSize 4 + dotGap 8 + icon 54 + outerPadding 16. A background
    // left at this number for the icon size in use is the dock as it has always looked.
    static constexpr int kBaseBackgroundSize = 86;
    // Room kept between the icon-and-dot row and each edge of the background. A dock
    // thinner than that keeps this much on both sides rather than clipping its icons.
    // One pixel, because that is what the icon-derived dock kept at its smallest sizes:
    // anything larger would change how an existing setting looks.
    static constexpr int kMinimumBackgroundPadding = 1;
    // The background's own end padding at the base size, and the background size it
    // belongs to; the end padding follows the container rather than the icons.
    static constexpr int kBaseLengthPadding = 16;

    // The tightest a container can be: the icons, the running dot against them, and one
    // pixel of ground at either side. Anything thinner clips an icon or cuts a dot in half.
    //
    // This is smaller than the dock the icons draw for themselves, and the difference is
    // the dot's gap and the ground around the row. A person who drags the container to its
    // floor is asking for a dock that touches its icons, so the gap goes first - a dot
    // against an icon is still a dot - and the ground closes on the row in the proportion
    // it already has, which is what makes the floor land on exactly the icons and their
    // dot rather than one pixel short of it.
    static int minimumBackgroundSize(int iconSize)
    {
        const DockMetrics metrics = forIconSize(iconSize);
        return metrics.iconSize + metrics.dotSize + 2 * kMinimumBackgroundPadding;
    }

    // The line the container is held by, measured from the edge of the screen. The shell
    // places the container around it, so a container made thicker or thinner grows out of
    // the icons and back into them instead of sliding the whole dock along the ground it
    // stands on, and the only thing that stops it growing towards the edge is the edge.
    //
    // The line belongs to the dock as it has always been drawn, which is why an upgrade
    // moves no pixel: at the container the base icons draw for themselves the middle is
    // exactly where the container has always been, gap and all. It deliberately does *not*
    // follow the icon size. Held by the icons' own dock, the middle would climb as the
    // icons grew, and a person raising the icons - who asked for bigger icons and nothing
    // else - would find the container, its corners and the band of screen it reserves
    // dragged up the display with them. What it costs is the distance between the line and
    // the middle of the dock an icon size draws for itself: a dock whose own container is
    // thicker than the base is pulled towards the edge by at most the edge gap, because the
    // edge is where that pull ends, and one whose own container is thinner is lifted by half
    // the difference so that the glass closes around a row that stays where it was put.
    static double containerCentreFromEdge(int edgeSpacing)
    {
        return edgeSpacing + kBaseBackgroundSize / 2.0;
    }

    // The background's stored range: DockSettings refuses anything outside it, so a
    // hand-edited file cannot ask for a dock a screen cannot hold. The icon range is the
    // one Settings offers; the floor a background can actually reach at an icon size is
    // minimumBackgroundSize() below, which is why the smallest number here only binds for
    // the smallest icons, and the ceiling is largestBackgroundSize(), which lets a container
    // the icons themselves once drew back through without being cut down around them.
    //
    // The floor is below every icon size's own floor on purpose. A control whose smallest
    // number was thicker than the row it holds could never be closed up to its icons, and
    // the smallest sizes are exactly where a person asks it to.
    static constexpr int kSmallestIconSize = 32;
    static constexpr int kLargestIconSize = 128;
    static constexpr int kSmallestBackgroundSize = 32;
    static constexpr int kLargestBackgroundSize = 240;

    // The room between two icons, once its own setting. The base is what the icons have
    // always been spaced by - 16 units at the base icon size - and the range is wide
    // enough at both ends for a dock packed tight and a dock with air in it. 0 is a
    // legal number: an icon row with nothing between the icons.
    static constexpr int kBaseIconSpacing = 16;
    static constexpr int kSmallestIconSpacing = 0;
    static constexpr int kLargestIconSpacing = 48;
    // What a dock with no spacing setting of its own uses: a value that means "the gap
    // this icon size already drew", so an upgrade moves no pixel.
    static constexpr int kInheritedIconSpacing = -1;

    // How far a floating dock sits from the edge of the screen. The default is the gap
    // the old Dock/EdgeMargins of 10 drew, half of it, so the number a person sees is the
    // number of pixels between the dock and the edge and an upgrade keeps the dock it had.
    static constexpr int kBaseEdgeSpacing = 5;
    static constexpr int kSmallestEdgeSpacing = 0;
    static constexpr int kLargestEdgeSpacing = 64;

    int iconSize = 54;
    int iconGap = 16;
    int lengthPadding = 16;
    int outerPadding = 16;
    int dotGap = 8;
    int dotSize = 4;
    int edgePadding = 4;

    // Everything derived from the icon size alone, which is what a dock with no chosen
    // background size is: the container is as big as its icons and their running dots
    // need. Use forSizes() for what the shell draws.
    static DockMetrics forIconSize(int iconSize)
    {
        const double scale = std::max(1, iconSize) / double(kBaseIconSize);
        // Halves round away from zero.
        const auto scaled = [scale](int value) {
            return std::max(1, int(std::floor(value * scale + 0.5)));
        };
        DockMetrics metrics;
        metrics.iconSize = std::max(1, iconSize);
        metrics.iconGap = scaled(16);
        metrics.lengthPadding = scaled(16);
        metrics.outerPadding = scaled(16);
        metrics.dotGap = scaled(8);
        metrics.dotSize = scaled(4);
        metrics.edgePadding = scaled(4);
        return metrics;
    }

    // The two settings, apart. iconSize moves only the icons and what hangs off them -
    // their gap, their running dots, the bounce a launch plays - and leaves the
    // container's padding, corners and thickness where the background setting puts
    // them. backgroundSize moves only the container: it thickens or thins the dock and
    // scales its end padding, and never rescales an icon.
    //
    // A background smaller than the icon row needs is raised to that floor instead of
    // clipping the icons, so the drawn thickness is max(backgroundSize,
    // minimumBackgroundSize(iconSize)). The value a person set is kept as set.
    static DockMetrics forSizes(int iconSize, int backgroundSize,
                                int iconSpacing = kInheritedIconSpacing)
    {
        DockMetrics metrics = forIconSize(iconSize);
        // Its own setting, and independent in both directions: this moves the icons apart
        // and rescales nothing - not the icons, not the container, not the dots.
        if (iconSpacing >= 0)
            metrics.iconGap = std::max(0, iconSpacing);

        const int tight = minimumBackgroundSize(iconSize);
        // The dock the icons draw for themselves, which is what a machine that never chose
        // a background has always had, and what every number below is measured from.
        const int own = metrics.thickness();
        const int baseLength = metrics.lengthPadding;
        const int baseGround = metrics.edgePadding + metrics.outerPadding;
        const int wanted = std::max(tight, std::max(1, backgroundSize));

        if (wanted < own) {
            // Thinner than the icons' own dock. What comes back off it is the dot's gap
            // first and then the ground at either side of the row, in the proportion the
            // shipped dock keeps it in. Proportion rather than equal halves, because equal
            // halves would take the last pixel off the desktop side long before the edge
            // side had given anything up, and the dock would end up thicker on one side
            // than the other at exactly the size where it is supposed to hug its icons.
            const int missing = own - wanted;
            const int gap = std::min(missing, metrics.dotGap);
            metrics.dotGap -= gap;
            const int ground = missing - gap;
            const int edgeGround = metrics.edgePadding - kMinimumBackgroundPadding;
            const int outerGround = metrics.outerPadding - kMinimumBackgroundPadding;
            const int totalGround = edgeGround + outerGround;
            int fromEdge = totalGround > 0
                    ? int(std::floor(double(ground) * double(edgeGround) / double(totalGround) + 0.5))
                    : ground;
            fromEdge = std::clamp(fromEdge, 0, std::min(ground, edgeGround));
            metrics.edgePadding -= fromEdge;
            metrics.outerPadding -= std::min(ground - fromEdge, outerGround);
            // The ends follow the ground rather than the container, which is what makes a
            // dock at its floor touch its icons left and right as well as top and bottom.
            // At the container the icons draw for themselves this is the padding they have
            // always had, so the two halves of this function meet without a step.
            const int free = std::max(0, wanted - (metrics.iconSize + metrics.dotSize + metrics.dotGap));
            metrics.lengthPadding = std::max(
                    kMinimumBackgroundPadding,
                    int(std::floor(double(baseLength) * double(free) / double(std::max(1, baseGround)) + 0.5)));
            return metrics;
        }

        // The row that has to fit: the icons, the gap under them, and the dots.
        const int rowExtent = metrics.iconSize + metrics.dotGap + metrics.dotSize;
        const int free = std::max(2 * kMinimumBackgroundPadding, wanted - rowExtent);
        // The padding the icons drew on their own, and what this container has to hold.
        // The difference between the two goes equally to both sides, and a container
        // thinner than the icons' own dock gives it up equally from both sides too.
        //
        // That is what keeps the icons still. The dock is anchored at the screen's edge,
        // so a container that spent its extra room on one side would slide the icon row
        // along the bar as the number moved: at one fifth to the dot side, eight
        // twentieths of every step went to the desktop side and the icons ended up
        // hugging the screen edge however thick the dock was made. Shared out evenly,
        // the container grows about the row and the row keeps the place it had inside it -
        // the same number of pixels of ground at either side, at every value the slider
        // can name. At the size the icons draw for themselves the difference is nil, so
        // a dock nobody has moved is drawn pixel for pixel as it was.
        const int extra = free - (metrics.edgePadding + metrics.outerPadding);
        const int toEdge = int(std::floor(double(extra) / 2.0 + 0.5));
        const int edge = std::max(kMinimumBackgroundPadding, metrics.edgePadding + toEdge);
        const int outer = std::max(kMinimumBackgroundPadding, free - edge);
        metrics.edgePadding = edge;
        metrics.outerPadding = outer;
        metrics.lengthPadding = std::max(
                1, int(std::floor(kBaseLengthPadding * double(wanted) / double(kBaseBackgroundSize) + 0.5)));
        return metrics;
    }

    // The largest background an icon size may be stored with. The control's own ceiling
    // is kLargestBackgroundSize; a file written before the container had a setting of its
    // own can still hold more, because an icon size outside the control's range once drew
    // a dock that thick. Reading such a number back is what keeps an upgraded system
    // showing the dock it showed before, so the ceiling makes room for it rather than
    // thinning the dock out from under the icons.
    static int largestBackgroundSize(int iconSize)
    {
        return std::max(kLargestBackgroundSize, defaultBackgroundSize(iconSize));
    }

    // What the dock's background measures when nobody has set it: the thickness the
    // icon-derived dock drew, so an upgrade changes no pixel.
    static int defaultBackgroundSize(int iconSize)
    {
        return forIconSize(iconSize).thickness();
    }

    int thickness() const { return edgePadding + dotSize + dotGap + iconSize + outerPadding; }
    int sectionExtent() const { return int(std::floor(iconGap * 1.5 + 0.5)); }
    int pitch() const { return iconSize + iconGap; }
    int dotAreaSize() const { return edgePadding + dotSize + dotGap; }
    int bounceHeight() const { return int(std::floor(iconSize * 0.35 + 0.5)); }
    int bounceRoom() const { return std::max(0, bounceHeight() - outerPadding); }
    static constexpr double kEndRoomSlots = 0.8;
    int endRoom() const { return int(std::ceil(pitch() * kEndRoomSlots)); }
    int length(int itemCount) const
    {
        return lengthPadding * 2 + itemCount * iconSize + std::max(0, itemCount - 1) * iconGap;
    }

    bool operator==(const DockMetrics &) const = default;
};

struct DrawnDockMetrics {
    double iconSize = 54;
    double iconGap = 16;
    double lengthPadding = 16;
    double outerPadding = 16;
    double dotGap = 8;
    double dotSize = 4;
    double edgePadding = 4;
    double separatorExtent = 24;
    double thickness = 86;

    static DrawnDockMetrics of(const DockMetrics &metrics)
    {
        return {double(metrics.iconSize),      double(metrics.iconGap),
                double(metrics.lengthPadding), double(metrics.outerPadding),
                double(metrics.dotGap),        double(metrics.dotSize),
                double(metrics.edgePadding),   double(metrics.sectionExtent()),
                double(metrics.thickness())};
    }

    static DrawnDockMetrics blend(const DrawnDockMetrics &from, const DrawnDockMetrics &to,
                                  double progress)
    {
        const auto mix = [progress](double a, double b) { return a + (b - a) * progress; };
        return {mix(from.iconSize, to.iconSize),
                mix(from.iconGap, to.iconGap),
                mix(from.lengthPadding, to.lengthPadding),
                mix(from.outerPadding, to.outerPadding),
                mix(from.dotGap, to.dotGap),
                mix(from.dotSize, to.dotSize),
                mix(from.edgePadding, to.edgePadding),
                mix(from.separatorExtent, to.separatorExtent),
                mix(from.thickness, to.thickness)};
    }
};

} // namespace cutefish::shell

#endif // CUTEFISH_SHELL_DOCK_DOCK_METRICS_H_
