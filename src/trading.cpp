#include "state.h"
#include "trading.h"
#include "http.h"
#include "json.h"
#include "logger.h"
#include "utils.h"
#include "symbols.h"
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <vector>

// Poll GET /confirms/{dealReference} until the deal is accepted or rejected.
// Returns true + fills dealId/level on success.
static bool WaitConfirm(const std::string& dealRef, std::string& dealId,
                        double& level, std::string& reason) {
    for (int i = 0; i < 20; ++i) {  // up to ~5s
        HttpResponse resp;
        if (!Http::ApiRequest(L"GET", "/api/v1/confirms/" + dealRef, "", resp))
            return false;
        if (resp.status == 200) {
            std::string dealStatus = Json::GetString(resp.body, "dealStatus");
            if (dealStatus == "ACCEPTED") {
                // affectedDeals[0].dealId is the position; top-level dealId fallback
                std::string affected = Json::GetRaw(resp.body, "affectedDeals");
                if (!affected.empty()) {
                    auto deals = Json::ArrayElements(affected);
                    if (!deals.empty())
                        dealId = Json::GetString(deals[0], "dealId");
                }
                if (dealId.empty())
                    dealId = Json::GetString(resp.body, "dealId");
                level = Json::GetNumber(resp.body, "level");
                return true;
            }
            if (dealStatus == "REJECTED") {
                reason = Json::GetString(resp.body, "rejectReason",
                                         Json::GetString(resp.body, "reason", "REJECTED").c_str());
                return false;
            }
            // still pending -> keep polling
        }
        Sleep(250);
    }
    reason = "confirm timeout";
    return false;
}

// Netting account: at most one broker position per epic. Fetch it.
static bool FetchEpicPosition(const std::string& epic, std::string& dealId,
                              double& size, int& direction, double& level, double& upl) {
    HttpResponse resp;
    if (!Http::ApiRequest(L"GET", "/api/v1/positions", "", resp)) return false;
    if (resp.status != 200) return false;
    std::string arr = Json::GetRaw(resp.body, "positions");
    for (const std::string& elem : Json::ArrayElements(arr)) {
        if (Json::GetString(elem, "epic") != epic) continue;
        std::string pos = Json::GetRaw(elem, "position");
        if (pos.empty()) continue;
        dealId    = Json::GetString(pos, "dealId");
        size      = Json::GetNumber(pos, "size");
        direction = (Json::GetString(pos, "direction") == "SELL") ? 1 : 0;
        level     = Json::GetNumber(pos, "level");
        upl       = Json::GetNumber(pos, "upl");
        return true;
    }
    return false;
}

// After any netting operation the remaining position gets a NEW dealId.
// Re-point all open (non-pending) trades of this epic at it.
static void SyncEpicDealId(const std::string& epic) {
    std::string dealId;
    double size = 0, level = 0, upl = 0;
    int direction = 0;
    if (!FetchEpicPosition(epic, dealId, size, direction, level, upl)) return;
    CsLock lock(G.csState);
    for (auto& kv : G.trades) {
        TradeInfo& t = kv.second;
        if (t.open && !t.pending && t.epic == epic && t.dealId != dealId) {
            Logger::Log("SYNC: trade %d dealId %s -> %s", t.zorroId,
                        t.dealId.c_str(), dealId.c_str());
            t.dealId = dealId;
        }
    }
}

// Zorro amount convention: when LotAmount >= 1 (SET_AMOUNT >= 1), nAmount
// already arrives in broker units (lots * LotAmount) - do NOT multiply again.
// Only for fractional lot amounts (SET_AMOUNT < 1) is nAmount a count of
// SET_AMOUNT-sized units. Getting this wrong = 100x oversized FX orders!
static double UnitFactor() {
    return (G.amountPerLot > 0.0 && G.amountPerLot < 1.0) ? G.amountPerLot : 1.0;
}

// Sum of open (non-pending) tracked broker size on this epic
static double TrackedEpicSize(const std::string& epic, int excludeZorroId = 0) {
    CsLock lock(G.csState);
    double sum = 0;
    for (auto& kv : G.trades) {
        const TradeInfo& t = kv.second;
        if (t.open && !t.pending && t.epic == epic && t.zorroId != excludeZorroId)
            sum += t.size;
    }
    return sum;
}

