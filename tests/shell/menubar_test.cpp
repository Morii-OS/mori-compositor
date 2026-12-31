// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <algorithm>
#include <optional>
#include <string>
#include <tuple>

#include <gtest/gtest.h>
#include <unistd.h>

#include "base/locale.h"
#include "base/settings.h"
#include "dbus_test_client.h"
#include "loop_test_util.h"
#include "shell/common/file_thread.h"
#include "shell/common/task_manager.h"
#include "shell/menubar/app_menu_registrar.h"
#include "shell/menubar/application_menu.h"
#include "shell/menubar/battery.h"
#include "shell/menubar/clock_format.h"
#include "shell/menubar/dbus_menu.h"
#include "shell/menubar/gtk_menu.h"
#include "shell/menubar/mpris.h"
#include "shell/menubar/menu_bar.h"
#include "shell/menubar/menubar_metrics.h"
#include "shell/menubar/network_speed.h"
#include "shell/menubar/status_notifier_watcher.h"
#include "shell/menubar/system_tray_model.h"
#include "shell/menubar/vpn_notifier.h"
#include "shell_test_util.h"
#include "menubar_fakes.h"
#include "temporary_directory.h"
#include "cutefish/upower/battery_status.h"
#include "ui/bitmap.h"

using namespace cutefish;
namespace dbus = base::dbus;
using test::FakeGtkActions;
using test::FakeGtkMenus;
using test::FakeMenuExporter;
using test::FakeTrayItem;
using test::Pixmap;
using test::gtkLink;
using test::layout;
using test::menuWithFileAndEdit;

namespace {

dbus::Connection *sessionBus()
{
    return dbus::Connection::session(core::mainLoop());
}

const compositor::MenuItem *entryLabelled(const compositor::MenuModel &menu, int32_t parent, const std::string &label)
{
    const compositor::MenuItem *item = menu.item(parent);
    if (!item)
        return nullptr;
    for (int32_t id : item->children) {
        const compositor::MenuItem *child = menu.item(id);
        if (child && !child->separator && child->label == label)
            return child;
    }
    return nullptr;
}

std::vector<std::string> labelsOf(const compositor::MenuModel &menu, int32_t parent)
{
    std::vector<std::string> labels;
    for (int32_t id : menu.item(parent)->children)
        labels.push_back(menu.item(id)->separator ? "-" : menu.item(id)->label);
    return labels;
}

dbus::VariantMap gtkItem(const std::string &label, const std::string &action = {})
{
    dbus::VariantMap item{{"label", dbus::Variant(label)}};
    if (!action.empty())
        item.emplace("action", dbus::Variant(action));
    return item;
}

struct GtkEditor {
    test::DBusTestClient application;
    FakeGtkMenus menubar{application.connection.get(), "/org/example/Editor/menus/menubar"};
    FakeGtkMenus appMenu{application.connection.get(), "/org/example/Editor/menus/appmenu"};
    FakeGtkActions appActions{application.connection.get(), "/org/example/Editor"};
    FakeGtkActions windowActions{application.connection.get(), "/org/example/Editor/window/1"};

    GtkEditor()
    {
        dbus::VariantMap file = gtkItem("_File");
        file.emplace(":submenu", gtkLink(1, 0));
        dbus::VariantMap view = gtkItem("_View");
        view.emplace(":submenu", gtkLink(2, 0));
        menubar.menus.push_back({0, 0, {file, view}});

        dbus::VariantMap open = gtkItem("_New", "app.new");
        open.emplace("accel", dbus::Variant(std::string("<Primary><Shift>n")));
        menubar.menus.push_back({1, 0, {open, {{":section", gtkLink(1, 1)}}}});
        menubar.menus.push_back({1, 1, {gtkItem("_Quit", "app.quit")}});

        dbus::VariantMap small = gtkItem("Small", "win.size");
        small.emplace("target", dbus::Variant(std::string("small")));
        dbus::VariantMap large = gtkItem("Large", "win.size");
        large.emplace("target", dbus::Variant(std::string("large")));
        dbus::VariantMap missing = gtkItem("Missing", "app.missing");
        missing.emplace("hidden-when", dbus::Variant(std::string("action-missing")));
        // A section that names its actions without the "win." of its own.
        dbus::VariantMap section{{":section", gtkLink(2, 1)}, {"action-namespace", dbus::Variant(std::string("win"))}};
        menubar.menus.push_back({2, 0, {gtkItem("Wrap", "win.wrap"), small, large, missing, section}});
        menubar.menus.push_back({2, 1, {gtkItem("Zoom", "zoom")}});

        appMenu.menus.push_back({0, 0, {gtkItem("_About", "app.about")}});

        appActions.actions = {{"new", {true, {}, {}}}, {"quit", {false, {}, {}}}, {"about", {true, {}, {}}}};
        windowActions.actions = {{"wrap", {true, {}, {dbus::Variant(true)}}},
                                 {"size", {true, {"s"}, {dbus::Variant(std::string("large"))}}},
                                 {"zoom", {true, {}, {}}}};
    }

    compositor::GtkMenuAddress address() const
    {
        compositor::GtkMenuAddress result;
        result.busName = application.connection->uniqueName();
        result.menubarPath = "/org/example/Editor/menus/menubar";
        result.appMenuPath = "/org/example/Editor/menus/appmenu";
        result.applicationPath = "/org/example/Editor";
        result.windowPath = "/org/example/Editor/window/1";
        return result;
    }
};

} // namespace

TEST(GtkMenuTest, ReadsTheMenusWithTheStateOfTheirActions)
{
    GtkEditor editor;
    shell::GtkMenu menu(sessionBus(), editor.address());
    ASSERT_TRUE(test::runUntil([&] { return menu.root().childrenLoaded && menu.root().children.size() == 3; }));
    EXPECT_TRUE(editor.menubar.called("Start 0"));
    EXPECT_TRUE(editor.menubar.called("Start 1"));
    EXPECT_TRUE(editor.menubar.called("Start 2"));

    const compositor::MenuItem *application = menu.item(menu.root().children[0]);
    EXPECT_EQ(application->role, compositor::MenuItem::Role::Application);
    EXPECT_EQ(labelsOf(menu, application->id), (std::vector<std::string>{"_About"}));

    const compositor::MenuItem *file = entryLabelled(menu, 0, "_File");
    ASSERT_NE(file, nullptr);
    EXPECT_TRUE(file->hasSubmenu);
    EXPECT_TRUE(file->childrenLoaded);
    EXPECT_EQ(labelsOf(menu, file->id), (std::vector<std::string>{"_New", "-", "_Quit", "-"}));
    const compositor::MenuItem *create = entryLabelled(menu, file->id, "_New");
    EXPECT_EQ(create->shortcut, (std::vector<std::vector<std::string>>{{"Control", "Shift", "n"}}));
    EXPECT_TRUE(create->enabled);
    EXPECT_FALSE(entryLabelled(menu, file->id, "_Quit")->enabled);

    const int32_t view = entryLabelled(menu, 0, "_View")->id;
    const compositor::MenuItem *wrap = entryLabelled(menu, view, "Wrap");
    EXPECT_EQ(wrap->toggle, compositor::MenuItem::Toggle::Checkmark);
    EXPECT_EQ(wrap->toggleState, 1);
    EXPECT_EQ(entryLabelled(menu, view, "Small")->toggle, compositor::MenuItem::Toggle::Radio);
    EXPECT_EQ(entryLabelled(menu, view, "Small")->toggleState, 0);
    EXPECT_EQ(entryLabelled(menu, view, "Large")->toggleState, 1);
    EXPECT_FALSE(entryLabelled(menu, view, "Missing")->visible);
    EXPECT_TRUE(entryLabelled(menu, view, "Zoom")->enabled);

    menu.activate(entryLabelled(menu, view, "Small")->id);
    menu.activate(entryLabelled(menu, view, "Zoom")->id);
    menu.activate(create->id);
    ASSERT_TRUE(test::runUntil([&] {
        return editor.windowActions.called("Activate size 'small'") && editor.windowActions.called("Activate zoom")
                && editor.appActions.called("Activate new");
    }));

    const int32_t quit = entryLabelled(menu, file->id, "_Quit")->id;
    std::vector<int32_t> changed;
    auto itemChanged = menu.itemChanged.connect([&](int32_t id) { changed.push_back(id); });
    editor.appActions.object.emitSignal("Changed", std::vector<std::string>(),
                                        std::map<std::string, bool>{{"quit", true}}, dbus::VariantMap(),
                                        std::map<std::string, test::GtkActionDescription>());
    ASSERT_TRUE(test::runUntil([&] { return menu.item(quit)->enabled; }));
    EXPECT_NE(std::find(changed.begin(), changed.end(), quit), changed.end());

    editor.menubar.object.emitSignal(
            "Changed", std::vector<test::GtkMenuChange>{{1, 1, 0, 1, {gtkItem("E_xit", "app.quit")}}});
    ASSERT_TRUE(test::runUntil([&] { return menu.item(quit)->label == "E_xit"; }));

    dbus::VariantMap help = gtkItem("_Help");
    help.emplace(":submenu", gtkLink(3, 0));
    editor.menubar.menus.push_back({3, 0, {gtkItem("_Contents", "app.help")}});
    editor.menubar.object.emitSignal("Changed", std::vector<test::GtkMenuChange>{{0, 0, 2, 0, {help}}});
    ASSERT_TRUE(test::runUntil([&] {
        const compositor::MenuItem *entry = entryLabelled(menu, 0, "_Help");
        return entry && entry->childrenLoaded && entry->children.size() == 1;
    }));
    EXPECT_FALSE(menu.item(entryLabelled(menu, 0, "_Help")->children[0])->enabled);
}

