// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/menubar/menu_bar_window.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <optional>
#include <utility>

#include <sys/epoll.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include "base/dbus.h"
#include "base/i18n.h"
#include "base/locale.h"
#include "core/main_loop.h"
#include "cutefish/powerprofiles/power_profiles.h"
#include "shell/shell_data.h"
#include "shell/shell_style.h"
#include "shell/shell_window.h"
#include "shell/menubar/clock_format.h"
#include "shell/menubar/device_usage.h"
#include "shell/menubar/menu_bar_backdrop.h"
#include "shell/menubar/network_speed.h"
#include "shell/menubar/status_icon.h"
#include "shell/menubar/status_items_view.h"
#include "shell/menubar/system_tray_view.h"
#include "shell/menubar/vpn_notifier.h"
#include "shell/wallpaper/wallpaper.h"
#include "ui/embedded_window.h"
#include "ui/cell_layout.h"
#include "ui/menu.h"
#include "ui/path.h"
#include "render/renderer.h"
#include "ui/theme.h"
#include "wm/status_items.h"
#include "wm/window.h"
#include "wm/window_manager.h"

using cutefish::i18n::tr;

namespace cutefish::shell {

using Panel = MenuBarPanels::Panel;

class MenuBarWindow::Root final : public ui::RowLayout
{
public:
    explicit Root(MenuBarWindow *bar)
        : m_bar(bar)
    {
        setName("menubar");
        setSpacing(0);
    }

    bool acceptsPointer() const override { return true; }

protected:
    void pointerPress(const ui::PointerEvent &) override { m_bar->closePopups(); }

    void layout() override
    {
        ui::RowLayout::layout();
        if (ui::Theme::generation() != m_themeGeneration) {
            m_themeGeneration = ui::Theme::generation();
            core::mainLoop()->post([bar = m_bar, alive = std::weak_ptr<bool>(m_bar->m_alive)] {
                if (alive.lock())
                    bar->updateLook();
            });
        }
    }

