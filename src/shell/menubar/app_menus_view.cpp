// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/menubar/app_menus_view.h"

#include <optional>

#include "core/main_loop.h"
#include "shell/shell.h"
#include "shell/shell_style.h"
#include "shell/menubar/bar_item.h"
#include "shell/menubar/menu_bar.h"
#include "ui/branding.h"
#include "ui/menu.h"
#include "ui/window.h"

namespace cutefish::shell {

class AppMenusView::Entry final : public BarItem
{
public:
    Entry(BarContext *bar, const AppMenusModel::Row &row)
        : BarItem(bar)
        , m_row(row)
    {
        if (row.kind == AppMenusModel::Kind::Brand) {
            setGlyphWidth(MenuBarMetrics::kBrandIconSize);
            m_mark = addChild<BarIcon>();
        } else {
            m_label = addChild<BarLabel>();
            m_label->setText(row.title);
        }
        applyInsets();
        updateLook();
    }

    const AppMenusModel::Row &row() const { return m_row; }

    // The cell is the bar's own width for this ink at the gap the bar is drawing, which
    // is why the titles on the left of the bar spread by the same number as the marks on
    // the right rather than keeping a constant of their own.
    double preferredWidth() const
    {
        if (m_mark)
            return MenuBarMetrics::brandCellWidth(bar()->iconGap());
        return MenuBarMetrics::textCellWidth(m_label->sizeHint().width, bar()->iconGap());
    }

    // The Bloom file being drawn, empty until the bar's ground is known.
    const std::string &markSource() const { return m_source; }

    // Equal insets for the mark, so it is centred in the cell and lands one edge margin
    // from the window's edge wherever the bar starts at x = 0. The share of the cell's gap
    // that lies inside the plate is the bar's own, so the Bloom keeps the same rhythm as
    // the marks at the bar's other end when the gap slider moves - at the shipped gap it
    // is the shipped 6 again. This is applied whenever the bar's look is applied rather
    // than once at construction, because the gap is one of the things that look is made of
    // and an entry outlives the number it was built with.
    void applyInsets()
    {
        if (m_mark) {
            const double spacing = MenuBarMetrics::cellSpacing(bar()->iconGap());
            setInsets(spacing, spacing);
        } else {
            setInsets(MenuBarMetrics::trailingInset(), MenuBarMetrics::trailingInset());
        }
    }

