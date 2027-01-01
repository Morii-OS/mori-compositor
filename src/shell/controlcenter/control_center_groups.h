// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_SHELL_CONTROLCENTER_CONTROL_CENTER_GROUPS_H_
#define CUTEFISH_SHELL_CONTROLCENTER_CONTROL_CENTER_GROUPS_H_

#include <algorithm>
#include <cstddef>
#include <vector>

#include "ui/geometry.h"

namespace cutefish::shell::groups {

// The Control Center is one body rather than a tray of cards: groups of
// controls, each a rounded piece of the same glass, joined to the group above
// and below it by a neck. The body is worked out here, in the open, where it
// can be measured without a window - and because a neck belongs to the two
// pieces it joins, neither of them can be left to place it alone.

// The panel's own width, and the room it keeps between its body and the edges
// of its window, where the glass would have nothing to hold on to.
inline constexpr double kWidth = 330;
inline constexpr double kInset = 14;

// Between two joined groups. The power row stands on its own at the bottom,
// further off the rest and joined to nothing.
inline constexpr double kGap = 11;
inline constexpr double kSessionGap = 19;
// Two controls standing side by side are pills this far apart, their own neck
// bridging the gap between them.
inline constexpr double kPillGap = 6;

// The groups' heights, measured off the reference sheet and scaled onto this body.
// The sheet's body is 389 wide and this one is kWidth (330), so each number below is
// the measured one times 330/389. Measured, in the sheet's own pixels: a two-control
// group 75, the media group 112, the camera/battery group 126, the two level groups
// 71 and 70, the power row 70, the gap between groups 13 to 14, and the room above
// the power row 22. The power row is the one height the sheet's ratio is not kept to:
// it is asked for slimmer than the sheet has it, and its glyphs go with it - see
// SessionTile::kIconSize.
inline constexpr double kRowHeight = 64;
inline constexpr double kMediaHeight = 95;
inline constexpr double kPrivacyHeight = 107;
inline constexpr double kSliderHeight = 60;
inline constexpr double kSessionHeight = 56;

// How far each may be pressed down when the screen is short of room: the gaps
// close first, then every group shrinks towards its own floor.
inline constexpr double kGapFloor = 8;
inline constexpr double kSessionGapFloor = 13;
inline constexpr double kRowFloor = 50;
inline constexpr double kMediaFloor = 70;
inline constexpr double kPrivacyFloor = 82;
inline constexpr double kSliderFloor = 50;
inline constexpr double kSessionFloor = 48;

// A group's corner. A group no taller than twice this is round at both ends.
//
// The scale of corners lives in ui::Theme, and the body's own glass takes its panel
// step; a group inside that glass is a joined pill, so how round it is follows from how
// tall it is rather than from the scale. The tallest pill the body carries is
// kRowHeight, 64 logical pixels, and a corner at half of that makes the row a pure
// capsule, leaving the hairline between two of them and the neck below them no flat
// edge to meet. tests/design-token-drift.py records this as the one corner the shell
// still owns as a number, and fails a build in which it no longer is.
inline constexpr double kRadius = 32;
// Across a neck that joins two groups, and across one that joins two controls
// standing side by side.
inline constexpr double kNeckWidth = 18;
inline constexpr double kPillNeckHeight = 22;
// How far a neck reaches past the edge it crosses, into both pieces it joins,
// so the body is one piece of glass rather than a pile of them.
inline constexpr double kNeckOverlap = 14;

// What a group keeps between its own edge and the controls inside it.
inline constexpr double kGroupInset = 8;
// The sound's output button, which hangs off the end of its slider.
inline constexpr double kOutputSize = 44;
inline constexpr double kOutputGap = 6;
// The power row's buttons keep this much room at the row's ends and between one
// another. The row lays its own buttons out by this rule, so the hairlines the
// body draws between them fall where the buttons actually meet.
inline constexpr double kSessionPadding = 10;
inline constexpr double kSessionCellGap = 4;

// One group of the panel, in the order the panel draws them.
enum class Kind {
    Users,       // the applications using a camera, a microphone or the sound
    Connections, // Wi-Fi, Ethernet, Bluetooth
    Media,       // what is playing
    Appearance,  // Dark Mode, Do Not Disturb
    Privacy,     // the camera and the microphone, and the charge
    Brightness,
    Sound,
    Night,   // Night Shift, Screenshot
    Record,  // Record Screen, Caffeine
    Session, // lock, suspend, restart, shut down
};

// What the panel holds. A control the system cannot answer for is left out
// rather than drawn dead, so the body is worked out from what is really there.
struct Contents {
    // The strip of names, and how tall it is with the names it has.
    bool users = false;
    double usersHeight = 0;
    bool wireless = true;
    bool ethernet = false;
    bool bluetooth = true;
    bool media = true;
    bool darkMode = true;
    bool doNotDisturb = true;
    bool camera = true;
    bool microphone = true;
    bool battery = true;
    bool brightness = true;
    bool sound = true;
    bool nightShift = true;
    bool screenshot = true;
    bool record = true;
    bool caffeine = true;
    // Lock, suspend, restart, shutdown - only those the session may ask for.
    size_t sessionActions = 4;
};

// A rounded rectangle of the body: a group, one control's pill, or a neck.
// Zero radius means half the smaller side, which is what makes a pill round at
// its ends.
struct Piece {
    ui::RectF rect;
    double radius = 0;

