// SPDX-License-Identifier: GPL-3.0-or-later
// Why a sign-in is asked for again (signin_notice.hpp).
#define WNK_TEST_MAIN
#include "wnk_test.hpp"

#include "signin_notice.hpp"

#include <string>

using namespace vplayer;
using namespace std::chrono_literals;
using Clock = SigninNotices::Clock;

namespace {
const std::string kKey = "SMB authentication required\nThe computer (OFFICE-PC) you are trying to connect to requires...";
const std::string kOther = "SMB authentication required\nThe computer (NAS) you are trying to connect to requires...";
bool contains(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }
}  // namespace

TEST("reasons") {
    CHECK_EQ(signin_failure_reason("smb2_connect_share_async failed: -111, 'Session setup failed with (0xc000006d) "
                                   "STATUS_LOGON_FAILURE'"),
             std::string("The user name or password is wrong."));
    CHECK_EQ(signin_failure_reason("Session setup failed with (0xc0000072) STATUS_ACCOUNT_DISABLED"),
             std::string("That account is disabled on the computer."));
    CHECK(contains(signin_failure_reason("SMB2_STATUS_WRONG_PASSWORD"), "wrong"));
    CHECK(contains(signin_failure_reason("STATUS_ACCOUNT_RESTRICTION"), "without a password"));
    CHECK(signin_failure_reason("smb2_open failed: -2, 'STATUS_OBJECT_NAME_NOT_FOUND'").empty());
    CHECK(signin_failure_reason("").empty());
}

TEST("first request: nothing to say") {
    SigninNotices n;
    const auto t = Clock::now();
    n.on_log("Session setup failed with (0xc000006d) STATUS_LOGON_FAILURE", t);  // the guest try
    CHECK(n.notice(kKey, "", t + 1s).empty());
}

TEST("a refused sign-in: the reason, then try again") {
    SigninNotices n;
    const auto t = Clock::now();
    CHECK(n.notice(kKey, "", t).empty());
    n.on_sent(kKey, t + 5s);
    n.on_log("smb2_connect_share_async failed: -13, 'Session setup failed with (0xc0000072) STATUS_ACCOUNT_DISABLED'",
             t + 6s);
    CHECK_EQ(n.notice(kKey, "Administrator", t + 6s),
             std::string("That account is disabled on the computer. Try again."));
    // Asked once more without a new status: still a retry, in general words.
    n.on_sent(kKey, t + 20s);
    CHECK_EQ(n.notice(kKey, "abel", t + 21s), std::string("That user name and password were not accepted. Try again."));
}

TEST("a status from before the sign-in is not its answer") {
    SigninNotices n;
    const auto t = Clock::now();
    n.on_log("STATUS_ACCOUNT_DISABLED", t);
    n.on_sent(kKey, t + 1s);  // a new answer is awaited
    CHECK(contains(n.notice(kKey, "abel", t + 2s), "were not accepted"));
}

TEST("another server, or after cancelling: a first request") {
    SigninNotices n;
    const auto t = Clock::now();
    n.on_sent(kKey, t);
    CHECK(n.notice(kOther, "", t + 1s).empty());
    n.on_cancelled(kKey);
    CHECK(n.notice(kKey, "", t + 2s).empty());
}

TEST("old attempts are forgotten") {
    SigninNotices n;
    const auto t = Clock::now();
    n.on_sent(kKey, t);
    CHECK(n.notice(kKey, "", t + SigninNotices::kRetryWindow + 1s).empty());
}

TEST("a saved sign-in that stopped working") {
    SigninNotices n;
    const auto t = Clock::now();
    n.on_log(kSavedSigninFound, t);
    n.on_log("Session setup failed with (0xc000006d) STATUS_LOGON_FAILURE", t + 1s);
    const std::string s = n.notice(kKey, "abel", t + 1s);
    CHECK(contains(s, "The saved sign-in for abel was not accepted."));
    CHECK(contains(s, "enter the current one"));
    CHECK(!contains(s, "password is wrong"));  // the expected reason is not repeated
    // Told once: a later dialog is a first request again.
    CHECK(n.notice(kKey, "abel", t + 2s).empty());
}

TEST("a saved sign-in refused for another reason says so") {
    SigninNotices n;
    const auto t = Clock::now();
    n.on_log(kSavedSigninFound, t);
    n.on_log("STATUS_PASSWORD_EXPIRED", t + 1s);
    CHECK(contains(n.notice(kKey, "abel", t + 1s), "has expired"));
}

TEST("a saved sign-in long ago, or no user filled in: a first request") {
    SigninNotices n;
    const auto t = Clock::now();
    n.on_log(kSavedSigninFound, t);
    CHECK(n.notice(kKey, "", t + 1s).empty());
    n.on_log(kSavedSigninFound, t);
    CHECK(n.notice(kKey, "abel", t + SigninNotices::kRecent + 1s).empty());
}
