#pragma once

#define IDI_APP_ICON            101
#define IDM_CONTEXT_MENU        200

// Context Menu Command IDs (matching original DReader.exe 1:1)
#define ID_CMD_OPEN_FILE        1001
#define ID_CMD_ADD_BOOKMARK     1002
#define ID_CMD_HISTORY_BOOKMARK 1003
#define ID_CMD_JUMP_PAGE        1004
#define ID_CMD_JUMP_PERCENT     1005
#define ID_CMD_FIND_TEXT        1006
#define ID_CMD_AUTO_PAGE        1007
#define ID_CMD_RESIZE_MODE      1008
#define ID_CMD_TOGGLE_TRANSP    1009
#define ID_CMD_TOGGLE_TOPMOST   1010
#define ID_CMD_SETTINGS         1011
#define ID_CMD_EXIT             1012
#define ID_CMD_TOGGLE_COLOR     1013
#define ID_CMD_TOGGLE_CLICKTHRU 1014
#define ID_CMD_TOGGLE_PURETEXT  1015
#define ID_CMD_TOGGLE_SHADOW    1016
#define ID_CMD_OPACITY_UP       1017
#define ID_CMD_OPACITY_DOWN     1018
#define ID_CMD_TRAY_SHOW_HIDE   1019

// Global Hotkey IDs
#define HK_PREV_PAGE            2001
#define HK_NEXT_PAGE            2002
#define HK_BOSS_KEY             2003
#define HK_DIM_TEXT             2004
#define HK_ADD_BOOKMARK         2005
#define HK_HISTORY_BOOKMARK     2006
#define HK_TOGGLE_COLOR         2007
#define HK_CLICK_THROUGH        2008

// Timer IDs
#define TIMER_MOUSE_HIDE        3001
#define TIMER_AUTO_PAGE         3002

// Custom Window Messages
#define WM_APP_OPEN_FILE_COPY   (WM_APP + 1)
#define WM_APP_BOSS_TOGGLE      (WM_APP + 2)
#define WM_APP_WHEEL_PAGE       (WM_APP + 3)
#define WM_APP_DRAWER_JUMP_CHAP (WM_APP + 4)
#define WM_APP_DRAWER_OPEN_BM   (WM_APP + 5)
#define WM_APP_DRAWER_DEL_BM    (WM_APP + 6)
#define WM_APP_TRAY_ICON        (WM_APP + 7)
