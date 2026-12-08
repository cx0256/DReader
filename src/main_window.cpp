#include "main_window.h"
#include "storage.h"
#include "dialogs.h"
#include "../res/resource.h"
#include <shellapi.h>
#include <commdlg.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

MainWindow* MainWindow::s_instance = nullptr;
HHOOK MainWindow::s_mouseHook = nullptr;
static bool s_swallowMButtonUp = false;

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

    DWORD exStyle = WS_EX_LAYERED | WS_EX_ACCEPTFILES | WS_EX_TOOLWINDOW;
    if (m_cfg.topMost) exStyle |= WS_EX_TOPMOST;

    m_msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    m_trayIcon = static_cast<HICON>(LoadImageW(
        hInst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));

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
    renderLayered();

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

BYTE MainWindow::effectiveAlpha() const {
    if (m_mouseHiddenNow && m_cfg.mouseHide && !m_inModalOrMenu && !m_drawer.isVisible()) {
        return 0;
    }
    int userAlpha = std::clamp(m_cfg.textOpacity, 15, 100) * 255 / 100;
    if (m_cfg.dimmed) {
        return (BYTE)std::max(38, userAlpha * 45 / 100);
    }
    return (BYTE)std::clamp(userAlpha, 38, 255);
}

void MainWindow::rebuildFonts() {
    if (m_textFont)  { DeleteObject(m_textFont);  m_textFont = nullptr; }
    if (m_titleFont) { DeleteObject(m_titleFont); m_titleFont = nullptr; }

    HDC hdc = GetDC(m_hwnd);
    int dpiY = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
    if (hdc) ReleaseDC(m_hwnd, hdc);

    int pxH = -MulDiv(std::clamp(m_cfg.fontSize, 6, 48), dpiY, 72);
    // Transparent mode uses 32-bit ARGB UpdateLayeredWindow + grayscale ANTIALIASED_QUALITY
    // for crisp, smooth anti-aliased glyphs with zero chroma-key fringes!
    DWORD quality = m_cfg.transparentMode ? ANTIALIASED_QUALITY : CLEARTYPE_QUALITY;

    m_textFont = CreateFontW(pxH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             quality, DEFAULT_PITCH | FF_DONTCARE, m_cfg.fontName.c_str());

    int titleH = -MulDiv(9, dpiY, 72);
    m_titleFont = CreateFontW(titleH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              quality, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
}

void MainWindow::updateTrayIcon(bool removeOnly) {
    if (!m_hwnd) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = m_hwnd;
    nid.uID = 1;

    bool wantTray = !removeOnly && !m_cfg.hideTaskbarIcon;
    if (!wantTray) {
        if (m_trayIconAdded) {
            Shell_NotifyIconW(NIM_DELETE, &nid);
            m_trayIconAdded = false;
        }
        return;
    }

    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY_ICON;
    nid.hIcon = m_trayIcon ? m_trayIcon : LoadIconW(m_hInst, MAKEINTRESOURCEW(IDI_APP_ICON));
    wcscpy_s(nid.szTip, L"DReader"); // neutral tooltip, never leaks book title!

    if (!m_trayIconAdded) {
        if (Shell_NotifyIconW(NIM_ADD, &nid)) {
            m_trayIconAdded = true;
        }
    } else {
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    }
}

void MainWindow::applyWindowStyleAndLayer() {
    if (!m_hwnd) return;

    // Always stay out of the active taskbar (WS_EX_TOOLWINDOW) and live quietly in the system tray!
    LONG_PTR ex = GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE);
    LONG_PTR newEx = (ex | WS_EX_LAYERED | WS_EX_ACCEPTFILES | WS_EX_TOOLWINDOW)
                   & ~(LONG_PTR)(WS_EX_APPWINDOW | WS_EX_TRANSPARENT);
    if (m_clickThrough) newEx |= WS_EX_TRANSPARENT;

    if (newEx != ex) {
        SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, newEx);
    }

    SetWindowPos(m_hwnd, m_cfg.topMost ? HWND_TOPMOST : HWND_NOTOPMOST,
                 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);

    updateTrayIcon(false);
    renderLayered();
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
    reg(HK_TOGGLE_COLOR,     m_cfg.hkToggleColor);
    reg(HK_CLICK_THROUGH,    m_cfg.hkClickThrough);
}

