#include "state.h"

State G;

int(__cdecl* BrokerMessage)(const char* Text) = nullptr;
int(__cdecl* BrokerProgress)(intptr_t Progress) = nullptr;

namespace StateInit {

void Init() {
    InitializeCriticalSection(&G.csState);
    InitializeCriticalSection(&G.csLog);
}

void Destroy() {
    if (G.hSession) { WinHttpCloseHandle(G.hSession); G.hSession = NULL; }
    DeleteCriticalSection(&G.csState);
    DeleteCriticalSection(&G.csLog);
}

void Reset() {
    CsLock lock(G.csState);
    G.loggedIn = false;
    G.cst.clear();
    G.xsec.clear();
    G.accountId.clear();
    G.accountCurrency.clear();
    G.balance = G.available = G.profitLoss = G.deposit = 0.0;
    G.markets.clear();
    G.trades.clear();
    G.nextZorroId = 2;
    G.currentSymbol.clear();
    G.limitPrice = 0.0;
    G.amountPerLot = 1.0;
    G.lastAuthRequestMs = 0;
    G.lastOrderMs = 0;
    G.lastRequestMs = 0;
}

} // namespace StateInit
