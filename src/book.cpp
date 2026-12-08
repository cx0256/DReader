#include "book.h"
#include "encoding.h"
#include "epub.h"
#include "bookmark.h"
#include <algorithm>
#include <vector>

void Book::clear() {
    filePath.clear();
    title.clear();
    fullText.clear();
    chapters.clear();
    lines.clear();
    linesPerPage = 1;
    totalPages = 0;
    currentPage = 1;
}

static bool endsWithI(const std::wstring& s, const std::wstring& suffix) {
    if (s.size() < suffix.size()) return false;
    return _wcsicmp(s.c_str() + s.size() - suffix.size(), suffix.c_str()) == 0;
}

bool Book::loadFromFile(const std::wstring& path) {
    ULONGLONG t0 = GetTickCount64();
    clear();

    if (endsWithI(path, L".epub")) {
        std::vector<EpubChapter> ec;
        if (!loadEpubFile(path, fullText, ec)) return false;
        filePath = path;
        title = BookmarkStore::extractTitle(path);
        for (auto& c : ec) {
            chapters.push_back({ std::move(c.title), c.textOffset, 1 });
        }
        if (chapters.empty()) indexTxtChapters();
        loadElapsedSec = (double)(GetTickCount64() - t0) / 1000.0;
        return true;
    }

    // Binary read TXT file
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER fsz{};
    if (!GetFileSizeEx(h, &fsz) || fsz.QuadPart <= 0 || fsz.QuadPart > 256LL * 1024 * 1024) {
        CloseHandle(h);
        return false;
    }

    std::vector<uint8_t> raw((size_t)fsz.QuadPart);
    size_t gotTotal = 0;
    while (gotTotal < raw.size()) {
        DWORD want = (DWORD)std::min<size_t>(raw.size() - gotTotal, 16u * 1024u * 1024u);
        DWORD got = 0;
        if (!ReadFile(h, raw.data() + gotTotal, want, &got, nullptr) || got == 0) break;
        gotTotal += got;
    }
    CloseHandle(h);
    if (gotTotal == 0) return false;

    std::wstring decoded;
    if (!decodeBytesToWide(raw.data(), gotTotal, decoded)) return false;

    fullText = normalizeNovelText(decoded, true);
    if (fullText.empty()) fullText = L" ";

    filePath = path;
    title = BookmarkStore::extractTitle(path);
    indexTxtChapters();
    loadElapsedSec = (double)(GetTickCount64() - t0) / 1000.0;
    return true;
}

static bool isZhNumOrDigit(wchar_t c) {
    if (c >= L'0' && c <= L'9') return true;
    static const wchar_t zhNums[] = L"零一二三四五六七八九十百千万两〇壹贰叁肆伍陆柒捌玖拾佰仟";
    for (const wchar_t* p = zhNums; *p; ++p) if (c == *p) return true;
    return false;
}

static bool isChapUnit(wchar_t c) {
    static const wchar_t units[] = L"章节卷集部篇回";
    for (const wchar_t* p = units; *p; ++p) if (c == *p) return true;
    return false;
}

static bool isChapSep(wchar_t c) {
    return c == L' ' || c == L'\u3000' || c == L'、' || c == L'.' || c == L'。' ||
           c == L'：' || c == L':' || c == L'\t' || c == L'-' || c == L'—';
}

