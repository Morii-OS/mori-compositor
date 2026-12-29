// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/menubar/network_speed.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>
#include <utility>

namespace cutefish::shell {

namespace {

std::string readWholeFile(const std::string &path)
{
    std::ifstream file(path);
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

// The columns /proc/net/route is written in, as far as this cares: interface,
// destination, gateway, flags. The flags are a hex mask of the kernel's RTF_* values,
// of which only RTF_UP (0x0001) decides whether a route is live.
constexpr unsigned long kRtfUp = 0x0001;

} // namespace

NetworkSpeed::NetworkSpeed(std::string procDirectory)
    : m_proc(std::move(procDirectory))
{
    m_timer.setInterval(kInterval);
    m_timer.setSingleShot(false);
    m_timer.onTimeout = [this] { sample(); };
}

void NetworkSpeed::start()
{
    if (m_timer.isActive())
        return;
    // Measured from the moment the bar asks, so switching the indicator on shows a
    // number a second later rather than two.
    m_measured = false;
    sample();
    m_timer.start();
}

void NetworkSpeed::stop()
{
    m_timer.stop();
}

void NetworkSpeed::sample()
{
    const std::string interface = defaultInterface(readWholeFile(m_proc + "/net/route"));
    unsigned long long received = 0;
    unsigned long long sent = 0;
    bool counted = false;
    if (!interface.empty())
        counted = counters(readWholeFile(m_proc + "/net/dev"), interface, received, sent);

    const auto now = std::chrono::steady_clock::now();
    Rate rate;
    if (counted && m_measured && interface == m_interface) {
        const double seconds = std::chrono::duration<double>(now - m_at).count();
        if (seconds > 0) {
            // A counter that went backwards is a card recreated under the same name or
            // a 64-bit counter that wrapped at reboot. Neither has a rate in it.
            rate.down = received >= m_received ? double(received - m_received) / seconds : 0;
            rate.up = sent >= m_sent ? double(sent - m_sent) / seconds : 0;
            rate.known = true;
        }
    }
    m_interface = counted ? interface : std::string();
    m_received = received;
    m_sent = sent;
    m_at = now;
    m_measured = counted;

    if (rate == m_rate)
        return;
    m_rate = rate;
    changed();
}

std::string NetworkSpeed::defaultInterface(const std::string &routeFile)
{
    std::istringstream stream(routeFile);
    std::string line, best;
    int bestMetric = 0;
    bool found = false;
    while (std::getline(stream, line)) {
        std::istringstream row(line);
        std::string iface, destination, gateway, flags;
        if (!(row >> iface >> destination >> gateway >> flags))
            continue;
        // The header row names the columns instead of filling them.
        if (iface == "Iface" || destination != "00000000")
            continue;
        unsigned long mask = 0;
        try {
            mask = std::stoul(flags, nullptr, 16);
        } catch (const std::exception &) {
            continue;
        }
        if (!(mask & kRtfUp))
            continue;
        // The columns between the flags and the metric: RefCnt, Use.
        int metric = 0;
        std::string column;
        if (row >> column && row >> column && row >> column) {
            try {
                metric = std::stoi(column);
            } catch (const std::exception &) {
                metric = 0;
            }
        }
        if (!found || metric < bestMetric) {
            found = true;
            bestMetric = metric;
            best = iface;
        }
    }
    return best;
}

bool NetworkSpeed::counters(const std::string &devFile, const std::string &interface,
                            unsigned long long &received, unsigned long long &sent)
{
    std::istringstream stream(devFile);
    std::string line;
    while (std::getline(stream, line)) {
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos)
            continue;
        // Names are padded to a fixed width, so the interface is the word before the
        // colon rather than the line's first characters.
        std::string name = line.substr(0, colon);
        const std::size_t first = name.find_first_not_of(" \t");
        const std::size_t last = name.find_last_not_of(" \t");
        if (first == std::string::npos || last == std::string::npos)
            continue;
        name = name.substr(first, last - first + 1);
        if (name != interface)
            continue;
        std::istringstream values(line.substr(colon + 1));
        unsigned long long packets = 0, errors = 0, dropped = 0, fifo = 0, frame = 0, compressed = 0, multicast = 0;
        if (!(values >> received >> packets >> errors >> dropped >> fifo >> frame >> compressed >> multicast >> sent))
            return false;
        return true;
    }
    return false;
}

std::string NetworkSpeed::format(double bytesPerSecond)
{
    static constexpr const char *const units[] = {"B/s", "KB/s", "MB/s", "GB/s"};
    double value = std::max(0.0, bytesPerSecond);
    std::size_t unit = 0;
    while (value >= 1024 && unit + 1 < std::size(units)) {
        value /= 1024;
        ++unit;
    }
    char text[32];
    if (unit > 0 && value < 10)
        std::snprintf(text, sizeof(text), "%.1f %s", value, units[unit]);
    else
        std::snprintf(text, sizeof(text), "%.0f %s", value, units[unit]);
    return text;
}

} // namespace cutefish::shell