// Open position (market) or create working order (limit/stop)
DLLFUNC int BrokerBuy2(char* Asset, int nAmount, double dStopDist,
                       double dLimit, double* pPrice, int* pFill) {
    if (!G.loggedIn || !Asset || nAmount == 0) return 0;

    std::string epic = Utils::AssetToEpic(Asset);
    bool isBuy = nAmount > 0;
    double size = fabs((double)nAmount) * UnitFactor();

    char body[512];
    int len;
    bool isPendingOrder = dLimit > 0.0;

    if (isPendingOrder) {
        // Entry limit -> working order. Capital.com type: LIMIT = better than
        // market (buy below / sell above), STOP = worse than market.
        MarketInfo info;
        const char* type = "LIMIT";
        if (Symbols::FetchMarket(epic, info)) {
            double mkt = isBuy ? info.offer : info.bid;
            if ((isBuy && dLimit >= mkt) || (!isBuy && dLimit <= mkt))
                type = "STOP";
        }
        len = sprintf_s(body, "{\"epic\":\"%s\",\"direction\":\"%s\",\"size\":%.6f,\"level\":%.6f,\"type\":\"%s\"",
                        epic.c_str(), isBuy ? "BUY" : "SELL", size, dLimit, type);
    } else {
        len = sprintf_s(body, "{\"epic\":\"%s\",\"direction\":\"%s\",\"size\":%.6f",
                        epic.c_str(), isBuy ? "BUY" : "SELL", size);
    }
    if (dStopDist > 0.0)
        len += sprintf_s(body + len, sizeof(body) - len, ",\"stopDistance\":%.6f", dStopDist);
    sprintf_s(body + len, sizeof(body) - len, "}");

    Utils::RateLimit(G.lastOrderMs, ORDER_GAP_MS);  // API: 1 order / 0.1s

    const char* endpoint = isPendingOrder ? "/api/v1/workingorders" : "/api/v1/positions";
    HttpResponse resp;
    if (!Http::ApiRequest(L"POST", endpoint, body, resp)) return 0;
    if (resp.status != 200) {
        Logger::ToZorro("CapitalCom: open %s failed (HTTP %d): %.200s",
                        epic.c_str(), resp.status, resp.body.c_str());
        return 0;
    }

    std::string dealRef = Json::GetString(resp.body, "dealReference");
    if (dealRef.empty()) return 0;

    std::string dealId, reason;
    double level = 0.0;
    if (!WaitConfirm(dealRef, dealId, level, reason)) {
        Logger::ToZorro("CapitalCom: %s order rejected: %s (size=%.4f%s)",
                        epic.c_str(), reason.c_str(), size,
                        isPendingOrder ? ", pending" : "");
        return 0;
    }

    int zorroId;
    {
        CsLock lock(G.csState);
        zorroId = G.nextZorroId++;
        TradeInfo t;
        t.zorroId = zorroId;
        t.dealId = dealId;
        t.epic = epic;
        t.size = size;
        t.nLots = abs(nAmount);
        t.direction = isBuy ? 0 : 1;
        t.openPrice = isPendingOrder ? dLimit : level;
        t.pending = isPendingOrder;
        G.trades[zorroId] = t;
    }
    Trading::SaveTrades();

    if (isPendingOrder) {
        if (pPrice) *pPrice = dLimit;
        if (pFill)  *pFill = 0;   // not filled yet - Zorro keeps it pending
        Logger::Log("BUY2: pending %s %s size=%.4f level=%.5f -> orderId=%s zorroId=%d",
                    isBuy ? "BUY" : "SELL", epic.c_str(), size, dLimit, dealId.c_str(), zorroId);
    } else {
        if (pPrice) *pPrice = level;
        if (pFill)  *pFill = abs(nAmount);   // market order: fully filled
        Logger::Log("BUY2: %s %s size=%.4f -> dealId=%s level=%.5f zorroId=%d",
                    isBuy ? "BUY" : "SELL", epic.c_str(), size, dealId.c_str(), level, zorroId);
    }
    return zorroId;
}

