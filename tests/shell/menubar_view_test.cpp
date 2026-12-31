// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <thread>

#include <linux/input-event-codes.h>

#include <gtest/gtest.h>

#include "compositor/compositor.h"
#include "compositor/menu_model.h"
#include "compositor/surface.h"
#include "dbus_test_client.h"
#include "fake_renderer.h"
#include "input/input_manager.h"
#include "input/seat.h"
#include "loop_test_util.h"
#include "scene/node.h"
#include "scene/scene.h"
#include "render/renderer.h"
#include "shell/shell.h"
#include "shell/shell_data.h"
#include "shell/shell_style.h"
#include "shell/shell_window.h"
#include "shell/menubar/bar_item.h"
#include "shell/menubar/battery.h"
#include "shell/menubar/menu_popup.h"
#include "shell/menubar/device_usage.h"
#include "shell/menubar/menu_bar.h"
#include "shell/menubar/menu_bar_backdrop.h"
#include "shell/wallpaper/wallpaper.h"
#include "shell/menubar/menu_bar_window.h"
#include "shell/menubar/menubar_metrics.h"
#include "shell/menubar/network_speed.h"
#include "shell/menubar/status_icon.h"
#include "shell/menubar/status_items_view.h"
#include "shell/menubar/system_tray_view.h"
#include "shell_test_util.h"
#include "shm_test_util.h"
#include "menubar_fakes.h"
#include "temporary_directory.h"
#include "ui/bitmap.h"
#include "ui/embedded_window.h"
#include "ui/menu.h"
#include "ui/theme.h"
#include "wm/status_items.h"
#include "wm/window.h"
#include "wm/window_manager.h"
#include "wm/window_visual_controller.h"

using namespace cutefish;
namespace dbus = base::dbus;
using Panel = shell::MenuBarPanels::Panel;

namespace {

input::Timestamp at(int ms)
{
    return input::Timestamp(std::chrono::milliseconds(ms));
}

const base::Rect kOutput(0, 0, 1440, 960);

dbus::Connection *sessionBus()
{
    return dbus::Connection::session(core::mainLoop());
}

class FakeIndicators final : public shell::MenuBarIndicators
{
public:
    Audio audio() const override { return m_audio; }
    Network network() const override { return m_network; }
    Bluetooth bluetooth() const override { return m_bluetooth; }

    Audio m_audio;
    Network m_network;
    Bluetooth m_bluetooth;
};

class FakePanels final : public shell::MenuBarPanels
{
public:
    bool hasPanel(Panel panel) const override
    {
        return panel != Panel::NotificationCenter || m_supportsCentre;
    }

    void openPanel(Panel panel, shell::ShellWindow *bar, const base::Rect &anchor) override
    {
        opened.push_back(panel);
        m_open = panel;
        m_isOpen = true;
        lastBar = bar;
        lastAnchor = anchor;
        panelsChanged();
    }

    void closePanels() override
    {
        ++closes;
        if (!m_isOpen)
            return;
        m_isOpen = false;
        panelsChanged();
    }

    bool isOpen(Panel panel) const override { return m_isOpen && m_open == panel; }

    std::vector<Panel> opened;
    int closes = 0;
    shell::ShellWindow *lastBar = nullptr;
    base::Rect lastAnchor;
    // Whether this is the notification centre's owner, which the real one is and the
    // bar's other panels' owner is not.
    bool m_supportsCentre = false;

private:
    Panel m_open = Panel::ControlCenter;
    bool m_isOpen = false;
};

class MenuBarViewTest : public testing::Test
{
protected:
    scene::Scene scene;
    scene::Node *surfaceContainer = scene.root()->addChild(std::make_unique<scene::Node>("surfaces"));
    compositor::Compositor compositor {surfaceContainer};
    testsupport::FakeRenderer renderer;
    input::Seat seat {&compositor};
    input::InputManager input {&seat};
    wm::WindowManager manager {&compositor, &seat};
    test::TemporaryDirectory directory;
    std::unique_ptr<shell::Shell> shell;
    shell::MenuBarWindow *bar = nullptr;
    int time = 1000;

    void SetUp() override
    {
        shell::setShellDataDirectoryForTesting(CUTEFISH_SOURCE_DIR "/data/shell");
        scene.setSize(kOutput.size());
        manager.setOutputBounds(kOutput);
        input.setBounds(kOutput.size());
        input.setEventSink(&manager);
        shell::ShellEnvironment environment {&compositor, &manager, &seat};
        environment.servicesSettings = directory.filePath("services.conf");
        shell = std::make_unique<shell::Shell>(environment);
        auto apps = std::make_unique<test::FakeApplications>();
        apps->scan();
        shell->setApplications(std::move(apps));
        shell->setTaskWindows(std::make_unique<test::FakeTaskWindows>());
        directory.write("shell.conf", "");
        auto backend = std::make_unique<shell::MenuBar>(sessionBus(), dbus::Connection::system(core::mainLoop()),
                                                        &shell->tasks(), directory.filePath("shell.conf"));
        bar = shell->addComponent(std::make_unique<shell::MenuBarWindow>(shell.get(), std::move(backend)));
        frame();
    }

    void TearDown() override
    {
        shell.reset();
        seat.shutdown();
    }

    void frame() { compositor.updateTextures(renderer); }

    void move(double x, double y)
    {
        input.onPointerMotionAbsolute(at(time += 20), {x, y});
        frame();
    }

    void key(uint32_t code)
    {
        input.onKey(at(time += 20), code, true);
        input.onKey(at(time += 20), code, false);
        frame();
    }

    void click(double x, double y, uint32_t button = BTN_LEFT)
    {
        move(x, y);
        input.onPointerButton(at(time += 20), button, true);
        input.onPointerButton(at(time += 20), button, false);
        frame();
    }

    static ui::RectF onScreen(const ui::View *view)
    {
        const ui::PointF origin = view->mapToWindow({0, 0});
        return {origin.x, origin.y, view->geometry().width, view->geometry().height};
    }
};

} // namespace

TEST_F(MenuBarViewTest, TheBarIsAPanelAlongThePrimaryOutputsTop)
{
    wm::Window *window = bar->window()->wmWindow();
    ASSERT_NE(nullptr, window);
    EXPECT_EQ(wm::WindowRole::Panel, window->role());
    EXPECT_EQ(wm::FocusPolicy::NoFocus, window->focusPolicy());
    EXPECT_EQ(base::Rect(0, 0, 1440, 32), window->bounds());
    EXPECT_EQ(base::Rect(0, 32, 1440, 928), shell->workArea(*shell->output({})));

    manager.setOutputBounds({0, 0, 1280, 800});
    test::runFor(std::chrono::milliseconds(20));
    frame();
    EXPECT_EQ(base::Rect(0, 0, 1280, 32), bar->window()->wmWindow()->bounds());
}

TEST_F(MenuBarViewTest, ItemsAbutTheEdgeAndEachOther)
{
    const ui::RectF clock = onScreen(bar->clock());
    EXPECT_NEAR(1440, clock.x + clock.width, 1);
    EXPECT_DOUBLE_EQ(32, clock.height);
    // 6 + text + 12 + 12.
    EXPECT_GT(clock.width, 30);

    // The control centre's icon: 12 + 16 + 12, right before the clock.
    const ui::RectF control = onScreen(bar->controlIcon());
    EXPECT_DOUBLE_EQ(40, control.width);
    EXPECT_DOUBLE_EQ(clock.x, control.x + control.width);
    EXPECT_EQ(shell::shellDataFile("menubar/light/control.svg").empty(), false);

    // A pointer over an item that answers it lights the item, faintly; being on
    // is stronger than being hovered, and both are the same plate.
    using Plate = shell::BarItem::Plate;
    move(control.x + 20, 16);
    EXPECT_TRUE(bar->controlIcon()->isHovered());
    EXPECT_EQ(Plate::Hovered, bar->controlIcon()->plateState());
    EXPECT_EQ(16, bar->controlIcon()->plateColor().a);
    bar->controlIcon()->setChecked(true);
    EXPECT_EQ(Plate::Active, bar->controlIcon()->plateState());
    EXPECT_TRUE(bar->controlIcon()->isPlateShown());
    const ui::RectF plate = bar->controlIcon()->plateRect();
    EXPECT_DOUBLE_EQ(3, plate.x);
    EXPECT_DOUBLE_EQ(34, plate.width);
    EXPECT_DOUBLE_EQ(4, plate.y);
    EXPECT_DOUBLE_EQ(24, plate.height);
    EXPECT_FALSE(bar->lightContents());
    EXPECT_EQ(26, bar->controlIcon()->plateColor().a);
    EXPECT_EQ(0, bar->controlIcon()->plateColor().r);
    bar->controlIcon()->setChecked(false);

    EXPECT_FALSE(bar->volumeIcon()->isVisible());
    EXPECT_FALSE(bar->networkIcon()->isVisible());
    EXPECT_EQ(bar->menuBar().battery().isAvailable(), bar->batteryIcon()->isVisible());
}

TEST_F(MenuBarViewTest, APlateAnswersThePointerAndOnlyAnOpenItemIsLitFully)
{
    using Plate = shell::BarItem::Plate;
    FakePanels panels;
    bar->addPanels(&panels);
    frame();
    const ui::RectF control = onScreen(bar->controlIcon());
    const double x = control.x + control.width / 2;

    EXPECT_FALSE(bar->controlIcon()->isPlateShown());
    move(x, 16);
    const ui::Color hovered = bar->controlIcon()->plateColor();
    const ui::RectF hoveredPlate = bar->controlIcon()->plateRect();
    EXPECT_EQ(Plate::Hovered, bar->controlIcon()->plateState());
    EXPECT_EQ(shell::MenuBarMetrics::hoverAlpha(false), int(hovered.a));

    // A press is the moment before the panel is, so it is already lit fully.
    input.onPointerButton(at(time += 20), BTN_LEFT, true);
    frame();
    EXPECT_EQ(Plate::Active, bar->controlIcon()->plateState());
    EXPECT_EQ(shell::MenuBarMetrics::plateAlpha(false), int(bar->controlIcon()->plateColor().a));
    EXPECT_EQ(hoveredPlate, bar->controlIcon()->plateRect());

    input.onPointerButton(at(time += 20), BTN_LEFT, false);
    frame();
    ASSERT_EQ(1u, panels.opened.size());
    EXPECT_TRUE(bar->controlIcon()->isChecked());
    EXPECT_EQ(Plate::Active, bar->controlIcon()->plateState());

    // Away from the bar entirely: nothing stays lit once the panel is closed.
    click(x, 16);
    move(700, 400);
    EXPECT_FALSE(bar->controlIcon()->isHovered());
    EXPECT_FALSE(bar->controlIcon()->isPlateShown());
    bar->removePanels(&panels);
}

