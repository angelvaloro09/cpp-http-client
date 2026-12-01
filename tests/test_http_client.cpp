#include "http_client/HttpClientLib.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <future>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace
{

#ifdef _WIN32
using SocketHandle = SOCKET;
constexpr SocketHandle invalid_socket_handle = INVALID_SOCKET;

void close_socket(SocketHandle s) noexcept
{
    if (s != INVALID_SOCKET)
    {
        closesocket(s);
    }
}

struct WinsockGuard
{
    WinsockGuard()
    {
        WSADATA wsa{};
        assert(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    }

    ~WinsockGuard()
    {
        WSACleanup();
    }
};
#else
using SocketHandle = int;
constexpr SocketHandle invalid_socket_handle = -1;

void close_socket(SocketHandle s) noexcept
{
    if (s >= 0)
    {
        close(s);
    }
}
#endif

class LoopbackHttpServer
{
private:
#ifdef _WIN32
    WinsockGuard wsa_guard;
#endif
    SocketHandle listen_sock = invalid_socket_handle;
    std::uint16_t bound_port = 0;
    std::atomic<bool> stopping{false};
    std::atomic<int> flaky_attempts{0};
    std::thread server_thread;

    static void send_all(SocketHandle sock, std::string_view data)
    {
        std::size_t sent = 0;
        while (sent < data.size())
        {
            const int chunk = static_cast<int>(data.size() - sent);
            const int n = ::send(sock, data.data() + sent, chunk, 0);
            if (n <= 0)
            {
                break;
            }
            sent += static_cast<std::size_t>(n);
        }
    }

    static std::string find_header_value(std::string_view raw_headers, std::string_view key_lower)
    {
        std::size_t pos = 0;
        while (pos < raw_headers.size())
        {
            const std::size_t line_end = raw_headers.find("\r\n", pos);
            const std::string_view line = (line_end == std::string_view::npos)
                ? raw_headers.substr(pos)
                : raw_headers.substr(pos, line_end - pos);
            pos = (line_end == std::string_view::npos) ? raw_headers.size() : line_end + 2;

            const std::size_t colon = line.find(':');
            if (colon == std::string_view::npos)
            {
                continue;
            }

            std::string name(line.substr(0, colon));
            for (char& ch : name)
            {
                if (ch >= 'A' && ch <= 'Z')
                {
                    ch = static_cast<char>(ch + ('a' - 'A'));
                }
            }
            if (name == key_lower)
            {
                std::string_view val = line.substr(colon + 1);
                while (!val.empty() && (val.front() == ' ' || val.front() == '\t'))
                {
                    val.remove_prefix(1);
                }
                return std::string(val);
            }
        }
        return {};
    }

    void handle_client(SocketHandle client)
    {
        std::string raw;
        char buf[2048];
        std::size_t header_end = std::string::npos;

        while (header_end == std::string::npos)
        {
            const int n = ::recv(client, buf, static_cast<int>(sizeof(buf)), 0);
            if (n <= 0)
            {
                close_socket(client);
                return;
            }
            raw.append(buf, static_cast<std::size_t>(n));
            header_end = raw.find("\r\n\r\n");
            if (raw.size() > 65536)
            {
                close_socket(client);
                return;
            }
        }

        const std::string_view headers_view(raw.data(), header_end);
        const std::string content_len_str = find_header_value(headers_view, "content-length");
        std::size_t content_len = 0;
        if (!content_len_str.empty())
        {
            content_len = static_cast<std::size_t>(std::stoul(content_len_str));
        }

        const std::size_t body_start = header_end + 4;
        while (raw.size() < body_start + content_len)
        {
            const int n = ::recv(client, buf, static_cast<int>(sizeof(buf)), 0);
            if (n <= 0)
            {
                break;
            }
            raw.append(buf, static_cast<std::size_t>(n));
        }

        const std::size_t req_line_end = headers_view.find("\r\n");
        const std::string_view req_line = (req_line_end == std::string_view::npos)
            ? headers_view
            : headers_view.substr(0, req_line_end);

        const std::size_t sp1 = req_line.find(' ');
        const std::size_t sp2 = (sp1 == std::string_view::npos) ? std::string_view::npos : req_line.find(' ', sp1 + 1);
        const std::string_view method = (sp1 == std::string_view::npos) ? "" : req_line.substr(0, sp1);
        const std::string_view path = (sp1 == std::string_view::npos || sp2 == std::string_view::npos)
            ? ""
            : req_line.substr(sp1 + 1, sp2 - sp1 - 1);

        const std::string body = (raw.size() >= body_start) ? raw.substr(body_start, content_len) : "";
        const std::string auth = find_header_value(headers_view, "authorization");
        const std::string ctype = find_header_value(headers_view, "content-type");

        auto send_response = [&](int code, std::string_view status_text, std::string_view extra_headers, std::string_view resp_body)
        {
            std::ostringstream oss;
            oss << "HTTP/1.1 " << code << " " << status_text << "\r\n"
                << "Connection: close\r\n"
                << "Content-Length: " << resp_body.size() << "\r\n"
                << extra_headers
                << "\r\n";
            const std::string head = oss.str();
            send_all(client, head);
            if (!resp_body.empty())
            {
                send_all(client, resp_body);
            }
        };

        if (path == "/echo")
        {
            const std::string resp = std::string(method) + "|" + auth;
            send_response(200, "OK", "Content-Type: text/plain\r\n", resp);
        }
        else if (path == "/post")
        {
            const std::string resp = ctype + "|" + body;
            send_response(200, "OK", "Content-Type: text/plain\r\n", resp);
        }
        else if (path == "/redirect")
        {
            send_response(302, "Found", "Location: /final\r\nX-Hop: intermediate\r\n", "");
        }
        else if (path == "/final")
        {
            send_response(200, "OK", "X-Hop: final\r\n", "arrived");
        }
        else if (path == "/flaky")
        {
            const int call = ++flaky_attempts;
            if (call <= 2)
            {
                send_response(503, "Service Unavailable", "", "busy");
            }
            else
            {
                send_response(200, "OK", "", "recovered");
            }
        }
        else if (path == "/large")
        {
            const std::string big(4096, 'X');
            send_response(200, "OK", "Content-Type: application/octet-stream\r\n", big);
        }
        else if (path == "/slow")
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            send_response(200, "OK", "", "too-late");
        }
        else if (path == "/concurrent")
        {
            send_response(200, "OK", "", "ok");
        }
        else
        {
            send_response(404, "Not Found", "", "not found");
        }

        close_socket(client);
    }

public:
    LoopbackHttpServer()
    {
        listen_sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        assert(listen_sock != invalid_socket_handle);

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;

        assert(::bind(listen_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
        assert(::listen(listen_sock, 32) == 0);

        socklen_t len = sizeof(addr);
        assert(::getsockname(listen_sock, reinterpret_cast<sockaddr*>(&addr), &len) == 0);
        bound_port = ntohs(addr.sin_port);

        server_thread = std::thread([this]()
        {
            while (!stopping.load())
            {
                sockaddr_in client_addr{};
                socklen_t client_len = sizeof(client_addr);
                SocketHandle client = ::accept(
                    listen_sock,
                    reinterpret_cast<sockaddr*>(&client_addr),
                    &client_len);
                if (client == invalid_socket_handle)
                {
                    break;
                }
                if (stopping.load())
                {
                    close_socket(client);
                    break;
                }
                handle_client(client);
            }
        });
    }

    ~LoopbackHttpServer()
    {
        stopping.store(true);
        SocketHandle wake = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (wake != invalid_socket_handle)
        {
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = htons(bound_port);
            (void)::connect(wake, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
            close_socket(wake);
        }
        if (server_thread.joinable())
        {
            server_thread.join();
        }
        close_socket(listen_sock);
    }

    std::string base_url() const
    {
        return "http://127.0.0.1:" + std::to_string(bound_port);
    }

    int flaky_count() const noexcept
    {
        return flaky_attempts.load();
    }
};

void test_headers_case_insensitive_and_security()
{
    http::HttpHeaders headers;
    headers.set("Content-Type", "application/json");
    assert(headers.contains("content-type"));
    assert(headers.get("CONTENT-TYPE").value() == "application/json");

    headers.add("X-Tag", "uno");
    headers.add("x-tag", "dos");
    const auto tags = headers.get_all("X-TAG");
    assert(tags.size() == 2);
    assert(tags[0] == "uno");
    assert(tags[1] == "dos");

    headers.set("x-tag", "reemplazado");
    assert(headers.get_all("X-Tag").size() == 1);
    assert(headers.get("X-Tag").value() == "reemplazado");

    assert(headers.remove("CONTENT-TYPE"));
    assert(!headers.contains("Content-Type"));

    bool crlf_value_threw = false;
    try
    {
        headers.set("X-Test", "val\r\nInjected: 1");
    }
    catch (const http::HttpProtocolException&)
    {
        crlf_value_threw = true;
    }
    assert(crlf_value_threw);

    bool crlf_name_threw = false;
    try
    {
        headers.set("Bad\nName", "val");
    }
    catch (const http::HttpProtocolException&)
    {
        crlf_name_threw = true;
    }
    assert(crlf_name_threw);
}

void test_request_builder_auth_and_forms()
{
    const http::HttpRequest req = http::HttpRequest::builder()
        .uri("https://api.ejemplo.com/v1/grafos?activo=1#top")
        .query_param("nombre", "árbol A&B")
        .query_param("limite", "20")
        .header("Accept", "application/json")
        .bearer_auth("secret-token")
        .timeout(std::chrono::seconds(5))
        .get()
        .build();

    assert(req.method() == http::HttpMethod::Get);
    assert(req.timeout().has_value());
    assert(req.timeout()->count() == 5000);
    assert(req.headers().get("authorization").value() == "Bearer secret-token");
    assert(
        req.uri() ==
        "https://api.ejemplo.com/v1/grafos?activo=1&nombre=%C3%A1rbol%20A%26B&limite=20#top");

    const http::HttpRequest form_req = http::HttpRequest::builder()
        .uri("/login")
        .basic_auth("alice", "s3cr3t")
        .form_url_encoded({{"user", "a b"}, {"role", "dev&ops"}})
        .build();

    assert(form_req.uri() == "/login");
    assert(form_req.method() == http::HttpMethod::Post);
    assert(form_req.headers().get("authorization").value() == "Basic YWxpY2U6czNjcjN0");
    assert(form_req.headers().get("content-type").value() == "application/x-www-form-urlencoded");
    assert(form_req.body() == "user=a%20b&role=dev%26ops");

    auto expect_invalid_uri = [](const std::string& bad_uri)
    {
        bool threw = false;
        try
        {
            (void)http::HttpRequest::builder().uri(bad_uri).build();
        }
        catch (const http::InvalidUriException&)
        {
            threw = true;
        }
        assert(threw);
    };

    expect_invalid_uri("");
    expect_invalid_uri("ftp://servidor.com/archivo");
    expect_invalid_uri("https://");
    expect_invalid_uri("http://ejemplo.com/ruta con espacios");
}

void test_client_builder_and_offline_errors()
{
    const http::HttpClient client = http::HttpClient::builder()
        .connect_timeout(std::chrono::milliseconds(500))
        .request_timeout(std::chrono::milliseconds(1000))
        .follow_redirects(http::RedirectPolicy::Normal)
        .max_redirects(5)
        .default_header("User-Agent", "cpp-http-client-test/1.0")
        .build();

    // Relative URI without base_uri must fail
    bool rel_threw = false;
    try
    {
        (void)client.send(http::HttpRequest::builder().uri("/relative").get().build());
    }
    catch (const http::InvalidUriException&)
    {
        rel_threw = true;
    }
    assert(rel_threw);

    const http::HttpRequest unreachable = http::HttpRequest::builder()
        .uri("http://127.0.0.1:1/grafo")
        .get()
        .build();

    bool sync_threw = false;
    try
    {
        (void)client.send(unreachable);
    }
    catch (const http::HttpConnectionException&)
    {
        sync_threw = true;
    }
    catch (const http::HttpTimeoutException&)
    {
        sync_threw = true;
    }
    assert(sync_threw);

    auto future_res = client.send_async(unreachable);
    bool async_threw = false;
    try
    {
        (void)future_res.get();
    }
    catch (const http::HttpConnectionException&)
    {
        async_threw = true;
    }
    catch (const http::HttpTimeoutException&)
    {
        async_threw = true;
    }
    assert(async_threw);
}

void test_loopback_end_to_end()
{
    LoopbackHttpServer server;

    // 1) base_uri + relative path + bearer/basic auth + form POST
    const http::HttpClient client = http::HttpClient::builder()
        .base_uri(server.base_url() + "/")
        .http_version(http::HttpVersion::Http1_1)
        .bearer_auth("client-tok")
        .build();

    const http::HttpResponse echo1 = client.send(
        http::HttpRequest::builder().uri("/echo").get().build());
    assert(echo1.is_success());
    assert(echo1.body() == "GET|Bearer client-tok");

    const http::HttpResponse echo2 = client.send(
        http::HttpRequest::builder()
            .uri("/echo")
            .basic_auth("alice", "s3cr3t")
            .get()
            .build());
    assert(echo2.body() == "GET|Basic YWxpY2U6czNjcjN0");

    const http::HttpResponse post_res = client.send(
        http::HttpRequest::builder()
            .uri("/post")
            .form_url_encoded({{"user", "a b"}, {"role", "dev&ops"}})
            .build());
    assert(post_res.status_code() == 200);
    assert(post_res.body() == "application/x-www-form-urlencoded|user=a%20b&role=dev%26ops");

    // 2) Redirect 302 -> /final clears intermediate hop headers
    const http::HttpResponse redir_res = client.send(
        http::HttpRequest::builder().uri("/redirect").get().build());
    assert(redir_res.status_code() == 200);
    assert(redir_res.body() == "arrived");
    assert(redir_res.final_uri() == server.base_url() + "/final");
    assert(redir_res.headers().get("x-hop").value() == "final");

    // 3) RetryPolicy against /flaky (503 twice, 200 on 3rd attempt)
    http::RetryPolicy retry;
    retry.max_retries = 3;
    retry.initial_delay = std::chrono::milliseconds(10);
    retry.backoff_multiplier = 1.5;
    retry.max_delay = std::chrono::milliseconds(50);

    const http::HttpClient retry_client = http::HttpClient::builder()
        .base_uri(server.base_url())
        .retry_policy(retry)
        .build();

    const http::HttpResponse retry_res = retry_client.send(
        http::HttpRequest::builder().uri("/flaky").get().build());
    assert(retry_res.status_code() == 200);
    assert(retry_res.body() == "recovered");
    assert(server.flaky_count() == 3);

    // 4) max_response_bytes aborts oversized payloads
    const http::HttpClient capped_client = http::HttpClient::builder()
        .base_uri(server.base_url())
        .max_response_bytes(1024)
        .build();

    bool limit_threw = false;
    try
    {
        (void)capped_client.send(http::HttpRequest::builder().uri("/large").get().build());
    }
    catch (const http::HttpProtocolException&)
    {
        limit_threw = true;
    }
    assert(limit_threw);

    // 5) send_to_file & send_to_file_async stream directly to disk
    const std::string download_path = "build/test_download.bin";
    const http::HttpResponse file_res = client.send_to_file(
        http::HttpRequest::builder().uri("/large").get().build(),
        download_path);
    assert(file_res.status_code() == 200);
    assert(file_res.body().empty());
    {
        std::ifstream in(download_path, std::ios::binary | std::ios::ate);
        assert(in.is_open());
        assert(in.tellg() == 4096);
    }
    std::remove(download_path.c_str());

    auto async_file_fut = client.send_to_file_async(
        http::HttpRequest::builder().uri("/large").get().build(),
        download_path);
    const http::HttpResponse async_file_res = async_file_fut.get();
    assert(async_file_res.status_code() == 200);
    std::remove(download_path.c_str());

    // 6) Per-request timeout triggers HttpTimeoutException
    bool timeout_threw = false;
    try
    {
        (void)client.send(
            http::HttpRequest::builder()
                .uri("/slow")
                .timeout(std::chrono::milliseconds(100))
                .get()
                .build());
    }
    catch (const http::HttpTimeoutException&)
    {
        timeout_threw = true;
    }
    assert(timeout_threw);

    // 7) Concurrent send_async sharing one HttpClient instance
    std::vector<std::future<http::HttpResponse>> futures;
    for (int i = 0; i < 6; ++i)
    {
        futures.push_back(client.send_async(
            http::HttpRequest::builder().uri("/concurrent").get().build()));
    }
    for (auto& f : futures)
    {
        const http::HttpResponse r = f.get();
        assert(r.status_code() == 200);
        assert(r.body() == "ok");
    }
}

void test_optional_live_https()
{
    if (std::getenv("RUN_LIVE_HTTP_TESTS") == nullptr)
    {
        return;
    }

    const http::HttpClient client = http::HttpClient::create_default();
    const http::HttpRequest req = http::HttpRequest::builder()
        .uri("https://httpbin.org/get")
        .query_param("nodos", "20")
        .get()
        .build();

    const http::HttpResponse res = client.send(req);
    assert(res.is_success());
    assert(!res.body().empty());
}

} // namespace

int main()
{
    test_headers_case_insensitive_and_security();
    test_request_builder_auth_and_forms();
    test_client_builder_and_offline_errors();
    test_loopback_end_to_end();
    test_optional_live_https();

    std::cout << "All cpp-http-client tests passed.\n";
    return 0;
}
