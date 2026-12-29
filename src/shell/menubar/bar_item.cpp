// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/menubar/bar_item.h"

#include <cmath>

#include "shell/shell_data.h"
#include "ui/icon.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "ui/window.h"

namespace cutefish::shell {

ui::Color BarContext::textColor() const
{
    return lightContents() ? ui::Color::rgb(MenuBarMetrics::kInkWhite)
                           : ui::Color {0, 0, 0, MenuBarMetrics::kInkOnLightGroundAlpha};
}

ui::Color BarContext::menuTextColor() const
{
    return lightContents() ? ui::Color::rgb(MenuBarMetrics::kInkWhite)
                           : ui::Color::rgb(MenuBarMetrics::kMenuInkOnLightGround);
}

static double anchorCentre(double length)
{
    const int whole = int(length);
    if (whole % 2)
        return (length + 1) / 2;
    return length / 2;
}

BarItem::BarItem(BarContext *bar)
    : m_bar(bar)
{
}

void BarItem::setInsets(double left, double right)
{
    m_leftInset = left;
    m_rightInset = right;
    requestLayout();
    requestPaint();
}

void BarItem::setGlyphWidth(double width)
{
    m_glyphWidth = width;
    requestPaint();
}

void BarItem::setChecked(bool checked)
{
    if (checked == m_checked)
        return;
    m_checked = checked;
    requestPaint();
}

void BarItem::setContextMenuPressed(bool pressed)
{
    if (pressed == m_contextMenuPressed)
        return;
    m_contextMenuPressed = pressed;
    requestPaint();
}

ui::RectF BarItem::centred(const ui::SizeF &size) const
{
    const ui::RectF bounds = localRect();
    return {anchorCentre(bounds.width) - anchorCentre(size.width) + centerOffset(),
            anchorCentre(bounds.height) - anchorCentre(size.height), size.width, size.height};
}

double BarItem::plateWidth(double scale) const
{
    return MenuBarMetrics::plateWidth(geometry().width, m_leftInset, m_rightInset, m_glyphWidth,
                              scale);
}

// Whatever the item is doing to the bar wins over what the pointer is doing to
// the item, and a press is the same strength as being on: the moment before a
// panel opens should look like the panel being open.
//
// A hover plate is a promise that the item answers the pointer, so an item that
// answers nothing keeps no promise: the greeter's battery only reports, and a
// status item from a client is lit by the client itself. Those stay unlit.
BarItem::Plate BarItem::plateState() const
{
    if (m_checked || m_contextMenuPressed || m_pressed)
        return Plate::Active;
    if (m_hovered && (onClicked || onPressed || onDoubleClicked))
        return Plate::Hovered;
    return Plate::None;
}

ui::RectF BarItem::plateRect() const
{
    if (!isPlateShown())
        return {};
    const ui::Window *w = window();
    const double scale = w ? w->scale() : 1;
    const double width = plateWidth(scale);
    const double height = MenuBarMetrics::plateHeight(geometry().height);
    return {m_leftInset + (geometry().width - m_leftInset - m_rightInset - width) / 2,
            (geometry().height - height) / 2, width, height};
}

ui::Color BarItem::plateColor() const
{
    const bool darkGround = m_bar->lightContents();
    const bool faint = plateState() == Plate::Hovered;
    const int alpha = faint ? MenuBarMetrics::hoverAlpha(darkGround)
                            : MenuBarMetrics::plateAlpha(darkGround);
    return darkGround ? ui::Color {255, 255, 255, uint8_t(alpha)} : ui::Color {0, 0, 0, uint8_t(alpha)};
}

void BarItem::paint(ui::Painter &painter)
{
    m_bar->platePainted();
    const ui::RectF plate = plateRect();
    if (plate.width <= 0 || plate.height <= 0)
        return;
    painter.drawRoundedRect(plate, {ui::Theme::current().smallRadius, 0, ui::Corners::Circular}, plateColor());
}

void BarItem::pointerEnter()
{
    m_hovered = true;
    requestPaint();
    if (onEntered)
        onEntered();
}

void BarItem::pointerLeave()
{
    m_hovered = false;
    requestPaint();
}

void BarItem::pointerPress(const ui::PointerEvent &event)
{
    m_pressed = true;
    requestPaint();
    m_pressedButton = event.button;
    m_pressPosition = event.position;
    m_doubleClicked = false;
    if (event.clickCount == 2 && onDoubleClicked) {
        m_doubleClicked = true;
        onDoubleClicked(event);
        return;
    }
    if (onPressed)
        onPressed(event);
}

void BarItem::pointerMove(const ui::PointerEvent &event)
{
    if (onPositionChanged)
        onPositionChanged(event);
}

void BarItem::cancelPress()
{
    m_pressed = false;
    m_doubleClicked = false;
    requestPaint();
}

void BarItem::pointerRelease(const ui::PointerEvent &event)
{
    const bool click = m_pressed && localRect().contains(event.position) && !m_doubleClicked;
    m_pressed = false;
    m_doubleClicked = false;
    requestPaint();
    if (click && onClicked) {
        ui::PointerEvent clicked = event;
        clicked.button = m_pressedButton;
        onClicked(clicked);
    }
}

// A shadow needs room past what casts it, and the shipped row of ink sat one
// logical pixel low inside that room.
static ui::RectF shadowBox(const ui::RectF &content)
{
    const double grow = MenuBarMetrics::kShadowBoxGrow;
    return {anchorCentre(content.width) - anchorCentre(content.width + grow),
            anchorCentre(content.height) - anchorCentre(content.height + grow) + 1, content.width + grow,
            content.height + grow};
}

class ShadowContent final : public ui::View
{
protected:
    void layout() override
    {
        const ui::RectF box = localRect();
        for (const auto &child : children()) {
            const ui::SizeF size = m_size;
            child->setGeometry({anchorCentre(box.width) - anchorCentre(size.width),
                                anchorCentre(box.height) - anchorCentre(size.height), size.width, size.height});
        }
    }

public:
    ui::SizeF m_size;
};

class BarIcon::Face final : public ui::View
{
public:
    void set(const std::string &file, bool tinted, const std::string &glyph, ui::Color color)
    {
        m_file = file;
        m_tinted = tinted;
        m_color = color;
        if (!glyph.empty() && !m_glyph)
            m_glyph = addChild<ui::Icon>(glyph, 16);
        if (m_glyph) {
            m_glyph->setIconName(glyph);
            m_glyph->setColor(color);
            m_glyph->setVisible(!glyph.empty());
        }
        requestLayout();
        requestPaint();
    }

protected:
    void layout() override
    {
        const ui::RectF bounds = localRect();
        if (m_glyph) {
            m_glyph->setSize(bounds.height);
            m_glyph->setGeometry(bounds);
        }
    }

