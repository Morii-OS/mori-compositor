// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/controlcenter/session_services.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <optional>
#include <tuple>
#include <vector>

#include "base/dbus.h"
#include "base/logging.h"
#include "base/settings.h"
#include "base/thread_pool.h"
#include "base/timer.h"
#include "cutefish/audio/audio_model.h"
#include "cutefish/audio/backend.h"
#include "cutefish/bluez/devices_model.h"
#include "cutefish/bluez/manager.h"
#include "cutefish/networkmanager/client.h"
#include "cutefish/networkmanager/handler.h"
#include "cutefish/networkmanager/hotspot.h"
#include "cutefish/networkmanager/network_model.h"
#include "cutefish/networkmanager/variants.h"
#include "cutefish/powerprofiles/power_profiles.h"
#include "cutefish/upower/battery_status.h"
#include "core/preferences.h"
#include "shell/common/pending_calls.h"
#include "shell/notification/notification_settings.h"
#include "shell/shell.h"
#include "shell/menubar/menu_bar.h"
#include "shell/menubar/power_actions.h"
#include "shell/menubar/wireless_status.h"
#include "shell/screenshot/screen_capture.h"

namespace cutefish::shell {

namespace dbus = base::dbus;
namespace nm = networkmanager;

static const base::LogCategory cfControlCenter("cutefish.shell.controlcenter");

static const char kPrivacyService[] = "org.cutefish.Privacy";
static const char kPrivacyPath[] = "/org/cutefish/Privacy";
static const char kPrivacyInterface[] = "org.cutefish.Privacy";
// Read directly so that showing the switches starts no root process.
static const char kPrivacyState[] = "/var/lib/cutefish-privacy/";
// The screen's warm end, when a display can be warmed at all.
static const char kNightLightService[] = "org.cutefish.Services";
static const char kNightLightPath[] = "/org/cutefish/Services/NightLight";
static const char kNightLightInterface[] = "org.cutefish.Services.NightLight";
// What keeps the session awake, and the bus's own name list, which says
// whether there is anything to ask.
static const char kScreenSaverService[] = "org.freedesktop.ScreenSaver";
static const char kScreenSaverPath[] = "/ScreenSaver";
static const char kScreenSaverInterface[] = "org.freedesktop.ScreenSaver";
static const char kBusService[] = "org.freedesktop.DBus";
static const char kBusPath[] = "/org/freedesktop/DBus";
static const char kBusInterface[] = "org.freedesktop.DBus";

struct PendingJoin {
    std::string accessPoint;
    std::string device;
    dbus::VariantMap properties;
};

class SessionServices final : public ControlCenterServices
{
public:
    SessionServices(Shell *shell, MenuBar &menuBar, NotificationSettings *notifications,
                    ScreenCapture *capture)
        : m_shell(shell)
        , m_menuBar(menuBar)
        , m_notifications(notifications)
        , m_capture(capture)
        , m_client(nm::Client::instance())
        , m_wireless(std::make_unique<WirelessStatus>())
        , m_handler(&m_wireless->handler())
        , m_networks(std::make_unique<nm::NetworkModel>())
        , m_bluetooth(bluez::Manager::shared())
        , m_pairedDevices(std::make_unique<bluez::DevicesModel>(m_bluetooth))
        , m_audio(std::make_unique<audio::AudioModel>(audio::AudioObject::Sink, audio::Backend::shared()))
        , m_appearance(shell->bus(), "org.cutefish.Services", "/org/cutefish/Services/Appearance",
                       "org.cutefish.Services.Appearance")
        , m_privacy(dbus::Connection::system(), kPrivacyService, kPrivacyPath, kPrivacyInterface)
        , m_nightLight(shell->bus(), kNightLightService, kNightLightPath, kNightLightInterface)
        , m_screenSaver(shell->bus(), kScreenSaverService, kScreenSaverPath, kScreenSaverInterface)
        , m_bus(shell->bus(), kBusService, kBusPath, kBusInterface)
    {
        const auto notify = [this] { scheduleChanged(); };
        m_changedTimer.setSingleShot(true);
        m_changedTimer.setInterval(std::chrono::milliseconds(0));
        m_changedTimer.onTimeout = [this] { changed(); };

        if (m_client) {
            m_subscriptions.push_back(m_client->changed.connect([this] {
                joinScanned();
                scheduleChanged();
            }));
            m_subscriptions.push_back(m_client->readyChanged.connect(notify));
        }
        m_subscriptions.push_back(m_networks->changed.connect(notify));
        m_subscriptions.push_back(m_wireless->changed.connect([this] {
            settleWireless();
            scheduleChanged();
        }));
        m_subscriptions.push_back(m_handler->vpnFailed.connect(
                [this](const std::string &name, const std::string &message) { vpnFailed.emit(name, message); }));
        if (m_bluetooth) {
            m_subscriptions.push_back(m_bluetooth->changed.connect(notify));
            m_subscriptions.push_back(m_bluetooth->enabledChanged.connect(notify));
            m_subscriptions.push_back(m_bluetooth->adaptersChanged.connect(notify));
        }
        m_pairedDevices->setFilter(bluez::DevicesModel::PairedDevices);
        m_subscriptions.push_back(m_pairedDevices->rowsChanged.connect(notify));
        m_subscriptions.push_back(m_pairedDevices->dataChanged.connect(notify));
        m_subscriptions.push_back(m_audio->rowsChanged.connect(notify));
        m_subscriptions.push_back(m_audio->dataChanged.connect(notify));
        m_subscriptions.push_back(m_audio->defaultNodeChanged.connect(notify));
        if (m_notifications)
            m_subscriptions.push_back(m_notifications->doNotDisturbChanged.connect(notify));
        m_subscriptions.push_back(m_menuBar.mpris().currentChanged.connect(notify));
        m_subscriptions.push_back(m_menuBar.mpris().currentPlayerChanged.connect(notify));
        m_subscriptions.push_back(m_menuBar.brightness().valueChanged.connect(notify));
        m_subscriptions.push_back(m_menuBar.brightness().enabledChanged.connect(notify));
        m_subscriptions.push_back(m_menuBar.battery().changed.connect(notify));
        m_subscriptions.push_back(m_menuBar.powerProfiles().profilesChanged.connect(notify));
        m_subscriptions.push_back(m_menuBar.powerProfiles().activeProfileChanged.connect(notify));
        m_subscriptions.push_back(m_menuBar.powerActions().capabilitiesChanged.connect(notify));

        m_matches.push_back(m_privacy.onSignal("cameraEnabledChanged", [this](const dbus::Message &message) {
            // A signal from the service is proof it is there, whatever the state directory
            // said when the shell started.
            m_privacySwitches = true;
            bool enabled = true;
            if (message.read(enabled) && enabled != m_cameraEnabled) {
                m_cameraEnabled = enabled;
                scheduleChanged();
            }
        }));
        m_matches.push_back(m_privacy.onSignal("microphoneEnabledChanged", [this](const dbus::Message &message) {
            // A signal from the service is proof it is there, whatever the state directory
            // said when the shell started.
            m_privacySwitches = true;
            bool enabled = true;
            if (message.read(enabled) && enabled != m_microphoneEnabled) {
                m_microphoneEnabled = enabled;
                scheduleChanged();
            }
        }));
        m_privacyState = base::runInThread(
                [] {
                    std::error_code error;
                    const std::string directory = kPrivacyState;
                    // The directory belongs to the privacy service, which writes the switches
                    // into it. No directory means no service, which means no switch: the two
                    // tiles would only be pictures of ones.
                    const bool installed = std::filesystem::is_directory(directory, error);
                    return std::make_tuple(installed,
                                           !std::filesystem::exists(directory + "camera-off", error),
                                           !std::filesystem::exists(directory + "microphone-off", error));
                },
                [this](std::tuple<bool, bool, bool> state) {
                    m_privacySwitches = std::get<0>(state);
                    m_cameraEnabled = std::get<1>(state);
                    m_microphoneEnabled = std::get<2>(state);
                    scheduleChanged();
                });

        m_matches.push_back(m_nightLight.onSignal("enabledChanged", [this](const dbus::Message &message) {
            bool enabled = false;
            if (message.read(enabled) && enabled != m_nightShift) {
                m_nightShift = enabled;
                scheduleChanged();
            }
        }));
        m_matches.push_back(m_nightLight.onSignal("availableChanged", [this](const dbus::Message &message) {
            bool available = false;
            if (message.read(available) && available != m_nightShiftAvailable) {
                m_nightShiftAvailable = available;
                scheduleChanged();
            }
        }));
        askNightLight();
        askScreenSaver();

        if (m_capture) {
            m_subscriptions.push_back(m_capture->recordingChanged.connect([this] { scheduleChanged(); }));
        }
    }

