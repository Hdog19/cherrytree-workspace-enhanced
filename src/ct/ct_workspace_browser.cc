/*
 * ct_workspace_browser.cc
 *
 * See ct_workspace_browser.h
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#include "ct_workspace_browser.h"
#include "ct_main_win.h"
#include "ct_project_panel.h"
#include "ct_storage_control.h"
#include "ct_filesystem.h"
#include "ct_dialogs.h"
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace stdfs = std::filesystem;

CtWorkspaceBrowser::CtWorkspaceBrowser(CtMainWin* pCtMainWin)
 : Gtk::Box{Gtk::ORIENTATION_VERTICAL}
 , _pCtMainWin{pCtMainWin}
{
    set_spacing(0);


    // list page (explorer-like)
    _rListStore = Gtk::ListStore::create(_columns);
    _listView.set_model(_rListStore);
    Gtk::TreeViewColumn* pIconColumn = Gtk::manage(new Gtk::TreeViewColumn{});
    pIconColumn->pack_start(_columns.colIcon, false);
    // fixed logical size: the pixbuf is rendered at device resolution (HiDPI)
    if (auto* pIconCell = dynamic_cast<Gtk::CellRendererPixbuf*>(pIconColumn->get_first_cell())) {
        pIconCell->set_fixed_size(16, 16);
    }
    _listView.append_column(*pIconColumn);
    _listView.append_column("名称", _columns.colName);
    _listView.get_column(1)->set_expand(true);
    _listView.append_column("大小", _columns.colSize);
    _listView.append_column("类型", _columns.colType);
    _listView.append_column("修改时间", _columns.colMTime);
    _listView.get_column(0)->set_fixed_width(28);
    Gtk::ScrolledWindow* pScrolledList = Gtk::manage(new Gtk::ScrolledWindow{});
    pScrolledList->set_policy(Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);
    _listView.set_has_tooltip(true);
    _listView.signal_query_tooltip().connect(sigc::mem_fun(*this, &CtWorkspaceBrowser::_on_list_query_tooltip));
    _listView.signal_cursor_changed().connect(sigc::mem_fun(*this, &CtWorkspaceBrowser::_on_list_cursor_changed));
    _listView.signal_row_activated().connect(sigc::mem_fun(*this, &CtWorkspaceBrowser::_on_list_row_activated));
#if GTKMM_MAJOR_VERSION < 4
    _listView.signal_button_press_event().connect(
        [this](GdkEventButton* pEvent) { return _on_list_button_press(pEvent); }, false);
    _listView.signal_key_press_event().connect(
        [this](GdkEventKey* pEvent) { return _on_list_key_press(pEvent); }, false);
    // mouse-over shading: track the row under the cursor and repaint
    _listView.add_events(Gdk::ENTER_NOTIFY_MASK | Gdk::LEAVE_NOTIFY_MASK);
    _listView.signal_motion_notify_event().connect([this](GdkEventMotion* pEvent) {
        Gtk::TreeModel::Path path;
        Gtk::TreeViewColumn* pColumn{nullptr};
        int cellX{0}, cellY{0};
        const bool has = _listView.get_path_at_pos((int)pEvent->x, (int)pEvent->y, path, pColumn, cellX, cellY);
        const bool changed = (has != _hoverValid) or (has and path != _hoverPath);
        _hoverValid = has;
        if (has) {
            _hoverPath = path;
        }
        if (changed) {
            _listView.queue_draw();
        }
        return false;
    }, false);
    _listView.signal_leave_notify_event().connect([this](GdkEventCrossing*) {
        if (_hoverValid) {
            _hoverValid = false;
            _listView.queue_draw();
        }
        return false;
    }, false);
#endif
    // shade every renderer of every column on the hovered row
    for (Gtk::TreeViewColumn* pColumn : _listView.get_columns()) {
        const auto cells = pColumn->get_cells();
        for (Gtk::CellRenderer* pRenderer : cells) {
            pColumn->set_cell_data_func(*pRenderer,
                [this](Gtk::CellRenderer* pRenderer_, const Gtk::TreeModel::const_iterator& iter) {
                    Gtk::TreeModel::Path path;
                    bool isSelected = false;
                    if (_hoverValid and iter) {
                        path = _rListStore->get_path(iter);
                        isSelected = _listView.get_selection()->is_selected(path);
                    }
                    _hover_paint(pRenderer_, iter, _hoverPath, _hoverValid, isSelected);
                });
        }
    }

    // icons view (large / extra-large, thumbnails for images) sharing the same model;
    // renderers are packed manually so the mouse-over shading can be drawn per item
    _iconView.set_model(_rListStore);
    {
        _pIconPixCell = Gtk::manage(new Gtk::CellRendererPixbuf);
        _iconView.pack_start(*_pIconPixCell, false);
        _iconView.add_attribute(_pIconPixCell->property_pixbuf(), _columns.colIcon);
        _pIconTextCell = Gtk::manage(new Gtk::CellRendererText);
        _pIconTextCell->property_alignment() = Pango::ALIGN_CENTER;
        _pIconTextCell->property_xalign() = 0.5f;
        _pIconTextCell->property_wrap_width() = 96;
        _pIconTextCell->property_wrap_mode() = Pango::WRAP_CHAR;
        _pIconTextCell->property_ellipsize() = Pango::ELLIPSIZE_END;
        _iconView.pack_start(*_pIconTextCell, true);
        _iconView.add_attribute(_pIconTextCell->property_text(), _columns.colName);
    }
    _iconView.set_spacing(4);
    _iconView.set_item_padding(3);
    _iconView.set_item_width(96);
    _iconView.set_has_tooltip(true);
    _iconView.signal_query_tooltip().connect(sigc::mem_fun(*this, &CtWorkspaceBrowser::_on_icon_query_tooltip));
    _iconView.signal_selection_changed().connect(sigc::mem_fun(*this, &CtWorkspaceBrowser::_on_icon_selection_changed));
    _iconView.signal_item_activated().connect(sigc::mem_fun(*this, &CtWorkspaceBrowser::_on_icon_item_activated));
#if GTKMM_MAJOR_VERSION < 4
    _iconView.signal_button_press_event().connect(
        [this](GdkEventButton* pEvent) { return _on_icon_button_press(pEvent); }, false);
    _iconView.signal_key_press_event().connect(
        [this](GdkEventKey* pEvent) { return _on_icon_key_press(pEvent); }, false);
    // mouse-over shading: track the item under the cursor and repaint
    _iconView.add_events(Gdk::ENTER_NOTIFY_MASK | Gdk::LEAVE_NOTIFY_MASK);
    _iconView.signal_motion_notify_event().connect([this](GdkEventMotion* pEvent) {
        const Gtk::TreeModel::Path hitPath = _iconView.get_path_at_pos((int)pEvent->x, (int)pEvent->y);
        const bool changed = ((not hitPath.empty()) != _iconHoverValid)
            or (not hitPath.empty() and hitPath != _iconHoverPath);
        _iconHoverValid = not hitPath.empty();
        if (_iconHoverValid) {
            _iconHoverPath = hitPath;
        }
        if (changed) {
            _iconView.queue_draw();
        }
        return false;
    }, false);
    _iconView.signal_leave_notify_event().connect([this](GdkEventCrossing*) {
        if (_iconHoverValid) {
            _iconHoverValid = false;
            _iconView.queue_draw();
        }
        return false;
    }, false);
#endif
    {
        for (Gtk::CellRenderer* pRenderer : _iconView.get_cells()) {
            _iconView.set_cell_data_func(*pRenderer,
                [this, pRenderer](const Gtk::TreeIter& iter) {
                    _hover_paint(pRenderer, iter, _iconHoverPath, _iconHoverValid, false);
                });
        }
    }
    Gtk::ScrolledWindow* pIconScrolled = Gtk::manage(new Gtk::ScrolledWindow{});
    pIconScrolled->set_policy(Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);

    // properties page
    Gtk::Box* pPropsBox = Gtk::manage(new Gtk::Box{Gtk::ORIENTATION_VERTICAL, 8});
#if GTKMM_MAJOR_VERSION >= 4
    pPropsBox->set_margin_start(16); pPropsBox->set_margin_end(16);
    pPropsBox->set_margin_top(16); pPropsBox->set_margin_bottom(16);
    pPropsBox->append(_propIcon);
    pPropsBox->append(_propName);
    pPropsBox->append(_propRows);
    pPropsBox->append(_propPreview);
#else
    pPropsBox->set_border_width(16);
    pPropsBox->pack_start(_propIcon, Gtk::PACK_SHRINK);
    pPropsBox->pack_start(_propName, Gtk::PACK_SHRINK);
    pPropsBox->pack_start(_propRows, Gtk::PACK_SHRINK);
    pPropsBox->pack_start(_propPreview, Gtk::PACK_SHRINK);
#endif
    _propIcon.set_pixel_size(48);
    _propName.set_halign(Gtk::ALIGN_START);
    _propName.override_font(Pango::FontDescription{"bold 12"});
    _propRows.set_halign(Gtk::ALIGN_START);
    _propRows.set_line_wrap(true);
    Gtk::Box* pButtonBox = Gtk::manage(new Gtk::Box{Gtk::ORIENTATION_HORIZONTAL, 8});
    pButtonBox->pack_start(_openButton, Gtk::PACK_SHRINK);
    pButtonBox->pack_start(_openFolderButton, Gtk::PACK_SHRINK);
    pButtonBox->pack_start(_copyPathButton, Gtk::PACK_SHRINK);
#if GTKMM_MAJOR_VERSION >= 4
    pPropsBox->append(*pButtonBox);
#else
    pPropsBox->pack_start(*pButtonBox, Gtk::PACK_SHRINK);
#endif
    _openButton.set_label("打开");
    _openFolderButton.set_label("打开所在文件夹");
    _copyPathButton.set_label("复制路径");
    _openButton.signal_clicked().connect([this]() {
        if (not _currPath.empty() and not _currIsDir) {
            fs::open_filepath(fs::path{_currPath}, false, _pCtMainWin->get_ct_config());
        }
    });
    _openFolderButton.signal_clicked().connect([this]() {
        if (not _currPath.empty()) {
            const stdfs::path parent = stdfs::path{_currPath}.parent_path();
            if (not parent.empty()) {
                fs::open_folderpath(fs::path{parent.string()}, _pCtMainWin->get_ct_config());
            }
        }
    });
    _copyPathButton.signal_clicked().connect([this]() {
#if GTKMM_MAJOR_VERSION >= 4
        _pCtMainWin->get_clipboard()->set_text(_currPath);
#else
        Gtk::Clipboard::get()->set_text(_currPath);
#endif
    });

#if GTKMM_MAJOR_VERSION >= 4
    pScrolledList->set_child(_listView);
    pIconScrolled->set_child(_iconView);
    _viewStack.append(*pScrolledList);
    _viewStack.append(*pIconScrolled);
    _pages.append(_viewStack);
    _pages.append(*pPropsBox);
    set_child(_pages);
#else
    pScrolledList->add(_listView);
    pIconScrolled->add(_iconView);
    _viewStack.add(*pScrolledList, "details");
    _viewStack.add(*pIconScrolled, "icons");
    _viewStack.set_visible_child("details");
    _pages.add(_viewStack, "list");
    _pages.add(*pPropsBox, "props");
    pack_start(_pages);
    // bottom details strip: view mode buttons on the left, selected entry info on the right
    Gtk::Separator* pDetailsSeparator = Gtk::manage(new Gtk::Separator{});
    pack_start(*pDetailsSeparator, Gtk::PACK_SHRINK);
    auto* pDetailsBox = Gtk::manage(new Gtk::Box{Gtk::ORIENTATION_HORIZONTAL});
    pack_end(*pDetailsBox, Gtk::PACK_SHRINK);
    auto addViewButton = [this, pDetailsBox](const Glib::ustring& label, ViewMode mode, const Glib::ustring& tip) {
        auto* pBtn = Gtk::manage(new Gtk::Button{label});
        pBtn->set_tooltip_text(tip);
        pBtn->set_relief(Gtk::RELIEF_NONE);
        pBtn->set_size_request(-1, 18);
        pBtn->signal_clicked().connect([this, mode]() { _set_view_mode(mode); });
        pDetailsBox->pack_start(*pBtn, false, false, 2);
    };
    addViewButton("详", ViewMode::Details, "详细信息");
    addViewButton("小", ViewMode::SmallIcons, "小图标");
    addViewButton("中", ViewMode::MediumIcons, "中等图标");
    addViewButton("大", ViewMode::LargeIcons, "大图标");
    addViewButton("超大", ViewMode::ExtraLargeIcons, "超大图标");
    pDetailsBox->pack_start(_detailsLabel, true, true, 4);
#endif
#if GTKMM_MAJOR_VERSION >= 4
    append(_detailsLabel);
#endif
    _detailsLabel.set_halign(Gtk::ALIGN_START);
    _detailsLabel.set_ellipsize(Pango::ELLIPSIZE_END);
#if GTKMM_MAJOR_VERSION >= 4
    _detailsLabel.set_margin_start(6); _detailsLabel.set_margin_end(6);
    _detailsLabel.set_margin_top(3); _detailsLabel.set_margin_bottom(3);
#else
    _detailsLabel.set_margin_left(6); _detailsLabel.set_margin_right(6);
    _detailsLabel.set_margin_top(3); _detailsLabel.set_margin_bottom(3);
#endif
    // restore the saved view preset (config is loaded before windows are built)
    const int savedMode = _pCtMainWin->get_ct_config()->workspaceViewMode;
    if (savedMode >= 0 and savedMode <= 4) {
        _viewMode = static_cast<ViewMode>(savedMode);
    }
    _apply_view_to_stack();
}

CtWorkspaceBrowser::~CtWorkspaceBrowser() = default;

void CtWorkspaceBrowser::browse_path(const std::string& path, bool isDir)
{
    _navigate(path, isDir);
}

void CtWorkspaceBrowser::_navigate(const std::string& path, bool isDir)
{
    if (path.empty() or not Glib::file_test(path, Glib::FILE_TEST_EXISTS)) {
        return;
    }
    if (isDir) {
        _fill_dir(path);
    }
    else {
        _fill_props(path);
    }
}

bool CtWorkspaceBrowser::_on_list_query_tooltip(int x, int y, bool keyboard_tooltip,
                                                 const Glib::RefPtr<Gtk::Tooltip>& tooltip)
{
    // query-tooltip uses widget coords while get_path_at_pos uses bin-window coords;
    // this helper converts them and returns the row under the pointer
    GtkTreeModel* pModel = nullptr;
    GtkTreePath* pPath = nullptr;
    GtkTreeIter iter;
    if (not gtk_tree_view_get_tooltip_context(_listView.gobj(), &x, &y, keyboard_tooltip,
                                              &pModel, &pPath, &iter)) {
        return false;
    }
    gboolean isDir = FALSE;
    gchar* pName = nullptr;
    gchar* pType = nullptr;
    gchar* pSize = nullptr;
    gchar* pMTime = nullptr;
    gtk_tree_model_get(pModel, &iter,
                       _columns.colIsDir.index(), &isDir,
                       _columns.colName.index(), &pName,
                       _columns.colType.index(), &pType,
                       _columns.colSize.index(), &pSize,
                       _columns.colMTime.index(), &pMTime,
                       -1);
    Glib::ustring text;
    if (isDir) {
        text = Glib::ustring::compose("文件夹：%1\n类型：%2",
                                      pName ? pName : "", pType ? pType : "");
    }
    else {
        text = Glib::ustring::compose("文件：%1\n类型：%2\n大小：%3\n修改时间：%4",
                                      pName ? pName : "", pType ? pType : "",
                                      pSize ? pSize : "", pMTime ? pMTime : "");
    }
    g_free(pName); g_free(pType); g_free(pSize); g_free(pMTime);
    tooltip->set_text(text);
    gtk_tree_view_set_tooltip_row(_listView.gobj(), tooltip->gobj(), pPath);
    gtk_tree_path_free(pPath);
    return true;
}

bool CtWorkspaceBrowser::_on_icon_query_tooltip(int x, int y, bool keyboard_tooltip,
                                                 const Glib::RefPtr<Gtk::Tooltip>& tooltip)
{
    GtkTreeModel* pModel = nullptr;
    GtkTreePath* pPath = nullptr;
    GtkTreeIter iter;
    if (not gtk_icon_view_get_tooltip_context(_iconView.gobj(), &x, &y, keyboard_tooltip,
                                              &pModel, &pPath, &iter)) {
        return false;
    }
    gboolean isDir = FALSE;
    gchar* pName = nullptr;
    gchar* pType = nullptr;
    gchar* pSize = nullptr;
    gchar* pMTime = nullptr;
    gtk_tree_model_get(pModel, &iter,
                       _columns.colIsDir.index(), &isDir,
                       _columns.colName.index(), &pName,
                       _columns.colType.index(), &pType,
                       _columns.colSize.index(), &pSize,
                       _columns.colMTime.index(), &pMTime,
                       -1);
    Glib::ustring text;
    if (isDir) {
        text = Glib::ustring::compose("文件夹：%1\n类型：%2",
                                      pName ? pName : "", pType ? pType : "");
    }
    else {
        text = Glib::ustring::compose("文件：%1\n类型：%2\n大小：%3\n修改时间：%4",
                                      pName ? pName : "", pType ? pType : "",
                                      pSize ? pSize : "", pMTime ? pMTime : "");
    }
    g_free(pName); g_free(pType); g_free(pSize); g_free(pMTime);
    tooltip->set_text(text);
    gtk_icon_view_set_tooltip_item(_iconView.gobj(), tooltip->gobj(), pPath);
    gtk_tree_path_free(pPath);
    return true;
}

void CtWorkspaceBrowser::_fill_dir(const std::string& dirPath)
{
    _currPath = dirPath;
    _currIsDir = true;
    _filling = true;

    _rListStore->clear();
    std::vector<stdfs::directory_entry> entries;
    try {
        for (const stdfs::directory_entry& entry : stdfs::directory_iterator(stdfs::path{dirPath})) {
            entries.push_back(entry);
        }
    }
    catch (const std::exception& e) {
        spdlog::warn("cannot list dir {}: {}", dirPath, e.what());
    }
    std::sort(entries.begin(), entries.end(),
              [](const stdfs::directory_entry& a, const stdfs::directory_entry& b) {
                  const bool aDir = a.is_directory();
                  const bool bDir = b.is_directory();
                  if (aDir != bDir) return aDir; // folders first
                  return a.path().filename() < b.path().filename();
              });
    for (const stdfs::directory_entry& entry : entries) {
        std::error_code ec;
        const bool isDirEntry = entry.is_directory(ec);
        if (not isDirEntry and not entry.is_regular_file(ec)) {
            continue;
        }
        Gtk::TreeModel::Row row = *(_rListStore->append());
        row[_columns.colIcon] = _entry_pixbuf(entry.path().string(), isDirEntry);
        row[_columns.colName] = Glib::path_get_basename(entry.path().string());
        if (isDirEntry) {
            row[_columns.colSize] = "";
        }
        else {
            try {
                row[_columns.colSize] = _format_size(stdfs::file_size(entry.path()));
            }
            catch (...) {
                row[_columns.colSize] = "";
            }
        }
        row[_columns.colType] = _type_name_of(entry.path().string(), isDirEntry);
        row[_columns.colMTime] = _get_mtime_str(entry.path().string());
        row[_columns.colPath] = entry.path().string();
        row[_columns.colIsDir] = isDirEntry;
    }

    _filling = false;
    _apply_view_to_stack();
}

void CtWorkspaceBrowser::_fill_props(const std::string& filePath)
{
    _currPath = filePath;
    _currIsDir = false;
    const stdfs::path fpath{filePath};

    _propIcon.set(_get_icon(filePath, false, 48));
    _propName.set_text(Glib::path_get_basename(filePath));

    Glib::ustring props;
    props += Glib::ustring::compose("路径：%1\n", filePath);
    props += Glib::ustring::compose("类型：%1\n", _type_name_of(filePath, false));
    try {
        props += Glib::ustring::compose("大小：%1\n", _format_size(stdfs::file_size(fpath)));
    } catch (...) {}
    const Glib::ustring mtimeStr = _get_mtime_str(filePath);
    if (not mtimeStr.empty()) {
        props += Glib::ustring::compose("修改时间：%1\n", mtimeStr);
    }
    try {
        std::error_code ec;
        const auto perms = stdfs::status(fpath, ec).permissions();
        if (not ec) {
            const bool writable = (perms & stdfs::perms::owner_write) != stdfs::perms::none;
            props += Glib::ustring::compose("属性：%1\n", writable ? "可写" : "只读");
        }
    } catch (...) {}
    _propRows.set_text(props);

    // image preview
    if (_is_image(filePath)) {
        try {
            Glib::RefPtr<Gdk::Pixbuf> rPixbuf = Gdk::Pixbuf::create_from_file(filePath);
            const int w = rPixbuf->get_width(), h = rPixbuf->get_height();
            const int maxSize = 320;
            if (w > maxSize or h > maxSize) {
                const double scale = std::min((double)maxSize / w, (double)maxSize / h);
                rPixbuf = rPixbuf->scale_simple((int)(w * scale), (int)(h * scale), Gdk::INTERP_BILINEAR);
            }
            _propPreview.set(rPixbuf);
        }
        catch (...) {
            _propPreview.clear();
        }
    }
    else {
        _propPreview.clear();
    }


    _pages.set_visible_child("props");
}

void CtWorkspaceBrowser::_on_list_cursor_changed()
{
    if (_filling) {
        return;
    }
    Gtk::TreeModel::Path path;
    Gtk::TreeViewColumn* pColumn{nullptr};
    _listView.get_cursor(path, pColumn);
    if (not path) {
        _clear_details();
        return;
    }
    Gtk::TreeModel::iterator iter = _rListStore->get_iter(path);
    if (not iter) {
        _clear_details();
        return;
    }
    // explorer-like: selection only, info shown in the bottom strip; the view does not change
    _show_details(*iter);
}

bool CtWorkspaceBrowser::_on_list_button_press(GdkEventButton* pEvent)
{
    Gtk::TreeModel::Path path;
    Gtk::TreeViewColumn* pColumn{nullptr};
    int cellX{0}, cellY{0};
    const bool hitRow = _listView.get_path_at_pos((int)pEvent->x, (int)pEvent->y, path, pColumn, cellX, cellY);
    if (pEvent->type == GDK_BUTTON_PRESS and 1 == pEvent->button and not hitRow) {
        // clicking the blank area only clears the selection (explorer-like)
        _listView.get_selection()->unselect_all();
        _clear_details();
        return false;
    }
    if (pEvent->type == GDK_BUTTON_PRESS and 3 == pEvent->button) {
        std::vector<std::string> selPaths;
        if (hitRow) {
            _listView.set_cursor(path);
            // right-click must also select the row: the copy/cut actions rely on it
            _listView.get_selection()->select(path);
            if (Gtk::TreeModel::iterator iter = _rListStore->get_iter(path)) {
                Gtk::TreeModel::Row row = *iter;
                if (not ((std::string)row[_columns.colPath]).empty()) {
                    selPaths.push_back(row[_columns.colPath]);
                }
            }
        }
        else {
            _listView.get_selection()->unselect_all();
            _clear_details();
        }
        _show_list_menu(pEvent, selPaths);
        return true;
    }
    return false;
}

bool CtWorkspaceBrowser::_on_list_key_press(GdkEventKey* pEvent)
{
    return _handle_key_press(pEvent, _list_sel_paths());
}

bool CtWorkspaceBrowser::_on_icon_key_press(GdkEventKey* pEvent)
{
    return _handle_key_press(pEvent, _icon_sel_paths());
}

bool CtWorkspaceBrowser::_handle_key_press(GdkEventKey* pEvent, const std::vector<std::string>& selPaths)
{
    const guint keyval = pEvent->keyval;
    const guint state = pEvent->state & (GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK);
    if (keyval == GDK_KEY_F2) {
        if (selPaths.size() == 1) {
            rename_path(selPaths[0]);
        }
        return true;
    }
    if (keyval == GDK_KEY_Delete) {
        delete_paths(selPaths);
        return true;
    }
    if (state == GDK_CONTROL_MASK and keyval == GDK_KEY_c) {
        if (not selPaths.empty()) set_file_clipboard(selPaths, false);
        return true;
    }
    if (state == GDK_CONTROL_MASK and keyval == GDK_KEY_x) {
        if (not selPaths.empty()) set_file_clipboard(selPaths, true);
        return true;
    }
    if (state == GDK_CONTROL_MASK and keyval == GDK_KEY_v) { paste_into(_currPath); return true; }
    return false;
}

std::vector<std::string> CtWorkspaceBrowser::_list_sel_paths()
{
    std::vector<std::string> paths;
    for (const auto& row : _listView.get_selection()->get_selected_rows()) {
        if (Gtk::TreeModel::iterator iter = _rListStore->get_iter(row)) {
            paths.push_back((*iter)[_columns.colPath]);
        }
    }
    return paths;
}

std::vector<std::string> CtWorkspaceBrowser::_icon_sel_paths()
{
    std::vector<std::string> paths;
    for (const Gtk::TreeModel::Path& treePath : _iconView.get_selected_items()) {
        if (Gtk::TreeModel::iterator iter = _rListStore->get_iter(treePath)) {
            paths.push_back((*iter)[_columns.colPath]);
        }
    }
    return paths;
}

void CtWorkspaceBrowser::_activate_entry(const std::string& entryPath, bool isDir)
{
    if (entryPath.empty()) {
        return;
    }
    if (isDir) {
        _navigate(entryPath, true);
    }
    else {
        fs::open_filepath(fs::path{entryPath}, false, _pCtMainWin->get_ct_config());
    }
}

void CtWorkspaceBrowser::_show_details(const Gtk::TreeModel::Row& row)
{
    const Glib::ustring size = row[_columns.colSize];
    const Glib::ustring mtime = row[_columns.colMTime];
    _detailsLabel.set_text(Glib::ustring::compose("%1　类型：%2　大小：%3　修改：%4",
        Glib::ustring{row[_columns.colName]},
        Glib::ustring{row[_columns.colType]},
        size.empty() ? Glib::ustring{"—"} : size,
        mtime.empty() ? Glib::ustring{"—"} : mtime));
}

void CtWorkspaceBrowser::_clear_details()
{
    _detailsLabel.set_text("");
}

// ---- explorer-like view modes -------------------------------------------

void CtWorkspaceBrowser::_hover_paint(Gtk::CellRenderer* pRenderer, const Gtk::TreeModel::const_iterator& iter,
                                      const Gtk::TreeModel::Path& hoverPath, bool hoverValid, bool isSelected)
{
    bool highlight = false;
    if (hoverValid and iter and not isSelected) {
        highlight = (_rListStore->get_path(iter) == hoverPath);
    }
    if (highlight) {
        // explorer-like mouse-over shading (a soft translucent shadow)
        static const Gdk::RGBA hoverColor = Gdk::RGBA{"rgba(0,0,0,0.08)"};
        pRenderer->property_cell_background_set() = true;
        pRenderer->property_cell_background_rgba() = hoverColor;
    }
    else {
        pRenderer->property_cell_background_set() = false;
    }
}

int CtWorkspaceBrowser::_view_icon_size() const
{
    switch (_viewMode) {
        case ViewMode::SmallIcons:      return 40;
        case ViewMode::MediumIcons:     return 64;
        case ViewMode::LargeIcons:      return 112;
        case ViewMode::ExtraLargeIcons: return 192;
        default:                        return 16;
    }
}

void CtWorkspaceBrowser::_set_view_mode(ViewMode mode)
{
    _viewMode = mode;
    _pCtMainWin->get_ct_config()->workspaceViewMode = static_cast<int>(mode);
    _apply_view_to_stack();
    _refresh_current(); // refill the model with icons of the new size
}

// single place that maps the current view mode onto the widget stack and cell sizes
void CtWorkspaceBrowser::_apply_view_to_stack()
{
    _pages.set_visible_child("list");
    if (_viewMode == ViewMode::Details) {
        _viewStack.set_visible_child("details");
        return;
    }
    _viewStack.set_visible_child("icons");
    const int iconSize = _view_icon_size();
    // the caption must not be much wider than the icon, otherwise the small
    // presets look loose: short names sit in a wide empty band
    const int labelWidth = iconSize + 32;
    const int itemWidth = labelWidth + 10;
    if (_pIconPixCell) {
        // portrait cell: thumbnails are fitted into a 3:4 box, so every tile
        // has the same vertical proportions regardless of the source image
        _pIconPixCell->set_fixed_size(iconSize, iconSize * 4 / 3);
    }
    _iconView.set_item_width(itemWidth);
    if (_pIconTextCell) {
        _pIconTextCell->property_wrap_width() = labelWidth;
    }
}

// progressive halving keeps big downscales from aliasing into mush
static Glib::RefPtr<Gdk::Pixbuf> shrink_smooth(const Glib::RefPtr<Gdk::Pixbuf>& src, int dw, int dh)
{
    Glib::RefPtr<Gdk::Pixbuf> cur = src;
    while (cur->get_width() >= dw * 2 and cur->get_height() >= dh * 2) {
        cur = cur->scale_simple(std::max(1, cur->get_width() / 2), std::max(1, cur->get_height() / 2), Gdk::INTERP_HYPER);
    }
    if (cur->get_width() != dw or cur->get_height() != dh) {
        cur = cur->scale_simple(dw, dh, Gdk::INTERP_HYPER);
    }
    return cur;
}

Glib::RefPtr<Gdk::Pixbuf> CtWorkspaceBrowser::_entry_pixbuf(const std::string& path, bool isDir)
{
    const int size = _view_icon_size();
    const int factor = std::max(1, get_scale_factor());
    if (_viewMode == ViewMode::Details) {
        return _get_icon(path, isDir, size, factor);
    }
    // icons view: always produce a portrait tile so the grid stays uniform
    const int boxW = size;
    const int boxH = size * 4 / 3;
    Glib::RefPtr<Gdk::Pixbuf> src;
    if (not isDir and _is_image(path)) {
        src = _load_thumbnail(path, boxW * factor, boxH * factor);
    }
    if (not src) {
        src = _get_icon(path, isDir, size, factor);
    }
    return _fit_portrait(src, boxW * factor, boxH * factor);
}

Glib::RefPtr<Gdk::Pixbuf> CtWorkspaceBrowser::_fit_portrait(const Glib::RefPtr<Gdk::Pixbuf>& src, int boxW, int boxH)
{
    if (not src or boxW <= 0 or boxH <= 0) {
        return src;
    }
    const int sw = src->get_width();
    const int sh = src->get_height();
    if (sw <= 0 or sh <= 0) {
        return src;
    }
    double scale = std::min((double)boxW / sw, (double)boxH / sh);
    if (scale > 2.0) {
        scale = 2.0; // never blow a small icon up into a blurry mess
    }
    const int dw = std::max(1, (int)std::lround(sw * scale));
    const int dh = std::max(1, (int)std::lround(sh * scale));
    Glib::RefPtr<Gdk::Pixbuf> scaled;
    if (dw < sw and dh < sh) {
        scaled = shrink_smooth(src, dw, dh);
    }
    else if (dw != sw or dh != sh) {
        scaled = src->scale_simple(dw, dh, Gdk::INTERP_BILINEAR);
    }
    else {
        scaled = src;
    }
    // opaque white card keeps thumbnails readable on dark themes
    Glib::RefPtr<Gdk::Pixbuf> canvas = Gdk::Pixbuf::create(Gdk::COLORSPACE_RGB, true, 8, boxW, boxH);
    if (not canvas) {
        return scaled;
    }
    canvas->fill(0xffffffff);
    const int ox = (boxW - dw) / 2;
    const int oy = (boxH - dh) / 2;
    scaled->composite(canvas, ox, oy, dw, dh, ox, oy, 1.0, 1.0, Gdk::INTERP_BILINEAR, 255);
    return canvas;
}

Glib::RefPtr<Gdk::Pixbuf> CtWorkspaceBrowser::_load_thumbnail(const std::string& path, int maxW, int maxH)
{
    const int bound = std::max(1, std::max(maxW, maxH) * 2);
    Glib::RefPtr<Gdk::Pixbuf> rPix;
    // GdkPixbuf handles UTF-8 paths on Windows and scales while decoding, so huge
    // screenshots stay cheap to read
    try {
        rPix = Gdk::Pixbuf::create_from_file(path, bound, bound);
    }
    catch (...) {
        rPix.clear();
    }
    if (not rPix) {
        // fallback: manual loader for formats that ignore the size hint
        try {
            std::ifstream ifs{path, std::ios::binary};
            std::string data{std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>()};
            if (not data.empty()) {
                auto loader = Gdk::PixbufLoader::create();
                loader->set_size(bound, bound);
                loader->write(reinterpret_cast<const guint8*>(data.data()), data.size());
                loader->close();
                rPix = loader->get_pixbuf();
            }
        }
        catch (...) {
            rPix.clear();
        }
    }
    return rPix;
}

// ---- icons view events ----------------------------------------------------

void CtWorkspaceBrowser::_on_icon_selection_changed()
{
    if (_filling) {
        return;
    }
    const auto items = _iconView.get_selected_items();
    if (items.empty()) {
        _clear_details();
        return;
    }
    if (Gtk::TreeModel::iterator iter = _rListStore->get_iter(items[0])) {
        _show_details(*iter);
    }
}

void CtWorkspaceBrowser::_on_icon_item_activated(const Gtk::TreeModel::Path& path)
{
    if (Gtk::TreeModel::iterator iter = _rListStore->get_iter(path)) {
        Gtk::TreeModel::Row row = *iter;
        _activate_entry(row[_columns.colPath], row[_columns.colIsDir]);
    }
}

bool CtWorkspaceBrowser::_on_icon_button_press(GdkEventButton* pEvent)
{
    if (pEvent->type == GDK_BUTTON_PRESS and 1 == pEvent->button) {
        // clicking the blank area only clears the selection (explorer-like)
        const Gtk::TreeModel::Path hitPath = _iconView.get_path_at_pos((int)pEvent->x, (int)pEvent->y);
        if (hitPath.empty()) {
            _iconView.unselect_all();
            _clear_details();
        }
        return false;
    }
    if (pEvent->type == GDK_BUTTON_PRESS and 3 == pEvent->button) {
        std::vector<std::string> selPaths;
        const Gtk::TreeModel::Path hitPath = _iconView.get_path_at_pos((int)pEvent->x, (int)pEvent->y);
        if (not hitPath.empty()) {
            const auto selected = _iconView.get_selected_items();
            const bool alreadySelected = std::find(selected.begin(), selected.end(), hitPath) != selected.end();
            if (not alreadySelected) {
                _iconView.unselect_all();
                _iconView.select_path(hitPath);
            }
            selPaths = _icon_sel_paths();
        }
        else {
            _iconView.unselect_all();
            _clear_details();
        }
        _show_list_menu(pEvent, selPaths);
        return true;
    }
    return false;
}

void CtWorkspaceBrowser::_refresh_current()
{
    if (_currIsDir and not _currPath.empty()) {
        _fill_dir(_currPath);
    }
}

void CtWorkspaceBrowser::refresh()
{
    _refresh_current();
    // "refresh" also mirrors folders that were added outside the app (Explorer,
    // git, ...): the whole instance folder is walked so folders on every level
    // get their note node, not only the ones of the folder currently browsed
    if (_pCtMainWin) {
        const std::string root = _pCtMainWin->mirror_root_for_doc();
        if (not root.empty()) {
            // walk the whole instance folder recursively: a folder copied in from
            // the OS becomes a node together with every subfolder inside it
            const int created = _pCtMainWin->mirror_sync_dir_to_nodes(root, true/*recursive*/);
            if (created > 0) {
                spdlog::debug("workspace refresh mirrored {} new node(s) under {}", created, root);
                // a legacy document becomes mirror-managed once the user has
                // refreshed it into alignment; folder renames then follow the tree
                CtProjectPanel* pPanel = _pCtMainWin->get_project_panel();
                if (pPanel and not pPanel->get_mirror_mode()) {
                    pPanel->set_mirror_mode(true);
                }
            }
        }
    }
}

