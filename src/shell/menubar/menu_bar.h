// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_SHELL_MENUBAR_MENU_BAR_H_
#define CUTEFISH_SHELL_MENUBAR_MENU_BAR_H_

#include <array>
#include <memory>
#include <optional>
#include <string>

#include "base/dbus.h"
#include "base/signal.h"
#include "base/thread_pool.h"
#include "shell/menubar/app_menu_registrar.h"
#include "shell/menubar/battery.h"
#include "shell/menubar/brightness.h"
#include "shell/menubar/gtk_settings.h"
#include "shell/menubar/menubar_metrics.h"
#include "shell/menubar/mpris.h"
#include "shell/menubar/power_actions.h"
#include "shell/menubar/status_notifier_watcher.h"
#include "shell/menubar/system_tray_model.h"

namespace cutefish::powerprofiles {
class PowerProfiles;
} // namespace cutefish::powerprofiles

namespace cutefish::shell {

class TaskManager;

// Exports org.cutefish.MenuBar at /MenuBar.
class MenuBar
{
public:
    // Which controls the bar shows. The names are what org.cutefish.MenuBar and
    // shell.conf use; the keys keep the spellings 1.2 and 1.3 wrote, so an
    // upgrade does not answer for a choice the user never made - ShowWiFi stays
    // the network menu's key even though the control is now called by what it
    // opens. Everything the 1.3 bar drew is shown by default, and so is the bell,
    // which is the notification centre's own door. Bluetooth and the three cells
    // 1.4 adds are not: a bar that grew cells nobody asked for on upgrade moved the
    // cells its user was aiming at, and these are here to be chosen.
    enum class Control {
        Network,
        Sound,
        Battery,
        Bluetooth,
        Clock,
        Notifications,
        Status,
        NetworkSpeed,
        Brightness,
        Theme,
    };

    // One row per control, so the settings table and the enum are checked against
    // each other where they are written.
    static constexpr int kControlCount = 10;

    // `tasks` may be null.
    MenuBar(base::dbus::Connection *sessionBus, base::dbus::Connection *systemBus, TaskManager *tasks,
            std::string settingsPath);
    ~MenuBar();

    MenuBar(const MenuBar &) = delete;
    MenuBar &operator=(const MenuBar &) = delete;

    // False when one of the names is taken.
    bool registerServices();

    SystemTrayModel &systemTray() { return m_tray; }
    AppMenuRegistrar &appMenuRegistrar() { return m_registrar; }
    MprisManager &mpris() { return m_mpris; }
    Battery &battery() { return *m_battery; }
    Brightness &brightness() { return m_brightness; }
    powerprofiles::PowerProfiles &powerProfiles() { return *m_powerProfiles; }
    PowerActions &powerActions() { return m_powerActions; }

    // The clock follows the primary language in the session's region, not
    // LC_TIME: the region the system was installed with would otherwise pick
    // its words.
    const std::string &timeLocale() const { return m_timeLocale; }
    const std::string &timeFormat() const { return m_timeFormat; }
    bool twentyFourTime() const { return m_twentyFourTime; }

    base::Signal<> timeFormatChanged;

    bool isControlShown(Control control) const;
    void setControlShown(Control control, bool shown);
    // The names Settings and org.cutefish.MenuBar use. "wifi" is accepted for
    // Control::Network, which is what the control was called until the menu it
    // opens had a name of its own.
    static std::optional<Control> controlFromName(const std::string &name);
    // The name a control answers to, and the settings key that remembers it.
    static const char *controlName(Control control);
    static const char *controlKey(Control control);
    static bool controlShownByDefault(Control control);

    base::Signal<> controlsChanged;

    // MenuBar/ShowBackground in shell.conf, off by default: a blurred fill
    // behind the whole bar.
    bool isBackgroundShown() const { return m_backgroundShown; }
    void setBackgroundShown(bool shown);

    base::Signal<> backgroundChanged;

