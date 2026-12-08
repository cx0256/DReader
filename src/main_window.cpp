#include "main_window.h"
#include "storage.h"
#include "dialogs.h"
#include "../res/resource.h"
#include <shellapi.h>
#include <commdlg.h>
#include <algorithm>
#include <cmath>

MainWindow* MainWindow::s_instance = nullptr;
HHOOK MainWindow::s_mouseHook = nullptr;

static const wchar_t* MAIN_WND_CLASS = L"DReader";
static constexpr int TOP_BAR_H = 26;
static constexpr int PAD_X = 10;
static constexpr int PAD_BOTTOM = 8;

bool MainWindow::create(HINSTANCE hInst, const std::wstring& initialFile) {
    m_hInst = hInst;
    s_instance = this;

    // Load single-file embedded state (zero external files created!)
    m_cfg.resetDefaults();
    SingleFileStorage::loadState(m_cfg, m_bookmarks);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr; // double-buffered WM_PAINT
    wc.lpszClassName = MAIN_WND_CLASS;
    RegisterClassExW(&wc);

    int w = std::clamp(m_cfg.windowWidth, 240, 3840);
    int h = std::clamp(m_cfg.windowHeight, 70, 2160);
    int x = m_cfg.windowX;
    int y = m_cfg.windowY;

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    if (x == CW_USEDEFAULT || y == CW_USEDEFAULT ||
        x < wa.left - w + 40 || x > wa.right - 40 ||
        y < wa.top - h + 40 || y > wa.bottom - 40) {
        x = wa.left + (wa.right - wa.left - w) / 2;
        y = wa.bottom - h - 48;
    }

    DWORD exStyle = WS_EX_LAYERED | WS_EX_ACCEPTFILES;
    if (m_cfg.topMost) exStyle |= WS_EX_TOPMOST;
    exStyle |= m_cfg.hideTaskbarIcon ? WS_EX_TOOLWINDOW : WS_EX_APPWINDOW;

    m_hwnd = CreateWindowExW(
        exStyle, MAIN_WND_CLASS, L"DReader",
        WS_POPUP | WS_CLIPCHILDREN,
        x, y, w, h,
        nullptr, nullptr, hInst, this);
    if (!m_hwnd) return false;

    m_drawer.create(m_hwnd, hInst);
    rebuildFonts();
    applyWindowStyleAndLayer();
    registerAllHotkeys();
    installMouseHook();
    SetTimer(m_hwnd, TIMER_MOUSE_HIDE, 120, nullptr);

    ShowWindow(m_hwnd, SW_SHOW);
    UpdateWindow(m_hwnd);

    // Open initial CLI file, or auto-open last read book if enabled
    if (!initialFile.empty()) {
        openBook(initialFile, -1.0, true);
    } else if (m_cfg.autoOpen && !m_bookmarks.books.empty()) {
        const auto& last = m_bookmarks.books[0];
        if (GetFileAttributesW(last.path.c_str()) != INVALID_FILE_ATTRIBUTES) {
            openBook(last.path, -1.0, false);
        }
    }

    return true;
}

COLORREF MainWindow::effectiveBgColor() const {
    if (m_cfg.useCustomBg) return m_cfg.customBgColor;
    return RGB(0x30, 0x35, 0x36); // classic dark charcoal (0x363530)
}

COLORREF MainWindow::effectiveColorKey() const {
    // Pick a chroma key guaranteed not to collide with fontColor
    COLORREF key = RGB(0x01, 0x02, 0x03);
    if (m_cfg.fontColor == key) key = RGB(0x02, 0x03, 0x04);
    return key;
}

