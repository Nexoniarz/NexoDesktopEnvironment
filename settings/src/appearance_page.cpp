// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The look: colours, and the themes of programs, icons and pointers.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_File_Chooser.H>
#include <NTK/N_RGB_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Segmented.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <system_error>
#include <utility>

#include "i18n.hpp"
#include "look.hpp"
#include "style_picker.hpp"
#include "text.hpp"
#include "themes.hpp"
#include "window.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kLine = 22, kGap = 12;
constexpr int kSample = 32;  // how large the pointers are shown
constexpr int kCursorWidth = 196, kCursorHeight = 84;

// A desktop in that theme: its ground, a window with a few lines, the taskbar.
void draw_theme(Relief_Theme theme, int x, int y, int w, int h) {
  std::array<unsigned, RELIEF_ROLE_COUNT> roles{};
  N_Relief::roles_for(theme, N_Relief::accent(), false, roles.data());
  const auto colour = [&roles](Relief_Role role) {
    constexpr unsigned kByte = 0xff;
    const unsigned rgb = roles[role];  // black has a number of its own
    return n_rgb_color(static_cast<uchar>(rgb >> 16 & kByte), static_cast<uchar>(rgb >> 8 & kByte),
                       static_cast<uchar>(rgb & kByte));
  };
  constexpr int kBar = 10, kLineHeight = 4;
  n_rectf(x, y, w, h, colour(RELIEF_WELL));
  const int wx = x + w / 6, wy = y + h / 7, ww = w * 2 / 3, wh = h * 3 / 5;
  N_Theme::fill_rounded(wx, wy, ww, wh, 6, colour(RELIEF_LINE));
  N_Theme::fill_rounded(wx + 1, wy + 1, ww - 2, wh - 2, 5, colour(RELIEF_PLANE));
  N_Theme::fill_rounded(wx + 10, wy + 10, ww / 3.0, kLineHeight, 2, colour(RELIEF_TEXT));
  N_Theme::fill_rounded(wx + 10, wy + 20, ww / 2.0, kLineHeight, 2, colour(RELIEF_TEXT_MUTED));
  N_Theme::fill_rounded(wx + 10, wy + wh - 18, ww / 4.0, 9, 4, colour(RELIEF_ACCENT));
  N_Theme::fill_rounded(x + 6, y + h - kBar - 5, w - 12, kBar, 5, colour(RELIEF_PLANE));
}

// As the toolkit wants it: a pointer's colours are multiplied with their opacity.
std::shared_ptr<N_RGB_Image> as_image(const nde::CursorPicture &picture) {
  constexpr int kDepth = 4;
  auto pixels = std::make_unique<uchar[]>(picture.argb.size() * kDepth);
  for (std::size_t i = 0; i < picture.argb.size(); ++i) {
    const std::uint32_t argb = picture.argb[i], alpha = argb >> 24;
    const auto part = [&](int shift) {
      const std::uint32_t value = argb >> shift & 0xFFU;
      return static_cast<uchar>(alpha == 0 ? 0 : std::min(value * 255U / alpha, 255U));
    };
    pixels[i * kDepth] = part(16);
    pixels[i * kDepth + 1] = part(8);
    pixels[i * kDepth + 2] = part(0);
    pixels[i * kDepth + 3] = static_cast<uchar>(alpha);
  }
  auto image = std::make_shared<N_RGB_Image>(pixels.release(), picture.width, picture.height, kDepth);
  image->alloc_array = 1;  // it frees them
  if (image->w() > kSample || image->h() > kSample) image->scale(kSample, kSample);
  return image;
}

// Themes name the same pointer in the X11 way or in the CSS way.
const std::array<std::vector<std::string>, 4> kSamples{{{"left_ptr", "default"}, {"hand2", "pointer", "hand1"},
                                                        {"xterm", "text"}, {"watch", "wait"}}};

