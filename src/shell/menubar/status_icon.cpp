// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/menubar/status_icon.h"

#include <cmath>
#include <utility>

#include "shell/shell_data.h"
#include "shell/menubar/battery.h"
#include "ui/painter.h"
#include "ui/cell_layout.h"
#include "ui/window.h"

namespace cutefish::shell {

static double windowScale(const ui::View *view)
{
    const ui::Window *window = view->window();
    return window ? window->scale() : 1;
}

class StatusIcon::Indicator final : public ui::View
{
public:
    void setColor(ui::Color color)
    {
        m_color = color;
        requestPaint();
    }

    double size() const { return MenuBarMetrics::indicatorSize(windowScale(this)); }

protected:
    void paint(ui::Painter &painter) override
    {
        const double side = size();
        const ui::RectF bounds = localRect();
        const ui::RectF dot {(bounds.width - side) / 2, (bounds.height - side) / 2, side, side};
        painter.drawRoundedRect(dot, {side / 2, 0, ui::Corners::Circular}, m_color);
    }

private:
    ui::Color m_color;
};

StatusIcon::StatusIcon(BarContext *bar)
    : BarItem(bar)
{
    setInsets(MenuBarMetrics::trailingInset(), MenuBarMetrics::trailingInset());
    m_content = addChild<ui::RowLayout>();
    m_content->setSpacing(MenuBarMetrics::kSmallSpacing);
    m_icon = m_content->addChild<BarIcon>();
    m_indicator = m_content->addChild<Indicator>();
    m_indicator->setVisible(false);
    m_text = m_content->addChild<BarLabel>();
    m_text->setVisible(false);
    updateContent();
    updateLook();
}

void StatusIcon::setIconName(std::string name)
{
    if (name == m_iconName && m_glyph.empty())
        return;
    m_iconName = std::move(name);
    m_glyph.clear();
    updateIcon();
}

void StatusIcon::setGlyph(std::string name)
{
    if (name == m_glyph)
        return;
    m_glyph = std::move(name);
    updateIcon();
}

void StatusIcon::setIconWidth(double width)
{
    m_iconWidth = width;
    updateContent();
}

void StatusIcon::setLabel(std::string label)
{
    if (label == m_label)
        return;
    m_label = std::move(label);
    m_text->setText(m_label);
    updateContent();
}

void StatusIcon::setIndicatorColor(std::optional<ui::Color> color)
{
    if (color && color->a == 0)
        color.reset();
    if (color == m_indicatorColor)
        return;
    m_indicatorColor = color;
    if (color)
        m_indicator->setColor(*color);
    updateContent();
}

void StatusIcon::showBattery(const Battery &battery, bool percentage, bool powerSaver)
{
    setVisible(battery.isAvailable());
    std::string icon = battery.iconSource(powerSaver);
    if (icon.ends_with(".svg"))
        icon.resize(icon.size() - 4);
    setIconName(icon);
    setLabel(percentage ? std::to_string(battery.chargePercent()) + "%" : std::string());
}

void StatusIcon::showNetwork(const MenuBarIndicators::Network &network)
{
    setVisible(network.wirelessHwEnabled || network.wired);
    if (network.wired && !(network.wirelessEnabled && network.hotspotActive)) {
        setIconName("network-wired-symbolic");
        return;
    }
    setGlyph(!network.wirelessEnabled ? "network-wireless-disabled"
             : network.hotspotActive  ? "network-wireless-hotspot"
             : !network.wirelessName.empty() ? network.wirelessIcon
                                             : "network-wireless-connected-00");
}

void StatusIcon::showBluetooth(const MenuBarIndicators::Bluetooth &bluetooth)
{
    setVisible(bluetooth.available);
    setIconName(bluetooth.enabled ? "bluetooth-symbolic" : "bluetooth-disabled-symbolic");
}

void StatusIcon::updateContent()
{
    m_text->setVisible(!m_label.empty());
    m_indicator->setVisible(m_indicatorColor.has_value());
    setGlyphWidth(!m_label.empty() || m_indicatorColor ? 0 : m_iconWidth);
    ui::LayoutHints icon;
    icon.preferredWidth = m_iconWidth;
    icon.preferredHeight = MenuBarMetrics::kIconSize;
    m_icon->setLayoutHints(icon);
    ui::LayoutHints dot;
    dot.preferredWidth = m_indicator->size();
    dot.preferredHeight = MenuBarMetrics::kIconSize;
    m_indicator->setLayoutHints(dot);
    requestLayout();
    if (onPreferredWidthChanged)
        onPreferredWidthChanged();
}

void StatusIcon::updateIcon()
{
    if (!m_glyph.empty()) {
        m_icon->setGlyph(m_glyph);
    } else {
        const char *variant = bar()->lightContents() ? "menubar/dark/" : "menubar/light/";
        m_icon->setSource(m_iconName.empty() ? std::string() : shellDataFile(variant + m_iconName + ".svg"));
    }
}

void StatusIcon::updateLook()
{
    const bool light = bar()->lightContents();
    m_icon->setColor(bar()->textColor());
    m_icon->setDropShadow(light);
    m_text->setTextColor(bar()->textColor());
    m_text->setDropShadow(light);
    updateIcon();
    barChanged();
}

double StatusIcon::preferredWidth() const
{
    return MenuBarMetrics::statusCellWidth(m_content->horizontalExtent().preferred, bar()->iconGap());
}

void StatusIcon::layout()
{
    ui::LayoutHints dot = m_indicator->layoutHints();
    if (dot.preferredWidth != m_indicator->size()) {
        dot.preferredWidth = m_indicator->size();
        m_indicator->setLayoutHints(dot);
    }
    const ui::SizeF size {m_content->horizontalExtent().preferred, m_content->verticalExtent(-1).preferred};
    m_content->setGeometry(centred(size));
}

ClockItem::ClockItem(BarContext *bar)
    : BarItem(bar)
{
    setName("clock");
    applyInsets();
    m_label = addChild<BarLabel>();
    m_label->setFontFeatures({{"tnum", 1}});
    updateLook();
}

// The clock is the bar's end cell, and an end cell's outer inset is measured against the
// bar's gap, so the number the gap slider sets moves the clock's ink as well as its
// ground. It is applied whenever the bar's look is applied, because the gap is one of the
// things that look is made of.
void ClockItem::applyInsets()
{
    setInsets(MenuBarMetrics::trailingInset(), MenuBarMetrics::leadingInset(bar()->iconGap()));
}

void ClockItem::setText(const std::string &text)
{
    if (text == m_label->text())
        return;
    const double width = m_label->sizeHint().width;
    m_label->setText(text);
    requestLayout();
    if (m_label->sizeHint().width != width && onPreferredWidthChanged)
        onPreferredWidthChanged();
}

double ClockItem::preferredWidth() const
{
    return MenuBarMetrics::clockCellWidth(m_label->sizeHint().width, bar()->iconGap());
}

void ClockItem::updateLook()
{
    applyInsets();
    m_label->setTextColor(bar()->textColor());
    m_label->setDropShadow(bar()->lightContents());
    barChanged();
}

void ClockItem::layout()
{
    m_label->setGeometry(centred(m_label->sizeHint()));
}

TextItem::TextItem(BarContext *bar, std::string name)
    : BarItem(bar)
{
    setName(std::move(name));
    setInsets(MenuBarMetrics::trailingInset(), MenuBarMetrics::trailingInset());
    m_label = addChild<BarLabel>();
    // Rates move every second, and a number whose digits shift about in its cell is
    // read as a flicker rather than as a change. The clock asks for the same thing.
    m_label->setFontFeatures({{"tnum", 1}});
    updateLook();
}

void TextItem::setText(const std::string &text)
{
    if (text == m_text)
        return;
    m_text = text;
    const double width = m_label->sizeHint().width;
    m_label->setText(m_text);
    requestLayout();
    if (m_label->sizeHint().width != width && onPreferredWidthChanged)
        onPreferredWidthChanged();
}

double TextItem::preferredWidth() const
{
    return MenuBarMetrics::textCellWidth(m_label->sizeHint().width, bar()->iconGap());
}

void TextItem::updateLook()
{
    m_label->setTextColor(bar()->textColor());
    m_label->setDropShadow(bar()->lightContents());
    barChanged();
}

void TextItem::layout()
{
    m_label->setGeometry(centred(m_label->sizeHint()));
}

StopItem::StopItem(BarContext *bar)
    : BarItem(bar)
{
    setInsets(MenuBarMetrics::trailingInset(), MenuBarMetrics::trailingInset());
    setGlyphWidth(MenuBarMetrics::kIconSize);
    m_icon = addChild<BarIcon>();
    m_icon->setSource(shellDataFile("menubar/recording-stop.svg"), true);
    updateLook();
}

void StopItem::updateLook()
{
    m_icon->setColor(bar()->textColor());
    m_icon->setDropShadow(bar()->lightContents());
    barChanged();
}

void StopItem::layout()
{
    m_icon->setGeometry(centred({MenuBarMetrics::kIconSize, MenuBarMetrics::kIconSize}));
}

} // namespace cutefish::shell
