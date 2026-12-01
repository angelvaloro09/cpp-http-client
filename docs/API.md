# cpp-http-client API Reference

All symbols live in `namespace http`.

## Headers

| Header | Contents |
| :--- | :--- |
| `<http_client/HttpClientLib.hpp>` | Umbrella header including all public headers below. |
| `<http_client/HttpClient.hpp>` | `RedirectPolicy`, `HttpClient`, and `HttpClient::Builder`. |
| `<http_client/HttpRequest.hpp>` | `HttpRequest` and `HttpRequest::Builder`. |
| `<http_client/HttpResponse.hpp>` | `HttpResponse`. |
| `<http_client/HttpHeaders.hpp>` | `HttpHeaders`. |
| `<http_client/HttpMethod.hpp>` | `HttpMethod` and `to_string(HttpMethod)`. |
| `<http_client/HttpExceptions.hpp>` | Exception hierarchy rooted at `HttpException`. |

None of these headers include `<curl/curl.h>`, `<windows.h>`, or `<winsock2.h>`.

---

## Enums

### `enum class HttpMethod`

```cpp
enum class HttpMethod
{
    Get,
    Post,
    Put,
    Patch,
    Delete,
    Head,
    Options
};

const char* to_string(HttpMethod method) noexcept;
```

`to_string()` returns `"GET"`, `"POST"`, `"PUT"`, `"PATCH"`, `"DELETE"`, `"HEAD"`, or `"OPTIONS"`.

### `enum class RedirectPolicy`

```cpp
enum class RedirectPolicy
{
    Never,
    Normal,
    Always
};
```

- `Never`: Disables following HTTP `3xx` redirects.
- `Normal`: Follows redirects up to `max_redirects`; if the initial request URI starts with `https://`, redirects are restricted to `https` only.
- `Always`: Follows redirects across protocols up to `max_redirects`.

---

## `class HttpHeaders`

Case-insensitive multi-value header container backed by `std::map<std::string, std::vector<std::string>>`. Keys are normalized to ASCII lowercase.

```cpp
void set(std::string name, std::string value);
void add(std::string name, std::string value);
bool remove(std::string_view name);
void clear() noexcept;

bool contains(std::string_view name) const;
std::optional<std::string> get(std::string_view name) const;
std::vector<std::string> get_all(std::string_view name) const;

const std::map<std::string, std::vector<std::string>>& entries() const noexcept;
bool empty() const noexcept;
std::size_t size() const noexcept;
```

- **Validation**: Empty header names, characters `<= 0x20`, `0x7F`, `:`, `\r`, or `\n` in header names, and `\r` or `\n` in header values throw `HttpProtocolException`.
- `set()` replaces all existing values for `name` with `{value}`.
- `add()` appends `value` to the list of values for `name`.
- `get()` returns the first value for `name`, or `std::nullopt` if absent.

---

## `class HttpRequest`

Immutable request object created via `HttpRequest::builder()`.

### `HttpRequest::Builder`

```cpp
Builder& uri(std::string uri);
Builder& query_param(std::string key, std::string value);

Builder& method(HttpMethod method, std::string body = "");
Builder& get();
Builder& head();
Builder& del();
Builder& post(std::string body, std::string content_type = "application/octet-stream");
Builder& put(std::string body, std::string content_type = "application/octet-stream");
Builder& patch(std::string body, std::string content_type = "application/octet-stream");
Builder& form_url_encoded(
    const std::vector<std::pair<std::string, std::string>>& fields);

Builder& header(std::string name, std::string value);
Builder& add_header(std::string name, std::string value);
Builder& bearer_auth(std::string_view token);
Builder& basic_auth(std::string_view username, std::string_view password);
Builder& timeout(std::chrono::milliseconds duration);

HttpRequest build() const;
```

- `uri()` accepts absolute `http://`/`https://` URIs or relative paths starting with `'/'` (resolved against `HttpClient::Builder::base_uri()`).
- `query_param()` encodes keys and values using RFC 3986 percent-encoding (keeping `A-Z`, `a-z`, `0-9`, `-`, `_`, `.`, `~` unescaped) and inserts parameters before any `#fragment`.
- `post()`, `put()`, and `patch()` set `Content-Type` when `content_type` is non-empty.
- `form_url_encoded()` encodes fields using RFC 3986 and configures a `POST` with `Content-Type: application/x-www-form-urlencoded`.
- `bearer_auth()` throws `HttpProtocolException` if `token` is empty; `basic_auth()` throws `HttpProtocolException` if `username` contains `':'`.
- `timeout()` throws `HttpProtocolException` if `duration.count() <= 0`.
- `build()` throws `InvalidUriException` if the URI is empty, lacks an `http://` or `https://` scheme (when not relative), lacks a non-empty host, has a malformed `[ipv6]` host, or contains whitespace/control characters (`<= 0x20` or `0x7F`).

### `HttpRequest` Accessors

```cpp
static Builder builder();

const std::string& uri() const noexcept;
HttpMethod method() const noexcept;
const HttpHeaders& headers() const noexcept;
const std::string& body() const noexcept;
const std::optional<std::chrono::milliseconds>& timeout() const noexcept;
```

---

## `class HttpResponse`

```cpp
HttpResponse(
    int status_code,
    HttpHeaders headers,
    std::string body,
    std::string final_uri,
    std::chrono::milliseconds elapsed);

int status_code() const noexcept;
bool is_success() const noexcept;  // status_code >= 200 && status_code <= 299
const HttpHeaders& headers() const noexcept;
const std::string& body() const noexcept;
const std::string& final_uri() const noexcept;
std::chrono::milliseconds elapsed() const noexcept;
```

