// SPDX-License-Identifier: GPL-2.0-or-later

#include "AgentPlayer/Adapters/JsonRpcTransport.h"
#include <curl/curl.h>
#include <memory>
#include <utility>

namespace AgentPlayer
{
namespace
{
constexpr std::size_t MaxResponseBytes = 2 * 1024 * 1024;

std::size_t Receive(char* data, std::size_t size, std::size_t count, void* target) noexcept
{
    auto& body = *static_cast<std::string*>(target);
    if (size && count > (MaxResponseBytes - body.size()) / size)
        return 0;
    try
    {
        body.append(data, size * count);
        return size * count;
    }
    catch (...)
    {
        return 0;
    }
}

struct CurlGlobal
{
    CurlGlobal()
    {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
            throw BridgeError("transport_error", "Cannot initialize HTTP client");
    }
    ~CurlGlobal() { curl_global_cleanup(); }
};

class HttpTransport final : public IJsonRpcTransport
{
public:
    HttpTransport(std::string endpoint, std::string token, unsigned timeoutMs)
        : _endpoint(std::move(endpoint)), _token(std::move(token)), _timeoutMs(timeoutMs)
    {
        // Bearer headers must never contain user-controlled line breaks.
        if (_token.empty() || _token.find_first_of("\r\n") != std::string::npos ||
            _endpoint.find_first_of("\r\n") != std::string::npos || timeoutMs < 100 || timeoutMs > 10000)
            throw BridgeError("invalid_config", "Invalid endpoint, token or HTTP timeout (100–10000 ms)");
        if (_endpoint.rfind("https://", 0) != 0 && _endpoint.rfind("http://", 0) != 0)
            throw BridgeError("invalid_config", "Endpoint must use HTTP or HTTPS");
    }

    std::string Exchange(std::string const& request) override
    {
        static CurlGlobal const global;
        std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> client(curl_easy_init(), curl_easy_cleanup);
        if (!client)
            throw BridgeError("transport_error", "Cannot create HTTP client");
        curl_slist* rawHeaders = curl_slist_append(nullptr, "Content-Type: application/json");
        if (!rawHeaders)
            throw BridgeError("transport_error", "Cannot create HTTP headers");
        std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(rawHeaders, curl_slist_free_all);
        rawHeaders = curl_slist_append(headers.get(), ("Authorization: Bearer " + _token).c_str());
        if (!rawHeaders)
            throw BridgeError("transport_error", "Cannot create authorization header");
        std::string response;
        auto set = [&](CURLoption option, auto value)
        {
            if (curl_easy_setopt(client.get(), option, value) != CURLE_OK)
                throw BridgeError("transport_error", "Cannot configure HTTP client");
        };
        set(CURLOPT_URL, _endpoint.c_str());
        set(CURLOPT_HTTPHEADER, headers.get());
        set(CURLOPT_POST, 1L);
        set(CURLOPT_POSTFIELDS, request.c_str());
        set(CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(request.size()));
        set(CURLOPT_NOSIGNAL, 1L);
        set(CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(_timeoutMs));
        set(CURLOPT_TIMEOUT_MS, static_cast<long>(_timeoutMs));
        set(CURLOPT_FOLLOWLOCATION, 0L);
        set(CURLOPT_SSL_VERIFYPEER, 1L);
        set(CURLOPT_SSL_VERIFYHOST, 2L);
        set(CURLOPT_WRITEFUNCTION, &Receive);
        set(CURLOPT_WRITEDATA, &response);
        auto const result = curl_easy_perform(client.get());
        if (result != CURLE_OK)
            throw BridgeError("transport_error", "HTTP exchange failed; query the original operation before retrying");
        long status = 0;
        if (curl_easy_getinfo(client.get(), CURLINFO_RESPONSE_CODE, &status) != CURLE_OK || status != 200)
            throw BridgeError("http_error", "Bridge returned a non-200 HTTP status");
        return response;
    }

private:
    std::string _endpoint;
    std::string _token;
    unsigned _timeoutMs;
};
}

std::shared_ptr<IJsonRpcTransport> MakeHttpTransport(std::string endpoint, std::string bearerToken, unsigned timeoutMs)
{
    return std::make_shared<HttpTransport>(std::move(endpoint), std::move(bearerToken), timeoutMs);
}
}
