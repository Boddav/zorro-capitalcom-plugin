#pragma once
#include <string>
#include "state.h"

struct HttpResponse {
    int status = 0;
    std::string body;
    std::string cst;    // CST response header (session create)
    std::string xsec;   // X-SECURITY-TOKEN response header
};

namespace Http {
    // Low-level HTTPS request. path = "/api/v1/...". withAuth adds CST +
    // X-SECURITY-TOKEN headers; X-CAP-API-KEY is always sent when set.
    bool Request(const wchar_t* method, const std::string& path,
                 const std::string& body, HttpResponse& out, bool withAuth);

    // Authenticated request with automatic one-shot re-login on 401
    // (Capital.com sessions expire after 10 min inactivity).
    bool ApiRequest(const wchar_t* method, const std::string& path,
                    const std::string& body, HttpResponse& out);
}