void CtWorkspaceBrowser::_show_list_menu(GdkEventButton* pEvent, const std::vector<std::string>& selPaths)
{
    // One and the same menu for a selected entry and for the blank area:
    // items that need a selection are simply disabled on the blank area.
    Gtk::Menu* pMenu = Gtk::manage(new Gtk::Menu{});
    auto addMenuItem = [pMenu](const char* label, std::function<void()> slot, bool sensitive = true) {
        Gtk::MenuItem* pMenuItem = Gtk::manage(new Gtk::MenuItem{label, true});
        pMenuItem->signal_activate().connect(slot);
        pMenuItem->set_sensitive(sensitive);
        pMenu->append(*pMenuItem);
    };
    auto addSeparator = [pMenu]() {
        Gtk::SeparatorMenuItem* pSep = Gtk::manage(new Gtk::SeparatorMenuItem{});
        pMenu->append(*pSep);
    };

    const bool hasSel = not selPaths.empty();
    const std::string selPath = hasSel ? selPaths[0] : std::string{};
    const bool selIsDir = hasSel and Glib::file_test(selPath, Glib::FILE_TEST_IS_DIR);
    const std::string psDir = hasSel ? (selIsDir ? selPath : stdfs::path{selPath}.parent_path().string())
                                     : _currPath;
    const std::string copyTarget = hasSel ? selPath : _currPath;

    addMenuItem("打开（系统默认程序）", [this, selPath, selIsDir]() {
        if (selIsDir) {
            fs::open_folderpath(fs::path{selPath}, _pCtMainWin->get_ct_config());
        }
        else {
            fs::open_filepath(fs::path{selPath}, false, _pCtMainWin->get_ct_config());
        }
    }, hasSel);
    addMenuItem("在 PowerShell 中打开", [this, psDir]() { open_in_powershell(psDir); });
    addMenuItem("复制路径", [this, copyTarget]() {
        Gtk::Clipboard::get()->set_text(copyTarget);
    });
    addSeparator();
    addMenuItem("新建文件夹", [this]() { new_folder_in(_currPath); });
    addMenuItem("新建文本文件", [this]() { new_file_in(_currPath); });
    addSeparator();
    addMenuItem("剪切", [this, selPaths]() { set_file_clipboard(selPaths, true); }, hasSel);
    addMenuItem("复制", [this, selPaths]() { set_file_clipboard(selPaths, false); }, hasSel);
    // "粘贴" is always present and usable, on nodes and on the blank area alike;
    // paste_into() falls back to files copied in Windows Explorer
    addMenuItem(_clipCut ? "粘贴（剪切）" : "粘贴（复制）",
                [this]() { paste_into(_currPath); });
    addSeparator();
    addMenuItem("重命名（F2）", [this, selPath]() { rename_path(selPath); }, hasSel);
    addMenuItem("删除（Del）", [this, selPaths]() { delete_paths(selPaths); }, hasSel);
    addSeparator();
    addMenuItem("刷新", [this]() { refresh(); });
    // like "close folder" in an IDE: close the whole instance (document + mounted
    // folder) and go back to the welcome page
    const bool hasInstance = _pCtMainWin and not _pCtMainWin->get_ct_storage()->get_file_path().empty();
    addMenuItem("关闭实例", [this]() { _pCtMainWin->close_instance(); }, hasInstance);
    // view modes, like the explorer's View menu
    Gtk::Menu* pViewMenu = Gtk::manage(new Gtk::Menu{});
    auto addViewMode = [this, pViewMenu](const char* label, ViewMode mode) {
        Gtk::CheckMenuItem* pItem = Gtk::manage(new Gtk::CheckMenuItem{label, true});
        pItem->set_draw_as_radio(true);
        pItem->set_active(_viewMode == mode);
        pItem->signal_activate().connect([this, mode]() { _set_view_mode(mode); });
        pViewMenu->append(*pItem);
    };
    addViewMode("详细信息", ViewMode::Details);
    addViewMode("小图标", ViewMode::SmallIcons);
    addViewMode("中等图标", ViewMode::MediumIcons);
    addViewMode("大图标", ViewMode::LargeIcons);
    addViewMode("超大图标", ViewMode::ExtraLargeIcons);
    Gtk::MenuItem* pViewItem = Gtk::manage(new Gtk::MenuItem{"查看", true});
    pViewItem->set_submenu(*pViewMenu);
    pMenu->append(*pViewItem);

    pMenu->show_all();
#if GTKMM_MAJOR_VERSION >= 4
    pMenu->popup();
#else
    pMenu->popup_at_pointer(reinterpret_cast<const GdkEvent*>(pEvent));
#endif
}

