// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The settings of the desktop: places on the left, the page on the right.
// Everything goes through nexo-settingsd or the system's own services, so the
// quick settings panel and this window always show the same.
#pragma once

#include <NTK/N_Double_Window.H>
#include <NTK/N_Theme.H>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "accounts.hpp"
#include "answers.hpp"
#include "apps.hpp"
#include "batteries.hpp"
#include "brightness.hpp"
#include "camera.hpp"
#include "command.hpp"
#include "cursor_file.hpp"
#include "device_lists.hpp"
#include "colour_profile.hpp"
#include "displays.hpp"
#include "facts.hpp"
#include "download.hpp"
#include "pad_devices.hpp"
#include "pad_settings.hpp"
#include "pairing.hpp"
#include "players.hpp"
#include "portrait.hpp"
#include "power.hpp"
#include "settings_client.hpp"
#include "saver_list.hpp"
#include "side_list.hpp"
#include "system_info.hpp"
#include "theme_import.hpp"
#include "ask_for_files.hpp"
#include "thumbnails.hpp"
#include "colour_schemes.hpp"
#include "wallpaper.hpp"
#include "wallpaper_list.hpp"
#include "weather.hpp"

class N_Box;
class N_Button;
class N_Input;
class N_Scroll;
class N_Slider;

namespace nexo {

using nde::Facts;
struct FixedAddress;
struct Performance;

enum class Page {
  Accounts, Appearance, Background, Taskbar, Weather, Windows, Notifications, Screenshots, Screensaver, Lock, Clipboard,
  Displays, NightLight, Sound, Mouse, Keyboard, Controllers, Devices, Network, Bluetooth,
  Shortcuts, Printers, Power, DateTime, DefaultApps, Startup, About,
  Quick, Music, StartPrograms, OpenWindows, Pictures, Performance, Session  // only in the overlay
};

class SettingsWindow : public N_Double_Window {
 public:
  // `program` is how this program was started, to start it once more. `embedded`: only the
  // pages, as a part of the overlay, which has its own way to choose one.
  SettingsWindow(Page page, std::string program, bool embedded = false);
  ~SettingsWindow() override;

  void resize(int x, int y, int w, int h) override;
  int handle(int event) override;
  void open(Page page) { show_page(page); }
  void take_keyboard();  // for the first part of the page that wants it
  // What the overlay does once a program was started from it: it is in the way then.
  void on_leave(std::function<void()> leave) { leave_ = std::move(leave); }
  std::vector<nde::Battery> batteries() const { return batteries_.all(); }

 private:
  void refresh();  // a source has changed
  void show_page(Page page);
  void fill();
  static void on_fill(void *self);

  // The pages; each adds its parts from the top (in pages.cpp).
  void fill_appearance();
  void choose_own_accent();
  void fill_background();
  void fill_network();
  void fill_bluetooth();
  void fill_sound();
  void fill_night_light();
  void fill_notifications();
  void add_senders();
  void fill_lock();
  void fill_screenshots();
  void fill_screensaver();  // in screensaver_page.cpp
  void add_xscreensavers(const std::vector<nde::Saver> &all, const std::string &chosen);
  void add_scenes(const std::string &chosen);
  void add_saver_pictures();
  void add_saver_programs(const std::string &chosen);
  void fill_clipboard();
  // These are in computer_pages.cpp.
  void fill_power();
  void fill_date_time();
  void fill_printers();
  void add_time_field();
  void add_zone_choice();
  void ask_program(std::vector<std::string> words, std::function<void(const nde::Command::Result &)> done);
  void tell_program(std::vector<std::string> words);
  void ask_for_page();
  void fill_shortcuts();  // and these in shortcuts_page.cpp
  void add_shortcut(const std::string &label, const std::string &action);
  void save_keys(const std::vector<std::pair<std::string, std::string>> &changes);
  void reset_keys();
  void catch_keys(const std::string &action);
  void stop_catching();
  void catch_event();
  void fill_taskbar();  // these are in taskbar_pages.cpp
  void fill_weather();
  void fill_accounts();  // these are in accounts_page.cpp
  void add_own_account();
  void add_other_people();
  N_Button *add_person(const std::string &shown, const std::string &picture, const std::string &kind, int side, int height);
  void add_person_keys(const Account &account);
  std::function<void(bool)> account_changed();
  void add_faces();  // pictures to choose from
  void choose_picture();  // from a file
  void use_picture(bool saved);
  void remove_picture();
  void change_own_password();
  void add_account();
  void remove_account(const Account &account);
  void fill_about();    // this one is in about_page.cpp
  void add_shaking();
  void fill_windows();  // these are in system_pages.cpp
  void fill_default_apps();
  void fill_startup();
  void fill_displays();  // and these in hardware_pages.cpp
  void fill_mouse();
  void fill_keyboard();
  void fill_devices();
  void fill_controllers();  // these are in controllers_page.cpp
  void add_controller(const nde::PadInfo &pad);
  void add_profile();
  void add_profile_key(nde::PadProfile &profile, nde::PadKey key);
  void choose_action(const std::string &profile, nde::PadKey key, std::string action);
  void save_pads();
  void hear_pad(const nde::PadInfo &pad, const nde::PadEvent &event);
  nde::PadKind kind_shown() const;  // whose letters the keys have

