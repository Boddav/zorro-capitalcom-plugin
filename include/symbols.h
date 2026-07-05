#pragma once
#include <string>
#include "state.h"

namespace Symbols {
    // GET /api/v1/markets/{epic} -> update G.markets[epic]. Returns false on error.
    bool FetchMarket(const std::string& epic, MarketInfo& out);
    // Cached lookup; fetches if not yet loaded
    MarketInfo* GetMarket(const std::string& epic);
}
