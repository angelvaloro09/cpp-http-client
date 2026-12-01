#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace http
{

class HttpHeaders
{
private:
    std::map<std::string, std::vector<std::string>> entries_map;

    static std::string normalize_key(std::string_view name);
    static void validate_token(std::string_view value, const char* context);

public:
    HttpHeaders() = default;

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
};

} // namespace http
