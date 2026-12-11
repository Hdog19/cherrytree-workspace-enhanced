/*
 * ct_widgets.cc
 *
 * Copyright 2009-2026
 * Giuseppe Penone <giuspen@gmail.com>
 * Evgenii Gurianov <https://github.com/txe>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston,
 * MA 02110-1301, USA.
 */

#include "ct_widgets.h"
#include "ct_main_win.h"
#include <glib/gstdio.h>
#include "ct_app.h"

CtTmp::~CtTmp()
{
    //std::cout << "~CtTmp()" << std::endl;
    for (const auto& currPair : _mapHiddenFiles) {
        if ( Glib::file_test(currPair.second, Glib::FILE_TEST_IS_REGULAR) and
             0 != g_remove(currPair.second) )
        {
            spdlog::error("!! g_remove");
        }
        g_free(currPair.second);
    }
    for (const auto& currPair : _mapHiddenDirs) {
        fs::remove_all(currPair.second);
        g_free(currPair.second);
    }
}

fs::path CtTmp::getHiddenDirPath(const fs::path& visiblePath)
{
    if (not _mapHiddenDirs.count(visiblePath.string())) {
        _mapHiddenDirs[visiblePath.string()] = g_dir_make_tmp(nullptr, nullptr);
    }
    return _mapHiddenDirs.at(visiblePath.string());
}

fs::path CtTmp::getHiddenFilePath(const fs::path& visiblePath)
{
    if (not _mapHiddenFiles.count(visiblePath.string())) {
        fs::path tempDir = getHiddenDirPath(visiblePath);
        fs::path basename = visiblePath.filename();
        if (basename.extension() == ".ctx") {
            basename = basename.stem();
            basename += ".ctb";
        }
        else if (basename.extension() == ".ctz") {
            basename = basename.stem();
            basename += ".ctd";
        }
        _mapHiddenFiles[visiblePath.string()] = g_build_filename(tempDir.c_str(), basename.c_str(), nullptr);
    }
    return _mapHiddenFiles.at(visiblePath.string());
}

const double CtTextView::TEXT_SCROLL_MARGIN{0.1}; // margin as a [0.0,0.5] fraction of screen size

CtAnchoredWidget::CtAnchoredWidget(CtMainWin* pCtMainWin, const int charOffset, const std::string& justification)
 : _pCtMainWin{pCtMainWin}
 , _pCtConfig{pCtMainWin->get_ct_config()}
 , _charOffset{charOffset}
 , _justification{justification}
{
#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
    _frame.set_shadow_type(Gtk::ShadowType::SHADOW_NONE);
    signal_button_press_event().connect([this](GdkEventButton* /*pEvent*/){
        _pCtMainWin->curr_buffer()->place_cursor(_pCtMainWin->curr_buffer()->get_iter_at_child_anchor(_rTextChildAnchor));
        return true; // we need to block this or the focus will go to the text buffer below
    });
    add(_frame);
#else
    auto click = Gtk::GestureClick::create();
    click->signal_pressed().connect([this](int /*n_press*/, double /*x*/, double /*y*/){
        _pCtMainWin->curr_buffer()->place_cursor(_pCtMainWin->curr_buffer()->get_iter_at_child_anchor(_rTextChildAnchor));
    });
    add_controller(click);
    set_child(_frame);
#endif
}

CtAnchoredWidget::~CtAnchoredWidget()
{
    _idleWrapModeConnection.disconnect();
}

void CtAnchoredWidget::updateJustification(const Gtk::TextIter& textIter)
{
    updateJustification(CtTextIterUtil::get_text_iter_alignment(textIter, _pCtMainWin));
}

void CtAnchoredWidget::set_hidden(const bool hidden)
{
    _hidden = hidden;
    set_visible(!hidden);
}

void CtAnchoredWidget::insertInTextBuffer(Glib::RefPtr<Gtk::TextBuffer> pTextBuffer)
{
    _rTextChildAnchor = pTextBuffer->create_child_anchor(pTextBuffer->get_iter_at_offset(_charOffset));
    if (not _justification.empty()) {
        Gtk::TextIter textIterStart = pTextBuffer->get_iter_at_child_anchor(_rTextChildAnchor);
        Gtk::TextIter textIterEnd = textIterStart;
        textIterEnd.forward_char();
        Glib::ustring tagName = _pCtMainWin->get_text_tag_name_exist_or_create(CtConst::TAG_JUSTIFICATION, _justification);
        pTextBuffer->apply_tag_by_name(tagName, textIterStart, textIterEnd);
        std::optional<Glib::ustring> optTag = CtTextIterUtil::iter_get_tag_startingwith(textIterStart, CtConst::TAG_INVISIBLE_PREFIX);
        if (optTag.has_value()) {
            //spdlog::debug("{}", optTag.value().c_str());
            set_hidden(true);
        }
    }
}