    ~SessionServices() override
    {
        m_subscriptions.clear();
        m_matches.clear();
    }

    NetworkDevices networkDevices() const override
    {
        using Ethernet = NetworkDevices::Ethernet;
        NetworkDevices devices;
        if (!m_client || !m_client->ready())
            return devices;

        std::string wired;
        for (const auto &path : m_client->devices()) {
            const auto type = m_client->deviceType(path);
            if (type == nm::DeviceWifi)
                devices.wifi = true;
            if (type != nm::DeviceEthernet)
                continue;
            const auto carrier = m_client->property(path, "org.freedesktop.NetworkManager.Device.Wired", "Carrier");
            if (!nm::variants::toBool(carrier))
                continue;

            const auto state = m_client->deviceState(path);
            Ethernet status = Ethernet::Disconnected;
            if (state == nm::DeviceActivated)
                status = Ethernet::Connected;
            else if (state >= nm::DevicePrepare && state < nm::DeviceActivated)
                status = Ethernet::Connecting;
            else if (state == nm::DeviceDeactivating)
                status = Ethernet::Disconnecting;
            if (status > devices.ethernet) {
                devices.ethernet = status;
                wired = path;
            }
        }
        if (!wired.empty()) {
            const auto address = [&](const char *property, const std::string &interface) {
                using namespace nm::variants;
                const auto config = objectPath(m_client->property(wired, nm::deviceInterface, property));
                const auto addresses = toMapList(m_client->property(config, interface, "AddressData"));
                return addresses.empty() ? std::string() : toString(value(addresses.front(), "address"));
            };
            devices.ipv4 = address("Ip4Config", nm::ip4ConfigInterface);
            devices.ipv6 = address("Ip6Config", nm::ip6ConfigInterface);
        }
        return devices;
    }

