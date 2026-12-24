// 야문 파일 정리기 - 문서에서 본문 글만 꺼내기 (DOCX·HWPX·ODT·HWP 5.0·PDF)
// 비교에 쓸 글만 필요하므로 서식·그림은 읽지 않음. 글을 믿고 꺼낼 수 없으면 false (그때는 똑같은 파일만 비교함)
#include "doctext.h"
#include "epub.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <unordered_map>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#endif
typedef std::u32string U32;
using std::string;
static const size_t kOutMax = 64u << 20;

static void Put16(U32& o, const unsigned char* p, size_t n, bool be) {
    for (size_t i = 0; i + 1 < n; i += 2) {
        uint32_t u = be ? p[i] << 8 | p[i + 1] : p[i] | p[i + 1] << 8;
        if (u >= 0xD800 && u < 0xDC00 && i + 3 < n) { uint32_t v = be ? p[i + 2] << 8 | p[i + 3] : p[i + 2] | p[i + 3] << 8; if (v >= 0xDC00 && v < 0xE000) { o += (char32_t)(0x10000 + ((u - 0xD800) << 10) + (v - 0xDC00)); i += 2; continue; } }
        o += (char32_t)u;
    }
}
static size_t PutU8(U32& o, const string& s, size_t i) {  // 글자 하나를 읽고 다음 자리를 돌려줌
    unsigned char c = s[i]; int n = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    if (n == 1 || i + n > s.size()) { o += c < 0x80 ? (char32_t)c : U'\xFFFD'; return i + 1; }
    char32_t v = c & (0xFF >> (n + 1)); for (int k = 1; k < n; ++k) v = v << 6 | (s[i + k] & 0x3F); o += v; return i + n;
}

// ---------------------------------------------------------------- DOCX · HWPX · ODT (zip 속 XML)
static void XmlText(const string& x, bool all, U32& o) {  // all: 태그 밖 글을 모두 (ODT), 아니면 <…:t> 안의 글만
    size_t i = 0; bool on = all; int skip = 0;
    while (i < x.size() && o.size() < kOutMax) {
        if (x[i] == '<') {
            if (x.compare(i, 4, "<!--") == 0) { i = x.find("-->", i); if (i == string::npos) return; i += 3; continue; }
            size_t e = x.find('>', i); if (e == string::npos) return;
            bool close = i + 1 < x.size() && x[i + 1] == '/', self = x[e - 1] == '/'; size_t a = i + 1 + close, b = a;
            while (b < e && x[b] != ' ' && x[b] != '/' && x[b] != '\n' && x[b] != '\r' && x[b] != '\t') ++b;
            string full = x.substr(a, b - a), n = full; size_t c = n.find(':'); if (c != string::npos) n = n.substr(c + 1);
            if (n == "p" || n == "h") { if (close || self) o += U'\n'; }
            else if (n == "br" || n == "line-break" || n == "lineBreak") o += U'\n'; else if (n == "tab") o += U'\t';
            else if (!all && n == "t") on = !close && !self;
            else if (all && (n == "annotation" || n == "tracked-changes")) { if (close) skip = std::max(0, skip - 1); else if (!self) ++skip; }
            i = e + 1; continue;
        }
        if (x[i] == '&') {
            size_t e = x.find(';', i); if (e == string::npos || e - i > 10) { ++i; continue; }
            string n = x.substr(i + 1, e - i - 1); char32_t v = 0; if (n == "amp") v = '&'; else if (n == "lt") v = '<'; else if (n == "gt") v = '>'; else if (n == "quot") v = '"'; else if (n == "apos") v = '\'';
            else if (n.size() > 1 && n[0] == '#') v = (char32_t)strtoul(n.c_str() + (n[1] == 'x' ? 2 : 1), nullptr, n[1] == 'x' ? 16 : 10);
            if (v && on && !skip) o += v; i = e + 1; continue;
        }
        if (on && !skip) i = PutU8(o, x, i); else { ++i; while (i < x.size() && x[i] != '<' && x[i] != '&') ++i; }
    }
}
static bool ZipDoc(const string& b, const string& ext, U32& o) {
    std::vector<std::pair<string, string>> f;
    auto want = [&](const string& n) {
        if (ext == "docx") return n == "word/document.xml"; if (ext == "odt") return n == "content.xml";
        return n.compare(0, 16, "Contents/section") == 0 && n.size() > 20 && n.compare(n.size() - 4, 4, ".xml") == 0; };
    if (!ZipExtract(b, want, f) || f.empty()) return false;
    std::sort(f.begin(), f.end(), [](auto& x, auto& y) { return x.first.size() != y.first.size() ? x.first.size() < y.first.size() : x.first < y.first; });  // section2 < section10
    for (auto& k : f) { if (ext == "odt") { size_t s = k.second.find("<office:body"); if (s != string::npos) k.second.erase(0, s); } XmlText(k.second, ext == "odt", o); }
    return true;
}

