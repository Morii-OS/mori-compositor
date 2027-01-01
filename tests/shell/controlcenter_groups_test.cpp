// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <gtest/gtest.h>

#include <cmath>

#include "shell/controlcenter/control_center_groups.h"

using cutefish::shell::groups::Contents;
using cutefish::shell::groups::Group;
using cutefish::shell::groups::Kind;
using cutefish::shell::groups::Layout;
using cutefish::shell::groups::Piece;
using cutefish::ui::RectF;
namespace groups = cutefish::shell::groups;

namespace {

bool near(double a, double b, double within = 0.001)
{
    return std::abs(a - b) <= within;
}

bool holds(const RectF &whole, const RectF &part)
{
    return part.x >= whole.x - 0.001 && part.y >= whole.y - 0.001
            && part.x + part.width <= whole.x + whole.width + 0.001
            && part.y + part.height <= whole.y + whole.height + 0.001;
}

const Group *find(const Layout &layout, Kind kind)
{
    return layout.group(kind);
}

TEST(ControlCenterGroups, TheBodyIsOneColumnOfGroupsInTheReferencesOrder)
{
    const Layout layout = groups::build(Contents {});
    ASSERT_EQ(layout.groups.size(), 9u);
    const std::vector<Kind> expected {Kind::Connections, Kind::Media, Kind::Appearance, Kind::Privacy,
                                      Kind::Brightness, Kind::Sound, Kind::Night, Kind::Record, Kind::Session};
    for (size_t i = 0; i < expected.size(); ++i)
        EXPECT_EQ(layout.groups[i].kind, expected[i]);

    // Every group is as wide as the panel, and they follow one another down
    // the column.
    double y = 0;
    for (size_t i = 0; i < layout.groups.size(); ++i) {
        const Group &group = layout.groups[i];
        EXPECT_NEAR(group.rect.x, 0, 0.001);
        EXPECT_NEAR(group.rect.width, groups::kWidth, 0.001);
        EXPECT_NEAR(group.rect.y, y, 0.001);
        EXPECT_GT(group.rect.height, 0);
        if (i + 1 < layout.groups.size()) {
            const double gap = layout.groups[i + 1].kind == Kind::Session ? groups::kSessionGap : groups::kGap;
            y += group.rect.height + gap;
        }
    }
    y += layout.groups.back().rect.height;
    EXPECT_NEAR(layout.height, y, 0.001);
    EXPECT_NEAR(layout.windowHeight(), layout.height + 2 * groups::kInset, 0.001);
}

// The body's proportions are the reference sheet's, measured rather than remembered.
// The sheet's own body is 389 wide; these ratios come out of it directly: a
// two-control group 75 tall (0.193 of the width), the media group 112 (0.288), the
// camera/battery group 126 (0.324), the two level groups 71 and 70 (0.183, 0.180), a
// gap of 13 to 14 (0.035) and the room above the power row 22 (0.057).
TEST(ControlCenterGroups, TheBodyKeepsTheReferencesProportions)
{
    const Layout layout = groups::build(Contents {});
    const double width = groups::kWidth;
    struct Measured {
        Kind kind;
        double ratio;
    };
    const std::vector<Measured> measured {
            {Kind::Connections, 75.0 / 389},
            {Kind::Media, 112.0 / 389},
            {Kind::Appearance, 75.0 / 389},
            {Kind::Privacy, 126.0 / 389},
            {Kind::Brightness, 71.0 / 389},
            {Kind::Sound, 70.0 / 389},
            {Kind::Night, 75.0 / 389},
            {Kind::Record, 75.0 / 389},
    };
    for (const Measured &want : measured) {
        const Group *group = find(layout, want.kind);
        ASSERT_TRUE(group) << int(want.kind);
        EXPECT_NEAR(group->rect.height / width, want.ratio, 0.012) << int(want.kind);
    }

    // The gaps too. The power row is asked for slimmer than the sheet has it, so it is
    // the one group checked against the sheet rather than matched to it: it must stay
    // the slimmest thing in the body.
    EXPECT_NEAR(groups::kGap / width, 13.5 / 389.0, 0.012);
    EXPECT_NEAR(groups::kSessionGap / width, 22.0 / 389.0, 0.012);
    const Group *session = find(layout, Kind::Session);
    ASSERT_TRUE(session);
    EXPECT_LT(session->rect.height / width, 75.0 / 389.0);
    EXPECT_GT(session->rect.height / width, 0.15);
}

TEST(ControlCenterGroups, ThePowerRowStandsApartAndIsJoinedToNothing)
{
    const Layout layout = groups::build(Contents {});
    const Group *record = find(layout, Kind::Record);
    const Group *session = find(layout, Kind::Session);
    ASSERT_TRUE(record);
    ASSERT_TRUE(session);
    EXPECT_NEAR(session->rect.y - (record->rect.y + record->rect.height), groups::kSessionGap, 0.001);
    EXPECT_GT(groups::kSessionGap, groups::kGap);

    // Nothing bridges the gap: a neck would make the power row part of the body
    // above it, and the reference keeps it free.
    for (const Piece &piece : layout.pieces) {
        const bool crosses = piece.rect.y + piece.rect.height > record->rect.y + record->rect.height + 0.5
                && piece.rect.y < session->rect.y - 0.5;
        EXPECT_FALSE(crosses) << "a piece hangs in the gap above the power row";
    }
}

TEST(ControlCenterGroups, EachGroupIsJoinedToTheOneBelowItByANeckAtTheMiddle)
{
    const Layout layout = groups::build(Contents {});
    for (size_t i = 0; i + 1 < layout.groups.size(); ++i) {
        const Group &above = layout.groups[i];
        const Group &below = layout.groups[i + 1];
        if (below.kind == Kind::Session)
            continue;
        int joined = 0;
        for (const Piece &piece : layout.pieces) {
            if (piece.rect == above.rect || piece.rect == below.rect)
                continue;
            const bool crosses = piece.rect.y < above.rect.y + above.rect.height
                    && piece.rect.y + piece.rect.height > below.rect.y;
            if (!crosses)
                continue;
            ++joined;
            // It belongs to both, and it is at the body's own middle.
            EXPECT_LT(piece.rect.y, above.rect.y + above.rect.height - 1) << "the neck does not reach up";
            EXPECT_GT(piece.rect.y + piece.rect.height, below.rect.y + 1) << "the neck does not reach down";
            EXPECT_NEAR(piece.rect.x + piece.rect.width / 2, layout.width / 2, 0.001);
        }
        EXPECT_EQ(joined, 1) << "group " << i << " is not joined by exactly one neck";
    }
}

TEST(ControlCenterGroups, EveryControlHasItsPlaceInsideItsGroup)
{
    const Layout layout = groups::build(Contents {});
    for (const Group &group : layout.groups) {
        EXPECT_FALSE(group.cells.empty());
        for (const RectF &cell : group.cells) {
            EXPECT_GT(cell.width, 0);
            EXPECT_GT(cell.height, 0);
            EXPECT_TRUE(holds(group.rect, cell)) << "a control of group " << int(group.kind) << " is outside it";
        }
        for (const RectF &line : group.dividers)
            EXPECT_TRUE(holds(group.rect, line));
    }
}

TEST(ControlCenterGroups, ThePillsOfARowFillItsWidthAndAreJoined)
{
    const Layout layout = groups::build(Contents {});
    for (const Kind kind : {Kind::Connections, Kind::Appearance, Kind::Night, Kind::Record}) {
        const Group *group = find(layout, kind);
        ASSERT_TRUE(group);
        ASSERT_EQ(group->cells.size(), 2u) << int(kind);
        const RectF &left = group->cells[0];
        const RectF &right = group->cells[1];
        EXPECT_NEAR(left.width, right.width, 0.001);
        EXPECT_NEAR(left.width * 2 + groups::kPillGap, layout.width, 0.001);
        EXPECT_NEAR(right.x - (left.x + left.width), groups::kPillGap, 0.001);
        // A round-ended pill, and a neck whose ends are lost inside both.
        EXPECT_NEAR(group->rect.height / 2, left.height / 2, 0.001);
        int bridges = 0;
        for (const Piece &piece : layout.pieces) {
            if (piece.rect.y < group->rect.y || piece.rect.y + piece.rect.height > group->rect.y
                    + group->rect.height)
                continue;
            if (piece.rect.x > left.x + left.width || piece.rect.x + piece.rect.width < right.x)
                continue;
            ++bridges;
            EXPECT_LT(piece.rect.x, left.x + left.width) << "the neck stops short of the pill";
            EXPECT_GT(piece.rect.x + piece.rect.width, right.x) << "the neck stops short of the pill";
            EXPECT_LT(piece.rect.height, group->rect.height) << "the neck is as fat as the pills it joins";
        }
        EXPECT_EQ(bridges, 1) << int(kind);
    }
}

TEST(ControlCenterGroups, ThePrivacyGroupHoldsItsThreeControlsAndAHairline)
{
    const Layout layout = groups::build(Contents {});
    const Group *group = find(layout, Kind::Privacy);
    ASSERT_TRUE(group);
    ASSERT_EQ(group->cells.size(), 3u);
    const RectF &camera = group->cells[0];
    const RectF &microphone = group->cells[1];
    const RectF &battery = group->cells[2];
    // The camera over the microphone, in the left half; the charge in the
    // right; the hairline between the halves.
    EXPECT_NEAR(camera.width, microphone.width, 0.001);
    EXPECT_NEAR(microphone.y, camera.y + camera.height, 0.001);
    EXPECT_LT(camera.x + camera.width, layout.width / 2);
    EXPECT_GT(battery.x, layout.width / 2);
    ASSERT_EQ(group->dividers.size(), 1u);
    EXPECT_NEAR(group->dividers[0].x + 0.5, layout.width / 2, 0.001);

    Contents noSwitches;
    noSwitches.camera = noSwitches.microphone = false;
    const Group *only = find(groups::build(noSwitches), Kind::Privacy);
    ASSERT_TRUE(only);
    ASSERT_EQ(only->cells.size(), 1u);
    EXPECT_TRUE(only->dividers.empty());
    EXPECT_GT(only->cells[0].width, layout.width / 2);

    Contents noBattery;
    noBattery.battery = false;
    const Group *switches = find(groups::build(noBattery), Kind::Privacy);
    ASSERT_TRUE(switches);
    ASSERT_EQ(switches->cells.size(), 2u);
    EXPECT_TRUE(switches->dividers.empty());
    EXPECT_GT(switches->cells[0].width, layout.width / 2);
}

TEST(ControlCenterGroups, TheSoundRowHoldsItsSliderAndTheButtonOffItsEnd)
{
    const Layout layout = groups::build(Contents {});
    const Group *group = find(layout, Kind::Sound);
    ASSERT_TRUE(group);
    ASSERT_EQ(group->cells.size(), 2u);
    const RectF &track = group->cells[0];
    const RectF &output = group->cells[1];
    EXPECT_GT(track.width, 0);
    EXPECT_NEAR(output.width, groups::kOutputSize, 0.001);
    EXPECT_NEAR(output.height, groups::kOutputSize, 0.001);
    EXPECT_NEAR(output.x + output.width, layout.width, 0.001);
    EXPECT_GT(output.x, track.x + track.width * 0.5) << "the button crowds the slider";

    // The brightness row has no button to make room for, so its track is the
    // wider for it.
    const Group *brightness = find(layout, Kind::Brightness);
    ASSERT_TRUE(brightness);
    ASSERT_EQ(brightness->cells.size(), 1u);
    EXPECT_GT(brightness->cells[0].width, track.width);
}

TEST(ControlCenterGroups, ThePowerRowDividesItsButtons)
{
    Contents contents;
    contents.sessionActions = 4;
    const Layout layout = groups::build(contents);
    const Group *group = find(layout, Kind::Session);
    ASSERT_TRUE(group);
    ASSERT_EQ(group->cells.size(), 4u);
    EXPECT_EQ(group->dividers.size(), 3u);
    for (size_t i = 0; i + 1 < group->cells.size(); ++i) {
        EXPECT_NEAR(group->cells[i].width, group->cells[i + 1].width, 0.001);
        // The hairline is between the buttons, not through either of them, which
        // is what the row's own padding and gap are for.
        EXPECT_NEAR(group->dividers[i].x + 0.5, group->cells[i].x + group->cells[i].width
                        + groups::kSessionCellGap / 2,
                0.001);
    }
    EXPECT_GE(group->cells.front().x, 0);
    EXPECT_LE(group->cells.back().x + group->cells.back().width, layout.width + 0.001);

    contents.sessionActions = 1;
    const Group *one = find(groups::build(contents), Kind::Session);
    ASSERT_TRUE(one);
    ASSERT_EQ(one->cells.size(), 1u);
    EXPECT_TRUE(one->dividers.empty());
    EXPECT_NEAR(one->cells[0].width, groups::kWidth - 2 * groups::kSessionPadding, 0.001);
}

TEST(ControlCenterGroups, WhatIsNotThereTakesNoRoom)
{
    Contents onlyRadios;
    onlyRadios.media = onlyRadios.darkMode = onlyRadios.doNotDisturb = false;
    onlyRadios.camera = onlyRadios.microphone = onlyRadios.battery = false;
    onlyRadios.brightness = onlyRadios.sound = false;
    onlyRadios.nightShift = onlyRadios.screenshot = onlyRadios.record = onlyRadios.caffeine = false;
    onlyRadios.sessionActions = 0;
    const Layout layout = groups::build(onlyRadios);
    ASSERT_EQ(layout.groups.size(), 1u);
    EXPECT_EQ(layout.groups[0].kind, Kind::Connections);
    EXPECT_NEAR(layout.height, groups::kRowHeight, 0.001);
    // Two radios, side by side.
    ASSERT_EQ(layout.groups[0].cells.size(), 2u);

    // A third radio shares the row rather than adding one, so the body is no
    // taller for it than the whole panel otherwise is.
    Contents wired;
    wired.ethernet = true;
    const Layout three = groups::build(wired);
    const Layout full = groups::build(Contents {});
    ASSERT_EQ(three.groups.size(), 9u);
    ASSERT_EQ(three.group(Kind::Connections)->cells.size(), 3u);
    EXPECT_NEAR(three.height, full.height, 0.001);
    const RectF &first = three.group(Kind::Connections)->cells[0];
    const RectF &second = three.group(Kind::Connections)->cells[1];
    EXPECT_NEAR(first.width, second.width, 0.001);
    EXPECT_NEAR(first.width, (groups::kWidth - 2 * groups::kPillGap) / 3, 0.001);

    Contents nothing;
    nothing.wireless = nothing.bluetooth = nothing.ethernet = false;
    nothing.media = nothing.darkMode = nothing.doNotDisturb = false;
    nothing.camera = nothing.microphone = nothing.battery = false;
    nothing.brightness = nothing.sound = false;
    nothing.nightShift = nothing.screenshot = nothing.record = nothing.caffeine = false;
    nothing.sessionActions = 0;
    const Layout empty = groups::build(nothing);
    EXPECT_TRUE(empty.groups.empty());
    EXPECT_TRUE(empty.pieces.empty());
    EXPECT_NEAR(empty.height, 0, 0.001);
}

TEST(ControlCenterGroups, AShortScreenClosesTheGapsBeforeItShrinksAGroup)
{
    const Layout whole = groups::build(Contents {});
    const double some = whole.windowHeight() - 20;
    const Layout tight = groups::build(Contents {}, groups::kWidth, some);
    EXPECT_LE(tight.windowHeight(), some);
    // The groups are as tall as they were; the gaps gave way first.
    ASSERT_EQ(tight.groups.size(), whole.groups.size());
    for (size_t i = 0; i < tight.groups.size(); ++i) {
        EXPECT_NEAR(tight.groups[i].rect.height, whole.groups[i].rect.height, 0.001) << int(whole.groups[i].kind);
        EXPECT_LE(tight.groups[i].rect.y, whole.groups[i].rect.y + 0.001);
    }
    EXPECT_LT(tight.groups[1].rect.y - tight.groups[0].rect.bottom(), groups::kGap);
}

TEST(ControlCenterGroups, NoGroupIsPressedPastItsFloor)
{
    const Layout tiny = groups::build(Contents {}, groups::kWidth, 120);
    ASSERT_FALSE(tiny.groups.empty());
    const std::vector<double> floors {groups::kRowFloor,  groups::kMediaFloor, groups::kRowFloor,
                                      groups::kPrivacyFloor, groups::kSliderFloor, groups::kSliderFloor,
                                      groups::kRowFloor,  groups::kRowFloor,     groups::kSessionFloor};
    ASSERT_EQ(tiny.groups.size(), floors.size());
    for (size_t i = 0; i < tiny.groups.size(); ++i)
        EXPECT_GE(tiny.groups[i].rect.height, floors[i] - 0.001) << int(tiny.groups[i].kind);
    // The floors are the body's own limit: given less room than that it keeps
    // them rather than drawing controls no pointer could hit.
    EXPECT_NEAR(tiny.height, floors[0] + floors[1] + floors[2] + floors[3] + floors[4] + floors[5] + floors[6]
                    + floors[7] + floors[8] + 7 * groups::kGapFloor + groups::kSessionGapFloor, 0.001);
    // Part way down it stops where it was asked to.
    const Layout some = groups::build(Contents {}, groups::kWidth, tiny.windowHeight() + 60);
    EXPECT_LE(some.windowHeight(), tiny.windowHeight() + 60);
    EXPECT_GT(some.height, tiny.height);
}

TEST(ControlCenterGroups, EveryPieceIsPartOfTheBody)
{
    const Layout layout = groups::build(Contents {});
    ASSERT_FALSE(layout.pieces.empty());
    for (const Piece &piece : layout.pieces) {
        EXPECT_GT(piece.rect.width, 0);
        EXPECT_GT(piece.rect.height, 0);
        EXPECT_GT(piece.corner(), 0);
        // A piece may reach into a neck's share of the body, but no further.
        EXPECT_GE(piece.rect.x, -0.001);
        EXPECT_GE(piece.rect.y, -0.001);
        EXPECT_LE(piece.rect.x + piece.rect.width, layout.width + 0.001);
        EXPECT_LE(piece.rect.y + piece.rect.height, layout.height + 0.001);
        // A corner is never larger than the piece allows.
        EXPECT_LE(piece.corner(), std::min(piece.rect.width, piece.rect.height) / 2 + 0.001);
    }
    // The first and the last pieces are the ends of the body.
    double top = layout.height, bottom = 0;
    for (const Piece &piece : layout.pieces) {
        top = std::min(top, piece.rect.y);
        bottom = std::max(bottom, piece.rect.y + piece.rect.height);
    }
    EXPECT_NEAR(top, 0, 0.001);
    EXPECT_NEAR(bottom, layout.height, 0.001);
}

} // namespace
