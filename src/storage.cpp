#include "storage.h"
#include "encoding.h"
#include <shlobj.h>
#include <vector>
#include <cstring>

#pragma pack(push, 1)
struct OverlayTrailer {
    char     magic[8];      // "DRCFG002"
    uint32_t payloadLen;
    uint32_t crc32;
    uint64_t peBaseSize;
    uint64_t savedTime;     // FILETIME as uint64
};
#pragma pack(pop)

static const char MAGIC_STR[8] = { 'D','R','C','F','G','0','0','2' };
static const char* SEP_CONFIG    = "<<<DREADER_CONFIG>>>\n";
static const char* SEP_BOOKMARKS = "\n<<<DREADER_BOOKMARKS>>>\n";

uint32_t SingleFileStorage::crc32(const void* data, size_t len) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= p[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

uint64_t SingleFileStorage::nowFileTime64() {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    return (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}

std::wstring SingleFileStorage::getSelfExePath() {
    wchar_t buf[MAX_PATH * 4]{};
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    return std::wstring(buf, n);
}

std::wstring SingleFileStorage::getFallbackPath(const std::wstring& exePath, bool createDir) {
    wchar_t dir[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, dir))) {
        std::wstring p = std::wstring(dir) + L"\\DReader";
        if (createDir) CreateDirectoryW(p.c_str(), nullptr);
        std::wstring lower = exePath;
        for (wchar_t& ch : lower) {
            if (ch >= L'A' && ch <= L'Z') ch = (wchar_t)(ch - L'A' + L'a');
        }
        uint32_t h = crc32(lower.data(), lower.size() * sizeof(wchar_t));
        wchar_t name[64]{};
        wsprintfW(name, L"\\state_%08X.dat", h);
        return p + name;
    }
    return L"";
}

uint64_t SingleFileStorage::computePeBaseSize(HANDLE hFile) {
    LARGE_INTEGER zero{};
    if (!SetFilePointerEx(hFile, zero, nullptr, FILE_BEGIN)) return 0;

    IMAGE_DOS_HEADER dos{};
    DWORD rd = 0;
    if (!ReadFile(hFile, &dos, sizeof(dos), &rd, nullptr) || rd != sizeof(dos)) return 0;
    if (dos.e_magic != IMAGE_DOS_SIGNATURE) return 0;

    LARGE_INTEGER peOff{};
    peOff.QuadPart = dos.e_lfanew;
    if (!SetFilePointerEx(hFile, peOff, nullptr, FILE_BEGIN)) return 0;

    DWORD sig = 0;
    IMAGE_FILE_HEADER fh{};
    if (!ReadFile(hFile, &sig, sizeof(sig), &rd, nullptr) || sig != IMAGE_NT_SIGNATURE) return 0;
    if (!ReadFile(hFile, &fh, sizeof(fh), &rd, nullptr) || rd != sizeof(fh)) return 0;

    LARGE_INTEGER secOff{};
    secOff.QuadPart = (LONGLONG)dos.e_lfanew + 4 + sizeof(IMAGE_FILE_HEADER) + fh.SizeOfOptionalHeader;
    if (!SetFilePointerEx(hFile, secOff, nullptr, FILE_BEGIN)) return 0;

    uint64_t maxEnd = (uint64_t)secOff.QuadPart + (uint64_t)fh.NumberOfSections * sizeof(IMAGE_SECTION_HEADER);
    for (WORD i = 0; i < fh.NumberOfSections; ++i) {
        IMAGE_SECTION_HEADER sh{};
        if (!ReadFile(hFile, &sh, sizeof(sh), &rd, nullptr) || rd != sizeof(sh)) return 0;
        if (sh.SizeOfRawData > 0) {
            uint64_t end = (uint64_t)sh.PointerToRawData + (uint64_t)sh.SizeOfRawData;
            if (end > maxEnd) maxEnd = end;
        }
    }
    return maxEnd;
}

static bool readAllBytes(const std::wstring& path, std::string& out) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > 16 * 1024 * 1024) {
        CloseHandle(h);
        return false;
    }
    out.resize((size_t)sz.QuadPart);
    DWORD rd = 0;
    BOOL ok = ReadFile(h, out.data(), (DWORD)out.size(), &rd, nullptr);
    CloseHandle(h);
    if (!ok || rd != out.size()) {
        out.clear();
        return false;
    }
    return true;
}

