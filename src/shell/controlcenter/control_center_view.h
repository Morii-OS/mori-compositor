// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_SHELL_CONTROLCENTER_CONTROL_CENTER_VIEW_H_
#define CUTEFISH_SHELL_CONTROLCENTER_CONTROL_CENTER_VIEW_H_

#include <array>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include "render/glass.h"
#include "shell/controlcenter/cards.h"
#include "shell/controlcenter/control_center_groups.h"
#include "shell/controlcenter/panel_style.h"
#include "shell/glass_presence.h"
#include "ui/path.h"
#include "ui/view.h"

namespace cutefish::ui {
class Animation;
} // namespace cutefish::ui

namespace cutefish::shell {

class CardItem;
class ControlCenterServices;
class DeviceUsersTile;
class IconButton;
class MediaTile;
class SessionTile;
class StatusPanelView;
class TileSlider;

// The Control Center's modules: tiles on its panel, or, where the look has
// them separate, each a piece of glass the window's backdrop draws
// (appendGlass()) with only its contents painted here.
class ControlCenterView : public ui::View
{
public:
    static constexpr double kWidth = 330;
    static constexpr double kGap = 10;
    // Separate modules fill a grid four cells wide, edge to edge.
    static constexpr double kSeparateWidth = 4 * panel::kModuleCell + 3 * panel::kModuleGap;

    explicit ControlCenterView(ControlCenterServices &services);
    ~ControlCenterView() override;

    void refresh();
    void retranslate();

    // The cards the user keeps in the Control Center. A card is shown when the
    // user keeps it and the system can answer for it; these are the user's half
    // of that, and they say nothing about the machine. All of them until someone
    // hands over what a shell.conf asked for.
    void setCardsShown(const std::array<bool, size_t(cards::kCount)> &shown);
    const std::array<bool, size_t(cards::kCount)> &cardsShown() const { return m_cards; }
    bool isCardShown(cards::Id card) const { return m_cards[size_t(card)]; }
    // The user kept none of them. Whether the machine could answer for any is
    // another question; a panel with nothing to offer is not opened.
    bool allCardsHidden() const;

    double windowHeight(double scale) const;
    bool isSeparate() const { return m_separate; }
    double width() const { return m_separate ? kSeparateWidth : kWidth; }
    // Each shown module's glass, in window coordinates, but `skip`'s.
    void appendGlass(std::vector<render::BackdropItem> &items, float opacity, const GlassPresence &presence,
                     const ui::View *skip = nullptr) const;
    double radiusOf(const ui::View *module) const;
    // A separate module's glass, fitted to its size.
    render::GlassParams glassOf(const ui::View *module) const;
    // The module whose detail page was asked for since the last call, if one
    // was.
    ui::View *takeDetailSource() { return std::exchange(m_detailSource, nullptr); }

    CardItem *wirelessCard() const { return m_wireless; }
    CardItem *ethernetCard() const { return m_ethernet; }
    CardItem *bluetoothCard() const { return m_bluetooth; }
    CardItem *darkModeCard() const { return m_darkMode; }
    CardItem *doNotDisturbCard() const { return m_doNotDisturb; }
    CardItem *cameraCard() const { return m_camera; }
    CardItem *microphoneCard() const { return m_microphone; }
    CardItem *batteryCard() const { return m_battery; }
    CardItem *nightShiftCard() const { return m_nightShift; }
    CardItem *screenshotCard() const { return m_screenshot; }
    CardItem *recordCard() const { return m_record; }
    CardItem *caffeineCard() const { return m_caffeine; }
    IconButton *outputButton() const { return m_output; }
    SessionTile *session() const { return m_session; }
    DeviceUsersTile *deviceUsers() const { return m_users; }
    MediaTile *media() const { return m_media; }
    TileSlider *brightnessSlider() const { return m_brightness; }
    TileSlider *soundSlider() const { return m_sound; }
    // Every module, in the order the panel draws them.
    std::vector<ui::View *> modules() const;

