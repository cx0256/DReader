#include "dialogs.h"
#include <commctrl.h>
#include <commdlg.h>
#include <vector>
#include <algorithm>

#pragma comment(lib, "comctl32.lib")

// ===================== Generic Modal Input Dialog =====================
namespace {

struct InputDlgState {
    std::wstring title;
    std::wstring prompt;
    std::wstring value;
    bool accepted = false;
    HWND hEdit = nullptr;
    HFONT hFont = nullptr;
};

static const wchar_t* INPUT_DLG_CLASS = L"DReaderInputDialog";

LRESULT CALLBACK InputDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    InputDlgState* st = reinterpret_cast<InputDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            st = reinterpret_cast<InputDlgState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)st);
            return TRUE;
        }
        case WM_CREATE: {
            HINSTANCE hi = GetModuleHandleW(nullptr);
            st->hFont = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                    CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
            HWND hLbl = CreateWindowExW(0, L"STATIC", st->prompt.c_str(),
                WS_CHILD | WS_VISIBLE | SS_LEFT,
                16, 14, 340, 62, hwnd, nullptr, hi, nullptr);
            st->hEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", st->value.c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                16, 82, 340, 26, hwnd, (HMENU)101, hi, nullptr);
            HWND hOk = CreateWindowExW(0, L"BUTTON", L"确定",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                186, 120, 80, 28, hwnd, (HMENU)IDOK, hi, nullptr);
            HWND hCan = CreateWindowExW(0, L"BUTTON", L"取消",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                276, 120, 80, 28, hwnd, (HMENU)IDCANCEL, hi, nullptr);
            SendMessageW(hLbl, WM_SETFONT, (WPARAM)st->hFont, TRUE);
            SendMessageW(st->hEdit, WM_SETFONT, (WPARAM)st->hFont, TRUE);
            SendMessageW(hOk, WM_SETFONT, (WPARAM)st->hFont, TRUE);
            SendMessageW(hCan, WM_SETFONT, (WPARAM)st->hFont, TRUE);
            SendMessageW(st->hEdit, EM_SETSEL, 0, -1);
            SetFocus(st->hEdit);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == IDOK) {
                wchar_t buf[512]{};
                GetWindowTextW(st->hEdit, buf, 512);
                st->value = buf;
                st->accepted = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == IDCANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (st && st->hFont) { DeleteObject(st->hFont); st->hFont = nullptr; }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

bool showInputDialog(HWND owner,
                     const std::wstring& title,
                     const std::wstring& prompt,
                     std::wstring& inOutValue) {
    HINSTANCE hi = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = InputDlgProc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = INPUT_DLG_CLASS;
    RegisterClassExW(&wc);

    InputDlgState st;
    st.title = title;
    st.prompt = prompt;
    st.value = inOutValue;

    const int w = 388, h = 196;
    RECT rc{};
    int x = 200, y = 200;
    if (owner && GetWindowRect(owner, &rc)) {
        x = (rc.left + rc.right - w) / 2;
        y = (rc.top + rc.bottom - h) / 2;
    }

    if (owner) EnableWindow(owner, FALSE);
    HWND hDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        INPUT_DLG_CLASS, title.c_str(),
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        x, y, w, h, owner, nullptr, hi, &st);

    MSG msg{};
    while (IsWindow(hDlg) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            SendMessageW(hDlg, WM_COMMAND, IDOK, 0);
            continue;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            SendMessageW(hDlg, WM_COMMAND, IDCANCEL, 0);
            continue;
        }
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    if (st.accepted) inOutValue = st.value;
    return st.accepted;
}

