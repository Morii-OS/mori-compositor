// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <algorithm>
#include <cmath>
#include <filesystem>

#include <gtest/gtest.h>
#include <unistd.h>

#include "base/file.h"
#include "base/paths.h"
#include "base/settings.h"
#include "dbus_test_client.h"
#include "loop_test_util.h"
#include "shell/common/app_launcher.h"
#include "shell/common/file_thread.h"
#include "shell/common/task_manager.h"
#include "shell/dock/dock.h"
#include "shell/dock/dock_metrics.h"
#include "shell/dock/dock_settings.h"
#include "shell_test_util.h"
#include "temporary_directory.h"
#include "ui/theme.h"

using namespace cutefish;
namespace dbus = base::dbus;
using shell::DockModel;

namespace {

class FakeAppRuntime
{
public:
    explicit FakeAppRuntime(dbus::Connection *bus)
        : object(bus, "/AppRuntime", "org.cutefish.AppRuntime")
    {
        object.addMethod("launchApplication", [this](const std::string &id, const std::vector<std::string> &files,
                                                     const std::string &token) {
            launched.push_back(id);
            arguments.push_back(files);
            tokens.push_back(token);
            return uint32_t(1);
        });
        object.addMethod("launchCommand", [this](const std::string &id, const std::vector<std::string> &,
                                                 const std::string &, const std::string &token) {
            launched.push_back(id);
            tokens.push_back(token);
            return uint32_t(1);
        });
        object.addMethod("quitApplication", [this](const std::string &id) {
            quit.push_back(id);
            return true;
        });
        EXPECT_TRUE(object.publish());
        EXPECT_TRUE(bus->requestName("org.cutefish.AppRuntime"));
    }

    dbus::Object object;
    std::vector<std::string> launched;
    std::vector<std::vector<std::string>> arguments;
    std::vector<std::string> tokens;
    std::vector<std::string> quit;
};

class WindowlessApplication
{
public:
    WindowlessApplication(const std::string &name, const std::string &appId)
        : object(client.connection.get(), shell::RunningApplications::kPath, shell::RunningApplications::kInterface)
    {
        object.addProperty("AppId", [appId] { return appId; });
        object.addProperty("ShowsInDock", [this] { return showsInDock; });
        object.addMethod("Quit", [this] {
            ++quits;
            return true;
        });
        EXPECT_TRUE(object.publish());
        EXPECT_TRUE(client.connection->requestName(name));
    }

    void setShowsInDock(bool shows)
    {
        showsInDock = shows;
        object.emitPropertiesChanged({"ShowsInDock"});
    }

    test::DBusTestClient client;
    dbus::Object object;
    bool showsInDock = true;
    int quits = 0;
};

class DockTest : public testing::Test
{
protected:
    DockTest()
    {
        applications.addSimple("files", "Files", "files-icon");
        applications.addSimple("terminal", "Terminal", "terminal-icon");
        applications.addSimple("editor", "Editor", "editor-icon");
        applications.scan();
    }

    void start(const std::string &settings = {})
    {
        if (!settings.empty())
            directory.write("shell.conf", settings);
        trashHome = directory.filePath("Trash");
        dock = std::make_unique<shell::Dock>(
                dbus::Connection::session(core::mainLoop()), tasks, launcher, directory.filePath("shell.conf"),
                std::make_unique<shell::TrashMonitor>(directory.filePath("mountinfo"), trashHome));
        ASSERT_TRUE(test::runUntil([this] { return model().isLoaded() && dock->settings().isReady(); }));
    }

    DockModel &model() { return dock->applications(); }

    // What the window manager does to a window once the shell has asked for it,
    // so that the next click reads a state the test did not simply assume.
    void landActivation(uint64_t id)
    {
        windows.change(id, [](shell::TaskWindow &w) {
            w.hidden = false;
            w.minimized = false;
        }, shell::kStateChange);
        windows.setActive(id);
    }

    void landMinimize(uint64_t id)
    {
        windows.change(id, [](shell::TaskWindow &w) { w.minimized = true; }, shell::kStateChange);
        if (windows.activeWindow() == id)
            windows.setActive(0);
    }

    // A click plus the state the window manager would have left behind.
    void clickAndLand(const std::string &id)
    {
        model().clicked(id);
        const std::string &request = windows.requests.back();
        const uint64_t window = std::stoull(request.substr(request.find(' ') + 1));
        if (request.rfind("minimize ", 0) == 0)
            landMinimize(window);
        else if (request.rfind("activate ", 0) == 0)
            landActivation(window);
    }

    std::vector<std::string> ids()
    {
        std::vector<std::string> list;
        for (const auto &item : model().items())
            list.push_back(item->id);
        return list;
    }

    std::vector<std::string> savedPins()
    {
        shell::waitForFileThread();
        return base::Settings(directory.filePath("shell.conf")).stringListValue("Dock/Pinned");
    }

    uint64_t open(const std::string &appId, const std::string &title = "Window")
    {
        shell::TaskWindow window;
        window.appId = appId;
        window.title = title;
        window.pid = 4242;
        return windows.add(window);
    }

    test::TemporaryDirectory directory;
    std::string trashHome;
    test::FakeApplications applications;
    test::FakeTaskWindows windows;
    shell::TaskManager tasks{windows, applications, [](int64_t) { return shell::ProcessCommand(); }};
    test::DBusTestClient runtimeClient;
    FakeAppRuntime runtime{runtimeClient.connection.get()};
    shell::ApplicationLauncher launcher{dbus::Connection::session(core::mainLoop()),
                                        [] { return std::string("launch-token"); }};
    std::unique_ptr<shell::Dock> dock;
};

} // namespace

TEST_F(DockTest, LoadsThePinsAndForgetsUninstalledOnes)
{
    start("[Dock]\nPinned=terminal, gone, files\n");
    EXPECT_EQ(ids(), (std::vector<std::string>{DockModel::kLaunchpadId, "terminal", "files"}));
    EXPECT_TRUE(model().at(0).fixed);
    EXPECT_EQ(model().at(1).iconName, "terminal-icon");
    EXPECT_EQ(model().pinnedCount(), 3);
    EXPECT_EQ(savedPins(), (std::vector<std::string>{"terminal", "files"}));

    base::Settings settings(directory.filePath("shell.conf"));
    EXPECT_EQ(settings.intValue("Dock/IconSize"), 54);
    EXPECT_EQ(settings.intValue("Dock/Direction"), 1);
    EXPECT_EQ(settings.intValue("Dock/Style"), 0);
    EXPECT_TRUE(settings.boolValue("Dock/MinimizedArea"));
    EXPECT_EQ(settings.intValue("Dock/MinimizeEffect"), 0);
}

TEST_F(DockTest, KeepsAPinnedBundleWhileItIsGone)
{
    const std::string bundle = "/run/media/Image/Editor.app";
    const std::string icon = bundle + "/Contents/Resources/AppIcon.icns";
    start("[Dock]\nPinned=" + bundle + ", files\n");
    EXPECT_EQ(ids(), (std::vector<std::string>{DockModel::kLaunchpadId, bundle, "files"}));
    EXPECT_TRUE(model().at(1).missing);
    EXPECT_EQ(model().at(1).visibleName, "Editor");
    EXPECT_EQ(savedPins(), (std::vector<std::string>{bundle, "files"}));

    applications.addBundle(bundle, "Editor", icon);
    applications.scan();
    ASSERT_TRUE(test::runUntil([this] { return !model().at(1).missing; }));
    EXPECT_FALSE(model().at(1).uninstalled);
    EXPECT_EQ(model().at(1).iconName, icon);

    applications.remove(bundle);
    applications.scan();
    ASSERT_TRUE(test::runUntil([this] { return model().at(1).missing; }));
    EXPECT_TRUE(model().at(1).isPinned);
    EXPECT_EQ(model().at(1).iconName, icon);
    EXPECT_EQ(savedPins(), (std::vector<std::string>{bundle, "files"}));

    std::vector<std::string> launched;
    model().launched = [&launched](const std::string &id) { launched.push_back(id); };
    model().clicked(bundle);
    ASSERT_TRUE(test::runUntil([&] { return !runtime.launched.empty(); }));
    EXPECT_EQ(runtime.launched.front(), bundle);
    EXPECT_EQ(launched, (std::vector<std::string>{bundle}));
    model().clicked(DockModel::kLaunchpadId);
    EXPECT_EQ(launched.size(), 1u);
}

TEST_F(DockTest, ShowsTheWindowsOwnIconWithoutADesktopEntry)
{
    start("[Dock]\nPinned=files\n");
    const uint64_t window = open("test.NoThemedIcon", "Tool");
    EXPECT_EQ(model().at(2).iconName, "application-x-executable");

    windows.change(window, [](shell::TaskWindow &info) { info.iconFile = "/run/icon.png"; }, shell::kIconChange);
    EXPECT_EQ(model().at(2).iconName, "/run/icon.png");

    windows.change(window, [](shell::TaskWindow &info) { info.iconFile.clear(); }, shell::kIconChange);
    EXPECT_EQ(model().at(2).iconName, "application-x-executable");
}