  void fill_quick();  // these are in overlay_pages.cpp
  void fill_music();
  void show_played();
  static void on_played(void *self);
  void fill_session();
  void fill_start_programs();  // and these in overlay_functions.cpp
  void fill_open_windows();
  void fill_pictures();
  void fill_performance();
  void start_and_leave(const std::vector<std::string> &command);
  void look_again();
  void measure();
  static void on_measure(void *self);

  void add_volume();
  void add_microphone();
  void add_programs();
  void add_pairing();
  void add_device_options(const nde::BluetoothDevice &device);
  void add_bluetooth_self();  // what others see of this computer
  void add_wifi();  // these are in network_page.cpp
  void add_vpns();
  void add_cards();
  void import_vpn();
  void add_vpn(const std::string &file);
  void ask_for_file(nde::FileQuestion question, std::function<void(const std::string &)> then);  // or a folder
  void keep_profile(const std::string &monitor, const std::string &file);
  void change_address(const nde::NetworkCard &card);
  void use_address(const nde::NetworkCard &card, const FixedAddress &wanted);
  // `done` may set `network_trouble_`, which the page shows.
  void ask_nmcli(std::vector<std::string> arguments, std::function<void(const nde::Command::Result &)> done);
  bool asking() const { return networks_.asking() || vpns_.asking(); }  // for a password
  void add_sound_cards();
  void find_place();
  void use_place(const nde::WeatherPlace &place);
  void add_system();
  void add_credits();
  void add_license();
  Facts software() const;
  Facts hardware() const;
  void open_link(const std::string &address);
  void look_at_displays();
  void ask_about_displays();
  void add_display_choices(nde::Display &display);
  void add_display_keys();
  void add_colour_profile(const std::string &monitor);
  void use_colour_profile(const std::string &monitor, const std::string &file);
  void add_profile_file(const std::string &monitor);
  void try_displays();
  void keep_displays(bool keep);
  static void on_second(void *self);
  void load_apps();
  // These are in appearance_page.cpp.
  void fill_colours();
  void fill_palettes();
  nde::ColourScheme colours_now() const;
  bool use_scheme(const nde::ColourScheme &scheme);
  void import_scheme(const std::string &file);
  void add_styles();
  void import_style(const std::string &file);
  void fill_programs_look();
  void fill_icons();
  void fill_fonts();
  void fill_cursors();
  void read_themes();
  void add_theme_menu(const std::string &text, const char *setting, std::vector<std::string> names, std::vector<std::string> values,
                      const std::vector<std::string> &installed);
  void add_import(const std::string &text);
  void import_theme(std::string source);
  // And these in background_page.cpp.
  void add_patterns();
  void add_fit();
  void add_monitor_choice();
  void add_gallery();
  void show_gallery(const std::filesystem::path &folder);
  void add_slideshow();
  void read_gallery();
  void show_picture_menu(const std::string &file);
  void remove_from_gallery(const std::string &file);
  void draw_thumbnail(std::size_t index, int x, int y, int w, int h);
  void use_picture(const std::string &file, const std::string &folder);
  void add_to_gallery(const std::string &file);

  void add_facts(const Facts &facts);
  // A field that keeps what is being typed when the page is filled again.
  struct Typing {
    std::string text;
    int position = 0;
  };
  N_Input *add_field(Typing &typing, int width, std::function<void()> entered);
  void add_title(const std::string &text);
  void add_text(const std::string &text);
  // A layout as wide as the page and as high as it needs to be there; the next part goes below it.
  void place(N_Widget *layout);
  void add_switch(const std::string &text, bool on, std::function<void(bool)> changed);
  void add_setting_switch(const std::string &text, const char *setting);
  struct Range {
    int from, to, step;
  };
  void add_slider(const std::string &text, Range range, int value,
                  std::function<std::string(int)> shown, std::function<void(int)> moved);
  // A line with a list to choose from; `current` is -1 for none of them.
  // `icons`: names of pictures, as many as there are names, or none.
  void add_menu(const std::string &text, const std::vector<std::string> &names, int current,
                std::function<void(int)> chosen, std::vector<std::string> icons = {});
  N_Button *add_key(const std::string &text, int x);  // beside others; y_ stays
  void add_minutes(const std::string &text, const char *setting);  // from never to two hours
  void add_setting_slider(const std::string &text, const char *setting, Range range,
                          std::function<std::string(int)> shown);
  void add_heading(const std::string &text);
  void add_preview();
  bool has_settings();  // says so on the page when there are none
  int left() const;
  int room() const;     // the width for the parts

