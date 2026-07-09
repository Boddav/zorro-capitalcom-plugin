#pragma once

namespace Trading {
    // DO_CANCEL: cancel a pending working order by Zorro trade id.
    // Returns 1 on success, 0 if not found / not pending / failed.
    int CancelPending(int tradeId);

    // Trade-map persistence: Zorro resumes trades after a restart by their
    // saved trade IDs, so the zorroId <-> dealId mapping must survive too.
    // Saved to Plugin\CapitalCom_trades_<accountId>.csv on every change,
    // loaded + validated against server positions at login.
    void SaveTrades();
    void LoadTrades();
}
