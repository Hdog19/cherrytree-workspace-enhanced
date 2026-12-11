/*
 * ct_main_win.cc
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

#include <sigc++/sigc++.h>
#include <sigc++/signal.h>
#include <sigc++/functors/slot.h>
#if GTKMM_MAJOR_VERSION >= 4
#include <sigc++/signal.h>
#include <sigc++/functors/slot.h>
#endif
#ifdef _WIN32
#include <windows.h>
#include <gdk/gdkwin32.h>
#endif
#include "ct_main_win.h"
#include "ct_actions.h"
#include "ct_project_panel.h"
#include "ct_workspace_browser.h"
#include "ct_welcome_page.h"
#include "ct_storage_control.h"
#include "ct_clipboard.h"
#include "ct_dialogs.h"

#if GTKMM_MAJOR_VERSION >= 4
void CtMainWin::init_app_actions_gtk4()
{
    auto app = std::dynamic_pointer_cast<Gtk::Application>(Gtk::Application::get_default());
    if (!app) return;

    // Register all actions so that:
    //  1. Keyboard shortcuts work globally (never need the menu to be open).
    //  2. The Gio::Menu / PopoverMenuBar can activate them via "app.<id>".
    for (const auto& act : _uCtMenu->get_actions()) {
        if (act.id.empty()) continue;

        if (not app->lookup_action(act.id)) {
            auto simple = Gio::SimpleAction::create(act.id);
            simple->signal_activate().connect([this, action_id = act.id](const Glib::VariantBase&){
                if (auto a = _uCtMenu->find_action(action_id)) {
                    if (a->run_action) a->run_action();
                }
            });
            app->add_action(simple);
        }

        // (Re-)apply accelerator – this works even before the menu is opened.
        const std::string& shortcut = act.get_shortcut(_pCtConfig);
        std::vector<Glib::ustring> accels;
        if (not shortcut.empty()) accels.push_back(shortcut);
        app->set_accels_for_action(std::string("app.") + act.id, accels);
    }

    // Parameterised action: navigate to a bookmarked node.
    // Used by Gio::Menu bookmark entries (app.goto_bookmark(<node_id>)).
    if (not app->lookup_action("goto_bookmark")) {
        auto goto_bm = Gio::SimpleAction::create(
            "goto_bookmark", Glib::VARIANT_TYPE_INT64);
        goto_bm->signal_activate().connect([this](const Glib::VariantBase& param){
            const gint64 node_id =
                Glib::VariantBase::cast_dynamic<Glib::Variant<gint64>>(param).get();
            CtTreeIter tree_iter = get_tree_store().get_node_from_node_id(node_id);
            if (tree_iter) _uCtTreeview->set_cursor_safe(tree_iter);
        });
        app->add_action(goto_bm);
    }

    // Parameterised action: open a recent document.
    // Used by Gio::Menu recent-docs entries (app.open_recent_doc(<filepath>)).
    if (not app->lookup_action("open_recent_doc")) {
        auto open_recent = Gio::SimpleAction::create(
            "open_recent_doc", Glib::VARIANT_TYPE_STRING);
        open_recent->signal_activate().connect([this](const Glib::VariantBase& param){
            const Glib::ustring filepath =
                Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::ustring>>(param).get();
            file_open(std::string(filepath), "", "", "", true);
        });
        app->add_action(open_recent);
    }
}
#endif /* GTKMM_MAJOR_VERSION >= 4 */

void CtStatusBar::new_cursor_pos(const int r, const int c)
{
    if (_r != r or _c != c) {
#if GLIBMM_MAJOR_VERSION > 2 || (GLIBMM_MAJOR_VERSION == 2 && GLIBMM_MINOR_VERSION >= 62)
        cursorPos.set_text(Glib::ustring::sprintf(" (%d,%d)", r, c));
#else /* glibmm < 2.62 */
        cursorPos.set_text(fmt::format(" ({},{})", r, c));
#endif /* glibmm < 2.62 */
        _r = r;
        _c = c;
    }
}

CtMainWin::CtMainWin(bool                            no_gui,
                     CtConfig*                       pCtConfig,
                     CtTmp*                          pCtTmp,
                     Gtk::IconTheme*                 pGtkIconTheme,
                     Glib::RefPtr<Gtk::TextTagTable> rGtkTextTagTable,
                     Glib::RefPtr<Gtk::CssProvider>  rGtkCssProvider,
#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
                     CtStatusIcon*                   pCtStatusIcon,
#endif /* GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED) */
                     GtkSourceLanguageManager*       pGtkSourceLanguageManager)
 : Gtk::ApplicationWindow{}
 , _no_gui{no_gui}
 , _pCtConfig{pCtConfig}
 , _pCtTmp{pCtTmp}
 , _pGtkIconTheme{pGtkIconTheme}
 , _rGtkTextTagTable{rGtkTextTagTable}
 , _rGtkCssProvider{rGtkCssProvider}
 , _pGtkSourceLanguageManager{pGtkSourceLanguageManager}
#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
 , _pCtStatusIcon{pCtStatusIcon}
#endif /* GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED) */
 , _ctTextview{this}
 , _ctStateMachine{this}
{
#if GTKMM_MAJOR_VERSION >= 4
    // Initialize GTK4 signal callback arrays
    signal_app_new_instance.clear();
    signal_app_show_hide_main_win.clear();
    signal_app_tree_node_copy.clear();
    signal_app_tree_node_paste.clear();
    signal_app_apply_for_each_window.clear();
    signal_app_quit_or_hide_window.clear();
    signal_app_quit_window.clear();
#endif

    get_style_context()->add_class("ct-app-win");
#if GTKMM_MAJOR_VERSION < 4
    set_icon(_pGtkIconTheme->load_icon(CtConst::APP_NAME, 48));
#endif

    _uCtActions.reset(new CtActions{this});
    _uCtMenu.reset(new CtMenu{this});
    _pSaveMenuAction = _uCtMenu->find_action("ct_save");
    _uCtPrint.reset(new CtPrint{this});
    _uCtStorage.reset(CtStorageControl::create_dummy_storage(this));

    _scrolledwindowTree.set_policy(Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);
    _scrolledwindowTree.get_style_context()->add_class("ct-tree-scroll-panel");
    _scrolledwindowText.set_policy(Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);
    _uCtProjectPanel.reset(new CtProjectPanel{this});
    // mirror link: workspace folder selected/created -> react in the notebook tree
    _uCtProjectPanel->signal_folder_selected.connect(
        sigc::mem_fun(*this, &CtMainWin::_mirror_on_folder_selected));
    _uCtProjectPanel->signal_folder_created.connect(
        sigc::mem_fun(*this, &CtMainWin::_mirror_on_folder_created));
#ifdef _WIN32
    // experimental acrylic backdrop: needs an rgba visual and the window mapped
    if (auto visual = Gdk::Screen::get_default()->get_rgba_visual()) {
        gtk_widget_set_visual(GTK_WIDGET(gobj()), visual->gobj());
    }
    signal_map().connect([this]() {
        Glib::signal_idle().connect([this]() -> bool {
            apply_acrylic(get_ct_config()->uiAcrylicGlass);
            return false;
        });
    });
#endif
#if GTKMM_MAJOR_VERSION >= 4
    _scrolledwindowText.set_child(_ctTextview.mm());
    _uCtWorkspaceBrowser.reset(new CtWorkspaceBrowser{this});
    // three columns: note tree | note editor | file manager (explorer-style)
    _vboxText.append(_init_window_header());
    _vboxText.append(_scrolledwindowText);
    _init_welcome_page();
    _vboxText.set_expand(true);
    _vboxTree.append(_scrolledwindowTree);
    _scrolledwindowTree.set_expand(true);
    _hPanedFiles.set_start_child(_vboxText);
    _hPanedFiles.set_end_child(*_uCtWorkspaceBrowser);
    if (_pCtConfig->treeRightSide) {
        _hPaned.set_start_child(_hPanedFiles);
        _hPaned.set_end_child(_vboxTree);
    }
    else {
        _hPaned.set_start_child(_vboxTree);
        _hPaned.set_end_child(_hPanedFiles);
    }
    _hPaned.set_expand(true);
    _vPaned.set_start_child(_hPaned);
#else
    _scrolledwindowText.add(_ctTextview.mm());
    _uCtWorkspaceBrowser.reset(new CtWorkspaceBrowser{this});
    // three columns: note tree | note editor | file manager (explorer-style)
    _vboxText.pack_start(_init_window_header(), false, false);
    _vboxText.pack_start(_scrolledwindowText);
    _init_welcome_page();
    _vboxTree.pack_start(_scrolledwindowTree, Gtk::PACK_EXPAND_WIDGET);
    // the editor absorbs window width changes; the file column keeps a fixed width
    _hPanedFiles.pack1(_vboxText, true, false);
    _hPanedFiles.pack2(*_uCtWorkspaceBrowser, false, false);
    if (_pCtConfig->treeRightSide) {
        _hPaned.pack1(_hPanedFiles, Gtk::EXPAND);
        _hPaned.pack2(_vboxTree, Gtk::FILL);
    }
    else {
        _hPaned.pack1(_vboxTree, Gtk::FILL);
        _hPaned.pack2(_hPanedFiles, Gtk::EXPAND);
    }
    _vPaned.pack1(_hPaned, Gtk::EXPAND);
    // the win32 theme turns on the fat touch-friendly paned handle by default;
    // keep all dividers as slim hairlines (GTK3 only, GTK4 has no such property)
    _hPanedFiles.set_wide_handle(false);
    _hPaned.set_wide_handle(false);
    _vPaned.set_wide_handle(false);
#endif
    // initial three-column split: the file panel takes the configured sidebar width
    // (never squeezing below 260px) so icon tiles are not squashed on first launch
    _hPanedFiles.signal_map().connect([this]() {
        Glib::signal_idle().connect([this]() -> bool {
            const int w = _hPanedFiles.get_allocated_width();
            if (w > 200) {
                int side = get_ct_config()->rightSidebarWidth;
                if (side < 240) side = std::min(360, std::max(260, w / 3));
                if (side > w - 240) side = std::max(200, w - 240);
                _hPanedFiles.set_position(w - side);
            }
            return false;
        });
    });
    update_project_panel();
#if GTKMM_MAJOR_VERSION >= 4
    init_app_actions_gtk4();
#endif
    _sync_header_heights();

    #if GTKMM_MAJOR_VERSION < 4
    _vPaned.pack2(_hBoxVte, Gtk::FILL);
    #else
    _vPaned.set_end_child(_hBoxVte);
    _vPaned.set_expand(true);
    #endif
#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
    _pMenuBar = _uCtMenu->build_menubar();
    _pMenuBar->set_name("MenuBar");
    _resolve_bookmarks_submenus();
    _pRecentDocsSubmenu = CtMenu::find_menu_item(_pMenuBar, "RecentDocsSubMenu");
    _pMenuBar->show_all();
    add_accel_group(_uCtMenu->get_accel_group());
    _pToolbars = _uCtMenu->build_toolbars(_pRecentDocsMenuToolButton, _pSaveToolButton);
#else
    // GTK4: build full menu bar via Gio::Menu + Gtk::PopoverMenuBar
    _pPopoverMenuBar4 = _uCtMenu->build_popover_menubar4();
#endif

        if (_pCtConfig->menubarInTitlebar) {
        _pHeaderBar = Gtk::manage(new Gtk::HeaderBar{});
        // GTK3-only APIs guarded
    #if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
        _pHeaderBar->set_has_subtitle(false);
        _pHeaderBar->set_show_close_button(true);
    #endif
        _pHeaderBar->pack_start(*Gtk::manage(new Gtk::Label{" "}));
#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
        _pScrolledWindowMenuBar = Gtk::manage(new Gtk::ScrolledWindow{});
        _pScrolledWindowMenuBar->add(*_pMenuBar);
        _pHeaderBar->pack_start(*_pScrolledWindowMenuBar);
#else
    _pHeaderBar->pack_start(*_pPopoverMenuBar4);
    _pPopoverMenuBar4->show();
#endif
        _pHeaderBar->pack_start(*Gtk::manage(new Gtk::Label{" "}));
        // Ensure full visibility of header bar contents on GTK3
        #if GTKMM_MAJOR_VERSION < 4
        _pHeaderBar->show_all();
        #else
        _pHeaderBar->show();
        #endif
        set_titlebar(*_pHeaderBar);
    }
    else {
#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
        // merge the quick layout buttons into the menu bar row (right end),
        // so no extra row is spent and the native title bar stays untouched
        auto* pMenuRow = Gtk::manage(new Gtk::Box{Gtk::ORIENTATION_HORIZONTAL});
        pMenuRow->set_name("MenuBarRow");
        // RTL row: the first packed children end up on the right, which keeps
        // the buttons in the painted region while the menu stays LTR
        pMenuRow->set_direction(Gtk::TEXT_DIR_RTL);
        _build_quick_actions_in(*pMenuRow, true);
        _pMenuBar->set_direction(Gtk::TEXT_DIR_LTR);
        pMenuRow->pack_start(*_pMenuBar, true, true, 0);
        _pQuickActionsBox = pMenuRow;
        _vboxMain.pack_start(*pMenuRow, false, false);
#else
    _vboxMain.append(*_pPopoverMenuBar4);
    _pPopoverMenuBar4->show();
#endif
    }
    // quick layout controls for the header bar mode
#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
    if (_pHeaderBar) {
        auto* pQuickBox = Gtk::manage(new Gtk::Box{Gtk::ORIENTATION_HORIZONTAL});
        _build_quick_actions_in(*pQuickBox);
        _pQuickActionsBox = pQuickBox;
        _pHeaderBar->pack_end(*pQuickBox);
        _pHeaderBar->show_all();
    }
#else
    if (_pHeaderBar) {
        auto* pQuickBox = Gtk::manage(new Gtk::Box{Gtk::Orientation::HORIZONTAL});
        _build_quick_actions_in(*pQuickBox);
        _pQuickActionsBox = pQuickBox;
        _pHeaderBar->pack_end(*pQuickBox);
        _pHeaderBar->show();
    }
    else {
        auto* pQuickRow = Gtk::manage(new Gtk::Box{Gtk::Orientation::HORIZONTAL});
        pQuickRow->set_halign(Gtk::Align::END);
        _build_quick_actions_in(*pQuickRow);
        _pQuickActionsBox = pQuickRow;
        _vboxMain.prepend(*pQuickRow);
        pQuickRow->show();
    }
#endif
#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
    for (auto pToolbar : _pToolbars) {
        _vboxMain.pack_start(*pToolbar, false, false);
    }
#else
    Gtk::MenuButton* recentBtn{}; Gtk::Button* saveBtn{};
    _gtk4Toolbars = _uCtMenu->build_toolbars4(recentBtn, saveBtn);
    _pRecentDocsMenuButton4 = recentBtn;
    for (auto pBox : _gtk4Toolbars) {
        _vboxMain.append(*pBox);
    }
    // Initial population of recent docs (toolbar dropdown + Gio::Menu recent-docs submenu)
    _uCtMenu->populate_recent_docs_menu4(_pRecentDocsMenuButton4, _pCtConfig->recentDocsFilepaths);
    _uCtMenu->update_recent_docs_gio_menu4(_pCtConfig->recentDocsFilepaths);
#endif
    // Main layout assembly
#if GTKMM_MAJOR_VERSION >= 4
    _vboxMain.append(_vPaned);
    _vboxMain.append(_init_status_bar());
    _vboxMain.show();
    set_child(_vboxMain);
#else
    _vboxMain.pack_start(_vPaned);
    _vboxMain.pack_start(_init_status_bar(), false, false);
    _vboxMain.show_all();
    add(_vboxMain);
#endif

    _reset_CtTreestore_CtTreeview();

    auto& textView = _ctTextview.mm();
    textView.get_style_context()->add_class("ct-view-panel");
    textView.set_sensitive(false);

    // GTK3 signal connections (popup/event/motion) not available in GTK4
#if GTKMM_MAJOR_VERSION < 4
    textView.signal_populate_popup().connect(sigc::mem_fun(*this, &CtMainWin::_on_textview_populate_popup));
    textView.signal_motion_notify_event().connect(sigc::mem_fun(*this, &CtMainWin::_on_textview_motion_notify_event));
#endif
#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
    textView.signal_visibility_notify_event().connect(sigc::mem_fun(*this, &CtMainWin::_on_textview_visibility_notify_event));
#endif /* GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED) */
    #if GTKMM_MAJOR_VERSION < 4
    textView.signal_event().connect(sigc::mem_fun(*this, &CtMainWin::_on_textview_event));
    textView.signal_event_after().connect(sigc::mem_fun(*this, &CtMainWin::_on_textview_event_after));
    textView.signal_scroll_event().connect(sigc::mem_fun(*this, &CtMainWin::_on_textview_scroll_event));
    #endif

    _uCtPairCodeboxMainWin.reset(new CtPairCodeboxMainWin{nullptr, this});
    g_signal_connect(G_OBJECT(_ctTextview.gobj()), "cut-clipboard", G_CALLBACK(CtClipboard::on_cut_clipboard), _uCtPairCodeboxMainWin.get());
    g_signal_connect(G_OBJECT(_ctTextview.gobj()), "copy-clipboard", G_CALLBACK(CtClipboard::on_copy_clipboard), _uCtPairCodeboxMainWin.get());
    g_signal_connect(G_OBJECT(_ctTextview.gobj()), "paste-clipboard", G_CALLBACK(CtClipboard::on_paste_clipboard), _uCtPairCodeboxMainWin.get());

#if GTKMM_MAJOR_VERSION < 4
    signal_key_press_event().connect(sigc::mem_fun(*this, &CtMainWin::_on_window_key_press_event), false);
    signal_show().connect([this](){
        auto rGdkWin = this->get_window();
        if (rGdkWin) {
            rGdkWin->set_events(rGdkWin->get_events() | Gdk::STRUCTURE_MASK);
        }
    });
#endif

    file_autosave_restart();
    mod_time_sentinel_restart();

    window_title_update(false/*saveNeeded*/);

    config_apply();

    menu_set_items_recent_documents();
    #if GTKMM_MAJOR_VERSION >= 4
    if (auto a = _uCtMenu->find_action("ct_vacuum")) {
        if (a->signal_set_visible) {
            a->signal_set_visible(false);
        }
    }
    #else
    if (auto a = _uCtMenu->find_action("ct_vacuum")) {
        if (a->signal_set_visible) {
            a->signal_set_visible->emit(false);
        }
    }
    #endif
    menu_update_doc_path_menu_item();
    menu_top_optional_bookmarks_enforce();

    if (_no_gui) {
        set_visible(false);
    }
    else {
#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
        if (start_on_systray_is_active()) {
            /* Calling the 'present()' function apparently sets up selected
               node visibility within the TreeView panel, whereas this
               node setup is skipped when only calling 'set_visible(false)'.
               Calling 'present()' and then hiding the window with
               'set_visible(false)' works to place the selected node within
               the visible portion of the TreeView panel but does not seem
               like the correct way to achieve this. Is there a function
               that specifically sets the selected node to the top row of
               the visible area in the panel?
            */
            present();
            set_visible(false);
        }
        else
#endif /* GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED) */
        {
            present();
        }
        Glib::signal_idle().connect_once([this](){
            // hpanedPos always stores the tree width (Gtk::FILL child).
            // When treeRightSide=true, pack1 is text (EXPAND), so position = total - tree_width.
            if (_pCtConfig->treeRightSide) {
                _hPaned.property_position() = _hPaned.get_allocation().get_width() - _pCtConfig->hpanedPos;
            }
            else {
                _hPaned.property_position() = _pCtConfig->hpanedPos;
            } // must be after present() + process events pending (#1534, #1918, #2126)
            _vPaned.property_position() = _pCtConfig->vpanedPos;
            #if GTKMM_MAJOR_VERSION < 4
            _ctTextview.mm().signal_size_allocate().connect(sigc::mem_fun(*this, &CtMainWin::_on_textview_size_allocate));
            signal_configure_event().connect(sigc::mem_fun(*this, &CtMainWin::_on_window_configure_event), false);
            #endif

#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
            // show status icon if needed
            if (_pCtConfig->systrayOn) {
                get_status_icon()->set_visible(true);
            }
#endif /* GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED) */
        });
    }

    dispatcherErrorMsg.connect(sigc::mem_fun(*this, &CtMainWin::_on_dispatcher_error_msg));
}