void draw_cursors(const std::string &name, const std::vector<std::shared_ptr<N_RGB_Image>> &pictures, int x, int y, int w, int h) {
  constexpr int kEdge = 10;
  n_rectf(x, y, w, h, N_Relief::color(RELIEF_WELL));
  const int step = (w - 2 * kEdge) / static_cast<int>(kSamples.size());
  int at = x + kEdge + (step - kSample) / 2;
  for (const auto &picture : pictures) {
    picture->draw(at, y + kEdge);
    at += step;
  }
  n_color(N_Relief::color(RELIEF_TEXT));
  n_font(NTK_HELVETICA, NTK_NORMAL_SIZE);
  n_draw(nde::shortened(name, w - 2 * kEdge).c_str(), x + kEdge, y + kEdge, w - 2 * kEdge, h - 2 * kEdge,
         static_cast<N_Align>((pictures.empty() ? NTK_ALIGN_CENTER : NTK_ALIGN_BOTTOM) | NTK_ALIGN_CLIP));
}

}  // namespace

void SettingsWindow::fill_appearance() {
  add_title(_("Appearance"));
  if (!has_settings()) return;
  auto *tabs = new N_Segmented(left(), y_, room(), kKey);
  // TRANSLATORS: the parts of the page about the look; short, as they are side by side
  for (const char *name : {_("Colours"), _("Programs"), _("Icons"), _("Cursors")}) tabs->add(name);
  tabs->value(static_cast<int>(look_part_));
  tabs->on([this, tabs] {
    look_part_ = static_cast<LookPart>(tabs->value());
    import_trouble_.clear();
    refresh();
  });
  y_ += kKey + 2 * kGap;
  switch (look_part_) {
    case LookPart::Colours: return fill_colours();
    case LookPart::Programs: return fill_programs_look();
    case LookPart::Icons: return fill_icons();
    case LookPart::Cursors: return fill_cursors();
  }
}

void SettingsWindow::fill_colours() {
  const auto chosen = [this](const char *setting, const char *value) {
    return [this, setting, value] { return settings_.text(setting) == value; };
  };
  add_heading(_("Theme"));
  struct Theme {
    const char *name;
    Relief_Theme theme;
    std::string label;
  };
  const std::array<Theme, 3> themes{{{"light", RELIEF_LIGHT, _("Light")},
                                     {"dark", RELIEF_DARK, _("Dark")},
                                     // TRANSLATORS: the theme with a black ground, for OLED screens
                                     {"oled", RELIEF_OLED, _("Black")}}};
  constexpr int kCount = 3;
  const int width = std::min((room() - (kCount - 1) * kGap) / kCount, 190), height = width * 5 / 8;
  int x = left();
  for (const Theme &t : themes) {
    nde::add_choice(x, y_, width, height, t.label, chosen(nde::kTheme, t.name),
                    [theme = t.theme](int px, int py, int pw, int ph) { draw_theme(theme, px, py, pw, ph); })
        ->on([this, name = t.name] { settings_.set(nde::kTheme, std::string(name)); });
    auto *label = new N_Box(x, y_ + height + 2, width, kLine);
    label->copy_label(t.label.c_str());
    x += width + kGap;
  }
  y_ += height + kLine + 2 * kGap;

  add_heading(_("Accent colour"));
  struct Accent {
    const char *name;
    unsigned rgb;  // as in ReliefUI's light theme
    std::string label;
  };
  const std::array<Accent, 6> accents{{{"mono", 0x0F1419, _("Plain")}, {"blue", 0x1D8CF0, _("Blue")},
                                       {"signal", 0xFF5A1F, _("Orange")}, {"green", 0x00B07A, _("Green")},
                                       {"violet", 0x8B5CF6, _("Violet")}, {"rose", 0xEE2B7F, _("Rose")}}};
  constexpr int kDrop = 44;
  x = left();
  for (const Accent &a : accents) {
    nde::add_choice(x, y_, kDrop, kDrop, a.label, chosen(nde::kAccent, a.name),
                    [rgb = a.rgb](int px, int py, int pw, int ph) {
                      n_rectf(px, py, pw, ph, static_cast<N_Color>(rgb << 8));
                    })
        ->on([this, name = a.name] { settings_.set(nde::kAccent, std::string(name)); });
    x += kDrop + kGap;
  }
  y_ += kDrop + 2 * kGap;

  add_heading(_("Corners"));
  static constexpr std::array<const char *, 3> kCorners{"square", "soft", "round"};
  auto *corners = new N_Segmented(left(), y_, std::min(room(), 360), kKey);
  // TRANSLATORS: how round the corners of buttons and windows are
  for (const char *name : {_("Square"), _("Soft"), _("Round")}) corners->add(name);
  corners->value(static_cast<int>(std::ranges::find(kCorners, settings_.text(nde::kCorners)) - kCorners.begin()));
  corners->on([this, corners] {
    const auto at = static_cast<std::size_t>(corners->value());
    if (at < kCorners.size()) settings_.set(nde::kCorners, std::string(kCorners[at]));
  });
  if (settings_.text(nde::kStyle) != nde::kOwnStyle) corners->deactivate();  // the others have their own
  y_ += kKey + 2 * kGap;

  read_themes();
  std::vector<std::string> names, ids;
  for (const N_Theme::Info &style : styles_) {
    names.push_back(nde::printable(style.name));
    ids.push_back(style.id);
  }
  // TRANSLATORS: what the buttons and fields of the desktop look like: ReliefUI, or as in another system
  add_theme_menu(_("Style of the desktop"), nde::kStyle, names, ids, {});
}

