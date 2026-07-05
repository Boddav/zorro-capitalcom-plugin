#include "symbols.h"
#include "http.h"
#include "json.h"
#include "logger.h"
#include "utils.h"
#include <cmath>

namespace Symbols {

bool FetchMarket(const std::string& epic, MarketInfo& out) {
    HttpResponse resp;
    if (!Http::ApiRequest(L"GET", "/api/v1/markets/" + epic, "", resp)) return false;
    if (resp.status != 200) {
        Logger::LogDiag("CapitalCom: market %s not found (HTTP %d)", epic.c_str(), resp.status);
        return false;
    }

    out.epic = epic;
    std::string snapshot = Json::GetRaw(resp.body, "snapshot");
    if (!snapshot.empty()) {
        out.bid      = Json::GetNumber(snapshot, "bid");
        out.offer    = Json::GetNumber(snapshot, "offer");
        out.status   = Json::GetString(snapshot, "marketStatus");
        out.decimals = (int)Json::GetNumber(snapshot, "decimalPlacesFactor", 5);
    }
    std::string rules = Json::GetRaw(resp.body, "dealingRules");
    if (!rules.empty()) {
        std::string minSz = Json::GetRaw(rules, "minDealSize");
        std::string maxSz = Json::GetRaw(rules, "maxDealSize");
        std::string step  = Json::GetRaw(rules, "minSizeIncrement");
        if (!minSz.empty()) out.minSize  = Json::GetNumber(minSz, "value");
        if (!maxSz.empty()) out.maxSize  = Json::GetNumber(maxSz, "value");
        if (!step.empty())  out.sizeStep = Json::GetNumber(step, "value");
    }
    std::string instr = Json::GetRaw(resp.body, "instrument");
    if (!instr.empty())
        out.currency = Json::GetString(instr, "currency");
    out.loaded = true;
    return true;
}

MarketInfo* GetMarket(const std::string& epic) {
    {
        CsLock lock(G.csState);
        auto it = G.markets.find(epic);
        if (it != G.markets.end() && it->second.loaded) return &it->second;
    }
    MarketInfo info;
    if (!FetchMarket(epic, info)) return nullptr;
    CsLock lock(G.csState);
    G.markets[epic] = info;
    return &G.markets[epic];
}

} // namespace Symbols

// ---- Zorro API ----

// Subscribe (pPrice == NULL) or poll current quotes
DLLFUNC int BrokerAsset(char* Asset, double* pPrice, double* pSpread,
                        double* pVolume, double* pPip, double* pPipCost,
                        double* pLotAmount, double* pMarginCost,
                        double* pRollLong, double* pRollShort) {
    if (!G.loggedIn || !Asset) return 0;
    std::string epic = Utils::AssetToEpic(Asset);

    if (!pPrice) {
        // subscribe: verify market exists and cache dealing rules
        MarketInfo* mi = Symbols::GetMarket(epic);
        if (!mi) {
            Logger::ToZorro("CapitalCom: unknown market %s", epic.c_str());
            return 0;
        }
        Logger::Log("Asset %s subscribed: bid=%.5f offer=%.5f minSize=%.4f status=%s",
                    epic.c_str(), mi->bid, mi->offer, mi->minSize, mi->status.c_str());
        return 1;
    }

    // poll: fresh snapshot
    MarketInfo info;
    if (!Symbols::FetchMarket(epic, info)) return 0;
    {
        CsLock lock(G.csState);
        G.markets[epic] = info;
    }
    if (info.offer <= 0.0) return 0;

    *pPrice = info.offer;                       // ask
    if (pSpread) *pSpread = info.offer - info.bid;

    // Live parameters from the API - these override the asset list CSV,
    // so stale CSV numbers self-correct (the Symbol/epic mapping is still
    // the user's job in the asset list).
    double pip = 0.0;
    if (info.decimals > 0 && info.decimals < 10)
        pip = pow(10.0, -(info.decimals - 1));  // 5 dec -> 0.0001, 3 -> 0.01, 1 -> 1
    if (pPip && pip > 0) *pPip = pip;
    if (pLotAmount && info.minSize > 0) *pLotAmount = info.minSize;
    // pip value only when quote currency == account currency (no FX conversion here)
    if (pPipCost && pip > 0 && info.minSize > 0 &&
        !info.currency.empty() && info.currency == G.accountCurrency)
        *pPipCost = pip * info.minSize;
    return 1;
}
