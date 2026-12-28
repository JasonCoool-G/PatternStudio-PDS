#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace pds::io::detail {

inline std::filesystem::path utf8ToPath(const std::string& utf8) {
    return std::filesystem::path(reinterpret_cast<const char8_t*>(utf8.c_str()));
}

inline bool readFileBytes(const std::string& filePath, std::string& outBytes, std::string* outError = nullptr) {
    if (filePath.empty()) {
        if (outError) *outError = "Empty file path";
        return false;
    }
    std::error_code ec;
    const auto p = utf8ToPath(filePath);
    if (!std::filesystem::exists(p, ec) || ec) {
        if (outError) *outError = "File does not exist: " + filePath;
        return false;
    }
    const auto sz = std::filesystem::file_size(p, ec);
    if (!ec && sz > 128ull * 1024ull * 1024ull) {
        if (outError) *outError = "File exceeds 128MB safety limit";
        return false;
    }
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) {
        if (outError) *outError = "Cannot open file for reading: " + filePath;
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    outBytes = oss.str();
    return true;
}

inline bool writeFileBytes(const std::string& filePath, const std::string& data, std::string* outError = nullptr) {
    if (filePath.empty()) {
        if (outError) *outError = "Empty file path";
        return false;
    }
    const auto p = utf8ToPath(filePath);
    std::error_code ec;
    if (p.has_parent_path() && !p.parent_path().empty()) {
        std::filesystem::create_directories(p.parent_path(), ec);
    }
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        if (outError) *outError = "Cannot open file for writing: " + filePath;
        return false;
    }
    ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
    ofs.flush();
    if (!ofs.good()) {
        if (outError) *outError = "Write failed: " + filePath;
        return false;
    }
    return true;
}

inline bool isValidUtf8(const std::string& s) {
    const auto* p = reinterpret_cast<const uint8_t*>(s.data());
    const size_t n = s.size();
    size_t i = 0;
    while (i < n) {
        uint8_t c = p[i];
        if (c < 0x80) {
            ++i;
        } else if ((c & 0xE0) == 0xC0) {
            if (i + 1 >= n || (p[i + 1] & 0xC0) != 0x80 || c < 0xC2) return false;
            i += 2;
        } else if ((c & 0xF0) == 0xE0) {
            if (i + 2 >= n || (p[i + 1] & 0xC0) != 0x80 || (p[i + 2] & 0xC0) != 0x80) return false;
            i += 3;
        } else if ((c & 0xF8) == 0xF0) {
            if (i + 3 >= n || (p[i + 1] & 0xC0) != 0x80 || (p[i + 2] & 0xC0) != 0x80 || (p[i + 3] & 0xC0) != 0x80 || c > 0xF4) return false;
            i += 4;
        } else {
            return false;
        }
    }
    return true;
}

inline std::string ensureUtf8(const std::string& input) {
    // Strip UTF-8 BOM if present
    std::string s = input;
    if (s.size() >= 3 && static_cast<uint8_t>(s[0]) == 0xEF &&
        static_cast<uint8_t>(s[1]) == 0xBB && static_cast<uint8_t>(s[2]) == 0xBF) {
        s.erase(0, 3);
    }
    // Check if there are embedded NUL bytes (likely binary/UTF-16 corrupt input)
    if (isValidUtf8(s)) {
        return s;
    }
#if defined(_WIN32)
    // Try CP936 (GBK) -> UTF-16 -> UTF-8
    int wlen = MultiByteToWideChar(936, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (wlen > 0) {
        std::wstring ws(static_cast<size_t>(wlen), L'\0');
        MultiByteToWideChar(936, 0, s.data(), static_cast<int>(s.size()), ws.data(), wlen);
        int ulen = WideCharToMultiByte(CP_UTF8, 0, ws.data(), wlen, nullptr, 0, nullptr, nullptr);
        if (ulen > 0) {
            std::string out(static_cast<size_t>(ulen), '\0');
            WideCharToMultiByte(CP_UTF8, 0, ws.data(), wlen, out.data(), ulen, nullptr, nullptr);
            return out;
        }
    }
#endif
    // Fallback: strip non-ASCII invalid bytes
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if (c < 0x80) out.push_back(static_cast<char>(c));
        else out.push_back('?');
    }
    return out;
}

inline std::string trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

inline std::string toUpperAscii(std::string s) {
    for (char& c : s) {
        if (static_cast<unsigned char>(c) < 128) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
    }
    return s;
}

inline bool parseIntStrict(const std::string& s, int& out) {
    const std::string t = trim(s);
    if (t.empty()) return false;
    char* end = nullptr;
    long v = std::strtol(t.c_str(), &end, 10);
    if (end == t.c_str() || *end != '\0') return false;
    if (v < std::numeric_limits<int>::min() || v > std::numeric_limits<int>::max()) return false;
    out = static_cast<int>(v);
    return true;
}

inline bool parseDoubleFinite(const std::string& s, double& out, double maxAbs = 1e7) {
    const std::string t = trim(s);
    if (t.empty()) return false;
    char* end = nullptr;
    double v = std::strtod(t.c_str(), &end);
    if (end == t.c_str() || *end != '\0') return false;
    if (!std::isfinite(v) || std::fabs(v) > maxAbs) return false;
    out = v;
    return true;
}

inline bool isAsciiOnly(const std::string& s) {
    for (unsigned char c : s) {
        if (c >= 0x80) return false;
    }
    return true;
}

inline std::string sanitizeSingleLine(std::string s) {
    for (char& c : s) {
        if (c == '\r' || c == '\n' || c == '\t') c = ' ';
    }
    return trim(s);
}

} // namespace pds::io::detail
