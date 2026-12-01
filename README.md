# cpp-http-client

A modern **C++17** HTTP/HTTPS client library with a fluent, immutable builder API inspired by Java's `java.net.http.HttpClient`, powered internally by `libcurl` behind a strict PIMPL boundary.

## Table of Contents

- [Key Features](#key-features)
- [Why cpp-http-client?](#why-cpp-http-client)
- [Requirements & Installing libcurl](#requirements--installing-libcurl)
- [Building & Testing](#building--testing)
- [Quick Start](#quick-start)
- [Integrating into Your Project](#integrating-into-your-project)
- [Usage Guide](#usage-guide)
  - [Configuring HttpClient](#configuring-httpclient)
  - [Building HttpRequest](#building-httprequest)
  - [Automatic Retries (RetryPolicy)](#automatic-retries-retrypolicy)
  - [Streaming Downloads to Disk](#streaming-downloads-to-disk)
  - [Reading HttpResponse](#reading-httpresponse)
  - [Asynchronous Requests](#asynchronous-requests)
  - [Working with HttpHeaders](#working-with-httpheaders)
  - [Thread Safety & Connection Pooling](#thread-safety--connection-pooling)
  - [Error Handling](#error-handling)
- [API Reference](#api-reference)
- [License](#license)

## Key Features

- **Java-Style Fluent Builders**: Immutable `HttpRequest` and reusable `HttpClient` constructed via `HttpRequest::builder()` and `HttpClient::builder()`, with `base_uri()`, `bearer_auth()`, `basic_auth()`, and `form_url_encoded()`.
- **Zero OS / libcurl Header Leakage**: Public headers include only C++17 standard library headers (no `<curl/curl.h>`, `<windows.h>`, or `<winsock2.h>`), avoiding macro and symbol collisions with GUI or graphics libraries such as Raylib.
- **Synchronous, Asynchronous & Streaming Downloads**: `send()`, `send_async()`, `send_to_file()`, and `send_to_file_async()` for $O(1)$-RAM file downloads.
- **Built-In Exponential-Backoff Retries**: Configurable `RetryPolicy` for transient network errors, timeouts, `429`, and `5xx` responses.
- **Thread-Safe Connection Pooling**: Reuses up to 8 `CURL*` easy handles per `HttpClient` instance (`curl_easy_reset()`), preserving TCP/TLS keep-alive across requests.
- **Network & Security Controls**: HTTP proxy support (`proxy()`), `HttpVersion` selection (`Auto`, `Http1_1`, `Http2`), `max_response_bytes()` memory cap, `RedirectPolicy::Normal` preventing HTTPS-to-HTTP downgrades, and CR/LF header-injection protection.
- **Case-Insensitive, Multi-Value Headers**: `HttpHeaders` normalizes header names and preserves multiple values per key.
- **RFC 3986 Query Encoding**: `query_param()` encodes keys and values while preserving existing query parameters and `#fragment` sections.
- **Automatic Decompression & Typed Exceptions**: Transparent `gzip`/`deflate` handling and dedicated exception types for URI, timeout, TLS, connection, and protocol errors.

## Why cpp-http-client?

| Aspect | `cpp-http-client` | `cpr` | `cpp-httplib` | Raw `libcurl` |
| :--- | :--- | :--- | :--- | :--- |
| **Header isolation (Raylib/Win32)** | **100% isolated (PIMPL)** | Leaks `<curl/curl.h>` | Leaks `<windows.h>` / `<winsock2.h>` | C header (`curl.h`) |
| **Thread-safe shared client** | **Yes (pooled `CURL*` handles)** | `Session` is not thread-safe | Per-instance blocking client | Manual per thread |
| **Async + file streaming** | `send_async()` + `send_to_file()` | `GetAsync` / callbacks | Sync only | Manual multi/callbacks |
| **Built-in `RetryPolicy`** | **Yes (exponential backoff)** | No | No | No |
| **Error handling** | **Typed exceptions** | Error struct (`status_code == 0`) | `Result` wrapper | C error codes (`CURLcode`) |
| **Protocol support** | HTTP/1.1, HTTP/2, TLS via `libcurl` | HTTP/1.1, HTTP/2, TLS via `libcurl` | HTTP/1.1 only | Full `libcurl` |

## Requirements & Installing libcurl

Requires a **C++17** compatible compiler (`g++` or `clang++`), GNU `make`, `ar`, and `libcurl` development files:

- **Windows (MSYS2 UCRT64)**:
  ```bash
  pacman -S mingw-w64-ucrt-x86_64-curl
  ```
- **Ubuntu / Debian**:
  ```bash
  sudo apt update && sudo apt install libcurl4-openssl-dev
  ```
- **Fedora / RHEL**:
  ```bash
  sudo dnf install libcurl-devel
  ```
- **Arch Linux / Manjaro**:
  ```bash
  sudo pacman -S curl
  ```
- **macOS (Homebrew)**:
  ```bash
  brew install curl
  ```

## Building & Testing

```bash
# Build the static library (build/libhttp_client.a)
make

# Build and run offline deterministic unit tests
make test

# Optionally run live HTTPS tests against httpbin.org
RUN_LIVE_HTTP_TESTS=1 make test

# Remove build artifacts
make clean
```

You can override variables such as `CXX`, `CXXFLAGS`, or `CURL_LIBS` when invoking `make`:

```bash
make CXX=clang++ CURL_LIBS="-lcurl -pthread" test
```

## Quick Start

```cpp
#include <chrono>
#include <iostream>
#include <http_client/HttpClientLib.hpp>

int main()
{
    http::HttpClient client = http::HttpClient::builder()
        .connect_timeout(std::chrono::seconds(5))
        .request_timeout(std::chrono::seconds(15))
        .follow_redirects(http::RedirectPolicy::Normal)
        .default_header("Accept", "application/json")
        .default_header("User-Agent", "my-app/1.0")
        .build();

    // GET request with encoded query parameters and custom header
    http::HttpRequest get_req = http::HttpRequest::builder()
        .uri("https://api.example.com/v1/graphs")
        .query_param("max_nodes", "20")
        .header("Authorization", "Bearer your-token")
        .get()
        .build();

    http::HttpResponse res = client.send(get_req);
    if (res.is_success())
    {
        std::cout << "Status: " << res.status_code()
                  << " (" << res.elapsed().count() << " ms)\n";

        if (auto content_type = res.headers().get("content-type"))
        {
            std::cout << "Content-Type: " << *content_type << "\n";
        }
        std::cout << res.body() << "\n";
    }

    // POST request with JSON body and per-request timeout override
    http::HttpRequest post_req = http::HttpRequest::builder()
        .uri("https://api.example.com/v1/results")
        .post(R"({"algorithm":"dijkstra","cost":9})", "application/json")
        .timeout(std::chrono::seconds(8))
        .build();

    http::HttpResponse post_res = client.send(post_req);
    std::cout << "POST Status: " << post_res.status_code() << "\n";
    return 0;
}
```

## Integrating into Your Project

### Repository Layout

```text
cpp-http-client/
├── include/http_client/   # Pure C++17 public headers (no curl/OS includes)
├── src/                   # Implementation and libcurl PIMPL wrapper
├── tests/                 # Offline unit tests + optional live HTTPS test
├── examples/              # Ready-to-compile example programs
├── docs/API.md            # Detailed API reference
├── CMakeLists.txt         # CMake / FetchContent build
└── Makefile               # Builds libhttp_client.a, tests, and examples
```

### Option 1: CMake `FetchContent`

```cmake
include(FetchContent)
FetchContent_Declare(
    cpp_http_client
    GIT_REPOSITORY https://github.com/angelvaloro09/cpp-http-client.git
    GIT_TAG        v1.0.0
)
set(CPP_HTTP_CLIENT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CPP_HTTP_CLIENT_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(cpp_http_client)

target_link_libraries(your_target PRIVATE cpp_http_client::http_client)
```

### Option 2: Static Library (`make`)

After running `make` (or `make examples` to build the examples in `examples/`), add `cpp-http-client/include` to your include path and link `libhttp_client.a` before `-lcurl`:

**Windows (MSYS2 UCRT64):**

```bash
g++ -std=c++17 main.cpp -I/path/to/cpp-http-client/include -L/path/to/cpp-http-client/build -lhttp_client -lcurl -o app.exe
```

**Linux / macOS:**

```bash
g++ -std=c++17 main.cpp -I/path/to/cpp-http-client/include -L/path/to/cpp-http-client/build -lhttp_client -lcurl -pthread -o app
```

**Sample `Makefile` snippet:**

```makefile
HTTP_CLIENT_DIR ?= ../cpp-http-client
CXXFLAGS += -std=c++17 -I$(HTTP_CLIENT_DIR)/include
LDFLAGS  += -L$(HTTP_CLIENT_DIR)/build -lhttp_client -lcurl
```

> **Note for GUI / Raylib Projects**: Because `<http_client/HttpClientLib.hpp>` never pulls in `<windows.h>`, `<winsock2.h>`, or `<curl/curl.h>`, you can safely include it in the same translation unit as `<raylib.h>` without symbol conflicts.

## Usage Guide

### Configuring HttpClient

Use `http::HttpClient::create_default()` for default settings, or `http::HttpClient::builder()` to customize timeouts, redirects, TLS verification, and default headers:

```cpp
http::HttpClient client = http::HttpClient::builder()
    .base_uri("https://api.example.com/v1")
    .proxy("http://proxy.corp.local:8080")           // Optional HTTP/HTTPS proxy
    .http_version(http::HttpVersion::Http2)          // Auto, Http1_1, or Http2
    .max_response_bytes(4 * 1024 * 1024)             // Cap in-memory/file body at 4 MiB (0 = unlimited)
    .connect_timeout(std::chrono::seconds(5))        // Default: 10s
    .request_timeout(std::chrono::seconds(20))       // Default: 30s
    .follow_redirects(http::RedirectPolicy::Normal)  // Default: Normal
    .max_redirects(5)                                // Default: 10
    .verify_ssl(true)                                // Default: true
    .ca_bundle_path("/etc/ssl/certs/ca-certificates.crt")
    .bearer_auth("your-api-token")                   // Or .basic_auth(user, pass)
    .default_header("Accept", "application/json")
    .build();
```

**Redirect policies:**
- `RedirectPolicy::Never`: Do not follow `3xx` redirects.
- `RedirectPolicy::Normal` *(default)*: Follow redirects up to `max_redirects`. If the initial URI uses `https://`, redirects are restricted to `https://` to prevent protocol downgrades.
- `RedirectPolicy::Always`: Follow redirects across protocols up to `max_redirects`.

### Building HttpRequest

`HttpRequest` instances are immutable once built via `HttpRequest::builder()`:

- **URI & query parameters**:
  - Absolute URIs (`https://example.com/search?page=1#results`) or relative paths (`/graphs`, resolved against `HttpClient::Builder::base_uri()`).
  - `.query_param("q", "graph A&B")` appends `&q=graph%20A%26B` before `#results`.
  - `build()` validates absolute URIs (`http://` or `https://` with non-empty host) or relative paths starting with `'/'`, and rejects whitespace or control characters (otherwise throws `InvalidUriException`).
- **HTTP methods & payloads**:
  - `.get()`, `.head()`, `.del()` (clears any previously set body).
  - `.post(body, content_type)`, `.put(body, content_type)`, `.patch(body, content_type)` (defaults `content_type` to `"application/octet-stream"` and sets the `Content-Type` header when non-empty).
  - `.form_url_encoded({{"user", "alice"}, {"role", "admin"}})` encodes fields per RFC 3986 and configures a `POST` with `Content-Type: application/x-www-form-urlencoded`.
  - `.method(HttpMethod::Options, body)` for explicit method selection.
- **Per-request auth, headers & timeout**:
  - `.bearer_auth(token)` and `.basic_auth(username, password)` set the `Authorization` header (overriding any client default).
  - `.header(name, value)` replaces any previous values for `name`.
  - `.add_header(name, value)` appends an additional value for `name`.
  - `.timeout(duration)` overrides the client's `request_timeout` for this request only.

### Automatic Retries (`RetryPolicy`)

Configure transient-failure retries with exponential backoff on `HttpClient::Builder`:

```cpp
http::RetryPolicy retry;
retry.max_retries = 3;
retry.initial_delay = std::chrono::milliseconds(200);
retry.backoff_multiplier = 2.0;
retry.max_delay = std::chrono::seconds(5);
retry.idempotent_methods_only = true; // Retries GET/HEAD/PUT/DELETE/OPTIONS only

http::HttpClient resilient = http::HttpClient::builder()
    .base_uri("https://api.example.com")
    .retry_policy(retry)
    .build();
```

By default `max_retries` is `0` (disabled). When enabled, retries trigger on connection errors, timeouts, `429`, and `500`/`502`/`503`/`504` responses (configurable via `RetryPolicy` flags).

### Streaming Downloads to Disk

Use `send_to_file()` or `send_to_file_async()` to stream large payloads directly to disk in $O(1)$ memory without buffering the body in `HttpResponse::body()`:

```cpp
http::HttpResponse dl = client.send_to_file(
    http::HttpRequest::builder().uri("/datasets/graph.json").get().build(),
    "graph.json");

std::cout << "Saved with status " << dl.status_code() << "\n";
```

### Reading HttpResponse

```cpp
http::HttpResponse res = client.send(req);

int code = res.status_code();          // e.g., 200, 404, 500
bool ok  = res.is_success();           // true for 200..299
const std::string& body = res.body();  // Response payload
const std::string& url  = res.final_uri(); // Effective URL after redirects
auto ms = res.elapsed();               // Wall-clock transfer time
```

When redirects are followed, `res.headers()` contains only the headers from the **final** HTTP response (intermediate redirect-hop headers are cleared automatically).

### Asynchronous Requests

`send_async()` executes the request on an asynchronous task and returns `std::future<HttpResponse>`. The internal `HttpClient` state is reference-counted, so `client` does not need to outlive the returned future:

```cpp
std::future<http::HttpResponse> pending = client.send_async(req);

// Non-blocking check inside a UI or render loop:
if (pending.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready)
{
    http::HttpResponse res = pending.get(); // Re-throws any HttpException
    // Process res.body()
}
```

### Working with HttpHeaders

`HttpHeaders` treats header names case-insensitively (normalized to ASCII lowercase) and rejects CR (`\r`) and LF (`\n`) characters by throwing `HttpProtocolException`:

```cpp
http::HttpHeaders h;
h.set("Accept", "application/json");
h.add("X-Tag", "alpha");
h.add("x-tag", "beta");

auto first = h.get("ACCEPT");        // std::optional<std::string>{"application/json"}
auto all   = h.get_all("X-Tag");     // {"alpha", "beta"}
```

When sending a request, headers defined on `HttpRequest` override matching `default_header` entries configured on `HttpClient`.

### Thread Safety & Connection Pooling

- `libcurl` global initialization and cleanup are managed automatically once per process via a thread-safe RAII guard.
- A single `HttpClient` instance can be shared across threads concurrently; its internal handle pool (capacity: 8 handles) is synchronized with a mutex, and each borrowed handle is cleaned with `curl_easy_reset()` on return while preserving persistent connections.

### Error Handling

All exceptions inherit from `http::HttpException` (`std::runtime_error`):

| Exception | Typical Causes |
| :--- | :--- |
| `InvalidUriException` | Empty URI, non-HTTP(S) scheme, missing host, spaces/control chars, or malformed URL. |
| `HttpTimeoutException` | Connect timeout or total request timeout exceeded (`CURLE_OPERATION_TIMEDOUT`). |
| `HttpTlsException` | Certificate verification failure, invalid CA bundle, or TLS handshake error. |
| `HttpConnectionException` | DNS resolution failure, connection refused, or socket send/receive failure. |
| `HttpProtocolException` | Too many redirects, invalid header name, CR/LF in header, or malformed server reply. |
| `HttpException` | Base class for all library errors and uncategorized transfer failures. |

```cpp
try
{
    http::HttpResponse res = client.send(req);
    (void)res;
}
catch (const http::HttpTimeoutException& e)
{
    std::cerr << "Timed out: " << e.what() << "\n";
}
catch (const http::HttpTlsException& e)
{
    std::cerr << "TLS error: " << e.what() << "\n";
}
catch (const http::HttpConnectionException& e)
{
    std::cerr << "Connection error: " << e.what() << "\n";
}
catch (const http::HttpException& e)
{
    std::cerr << "HTTP error: " << e.what() << "\n";
}
```

## API Reference

For the complete list of classes, builders, enums, methods, and exception mappings, see [docs/API.md](docs/API.md).

## License

Licensed under the [MIT License](LICENSE).