void MainWindow::unregisterAllHotkeys() {
    if (!m_hwnd) return;
    int ids[] = {
        HK_PREV_PAGE, HK_NEXT_PAGE, HK_BOSS_KEY, HK_DIM_TEXT,
        HK_ADD_BOOKMARK, HK_HISTORY_BOOKMARK, HK_TOGGLE_COLOR, HK_CLICK_THROUGH
    };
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
            s_swallowMButtonUp = true;
            PostMessageW(s_instance->m_hwnd, WM_APP_BOSS_TOGGLE, 0, 0);
            return 1; // Swallow middle-click so VS Code terminal / browser never gets a stray paste!
        } else if (wp == WM_MBUTTONUP && s_swallowMButtonUp) {
            s_swallowMButtonUp = false;
            return 1;
        } else if (wp == WM_MOUSEWHEEL && !s_instance->m_bossHidden && !s_instance->m_inModalOrMenu) {
            HWND fg = GetForegroundWindow();
            if (fg == s_instance->m_hwnd && !s_instance->m_drawer.isVisible()) {
                RECT wrc{};
                GetWindowRect(s_instance->m_hwnd, &wrc);
                // Only forward from LL hook when cursor is outside our window (inside already receives WM_MOUSEWHEEL)
                if (!PtInRect(&wrc, ms->pt)) {
                    short delta = (short)HIWORD(ms->mouseData);
                    PostMessageW(s_instance->m_hwnd, WM_APP_WHEEL_PAGE, (WPARAM)(delta > 0 ? -1 : 1), 0);
                }
            }
        }
    }
    return CallNextHookEx(s_mouseHook, nCode, wp, lp);
}

RECT MainWindow::getTextContentRect() const {
    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    int top = (m_cfg.showTitleBar || m_cfg.pureTextMode) ? (TOP_BAR_H + 2) : 6;
    // Keep body text strictly to the right of the left "≡" gutter (x=8..20) whenever "≡" is visible
    int left = m_cfg.pureTextMode ? PAD_X : 28;
    RECT tr{ left, top, std::max<int>(left + 60, rc.right - PAD_X), std::max<int>(top + 20, rc.bottom - PAD_BOTTOM) };
    return tr;
}

void MainWindow::repaginatePreservingProgress() {
    if (m_book.fullText.empty()) {
        renderLayered();
        return;
    }
    double pct = m_book.isLoaded() ? m_book.currentPercent() : 0.0;
    RECT tr = getTextContentRect();
    HDC hdc = GetDC(m_hwnd);
    if (hdc) {
        m_book.paginate(hdc, m_textFont, tr.right - tr.left, tr.bottom - tr.top);
        ReleaseDC(m_hwnd, hdc);
    }
    if (pct > 0.0) m_book.currentPage = m_book.pageForPercent(pct);
    renderLayered();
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
    renderLayered();
    return true;
}

