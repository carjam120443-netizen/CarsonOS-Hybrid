# CarsonNet subsystem

Initial hardware target: VirtualBox Intel PRO/1000 MT Desktop (82540EM), attached to NAT. A normal home gateway uses standard Ethernet, IPv4, DHCP, DNS, and TCP/IP; no carrier-specific network driver is required.

## Implemented building blocks

- Existing E1000 polling driver with static RX/TX descriptor rings and bounded frame-copy APIs.
- Ethernet frame parser.
- IPv4 packet parser with header-length, total-length, and header-checksum validation.
- UDP datagram parser with length validation.
- ARP request frame builder.
- DHCP Discover frame builder.
- DNS query builder.
- Host tests via make carsonnet-check.

## Integration status

These protocol helpers are deliberately kept separate from hardware I/O. The E1000 driver is not enabled during boot, and the packet helpers are not yet connected to the RX/TX rings. DHCP lease management, ARP cache/replies, IPv4 routing, UDP sockets, DNS response parsing, TCP, TLS, and a socket API remain future work. Do not interpret the presence of packet builders as working internet access.

Wi-Fi is not Ethernet: it needs 802.11 management/authentication, association, encryption, and chipset-specific radio drivers. This milestone adds no Wi-Fi chipset driver. A future CarsonWiFi layer should sit below the common network interface and support a specific documented adapter rather than pretending generic Wi-Fi support exists.

Package installation remains disabled until secure transport, persistent storage, and integrity verification are implemented.