static bool readOverlayFromExe(const std::wstring& exePath, std::string& payload, uint64_t& savedTime) {
    payload.clear();
    savedTime = 0;
    HANDLE h = CreateFileW(exePath.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER fsz{};
    if (!GetFileSizeEx(h, &fsz) || fsz.QuadPart < (LONGLONG)sizeof(OverlayTrailer)) {
        CloseHandle(h);
        return false;
    }

    LARGE_INTEGER pos{};
    pos.QuadPart = fsz.QuadPart - (LONGLONG)sizeof(OverlayTrailer);
    OverlayTrailer tr{};
    DWORD rd = 0;
    if (!SetFilePointerEx(h, pos, nullptr, FILE_BEGIN) ||
        !ReadFile(h, &tr, sizeof(tr), &rd, nullptr) || rd != sizeof(tr)) {
        CloseHandle(h);
        return false;
    }

    if (std::memcmp(tr.magic, MAGIC_STR, 8) != 0 ||
        tr.payloadLen > 8 * 1024 * 1024 ||
        tr.peBaseSize + tr.payloadLen + sizeof(OverlayTrailer) != (uint64_t)fsz.QuadPart) {
        CloseHandle(h);
        return false;
    }

    payload.resize(tr.payloadLen);
    pos.QuadPart = (LONGLONG)tr.peBaseSize;
    if (!SetFilePointerEx(h, pos, nullptr, FILE_BEGIN) ||
        !ReadFile(h, payload.data(), tr.payloadLen, &rd, nullptr) || rd != tr.payloadLen) {
        CloseHandle(h);
        payload.clear();
        return false;
    }
    CloseHandle(h);

    // Verify CRC32
    uint32_t calc = 0xFFFFFFFFu;
    for (unsigned char c : payload) {
        calc ^= c;
        for (int b = 0; b < 8; ++b) calc = (calc >> 1) ^ (0xEDB88320u & (0u - (calc & 1u)));
    }
    calc = ~calc;
    if (calc != tr.crc32) {
        payload.clear();
        return false;
    }

    savedTime = tr.savedTime;
    return true;
}

static bool readWrappedStream(const std::wstring& path, std::string& payload, uint64_t& savedTime) {
    std::string raw;
    if (!readAllBytes(path, raw) || raw.size() < sizeof(OverlayTrailer)) return false;
    OverlayTrailer tr{};
    std::memcpy(&tr, raw.data() + raw.size() - sizeof(OverlayTrailer), sizeof(tr));
    if (std::memcmp(tr.magic, MAGIC_STR, 8) != 0 ||
        tr.payloadLen + sizeof(OverlayTrailer) != raw.size()) {
        return false;
    }
    payload.assign(raw.data(), tr.payloadLen);
    uint32_t calc = 0xFFFFFFFFu;
    for (unsigned char c : payload) {
        calc ^= c;
        for (int b = 0; b < 8; ++b) calc = (calc >> 1) ^ (0xEDB88320u & (0u - (calc & 1u)));
    }
    if (~calc != tr.crc32) {
        payload.clear();
        return false;
    }
    savedTime = tr.savedTime;
    return true;
}

static bool writeWrappedStream(const std::wstring& path, const std::string& payload, uint64_t savedTime) {
    OverlayTrailer tr{};
    std::memcpy(tr.magic, MAGIC_STR, 8);
    tr.payloadLen = (uint32_t)payload.size();
    uint32_t calc = 0xFFFFFFFFu;
    for (unsigned char c : payload) {
        calc ^= c;
        for (int b = 0; b < 8; ++b) calc = (calc >> 1) ^ (0xEDB88320u & (0u - (calc & 1u)));
    }
    tr.crc32 = ~calc;
    tr.peBaseSize = 0;
    tr.savedTime = savedTime;

    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    BOOL ok1 = payload.empty() ? TRUE : WriteFile(h, payload.data(), (DWORD)payload.size(), &wr, nullptr);
    BOOL ok2 = WriteFile(h, &tr, sizeof(tr), &wr, nullptr);
    CloseHandle(h);
    return ok1 && ok2;
}

std::string SingleFileStorage::buildPayload(const AppConfig& cfg, const BookmarkStore& bm) {
    std::wstring w = utf8ToWide(SEP_CONFIG) + cfg.serializeIni()
                   + utf8ToWide(SEP_BOOKMARKS) + bm.serialize();
    return wideToUtf8(w);
}

bool SingleFileStorage::parsePayload(const std::string& payload, AppConfig& cfg, BookmarkStore& bm) {
    size_t cPos = payload.find(SEP_CONFIG);
    size_t bPos = payload.find(SEP_BOOKMARKS);
    if (cPos == std::string::npos || bPos == std::string::npos || bPos < cPos) return false;

    std::string cfgUtf8 = payload.substr(cPos + std::strlen(SEP_CONFIG), bPos - (cPos + std::strlen(SEP_CONFIG)));
    std::string bmUtf8  = payload.substr(bPos + std::strlen(SEP_BOOKMARKS));

    cfg.parseIni(utf8ToWide(cfgUtf8));
    bm.parse(utf8ToWide(bmUtf8));
    return true;
}

void SingleFileStorage::cleanupOldTempHelpers() {
    wchar_t tmpDir[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, tmpDir)) return;
    const wchar_t* patterns[] = { L"dr_commit_*.exe", L"dr_state_*.bin" };
    for (const wchar_t* pat : patterns) {
        std::wstring query = std::wstring(tmpDir) + pat;
        WIN32_FIND_DATAW fd{};
        HANDLE hf = FindFirstFileW(query.c_str(), &fd);
        if (hf == INVALID_HANDLE_VALUE) continue;
        do {
            std::wstring fp = std::wstring(tmpDir) + fd.cFileName;
            DeleteFileW(fp.c_str()); // silently skips if another commit is currently running
        } while (FindNextFileW(hf, &fd));
        FindClose(hf);
    }
}

