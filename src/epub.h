#pragma once
#include <string>
#include <vector>

struct EpubChapter {
    std::wstring title;
    size_t textOffset = 0; // character offset inside fullText
};

// Pure C++ zero-dependency EPUB loader (built-in ZIP + RFC 1951 DEFLATE; no zlibwapi.dll needed!)
bool loadEpubFile(const std::wstring& path,
                  std::wstring& outFullText,
                  std::vector<EpubChapter>& outChapters);
