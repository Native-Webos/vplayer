// SPDX-License-Identifier: GPL-3.0-or-later
// Network helpers and saved places (network.hpp).
#define WNK_TEST_MAIN
#include "wnk_test.hpp"

#include "network.hpp"
#include "vlc_engine.hpp"

#include <string>

using namespace vplayer;
using K = NetEntry::Kind;

TEST("display_names") {
    CHECK_EQ(mrl_display_name("smb://nas/Films%20HD/"), std::string("Films HD"));
    CHECK_EQ(mrl_display_name("smb://nas/"), std::string("nas"));
    CHECK_EQ(mrl_display_name("smb://user@nas"), std::string("nas"));
    CHECK_EQ(mrl_display_name("https://cdn.example.com/live/stream.m3u8?token=1"), std::string("stream.m3u8"));
    CHECK_EQ(mrl_display_name("ftp://host/a/b%C3%A9.mkv"), std::string("b\xC3\xA9.mkv"));
    // TorrServer's stream URL: a percent-encoded Cyrillic name, then the query.
    CHECK_EQ(mrl_display_name("http://192.168.1.90:8090/stream/%D0%92%D0%BB%D0%B0%D1%81%D1%82%D0%B5%D0%BB%D0%B8%D0%BD"
                              "%20%D0%BA%D0%BE%D0%BB%D0%B5%D1%86.2003.mkv?link=c515b22f&index=1&play"),
             std::string("\xD0\x92\xD0\xBB\xD0\xB0\xD1\x81\xD1\x82\xD0\xB5\xD0\xBB\xD0\xB8\xD0\xBD "
                         "\xD0\xBA\xD0\xBE\xD0\xBB\xD0\xB5\xD1\x86.2003.mkv"));
}

TEST("parents") {
    CHECK_EQ(mrl_parent("smb://nas/films/a.mkv"), std::string("smb://nas/films/"));
    CHECK_EQ(mrl_parent("smb://nas/films/"), std::string("smb://nas/"));
    CHECK_EQ(mrl_parent("smb://nas/"), std::string());
    CHECK_EQ(mrl_parent("/local/path"), std::string());
}

TEST("protocols") {
    CHECK_EQ(mrl_protocol("smb://nas/"), std::string("SMB"));
    CHECK_EQ(mrl_protocol("upnp://http://192.168.1.2:8200/desc.xml"), std::string("DLNA"));
    CHECK_EQ(mrl_protocol("https://x/"), std::string("HTTPS"));
    CHECK_EQ(mrl_protocol("/usb/film.mkv"), std::string("FILE"));
}

TEST("urls") {
    CHECK(looks_like_url("https://example.com/a.m3u8"));
    CHECK(looks_like_url("rtsp://10.0.0.2:554/live"));
    CHECK(looks_like_url("smb://nas/films/"));
    CHECK(!looks_like_url("example.com/a.m3u8"));
    CHECK(!looks_like_url("://nothing"));
    CHECK(!looks_like_url("http://"));
    CHECK(!looks_like_url("http://a b"));
}

TEST("kinds") {
    CHECK(net_kind("Films", true) == K::Folder);
    CHECK(net_kind("a.MKV", false) == K::Video);
    CHECK(net_kind("song.flac", false) == K::Audio);
    CHECK(net_kind("a.srt", false) == K::Subtitle);
    CHECK(net_kind("A DLNA title", false) == K::Media);
    CHECK(net_kind("notes.txt", false) == K::Other);
    NetEntry e{"Film", "smb://nas/Film.mkv", K::Video, {}};
    CHECK(e.playable());
    const auto f = to_file_entry(e);
    CHECK_EQ(f.path, std::string("smb://nas/Film.mkv"));
}

TEST("saved_places") {
    SavedPlaces p;
    p.servers.push_back({"NAS", "smb://nas/films/", K::Server, {}});
    for (int i = 0; i < 12; ++i) remember_url(&p, "http://x/" + std::to_string(i));
    remember_url(&p, "http://x/5");  // moves to the front, no duplicate
    CHECK_EQ(p.urls.size(), size_t{10});
    CHECK_EQ(p.urls.front(), std::string("http://x/5"));
    const SavedPlaces back = saved_places_from_json(saved_places_json(p));
    REQUIRE(back.servers.size() == 1);
    CHECK_EQ(back.servers[0].name, std::string("NAS"));
    CHECK_EQ(back.servers[0].mrl, std::string("smb://nas/films/"));
    CHECK(back.servers[0].kind == K::Server);
    CHECK(back.urls == p.urls);
    CHECK(saved_places_from_json("not json").servers.empty());
    CHECK(saved_places_from_json("{\"servers\":[{\"name\":1}],\"urls\":[3]}").servers.empty());
}