TEST_F(DockTest, FollowsTheIconThemeWithoutADesktopEntry)
{
    const std::string icons = base::paths::dataHome() + "/icons";
    std::filesystem::create_directories(icons);
    base::file::TemporaryDirectory theme(icons);
    ASSERT_TRUE(theme.isValid());
    ASSERT_TRUE(base::file::writeAtomically(theme.path() + "/index.theme",
                                           "[Icon Theme]\nDirectories=apps\n[apps]\nSize=54\nContext=Applications\n"));
    ASSERT_TRUE(base::file::writeAtomically(theme.path() + "/apps/test.portable.svg",
                                           R"(<svg xmlns="http://www.w3.org/2000/svg" width="54" height="54">)"
                                           R"(<rect width="54" height="54"/></svg>)"));

    start("[Dock]\nPinned=files\n");
    open("test.Portable", "Tool");
    EXPECT_EQ(model().at(2).iconName, "application-x-executable");

    const ui::Theme original = ui::Theme::current();
    ui::Theme themed = original;
    themed.iconTheme = std::filesystem::path(theme.path()).filename().string();
    ui::Theme::setCurrent(themed);
    EXPECT_EQ(model().at(2).iconName, "test.portable");

    ui::Theme::setCurrent(original);
    EXPECT_EQ(model().at(2).iconName, "application-x-executable");
}

TEST_F(DockTest, StartsFromTheDefaultPinsWithoutAList)
{
    applications.addSimple("cutefish-terminal", "Terminal");
    applications.scan();
    start();
    EXPECT_EQ(ids(), (std::vector<std::string>{DockModel::kLaunchpadId, "cutefish-terminal"}));
    shell::waitForFileThread();
    EXPECT_FALSE(base::Settings(directory.filePath("shell.conf")).contains("Dock/Pinned"));
}

TEST_F(DockTest, FollowsRunningApplications)
{
    start("[Dock]\nPinned=files\n");
    const uint64_t first = open("files", "Home");
    const uint64_t second = open("files", "Documents");
    const uint64_t loose = open("test.NoThemedIcon", "Tool");
    EXPECT_EQ(ids(), (std::vector<std::string>{DockModel::kLaunchpadId, "files", "test.NoThemedIcon"}));
    EXPECT_EQ(model().at(1).windows, (std::vector<uint64_t>{first, second}));
    EXPECT_EQ(model().at(2).visibleName, "Tool");
    EXPECT_EQ(model().at(2).iconName, "application-x-executable");
    EXPECT_FALSE(model().at(2).pinnable());

    windows.setActive(second);
    EXPECT_TRUE(model().at(1).isActive);

    windows.requests.clear();
    clickAndLand("files");
    EXPECT_EQ(windows.requests, (std::vector<std::string>{"minimize " + std::to_string(second)}));
    clickAndLand("files");
    EXPECT_EQ(windows.requests.back(), "activate " + std::to_string(first));

    windows.change(first, [](shell::TaskWindow &w) { w.hidden = true; }, shell::kStateChange);
    windows.requests.clear();
    model().clicked("files");
    EXPECT_EQ(windows.requests.front(), "unhide " + std::to_string(first));

    windows.remove(loose);
    windows.remove(first);
    windows.remove(second);
    EXPECT_EQ(ids(), (std::vector<std::string>{DockModel::kLaunchpadId, "files"}));
    EXPECT_TRUE(model().at(1).windows.empty());
}

TEST_F(DockTest, AClickOnTheWindowInTheDocumentTakesItAway)
{
    start("[Dock]\nPinned=files, editor\n");
    const uint64_t files = open("files", "Home");
    const uint64_t editor = open("editor", "Note");
    windows.setActive(files);
    windows.requests.clear();

    model().clicked("files");
    EXPECT_EQ(windows.requests, (std::vector<std::string>{"minimize " + std::to_string(files)}));

    clickAndLand("files");
    EXPECT_EQ(windows.requests.back(), "minimize " + std::to_string(files));
    EXPECT_TRUE(windows.window(files)->minimized);
    EXPECT_FALSE(windows.window(editor)->minimized);

    model().clicked("editor");
    EXPECT_EQ(windows.requests.back(), "activate " + std::to_string(editor));
}

TEST_F(DockTest, AClickOnABuriedWindowBringsItBack)
{
    start("[Dock]\nPinned=files\n");
    const uint64_t minimized = open("files", "Home");
    windows.setActive(minimized);
    clickAndLand("files");
    EXPECT_TRUE(windows.window(minimized)->minimized);
    windows.requests.clear();

    clickAndLand("files");
    EXPECT_EQ(windows.requests.back(), "activate " + std::to_string(minimized));
    EXPECT_FALSE(windows.window(minimized)->minimized);
    EXPECT_EQ(windows.activeWindow(), minimized);

    // Hidden by the application menu rather than minimized.
    model().clicked("files");
    EXPECT_EQ(windows.requests.back(), "minimize " + std::to_string(minimized));
    windows.change(minimized, [](shell::TaskWindow &w) {
        w.minimized = false;
        w.hidden = true;
    }, shell::kStateChange);
    windows.setActive(0);
    windows.requests.clear();

    model().clicked("files");
    EXPECT_EQ(windows.requests.front(), "unhide " + std::to_string(minimized));
    EXPECT_EQ(windows.requests.back(), "activate " + std::to_string(minimized));
}

TEST_F(DockTest, TheClickWalksEveryWindowOfAnApplication)
{
    start("[Dock]\nPinned=files\n");
    const uint64_t first = open("files", "Home");
    const uint64_t second = open("files", "Docs");
    const uint64_t third = open("files", "Src");
    windows.setActive(first);

    clickAndLand("files");
    EXPECT_EQ(windows.requests.back(), "minimize " + std::to_string(first));
    clickAndLand("files");
    EXPECT_EQ(windows.requests.back(), "activate " + std::to_string(second));
    clickAndLand("files");
    EXPECT_EQ(windows.requests.back(), "minimize " + std::to_string(second));
    clickAndLand("files");
    EXPECT_EQ(windows.requests.back(), "activate " + std::to_string(third));
    clickAndLand("files");
    EXPECT_EQ(windows.requests.back(), "minimize " + std::to_string(third));

    // Nothing of it is on screen now, so the clicks restore one after another.
    clickAndLand("files");
    EXPECT_EQ(windows.requests.back(), "activate " + std::to_string(first));
    clickAndLand("files");
    EXPECT_EQ(windows.requests.back(), "minimize " + std::to_string(first));
    clickAndLand("files");
    EXPECT_EQ(windows.requests.back(), "activate " + std::to_string(second));
}

TEST_F(DockTest, AClickNeverInventsAWindowState)
{
    start("[Dock]\nPinned=files\n");
    const uint64_t window = open("files", "Home");

    // Not in front, not buried: the click only brings it forward.
    windows.requests.clear();
    model().clicked("files");
    EXPECT_EQ(windows.requests, (std::vector<std::string>{"activate " + std::to_string(window)}));
    EXPECT_FALSE(windows.window(window)->minimized);

    // A window gone from the list leaves nothing to minimize: the click launches.
    windows.remove(window);
    ASSERT_TRUE(test::runUntil([&] { return model().at(1).windows.empty(); }));
    windows.requests.clear();
    runtime.launched.clear();
    model().clicked("files");
    EXPECT_TRUE(windows.requests.empty());
    ASSERT_TRUE(test::runUntil([&] { return !runtime.launched.empty(); }));
    EXPECT_EQ(runtime.launched.back(), "files");
}

TEST_F(DockTest, KeepsApplicationsThatRunWithoutWindows)
{
    start("[Dock]\nPinned=files\n");
    auto editor = std::make_unique<WindowlessApplication>("org.cutefish.Application.editor", "editor");
    ASSERT_TRUE(test::runUntil([&] { return model().indexOf("editor") >= 0; }));
    auto item = [&]() -> const shell::DockItem & { return model().at(model().indexOf("editor")); };
    EXPECT_TRUE(item().running);
    EXPECT_TRUE(item().windows.empty());
    EXPECT_EQ(item().visibleName, "Editor");

    const uint64_t window = open("editor");
    ASSERT_TRUE(test::runUntil([&] { return item().windows.size() == 1; }));
    windows.remove(window);
    ASSERT_TRUE(test::runUntil([&] { return item().windows.empty(); }));
    EXPECT_TRUE(item().running);

    std::vector<std::string> launched;
    model().launched = [&launched](const std::string &id) { launched.push_back(id); };
    model().clicked("editor");
    ASSERT_TRUE(test::runUntil([&] { return !runtime.launched.empty(); }));
    EXPECT_EQ(runtime.launched.front(), "editor");
    EXPECT_TRUE(launched.empty());
    model().quit("editor");
    ASSERT_TRUE(test::runUntil([&] { return editor->quits == 1; }));
    EXPECT_FALSE(dock->running().quit("terminal"));
    test::processPendingEvents();
    EXPECT_EQ(editor->quits, 1);

    model().pin("editor");
    EXPECT_TRUE(item().isPinned);
    model().unPin("editor");
    EXPECT_GE(model().indexOf("editor"), 0);

    editor->setShowsInDock(false);
    ASSERT_TRUE(test::runUntil([&] { return model().indexOf("editor") < 0; }));
    editor->setShowsInDock(true);
    ASSERT_TRUE(test::runUntil([&] { return model().indexOf("editor") >= 0; }));
    editor.reset();
    ASSERT_TRUE(test::runUntil([&] { return model().indexOf("editor") < 0; }));
}

