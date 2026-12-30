// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_SESSION_SESSION_CONTROLLER_H_
#define CUTEFISH_SESSION_SESSION_CONTROLLER_H_

#include <chrono>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/timer.h"
#include "input/session_gate.h"
#include "session/secure_container.h"
#include "session/session_state.h"

namespace cutefish::compositor {
class Surface;
}

namespace cutefish::display {
struct AppliedConfiguration;
}

namespace cutefish::scene {
class Node;
}

namespace cutefish::session {

class SecureContainer;

class SessionController : public input::SessionGate
{
public:
    class Delegate
    {
    public:
        virtual ~Delegate() = default;

        virtual void onSessionBlocked() { }

        virtual void onSessionUnblocked() { }
    };

    explicit SessionController(SecureContainer *secure, Delegate *delegate = nullptr,
                               SessionState initial = SessionState::Active);
    SessionController(const SessionController &) = delete;
    SessionController &operator=(const SessionController &) = delete;
    ~SessionController() override;

    // How long a transition is allowed to take before the wait is worth writing down: long
    // enough for the uncover animation and the frame at the end of it, short enough that a
    // display which will not answer is named while the user is still looking at a locked screen.
    static constexpr std::chrono::milliseconds kStallWarning {2000};

    SessionState state() const { return m_state; }

    bool isBlocked() const { return isSessionBlocked(m_state); }

    bool isSleeping() const { return m_sleeping; }
    void setSleeping(bool sleeping);

    SecureContainer *secureContainer() const { return m_secure; }

    bool requestLock();

    void notifyOutputPresented(std::string_view outputName);

    void notifyFramePresented();

    bool requestUnlock();

    // How long the transition that last finished took, in milliseconds, or -1 when none has.
    // A lock and an unlock both end when every output has shown the frame that was asked of it,
    // so this is the wait a user feels: it starts when the state changed and stops there.
    double lastTransitionMs() const { return m_lastTransitionMs; }

    // The outputs a running transition still waits for; empty when nothing is owed.
    std::vector<std::string> outstandingOutputs() const;

    // True once the transition now running has waited longer than a frame and an animation
    // account for. What it was still waiting for is kept in stalledOn() - a display that is
    // off, a display that stopped flipping - and both are cleared when the next transition
    // begins. Nothing here ends a transition early: waiting is the whole point of one.
    bool stalled() const { return m_stalled; }
    const std::vector<std::string> &stalledOn() const { return m_stalledOn; }

    void setOutputs(const std::vector<SecureOutput> &outputs);
    void setDisplayConfiguration(const display::AppliedConfiguration &configuration);

    bool allowsCapture() const { return !isBlocked(); }

    bool allowsDirectScanout() const { return !isBlocked(); }

    void addObserver(SessionObserver *observer);
    void removeObserver(SessionObserver *observer);

    bool restrictsInput() const override { return isBlocked(); }

    scene::Node *inputRoot() const override;

    input::EventSink *secureInput() const override { return m_authInput; }

    void setAuthInput(input::EventSink *input) { m_authInput = input; }

    bool allowsFocus(const compositor::Surface *surface) const override;
    bool allowsActivation() const override;

private:
    void setState(SessionState state);
    bool everyOutputPresented() const;
    void finishTransition();
    void beginTransition();
    // True when this ended a transition, which is the one case with a duration to report.
    bool endTransition(SessionState state);

    input::EventSink *m_authInput = nullptr;
    SecureContainer *m_secure = nullptr;
    Delegate *m_delegate = nullptr;
    std::vector<SessionObserver *> m_observers;
    std::set<std::string, std::less<>> m_presentedOutputs;
    SessionState m_state = SessionState::Active;
    SessionState m_unlockingFrom = SessionState::Locked;
    bool m_sleeping = false;
    // A state change asked for from inside the notification of one is run afterwards, so no
    // observer is handed a state the session has already left.
    bool m_notifying = false;
    bool m_finishPending = false;
    std::optional<std::chrono::steady_clock::time_point> m_transitionStarted;
    double m_lastTransitionMs = -1;
    bool m_stalled = false;
    std::vector<std::string> m_stalledOn;
    base::Timer m_stallWatch;};

} // namespace cutefish::session

#endif // CUTEFISH_SESSION_SESSION_CONTROLLER_H_
