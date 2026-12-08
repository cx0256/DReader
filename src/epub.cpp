#include "epub.h"
#include "encoding.h"
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <algorithm>

namespace {

// ---- Minimal RFC 1951 DEFLATE decompressor ----
struct BitReader {
    const uint8_t* data;
    size_t len;
    size_t bytePos = 0;
    uint32_t bitBuf = 0;
    int bitCnt = 0;

    bool fill(int need) {
        while (bitCnt < need) {
            if (bytePos >= len) return false;
            bitBuf |= (uint32_t)data[bytePos++] << bitCnt;
            bitCnt += 8;
        }
        return true;
    }

    uint32_t readBits(int n) {
        if (n == 0) return 0;
        if (!fill(n)) return 0;
        uint32_t v = bitBuf & ((1u << n) - 1u);
        bitBuf >>= n;
        bitCnt -= n;
        return v;
    }

    void alignByte() {
        int drop = bitCnt & 7;
        bitBuf >>= drop;
        bitCnt -= drop;
    }
};

struct HuffTable {
    static constexpr int MAX_BITS = 15;
    int count[MAX_BITS + 1]{};
    int symbol[288]{};
    int maxBits = 0;

    bool build(const int* lengths, int numSyms) {
        std::memset(count, 0, sizeof(count));
        maxBits = 0;
        for (int i = 0; i < numSyms; ++i) {
            int l = lengths[i];
            if (l < 0 || l > MAX_BITS) return false;
            if (l > 0) {
                count[l]++;
                if (l > maxBits) maxBits = l;
            }
        }
        if (maxBits == 0) return true;

        int offsets[MAX_BITS + 1]{};
        int sum = 0;
        for (int b = 1; b <= MAX_BITS; ++b) {
            offsets[b] = sum;
            sum += count[b];
        }
        for (int i = 0; i < numSyms; ++i) {
            int l = lengths[i];
            if (l > 0) symbol[offsets[l]++] = i;
        }
        return true;
    }

