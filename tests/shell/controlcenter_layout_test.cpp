// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <gtest/gtest.h>

#include "fake_control_center_services.h"
#include "shell/controlcenter/control_center_groups.h"
#include "shell/controlcenter/control_center_view.h"
#include "shell/controlcenter/tiles.h"
#include "shell/shell_data.h"
#include "shell/shell_style.h"
#include "toolkit/toolkit_host.h"
#include "ui/embedded_window.h"
#include "ui/label.h"
#include "ui/theme.h"

using namespace cutefish;

TEST(ControlCenterLayout, ChangingOrClearingAnIconTintDamagesItOnlyOnce)
{
    toolkit::application();
    ui::EmbeddedWindow window;
    auto icon = std::make_unique<shell::SvgIcon>();
    auto *view = icon.get();
    window.setContentView(std::move(icon));
    window.setSize({24, 24});
    window.render();
    for (std::optional<ui::Color> tint : {std::optional(ui::Color::rgb(0x374045)),
                                          std::optional(ui::Color::rgb(0xFFFFFF)), std::optional<ui::Color>()}) {
        view->setTint(tint);
        EXPECT_TRUE(window.needsRender());
        window.render();
        view->setTint(tint);
        EXPECT_FALSE(window.needsRender());
    }
}

TEST(ControlCenterLayout, DefaultPanelFitsTheAvailableConnections)
{
    toolkit::application();
    shell::setShellDataDirectoryForTesting(CUTEFISH_SOURCE_DIR "/data/shell");
    // The connected body: this measures the rows and pills of one panel, and the
    // built-in look now draws separate modules, so the body is asked for by name.
    ShellStyle body;
    body.controlCenter.modules = ModulesStyle::Grouped;
    shell::setShellStyle(body);
    using Ethernet = shell::NetworkDevices::Ethernet;
    enum Card { Wifi, Wired, Bluetooth, None };
    struct Case {
        bool wifi;
        bool bluetooth;
        bool carrier;
        Card first;
        Card second;
    };
    const Case cases[] = {
        {true, true, true, Wifi, Bluetooth},
        {true, true, false, Wifi, Bluetooth},
        {true, false, true, Wifi, Wired},
        {true, false, false, Wifi, None},
        {false, true, true, Wired, Bluetooth},
        {false, true, false, Bluetooth, None},
        {false, false, true, Wired, None},
        {false, false, false, None, None},
    };

    for (const Case &row : cases) {
        SCOPED_TRACE(testing::Message() << row.wifi << row.bluetooth << row.carrier);
        test::FakeServices services;
        services.hardware = false;
        services.wifiAdapter = row.wifi;
        services.bluetoothAdapter = row.bluetooth;
        services.ethernet = row.carrier ? Ethernet::Connecting : Ethernet::NoCarrier;
        services.wireless = false;
        services.bluetooth = false;
        ui::EmbeddedWindow window;
        window.setScale(1.75);
        auto content = std::make_unique<shell::ControlCenterView>(services);
        auto *view = content.get();
        window.setContentView(std::move(content));
        window.setSize({view->width(), view->windowHeight(1.75)});
        window.render();

        shell::CardItem *cards[] = {view->wirelessCard(), view->ethernetCard(), view->bluetoothCard()};
        for (int i = 0; i < None; ++i) {
            const auto *card = cards[i];
            const bool shown = row.first == i || row.second == i;
            EXPECT_EQ(shown, card->isVisible());
            if (!shown)
                continue;
            EXPECT_DOUBLE_EQ(shell::groups::kRowHeight, card->geometry().height);
            const auto plate = card->plateRect();
            EXPECT_DOUBLE_EQ(card->geometry().height / 2, plate.y + plate.height / 2);
            const auto chevron = card->chevron()->geometry();
            EXPECT_DOUBLE_EQ(card->geometry().height / 2, chevron.y + chevron.height / 2);
            EXPECT_FALSE(card->isChecked());
        }

        // The body, at the width the panel gives it.
        const double inset = shell::groups::kInset;
        const double body = shell::groups::kWidth - 2 * inset;
        // Two controls sharing a group are pills with a neck between them; the
        // privacy group is one group of cells instead, the charge beside the
        // two switches.
        const double pill = (body - shell::groups::kPillGap) / 2;
        const double cell = (shell::groups::kPrivacyHeight - 2 * shell::groups::kGroupInset) / 2;
        for (const auto *toggle : {view->darkModeCard(), view->doNotDisturbCard()}) {
            EXPECT_DOUBLE_EQ(shell::groups::kRowHeight, toggle->geometry().height);
            EXPECT_DOUBLE_EQ(pill, toggle->geometry().width);
        }
        for (const auto *toggle : {view->cameraCard(), view->microphoneCard()}) {
            EXPECT_DOUBLE_EQ(cell, toggle->geometry().height);
            EXPECT_DOUBLE_EQ(body / 2 - 2 * shell::groups::kGroupInset, toggle->geometry().width);
        }

        auto *media = view->media();
        const bool stacked = row.second != None;
        if (stacked) {
            EXPECT_EQ(ui::RectF(inset, inset, pill, shell::groups::kRowHeight), cards[row.first]->geometry());
            EXPECT_EQ(ui::RectF(inset + pill + shell::groups::kPillGap, inset, pill, shell::groups::kRowHeight),
                      cards[row.second]->geometry());
        } else if (row.first != None) {
            EXPECT_EQ(ui::RectF(inset, inset, body, shell::groups::kRowHeight), cards[row.first]->geometry());
        }
        // One group per row, each standing kGap below the last.
        const double mediaY = inset + (row.first == None ? 0 : shell::groups::kRowHeight + shell::groups::kGap);
        EXPECT_EQ(ui::RectF(inset, mediaY, body, shell::groups::kMediaHeight), media->geometry());
        EXPECT_DOUBLE_EQ(media->geometry().bottom() + shell::groups::kGap, view->darkModeCard()->geometry().y);
        EXPECT_DOUBLE_EQ(media->geometry().x, view->darkModeCard()->geometry().x);
        EXPECT_DOUBLE_EQ(view->darkModeCard()->geometry().right() + shell::groups::kPillGap,
                         view->doNotDisturbCard()->geometry().x);
        EXPECT_DOUBLE_EQ(inset + shell::groups::kGroupInset, view->cameraCard()->geometry().x);
        EXPECT_DOUBLE_EQ(view->cameraCard()->geometry().x, view->microphoneCard()->geometry().x);
        EXPECT_DOUBLE_EQ(view->cameraCard()->geometry().bottom(), view->microphoneCard()->geometry().y);

        services.adjustable = services.sink = false;
        view->refresh();
        window.setSize({view->width(), view->windowHeight(1.75)});
        window.render();
        // The panel ends a gap below the last module it has room for, whichever
        // module that is: the session row when the session answers for itself,
        // otherwise whatever the services still support. The same room the body
        // keeps at its sides is the room above the first group and below the
        // last, which is what the window's own height is made of.
        const ui::View *bottom = nullptr;
        const ui::View *top = nullptr;
        for (const ui::View *module : view->modules()) {
            if (!module->isVisible())
                continue;
            if (!bottom || module->geometry().bottom() > bottom->geometry().bottom())
                bottom = module;
            if (!top || module->geometry().y < top->geometry().y)
                top = module;
        }
        ASSERT_NE(nullptr, bottom);
        ASSERT_NE(nullptr, top);
        for (double scale : {1.25, 1.75}) {
            EXPECT_DOUBLE_EQ(inset, view->windowHeight(scale) - bottom->geometry().bottom());
            EXPECT_DOUBLE_EQ(inset, top->geometry().y);
        }

        // The media row is a row whatever the group holds: the cover at one
        // end, the words beside it, the controls at the other, all on the
        // group's own middle line.
        const ui::Theme &theme = ui::Theme::current();
        EXPECT_FALSE(media->playButton()->isEnabled());
        const auto idleCover = media->cover()->geometry();
        EXPECT_DOUBLE_EQ(theme.largeSpacing, idleCover.x);
        EXPECT_DOUBLE_EQ(theme.largeSpacing, idleCover.y);
        EXPECT_DOUBLE_EQ(media->geometry().height - 2 * theme.largeSpacing, idleCover.width);
        EXPECT_DOUBLE_EQ(idleCover.width, idleCover.height);
        {
            const auto title = media->titleLabel()->geometry();
            EXPECT_DOUBLE_EQ(idleCover.right() + theme.largeSpacing, title.x);
            EXPECT_NEAR(idleCover.y + idleCover.height / 2, title.y + title.height / 2, 0.5);
            EXPECT_LE(title.x + title.width, media->previousButton()->geometry().x);
        }

        auto &state = services.mediaState;
        state.hasPlayer = state.playing = state.canControl = state.canPause = true;
        state.title = std::string(200, 'T');
        state.artist = std::string(200, 'A');
        state.artUrl = "/missing/cover.png";
        view->refresh();
        window.render();
        EXPECT_TRUE(media->playButton()->isEnabled());
        const auto cover = media->cover()->geometry();
        const auto title = media->titleLabel()->geometry();
        const auto artist = media->artistLabel()->geometry();
        const auto previous = media->previousButton()->geometry();
        const auto play = media->playButton()->geometry();
        const auto next = media->nextButton()->geometry();
        // The cover is the same square with a player or without one, and the
        // words are the same two lines whichever of them is there.
        EXPECT_GT(cover.width, 0);
        EXPECT_DOUBLE_EQ(idleCover.width, cover.width);
        EXPECT_DOUBLE_EQ(title.x, artist.x);
        EXPECT_DOUBLE_EQ(title.x, cover.right() + theme.largeSpacing);
        EXPECT_DOUBLE_EQ(artist.y, title.y + title.height);
        EXPECT_NEAR(cover.y + cover.height / 2, title.y + (title.height + artist.height) / 2, 0.5);
        EXPECT_LE(title.x + title.width, previous.x);
        // The three controls, one pitch apart and on the row's middle line.
        EXPECT_DOUBLE_EQ(play.x - previous.x, next.x - play.x);
        EXPECT_DOUBLE_EQ(previous.width, play.width);
        EXPECT_DOUBLE_EQ(theme.smallSpacing, play.x - previous.x - previous.width);
        EXPECT_DOUBLE_EQ(cover.y + cover.height / 2, play.y + play.height / 2);
        EXPECT_LE(previous.x + previous.width, play.x);
        EXPECT_LE(play.x + play.width, next.x);
        EXPECT_LE(next.x + next.width, media->geometry().width);
        for (const auto &button : {previous, play, next}) {
            EXPECT_GE(button.y, cover.y);
            EXPECT_LE(button.y + button.height, cover.bottom());
        }
    }
}