bool SingleFileStorage::loadState(AppConfig& cfg, BookmarkStore& bm) {
    std::wstring self = getSelfExePath();

    std::string bestPayload;
    uint64_t bestTime = 0;

    // 1. Primary: PE overlay inside DReader.exe itself
    std::string pExe; uint64_t tExe = 0;
    if (readOverlayFromExe(self, pExe, tExe)) {
        bestPayload = std::move(pExe);
        bestTime = tExe;
    }

    // 2. Crash-safe live mirror: NTFS ADS on DReader.exe:drstate
    std::string pAds; uint64_t tAds = 0;
    if (readWrappedStream(self + L":drstate", pAds, tAds) && tAds > bestTime) {
        bestPayload = std::move(pAds);
        bestTime = tAds;
    }

    // 3. Fallback (only for this exact exe path, if exe was in read-only directory)
    std::wstring fb = getFallbackPath(self, false);
    if (!fb.empty()) {
        std::string pFb; uint64_t tFb = 0;
        if (readWrappedStream(fb, pFb, tFb) && tFb > bestTime) {
            bestPayload = std::move(pFb);
            bestTime = tFb;
        }
    }

    if (!bestPayload.empty() && parsePayload(bestPayload, cfg, bm)) {
        return true;
    }

    // 4. One-time seamless migration if legacy Ebook.ini / Bookmark.lst sit beside the exe
    size_t sl = self.find_last_of(L"\\/");
    if (sl != std::wstring::npos) {
        std::wstring dir = self.substr(0, sl + 1);
        std::string raw;
        bool imported = false;
        if (readAllBytes(dir + L"Ebook.ini", raw)) {
            std::wstring w;
            if (decodeBytesToWide(reinterpret_cast<const uint8_t*>(raw.data()), raw.size(), w)) {
                cfg.parseIni(w);
                imported = true;
            }
        }
        if (readAllBytes(dir + L"Bookmark.lst", raw)) {
            std::wstring w;
            if (decodeBytesToWide(reinterpret_cast<const uint8_t*>(raw.data()), raw.size(), w)) {
                bm.parse(w);
                imported = true;
            }
        }
        if (imported) return true;
    }

    return false;
}

void SingleFileStorage::saveLiveMirror(const AppConfig& cfg, const BookmarkStore& bm) {
    std::wstring self = getSelfExePath();
    std::string payload = buildPayload(cfg, bm);
    uint64_t ts = nowFileTime64();

    // Try NTFS Alternate Data Stream first (zero visible files, instant, works while running)
    if (!writeWrappedStream(self + L":drstate", payload, ts)) {
        // Fallback ONLY if non-NTFS or read-only directory
        std::wstring fb = getFallbackPath(self, true);
        if (!fb.empty()) writeWrappedStream(fb, payload, ts);
    }
}