void MainWindow::goToPage(int page) {
    if (!m_book.isLoaded()) return;
    int clamped = std::clamp(page, 1, m_book.totalPages);
    if (clamped != m_book.currentPage) {
        m_book.currentPage = clamped;
        m_stateDirty = true;
        renderLayered();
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
    m_cfg.dimmed = !m_cfg.dimmed;
    m_stateDirty = true;
    showToast(m_cfg.dimmed ? L"[字体变暗: 开]" : L"[字体变暗: 关]", 1000);
    SingleFileStorage::saveLiveMirror(m_cfg, m_bookmarks);
}

void MainWindow::toggleTransparent() {
    m_cfg.transparentMode = !m_cfg.transparentMode;
    m_stateDirty = true;
    rebuildFonts();
    applyWindowStyleAndLayer();
    SingleFileStorage::saveLiveMirror(m_cfg, m_bookmarks);
}

void MainWindow::showToast(const std::wstring& msg, DWORD durationMs) {
    m_toastText = msg;
    m_toastUntilTick = GetTickCount64() + durationMs;
    renderLayered();
}

void MainWindow::toggleFontColorScheme() {
    m_cfg.useAltFontColor = !m_cfg.useAltFontColor;
    m_stateDirty = true;
    showToast(m_cfg.useAltFontColor ? L"[字色: 备选(浅底适配)]" : L"[字色: 主色(深底适配)]", 1300);
    SingleFileStorage::saveLiveMirror(m_cfg, m_bookmarks);
}

void MainWindow::toggleClickThrough() {
    m_clickThrough = !m_clickThrough;
    if (m_clickThrough) {
        m_drawer.hide();
        m_resizeMode = false;
        m_hoverTopBar = false;
        std::wstring hk = m_cfg.hkClickThrough.formatDisplay();
        m_toastText = L"[鼠标穿透已开启 · 按 " + hk + L" 恢复]";
        m_toastUntilTick = GetTickCount64() + 2200;
    } else {
        m_toastText = L"[已关闭鼠标穿透]";
        m_toastUntilTick = GetTickCount64() + 1200;
    }
    applyWindowStyleAndLayer();
}

void MainWindow::togglePureTextMode() {
    m_cfg.pureTextMode = !m_cfg.pureTextMode;
    m_hoverTopBar = false;
    m_stateDirty = true;
    repaginatePreservingProgress();
    showToast(m_cfg.pureTextMode ? L"[纯字无干扰模式 · 悬停顶部显示菜单]" : L"[常规标题栏模式]", 1800);
    SingleFileStorage::saveLiveMirror(m_cfg, m_bookmarks);
}

void MainWindow::toggleTextShadow() {
    m_cfg.textShadow = !m_cfg.textShadow;
    m_stateDirty = true;
    showToast(m_cfg.textShadow ? L"[透明文字阴影: 开]" : L"[透明文字阴影: 关]", 1200);
    SingleFileStorage::saveLiveMirror(m_cfg, m_bookmarks);
}

void MainWindow::adjustOpacity(int deltaPct) {
    int next = std::clamp(m_cfg.textOpacity + deltaPct, 15, 100);
    if (next == m_cfg.textOpacity && !m_cfg.dimmed) {
        wchar_t buf[64];
        swprintf_s(buf, L"[文字不透明度: %d%%]", m_cfg.textOpacity);
        showToast(buf, 1100);
        return;
    }
    m_cfg.dimmed = false;
    m_cfg.textOpacity = next;
    m_stateDirty = true;
    wchar_t buf[64];
    swprintf_s(buf, L"[文字不透明度: %d%%]", m_cfg.textOpacity);
    showToast(buf, 1200);
    SingleFileStorage::saveLiveMirror(m_cfg, m_bookmarks);
}

void MainWindow::toggleAutoPage() {
    if (m_autoPaging) {
        m_autoPaging = false;
        KillTimer(m_hwnd, TIMER_AUTO_PAGE);
        renderLayered();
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
            renderLayered();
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

    std::wstring colorLbl = L"切换深浅字色 (" + m_cfg.hkToggleColor.formatDisplay() + L")";
    std::wstring clickLbl = L"鼠标穿透模式 (" + m_cfg.hkClickThrough.formatDisplay() + L")";
    wchar_t opUpLbl[64], opDnLbl[64];
    swprintf_s(opUpLbl, L"调高不透明度 +10%% (当前 %d%%)", m_cfg.textOpacity);
    swprintf_s(opDnLbl, L"调低不透明度 -10%% (当前 %d%%)", m_cfg.textOpacity);

    AppendMenuW(hSet, MF_STRING | (m_cfg.useAltFontColor ? MF_CHECKED : 0), ID_CMD_TOGGLE_COLOR, colorLbl.c_str());
    AppendMenuW(hSet, MF_STRING | (m_clickThrough ? MF_CHECKED : 0),        ID_CMD_TOGGLE_CLICKTHRU, clickLbl.c_str());
    AppendMenuW(hSet, MF_STRING | (m_cfg.pureTextMode ? MF_CHECKED : 0),    ID_CMD_TOGGLE_PURETEXT, L"纯字无干扰模式");
    AppendMenuW(hSet, MF_STRING | (m_cfg.textShadow ? MF_CHECKED : 0),      ID_CMD_TOGGLE_SHADOW, L"透明文字阴影");
    AppendMenuW(hSet, MF_STRING, ID_CMD_OPACITY_UP,   opUpLbl);
    AppendMenuW(hSet, MF_STRING, ID_CMD_OPACITY_DOWN, opDnLbl);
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
    PostMessageW(m_hwnd, WM_NULL, 0, 0);
    m_inModalOrMenu = false;

    DestroyMenu(hMain);
}

void MainWindow::showTrayMenu(POINT screenPt) {
    HMENU hMenu = CreatePopupMenu();
    AppendMenuW(hMenu, MF_STRING, ID_CMD_TRAY_SHOW_HIDE, m_bossHidden ? L"显示阅读窗口" : L"隐藏阅读窗口");
    if (m_clickThrough) {
        AppendMenuW(hMenu, MF_STRING, ID_CMD_TOGGLE_CLICKTHRU, L"解除鼠标穿透");
    }
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, ID_CMD_OPEN_FILE, L"打开文件..");
    AppendMenuW(hMenu, MF_STRING, ID_CMD_TOGGLE_TRANSP, m_cfg.transparentMode ? L"取消透明" : L"设置透明..");
    AppendMenuW(hMenu, MF_STRING | (m_cfg.useAltFontColor ? MF_CHECKED : 0), ID_CMD_TOGGLE_COLOR, L"切换深浅字色");
    AppendMenuW(hMenu, MF_STRING, ID_CMD_SETTINGS, L"通用设置..");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, ID_CMD_EXIT, L"退出 DReader");

    m_inModalOrMenu = true;
    SetForegroundWindow(m_hwnd);
    TrackPopupMenuEx(hMenu, TPM_RIGHTALIGN | TPM_BOTTOMALIGN | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, m_hwnd, nullptr);
    PostMessageW(m_hwnd, WM_NULL, 0, 0);
    m_inModalOrMenu = false;

    DestroyMenu(hMenu);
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
        L"三、翻页与移动：鼠标滚轮 / 热键(1/2) / 方向键翻页；左键按住窗口任意位置拖拽移动",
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

void MainWindow::drawSceneContent(HDC hdc, int w, int h, COLORREF inkColor, bool drawResizeBorder) {
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, inkColor);

    if (drawResizeBorder) {
        HPEN pen = CreatePen(PS_DOT, 1, RGB(0x66, 0xCC, 0xFF));
        HGDIOBJ oldPen = SelectObject(hdc, pen);
        HGDIOBJ oldBr = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, 0, 0, w, h);
        SelectObject(hdc, oldBr);
        SelectObject(hdc, oldPen);
        DeleteObject(pen);
    }

    bool hasToast = !m_toastText.empty();
    bool showTopControls = !m_book.isLoaded() || !m_cfg.pureTextMode || m_hoverTopBar || m_drawer.isVisible() || m_resizeMode;
    bool showHeaderText = hasToast || (m_cfg.showTitleBar && showTopControls);

    if (showTopControls) {
        HPEN pen = CreatePen(PS_SOLID, 1, inkColor);
        HGDIOBJ oldPen = SelectObject(hdc, pen);
        for (int i = 0; i < 3; ++i) {
            int ly = 8 + i * 4;
            MoveToEx(hdc, 8, ly, nullptr);
            LineTo(hdc, 20, ly);
        }
        SelectObject(hdc, oldPen);
        DeleteObject(pen);
    }

    if (showHeaderText) {
        HGDIOBJ oldF = SelectObject(hdc, m_titleFont);
        wchar_t hdr[256];
        if (hasToast) {
            wcsncpy_s(hdr, m_toastText.c_str(), _TRUNCATE);
        } else if (m_book.isLoaded()) {
            swprintf_s(hdr, L"%s  %d/%d (%.1f%%)%s",
                       m_book.title.c_str(), m_book.currentPage, m_book.totalPages,
                       m_book.currentPercent(),
                       m_autoPaging ? L"   [自动翻页..]" : L"");
        } else {
            wcscpy_s(hdr, L"DReader");
        }
        int leftX = showTopControls ? 28 : PAD_X;
        RECT hrc{ leftX, 4, w - 10, TOP_BAR_H };
        DrawTextW(hdc, hdr, -1, &hrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(hdc, oldF);
    }

    RECT tr = getTextContentRect();
    if (m_book.isLoaded()) {
        std::vector<std::wstring_view> pageLines;
        m_book.getPageLines(m_book.currentPage, pageLines);
        HGDIOBJ oldF = SelectObject(hdc, m_textFont);
        int y = tr.top;
        for (const auto& sv : pageLines) {
            if (y + m_book.lineHeightPx > tr.bottom + 4) break;
            if (!sv.empty()) {
                ExtTextOutW(hdc, tr.left, y, ETO_CLIPPED, &tr, sv.data(), (UINT)sv.size(), nullptr);
            }
            y += m_book.lineHeightPx;
        }
        SelectObject(hdc, oldF);
    } else {
        drawWelcome(hdc, tr);
    }
}