    int decode(BitReader& br) const {
        int code = 0;
        int first = 0;
        int index = 0;
        for (int len = 1; len <= maxBits; ++len) {
            if (!br.fill(1)) return -1;
            code |= (int)(br.bitBuf & 1u);
            br.bitBuf >>= 1;
            br.bitCnt--;
            int c = count[len];
            if (code - c < first) return symbol[index + (code - first)];
            index += c;
            first = (first + c) << 1;
            code <<= 1;
        }
        return -1;
    }
};

bool inflateRaw(const uint8_t* src, size_t srcLen, std::vector<uint8_t>& dst, size_t expectedSize) {
    dst.clear();
    if (expectedSize > 0 && expectedSize < 64 * 1024 * 1024) dst.reserve(expectedSize);
    BitReader br{ src, srcLen };

    static const int lenBase[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
        35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static const int lenExtra[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,
        3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    static const int distBase[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,
        257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
    };
    static const int distExtra[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,
        7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };
    static const int clOrder[19] = {
        16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
    };

    bool bfinal = false;
    while (!bfinal) {
        if (!br.fill(3)) return false;
        bfinal = br.readBits(1) != 0;
        uint32_t btype = br.readBits(2);
        if (btype == 0) {
            br.alignByte();
            uint16_t len = (uint16_t)br.readBits(16);
            uint16_t nlen = (uint16_t)br.readBits(16);
            if ((uint16_t)(len ^ nlen) != 0xFFFF) return false;
            if (br.bytePos + len > br.len) return false;
            dst.insert(dst.end(), br.data + br.bytePos, br.data + br.bytePos + len);
            br.bytePos += len;
        } else if (btype == 1 || btype == 2) {
            HuffTable litLenTbl, distTbl;
            if (btype == 1) {
                int ll[288], dl[32];
                for (int i = 0; i <= 143; ++i) ll[i] = 8;
                for (int i = 144; i <= 255; ++i) ll[i] = 9;
                for (int i = 256; i <= 279; ++i) ll[i] = 7;
                for (int i = 280; i <= 287; ++i) ll[i] = 8;
                for (int i = 0; i < 32; ++i) dl[i] = 5;
                litLenTbl.build(ll, 288);
                distTbl.build(dl, 32);
            } else {
                int hlit  = (int)br.readBits(5) + 257;
                int hdist = (int)br.readBits(5) + 1;
                int hclen = (int)br.readBits(4) + 4;
                if (hlit > 286 || hdist > 30) return false;
                int clLens[19]{};
                for (int i = 0; i < hclen; ++i) clLens[clOrder[i]] = (int)br.readBits(3);
                HuffTable clTbl;
                if (!clTbl.build(clLens, 19)) return false;
                int lengths[320]{};
                int idx = 0;
                int total = hlit + hdist;
                while (idx < total) {
                    int sym = clTbl.decode(br);
                    if (sym < 0) return false;
                    if (sym < 16) {
                        lengths[idx++] = sym;
                    } else if (sym == 16) {
                        if (idx == 0) return false;
                        int rep = (int)br.readBits(2) + 3;
                        int val = lengths[idx - 1];
                        while (rep-- > 0 && idx < total) lengths[idx++] = val;
                    } else if (sym == 17) {
                        int rep = (int)br.readBits(3) + 3;
                        while (rep-- > 0 && idx < total) lengths[idx++] = 0;
                    } else if (sym == 18) {
                        int rep = (int)br.readBits(7) + 11;
                        while (rep-- > 0 && idx < total) lengths[idx++] = 0;
                    } else {
                        return false;
                    }
                }
                if (!litLenTbl.build(lengths, hlit)) return false;
                if (!distTbl.build(lengths + hlit, hdist)) return false;
            }

            while (true) {
                int sym = litLenTbl.decode(br);
                if (sym < 0) return false;
                if (sym < 256) {
                    dst.push_back((uint8_t)sym);
                } else if (sym == 256) {
                    break;
                } else {
                    int li = sym - 257;
                    if (li < 0 || li >= 29) return false;
                    int length = lenBase[li] + (int)br.readBits(lenExtra[li]);
                    int di = distTbl.decode(br);
                    if (di < 0 || di >= 30) return false;
                    size_t dist = (size_t)distBase[di] + (size_t)br.readBits(distExtra[di]);
                    if (dist == 0 || dist > dst.size()) return false;
                    size_t pos = dst.size() - dist;
                    for (int k = 0; k < length; ++k) {
                        dst.push_back(dst[pos + k]);
                    }
                }
            }
        } else {
            return false;
        }
    }
    return true;
}

// ---- Minimal ZIP reader ----
struct ZipEntry {
    uint16_t method = 0;
    uint32_t compSize = 0;
    uint32_t uncompSize = 0;
    uint32_t localHeaderOffset = 0;
};

static uint16_t rd16(const uint8_t* p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
static uint32_t rd32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static std::string toLowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c == '\\') c = '/';
    }
    return s;
}

class ZipArchive {
public:
    std::vector<uint8_t> data;
    std::unordered_map<std::string, ZipEntry> entries;

    bool open(const std::wstring& path) {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER sz{};
        if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 22 || sz.QuadPart > 128 * 1024 * 1024) {
            CloseHandle(h);
            return false;
        }
        data.resize((size_t)sz.QuadPart);
        DWORD total = 0;
        while (total < data.size()) {
            DWORD got = 0;
            if (!ReadFile(h, data.data() + total, (DWORD)(data.size() - total), &got, nullptr) || got == 0) break;
            total += got;
        }
        CloseHandle(h);
        if (total != data.size()) return false;

        // Locate End of Central Directory (PK\x05\x06)
        size_t minOff = (data.size() > 65557) ? (data.size() - 65557) : 0;
        size_t eocd = std::string::npos;
        for (size_t i = data.size() - 22; ; --i) {
            if (rd32(data.data() + i) == 0x06054b50u) {
                eocd = i;
                break;
            }
            if (i == minOff) break;
        }
        if (eocd == std::string::npos) return false;

