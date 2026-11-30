#include "../../include/netstack.h"

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}
static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}
static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v;
}
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static void copy6(uint8_t *d, const uint8_t *s)
{
    for (unsigned i = 0; i < 6; ++i) d[i] = s[i];
}
static uint16_t checksum(const uint8_t *p, size_t n)
{
    uint32_t sum = 0;
    while (n > 1) { sum += be16(p); p += 2; n -= 2; }
    if (n) sum += (uint16_t)p[0] << 8;
    while (sum >> 16) sum = (sum & 0xffffu) + (sum >> 16);
    return (uint16_t)~sum;
}

int net_ethernet_parse(const void *data, size_t n, net_eth_frame *out)
{
    const uint8_t *p = (const uint8_t *)data;
    if (!p || !out || n < NET_ETH_HEADER_SIZE) return 0;
    copy6(out->destination, p); copy6(out->source, p + 6);
    out->type = be16(p + 12); out->payload = p + 14;
    out->payload_length = n - 14; return 1;
}
int net_ipv4_parse(const void *data, size_t n, net_ipv4_packet *out)
{
    const uint8_t *p = (const uint8_t *)data;
    size_t header, total;
    if (!p || !out || n < 20 || (p[0] >> 4) != 4) return 0;
    header = (size_t)(p[0] & 15u) * 4u;
    if (header < 20 || header > n) return 0;
    total = be16(p + 2);
    if (total < header || total > n || checksum(p, header) != 0) return 0;
    out->source = be32(p + 12); out->destination = be32(p + 16);
    out->protocol = p[9]; out->payload = p + header;
    out->payload_length = total - header; return 1;
}
int net_udp_parse(const void *data, size_t n, net_udp_datagram *out)
{
    const uint8_t *p = (const uint8_t *)data;
    size_t length;
    if (!p || !out || n < NET_UDP_HEADER_SIZE) return 0;
    length = be16(p + 4);
    if (length < NET_UDP_HEADER_SIZE || length > n) return 0;
    out->source_port = be16(p); out->destination_port = be16(p + 2);
    out->payload = p + 8; out->payload_length = length - 8; return 1;
}
size_t net_arp_request_build(uint8_t *out, size_t cap,
                             const uint8_t mac[6], uint32_t source_ip,
                             uint32_t target_ip)
{
    if (!out || !mac || cap < 42) return 0;
    for (unsigned i = 0; i < 6; ++i) out[i] = 0xff;
    copy6(out + 6, mac); put16(out + 12, 0x0806);
    put16(out + 14, 1); put16(out + 16, 0x0800);
    out[18] = 6; out[19] = 4; put16(out + 20, 1);
    copy6(out + 22, mac); put32(out + 28, source_ip);
    for (unsigned i = 0; i < 6; ++i) out[32 + i] = 0;
    put32(out + 38, target_ip); return 42;
}
size_t net_dhcp_discover_build(uint8_t *out, size_t cap,
                               const uint8_t mac[6], uint32_t xid)
{
    const size_t total = 14 + 20 + 8 + 240 + 12;
    if (!out || !mac || cap < total) return 0;
    for (size_t i = 0; i < total; ++i) out[i] = 0;
    for (unsigned i = 0; i < 6; ++i) out[i] = 0xff;
    copy6(out + 6, mac); put16(out + 12, 0x0800);
    uint8_t *ip = out + 14;
    ip[0] = 0x45; put16(ip + 2, (uint16_t)(total - 14));
    put16(ip + 4, (uint16_t)xid); put16(ip + 6, 0x4000);
    ip[8] = 64; ip[9] = 17; put32(ip + 12, 0);
    put32(ip + 16, 0xffffffffu); put16(ip + 10, checksum(ip, 20));
    uint8_t *udp = ip + 20;
    put16(udp, 68); put16(udp + 2, 67);
    put16(udp + 4, (uint16_t)(total - 34));
    uint8_t *bootp = udp + 8;
    bootp[0] = 1; bootp[1] = 1; bootp[2] = 6;
    put32(bootp + 4, xid); bootp[10] = 0x80;
    copy6(bootp + 28, mac); put32(bootp + 236, 0x63825363u);
    uint8_t *options = bootp + 240;
    options[0] = 53; options[1] = 1; options[2] = 1;
    options[3] = 55; options[4] = 2; options[5] = 1;
    options[6] = 3; options[7] = 255;
    return total;
}
size_t net_dns_query_build(uint8_t *out, size_t cap, uint16_t id,
                           const char *host)
{
    size_t pos = 12, start = 0;
    if (!out || !host || !host[0] || cap < 17) return 0;
    for (size_t i = 0; i < 12; ++i) out[i] = 0;
    put16(out, id); put16(out + 2, 0x0100); put16(out + 4, 1);
    while (host[start]) {
        size_t end = start;
        while (host[end] && host[end] != '.') ++end;
        size_t length = end - start;
        if (!length || length > 63 || pos + length + 2 + 4 > cap) return 0;
        out[pos++] = (uint8_t)length;
        for (size_t i = start; i < end; ++i) {
            char c = host[i];
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            out[pos++] = (uint8_t)c;
        }
        if (!host[end]) { start = end; break; }
        start = end + 1;
    }
    if (pos + 5 > cap) return 0;
    out[pos++] = 0; put16(out + pos, 1); pos += 2;
    put16(out + pos, 1); pos += 2;
    return pos;
}