    // The grouped panel's body: its groups, the controls' places inside them,
    // and the pieces - groups, pills, necks - the glass is cut to. Built from
    // what the panel is showing, and kept for the window, which cuts its glass
    // to the same outline.
    const groups::Layout &body() const { return m_body; }
    // The body's outline, in the panel's own coordinates; empty where the look
    // has separate modules. The window cuts its glass to this, so the joins read
    // as one piece.
    const ui::Path &bodyShape() const { return m_bodyShape; }
    // How much room the screen gives the panel. Where it is short the body
    // closes its own gaps and shrinks its groups towards their floors rather
    // than hang past the display.
    void setAvailableHeight(double height);
    double availableHeight() const { return m_availableHeight; }

    // The body's reveal: 0 while the panel is nowhere, 1 when it is whole. The
    // groups do not arrive together - each is timed a little after the one above
    // it, and goes out the way it came - so the panel assembles itself from the
    // top down on the same clock as its glass. Whole leaves every module exactly
    // as it was before the panel was opened.
    void setReveal(double reveal);
    double revealProgress() const { return m_reveal; }
    // The groups, in the order they are drawn and the order they arrive in.
    const std::vector<std::vector<ui::View *>> &sections() const { return m_sections; }

    std::function<void()> onWirelessDetail;
    std::function<void()> onEthernetDetail;
    std::function<void()> onBluetoothDetail;
    std::function<void()> onSoundDetail;
    std::function<void()> onBatteryDetail;
    std::function<void()> onHeightChanged;

protected:
    void layout() override;
    void paint(ui::Painter &painter) override;

private:
    // The body's own width: the panel less the room it keeps at its sides.
    static constexpr double kBodyWidth = kWidth - 2 * groups::kInset;
    // Separate modules fill a grid four cells wide.
    static constexpr size_t kSeparateColumns = 4;

    void updateConnections();
    // What the panel is showing, in the words the body is made from.
    groups::Contents shownContents() const;
    // The grouped panel's own layout: every module at its place in the body.
    void layoutConnected();
    // The body's outline, from the pieces the last layout left it with.
    void updateBodyShape();
    // Every section's opacity, height and size at the reveal it is on.
    void applyReveal();
    // A row of pills: the cards, in order, at the group's cells in order.
    static void placePills(const groups::Group *group, const std::vector<CardItem *> &cards);
    // The profile a click on the battery's disc asks for, empty where there is nothing to
    // switch between.
    std::string nextPowerProfile() const;
    void cyclePowerProfile();
    double layoutHeight() const;
    double separateHeight() const;
    void layoutSeparate();
    std::vector<CardItem *> pills() const;
    // The toggles the panel has room for, in the order it draws them.
    std::vector<CardItem *> circles() const;
    // Every toggle, whether the system can answer for it or not.
    std::vector<CardItem *> allCircles() const;
    // How many rows of them a grid `columns` wide needs.
    static size_t circleRows(size_t shown, size_t columns);