void CtWorkspaceBrowser::clear_view()
{
    _currPath.clear();
    _currIsDir = true;
    _rListStore->clear();
    _clear_details();
}

std::string CtWorkspaceBrowser::current_dir() const
{
    if (_currIsDir) {
        return _currPath;
    }
    return _currPath.empty() ? std::string{} : stdfs::path{_currPath}.parent_path().string();
}

void CtWorkspaceBrowser::_refresh_dir_if_current(const std::string& dirPath)
{
    if (dirPath.empty()) {
        return;
    }
    if (_currIsDir and not _currPath.empty() and stdfs::path{_currPath} == stdfs::path{dirPath}) {
        _fill_dir(_currPath);
    }
}

void CtWorkspaceBrowser::set_file_clipboard(const std::vector<std::string>& paths, bool cut)
{
    _clipPaths = paths;
    _clipCut = cut;
}

void CtWorkspaceBrowser::_do_new_folder() { new_folder_in(_currPath); }
void CtWorkspaceBrowser::_do_new_file()   { new_file_in(_currPath); }
void CtWorkspaceBrowser::_do_paste()     { paste_into(_currPath); }
void CtWorkspaceBrowser::_do_rename(const std::string& srcPath) { rename_path(srcPath); }
void CtWorkspaceBrowser::_do_delete(const std::vector<std::string>& paths) { delete_paths(paths); }

