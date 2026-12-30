// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_SHELL_MENUBAR_NETWORK_SPEED_H_
#define CUTEFISH_SHELL_MENUBAR_NETWORK_SPEED_H_

#include <chrono>
#include <string>

#include "base/signal.h"
#include "base/timer.h"

namespace cutefish::shell {

// What the kernel counts on the interface the session's traffic actually uses.
//
// Nothing on Mori's D-Bus reports throughput: NetworkManager's devices carry state,
// not counters, and the counters under /sys/class/net are only meaningful for the
// interface the routing table picks. So this reads the two files the kernel keeps for
// exactly that question - the routing table for which interface, and /proc/net/dev for
// its counters - the same two an "ifstat" is built out of, and no daemon is needed.
//
// The reading is a difference, which is why a rate needs two samples of the same
// interface: the first one says only where traffic goes. A bar item must not show a
// number it has not measured, so nothing is reported until there is a difference to
// report, and an interface that disappears under the sample resets it.
class NetworkSpeed
{
public:
    struct Rate {
        // False while there is no rate to show: no default route, no counters for
        // the interface the route names, or no previous sample of it to compare with.
        bool known = false;
        // Bytes per second since the previous sample.
        double down = 0;
        double up = 0;

        bool operator==(const Rate &) const = default;
    };

    // A second, because that is how often a moving number is worth moving, and two
    // whole-file reads of a few hundred bytes is nothing next to what the shell
    // already does per frame.
    static constexpr std::chrono::milliseconds kInterval {1000};

    // `procDirectory` is the kernel's, or a test's.
    explicit NetworkSpeed(std::string procDirectory = "/proc");

    // Idempotent; `stop()` leaves the last rate alone, so an item that is turned back
    // on does not have to wait for a first sample again.
    void start();
    void stop();
    bool isRunning() const { return m_timer.isActive(); }

    const Rate &rate() const { return m_rate; }
    // Only when a number changed, so the bar is not asked to lay itself out once a
    // second while the link is idle.
    base::Signal<> changed;

    // Asks the kernel now, rather than at the next tick. Public for the bar's own
    // first frame and for the tests.
    void sample();

    // The interface the default route is on: the row whose destination is 0.0.0.0 and
    // which the kernel flags as up, with the lowest metric - which is the row the
    // kernel itself would pick. Empty when there is no such route.
    static std::string defaultInterface(const std::string &routeFile);
    // The interface's received and transmitted byte counters. False when the file has
    // no such interface, which is what a card that went away looks like.
    static bool counters(const std::string &devFile, const std::string &interface,
                         unsigned long long &received, unsigned long long &sent);
    // "0 B/s", "999 B/s", "1.4 KB/s", "14 KB/s", "1.4 MB/s". Steps of 1024, because
    // that is how the counters arrive and how every other Mori number treats a
    // kilobyte. Below ten the value keeps a decimal, which holds the width of a
    // column of rates better than rounding does.
    static std::string format(double bytesPerSecond);

private:
    std::string m_proc;
    base::Timer m_timer;
    Rate m_rate;
    std::string m_interface;
    unsigned long long m_received = 0;
    unsigned long long m_sent = 0;
    std::chrono::steady_clock::time_point m_at;
    bool m_measured = false;
};

} // namespace cutefish::shell

#endif // CUTEFISH_SHELL_MENUBAR_NETWORK_SPEED_H_