    // MenuBar/CornerRadius in shell.conf: the rounding of the bar's plates and of
    // the menus and panels that hang from it. Unset, the theme's small radius,
    // which is the number the shipped bar drew with, so an upgrade moves no
    // pixel. Always within MenuBarMetrics' range.
    int cornerRadius() const { return m_cornerRadius; }
    // False while the setting is unset and the theme's own radius is used.
    bool hasCornerRadius() const { return m_cornerRadiusSet; }
    void setCornerRadius(int radius);

    base::Signal<> radiusChanged;

    // MenuBar/Height in shell.conf: the band's height, and therefore the exclusive zone
    // the window manager reserves for the bar. Unset, the shipped 32. It is geometry
    // alone - the marks in the bar stay the size the identity sheet gives them and stay
    // centred in the band whatever its height. Unlike the corner radius there is no
    // "unset" to keep track of: the fallback is a number of the bar's own, not a theme's.
    int height() const { return m_height; }
    void setHeight(int height);

    base::Signal<> heightChanged;

    // MenuBar/IconGap in shell.conf: the clear space each cell keeps beside its ink, so
    // two marks end up twice it apart. One number for the whole bar, applied to the
    // cells on the left and the cells on the right alike. Unset, the shipped 12.
    int iconGap() const { return m_iconGap; }
    void setIconGap(int gap);

    base::Signal<> iconGapChanged;

    // The appearance the session is in. The bar does not own it: org.cutefish
    // .Services.Appearance does, and it is the one that writes Appearance/DarkMode
    // - the bar only reads it and asks for a change, which is how an item stays
    // honest when the schedule or Settings moves the appearance underneath it.
    bool darkMode() const { return m_darkMode; }
    void setDarkMode(bool dark);

    // For the bar's tests: the appearance the service would have reported, without a
    // service to report it. Nothing in a session calls this.
    void setDarkModeReportedForTesting(bool dark);

    base::Signal<> darkModeChanged;

private:
    void reloadLanguage();
    void followAppearance();
    void updateTimeFormat();

    base::dbus::Connection *m_bus;
    std::string m_settingsPath;
    base::dbus::Proxy m_appearance;
    StatusNotifierWatcher m_watcher;
    SystemTrayModel m_tray;
    AppMenuRegistrar m_registrar;
    GtkSettings m_gtkSettings;
    MprisManager m_mpris;
    std::unique_ptr<Battery> m_battery;
    Brightness m_brightness;
    std::unique_ptr<powerprofiles::PowerProfiles> m_powerProfiles;
    PowerActions m_powerActions;
    std::unique_ptr<base::dbus::Object> m_object;
    base::dbus::Match m_languageChanged;
    base::dbus::Match m_darkModeChanged;
    base::Job m_language;
    base::Job m_controlsLoad;
    base::Job m_appearanceLoad;
    // Each control starts at controlShownByDefault(), which the file load below
    // may still override; no default is written here as well.
    std::array<bool, kControlCount> m_controlShown {};
    std::array<bool, kControlCount> m_controlSet {};
    // A bar that was never configured shows its band: 1.4's menu bar is a strip of
    // glass. See MenuBarMetrics::kDefaultBackgroundShown.
    bool m_backgroundShown = MenuBarMetrics::kDefaultBackgroundShown;
    bool m_backgroundSet = false;
    int m_cornerRadius = 0;
    bool m_cornerRadiusSet = false;
    // Both start at the shipped number, which is what a bar with no shell.conf draws.
    // The flags say whether anyone has chosen one since the bar was built, so the
    // settings read on the file thread cannot answer a question the user has already
    // answered in the moment between.
    int m_height = MenuBarMetrics::kDefaultHeight;
    bool m_heightSet = false;
    int m_iconGap = MenuBarMetrics::kDefaultIconGap;
    bool m_iconGapSet = false;
    bool m_darkMode = false;
    bool m_twentyFourTime = false;
    std::string m_timeLocale;
    std::string m_timeFormat;
};

} // namespace cutefish::shell

#endif // CUTEFISH_SHELL_MENUBAR_MENU_BAR_H_
