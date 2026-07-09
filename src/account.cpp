#include "state.h"
#include "http.h"
#include "json.h"
#include "logger.h"

// GET /api/v1/accounts -> balance, open PnL, used margin
DLLFUNC int BrokerAccount(char* Account, double* pdBalance,
                          double* pdTradeVal, double* pdMarginVal) {
    if (!G.loggedIn) return 0;

    HttpResponse resp;
    if (!Http::ApiRequest(L"GET", "/api/v1/accounts", "", resp)) return 0;
    if (resp.status != 200) return 0;

    std::string accountsRaw = Json::GetRaw(resp.body, "accounts");
    if (accountsRaw.empty()) return 0;

    std::string target = (Account && Account[0]) ? Account : G.accountId;
    std::string match;
    for (const std::string& acc : Json::ArrayElements(accountsRaw)) {
        std::string id = Json::GetString(acc, "accountId");
        if (!target.empty() && id == target) { match = acc; break; }
        if (match.empty() && Json::GetBool(acc, "preferred")) match = acc;
    }
    if (match.empty()) return 0;

    std::string bal = Json::GetRaw(match, "balance");
    if (bal.empty()) return 0;

    // NOTE (verified against the platform UI): the API "balance" field is the
    // EQUITY (cash + unrealized P/L), not the cash balance!
    //   cash   = balance - profitLoss
    //   margin = balance - available
    double equity     = Json::GetNumber(bal, "balance");
    double profitLoss = Json::GetNumber(bal, "profitLoss");
    double available  = Json::GetNumber(bal, "available");

    {
        CsLock lock(G.csState);
        G.balance = equity;
        G.profitLoss = profitLoss;
        G.available = available;
    }

    if (pdBalance)  *pdBalance = equity - profitLoss;   // cash; Zorro adds TradeVal itself
    if (pdTradeVal) *pdTradeVal = profitLoss;
    if (pdMarginVal) *pdMarginVal = equity - available;
    return 1;
}