TEST_F(DockTest, LaunchesAndQuitsThroughTheRuntime)
{
    applications.addSimple("capture", "Capture", {}, "StartupNotify=false\n");
    start("[Dock]\nPinned=editor, capture\n");
    bool hidden = false;
    model().hideLaunchpad = [&] { hidden = true; };
    std::vector<std::string> launched;
    model().launched = [&launched](const std::string &id) { launched.push_back(id); };
    model().clicked("editor");
    EXPECT_TRUE(hidden);
    ASSERT_TRUE(test::runUntil([&] { return !runtime.launched.empty(); }));
    EXPECT_EQ(runtime.launched.front(), "editor");
    EXPECT_EQ(launched, std::vector<std::string>{"editor"});
    EXPECT_EQ(runtime.tokens.front(), "launch-token");

    bool toggled = false;
    model().toggleLaunchpad = [&] { toggled = true; };
    model().clicked(DockModel::kLaunchpadId);
    EXPECT_TRUE(toggled);

    const uint64_t window = open("editor");
    model().quit("editor");
    EXPECT_EQ(windows.requests.back(), "quit " + std::to_string(window));

    model().clicked("capture");
    ASSERT_TRUE(test::runUntil([&] { return runtime.launched.size() == 2; }));
    EXPECT_EQ(runtime.launched.back(), "capture");
    EXPECT_EQ(launched, std::vector<std::string>{"editor"});
}

TEST_F(DockTest, OpensDroppedFilesWithAnApplicationThatTakesTheirTypes)
{
    applications.addSimple("viewer", "Viewer", {}, "MimeType=image/*;text/plain;inode/directory;\n");
    start("[Dock]\nPinned=viewer, editor\n");
    EXPECT_TRUE(model().opensFiles("viewer", {"image/png", "inode/directory"}));
    EXPECT_TRUE(model().opensFiles("viewer", {"text/x-csrc"}));
    EXPECT_FALSE(model().opensFiles("viewer", {"image/png", "audio/mpeg"}));
    EXPECT_FALSE(model().opensFiles("editor", {"image/png"}));
    EXPECT_FALSE(model().opensFiles(DockModel::kLaunchpadId, {"image/png"}));

    EXPECT_TRUE(model().openFiles("viewer", {"/srv/a.png", "/srv/b"}));
    ASSERT_TRUE(test::runUntil([&] { return !runtime.launched.empty(); }));
    EXPECT_EQ(runtime.launched.back(), "viewer");
    EXPECT_EQ(runtime.arguments.back(), (std::vector<std::string>{"/srv/a.png", "/srv/b"}));
}

TEST_F(DockTest, PinsMovesAndDrops)
{
    start("[Dock]\nPinned=files\n");
    open("terminal");
    open("editor");
    EXPECT_EQ(ids(), (std::vector<std::string>{DockModel::kLaunchpadId, "files", "terminal", "editor"}));

    model().pin("editor");
    EXPECT_EQ(ids(), (std::vector<std::string>{DockModel::kLaunchpadId, "files", "editor", "terminal"}));
    EXPECT_EQ(savedPins(), (std::vector<std::string>{"files", "editor"}));

    model().move(2, 1);
    EXPECT_EQ(ids(), (std::vector<std::string>{DockModel::kLaunchpadId, "editor", "files", "terminal"}));
    model().move(1, 0);
    EXPECT_EQ(ids()[0], DockModel::kLaunchpadId);
    model().move(1, 3, true);
    EXPECT_EQ(ids(), (std::vector<std::string>{DockModel::kLaunchpadId, "editor", "files", "terminal"}));

    EXPECT_TRUE(model().dropApplication("terminal", 1, true));
    EXPECT_EQ(ids(), (std::vector<std::string>{DockModel::kLaunchpadId, "terminal", "editor", "files"}));
    EXPECT_EQ(savedPins(), (std::vector<std::string>{"terminal", "editor", "files"}));

    model().unPin("terminal");
    EXPECT_EQ(ids(), (std::vector<std::string>{DockModel::kLaunchpadId, "editor", "files", "terminal"}));
    EXPECT_FALSE(model().at(3).isPinned);

    EXPECT_TRUE(model().insert("/usr/share/applications/terminal.desktop", 1));
    EXPECT_EQ(ids(), (std::vector<std::string>{DockModel::kLaunchpadId, "terminal", "editor", "files"}));
}

TEST_F(DockTest, ServesOrgCutefishDock)
{
    start("[Dock]\nPinned=files\n");
    ASSERT_TRUE(dock->registerService());

    test::DBusTestClient settings;
    settings.call("org.cutefish.Dock", "/Dock", "org.cutefish.Dock", "setDirection", int32_t(0));
    settings.call("org.cutefish.Dock", "/Dock", "org.cutefish.Dock", "setGlassTint", 3.0);
    EXPECT_EQ(dock->settings().direction(), shell::DockSettings::Left);
    EXPECT_EQ(dock->settings().glassTint(), 1.0);

    const std::string xml = settings.introspect("org.cutefish.Dock", "/Dock");
    EXPECT_NE(xml.find("name=\"direction\""), std::string::npos);

    shell::waitForFileThread();
    base::Settings saved(directory.filePath("shell.conf"));
    EXPECT_EQ(saved.intValue("Dock/Direction", -1), 0);
    EXPECT_EQ(saved.doubleValue("Dock/GlassTint"), 1.0);
}

TEST_F(DockTest, MagnificationIsOnWithASizeAndItIsSaved)
{
    start("[Dock]\nPinned=files\n");
    ASSERT_TRUE(dock->registerService());
    EXPECT_EQ(0, dock->settings().magnifiedIconSize());
    EXPECT_FALSE(dock->settings().magnification());
    shell::waitForFileThread();
    EXPECT_EQ(0, base::Settings(directory.filePath("shell.conf")).intValue("Dock/MagnifiedIconSize", -1));

    int changes = 0;
    const base::Subscription subscription = dock->settings().magnifiedIconSizeChanged.connect([&] { ++changes; });
    test::DBusTestClient settings;
    settings.call("org.cutefish.Dock", "/Dock", "org.cutefish.Dock", "setMagnifiedIconSize", int32_t(110));
    EXPECT_EQ(110, dock->settings().magnifiedIconSize());
    EXPECT_TRUE(dock->settings().magnification());
    EXPECT_EQ(1, changes);
    dock->settings().setIconSize(110);
    EXPECT_TRUE(dock->settings().magnification());
    dock->settings().setIconSize(54);

    test::runFor(std::chrono::milliseconds(400));
    shell::waitForFileThread();
    EXPECT_EQ(110, base::Settings(directory.filePath("shell.conf")).intValue("Dock/MagnifiedIconSize"));
    const std::string xml = settings.introspect("org.cutefish.Dock", "/Dock");
    EXPECT_EQ(std::string::npos, xml.find("\"setMagnification\""));
}

TEST_F(DockTest, KeepsMinimizedWindowsBesideTheTrash)
{
    start();
    shell::MinimizedWindows &minimized = dock->minimizedWindows();
    const uint64_t window = open("editor", "Notes");
    windows.change(window, [](shell::TaskWindow &w) {
        w.minimized = true;
        w.geometry = base::Rect(0, 0, 400, 200);
    }, shell::kStateChange);
    ASSERT_EQ(minimized.count(), 1);
    EXPECT_FALSE(minimized.entries()[0].landed);
    EXPECT_TRUE(minimized.entries()[0].flownIn);
    EXPECT_EQ(minimized.title(0), "Notes");
    EXPECT_EQ(minimized.iconName(0), "editor-icon");
    EXPECT_DOUBLE_EQ(minimized.aspect(0), 2.0);
    windows.minimizeLanded(window);
    EXPECT_TRUE(minimized.entries()[0].landed);

    windows.requests.clear();
    minimized.restore(window);
    EXPECT_EQ(windows.requests, (std::vector<std::string>{"activate " + std::to_string(window)}));
    std::vector<uint64_t> restored;
    minimized.onRestore = [&restored](uint64_t id) { restored.push_back(id); };
    windows.change(window, [](shell::TaskWindow &w) { w.minimized = false; }, shell::kStateChange);
    EXPECT_EQ(minimized.count(), 0);
    EXPECT_EQ(restored, std::vector<uint64_t> {window});
    minimized.onRestore = nullptr;

    windows.change(window, [](shell::TaskWindow &w) { w.minimized = true; }, shell::kStateChange);
    EXPECT_TRUE(test::runUntil([&] { return minimized.entries()[0].landed; }));

    dock->settings().setMinimizedArea(false);
    EXPECT_EQ(minimized.count(), 0);
    dock->settings().setMinimizedArea(true);
    ASSERT_EQ(minimized.count(), 1);
    EXPECT_TRUE(minimized.entries()[0].landed);
    EXPECT_FALSE(minimized.entries()[0].flownIn);
}

