// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/menubar/power_actions.h"

#include <chrono>

#include "base/logging.h"

namespace cutefish::shell {

namespace dbus = base::dbus;

static const base::LogCategory cfPower("cutefish.shell.power");

namespace {

const char *const kLoginService = "org.freedesktop.login1";
const char *const kLoginPath = "/org/freedesktop/login1";
const char *const kLoginManager = "org.freedesktop.login1.Manager";

// logind answers "yes", "challenge", "auth_required", "auth_cancelled" or "no". Only the
// two answers that mean it will not happen are a reason to leave the button out: a thing
// that needs a polkit dialog is still a thing the user can do.
bool refused(const std::optional<std::string> &answer)
{
    return answer && (*answer == "no" || *answer == "auth_cancelled");
}

std::optional<std::string> capability(const dbus::VariantMap &capabilities, const char *name)
{
    const auto it = capabilities.find(name);
    return it == capabilities.end() ? std::nullopt : it->second.get<std::string>();
}

} // namespace

PowerActions::PowerActions(dbus::Connection *bus, dbus::Connection *systemBus)
    : m_session(bus, "org.cutefish.Session", "/Session", "org.cutefish.Session")
    , m_screenSaver(bus, "org.freedesktop.ScreenSaver", "/ScreenSaver", "org.freedesktop.ScreenSaver")
    , m_login(systemBus ? systemBus : bus, kLoginService, kLoginPath, kLoginManager)
{
    m_clear.setSingleShot(true);
    m_clear.onTimeout = [this] { setPending(None); };
    askCapabilities();
    // A seat change or a new inhibitor moves logind's answers; the desktop follows rather
    // than keeping a button it was told against.
    m_capabilityWatch = m_login.onPropertiesChanged(
            [this](const dbus::VariantMap &changed, const std::vector<std::string> &) {
                applyCapabilities(changed);
            });
}

// Asked once, off the main thread's way: a shell that starts before logind has an answer
// must not wait for one.
void PowerActions::askCapabilities()
{
    m_calls.track([&](std::function<void()> finished) {
        return m_login.getAllAsync([this, finished](const dbus::Reply &reply) {
            if (!reply.isError()) {
                if (const std::optional<dbus::VariantMap> capabilities = reply.value<dbus::VariantMap>())
                    applyCapabilities(*capabilities);
            }
            finished();
        });
    });
}

void PowerActions::applyCapabilities(const dbus::VariantMap &changed)
{
    const auto apply = [&](const char *name, bool &target) {
        const std::optional<std::string> answer = capability(changed, name);
        if (answer)
            target = !refused(answer);
    };
    const bool before[4] = {m_canLockScreen, m_canSuspend, m_canReboot, m_canPowerOff};
    apply("CanLockScreen", m_canLockScreen);
    apply("CanSuspend", m_canSuspend);
    apply("CanReboot", m_canReboot);
    apply("CanPowerOff", m_canPowerOff);
    if (before[0] != m_canLockScreen || before[1] != m_canSuspend || before[2] != m_canReboot
            || before[3] != m_canPowerOff)
        capabilitiesChanged();
}

void PowerActions::setPending(Action action)
{
    if (m_pending == action)
        return;
    m_pending = action;
    pendingChanged();
}

void PowerActions::request(Action action)
{
    if (action == None)
        return;
    m_clear.stop();
    setPending(action);
    requested();
}

void PowerActions::confirm()
{
    const Action action = m_pending;
    m_clear.start(std::chrono::nanoseconds(0));
    switch (action) {
    case Logout:
        logout();
        break;
    case Reboot:
        reboot();
        break;
    case Shutdown:
        shutdown();
        break;
    case None:
        break;
    }
}

void PowerActions::cancel()
{
    m_clear.start(std::chrono::nanoseconds(0));
}

// Nothing to wait for: the session quits every application first, however long
// that takes.
void PowerActions::callSession(const char *method)
{
    if (!m_session.send(method))
        CF_WARNING(cfPower) << "Unable to request" << method << "from the session";
}

void PowerActions::logout()
{
    callSession("logout");
}

void PowerActions::reboot()
{
    callSession("reboot");
}

void PowerActions::shutdown()
{
    callSession("powerOff");
}

void PowerActions::suspend()
{
    m_calls.track([&](std::function<void()> finished) {
        return m_session.callAsync("suspend", [finished](const dbus::Reply &reply) {
            if (reply.isError())
                CF_WARNING(cfPower) << "Unable to request suspend:" << reply.error().message;
            finished();
        });
    });
}

void PowerActions::lockScreen()
{
    m_calls.track([&](std::function<void()> finished) {
        return m_screenSaver.callAsync("Lock", [finished](const dbus::Reply &reply) {
            if (reply.isError())
                CF_WARNING(cfPower) << "Unable to request screen lock:" << reply.error().message;
            finished();
        });
    });
}

} // namespace cutefish::shell