// ---------------------------------------------------------------- HWP 5.0 (복합 문서)
#ifdef _WIN32
static bool OleRead(IStorage* s, const wchar_t* n, string& out) {
    IStream* t = nullptr; if (FAILED(s->OpenStream(n, nullptr, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, &t))) return false; STATSTG st; bool ok = false;
    if (SUCCEEDED(t->Stat(&st, STATFLAG_NONAME)) && st.cbSize.QuadPart <= (LONGLONG)kOutMax) { out.resize((size_t)st.cbSize.QuadPart); ULONG g = 0; ok = out.empty() || (SUCCEEDED(t->Read(&out[0], (ULONG)out.size(), &g)) && g == out.size()); }
    t->Release(); return ok;
}
static bool Hwp(const string& b, U32& o) {
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, b.size()); if (!h) return false; void* p = GlobalLock(h); if (!p) { GlobalFree(h); return false; } memcpy(p, b.data(), b.size()); GlobalUnlock(h);
    ILockBytes* lb = nullptr; if (FAILED(CreateILockBytesOnHGlobal(h, TRUE, &lb))) { GlobalFree(h); return false; }
    IStorage *r = nullptr, *t = nullptr; bool ok = false; string f;
    if (SUCCEEDED(StgOpenStorageOnILockBytes(lb, nullptr, STGM_READ | STGM_SHARE_EXCLUSIVE, nullptr, 0, &r)) && OleRead(r, L"FileHeader", f) && f.size() >= 40 && !memcmp(f.data(), "HWP Document File", 17)) {
        uint32_t fl; memcpy(&fl, f.data() + 36, 4);
        if (!(fl & 6) && SUCCEEDED(r->OpenStorage(L"BodyText", nullptr, STGM_READ | STGM_SHARE_EXCLUSIVE, nullptr, 0, &t))) {  // 암호 문서·배포용 문서는 읽지 않음
            for (int k = 0; k < 1000; ++k) {
                string s, u; if (!OleRead(t, (L"Section" + std::to_wstring(k)).c_str(), s)) break;
                if (fl & 1) { if (!InflateAny((const unsigned char*)s.data(), s.size(), u, kOutMax)) { ok = false; break; } } else u.swap(s);
                ok = true; const unsigned char* q = (const unsigned char*)u.data(); size_t n = u.size(), i = 0;
                while (i + 4 <= n) {
                    uint32_t hd; memcpy(&hd, q + i, 4); i += 4; uint32_t tag = hd & 1023, len = hd >> 20; if (len == 4095) { if (i + 4 > n) break; memcpy(&len, q + i, 4); i += 4; } if (len > n - i) break;
                    if (tag == 67) for (size_t j = 0; j + 1 < len;) {
                        uint32_t c = q[i + j] | q[i + j + 1] << 8;
                        if (c >= 32) { size_t e = j; while (e + 1 < len && (q[i + e] | q[i + e + 1] << 8) >= 32) e += 2; Put16(o, q + i + j, e - j, false); j = e; }
                        else if (c == 10 || c == 13) { o += U'\n'; j += 2; } else if (c == 0 || c >= 24) j += 2; else { if (c == 9) o += U'\t'; j += 16; }  // 표·그림 자리 등은 글자 여덟 칸
                    }
                    i += len;
                }
            }
            t->Release();
        }
    }
    if (r) r->Release(); lb->Release(); return ok;
}
#endif