void MainWindow::rebuildFonts() {
    if (m_textFont)  { DeleteObject(m_textFont);  m_textFont = nullptr; }
    if (m_titleFont) { DeleteObject(m_titleFont); m_titleFont = nullptr; }

    HDC hdc = GetDC(m_hwnd);
    int dpiY = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
    if (hdc) ReleaseDC(m_hwnd, hdc);

    int pxH = -MulDiv(std::clamp(m_cfg.fontSize, 6, 48), dpiY, 72);
    // Avoid ClearType color fringes around transparent chroma key!
    DWORD quality = m_cfg.transparentMode ? NONANTIALIASED_QUALITY : CLEARTYPE_QUALITY;

    m_textFont = CreateFontW(pxH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             quality, DEFAULT_PITCH | FF_DONTCARE, m_cfg.fontName.c_str());

    int titleH = -MulDiv(9, dpiY, 72);
    m_titleFont = CreateFontW(titleH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              quality, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
}

void MainWindow::applyWindowStyleAndLayer() {
    if (!m_hwnd) return;

    // Taskbar icon visibility requires updating WS_EX_TOOLWINDOW/WS_EX_APPWINDOW
    LONG_PTR ex = GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE);
    LONG_PTR newEx = (ex | WS_EX_LAYERED | WS_EX_ACCEPTFILES) & ~(LONG_PTR)(WS_EX_TOOLWINDOW | WS_EX_APPWINDOW);
    newEx |= m_cfg.hideTaskbarIcon ? WS_EX_TOOLWINDOW : WS_EX_APPWINDOW;
    if (newEx != ex) {
        bool wasVis = IsWindowVisible(m_hwnd) != FALSE;
        if (wasVis) ShowWindow(m_hwnd, SW_HIDE);
        SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, newEx);
        if (wasVis && !m_bossHidden) ShowWindow(m_hwnd, SW_SHOW);
    }

    SetWindowPos(m_hwnd, m_cfg.topMost ? HWND_TOPMOST : HWND_NOTOPMOST,
                 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    BYTE alpha = 255;
    if (m_mouseHiddenNow && m_cfg.mouseHide && !m_inModalOrMenu && !m_drawer.isVisible()) {
        alpha = 0;
    } else if (m_dimmed) {
        alpha = 125;
    }

    if (m_cfg.transparentMode) {
        SetLayeredWindowAttributes(m_hwnd, effectiveColorKey(), alpha, LWA_COLORKEY | LWA_ALPHA);
    } else {
        SetLayeredWindowAttributes(m_hwnd, 0, alpha, LWA_ALPHA);
    }
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void MainWindow::registerAllHotkeys() {
    unregisterAllHotkeys();
    auto reg = [&](int id, const HotkeySpec& hk) {
        if (hk.vk != 0) RegisterHotKey(m_hwnd, id, hk.toWin32Mod(), hk.vk);
    };
    reg(HK_PREV_PAGE,        m_cfg.hkPrevPage);
    reg(HK_NEXT_PAGE,        m_cfg.hkNextPage);
    reg(HK_BOSS_KEY,         m_cfg.hkBossKey);
    reg(HK_DIM_TEXT,         m_cfg.hkDimText);
    reg(HK_ADD_BOOKMARK,     m_cfg.hkAddBm);
    reg(HK_HISTORY_BOOKMARK, m_cfg.hkHistoryBm);
}

void MainWindow::unregisterAllHotkeys() {
    if (!m_hwnd) return;
    int ids[] = { HK_PREV_PAGE, HK_NEXT_PAGE, HK_BOSS_KEY, HK_DIM_TEXT, HK_ADD_BOOKMARK, HK_HISTORY_BOOKMARK };
    for (int id : ids) UnregisterHotKey(m_hwnd, id);
}

void MainWindow::installMouseHook() {
    uninstallMouseHook();
    s_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, m_hInst, 0);
}

void MainWindow::uninstallMouseHook() {
    if (s_mouseHook) {
        UnhookWindowsHookEx(s_mouseHook);
        s_mouseHook = nullptr;
    }
}

LRESULT CALLBACK MainWindow::LowLevelMouseProc(int nCode, WPARAM wp, LPARAM lp) {
    if (nCode == HC_ACTION && s_instance && s_instance->m_hwnd) {
        auto* ms = reinterpret_cast<MSLLHOOKSTRUCT*>(lp);
        if (wp == WM_MBUTTONDOWN && s_instance->m_cfg.middleMouseBoss) {
            PostMessageW(s_instance->m_hwnd, WM_APP_BOSS_TOGGLE, 0, 0);
        } else if (wp == WM_MOUSEWHEEL && !s_instance->m_bossHidden && !s_instance->m_inModalOrMenu) {
            HWND fg = GetForegroundWindow();
            if (fg == s_instance->m_hwnd && !s_instance->m_drawer.isVisible()) {
                short delta = (short)HIWORD(ms->mouseData);
                PostMessageW(s_instance->m_hwnd, WM_APP_WHEEL_PAGE, (WPARAM)(delta > 0 ? -1 : 1), 0);
            }
        }
    }
    return CallNextHookEx(s_mouseHook, nCode, wp, lp);
}

RECT MainWindow::getTextContentRect() const {
    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    int top = m_cfg.showTitleBar ? (TOP_BAR_H + 2) : 6;
    RECT tr{ PAD_X, top, std::max<int>(PAD_X + 60, rc.right - PAD_X), std::max<int>(top + 20, rc.bottom - PAD_BOTTOM) };
    return tr;
}

