#pragma once
#include <windows.h>
#include "config.h"
#include <string>

// Simple single-field modal input dialog (for Jump Page, Jump Percent, Find Text, Auto-Page Interval)
bool showInputDialog(HWND owner,
                     const std::wstring& title,
                     const std::wstring& prompt,
                     std::wstring& inOutValue);

// Full 3-tab "通用设置" dialog (matching original DReader.exe: 常规与字体 / 热键设置 / 关于)
// Returns true if user clicked "保存设置" (cfg is updated in-place).
bool showSettingsDialog(HWND owner, AppConfig& cfg, bool& outResetAll);
