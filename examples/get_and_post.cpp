#include <chrono>
#include <iostream>
#include <http_client/HttpClientLib.hpp>

int main()
{
    try
    {
        const http::HttpClient client = http::HttpClient::builder()
            .connect_timeout(std::chrono::seconds(5))
            .request_timeout(std::chrono::seconds(15))
            .follow_redirects(http::RedirectPolicy::Normal)
            .default_header("Accept", "application/json")
            .default_header("User-Agent", "cpp-http-client-example/1.0")
            .build();

        const http::HttpRequest get_req = http::HttpRequest::builder()
            .uri("https://httpbin.org/get")
            .query_param("source", "cpp-http-client")
            .query_param("max_nodes", "20")
            .get()
            .build();

        const http::HttpResponse get_res = client.send(get_req);
        std::cout << "GET " << get_res.final_uri()
                  << " -> " << get_res.status_code()
                  << " (" << get_res.elapsed().count() << " ms)\n";
        std::cout << get_res.body() << "\n";

        const http::HttpRequest post_req = http::HttpRequest::builder()
            .uri("https://httpbin.org/post")
            .post(R"({"algorithm":"dijkstra","cost":9})", "application/json")
            .timeout(std::chrono::seconds(10))
            .build();

        const http::HttpResponse post_res = client.send(post_req);
        std::cout << "POST Status: " << post_res.status_code() << "\n";
    }
    catch (const http::HttpException& e)
    {
        std::cerr << "HTTP request failed: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
