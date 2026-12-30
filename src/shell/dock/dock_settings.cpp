// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/dock/dock_settings.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cmath>

#include "base/settings.h"
#include "shell/common/file_thread.h"

namespace cutefish::shell {

static constexpr std::chrono::milliseconds kIconSizeSaveDelay(300);

DockSettings::DockSettings(std::string path)
    : m_path(std::move(path))
{
    m_iconSizeSave.setSingleShot(true);
    m_iconSizeSave.onTimeout = [this] { write("Dock/IconSize", m_iconSize); };
    m_backgroundSizeSave.setSingleShot(true);
    m_backgroundSizeSave.onTimeout = [this] { write("Dock/BackgroundSize", m_backgroundSize); };
    m_iconSpacingSave.setSingleShot(true);
    m_iconSpacingSave.onTimeout = [this] { write("Dock/IconSpacing", m_iconSpacing); };
    m_edgeSpacingSave.setSingleShot(true);
    m_edgeSpacingSave.onTimeout = [this] { write("Dock/EdgeSpacing", m_edgeSpacing); };
    m_magnifiedIconSizeSave.setSingleShot(true);
    m_magnifiedIconSizeSave.onTimeout = [this] { write("Dock/MagnifiedIconSize", m_magnifiedIconSize); };

    m_load = runOnFileThread([path = m_path] { return load(path); },
                             [this](Values values) {
                                 const bool iconSize = values.iconSize != m_iconSize;
                                 const bool backgroundSize = values.backgroundSize != m_backgroundSize;
                                 const bool iconSpacing = values.iconSpacing != m_iconSpacing;
                                 const bool edgeSpacing = values.edgeSpacing != m_edgeSpacing;
                                 const bool direction = values.direction != m_direction;
                                 const bool visibility = values.visibility != m_visibility;
                                 const bool style = values.style != m_style;
                                 const bool tint = values.glassTint != m_glassTint;
                                 const bool area = values.minimizedArea != m_minimizedArea;
                                 const bool effect = values.minimizeEffect != m_minimizeEffect;
                                 const bool magnifiedSize = values.magnifiedIconSize != m_magnifiedIconSize;
                                 m_iconSize = values.iconSize;
                                 m_backgroundSize = values.backgroundSize;
                                 m_iconSpacing = values.iconSpacing;
                                 m_edgeSpacing = values.edgeSpacing;
                                 m_direction = values.direction;
                                 m_visibility = values.visibility;
                                 m_style = values.style;
                                 m_glassTint = values.glassTint;
                                 m_minimizedArea = values.minimizedArea;
                                 m_minimizeEffect = values.minimizeEffect;
                                 m_magnifiedIconSize = values.magnifiedIconSize;
                                 m_ready = true;
                                 ready();
                                 if (iconSize)
                                     iconSizeChanged();
                                 if (backgroundSize)
                                     backgroundSizeChanged();
                                 if (iconSpacing)
                                     iconSpacingChanged();
                                 if (edgeSpacing)
                                     edgeSpacingChanged();
                                 if (direction)
                                     directionChanged();
                                 if (visibility)
                                     visibilityChanged();
                                 if (style)
                                     styleChanged();
                                 if (tint)
                                     glassTintChanged();
                                 if (area)
                                     minimizedAreaChanged();
                                 if (effect)
                                     minimizeEffectChanged();
                                 if (magnifiedSize)
                                     magnifiedIconSizeChanged();
                             });
}

DockSettings::Values DockSettings::load(const std::string &path)
{
    base::Settings settings(path);
    if (!settings.contains("Dock/IconSize"))
        settings.setValue("Dock/IconSize", kBaseIconSize);
    // The container has its own key and its own life. A file written before it existed
    // is given the size the icons it holds drew - exactly the dock that system was
    // showing, so the upgrade moves no pixel - and from then on the two numbers are
    // stored, read and written apart from one another.
    if (!settings.contains("Dock/BackgroundSize"))
        settings.setValue("Dock/BackgroundSize",
                          int(DockMetrics::defaultBackgroundSize(
                                  int(settings.intValue("Dock/IconSize", kBaseIconSize)))));
    if (!settings.contains("Dock/Direction"))
        settings.setValue("Dock/Direction", int(Bottom));
    if (!settings.contains("Dock/Visibility"))
        settings.setValue("Dock/Visibility", int(AlwaysShow));
    if (!settings.contains("Dock/Style"))
        settings.setValue("Dock/Style", int(Floating));
    if (!settings.contains("Dock/EdgeMargins"))
        settings.setValue("Dock/EdgeMargins", 10);
    // Dock/IconSpacing gets no default written into the file. The gap between icons used to
    // be whatever 16 units scaled to at the icon size in use, and a number written here at
    // load time would freeze that scale: raising the icons afterwards would keep the old
    // spacing, which is the one thing the inherited value exists to avoid. Absence is the
    // state, and it is read as DockMetrics::kInheritedIconSpacing below.
    // The distance from the screen edge used to be a key nothing in the desktop could
    // change - Dock/EdgeMargins, held at twice the gap it drew, halved on the way to the
    // one place that used it. Its half is what is stored now, so the dock does not jump
    // 5 px on the way to becoming a setting, and the old key is left in the file for
    // anything outside this shell that still reads it.
    if (!settings.contains("Dock/EdgeSpacing"))
        settings.setValue("Dock/EdgeSpacing", int(settings.intValue("Dock/EdgeMargins", 10) / 2));
    if (!settings.contains("Dock/GlassTint"))
        settings.setValue("Dock/GlassTint", 0.5);
    if (!settings.contains("Dock/MinimizedArea"))
        settings.setValue("Dock/MinimizedArea", true);
    if (!settings.contains("Dock/MinimizeEffect"))
        settings.setValue("Dock/MinimizeEffect", int(Scale));
    if (!settings.contains("Dock/MagnifiedIconSize"))
        settings.setValue("Dock/MagnifiedIconSize", 0);
    settings.sync();

    Values values;
    values.iconSize = int(settings.intValue("Dock/IconSize", kBaseIconSize));
    // The ceiling belongs to the icons in the container: a number the migration wrote for
    // an icon size outside the control's range is read back as it stands rather than
    // thinned into the icons it was sized around.
    values.backgroundSize = int(std::clamp<int64_t>(
            settings.intValue("Dock/BackgroundSize", DockMetrics::defaultBackgroundSize(values.iconSize)),
            kSmallestBackgroundSize, DockMetrics::largestBackgroundSize(values.iconSize)));
    values.direction = Direction(settings.intValue("Dock/Direction", Bottom));
    values.visibility = Visibility(settings.intValue("Dock/Visibility", AlwaysShow));
    values.style = settings.intValue("Dock/Style", Floating) == int(Docked) ? Docked : Floating;
    // Any negative number is the inherited spacing, so a hand-edited -1 or -4 reads as
    // "follow the icons" rather than as the tightest setting the control offers.
    const int64_t storedSpacing = settings.intValue("Dock/IconSpacing", DockMetrics::kInheritedIconSpacing);
    values.iconSpacing = storedSpacing < 0
            ? int(DockMetrics::kInheritedIconSpacing)
            : int(std::clamp<int64_t>(storedSpacing, kSmallestIconSpacing, kLargestIconSpacing));
    values.edgeSpacing = int(std::clamp<int64_t>(
            settings.intValue("Dock/EdgeSpacing", DockMetrics::kBaseEdgeSpacing),
            kSmallestEdgeSpacing, kLargestEdgeSpacing));
    values.glassTint = std::clamp(settings.doubleValue("Dock/GlassTint", 0.5), 0.0, 1.0);
    values.minimizedArea = settings.boolValue("Dock/MinimizedArea", true);
    values.minimizeEffect =
            scene::minimizeEffectFromInt(int(settings.intValue("Dock/MinimizeEffect", int(Scale))));
    values.magnifiedIconSize = int(std::clamp<int64_t>(settings.intValue("Dock/MagnifiedIconSize", 0), 0,
                                                       kLargestMagnifiedIconSize));
    return values;
}

void DockSettings::write(const char *key, double value)
{
    const std::string name = key;
    writeSettings(m_path, [name, value](base::Settings &settings) {
        if (name == "Dock/GlassTint")
            settings.setValue(name, value);
        else
            settings.setValue(name, int64_t(value));
    });
}

void DockSettings::setIconSize(int iconSize)
{
    if (m_iconSize == iconSize)
        return;
    m_iconSize = iconSize;
    m_iconSizeSave.start(kIconSizeSaveDelay);
    iconSizeChanged();
}

// Writes Dock/BackgroundSize and nothing else: the icon size keeps its own key, is not
// read here, and is left exactly as the file holds it. Clamped to the setting's range so
// a hand-edited file cannot ask for a dock a screen cannot hold; the further floor that
// keeps the icons from being clipped belongs to the metrics, not to this value.
void DockSettings::setBackgroundSize(int backgroundSize)
{
    backgroundSize = int(std::clamp<int64_t>(backgroundSize, kSmallestBackgroundSize,
                                             DockMetrics::largestBackgroundSize(m_iconSize)));
    if (m_backgroundSize == backgroundSize)
        return;
    m_backgroundSize = backgroundSize;
    m_backgroundSizeSave.start(kIconSizeSaveDelay);
    backgroundSizeChanged();
}

// Writes Dock/IconSpacing and nothing else. A number in the setting's range is absolute
// pixels rather than a share of the icon size, which is what makes it a second control
// instead of a restatement of the first; any negative number stores the inherited spacing,
// which asks the icon size again on every relayout.
void DockSettings::setIconSpacing(int spacing)
{
    spacing = spacing < 0 ? int(DockMetrics::kInheritedIconSpacing)
                          : int(std::clamp<int64_t>(spacing, kSmallestIconSpacing, kLargestIconSpacing));
    if (m_iconSpacing == spacing)
        return;
    m_iconSpacing = spacing;
    m_iconSpacingSave.start(kIconSizeSaveDelay);
    iconSpacingChanged();
}

// Writes Dock/EdgeSpacing and nothing else. 0 puts the floating dock against the edge of
// the screen; the ceiling is a dock far enough in to be read as a window.
void DockSettings::setEdgeSpacing(int spacing)
{
    spacing = int(std::clamp<int64_t>(spacing, kSmallestEdgeSpacing, kLargestEdgeSpacing));
    if (m_edgeSpacing == spacing)
        return;
    m_edgeSpacing = spacing;
    m_edgeSpacingSave.start(kIconSizeSaveDelay);
    edgeSpacingChanged();
}

void DockSettings::setDirection(Direction direction)
{
    if (m_direction == direction)
        return;
    m_direction = direction;
    write("Dock/Direction", direction);
    directionChanged();
}

void DockSettings::setVisibility(Visibility visibility)
{
    if (m_visibility == visibility)
        return;
    m_visibility = visibility;
    write("Dock/Visibility", visibility);
    visibilityChanged();
}

void DockSettings::setStyle(Style style)
{
    style = style == Docked ? Docked : Floating;
    if (m_style == style)
        return;
    m_style = style;
    write("Dock/Style", style);
    styleChanged();
}

void DockSettings::setGlassTint(double tint)
{
    tint = std::isfinite(tint) ? std::clamp(tint, 0.0, 1.0) : 0.5;
    if (std::abs(m_glassTint - tint) < 1e-12)
        return;
    m_glassTint = tint;
    write("Dock/GlassTint", tint);
    glassTintChanged();
}

void DockSettings::setMinimizedArea(bool enabled)
{
    if (m_minimizedArea == enabled)
        return;
    m_minimizedArea = enabled;
    writeSettings(m_path, [enabled](base::Settings &settings) { settings.setValue("Dock/MinimizedArea", enabled); });
    minimizedAreaChanged();
}

void DockSettings::setMinimizeEffect(MinimizeEffect effect)
{
    effect = scene::minimizeEffectFromInt(int(effect));
    if (m_minimizeEffect == effect)
        return;
    m_minimizeEffect = effect;
    write("Dock/MinimizeEffect", int(effect));
    minimizeEffectChanged();
}

void DockSettings::setMagnifiedIconSize(int size)
{
    size = std::clamp(size, 0, kLargestMagnifiedIconSize);
    if (m_magnifiedIconSize == size)
        return;
    m_magnifiedIconSize = size;
    m_magnifiedIconSizeSave.start(kIconSizeSaveDelay);
    magnifiedIconSizeChanged();
}

} // namespace cutefish::shell
