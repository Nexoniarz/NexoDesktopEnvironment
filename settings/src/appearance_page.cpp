// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The look: colours, and the themes of programs, icons and pointers.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Color_Chooser.H>
#include <NTK/N_RGB_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Segmented.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <system_error>
#include <utility>

#include "colour_schemes.hpp"
#include "colours.hpp"
#include "font_list.hpp"
#include "i18n.hpp"
#include "look.hpp"
#include "scheme_dialog.hpp"
#include "style_files.hpp"
#include "style_picker.hpp"
#include "text.hpp"
#include "themes.hpp"
#include "window.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr int kKey = 36, kLine = 22, kGap = 12;
constexpr std::array<unsigned, 6> kSpectrum{0xF4212E, 0xFFAD1F, 0x00B07A, 0x1D8CF0, 0x8B5CF6, 0xEE2B7F};
constexpr int kSample = 32;  // how large the pointers are shown
constexpr int kCursorWidth = 196, kCursorHeight = 84;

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

void draw_style(N_Theme &theme, Relief_Theme base, int x, int y, int w, int h, std::optional<unsigned> accent) {
  if (theme.base() >= 0) base = static_cast<Relief_Theme>(theme.base());
  std::array<unsigned, RELIEF_ROLE_COUNT> made{};
  const int own_accent = theme.accent_in(base);
  N_Relief::roles_for(base, accent ? *accent : own_accent >= 0 ? static_cast<unsigned>(own_accent) : N_Relief::accent(), false, made.data());
  const auto colour = [&](Relief_Role role) {
    constexpr unsigned kByte = 0xFF;
    const unsigned rgb = theme.role(role, base, false, made[role]);  // black has a number of its own
    return n_rgb_color(static_cast<uchar>(rgb >> 16 & kByte), static_cast<uchar>(rgb >> 8 & kByte), static_cast<uchar>(rgb & kByte));
  };
  const auto corner = [&theme](N_Part part, Relief_Radius usual, int height) {
    const int own = theme.style(part).radius, made_so = usual == RELIEF_RADIUS_PLANE ? 12 : 8;
    return std::min(own >= 0 ? own : theme.radius_px(usual, made_so), height / 2);
  };
  // Its own drawing of keys and fields: with a lip, flat, or with light and shade.
  const auto part = [&](N_Part which, int px, int py, int pw, int ph, Relief_Role face) {
    const N_Part_Style::Drawing drawing = theme.style(which).drawing;
    const int r = corner(which, RELIEF_RADIUS_KEY, ph);
    if (drawing == N_Part_Style::BEVEL) {
      const bool sunk = which == N_PART_WELL;
      n_rectf(px, py, pw, ph, colour(face));
      n_color(colour(sunk ? RELIEF_KEY_LIP : RELIEF_KEY_HIGHLIGHT));
      n_xyline(px, py, px + pw - 1);
      n_yxline(px, py, py + ph - 1);
      n_color(colour(sunk ? RELIEF_KEY_HIGHLIGHT : RELIEF_KEY_EDGE));
      n_xyline(px, py + ph - 1, px + pw - 1);
      n_yxline(px + pw - 1, py, py + ph - 1);
      return;
    }
    constexpr int kLip = 2;
    if (drawing == N_Part_Style::RELIEF && which != N_PART_WELL) {
      N_Theme::fill_rounded(px, py + kLip, pw, ph, r, colour(which == N_PART_ACCENT_KEY ? RELIEF_ACCENT_LIP : RELIEF_KEY_LIP));
    }
    N_Theme::fill_rounded(px, py, pw, ph, r, colour(which == N_PART_ACCENT_KEY ? RELIEF_ACCENT : RELIEF_KEY_EDGE));
    if (which != N_PART_ACCENT_KEY) N_Theme::fill_rounded(px + 1, py + 1, pw - 2, ph - 2, std::max(r - 1, 0), colour(face));
  };
  constexpr int kEdge = 12, kBar = 18, kLineHeight = 4, kControl = 18;
  n_rectf(x, y, w, h, colour(RELIEF_WELL));
  const int wx = x + kEdge, wy = y + kEdge, ww = w - 2 * kEdge, wh = h - 2 * kEdge;
  const int round = std::min(corner(N_PART_PLANE, RELIEF_RADIUS_PLANE, kBar * 2), 16);
  N_Theme::fill_rounded(wx, wy, ww, wh, round, colour(RELIEF_LINE));
  N_Theme::fill_rounded(wx + 1, wy + 1, ww - 2, wh - 2, std::max(round - 1, 0), colour(RELIEF_PLANE));
  N_Theme::fill_rounded(wx + kEdge, wy + 9, ww / 3.0, kLineHeight, 2, colour(RELIEF_TEXT));
  const int inside = wx + kEdge, room = ww - 2 * kEdge, half = (room - 8) / 2;
  part(N_PART_WELL, inside, wy + kBar + 4, room, kControl, RELIEF_WELL);
  N_Theme::fill_rounded(inside + 8, wy + kBar + 11, room / 3.0, kLineHeight, 2, colour(RELIEF_TEXT_MUTED));
  part(N_PART_KEY, inside, wy + wh - kControl - 10, half, kControl, RELIEF_KEY);
  part(N_PART_ACCENT_KEY, inside + half + 8, wy + wh - kControl - 10, half, kControl, RELIEF_ACCENT);
}

