// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_SHELL_CONTROLCENTER_CARDS_H_
#define CUTEFISH_SHELL_CONTROLCENTER_CARDS_H_

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace cutefish::shell::cards {

// One row per card the Control Center can hold. A card is a module the user may
// keep out of the panel: the system still has to be able to answer for it - a
// Night Shift over displays that cannot be warmed is nowhere whatever the user
// asks for - but a machine with a battery, a camera and a speaker does not have
// to show all three.
//
// `name` is what the shell's D-Bus method is called with and what Settings lists;
// `key` is shell.conf, which the Control Center owns the way the menu bar owns its
// own keys there. Both are stable: a user who hid the camera in 1.4 keeps it hid.
enum Id : size_t {
    Wireless,
    Ethernet,
    Bluetooth,
    Media,
    DarkMode,
    DoNotDisturb,
    Camera,
    Microphone,
    Battery,
    NightShift,
    Screenshot,
    Record,
    Caffeine,
    Brightness,
    Sound,
    Power,
    DeviceUsers,
    kCount,
};

struct Info {
    const char *name;
    const char *key;
};

inline constexpr std::array<Info, size_t(kCount)> kInfo = {{
        {"wifi", "ControlCenter/ShowWiFi"},
        {"ethernet", "ControlCenter/ShowEthernet"},
        {"bluetooth", "ControlCenter/ShowBluetooth"},
        {"media", "ControlCenter/ShowMedia"},
        {"dark-mode", "ControlCenter/ShowDarkMode"},
        {"do-not-disturb", "ControlCenter/ShowDoNotDisturb"},
        {"camera", "ControlCenter/ShowCamera"},
        {"microphone", "ControlCenter/ShowMicrophone"},
        {"battery", "ControlCenter/ShowBattery"},
        {"night-shift", "ControlCenter/ShowNightShift"},
        {"screenshot", "ControlCenter/ShowScreenshot"},
        {"record", "ControlCenter/ShowRecord"},
        {"caffeine", "ControlCenter/ShowCaffeine"},
        {"brightness", "ControlCenter/ShowBrightness"},
        {"sound", "ControlCenter/ShowSound"},
        {"power", "ControlCenter/ShowPower"},
        {"device-users", "ControlCenter/ShowDeviceUsers"},
}};

static_assert(kInfo.size() == size_t(kCount), "one row per card");

// What a Control Center looks like before anyone has said otherwise: everything
// the system can answer for.
inline std::array<bool, size_t(kCount)> allShown()
{
    std::array<bool, size_t(kCount)> shown {};
    for (bool &value : shown)
        value = true;
    return shown;
}

inline const Info &info(Id id)
{
    return kInfo[size_t(id)];
}

inline std::optional<Id> fromName(std::string_view name)
{
    for (size_t i = 0; i < kInfo.size(); ++i) {
        if (name == kInfo[i].name)
            return Id(i);
    }
    return std::nullopt;
}

} // namespace cutefish::shell::cards

#endif // CUTEFISH_SHELL_CONTROLCENTER_CARDS_H_