// ===================== 3-Tab "通用设置" Dialog =====================
namespace {

enum {
    IDC_TAB = 5000,
    // Tab 0: 常规与字体
    IDC_GRP_FONT, IDC_LBL_FONTNAME, IDC_CMB_FONTNAME,
    IDC_LBL_FONTSIZE, IDC_CMB_FONTSIZE,
    IDC_LBL_FONTCOLOR, IDC_BTN_FONTCOLOR,
    IDC_LBL_ALTCOLOR, IDC_BTN_ALTCOLOR,
    IDC_LBL_OPACITY, IDC_SLD_OPACITY, IDC_LBL_OPACITY_VAL,
    IDC_CHK_SHADOW, IDC_CHK_USEALTCOLOR,
    IDC_GRP_DISPLAY, IDC_CHK_CUSTOMBG, IDC_BTN_BGCOLOR,
    IDC_CHK_TITLEBAR, IDC_CHK_PURETEXT, IDC_CHK_AUTOOPEN, IDC_CHK_MOUSEHIDE,
    IDC_CHK_HIDETASKBAR, IDC_CHK_MIDMOUSE, IDC_CHK_TOPMOST, IDC_CHK_RESETALL,
    // Tab 1: 热键设置 (8 rows)
    IDC_GRP_HK,
    IDC_HK_LBL0, IDC_HK_EDT0,
    IDC_HK_LBL1, IDC_HK_EDT1,
    IDC_HK_LBL2, IDC_HK_EDT2,
    IDC_HK_LBL3, IDC_HK_EDT3,
    IDC_HK_LBL4, IDC_HK_EDT4,
    IDC_HK_LBL5, IDC_HK_EDT5,
    IDC_HK_LBL6, IDC_HK_EDT6,
    IDC_HK_LBL7, IDC_HK_EDT7,
    IDC_BTN_RESETHK,
    // Tab 2: 关于
    IDC_LBL_ABOUT,
    // Bottom buttons
    IDC_BTN_SAVE, IDC_BTN_CANCEL
};

struct SettingsState {
    AppConfig draft;
    bool saved = false;
    bool resetAll = false;
    HFONT hFont = nullptr;
    HWND hTab = nullptr;
    std::vector<HWND> tabPages[3];
    HotkeySpec* hkPtrs[8]{};
    HWND hkEdits[8]{};
    HWND hFontSwatch = nullptr;
    HWND hAltSwatch = nullptr;
    HWND hBgSwatch = nullptr;
    HWND hOpacitySlider = nullptr;
    HWND hOpacityVal = nullptr;
    COLORREF customPalette[16]{};
};

// Subclass proc for interactive hotkey capture boxes
LRESULT CALLBACK HotkeyEditSubclass(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                    UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    auto* spec = reinterpret_cast<HotkeySpec*>(dwRefData);
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        UINT vk = (UINT)wp;
        if (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN) {
            return 0;
        }
        if (vk == VK_BACK || vk == VK_DELETE) {
            spec->eMod = 0;
            spec->vk = 0;
        } else {
            int eMod = 0;
            if (GetKeyState(VK_CONTROL) & 0x8000) eMod |= 1;
            if (GetKeyState(VK_SHIFT)   & 0x8000) eMod |= 2;
            if (GetKeyState(VK_MENU)    & 0x8000) eMod |= 4;
            spec->eMod = eMod;
            spec->vk = vk;
        }
        SetWindowTextW(hwnd, spec->formatDisplay().c_str());
        return 0;
    }
    if (msg == WM_CHAR || msg == WM_SYSCHAR) return 0;
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, HotkeyEditSubclass, uIdSubclass);
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static bool pickColorDialog(HWND owner, COLORREF& color, COLORREF custom[16]) {
    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = owner;
    cc.rgbResult = color;
    cc.lpCustColors = custom;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (ChooseColorW(&cc)) {
        color = cc.rgbResult;
        return true;
    }
    return false;
}

static void showTabPage(SettingsState* st, int activeTab) {
    for (int t = 0; t < 3; ++t) {
        int cmd = (t == activeTab) ? SW_SHOW : SW_HIDE;
        for (HWND h : st->tabPages[t]) ShowWindow(h, cmd);
    }
}

static const wchar_t* SETTINGS_DLG_CLASS = L"DReaderSettingsDialog";

