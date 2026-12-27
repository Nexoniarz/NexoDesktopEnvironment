// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "network_dialogs.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Choice.H>
#include <NTK/N_Double_Window.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Return_Button.H>
#include <NTK/N_Secret_Input.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>

#include <array>
#include <string_view>

#include "i18n.hpp"
#include "text.hpp"

namespace nexo {

namespace {

constexpr int kWidth = 480, kEdge = 20, kName = 130, kLine = 36, kGap = 10, kKeyWidth = 120;

// A window with lines of fields, and two keys. It is open while run() lasts.
class Form : public N_Double_Window {
 public:
  explicit Form(const char *title) : N_Double_Window(kWidth, 100) {
    copy_label(title);
    xclass("nexo-files");
    set_modal();
    callback([](N_Widget *form, void *) { form->hide(); });
  }

  void add_text(const std::string &text) {
    add_line(kLine, text, NTK_HELVETICA_BOLD);
  }
  void add_hint(const std::string &text) { hint_ = add_line(kLine, text, NTK_HELVETICA); }
  void hint(const std::string &text) { hint_->copy_label(text.c_str()); }

  template <class Field>
  Field *add(const char *name) {
    auto *box = new N_Box(kEdge, below_, kName, kLine);
    box->copy_label(name);
    box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
    auto *field = new Field(kEdge + kName, below_, kWidth - 2 * kEdge - kName, kLine);
    below_ += kLine + kGap;
    return field;
  }

  // Whether the user has pressed `accept`, with `good` having nothing against it.
  bool run(const char *accept, const std::function<bool()> &good) {
    below_ += kGap;
    auto *yes = new N_Return_Button(kWidth - kEdge - kKeyWidth, below_, kKeyWidth, kLine);
    yes->copy_label(accept);
    yes->on([this, good] {
      if (!good()) return;
      accepted_ = true;
      hide();
    });
    auto *no = new N_Button(kWidth - kEdge - 2 * kKeyWidth - kGap, below_, kKeyWidth, kLine);
    no->copy_label(_("Cancel"));
    no->on([this] { hide(); });
    end();
    size(kWidth, below_ + kLine + kEdge);
    size_range(w(), h(), w(), h());
    show();
    while (shown()) Ntk::wait();
    return accepted_;
  }

 private:
  N_Box *add_line(int height, const std::string &text, N_Font font) {
    auto *box = new N_Box(kEdge, below_, kWidth - 2 * kEdge, height);
    box->copy_label(text.c_str());
    box->labelfont(font);
    box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_WRAP);
    below_ += height + kGap;
    return box;
  }

  int below_ = kEdge;
  bool accepted_ = false;
  N_Box *hint_ = nullptr;
};

}  // namespace

std::optional<NetworkDrive> ask_network_drive() {
  constexpr std::array<std::string_view, 6> kKinds{"smb", "sftp", "davs", "dav", "ftp", "nfs"};
  N_Group::current(nullptr);
  Form form(_("Add a network drive"));
  auto *kind = form.add<N_Choice>(_("Kind"));
  for (const char *one : {static_cast<const char *>(_("Windows or NAS (SMB)")), "SSH (SFTP)", "WebDAV (HTTPS)", "WebDAV (HTTP)", "FTP", "NFS"})
    kind->add(one);
  kind->value(0);
  auto *server = form.add<N_Input>(_("Server"));
  auto *folder = form.add<N_Input>(_("Folder"));
  auto *user = form.add<N_Input>(_("User"));
  auto *name = form.add<N_Input>(_("Name"));
  form.add_hint(_("The password is asked for when it is needed, and isn't kept."));
  NetworkDrive out;
  server->take_focus();
  if (!form.run(_("Connect"), [&] {
        const std::string typed = server->value();
        // A whole address in the field for the server is fine, too.
        out.address = typed.find("://") != std::string::npos
                          ? clean_address(typed)
                          : make_address(kKinds.at(static_cast<std::size_t>(kind->value())), typed, folder->value(), user->value());
        if (out.address.empty()) form.hint(_("This can't be the name of a server."));
        return !out.address.empty();
      }))
    return std::nullopt;
  out.name = name->size() > 0 ? name->value() : name_of_address(out.address);
  return out;
}

Questions network_questions(const std::string &name) {
  Questions out;
  out.login = [name](const Questions::Wanted &wanted, const Login &before) -> std::optional<Login> {
    N_Group::current(nullptr);
    Form form(_("Connect"));
    form.add_text(nde::printable(name));
    if (wanted.again) form.add_hint(_("That was wrong. Try again."));
    N_Input *user = nullptr, *domain = nullptr;
    if (wanted.user) {
      user = form.add<N_Input>(_("User"));
      user->value(before.user.c_str());
      if (wanted.domain) {
        domain = form.add<N_Input>(_("Domain"));
        domain->value(before.domain.c_str());
      }
    }
    auto *password = form.add<N_Secret_Input>(_("Password"));
    if (user && before.user.empty()) user->take_focus();
    else password->take_focus();
    if (!form.run(_("Connect"), [] { return true; })) return std::nullopt;
    return Login{user ? user->value() : "", domain ? domain->value() : "", password->value()};
  };
  out.choice = [](const std::string &text, const std::vector<std::string> &answers) {
    if (answers.size() < 2) return -1;
    // Such as whether to trust a server's key. Escape is the careful answer, their second.
    const int chosen = n_choice("%s", nde::printable(answers[1]).c_str(), nde::printable(answers[0]).c_str(), nullptr, text.c_str());
    return chosen == 1 ? 0 : 1;
  };
  return out;
}

}  // namespace nexo