    double corner() const { return radius > 0 ? radius : std::min(rect.width, rect.height) / 2; }

    bool operator==(const Piece &other) const { return rect == other.rect && radius == other.radius; }
};

// One group, and the places of the controls inside it.
struct Group {
    Kind kind = Kind::Connections;
    // What the group covers, pills and necks and all.
    ui::RectF rect;
    // The controls' own places, in the order they are drawn:
    // a row of pills gives one place per pill, left to right; the media group
    // its cover, its words and its buttons; the privacy group the camera, the
    // microphone and the charge; a slider its own place, and the sound's place
    // its output button as well; the power row one place per action. A group of
    // one control - the names, when there are any - gives its own place.
    std::vector<ui::RectF> cells;
    // The hairlines the group draws between its halves: one down the middle of
    // the privacy group, one between each pair of power buttons.
    std::vector<ui::RectF> dividers;

    bool operator==(const Group &other) const
    {
        return kind == other.kind && rect == other.rect && cells == other.cells && dividers == other.dividers;
    }
};

struct Layout {
    double width = kWidth;
    // From the body's top to its bottom, without the panel's inset.
    double height = 0;
    std::vector<Group> groups;
    // What the glass is cut to: every group, every pill, every neck.
    std::vector<Piece> pieces;
    double inset = kInset;

    // The window's own height: the body and the room above and below it.
    double windowHeight() const { return height + 2 * inset; }