        uint16_t count = rd16(data.data() + eocd + 10);
        uint32_t cdOff = rd32(data.data() + eocd + 16);
        size_t pos = cdOff;
        for (uint16_t i = 0; i < count && pos + 46 <= data.size(); ++i) {
            if (rd32(data.data() + pos) != 0x02014b50u) break;
            ZipEntry e;
            e.method = rd16(data.data() + pos + 10);
            e.compSize = rd32(data.data() + pos + 20);
            e.uncompSize = rd32(data.data() + pos + 24);
            uint16_t nlen = rd16(data.data() + pos + 28);
            uint16_t xlen = rd16(data.data() + pos + 30);
            uint16_t clen = rd16(data.data() + pos + 32);
            e.localHeaderOffset = rd32(data.data() + pos + 42);
            if (pos + 46 + nlen > data.size()) break;
            std::string name(reinterpret_cast<const char*>(data.data() + pos + 46), nlen);
            entries[toLowerAscii(name)] = e;
            pos += 46 + nlen + xlen + clen;
        }
        return !entries.empty();
    }

    bool extract(const std::string& rawName, std::vector<uint8_t>& out) const {
        auto it = entries.find(toLowerAscii(rawName));
        if (it == entries.end()) return false;
        const ZipEntry& e = it->second;
        if (e.localHeaderOffset + 30 > data.size()) return false;
        const uint8_t* lh = data.data() + e.localHeaderOffset;
        if (rd32(lh) != 0x04034b50u) return false;
        uint16_t nlen = rd16(lh + 26);
        uint16_t xlen = rd16(lh + 28);
        size_t dataOff = (size_t)e.localHeaderOffset + 30 + nlen + xlen;
        if (dataOff + e.compSize > data.size()) return false;
        if (e.method == 0) {
            out.assign(data.data() + dataOff, data.data() + dataOff + e.compSize);
            return true;
        }
        if (e.method == 8) {
            return inflateRaw(data.data() + dataOff, e.compSize, out, e.uncompSize);
        }
        return false;
    }
};

static std::string extractAttr(const std::string& tag, const std::string& attr) {
    std::string lowTag = toLowerAscii(tag);
    std::string key = attr + "=";
    size_t pos = lowTag.find(key);
    if (pos == std::string::npos) return "";
    pos += key.size();
    while (pos < tag.size() && (tag[pos] == ' ' || tag[pos] == '\t')) ++pos;
    if (pos >= tag.size()) return "";
    char q = tag[pos];
    if (q == '"' || q == '\'') {
        size_t end = tag.find(q, pos + 1);
        if (end != std::string::npos) return tag.substr(pos + 1, end - pos - 1);
    }
    return "";
}

static std::string urlDecode(const std::string& s) {
    std::string r;
    r.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            auto hexVal = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            int h1 = hexVal(s[i + 1]), h2 = hexVal(s[i + 2]);
            if (h1 >= 0 && h2 >= 0) {
                r.push_back((char)((h1 << 4) | h2));
                i += 2;
                continue;
            }
        }
        r.push_back(s[i]);
    }
    return r;
}