TEST_F(DockTest, SeesSomethingInAnyTrash)
{
    // A volume mounted at <directory>/volume with the user's trash on it.
    const std::string volume = directory.filePath("volume");
    std::filesystem::create_directories(volume);
    directory.write("mountinfo", "36 35 98:0 / " + volume + " rw,noatime - ext4 /dev/sda1 rw\n"
                                 "37 35 0:5 / /proc rw - proc proc rw\n");
    start();
    shell::TrashMonitor &trash = dock->trash();
    test::runFor(std::chrono::milliseconds(50));
    EXPECT_TRUE(trash.isEmpty());

    const std::string files = volume + "/.Trash-" + std::to_string(getuid()) + "/files";
    std::filesystem::create_directories(files);
    directory.write("volume/.Trash-" + std::to_string(getuid()) + "/files/note.txt", "x");
    EXPECT_TRUE(test::runUntil([&] { return !trash.isEmpty(); }));

    std::filesystem::remove(files + "/note.txt");
    EXPECT_TRUE(test::runUntil([&] { return trash.isEmpty(); }));

    std::filesystem::create_directories(trashHome + "/files");
    test::runFor(std::chrono::milliseconds(100));
    directory.write("Trash/files/old.txt", "x");
    EXPECT_TRUE(test::runUntil([&] { return !trash.isEmpty(); }));
}

TEST_F(DockTest, LeavesVolumesTheUserCannotRead)
{
    if (getuid() == 0)
        GTEST_SKIP() << "permissions do not apply to root";

    const std::string uid = std::to_string(getuid());
    const std::string locked = directory.filePath("credentials");
    const std::string hidden = directory.filePath("hidden");
    std::filesystem::create_directories(locked);
    std::filesystem::create_directories(hidden + "/.Trash-" + uid + "/files");
    directory.write("hidden/.Trash-" + uid + "/files/note.txt", "x");
    std::filesystem::permissions(locked, std::filesystem::perms::none);
    std::filesystem::permissions(hidden, std::filesystem::perms::owner_exec);
    directory.write("mountinfo", "36 35 0:40 / " + locked + " ro,nosuid - ramfs none rw\n"
                                 "37 35 98:0 / " + hidden + " rw,noatime - ext4 /dev/sda1 rw\n");
    start();
    shell::TrashMonitor &trash = dock->trash();
    EXPECT_TRUE(test::runUntil([&] { return !trash.isEmpty(); }));
    test::runFor(std::chrono::milliseconds(50));
    EXPECT_FALSE(trash.isRetrying());

    std::filesystem::remove(hidden + "/.Trash-" + uid + "/files/note.txt");
    EXPECT_TRUE(test::runUntil([&] { return trash.isEmpty(); }));
    EXPECT_FALSE(trash.isRetrying());

    std::filesystem::permissions(locked, std::filesystem::perms::owner_all);
    std::filesystem::permissions(hidden, std::filesystem::perms::owner_all);
}

TEST_F(DockTest, WatchesOnlyVolumesThatCanHoldATrash)
{
    if (getuid() == 0)
        GTEST_SKIP() << "permissions do not apply to root";

    // Every file made in a memory-backed folder or a system place would wake
    // the compositor, and none of them holds a trash.
    const std::string memory = directory.filePath("tmp");
    const std::string stick = directory.filePath("media/u/stick");
    const std::string data = directory.filePath("mnt/data");
    const std::string runtime = "/run/user/" + std::to_string(getuid());
    for (const std::string &path : {memory, stick, data})
        std::filesystem::create_directories(path);
    const std::string table = "21 1 8:2 / / rw,relatime - ext4 /dev/sda2 rw\n"
                              "22 21 0:21 / /proc rw,nosuid - proc proc rw\n"
                              "23 21 0:30 / " + memory + " rw,nosuid - tmpfs tmpfs rw\n"
                              "24 21 0:31 / " + runtime + " rw,nosuid - fuse.app app rw\n"
                              "25 21 8:17 / " + stick + " rw,nosuid - vfat /dev/sdb1 rw\n"
                              "26 21 8:33 / " + data + " rw,relatime - ext4 /dev/sdc1 rw\n";
    directory.write("mountinfo", table);

    const shell::TrashMonitor::State state =
            shell::TrashMonitor::look(directory.filePath("mountinfo"), directory.filePath("Trash"));
    EXPECT_FALSE(state.entries.contains("/"));
    EXPECT_FALSE(state.entries.contains("/proc"));
    EXPECT_FALSE(state.entries.contains(memory));
    EXPECT_FALSE(state.entries.contains(runtime));
    EXPECT_TRUE(state.entries.contains(stick));
    EXPECT_TRUE(state.entries.contains(data));
}

// The two dock sizes are separate settings: Dock/IconSize is what an icon measures,
// Dock/BackgroundSize is what the rounded container measures. Neither is derived from the
// other at run time, and setting one leaves the other's number - in memory and in the
// file - exactly where it was.
TEST_F(DockTest, TheIconSizeAndTheBackgroundSizeAreIndependent)
{
    start("[Dock]\nPinned=files\nIconSize=54\nBackgroundSize=120\n");
    ASSERT_TRUE(dock->registerService());
    shell::waitForFileThread();
    ASSERT_EQ(54, dock->settings().iconSize());
    ASSERT_EQ(120, dock->settings().backgroundSize());

    int iconChanges = 0;
    int backgroundChanges = 0;
    const base::Subscription icons = dock->settings().iconSizeChanged.connect([&] { ++iconChanges; });
    const base::Subscription backgrounds =
            dock->settings().backgroundSizeChanged.connect([&] { ++backgroundChanges; });

    const auto stored = [&] {
        // Both setters save on a debounce, so the number a person stopped on is what
        // lands in the file; the wait lets that timer go off before the file is read.
        test::runFor(std::chrono::milliseconds(400));
        shell::waitForFileThread();
        base::Settings saved(directory.filePath("shell.conf"));
        return std::pair<int64_t, int64_t>(saved.intValue("Dock/IconSize", -1),
                                           saved.intValue("Dock/BackgroundSize", -1));
    };
    ASSERT_EQ((std::pair<int64_t, int64_t>{54, 120}), stored());

    // 1. Icons raised, background held: the container keeps its own number and the
    // thickness it is drawn at, and only the icon key moves.
    dock->settings().setIconSize(96);
    EXPECT_EQ(120, dock->settings().backgroundSize());
    EXPECT_EQ(120, shell::DockMetrics::forSizes(96, 120).thickness());
    EXPECT_EQ(1, iconChanges);
    EXPECT_EQ(0, backgroundChanges);
    EXPECT_EQ((std::pair<int64_t, int64_t>{96, 120}), stored());

    // 2. Icons lowered, background held.
    dock->settings().setIconSize(36);
    EXPECT_EQ(120, dock->settings().backgroundSize());
    EXPECT_EQ(120, shell::DockMetrics::forSizes(36, 120).thickness());
    EXPECT_EQ(2, iconChanges);
    EXPECT_EQ(0, backgroundChanges);
    EXPECT_EQ((std::pair<int64_t, int64_t>{36, 120}), stored());

    // 3. Background raised, icons held. The container thickens and no icon is rescaled.
    dock->settings().setBackgroundSize(180);
    EXPECT_EQ(36, dock->settings().iconSize());
    EXPECT_EQ(180, dock->settings().backgroundSize());
    const shell::DockMetrics thin = shell::DockMetrics::forSizes(36, 120);
    const shell::DockMetrics thick = shell::DockMetrics::forSizes(36, 180);
    EXPECT_EQ(180, thick.thickness());
    EXPECT_EQ(thin.iconSize, thick.iconSize);
    EXPECT_EQ(thin.iconGap, thick.iconGap);
    EXPECT_EQ(thin.dotSize, thick.dotSize);
    EXPECT_EQ(thin.dotGap, thick.dotGap);
    EXPECT_EQ(2, iconChanges);
    EXPECT_EQ(1, backgroundChanges);
    EXPECT_EQ((std::pair<int64_t, int64_t>{36, 180}), stored());

    // 4. Background lowered, icons held.
    dock->settings().setBackgroundSize(70);
    EXPECT_EQ(36, dock->settings().iconSize());
    EXPECT_EQ(70, shell::DockMetrics::forSizes(36, 70).thickness());
    EXPECT_EQ(2, iconChanges);
    EXPECT_EQ(2, backgroundChanges);
    EXPECT_EQ((std::pair<int64_t, int64_t>{36, 70}), stored());

    // 5. Both moved one after the other, each to its own number.
    dock->settings().setIconSize(64);
    dock->settings().setBackgroundSize(150);
    EXPECT_EQ(64, dock->settings().iconSize());
    EXPECT_EQ(150, dock->settings().backgroundSize());
    EXPECT_EQ(150, shell::DockMetrics::forSizes(64, 150).thickness());
    EXPECT_EQ(3, iconChanges);
    EXPECT_EQ(3, backgroundChanges);
    EXPECT_EQ((std::pair<int64_t, int64_t>{64, 150}), stored());
}

