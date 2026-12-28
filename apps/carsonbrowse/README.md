# CarsonBrowse Beta

CarsonBrowse is the native CarsonOS browser project. It is an experimental, text-first browser core—not Firefox and not a rebrand.

## Beta features in this milestone

- HTTP URL parsing with host, port, path, and query handling.
- Bounded HTTP/1.x response parsing.
- Bounded HTML-to-text extraction with title capture, common named entities, and script/style suppression.
- Back/forward history (16 entries).
- A transport callback boundary (`cb_fetch_fn`) for a future, separately implemented transport.
- Host-side regression checks: make carsonbrowse-check.

The desktop launcher and carsonbrowse shell hook identify the beta core. The parser can process a response supplied by a transport callback, but the current ISO does not yet have a connected browser window or live network transport.

## Not yet available

- HTTPS/TLS or certificate validation
- TCP sockets, DNS resolution, DHCP, or an end-to-end HTTP transport
- HTML links/navigation UI, CSS layout, images, JavaScript, downloads, or tabs
- User-mode process isolation

Do not enter passwords or other sensitive information into this prototype. It must not claim a connection is secure or silently downgrade HTTPS to HTTP.

## Transport boundary

CarsonBrowse is an offline parser/request core. No kernel network driver, packet stack, socket layer, or live transport is included in CarsonOS Hybrid. A host-side test can exercise parsing and request construction without opening a network connection.

## Testing

Run `make carsonbrowse-check` with a host C compiler. This tests the browser core only; it does not open a network connection or prove that the kernel boots.