    bool wirelessHardwareEnabled() const override { return m_wireless->network().wirelessHwEnabled; }

    bool wirelessEnabled() const override
    {
        return m_requestedWireless.value_or(m_wireless->network().wirelessEnabled);
    }

    bool hotspotActive() const override { return m_wireless->network().hotspotActive; }

    std::string hotspotName() const override
    {
        nm::HotspotConfiguration *configuration = nm::HotspotConfiguration::instance();
        return configuration ? configuration->name() : std::string();
    }

    std::string wirelessName() const override { return m_wireless->network().wirelessName; }
    std::string wirelessIcon() const override { return m_wireless->network().wirelessIcon; }
    bool wired() const override { return m_wireless->network().wired; }

    std::vector<WirelessNetwork> wirelessNetworks() const override
    {
        std::vector<WirelessNetwork> networks;
        for (const nm::NetworkItem &item : nm::listItems(m_networks->items(), nm::ConnectionType::Wireless)) {
            WirelessNetwork network;
            network.key = item.key;
            network.name = item.name;
            network.icon = item.icon;
            network.connectionPath = item.connectionPath;
            network.devicePath = item.devicePath;
            network.specificPath = item.specificPath;
            switch (item.connectionState) {
            case nm::ConnectionStatus::Activating:
                network.state = WirelessNetwork::State::Activating;
                break;
            case nm::ConnectionStatus::Activated:
                network.state = WirelessNetwork::State::Activated;
                break;
            case nm::ConnectionStatus::Deactivating:
                network.state = WirelessNetwork::State::Deactivating;
                break;
            default:
                network.state = WirelessNetwork::State::Deactivated;
                break;
            }
            switch (item.securityType) {
            case nm::SecurityType::None:
                network.security = WirelessNetwork::Security::None;
                break;
            case nm::SecurityType::Unknown:
                network.security = WirelessNetwork::Security::Unknown;
                break;
            case nm::SecurityType::StaticWep:
            case nm::SecurityType::WpaPsk:
            case nm::SecurityType::Wpa2Psk:
            case nm::SecurityType::Sae:
                network.security = WirelessNetwork::Security::Password;
                break;
            case nm::SecurityType::DynamicWep:
            case nm::SecurityType::Leap:
            case nm::SecurityType::WpaEap:
            case nm::SecurityType::Wpa2Eap:
            case nm::SecurityType::Wpa3SuiteB192:
                network.security = WirelessNetwork::Security::Enterprise;
                break;
            default:
                network.security = WirelessNetwork::Security::Other;
                break;
            }
            networks.push_back(std::move(network));
        }
        return networks;
    }

