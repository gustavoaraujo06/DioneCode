#include "net/http_client.h"

#include <curl/curl.h>

namespace dione::net {
namespace {

// libcurl write trampoline: append everything into a std::string.
size_t AppendToString(char* ptr, size_t size, size_t nmemb, void* userdata)
{
    auto* out = static_cast<std::string*>(userdata);
    out->append(ptr, size * nmemb);
    return size * nmemb;
}

struct StreamCtx
{
    const ChunkCallback*  onChunk;
    bool                  aborted = false;
};

size_t StreamTrampoline(char* ptr, size_t size, size_t nmemb, void* userdata)
{
    auto* ctx = static_cast<StreamCtx*>(userdata);
    size_t n = size * nmemb;
    if (ctx->onChunk && *ctx->onChunk)
    {
        if (!(*ctx->onChunk)(ptr, n))
        {
            ctx->aborted = true;
            return 0; // signal error → aborts the transfer
        }
    }
    return n;
}

struct ProgressCtx { const CancelCallback* onCancel; };

int ProgressTrampoline(void* userdata, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    auto* ctx = static_cast<ProgressCtx*>(userdata);
    if (ctx->onCancel && *ctx->onCancel && (*ctx->onCancel)())
        return 1; // non-zero aborts
    return 0;
}

// Apply headers + shared TLS / behavior options to an easy handle. Returns the
// curl_slist the caller must free after perform.
curl_slist* ApplyCommon(CURL* curl, const std::string& url,
                        const std::vector<HttpHeader>& headers, long timeoutSec)
{
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, ""); // allow gzip/deflate
    if (timeoutSec > 0)
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeoutSec);
    else
    {
        // Streaming (no total-time limit): guard against a connection that stalls
        // or is kept open after the response, so a request can never hang forever.
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);  // bytes/sec floor
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);  // stalled 60s -> abort
    }
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);

    // Verify certificates against the Windows system root store (OpenSSL backend).
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NATIVE_CA);

    curl_slist* list = nullptr;
    for (const auto& h : headers)
    {
        std::string line = h.name + ": " + h.value;
        list = curl_slist_append(list, line.c_str());
    }
    if (list)
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, list);
    return list;
}

HttpResponse Finish(CURL* curl, CURLcode code, curl_slist* list,
                    std::string&& body, bool aborted = false, bool userCancelled = false)
{
    HttpResponse r;
    r.body = std::move(body);

    // A callback-driven stop (the SSE "[DONE]" sentinel or a user cancel) surfaces
    // as CURLE_WRITE_ERROR / CURLE_ABORTED_BY_CALLBACK. Only treat it as a user
    // cancellation when the caller actually asked to cancel; a clean "[DONE]" stop
    // is a successful response.
    const bool callerStopped =
        aborted && (code == CURLE_WRITE_ERROR || code == CURLE_ABORTED_BY_CALLBACK);

    if (code == CURLE_OK || (callerStopped && !userCancelled))
    {
        long status = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        r.status = status;
    }
    else if (callerStopped && userCancelled)
    {
        r.cancelled = true;
    }
    else
    {
        r.error = curl_easy_strerror(code);
    }
    if (list)
        curl_slist_free_all(list);
    return r;
}

} // namespace

void GlobalInit()    { curl_global_init(CURL_GLOBAL_DEFAULT); }
void GlobalCleanup() { curl_global_cleanup(); }

HttpClient::HttpClient()  { curl_ = curl_easy_init(); }
HttpClient::~HttpClient() { if (curl_) curl_easy_cleanup(static_cast<CURL*>(curl_)); }

HttpResponse HttpClient::Get(const std::string& url,
                             const std::vector<HttpHeader>& headers, long timeoutSec)
{
    CURL* curl = static_cast<CURL*>(curl_);
    if (!curl) { HttpResponse r; r.error = "curl init failed"; return r; }
    curl_easy_reset(curl);

    std::string body;
    curl_slist* list = ApplyCommon(curl, url, headers, timeoutSec);
    curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, AppendToString);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);

    CURLcode code = curl_easy_perform(curl);
    return Finish(curl, code, list, std::move(body), false);
}

HttpResponse HttpClient::Post(const std::string& url, const std::string& reqBody,
                              const std::vector<HttpHeader>& headers, long timeoutSec)
{
    CURL* curl = static_cast<CURL*>(curl_);
    if (!curl) { HttpResponse r; r.error = "curl init failed"; return r; }
    curl_easy_reset(curl);

    std::string body;
    curl_slist* list = ApplyCommon(curl, url, headers, timeoutSec);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, reqBody.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)reqBody.size());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, AppendToString);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);

    CURLcode code = curl_easy_perform(curl);
    return Finish(curl, code, list, std::move(body), false);
}

HttpResponse HttpClient::PostStream(const std::string& url, const std::string& reqBody,
                                    const std::vector<HttpHeader>& headers,
                                    const ChunkCallback& onChunk,
                                    const CancelCallback& onCancel, long timeoutSec)
{
    CURL* curl = static_cast<CURL*>(curl_);
    if (!curl) { HttpResponse r; r.error = "curl init failed"; return r; }
    curl_easy_reset(curl);

    curl_slist* list = ApplyCommon(curl, url, headers, timeoutSec);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, reqBody.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)reqBody.size());

    StreamCtx sctx{ &onChunk };
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, StreamTrampoline);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sctx);

    ProgressCtx pctx{ &onCancel };
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, ProgressTrampoline);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &pctx);

    CURLcode code = curl_easy_perform(curl);
    bool userCancelled = onCancel && onCancel();
    return Finish(curl, code, list, std::string(), sctx.aborted, userCancelled);
}

} // namespace dione::net