void MainWindow::renderLayered() {
    if (!m_hwnd) return;

    RECT wrc{};
    if (!GetWindowRect(m_hwnd, &wrc)) return;
    int w = std::max<int>(1, wrc.right - wrc.left);
    int h = std::max<int>(1, wrc.bottom - wrc.top);

    HDC hdcScreen = GetDC(nullptr);
    if (!hdcScreen) return;
    HDC memDC = CreateCompatibleDC(hdcScreen);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down 32-bit BGRA DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) {
        if (dib) DeleteObject(dib);
        DeleteDC(memDC);
        ReleaseDC(nullptr, hdcScreen);
        return;
    }

    HGDIOBJ oldBmp = SelectObject(memDC, dib);
    uint32_t* px = static_cast<uint32_t*>(bits);
    const size_t totalPx = static_cast<size_t>(w) * static_cast<size_t>(h);
    const BYTE effAlpha = effectiveAlpha();

    if (!m_cfg.transparentMode) {
        // Opaque mode: solid background + crisp ClearType text, full alpha = 255
        RECT rc{ 0, 0, w, h };
        HBRUSH hBg = CreateSolidBrush(effectiveBgColor());
        FillRect(memDC, &rc, hBg);
        DeleteObject(hBg);

        drawSceneContent(memDC, w, h, m_cfg.activeFontColor(), m_resizeMode);
        GdiFlush();

        for (size_t i = 0; i < totalPx; ++i) {
            px[i] |= 0xFF000000u;
        }
    } else {
        // True 32-bit premultiplied ARGB transparent mode:
        // 1. Render white text onto black DIB using grayscale ANTIALIASED_QUALITY -> exact coverage mask
        std::memset(bits, 0, totalPx * sizeof(uint32_t));
        drawSceneContent(memDC, w, h, RGB(255, 255, 255), false);
        GdiFlush();

        std::vector<uint8_t> cov(totalPx);
        for (size_t i = 0; i < totalPx; ++i) {
            cov[i] = static_cast<uint8_t>((px[i] >> 16) & 0xFFu);
        }

        const COLORREF fc = m_cfg.activeFontColor();
        const uint32_t fgR = GetRValue(fc);
        const uint32_t fgG = GetGValue(fc);
        const uint32_t fgB = GetBValue(fc);

        // Auto-contrast subtle shadow/halo: crisp dark shadow for light text, very gentle light halo for dark text
        const uint32_t lum = (77u * fgR + 150u * fgG + 29u * fgB) >> 8;
        const bool isLightText = (lum >= 110u);
        const uint32_t shVal  = isLightText ? 0u : 255u;
        const uint32_t dropWt = isLightText ? 120u : 75u;
        const uint32_t nbrWt  = isLightText ? 38u  : 26u;
        const bool useShadow = m_cfg.textShadow;
        const bool needHitSurface = !m_clickThrough && effAlpha > 0;

        for (int y = 0; y < h; ++y) {
            const size_t row = static_cast<size_t>(y) * static_cast<size_t>(w);
            for (int x = 0; x < w; ++x) {
                const size_t idx = row + static_cast<size_t>(x);
                // Apply effAlpha directly to text/shadow so the invisible 1/255 hit-test floor
                // never truncates to 0 when opacity is lowered or dimmed!
                const uint32_t fa = (static_cast<uint32_t>(cov[idx]) * effAlpha + 127u) / 255u;

                uint32_t outA = 0, outR = 0, outG = 0, outB = 0;
                if (useShadow) {
                    uint32_t drop = (x > 0 && y > 0) ? cov[idx - w - 1] : 0u;
                    uint32_t nbr = 0u;
                    if (x > 0)     nbr = std::max<uint32_t>(nbr, cov[idx - 1]);
                    if (x + 1 < w) nbr = std::max<uint32_t>(nbr, cov[idx + 1]);
                    if (y > 0)     nbr = std::max<uint32_t>(nbr, cov[idx - w]);
                    if (y + 1 < h) nbr = std::max<uint32_t>(nbr, cov[idx + w]);

                    uint32_t saRaw = std::max<uint32_t>((drop * dropWt) / 255u, (nbr * nbrWt) / 255u);
                    uint32_t sa = (saRaw * effAlpha + 127u) / 255u;
                    if (fa > 0 || sa > 0) {
                        uint32_t invFa = 255u - fa;
                        uint32_t saEff = (sa * invFa + 127u) / 255u;
                        outA = std::min<uint32_t>(255u, fa + saEff);
                        outR = (fgR * fa + shVal * saEff + 127u) / 255u;
                        outG = (fgG * fa + shVal * saEff + 127u) / 255u;
                        outB = (fgB * fa + shVal * saEff + 127u) / 255u;
                    }
                } else if (fa > 0) {
                    outA = fa;
                    outR = (fgR * fa + 127u) / 255u;
                    outG = (fgG * fa + 127u) / 255u;
                    outB = (fgB * fa + 127u) / 255u;
                }

                if (m_resizeMode) {
                    if (x == 0 || y == 0 || x == w - 1 || y == h - 1) {
                        outA = 215u; outR = 86u; outG = 172u; outB = 215u;
                    } else if (outA < 28u) {
                        uint32_t bgA = 28u;
                        uint32_t inv = 255u - outA;
                        outA = std::min<uint32_t>(255u, outA + (bgA * inv + 127u) / 255u);
                    }
                } else if (needHitSurface && outA == 0) {
                    // Guaranteed 1/255 alpha hit-test surface at ALL text opacities (15%~100%)
                    outA = 1u;
                }

                if (outR > outA) outR = outA;
                if (outG > outA) outG = outA;
                if (outB > outA) outB = outA;
                px[idx] = (outA << 24) | (outR << 16) | (outG << 8) | outB;
            }
        }
    }

    POINT ptDst{ wrc.left, wrc.top };
    SIZE  sz{ w, h };
    POINT ptSrc{ 0, 0 };
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = m_cfg.transparentMode ? (effAlpha == 0 ? 0 : 255) : effAlpha;
    bf.AlphaFormat = AC_SRC_ALPHA;

    UpdateLayeredWindow(m_hwnd, hdcScreen, &ptDst, &sz, memDC, &ptSrc, 0, &bf, ULW_ALPHA);

    SelectObject(memDC, oldBmp);
    DeleteObject(dib);
    DeleteDC(memDC);
    ReleaseDC(nullptr, hdcScreen);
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
    if (m_msgTaskbarCreated != 0 && msg == m_msgTaskbarCreated) {
        m_trayIconAdded = false;
        updateTrayIcon(false);
        return 0;
    }

    switch (msg) {
        case WM_ERASEBKGND:
            return 1; // double-buffered in WM_PAINT

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(m_hwnd, &ps);
            EndPaint(m_hwnd, &ps);
            renderLayered();
            return 0;
        }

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

        case WM_MOUSEMOVE: {
            if (m_cfg.pureTextMode && !m_bossHidden && !m_clickThrough && !m_inModalOrMenu) {
                int my = (short)HIWORD(lp);
                bool hoverTop = (my >= 0 && my <= TOP_BAR_H + 4);
                if (hoverTop != m_hoverTopBar) {
                    m_hoverTopBar = hoverTop;
                    renderLayered();
                }
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            int x = (short)LOWORD(lp);
            int y = (short)HIWORD(lp);

            // Top-left "≡" icon -> toggle Chapters / Bookmarks drawer
            if (x <= 26 && y <= TOP_BAR_H) {
                RECT wrc{};
                GetWindowRect(m_hwnd, &wrc);
                m_drawer.toggle(wrc.left + 4, wrc.top + TOP_BAR_H, m_book.isLoaded() ? 0 : 1, m_book, m_bookmarks);
                renderLayered();
                return 0;
            }
            // Left-click anywhere else drags the floating window cleanly (wheel/keys turn pages!)
            ReleaseCapture();
            SendMessageW(m_hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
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
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (ctrl) {
                if (delta > 0) adjustOpacity(+10);
                else if (delta < 0) adjustOpacity(-10);
            } else {
                if (delta > 0) prevPage();
                else if (delta < 0) nextPage();
            }
            return 0;
        }

        case WM_KEYDOWN: {
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (ctrl && wp == 'O') { cmdOpenFileDialog(); return 0; }
            if (ctrl && wp == 'F') { cmdFindText(); return 0; }
            if (ctrl && wp == 'G') { cmdJumpPage(); return 0; }
            if (ctrl && wp == VK_UP)   { adjustOpacity(+10); return 0; }
            if (ctrl && wp == VK_DOWN) { adjustOpacity(-10); return 0; }
            switch (wp) {
                case VK_LEFT:
                case VK_UP:
                case VK_PRIOR: prevPage(); return 0;
                case VK_RIGHT:
                case VK_DOWN:
                case VK_NEXT:
                case VK_SPACE: nextPage(); return 0;
                case VK_ESCAPE:
                    if (m_resizeMode) { m_resizeMode = false; renderLayered(); }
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
            // Another instance forwarded a file path dragged onto DReader.exe icon (or wake signal)!
            auto* cds = reinterpret_cast<COPYDATASTRUCT*>(lp);
            if (cds && cds->dwData == 0x44524452u && cds->lpData && cds->cbData >= sizeof(wchar_t)) {
                std::wstring path(static_cast<const wchar_t*>(cds->lpData), cds->cbData / sizeof(wchar_t));
                while (!path.empty() && path.back() == L'\0') path.pop_back();
                if (m_bossHidden) toggleBossHide();
                // Safety escape hatch: re-launching DReader.exe automatically disables click-through
                if (m_clickThrough) toggleClickThrough();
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
                    renderLayered();
                    break;
                }
                case HK_TOGGLE_COLOR:     toggleFontColorScheme(); break;
                case HK_CLICK_THROUGH:    toggleClickThrough(); break;
            }
            return 0;
        }

        case WM_APP_BOSS_TOGGLE:
            toggleBossHide();
            return 0;

        case WM_APP_WHEEL_PAGE: {
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (ctrl) {
                if ((intptr_t)wp < 0) adjustOpacity(+10);
                else adjustOpacity(-10);
            } else {
                if ((intptr_t)wp < 0) prevPage();
                else nextPage();
            }
            return 0;
        }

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
                bool needRedraw = false;
                if (m_toastUntilTick != 0 && GetTickCount64() >= m_toastUntilTick) {
                    m_toastUntilTick = 0;
                    m_toastText.clear();
                    needRedraw = true;
                }

                POINT pt{};
                RECT rc{};
                bool gotGeom = GetCursorPos(&pt) && GetWindowRect(m_hwnd, &rc);

                if (m_cfg.mouseHide && !m_bossHidden && !m_inModalOrMenu && !m_drawer.isVisible() && gotGeom) {
                    bool inside = PtInRect(&rc, pt) != FALSE;
                    bool wantHide = !inside;
                    if (wantHide != m_mouseHiddenNow) {
                        m_mouseHiddenNow = wantHide;
                        needRedraw = true;
                    }
                } else if (m_mouseHiddenNow) {
                    m_mouseHiddenNow = false;
                    needRedraw = true;
                }

                if (m_cfg.pureTextMode && !m_bossHidden && !m_clickThrough && !m_inModalOrMenu) {
                    if (gotGeom) {
                        RECT topRc{ rc.left, rc.top, rc.right, std::min<LONG>(rc.bottom, rc.top + TOP_BAR_H + 4) };
                        bool hoverTop = PtInRect(&topRc, pt) != FALSE;
                        if (hoverTop != m_hoverTopBar) {
                            m_hoverTopBar = hoverTop;
                            needRedraw = true;
                        }
                    }
                } else if (m_hoverTopBar) {
                    m_hoverTopBar = false;
                    needRedraw = true;
                }

                if (needRedraw) renderLayered();
                return 0;
            }
            if (wp == TIMER_AUTO_PAGE) {
                if (m_autoPaging && !m_bossHidden && m_book.isLoaded()) {
                    if (m_book.currentPage < m_book.totalPages) {
                        nextPage();
                    } else {
                        m_autoPaging = false;
                        KillTimer(m_hwnd, TIMER_AUTO_PAGE);
                        renderLayered();
                    }
                }
                return 0;
            }
            break;
        }

        case WM_APP_TRAY_ICON: {
            UINT ev = LOWORD(lp);
            if (ev == WM_LBUTTONUP || ev == WM_LBUTTONDBLCLK) {
                if (m_clickThrough) {
                    toggleClickThrough();
                    if (m_bossHidden) toggleBossHide();
                } else {
                    toggleBossHide();
                }
            } else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
                POINT pt{};
                GetCursorPos(&pt);
                showTrayMenu(pt);
            }
            return 0;
        }

        case WM_COMMAND: {
            switch (LOWORD(wp)) {
                case ID_CMD_TRAY_SHOW_HIDE:
                    if (m_clickThrough && m_bossHidden) toggleClickThrough();
                    toggleBossHide();
                    break;
                case ID_CMD_OPEN_FILE:        cmdOpenFileDialog(); break;
                case ID_CMD_ADD_BOOKMARK:     cmdAddBookmark(); break;
                case ID_CMD_HISTORY_BOOKMARK: {
                    RECT wrc{};
                    GetWindowRect(m_hwnd, &wrc);
                    m_drawer.show(wrc.left + 4, wrc.top + TOP_BAR_H, 1, m_book, m_bookmarks);
                    renderLayered();
                    break;
                }
                case ID_CMD_JUMP_PAGE:        cmdJumpPage(); break;
                case ID_CMD_JUMP_PERCENT:     cmdJumpPercent(); break;
                case ID_CMD_FIND_TEXT:        cmdFindText(); break;
                case ID_CMD_AUTO_PAGE:        toggleAutoPage(); break;
                case ID_CMD_RESIZE_MODE:
                    m_resizeMode = !m_resizeMode;
                    renderLayered();
                    break;
                case ID_CMD_TOGGLE_TRANSP:    toggleTransparent(); break;
                case ID_CMD_TOGGLE_TOPMOST:
                    m_cfg.topMost = !m_cfg.topMost;
                    m_stateDirty = true;
                    applyWindowStyleAndLayer();
                    SingleFileStorage::saveLiveMirror(m_cfg, m_bookmarks);
                    break;
                case ID_CMD_TOGGLE_COLOR:     toggleFontColorScheme(); break;
                case ID_CMD_TOGGLE_CLICKTHRU: toggleClickThrough(); break;
                case ID_CMD_TOGGLE_PURETEXT:  togglePureTextMode(); break;
                case ID_CMD_TOGGLE_SHADOW:    toggleTextShadow(); break;
                case ID_CMD_OPACITY_UP:       adjustOpacity(+10); break;
                case ID_CMD_OPACITY_DOWN:     adjustOpacity(-10); break;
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
            updateTrayIcon(true);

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
            if (m_trayIcon)  { DestroyIcon(m_trayIcon);   m_trayIcon = nullptr; }
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(m_hwnd, msg, wp, lp);
}
