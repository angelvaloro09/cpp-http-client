#include "http_client/HttpRequest.hpp"
#include "http_client/HttpExceptions.hpp"
#include "HttpInternal.hpp"

#include <string_view>
#include <utility>

namespace http
{
namespace
{

bool is_unreserved(unsigned char ch) noexcept
{
    return (ch >= 'A' && ch <= 'Z') ||
           (ch >= 'a' && ch <= 'z') ||
           (ch >= '0' && ch <= '9') ||
           ch == '-' || ch == '_' || ch == '.' || ch == '~';
}

std::string url_encode(std::string_view input)
{
    static constexpr char hex_digits[] = "0123456789ABCDEF";
    std::string encoded;
    encoded.reserve(input.size());

    for (unsigned char ch : input)
    {
        if (is_unreserved(ch))
        {
            encoded.push_back(static_cast<char>(ch));
        }
        else
        {
            encoded.push_back('%');
            encoded.push_back(hex_digits[(ch >> 4) & 0x0Fu]);
            encoded.push_back(hex_digits[ch & 0x0Fu]);
        }
    }
    return encoded;
}

std::string append_query_params(
    const std::string& raw_uri,
    const std::vector<std::pair<std::string, std::string>>& params)
{
    if (params.empty())
    {
        return raw_uri;
    }

    const std::size_t hash_pos = raw_uri.find('#');
    std::string base = (hash_pos == std::string::npos) ? raw_uri : raw_uri.substr(0, hash_pos);
    const std::string fragment = (hash_pos == std::string::npos) ? "" : raw_uri.substr(hash_pos);

    const std::size_t query_pos = base.find('?');
    if (query_pos == std::string::npos)
    {
        base.push_back('?');
    }
    else if (base.back() != '?' && base.back() != '&')
    {
        base.push_back('&');
    }

    for (std::size_t i = 0; i < params.size(); ++i)
    {
        if (i > 0)
        {
            base.push_back('&');
        }
        base.append(url_encode(params[i].first));
        base.push_back('=');
        base.append(url_encode(params[i].second));
    }

    base.append(fragment);
    return base;
}

void validate_request_uri(std::string_view uri)
{
    if (uri.empty())
    {
        throw InvalidUriException("URI cannot be empty.");
    }

    for (unsigned char ch : uri)
    {
        if (ch <= 0x20u || ch == 0x7Fu)
        {
            throw InvalidUriException("URI contains whitespace or control characters.");
        }
    }

    if (uri.front() == '/')
    {
        return;
    }

    detail::validate_absolute_http_uri(uri);
}

} // namespace

HttpRequest::HttpRequest(
    std::string uri,
    HttpMethod method,
    HttpHeaders headers,
    std::string body,
    std::optional<std::chrono::milliseconds> timeout)
    : request_uri(std::move(uri)),
      request_method(method),
      request_headers(std::move(headers)),
      request_body(std::move(body)),
      request_timeout(timeout)
{
}

HttpRequest::Builder HttpRequest::builder()
{
    return Builder{};
}

HttpRequest::Builder& HttpRequest::Builder::uri(std::string uri)
{
    target_uri = std::move(uri);
    return *this;
}

HttpRequest::Builder& HttpRequest::Builder::query_param(std::string key, std::string value)
{
    query_params.emplace_back(std::move(key), std::move(value));
    return *this;
}

HttpRequest::Builder& HttpRequest::Builder::method(HttpMethod method, std::string body)
{
    target_method = method;
    target_body = std::move(body);
    return *this;
}

HttpRequest::Builder& HttpRequest::Builder::get()
{
    target_method = HttpMethod::Get;
    target_body.clear();
    return *this;
}

HttpRequest::Builder& HttpRequest::Builder::head()
{
    target_method = HttpMethod::Head;
    target_body.clear();
    return *this;
}

HttpRequest::Builder& HttpRequest::Builder::del()
{
    target_method = HttpMethod::Delete;
    target_body.clear();
    return *this;
}

HttpRequest::Builder& HttpRequest::Builder::post(std::string body, std::string content_type)
{
    target_method = HttpMethod::Post;
    target_body = std::move(body);
    if (!content_type.empty())
    {
        target_headers.set("Content-Type", std::move(content_type));
    }
    return *this;
}

HttpRequest::Builder& HttpRequest::Builder::put(std::string body, std::string content_type)
{
    target_method = HttpMethod::Put;
    target_body = std::move(body);
    if (!content_type.empty())
    {
        target_headers.set("Content-Type", std::move(content_type));
    }
    return *this;
}

HttpRequest::Builder& HttpRequest::Builder::patch(std::string body, std::string content_type)
{
    target_method = HttpMethod::Patch;
    target_body = std::move(body);
    if (!content_type.empty())
    {
        target_headers.set("Content-Type", std::move(content_type));
    }
    return *this;
}

HttpRequest::Builder& HttpRequest::Builder::form_url_encoded(
    const std::vector<std::pair<std::string, std::string>>& fields)
{
    std::string encoded;
    for (std::size_t i = 0; i < fields.size(); ++i)
    {
        if (i > 0)
        {
            encoded.push_back('&');
        }
        encoded.append(url_encode(fields[i].first));
        encoded.push_back('=');
        encoded.append(url_encode(fields[i].second));
    }
    return post(std::move(encoded), "application/x-www-form-urlencoded");
}

HttpRequest::Builder& HttpRequest::Builder::header(std::string name, std::string value)
{
    target_headers.set(std::move(name), std::move(value));
    return *this;
}

HttpRequest::Builder& HttpRequest::Builder::add_header(std::string name, std::string value)
{
    target_headers.add(std::move(name), std::move(value));
    return *this;
}

HttpRequest::Builder& HttpRequest::Builder::bearer_auth(std::string_view token)
{
    target_headers.set("Authorization", detail::make_bearer_auth_header(token));
    return *this;
}

HttpRequest::Builder& HttpRequest::Builder::basic_auth(
    std::string_view username,
    std::string_view password)
{
    target_headers.set("Authorization", detail::make_basic_auth_header(username, password));
    return *this;
}

HttpRequest::Builder& HttpRequest::Builder::timeout(std::chrono::milliseconds duration)
{
    if (duration.count() <= 0)
    {
        throw HttpProtocolException("Request timeout must be positive.");
    }
    target_timeout = duration;
    return *this;
}

HttpRequest HttpRequest::Builder::build() const
{
    validate_request_uri(target_uri);
    std::string final_uri = append_query_params(target_uri, query_params);
    return HttpRequest(
        std::move(final_uri),
        target_method,
        target_headers,
        target_body,
        target_timeout);
}

const std::string& HttpRequest::uri() const noexcept
{
    return request_uri;
}

HttpMethod HttpRequest::method() const noexcept
{
    return request_method;
}

const HttpHeaders& HttpRequest::headers() const noexcept
{
    return request_headers;
}

const std::string& HttpRequest::body() const noexcept
{
    return request_body;
}

const std::optional<std::chrono::milliseconds>& HttpRequest::timeout() const noexcept
{
    return request_timeout;
}

} // namespace http