// 6. A restarted shell reads both numbers back. A reboot reads the same file off the same
// disk, which is what the installed VM check covers.
TEST_F(DockTest, BothDockSizesComeBackAfterTheShellRestarts)
{
    start("[Dock]\nPinned=files\nIconSize=54\nBackgroundSize=86\n");
    dock->settings().setIconSize(90);
    dock->settings().setBackgroundSize(200);
    test::runFor(std::chrono::milliseconds(400));
    shell::waitForFileThread();
    base::Settings saved(directory.filePath("shell.conf"));
    ASSERT_EQ(90, saved.intValue("Dock/IconSize", -1));
    ASSERT_EQ(200, saved.intValue("Dock/BackgroundSize", -1));

    start();
    EXPECT_EQ(90, dock->settings().iconSize());
    EXPECT_EQ(200, dock->settings().backgroundSize());
    EXPECT_EQ(200, shell::DockMetrics::forSizes(90, dock->settings().backgroundSize()).thickness());
}

// A config written before the container had its own key drew a dock as thick as its icon
// row needed. Upgrading must not move a pixel of that dock, so the missing key is filled
// in with the size the icons already produced, then stored as itself.
TEST_F(DockTest, AFileFromBeforeTheBackgroundSizeKeepsItsDock)
{
    start("[Dock]\nPinned=files\nIconSize=70\n");
    shell::waitForFileThread();
    const shell::DockMetrics legacy = shell::DockMetrics::forIconSize(70);
    EXPECT_EQ(legacy.thickness(), dock->settings().backgroundSize());

    const shell::DockMetrics now = shell::DockMetrics::forSizes(70, dock->settings().backgroundSize());
    EXPECT_EQ(legacy.thickness(), now.thickness());
    EXPECT_EQ(legacy.edgePadding, now.edgePadding);
    EXPECT_EQ(legacy.outerPadding, now.outerPadding);
    EXPECT_EQ(legacy.lengthPadding, now.lengthPadding);
    EXPECT_EQ(legacy.iconGap, now.iconGap);
    EXPECT_EQ(legacy.dotSize, now.dotSize);
    EXPECT_EQ(legacy.dotGap, now.dotGap);

    EXPECT_EQ(legacy.thickness(), base::Settings(directory.filePath("shell.conf")).intValue("Dock/BackgroundSize", -1));
    // and from then on the two are moved apart
    dock->settings().setIconSize(110);
    EXPECT_EQ(legacy.thickness(), dock->settings().backgroundSize());

    // An icon size the control cannot name drew a container larger than the control's own
    // ceiling. Such a file keeps the dock it had: the ceiling belongs to the icons, so the
    // stored number is read back whole instead of the container being cut down around them.
    const int oversized = 200;
    start("[Dock]\nPinned=files\nIconSize=" + std::to_string(oversized) + "\n");
    shell::waitForFileThread();
    const shell::DockMetrics huge = shell::DockMetrics::forIconSize(oversized);
    EXPECT_GT(huge.thickness(), shell::DockSettings::kLargestBackgroundSize);
    EXPECT_EQ(huge.thickness(), dock->settings().backgroundSize());
    EXPECT_EQ(huge.thickness(), base::Settings(directory.filePath("shell.conf")).intValue("Dock/BackgroundSize", -1));
    const shell::DockMetrics drawn = shell::DockMetrics::forSizes(oversized, dock->settings().backgroundSize());
    EXPECT_EQ(huge.thickness(), drawn.thickness());
    EXPECT_EQ(huge.edgePadding, drawn.edgePadding);
    EXPECT_EQ(huge.outerPadding, drawn.outerPadding);
    EXPECT_EQ(huge.lengthPadding, drawn.lengthPadding);
}

// The container has a range of its own, and a floor that belongs to the drawing rather
// than to the stored value: a background thinner than the icon row is never allowed to
// clip the icons, and the number a person set is still what the file holds.
TEST_F(DockTest, TheBackgroundSizeHasARangeAndAFloorThatDoesNotClip)
{
    start("[Dock]\nPinned=files\nIconSize=54\nBackgroundSize=999\n");
    EXPECT_EQ(shell::DockSettings::kLargestBackgroundSize, dock->settings().backgroundSize());
    start("[Dock]\nPinned=files\nIconSize=54\nBackgroundSize=2\n");
    EXPECT_EQ(shell::DockSettings::kSmallestBackgroundSize, dock->settings().backgroundSize());

    dock->settings().setBackgroundSize(500);
    EXPECT_EQ(shell::DockSettings::kLargestBackgroundSize, dock->settings().backgroundSize());
    dock->settings().setBackgroundSize(0);
    EXPECT_EQ(shell::DockSettings::kSmallestBackgroundSize, dock->settings().backgroundSize());

    dock->settings().setIconSize(shell::DockMetrics::kLargestIconSize);
    dock->settings().setBackgroundSize(shell::DockSettings::kSmallestBackgroundSize);
    EXPECT_EQ(shell::DockSettings::kSmallestBackgroundSize, dock->settings().backgroundSize());
    const shell::DockMetrics metrics =
            shell::DockMetrics::forSizes(shell::DockMetrics::kLargestIconSize,
                                         shell::DockSettings::kSmallestBackgroundSize);
    EXPECT_EQ(shell::DockMetrics::kLargestIconSize, metrics.iconSize);
    EXPECT_EQ(shell::DockMetrics::minimumBackgroundSize(shell::DockMetrics::kLargestIconSize), metrics.thickness());
    EXPECT_GE(metrics.thickness(), shell::DockMetrics::minimumBackgroundSize(metrics.iconSize));
    // The write is debounced, so the loop has to run before the file holds it.
    test::runFor(std::chrono::milliseconds(400));
    shell::waitForFileThread();
    EXPECT_EQ(shell::DockSettings::kSmallestBackgroundSize,
              base::Settings(directory.filePath("shell.conf")).intValue("Dock/BackgroundSize", -1));
}

// The setting belongs to the same D-Bus service the rest of the dock answers to, so any
// front end - Settings, a script, a shortcut - can drive it, and driving it never touches
// the icon size.
TEST_F(DockTest, TheBackgroundSizeIsSetOverTheDockService)
{
    start("[Dock]\nPinned=files\nIconSize=54\nBackgroundSize=86\n");
    ASSERT_TRUE(dock->registerService());

    int iconChanges = 0;
    int backgroundChanges = 0;
    const base::Subscription icons = dock->settings().iconSizeChanged.connect([&] { ++iconChanges; });
    const base::Subscription backgrounds =
            dock->settings().backgroundSizeChanged.connect([&] { ++backgroundChanges; });

    test::DBusTestClient client;
    client.call("org.cutefish.Dock", "/Dock", "org.cutefish.Dock", "setBackgroundSize", int32_t(140));
    EXPECT_EQ(140, dock->settings().backgroundSize());
    EXPECT_EQ(54, dock->settings().iconSize());
    EXPECT_EQ(1, backgroundChanges);
    EXPECT_EQ(0, iconChanges);

    const std::string xml = client.introspect("org.cutefish.Dock", "/Dock");
    EXPECT_NE(xml.find("name=\"backgroundSize\""), std::string::npos);
    EXPECT_NE(xml.find("setBackgroundSize"), std::string::npos);

    test::runFor(std::chrono::milliseconds(400));
    shell::waitForFileThread();
    base::Settings saved(directory.filePath("shell.conf"));
    EXPECT_EQ(140, saved.intValue("Dock/BackgroundSize", -1));
    EXPECT_EQ(54, saved.intValue("Dock/IconSize", -1));

    // The other way round: the icon size over the same service leaves the container.
    client.call("org.cutefish.Dock", "/Dock", "org.cutefish.Dock", "setIconSize", int32_t(72));
    EXPECT_EQ(72, dock->settings().iconSize());
    EXPECT_EQ(140, dock->settings().backgroundSize());
    test::runFor(std::chrono::milliseconds(400));
    shell::waitForFileThread();
    base::Settings back(directory.filePath("shell.conf"));
    EXPECT_EQ(72, back.intValue("Dock/IconSize", -1));
    EXPECT_EQ(140, back.intValue("Dock/BackgroundSize", -1));
}

// The whole of what the two controls can ask for, checked apart from any window: an icon
// size never changes the container it sits in, and a container never rescales an icon.
TEST(DockMetricsTest, IconSizesLeaveTheContainerSizeWhereTheBackgroundPutIt)
{
    // The control's own ceiling is thick enough for every icon size in its range, so the
    // container is drawn exactly at the number it was set to and has ground of its own to
    // hold. A container thinner than an icon row is the other case, and its end padding
    // belongs to the row rather than to the number - which AThinContainerStillHoldsItsIcons
    // and TheThinnestDockHugsItsIconsOnEverySide are for.
    const int background = shell::DockMetrics::kLargestBackgroundSize;
    const shell::DockMetrics first = shell::DockMetrics::forSizes(shell::DockMetrics::kSmallestIconSize, background);
    for (int iconSize = shell::DockMetrics::kSmallestIconSize; iconSize <= shell::DockMetrics::kLargestIconSize;
         ++iconSize) {
        const shell::DockMetrics metrics = shell::DockMetrics::forSizes(iconSize, background);
        EXPECT_EQ(background, metrics.thickness()) << "icon size " << iconSize;
        EXPECT_EQ(first.lengthPadding, metrics.lengthPadding) << "icon size " << iconSize;
        EXPECT_EQ(iconSize, metrics.iconSize);
        // Room for the icon row, its dots and one pixel either side: never clipped.
        EXPECT_GE(metrics.thickness(), shell::DockMetrics::minimumBackgroundSize(iconSize))
                << "icon size " << iconSize;
    }
}

