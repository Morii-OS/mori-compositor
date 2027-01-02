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

    // The line the container is held by, measured from the edge of the screen: the container's
    // own edge sits exactly on the gap the placement control names. A container made thicker or
    // thinner therefore grows away from the edge and back towards it, and never slides along the
    // ground it stands on, and the number a person sets is the number of pixels between the dock
    // and the edge at every thickness - placement at its minimum puts the dock on the edge.
    //
    // Held by a middle taken from the container the base icons once drew, a thinner dock floated
    // away from the edge instead of closing on it: with the slider at 0 and a container of 59 that
    // middle sat 43 px from the edge, which left the container's own edge 13.5 px out and the glass
    // drawn inside it 17 px out - the latter being the gap a person counts when they say the dock
    // does not reach the bottom of the screen. A dock whose own container was thicker
    // than that baseline was pulled onto the edge and lost the gap entirely. Both are what this
    // number used to be. An upgrade of the dock nobody resized moves no pixel: at the container
    // the base icons draw for themselves the edge lands on the same 86 px of glass it always did.
    static int containerEdgeFromScreen(int edgeSpacing)
    {
        return std::max(0, edgeSpacing);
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
        // a background has always had. Below it the dot's gap starts giving way; above it the
        // container only grows. The ends keep their own rule either way, so which side of the
        // icons' own dock a number falls on still has to be known here.
        const int own = metrics.thickness();
        const int baseLength = metrics.lengthPadding;
        const int baseGround = metrics.edgePadding + metrics.outerPadding;
        const int wanted = std::max(tight, std::max(1, backgroundSize));

        // The ground the container keeps around its icons, measured to the icons themselves:
        // the space under them holds their running dots as well as the glass. It is shared out
        // in equal halves, at every thickness but the one the icons drew for themselves,
        // because that is what a dock is - the icons in the middle of the bar. A container that
        // spent its extra room on one side, or that took its thinning off one side, slid the
        // row inside its own glass as the number moved: at the proportions the shipped dock
        // keeps, a container of 59 around icons of 47 stood 5 px from one edge and 7 from the
        // other, and 78 tall stood 8 from one and 16 from the other. Even halves mean the icons
        // hold their place inside the glass at every number the control can name.
        //
        // One size cannot be even: below the container the dot needs, the under side has to keep
        // the dot and its pixel of glass however little the desktop side is left with. That is
        // the floor of the control, where a person is asking for a dock that hugs its icons, and
        // it is where the dot's gap goes first - a dot against an icon is still a dot.
        const int room = wanted - metrics.iconSize;
        // The two sides the icons' own dock drew, which is what a container nobody resized
        // has to keep: an upgrade moves no pixel, not even one. Every other number shares the
        // room in halves, and where the room is an odd number of pixels the last one goes to
        // the side the shipped dock already had more of.
        const int legacyUnder = metrics.edgePadding + metrics.dotSize + metrics.dotGap;
        const int legacyOver = metrics.outerPadding;
        int under = wanted == own ? legacyUnder : room / 2;
        if (wanted != own && room % 2 && legacyUnder > legacyOver)
            ++under;
        const int dotRoom = metrics.dotSize + kMinimumBackgroundPadding;
        if (under < dotRoom)
            under = dotRoom;
        // The gap gives itself up before the glass does, so a tight dock pulls its dot up to its
        // icon rather than pushing the icons away from the edge they sit above.
        const int gap = std::min(metrics.dotGap, std::max(0, under - dotRoom));
        metrics.dotGap = gap;
        metrics.edgePadding = std::max(kMinimumBackgroundPadding, under - metrics.dotSize - gap);
        metrics.outerPadding = std::max(kMinimumBackgroundPadding, room - under);

        // The ends. Below the icons' own dock they follow the ground, which is what makes a dock
        // at its floor touch its icons left and right as well as top and bottom; above it they
        // follow the container, which is what a person raising the background expects to see. At
        // the container the icons draw for themselves both rules give the padding the icons have
        // always had, so the two meet without a step at that number.
        const int free = std::max(0, wanted - (metrics.iconSize + metrics.dotSize + metrics.dotGap));
        metrics.lengthPadding = wanted < own
                ? std::max(kMinimumBackgroundPadding,
                           int(std::floor(double(baseLength) * double(free) /
                                           double(std::max(1, baseGround)) + 0.5)))
                : std::max(1, int(std::floor(kBaseLengthPadding * double(wanted) /
                                             double(kBaseBackgroundSize) + 0.5)));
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