// --- Signal emit/connect wrappers ------------------------------
void CtMainWin::emit_app_new_instance()
{
    #if GTKMM_MAJOR_VERSION >= 4
    for (auto& f : signal_app_new_instance) f();
    #else
    signal_app_new_instance.emit();
    #endif
}

void CtMainWin::emit_app_new_instance_with_file(const std::string& filepath)
{
    #if GTKMM_MAJOR_VERSION >= 4
    for (auto& f : signal_app_new_instance_with_file) f(filepath);
    #else
    signal_app_new_instance_with_file.emit(filepath);
    #endif
}

void CtMainWin::emit_app_show_hide_main_win()
{
    #if GTKMM_MAJOR_VERSION >= 4
    for (auto& f : signal_app_show_hide_main_win) f();
    #else
    signal_app_show_hide_main_win.emit();
    #endif
}

void CtMainWin::emit_app_tree_node_copy()
{
    #if GTKMM_MAJOR_VERSION >= 4
    for (auto& f : signal_app_tree_node_copy) f();
    #else
    signal_app_tree_node_copy.emit();
    #endif
}

void CtMainWin::emit_app_tree_node_paste()
{
    #if GTKMM_MAJOR_VERSION >= 4
    for (auto& f : signal_app_tree_node_paste) f();
    #else
    signal_app_tree_node_paste.emit();
    #endif
}

void CtMainWin::connect_app_tree_node_copy(const std::function<void()>& cb)
{
    #if GTKMM_MAJOR_VERSION >= 4
    signal_app_tree_node_copy.push_back(cb);
    #else
    signal_app_tree_node_copy.connect(sigc::slot<void>(cb));
    #endif
}

void CtMainWin::connect_app_tree_node_paste(const std::function<void()>& cb)
{
    #if GTKMM_MAJOR_VERSION >= 4
    signal_app_tree_node_paste.push_back(cb);
    #else
    signal_app_tree_node_paste.connect(sigc::slot<void>(cb));
    #endif
}

void CtMainWin::emit_app_apply_for_each_window(const std::function<void(CtMainWin*)>& cb)
{
    #if GTKMM_MAJOR_VERSION >= 4
    for (auto& f : signal_app_apply_for_each_window) f(cb);
    #else
    signal_app_apply_for_each_window.emit(cb);
    #endif
}

void CtMainWin::emit_app_quit_or_hide_window(CtMainWin* pWin)
{
    #if GTKMM_MAJOR_VERSION >= 4
    (void)pWin;
    for (auto& f : signal_app_quit_or_hide_window) f();
    #else
    signal_app_quit_or_hide_window.emit(pWin);
    #endif
}

void CtMainWin::emit_app_quit_window(CtMainWin* pWin)
{
    #if GTKMM_MAJOR_VERSION >= 4
    (void)pWin;
    for (auto& f : signal_app_quit_window) f();
    #else
    signal_app_quit_window.emit(pWin);
    #endif
}

void CtMainWin::connect_app_new_instance(const std::function<void()>& cb)
{
    #if GTKMM_MAJOR_VERSION >= 4
    signal_app_new_instance.push_back(cb);
    #else
    signal_app_new_instance.connect(sigc::slot<void>(cb));
    #endif
}

void CtMainWin::connect_app_new_instance_with_file(const std::function<void(const std::string&)>& cb)
{
    #if GTKMM_MAJOR_VERSION >= 4
    signal_app_new_instance_with_file.push_back(cb);
    #else
    signal_app_new_instance_with_file.connect(sigc::slot<void, std::string>(cb));
    #endif
}

void CtMainWin::connect_app_apply_for_each_window(const std::function<void(std::function<void(CtMainWin*)>)>& cb)
{
    #if GTKMM_MAJOR_VERSION >= 4
    signal_app_apply_for_each_window.push_back(cb);
    #else
    signal_app_apply_for_each_window.connect(sigc::slot<void, std::function<void(CtMainWin*)>>(cb));
    #endif
}

void CtMainWin::connect_app_quit_or_hide_window(const std::function<void(CtMainWin*)>& cb)
{
    #if GTKMM_MAJOR_VERSION >= 4
    signal_app_quit_or_hide_window.push_back([this, cb](){ cb(this); });
    #else
    signal_app_quit_or_hide_window.connect(sigc::slot<void, CtMainWin*>(cb));
    #endif
}

void CtMainWin::connect_app_quit_window(const std::function<void(CtMainWin*)>& cb)
{
    #if GTKMM_MAJOR_VERSION >= 4
    signal_app_quit_window.push_back([this, cb](){ cb(this); });
    #else
    signal_app_quit_window.connect(sigc::slot<void, CtMainWin*>(cb));
    #endif
}


CtMainWin::~CtMainWin()
{
    _autosave_timout_connection.disconnect();
    _mod_time_sentinel_timout_connection.disconnect();
    //std::cout << "~CtMainWin" << std::endl;
}

void CtMainWin::_on_dispatcher_error_msg()
{
    const std::string eroor_msg = errorsDEQueue.pop_front();
    CtDialogs::error_dialog(eroor_msg, *this);
}

#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
bool CtMainWin::start_on_systray_is_active() const
{
    return _pCtConfig->systrayOn and _pCtConfig->startOnSystray;
}
#endif /* GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED) */

#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
void CtMainWin::start_on_systray_delayed_file_open_set(const std::string& filepath, const std::string& nodename, const std::string& anchorname)
{
    _startOnSystray_delayedFilepath = filepath;
    _startOnSystray_delayedNodeName = nodename;
    _startOnSystray_delayedAnchorName = anchorname;
}
#endif /* GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED) */

#if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
bool CtMainWin::start_on_systray_delayed_file_open_kick()
{
    if (not _startOnSystray_delayedFilepath.empty()) {
        const std::string startOnSystray_delayedFilepath = _startOnSystray_delayedFilepath;
        const std::string startOnSystray_delayedNodeName = _startOnSystray_delayedNodeName;
        const std::string startOnSystray_delayedAnchorName = _startOnSystray_delayedAnchorName;
        _startOnSystray_delayedFilepath.clear();
        _startOnSystray_delayedNodeName.clear();
        _startOnSystray_delayedAnchorName.clear();
        if (file_open(startOnSystray_delayedFilepath, startOnSystray_delayedNodeName, startOnSystray_delayedAnchorName)) {
            return true;
        }
        spdlog::warn("%s Couldn't open file: %s", __FUNCTION__, _startOnSystray_delayedFilepath);
    }
    return false;
}
#endif /* GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED) */

const char* CtMainWin::get_code_icon_name(std::string code_type)
{
    for (const auto& iconPair : CtConst::NODE_CODE_ICONS) {
        if (0 == strcmp(iconPair.first, code_type.c_str())) {
            return iconPair.second;
        }
    }
    return CtStockIcon::at(CtConst::NODE_ICON_CODE_ID);
}

Gtk::Image* CtMainWin::new_managed_image_from_stock(const std::string& stockImage, Gtk::BuiltinIconSize size)
{
    auto pImage = Gtk::manage(new Gtk::Image{});
    #if GTKMM_MAJOR_VERSION >= 4
    (void)size;
    pImage->set_from_icon_name(stockImage);
    #else
    pImage->set_from_icon_name(stockImage, size);
    #endif
    return pImage;
}

