/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "wsd_parse.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <arpa/inet.h>

static bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

/* The content of the first element named `local_name` (any prefix): its start and length. */
static const char *find_element(const char *xml, const char *local_name, size_t *len) {
    const size_t want = strlen(local_name);
    for (const char *p = strchr(xml, '<'); p != NULL; p = strchr(p + 1, '<')) {
        const char *name = p + 1;
        if (*name == '/' || *name == '?' || *name == '!') continue;
        const char *end = name;
        while (*end && !is_space(*end) && *end != '>' && *end != '/') ++end;
        const char *colon = memchr(name, ':', (size_t)(end - name));
        const char *local = colon ? colon + 1 : name;
        if ((size_t)(end - local) != want || memcmp(local, local_name, want) != 0) continue;
        const char *gt = strchr(end, '>');
        if (gt == NULL) return NULL;
        if (gt[-1] == '/') {  /* <x/>: empty */
            *len = 0;
            return gt + 1;
        }
        const char *content = gt + 1;
        const char *close = strchr(content, '<');  /* text content: up to the next tag */
        if (close == NULL) return NULL;
        *len = (size_t)(close - content);
        return content;
    }
    return NULL;
}

bool wsd_element_text(const char *xml, const char *local_name, char *out, size_t out_len) {
    size_t len;
    const char *s = find_element(xml, local_name, &len);
    if (s == NULL || out_len == 0) return false;
    while (len > 0 && is_space(*s)) ++s, --len;
    while (len > 0 && is_space(s[len - 1])) --len;
    static const struct { const char *ent; char c; } kEntities[] = {
        {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''},
    };
    size_t o = 0;
    for (size_t i = 0; i < len;) {
        char c = s[i];
        size_t step = 1;
        if (c == '&') {
            for (size_t k = 0; k < sizeof kEntities / sizeof kEntities[0]; ++k) {
                const size_t n = strlen(kEntities[k].ent);
                if (i + n <= len && memcmp(s + i, kEntities[k].ent, n) == 0) {
                    c = kEntities[k].c;
                    step = n;
                    break;
                }
            }
        }
        if (o + 1 >= out_len) return false;
        out[o++] = c;
        i += step;
    }
    out[o] = '\0';
    return true;
}

bool wsd_split_http_url(const char *url, char *ip, size_t ip_len, unsigned *port, char *path, size_t path_len) {
    static const char kScheme[] = "http://";
    if (strncmp(url, kScheme, sizeof kScheme - 1) != 0) return false;
    const char *host = url + sizeof kScheme - 1;
    const char *host_end = host;
    while (*host_end && *host_end != ':' && *host_end != '/') ++host_end;
    const size_t host_len = (size_t)(host_end - host);
    char host_buf[INET_ADDRSTRLEN];
    if (host_len == 0 || host_len >= sizeof host_buf || host_len >= ip_len) return false;
    memcpy(host_buf, host, host_len);
    host_buf[host_len] = '\0';
    struct in_addr a;
    if (inet_pton(AF_INET, host_buf, &a) != 1) return false;  /* IPv4 only ("[fe80::...]" is not) */
    unsigned p = 80;
    const char *rest = host_end;
    if (*rest == ':') {
        char *after;
        const unsigned long v = strtoul(rest + 1, &after, 10);
        if (after == rest + 1 || v == 0 || v > 65535) return false;
        p = (unsigned)v;
        rest = after;
    }
    if (*rest != '\0' && *rest != '/') return false;
    const char *path_src = *rest == '/' ? rest : "/";
    if (strlen(path_src) >= path_len) return false;
    memcpy(ip, host_buf, host_len + 1);
    *port = p;
    strcpy(path, path_src);
    return true;
}

bool wsd_parse_probe_match(const char *xml, const char *sender, struct wsd_match *out) {
    char types[512], xaddrs[1024];
    if (strstr(xml, "ProbeMatches") == NULL) return false;  /* only answers to our Probe */
    if (!wsd_element_text(xml, "Types", types, sizeof types) || strstr(types, "Computer") == NULL) return false;
    if (!wsd_element_text(xml, "Address", out->endpoint, sizeof out->endpoint) || out->endpoint[0] == '\0')
        return false;
    if (!wsd_element_text(xml, "XAddrs", xaddrs, sizeof xaddrs)) return false;

    /* XAddrs: space-separated addresses (IPv4, IPv6...): the first IPv4 one. */
    for (char *save = NULL, *tok = strtok_r(xaddrs, " \t\r\n", &save); tok != NULL;
         tok = strtok_r(NULL, " \t\r\n", &save)) {
        char ip[INET_ADDRSTRLEN], path[256];
        unsigned port;
        if (strlen(tok) >= sizeof out->xaddr ||
            !wsd_split_http_url(tok, ip, sizeof ip, &port, path, sizeof path))
            continue;
        strcpy(out->xaddr, tok);
        strcpy(out->ip, ip);
        return true;
    }
    /* No IPv4 metadata address: the computer is still reachable where the answer came from. */
    struct in_addr a;
    if (sender == NULL || strlen(sender) >= sizeof out->ip || inet_pton(AF_INET, sender, &a) != 1) return false;
    strcpy(out->ip, sender);
    snprintf(out->xaddr, sizeof out->xaddr, "http://%s:5357/", sender);
    return true;
}

char *wsd_computer_name(const char *xml) {
    char text[256];
    if (wsd_element_text(xml, "Computer", text, sizeof text) && text[0] != '\0') {
        char *slash = strchr(text, '/');  /* "NAME/Workgroup:WORKGROUP", "NAME/Domain:corp.example" */
        if (slash != NULL) *slash = '\0';
        if (text[0] != '\0') return strdup(text);
    }
    /* Not wsdp:FriendlyName: on Windows it is "Microsoft Publication Service Device Host". */
    return NULL;
}
