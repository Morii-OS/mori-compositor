// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_SHELL_MENUBAR_POWER_ACTIONS_H_
#define CUTEFISH_SHELL_MENUBAR_POWER_ACTIONS_H_

#include "base/dbus.h"
#include "base/signal.h"
#include "base/timer.h"
#include "shell/common/pending_calls.h"

namespace cutefish::shell {

// The session's own power actions, and what logind says this session may ask for.
class PowerActions
{
public:
    enum Action {
        None,
        Logout,
        Reboot,
        Shutdown,
    };

    // logind lives on the system bus. Without one - a test, a session without polkit -
    // the actions are asked of the bus the object was given, which is the bus the desktop
    // itself answers on.
    explicit PowerActions(base::dbus::Connection *bus = base::dbus::Connection::session(),
                          base::dbus::Connection *systemBus = nullptr);

    // None while the dialog is not up.
    Action pending() const { return m_pending; }

    void request(Action action);
    // The pending action clears on the next turn of the loop: the dialog's
    // answer is still on the stack.
    void confirm();
    void cancel();

    void logout();
    void reboot();
    void shutdown();
    void suspend();
    void lockScreen();

    // logind's own answer to whether this session is allowed to ask. A button for something
    // the session is refused is a control that does nothing, so the desktop asks before it
    // draws one. Every action starts out allowed: a session that cannot reach logind keeps
    // the actions its own service answers for rather than losing them to a missing answer.
    bool canLockScreen() const { return m_canLockScreen; }
    bool canSuspend() const { return m_canSuspend; }
    bool canReboot() const { return m_canReboot; }
    bool canPowerOff() const { return m_canPowerOff; }

    base::Signal<> pendingChanged;
    base::Signal<> requested;
    base::Signal<> capabilitiesChanged;

private:
    void setPending(Action action);
    void callSession(const char *method);
    void askCapabilities();
    void applyCapabilities(const base::dbus::VariantMap &changed);

    base::dbus::Proxy m_session;
    base::dbus::Proxy m_screenSaver;
    base::dbus::Proxy m_login;
    base::dbus::Match m_capabilityWatch;
    PendingCalls m_calls;
    Action m_pending = None;
    base::Timer m_clear;
    bool m_canLockScreen = true;
    bool m_canSuspend = true;
    bool m_canReboot = true;
    bool m_canPowerOff = true;
};

} // namespace cutefish::shell

#endif // CUTEFISH_SHELL_MENUBAR_POWER_ACTIONS_H_
