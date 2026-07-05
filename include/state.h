#pragma once

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <winhttp.h>
#include <string>
#include <map>

#pragma comment(lib, "winhttp.lib")

#define DLLFUNC extern "C" __declspec(dllexport)

// Callbacks from Zorro
extern int(__cdecl* BrokerMessage)(const char* Text);
extern int(__cdecl* BrokerProgress)(intptr_t Progress);

enum class Env { Demo, Live };

// RAII lock guard for CRITICAL_SECTION
class CsLock {
    CRITICAL_SECTION& cs_;
public:
    CsLock(CRITICAL_SECTION& cs) : cs_(cs) { EnterCriticalSection(&cs_); }
    ~CsLock() { LeaveCriticalSection(&cs_); }
    CsLock(const CsLock&) = delete;
    CsLock& operator=(const CsLock&) = delete;
};

// Market info from GET /api/v1/markets/{epic}
struct MarketInfo {
    std::string epic;
    double bid = 0.0;
    double offer = 0.0;
    double minSize = 0.0;
    double maxSize = 0.0;
    double sizeStep = 0.0;
    int decimals = 5;
    std::string currency;
    std::string status;        // TRADEABLE etc.
    bool loaded = false;
};

// Trade/position info
struct TradeInfo {
    int zorroId = 0;
    std::string dealId;        // position dealId, or working order dealId while pending
    std::string epic;
    double size = 0.0;         // broker units (already amountPerLot-scaled)
    int nLots = 0;             // Zorro lots as passed to BrokerBuy2
    int direction = 0;         // 0=BUY, 1=SELL
    double openPrice = 0.0;
    double closePrice = 0.0;
    double profit = 0.0;
    bool open = true;
    bool pending = false;      // true = working order (limit/stop) not yet filled
};

// Central state - single source of truth
struct State {
    // Environment - set at login
    Env env = Env::Demo;
    bool loggedIn = false;

    // Credentials
    char identifier[256] = {};   // email
    char apiKey[256] = {};
    char apiPassword[256] = {};

    // Session tokens (from POST /session response headers)
    std::string cst;
    std::string xsec;
    std::string accountId;       // currentAccountId
    std::string accountCurrency;

    // Account snapshot
    double balance = 0.0;
    double available = 0.0;
    double profitLoss = 0.0;
    double deposit = 0.0;

    // Persistent WinHTTP session handle
    HINTERNET hSession = NULL;

    // Critical sections
    CRITICAL_SECTION csState;
    CRITICAL_SECTION csLog;

    // Markets (epic -> info)
    std::map<std::string, MarketInfo> markets;

    // Trades (zorroId -> info)
    std::map<int, TradeInfo> trades;
    int nextZorroId = 2;  // MUST start at 2! BrokerBuy2 return 0=rejected, 1=unfilled

    // BrokerCommand state
    std::string currentSymbol;
    int orderType = 0;
    double limitPrice = 0.0;
    double amountPerLot = 1.0;   // SET_AMOUNT: broker size per 1 Zorro lot
    int diagLevel = 0;
    int waitTimeMs = 30000;

    // Timing / rate limiting
    ULONGLONG lastAuthRequestMs = 0;  // last authenticated request (session keep-alive)
    ULONGLONG lastOrderMs = 0;        // position/order rate limit: 1 per 0.1s
    ULONGLONG lastRequestMs = 0;      // general rate limit: 10/s

    // Paths
    char dllDir[MAX_PATH] = {};
    char logPath[MAX_PATH] = {};
};

extern State G;

// Constants
constexpr int PLUGIN_TYPE = 2;
constexpr const char* PLUGIN_NAME = "CapitalCom";
constexpr const char* PLUGIN_VERSION = "1.1.1";
constexpr const wchar_t* HOST_DEMO = L"demo-api-capital.backend-capital.com";
constexpr const wchar_t* HOST_LIVE = L"api-capital.backend-capital.com";
constexpr ULONGLONG KEEPALIVE_MS = 240000;      // ping if idle > 4 min (session dies at 10)
constexpr ULONGLONG ORDER_GAP_MS = 150;         // API: 1 order per 0.1s
constexpr ULONGLONG REQUEST_GAP_MS = 105;       // API: 10 req/s

typedef double DATE;

// T6 tick/bar struct (Zorro official format)
// CRITICAL: fields are FLOAT not double, and order is High,Low,Open,Close!
#pragma pack(push, 4)
typedef struct T6 {
    DATE  time;            // GMT timestamp of fClose (8 bytes, double)
    float fHigh, fLow;     // (f1,f2)
    float fOpen, fClose;   // (f3,f4)
    float fVal, fVol;      // spread and volume (f5,f6)
} T6;  // = 32 bytes total
#pragma pack(pop)

namespace StateInit {
    void Init();
    void Destroy();
    void Reset();
}
