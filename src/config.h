#pragma once
#include <windows.h>
#include <string>

struct HotkeySpec {
    int eMod = 0;   // E-Language modifier bitmask: 1=Ctrl, 2=Shift, 4=Alt (compatible with Ebook.ini)
    UINT vk = 0;    // Win32 virtual key code

    UINT toWin32Mod() const;
    std::wstring formatDisplay() const;
};

struct AppConfig {
    // [字体]
    std::wstring fontName = L"宋体";
    int fontSize = 10;
    COLORREF fontColor = RGB(0xEC, 0xEC, 0xEA); // 15527148 (0xECECEA -> soft light text)
    bool useCustomBg = false;
    COLORREF customBgColor = RGB(0x1E, 0x1E, 0x1E); // default dark stealth background when opaque

    // [窗口]
    int windowWidth = 746;
    int windowHeight = 166;
    int windowX = CW_USEDEFAULT;
    int windowY = CW_USEDEFAULT;

    // [热键]
    bool middleMouseBoss = true;  // RJ_鼠标中键 = 519 (enabled) / 0 (disabled)
    HotkeySpec hkPrevPage   = { 0, '1' };        // 49
    HotkeySpec hkNextPage   = { 0, '2' };        // 50
    HotkeySpec hkBossKey    = { 0, VK_OEM_3 };   // 192 (`~)
    HotkeySpec hkDimText    = { 4, '3' };        // Alt+3 (51)
    HotkeySpec hkAddBm      = { 4, '4' };        // Alt+4 (52)
    HotkeySpec hkHistoryBm  = { 4, '5' };        // Alt+5 (53)

    // [其他]
    bool showTitleBar = true;     // 标题栏 (显示小说标题)
    bool mouseHide = false;       // 贴边隐藏 / 鼠标隐藏
    bool hideTaskbarIcon = false; // 隐藏图标
    bool autoOpen = true;         // 自动打开 (Auto载入文章)
    bool transparentMode = false; // 透明悬浮模式
    bool topMost = true;          // 窗口置顶
    int autoPageSec = 15;         // 自动翻页间隔(秒)

    void resetDefaults();
    void resetHotkeys();

    std::wstring serializeIni() const;
    void parseIni(const std::wstring& text);
};

std::wstring vkToName(UINT vk);
int win32ModToEMod(UINT mod);
