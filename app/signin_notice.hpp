// SPDX-License-Identifier: GPL-3.0-or-later
//
// Why a sign-in is asked for again. libVLC's network modules (smb2, dsm, ftp, sftp...) ask through
// the same login dialog every time: the first time, again after a refused user name or password
// (until the viewer cancels), and when a saved sign-in no longer works (the password was changed
// on the computer). The dialog's text is the same each time, so the app tells them apart:
//
//   - a retry: the app sent a sign-in for the same dialog (title and text, which name the server)
//     a moment ago; the reason is the server's status that libVLC logged just before
//     ("STATUS_LOGON_FAILURE" and the like), in words;
//   - a saved sign-in that failed: VLC's keystore (modules/wnk_keystore) logged that it found one
//     just before, and the dialog comes back with its user name filled in.
//
// libVLC only keeps a sign-in (vlc_credential_store) after it worked, so a refused one is never
// saved; wnk_keystore replaces the saved one for a server and share when another one works.
//
// Thread-safe: log lines arrive on libVLC's threads, dialogs on the main thread.
#pragma once

#include <chrono>
#include <map>
#include <mutex>
#include <string>

namespace vplayer {

// The marker wnk_keystore puts in its debug message when VLC finds a saved sign-in.
inline constexpr const char *kSavedSigninFound = "saved sign-in found";

// A server status in libVLC's text ("Session setup failed with (0xc000006d) STATUS_LOGON_FAILURE")
// in words for people; empty when the text names no sign-in problem.
std::string signin_failure_reason(const std::string &vlc_text);

class SigninNotices {
 public:
    using Clock = std::chrono::steady_clock;

    // A libVLC log line (formatted), from any thread.
    void on_log(const std::string &message, Clock::time_point now = Clock::now());
    // The viewer sent a sign-in through the dialog `key` (its title and text).
    void on_sent(const std::string &key, Clock::time_point now = Clock::now());
    // The viewer gave up on that dialog.
    void on_cancelled(const std::string &key);

    // What to tell the viewer above a login dialog `key` that libVLC shows now with `user` filled
    // in; empty for a first request.
    std::string notice(const std::string &key, const std::string &user, Clock::time_point now = Clock::now());

    // How long the pieces count as "just before".
    static constexpr std::chrono::seconds kRetryWindow{180};  // sent → the same dialog again
    static constexpr std::chrono::seconds kRecent{30};        // a status or a saved sign-in → the dialog

 private:
    std::mutex mu_;
    std::map<std::string, Clock::time_point> sent_;  // dialog key → when a sign-in was sent
    std::string reason_;                             // the last refusal, in words
    Clock::time_point reason_at_{};
    Clock::time_point saved_at_{};                   // the last saved sign-in VLC tried
};

// The app's one instance (fed by the libVLC log callback, read by the dialogs).
SigninNotices &signin_notices();

}  // namespace vplayer