void CtMainWin::_reset_CtTreestore_CtTreeview()
{
    _prevTreeIter = CtTreeIter{};
    _nodesCursorPos.clear();
    _nodesVScrollPos.clear();
    _treeExpandedNodeIds.clear();
    _treeRestoreInProgress = false;

    #if GTKMM_MAJOR_VERSION >= 4
    _uCtTreeview.reset(new CtTreeView{_pCtConfig});
    _scrolledwindowTree.set_child(*_uCtTreeview);
    _uCtTreeview->show();
    #else
    _scrolledwindowTree.remove();
    _uCtTreeview.reset(new CtTreeView{_pCtConfig});
    _scrolledwindowTree.add(*_uCtTreeview);
    _uCtTreeview->show();
    #endif

    _uCtTreestore.reset(new CtTreeStore{this});
    _uCtTreestore->tree_view_connect(_uCtTreeview.get());
    _uCtTreeview->set_tree_node_name_wrap_width(_pCtConfig->cherryWrapEnabled, _pCtConfig->cherryWrapWidth);
    show_hide_tree_lines(_pCtConfig->treeLinesVisible);
    update_project_panel(); // refresh note shortcut names now that the note tree is available

    _tree_just_auto_expanded = false;
    _uCtTreeview->signal_cursor_changed().connect(sigc::mem_fun(*this, &CtMainWin::_on_treeview_cursor_changed));
    #if GTKMM_MAJOR_VERSION < 4
    _uCtTreeview->signal_button_release_event().connect(sigc::mem_fun(*this, &CtMainWin::_on_treeview_button_release_event));
    _uCtTreeview->signal_event_after().connect(sigc::mem_fun(*this, &CtMainWin::_on_treeview_event_after));
    // row-activated is unreliable on this GTK3 build; _on_treeview_event_after
    // handles the double-click expand/collapse itself
    _uCtTreeview->signal_row_expanded().connect(sigc::mem_fun(*this, &CtMainWin::_on_treeview_row_expanded));
    _uCtTreeview->signal_row_collapsed().connect(sigc::mem_fun(*this, &CtMainWin::_on_treeview_row_collapsed));
    _uCtTreeview->signal_test_collapse_row().connect(sigc::mem_fun(*this, &CtMainWin::_on_treeview_test_collapse_row));
    _uCtTreeview->signal_key_press_event().connect(sigc::mem_fun(*this, &CtMainWin::_on_treeview_key_press_event), false);
    _uCtTreeview->signal_scroll_event().connect(sigc::mem_fun(*this, &CtMainWin::_on_treeview_scroll_event));
    _uCtTreeview->signal_popup_menu().connect(sigc::mem_fun(*this, &CtMainWin::_on_treeview_popup_menu));
    #endif

    #if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
    _uCtTreeview->drag_source_set(std::vector<Gtk::TargetEntry>{Gtk::TargetEntry{"CT_DND", Gtk::TARGET_SAME_WIDGET, 0}},
                                  Gdk::BUTTON1_MASK,
                                  Gdk::ACTION_MOVE);
    _uCtTreeview->drag_dest_set(std::vector<Gtk::TargetEntry>{Gtk::TargetEntry{"CT_DND", Gtk::TARGET_SAME_WIDGET, 0}},
                                Gtk::DEST_DEFAULT_ALL,
                                Gdk::ACTION_MOVE);
    _uCtTreeview->signal_drag_motion().connect(sigc::mem_fun(*this, &CtMainWin::_on_treeview_drag_motion));
    _uCtTreeview->signal_drag_data_received().connect(sigc::mem_fun(*this, &CtMainWin::_on_treeview_drag_data_received));
    _uCtTreeview->signal_drag_data_get().connect(sigc::mem_fun(*this, &CtMainWin::_on_treeview_drag_data_get));
    #else
    _setup_treeview_drag_and_drop_gtk4();
    #endif

    _uCtTreeview->get_style_context()->add_class("ct-tree-panel");
    _uCtTreeview->set_margin_bottom(20);  // so horiz scroll doens't prevent to select the bottom element
}

void CtMainWin::config_apply()
{
    #if GTKMM_MAJOR_VERSION < 4
    move(_pCtConfig->winRect[0], _pCtConfig->winRect[1]);
    #endif
    set_default_size(_pCtConfig->winRect[2], _pCtConfig->winRect[3]);
    if (_pCtConfig->winIsMaximised) {
        maximize();
    }

    show_hide_tree_view(_pCtConfig->treeVisible);
    (void)show_hide_vte_cmd_passed_as_first_in_session(_pCtConfig->vteVisible, nullptr/*first_cmd_passed*/);
    show_hide_menubar(_pCtConfig->menubarVisible);
    show_hide_win_header(_pCtConfig->showNodeNameHeader);
    _ctWinHeader.nodeIcon.hide();
    _ctWinHeader.lockIcon.hide();
    _ctWinHeader.bookmarkIcon.hide();
    _ctWinHeader.ghostIcon.hide();

    menu_rebuild_toolbars(false);
    show_hide_statusbar(_pCtConfig->statusbarVisible);

    _ctStatusBar.progressBar.hide();
    _ctStatusBar.stopButton.hide();

    menu_set_visible_exit_app(_pCtConfig->systrayOn);

    auto pGtkSourceView = GTK_SOURCE_VIEW(_ctTextview.gobj());
    auto& textView = _ctTextview.mm();
    gtk_source_view_set_show_line_numbers(pGtkSourceView, _pCtConfig->showLineNumbers);
    gtk_source_view_set_insert_spaces_instead_of_tabs(pGtkSourceView, _pCtConfig->spacesInsteadTabs);
    gtk_source_view_set_tab_width(pGtkSourceView, _pCtConfig->tabsWidth);
    textView.set_indent(_pCtConfig->wrappingIndent);
    textView.set_pixels_above_lines(_pCtConfig->spaceAroundLines);
    textView.set_pixels_below_lines(_pCtConfig->spaceAroundLines);
    _ctTextview.set_pixels_inside_wrap(_pCtConfig->spaceAroundLines, _pCtConfig->relativeWrappedSpace);
    #if GTKMM_MAJOR_VERSION >= 4
    gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(textView.gobj()), _pCtConfig->scrollBeyondLastLine ? 400 : 0);
    textView.set_wrap_mode(_pCtConfig->lineWrapping ? Gtk::WrapMode::WORD_CHAR : Gtk::WrapMode::NONE);
    #else
    textView.set_wrap_mode(_pCtConfig->lineWrapping ? Gtk::WrapMode::WRAP_WORD_CHAR : Gtk::WrapMode::WRAP_NONE);
    #endif

    Glib::RefPtr<Gtk::Settings> pSettings = Gtk::Settings::get_default();
    if (2 != _pCtConfig->cursorBlink) {
        pSettings->property_gtk_cursor_blink() = _pCtConfig->cursorBlink;
    }
    pSettings->property_gtk_cursor_blink_timeout() = INT_MAX; /*otherwise the cursor stops blinking after 10 sec of inactivity*/
    if (2 != _pCtConfig->overlayScroll) {
//        Gtk::Settings::get_default()->property_gtk_overlay_scrolling() = _pCtConfig->overlayScroll;
        _scrolledwindowText.set_overlay_scrolling(static_cast<bool>(_pCtConfig->overlayScroll));
    }
    update_theme();
#if GTKMM_MAJOR_VERSION >= 4
    // Refresh shortcuts — works globally, no menu open needed
    _uCtMenu->refresh_shortcuts_gtk4();
    // Repopulate recent docs (toolbar dropdown + Gio::Menu) and bookmarks after config apply
    _uCtMenu->populate_recent_docs_menu4(_pRecentDocsMenuButton4, _pCtConfig->recentDocsFilepaths);
    _uCtMenu->update_recent_docs_gio_menu4(_pCtConfig->recentDocsFilepaths);
    menu_set_bookmark_menu_items();
#endif
}

void CtMainWin::config_update_data_from_curr_status()
{
    _ensure_curr_doc_in_recent_docs();
    _ctTextview.synch_spell_check_change_from_gspell_right_click_menu();
}