void CtWorkspaceBrowser::new_folder_in(const std::string& dirPath)
{
    if (not Glib::file_test(dirPath, Glib::FILE_TEST_IS_DIR)) {
        return;
    }
    const Glib::ustring name = _entry_dialog("新建文件夹", "新建文件夹");
    if (name.empty()) {
        return;
    }
    std::error_code ec;
    const std::string newPath = Glib::build_filename(dirPath, name);
    stdfs::create_directories(stdfs::path{newPath}, ec);
    if (ec) {
        spdlog::warn("cannot create folder {}: {}", name.raw(), ec.message());
        return;
    }
    _pCtMainWin->mirror_sync_dir_to_nodes(newPath, false); // folder nesting mirrors the note tree
    _refresh_dir_if_current(dirPath);
}

void CtWorkspaceBrowser::new_file_in(const std::string& dirPath)
{
    if (not Glib::file_test(dirPath, Glib::FILE_TEST_IS_DIR)) {
        return;
    }
    const Glib::ustring name = _entry_dialog("新建文本文件", "新建文本文件.txt");
    if (name.empty()) {
        return;
    }
    const stdfs::path newPath = stdfs::path{dirPath} / stdfs::path{name.raw()};
    {
        std::ofstream ofs{newPath, std::ios::app};
    }
    _refresh_dir_if_current(dirPath);
}

