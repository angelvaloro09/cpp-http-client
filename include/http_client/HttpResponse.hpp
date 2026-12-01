#pragma once

#include <chrono>
#include <string>
#include "HttpHeaders.hpp"

namespace http
{

class HttpResponse
{
private:
    int code = 0;
    HttpHeaders response_headers;
    std::string response_body;
    std::string effective_uri;
    std::chrono::milliseconds elapsed_time{0};

public:
    HttpResponse(
        int status_code,
        HttpHeaders headers,
        std::string body,
        std::string final_uri,
        std::chrono::milliseconds elapsed);

    int status_code() const noexcept;
    bool is_success() const noexcept;
    const HttpHeaders& headers() const noexcept;
    const std::string& body() const noexcept;
    const std::string& final_uri() const noexcept;
    std::chrono::milliseconds elapsed() const noexcept;
};

} // namespace http
