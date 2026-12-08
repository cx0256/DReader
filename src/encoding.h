#pragma once
#include <string>
#include <cstdint>

// Convert UTF-8 <-> UTF-16
std::wstring utf8ToWide(const std::string& s);
std::string  wideToUtf8(const std::wstring& w);

// Auto-detect encoding (UTF-32 LE/BE BOM, UTF-8 BOM, UTF-16 LE/BE BOM, strict UTF-8, GB18030/GBK)
// and decode to UTF-16. Rejects binary files with unexpected NUL bytes.
bool decodeBytesToWide(const uint8_t* raw, size_t len, std::wstring& out);

// Normalize \r\n, \r, \n -> \n, strip BOM/NUL, and collapse consecutive blank lines
std::wstring normalizeNovelText(const std::wstring& src, bool collapseBlanks = true);