void SingleFileStorage::commitOnExit(const AppConfig& cfg, const BookmarkStore& bm) {
    std::wstring self = getSelfExePath();
    std::string payload = buildPayload(cfg, bm);
    uint64_t ts = nowFileTime64();

    // Always refresh ADS too so timestamp matches
    writeWrappedStream(self + L":drstate", payload, ts);

    // Quick check if target folder/exe is writable (skip helper if read-only)
    DWORD attr = GetFileAttributesW(self.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_READONLY)) {
        std::wstring fb = getFallbackPath(self, true);
        if (!fb.empty()) writeWrappedStream(fb, payload, ts);
        return;
    }

    wchar_t tmpDir[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, tmpDir)) return;

    DWORD pid = GetCurrentProcessId();
    wchar_t helperExe[MAX_PATH]{};
    wchar_t stateFile[MAX_PATH]{};
    wsprintfW(helperExe, L"%sdr_commit_%lu.exe", tmpDir, pid);
    wsprintfW(stateFile, L"%sdr_state_%lu.bin", tmpDir, pid);

    if (!writeWrappedStream(stateFile, payload, ts)) return;
    if (!CopyFileW(self.c_str(), helperExe, FALSE)) {
        DeleteFileW(stateFile);
        return;
    }

    // Spawn invisible commit worker that waits for this process to exit and writes the PE overlay
    std::wstring cmd = L"\"" + std::wstring(helperExe) + L"\" --commit "
                     + std::to_wstring(pid)
                     + L" \"" + self + L"\" \"" + stateFile + L"\"";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(helperExe, cmd.data(), nullptr, nullptr, FALSE,
                       CREATE_NO_WINDOW | DETACHED_PROCESS, nullptr, tmpDir, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else {
        DeleteFileW(stateFile);
        DeleteFileW(helperExe);
    }
}

int SingleFileStorage::runCommitWorker(DWORD parentPid, const std::wstring& targetExe, const std::wstring& payloadFile) {
    // Wait for parent DReader.exe to completely exit so Windows releases its image lock
    HANDLE hParent = OpenProcess(SYNCHRONIZE, FALSE, parentPid);
    if (hParent) {
        WaitForSingleObject(hParent, 8000);
        CloseHandle(hParent);
    }

    std::string payload;
    uint64_t savedTime = 0;
    if (!readWrappedStream(payloadFile, payload, savedTime)) {
        DeleteFileW(payloadFile.c_str());
        return 1;
    }

    // Retry briefly in case Defender/indexer holds a transient read lock right after exit
    HANDLE hTarget = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 30; ++attempt) {
        hTarget = CreateFileW(targetExe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hTarget != INVALID_HANDLE_VALUE) break;
        Sleep(50);
    }

    if (hTarget == INVALID_HANDLE_VALUE) {
        // Fallback to LocalAppData so user never loses settings even on read-only path
        std::wstring fb = getFallbackPath(targetExe, true);
        if (!fb.empty()) writeWrappedStream(fb, payload, savedTime);
        DeleteFileW(payloadFile.c_str());
        return 2;
    }

    uint64_t peBase = computePeBaseSize(hTarget);
    bool committed = false;
    if (peBase >= 512) {
        OverlayTrailer tr{};
        std::memcpy(tr.magic, MAGIC_STR, 8);
        tr.payloadLen = (uint32_t)payload.size();
        tr.crc32 = crc32(payload.data(), payload.size());
        tr.peBaseSize = peBase;
        tr.savedTime = savedTime;

        LARGE_INTEGER pos{};
        pos.QuadPart = (LONGLONG)peBase;
        DWORD wr = 0;
        if (SetFilePointerEx(hTarget, pos, nullptr, FILE_BEGIN)) {
            bool ok = true;
            if (!payload.empty()) {
                ok = WriteFile(hTarget, payload.data(), (DWORD)payload.size(), &wr, nullptr) && wr == payload.size();
            }
            if (ok && WriteFile(hTarget, &tr, sizeof(tr), &wr, nullptr) && wr == sizeof(tr)) {
                SetEndOfFile(hTarget);
                committed = true;
            }
        }
    }
    CloseHandle(hTarget);
    if (committed) {
        std::wstring fb = getFallbackPath(targetExe, false);
        if (!fb.empty()) DeleteFileW(fb.c_str());
    }
    DeleteFileW(payloadFile.c_str());
    return 0;
}