void CtWorkspaceBrowser::rename_path(const std::string& srcPath)
{
    const stdfs::path src{srcPath};
    const Glib::ustring oldName = Glib::path_get_basename(srcPath);
    const Glib::ustring name = _entry_dialog("重命名", oldName);
    if (name.empty() or name == oldName) {
        return;
    }
    const stdfs::path dst = src.parent_path() / stdfs::path{name.raw()};
    std::error_code ec;
    stdfs::rename(src, dst, ec);
    if (ec) {
        spdlog::warn("cannot rename {}: {}", srcPath, ec.message());
        return;
    }
    _refresh_dir_if_current(src.parent_path().string());
    // mirror mode: renaming a folder renames its note node as well. Legacy
    // documents keep their tree untouched so old data is never damaged.
    if (_pCtMainWin and _pCtMainWin->get_project_panel()
        and _pCtMainWin->get_project_panel()->get_mirror_mode()
        and stdfs::is_directory(dst)) {
        _pCtMainWin->mirror_rename_folder_to_node(srcPath, dst.string());
    }
}

void CtWorkspaceBrowser::delete_paths(const std::vector<std::string>& paths)
{
    if (paths.empty()) {
        return;
    }
    if (not CtDialogs::question_dialog(
            Glib::ustring::compose("确定删除 %1 个项目吗？此操作不可恢复！",
                                   Glib::ustring{std::to_string(paths.size())}), *_pCtMainWin)) {
        return;
    }
    for (const std::string& path : paths) {
        std::error_code ec;
        stdfs::remove_all(stdfs::path{path}, ec);
        if (ec) {
            spdlog::warn("cannot delete {}: {}", path, ec.message());
        }
    }
    _refresh_dir_if_current(stdfs::path{paths[0]}.parent_path().string());
}

