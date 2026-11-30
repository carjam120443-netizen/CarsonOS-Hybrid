#ifndef CARSONOS_NETSTACK_H
#define CARSONOS_NETSTACK_H
#include <stddef.h>
#include <stdint.h>
#define NET_ETH_HEADER_SIZE 14u
#define NET_IPV4_MIN_HEADER_SIZE 20u
#define NET_UDP_HEADER_SIZE 8u
#define NET_DHCP_DISCOVER_SIZE 300u
typedef struct { uint8_t destination[6], source[6]; uint16_t type; const uint8_t *payload; size_t payload_length; } net_eth_frame;
typedef struct { uint32_t source, destination; uint8_t protocol; const uint8_t *payload; size_t payload_length; } net_ipv4_packet;
typedef struct { uint16_t source_port, destination_port; const uint8_t *payload; size_t payload_length; } net_udp_datagram;
int net_ethernet_parse(const void *bytes,size_t length,net_eth_frame *out);
int net_ipv4_parse(const void *bytes,size_t length,net_ipv4_packet *out);
int net_udp_parse(const void *bytes,size_t length,net_udp_datagram *out);
size_t net_arp_request_build(uint8_t *out,size_t capacity,const uint8_t source_mac[6],uint32_t source_ip,uint32_t target_ip);
size_t net_dhcp_discover_build(uint8_t *out,size_t capacity,const uint8_t source_mac[6],uint32_t xid);
size_t net_dns_query_build(uint8_t *out,size_t capacity,uint16_t id,const char *hostname);
#endif
