#include "auth.h"
#include "http.h"
#include "json.h"
#include "logger.h"
#include "state.h"
#include <cstdio>
#include <cstring>

namespace Auth {

// Read a "Key = value" line from Plugin\CapitalCom.ini (optional override)
static bool ReadIni(const char* iniPath, const char* key, char* out, size_t outSize) {
    char buf[512] = {};
    GetPrivateProfileStringA("CapitalCom", key, "", buf, sizeof(buf), iniPath);
    if (!buf[0]) {
        // also accept sectionless ini via NULL section trick: try "Settings"
        GetPrivateProfileStringA("Settings", key, "", buf, sizeof(buf), iniPath);
    }
    if (!buf[0]) return false;
    strncpy_s(out, outSize, buf, _TRUNCATE);
    return true;
}

bool LoadCredentials(const char* user, const char* pwd) {
    // Default: User = email, Pwd = "APIKEY|APIPASSWORD"
    if (user && user[0])
        strncpy_s(G.identifier, user, _TRUNCATE);
    if (pwd && pwd[0]) {
        const char* sep = strchr(pwd, '|');
        if (sep) {
            size_t keyLen = (size_t)(sep - pwd);
            if (keyLen >= sizeof(G.apiKey)) keyLen = sizeof(G.apiKey) - 1;
            memcpy(G.apiKey, pwd, keyLen);
            G.apiKey[keyLen] = 0;
            strncpy_s(G.apiPassword, sep + 1, _TRUNCATE);
        } else {
            // No pipe: treat whole Pwd as API password (key must come from ini)
            strncpy_s(G.apiPassword, pwd, _TRUNCATE);
        }
    }

    // Optional ini override: <dllDir>\CapitalCom.ini
    char iniPath[MAX_PATH];
    sprintf_s(iniPath, "%s\\CapitalCom.ini", G.dllDir);
    DWORD attr = GetFileAttributesA(iniPath);
    if (attr != INVALID_FILE_ATTRIBUTES) {
        ReadIni(iniPath, "Identifier", G.identifier, sizeof(G.identifier));
        ReadIni(iniPath, "ApiKey", G.apiKey, sizeof(G.apiKey));
        ReadIni(iniPath, "ApiPassword", G.apiPassword, sizeof(G.apiPassword));
        Logger::Log("Auth: credentials merged from %s", iniPath);
    }

    if (!G.identifier[0] || !G.apiKey[0] || !G.apiPassword[0]) {
        Logger::ToZorro("CapitalCom: missing credentials. User=email, Pwd=APIKEY|APIPASSWORD (or Plugin\\CapitalCom.ini)");
        return false;
    }
    return true;
}

bool CreateSession() {
    std::string body = "{\"identifier\":\"" + Json::Escape(G.identifier) +
                       "\",\"password\":\"" + Json::Escape(G.apiPassword) + "\"}";
    HttpResponse resp;
    // POST /session rate limit: 1/s - the general limiter covers bursts;
    // a failed login is not retried here.
    if (!Http::Request(L"POST", "/api/v1/session", body, resp, false)) {
        Logger::ToZorro("CapitalCom: connection to %s failed",
                        G.env == Env::Live ? "live API" : "demo API");
        return false;
    }
    if (resp.status != 200 || resp.cst.empty()) {
        Logger::ToZorro("CapitalCom: login failed (HTTP %d): %.300s",
                        resp.status, resp.body.c_str());
        return false;
    }

    {
        CsLock lock(G.csState);
        G.cst = resp.cst;
        G.xsec = resp.xsec;
        G.accountId = Json::GetString(resp.body, "currentAccountId");
        G.accountCurrency = Json::GetString(resp.body, "currencyIsoCode");
        std::string info = Json::GetRaw(resp.body, "accountInfo");
        if (!info.empty()) {
            G.balance    = Json::GetNumber(info, "balance");
            G.deposit    = Json::GetNumber(info, "deposit");
            G.profitLoss = Json::GetNumber(info, "profitLoss");
            G.available  = Json::GetNumber(info, "available");
        }
        G.loggedIn = true;
    }
    G.lastAuthRequestMs = GetTickCount64();

    Logger::Log("Auth: session created, account=%s currency=%s balance=%.2f",
                G.accountId.c_str(), G.accountCurrency.c_str(), G.balance);
    return true;
}

void CloseSession() {
    if (!G.loggedIn) return;
    HttpResponse resp;
    Http::Request(L"DELETE", "/api/v1/session", "", resp, true);
    CsLock lock(G.csState);
    G.loggedIn = false;
    G.cst.clear();
    G.xsec.clear();
}

void KeepAlive() {
    if (!G.loggedIn) return;
    ULONGLONG now = GetTickCount64();
    if (now - G.lastAuthRequestMs < KEEPALIVE_MS) return;
    HttpResponse resp;
    Http::ApiRequest(L"GET", "/api/v1/ping", "", resp);
}

} // namespace Auth