    const Group *group(Kind kind) const
    {
        for (const Group &group : groups) {
            if (group.kind == kind)
                return &group;
        }
        return nullptr;
    }
};

// A row of `count` pills across `width`, joined by a neck between neighbours.
// The pills go into `cells`, the pills and necks into `pieces`.
inline void layoutRow(double width, double y, double height, size_t count, std::vector<ui::RectF> &cells,
                      std::vector<Piece> &pieces)
{
    if (count == 0)
        return;
    const double radius = height / 2;
    const double gap = count > 1 ? kPillGap : 0;
    const double pill = (width - gap * double(count - 1)) / double(count);
    for (size_t i = 0; i < count; ++i) {
        cells.push_back({double(i) * (pill + gap), y, pill, height});
        pieces.push_back({cells.back(), radius});
    }
    for (size_t i = 1; i < count; ++i) {
        const ui::RectF &left = cells[i - 1];
        const ui::RectF &right = cells[i];
        const double height2 = std::min(kPillNeckHeight, height * 0.8);
        pieces.push_back({{left.x + left.width - kNeckOverlap, y + (height - height2) / 2,
                           right.x - left.x - left.width + 2 * kNeckOverlap, height2},
                          height2 / 2});
    }
}

// The places inside the privacy group: the camera over the microphone, the
// charge beside them, and the hairline between the two halves. Where the
// system has no privacy switches, or no battery, the other half takes the
// whole group.
inline void layoutPrivacy(const ui::RectF &rect, bool switches, bool battery, Group &group)
{
    const double half = rect.width / 2;
    if (switches && battery) {
        const double row = (rect.height - 2 * kGroupInset) / 2;
        group.cells.push_back({kGroupInset, rect.y + 2, half - kGroupInset * 2, row});
        group.cells.push_back({kGroupInset, rect.y + 2 + row, half - kGroupInset * 2, row});
        group.cells.push_back({half + kGroupInset, rect.y + kGroupInset, half - kGroupInset * 2,
                               rect.height - 2 * kGroupInset});
        group.dividers.push_back({half - 0.5, rect.y + kGroupInset, 1, rect.height - 2 * kGroupInset});
        return;
    }
    if (switches) {
        const double row = (rect.height - 2 * kGroupInset) / 2;
        group.cells.push_back({kGroupInset, rect.y + 2, rect.width - 2 * kGroupInset, row});
        group.cells.push_back({kGroupInset, rect.y + 2 + row, rect.width - 2 * kGroupInset, row});
        return;
    }
    group.cells.push_back({kGroupInset, rect.y + kGroupInset, rect.width - 2 * kGroupInset,
                           rect.height - 2 * kGroupInset});
}

// The body, `width` across and no taller than `available` where that is given.
// Nothing here knows what a control does: it knows only which ones are there,
// and how much room they take.
inline Layout build(const Contents &contents, double width = kWidth, double available = 0)
{
    struct Entry {
        Kind kind;
        double height;
        double floor;
        size_t pills;
    };
    std::vector<Entry> entries;
    const auto add = [&](Kind kind, double height, double low, size_t pills) {
        entries.push_back({kind, height, low, pills});
    };

    if (contents.users && contents.usersHeight > 0)
        add(Kind::Users, contents.usersHeight, contents.usersHeight, 1);
    if (const size_t radios = size_t(contents.wireless) + size_t(contents.ethernet)
        + size_t(contents.bluetooth);
        radios > 0)
        add(Kind::Connections, kRowHeight, kRowFloor, radios);
    if (contents.media)
        add(Kind::Media, kMediaHeight, kMediaFloor, 1);
    if (const size_t look = size_t(contents.darkMode) + size_t(contents.doNotDisturb); look > 0)
        add(Kind::Appearance, kRowHeight, kRowFloor, look);
    if (contents.camera || contents.microphone || contents.battery)
        add(Kind::Privacy, kPrivacyHeight, kPrivacyFloor, 1);
    if (contents.brightness)
        add(Kind::Brightness, kSliderHeight, kSliderFloor, 1);
    if (contents.sound)
        add(Kind::Sound, kSliderHeight, kSliderFloor, 1);
    if (const size_t shots = size_t(contents.nightShift) + size_t(contents.screenshot); shots > 0)
        add(Kind::Night, kRowHeight, kRowFloor, shots);
    if (const size_t kept = size_t(contents.record) + size_t(contents.caffeine); kept > 0)
        add(Kind::Record, kRowHeight, kRowFloor, kept);
    if (contents.sessionActions > 0)
        add(Kind::Session, kSessionHeight, kSessionFloor, contents.sessionActions);

    // The gaps close first: a panel whose groups have breathed closer is still
    // the same panel, and it is the gaps that are spare. Then every group
    // shrinks towards its own floor, together, one logical pixel at a time so
    // that nothing overshoots the room it was given.
    double gap = kGap;
    double sessionGap = kSessionGap;
    std::vector<double> heights;
    for (const Entry &entry : entries)
        heights.push_back(entry.height);
    const auto total = [&]() {
        double sum = 0;
        for (size_t i = 0; i < heights.size(); ++i) {
            sum += heights[i];
            if (i + 1 < heights.size())
                sum += entries[i + 1].kind == Kind::Session ? sessionGap : gap;
        }
        return sum;
    };
    if (available > 0) {
        const double room = std::max(0.0, available - 2 * kInset);
        while (total() > room && (gap > kGapFloor || sessionGap > kSessionGapFloor)) {
            if (gap > kGapFloor)
                gap = std::max(kGapFloor, gap - 1);
            else
                sessionGap = std::max(kSessionGapFloor, sessionGap - 1);
        }
        while (total() > room) {
            bool moved = false;
            for (size_t i = 0; i < heights.size() && total() > room; ++i) {
                if (heights[i] <= entries[i].floor)
                    continue;
                heights[i] = std::max(entries[i].floor, heights[i] - 1);
                moved = true;
            }
            if (!moved)
                break;
        }
    }

    Layout layout;
    layout.width = width;
    double y = 0;
    for (size_t i = 0; i < entries.size(); ++i) {
        const Entry &entry = entries[i];
        const double height = heights[i];
        const bool last = i + 1 == entries.size();
        const double below = last ? 0 : entries[i + 1].kind == Kind::Session ? sessionGap : gap;

        Group group;
        group.kind = entry.kind;
        group.rect = {0, y, width, height};
        switch (entry.kind) {
        case Kind::Users:
            // A capsule of names, as wide as the group and no taller than it.
            group.cells.push_back(group.rect);
            layout.pieces.push_back({group.rect, std::min(kRadius, height / 2)});
            break;
        case Kind::Connections:
        case Kind::Appearance:
        case Kind::Night:
        case Kind::Record:
            layoutRow(width, y, height, entry.pills, group.cells, layout.pieces);
            break;
        case Kind::Media: {
            const double cover = height - 2 * kGroupInset;
            group.cells.push_back({kGroupInset, y + kGroupInset, cover, cover});
            const double buttons = 3 * 30 + 2 * 6;
            group.cells.push_back({kGroupInset + cover + 12, y + kGroupInset,
                                   width - kGroupInset * 2 - cover - buttons - 12, height - 2 * kGroupInset});
            group.cells.push_back({width - kGroupInset - buttons, y + (height - 30) / 2, buttons, 30});
            layout.pieces.push_back({group.rect, std::min(kRadius, height / 2)});
            break;
        }
        case Kind::Privacy:
            layoutPrivacy(group.rect, contents.camera || contents.microphone, contents.battery, group);
            layout.pieces.push_back({group.rect, std::min(kRadius, height / 2)});
            break;
        case Kind::Brightness:
            // A slider lays its track out inside its own place, so it is given
            // the group rather than the track.
            group.cells.push_back(group.rect);
            layout.pieces.push_back({group.rect, std::min(kRadius, height / 2)});
            break;
        case Kind::Sound: {
            // The slider and the button that hangs off its end, the pill's
            // rounded end lost inside the button's own circle.
            const double pill = width - kOutputSize - kOutputGap + kNeckOverlap;
            group.cells.push_back({0, y, pill, height});
            group.cells.push_back({width - kOutputSize, y + (height - kOutputSize) / 2, kOutputSize,
                                   kOutputSize});
            layout.pieces.push_back({{0, y, pill, height}, height / 2});
            layout.pieces.push_back({group.cells.back(), kOutputSize / 2});
            break;
        }
        case Kind::Session: {
            // One button per action the session may ask for, a hairline from
            // each one to the next. The row the tile lays out keeps the same
            // padding and the same gap, so these cells are where its buttons
            // land and the hairlines between them are not drawn over a button.
            const double cell = (width - 2 * kSessionPadding - kSessionCellGap * double(entry.pills - 1))
                    / double(entry.pills);
            for (size_t c = 0; c < entry.pills; ++c)
                group.cells.push_back({kSessionPadding + double(c) * (cell + kSessionCellGap), y, cell, height});
            for (size_t c = 1; c < entry.pills; ++c) {
                const double between = kSessionPadding + double(c) * (cell + kSessionCellGap) - kSessionCellGap / 2;
                group.dividers.push_back({between - 0.5, y + kGroupInset, 1, height - 2 * kGroupInset});
            }
            layout.pieces.push_back({group.rect, std::min(kRadius, height / 2)});
            break;
        }
        }
        layout.groups.push_back(group);

        // The neck down to the next group, at the body's own middle. The power
        // row is joined to nothing.
        if (!last && entries[i + 1].kind != Kind::Session) {
            const double neck = std::min(kNeckWidth, width / 12);
            layout.pieces.push_back(
                    {{(width - neck) / 2, y + height - kNeckOverlap, neck, below + 2 * kNeckOverlap}, neck / 2});
        }
        y += height + below;
    }

    // The last group added no gap below itself, so `y` is the body's own height.
    layout.height = y;
    return layout;
}

} // namespace cutefish::shell::groups

#endif // CUTEFISH_SHELL_CONTROLCENTER_CONTROL_CENTER_GROUPS_H_
