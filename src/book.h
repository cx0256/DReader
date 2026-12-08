#pragma once
#include <windows.h>
#include <string>
#include <vector>

struct ChapterItem {
    std::wstring title;
    size_t charOffset = 0; // character offset inside Book::fullText
    int pageNumber = 1;    // 1-based page number after pagination
};

struct VisualLine {
    uint32_t offset = 0;   // start char index in Book::fullText
    uint32_t length = 0;   // number of wchar_ts on this visual line
};

class Book {
public:
    std::wstring filePath;
    std::wstring title;
    std::wstring fullText; // UTF-16 normalized with '\n' line separators
    std::vector<ChapterItem> chapters;
    std::vector<VisualLine> lines;

    int linesPerPage = 1;
    int totalPages = 0;
    int currentPage = 1; // 1-based
    int lineHeightPx = 18;
    double loadElapsedSec = 0.0;

    bool isLoaded() const { return !fullText.empty() && totalPages > 0; }
    void clear();

    // Load TXT (any encoding/line-endings) or EPUB (zero-DLL built-in ZIP/DEFLATE)
    bool loadFromFile(const std::wstring& path);

    // Ultra-fast cached-width GDI word-wrap pagination for the given pixel box and font
    void paginate(HDC hdc, HFONT hFont, int textWidthPx, int textHeightPx);

    // Get lines belonging to 1-based pageNumber
    void getPageLines(int pageNumber, std::vector<std::wstring_view>& outLines) const;

    // Map between char offset <-> 1-based page number
    int pageForCharOffset(size_t charOffset) const;
    double currentPercent() const;
    int pageForPercent(double pct) const;

    // Find next occurrence of query starting from current page; returns 1-based page or 0 if not found
    int findText(const std::wstring& query, int startPage, bool wrapAround = true) const;

private:
    void indexTxtChapters();
    void updateChapterPages();
};