TEST(DockMetricsTest, BackgroundSizesLeaveTheIconsWhereTheIconSizePutThem)
{
    const int iconSize = 64;
    const shell::DockMetrics first = shell::DockMetrics::forIconSize(iconSize);
    for (int background = shell::DockMetrics::kSmallestBackgroundSize;
         background <= shell::DockSettings::kLargestBackgroundSize; ++background) {
        const shell::DockMetrics metrics = shell::DockMetrics::forSizes(iconSize, background);
        EXPECT_EQ(iconSize, metrics.iconSize) << "background " << background;
        EXPECT_EQ(first.iconGap, metrics.iconGap) << "background " << background;
        EXPECT_EQ(first.pitch(), metrics.pitch()) << "background " << background;
        EXPECT_EQ(first.dotSize, metrics.dotSize) << "background " << background;
        EXPECT_EQ(first.bounceHeight(), metrics.bounceHeight()) << "background " << background;
        // The gap under the running dots is the one number a thinner container takes back:
        // a dock dragged down to its floor is a dock asked to touch its icons, and a dot
        // against an icon is still a dot. It is never widened, never driven negative, and at
        // or above the dock the icons draw for themselves it is left exactly as it was.
        EXPECT_LE(metrics.dotGap, first.dotGap) << "background " << background;
        EXPECT_LE(0, metrics.dotGap) << "background " << background;
        if (background >= shell::DockMetrics::defaultBackgroundSize(iconSize))
            EXPECT_EQ(first.dotGap, metrics.dotGap) << "background " << background;
        // A background thinner than the row is drawn at the row's own floor, so that the
        // icons and their dots keep their pixels instead of being clipped. Everything at
        // or above the floor is drawn at exactly the number that was set.
        const int drawn = std::max(background, shell::DockMetrics::minimumBackgroundSize(iconSize));
        EXPECT_EQ(drawn, metrics.thickness()) << "background " << background;
        EXPECT_LE(shell::DockMetrics::kMinimumBackgroundPadding, metrics.edgePadding)
                << "background " << background;
        EXPECT_LE(shell::DockMetrics::kMinimumBackgroundPadding, metrics.outerPadding)
                << "background " << background;
    }
}

// The container is the icons' ground, so it has to grow out of it in every direction at
// once. Spending the extra room mostly on the desktop side - which is what one fifth to
// the dot side did - moved the icon row away from the screen edge by only a fifth of each
// step while the container moved by the whole of it, so a dock made twice as thick ended
// with its icons against the edge it floats off. Whatever the container gains, both sides
// of the row gain it, and the row keeps the place it had inside the ground it stands on.
TEST(DockMetricsTest, TheBackgroundGrowsFromTheIconsOutwards)
{
    for (int iconSize = shell::DockMetrics::kSmallestIconSize;
         iconSize <= shell::DockMetrics::kLargestIconSize; ++iconSize) {
        const int own = shell::DockMetrics::defaultBackgroundSize(iconSize);
        const shell::DockMetrics shipped = shell::DockMetrics::forSizes(iconSize, own);
        // Where the row sits inside its container at the size the icons draw for
        // themselves. Everything below has to keep this, whatever the number becomes.
        const int shippedOffset = (shipped.edgePadding + shipped.dotSize + shipped.dotGap) - shipped.outerPadding;
        for (int background = own; background <= shell::DockSettings::kLargestBackgroundSize; ++background) {
            const shell::DockMetrics metrics = shell::DockMetrics::forSizes(iconSize, background);
            const int atEdge = metrics.edgePadding - shipped.edgePadding;
            const int atOuter = metrics.outerPadding - shipped.outerPadding;
            // Nothing is taken from one side to pay for the other, and neither side is
            // given the step and the other nothing - one pixel is as uneven as it gets,
            // because a pixel cannot always be shared.
            EXPECT_LE(0, atEdge) << "background " << background << " icon " << iconSize;
            EXPECT_LE(0, atOuter) << "background " << background << " icon " << iconSize;
            EXPECT_LE(std::abs(atEdge - atOuter), 1) << "background " << background << " icon " << iconSize;
            // And so the row does not travel: its distance from the middle of the
            // container is the distance it had before the container was moved.
            const int offset = (metrics.edgePadding + metrics.dotSize + metrics.dotGap) - metrics.outerPadding;
            EXPECT_LE(std::abs(offset - shippedOffset), 1) << "background " << background << " icon " << iconSize;
        }
    }
}

// At the base icon size the shipped dock already centred its icons - 16 px of ground at
// either side of the row - so that is the number every thicker container is held to
// exactly, not approximately, across the whole of what the control can ask for.
TEST(DockMetricsTest, TheIconsSitInTheMiddleOfTheContainerTheyAreGiven)
{
    const int iconSize = shell::DockMetrics::kBaseIconSize;
    for (int background = shell::DockMetrics::defaultBackgroundSize(iconSize);
         background <= shell::DockSettings::kLargestBackgroundSize; ++background) {
        const shell::DockMetrics metrics = shell::DockMetrics::forSizes(iconSize, background);
        const int middle = metrics.edgePadding + metrics.dotSize + metrics.dotGap + metrics.iconSize / 2;
        EXPECT_LE(std::abs(2 * middle - metrics.thickness()), 1)
                << "background " << background << ": icons end at " << middle << " of " << metrics.thickness();
    }
}

// A container thinner than the icons' own dock has no ground left to share out. It keeps
// its pixel of ground at either side and lets the bounce play outside it, rather than
// centring the row by cutting into the icons or their dots.
TEST(DockMetricsTest, AThinContainerStillHoldsItsIcons)
{
    for (int iconSize = shell::DockMetrics::kSmallestIconSize;
         iconSize <= shell::DockMetrics::kLargestIconSize; ++iconSize) {
        const int floor = shell::DockMetrics::minimumBackgroundSize(iconSize);
        const shell::DockMetrics shipped =
                shell::DockMetrics::forSizes(iconSize, shell::DockMetrics::defaultBackgroundSize(iconSize));
        for (int background = shell::DockMetrics::kSmallestBackgroundSize; background < floor; ++background) {
            const shell::DockMetrics metrics = shell::DockMetrics::forSizes(iconSize, background);
            EXPECT_EQ(floor, metrics.thickness()) << "background " << background << " icon " << iconSize;
            EXPECT_LE(shell::DockMetrics::kMinimumBackgroundPadding, metrics.edgePadding)
                    << "background " << background << " icon " << iconSize;
            EXPECT_LE(shell::DockMetrics::kMinimumBackgroundPadding, metrics.outerPadding)
                    << "background " << background << " icon " << iconSize;
            // The floor is the row and nothing else: the icons, their dots against them, and
            // a pixel of ground at either side.
            EXPECT_EQ(iconSize + metrics.dotSize + 2 * shell::DockMetrics::kMinimumBackgroundPadding,
                      metrics.thickness())
                    << "background " << background << " icon " << iconSize;
            // Getting there takes ground off both sides and never adds any to one of them,
            // so the row does not swing towards the desktop on its way down.
            EXPECT_LE(metrics.edgePadding, shipped.edgePadding)
                    << "background " << background << " icon " << iconSize;
            EXPECT_LE(metrics.outerPadding, shipped.outerPadding)
                    << "background " << background << " icon " << iconSize;
            EXPECT_LE(metrics.lengthPadding, shipped.lengthPadding)
                    << "background " << background << " icon " << iconSize;
        }
    }
}

// The floor of the container control is the point where the dock is nothing but its icons.
// A person who drags it there is asking for a dock that hugs them, and the old floor kept
// a band of empty glass the width of the dot's gap along the row and a full ground at its
// ends - padding nobody asked for and no dock of this design wears. At the floor the dock
// touches its icons on all four sides: a pixel above, a pixel below, a pixel at either end.
TEST(DockMetricsTest, TheThinnestDockHugsItsIconsOnEverySide)
{
    for (int iconSize = shell::DockMetrics::kSmallestIconSize;
         iconSize <= shell::DockMetrics::kLargestIconSize; ++iconSize) {
        const shell::DockMetrics metrics =
                shell::DockMetrics::forSizes(iconSize, shell::DockMetrics::kSmallestBackgroundSize);
        const shell::DockMetrics shipped =
                shell::DockMetrics::forSizes(iconSize, shell::DockMetrics::defaultBackgroundSize(iconSize));
        // Thinner than the dock the icons draw for themselves, wherever the icon size puts
        // that - which is the whole point of the control having a floor of its own.
        EXPECT_LE(metrics.thickness(), shipped.thickness()) << "icon " << iconSize;
        // The row and its dots, plus one pixel of ground at either side. Not one pixel more.
        EXPECT_EQ(metrics.iconSize + metrics.dotSize + 2 * shell::DockMetrics::kMinimumBackgroundPadding,
                  metrics.thickness())
                << "icon " << iconSize;
        EXPECT_EQ(shell::DockMetrics::kMinimumBackgroundPadding, metrics.edgePadding) << "icon " << iconSize;
        EXPECT_EQ(shell::DockMetrics::kMinimumBackgroundPadding, metrics.outerPadding) << "icon " << iconSize;
        // The dot is against its icon rather than floating under it, and the ends of the row
        // are given the same treatment: the padding there follows the ground the row has
        // left, so a dock that hugs its icons top and bottom hugs them left and right too.
        EXPECT_EQ(0, metrics.dotGap) << "icon " << iconSize;
        EXPECT_LE(metrics.lengthPadding, 2 * shell::DockMetrics::kMinimumBackgroundPadding)
                << "icon " << iconSize << ": ends at " << metrics.lengthPadding;
        EXPECT_LE(shell::DockMetrics::kMinimumBackgroundPadding, metrics.lengthPadding) << "icon " << iconSize;
    }
}

