#pragma once
#include <windows.h>
#include "book.h"
#include "bookmark.h"
#include <vector>

struct DrawerBmRef {
    size_t bookIdx = 0;
    int entryIdx = -1; // -1 = book header row, >=0 = specific bookmark entry
};

// Popup drawer opened by the top-left "≡" button or History Bookmark hotkey.
// Shows two tabs: [小说目录] and [历史书签], with double-click jump/open & right-click delete.
class DrawerPopup {
public:
    bool create(HWND owner, HINSTANCE hInst);
    void toggle(int x, int y, int initialTab, const Book& book, const BookmarkStore& bm);
    void show(int x, int y, int tab, const Book& book, const BookmarkStore& bm);
    void hide();
    bool isVisible() const;
    HWND hwnd() const { return m_hwnd; }

    // Used by MainWindow after WM_APP_DRAWER_OPEN_BM / DEL_BM
    bool getBmRef(int listIdx, DrawerBmRef& out) const;

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT handleMsg(UINT msg, WPARAM wp, LPARAM lp);
    void switchTab(int tab);
    void populateList();

    HWND m_hwnd = nullptr;
    HWND m_owner = nullptr;
    HWND m_btnChap = nullptr;
    HWND m_btnBm = nullptr;
    HWND m_list = nullptr;
    HFONT m_font = nullptr;
    int m_tab = 0; // 0 = chapters, 1 = bookmarks

    const Book* m_book = nullptr;
    const BookmarkStore* m_bm = nullptr;
    std::vector<DrawerBmRef> m_bmRefs;
};
