#include "config.h"
#include <sstream>
#include <algorithm>

UINT HotkeySpec::toWin32Mod() const {
    UINT m = 0;
    if (eMod & 1) m |= MOD_CONTROL;
    if (eMod & 2) m |= MOD_SHIFT;
    if (eMod & 4) m |= MOD_ALT;
    return m;
}

int win32ModToEMod(UINT mod) {
    int e = 0;
    if (mod & MOD_CONTROL) e |= 1;
    if (mod & MOD_SHIFT)   e |= 2;
    if (mod & MOD_ALT)     e |= 4;
    return e;
}

std::wstring vkToName(UINT vk) {
    if (vk == 0) return L"无";
    if (vk >= '0' && vk <= '9') return std::wstring(1, (wchar_t)vk);
    if (vk >= 'A' && vk <= 'Z') return std::wstring(1, (wchar_t)vk);
    if (vk >= VK_F1 && vk <= VK_F12) return L"F" + std::to_wstring(vk - VK_F1 + 1);
    switch (vk) {
        case VK_OEM_3:      return L"`(~)";
        case VK_SPACE:      return L"Space";
        case VK_RETURN:     return L"Enter";
        case VK_ESCAPE:     return L"Esc";
        case VK_TAB:        return L"Tab";
        case VK_BACK:       return L"Backspace";
        case VK_PRIOR:      return L"PageUp";
        case VK_NEXT:       return L"PageDown";
        case VK_HOME:       return L"Home";
        case VK_END:        return L"End";
        case VK_LEFT:       return L"Left";
        case VK_UP:         return L"Up";
        case VK_RIGHT:      return L"Right";
        case VK_DOWN:       return L"Down";
        case VK_INSERT:     return L"Ins";
        case VK_DELETE:     return L"Del";
        case VK_OEM_1:      return L";";
        case VK_OEM_PLUS:   return L"=";
        case VK_OEM_COMMA:  return L",";
        case VK_OEM_MINUS:  return L"-";
        case VK_OEM_PERIOD: return L".";
        case VK_OEM_2:      return L"/";
        case VK_OEM_4:      return L"[";
        case VK_OEM_5:      return L"\\";
        case VK_OEM_6:      return L"]";
        case VK_OEM_7:      return L"'";
        default: {
            wchar_t buf[32];
            wsprintfW(buf, L"VK_%u", vk);
            return buf;
        }
    }
}

std::wstring HotkeySpec::formatDisplay() const {
    if (vk == 0) return L"未设置";
    std::wstring s;
    if (eMod & 1) s += L"Ctrl+";
    if (eMod & 2) s += L"Shift+";
    if (eMod & 4) s += L"Alt+";
    s += vkToName(vk);
    return s;
}

void AppConfig::resetDefaults() {
    fontName = L"宋体";
    fontSize = 10;
    fontColor = RGB(0xEC, 0xEC, 0xEA); // matches original 0xECECEA / 15527148
    altFontColor = RGB(0x2B, 0x2B, 0x2B);
    useAltFontColor = false;
    textOpacity = 100;
    dimmed = false;
    textShadow = true;
    useCustomBg = false;
    customBgColor = RGB(0x30, 0x35, 0x36); // original charcoal 0x363530
    windowWidth = 746;
    windowHeight = 166;
    windowX = CW_USEDEFAULT;
    windowY = CW_USEDEFAULT;
    showTitleBar = true;
    pureTextMode = false;
    mouseHide = false;
    hideTaskbarIcon = false;
    autoOpen = true;
    transparentMode = false;
    topMost = true;
    autoPageSec = 15;
    resetHotkeys();
}

void AppConfig::resetHotkeys() {
    middleMouseBoss = true;
    hkPrevPage     = { 0, '1' };
    hkNextPage     = { 0, '2' };
    hkBossKey      = { 0, VK_OEM_3 };
    hkDimText      = { 4, '3' };
    hkAddBm        = { 4, '4' };
    hkHistoryBm    = { 4, '5' };
    hkToggleColor  = { 4, '6' };
    hkClickThrough = { 4, '7' };
}

static std::wstring trimStr(const std::wstring& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n')) a++;
    size_t b = s.size();
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n')) b--;
    return s.substr(a, b - a);
}

static int parseIntOr(const std::wstring& v, int defVal) {
    if (v.empty()) return defVal;
    try {
        return std::stoi(v);
    } catch (...) {
        return defVal;
    }
}

