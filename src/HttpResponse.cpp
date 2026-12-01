#include "http_client/HttpResponse.hpp"

#include <utility>

namespace http
{

HttpResponse::HttpResponse(
    int status_code,
    HttpHeaders headers,
    std::string body,
    std::string final_uri,
    std::chrono::milliseconds elapsed)
    : code(status_code),
      response_headers(std::move(headers)),
      response_body(std::move(body)),
      effective_uri(std::move(final_uri)),
      elapsed_time(elapsed)
{
}

int HttpResponse::status_code() const noexcept
{
    return code;
}

bool HttpResponse::is_success() const noexcept
{
    return code >= 200 && code <= 299;
}

const HttpHeaders& HttpResponse::headers() const noexcept
{
    return response_headers;
}

const std::string& HttpResponse::body() const noexcept
{
    return response_body;
}

const std::string& HttpResponse::final_uri() const noexcept
{
    return effective_uri;
}

std::chrono::milliseconds HttpResponse::elapsed() const noexcept
{
    return elapsed_time;
}

} // namespace http
