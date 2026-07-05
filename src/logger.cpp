#include "state.h"
#include "logger.h"
#include <cstdio>
#include <cstdarg>
#include <ctime>

namespace Logger {

static void WriteLine(const char* line) {
    CsLock lock(G.csLog);
    if (!G.logPath[0]) return;
    FILE* f = nullptr;
    if (fopen_s(&f, G.logPath, "a") == 0 && f) {
        time_t now = time(nullptr);
        struct tm tmv;
        gmtime_s(&tmv, &now);
        fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d %s\n",
                tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                tmv.tm_hour, tmv.tm_min, tmv.tm_sec, line);
        fclose(f);
    }
}

void Init(const char* dllDir) {
    sprintf_s(G.logPath, "%s\\CapitalCom_log.txt", dllDir);
}

void Log(const char* fmt, ...) {
    char buf[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    WriteLine(buf);
}

void LogDiag(const char* fmt, ...) {
    char buf[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    WriteLine(buf);
    if (G.diagLevel > 0 && BrokerMessage) BrokerMessage(buf);
}

void ToZorro(const char* fmt, ...) {
    char buf[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    WriteLine(buf);
    if (BrokerMessage) BrokerMessage(buf);
}

} // namespace Logger
