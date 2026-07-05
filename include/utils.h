#pragma once
#include <string>
#include "state.h"

namespace Utils {
    std::wstring ToWide(const std::string& s);
    std::string  FromWide(const std::wstring& w);

    // OLE DATE <-> time conversions
    DATE   UnixMsToDate(long long ms);
    DATE   UnixToDate(long long sec);
    long long DateToUnix(DATE d);

    // "2022-02-24T15:59:00" (UTC) <-> DATE
    std::string DateToIso(DATE d);
    DATE IsoToDate(const std::string& iso);

    // Zorro asset name -> Capital.com epic ("EUR/USD" -> "EURUSD")
    std::string AssetToEpic(const char* asset);

    // Enforce minimum gap since *lastMs (busy sleep), then update it
    void RateLimit(ULONGLONG& lastMs, ULONGLONG gapMs);
}