TEST(GtkMenuTest, SetsASubmenuActionWhileItsMenuIsOpen)
{
    test::DBusTestClient application;
    FakeGtkMenus menubar(application.connection.get(), "/menubar");
    FakeGtkActions actions(application.connection.get(), "/app");
    dbus::VariantMap recent = gtkItem("Open _Recent");
    recent.emplace(":submenu", gtkLink(1, 0));
    recent.emplace("submenu-action", dbus::Variant(std::string("app.recent")));
    menubar.menus.push_back({0, 0, {recent}});
    menubar.menus.push_back({1, 0, {}});
    actions.actions = {{"recent", {true, {}, {dbus::Variant(false)}}}};

    compositor::GtkMenuAddress address;
    address.busName = application.connection->uniqueName();
    address.menubarPath = "/menubar";
    address.applicationPath = "/app";
    shell::GtkMenu menu(sessionBus(), address);
    ASSERT_TRUE(test::runUntil([&] { return menu.root().children.size() == 1; }));
    const int32_t id = menu.root().children[0];

    bool updated = false;
    auto menuUpdated = menu.menuUpdated.connect([&](int32_t which) { updated = updated || which == id; });
    menu.aboutToShow(id);
    ASSERT_TRUE(test::runUntil([&] { return actions.called("SetState recent true"); }));
    EXPECT_TRUE(test::runUntil([&] { return updated; }));
    menu.closed(id);
    EXPECT_TRUE(test::runUntil([&] { return actions.called("SetState recent false"); }));
}

TEST(DBusMenuTest, FetchesOneLevelAtATimeAndFollowsUpdates)
{
    test::DBusTestClient application;
    FakeMenuExporter exporter(application.connection.get(), "/MenuBar");
    exporter.layouts[0] = menuWithFileAndEdit();
    exporter.layouts[1] = layout(
            1, {},
            {layout(10, {{"label", dbus::Variant(std::string("_Open"))},
                         {"shortcut", dbus::Variant(std::vector<std::vector<std::string>>{{"Control", "o"}})}}),
             layout(11, {{"type", dbus::Variant(std::string("separator"))}}),
             layout(12, {{"label", dbus::Variant(std::string("Wrap"))},
                         {"toggle-type", dbus::Variant(std::string("checkmark"))},
                         {"toggle-state", dbus::Variant(int32_t(1))},
                         {"enabled", dbus::Variant(false)}})});

    shell::DBusMenu menu(sessionBus(), application.connection->uniqueName(), "/MenuBar");
    ASSERT_TRUE(test::runUntil([&] { return menu.root().childrenLoaded; }));
    EXPECT_TRUE(exporter.called("GetLayout 0 1"));
    ASSERT_EQ(menu.root().children, (std::vector<int32_t>{1, 2}));
    EXPECT_EQ(menu.item(1)->label, "_File");
    EXPECT_TRUE(menu.item(1)->hasSubmenu);
    EXPECT_FALSE(menu.item(1)->childrenLoaded);

    menu.aboutToShow(1);
    ASSERT_TRUE(test::runUntil([&] { return menu.item(1)->childrenLoaded; }));
    EXPECT_TRUE(exporter.called("AboutToShow 1"));
    EXPECT_TRUE(exporter.called("Event 1 opened"));
    EXPECT_EQ(menu.item(1)->children, (std::vector<int32_t>{10, 11, 12}));
    EXPECT_EQ(menu.item(10)->shortcut, (std::vector<std::vector<std::string>>{{"Control", "o"}}));
    EXPECT_TRUE(menu.item(11)->separator);
    EXPECT_EQ(menu.item(12)->toggle, compositor::MenuItem::Toggle::Checkmark);
    EXPECT_EQ(menu.item(12)->toggleState, 1);
    EXPECT_FALSE(menu.item(12)->enabled);

    exporter.object.emitSignal(
            "ItemsPropertiesUpdated",
            std::vector<std::tuple<int32_t, dbus::VariantMap>>{
                    {12, {{"enabled", dbus::Variant(true)}, {"label", dbus::Variant(std::string("Wrap Lines"))}}}},
            std::vector<std::tuple<int32_t, std::vector<std::string>>>{{10, {"shortcut"}}});
    ASSERT_TRUE(test::runUntil([&] { return menu.item(12)->enabled; }));
    EXPECT_EQ(menu.item(12)->label, "Wrap Lines");
    EXPECT_TRUE(menu.item(10)->shortcut.empty());

    exporter.layouts[0] = layout(0, {}, {layout(2, {{"label", dbus::Variant(std::string("_Edit"))}})});
    exporter.object.emitSignal("LayoutUpdated", uint32_t(2), int32_t(0));
    ASSERT_TRUE(test::runUntil([&] { return menu.item(1) == nullptr; }));
    EXPECT_EQ(menu.item(10), nullptr);
    EXPECT_EQ(menu.root().children, (std::vector<int32_t>{2}));
    EXPECT_TRUE(menu.item(2)->hasSubmenu);

    menu.activate(2);
    menu.closed(2);
    ASSERT_TRUE(test::runUntil([&] { return exporter.called("Event 2 closed"); }));
    EXPECT_TRUE(exporter.called("Event 2 clicked"));

    int32_t requested = -1;
    auto activation = menu.activationRequested.connect([&](int32_t id) { requested = id; });
    exporter.object.emitSignal("ItemActivationRequested", int32_t(2), uint32_t(0));
    EXPECT_TRUE(test::runUntil([&] { return requested == 2; }));
}

TEST(DBusMenuTest, DecodesIconsAndRefusesHugeOnes)
{
    test::DBusTestClient application;
    FakeMenuExporter exporter(application.connection.get(), "/Menu");
    ui::Bitmap red(4, 4, ui::Bitmap::Format::Argb32Premultiplied);
    red.fill(0xffff0000);
    const std::string png = red.encodePng().value();
    std::string huge = png;
    // Width 100000 in the header.
    huge[16] = 0;
    huge[17] = 1;
    huge[18] = char(0x86);
    huge[19] = char(0xa0);
    exporter.layouts[0] =
            layout(0, {},
                   {layout(1, {{"icon-data", dbus::Variant(std::vector<uint8_t>(png.begin(), png.end()))}}),
                    layout(2, {{"icon-data", dbus::Variant(std::vector<uint8_t>(huge.begin(), huge.end()))}})});

    shell::DBusMenu menu(sessionBus(), application.connection->uniqueName(), "/Menu");
    ASSERT_TRUE(test::runUntil([&] { return menu.item(1) && menu.item(1)->icon; }));
    EXPECT_EQ(menu.item(1)->icon->width(), 4);
    EXPECT_EQ(menu.item(1)->icon->pixel(1, 1), 0xffff0000u);
    test::runFor(std::chrono::milliseconds(20));
    EXPECT_EQ(menu.item(2)->icon, nullptr);
}