// Close position (full/partial) or cancel pending working order
DLLFUNC int BrokerSell2(int nTradeID, int nAmount, double Limit,
                        double* pClose, double* pCost, double* pProfit, int* pFill) {
    TradeInfo trade;
    {
        CsLock lock(G.csState);
        auto it = G.trades.find(nTradeID);
        if (it == G.trades.end()) {
            Logger::LogDiag("SELL2: unknown trade %d", nTradeID);
            return 0;
        }
        trade = it->second;
    }
    if (!trade.open) return nTradeID;  // already closed

    // Pending working order -> cancel
    if (trade.pending) {
        Utils::RateLimit(G.lastOrderMs, ORDER_GAP_MS);
        HttpResponse resp;
        if (!Http::ApiRequest(L"DELETE", "/api/v1/workingorders/" + trade.dealId, "", resp))
            return 0;
        if (resp.status != 200 && resp.status != 404) {
            Logger::ToZorro("CapitalCom: cancel order %s failed (HTTP %d)",
                            trade.dealId.c_str(), resp.status);
            return 0;
        }
        {
            CsLock lock(G.csState);
            auto it = G.trades.find(nTradeID);
            if (it != G.trades.end()) it->second.open = false;
        }
        Trading::SaveTrades();
        Logger::Log("SELL2: cancelled pending order %d (%s)", nTradeID, trade.dealId.c_str());
        return nTradeID;
    }

    int closeLots = abs(nAmount);
    if (closeLots > trade.nLots) closeLots = trade.nLots;
    bool fullClose = closeLots >= trade.nLots;
    bool othersOnEpic = TrackedEpicSize(trade.epic, nTradeID) > 0.0;

    Utils::RateLimit(G.lastOrderMs, ORDER_GAP_MS);

    double level = 0.0;
    if (fullClose && !othersOnEpic) {
        // simple case: this trade IS the whole broker position -> DELETE
        HttpResponse resp;
        if (!Http::ApiRequest(L"DELETE", "/api/v1/positions/" + trade.dealId, "", resp)) return 0;
        if (resp.status != 200) {
            Logger::ToZorro("CapitalCom: close %s failed (HTTP %d): %.200s",
                            trade.epic.c_str(), resp.status, resp.body.c_str());
            return 0;
        }
        std::string dealRef = Json::GetString(resp.body, "dealReference");
        std::string dealId, reason;
        if (!dealRef.empty() && !WaitConfirm(dealRef, dealId, level, reason)) {
            Logger::ToZorro("CapitalCom: close rejected: %s", reason.c_str());
            return 0;
        }
    } else {
        // Netting partial close / closing one of several trades sharing the
        // broker position: open opposite direction with the partial size.
        // (Capital.com DELETE ignores a size body and closes everything;
        // hedgingMode=false nets the opposite trade against the position.)
        double closeSize = closeLots * UnitFactor();
        char body[256];
        sprintf_s(body, "{\"epic\":\"%s\",\"direction\":\"%s\",\"size\":%.6f}",
                  trade.epic.c_str(), trade.direction == 0 ? "SELL" : "BUY", closeSize);
        HttpResponse resp;
        if (!Http::ApiRequest(L"POST", "/api/v1/positions", body, resp)) return 0;
        if (resp.status != 200) {
            Logger::ToZorro("CapitalCom: partial close %s failed (HTTP %d): %.200s",
                            trade.epic.c_str(), resp.status, resp.body.c_str());
            return 0;
        }
        std::string dealRef = Json::GetString(resp.body, "dealReference");
        std::string dealId, reason;
        if (!dealRef.empty() && !WaitConfirm(dealRef, dealId, level, reason)) {
            Logger::ToZorro("CapitalCom: partial close rejected: %s", reason.c_str());
            return 0;
        }
        // remaining broker position got a NEW dealId -> re-map all epic trades
        SyncEpicDealId(trade.epic);
    }

    double closedSize = closeLots * UnitFactor();
    double profit = (trade.direction == 0)
        ? (level - trade.openPrice) * closedSize
        : (trade.openPrice - level) * closedSize;

    int returnId = nTradeID;
    {
        CsLock lock(G.csState);
        auto it = G.trades.find(nTradeID);
        if (it != G.trades.end()) {
            if (fullClose) {
                it->second.open = false;
                it->second.closePrice = level;
                it->second.profit = profit;
            } else {
                // split: old trade books the closed part, new id carries the rest
                TradeInfo rest = it->second;
                rest.zorroId = G.nextZorroId++;
                rest.nLots = trade.nLots - closeLots;
                rest.size = rest.nLots * UnitFactor();
                G.trades[rest.zorroId] = rest;
                it->second.open = false;
                it->second.closePrice = level;
                it->second.profit = profit;
                it->second.nLots = closeLots;
                it->second.size = closedSize;
                returnId = rest.zorroId;  // Zorro: ID of the remaining trade
            }
        }
    }

    Trading::SaveTrades();

    if (pClose)  *pClose = level;
    if (pProfit) *pProfit = profit;   // approximate, in quote currency
    if (pFill)   *pFill = closeLots;
    Logger::Log("SELL2: closed %d lots of trade %d (%s) level=%.5f%s",
                closeLots, nTradeID, trade.epic.c_str(), level,
                fullClose ? "" : " (partial)");
    return returnId;
}

