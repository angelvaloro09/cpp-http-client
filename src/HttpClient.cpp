#include "http_client/HttpClient.hpp"
#include "http_client/HttpExceptions.hpp"
#include "HttpInternal.hpp"

#include <curl/curl.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <mutex>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace http
{
namespace
{

class CurlGlobalGuard
{
public:
    CurlGlobalGuard()
    {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
        {
            throw HttpException("Failed to initialize libcurl globally.");
        }
    }

    ~CurlGlobalGuard()
    {
        curl_global_cleanup();
    }
};

void ensure_curl_initialized()
{
    static CurlGlobalGuard guard;
}

struct CurlSlistGuard
{
    curl_slist* list = nullptr;

    ~CurlSlistGuard()
    {
        if (list != nullptr)
        {
            curl_slist_free_all(list);
        }
    }

    void append(const std::string& line)
    {
        curl_slist* updated = curl_slist_append(list, line.c_str());
        if (updated == nullptr)
        {
            throw HttpException("Failed to allocate curl_slist entry.");
        }
        list = updated;
    }
};

struct HeaderContext
{
    HttpHeaders* headers = nullptr;
};

struct BodyWriteContext
{
    std::string* string_body = nullptr;
    std::ofstream* file_stream = nullptr;
    std::size_t max_bytes = 0;
    std::size_t bytes_written = 0;
    bool limit_exceeded = false;
    bool io_error = false;
};

std::string_view trim_ascii(std::string_view sv) noexcept
{
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t'))
    {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
    {
        sv.remove_suffix(1);
    }
    return sv;
}

bool starts_with_ignore_case(std::string_view text, std::string_view prefix) noexcept
{
    if (text.size() < prefix.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i)
    {
        const unsigned char a = static_cast<unsigned char>(text[i]);
        const unsigned char b = static_cast<unsigned char>(prefix[i]);
        if (std::tolower(a) != std::tolower(b))
        {
            return false;
        }
    }
    return true;
}

std::size_t write_body_callback(char* ptr, std::size_t size, std::size_t nmemb, void* userdata)
{
    const std::size_t total = size * nmemb;
    auto* ctx = static_cast<BodyWriteContext*>(userdata);

    if (ctx->max_bytes > 0 &&
        (total > ctx->max_bytes || ctx->bytes_written > ctx->max_bytes - total))
    {
        ctx->limit_exceeded = true;
        return 0;
    }

    if (ctx->file_stream != nullptr)
    {
        ctx->file_stream->write(ptr, static_cast<std::streamsize>(total));
        if (ctx->file_stream->fail())
        {
            ctx->io_error = true;
            return 0;
        }
    }
    else if (ctx->string_body != nullptr)
    {
        ctx->string_body->append(ptr, total);
    }

    ctx->bytes_written += total;
    return total;
}

std::size_t write_header_callback(char* buffer, std::size_t size, std::size_t nitems, void* userdata)
{
    const std::size_t total = size * nitems;
    auto* ctx = static_cast<HeaderContext*>(userdata);
    std::string_view line(buffer, total);
    line = trim_ascii(line);

    if (line.empty())
    {
        return total;
    }

    if (starts_with_ignore_case(line, "HTTP/"))
    {
        ctx->headers->clear();
        return total;
    }

    const std::size_t colon = line.find(':');
    if (colon != std::string_view::npos && colon > 0)
    {
        const std::string_view name = trim_ascii(line.substr(0, colon));
        const std::string_view value = trim_ascii(line.substr(colon + 1));
        if (!name.empty())
        {
            try
            {
                ctx->headers->add(std::string(name), std::string(value));
            }
            catch (const HttpProtocolException&)
            {
                // Ignore malformed response header names rather than aborting transfer
            }
        }
    }

    return total;
}

[[noreturn]] void throw_mapped_curl_error(CURLcode code, const char* errbuf)
{
    const std::string detail = (errbuf != nullptr && errbuf[0] != '\0')
        ? std::string(errbuf)
        : std::string(curl_easy_strerror(code));

    switch (code)
    {
        case CURLE_OPERATION_TIMEDOUT:
            throw HttpTimeoutException(detail);

        case CURLE_URL_MALFORMAT:
        case CURLE_UNSUPPORTED_PROTOCOL:
            throw InvalidUriException(detail);

        case CURLE_SSL_CONNECT_ERROR:
        case CURLE_PEER_FAILED_VERIFICATION:
        case CURLE_SSL_CERTPROBLEM:
        case CURLE_SSL_CIPHER:
        case CURLE_SSL_CACERT_BADFILE:
        case CURLE_USE_SSL_FAILED:
            throw HttpTlsException(detail);

        case CURLE_COULDNT_RESOLVE_PROXY:
        case CURLE_COULDNT_RESOLVE_HOST:
        case CURLE_COULDNT_CONNECT:
        case CURLE_SEND_ERROR:
        case CURLE_RECV_ERROR:
        case CURLE_GOT_NOTHING:
            throw HttpConnectionException(detail);

        case CURLE_TOO_MANY_REDIRECTS:
        case CURLE_HTTP_RETURNED_ERROR:
        case CURLE_WEIRD_SERVER_REPLY:
            throw HttpProtocolException(detail);

        default:
            throw HttpException("HTTP transfer failed: " + detail);
    }
}

bool is_idempotent_method(HttpMethod method) noexcept
{
    switch (method)
    {
        case HttpMethod::Get:
        case HttpMethod::Head:
        case HttpMethod::Put:
        case HttpMethod::Delete:
        case HttpMethod::Options:
            return true;
        case HttpMethod::Post:
        case HttpMethod::Patch:
            return false;
    }
    return false;
}

bool is_retryable_status(int status_code, const RetryPolicy& policy) noexcept
{
    if (status_code == 429)
    {
        return policy.retry_on_too_many_requests;
    }
    if (status_code == 500 || status_code == 502 || status_code == 503 || status_code == 504)
    {
        return policy.retry_on_server_error;
    }
    return false;
}

std::chrono::milliseconds compute_retry_delay(
    const RetryPolicy& policy,
    std::size_t retry_attempt) noexcept
{
    double delay_ms = static_cast<double>(policy.initial_delay.count());
    const double max_ms = static_cast<double>(policy.max_delay.count());
    for (std::size_t i = 0; i < retry_attempt && delay_ms < max_ms; ++i)
    {
        delay_ms *= policy.backoff_multiplier;
    }
    if (delay_ms > max_ms)
    {
        delay_ms = max_ms;
    }
    if (delay_ms < 0.0)
    {
        delay_ms = 0.0;
    }
    return std::chrono::milliseconds(static_cast<long long>(delay_ms));
}

} // namespace

struct HttpClient::Impl
{
    static constexpr std::size_t max_pool_size = 8;

    std::string base_uri;
    std::string proxy_url;
    std::chrono::milliseconds connect_timeout_ms{10000};
    std::chrono::milliseconds request_timeout_ms{30000};
    RedirectPolicy redirect_policy = RedirectPolicy::Normal;
    long redirect_limit = 10;
    HttpVersion http_version = HttpVersion::Auto;
    std::size_t max_response_bytes = 0;
    RetryPolicy retry_policy;
    bool ssl_verify = true;
    std::string ca_bundle;
    HttpHeaders default_headers;

    mutable std::mutex pool_mutex;
    mutable std::vector<CURL*> handle_pool;

    ~Impl()
    {
        for (CURL* handle : handle_pool)
        {
            if (handle != nullptr)
            {
                curl_easy_cleanup(handle);
            }
        }
        handle_pool.clear();
    }

    CURL* borrow_handle() const
    {
        {
            std::lock_guard<std::mutex> lock(pool_mutex);
            if (!handle_pool.empty())
            {
                CURL* handle = handle_pool.back();
                handle_pool.pop_back();
                return handle;
            }
        }

        CURL* fresh = curl_easy_init();
        if (fresh == nullptr)
        {
            throw HttpException("Failed to allocate CURL easy handle.");
        }
        return fresh;
    }

    void return_handle(CURL* handle) const noexcept
    {
        if (handle == nullptr)
        {
            return;
        }
        curl_easy_reset(handle);

        std::lock_guard<std::mutex> lock(pool_mutex);
        if (handle_pool.size() < max_pool_size)
        {
            handle_pool.push_back(handle);
            return;
        }
        curl_easy_cleanup(handle);
    }

    class EasyHandleLease
    {
    private:
        const Impl* owner;
        CURL* handle;

    public:
        explicit EasyHandleLease(const Impl* impl)
            : owner(impl), handle(impl->borrow_handle())
        {
        }

        ~EasyHandleLease()
        {
            owner->return_handle(handle);
        }

        EasyHandleLease(const EasyHandleLease&) = delete;
        EasyHandleLease& operator=(const EasyHandleLease&) = delete;

        CURL* get() const noexcept
        {
            return handle;
        }
    };

    std::string resolve_effective_uri(const HttpRequest& request) const
    {
        if (!request.uri().empty() && request.uri().front() == '/')
        {
            if (base_uri.empty())
            {
                throw InvalidUriException(
                    "Relative URI requires HttpClient::Builder::base_uri().");
            }
            return base_uri + request.uri();
        }
        return request.uri();
    }

    HttpResponse perform_once(const HttpRequest& request, std::ofstream* file_stream) const
    {
        ensure_curl_initialized();
        EasyHandleLease lease(this);
        CURL* curl = lease.get();

        const std::string target_url = resolve_effective_uri(request);

        char errbuf[CURL_ERROR_SIZE]{};
        curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_URL, target_url.c_str());
        curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");

        if (!proxy_url.empty())
        {
            curl_easy_setopt(curl, CURLOPT_PROXY, proxy_url.c_str());
        }

        switch (http_version)
        {
            case HttpVersion::Auto:
                curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_NONE);
                break;
            case HttpVersion::Http1_1:
                curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
                break;
            case HttpVersion::Http2:
                curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_2TLS);
                break;
        }

        const std::chrono::milliseconds effective_timeout =
            request.timeout().value_or(request_timeout_ms);

        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(connect_timeout_ms.count()));
        curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(effective_timeout.count()));

        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, ssl_verify ? 1L : 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, ssl_verify ? 2L : 0L);
        if (!ca_bundle.empty())
        {
            curl_easy_setopt(curl, CURLOPT_CAINFO, ca_bundle.c_str());
        }

        switch (redirect_policy)
        {
            case RedirectPolicy::Never:
                curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
                break;
            case RedirectPolicy::Always:
                curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
                curl_easy_setopt(curl, CURLOPT_MAXREDIRS, redirect_limit);
                break;
            case RedirectPolicy::Normal:
                curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
                curl_easy_setopt(curl, CURLOPT_MAXREDIRS, redirect_limit);
                if (starts_with_ignore_case(target_url, "https://"))
                {
#if LIBCURL_VERSION_NUM >= 0x075500
                    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
                    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTPS);
#endif
                }
                break;
        }

        switch (request.method())
        {
            case HttpMethod::Get:
                curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
                break;

            case HttpMethod::Head:
                curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
                break;

            case HttpMethod::Post:
                curl_easy_setopt(curl, CURLOPT_POST, 1L);
                curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.body().data());
                curl_easy_setopt(
                    curl,
                    CURLOPT_POSTFIELDSIZE_LARGE,
                    static_cast<curl_off_t>(request.body().size()));
                break;

            case HttpMethod::Put:
            case HttpMethod::Patch:
            case HttpMethod::Delete:
            case HttpMethod::Options:
                curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, to_string(request.method()));
                if (!request.body().empty() ||
                    request.method() == HttpMethod::Put ||
                    request.method() == HttpMethod::Patch)
                {
                    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.body().data());
                    curl_easy_setopt(
                        curl,
                        CURLOPT_POSTFIELDSIZE_LARGE,
                        static_cast<curl_off_t>(request.body().size()));
                }
                break;
        }

        HttpHeaders merged_headers = default_headers;
        for (const auto& entry : request.headers().entries())
        {
            bool first = true;
            for (const auto& val : entry.second)
            {
                if (first)
                {
                    merged_headers.set(entry.first, val);
                    first = false;
                }
                else
                {
                    merged_headers.add(entry.first, val);
                }
            }
        }

        CurlSlistGuard header_list;
        for (const auto& entry : merged_headers.entries())
        {
            for (const auto& val : entry.second)
            {
                header_list.append(entry.first + ": " + val);
            }
        }
        if (header_list.list != nullptr)
        {
            curl_easy_setopt(curl, CURLOPT_HTTPHEADER, header_list.list);
        }

        std::string response_body;
        BodyWriteContext body_ctx;
        body_ctx.string_body = (file_stream == nullptr) ? &response_body : nullptr;
        body_ctx.file_stream = file_stream;
        body_ctx.max_bytes = max_response_bytes;

        HttpHeaders response_headers;
        HeaderContext header_ctx{&response_headers};

        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_body_callback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body_ctx);
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, write_header_callback);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, &header_ctx);

        const auto start = std::chrono::steady_clock::now();
        const CURLcode result = curl_easy_perform(curl);
        const auto end = std::chrono::steady_clock::now();
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

        if (body_ctx.limit_exceeded)
        {
            throw HttpProtocolException("Response body exceeded max_response_bytes limit.");
        }
        if (body_ctx.io_error)
        {
            throw HttpException("Failed while writing response body to file.");
        }
        if (result != CURLE_OK)
        {
            throw_mapped_curl_error(result, errbuf);
        }

        if (file_stream != nullptr)
        {
            file_stream->flush();
            if (file_stream->fail())
            {
                throw HttpException("Failed while flushing response body to file.");
            }
        }

        long status_code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status_code);

        char* effective_url = nullptr;
        curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &effective_url);
        std::string final_uri = (effective_url != nullptr) ? std::string(effective_url) : target_url;

        return HttpResponse(
            static_cast<int>(status_code),
            std::move(response_headers),
            std::move(response_body),
            std::move(final_uri),
            elapsed);
    }

    HttpResponse execute_with_retries(
        const HttpRequest& request,
        const std::string* file_path) const
    {
        const bool can_retry =
            retry_policy.max_retries > 0 &&
            (!retry_policy.idempotent_methods_only || is_idempotent_method(request.method()));

        std::size_t attempt = 0;
        while (true)
        {
            try
            {
                HttpResponse response = [&]() -> HttpResponse
                {
                    if (file_path != nullptr)
                    {
                        std::ofstream file(*file_path, std::ios::binary | std::ios::trunc);
                        if (!file.is_open())
                        {
                            throw HttpException("Failed to open output file '" + *file_path + "'.");
                        }
                        return perform_once(request, &file);
                    }
                    return perform_once(request, nullptr);
                }();

                if (!can_retry ||
                    attempt >= retry_policy.max_retries ||
                    !is_retryable_status(response.status_code(), retry_policy))
                {
                    return response;
                }
            }
            catch (const HttpTimeoutException&)
            {
                if (!can_retry || attempt >= retry_policy.max_retries || !retry_policy.retry_on_timeout)
                {
                    throw;
                }
            }
            catch (const HttpConnectionException&)
            {
                if (!can_retry || attempt >= retry_policy.max_retries || !retry_policy.retry_on_connection_error)
                {
                    throw;
                }
            }

            std::this_thread::sleep_for(compute_retry_delay(retry_policy, attempt));
            ++attempt;
        }
    }
};

