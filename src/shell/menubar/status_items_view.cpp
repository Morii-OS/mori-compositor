// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/menubar/status_items_view.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "base/event_loop.h"
#include "core/main_loop.h"
#include "wm/status_items.h"

namespace cutefish::shell {

StatusItemsView::StatusItemsView(BarContext *bar, wm::StatusItems *items)
    : m_bar(bar)
    , m_items(items)
{
    if (m_items)
        m_changed = m_items->changed.connect([this] { rebuild(); });
    rebuild();
}

StatusItemsView::~StatusItemsView()
{
    m_changed.reset();
    if (!m_items)
        return;
    for (wm::StatusItem *item : m_items->items())
        item->unplace();
}

// A status item's plate covers its surface, and the space around it is the bar's own gap: see
// statusItemInset(). Everything here measures from the bar the view was given, so the gap slider
// moves a client's items and the bar's own marks by the same number.
double StatusItemsView::preferredWidth() const
{
    const double inset = statusItemInset(m_bar);
    double width = 0;
    for (StatusItemSlot *slot : m_slots)
        width += slot->item()->width() + 2 * inset;
    return width;
}

void StatusItemsView::rebuild()
{
    std::vector<StatusItemSlot *> slots;
    if (m_items) {
        for (wm::StatusItem *item : m_items->items()) {
            if (!item->isShown()) {
                item->unplace();
                continue;
            }
            auto it = std::find_if(m_slots.begin(), m_slots.end(),
                                   [item](StatusItemSlot *slot) { return slot->item() == item; });
            StatusItemSlot *slot;
            if (it != m_slots.end()) {
                slot = *it;
                m_slots.erase(it);
            } else {
                slot = addChild<StatusItemSlot>(m_bar, item);
            }
            slot->setChecked(item->isHighlighted());
            slots.push_back(slot);
        }
    }
    for (StatusItemSlot *gone : m_slots) {
        gone->setItem(nullptr);
        gone->setVisible(false);
        std::shared_ptr<ui::View> retired(takeChild(gone));
        core::mainLoop()->post([retired] {});
    }
    m_slots = std::move(slots);
    requestLayout();
    if (onWidthChanged)
        onWidthChanged();
}

void StatusItemsView::barChanged()
{
    for (StatusItemSlot *slot : m_slots) {
        slot->applyInsets();
        slot->barChanged();
    }
    // The row only asks for a layout when a slot's width changed; a new gap changes
    // every slot's width at once without touching any client's surface.
    requestLayout();
    if (onWidthChanged)
        onWidthChanged();
}

void StatusItemsView::layout()
{
    placeItems();
}

void StatusItemsView::placeItems()
{
    const double inset = statusItemInset(m_bar);
    const ui::PointF origin = mapToWindow({0, 0});
    double cursor = origin.x;
    const double height = geometry().height;
    for (StatusItemSlot *slot : m_slots) {
        const double itemX = std::round(cursor + inset);
        const double width = slot->item()->width() + 2 * inset;
        slot->setGeometry({itemX - inset - origin.x, 0, width, height});
        slot->item()->place({int(itemX), int(std::lround(origin.y))});
        cursor = itemX - inset + width;
    }
}

StatusItemSlot::StatusItemSlot(BarContext *bar, wm::StatusItem *item)
    : BarItem(bar)
    , m_item(item)
{
    setName("status-item");
    applyInsets();
}

void StatusItemSlot::applyInsets()
{
    const double inset = statusItemInset(bar());
    setInsets(inset, inset);
}

ui::RectF StatusItemSlot::itemRect() const
{
    if (!m_item)
        return {};
    return {statusItemInset(bar()), 0, double(m_item->width()), geometry().height};
}

} // namespace cutefish::shell