    void updateLook()
    {
        applyInsets();
        if (m_mark) {
            // The ink is the master's own, so nothing here recolors the Bloom: the
            // only decision is which of the two inked files the ground asks for.
            m_source = ui::branding::markFile(bar()->lightContents(), ui::branding::Variant::Micro);
            m_mark->setSource(m_source);
            m_mark->setDropShadow(bar()->lightContents());
        }
        if (m_label) {
            if (m_row.kind == AppMenusModel::Kind::Application)
                m_label->setWeight(bar()->lightContents()
                                       ? MenuBarMetrics::kApplicationWeightOnDarkGround
                                       : MenuBarMetrics::kApplicationWeightOnLightGround);
            m_label->setTextColor(bar()->menuTextColor());
            m_label->setDropShadow(bar()->lightContents());
        }
        barChanged();
    }

protected:
    void layout() override
    {
        if (m_mark)
            m_mark->setGeometry(centred({MenuBarMetrics::kBrandIconSize, MenuBarMetrics::kBrandIconSize}));
        if (m_label)
            m_label->setGeometry(centred(m_label->sizeHint()));
    }

private:
    const AppMenusModel::Row m_row;
    BarLabel *m_label = nullptr;
    BarIcon *m_mark = nullptr;
    std::string m_source;
};

AppMenusView::AppMenusView(Shell *shell, MenuBarAppMenusHost host)
    : m_host(std::move(host))
{
    setName("app-menus-view");
    MenuBar *menuBar = m_host.menuBar;
    m_model = std::make_unique<AppMenusModel>(shell, menuBar ? &menuBar->appMenuRegistrar() : nullptr,
                                              menuBar ? &menuBar->powerActions() : nullptr);

    m_subscriptions.push_back(m_model->switched.connect([this] {
        endFlash();
        if (m_currentIndex > 0)
            close();
    }));
    m_subscriptions.push_back(m_model->rowsChanged.connect([this] { rebuildEntries(); }));
    m_subscriptions.push_back(
            m_model->activationRequested.connect([this](size_t row) { open(int(row), true); }));
    m_subscriptions.push_back(m_model->menuClosed.connect([this] { onMenuClosed(); }));
    m_subscriptions.push_back(m_model->keyActivated.connect([this](size_t row) { flash(row); }));
    m_subscriptions.push_back(m_model->keyReleased.connect([this] { endFlash(); }));

    rebuildEntries();
}

AppMenusView::~AppMenusView()
{
    m_subscriptions.clear();
    m_switching = true;
    if (m_openMenu)
        m_openMenu->close();
    m_openMenu = nullptr;
    m_model.reset();
}

BarItem *AppMenusView::entry(size_t index) const
{
    return index < m_entries.size() ? m_entries[index] : nullptr;
}

std::string AppMenusView::brandSource() const
{
    return m_entries.empty() ? std::string() : m_entries.front()->markSource();
}

void AppMenusView::barChanged()
{
    for (Entry *entry : m_entries)
        entry->updateLook();
    requestLayout();
}

void AppMenusView::rebuildEntries()
{
    const std::vector<AppMenusModel::Row> &rows = m_model->rows();

    size_t keep = 0;
    while (keep < m_entries.size() && keep < rows.size() && m_entries[keep]->row() == rows[keep]
           && rows[keep].kind == AppMenusModel::Kind::Brand)
        ++keep;
    while (m_entries.size() > keep) {
        Entry *entry = m_entries.back();
        m_entries.pop_back();
        std::shared_ptr<ui::View> retired(takeChild(entry));
        // Its own pointer handling may be what is running.
        core::mainLoop()->post([retired] {});
    }
    for (size_t i = keep; i < rows.size(); ++i) {
        Entry *entry = addChild<Entry>(m_host.bar, rows[i]);
        entry->setName(rows[i].kind == AppMenusModel::Kind::Brand ? "brand" : "entry-" + rows[i].title);
        const int index = int(i);
        entry->onClicked = [this, index](const ui::PointerEvent &event) {
            if (event.button != ui::MouseButton::Left)
                return;
            if (m_currentIndex == index) {
                close();
            } else if (m_model->hasMenu(size_t(index))) {
                open(index);
            } else {
                close();
                m_model->trigger(size_t(index));
            }
        };
        entry->onEntered = [this, index] {
            if (m_currentIndex != -1 && m_currentIndex != index)
                open(index);
        };
        m_entries.push_back(entry);
    }

    if (m_currentIndex >= 0) {
        const std::optional<size_t> row =
                m_openMenu && m_openMenu->isOpen() ? m_model->rowOf(m_openMenu) : std::nullopt;
        if (row)
            m_currentIndex = int(*row);
        else
            close();
    }
    m_flashIndex = -1;
    for (size_t i = 0; i < m_entries.size(); ++i)
        m_entries[i]->setChecked(int(i) == m_currentIndex);
    requestLayout();
}

void AppMenusView::flash(size_t row)
{
    // A menu that is open holds the keyboard, so no key equivalent comes
    // from the application meanwhile.
    if (m_currentIndex != -1 || row >= m_entries.size())
        return;
    endFlash();
    m_flashIndex = int(row);
    m_entries[row]->setChecked(true);
}

void AppMenusView::endFlash()
{
    if (m_flashIndex >= 0 && size_t(m_flashIndex) < m_entries.size() && m_flashIndex != m_currentIndex)
        m_entries[size_t(m_flashIndex)]->setChecked(false);
    m_flashIndex = -1;
}

void AppMenusView::layout()
{
    double x = 0;
    const double height = geometry().height;
    for (Entry *entry : m_entries) {
        const double width = entry->preferredWidth();
        entry->setGeometry({x, 0, width, height});
        x += width;
    }
}

void AppMenusView::open(int index, bool keyboard)
{
    if (index < 0 || size_t(index) >= m_entries.size())
        return;
    Entry *entry = m_entries[size_t(index)];
    ui::Window *window = this->window();
    if (!window)
        return;
    ui::Menu *menu = m_model->menuAt(size_t(index));
    if (!menu)
        return;

    if (m_host.closePanels)
        m_host.closePanels();
    if (m_host.closeTrayMenu)
        m_host.closeTrayMenu();

    m_switching = true;
    if (m_openMenu && m_openMenu != menu)
        m_openMenu->close();
    m_switching = false;

    endFlash();
    m_currentIndex = index;
    m_openMenu = menu;
    for (size_t i = 0; i < m_entries.size(); ++i)
        m_entries[i]->setChecked(int(i) == m_currentIndex);

    const ui::PointF at = entry->mapToWindow({entry->leftInset(), entry->geometry().height + MenuBarMetrics::kMenuGap});
    // The bar's corners are one number and this menu is one of the surfaces that number
    // owns. The panels at the bar's other end already take it from the shell's style; a
    // menu at its leading end is drawn by the toolkit, which is asked here, so the row of
    // menus a person opens from the left of the bar and the panels they open from the
    // right are the same shape. Unset, the menu keeps the toolkit's own window radius.
    if (const std::optional<int> radius = menuCornerRadius())
        menu->setCornerRadius(double(*radius));
    menu->setAvailableGeometry(m_host.availableGeometry ? std::optional<ui::RectF>(m_host.availableGeometry())
                                                        : std::nullopt);
    menu->onNavigateLeft = [this] { step(-1); };
    menu->onNavigateRight = [this] { step(1); };
    m_switching = true;
    menu->close();
    m_switching = false;
    // `keyboard` is ignored: no row is lit until a key or the pointer picks
    // one.
    (void)keyboard;
    menu->popupAt(window, at);
    if (!menu->isOpen())
        onMenuClosed();
}

void AppMenusView::close()
{
    ui::Menu *menu = m_openMenu;
    m_currentIndex = -1;
    m_openMenu = nullptr;
    for (Entry *entry : m_entries)
        entry->setChecked(false);
    if (menu) {
        m_switching = true;
        menu->close();
        m_switching = false;
    }
}

void AppMenusView::onMenuClosed()
{
    if (m_switching)
        return;
    if (m_openMenu && m_openMenu->isOpen())
        return;
    close();
}

void AppMenusView::step(int step)
{
    const int count = int(m_entries.size());
    for (int offset = 1; offset < count; ++offset) {
        const int index = ((m_currentIndex + step * offset) % count + count) % count;
        if (m_model->hasMenu(size_t(index))) {
            open(index, true);
            return;
        }
    }
}

} // namespace cutefish::shell