HttpClient::HttpClient(std::shared_ptr<Impl> impl_ptr) noexcept
    : impl(std::move(impl_ptr))
{
}

HttpClient::Builder HttpClient::builder()
{
    return Builder{};
}

HttpClient HttpClient::create_default()
{
    return builder().build();
}

HttpClient::Builder& HttpClient::Builder::base_uri(std::string uri)
{
    base_uri_str = std::move(uri);
    return *this;
}

HttpClient::Builder& HttpClient::Builder::proxy(std::string proxy_url)
{
    proxy_str = std::move(proxy_url);
    return *this;
}

HttpClient::Builder& HttpClient::Builder::connect_timeout(std::chrono::milliseconds duration)
{
    if (duration.count() <= 0)
    {
        throw HttpProtocolException("Connect timeout must be positive.");
    }
    connect_timeout_ms = duration;
    return *this;
}

HttpClient::Builder& HttpClient::Builder::request_timeout(std::chrono::milliseconds duration)
{
    if (duration.count() <= 0)
    {
        throw HttpProtocolException("Request timeout must be positive.");
    }
    request_timeout_ms = duration;
    return *this;
}

HttpClient::Builder& HttpClient::Builder::follow_redirects(RedirectPolicy policy)
{
    redirect_policy = policy;
    return *this;
}

