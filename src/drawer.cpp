#include "drawer.h"
#include "../res/resource.h"
#include <algorithm>

static const wchar_t* DRAWER_CLASS = L"DReaderDrawerPopup";
static constexpr int IDC_TAB_CHAP = 4001;
static constexpr int IDC_TAB_BM   = 4002;
static constexpr int IDC_LISTBOX  = 4003;

bool DrawerPopup::create(HWND owner, HINSTANCE hInst) {
    m_owner = owner;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(0x28, 0x2C, 0x30));
    wc.lpszClassName = DRAWER_CLASS;
    RegisterClassExW(&wc);

    m_font = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                         CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");

    m_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        DRAWER_CLASS, L"",
        WS_POPUP | WS_BORDER,
        0, 0, 270, 320,
        owner, nullptr, hInst, this);
    return m_hwnd != nullptr;
}

void DrawerPopup::toggle(int x, int y, int initialTab, const Book& book, const BookmarkStore& bm) {
    if (isVisible() && m_tab == initialTab) {
        hide();
    } else {
        show(x, y, initialTab, book, bm);
    }
}

void DrawerPopup::show(int x, int y, int tab, const Book& book, const BookmarkStore& bm) {
    m_book = &book;
    m_bm = &bm;
    m_tab = tab;

    // Keep popup within monitor work area
    RECT wa{};
    POINT pt{ x, y };
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    if (GetMonitorInfoW(hMon, &mi)) wa = mi.rcWork;
    else SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);

    const int w = 270, h = 320;
    if (x + w > wa.right) x = wa.right - w;
    if (y + h > wa.bottom) y = std::max<int>(wa.top, y - h - 24);
    if (x < wa.left) x = wa.left;
    if (y < wa.top) y = wa.top;

    switchTab(tab);
    SetWindowPos(m_hwnd, HWND_TOPMOST, x, y, w, h, SWP_SHOWWINDOW);
    SetForegroundWindow(m_hwnd);
    SetFocus(m_list);
}

void DrawerPopup::hide() {
    if (m_hwnd) ShowWindow(m_hwnd, SW_HIDE);
}

bool DrawerPopup::isVisible() const {
    return m_hwnd && IsWindowVisible(m_hwnd);
}

bool DrawerPopup::getBmRef(int listIdx, DrawerBmRef& out) const {
    if (listIdx < 0 || (size_t)listIdx >= m_bmRefs.size()) return false;
    out = m_bmRefs[(size_t)listIdx];
    return true;
}

void DrawerPopup::switchTab(int tab) {
    m_tab = tab;
    SetWindowTextW(m_btnChap, tab == 0 ? L"[ 小说目录 ]" : L"小说目录");
    SetWindowTextW(m_btnBm,   tab == 1 ? L"[ 历史书签 ]" : L"历史书签");
    populateList();
}

void DrawerPopup::populateList() {
    SendMessageW(m_list, LB_RESETCONTENT, 0, 0);
    m_bmRefs.clear();

    if (m_tab == 0) {
        if (!m_book || m_book->chapters.empty()) {
            SendMessageW(m_list, LB_ADDSTRING, 0, (LPARAM)L"未搜索到小说章节...");
            return;
        }
        int curSel = 0;
        for (size_t i = 0; i < m_book->chapters.size(); ++i) {
            const auto& c = m_book->chapters[i];
            SendMessageW(m_list, LB_ADDSTRING, 0, (LPARAM)c.title.c_str());
            if (c.pageNumber <= m_book->currentPage) curSel = (int)i;
        }
        SendMessageW(m_list, LB_SETCURSEL, (WPARAM)curSel, 0);
        SendMessageW(m_list, LB_SETTOPINDEX, (WPARAM)std::max(0, curSel - 4), 0);
    } else {
        if (!m_bm || m_bm->books.empty()) {
            SendMessageW(m_list, LB_ADDSTRING, 0, (LPARAM)L"(暂无历史书签)");
            return;
        }
        for (size_t bi = 0; bi < m_bm->books.size(); ++bi) {
            const auto& b = m_bm->books[bi];
            std::wstring hdr = L"【" + b.title + L"】";
            SendMessageW(m_list, LB_ADDSTRING, 0, (LPARAM)hdr.c_str());
            m_bmRefs.push_back({ bi, -1 });
            for (size_t ei = 0; ei < b.entries.size(); ++ei) {
                const auto& e = b.entries[ei];
                wchar_t line[128];
                swprintf_s(line, L"   %.2f%%  [%c] %s",
                           e.percent, e.isAuto ? L'A' : L'M', e.timestamp.c_str());
                SendMessageW(m_list, LB_ADDSTRING, 0, (LPARAM)line);
                m_bmRefs.push_back({ bi, (int)ei });
            }
        }
        SendMessageW(m_list, LB_SETCURSEL, 0, 0);
    }
}