    // The switches show the requested state until NetworkManager reports it.
    void enableWireless(bool enable) override
    {
        m_requestedWireless = enable;
        ++m_wirelessRequests;
        scheduleChanged();
        m_handler->enableWireless(enable, [this](const dbus::Reply &reply) {
            --m_wirelessRequests;
            if (reply.isError())
                m_requestedWireless.reset();
            settleWireless();
            scheduleChanged();
        });
    }

    void requestScan() override { m_handler->requestScan(); }
    void stopHotspot() override { m_handler->stopHotspot(); }

    bool activateNetwork(const WirelessNetwork &network) override
    {
        if (network.state == WirelessNetwork::State::Activated) {
            m_handler->deactivateConnection(network.connectionPath, network.devicePath);
            return false;
        }
        if (!network.connectionPath.empty()) {
            m_handler->activateConnection(network.connectionPath, network.devicePath, network.specificPath);
            return false;
        }
        if (network.security == WirelessNetwork::Security::Enterprise) {
            whenScanned(network.specificPath);
            return true;
        }
        m_handler->addAndActivateConnection(network.devicePath, network.specificPath);
        return network.security == WirelessNetwork::Security::Password;
    }

    bool bluetoothAvailable() const override { return m_bluetooth && !m_bluetooth->adapters().empty(); }
    bool bluetoothEnabled() const override { return m_bluetooth && m_bluetooth->enabled(); }

    void setBluetoothEnabled(bool enabled) override
    {
        if (m_bluetooth)
            m_bluetooth->setEnabled(enabled);
    }

    std::vector<BluetoothDevice> bluetoothDevices() const override
    {
        std::vector<BluetoothDevice> devices;
        for (const auto &object : m_pairedDevices->devices()) {
            BluetoothDevice device;
            device.path = object->path();
            device.name = object->name();
            device.icon = object->icon();
            device.connected = object->connected();
            device.busy = object->busy();
            device.batteryPercentage = object->batteryPercentage();
            devices.push_back(std::move(device));
        }
        return devices;
    }

    void setBluetoothDeviceConnected(const std::string &path, bool connected) override
    {
        const std::shared_ptr<bluez::BluetoothObject> device = m_bluetooth ? m_bluetooth->object(path) : nullptr;
        if (!device || device->busy())
            return;
        if (connected)
            device->connectToDevice();
        else
            device->disconnectFromDevice();
    }

    void setDarkMode(bool dark) override { m_appearance.send("setDarkMode", dark); }

    bool doNotDisturb() const override { return m_notifications && m_notifications->doNotDisturb(); }

    void setDoNotDisturb(bool enabled) override
    {
        if (m_notifications)
            m_notifications->setDoNotDisturb(enabled);
    }

    bool cameraEnabled() const override { return m_cameraEnabled; }
    void setCameraEnabled(bool enabled) override { callPrivacy("setCameraEnabled", enabled); }
    bool microphoneEnabled() const override { return m_microphoneEnabled; }
    bool privacySwitchesAvailable() const override { return m_privacySwitches; }
    void setMicrophoneEnabled(bool enabled) override { callPrivacy("setMicrophoneEnabled", enabled); }

    bool nightShiftAvailable() const override { return m_nightShiftAvailable; }

    bool nightShiftEnabled() const override { return m_nightShift; }

