#include "state.h"
#include "http.h"
#include "json.h"
#include "logger.h"
#include "utils.h"
#include <cstdio>

static const char* ResolutionFor(int tickMinutes) {
    switch (tickMinutes) {
        case 1:     return "MINUTE";
        case 5:     return "MINUTE_5";
        case 15:    return "MINUTE_15";
        case 30:    return "MINUTE_30";
        case 60:    return "HOUR";
        case 240:   return "HOUR_4";
        case 1440:  return "DAY";
        case 10080: return "WEEK";
        default:    return nullptr;
    }
}

// GET /api/v1/prices/{epic}?resolution=&max=&from=&to=
// Zorro expects ticks[] filled newest-first.
DLLFUNC int BrokerHistory2(char* Asset, DATE tStart, DATE tEnd,
                           int nTickMinutes, int nTicks, T6* ticks) {
    if (!G.loggedIn || !Asset || !ticks || nTicks <= 0) return 0;

    const char* resolution = ResolutionFor(nTickMinutes);
    if (!resolution) {
        Logger::LogDiag("CapitalCom: unsupported bar period %d min", nTickMinutes);
        return 0;
    }

    std::string epic = Utils::AssetToEpic(Asset);
    int total = 0;
    DATE to = tEnd;

    // Capital.com caps at ~1000 candles per request. Sending from+to+max
    // together yields "error.invalid.max.daterange" - so page backwards with
    // to+max only and stop client-side at tStart.
    bool reachedStart = false;
    while (total < nTicks && !reachedStart) {
        int want = nTicks - total;
        if (want > 1000) want = 1000;

        char path[512];
        sprintf_s(path, "/api/v1/prices/%s?resolution=%s&max=%d&to=%s",
                  epic.c_str(), resolution, want, Utils::DateToIso(to).c_str());

        HttpResponse resp;
        if (!Http::ApiRequest(L"GET", path, "", resp)) break;
        if (resp.status != 200) {
            Logger::LogDiag("CapitalCom: history %s failed (HTTP %d)", epic.c_str(), resp.status);
            break;
        }

        std::string pricesRaw = Json::GetRaw(resp.body, "prices");
        auto bars = Json::ArrayElements(pricesRaw);
        if (bars.empty()) break;

        // response is ascending in time -> walk backwards for newest-first
        int added = 0;
        for (auto it = bars.rbegin(); it != bars.rend() && total < nTicks; ++it) {
            const std::string& bar = *it;
            std::string ts = Json::GetString(bar, "snapshotTimeUTC");
            if (ts.empty()) ts = Json::GetString(bar, "snapshotTime");
            DATE t = Utils::IsoToDate(ts);
            if (t <= 0.0) continue;
            if (t < tStart) { reachedStart = true; continue; }

            std::string o = Json::GetRaw(bar, "openPrice");
            std::string h = Json::GetRaw(bar, "highPrice");
            std::string l = Json::GetRaw(bar, "lowPrice");
            std::string c = Json::GetRaw(bar, "closePrice");

            T6& b = ticks[total];
            // bar timestamp is open time; Zorro wants close time
            b.time   = t + nTickMinutes / 1440.0;
            b.fOpen  = (float)Json::GetNumber(o, "ask");
            b.fHigh  = (float)Json::GetNumber(h, "ask");
            b.fLow   = (float)Json::GetNumber(l, "ask");
            b.fClose = (float)Json::GetNumber(c, "ask");
            b.fVal   = (float)(Json::GetNumber(c, "ask") - Json::GetNumber(c, "bid"));
            b.fVol   = (float)Json::GetNumber(bar, "lastTradedVolume");
            total++;
            added++;
        }
        if (added == 0 && !reachedStart) break;

        // next page: everything strictly before the oldest bar received
        std::string oldestTs = Json::GetString(bars.front(), "snapshotTimeUTC");
        if (oldestTs.empty()) oldestTs = Json::GetString(bars.front(), "snapshotTime");
        DATE oldest = Utils::IsoToDate(oldestTs);
        if (oldest <= tStart || oldest <= 0.0) break;
        to = oldest - 1.0 / 86400.0;  // 1 second earlier
        if ((int)bars.size() < want) break;  // no more data on server
    }

    Logger::Log("HISTORY: %s %s -> %d bars", epic.c_str(), resolution, total);
    return total;
}