void SettingsWindow::read_themes() {
  if (themes_read_) return;
  themes_read_ = true;
  styles_ = N_Theme::list();
  std::erase_if(styles_, [](const N_Theme::Info &style) { return !style.error.empty(); });
  gtk_themes_ = nde::gtk_themes(nde::theme_folders("themes"));
  icon_themes_ = nde::icon_themes(nde::theme_folders("icons"));
  cursor_themes_.clear();
  for (const nde::CursorTheme &theme : nde::cursor_themes(nde::theme_folders("icons"))) {
    CursorSample sample{theme.id, nde::printable(theme.name), {}};
    for (const std::vector<std::string> &names : kSamples)
      if (const auto picture = nde::theme_cursor(theme, names, kSample)) sample.pictures.push_back(as_image(*picture));
    cursor_themes_.push_back(std::move(sample));
  }
}

void SettingsWindow::add_theme_menu(const std::string &text, const char *setting, std::vector<std::string> names,
                                    std::vector<std::string> values, const std::vector<std::string> &installed) {
  names.insert(names.end(), installed.begin(), installed.end());
  values.insert(values.end(), installed.begin(), installed.end());
  const auto at = std::ranges::find(values, settings_.text(setting));
  add_menu(text, names, at == values.end() ? -1 : static_cast<int>(at - values.begin()), [this, setting, values](int i) {
    if (i >= 0 && static_cast<std::size_t>(i) < values.size()) settings_.set(setting, values[static_cast<std::size_t>(i)]);
  });
}

// What the programs of others look like.
void SettingsWindow::fill_programs_look() {
  read_themes();
  add_theme_menu(_("GTK programs"), nde::kGtkTheme, {_("Like the desktop (ReliefUI)"), _("Leave them alone")}, {"", nde::kLeaveAlone},
                 gtk_themes_);
  add_setting_switch(_("Qt and KDE programs get the colours of the desktop"), nde::kQtColours);
  add_text(_("Other desktops keep their own look: what is changed for these programs goes back when the session ends."));
  add_import(_("Themes for GTK from the web can be added here, as an archive or a folder."));
}

void SettingsWindow::fill_icons() {
  read_themes();
  add_theme_menu(_("Icons"), nde::kIconTheme, {_("As before")}, {""}, icon_themes_);
  add_import(_("Icon themes from the web can be added here, as an archive or a folder."));
}