    void setNightShiftEnabled(bool enabled) override
    {
        // The service's own signal is what says it moved; a control that
        // changed colour against a refusal would be a lie until the next
        // refresh.
        m_calls.track([&](std::function<void()> finished) {
            return m_nightLight.callAsync("setEnabled",
                                         [finished](const dbus::Reply &reply) {
                                             if (reply.isError())
                                                 CF_WARNING(cfControlCenter)
                                                         << "Night Shift could not be switched: "
                                                         << reply.error().message;
                                             finished();
                                         },
                                         enabled);
        });
    }

    bool canScreenshot() const override { return m_capture != nullptr; }

    void takeScreenshot() override
    {
        if (m_capture)
            m_capture->takeScreenshot(false);
    }

    bool canRecordScreen() const override { return m_capture != nullptr; }

    bool recording() const override { return m_capture && m_capture->isRecording(); }

    void startRecording() override
    {
        if (!m_capture || m_capture->isRecording())
            return;
        // The whole screen, in the capture mode the shell already knows how to
        // end: a recording started here is stopped the same way as one started
        // anywhere else.
        m_capture->startCaptureMode();
        m_capture->setMode(ScreenCapture::Video, ScreenCapture::Screen);
        m_capture->perform(false);
    }

    void stopRecording() override
    {
        if (m_capture)
            m_capture->stopRecording();
    }

    bool caffeineAvailable() const override { return m_screenSaverThere; }

    bool caffeineEnabled() const override { return m_caffeineCookie != 0; }

    void setCaffeineEnabled(bool enabled) override
    {
        if (enabled == (m_caffeineCookie != 0))
            return;
        if (enabled) {
            m_calls.track([&](std::function<void()> finished) {
                return m_screenSaver.callAsync(
                        "Inhibit",
                        [this, finished](const dbus::Reply &reply) {
                            const auto cookie = reply.value<uint32_t>();
                            if (cookie && *cookie != 0)
                                m_caffeineCookie = *cookie;
                            else
                                CF_WARNING(cfControlCenter) << "ScreenSaver would not hold the session awake";
                            scheduleChanged();
                            finished();
                        },
                        std::string("cutefish-shell"), std::string("Control Center caffeine"));
            });
            return;
        }
        const uint32_t cookie = m_caffeineCookie;
        m_caffeineCookie = 0;
        m_calls.track([&, cookie](std::function<void()> finished) {
            return m_screenSaver.callAsync(
                    "UnInhibit",
                    [finished](const dbus::Reply &reply) {
                        if (reply.isError())
                            CF_WARNING(cfControlCenter) << "The caffeine could not be washed off: "
                                                        << reply.error().message;
                        finished();
                    },
                    cookie);
        });
        scheduleChanged();
    }

    std::vector<DeviceUser> deviceUsers() const override
    {
        return deviceUsersSource ? deviceUsersSource() : std::vector<DeviceUser>();
    }

    MediaState media() const override
    {
        MediaState state;
        const MprisPlayer *player = m_menuBar.mpris().current();
        if (!player || player->playbackStatus() == MprisPlayer::PlaybackStatus::Stopped)
            return state;
        state.hasPlayer = true;
        state.playing = player->playbackStatus() == MprisPlayer::PlaybackStatus::Playing;
        state.title = player->title();
        state.identity = player->identity();
        state.artist = player->artist();
        state.artUrl = player->artUrl();
        state.canControl = player->canControl();
        state.canGoPrevious = player->canGoPrevious();
        state.canGoNext = player->canGoNext();
        state.canPlay = player->canPlay();
        state.canPause = player->canPause();
        return state;
    }

    void mediaPrevious() override
    {
        if (MprisPlayer *player = m_menuBar.mpris().current())
            player->previous();
    }

    void mediaPlay() override
    {
        if (MprisPlayer *player = m_menuBar.mpris().current())
            player->play();
    }

    void mediaPause() override
    {
        if (MprisPlayer *player = m_menuBar.mpris().current())
            player->pause();
    }

    void mediaNext() override
    {
        if (MprisPlayer *player = m_menuBar.mpris().current())
            player->next();
    }

    bool brightnessEnabled() const override { return m_menuBar.brightness().isEnabled(); }
    int brightness() const override { return m_menuBar.brightness().value(); }
    void setBrightness(int value) override { m_menuBar.brightness().setValue(value); }