HttpClient::Builder& HttpClient::Builder::max_redirects(long limit)
{
    if (limit < 0)
    {
        throw HttpProtocolException("Max redirects cannot be negative.");
    }
    redirect_limit = limit;
    return *this;
}

HttpClient::Builder& HttpClient::Builder::http_version(HttpVersion ver)
{
    version = ver;
    return *this;
}

HttpClient::Builder& HttpClient::Builder::max_response_bytes(std::size_t max_bytes)
{
    response_byte_limit = max_bytes;
    return *this;
}

HttpClient::Builder& HttpClient::Builder::retry_policy(RetryPolicy policy)
{
    if (policy.initial_delay.count() < 0 || policy.max_delay.count() < 0)
    {
        throw HttpProtocolException("RetryPolicy delays cannot be negative.");
    }
    if (policy.backoff_multiplier < 1.0)
    {
        throw HttpProtocolException("RetryPolicy backoff_multiplier must be >= 1.0.");
    }
    retry = policy;
    return *this;
}

HttpClient::Builder& HttpClient::Builder::verify_ssl(bool enabled)
{
    ssl_verify = enabled;
    return *this;
}

HttpClient::Builder& HttpClient::Builder::ca_bundle_path(std::string path)
{
    ca_bundle = std::move(path);
    return *this;
}

