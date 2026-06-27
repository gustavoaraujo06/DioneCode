#pragma once

// Thin libcurl wrapper used by the OpenRouter client. Supports synchronous
// GET/POST and a streaming POST (for Server-Sent-Events chat completions). All
// HTTPS verification uses the native Windows certificate store via OpenSSL's
// CURLSSLOPT_NATIVE_CA, so no CA bundle needs to ship with the app.

#include <functional>
#include <string>
#include <vector>

namespace dione::net {

struct HttpHeader
{
    std::string name;
    std::string value;
};

struct HttpResponse
{
    long        status = 0;   // HTTP status code (0 if the request never completed)
    std::string body;         // full body for non-streaming calls
    std::string error;        // non-empty on a transport/setup error
    bool        cancelled = false; // caller aborted via onCancel (distinct from a
                                   // clean caller-driven stop such as SSE "[DONE]")
    bool ok() const { return error.empty() && status >= 200 && status < 300; }
};

// Streaming sink: invoked with each chunk of bytes as they arrive. Return false
// to abort the transfer.
using ChunkCallback = std::function<bool(const char* data, size_t len)>;

// Polled periodically during a transfer; return true to request cancellation.
using CancelCallback = std::function<bool()>;

class HttpClient
{
public:
    HttpClient();
    ~HttpClient();

    HttpClient(const HttpClient&) = delete;
    HttpClient& operator=(const HttpClient&) = delete;

    HttpResponse Get(const std::string& url,
                     const std::vector<HttpHeader>& headers,
                     long timeoutSec = 60);

    HttpResponse Post(const std::string& url,
                      const std::string& body,
                      const std::vector<HttpHeader>& headers,
                      long timeoutSec = 120);

    // Streaming POST: `onChunk` is called for each received block; `onCancel`
    // (optional) is polled so the caller can abort. timeoutSec = 0 means no
    // total-time limit (streamed responses can run long).
    HttpResponse PostStream(const std::string& url,
                            const std::string& body,
                            const std::vector<HttpHeader>& headers,
                            const ChunkCallback& onChunk,
                            const CancelCallback& onCancel = {},
                            long timeoutSec = 0);

private:
    void* curl_ = nullptr; // CURL*
};

// Process-wide libcurl init / teardown. Call once at startup and shutdown.
void GlobalInit();
void GlobalCleanup();

} // namespace dione::net