TEST_F(MenuBarViewTest, TheBarKeepsItsMeasureAtEverySizeItSpans)
{
    const std::vector<base::Rect> sizes {base::Rect(0, 0, 1280, 800), kOutput, base::Rect(0, 0, 1920, 1080),
                                         base::Rect(0, 0, 2560, 1440)};
    for (const base::Rect &bounds : sizes) {
        manager.setOutputBounds(bounds);
        test::runFor(std::chrono::milliseconds(20));
        frame();
        const std::string where = std::to_string(bounds.width()) + "x" + std::to_string(bounds.height());
        // The band: one height, spanning the output, and the same amount given
        // back to the desktop below it.
        EXPECT_EQ(base::Rect(bounds.x(), bounds.y(), bounds.width(), shell::MenuBarMetrics::kHeight),
                  bar->window()->geometry()) << where;
        const shell::Shell::Output *output = shell->output({});
        ASSERT_NE(nullptr, output) << where;
        EXPECT_EQ(shell::MenuBarMetrics::kHeight, shell->workArea(*output).y()) << where;

        // The cells: the clock at one edge. The Bloom at the other belongs to the
        // app menus component, which this suite runs without, and is measured in
        // app_menus_test.cpp.
        const ui::RectF clock = onScreen(bar->clock());
        EXPECT_NEAR(double(bounds.right()), clock.x + clock.width, 1) << where;
        EXPECT_DOUBLE_EQ(shell::MenuBarMetrics::kHeight, clock.height) << where;

        // A plate is inset from the band by the same amount top and bottom, and
        // stays inside its own cell however wide that cell is.
        bar->clock()->setChecked(true);
        frame();
        const ui::RectF plate = bar->clock()->plateRect();
        EXPECT_DOUBLE_EQ(shell::MenuBarMetrics::plateHeight(shell::MenuBarMetrics::kHeight), plate.height)
                << where;
        EXPECT_DOUBLE_EQ((clock.height - plate.height) / 2, plate.y) << where;
        EXPECT_GT(plate.width, 0) << where;
        EXPECT_LE(plate.x + plate.width, clock.width) << where;
        bar->clock()->setChecked(false);
    }
}

TEST_F(MenuBarViewTest, AnUnchangedClockDrawsNoFrame)
{
    // Not across a minute's end.
    if (std::time(nullptr) % 60 >= 58)
        std::this_thread::sleep_for(std::chrono::seconds(3));
    bar->updateClock();
    frame();

    const ui::FrameStatistics &statistics = bar->window()->window()->frameStatistics();
    const uint64_t rendered = statistics.rendered;
    bar->updateClock();
    frame();
    EXPECT_EQ(rendered, statistics.rendered);
    // Over the empty menu slot at the bar's left, where no item is: a bare move
    // lights nothing and repaints nothing. The Bloom that lives there now is a real
    // item, and app_menus_test.cpp is where it is measured.
    move(shell::MenuBarMetrics::kEdgeMargin + 4, 16);
    EXPECT_EQ(rendered, statistics.rendered);

    bar->clock()->setChecked(true);
    frame();
    EXPECT_GT(statistics.rendered, rendered);
}

TEST_F(MenuBarViewTest, IndicatorsPickTheIcons)
{
    FakeIndicators indicators;
    indicators.m_audio = {true, false, 0.5};
    indicators.m_network = {true, true, false, "Home", "network-wireless-connected-66"};
    bar->setIndicators(&indicators);
    frame();
    EXPECT_TRUE(bar->volumeIcon()->isVisible());
    EXPECT_EQ("audio-volume-medium-symbolic", bar->volumeIcon()->iconName());
    EXPECT_EQ("network-wireless-connected-66", bar->networkIcon()->glyph());

    indicators.m_audio = {true, false, 0.2};
    indicators.m_network = {true, true, false, "", ""};
    indicators.changed();
    EXPECT_EQ("audio-volume-low-symbolic", bar->volumeIcon()->iconName());
    EXPECT_EQ("network-wireless-connected-00", bar->networkIcon()->glyph());

    indicators.m_audio = {true, true, 0.9};
    indicators.m_network = {true, false, false, "", ""};
    indicators.changed();
    EXPECT_EQ("audio-volume-muted-symbolic", bar->volumeIcon()->iconName());
    EXPECT_EQ("network-wireless-disabled", bar->networkIcon()->glyph());

    indicators.m_audio = {true, false, 0.9};
    indicators.m_network = {true, true, true, "", ""};
    indicators.changed();
    EXPECT_EQ("audio-volume-high-symbolic", bar->volumeIcon()->iconName());
    EXPECT_EQ("network-wireless-hotspot", bar->networkIcon()->glyph());

    indicators.m_network = {true, true, false, "Home", "network-wireless-connected-66", true};
    indicators.changed();
    EXPECT_EQ("network-wired-symbolic", bar->networkIcon()->iconName());
    EXPECT_TRUE(bar->networkIcon()->glyph().empty());

    indicators.m_network = {false, false, false, "", "", true};
    indicators.changed();
    EXPECT_TRUE(bar->networkIcon()->isVisible());
    EXPECT_EQ("network-wired-symbolic", bar->networkIcon()->iconName());

    indicators.m_network = {true, true, false, "Home", "network-wireless-connected-66"};
    indicators.changed();
    EXPECT_EQ("network-wireless-connected-66", bar->networkIcon()->glyph());

    bar->setDeviceUsage(std::make_unique<shell::DeviceUsage>(nullptr, nullptr, nullptr));
    bar->deviceUsage()->setUsesForTesting({{shell::DeviceUse::Microphone, 42, {}, "recorder"}});
    frame();
    EXPECT_DOUBLE_EQ(12 + 16 + 6 + 6 + 12, onScreen(bar->controlIcon()).width);
    ASSERT_EQ(1u, bar->deviceUsage()->applications().size());
    EXPECT_EQ("recorder", bar->deviceUsage()->applications().front().name);
    EXPECT_TRUE(bar->deviceUsage()->applications().front().microphone);

    bar->menuBar().setControlShown(shell::MenuBar::Control::Network, false);
    bar->menuBar().setControlShown(shell::MenuBar::Control::Sound, false);
    bar->menuBar().setControlShown(shell::MenuBar::Control::Battery, false);
    EXPECT_FALSE(bar->volumeIcon()->isVisible());
    EXPECT_FALSE(bar->networkIcon()->isVisible());
    EXPECT_FALSE(bar->batteryIcon()->isVisible());
    bar->menuBar().setControlShown(shell::MenuBar::Control::Network, true);
    bar->menuBar().setControlShown(shell::MenuBar::Control::Sound, true);
    EXPECT_TRUE(bar->volumeIcon()->isVisible());
    EXPECT_TRUE(bar->networkIcon()->isVisible());

    indicators.m_bluetooth = {true, false};
    indicators.changed();
    EXPECT_FALSE(bar->bluetoothIcon()->isVisible());
    bar->menuBar().setControlShown(shell::MenuBar::Control::Bluetooth, true);
    EXPECT_TRUE(bar->bluetoothIcon()->isVisible());
    EXPECT_EQ("bluetooth-disabled-symbolic", bar->bluetoothIcon()->iconName());
    indicators.m_bluetooth.enabled = true;
    indicators.changed();
    EXPECT_EQ("bluetooth-symbolic", bar->bluetoothIcon()->iconName());
    indicators.m_bluetooth.available = false;
    indicators.changed();
    EXPECT_FALSE(bar->bluetoothIcon()->isVisible());

    indicators.m_network.wirelessHwEnabled = false;
    indicators.m_audio.hasSink = false;
    indicators.changed();
    EXPECT_FALSE(bar->volumeIcon()->isVisible());
    EXPECT_FALSE(bar->networkIcon()->isVisible());
    bar->setIndicators(nullptr);
}

TEST_F(MenuBarViewTest, ARightClickOnAControlOffersToRemoveIt)
{
    FakePanels panels;
    bar->addPanels(&panels);
    FakeIndicators indicators;
    indicators.m_audio = {true, false, 0.5};
    indicators.m_network = {true, true, false, "", ""};
    bar->setIndicators(&indicators);
    frame();
    ASSERT_TRUE(bar->networkIcon()->isVisible());

    const ui::RectF network = onScreen(bar->networkIcon());
    click(network.x + network.width / 2, 16, BTN_RIGHT);
    ASSERT_NE(nullptr, bar->controlMenu());
    EXPECT_TRUE(bar->controlMenu()->isOpen());
    EXPECT_TRUE(bar->networkIcon()->isPlateShown());
    EXPECT_FALSE(bar->panelOpen());
    EXPECT_TRUE(panels.opened.empty());

    click(network.x + network.width / 2, 16, BTN_RIGHT);
    EXPECT_FALSE(bar->controlMenu()->isOpen());
    // The menu is gone, so the item is no longer on - though the pointer is
    // still on it, which keeps the fainter plate.
    EXPECT_NE(shell::BarItem::Plate::Active, bar->networkIcon()->plateState());
    EXPECT_EQ(shell::BarItem::Plate::Hovered, bar->networkIcon()->plateState());
    move(700, 400);
    EXPECT_FALSE(bar->networkIcon()->isPlateShown());

    click(network.x + network.width / 2, 16, BTN_RIGHT);
    ASSERT_TRUE(bar->controlMenu()->isOpen());
    key(KEY_DOWN);
    key(KEY_ENTER);
    EXPECT_FALSE(bar->controlMenu()->isOpen());
    EXPECT_FALSE(bar->menuBar().isControlShown(shell::MenuBar::Control::Network));
    EXPECT_FALSE(bar->networkIcon()->isVisible());

    ASSERT_FALSE(bar->menuBar().battery().showPercentage());
    bar->batteryIcon()->setVisible(true);
    frame();
    const ui::RectF battery = onScreen(bar->batteryIcon());
    click(battery.x + battery.width / 2, 16, BTN_RIGHT);
    ASSERT_TRUE(bar->controlMenu()->isOpen());
    key(KEY_DOWN);
    key(KEY_ENTER);
    EXPECT_TRUE(bar->menuBar().battery().showPercentage());
    EXPECT_TRUE(bar->menuBar().isControlShown(shell::MenuBar::Control::Battery));

    const ui::RectF control = onScreen(bar->controlIcon());
    click(control.x + 20, 16, BTN_RIGHT);
    EXPECT_FALSE(bar->controlMenu()->isOpen());
    EXPECT_EQ(std::vector<Panel> {Panel::ControlCenter}, panels.opened);

    bar->setIndicators(nullptr);
    bar->removePanels(&panels);
}

