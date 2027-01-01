// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#pragma once

#include "shell/controlcenter/control_center_services.h"

namespace cutefish::test {

class FakeServices final : public shell::ControlCenterServices
{
public:
    shell::NetworkDevices networkDevices() const override
    {
        return {wifiAdapter, ethernet, ipv4, ipv6};
    }

    bool wirelessHardwareEnabled() const override { return hardware; }
    bool wirelessEnabled() const override { return wireless; }
    bool hotspotActive() const override { return hotspot; }
    std::string hotspotName() const override { return "Laptop"; }
    std::string wirelessName() const override { return wireless ? "Office 5G" : ""; }
    std::string wirelessIcon() const override { return "network-wireless-connected-100"; }
    bool wired() const override { return false; }
    std::vector<shell::WirelessNetwork> wirelessNetworks() const override { return wireless ? networks : decltype(networks)(); }
    void enableWireless(bool enable) override { wireless = enable; changed(); }
    void requestScan() override { ++scans; }
    void stopHotspot() override { hotspot = false; changed(); }
    bool activateNetwork(const shell::WirelessNetwork &network) override
    {
        activated.push_back(network.name);
        return network.security == shell::WirelessNetwork::Security::Password && network.connectionPath.empty();
    }
    bool bluetoothAvailable() const override { return bluetoothAdapter; }
    bool bluetoothEnabled() const override { return bluetooth; }
    void setBluetoothEnabled(bool enabled) override
    {
        // BlueZ reports other changes before the adapter's power.
        if (!slowBluetooth)
            bluetooth = enabled;
        changed();
    }
    std::vector<shell::BluetoothDevice> bluetoothDevices() const override { return devices; }
    void setBluetoothDeviceConnected(const std::string &path, bool connected) override
    {
        connections.emplace_back(path, connected);
    }
    void setDarkMode(bool dark) override { darkRequested = dark ? 1 : 0; }
    bool doNotDisturb() const override { return dnd; }
    void setDoNotDisturb(bool enabled) override { dnd = enabled; changed(); }
    bool cameraEnabled() const override { return camera; }
    void setCameraEnabled(bool enabled) override { camera = enabled; changed(); }
    bool microphoneEnabled() const override { return microphone; }
    void setMicrophoneEnabled(bool enabled) override { microphone = enabled; changed(); }
    bool privacySwitchesAvailable() const override { return privacySwitches; }
    std::vector<shell::DeviceUser> deviceUsers() const override { return users; }
    bool nightShiftAvailable() const override { return nightLight; }
    bool nightShiftEnabled() const override { return nightShift; }
    void setNightShiftEnabled(bool enabled) override
    {
        nightShiftRequested = enabled;
        if (nightShiftFollows)
            nightShift = enabled;
        ++nightShiftCalls;
        changed();
    }
    bool canScreenshot() const override { return screenshots; }
    void takeScreenshot() override { ++screenshotsTaken; }
    bool canRecordScreen() const override { return records; }
    bool recording() const override { return recording_; }
    void startRecording() override
    {
        recording_ = true;
        ++recordStarts;
        changed();
    }
    void stopRecording() override
    {
        recording_ = false;
        ++recordStops;
        changed();
    }
    bool caffeineAvailable() const override { return screenSaver; }
    bool caffeineEnabled() const override { return caffeine; }
    void setCaffeineEnabled(bool enabled) override
    {
        caffeine = enabled;
        ++caffeineCalls;
        changed();
    }
    shell::MediaState media() const override { return mediaState; }
    void mediaPrevious() override { media_.push_back("previous"); }
    void mediaPlay() override { media_.push_back("play"); }
    void mediaPause() override { media_.push_back("pause"); }
    void mediaNext() override { media_.push_back("next"); }
    bool brightnessEnabled() const override { return adjustable; }
    int brightness() const override { return brightnessValue; }
    void setBrightness(int value) override { brightnessValue = value; ++brightnessWrites; }
    bool hasSink() const override { return sink; }
    double volume() const override { return volumeValue; }
    bool muted() const override { return mutedValue; }
    void setVolume(double volume) override { volumeValue = volume; }
    void setMuted(bool muted) override { mutedValue = muted; }
    std::vector<shell::AudioOutput> outputs() const override { return outputList; }
    void setDefaultOutput(uint32_t id) override { defaultRequested = int(id); }
    bool batteryAvailable() const override { return battery; }
    int chargePercent() const override { return charge; }
    bool onBattery() const override { return false; }
    std::string batteryStatus() const override { return "Charging paused at 80%"; }
    std::vector<std::string> powerProfiles() const override { return profiles; }
    std::string powerProfile() const override { return profile; }
    void setPowerProfile(const std::string &value) override { profile = value; changed(); }
    bool canLockScreen() const override { return allowLock; }
    bool canSuspend() const override { return allowSuspend; }
    bool canRestart() const override { return allowRestart; }
    bool canShutdown() const override { return allowShutdown; }
    void lockScreen() override { session.push_back("lock"); }
    void suspend() override { session.push_back("suspend"); }
    void requestRestart() override { session.push_back("restart"); }
    void requestShutdown() override { session.push_back("shutdown"); }
    void openSettings(const std::vector<std::string> &arguments) override { settings.push_back(arguments); }

    // The panel's motion: on, the panel is flown in and pages are slid; off, both
    // are put where they belong.
    bool reduceMotion() const override { return reduced; }

    bool reduced = false;
    bool hardware = true;
    bool wifiAdapter = true;
    bool bluetoothAdapter = true;
    shell::NetworkDevices::Ethernet ethernet = shell::NetworkDevices::Ethernet::NoCarrier;
    std::string ipv4;
    std::string ipv6;
    bool wireless = true;
    bool hotspot = false;
    bool bluetooth = true;
    bool slowBluetooth = false;
    bool dnd = false;
    bool privacySwitches = true;
    bool battery = false;
    int charge = 80;
    bool allowLock = true;
    bool allowSuspend = true;
    bool allowRestart = true;
    bool allowShutdown = true;
    bool camera = false;
    bool microphone = false;
    // The four controls the reference adds: the screen's warm end, the two
    // captures, and the caffeine.
    bool nightLight = true;
    bool nightShift = false;
    // Off by default, so a test that asks for the switch sees whether the panel
    // waits for the service rather than assuming it.
    bool nightShiftFollows = false;
    bool nightShiftRequested = false;
    int nightShiftCalls = 0;
    bool screenshots = true;
    int screenshotsTaken = 0;
    bool records = true;
    bool recording_ = false;
    int recordStarts = 0;
    int recordStops = 0;
    bool screenSaver = true;
    bool caffeine = false;
    int caffeineCalls = 0;
    int darkRequested = -1;
    int scans = 0;
    int brightnessValue = 63;
    int brightnessWrites = 0;
    bool adjustable = true;
    bool sink = true;
    double volumeValue = 0.36;
    bool mutedValue = false;
    int defaultRequested = -1;
    std::string profile = "balanced";
    std::vector<std::string> profiles {"power-saver", "balanced"};
    std::vector<shell::WirelessNetwork> networks;
    std::vector<std::string> activated;
    std::vector<shell::BluetoothDevice> devices;
    std::vector<std::pair<std::string, bool>> connections;
    std::vector<shell::DeviceUser> users;
    shell::MediaState mediaState;
    std::vector<std::string> media_;
    std::vector<shell::AudioOutput> outputList {{1, "Speakers", true}, {2, "HDMI", false}};
    std::vector<std::vector<std::string>> settings;
    std::vector<std::string> session;
};

} // namespace cutefish::test