TEST(DBusMenuTest, AWholeLayoutResetsWhatItLeavesOut)
{
    test::DBusTestClient application;
    FakeMenuExporter exporter(application.connection.get(), "/MenuBar");
    exporter.layouts[0] = layout(
            0, {},
            {layout(1, {{"label", dbus::Variant(std::string("_Open"))},
                        {"enabled", dbus::Variant(false)},
                        {"shortcut", dbus::Variant(std::vector<std::vector<std::string>>{{"Control", "o"}})}})});
    shell::DBusMenu menu(sessionBus(), application.connection->uniqueName(), "/MenuBar");
    ASSERT_TRUE(test::runUntil([&] { return menu.item(1) != nullptr; }));
    EXPECT_FALSE(menu.item(1)->enabled);

    // Exporters leave out what is at its default.
    exporter.layouts[0] = layout(0, {}, {layout(1, {{"label", dbus::Variant(std::string("_Open"))}})});
    exporter.object.emitSignal("LayoutUpdated", uint32_t(2), int32_t(0));
    ASSERT_TRUE(test::runUntil([&] { return menu.item(1)->enabled; }));
    EXPECT_TRUE(menu.item(1)->shortcut.empty());
    EXPECT_EQ(menu.item(1)->label, "_Open");
}

TEST(DBusMenuTest, ALayoutUpdateMakesEverythingUnderItCurrentAgain)
{
    test::DBusTestClient application;
    FakeMenuExporter exporter(application.connection.get(), "/MenuBar");
    exporter.layouts[0] = menuWithFileAndEdit();
    exporter.layouts[1] = layout(1, {}, {layout(10, {{"label", dbus::Variant(std::string("_Open"))}})});
    exporter.layouts[2] = layout(2, {}, {layout(20, {{"label", dbus::Variant(std::string("_Undo"))}})});
    shell::DBusMenu menu(sessionBus(), application.connection->uniqueName(), "/MenuBar");
    ASSERT_TRUE(test::runUntil([&] { return menu.root().childrenLoaded; }));
    menu.aboutToShow(1);
    menu.prepare(2);
    ASSERT_TRUE(test::runUntil([&] { return menu.item(1)->childrenLoaded && menu.item(2)->childrenLoaded; }));

    menu.prepare(2);
    ASSERT_TRUE(test::runUntil([&] { return exporter.count("AboutToShow 2") == 2; }));
    test::runFor(std::chrono::milliseconds(20));
    EXPECT_EQ(exporter.count("GetLayout 2 1"), 1);

    exporter.layouts[1] = layout(1, {}, {layout(11, {{"label", dbus::Variant(std::string("_Save"))}})});
    exporter.layouts[2] = layout(2, {}, {layout(21, {{"label", dbus::Variant(std::string("_Redo"))}})});
    exporter.object.emitSignal("LayoutUpdated", uint32_t(2), int32_t(0));
    ASSERT_TRUE(test::runUntil([&] { return menu.item(1)->children == std::vector<int32_t>{11}; }));
    ASSERT_TRUE(test::runUntil([&] { return exporter.count("GetLayout 0 1") == 2; }));
    test::runFor(std::chrono::milliseconds(20));
    EXPECT_EQ(menu.item(2)->children, std::vector<int32_t>{20});
    EXPECT_FALSE(menu.item(2)->childrenLoaded);
    menu.prepare(2);
    EXPECT_TRUE(test::runUntil([&] { return menu.item(2)->children == std::vector<int32_t>{21}; }));

    menu.closed(1);
    exporter.layouts[1] = layout(1, {}, {layout(12, {{"label", dbus::Variant(std::string("_Close"))}})});
    exporter.object.emitSignal("LayoutUpdated", uint32_t(3), int32_t(0));
    ASSERT_TRUE(test::runUntil([&] { return exporter.count("GetLayout 0 1") == 3; }));
    test::runFor(std::chrono::milliseconds(20));
    EXPECT_EQ(menu.item(1)->children, std::vector<int32_t>{11});
    menu.prepare(1);
    EXPECT_TRUE(test::runUntil([&] { return menu.item(1)->children == std::vector<int32_t>{12}; }));
}

TEST(SystemTrayTest, RegistersItemsAndReadsThem)
{
    shell::StatusNotifierWatcher watcher(sessionBus());
    ASSERT_TRUE(watcher.registerService());
    // The icon theme is the test's: only "known-icon-symbolic" exists.
    shell::SystemTrayModel tray(watcher, sessionBus(), nullptr, [](const std::string &name, const std::string &) {
        return name == "known-icon-symbolic";
    });

    auto application = std::make_unique<test::DBusTestClient>();
    FakeTrayItem item(application->connection.get());
    item.iconName = "known-icon";
    // One 2x2 picture, ARGB in network order: opaque red, half-transparent
    // white, then opaque red again.
    item.pixmaps = {Pixmap(2, 2, {0xff, 0xff, 0, 0, 0x80, 0xff, 0xff, 0xff, 0xff, 0xff, 0, 0, 0xff, 0xff, 0, 0})};

    test::DBusTestClient observer;
    observer.listen("org.kde.StatusNotifierWatcher");
    EXPECT_FALSE(application
                         ->call("org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher",
                                "org.kde.StatusNotifierWatcher", "RegisterStatusNotifierItem",
                                std::string("/StatusNotifierItem"))
                         .isError());
    ASSERT_TRUE(test::runUntil([&] { return tray.count() == 1 && !tray.at(0)->pixmaps().empty(); }));
    shell::StatusNotifierItem *shown = tray.at(0);
    EXPECT_EQ(shown->id(), application->connection->uniqueName() + "/StatusNotifierItem");
    EXPECT_EQ(shown->title(), "Example");
    EXPECT_EQ(shown->toolTip(), "Tip");
    EXPECT_EQ(shown->iconName(), "known-icon-symbolic");
    EXPECT_EQ(shown->iconThemePath(), "/nonexistent/icons");
    EXPECT_EQ(shown->menu(), nullptr);
    ASSERT_EQ(shown->pixmaps().size(), 1u);
    EXPECT_EQ(shown->pixmaps().front().pixel(0, 0), 0xffff0000u);
    EXPECT_EQ(shown->pixmaps().front().pixel(1, 0), 0x80808080u);

    const auto items = observer.getProperty("org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher",
                                            "org.kde.StatusNotifierWatcher", "RegisteredStatusNotifierItems");
    EXPECT_EQ(items.value<dbus::Variant>().value_or(dbus::Variant()).value<std::vector<std::string>>(),
              std::vector<std::string>{shown->id()});
    const auto host = observer.getProperty("org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher",
                                           "org.kde.StatusNotifierWatcher", "IsStatusNotifierHostRegistered");
    EXPECT_TRUE(host.value<dbus::Variant>().value_or(dbus::Variant()).value<bool>());
    EXPECT_TRUE(test::runUntil([&] { return !observer.signalsSeen.empty(); }));
    EXPECT_EQ(observer.signalsSeen.front().member(), "StatusNotifierItemRegistered");

    tray.leftButtonClick(shown->id(), 10, 20);
    tray.middleButtonClick(shown->id(), 0, 0);
    EXPECT_EQ(tray.contextMenu(shown->id(), 0, 0), nullptr);
    shown->scroll(120, "vertical");
    ASSERT_TRUE(test::runUntil([&] { return item.calls.size() == 4; }));
    EXPECT_EQ(item.calls,
              (std::vector<std::string>{"Activate 10,20", "SecondaryActivate", "ContextMenu", "Scroll 120 vertical"}));

    item.title = "Renamed";
    item.object.emitSignal("NewTitle");
    EXPECT_TRUE(test::runUntil([&] { return shown->title() == "Renamed"; }));

    int removed = 0;
    auto subscription = tray.rowsRemoved.connect([&](int, int count) { removed += count; });
    application.reset();
    EXPECT_TRUE(test::runUntil([&] { return removed == 1; }));
    EXPECT_EQ(tray.count(), 0);
    EXPECT_TRUE(watcher.items().empty());
}

TEST(SystemTrayTest, TakesAnIconFromTheItemsOwnDirectoryFirst)
{
    shell::StatusNotifierWatcher watcher(sessionBus());
    ASSERT_TRUE(watcher.registerService());
    shell::SystemTrayModel tray(watcher, sessionBus(), nullptr,
                                [](const std::string &, const std::string &) { return true; });
    test::TemporaryDirectory directory;
    ASSERT_TRUE(directory.write("app_tray_mono.png", "png"));

    test::DBusTestClient application;
    FakeTrayItem item(application.connection.get());
    item.iconName = "app_tray_mono";
    item.iconThemePath = directory.path() + "/";
    application.call("org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher", "org.kde.StatusNotifierWatcher",
                     "RegisterStatusNotifierItem", std::string("/StatusNotifierItem"));
    ASSERT_TRUE(test::runUntil([&] { return tray.count() == 1 && !tray.at(0)->title().empty(); }));
    EXPECT_EQ(tray.at(0)->iconName(), directory.filePath("app_tray_mono.png"));

    item.iconName = "other";
    item.object.emitSignal("NewIcon");
    EXPECT_TRUE(test::runUntil([&] { return tray.at(0)->iconName() == "other"; }));
}