void CtAnchoredWidget::_on_frame_size_allocate(Gtk::Allocation& allocation)
{
    if (allocation == _lastAllocation) {
        return;
    }
    const bool needWorkaround = _lastAllocation.get_height() != allocation.get_height();
    _lastAllocation = allocation;
    if (not needWorkaround) {
        return;
    }
    _idleWrapModeConnection.disconnect();
    CtMainWin* pCtMainWin = _pCtMainWin;
    _idleWrapModeConnection = Glib::signal_idle().connect([pCtMainWin](){
        CtTextView& textView = pCtMainWin->get_text_view();
        CtConfig* pCtConfig = pCtMainWin->get_ct_config();
#if GTKMM_MAJOR_VERSION >= 4
        textView.mm().set_wrap_mode(pCtConfig->lineWrapping ? Gtk::WrapMode::NONE : Gtk::WrapMode::WORD_CHAR);
        textView.mm().set_wrap_mode(pCtConfig->lineWrapping ? Gtk::WrapMode::WORD_CHAR : Gtk::WrapMode::NONE);
#else
        textView.mm().set_wrap_mode(pCtConfig->lineWrapping ? Gtk::WrapMode::WRAP_NONE : Gtk::WrapMode::WRAP_WORD_CHAR);
        textView.mm().set_wrap_mode(pCtConfig->lineWrapping ? Gtk::WrapMode::WRAP_WORD_CHAR : Gtk::WrapMode::WRAP_NONE);
#endif
        return false;
    });
}

CtTreeView::CtTreeView(CtConfig* pCtConfig)
 : _pCtConfig{pCtConfig}
{
    set_headers_visible(false);
    set_enable_search(false);
    // no tooltip on tree rows: hover shading is the only mouse-over feedback here
#if GTKMM_MAJOR_VERSION < 4
    // explorer-like mouse-over shading: track the row under the cursor and repaint
    add_events(Gdk::ENTER_NOTIFY_MASK | Gdk::LEAVE_NOTIFY_MASK);
    signal_motion_notify_event().connect([this](GdkEventMotion* pEvent) {
        Gtk::TreeModel::Path path;
        Gtk::TreeViewColumn* pColumn{nullptr};
        int cellX{0}, cellY{0};
        const bool has = get_path_at_pos((int)pEvent->x, (int)pEvent->y, path, pColumn, cellX, cellY);
        const bool changed = (has != _hoverValid) or (has and path != _hoverPath);
        _hoverValid = has;
        if (has) {
            _hoverPath = path;
        }
        if (changed) {
            queue_draw();
        }
        return false;
    });
    signal_leave_notify_event().connect([this](GdkEventCrossing*) {
        if (_hoverValid) {
            _hoverValid = false;
            queue_draw();
        }
        return false;
    });
#endif
}

int CtTreeView::folder_icon_x(int cellX)
{
    return cellX + SPACER_WIDTH;
}

int CtTreeView::cross_x(int cellX)
{
    return cellX + SPACER_WIDTH - CROSS_OFFSET;
}

#if GTKMM_MAJOR_VERSION < 4
bool CtTreeView::on_draw(const Cairo::RefPtr<Cairo::Context>& cr)
{
    const bool drawn = Gtk::TreeView::on_draw(cr);
    _draw_tree_lines(cr);
    return drawn;
}

