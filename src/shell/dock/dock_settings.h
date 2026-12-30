// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_SHELL_DOCK_DOCK_SETTINGS_H_
#define CUTEFISH_SHELL_DOCK_DOCK_SETTINGS_H_

#include <string>

#include "base/signal.h"
#include "base/thread_pool.h"
#include "base/timer.h"
#include "scene/animation_types.h"
#include "shell/dock/dock_metrics.h"

namespace cutefish::shell {

// Missing keys are written with their defaults; the defaults stand until
// isReady().
class DockSettings
{
public:
    enum Direction {
        Left = 0,
        Bottom,
        Right,
    };

    enum Visibility {
        AlwaysShow = 0,
        AlwaysHide,
        IntellHide,
    };

    enum Style {
        Floating = 0,
        Docked,
    };

    using MinimizeEffect = scene::MinimizeEffect;
    using enum scene::MinimizeEffect;

    static constexpr int kBaseIconSize = 54;
    static constexpr int kBaseBackgroundSize = DockMetrics::kBaseBackgroundSize;
    static constexpr int kSmallestBackgroundSize = DockMetrics::kSmallestBackgroundSize;
    static constexpr int kLargestBackgroundSize = DockMetrics::kLargestBackgroundSize;
    static constexpr int kLargestMagnifiedIconSize = 128;
    static constexpr int kSmallestIconSpacing = DockMetrics::kSmallestIconSpacing;
    static constexpr int kLargestIconSpacing = DockMetrics::kLargestIconSpacing;
    static constexpr int kBaseIconSpacing = DockMetrics::kBaseIconSpacing;
    static constexpr int kSmallestEdgeSpacing = DockMetrics::kSmallestEdgeSpacing;
    static constexpr int kLargestEdgeSpacing = DockMetrics::kLargestEdgeSpacing;

    explicit DockSettings(std::string path);

    bool isReady() const { return m_ready; }

    int iconSize() const { return m_iconSize; }
    void setIconSize(int iconSize);
    // The dock's rounded container, across the row of icons. Its own setting: what the
    // icons measure never moves it, and what it measures never rescales an icon. A
    // container thinner than the icons and their dots need is drawn at that floor
    // (DockMetrics::minimumBackgroundSize) while this stays what was set.
    int backgroundSize() const { return m_backgroundSize; }
    void setBackgroundSize(int backgroundSize);
    // The room between two icons, across the whole row. Its own number: neither the icon
    // size nor the container moves it, and it moves neither of them. -1 until a value is
    // stored means "the gap the icon size drew", which is what every dock looked like
    // before this setting existed.
    int iconSpacing() const { return m_iconSpacing; }
    void setIconSpacing(int spacing);
    // How far a floating dock sits from the edge of the screen, in pixels. A dock set to
    // Docked sits flush and this is not applied; see DockWindow::edgeGap().
    int edgeSpacing() const { return m_edgeSpacing; }
    void setEdgeSpacing(int spacing);
    Direction direction() const { return m_direction; }
    void setDirection(Direction direction);
    Visibility visibility() const { return m_visibility; }
    void setVisibility(Visibility visibility);
    Style style() const { return m_style; }
    void setStyle(Style style);
    int edgeMargins() const { return m_edgeMargins; }
    double glassTint() const { return m_glassTint; }
    // Clamped to 0..1; not a number is the default.
    void setGlassTint(double tint);
    bool minimizedArea() const { return m_minimizedArea; }
    void setMinimizedArea(bool enabled);
    MinimizeEffect minimizeEffect() const { return m_minimizeEffect; }
    void setMinimizeEffect(MinimizeEffect effect);
    // 0 for none.
    int magnifiedIconSize() const { return m_magnifiedIconSize; }
    bool magnification() const { return m_magnifiedIconSize > 0; }
    void setMagnifiedIconSize(int size);

    base::Signal<> ready;
    base::Signal<> iconSizeChanged;
    base::Signal<> backgroundSizeChanged;
    base::Signal<> iconSpacingChanged;
    base::Signal<> edgeSpacingChanged;
    base::Signal<> directionChanged;
    base::Signal<> visibilityChanged;
    base::Signal<> styleChanged;
    base::Signal<> glassTintChanged;
    base::Signal<> minimizedAreaChanged;
    base::Signal<> minimizeEffectChanged;
    base::Signal<> magnifiedIconSizeChanged;

private:
    struct Values {
        int iconSize = kBaseIconSize;
        // Not a size: filled in by load(), which reads the key or derives it from the
        // icon size already stored, so an existing config keeps drawing what it drew.
        int backgroundSize = kBaseBackgroundSize;
        // Likewise: the gap the icon size draws, until a number is stored.
        int iconSpacing = DockMetrics::kInheritedIconSpacing;
        int edgeSpacing = DockMetrics::kBaseEdgeSpacing;
        Direction direction = Bottom;
        Visibility visibility = AlwaysShow;
        Style style = Floating;
        int edgeMargins = 10;
        double glassTint = 0.5;
        bool minimizedArea = true;
        MinimizeEffect minimizeEffect = Scale;
        int magnifiedIconSize = 0;
    };

    static Values load(const std::string &path);
    void write(const char *key, double value);

    std::string m_path;
    bool m_ready = false;
    int m_iconSize = kBaseIconSize;
    int m_backgroundSize = kBaseBackgroundSize;
    int m_iconSpacing = DockMetrics::kInheritedIconSpacing;
    int m_edgeSpacing = DockMetrics::kBaseEdgeSpacing;
    Direction m_direction = Bottom;
    Visibility m_visibility = AlwaysShow;
    Style m_style = Floating;
    int m_edgeMargins = 10;
    double m_glassTint = 0.5;
    bool m_minimizedArea = true;
    MinimizeEffect m_minimizeEffect = Scale;
    int m_magnifiedIconSize = 0;
    base::Timer m_iconSizeSave;
    base::Timer m_backgroundSizeSave;
    base::Timer m_iconSpacingSave;
    base::Timer m_edgeSpacingSave;
    base::Timer m_magnifiedIconSizeSave;
    base::Job m_load;
};

} // namespace cutefish::shell

#endif // CUTEFISH_SHELL_DOCK_DOCK_SETTINGS_H_
