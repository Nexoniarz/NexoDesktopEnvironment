// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "network_dialogs.hpp"

#include <NTK/N_Choice.H>
#include <NTK/N_Input.H>
#include <NTK/N_Secret_Input.H>
#include <NTK/n_ask.H>

#include <array>
#include <string_view>

#include "form.hpp"
#include "i18n.hpp"
#include "text.hpp"

namespace nexo {

std::optional<NetworkDrive> ask_network_drive() {
  constexpr std::array<std::string_view, 6> kKinds{"smb", "sftp", "davs", "dav", "ftp", "nfs"};
  N_Group::current(nullptr);
  nde::Form form(_("Add a network drive"), "nexo-files");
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
    nde::Form form(_("Connect"), "nexo-files");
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