// Fast hand-crafted chapter detector (orders of magnitude faster than std::wregex on 10MB novels!)
// Pass 1: Classic "第[一二...0-9]{1,8}[章节卷集部篇回]..." (matches original DReader!)
// Pass 2: If Pass 1 found < 15 chapters, also accepts numbered headings like "1、脑子有病" / "001 章节"
void Book::indexTxtChapters() {
    chapters.clear();
    if (fullText.empty()) return;

    auto scanPass = [&](bool numberedMode) {
        size_t pos = 0;
        const size_t n = fullText.size();
        while (pos < n) {
            size_t eol = fullText.find(L'\n', pos);
            if (eol == std::wstring::npos) eol = n;
            size_t s = pos;
            while (s < eol && (fullText[s] == L' ' || fullText[s] == L'\t' || fullText[s] == L'\u3000')) ++s;
            size_t len = eol - s;

            if (len >= 3 && len <= 60) {
                bool match = false;
                if (!numberedMode) {
                    if (fullText[s] == L'第') {
                        size_t k = s + 1;
                        size_t digits = 0;
                        while (k < eol && isZhNumOrDigit(fullText[k]) && digits < 10) { ++k; ++digits; }
                        if (digits >= 1 && k < eol && isChapUnit(fullText[k])) {
                            ++k;
                            if (k == eol || isChapSep(fullText[k])) match = true;
                        }
                    } else if (len <= 12) {
                        std::wstring_view sv(fullText.data() + s, len);
                        if (sv == L"楔子" || sv == L"序章" || sv == L"序言" || sv == L"尾声" || sv == L"番外") {
                            match = true;
                        }
                    }
                } else {
                    // Numbered headings like "1、脑子有病" or "123. 标题" or "001 标题"
                    if (fullText[s] >= L'0' && fullText[s] <= L'9') {
                        size_t k = s;
                        size_t digits = 0;
                        while (k < eol && fullText[k] >= L'0' && fullText[k] <= L'9' && digits < 6) { ++k; ++digits; }
                        if (digits >= 1 && k < eol && (fullText[k] == L'、' || fullText[k] == L'.' || fullText[k] == L'．' || fullText[k] == L' ')) {
                            // Require at least 1 non-space char after separator, and don't match sentence lines ending in period/quote
                            size_t after = k + 1;
                            while (after < eol && (fullText[after] == L' ' || fullText[after] == L'\u3000')) ++after;
                            if (after < eol && (eol - after) <= 40) {
                                wchar_t last = fullText[eol - 1];
                                if (last != L'。' && last != L'”' && last != L'，') {
                                    match = true;
                                }
                            }
                        }
                    }
                }
                if (match) {
                    chapters.push_back({ fullText.substr(s, len), s, 1 });
                }
            }
            pos = (eol < n) ? (eol + 1) : n;
        }
    };

    scanPass(false);
    if (chapters.size() < 15) {
        size_t prevCnt = chapters.size();
        std::vector<ChapterItem> backup = chapters;
        chapters.clear();
        scanPass(true);
        if (chapters.size() <= prevCnt) {
            chapters = std::move(backup);
        }
    }
}

void Book::paginate(HDC hdc, HFONT hFont, int textWidthPx, int textHeightPx) {
    lines.clear();
    totalPages = 0;
    if (fullText.empty()) return;

    if (textWidthPx < 60) textWidthPx = 60;
    if (textHeightPx < 20) textHeightPx = 20;

    HGDIOBJ oldFont = SelectObject(hdc, hFont);
    TEXTMETRICW tm{};
    GetTextMetricsW(hdc, &tm);
    lineHeightPx = std::max<int>(12, (int)tm.tmHeight + (int)tm.tmExternalLeading + 4);
    linesPerPage = std::max<int>(1, textHeightPx / lineHeightPx);

    // 64K character advance-width cache (0xFFFF = uncached).
    // Makes wrapping 3.2M chars take ~40-60ms instead of 5+ seconds!
    std::vector<uint16_t> widthCache(65536, 0xFFFFu);
    auto charWidth = [&](wchar_t c) -> int {
        uint16_t w = widthCache[(uint16_t)c];
        if (w == 0xFFFFu) {
            SIZE sz{};
            GetTextExtentPoint32W(hdc, &c, 1, &sz);
            w = (uint16_t)std::clamp<long>(sz.cx, 1, 2000);
            widthCache[(uint16_t)c] = w;
        }
        return (int)w;
    };

    // Pre-estimate line count to minimize reallocations
    int avgW = std::max<int>(6, (int)tm.tmAveCharWidth);
    int approxCharsPerLine = std::max<int>(8, textWidthPx / (avgW * 2));
    lines.reserve(fullText.size() / (size_t)approxCharsPerLine + 256);

    auto isNoLineStartPunct = [](wchar_t ch) -> bool {
        static const wchar_t puncts[] = L"，。、！？；：”’）》】」』.,!?;:)]}";
        for (const wchar_t* p = puncts; *p; ++p) if (ch == *p) return true;
        return false;
    };

    const wchar_t* data = fullText.data();
    const size_t n = fullText.size();
    size_t pos = 0;

    while (pos < n) {
        size_t lineStart = pos;
        int curW = 0;
        while (pos < n) {
            wchar_t c = data[pos];
            if (c == L'\n') {
                lines.push_back({ (uint32_t)lineStart, (uint32_t)(pos - lineStart) });
                ++pos;
                lineStart = pos;
                curW = 0;
                continue;
            }
            // Handle surrogate pairs together so emoji / CJK Ext-B never splits
            bool isSurrogate = (c >= 0xD800 && c <= 0xDBFF && pos + 1 < n &&
                                data[pos + 1] >= 0xDC00 && data[pos + 1] <= 0xDFFF);
            int cw = 0;
            if (isSurrogate) {
                SIZE sz{};
                GetTextExtentPoint32W(hdc, data + pos, 2, &sz);
                cw = std::max<int>(4, (int)sz.cx);
            } else {
                cw = charWidth(c);
            }

            if (curW + cw > textWidthPx && pos > lineStart) {
                // Chinese kinsoku (避头标点): avoid leaving an orphan punctuation mark at start of next line
                if (!isSurrogate && isNoLineStartPunct(c) && (pos - lineStart) >= 2 &&
                    !(data[pos - 1] >= 0xDC00 && data[pos - 1] <= 0xDFFF)) {
                    --pos;
                    lines.push_back({ (uint32_t)lineStart, (uint32_t)(pos - lineStart) });
                    lineStart = pos;
                    curW = 0;
                    continue;
                }
                lines.push_back({ (uint32_t)lineStart, (uint32_t)(pos - lineStart) });
                lineStart = pos;
                curW = 0;
            }
            curW += cw;
            pos += isSurrogate ? 2 : 1;
        }
        if (pos > lineStart) {
            lines.push_back({ (uint32_t)lineStart, (uint32_t)(pos - lineStart) });
        }
    }

    SelectObject(hdc, oldFont);

    if (lines.empty()) lines.push_back({ 0, 0 });
    totalPages = (int)((lines.size() + (size_t)linesPerPage - 1) / (size_t)linesPerPage);
    if (totalPages < 1) totalPages = 1;
    currentPage = std::clamp(currentPage, 1, totalPages);
    updateChapterPages();
}

