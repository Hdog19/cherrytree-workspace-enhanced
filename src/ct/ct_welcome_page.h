/*
 * ct_welcome_page.h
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

#pragma once

#include "ct_types.h"
#include "ct_filesystem.h"
#include <gtkmm.h>
#include <string>

// In-window welcome screen (VS Code style), shown in the editor area when no
// document is loaded. It lists the recent documents and lets the user drop
// entries from that list (the files on disk are never touched).
class CtWelcomePage : public Gtk::Box
{
public:
    CtWelcomePage();
    ~CtWelcomePage() override = default;

    void set_recent_docs(const CtRecentDocsFilepaths& recentDocs);

    sigc::signal<void>                        signal_new_doc;
    sigc::signal<void>                        signal_open_file;
    sigc::signal<void>                        signal_open_folder;
    sigc::signal<void, const std::string&>    signal_open_recent;
    sigc::signal<void, const std::string&>    signal_remove_recent;

private:
    class RecentColumns : public Gtk::TreeModel::ColumnRecord
    {
    public:
        RecentColumns() { add(_name); add(_path); }
        Gtk::TreeModelColumn<Glib::ustring> _name;
        Gtk::TreeModelColumn<Glib::ustring> _path;
    };

    void _on_remove_recent();
    void _update_list_state();

    RecentColumns                _columns;
    Glib::RefPtr<Gtk::ListStore> _model;
    Gtk::TreeView*               _pView{nullptr};
    Gtk::Button*                 _pRemoveButton{nullptr};
    Gtk::Label*                  _pEmptyLabel{nullptr};
    Gtk::ScrolledWindow*         _pScroll{nullptr};
};