TEST(SystemTrayTest, RefusesItemsOfServicesNotOnTheBus)
{
    shell::StatusNotifierWatcher watcher(sessionBus());
    ASSERT_TRUE(watcher.registerService());
    test::DBusTestClient application;
    application.call("org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher", "org.kde.StatusNotifierWatcher",
                     "RegisterStatusNotifierItem", std::string("org.example.Gone"));
    test::runFor(std::chrono::milliseconds(50));
    EXPECT_TRUE(watcher.items().empty());
}

TEST(SystemTrayTest, OffersTheItemsMenu)
{
    shell::StatusNotifierWatcher watcher(sessionBus());
    ASSERT_TRUE(watcher.registerService());
    shell::SystemTrayModel tray(watcher, sessionBus(), nullptr,
                                [](const std::string &, const std::string &) { return false; });
    test::DBusTestClient application;
    FakeTrayItem item(application.connection.get());
    item.menuPath = "/MenuBar";
    FakeMenuExporter exporter(application.connection.get(), "/MenuBar");
    exporter.layouts[0] = menuWithFileAndEdit();
    application.call("org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher", "org.kde.StatusNotifierWatcher",
                     "RegisterStatusNotifierItem", std::string("/StatusNotifierItem"));
    ASSERT_TRUE(test::runUntil([&] { return tray.count() == 1 && tray.at(0)->menu(); }));
    shell::DBusMenu *menu = tray.contextMenu(tray.at(0)->id(), 0, 0);
    ASSERT_NE(menu, nullptr);
    EXPECT_TRUE(test::runUntil([&] { return exporter.called("AboutToShow 0"); }));
    EXPECT_TRUE(test::runUntil([&] { return menu->root().children.size() == 2; }));
}

TEST(AppMenuRegistrarTest, FindsAProcessMenuAndForgetsItsServiceLeaving)
{
    shell::AppMenuRegistrar registrar(sessionBus());
    ASSERT_TRUE(registrar.registerService());
    auto application = std::make_unique<test::DBusTestClient>();
    std::vector<uint32_t> registered;
    auto subscription = registrar.windowRegistered.connect(
            [&](uint32_t id, const std::string &, const std::string &) { registered.push_back(id); });

    const char *service = "com.canonical.AppMenu.Registrar";
    const char *path = "/com/canonical/AppMenu/Registrar";
    application->call(service, path, service, "RegisterWindow", uint32_t(7), dbus::ObjectPath{"/menu/7"});
    application->call(service, path, service, "RegisterWindow", uint32_t(8), dbus::ObjectPath{"/menu/8"});
    ASSERT_TRUE(test::runUntil([&] { return registered.size() == 2; }));
    const std::string exporter = application->connection->uniqueName();
    EXPECT_EQ(registrar.serviceForPid(uint32_t(getpid())), exporter);
    EXPECT_EQ(registrar.pathForPid(uint32_t(getpid())), "/menu/8");

    std::string owner;
    dbus::ObjectPath menuPath;
    ASSERT_TRUE(application->call(service, path, service, "GetMenuForWindow", uint32_t(7)).read(owner, menuPath));
    EXPECT_EQ(owner, exporter);
    EXPECT_EQ(menuPath.path, "/menu/7");

    application->call(service, path, service, "UnregisterWindow", uint32_t(8));
    ASSERT_TRUE(test::runUntil([&] { return registrar.pathForPid(uint32_t(getpid())) == "/menu/7"; }));

    std::vector<uint32_t> unregistered;
    auto gone = registrar.windowUnregistered.connect([&](uint32_t id) { unregistered.push_back(id); });
    application.reset();
    EXPECT_TRUE(test::runUntil([&] { return unregistered == std::vector<uint32_t>{7}; }));
    EXPECT_EQ(registrar.serviceForPid(uint32_t(getpid())), "");
}

namespace {

class FakePlayer
{
public:
    FakePlayer(dbus::Connection *bus, const std::string &name)
        : root(bus, "/org/mpris/MediaPlayer2", "org.mpris.MediaPlayer2")
        , player(bus, "/org/mpris/MediaPlayer2", "org.mpris.MediaPlayer2.Player")
    {
        root.addProperty("Identity", [name] { return name; });
        root.addProperty("CanRaise", [] { return true; });
        player.addProperty("PlaybackStatus", [this] { return status; });
        player.addProperty("CanControl", [] { return true; });
        player.addProperty("CanGoNext", [] { return true; });
        player.addProperty("Metadata", [this] { return metadata; });
        for (const char *method : {"Play", "Pause", "PlayPause", "Next", "Previous", "Stop"})
            player.addMethod(method, [this, method] { calls.push_back(method); });
        EXPECT_TRUE(root.publish());
        EXPECT_TRUE(player.publish());
        EXPECT_TRUE(bus->requestName("org.mpris.MediaPlayer2." + name));
    }

    void setStatus(const std::string &value)
    {
        status = value;
        player.emitPropertiesChanged({"PlaybackStatus"});
    }

    dbus::Object root;
    dbus::Object player;
    std::string status = "Stopped";
    dbus::VariantMap metadata;
    std::vector<std::string> calls;
};

} // namespace

TEST(MprisTest, ShowsThePlayerThatLastStartedPlaying)
{
    test::DBusTestClient first;
    FakePlayer music(first.connection.get(), "music");
    music.metadata = {{"xesam:title", dbus::Variant(std::string("Song"))},
                      {"xesam:artist", dbus::Variant(std::vector<std::string>{"A", "B"})},
                      {"mpris:artUrl", dbus::Variant(std::string("file:///art.png"))}};

    shell::MprisManager manager(sessionBus());
    ASSERT_TRUE(test::runUntil([&] { return manager.current() && manager.current()->isReady(); }));
    EXPECT_EQ(manager.currentService(), "org.mpris.MediaPlayer2.music");
    EXPECT_EQ(manager.current()->identity(), "music");
    EXPECT_EQ(manager.current()->title(), "Song");
    EXPECT_EQ(manager.current()->artist(), "A, B");
    EXPECT_EQ(manager.current()->artUrl(), "file:///art.png");
    EXPECT_TRUE(manager.current()->canGoNext());

    music.setStatus("Playing");
    ASSERT_TRUE(test::runUntil(
            [&] { return manager.current()->playbackStatus() == shell::MprisPlayer::PlaybackStatus::Playing; }));

    auto second = std::make_unique<test::DBusTestClient>();
    auto video = std::make_unique<FakePlayer>(second->connection.get(), "video");
    ASSERT_TRUE(test::runUntil([&] { return manager.availableServices().size() == 2; }));
    EXPECT_EQ(manager.currentService(), "org.mpris.MediaPlayer2.music");

    test::runFor(std::chrono::milliseconds(30));
    video->setStatus("Playing");
    test::runFor(std::chrono::milliseconds(30));
    EXPECT_EQ(manager.currentService(), "org.mpris.MediaPlayer2.music");
    music.setStatus("Paused");
    ASSERT_TRUE(test::runUntil([&] { return manager.currentService() == "org.mpris.MediaPlayer2.video"; }));

    manager.current()->playPause();
    manager.current()->next();
    ASSERT_TRUE(test::runUntil([&] { return video->calls.size() == 2; }));
    EXPECT_EQ(video->calls, (std::vector<std::string>{"PlayPause", "Next"}));

    video.reset();
    second.reset();
    EXPECT_TRUE(test::runUntil([&] { return manager.currentService() == "org.mpris.MediaPlayer2.music"; }));
}

