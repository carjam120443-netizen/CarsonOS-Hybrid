# CarsonNet subsystem

Initial hardware target: VirtualBox Intel PRO/1000 MT Desktop (82540EM), attached to NAT. A normal home gateway uses standard Ethernet, IPv4, DHCP, DNS, and TCP/IP; no carrier-specific network driver is required.

## Implemented building blocks

- E1000 initialization for the VirtualBox 82540EM: enables PCI memory decoding and bus mastering before MMIO, resets the controller, configures static RX/TX descriptor rings, and exposes bounded frame-copy APIs.
- Ethernet frame parser.
- IPv4 packet parser with header-length, total-length, and header-checksum validation.
- UDP datagram parser with length validation.
- ARP request frame builder.
- DHCP Discover frame builder.
- DNS query builder.
- Host tests via make carsonnet-check.

## Integration status

Kernel startup attempts E1000 initialization after PCI discovery. CarsonShell now provides `net status`, `net up`, and `net help`. `net up` retries PCI discovery and E1000 initialization if the controller is not already ready. `net status` reports controller initialization and the live link bit separately; `READY` means the controller and descriptor rings initialized, while `LINK: UP` is read from the hardware status register and still depends on the VirtualBox adapter being connected. These commands do not configure an IP address or provide internet access. RX/TX frame APIs exist, but the receive poll loop and protocol helpers are not yet connected into a complete network stack. DHCP lease management, ARP cache/replies, IPv4 configuration/routing, UDP sockets, DNS response parsing, ICMP ping, TCP, TLS, and a socket API remain future work. The shell recognizes `net dhcp`, `net ip`, `net dns`, and `net ping` but explicitly reports these features as not implemented. A ready controller and link do not by themselves mean internet access works.

Wi-Fi is not Ethernet: it needs 802.11 management/authentication, association, encryption, and chipset-specific radio drivers. This milestone adds no Wi-Fi chipset driver. A future CarsonWiFi layer should sit below the common network interface and support a specific documented adapter rather than pretending generic Wi-Fi support exists.

Package installation remains disabled until secure transport, persistent storage, and integrity verification are implemented.