LRESULT CALLBACK DrawerPopup::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    DrawerPopup* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = reinterpret_cast<DrawerPopup*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<DrawerPopup*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->handleMsg(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT DrawerPopup::handleMsg(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            HINSTANCE hi = GetModuleHandleW(nullptr);
            m_btnChap = CreateWindowExW(0, L"BUTTON", L"小说目录",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                4, 4, 128, 26, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_TAB_CHAP)), hi, nullptr);
            m_btnBm = CreateWindowExW(0, L"BUTTON", L"历史书签",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                136, 4, 128, 26, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_TAB_BM)), hi, nullptr);
            m_list = CreateWindowExW(0, L"LISTBOX", L"",
                WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                4, 34, 260, 280, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LISTBOX)), hi, nullptr);
            SendMessageW(m_btnChap, WM_SETFONT, (WPARAM)m_font, TRUE);
            SendMessageW(m_btnBm,   WM_SETFONT, (WPARAM)m_font, TRUE);
            SendMessageW(m_list,    WM_SETFONT, (WPARAM)m_font, TRUE);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp);
            int code = HIWORD(wp);
            if (id == IDC_TAB_CHAP) { switchTab(0); return 0; }
            if (id == IDC_TAB_BM)   { switchTab(1); return 0; }
            if (id == IDC_LISTBOX && code == LBN_DBLCLK) {
                int sel = (int)SendMessageW(m_list, LB_GETCURSEL, 0, 0);
                if (sel >= 0) {
                    if (m_tab == 0 && m_book && (size_t)sel < m_book->chapters.size()) {
                        hide();
                        PostMessageW(m_owner, WM_APP_DRAWER_JUMP_CHAP, (WPARAM)sel, 0);
                    } else if (m_tab == 1 && (size_t)sel < m_bmRefs.size()) {
                        hide();
                        PostMessageW(m_owner, WM_APP_DRAWER_OPEN_BM, (WPARAM)sel, 0);
                    }
                }
                return 0;
            }
            return 0;
        }
        case WM_CONTEXTMENU: {
            if (m_tab == 1 && (HWND)wp == m_list) {
                POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
                POINT cpt = pt;
                ScreenToClient(m_list, &cpt);
                LRESULT hit = SendMessageW(m_list, LB_ITEMFROMPOINT, 0, MAKELPARAM(cpt.x, cpt.y));
                int sel = LOWORD(hit);
                if (HIWORD(hit) == 0 && sel >= 0 && (size_t)sel < m_bmRefs.size()) {
                    SendMessageW(m_list, LB_SETCURSEL, (WPARAM)sel, 0);
                    HMENU hm = CreatePopupMenu();
                    AppendMenuW(hm, MF_STRING, 1, L"删除");
                    int cmd = TrackPopupMenuEx(hm, TPM_RETURNCMD | TPM_LEFTALIGN, pt.x, pt.y, m_hwnd, nullptr);
                    DestroyMenu(hm);
                    if (cmd == 1) {
                        if (MessageBoxW(m_hwnd, L"是否删除书签？", L"提示", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                            SendMessageW(m_owner, WM_APP_DRAWER_DEL_BM, (WPARAM)sel, 0);
                            populateList();
                        }
                    }
                }
                return 0;
            }
            break;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) { hide(); return 0; }
            break;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) {
                // Close drawer smoothly when clicking outside
                HWND next = (HWND)lp;
                if (next != m_hwnd && !IsChild(m_hwnd, next)) {
                    // Don't hide if a MessageBox owned by us just opened
                    if (!GetWindow(m_hwnd, GW_ENABLEDPOPUP)) {
                        hide();
                    }
                }
            }
            return 0;
        case WM_DESTROY:
            if (m_font) { DeleteObject(m_font); m_font = nullptr; }
            return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wp, lp);
}