LRESULT CALLBACK SettingsDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SettingsState* st = reinterpret_cast<SettingsState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            st = reinterpret_cast<SettingsState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)st);
            return TRUE;
        }
        case WM_CREATE: {
            HINSTANCE hi = GetModuleHandleW(nullptr);
            st->hFont = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                    CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
            auto addCtrl = [&](int tab, DWORD ex, const wchar_t* cls, const wchar_t* txt,
                               DWORD style, int x, int y, int w, int h, int id) -> HWND {
                HWND c = CreateWindowExW(ex, cls, txt, WS_CHILD | style, x, y, w, h, hwnd, (HMENU)(INT_PTR)id, hi, nullptr);
                SendMessageW(c, WM_SETFONT, (WPARAM)st->hFont, TRUE);
                if (tab >= 0 && tab < 3) st->tabPages[tab].push_back(c);
                return c;
            };

            // Tab control
            st->hTab = CreateWindowExW(0, WC_TABCONTROLW, L"",
                WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                10, 10, 430, 394, hwnd, (HMENU)IDC_TAB, hi, nullptr);
            SendMessageW(st->hTab, WM_SETFONT, (WPARAM)st->hFont, TRUE);

            const wchar_t* tabTitles[3] = { L"常规设置", L"热键设置", L"关于" };
            for (int i = 0; i < 3; ++i) {
                TCITEMW ti{};
                ti.mask = TCIF_TEXT;
                ti.pszText = const_cast<wchar_t*>(tabTitles[i]);
                TabCtrl_InsertItem(st->hTab, i, &ti);
            }

            // ---- Tab 0: 常规设置 (字体与透明显示 + 阅读选项) ----
            addCtrl(0, 0, L"BUTTON", L"字体与透明显示", BS_GROUPBOX, 24, 44, 402, 162, IDC_GRP_FONT);
            addCtrl(0, 0, L"STATIC", L"字体类型:", SS_LEFT, 38, 70, 64, 22, IDC_LBL_FONTNAME);
            HWND hCmbFont = addCtrl(0, 0, L"COMBOBOX", L"", CBS_DROPDOWN | WS_VSCROLL | WS_TABSTOP, 104, 66, 134, 180, IDC_CMB_FONTNAME);
            const wchar_t* presetFonts[] = { L"宋体", L"微软雅黑", L"黑体", L"楷体", L"仿宋", L"Consolas", L"Segoe UI" };
            for (auto fn : presetFonts) SendMessageW(hCmbFont, CB_ADDSTRING, 0, (LPARAM)fn);
            SetWindowTextW(hCmbFont, st->draft.fontName.c_str());

            addCtrl(0, 0, L"STATIC", L"字体大小:", SS_LEFT, 256, 70, 64, 22, IDC_LBL_FONTSIZE);
            HWND hCmbSize = addCtrl(0, 0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 324, 66, 76, 180, IDC_CMB_FONTSIZE);
            int sizeIdx = 2;
            for (int sz = 8; sz <= 28; ++sz) {
                std::wstring s = std::to_wstring(sz);
                int idx = (int)SendMessageW(hCmbSize, CB_ADDSTRING, 0, (LPARAM)s.c_str());
                if (sz == st->draft.fontSize) sizeIdx = idx;
            }
            SendMessageW(hCmbSize, CB_SETCURSEL, (WPARAM)sizeIdx, 0);

            addCtrl(0, 0, L"STATIC", L"主字色:", SS_LEFT, 38, 106, 54, 22, IDC_LBL_FONTCOLOR);
            addCtrl(0, 0, L"BUTTON", L"选色...", BS_PUSHBUTTON | WS_TABSTOP, 94, 102, 68, 25, IDC_BTN_FONTCOLOR);
            st->hFontSwatch = addCtrl(0, WS_EX_STATICEDGE, L"STATIC", L"", SS_OWNERDRAW, 168, 103, 34, 23, 5501);

            addCtrl(0, 0, L"STATIC", L"备选字色:", SS_LEFT, 218, 106, 66, 22, IDC_LBL_ALTCOLOR);
            addCtrl(0, 0, L"BUTTON", L"选色...", BS_PUSHBUTTON | WS_TABSTOP, 286, 102, 68, 25, IDC_BTN_ALTCOLOR);
            st->hAltSwatch = addCtrl(0, WS_EX_STATICEDGE, L"STATIC", L"", SS_OWNERDRAW, 360, 103, 34, 23, 5503);

            addCtrl(0, 0, L"STATIC", L"文字不透明度:", SS_LEFT, 38, 142, 88, 22, IDC_LBL_OPACITY);
            st->hOpacitySlider = addCtrl(0, 0, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP, 128, 138, 222, 26, IDC_SLD_OPACITY);
            SendMessageW(st->hOpacitySlider, TBM_SETRANGE, TRUE, MAKELONG(15, 100));
            SendMessageW(st->hOpacitySlider, TBM_SETTICFREQ, 10, 0);
            SendMessageW(st->hOpacitySlider, TBM_SETPOS, TRUE, std::clamp(st->draft.textOpacity, 15, 100));
            wchar_t opBuf[16];
            swprintf_s(opBuf, L"%d%%", std::clamp(st->draft.textOpacity, 15, 100));
            st->hOpacityVal = addCtrl(0, 0, L"STATIC", opBuf, SS_LEFT, 356, 142, 46, 22, IDC_LBL_OPACITY_VAL);

            auto addCheck = [&](int id, const wchar_t* label, int x, int y, int cw, bool val) {
                HWND c = addCtrl(0, 0, L"BUTTON", label, BS_AUTOCHECKBOX | WS_TABSTOP, x, y, cw, 22, id);
                SendMessageW(c, BM_SETCHECK, val ? BST_CHECKED : BST_UNCHECKED, 0);
            };
            addCheck(IDC_CHK_SHADOW,      L"透明文字柔和阴影(自动对比)", 38,  174, 198, st->draft.textShadow);
            addCheck(IDC_CHK_USEALTCOLOR, L"当前使用备选字色",         246, 174, 150, st->draft.useAltFontColor);

            addCtrl(0, 0, L"BUTTON", L"显示与阅读选项", BS_GROUPBOX, 24, 214, 402, 178, IDC_GRP_DISPLAY);
            HWND hChkBg = addCtrl(0, 0, L"BUTTON", L"自定义底色(非透明)", BS_AUTOCHECKBOX | WS_TABSTOP, 38, 238, 146, 22, IDC_CHK_CUSTOMBG);
            SendMessageW(hChkBg, BM_SETCHECK, st->draft.useCustomBg ? BST_CHECKED : BST_UNCHECKED, 0);
            addCtrl(0, 0, L"BUTTON", L"选择背景色...", BS_PUSHBUTTON | WS_TABSTOP, 190, 234, 108, 25, IDC_BTN_BGCOLOR);
            st->hBgSwatch = addCtrl(0, WS_EX_STATICEDGE, L"STATIC", L"", SS_OWNERDRAW, 306, 235, 40, 23, 5502);

            addCheck(IDC_CHK_TITLEBAR,    L"显示小说标题",           38,  270, 165, st->draft.showTitleBar);
            addCheck(IDC_CHK_PURETEXT,    L"纯字无干扰(悬停显顶栏)", 222, 270, 185, st->draft.pureTextMode);
            addCheck(IDC_CHK_AUTOOPEN,    L"Auto载入文章",          38,  296, 165, st->draft.autoOpen);
            addCheck(IDC_CHK_MOUSEHIDE,   L"鼠标隐藏(贴边)",         222, 296, 165, st->draft.mouseHide);
            addCheck(IDC_CHK_HIDETASKBAR, L"隐藏托盘图标",           38,  322, 165, st->draft.hideTaskbarIcon);
            addCheck(IDC_CHK_MIDMOUSE,    L"鼠标中键老板键",         222, 322, 165, st->draft.middleMouseBoss);
            addCheck(IDC_CHK_TOPMOST,     L"窗口置顶",               38,  348, 165, st->draft.topMost);
            addCheck(IDC_CHK_RESETALL,    L"保存时重置默认参数",     222, 348, 170, false);

            // ---- Tab 1: 热键设置 ----
            addCtrl(1, 0, L"BUTTON", L"全局热键（点击输入框后直接按下快捷键，退格键清除）", BS_GROUPBOX, 24, 44, 402, 348, IDC_GRP_HK);
            const wchar_t* hkLabels[8] = {
                L"上一页键:", L"下一页键:", L"Boss热键:", L"字体变暗:",
                L"增加书签:", L"历史书签:", L"切换字色:", L"鼠标穿透:"
            };
            st->hkPtrs[0] = &st->draft.hkPrevPage;
            st->hkPtrs[1] = &st->draft.hkNextPage;
            st->hkPtrs[2] = &st->draft.hkBossKey;
            st->hkPtrs[3] = &st->draft.hkDimText;
            st->hkPtrs[4] = &st->draft.hkAddBm;
            st->hkPtrs[5] = &st->draft.hkHistoryBm;
            st->hkPtrs[6] = &st->draft.hkToggleColor;
            st->hkPtrs[7] = &st->draft.hkClickThrough;

            for (int i = 0; i < 8; ++i) {
                int y = 72 + i * 33;
                addCtrl(1, 0, L"STATIC", hkLabels[i], SS_LEFT, 48, y + 3, 86, 22, IDC_HK_LBL0 + i * 2);
                HWND he = addCtrl(1, WS_EX_CLIENTEDGE, L"EDIT", st->hkPtrs[i]->formatDisplay().c_str(),
                                  ES_READONLY | ES_CENTER | WS_TABSTOP, 140, y, 228, 24, IDC_HK_EDT0 + i * 2);
                SetWindowSubclass(he, HotkeyEditSubclass, 1, (DWORD_PTR)st->hkPtrs[i]);
                st->hkEdits[i] = he;
            }
            addCtrl(1, 0, L"BUTTON", L"重置热键", BS_PUSHBUTTON | WS_TABSTOP, 280, 348, 88, 26, IDC_BTN_RESETHK);

            // ---- Tab 2: 关于 ----
            const wchar_t* aboutTxt =
                L"DReader 单文件绿色极简小说阅读器 (C++ 原生重构版 v2.1)\r\n\r\n"
                L"核心特性：\r\n"
                L"  • 真单文件零外部依赖：所有配置与书签自动保存进 EXE 自身\r\n"
                L"  • 原生支持 TXT（全编码/任意换行）与内置零 DLL EPUB 解析\r\n"
                L"  • 32位透明平滑抗锯齿渲染 + 自动对比阴影 + 连续不透明度\r\n"
                L"  • 深浅双字色一键秒切 / 鼠标穿透模式 / 纯字无干扰自动显隐\r\n\r\n"
                L"常用快捷键：\r\n"
                L"  • 翻页与移动：鼠标滚轮 / 热键(1/2) / 方向键翻页；左键按住窗口任意位置拖拽\r\n"
                L"  • 透明度：Ctrl + 滚轮（或 Ctrl + ↑/↓）随时调节；Alt+3 一键调暗\r\n"
                L"  • 深浅字色秒切：Alt+6    鼠标穿透开关：Alt+7\r\n"
                L"  • 老板键：鼠标中键或 ` 键一键隐藏；双击重开 EXE 可自动解除穿透";
            addCtrl(2, 0, L"STATIC", aboutTxt, SS_LEFT, 28, 56, 394, 300, IDC_LBL_ABOUT);

            // Bottom Save / Cancel buttons (visible on all tabs)
            HWND hSave = addCtrl(-1, 0, L"BUTTON", L"保存设置", WS_VISIBLE | BS_DEFPUSHBUTTON | WS_TABSTOP, 258, 414, 86, 28, IDC_BTN_SAVE);
            HWND hCanc = addCtrl(-1, 0, L"BUTTON", L"取消",     WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,    354, 414, 86, 28, IDC_BTN_CANCEL);
            (void)hSave; (void)hCanc;

            showTabPage(st, 0);
            return 0;
        }
        case WM_HSCROLL: {
            if (reinterpret_cast<HWND>(lp) == st->hOpacitySlider) {
                int pos = (int)SendMessageW(st->hOpacitySlider, TBM_GETPOS, 0, 0);
                st->draft.textOpacity = std::clamp(pos, 15, 100);
                wchar_t buf[16];
                swprintf_s(buf, L"%d%%", st->draft.textOpacity);
                SetWindowTextW(st->hOpacityVal, buf);
                return 0;
            }
            break;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            HWND hCtrl = reinterpret_cast<HWND>(lp);
            int ctlId = GetDlgCtrlID(hCtrl);
            if (ctlId != IDC_BTN_SAVE && ctlId != IDC_BTN_CANCEL) {
                HDC hdc = reinterpret_cast<HDC>(wp);
                SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
                return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
            }
            break;
        }
        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (dis->CtlID == 5501 || dis->CtlID == 5502 || dis->CtlID == 5503) {
                COLORREF col = st->draft.fontColor;
                if (dis->CtlID == 5502) col = st->draft.customBgColor;
                else if (dis->CtlID == 5503) col = st->draft.altFontColor;
                HBRUSH br = CreateSolidBrush(col);
                FillRect(dis->hDC, &dis->rcItem, br);
                DeleteObject(br);
                return TRUE;
            }
            break;
        }
        case WM_NOTIFY: {
            auto* nm = reinterpret_cast<NMHDR*>(lp);
            if (nm->idFrom == IDC_TAB && nm->code == TCN_SELCHANGE) {
                int sel = TabCtrl_GetCurSel(st->hTab);
                showTabPage(st, sel);
                return 0;
            }
            break;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == IDC_BTN_FONTCOLOR) {
                if (pickColorDialog(hwnd, st->draft.fontColor, st->customPalette)) {
                    InvalidateRect(st->hFontSwatch, nullptr, TRUE);
                }
                return 0;
            }
            if (id == IDC_BTN_ALTCOLOR) {
                if (pickColorDialog(hwnd, st->draft.altFontColor, st->customPalette)) {
                    InvalidateRect(st->hAltSwatch, nullptr, TRUE);
                }
                return 0;
            }
            if (id == IDC_BTN_BGCOLOR) {
                if (pickColorDialog(hwnd, st->draft.customBgColor, st->customPalette)) {
                    st->draft.useCustomBg = true;
                    SendDlgItemMessageW(hwnd, IDC_CHK_CUSTOMBG, BM_SETCHECK, BST_CHECKED, 0);
                    InvalidateRect(st->hBgSwatch, nullptr, TRUE);
                }
                return 0;
            }
            if (id == IDC_BTN_RESETHK) {
                st->draft.resetHotkeys();
                for (int i = 0; i < 8; ++i) {
                    SetWindowTextW(st->hkEdits[i], st->hkPtrs[i]->formatDisplay().c_str());
                }
                MessageBoxW(hwnd, L"已重置所有热键！", L"提示", MB_OK | MB_ICONINFORMATION);
                return 0;
            }
            if (id == IDC_BTN_SAVE) {
                if (IsDlgButtonChecked(hwnd, IDC_CHK_RESETALL) == BST_CHECKED) {
                    st->draft.resetDefaults();
                    st->resetAll = true;
                } else {
                    wchar_t fbuf[128]{};
                    GetDlgItemTextW(hwnd, IDC_CMB_FONTNAME, fbuf, 128);
                    if (fbuf[0]) st->draft.fontName = fbuf;

                    wchar_t sbuf[32]{};
                    GetDlgItemTextW(hwnd, IDC_CMB_FONTSIZE, sbuf, 32);
                    if (sbuf[0]) {
                        try { st->draft.fontSize = std::clamp(std::stoi(sbuf), 6, 48); } catch (...) {}
                    }
                    int pos = (int)SendMessageW(st->hOpacitySlider, TBM_GETPOS, 0, 0);
                    st->draft.textOpacity     = std::clamp(pos, 15, 100);
                    st->draft.textShadow      = (IsDlgButtonChecked(hwnd, IDC_CHK_SHADOW) == BST_CHECKED);
                    st->draft.useAltFontColor = (IsDlgButtonChecked(hwnd, IDC_CHK_USEALTCOLOR) == BST_CHECKED);
                    st->draft.useCustomBg     = (IsDlgButtonChecked(hwnd, IDC_CHK_CUSTOMBG) == BST_CHECKED);
                    st->draft.showTitleBar    = (IsDlgButtonChecked(hwnd, IDC_CHK_TITLEBAR) == BST_CHECKED);
                    st->draft.pureTextMode    = (IsDlgButtonChecked(hwnd, IDC_CHK_PURETEXT) == BST_CHECKED);
                    st->draft.autoOpen        = (IsDlgButtonChecked(hwnd, IDC_CHK_AUTOOPEN) == BST_CHECKED);
                    st->draft.mouseHide       = (IsDlgButtonChecked(hwnd, IDC_CHK_MOUSEHIDE) == BST_CHECKED);
                    st->draft.hideTaskbarIcon = (IsDlgButtonChecked(hwnd, IDC_CHK_HIDETASKBAR) == BST_CHECKED);
                    st->draft.middleMouseBoss = (IsDlgButtonChecked(hwnd, IDC_CHK_MIDMOUSE) == BST_CHECKED);
                    st->draft.topMost         = (IsDlgButtonChecked(hwnd, IDC_CHK_TOPMOST) == BST_CHECKED);
                }
                st->saved = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == IDC_BTN_CANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (st && st->hFont) { DeleteObject(st->hFont); st->hFont = nullptr; }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

bool showSettingsDialog(HWND owner, AppConfig& cfg, bool& outResetAll) {
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_TAB_CLASSES | ICC_STANDARD_CLASSES | ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);

    HINSTANCE hi = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = SettingsDlgProc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = SETTINGS_DLG_CLASS;
    RegisterClassExW(&wc);

    SettingsState st;
    st.draft = cfg;
    outResetAll = false;

    const int w = 466, h = 492;
    int x = 200, y = 180;
    RECT rc{};
    if (owner && GetWindowRect(owner, &rc)) {
        x = (rc.left + rc.right - w) / 2;
        y = (rc.top + rc.bottom - h) / 2;
    }
    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    x = std::clamp<int>(x, wa.left, std::max<int>(wa.left, wa.right - w));
    y = std::clamp<int>(y, wa.top,  std::max<int>(wa.top,  wa.bottom - h));

    if (owner) EnableWindow(owner, FALSE);
    HWND hDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        SETTINGS_DLG_CLASS, L"通用设置",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        x, y, w, h, owner, nullptr, hi, &st);

    MSG msg{};
    while (IsWindow(hDlg) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    if (st.saved) {
        cfg = st.draft;
        outResetAll = st.resetAll;
        return true;
    }
    return false;
}
