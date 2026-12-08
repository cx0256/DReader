#include "encoding.h"
#include <windows.h>

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

static bool isStrictUtf8(const uint8_t* s, size_t len) {
    size_t i = 0;
    while (i < len) {
        uint8_t b0 = s[i];
        if (b0 <= 0x7F) {
            i++;
        } else if (b0 >= 0xC2 && b0 <= 0xDF) {
            if (i + 1 >= len || (s[i + 1] & 0xC0) != 0x80) return false;
            i += 2;
        } else if (b0 == 0xE0) {
            if (i + 2 >= len || s[i + 1] < 0xA0 || s[i + 1] > 0xBF || (s[i + 2] & 0xC0) != 0x80) return false;
            i += 3;
        } else if ((b0 >= 0xE1 && b0 <= 0xEC) || (b0 >= 0xEE && b0 <= 0xEF)) {
            if (i + 2 >= len || (s[i + 1] & 0xC0) != 0x80 || (s[i + 2] & 0xC0) != 0x80) return false;
            i += 3;
        } else if (b0 == 0xED) {
            if (i + 2 >= len || s[i + 1] < 0x80 || s[i + 1] > 0x9F || (s[i + 2] & 0xC0) != 0x80) return false;
            i += 3;
        } else if (b0 == 0xF0) {
            if (i + 3 >= len || s[i + 1] < 0x90 || s[i + 1] > 0xBF ||
                (s[i + 2] & 0xC0) != 0x80 || (s[i + 3] & 0xC0) != 0x80) return false;
            i += 4;
        } else if (b0 >= 0xF1 && b0 <= 0xF3) {
            if (i + 3 >= len || (s[i + 1] & 0xC0) != 0x80 ||
                (s[i + 2] & 0xC0) != 0x80 || (s[i + 3] & 0xC0) != 0x80) return false;
            i += 4;
        } else if (b0 == 0xF4) {
            if (i + 3 >= len || s[i + 1] < 0x80 || s[i + 1] > 0x8F ||
                (s[i + 2] & 0xC0) != 0x80 || (s[i + 3] & 0xC0) != 0x80) return false;
            i += 4;
        } else {
            return false;
        }
    }
    return true;
}

