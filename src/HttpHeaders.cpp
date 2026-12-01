#include "http_client/HttpHeaders.hpp"
#include "http_client/HttpExceptions.hpp"

#include <utility>

namespace http
{

std::string HttpHeaders::normalize_key(std::string_view name)
{
    if (name.empty())
    {
        throw HttpProtocolException("Header name cannot be empty.");
    }

    std::string normalized;
    normalized.reserve(name.size());
    for (unsigned char ch : name)
    {
        if (ch == '\r' || ch == '\n' || ch == ':' || ch <= 0x20u || ch == 0x7Fu)
        {
            throw HttpProtocolException("Invalid character in HTTP header name.");
        }
        if (ch >= 'A' && ch <= 'Z')
        {
            normalized.push_back(static_cast<char>(ch + ('a' - 'A')));
        }
        else
        {
            normalized.push_back(static_cast<char>(ch));
        }
    }
    return normalized;
}

void HttpHeaders::validate_token(std::string_view value, const char* context)
{
    for (char ch : value)
    {
        if (ch == '\r' || ch == '\n')
        {
            throw HttpProtocolException(std::string("CR/LF not allowed in ") + context + ".");
        }
    }
}

void HttpHeaders::set(std::string name, std::string value)
{
    std::string key = normalize_key(name);
    validate_token(value, "HTTP header value");
    entries_map[std::move(key)] = {std::move(value)};
}

void HttpHeaders::add(std::string name, std::string value)
{
    std::string key = normalize_key(name);
    validate_token(value, "HTTP header value");
    entries_map[std::move(key)].push_back(std::move(value));
}

bool HttpHeaders::remove(std::string_view name)
{
    const std::string key = normalize_key(name);
    return entries_map.erase(key) > 0;
}

void HttpHeaders::clear() noexcept
{
    entries_map.clear();
}

bool HttpHeaders::contains(std::string_view name) const
{
    const std::string key = normalize_key(name);
    return entries_map.find(key) != entries_map.end();
}

std::optional<std::string> HttpHeaders::get(std::string_view name) const
{
    const std::string key = normalize_key(name);
    const auto it = entries_map.find(key);
    if (it == entries_map.end() || it->second.empty())
    {
        return std::nullopt;
    }
    return it->second.front();
}

std::vector<std::string> HttpHeaders::get_all(std::string_view name) const
{
    const std::string key = normalize_key(name);
    const auto it = entries_map.find(key);
    if (it == entries_map.end())
    {
        return {};
    }
    return it->second;
}

const std::map<std::string, std::vector<std::string>>& HttpHeaders::entries() const noexcept
{
    return entries_map;
}

bool HttpHeaders::empty() const noexcept
{
    return entries_map.empty();
}

std::size_t HttpHeaders::size() const noexcept
{
    return entries_map.size();
}

} // namespace http
