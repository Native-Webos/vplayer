/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * WS-Discovery message parsing for wnk_wsd: plain C, no VLC, so it is tested on its own
 * (modules/wnk_wsd/test_wsd_parse.c). Elements are matched by local name, whatever their namespace
 * prefix (Windows uses wsd:, wsa:, pub:; other stacks d:, a:...).
 */
#ifndef WSD_PARSE_H
#define WSD_PARSE_H

#include <stdbool.h>
#include <stddef.h>

struct wsd_match {
    char endpoint[128];  /* EndpointReference/Address: the device's stable id (urn:uuid:...) */
    char xaddr[256];     /* its metadata address: http://<IPv4>:5357/<id> */
    char ip[16];         /* the IPv4 address to reach it at */
};

/* A ProbeMatches answer from a computer (Types naming "Computer": Windows' pub:Computer).
 * `sender` is the address the datagram came from, used when XAddrs has no IPv4 address. */
bool wsd_parse_probe_match(const char *xml, const char *sender, struct wsd_match *out);

/* "http://192.0.2.30:5357/abc" → "192.0.2.30", 5357, "/abc" (port 80 and path "/" by default).
 * IPv4 hosts only. */
bool wsd_split_http_url(const char *url, char *ip, size_t ip_len, unsigned *port, char *path, size_t path_len);

/* The computer's name from its metadata (a WS-Transfer GetResponse): pub:Computer
 * ("OFFICE-PC/Workgroup:WORKGROUP" → "OFFICE-PC", "LAPTOP/NotJoined" → "LAPTOP"). malloc'd, or NULL. */
char *wsd_computer_name(const char *xml);

/* The text of the first element with this local name (entities &amp; &lt; &gt; &quot; &apos;
 * decoded, surrounding spaces trimmed). False when absent or too long for `out`. */
bool wsd_element_text(const char *xml, const char *local_name, char *out, size_t out_len);

#endif
