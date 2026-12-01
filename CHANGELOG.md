# Changelog

All notable changes to this project will be documented in this file.

## [1.0.0] - 2026-12-01

### Added
- Fluent, immutable Java-style `HttpClient::Builder` and `HttpRequest::Builder` in C++17.
- Complete PIMPL isolation in public headers (zero `<curl/curl.h>`, `<windows.h>`, or `<winsock2.h>` exposure).
- Synchronous (`send`), asynchronous (`send_async`), and $O(1)$-RAM streaming file downloads (`send_to_file`, `send_to_file_async`).
- Thread-safe `CURL*` easy handle pool (up to 8 reused handles with `curl_easy_reset()` for TCP/TLS keep-alive).
- REST productivity helpers: `base_uri()` with relative request paths, `bearer_auth()`, `basic_auth()`, and `form_url_encoded()`.
- Configurable exponential-backoff `RetryPolicy` for transient connection, timeout, `429`, and `5xx` failures.
- Network and security controls: `proxy()`, `HttpVersion` (`Auto`, `Http1_1`, `Http2`), `max_response_bytes()`, `RedirectPolicy` (`Never`, `Normal` preventing HTTPS-to-HTTP downgrades, `Always`), and CR/LF header-injection protection.
- Case-insensitive multi-value `HttpHeaders`, RFC 3986 query parameter encoding, and typed `HttpException` hierarchy.
- CMake `FetchContent` support, examples, GitHub Actions CI, and end-to-end offline loopback test suite.