TEST(ApplicationMenuTest, SwitchesWithTheActiveApplicationOnceItsMenuIsIn)
{
    test::DBusTestClient application;
    FakeMenuExporter exporter(application.connection.get(), "/MenuBar");
    exporter.layouts[0] = menuWithFileAndEdit();
    exporter.layouts[1] = layout(1, {}, {});
    exporter.layouts[2] = layout(2, {}, {});

    test::FakeApplications applications;
    applications.addSimple("org.example.Editor", "Editor");
    applications.scan();
    test::FakeTaskWindows windows;
    shell::TaskManager tasks(windows, applications, [](int64_t) { return shell::ProcessCommand(); });
    shell::ApplicationMenu menu(sessionBus(), windows, tasks, nullptr);
    int switches = 0;
    auto switched = menu.switched.connect([&] { ++switches; });

    shell::TaskWindow editor;
    editor.appId = "org.example.Editor";
    editor.title = "Draft";
    editor.menuService = application.connection->uniqueName();
    editor.menuPath = "/MenuBar";
    const uint64_t id = windows.add(editor);
    windows.setActive(id);

    ASSERT_TRUE(test::runUntil([&] { return menu.menu() != nullptr; }));
    EXPECT_EQ(menu.title(), "Editor");
    EXPECT_EQ(menu.menu()->root().children.size(), 2u);
    EXPECT_TRUE(test::runUntil([&] { return exporter.called("AboutToShow 1") && exporter.called("AboutToShow 2"); }));

    shell::TaskWindow plain;
    plain.appId = "plain";
    plain.title = "Plain";
    const uint64_t other = windows.add(plain);
    windows.setActive(other);
    ASSERT_TRUE(test::runUntil([&] { return menu.title() == "Plain"; }));
    EXPECT_EQ(menu.menu(), nullptr);

    menu.setDesktop(true);
    ASSERT_TRUE(test::runUntil([&] { return menu.title() == "Desktop"; }));
    menu.hideOtherApplications();
    EXPECT_EQ(windows.requests.back(), "hideOthers 0");

    windows.setActive(0);
    menu.setDesktop(false);
    ASSERT_TRUE(test::runUntil([&] { return menu.title().empty(); }));
    EXPECT_GE(switches, 3);
}

TEST(ApplicationMenuTest, ReadiesTheBarsMenusWithoutOpeningThem)
{
    test::DBusTestClient application;
    FakeMenuExporter exporter(application.connection.get(), "/MenuBar");
    exporter.layouts[0] = menuWithFileAndEdit();
    exporter.layouts[1] = layout(1, {}, {layout(10, {{"label", dbus::Variant(std::string("_Open"))}})});
    exporter.layouts[2] = layout(2, {}, {layout(20, {{"label", dbus::Variant(std::string("_Undo"))}})});

    test::FakeApplications applications;
    applications.addSimple("org.example.Editor", "Editor");
    applications.scan();
    test::FakeTaskWindows windows;
    shell::TaskManager tasks(windows, applications, [](int64_t) { return shell::ProcessCommand(); });
    shell::ApplicationMenu menu(sessionBus(), windows, tasks, nullptr);

    shell::TaskWindow editor;
    editor.appId = "org.example.Editor";
    editor.title = "Draft";
    editor.menuService = application.connection->uniqueName();
    editor.menuPath = "/MenuBar";
    windows.setActive(windows.add(editor));
    ASSERT_TRUE(test::runUntil([&] { return exporter.called("GetLayout 1 1") && exporter.called("GetLayout 2 1"); }));
    EXPECT_TRUE(exporter.called("AboutToShow 1"));
    EXPECT_TRUE(exporter.called("AboutToShow 2"));

    exporter.layouts = {
            {0, layout(0, {},
                       {layout(101, {{"label", dbus::Variant(std::string("_File"))},
                                     {"children-display", dbus::Variant(std::string("submenu"))}}),
                        layout(102, {{"label", dbus::Variant(std::string("_Edit"))},
                                     {"children-display", dbus::Variant(std::string("submenu"))}})})},
            {101, layout(101, {}, {layout(110, {{"label", dbus::Variant(std::string("_Open"))}})})},
            {102, layout(102, {}, {layout(120, {{"label", dbus::Variant(std::string("_Undo"))}})})}};
    exporter.object.emitSignal("LayoutUpdated", uint32_t(2), int32_t(0));
    ASSERT_TRUE(test::runUntil([&] {
        return exporter.called("GetLayout 101 1") && exporter.called("GetLayout 102 1");
    }));
    EXPECT_TRUE(exporter.called("AboutToShow 101"));
    EXPECT_TRUE(exporter.called("AboutToShow 102"));

    const int roots = exporter.count("GetLayout 0 1");
    exporter.object.emitSignal("LayoutUpdated", uint32_t(3), int32_t(0));
    ASSERT_TRUE(test::runUntil([&] { return exporter.count("GetLayout 0 1") > roots; }));
    test::runFor(std::chrono::milliseconds(20));
    EXPECT_EQ(exporter.count("AboutToShow 101"), 1);
    EXPECT_EQ(exporter.count("AboutToShow 102"), 1);
    EXPECT_EQ(std::count_if(exporter.calls.begin(), exporter.calls.end(),
                            [](const std::string &call) { return call.starts_with("Event"); }),
              0);
}

TEST(ApplicationMenuTest, PrefersTheGtkMenusOfAWindow)
{
    GtkEditor gtk;
    test::DBusTestClient other;
    FakeMenuExporter exporter(other.connection.get(), "/MenuBar");
    exporter.layouts[0] = menuWithFileAndEdit();

    test::FakeApplications applications;
    applications.addSimple("org.example.Editor", "Editor");
    applications.scan();
    test::FakeTaskWindows windows;
    shell::TaskManager tasks(windows, applications, [](int64_t) { return shell::ProcessCommand(); });
    shell::ApplicationMenu menu(sessionBus(), windows, tasks, nullptr);

    shell::TaskWindow editor;
    editor.appId = "org.example.Editor";
    editor.title = "Draft";
    editor.gtkMenu = gtk.address();
    editor.menuService = other.connection->uniqueName();
    editor.menuPath = "/MenuBar";
    windows.setActive(windows.add(editor));

    ASSERT_TRUE(test::runUntil([&] { return menu.menu() != nullptr; }));
    EXPECT_EQ(menu.title(), "Editor");
    EXPECT_NE(entryLabelled(*menu.menu(), 0, "_View"), nullptr);
    EXPECT_FALSE(exporter.called("GetLayout 0 1"));
}

TEST(ClockFormatTest, FollowsTheLocalesOrderWithoutCommas)
{
    const base::DateTime time = base::DateTime::utc({2026, 9, 26}, {13, 40, 0, 0});
    // CLDR puts a narrow no-break space before the day period, kept as is.
    EXPECT_EQ(base::Locale("en_US").toString(time, shell::clock_format::pattern("en_US", false)),
              "Sat Sep 26  1:40\u202fPM");
    EXPECT_EQ(base::Locale("en_US").toString(time, shell::clock_format::pattern("en_US", true)),
              "Sat Sep 26  13:40");
    EXPECT_EQ(base::Locale("zh_CN").toString(time, shell::clock_format::pattern("zh_CN", false)),
              "9\xe6\x9c\x88"
              "26\xe6\x97\xa5\xe5\x91\xa8\xe5\x85\xad  \xe4\xb8\x8b\xe5\x8d\x88"
              "1:40");
    EXPECT_EQ(shell::clock_format::toLocaleFormat("d 'de' MMMM"), "d' de 'MMMM");
    EXPECT_EQ(shell::clock_format::toLocaleFormat("G y"), "");

    EXPECT_FALSE(shell::clock_format::showsSeconds(shell::clock_format::pattern("en_US", false)));
    EXPECT_FALSE(shell::clock_format::showsSeconds("H:mm' Uhr 'ddd"));
    EXPECT_FALSE(shell::clock_format::showsSeconds("H:mm' secs'"));
    EXPECT_TRUE(shell::clock_format::showsSeconds("H:mm:ss"));
    EXPECT_TRUE(shell::clock_format::showsSeconds("'a''b' s"));
}

TEST(BatteryTest, PicksTheIconForTheLevel)
{
    EXPECT_EQ(shell::Battery::iconSource(100, true), "battery-level-100-symbolic.svg");
    EXPECT_EQ(shell::Battery::iconSource(95, true), "battery-level-100-symbolic.svg");
    EXPECT_EQ(shell::Battery::iconSource(94, false), "battery-level-90-charging-symbolic.svg");
    EXPECT_EQ(shell::Battery::iconSource(15, true), "battery-level-20-symbolic.svg");
    EXPECT_EQ(shell::Battery::iconSource(14, true), "battery-level-10-symbolic.svg");
    EXPECT_EQ(shell::Battery::iconSource(4, true), "battery-level-0-symbolic.svg");

    EXPECT_EQ(shell::Battery::iconSource(50, true, true), "battery-level-50-saver-symbolic.svg");
    EXPECT_EQ(shell::Battery::iconSource(94, false, true), "battery-level-90-charging-saver-symbolic.svg");
    EXPECT_EQ(shell::Battery::iconSource(4, false, true), "battery-level-0-charging-symbolic.svg");
}

