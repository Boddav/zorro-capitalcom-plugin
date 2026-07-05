#include "http.h"
#include "auth.h"
#include "utils.h"
#include "logger.h"

namespace Http {

static std::string QueryHeader(HINTERNET hRequest, const wchar_t* name) {
    wchar_t buf[2048] = {};
    DWORD size = sizeof(buf);
    if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CUSTOM, name,
                            buf, &size, WINHTTP_NO_HEADER_INDEX)) {
        return Utils::FromWide(buf);
    }
    return "";
}

bool Request(const wchar_t* method, const std::string& path,
             const std::string& body, HttpResponse& out, bool withAuth) {
    out = HttpResponse();

    if (!G.hSession) {
        G.hSession = WinHttpOpen(L"ZorroCapitalComPlugin/1.0",
                                 WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!G.hSession) {
            Logger::Log("HTTP: WinHttpOpen failed, err=%lu", GetLastError());
            return false;
        }
        // 30s timeouts (resolve, connect, send, receive)
        WinHttpSetTimeouts(G.hSession, 30000, 30000, 30000, 30000);
    }

    Utils::RateLimit(G.lastRequestMs, REQUEST_GAP_MS);  // API: 10 req/s

    const wchar_t* host = (G.env == Env::Live) ? HOST_LIVE : HOST_DEMO;
    HINTERNET hConnect = WinHttpConnect(G.hSession, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        Logger::Log("HTTP: WinHttpConnect failed, err=%lu", GetLastError());
        return false;
    }

    std::wstring wpath = Utils::ToWide(path);
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, method, wpath.c_str(),
                                            NULL, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        Logger::Log("HTTP: WinHttpOpenRequest failed, err=%lu", GetLastError());
        WinHttpCloseHandle(hConnect);
        return false;
    }

    std::wstring headers = L"Content-Type: application/json\r\n";
    if (G.apiKey[0]) {
        headers += L"X-CAP-API-KEY: ";
        headers += Utils::ToWide(G.apiKey);
        headers += L"\r\n";
    }
    if (withAuth) {
        std::string cst, xsec;
        {
            CsLock lock(G.csState);
            cst = G.cst;
            xsec = G.xsec;
        }
        if (!cst.empty()) {
            headers += L"CST: " + Utils::ToWide(cst) + L"\r\n";
            headers += L"X-SECURITY-TOKEN: " + Utils::ToWide(xsec) + L"\r\n";
        }
    }

    BOOL ok = WinHttpSendRequest(hRequest, headers.c_str(), (DWORD)headers.size(),
                                 body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data(),
                                 (DWORD)body.size(), (DWORD)body.size(), 0);
    if (ok) ok = WinHttpReceiveResponse(hRequest, NULL);
    if (!ok) {
        Logger::Log("HTTP: %S %s failed, err=%lu", method, path.c_str(), GetLastError());
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        return false;
    }

    DWORD status = 0, size = sizeof(status);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    out.status = (int)status;

    out.cst  = QueryHeader(hRequest, L"CST");
    out.xsec = QueryHeader(hRequest, L"X-SECURITY-TOKEN");

    // Read body
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &avail) || avail == 0) break;
        std::string chunk(avail, 0);
        DWORD read = 0;
        if (!WinHttpReadData(hRequest, &chunk[0], avail, &read) || read == 0) break;
        chunk.resize(read);
        out.body += chunk;
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);

    if (withAuth) G.lastAuthRequestMs = GetTickCount64();

    if (G.diagLevel >= 2)
        Logger::Log("HTTP %S %s -> %d %.500s", method, path.c_str(), out.status, out.body.c_str());

    return true;
}

bool ApiRequest(const wchar_t* method, const std::string& path,
                const std::string& body, HttpResponse& out) {
    if (!Request(method, path, body, out, true)) return false;
    if (out.status == 401 && G.loggedIn) {
        // Session expired (10 min inactivity) - re-login once and retry
        Logger::Log("HTTP: 401 on %s, re-creating session", path.c_str());
        if (!Auth::CreateSession()) return false;
        return Request(method, path, body, out, true);
    }
    return true;
}

} // namespace Http