// ---------------------------------------------------------------- PDF
namespace {
struct Pdf {
    const string& b; std::unordered_map<int, std::pair<size_t, size_t>> at;  // 번호 → 자리 (몸통 안)
    std::unordered_map<int, string> in;                                      // 묶음(ObjStm) 속 객체
    size_t good = 0, bad = 0; U32& o; int budget = 200000;
    struct CMap { std::unordered_map<uint32_t, U32> m; int bytes = 0; int cp = 0; bool utf16 = false, simple = false, none = false; };
    std::map<int, CMap> fonts;
    Pdf(const string& s, U32& out) : b(s), o(out) {}
    static bool Ws(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\0'; }
    static bool Del(char c) { return Ws(c) || strchr("()<>[]{}/%", c); }
    static bool Dg(char c) { return c >= '0' && c <= '9'; }

    size_t inside(size_t s, size_t z, const char* k) const { size_t n = strlen(k); for (const char* p = b.data() + s, *e = b.data() + z; p + n <= e;) { p = (const char*)memchr(p, k[0], e - p - n + 1); if (!p) break; if (!memcmp(p, k, n)) return p - b.data(); ++p; } return string::npos; }
    void index() {
        for (size_t p = 0; (p = b.find("obj", p)) != string::npos; p += 3) {
            if (p < 4 || (p >= 3 && b.compare(p - 3, 3, "end") == 0)) continue;
            size_t i = p; auto back = [&] { while (i && Ws(b[i - 1])) --i; }; back(); size_t e = i; while (i && Dg(b[i - 1])) --i; if (i == e) continue; back(); e = i; while (i && Dg(b[i - 1]) && e - i < 9) --i; if (i == e) continue;
            int n = atoi(b.substr(i, e - i).c_str()); size_t s = p + 3, z = b.find("endobj", s); if (z == string::npos) z = b.size();
            size_t st = inside(s, z, "stream"); if (st != string::npos && st < z) { size_t es = b.find("endstream", st); if (es != string::npos) { z = std::max(z, es + 9); p = es; } }
            at[n] = {s, z - s};
        }
        std::vector<int> os; for (auto& k : at) { string h = head(k.first); if (h.find("/ObjStm") != string::npos) os.push_back(k.first); }
        std::sort(os.begin(), os.end());
        for (int n : os) {
            string d; if (!stream(n, d)) continue; string h = head(n); int cnt = num(h, "/N"), first = num(h, "/First"); if (cnt <= 0 || first <= 0 || (size_t)first > d.size() || cnt > 100000) continue;
            std::vector<std::pair<int, int>> v; const char* q = d.c_str(); char* e; for (int i = 0; i < cnt; ++i) { long a = strtol(q, &e, 10); if (e == q) break; q = e; long c = strtol(q, &e, 10); if (e == q) break; q = e; v.push_back({(int)a, (int)c}); }
            for (size_t i = 0; i < v.size(); ++i) { size_t s = (size_t)first + v[i].second, z = i + 1 < v.size() ? (size_t)first + v[i + 1].second : d.size(); if (s < z && z <= d.size() && !at.count(v[i].first)) in[v[i].first] = d.substr(s, z - s); }
        }
    }
    string head(int n) const {  // 객체의 사전 부분
        auto k = in.find(n); if (k != in.end()) return k->second; auto a = at.find(n); if (a == at.end()) return string();
        size_t s = a->second.first, z = s + a->second.second, st = inside(s, z, "stream"); if (st != string::npos) z = st; return b.substr(s, std::min<size_t>(z - s, 4u << 20));
    }
    static size_t key(const string& h, const char* k, size_t from = 0) {  // "/Name" 뒤 자리. 더 긴 이름과 헷갈리지 않게
        size_t n = strlen(k); for (size_t p = from; (p = h.find(k, p)) != string::npos; p += n) if (p + n >= h.size() || Del(h[p + n])) return p + n; return string::npos;
    }
    static int num(const string& h, const char* k) { size_t p = key(h, k); if (p == string::npos) return -1; return atoi(h.c_str() + p); }
    static bool ref(const string& h, size_t p, int& n) {  // "12 0 R"
        while (p < h.size() && Ws(h[p])) ++p; size_t s = p; while (p < h.size() && Dg(h[p])) ++p; if (p == s || p - s > 9) return false; n = atoi(h.c_str() + s); while (p < h.size() && Ws(h[p])) ++p; s = p; while (p < h.size() && Dg(h[p])) ++p; if (p == s) return false; while (p < h.size() && Ws(h[p])) ++p; return p < h.size() && h[p] == 'R';
    }
    static string block(const string& h, size_t p) {  // p부터 첫 << >> 또는 [ ] 전체
        while (p < h.size() && Ws(h[p])) ++p; if (p >= h.size()) return string(); bool d = h.compare(p, 2, "<<") == 0; if (!d && h[p] != '[') return string(); int lv = 0;
        for (size_t i = p; i < h.size(); ++i) { if (d) { if (h.compare(i, 2, "<<") == 0) { ++lv; ++i; } else if (h.compare(i, 2, ">>") == 0) { ++i; if (!--lv) return h.substr(p, i + 1 - p); } } else { if (h[i] == '[') ++lv; else if (h[i] == ']' && !--lv) return h.substr(p, i + 1 - p); } } return string();
    }
    string dict(const string& h, const char* k) const { size_t p = key(h, k); if (p == string::npos) return string(); int n; if (ref(h, p, n)) return head(n); return block(h, p); }
    static std::vector<int> refs(const string& s) { std::vector<int> v; for (size_t i = 0; i < s.size(); ++i) if (Dg(s[i]) && (!i || !Dg(s[i - 1]))) { int n; if (ref(s, i, n)) { v.push_back(n); while (i < s.size() && s[i] != 'R') ++i; } } return v; }
    bool stream(int n, string& out) const {
        auto a = at.find(n); if (a == at.end()) return false; size_t s = a->second.first, z = s + a->second.second, st = inside(s, z, "stream"); if (st == string::npos) return false;
        string h = b.substr(s, st - s); st += 6; if (st < z && b[st] == '\r') ++st; if (st < z && b[st] == '\n') ++st; size_t e = b.rfind("endstream", z); if (e == string::npos || e < st) e = z;
        int len = num(h, "/Length"), r; size_t lp = key(h, "/Length"); if (lp != string::npos && ref(h, lp, r)) len = atoi(head(r).c_str()); if (len > 0 && (size_t)len <= z - st && (size_t)len <= e - st) e = st + len;
        size_t f = key(h, "/Filter"); if (f == string::npos) f = key(h, "/F"); if (f == string::npos) { out = b.substr(st, e - st); return true; }
        string fl = h.substr(f, 80), raw; size_t p = 0; const char* src = b.data() + st; size_t sn = e - st;
        size_t a85 = fl.find("/ASCII85Decode"); if (a85 == string::npos) a85 = fl.find("/A85"); size_t fd = fl.find("/Fl");
        if (a85 != string::npos && fd != string::npos && a85 < fd && fl.find(']') != string::npos && fd < fl.find(']')) {  // 글자로 바꿔 담은 뒤 누른 것
            uint32_t v = 0; int k = 0; for (size_t i = st; i < e && b[i] != '~'; ++i) { unsigned char q = b[i]; if (Ws((char)q)) continue; if (q == 'z' && !k) { raw.append(4, '\0'); continue; } if (q < '!' || q > 'u') return false; v = v * 85 + (q - '!'); if (++k == 5) { for (int j = 3; j >= 0; --j) raw += (char)(v >> (j * 8)); v = 0; k = 0; } }
            if (k > 1) { for (int j = k; j < 5; ++j) v = v * 85 + 84; for (int j = 0; j < k - 1; ++j) raw += (char)(v >> (24 - j * 8)); }
            src = raw.data(); sn = raw.size(); fl = "/FlateDecode";
        } while (p < fl.size() && Ws(fl[p])) ++p; if (p < fl.size() && fl[p] == '[') { size_t q = fl.find(']'); fl = fl.substr(p, q == string::npos ? q : q - p); if (std::count(fl.begin(), fl.end(), '/') != 1) return false; } else { size_t q = fl.find_first_of("/>", p + 1); fl = fl.substr(p, q == string::npos ? q : q - p); }
        if (fl.find("/FlateDecode") == string::npos && fl.find("/Fl") == string::npos) return false; int pr = num(h, "/Predictor"); if (pr > 1) return false; if (sn < 3) return false;
        return InflateAny((const unsigned char*)src + 2, sn - 2, out, kOutMax) || out.size() > 0;
    }
    static uint32_t hex(const string& s, U32* u, int* bytes) {
        string r; int hi = -1; for (char c : s) { int v = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; if (v < 0) continue; if (hi < 0) hi = v; else { r += (char)(hi << 4 | v); hi = -1; } } if (hi >= 0) r += (char)(hi << 4);
        if (bytes) *bytes = (int)r.size(); if (u) { if (r.size() == 1) *u = U32(1, (unsigned char)r[0]); else Put16(*u, (const unsigned char*)r.data(), r.size(), true); } uint32_t v = 0; for (unsigned char c : r) v = v << 8 | c; return v;
    }
    CMap& font(int n) {
        auto f = fonts.find(n); if (f != fonts.end()) return f->second; CMap& c = fonts[n]; string h = head(n); size_t p = key(h, "/ToUnicode"); int r; string s;
        bool t0 = h.find("/Type0") != string::npos;
        if (p != string::npos && ref(h, p, r) && stream(r, s)) {
            auto toks = [&](size_t a, size_t e, bool range) {
                size_t i = a; auto next = [&](string& t) -> char { while (i < e && s[i] != '<' && s[i] != '[' && s[i] != ']') ++i; if (i >= e) return 0; char k = s[i]; if (k != '<') { ++i; return k; } size_t z = s.find('>', i); if (z == string::npos || z > e) return 0; t = s.substr(i + 1, z - i - 1); i = z + 1; return '<'; };
                string x, y, z; int nb = 0;
                while (next(x) == '<') {
                    uint32_t lo = hex(x, nullptr, &nb); if (nb > c.bytes) c.bytes = nb; if (!range) { if (next(y) != '<') break; U32 u; hex(y, &u, nullptr); c.m[lo] = u; continue; }
                    if (next(y) != '<') break; uint32_t hi = hex(y, nullptr, nullptr); if (hi < lo || hi - lo > 65535) break; char k = next(z);
                    if (k == '<') { U32 u; hex(z, &u, nullptr); for (uint32_t v = lo; v <= hi; ++v) { c.m[v] = u; if (!u.empty()) ++u.back(); } } else if (k == '[') { for (uint32_t v = lo; next(z) == '<'; ++v) { U32 u; hex(z, &u, nullptr); if (v <= hi) c.m[v] = u; } } else break;
                } };
            for (size_t a = 0; (a = s.find("beginbfchar", a)) != string::npos;) { size_t e = s.find("endbfchar", a); if (e == string::npos) break; toks(a + 11, e, false); a = e; }
            for (size_t a = 0; (a = s.find("beginbfrange", a)) != string::npos;) { size_t e = s.find("endbfrange", a); if (e == string::npos) break; toks(a + 12, e, true); a = e; }
            if (t0) c.bytes = 2; else c.bytes = 1; if (!c.m.empty()) return c;
        }
        if (!t0) { c.simple = true; c.bytes = 1; return c; }
        size_t q = key(h, "/Encoding"); string en = q == string::npos ? "" : h.substr(q, 60);
        if (en.find("UCS2") != string::npos || en.find("UTF16") != string::npos) c.utf16 = true; else if (en.find("KSCms") != string::npos || en.find("KSC-") != string::npos) c.cp = 949; else if (en.find("GBK") != string::npos || en.find("GB-EUC") != string::npos) c.cp = 936; else if (en.find("RKSJ") != string::npos) c.cp = 932; else if (en.find("B5") != string::npos) c.cp = 950; else c.none = true;
        c.bytes = 2; return c;
    }
    void show(CMap* c, const string& s) {
        if (!c || c->none) { bad += s.size() / 2; return; }
        if (c->utf16) { size_t k = o.size(); Put16(o, (const unsigned char*)s.data(), s.size(), true); good += o.size() - k; return; }
        if (c->simple) { for (unsigned char ch : s) { if (ch >= 32) o += ch < 0x80 ? (char32_t)ch : ch >= 0xA0 ? (char32_t)ch : U' '; } good += s.size(); return; }
#ifdef _WIN32
        if (c->cp) { wchar_t w[512]; for (size_t i = 0; i < s.size(); i += 400) { int n = MultiByteToWideChar(c->cp, 0, s.data() + i, (int)std::min<size_t>(400, s.size() - i), w, 512); if (n > 0) { Put16(o, (const unsigned char*)w, n * 2, false); good += n; } } return; }
#else
        if (c->cp) { bad += s.size() / 2; return; }
#endif
        for (size_t i = 0; i + c->bytes <= s.size(); i += c->bytes) { uint32_t v = 0; for (int k = 0; k < c->bytes; ++k) v = v << 8 | (unsigned char)s[i + k]; auto m = c->m.find(v); if (m != c->m.end()) { o += m->second; ++good; } else ++bad; }
    }
    void run(const string& s, const string& res, int depth) {
        std::unordered_map<string, int> fn, xo; for (int t = 0; t < 2; ++t) { string d = dict(res, t ? "/XObject" : "/Font"); for (size_t i = 0; i < d.size(); ++i) if (d[i] == '/') { size_t e = i + 1; while (e < d.size() && !Del(d[e])) ++e; int n; if (ref(d, e, n)) (t ? xo : fn)[d.substr(i + 1, e - i - 1)] = n; i = e - 1; } }
        CMap* cur = nullptr; std::vector<string> st; string name; size_t i = 0; double nu[6] = {}, lastY = 1e18; int nc = 0; bool fresh = false;
        while (i < s.size() && o.size() < kOutMax) {
            char c = s[i];
            if (Ws(c) || c == '[' || c == ']' || c == '{' || c == '}' || c == ')') { ++i; continue; }
            if (c == '%') { while (i < s.size() && s[i] != '\n' && s[i] != '\r') ++i; continue; }
            if (c == '(') {
                string t; int lv = 1; ++i;
                while (i < s.size() && lv) { char d = s[i++]; if (d == '\\' && i < s.size()) { d = s[i++]; if (d == 'n') t += '\n'; else if (d == 'r') t += '\r'; else if (d == 't') t += '\t'; else if (d == 'b') t += '\b'; else if (d == 'f') t += '\f'; else if (d >= '0' && d <= '7') { int v = d - '0'; for (int k = 0; k < 2 && i < s.size() && s[i] >= '0' && s[i] <= '7'; ++k) v = v * 8 + s[i++] - '0'; t += (char)v; } else if (d == '\r') { if (i < s.size() && s[i] == '\n') ++i; } else if (d != '\n') t += d; continue; } if (d == '(') ++lv; else if (d == ')' && !--lv) break; t += d; }
                st.push_back(t); continue;
            }
            if (c == '<') { if (i + 1 < s.size() && s[i + 1] == '<') { i += 2; continue; } size_t e = s.find('>', i); if (e == string::npos) return; string t; int hi = -1; for (size_t k = i + 1; k < e; ++k) { char q = s[k]; int v = Dg(q) ? q - '0' : (q | 32) >= 'a' && (q | 32) <= 'f' ? (q | 32) - 'a' + 10 : -1; if (v < 0) continue; if (hi < 0) hi = v; else { t += (char)(hi << 4 | v); hi = -1; } } if (hi >= 0) t += (char)(hi << 4); st.push_back(t); i = e + 1; continue; }
            if (c == '>') { ++i; continue; }
            if (c == '/') { size_t e = i + 1; while (e < s.size() && !Del(s[e])) ++e; name = s.substr(i + 1, e - i - 1); i = e; continue; }
            size_t e = i; while (e < s.size() && !Del(s[e])) ++e; if (e == i) { ++i; continue; } if (Dg(c) || c == '-' || c == '+' || c == '.') { if (nc == 6) { for (int k = 0; k < 5; ++k) nu[k] = nu[k + 1]; nc = 5; } nu[nc++] = strtod(s.substr(i, e - i).c_str(), nullptr); i = e; continue; }
            string op = s.substr(i, e - i); i = e;
            if (op == "Tf") { auto f = fn.find(name); cur = f == fn.end() ? nullptr : &font(f->second); }
            else if (op == "Tj" || op == "TJ" || op == "'" || op == "\"") { if (op.size() == 1) o += U'\n'; for (auto& t : st) show(cur, t); }
            else if (op == "T*") o += U'\n'; else if (op == "BT") fresh = true;
            else if (op == "Td" || op == "TD") { if (fresh && nc >= 2) { double yy = nu[nc - 1]; if (yy > lastY + 1 || yy < lastY - 1) o += U'\n'; lastY = yy; fresh = false; } else if (nc < 2 || nu[nc - 1] > .5 || nu[nc - 1] < -.5) o += U'\n'; }  // 같은 줄에서 옆으로만 옮기면 이어진 글
            else if (op == "Tm" && nc == 6) { if (nu[5] > lastY + 1 || nu[5] < lastY - 1) o += U'\n'; lastY = nu[5]; fresh = false; }
            else if (op == "Do" && depth < 4 && --budget > 0) { auto x = xo.find(name); if (x != xo.end()) { string h = head(x->second), d; if (h.find("/Form") != string::npos && stream(x->second, d)) { string r = dict(h, "/Resources"); run(d, r.empty() ? res : r, depth + 1); } } }
            else if (op == "ID") { size_t k = i; for (;;) { k = s.find("EI", k); if (k == string::npos) return; if (Ws(s[k - 1]) && (k + 2 >= s.size() || Ws(s[k + 2]))) break; k += 2; } i = k + 2; }
            st.clear(); nc = 0;
        }
    }
    void page(int n, string res, std::set<int>& seen, int depth) {
        if (depth > 60 || !seen.insert(n).second) return; string h = head(n), r = dict(h, "/Resources"); if (!r.empty()) res = r; size_t k = key(h, "/Kids");
        if (k != string::npos) { int rn; string a = ref(h, k, rn) ? head(rn) : block(h, k); for (int c : refs(a)) page(c, res, seen, depth + 1); return; }
        k = key(h, "/Contents"); if (k == string::npos) return; std::vector<int> v; int c; if (ref(h, k, c)) { string a = head(c); size_t z = 0; while (z < a.size() && Ws(a[z])) ++z; if (z < a.size() && a[z] == '[') v = refs(a); else v.push_back(c); } else v = refs(block(h, k));
        string all, d; for (int x : v) { d.clear(); if (stream(x, d)) { all += d; all += '\n'; } else ++bad; } run(all, res, 0); o += U'\n';
    }
    bool go() {
        if (b.compare(0, 5, "%PDF-") && b.substr(0, 1024).find("%PDF-") == string::npos) return false; index();
        for (size_t p = 0; (p = b.find("/Encrypt", p)) != string::npos; p += 8) { int n; if (ref(b, p + 8, n) || b.compare(p + 8, 2, "<<") == 0) return false; }
        int root = -1; auto look = [&](int n) { string h = head(n); size_t p = key(h, "/Pages"); int r; if (h.find("/Catalog") != string::npos && p != string::npos && ref(h, p, r)) root = std::max(root, r); };
        for (auto& k : at) look(k.first); for (auto& k : in) look(k.first); if (root < 0) return false; std::set<int> seen; page(root, string(), seen, 0); return good > 0 && bad * 20 <= good;  // 글자를 5% 넘게 못 읽으면 믿지 않음
    }
};
}

bool DocText(const string& b, const string& ext, U32& out) {
    out.clear(); if (b.size() < 64) return false;
    if (ext == "docx" || ext == "hwpx" || ext == "odt") return ZipDoc(b, ext, out);
    if (ext == "pdf") return Pdf(b, out).go();
#ifdef _WIN32
    if (ext == "hwp") return Hwp(b, out);
#endif
    return false;
}
