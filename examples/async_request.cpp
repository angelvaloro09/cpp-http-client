#include <chrono>
#include <future>
#include <iostream>
#include <http_client/HttpClientLib.hpp>

int main()
{
    try
    {
        const http::HttpClient client = http::HttpClient::builder()
            .connect_timeout(std::chrono::seconds(5))
            .request_timeout(std::chrono::seconds(15))
            .default_header("Accept", "application/json")
            .build();

        const http::HttpRequest req = http::HttpRequest::builder()
            .uri("https://httpbin.org/delay/1")
            .get()
            .build();

        std::future<http::HttpResponse> pending = client.send_async(req);

        while (pending.wait_for(std::chrono::milliseconds(100)) != std::future_status::ready)
        {
            std::cout << "Waiting for response without blocking...\n";
        }

        const http::HttpResponse res = pending.get();
        std::cout << "Completed with status " << res.status_code()
                  << " in " << res.elapsed().count() << " ms\n";
    }
    catch (const http::HttpException& e)
    {
        std::cerr << "Async HTTP request failed: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
