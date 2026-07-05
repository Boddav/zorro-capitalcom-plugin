#pragma once
#include <string>

namespace Logger {
    void Init(const char* dllDir);
    void Log(const char* fmt, ...);          // always to file
    void LogDiag(const char* fmt, ...);      // file + BrokerMessage if diagLevel > 0
    void ToZorro(const char* fmt, ...);      // BrokerMessage + file
}
