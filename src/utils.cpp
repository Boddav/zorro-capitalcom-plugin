#include "utils.h"
#include <cstdio>
#include <ctime>
#include <cmath>

namespace Utils {

std::wstring ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), NULL, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

std::string FromWide(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, NULL, NULL);
    return s;
}

// OLE DATE epoch: 1899-12-30. Unix epoch = DATE 25569.0
DATE UnixMsToDate(long long ms)  { return ms / 86400000.0 + 25569.0; }
DATE UnixToDate(long long sec)   { return sec / 86400.0 + 25569.0; }
long long DateToUnix(DATE d)     { return (long long)((d - 25569.0) * 86400.0 + 0.5); }

std::string DateToIso(DATE d) {
    time_t t = (time_t)DateToUnix(d);
    struct tm tmv;
    gmtime_s(&tmv, &t);
    char buf[32];
    sprintf_s(buf, "%04d-%02d-%02dT%02d:%02d:%02d",
              tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
              tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
    return buf;
}

DATE IsoToDate(const std::string& iso) {
    int y = 0, mo = 0, dy = 0, h = 0, mi = 0, s = 0;
    if (sscanf_s(iso.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &dy, &h, &mi, &s) < 3)
        return 0.0;
    struct tm tmv = {};
    tmv.tm_year = y - 1900;
    tmv.tm_mon  = mo - 1;
    tmv.tm_mday = dy;
    tmv.tm_hour = h;
    tmv.tm_min  = mi;
    tmv.tm_sec  = s;
    time_t t = _mkgmtime(&tmv);
    if (t < 0) return 0.0;
    return UnixToDate((long long)t);
}

std::string AssetToEpic(const char* asset) {
    std::string epic;
    for (const char* p = asset; *p; ++p) {
        if (*p == '/' || *p == ' ') continue;   // "EUR/USD" -> "EURUSD"
        epic += *p;
    }
    return epic;
}

void RateLimit(ULONGLONG& lastMs, ULONGLONG gapMs) {
    ULONGLONG now = GetTickCount64();
    if (lastMs && now - lastMs < gapMs)
        Sleep((DWORD)(gapMs - (now - lastMs)));
    lastMs = GetTickCount64();
}

} // namespace Utils
