#pragma once
#include <string>
#include <vector>

// Minimal tolerant JSON field extractor.
// Capital.com responses are shallow; first-occurrence key search is sufficient
// where noted in the calling code. For nested objects use GetRaw() first to
// narrow the scope, then extract inside the sub-document.
namespace Json {
    // Raw value text for the first occurrence of "key": object/array including
    // braces, string WITHOUT quotes, or bare literal. Empty string if missing.
    std::string GetRaw(const std::string& json, const char* key);

    std::string GetString(const std::string& json, const char* key, const char* def = "");
    double      GetNumber(const std::string& json, const char* key, double def = 0.0);
    bool        GetBool(const std::string& json, const char* key, bool def = false);
    bool        Has(const std::string& json, const char* key);

    // Split a raw array ("[{...},{...}]") into top-level element strings
    std::vector<std::string> ArrayElements(const std::string& arrayRaw);

    // Escape a string for embedding in a JSON body
    std::string Escape(const std::string& s);
}