TEST_F(MenuBarViewTest, AnIconTogglesItsPanelUnderItsPlate)
{
    FakePanels panels;
    bar->addPanels(&panels);
    // This is the bar with its band turned off: what is lit is a plate, so the plate is
    // the surface's one glass. With the band on - 1.4's unset default - the whole strip
    // is the glass and no plate asks for one, which its own test says.
    bar->menuBar().setBackgroundShown(false);
    frame();
    const ui::RectF control = onScreen(bar->controlIcon());
    click(control.x + 20, 16);
    ASSERT_EQ(1u, panels.opened.size());
    EXPECT_EQ(Panel::ControlCenter, panels.opened.front());
    EXPECT_EQ(bar->window(), panels.lastBar);
    EXPECT_EQ(int(control.x), panels.lastAnchor.x());
    EXPECT_EQ(32, panels.lastAnchor.height());
    EXPECT_TRUE(bar->controlIcon()->isChecked());
    EXPECT_TRUE(bar->panelOpen());

    const compositor::Surface *surface = bar->window()->surface();
    const auto blurBehind = [&](const shell::BarItem *item) {
        const ui::RectF plate = item->plateRect();
        const ui::PointF origin = item->mapToWindow({plate.x, plate.y});
        const int left = int(std::floor(origin.x));
        return base::Rect(left, 4, int(std::ceil(origin.x + plate.width)) - left, 24);
    };
    EXPECT_EQ(blurBehind(bar->controlIcon()), surface->backgroundBlurRect());
    EXPECT_EQ(8, surface->backgroundBlurRadius());
    // A lit plate is a lens, not a frosted pill: the bar's material, fitted to 24 px of
    // plate, so the bend cannot be wider than half of what carries it.
    EXPECT_TRUE(surface->glass().enabled);
    EXPECT_FLOAT_EQ(shell::glassFixed(shell::MenuBarMetrics::kGlassBlurSigma), surface->glass().blurSigma);
    EXPECT_FLOAT_EQ(shell::glassFixed(12), surface->glass().bevel);
    EXPECT_FLOAT_EQ(shell::glassFixed(shell::MenuBarMetrics::kGlassSaturation), surface->glass().saturation);
    EXPECT_GT(surface->glass().tintAlpha, 0);
    EXPECT_FALSE(surface->backgroundBlurShape().isEmpty());
    EXPECT_FALSE(wm::WindowVisualController::evaluate(*bar->window()->wmWindow()).drawOutline);

    const ui::RectF clock = onScreen(bar->clock());

    click(control.x + 20, 16);
    EXPECT_EQ(1u, panels.opened.size());
    EXPECT_FALSE(bar->controlIcon()->isChecked());
    EXPECT_FALSE(bar->panelOpen());

    // The panel went down with the second click, but the pointer is still on the
    // icon: the plate stays, at hover's strength, and so does the blur under it.
    EXPECT_EQ(shell::BarItem::Plate::Hovered, bar->controlIcon()->plateState());
    EXPECT_EQ(blurBehind(bar->controlIcon()), surface->backgroundBlurRect());
    move(clock.x + 20, 16);
    EXPECT_FALSE(bar->controlIcon()->isPlateShown());
    EXPECT_EQ(shell::BarItem::Plate::Hovered, bar->clock()->plateState());
    EXPECT_EQ(blurBehind(bar->clock()), surface->backgroundBlurRect());
    // Over the menu slot, which holds no item here: nothing is lit and nothing
    // is blurred.
    move(700, 16);
    EXPECT_FALSE(bar->clock()->isPlateShown());
    EXPECT_TRUE(surface->backgroundBlurRect().isEmpty());

    click(clock.x + 20, 16);
    EXPECT_EQ(1u, panels.opened.size());
    bar->removePanels(&panels);
}

TEST_F(MenuBarViewTest, ThePictureBehindTheBarPicksItsColours)
{
    using Backdrop = shell::MenuBarBackdrop;
    Backdrop::Sample sample;
    sample.valid = true;
    sample.red = sample.green = sample.blue = 20;
    Backdrop::Style style = Backdrop::styleForSample(sample);
    EXPECT_TRUE(style.useLightForeground);
    EXPECT_FALSE(style.gradientVisible);
    sample.red = sample.green = sample.blue = 170;
    style = Backdrop::styleForSample(sample);
    EXPECT_FALSE(style.useLightForeground);
    EXPECT_TRUE(style.gradientVisible);
    EXPECT_EQ(115, style.gradientColor.a);
    sample.detail = 9;
    sample.red = sample.green = sample.blue = 150;
    style = Backdrop::styleForSample(sample);
    EXPECT_TRUE(style.useLightForeground);
    EXPECT_TRUE(style.gradientVisible);
    EXPECT_EQ(77, style.gradientColor.a);

    ui::Bitmap stripes(512, 64, ui::Bitmap::Format::Argb32Premultiplied);
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 512; ++x)
            stripes.setPixel(x, y, y < 32 ? 0xff102030u : 0xffffffffu);
    }
    const Backdrop::Sample flat = Backdrop::sampleImage(stripes, 32);
    EXPECT_TRUE(flat.valid);
    EXPECT_NEAR(0x10, flat.red, 0.5);
    EXPECT_NEAR(0x30, flat.blue, 0.5);
    EXPECT_NEAR(0, flat.detail, 1e-9);

    bar->backdrop().setColor(ui::Color::rgb(0x101820));
    EXPECT_TRUE(bar->lightContents());
    EXPECT_EQ(ui::Color::rgb(0xFFFFFF), bar->textColor());
    ui::Bitmap light(64, 64, ui::Bitmap::Format::Argb32Premultiplied);
    light.fill(0xfff0f0f0u);
    ASSERT_TRUE(light.savePng(directory.filePath("light.png")));
    auto *wallpaper = shell->addComponent(std::make_unique<shell::Wallpaper>(shell.get(), directory.filePath("cache")));
    shell::Wallpaper::Background background;
    background.path = directory.filePath("light.png");
    wallpaper->setBackground(background);
    bar->setWallpaper(wallpaper);
    EXPECT_TRUE(test::runUntil([&] { return !bar->lightContents(); }));
    EXPECT_EQ((ui::Color {0, 0, 0, 217}), bar->textColor());
    EXPECT_EQ(ui::Color::rgb(0x000000), bar->menuTextColor());
    bar->setWallpaper(nullptr);
    bar->backdrop().setUnavailable();
    EXPECT_FALSE(bar->backdrop().isValid());

    render::setOpaqueBackdrop(render::Color {0.9f, 0.9f, 0.9f, 1});
    bar->backdrop().setColor(ui::Color::rgb(0x203040));
    EXPECT_EQ(ui::Color::rgb(0xDADADA), bar->fill());
    EXPECT_FALSE(bar->lightContents());
    render::setOpaqueBackdrop(std::nullopt);
    bar->backdrop().setColor(ui::Color::rgb(0xAAAAAA));
    // Back to the band, which is glass: the mean colour is what the ink is judged
    // against, and it lies at the veil's own strength rather than the shipped 0.6.
    EXPECT_EQ(ui::Color::rgb(0xAAAAAA).withAlpha(shell::MenuBarMetrics::kGlassVeilAlpha), bar->fill());
    EXPECT_TRUE(bar->window()->surface()->glass().enabled);
    bar->backdrop().setUnavailable();
}

TEST_F(MenuBarViewTest, ItsBackgroundTakesTheWallpapersMeanColour)
{
    compositor::Surface *surface = bar->window()->surface();
    // An unconfigured 1.4 bar shows its band, and the band is one piece of glass over
    // the whole strip: the surface's blur is the bar's own rect - square-cornered, since
    // the band is as wide as the desktop - extended past the screen's top edge so the
    // lens has something beside it to bend and carries no rim along an edge no one sees.
    ASSERT_TRUE(bar->menuBar().isBackgroundShown());
    EXPECT_TRUE(surface->glass().enabled);
    EXPECT_EQ(base::Rect(0, -14, bar->window()->geometry().width(), shell::MenuBarMetrics::kHeight + 14),
              surface->backgroundBlurRect());
    EXPECT_EQ(0, surface->backgroundBlurRadius());
    // A 32 px band keeps the shell's own 14 px bevel; only a narrower surface is cut.
    EXPECT_FLOAT_EQ(shell::glassFixed(14), surface->glass().bevel);
    EXPECT_FLOAT_EQ(shell::glassFixed(shell::MenuBarMetrics::kGlassDepth), surface->glass().depth);

    // The veil the band keeps of the wallpaper is lighter than the shipped 0.6: a lens
    // darkens what it bends and its tint is the band's colour, so 0.6 over both would
    // leave the wallpaper nothing to show through.
    bar->backdrop().setColor(ui::Color::rgb(0x9CC8E2));
    EXPECT_EQ(ui::Color::rgb(0x9CC8E2).withAlpha(shell::MenuBarMetrics::kGlassVeilAlpha), bar->fill());
    EXPECT_FALSE(bar->lightContents());
    bar->backdrop().setColor(ui::Color::rgb(0x203040));
    EXPECT_EQ(ui::Color::rgb(0x203040).withAlpha(shell::MenuBarMetrics::kGlassVeilAlpha), bar->fill());
    EXPECT_TRUE(bar->lightContents());

    // Reduce Transparency asks for no glass at all and the bar draws the solid grounds
    // it always drew, at the shipped strength: the setting is a request to stop blending.
    render::setOpaqueBackdrop(render::Color {0.9f, 0.9f, 0.9f, 1});
    bar->backdrop().setColor(ui::Color::rgb(0x203041));
    EXPECT_EQ(ui::Color::rgb(0xDADADA), bar->fill());
    EXPECT_FALSE(surface->glass().enabled);
    EXPECT_EQ(base::Rect(0, 0, bar->window()->geometry().width(), shell::MenuBarMetrics::kHeight),
              surface->backgroundBlurRect());
    render::setOpaqueBackdrop(std::nullopt);

    // And a bar whose band was switched off keeps the row of cells 1.2 and 1.3 drew:
    // nothing blurred at all until a plate is lit, which is then its own lens.
    bar->menuBar().setBackgroundShown(false);
    EXPECT_EQ((ui::Color {0, 0, 0, 0}), bar->fill());
    EXPECT_TRUE(surface->backgroundBlurRect().isEmpty());
    bar->backdrop().setUnavailable();
}

