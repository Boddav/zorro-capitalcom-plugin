#include "state.h"
#include "http.h"
#include "json.h"
#include "logger.h"
#include "utils.h"
#include "symbols.h"
#include <cmath>
#include <cstdio>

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

// Open position: POST /api/v1/positions (market order)
DLLFUNC int BrokerBuy2(char* Asset, int nAmount, double dStopDist,
                       double dLimit, double* pPrice, int* pFill) {
    if (!G.loggedIn || !Asset || nAmount == 0) return 0;

    std::string epic = Utils::AssetToEpic(Asset);
    bool isBuy = nAmount > 0;
    double size = fabs((double)nAmount) * G.amountPerLot;

    if (dLimit > 0.0)
        Logger::LogDiag("CapitalCom: entry limit not supported in v1, market order sent (%s)", epic.c_str());

    char body[512];
    int len = sprintf_s(body, "{\"epic\":\"%s\",\"direction\":\"%s\",\"size\":%.6f",
                        epic.c_str(), isBuy ? "BUY" : "SELL", size);
    if (dStopDist > 0.0) {
        // Zorro passes stop distance; Capital.com accepts stopDistance directly
        len += sprintf_s(body + len, sizeof(body) - len, ",\"stopDistance\":%.6f", dStopDist);
    }
    sprintf_s(body + len, sizeof(body) - len, "}");

    Utils::RateLimit(G.lastOrderMs, ORDER_GAP_MS);  // API: 1 order / 0.1s

    HttpResponse resp;
    if (!Http::ApiRequest(L"POST", "/api/v1/positions", body, resp)) return 0;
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
        Logger::ToZorro("CapitalCom: %s order rejected: %s", epic.c_str(), reason.c_str());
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
        t.openPrice = level;
        G.trades[zorroId] = t;
    }

    if (pPrice) *pPrice = level;
    if (pFill)  *pFill = nAmount;   // market order: fully filled
    Logger::Log("BUY2: %s %s size=%.4f -> dealId=%s level=%.5f zorroId=%d",
                isBuy ? "BUY" : "SELL", epic.c_str(), size, dealId.c_str(), level, zorroId);
    return zorroId;
}

// Close position: DELETE /api/v1/positions/{dealId}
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

    if (abs(nAmount) < trade.nLots)
        Logger::LogDiag("CapitalCom: partial close not supported, closing full position %s", trade.dealId.c_str());

    Utils::RateLimit(G.lastOrderMs, ORDER_GAP_MS);

    HttpResponse resp;
    if (!Http::ApiRequest(L"DELETE", "/api/v1/positions/" + trade.dealId, "", resp)) return 0;
    if (resp.status != 200) {
        Logger::ToZorro("CapitalCom: close %s failed (HTTP %d): %.200s",
                        trade.epic.c_str(), resp.status, resp.body.c_str());
        return 0;
    }

    std::string dealRef = Json::GetString(resp.body, "dealReference");
    std::string dealId, reason;
    double level = 0.0;
    if (!dealRef.empty() && !WaitConfirm(dealRef, dealId, level, reason)) {
        Logger::ToZorro("CapitalCom: close rejected: %s", reason.c_str());
        return 0;
    }

    double profit = (trade.direction == 0)
        ? (level - trade.openPrice) * trade.size
        : (trade.openPrice - level) * trade.size;

    {
        CsLock lock(G.csState);
        auto it = G.trades.find(nTradeID);
        if (it != G.trades.end()) {
            it->second.open = false;
            it->second.closePrice = level;
            it->second.profit = profit;
        }
    }

    if (pClose)  *pClose = level;
    if (pProfit) *pProfit = profit;   // approximate, in quote currency
    if (pFill)   *pFill = trade.nLots * (nAmount < 0 ? -1 : 1);
    Logger::Log("SELL2: closed trade %d (%s) level=%.5f", nTradeID, trade.epic.c_str(), level);
    return nTradeID;
}

// Trade status: GET /api/v1/positions/{dealId}
DLLFUNC int BrokerTrade(int nTradeID, double* pOpen, double* pClose,
                        double* pCost, double* pProfit) {
    TradeInfo trade;
    {
        CsLock lock(G.csState);
        auto it = G.trades.find(nTradeID);
        if (it == G.trades.end()) return 0;  // NAY handled by Zorro as unknown
        trade = it->second;
    }

    if (!trade.open) {
        if (pOpen)   *pOpen = trade.openPrice;
        if (pClose)  *pClose = trade.closePrice;
        if (pProfit) *pProfit = trade.profit;
        return -trade.nLots;  // negative = position closed
    }

    HttpResponse resp;
    if (!Http::ApiRequest(L"GET", "/api/v1/positions/" + trade.dealId, "", resp)) return 0;
    if (resp.status == 404) {
        // closed outside Zorro (SL/TP hit, manual close)
        CsLock lock(G.csState);
        auto it = G.trades.find(nTradeID);
        if (it != G.trades.end()) it->second.open = false;
        if (pOpen) *pOpen = trade.openPrice;
        Logger::Log("TRADE: %d (%s) closed on server", nTradeID, trade.dealId.c_str());
        return -trade.nLots;
    }
    if (resp.status != 200) return 0;

    std::string pos = Json::GetRaw(resp.body, "position");
    std::string mkt = Json::GetRaw(resp.body, "market");
    double level = pos.empty() ? trade.openPrice : Json::GetNumber(pos, "level", trade.openPrice);
    double upl   = pos.empty() ? 0.0 : Json::GetNumber(pos, "upl");

    if (pOpen)   *pOpen = level;
    if (pProfit) *pProfit = upl;
    if (pClose && !mkt.empty()) {
        // closing price: bid for long, offer for short
        *pClose = (trade.direction == 0) ? Json::GetNumber(mkt, "bid")
                                         : Json::GetNumber(mkt, "offer");
    }
    return trade.nLots;
}