TEST(BatteryTest, ShowsOnceTheServiceComesUp)
{
    test::TemporaryDirectory directory;
    const auto make = [] { return std::make_shared<upower::BatteryStatus>(sessionBus(), nullptr); };
    shell::Battery battery(make(), directory.filePath("shell.conf"));
    battery.followService(sessionBus(), make);
    test::runFor(std::chrono::milliseconds(50));
    EXPECT_FALSE(battery.isAvailable());

    test::DBusTestClient services;
    dbus::Object object(services.connection.get(), "/org/cutefish/Services/Battery",
                        "org.cutefish.Services.Battery");
    object.addProperty("chargePercent", [] { return int32_t(70); });
    object.addProperty("chargeState", [] { return int32_t(1); });
    ASSERT_TRUE(object.publish());
    int changes = 0;
    auto subscription = battery.changed.connect([&] { ++changes; });
    ASSERT_TRUE(services.connection->requestName("org.cutefish.Services"));
    EXPECT_TRUE(test::runUntil([&] { return battery.isAvailable(); }));
    EXPECT_EQ(70, battery.chargePercent());
    EXPECT_GT(changes, 0);
}

TEST(MenuBarTest, ServesOrgCutefishMenuBar)
{
    test::TemporaryDirectory directory;
    directory.write("services.conf", "[Language]\nlanguage=en_US\n\n[Region]\nregion=US\ntwentyFourHour=true\n");
    shell::MenuBar menuBar(sessionBus(), dbus::Connection::system(core::mainLoop()), nullptr,
                           directory.filePath("shell.conf"));
    ASSERT_TRUE(menuBar.registerServices());
    ASSERT_TRUE(test::runUntil([&] { return menuBar.twentyFourTime(); }));
    EXPECT_NE(menuBar.timeFormat().find('H'), std::string::npos);
    EXPECT_EQ(menuBar.timeLocale(), "en_US@hours=h23");

    directory.write("services.conf", "[Language]\nlanguage=en_US\n\n[Region]\nregion=US\n");
    test::DBusTestClient services;
    dbus::Object language(services.connection.get(), "/org/cutefish/Services/Language",
                          "org.cutefish.Services.Language");
    language.addSignal("languageChanged", "");
    ASSERT_TRUE(language.publish());
    ASSERT_TRUE(services.connection->requestName("org.cutefish.Services"));
    language.emitSignal("languageChanged");
    ASSERT_TRUE(test::runUntil([&] { return !menuBar.twentyFourTime(); }));
    EXPECT_EQ(menuBar.timeFormat().find('H'), std::string::npos);

    test::DBusTestClient settings;
    // GTK reads the modules to load from here.
    const dbus::Reply modules = settings.getProperty("org.gtk.Settings", "/org/gtk/Settings", "org.gtk.Settings",
                                                     "Modules");
    EXPECT_EQ(modules.value<dbus::Variant>().value_or(dbus::Variant()).value<std::string>(), "appmenu-gtk-module");

    settings.call("org.cutefish.MenuBar", "/MenuBar", "org.cutefish.MenuBar", "setBatteryPercentage", true);
    EXPECT_TRUE(menuBar.battery().showPercentage());
    EXPECT_TRUE(menuBar.isControlShown(shell::MenuBar::Control::Battery));
    settings.call("org.cutefish.MenuBar", "/MenuBar", "org.cutefish.MenuBar", "setControlShown",
                  std::string("battery"), false);
    EXPECT_FALSE(menuBar.isControlShown(shell::MenuBar::Control::Battery));
    EXPECT_TRUE(menuBar.isControlShown(shell::MenuBar::Control::Network));
    EXPECT_FALSE(menuBar.isControlShown(shell::MenuBar::Control::Bluetooth));
    settings.call("org.cutefish.MenuBar", "/MenuBar", "org.cutefish.MenuBar", "setControlShown",
                  std::string("bluetooth"), true);
    EXPECT_TRUE(menuBar.isControlShown(shell::MenuBar::Control::Bluetooth));
    // 1.4's unset default is a bar that shows its band, so the D-Bus call that
    // matters here is the one that takes it away - and it must say so once.
    EXPECT_TRUE(menuBar.isBackgroundShown());
    int backgroundChanges = 0;
    auto backgroundChanged = menuBar.backgroundChanged.connect([&] { ++backgroundChanges; });
    settings.call("org.cutefish.MenuBar", "/MenuBar", "org.cutefish.MenuBar", "setBackgroundShown", false);
    EXPECT_FALSE(menuBar.isBackgroundShown());
    EXPECT_EQ(backgroundChanges, 1);

    // The band's height and the gap between its marks are reached the same way, because
    // Settings talks to the bar over this interface rather than writing its file.
    int heightChanges = 0, gapChanges = 0;
    auto heightChanged = menuBar.heightChanged.connect([&] { ++heightChanges; });
    auto gapChanged = menuBar.iconGapChanged.connect([&] { ++gapChanges; });
    settings.call("org.cutefish.MenuBar", "/MenuBar", "org.cutefish.MenuBar", "setHeight", 40);
    EXPECT_EQ(40, menuBar.height());
    EXPECT_EQ(1, heightChanges);
    settings.call("org.cutefish.MenuBar", "/MenuBar", "org.cutefish.MenuBar", "setIconGap", 18);
    EXPECT_EQ(18, menuBar.iconGap());
    EXPECT_EQ(1, gapChanges);

    bool requested = false;
    auto subscription = menuBar.powerActions().requested.connect([&] { requested = true; });
    settings.call("org.cutefish.MenuBar", "/MenuBar", "org.cutefish.MenuBar", "requestReboot");
    EXPECT_TRUE(requested);
    EXPECT_EQ(menuBar.powerActions().pending(), shell::PowerActions::Reboot);
    menuBar.powerActions().cancel();
    test::runFor(std::chrono::milliseconds(5));
    EXPECT_EQ(menuBar.powerActions().pending(), shell::PowerActions::None);

    shell::waitForFileThread();
    base::Settings saved(directory.filePath("shell.conf"));
    EXPECT_TRUE(saved.boolValue("MenuBar/BatteryPercentage", false));
    EXPECT_FALSE(saved.boolValue("MenuBar/ShowBattery", true));
    EXPECT_FALSE(saved.contains("MenuBar/ShowWiFi"));
    EXPECT_TRUE(saved.boolValue("MenuBar/ShowBluetooth", false));
    EXPECT_FALSE(saved.boolValue("MenuBar/ShowBackground", true));

    const std::string xml = settings.introspect("org.cutefish.MenuBar", "/MenuBar");
    EXPECT_NE(xml.find("name=\"batteryPercentage\""), std::string::npos);
}

// The set of indicators Settings ▸ Menu ▸ Menu Bar Items offers, and what each one
// answers to. A control with no name cannot be turned off and a control with no key
// cannot stay off across a session, so the table is what the release ships: a row
// missing here is a row missing from the desktop.
TEST(MenuBarTest, EveryMenuItemHasANameAKeyAndAPlaceInTheBar)
{
    using Control = shell::MenuBar::Control;
    struct Expected
    {
        Control control;
        const char *name;
        const char *key;
        bool shown;
    };
    const Expected expected[] {
            {Control::Network, "network", "MenuBar/ShowWiFi", true},
            {Control::Sound, "sound", "MenuBar/ShowSound", true},
            {Control::Battery, "battery", "MenuBar/ShowBattery", true},
            {Control::Bluetooth, "bluetooth", "MenuBar/ShowBluetooth", false},
            {Control::Clock, "clock", "MenuBar/ShowClock", true},
            {Control::Notifications, "notifications", "MenuBar/ShowNotifications", true},
            {Control::Status, "status", "MenuBar/ShowStatus", true},
            {Control::NetworkSpeed, "network-speed", "MenuBar/ShowNetworkSpeed", false},
            {Control::Brightness, "brightness", "MenuBar/ShowBrightness", false},
            {Control::Theme, "theme", "MenuBar/ShowTheme", false},
    };
    ASSERT_EQ(std::size(expected), std::size_t(shell::MenuBar::kControlCount));
    for (const auto &row : expected) {
        EXPECT_EQ(std::string(row.name), shell::MenuBar::controlName(row.control)) << row.name;
        EXPECT_EQ(std::string(row.key), shell::MenuBar::controlKey(row.control)) << row.name;
        EXPECT_EQ(row.shown, shell::MenuBar::controlShownByDefault(row.control)) << row.name;
        EXPECT_EQ(row.control, shell::MenuBar::controlFromName(row.name).value_or(Control::Network)) << row.name;
    }
    // 1.2 and 1.3 called the network menu "wifi"; an older Settings still reaches it.
    EXPECT_EQ(Control::Network, shell::MenuBar::controlFromName("wifi").value_or(Control::Sound));
    EXPECT_EQ(std::nullopt, shell::MenuBar::controlFromName("nonsense"));
}