    std::shared_ptr<audio::AudioObject> sink() const { return m_audio->defaultNode(); }
    bool hasSink() const override { return sink() != nullptr; }

    double volume() const override
    {
        const auto node = sink();
        return node ? node->volume() : 0;
    }

    bool muted() const override
    {
        const auto node = sink();
        return node && node->muted();
    }

    void setVolume(double volume) override
    {
        if (const auto node = sink())
            node->setVolume(volume);
    }

    void setMuted(bool muted) override
    {
        if (const auto node = sink())
            node->setMuted(muted);
    }

    std::vector<AudioOutput> outputs() const override
    {
        std::vector<AudioOutput> outputs;
        for (const auto &object : m_audio->objects())
            outputs.push_back({object->index(), object->displayName(), object->isDefault()});
        return outputs;
    }

    void setDefaultOutput(uint32_t id) override
    {
        for (const auto &object : m_audio->objects()) {
            if (object->index() == id)
                object->setDefault(true);
        }
    }

    int chargePercent() const override { return m_menuBar.battery().chargePercent(); }
    bool batteryAvailable() const override { return m_menuBar.battery().isAvailable(); }
    bool onBattery() const override { return m_menuBar.battery().onBattery(); }
    std::string batteryStatus() const override { return m_menuBar.battery().statusString(); }

    std::vector<std::string> powerProfiles() const override { return m_menuBar.powerProfiles().profiles(); }
    std::string powerProfile() const override { return m_menuBar.powerProfiles().activeProfile(); }

    void setPowerProfile(const std::string &profile) override
    {
        m_menuBar.powerProfiles().setActiveProfile(profile);
    }

    void openSettings(const std::vector<std::string> &arguments) override
    {
        m_shell->openSettings(arguments);
    }

    // Read as it stands on each ask, rather than remembered from startup: Settings can turn
    // this over at any moment and the next panel the person opens should answer to it. The
    // file is small, and a panel is opened a handful of times in a session.
    bool reduceMotion() const override
    {
        const base::Settings settings(preferencesFile("shell"));
        return settings.boolValue("Appearance/ReduceMotion", false);
    }

    // logind's answer for this session, and the session's own call. Both go through the
    // menu bar's PowerActions, which is where the desktop's power requests live.
    bool canLockScreen() const override { return m_menuBar.powerActions().canLockScreen(); }
    bool canSuspend() const override { return m_menuBar.powerActions().canSuspend(); }
    bool canRestart() const override { return m_menuBar.powerActions().canReboot(); }
    bool canShutdown() const override { return m_menuBar.powerActions().canPowerOff(); }
    void lockScreen() override { m_menuBar.powerActions().lockScreen(); }
    void suspend() override { m_menuBar.powerActions().suspend(); }
    void requestRestart() override { m_menuBar.powerActions().request(PowerActions::Reboot); }
    void requestShutdown() override { m_menuBar.powerActions().request(PowerActions::Shutdown); }

private:
    void scheduleChanged()
    {
        if (!m_changedTimer.isActive())
            m_changedTimer.start();
    }

    // Asked on the shell's own thread, without waiting for the answer: a shell
    // that starts before the service does must not wait for it, and must not ask
    // from a worker thread either - the bus belongs to the thread whose loop
    // dispatches it. The service's signals carry it from then on.
    void askNightLight()
    {
        readBool(m_nightLight, "available", [this](bool available) {
            m_nightShiftAvailable = available;
            scheduleChanged();
        });
        readBool(m_nightLight, "enabled", [this](bool enabled) {
            m_nightShift = enabled;
            scheduleChanged();
        });
    }

    // Whether there is a screen saver to ask at all. Without one the control
    // would switch nothing and say it had.
    void askScreenSaver()
    {
        m_screenSaverState = m_bus.callAsync(
                "NameHasOwner",
                [this](const dbus::Reply &reply) {
                    m_screenSaverThere = reply.value<bool>().value_or(false);
                    scheduleChanged();
                },
                std::string(kScreenSaverService));
    }