static bool parseBoolZh(const std::wstring& v, bool defVal) {
    if (v == L"真" || v == L"1" || v == L"true" || v == L"True") return true;
    if (v == L"假" || v == L"0" || v == L"false" || v == L"False") return false;
    return defVal;
}

std::wstring AppConfig::serializeIni() const {
    std::wostringstream ss;
    ss << L"[字体]\r\n"
       << L"字体大小=" << fontSize << L"\r\n"
       << L"字体颜色=" << (unsigned long)fontColor << L"\r\n"
       << L"备选字体颜色=" << (unsigned long)altFontColor << L"\r\n"
       << L"使用备选字色=" << (useAltFontColor ? L"真" : L"假") << L"\r\n"
       << L"文字不透明度=" << textOpacity << L"\r\n"
       << L"字体变暗=" << (dimmed ? L"真" : L"假") << L"\r\n"
       << L"文字阴影=" << (textShadow ? L"真" : L"假") << L"\r\n"
       << L"字体名称=" << fontName << L"\r\n"
       << L"使用自定义底色=" << (useCustomBg ? L"真" : L"假") << L"\r\n"
       << L"自定义底色=" << (unsigned long)customBgColor << L"\r\n"
       << L"[窗口]\r\n"
       << L"窗口宽度=" << windowWidth << L"\r\n"
       << L"窗口高度=" << windowHeight << L"\r\n"
       << L"窗口X=" << windowX << L"\r\n"
       << L"窗口Y=" << windowY << L"\r\n"
       << L"[热键]\r\n"
       << L"RJ_鼠标中键=" << (middleMouseBoss ? 519 : 0) << L"\r\n"
       << L"字符键_上一页=" << hkPrevPage.vk << L"\r\n"
       << L"功能键_上一页=" << hkPrevPage.eMod << L"\r\n"
       << L"字符键_下一页=" << hkNextPage.vk << L"\r\n"
       << L"功能键_下一页=" << hkNextPage.eMod << L"\r\n"
       << L"字符键_Boss=" << hkBossKey.vk << L"\r\n"
       << L"功能键_Boss=" << hkBossKey.eMod << L"\r\n"
       << L"字符键_透明=" << hkDimText.vk << L"\r\n"
       << L"功能键_透明=" << hkDimText.eMod << L"\r\n"
       << L"功能键_增加书签=" << hkAddBm.eMod << L"\r\n"
       << L"字符键_增加书签=" << hkAddBm.vk << L"\r\n"
       << L"功能键_历史书签=" << hkHistoryBm.eMod << L"\r\n"
       << L"字符键_历史书签=" << hkHistoryBm.vk << L"\r\n"
       << L"功能键_切换字色=" << hkToggleColor.eMod << L"\r\n"
       << L"字符键_切换字色=" << hkToggleColor.vk << L"\r\n"
       << L"功能键_鼠标穿透=" << hkClickThrough.eMod << L"\r\n"
       << L"字符键_鼠标穿透=" << hkClickThrough.vk << L"\r\n"
       << L"[其他]\r\n"
       << L"标题栏=" << (showTitleBar ? L"真" : L"假") << L"\r\n"
       << L"纯字无干扰=" << (pureTextMode ? L"真" : L"假") << L"\r\n"
       << L"贴边隐藏=" << (mouseHide ? L"真" : L"假") << L"\r\n"
       << L"自动更新=假\r\n"
       << L"隐藏图标=" << (hideTaskbarIcon ? L"真" : L"假") << L"\r\n"
       << L"自动打开=" << (autoOpen ? L"真" : L"假") << L"\r\n"
       << L"透明模式=" << (transparentMode ? L"真" : L"假") << L"\r\n"
       << L"窗口置顶=" << (topMost ? L"真" : L"假") << L"\r\n"
       << L"自动翻页间隔=" << autoPageSec << L"\r\n";
    return ss.str();
}

