#include "../include/netstack.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void){
 uint8_t mac[6]={0x02,0x00,0x00,0x00,0x00,0x01},packet[512];
 net_eth_frame eth;net_ipv4_packet ip;net_udp_datagram udp;
 size_t n=net_arp_request_build(packet,sizeof(packet),mac,0xC0A80164u,0xC0A80101u);
 assert(n==42&&packet[12]==0x08&&packet[13]==0x06&&packet[20]==0&&packet[21]==1);
 n=net_dhcp_discover_build(packet,sizeof(packet),mac,0x12345678u);
 assert(n>282&&net_ethernet_parse(packet,n,&eth)&&eth.type==0x0800);
 assert(net_ipv4_parse(eth.payload,eth.payload_length,&ip)&&ip.protocol==17);
 assert(net_udp_parse(ip.payload,ip.payload_length,&udp)&&udp.source_port==68&&udp.destination_port==67);
 assert(udp.payload[0]==1&&udp.payload[4]==0x12&&udp.payload[7]==0x78);
 n=net_dns_query_build(packet,sizeof(packet),0xCAFE,"Example.COM");
 assert(n==29&&packet[0]==0xCA&&packet[1]==0xFE&&packet[12]==7&&!memcmp(packet+13,"example",7));
 assert(packet[n-4]==0&&packet[n-3]==1&&packet[n-2]==0&&packet[n-1]==1);
 assert(!net_ethernet_parse(packet,5,&eth));
 puts("CarsonNet protocol tests passed");return 0;
}