TEST("loggable") {
    CHECK_EQ(loggable("smb://vplayer:secret@192.168.1.2/media/a.mkv"), std::string("smb://vplayer:***@192.168.1.2/media/a.mkv"));
    CHECK_EQ(loggable("smb://vplayer@nas/a.mkv"), std::string("smb://vplayer@nas/a.mkv"));
    CHECK_EQ(loggable("smb://nas/films/a@b.mkv"), std::string("smb://nas/films/a@b.mkv"));
    CHECK_EQ(loggable("/tmp/usb/a.mkv"), std::string("/tmp/usb/a.mkv"));
    CHECK_EQ(loggable("http://host:8080/live.m3u8"), std::string("http://host:8080/live.m3u8"));
    CHECK_EQ(loggable("VLC is unable to open the MRL 'smb://u:p@h/a/'. Also ftp://x:y@z/."),
             std::string("VLC is unable to open the MRL 'smb://u:***@h/a/'. Also ftp://x:***@z/."));
}

TEST("dlna_dates") {
    CHECK_EQ(parse_dlna_date("2024"), int64_t{1704067200});                       // 2024-01-01T00:00:00Z
    CHECK_EQ(parse_dlna_date("2024-03-12"), int64_t{1710201600});
    CHECK_EQ(parse_dlna_date("2024-03-12T20:15:00"), int64_t{1710274500});        // taken as UTC
    CHECK_EQ(parse_dlna_date("2024-03-12T20:15:00Z"), int64_t{1710274500});
    CHECK_EQ(parse_dlna_date("2024-03-12T22:15:00+02:00"), int64_t{1710274500});
    CHECK_EQ(parse_dlna_date("2024-03-12T18:15:00-0200"), int64_t{1710274500});
    CHECK_EQ(parse_dlna_date("2024-03-12T20:15:00.250Z"), int64_t{1710274500});
    CHECK_EQ(parse_dlna_date(" 2024-03-12 "), int64_t{1710201600});
    CHECK_EQ(parse_dlna_date(""), int64_t{0});
    CHECK_EQ(parse_dlna_date("yesterday"), int64_t{0});
    CHECK_EQ(parse_dlna_date("2024-13-01"), int64_t{0});
    CHECK_EQ(parse_dlna_date("2024-03-12Tnoon"), int64_t{0});
    CHECK_EQ(parse_dlna_date("1969-12-31"), int64_t{0});
}

TEST("sort_net_entries") {
    auto e = [](const std::string &name, K kind, int64_t date) {
        NetEntry x{name, "upnp://s/" + name, kind, {}};
        x.date_s = date;
        return x;
    };
    const std::vector<NetEntry> base = {e("b.mkv", K::Video, 200), e("Folder", K::Folder, 0), e("a.mkv", K::Video, 100),
                                        e("c.mkv", K::Media, 0), e("d.mkv", K::Video, 200)};
    auto order = [](const std::vector<NetEntry> &v) {
        std::string s;
        for (const auto &x : v) s += (s.empty() ? "" : ",") + x.name;
        return s;
    };
    auto v = base;
    sort_net_entries(&v, SortMode::Name);
    CHECK_EQ(order(v), std::string("Folder,a.mkv,b.mkv,c.mkv,d.mkv"));
    v = base;
    sort_net_entries(&v, SortMode::Newest);
    CHECK_EQ(order(v), std::string("Folder,b.mkv,d.mkv,a.mkv,c.mkv"));
    v = base;
    sort_net_entries(&v, SortMode::Oldest);
    CHECK_EQ(order(v), std::string("Folder,a.mkv,b.mkv,d.mkv,c.mkv"));
    CHECK(net_has_dates(base));
    CHECK(net_has_dates({e("Folder", K::Folder, 5), e("x.mkv", K::Video, 0)}));  // folders count
    CHECK(!net_has_dates({e("Folder", K::Folder, 0), e("x.mkv", K::Video, 0)}));
    CHECK(!net_has_dates({e("NAS", K::Server, 5)}));  // servers never sort by date
    // A folder of folders (seasons, one folder per film): by date among themselves.
    std::vector<NetEntry> dirs = {e("Season 1", K::Folder, 100), e("Season 2", K::Folder, 300), e("Extras", K::Folder, 0)};
    sort_net_entries(&dirs, SortMode::Newest);
    CHECK_EQ(order(dirs), std::string("Season 2,Season 1,Extras"));
}