    ControlCenterServices &m_services;
    DeviceUsersTile *m_users;
    CardItem *m_wireless;
    CardItem *m_bluetooth;
    CardItem *m_ethernet;
    CardItem *m_darkMode;
    CardItem *m_doNotDisturb;
    CardItem *m_camera;
    CardItem *m_microphone;
    CardItem *m_battery;
    CardItem *m_nightShift;
    CardItem *m_screenshot;
    CardItem *m_record;
    CardItem *m_caffeine;
    IconButton *m_output;
    SessionTile *m_session;
    MediaTile *m_media;
    TileSlider *m_brightness;
    TileSlider *m_sound;
    std::vector<CardItem *> m_connections;
    double m_connectionExtent = 0;
    // The grouped panel's body, as the last layout left it.
    groups::Layout m_body;
    // Its outline, and how much room the screen gave it.
    ui::Path m_bodyShape;
    double m_availableHeight = 0;
    // The body's groups in the order they are drawn, and how far the reveal has
    // gone. Whole at rest, because a panel that was never opened is not faded.
    std::vector<std::vector<ui::View *>> m_sections;
    double m_reveal = 1;
    std::unique_ptr<ui::Animation> m_resize;
    ui::View *m_detailSource = nullptr;
    bool m_darkModeShown = false;
    // What the user kept, every card until told otherwise.
    std::array<bool, size_t(cards::kCount)> m_cards = cards::allShown();
    // As the look had it when this was made.
    bool m_separate = false;
};

// The modules and their detail page, which slides in over them or, where the
// look has it so, grows out of its module.
class ControlCenterPager : public ui::View
{
public:
    static constexpr double kSlide = 90;
    // The share of the way a page has grown by which the other modules have
    // faded out, and those between which its own contents fade in.
    static constexpr double kFadeOut = 0.35;
    static constexpr double kContentFrom = 0.25;
    static constexpr double kContentTo = 0.85;

    explicit ControlCenterPager(std::unique_ptr<ControlCenterView> main);
    ~ControlCenterPager() override;

    ControlCenterView *mainPage() const { return m_main; }
    // Null unless shown or sliding away.
    StatusPanelView *detailPage() const { return m_detail; }
    bool isShowingDetail() const { return m_detail && m_target == 1; }
    bool isSliding() const;
    // 0 at the tiles, 1 at the detail page.
    double progress() const { return m_progress; }

    void showDetail(std::unique_ptr<StatusPanelView> page);
    void showMain();

    // Less motion: a page is put where it belongs rather than slid to it.
    void setReducedMotion(bool reduced) { m_reduced = reduced; }

    double windowWidth() const { return m_main->width(); }
    double windowHeight(double scale) const;

    bool growsFromModule() const { return m_sheet != nullptr; }
    // A growing page's place and corner, from its module's (0) to its own
    // (1).
    ui::RectF sheetRect() const;
    double sheetRadius() const;

    // While a page grows out of its module the window holds the modules and
    // the page at once, so it is not resized each frame.
    bool holdsMorphRoom() const;
    // The one panel's place in that room on its way from the modules' to the
    // page's.
    ui::RectF morphPanelRect() const;

    // The modules' glass and the page's, in window coordinates, where the
    // modules are separate; the one panel's while it holds a morph's room.
    std::vector<render::BackdropItem> glass(const GlassPresence &presence) const;
    // Where glass() stays through a morph, in window coordinates; empty at
    // rest.
    base::RectF glassRoom() const;

    std::function<void()> onSizeChanged;
    // What glass() gives changed with the layout.
    std::function<void()> onGlassChanged;

protected:
    void layout() override;
    void childrenLaidOut() override;

private:
    void slideTo(double target);
    void setProgress(double progress);
    void settle();
    void sizeChanged();
    void layoutGrowing();
    void appendGrowingGlass(std::vector<render::BackdropItem> &items, const GlassPresence &presence) const;
    void appendPanelGlass(std::vector<render::BackdropItem> &items, const GlassPresence &presence) const;
    ui::RectF sourceRect() const;
    double sourceRadius() const;
    double detailHeight() const;

    ControlCenterView *m_main;
    // Clips a page as it grows out of its module; null where pages slide.
    ui::View *m_sheet = nullptr;
    // The module the page grows out of; null for a page asked for by none,
    // which fades in at its own place.
    const ui::View *m_source = nullptr;
    StatusPanelView *m_detail = nullptr;
    std::unique_ptr<ui::Animation> m_tween;
    double m_progress = 0;
    double m_from = 0;
    double m_target = 0;
    bool m_reduced = false;
};

} // namespace cutefish::shell

#endif // CUTEFISH_SHELL_CONTROLCENTER_CONTROL_CENTER_VIEW_H_
