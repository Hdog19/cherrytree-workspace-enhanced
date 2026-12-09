/*
 * ct_welcome_page.cc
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

#include "ct_welcome_page.h"
#include <glibmm/i18n.h>
#include <functional>

#if GTKMM_MAJOR_VERSION < 4

CtWelcomePage::CtWelcomePage()
{
    set_orientation(Gtk::ORIENTATION_VERTICAL);
    set_spacing(10);
    set_margin_start(48);
    set_margin_end(48);
    set_margin_top(36);
    set_margin_bottom(24);
    get_style_context()->add_class("ct-welcome");

    auto* pTitle = Gtk::manage(new Gtk::Label{});
    pTitle->set_markup("<span size='xx-large' weight='bold'>CherryTree</span>");
    pTitle->set_xalign(0.0);
    pack_start(*pTitle, false, false);

    auto* pSubtitle = Gtk::manage(new Gtk::Label{"打开最近的文档，或新建 / 打开其他文档。"});
    pSubtitle->set_xalign(0.0);
    pSubtitle->get_style_context()->add_class("dim-label");
    pack_start(*pSubtitle, false, false);

    auto* pButtons = Gtk::manage(new Gtk::Box{Gtk::ORIENTATION_HORIZONTAL, 8});
    pButtons->set_margin_top(6);
    auto add_button = [pButtons](const char* label, const std::function<void()>& on_click) {
        auto* pBtn = Gtk::manage(new Gtk::Button{label});
        pBtn->signal_clicked().connect(on_click);
        pButtons->pack_start(*pBtn, false, false);
    };
    add_button("新建文档", [this]() { signal_new_doc.emit(); });
    add_button("打开文件", [this]() { signal_open_file.emit(); });
    add_button("打开文件夹", [this]() { signal_open_folder.emit(); });
    pack_start(*pButtons, false, false);

    auto* pRecentHeader = Gtk::manage(new Gtk::Box{Gtk::ORIENTATION_HORIZONTAL, 6});
    pRecentHeader->set_margin_top(18);
    auto* pRecentLabel = Gtk::manage(new Gtk::Label{"最近的文档"});
    pRecentLabel->set_xalign(0.0);
    _pRemoveButton = Gtk::manage(new Gtk::Button{"从列表中移除"});
    _pRemoveButton->set_tooltip_text("从最近文档列表中移除选中项（不会删除文件）");
    _pRemoveButton->set_sensitive(false);
    _pRemoveButton->signal_clicked().connect([this]() { _on_remove_recent(); });
    pRecentHeader->pack_start(*pRecentLabel, false, false, 0);
    pRecentHeader->pack_start(*_pRemoveButton, false, false, 0);
    pack_start(*pRecentHeader, false, false);

    _model = Gtk::ListStore::create(_columns);
    _pView = Gtk::manage(new Gtk::TreeView{_model});
    _pView->set_headers_visible(true);
    _pView->append_column(_("名称"), _columns._name);
    _pView->append_column(_("路径"), _columns._path);
    _pView->get_selection()->set_mode(Gtk::SELECTION_SINGLE);
    _pView->get_selection()->signal_changed().connect([this]() {
        const bool has_selection = static_cast<bool>(_pView->get_selection()->get_selected());
        _pRemoveButton->set_sensitive(has_selection);
    });
    _pView->signal_row_activated().connect(
        [this](const Gtk::TreeModel::Path& path, Gtk::TreeViewColumn*) {
            auto iter = _model->get_iter(path);
            if (iter) {
                const Glib::ustring filepath = (*iter)[_columns._path];
                signal_open_recent.emit(filepath.raw());
            }
        });

    _pScroll = Gtk::manage(new Gtk::ScrolledWindow{});
    _pScroll->set_policy(Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);
    _pScroll->set_shadow_type(Gtk::SHADOW_NONE);
    _pScroll->set_size_request(-1, 220);
    _pScroll->add(*_pView);
    pack_start(*_pScroll, true, true);

    _pEmptyLabel = Gtk::manage(new Gtk::Label{"暂无最近打开的文档"});
    _pEmptyLabel->set_xalign(0.0);
    _pEmptyLabel->set_margin_top(12);
    _pEmptyLabel->get_style_context()->add_class("dim-label");
    pack_start(*_pEmptyLabel, false, false);
}

void CtWelcomePage::set_recent_docs(const CtRecentDocsFilepaths& recentDocs)
{
    _model->clear();
    for (const fs::path& filepath : recentDocs) {
        Gtk::TreeRow row = *_model->append();
        const std::string filepath_str = filepath.string();
        row[_columns._name] = Glib::path_get_basename(filepath_str);
        row[_columns._path] = filepath_str;
    }
    if (not _model->children().empty()) {
        _pView->get_selection()->select(_model->children().begin());
    }
    _update_list_state();
}

void CtWelcomePage::_update_list_state()
{
    const bool has_rows = not _model->children().empty();
    _pScroll->set_visible(has_rows);
    _pEmptyLabel->set_visible(not has_rows);
    const bool has_selection = static_cast<bool>(_pView->get_selection()->get_selected());
    _pRemoveButton->set_sensitive(has_rows and has_selection);
}

void CtWelcomePage::_on_remove_recent()
{
    Gtk::TreeModel::iterator iter = _pView->get_selection()->get_selected();
    if (not iter) {
        // nothing explicitly selected: fall back to the first entry
        if (_model->children().empty()) {
            return;
        }
        iter = _model->children().begin();
    }
    const Glib::ustring filepath = (*iter)[_columns._path];
    _model->erase(iter);
    signal_remove_recent.emit(filepath.raw());
    _update_list_state();
}

#else /* GTKMM_MAJOR_VERSION >= 4 */

CtWelcomePage::CtWelcomePage()
{
    set_orientation(Gtk::Orientation::VERTICAL);
    set_spacing(10);
    auto* pTitle = Gtk::manage(new Gtk::Label{"CherryTree"});
    append(*pTitle);
}

void CtWelcomePage::set_recent_docs(const CtRecentDocsFilepaths&) {}
void CtWelcomePage::_update_list_state() {}
void CtWelcomePage::_on_remove_recent() {}

#endif /* GTKMM_MAJOR_VERSION */