void CtWorkspaceBrowser::paste_into(const std::string& destDir)
{
    if (destDir.empty() or not Glib::file_test(destDir, Glib::FILE_TEST_IS_DIR)) {
        return;
    }
    std::vector<std::string> srcPaths = _clipPaths;
    const bool cut = _clipCut;
    if (srcPaths.empty()) {
        // files copied in Windows Explorer (CF_HDROP) or in a GTK app (text/uri-list)
        srcPaths = _system_clipboard_files();
    }
    spdlog::debug("workspace paste: {} internal / {} clipboard file(s)", _clipPaths.size(), srcPaths.size());
    if (srcPaths.empty()) {
        // no files on the clipboard: an image (screenshot / copied picture)
        // becomes a new .png file directly in the current node folder
        Glib::RefPtr<Gdk::Pixbuf> pixbuf = Gtk::Clipboard::get()->wait_for_image();
        if (pixbuf) {
            const Glib::DateTime now = Glib::DateTime::create_now_local();
            const std::string baseName = "截图 " + now.format("%Y-%m-%d %H-%M-%S").raw();
            std::string fileName = baseName + ".png";
            int idx = 2;
            while (Glib::file_test(Glib::build_filename(destDir, fileName), Glib::FILE_TEST_EXISTS)) {
                fileName = baseName + " (" + std::to_string(idx++) + ").png";
            }
            const std::string fullPath = Glib::build_filename(destDir, fileName);
            try {
                pixbuf->save(fullPath, "png");
                _refresh_dir_if_current(destDir);
            }
            catch (const std::exception& e) {
                spdlog::warn("cannot save clipboard image {}: {}", fullPath, e.what());
            }
            return;
        }
        CtDialogs::warning_dialog("剪贴板中没有可粘贴的文件或图片。\n可复制文件/文件夹、复制图片或截图后直接粘贴。", *_pCtMainWin);
        return;
    }
    const stdfs::path destDirPath{destDir};
    std::vector<std::string> pastedDirs;
    for (const std::string& srcStr : srcPaths) {
        const stdfs::path src{srcStr};
        if (not stdfs::exists(src)) {
            continue;
        }
        const stdfs::path dest = destDirPath / src.filename();
        if (stdfs::is_directory(src)) {
            pastedDirs.push_back(dest.string());
        }
        std::error_code ec;
        std::error_code eqEc;
        const bool sameFile = stdfs::equivalent(src, dest, eqEc);
        if (not eqEc and sameFile) {
            continue; // pasting onto itself
        }
        if (cut and not _clipPaths.empty()) {
            stdfs::rename(src, dest, ec);
            if (ec) {
                // cross-drive move: copy then remove
                if (stdfs::is_directory(src)) {
                    _copy_recursive(src, dest);
                }
                else {
                    stdfs::copy_file(src, dest, stdfs::copy_options::overwrite_existing, ec);
                }
                stdfs::remove_all(src, ec);
            }
        }
        else if (stdfs::is_directory(src)) {
            _copy_recursive(src, dest);
        }
        else {
            stdfs::copy_file(src, dest, stdfs::copy_options::overwrite_existing, ec);
        }
    }
    if (cut and not _clipPaths.empty()) {
        set_file_clipboard({}, false);
    }
    _refresh_dir_if_current(destDir);
    // pasted folders (and everything inside them) become note nodes right away
    if (_pCtMainWin) {
        for (const std::string& pastedDir : pastedDirs) {
            _pCtMainWin->mirror_sync_dir_to_nodes(pastedDir, true/*recursive*/);
        }
    }
}