TEST_F(MenuBarViewTest, TrayItemsSitRightToLeftAndTakeClicks)
{
    ASSERT_TRUE(bar->menuBar().registerServices());
    test::DBusTestClient application;
    test::FakeTrayItem item(application.connection.get());
    item.menuPath = "/MenuBar";
    item.iconName = "no-such-icon-anywhere";
    test::FakeMenuExporter exporter(application.connection.get(), "/MenuBar");
    exporter.layouts[0] = test::layout(0, {},
                                       {test::layout(1, {{"label", dbus::Variant(std::string("_Open"))}}),
                                        test::layout(2, {{"type", dbus::Variant(std::string("separator"))}}),
                                        test::layout(3, {{"label", dbus::Variant(std::string("_Quit"))}})});
    application.call("org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher", "org.kde.StatusNotifierWatcher",
                     "RegisterStatusNotifierItem", std::string("/StatusNotifierItem"));
    ASSERT_TRUE(test::runUntil([&] { return bar->tray()->count() == 1; }));
    frame();

    shell::TrayItemView *view = bar->tray()->item(0);
    const ui::RectF slot = onScreen(view);
    EXPECT_DOUBLE_EQ(40, slot.width);
    const ui::RectF tray = onScreen(bar->tray());
    EXPECT_DOUBLE_EQ(tray.x + tray.width, slot.x + slot.width);

    click(slot.x + 20, 16);
    ASSERT_TRUE(test::runUntil([&] { return !item.calls.empty(); }));
    EXPECT_EQ("Activate " + std::to_string(int(slot.x + 20)) + ",16", item.calls.front());

    ASSERT_TRUE(test::runUntil([&] { return bar->menuBar().systemTray().at(0)->menu(); }));
    click(slot.x + 20, 16, BTN_RIGHT);
    EXPECT_TRUE(view->isPlateShown());
    ASSERT_TRUE(test::runUntil([&] { return bar->tray()->openMenu() != nullptr; })) << item.calls.size();
    EXPECT_TRUE(view->isPlateShown());
    EXPECT_TRUE(test::runUntil([&] { return exporter.called("AboutToShow 0"); }));
    click(slot.x + 20, 16, BTN_RIGHT);
    EXPECT_EQ(nullptr, bar->tray()->openMenu());
    move(700, 500);
    EXPECT_FALSE(view->isPlateShown());
    EXPECT_TRUE(test::runUntil([&] { return exporter.called("Event 0 closed"); }));
}

TEST_F(MenuBarViewTest, ARightClickOpensTheTrayMenuOnce)
{
    ASSERT_TRUE(bar->menuBar().registerServices());
    test::DBusTestClient application;
    test::FakeTrayItem item(application.connection.get());
    item.menuPath = "/MenuBar";
    test::FakeMenuExporter exporter(application.connection.get(), "/MenuBar");
    exporter.layouts[0] = test::layout(0, {}, {test::layout(1, {{"label", dbus::Variant(std::string("_Open"))}})});
    application.call("org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher", "org.kde.StatusNotifierWatcher",
                     "RegisterStatusNotifierItem", std::string("/StatusNotifierItem"));
    ASSERT_TRUE(test::runUntil([&] { return bar->tray()->count() == 1; }));
    frame();
    ASSERT_TRUE(test::runUntil([&] { return bar->menuBar().systemTray().at(0)->menu(); }));
    ASSERT_TRUE(test::runUntil([&] { return exporter.called("GetLayout 0 1"); }));

    const ui::RectF slot = onScreen(bar->tray()->item(0));
    click(slot.x + 20, 16, BTN_RIGHT);
    ASSERT_TRUE(test::runUntil([&] { return bar->tray()->openMenu() != nullptr; }));
    ASSERT_TRUE(test::runUntil([&] { return exporter.called("Event 0 opened"); }));
    test::runFor(std::chrono::milliseconds(100));

    std::vector<std::string> events;
    for (const std::string &call : exporter.calls) {
        if (!call.starts_with("GetLayout"))
            events.push_back(call);
    }
    EXPECT_EQ((std::vector<std::string>{"AboutToShow 0", "Event 0 opened"}), events);
    EXPECT_TRUE(item.calls.empty());

    click(slot.x + 20, 16, BTN_RIGHT);
    EXPECT_EQ(nullptr, bar->tray()->openMenu());
    ASSERT_TRUE(test::runUntil([&] { return exporter.called("Event 0 closed"); }));
    test::runFor(std::chrono::milliseconds(50));
    EXPECT_EQ(1, std::count(exporter.calls.begin(), exporter.calls.end(), "Event 0 closed"));
}

TEST_F(MenuBarViewTest, ALeftClickOpensTheMenuOfAnItemThatIsOnlyAMenu)
{
    ASSERT_TRUE(bar->menuBar().registerServices());
    test::DBusTestClient application;
    test::FakeTrayItem item(application.connection.get());
    item.menuPath = "/MenuBar";
    item.itemIsMenu = true;
    test::FakeMenuExporter exporter(application.connection.get(), "/MenuBar");
    exporter.layouts[0] = test::layout(0, {}, {test::layout(1, {{"label", dbus::Variant(std::string("_Open"))}})});
    application.call("org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher", "org.kde.StatusNotifierWatcher",
                     "RegisterStatusNotifierItem", std::string("/StatusNotifierItem"));
    ASSERT_TRUE(test::runUntil([&] { return bar->tray()->count() == 1; }));
    frame();
    ASSERT_TRUE(test::runUntil([&] { return bar->menuBar().systemTray().at(0)->menu(); }));

    const ui::RectF slot = onScreen(bar->tray()->item(0));
    click(slot.x + 20, 16);
    ASSERT_TRUE(test::runUntil([&] { return bar->tray()->openMenu() != nullptr; }));
    EXPECT_TRUE(exporter.called("AboutToShow 0"));
    click(slot.x + 20, 16);
    EXPECT_EQ(nullptr, bar->tray()->openMenu());
    test::runFor(std::chrono::milliseconds(50));
    EXPECT_TRUE(item.calls.empty());

    item.itemIsMenu = false;
    item.object.emitSignal("NewTitle");
    test::runFor(std::chrono::milliseconds(100));
    click(slot.x + 20, 16);
    ASSERT_TRUE(test::runUntil([&] { return !item.calls.empty(); }));
    EXPECT_EQ("Activate " + std::to_string(int(slot.x + 20)) + ",16", item.calls.front());
    EXPECT_EQ(nullptr, bar->tray()->openMenu());
}

TEST_F(MenuBarViewTest, AnItemThatLeavesTakesItsOpenMenu)
{
    ASSERT_TRUE(bar->menuBar().registerServices());
    auto application = std::make_unique<test::DBusTestClient>();
    auto item = std::make_unique<test::FakeTrayItem>(application->connection.get());
    item->menuPath = "/MenuBar";
    auto exporter = std::make_unique<test::FakeMenuExporter>(application->connection.get(), "/MenuBar");
    exporter->layouts[0] = test::layout(0, {},
                                        {test::layout(1, {{"label", dbus::Variant(std::string("_Open"))}}),
                                         test::layout(2, {{"label", dbus::Variant(std::string("_Recent"))},
                                                          {"children-display", dbus::Variant(std::string("submenu"))}})});
    application->call("org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher", "org.kde.StatusNotifierWatcher",
                      "RegisterStatusNotifierItem", std::string("/StatusNotifierItem"));
    ASSERT_TRUE(test::runUntil([&] { return bar->tray()->count() == 1; }));
    frame();
    ASSERT_TRUE(test::runUntil([&] { return bar->menuBar().systemTray().at(0)->menu(); }));

    const ui::RectF slot = onScreen(bar->tray()->item(0));
    click(slot.x + 20, 16, BTN_RIGHT);
    ASSERT_TRUE(test::runUntil([&] { return bar->tray()->openMenu() != nullptr; }));

    exporter.reset();
    item.reset();
    application.reset();
    ASSERT_TRUE(test::runUntil([&] { return bar->tray()->count() == 0; }));
    frame();
    EXPECT_EQ(nullptr, bar->tray()->openMenu());
}

