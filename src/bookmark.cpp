#include "bookmark.h"
#include <windows.h>
#include <sstream>
#include <iomanip>
#include <algorithm>

static std::wstring nowStamp() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[32];
    wsprintfW(buf, L"%02d-%02d %02d:%02d:%02d", st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buf;
}

std::wstring BookmarkStore::extractTitle(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    std::wstring name = (slash == std::wstring::npos) ? path : path.substr(slash + 1);
    size_t dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > 0) name = name.substr(0, dot);
    // Avoid separator collision
    for (auto& ch : name) {
        if (ch == L'\r' || ch == L'\n') ch = L' ';
    }
    return name;
}

bool BookmarkStore::pathEquals(const std::wstring& a, const std::wstring& b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

void BookmarkStore::upsertBookmark(const std::wstring& bookPath, double percent, bool isAuto) {
    if (bookPath.empty()) return;
    percent = std::clamp(percent, 0.0, 100.0);

    size_t idx = books.size();
    for (size_t i = 0; i < books.size(); ++i) {
        if (pathEquals(books[i].path, bookPath)) {
            idx = i;
            break;
        }
    }

    BookRecord rec;
    if (idx < books.size()) {
        rec = std::move(books[idx]);
        books.erase(books.begin() + idx);
    } else {
        rec.title = extractTitle(bookPath);
        rec.path = bookPath;
    }

    BookmarkEntry entry;
    entry.percent = percent;
    entry.isAuto = isAuto;
    entry.timestamp = nowStamp();

    if (isAuto) {
        // Replace existing auto-bookmark (keep it at front of this book's entries)
        rec.entries.erase(
            std::remove_if(rec.entries.begin(), rec.entries.end(),
                           [](const BookmarkEntry& e) { return e.isAuto; }),
            rec.entries.end());
        rec.entries.insert(rec.entries.begin(), entry);
    } else {
        rec.entries.push_back(entry);
    }

    // Move this book to index 0 (most recently read)
    books.insert(books.begin(), std::move(rec));
}

double BookmarkStore::findSavedPercent(const std::wstring& bookPath) const {
    for (const auto& b : books) {
        if (pathEquals(b.path, bookPath)) {
            for (const auto& e : b.entries) {
                if (e.isAuto) return e.percent;
            }
            if (!b.entries.empty()) return b.entries[0].percent;
            return -1.0;
        }
    }
    return -1.0;
}

void BookmarkStore::removeBookmark(size_t bookIdx, int entryIdx) {
    if (bookIdx >= books.size()) return;
    if (entryIdx < 0) {
        books.erase(books.begin() + bookIdx);
        return;
    }
    auto& entries = books[bookIdx].entries;
    if ((size_t)entryIdx < entries.size()) {
        entries.erase(entries.begin() + entryIdx);
    }
    if (entries.empty()) {
        books.erase(books.begin() + bookIdx);
    }
}

std::wstring BookmarkStore::serialize() const {
    std::wostringstream ss;
    for (const auto& b : books) {
        ss << b.title << L"|:|" << b.path << L"\r\n";
        for (const auto& e : b.entries) {
            wchar_t pbuf[32];
            swprintf_s(pbuf, L"%.4f", e.percent);
            // Strip redundant trailing zeros (e.g. 50.0000 -> 50, 12.5000 -> 12.5)
            std::wstring ps = pbuf;
            if (ps.find(L'.') != std::wstring::npos) {
                while (!ps.empty() && ps.back() == L'0') ps.pop_back();
                if (!ps.empty() && ps.back() == L'.') ps.pop_back();
            }
            ss << L"..." << ps << L"%|:|" << (e.isAuto ? L"A " : L"M ") << e.timestamp << L"\r\n";
        }
    }
    return ss.str();
}

void BookmarkStore::parse(const std::wstring& text) {
    books.clear();
    std::wistringstream iss(text);
    std::wstring line;
    while (std::getline(iss, line)) {
        while (!line.empty() && (line.back() == L'\r' || line.back() == L'\n')) line.pop_back();
        if (line.empty()) continue;

        size_t sep = line.find(L"|:|");
        if (sep == std::wstring::npos) continue;

        if (line.size() >= 3 && line[0] == L'.' && line[1] == L'.' && line[2] == L'.') {
            if (books.empty()) continue;
            std::wstring pstr = line.substr(3, sep - 3);
            if (!pstr.empty() && pstr.back() == L'%') pstr.pop_back();
            double pct = 0.0;
            try { pct = std::stod(pstr); } catch (...) { pct = 0.0; }
            std::wstring meta = line.substr(sep + 3);
            BookmarkEntry e;
            e.percent = std::clamp(pct, 0.0, 100.0);
            if (meta.size() >= 2 && (meta[0] == L'A' || meta[0] == L'M') && meta[1] == L' ') {
                e.isAuto = (meta[0] == L'A');
                e.timestamp = meta.substr(2);
            } else {
                e.isAuto = true;
                e.timestamp = meta;
            }
            books.back().entries.push_back(std::move(e));
        } else {
            BookRecord rec;
            rec.title = line.substr(0, sep);
            rec.path = line.substr(sep + 3);
            books.push_back(std::move(rec));
        }
    }
}
