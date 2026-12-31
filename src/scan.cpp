// 야문 파일 정리기 - 찾기·옮기기·되돌리기 엔진
#include "scan.h"
#include "rename.h"
#include <shellapi.h>
#include <regex>
#include "archive.h"
#include "epub.h"
#include "doctext.h"
#define XXH_INLINE_ALL
#include "xxhash.h"
#include <cstdio>
#include "jpeg/jpeglib.h"
#include <csetjmp>
#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <winioctl.h>
#include <algorithm>
#include <array>
#include <map>
#include <cmath>
#include <cwchar>
#include <functional>
#include <thread>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
using std::wstring;
typedef std::u32string U32;
#include "decode.inc"
#include "trad_simp.inc"

const wchar_t kRecoverName[] = L"야문 파일 정리기 - 옮긴 중복 파일";
const wchar_t* const kRecoverOld[2] = {L"야문 중복 정리기 - 옮긴 중복 파일", L"야문 중복 격리"};  // 1.0 전의 시험판이 쓰던 이름
bool IsRecoverName(const wstr& n) { return n == kRecoverName || n == kRecoverOld[0] || n == kRecoverOld[1]; }
const wchar_t* const kCatName[C_N] = {L"사진", L"문서", L"압축", L"영상·소리", L"그 외"};

