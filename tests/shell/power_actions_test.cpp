// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <map>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "base/dbus.h"
#include "core/main_loop.h"
#include "dbus_test_client.h"
#include "loop_test_util.h"
#include "shell/menubar/power_actions.h"

using namespace cutefish;
namespace dbus = base::dbus;

namespace {

// One bus connection per test: the names it claims - logind's among them - go back to the
// bus when it closes, so a test that wants no logind at all is not troubled by the one
// that wanted a refusing logind before it.
class Bus
{
public:
    Bus()
        : connection(dbus::Connection::open(dbus::Connection::Bus::Session, core::mainLoop()))
    {
        EXPECT_NE(nullptr, connection.get());
    }

    void claim(const std::string &name) { EXPECT_TRUE(connection->requestName(name)); }

    std::unique_ptr<dbus::Connection> connection;
};

// org.freedesktop.login1.Manager, as far as the desktop reads it: the four answers about
// what this session may ask for, and a PropertiesChanged when one of them moves.
class FakeLogin
{
public:
    explicit FakeLogin(Bus &bus)
        : m_object(bus.connection.get(), "/org/freedesktop/login1", "org.freedesktop.login1.Manager")
    {
        bus.claim("org.freedesktop.login1");
        for (const char *name : kNames) {
            m_answers[name] = "yes";
            const std::string key = name;
            m_object.addProperty(key, [this, key] { return m_answers[key]; });
        }
        EXPECT_TRUE(m_object.publish());
    }

    void set(const std::string &name, const std::string &answer)
    {
        m_answers[name] = answer;
        m_object.emitPropertiesChanged({name});
    }

    static inline const std::vector<const char *> kNames {"CanLockScreen", "CanSuspend", "CanReboot",
                                                          "CanPowerOff"};

private:
    std::map<std::string, std::string> m_answers;
    dbus::Object m_object;
};

// org.cutefish.Session: the service that takes the machine down, and the one that says when
// it has begun to.
class FakeSession
{
public:
    explicit FakeSession(Bus &bus)
        : m_object(bus.connection.get(), "/Session", "org.cutefish.Session")
    {
        bus.claim("org.cutefish.Session");
        for (const char *method : {"logout", "reboot", "powerOff", "suspend"}) {
            const std::string name = method;
            m_object.addMethod(
                    name, "", "",
                    [this, name](dbus::MethodCall &call) {
                        calls.push_back(name);
                        call.reply();
                    });
        }
        EXPECT_TRUE(m_object.publish());
    }

    std::vector<std::string> calls;

private:
    dbus::Object m_object;
};

} // namespace

// Every action starts allowed: a desktop that cannot reach logind - a test, a session
// without polkit - must keep the controls its own service answers for rather than lose
// them to an answer it never got.
TEST(PowerActionsTest, WithoutAnAnswerTheActionsStay)
{
    Bus bus;
    FakeSession session(bus);
    shell::PowerActions actions(bus.connection.get());
    test::roundTrip(bus.connection.get());
    EXPECT_TRUE(actions.canLockScreen());
    EXPECT_TRUE(actions.canSuspend());
    EXPECT_TRUE(actions.canReboot());
    EXPECT_TRUE(actions.canPowerOff());

    // Asked, they are asked: confirming the dialog tells the session service, which is the
    // one that can actually take the machine down.
    actions.request(shell::PowerActions::Reboot);
    EXPECT_EQ(shell::PowerActions::Reboot, actions.pending());
    actions.confirm();
    ASSERT_TRUE(test::runUntil([&] { return !session.calls.empty(); }));
    EXPECT_EQ(std::vector<std::string> {"reboot"}, session.calls);
    EXPECT_EQ(shell::PowerActions::None, actions.pending());
}

// A refusal is an answer, and the only kind that removes a control. "challenge" and
// "auth_cancelled" differ: the first means polkit will ask, so the desktop may still
// offer the button; the second means the user already said no to being asked.
TEST(PowerActionsTest, LogindsRefusalsRemoveTheControlsTheyRefuse)
{
    Bus bus;
    FakeLogin login(bus);
    login.set("CanSuspend", "no");
    login.set("CanPowerOff", "auth_cancelled");
    login.set("CanReboot", "challenge");
    shell::PowerActions actions(bus.connection.get());
    // Asked once, and the answer read: what was refused is gone, what was only questioned
    // stays.
    ASSERT_TRUE(test::runUntil([&] { return !actions.canSuspend() && !actions.canPowerOff(); }))
            << "the desktop never read logind's answer";
    EXPECT_TRUE(actions.canLockScreen());
    EXPECT_TRUE(actions.canReboot());

    int changes = 0;
    base::Subscription watched = actions.capabilitiesChanged.connect([&] { ++changes; });
    // A seat that is let sleep again gets its button back, without anyone restarting the
    // shell and without the other answers being asked again.
    login.set("CanSuspend", "yes");
    ASSERT_TRUE(test::runUntil([&] { return actions.canSuspend(); }));
    EXPECT_EQ(1, changes);
    EXPECT_FALSE(actions.canPowerOff());
    EXPECT_TRUE(actions.canReboot());

    // An answer that repeats what the desktop already believed changes nothing.
    login.set("CanReboot", "yes");
    test::runFor(std::chrono::milliseconds(100));
    EXPECT_EQ(1, changes);
    EXPECT_TRUE(actions.canReboot());
}

// logind's properties arrive and leave; one that is not in the reply says nothing about
// the action it does not name.
TEST(PowerActionsTest, AnIncompleteAnswerChangesNothingElse)
{
    Bus bus;
    FakeLogin login(bus);
    shell::PowerActions actions(bus.connection.get());
    test::roundTrip(bus.connection.get());
    ASSERT_TRUE(test::runUntil([&] { return actions.canLockScreen(); }));

    int changes = 0;
    base::Subscription watched = actions.capabilitiesChanged.connect([&] { ++changes; });
    login.set("CanLockScreen", "no");
    ASSERT_TRUE(test::runUntil([&] { return !actions.canLockScreen(); }));
    EXPECT_EQ(1, changes);
    EXPECT_TRUE(actions.canSuspend());
    EXPECT_TRUE(actions.canReboot());
    EXPECT_TRUE(actions.canPowerOff());
}