static std::wstring decodeHtmlEntities(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'&') {
            size_t semi = s.find(L';', i + 1);
            if (semi != std::wstring::npos && semi - i <= 10) {
                std::wstring ent = s.substr(i + 1, semi - i - 1);
                if (ent == L"nbsp")   { out.push_back(L' '); i = semi; continue; }
                if (ent == L"ensp")   { out.push_back(L' '); i = semi; continue; }
                if (ent == L"emsp")   { out.push_back(L'\u3000'); i = semi; continue; }
                if (ent == L"lt")     { out.push_back(L'<'); i = semi; continue; }
                if (ent == L"gt")     { out.push_back(L'>'); i = semi; continue; }
                if (ent == L"amp")    { out.push_back(L'&'); i = semi; continue; }
                if (ent == L"quot")   { out.push_back(L'"'); i = semi; continue; }
                if (ent == L"apos")   { out.push_back(L'\''); i = semi; continue; }
                if (ent == L"mdash")  { out.push_back(L'\u2014'); i = semi; continue; }
                if (ent == L"ndash")  { out.push_back(L'\u2013'); i = semi; continue; }
                if (ent == L"ldquo")  { out.push_back(L'\u201C'); i = semi; continue; }
                if (ent == L"rdquo")  { out.push_back(L'\u201D'); i = semi; continue; }
                if (ent == L"lsquo")  { out.push_back(L'\u2018'); i = semi; continue; }
                if (ent == L"rsquo")  { out.push_back(L'\u2019'); i = semi; continue; }
                if (ent == L"hellip") { out.push_back(L'\u2026'); i = semi; continue; }
                if (ent == L"middot") { out.push_back(L'\u00B7'); i = semi; continue; }
                if (ent == L"bull")   { out.push_back(L'\u2022'); i = semi; continue; }
                if (ent == L"laquo")  { out.push_back(L'\u00AB'); i = semi; continue; }
                if (ent == L"raquo")  { out.push_back(L'\u00BB'); i = semi; continue; }
                if (ent == L"copy")   { out.push_back(L'\u00A9'); i = semi; continue; }
                if (ent == L"reg")    { out.push_back(L'\u00AE'); i = semi; continue; }
                if (ent == L"trade")  { out.push_back(L'\u2122'); i = semi; continue; }
                if (ent == L"times")  { out.push_back(L'\u00D7'); i = semi; continue; }
                if (ent == L"divide") { out.push_back(L'\u00F7'); i = semi; continue; }
                if (ent == L"deg")    { out.push_back(L'\u00B0'); i = semi; continue; }
                if (!ent.empty() && ent[0] == L'#') {
                    try {
                        uint32_t cp = (ent.size() > 1 && (ent[1] == L'x' || ent[1] == L'X'))
                                      ? std::stoul(ent.substr(2), nullptr, 16)
                                      : std::stoul(ent.substr(1), nullptr, 10);
                        if (cp > 0 && cp <= 0xFFFF) { out.push_back((wchar_t)cp); i = semi; continue; }
                        if (cp > 0xFFFF && cp <= 0x10FFFF) {
                            cp -= 0x10000;
                            out.push_back((wchar_t)(0xD800 + (cp >> 10)));
                            out.push_back((wchar_t)(0xDC00 + (cp & 0x3FF)));
                            i = semi;
                            continue;
                        }
                    } catch (...) {}
                }
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

static std::wstring htmlToPlainText(const std::wstring& html, std::wstring& outTitle) {
    std::wstring out;
    out.reserve(html.size() / 2);
    bool inTag = false;
    bool skipBlock = false;
    std::wstring curTag;
    bool captureTitle = false;
    std::wstring headingBuf;

    for (size_t i = 0; i < html.size(); ++i) {
        wchar_t c = html[i];
        if (c == L'<') {
            inTag = true;
            curTag.clear();
            continue;
        }
        if (inTag) {
            if (c == L'>') {
                inTag = false;
                std::wstring lt = curTag;
                for (auto& ch : lt) if (ch >= L'A' && ch <= L'Z') ch = (wchar_t)(ch + 32);
                // Trim leading spaces
                size_t s0 = 0; while (s0 < lt.size() && lt[s0] == L' ') ++s0;
                lt = lt.substr(s0);
                // Extract tag name
                size_t sp = 0; while (sp < lt.size() && lt[sp] != L' ' && lt[sp] != L'\t' && lt[sp] != L'/' && lt[sp] != L'\r' && lt[sp] != L'\n') ++sp;
                std::wstring tname = lt.substr(0, sp);
                bool closing = (!lt.empty() && lt[0] == L'/');
                if (closing) {
                    size_t sp2 = 1; while (sp2 < lt.size() && lt[sp2] != L' ' && lt[sp2] != L'\t') ++sp2;
                    tname = lt.substr(1, sp2 - 1);
                }

                if (tname == L"style" || tname == L"script" || tname == L"head") {
                    skipBlock = !closing;
                } else if (tname == L"h1" || tname == L"h2" || tname == L"h3") {
                    if (!closing && outTitle.empty()) {
                        captureTitle = true;
                        headingBuf.clear();
                    } else if (closing && captureTitle) {
                        captureTitle = false;
                        outTitle = decodeHtmlEntities(headingBuf);
                    }
                    if (closing) out.push_back(L'\n');
                } else if (tname == L"p" || tname == L"div" || tname == L"br" || tname == L"li" || tname == L"tr") {
                    if (closing || tname == L"br") out.push_back(L'\n');
                }
            } else {
                if (curTag.size() < 64) curTag.push_back(c);
            }
            continue;
        }
        if (skipBlock) continue;
        if (c == L'\r' || c == L'\n') c = L' ';
        out.push_back(c);
        if (captureTitle && headingBuf.size() < 120) headingBuf.push_back(c);
    }
    return normalizeNovelText(decodeHtmlEntities(out), true);
}

} // namespace

bool loadEpubFile(const std::wstring& path,
                  std::wstring& outFullText,
                  std::vector<EpubChapter>& outChapters) {
    outFullText.clear();
    outChapters.clear();

    ZipArchive zip;
    if (!zip.open(path)) return false;

    // 1. Find OPF path from META-INF/container.xml
    std::string opfPath;
    std::vector<uint8_t> buf;
    if (zip.extract("META-INF/container.xml", buf)) {
        std::string xml(reinterpret_cast<const char*>(buf.data()), buf.size());
        size_t p = toLowerAscii(xml).find("full-path");
        if (p != std::string::npos) {
            size_t lt = xml.rfind('<', p);
            size_t gt = xml.find('>', p);
            if (lt != std::string::npos && gt != std::string::npos) {
                opfPath = extractAttr(xml.substr(lt, gt - lt + 1), "full-path");
            }
        }
    }
    if (opfPath.empty()) {
        for (const auto& kv : zip.entries) {
            if (kv.first.size() > 4 && kv.first.substr(kv.first.size() - 4) == ".opf") {
                opfPath = kv.first;
                break;
            }
        }
    }
    if (opfPath.empty() || !zip.extract(opfPath, buf)) return false;

    std::string baseDir;
    size_t sl = opfPath.find_last_of('/');
    if (sl != std::string::npos) baseDir = opfPath.substr(0, sl + 1);

    std::string opfXml(reinterpret_cast<const char*>(buf.data()), buf.size());
    std::unordered_map<std::string, std::string> idToHref;
    std::vector<std::string> spineFiles;

    // Parse <item id="..." href="..."/> and <itemref idref="..."/>
    size_t pos = 0;
    while ((pos = opfXml.find('<', pos)) != std::string::npos) {
        size_t gt = opfXml.find('>', pos);
        if (gt == std::string::npos) break;
        std::string tag = opfXml.substr(pos, gt - pos + 1);
        std::string ltag = toLowerAscii(tag);
        if (ltag.rfind("<item ", 0) == 0 || ltag.rfind("<item\t", 0) == 0 || ltag.rfind("<item\r", 0) == 0 || ltag.rfind("<item\n", 0) == 0) {
            std::string id = extractAttr(tag, "id");
            std::string href = urlDecode(extractAttr(tag, "href"));
            if (!id.empty() && !href.empty()) idToHref[id] = baseDir + href;
        } else if (ltag.rfind("<itemref ", 0) == 0 || ltag.rfind("<itemref\t", 0) == 0) {
            std::string idref = extractAttr(tag, "idref");
            auto it = idToHref.find(idref);
            if (it != idToHref.end()) spineFiles.push_back(it->second);
        }
        pos = gt + 1;
    }

    // Fallback: if spine empty, take all html/xhtml files sorted by name
    if (spineFiles.empty()) {
        for (const auto& kv : zip.entries) {
            if (kv.first.find(".htm") != std::string::npos) spineFiles.push_back(kv.first);
        }
        std::sort(spineFiles.begin(), spineFiles.end());
    }

    for (const auto& href : spineFiles) {
        std::vector<uint8_t> htmlBytes;
        if (!zip.extract(href, htmlBytes) || htmlBytes.empty()) continue;
        std::wstring htmlW;
        if (!decodeBytesToWide(htmlBytes.data(), htmlBytes.size(), htmlW)) continue;
        std::wstring chapTitle;
        std::wstring plain = htmlToPlainText(htmlW, chapTitle);
        if (plain.empty()) continue;

        if (!chapTitle.empty()) {
            // Trim whitespace
            while (!chapTitle.empty() && chapTitle.front() == L' ') chapTitle.erase(chapTitle.begin());
            while (!chapTitle.empty() && chapTitle.back() == L' ') chapTitle.pop_back();
            if (!chapTitle.empty()) {
                outChapters.push_back({ chapTitle, outFullText.size() });
            }
        }
        outFullText += plain;
        if (!outFullText.empty() && outFullText.back() != L'\n') outFullText.push_back(L'\n');
    }

    return !outFullText.empty();
}