void CtMainWin::update_theme()
{
    Gtk::Settings::get_default()->property_gtk_application_prefer_dark_theme() = get_ct_config()->uiDarkMode;
    auto font_to_string = [](const Pango::FontDescription& font, const Glib::ustring&
#if defined(_WIN32)
                                                                                      fallbackFont
#endif /* _WIN32 */
                            )->std::string{
        // adds fallback font on Win32; on Linux, fonts work ok without explicit fallback
        // https://docs.gtk.org/gtk3/css-properties.html#font-properties
        // NOTE: {{ and }} are fmt::format escapes for { and }
        std::string retStr = fmt::format(" {{ font-family: \"{}\"", Glib::locale_from_utf8(font.get_family()));
#if defined(_WIN32)
        retStr += fmt::format(",\"{}\"", fallbackFont.raw());
#endif /* _WIN32 */
        const Pango::Style style_enum = font.get_style();
        const char* style_str = "normal";
        switch (style_enum) {
        #if GTKMM_MAJOR_VERSION >= 4
            case Pango::Style::OBLIQUE: style_str = "oblique"; break;
            case Pango::Style::ITALIC: style_str = "italic"; break;
        #else
            case Pango::Style::STYLE_OBLIQUE: style_str = "oblique"; break;
            case Pango::Style::STYLE_ITALIC: style_str = "italic"; break;
        #endif
            default: break;
        }
        const Pango::Stretch stretch_enum = font.get_stretch();
        const char* stretch_str = "normal";
        switch (stretch_enum) {
        #if GTKMM_MAJOR_VERSION >= 4
            case Pango::Stretch::ULTRA_CONDENSED: stretch_str = "ultra-condensed"; break;
            case Pango::Stretch::EXTRA_CONDENSED: stretch_str = "extra-condensed"; break;
            case Pango::Stretch::CONDENSED: stretch_str = "condensed"; break;
            case Pango::Stretch::SEMI_CONDENSED: stretch_str = "semi-condensed"; break;
            case Pango::Stretch::SEMI_EXPANDED: stretch_str = "semi-expanded"; break;
            case Pango::Stretch::EXPANDED: stretch_str = "expanded"; break;
            case Pango::Stretch::EXTRA_EXPANDED: stretch_str = "extra-expanded"; break;
            case Pango::Stretch::ULTRA_EXPANDED: stretch_str = "ultra-expanded"; break;
        #else
            case Pango::Stretch::STRETCH_ULTRA_CONDENSED: stretch_str = "ultra-condensed"; break;
            case Pango::Stretch::STRETCH_EXTRA_CONDENSED: stretch_str = "extra-condensed"; break;
            case Pango::Stretch::STRETCH_CONDENSED: stretch_str = "condensed"; break;
            case Pango::Stretch::STRETCH_SEMI_CONDENSED: stretch_str = "semi-condensed"; break;
            case Pango::Stretch::STRETCH_SEMI_EXPANDED: stretch_str = "semi-expanded"; break;
            case Pango::Stretch::STRETCH_EXPANDED: stretch_str = "expanded"; break;
            case Pango::Stretch::STRETCH_EXTRA_EXPANDED: stretch_str = "extra-expanded"; break;
            case Pango::Stretch::STRETCH_ULTRA_EXPANDED: stretch_str = "ultra-expanded"; break;
        #endif
            default: break;
        }
        const Pango::Variant variant_enum = font.get_variant();
        #if GTKMM_MAJOR_VERSION >= 4
        const char* variant_str = Pango::Variant::SMALL_CAPS == variant_enum ? "small-caps" : "normal";
        #else
        const char* variant_str = Pango::Variant::VARIANT_SMALL_CAPS == variant_enum ? "small-caps" : "normal";
        #endif
        retStr += fmt::format("; font-size: {}pt; font-weight: {}; font-style: {}; font-stretch: {}; font-variant: {}; }} ",
            std::to_string(font.get_size()/Pango::SCALE), std::to_string(font.get_weight()), style_str, stretch_str, variant_str);
        return retStr;
    };

    std::string rtFont = font_to_string(Pango::FontDescription(_pCtConfig->rtFont), _pCtConfig->fallbackFontFamily);
    std::string plFont = font_to_string(Pango::FontDescription(_pCtConfig->ptFont), _pCtConfig->fallbackFontFamily);
    std::string codeFont = font_to_string(Pango::FontDescription(_pCtConfig->codeFont), "monospace");
    std::string treeFont = font_to_string(Pango::FontDescription(_pCtConfig->treeFont), _pCtConfig->fallbackFontFamily);

    std::string css_str;
    css_str.reserve(1100);
    css_str += ".ct-view-panel.ct-view-rich-text" + rtFont;
    css_str += ".ct-view-panel.ct-view-plain-text" + plFont;
    css_str += ".ct-view-panel.ct-view-code" + codeFont;
    if (get_ct_config()->scrollBeyondLastLine) {
#if GTKMM_MAJOR_VERSION < 4
        css_str += ".ct-view-panel { padding-bottom: 400px; } ";
#endif
    }
    css_str += ".ct-cboxtoolbar { background-color: transparent; } ";
    css_str += ".ct-codebox.ct-view-plain-text" + plFont;
    css_str += ".ct-codebox.ct-view-code" + codeFont;
    css_str += ".ct-tree-panel" + treeFont;
    css_str += ".ct-table-light" + rtFont;
    css_str += " ";
    css_str += ".ct-tree-panel { color: " + _pCtConfig->ttDefFg + "; background-color: " + _pCtConfig->ttDefBg + "; } ";
    css_str += ".ct-tree-panel:selected { color: " + _pCtConfig->ttSelFg + "; background: " + _pCtConfig->ttSelBg + "; } ";
    css_str += ".ct-tree-scroll-panel { background-color: " + _pCtConfig->ttDefBg + "; } ";
    css_str += ".ct-header-panel { background-color: " + _pCtConfig->ttDefBg + "; } ";
    css_str += ".ct-header-panel button { margin: 2px; padding: 0 4px 0 4px; } ";

    css_str += ".ct-status-bar bar { margin: 0px; } ";
#if defined(_WIN32)
    // without this the progress bar height is 1 or 2 px, hardly visible (#2373)
    css_str += ".ct-status-bar progressbar trough, progressbar progress { min-height: 16px; } ";
#endif // _WIN32
    if (_pCtConfig->scrollSliderMin) {
        // scrollbar too thin (#2427)
        css_str += "scrollbar slider { " + fmt::format("min-width: {0}px; min-height: {0}px;", _pCtConfig->scrollSliderMin) + " } ";
    }
    css_str += ".ct-table-header-cell { font-weight: bold; } ";
    css_str += ".ct-table grid { background: #cccccc; border-style:solid; border-width: 1px; border-color: gray; } ";
    css_str += "toolbar { padding: 2px 2px 2px 2px; } ";
    css_str += "toolbar button { padding: 0px; } ";
#if GTKMM_MAJOR_VERSION >= 4
    css_str += ".ct-toolbar4 .ct-toolbar4-btn { margin: 0px; padding: 0px 2px 0px 2px; min-width: 20px; min-height: 20px; } ";
    css_str += ".ct-toolbar4 .ct-toolbar4-btn-group { margin: 0px; } ";
    css_str += ".ct-toolbar4 .ct-toolbar4-btn-left { border-radius: 3px 0px 0px 3px; padding: 0px 3px 0px 3px; margin-right: -1px; } ";
    css_str += ".ct-toolbar4 .ct-toolbar4-btn-right { border-radius: 0px 3px 3px 0px; padding: 0px 2px 0px 2px; border-left: 1px solid rgba(0,0,0,0.15); } ";
    css_str += ".ct-toolbar4 .ct-toolbar4-menu-btn { border-left: 2px solid rgba(0,0,0,0.2); padding: 0px 4px 0px 6px; } ";
    css_str += ".ct-toolbar4 separator.ct-toolbar4-separator { margin: 0px 3px 0px 3px; min-width: 1px; } ";
#endif
    css_str += "textview border { background-color: transparent; } "; // Loss of transparency with PNGs (#1402, #2132)
    if (get_ct_config()->uiDarkMode) {
        // Full flat dark theme for the win32 built-in GTK theme: prefer-dark-theme has
        // no effect on it, so every widget node is styled explicitly. Appended LAST so
        // it also wins over the user tree colors written into css_str above.
        css_str += R"css(
            /* one flat layer: every region shares the exact same background */
            window, .background, dialog, .dialog, menu, tooltip, .tooltip,
            headerbar, .titlebar, window.csd headerbar,
            menubar, toolbar, .toolbar, notebook, notebook > header, notebook tab,
            treeview.view, treeview, .ct-tree-panel, .ct-tree-scroll-panel, .ct-header-panel,
            statusbar, .ct-status-bar, infobar, scrolledwindow, viewport, frame, paned,
            box, grid, entry, spinbutton, .entry, .ct-view-panel, textview {
                background-color: #1e1e1e; color: #cccccc; background-image: none;
            }
            textview border { background-color: transparent; border: none; }
            headerbar, .titlebar { box-shadow: none; }
            /* hairline dividers between regions */
            menubar { border-bottom: none; }
            #MenuBarRow { background-color: #1e1e1e; border-bottom: 1px solid #4a4a4a; }
            #MenuBarRow button { min-height: 0; padding: 0px 2px; border: none; }
            toolbar, .toolbar { border-bottom: 1px solid #4a4a4a; padding: 0px; min-height: 0; }
            toolbar button, toolbar toolbutton { min-height: 0; padding: 0px; }
            .ct-status-bar { border-top: 1px solid #4a4a4a; }
            statusbar { border-top: none; }
            notebook > header { border-bottom: 1px solid #4a4a4a; }
            treeview header, treeview header button, .ct-header-panel { border-bottom: 1px solid #4a4a4a; }
            frame > border { border: 1px solid #4a4a4a; }
            paned > separator, paned separator { background-color: #4a4a4a; min-width: 1px; min-height: 1px; padding: 0; margin: 0; border: none; box-shadow: none; }
            separator, menu separator { background-color: #4a4a4a; }
            scrolledwindow, viewport, frame, textview, .ct-view-panel { border: none; }
            toolbar button { box-shadow: none; }
            toolbar separator { background-color: #4a4a4a; min-width: 1px; }
            entry, spinbutton, .entry { border: 1px solid #4a4a4a; border-radius: 2px; }
            /* two-level text contrast: main text bright, secondary text grey */
            label, menubar > menuitem, menu > menuitem, button, toolbar button,
            checkbutton, radiobutton, switch, combobox { color: #cccccc; }
            .dim-label, statusbar, .ct-status-bar, notebook tab,
            treeview header, treeview header button, .ct-header-panel,
            infobar, toolbar label { color: #858585; }
            notebook tab:checked { color: #cccccc; border-top: 1px solid #4c8bf5; }
            /* subtle interactions, no loud color blocks */
            menubar > menuitem { padding: 2px 6px; }
            menubar > menuitem:hover, menu > menuitem:hover { background-color: #2a2d2e; color: #cccccc; }
            menu { border: 1px solid #4a4a4a; border-radius: 4px; padding: 4px; }
            tooltip, .tooltip { border: 1px solid #4a4a4a; border-radius: 4px; }
            button, toolbar button { background-image: none; background-color: transparent; border: 1px solid transparent; border-radius: 3px; }
            button:hover, toolbar button:hover { background-color: #2a2d2e; }
            button:active, button:checked, toolbar button:checked { background-color: #33373a; }
            entry:focus, button:focus { border-color: #4c8bf5; }
            selection { background-color: #264f78; color: #ffffff; }
            treeview.view:selected, treeview:selected, .ct-tree-panel:selected { background-color: #264f78; color: #ffffff; }
            treeview.view:hover { background-color: #2a2d2e; }
            /* tree expander: understated so the node icons stay the visual focus */
            treeview.view.expander { color: #8b949e; opacity: 0.68; }
            treeview.view.expander:selected { opacity: 0.9; }
            toolbar image { opacity: 0.78; -gtk-icon-transform: scale(0.65); }
            scrollbar { background-color: transparent; border: none; }
            scrollbar trough { background-color: transparent; }
            scrollbar slider { background-color: #424242; border-radius: 0px; min-width: 8px; min-height: 8px; }
            scrollbar slider:hover { background-color: #5a5a5a; }
            dialog button, .dialog button { background-color: #2a2d2e; color: #cccccc; border-radius: 3px; }
            progressbar trough, scale trough { background-color: #4a4a4a; }
            progressbar progress { background-color: #4c8bf5; }
            combobox window, combobox menu { background-color: #1e1e1e; color: #cccccc; }
        )css";
    }
    else {
        // Unified flat light theme, same one-layer + hairline structure as dark mode.
        css_str += R"css(
            window, .background, dialog, .dialog, menu, tooltip, .tooltip,
            headerbar, .titlebar, window.csd headerbar {
                background-color: #e9ebee; color: #1f2328; background-image: none;
            }
            menubar, toolbar, .toolbar { background-color: #f3f4f6; color: #1f2328; background-image: none; }
            notebook, notebook > header, notebook tab { background-color: #e8ebef; color: #1f2328; background-image: none; }
            treeview.view, treeview, .ct-tree-panel, .ct-tree-scroll-panel, .ct-header-panel {
                background-color: #ffffff; color: #1f2328; background-image: none;
            }
            statusbar, .ct-status-bar, infobar { background-color: #dfe3e8; color: #656d76; background-image: none; }
            scrolledwindow, viewport, frame, paned, box, grid { background-color: transparent; }
            entry, spinbutton, .entry { background-color: #ffffff; color: #1f2328; background-image: none; }
            /* the editor keeps a dark background even inside the light theme */
            .ct-view-panel, textview { background-color: #1e1e1e; color: #cccccc; background-image: none; }
            textview border { background-color: transparent; border: none; }
            headerbar, .titlebar { box-shadow: none; }
            menubar { border-bottom: none; }
            #MenuBarRow { background-color: #f3f4f6; border-bottom: 1px solid #b8bec7; }
            #MenuBarRow button { min-height: 0; padding: 0px 2px; border: none; }
            toolbar, .toolbar { border-bottom: 1px solid #b8bec7; padding: 0px; min-height: 0; }
            toolbar button, toolbar toolbutton { min-height: 0; padding: 0px; }
            .ct-status-bar { border-top: 1px solid #b8bec7; }
            statusbar { border-top: none; }
            notebook > header { border-bottom: 1px solid #b8bec7; }
            treeview header, treeview header button, .ct-header-panel { border-bottom: 1px solid #b8bec7; }
            frame > border { border: 1px solid #b8bec7; }
            paned > separator, paned.wide > separator, paned.vertical > separator, paned.horizontal > separator {
                min-width: 1px; min-height: 1px; padding: 0; margin: 0; border: none; box-shadow: none;
                background-color: #b8bec7; background-image: none; -gtk-icon-source: none;
            }
            separator, menu separator { background-color: #b8bec7; }
            scrolledwindow, viewport, frame, textview, .ct-view-panel { border: none; }
            entry, spinbutton, .entry { border: 1px solid #b8bec7; border-radius: 2px; }
            label, menubar > menuitem, menu > menuitem, button, toolbar button,
            checkbutton, radiobutton, switch, combobox { color: #1f2328; }
            .dim-label, statusbar, .ct-status-bar, notebook tab,
            treeview header, treeview header button, .ct-header-panel,
            infobar, toolbar label { color: #6a737d; }
            notebook tab:checked { color: #1f2328; border-top: 1px solid #0064c8; }
            menubar > menuitem { padding: 2px 6px; }
            menubar > menuitem:hover, menu > menuitem:hover { background-color: #e2e6ea; color: #1a1f24; }
            menu { border: 1px solid #b8bec7; border-radius: 4px; padding: 4px; }
            tooltip, .tooltip { border: 1px solid #b8bec7; border-radius: 4px; }
            button, toolbar button { background-image: none; background-color: transparent; border: 1px solid transparent; border-radius: 3px; }
            button:hover, toolbar button:hover { background-color: #e2e6ea; }
            button:active, button:checked, toolbar button:checked { background-color: #d5dbe1; }
            entry:focus, button:focus { border-color: #0064c8; }
            selection { background-color: #0064c8; color: #ffffff; }
            treeview.view:selected, treeview:selected, .ct-tree-panel:selected { background-color: #cfe3f7; color: #1a1f24; }
            treeview.view:hover { background-color: #e2e6ea; }
            /* tree expander: understated so the node icons stay the visual focus */
            treeview.view.expander { color: #6a737d; opacity: 0.68; }
            treeview.view.expander:selected { opacity: 0.9; }
            toolbar image { opacity: 0.85; -gtk-icon-transform: scale(0.65); }
            scrollbar { background-color: transparent; border: none; }
            scrollbar trough { background-color: transparent; }
            scrollbar slider { background-color: #c1c1c1; border-radius: 0px; min-width: 8px; min-height: 8px; }
            scrollbar slider:hover { background-color: #a8a8a8; }
            dialog button, .dialog button { background-color: #e2e6ea; color: #1f2328; border-radius: 3px; }
            progressbar trough, scale trough { background-color: #b8bec7; }
            progressbar progress { background-color: #0064c8; }
            combobox window, combobox menu { background-color: #e9ebee; color: #1f2328; }
            .ct-project-panel-header-bar { border-bottom: 1px solid #b8bec7; padding: 2px 4px; }
            .ct-project-panel-header { font-weight: 600; color: #57606a; }
            .ct-project-search { border-top: 1px solid #b8bec7; border-radius: 0; padding: 4px 6px; }
        )css";
    }
    // shrink the tree expander itself: smaller footprint + thinner lighter glyph,
    // so the cherry node icons remain the visual focus (both themes share this)
    css_str += "treeview.view { -GtkTreeView-expander-size: 10; } ";
    css_str += "treeview.view.expander { -gtk-icon-transform: scale(0.72); margin: 0; padding: 0; } ";
    // the win32 built-in theme uses a tiny default font; apply an adjustable size
    // to every text-bearing node (the editor panels only carry font-family above)
    css_str += fmt::format(
        " window, menubar, menubar > menuitem, menu > menuitem, label, treeview.view, .ct-tree-panel, "
        " button, toolbar, entry, statusbar, checkbutton, combobox, notebook tab, dialog, .ct-view-panel "
        " {{ font-size: {}px; }} ", get_ct_config()->uiFontSize);
    //printf("css_str_len=%zu\n", css_str.size());

    if (_css_provider_theme) {
        #if GTKMM_MAJOR_VERSION >= 4
        Gtk::StyleContext::remove_provider_for_display(Gdk::Display::get_default(), _css_provider_theme);
        #else
        Gtk::StyleContext::remove_provider_for_screen(get_screen(), _css_provider_theme);
        #endif
    }
    _css_provider_theme = Gtk::CssProvider::create();
    #if GTKMM_MAJOR_VERSION >= 4
    gtk_css_provider_load_from_data(_css_provider_theme->gobj_copy(), css_str.c_str(), css_str.size());
    #else
    gtk_css_provider_load_from_data(_css_provider_theme->gobj_copy(), css_str.c_str(), css_str.size(), nullptr);
    #endif
    // _css_provider_theme->load_from_data(theme_css); second call of load_from_data erases css from the first call on mac
    #if GTKMM_MAJOR_VERSION >= 4
    Gtk::StyleContext::add_provider_for_display(Gdk::Display::get_default(), _css_provider_theme, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    #else
    get_style_context()->add_provider_for_screen(get_screen(), _css_provider_theme, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    #endif
}

Gtk::Box& CtMainWin::_init_status_bar()
{
    _ctStatusBar.statusId = _ctStatusBar.statusBar.get_context_id("");
    #if GTKMM_MAJOR_VERSION >= 4
    _ctStatusBar.frame.set_child(_ctStatusBar.progressBar);
    _ctStatusBar.stopButton.set_image_from_icon_name("ct_stop", Gtk::IconSize::INHERIT);
    _ctStatusBar.hbox.append(_ctStatusBar.cursorPos);
    _ctStatusBar.hbox.append(_ctStatusBar.statusBar);
    _ctStatusBar.hbox.append(_ctStatusBar.frame);
    _ctStatusBar.hbox.append(_ctStatusBar.stopButton);
    #else
    _ctStatusBar.frame.set_shadow_type(Gtk::SHADOW_NONE);
    _ctStatusBar.frame.add(_ctStatusBar.progressBar);
    _ctStatusBar.stopButton.set_image_from_icon_name("ct_stop", Gtk::ICON_SIZE_MENU);
    _ctStatusBar.hbox.pack_start(_ctStatusBar.cursorPos, false, false);
    _ctStatusBar.hbox.pack_start(_ctStatusBar.statusBar, true, true);
    _ctStatusBar.hbox.pack_start(_ctStatusBar.frame, false, true);
    _ctStatusBar.hbox.pack_start(_ctStatusBar.stopButton, false, true);
    #endif

    _ctStatusBar.hbox.get_style_context()->add_class("ct-status-bar");
    // todo: move to css
    #if GTKMM_MAJOR_VERSION < 4
    _ctStatusBar.frame.set_border_width(1);
    _ctStatusBar.statusBar.set_margin_top(0);
    _ctStatusBar.statusBar.set_margin_bottom(0);
    ((Gtk::Frame*)_ctStatusBar.statusBar.get_children()[0])->get_child()->set_margin_top(1);
    ((Gtk::Frame*)_ctStatusBar.statusBar.get_children()[0])->get_child()->set_margin_bottom(1);
    _ctStatusBar.hbox.set_border_width(0);
    #endif

    _ctStatusBar.stopButton.signal_clicked().connect([this](){
        _ctStatusBar.set_progress_stop(true);
        _ctStatusBar.stopButton.hide();
    });
    _ctStatusBar.set_progress_stop(false);
    return _ctStatusBar.hbox;
}

void CtMainWin::_sync_header_heights()
{
    // the tree's first row is the visual anchor: measure its background height and
    // pin the editor header and the file column nav bar to the same height
    Glib::signal_idle().connect([this]() -> bool {
        static int retries = 0;
        if (not _uCtTreeview or not _uCtTreestore or _uCtTreestore->get_store()->children().empty()) {
            return false;
        }
        Gtk::TreeViewColumn* pCol = _uCtTreeview->get_column(0);
        if (not pCol) {
            return false;
        }
        Gdk::Rectangle rect;
        _uCtTreeview->get_background_area(Gtk::TreeModel::Path("0"), *pCol, rect);
        const int h = rect.get_height();
        if (h < 10) {
            return ++retries < 30; // not laid out yet: retry on the next idle
        }
        retries = 0;
        _ctWinHeader.eventBox.set_size_request(-1, h);
        _ctWinHeader.headerBox.set_valign(Gtk::ALIGN_CENTER);
        _ctWinHeader.nameLabel.set_valign(Gtk::ALIGN_CENTER);

        return false;
    });
}

void CtMainWin::_init_welcome_page()
{
    _uCtWelcomePage.reset(new CtWelcomePage{});
    _uCtWelcomePage->signal_new_doc.connect([this]() {
        _uCtActions->file_new();
    });
    _uCtWelcomePage->signal_open_file.connect([this]() {
        _uCtActions->file_open();
    });
    _uCtWelcomePage->signal_open_folder.connect([this]() {
        _uCtActions->folder_open();
    });
    _uCtWelcomePage->signal_open_recent.connect([this](const std::string& filepath) {
        file_open(fs::path{filepath}, ""/*node*/, ""/*anchor*/);
    });
    _uCtWelcomePage->signal_remove_recent.connect([this](const std::string& filepath) {
        // only drop the list entry: the document on disk is left untouched
        _pCtConfig->recentDocsFilepaths.remove(fs::path{filepath});
        _pCtConfig->write_to_file();
        menu_set_items_recent_documents();
    });
    // realize the children first (show_all() is a no-op on a no_show_all widget),
    // then opt out of the parent's show_all() so visibility is ours to control
    _uCtWelcomePage->show_all();
    _uCtWelcomePage->set_no_show_all(true);
#if GTKMM_MAJOR_VERSION >= 4
    _vboxText.append(*_uCtWelcomePage);
#else
    _vboxText.pack_start(*_uCtWelcomePage, true, true);
#endif
    _uCtWelcomePage->hide();
}

void CtMainWin::_update_welcome_page_visibility()
{
    if (not _uCtWelcomePage) {
        return;
    }
    const bool want_welcome = _pCtConfig->showStartDialog
                              and _uCtStorage
                              and _uCtStorage->get_file_path().empty()
                              and not get_tree_store().get_iter_first();
    if (want_welcome) {
        _uCtWelcomePage->set_recent_docs(_pCtConfig->recentDocsFilepaths);
    }
    if (_uCtWelcomePage->get_visible() == want_welcome) {
        return;
    }
    _uCtWelcomePage->set_visible(want_welcome);
    _ctWinHeader.eventBox.set_visible(not want_welcome);
    _scrolledwindowText.set_visible(not want_welcome);
}

Gtk::EventBox& CtMainWin::_init_window_header()
{
    _ctWinHeader.nameLabel.set_margin_start(10);
    _ctWinHeader.nameLabel.set_margin_end(10);
#if GTKMM_MAJOR_VERSION >= 4
    _ctWinHeader.nameLabel.set_ellipsize(Pango::EllipsizeMode::MIDDLE);
    _ctWinHeader.lockIcon.set_from_icon_name("ct_locked");
#else
    _ctWinHeader.nameLabel.set_ellipsize(Pango::EllipsizeMode::ELLIPSIZE_MIDDLE);
    _ctWinHeader.lockIcon.set_from_icon_name("ct_locked", Gtk::ICON_SIZE_MENU);
#endif
    _ctWinHeader.nodeIcon.set_margin_start(2);
    _ctWinHeader.nodeIcon.hide();
    _ctWinHeader.lockIcon.set_margin_start(2);
    _ctWinHeader.lockIcon.hide();
#if GTKMM_MAJOR_VERSION >= 4
    _ctWinHeader.bookmarkIcon.set_from_icon_name("ct_pin");
#else
    _ctWinHeader.bookmarkIcon.set_from_icon_name("ct_pin", Gtk::ICON_SIZE_MENU);
#endif
    _ctWinHeader.bookmarkIcon.set_margin_start(2);
    _ctWinHeader.bookmarkIcon.hide();
#if GTKMM_MAJOR_VERSION >= 4
    _ctWinHeader.ghostIcon.set_from_icon_name("ct_ghost");
#else
    _ctWinHeader.ghostIcon.set_from_icon_name("ct_ghost", Gtk::ICON_SIZE_MENU);
#endif
    _ctWinHeader.ghostIcon.set_margin_start(2);
    _ctWinHeader.ghostIcon.hide();
#if GTKMM_MAJOR_VERSION >= 4
    _ctWinHeader.headerBox.append(_ctWinHeader.buttonBox);
    _ctWinHeader.headerBox.append(_ctWinHeader.nodeIcon);
    _ctWinHeader.headerBox.append(_ctWinHeader.lockIcon);
    _ctWinHeader.headerBox.append(_ctWinHeader.bookmarkIcon);
    _ctWinHeader.headerBox.append(_ctWinHeader.ghostIcon);
    _ctWinHeader.headerBox.append(_ctWinHeader.nameLabel);
    _ctWinHeader.nameLabel.set_hexpand(true);
    _ctWinHeader.eventBox.append(_ctWinHeader.headerBox);
#else
    _ctWinHeader.headerBox.pack_start(_ctWinHeader.buttonBox, false, false);
    _ctWinHeader.headerBox.pack_start(_ctWinHeader.nodeIcon, false, false);
    _ctWinHeader.headerBox.pack_start(_ctWinHeader.lockIcon, false, false);
    _ctWinHeader.headerBox.pack_start(_ctWinHeader.bookmarkIcon, false, false);
    _ctWinHeader.headerBox.pack_start(_ctWinHeader.ghostIcon, false, false);
    _ctWinHeader.headerBox.pack_start(_ctWinHeader.nameLabel, true, true);
    _ctWinHeader.headerBox.set_margin_end(8);
    _ctWinHeader.eventBox.add(_ctWinHeader.headerBox);
#endif
    _ctWinHeader.eventBox.get_style_context()->add_class("ct-header-panel");
    return _ctWinHeader.eventBox;
}

void CtMainWin::window_header_update()
{
    if (_no_gui) return;

    CtTreeIter currTreeIter = curr_tree_iter();

    std::string name = _pCtConfig->nodeNameHeaderShowFullPath ?
        CtMiscUtil::get_node_hierarchical_name(currTreeIter, " / ", false).c_str() : currTreeIter.get_node_name().c_str();
    std::string foreground = currTreeIter.get_node_foreground();
    foreground = foreground.empty() ? _pCtConfig->ttDefFg : foreground;
    _ctWinHeader.nameLabel.set_markup(
        "<span foreground=\"" + foreground + "\" font_desc=\"" + _pCtConfig->treeFont + "\" font_weight=\"bold\">" + str::xml_escape(name) + "</span>");
    CtTreeStore& ctTreestore = get_tree_store();
    const char* node_icon = ctTreestore.get_node_icon(
        ctTreestore.get_store()->iter_depth(currTreeIter),
        currTreeIter.get_node_syntax_highlighting(),
        currTreeIter.get_node_custom_icon_id());
    const int icon_size = ctTreestore.get_tree_icon_size();
    _ctWinHeader.nodeIcon.set(get_icon_theme()->load_icon(node_icon, icon_size));
    _ctWinHeader.nodeIcon.set_visible(true);
    _ctWinHeader.lockIcon.set(get_icon_theme()->load_icon("ct_locked", icon_size));
    _ctWinHeader.bookmarkIcon.set(get_icon_theme()->load_icon("ct_pin", icon_size));
    _ctWinHeader.ghostIcon.set(get_icon_theme()->load_icon("ct_ghost", icon_size));

    // update last visited buttons
    if (0 == _pCtConfig->nodesOnNodeNameHeader) {
#if GTKMM_MAJOR_VERSION >= 4
        while (auto pChild = _ctWinHeader.buttonBox.get_first_child()) {
            _ctWinHeader.buttonBox.remove(*pChild);
        }
#else
        for (auto pButton : _ctWinHeader.buttonBox.get_children()) {
            _ctWinHeader.buttonBox.remove(*pButton);
        }
#endif
    }
    else {
        // add more buttons if that is needed
#if GTKMM_MAJOR_VERSION >= 4
        int num_children = 0;
        for (auto pChild = _ctWinHeader.buttonBox.get_first_child(); pChild; pChild = pChild->get_next_sibling()) {
            ++num_children;
        }
        while (num_children < _pCtConfig->nodesOnNodeNameHeader) {
#else
        while ((int)_ctWinHeader.buttonBox.get_children().size() < _pCtConfig->nodesOnNodeNameHeader) {
#endif
            auto pButton = Gtk::manage(new Gtk::Button);
            auto pHBox = Gtk::manage(new Gtk::Box{Gtk::ORIENTATION_HORIZONTAL, 1});
            auto pImage = Gtk::manage(new Gtk::Image);
            auto pLabel = Gtk::manage(new Gtk::Label);
#if GTKMM_MAJOR_VERSION >= 4
            pHBox->append(*pImage);
            pHBox->append(*pLabel);
            pButton->set_child(*pHBox);
#else
            pHBox->pack_start(*pImage);
            pHBox->pack_start(*pLabel);
            pButton->add(*pHBox);
#endif
            auto f_on_click = [this](Gtk::Button* pButton) {
                auto node_id = _ctWinHeader.button_to_node_id.find(pButton);
                if (node_id != _ctWinHeader.button_to_node_id.end()) {
                    if (CtTreeIter tree_iter = get_tree_store().get_node_from_node_id(node_id->second)) {
                        _uCtTreeview->set_cursor_safe(tree_iter);
                    }
                    _ctTextview.mm().grab_focus();
                }
            };
            pButton->signal_clicked().connect(sigc::bind(f_on_click, pButton));
#if GTKMM_MAJOR_VERSION >= 4
            _ctWinHeader.buttonBox.append(*pButton);
            ++num_children;
#else
            _ctWinHeader.buttonBox.add(*pButton);
#endif
        }

        // update button labels and node_ids
        const gint64 curr_node_id = currTreeIter.get_node_id();
        int button_idx{0};
#if GTKMM_MAJOR_VERSION >= 4
        std::vector<Gtk::Widget*> buttons;
        for (auto pChild = _ctWinHeader.buttonBox.get_first_child(); pChild; pChild = pChild->get_next_sibling()) {
            buttons.push_back(pChild);
        }
#else
        std::vector<Gtk::Widget*> buttons = _ctWinHeader.buttonBox.get_children();
#endif
        const std::vector<gint64>& nodes = _ctStateMachine.get_visited_nodes_list();
        _ctWinHeader.button_to_node_id.clear();
        for (auto iter = nodes.rbegin(); iter != nodes.rend(); ++iter) {
            if (*iter == curr_node_id) continue;
            if (CtTreeIter ct_tree_iter = ctTreestore.get_node_from_node_id(*iter)) {
                Glib::ustring name = "<span font_desc=\"" + _pCtConfig->treeFont + "\">" + str::xml_escape(ct_tree_iter.get_node_name()) + "</span>";
                Glib::ustring tooltip = CtMiscUtil::get_node_hierarchical_name(ct_tree_iter, "/", false);
                if (auto pButton = dynamic_cast<Gtk::Button*>(buttons[buttons.size() - 1 - button_idx])) {
                    if (auto pHBox = dynamic_cast<Gtk::Box*>(pButton->get_child())) {
#if GTKMM_MAJOR_VERSION >= 4
                        std::vector<Gtk::Widget*> hbox_children;
                        for (auto pChild = pHBox->get_first_child(); pChild; pChild = pChild->get_next_sibling()) {
                            hbox_children.push_back(pChild);
                        }
#else
                        std::vector<Gtk::Widget*> hbox_children = pHBox->get_children();
#endif
                        for (auto pWidget : hbox_children) {
                            if (auto pLabel = dynamic_cast<Gtk::Label*>(pWidget)) {
                                pLabel->set_label(name);
                                pLabel->set_use_markup(true);
#if GTKMM_MAJOR_VERSION >= 4
                                pLabel->set_ellipsize(Pango::EllipsizeMode::END);
#else
                                pLabel->set_ellipsize(Pango::ELLIPSIZE_END);
#endif
                            }
                            else if (auto pImage = dynamic_cast<Gtk::Image*>(pWidget)) {
                                const char* node_icon = ctTreestore.get_node_icon(
                                    ctTreestore.get_store()->iter_depth(ct_tree_iter),
                                    ct_tree_iter.get_node_syntax_highlighting(),
                                    ct_tree_iter.get_node_custom_icon_id());
#if GTKMM_MAJOR_VERSION >= 4
                                pImage->set_from_icon_name(node_icon);
#else
                                pImage->set(get_icon_theme()->load_icon(node_icon, icon_size));
#endif
                            }
                            else {
                                spdlog::debug("? pLabel pImage");
                            }
                        }
                    }
                    else {
                        spdlog::debug("? pHBox");
                    }
                    pButton->set_tooltip_text(tooltip);
#if GTKMM_MAJOR_VERSION < 4
                    pButton->show_all();
#endif
                    _ctWinHeader.button_to_node_id[pButton] = *iter;
                }
                else {
                    spdlog::debug("? pButton");
                }
                ++button_idx;
                if (button_idx == _pCtConfig->nodesOnNodeNameHeader) {
                    break;
                }
            }
        }
        for (; button_idx < (int)buttons.size(); ++button_idx) {
            buttons[buttons.size() - 1 - button_idx]->hide();
        }
    }
}

void CtMainWin::window_header_update_lock_icon(const bool show)
{
    _ctWinHeader.lockIcon.set_visible(show);
}

void CtMainWin::window_header_update_ghost_icon(const bool show)
{
    _ctWinHeader.ghostIcon.set_visible(show);
}

void CtMainWin::window_header_update_bookmark_icon(const bool show)
{
    _ctWinHeader.bookmarkIcon.set_visible(show);
}

void CtMainWin::_resolve_bookmarks_submenus()
{
    if (_pMenuBar) {
        if (Gtk::MenuItem* pTreeMenuItem = CtMenu::find_menu_item(_pMenuBar, "TreeMenu")) {
            if (Gtk::Menu* pTreeMenu = pTreeMenuItem->get_submenu()) {
                _pBookmarksSubmenus[0] = CtMenu::find_menu_item(pTreeMenu, "BookmarksSubMenu");
            }
        }
        _pBookmarksSubmenus[2] = CtMenu::find_menu_item(_pMenuBar, "BookmarksMenu");
    }
    if (_uCtMenu) {
        if (Gtk::Menu* pPopupMenuTree = _uCtMenu->get_popup_menu(CtMenu::POPUP_MENU_TYPE::Node)) {
            _pBookmarksSubmenus[1] = CtMenu::find_menu_item(pPopupMenuTree, "BookmarksSubMenu");
        }
    }
}

void CtMainWin::menu_top_optional_bookmarks_enforce()
{
#if GTKMM_MAJOR_VERSION < 4
    auto pBookmarksMenu = dynamic_cast<Gtk::Widget*>(_pBookmarksSubmenus[2]);
    if (pBookmarksMenu) {
        pBookmarksMenu->set_visible(_pCtConfig->bookmarksInTopMenu);
    }
#else
    // GTK4: bookmark visibility handled differently
#endif
}

void CtMainWin::menu_update_bookmark_menu_item(bool is_bookmarked)
{
#if GTKMM_MAJOR_VERSION >= 4
        {
        auto a1 = _uCtMenu->find_action("node_bookmark");
        auto a2 = _uCtMenu->find_action("node_unbookmark");
    #if GTKMM_MAJOR_VERSION >= 4
        if (a1 && a1->signal_set_visible) a1->signal_set_visible(!is_bookmarked);
        if (a2 && a2->signal_set_visible) a2->signal_set_visible(is_bookmarked);
    #else
        if (a1 && a1->signal_set_visible) a1->signal_set_visible->emit(!is_bookmarked);
        if (a2 && a2->signal_set_visible) a2->signal_set_visible->emit(is_bookmarked);
    #endif
        }
#else
    // GTK3: bookmark menu update handled differently
    (void)is_bookmarked; // silence unused warning in GTK3
#endif
}

void CtMainWin::menu_update_doc_path_menu_item()
{
    if (auto action = _uCtMenu->find_action("doc_path_clip")) {
#if GTKMM_MAJOR_VERSION >= 4
        if (action->signal_set_visible) {
            action->signal_set_visible(not _uCtStorage->get_file_path().empty());
        }
#else
        if (action->signal_set_visible) {
            action->signal_set_visible->emit(not _uCtStorage->get_file_path().empty());
        }
#endif
    }
}

void CtMainWin::sync_welcome_page()
{
    if (_no_gui) {
        return;
    }
    _update_welcome_page_visibility();
}

void CtMainWin::menu_set_bookmark_menu_items()
{
    #if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)

    _resolve_bookmarks_submenus();

    std::list<std::tuple<gint64, Glib::ustring, const char*>> bookmarks;
    for (const gint64& node_id : _uCtTreestore->bookmarks_get()) {
        CtTreeIter ct_tree_iter = _uCtTreestore->get_node_from_node_id(node_id);
        bookmarks.push_back(std::make_tuple(node_id,
            ct_tree_iter.get_node_name(),
            _uCtTreestore->get_node_icon(_uCtTreestore->get_store()->iter_depth(ct_tree_iter),
                ct_tree_iter.get_node_syntax_highlighting(),
                ct_tree_iter.get_node_custom_icon_id())));
    }

    sigc::slot<void, gint64> bookmark_action = [&](gint64 node_id) {
        CtTreeIter tree_iter = _uCtTreestore->get_node_from_node_id(node_id);
        if (tree_iter) {
            _uCtTreeview->set_cursor_safe(tree_iter);
        }
    };
    for (unsigned i = 0; i < _pBookmarksSubmenus.size(); ++i) {
        if (_pBookmarksSubmenus[i]) {
            _pBookmarksSubmenus[i]->set_submenu(*_uCtMenu->build_bookmarks_menu(bookmarks, bookmark_action, 2 == i/*isTopMenu*/));
        }
    }
    #else
    // GTK4: update both the top-level Bookmarks menu and the Tree > Bookmarks submenu
    // via the Gio::Menu references captured during build_popover_menubar4().
    std::list<std::tuple<gint64, Glib::ustring, const char*>> bookmarks;
    for (const gint64& node_id : _uCtTreestore->bookmarks_get()) {
        CtTreeIter ct_tree_iter = _uCtTreestore->get_node_from_node_id(node_id);
        bookmarks.push_back(std::make_tuple(node_id,
            ct_tree_iter.get_node_name(),
            _uCtTreestore->get_node_icon(_uCtTreestore->get_store()->iter_depth(ct_tree_iter),
                ct_tree_iter.get_node_syntax_highlighting(),
                ct_tree_iter.get_node_custom_icon_id())));
    }
    _uCtMenu->update_bookmarks_gio_menu4(bookmarks);
    #endif
}

void CtMainWin::menu_set_items_recent_documents()
{
    if (not _pCtConfig->rememberRecentDocs) return;
    #if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
    sigc::slot<void, const std::string&> recent_doc_open_action = [&](const std::string& filepath){
        if (Glib::file_test(filepath, Glib::FILE_TEST_EXISTS)) {
            if (file_open(filepath, ""/*node*/, ""/*anchor*/)) {
                _pCtConfig->recentDocsFilepaths.move_or_push_front(fs_canonicalize_filename(filepath));
                menu_set_items_recent_documents();
            }
        }
        else {
            g_autofree gchar* title = g_strdup_printf(_("The Path %s does Not Exist"), str::xml_escape(filepath).c_str());
            CtDialogs::error_dialog(Glib::ustring{title}, *this);
            _pCtConfig->recentDocsFilepaths.move_or_push_back(fs_canonicalize_filename(filepath));
            menu_set_items_recent_documents();
        }
    };
    sigc::slot<void, const std::string&> recent_doc_rm_action = [&](const std::string& filepath){
        _pCtConfig->recentDocsFilepaths.remove(filepath);
        menu_set_items_recent_documents();
    };
    if (_pRecentDocsSubmenu) {
        Gtk::Menu* pMenu = _pRecentDocsSubmenu->get_submenu();
        delete pMenu;
        _pRecentDocsSubmenu->set_submenu(*_uCtMenu->build_recent_docs_menu(_pCtConfig->recentDocsFilepaths,
                                                                           recent_doc_open_action,
                                                                           recent_doc_rm_action));
    }
    if (_pRecentDocsMenuToolButton) {
        _pRecentDocsMenuToolButton->set_arrow_tooltip_text(_("Open a Recent CherryTree Document"));
        Gtk::Menu* pMenu = _pRecentDocsMenuToolButton->get_menu();
        delete pMenu;
        _pRecentDocsMenuToolButton->set_menu(*_uCtMenu->build_recent_docs_menu(_pCtConfig->recentDocsFilepaths,
                                                                               recent_doc_open_action,
                                                                               recent_doc_rm_action));
    }
    #else
    // GTK4: update both the toolbar recent-docs dropdown and the Gio::Menu recent-docs submenu.
    _uCtMenu->populate_recent_docs_menu4(_pRecentDocsMenuButton4, _pCtConfig->recentDocsFilepaths);
    _uCtMenu->update_recent_docs_gio_menu4(_pCtConfig->recentDocsFilepaths);
    #endif
}

void CtMainWin::menu_set_visible_exit_app(bool visible)
{
#if GTKMM_MAJOR_VERSION < 4
    if (auto quit_label = CtMenu::get_accel_label(CtMenu::find_menu_item(_pMenuBar, "quit_app"))) {
        quit_label->set_label(visible ? _("_Hide") : _("_Quit"));
        quit_label->set_tooltip_markup(visible ?  _("Hide the Window") : _("Quit the Application"));
    }
    CtMenu::find_menu_item(_pMenuBar, "exit_app")->set_visible(visible);
#else
    (void)visible; // systray not supported in GTK4
#endif
}

void CtMainWin::_build_quick_actions_in(Gtk::Box& box, bool reverse)
{
    box.set_spacing(2);
    auto add_button = [&box, this](const Glib::ustring& icon, const Glib::ustring& tip, std::function<void()> fn) {
        auto* pBtn = Gtk::manage(new Gtk::Button{});
#if GTKMM_MAJOR_VERSION >= 4
        pBtn->set_icon_name(icon);
        pBtn->set_has_frame(false);
#else
        try {
            auto pix = Gdk::Pixbuf::create_from_resource("/icons/" + icon + ".svg", 16, 16, false);
            pBtn->set_image(*Gtk::manage(new Gtk::Image{pix}));
        }
        catch (const Glib::Error& e) { spdlog::warn("quick icon failed {}: {}", icon.raw(), e.what().raw()); }
        catch (...) {}
        pBtn->set_relief(Gtk::RELIEF_NONE);
        // keep the buttons the same height as the menu bar items
        pBtn->set_size_request(20, 20);
        pBtn->set_margin_top(0);
        pBtn->set_margin_bottom(0);
#endif
        pBtn->set_tooltip_text(tip);
        pBtn->signal_clicked().connect(fn);
        box.pack_start(*pBtn, false, false, 2);
    };
    if (reverse) {
        // RTL row: packing in reverse keeps the visual order
        // tree, files, toolbar, fit from left to right
        add_button("ct_layout_fit", _("Fit Window to 60% of the Screen"), [this]{ fit_window_to_screen(); });
        add_button("ct_layout_toolbar", _("Show/Hide the Toolbar"), [this]{ get_ct_actions()->toggle_show_hide_toolbars(); });
        add_button("ct_layout_files", _("Show/Hide the File Area (Ctrl+B)"), [this]{ get_ct_actions()->toggle_show_hide_right_sidebar(); });
        add_button("ct_layout_tree", _("Show/Hide the Note Tree (F9)"), [this]{ get_ct_actions()->toggle_show_hide_tree(); });
        add_button("ct_open", "在资源管理器中打开当前节点文件夹", [this]{ open_current_node_folder(); });
        add_button("ct_directory", "在资源管理器中打开当前实例文件夹", [this]{ open_current_instance_folder(); });
    }
    else {
        add_button("ct_directory", "在资源管理器中打开当前实例文件夹", [this]{ open_current_instance_folder(); });
        add_button("ct_open", "在资源管理器中打开当前节点文件夹", [this]{ open_current_node_folder(); });
        add_button("ct_layout_tree", _("Show/Hide the Note Tree (F9)"), [this]{ get_ct_actions()->toggle_show_hide_tree(); });
        add_button("ct_layout_files", _("Show/Hide the File Area (Ctrl+B)"), [this]{ get_ct_actions()->toggle_show_hide_right_sidebar(); });
        add_button("ct_layout_toolbar", _("Show/Hide the Toolbar"), [this]{ get_ct_actions()->toggle_show_hide_toolbars(); });
        add_button("ct_layout_fit", _("Fit Window to 60% of the Screen"), [this]{ fit_window_to_screen(); });
    }
}

void CtMainWin::fit_window_to_screen()
{
#if GTKMM_MAJOR_VERSION >= 4
    auto rDisplay = get_display();
    if (not rDisplay) return;
    auto rMonitor = rDisplay->get_monitor_at_surface(get_surface());
    if (not rMonitor) return;
    const auto workarea = rMonitor->get_workarea();
    const int x = workarea.get_x();
    const int y = workarea.get_y();
    const int availW = workarea.get_width();
    const int availH = workarea.get_height();
#else
    if (is_maximized()) {
        unmaximize();
    }
    auto rScreen = get_screen();
    GdkRectangle workarea{0, 0, 0, 0};
    if (rScreen and get_window()) {
        gdk_screen_get_monitor_workarea(rScreen->gobj(), rScreen->get_monitor_at_window(get_window()), &workarea);
    }
    const int x = workarea.x;
    const int y = workarea.y;
    const int availW = workarea.width > 0 ? workarea.width : 1024;
    const int availH = workarea.height > 0 ? workarea.height : 768;
#endif
    const int width = std::max(640, (int)(availW * 0.6));
    const int height = std::max(480, (int)(availH * 0.6));
#if GTKMM_MAJOR_VERSION >= 4
    set_default_size(width, height);
#else
    resize(width, height);
    move(x + (availW - width) / 2, y + (availH - height) / 2);
#endif
}

void CtMainWin::menu_rebuild_toolbars(bool new_toolbar)
{
    if (new_toolbar) {
        #if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
        _pRecentDocsMenuToolButton = nullptr;
        _pSaveToolButton = nullptr;
        for (auto pToolbar : _pToolbars) {
            _vboxMain.remove(*pToolbar);
        }
        _pToolbars = _uCtMenu->build_toolbars(_pRecentDocsMenuToolButton, _pSaveToolButton);
        for (auto toolbar = _pToolbars.rbegin(); toolbar != _pToolbars.rend(); ++toolbar) {
            _vboxMain.pack_start(*(*toolbar), false, false);
            if (not _pCtConfig->menubarInTitlebar) {
                _vboxMain.reorder_child(*(*toolbar), 1);
            }
            else {
                _vboxMain.reorder_child(*(*toolbar), 0);
            }
        }
        menu_set_items_recent_documents();
        window_title_update();
#if GTKMM_MAJOR_VERSION < 4
        for (auto pToolbar : _pToolbars) {
            pToolbar->show_all();
        }
#endif
        #else
        // For GTK4, remove existing Box toolbars and rebuild
        // Assuming they were added just before _vPaned
        // (we keep it simple: no reorder here)
        // A more advanced approach would track them explicitly.
        Gtk::MenuButton* recentBtn{}; Gtk::Button* saveBtn{};
        auto toolbars4 = _uCtMenu->build_toolbars4(recentBtn, saveBtn);
        for (auto pBox : toolbars4) {
#if GTKMM_MAJOR_VERSION >= 4
            _vboxMain.prepend(*pBox);
#else
            _vboxMain.pack_start(*pBox, false, false);
            pBox->show_all();
#endif
        }
        window_title_update();
        #endif
    }

    #if GTKMM_MAJOR_VERSION < 4 && !defined(GTKMM_DISABLE_DEPRECATED)
    show_hide_toolbars(_pCtConfig->toolbarVisible);
    for (auto pToolbar : _pToolbars) {
        pToolbar->set_toolbar_style(Gtk::ToolbarStyle::TOOLBAR_ICONS);
    }
    set_toolbars_icon_size(_pCtConfig->toolbarIconSize);
    #endif
}

void CtMainWin::update_project_panel()
{
    if (not _uCtTreestore) {
        // called from the constructor before the note tree exists; window_87_init refreshes the panel later
        return;
    }
    // workspace is bound to the opened document: each doc has its own <doc>.ctws sidecar
    const std::string docPath = _uCtStorage ? _uCtStorage->get_file_path().string() : std::string{};
    // the panel itself is no longer packed into the layout (the note tree IS the
    // workspace tree now); it stays alive as the mount/monitor controller
    const bool docChanged = _uCtProjectPanel->attach_to_doc(docPath);
    const std::string root = _mirror_mount_root();
    const bool showWorkspace = not root.empty() and _pCtConfig->rightSidebarVisible;
    const bool becameVisible = showWorkspace and not _uCtWorkspaceBrowser->get_visible();
    // third column: the file manager always shows the instance root / node folder.
    // Reset on document switch too, otherwise it keeps the previous document's
    // last browsed subfolder and no longer matches the newly opened instance.
    _uCtWorkspaceBrowser->set_visible(showWorkspace);
    if (not root.empty() and (docChanged or becameVisible)) {
        _uCtWorkspaceBrowser->browse_path(root, true/*isDir*/);
    }
    if (docChanged and root.empty()) {
        // instance closed: drop the stale path so the next document starts clean
        _uCtWorkspaceBrowser->clear_view();
    }
}

void CtMainWin::show_workspace_entry(const std::string& path, bool isDir)
{
    if (_uCtWorkspaceBrowser) {
        _uCtWorkspaceBrowser->browse_path(path, isDir);
    }
}

void CtMainWin::show_hide_right_sidebar(bool visible)
{
    _pCtConfig->rightSidebarVisible = visible;
    update_project_panel();
}

void CtMainWin::config_switch_tree_side()
{
    auto tree_width = _vboxTree.get_width();

#if GTKMM_MAJOR_VERSION >= 4
    if (_pCtConfig->treeRightSide) {
        _hPaned.set_start_child(_hPanedFiles);
        _hPaned.set_end_child(_vboxTree);
        _hPaned.set_position(_hPanedFiles.get_width() - tree_width);
    }
    else {
        _hPaned.set_start_child(_vboxTree);
        _hPaned.set_end_child(_hPanedFiles);
        _hPaned.set_position(tree_width);
    }
#else
    _hPaned.remove(_vboxTree);
    _hPaned.remove(_hPanedFiles);
    if (_pCtConfig->treeRightSide) {
        _hPaned.pack1(_hPanedFiles, Gtk::EXPAND);
        _hPaned.pack2(_vboxTree, Gtk::FILL);
        _hPaned.property_position() = _hPanedFiles.get_width() - tree_width;
    }
    else {
        _hPaned.pack1(_vboxTree, Gtk::FILL);
        _hPaned.pack2(_hPanedFiles, Gtk::EXPAND);
        _hPaned.property_position() = tree_width;
    }
#endif
    // Always save tree_width so hpanedPos is the stable FILL child width in both configurations.
    _pCtConfig->hpanedPos = tree_width;
}

void CtMainWin::_zoom_tree(const std::optional<bool> is_increase)
{
#if GTKMM_MAJOR_VERSION >= 4
    // GTK4: get font from config instead of style context
    Pango::FontDescription fontDesc(_pCtConfig->treeFont);
    const int size_pre = fontDesc.get_size() / Pango::SCALE;
#else
    Glib::RefPtr<Gtk::StyleContext> pContext = _uCtTreeview->get_style_context();
    const Pango::FontDescription fontDesc = pContext->get_font(pContext->get_state());
    const int size_pre = fontDesc.get_size() / Pango::SCALE;
#endif
    int size_new = 0;
    if (is_increase.has_value()) {
        if (0 == _pCtConfig->treeResetFontSize) {
            _pCtConfig->treeResetFontSize = size_pre;
            spdlog::debug("{} set reset to {}", __FUNCTION__, size_pre);
        }
        size_new = size_pre + (is_increase.value() ? 1 : -1);
    }
    else {
        // it's a reset
        if (0 == _pCtConfig->treeResetFontSize || size_pre == _pCtConfig->treeResetFontSize) {
            spdlog::debug("{} reset not necessary", __FUNCTION__);
        }
        else {
            size_new = _pCtConfig->treeResetFontSize;
        }
    }
    if (size_new > 0) {
        if (size_new < 6) size_new = 6;
        _pCtConfig->treeFont = CtFontUtil::get_font_str(CtFontUtil::get_font_family(_pCtConfig->treeFont), size_new);
#if GTKMM_MAJOR_VERSION >= 4
    emit_app_apply_for_each_window([](CtMainWin* win) {
        win->update_theme();
        win->window_header_update();
        win->get_tree_store().update_nodes_icon(Gtk::TreeModel::iterator{}, false);
    });
#else
    signal_app_apply_for_each_window([](CtMainWin* win) {
        win->update_theme();
        win->window_header_update();
        win->get_tree_store().update_nodes_icon(Gtk::TreeModel::iterator{}, false);
    });
#endif
    }
}

void CtMainWin::reset()
{
    auto on_scope_exit = scope_guard([&](void*) { user_active() = true; });
    user_active() = false;

    _ctStateMachine.reset();

    _uCtStorage.reset(CtStorageControl::create_dummy_storage(this));

    _reset_CtTreestore_CtTreeview();

    _latestStatusbarUpdateTime.clear();
#if GTKMM_MAJOR_VERSION < 4
    for (auto pButton : _ctWinHeader.buttonBox.get_children()) {
        pButton->hide();
    }
#endif
    _ctWinHeader.nameLabel.set_markup("");
    _ctWinHeader.nodeIcon.set_visible(false);
    window_header_update_lock_icon(false);
    window_header_update_ghost_icon(false);
    window_header_update_bookmark_icon(false);
    menu_set_bookmark_menu_items();
    {
        auto a = _uCtMenu->find_action("ct_vacuum");
    #if GTKMM_MAJOR_VERSION >= 4
        if (a && a->signal_set_visible) a->signal_set_visible(false);
    #else
        if (a && a->signal_set_visible) a->signal_set_visible->emit(false);
    #endif
    }
    menu_update_doc_path_menu_item();
    menu_top_optional_bookmarks_enforce();

    update_window_save_not_needed();
    _ctTextview.set_buffer(Glib::RefPtr<Gtk::TextBuffer>{});
    _ctTextview.set_spell_check(false);
    if (not _no_gui) {
        _ctTextview.mm().set_sensitive(false);
    }
}

void CtMainWin::prepare_for_new_instance()
{
    // a blank window (welcome page showing) has no text buffer: give the editor
    // one before the first node is added, otherwise applying the node buffer to
    // the never-realized text view crashes
    if (not _ctTextview.get_buffer()) {
        _ctTextview.set_buffer(Gtk::TextBuffer::create(_rGtkTextTagTable));
    }
    if (not _no_gui) {
        _ctTextview.mm().set_sensitive(true);
    }
}

void CtMainWin::close_instance()
{
    // "close folder" semantics: ask about pending changes, then drop the document
    // together with its per-document workspace (.ctws) and show the welcome page
    if (not file_save_ask_user()) {
        return;
    }
    reset();
    update_project_panel(); // doc path is empty now: unbind the workspace
    window_title_update();
}

void CtMainWin::update_selected_node_statusbar_info()
{
    if (_isUpdatingStatusbarInfo or force_exit()) {
        return;
    }
    _isUpdatingStatusbarInfo = true;
    auto on_scope_exit = scope_guard([this](void*) { _isUpdatingStatusbarInfo = false; });

    CtTreeIter treeIter = curr_tree_iter();
    Glib::ustring statusbar_text;
    if (not treeIter) {
        statusbar_text = _("No Node is Selected");
    }
    else {
        const std::string separator_text{"  -  "};
        statusbar_text = Glib::ustring{_("Node Type")} + _(": ");
        const std::string syntaxHighl = treeIter.get_node_syntax_highlighting();
        if (CtConst::RICH_TEXT_ID == syntaxHighl) {
            statusbar_text += _("Rich Text");
        }
        else if (CtConst::PLAIN_TEXT_ID == syntaxHighl) {
            statusbar_text += _("Plain Text");
        }
        else {
            statusbar_text += syntaxHighl;
        }
        if (not treeIter.get_node_tags().empty()) {
            statusbar_text += separator_text + _("Tags") + _(": ") + treeIter.get_node_tags();
        }
        if (_pCtConfig->enableSpellCheck && treeIter.get_node_is_text()) {
            statusbar_text += separator_text + _("Spell Check") + _(": ") + _pCtConfig->spellCheckLang;
        }
        if (_pCtConfig->wordCountOn and _uCtActions) {
            const int words_count = _uCtActions->get_word_count_for_statusbar();
            statusbar_text += separator_text + _("Word Count") + _(": ") + std::to_string(words_count);
        }
        if (treeIter.get_node_creating_time() > 0) {
            const Glib::ustring timestamp_creation = str::time_format(_pCtConfig->timestampFormat, treeIter.get_node_creating_time());
            statusbar_text += separator_text + _("Date Created") + _(": ") + timestamp_creation;
        }
        if (treeIter.get_node_modification_time() > 0) {
            const Glib::ustring timestamp_lastsave = str::time_format(_pCtConfig->timestampFormat, treeIter.get_node_modification_time());
            statusbar_text += separator_text + _("Date Modified") + _(": ") + timestamp_lastsave;
        }
        size_t direct_children_count{0};
        for (auto child_iter = treeIter->children().begin(); child_iter != treeIter->children().end(); ++child_iter) {
            ++direct_children_count;
        }
        const size_t total_children_count = treeIter.get_children_node_ids().size();
        statusbar_text += separator_text + _("Subnodes") + _(": ") + std::to_string(direct_children_count);
        if (direct_children_count != total_children_count) {
            statusbar_text += CtConst::CHAR_SLASH + std::to_string(total_children_count);
        }
    }
    _ctStatusBar.update_status(statusbar_text);
}

void CtMainWin::tree_node_paste_from_other_window(CtMainWin* pWinToCopyFrom, gint64 nodeIdToCopyFrom)
{
    if (not pWinToCopyFrom) {
        CtDialogs::warning_dialog(_("No Previous Node Copy Was Performed During This Session or the Source Tree is No Longer Available."), *this);
        return;
    }
    CtTreeStore& other_ct_tree_store = pWinToCopyFrom->get_tree_store();
    CtTreeIter   other_ct_tree_iter = other_ct_tree_store.get_node_from_node_id(nodeIdToCopyFrom);
    if (not other_ct_tree_iter) {
        CtDialogs::warning_dialog(_("The Source Tree Node is No Longer Available."), *this);
        return;
    }
    _uCtActions->node_subnodes_paste2(other_ct_tree_iter, pWinToCopyFrom);
}

// ---------- notebook-tree <-> workspace mirror link (matched by names)

std::string CtMainWin::_mirror_mount_root() const
{
    // an instance lives inside its own root folder: the .ctb document itself
    // is in that folder, and every node mirrors a directory under it
    if (_uCtStorage) {
        const fs::path& docPath = _uCtStorage->get_file_path();
        if (not docPath.empty() and docPath.is_absolute()) {
            return docPath.parent_path().string();
        }
    }
    const std::vector<std::string>& mounts = _uCtProjectPanel->get_mounts();
    return mounts.empty() ? std::string{} : mounts.front();
}

std::vector<Glib::ustring> CtMainWin::_mirror_name_chain_of(Gtk::TreeModel::iterator nodeIter)
{
    std::vector<Glib::ustring> chain;
    CtTreeIter ctIter = get_tree_store().to_ct_tree_iter(nodeIter);
    while (ctIter) {
        chain.push_back(ctIter.get_node_name());
        ctIter = ctIter.parent();
    }
    std::reverse(chain.begin(), chain.end());
    return chain;
}

std::vector<Glib::ustring> CtMainWin::_mirror_chain_from_path(const std::string& fsPath)
{
    std::vector<Glib::ustring> chain;
    const std::string mountRoot = _mirror_mount_root();
    if (mountRoot.empty() or fsPath.size() <= mountRoot.size()
        or fsPath.compare(0, mountRoot.size(), mountRoot) != 0) {
        return chain;
    }
    const std::string rest = fsPath.substr(mountRoot.size() + 1);
    size_t start = 0;
    while (start < rest.size()) {
        const size_t pos = rest.find(G_DIR_SEPARATOR_S, start);
        if (pos == std::string::npos) {
            chain.push_back(rest.substr(start));
            break;
        }
        chain.push_back(rest.substr(start, pos - start));
        start = pos + 1;
    }
    return chain;
}

Gtk::TreeModel::iterator CtMainWin::_mirror_find_node_by_chain(const std::vector<Glib::ustring>& chain)
{
    if (chain.empty()) {
        return Gtk::TreeModel::iterator{};
    }
    CtTreeStore& ts = get_tree_store();
    std::function<Gtk::TreeModel::iterator(const Gtk::TreeNodeChildren&, size_t)> findLevel =
        [&findLevel, &ts, &chain](const Gtk::TreeNodeChildren& level, size_t depth) -> Gtk::TreeModel::iterator {
            for (auto& row : level) {
                // byte-wise compare, see mirror_sync_dir_to_nodes
                if (ts.to_ct_tree_iter(row).get_node_name().raw() == chain[depth].raw()) {
                    if (depth + 1 == chain.size()) {
                        return row;
                    }
                    return findLevel(row.children(), depth + 1);
                }
            }
            return Gtk::TreeModel::iterator{};
        };
    return findLevel(ts.get_store()->children(), 0);
}

void CtMainWin::_mirror_reveal_folder()
{
    if (_mirrorBusy or not _uCtWorkspaceBrowser or not _uCtWorkspaceBrowser->get_visible()) {
        return;
    }
    const std::string root = _mirror_mount_root();
    if (root.empty()) {
        return;
    }
    const std::vector<Glib::ustring> chain = _mirror_name_chain_of(curr_tree_iter());
    if (chain.empty()) {
        return;
    }
    std::string fsPath = root;
    for (const Glib::ustring& name : chain) {
        fsPath = Glib::build_filename(fsPath, name);
    }
    if (not Glib::file_test(fsPath, Glib::FILE_TEST_IS_DIR)) {
        // every node owns a folder: create it on demand if it is missing
        // (e.g. the node was just created before the document had a path)
        g_mkdir_with_parents(fsPath.c_str(), 0755);
    }
    _mirrorBusy = true;
    _uCtWorkspaceBrowser->browse_path(fsPath, true/*isDir*/);
    _mirrorBusy = false;
}

void CtMainWin::open_current_instance_folder()
{
    const std::string root = _mirror_mount_root();
    if (root.empty() or not Glib::file_test(root, Glib::FILE_TEST_IS_DIR)) {
        return; // instance not saved on disk yet
    }
    fs::open_folderpath(fs::path{root}, get_ct_config());
}

void CtMainWin::open_current_node_folder()
{
    const std::string root = _mirror_mount_root();
    if (root.empty()) {
        return;
    }
    const std::vector<Glib::ustring> chain = _mirror_name_chain_of(curr_tree_iter());
    if (chain.empty()) {
        return;
    }
    std::string fsPath = root;
    for (const Glib::ustring& name : chain) {
        fsPath = Glib::build_filename(fsPath, name);
    }
    if (not Glib::file_test(fsPath, Glib::FILE_TEST_IS_DIR)) {
        g_mkdir_with_parents(fsPath.c_str(), 0755);
    }
    if (Glib::file_test(fsPath, Glib::FILE_TEST_IS_DIR)) {
        fs::open_folderpath(fs::path{fsPath}, get_ct_config());
    }
}

void CtMainWin::mirror_delete_folder_for_node(Gtk::TreeModel::iterator nodeIter)
{
    const std::string root = _mirror_mount_root();
    if (not nodeIter or root.empty()) {
        return;
    }
    const std::vector<Glib::ustring> chain = _mirror_name_chain_of(nodeIter);
    if (chain.empty()) {
        return;
    }
    std::string fsPath = root;
    for (const Glib::ustring& name : chain) {
        fsPath = Glib::build_filename(fsPath, name);
    }
    const fs::path folderPath{fsPath};
    try {
        if (not fs::is_directory(folderPath)) {
            return; // nothing mirrored on disk (or it is a plain file): do not touch it
        }
        _mirrorBusy = true;
        fs::remove_all(folderPath);
        spdlog::debug("mirror deleted folder {}", fsPath);
        // rebuild the panel tree; keep _mirrorBusy on so the rebuild does not
        // bounce the notebook cursor around via selection signals
        _uCtProjectPanel->refresh();
    }
    catch (const std::exception& e) {
        spdlog::warn("mirror delete failed for {}: {}", fsPath, e.what());
    }
    _mirrorBusy = false;
}
void CtMainWin::_mirror_on_folder_selected(const std::string& fsPath)
{
    if (_mirrorBusy) {
        return;
    }
    const std::vector<Glib::ustring> chain = _mirror_chain_from_path(fsPath);
    if (chain.empty()) {
        return; // the mount root itself or a foreign path: no notebook mirror
    }
    Gtk::TreeModel::iterator nodeIter = _mirror_find_node_by_chain(chain);
    if (nodeIter) {
        _mirrorBusy = true;
        get_tree_view().set_cursor_safe(nodeIter);
        _mirrorBusy = false;
    }
}

void CtMainWin::_mirror_on_folder_created(const std::string& fsPath)
{
    const std::vector<Glib::ustring> chain = _mirror_chain_from_path(fsPath);
    if (chain.empty()) {
        return;
    }
    // already mirrored?
    if (_mirror_find_node_by_chain(chain)) {
        return;
    }
    // the parent chain must exist; a folder directly under the mount root
    // mirrors a new top-level notebook node
    Gtk::TreeModel::iterator parentIter;
    if (chain.size() > 1) {
        parentIter = _mirror_find_node_by_chain(std::vector<Glib::ustring>(chain.begin(), chain.end() - 1));
        if (not parentIter) {
            return; // no matching parent in the notebook tree: do not guess
        }
    }
    CtTreeStore& ts = get_tree_store();
    CtNodeData nodeData{};
    nodeData.name = chain.back();
    nodeData.syntax = CtConst::RICH_TEXT_ID;
    nodeData.pTextBuffer = get_new_text_buffer();
    nodeData.tsCreation = nodeData.tsLastSave = std::time(nullptr);
    nodeData.nodeId = ts.node_id_get();
    Gtk::TreeModel::iterator newIter = parentIter ? ts.append_node(&nodeData, &parentIter)
                                                  : ts.append_node(&nodeData);
    ts.to_ct_tree_iter(newIter).pending_new_db_node();
    ts.nodes_sequences_fix(newIter->parent(), false);
    update_window_save_needed();
}

void CtMainWin::mirror_create_folder_from_node(const Gtk::TreeModel::iterator& nodeIter)
{
    const std::string root = _mirror_mount_root();
    if (not nodeIter or root.empty()) {
        return;
    }
    const std::vector<Glib::ustring> chain = _mirror_name_chain_of(nodeIter);
    if (chain.empty()) {
        return;
    }
    std::string fsPath = root;
    for (const Glib::ustring& name : chain) {
        fsPath = Glib::build_filename(fsPath, name);
    }
    g_mkdir_with_parents(fsPath.c_str(), 0755); // no-op when it already exists
    if (_uCtWorkspaceBrowser and _uCtWorkspaceBrowser->get_visible()) {
        _uCtWorkspaceBrowser->browse_path(fsPath, true/*isDir*/);
    }
}

int CtMainWin::mirror_sync_dir_to_nodes(const std::string& fsPath, const bool recursive)
{
    static constexpr int kMaxNewNodes = 2000;
    const std::string root = _mirror_mount_root();
    if (root.empty() or fsPath.empty() or not _uCtTreestore) {
        return 0;
    }
    const std::vector<Glib::ustring> chain = _mirror_chain_from_path(fsPath);
    if (chain.empty() and fsPath != root) {
        return 0; // outside the instance folder
    }
    CtTreeStore& ts = get_tree_store();
    Gtk::TreeModel::iterator parentIter;
    Gtk::TreeModel::iterator lastIter;
    int created = 0;
    // top-down: every folder of the path must have its node, missing ones are added
    for (const Glib::ustring& name : chain) {
        Gtk::TreeModel::iterator found;
        const Gtk::TreeNodeChildren level = parentIter ? parentIter->children() : ts.get_store()->children();
        for (auto& row : level) {
            // byte-wise compare: Glib::ustring's operator== applies unicode
            // normalization, which reports equal-looking CJK names as different
            if (ts.to_ct_tree_iter(row).get_node_name().raw() == name.raw()) {
                found = row;
                break;
            }
        }
        if (not found) {
            if (created >= kMaxNewNodes) {
                spdlog::warn("mirror sync stopped after {} new nodes ({})", created, fsPath);
                break;
            }
            CtNodeData nodeData{};
            nodeData.name = name;
            nodeData.syntax = CtConst::RICH_TEXT_ID;
            nodeData.pTextBuffer = get_new_text_buffer();
            nodeData.tsCreation = nodeData.tsLastSave = std::time(nullptr);
            nodeData.nodeId = ts.node_id_get();
            found = parentIter ? ts.append_node(&nodeData, &parentIter) : ts.append_node(&nodeData);
            ts.to_ct_tree_iter(found).pending_new_db_node();
            ++created;
        }
        parentIter = found;
        lastIter = found;
    }
    if (created > 0 and lastIter) {
        ts.nodes_sequences_fix(lastIter->parent(), false);
        update_window_save_needed();
    }
    if (not chain.empty() and not recursive) {
        return created; // only the folder itself was requested
    }
    if (created >= kMaxNewNodes) {
        return created;
    }
    // each subfolder mirrors a child node as well (folders copied in from the OS);
    // for the instance folder itself this walks its direct children only
    try {
        Glib::Dir dir{fsPath};
        for (const std::string& childName : dir) {
            const std::string childPath = Glib::build_filename(fsPath, childName);
            if (not Glib::file_test(childPath, Glib::FILE_TEST_IS_DIR)) {
                continue;
            }
            created += mirror_sync_dir_to_nodes(childPath, recursive);
            if (created >= kMaxNewNodes) {
                break;
            }
        }
    }
    catch (const Glib::Error& e) {
        spdlog::warn("mirror sync cannot list {}: {}", fsPath, e.what().raw());
    }
    return created;
}

void CtMainWin::mirror_rename_folder_to_node(const std::string& oldPath, const std::string& newPath)
{
    if (_mirrorBusy) {
        return;
    }
    const std::vector<Glib::ustring> chain = _mirror_chain_from_path(oldPath);
    if (chain.empty()) {
        return;
    }
    Gtk::TreeModel::iterator nodeIter = _mirror_find_node_by_chain(chain);
    if (not nodeIter) {
        return; // legacy folder without a mirrored node: leave the tree untouched
    }
    const Glib::ustring newName = Glib::path_get_basename(newPath);
    CtTreeIter ctIter = get_tree_store().to_ct_tree_iter(nodeIter);
    if (ctIter.get_node_name().raw() == newName.raw()) {
        return;
    }
    _mirrorBusy = true;
    ctIter.set_node_name(newName);
    get_tree_store().update_node_aux_icon(nodeIter);
    ctIter.pending_edit_db_node_prop();
    update_window_save_needed(CtSaveNeededUpdType::npro, false, &ctIter);
    _mirrorBusy = false;
}

void CtMainWin::mirror_rename_folder_for_node(const std::vector<Glib::ustring>& oldChain, const Glib::ustring& newName)
{
    if (_mirrorBusy) {
        return; // the folder was already renamed from the file browser side
    }
    const std::string root = _mirror_mount_root();
    if (root.empty() or oldChain.empty()) {
        return;
    }
    auto pathOf = [&root](const std::vector<Glib::ustring>& chain) {
        std::string p = root;
        for (const Glib::ustring& name : chain) {
            p = Glib::build_filename(p, name);
        }
        return p;
    };
    std::vector<Glib::ustring> newChain = oldChain;
    newChain.back() = newName;
    const std::string oldPath = pathOf(oldChain);
    const std::string newPath = pathOf(newChain);
    if (oldPath == newPath or not Glib::file_test(oldPath, Glib::FILE_TEST_IS_DIR)
        or Glib::file_test(newPath, Glib::FILE_TEST_EXISTS)) {
        return;
    }
    if (not fs::move_file(fs::path{oldPath}, fs::path{newPath})) {
        spdlog::warn("mirror rename failed {} -> {}", oldPath, newPath);
        return;
    }
    if (_uCtWorkspaceBrowser and _uCtWorkspaceBrowser->get_visible()) {
        _uCtWorkspaceBrowser->browse_path(newPath, true/*isDir*/);
    }
}

void CtMainWin::mirror_move_folder_for_node(Gtk::TreeModel::iterator oldIter, Gtk::TreeModel::iterator newIter)
{
    const std::string root = _mirror_mount_root();
    if (root.empty() or not oldIter or not newIter) {
        return;
    }
    auto pathOf = [&root](const std::vector<Glib::ustring>& chain) {
        std::string p = root;
        for (const Glib::ustring& name : chain) {
            p = Glib::build_filename(p, name);
        }
        return p;
    };
    const std::string oldPath = pathOf(_mirror_name_chain_of(oldIter));
    const std::string newPath = pathOf(_mirror_name_chain_of(newIter));
    if (oldPath == newPath or not Glib::file_test(oldPath, Glib::FILE_TEST_IS_DIR)
        or Glib::file_test(newPath, Glib::FILE_TEST_EXISTS)) {
        return;
    }
    g_mkdir_with_parents(Glib::path_get_dirname(newPath).c_str(), 0755);
    if (not fs::move_file(fs::path{oldPath}, fs::path{newPath})) {
        spdlog::warn("mirror move failed {} -> {}", oldPath, newPath);
    }
}


void CtMainWin::apply_acrylic(bool enable)
{
#ifdef _WIN32
    auto pGdkWin = get_window();
    if (not pGdkWin) {
        return;
    }
    const HWND hwnd = reinterpret_cast<HWND>(gdk_win32_window_get_handle(pGdkWin->gobj()));
    if (not hwnd) {
        return;
    }
    // the native Windows title bar is not themed by GTK; ask DWM for dark mode
    const HWND rootHwnd = GetAncestor(hwnd, GA_ROOT);
    const HWND target = rootHwnd ? rootHwnd : hwnd;
    HMODULE dwmapi = LoadLibraryW(L"dwmapi.dll");
    if (dwmapi) {
        using pfnDwmSetWindowAttribute = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
        const pfnDwmSetWindowAttribute dwmSet = reinterpret_cast<pfnDwmSetWindowAttribute>(
            reinterpret_cast<void*>(GetProcAddress(dwmapi, "DwmSetWindowAttribute")));
        if (dwmSet) {
            BOOL immersiveDark = get_ct_config()->uiDarkMode ? TRUE : FALSE;
            dwmSet(target, 19 /*old builds*/, &immersiveDark, sizeof(immersiveDark));
            dwmSet(target, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &immersiveDark, sizeof(immersiveDark));
            // Windows 11: explicit caption/text colors (COLORREF = 0x00BBGGRR)
            DWORD caption = get_ct_config()->uiDarkMode ? 0x00261F1E : 0x00FFFFFF;
            DWORD captionText = get_ct_config()->uiDarkMode ? 0x00E0DAD8 : 0x00000000;
            dwmSet(target, 35 /*DWMWA_CAPTION_COLOR*/, &caption, sizeof(caption));
            dwmSet(target, 36 /*DWMWA_TEXT_COLOR*/, &captionText, sizeof(captionText));
        }
        FreeLibrary(dwmapi);
    }
    // undocumented DWM API for the acrylic blur backdrop (Windows 10+)
    struct ACCENT_POLICY { int AccentState; int AccentFlags; unsigned GradientColor; int AnimationId; };
    using pfnSWCA = BOOL(WINAPI*)(HWND, DWORD, ACCENT_POLICY*, DWORD);
    const pfnSWCA setWinComposition = reinterpret_cast<pfnSWCA>(reinterpret_cast<void*>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute")));
    if (not setWinComposition) {
        return;
    }
    if (enable) {
        ACCENT_POLICY policy{};
        policy.AccentState = 4 /*ACCENT_ENABLE_ACRYLICBLURBEHIND*/;
        policy.GradientColor = 0xB41E1E22; // ABGR: dark tint, ~70% alpha
        setWinComposition(hwnd, 2 /*WCA_ACCENT_POLICY*/, &policy, sizeof(policy));
    }
#endif
}