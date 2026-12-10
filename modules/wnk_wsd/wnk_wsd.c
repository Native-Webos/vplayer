/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * wnk_wsd: Windows computers on the local network, found the way Windows' own Network view finds
 * them: WS-Discovery (a SOAP Probe multicast to 239.255.255.250:3702, answered by computers with
 * "Network discovery" on), then the computer's name from its metadata (a WS-Transfer Get to the
 * address it answered with, port 5357). Each becomes "smb://<IPv4>/", titled with its name.
 *
 * VLC 3 has no WS-Discovery; NetBIOS (dsm) only finds computers that still have NetBIOS over
 * TCP/IP on, and its names need NetBIOS to resolve. The address works without either.
 *
 * Built out of tree against the staged libVLC (libvlc/inside/modules.sh) and installed as
 * lib/vlc/plugins/services_discovery/libwnk_wsd_plugin.so; a LAN services discovery, so apps that
 * start every LAN discoverer (libvlc_media_discoverer_list_get) get it.
 *
 * One thread: probe at start and a few times early (UDP is lossy, computers answer within a random
 * delay of up to 500 ms), then every minute; a computer that stops answering is removed after
 * three minutes.
 */
#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <vlc_common.h>
#include <vlc_plugin.h>
#include <vlc_input_item.h>
#include <vlc_rand.h>
#include <vlc_services_discovery.h>

#include "wsd_parse.h"

static int Open(vlc_object_t *);
static void Close(vlc_object_t *);

VLC_SD_PROBE_HELPER("wnk_wsd", "Windows computers (WS-Discovery)", SD_CAT_LAN)

vlc_module_begin()
    set_shortname("WS-Discovery")
    set_description("Windows computers (WS-Discovery)")
    set_category(CAT_PLAYLIST)
    set_subcategory(SUBCAT_PLAYLIST_SD)
    set_capability("services_discovery", 0)
    set_callbacks(Open, Close)
    add_shortcut("wnk_wsd", "wsd")
    VLC_SD_PROBE_SUBMODULE
vlc_module_end()

#define WSD_GROUP "239.255.255.250"
#define WSD_PORT 3702
#define PROBE_EVERY_S 60
#define FORGET_AFTER_S 180
#define MAX_COMPUTERS 64

struct computer {
    char endpoint[128];  /* wsa:Address, the computer's stable id (urn:uuid:...) */
    char ip[INET_ADDRSTRLEN];
    char *name;
    input_item_t *item;
    time_t seen;
    bool named;         /* its own name; else its address, until its metadata answers */
    time_t name_tried;  /* when its name was last asked for */
};

struct services_discovery_sys_t {  /* VLC declares the type (vlc_common.h) */
    vlc_thread_t thread;
    atomic_bool stop;
    struct computer computers[MAX_COMPUTERS];
    unsigned count;
};

static time_t now_s(void) { return (time_t)(mdate() / CLOCK_FREQ); }  /* VLC's monotonic clock */

static void new_uuid(char out[37]) {
    unsigned char b[16];
    vlc_rand_bytes(b, sizeof b);
    b[6] = (b[6] & 0x0f) | 0x40;
    b[8] = (b[8] & 0x3f) | 0x80;
    snprintf(out, 37, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0], b[1], b[2], b[3],
             b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
}

/* ---- the probe (UDP multicast) ---- */

static int probe_socket(services_discovery_t *sd) {
    const int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, IPPROTO_UDP);
    if (fd < 0) {
        msg_Err(sd, "socket: %s", vlc_strerror_c(errno));
        return -1;
    }
    const unsigned char ttl = 1, loop = 0;  /* the local network only, and not ourselves */
    setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl);
    setsockopt(fd, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof loop);
    struct sockaddr_in any = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_ANY), .sin_port = 0};
    if (bind(fd, (struct sockaddr *)&any, sizeof any) != 0) {
        msg_Err(sd, "bind: %s", vlc_strerror_c(errno));
        close(fd);
        return -1;
    }
    return fd;
}

static void send_probe(services_discovery_t *sd, int fd) {
    char id[37], msg[1024];
    new_uuid(id);
    const int n = snprintf(msg, sizeof msg,
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
        "<soap:Envelope xmlns:soap=\"http://www.w3.org/2003/05/soap-envelope\""
        " xmlns:wsa=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\""
        " xmlns:wsd=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\""
        " xmlns:wsdp=\"http://schemas.xmlsoap.org/ws/2006/02/devprof\">"
        "<soap:Header>"
        "<wsa:To>urn:schemas-xmlsoap-org:ws:2005:04:discovery</wsa:To>"
        "<wsa:Action>http://schemas.xmlsoap.org/ws/2005/04/discovery/Probe</wsa:Action>"
        "<wsa:MessageID>urn:uuid:%s</wsa:MessageID>"
        "</soap:Header>"
        "<soap:Body><wsd:Probe><wsd:Types>wsdp:Device</wsd:Types></wsd:Probe></soap:Body>"
        "</soap:Envelope>", id);
    struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(WSD_PORT)};
    inet_pton(AF_INET, WSD_GROUP, &to.sin_addr);
    if (sendto(fd, msg, n, 0, (struct sockaddr *)&to, sizeof to) < 0)
        msg_Warn(sd, "probe not sent: %s", vlc_strerror_c(errno));
    else
        msg_Dbg(sd, "probe sent");
}