// The corner radius is a whole number of logical pixels, kept in the bar's own file,
// and a file that says otherwise is pulled back into the slider's range rather than
// drawn as it was written.
TEST(MenuBarTest, TheCornerRadiusIsKeptAndClamped)
{
    test::TemporaryDirectory directory;
    shell::MenuBar menuBar(sessionBus(), nullptr, nullptr, directory.filePath("shell.conf"));
    EXPECT_FALSE(menuBar.hasCornerRadius());

    int changes = 0;
    auto radiusChanged = menuBar.radiusChanged.connect([&] { ++changes; });
    menuBar.setCornerRadius(14);
    EXPECT_TRUE(menuBar.hasCornerRadius());
    EXPECT_EQ(14, menuBar.cornerRadius());
    EXPECT_EQ(1, changes);
    // The same number again is not a change the bar has to answer.
    menuBar.setCornerRadius(14);
    EXPECT_EQ(1, changes);
    // Past the slider is the end of the slider.
    menuBar.setCornerRadius(200);
    EXPECT_EQ(int(shell::MenuBarMetrics::kMaxCornerRadius), menuBar.cornerRadius());
    menuBar.setCornerRadius(-9);
    EXPECT_EQ(0, menuBar.cornerRadius());
    EXPECT_EQ(3, changes);

    shell::waitForFileThread();
    base::Settings saved(directory.filePath("shell.conf"));
    EXPECT_EQ(0, saved.intValue("MenuBar/CornerRadius", -1));

    directory.write("shell.conf", "[MenuBar]\nCornerRadius=9999\n");
    shell::MenuBar reloaded(sessionBus(), nullptr, nullptr, directory.filePath("shell.conf"));
    ASSERT_TRUE(test::runUntil([&] { return reloaded.hasCornerRadius(); }));
    EXPECT_EQ(int(shell::MenuBarMetrics::kMaxCornerRadius), reloaded.cornerRadius());
}

// The band's height and the gap between its marks are two more whole numbers of logical
// pixels kept in the bar's own file and clamped the same way. Unlike the radius neither has
// an "unset": both fall back to the bar's own shipped number rather than to a theme's, so a
// bar that was never configured still has an answer, and it is the number it drew with
// before these settings existed.
TEST(MenuBarTest, TheHeightAndIconGapAreKeptAndClamped)
{
    test::TemporaryDirectory directory;
    shell::MenuBar menuBar(sessionBus(), nullptr, nullptr, directory.filePath("shell.conf"));
    EXPECT_EQ(shell::MenuBarMetrics::kDefaultHeight, menuBar.height());
    EXPECT_EQ(shell::MenuBarMetrics::kDefaultIconGap, menuBar.iconGap());

    int heights = 0;
    int gaps = 0;
    auto heightChanged = menuBar.heightChanged.connect([&] { ++heights; });
    auto gapChanged = menuBar.iconGapChanged.connect([&] { ++gaps; });
    menuBar.setHeight(40);
    EXPECT_EQ(40, menuBar.height());
    EXPECT_EQ(1, heights);
    // The same number again is not a change the bar has to answer.
    menuBar.setHeight(40);
    EXPECT_EQ(1, heights);
    menuBar.setIconGap(18);
    EXPECT_EQ(18, menuBar.iconGap());
    EXPECT_EQ(1, gaps);
    // Past the slider is the end of the slider.
    menuBar.setHeight(400);
    EXPECT_EQ(int(shell::MenuBarMetrics::kMaxHeight), menuBar.height());
    menuBar.setHeight(10);
    EXPECT_EQ(int(shell::MenuBarMetrics::kMinHeight), menuBar.height());
    menuBar.setIconGap(0);
    EXPECT_EQ(int(shell::MenuBarMetrics::kMinIconGap), menuBar.iconGap());
    menuBar.setIconGap(999);
    EXPECT_EQ(int(shell::MenuBarMetrics::kMaxIconGap), menuBar.iconGap());
    EXPECT_EQ(3, heights);
    EXPECT_EQ(3, gaps);

    shell::waitForFileThread();
    base::Settings saved(directory.filePath("shell.conf"));
    EXPECT_EQ(int(shell::MenuBarMetrics::kMinHeight), saved.intValue("MenuBar/Height", -1));
    EXPECT_EQ(int(shell::MenuBarMetrics::kMaxIconGap), saved.intValue("MenuBar/IconGap", -1));

    // A file another program wrote is pulled back into the slider's range rather than drawn
    // as it was written.
    directory.write("shell.conf", "[MenuBar]\nHeight=400\nIconGap=0\n");
    shell::MenuBar reloaded(sessionBus(), nullptr, nullptr, directory.filePath("shell.conf"));
    ASSERT_TRUE(test::runUntil([&] { return reloaded.height() != shell::MenuBarMetrics::kDefaultHeight; }));
    EXPECT_EQ(int(shell::MenuBarMetrics::kMaxHeight), reloaded.height());
    EXPECT_EQ(int(shell::MenuBarMetrics::kMinIconGap), reloaded.iconGap());
}

TEST(MenuBarTest, ReadsTheBackgroundFromItsFile)
{
    // A stated choice beats the default in both directions: the file that says off gets
    // the row of plates 1.2 and 1.3 shipped, and the file that says on gets the band.
    test::TemporaryDirectory directory;
    directory.write("shell.conf", "[MenuBar]\nShowBackground=false\n");
    shell::MenuBar off(sessionBus(), dbus::Connection::system(core::mainLoop()), nullptr,
                       directory.filePath("shell.conf"));
    // The file is read on the file thread, so the bar's own first answer is still the
    // release's default - the band. What the test is about is that the stated choice beats
    // it as soon as it is read, and that it beats it in both directions.
    EXPECT_TRUE(off.isBackgroundShown());
    EXPECT_TRUE(test::runUntil([&] { return !off.isBackgroundShown(); }));

    directory.write("shell.conf", "[MenuBar]\nShowBackground=true\n");
    shell::MenuBar on(sessionBus(), dbus::Connection::system(core::mainLoop()), nullptr,
                      directory.filePath("shell.conf"));
    EXPECT_TRUE(test::runUntil([&] { return on.isBackgroundShown(); }));
}

TEST(MenuBarTest, AnUnconfiguredBarShowsItsGlassBand)
{
    // 1.2 and 1.3 drew the row of cells straight onto the wallpaper because there was no
    // bar to draw behind them. 1.4's bar is a strip of glass, and the toggle still says
    // otherwise for anyone who wrote it - but the release's own look is what a file that
    // never mentioned it gets.
    test::TemporaryDirectory directory;
    directory.write("shell.conf", "");
    shell::MenuBar menuBar(sessionBus(), dbus::Connection::system(core::mainLoop()), nullptr,
                           directory.filePath("shell.conf"));
    EXPECT_TRUE(menuBar.isBackgroundShown());
    // No number was chosen, so the model says so rather than claiming a zero: it is the
    // bar's view that then keeps the theme's 8, and its own test says that.
    EXPECT_FALSE(menuBar.hasCornerRadius());
}

TEST(VpnNotifierTest, TellsAFailedVpnAndOpensItsPage)
{
    test::DBusTestClient server;
    dbus::Object notifications(server.connection.get(), "/org/freedesktop/Notifications",
                               "org.freedesktop.Notifications");
    std::vector<std::string> shown;
    std::string entry;
    notifications.addMethod("Notify", "susssasa{sv}i", "u", [&](dbus::MethodCall &call) {
        std::string appName;
        uint32_t replaces = 0;
        std::string icon;
        std::string summary;
        std::string body;
        std::vector<std::string> actions;
        dbus::VariantMap hints;
        call.read(appName, replaces, icon, summary, body, actions, hints);
        shown = {icon, summary, body, actions.empty() ? std::string() : actions.front()};
        entry = hints["desktop-entry"].value<std::string>();
        call.replyWith({dbus::Variant(uint32_t(7))});
    });
    notifications.addSignal("ActionInvoked", "us");
    ASSERT_TRUE(notifications.publish());
    ASSERT_TRUE(server.connection->requestName("org.freedesktop.Notifications"));

    shell::VpnNotifier notifier(sessionBus());
    int opened = 0;
    notifier.openSettings = [&] { ++opened; };
    notifier.vpnFailed("Office", "The VPN service stopped.");
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty(); }));
    EXPECT_EQ((std::vector<std::string>{"network-vpn", "VPN connection failed",
                                        "\u201COffice\u201D could not connect. The VPN service stopped.", "default"}),
              shown);
    EXPECT_EQ("cutefish-settings", entry);
    test::runFor(std::chrono::milliseconds(20));
    notifications.emitSignal("ActionInvoked", uint32_t(3), std::string("default"));
    test::runFor(std::chrono::milliseconds(50));
    EXPECT_EQ(0, opened);
    notifications.emitSignal("ActionInvoked", uint32_t(7), std::string("default"));
    EXPECT_TRUE(test::runUntil([&] { return opened == 1; }));
}

