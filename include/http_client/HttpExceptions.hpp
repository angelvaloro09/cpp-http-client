#pragma once

#include <stdexcept>
#include <string>

namespace http
{

class HttpException : public std::runtime_error
{
public:
    explicit HttpException(const std::string& message)
        : std::runtime_error(message)
    {
    }
};

class InvalidUriException : public HttpException
{
public:
    explicit InvalidUriException(const std::string& message)
        : HttpException("Invalid URI: " + message)
    {
    }
};

class HttpConnectionException : public HttpException
{
public:
    explicit HttpConnectionException(const std::string& message)
        : HttpException("HTTP connection error: " + message)
    {
    }
};

class HttpTimeoutException : public HttpException
{
public:
    explicit HttpTimeoutException(const std::string& message)
        : HttpException("HTTP timeout: " + message)
    {
    }
};

class HttpTlsException : public HttpException
{
public:
    explicit HttpTlsException(const std::string& message)
        : HttpException("HTTP TLS/SSL error: " + message)
    {
    }
};

class HttpProtocolException : public HttpException
{
public:
    explicit HttpProtocolException(const std::string& message)
        : HttpException("HTTP protocol error: " + message)
    {
    }
};

} // namespace http
