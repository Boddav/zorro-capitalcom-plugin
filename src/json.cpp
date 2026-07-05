#include "json.h"
#include <cstdlib>
#include <cstring>

namespace Json {

// Find index just past the ':' of the first "key": occurrence, or npos
static size_t FindValueStart(const std::string& json, const char* key) {
    std::string needle = "\"";
    needle += key;
    needle += "\"";
    size_t pos = 0;
    while ((pos = json.find(needle, pos)) != std::string::npos) {
        size_t p = pos + needle.size();
        while (p < json.size() && (json[p] == ' ' || json[p] == '\t' ||
                                   json[p] == '\r' || json[p] == '\n')) p++;
        if (p < json.size() && json[p] == ':') {
            p++;
            while (p < json.size() && (json[p] == ' ' || json[p] == '\t' ||
                                       json[p] == '\r' || json[p] == '\n')) p++;
            return p;
        }
        pos += needle.size();  // was a string value, not a key - keep searching
    }
    return std::string::npos;
}

// Extract string content from position of opening quote; handles \" escapes
static std::string ExtractQuoted(const std::string& json, size_t p, size_t* endOut) {
    std::string out;
    p++;  // skip opening quote
    while (p < json.size()) {
        char c = json[p];
        if (c == '\\' && p + 1 < json.size()) {
            char n = json[p + 1];
            switch (n) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case '\\': case '"': case '/': out += n; break;
                case 'u': out += '?'; p += 4 <= json.size() - p ? 4 : 0; break;
                default: out += n; break;
            }
            p += 2;
            continue;
        }
        if (c == '"') { p++; break; }
        out += c;
        p++;
    }
    if (endOut) *endOut = p;
    return out;
}

std::string GetRaw(const std::string& json, const char* key) {
    size_t p = FindValueStart(json, key);
    if (p == std::string::npos || p >= json.size()) return "";
    char c = json[p];
    if (c == '"') {
        return ExtractQuoted(json, p, nullptr);
    }
    if (c == '{' || c == '[') {
        char open = c, close = (c == '{') ? '}' : ']';
        int depth = 0;
        bool inStr = false;
        size_t start = p;
        while (p < json.size()) {
            char d = json[p];
            if (inStr) {
                if (d == '\\') p++;
                else if (d == '"') inStr = false;
            } else {
                if (d == '"') inStr = true;
                else if (d == open) depth++;
                else if (d == close) {
                    depth--;
                    if (depth == 0) return json.substr(start, p - start + 1);
                }
            }
            p++;
        }
        return "";
    }
    // bare literal (number, true, false, null)
    size_t end = p;
    while (end < json.size() && json[end] != ',' && json[end] != '}' &&
           json[end] != ']' && json[end] != '\r' && json[end] != '\n') end++;
    std::string v = json.substr(p, end - p);
    while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
    return v;
}

std::string GetString(const std::string& json, const char* key, const char* def) {
    size_t p = FindValueStart(json, key);
    if (p == std::string::npos || p >= json.size() || json[p] != '"') return def;
    return ExtractQuoted(json, p, nullptr);
}

double GetNumber(const std::string& json, const char* key, double def) {
    std::string raw = GetRaw(json, key);
    if (raw.empty() || raw == "null") return def;
    return atof(raw.c_str());
}

bool GetBool(const std::string& json, const char* key, bool def) {
    std::string raw = GetRaw(json, key);
    if (raw.empty()) return def;
    return raw == "true";
}

bool Has(const std::string& json, const char* key) {
    return FindValueStart(json, key) != std::string::npos;
}

std::vector<std::string> ArrayElements(const std::string& arrayRaw) {
    std::vector<std::string> out;
    size_t p = 0;
    // skip to '['
    while (p < arrayRaw.size() && arrayRaw[p] != '[') p++;
    if (p >= arrayRaw.size()) return out;
    p++;
    while (p < arrayRaw.size()) {
        while (p < arrayRaw.size() && (arrayRaw[p] == ' ' || arrayRaw[p] == ',' ||
               arrayRaw[p] == '\r' || arrayRaw[p] == '\n' || arrayRaw[p] == '\t')) p++;
        if (p >= arrayRaw.size() || arrayRaw[p] == ']') break;
        char c = arrayRaw[p];
        if (c == '{' || c == '[') {
            char open = c, close = (c == '{') ? '}' : ']';
            int depth = 0;
            bool inStr = false;
            size_t start = p;
            while (p < arrayRaw.size()) {
                char d = arrayRaw[p];
                if (inStr) {
                    if (d == '\\') p++;
                    else if (d == '"') inStr = false;
                } else {
                    if (d == '"') inStr = true;
                    else if (d == open) depth++;
                    else if (d == close) {
                        depth--;
                        if (depth == 0) { p++; break; }
                    }
                }
                p++;
            }
            out.push_back(arrayRaw.substr(start, p - start));
        } else {
            // scalar element
            size_t start = p;
            bool inStr = (c == '"');
            if (inStr) p++;
            while (p < arrayRaw.size()) {
                char d = arrayRaw[p];
                if (inStr) {
                    if (d == '\\') p++;
                    else if (d == '"') { p++; break; }
                } else if (d == ',' || d == ']') break;
                p++;
            }
            out.push_back(arrayRaw.substr(start, p - start));
        }
    }
    return out;
}

std::string Escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:   out += c; break;
        }
    }
    return out;
}

} // namespace Json