void MainWindow::repaginatePreservingProgress() {
    if (m_book.fullText.empty()) return;
    double pct = m_book.isLoaded() ? m_book.currentPercent() : 0.0;
    RECT tr = getTextContentRect();
    HDC hdc = GetDC(m_hwnd);
    if (hdc) {
        m_book.paginate(hdc, m_textFont, tr.right - tr.left, tr.bottom - tr.top);
        ReleaseDC(m_hwnd, hdc);
    }
    if (pct > 0.0) m_book.currentPage = m_book.pageForPercent(pct);
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void MainWindow::saveCurrentBookProgress(bool isAuto) {
    if (!m_book.isLoaded()) return;
    m_bookmarks.upsertBookmark(m_book.filePath, m_book.currentPercent(), isAuto);
    m_stateDirty = true;
    SingleFileStorage::saveLiveMirror(m_cfg, m_bookmarks);
}

bool MainWindow::openBook(const std::wstring& path, double overridePercent, bool showError) {
    if (path.empty()) return false;

    // Normalize full path
    wchar_t fullBuf[MAX_PATH * 4]{};
    std::wstring fullPath = path;
    if (GetFullPathNameW(path.c_str(), (DWORD)std::size(fullBuf), fullBuf, nullptr) > 0) {
        fullPath = fullBuf;
    }

    // Save previous book's reading position before switching
    if (m_book.isLoaded() && !BookmarkStore::pathEquals(m_book.filePath, fullPath)) {
        saveCurrentBookProgress(true);
    }

    Book nextBook;
    if (!nextBook.loadFromFile(fullPath)) {
        if (showError) {
            m_inModalOrMenu = true;
            MessageBoxW(m_hwnd, L"载入小说失败！请确认文件为有效的 TXT 或 EPUB 文件。", L"Error", MB_OK | MB_ICONERROR);
            m_inModalOrMenu = false;
        }
        return false;
    }

    RECT tr = getTextContentRect();
    HDC hdc = GetDC(m_hwnd);
    if (hdc) {
        nextBook.paginate(hdc, m_textFont, tr.right - tr.left, tr.bottom - tr.top);
        ReleaseDC(m_hwnd, hdc);
    }

    m_book = std::move(nextBook);

    // Determine target page: explicit bookmark percent > saved auto-bookmark > page 1
    double pct = (overridePercent >= 0.0) ? overridePercent : m_bookmarks.findSavedPercent(m_book.filePath);
    if (pct > 0.0) {
        m_book.currentPage = m_book.pageForPercent(pct);
    } else {
        m_book.currentPage = 1;
    }

    SetWindowTextW(m_hwnd, m_book.title.c_str());
    saveCurrentBookProgress(true);
    InvalidateRect(m_hwnd, nullptr, FALSE);
    return true;
}

void MainWindow::goToPage(int page) {
    if (!m_book.isLoaded()) return;
    int clamped = std::clamp(page, 1, m_book.totalPages);
    if (clamped != m_book.currentPage) {
        m_book.currentPage = clamped;
        m_stateDirty = true;
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void MainWindow::nextPage() {
    if (m_book.isLoaded() && m_book.currentPage < m_book.totalPages) {
        goToPage(m_book.currentPage + 1);
    }
}

void MainWindow::prevPage() {
    if (m_book.isLoaded() && m_book.currentPage > 1) {
        goToPage(m_book.currentPage - 1);
    }
}

void MainWindow::toggleBossHide() {
    m_bossHidden = !m_bossHidden;
    if (m_bossHidden) {
        m_drawer.hide();
        ShowWindow(m_hwnd, SW_HIDE);
    } else {
        m_mouseHiddenNow = false;
        ShowWindow(m_hwnd, SW_SHOW);
        applyWindowStyleAndLayer();
        SetForegroundWindow(m_hwnd);
    }
}

void MainWindow::toggleDimText() {
    m_dimmed = !m_dimmed;
    applyWindowStyleAndLayer();
}

void MainWindow::toggleTransparent() {
    m_cfg.transparentMode = !m_cfg.transparentMode;
    m_stateDirty = true;
    rebuildFonts();
    applyWindowStyleAndLayer();
    SingleFileStorage::saveLiveMirror(m_cfg, m_bookmarks);
}

void MainWindow::toggleAutoPage() {
    if (m_autoPaging) {
        m_autoPaging = false;
        KillTimer(m_hwnd, TIMER_AUTO_PAGE);
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    if (!m_book.isLoaded()) {
        m_inModalOrMenu = true;
        MessageBoxW(m_hwnd, L"请加载小说后再使用自动阅读！", L"提示", MB_OK | MB_ICONINFORMATION);
        m_inModalOrMenu = false;
        return;
    }
    std::wstring val = std::to_wstring(m_cfg.autoPageSec);
    m_inModalOrMenu = true;
    bool ok = showInputDialog(m_hwnd, L"自动翻页设置", L"请输入自动翻页间隔，单位为秒：", val);
    m_inModalOrMenu = false;
    if (ok) {
        try {
            int sec = std::clamp(std::stoi(val), 1, 3600);
            m_cfg.autoPageSec = sec;
            m_autoPaging = true;
            m_stateDirty = true;
            SetTimer(m_hwnd, TIMER_AUTO_PAGE, (UINT)sec * 1000u, nullptr);
            InvalidateRect(m_hwnd, nullptr, FALSE);
        } catch (...) {}
    }
}

void MainWindow::showContextMenu(POINT screenPt) {
    HMENU hMain = CreatePopupMenu();
    HMENU hBm   = CreatePopupMenu();
    HMENU hSet  = CreatePopupMenu();

    AppendMenuW(hBm, MF_STRING, ID_CMD_ADD_BOOKMARK,     L"插入书签..");
    AppendMenuW(hBm, MF_STRING, ID_CMD_HISTORY_BOOKMARK, L"历史书签..");
    AppendMenuW(hBm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hBm, MF_STRING, ID_CMD_JUMP_PAGE,        L"跳转页面..");
    AppendMenuW(hBm, MF_STRING, ID_CMD_JUMP_PERCENT,     L"比率跳转..");

    AppendMenuW(hSet, MF_STRING, ID_CMD_AUTO_PAGE,
                m_autoPaging ? L"停止翻页" : L"自动翻页..");
    AppendMenuW(hSet, MF_STRING | (m_resizeMode ? MF_CHECKED : 0),
                ID_CMD_RESIZE_MODE, L"页面调整..");
    AppendMenuW(hSet, MF_STRING, ID_CMD_TOGGLE_TRANSP,
                m_cfg.transparentMode ? L"取消透明" : L"设置透明..");
    AppendMenuW(hSet, MF_STRING | (m_cfg.topMost ? MF_CHECKED : 0),
                ID_CMD_TOGGLE_TOPMOST, L"窗口置顶");
    AppendMenuW(hSet, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hSet, MF_STRING, ID_CMD_SETTINGS, L"通用设置..");

    AppendMenuW(hMain, MF_STRING, ID_CMD_OPEN_FILE, L"打开文件..");
    AppendMenuW(hMain, MF_POPUP,  (UINT_PTR)hBm,    L"书签跳转..");
    AppendMenuW(hMain, MF_STRING, ID_CMD_FIND_TEXT, L"文本查找..");
    AppendMenuW(hMain, MF_POPUP,  (UINT_PTR)hSet,   L"常规设置..");
    AppendMenuW(hMain, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMain, MF_STRING, ID_CMD_EXIT,      L"退出..");

    m_inModalOrMenu = true;
    SetForegroundWindow(m_hwnd);
    TrackPopupMenuEx(hMain, TPM_LEFTALIGN | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, m_hwnd, nullptr);
    m_inModalOrMenu = false;

    DestroyMenu(hMain);
}

void MainWindow::cmdOpenFileDialog() {
    wchar_t fileBuf[MAX_PATH * 4]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hwnd;
    ofn.lpstrFilter = L"小说文件 (*.txt;*.epub)\0*.txt;*.epub\0TXT文本 (*.txt)\0*.txt\0EPUB电子书 (*.epub)\0*.epub\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = (DWORD)std::size(fileBuf);
    ofn.lpstrTitle = L"请选择小说文件：";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    m_inModalOrMenu = true;
    BOOL ok = GetOpenFileNameW(&ofn);
    m_inModalOrMenu = false;
    if (ok && fileBuf[0]) {
        openBook(fileBuf, -1.0, true);
    }
}

void MainWindow::cmdAddBookmark() {
    if (!m_book.isLoaded()) return;
    m_inModalOrMenu = true;
    int r = MessageBoxW(m_hwnd, L"是否设置此页为书签？", L"插入书签", MB_YESNO | MB_ICONQUESTION);
    m_inModalOrMenu = false;
    if (r == IDYES) {
        saveCurrentBookProgress(false);
    }
}

void MainWindow::cmdJumpPage() {
    if (!m_book.isLoaded()) return;
    wchar_t prompt[256];
    swprintf_s(prompt, L"当前页数：%d\r\n最大页数：%d\r\n阅读进度：%.2f%%\r\n请输入欲跳至页数：",
               m_book.currentPage, m_book.totalPages, m_book.currentPercent());
    std::wstring val = std::to_wstring(m_book.currentPage);
    m_inModalOrMenu = true;
    bool ok = showInputDialog(m_hwnd, L"跳转页面", prompt, val);
    m_inModalOrMenu = false;
    if (ok) {
        try { goToPage(std::stoi(val)); } catch (...) {}
    }
}

void MainWindow::cmdJumpPercent() {
    if (!m_book.isLoaded()) return;
    wchar_t valBuf[32];
    swprintf_s(valBuf, L"%.2f", m_book.currentPercent());
    std::wstring val = valBuf;
    m_inModalOrMenu = true;
    bool ok = showInputDialog(m_hwnd, L"比率跳转", L"请输入欲跳至进度(%)，范围 0 ~ 100：", val);
    m_inModalOrMenu = false;
    if (ok) {
        try { goToPage(m_book.pageForPercent(std::stod(val))); } catch (...) {}
    }
}

void MainWindow::cmdFindText() {
    if (!m_book.isLoaded()) return;
    std::wstring val = m_lastSearch;
    m_inModalOrMenu = true;
    bool ok = showInputDialog(m_hwnd, L"文本查找", L"请输入需要查找的文本（按确定查找下一处）：", val);
    m_inModalOrMenu = false;
    if (ok && !val.empty()) {
        m_lastSearch = val;
        int target = m_book.findText(val, m_book.currentPage, true);
        if (target > 0) {
            goToPage(target);
        } else {
            m_inModalOrMenu = true;
            MessageBoxW(m_hwnd, L"未查找到指定文本。", L"文本查找", MB_OK | MB_ICONINFORMATION);
            m_inModalOrMenu = false;
        }
    }
}

void MainWindow::cmdSettings() {
    m_inModalOrMenu = true;
    bool resetAll = false;
    bool saved = showSettingsDialog(m_hwnd, m_cfg, resetAll);
    m_inModalOrMenu = false;
    if (saved) {
        m_stateDirty = true;
        if (resetAll) {
            SetWindowPos(m_hwnd, nullptr, 0, 0, m_cfg.windowWidth, m_cfg.windowHeight,
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        rebuildFonts();
        registerAllHotkeys();
        applyWindowStyleAndLayer();
        repaginatePreservingProgress();
        SingleFileStorage::saveLiveMirror(m_cfg, m_bookmarks);
    }
}

void MainWindow::drawWelcome(HDC hdc, const RECT& rc) {
    const wchar_t* lines[] = {
        L"Novel reader [DReader 单文件极简版]",
        L"一、小软特点：支持 TXT(全编码) / EPUB，绿色单文件，配置与书签内置保存",
        L"二、打开小说：鼠标右键菜单 / 直接拖入小说文件到窗口或程序图标上",
        L"三、翻页操作：左半区单击上一页、右半区单击下一页、滚轮或热键(1/2)",
        L"四、Boss 键：鼠标中键或热键(`)一键隐藏；左上角“≡”查看目录与历史书签"
    };
    int y = rc.top;
    HGDIOBJ oldF = SelectObject(hdc, m_textFont);
    TEXTMETRICW tm{};
    GetTextMetricsW(hdc, &tm);
    int lh = tm.tmHeight + 5;
    for (const wchar_t* l : lines) {
        if (y + lh > rc.bottom) break;
        RECT lr{ rc.left, y, rc.right, y + lh };
        DrawTextW(hdc, l, -1, &lr, DT_LEFT | DT_NOPREFIX | DT_SINGLELINE | DT_END_ELLIPSIS);
        y += lh;
    }
    SelectObject(hdc, oldF);
}

void MainWindow::onPaint() {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(m_hwnd, &ps);

    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    int w = std::max<int>(1, rc.right);
    int h = std::max<int>(1, rc.bottom);

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    // Fill background (chroma key in transparent mode, charcoal/custom color in opaque mode)
    COLORREF bg = m_cfg.transparentMode ? effectiveColorKey() : effectiveBgColor();
    HBRUSH hBg = CreateSolidBrush(bg);
    FillRect(memDC, &rc, hBg);
    DeleteObject(hBg);

    SetBkMode(memDC, TRANSPARENT);
    SetTextColor(memDC, m_cfg.fontColor);

    // Subtle border when in Resize Mode ("页面调整..")
    if (m_resizeMode) {
        HPEN pen = CreatePen(PS_DOT, 1, RGB(0x66, 0xCC, 0xFF));
        HGDIOBJ oldPen = SelectObject(memDC, pen);
        HGDIOBJ oldBr = SelectObject(memDC, GetStockObject(NULL_BRUSH));
        Rectangle(memDC, 0, 0, w, h);
        SelectObject(memDC, oldBr);
        SelectObject(memDC, oldPen);
        DeleteObject(pen);
    }

    // Draw top-left "≡" menu button (always subtly visible so user can open TOC/Bookmarks anytime)
    {
        HPEN pen = CreatePen(PS_SOLID, 1, m_cfg.fontColor);
        HGDIOBJ oldPen = SelectObject(memDC, pen);
        for (int i = 0; i < 3; ++i) {
            int ly = 8 + i * 4;
            MoveToEx(memDC, 8, ly, nullptr);
            LineTo(memDC, 20, ly);
        }
        SelectObject(memDC, oldPen);
        DeleteObject(pen);
    }

    // Draw slim title / progress header if enabled
    if (m_cfg.showTitleBar) {
        HGDIOBJ oldF = SelectObject(memDC, m_titleFont);
        wchar_t hdr[256];
        if (m_book.isLoaded()) {
            swprintf_s(hdr, L"%s  %d/%d (%.1f%%)%s",
                       m_book.title.c_str(), m_book.currentPage, m_book.totalPages,
                       m_book.currentPercent(),
                       m_autoPaging ? L"   [自动翻页..]" : L"");
        } else {
            wcscpy_s(hdr, L"DReader");
        }
        RECT hrc{ 28, 4, w - 10, TOP_BAR_H };
        DrawTextW(memDC, hdr, -1, &hrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(memDC, oldF);
    }

    // Draw book page lines (or welcome screen)
    RECT tr = getTextContentRect();
    if (m_book.isLoaded()) {
        std::vector<std::wstring_view> pageLines;
        m_book.getPageLines(m_book.currentPage, pageLines);
        HGDIOBJ oldF = SelectObject(memDC, m_textFont);
        int y = tr.top;
        for (const auto& sv : pageLines) {
            if (y + m_book.lineHeightPx > tr.bottom + 4) break;
            if (!sv.empty()) {
                ExtTextOutW(memDC, tr.left, y, ETO_CLIPPED, &tr, sv.data(), (UINT)sv.size(), nullptr);
            }
            y += m_book.lineHeightPx;
        }
        SelectObject(memDC, oldF);
    } else {
        drawWelcome(memDC, tr);
    }

    BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);

    EndPaint(m_hwnd, &ps);
}

LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = reinterpret_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->handleMsg(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT MainWindow::handleMsg(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1; // double-buffered in WM_PAINT

        case WM_PAINT:
            onPaint();
            return 0;

        case WM_NCHITTEST: {
            // Allow resizing from outer edges/corners anytime (wider grip in resize mode!)
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            RECT rc{};
            GetWindowRect(m_hwnd, &rc);
            int border = m_resizeMode ? 8 : 5;
            bool left   = (pt.x < rc.left + border);
            bool right  = (pt.x >= rc.right - border);
            bool top    = (pt.y < rc.top + border);
            bool bottom = (pt.y >= rc.bottom - border);
            if (top && left)     return HTTOPLEFT;
            if (top && right)    return HTTOPRIGHT;
            if (bottom && left)  return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left)            return HTLEFT;
            if (right)           return HTRIGHT;
            if (top)             return HTTOP;
            if (bottom)          return HTBOTTOM;
            return HTCLIENT;
        }

        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
            mmi->ptMinTrackSize.x = 240;
            mmi->ptMinTrackSize.y = 70;
            return 0;
        }

        case WM_SIZE: {
            if (wp != SIZE_MINIMIZED) {
                RECT rc{};
                GetWindowRect(m_hwnd, &rc);
                m_cfg.windowWidth  = rc.right - rc.left;
                m_cfg.windowHeight = rc.bottom - rc.top;
                m_stateDirty = true;
                repaginatePreservingProgress();
            }
            return 0;
        }

        case WM_EXITSIZEMOVE: {
            RECT rc{};
            GetWindowRect(m_hwnd, &rc);
            m_cfg.windowX = rc.left;
            m_cfg.windowY = rc.top;
            m_cfg.windowWidth = rc.right - rc.left;
            m_cfg.windowHeight = rc.bottom - rc.top;
            m_stateDirty = true;
            SingleFileStorage::saveLiveMirror(m_cfg, m_bookmarks);
            return 0;
        }

        case WM_LBUTTONDOWN: {
            int x = (short)LOWORD(lp);
            int y = (short)HIWORD(lp);
            RECT rc{};
            GetClientRect(m_hwnd, &rc);

            // Top-left "≡" icon -> toggle Chapters / Bookmarks drawer
            if (x <= 26 && y <= TOP_BAR_H) {
                RECT wrc{};
                GetWindowRect(m_hwnd, &wrc);
                m_drawer.toggle(wrc.left + 4, wrc.top + TOP_BAR_H, m_book.isLoaded() ? 0 : 1, m_book, m_bookmarks);
                return 0;
            }
            // Top bar -> drag to move window
            if (y <= TOP_BAR_H || !m_book.isLoaded()) {
                ReleaseCapture();
                SendMessageW(m_hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                return 0;
            }
            // Reading area: left half = previous page, right half = next page (exact original DReader logic!)
            if (x < rc.right / 2) prevPage();
            else nextPage();
            return 0;
        }

        case WM_RBUTTONUP: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            ClientToScreen(m_hwnd, &pt);
            showContextMenu(pt);
            return 0;
        }

        case WM_MOUSEWHEEL: {
            short delta = GET_WHEEL_DELTA_WPARAM(wp);
            if (delta > 0) prevPage();
            else if (delta < 0) nextPage();
            return 0;
        }

        case WM_KEYDOWN: {
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (ctrl && wp == 'O') { cmdOpenFileDialog(); return 0; }
            if (ctrl && wp == 'F') { cmdFindText(); return 0; }
            if (ctrl && wp == 'G') { cmdJumpPage(); return 0; }
            switch (wp) {
                case VK_LEFT:
                case VK_UP:
                case VK_PRIOR: prevPage(); return 0;
                case VK_RIGHT:
                case VK_DOWN:
                case VK_NEXT:
                case VK_SPACE: nextPage(); return 0;
                case VK_ESCAPE:
                    if (m_resizeMode) { m_resizeMode = false; InvalidateRect(m_hwnd, nullptr, FALSE); }
                    return 0;
            }
            break;
        }

        case WM_DROPFILES: {
            HDROP hDrop = (HDROP)wp;
            wchar_t path[MAX_PATH * 4]{};
            if (DragQueryFileW(hDrop, 0, path, (UINT)std::size(path)) > 0) {
                openBook(path, -1.0, true);
            }
            DragFinish(hDrop);
            return 0;
        }

        case WM_COPYDATA: {
            // Another instance forwarded a file path dragged onto DReader.exe icon!
            auto* cds = reinterpret_cast<COPYDATASTRUCT*>(lp);
            if (cds && cds->dwData == 0x44524452u && cds->lpData && cds->cbData >= sizeof(wchar_t)) {
                std::wstring path(static_cast<const wchar_t*>(cds->lpData), cds->cbData / sizeof(wchar_t));
                while (!path.empty() && path.back() == L'\0') path.pop_back();
                if (m_bossHidden) toggleBossHide();
                if (!path.empty()) openBook(path, -1.0, true);
                SetForegroundWindow(m_hwnd);
                return TRUE;
            }
            return FALSE;
        }

        case WM_HOTKEY: {
            switch ((int)wp) {
                case HK_PREV_PAGE:        prevPage(); break;
                case HK_NEXT_PAGE:        nextPage(); break;
                case HK_BOSS_KEY:         toggleBossHide(); break;
                case HK_DIM_TEXT:         toggleDimText(); break;
                case HK_ADD_BOOKMARK:     cmdAddBookmark(); break;
                case HK_HISTORY_BOOKMARK: {
                    if (m_bossHidden) toggleBossHide();
                    RECT wrc{};
                    GetWindowRect(m_hwnd, &wrc);
                    m_drawer.toggle(wrc.left + 4, wrc.top + TOP_BAR_H, 1, m_book, m_bookmarks);
                    break;
                }
            }
            return 0;
        }

        case WM_APP_BOSS_TOGGLE:
            toggleBossHide();
            return 0;

        case WM_APP_WHEEL_PAGE:
            if ((intptr_t)wp < 0) prevPage();
            else nextPage();
            return 0;

        case WM_APP_DRAWER_JUMP_CHAP: {
            size_t idx = (size_t)wp;
            if (idx < m_book.chapters.size()) {
                goToPage(m_book.chapters[idx].pageNumber);
            }
            return 0;
        }

        case WM_APP_DRAWER_OPEN_BM: {
            DrawerBmRef ref{};
            if (m_drawer.getBmRef((int)wp, ref) && ref.bookIdx < m_bookmarks.books.size()) {
                const auto& rec = m_bookmarks.books[ref.bookIdx];
                double pct = -1.0;
                if (ref.entryIdx >= 0 && (size_t)ref.entryIdx < rec.entries.size()) {
                    pct = rec.entries[(size_t)ref.entryIdx].percent;
                }
                openBook(rec.path, pct, true);
            }
            return 0;
        }

        case WM_APP_DRAWER_DEL_BM: {
            DrawerBmRef ref{};
            if (m_drawer.getBmRef((int)wp, ref)) {
                m_bookmarks.removeBookmark(ref.bookIdx, ref.entryIdx);
                m_stateDirty = true;
                SingleFileStorage::saveLiveMirror(m_cfg, m_bookmarks);
            }
            return 0;
        }

        case WM_TIMER: {
            if (wp == TIMER_MOUSE_HIDE) {
                if (m_cfg.mouseHide && !m_bossHidden && !m_inModalOrMenu && !m_drawer.isVisible()) {
                    POINT pt{};
                    RECT rc{};
                    if (GetCursorPos(&pt) && GetWindowRect(m_hwnd, &rc)) {
                        bool inside = PtInRect(&rc, pt) != FALSE;
                        bool wantHide = !inside;
                        if (wantHide != m_mouseHiddenNow) {
                            m_mouseHiddenNow = wantHide;
                            applyWindowStyleAndLayer();
                        }
                    }
                } else if (m_mouseHiddenNow) {
                    m_mouseHiddenNow = false;
                    applyWindowStyleAndLayer();
                }
                return 0;
            }
            if (wp == TIMER_AUTO_PAGE) {
                if (m_autoPaging && !m_bossHidden && m_book.isLoaded()) {
                    if (m_book.currentPage < m_book.totalPages) {
                        nextPage();
                    } else {
                        m_autoPaging = false;
                        KillTimer(m_hwnd, TIMER_AUTO_PAGE);
                        InvalidateRect(m_hwnd, nullptr, FALSE);
                    }
                }
                return 0;
            }
            break;
        }

        case WM_COMMAND: {
            switch (LOWORD(wp)) {
                case ID_CMD_OPEN_FILE:        cmdOpenFileDialog(); break;
                case ID_CMD_ADD_BOOKMARK:     cmdAddBookmark(); break;
                case ID_CMD_HISTORY_BOOKMARK: {
                    RECT wrc{};
                    GetWindowRect(m_hwnd, &wrc);
                    m_drawer.show(wrc.left + 4, wrc.top + TOP_BAR_H, 1, m_book, m_bookmarks);
                    break;
                }
                case ID_CMD_JUMP_PAGE:        cmdJumpPage(); break;
                case ID_CMD_JUMP_PERCENT:     cmdJumpPercent(); break;
                case ID_CMD_FIND_TEXT:        cmdFindText(); break;
                case ID_CMD_AUTO_PAGE:        toggleAutoPage(); break;
                case ID_CMD_RESIZE_MODE:
                    m_resizeMode = !m_resizeMode;
                    InvalidateRect(m_hwnd, nullptr, FALSE);
                    break;
                case ID_CMD_TOGGLE_TRANSP:    toggleTransparent(); break;
                case ID_CMD_TOGGLE_TOPMOST:
                    m_cfg.topMost = !m_cfg.topMost;
                    m_stateDirty = true;
                    applyWindowStyleAndLayer();
                    SingleFileStorage::saveLiveMirror(m_cfg, m_bookmarks);
                    break;
                case ID_CMD_SETTINGS:         cmdSettings(); break;
                case ID_CMD_EXIT:             DestroyWindow(m_hwnd); break;
            }
            return 0;
        }

        case WM_CLOSE:
            DestroyWindow(m_hwnd);
            return 0;

        case WM_DESTROY: {
            KillTimer(m_hwnd, TIMER_MOUSE_HIDE);
            KillTimer(m_hwnd, TIMER_AUTO_PAGE);
            unregisterAllHotkeys();
            uninstallMouseHook();

            RECT rc{};
            if (GetWindowRect(m_hwnd, &rc) && !m_bossHidden) {
                int newW = rc.right - rc.left;
                int newH = rc.bottom - rc.top;
                if (m_cfg.windowX != rc.left || m_cfg.windowY != rc.top ||
                    m_cfg.windowWidth != newW || m_cfg.windowHeight != newH) {
                    m_cfg.windowX = rc.left;
                    m_cfg.windowY = rc.top;
                    m_cfg.windowWidth = newW;
                    m_cfg.windowHeight = newH;
                    m_stateDirty = true;
                }
            }
            if (m_book.isLoaded()) {
                m_bookmarks.upsertBookmark(m_book.filePath, m_book.currentPercent(), true);
                m_stateDirty = true;
            }
            if (m_stateDirty) {
                // Commit config + bookmarks directly inside DReader.exe's trailing PE overlay!
                SingleFileStorage::commitOnExit(m_cfg, m_bookmarks);
            }

            if (m_textFont)  { DeleteObject(m_textFont);  m_textFont = nullptr; }
            if (m_titleFont) { DeleteObject(m_titleFont); m_titleFont = nullptr; }
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(m_hwnd, msg, wp, lp);
}