void Book::getPageLines(int pageNumber, std::vector<std::wstring_view>& outLines) const {
    outLines.clear();
    if (!isLoaded()) return;
    pageNumber = std::clamp(pageNumber, 1, totalPages);
    size_t startLine = (size_t)(pageNumber - 1) * (size_t)linesPerPage;
    size_t endLine = std::min(lines.size(), startLine + (size_t)linesPerPage);
    outLines.reserve(endLine - startLine);
    for (size_t i = startLine; i < endLine; ++i) {
        outLines.emplace_back(fullText.data() + lines[i].offset, lines[i].length);
    }
}

int Book::pageForCharOffset(size_t charOffset) const {
    if (lines.empty() || linesPerPage <= 0) return 1;
    auto it = std::upper_bound(lines.begin(), lines.end(), (uint32_t)charOffset,
                               [](uint32_t val, const VisualLine& vl) { return val < vl.offset; });
    size_t lineIdx = (it == lines.begin()) ? 0 : (size_t)((it - lines.begin()) - 1);
    int page = (int)(lineIdx / (size_t)linesPerPage) + 1;
    return std::clamp(page, 1, std::max(1, totalPages));
}

void Book::updateChapterPages() {
    for (auto& c : chapters) {
        c.pageNumber = pageForCharOffset(c.charOffset);
    }
}

double Book::currentPercent() const {
    if (totalPages <= 1) return 0.0;
    return (double)currentPage * 100.0 / (double)totalPages;
}

int Book::pageForPercent(double pct) const {
    if (totalPages <= 1) return 1;
    pct = std::clamp(pct, 0.0, 100.0);
    int p = (int)(pct / 100.0 * (double)totalPages + 0.5);
    return std::clamp(p, 1, totalPages);
}

int Book::findText(const std::wstring& query, int startPage, bool wrapAround) const {
    if (!isLoaded() || query.empty()) return 0;
    startPage = std::clamp(startPage, 1, totalPages);
    size_t startLine = (size_t)(startPage - 1) * (size_t)linesPerPage;
    size_t searchFrom = (startLine < lines.size()) ? lines[startLine].offset : 0;

    // Start searching after the first char of startPage so repeated "Find Next" advances
    size_t found = fullText.find(query, searchFrom);
    if (found != std::wstring::npos && pageForCharOffset(found) == startPage) {
        size_t nextTry = fullText.find(query, found + 1);
        if (nextTry != std::wstring::npos) found = nextTry;
    }
    if (found == std::wstring::npos && wrapAround && searchFrom > 0) {
        found = fullText.find(query, 0);
    }
    if (found == std::wstring::npos) return 0;
    return pageForCharOffset(found);
}