    // One boolean property, answered on this thread. A service that is not there
    // answers with an error, which reads as false: a control that cannot be
    // asked is a control that is off, not one that pretends otherwise.
    void readBool(const dbus::Proxy &proxy, const char *name, std::function<void(bool)> done)
    {
        m_probes.push_back(proxy.getPropertyAsync(name, [done = std::move(done)](const dbus::Reply &reply) {
            const auto value = reply.value<dbus::Variant>();
            done(value ? value->get<bool>().value_or(false) : false);
        }));
    }

    void callPrivacy(const char *method, bool enabled)
    {
        m_calls.track([&](std::function<void()> finished) {
            return m_privacy.callAsync(
                    method,
                    [method = std::string(method), finished](const dbus::Reply &reply) {
                        if (reply.isError())
                            CF_WARNING(cfControlCenter) << "Privacy " << method << " failed: "
                                                        << reply.error().message;
                        finished();
                    },
                    enabled);
        });
    }

    void whenScanned(const std::string &accessPoint)
    {
        if (!m_client)
            return;
        const std::string scanned = m_client->scannedAccessPoint(accessPoint);
        if (!scanned.empty()) {
            openSettings({"--join-wifi", scanned});
            return;
        }
        if (!m_client->remembers(accessPoint))
            return;
        PendingJoin join {accessPoint, m_client->accessPointDevice(accessPoint),
                          m_client->properties(accessPoint, nm::accessPointInterface)};
        m_handler->requestScan(m_client->property(join.device, nm::deviceInterface, "Interface").value<std::string>());
        m_pendingJoins.push_back(std::move(join));
    }

    void settleWireless()
    {
        if (m_wirelessRequests == 0 && m_requestedWireless == m_wireless->network().wirelessEnabled)
            m_requestedWireless.reset();
    }

    void joinScanned()
    {
        for (auto it = m_pendingJoins.begin(); it != m_pendingJoins.end();) {
            const std::string scanned = m_client->listedAccessPoint(it->device, it->properties);
            if (scanned.empty() && m_client->remembers(it->accessPoint)) {
                ++it;
                continue;
            }
            if (!scanned.empty())
                openSettings({"--join-wifi", scanned});
            it = m_pendingJoins.erase(it);
        }
    }

    Shell *m_shell;
    MenuBar &m_menuBar;
    NotificationSettings *m_notifications;
    nm::Client *m_client;
    std::unique_ptr<WirelessStatus> m_wireless;
    nm::Handler *m_handler;
    std::unique_ptr<nm::NetworkModel> m_networks;
    std::shared_ptr<bluez::Manager> m_bluetooth;
    std::unique_ptr<bluez::DevicesModel> m_pairedDevices;
    std::unique_ptr<audio::AudioModel> m_audio;
    dbus::Proxy m_appearance;
    dbus::Proxy m_privacy;
    dbus::Proxy m_nightLight;
    dbus::Proxy m_screenSaver;
    dbus::Proxy m_bus;
    PendingCalls m_calls;
    base::Job m_privacyState;
    // The two properties the panel asks for at startup, and whether there is a
    // screen saver at all. Held so a reply that arrives as the shell is going
    // away has nothing left to answer.
    std::vector<dbus::PendingCall> m_probes;
    dbus::PendingCall m_screenSaverState;
    ScreenCapture *m_capture = nullptr;
    bool m_nightShift = false;
    bool m_nightShiftAvailable = false;
    // The inhibitor's cookie, which is what the session holds while the caffeine
    // is up; zero, nothing is held.
    uint32_t m_caffeineCookie = 0;
    bool m_screenSaverThere = false;
    bool m_privacySwitches = false;
    bool m_cameraEnabled = true;
    bool m_microphoneEnabled = true;
    std::vector<PendingJoin> m_pendingJoins;
    std::optional<bool> m_requestedWireless;
    int m_wirelessRequests = 0;
    base::Timer m_changedTimer;
    std::vector<base::Subscription> m_subscriptions;
    std::vector<dbus::Match> m_matches;
};

std::unique_ptr<ControlCenterServices> createSessionServices(Shell *shell, MenuBar &menuBar,
                                                             NotificationSettings *notifications,
                                                             ScreenCapture *capture)
{
    return std::make_unique<SessionServices>(shell, menuBar, notifications, capture);
}

} // namespace cutefish::shell