/* ---- the computer's name (WS-Transfer Get over HTTP) ---- */

/* A whole HTTP response from host:port, or NULL. Waits at most ~3 s; returns early on stop. */
static char *http_post(services_discovery_sys_t *sys, const char *ip, unsigned port, const char *path,
                       const char *body) {
    const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, IPPROTO_TCP);
    if (fd < 0) return NULL;
    struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(port)};
    char *out = NULL;
    size_t len = 0, cap = 0;
    if (inet_pton(AF_INET, ip, &to.sin_addr) != 1) goto done;
    if (connect(fd, (struct sockaddr *)&to, sizeof to) != 0 && errno != EINPROGRESS) goto done;

    char head[512];
    const int hn = snprintf(head, sizeof head,
                            "POST %s HTTP/1.1\r\nHost: %s:%u\r\nContent-Type: application/soap+xml; charset=utf-8\r\n"
                            "User-Agent: wnk_wsd\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
                            path, ip, port, strlen(body));
    if (hn <= 0 || (size_t)hn >= sizeof head) goto done;
    const char *parts[2] = {head, body};
    size_t sizes[2] = {(size_t)hn, strlen(body)};
    for (int round = 0; round < 30 && !atomic_load(&sys->stop); ++round) {  /* 30 × 100 ms */
        const bool sending = sizes[0] + sizes[1] > 0;
        struct pollfd p = {.fd = fd, .events = sending ? POLLOUT : POLLIN};
        const int r = poll(&p, 1, 100);
        if (r < 0 && errno != EINTR) break;
        if (r <= 0) continue;
        if (sending) {
            const int k = sizes[0] > 0 ? 0 : 1;
            const ssize_t w = send(fd, parts[k], sizes[k], MSG_NOSIGNAL);
            if (w < 0) {
                if (errno == EAGAIN || errno == EINTR) continue;
                break;
            }
            parts[k] += w;
            sizes[k] -= (size_t)w;
            continue;
        }
        if (len + 4096 + 1 > cap) {
            if (cap >= 256 * 1024) break;  /* metadata is a few KB */
            cap = cap ? cap * 2 : 8192;
            char *grown = realloc(out, cap);
            if (grown == NULL) break;
            out = grown;
        }
        const ssize_t got = recv(fd, out + len, 4096, 0);
        if (got < 0 && (errno == EAGAIN || errno == EINTR)) continue;
        if (got <= 0) break;  /* closed: the whole response */
        len += (size_t)got;
    }
done:
    close(fd);
    if (out != NULL) out[len] = '\0';
    if (out != NULL && len == 0) {
        free(out);
        out = NULL;
    }
    return out;
}

static char *fetch_name(services_discovery_t *sd, const char *xaddr, const char *endpoint) {
    services_discovery_sys_t *sys = sd->p_sys;
    char ip[INET_ADDRSTRLEN], path[256];
    unsigned port;
    if (!wsd_split_http_url(xaddr, ip, sizeof ip, &port, path, sizeof path)) return NULL;
    char id[37];
    new_uuid(id);
    char body[1536];
    snprintf(body, sizeof body,
             "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
             "<soap:Envelope xmlns:soap=\"http://www.w3.org/2003/05/soap-envelope\""
             " xmlns:wsa=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\">"
             "<soap:Header>"
             "<wsa:To>%s</wsa:To>"
             "<wsa:Action>http://schemas.xmlsoap.org/ws/2004/09/transfer/Get</wsa:Action>"
             "<wsa:MessageID>urn:uuid:%s</wsa:MessageID>"
             "<wsa:ReplyTo><wsa:Address>http://schemas.xmlsoap.org/ws/2004/08/addressing/role/anonymous"
             "</wsa:Address></wsa:ReplyTo>"
             "</soap:Header><soap:Body/></soap:Envelope>",
             endpoint, id);
    char *resp = http_post(sys, ip, port, path, body);
    if (resp == NULL) {
        msg_Dbg(sd, "no metadata from %s", xaddr);
        return NULL;
    }
    char *name = wsd_computer_name(resp);
    free(resp);
    return name;
}

/* ---- the list ---- */

static struct computer *find_computer(services_discovery_sys_t *sys, const char *endpoint) {
    for (unsigned i = 0; i < sys->count; ++i)
        if (strcmp(sys->computers[i].endpoint, endpoint) == 0) return &sys->computers[i];
    return NULL;
}

static void drop_computer(services_discovery_t *sd, unsigned i) {
    services_discovery_sys_t *sys = sd->p_sys;
    struct computer *c = &sys->computers[i];
    if (c->item != NULL) {
        services_discovery_RemoveItem(sd, c->item);
        input_item_Release(c->item);
    }
    free(c->name);
    sys->computers[i] = sys->computers[--sys->count];
}