void CtTreeView::_draw_tree_lines(const Cairo::RefPtr<Cairo::Context>& cr)
{
    Gtk::TreePath firstPath, lastPath;
    if (not get_visible_range(firstPath, lastPath) or
        gtk_tree_path_get_depth(firstPath.gobj()) <= 0 or
        gtk_tree_path_get_depth(lastPath.gobj()) <= 0) {
        return;
    }
    auto pCol = get_column(CtTreeView::TITLE_COL_NUM);
    if (not pCol) {
        return;
    }
    int binX{0}, binY{0};
    auto binWin = get_bin_window();
    if (binWin) {
        binWin->get_position(binX, binY);
    }

    cr->save();
    cr->set_line_width(1.0);
    cr->set_source_rgba(0.42, 0.44, 0.48, 0.95);

    GtkTreeModel* model = get_model()->gobj();
    Gtk::TreePath path = firstPath;
    while (gtk_tree_path_compare(path.gobj(), lastPath.gobj()) <= 0) {
        GtkTreeIter rowIter;
        const bool rowValid = gtk_tree_path_get_depth(path.gobj()) > 0 and
                              FALSE != gtk_tree_model_get_iter(model, &rowIter, path.gobj());
        if (rowValid) {
            Gdk::Rectangle area;
            get_background_area(path, *pCol, area);
            if (area.get_height() > 0) {
                gint* indices = gtk_tree_path_get_indices(path.gobj());
                const int depth = gtk_tree_path_get_depth(path.gobj());
                const double y0 = area.get_y() + binY;
                const double y1 = y0 + area.get_height();
                const double cy = y0 + area.get_height() / 2.0;
                const int cellX = area.get_x();
                const double baseX = cellX - depth * LEVEL_INDENT;
                const double crossX = cross_x(cellX);

                // vertical trunks: the virtual root (level 0) always, ancestor
                // trunks only while later siblings still follow below
                for (int level = 0; level <= depth; ++level) {
                    bool draw = (level == 0);
                    if (not draw) {
                        GtkTreePath* ancestor = gtk_tree_path_new();
                        for (int i = 0; i < level; ++i) {
                            gtk_tree_path_append_index(ancestor, indices[i]);
                        }
                        GtkTreePath* parent = gtk_tree_path_copy(ancestor);
                        if (gtk_tree_path_up(parent)) {
                            GtkTreeIter parentIter;
                            if (gtk_tree_model_get_iter(model, &parentIter, parent)) {
                                const gint n = gtk_tree_model_iter_n_children(model, &parentIter);
                                draw = indices[level - 1] < n - 1;
                            }
                        }
                        gtk_tree_path_free(parent);
                        gtk_tree_path_free(ancestor);
                    }
                    if (draw) {
                        const double x = baseX + level * LEVEL_INDENT + 0.5;
                        cr->move_to(x, y0);
                        cr->line_to(x, y1);
                        cr->stroke();
                    }
                }

                const double fromX = cellX;
                GtkTreeIter childIter;
                const bool hasChildren = FALSE != gtk_tree_model_iter_children(model, &childIter, &rowIter);
                cr->move_to(fromX, cy + 0.5);
                cr->line_to(hasChildren ? crossX - CROSS_RADIUS : crossX + CROSS_RADIUS, cy + 0.5);
                cr->stroke();

                if (hasChildren) {
                    const double pi = 3.14159265358979323846;
                    cr->arc(crossX, cy, CROSS_RADIUS, 0, 2 * pi);
                    cr->set_source_rgba(0.98, 0.98, 0.98, 1.0);
                    cr->fill();
                    cr->set_source_rgba(0.32, 0.35, 0.40, 1.0);
                    cr->arc(crossX, cy, CROSS_RADIUS, 0, 2 * pi);
                    cr->stroke();
                    cr->move_to(crossX - 3.5, cy);
                    cr->line_to(crossX + 3.5, cy);
                    if (not row_expanded(path)) {
                        cr->move_to(crossX, cy - 3.5);
                        cr->line_to(crossX, cy + 3.5);
                    }
                    cr->stroke();
                    cr->set_source_rgba(0.42, 0.44, 0.48, 0.95);
                }
            }
        }
        path.next();
        if (gtk_tree_path_get_depth(path.gobj()) <= 0) {
            break;
        }
    }
    cr->restore();
}
#endif

void CtTreeView::apply_hover_shading(Gtk::CellRenderer* pCell, const Gtk::TreeModel::iterator& iter)
{
    bool highlight = false;
    if (_hoverValid and iter) {
        const Gtk::TreeModel::Path path = get_model()->get_path(iter);
        highlight = (path == _hoverPath) and not get_selection()->is_selected(path);
    }
    if (highlight) {
        // a soft translucent shadow, same as the workspace views
        static const Gdk::RGBA hoverColor = Gdk::RGBA{"rgba(0,0,0,0.08)"};
        pCell->property_cell_background_set() = true;
        pCell->property_cell_background_rgba() = hoverColor;
    }
    else {
        pCell->property_cell_background_set() = false;
    }
}

void CtTreeView::set_tooltips_enable(const bool /*on*/)
{
    // kept for the preferences dialog but tree row tooltips stay off
    set_has_tooltip(false);
}

