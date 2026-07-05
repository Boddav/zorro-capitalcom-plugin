#pragma once

namespace Trading {
    // DO_CANCEL: cancel a pending working order by Zorro trade id.
    // Returns 1 on success, 0 if not found / not pending / failed.
    int CancelPending(int tradeId);
}