  const bool embedded_;
  Page page_;           // these two first:
  bool ready_ = false;  // the sources below may already report while they are made
  nde::Network network_;
  nde::Bluetooth bluetooth_;
  nde::Pairing pairing_;
  nde::Sound sound_;
  nde::Batteries batteries_;
  nde::Camera camera_;
  nde::SettingsClient settings_;
  Accounts accounts_;
  std::vector<std::unique_ptr<nde::Portrait>> portraits_;  // of the rows on the page
  bool choosing_face_ = false;
  std::string person_;                                     // whose keys are shown
  std::vector<std::string> gtk_themes_, icon_themes_;
  struct CursorSample {
    std::string id, name;
    std::vector<std::shared_ptr<N_RGB_Image>> pictures;
  };
  std::vector<CursorSample> cursor_themes_;
  std::vector<N_Theme::Info> styles_;  // those that can be used
  bool themes_read_ = false;
  enum class LookPart { Colours, Palettes, Fonts, Programs, Icons, Cursors } look_part_ = LookPart::Colours;
  std::unique_ptr<nde::ThemeImport> import_;
  std::string import_trouble_;
  std::optional<int> savers_part_;  // 0: ours, 1: XScreenSaver's

  bool patterns_shown_ = false;
  std::string background_monitor_;  // the one that gets a picture; "" for all
  std::vector<nde::PictureFolder> gallery_folders_;
  std::filesystem::path gallery_folder_;
  std::vector<nde::PictureFile> gallery_;
  std::size_t gallery_shown_ = 0;
  bool gallery_read_ = false;
  std::string gallery_trouble_;
  nde::Thumbnails thumbnails_;
  std::unique_ptr<nde::Command> file_window_;
  nde::NetworkRows networks_;
  nde::VpnRows vpns_;
  std::unique_ptr<nde::Command> nmcli_;  // one question at a time
  std::string network_trouble_;
  nde::WallpaperStyle style_;  // what the background page shows
  nde::WallpaperStyle preview_style_;
  nde::Wallpaper preview_;
  int preview_width_ = 0;

  nde::Displays displays_;
  std::string displays_seen_;            // as they were when `wanted_` was made of them
  std::vector<nde::Display> wanted_;     // what the page shows
  std::vector<nde::Display> before_;     // to go back to
  std::size_t display_ = 0;              // the one that is being changed
  int seconds_left_ = 0;                 // to say that the new ones are fine
  bool refused_ = false;
  std::vector<nde::FoundProfile> colour_profiles_;  // those in the folders for them
  bool colour_profiles_read_ = false, profile_refused_ = false;

  std::unique_ptr<nde::Command> asked_;  // of a page; one question at a time
  std::string page_trouble_;
  ProfileAnswer profiles_;
  std::optional<ClockAnswer> clock_;
  std::vector<std::string> zones_;
  std::string zone_region_ = "-";  // that is shown; none yet
  PrinterAnswer printers_;
  std::optional<KeyLines> keys_;
  std::string keys_for_;  // the action that gets the next keys that are pressed

  // Only for the overlay.
  std::unique_ptr<nde::Players> players_;
  nde::Brightness brightness_;
  nde::Power power_;
  int leaving_ = -1;  // what of it is asked about
  std::function<void()> leave_;
  std::string program_group_;  // the kind of programs that is shown; "" for the list of kinds
  std::shared_ptr<Performance> performance_;  // while its page is open
  bool from_first_ = false;  // the page gets the keyboard at its first part, once it is filled
  N_Slider *played_ = nullptr;  // on the page: how far it is
  N_Box *played_text_ = nullptr;

  std::unique_ptr<nde::PadDevices> pad_devices_;  // while its page is open
  nde::PadSettings pads_;
  std::string profile_shown_;
  N_Box *pad_heard_ = nullptr;  // on the page: the key that was pressed last
  std::string pad_heard_text_;
  Typing profile_typed_;

  Typing place_typed_, code_typed_, time_typed_, command_typed_, device_name_typed_;
  std::optional<Typing> own_name_typed_;  // for Bluetooth; empty until it was asked for
  std::string device_open_;               // the path of the one whose options are shown
  nde::Download search_;
  bool searching_ = false;
  // Of the last search; none: it didn't work.
  std::optional<std::vector<nde::WeatherPlace>> found_{std::in_place};
  bool searched_ = false;

  struct About {
    nde::SystemInfo system;
    nde::HardwareInfo hardware;
  };
  const std::string program_;
  std::optional<About> about_;  // once the page has been opened
  int about_tab_ = 0;

  nde::Apps apps_;  // loaded for the pages that need them

  void fit_places();
  nde::SideList *places_;
  N_Scroll *page_group_;
  int y_ = 0;  // where the next part goes
  int list_scrolled_ = 0;
  bool fill_later_ = false, scanned_ = false;
};

// The pages of the overlay, in order.
struct Place {
  Page page;
  std::string label;
  std::vector<std::string> icons;
};
struct PlaceGroup {
  std::string label;
  std::vector<std::string> icons;
  std::vector<Place> places;  // never empty
};
std::vector<PlaceGroup> overlay_groups(bool with_music);

// Who draws the windows frames, as it calls itself; "" if there is none.
std::string window_manager_name();
void reload_manager();  // it reads its settings again

// "night-light" and so on, as in --page; the first page for others.
Page page_by_name(std::string_view name);

}  // namespace nexo