    void paint(ui::Painter &painter) override
    {
        if (m_file.empty())
            return;
        const ui::Rect device = painter.snappedRect(localRect());
        const double scale = painter.scale();
        const ui::PointF offset = painter.offset();
        painter.save();
        if (!m_tinted)
            painter.multiplyOpacity(m_color.a / 255.0);
        painter.drawSvg(m_file,
                        {device.x / scale - offset.x, device.y / scale - offset.y, device.width / scale,
                         device.height / scale},
                        m_tinted ? std::optional<ui::Color>(m_color) : std::nullopt);
        painter.restore();
    }

private:
    std::string m_file;
    bool m_tinted = false;
    ui::Color m_color;
    ui::Icon *m_glyph = nullptr;
};

BarIcon::BarIcon()
{
    // First, so it is drawn under the icon.
    m_shadow = addChild<ui::BlurredCopy>(MenuBarMetrics::kShadowBlur, MenuBarMetrics::kShadowScale);
    m_shadow->setOpacity(MenuBarMetrics::kIconShadowOpacity);
    m_shadow->setVisible(false);
    auto *content = m_shadow->setContent<ShadowContent>();
    m_shadowFace = content->addChild<Face>();
    m_face = addChild<Face>();
}

void BarIcon::update()
{
    m_face->set(m_file, m_monochrome || !m_glyph.empty(), m_glyph, m_color);
    m_shadow->setVisible(m_dropShadow);
    if (m_dropShadow) {
        m_shadowFace->set(m_file, true, m_glyph, ui::Color {0, 0, 0, 255});
        m_shadow->contentChanged();
    }
}

void BarIcon::setSource(std::string file, bool monochrome)
{
    if (file == m_file && monochrome == m_monochrome && m_glyph.empty())
        return;
    m_file = std::move(file);
    m_monochrome = monochrome;
    m_glyph.clear();
    update();
}

void BarIcon::setGlyph(std::string name)
{
    if (name == m_glyph && m_file.empty())
        return;
    m_file.clear();
    m_glyph = std::move(name);
    update();
}

void BarIcon::setColor(ui::Color color)
{
    if (color == m_color)
        return;
    m_color = color;
    update();
}

void BarIcon::setDropShadow(bool shadow)
{
    if (shadow == m_dropShadow)
        return;
    m_dropShadow = shadow;
    update();
}

void BarIcon::layout()
{
    const ui::RectF bounds = localRect();
    m_face->setGeometry(bounds);
    const ui::RectF box = shadowBox(bounds);
    if (box != m_shadow->geometry()) {
        m_shadow->setGeometry(box);
        static_cast<ShadowContent *>(m_shadow->content())->m_size = {bounds.width, bounds.height};
        m_shadow->contentChanged();
    }
}

BarLabel::BarLabel()
{
    m_shadow = addChild<ui::BlurredCopy>(MenuBarMetrics::kShadowBlur, MenuBarMetrics::kShadowScale);
    m_shadow->setOpacity(MenuBarMetrics::kTextShadowOpacity);
    m_shadow->setVisible(false);
    auto *content = m_shadow->setContent<ShadowContent>();
    m_shadowText = content->addChild<ui::Label>();
    m_shadowText->setColor(ui::Color {0, 0, 0, 255});
    m_label = addChild<ui::StyledLabel>();
    for (ui::Label *label : {m_shadowText, static_cast<ui::Label *>(m_label)}) {
        label->setFontSize(MenuBarMetrics::kFontPointSize * MenuBarMetrics::kPointsToPixels);
        label->setElide(ui::Label::Elide::None);
    }
    m_label->setSubpixelAntialiasing(false);
}

void BarLabel::setText(std::string text)
{
    if (text == m_label->text())
        return;
    m_label->setText(text);
    m_shadowText->setText(std::move(text));
    requestLayout();
    m_shadow->contentChanged();
}

const std::string &BarLabel::text() const
{
    return m_label->text();
}

void BarLabel::setWeight(int weight)
{
    if (weight == m_weight)
        return;
    m_weight = weight;
    m_label->setWeight(weight);
    m_shadowText->setWeight(weight);
    requestLayout();
    m_shadow->contentChanged();
}

void BarLabel::setFontFeatures(const std::vector<std::pair<std::string, int>> &features)
{
    m_label->setFontFeatures(features);
    m_shadowText->setFontFeatures(features);
    requestLayout();
    m_shadow->contentChanged();
}

void BarLabel::setDropShadow(bool shadow)
{
    m_label->setStyle(shadow ? ui::StyledLabel::Style::Raised : ui::StyledLabel::Style::Normal,
                      ui::Color {0, 0, 0, MenuBarMetrics::kTextShadowAlpha});
    m_shadow->setVisible(shadow);
}

void BarLabel::setTextColor(ui::Color color)
{
    m_label->setColor(color);
}

ui::SizeF BarLabel::sizeHint() const
{
    return m_label->sizeHint();
}

void BarLabel::layout()
{
    const ui::RectF bounds = localRect();
    m_label->setGeometry(bounds);
    const ui::RectF box = shadowBox(bounds);
    if (box != m_shadow->geometry()) {
        m_shadow->setGeometry(box);
        static_cast<ShadowContent *>(m_shadow->content())->m_size = {bounds.width, bounds.height};
        m_shadow->contentChanged();
    }
}

BarBrand::BarBrand(BarContext *bar)
    : m_bar(bar)
{
    setName("brand");
    m_icon = addChild<BarIcon>();
}

void BarBrand::updateLook()
{
    // The two Bloom files differ only in their ink, so the mark is chosen by the
    // ground the bar sits on the same way every other mark in it is - the
    // directory is named for the ground. Nothing here redraws the Bloom: the
    // artwork is Mori's and ships as its masters have it.
    m_source = shellDataFile(m_bar->lightContents() ? "menubar/dark/mori-bloom-symbolic-dark.svg"
                                                   : "menubar/light/mori-bloom-symbolic-light.svg");
    m_icon->setSource(m_source);
    m_icon->setColor(m_bar->textColor());
    m_icon->setDropShadow(m_bar->lightContents());
    requestPaint();
}

void BarBrand::layout()
{
    const ui::RectF bounds = localRect();
    const double side = MenuBarMetrics::kBrandIconSize;
    // One edge margin of ground in front of the mark, and the band's own centre
    // under it - the same two numbers every other mark in the bar is placed by.
    m_icon->setGeometry({MenuBarMetrics::kEdgeMargin, (bounds.height - side) / 2, side, side});
}

} // namespace cutefish::shell