TEST_F(MenuBarViewTest, ApplicationItemsSitBeforeTheTrayOnWholePixels)
{
    // This is about where the status-item slots end and the bar's own cells begin. The
    // bell 1.4 adds is one of those cells and would sit exactly there, so it is switched
    // off for the measurement - its own test says where it belongs and what it counts.
    bar->menuBar().setControlShown(shell::MenuBar::Control::Notifications, false);
    frame();
    std::shared_ptr<compositor::ShmPool> pool = testsupport::makePool(1 << 20);
    struct Heard {
        int height = 0;
        int maxWidth = 0;
        bool dark = true;
        uint32_t foreground = 0;
        bool highlighted = false;
        base::Rect place;
    };
    const auto client = [](Heard *heard) {
        wm::StatusItem::Client client;
        client.configure = [heard](int height, int maxWidth) {
            heard->height = height;
            heard->maxWidth = maxWidth;
            return 1u;
        };
        client.appearance = [heard](bool dark, uint32_t foreground) {
            heard->dark = dark;
            heard->foreground = foreground;
        };
        client.highlight = [heard](bool highlighted) { heard->highlighted = highlighted; };
        client.placed = [heard](const base::Rect &rect) { heard->place = rect; };
        return client;
    };
    const auto draw = [&](compositor::Surface *surface, int width) {
        surface->attach(pool->createBuffer({width, 32}, 0, width * 4, render::PixelFormat::Bgra8888, nullptr), {});
        surface->damage(base::Rect(0, 0, width, 32));
        surface->commit();
    };

    std::unique_ptr<compositor::Surface> firstSurface = compositor.createSurface();
    std::unique_ptr<compositor::Surface> secondSurface = compositor.createSurface();
    Heard firstHeard;
    Heard secondHeard;
    auto first = std::make_unique<wm::StatusItem>(manager.statusItems(), firstSurface.get(), "app", client(&firstHeard));
    auto second = std::make_unique<wm::StatusItem>(manager.statusItems(), secondSurface.get(), "app",
                                                   client(&secondHeard));
    EXPECT_EQ(32, firstHeard.height);
    EXPECT_EQ(480, firstHeard.maxWidth);
    EXPECT_EQ(bar->lightContents(), firstHeard.dark);
    EXPECT_EQ(bar->textColor().argb(), firstHeard.foreground);
    EXPECT_EQ(0, bar->statusItems()->count());

    ASSERT_TRUE(first->acknowledgeConfigure(1));
    ASSERT_TRUE(second->acknowledgeConfigure(1));
    draw(firstSurface.get(), 37);
    draw(secondSurface.get(), 52);
    frame();
    frame();
    ASSERT_EQ(2, bar->statusItems()->count());

    shell::StatusItemSlot *left = bar->statusItems()->slot(0);
    shell::StatusItemSlot *right = bar->statusItems()->slot(1);
    EXPECT_EQ(second.get(), left->item());
    EXPECT_EQ(first.get(), right->item());
    const ui::RectF leftSlot = onScreen(left);
    const ui::RectF rightSlot = onScreen(right);
    // A client's surface keeps the bar's own gap - 12 as shipped - on each side of itself,
    // so two of them are as far apart as two of the bar's marks are rather than 6.
    EXPECT_DOUBLE_EQ(76, leftSlot.width);
    EXPECT_DOUBLE_EQ(61, rightSlot.width);
    EXPECT_DOUBLE_EQ(leftSlot.x + leftSlot.width, rightSlot.x);
    const ui::RectF next = onScreen(bar->batteryIcon()->isVisible() ? static_cast<ui::View *>(bar->batteryIcon())
                                                                     : bar->controlIcon());
    EXPECT_NEAR(next.x, rightSlot.x + rightSlot.width, 1);
    EXPECT_EQ(base::Rect(int(leftSlot.x) + 12, 0, 52, 32), second->screenRect());
    EXPECT_DOUBLE_EQ(std::round(rightSlot.x + 12), rightSlot.x + 12);
    EXPECT_EQ(base::Rect(int(rightSlot.x) + 12, 0, 37, 32), first->screenRect());
    EXPECT_EQ(first->screenRect(), firstHeard.place);
    EXPECT_EQ(bar->window()->surface(), firstSurface->parentSurface());

    const int rightEdge = first->screenRect().right();
    draw(firstSurface.get(), 60);
    EXPECT_EQ(60, first->width());
    EXPECT_EQ(37, firstSurface->contentSize().width());
    frame();
    EXPECT_EQ(60, firstSurface->contentSize().width());
    EXPECT_EQ(rightEdge, first->screenRect().right());
    EXPECT_EQ(base::Rect(rightEdge - 60, 0, 60, 32), first->screenRect());
    // Two clients' surfaces are now the bar's own 24 apart - twice the gap - the same
    // distance as two of the bar's marks.
    EXPECT_EQ(first->screenRect().x() - 24 - 52, second->screenRect().x());
    draw(firstSurface.get(), 37);
    frame();
    EXPECT_EQ(rightEdge, first->screenRect().right());

    first->setHighlightRequested(true);
    frame();
    EXPECT_TRUE(firstHeard.highlighted);
    EXPECT_TRUE(right->isPlateShown());
    const ui::RectF plate = right->plateRect();
    // The plate covers the client's surface and nothing more: the ground around it is the
    // bar's gap, which is not part of what the client drew.
    EXPECT_DOUBLE_EQ(12, plate.x);
    EXPECT_DOUBLE_EQ(37, plate.width);

    second.reset();
    frame();
    ASSERT_EQ(1, bar->statusItems()->count());
    EXPECT_DOUBLE_EQ(rightSlot.x, onScreen(bar->statusItems()->slot(0)).x);
    first.reset();
    frame();
    EXPECT_EQ(0, bar->statusItems()->count());
    EXPECT_FALSE(bar->statusItems()->isVisible());
}

TEST(MenuBarMetricsTest, TheBarsNumbersAreOneSystem)
{
    using M = shell::MenuBarMetrics;
    // The band and its ink: a mark takes half the band, a plate three quarters.
    EXPECT_EQ(32, M::kHeight);
    EXPECT_DOUBLE_EQ(16, M::kIconSize);
    EXPECT_DOUBLE_EQ(M::kHeight / 2, M::kIconSize);
    EXPECT_DOUBLE_EQ(24, M::plateHeight());
    EXPECT_DOUBLE_EQ(M::kHeight - 2 * M::kPlateInsetY, M::plateHeight());
    EXPECT_DOUBLE_EQ(M::kPlateInsetY, (M::kHeight - M::plateHeight()) / 2);

    // One cell, everywhere: a mark with the bar's gap each side of it. The text
    // cells, the status cells and the tray cells all come to the same number for
    // the same ink, which is why the right-hand side of the bar reads as one row.
    EXPECT_DOUBLE_EQ(40, M::markCellWidth());
    EXPECT_DOUBLE_EQ(M::markCellWidth(), M::statusCellWidth(M::kIconSize));
    EXPECT_DOUBLE_EQ(M::markCellWidth(), M::textCellWidth(M::kIconSize));
    EXPECT_DOUBLE_EQ(M::markCellWidth(), M::brandCellWidth());
    EXPECT_DOUBLE_EQ(M::kItemGap + M::kIconSize + 2 * M::kSmallSpacing, M::markCellWidth());

    // The bar's edge and its gap are the same 12, so the first and last marks
    // are no further from an edge than any two marks are from each other, and the
    // cells that hold them share one plate's overhang between them.
    EXPECT_DOUBLE_EQ(M::kItemGap, M::kEdgeMargin);
    // An end cell's two insets come to one cell gap, and its plate starts at the
    // wider one - so a lit end item sits one edge margin less half a plate from
    // the window's edge, and its ink 18 px from it.
    EXPECT_DOUBLE_EQ(M::kItemGap, M::leadingInset() + M::trailingInset());
    EXPECT_DOUBLE_EQ(9, M::leadingInset());
    EXPECT_DOUBLE_EQ(3, M::trailingInset());
    EXPECT_DOUBLE_EQ(M::leadingInset() + (M::markCellWidth() - M::trailingInset() * 2 - M::kIconSize) / 2,
                     18);
    // The Bloom is an ordinary mark cell, not an end cell: equal insets about its
    // ink, so it comes to the same 40 every other single mark in the bar takes and
    // its ink lands one edge margin from the window's edge rather than 18.
    EXPECT_DOUBLE_EQ(40, M::brandCellWidth());
    EXPECT_DOUBLE_EQ(M::kEdgeMargin, (M::brandCellWidth() - M::kBrandIconSize) / 2);
    EXPECT_DOUBLE_EQ(30, M::clockCellWidth(0));
    EXPECT_DOUBLE_EQ(22, M::batteryIconWidth());

    // Hover is the same ink fainter than being on, on either ground, and never
    // stronger than the plate it is a promise of.
    EXPECT_LT(M::hoverAlpha(false), M::plateAlpha(false));
    EXPECT_LT(M::hoverAlpha(true), M::plateAlpha(true));
    EXPECT_GT(M::hoverAlpha(false), 0);
    EXPECT_GT(M::hoverAlpha(true), 0);
    EXPECT_EQ(26, M::plateAlpha(false));
    EXPECT_EQ(51, M::plateAlpha(true));

    // The numbers hold their ink on whole device pixels at every scale Mori
    // offers, which is what keeps a row of marks from jittering at 1.75x.
    for (const double scale : {1.0, 1.25, 1.5, 1.75, 2.0, 3.0}) {
        EXPECT_TRUE(M::isWholeDevicePixel(M::kHeight, scale)) << scale;
        EXPECT_TRUE(M::isWholeDevicePixel(M::kIconSize, scale)) << scale;
        EXPECT_TRUE(M::isWholeDevicePixel(M::kEdgeMargin, scale)) << scale;
        EXPECT_TRUE(M::isWholeDevicePixel(M::markCellWidth(), scale)) << scale;
        EXPECT_TRUE(M::isWholeDevicePixel(M::plateHeight(), scale)) << scale;
        EXPECT_TRUE(M::isWholeDevicePixel(M::plateWidth(M::markCellWidth(), M::trailingInset(),
                                                       M::trailingInset(), M::kIconSize, scale),
                                         scale)) << scale;
        // The in-use dot answers the same question at the scales it can: it is
        // sized against a 16 px mark, so it lands whole wherever a mark does.
        EXPECT_TRUE(M::isWholeDevicePixel(M::indicatorSize(scale), scale)) << scale;
    }
}

