#pragma once

#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include "http_client/HttpExceptions.hpp"

namespace http
{
namespace detail
{

inline bool equals_ignore_case(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb))
        {
            return false;
        }
    }
    return true;
}

inline void validate_absolute_http_uri(std::string_view uri)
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

    std::size_t scheme_len = 0;
    if (uri.size() >= 7 && equals_ignore_case(uri.substr(0, 7), "http://"))
    {
        scheme_len = 7;
    }
    else if (uri.size() >= 8 && equals_ignore_case(uri.substr(0, 8), "https://"))
    {
        scheme_len = 8;
    }
    else
    {
        throw InvalidUriException("URI must use 'http://' or 'https://' scheme.");
    }

    const std::size_t authority_end = uri.find_first_of("/?#", scheme_len);
    const std::string_view authority = (authority_end == std::string_view::npos)
        ? uri.substr(scheme_len)
        : uri.substr(scheme_len, authority_end - scheme_len);

    if (authority.empty())
    {
        throw InvalidUriException("URI must include a non-empty host.");
    }

    const std::size_t at_pos = authority.rfind('@');
    const std::string_view host_port = (at_pos == std::string_view::npos)
        ? authority
        : authority.substr(at_pos + 1);

    if (host_port.empty())
    {
        throw InvalidUriException("URI host cannot be empty.");
    }

    if (host_port.front() == '[')
    {
        const std::size_t close_bracket = host_port.find(']');
        if (close_bracket == std::string_view::npos || close_bracket <= 1)
        {
            throw InvalidUriException("Malformed IPv6 host in URI.");
        }
    }
    else
    {
        const std::size_t colon_pos = host_port.find(':');
        const std::string_view host = (colon_pos == std::string_view::npos)
            ? host_port
            : host_port.substr(0, colon_pos);
        if (host.empty())
        {
            throw InvalidUriException("URI host cannot be empty.");
        }
    }
}

inline std::string encode_base64(std::string_view input)
{
    static constexpr char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

    std::string out;
    out.reserve(((input.size() + 2) / 3) * 4);

    std::size_t i = 0;
    while (i + 3 <= input.size())
    {
        const std::uint32_t b0 = static_cast<unsigned char>(input[i]);
        const std::uint32_t b1 = static_cast<unsigned char>(input[i + 1]);
        const std::uint32_t b2 = static_cast<unsigned char>(input[i + 2]);
        const std::uint32_t triple = (b0 << 16) | (b1 << 8) | b2;

        out.push_back(alphabet[(triple >> 18) & 0x3Fu]);
        out.push_back(alphabet[(triple >> 12) & 0x3Fu]);
        out.push_back(alphabet[(triple >> 6) & 0x3Fu]);
        out.push_back(alphabet[triple & 0x3Fu]);
        i += 3;
    }

    const std::size_t remaining = input.size() - i;
    if (remaining == 1)
    {
        const std::uint32_t b0 = static_cast<unsigned char>(input[i]);
        out.push_back(alphabet[(b0 >> 2) & 0x3Fu]);
        out.push_back(alphabet[(b0 & 0x03u) << 4]);
        out.push_back('=');
        out.push_back('=');
    }
    else if (remaining == 2)
    {
        const std::uint32_t b0 = static_cast<unsigned char>(input[i]);
        const std::uint32_t b1 = static_cast<unsigned char>(input[i + 1]);
        const std::uint32_t pair = (b0 << 8) | b1;
        out.push_back(alphabet[(pair >> 10) & 0x3Fu]);
        out.push_back(alphabet[(pair >> 4) & 0x3Fu]);
        out.push_back(alphabet[(pair & 0x0Fu) << 2]);
        out.push_back('=');
    }

    return out;
}

inline std::string make_bearer_auth_header(std::string_view token)
{
    if (token.empty())
    {
        throw HttpProtocolException("Bearer token cannot be empty.");
    }
    std::string header_value = "Bearer ";
    header_value.append(token);
    return header_value;
}

inline std::string make_basic_auth_header(std::string_view username, std::string_view password)
{
    if (username.find(':') != std::string_view::npos)
    {
        throw HttpProtocolException("Basic auth username cannot contain ':'.");
    }
    std::string credentials;
    credentials.reserve(username.size() + 1 + password.size());
    credentials.append(username);
    credentials.push_back(':');
    credentials.append(password);

    return "Basic " + encode_base64(credentials);
}

} // namespace detail
} // namespace http
