#pragma once
#include <string>
#include <vector>

struct BookmarkEntry {
    double percent = 0.0;   // 0.0 .. 100.0
    bool isAuto = true;     // true = 'A' auto bookmark, false = 'M' manual bookmark
    std::wstring timestamp; // "MM-dd HH:mm:ss"
};

struct BookRecord {
    std::wstring title;
    std::wstring path;
    std::vector<BookmarkEntry> entries;
};

class BookmarkStore {
public:
    std::vector<BookRecord> books; // Most-recently-read book at index 0

    void clear() { books.clear(); }

    // Update or add auto/manual bookmark for bookPath and move book to front (index 0)
    void upsertBookmark(const std::wstring& bookPath, double percent, bool isAuto);

    // Find saved auto-bookmark percent (or first bookmark percent) for bookPath. Returns < 0 if not found.
    double findSavedPercent(const std::wstring& bookPath) const;

    // Delete specific entry (or whole book if entryIdx < 0 or last entry removed)
    void removeBookmark(size_t bookIdx, int entryIdx);

    // Compatible with original Bookmark.lst format
    std::wstring serialize() const;
    void parse(const std::wstring& text);

    static std::wstring extractTitle(const std::wstring& path);
    static bool pathEquals(const std::wstring& a, const std::wstring& b);
};