TEST(MenuBarMetricsTest, TheCornerRadiusIsOneNumberFittedToWhatItRounds)
{
    using M = shell::MenuBarMetrics;
    // The slider's own ends.
    EXPECT_EQ(0, M::kMinCornerRadius);
    EXPECT_EQ(20, M::kMaxCornerRadius);
    EXPECT_EQ(7, M::clampCornerRadius(7));
    EXPECT_EQ(M::kMinCornerRadius, M::clampCornerRadius(-5));
    EXPECT_EQ(M::kMaxCornerRadius, M::clampCornerRadius(999));

    // A plate cannot be rounder than half of itself, so a slider at its far end
    // still draws the band's tallest honest capsule rather than a shape that stops
    // following the number.
    EXPECT_DOUBLE_EQ(12, M::fittedRadius(M::kMaxCornerRadius, M::plateHeight()));
    EXPECT_DOUBLE_EQ(8, M::fittedRadius(8, M::plateHeight()));
    // The number 1.3 drew its plates with is unchanged by this - the default theme
    // radius survives the trip through the fitter whole, so upgrading moves no
    // pixel until the setting is touched.
    EXPECT_DOUBLE_EQ(ui::Theme::light().smallRadius,
                     M::fittedRadius(ui::Theme::light().smallRadius, M::plateHeight()));
    // Never negative, whatever a file holds.
    EXPECT_DOUBLE_EQ(0, M::fittedRadius(-30, M::plateHeight()));
    EXPECT_DOUBLE_EQ(0, M::fittedRadius(10, 0));
}

// The bar's glass, as numbers rather than as an opinion: what it is made of, and what
// each surface it is drawn on can actually hold.
// The band's height and the gap between its marks are two more settings of the bar's own.
// Both are stated so that the number the shipped bar measured is still what an untouched
// bar measures: a slider nobody moved moves no pixel.
TEST(MenuBarMetricsTest, TheHeightAndTheGapAreSlidersThatKeepTheShippedNumbers)
{
    using M = shell::MenuBarMetrics;

    // The height is geometry alone. The shipped band is the default; the floor is the
    // narrowest band whose plate can still hold the ink it lights, which is why the floor
    // is 24 and not 0; and a taller band keeps its plate centred about the same middle
    // rather than growing downwards.
    EXPECT_EQ(32, M::kDefaultHeight);
    EXPECT_EQ(M::kHeight, M::kDefaultHeight);
    EXPECT_EQ(24, M::kMinHeight);
    EXPECT_EQ(48, M::kMaxHeight);
    EXPECT_GE(M::plateHeight(M::kMinHeight), M::kIconSize);
    EXPECT_LT(M::plateHeight(M::kMinHeight - 1), M::kIconSize);
    EXPECT_DOUBLE_EQ(36, M::plateHeight(44));
    EXPECT_DOUBLE_EQ(M::kPlateInsetY, (44 - M::plateHeight(44)) / 2);
    EXPECT_DOUBLE_EQ(0, M::plateHeight(4));
    EXPECT_EQ(40, M::clampHeight(40));
    EXPECT_EQ(M::kMinHeight, M::clampHeight(4));
    EXPECT_EQ(M::kMaxHeight, M::clampHeight(300));

    // The gap is the clear space one cell keeps beside its ink, so two neighbouring marks
    // end up twice it apart. The default is the shipped 12, which is the number the whole
    // system above is measured with, so every cell still comes to the width 1.2 drew.
    EXPECT_EQ(12, M::kDefaultIconGap);
    EXPECT_DOUBLE_EQ(M::kItemGap, M::kDefaultIconGap);
    EXPECT_EQ(6, M::kMinIconGap);
    EXPECT_EQ(24, M::kMaxIconGap);
    EXPECT_DOUBLE_EQ(M::kSmallSpacing, M::cellSpacing(M::kDefaultIconGap));
    EXPECT_DOUBLE_EQ(40, M::markCellWidth(M::kDefaultIconGap));
    EXPECT_DOUBLE_EQ(M::markCellWidth(), M::statusCellWidth(M::kIconSize, M::kDefaultIconGap));
    EXPECT_DOUBLE_EQ(M::markCellWidth(), M::textCellWidth(M::kIconSize, M::kDefaultIconGap));
    EXPECT_DOUBLE_EQ(M::markCellWidth(), M::brandCellWidth(M::kDefaultIconGap));
    EXPECT_DOUBLE_EQ(M::leadingInset(), M::leadingInset(M::kDefaultIconGap));
    EXPECT_DOUBLE_EQ(M::clockCellWidth(0), M::clockCellWidth(0, M::kDefaultIconGap));

    // A cell is two gaps wide about its ink, so a gap moved by 8 makes every cell 16 wider
    // and leaves the ink itself - and the plate's overhang past it - the size they were.
    EXPECT_DOUBLE_EQ(M::markCellWidth(12) + 16, M::markCellWidth(20));
    EXPECT_DOUBLE_EQ(M::kIconSize, M::markCellWidth(20) - 2 * 20);
    EXPECT_DOUBLE_EQ(M::kIconSize, M::markCellWidth(M::kMinIconGap) - 2 * M::kMinIconGap);
    // The floor is the plate's own overhang, so a plate is never narrower than the mark it
    // lights however tight the row is set.
    EXPECT_GE(M::markCellWidth(M::kMinIconGap) - 2 * M::trailingInset(), M::kIconSize);
    EXPECT_EQ(15, M::clampIconGap(15));
    EXPECT_EQ(M::kMinIconGap, M::clampIconGap(0));
    EXPECT_EQ(M::kMaxIconGap, M::clampIconGap(99));
    // An end cell's outer inset is measured against the gap, so a lit end item keeps the
    // bar's edge margin between the middle of its plate and the window's edge wherever the
    // slider is - and the plate never runs off the edge or shrinks past the row's own
    // plate overhang.
    EXPECT_DOUBLE_EQ(9, M::leadingInset(M::kDefaultIconGap));
    EXPECT_DOUBLE_EQ(M::kEdgeMargin - (20 - M::kHighlightGap) / 2, M::leadingInset(20));
    EXPECT_GE(M::leadingInset(M::kMaxIconGap), M::trailingInset());
}

TEST(MenuBarMetricsTest, TheBarsGlassIsOneMaterialAtTwoSizes)
{
    using M = shell::MenuBarMetrics;
    // The frost is what the bar's own menus are drawn with, so a panel opened from the
    // bar and the bar it opens under are one piece of glass. shell_data.cpp's
    // popupGlass() is that material and its numbers are these.
    EXPECT_DOUBLE_EQ(6, M::kGlassBlurSigma);
    EXPECT_DOUBLE_EQ(20, M::kGlassDisplacement);
    EXPECT_DOUBLE_EQ(0.03, M::kGlassChroma);
    EXPECT_DOUBLE_EQ(1.2, M::kGlassSaturation);

    // A band keeps the shell's own bevel; a plate, being narrower than twice it, is cut
    // to half of itself. The depth follows its bevel's ratio, so a smaller lens is a
    // shallower one rather than a proportion no surface has room for.
    EXPECT_DOUBLE_EQ(14, M::fittedBevel(M::kGlassBevel, M::kHeight));
    EXPECT_DOUBLE_EQ(12, M::fittedBevel(M::kGlassBevel, M::plateHeight()));
    EXPECT_DOUBLE_EQ(0, M::fittedBevel(M::kGlassBevel, 0));
    EXPECT_DOUBLE_EQ(0, M::fittedBevel(7, -20));
    // Sampling past the lens is what leaves no rim along the screen's own edge.
    EXPECT_GT(M::glassSampleReach(14), 14);
    EXPECT_DOUBLE_EQ(2, M::glassSampleReach(0));

    // The band's veil is lighter than the flat fill it replaces, and the unset default
    // is a bar that shows the band at all: 1.4's menu bar is a strip of glass.
    EXPECT_LT(M::kGlassVeilAlpha, M::kFillAlpha);
    EXPECT_TRUE(M::kDefaultBackgroundShown);
    // The tint is the dock's default material, and a glass tint is premultiplied:
    // a value over an alpha is the colour itself, which is why the light ground's 0.60
    // is the dock's 0.150 over its 0.25.
    EXPECT_DOUBLE_EQ(0.60, M::kLightTintValue);
    EXPECT_LT(M::kLightTintAlpha, 1);
    EXPECT_LT(M::kDarkTintAlpha, 1);
}

TEST_F(MenuBarViewTest, TheMenuBarSettingRoundsTheBarAndWhatHangsFromIt)
{
    using Component = shell::ShellComponent;
    // Untouched, the bar is what 1.3 drew: the theme's small radius, and no menu
    // override in the shell's style at all.
    EXPECT_FALSE(bar->menuBar().hasCornerRadius());
    EXPECT_DOUBLE_EQ(ui::Theme::current().smallRadius, bar->cornerRadius());
    EXPECT_EQ(std::nullopt, shell::menuCornerRadius());
    EXPECT_NEAR(10, shell::componentRadius(Component::MenubarPanel, 10), 1e-9);

    bar->menuBar().setCornerRadius(3);
    EXPECT_TRUE(bar->menuBar().hasCornerRadius());
    EXPECT_EQ(3, bar->menuBar().cornerRadius());
    EXPECT_DOUBLE_EQ(3, bar->cornerRadius());
    // The plates are the bar's own number, and the panels and the Control Center -
    // which are drawn by other components asking the shell's style - are the same
    // number, so the bar and what opens from it have one corner.
    EXPECT_EQ(3, shell::menuCornerRadius());
    EXPECT_NEAR(3, shell::componentRadius(Component::MenubarPanel, 10), 1e-9);
    EXPECT_NEAR(3, shell::componentRadius(Component::ControlCenter, 12), 1e-9);
    // The dock and its tooltip are not part of the top menu and keep their own.
    EXPECT_NEAR(10, shell::componentRadius(Component::DockTooltip, 10), 1e-9);
    EXPECT_NEAR(10, shell::componentRadius(Component::Osd, 10), 1e-9);

    // A change of style is what the panels cache, so they are asked to restate it.
    const uint64_t before = shell::shellStyleGeneration();
    bar->menuBar().setCornerRadius(3);
    EXPECT_EQ(before, shell::shellStyleGeneration());
    bar->menuBar().setCornerRadius(11);
    EXPECT_GT(shell::shellStyleGeneration(), before);

    // The ends of the slider, and past them.
    bar->menuBar().setCornerRadius(0);
    EXPECT_DOUBLE_EQ(0, bar->cornerRadius());
    bar->menuBar().setCornerRadius(60);
    EXPECT_EQ(int(shell::MenuBarMetrics::kMaxCornerRadius), bar->menuBar().cornerRadius());
}