TEST(MenuBarTest, PlaybackShortcutsControlCurrentPlayerAndNoPlayerIsHarmless)
{
    test::TemporaryDirectory directory;
    shell::MenuBar bar(sessionBus(), nullptr, nullptr, directory.filePath("shell.conf"));
    ASSERT_TRUE(bar.registerServices());
    test::DBusTestClient caller;
    caller.call("org.cutefish.MenuBar", "/MenuBar", "org.cutefish.MenuBar", "mediaPlayPause");
    test::DBusTestClient app;
    FakePlayer music(app.connection.get(), "shortcut_test");
    ASSERT_TRUE(test::runUntil([&] { return bar.mpris().current() && bar.mpris().current()->isReady(); }));
    for (const char *method : {"mediaPlayPause", "mediaPause", "mediaPrevious", "mediaNext", "mediaStop"})
        caller.call("org.cutefish.MenuBar", "/MenuBar", "org.cutefish.MenuBar", method);
    ASSERT_TRUE(test::runUntil([&] { return music.calls.size() == 5; }));
    EXPECT_EQ((std::vector<std::string>{"PlayPause", "Pause", "Previous", "Next", "Stop"}), music.calls);
}

TEST(NetworkSpeedTest, TheDefaultRouteIsTheOneTheKernelWouldUse)
{
    // The header names the columns instead of filling them; a link-local and a loopback
    // route both have a zero destination in the second column only by coincidence of
    // the mask, and neither is a default.
    const std::string routes =
            "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n"
            "wlan0\t0000FEA9\t00000000\t0001\t0\t0\t300\tFFFFFF00\t0\t0\t0\n"
            "lo\t00000000\t00000000\t0008\t0\t0\t0\t00000000\t0\t0\t0\n";
    EXPECT_EQ("", shell::NetworkSpeed::defaultInterface(routes));

    // Two defaults: the lower metric wins, which is what the kernel's own choice is.
    const std::string two = routes +
            "wlan0\t00000000\t010116AC\t0003\t0\t0\t600\t00000000\t0\t0\t0\n"
            "eth0\t00000000\t016E1FAC\t0003\t0\t0\t100\t00000000\t0\t0\t0\n";
    EXPECT_EQ("eth0", shell::NetworkSpeed::defaultInterface(two));

    // A default route that is not up is not a route.
    const std::string down = routes + "eth0\t00000000\t016E1FAC\t0002\t0\t0\t100\t00000000\t0\t0\t0\n";
    EXPECT_EQ("", shell::NetworkSpeed::defaultInterface(down));
}

TEST(NetworkSpeedTest, TheCountersAreTheOnesForTheNamedInterface)
{
    const std::string dev =
            "Inter-|   Receive                                                |  Transmit\n"
            " face |bytes    packets errs drop fifo frame compressed multicast|bytes    packets errs drop fifo colls carrier compressed\n"
            "    lo: 1111111   22222    0    0    0     0          0         0  1111111   22222    0    0    0     0       0          0\n"
            "wlan0: 33333333  44444    0    0    0     0          0         0   5555555   66666    0    0    0     0       0          0\n";
    unsigned long long received = 0, sent = 0;
    // The name is padded out to a fixed width, so it is the word before the colon.
    ASSERT_TRUE(shell::NetworkSpeed::counters(dev, "wlan0", received, sent));
    EXPECT_EQ(33333333ull, received);
    EXPECT_EQ(5555555ull, sent);
    ASSERT_TRUE(shell::NetworkSpeed::counters(dev, "lo", received, sent));
    EXPECT_EQ(1111111ull, received);
    // A card that is not in the file has no counters, which is not the same as zero.
    EXPECT_FALSE(shell::NetworkSpeed::counters(dev, "docker7", received, sent));
}

TEST(NetworkSpeedTest, TheRatesAreSaidInUnitsTheRowCanHold)
{
    using shell::NetworkSpeed;
    EXPECT_EQ("0 B/s", NetworkSpeed::format(0));
    // Nothing is invented below a byte, and a byte is not rounded up to a kilobyte.
    EXPECT_EQ("512 B/s", NetworkSpeed::format(512));
    EXPECT_EQ("1023 B/s", NetworkSpeed::format(1023));
    EXPECT_EQ("1.0 KB/s", NetworkSpeed::format(1024));
    EXPECT_EQ("1.5 KB/s", NetworkSpeed::format(1536));
    EXPECT_EQ("14 KB/s", NetworkSpeed::format(14 * 1024));
    EXPECT_EQ("1.4 MB/s", NetworkSpeed::format(1.4 * 1024 * 1024));
    EXPECT_EQ("3.0 GB/s", NetworkSpeed::format(3.0 * 1024 * 1024 * 1024));
    // Past the last unit the number keeps counting rather than saying "TB/s" it has no
    // column for, and a negative reading is not a rate at all.
    EXPECT_EQ("1024 GB/s", NetworkSpeed::format(1024.0 * 1024 * 1024 * 1024));
    EXPECT_EQ("0 B/s", NetworkSpeed::format(-5));
}

TEST(NetworkSpeedTest, ARateIsTwoSamplesOfOneInterfaceAndNothingElse)
{
    // The kernel's own column layout, shortened to two interfaces: a row is nine
    // numbers, of which the first is received bytes and the ninth is sent.
    const std::string routeWlan =
            "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\n"
            "wlan0\t00000000\t010116AC\t0003\t0\t0\t600\n";
    const std::string routeEth =
            "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\n"
            "eth0\t00000000\t016E1FAC\t0003\t0\t0\t100\n";
    const std::string routeNone =
            "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\n"
            "lo\t00000000\t00000000\t0008\t0\t0\t0\n";
    const auto dev = [](const std::string &interface, unsigned long long in, unsigned long long out) {
        return "Inter-|   Receive                |  Transmit\n"
               " face |bytes packets errs drop fifo frame compressed multicast|bytes packets\n"
               + interface + ": " + std::to_string(in) + " 10 0 0 0 0 0 0 " + std::to_string(out) + "\n";
    };

    test::TemporaryDirectory directory;
    directory.write("net/route", routeWlan);
    directory.write("net/dev", dev("wlan0", 1000, 500));
    int changes = 0;
    shell::NetworkSpeed speed(directory.path());
    const auto subscription = speed.changed.connect([&changes] { ++changes; });
    speed.sample();
    // One sample says where traffic goes, not how fast it went, and an unchanged
    // reading is not something to tell the bar about.
    EXPECT_FALSE(speed.rate().known);
    EXPECT_EQ(0, changes);

    directory.write("net/dev", dev("wlan0", 3000, 700));
    speed.sample();
    ASSERT_TRUE(speed.rate().known);
    EXPECT_GT(speed.rate().down, 0);
    // 2000 bytes in over 200 out, in the same interval.
    EXPECT_GT(speed.rate().down, speed.rate().up);
    EXPECT_EQ(1, changes);

    // The route moved to another card: the difference between two interfaces' counters
    // is not a rate, so the reading starts again.
    directory.write("net/route", routeEth);
    directory.write("net/dev", dev("eth0", 9000, 900));
    speed.sample();
    EXPECT_FALSE(speed.rate().known);
    EXPECT_EQ(2, changes);

    // Counters that went backwards - a card recreated, a reboot, a wrap - are the same
    // story. The row shows zero rather than a negative rate.
    directory.write("net/dev", dev("eth0", 100, 90));
    speed.sample();
    ASSERT_TRUE(speed.rate().known);
    EXPECT_DOUBLE_EQ(0, speed.rate().down);
    EXPECT_DOUBLE_EQ(0, speed.rate().up);
    EXPECT_EQ(3, changes);

    // No default route at all, and the indicator has nothing to report.
    directory.write("net/route", routeNone);
    speed.sample();
    EXPECT_FALSE(speed.rate().known);
    EXPECT_EQ(4, changes);
}
