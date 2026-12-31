// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/menubar/menu_bar.h"

#include <array>
#include <filesystem>
#include <iterator>
#include <utility>

#include "base/locale.h"
#include "base/logging.h"
#include "base/settings.h"
#include "cutefish/powerprofiles/power_profiles.h"
#include "cutefish/upower/battery_status.h"
#include "shell/common/file_thread.h"
#include "shell/menubar/clock_format.h"
#include "shell/menubar/menubar_metrics.h"

namespace cutefish::shell {

namespace dbus = base::dbus;

static const base::LogCategory cfMenuBar("cutefish.shell.menubar");

namespace {

// One row per control, in the order of MenuBar::Control: the name the D-Bus
// method and Settings use, the key shell.conf remembers it under, and whether the bar
// shows it before anyone says otherwise. The keys are the 1.2 spellings, kept on
// purpose - a user who turned the battery off three releases ago is not asked again.
struct ControlInfo
{
    const char *name;
    const char *key;
    bool fallback;
};

constexpr std::array<ControlInfo, std::size_t(MenuBar::kControlCount)> kControls {{
        {"network", "MenuBar/ShowWiFi", true},
        {"sound", "MenuBar/ShowSound", true},
        {"battery", "MenuBar/ShowBattery", true},
        {"bluetooth", "MenuBar/ShowBluetooth", false},
        {"clock", "MenuBar/ShowClock", true},
        {"notifications", "MenuBar/ShowNotifications", true},
        {"status", "MenuBar/ShowStatus", true},
        {"network-speed", "MenuBar/ShowNetworkSpeed", false},
        {"brightness", "MenuBar/ShowBrightness", false},
        {"theme", "MenuBar/ShowTheme", false},
}};
static_assert(std::size(kControls) == std::size_t(MenuBar::Control::Theme) + 1,
              "kControls must hold one row for every control");

// Names 1.2 and 1.3 sent for controls this release renamed. An older Settings
// still turns the right thing off.
constexpr std::pair<const char *, const char *> kControlAliases[] {{"wifi", "network"}};

const char *const kBackgroundKey = "MenuBar/ShowBackground";
const char *const kRadiusKey = "MenuBar/CornerRadius";
const char *const kHeightKey = "MenuBar/Height";
const char *const kIconGapKey = "MenuBar/IconGap";

struct LoadedSettings
{
    std::array<bool, MenuBar::kControlCount> shown {};
    bool background = false;
    int cornerRadius = 0;
    bool hasCornerRadius = false;
    // Both are only read when the file says something; the bar's own default is the
    // shipped number, so a file written before these settings existed changes nothing.
    int height = MenuBarMetrics::kDefaultHeight;
    int iconGap = MenuBarMetrics::kDefaultIconGap;
};

const ControlInfo &controlInfo(MenuBar::Control control)
{
    return kControls[std::size_t(control)];
}

} // namespace

MenuBar::MenuBar(dbus::Connection *sessionBus, dbus::Connection *systemBus, TaskManager *tasks,
                 std::string settingsPath)
    : m_bus(sessionBus)
    , m_settingsPath(std::move(settingsPath))
    , m_appearance(sessionBus, "org.cutefish.Services", "/org/cutefish/Services/Appearance",
                   "org.cutefish.Services.Appearance")
    , m_watcher(sessionBus)
    , m_tray(m_watcher, sessionBus, tasks)
    , m_registrar(sessionBus)
    , m_gtkSettings(sessionBus)
    , m_mpris(sessionBus)
    , m_battery(std::make_unique<Battery>(std::make_shared<upower::BatteryStatus>(sessionBus, systemBus),
                                          m_settingsPath))
    , m_brightness(sessionBus)
    , m_powerProfiles(std::make_unique<powerprofiles::PowerProfiles>(systemBus))
    , m_powerActions(sessionBus, systemBus)
{
    for (int i = 0; i < kControlCount; ++i)
        m_controlShown[i] = controlInfo(Control(i)).fallback;
    m_battery->followService(sessionBus, [sessionBus, systemBus] {
        return std::make_shared<upower::BatteryStatus>(sessionBus, systemBus);
    });
    m_timeFormat = clock_format::pattern(m_timeLocale, m_twentyFourTime);

    if (m_bus) {
        dbus::MatchRule rule;
        rule.sender = "org.cutefish.Services";
        rule.path = "/org/cutefish/Services/Language";
        rule.interface = "org.cutefish.Services.Language";
        rule.member = "languageChanged";
        m_languageChanged = m_bus->subscribe(rule, [this](const dbus::Message &) { reloadLanguage(); });
    }
    reloadLanguage();
    followAppearance();

    m_controlsLoad = runOnFileThread(
            [path = m_settingsPath] {
                const base::Settings settings(path);
                LoadedSettings loaded;
                for (int i = 0; i < kControlCount; ++i)
                    loaded.shown[i] = settings.boolValue(controlInfo(Control(i)).key,
                                                          controlInfo(Control(i)).fallback);
                loaded.background = settings.boolValue(kBackgroundKey, MenuBarMetrics::kDefaultBackgroundShown);
                if (settings.contains(kRadiusKey)) {
                    loaded.cornerRadius = MenuBarMetrics::clampCornerRadius(
                            int(settings.intValue(kRadiusKey, MenuBarMetrics::kMinCornerRadius)));
                    loaded.hasCornerRadius = true;
                }
                // Clamped on the way in, like the radius: a file written by another
                // program gets the nearest bar that can be drawn, not a bar that
                // reserves no space or draws its marks over its neighbours.
                if (settings.contains(kHeightKey)) {
                    loaded.height = MenuBarMetrics::clampHeight(
                            int(settings.intValue(kHeightKey, MenuBarMetrics::kDefaultHeight)));
                }
                if (settings.contains(kIconGapKey)) {
                    loaded.iconGap = MenuBarMetrics::clampIconGap(
                            int(settings.intValue(kIconGapKey, MenuBarMetrics::kDefaultIconGap)));
                }
                return loaded;
            },
            [this](LoadedSettings loaded) {
                bool changed = false;
                for (int i = 0; i < kControlCount; ++i) {
                    if (m_controlSet[i] || loaded.shown[i] == m_controlShown[i])
                        continue;
                    m_controlShown[i] = loaded.shown[i];
                    changed = true;
                }
                if (changed)
                    controlsChanged();
                if (!m_backgroundSet && loaded.background != m_backgroundShown) {
                    m_backgroundShown = loaded.background;
                    backgroundChanged();
                }
                if (!m_cornerRadiusSet && loaded.hasCornerRadius) {
                    m_cornerRadius = loaded.cornerRadius;
                    m_cornerRadiusSet = true;
                    radiusChanged();
                }
                if (!m_heightSet && loaded.height != m_height) {
                    m_height = loaded.height;
                    heightChanged();
                }
                if (!m_iconGapSet && loaded.iconGap != m_iconGap) {
                    m_iconGap = loaded.iconGap;
                    iconGapChanged();
                }
            });
}

MenuBar::~MenuBar()
{
    if (m_object && m_bus)
        m_bus->releaseName("org.cutefish.MenuBar");
}

bool MenuBar::registerServices()
{
    if (!m_object) {
        if (!m_bus)
            return false;
        auto object = std::make_unique<dbus::Object>(m_bus, "/MenuBar", "org.cutefish.MenuBar");
        object->addMethod("setBatteryPercentage", [this](bool enabled) { m_battery->setShowPercentage(enabled); },
                          dbus::ArgumentNames{{"batteryPercentage"}, {}});
        object->addMethod(
                "setControlShown",
                [this](const std::string &name, bool shown) {
                    if (const std::optional<Control> control = controlFromName(name))
                        setControlShown(*control, shown);
                },
                dbus::ArgumentNames{{"control", "shown"}, {}});
        object->addMethod("setBackgroundShown", [this](bool shown) { setBackgroundShown(shown); },
                          dbus::ArgumentNames{{"shown"}, {}});
        object->addMethod("setCornerRadius", [this](int radius) { setCornerRadius(radius); },
                          dbus::ArgumentNames{{"cornerRadius"}, {}});
        object->addMethod("setHeight", [this](int height) { setHeight(height); },
                          dbus::ArgumentNames{{"height"}, {}});
        object->addMethod("setIconGap", [this](int gap) { setIconGap(gap); },
                          dbus::ArgumentNames{{"iconGap"}, {}});
        object->addMethod("setDarkMode", [this](bool dark) { setDarkMode(dark); },
                          dbus::ArgumentNames{{"darkMode"}, {}});
        object->addMethod("mediaPlayPause", [this] {
            if (auto *player = m_mpris.current())
                player->playPause();
        });
        object->addMethod("mediaPause", [this] {
            if (auto *player = m_mpris.current())
                player->pause();
        });
        object->addMethod("mediaPrevious", [this] {
            if (auto *player = m_mpris.current())
                player->previous();
        });
        object->addMethod("mediaNext", [this] {
            if (auto *player = m_mpris.current())
                player->next();
        });
        object->addMethod("mediaStop", [this] {
            if (auto *player = m_mpris.current())
                player->stop();
        });
        object->addMethod("requestLogout", [this] { m_powerActions.request(PowerActions::Logout); });
        object->addMethod("requestReboot", [this] { m_powerActions.request(PowerActions::Reboot); });
        object->addMethod("requestShutdown", [this] { m_powerActions.request(PowerActions::Shutdown); });
        if (!object->publish() || !m_bus->requestName("org.cutefish.MenuBar", dbus::Connection::DoNotQueue)) {
            CF_WARNING(cfMenuBar) << "Cannot own org.cutefish.MenuBar";
            return false;
        }
        m_object = std::move(object);
    }
    const bool watcher = m_watcher.registerService();
    const bool registrar = m_registrar.registerService();
    const bool gtkSettings = m_gtkSettings.registerService();
    return watcher && registrar && gtkSettings;
}

bool MenuBar::isControlShown(Control control) const
{
    return m_controlShown[int(control)];
}

void MenuBar::setControlShown(Control control, bool shown)
{
    const int index = int(control);
    m_controlSet[index] = true;
    if (shown == m_controlShown[index])
        return;
    m_controlShown[index] = shown;
    writeSettings(m_settingsPath, [key = controlInfo(control).key, shown](base::Settings &settings) {
        settings.setValue(key, shown);
    });
    controlsChanged();
}

void MenuBar::setBackgroundShown(bool shown)
{
    m_backgroundSet = true;
    if (shown == m_backgroundShown)
        return;
    m_backgroundShown = shown;
    writeSettings(m_settingsPath, [shown](base::Settings &settings) { settings.setValue(kBackgroundKey, shown); });
    backgroundChanged();
}

void MenuBar::setCornerRadius(int radius)
{
    const int fitted = MenuBarMetrics::clampCornerRadius(radius);
    m_cornerRadiusSet = true;
    if (fitted == m_cornerRadius)
        return;
    m_cornerRadius = fitted;
    writeSettings(m_settingsPath, [fitted](base::Settings &settings) { settings.setValue(kRadiusKey, fitted); });
    radiusChanged();
}

void MenuBar::setHeight(int height)
{
    const int fitted = MenuBarMetrics::clampHeight(height);
    m_heightSet = true;
    if (fitted == m_height)
        return;
    m_height = fitted;
    writeSettings(m_settingsPath, [fitted](base::Settings &settings) { settings.setValue(kHeightKey, fitted); });
    heightChanged();
}

void MenuBar::setIconGap(int gap)
{
    const int fitted = MenuBarMetrics::clampIconGap(gap);
    m_iconGapSet = true;
    if (fitted == m_iconGap)
        return;
    m_iconGap = fitted;
    writeSettings(m_settingsPath, [fitted](base::Settings &settings) { settings.setValue(kIconGapKey, fitted); });
    iconGapChanged();
}

void MenuBar::setDarkMode(bool dark)
{
    // The service is the one that writes the setting and tells everyone else; the
    // bar's own state follows from its signal, so an item cannot end up showing an
    // appearance the desktop did not agree to.
    m_appearance.send("setDarkMode", dark);
}

void MenuBar::setDarkModeReportedForTesting(bool dark)
{
    if (dark == m_darkMode)
        return;
    m_darkMode = dark;
    darkModeChanged();
}

void MenuBar::followAppearance()
{
    if (m_appearance.isValid()) {
        m_darkModeChanged = m_appearance.onSignal("darkModeChanged", [this](const dbus::Message &message) {
            bool dark = false;
            message.read(dark);
            if (dark == m_darkMode)
                return;
            m_darkMode = dark;
            darkModeChanged();
        });
    }
    const std::string services = (std::filesystem::path(m_settingsPath).parent_path() / "services.conf").string();
    // The current appearance is the service's, not the bar's, so a session that
    // starts with the schedule already on dark shows the item the right way round
    // from the first frame rather than after the first click.
    m_appearanceLoad = runOnFileThread(
            [services] { return base::Settings(services).boolValue("Appearance/DarkMode", false); },
            [this](bool dark) {
                if (dark == m_darkMode)
                    return;
                m_darkMode = dark;
                darkModeChanged();
            });
}

std::optional<MenuBar::Control> MenuBar::controlFromName(const std::string &name)
{
    for (const auto &alias : kControlAliases) {
        if (name == alias.first)
            return controlFromName(alias.second);
    }
    for (const ControlInfo &control : kControls) {
        if (name == control.name)
            return Control(std::distance(&kControls[0], &control));
    }
    return std::nullopt;
}

const char *MenuBar::controlName(Control control)
{
    return controlInfo(control).name;
}

const char *MenuBar::controlKey(Control control)
{
    return controlInfo(control).key;
}

bool MenuBar::controlShownByDefault(Control control)
{
    return controlInfo(control).fallback;
}

namespace {

struct ClockLocale
{
    std::string name;
    bool twentyFourHour = false;
};

} // namespace

void MenuBar::reloadLanguage()
{
    const std::string services = (std::filesystem::path(m_settingsPath).parent_path() / "services.conf").string();
    m_language = runOnFileThread(
            [services] {
                std::string language = base::Settings(services).stringValue("Language/language");
                if (language.empty())
                    language = base::Locale::systemLanguage();
                base::RegionalPreferences preferences = base::RegionalPreferences::read(services);
                if (preferences.region.empty())
                    preferences.region = base::Locale::systemRegion();
                const base::Locale locale = base::Locale::regional(language, preferences);
                return ClockLocale {locale.formatsId(), locale.usesTwentyFourHourTime()};
            },
            [this](ClockLocale clock) {
                if (clock.name == m_timeLocale && clock.twentyFourHour == m_twentyFourTime)
                    return;
                m_timeLocale = clock.name;
                m_twentyFourTime = clock.twentyFourHour;
                updateTimeFormat();
            });
}

void MenuBar::updateTimeFormat()
{
    m_timeFormat = clock_format::pattern(m_timeLocale, m_twentyFourTime);
    timeFormatChanged();
}

} // namespace cutefish::shell