// The band's height is a number of its own. It moves the bar's ground and the ground the
// desktop is laid out on, and it leaves what is drawn on the band the size it was: the
// marks keep the ink the identity sheet gives them and re-centre in whatever band they are
// given, so a taller bar is a taller strip of glass rather than a bar drawn larger.
TEST_F(MenuBarViewTest, TheBarHeightIsGeometryAlone)
{
    using M = shell::MenuBarMetrics;
    // A new height goes to the window manager, which is what lays the bar out, so the
    // frame is asked for after the event loop has had the change.
    const auto applied = [this] {
        test::runFor(std::chrono::milliseconds(20));
        frame();
    };
    ASSERT_EQ(M::kDefaultHeight, bar->menuBar().height());
    EXPECT_DOUBLE_EQ(M::kDefaultHeight, bar->barHeight());
    EXPECT_EQ(base::Rect(0, 0, 1440, 32), bar->window()->wmWindow()->bounds());
    EXPECT_EQ(base::Rect(0, 32, 1440, 928), shell->workArea(*shell->output({})));

    bar->menuBar().setHeight(44);
    applied();
    EXPECT_EQ(44, bar->menuBar().height());
    EXPECT_DOUBLE_EQ(44, bar->barHeight());
    EXPECT_EQ(base::Rect(0, 0, 1440, 44), bar->window()->wmWindow()->bounds());
    // The desktop is given back exactly what the band takes: no strip of dead ground under
    // the bar, and no window laid out beneath a band that is now covering it.
    EXPECT_EQ(base::Rect(0, 44, 1440, 916), shell->workArea(*shell->output({})));

    // A cell fills the band, its ink is unchanged, and its plate is the band less the
    // plate's own inset on each side - centred, not hanging from the top edge.
    const ui::RectF control = onScreen(bar->controlIcon());
    EXPECT_DOUBLE_EQ(M::markCellWidth(), control.width);
    EXPECT_DOUBLE_EQ(44, control.height);
    move(control.x + control.width / 2, 22);
    ASSERT_EQ(shell::BarItem::Plate::Hovered, bar->controlIcon()->plateState());
    const ui::RectF plate = bar->controlIcon()->plateRect();
    EXPECT_DOUBLE_EQ(M::plateHeight(44), plate.height);
    EXPECT_DOUBLE_EQ((44 - plate.height) / 2, plate.y);
    // The clock, at the other end of the same row, is centred the same way.
    EXPECT_DOUBLE_EQ(44, bar->clock()->geometry().height);
    move(onScreen(bar->clock()).x + onScreen(bar->clock()).width / 2, 22);
    const ui::RectF clockPlate = bar->clock()->plateRect();
    EXPECT_DOUBLE_EQ(M::plateHeight(44), clockPlate.height);
    EXPECT_DOUBLE_EQ((44 - clockPlate.height) / 2, clockPlate.y);

    // The bar's own ends: a band too short to light its mark, and a band taking ground off
    // the desktop for nothing, are both the end of the slider instead.
    bar->menuBar().setHeight(8);
    EXPECT_EQ(int(M::kMinHeight), bar->menuBar().height());
    applied();
    EXPECT_EQ(base::Rect(0, 0, 1440, int(M::kMinHeight)), bar->window()->wmWindow()->bounds());
    EXPECT_EQ(base::Rect(0, int(M::kMinHeight), 1440, 960 - int(M::kMinHeight)),
              shell->workArea(*shell->output({})));
    // Even there the mark is whole: the plate is 16 tall in a 24 band, and the ink is
    // centred in it.
    EXPECT_DOUBLE_EQ(M::kIconSize, M::plateHeight(M::kMinHeight));
    bar->menuBar().setHeight(200);
    EXPECT_EQ(int(M::kMaxHeight), bar->menuBar().height());
    applied();
    EXPECT_EQ(base::Rect(0, 0, 1440, int(M::kMaxHeight)), bar->window()->wmWindow()->bounds());
    // The taller band did not scale the row: the same cell, the same 16 px mark.
    EXPECT_DOUBLE_EQ(M::markCellWidth(), onScreen(bar->controlIcon()).width);
}

// One gap spaces the whole row. The cells at the bar's leading end and the cells at its
// trailing end are measured from the same number, and a client's surface is separated from
// its neighbour by that number too, so the slider is not a control over one half of the bar.
TEST_F(MenuBarViewTest, TheIconGapSpacesBothSidesOfTheBar)
{
    using M = shell::MenuBarMetrics;
    ASSERT_EQ(M::kDefaultIconGap, bar->menuBar().iconGap());
    EXPECT_DOUBLE_EQ(12, shell::statusItemInset(bar));
    const double shippedCell = onScreen(bar->controlIcon()).width;
    const double shippedClock = onScreen(bar->clock()).width;
    EXPECT_DOUBLE_EQ(40, shippedCell);

    bar->menuBar().setIconGap(20);
    frame();
    EXPECT_EQ(20, bar->menuBar().iconGap());
    EXPECT_DOUBLE_EQ(20, bar->iconGap());
    // The bar's own mark at the trailing end takes the cell the bar gives any single mark
    // at this gap, and the leading end's Bloom takes the same cell.
    EXPECT_DOUBLE_EQ(M::markCellWidth(20), onScreen(bar->controlIcon()).width);
    EXPECT_DOUBLE_EQ(M::markCellWidth(20), M::brandCellWidth(20));
    EXPECT_DOUBLE_EQ(M::markCellWidth(20), M::markCellWidth(bar->iconGap()));
    // The clock is the end cell, so it grows by the same two shares: its label is
    // `cell - 30` wide at the shipped gap and clockCellWidth() says what the same label
    // costs now.
    EXPECT_NEAR(shippedClock - 30 + 10 + 20 + 12, onScreen(bar->clock()).width, 1);
    // A client's surface is as far from its neighbour as two of the bar's marks are.
    EXPECT_DOUBLE_EQ(20, shell::statusItemInset(bar));
    // The ink is not part of the setting: the mark is still 16 and still centred in its
    // cell, and the row still ends at the window's edge.
    const ui::RectF control = onScreen(bar->controlIcon());
    EXPECT_DOUBLE_EQ(M::kIconSize, M::markCellWidth(20) - 2 * 20);
    EXPECT_NEAR(1440, onScreen(bar->clock()).x + onScreen(bar->clock()).width, 1);
    move(control.x + control.width / 2, 16);
    EXPECT_EQ(shell::BarItem::Plate::Hovered, bar->controlIcon()->plateState());

    // The ends of the slider, and past them.
    bar->menuBar().setIconGap(2);
    EXPECT_EQ(int(M::kMinIconGap), bar->menuBar().iconGap());
    frame();
    EXPECT_DOUBLE_EQ(M::markCellWidth(M::kMinIconGap), onScreen(bar->controlIcon()).width);
    bar->menuBar().setIconGap(99);
    EXPECT_EQ(int(M::kMaxIconGap), bar->menuBar().iconGap());
    frame();
    EXPECT_DOUBLE_EQ(M::markCellWidth(M::kMaxIconGap), onScreen(bar->controlIcon()).width);
    // Back to where the release ships, the row measures exactly what it did before the
    // setting existed.
    bar->menuBar().setIconGap(M::kDefaultIconGap);
    frame();
    EXPECT_DOUBLE_EQ(shippedCell, onScreen(bar->controlIcon()).width);
    EXPECT_DOUBLE_EQ(shippedClock, onScreen(bar->clock()).width);
}

// The bar's glass is the look's to change, like every other component's: a pack says
// `menu_bar` and the strip the desktop is drawn under answers to it, and taking the pack
// back leaves the material exactly as it was.
TEST_F(MenuBarViewTest, ALookPackSaysWhatTheBarsGlassIs)
{
    compositor::Surface *surface = bar->window()->surface();
    ASSERT_TRUE(bar->menuBar().isBackgroundShown());
    const render::GlassParams builtIn = surface->glass();
    ASSERT_TRUE(builtIn.enabled);

    const auto restyle = [this](const ShellStyle &style) {
        shell::setShellStyle(style);
        shell->styleChanged();
        frame();
    };
    ShellStyle style;
    style.menuBar.material.blur = 3;
    style.menuBar.material.saturation = 1.6;
    style.menuBar.material.rimStyle = RimStyle::Reflection;
    restyle(style);
    EXPECT_FLOAT_EQ(shell::glassFixed(3), surface->glass().blurSigma);
    EXPECT_FLOAT_EQ(shell::glassFixed(1.6), surface->glass().saturation);
    EXPECT_EQ(render::GlassRim::Reflection, surface->glass().rimStyle);
    // The lens is still fitted to the strip it is drawn on.
    EXPECT_FLOAT_EQ(shell::glassFixed(14), surface->glass().bevel);
    EXPECT_GT(surface->glass().sampleReach, 0);

    restyle({});
    EXPECT_EQ(builtIn, surface->glass());
}

class FakeLevelPopup final : public shell::MenuBarLevelPopup
{
public:
    void setBarItems(shell::MenuBarLevelItems *items) override { this->items = items; }
    void dismiss() override { ++dismissed; }
    void presentLevel(shell::MenuBarLevelItems::Level level) override
    {
        ++presented;
        this->level = level;
    }

    shell::MenuBarLevelItems *items = nullptr;
    int dismissed = 0;
    int presented = 0;
    std::optional<shell::MenuBarLevelItems::Level> level;
};

