#pragma once

namespace http
{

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

inline const char* to_string(HttpMethod method) noexcept
{
    switch (method)
    {
        case HttpMethod::Get:
            return "GET";
        case HttpMethod::Post:
            return "POST";
        case HttpMethod::Put:
            return "PUT";
        case HttpMethod::Patch:
            return "PATCH";
        case HttpMethod::Delete:
            return "DELETE";
        case HttpMethod::Head:
            return "HEAD";
        case HttpMethod::Options:
            return "OPTIONS";
    }
    return "GET";
}

} // namespace http
