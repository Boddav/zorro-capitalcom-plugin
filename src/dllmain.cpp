#include "state.h"
#include "zorro_constants.h"
#include "logger.h"
#include "utils.h"
#include "http.h"
#include "json.h"
#include "auth.h"
#include "symbols.h"
#include "trading.h"
#include <cstdio>
#include <cstring>

HMODULE g_hModule = NULL;

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    switch (reason) {
        case DLL_PROCESS_ATTACH: {
            g_hModule = hModule;
            StateInit::Init();
            GetModuleFileNameA(hModule, G.dllDir, MAX_PATH);
            char* slash = strrchr(G.dllDir, '\\');
            if (slash) *slash = 0;
            Logger::Init(G.dllDir);
            break;
        }
        case DLL_PROCESS_DETACH:
            StateInit::Destroy();
            break;
    }
    return TRUE;
}

DLLFUNC int BrokerOpen(char* Name, FARPROC fpMessage, FARPROC fpProgress) {
    if (Name) strcpy_s(Name, 32, PLUGIN_NAME);
    BrokerMessage  = (int(__cdecl*)(const char*))fpMessage;
    BrokerProgress = (int(__cdecl*)(intptr_t))fpProgress;
    Logger::Log("BrokerOpen: %s v%s", PLUGIN_NAME, PLUGIN_VERSION);
    return PLUGIN_TYPE;
}

DLLFUNC int BrokerLogin(char* User, char* Pwd, char* Type, char* Accounts) {
    if (!User) {  // logout request
        Auth::CloseSession();
        StateInit::Reset();
        return 0;
    }

    StateInit::Reset();
    G.env = (Type && _stricmp(Type, "Real") == 0) ? Env::Live : Env::Demo;

    if (!Auth::LoadCredentials(User, Pwd)) return 0;

    Logger::ToZorro("CapitalCom: connecting to %s...",
                    G.env == Env::Live ? "LIVE" : "DEMO");
    if (!Auth::CreateSession()) return 0;

    if (Accounts && !G.accountId.empty())
        strcpy_s(Accounts, 1024, G.accountId.c_str());

    // Restore zorroId <-> dealId mapping so Zorro can resume saved trades
    Trading::LoadTrades();

    Logger::ToZorro("CapitalCom: logged in, account %s (%s), balance %.2f",
                    G.accountId.c_str(), G.accountCurrency.c_str(), G.balance);
    return 1;
}

DLLFUNC int BrokerLogout() {
    Auth::CloseSession();
    return 1;
}

// Returns 0=disconnected, 1=connected/market closed, 2=connected/market open.
DLLFUNC int BrokerTime(DATE* pTimeGMT) {
    static ULONGLONG lastTimeLogMs = 0;

    if (!G.loggedIn) return 0;

    Auth::KeepAlive();  // ping if idle > 4 min (session dies at 10)

    HttpResponse resp;
    if (!Http::Request(L"GET", "/api/v1/time", "", resp, false)) {
        Logger::Log("TIME: /time request failed -> return 0 (disconnected)");
        return 0;
    }
    if (resp.status != 200) {
        Logger::Log("TIME: /time HTTP %d -> return 0", resp.status);
        return 0;
    }

    long long serverMs = (long long)Json::GetNumber(resp.body, "serverTime");
    if (pTimeGMT && serverMs > 0)
        *pTimeGMT = Utils::UnixMsToDate(serverMs);

    // heartbeat log once a minute so we can see Zorro is polling us
    ULONGLONG now = GetTickCount64();
    if (now - lastTimeLogMs > 60000) {
        lastTimeLogMs = now;
        Logger::Log("TIME: ok, serverMs=%lld -> return 2 (open)", serverMs);
    }
    return 2;
}

DLLFUNC double BrokerCommand(int Command, intptr_t dwParameter) {
    switch (Command) {
        case GET_COMPLIANCE:  return 2;      // no hedging restriction handling
        case GET_BROKERZONE:  return 0;      // UTC

        case GET_SERVERSTATE:
            // 0 = disconnected, 1 = connected/market closed, 2 = connected+open.
            // REST has no push connection; logged-in session = market reachable.
            return G.loggedIn ? 2 : 0;
        case GET_MAXTICKS:    return 1000;   // history bars per request
        case GET_MAXREQUESTS: return 10;     // 10 requests/s
        case GET_HEARTBEAT:   return 240000; // call BrokerTime at least every 4 min
        case GET_WAIT:        return G.waitTimeMs;

        case GET_NTRADES: {
            CsLock lock(G.csState);
            int n = 0;
            for (auto& kv : G.trades) if (kv.second.open) n++;
            return n;
        }

        case GET_POSITION: {
            // dwParameter = symbol name -> net position in Zorro lots
            const char* sym = (const char*)dwParameter;
            if (!sym) return 0;
            std::string epic = Utils::AssetToEpic(sym);
            CsLock lock(G.csState);
            double net = 0;
            for (auto& kv : G.trades) {
                if (!kv.second.open || kv.second.epic != epic) continue;
                net += (kv.second.direction == 0) ? kv.second.nLots : -kv.second.nLots;
            }
            return net;
        }

        case SET_SYMBOL:
            if (dwParameter) G.currentSymbol = (const char*)dwParameter;
            return 1;

        case SET_AMOUNT:
            if (dwParameter) G.amountPerLot = *(double*)dwParameter;
            return 1;

        case SET_DIAGNOSTICS:
            G.diagLevel = (int)dwParameter;
            return 1;

        case SET_WAIT:
            G.waitTimeMs = (int)dwParameter;
            return 1;

        case SET_LIMIT:
            if (dwParameter) G.limitPrice = *(double*)dwParameter;
            return 1;

        case SET_ORDERTYPE:
            G.orderType = (int)dwParameter;
            return 1;  // market + GTC pending orders supported

        case DO_CANCEL:
            return Trading::CancelPending((int)dwParameter);

        case SET_PATCH:
        case SET_SLIPPAGE:
        case SET_MAGIC:
        case SET_ORDERTEXT:
        case SET_CLASS:
        case SET_HWND:
            return 1;  // accepted, no-op

        default:
            return 0;  // command not supported
    }
}
