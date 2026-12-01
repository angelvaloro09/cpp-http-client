#pragma once

#include <chrono>
#include <cstddef>
#include <future>
#include <memory>
#include <string>
#include <string_view>
#include "HttpHeaders.hpp"
#include "HttpRequest.hpp"
#include "HttpResponse.hpp"

namespace http
{

enum class RedirectPolicy
{
    Never,
    Normal,
    Always
};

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
    bool retry_on_server_error = true;
    bool retry_on_too_many_requests = true;
    bool idempotent_methods_only = true;
};

class HttpClient
{
private:
    struct Impl;
    std::shared_ptr<Impl> impl;

    explicit HttpClient(std::shared_ptr<Impl> impl_ptr) noexcept;

public:
    class Builder
    {
    private:
        std::string base_uri_str;
        std::string proxy_str;
        std::chrono::milliseconds connect_timeout_ms{10000};
        std::chrono::milliseconds request_timeout_ms{30000};
        RedirectPolicy redirect_policy = RedirectPolicy::Normal;
        long redirect_limit = 10;
        HttpVersion version = HttpVersion::Auto;
        std::size_t response_byte_limit = 0;
        RetryPolicy retry;
        bool ssl_verify = true;
        std::string ca_bundle;
        HttpHeaders headers;

    public:
        Builder& base_uri(std::string uri);
        Builder& proxy(std::string proxy_url);
        Builder& connect_timeout(std::chrono::milliseconds duration);
        Builder& request_timeout(std::chrono::milliseconds duration);
        Builder& follow_redirects(RedirectPolicy policy);
        Builder& max_redirects(long limit);
        Builder& http_version(HttpVersion version);
        Builder& max_response_bytes(std::size_t max_bytes);
        Builder& retry_policy(RetryPolicy policy);
        Builder& verify_ssl(bool enabled);
        Builder& ca_bundle_path(std::string path);
        Builder& default_header(std::string name, std::string value);
        Builder& bearer_auth(std::string_view token);
        Builder& basic_auth(std::string_view username, std::string_view password);

        HttpClient build() const;
    };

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
};

} // namespace http