std::vector<std::string> CtWorkspaceBrowser::_system_clipboard_files()
{
    std::vector<std::string> paths;
#if GTKMM_MAJOR_VERSION < 4
    GtkClipboard* pClipboard = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    if (not pClipboard) {
        return paths;
    }
#ifdef _WIN32
    // Windows Explorer exposes copied files as CF_HDROP (a raw DROPFILES structure),
    // NOT as "text/uri-list" -- same target as Cherrytree's own clipboard handling.
    GtkSelectionData* pHdrop = gtk_clipboard_wait_for_contents(
        pClipboard, gdk_atom_intern("CF_HDROP", FALSE));
    if (pHdrop) {
        const guint8* data = gtk_selection_data_get_data(pHdrop);
        const gint len = gtk_selection_data_get_length(pHdrop);
        if (data and len >= 20) {
            // first DWORD of DROPFILES = byte offset of the UTF-16LE, double-NUL terminated file list
            const guint32 offset = *reinterpret_cast<const guint32*>(data);
            if (offset < static_cast<guint32>(len)) {
                const wchar_t* pStr = reinterpret_cast<const wchar_t*>(data + offset);
                const guint8* pEnd = data + len;
                while (reinterpret_cast<const guint8*>(pStr) < pEnd and *pStr != L'\0') {
                    const std::wstring wpath{pStr};
                    try {
                        const Glib::ustring utf8 = Glib::convert(
                            std::string{reinterpret_cast<const char*>(wpath.c_str()),
                                        wpath.size() * sizeof(wchar_t)},
                            "UTF-8", "UTF-16LE");
                        paths.push_back(utf8.raw());
                    }
                    catch (const Glib::Error&) {}
                    pStr += wpath.size() + 1;
                }
            }
        }
        gtk_selection_data_free(pHdrop);
    }
#endif
    if (paths.empty()) {
        // GTK applications expose file lists as text/uri-list
        GtkSelectionData* pData = gtk_clipboard_wait_for_contents(
            pClipboard, gdk_atom_intern("text/uri-list", FALSE));
        if (pData) {
            gchar** uris = gtk_selection_data_get_uris(pData);
            if (uris) {
                for (gchar** pUri = uris; *pUri; ++pUri) {
                    gchar* filename = g_filename_from_uri(*pUri, nullptr, nullptr);
                    if (filename) {
                        paths.emplace_back(filename);
                        g_free(filename);
                    }
                }
                g_strfreev(uris);
            }
            gtk_selection_data_free(pData);
        }
    }
#endif
    return paths;
}

