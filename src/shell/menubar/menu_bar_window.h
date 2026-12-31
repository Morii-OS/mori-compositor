// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_SHELL_MENUBAR_MENU_BAR_WINDOW_H_
#define CUTEFISH_SHELL_MENUBAR_MENU_BAR_WINDOW_H_

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "base/geometry.h"
#include "base/signal.h"
#include "render/glass.h"
#include "shell/shell.h"
#include "shell/menubar/bar_item.h"
#include "shell/menubar/menu_bar.h"
#include "shell/menubar/menu_bar_app_menus.h"
#include "shell/menubar/menu_bar_panels.h"

namespace cutefish::ui {
class Menu;
}

namespace cutefish::shell {

class ClockItem;
class DeviceUsage;
class NetworkSpeed;
class VpnNotifier;
class ShellWindow;
class MenuBarBackdrop;
class StatusIcon;
class StatusItemsView;
class StopItem;
class SystemTrayView;
class TextItem;
class Wallpaper;

class MenuBarWindow : public Component, public BarContext, public MenuBarLevelItems
{
public:
    MenuBarWindow(Shell *shell, std::unique_ptr<MenuBar> menuBar);
    ~MenuBarWindow() override;

    MenuBar &menuBar() { return *m_menuBar; }
    MenuBarBackdrop &backdrop() { return *m_backdrop; }
    // Null leaves the bar's contents to the theme.
    void setWallpaper(Wallpaper *wallpaper);
    DeviceUsage *deviceUsage() const { return m_deviceUsage.get(); }
    void setDeviceUsage(std::unique_ptr<DeviceUsage> usage);
    VpnNotifier &vpnNotifier() { return *m_vpnNotifier; }
    ShellWindow *window() const { return m_window.get(); }

    // A null setAppMenus() takes the app menus out, before their component
    // goes.
    MenuBarAppMenusHost appMenusHost();
    void setAppMenus(std::unique_ptr<MenuBarAppMenus> appMenus);

    void addPanels(MenuBarPanels *panels);
    void removePanels(MenuBarPanels *panels);
    void setIndicators(MenuBarIndicators *indicators);
    void togglePanel(MenuBarPanels::Panel panel);
    void closePanels();
    void closePopups();
    // The popup the volume and brightness keys show, which may hang from the
    // bar's items; null to take it off.
    void setLevelPopup(MenuBarLevelPopup *popup);
    ShellWindow *levelBar() const override { return m_window.get(); }
    std::optional<base::Rect> levelAnchor(Item item) const override;
    void showLevel(std::optional<Item> item) override;
    bool showsLevelControls(Level level) const override;

    void setRecording(bool recording);
    std::function<void()> onStopRecording;
    void setAgentControl(bool active);
    std::function<void()> onStopAgentControl;

    SystemTrayView *tray() const { return m_tray; }
    StatusItemsView *statusItems() const { return m_statusItems; }
    StatusIcon *volumeIcon() const { return m_volume; }
    StatusIcon *bluetoothIcon() const { return m_bluetooth; }
    StatusIcon *networkIcon() const { return m_network; }
    StatusIcon *batteryIcon() const { return m_battery; }
    StatusIcon *controlIcon() const { return m_control; }
    // The bell. It carries the number the notification centre lists, which the shell
    // pushes in through setNotificationCount() - the bar knows nothing about
    // notifications of its own.
    StatusIcon *notificationsIcon() const { return m_notifications; }
    StatusIcon *brightnessIcon() const { return m_brightness; }
    StatusIcon *themeIcon() const { return m_theme; }
    // The rates the network-speed indicator shows.
    TextItem *trafficItem() const { return m_traffic; }
    // Not null: the bar owns the reader and starts it only while the indicator is
    // shown, so a bar that does not ask for rates never reads /proc.
    NetworkSpeed &networkSpeed() const { return *m_speed; }
    // Below zero leaves the bell as it was.
    void setNotificationCount(int count);
    ClockItem *clock() const { return m_clock; }
    ui::Menu *controlMenu() const { return m_controlMenu.get(); }
    bool lightContents() const override;
    // The radius Settings ▸ Menu chose, or the theme's small radius while that
    // setting is untouched. Every plate, the bar's own background and the blur under
    // them are asked for this one number.
    double cornerRadius() const override;
    // The band's height and the gap between its marks, straight off the bar's own
    // settings. Every cell, plate and blur in the bar is measured from these two, on the
    // left and the right alike, so one slider moves the whole bar rather than one half of
    // it.
    double barHeight() const override;
    double iconGap() const override;
    ui::Color fill() const { return m_fill; }
    bool panelOpen() const;
    void platePainted() override;
    void updateClock();

private:
    class Root;

