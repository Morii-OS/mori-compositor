// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_SHELL_MENUBAR_MENU_BAR_METRICS_H_
#define CUTEFISH_SHELL_MENUBAR_MENU_BAR_METRICS_H_

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace cutefish::shell {

// Every number the menu bar draws with, in one place.
//
// The bar is a row of cells rather than a row of widgets: a mark sits in the
// middle of a cell, cells abut one another, and the first and last cells give
// the bar its edge margin. That is why the numbers below are stated as one
// system - an ink size, a gap, and a margin - and everything the shell draws
// is derived from them instead of being written again at the call site.
//
// The reference for these proportions is the bar Mori 1.2.0 shipped, which is
// the measured reference available here: there is no Figma file, no design
// sheet with numbers, and nothing in the repositories that states a menu-bar
// measurement beyond the identity sheet's 16 px mark (see
// mori-boot-theme/docs/IDENTITY.md, row 7). Where 1.2.0 was self-consistent the
// number is kept exactly as it was, so upgrading changes no pixel; where two
// call sites disagreed the majority of them wins and the difference is written
// down next to the number. Assumptions are marked as such.
struct MenuBarMetrics {
    // --- The band ---

    // The bar's height in logical pixels. It is also the exclusive zone the
    // window manager reserves, the height every status-item client is
    // configured to draw, and the shortest thing a bar surface can be given;
    // 1.2.0 shipped 32 with the ink at 16, so the mark takes half the band and
    // the plate 24/32 = 3/4 of it. The share is the proportion to keep if this
    // number ever moves, which is why the plate is derived below rather than
    // written as a second literal.
    static constexpr int kHeight = 32;

    // The band's height is a setting of its own, MenuBar/Height in shell.conf, and the
    // shipped 32 is its default. The range is what a band can actually be: below the
    // floor a plate could not hold the mark it lights (a 24 px band leaves a 16 px plate,
    // which is the mark itself, and that is as tight as the bar gets before it starts
    // cutting ink), and above the ceiling the bar is taking ground off the desktop for
    // nothing. Geometry only - the marks inside it stay 16 px and stay centred, which is
    // why every height here keeps plateHeight() and the ink centred rather than scaling
    // anything.
    static constexpr int kMinHeight = 24;
    static constexpr int kMaxHeight = 48;
    static constexpr int kDefaultHeight = kHeight;

    // A height outside the slider's range is pulled into it, like a corner radius: a bar
    // that refuses to draw is worse than a bar that draws the nearest thing it was asked
    // for, and shell.conf is a file other programs write.
    static int clampHeight(int height)
    {
        return std::clamp(height, kMinHeight, kMaxHeight);
    }

    // --- The ink ---

    // Menu-bar marks are 16 px wide and tall, the size the identity sheet
    // prescribes for the Mori Bloom and the size every symbolic asset under
    // data/shell/menubar is drawn at.
    static constexpr double kIconSize = 16;
    // The bar's text runs a point above the theme's body size, which is what
    // 1.2.0 shipped. Assumption: it stays a point above because the bar draws
    // its ink over a wallpaper through a translucent fill, and the shipped
    // sizes are the only legibility measurement Mori has for that.
    static constexpr double kFontPointSize = 10;
    // ui::Label takes device pixels, so point sizes are converted by 4/3 - the
    // same conversion ui::Theme::fontSize() uses, named here once.
    static constexpr double kPointsToPixels = 4.0 / 3.0;
    // Weights are the bar's whole hierarchy: the running application's name is
    // set in bold, its menus and everything on the right-hand side are regular.
    static constexpr int kRegularWeight = 400;
    // The bold weight of the application's name. Two numbers, because a heavy
    // stem laid on a dark ground with white ink spreads less than it does on a
    // light ground with black ink, and 1.2.0 already compensated by a step.
    static constexpr int kApplicationWeightOnDarkGround = 600;
    static constexpr int kApplicationWeightOnLightGround = 500;

    // --- The gaps ---

    // Clear space between the bar's edge and the first ink, and between the
    // last ink and the other edge.
    static constexpr double kEdgeMargin = 12;
    // Clear space a cell keeps on each side of its ink. Two neighbouring cells
    // therefore put 2 * kItemGap of ground between two marks.
    static constexpr double kItemGap = 12;
    // The gap above is a setting of its own, MenuBar/IconGap in shell.conf, and the
    // shipped 12 is its default. It is the bar's own rhythm: the space one cell keeps
    // beside its ink, so two marks end up twice it apart, on both sides of the bar and
    // from one end to the other. The floor is not 0 because a cell's plate overhangs its
    // ink by kHighlightGap on each side; below 6 the plate would be narrower than the
    // mark it is meant to light. The ceiling is where two marks are further apart than
    // the bar is tall.
    static constexpr int kMinIconGap = 6;
    static constexpr int kMaxIconGap = 24;
    static constexpr int kDefaultIconGap = 12;

    static int clampIconGap(int gap)
    {
        return std::clamp(gap, kMinIconGap, kMaxIconGap);
    }

    // The share of a cell's gap that lies *inside* the plate, between the parts of one
    // item. Half the gap is what made the shipped numbers read as one rhythm -
    // kSmallSpacing is kItemGap / 2 - so a cell of ink plus two gaps always comes to the
    // width the shipped bar drew, and a gap moved in Settings moves the marks and nothing
    // else: not the ink, not the plate's overhang, not the text size.
    static constexpr double cellSpacing(double gap)
    {
        return gap / 2.0;
    }

    // The room a plate takes past its ink: half of it is the cell's own, half
    // belongs to the neighbour, so plates of neighbouring items abut instead of
    // overlapping.
    static constexpr double kHighlightGap = 6;
    // Inside a cell, the space between the parts of one item - an icon and its
    // percentage, an icon and the dot that says a device is in use.
    static constexpr double kSmallSpacing = 6;
    // How far a menu hangs below the bar. The same 6 the items keep apart, so
    // the vertical rhythm of the bar continues into what it opens.
    static constexpr double kMenuGap = 6;

    // --- The cells ---

    // A cell holding a single 16 px mark: the mark, the room each side of it,
    // and the space that separates it from what shares the cell. This is the
    // width the status items, the tray items and the Stop buttons all take.
    // `gap` is the bar's own IconGap; the default is the shipped 12, which every
    // width below comes to at that gap, so an untouched bar measures exactly as
    // it did before the setting existed.
    static constexpr double markCellWidth(double gap = kItemGap)
    {
        return gap + kIconSize + 2 * cellSpacing(gap);
    }
    // A cell holding a mark and whatever hangs off it - the battery's
    // percentage, the control centre's in-use dot. `content` is the width of
    // the row inside the cell.
    static constexpr double statusCellWidth(double content, double gap = kItemGap)
    {
        return gap + content + 2 * cellSpacing(gap);
    }
    // A text cell: the label with a cell's worth of ground each side of it.
    static constexpr double textCellWidth(double textWidth, double gap = kItemGap)
    {
        return gap + textWidth + 2 * cellSpacing(gap);
    }
    // An end cell is not a cell in the middle of the row: its outer inset is the
    // edge margin less the plate's own overhang, so a lit end item's plate stops
    // short of the window's edge instead of running into it. The plate begins at
    // the inset and the ink nine further in, which puts an end item's ink 18 px
    // from the edge - the margin, and half a plate again. These are the insets of
    // the clock at the bar's right; the Bloom at its left is not an end cell and
    // keeps the bar's ordinary cell instead, so its ink is one edge margin in.
    static constexpr double leadingInset(double gap = kItemGap)
    {
        return kEdgeMargin - (gap - kHighlightGap) / 2;
    }
    static constexpr double trailingInset() { return kHighlightGap / 2; }
    // The clock's cell: the label, the space to its panel, and the bar's edge.
    static constexpr double clockCellWidth(double textWidth, double gap = kItemGap)
    {
        return gap / 2 + textWidth + 2 * cellSpacing(gap) + kEdgeMargin;
    }
    // The one ink width that is an item's own shape rather than the bar's: a
    // battery shell is drawn wider than it is tall, and 1.2.0 gave it 6 more
    // logical pixels than a symbolic mark.
    static constexpr double kBatteryIconExtra = 6;
    static constexpr double batteryIconWidth() { return kIconSize + kBatteryIconExtra; }
    // The dot that says a camera or microphone is in use. Six logical pixels,
    // but see indicatorSize(): it is adjusted so it and a 16 px mark end on
    // device pixels of the same parity.
    static constexpr double kIndicatorNominalSize = 6;

    // --- The Mori Bloom ---

    // The identity sheet's row 7: the Bloom in the menu bar, 16 px, with no text
    // beside it. It is the bar's leading control - the cell that opens the session
    // menu, which is where an account's commands have lived since 1.2 shipped them
    // behind the avatar there. The avatar is gone and the Bloom is in its place, so
    // the bar's leading edge both says whose desktop this is and answers a click.
    static constexpr double kBrandIconSize = kIconSize;
    // The Bloom takes the cell any other single mark in the bar takes. Two things
    // follow from that and both matter: the bar's rhythm runs on from the edge with
    // no special case, and because the cell is square about its ink the mark sits
    // exactly one edge margin from the window's edge - (40 - 16) / 2 = 12 - which is
    // where the identity sheet puts it. Equal insets also centre the plate in the
    // cell, so a lit Bloom is inset from the window edge by the plate's own margin
    // rather than hanging off it.
    static constexpr double brandCellWidth(double gap = kItemGap) { return markCellWidth(gap); }

    // --- The corner radius ---

    // Settings ▸ Menu offers one number for the bar's own corners, the plates its
    // items light, and the menus and panels that hang from it. The slider runs
    // this wide: below the minimum a corner is square, which is a look some
    // people want; above the maximum a 32 px band and a 24 px plate are rounder
    // than they can be, so the extra is a number that does nothing.
    static constexpr int kMinCornerRadius = 0;
    static constexpr int kMaxCornerRadius = 20;

    // What a setting outside the slider's range is pulled to. A number read from
    // shell.conf is clamped rather than dropped: another program may have written
    // the file, and a bar that refuses to draw is worse than a bar that draws the
    // nearest thing it was asked for. Whole logical pixels, because a corner that
    // lands between device pixels is soft in a way no one chose.
    static int clampCornerRadius(int radius)
    {
        return std::clamp(radius, kMinCornerRadius, kMaxCornerRadius);
    }
    // A surface cannot be rounder than half its narrower side: past that the
    // corners meet and the drawn shape stops following the number. Both the fill
    // and the blur are asked for this, so a plate and its blurred lens agree. The
    // setting's own range is applied first, so a number from another program fits
    // the surface it lands on rather than swallowing it whole.
    static double fittedRadius(double radius, double shorterSide)
    {
        return std::min(double(clampCornerRadius(int(std::lround(radius)))), std::max(0.0, shorterSide) / 2.0);
    }

    // --- The plate ---

    // A lit item's plate. It is centred in the item's cell horizontally, so the
    // inset is the cell's own - trailingInset(), the half-plate a cell keeps at
    // each of its edges; vertically it is inset from the band by
    // kPlateInsetY on both sides, which is what made the shipped plate 24 tall
    // in a 32 band and keeps it centred if the band ever changes.
    static constexpr double kPlateInsetY = 4;
    static constexpr double plateHeight(double bandHeight = kHeight)
    {
        return std::max(0.0, bandHeight - 2 * kPlateInsetY);
    }
    // The plate's corner is the theme's small radius, like every other Mori
    // surface; 1.2.0 used it on a 24 px tall plate, which is a rounded
    // rectangle rather than a capsule, and the blur follows it.
    //
    // Strengths, as alpha over the bar. The shipped bar had one: white 51 on a
    // dark ground, black 26 on a light one, for an item that was on. Hover is
    // the same ink at kHoverShare of that alpha, so a pointer can light an item
    // without pretending it is open; pressed is the full strength, since a press
    // is the moment before the item is on. Assumption: the share is 0.6 because
    // that is the ratio between the two strengths the shipped bar already used
    // for its other translucent ink (the black text at 217/255 of the ground,
    // the raised text shadow at 36/255) - there is no measured hover colour in
    // any Mori reference, and inventing a third ink would be worse than reusing
    // one.
    static constexpr double kPlateAlphaOnDarkGround = 51;
    static constexpr double kPlateAlphaOnLightGround = 26;
    static constexpr double kHoverShare = 0.6;
    static int plateAlpha(bool darkGround)
    {
        return int(std::lround((darkGround ? kPlateAlphaOnDarkGround : kPlateAlphaOnLightGround)));
    }
    static int hoverAlpha(bool darkGround)
    {
        return int(std::lround(plateAlpha(darkGround) * kHoverShare));
    }

    // --- The ground ---

    // How much of the wallpaper's mean colour the bar keeps when its background
    // is shown. 0.6 as shipped, when the band was a flat veil and nothing else
    // stood between the ink and the wallpaper; see kGlassVeilAlpha.
    static constexpr double kFillAlpha = 0.6;
    // Whether a bar that was never configured shows its band at all. 1.2 and 1.3
    // left this off by default and drew only the plates over the bare wallpaper.
    // 1.4's bar is a strip of glass, so an unset value now says on: the toggle is
    // still honoured when someone wrote it, and a shell.conf that says off keeps
    // the row of plates it always had - a lens per lit plate instead of a band,
    // which is the same material at a different size.
    static constexpr bool kDefaultBackgroundShown = true;
    // What the band's own veil is when the band is glass. The shipped 0.6 was the
    // band's only opacifier; a lens already darkens what it bends and the tint
    // below is the band's colour, so a veil at 0.6 over both would leave the
    // wallpaper nothing to show through. The number is the difference between the
    // two alphas the shipped bar itself used for its translucent ink - the plate at
    // 51/255 over a dark ground and the text shadow at 36/255 - kept as a share of
    // the veil it replaces: 0.6 * (36 / 51) rounds here. It is still enough for
    // BarBackdrop::prefersWhite() to judge the ink against a colour the band owns
    // rather than against raw wallpaper, which is what that veil was for.
    static constexpr double kGlassVeilAlpha = 0.42;

    // --- The liquid glass ---

    // The band and the plates are one material at two sizes. There is no design
    // sheet for Mori, so every number below is taken from a material the shell
    // already ships rather than invented, and named here so the bar's two surfaces
    // and anything reading them agree:
    //
    //   the frost   - popupGlass(), what every menu and panel hanging off this bar
    //                 is already drawn with (shell_data.cpp). A bar frosted
    //                 differently from its own menus reads as two objects.
    //   the lens    - fishuiGlass(), the shell's built-in surface profile.
    //   the tint    - the dock's own default material (dock_window.cpp), because
    //                 the bar and the dock are the two strips of glass over the
    //                 same wallpaper and must read as one system.
    //
    // The frost.
    static constexpr double kGlassBlurSigma = 6;
    static constexpr double kGlassDisplacement = 20;
    static constexpr double kGlassChroma = 0.03;
    static constexpr double kGlassSaturation = 1.2;
    // The lens, as the shell builds it: an ellipse of superellipse exponent 2.5,
    // 14 wide and 16 deep, bending with index 1.7. A bevel past half the shorter
    // side of the surface stops meaning anything, so a 32 px band keeps 14 and the
    // 24 px plate is cut to 12; both stay under the renderer's own limit of four
    // times local compression, past which the lip smears into a second outline.
    static constexpr double kGlassBevel = 14;
    static constexpr double kGlassDepth = 16;
    // A hairline along the glass's edge - half the strength the dock asks for,
    // because the band is 32 px tall and a full rim on a strip that short reads as
    // an outline rather than as an edge that catches light.
    static constexpr double kGlassRim = 0.5;
    // The tint, premultiplied, as the dock's material lands at its default glass
    // tint: dark ground 0.110 grey at 0.29, light ground the dock's 0.150 over
    // 0.25 = 0.60 grey at 0.25.
    static constexpr double kDarkTintValue = 0.110;
    static constexpr double kDarkTintAlpha = 0.29;
    static constexpr double kLightTintValue = 0.60;
    static constexpr double kLightTintAlpha = 0.25;
    // How far past its lens the glass samples, so a band whose top edge is the
    // screen's own edge bends what lies beside it rather than what lies above it -
    // there is nothing above it. The dock extends its blur by the same reasoning.
    static double glassSampleReach(double bevel)
    {
        return std::max(0.0, bevel) + 2.0;
    }
    // A surface cannot bend past half of itself; both the fill and the lens are
    // asked for this so a band and the plate inside it agree with each other.
    static double fittedBevel(double bevel, double shorterSide)
    {
        return std::min(bevel, std::max(0.0, shorterSide) / 2.0);
    }

    // The grounds the bar falls back on, named rather than repeated: the two
    // opaque ones for when the compositor cannot blur what is behind the bar,
    // and the two theme ones for when there is nothing behind it at all. The
    // opaque light ground is lighter than the theme's because it carries black
    // ink with no wallpaper to soften it.
    static constexpr uint32_t kOpaqueDarkGround = 0x202020;
    static constexpr uint32_t kOpaqueLightGround = 0xDADADA;
    static constexpr uint32_t kThemeDarkGround = 0x1E1E1E;
    static constexpr uint32_t kThemeLightGround = 0xF6F6F6;
    // The ink itself: white over the dark grounds, and black at 217/255 over the
    // light ones - the same 85 % the theme's text colour uses - for marks and
    // status text. Menu titles take plain black, because they sit over the
    // bar's own ground rather than over a wallpaper.
    static constexpr uint32_t kInkWhite = 0xFFFFFF;
    static constexpr uint8_t kInkOnLightGroundAlpha = 217;
    static constexpr uint32_t kMenuInkOnLightGround = 0x000000;
    // The bar's fill is what the ink is judged against; these decide when white
    // ink is the readable one. See BarBackdrop::prefersWhite().

    // --- Shadows ---

    // White ink is thrown onto the wallpaper by a soft shadow, which is the
    // bar's only depth cue when there is no opaque ground under it. One blur
    // radius, one scale, and one opacity each for marks and text - the shipped
    // numbers, named.
    static constexpr double kShadowBlur = 6;
    static constexpr double kShadowScale = 0.5;
    static constexpr double kIconShadowOpacity = 0.25;
    static constexpr double kTextShadowOpacity = 0.30;
    static constexpr uint8_t kTextShadowAlpha = 36;
    // A shadow is drawn in a box larger than what casts it, and the box grows
    // by this much on every side.
    static constexpr double kShadowBoxGrow = 16;

    // --- Device pixels ---

    // The bar keeps its ink on whole device pixels, so a mark's box and a
    // plate's edges are asked for in the scale the window is drawn at. A value
    // is placed on a whole pixel when round(value * scale) is the same logical
    // distance away, which is what these answer.
    static bool isWholeDevicePixel(double logical, double scale)
    {
        return std::fabs(logical * scale - std::round(logical * scale)) < 1e-9;
    }
    // The two 16 px marks that share a cell and the dot beside them must end on
    // device pixels of the same parity, or the row of them jitters at half
    // scales. Returns the size of the in-use dot at a scale, which is the
    // shipped adjustment.
    static double indicatorSize(double scale)
    {
        double pixels = std::round(kIndicatorNominalSize * scale);
        if (std::fmod(std::round(kIconSize * scale) - pixels, 2.0) != 0)
            pixels += 1;
        return pixels / scale;
    }
    // The width of a plate whose cell is `cellWidth` and whose ink is
    // `glyphWidth` wide: the cell minus the insets the item was given, with the
    // last pixel dropped when that would leave the plate and its ink ending on
    // device pixels of different parity. The insets differ at the bar's two ends,
    // where a cell holds its ink an edge margin from the window edge.
    static double plateWidth(double cellWidth, double leading, double trailing, double glyphWidth,
                             double scale)
    {
        double pixels = std::round((cellWidth - leading - trailing) * scale);
        if (glyphWidth > 0 && std::fmod(pixels - std::round(glyphWidth * scale), 2.0) != 0)
            pixels -= 1;
        return pixels / scale;
    }
};

} // namespace cutefish::shell

#endif // CUTEFISH_SHELL_MENUBAR_MENU_BAR_METRICS_H_