bool CtTreeView::_on_query_tooltip(int x, int y, bool keyboard_tooltip, const Glib::RefPtr<Gtk::Tooltip>& tooltip)
{
    // gtk_tree_view_set_tooltip_context converts widget coords to bin-window coords,
    // retrieves the path/iter under the pointer and returns FALSE when there is none.
    GtkTreeModel* pModel = nullptr;
    GtkTreePath* pPath = nullptr;
    GtkTreeIter treeIter;
    if (not gtk_tree_view_get_tooltip_context(gobj(), &x, &y, keyboard_tooltip,
                                              &pModel, &pPath, &treeIter)) {
        return false;
    }

    gchar* pNodeName = nullptr;
    gtk_tree_model_get(pModel, &treeIter, 1 /* colNodeName */, &pNodeName, -1);
    if (nullptr == pNodeName) {
        gtk_tree_path_free(pPath);
        return false;
    }

    tooltip->set_text(pNodeName);
    g_free(pNodeName);
    // Anchor the tooltip to the specific row so GTK re-triggers it when the row changes.
    gtk_tree_view_set_tooltip_row(gobj(), tooltip->gobj(), pPath);
    gtk_tree_path_free(pPath);
    return true;
}

void CtTreeView::set_cursor_safe(const Gtk::TreeModel::iterator& treeIter)
{
    Gtk::TreeRow row = *treeIter;
    Gtk::TreeModel::iterator iterParent = row.parent();
    if (iterParent) {
        expand_to_path(get_model()->get_path(iterParent));
    }
    set_cursor(get_model()->get_path(treeIter));
}

void CtTreeView::set_tree_node_name_wrap_width(const bool wrap_enabled, const int wrap_width)
{
    Gtk::TreeViewColumn* pTVCol0 = get_column(CtTreeView::TITLE_COL_NUM);
    std::vector<Gtk::CellRenderer*> cellRenderers0 = pTVCol0->get_cells();
    if (cellRenderers0.size() > CtTreeView::TEXT_CELL_NUM) {
        Gtk::CellRendererText *pCellRendererText =
            dynamic_cast<Gtk::CellRendererText*>(cellRenderers0[CtTreeView::TEXT_CELL_NUM]);
        if (pCellRendererText) {
#if GTKMM_MAJOR_VERSION >= 4
            pCellRendererText->property_wrap_mode().set_value(Pango::WrapMode::CHAR);
#else
            pCellRendererText->property_wrap_mode().set_value(Pango::WRAP_CHAR);
#endif
            pCellRendererText->property_wrap_width().set_value(wrap_enabled ? wrap_width : -1);
        }
    }
}

#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
CtStatusIcon::CtStatusIcon(CtApp& ctApp, CtConfig* pCtConfig)
 : _ctApp{ctApp}
 , _pCtConfig{pCtConfig}
{
}
#endif /* GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED) */

#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
Gtk::StatusIcon* CtStatusIcon::get()
{
    if (not _rStatusIcon) {
        _rStatusIcon = Gtk::StatusIcon::create(CtConst::APP_NAME);
        _rStatusIcon->set_title(CtConst::APP_NAME);
        _rStatusIcon->set_tooltip_markup(_("CherryTree Hierarchical Note Taking"));
        _rStatusIcon->signal_button_press_event().connect([&](GdkEventButton* event) {
            if (event->button == 1) { _ctApp.systray_show_hide_windows(); }
            return false;
        });
        _rStatusIcon->signal_popup_menu().connect([&](guint button, guint32 activate_time){
            if (not _uStatusIconMenu) {
                _uStatusIconMenu = std::make_unique<Gtk::Menu>();
                auto item1 = CtMenu::create_menu_item(_uStatusIconMenu.get(),
                                                      _("Show/Hide _CherryTree"),
                                                      CtConst::APP_NAME,
                                                      _pCtConfig->menusTooltips ? _("Toggle Show/Hide CherryTree") : nullptr);
                item1->signal_activate().connect([&](){ _ctApp.systray_show_hide_windows(); });
                auto item2 = CtMenu::create_menu_item(_uStatusIconMenu.get(),
                                                      _("_Exit CherryTree"),
                                                      "ct_quit-app",
                                                      _pCtConfig->menusTooltips ? _("Exit from CherryTree") : nullptr);
                item2->signal_activate().connect([&](){ _ctApp.close_all_windows(false/*fromKillCallback*/); });
            }
            _uStatusIconMenu->show_all();
            _uStatusIconMenu->popup(button, activate_time);
        });
    }
    return _rStatusIcon.get();
}
#endif /* GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED) */

#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
void CtStatusIcon::ensure_menu_hidden()
{
    if (_uStatusIconMenu) {
        _uStatusIconMenu->hide();
    }
}
#endif /* GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED) */