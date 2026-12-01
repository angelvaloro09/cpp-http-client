#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "HttpHeaders.hpp"
#include "HttpMethod.hpp"

namespace http
{

class HttpRequest
{
private:
    std::string request_uri;
    HttpMethod request_method;
    HttpHeaders request_headers;
    std::string request_body;
    std::optional<std::chrono::milliseconds> request_timeout;

    HttpRequest(
        std::string uri,
        HttpMethod method,
        HttpHeaders headers,
        std::string body,
        std::optional<std::chrono::milliseconds> timeout);

public:
    class Builder
    {
    private:
        std::string target_uri;
        std::vector<std::pair<std::string, std::string>> query_params;
        HttpMethod target_method = HttpMethod::Get;
        HttpHeaders target_headers;
        std::string target_body;
        std::optional<std::chrono::milliseconds> target_timeout;

    public:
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
    };

    static Builder builder();

    const std::string& uri() const noexcept;
    HttpMethod method() const noexcept;
    const HttpHeaders& headers() const noexcept;
    const std::string& body() const noexcept;
    const std::optional<std::chrono::milliseconds>& timeout() const noexcept;
};

} // namespace http