void SettingsWindow::choose_own_accent() {
  constexpr unsigned kByte = 0xFF;
  const unsigned now = N_Relief::accent();
  auto r = static_cast<uchar>(now >> 16 & kByte), g = static_cast<uchar>(now >> 8 & kByte), b = static_cast<uchar>(now & kByte);
  constexpr int kHex = 2;  // how the numbers are shown first
  if (!n_color_chooser(_("Your own colour"), r, g, b, kHex)) return;
  std::array<char, sizeof "#rrggbb"> text{};
  std::snprintf(text.data(), text.size(), "#%02x%02x%02x", unsigned{r}, unsigned{g}, unsigned{b});
  settings_.set(nde::kAccent, std::string(text.data()));
}

void SettingsWindow::fill_appearance() {
  add_title(_("Appearance"));
  if (!has_settings()) return;
  auto *tabs = new N_Segmented(left(), y_, room(), kKey);
  // TRANSLATORS: the parts of the page about the look; short, as they are side by side
  for (const char *name : {_("Colours"), _("Palettes"), _("Fonts"), _("Programs"), _("Icons"), _("Cursors")}) tabs->add(name);
  tabs->value(static_cast<int>(look_part_));
  tabs->on([this, tabs] {
    look_part_ = static_cast<LookPart>(tabs->value());
    import_trouble_.clear();
    refresh();
  });
  y_ += kKey + 2 * kGap;
  switch (look_part_) {
    case LookPart::Colours: return fill_colours();
    case LookPart::Palettes: return fill_palettes();
    case LookPart::Fonts: return fill_fonts();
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
    nde::add_choice(x, y_, width, height, t.label, [this, name = t.name] { return settings_.text(nde::kTheme) == name && !nde::is_scheme_id(settings_.text(nde::kStyle)); },
                    [theme = t.theme](int px, int py, int pw, int ph) { draw_style(N_Theme::current(), theme, px, py, pw, ph, N_Relief::accent()); })
        ->on([this, name = t.name] {
          // A set of colours has its own light or dark, so it goes.
          if (nde::is_scheme_id(settings_.text(nde::kStyle))) settings_.set(nde::kStyle, std::string(nde::kOwnStyle));
          settings_.set(nde::kTheme, std::string(name));
          refresh();
        });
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
  const auto own = nde::read_rgb(settings_.text(nde::kAccent));
  nde::add_choice(x, y_, kDrop, kDrop, _("Your own colour"), [own] { return own.has_value(); },
                  [own](int px, int py, int pw, int ph) {
                    if (own) return n_rectf(px, py, pw, ph, static_cast<N_Color>(*own << 8));
                    for (int i = 0; i < pw; ++i)  // all there are
                      n_rectf(px + i, py, 1, ph, static_cast<N_Color>(kSpectrum[static_cast<std::size_t>(i) * kSpectrum.size() / static_cast<std::size_t>(pw)] << 8));
                  })
      ->on([this] { choose_own_accent(); });
  y_ += kDrop + 2 * kGap;

  add_heading(_("Corners"));
  // Other styles have corners of their own, which are the first choice there.
  const std::string style = settings_.text(nde::kStyle);
  const bool others = !nde::has_our_shape(style);
  const char *const setting = others ? nde::kStyleCorners : nde::kCorners;
  std::vector<std::string> names{"square", "soft", "round"};
  if (others) names.insert(names.begin(), "");
  auto *corners = new N_Segmented(left(), y_, std::min(room(), others ? 480 : 360), kKey);
  // TRANSLATORS: the corners that the style itself has
  if (others) corners->add(_("As in the style"));
  // TRANSLATORS: how round the corners of buttons and windows are
  for (const char *name : {_("Square"), _("Soft"), _("Round")}) corners->add(name);
  corners->value(static_cast<int>(std::ranges::find(names, settings_.text(setting)) - names.begin()));
  corners->on([this, corners, setting, names] {
    const auto at = static_cast<std::size_t>(corners->value());
    if (at < names.size()) settings_.set(setting, names[at]);
  });
  y_ += kKey + 2 * kGap;

  add_styles();
}

void SettingsWindow::fill_palettes() {
  const fs::path folder = nde::own_styles_folder();
  const std::string chosen = settings_.text(nde::kStyle);
  std::vector<nde::SavedScheme> own = nde::schemes_in(folder);
  std::erase_if(own, [](const nde::SavedScheme &one) { return std::ranges::find(nde::ready_schemes(), one.scheme) != nde::ready_schemes().end(); });
  add_text(_("Colours for the whole desktop; programs with GTK and Qt get them too."));
  y_ += kGap;
  constexpr int kWidth = 130, kHeight = 104;
  const int columns = std::max(1, (room() + kGap) / (kWidth + kGap)), width = (room() - (columns - 1) * kGap) / columns;
  int column = 0;
  const auto add = [&](const nde::ColourScheme &scheme, const std::string &id) {
    const std::shared_ptr<N_Theme> theme = theme_of(scheme);
    if (!theme) return;
    const int x = left() + column * (width + kGap);
    const std::string name = nde::printable(scheme.name);
    nde::add_choice(x, y_, width, kHeight, name, [this, id] { return settings_.text(nde::kStyle) == id; },
                    [theme, scheme](int px, int py, int pw, int ph) { draw_style(*theme, base_of(scheme), px, py, pw, ph, scheme.accent); })
        ->on([this, scheme] { use_scheme(scheme); });
    auto *label = new N_Box(x, y_ + kHeight + 2, width, kLine);
    label->copy_label(nde::shortened(name, width).c_str());
    if (++column < columns) return;
    column = 0;
    y_ += kHeight + kLine + kGap;
  };
  for (const nde::SavedScheme &one : own) add(one.scheme, one.id);
  for (const nde::ColourScheme &one : nde::ready_schemes()) add(one, nde::scheme_id(one));
  if (column > 0) y_ += kHeight + kLine + kGap;

  const auto mine = std::ranges::find(own, chosen, &nde::SavedScheme::id);
  int x = left();
  const auto key = [&](const char *text, std::function<void()> press) {
    N_Button *it = add_key(text, x);
    it->on(std::move(press));
    x += it->w() + kGap;
  };
  key(_("New palette…"), [this] {
    nde::ColourScheme now = colours_now();
    now.name = _("My colours");
    if (const auto made = ask_scheme(now)) use_scheme(*made);
  });
  if (mine != own.end()) {
    key(_("Change…"), [this, old = *mine] {
      const auto made = ask_scheme(old.scheme);
      if (!made || *made == old.scheme) return;
      if (use_scheme(*made)) nde::remove_scheme(nde::own_styles_folder(), old.id);
      refresh();
    });
    key(_("Remove"), [this, id = mine->id] {
      settings_.set(nde::kStyle, std::string(nde::kOwnStyle));
      nde::remove_scheme(nde::own_styles_folder(), id);
      refresh();
    });
  }
  key(_("From a file of KDE…"), [this] {
    nde::FileQuestion question;
    question.title = _("File with colours");
    question.filters = {{_("Colours of KDE"), {"*.colors"}}};
    ask_for_file(std::move(question), [this](const std::string &file) { import_scheme(file); });
  });
  y_ += kKey + kGap;
}

// What is in use now, to begin with.
nde::ColourScheme SettingsWindow::colours_now() const {
  constexpr int kShift = 8;
  const auto rgb = [](Relief_Role role) { return static_cast<std::uint32_t>(N_Relief::rgb(role)) >> kShift; };
  return {{}, rgb(RELIEF_GROUND), rgb(RELIEF_PLANE), rgb(RELIEF_WELL), rgb(RELIEF_KEY), rgb(RELIEF_TEXT), N_Relief::accent()};
}

bool SettingsWindow::use_scheme(const nde::ColourScheme &scheme) {
  if (!nde::save_scheme(nde::own_styles_folder(), scheme)) {
    n_alert("%s", _("The colours can't be saved in your home folder."));
    return false;
  }
  settings_.set(nde::kTheme, std::string(scheme.is_dark() ? "dark" : "light"));
  settings_.set(nde::kAccent, nde::rgb_text(scheme.accent));
  settings_.set(nde::kStyle, nde::scheme_id(scheme));
  themes_read_ = false;
  refresh();
  return true;
}

void SettingsWindow::import_scheme(const std::string &file) {
  constexpr std::uintmax_t kLargest = 1U << 20;  // they have a few KiB
  std::error_code error;
  std::optional<nde::ColourScheme> scheme;
  if (const auto size = fs::file_size(file, error); !error && size <= kLargest) {
    std::ifstream in(file, std::ios::binary);
    scheme = nde::read_kde_scheme(std::string(std::istreambuf_iterator<char>(in), {}));
  }
  if (!scheme) return n_alert("%s", _("There are no colours of KDE in this file."));
  if (scheme->name.empty()) scheme->name = fs::path(file).stem().string();
  use_scheme(*scheme);
}

void SettingsWindow::add_styles() {
  // TRANSLATORS: what the buttons and fields of the desktop look like: ReliefUI, or as in another system
  add_heading(_("Style of the desktop"));
  read_themes();
  const std::string chosen = settings_.text(nde::kStyle);
  N_Button *add = add_key(_("Add from a file…"), left());
  add->on([this] {
    nde::FileQuestion question;
    question.title = _("File with a style");
    question.filters = {{_("Styles"), {"*.json"}}};
    ask_for_file(std::move(question), [this](const std::string &file) { import_style(file); });
  });
  const auto it = std::ranges::find(styles_, chosen, &N_Theme::Info::id);
  if (it != styles_.end() && !it->path.empty() && std::filesystem::path(it->path).parent_path() == nde::own_styles_folder())
    add_key(_("Remove this style"), left() + add->w() + kGap)->on([this, path = it->path] {
      if (!nde::remove_style(path, nde::own_styles_folder())) import_trouble_ = _("The style can't be removed.");
      else settings_.set(nde::kStyle, std::string(nde::kOwnStyle));
      themes_read_ = false;
      refresh();
    });
  y_ += kKey + kGap;
  if (!import_trouble_.empty()) add_text(import_trouble_);
  add_text(_("A style is a file of NTK in JSON: its colours, corners, letters, buttons and movements are used in the whole desktop."));
  Relief_Theme base = N_Relief::theme();
  if (settings_.text(nde::kTheme) == "light") base = RELIEF_LIGHT;
  constexpr int kWidth = 176, kHeight = 104;
  const int columns = std::max(1, (room() + kGap) / (kWidth + kGap)), width = (room() - (columns - 1) * kGap) / columns;
  int column = 0;
  for (const N_Theme::Info &style : styles_) {
    N_Theme *const theme = N_Theme::named(style.id.c_str());  // kept by NTK
    if (!theme) continue;
    const int x = left() + column * (width + kGap);
    const std::string name = nde::printable(style.name);
    nde::add_choice(x, y_, width, kHeight, name, [this, id = style.id] { return settings_.text(nde::kStyle) == id; },
                    [theme, base](int px, int py, int pw, int ph) { draw_style(*theme, base, px, py, pw, ph); })
        ->on([this, id = style.id] {
          settings_.set(nde::kStyle, id);
          refresh();  // the corners, and what can be removed
        });
    auto *label = new N_Box(x, y_ + kHeight + 2, width, kLine);
    label->copy_label(nde::shortened(name, width).c_str());
    if (++column < columns) continue;
    column = 0;
    y_ += kHeight + kLine + kGap;
  }
  if (column > 0) y_ += kHeight + kLine + kGap;
}

void SettingsWindow::import_style(const std::string &file) {
  if (file.empty() || !shown()) return;
  const nde::AddedStyle added = nde::add_style(file, nde::own_styles_folder());
  import_trouble_ = added.trouble;
  if (added.trouble.empty()) {
    themes_read_ = false;
    settings_.set(nde::kStyle, added.id);
  }
  refresh();
}

void SettingsWindow::read_themes() {
  if (themes_read_) return;
  themes_read_ = true;
  styles_ = N_Theme::list();
  std::erase_if(styles_, [](const N_Theme::Info &style) { return !style.error.empty() || nde::is_scheme_id(style.id); });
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

void SettingsWindow::fill_fonts() {
  const auto add = [this](const std::string &text, const char *setting, bool fixed) {
    std::vector<std::string> families = font_families(fixed), names{_("As in the style")};
    const std::string now = settings_.text(setting);
    // One that is gone is still the choice.
    if (!now.empty() && std::ranges::find(families, now) == families.end()) families.push_back(now);
    for (const std::string &family : families) names.push_back(nde::printable(family));
    const auto at = std::ranges::find(families, now);
    add_menu(text, names, now.empty() ? 0 : static_cast<int>(at - families.begin()) + 1, [this, setting, families](int chosen) {
      if (chosen <= static_cast<int>(families.size())) settings_.set(setting, chosen > 0 ? families[static_cast<std::size_t>(chosen) - 1] : std::string());
    });
  };
  add(_("Letters of the desktop and its programs"), nde::kFont, false);
  add(_("Letters of code and numbers"), nde::kFixedFont, true);
  add_text(_("GTK and KDE programs take them too. The terminal has a choice of its own."));
  add_setting_switch(_("Black letters on light grounds, white ones on dark grounds"), nde::kClearText);
  add_text(_("Instead of the colours that the style has for them."));
  // TRANSLATORS: shows what letters look like: a sentence with many of those of the language
  const std::string sample = _("The quick brown fox jumps over the lazy dog. 0123456789");
  add_heading(_("This is how they look"));
  constexpr std::array<std::pair<N_Font, int>, 4> kSamples{{{NTK_HELVETICA, 14}, {NTK_HELVETICA_BOLD, 14}, {NTK_HELVETICA, 20}, {NTK_COURIER, 14}}};
  for (const auto &[font, size] : kSamples) {
    auto *line = new N_Box(left(), y_, room(), size + kGap);
    line->labelfont(font);
    line->labelsize(size);
    line->copy_label(sample.c_str());
    line->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
    y_ += size + kGap;
  }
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
  archive->on([this] { ask_for_file(nde::archive_question(), [this](const std::string &file) { import_theme(file); }); });
  add_key(_("From a folder…"), left() + archive->w() + kGap)->on([this] {
    nde::FileQuestion question;
    question.kind = nde::FileQuestion::Kind::Folder;
    question.title = _("Folder with a theme");
    ask_for_file(std::move(question), [this](const std::string &folder) { import_theme(folder); });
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
