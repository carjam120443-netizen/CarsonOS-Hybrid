# CarsonBrowse Beta

CarsonBrowse is the native CarsonOS browser project. It is an experimental, text-first browser core—not Firefox and not a rebrand.

## Beta features in this milestone

- HTTP URL parsing with host, port, path, and query handling.
- Bounded HTTP/1.x response parsing.
- Bounded HTML-to-text extraction with title capture, common named entities, and script/style suppression.
- Back/forward history (16 entries).
- Host-side regression checks: make carsonbrowse-check.

The desktop launcher and carsonbrowse shell hook identify the beta core. The parser can process a response supplied by a test harness, but the offline kernel build has no network driver or live transport.

## Not yet available

- HTTPS/TLS or certificate validation
- TCP sockets, DNS resolution, DHCP, or an end-to-end HTTP transport
- HTML links/navigation UI, CSS layout, images, JavaScript, downloads, or tabs
- User-mode process isolation

Do not enter passwords or other sensitive information into this prototype. It must not claim a connection is secure or silently downgrade HTTPS to HTTP.

## Offline build

Networking is intentionally disabled in the current offline-only kernel build. CarsonBrowse remains an offline parser/core prototype and cannot fetch pages.

## Testing

Run make carsonbrowse-check with a host C compiler. A successful host test does not prove that the kernel boots.