    void updateGeometry();
    // Hands the radius to the surfaces that hang from the bar, which ask the shell's
    // style rather than the bar.
    void applyMenuCornerRadius();
    void updateLook();
    void updateIndicators();
    void updateBattery();
    // The three controls 1.4 adds, each of which answers to something outside the
    // bar: the count the centre lists, the backlight the service reports, the rates
    // the kernel counts.
    void updateNotifications();
    void updateBrightness();
    void updateTraffic();
    void updateTheme();
    void layoutRow();
    void armClock();
    // The display item's own popup, which is the level rather than a panel: shown by
    // a click on the item, hidden by a second one.
    void toggleBrightnessLevel();
    void toggleControlMenu(StatusIcon *icon, MenuBar::Control control);
    void closeControlMenu();
    MenuBarPanels *panelsFor(MenuBarPanels::Panel panel) const;
    BarItem *itemFor(MenuBarPanels::Panel panel) const;
    void updateChecked();
    // The bar's glass, restated whenever the bar's own look changes.
    void applyGlass();
    // The material for a surface `shorterSide` wide: see MenuBarMetrics' glass section.
    render::GlassParams glassFor(double shorterSide) const;
    void updateStatusItemLimits();
    ui::RectF availableGeometry() const;

    Shell *m_shell;
    std::unique_ptr<MenuBar> m_menuBar;
    std::unique_ptr<MenuBarBackdrop> m_backdrop;
    Wallpaper *m_wallpaper = nullptr;
    std::unique_ptr<DeviceUsage> m_deviceUsage;
    std::unique_ptr<VpnNotifier> m_vpnNotifier;
    base::Subscription m_deviceUsageChanged;
    std::unique_ptr<ShellWindow> m_window;
    Root *m_root = nullptr;
    ui::View *m_menuSlot = nullptr;
    MenuBarAppMenus *m_appMenus = nullptr;
    StopItem *m_recording = nullptr;
    StopItem *m_agentControl = nullptr;
    StatusItemsView *m_statusItems = nullptr;
    SystemTrayView *m_tray = nullptr;
    StatusIcon *m_volume = nullptr;
    StatusIcon *m_brightness = nullptr;
    StatusIcon *m_bluetooth = nullptr;
    StatusIcon *m_network = nullptr;
    TextItem *m_traffic = nullptr;
    StatusIcon *m_battery = nullptr;
    StatusIcon *m_notifications = nullptr;
    StatusIcon *m_theme = nullptr;
    StatusIcon *m_control = nullptr;
    ClockItem *m_clock = nullptr;
    std::unique_ptr<NetworkSpeed> m_speed;
    // What the centre lists, as last pushed in. Negative until the shell says.
    int m_notificationCount = -1;
    std::unique_ptr<ui::Menu> m_controlMenu;
    StatusIcon *m_controlMenuIcon = nullptr;
    std::vector<MenuBarPanels *> m_panels;
    std::vector<base::Subscription> m_panelSubscriptions;
    MenuBarIndicators *m_indicators = nullptr;
    MenuBarLevelPopup *m_levelPopup = nullptr;
    std::optional<Item> m_levelItem;
    base::Subscription m_indicatorsChanged;
    // A wall-clock timerfd: it fires on the minute (or second) the clock
    // shows next, after a suspend, and whenever the system time is set.
    int m_clockFd = -1;
    int m_clockWatch = 0;
    bool m_lightContents = false;
    ui::Color m_fill {0, 0, 0, 0};
    // In window coordinates; empty for none.
    ui::RectF m_blurPlate;
    // What the surface was last asked for, so a layout that changed nothing does not
    // restate the glass. The rect is not enough on its own: the same band under a new
    // look pack, radius or appearance is a different piece of glass.
    render::GlassParams m_glassAsked;
    int m_glassRadius = 0;
    std::vector<base::Subscription> m_subscriptions;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace cutefish::shell

#endif // CUTEFISH_SHELL_MENUBAR_MENU_BAR_WINDOW_H_