// Trade status. Returns lots (always positive), 0 = pending, -1 = closed.
DLLFUNC int BrokerTrade(int nTradeID, double* pOpen, double* pClose,
                        double* pCost, double* pProfit) {
    TradeInfo trade;
    {
        CsLock lock(G.csState);
        auto it = G.trades.find(nTradeID);
        if (it == G.trades.end()) return -1;  // unknown = closed
        trade = it->second;
    }

    if (!trade.open) {
        if (pOpen)   *pOpen = trade.openPrice;
        if (pClose)  *pClose = trade.closePrice;
        if (pProfit) *pProfit = trade.profit;
        return -1;  // closed -> Zorro books P&L
    }

    // Pending working order: filled, still waiting, or cancelled?
    if (trade.pending) {
        HttpResponse resp;
        if (!Http::ApiRequest(L"GET", "/api/v1/workingorders", "", resp)) return 0;
        if (resp.status == 200) {
            std::string arr = Json::GetRaw(resp.body, "workingOrders");
            for (const std::string& elem : Json::ArrayElements(arr)) {
                if (Json::GetString(elem, "dealId") == trade.dealId)
                    return 0;  // still pending
            }
        }
        // order gone from the book: filled if the epic position grew to cover it
        std::string posDealId;
        double posSize = 0, level = 0, upl = 0;
        int posDir = 0;
        bool hasPos = FetchEpicPosition(trade.epic, posDealId, posSize, posDir, level, upl);
        double expected = TrackedEpicSize(trade.epic, nTradeID) + trade.size;
        if (hasPos && posSize >= expected - 1e-9) {
            CsLock lock(G.csState);
            auto it = G.trades.find(nTradeID);
            if (it != G.trades.end()) {
                it->second.pending = false;
                it->second.dealId = posDealId;
                // filled at the limit level or better; keep openPrice = limit
            }
            // netting may have changed the shared dealId for everyone
            for (auto& kv : G.trades) {
                TradeInfo& t = kv.second;
                if (t.open && !t.pending && t.epic == trade.epic) t.dealId = posDealId;
            }
            Trading::SaveTrades();
            Logger::Log("TRADE: pending order %d filled -> dealId=%s", nTradeID, posDealId.c_str());
            if (pOpen) *pOpen = trade.openPrice;
            return trade.nLots;
        }
        // cancelled/expired on server
        {
            CsLock lock(G.csState);
            auto it = G.trades.find(nTradeID);
            if (it != G.trades.end()) it->second.open = false;
        }
        Trading::SaveTrades();
        Logger::Log("TRADE: pending order %d cancelled on server", nTradeID);
        return -1;
    }

    HttpResponse resp;
    if (!Http::ApiRequest(L"GET", "/api/v1/positions/" + trade.dealId, "", resp)) return 0;
    if (resp.status == 404) {
        // closed outside Zorro (SL/TP hit, manual close) - or dealId changed
        // by a netting operation; try to re-sync before declaring it dead
        SyncEpicDealId(trade.epic);
        {
            CsLock lock(G.csState);
            auto it = G.trades.find(nTradeID);
            if (it != G.trades.end() && it->second.dealId != trade.dealId)
                return it->second.nLots;  // re-mapped, still open
            if (it != G.trades.end()) it->second.open = false;
        }
        Trading::SaveTrades();
        if (pOpen) *pOpen = trade.openPrice;
        Logger::Log("TRADE: %d (%s) closed on server", nTradeID, trade.dealId.c_str());
        return -1;
    }
    if (resp.status != 200) return 0;

    std::string pos = Json::GetRaw(resp.body, "position");
    std::string mkt = Json::GetRaw(resp.body, "market");
    double level = pos.empty() ? trade.openPrice : Json::GetNumber(pos, "level", trade.openPrice);
    double posSize = pos.empty() ? trade.size : Json::GetNumber(pos, "size", trade.size);
    double upl = pos.empty() ? 0.0 : Json::GetNumber(pos, "upl");

    double closePrice = 0.0;
    if (!mkt.empty())
        closePrice = (trade.direction == 0) ? Json::GetNumber(mkt, "bid")
                                            : Json::GetNumber(mkt, "offer");

    if (pOpen)  *pOpen = trade.openPrice;
    if (pClose && closePrice > 0) *pClose = closePrice;
    if (pProfit) {
        // upl is for the whole (possibly shared) broker position; use the
        // per-trade share when several trades net into one position
        if (posSize > 0 && trade.size < posSize - 1e-9)
            *pProfit = upl * (trade.size / posSize);
        else
            *pProfit = upl;
    }
    return trade.nLots;
}

