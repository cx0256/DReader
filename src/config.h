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
    COLORREF fontColor = RGB(0xEC, 0xEC, 0xEA);     // 主字色 (默认浅灰白，适合深色背景)
    COLORREF altFontColor = RGB(0x2B, 0x2B, 0x2B);  // 备选字色 (默认深炭灰，适合浅色/白色背景)
    bool useAltFontColor = false;                   // 当前是否处于备选字色
    int textOpacity = 100;                          // 文字/窗口不透明度 15..100 (%)
    bool dimmed = false;                            // 是否处于 Alt+3 字体变暗状态
    bool textShadow = true;                         // 透明模式下智能对比柔和阴影
    bool useCustomBg = false;
    COLORREF customBgColor = RGB(0x30, 0x35, 0x36); // default dark stealth background when opaque

    // [窗口]
    int windowWidth = 746;
    int windowHeight = 166;
    int windowX = CW_USEDEFAULT;
    int windowY = CW_USEDEFAULT;

    // [热键]
    bool middleMouseBoss = true;  // RJ_鼠标中键 = 519 (enabled) / 0 (disabled)
    HotkeySpec hkPrevPage     = { 0, '1' };        // 49
    HotkeySpec hkNextPage     = { 0, '2' };        // 50
    HotkeySpec hkBossKey      = { 0, VK_OEM_3 };   // 192 (`~)
    HotkeySpec hkDimText      = { 4, '3' };        // Alt+3 (51)
    HotkeySpec hkAddBm        = { 4, '4' };        // Alt+4 (52)
    HotkeySpec hkHistoryBm    = { 4, '5' };        // Alt+5 (53)
    HotkeySpec hkToggleColor  = { 4, '6' };        // Alt+6 (54) 一键切换深浅字色
    HotkeySpec hkClickThrough = { 4, '7' };        // Alt+7 (55) 一键鼠标穿透

    // [其他]
    bool showTitleBar = true;     // 标题栏 (显示小说标题)
    bool pureTextMode = false;    // 纯字无干扰模式 (悬停顶部才浮现 ≡ 与标题)
    bool mouseHide = false;       // 贴边隐藏 / 鼠标隐藏
    bool hideTaskbarIcon = false; // 隐藏图标
    bool autoOpen = true;         // 自动打开 (Auto载入文章)
    bool transparentMode = false; // 透明悬浮模式
    bool topMost = true;          // 窗口置顶
    int autoPageSec = 15;         // 自动翻页间隔(秒)

    COLORREF activeFontColor() const { return useAltFontColor ? altFontColor : fontColor; }

    void resetDefaults();
    void resetHotkeys();

    std::wstring serializeIni() const;
    void parseIni(const std::wstring& text);
};

std::wstring vkToName(UINT vk);
int win32ModToEMod(UINT mod);