TEST_F(MenuBarViewTest, AKeysLevelPopupHangsFromItsItemAndLightsIt)
{
    using Item = shell::MenuBarLevelItems::Item;
    using Level = shell::MenuBarLevelItems::Level;
    FakeIndicators indicators;
    indicators.m_audio = {true, false, 0.5};
    bar->setIndicators(&indicators);
    FakePanels panels;
    bar->addPanels(&panels);
    FakeLevelPopup popup;
    bar->setLevelPopup(&popup);
    ASSERT_EQ(static_cast<shell::MenuBarLevelItems *>(bar), popup.items);
    EXPECT_EQ(bar->window(), bar->levelBar());
    frame();

    // Anchored on the item, in the bar's coordinates.
    const std::optional<base::Rect> sound = bar->levelAnchor(Item::Sound);
    ASSERT_TRUE(sound);
    const ui::PointF origin = bar->volumeIcon()->mapToWindow({0, 0});
    EXPECT_EQ(int(std::lround(origin.x)), sound->x());
    EXPECT_EQ(int(std::lround(bar->volumeIcon()->geometry().width)), sound->width());
    ASSERT_TRUE(bar->levelAnchor(Item::ControlCenter));
    EXPECT_EQ(int(std::lround(bar->controlIcon()->mapToWindow({0, 0}).x)), bar->levelAnchor(Item::ControlCenter)->x());

    bar->showLevel(Item::Sound);
    EXPECT_TRUE(bar->volumeIcon()->isChecked());
    bar->showLevel(Item::ControlCenter);
    EXPECT_FALSE(bar->volumeIcon()->isChecked());
    EXPECT_TRUE(bar->controlIcon()->isChecked());
    bar->showLevel(std::nullopt);
    EXPECT_FALSE(bar->controlIcon()->isChecked());

    // An open panel has the levels' controls: the Control Center both, the
    // Sound panel the volume's.
    EXPECT_FALSE(bar->showsLevelControls(Level::Volume));
    EXPECT_FALSE(bar->showsLevelControls(Level::Display));
    bar->togglePanel(Panel::ControlCenter);
    EXPECT_TRUE(bar->showsLevelControls(Level::Volume));
    EXPECT_TRUE(bar->showsLevelControls(Level::Display));
    // Opening anything from the bar takes the popup down.
    EXPECT_EQ(1, popup.dismissed);
    bar->togglePanel(Panel::Volume);
    EXPECT_TRUE(bar->showsLevelControls(Level::Volume));
    EXPECT_FALSE(bar->showsLevelControls(Level::Display));
    bar->closePopups();
    EXPECT_EQ(3, popup.dismissed);

    bar->setLevelPopup(nullptr);
    EXPECT_EQ(nullptr, popup.items);
    bar->removePanels(&panels);
}

TEST_F(MenuBarViewTest, TheBellCountsWhatTheCentreListsAndIsItsDoor)
{
    FakePanels panels;
    panels.m_supportsCentre = true;
    bar->addPanels(&panels);
    frame();

    // The bell is on the bar from the first release that ships it, and it is the cell
    // named for the centre.
    ASSERT_TRUE(bar->notificationsIcon()->isVisible());
    EXPECT_EQ("notifications", bar->notificationsIcon()->iconName());
    // Nothing has arrived, so nothing is claimed: the count is the number the panel
    // lists, and an empty list gets no number rather than a zero.
    EXPECT_TRUE(bar->notificationsIcon()->label().empty());

    bar->setNotificationCount(3);
    EXPECT_EQ("3", bar->notificationsIcon()->label());
    // A history holds 200, and a fourth digit would push the whole row about.
    bar->setNotificationCount(140);
    EXPECT_EQ("99+", bar->notificationsIcon()->label());
    bar->setNotificationCount(0);
    EXPECT_TRUE(bar->notificationsIcon()->label().empty());
    // A count the shell has not pushed is not a count of zero.
    bar->setNotificationCount(7);
    bar->setNotificationCount(-1);
    EXPECT_EQ("7", bar->notificationsIcon()->label());

    // A number is wider than no number, so the row has to be laid out again before the
    // cell's own position means anything.
    frame();
    const ui::RectF bell = onScreen(bar->notificationsIcon());
    click(bell.x + bell.width / 2, 16);
    ASSERT_EQ(1u, panels.opened.size());
    EXPECT_EQ(Panel::NotificationCenter, panels.opened.front());
    // The centre hangs from the bell while the bell is on the bar, and the clock is not
    // lit for a panel it did not open.
    EXPECT_TRUE(bar->notificationsIcon()->isChecked());
    EXPECT_FALSE(bar->clock()->isChecked());
    EXPECT_NEAR(bell.x, double(panels.lastAnchor.x()), 1);

    click(bell.x + bell.width / 2, 16);
    EXPECT_FALSE(bar->notificationsIcon()->isChecked());

    // With the bell switched off the centre goes back to the clock, which is the door
    // 1.2 and 1.3 had and what their users' shell.conf files still describe.
    bar->menuBar().setControlShown(shell::MenuBar::Control::Notifications, false);
    frame();
    EXPECT_FALSE(bar->notificationsIcon()->isVisible());
    const ui::RectF clock = onScreen(bar->clock());
    click(clock.x + clock.width / 2, 16);
    ASSERT_EQ(2u, panels.opened.size());
    EXPECT_EQ(Panel::NotificationCenter, panels.opened.back());
    EXPECT_TRUE(bar->clock()->isChecked());
    EXPECT_FALSE(bar->notificationsIcon()->isChecked());

    bar->menuBar().setControlShown(shell::MenuBar::Control::Notifications, true);
    frame();
    EXPECT_TRUE(bar->notificationsIcon()->isVisible());
    EXPECT_EQ("7", bar->notificationsIcon()->label());
    bar->removePanels(&panels);
}

TEST_F(MenuBarViewTest, TheDisplayItemIsThereOnlyWhenTheMachineHasABacklight)
{
    using Control = shell::MenuBar::Control;
    using Item = shell::MenuBarLevelItems::Item;
    using Level = shell::MenuBarLevelItems::Level;
    FakeLevelPopup popup;
    bar->setLevelPopup(&popup);
    frame();

    // Off by default, because a bar that grew a new cell on every upgrade moved the
    // cells its user was aiming at.
    EXPECT_FALSE(bar->brightnessIcon()->isVisible());
    bar->menuBar().setControlShown(Control::Brightness, true);
    frame();
    // Still hidden: this test machine reports no backlight, and an item that opens a
    // slider over a level nothing can move is what 1.4 is meant to have removed.
    EXPECT_FALSE(bar->brightnessIcon()->isVisible());
    EXPECT_FALSE(bar->levelAnchor(Item::Brightness));

    bar->menuBar().brightness().setReportedForTesting(60, true);
    frame();
    ASSERT_TRUE(bar->brightnessIcon()->isVisible());
    EXPECT_EQ("60%", bar->brightnessIcon()->label());
    ASSERT_TRUE(bar->levelAnchor(Item::Brightness));

    // A click shows the level as it stands. Nothing is stepped, so asking to look at
    // the brightness is not a way of changing it.
    const ui::RectF cell = onScreen(bar->brightnessIcon());
    click(cell.x + cell.width / 2, 16);
    EXPECT_EQ(1, popup.presented);
    ASSERT_TRUE(popup.level.has_value());
    EXPECT_EQ(Level::Display, *popup.level);
    bar->showLevel(Item::Brightness);
    EXPECT_TRUE(bar->brightnessIcon()->isChecked());
    bar->showLevel(std::nullopt);
    EXPECT_FALSE(bar->brightnessIcon()->isChecked());

    // The level the keys report is what the item says.
    bar->menuBar().brightness().setReportedForTesting(15, true);
    frame();
    EXPECT_EQ("15%", bar->brightnessIcon()->label());
    // And the backlight going away takes the cell with it.
    bar->menuBar().brightness().setReportedForTesting(15, false);
    frame();
    EXPECT_FALSE(bar->brightnessIcon()->isVisible());

    bar->setLevelPopup(nullptr);
}

TEST_F(MenuBarViewTest, TheRatesAndTheAppearanceAnswerToTheirControls)
{
    using Control = shell::MenuBar::Control;
    frame();

    // Neither is on the bar until it is asked for, and the reader behind the rates does
    // not run while nothing shows them.
    EXPECT_FALSE(bar->trafficItem()->isVisible());
    EXPECT_FALSE(bar->themeIcon()->isVisible());
    EXPECT_FALSE(bar->networkSpeed().isRunning());

    bar->menuBar().setControlShown(Control::NetworkSpeed, true);
    frame();
    EXPECT_TRUE(bar->networkSpeed().isRunning());
    // A rate needs two samples of one interface, so the first frame has nothing to
    // claim; the cell appears when there is a number in it.
    EXPECT_EQ(bar->networkSpeed().rate().known, bar->trafficItem()->isVisible());

    bar->menuBar().setControlShown(Control::NetworkSpeed, false);
    frame();
    EXPECT_FALSE(bar->networkSpeed().isRunning());
    EXPECT_FALSE(bar->trafficItem()->isVisible());

    // The appearance: the cell says which one the session is in, and the click asks the
    // service for the other. The bar's own answer only follows from what the service
    // reports back, so the label here moves with the report and not with the click.
    bar->menuBar().setControlShown(Control::Theme, true);
    frame();
    ASSERT_TRUE(bar->themeIcon()->isVisible());
    EXPECT_EQ("Light", bar->themeIcon()->label());
    const ui::RectF cell = onScreen(bar->themeIcon());
    click(cell.x + cell.width / 2, 16);
    EXPECT_EQ("Light", bar->themeIcon()->label());

    bar->menuBar().setDarkModeReportedForTesting(true);
    frame();
    EXPECT_EQ("Dark", bar->themeIcon()->label());
    EXPECT_TRUE(bar->menuBar().darkMode());

    bar->menuBar().setControlShown(Control::Theme, false);
    frame();
    EXPECT_FALSE(bar->themeIcon()->isVisible());
}

TEST(MenuPopupTest, LabelsLoseTheirMnemonics)
{
    EXPECT_EQ("File", compositor::plainMenuLabel("_File"));
    EXPECT_EQ("Save_As", compositor::plainMenuLabel("Save__As"));
    EXPECT_EQ("Tom & Jerry", compositor::plainMenuLabel("Tom & Jerry"));
}