namespace Trading {

static std::string TradesFilePath() {
    char p[MAX_PATH];
    sprintf_s(p, "%s\\CapitalCom_trades_%s.csv", G.dllDir, G.accountId.c_str());
    return p;
}

void SaveTrades() {
    FILE* f = nullptr;
    if (fopen_s(&f, TradesFilePath().c_str(), "w") != 0 || !f) return;
    fprintf(f, "zorroId,dealId,epic,size,nLots,direction,openPrice,pending\n");
    {
        CsLock lock(G.csState);
        for (auto& kv : G.trades) {
            const TradeInfo& t = kv.second;
            if (!t.open) continue;   // closed trades need no resume
            fprintf(f, "%d,%s,%s,%.6f,%d,%d,%.6f,%d\n",
                    t.zorroId, t.dealId.c_str(), t.epic.c_str(),
                    t.size, t.nLots, t.direction, t.openPrice, t.pending ? 1 : 0);
        }
    }
    fclose(f);
}

void LoadTrades() {
    FILE* f = nullptr;
    if (fopen_s(&f, TradesFilePath().c_str(), "r") != 0 || !f) return;

    std::vector<TradeInfo> loaded;
    char line[512];
    fgets(line, sizeof(line), f);  // header
    while (fgets(line, sizeof(line), f)) {
        TradeInfo t;
        char dealId[128] = {}, epic[64] = {};
        int pending = 0;
        if (sscanf_s(line, "%d,%127[^,],%63[^,],%lf,%d,%d,%lf,%d",
                     &t.zorroId, dealId, (unsigned)sizeof(dealId),
                     epic, (unsigned)sizeof(epic),
                     &t.size, &t.nLots, &t.direction, &t.openPrice, &pending) == 8) {
            t.dealId = dealId;
            t.epic = epic;
            t.pending = pending != 0;
            t.open = true;
            loaded.push_back(t);
        }
    }
    fclose(f);
    if (loaded.empty()) return;

    // Validate against the server: netting = one position per epic.
    // Adopt the CURRENT dealId (it changes on netting ops); drop dead entries.
    HttpResponse resp;
    std::map<std::string, std::string> epicToDealId;
    if (Http::ApiRequest(L"GET", "/api/v1/positions", "", resp) && resp.status == 200) {
        for (const std::string& elem : Json::ArrayElements(Json::GetRaw(resp.body, "positions"))) {
            std::string epic = Json::GetString(elem, "epic");
            std::string pos = Json::GetRaw(elem, "position");
            if (!epic.empty() && !pos.empty())
                epicToDealId[epic] = Json::GetString(pos, "dealId");
        }
    }
    std::map<std::string, bool> orderAlive;
    if (Http::ApiRequest(L"GET", "/api/v1/workingorders", "", resp) && resp.status == 200) {
        for (const std::string& elem : Json::ArrayElements(Json::GetRaw(resp.body, "workingOrders")))
            orderAlive[Json::GetString(elem, "dealId")] = true;
    }

    int adopted = 0;
    {
        CsLock lock(G.csState);
        for (TradeInfo& t : loaded) {
            if (t.pending) {
                if (!orderAlive.count(t.dealId)) continue;  // cancelled/filled offline: drop
            } else {
                auto it = epicToDealId.find(t.epic);
                if (it == epicToDealId.end()) continue;     // closed on server: drop
                t.dealId = it->second;                      // adopt current dealId
            }
            G.trades[t.zorroId] = t;
            if (t.zorroId >= G.nextZorroId) G.nextZorroId = t.zorroId + 1;
            adopted++;
        }
    }
    Logger::Log("RESUME: %d/%d trades restored from %s",
                adopted, (int)loaded.size(), TradesFilePath().c_str());
}

int CancelPending(int tradeId) {
    TradeInfo trade;
    {
        CsLock lock(G.csState);
        auto it = G.trades.find(tradeId);
        if (it == G.trades.end() || !it->second.open || !it->second.pending) return 0;
        trade = it->second;
    }
    Utils::RateLimit(G.lastOrderMs, ORDER_GAP_MS);
    HttpResponse resp;
    if (!Http::ApiRequest(L"DELETE", "/api/v1/workingorders/" + trade.dealId, "", resp))
        return 0;
    if (resp.status != 200 && resp.status != 404) return 0;
    {
        CsLock lock(G.csState);
        auto it = G.trades.find(tradeId);
        if (it != G.trades.end()) it->second.open = false;
    }
    SaveTrades();
    Logger::Log("DO_CANCEL: order %d (%s) cancelled", tradeId, trade.dealId.c_str());
    return 1;
}

} // namespace Trading