HttpClient::Builder& HttpClient::Builder::default_header(std::string name, std::string value)
{
    headers.set(std::move(name), std::move(value));
    return *this;
}

HttpClient::Builder& HttpClient::Builder::bearer_auth(std::string_view token)
{
    headers.set("Authorization", detail::make_bearer_auth_header(token));
    return *this;
}

HttpClient::Builder& HttpClient::Builder::basic_auth(
    std::string_view username,
    std::string_view password)
{
    headers.set("Authorization", detail::make_basic_auth_header(username, password));
    return *this;
}

HttpClient HttpClient::Builder::build() const
{
    ensure_curl_initialized();

    std::string normalized_base = base_uri_str;
    if (!normalized_base.empty())
    {
        detail::validate_absolute_http_uri(normalized_base);
        while (!normalized_base.empty() && normalized_base.back() == '/')
        {
            normalized_base.pop_back();
        }
    }

    auto impl_ptr = std::make_shared<Impl>();
    impl_ptr->base_uri = std::move(normalized_base);
    impl_ptr->proxy_url = proxy_str;
    impl_ptr->connect_timeout_ms = connect_timeout_ms;
    impl_ptr->request_timeout_ms = request_timeout_ms;
    impl_ptr->redirect_policy = redirect_policy;
    impl_ptr->redirect_limit = redirect_limit;
    impl_ptr->http_version = version;
    impl_ptr->max_response_bytes = response_byte_limit;
    impl_ptr->retry_policy = retry;
    impl_ptr->ssl_verify = ssl_verify;
    impl_ptr->ca_bundle = ca_bundle;
    impl_ptr->default_headers = headers;

    return HttpClient(std::move(impl_ptr));
}

HttpResponse HttpClient::send(const HttpRequest& request) const
{
    return impl->execute_with_retries(request, nullptr);
}

std::future<HttpResponse> HttpClient::send_async(HttpRequest request) const
{
    std::shared_ptr<Impl> impl_copy = impl;
    return std::async(
        std::launch::async,
        [impl_copy, req = std::move(request)]() -> HttpResponse
        {
            HttpClient client_copy(impl_copy);
            return client_copy.send(req);
        });
}

HttpResponse HttpClient::send_to_file(
    const HttpRequest& request,
    const std::string& file_path) const
{
    if (file_path.empty())
    {
        throw HttpException("Output file path cannot be empty.");
    }
    return impl->execute_with_retries(request, &file_path);
}

std::future<HttpResponse> HttpClient::send_to_file_async(
    HttpRequest request,
    std::string file_path) const
{
    std::shared_ptr<Impl> impl_copy = impl;
    return std::async(
        std::launch::async,
        [impl_copy, req = std::move(request), path = std::move(file_path)]() -> HttpResponse
        {
            HttpClient client_copy(impl_copy);
            return client_copy.send_to_file(req, path);
        });
}

} // namespace http
