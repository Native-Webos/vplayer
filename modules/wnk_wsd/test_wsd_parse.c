/* SPDX-License-Identifier: GPL-3.0-or-later
 * Tests for wsd_parse.c, on the build machine:  cc -o /tmp/t test_wsd_parse.c wsd_parse.c && /tmp/t
 * The messages follow real answers (Windows' publication service, a printer, an ONVIF camera), with
 * made-up ids, addresses and names. */
#include "wsd_parse.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
#define CHECK_STR(a, b) do { const char *a_ = (a); if (a_ == NULL || strcmp(a_, (b)) != 0) { \
    printf("FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, a_ ? a_ : "(null)", (b)); ++failures; } } while (0)

/* Windows (FDResPub), one line as sent. */
static const char kWindowsMatch[] =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?><soap:Envelope xmlns:soap=\"http://www.w3.org/2003/05/soap-envelope\" "
    "xmlns:wsa=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\" xmlns:wsd=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\" "
    "xmlns:wsdp=\"http://schemas.xmlsoap.org/ws/2006/02/devprof\" xmlns:pub=\"http://schemas.microsoft.com/windows/pub/2005/07\">"
    "<soap:Header><wsa:To>http://schemas.xmlsoap.org/ws/2004/08/addressing/role/anonymous</wsa:To>"
    "<wsa:Action>http://schemas.xmlsoap.org/ws/2005/04/discovery/ProbeMatches</wsa:Action>"
    "<wsa:MessageID>urn:uuid:11111111-1111-4111-8111-111111111111</wsa:MessageID>"
    "<wsa:RelatesTo>urn:uuid:22222222-2222-4222-8222-222222222222</wsa:RelatesTo>"
    "<wsd:AppSequence InstanceId=\"7\" SequenceId=\"urn:uuid:33333333-3333-4333-8333-333333333333\" MessageNumber=\"717\">"
    "</wsd:AppSequence></soap:Header><soap:Body><wsd:ProbeMatches><wsd:ProbeMatch><wsa:EndpointReference>"
    "<wsa:Address>urn:uuid:aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee</wsa:Address></wsa:EndpointReference>"
    "<wsd:Types>wsdp:Device pub:Computer</wsd:Types>"
    "<wsd:XAddrs>http://[fe80::1%25eth0]:5357/aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee/ "
    "http://10.0.0.42:5357/aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee/</wsd:XAddrs>"
    "<wsd:MetadataVersion>11</wsd:MetadataVersion></wsd:ProbeMatch></wsd:ProbeMatches></soap:Body></soap:Envelope>";

/* A network printer: indented, another prefix, not a computer. */
static const char kPrinterMatch[] =
    "<?xml version='1.0' ?>\n<soap:Envelope xmlns:soap=\"http://www.w3.org/2003/05/soap-envelope\" "
    "xmlns:wsa=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\" xmlns:wsdisco=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\">\n"
    "\t<soap:Header>\n\t\t<wsa:Action>http://schemas.xmlsoap.org/ws/2005/04/discovery/ProbeMatches</wsa:Action>\n"
    "\t\t<wsdisco:AppSequence InstanceId=\"290\" MessageNumber=\"25\"/>\n\t</soap:Header>\n\t<soap:Body>\n"
    "\t\t<wsdisco:ProbeMatches>\n\t\t\t<wsdisco:ProbeMatch>\n\t\t\t\t<wsa:EndpointReference>\n"
    "\t\t\t\t\t<wsa:Address>urn:uuid:00000000-0000-1000-8000-000000000001</wsa:Address>\n"
    "\t\t\t\t</wsa:EndpointReference>\n\t\t\t\t<wsdisco:Types>wsdp:Device wprt:PrintDeviceType</wsdisco:Types>\n"
    "\t\t\t\t<wsdisco:XAddrs>http://10.0.0.50:80/wsd/pnpx-metadata.cgi</wsdisco:XAddrs>\n"
    "\t\t\t</wsdisco:ProbeMatch>\n\t\t</wsdisco:ProbeMatches>\n\t</soap:Body>\n</soap:Envelope>\n";

/* A Samba/wsdd computer, indented, its XAddrs only IPv6. */
static const char kIpv6OnlyMatch[] =
    "<soap:Envelope><soap:Header><wsa:Action>http://schemas.xmlsoap.org/ws/2005/04/discovery/ProbeMatches</wsa:Action>"
    "</soap:Header><soap:Body><wsd:ProbeMatches><wsd:ProbeMatch>\n  <wsa:EndpointReference>\n"
    "    <wsa:Address> urn:uuid:12345678-1234-4234-8234-123456789abc </wsa:Address>\n  </wsa:EndpointReference>\n"
    "  <wsd:Types>pub:Computer</wsd:Types>\n  <wsd:XAddrs>http://[fd00::5]:5357/x</wsd:XAddrs>\n"
    "</wsd:ProbeMatch></wsd:ProbeMatches></soap:Body></soap:Envelope>";

/* A Hello announcement (not an answer to our Probe). */
static const char kHello[] =
    "<soap:Envelope><soap:Body><wsd:Hello><wsa:EndpointReference><wsa:Address>urn:uuid:x</wsa:Address>"
    "</wsa:EndpointReference><wsd:Types>wsdp:Device pub:Computer</wsd:Types>"
    "<wsd:XAddrs>http://10.0.0.42:5357/x</wsd:XAddrs></wsd:Hello></soap:Body></soap:Envelope>";

/* Windows' GetResponse (metadata), shortened. */
static const char kMetadata[] =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?><soap:Envelope xmlns:soap=\"http://www.w3.org/2003/05/soap-envelope\" "
    "xmlns:wsx=\"http://schemas.xmlsoap.org/ws/2004/09/mex\" xmlns:wsdp=\"http://schemas.xmlsoap.org/ws/2006/02/devprof\" "
    "xmlns:un0=\"http://schemas.microsoft.com/windows/pnpx/2005/10\" xmlns:pub=\"http://schemas.microsoft.com/windows/pub/2005/07\">"
    "<soap:Body><wsx:Metadata><wsx:MetadataSection Dialect=\"http://schemas.xmlsoap.org/ws/2006/02/devprof/ThisDevice\">"
    "<wsdp:ThisDevice><wsdp:FriendlyName>Microsoft Publication Service Device Host</wsdp:FriendlyName></wsdp:ThisDevice>"
    "</wsx:MetadataSection><wsx:MetadataSection><wsdp:ThisModel><un0:DeviceCategory>Computers</un0:DeviceCategory>"
    "</wsdp:ThisModel></wsx:MetadataSection><wsx:MetadataSection><wsdp:Relationship><wsdp:Host><wsa:EndpointReference>"
    "<wsa:Address>urn:uuid:aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee</wsa:Address></wsa:EndpointReference>"
    "<wsdp:Types>pub:Computer</wsdp:Types><pub:Computer>DESKTOP-AB12/Workgroup:WORKGROUP</pub:Computer>"
    "</wsdp:Host></wsdp:Relationship></wsx:MetadataSection></wsx:Metadata></soap:Body></soap:Envelope>";

int main(void) {
    struct wsd_match m;

    /* A Windows computer: the IPv4 metadata address, past the IPv6 one. */
    CHECK(wsd_parse_probe_match(kWindowsMatch, "10.0.0.42", &m));
    CHECK_STR(m.endpoint, "urn:uuid:aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee");
    CHECK_STR(m.xaddr, "http://10.0.0.42:5357/aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee/");
    CHECK_STR(m.ip, "10.0.0.42");

    /* Not computers, or not an answer. */
    CHECK(!wsd_parse_probe_match(kPrinterMatch, "10.0.0.50", &m));
    CHECK(!wsd_parse_probe_match(kHello, "10.0.0.42", &m));
    CHECK(!wsd_parse_probe_match("", "10.0.0.1", &m));
    CHECK(!wsd_parse_probe_match("<a:ProbeMatches><a:Types>pub:Computer", "10.0.0.1", &m));  /* cut short */

    /* Only IPv6 metadata addresses: reached where the answer came from; spaces trimmed. */
    CHECK(wsd_parse_probe_match(kIpv6OnlyMatch, "10.0.0.7", &m));
    CHECK_STR(m.endpoint, "urn:uuid:12345678-1234-4234-8234-123456789abc");
    CHECK_STR(m.ip, "10.0.0.7");
    CHECK_STR(m.xaddr, "http://10.0.0.7:5357/");
    CHECK(!wsd_parse_probe_match(kIpv6OnlyMatch, "fe80::1", &m));

    /* URLs. */
    char ip[16], path[64];
    unsigned port;
    CHECK(wsd_split_http_url("http://192.0.2.30:5357/abc/", ip, sizeof ip, &port, path, sizeof path));
    CHECK_STR(ip, "192.0.2.30");
    CHECK(port == 5357);
    CHECK_STR(path, "/abc/");
    CHECK(wsd_split_http_url("http://10.1.2.3", ip, sizeof ip, &port, path, sizeof path));
    CHECK(port == 80);
    CHECK_STR(path, "/");
    CHECK(!wsd_split_http_url("https://10.1.2.3/", ip, sizeof ip, &port, path, sizeof path));
    CHECK(!wsd_split_http_url("http://[fe80::1]:5357/", ip, sizeof ip, &port, path, sizeof path));
    CHECK(!wsd_split_http_url("http://printer.local/", ip, sizeof ip, &port, path, sizeof path));
    CHECK(!wsd_split_http_url("http://10.1.2.3:99999/", ip, sizeof ip, &port, path, sizeof path));
    CHECK(!wsd_split_http_url("http://10.1.2.3:80x/", ip, sizeof ip, &port, path, sizeof path));

    /* Names. */
    char *name = wsd_computer_name(kMetadata);
    CHECK_STR(name, "DESKTOP-AB12");
    free(name);
    name = wsd_computer_name("<pub:Computer>LAPTOP/NotJoined</pub:Computer>");
    CHECK_STR(name, "LAPTOP");
    free(name);
    name = wsd_computer_name("<pub:Computer>ROOM&amp;BOARD/Domain:corp.example</pub:Computer>");
    CHECK_STR(name, "ROOM&BOARD");
    free(name);
    CHECK(wsd_computer_name("<wsdp:FriendlyName>Microsoft Publication Service Device Host</wsdp:FriendlyName>") == NULL);
    CHECK(wsd_computer_name("<pub:Computer>/Workgroup:X</pub:Computer>") == NULL);
    CHECK(wsd_computer_name("<pub:Computer/>") == NULL);

    /* Element text. */
    char out[8];
    CHECK(!wsd_element_text("<a>0123456789</a>", "a", out, sizeof out));  /* too long */
    CHECK(wsd_element_text("<x:a attr=\"1\">v</x:a>", "a", out, sizeof out));
    CHECK_STR(out, "v");
    CHECK(!wsd_element_text("<ab>v</ab>", "a", out, sizeof out));

    if (failures == 0) printf("wsd_parse: all passed\n");
    return failures != 0;
}
