// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/controlcenter/control_center_view.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

#include "base/i18n.h"
#include "shell/controlcenter/control_center_reveal.h"
#include "shell/controlcenter/control_center_services.h"
#include "shell/controlcenter/level_slider.h"
#include "shell/controlcenter/panel_style.h"
#include "shell/controlcenter/status_panel.h"
#include "shell/controlcenter/tiles.h"
#include "shell/shell_style.h"
#include "ui/animation.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "ui/window.h"

using cutefish::i18n::format;
using cutefish::i18n::tr;

namespace cutefish::shell {

ControlCenterView::ControlCenterView(ControlCenterServices &services)
    : m_services(services)
    , m_separate(panel::separateModules())
{
    m_users = addChild<DeviceUsersTile>();

    m_wireless = addChild<CardItem>();
    // The look's own artwork where its pack brings some; the icon theme's
    // glyph else.
    if (panel::hasPackArtwork("network-wireless"))
        m_wireless->setArtwork("network-wireless");
    else
        m_wireless->setGlyph("network-wireless-connected-100");
    m_wireless->setTitle(tr("Wi-Fi"));
    m_wireless->onClicked = [this] { m_services.enableWireless(!m_wireless->isChecked()); };
    m_wireless->setHasDetail(true);
    m_wireless->onDetail = [this] {
        m_detailSource = m_wireless;
        if (onWirelessDetail)
            onWirelessDetail();
    };

    m_ethernet = addChild<CardItem>();
    m_ethernet->setArtwork("network-wired-symbolic");
    m_ethernet->setTitle(tr("Ethernet"));
    m_ethernet->setHasDetail(true);
    m_ethernet->onClicked = m_ethernet->onDetail = [this] {
        m_detailSource = m_ethernet;
        if (onEthernetDetail)
            onEthernetDetail();
    };

    m_bluetooth = addChild<CardItem>();
    m_bluetooth->setArtwork("bluetooth-symbolic");
    m_bluetooth->setTitle(tr("Bluetooth"));
    m_bluetooth->onClicked = [this] { m_services.setBluetoothEnabled(!m_services.bluetoothEnabled()); };
    m_bluetooth->setHasDetail(true);
    m_bluetooth->onDetail = [this] {
        m_detailSource = m_bluetooth;
        if (onBluetoothDetail)
            onBluetoothDetail();
    };

    m_darkMode = addChild<CardItem>();
    m_darkMode->setArtwork("dark-mode");
    m_darkMode->setTitle(tr("Dark Mode"));
    m_darkMode->onClicked = [this] { m_services.setDarkMode(!ui::Theme::current().darkMode); };

    m_doNotDisturb = addChild<CardItem>();
    m_doNotDisturb->setArtwork("do-not-disturb");
    m_doNotDisturb->setTitle(tr("Do Not Disturb"));
    m_doNotDisturb->onClicked = [this] { m_services.setDoNotDisturb(!m_services.doNotDisturb()); };

    m_camera = addChild<CardItem>();
    m_camera->setArtwork("camera");
    m_camera->setTitle(tr("Camera"));
    m_camera->onClicked = [this] { m_services.setCameraEnabled(!m_camera->isChecked()); };

    m_microphone = addChild<CardItem>();
    m_microphone->setArtwork("microphone");
    m_microphone->setTitle(tr("Microphone"));
    m_microphone->onClicked = [this] { m_services.setMicrophoneEnabled(!m_microphone->isChecked()); };

    // What the battery has and what the session is allowed to ask for, rather than a switch
    // drawn over a service that is not there.
    m_battery = addChild<CardItem>();
    m_battery->setArtwork("battery");
    m_battery->setTitle(tr("Battery"));
    m_battery->setHasDetail(true);
    m_battery->onClicked = [this] { cyclePowerProfile(); };
    m_battery->onDetail = [this] {
        m_detailSource = m_battery;
        if (onBatteryDetail)
            onBatteryDetail();
    };

    m_nightShift = addChild<CardItem>();
    m_nightShift->setArtwork("night-shift");
    m_nightShift->setTitle(tr("Night Shift"));
    // The state comes back from the service, which is what decides when the
    // displays are warm; the panel only asks for it to change.
    m_nightShift->onClicked = [this] {
        m_services.setNightShiftEnabled(!m_services.nightShiftEnabled());
    };

    m_screenshot = addChild<CardItem>();
    m_screenshot->setArtwork("screenshot");
    m_screenshot->setTitle(tr("Screenshot"));
    m_screenshot->onClicked = [this] { m_services.takeScreenshot(); };

    m_record = addChild<CardItem>();
    m_record->setArtwork("record-screen");
    m_record->setTitle(tr("Record Screen"));
    // One control for a recording, so the way back is where the way in was.
    m_record->onClicked = [this] {
        if (m_services.recording())
            m_services.stopRecording();
        else
            m_services.startRecording();
    };

    m_caffeine = addChild<CardItem>();
    m_caffeine->setArtwork("caffeine");
    m_caffeine->setTitle(tr("Caffeine"));
    m_caffeine->onClicked = [this] { m_services.setCaffeineEnabled(!m_services.caffeineEnabled()); };

    // The output the sound goes to, hanging off the end of the volume. Picking
    // one is the sound page's business, which is where this goes.
    m_output = addChild<IconButton>();
    m_output->setFile(panel::artwork("audio-output", true));
    m_output->onClicked = [this] {
        m_detailSource = m_sound;
        if (onSoundDetail)
            onSoundDetail();
    };

    m_session = addChild<SessionTile>();
    m_session->onAction = [this](SessionTile::Action action) {
        switch (action) {
        case SessionTile::Lock:
            m_services.lockScreen();
            break;
        case SessionTile::Suspend:
            m_services.suspend();
            break;
        case SessionTile::Restart:
            m_services.requestRestart();
            break;
        case SessionTile::Shutdown:
            m_services.requestShutdown();
            break;
        default:
            break;
        }
    };

    m_media = addChild<MediaTile>();
    m_media->onPrevious = [this] { m_services.mediaPrevious(); };
    m_media->onPlay = [this] { m_services.mediaPlay(); };
    m_media->onPause = [this] { m_services.mediaPause(); };
    m_media->onNext = [this] { m_services.mediaNext(); };

    // TRANSLATORS: the title of the screen brightness slider.
    m_brightness = addChild<TileSlider>(tr("Display"));
    m_brightness->slider()->setRange(1, 100, 1);
    m_brightness->slider()->setIcon(panel::artwork("brightness", false));
    m_brightness->setIcons(panel::artwork("brightness", true), panel::artwork("brightness", true));
    m_brightness->slider()->onMoved = [this](double value) {
        m_services.setBrightness(int(std::lround(value)));
    };

    m_sound = addChild<TileSlider>(tr("Sound"));
    m_sound->setIcons(panel::artwork("audio-volume-low-symbolic", true),
                      panel::artwork("audio-volume-high-symbolic", true));
    m_sound->setHasDetail(true);
    m_sound->onDetail = [this] {
        m_detailSource = m_sound;
        if (onSoundDetail)
            onSoundDetail();
    };
    m_sound->slider()->setRange(0, 1, 0.01);
    m_sound->slider()->onMoved = [this](double value) {
        if (!m_services.hasSink())
            return;
        m_services.setVolume(value);
        m_services.setMuted(value == 0);
    };

    if (m_separate) {
        for (CardItem *pill : {m_wireless, m_bluetooth})
            pill->setShape(CardItem::Shape::Pill);
        for (CardItem *circle : allCircles())
            circle->setShape(CardItem::Shape::Circle);
        m_media->setSquare(true);
        m_brightness->setModule(true);
        m_sound->setModule(true);
        m_users->setCapsule(true);
        m_session->setModule(true);
    } else {
        // One body of glass, which the controls sit on rather than in.
        panel::setSharedBodyRoot(this, true);
    }

    refresh();
}

ControlCenterView::~ControlCenterView()
{
    panel::setSharedBodyRoot(this, false);
}

void ControlCenterView::retranslate()
{
    m_ethernet->setTitle(tr("Ethernet"));
    m_wireless->setTitle(tr("Wi-Fi"));
    m_bluetooth->setTitle(tr("Bluetooth"));
    m_darkMode->setTitle(tr("Dark Mode"));
    m_doNotDisturb->setTitle(tr("Do Not Disturb"));
    m_camera->setTitle(tr("Camera"));
    m_microphone->setTitle(tr("Microphone"));
    m_battery->setTitle(m_services.batteryAvailable() ? tr("Battery") : tr("Power"));
    m_nightShift->setTitle(tr("Night Shift"));
    m_screenshot->setTitle(tr("Screenshot"));
    m_record->setTitle(tr("Record Screen"));
    m_caffeine->setTitle(tr("Caffeine"));
    // TRANSLATORS: the title of the screen brightness slider.
    m_brightness->setTitle(tr("Display"));
    m_sound->setTitle(tr("Sound"));
    m_users->retranslate();
    m_session->retranslate();
    refresh();
}

// A card that goes or comes is a module that goes or comes, which is what refresh()
// works the panel out from: the height the window needs follows through onHeightChanged,
// and the glass with it.
void ControlCenterView::setCardsShown(const std::array<bool, size_t(cards::kCount)> &shown)
{
    if (shown == m_cards)
        return;
    m_cards = shown;
    refresh();
}

bool ControlCenterView::allCardsHidden() const
{
    for (bool kept : m_cards) {
        if (kept)
            return false;
    }
    return true;
}

// The next profile the machine answers for, or an empty string for one profile or none.
std::string ControlCenterView::nextPowerProfile() const
{
    const std::vector<std::string> profiles = m_services.powerProfiles();
    if (profiles.size() < 2)
        return {};
    const std::string current = m_services.powerProfile();
    const auto it = std::find(profiles.begin(), profiles.end(), current);
    // A profile the machine no longer offers starts the round again.
    return it == profiles.end() ? profiles.front() : *(it + 1 == profiles.end() ? profiles.begin() : it + 1);
}

void ControlCenterView::cyclePowerProfile()
{
    const std::string next = nextPowerProfile();
    if (!next.empty())
        m_services.setPowerProfile(next);
}

void ControlCenterView::refresh()
{
    const double before = layoutHeight();

    m_users->setUsers(m_services.deviceUsers());
    m_users->setVisible(!m_users->users().empty() && m_cards[size_t(cards::DeviceUsers)]);

    updateConnections();
    m_wireless->setChecked(m_services.wirelessHardwareEnabled() && m_services.wirelessEnabled());
    const std::string network = m_services.wirelessName();
    m_wireless->setStatus(!m_wireless->isChecked() ? tr("Off") : !network.empty() ? network : tr("On"));

    m_bluetooth->setChecked(m_services.bluetoothEnabled());
    m_bluetooth->setStatus(m_bluetooth->isChecked() ? tr("On") : tr("Off"));

    m_darkMode->setVisible(m_cards[size_t(cards::DarkMode)]);
    m_darkMode->setChecked(ui::Theme::current().darkMode);
    m_darkMode->setStatus(m_darkMode->isChecked() ? tr("On") : tr("Off"));
    m_doNotDisturb->setVisible(m_cards[size_t(cards::DoNotDisturb)]);
    m_doNotDisturb->setChecked(m_services.doNotDisturb());
    m_doNotDisturb->setStatus(m_doNotDisturb->isChecked() ? tr("On") : tr("Off"));
    // A privacy switch the system has no service for is left out rather than drawn dead:
    // clicking it would change nothing and say the camera was off.
    const bool privacy = m_services.privacySwitchesAvailable();
    m_camera->setVisible(privacy && m_cards[size_t(cards::Camera)]);
    m_microphone->setVisible(privacy && m_cards[size_t(cards::Microphone)]);
    m_camera->setChecked(m_services.cameraEnabled());
    m_camera->setStatus(m_camera->isChecked() ? tr("On") : tr("Off"));
    m_microphone->setChecked(m_services.microphoneEnabled());
    m_microphone->setStatus(m_microphone->isChecked() ? tr("On") : tr("Off"));

    const bool battery = m_services.batteryAvailable();
    m_battery->setVisible((battery || !m_services.powerProfiles().empty()) && m_cards[size_t(cards::Battery)]);
    m_battery->setTitle(battery ? tr("Battery") : tr("Power"));
    std::string status = battery ? std::to_string(m_services.chargePercent()) + "%" : std::string();
    const std::string profile = powerProfileName(m_services.powerProfile());
    if (!profile.empty())
        status = status.empty() ? profile : format(tr("{charge} · {profile}"), {{"charge", status}, {"profile", profile}});
    m_battery->setStatus(status);

    // The controls the system can answer for, and no others: a Night Shift
    // switch over displays that cannot be warmed, or a screenshot the shell
    // cannot take, is a picture of a control.
    const bool nightShift = m_services.nightShiftAvailable();
    m_nightShift->setVisible(nightShift && m_cards[size_t(cards::NightShift)]);
    m_nightShift->setChecked(m_services.nightShiftEnabled());
    m_nightShift->setStatus(m_nightShift->isChecked() ? tr("On") : tr("Off"));
    m_screenshot->setVisible(m_services.canScreenshot() && m_cards[size_t(cards::Screenshot)]);
    m_screenshot->setStatus(std::string());
    const bool canRecord = m_services.canRecordScreen();
    m_record->setVisible(canRecord && m_cards[size_t(cards::Record)]);
    m_record->setChecked(m_services.recording());
    m_record->setStatus(m_record->isChecked() ? tr("Recording") : tr("Off"));
    const bool caffeine = m_services.caffeineAvailable();
    m_caffeine->setVisible(caffeine && m_cards[size_t(cards::Caffeine)]);
    m_caffeine->setChecked(m_services.caffeineEnabled());
    m_caffeine->setStatus(m_caffeine->isChecked() ? tr("On") : tr("Off"));

    // logind's answer for this session, button by button.
    m_session->setCapability(SessionTile::Lock, m_services.canLockScreen());
    m_session->setCapability(SessionTile::Suspend, m_services.canSuspend());
    m_session->setCapability(SessionTile::Restart, m_services.canRestart());
    m_session->setCapability(SessionTile::Shutdown, m_services.canShutdown());
    m_session->setVisible(m_cards[size_t(cards::Power)] && !m_session->shownActions().empty());

    m_media->setVisible(m_cards[size_t(cards::Media)]);
    m_media->setState(m_services.media());

    m_brightness->setVisible(m_services.brightnessEnabled() && m_cards[size_t(cards::Brightness)]);
    m_brightness->slider()->setValue(m_services.brightness());

    const bool sink = m_services.hasSink();
    const bool sound = sink && m_cards[size_t(cards::Sound)];
    m_sound->setVisible(sound);
    m_sound->slider()->setValue(sink ? m_services.volume() : 0);
    m_sound->slider()->setIcon(panel::artwork(volumeIconName(sink, m_services.volume()), false));
    // The output button belongs to the sound, so it goes when the sound does.
    m_output->setVisible(sound);
    m_output->setFile(panel::artwork("audio-output", panel::dark(this)));
    m_output->setTint(panel::ink(this));

    requestLayout();
    if (layoutHeight() != before && onHeightChanged)
        onHeightChanged();
}

void ControlCenterView::updateConnections()
{
    // What the machine answers for and what the user kept. The squeeze that
    // leaves ethernet out of a body already holding Wi-Fi and Bluetooth is
    // about the controls it has to find room for, so it is worked out from what
    // will be drawn rather than from what the machine could offer.
    const bool bluetooth = m_services.bluetoothAvailable() && m_cards[size_t(cards::Bluetooth)];
    const bool wireless = m_services.wirelessHardwareEnabled();
    m_bluetooth->setVisible(bluetooth);
    if (m_separate) {
        m_wireless->setVisible(wireless && m_cards[size_t(cards::Wireless)]);
        m_ethernet->setVisible(false);
        return;
    }

    const NetworkDevices devices = m_services.networkDevices();
    const bool ethernet = devices.ethernet != NetworkDevices::Ethernet::NoCarrier;
    m_wireless->setVisible(devices.wifi && m_cards[size_t(cards::Wireless)]);
    m_ethernet->setVisible(ethernet && m_cards[size_t(cards::Ethernet)]
            && !(m_wireless->isVisible() && bluetooth));
    m_ethernet->setChecked(devices.ethernet == NetworkDevices::Ethernet::Connected);
    m_ethernet->setStatus(ethernetStatus(devices.ethernet));

    m_connections.clear();
    for (CardItem *card : {m_wireless, m_ethernet, m_bluetooth}) {
        if (card->isVisible())
            m_connections.push_back(card);
    }
}

std::vector<CardItem *> ControlCenterView::pills() const
{
    std::vector<CardItem *> result;
    for (CardItem *card : {m_wireless, m_bluetooth}) {
        if (card->isVisible())
            result.push_back(card);
    }
    return result;
}

std::vector<CardItem *> ControlCenterView::allCircles() const
{
    return {m_darkMode, m_doNotDisturb,  m_camera,     m_microphone,
            m_nightShift, m_screenshot,   m_record,     m_caffeine};
}

std::vector<CardItem *> ControlCenterView::circles() const
{
    std::vector<CardItem *> shown;
    for (CardItem *card : allCircles()) {
        if (card->isVisible())
            shown.push_back(card);
    }
    return shown;
}

size_t ControlCenterView::circleRows(size_t shown, size_t columns)
{
    return columns == 0 ? 0 : (shown + columns - 1) / columns;
}

// The device users on top; Wi-Fi and Bluetooth beside the media square; the
// sliders; a row of circles.
double ControlCenterView::separateHeight() const
{
    const double cell = panel::kModuleCell;
    const double gap = panel::kModuleGap;
    std::vector<double> heights;
    if (m_users->isVisible())
        heights.push_back(m_users->heightForWidth(kSeparateWidth));
    // The connections column and the media square are one row of the grid: it is
    // there while either of them is.
    if (!pills().empty() || m_media->isVisible())
        heights.push_back(2 * cell + gap);
    for (const TileSlider *slider : {m_brightness, m_sound}) {
        if (slider->isVisible())
            heights.push_back(slider->heightForWidth(kSeparateWidth));
    }
    const size_t rows = circleRows(circles().size(), kSeparateColumns);
    if (rows)
        heights.push_back(rows * cell + (rows - 1) * gap);
    if (m_battery->isVisible())
        heights.push_back(CardItem::kHeight);
    if (m_session->isVisible())
        heights.push_back(m_session->heightForWidth(kSeparateWidth));
    double height = 0;
    for (double value : heights)
        height += value;
    // Nothing kept and nothing to answer for: there is no row to put a gap after.
    if (heights.empty())
        return 0;
    return height + (heights.size() - 1) * gap;
}

void ControlCenterView::layoutSeparate()
{
    // Separate modules are each a piece of glass of their own and come and go with
    // it, one piece at a time; the body's sequence belongs to the connected panel.
    m_sections.clear();
    const double cell = panel::kModuleCell;
    const double gap = panel::kModuleGap;
    double y = 0;
    if (m_users->isVisible()) {
        // A capsule as wide as its names, centred over the modules.
        const double height = m_users->heightForWidth(kSeparateWidth);
        const double width = m_users->widthFor(kSeparateWidth);
        m_users->setGeometry({(kSeparateWidth - width) / 2, y, width, height});
        y += height + gap;
    }

    const double half = 2 * cell + gap;
    const std::vector<CardItem *> connections = pills();
    const bool media = m_media->isVisible();
    if (!connections.empty() || media) {
        // Side by side, or alone across the row: a pill that stopped half way
        // because the media square was hidden would leave a hole in the grid.
        const double pillWidth = media ? half : kSeparateWidth;
        double pillY = y;
        for (CardItem *pill : connections) {
            pill->setGeometry({0, pillY, pillWidth, cell});
            pillY += cell + gap;
        }
        if (media)
            m_media->setGeometry({connections.empty() ? 0.0 : half + gap, y, half, half});
        y += half + gap;
    }

    for (TileSlider *slider : {m_brightness, m_sound}) {
        if (!slider->isVisible())
            continue;
        const double height = slider->heightForWidth(kSeparateWidth);
        slider->setGeometry({0, y, kSeparateWidth, height});
        y += height + gap;
    }

    size_t index = 0;
    for (CardItem *circle : circles()) {
        circle->setGeometry({(index % kSeparateColumns) * (cell + gap), y + (index / kSeparateColumns) * (cell + gap),
                            cell, cell});
        ++index;
    }
    if (index)
        y += circleRows(index, kSeparateColumns) * (cell + gap) - gap;
    // The discs were the last row, so they took no trailing gap; the charge and the session
    // below them are rows of their own and stand kModuleGap away like every other pair.
    if (index && (m_battery->isVisible() || m_session->isVisible()))
        y += gap;
    if (m_battery->isVisible()) {
        m_battery->setGeometry({0, y, kSeparateWidth, CardItem::kHeight});
        y += CardItem::kHeight + gap;
    }
    if (m_session->isVisible()) {
        // The power row is shorter than a cell; it stands on its own and the row
        // above it keeps its distance from the row's real top edge.
        const double height = m_session->heightForWidth(kSeparateWidth);
        m_session->setGeometry({0, y, kSeparateWidth, height});
    }
}

double ControlCenterView::radiusOf(const ui::View *module) const
{
    if (!m_separate) {
        // On the connected body a control's corner is the corner of its place: a
        // pill is round at both ends, a group is as round as the body's corner
        // allows.
        const double height = module->geometry().height;
        const bool pill = module == m_wireless || module == m_ethernet || module == m_bluetooth
                || module == m_darkMode || module == m_doNotDisturb || module == m_nightShift
                || module == m_screenshot || module == m_record || module == m_caffeine || module == m_sound;
        return pill ? height / 2 : std::min(groups::kRadius, height / 2);
    }
    if (module == m_users)
        return module->geometry().height / 2;
    // The discs are round; a module wider than it is tall is as round as its own
    // height allows, so a corner never swallows a row.
    if (module != m_media && module != m_brightness && module != m_sound && module != m_battery &&
        module != m_session)
        return panel::kModuleCell / 2;
    const double radius = module == m_media ? panel::mediaRadius() : panel::moduleRadius();
    return std::min(radius, module->geometry().height / 2);
}

render::GlassParams ControlCenterView::glassOf(const ui::View *module) const
{
    const ui::RectF rect = module->geometry();
    return panel::fittedGlass(module == m_media ? panel::mediaGlass() : panel::moduleGlass(),
                              std::min(rect.width, rect.height));
}

static base::RectF windowRect(const ui::View *view)
{
    const ui::PointF origin = view->mapToWindow({0, 0});
    const ui::PointF end = view->mapToWindow({view->geometry().width, view->geometry().height});
    return base::RectF(origin.x, origin.y, end.x - origin.x, end.y - origin.y);
}

void ControlCenterView::appendGlass(std::vector<render::BackdropItem> &items, float opacity,
                                    const GlassPresence &presence, const ui::View *skip) const
{
    if (opacity <= 0)
        return;
    const std::optional<PresenceStyle> &style = shellStyle().controlCenter.presence;
    const auto add = [&](const ui::View *module, bool circular) {
        const base::RectF rect = windowRect(module);
        if (!module->isVisible() || module == skip || rect.isEmpty())
            return;
        render::BackdropItem item;
        item.rect = rect;
        item.radius = radiusOf(module);
        item.opacity = opacity;
        item.circular = circular;
        items.push_back(presentItem(item, glassOf(module), style.value_or(PresenceStyle {}), presence));
    };
    add(m_users, true);
    for (const CardItem *pill : pills())
        add(pill, true);
    add(m_media, false);
    add(m_brightness, false);
    add(m_sound, false);
    for (const CardItem *circle : circles())
        add(circle, true);
    add(m_battery, false);
    add(m_session, false);
}

std::vector<ui::View *> ControlCenterView::modules() const
{
    std::vector<ui::View *> result {m_users};
    for (CardItem *card : {m_wireless, m_ethernet, m_bluetooth})
        result.push_back(card);
    result.push_back(m_media);
    result.push_back(m_battery);
    for (CardItem *circle : allCircles())
        result.push_back(circle);
    for (TileSlider *slider : {m_brightness, m_sound})
        result.push_back(slider);
    result.push_back(m_output);
    result.push_back(m_session);
    return result;
}

double ControlCenterView::layoutHeight() const
{
    if (m_separate)
        return separateHeight();
    // The body's own height, with the room the panel keeps above and below it.
    return groups::build(shownContents(), kBodyWidth, m_availableHeight).windowHeight();
}

double ControlCenterView::windowHeight(double scale) const
{
    if (!m_separate)
        return std::ceil(layoutHeight());

    double size = std::ceil(layoutHeight());
    for (int i = 0; i < 120 && std::abs(size * scale - std::round(size * scale)) > 0.001; ++i)
        ++size;
    return size;
}

void ControlCenterView::layout()
{
    if (m_darkModeShown != ui::Theme::current().darkMode) {
        m_darkModeShown = ui::Theme::current().darkMode;
        m_darkMode->setChecked(m_darkModeShown);
        m_darkMode->setStatus(m_darkModeShown ? tr("On") : tr("Off"));
        m_media->setState(m_services.media());
    }
    if (m_separate) {
        layoutSeparate();
        return;
    }
    layoutConnected();
}

// What the body is made of: the controls the panel is showing.
groups::Contents ControlCenterView::shownContents() const
{
    groups::Contents contents;
    contents.users = m_users->isVisible();
    contents.usersHeight = contents.users ? m_users->heightForWidth(kBodyWidth) : 0;
    contents.wireless = m_wireless->isVisible();
    contents.ethernet = m_ethernet->isVisible();
    contents.bluetooth = m_bluetooth->isVisible();
    contents.media = m_media->isVisible();
    contents.darkMode = m_darkMode->isVisible();
    contents.doNotDisturb = m_doNotDisturb->isVisible();
    contents.camera = m_camera->isVisible();
    contents.microphone = m_microphone->isVisible();
    contents.battery = m_battery->isVisible();
    contents.brightness = m_brightness->isVisible();
    contents.sound = m_sound->isVisible();
    contents.nightShift = m_nightShift->isVisible();
    contents.screenshot = m_screenshot->isVisible();
    contents.record = m_record->isVisible();
    contents.caffeine = m_caffeine->isVisible();
    contents.sessionActions = m_session->isVisible() ? m_session->shownActions().size() : 0;
    return contents;
}

// Every control at its place in the body. The body is worked out first, because
// a control's place is a share of its group and a group's place depends on every
// group above it.
void ControlCenterView::layoutConnected()
{
    m_body = groups::build(shownContents(), kBodyWidth, m_availableHeight);
    updateBodyShape();

    const auto place = [](ui::View *view, const ui::RectF &cell) {
        view->setGeometry({groups::kInset + cell.x, groups::kInset + cell.y, cell.width, cell.height});
    };

    // The body in the order it is drawn, one entry per group, which is also the
    // order the reveal takes the panel in. A group the system has nothing for is
    // no entry at all: a sequence does not wait for a group that is not there.
    m_sections.clear();
    const auto section = [this](std::initializer_list<ui::View *> views) {
        std::vector<ui::View *> shown;
        for (ui::View *view : views) {
            if (view && view->isVisible())
                shown.push_back(view);
        }
        if (!shown.empty())
            m_sections.push_back(std::move(shown));
    };

    if (const groups::Group *group = m_body.group(groups::Kind::Users))
        place(m_users, group->rect);
    section({m_users});
    placePills(m_body.group(groups::Kind::Connections), m_connections);
    section({m_wireless, m_ethernet, m_bluetooth});
    if (const groups::Group *group = m_body.group(groups::Kind::Media))
        place(m_media, group->rect);
    section({m_media});
    placePills(m_body.group(groups::Kind::Appearance), {m_darkMode, m_doNotDisturb});
    section({m_darkMode, m_doNotDisturb});

    if (const groups::Group *group = m_body.group(groups::Kind::Privacy)) {
        const std::vector<ui::RectF> &cells = group->cells;
        // The camera over the microphone, the charge beside them - or whichever
        // of the three the system has, which is what made the cells.
        if (m_camera->isVisible() && !cells.empty())
            place(m_camera, cells.front());
        if (m_microphone->isVisible())
            place(m_microphone, cells.size() > 1 ? cells[1] : cells.front());
        if (m_battery->isVisible())
            place(m_battery, cells.back());
    }
    section({m_camera, m_microphone, m_battery});

    if (const groups::Group *group = m_body.group(groups::Kind::Brightness))
        place(m_brightness, group->rect);
    section({m_brightness});
    if (const groups::Group *group = m_body.group(groups::Kind::Sound)) {
        // The slider and the button hanging off its end.
        place(m_sound, group->cells.front());
        if (group->cells.size() > 1)
            place(m_output, group->cells[1]);
    }
    section({m_sound, m_output});

    placePills(m_body.group(groups::Kind::Night), {m_nightShift, m_screenshot});
    section({m_nightShift, m_screenshot});
    placePills(m_body.group(groups::Kind::Record), {m_record, m_caffeine});
    section({m_record, m_caffeine});

    if (const groups::Group *group = m_body.group(groups::Kind::Session))
        place(m_session, group->rect);
    section({m_session});

    // Where the panel is coming or going, it is where the sections are too - and
    // whole, which is what a laid-out panel that has settled should look like.
    applyReveal();
}

// The staged reveal. Whole is the identity: a panel that has settled is put back
// with an opacity of 1 and no transform, which is what it was before the panel was
// opened, so nothing is left layered or rescaled underneath it.
void ControlCenterView::setReveal(double value)
{
    const double whole = std::clamp(value, 0.0, 1.0);
    if (whole == m_reveal)
        return;
    m_reveal = whole;
    applyReveal();
}

void ControlCenterView::applyReveal()
{
    const size_t count = m_sections.size();
    for (size_t i = 0; i < count; ++i) {
        const double gone = reveal::sectionProgress(m_reveal, i, count);
        for (ui::View *view : m_sections[i]) {
            view->setOpacity(gone);
            view->setTransform({{0, reveal::riseOf(gone)}, reveal::scaleOf(gone)});
        }
    }
}

// The cards in order at the group's cells in order. A card the system cannot
// answer for is not shown and takes no cell, which is what made the cells fewer.
void ControlCenterView::placePills(const groups::Group *group, const std::vector<CardItem *> &cards)
{
    if (!group)
        return;
    size_t index = 0;
    for (CardItem *card : cards) {
        if (!card->isVisible() || index >= group->cells.size())
            continue;
        const ui::RectF &cell = group->cells[index];
        card->setGeometry({groups::kInset + cell.x, groups::kInset + cell.y, cell.width, cell.height});
        ++index;
    }
}

// The body's outline: every group, pill and neck as one shape, so the window
// cuts its glass to the body rather than to a stack of rectangles.
void ControlCenterView::updateBodyShape()
{
    ui::Path shape;
    for (const groups::Piece &piece : m_body.pieces) {
        ui::Path one;
        one.addRoundedRect(
                {groups::kInset + piece.rect.x, groups::kInset + piece.rect.y, piece.rect.width, piece.rect.height},
                piece.corner(), piece.corner());
        shape = shape.isEmpty() ? std::move(one) : shape.united(one);
    }
    m_bodyShape = std::move(shape);
}

void ControlCenterView::paint(ui::Painter &painter)
{
    if (m_separate || m_bodyShape.isEmpty())
        return;
    // The body's own edge. The glass is cut to this shape but its bevel follows
    // the rectangle the lens was made for, so the line the eye reads as the
    // panel's edge is drawn here, along the shape that is really its edge.
    // The reference sheet's rim is two pixels wide and some 28 levels brighter than
    // the fill beside it, which is a wider and softer line than the one this drew at
    // 0.18; the pair below is what measures out as that rim.
    painter.strokePath(m_bodyShape, panel::textColor(this, 0.14), 2);
    const ui::Color hairline = panel::textColor(this, 0.12);
    for (const groups::Group &group : m_body.groups) {
        for (const ui::RectF &divider : group.dividers) {
            painter.fillRect({groups::kInset + divider.x, groups::kInset + divider.y, divider.width, divider.height},
                             hairline);
        }
    }
}

void ControlCenterView::setAvailableHeight(double height)
{
    if (height == m_availableHeight)
        return;
    const double before = layoutHeight();
    m_availableHeight = height;
    requestLayout();
    if (layoutHeight() != before && onHeightChanged)
        onHeightChanged();
}

static double windowScale(const ui::View *view)
{
    const ui::Window *window = view->window();
    return window && window->scale() > 0 ? window->scale() : 1;
}

static double lerp(double from, double to, double t)
{
    return from + (to - from) * t;
}

static double ramp(double from, double to, double t)
{
    return std::clamp((t - from) / (to - from), 0.0, 1.0);
}

ControlCenterPager::ControlCenterPager(std::unique_ptr<ControlCenterView> main)
{
    m_main = main.get();
    addChild(std::move(main));
    m_main->onHeightChanged = [this] { sizeChanged(); };
    panel::setControlCenterRoot(this, true);
    if (shellStyle().controlCenter.details == DetailsStyle::FromModule) {
        m_sheet = addChild<ui::View>();
        m_sheet->setClipsChildren(true);
        m_sheet->setVisible(false);
    }
}

ControlCenterPager::~ControlCenterPager()
{
    panel::setControlCenterRoot(this, false);
}

bool ControlCenterPager::isSliding() const
{
    return m_tween && m_tween->isRunning();
}

void ControlCenterPager::showDetail(std::unique_ptr<StatusPanelView> page)
{
    ui::View *holder = m_sheet ? m_sheet : this;
    if (m_detail)
        holder->takeChild(m_detail);
    m_detail = page.get();
    holder->addChild(std::move(page));
    m_source = m_main->takeDetailSource();
    if (m_sheet)
        m_sheet->setVisible(true);
    m_detail->onShownBottomChanged = [this] {
        requestLayout();
        sizeChanged();
    };
    m_detail->setGeometry({0, 0, windowWidth(), m_detail->contentHeight()});
    m_detail->setShown(false);
    m_detail->setShown(true);
    slideTo(1);
}

void ControlCenterPager::showMain()
{
    if (m_detail)
        slideTo(0);
}

void ControlCenterPager::slideTo(double target)
{
    m_target = target;
    // Less motion, or no window to run a frame on: the page is put where it
    // belongs and nothing is tweened towards it.
    if (m_reduced || !window() || m_progress == target) {
        if (m_tween)
            m_tween->stop();
        setProgress(target);
        settle();
        return;
    }
    if (!m_tween) {
        m_tween = std::make_unique<ui::Animation>(window());
        m_tween->setDuration(status_panel::kHeightDuration);
        m_tween->setEasing(ui::Animation::Easing::Linear);
        m_tween->onUpdate = [this](double t) { setProgress(m_from + (m_target - m_from) * panel::glide(t)); };
        m_tween->onFinished = [this] { settle(); };
    }
    m_tween->stop();
    m_from = m_progress;
    m_main->setVisible(true);
    m_main->setLayered(true);
    m_detail->setLayered(true);
    if (!m_sheet) {
        setClipsChildren(true);
        setChildClipRadius(panel::panelRadius());
    }
    m_tween->start();
}

void ControlCenterPager::setProgress(double progress)
{
    if (progress == m_progress)
        return;
    m_progress = progress;
    requestLayout();
    sizeChanged();
}

void ControlCenterPager::settle()
{
    if (m_target == 0 && m_detail) {
        (m_sheet ? m_sheet : this)->takeChild(m_detail);
        m_detail = nullptr;
        m_source = nullptr;
        if (m_sheet)
            m_sheet->setVisible(false);
    }
    m_main->setVisible(m_target == 0);
    m_main->setLayered(false);
    if (m_detail)
        m_detail->setLayered(false);
    setClipsChildren(false);
    requestLayout();
    sizeChanged();
}

void ControlCenterPager::sizeChanged()
{
    if (onSizeChanged)
        onSizeChanged();
}

double ControlCenterPager::windowHeight(double scale) const
{
    const double main = m_main->windowHeight(scale);
    if (!m_detail)
        return main;
    const double detail = detailHeight();
    if (m_progress <= 0)
        return main;
    if (m_progress >= 1)
        return detail;
    if (holdsMorphRoom())
        return std::max(main, detail);
    return std::round(main + (detail - main) * m_progress);
}

double ControlCenterPager::detailHeight() const
{
    return m_detail ? std::max(1.0, std::round(m_detail->shownBottom())) : 0;
}

bool ControlCenterPager::holdsMorphRoom() const
{
    return m_sheet && m_detail && m_progress > 0 && m_progress < 1;
}

ui::RectF ControlCenterPager::sourceRect() const
{
    if (m_source && m_source->isVisible())
        return m_source->geometry();
    return {0, 0, windowWidth(), detailHeight()};
}

ui::RectF ControlCenterPager::morphPanelRect() const
{
    const double main = m_main->windowHeight(windowScale(this));
    return {0, 0, windowWidth(), lerp(main, detailHeight(), m_progress)};
}

base::RectF ControlCenterPager::glassRoom() const
{
    return holdsMorphRoom() ? windowRect(this) : base::RectF();
}

double ControlCenterPager::sourceRadius() const
{
    const double page = panel::panelRadius();
    return m_source && m_source->isVisible() ? m_main->radiusOf(m_source) : page;
}

ui::RectF ControlCenterPager::sheetRect() const
{
    const ui::RectF from = sourceRect();
    const double t = m_progress;
    return {lerp(from.x, 0, t), lerp(from.y, 0, t), lerp(from.width, windowWidth(), t),
            lerp(from.height, detailHeight(), t)};
}

double ControlCenterPager::sheetRadius() const
{
    const ui::RectF sheet = sheetRect();
    const double page = panel::panelRadius();
    return std::min(lerp(sourceRadius(), page, m_progress), std::min(sheet.width, sheet.height) / 2);
}

// The page grows out of its module, its contents fading in as the other
// modules fade out where they are.
void ControlCenterPager::layoutGrowing()
{
    const double scale = windowScale(this);
    const auto snapped = [scale](double x) { return std::round(x * scale) / scale; };
    m_main->setOpacity(m_detail ? 1 - ramp(0, kFadeOut, m_progress) : 1);
    m_main->setTransform({});
    if (!m_detail)
        return;
    const ui::RectF sheet = sheetRect();
    m_sheet->setGeometry({snapped(sheet.x), snapped(sheet.y), snapped(sheet.width), snapped(sheet.height)});
    m_sheet->setChildClipRadius(sheetRadius());
    m_detail->setGeometry({0, 0, windowWidth(), std::max(1.0, std::ceil(m_detail->shownBottom()))});
    m_detail->setOpacity(ramp(kContentFrom, kContentTo, m_progress));
    m_detail->setTransform({});
}

void ControlCenterPager::layout()
{
    const double scale = windowScale(this);
    const auto snapped = [scale](double x) { return std::round(x * scale) / scale; };
    m_main->setGeometry({0, 0, m_main->width(), m_main->windowHeight(scale)});
    if (m_sheet) {
        layoutGrowing();
        return;
    }
    m_main->setOpacity(1 - m_progress);
    m_main->setTransform({{snapped(-kSlide * m_progress), 0}, 1});
    if (m_detail) {
        m_detail->setGeometry({0, 0, windowWidth(), std::max(1.0, std::ceil(m_detail->shownBottom()))});
        m_detail->setOpacity(m_progress);
        m_detail->setTransform({{snapped(kSlide * (1 - m_progress)), 0}, 1});
    }
}

void ControlCenterPager::childrenLaidOut()
{
    if (onGlassChanged)
        onGlassChanged();
}

// The glass a growing page wears on its way from its module's to the
// panel's.
static render::GlassParams between(const render::GlassParams &module, const render::GlassParams &page, double t)
{
    render::GlassParams glass = page;
    const auto mix = [t](float from, float to) { return float(lerp(from, to, t)); };
    glass.bevel = mix(module.bevel, page.bevel);
    glass.depth = mix(module.depth, page.depth);
    glass.profile = mix(module.profile, page.profile);
    glass.displacement = mix(module.displacement, page.displacement);
    glass.chroma = mix(module.chroma, page.chroma);
    glass.saturation = mix(module.saturation, page.saturation);
    glass.rim = mix(module.rim, page.rim);
    glass.tintRed = mix(module.tintRed, page.tintRed);
    glass.tintGreen = mix(module.tintGreen, page.tintGreen);
    glass.tintBlue = mix(module.tintBlue, page.tintBlue);
    glass.tintAlpha = mix(module.tintAlpha, page.tintAlpha);
    return glass;
}

void ControlCenterPager::appendGrowingGlass(std::vector<render::BackdropItem> &items,
                                            const GlassPresence &presence) const
{
    const bool grows = m_detail && m_source && m_source->isVisible();
    if (m_main->isVisible() && m_progress < 1) {
        m_main->appendGlass(items, float(m_detail ? 1 - ramp(0, kFadeOut, m_progress) : 1), presence,
                            grows ? m_source : nullptr);
    }
    if (!m_detail)
        return;
    const double scale = windowScale(this);
    const auto snapped = [scale](double x) { return std::round(x * scale) / scale; };
    const ui::RectF sheet = sheetRect();
    const ui::PointF start = mapToWindow({sheet.x, sheet.y});
    const ui::PointF end = mapToWindow({sheet.x + sheet.width, sheet.y + sheet.height});
    render::BackdropItem page;
    page.rect = base::RectF(snapped(start.x), snapped(start.y), snapped(end.x - start.x), snapped(end.y - start.y));
    page.radius = sheetRadius();
    page.opacity = float(grows ? 1.0 : m_progress);
    const std::optional<PresenceStyle> &style = shellStyle().controlCenter.presence;
    items.push_back(presentItem(page, between(grows ? m_main->glassOf(m_source) : panel::moduleGlass(),
                                              panel::controlCenterGlass(), m_progress),
                                style.value_or(PresenceStyle {}), presence));
}

// The one panel as a piece of glass in the morph's room, which the window's
// own glass would fill.
void ControlCenterPager::appendPanelGlass(std::vector<render::BackdropItem> &items,
                                          const GlassPresence &presence) const
{
    const double scale = windowScale(this);
    const auto snapped = [scale](double x) { return std::round(x * scale) / scale; };
    const ui::RectF rect = morphPanelRect();
    const ui::PointF start = mapToWindow({rect.x, rect.y});
    const ui::PointF end = mapToWindow({rect.x + rect.width, rect.y + rect.height});
    render::BackdropItem panel;
    panel.rect = base::RectF(snapped(start.x), snapped(start.y), snapped(end.x - start.x), snapped(end.y - start.y));
    panel.radius = panel::panelRadius();
    const std::optional<PresenceStyle> &style = shellStyle().controlCenter.presence;
    items.push_back(presentItem(panel, panel::controlCenterGlass(), style.value_or(PresenceStyle {}), presence));
}

std::vector<render::BackdropItem> ControlCenterPager::glass(const GlassPresence &presence) const
{
    std::vector<render::BackdropItem> items;
    if (!m_main->isSeparate()) {
        if (holdsMorphRoom())
            appendPanelGlass(items, presence);
        return items;
    }
    if (m_sheet) {
        appendGrowingGlass(items, presence);
        return items;
    }
    // A page slides in over the modules, which slide out behind the frame's
    // edge.
    const base::RectF frame = windowRect(this);
    if (m_main->isVisible() && m_progress < 1) {
        const size_t first = items.size();
        m_main->appendGlass(items, float(1 - m_progress), presence);
        if (m_detail) {
            for (size_t i = first; i < items.size(); ++i)
                items[i].clip = frame;
        }
    }
    if (m_detail && !frame.isEmpty()) {
        render::BackdropItem page;
        page.rect = frame;
        page.radius = panel::panelRadius();
        page.opacity = float(m_progress);
        const std::optional<PresenceStyle> &style = shellStyle().controlCenter.presence;
        items.push_back(presentItem(page, panel::controlCenterGlass(), style.value_or(PresenceStyle {}), presence));
    }
    return items;
}

std::string volumeIconName(bool hasSink, double volume)
{
    const double level = hasSink ? volume * 100.0 : -1;
    if (level <= 0)
        return "audio-volume-muted-symbolic";
    if (level <= 25)
        return "audio-volume-low-symbolic";
    if (level <= 75)
        return "audio-volume-medium-symbolic";
    return "audio-volume-high-symbolic";
}

} // namespace cutefish::shell
