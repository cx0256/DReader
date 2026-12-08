#pragma once
#include "config.h"
#include "bookmark.h"
#include <windows.h>
#include <string>

// True single-file portable persistence:
// - Stores AppConfig + BookmarkStore directly inside DReader.exe's trailing PE overlay
//   so ZERO external files (.ini / .lst / .dll) are created in the user's folder, and
//   moving/copying DReader.exe anywhere (USB, cloud, WeChat) carries all settings & bookmarks!
// - While running, mirrors updates live to NTFS Alternate Data Stream (DReader.exe:drstate)
//   for zero-clutter crash safety, then commits into DReader.exe's PE overlay cleanly on exit.
class SingleFileStorage {
public:
    static std::wstring getSelfExePath();

    // Clean up any leftover temp commit workers from previous runs
    static void cleanupOldTempHelpers();

    // Load config & bookmarks from self PE overlay (or newer ADS / fallback / one-time legacy import)
    static bool loadState(AppConfig& cfg, BookmarkStore& bm);

    // Live crash-safe save while running (writes to NTFS ADS; zero visible files in folder!)
    static void saveLiveMirror(const AppConfig& cfg, const BookmarkStore& bm);

    // Commit state directly into DReader.exe's PE overlay on exit
    static void commitOnExit(const AppConfig& cfg, const BookmarkStore& bm);

    // Invoked when launched as temp helper: --commit <parentPid> <targetExe> <payloadFile>
    static int runCommitWorker(DWORD parentPid, const std::wstring& targetExe, const std::wstring& payloadFile);

private:
    static std::string buildPayload(const AppConfig& cfg, const BookmarkStore& bm);
    static bool parsePayload(const std::string& payload, AppConfig& cfg, BookmarkStore& bm);
    static uint32_t crc32(const void* data, size_t len);
    static uint64_t computePeBaseSize(HANDLE hFile);
    static uint64_t nowFileTime64();
    static std::wstring getFallbackPath(const std::wstring& exePath, bool createDir);
};
