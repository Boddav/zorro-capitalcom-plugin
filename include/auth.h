#pragma once
#include <string>

namespace Auth {
    // POST /api/v1/session -> CST + X-SECURITY-TOKEN tokens, account snapshot
    bool CreateSession();
    // DELETE /api/v1/session
    void CloseSession();
    // GET /api/v1/ping if idle long enough to risk 10-min session expiry
    void KeepAlive();
    // Load credentials: User/Pwd fields, optionally overridden by Plugin\CapitalCom.ini
    bool LoadCredentials(const char* user, const char* pwd);
}