// The gap the placement control names is the gap the glass keeps: the container's own edge lies
// on it, whatever the container's thickness. It used to be held by a middle taken from the
// container the base icons once drew, so a dock thinner than that baseline floated away from the
// edge of the screen instead of closing on it - 13 px above the bottom edge with the slider at
// its minimum - and a dock thicker than it was pulled onto the edge and lost the gap it had been
// given. At the container the base icons draw for themselves the two rules put the glass in the
// same place, so a dock nobody has resized moves no pixel.
TEST(DockMetricsTest, TheContainerSitsOnTheGapItNames)
{
    for (int edgeSpacing = shell::DockSettings::kSmallestEdgeSpacing;
         edgeSpacing <= shell::DockSettings::kLargestEdgeSpacing; ++edgeSpacing) {
        EXPECT_EQ(edgeSpacing, shell::DockMetrics::containerEdgeFromScreen(edgeSpacing))
                << "gap " << edgeSpacing;
    }
    // Never outside the screen, whatever a hand-edited file says.
    EXPECT_EQ(0, shell::DockMetrics::containerEdgeFromScreen(-8));
}

// The icons are in the middle of their glass. At every background the control can name, at every
// icon size it can name: the pixels between an icon and the edge of the screen equal the pixels
// between that icon and the desktop, give or take the pixel a room of an odd number of pixels
// cannot share. Only a container too thin to hold the running dot under its icons as well cannot
// be even, which is the last few sizes at the floor and nowhere else.
TEST(DockMetricsTest, TheIconsStayInTheMiddleOfTheirGlass)
{
    for (int iconSize = shell::DockMetrics::kSmallestIconSize;
         iconSize <= shell::DockMetrics::kLargestIconSize; ++iconSize) {
        for (int background = shell::DockMetrics::kSmallestBackgroundSize;
             background <= shell::DockMetrics::kLargestBackgroundSize; ++background) {
            const shell::DockMetrics metrics = shell::DockMetrics::forSizes(
                    iconSize, background, shell::DockMetrics::kInheritedIconSpacing);
            const int drawn = std::max(background, shell::DockMetrics::minimumBackgroundSize(iconSize));
            // The container is the number it was given rather than a number near it.
            EXPECT_EQ(drawn, metrics.thickness()) << "icon " << iconSize << " background " << background;
            const int under = metrics.edgePadding + metrics.dotSize + metrics.dotGap;
            const int room = drawn - metrics.iconSize;
            if (room >= 2 * (metrics.dotSize + shell::DockMetrics::kMinimumBackgroundPadding))
                EXPECT_LE(std::abs(under - (room - under)), 1)
                        << "icon " << iconSize << " background " << background;
            else
                EXPECT_GE(under, metrics.dotSize + shell::DockMetrics::kMinimumBackgroundPadding)
                        << "icon " << iconSize << " background " << background;
        }
    }
}

// The point of the migration: a system that never chose a background keeps drawing the
// dock it has always drawn, for every icon size either control can name and beyond it.
TEST(DockMetricsTest, TheDefaultBackgroundReproducesTheIconDerivedDock)
{
    for (int iconSize = 8; iconSize <= 220; ++iconSize) {
        const shell::DockMetrics legacy = shell::DockMetrics::forIconSize(iconSize);
        const shell::DockMetrics current =
                shell::DockMetrics::forSizes(iconSize, shell::DockMetrics::defaultBackgroundSize(iconSize));
        EXPECT_EQ(legacy.thickness(), current.thickness()) << "icon size " << iconSize;
        EXPECT_EQ(legacy.edgePadding, current.edgePadding) << "icon size " << iconSize;
        EXPECT_EQ(legacy.outerPadding, current.outerPadding) << "icon size " << iconSize;
        EXPECT_EQ(legacy.lengthPadding, current.lengthPadding) << "icon size " << iconSize;
        EXPECT_EQ(legacy.iconGap, current.iconGap) << "icon size " << iconSize;
        EXPECT_EQ(legacy.length(4), current.length(4)) << "icon size " << iconSize;
    }
}

// ---------------------------------------------------------------- P7: spacing

// The gap between icons is its own number with its own range. It is stored in pixels
// rather than as a share of the icon size, which is what makes it a second control
// instead of a restatement of the first, and a file written before it existed is given
// the gap that file's icons already drew.
TEST_F(DockTest, TheIconSpacingIsItsOwnNumber)
{
    start("[Dock]\nPinned=files\nIconSize=54\n");
    shell::waitForFileThread();
    // No key, no number of its own. The gap is still the icon size's to decide, and writing a
    // migrated number here would be the shell choosing a spacing nobody asked for.
    EXPECT_EQ(shell::DockMetrics::kInheritedIconSpacing, dock->settings().iconSpacing());
    base::Settings untouched(directory.filePath("shell.conf"));
    EXPECT_FALSE(untouched.contains("Dock/IconSpacing"));

    // Inherited is a state the controls can be put back into, and it survives a restart.
    dock->settings().setIconSpacing(24);
    dock->settings().setIconSpacing(shell::DockMetrics::kInheritedIconSpacing);
    EXPECT_EQ(shell::DockMetrics::kInheritedIconSpacing, dock->settings().iconSpacing());
    test::runFor(std::chrono::milliseconds(400));
    shell::waitForFileThread();
    EXPECT_EQ(shell::DockMetrics::kInheritedIconSpacing,
              base::Settings(directory.filePath("shell.conf")).intValue("Dock/IconSpacing", -999));
    start("[Dock]\nPinned=files\nIconSize=54\nIconSpacing=-1\n");
    EXPECT_EQ(shell::DockMetrics::kInheritedIconSpacing, dock->settings().iconSpacing());

    start("[Dock]\nPinned=files\nIconSize=54\nIconSpacing=999\n");
    EXPECT_EQ(shell::DockSettings::kLargestIconSpacing, dock->settings().iconSpacing());
    // A negative number in the file is the inherited spacing, not the tightest one.
    start("[Dock]\nPinned=files\nIconSize=54\nIconSpacing=-4\n");
    EXPECT_EQ(shell::DockMetrics::kInheritedIconSpacing, dock->settings().iconSpacing());

    dock->settings().setIconSpacing(1000);
    EXPECT_EQ(shell::DockSettings::kLargestIconSpacing, dock->settings().iconSpacing());
    dock->settings().setIconSpacing(-10);
    EXPECT_EQ(shell::DockMetrics::kInheritedIconSpacing, dock->settings().iconSpacing());
    dock->settings().setIconSpacing(0);
    EXPECT_EQ(0, dock->settings().iconSpacing());

    int spacingChanges = 0;
    const base::Subscription watched =
            dock->settings().iconSpacingChanged.connect([&] { ++spacingChanges; });
    dock->settings().setIconSpacing(24);
    EXPECT_EQ(1, spacingChanges);
    dock->settings().setIconSpacing(24);
    EXPECT_EQ(1, spacingChanges) << "setting the number it already holds says nothing new";

    test::runFor(std::chrono::milliseconds(400));
    shell::waitForFileThread();
    base::Settings saved(directory.filePath("shell.conf"));
    EXPECT_EQ(24, saved.intValue("Dock/IconSpacing", -1));
    EXPECT_EQ(54, saved.intValue("Dock/IconSize", -1)) << "the spacing writes its own key only";
}

