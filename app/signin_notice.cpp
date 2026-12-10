// SPDX-License-Identifier: GPL-3.0-or-later
#include "signin_notice.hpp"

#include "tr.hpp"

#include <iterator>

namespace vplayer {

std::string signin_failure_reason(const std::string &text) {
    // NT status names as libsmb2 and libdsm spell them (some with an "SMB2_" prefix: matched inside).
    static const struct {
        const char *status;
        const char *words;
    } kReasons[] = {
        {"STATUS_LOGON_FAILURE", N_("The user name or password is wrong.")},
        {"STATUS_WRONG_PASSWORD", N_("The user name or password is wrong.")},
        {"STATUS_NO_SUCH_USER", N_("The user name or password is wrong.")},
        {"STATUS_ACCOUNT_DISABLED", N_("That account is disabled on the computer.")},
        {"STATUS_ACCOUNT_LOCKED_OUT", N_("That account is locked on the computer (too many wrong passwords).")},
        {"STATUS_PASSWORD_EXPIRED", N_("That account's password has expired: change it on the computer first.")},
        {"STATUS_PASSWORD_MUST_CHANGE", N_("That account's password must be changed on the computer first.")},
        {"STATUS_ACCOUNT_EXPIRED", N_("That account has expired on the computer.")},
        {"STATUS_INVALID_LOGON_HOURS", N_("That account may not sign in at this time of day.")},
        {"STATUS_ACCOUNT_RESTRICTION",
         N_("That account may not sign in over the network (an account without a password cannot).")},
        {"STATUS_LOGON_TYPE_NOT_GRANTED", N_("That account may not sign in over the network.")},
        {"STATUS_NETWORK_ACCESS_DENIED", N_("That account has no access to this share.")},
        {"STATUS_ACCESS_DENIED", N_("That account has no access to this share.")},
    };
    for (const auto &r : kReasons)
        if (text.find(r.status) != std::string::npos) return tr(r.words);
    return {};
}

void SigninNotices::on_log(const std::string &message, Clock::time_point now) {
    if (message.find(kSavedSigninFound) != std::string::npos) {
        std::lock_guard<std::mutex> lock(mu_);
        saved_at_ = now;
        return;
    }
    std::string reason = signin_failure_reason(message);
    if (reason.empty()) return;
    std::lock_guard<std::mutex> lock(mu_);
    reason_ = std::move(reason);
    reason_at_ = now;
}

void SigninNotices::on_sent(const std::string &key, Clock::time_point now) {
    std::lock_guard<std::mutex> lock(mu_);
    sent_[key] = now;
    reason_.clear();  // the answer to this one is still to come
}

void SigninNotices::on_cancelled(const std::string &key) {
    std::lock_guard<std::mutex> lock(mu_);
    sent_.erase(key);
}

std::string SigninNotices::notice(const std::string &key, const std::string &user, Clock::time_point now) {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto it = sent_.begin(); it != sent_.end();)  // old attempts are forgotten
        it = now - it->second > kRetryWindow ? sent_.erase(it) : std::next(it);
    const bool recent_reason = !reason_.empty() && now - reason_at_ <= kRecent;

    if (sent_.count(key) > 0) {  // the same server asks again: what was sent did not work
        sent_.erase(key);
        return (recent_reason ? reason_ : tr("That user name and password were not accepted.")) + " " + tr("Try again.");
    }
    if (!user.empty() && saved_at_ != Clock::time_point{} && now - saved_at_ <= kRecent) {
        saved_at_ = {};
        std::string out = tr("The saved sign-in for {user} was not accepted.", {{"user", user}}) + " ";
        // A wrong password is the expected case (changed on the computer); other reasons are told.
        if (recent_reason && reason_ != signin_failure_reason("STATUS_LOGON_FAILURE")) out += reason_ + " ";
        return out + tr("If the password was changed on the computer, enter the current one.");
    }
    return {};
}

SigninNotices &signin_notices() {
    static SigninNotices instance;
    return instance;
}

}  // namespace vplayer