// ---------------------------------------------------------------- 작은 도구
wstr LongPath(const wstr& p) {
    if (p.compare(0, 4, L"\\\\?\\") == 0) return p;
    if (p.compare(0, 2, L"\\\\") == 0) return L"\\\\?\\UNC\\" + p.substr(2);
    return L"\\\\?\\" + p;
}
wstr Nfc(const wstr& s) {
    bool any = false; for (wchar_t c : s) if ((c >= 0x1100 && c < 0x1200) || (c >= 0x300 && c < 0x370) || c == 0x3099 || c == 0x309A || (c >= 0xA960 && c < 0xA980) || (c >= 0xD7B0 && c < 0xD800)) { any = true; break; }
    if (!any) return s; int n = NormalizeString(NormalizationC, s.data(), (int)s.size(), nullptr, 0); if (n <= 0) return s; wstr o(n, 0); n = NormalizeString(NormalizationC, s.data(), (int)s.size(), &o[0], n); if (n <= 0) return s; o.resize(n); return o;
}
static bool OddPart(const wstr& w) {  // 폴더나 파일 이름 하나
    if (w.empty()) return false; if (w.back() == L'.' || w.back() == L' ') return w != L"." && w != L".."; 
    for (size_t i = 0; i < w.size(); ++i) { wchar_t c = w[i]; if (c < 32 || wcschr(L"<>\"|?*:/", c)) return true; if (c >= 0xD800 && c < 0xDC00) { if (i + 1 < w.size() && w[i + 1] >= 0xDC00 && w[i + 1] < 0xE000) ++i; else return true; } else if (c >= 0xDC00 && c < 0xE000) return true; }
    wstr s = w.substr(0, w.find(L'.')); while (!s.empty() && s.back() == L' ') s.pop_back(); for (auto& c : s) c = towupper(c);
    if (s == L"CON" || s == L"PRN" || s == L"AUX" || s == L"NUL") return true; return s.size() == 4 && (s.compare(0, 3, L"COM") == 0 || s.compare(0, 3, L"LPT") == 0) && s[3] >= L'1' && s[3] <= L'9';
}
template <class F> static void Parts(const wstr& p, F f) { size_t i = p.compare(0, 2, L"\\\\") == 0 ? 2 : p.size() > 2 && p[1] == L':' ? 3 : 0; while (i < p.size()) { size_t e = p.find(L'\\', i); if (e == wstr::npos) e = p.size(); f(p.substr(i, e - i)); i = e + 1; } }
bool OddPath(const wstr& p) { bool odd = false; Parts(p, [&](const wstr& w) { odd |= OddPart(w); }); return odd; }
wstr IoPath(const wstr& p) { return p.size() < 240 && !OddPath(p) ? p : LongPath(p); }
// 정규식은 이름에만 씀. 이름 길이에 비례하는 시간만 걸리는 방식(polynomial)이라 규칙이 어떻든 멈추지 않음
static const std::wregex* Rule(const wstr& s, wstr* why = nullptr, bool cs = false) {
    static std::mutex mu; static std::unordered_map<wstr, std::unique_ptr<std::wregex>> ma[2]; std::lock_guard<std::mutex> l(mu); auto& m = ma[cs]; auto i = m.find(s); if (i != m.end() && (i->second || !why)) return i->second.get();
    std::unique_ptr<std::wregex> r; try { if (s.size() > 300) throw std::regex_error(std::regex_constants::error_complexity); r = std::make_unique<std::wregex>(s, std::regex_constants::ECMAScript | (cs ? std::regex_constants::ECMAScript : std::regex_constants::icase) | std::regex_constants::__polynomial); }
    catch (const std::regex_error& e) { r.reset(); if (why) switch (e.code()) { case std::regex_constants::error_paren: *why = L"괄호 ( )의 짝이 맞지 않습니다."; break; case std::regex_constants::error_brack: *why = L"대괄호 [ ]의 짝이 맞지 않습니다. 대괄호 글자 자체는 \\[ 로 적습니다."; break; case std::regex_constants::error_brace: case std::regex_constants::error_badbrace: *why = L"중괄호 { }를 잘못 적었습니다."; break; case std::regex_constants::error_badrepeat: *why = L"* + ? 앞에 되풀이할 것이 없습니다."; break; case std::regex_constants::error_escape: *why = L"\\ 뒤의 글자가 잘못되었습니다."; break; case std::regex_constants::error_range: *why = L"[가-힣] 같은 범위의 앞뒤가 뒤바뀌었습니다."; break; case std::regex_constants::error_backref: case std::regex_constants::error_complexity: *why = L"너무 길거나, 쓸 수 없는 기능(되돌림 참조 \\1)이 있습니다."; break; default: *why = L"정규식을 읽을 수 없습니다."; } } catch (const std::exception&) { r.reset(); if (why) *why = L"정규식을 읽을 수 없습니다."; }
    return (m[s] = std::move(r)).get();
}
bool RuleOk(const wstr& s, wstr& why) { return s.empty() || Rule(s, &why); }
bool NameRule(const wstr& s, const wstr& raw, bool drop, wstr& out) {
    out = Nfc(raw); if (s.empty()) return false; const std::wregex* r = Rule(s); if (!r) return false;
    try { if (!std::regex_search(out, *r)) return false; if (drop) out = std::regex_replace(out, *r, L""); return true; } catch (const std::exception&) { return false; }
}
static wstr SafePart(wstr w) {  // 보관 폴더에서는 탐색기로 열고 지울 수 있는 이름으로 (원래 이름은 기록에 있음)
    if (!OddPart(w)) return w; for (size_t i = 0; i < w.size(); ++i) { wchar_t& c = w[i]; if (c >= 0xD800 && c < 0xDC00 && i + 1 < w.size() && w[i + 1] >= 0xDC00 && w[i + 1] < 0xE000) { ++i; continue; } if (c < 32 || wcschr(L"<>\"|?*:/", c) || (c >= 0xD800 && c < 0xE000)) c = L'_'; }
    if (w.back() == L'.' || w.back() == L' ') w.back() = L'_'; return OddPart(w) ? L"_" + w : w;
}
wstr NumText(u64 n) {
    wstr s = std::to_wstring(n);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, L",");
    return s;
}
wstr SizeText(u64 n) {
    if (n < 1024) return std::to_wstring(n) + L" B";
    static const wchar_t* u[] = {L"KB", L"MB", L"GB", L"TB"};
    double v = n / 1024.0; int i = 0;
    while (v >= 1000 && i < 3) { v /= 1024; ++i; }
    wchar_t b[40]; swprintf(b, 40, v < 10 && i > 0 ? L"%.2f %ls" : v < 100 ? L"%.1f %ls" : L"%.0f %ls", v, u[i]);
    return b;
}
wstr TimeText(u64 ft) {
    FILETIME f = {(DWORD)ft, (DWORD)(ft >> 32)}; SYSTEMTIME u, t;
    if (!ft || !FileTimeToSystemTime(&f, &u) || !SystemTimeToTzSpecificLocalTime(nullptr, &u, &t)) return L"";
    wchar_t b[40]; swprintf(b, 40, L"%04d-%02d-%02d %02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute);
    return b;
}
static wstr Lower(wstr s) { if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
static wstr ExtOf(const wstr& p) {
    size_t d = p.find_last_of(L"."), s = p.find_last_of(L'\\');
    return d == wstr::npos || (s != wstr::npos && d < s) ? L"" : Lower(p.substr(d + 1));
}
static wstr StemOf(const wstr& raw) { wstr name = Nfc(raw); size_t d = name.find_last_of(L'.'); return d == wstr::npos || d == 0 ? name : name.substr(0, d); }
static bool Under(const wstr& lowPath, const wstr& lowDir) {
    return lowPath.size() >= lowDir.size() && lowPath.compare(0, lowDir.size(), lowDir) == 0 &&
           (lowPath.size() == lowDir.size() || lowDir.back() == L'\\' || lowPath[lowDir.size()] == L'\\');
}
static u64 Mix(u64 x) { x ^= x >> 30; x *= 0xbf58476d1ce4e5b9ull; x ^= x >> 27; x *= 0x94d049bb133111ebull; return x ^ (x >> 31); }
static u64 HashBytes(const void* d, size_t n, u64 seed) {
    const unsigned char* p = (const unsigned char*)d; u64 h = seed ^ (n * 0x9E3779B97F4A7C15ull);
    while (n >= 8) { u64 v; memcpy(&v, p, 8); h = Mix(h ^ v) + 0x9E3779B97F4A7C15ull; p += 8; n -= 8; }
    u64 v = 0; memcpy(&v, p, n); return Mix(h ^ v ^ ((u64)n << 56));
}
static u64 HashW(const wstr& s, u64 seed = 1) { return HashBytes(s.data(), s.size() * 2, seed); }
static bool InList(const wstr& e, const wchar_t* list) {  // list: " a b c "
    return !e.empty() && wcsstr(list, (L" " + e + L" ").c_str()) != nullptr;
}
struct File {
    HANDLE h;
    explicit File(const wstr& p, bool seq = true) { h = CreateFileW(LongPath(p).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, seq ? FILE_FLAG_SEQUENTIAL_SCAN : FILE_FLAG_RANDOM_ACCESS, nullptr); }
    ~File() { if (ok()) CloseHandle(h); }
    File(const File&) = delete;
    bool ok() const { return h != INVALID_HANDLE_VALUE; }
    bool at(u64 off, void* b, size_t n) {
        LARGE_INTEGER o; o.QuadPart = (LONGLONG)off;
        if (!SetFilePointerEx(h, o, nullptr, FILE_BEGIN)) return false;
        return read(b, n) == n;
    }
    size_t read(void* b, size_t n) {
        size_t t = 0;
        while (t < n) { DWORD g = 0; if (!ReadFile(h, (char*)b + t, (DWORD)std::min<size_t>(n - t, 1 << 20), &g, nullptr) || !g) break; t += g; }
        return t;
    }
};
// 하드디스크는 여러 파일을 한꺼번에 읽으면 머리가 오가느라 훨씬 느려지므로 한 번에 하나씩 읽음 (SSD는 그대로 동시에)
static std::mutex* DiskGate(const wstr& p) {
    static std::mutex mu; static std::unordered_map<wchar_t, std::pair<bool, std::mutex*>> m; if (p.size() < 3 || p[1] != L':') return nullptr; wchar_t d = towupper(p[0]);
    std::lock_guard<std::mutex> l(mu); auto i = m.find(d); if (i != m.end()) return i->second.first ? i->second.second : nullptr; bool hdd = false;
    HANDLE h = CreateFileW((L"\\\\.\\" + wstr(1, d) + L":").c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) { STORAGE_PROPERTY_QUERY q = {}; q.PropertyId = StorageDeviceSeekPenaltyProperty; q.QueryType = PropertyStandardQuery; DEVICE_SEEK_PENALTY_DESCRIPTOR r = {}; DWORD n = 0; hdd = DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, &r, sizeof r, &n, nullptr) && n >= sizeof r && r.IncursSeekPenalty; CloseHandle(h); }
    m[d] = {hdd, new std::mutex}; return hdd ? m[d].second : nullptr;
}
struct DiskTurn { std::mutex* m; explicit DiskTurn(const wstr& p) : m(DiskGate(p)) { if (m) m->lock(); } ~DiskTurn() { if (m) m->unlock(); } DiskTurn(const DiskTurn&) = delete; };
static bool LoadAll(const wstr& p, u64 size, std::string& s) {
    DiskTurn turn(p); File f(p); if (!f.ok()) return false;
    s.resize((size_t)size);
    return size == 0 || f.read(&s[0], (size_t)size) == size;
}
static bool Stat(const wstr& p, u64& size, u64& mtime) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(LongPath(p).c_str(), GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
    size = ((u64)a.nFileSizeHigh << 32) | a.nFileSizeLow;
    mtime = ((u64)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
    return true;
}
bool Unchanged(const Item& it) { u64 s, m; return Stat(it.path, s, m) && s == it.size && m == it.mtime; }
u64 PairKey(const Item& a, const Item& b) {
    u64 x = HashW(Lower(a.path), a.size), y = HashW(Lower(b.path), b.size);
    return Mix(x ^ y) ^ (x + y);
}
template <class F> static void Parallel(size_t n, int threads, Progress& p, F f) {
    std::atomic<size_t> next{0};
    auto run = [&]() {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        for (;;) {
            size_t i = next++;
            if (i >= n || p.cancel) break;
            f(i);
        }
        if (SUCCEEDED(hr)) CoUninitialize();
    };
    std::vector<std::thread> t;
    for (int i = 0; i < threads && (size_t)i < n; ++i) t.emplace_back(run);
    for (auto& x : t) x.join();
}
static int Cores() { int c = (int)std::thread::hardware_concurrency(); return std::max(2, std::min(c, 8)); }

// ---------------------------------------------------------------- 파일 종류
static Cat CatOf(const wstr& e) {
    if (InList(e, L" jpg jpeg jpe jfif png bmp gif webp tif tiff heic heif avif ico psd ")) return C_IMG;
    if (InList(e, L" txt cap text epub md hwp hwpx doc docx pdf rtf odt mobi azw3 ")) return C_TEXT;
    if (InList(e, L" zip cbz rar cbr 7z cb7 alz egg tar gz tgz bz2 xz iso lzh ")) return C_ARC;
    if (InList(e, L" mp4 mkv avi mov wmv webm flv m4v ts m2ts mpg mpeg 3gp mp3 flac wav m4a aac ogg opus wma ape ")) return C_MEDIA;
    return C_ETC;
}
// 프로그램 폴더 안에서 제자리에 있어야 하는 파일: 똑같아도 자동으로 고르지 않음
static bool ProgramPart(const Item& it) {
    wstr n = Lower(it.name()), e = ExtOf(n);
    if (InList(e, L" exe dll sys ocx drv msi com scr py pyc pyd pyi so js mjs cjs ts tsx jsx css scss html htm xml json yaml yml toml ini cfg conf inf reg lib a h hpp c cc cpp cs java class jar map node wasm asp aspx php vbs bat cmd ps1 sh ttf otf woff woff2 lnk url dat db sqlite ico cur manifest config props targets "))
        return true;
    wstr s = StemOf(n);
    return e == L"txt" && InList(s, L" license licence copying notice readme requirements changelog authors top_level entry_points record version cmakelists third_party_notices ");
}
static bool SkipDirName(const wstr& low) {
    return InList(low, L" $recycle.bin windows $windows.~bt $windows.~ws recovery perflogs programdata appdata node_modules __pycache__ __macosx .git .svn .hg site-packages dist-info venv .venv ") ||
           low == L"system volume information" || low == L"program files" || low == L"program files (x86)" || low == L"windows.old";
}
static bool ThumbDir(const wstr& raw) { wstr low = Nfc(raw); return InList(low, L" .thumbnails thumbnails .thumbnail thumbnail .thumbs thumbs _thumbs thumb _thumb .thumb @eadir 썸네일 섬네일 .@__thumb ") || low == L"video thumbnails"; }  // 뷰어·NAS가 만든 작은 그림
std::vector<wstr> SafeFolderProblem(const wstr& path) {
    static const std::vector<wstr> bad = [] {
        std::vector<wstr> v; wchar_t w[MAX_PATH] = {}; if (GetWindowsDirectoryW(w, MAX_PATH)) v.push_back(Lower(w));
        for (int id : {CSIDL_PROGRAM_FILES, CSIDL_PROGRAM_FILESX86, CSIDL_COMMON_APPDATA}) { w[0] = 0; if (SUCCEEDED(SHGetFolderPathW(nullptr, id, nullptr, 0, w)) && w[0]) v.push_back(Lower(w)); }
        return v;
    }();
    wstr low = Lower(path);
    for (auto& b : bad) if (Under(low, b)) return {L"윈도우나 프로그램이 설치된 폴더는 검사할 수 없습니다. 파일을 옮기면 프로그램이 망가질 수 있습니다."};
    return {};
}

// ---------------------------------------------------------------- 기억 파일 (해시·사진 특징)
struct CacheRec { u64 key, size, mtime; unsigned char sha[32]; int kind; ImageInfo img; };  // kind 1 해시, 2 사진
static const char kCacheMagic[8] = {'Y', 'D', 'C', '1', '0', '0', '4', 0};
struct Cache {
    std::unordered_map<u64, CacheRec> m; std::mutex mu; wstr file; bool dirty = false;
    void load(const wstr& dir) {
        if (dir.empty()) return;
        file = dir + L"\\YamoonFileCleaner.cache";
        File f(file); char mg[8]; u32 n = 0, rs = 0;
        if (!f.ok() || f.read(mg, 8) != 8 || memcmp(mg, kCacheMagic, 8) || f.read(&rs, 4) != 4 || rs != sizeof(CacheRec) || f.read(&n, 4) != 4 || n > 200000) return;
        for (u32 i = 0; i < n; ++i) { CacheRec r; if (f.read(&r, sizeof r) != sizeof r) break; m[r.key] = r; }
    }
    static u64 K(const Item& it, int kind) { return HashW(Lower(it.path), 77 + kind); }
    bool get(const Item& it, int kind, CacheRec& r) {
        std::lock_guard<std::mutex> l(mu); auto i = m.find(K(it, kind));
        if (i == m.end() || i->second.size != it.size || i->second.mtime != it.mtime || i->second.kind != kind) return false;
        r = i->second; return true;
    }
    void put(const Item& it, int kind, const ImageInfo* g) {
        if (file.empty()) return;
        CacheRec r; memset((void*)&r, 0, sizeof r);
        r.key = K(it, kind); r.size = it.size; r.mtime = it.mtime; r.kind = kind; memcpy(r.sha, it.sha, 32); if (g) r.img = *g;
        std::lock_guard<std::mutex> l(mu); if (m.size() >= 100000 && !m.count(r.key)) return; m[r.key] = r; dirty = true;
    }
    void save() {
        if (file.empty() || !dirty) return;
        wstr tmp = file + L".tmp";
        HANDLE h = CreateFileW(LongPath(tmp).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
        std::string b(kCacheMagic, 8); u32 rs = sizeof(CacheRec), n = (u32)m.size();
        b.append((char*)&rs, 4); b.append((char*)&n, 4);
        bool ok = true; DWORD w;
        for (auto& k : m) { b.append((char*)&k.second, sizeof(CacheRec)); if (b.size() > (1 << 20)) { ok = ok && WriteFile(h, b.data(), (DWORD)b.size(), &w, nullptr); b.clear(); } }
        ok = ok && WriteFile(h, b.data(), (DWORD)b.size(), &w, nullptr);
        CloseHandle(h);
        if (ok) MoveFileExW(LongPath(tmp).c_str(), LongPath(file).c_str(), MOVEFILE_REPLACE_EXISTING); else DeleteFileW(LongPath(tmp).c_str());
    }
};

// ---------------------------------------------------------------- 해시
// 파일 전체의 지문. XXH3 128비트 (디스크보다 훨씬 빨라, 읽는 속도가 곧 검사 속도)
static bool FileHash(const wstr& path, u64 from, u64 to, unsigned char out[32], Progress& p) {
    File f(path); if (!f.ok()) return false; memset(out, 0, 32);
    XXH3_state_t* h = XXH3_createState(); if (!h) return false; XXH3_128bits_reset(h);
    std::vector<char> b((size_t)std::min<u64>(std::max<u64>(to - from, 1), 4 << 20)); bool ok = true;
    LARGE_INTEGER o; o.QuadPart = (LONGLONG)from; SetFilePointerEx(f.h, o, nullptr, FILE_BEGIN);
    for (u64 left = to - from; left && ok;) {
        size_t g = f.read(&b[0], (size_t)std::min<u64>(left, b.size()));
        if (!g || p.cancel) { ok = false; break; }
        XXH3_128bits_update(h, &b[0], g); left -= g; p.done += g;
    }
    if (ok) { XXH128_hash_t r = XXH3_128bits_digest(h); memcpy(out, &r.low64, 8); memcpy(out + 8, &r.high64, 8); }
    XXH3_freeState(h); return ok;
}
static bool QuickHash(const Item& it, u64& h) {  // 앞·가운데·끝만 읽어 빨리 걸러 냄
    DiskTurn turn(it.path);
    File f(it.path, false); if (!f.ok()) return false;
    const size_t N = 65536; std::vector<char> b(N); h = it.size;
    for (u64 off : {(u64)0, it.size / 2, it.size - N}) { if (!f.at(off, &b[0], N)) return false; h = HashBytes(&b[0], N, h); }
    return true;
}
static u32 Crc32(const wstr& path, u64 size, bool& ok) {
    static const std::vector<u32> T = [] { std::vector<u32> t(256); for (u32 i = 0; i < 256; ++i) { u32 c = i; for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; } return t; }();
    File f(path); ok = f.ok(); if (!ok) return 0;
    std::vector<unsigned char> b(1 << 18); u32 c = 0xFFFFFFFFu; u64 t = 0;
    while (size_t g = f.read(&b[0], b.size())) { for (size_t i = 0; i < g; ++i) c = T[(c ^ b[i]) & 255] ^ (c >> 8); t += g; }
    ok = t == size; return ~c;
}
static bool SameBytes(const wstr& a, const wstr& b, Progress& p) {
    File x(a), y(b); if (!x.ok() || !y.ok()) return false;
    LARGE_INTEGER z; size_t N = GetFileSizeEx(x.h, &z) ? (size_t)std::min<LONGLONG>(z.QuadPart + 1, 1 << 20) : 1 << 20; std::vector<char> m(N), n(N);
    for (;;) {
        size_t g = x.read(&m[0], m.size()), h = y.read(&n[0], n.size());
        if (g != h || memcmp(&m[0], &n[0], g) || p.cancel) return false;
        if (!g) return true;
    }
}

// ---------------------------------------------------------------- 이름 읽기 (꼬리말·회차)
struct NameInfo { wstr key; int from = 0, to = 0; bool copy = false; };
static wchar_t Simplify(wchar_t c) {  // 번체 → 간체
    static const std::vector<wchar_t> T = [] {
        std::vector<wchar_t> a(0xA000 - 0x4E00), b(a.size());
        for (size_t i = 0; i < a.size(); ++i) a[i] = b[i] = (wchar_t)(0x4E00 + i);
        for (const wchar_t* p = kTradSimp; *p; p += 2) b[p[0] - 0x4E00] = p[1];
        return b;
    }();
    return c >= 0x4E00 && c < 0xA000 ? T[c - 0x4E00] : c;
}
static wchar_t Compat(wchar_t c) {
    if (c < 0xF900 || c > 0xFAFF) return c;
    static const std::vector<wchar_t> T = [] { std::vector<wchar_t> t(0x200); for (int i = 0; i < 0x200; ++i) t[i] = (wchar_t)(0xF900 + i); for (const wchar_t* p = kCompatHan; *p; p += 2) t[p[0] - 0xF900] = p[1]; return t; }();
    return T[c - 0xF900];
}
static bool IsDig(wchar_t c) { return c >= L'0' && c <= L'9'; }
static bool StripCopy(wstr& s) {  // " (1)", " - 복사본", " - Copy", " v2" 떼기
    auto trim = [](wstr& t) { while (!t.empty() && wcschr(L" _-.\t\x3000", t.back())) t.pop_back(); };
    bool any = false;
    for (int guard = 0; guard < 6; ++guard) {
        trim(s); wstr low = Lower(s);
        if (low.size() > 3 && low.back() == L')') {
            size_t o = low.find_last_of(L'(');
            if (o != wstr::npos && o > 0 && low.size() - o <= 5 && o + 2 <= low.size() - 1 && std::all_of(low.begin() + o + 1, low.end() - 1, IsDig)) { s.resize(o); any = true; continue; }
        }
        bool hit = false;
        for (const wchar_t* w : {L"복사본", L"사본", L"copy"}) {
            size_t n = wcslen(w);
            if (low.size() > n + 1 && low.compare(low.size() - n, n, w) == 0 && wcschr(L" -_", low[low.size() - n - 1])) { s.resize(s.size() - n); hit = any = true; break; }
        }
        if (!hit) break;
    }
    trim(s);
    return any;
}
static NameInfo ParseName(const wstr& file) {
    NameInfo r; wstr s = StemOf(file);
    r.copy = StripCopy(s);
    // 회차 범위: 숫자 [화장회권편話章回] [-~] 숫자 - 뒤쪽에 있는 것을 씀
    size_t cutA = 0, cutB = 0;
    for (size_t i = 0; i < s.size();) {
        if (!IsDig(s[i])) { ++i; continue; }
        size_t a = i; int x = 0, y = 0, nd = 0;
        while (i < s.size() && IsDig(s[i])) { x = std::min(x * 10 + (s[i] - L'0'), 1000000); ++i; ++nd; }
        if (nd > 5) continue;
        size_t j = i;
        while (j < s.size() && wcschr(L" 화장회권편話话章回", s[j])) ++j;
        if (j >= s.size() || !wcschr(L"-~～–—∼", s[j])) continue;
        ++j;
        while (j < s.size() && s[j] == L' ') ++j;
        if (j < s.size() && s[j] == L'제') ++j;
        size_t d0 = j; nd = 0;
        while (j < s.size() && IsDig(s[j])) { y = std::min(y * 10 + (s[j] - L'0'), 1000000); ++j; ++nd; }
        if (j == d0 || nd > 5 || y < x) { continue; }
        if (j < s.size() && wcschr(L"-.", s[j]) && j + 1 < s.size() && IsDig(s[j + 1])) { i = j; continue; }  // 날짜 2024-01-02
        while (j < s.size() && wcschr(L" 화장회권편話话章回", s[j])) ++j;
        r.from = x; r.to = y; cutA = a; cutB = j; i = j;
    }
    if (cutB) s.erase(cutA, cutB - cutA);
    // 괄호 속 설명과 상태 꼬리말을 뺀 제목
    wstr t; int depth = 0; bool at = false;
    for (wchar_t c : s) {
        if (c == L'@' && !t.empty() && !depth) at = true; else if (at && wcschr(L" _[【(", c)) at = false; if (at) continue;  // @작가
        if (wcschr(L"[【(", c)) { ++depth; continue; }
        if (wcschr(L"]】)", c)) { if (depth) --depth; continue; }
        if (!depth) t += c;
    }
    bool letters = std::any_of(t.begin(), t.end(), [](wchar_t c) { return IsCharAlphaW(c) || c >= 0x3040; });
    if (!letters) t = s;
    t = Lower(t);
    for (bool go = true; go;) {
        go = false;
        while (!t.empty() && wcschr(L" _-.,~", t.back())) t.pop_back();
        for (const wchar_t* w : {L"완결", L"검수완료", L"번역완료", L"번역본", L"완역", L"검수", L"번역", L"수정본", L"최종본", L"최종", L"텍본", L"정리", L"연재중", L"연재본"}) {
            size_t n = wcslen(w);
            if (t.size() > n + 1 && t.compare(t.size() - n, n, w) == 0) { t.resize(t.size() - n); go = true; }
        }
        for (const wchar_t* w : {L"完", L"완", L"검"})
            if (t.size() > 2 && t.back() == *w && wcschr(L" _-", t[t.size() - 2])) { t.pop_back(); go = true; }
    }
    for (wchar_t c : t) if (IsCharAlphaNumericW(c) || c >= 0x3040) { if (c == 0x30FB || (c >= 0xFF00 && c < 0xFF10)) continue; r.key += Simplify(c); }
    return r;
}

// ---------------------------------------------------------------- 글
struct Norm { U32 t; std::vector<u32> at; };  // t: 비교용 글(글자·숫자만), at: 원래 글 속 자리
static bool KeepChar(char32_t& c) {
    if (c < 0x80) {
        if (c >= 'A' && c <= 'Z') { c += 32; return true; }
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    }
    if (c < 0xC0) return false;
    if (c >= 0xFF01 && c <= 0xFF5E) { c -= 0xFEE0; return KeepChar(c); }
    if (c == 0xD7 || c == 0xF7) return false;
    if (c >= 0x2000 && c < 0x2E80) return false;                            // 문장부호·기호·보이지 않는 서식 문자
    if (c >= 0x3000 && c < 0x3040) return c == 0x3005 || c == 0x3007;
    if (c == 0x30FB || c == 0x30FC || c == 0x180E || c == 0x034F || c == 0x061C) return false;
    if (c >= 0xE000 && c < 0xF900) return false;
    if (c >= 0xFE00 && c < 0xFE70) return false;
    if (c >= 0xFF5F && c < 0xFF66) return false;
    if (c >= 0xFFE0 && c <= 0xFFFC) return false;                           // U+FFFD(깨진 글자)는 남겨 다른 글자로 셈
    if (c == 0xFEFF || c == 0x3164 || c == 0x115F || c == 0x1160) return false;
    if (c >= 0x1F000) return !(c < 0x1FB00 || c >= 0xE0000);
    if (c >= 0xF900 && c < 0xFB00) c = (unsigned short)Compat((wchar_t)c);
    if (c >= 0x4E00 && c < 0xA000) c = (unsigned short)Simplify((wchar_t)c);
    return true;
}
static void Normalize(const U32& s, Norm& n, bool map) {
    n.t.clear(); n.at.clear(); n.t.reserve(s.size()); if (map) n.at.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (i == 0 || s[i - 1] == U'\n' || s[i - 1] == U'\r') {  // 숫자만 있는 짧은 줄은 쪽 번호이므로 비교에서 뺌
            size_t j = i; int d = 0; for (; j < s.size() && s[j] != U'\n' && s[j] != U'\r'; ++j) { char32_t q = s[j]; if (q >= '0' && q <= '9') { if (++d > 4) break; } else if (!(q <= 32 || q == 0x3000 || q == 0xA0 || q == '-' || q == 0x2013 || q == 0x2014 || q == 0x2015 || q == 0x2500 || q == '[' || q == ']' || q == '<' || q == '>' || q == '(' || q == ')' || (q >= 0x200B && q <= 0x200F) || q == 0xFEFF)) break; }
            if (d > 0 && d <= 4 && (j == s.size() || s[j] == U'\n' || s[j] == U'\r')) { i = j; if (i >= s.size()) break; }
        }
        char32_t c = s[i]; if (KeepChar(c)) { n.t += c; if (map) n.at.push_back((u32)i); } }
}
// 자동으로 골라도 되는지 가리는 엄격한 비교용: 줄바꿈·띄어쓰기·보이지 않는 문자만 빼고 기호와 숫자까지 모두 남김. "1 23"과 "12 3"은 다르게 봄
static U32 Strict(const U32& s, bool& broken) {
    U32 o; o.reserve(s.size()); bool sp = false; auto dig = [](char32_t c) { return c >= '0' && c <= '9'; };
    for (char32_t c : s) {
        if (c >= 0xFF01 && c <= 0xFF5E) c -= 0xFEE0;
        if (c <= 32 || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000 || c == 0x3164) { sp = true; continue; }
        if (c == 0xAD || c == 0x34F || c == 0x61C || c == 0x115F || c == 0x1160 || c == 0x180E || (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF || (c >= 0x7F && c < 0xA0) || (c >= 0x17B4 && c <= 0x17B5) || (c >= 0x180B && c <= 0x180F) || (c >= 0xFFF0 && c <= 0xFFFB) || (c >= 0xE0000 && c < 0xE1000)) continue;
        if (c == 0xFFFD) broken = true; if (c >= 0xF900 && c < 0xFB00) c = (unsigned short)Compat((wchar_t)c);
        if (sp && dig(c) && !o.empty() && dig(o.back())) o += U' '; sp = false; o += c;
    }
    return o;
}
static wstr W32(const U32& s, size_t a, size_t n) { return U32ToW(s.substr(std::min(a, s.size()), n), false); }
static wstr OneLine(const wstr& s) { wstr r; bool sp = false; for (wchar_t c : s) { if (c <= 32 || c == 0x3000) { sp = !r.empty(); continue; } if (sp) { r += L' '; sp = false; } r += c; } return r; }
static const u64 kTextMax = 64ull << 20;
static bool TextExt(const wstr& e) { return InList(e, L" txt cap text md epub docx hwpx hwp odt pdf "); }
static void ComposeText(U32& s) {  // 자모나 부호가 나뉜 글(맥)은 합쳐서 비교
    bool need = false; for (char32_t c : s) if ((c >= 0x1100 && c < 0x1200) || (c >= 0x300 && c < 0x370) || c == 0x3099 || c == 0x309A) { need = true; break; } if (!need) return;
    wstr o = Nfc(U32ToW(s, false)); s = WToU32(o.data(), o.size());
}
static bool ReadText(const Item& it, U32& s, wstr& enc) {
    std::string b; if (!LoadAll(it.path, it.size, b)) return false;
    wstr x = ExtOf(it.path);
    if (InList(x, L" docx hwpx hwp odt pdf ")) { enc = x; CharUpperW(&enc[0]); return DocText(b, std::string(x.begin(), x.end()), s) && s.size() < kTextMax && (ComposeText(s), true); }
    if (x == L"epub") {
        wstr why; enc = L"EPUB";
        bool ok = EpubExtract(b, s, why, [](const std::string& x) { int e; return DecodeAuto(x, e); }); if (ok) ComposeText(s); return ok;
    }
    size_t zero = 0, m = std::min<size_t>(b.size(), 65536);
    for (size_t i = 0; i < m; ++i) zero += b[i] == 0;
    int e = 0; s = DecodeAuto(b, e); enc = kEncName[e];
    if (zero > m / 50 && e != E_UTF16LE && e != E_UTF16BE) return false;     // 글이 아닌 파일
    ComposeText(s);
    return true;
}
static int CnNum(const U32& s, size_t& i) {  // 한자 숫자 (一百二十三, 一〇二)
    int total = 0, cur = 0; size_t b = i; bool unit = false;
    for (; i < s.size(); ++i) {
        static const U32 D = U"零一二三四五六七八九"; char32_t c = s[i];
        if (c == U'〇') c = U'零'; if (c == U'两') c = U'二';
        size_t p = D.find(c);
        if (p != U32::npos) { cur = unit ? (int)p : cur * 10 + (int)p; if (cur > 99999) return -1; if (unit && i + 1 < s.size() && D.find(s[i + 1]) != U32::npos && p) unit = false; }
        else if (c == U'十' || c == U'百' || c == U'千') { int m = c == U'十' ? 10 : c == U'百' ? 100 : 1000; total += (cur ? cur : 1) * m; cur = 0; unit = true; }
        else break;
    }
    return i == b ? -1 : total + cur;
}
static void Chapters(const U32& s, TextInfo& t) {
    std::vector<int> v[4];  // 0 한글(화·장·회·편), 1 한자(第N章), 2 chapter, 3 권
    size_t i = 0;
    while (i < s.size()) {
        size_t e = s.find_first_of(U"\r\n", i); if (e == U32::npos) e = s.size();
        if (e - i < 140 && e > i) {
            U32 L; for (size_t k = i; k < e; ++k) if (!((s[k] >= 0x200B && s[k] <= 0x200F) || (s[k] >= 0x2060 && s[k] <= 0x206F) || s[k] == 0xFEFF || s[k] == 0xAD)) L += s[k] >= 0xF900 && s[k] < 0xFB00 ? (char32_t)(unsigned short)Compat((wchar_t)s[k]) : s[k];
            if (L.empty()) { i = e + 1; continue; }
            size_t p = 0; bool shortLine = L.size() < 70;
            auto sp = [&] { while (p < L.size() && (L[p] <= 32 || L[p] == 0x3000 || (L[p] >= 0x200B && L[p] <= 0x200F) || L[p] == 0xFEFF)) ++p; };
            while (p < L.size() && (L[p] <= 32 || U32(U"\x3000#=*-─━<〈《【[■◆●○◇□▶※\xFEFF\x200B\x200C\x200D").find(L[p]) != U32::npos)) ++p;
            auto digits = [&](int& n) { size_t b = p; n = 0; while (p < L.size() && L[p] >= '0' && L[p] <= '9' && p - b < 5) n = n * 10 + (L[p++] - '0'); return p > b && !(p < L.size() && L[p] >= '0' && L[p] <= '9'); };
            int n = 0;
            if (!shortLine) {}
            else if (p < L.size() && L[p] == U'第') {
                ++p; sp(); size_t q = p;
                bool ok = digits(n); if (!ok) { p = q; n = CnNum(L, p); ok = n >= 0; }
                sp();
                if (ok && p < L.size() && U32(U"章回话話節节").find(L[p]) != U32::npos) v[1].push_back(n);
            } else if (L.size() - p > 8 && (L[p] | 32) == 'c' && Lower(W32(L, p, 7)) == L"chapter") {
                p += 7; sp(); if (digits(n)) v[2].push_back(n);
            } else {
                if (p < L.size() && L[p] == U'제') { ++p; sp(); }
                if (digits(n)) {
                    sp();
                    if (p < L.size()) {
                        size_t k = U32(U"화장회편").find(L[p]);
                        char32_t nx = p + 1 < L.size() ? L[p + 1] : U' ';
                        bool brk = nx <= 32 || nx == 0x3000 || U32(U".:：-–—_)]】》〉>~(「『\"“|·,").find(nx) != U32::npos;
                        if (k != U32::npos && brk) v[0].push_back(n); else if (L[p] == U'권' && brk) v[3].push_back(n);
                    }
                }
            }
        }
        i = e + 1;
    }
    int b = 0; for (int k = 1; k < 4; ++k) if (v[k].size() > v[b].size()) b = k;
    auto& c = v[b]; if (c.size() < 2) return;
    std::sort(c.begin(), c.end()); c.erase(std::unique(c.begin(), c.end()), c.end());
    if (c.size() < 2) return;
    // 동떨어진 숫자 하나 때문에 범위가 부풀지 않게 끝을 다듬음
    while (c.size() > 3 && c.back() - c[c.size() - 2] > (int)c.size() * 2 + 50) c.pop_back();
    t.chFirst = c.front(); t.chLast = c.back(); t.chCount = (int)c.size();
    int span = t.chLast - t.chFirst + 1;
    if (t.chCount * 10 >= span * 6) for (size_t k = 1; k < c.size() && t.missing.size() < 5000; ++k) for (int m = c[k - 1] + 1; m < c[k]; ++m) t.missing.push_back(m);
}
static const int K = 12;  // 겹침을 재는 토막 길이(글자)
template <class F> static void Grams(const U32& t, F f) {
    if (t.size() < (size_t)K) return;
    const u64 B = 0x100000001b3ull * 31 + 6; u64 pw = 1, h = 0;
    for (int i = 0; i < K - 1; ++i) pw *= B;
    for (size_t i = 0; i < t.size(); ++i) {
        if (i >= (size_t)K) h -= (t[i - K] + 1) * pw;
        h = h * B + t[i] + 1;
        if (i + 1 >= (size_t)K) f(i + 1 - K, Mix(h));
    }
}
struct GramSet {  // 빈칸 찾기 방식의 해시 묶음
    std::vector<u64> t; size_t mask = 0;
    void build(const U32& s) { size_t n = 1024; while (n < s.size() * 2) n <<= 1; t.assign(n, 0); mask = n - 1; Grams(s, [&](size_t, u64 h) { if (!h) h = 1; size_t i = h & mask; while (t[i] && t[i] != h) i = (i + 1) & mask; t[i] = h; }); }
    bool has(u64 h) const { if (!h) h = 1; size_t i = h & mask; while (t[i]) { if (t[i] == h) return true; i = (i + 1) & mask; } return false; }
};

// ---------------------------------------------------------------- 사진
static IWICImagingFactory* Wic() {
    thread_local IWICImagingFactory* f = nullptr;
    if (!f) CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&f);
    return f;
}
static void ShotTime(const std::string& b, char out[24]) {  // EXIF의 찍은 시각(36867)과 소수 초(37521)
    if (b.size() < 20 || memcmp(b.data(), "Exif\0\0", 6)) return; const unsigned char* t = (const unsigned char*)b.data() + 6; size_t n = b.size() - 6; bool le = t[0] == 'I';
    auto g2 = [&](size_t o) -> u32 { return o + 2 > n ? 0 : le ? t[o] | t[o + 1] << 8 : t[o] << 8 | t[o + 1]; }; auto g4 = [&](size_t o) -> u32 { return le ? g2(o) | g2(o + 2) << 16 : g2(o) << 16 | g2(o + 2); };
    std::string dt, sub; size_t ifd = g4(4);
    for (int lv = 0; lv < 2 && ifd && ifd + 2 <= n; ++lv) {
        u32 cnt = g2(ifd); size_t next = 0;
        for (u32 i = 0; i < cnt && ifd + 2 + (i + 1) * 12 <= n; ++i) {
            size_t e = ifd + 2 + i * 12; u32 tag = g2(e), len = g4(e + 4); if (tag == 0x8769) next = g4(e + 8);
            if ((tag == 36867 || tag == 37521) && g2(e + 2) == 2 && len && len < 64) { size_t o = len <= 4 ? e + 8 : g4(e + 8); if (o < n && len <= n - o) { std::string s((const char*)t + o, len); s = s.substr(0, s.find('\0')); while (!s.empty() && s.back() == ' ') s.pop_back(); (tag == 36867 ? dt : sub) = s; } }
        }
        ifd = next;
    }
    if (dt.size() != 19 || dt[0] < '1') return; std::string s = dt + (sub.empty() ? "" : "." + sub.substr(0, 3)); memset(out, 0, 24); memcpy(out, s.data(), std::min<size_t>(23, s.size()));
}
static void ImageMeta(const wstr& path, u64 size, ImageInfo& g) {  // 그림 말고 붙어 있는 정보(생성 정보·촬영 정보)
    File f(path, false); unsigned char h[32]; if (!f.ok() || size < 32 || !f.at(0, h, 32)) return;
    auto add = [&](u64 off, u64 n) { if (n > (16 << 20)) n = 16 << 20; std::string b((size_t)n, 0); if (n && f.at(off, &b[0], (size_t)n)) { g.metaLen += n; g.metaHash = HashBytes(b.data(), b.size(), g.metaHash + 5); if (!g.shot[0]) ShotTime(b, g.shot); } };
    if (!memcmp(h, "\x89PNG", 4)) {
        g.metaKnown = true;
        for (u64 p = 8; p + 12 <= size;) {
            unsigned char c[8]; if (!f.at(p, c, 8)) break;
            u64 n = ((u64)c[0] << 24) | (c[1] << 16) | (c[2] << 8) | c[3];
            if (!memcmp(c + 4, "tEXt", 4) || !memcmp(c + 4, "iTXt", 4) || !memcmp(c + 4, "zTXt", 4) || !memcmp(c + 4, "eXIf", 4) || !memcmp(c + 4, "iCCP", 4) || !memcmp(c + 4, "acTL", 4)) add(p + 8, n);
            p += 12 + n;
        }
    } else if (h[0] == 0xFF && h[1] == 0xD8) {
        g.metaKnown = true;
        for (u64 p = 2; p + 4 <= size;) {
            unsigned char c[4]; if (!f.at(p, c, 4) || c[0] != 0xFF || c[1] == 0xDA || c[1] == 0xD9) break;
            u64 n = (c[2] << 8) | c[3];
            if (c[1] == 0xE1 || c[1] == 0xE2 || c[1] == 0xED || c[1] == 0xFE) add(p + 4, n > 2 ? n - 2 : 0);
            p += 2 + n;
        }
    } else if (!memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WEBP", 4)) {
        g.metaKnown = true;
        for (u64 p = 12; p + 8 <= size;) {
            unsigned char c[8]; if (!f.at(p, c, 8)) break;
            u64 n = c[4] | (c[5] << 8) | (c[6] << 16) | ((u64)c[7] << 24);
            if (!memcmp(c, "EXIF", 4) || !memcmp(c, "XMP ", 4) || !memcmp(c, "ICCP", 4)) add(p + 8, n);
            if (!memcmp(c, "ANIM", 4)) g.multi = true;
            p += 8 + n + (n & 1);
        }
    } else if (h[0] == 'B' && h[1] == 'M') g.metaKnown = true;
}
#if defined(__x86_64__)
__attribute__((target("popcnt")))
#endif
static inline int Bits(u64 x) { return __builtin_popcountll(x); }  // 다른 비트 수 (윈도우 10·11을 쓸 수 있는 CPU에는 모두 있는 명령)
// 작은 그림(16x16) 둘을 견줌. mean: 색 차이(0~255), cell: 가장 다른 칸, corr: 밝고 어두운 모양이 닮은 정도(-1~1)
struct Look { double mean = 255, cell = 255, corr = 0; };
static Look Compare(const unsigned char* a, const unsigned char* b) {
    Look l; double s = 0, sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0; int mx = 0;
    for (int z = 0; z < 256; ++z) { const unsigned char *p = a + z * 3, *q = b + z * 3; int d = abs(p[0] - q[0]) + abs(p[1] - q[1]) + abs(p[2] - q[2]); s += d; mx = std::max(mx, d); double x = p[0] * .114 + p[1] * .587 + p[2] * .299, y = q[0] * .114 + q[1] * .587 + q[2] * .299; sa += x; sb += y; saa += x * x; sbb += y * y; sab += x * y; }
    double va = saa - sa * sa / 256, vb = sbb - sb * sb / 256; l.mean = s / 768; l.cell = mx / 3.0; l.corr = va > 1 && vb > 1 ? (sab - sa * sb / 256) / sqrt(va * vb) : 0; return l;
}
// 카메라가 조금 움직이거나 밝기가 달라진 사진: 자리(한 칸 반까지)와 밝기(20%까지)를 맞춘 뒤의 차이. 가장자리 두 칸은 뺌
static Look Aligned(const unsigned char* a, const unsigned char* b) {
    Look best; double bx = 0, by = 0;
    auto at = [&](double dx, double dy) {
        int ix = (int)floor(dx), iy = (int)floor(dy); float fx = (float)(dx - ix), fy = (float)(dy - iy), w0 = (1 - fx) * (1 - fy), w1 = fx * (1 - fy), w2 = (1 - fx) * fy, w3 = fx * fy; float t[432]; double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0, num = 0, den = 0; int n = 0;
        auto px = [&](int x, int y) { return b + (std::min(15, std::max(0, y)) * 16 + std::min(15, std::max(0, x))) * 3; };
        for (int y = 2; y < 14; ++y) for (int x = 2; x < 14; ++x) { const unsigned char *p0 = px(x + ix, y + iy), *p1 = px(x + ix + 1, y + iy), *p2 = px(x + ix, y + iy + 1), *p3 = px(x + ix + 1, y + iy + 1), *q = a + (y * 16 + x) * 3; for (int c = 0; c < 3; ++c, ++n) { t[n] = p0[c] * w0 + p1[c] * w1 + p2[c] * w2 + p3[c] * w3; num += q[c] * t[n]; den += t[n] * t[n]; } }
        float g = den > 0 ? (float)std::min(1.25, std::max(.8, num / den)) : 1; double s = 0, mx = 0; n = 0;
        for (int y = 2; y < 14; ++y) for (int x = 2; x < 14; ++x) { const unsigned char* q = a + (y * 16 + x) * 3; double d = 0; for (int c = 0; c < 3; ++c, ++n) d += fabsf(q[c] - t[n] * g); double u = q[0] * .114 + q[1] * .587 + q[2] * .299, v = t[n - 3] * .114 + t[n - 2] * .587 + t[n - 1] * .299; sa += u; sb += v; saa += u * u; sbb += v * v; sab += u * v; s += d; mx = std::max(mx, d); }
        if (s / 432 < best.mean) { best.mean = s / 432; best.cell = mx / 3; double va = saa - sa * sa / 144, vb = sbb - sb * sb / 144; best.corr = va > 1 && vb > 1 ? (sab - sa * sb / 144) / sqrt(va * vb) : 0; bx = dx; by = dy; } };
    for (int y = -3; y <= 3; ++y) for (int x = -3; x <= 3; ++x) at(x * .5, y * .5);
    double cx = bx, cy = by; for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) if (x || y) at(cx + x * .25, cy + y * .25); return best;
}
double LookScore(const Item& a, const Item& b) {
    if (!a.img || !b.img) return 0; return std::max(0.0, 100 - 3 * std::min(Compare(a.img->thumb, b.img->thumb).mean, Aligned(a.img->thumb, b.img->thumb).mean));
}
static u64 PHash(const double* g32) {  // 32x32 밝기 → 낮은 주파수 8x8의 부호
    static const std::vector<double> C = [] { std::vector<double> c(8 * 32); for (int u = 0; u < 8; ++u) for (int x = 0; x < 32; ++x) c[u * 32 + x] = cos((2 * x + 1) * (u + 1) * 3.14159265358979 / 64); return c; }();
    double r[8 * 32], o[64];
    for (int y = 0; y < 32; ++y) for (int u = 0; u < 8; ++u) { double s = 0; for (int x = 0; x < 32; ++x) s += g32[y * 32 + x] * C[u * 32 + x]; r[u * 32 + y] = s; }
    for (int v = 0; v < 8; ++v) for (int u = 0; u < 8; ++u) { double s = 0; for (int y = 0; y < 32; ++y) s += r[u * 32 + y] * C[v * 32 + y]; o[v * 8 + u] = s; }
    double m[64]; std::copy(o, o + 64, m); std::nth_element(m, m + 32, m + 64);
    u64 h = 0; for (int i = 0; i < 64; ++i) if (o[i] > m[32]) h |= 1ull << i;
    return h;
}
static void ThumbGray(const unsigned char* th, double* g32) {
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
        double fx = std::min(15.0, std::max(0.0, (x + .5) / 2 - .5)), fy = std::min(15.0, std::max(0.0, (y + .5) / 2 - .5));
        int x0 = (int)fx, y0 = (int)fy, x1 = std::min(15, x0 + 1), y1 = std::min(15, y0 + 1); double a = fx - x0, b = fy - y0;
        auto G = [&](int X, int Y) { const unsigned char* c = th + (Y * 16 + X) * 3; return c[2] * .299 + c[1] * .587 + c[0] * .114; };
        g32[y * 32 + x] = (G(x0, y0) * (1 - a) + G(x1, y0) * a) * (1 - b) + (G(x0, y1) * (1 - a) + G(x1, y1) * a) * b;
    }
}
// 16x16 칸의 평균색을 모음. 한 줄씩 넣음 (BGRA)
struct Mosaic {
    double sum[256][3] = {}, cnt[256] = {}; u32 w, h; std::vector<int> end;
    Mosaic(u32 W, u32 H) : w(W), h(H), end(17, 0) { for (int k = 1; k <= 16; ++k) end[k] = (int)(((u64)k * w + 15) / 16); }
    void row(u32 y, const unsigned char* q) {
        int cy = (int)((u64)y * 16 / h) * 16;
        for (int k = 0; k < 16; ++k) { u32 a = end[k], b = end[k + 1]; if (a >= b) continue; u64 s0 = 0, s1 = 0, s2 = 0; const unsigned char* z = q + a * 4; for (u32 x = a; x < b; ++x, z += 4) { s0 += z[0]; s1 += z[1]; s2 += z[2]; } sum[cy + k][0] += s0; sum[cy + k][1] += s1; sum[cy + k][2] += s2; cnt[cy + k] += b - a; }
    }
    void finish(ImageInfo& g) {
        for (int i = 0; i < 256; ++i) for (int k = 0; k < 3; ++k) {
            int s = i; if (cnt[i] == 0) { int yy = i / 16, xx = i % 16; while (yy > 0 && cnt[yy * 16 + xx] == 0) --yy; while (xx > 0 && cnt[yy * 16 + xx] == 0) --xx; s = yy * 16 + xx; }
            g.thumb[i * 3 + k] = cnt[s] != 0 ? (unsigned char)(sum[s][k] / cnt[s] + .5) : 255;
        }
        double gr[1024], m = 0, v = 0; ThumbGray(g.thumb, gr); for (double x : gr) m += x; m /= 1024; for (double x : gr) v += (x - m) * (x - m); g.flat = sqrt(v / 1024) < 5; g.phash = PHash(gr);
    }
};
// JPEG: libjpeg-turbo로 1/2·1/4·1/8 크기로 바로 풂(큰 사진에서 몇 배 빠름). full이면 원래 크기로 풀어 그림 지문까지 만듦
struct JErr { jpeg_error_mgr m; jmp_buf j; };
static void JFail(j_common_ptr c) { longjmp(((JErr*)c->err)->j, 1); }
static void JQuiet(j_common_ptr, int) {}
static bool JpegDecode(const std::string& b, ImageInfo& g, bool full, Mosaic* volatile& mo, std::vector<unsigned char>& line) {
    jpeg_decompress_struct c; JErr e; c.err = jpeg_std_error(&e.m); e.m.error_exit = JFail; e.m.emit_message = JQuiet; jpeg_create_decompress(&c);
    if (setjmp(e.j)) { jpeg_destroy_decompress(&c); return false; }
    jpeg_mem_src(&c, (const unsigned char*)b.data(), (unsigned long)b.size()); jpeg_read_header(&c, TRUE);
    if (c.num_components != 3 && c.num_components != 1) { jpeg_destroy_decompress(&c); return false; }  // CMYK는 윈도우 해독기로
    g.w = (int)c.image_width; g.h = (int)c.image_height; g.bpp = c.num_components * 8; u32 m = std::min(c.image_width, c.image_height); c.scale_num = 1; c.scale_denom = full ? 1 : m >= 1024 ? 8 : m >= 512 ? 4 : m >= 256 ? 2 : 1;
    if (c.scale_denom > 1) { c.dct_method = JDCT_IFAST; c.do_fancy_upsampling = FALSE; } c.out_color_space = JCS_EXT_BGRX; jpeg_start_decompress(&c);
    mo = new Mosaic(c.output_width, c.output_height); line.assign((size_t)c.output_width * 4 * 16, 0); u64 h1 = 11, h2 = 97; JSAMPROW rows[16]; for (int i = 0; i < 16; ++i) rows[i] = &line[(size_t)i * c.output_width * 4];
    while (c.output_scanline < c.output_height) { u32 y = c.output_scanline; u32 n = jpeg_read_scanlines(&c, rows, 16); if (!n) break; for (u32 i = 0; i < n; ++i) { if (full) { XXH128_hash_t x = XXH3_128bits_withSeed(rows[i], (size_t)c.output_width * 4, h1); h1 = x.low64; h2 = Mix(h2 ^ x.high64); } mo->row(y + i, rows[i]); } }
    if (full) { g.p1 = h1 ? h1 : 1; g.p2 = h2; }
    jpeg_finish_decompress(&c); jpeg_destroy_decompress(&c); return true;
}
static bool ReadJpeg(const Item& it, ImageInfo& g, bool full) {
    std::string b; if (it.size > (256ull << 20) || !LoadAll(it.path, it.size, b) || b.size() < 4 || (unsigned char)b[0] != 0xFF || (unsigned char)b[1] != 0xD8) return false;
    Mosaic* volatile m = nullptr; std::vector<unsigned char> line; bool ok = JpegDecode(b, g, full, m, line); if (ok) { ((Mosaic*)m)->finish(g); if (!g.metaLen) ImageMeta(it.path, it.size, g); } delete (Mosaic*)m; return ok;
}
static bool ReadImage(const Item& it, ImageInfo& g, bool full = false) {
    if (ReadJpeg(it, g, full)) return true; g = ImageInfo();
    IWICImagingFactory* f = Wic(); if (!f) return false;
    IWICBitmapDecoder* d = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* c = nullptr;
    bool ok = false;
    if (SUCCEEDED(f->CreateDecoderFromFilename(IoPath(it.path).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) && SUCCEEDED(d->GetFrame(0, &fr))) {
        UINT n = 1, w = 0, h = 0; d->GetFrameCount(&n); fr->GetSize(&w, &h);
        WICPixelFormatGUID pf; IWICComponentInfo* ci = nullptr; IWICPixelFormatInfo* pi = nullptr; UINT bpp = 32;
        if (SUCCEEDED(fr->GetPixelFormat(&pf)) && SUCCEEDED(f->CreateComponentInfo(pf, &ci)) && SUCCEEDED(ci->QueryInterface(IID_IWICPixelFormatInfo, (void**)&pi))) pi->GetBitsPerPixel(&bpp);
        if (pi) pi->Release(); if (ci) ci->Release();
        g.w = (int)w; g.h = (int)h; g.bpp = (int)bpp; g.multi = n > 1;
        if (w && h && (u64)w * h <= 200000000ull && SUCCEEDED(f->CreateFormatConverter(&c)) &&
            SUCCEEDED(c->Initialize(fr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
            const UINT rows = std::max(1u, std::min(h, (4u << 20) / (w * 4 + 1) + 1));
            std::vector<unsigned char> b((size_t)w * 4 * rows);
            Mosaic mo(w, h); u64 h1 = 11 + (bpp > 32), h2 = 97; ok = true;
            for (UINT y = 0; y < h && ok; y += rows) {
                UINT rn = std::min(rows, h - y); WICRect rc = {0, (INT)y, (INT)w, (INT)rn};
                if (FAILED(c->CopyPixels(&rc, w * 4, w * 4 * rn, &b[0]))) { ok = false; break; }
                for (UINT r = 0; r < rn; ++r) {
                    unsigned char* q = &b[(size_t)r * w * 4]; u32 all = 255; for (UINT x = 0; x < w; ++x) all &= q[x * 4 + 3];
                    XXH128_hash_t z = XXH3_128bits_withSeed(q, (size_t)w * 4, h1); h1 = z.low64; h2 = Mix(h2 ^ z.high64);
                    if (all != 255) for (UINT x = 0; x < w; ++x) { unsigned char* s = q + x * 4; u32 al = s[3], v = 255 * (255 - al); for (int k = 0; k < 3; ++k) s[k] = (unsigned char)((s[k] * al + v) / 255); }  // 투명한 곳은 흰 바탕으로 봄
                    mo.row(y + r, q);
                }
            }
            if (ok) { mo.finish(g); g.p1 = h1 ? h1 : 1; g.p2 = h2; }
        }
    }
    if (c) c->Release(); if (fr) fr->Release(); if (d) d->Release();
    if (ok) ImageMeta(it.path, it.size, g);
    return ok;
}
static void Turn(const unsigned char* a, unsigned char* b, int k) {  // k: 0~3 회전, 4~7 좌우 뒤집고 회전
    for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) {
        int X = k & 4 ? 15 - x : x, Y = y;
        for (int r = 0; r < (k & 3); ++r) { int t = X; X = Y; Y = 15 - t; }
        memcpy(b + (y * 16 + x) * 3, a + (Y * 16 + X) * 3, 3);
    }
}

// ---------------------------------------------------------------- 소리: 꼬리표(ID3)를 뺀 알맹이
static bool MediaBody(const Item& it, u64& a, u64& b);
static bool Mp3Body(const Item& it, u64& a, u64& b) {
    File f(it.path, false); unsigned char h[32]; a = 0; b = it.size;
    if (!f.ok() || it.size < 4096) return false;
    if (!f.at(0, h, 10)) return false;
    if (!memcmp(h, "ID3", 3)) a = 10 + (((u64)(h[6] & 127) << 21) | ((h[7] & 127) << 14) | ((h[8] & 127) << 7) | (h[9] & 127)) + (h[5] & 0x10 ? 10 : 0);
    if (f.at(b - 128, h, 3) && !memcmp(h, "TAG", 3)) b -= 128;
    if (b > 32 && f.at(b - 32, h, 32) && !memcmp(h, "APETAGEX", 8)) { u64 n = h[12] | (h[13] << 8) | (h[14] << 16) | ((u64)h[15] << 24); if (h[23] & 0x80) n += 32; if (n < b) b -= n; }
    return a + 4096 < b;
}

// ---------------------------------------------------------------- 찾기
// 곡·영상 정보(제목, 앨범 그림 등)를 뺀 소리·영상 데이터의 자리. mp4 계열은 mdat 상자, flac은 머리 정보 뒤
static bool MediaBody(const Item& it, u64& a, u64& b) {
    wstr e = ExtOf(it.path); if (e == L"mp3") return Mp3Body(it, a, b); File f(it.path, false); unsigned char h[16]; if (!f.ok() || it.size < 64) return false;
    if (e == L"flac") {
        if (!f.at(0, h, 4) || memcmp(h, "fLaC", 4)) return false; u64 p = 4;
        for (int n = 0; n < 200; ++n) { if (p + 4 > it.size || !f.at(p, h, 4)) return false; p += 4 + ((u64)h[1] << 16 | h[2] << 8 | h[3]); if (h[0] & 0x80) { a = p; b = it.size; return a < b; } } return false;
    }
    u64 p = 0; bool ftyp = false; int found = 0;
    for (int n = 0; n < 500 && p + 8 <= it.size; ++n) {
        if (!f.at(p, h, 8)) return false; u64 s = (u64)h[0] << 24 | h[1] << 16 | h[2] << 8 | h[3], head = 8; if (s == 1) { if (!f.at(p + 8, h + 8, 8)) return false; s = 0; for (int i = 8; i < 16; ++i) s = s << 8 | h[i]; head = 16; } else if (s == 0) s = it.size - p;
        if (s < head || s > it.size - p) return false; if (!memcmp(h + 4, "ftyp", 4)) ftyp = true; if (!memcmp(h + 4, "moof", 4)) return false;  // 조각난 mp4는 다루지 않음
        if (!memcmp(h + 4, "mdat", 4) && s > head) { if (found++) return false; a = p + head; b = p + s; } p += s;
    } return ftyp && found == 1;
}
namespace {
struct Finder {
    const Options& o; Result& r; Progress& p; std::vector<Item>& it; Cache cache;
    std::vector<std::vector<int>> cls;      // 완전히 같은 파일 묶음 (첫째가 대표)
    std::vector<int> clsOf;
    std::unordered_set<wstr> badDirs;       // 건너뛴 파일이 있어 '폴더째 같음'을 말할 수 없는 폴더
    std::unordered_set<wstr> progDirs;      // 프로그램 부품이 들어 있는 폴더
    std::mutex mu;
    Finder(const Options& o_, Result& r_, Progress& p_) : o(o_), r(r_), p(p_), it(r_.items) {}
    void err(const wstr& s) { std::lock_guard<std::mutex> l(mu); r.errors.push_back(s); }
    bool pair() const { return o.files.size() == 2; }  // 고른 두 파일만 견주기: 얼마나 다르든 결과를 보여 줌
    bool ignored(int a, int b) { return o.files.empty() && !o.ignored.empty() && std::binary_search(o.ignored.begin(), o.ignored.end(), PairKey(it[a], it[b])); }

    static bool Landing(const wstr& p) { wstr l = Lower(p); for (const wchar_t* w : {L"\\downloads\\", L"\\download\\", L"\\내려받기\\", L"\\다운로드\\", L"\\받은 파일\\", L"\\temp\\", L"\\tmp\\"}) if (l.find(w) != wstr::npos) return true; return false; }
    // 확장자가 쓸 만한가: 0 알려진 형식, 1 모르는 형식·옛 형식, 2 확장자와 실제 내용이 다름, 3 확장자 없음·백업·받다 만 파일
    static int ExtRank(const Item& x) {
        wstr e = ExtOf(x.path); if (e.empty() || InList(e, L" bak old orig tmp temp part partial crdownload download backup copy dup ")) return 3;
        bool img = InList(e, L" jpg jpeg jpe jfif png bmp gif webp "), arc = InList(e, L" zip cbz rar cbr 7z cb7 ");
        if (img || arc) {
            unsigned char h[12] = {}; File f(x.path, false);
            if (f.ok() && x.size >= 12 && f.at(0, h, 12)) {
                const wchar_t* t = h[0] == 0xFF && h[1] == 0xD8 ? L" jpg jpeg jpe jfif " : !memcmp(h, "\x89PNG", 4) ? L" png " : !memcmp(h, "GIF8", 4) ? L" gif " : !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WEBP", 4) ? L" webp " : !memcmp(h, "PK\3\4", 4) ? L" zip cbz " : !memcmp(h, "Rar!", 4) ? L" rar cbr " : !memcmp(h, "7z\xBC\xAF", 4) ? L" 7z cb7 " : h[0] == 'B' && h[1] == 'M' ? L" bmp " : nullptr;
                if (t && !InList(e, t)) return 2;
            }
        }
        return CatOf(e) == C_ETC || InList(e, L" cap text bmp ") ? 1 : 0;
    }
    // 남길 파일로 a가 b보다 나은가 (내용이 같은 경우)
    bool better(int a, int b, bool textual = false) {
        const Item &x = it[a], &y = it[b];
        if (x.prot != y.prot) return x.prot;
        bool wx = OddPath(x.name()), wy = OddPath(y.name()); if (wx != wy) return !wx;   // 윈도우에서 열 수 있는 이름을 남김
        int ex = 0, ey = 0; if (ExtOf(x.path) != ExtOf(y.path)) { ex = ExtRank(x); ey = ExtRank(y); }   // 진짜 확장자를 가진 파일이 어떤 기준보다 먼저
        if (ex != ey && (!textual || std::max(ex, ey) >= 3)) return ex < ey;
        if (o.keepRule == 1 && x.mtime != y.mtime) return x.mtime > y.mtime;
        if (o.keepRule == 2 && x.mtime != y.mtime) return x.mtime < y.mtime;
        if (o.keepRule == 3 && x.root != y.root) return x.root < y.root;
        if (o.keepRule == 4 && x.path.size() != y.path.size()) return x.path.size() < y.path.size();
        // 동일한 내용의 후보끼리만 용량을 비교한다. 보호/정상 형식 우선 및 본문·해상도·속 파일 비교는 유지.
        if (o.keepRule == 5 && x.size != y.size) return x.size > y.size;
        wstr s = StemOf(x.name()), t = StemOf(y.name()); bool cx = StripCopy(s), cy = StripCopy(t);
        if (cx != cy) return !cx;
        bool lx = Landing(x.path), ly = Landing(y.path); if (lx != ly) return !lx;   // 내려받기 폴더보다 정리해 둔 폴더의 파일
        if (textual && x.mtime != y.mtime) return x.mtime > y.mtime;   // 글은 나중에 정리한 쪽
        if (ex != ey) return ex < ey;
        if (x.root != y.root) return x.root < y.root;
        size_t dx = std::count(x.path.begin(), x.path.end(), L'\\'), dy = std::count(y.path.begin(), y.path.end(), L'\\');
        if (dx != dy) return dx < dy;
        if (x.mtime != y.mtime) return x.mtime < y.mtime;
        return x.path < y.path;
    }

    // 프로그램 폴더 속 작은 파일(아이콘·예제 등)은 똑같아도 제자리에 있어야 하므로 자동으로 고르지 않음. 모델처럼 큰 파일은 제외
    bool inProgram(const Item& x) {
        if (x.size >= (1 << 20) || !o.files.empty()) return false;
        wstr e = ExtOf(x.path); if (InList(e, L" epub hwp hwpx docx odt cbz cbr ")) return false; if (x.text && x.text->chCount > 1) return false; if (x.text && x.size >= 30000 && x.text->script >= 1 && x.text->script <= 3) return false;  // 소설과 문서는 프로그램 부품이 아님. 모음집에 dll 하나 섞였다고 모두 빼지 않게
        wstr d = Lower(x.dir()); size_t rl = o.roots[x.root].path.size();
        for (int k = 0; k < 4 && d.size() >= rl; ++k) { if (progDirs.count(d)) return true; size_t s = d.find_last_of(L'\\'); if (s == wstr::npos) break; d = d.substr(0, s); }
        return false;
    }

    static bool MacSide(const wstr& p, u64 size) { unsigned char h[4]; File f(p, false); return size >= 26 && f.ok() && f.at(0, h, 4) && !memcmp(h, "\0\5\x16\7", 4); }

    // --- 1. 목록
    void walk() {
        p.stage = 1; p.done = 0; p.total = 0;
        if (!o.files.empty()) { for (auto& f : o.files) { Item x; x.path = f; if (!Stat(f, x.size, x.mtime)) { err(f); continue; } x.cat = CatOf(ExtOf(f)); ++r.files; r.bytes += x.size; if (x.size) it.push_back(std::move(x)); } return; }
        std::unordered_map<wstr, int> rootAt;
        for (size_t i = 0; i < o.roots.size(); ++i) { wstr l = Lower(o.roots[i].path); while (l.size() > 3 && l.back() == L'\\') l.pop_back(); if (!rootAt.count(l)) rootAt[l] = (int)i; }
        wstr quar = Lower(o.quarantine);
        for (auto& ra : rootAt) {
            const Root& rt = o.roots[ra.second]; if (rt.kind == ROOT_SKIP) continue;
            wstr top = rt.path; while (top.size() > 3 && top.back() == L'\\') top.pop_back();
            std::vector<wstr> st{top};
            while (!st.empty() && !p.cancel) {
                wstr d = st.back(); st.pop_back();
                WIN32_FIND_DATAW fd; wstr base = d.back() == L'\\' ? d : d + L"\\";
                HANDLE h = FindFirstFileExW((LongPath(base) + L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
                auto bad = [&] { badDirs.insert(Lower(d)); };
                if (h == INVALID_HANDLE_VALUE) { if (GetLastError() != ERROR_FILE_NOT_FOUND) { err(d); } bad(); continue; }
                do {
                    wstr n = fd.cFileName, full = base + n; if (n == L"." || n == L"..") continue;
                    if (!o.skipName.empty()) { wstr z; if (NameRule(o.skipName, n, false, z)) { bad(); continue; } }  // 직접 정한 이름 규칙
                    DWORD at = fd.dwFileAttributes; bool linked = (at & FILE_ATTRIBUTE_REPARSE_POINT) && (fd.dwReserved0 & 0x20000000);  // 다른 곳을 가리키는 연결. 원드라이브 폴더는 해당하지 않음
                    if (at & FILE_ATTRIBUTE_DIRECTORY) {
                        wstr low = Lower(full);
                        if (rootAt.count(low)) { if (o.sub) bad(); continue; }                  // 따로 넣은 폴더는 그 설정대로
                        if (!o.sub || linked || (!quar.empty() && low == quar) || IsRecoverName(n) || Lower(n) == L"$recycle.bin" || Lower(n) == L"system volume information" ||
                            (o.skipProgram && (SkipDirName(Lower(n)) || (at & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)))) || !SafeFolderProblem(full).empty()) { bad(); continue; }
                        if (o.skipProgram && ThumbDir(Lower(n))) { ++r.thumbDirs; bad(); continue; }
                        st.push_back(full); continue;
                    }
                    if (n == L".DS_Store" || (n.compare(0, 2, L"._") == 0 && MacSide(full, ((u64)fd.nFileSizeHigh << 32) | fd.nFileSizeLow))) continue;  // 맥이 만든 부속 파일: 비교하지도 옮기지도 않음
                    ++p.done;
                    if (at & (0x00001000 | 0x00040000 | 0x00400000)) { ++r.cloud; bad(); continue; }          // 열면 내려받기가 시작되는 클라우드 파일
                    if (InList(ExtOf(n), L" dll pyd py js mjs css ")) { wstr q = Lower(d); size_t c = q.find_last_of(L'\\'); if (!InList(c == wstr::npos ? q : q.substr(c + 1), L" downloads download 내려받기 다운로드 ")) progDirs.insert(q); }  // 내려받기 폴더 바로 밑의 것은 받아 둔 파일일 뿐
                    if (linked || (at & FILE_ATTRIBUTE_SYSTEM)) { if (Lower(n) != L"desktop.ini" && Lower(n) != L"thumbs.db") bad(); continue; }
                    Item x; x.path = full; x.size = ((u64)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
                    x.mtime = ((u64)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
                    ++r.files; r.bytes += x.size;
                    x.cat = CatOf(ExtOf(n)); x.root = ra.second; x.prot = rt.kind == ROOT_PROTECT;
                    if (x.size == 0 || x.size < o.minSize || !o.cats[x.cat]) { bad(); continue; }
                    it.push_back(std::move(x));
                } while (!p.cancel && FindNextFileW(h, &fd));
                FindClose(h);
            }
        }
        std::sort(it.begin(), it.end(), [](const Item& a, const Item& b) { return a.path < b.path; });
    }

    // --- 2. 완전히 같은 파일
    void exact() {
        p.stage = 2;
        std::vector<int> v(it.size()); for (size_t i = 0; i < v.size(); ++i) v[i] = (int)i;
        std::sort(v.begin(), v.end(), [&](int a, int b) { return it[a].size != it[b].size ? it[a].size > it[b].size : a < b; });
        std::vector<int> cand; std::vector<int> need; std::vector<u64> q(it.size(), 0);
        for (size_t i = 0; i < v.size();) { size_t j = i; while (j < v.size() && it[v[j]].size == it[v[i]].size) ++j; if (j - i > 1) cand.insert(cand.end(), v.begin() + i, v.begin() + j); i = j; }
        p.done = 0; p.total = 0;
        Parallel(cand.size(), Cores(), p, [&](size_t k) { Item& x = it[cand[k]]; if (x.size > (1 << 20) && !QuickHash(x, q[cand[k]])) { q[cand[k]] = Mix(cand[k] + 12345); err(x.path); } });
        std::sort(cand.begin(), cand.end(), [&](int a, int b) { return it[a].size != it[b].size ? it[a].size > it[b].size : q[a] != q[b] ? q[a] < q[b] : a < b; });
        u64 tot = 0;
        for (size_t i = 0; i < cand.size();) { size_t j = i; while (j < cand.size() && it[cand[j]].size == it[cand[i]].size && q[cand[j]] == q[cand[i]]) ++j; if (j - i > 1) for (size_t k = i; k < j; ++k) { need.push_back(cand[k]); tot += it[cand[k]].size; } i = j; }
        p.total = tot;
        Parallel(need.size(), std::min(4, Cores()), p, [&](size_t k) {
            Item& x = it[need[k]]; CacheRec c;
            if (x.size > (1 << 20) && cache.get(x, 1, c)) { memcpy(x.sha, c.sha, 32); x.hashed = x.fromCache = true; p.done += x.size; return; }
            DiskTurn turn(x.path); x.hashed = FileHash(x.path, 0, x.size, x.sha, p);
            if (!x.hashed) { if (!p.cancel) err(x.path); } else if (x.size > (1 << 20)) cache.put(x, 1, nullptr);
        });
        if (p.cancel) return;
        std::vector<int> hs; for (int k : need) if (it[k].hashed) hs.push_back(k);
        std::sort(hs.begin(), hs.end(), [&](int a, int b) { int c = memcmp(it[a].sha, it[b].sha, 32); return c ? c < 0 : it[a].size != it[b].size ? it[a].size < it[b].size : a < b; });
        clsOf.assign(it.size(), -1);
        for (size_t i = 0; i < hs.size();) {
            size_t j = i; while (j < hs.size() && !memcmp(it[hs[j]].sha, it[hs[i]].sha, 32) && it[hs[j]].size == it[hs[i]].size) ++j;
            if (j - i > 1) {
                std::vector<int> g; std::unordered_set<u64> ids;
                for (size_t k = i; k < j; ++k) {  // 하드링크나 네트워크 경로처럼 이름만 둘인 한 파일은 뺌
                    BY_HANDLE_FILE_INFORMATION bi; File f(it[hs[k]].path);
                    if (f.ok() && GetFileInformationByHandle(f.h, &bi) && (bi.nFileIndexHigh | bi.nFileIndexLow)) {
                        u64 id = Mix(((u64)bi.nFileIndexHigh << 32 | bi.nFileIndexLow) ^ Mix(bi.dwVolumeSerialNumber));
                        if (!ids.insert(id).second) { clsOf[hs[k]] = -2; continue; }
                    }
                    g.push_back(hs[k]);
                }
                std::sort(g.begin(), g.end(), [&](int a, int b) { return better(a, b); });
                std::vector<int> kept{g[0]};
                for (size_t k = 1; k < g.size(); ++k) if (!ignored(g[0], g[k])) kept.push_back(g[k]); else clsOf[g[k]] = -2;
                if (kept.size() > 1) { for (int k : kept) clsOf[k] = (int)cls.size(); cls.push_back(kept); }
            }
            i = j;
        }
    }

    // --- 3. 폴더째 같음
    void folders() {
        std::unordered_map<wstr, std::vector<int>> files; std::unordered_map<wstr, std::vector<wstr>> kids; std::unordered_set<wstr> bad = badDirs;
        std::vector<wstr> rootLow; for (auto& x : o.roots) { wstr l = Lower(x.path); while (l.size() > 3 && l.back() == L'\\') l.pop_back(); rootLow.push_back(l); }
        std::unordered_map<wstr, wstr> shown;
        auto up = [](const wstr& d) { size_t s = d.find_last_of(L'\\'); return s == wstr::npos ? wstr() : d.substr(0, s); };
        for (size_t i = 0; i < it.size(); ++i) {
            wstr d = it[i].dir(), l = Lower(d); const wstr& rl = rootLow[it[i].root];
            files[l].push_back((int)i);
            while (!shown.count(l)) { shown[l] = d; if (l.size() <= rl.size() || !Under(l, rl)) break; wstr u = up(l); kids[u].push_back(l); d = up(d); l = u; if (l.empty()) break; }
        }
        std::vector<wstr> dirs; for (auto& s : shown) dirs.push_back(s.first);
        std::sort(dirs.begin(), dirs.end(), [](const wstr& a, const wstr& b) { size_t x = std::count(a.begin(), a.end(), L'\\'), y = std::count(b.begin(), b.end(), L'\\'); return x != y ? x > y : a < b; });
        for (auto& b : badDirs) { wstr l = up(b); while (!l.empty() && bad.insert(l).second) l = up(l); }
        std::unordered_map<wstr, u64> sig; std::unordered_map<wstr, std::vector<int>> all;
        for (auto& d : dirs) {
            if (bad.count(d)) continue;
            std::vector<u64> h; bool ok = true; std::vector<int> a;
            for (int f : files[d]) { if (clsOf[f] < 0) { ok = false; break; } h.push_back(HashW(Lower(it[f].name()), 1000 + clsOf[f])); a.push_back(f); }
            if (ok) for (auto& k : kids[d]) { auto s = sig.find(k); if (s == sig.end()) { ok = false; break; } h.push_back(HashW(k.substr(k.find_last_of(L'\\') + 1), s->second)); auto& c = all[k]; a.insert(a.end(), c.begin(), c.end()); }
            if (!ok) continue;
            std::sort(h.begin(), h.end()); sig[d] = HashBytes(h.data(), h.size() * 8, 9); all[d] = a;
        }
        std::unordered_map<u64, std::vector<wstr>> by; for (auto& s : sig) if (all[s.first].size() >= 2) by[s.second].push_back(s.first);
        std::vector<std::vector<wstr>> gs; for (auto& b : by) if (b.second.size() > 1) gs.push_back(b.second);
        for (auto& g : gs) std::sort(g.begin(), g.end());
        std::sort(gs.begin(), gs.end(), [&](const std::vector<wstr>& a, const std::vector<wstr>& b) { size_t x = all[a[0]].size(), y = all[b[0]].size(); return x != y ? x > y : a[0] < b[0]; });
        for (auto& g : gs) {
            bool ok = true; std::unordered_map<int, int> cnt;
            for (auto& d : g) for (int f : all[d]) { if (it[f].group >= 0) ok = false; ++cnt[clsOf[f]]; }
            for (size_t a = 0; a < g.size() && ok; ++a) for (size_t b = 0; b < g.size(); ++b) if (a != b && Under(g[a], g[b])) ok = false;
            for (auto& c : cnt) if (cls[c.first].size() != (size_t)c.second) ok = false;
            if (!ok) continue;
            auto rel = [&](int f, const wstr& d) { return Lower(it[f].path).substr(d.size()); };
            std::sort(g.begin(), g.end(), [&](const wstr& a, const wstr& b) {
                int x = all[a][0], y = all[b][0]; if (it[x].prot != it[y].prot) return (bool)it[x].prot;
                wstr s = Nfc(a.substr(a.find_last_of(L'\\') + 1)), t = Nfc(b.substr(b.find_last_of(L'\\') + 1)); bool cx = StripCopy(s), cy = StripCopy(t);
                if (cx != cy) return !cx;
                if (it[x].root != it[y].root) return it[x].root < it[y].root;
                return a.size() != b.size() ? a.size() < b.size() : a < b; });
            Group G; std::unordered_map<wstr, int> keep; int gi = (int)r.groups.size();
            for (int f : all[g[0]]) { keep[rel(f, g[0])] = f; it[f].group = gi; it[f].rel = R_KEEP; it[f].base = -1; it[f].note = L"남길 폴더의 파일"; G.items.push_back(f); }
            u64 catSz[C_N] = {}; for (int f : G.items) catSz[it[f].cat] += it[f].size;
            G.cat = (Cat)(std::max_element(catSz, catSz + C_N) - catSz);
            G.dirs.push_back(shown[g[0]]);
            for (size_t k = 1; k < g.size(); ++k) {
                G.dirs.push_back(shown[g[k]]);
                bool prog = false; for (int f : all[g[k]]) if (InList(ExtOf(it[f].path), L" exe dll sys py pyd js ")) prog = true;
                for (int f : all[g[k]]) { Item& x = it[f]; x.group = gi; x.base = keep[rel(f, g[k])]; x.rel = R_EXACT; x.score = 100; x.note = L"폴더째 같음"; x.can = !x.prot && !prog; G.items.push_back(f); }
            }
            r.groups.push_back(G);
        }
    }

    // 대표(완전히 같은 파일 묶음마다 하나)만 비교에 넣음
    std::vector<int> reps(Cat c) {
        std::vector<int> v;
        for (size_t i = 0; i < it.size(); ++i) if (it[i].cat == c && it[i].group < 0 && clsOf[i] != -2 && (clsOf[i] < 0 || cls[clsOf[i]][0] == (int)i)) v.push_back((int)i);
        return v;
    }
    void link(int x, int base, Rel rel, double score, const wstr& note, bool can) {
        Item& a = it[x]; a.base = base; a.rel = rel; a.score = score; a.note = note; a.can = can && !a.prot;
    }
    static wstr Pct(double v) { wchar_t b[24]; if (v > 99.9) v = 99.9; swprintf(b, 24, v >= 99 ? L"%.1f%%" : L"%.0f%%", v); return b; }

    // 읽어 둔 글: 확인할 때 다시 읽고 풀지 않도록 남는 메모리의 일부에 둠
    std::unordered_map<int, std::pair<U32, wstr>> kept; std::atomic<u64> keptBytes{0}; u64 keptMax = 0;
    bool text(int i, U32& s, wstr& e) { { std::lock_guard<std::mutex> l(mu); auto k = kept.find(i); if (k != kept.end()) { s = k->second.first; e = k->second.second; return true; } } return ReadText(it[i], s, e); }

    // --- 4. 글
    void texts() {
        p.stage = 3; MEMORYSTATUSEX ms = {}; ms.dwLength = sizeof ms; if (GlobalMemoryStatusEx(&ms)) keptMax = std::min<u64>(ms.ullAvailPhys / 4, 4ull << 30);
        std::vector<int> v; for (int i : reps(C_TEXT)) if (TextExt(ExtOf(it[i].path)) && it[i].size <= kTextMax) v.push_back(i);
        // 완전히 같은 파일뿐이어도 회차 정보를 보여 주기 위해 대표는 모두 읽음
        u64 bytes = 0; for (int i : v) bytes += it[i].size;
        p.done = 0; p.total = bytes * 2;
        u64 rate = 64; while (bytes / 2 / rate > 12000000) rate *= 2;
        std::vector<std::pair<u64, int>> idx, idxS; std::vector<u32> ns(it.size(), 0), nsS(it.size(), 0);  // S: 1,500자 이하의 짧은 글. 더 촘촘히 뽑아 짧은 글끼리 견줌
        Parallel(v.size(), Cores(), p, [&](size_t k) {
            Item& x = it[v[k]];
            try {
                U32 s; auto t = std::make_unique<TextInfo>();
                if (ReadText(x, s, t->enc)) {
                    Norm n; Normalize(s, n, false);
                    t->chars = n.t.size(); t->h1 = HashBytes(n.t.data(), n.t.size() * 4, 3); t->h2 = HashBytes(n.t.data(), n.t.size() * 4, 0x55AA1234); { U32 z = Strict(s, t->broken); t->s1 = HashBytes(z.data(), z.size() * 4, 5); t->s2 = HashBytes(z.data(), z.size() * 4, 0x77CC9911); }
                    size_t c[5] = {}; for (size_t i = 0; i < n.t.size(); i += 1 + n.t.size() / 20000) { char32_t q = n.t[i]; c[q >= 0xAC00 && q < 0xD7A4 ? 1 : q >= 0x3040 && q < 0x3100 ? 3 : q >= 0x4E00 && q < 0xA000 ? 2 : q < 0x250 && !(q >= '0' && q <= '9') ? 4 : 0]++; }
                    t->script = c[3] * 5 > c[2] + c[3] && c[3] > c[1] ? 3 : (int)(std::max_element(c + 1, c + 5) - c);
                    Chapters(s, *t);
                    size_t a = 0; while (a < s.size() && s[a] <= 32) ++a;
                    t->head = OneLine(W32(s, a, 600));
                    std::vector<u64> g; if (n.t.size() >= 300) Grams(n.t, [&](size_t, u64 h) { if (h % rate == 0) g.push_back(h); });
                    std::sort(g.begin(), g.end()); g.erase(std::unique(g.begin(), g.end()), g.end());
                    std::vector<u64> gs; if (n.t.size() >= 40 && n.t.size() <= 1500) Grams(n.t, [&](size_t, u64 h) { if (h % (n.t.size() < 400 ? (v.size() > 20000 ? 4 : 1) : (v.size() > 20000 ? 16 : 4)) == 0) gs.push_back(h); }); std::sort(gs.begin(), gs.end()); gs.erase(std::unique(gs.begin(), gs.end()), gs.end());
                    bool keep = !(g.empty() && gs.empty()) && (keptBytes += s.size() * 4) <= keptMax; if (!keep && !(g.empty() && gs.empty())) keptBytes -= s.size() * 4;
                    t->plain = InList(ExtOf(x.path), L" txt cap text md ");
                    std::lock_guard<std::mutex> l(mu); if (keep) kept.emplace(v[k], std::make_pair(std::move(s), t->enc));
                    ns[v[k]] = (u32)g.size(); for (u64 h : g) idx.push_back({h, v[k]}); nsS[v[k]] = (u32)gs.size(); for (u64 h : gs) idxS.push_back({h, v[k]});
                    x.text = std::move(t);
                }
            } catch (const std::bad_alloc&) { err(x.path); }
            p.done += x.size;
        });
        if (p.cancel) return;
        // 본문이 같은 글
        std::vector<int> w; for (int i : v) if (it[i].text && it[i].text->chars >= 50) w.push_back(i);
        std::sort(w.begin(), w.end(), [&](int a, int b) { auto &x = *it[a].text, &y = *it[b].text; return x.chars != y.chars ? x.chars > y.chars : x.h1 != y.h1 ? x.h1 < y.h1 : x.h2 != y.h2 ? x.h2 < y.h2 : x.plain != y.plain ? x.plain : better(a, b, true); });
        std::vector<int> lead;
        for (size_t i = 0; i < w.size();) {
            size_t j = i + 1; auto& x = *it[w[i]].text; lead.push_back(w[i]);
            for (; j < w.size() && it[w[j]].text->chars == x.chars && it[w[j]].text->h1 == x.h1 && it[w[j]].text->h2 == x.h2; ++j) {
                if (ignored(w[i], w[j])) continue;
                // 기호·숫자까지 똑같은 짝을 먼저 찾고, 없으면 묶기만 하고 자동으로 고르지 않음
                const TextInfo& tb = *it[w[j]].text; size_t k = i; auto strict = [&](size_t z) { const TextInfo& q = *it[w[z]].text; return !q.broken && !tb.broken && q.s1 == tb.s1 && q.s2 == tb.s2 && !ignored(w[z], w[j]); };
                while (k < j && !(strict(k) && ExtOf(it[w[k]].path) == ExtOf(it[w[j]].path))) ++k; if (k == j) { k = i; while (k < j && !(strict(k) && it[w[k]].text->plain == tb.plain)) ++k; } if (k == j) { k = i; while (k < j && !strict(k)) ++k; } bool st = k < j; if (!st) k = i; else if (k != i && it[w[k]].base < 0) { k = i; st = strict(i); }
                const TextInfo& ta = *it[w[k]].text; bool plain = ta.plain && tb.plain, fmt = !plain && ExtOf(it[w[k]].path) != ExtOf(it[w[j]].path);
                link(w[j], w[k], R_SAME, 100, plain ? st ? L"공백·줄바꿈·저장 방식 차이" : ta.broken || tb.broken ? L"글은 같지만 깨진 글자가 있음" : L"글은 같지만 문장부호·기호나 쪽 번호가 다름" : fmt ? L"본문 같음 · 파일 형식이 다름" : L"본문 같음 · 그림·서식은 다를 수 있음", plain && st);
            }
            i = j;
        }
        if (o.nearLevel == 0) { kept.clear(); return; }
        const double thr = pair() ? 0 : o.nearLevel == 1 ? 95 : o.nearLevel == 2 ? 85 : 65;
        // 겹치는 토막 수로 후보를 고름
        std::vector<int> pos(it.size(), -1); for (size_t i = 0; i < lead.size(); ++i) pos[lead[i]] = (int)i;
        std::vector<std::vector<std::pair<double, int>>> cand(lead.size());
        auto pickFrom = [&](std::vector<std::pair<u64, int>>& ix, const std::vector<u32>& cntOf) {
            std::sort(ix.begin(), ix.end()); std::unordered_map<u64, u32> hit;
            for (size_t i = 0; i < ix.size() && !p.cancel;) {
                size_t j = i; while (j < ix.size() && ix[j].first == ix[i].first) ++j;
                if (j - i > 1 && j - i <= 120) for (size_t a = i; a < j; ++a) for (size_t b = a + 1; b < j; ++b) { int x = pos[ix[a].second], y = pos[ix[b].second]; if (x < 0 || y < 0) continue; if (x > y) std::swap(x, y); ++hit[((u64)y << 32) | (u32)x]; }  // y가 짧은 글
                i = j;
            }
            ix.clear(); ix.shrink_to_fit();
            for (auto& h : hit) { int y = (int)(h.first >> 32), x = (int)(u32)h.first; double e = 100.0 * h.second / std::max<u32>(1, cntOf[lead[y]]); if (e < thr * .6) continue; auto& c = cand[y]; auto k = std::find_if(c.begin(), c.end(), [&](auto& q) { return q.second == x; }); if (k == c.end()) c.push_back({e, x}); else k->first = std::max(k->first, e); }
        };
        pickFrom(idx, ns); pickFrom(idxS, nsS);
        if (pair() && lead.size() == 2) cand[1] = {{100.0, 0}};
        std::vector<char> child(lead.size(), 0); std::vector<std::vector<int>> under(lead.size());
        // 후보를 실제 글로 다시 확인: 기준 글마다 한 번만 읽음. 확인에 실패하면 다음 후보로 넘어감
        std::vector<size_t> at(lead.size(), 0);
        for (auto& c : cand) std::sort(c.begin(), c.end(), [](auto& a, auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
        for (int round = 0; round < 4 && !p.cancel; ++round) {
            for (auto& u : under) u.clear();
            bool any = false;
            for (size_t y = 0; y < lead.size(); ++y) {
                if (child[y]) continue;
                while (at[y] < cand[y].size() && (child[cand[y][at[y]].second] || ignored(lead[cand[y][at[y]].second], lead[y]))) ++at[y];
                if (at[y] < cand[y].size()) { under[cand[y][at[y]].second].push_back((int)y); ++at[y]; any = true; }
            }
            if (!any) break;
            std::vector<int> xs; for (size_t x = 0; x < lead.size(); ++x) if (!under[x].empty()) xs.push_back((int)x);
            std::vector<char> done(child); std::atomic<size_t> cnt{0};
            Parallel(xs.size(), std::min(4, Cores()), p, [&](size_t xi) { int x = xs[xi]; try {
                if (round == 0) p.done = bytes + (u64)((double)bytes * cnt++ / xs.size());
                U32 s; wstr e; if (!text(lead[x], s, e)) return;
                Norm n; Normalize(s, n, false); GramSet gs; gs.build(n.t); U32 big; bool bigBroken = false;
                for (int y : under[x]) {
                    if (p.cancel) return; Item& q = it[lead[y]]; U32 t; wstr e2; if (!text(lead[y], t, e2)) continue;
                    Norm m; Normalize(t, m, true); if (m.t.empty()) continue;
                    std::vector<char> cov(m.t.size() + 1, 0); size_t reach = 0;
                    Grams(m.t, [&](size_t i, u64 h) { if (gs.has(h)) { for (size_t z = std::max(i, reach); z < i + K; ++z) cov[z] = 1; reach = i + K; } });
                    size_t miss = 0; for (size_t i = 0; i < m.t.size(); ++i) miss += !cov[i];
                    double sc = 100.0 * (m.t.size() - miss) / m.t.size();
                    if (sc < thr) continue;
                    std::vector<wstr> only;
                    for (size_t i = 0; i < m.t.size() && only.size() < 8;) {
                        if (cov[i]) { ++i; continue; }
                        size_t j = i, last = i; while (j < m.t.size() && j - last < 16) { if (!cov[j]) last = j; ++j; }
                        size_t a = m.at[i], b = m.at[last] + 1; wstr z = OneLine(W32(t, a, std::min<size_t>(b - a, 160))); if (b - a > 160) z += L" …";
                        only.push_back(z); i = last + 1;
                    }
                    std::vector<wstr> back; if (pair()) {  // 상대에만 있는 글도 찾음
                        GramSet gm; gm.build(m.t); Norm f; Normalize(s, f, true); std::vector<char> cv(f.t.size() + 1, 0); size_t rc = 0; Grams(f.t, [&](size_t i, u64 h) { if (gm.has(h)) { for (size_t z = std::max(i, rc); z < i + K; ++z) cv[z] = 1; rc = i + K; } });
                        for (size_t i = 0; i < f.t.size() && back.size() < 8;) { if (cv[i]) { ++i; continue; } size_t j = i, last = i; while (j < f.t.size() && j - last < 16) { if (!cv[j]) last = j; ++j; } size_t a = f.at[i], b = f.at[last] + 1; wstr z = OneLine(W32(s, a, std::min<size_t>(b - a, 160))); if (b - a > 160) z += L" …"; back.push_back(z); i = last + 1; }
                    }
                    bool strictIn = false; if (!miss && n.t.find(m.t) != U32::npos) { bool br = false; if (big.empty()) big = Strict(s, bigBroken); U32 z = Strict(t, br); strictIn = !br && big.find(z) != U32::npos; }
                    bool longer = it[lead[x]].text->chars > m.t.size() + m.t.size() / 50;
                    std::lock_guard<std::mutex> l(mu);
                    done[y] = 1;
                    bool whole = !miss && n.t.find(m.t) != U32::npos;  // 처음부터 끝까지 그대로 이어져 들어 있을 때만 '포함'
                    if (!miss && !whole) link(lead[y], lead[x], R_NEAR, 99.9, L"내용은 모두 있지만 순서나 이어짐이 다름", false);
                    else if (!miss && q.text->plain && it[lead[x]].text->plain && !strictIn) link(lead[y], lead[x], longer ? R_INSIDE : R_SAME, 100, longer ? L"더 긴 파일에 있음 · 문장부호·기호나 쪽 번호는 다름" : L"글은 같지만 문장부호·기호나 쪽 번호가 다름", false);
                    else if (!miss) link(lead[y], lead[x], longer ? R_INSIDE : R_SAME, 100, longer ? L"더 긴 파일에 모두 있음" : L"상대 파일에 모두 있음", q.text->plain && it[lead[x]].text->plain);
                    else link(lead[y], lead[x], R_NEAR, sc, Pct(sc) + (longer ? L"가 긴 파일에 있음 · 다른 글자 " : L" 같음 · 다른 글자 ") + NumText(miss) + L"자", false);
                    q.only = only; if (pair()) it[lead[x]].only = back;
                }
                } catch (const std::bad_alloc&) { err(it[lead[x]].path); } });
            child = done;
            // 이번에 다른 글 밑으로 들어간 글이 이미 기준이었으면, 그 아래 글은 그대로 두어도 됨(base를 따라가면 남는 글이 나옴)
        }
        kept.clear(); p.done = p.total.load();
    }

    static wstr ShotNo(const wstr& n) { for (size_t i = 0; i < n.size(); ++i) if (IsDig(n[i])) { size_t j = i; while (j < n.size() && IsDig(n[j])) ++j; if (j - i >= 3) return n.substr(0, j); i = j; } return L""; }  // DSC03480.JPG → DSC03480

    // --- 5. 사진
    void images() {
        p.stage = 4; std::vector<int> v = reps(C_IMG); p.done = 0; p.total = v.size();
        Parallel(v.size(), Cores(), p, [&](size_t k) {
            Item& x = it[v[k]]; CacheRec c;
            if (cache.get(x, 2, c)) x.img = std::make_unique<ImageInfo>(c.img);
            else { auto g = std::make_unique<ImageInfo>(); try { if (ReadImage(x, *g)) { cache.put(x, 2, g.get()); x.img = std::move(g); } } catch (const std::bad_alloc&) {} }
            ++p.done;
        });
        if (p.cancel) return;
        std::vector<int> w; for (int i : v) if (it[i].img) w.push_back(i); else if (!InList(ExtOf(it[i].path), L" psd ico ")) ++r.badImages;
        auto px = [&](int i) { return (u64)it[i].img->w * it[i].img->h; };
        // JPEG는 작게만 풀었으므로, 크기가 같고 거의 똑같아 보이는 짝이 있는 것만 끝까지 풀어 점 하나까지 비교함
        std::vector<int> bs = w; std::sort(bs.begin(), bs.end(), [&](int a, int b) { const ImageInfo &x = *it[a].img, &y = *it[b].img; return x.w != y.w ? x.w < y.w : x.h != y.h ? x.h < y.h : a < b; });
        std::vector<char> need(it.size(), 0);
        for (size_t i = 0; i < bs.size() && !p.cancel; ++i) for (size_t j = i + 1; j < bs.size(); ++j) {
            const ImageInfo &x = *it[bs[i]].img, &y = *it[bs[j]].img; if (x.w != y.w || x.h != y.h) break; if (Bits(x.phash ^ y.phash) > 8) continue;
            int mx = 0; for (int z = 0; z < 768 && mx <= 4; ++z) mx = std::max(mx, abs(x.thumb[z] - y.thumb[z])); if (mx <= 4) need[bs[i]] = need[bs[j]] = 1;
        }
        std::vector<int> fl; for (int i : bs) if (need[i] && !it[i].img->p1) fl.push_back(i);
        p.total += fl.size(); Parallel(fl.size(), Cores(), p, [&](size_t k) { Item& x = it[fl[k]]; ImageInfo g = *x.img; try { if (ReadImage(x, g, true)) { x.img->p1 = g.p1; x.img->p2 = g.p2; cache.put(x, 2, x.img.get()); } } catch (const std::bad_alloc&) {} ++p.done; });
        if (p.cancel) return;
        // 그림이 똑같은 것끼리 묶고, 생성·촬영 정보가 있는 쪽을 기준으로 삼음
        std::map<std::array<u64, 3>, std::vector<int>> same; std::vector<int> lead;
        for (int i : w) { const ImageInfo& g = *it[i].img; if (g.multi) continue; if (!g.p1) { lead.push_back(i); continue; } same[{g.p1, g.p2, (u64)g.w << 32 | (u32)g.h}].push_back(i); }
        for (auto& s : same) {
            auto& v = s.second; int b = v[0]; for (int i : v) { const Item &x = it[i], &y = it[b]; if (x.prot != y.prot ? x.prot : (x.img->metaLen > 0) != (y.img->metaLen > 0) ? x.img->metaLen > 0 : better(i, b)) b = i; }
            lead.push_back(b);
            for (int i : v) {
                if (i == b) continue; if (ignored(b, i)) { lead.push_back(i); continue; } const ImageInfo &g = *it[i].img, &k = *it[b].img;
                bool ext = ExtOf(it[b].path) == ExtOf(it[i].path) || (ExtOf(it[b].path).substr(0, 2) == L"jp" && ExtOf(it[i].path).substr(0, 2) == L"jp"), meta = g.metaLen == 0 || (g.metaLen == k.metaLen && g.metaHash == k.metaHash);
                link(i, b, R_SAME, 100, !meta ? L"생성·촬영 정보가 서로 다름" : !ext ? L"파일 형식만 다름" : g.metaLen == 0 && k.metaLen ? L"이 파일엔 생성·촬영 정보가 없음" : L"저장 방식만 다름", meta && ext && g.metaKnown && k.metaKnown && g.bpp <= k.bpp);
            }
        }
        std::sort(lead.begin(), lead.end(), [&](int a, int b) { return px(a) != px(b) ? px(a) > px(b) : it[a].size != it[b].size ? it[a].size > it[b].size : a < b; });
        if (o.nearLevel == 0) return;
        const int ham = pair() ? 64 : o.nearLevel == 1 ? 6 : o.nearLevel == 2 ? 12 : 18; const double mean = pair() ? 1e6 : o.nearLevel == 1 ? 3 : o.nearLevel == 2 ? 6 : 11, cell = pair() ? 1e6 : o.nearLevel == 1 ? 18 : o.nearLevel == 2 ? 34 : 60;
        const int turns = o.nearLevel == 3 ? 8 : 1, loose = pair() || o.nearLevel < 2 ? 0 : o.nearLevel == 2 ? 22 : 24; const double shifted = o.nearLevel == 3 ? 14 : 10, corr = o.nearLevel == 3 ? .85 : .9;
        struct Kp { u64 h; float asp; int i; }; std::vector<Kp> keep; p.done = 0; p.total = lead.size();
        for (int i : lead) {
            if (p.cancel) return; ++p.done;
            const ImageInfo& g = *it[i].img; float asp = (float)g.w / g.h; int best = -1, bt = 0; double bm = 1e9;
            if (!g.flat && g.w >= 16 && g.h >= 16) for (int t = 0; t < turns; ++t) {
                unsigned char th[768]; Turn(g.thumb, th, t); u64 h = g.phash; float a = (t & 1) ? 1 / asp : asp;
                if (t) { double gr[1024]; ThumbGray(th, gr); h = PHash(gr); }
                for (auto& k : keep) {
                    int bits = Bits(k.h ^ h); if (bits > (t ? ham : std::max(ham, loose)) || (!pair() && (k.asp > a * 1.03f || k.asp < a * .97f))) continue;
                    const unsigned char* q = it[k.i].img->thumb; Look l = Compare(q, th); double s = l.mean; bool ok = bits <= ham && l.mean <= mean && l.cell <= cell;
                    if (pair() || (loose && !t && l.mean > 2 && l.corr > .5)) { Look m = Aligned(q, th); if (m.mean < s) { s = m.mean; ok = ok || (loose && m.mean <= shifted && m.cell <= 60 && m.corr > corr); } }  // 조금 움직였거나 밝기만 다른 사진
                    if (!ok || s >= bm || ignored(k.i, i)) continue;
                    bm = s; best = k.i; bt = t;
                }
            }
            if (best < 0) { if (!g.flat) keep.push_back({g.phash, asp, i}); continue; }
            const ImageInfo& k = *it[best].img; double sc = std::max(pair() ? 0.0 : 50.0, 100 - bm * 3); wstr n = Pct(sc) + L" 비슷함";
            if (bt) n += L" · 돌리거나 뒤집은 사진";
            else if (px(best) > px(i)) n += L" · 상대가 더 큼 (" + std::to_wstring(k.w) + L"×" + std::to_wstring(k.h) + L")";
            else n += L" · 해상도 같음";
            if (g.metaLen && !k.metaLen) n += L" · 부가 정보는 이 파일에만 있음";
            if (g.shot[0] && k.shot[0]) {  // 찍은 시각이나 카메라가 붙인 번호가 다르면 따로 찍은 사진 (연속 촬영은 1초 안에 여러 장)
                wstr p1 = ShotNo(it[i].name()), p2 = ShotNo(it[best].name());
                if (strcmp(g.shot, k.shot) || (!p1.empty() && !p2.empty() && p1 != p2)) { n = L"따로 찍은 사진 · " + Pct(sc) + L" 비슷함"; it[i].otherShot = true; } else n = L"같은 사진을 고친 것 · " + n;
            }
            link(i, best, R_NEAR, sc, n, false); if (it[i].otherShot) keep.push_back({g.phash, asp, i});  // 따로 찍은 사진은 그 자체로 기준이 됨(고친 사본을 찾기 위해)
        }
    }

    // --- 6. 압축
    void archives() {
        p.stage = 5; std::vector<int> v = reps(C_ARC); p.done = 0; p.total = v.size();
        std::vector<std::vector<ArcEntry>> raw(it.size());
        Parallel(v.size(), std::min(4, Cores()), p, [&](size_t k) {
            Item& x = it[v[k]]; ++p.done; if (!InList(ExtOf(x.path), L" zip cbz rar cbr 7z cb7 ")) return;
            File f(x.path, false); if (!f.ok()) return;
            ArcReader rd; rd.size = x.size; rd.read = [&](u64 off, void* b, size_t n) { return f.at(off, b, n); };
            std::vector<ArcEntry> es; try { if (!ArcList(rd, es)) return; } catch (const std::bad_alloc&) { return; }
            auto a = std::make_unique<ArcInfo>();
            for (auto& e : es) {
                if (e.dir || e.name.compare(0, 9, "__MACOSX/") == 0 || (e.name.size() >= 9 && e.name.compare(e.name.size() - 9, 9, ".DS_Store") == 0)) continue; a->files++; a->total += e.size;
                int len = MultiByteToWideChar(e.utf8 ? CP_UTF8 : 949, 0, e.name.data(), (int)e.name.size(), nullptr, 0); wstr nm(len, 0);
                if (len) MultiByteToWideChar(e.utf8 ? CP_UTF8 : 949, 0, e.name.data(), (int)e.name.size(), &nm[0], len);
                for (auto& c : nm) if (c == L'/') c = L'\\';
                nm = Nfc(nm); a->names.push_back(nm); wstr low = Lower(nm); size_t s = low.find_last_of(L'\\'); if (s != wstr::npos) low = low.substr(s + 1);
                a->sig.push_back({Mix(e.size * 0x9E3779B97F4A7C15ull ^ ((u64)e.crc << 7) ^ e.crc), HashW(low)});
            }
            if (!a->files) return;
            x.arc = std::move(a); raw[v[k]] = std::move(es);
        });
        if (p.cancel) return;
        std::vector<int> w; for (int i : v) if (it[i].arc && it[i].arc->total) w.push_back(i);
        std::sort(w.begin(), w.end(), [&](int a, int b) { return it[a].arc->total != it[b].arc->total ? it[a].arc->total > it[b].arc->total : it[a].arc->files != it[b].arc->files ? it[a].arc->files > it[b].arc->files : better(a, b); });
        std::unordered_map<u64, std::vector<int>> idx; const double thr = pair() ? 0 : o.nearLevel == 0 ? 101 : o.nearLevel == 1 ? 95 : o.nearLevel == 2 ? 85 : 65;
        for (int i : w) {
            if (p.cancel) return; ArcInfo& a = *it[i].arc; std::unordered_map<int, u32> hit;
            std::vector<ArcEntry> fe; for (auto& e : raw[i]) if (!e.dir) fe.push_back(e);
            for (size_t k = 0; k < a.sig.size(); ++k) { if (!fe[k].size) continue; auto f = idx.find(a.sig[k].first); if (f != idx.end() && f->second.size() < 300) for (int b : f->second) ++hit[b]; }
            int best = -1; double bs = 0; size_t bmiss = 0; bool bname = false; std::vector<wstr> bonly;
            for (auto& h : hit) {
                if ((!pair() && h.second * 2 < a.files) || ignored(h.first, i)) continue;
                ArcInfo& b = *it[h.first].arc; std::unordered_multiset<u64> have; std::unordered_multiset<u64> nm;
                for (auto& s : b.sig) { have.insert(s.first); nm.insert(Mix(s.first) ^ s.second); }
                u64 ok = 0; size_t miss = 0; bool names = true; std::vector<wstr> only;
                for (size_t k = 0; k < a.sig.size(); ++k) {
                    auto f = have.find(a.sig[k].first);
                    if (f == have.end()) { ++miss; if (only.size() < 12) only.push_back(a.names[k] + L" (" + SizeText(fe[k].size) + L")"); continue; }
                    have.erase(f); ok += fe[k].size; auto g = nm.find(Mix(a.sig[k].first) ^ a.sig[k].second); if (g == nm.end()) names = false; else nm.erase(g);
                }
                double s = 100.0 * ok / a.total; if (!miss) s = 100; else if (s >= 100) s = 99.9;
                if (s > bs || (s == bs && names && !bname)) { bs = s; best = h.first; bmiss = miss; bname = names; bonly = only; }
            }
            bool eq = best >= 0 && !bmiss && it[best].arc->files == a.files;
            if (best >= 0 && !bmiss) link(i, best, eq ? R_SAME : R_INSIDE, 100, wstr(eq ? L"속 파일이 모두 같음" : L"속 파일이 상대 압축에 모두 있음") + (bname ? L"" : L" · 파일 이름은 다름"), bname);
            else if (best >= 0 && bs >= thr) { link(i, best, R_NEAR, bs, L"속 파일의 " + Pct(bs) + L" 같음 · 이 압축에만 " + NumText(bmiss) + L"개", false); it[i].only = bonly; }
            if (it[i].base < 0) for (size_t k = 0; k < a.sig.size(); ++k) if (fe[k].size) { auto& l = idx[a.sig[k].first]; if (l.empty() || l.back() != i) l.push_back(i); }
        }
        // 압축을 풀어 둔 폴더가 남아 있는가: 가장 큰 속 파일을 찾아 그 자리에서 모두 대조
        std::unordered_multimap<u64, int> bySize; for (size_t i = 0; i < it.size(); ++i) if (it[i].cat != C_ARC || true) bySize.insert({it[i].size, (int)i});
        for (int i : w) {
            if (p.cancel) return; if (it[i].base >= 0) continue; ArcInfo& a = *it[i].arc;
            std::vector<ArcEntry> fe; for (auto& e : raw[i]) if (!e.dir) fe.push_back(e);
            size_t big = 0; for (size_t k = 1; k < fe.size(); ++k) if (fe[k].size > fe[big].size) big = k;
            wstr nm = Lower(a.names[big]); if (nm.find(L"..") != wstr::npos) continue;
            auto rg = bySize.equal_range(fe[big].size); int tries = 0;
            for (auto q = rg.first; q != rg.second && tries < 8; ++q) {
                wstr full = Lower(it[q->second].path);
                for (int strip = 0; strip < 2; ++strip) {  // 맨 위 폴더 하나는 풀 때 이름이 바뀔 수 있음
                    size_t cut = 0; if (strip) { cut = nm.find(L'\\'); if (cut == wstr::npos) break; ++cut; }
                    wstr tail = L"\\" + nm.substr(cut); if (full.size() <= tail.size() || full.compare(full.size() - tail.size(), tail.size(), tail) != 0) continue;
                    ++tries; wstr base = it[q->second].path.substr(0, full.size() - tail.size()); std::vector<std::pair<wstr, u64>> refs; bool ok = true;
                    for (int pass = 0; pass < 2 && ok; ++pass) for (size_t k = 0; k < fe.size() && ok && !p.cancel; ++k) {
                        wstr n = a.names[k]; if (n.find(L"..") != wstr::npos || n.find(L':') != wstr::npos) { ok = false; break; }
                        if (strip) { size_t c = n.find(L'\\'); if (c == wstr::npos) { ok = false; break; } n = n.substr(c + 1); }
                        wstr fp = base + L"\\" + n; u64 s, m;
                        if (!pass) { ok = Stat(fp, s, m) && s == fe[k].size; if (ok) refs.push_back({fp, s}); }
                        else { bool rd; ok = fe[k].size == 0 || (Crc32(fp, fe[k].size, rd) == fe[k].crc && rd); }
                    }
                    if (!ok || p.cancel || refs.empty()) continue;
                    link(i, -1, R_UNPACKED, 100, L"압축을 푼 파일 " + NumText(refs.size()) + L"개가 모두 있음", false);
                    it[i].refs = refs; it[i].only = {base}; tries = 99; break;
                }
            }
        }
    }

    // --- 7. 소리: 곡 정보만 다른 MP3
    void audio() {
        std::vector<int> v; for (int i : reps(C_MEDIA)) if (InList(ExtOf(it[i].path), L" mp3 flac mp4 m4v m4a mov ")) v.push_back(i);
        std::vector<std::pair<u64, u64>> bd(it.size()); std::unordered_map<u64, std::vector<int>> by;
        for (int i : v) { if (p.cancel) return; u64 a = 0, b = 0; if (MediaBody(it[i], a, b)) { bd[i] = {a, b}; by[b - a].push_back(i); } }
        for (auto& g : by) {
            if (g.second.size() < 2) continue; std::vector<std::pair<std::string, int>> h;
            for (int i : g.second) { unsigned char s[32]; if (p.cancel) return; if (FileHash(it[i].path, bd[i].first, bd[i].second, s, p)) h.push_back({std::string((char*)s, 32), i}); }
            std::sort(h.begin(), h.end(), [&](auto& a, auto& b) { return a.first != b.first ? a.first < b.first : it[a.second].size != it[b.second].size ? it[a.second].size > it[b.second].size : better(a.second, b.second); });
            for (size_t a = 0; a < h.size();) { size_t b = a + 1; for (; b < h.size() && h[b].first == h[a].first; ++b) if (!ignored(h[a].second, h[b].second)) link(h[b].second, h[a].second, R_SAME, 100, InList(ExtOf(it[h[a].second].path), L" mp4 m4v mov ") ? L"영상·소리는 같고 제목 같은 정보만 다름" : L"곡 정보(제목·앨범 그림)만 다름", false); a = b; }
        }
    }

    // --- 8. 이름·회차만 겹치는 것
    void names() {
        std::unordered_map<wstr, std::vector<int>> by; std::vector<NameInfo> ni(it.size()); struct Two { int i; Cat c; wstr a, b; }; std::vector<Two> two; std::unordered_set<wstr> whole;
        std::vector<char> used(it.size(), 0); for (auto& x : it) if (x.base >= 0) used[x.base] = 1; auto slot = [&](Cat c, int i) { return std::to_wstring(c) + L"|" + std::to_wstring(it[i].text ? it[i].text->script : 0) + L"|" + ExtOf(it[i].path) + L"|"; };
        for (Cat c : {C_TEXT, C_ARC}) for (int i : reps(c)) {
            { wstr nm = StemOf(it[i].name()), z; NameRule(o.dropName, nm, true, z); ni[i] = ParseName(z + L".x"); } if (ni[i].key.size() < 2 || it[i].rel == R_UNPACKED) continue;
            { wstr nm = StemOf(it[i].name()), z, a, b; NameRule(o.dropName, nm, true, z); if (NovelPair(z, a, b)) { two.push_back({i, c, ParseName(a + L".x").key, b.empty() ? wstr() : ParseName(b + L".x").key}); continue; } } whole.insert(ni[i].key); by[slot(c, i) + ni[i].key].push_back(i);
        }
        for (auto& t : two) {  // 작가-작품-1-44-완결-무협: 다른 파일의 작품 이름과 같은 조각을 작품으로 봄. 근거가 없으면 두 조각을 함께 씀
            wstr k = ni[t.i].key; if (whole.count(k)) {} else if (t.b.empty()) k = t.a; else if (whole.count(t.a + t.b)) k = t.a + t.b; else if (whole.count(t.a) != whole.count(t.b)) k = whole.count(t.a) ? t.a : t.b; else k = std::min(t.a, t.b) + L"|" + std::max(t.a, t.b); if (k.size() >= 2) by[slot(t.c, t.i) + k].push_back(t.i);
        }
        for (auto& b : by) {
            auto& g = b.second; if (g.size() < 2 || g.size() > 200) continue;
            auto range = [&](int i, int& a, int& z) { a = ni[i].from; z = ni[i].to; if (!z && it[i].text && it[i].text->chLast) { a = it[i].text->chFirst; z = it[i].text->chLast; } };
            std::sort(g.begin(), g.end(), [&](int x, int y) { if ((it[x].base < 0) != (it[y].base < 0)) return it[x].base < 0; int a, z, c, d; range(x, a, z); range(y, c, d); return z - a != d - c ? z - a > d - c : it[x].size != it[y].size ? it[x].size > it[y].size : better(x, y); });
            int k = g[0]; if (it[k].base >= 0) continue;
            for (size_t n = 1; n < g.size(); ++n) {
                int i = g[n]; if (it[i].base >= 0 || used[i] || ignored(k, i)) continue;
                int a, z, c, d; range(k, a, z); range(i, c, d); bool ok; wstr note = L"이름은 같고 내용은 다름";
                if (z && d) { int ov = std::min(z, d) - std::max(a, c) + 1; ok = ov * 10 >= (d - c + 1) * 8; if (ok) note = L"제목·회차 겹침(" + std::to_wstring(c) + L"~" + std::to_wstring(d) + L") · 본문은 다름"; }
                else ok = !z && !d;
                if (ok) { link(i, k, R_NAME, z && d && a <= c && d <= z && z - a > d - c ? 100 : 0, note, false);  // 100 = 이름의 회차가 상대에 모두 들어감
                    used[k] = 1; }
            }
        }
    }

    void build() {
        p.stage = 6;
        // 같은 파일 묶음을 대표 밑에 붙임
        for (auto& c : cls) { if (it[c[0]].group >= 0) continue; for (size_t k = 1; k < c.size(); ++k) { Item& x = it[c[k]]; link(c[k], c[0], R_EXACT, 100, L"완전히 같음", !ProgramPart(x)); if (ExtOf(x.path) != ExtOf(it[c[0]].path)) x.note = L"완전히 같음 · 확장자만 다름"; if (ProgramPart(x)) x.note = L"완전히 같음 · 프로그램 부품일 수 있음"; } }
        if (pair() && it.size() == 2) {  // 두 파일 견주기
            for (auto& x : it) if (x.rel == R_NEAR && x.score < 50) x.rel = R_DIFF;
            if (it[0].base < 0 && it[1].base < 0) { int s = it[0].size < it[1].size ? 0 : 1; bool one = clsOf[0] == -2 || clsOf[1] == -2; link(s, 1 - s, R_DIFF, 0, one ? L"이름만 둘인 한 파일" : L"같은 내용을 찾지 못함", false); }
        }
        std::vector<int> root(it.size()); std::unordered_map<int, std::vector<int>> g;
        for (size_t i = 0; i < it.size(); ++i) { int k = (int)i, n = 0; while (it[k].base >= 0 && n++ < 1000) k = it[k].base; root[i] = k; }
        for (size_t i = 0; i < it.size(); ++i) if (it[i].group < 0 && (it[i].base >= 0 || it[i].rel == R_UNPACKED)) g[root[i]].push_back((int)i);
        for (auto& q : g) {
            Group G; G.items.push_back(q.first); q.second.erase(std::remove(q.second.begin(), q.second.end(), q.first), q.second.end());
            auto sc = [&](int i) { return it[i].otherShot ? LookScore(it[q.first], it[i]) : it[i].score; };  // 따로 찍은 사진은 모두 남길 사진과 견준 차례로
            std::unordered_map<int, double> sv; for (int i : q.second) sv[i] = sc(i);
            std::sort(q.second.begin(), q.second.end(), [&](int a, int b) { return it[a].rel != it[b].rel ? it[a].rel < it[b].rel : sv[a] != sv[b] ? sv[a] > sv[b] : it[a].path < it[b].path; });
            std::unordered_map<int, std::vector<int>> kid; for (int i : q.second) kid[it[i].otherShot ? q.first : it[i].base].push_back(i);   // 짝을 비교한 파일 바로 아래에 놓음
            std::vector<int> st(kid[q.first].rbegin(), kid[q.first].rend()); while (!st.empty()) { int i = st.back(); st.pop_back(); G.items.push_back(i); auto k = kid.find(i); if (k != kid.end()) st.insert(st.end(), k->second.rbegin(), k->second.rend()); }
            G.cat = it[q.first].cat; int gi = (int)r.groups.size(); for (int i : G.items) it[i].group = gi;
            r.groups.push_back(G);
        }
        for (auto& G : r.groups) for (int i : G.items) {
            Item& x = it[i]; if (x.can && inProgram(x)) { x.can = false; x.note += L" · 프로그램 폴더 안"; } x.sel = x.can && !pair(); if (x.rel == R_KEEP) { x.sel = false; if (x.note.empty()) x.note = L"남길 파일"; }
            if (x.rel == R_EXACT && x.base >= 0) { Item& b = it[x.base]; if (b.rel != R_KEEP && Lower(b.name()) != Lower(x.name())) x.note += L" (" + b.name() + L")"; }
        }
        cache.save();
    }
};
}
static std::vector<u64> Marks(const std::vector<Item>& v) { std::vector<u64> m; m.reserve(v.size()); for (auto& x : v) m.push_back(HashW(Lower(x.path), Mix(x.size) ^ x.mtime)); std::sort(m.begin(), m.end()); return m; }
bool Scan(const Options& o, Result& r, Progress& p) {
    Finder f(o, r, p); f.cache.load(o.dataDir);
    auto finish = [&] { f.build(); FILETIME ft; GetSystemTimeAsFileTime(&ft); r.when = (u64)ft.dwHighDateTime << 32 | ft.dwLowDateTime; };
    auto stop = [&] { int s = p.stage; f.cache.save(); r.partial = true; finish(); p.stage = s; return false; };  // 이미 확인을 마친 짝만 묶음
    f.walk(); if (p.cancel) return false; r.seen = Marks(r.items);
    f.exact(); if (p.cancel) { f.cache.save(); return false; }
    if (o.files.empty()) f.folders();
    if (o.cats[C_TEXT]) f.texts(); if (p.cancel) return stop();
    if (o.cats[C_IMG]) f.images(); if (p.cancel) return stop();
    if (o.cats[C_ARC]) f.archives(); if (p.cancel) return stop();
    if (o.cats[C_MEDIA]) f.audio(); if (p.cancel) return stop();
    if (o.byName) f.names();
    finish(); return true;
}
static int RootOf(const Result& r, int i) { for (int n = 0; r.items[i].base >= 0 && n < 1000; ++n) i = r.items[i].base; return i; }
std::vector<int> Peers(const Result& r, int t) {
    std::vector<int> v; if (r.items[t].group < 0) return v; int k = RootOf(r, t);
    for (int i : r.groups[r.items[t].group].items) if (i != t && RootOf(r, i) == k) v.push_back(i);
    return v;
}
void Prune(Result& r, const std::vector<char>& gone, const std::vector<int>& stale) {
    for (int i : stale) { Group& g = r.groups[r.items[i].group]; g.items.clear(); g.dirs.clear(); }
    for (auto& g : r.groups) {
        size_t n = g.items.size(); if (!n) continue; bool hit = false; for (int i : g.items) hit |= gone[i]; if (!hit) continue;
        if (!g.dirs.empty()) {  // 폴더째 묶음: 통째로 없어진 폴더만 뺌. 일부만 없어졌으면 더는 같은 폴더가 아님
            size_t per = n / g.dirs.size(); std::vector<int> v; std::vector<wstr> ds; bool part = false, first = false;
            for (size_t d = 0; d < g.dirs.size(); ++d) { size_t c = 0; for (size_t z = 0; z < per; ++z) c += gone[g.items[d * per + z]]; if (c == per) { first |= d == 0; continue; } part |= c > 0; ds.push_back(g.dirs[d]); v.insert(v.end(), g.items.begin() + d * per, g.items.begin() + (d + 1) * per); }
            if (part || first || ds.size() < 2) { v.clear(); ds.clear(); } g.items = v; g.dirs = ds; continue;
        }
        bool top = gone[g.items[0]]; std::vector<int> v; std::vector<char> drop(1, 0); std::unordered_set<int> out;
        if (!top) for (int i : g.items) {
            if (gone[i]) continue; Item& x = r.items[i]; bool ok = true;
            for (int c = 0; x.base >= 0 && gone[x.base] && c < 1000; ++c) {  // 사이의 파일이 없어졌으면 그 위와 이음. 관계를 알 수 있을 때만
                const Item& b = r.items[x.base];
                if (x.rel <= R_SAME) { x.rel = b.rel; x.note = b.note; x.score = b.score; x.can = b.can && !x.prot; x.sel = x.sel && x.can; x.only = b.only; x.otherShot = b.otherShot; } else if (b.rel > R_SAME) { ok = false; break; }
                x.base = b.base;
            }
            if (ok && x.base >= 0 && out.count(x.base)) ok = false; if (ok) v.push_back(i); else out.insert(i);
        }
        if (v.size() < 2 && !(v.size() == 1 && r.items[v[0]].rel == R_UNPACKED)) v.clear(); g.items = v;
    }
}
// ---------------------------------------------------------------- 지난 결과 (다시 켰을 때 바로 보기)
static const char kLastMagic[8] = {'Y', 'D', 'L', 'A', 'S', 'T', '0', '3'};
namespace {
struct Wr { std::string b; void u(u64 v) { b.append((char*)&v, 8); } void s(const wstr& w) { u(w.size()); b.append((const char*)w.data(), w.size() * 2); } void raw(const void* p, size_t n) { b.append((const char*)p, n); } };
struct Rd { const std::string& b; size_t p = 0; bool ok = true; u64 u() { u64 v = 0; if (b.size() - p < 8) { ok = false; return 0; } memcpy(&v, b.data() + p, 8); p += 8; return v; } wstr s() { u64 n = u(); if (!ok || n > (b.size() - p) / 2) { ok = false; return wstr(); } wstr w((size_t)n, 0); if (n) memcpy(&w[0], b.data() + p, (size_t)n * 2); p += (size_t)n * 2; return w; } void raw(void* d, size_t n) { if (b.size() - p < n) { ok = false; return; } memcpy(d, b.data() + p, n); p += n; } u64 cnt() { u64 n = u(); if (n > b.size()) { ok = false; return 0; } return n; } };
}
bool SaveResult(const Result& r, const std::vector<Root>& roots, const wstr& file) {
    std::vector<int> map(r.items.size(), -1); std::vector<int> v; u64 ng = 0; for (auto& g : r.groups) if (!g.items.empty()) { ++ng; for (int i : g.items) if (map[i] < 0) { map[i] = (int)v.size(); v.push_back(i); } }
    if (v.size() > 300000) { DeleteFileW(LongPath(file).c_str()); return false; }
    Wr w; w.raw(kLastMagic, 8); FILETIME ft; GetSystemTimeAsFileTime(&ft); w.u(r.when ? r.when : (u64)ft.dwHighDateTime << 32 | ft.dwLowDateTime); w.u(ng); w.u(roots.size()); for (auto& q : roots) { w.u(q.kind); w.s(q.path); }
    w.u(r.files); w.u(r.bytes); w.u(v.size());
    std::vector<char> shots(r.groups.size() + 1, 0); for (int i : v) if (r.items[i].otherShot && r.items[i].group >= 0) shots[r.items[i].group] = 1;  // 연속 촬영 묶음은 닮은 정도를 다시 보여 주도록 작은 그림도 남김
    for (int i : v) {
        const Item& x = r.items[i]; w.s(x.path); w.u(x.size); w.u(x.mtime); w.u((u64)x.root); w.u(x.prot | x.hashed << 1 | x.can << 2 | x.sel << 3 | x.otherShot << 4 | (x.text ? 32 : 0) | (x.img ? 64 : 0) | (x.arc ? 128 : 0)); w.u(x.cat); w.u(x.rel); w.u((u64)(x.base < 0 ? 0 : map[x.base] + 1)); w.raw(x.sha, 32); w.raw(&x.score, 8); w.s(x.note);
        w.u(x.only.size()); for (auto& s : x.only) w.s(s); w.u(x.refs.size()); for (auto& s : x.refs) { w.s(s.first); w.u(s.second); }
        if (x.text) { auto& t = *x.text; w.u(t.chars); w.u(t.plain); w.u(t.script); w.u(t.chFirst); w.u(t.chLast); w.u(t.chCount); w.u(t.missing.size()); for (int m : t.missing) w.u(m); w.s(t.enc); w.s(t.head); }
        if (x.img) { auto& g = *x.img; w.u(g.w); w.u(g.h); w.u(g.metaKnown); w.u(g.metaLen); w.raw(g.shot, 24); bool sh = shots[x.group < 0 ? 0 : x.group]; w.u(sh); if (sh) w.raw(g.thumb, 768); }
        if (x.arc) { auto& a = *x.arc; w.u(a.files); w.u(a.total); size_t n = std::min<size_t>(a.names.size(), 60); w.u(n); for (size_t k = 0; k < n; ++k) w.s(a.names[k]); }
    }
    w.u(ng); for (auto& g : r.groups) if (!g.items.empty()) { w.u(g.cat); w.u(g.items.size()); for (int i : g.items) w.u(map[i]); w.u(g.dirs.size()); for (auto& d : g.dirs) w.s(d); }
    w.u(r.seen.size()); w.raw(r.seen.data(), r.seen.size() * 8); w.u(0x454E44);
    wstr tmp = file + L".tmp"; HANDLE h = CreateFileW(LongPath(tmp).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return false; bool ok = w.b.size() < (1u << 30); DWORD n; ok = ok && WriteFile(h, w.b.data(), (DWORD)w.b.size(), &n, nullptr) && n == w.b.size(); CloseHandle(h);
    if (ok) ok = MoveFileExW(LongPath(tmp).c_str(), LongPath(file).c_str(), MOVEFILE_REPLACE_EXISTING); if (!ok) DeleteFileW(LongPath(tmp).c_str()); return ok;
}
static bool ReadHead(Rd& d, LastInfo& li) { char m[8] = {}; d.raw(m, 8); if (!d.ok || memcmp(m, kLastMagic, 8)) return false; li.when = d.u(); li.groups = (u32)d.u(); u64 n = d.cnt(); for (u64 i = 0; i < n && d.ok; ++i) { Root q; q.kind = (int)d.u(); q.path = d.s(); if (q.kind < 0 || q.kind > 3) return false; li.roots.push_back(q); } return li.ok = d.ok; }
LastInfo PeekResult(const wstr& file) { LastInfo li; u64 s, m; std::string b; if (Stat(file, s, m) && s < (1u << 30)) { File f(file); b.resize((size_t)std::min<u64>(s, 1 << 20)); if (f.ok() && !b.empty() && f.read(&b[0], b.size()) == b.size()) { Rd d{b}; if (!ReadHead(d, li)) li = LastInfo(); } } return li; }
bool LoadResult(const wstr& file, const Options& now, Result& r, Progress& p) {
    u64 s, m; std::string b; if (!Stat(file, s, m) || s >= (1u << 30) || !LoadAll(file, s, b)) return false; Rd d{b}; LastInfo li; if (!ReadHead(d, li)) return false;
    r.when = li.when; r.files = d.u(); r.bytes = d.u(); u64 n = d.cnt(); r.items.resize((size_t)n);
    for (u64 i = 0; i < n && d.ok; ++i) {
        Item& x = r.items[(size_t)i]; x.path = d.s(); x.size = d.u(); x.mtime = d.u(); x.root = (int)d.u(); u64 f = d.u(); x.prot = f & 1; x.hashed = f & 2; x.fromCache = true; x.can = f & 4; x.sel = f & 8; x.otherShot = f & 16; u64 c = d.u(), e = d.u(), bs = d.u(); if (c >= C_N || e > R_DIFF || bs > n || (size_t)x.root >= std::max<size_t>(1, li.roots.size())) return false; x.cat = (Cat)c; x.rel = (Rel)e; x.base = (int)bs - 1; d.raw(x.sha, 32); d.raw(&x.score, 8); x.note = d.s();
        for (u64 k = d.cnt(); k-- && d.ok;) x.only.push_back(d.s()); for (u64 k = d.cnt(); k-- && d.ok;) { wstr z = d.s(); u64 q = d.u(); x.refs.push_back({z, q}); }
        if (f & 32) { x.text = std::make_unique<TextInfo>(); auto& t = *x.text; t.chars = d.u(); t.plain = d.u(); t.script = (int)d.u(); t.chFirst = (int)d.u(); t.chLast = (int)d.u(); t.chCount = (int)d.u(); for (u64 k = d.cnt(); k-- && d.ok;) t.missing.push_back((int)d.u()); t.enc = d.s(); t.head = d.s(); }
        if (f & 64) { x.img = std::make_unique<ImageInfo>(); auto& g = *x.img; g.w = (int)d.u(); g.h = (int)d.u(); g.metaKnown = d.u(); g.metaLen = d.u(); d.raw(g.shot, 24); g.shot[23] = 0; memset(g.thumb, 0, sizeof g.thumb); if (d.u()) d.raw(g.thumb, 768); }
        if (f & 128) { x.arc = std::make_unique<ArcInfo>(); auto& a = *x.arc; a.files = (size_t)d.u(); a.total = d.u(); for (u64 k = d.cnt(); k-- && d.ok;) a.names.push_back(d.s()); }
    }
    u64 g = d.cnt(); for (u64 i = 0; i < g && d.ok; ++i) { Group G; u64 c = d.u(); if (c >= C_N) return false; G.cat = (Cat)c; for (u64 k = d.cnt(); k-- && d.ok;) { u64 z = d.u(); if (z >= n) return false; G.items.push_back((int)z); r.items[(size_t)z].group = (int)i; } for (u64 k = d.cnt(); k-- && d.ok;) G.dirs.push_back(d.s()); if (!G.dirs.empty() && G.items.size() % G.dirs.size()) return false; r.groups.push_back(G); }
    u64 ns = d.cnt(); if (!d.ok || ns > b.size() / 8) return false; r.seen.resize((size_t)ns); if (ns) d.raw(&r.seen[0], (size_t)ns * 8); if (d.u() != 0x454E44 || !d.ok) return false;
    p.stage = 8; p.done = 0; p.total = n; std::vector<char> gone((size_t)n, 0); Parallel((size_t)n, Cores(), p, [&](size_t i) { gone[i] = !Unchanged(r.items[i]); ++p.done; }); if (p.cancel) return false; Prune(r, gone, {});
    Options o = now; o.roots = li.roots; o.files.clear(); if (!li.roots.empty() && li.roots[0].kind == 3) { for (auto& q : li.roots) o.files.push_back(q.path); o.roots.clear(); o.minSize = 1; std::fill(o.cats, o.cats + C_N, true); }  /* 3: 파일끼리 비교한 것 */ Result t; Finder f(o, t, p); f.walk(); if (p.cancel) return false; auto m2 = Marks(t.items);   // 목록만 훑어 그 사이 달라진 것을 셈
    std::vector<u64> df; std::set_difference(m2.begin(), m2.end(), r.seen.begin(), r.seen.end(), std::back_inserter(df)); r.fresh = df.size(); df.clear(); std::set_difference(r.seen.begin(), r.seen.end(), m2.begin(), m2.end(), std::back_inserter(df)); r.lost = df.size(); return true;
}
void MakeKeeper(Result& r, int t) {
    Item& x = r.items[t]; int b = x.base; if (b < 0 || (x.rel != R_EXACT && x.rel != R_SAME)) { x.sel = false; return; }
    Item& y = r.items[b]; Group& g = r.groups[x.group]; if (!g.dirs.empty()) return;
    bool was = x.can || x.rel == R_EXACT; wstr mine = x.note; int nb = y.base; Rel nr = y.rel; wstr note = y.note; double sc = y.score; bool can = y.can;
    for (int i : g.items) if (i != t && r.items[i].base == b) r.items[i].base = t;
    y.base = t; y.rel = x.rel; y.note = x.rel == R_EXACT ? L"완전히 같음" : was ? wstr(L"내용 같음") : mine; y.score = 100; y.can = was && !y.prot; y.sel = !y.prot;
    x.base = nb; x.rel = nr; x.note = note; x.score = sc; x.can = can && !x.prot; x.sel = false; std::swap(x.only, y.only);
    if (g.items[0] == b) { auto k = std::find(g.items.begin(), g.items.end(), t); std::swap(g.items[0], *k); }
}

// ---------------------------------------------------------------- 옮기기 · 되돌리기
static const wchar_t kLog[] = L"옮긴 기록.tsv";
static bool MakeDirs(const wstr& d) {
    DWORD a = GetFileAttributesW(LongPath(d).c_str()); if (a != INVALID_FILE_ATTRIBUTES) return (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
    size_t s = d.find_last_of(L'\\'); if (s == wstr::npos || s < 2) return false;
    return (s == 2 || MakeDirs(d.substr(0, s))) && (CreateDirectoryW(LongPath(d).c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS);
}
// 되돌리기 기록용 UTF-8. 윈도우는 짝이 없는 대리 문자(깨진 글자)도 파일 이름으로 허용하므로, 그것까지 그대로 적고 그대로 읽음
static std::string U8(const wstr& w) {
    std::string s; for (size_t i = 0; i < w.size(); ++i) {
        u32 c = (unsigned short)w[i]; if (c >= 0xD800 && c < 0xDC00 && i + 1 < w.size() && w[i + 1] >= 0xDC00 && w[i + 1] < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (w[i + 1] - 0xDC00); ++i; }
        if (c < 0x80) s += (char)c; else if (c < 0x800) { s += (char)(0xC0 | c >> 6); s += (char)(0x80 | (c & 63)); } else if (c < 0x10000) { s += (char)(0xE0 | c >> 12); s += (char)(0x80 | (c >> 6 & 63)); s += (char)(0x80 | (c & 63)); }
        else { s += (char)(0xF0 | c >> 18); s += (char)(0x80 | (c >> 12 & 63)); s += (char)(0x80 | (c >> 6 & 63)); s += (char)(0x80 | (c & 63)); }
    } return s;
}
static wstr FromU8(const std::string& s) {
    wstr w; for (size_t i = 0; i < s.size();) {
        unsigned char b = s[i]; int n = b < 0x80 ? 0 : b >= 0xC0 && b < 0xE0 ? 1 : b >= 0xE0 && b < 0xF0 ? 2 : b >= 0xF0 && b < 0xF8 ? 3 : -1; if (n < 0 || i + n >= s.size() + 0 + (n == 0)) { w += (wchar_t)0xFFFD; ++i; continue; }
        u32 c = n == 0 ? b : n == 1 ? b & 31 : n == 2 ? b & 15 : b & 7; bool ok = true; for (int k = 1; k <= n; ++k) { unsigned char q = s[i + k]; if ((q & 0xC0) != 0x80) { ok = false; break; } c = c << 6 | (q & 63); } if (!ok) { w += (wchar_t)0xFFFD; ++i; continue; }
        if (c >= 0x10000) { c -= 0x10000; w += (wchar_t)(0xD800 + (c >> 10 & 0x3FF)); w += (wchar_t)(0xDC00 + (c & 0x3FF)); } else w += (wchar_t)c; i += n + 1;
    } return w;
}
static wstr ErrText(DWORD e) {
    if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION) return L"다른 프로그램이 쓰는 중";
    if (e == 1) return L"복사한 내용이 원본과 달라 원본을 그대로 둠 (디스크를 확인하세요)"; if (e == ERROR_FILE_TOO_LARGE || e == ERROR_INVALID_PARAMETER) return L"보관 폴더의 디스크에 담을 수 없는 크기"; if (e == ERROR_WRITE_PROTECT) return L"쓰기 금지된 디스크"; if (e == ERROR_ACCESS_DENIED) return L"권한 없음"; if (e == ERROR_DISK_FULL || e == ERROR_HANDLE_DISK_FULL) return L"디스크 공간 부족";
    if (e == ERROR_ALREADY_EXISTS || e == ERROR_FILE_EXISTS) return L"같은 이름이 이미 있음"; if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return L"파일을 찾을 수 없음";
    return L"오류 " + std::to_wstring(e);
}
static bool Exists(const wstr& p) { return GetFileAttributesW(LongPath(p).c_str()) != INVALID_FILE_ATTRIBUTES; }
static const wchar_t kNotice[] = L"이 폴더는 무엇인가요.txt";
static u32 VolSerial(const wstr& path) { DWORD s = 0; if (path.size() < 3 || path[1] != L':') return 0; return GetVolumeInformationW(path.substr(0, 3).c_str(), nullptr, 0, &s, nullptr, nullptr, nullptr, 0) ? s : 0; }
bool IsUsbDrive(wchar_t d) {
    wstr root = wstr(1, d) + L":\\"; UINT t = GetDriveTypeW(root.c_str()); if (t == DRIVE_REMOVABLE) return true; if (t != DRIVE_FIXED) return false;
    HANDLE h = CreateFileW((L"\\\\.\\" + wstr(1, d) + L":").c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return false;
    STORAGE_PROPERTY_QUERY q = {}; q.PropertyId = StorageDeviceProperty; q.QueryType = PropertyStandardQuery; unsigned char b[1024] = {}; DWORD n = 0;
    bool ok = DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, b, sizeof b, &n, nullptr) && n >= sizeof(STORAGE_DEVICE_DESCRIPTOR); CloseHandle(h);
    return ok && ((STORAGE_DEVICE_DESCRIPTOR*)b)->BusType == BusTypeUsb;
}
struct CopyCtx { Progress* p; u64 at; };
static DWORD CALLBACK OnCopy(LARGE_INTEGER, LARGE_INTEGER t, LARGE_INTEGER, LARGE_INTEGER, DWORD, DWORD, HANDLE, HANDLE, LPVOID c) { CopyCtx* x = (CopyCtx*)c; x->p->done = x->at + (u64)t.QuadPart; return x->p->cancel ? PROGRESS_CANCEL : PROGRESS_CONTINUE; }
// 같은 드라이브면 자리만 바꾸고, 다른 드라이브면 복사 → 원본과 대조 → 원본 지우기. 실패하면 원본은 그대로, 오류 번호를 돌려줌 (1 = 대조가 다름)
static DWORD MoveOne(const wstr& from, const wstr& to, Progress& p, bool quick = false) {  // quick: 이름만 바꿀 때. 하나마다 디스크에 다 적히기를 기다리지 않음 (기록이 먼저 남아 있음)
    wstr a = LongPath(from), b = LongPath(to);
    if (MoveFileExW(a.c_str(), b.c_str(), quick ? 0 : MOVEFILE_WRITE_THROUGH)) return 0;
    DWORD e = GetLastError(); if (e != ERROR_NOT_SAME_DEVICE) return e ? e : ERROR_GEN_FAILURE;
    // 지울 수 없는 파일(사용 중·쓰기 금지 디스크)은 복사하기 전에 알아냄
    DWORD at = GetFileAttributesW(a.c_str()); if (at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_READONLY)) SetFileAttributesW(a.c_str(), at & ~FILE_ATTRIBUTE_READONLY);
    auto back = [&] { if (at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_READONLY)) SetFileAttributesW(a.c_str(), at); };
    HANDLE h = CreateFileW(a.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) { e = GetLastError(); back(); return e; } CloseHandle(h);
    CopyCtx c = {&p, p.done}; BOOL stop = FALSE;
    if (!CopyFileExW(a.c_str(), b.c_str(), OnCopy, &c, &stop, COPY_FILE_FAIL_IF_EXISTS)) { e = GetLastError(); back(); if (e != ERROR_FILE_EXISTS && e != ERROR_ALREADY_EXISTS) DeleteFileW(b.c_str()); p.done = c.at; return e; }
    bool same = SameBytes(from, to, p); p.done = c.at;
    if (!same || !DeleteFileW(a.c_str())) { e = same ? GetLastError() : p.cancel ? ERROR_REQUEST_ABORTED : 1; SetFileAttributesW(b.c_str(), FILE_ATTRIBUTE_NORMAL); DeleteFileW(b.c_str()); back(); return e; }
    if (at != INVALID_FILE_ATTRIBUTES) SetFileAttributesW(b.c_str(), at);
    return 0;
}
static void WriteNotice(const wstr& dir) {
    wstr f = dir + L"\\" + kNotice; if (Exists(f)) return; HANDLE h = CreateFileW(LongPath(f).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return;
    std::string s = "\xEF\xBB\xBF" + U8(L"야문 파일 정리기가 옮겨 둔 중복 파일이 들어 있는 폴더입니다.\r\n\r\n· 잘못 옮긴 파일이 있으면 프로그램의 [되돌리기]를 누르세요. 원래 자리로 돌아갑니다.\r\n· 필요한 파일이 없는지 확인한 뒤에 날짜 폴더를 지우면 됩니다.\r\n· '옮긴 기록.tsv'를 지우면 [되돌리기]를 할 수 없습니다.\r\n· 프로그램 폴더를 지우거나 옮기기 전에, 이 폴더에 필요한 파일이 남아 있는지 확인하세요.\r\n");
    DWORD w; WriteFile(h, s.data(), (DWORD)s.size(), &w, nullptr); CloseHandle(h);
}
// 탐색기에서 앱이 만든 폴더인 줄 알 수 있게 앱 아이콘과 설명을 붙임 (desktop.ini)
static void DressFolder(const wstr& dir) {
    wchar_t exe[MAX_PATH * 2] = {}; GetModuleFileNameW(nullptr, exe, MAX_PATH * 2); wstr f = dir + L"\\desktop.ini", s = L"\xFEFF[.ShellClassInfo]\r\nIconResource=" + wstr(exe) + L",0\r\nInfoTip=야문 파일 정리기가 옮겨 둔 중복 파일입니다. 필요한 파일이 없는지 확인한 뒤 지워도 됩니다.\r\n";
    SetFileAttributesW(LongPath(f).c_str(), FILE_ATTRIBUTE_NORMAL); HANDLE h = CreateFileW(LongPath(f).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM, nullptr); if (h == INVALID_HANDLE_VALUE) return;
    DWORD w; WriteFile(h, s.data(), (DWORD)s.size() * 2, &w, nullptr); CloseHandle(h); SetFileAttributesW(LongPath(dir).c_str(), FILE_ATTRIBUTE_READONLY);  // 폴더의 읽기 전용은 '꾸민 폴더'라는 표시일 뿐, 파일을 막지 않음
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, dir.c_str(), nullptr);
}
static void RemoveEmpty(const wstr& d) { WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(LongPath(d + L"\\*").c_str(), &fd); if (h != INVALID_HANDLE_VALUE) { do { wstr n = fd.cFileName; if (n != L"." && n != L".." && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) RemoveEmpty(d + L"\\" + n); } while (FindNextFileW(h, &fd)); FindClose(h); } RemoveDirectoryW(LongPath(d).c_str()); }
void MoveSelected(Result& r, const RecoverFn& recover, MoveReport& rep, Progress& p) {
    p.stage = 7; p.done = 0; p.total = 0; std::vector<int> v; std::unordered_set<int> going; u64 tot = 0;
    for (auto& g : r.groups) for (int i : g.items) if (r.items[i].sel && !r.items[i].prot) { v.push_back(i); going.insert(i); tot += r.items[i].size; }
    if (v.empty()) return; p.total = tot; u64 seen = 0;
    SYSTEMTIME t; GetLocalTime(&t); wchar_t b[64]; swprintf(b, 64, L"%04d-%02d-%02d %02d시%02d분%02d초", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    struct Ses { wstr dir, root; HANDLE log = INVALID_HANDLE_VALUE; int longN = 0, moved = 0; bool bad = false; }; std::unordered_map<wstr, Ses> ss; std::unordered_map<wchar_t, u32> vol;
    auto open = [&](const wstr& q) -> Ses& {  // 보관 폴더마다 같은 시각 이름의 폴더와 기록을 만듦
        Ses& s = ss[Lower(q)]; if (!s.dir.empty()) return s; s.root = q; s.dir = q + L"\\" + b; for (int n = 2; Exists(s.dir); ++n) s.dir = q + L"\\" + b + L" " + std::to_wstring(n);
        if (MakeDirs(s.dir)) s.log = CreateFileW(LongPath(s.dir + L"\\" + kLog).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, 0, nullptr);
        if (s.log == INVALID_HANDLE_VALUE) { s.bad = true; rep.errors.push_back(L"보관 폴더를 만들 수 없습니다: " + s.dir); } else { DWORD w; WriteFile(s.log, "\xEF\xBB\xBF", 3, &w, nullptr); if (rep.session.empty()) rep.session = s.dir; } return s; };
    DWORD w; std::unordered_set<wstr> dirs;
    for (int i : v) {
        if (p.cancel) break;
        Item& x = r.items[i]; p.done = seen; seen += x.size;
        auto skip = [&](const wstr& why) { ++rep.skipped; rep.errors.push_back(x.path + L" - " + why); };
        // 마지막 확인: 이 파일도, 남는 짝도 검사한 때 그대로인가
        if (!Unchanged(x)) { rep.staleItems.push_back(i); skip(L"검사한 뒤 바뀌었거나 없어져 건너뜀"); continue; }
        int k = x.base, n = 0; while (k >= 0 && going.count(k) && n++ < 1000) k = r.items[k].base;
        if (x.rel == R_UNPACKED) {
            bool ok = true; for (auto& f : x.refs) { u64 s, m; if (!Stat(f.first, s, m) || s != f.second) { ok = false; break; } for (int g : going) if (r.items[g].path == f.first) { ok = false; break; } if (!ok) break; }
            if (!ok) { skip(L"풀어 둔 파일이 바뀌었거나 함께 옮겨져 건너뜀"); continue; }
        } else {
            if (k < 0) for (int g : Peers(r, i)) if (!going.count(g) && Unchanged(r.items[g])) { k = g; break; }  // 기준을 옮기고 다른 파일을 남기기로 한 경우
            if (k < 0 || !Unchanged(r.items[k])) { rep.staleItems.push_back(i); skip(L"남길 파일이 바뀌었거나 없어져 건너뜀"); continue; }
            if (x.rel == R_EXACT && (x.fromCache || r.items[k].fromCache) && x.hashed && r.items[k].hashed && !memcmp(x.sha, r.items[k].sha, 32) && !SameBytes(x.path, r.items[k].path, p)) { skip(L"다시 확인하니 내용이 달라 건너뜀"); continue; }
        }
        Ses& S = open(recover(x.path)); if (S.bad) { ++rep.failed; going.erase(i); continue; } const wstr& ses = S.dir;
        wstr rel = x.path; if (rel.compare(0, 2, L"\\\\") == 0) rel = L"네트워크\\" + rel.substr(2); else if (rel.size() > 2 && rel[1] == L':') rel = wstr(1, rel[0]) + L" 드라이브" + rel.substr(2);
        { wstr q; size_t a = 0; while (a <= rel.size()) { size_t e = rel.find(L'\\', a); if (e == wstr::npos) e = rel.size(); q += (a ? L"\\" : L"") + SafePart(rel.substr(a, e - a)); a = e + 1; } rel = q; }
        wstr nm = x.name(); if (nm.size() > 100) nm = nm.substr(nm.size() - 100); wstr to = ses + L"\\" + rel; if (to.size() > 245) to = ses + L"\\긴 경로\\" + std::to_wstring(++S.longN) + L"_" + SafePart(nm);
        if (Exists(to)) { wstr h = to, e; size_t d = to.find_last_of(L'.'), s = to.find_last_of(L'\\'); if (d != wstr::npos && d > s + 1) { h = to.substr(0, d); e = to.substr(d); } for (int k = 2; Exists(to); ++k) to = h + L" (" + std::to_wstring(k) + L")" + e; }  // 고친 이름이 겹칠 때
        size_t s = to.find_last_of(L'\\'); if (!MakeDirs(to.substr(0, s))) { ++rep.failed; rep.errors.push_back(x.path + L" - 폴더를 만들 수 없음"); continue; }
        std::string line = U8(x.path) + "\t" + U8(to) + "\t" + std::to_string(x.size) + "\t" + std::to_string(vol.count(x.path[0]) ? vol[x.path[0]] : (vol[x.path[0]] = VolSerial(x.path))) + "\r\n";  // 옮기기 전에 먼저 적음. 끝은 원래 디스크 번호(USB의 드라이브 글자가 바뀌어도 찾음)
        if (!WriteFile(S.log, line.data(), (DWORD)line.size(), &w, nullptr) || w != line.size()) { ++rep.failed; rep.errors.push_back(L"기록을 쓸 수 없어 멈췄습니다."); break; }
        FlushFileBuffers(S.log);
        if (DWORD e = MoveOne(x.path, to, p)) { if (p.cancel) break; ++rep.failed; rep.errors.push_back(x.path + L" - " + ErrText(e)); going.erase(i); continue; }
        ++S.moved; ++rep.moved; rep.bytes += x.size; rep.movedItems.push_back(i); dirs.insert(x.dir());
    }
    for (auto& k : ss) { Ses& s = k.second; if (s.log != INVALID_HANDLE_VALUE) CloseHandle(s.log); if (s.moved) { WriteNotice(s.root); DressFolder(s.root); } else { DeleteFileW(LongPath(s.dir + L"\\" + kLog).c_str()); RemoveEmpty(s.dir); RemoveDirectoryW(LongPath(s.root).c_str()); } }
    // 폴더째 옮겨 텅 빈 폴더만 지움 (RemoveDirectory는 비어 있을 때만 지워짐)
    for (auto& g : r.groups) for (size_t k = 0; k < g.dirs.size(); ++k) {
        std::vector<wstr> ds; for (auto& d : dirs) { wstr c = d; while (Under(Lower(c), Lower(g.dirs[k]))) { ds.push_back(c); size_t s = c.find_last_of(L'\\'); if (s == wstr::npos) break; c = c.substr(0, s); } }
        std::sort(ds.begin(), ds.end(), [](const wstr& a, const wstr& b) { return a.size() > b.size(); });
        for (auto& d : ds) RemoveDirectoryW(LongPath(d).c_str());
    }
}
static std::vector<std::vector<wstr>> ReadLog(const wstr& dir) {
    std::vector<std::vector<wstr>> v; u64 s, m; std::string b; wstr f = dir + L"\\" + kLog;
    if (!Stat(f, s, m) || !LoadAll(f, s, b)) return v;
    size_t i = b.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    while (i < b.size()) { size_t e = b.find("\r\n", i); if (e == std::string::npos) break; std::string l = b.substr(i, e - i); size_t x = l.find('\t'), y = l.find('\t', x + 1); if (x != std::string::npos && y != std::string::npos) v.push_back({FromU8(l.substr(0, x)), FromU8(l.substr(x + 1, y - x - 1)), FromU8(l.substr(y + 1))}); if (!v.empty() && v.back().size() == 3) { size_t z = v.back()[2].find(L'\t'); v.back().push_back(z == wstr::npos ? L"0" : v.back()[2].substr(z + 1)); } i = e + 2; }
    return v;
}
bool RenameItem(Result& r, int i, const wstr& name, wstr& why) {
    Item& x = r.items[i]; if (name.empty() || name.find(L'\\') != wstr::npos || OddPath(name)) { why = L"윈도우에서 쓸 수 없는 이름입니다. \\ / : * ? \" < > | 는 쓸 수 없고, 점이나 공백으로 끝날 수 없습니다."; return false; }
    if (name == x.name()) return true; if (!Unchanged(x)) { why = L"검사한 뒤 파일이 바뀌었거나 없어졌습니다. 다시 검사해 주세요."; return false; }
    if (r.groups[x.group].dirs.size()) { why = L"폴더째 같은 묶음의 파일은 이름을 바꾸면 같은 폴더가 아니게 되어 바꾸지 않습니다."; return false; }
    wstr to = x.dir(); if (to.back() != L'\\') to += L'\\'; to += name; if (Exists(to) && Lower(to) != Lower(x.path)) { why = L"같은 이름의 파일이 이미 있습니다."; return false; }
    if (!MoveFileExW(LongPath(x.path).c_str(), LongPath(to).c_str(), 0)) { why = ErrText(GetLastError()); return false; }
    auto mark = [&](const wstr& p) { return HashW(Lower(p), Mix(x.size) ^ x.mtime); }; auto s = std::lower_bound(r.seen.begin(), r.seen.end(), mark(x.path)); if (s != r.seen.end() && *s == mark(x.path)) { r.seen.erase(s); u64 m = mark(to); r.seen.insert(std::lower_bound(r.seen.begin(), r.seen.end(), m), m); }  // 지난 결과를 열 때 새 파일로 세지 않게
    for (auto& q : r.items) for (auto& f : q.refs) if (Lower(f.first) == Lower(x.path)) f.first = to;
    wstr old = L" (" + x.name() + L")", now = L" (" + name + L")"; for (int k : r.groups[x.group].items) { wstr& n = r.items[k].note; size_t a = n.rfind(old); if (r.items[k].base == i && a != wstr::npos) n.replace(a, old.size(), now); } x.path = to; return true;
}
std::vector<Session> ListSessions(const wstr& quar) {
    std::vector<Session> v; WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(LongPath(quar + L"\\*").c_str(), &fd); if (h == INVALID_HANDLE_VALUE) return v;
    do {
        wstr n = fd.cFileName; if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || n == L"." || n == L"..") continue;
        Session s; s.dir = quar + L"\\" + n; s.label = n.find(L"분") != wstr::npos ? n.substr(0, n.find(L"분") + 1) : n.size() >= 15 ? n.substr(0, 13) + L"시" + n.substr(13, 2) + L"분" : n;
        for (auto& l : ReadLog(s.dir)) { size_t p = l[1].rfind(L"\\" + n + L"\\"); wstr at = p == wstr::npos ? l[1] : s.dir + l[1].substr(p + n.size() + 1); u64 z, m; if (Stat(at, z, m)) { ++s.count; s.bytes += z; } }
        if (s.count) v.push_back(s);
    } while (FindNextFileW(h, &fd));
    FindClose(h); std::sort(v.begin(), v.end(), [](const Session& a, const Session& b) { return a.dir > b.dir; }); return v;
}
static void Tidy(const wstr& dir) {  // 남은 것이 없으면 앱이 만든 안내 파일과 보관 폴더도 치움
    wstr up = dir.substr(0, dir.find_last_of(L'\\')); if (Exists(dir) || !ListSessions(up).empty()) return; DeleteFileW(LongPath(up + L"\\" + kNotice).c_str()); SetFileAttributesW(LongPath(up + L"\\desktop.ini").c_str(), FILE_ATTRIBUTE_NORMAL); DeleteFileW(LongPath(up + L"\\desktop.ini").c_str()); SetFileAttributesW(LongPath(up).c_str(), FILE_ATTRIBUTE_NORMAL); RemoveDirectoryW(LongPath(up).c_str());
}
bool TrashSession(const wstr& dir, HWND w) {
    if (dir.size() < 5 || !Exists(dir + L"\\" + kLog)) return false;  // 앱이 만든 날짜 폴더만
    wstr z = dir; z.push_back(0); SHFILEOPSTRUCTW f = {}; f.hwnd = w; f.wFunc = FO_DELETE; f.pFrom = z.c_str(); f.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING;  // 휴지통에 못 들어가면 윈도우가 따로 물어봄
    if (SHFileOperationW(&f) || f.fAnyOperationsAborted || Exists(dir + L"\\" + kLog)) return false; Tidy(dir); return true;
}
void UndoSession(const wstr& dir, MoveReport& rep, Progress& p) {
    auto v = ReadLog(dir); p.stage = 7; u64 tot = p.total, seen = p.done; for (auto& l : v) tot += _wcstoui64(l[2].c_str(), nullptr, 10); p.total = tot; std::unordered_map<u32, wstr> disk; wstr n = dir.substr(dir.find_last_of(L'\\') + 1); std::unordered_set<wstr> ds;
    for (auto& l : v) {
        if (p.cancel) break; p.done = seen; seen += _wcstoui64(l[2].c_str(), nullptr, 10);
        size_t q = l[1].rfind(L"\\" + n + L"\\"); wstr at = q == wstr::npos ? l[1] : dir + l[1].substr(q + n.size() + 1);  // 격리 폴더를 통째로 옮겼어도 찾음
        u64 z, m; if (!Stat(at, z, m)) { continue; }
        wstr to = l[0]; u32 vs = (u32)_wcstoui64(l[3].c_str(), nullptr, 10);
        if (vs && to.size() > 2 && to[1] == L':') {  // 원래 디스크를 찾음 (USB는 꽂을 때마다 글자가 바뀔 수 있음)
            if (!disk.count(vs)) { wstr& d = disk[vs]; if (VolSerial(to) == vs) d = to.substr(0, 1); else for (wchar_t k = L'A'; k <= L'Z' && d.empty(); ++k) if ((GetLogicalDrives() >> (k - L'A') & 1) && VolSerial(wstr(1, k) + L":\\") == vs) d = wstr(1, k); }
            if (disk[vs].empty()) { ++rep.failed; rep.errors.push_back(l[0] + L" - 원래 디스크가 연결되어 있지 않음. 연결한 뒤 다시 되돌리세요"); continue; }
            to[0] = disk[vs][0];
        }
        size_t s = to.find_last_of(L'\\');
        if (!MakeDirs(to.substr(0, s))) { ++rep.failed; rep.errors.push_back(to + L" - 원래 폴더를 만들 수 없음"); continue; }
        if (Exists(to)) {  // 그 자리에 다른 파일이 생겼으면 덮어쓰지 않고 이름을 바꿔 돌림
            size_t d = to.find_last_of(L'.'); if (d == wstr::npos || d < s) d = to.size(); wstr h = to.substr(0, d), e = to.substr(d);
            for (int k = 1; Exists(to); ++k) to = h + L" (되돌림" + (k > 1 ? L" " + std::to_wstring(k) : L"") + L")" + e;
            rep.errors.push_back(l[0] + L" - 같은 이름이 있어 '" + to.substr(s + 1) + L"'(으)로 되돌림");
        }
        if (DWORD e = MoveOne(at, to, p)) { if (p.cancel) break; ++rep.failed; rep.errors.push_back(l[0] + L" - " + ErrText(e)); continue; }
        ++rep.moved; rep.bytes += z; wstr c = at.substr(0, at.find_last_of(L'\\')); while (c.size() >= dir.size()) { ds.insert(c); c = c.substr(0, c.find_last_of(L'\\')); }
    }
    if (!rep.failed && !p.cancel) DeleteFileW(LongPath(dir + L"\\" + kLog).c_str());
    std::vector<wstr> o(ds.begin(), ds.end()); std::sort(o.begin(), o.end(), [](const wstr& a, const wstr& b) { return a.size() > b.size(); });
    for (auto& d : o) RemoveDirectoryW(LongPath(d).c_str());
    p.done = seen; Tidy(dir);
}

// ---------------------------------------------------------------- 이름 변경: 도구·파일 목록·부가 정보 (이름 계산은 rename.cpp)
const void* NameRegex(const wstr& s, bool cs, wstr* why) { return Rule(s, why, cs); }
wstr SimplifyText(const wstr& s) { wstr o = s; for (auto& c : o) c = Simplify(Compat(c)); return o; }
bool DropCopyMark(wstr& s) { wstr t = s; if (!StripCopy(t) || t.empty()) return false; s = t; return true; }
wstr LowerText(const wstr& s) { return Lower(s); }
wstr SafeName(const wstr& s) { return SafePart(s); }
static u64 Ft(const FILETIME& f) { return ((u64)f.dwHighDateTime << 32) | f.dwLowDateTime; }
static bool FolderIs(const wstr& d, const wchar_t* n) { size_t s = d.find_last_of(L'\\'); return s != wstr::npos && d.compare(s + 1, wstr::npos, n) == 0; }
bool ListNames(const Options& o, bool dirs, std::vector<NameFile>& out, DirNames& all, ListReport& rep, Progress& p) {
    p.stage = 1; p.done = 0; p.total = 0; std::unordered_map<wstr, int> rootAt; std::unordered_set<wstr> read;
    if (!o.files.empty()) {  // 고른 파일만. 이름이 겹치는지 보려고 그 폴더의 이름은 모두 읽음
        for (auto& f : o.files) { if (p.cancel) return false;
            // 직접 고른 파일도 폴더 보호 정책을 우회하지 않음.
            int kind = ROOT_SCAN; size_t depth = 0; wstr low = Lower(f);
            for (const auto& r : o.roots) { wstr root = Lower(r.path); while (root.size() > 3 && root.back() == L'\\') root.pop_back();
                if (!root.empty() && root.size() > depth && Under(low, root)) { depth = root.size(); kind = r.kind; } }
            if (kind == ROOT_PROTECT) { ++rep.prot; continue; } if (kind == ROOT_SKIP) continue;
            size_t s = f.find_last_of(L'\\'); if (s == wstr::npos) continue; NameFile x; x.dir = f.substr(0, s); if (x.dir.size() == 2) x.dir += L'\\'; x.name = f.substr(s + 1); WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(LongPath(f).c_str(), &fd); if (h == INVALID_HANDLE_VALUE || OddPart(x.name)) { WIN32_FILE_ATTRIBUTE_DATA a; if (h != INVALID_HANDLE_VALUE) FindClose(h); if (!GetFileAttributesExW(LongPath(f).c_str(), GetFileExInfoStandard, &a)) { rep.errors.push_back(f); continue; } fd.dwFileAttributes = a.dwFileAttributes; fd.nFileSizeHigh = a.nFileSizeHigh; fd.nFileSizeLow = a.nFileSizeLow; fd.ftLastWriteTime = a.ftLastWriteTime; fd.ftCreationTime = a.ftCreationTime; } else { FindClose(h); x.name = fd.cFileName; }
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue; x.size = ((u64)fd.nFileSizeHigh << 32) | fd.nFileSizeLow; x.mtime = Ft(fd.ftLastWriteTime); x.ctime = Ft(fd.ftCreationTime); x.cat = CatOf(ExtOf(x.name)); out.push_back(x); ++p.done;
            if (read.insert(Lower(x.dir)).second) { auto& q = all[Lower(x.dir)]; h = FindFirstFileExW((LongPath(x.dir + (x.dir.back() == L'\\' ? L"" : L"\\")) + L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH); if (h != INVALID_HANDLE_VALUE) { do q.insert(Lower(fd.cFileName)); while (FindNextFileW(h, &fd)); FindClose(h); } } }
        return !p.cancel;
    }
    for (size_t i = 0; i < o.roots.size(); ++i) { wstr l = Lower(o.roots[i].path); while (l.size() > 3 && l.back() == L'\\') l.pop_back(); if (!rootAt.count(l)) rootAt[l] = (int)i; } wstr quar = Lower(o.quarantine);
    wstr app; { wchar_t b[32768]; DWORD n = GetModuleFileNameW(nullptr, b, 32768); app = Lower(wstr(b, n)); app = app.substr(0, app.find_last_of(L'\\')); } std::vector<wstr> hold{app, Lower(o.dataDir), quar}; for (auto& r : rootAt) hold.push_back(r.first);  // 이 폴더들과 그 윗폴더는 이름이 바뀌면 안 됨
    auto held = [&](const wstr& low) { for (auto& h : hold) if (!h.empty() && Under(h, low)) return true; return false; };
    for (size_t ri = 0; ri < o.roots.size(); ++ri) {
        wstr top = o.roots[ri].path; while (top.size() > 3 && top.back() == L'\\') top.pop_back(); if (o.roots[ri].kind == ROOT_SKIP || rootAt[Lower(top)] != (int)ri) continue; bool prot = o.roots[ri].kind == ROOT_PROTECT; std::vector<wstr> st{top};
        while (!st.empty()) {
            if (p.cancel) return false; wstr d = st.back(); st.pop_back(); WIN32_FIND_DATAW fd; wstr base = d.back() == L'\\' ? d : d + L"\\"; HANDLE h = FindFirstFileExW((LongPath(base) + L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH); if (h == INVALID_HANDLE_VALUE) { if (GetLastError() != ERROR_FILE_NOT_FOUND) rep.errors.push_back(d); continue; }
            auto& names = all[Lower(d)];
            do {
                wstr n = fd.cFileName, full = base + n; if (n == L"." || n == L"..") continue; names.insert(Lower(n)); DWORD at = fd.dwFileAttributes; bool linked = (at & FILE_ATTRIBUTE_REPARSE_POINT) && (fd.dwReserved0 & 0x20000000);
                if (!o.skipName.empty()) { wstr z; if (NameRule(o.skipName, n, false, z)) continue; }
                NameFile x; x.dir = d; x.name = n; x.mtime = Ft(fd.ftLastWriteTime); x.ctime = Ft(fd.ftCreationTime); x.root = (int)ri;
                if (at & FILE_ATTRIBUTE_DIRECTORY) {
                    wstr low = Lower(full), ln = Lower(n); if (rootAt.count(low)) continue; bool no = linked || (!quar.empty() && low == quar) || IsRecoverName(n) || ln == L"$recycle.bin" || ln == L"system volume information" || (o.skipProgram && (SkipDirName(ln) || ThumbDir(ln) || (at & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)))) || !SafeFolderProblem(full).empty(); if (no) continue;
                    if (dirs) { ++p.done; if (prot) ++rep.prot; else if (!held(low)) { x.isDir = true; out.push_back(x); } } if (o.sub) st.push_back(full); continue;
                }
                if (dirs || linked || (at & FILE_ATTRIBUTE_SYSTEM) || (at & FILE_ATTRIBUTE_HIDDEN) || n == L".DS_Store" || n.compare(0, 2, L"._") == 0 || ((Lower(d) == app || Lower(d) == Lower(o.dataDir)) && (Lower(n).compare(0, 18, L"yamoonfilecleaner.") == 0 || Lower(n).compare(0, 18, L"yamoonfilecleaner_") == 0)) || FolderIs(d, L"되돌리기 기록")) continue; ++p.done;
                x.size = ((u64)fd.nFileSizeHigh << 32) | fd.nFileSizeLow; x.cat = CatOf(ExtOf(n)); if (!o.cats[x.cat]) continue; if (prot) { ++rep.prot; continue; } out.push_back(x);
            } while (FindNextFileW(h, &fd)); FindClose(h);
        }
    } return !p.cancel;
}
static wstr TypeOf(const unsigned char* b, size_t n, const wstr& now) {  // 첫머리를 보고 알아낸 확장자. 모르거나 지금 확장자도 맞으면 지금 것
    auto is = [&](size_t at, const char* s, size_t k) { return n >= at + k && !memcmp(b + at, s, k); }; wstr t; const wchar_t* ok = L"";
    if (is(0, "\xFF\xD8\xFF", 3)) t = L"jpg", ok = L" jpg jpeg jpe jfif "; else if (is(0, "\x89PNG", 4)) t = L"png", ok = L" png apng "; else if (is(0, "GIF8", 4)) t = L"gif"; else if (is(0, "RIFF", 4) && is(8, "WEBP", 4)) t = L"webp"; else if (is(0, "RIFF", 4) && is(8, "WAVE", 4)) t = L"wav"; else if (is(0, "RIFF", 4) && is(8, "AVI ", 4)) t = L"avi"; else if (is(0, "%PDF", 4)) t = L"pdf", ok = L" pdf ai "; else if (is(0, "Rar!", 4)) t = L"rar", ok = L" rar cbr "; else if (is(0, "7z\xBC\xAF", 4)) t = L"7z", ok = L" 7z cb7 "; else if (is(0, "ID3", 3)) t = L"mp3"; else if (is(0, "fLaC", 4)) t = L"flac"; else if (is(0, "OggS", 4)) t = L"ogg", ok = L" ogg opus oga ogv "; else if (is(4, "ftypavif", 8)) t = L"avif"; else if (is(4, "ftyphe", 6) || is(4, "ftypmif1", 8)) t = L"heic", ok = L" heic heif avif "; else if (is(4, "ftypqt", 6)) t = L"mov"; else if (is(4, "ftyp", 4)) t = L"mp4", ok = L" mp4 m4a m4v m4b mov 3gp 3g2 cr3 "; else if (is(0, "\x1A\x45\xDF\xA3", 4)) t = L"mkv", ok = L" mkv webm mka "; 
    else if (is(0, "PK\3\4", 4)) t = is(30, "mimetypeapplication/epub", 24) ? L"epub" : L"zip", ok = L" zip cbz docx xlsx pptx hwpx epub apk jar odt ods odp xpi safetensors whl kmz ";
    return t.empty() || Lower(now) == t || InList(Lower(now), ok) ? wstr() : t;
}
static SYSTEMTIME ShotOf(const wstr& path) {  // JPEG·PNG·WEBP 안의 EXIF. 없으면 윈도우가 아는 값(HEIC·영상)
    SYSTEMTIME t = {}; File f(path, false); if (!f.ok()) return t; std::string b(256 << 10, 0); b.resize(f.read(&b[0], b.size())); for (size_t i = 0; (i = b.find(std::string("Exif\0\0", 6), i)) != std::string::npos; i += 6) { char s[24] = {}; ShotTime(b.substr(i, 128 << 10), s); int v[6]; if (s[0] && sscanf(s, "%d:%d:%d %d:%d:%d", v, v + 1, v + 2, v + 3, v + 4, v + 5) == 6 && v[0] > 1900 && v[1] >= 1 && v[1] <= 12 && v[2] >= 1 && v[2] <= 31) { t.wYear = (WORD)v[0]; t.wMonth = (WORD)v[1]; t.wDay = (WORD)v[2]; t.wHour = (WORD)v[3]; t.wMinute = (WORD)v[4]; t.wSecond = (WORD)v[5]; return t; } } return t;
}
void LoadMeta(std::vector<NameFile>& f, int need, Progress& p) {
    static const GUID gPhoto = {0x14B81DA1, 0x0135, 0x4D31, {0x96, 0xD9, 0x6C, 0xBF, 0xC9, 0x67, 0x1A, 0x99}}, gMedia = {0x2E4B640D, 0x5019, 0x46D8, {0x88, 0x81, 0x55, 0x41, 0x4C, 0xC5, 0xCA, 0xA0}}, gMusic = {0x56A3372E, 0xCE9C, 0x11D2, {0x9F, 0x0E, 0x00, 0x60, 0x97, 0xC6, 0x86, 0xF6}}, gSum = {0xF29F85E0, 0x4FF9, 0x1068, {0xAB, 0x91, 0x08, 0x00, 0x2B, 0x27, 0xB3, 0xD9}}, gImg = {0x6444048F, 0x4C8B, 0x11D1, {0x8B, 0x70, 0x08, 0x00, 0x36, 0xB1, 0x1A, 0x03}}, gVid = {0x64440491, 0x4C8B, 0x11D1, {0x8B, 0x70, 0x08, 0x00, 0x36, 0xB1, 0x1A, 0x03}};
    p.stage = 12; p.total = f.size(); p.done = 0; IWICImagingFactory* wic = nullptr; if (need & META_SIZE) CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&wic);
    for (auto& x : f) {
        if (p.cancel) break; ++p.done; if (x.isDir) continue; auto m = std::make_shared<NameMeta>(); wstr path = x.path(); if (need & META_EXT) { unsigned char b[64]; File h(path, false); if (h.ok()) { size_t n = h.read(b, 64), d = x.name.find_last_of(L'.'); m->ext = TypeOf(b, n, d == wstr::npos ? L"" : x.name.substr(d + 1)); } }
        if ((need & META_SHOT) && x.cat == C_IMG) m->shot = ShotOf(path);
        if ((need & META_SIZE) && x.cat == C_IMG && wic) { IWICBitmapDecoder* d = nullptr; IWICBitmapFrameDecode* fr = nullptr; UINT w = 0, h = 0; if (SUCCEEDED(wic->CreateDecoderFromFilename(IoPath(path).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) && SUCCEEDED(d->GetFrame(0, &fr)) && SUCCEEDED(fr->GetSize(&w, &h))) { m->w = (int)w; m->h = (int)h; } if (fr) fr->Release(); if (d) d->Release(); }
        bool ask = ((need & META_SHOT) && !m->shot.wYear && (x.cat == C_IMG || x.cat == C_MEDIA)) || ((need & META_SIZE) && x.cat == C_MEDIA) || ((need & META_MUSIC) && x.cat == C_MEDIA) || ((need & META_CAM) && (x.cat == C_IMG || x.cat == C_MEDIA)); IPropertyStore* s = nullptr;
        if (ask && SUCCEEDED(SHGetPropertyStoreFromParsingName(IoPath(path).c_str(), nullptr, GPS_DEFAULT, IID_IPropertyStore, (void**)&s)) && s) {
            auto str = [&](const GUID& g, DWORD id) { PROPERTYKEY k = {g, id}; PROPVARIANT v; PropVariantInit(&v); wstr r; if (SUCCEEDED(s->GetValue(k, &v))) { if (v.vt == VT_LPWSTR && v.pwszVal) r = v.pwszVal; else if (v.vt == (VT_VECTOR | VT_LPWSTR)) for (ULONG i = 0; i < v.calpwstr.cElems; ++i) r += (i ? L", " : L"") + wstr(v.calpwstr.pElems[i]); } PropVariantClear(&v); return r; };
            auto num = [&](const GUID& g, DWORD id) { PROPERTYKEY k = {g, id}; PROPVARIANT v; PropVariantInit(&v); int r = 0; if (SUCCEEDED(s->GetValue(k, &v)) && v.vt == VT_UI4) r = (int)v.ulVal; PropVariantClear(&v); return r; };
            auto day = [&](const GUID& g, DWORD id) { PROPERTYKEY k = {g, id}; PROPVARIANT v; PropVariantInit(&v); SYSTEMTIME u, r = {}; if (SUCCEEDED(s->GetValue(k, &v)) && v.vt == VT_FILETIME && FileTimeToSystemTime(&v.filetime, &u)) SystemTimeToTzSpecificLocalTime(nullptr, &u, &r); PropVariantClear(&v); return r; };
            if ((need & META_SHOT) && !m->shot.wYear) { m->shot = day(gPhoto, 36867); if (!m->shot.wYear) m->shot = day(gMedia, 100); }
            if ((need & META_SIZE) && !m->w) { m->w = num(gImg, 3); m->h = num(gImg, 4); if (!m->w) { m->w = num(gVid, 3); m->h = num(gVid, 4); } } if (need & META_CAM) { m->camera = str(gPhoto, 272); if (m->camera.empty()) m->camera = str(gPhoto, 271); } if (need & META_MUSIC) { m->artist = str(gMusic, 2); m->title = str(gSum, 2); m->album = str(gMusic, 4); m->track = num(gMusic, 7); } s->Release();
        } x.meta = m;
    } if (wic) wic->Release(); if (!(need & (META_EPI | META_EPIALL)) || p.cancel) return;
    std::vector<int> v; for (size_t i = 0; i < f.size(); ++i) if (!f[i].isDir && f[i].meta && f[i].size <= kTextMax && TextExt(ExtOf(f[i].path())) && ((need & META_EPIALL) || EpiBlank(f[i].name))) v.push_back((int)i);
    p.stage = 13; p.done = 0; p.total = v.size(); Parallel(v.size(), Cores(), p, [&](size_t k) { NameFile& x = f[v[k]]; try { Item it; it.path = x.path(); it.size = x.size; it.mtime = x.mtime; it.cat = C_TEXT; U32 s; wstr enc; if (ReadText(it, s, enc)) { TextInfo t; Chapters(s, t); x.meta->epFrom = t.chFirst; x.meta->epTo = t.chLast; x.meta->epCount = t.chCount; } } catch (const std::exception&) {} ++p.done; });
}

// ---------------------------------------------------------------- 이름 변경·이동·복사 실행과 되돌리기
// 기록 한 줄: 원래 경로, 새 경로, 크기, 날짜, 폴더인가, 두 디스크 번호. 시작하기 전에 할 일을 모두 적어 두고, 끝나면 실제로 한 것만 남김
static const char kOpsHead[] = "\xEF\xBB\xBF#야문 파일 정리기 작업 기록 1\t";
static std::string Esc(const wstr& s) { wstr o; wchar_t b[8]; for (wchar_t c : s) { if (c < 32 || c == L'"') { swprintf(b, 8, L"\"%02x", (unsigned)c); o += b; } else o += c; } return U8(o); }
static wstr UnEsc(const std::string& s) { wstr w = FromU8(s), o; for (size_t i = 0; i < w.size(); ++i) { if (w[i] == L'"' && i + 2 < w.size()) { o += (wchar_t)wcstol(w.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else o += w[i]; } return o; }
static bool WriteOps(const wstr& file, int kind, const std::vector<FileOp>& v, const std::vector<wstr>& made = {}) {
    std::string b = kOpsHead + std::to_string(kind) + "\r\n"; std::unordered_map<wchar_t, u32> vol; auto V = [&](const wstr& p) { auto i = vol.find(p[0]); return i != vol.end() ? i->second : vol[p[0]] = VolSerial(p); };
    for (auto& x : v) b += Esc(x.from) + "\t" + Esc(x.to) + "\t" + std::to_string(x.size) + "\t" + std::to_string(x.mtime) + "\t" + (x.dir ? "1" : "0") + "\t" + std::to_string(V(x.from)) + "\t" + std::to_string(V(x.to)) + "\r\n";
    for (auto& d : made) b += "D\t" + Esc(d) + "\t" + std::to_string(V(d)) + "\r\n";  // 새로 만든 폴더: 되돌린 뒤 비어 있으면 치움
    wstr t = file + L".tmp"; HANDLE h = CreateFileW(LongPath(t).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return false; bool ok = true; for (size_t i = 0; ok && i < b.size();) { DWORD w = 0; ok = WriteFile(h, b.data() + i, (DWORD)std::min<size_t>(b.size() - i, 1 << 20), &w, nullptr) && w; i += w; } ok = ok && FlushFileBuffers(h); CloseHandle(h);
    if (ok) ok = MoveFileExW(LongPath(t).c_str(), LongPath(file).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH); if (!ok) DeleteFileW(LongPath(t).c_str()); return ok;
}
static std::vector<FileOp> ReadOps(const wstr& file, int& kind) {
    std::vector<FileOp> v; kind = -1; u64 s, m; std::string b; if (!Stat(file, s, m) || !LoadAll(file, s, b)) return v; size_t hn = strlen(kOpsHead); if (b.compare(0, hn, kOpsHead)) return v; kind = atoi(b.c_str() + hn); size_t i = b.find("\r\n"); if (i == std::string::npos) return v; i += 2;
    while (i < b.size()) { size_t e = b.find("\r\n", i); if (e == std::string::npos) break; std::vector<std::string> c; size_t a = i; while (a <= e) { size_t t = b.find('\t', a); if (t == std::string::npos || t > e) t = e; c.push_back(b.substr(a, t - a)); a = t + 1; } i = e + 2; if (c.size() != 7) continue;
        FileOp x; x.from = UnEsc(c[0]); x.to = UnEsc(c[1]); x.size = strtoull(c[2].c_str(), nullptr, 10); x.mtime = strtoull(c[3].c_str(), nullptr, 10); x.dir = c[4] == "1"; x.vf = (u32)strtoul(c[5].c_str(), nullptr, 10); x.vt = (u32)strtoul(c[6].c_str(), nullptr, 10); if (x.from.size() > 3 && x.to.size() > 3) v.push_back(x); } return v;
}
static std::vector<std::pair<wstr, u32>> ReadMade(const wstr& file) { std::vector<std::pair<wstr, u32>> v; u64 s, m; std::string b; if (!Stat(file, s, m) || !LoadAll(file, s, b)) return v; for (size_t i = 0; (i = b.find("\r\nD\t", i)) != std::string::npos;) { i += 4; size_t e = b.find("\r\n", i), t = b.find('\t', i); if (e == std::string::npos || t == std::string::npos || t > e) break; v.push_back({UnEsc(b.substr(i, t - i)), (u32)strtoul(b.c_str() + t + 1, nullptr, 10)}); i = e; } return v; }
static bool IsDirPath(const wstr& p) { DWORD a = GetFileAttributesW(LongPath(p).c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
static bool SameFile(const FileOp& x, const wstr& at) {  // 그 자리에 있는 것이 우리가 다룬 그 파일인가
    if (x.dir) return IsDirPath(at); u64 s, m; if (!Stat(at, s, m) || s != x.size) return false; u64 d = m > x.mtime ? m - x.mtime : x.mtime - m; const u64 sec = 10000000ull; if (d <= 2 * sec) return true; u64 r = d % (3600 * sec); return d <= 3602 * sec && (r <= 2 * sec || r >= 3598 * sec);  // FAT 디스크는 2초 단위, 여름 시간에 한 시간 차이
}
static size_t Depth(const wstr& p) { return (size_t)std::count(p.begin(), p.end(), L'\\'); }
static wstr FreeName(const wstr& p, const wchar_t* tag) {  // 덮어쓰지 않도록 빈 이름을 찾음
    if (!Exists(p)) return p; size_t s = p.find_last_of(L'\\'), d = p.find_last_of(L'.'); if (d == wstr::npos || d <= s + 1) d = p.size(); wstr h = p.substr(0, d), e = p.substr(d), t; for (int k = tag[0] ? 1 : 2;; ++k) { t = h + L" (" + tag + (tag[0] && k == 1 ? L"" : (tag[0] ? L" " : L"") + std::to_wstring(k)) + L")" + e; if (!Exists(t)) return t; }
}
// 옮길 일들을 서로 부딪히지 않게 함. 새 이름이 아직 다른 파일의 이름이면(맞바꾸기 등) 임시 이름을 거침
static wstr TempOf(const wstr& p, size_t i) { return p.substr(0, p.find_last_of(L'\\') + 1) + L"~야문임시" + std::to_wstring(i) + L".tmp"; }
static std::vector<char> Crossed(const std::vector<FileOp>& v) { std::unordered_map<wstr, size_t> src; for (size_t i = 0; i < v.size(); ++i) src[Lower(v[i].from)] = i; std::vector<char> c(v.size(), 0); for (size_t i = 0; i < v.size(); ++i) { auto a = src.find(Lower(v[i].to)); if (a != src.end()) c[i] = 1; } return c; }  // 대소문자만 바꾸는 것도 임시 이름을 거침 (그대로 무시하는 디스크·공유 폴더가 있음)
static void Carry(std::vector<FileOp>& v, bool undo, std::vector<char>& ok, MoveReport& rep, Progress& p) {
    ok.assign(v.size(), 0); bool quick = p.stage == 9; std::vector<char> cross = Crossed(v); std::map<long long, std::vector<size_t>> lv; for (size_t i = 0; i < v.size(); ++i) lv[v[i].dir ? (undo ? 1 : -1) * (long long)Depth(v[i].from) : (undo ? 1000000 : -1000000)].push_back(i);  // 폴더는 깊은 것부터 바꾸고, 되돌릴 때는 얕은 것부터
    u64 seen = 0; auto fail = [&](size_t i, DWORD e) { ++rep.failed; rep.errors.push_back(v[i].from + L" - " + ErrText(e)); };
    for (auto& l : lv) {
        std::unordered_map<size_t, wstr> tmp; std::vector<size_t> late;
        for (size_t i : l.second) if (cross[i] && !p.cancel) { wstr t = TempOf(v[i].from, i); for (int k = 0; Exists(t); ++k) t = TempOf(v[i].from, i + 1000000 * (size_t)(k + 1)); if (DWORD e = MoveOne(v[i].from, t, p, quick)) { fail(i, e); continue; } tmp[i] = t; late.push_back(i); }
        auto go = [&](size_t i, const wstr& at) {
            p.done = p.total > v.size() ? seen : p.done.load(); seen += v[i].size; wstr to = v[i].to; size_t s = to.find_last_of(L'\\'); DWORD e = 0; if (!MakeDirs(to.substr(0, s))) e = ERROR_PATH_NOT_FOUND;
            if (!e && Exists(to) && Lower(to) != Lower(at)) { if (undo) { to = FreeName(to, L"되돌림"); rep.errors.push_back(v[i].to + L" - 같은 이름이 있어 '" + to.substr(s + 1) + L"'(으)로 되돌림"); } else e = ERROR_ALREADY_EXISTS; }
            if (!e) e = MoveOne(at, to, p, quick); if (e) { if (at != v[i].from) { wstr b = FreeName(v[i].from, L"되돌림"); if (MoveOne(at, b, p)) b = at; if (b != v[i].from) { rep.errors.push_back(v[i].from + L" - 지금 이름: " + b.substr(b.find_last_of(L'\\') + 1)); FileOp& x = v[i]; x.to = b; ok[i] = 2; } } if (!p.cancel) fail(i, e); return; }
            v[i].to = to; ok[i] = 1; ++rep.moved; rep.bytes += v[i].size; if (p.total == v.size()) ++p.done; };
        for (size_t i : l.second) if (!cross[i]) { if (p.cancel) break; go(i, v[i].from); }
        // 임시 이름으로 둔 것은 멈추라고 해도 끝까지 마침. 내가 갈 자리를 비워 줄 파일부터 먼저 옮겨, 앞에서 막히면 뒤의 것도 제자리로 돌아오게 함
        std::unordered_map<wstr, size_t> from; for (size_t i : late) from[Lower(v[i].from)] = i; std::unordered_set<size_t> did; for (size_t s0 : late) { std::vector<size_t> ch; for (size_t i = s0; did.insert(i).second;) { ch.push_back(i); auto a = from.find(Lower(v[i].to)); if (a == from.end()) break; i = a->second; } while (!ch.empty()) { go(ch.back(), tmp[ch.back()]); ch.pop_back(); } }
    }
}
wstr OpsName(int kind) { return kind == OPS_RENAME ? L"이름 변경" : kind == OPS_MOVE ? L"폴더 이동" : L"복사"; }
void RunOps(std::vector<FileOp>& all, int kind, const wstr& logDir, MoveReport& rep, Progress& p) {
    p.stage = kind == OPS_RENAME ? 9 : kind == OPS_MOVE ? 10 : 11; p.done = 0; std::vector<FileOp> v; u64 tot = 0; for (auto& x : all) { if (x.from == x.to) continue; if (!SameFile(x, x.from)) { ++rep.skipped; rep.staleItems.push_back(x.idx); rep.errors.push_back(x.from + L" - 목록을 만든 뒤 바뀌었거나 없어져 건너뜀"); continue; } tot += x.size; v.push_back(x); }
    if (v.empty()) return; p.total = kind == OPS_RENAME ? v.size() : std::max<u64>(tot, v.size() + 1);
    if (kind == OPS_COPY) {
        u64 seen = 0; for (auto& x : v) { if (p.cancel) break; p.done = seen; seen += x.size; size_t s = x.to.find_last_of(L'\\'); if (!MakeDirs(x.to.substr(0, s))) { ++rep.failed; rep.errors.push_back(x.to + L" - 폴더를 만들 수 없음"); continue; } x.to = FreeName(x.to, L""); CopyCtx c = {&p, p.done}; BOOL stop = FALSE;
            if (!CopyFileExW(LongPath(x.from).c_str(), LongPath(x.to).c_str(), OnCopy, &c, &stop, COPY_FILE_FAIL_IF_EXISTS)) { DWORD e = GetLastError(); if (e != ERROR_FILE_EXISTS && e != ERROR_ALREADY_EXISTS) DeleteFileW(LongPath(x.to).c_str()); if (p.cancel) break; ++rep.failed; rep.errors.push_back(x.from + L" - " + ErrText(e)); continue; }
            ++rep.moved; rep.bytes += x.size; rep.movedItems.push_back(x.idx); rep.pairs.push_back(x); } return;
    }
    SYSTEMTIME t; GetLocalTime(&t); wchar_t b[64]; swprintf(b, 64, L"%04d-%02d-%02d %02d시%02d분%02d초", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); wstr log = logDir + L"\\" + b + L" " + OpsName(kind); for (int k = 2; Exists(log + (k > 2 ? L" " + std::to_wstring(k - 1) : L"") + L".tsv"); ++k) if (!Exists(log + L" " + std::to_wstring(k) + L".tsv")) { log += L" " + std::to_wstring(k); break; } log += L".tsv";
    std::vector<FileOp> plan; { auto c = Crossed(v); for (size_t i = 0; i < v.size(); ++i) if (c[i]) { FileOp x = v[i]; x.to = TempOf(x.from, i); plan.push_back(x); } } plan.insert(plan.end(), v.begin(), v.end());
    std::vector<wstr> made; if (kind == OPS_MOVE) { std::unordered_set<wstr> seen; for (auto& x : v) for (wstr d = x.to.substr(0, x.to.find_last_of(L'\\')); d.size() > 3 && seen.insert(Lower(d)).second && !Exists(d);) { made.push_back(d); size_t c = d.find_last_of(L'\\'); if (c == wstr::npos) break; d.resize(c); } }
    if (!MakeDirs(logDir) || !WriteOps(log, kind, plan, made)) { rep.failed = (int)v.size(); rep.errors.push_back(L"되돌리기 기록을 쓸 수 없어 아무것도 바꾸지 않았습니다: " + logDir); return; }
    std::vector<char> ok; std::vector<FileOp> want = v; Carry(v, false, ok, rep, p); std::vector<FileOp> did; for (size_t i = 0; i < v.size(); ++i) if (ok[i]) { did.push_back(v[i]); rep.pairs.push_back(v[i]); if (ok[i] == 1) rep.movedItems.push_back(v[i].idx); }
    if (did.empty()) DeleteFileW(LongPath(log).c_str()); else WriteOps(log, kind, did, made); rep.session = log;
}
static u32 SerialOf(const wstr& p) { static std::mutex mu; static std::unordered_map<wchar_t, std::pair<DWORD, u32>> m; if (p.size() < 3 || p[1] != L':') return 0; std::lock_guard<std::mutex> l(mu); wchar_t d = towupper(p[0]); DWORD t = GetTickCount(); auto i = m.find(d); if (i != m.end() && t - i->second.first < 3000) return i->second.second; u32 s = VolSerial(p); m[d] = {t, s}; return s; }  // 파일마다 묻지 않게 잠시 기억
static void Remap(wstr& p, u32 vs) { if (!vs || p.size() < 3 || p[1] != L':' || SerialOf(p) == vs) return; DWORD m = GetLogicalDrives(); for (wchar_t k = L'A'; k <= L'Z'; ++k) if ((m >> (k - L'A') & 1) && SerialOf(wstr(1, k) + L":\\") == vs) { p[0] = k; return; } }  // USB는 꽂을 때마다 글자가 바뀔 수 있음
std::vector<Session> ListOps(const wstr& logDir) {
    std::vector<wstr> f; WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(LongPath(logDir + L"\\*.tsv").c_str(), &fd); if (h != INVALID_HANDLE_VALUE) { do f.push_back(fd.cFileName); while (FindNextFileW(h, &fd)); FindClose(h); } std::sort(f.rbegin(), f.rend()); if (f.size() > 20) f.resize(20); std::vector<Session> v;
    for (auto& n : f) { Session s; s.dir = logDir + L"\\" + n; int kind; auto o = ReadOps(s.dir, kind); if (kind < 0) continue; s.kind = kind; size_t m = n.find(L"분"); s.label = m == wstr::npos ? n : n.substr(0, m + 1); bool dirs = false; for (auto& x : o) dirs |= x.dir; size_t step = o.size() > 1000 ? o.size() / 500 : 1, seen = 0, hit = 0; if (step > 1) { for (size_t i = 0; i < o.size(); i += step) { FileOp& x = o[i]; Remap(x.to, x.vt); ++seen; hit += dirs || SameFile(x, x.to); } if (hit * 10 >= seen * 9) { s.count = (int)o.size(); for (auto& x : o) s.bytes += x.size; v.push_back(s); continue; } }  // 아주 많으면 일부만 확인해 메뉴가 바로 뜨게 함
        for (auto& x : o) { Remap(x.to, x.vt); if (dirs || SameFile(x, x.to)) { ++s.count; s.bytes += x.size; } } if (s.count) v.push_back(s); } return v;
}
void UndoOps(const wstr& log, MoveReport& rep, Progress& p) {
    auto made = ReadMade(log); int kind; auto o = ReadOps(log, kind); p.stage = kind == OPS_RENAME ? 9 : 10; std::vector<FileOp> v; bool dirs = false; for (auto& x : o) dirs |= x.dir; u64 tot = 0;
    for (auto& x : o) { Remap(x.to, x.vt); Remap(x.from, x.vf); if (!dirs && !SameFile(x, x.to)) continue; FileOp q = x; std::swap(q.from, q.to); tot += q.size; v.push_back(q); }
    p.total = kind == OPS_RENAME ? v.size() : std::max<u64>(tot, v.size() + 1); if (v.empty()) return; std::vector<char> ok; Carry(v, true, ok, rep, p); for (size_t i = 0; i < v.size(); ++i) if (ok[i]) rep.pairs.push_back(v[i]); std::sort(made.begin(), made.end(), [](const std::pair<wstr, u32>& a, const std::pair<wstr, u32>& b) { return Depth(a.first) > Depth(b.first); }); for (auto& d : made) { Remap(d.first, d.second); RemoveDirectoryW(LongPath(d.first).c_str()); } /* 비어 있을 때만 없어짐 */ if (!rep.failed && !p.cancel) DeleteFileW(LongPath(log).c_str());
}
void Relink(Result& r, const std::vector<FileOp>& pairs) {  // 밖에서 바뀐 경로를 검사 결과에도 반영
    std::unordered_map<wstr, const FileOp*> m; std::vector<const FileOp*> ds; for (auto& x : pairs) if (x.dir) ds.push_back(&x); else m[Lower(x.from)] = &x; if (m.empty() && ds.empty()) return;
    auto fix = [&](wstr& p) { bool hit = false; auto a = m.find(Lower(p)); if (a != m.end()) { p = a->second->to; return true; } for (auto* d : ds) if (Under(Lower(p), Lower(d->from))) { p = d->to + p.substr(d->from.size()); hit = true; } return hit; };
    std::unordered_map<u64, u64> mk; auto mark = [&](const Item& x) { return HashW(Lower(x.path), Mix(x.size) ^ x.mtime); };
    for (auto& x : r.items) { u64 old = mark(x); wstr was = x.name(); if (fix(x.path)) { mk[old] = mark(x); wstr a = L" (" + was + L")", b = L" (" + x.name() + L")"; if (a != b && x.group >= 0 && x.group < (int)r.groups.size()) for (int k : r.groups[x.group].items) { wstr& n = r.items[k].note; size_t q = n.rfind(a); if (r.items[k].base == (int)(&x - &r.items[0]) && q != wstr::npos) n.replace(q, a.size(), b); } } for (auto& f : x.refs) fix(f.first); }
    for (auto& g : r.groups) for (auto& d : g.dirs) fix(d);
    for (auto& x : pairs) if (!x.dir) { u64 k = Mix(x.size) ^ x.mtime; mk.insert({HashW(Lower(x.from), k), HashW(Lower(x.to), k)}); } if (!mk.empty()) { for (auto& s : r.seen) { auto a = mk.find(s); if (a != mk.end()) s = a->second; } std::sort(r.seen.begin(), r.seen.end()); }
}
wstr FreePath(const wstr& p) { return FreeName(p, L""); }