bool decodeBytesToWide(const uint8_t* raw, size_t len, std::wstring& out) {
    out.clear();
    if (!raw || len == 0) return false;

    // 1. UTF-32 LE BOM: FF FE 00 00
    if (len >= 4 && raw[0] == 0xFF && raw[1] == 0xFE && raw[2] == 0x00 && raw[3] == 0x00) {
        size_t cnt = (len - 4) / 4;
        out.reserve(cnt);
        for (size_t i = 0; i < cnt; ++i) {
            const uint8_t* p = raw + 4 + i * 4;
            uint32_t cp = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
            if (cp == 0) return false;
            if (cp <= 0xFFFF) {
                out.push_back((cp >= 0xD800 && cp <= 0xDFFF) ? 0xFFFD : (wchar_t)cp);
            } else if (cp <= 0x10FFFF) {
                cp -= 0x10000;
                out.push_back((wchar_t)(0xD800 + (cp >> 10)));
                out.push_back((wchar_t)(0xDC00 + (cp & 0x3FF)));
            } else {
                out.push_back(0xFFFD);
            }
        }
        return true;
    }

    // 2. UTF-32 BE BOM: 00 00 FE FF
    if (len >= 4 && raw[0] == 0x00 && raw[1] == 0x00 && raw[2] == 0xFE && raw[3] == 0xFF) {
        size_t cnt = (len - 4) / 4;
        out.reserve(cnt);
        for (size_t i = 0; i < cnt; ++i) {
            const uint8_t* p = raw + 4 + i * 4;
            uint32_t cp = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
            if (cp == 0) return false;
            if (cp <= 0xFFFF) {
                out.push_back((cp >= 0xD800 && cp <= 0xDFFF) ? 0xFFFD : (wchar_t)cp);
            } else if (cp <= 0x10FFFF) {
                cp -= 0x10000;
                out.push_back((wchar_t)(0xD800 + (cp >> 10)));
                out.push_back((wchar_t)(0xDC00 + (cp & 0x3FF)));
            } else {
                out.push_back(0xFFFD);
            }
        }
        return true;
    }

    // 3. UTF-8 BOM: EF BB BF
    if (len >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF) {
        const uint8_t* p = raw + 3;
        size_t plen = len - 3;
        for (size_t i = 0; i < plen; ++i) if (p[i] == 0) return false;
        if (plen == 0) return true;
        int n = MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char*>(p), (int)plen, nullptr, 0);
        if (n <= 0) return false;
        out.resize((size_t)n);
        MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char*>(p), (int)plen, out.data(), n);
        return true;
    }

    // 4. UTF-16 LE BOM: FF FE
    if (len >= 2 && raw[0] == 0xFF && raw[1] == 0xFE) {
        size_t wcnt = (len - 2) / 2;
        out.resize(wcnt);
        for (size_t i = 0; i < wcnt; ++i) {
            wchar_t w = (wchar_t)((uint16_t)raw[2 + i * 2] | ((uint16_t)raw[3 + i * 2] << 8));
            if (w == 0) return false;
            out[i] = w;
        }
        return true;
    }

    // 5. UTF-16 BE BOM: FE FF
    if (len >= 2 && raw[0] == 0xFE && raw[1] == 0xFF) {
        size_t wcnt = (len - 2) / 2;
        out.resize(wcnt);
        for (size_t i = 0; i < wcnt; ++i) {
            wchar_t w = (wchar_t)(((uint16_t)raw[2 + i * 2] << 8) | (uint16_t)raw[3 + i * 2]);
            if (w == 0) return false;
            out[i] = w;
        }
        return true;
    }

    // 6. No BOM: reject files with unexpected NUL bytes (binary / BOM-less UTF-16)
    for (size_t i = 0; i < len; ++i) {
        if (raw[i] == 0) return false;
    }

    // 7. Strict UTF-8 (no BOM)
    if (isStrictUtf8(raw, len)) {
        int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                    reinterpret_cast<const char*>(raw), (int)len, nullptr, 0);
        if (n > 0) {
            out.resize((size_t)n);
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                reinterpret_cast<const char*>(raw), (int)len, out.data(), n);
            return true;
        }
    }

    // 8. GB18030 (superset of GBK), strict then tolerant, then CP936
    const UINT cps[4]    = { 54936, 54936, 936, 936 };
    const DWORD flags[4] = { MB_ERR_INVALID_CHARS, 0, MB_ERR_INVALID_CHARS, 0 };
    for (int k = 0; k < 4; ++k) {
        int n = MultiByteToWideChar(cps[k], flags[k],
                                    reinterpret_cast<const char*>(raw), (int)len, nullptr, 0);
        if (n > 0) {
            out.resize((size_t)n);
            MultiByteToWideChar(cps[k], flags[k],
                                reinterpret_cast<const char*>(raw), (int)len, out.data(), n);
            return true;
        }
    }
    return false;
}

std::wstring normalizeNovelText(const std::wstring& src, bool collapseBlanks) {
    std::wstring out;
    out.reserve(src.size());
    bool prevEol = collapseBlanks;
    for (size_t i = 0; i < src.size(); ++i) {
        wchar_t c = src[i];
        if (c == 0 || c == 0xFEFF) continue;
        if (c == 0x00A0) c = L' ';
        if (c == L'\r') {
            if (i + 1 < src.size() && src[i + 1] == L'\n') ++i;
            if (!collapseBlanks || !prevEol) {
                out.push_back(L'\n');
                prevEol = true;
            }
        } else if (c == L'\n') {
            if (!collapseBlanks || !prevEol) {
                out.push_back(L'\n');
                prevEol = true;
            }
        } else {
            out.push_back(c);
            prevEol = false;
        }
    }
    return out;
}