void AppConfig::parseIni(const std::wstring& text) {
    std::wistringstream iss(text);
    std::wstring line;
    while (std::getline(iss, line)) {
        line = trimStr(line);
        if (line.empty() || line[0] == L'[' || line[0] == L';' || line[0] == L'#') continue;
        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring k = trimStr(line.substr(0, eq));
        std::wstring v = trimStr(line.substr(eq + 1));
        if (v.empty()) continue;

        if (k == L"字体大小")         fontSize = std::clamp(parseIntOr(v, fontSize), 6, 48);
        else if (k == L"字体颜色")    { try { fontColor = (COLORREF)std::stoul(v); } catch (...) {} }
        else if (k == L"备选字体颜色") { try { altFontColor = (COLORREF)std::stoul(v); } catch (...) {} }
        else if (k == L"使用备选字色") useAltFontColor = parseBoolZh(v, useAltFontColor);
        else if (k == L"文字不透明度") textOpacity = std::clamp(parseIntOr(v, textOpacity), 15, 100);
        else if (k == L"字体变暗")    dimmed = parseBoolZh(v, dimmed);
        else if (k == L"文字阴影")    textShadow = parseBoolZh(v, textShadow);
        else if (k == L"字体名称")    fontName = v;
        else if (k == L"使用自定义底色") useCustomBg = parseBoolZh(v, useCustomBg);
        else if (k == L"自定义底色")  { try { customBgColor = (COLORREF)std::stoul(v); } catch (...) {} }
        else if (k == L"窗口宽度")    windowWidth = std::clamp(parseIntOr(v, windowWidth), 220, 3840);
        else if (k == L"窗口高度")    windowHeight = std::clamp(parseIntOr(v, windowHeight), 60, 2160);
        else if (k == L"窗口X")       windowX = parseIntOr(v, CW_USEDEFAULT);
        else if (k == L"窗口Y")       windowY = parseIntOr(v, CW_USEDEFAULT);
        else if (k == L"RJ_鼠标中键") middleMouseBoss = (parseIntOr(v, 519) != 0);
        else if (k == L"字符键_上一页") hkPrevPage.vk = (UINT)parseIntOr(v, hkPrevPage.vk);
        else if (k == L"功能键_上一页") hkPrevPage.eMod = parseIntOr(v, hkPrevPage.eMod);
        else if (k == L"字符键_下一页") hkNextPage.vk = (UINT)parseIntOr(v, hkNextPage.vk);
        else if (k == L"功能键_下一页") hkNextPage.eMod = parseIntOr(v, hkNextPage.eMod);
        else if (k == L"字符键_Boss") hkBossKey.vk = (UINT)parseIntOr(v, hkBossKey.vk);
        else if (k == L"功能键_Boss") hkBossKey.eMod = parseIntOr(v, hkBossKey.eMod);
        else if (k == L"字符键_透明") hkDimText.vk = (UINT)parseIntOr(v, hkDimText.vk);
        else if (k == L"功能键_透明") hkDimText.eMod = parseIntOr(v, hkDimText.eMod);
        else if (k == L"功能键_增加书签") hkAddBm.eMod = parseIntOr(v, hkAddBm.eMod);
        else if (k == L"字符键_增加书签") hkAddBm.vk = (UINT)parseIntOr(v, hkAddBm.vk);
        else if (k == L"功能键_历史书签") hkHistoryBm.eMod = parseIntOr(v, hkHistoryBm.eMod);
        else if (k == L"字符键_历史书签") hkHistoryBm.vk = (UINT)parseIntOr(v, hkHistoryBm.vk);
        else if (k == L"功能键_切换字色") hkToggleColor.eMod = parseIntOr(v, hkToggleColor.eMod);
        else if (k == L"字符键_切换字色") hkToggleColor.vk = (UINT)parseIntOr(v, hkToggleColor.vk);
        else if (k == L"功能键_鼠标穿透") hkClickThrough.eMod = parseIntOr(v, hkClickThrough.eMod);
        else if (k == L"字符键_鼠标穿透") hkClickThrough.vk = (UINT)parseIntOr(v, hkClickThrough.vk);
        else if (k == L"标题栏")      showTitleBar = parseBoolZh(v, showTitleBar);
        else if (k == L"纯字无干扰")  pureTextMode = parseBoolZh(v, pureTextMode);
        else if (k == L"贴边隐藏")    mouseHide = parseBoolZh(v, mouseHide);
        else if (k == L"隐藏图标")    hideTaskbarIcon = parseBoolZh(v, hideTaskbarIcon);
        else if (k == L"自动打开")    autoOpen = parseBoolZh(v, autoOpen);
        else if (k == L"透明模式")    transparentMode = parseBoolZh(v, transparentMode);
        else if (k == L"窗口置顶")    topMost = parseBoolZh(v, topMost);
        else if (k == L"自动翻页间隔") autoPageSec = std::clamp(parseIntOr(v, autoPageSec), 1, 3600);
    }
}