void SettingsWindow::fill_cursors() {
  read_themes();
  add_import(_("Pointers from the web can be added here, as an archive or a folder."));  // first: there may be many
  const int columns = std::max((room() + kGap) / (kCursorWidth + kGap), 1);
  const int width = (room() + kGap) / columns - kGap;
  int column = 0;
  const auto add = [&](const std::string &id, const std::string &name, const std::vector<std::shared_ptr<N_RGB_Image>> &pictures) {
    nde::add_choice(left() + column * (width + kGap), y_, width, kCursorHeight, name,
                    [this, id] { return settings_.text(nde::kCursorTheme) == id; },
                    [name, pictures](int x, int y, int w, int h) { draw_cursors(name, pictures, x, y, w, h); })
        ->on([this, id] { settings_.set(nde::kCursorTheme, id); });
    if (++column < columns) return;
    column = 0;
    y_ += kCursorHeight + kGap;
  };
  add("", _("As before"), {});
  for (const CursorSample &sample : cursor_themes_) add(sample.id, sample.name, sample.pictures);
  if (column > 0) y_ += kCursorHeight + kGap;
  static constexpr std::array<int, 6> kSizes{0, 24, 32, 48, 64, 96};
  std::vector<std::string> sizes{_("As before")};
  // TRANSLATORS: pixels
  for (std::size_t i = 1; i < kSizes.size(); ++i) sizes.push_back(nde::format(_("%d px"), kSizes[i]));
  const auto at = std::ranges::find(kSizes, settings_.number(nde::kCursorSize));
  add_menu(_("Size"), sizes, at == kSizes.end() ? -1 : static_cast<int>(at - kSizes.begin()), [this](int i) {
    if (i >= 0 && static_cast<std::size_t>(i) < kSizes.size())
      settings_.set(nde::kCursorSize, std::int64_t{kSizes[static_cast<std::size_t>(i)]});
  });
  add_text(_("Programs that run already may show the new pointer only when they are started again."));
}

void SettingsWindow::add_import(const std::string &text) {
  add_heading(_("Add more"));
  add_text(text);
  if (import_) return add_text(_("Adding…"));
  N_Button *archive = add_key(_("From an archive…"), left());
  archive->on([this] { import_theme(nde::choose_archive()); });
  add_key(_("From a folder…"), left() + archive->w() + kGap)->on([this] {
    const char *folder = n_dir_chooser(_("Folder with a theme"), nullptr);
    std::error_code error;
    const auto path = folder ? std::filesystem::absolute(folder, error) : std::filesystem::path();
    import_theme(error ? std::string() : path.lexically_normal().string());
  });
  y_ += kKey + kGap;
  if (!import_trouble_.empty()) add_text(import_trouble_);
}

void SettingsWindow::import_theme(std::string source) {
  const char *home = std::getenv("HOME");
  if (source.empty() || !shown() || import_ || !home || *home != '/') return;
  while (source.size() > 1 && source.back() == '/') source.pop_back();  // or its last part would have no name
  import_trouble_.clear();
  import_ = std::make_unique<nde::ThemeImport>(source, home, [this](const nde::ThemeImport::Result &result) {
    import_.reset();
    import_trouble_ = result.trouble;
    themes_read_ = false;
    // What was wanted here is chosen at once.
    for (const nde::FoundTheme &theme : result.themes) {
      const char *setting = look_part_ == LookPart::Cursors && theme.cursors ? nde::kCursorTheme
                            : look_part_ == LookPart::Icons && theme.icons   ? nde::kIconTheme
                            : look_part_ == LookPart::Programs && theme.gtk  ? nde::kGtkTheme
                                                                             : nullptr;
      if (!setting) continue;
      settings_.set(setting, theme.name);
      break;
    }
    if (result.trouble.empty()) {
      std::string names;
      for (const nde::FoundTheme &theme : result.themes) names += (names.empty() ? "" : ", ") + nde::printable(theme.name);
      import_trouble_ = nde::format(_("Added: %s"), names);
    }
    refresh();
  });
  refresh();
}

}  // namespace nexo