- `headers()` contains the headers of the final response after any followed redirects.
- `final_uri()` reflects `CURLINFO_EFFECTIVE_URL` (or falls back to the request URI if unavailable).

---

### `enum class HttpVersion` & `struct RetryPolicy`

```cpp
enum class HttpVersion
{
    Auto,
    Http1_1,
    Http2
};

struct RetryPolicy
{
    std::size_t max_retries = 0;
    std::chrono::milliseconds initial_delay{200};
    double backoff_multiplier = 2.0;
    std::chrono::milliseconds max_delay{5000};
    bool retry_on_connection_error = true;
    bool retry_on_timeout = true;
    bool retry_on_server_error = true;      // 500, 502, 503, 504
    bool retry_on_too_many_requests = true; // 429
    bool idempotent_methods_only = true;    // Get, Head, Put, Delete, Options
};
```

## `class HttpClient`

Thread-safe, reusable HTTP/HTTPS client backed by a `std::shared_ptr<Impl>` handle pool.

### `HttpClient::Builder`

| Method | Default | Notes |
| :--- | :--- | :--- |
| `Builder& base_uri(std::string uri)` | `""` | Must be valid `http://` or `https://` if non-empty; trailing `/` stripped. |
| `Builder& proxy(std::string proxy_url)` | `""` | Passed to `CURLOPT_PROXY` when non-empty. |
| `Builder& connect_timeout(std::chrono::milliseconds duration)` | `10000ms` | Throws `HttpProtocolException` if `<= 0`. |
| `Builder& request_timeout(std::chrono::milliseconds duration)` | `30000ms` | Throws `HttpProtocolException` if `<= 0`. |
| `Builder& follow_redirects(RedirectPolicy policy)` | `RedirectPolicy::Normal` | |
| `Builder& max_redirects(long limit)` | `10` | Throws `HttpProtocolException` if `< 0`. |
| `Builder& http_version(HttpVersion version)` | `HttpVersion::Auto` | `Auto`, `Http1_1`, or `Http2` (`CURL_HTTP_VERSION_2TLS`). |
| `Builder& max_response_bytes(std::size_t max_bytes)` | `0` (unlimited) | Aborts with `HttpProtocolException` if exceeded. |
| `Builder& retry_policy(RetryPolicy policy)` | `max_retries = 0` | Throws `HttpProtocolException` on negative delays or multiplier `< 1.0`. |
| `Builder& verify_ssl(bool enabled)` | `true` | Controls both peer and host verification. |
| `Builder& ca_bundle_path(std::string path)` | `""` (system default) | Custom CA bundle file path (`CURLOPT_CAINFO`). |
| `Builder& default_header(std::string name, std::string value)` | none | Applied to all requests unless overridden by `HttpRequest`. |
| `Builder& bearer_auth(std::string_view token)` | none | Sets default `Authorization: Bearer ...` header. |
| `Builder& basic_auth(std::string_view user, std::string_view pass)` | none | Sets default `Authorization: Basic ...` header. |
| `HttpClient build() const` | — | Initializes global `libcurl` state on first use. |

### `HttpClient` Methods

```cpp
static Builder builder();
static HttpClient create_default();

HttpResponse send(const HttpRequest& request) const;
std::future<HttpResponse> send_async(HttpRequest request) const;

HttpResponse send_to_file(
    const HttpRequest& request,
    const std::string& file_path) const;
std::future<HttpResponse> send_to_file_async(
    HttpRequest request,
    std::string file_path) const;
```

- `send()` executes synchronously using a pooled `CURL*` handle (pool limit: 8 handles per `HttpClient::Impl`), applying configured retries and automatically resetting the handle after each call. Non-`2xx` HTTP status codes return an `HttpResponse` rather than throwing (unless retried per `RetryPolicy`, returning the final response once retries are exhausted).
- `send_async()` runs `send()` via `std::async(std::launch::async, ...)` holding a reference-counted copy of `Impl`, so the future remains valid even if the originating `HttpClient` object is destroyed.
- `send_to_file()` and `send_to_file_async()` stream the response payload directly to `file_path` in binary mode ($O(1)$ memory, leaving `HttpResponse::body()` empty), throwing `HttpException` on file I/O errors.

---

## Exceptions

All exceptions inherit from `HttpException : public std::runtime_error`:

| Class | `CURLcode` / Validation Mapping |
| :--- | :--- |
| `HttpException` | Base class; global init / handle allocation failure, or fallback `CURLcode`. |
| `InvalidUriException` | Builder URI validation failure, `CURLE_URL_MALFORMAT`, `CURLE_UNSUPPORTED_PROTOCOL`. |
| `HttpTimeoutException` | `CURLE_OPERATION_TIMEDOUT`. |
| `HttpTlsException` | `CURLE_SSL_CONNECT_ERROR`, `CURLE_PEER_FAILED_VERIFICATION`, `CURLE_SSL_CERTPROBLEM`, `CURLE_SSL_CIPHER`, `CURLE_SSL_CACERT_BADFILE`, `CURLE_USE_SSL_FAILED`. |
| `HttpConnectionException` | `CURLE_COULDNT_RESOLVE_PROXY`, `CURLE_COULDNT_RESOLVE_HOST`, `CURLE_COULDNT_CONNECT`, `CURLE_SEND_ERROR`, `CURLE_RECV_ERROR`, `CURLE_GOT_NOTHING`. |
| `HttpProtocolException` | Invalid header/timeout/redirect config, `CURLE_TOO_MANY_REDIRECTS`, `CURLE_HTTP_RETURNED_ERROR`, `CURLE_WEIRD_SERVER_REPLY`. |
