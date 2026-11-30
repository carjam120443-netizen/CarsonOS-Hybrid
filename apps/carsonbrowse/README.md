# CarsonBrowse Beta

CarsonBrowse is the native CarsonOS browser project. It is an experimental, text-first browser core—not Firefox and not a rebrand.

## Beta features in this milestone

- HTTP URL parsing with host, port, path, and query handling.
- Bounded HTTP/1.x response parsing.
- Bounded HTML-to-text extraction with title capture, common named entities, and script/style suppression.
- Back/forward history (16 entries).
- A transport callback boundary (cb_fetch_fn) for a future CarsonNet socket implementation.
- Host-side regression checks: make carsonbrowse-check.

The desktop launcher and carsonbrowse shell hook identify the beta core. The parser can process a response supplied by a transport callback, but the current ISO does not yet have a connected browser window or live network transport.

## Not yet available

- HTTPS/TLS or certificate validation
- TCP sockets, DNS resolution, DHCP, or an end-to-end HTTP transport
- HTML links/navigation UI, CSS layout, images, JavaScript, downloads, or tabs
- User-mode process isolation

Do not enter passwords or other sensitive information into this prototype. It must not claim a connection is secure or silently downgrade HTTPS to HTTP.

## CarsonNet foundations

The repository includes bounded Ethernet, IPv4, and UDP frame parsers plus ARP request, DHCP Discover, and DNS query packet builders. These are protocol building blocks only: they are not wired to the E1000 DMA rings and do not provide working internet access yet.

Wi-Fi hardware support is a separate future driver layer. The current target remains VirtualBox's emulated Intel PRO/1000 Ethernet adapter; no wireless chipset is supported.

## Testing

Run make carsonbrowse-check and make carsonnet-check with a host C compiler. A successful host test does not prove that the kernel boots or that network traffic works in a VM.