static void on_match(services_discovery_t *sd, const struct wsd_match *m) {
    services_discovery_sys_t *sys = sd->p_sys;
    struct computer *c = find_computer(sys, m->endpoint);
    char *name;
    if (c != NULL && strcmp(c->ip, m->ip) == 0) {
        const time_t t = now_s();
        c->seen = t;
        /* Shown by its address because its metadata did not answer (port 5357 closed for a while, a
         * lost reply): ask again, at most once a probe period, as each try can take ~3 s. */
        if (c->named || t - c->name_tried < PROBE_EVERY_S) return;
        c->name_tried = t;
        name = fetch_name(sd, m->xaddr, m->endpoint);
        if (name == NULL) return;
        msg_Dbg(sd, "%s is %s", m->ip, name);
    } else {
        name = fetch_name(sd, m->xaddr, m->endpoint);
    }
    const bool named = name != NULL;
    if (name == NULL) name = strdup(m->ip);  /* still reachable by its address */
    if (name == NULL) return;

    if (c != NULL) drop_computer(sd, (unsigned)(c - sys->computers));  /* a new address, or now its name */
    if (sys->count == MAX_COMPUTERS) {
        free(name);
        return;
    }
    char uri[64];
    snprintf(uri, sizeof uri, "smb://%s/", m->ip);
    input_item_t *item = input_item_NewDirectory(uri, name, ITEM_NET);
    if (item == NULL) {
        free(name);
        return;
    }
    c = &sys->computers[sys->count++];
    memset(c, 0, sizeof *c);
    snprintf(c->endpoint, sizeof c->endpoint, "%s", m->endpoint);
    snprintf(c->ip, sizeof c->ip, "%s", m->ip);
    c->name = name;
    c->item = item;
    c->seen = now_s();
    c->named = named;
    c->name_tried = c->seen;
    msg_Dbg(sd, "found %s at %s", name, m->ip);
    services_discovery_AddItem(sd, item);
}

static void forget_silent(services_discovery_t *sd) {
    services_discovery_sys_t *sys = sd->p_sys;
    const time_t t = now_s();
    for (unsigned i = 0; i < sys->count;) {
        if (t - sys->computers[i].seen > FORGET_AFTER_S) {
            msg_Dbg(sd, "%s stopped answering", sys->computers[i].name);
            drop_computer(sd, i);
        } else {
            ++i;
        }
    }
}

static void *Run(void *data) {
    services_discovery_t *sd = data;
    services_discovery_sys_t *sys = sd->p_sys;
    const int fd = probe_socket(sd);
    if (fd < 0) return NULL;
    static const int early[] = {0, 2, 6, 15};  /* seconds after start */
    unsigned next_early = 0;
    const time_t start = now_s();
    time_t last_probe = 0;
    char buf[16384];

    while (!atomic_load(&sys->stop)) {
        const time_t t = now_s();
        const bool due = next_early < ARRAY_SIZE(early) ? t - start >= early[next_early]
                                                         : t - last_probe >= PROBE_EVERY_S;
        if (due) {
            send_probe(sd, fd);
            last_probe = t;
            if (next_early < ARRAY_SIZE(early)) ++next_early;
            forget_silent(sd);
        }
        struct pollfd p = {.fd = fd, .events = POLLIN};
        if (poll(&p, 1, 250) <= 0) continue;
        struct sockaddr_in from;
        socklen_t from_len = sizeof from;
        const ssize_t n = recvfrom(fd, buf, sizeof buf - 1, 0, (struct sockaddr *)&from, &from_len);
        if (n <= 0) continue;
        buf[n] = '\0';
        struct wsd_match m;
        char sender[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &from.sin_addr, sender, sizeof sender);
        if (!wsd_parse_probe_match(buf, sender, &m)) continue;  /* not a computer, or not a match */
        on_match(sd, &m);
    }
    close(fd);
    return NULL;
}

static int Open(vlc_object_t *obj) {
    services_discovery_t *sd = (services_discovery_t *)obj;
    services_discovery_sys_t *sys = calloc(1, sizeof *sys);
    if (sys == NULL) return VLC_ENOMEM;
    atomic_init(&sys->stop, false);
    sd->p_sys = sys;
    sd->description = "Windows computers (WS-Discovery)";
    if (vlc_clone(&sys->thread, Run, sd, VLC_THREAD_PRIORITY_LOW) != 0) {
        free(sys);
        return VLC_EGENERIC;
    }
    return VLC_SUCCESS;
}

static void Close(vlc_object_t *obj) {
    services_discovery_t *sd = (services_discovery_t *)obj;
    services_discovery_sys_t *sys = sd->p_sys;
    atomic_store(&sys->stop, true);
    vlc_join(sys->thread, NULL);
    for (unsigned i = 0; i < sys->count; ++i) {  /* the discovery goes away with its items */
        input_item_Release(sys->computers[i].item);
        free(sys->computers[i].name);
    }
    free(sys);
}