void CtWorkspaceBrowser::_copy_recursive(const stdfs::path& src, const stdfs::path& dst)
{
    std::error_code ec;
    stdfs::create_directories(dst, ec);
    for (const stdfs::directory_entry& entry : stdfs::directory_iterator(src)) {
        const stdfs::path destEntry = dst / entry.path().filename();
        if (entry.is_directory()) {
            _copy_recursive(entry.path(), destEntry);
        }
        else {
            stdfs::copy_file(entry.path(), destEntry, stdfs::copy_options::overwrite_existing, ec);
        }
    }
}

void CtWorkspaceBrowser::open_in_powershell(const std::string& dirPath)
{
    if (dirPath.empty()) {
        return;
    }
    Glib::ustring psPath = dirPath;
    // escape single quotes for the PowerShell single-quoted literal
    Glib::ustring safePath;
    for (gunichar ch : psPath) {
        safePath += (ch == '\'' ? Glib::ustring{"''"} : Glib::ustring(1, ch));
    }
    try {
        Glib::spawn_command_line_async(Glib::ustring::compose(
            "powershell -NoExit -Command \"Set-Location -LiteralPath '%1'\"", safePath));
    }
    catch (const Glib::Error& e) {
        spdlog::warn("cannot start powershell: {}", e.what().raw());
    }
}

Glib::ustring CtWorkspaceBrowser::_entry_dialog(const Glib::ustring& title, const Glib::ustring& defaultText)
{
#if GTKMM_MAJOR_VERSION >= 4
    Gtk::Dialog dialog{title, true};
    dialog.set_transient_for(*_pCtMainWin);
    Gtk::Entry entry;
    entry.set_text(defaultText);
    entry.select_region(0, (int)defaultText.raw().size());
    dialog.set_child(entry);
    dialog.add_button("确定", Gtk::RESPONSE_OK);
    dialog.add_button("取消", Gtk::RESPONSE_CANCEL);
    dialog.set_default_response(Gtk::RESPONSE_OK);
    entry.signal_activate().connect([&]() { dialog.response(Gtk::RESPONSE_OK); });
    if (dialog.run() != Gtk::RESPONSE_OK) {
        return {};
    }
    return entry.get_text();
#else
    Gtk::Dialog dialog{title, *_pCtMainWin, Gtk::DIALOG_MODAL};
    dialog.add_button("确定", Gtk::RESPONSE_OK);
    dialog.add_button("取消", Gtk::RESPONSE_CANCEL);
    dialog.set_default_response(Gtk::RESPONSE_OK);
    dialog.set_border_width(10);
    Gtk::Entry entry;
    entry.set_text(defaultText);
    entry.select_region(0, (int)defaultText.raw().size());
    dialog.get_content_area()->pack_start(entry, Gtk::PACK_SHRINK);
    entry.signal_activate().connect([&]() { dialog.response(Gtk::RESPONSE_OK); });
    dialog.show_all_children();
    if (dialog.run() != Gtk::RESPONSE_OK) {
        return {};
    }
    return entry.get_text();
#endif
}

void CtWorkspaceBrowser::_on_list_row_activated(const Gtk::TreeModel::Path& path, Gtk::TreeViewColumn* /*column*/)
{
    // double click: drill into a folder, open a file externally (like explorer)
    Gtk::TreeModel::iterator iter = _rListStore->get_iter(path);
    if (not iter) {
        return;
    }
    Gtk::TreeModel::Row row = *iter;
    _activate_entry(row[_columns.colPath], row[_columns.colIsDir]);
}

Glib::ustring CtWorkspaceBrowser::_format_size(guint64 bytes)
{
    char buf[64]{};
    if (bytes < 1024) {
        snprintf(buf, sizeof(buf), "%u B", (unsigned)bytes);
    }
    else if (bytes < 1024 * 1024) {
        snprintf(buf, sizeof(buf), "%.1f KB", bytes / 1024.0);
    }
    else if (bytes < 1024ULL * 1024 * 1024) {
        snprintf(buf, sizeof(buf), "%.1f MB", bytes / (1024.0 * 1024));
    }
    else {
        snprintf(buf, sizeof(buf), "%.2f GB", bytes / (1024.0 * 1024 * 1024));
    }
    return Glib::ustring{buf};
}

Glib::ustring CtWorkspaceBrowser::_format_time(std::time_t t)
{
    std::tm tmBuf{};
#ifdef _WIN32
    localtime_s(&tmBuf, &t);
#else
    localtime_r(&t, &tmBuf);
#endif
    char buf[64]{};
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tmBuf);
    return Glib::ustring{buf};
}

Glib::ustring CtWorkspaceBrowser::_get_mtime_str(const std::string& path)
{
    try {
        auto info = Gio::File::create_for_path(path)->query_info(G_FILE_ATTRIBUTE_TIME_MODIFIED);
        return _format_time((std::time_t)info->get_attribute_uint64(G_FILE_ATTRIBUTE_TIME_MODIFIED));
    }
    catch (...) {
        return {};
    }
}

Glib::ustring CtWorkspaceBrowser::_type_name_of(const std::string& path, bool isDir)
{
    if (isDir) {
        return "文件夹";
    }
    const std::string ext = stdfs::path{path}.extension().string();
    if (ext.size() > 1) {
        return Glib::ustring{ext.substr(1)}.uppercase() + " 文件";
    }
    return "文件";
}

Glib::RefPtr<Gdk::Pixbuf> CtWorkspaceBrowser::_get_icon(const std::string& path, bool isDir, int size, int factor)
{
    Glib::RefPtr<Gtk::IconTheme> rIconTheme = Gtk::IconTheme::get_default();
    std::string iconName = isDir ? "folder" : "text-x-generic";
    try {
        auto fileInfo = Gio::File::create_for_path(path)->query_info(G_FILE_ATTRIBUTE_STANDARD_ICON);
        auto icon = fileInfo->get_icon();
        if (auto pThemedIcon = Glib::RefPtr<Gio::ThemedIcon>::cast_dynamic(icon)) {
            for (const Glib::ustring& name : pThemedIcon->get_names()) {
                if (rIconTheme->has_icon(name)) {
                    iconName = name;
                    break;
                }
            }
        }
    }
    catch (...) {}
    try {
        // HiDPI: load the icon at device resolution; the cell renderer shows it
        // at the logical size (fixed_size) so it stays sharp on scaled displays
        return rIconTheme->load_icon(iconName, size * factor);
    }
    catch (...) {
        return Glib::RefPtr<Gdk::Pixbuf>{};
    }
}

bool CtWorkspaceBrowser::_is_image(const std::string& path)
{
    static const char* const imageExts[] = {".png", ".jpg", ".jpeg", ".bmp", ".gif", ".webp", ".ico", nullptr};
    const Glib::ustring ext = Glib::ustring{stdfs::path{path}.extension().string()}.lowercase();
    for (int i = 0; imageExts[i]; ++i) {
        if (ext == imageExts[i]) {
            return true;
        }
    }
    return false;
}