// The distance from the screen edge used to be a key no front end could reach, stored at
// twice the gap it drew. Reading it back as half is what keeps an upgrade's dock from
// jumping 5 px on the way to becoming a setting.
TEST_F(DockTest, TheEdgeSpacingIsItsOwnNumber)
{
    start("[Dock]\nPinned=files\nEdgeMargins=10\n");
    EXPECT_EQ(5, dock->settings().edgeSpacing());
    shell::waitForFileThread();
    base::Settings migrated(directory.filePath("shell.conf"));
    EXPECT_EQ(5, migrated.intValue("Dock/EdgeSpacing", -1));

    // A file that already names the setting keeps it, whatever the old key says.
    start("[Dock]\nPinned=files\nEdgeMargins=10\nEdgeSpacing=22\n");
    EXPECT_EQ(22, dock->settings().edgeSpacing());

    start("[Dock]\nPinned=files\nEdgeSpacing=9999\n");
    EXPECT_EQ(shell::DockSettings::kLargestEdgeSpacing, dock->settings().edgeSpacing());
    start("[Dock]\nPinned=files\nEdgeSpacing=-3\n");
    EXPECT_EQ(shell::DockSettings::kSmallestEdgeSpacing, dock->settings().edgeSpacing());

    dock->settings().setEdgeSpacing(0);
    EXPECT_EQ(0, dock->settings().edgeSpacing());
    int edgeChanges = 0;
    const base::Subscription watched =
            dock->settings().edgeSpacingChanged.connect([&] { ++edgeChanges; });
    dock->settings().setEdgeSpacing(18);
    EXPECT_EQ(1, edgeChanges);
    dock->settings().setEdgeSpacing(18);
    EXPECT_EQ(1, edgeChanges);

    test::runFor(std::chrono::milliseconds(400));
    shell::waitForFileThread();
    base::Settings saved(directory.filePath("shell.conf"));
    EXPECT_EQ(18, saved.intValue("Dock/EdgeSpacing", -1));
    EXPECT_EQ(10, saved.intValue("Dock/EdgeMargins", -1)) << "the old key is left as it was found";
}

// Four controls, four keys. Driving one over the dock's own service moves its number and
// nothing else, which is the whole claim that they are independent.
TEST_F(DockTest, TheFourGeometryControlsDoNotReachIntoEachOther)
{
    start("[Dock]\nPinned=files\nIconSize=54\nBackgroundSize=86\nIconSpacing=16\nEdgeSpacing=5\n");
    ASSERT_TRUE(dock->registerService());

    test::DBusTestClient client;
    const auto drive = [&](const char *method, int32_t value) {
        client.call("org.cutefish.Dock", "/Dock", "org.cutefish.Dock", method, value);
    };

    drive("setIconSize", 70);
    EXPECT_EQ(70, dock->settings().iconSize());
    EXPECT_EQ(86, dock->settings().backgroundSize());
    EXPECT_EQ(16, dock->settings().iconSpacing());
    EXPECT_EQ(5, dock->settings().edgeSpacing());

    drive("setBackgroundSize", 120);
    EXPECT_EQ(70, dock->settings().iconSize());
    EXPECT_EQ(120, dock->settings().backgroundSize());
    EXPECT_EQ(16, dock->settings().iconSpacing());
    EXPECT_EQ(5, dock->settings().edgeSpacing());

    drive("setIconSpacing", 30);
    EXPECT_EQ(70, dock->settings().iconSize());
    EXPECT_EQ(120, dock->settings().backgroundSize());
    EXPECT_EQ(30, dock->settings().iconSpacing());
    EXPECT_EQ(5, dock->settings().edgeSpacing());

    drive("setEdgeSpacing", 0);
    EXPECT_EQ(70, dock->settings().iconSize());
    EXPECT_EQ(120, dock->settings().backgroundSize());
    EXPECT_EQ(30, dock->settings().iconSpacing());
    EXPECT_EQ(0, dock->settings().edgeSpacing());

    const std::string xml = client.introspect("org.cutefish.Dock", "/Dock");
    EXPECT_NE(xml.find("setIconSpacing"), std::string::npos);
    EXPECT_NE(xml.find("setEdgeSpacing"), std::string::npos);

    test::runFor(std::chrono::milliseconds(400));
    shell::waitForFileThread();
    base::Settings saved(directory.filePath("shell.conf"));
    EXPECT_EQ(70, saved.intValue("Dock/IconSize", -1));
    EXPECT_EQ(120, saved.intValue("Dock/BackgroundSize", -1));
    EXPECT_EQ(30, saved.intValue("Dock/IconSpacing", -1));
    EXPECT_EQ(0, saved.intValue("Dock/EdgeSpacing", -1));
}

// A spacing control that also resized the icons, or thickened the container, would not be
// a spacing control. Across the whole range the icons, the dots and the container stay
// where the other two settings put them, and only the row gets longer.
TEST(DockMetricsTest, IconSpacingsMoveNothingButTheSpaceBetweenIcons)
{
    const int iconSize = 64;
    const int background = 200;
    const shell::DockMetrics first = shell::DockMetrics::forSizes(iconSize, background, 0);
    for (int spacing = shell::DockMetrics::kSmallestIconSpacing;
         spacing <= shell::DockMetrics::kLargestIconSpacing; ++spacing) {
        const shell::DockMetrics metrics = shell::DockMetrics::forSizes(iconSize, background, spacing);
        EXPECT_EQ(iconSize, metrics.iconSize) << "spacing " << spacing;
        EXPECT_EQ(background, metrics.thickness()) << "spacing " << spacing;
        EXPECT_EQ(first.dotSize, metrics.dotSize) << "spacing " << spacing;
        EXPECT_EQ(first.dotGap, metrics.dotGap) << "spacing " << spacing;
        EXPECT_EQ(first.edgePadding, metrics.edgePadding) << "spacing " << spacing;
        EXPECT_EQ(first.outerPadding, metrics.outerPadding) << "spacing " << spacing;
        EXPECT_EQ(first.lengthPadding, metrics.lengthPadding) << "spacing " << spacing;
        EXPECT_EQ(spacing, metrics.iconGap) << "spacing " << spacing;
        EXPECT_EQ(iconSize + spacing, metrics.pitch()) << "spacing " << spacing;
        // Four icons: three gaps.
        EXPECT_EQ(2 * first.lengthPadding + 4 * iconSize + 3 * spacing, metrics.length(4))
                << "spacing " << spacing;
    }
}

// Every combination the four controls can name, drawn. Nothing may clip an icon, vanish,
// or measure zero, and the container's floor has to hold at the corners of the ranges -
// largest icons, thinnest container, widest and narrowest spacing - as much as in between.
TEST(DockMetricsTest, EveryCombinationOfTheFourControlsDrawsADockThatHoldsItsIcons)
{
    const int icons[] = {shell::DockMetrics::kSmallestIconSize, shell::DockMetrics::kBaseIconSize,
                         shell::DockMetrics::kLargestIconSize};
    const int backgrounds[] = {shell::DockMetrics::kSmallestBackgroundSize,
                               shell::DockMetrics::kBaseBackgroundSize,
                               shell::DockSettings::kLargestBackgroundSize};
    const int spacings[] = {shell::DockMetrics::kSmallestIconSpacing, shell::DockMetrics::kBaseIconSpacing,
                            shell::DockMetrics::kLargestIconSpacing};

    for (const int iconSize : icons) {
        for (const int background : backgrounds) {
            for (const int spacing : spacings) {
                const std::string where = "icon " + std::to_string(iconSize) + " background "
                        + std::to_string(background) + " spacing " + std::to_string(spacing);
                const shell::DockMetrics metrics =
                        shell::DockMetrics::forSizes(iconSize, background, spacing);
                EXPECT_EQ(iconSize, metrics.iconSize) << where;
                EXPECT_EQ(spacing, metrics.iconGap) << where;
                // Never thinner than the row needs, so no icon or running dot is clipped.
                EXPECT_GE(metrics.thickness(), shell::DockMetrics::minimumBackgroundSize(iconSize))
                        << where;
                EXPECT_GE(metrics.edgePadding, shell::DockMetrics::kMinimumBackgroundPadding) << where;
                EXPECT_GE(metrics.outerPadding, shell::DockMetrics::kMinimumBackgroundPadding) << where;
                EXPECT_GE(metrics.thickness(), background - shell::DockMetrics::minimumBackgroundSize(iconSize)
                        + shell::DockMetrics::minimumBackgroundSize(iconSize)) << where;
                EXPECT_GT(metrics.pitch(), 0) << where;
                EXPECT_GT(metrics.lengthPadding, 0) << where;
                EXPECT_GT(metrics.dotSize, 0) << where;
                EXPECT_GT(metrics.length(1), metrics.iconSize) << where;
                // An empty dock and a full one both have room at their ends.
                EXPECT_GT(metrics.endRoom(), 0) << where;
                EXPECT_GT(metrics.length(20), metrics.length(1)) << where;
            }
        }
    }
}

// The inherited spacing is the point of the migration: for every icon size the control can
// name, a dock that never chose a spacing draws exactly the dock it drew before the setting
// existed.
TEST(DockMetricsTest, TheDefaultSpacingReproducesTheIconDerivedDock)
{
    for (int iconSize = 8; iconSize <= 220; ++iconSize) {
        const shell::DockMetrics legacy = shell::DockMetrics::forIconSize(iconSize);
        const shell::DockMetrics current = shell::DockMetrics::forSizes(
                iconSize, shell::DockMetrics::defaultBackgroundSize(iconSize));
        EXPECT_EQ(legacy.iconGap, current.iconGap) << "icon size " << iconSize;
        EXPECT_EQ(legacy.length(6), current.length(6)) << "icon size " << iconSize;
        EXPECT_EQ(legacy.pitch(), current.pitch()) << "icon size " << iconSize;
        // Asking for the inherited number explicitly is the same as not asking.
        const shell::DockMetrics asked = shell::DockMetrics::forSizes(
                iconSize, shell::DockMetrics::defaultBackgroundSize(iconSize),
                shell::DockMetrics::kInheritedIconSpacing);
        EXPECT_TRUE(asked == current) << "icon size " << iconSize;
    }
}