TEST("merge_discovered") {
    auto server = [](const std::string &name, const std::string &mrl) {
        NetEntry e;
        e.name = name;
        e.mrl = mrl;
        e.kind = K::Server;
        return e;
    };
    // WS-Discovery (by address) and NetBIOS (by name) find the same computer: the named one stays,
    // where the address one was.
    std::vector<NetEntry> v = {server("NAS", "smb://192.0.2.10/"), server("Media", "upnp://http://x/"),
                               server("nas", "smb://NAS"), server("LAPTOP", "smb://192.0.2.20/")};
    merge_discovered(&v);
    CHECK_EQ(v.size(), size_t(3));
    CHECK_EQ(v[0].mrl, std::string("smb://NAS"));
    CHECK_EQ(v[1].mrl, std::string("upnp://http://x/"));
    CHECK_EQ(v[2].mrl, std::string("smb://192.0.2.20/"));  // only by address: kept

    // The named one first: still the named one.
    v = {server("OFFICE-PC", "smb://OFFICE-PC"), server("OFFICE-PC", "smb://192.0.2.30/")};
    merge_discovered(&v);
    CHECK_EQ(v.size(), size_t(1));
    CHECK_EQ(v[0].mrl, std::string("smb://OFFICE-PC"));

    // The same name over another protocol, or two different names: all kept.
    v = {server("NAS", "smb://NAS"), server("NAS", "nfs://NAS/"), server("NAS2", "smb://10.0.0.2/")};
    merge_discovered(&v);
    CHECK_EQ(v.size(), size_t(3));
}

TEST("bookmarks") {
    NetEntry folder;
    folder.name = "Films";
    folder.mrl = "smb://NAS/Media/Films";  // VLC may list a folder without its final '/'
    folder.kind = K::Folder;
    const NetEntry b = bookmark_for(folder, "NAS");
    CHECK_EQ(b.name, std::string("Films \xC2\xB7 NAS"));
    CHECK_EQ(b.mrl, std::string("smb://NAS/Media/Films/"));
    CHECK(b.kind == K::Server);
    CHECK_EQ(b.detail, std::string("SMB \xC2\xB7 bookmark"));
    // A share named like its server, or no server name: the folder's name alone.
    folder.name = "nas";
    CHECK_EQ(bookmark_for(folder, "NAS").name, std::string("nas"));
    CHECK_EQ(bookmark_for(folder, "").name, std::string("nas"));

    SavedPlaces p;
    CHECK(!is_saved(p, "smb://NAS/Media/Films/"));
    save_place(&p, b);
    CHECK(is_saved(p, "smb://NAS/Media/Films"));  // the final '/' aside
    CHECK(is_saved(p, "smb://NAS/Media/Films/"));
    CHECK(!is_saved(p, "smb://NAS/Media/"));
    save_place(&p, b);  // again: replaced, not doubled
    CHECK_EQ(p.servers.size(), size_t(1));
    // Kept with the saved servers, still a bookmark after a restart.
    const SavedPlaces loaded = saved_places_from_json(saved_places_json(p));
    CHECK(loaded.servers.size() == 1);
    CHECK(loaded.servers[0].bookmark);
    CHECK_EQ(loaded.servers[0].detail, std::string("SMB \xC2\xB7 bookmark"));
    // A server saved by address is not one.
    NetEntry server;
    server.mrl = "smb://NAS/";
    server.name = "NAS";
    SavedPlaces q;
    save_place(&q, server);
    CHECK(!saved_places_from_json(saved_places_json(q)).servers[0].bookmark);
    unsave_place(&p, "smb://NAS/Media/Films");
    CHECK(p.servers.empty());
}