    void childrenLaidOut() override
    {
        if (m_bar->m_statusItems)
            m_bar->m_statusItems->placeItems();
        m_bar->applyGlass();
    }

private:
    MenuBarWindow *m_bar;
    uint64_t m_themeGeneration = 0;
};

class MenuSlot final : public ui::View
{
protected:
    void layout() override
    {
        for (const auto &child : children())
            child->setGeometry(localRect());
    }
};

MenuBarWindow::MenuBarWindow(Shell *shell, std::unique_ptr<MenuBar> menuBar)
    : m_shell(shell)
    , m_menuBar(std::move(menuBar))
    , m_backdrop(std::make_unique<MenuBarBackdrop>())
{
    base::dbus::Connection *bus = m_shell->bus();
    m_vpnNotifier = std::make_unique<VpnNotifier>(bus);
    m_vpnNotifier->openSettings = [shell] { shell->openSettings({"-m", "vpn"}); };
    m_window = std::make_unique<ShellWindow>(shell, wm::WindowRole::Panel);
    m_window->setFocusPolicy(wm::FocusPolicy::NoFocus);
    m_window->window()->setBackgroundColor(ui::Color {0, 0, 0, 0});
    auto root = std::make_unique<Root>(this);
    m_root = root.get();

    m_menuSlot = m_root->addChild<MenuSlot>();
    m_menuSlot->setName("app-menus");
    ui::LayoutHints fill;
    fill.fillWidth = true;
    fill.fillHeight = true;
    m_menuSlot->setLayoutHints(fill);
    m_menuSlot->setClipsChildren(true);

    m_recording = m_root->addChild<StopItem>(this);
    m_recording->setName("recording");
    m_recording->setVisible(false);
    m_recording->onClicked = [this](const ui::PointerEvent &) {
        closePopups();
        if (onStopRecording)
            onStopRecording();
    };
    m_agentControl = m_root->addChild<StopItem>(this);
    m_agentControl->setName("agent-control");
    m_agentControl->setVisible(false);
    m_agentControl->onClicked = [this](const ui::PointerEvent &) {
        closePopups();
        if (onStopAgentControl)
            onStopAgentControl();
    };

    m_statusItems = m_root->addChild<StatusItemsView>(
            this, shell->windowManager() ? shell->windowManager()->statusItems() : nullptr);
    m_statusItems->setName("status-items");
    m_statusItems->onWidthChanged = [this] { layoutRow(); };

    SystemTrayView::Host trayHost;
    trayHost.closePanels = [this] {
        closePanels();
        closeControlMenu();
    };
    trayHost.closeAppMenus = [this] {
        if (m_appMenus)
            m_appMenus->closeMenu();
    };
    trayHost.closePopups = [this] { closePopups(); };
    trayHost.availableGeometry = [this] { return availableGeometry(); };
    trayHost.origin = [this] {
        const base::Point origin = m_window->geometry().topLeft();
        return ui::PointF {double(origin.x()), double(origin.y())};
    };
    trayHost.shortcutText = [shell](const std::string &key, uint32_t modifiers) {
        return shell->shortcutText(key, modifiers, false);
    };
    m_tray = m_root->addChild<SystemTrayView>(this, &m_menuBar->systemTray(), std::move(trayHost));
    m_tray->setName("tray");
    m_tray->onCountChanged = [this] { layoutRow(); };

    const auto statusIcon = [this](const char *name, Panel panel, std::optional<MenuBar::Control> control) {
        StatusIcon *icon = m_root->addChild<StatusIcon>(this);
        icon->setName(name);
        icon->onClicked = [this, icon, panel, control](const ui::PointerEvent &event) {
            if (event.button == ui::MouseButton::Right && control)
                toggleControlMenu(icon, *control);
            else
                togglePanel(panel);
        };
        icon->onPreferredWidthChanged = [this] { layoutRow(); };
        return icon;
    };
    // An item that opens no panel: a level, or the appearance. Right-click still gives
    // it the same menu every other item has, because "take this off the bar" is a
    // question any of them answers to.
    const auto plainIcon = [this](const char *name, MenuBar::Control control) {
        StatusIcon *icon = m_root->addChild<StatusIcon>(this);
        icon->setName(name);
        icon->onClicked = [this, icon, control](const ui::PointerEvent &event) {
            if (event.button == ui::MouseButton::Right)
                toggleControlMenu(icon, control);
        };
        icon->onPreferredWidthChanged = [this] { layoutRow(); };
        return icon;
    };
    m_volume = statusIcon("volume", Panel::Volume, MenuBar::Control::Sound);
    // The screen's brightness is a level like the sound's, and until now the only way
    // to move it was the keyboard's own keys. The item is the same slider those keys
    // show, hung from the cell that says how far the screen is already up, so a
    // machine with no backlight gets no item at all rather than a dead one.
    m_brightness = plainIcon("brightness", MenuBar::Control::Brightness);
    m_brightness->setIconName("brightness");
    m_brightness->onClicked = [this](const ui::PointerEvent &event) {
        if (event.button == ui::MouseButton::Right) {
            toggleControlMenu(m_brightness, MenuBar::Control::Brightness);
            return;
        }
        toggleBrightnessLevel();
    };
    m_bluetooth = statusIcon("bluetooth", Panel::Bluetooth, MenuBar::Control::Bluetooth);
    m_network = statusIcon("network", Panel::Network, MenuBar::Control::Network);
    // The rates the network the cell before it names is carrying.
    m_traffic = m_root->addChild<TextItem>(this, "network-speed");
    m_traffic->onPreferredWidthChanged = [this] { layoutRow(); };
    m_battery = statusIcon("battery", Panel::Battery, MenuBar::Control::Battery);
    m_battery->setIconWidth(MenuBarMetrics::batteryIconWidth());
    m_notifications = statusIcon("notifications", Panel::NotificationCenter, MenuBar::Control::Notifications);
    m_notifications->setIconName("notifications");
    m_theme = plainIcon("theme", MenuBar::Control::Theme);
    m_theme->setIconName("dark-mode");
    m_theme->onClicked = [this](const ui::PointerEvent &event) {
        if (event.button == ui::MouseButton::Right) {
            toggleControlMenu(m_theme, MenuBar::Control::Theme);
            return;
        }
        // The appearance service is what says yes, and what tells everything else -
        // including this bar, whose own copy of the answer only follows from its
        // signal. So the item cannot end up showing an appearance the desktop refused.
        closePopups();
        m_menuBar->setDarkMode(!m_menuBar->darkMode());
    };
    m_control = statusIcon("control", Panel::ControlCenter, std::nullopt);
    m_control->setIconName("control");
    m_clock = m_root->addChild<ClockItem>(this);
    m_clock->onClicked = [this](const ui::PointerEvent &) { togglePanel(Panel::NotificationCenter); };
    m_clock->onPreferredWidthChanged = [this] { layoutRow(); };

    m_window->setContentView(std::move(root));

    m_clockFd = timerfd_create(CLOCK_REALTIME, TFD_CLOEXEC | TFD_NONBLOCK);
    if (m_clockFd >= 0) {
        m_clockWatch = core::mainLoop()->watch(m_clockFd, EPOLLIN, [this](uint32_t) {
            uint64_t expirations = 0;
            // Fails with ECANCELED when the system time was set.
            [[maybe_unused]] const ssize_t size = read(m_clockFd, &expirations, sizeof(expirations));
            updateClock();
        });
    }
    m_subscriptions.push_back(m_menuBar->timeFormatChanged.connect([this] { updateClock(); }));

    Battery &battery = m_menuBar->battery();
    m_subscriptions.push_back(battery.changed.connect([this] { updateBattery(); }));
    m_subscriptions.push_back(battery.showPercentageChanged.connect([this] { updateBattery(); }));
    Brightness &brightness = m_menuBar->brightness();
    m_subscriptions.push_back(brightness.valueChanged.connect([this] { updateBrightness(); }));
    m_subscriptions.push_back(brightness.enabledChanged.connect([this] { updateBrightness(); }));
    m_speed = std::make_unique<NetworkSpeed>();
    m_subscriptions.push_back(m_speed->changed.connect([this] { updateTraffic(); }));
    m_subscriptions.push_back(m_menuBar->powerProfiles().activeProfileChanged.connect([this] { updateBattery(); }));
    m_subscriptions.push_back(m_menuBar->controlsChanged.connect([this] {
        updateBattery();
        updateIndicators();
        updateBrightness();
        updateTraffic();
        updateNotifications();
        updateTheme();
    }));

    m_subscriptions.push_back(m_menuBar->backgroundChanged.connect([this] {
        updateLook();
    }));
    // Every plate, the bar's background and the lens under a lit item take the same
    // radius, so the whole bar is asked to draw again - which is what a change of
    // the bar's own look already does.
    m_subscriptions.push_back(m_menuBar->radiusChanged.connect([this] {
        applyMenuCornerRadius();
        updateLook();
    }));
    // The band's height is geometry alone. The window and the exclusive zone the window
    // manager reserves take the new number, the row is measured again - its cells fill
    // the band, so the plates and the ink re-centre themselves - and the bar's look is
    // asked over, because the veil and the glass are fitted to the band's height.
    m_subscriptions.push_back(m_menuBar->heightChanged.connect([this] {
        updateGeometry();
        layoutRow();
        updateLook();
    }));
    // One gap for the whole row: every cell on both sides is measured again, the clients'
    // surfaces are placed again, and the plates are drawn again.
    m_subscriptions.push_back(m_menuBar->iconGapChanged.connect([this] {
        layoutRow();
        updateLook();
    }));
    m_subscriptions.push_back(m_menuBar->darkModeChanged.connect([this] {
        // The item's label is the answer, so it moves with the appearance and not with
        // the click that asked for it.
        updateTheme();
        updateLook();
    }));
    m_subscriptions.push_back(m_backdrop->changed.connect([this] { updateLook(); }));
    // A look pack's `menu_bar` material is part of what the bar is drawn with, and the
    // shell says when the active style moved - the same way the panels restyle theirs.
    m_subscriptions.push_back(m_shell->styleChanged.connect([this] { updateLook(); }));
    if (bus)
        setDeviceUsage(DeviceUsage::create(&m_shell->tasks()));
    m_subscriptions.push_back(m_shell->outputsChanged.connect([this] { updateGeometry(); }));
    m_subscriptions.push_back(m_window->mappedChanged.connect([this] { updateLook(); }));

    applyMenuCornerRadius();
    updateGeometry();
    updateBattery();
    updateIndicators();
    updateBrightness();
    updateNotifications();
    updateTheme();
    updateTraffic();
    updateLook();
    updateClock();
    m_window->show();
    if (wm::StatusItems *items = m_shell->windowManager() ? m_shell->windowManager()->statusItems() : nullptr) {
        items->setBar(m_window->surface(), m_window->shellSurface());
        m_subscriptions.push_back(items->committed.connect([this] { m_window->requestFrame(); }));
        updateStatusItemLimits();
        updateLook();
    }
}

MenuBarWindow::~MenuBarWindow()
{
    // The surfaces that hang from the bar outlive this one by a frame or two; left
    // set, the number would keep styling a shell with no menu bar.
    setMenuCornerRadius(std::nullopt);
    setLevelPopup(nullptr);
    if (m_controlMenu) {
        m_controlMenu->onClosed = nullptr;
        m_controlMenu->close();
    }
    m_subscriptions.clear();
    m_panelSubscriptions.clear();
    m_indicatorsChanged.reset();
    m_deviceUsageChanged.reset();
    m_backdrop->follow(nullptr);
    if (wm::StatusItems *items = m_shell->windowManager() ? m_shell->windowManager()->statusItems() : nullptr)
        items->setBar(nullptr, nullptr);
    m_window.reset();
    if (m_clockWatch)
        core::mainLoop()->unwatch(m_clockWatch);
    if (m_clockFd >= 0)
        close(m_clockFd);
}

void MenuBarWindow::updateGeometry()
{
    const Shell::Output *output = m_shell->output({});
    if (!output)
        return;
    const int height = int(std::lround(barHeight()));
    m_window->setOutput(output->name);
    m_window->setGeometry(base::Rect(output->bounds.x(), output->bounds.y(), output->bounds.width(), height));
    // The desktop is given back exactly what the band takes, so a taller bar moves the
    // work area down by the same number rather than leaving a strip of dead ground.
    m_window->setExclusiveZone(wm::ScreenEdge::Top, height);
    updateStatusItemLimits();
    applyGlass();
}

void MenuBarWindow::updateStatusItemLimits()
{
    wm::StatusItems *items = m_shell->windowManager() ? m_shell->windowManager()->statusItems() : nullptr;
    if (!items || !m_window)
        return;
    const base::Rect geometry = m_window->geometry();
    const int height = int(std::lround(barHeight()));
    items->setBarOrigin(geometry.topLeft());
    items->setLimits(height, std::max(height, geometry.width() / 3));
}

void MenuBarWindow::setWallpaper(Wallpaper *wallpaper)
{
    if (m_wallpaper)
        m_wallpaper->setGradientSuppressed(false);
    m_wallpaper = wallpaper;
    if (m_wallpaper)
        m_wallpaper->setGradientSuppressed(m_menuBar->isBackgroundShown());
    m_backdrop->follow(wallpaper);
}

bool MenuBarWindow::lightContents() const
{
    return m_lightContents;
}

void MenuBarWindow::applyMenuCornerRadius()
{
    setMenuCornerRadius(m_menuBar->hasCornerRadius() ? std::optional<int>(m_menuBar->cornerRadius())
                                                     : std::nullopt);
}

double MenuBarWindow::cornerRadius() const
{
    // Unset is not zero: an upgrade from 1.3 must draw the corners it drew before,
    // and a slider the user never moved is not a decision to go square.
    if (!m_menuBar->hasCornerRadius())
        return ui::Theme::current().smallRadius;
    return double(m_menuBar->cornerRadius());
}

double MenuBarWindow::barHeight() const
{
    return double(m_menuBar->height());
}

double MenuBarWindow::iconGap() const
{
    return double(m_menuBar->iconGap());
}

bool MenuBarWindow::panelOpen() const
{
    for (MenuBarPanels *panels : m_panels) {
        for (Panel panel : {Panel::ControlCenter, Panel::Network, Panel::Bluetooth, Panel::Volume, Panel::Battery,
                            Panel::NotificationCenter}) {
            if (panels->hasPanel(panel) && panels->isOpen(panel))
                return true;
        }
    }
    return false;
}

void MenuBarWindow::updateLook()
{
    const bool dark = ui::Theme::current().darkMode;
    const bool opaque = render::opaqueBackdrop().has_value();
    bool light = m_backdrop->isValid() ? m_backdrop->useLightForeground() : dark;
    m_fill = {0, 0, 0, 0};
    if (opaque) {
        m_fill = dark ? ui::Color::rgb(MenuBarMetrics::kOpaqueDarkGround)
                      : ui::Color::rgb(MenuBarMetrics::kOpaqueLightGround);
        light = dark;
    } else if (m_menuBar->isBackgroundShown()) {
        // The contents are judged against the fill, the wallpaper's mean
        // color, not against the texture the bare bar would show.
        const ui::Color mean = m_backdrop->isValid() ? m_backdrop->meanColor()
                : dark                                ? ui::Color::rgb(MenuBarMetrics::kThemeDarkGround)
                                                      : ui::Color::rgb(MenuBarMetrics::kThemeLightGround);
        // What the band keeps of the wallpaper depends on whether it is a piece of
        // glass: with a lens under it the veil is the lighter kGlassVeilAlpha, because
        // the refraction and the tint are doing the opacifying the fill used to do
        // alone. Ask for the same parameters applyGlass is about to use, so the two
        // cannot disagree about whether this bar is glass.
        m_fill = mean.withAlpha(glassFor(double(m_window->geometry().size().height())).enabled ? MenuBarMetrics::kGlassVeilAlpha
                                                                  : MenuBarMetrics::kFillAlpha);
        light = BarBackdrop::prefersWhite(BarBackdrop::relativeLuminance(mean.r, mean.g, mean.b));
    }
    if (m_wallpaper)
        m_wallpaper->setGradientSuppressed(m_menuBar->isBackgroundShown());
    m_window->window()->setBackgroundColor(m_fill);
    m_lightContents = light;
    if (m_appMenus)
        m_appMenus->barChanged();
    m_tray->barChanged();
    m_statusItems->barChanged();
    if (wm::StatusItems *items = m_shell->windowManager() ? m_shell->windowManager()->statusItems() : nullptr) {
        items->setAppearance(light, textColor().argb());
    }
    for (StatusIcon *icon : {m_volume, m_brightness, m_bluetooth, m_network, m_battery, m_notifications, m_theme,
                             m_control})
        icon->updateLook();
    m_traffic->updateLook();
    m_clock->updateLook();
    m_recording->updateLook();
    m_agentControl->updateLook();
    applyGlass();
}

void MenuBarWindow::platePainted()
{
    applyGlass();
}

static const BarItem *findPlate(const ui::View *view)
{
    if (!view->isVisible())
        return nullptr;
    if (const auto *item = dynamic_cast<const BarItem *>(view); item && item->isPlateShown())
        return item;
    for (const auto &child : view->children()) {
        if (const BarItem *item = findPlate(child.get()))
            return item;
    }
    return nullptr;
}

namespace {

// Rounded to 16 bits a component, then wl_fixed, as the dock's and the panels' glass is.
float glassComponent(double value)
{
    return glassFixed(std::round(std::clamp(value, 0.0, 1.0) * 65535.0) / 65535.0);
}

} // namespace

// The bar's material, for a surface `shorterSide` logical pixels across its narrow
// dimension: the band's height, or a plate's.
//
// The numbers are MenuBarMetrics', which says where each came from - the frost the
// bar's own menus already use, the shell's built-in lens, the dock's default tint - and
// a look pack's `menu_bar` material is asked over them through componentGlass(), like
// every other component's. The lens is fitted to what carries it, because a bevel past
// half a surface stops meaning anything.
//
// Under Reduce Transparency there is no glass to ask for and the function says so by
// returning the disabled parameters: the bar then draws the solid grounds it always
// drew, which is the whole point of that setting.
render::GlassParams MenuBarWindow::glassFor(double shorterSide) const
{
    if (render::opaqueBackdrop())
        return {};
    const bool dark = ui::Theme::current().darkMode;
    const double bevel = MenuBarMetrics::fittedBevel(MenuBarMetrics::kGlassBevel, shorterSide);
    render::GlassParams glass = fishuiGlass();
    // Lengths and angles go to the wire through glassFixed(); only the 0..1 tint
    // components are rounded to 16 bits first, as the dock's and the panels' are.
    glass.blurSigma = glassFixed(MenuBarMetrics::kGlassBlurSigma);
    glass.displacement = glassFixed(MenuBarMetrics::kGlassDisplacement);
    glass.chroma = glassFixed(MenuBarMetrics::kGlassChroma);
    glass.saturation = glassFixed(MenuBarMetrics::kGlassSaturation);
    glass.bevel = glassFixed(bevel);
    glass.depth = glassFixed(std::min(MenuBarMetrics::kGlassDepth, bevel * MenuBarMetrics::kGlassDepth
                                                                    / MenuBarMetrics::kGlassBevel));
    glass.rim = glassFixed(MenuBarMetrics::kGlassRim);
    glass.sampleReach = glassFixed(MenuBarMetrics::glassSampleReach(bevel));
    const double value = dark ? MenuBarMetrics::kDarkTintValue : MenuBarMetrics::kLightTintValue;
    const double alpha = dark ? MenuBarMetrics::kDarkTintAlpha : MenuBarMetrics::kLightTintAlpha;
    glass.tintRed = glassComponent(value);
    glass.tintGreen = glassComponent(value);
    glass.tintBlue = glassComponent(value);
    glass.tintAlpha = glassComponent(alpha);
    return componentGlass(ShellComponent::MenuBar, glass, dark);
}

// One blur per bar surface, which decides which of the two glasses the bar has: the
// band's, over the whole strip, or - with no band - a lens of its own under whichever
// single plate is lit. Both are the same material at different sizes, so a user who
// turns the band off does not get a differently made bar, only a narrower piece of it.
void MenuBarWindow::applyGlass()
{
    if (!m_window || !m_root)
        return;
    const base::Size size = m_window->geometry().size();
    const ui::RectF band {0, 0, double(size.width()), double(size.height())};
    if (m_menuBar->isBackgroundShown()) {
        const render::GlassParams glass = glassFor(size.height());
        if (band == m_blurPlate && glass == m_glassAsked && 0 == m_glassRadius)
            return;
        m_blurPlate = band;
        m_glassAsked = glass;
        m_glassRadius = 0;
        base::Rect rect(0, 0, size.width(), size.height());
        if (glass.enabled) {
            // The band's top edge is the screen's own: sampling past it lets the lens
            // bend what lies beside the bar instead of nothing at all, and leaves no
            // rim or bevel along an edge no one can see. The surface clips the excess.
            const int extend = int(std::ceil(std::max(double(m_glassRadius), double(glass.bevel))));
            rect.setTop(rect.top() - extend);
        }
        m_window->setBackgroundBlur(rect, m_glassRadius, glass);
        return;
    }
    // A surface has one blur, so one plate shows at a time.
    const BarItem *item = findPlate(m_root);
    ui::RectF plate = item ? item->plateRect() : ui::RectF();
    if (plate.width > 0 && plate.height > 0) {
        const ui::PointF origin = item->mapToWindow({plate.x, plate.y});
        plate = {origin.x, origin.y, plate.width, plate.height};
    } else {
        plate = {};
    }
    const render::GlassParams glass = glassFor(plate.height > 0 ? plate.height : MenuBarMetrics::plateHeight());
    if (plate == m_blurPlate && glass == m_glassAsked)
        return;
    m_blurPlate = plate;
    m_glassAsked = glass;
    if (plate.width <= 0) {
        m_glassRadius = 0;
        m_window->setBackgroundBlur(base::Rect(), 0);
        return;
    }
    const double radius = MenuBarMetrics::fittedRadius(cornerRadius(), plate.height);
    m_glassRadius = int(std::lround(radius));
    const int left = int(std::floor(plate.x));
    const int top = int(std::floor(plate.y));
    const base::Rect rect(left, top, int(std::ceil(plate.x + plate.width)) - left,
                          int(std::ceil(plate.y + plate.height)) - top);
    ui::Path shape;
    shape.addRoundedRect(plate, radius, radius);
    m_window->setBackgroundBlur(rect, m_glassRadius, glass, shape);
}

void MenuBarWindow::updateBattery()
{
    const Battery &battery = m_menuBar->battery();
    const bool powerSaver = m_menuBar->powerProfiles().activeProfile() == "power-saver";
    m_battery->showBattery(battery, battery.showPercentage(), powerSaver);
    if (!m_menuBar->isControlShown(MenuBar::Control::Battery))
        m_battery->setVisible(false);
    layoutRow();
}

void MenuBarWindow::setIndicators(MenuBarIndicators *indicators)
{
    m_indicatorsChanged.reset();
    m_indicators = indicators;
    if (m_indicators)
        m_indicatorsChanged = m_indicators->changed.connect([this] { updateIndicators(); });
    updateIndicators();
}

void MenuBarWindow::updateIndicators()
{
    const MenuBarIndicators::Audio audio = m_indicators ? m_indicators->audio() : MenuBarIndicators::Audio();
    m_volume->setVisible(audio.hasSink && m_menuBar->isControlShown(MenuBar::Control::Sound));
    const double level = audio.hasSink ? audio.volume * 100.0 : -1;
    const char *volumeIcon = level <= 0 ? "audio-volume-muted-symbolic"
            : level <= 25              ? "audio-volume-low-symbolic"
            : level <= 75              ? "audio-volume-medium-symbolic"
                                       : "audio-volume-high-symbolic";
    m_volume->setIconName(audio.hasSink && !audio.muted ? volumeIcon : "audio-volume-muted-symbolic");

    m_network->showNetwork(m_indicators ? m_indicators->network() : MenuBarIndicators::Network());
    if (!m_menuBar->isControlShown(MenuBar::Control::Network))
        m_network->setVisible(false);
    m_bluetooth->showBluetooth(m_indicators ? m_indicators->bluetooth() : MenuBarIndicators::Bluetooth());
    if (!m_menuBar->isControlShown(MenuBar::Control::Bluetooth))
        m_bluetooth->setVisible(false);

    layoutRow();
}

// The count the notification centre lists, pushed in by the shell through
// setNotificationCount(). Zero leaves the bell alone rather than showing "0": the
// number is there to say there is something to read, and a zero says there is not.
void MenuBarWindow::updateNotifications()
{
    m_notifications->setLabel(m_notificationCount > 0
                                      ? (m_notificationCount > 99 ? "99+" : std::to_string(m_notificationCount))
                                      : std::string());
    layoutRow();
}

void MenuBarWindow::setNotificationCount(int count)
{
    if (count < 0 || count == m_notificationCount)
        return;
    m_notificationCount = count;
    updateNotifications();
}

// The backlight, as the service reports it. No backlight, no item: an icon that opens
// a slider over a level nothing can move is the kind of control this release exists to
// remove, and the cell is better spent on the levels the machine has.
void MenuBarWindow::updateBrightness()
{
    Brightness &brightness = m_menuBar->brightness();
    m_brightness->setLabel(brightness.isEnabled() ? std::to_string(brightness.value()) + "%" : std::string());
    m_brightness->setVisible(brightness.isEnabled() && m_menuBar->isControlShown(MenuBar::Control::Brightness));
    layoutRow();
}

// The rates the kernel counts, with the reader running only while the control is on -
// a bar that shows no rates never opens /proc for them.
void MenuBarWindow::updateTraffic()
{
    const bool wanted = m_menuBar->isControlShown(MenuBar::Control::NetworkSpeed);
    if (wanted)
        m_speed->start();
    else
        m_speed->stop();
    const NetworkSpeed::Rate &rate = m_speed->rate();
    if (wanted && rate.known)
        m_traffic->setText("↓ " + NetworkSpeed::format(rate.down) + "   ↑ " + NetworkSpeed::format(rate.up));
    m_traffic->setVisible(wanted && rate.known);
    layoutRow();
}

// Which appearance the session is in, which is the answer the click asks for; the bar
// does not decide it, so the label follows the service's reply rather than the click.
void MenuBarWindow::updateTheme()
{
    m_theme->setLabel(tr(m_menuBar->darkMode() ? "Dark" : "Light"));
    layoutRow();
}

void MenuBarWindow::toggleBrightnessLevel()
{
    const bool lit = m_levelItem == Item::Brightness;
    closePopups();
    // A second click on the item's own popup is the way everything else on the bar
    // closes, and nothing was moved by the first one.
    if (lit || !m_levelPopup)
        return;
    m_levelPopup->presentLevel(Level::Display);
}

void MenuBarWindow::setDeviceUsage(std::unique_ptr<DeviceUsage> usage)
{
    m_deviceUsageChanged.reset();
    m_deviceUsage = std::move(usage);
    const auto update = [this] {
        const DeviceUsage *usage = m_deviceUsage.get();
        m_control->setIndicatorColor(usage && usage->camera()            ? std::optional<ui::Color>(ui::accent::green)
                                     : usage && usage->microphone()    ? std::optional<ui::Color>(ui::accent::orange)
                                     : usage && usage->systemAudio()   ? std::optional<ui::Color>(ui::accent::purple)
                                                                       : std::nullopt);
        layoutRow();
    };
    if (m_deviceUsage)
        m_deviceUsageChanged = m_deviceUsage->usesChanged.connect(update);
    update();
}

void MenuBarWindow::setRecording(bool recording)
{
    m_recording->setVisible(recording);
    layoutRow();
}

void MenuBarWindow::setAgentControl(bool active)
{
    m_agentControl->setVisible(active);
    layoutRow();
}

void MenuBarWindow::layoutRow()
{
    if (!m_clock)
        return;
    const auto preferred = [](ui::View *view, double width) {
        ui::LayoutHints hints;
        hints.preferredWidth = width;
        hints.fillHeight = true;
        if (view->layoutHints().preferredWidth != width || !view->layoutHints().fillHeight)
            view->setLayoutHints(hints);
    };
    preferred(m_recording, m_recording->preferredWidth());
    preferred(m_agentControl, m_agentControl->preferredWidth());
    // The status control covers both places an application puts its own mark in the
    // bar: the Mori status-item protocol and the StatusNotifier tray.
    const bool statusShown = m_menuBar->isControlShown(MenuBar::Control::Status);
    m_statusItems->setVisible(statusShown && m_statusItems->count() > 0);
    preferred(m_statusItems, m_statusItems->preferredWidth());
    m_tray->setVisible(statusShown && m_tray->count() > 0);
    preferred(m_tray, m_tray->preferredWidth());
    for (StatusIcon *icon : {m_volume, m_bluetooth, m_network, m_battery, m_control})
        preferred(icon, icon->preferredWidth());
    // The bell and the appearance are on the bar whenever their control is: unlike the
    // battery, the network and the backlight, nothing the machine can do takes them
    // away, so their visibility is the setting and nothing else.
    m_notifications->setVisible(m_menuBar->isControlShown(MenuBar::Control::Notifications));
    m_theme->setVisible(m_menuBar->isControlShown(MenuBar::Control::Theme));
    preferred(m_brightness, m_brightness->preferredWidth());
    preferred(m_notifications, m_notifications->preferredWidth());
    preferred(m_theme, m_theme->preferredWidth());
    preferred(m_traffic, m_traffic->preferredWidth());
    m_clock->setVisible(m_menuBar->isControlShown(MenuBar::Control::Clock));
    preferred(m_clock, m_clock->preferredWidth());
    m_root->requestLayout();
}

void MenuBarWindow::updateClock()
{
    const auto now = std::chrono::system_clock::now();
    const int64_t seconds = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
    const base::Locale locale(m_menuBar->timeLocale());
    m_clock->setText(locale.toString(base::DateTime::fromSecondsSinceEpoch(seconds), m_menuBar->timeFormat()));
    armClock();
}

void MenuBarWindow::armClock()
{
    if (m_clockFd < 0)
        return;
    timespec now {};
    clock_gettime(CLOCK_REALTIME, &now);
    const time_t period = clock_format::showsSeconds(m_menuBar->timeFormat()) ? 1 : 60;
    itimerspec spec {};
    spec.it_value.tv_sec = (now.tv_sec / period + 1) * period;
    timerfd_settime(m_clockFd, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &spec, nullptr);
}

void MenuBarWindow::addPanels(MenuBarPanels *panels)
{
    if (!panels || std::find(m_panels.begin(), m_panels.end(), panels) != m_panels.end())
        return;
    m_panels.push_back(panels);
    m_panelSubscriptions.push_back(panels->panelsChanged.connect([this] { updateChecked(); }));
    updateChecked();
}

void MenuBarWindow::removePanels(MenuBarPanels *panels)
{
    const auto it = std::find(m_panels.begin(), m_panels.end(), panels);
    if (it == m_panels.end())
        return;
    m_panelSubscriptions.erase(m_panelSubscriptions.begin() + (it - m_panels.begin()));
    m_panels.erase(it);
    updateChecked();
}

MenuBarPanels *MenuBarWindow::panelsFor(Panel panel) const
{
    for (MenuBarPanels *panels : m_panels) {
        if (panels->hasPanel(panel))
            return panels;
    }
    return nullptr;
}

BarItem *MenuBarWindow::itemFor(Panel panel) const
{
    switch (panel) {
    case Panel::ControlCenter:
        return m_control;
    case Panel::Network:
        return m_network;
    case Panel::Bluetooth:
        return m_bluetooth;
    case Panel::Volume:
        return m_volume;
    case Panel::Battery:
        return m_battery;
    case Panel::NotificationCenter:
        // The bell, when the bar shows one - it is the cell named for the panel. The
        // clock keeps opening it for a bar whose bell is switched off, which is what
        // 1.2 and 1.3 did and what their shell.conf files still ask for.
        if (m_notifications->isVisible())
            return m_notifications;
        return m_clock;
    }
    return nullptr;
}

void MenuBarWindow::updateChecked()
{
    for (Panel panel : {Panel::ControlCenter, Panel::Network, Panel::Bluetooth, Panel::Volume, Panel::Battery,
                        Panel::NotificationCenter}) {
        MenuBarPanels *panels = panelsFor(panel);
        const bool level = (panel == Panel::Volume && m_levelItem == Item::Sound)
                || (panel == Panel::ControlCenter && m_levelItem == Item::ControlCenter);
        itemFor(panel)->setChecked(level || (panels && panels->isOpen(panel)));
    }
    // The display level opens no panel of its own, so the item is lit only while the
    // popup it asked for is up.
    m_brightness->setChecked(m_levelItem == Item::Brightness);
}

void MenuBarWindow::setLevelPopup(MenuBarLevelPopup *popup)
{
    if (popup == m_levelPopup)
        return;
    if (m_levelPopup)
        m_levelPopup->setBarItems(nullptr);
    m_levelPopup = popup;
    if (m_levelPopup)
        m_levelPopup->setBarItems(this);
}

std::optional<base::Rect> MenuBarWindow::levelAnchor(Item item) const
{
    const StatusIcon *icon = item == Item::Sound     ? m_volume
                             : item == Item::Brightness ? m_brightness
                                                        : m_control;
    if (!icon || !icon->isVisible() || icon->geometry().width <= 0)
        return std::nullopt;
    const ui::PointF origin = icon->mapToWindow({0, 0});
    return base::Rect(int(std::lround(origin.x)), int(std::lround(origin.y)),
                      int(std::lround(icon->geometry().width)), int(std::lround(icon->geometry().height)));
}

bool MenuBarWindow::showsLevelControls(Level level) const
{
    const auto open = [this](Panel panel) {
        const MenuBarPanels *panels = panelsFor(panel);
        return panels && panels->isOpen(panel);
    };
    return open(Panel::ControlCenter) || (level == Level::Volume && open(Panel::Volume));
}

void MenuBarWindow::showLevel(std::optional<Item> item)
{
    if (item == m_levelItem)
        return;
    m_levelItem = item;
    updateChecked();
}

void MenuBarWindow::togglePanel(Panel panel)
{
    MenuBarPanels *panels = panelsFor(panel);
    if (!panels)
        return;
    const bool wasOpen = panels->isOpen(panel);
    closePopups();
    if (wasOpen)
        return;
    BarItem *item = itemFor(panel);
    const ui::PointF origin = item->mapToWindow({0, 0});
    const base::Rect anchor(int(std::lround(origin.x)), int(std::lround(origin.y)),
                            int(std::lround(item->geometry().width)), int(std::lround(item->geometry().height)));
    panels->openPanel(panel, m_window.get(), anchor);
}

void MenuBarWindow::closePanels()
{
    for (MenuBarPanels *panels : m_panels)
        panels->closePanels();
}

void MenuBarWindow::toggleControlMenu(StatusIcon *icon, MenuBar::Control control)
{
    const bool wasOpen = m_controlMenu && m_controlMenu->isOpen() && m_controlMenuIcon == icon;
    closePopups();
    if (wasOpen)
        return;

    // The previous menu goes on the next loop turn: it may be closing.
    if (m_controlMenu) {
        m_controlMenu->onClosed = nullptr;
        core::mainLoop()->post([menu = std::shared_ptr<ui::Menu>(std::move(m_controlMenu))] {});
    }
    m_controlMenu = std::make_unique<ui::Menu>();
    ui::Menu &menu = *m_controlMenu;
    if (control == MenuBar::Control::Battery) {
        Battery &battery = m_menuBar->battery();
        const size_t percentage = menu.addItem(tr("Show Percentage"),
                                               [&battery] { battery.setShowPercentage(!battery.showPercentage()); });
        menu.setItemChecked(percentage, battery.showPercentage());
        menu.addSeparator();
    }
    menu.addItem(tr("Remove"), [menuBar = m_menuBar.get(), control] { menuBar->setControlShown(control, false); });
    menu.onClosed = [this] {
        if (StatusIcon *icon = std::exchange(m_controlMenuIcon, nullptr))
            icon->setContextMenuPressed(false);
    };

    m_controlMenuIcon = icon;
    icon->setContextMenuPressed(true);
    menu.setAvailableGeometry(availableGeometry());
    // One number for the bar and everything that hangs from it, at either end: this menu
    // is drawn by the toolkit, which is asked here for the radius Settings ▸ Menu chose.
    if (const std::optional<int> radius = menuCornerRadius())
        menu.setCornerRadius(double(*radius));
    const ui::PointF below = icon->mapToWindow({icon->leftInset(),
                                                 icon->geometry().height + MenuBarMetrics::kMenuGap});
    menu.popupAt(icon->window(), below);
}

void MenuBarWindow::closeControlMenu()
{
    if (m_controlMenu && m_controlMenu->isOpen())
        m_controlMenu->close();
}

void MenuBarWindow::closePopups()
{
    if (m_levelPopup)
        m_levelPopup->dismiss();
    closePanels();
    closeControlMenu();
    if (m_appMenus)
        m_appMenus->closeMenu();
    m_tray->closeMenu();
}

MenuBarAppMenusHost MenuBarWindow::appMenusHost()
{
    MenuBarAppMenusHost host;
    host.bar = this;
    host.menuBar = m_menuBar.get();
    host.closePanels = [this] {
        closePanels();
        closeControlMenu();
    };
    host.closeTrayMenu = [this] { m_tray->closeMenu(); };
    host.availableGeometry = [this] { return availableGeometry(); };
    return host;
}

void MenuBarWindow::setAppMenus(std::unique_ptr<MenuBarAppMenus> appMenus)
{
    if (m_appMenus) {
        m_appMenus->closeMenu();
        m_appMenus->setVisible(false);
        std::shared_ptr<ui::View> retired(m_menuSlot->takeChild(m_appMenus));
        core::mainLoop()->post([retired] {});
        m_appMenus = nullptr;
    }
    if (!appMenus)
        return;
    m_appMenus = appMenus.get();
    m_menuSlot->addChild(std::move(appMenus));
    m_appMenus->barChanged();
    m_menuSlot->requestLayout();
}

ui::RectF MenuBarWindow::availableGeometry() const
{
    const Shell::Output *output = m_shell->output(m_window->outputName());
    if (!output)
        return {};
    // The bar spans the whole output width, so only a top or bottom dock limits its menus.
    const base::Rect area = m_shell->workArea(*output);
    const base::Rect bounds = output->bounds;
    const base::Point origin = m_window->geometry().topLeft();
    return {double(bounds.x() - origin.x()), double(area.y() - origin.y()), double(bounds.width()),
            double(area.height())};
}

} // namespace cutefish::shell
