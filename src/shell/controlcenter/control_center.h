// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_SHELL_CONTROLCENTER_CONTROL_CENTER_H_
#define CUTEFISH_SHELL_CONTROLCENTER_CONTROL_CENTER_H_

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/geometry.h"
#include "base/signal.h"
#include "core/look.h"
#include "render/glass.h"
#include "shell/controlcenter/cards.h"
#include "shell/controlcenter/control_center_services.h"
#include "shell/shell.h"
#include "shell/menubar/menu_bar_panels.h"
#include "ui/geometry.h"

namespace cutefish::base::dbus {
class Object;
} // namespace cutefish::base::dbus

namespace cutefish::ui {
class Window;
} // namespace cutefish::ui

namespace cutefish::shell {

class ControlCenterPager;
class ControlCenterView;
class GlassPresenceAnimator;
class NotificationSettings;
class PowerActions;
class PowerDialog;
class ScreenCapture;
enum class ShellComponent;
class ShellWindow;
class MenuBar;
class StatusPanelView;

class ControlCenter : public Component, public MenuBarPanels, public MenuBarIndicators
{
public:
    // `powerActions` may be null (no power dialog). `settingsPath` empty is the
    // session's own shell.conf, which remembers the cards the person kept.
    ControlCenter(Shell *shell, std::unique_ptr<ControlCenterServices> services, PowerActions *powerActions,
                  std::string settingsPath = {});
    ~ControlCenter() override;

    // `capture` may be null, which leaves the panel with no capture controls.
    static std::unique_ptr<ControlCenter> create(Shell *shell, MenuBar &menuBar,
                                                 NotificationSettings *notifications,
                                                 ScreenCapture *capture = nullptr,
                                                 std::string settingsPath = {});

    // `org.cutefish.ControlCenter`, which is how Settings turns a card on or off
    // in the running desktop.
    bool registerService();

    // Turns one card in or out, by the name cards::kInfo gives it - anything
    // else is nobody's card and changes nothing. The panel remembers it in
    // shell.conf the way the menu bar remembers its own cells.
    void setCardShown(std::string_view name, bool shown);
    bool isCardShown(cards::Id card) const { return m_cards[size_t(card)]; }

    bool hasPanel(Panel panel) const override;
    void openPanel(Panel panel, ShellWindow *bar, const base::Rect &anchor) override;
    void closePanels() override;
    bool isOpen(Panel panel) const override;

    Audio audio() const override;
    Network network() const override;
    Bluetooth bluetooth() const override;

    // Call deviceUsersChanged() when the source's applications change.
    void setDeviceUsersSource(std::function<std::vector<DeviceUser>()> source);
    void deviceUsersChanged();

    base::Signal<const std::string &, const std::string &> vpnFailed;

    // Null while closed.
    ControlCenterView *controlCenterView() const;
    ControlCenterPager *controlCenterPager() const;
    StatusPanelView *statusPanel(Panel panel) const;
    ui::Window *popup(Panel panel) const;
    ShellWindow *popupWindow(Panel panel) const;

    // Global logical coordinates.
    base::Rect panelGeometry(Panel panel, ShellWindow *bar, const base::Rect &anchor) const;

private:
    class PopupRoot;

    struct Open {
        std::unique_ptr<ui::Window> window;
        PopupRoot *root = nullptr;
        ControlCenterView *controlCenter = nullptr;
        ControlCenterPager *pager = nullptr;
        StatusPanelView *panel = nullptr;
        ShellWindow *bar = nullptr;
        base::Rect anchor;
        base::Rect geometry;
        bool dark = false;
        // The Control Center's glass coming and going, where the look gives
        // it a presence.
        std::unique_ptr<GlassPresenceAnimator> presence;
        // The separate modules' glass as the window has it.
        std::vector<render::BackdropItem> glassItems;
        render::GlassParams glass;
        // Where those stay while a page grows out of its module.
        base::RectF glassRoom;
        // Held sliders' knobs, lifted into lenses over the window's content.
        std::vector<render::BackdropItem> knobItems;
    };

    static size_t index(Panel panel);
    void close(Panel panel);
    void refresh();
    void retranslate();
    void updateWindow(Panel panel);
    ShellWindow *shellWindow(const Open &open) const;
    static int glassHeight(const Open &open);
    void applyGlass(Open &open, ShellComponent component);
    // Each module's glass and the frost around them, where the look has the
    // modules separate.
    void applyModulesGlass(Open &open);
    // The lenses over a panel's held slider knobs, where the look lifts them.
    void applyKnobGlass(Open &open);
    // The Control Center's modules or page on the screen, and the room its
    // window has around them for the frost to fade out in.
    base::Rect controlCenterFrame(ShellWindow *bar, const base::Rect &anchor) const;
    // Where a Control Center of `size` hangs from the bar's item.
    base::Rect frameOf(ShellWindow *bar, const base::Rect &anchor, const ui::SizeF &size) const;
    // How far down the screen a Control Center hanging from `bar` may reach. Its
    // body is told, so a short screen closes the panel's gaps rather than having
    // it hang past the display.
    double controlCenterRoom(ShellWindow *bar) const;
    ui::Margins frostMargins(ShellWindow *bar, const base::Rect &frame) const;
    // The Control Center's glass and content as its presence has them.
    void applyPresence(Open &open);
    // The look's Control Center presence, and none where the person asked for less
    // motion. Every animation the panel runs hangs off this.
    std::optional<PresenceStyle> presenceStyle() const;
    std::unique_ptr<GlassPresenceAnimator> makePresence();
    bool turnBack(ShellWindow *bar, const base::Rect &anchor);
    bool goOut(Open &open);
    void finishClosing();
    void resizeControlCenter();
    // A status panel's row radius, one gap inside the panel that holds it:
    // its own, or the Control Center's for a detail page.
    double rowRadius(bool detail) const;
    void showDetail(std::unique_ptr<StatusPanelView> page);
    void escape(Panel panel);
    double detailMaximumHeight() const;
    void fitToWorkArea(Panel panel);
    void updatePower();
    // The cards shell.conf remembers, and the same answer to every Control
    // Center on the screen.
    void loadCards();
    void applyCards();

    Shell *m_shell;
    std::unique_ptr<ControlCenterServices> m_services;
    PowerActions *m_powerActions;
    std::unique_ptr<PowerDialog> m_powerDialog;
    std::array<Open, 5> m_open;
    // The Control Center on its way out, kept until its glass has gone.
    Open m_closing;
    // The look's radii the open panels were made with.
    std::optional<double> m_panelRadius;
    std::optional<double> m_centerRadius;
    ModulesStyle m_modules = ModulesStyle::Separate;
    PanelAppearance m_appearance = PanelAppearance::Follow;
    std::string m_icons;
    Audio m_audio;
    Network m_network;
    Bluetooth m_bluetooth;
    // Empty is the session's own shell.conf.
    std::string m_settingsPath;
    // The cards the person kept, as the last read left them.
    std::array<bool, size_t(cards::kCount)> m_cards = cards::allShown();
    std::unique_ptr<base::dbus::Object> m_service;
    std::vector<base::Subscription> m_subscriptions;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace cutefish::shell

#endif // CUTEFISH_SHELL_CONTROLCENTER_CONTROL_CENTER_H_
