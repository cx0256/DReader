#pragma once
#include <windows.h>
#include "config.h"
#include "bookmark.h"
#include "book.h"
#include "drawer.h"
#include <string>

class MainWindow {
public:
    bool create(HINSTANCE hInst, const std::wstring& initialFile);
    HWND hwnd() const { return m_hwnd; }

    // Open a novel file (auto-saves previous book, auto-resumes saved page unless overridePercent >= 0)
    bool openBook(const std::wstring& path, double overridePercent = -1.0, bool showError = true);

    // Public helper for testing / inspection
    const Book& book() const { return m_book; }
    const AppConfig& config() const { return m_cfg; }
    const BookmarkStore& bookmarks() const { return m_bookmarks; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wp, LPARAM lp);
    LRESULT handleMsg(UINT msg, WPARAM wp, LPARAM lp);

    void rebuildFonts();
    void applyWindowStyleAndLayer();
    void registerAllHotkeys();
    void unregisterAllHotkeys();
    void installMouseHook();
    void uninstallMouseHook();
    void repaginatePreservingProgress();

    void goToPage(int page);
    void nextPage();
    void prevPage();
    void toggleBossHide();
    void toggleDimText();
    void toggleTransparent();
    void toggleAutoPage();
    void toggleFontColorScheme();
    void toggleClickThrough();
    void togglePureTextMode();
    void toggleTextShadow();
    void adjustOpacity(int deltaPct);
    void showToast(const std::wstring& msg, DWORD durationMs = 1600);
    void showContextMenu(POINT screenPt);
    void showTrayMenu(POINT screenPt);
    void updateTrayIcon(bool removeOnly = false);

    void cmdOpenFileDialog();
    void cmdAddBookmark();
    void cmdJumpPage();
    void cmdJumpPercent();
    void cmdFindText();
    void cmdSettings();
    void saveCurrentBookProgress(bool isAuto);

    void renderLayered();
    void drawSceneContent(HDC hdc, int w, int h, COLORREF inkColor, bool drawResizeBorder);
    void drawWelcome(HDC hdc, const RECT& rc);
    RECT getTextContentRect() const;
    COLORREF effectiveBgColor() const;
    BYTE effectiveAlpha() const;

    static MainWindow* s_instance;
    static HHOOK s_mouseHook;

    HINSTANCE m_hInst = nullptr;
    HWND m_hwnd = nullptr;
    HFONT m_textFont = nullptr;
    HFONT m_titleFont = nullptr;
    DrawerPopup m_drawer;

    AppConfig m_cfg;
    BookmarkStore m_bookmarks;
    Book m_book;

    bool m_bossHidden = false;
    bool m_clickThrough = false;
    bool m_hoverTopBar = false;
    bool m_mouseHiddenNow = false;
    bool m_resizeMode = false;
    bool m_autoPaging = false;
    bool m_inModalOrMenu = false;
    bool m_stateDirty = false;
    bool m_trayIconAdded = false;
    UINT m_msgTaskbarCreated = 0;
    HICON m_trayIcon = nullptr;
    std::wstring m_toastText;
    ULONGLONG m_toastUntilTick = 0;
    std::wstring m_lastSearch;
};
