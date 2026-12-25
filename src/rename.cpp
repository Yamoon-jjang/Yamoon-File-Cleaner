// 야문 파일 정리기 - 이름 짓기 엔진
#include "rename.h"
#include <algorithm>
#include <cwchar>
#include <map>
#include <regex>

const wchar_t* const kOpName[OP_N] = {L"글자 바꾸기", L"지우기", L"글자 넣기", L"자리 옮기기", L"대소문자·전각", L"빈칸·밑줄 정돈", L"번호 붙이기", L"숫자 자릿수·더하기", L"회차 맞추기", L"날짜 모양 통일", L"새 이름 틀", L"나누어 다시 놓기", L"이름 목록으로", L"짝 파일에 맞추기", L"깨진 이름 고치기", L"확장자", L"정규식", L"회차 뒤 꼬리글", L"소설 이름 형식"};

// ---------------------------------------------------------------- 작은 도구
static bool Dig(wchar_t c) { return c >= L'0' && c <= L'9'; }
static bool Lead(wchar_t c) { return c >= 0xD800 && c < 0xDC00; } static bool Trail(wchar_t c) { return c >= 0xDC00 && c < 0xE000; }
static size_t Fit(const wstr& s, long long i) { if (i <= 0) return 0; if ((u64)i >= s.size()) return s.size(); return Trail(s[(size_t)i]) && Lead(s[(size_t)i - 1]) ? (size_t)i + 1 : (size_t)i; }  // 두 칸짜리 글자(이모지 등)를 쪼개지 않음
static size_t Nth(const wstr& s, int n) { size_t i = 0; while (n-- > 0 && i < s.size()) i += Lead(s[i]) && i + 1 < s.size() ? 2 : 1; return i; }  // 앞에서 n번째 글자 뒤
static size_t NthBack(const wstr& s, int n) { size_t i = s.size(); while (n-- > 0 && i > 0) i -= Trail(s[i - 1]) && i > 1 ? 2 : 1; return i; }
static bool Han(wchar_t c) { return (c >= 0x3400 && c < 0xA000) || (c >= 0xF900 && c < 0xFB00); }
static bool Hangul(wchar_t c) { return (c >= 0xAC00 && c < 0xD7A4) || (c >= 0x3131 && c < 0x318F) || (c >= 0x1100 && c < 0x1200); }
static wstr Trim(wstr s) { size_t a = 0; while (a < s.size() && (s[a] == L' ' || s[a] == 0x3000)) ++a; while (s.size() > a && (s.back() == L' ' || s.back() == 0x3000)) s.pop_back(); return s.substr(a); }
static wstr OneSpace(const wstr& s) { wstr o; for (wchar_t c : s) { if (c == 0x3000 || c == 0xA0 || c == L'\t') c = L' '; if (c == L' ' && !o.empty() && o.back() == L' ') continue; o += c; } return Trim(o); }
static std::vector<wstr> Lines(const wstr& s) { std::vector<wstr> v; size_t i = 0; while (i <= s.size()) { size_t e = s.find(L'\n', i); if (e == wstr::npos) e = s.size(); wstr l = s.substr(i, e - i); if (!l.empty() && l.back() == L'\r') l.pop_back(); v.push_back(l); i = e + 1; } while (!v.empty() && v.back().empty()) v.pop_back(); return v; }
static wstr Pad(long long v, int w) { bool m = v < 0; wstr s = std::to_wstring(m ? -v : v); if ((int)s.size() < w) s.insert(0, (size_t)w - s.size(), L'0'); return m ? L"-" + s : s; }
static wstr Count(long long v, int w, int kind) {  // 번호 모양: 0 숫자, 1 A B C, 2 a b c, 3 가 나 다. 끝까지 가면 AA, 가가 로 이어짐
    if (kind <= 0 || v < 1) return Pad(v, w); static const wchar_t ga[] = L"가나다라마바사아자차카타파하"; int base = kind == 3 ? 14 : 26; wstr s; while (v > 0) { --v; int d = (int)(v % base); s.insert(s.begin(), kind == 3 ? ga[d] : (wchar_t)((kind == 1 ? L'A' : L'a') + d)); v /= base; } return s;
}
static size_t FindFrom(const wstr& s, const wstr& low, const wstr& f, bool cs, size_t at) { return cs ? s.find(f, at) : low.find(f, at); }
struct Span { size_t a, b; };
static std::vector<Span> Finds(const wstr& s, const wstr& f, bool cs, int which) {  // which: 0 모두, 1 처음, 2 마지막
    std::vector<Span> v; if (f.empty()) return v; wstr low = cs ? s : LowerText(s), q = cs ? f : LowerText(f); for (size_t i = 0; (i = FindFrom(s, low, q, cs, i)) != wstr::npos; i += q.size()) { v.push_back({i, i + q.size()}); if (which == 1) break; } if (which == 2 && v.size() > 1) v.erase(v.begin(), v.end() - 1); return v;
}
static wstr Swap(const wstr& s, const std::vector<Span>& v, const wstr& to) { wstr o; size_t p = 0; for (auto& x : v) { o.append(s, p, x.a - p); o += to; p = x.b; } return o.append(s, p, wstr::npos); }
static std::vector<Span> Numbers(const wstr& s) { std::vector<Span> v; for (size_t i = 0; i < s.size();) { if (!Dig(s[i])) { ++i; continue; } size_t a = i; while (i < s.size() && Dig(s[i])) ++i; v.push_back({a, i}); } return v; }
static const wchar_t kOpen[] = L"[(【{「『〔〈《（［｛", kShut[] = L"])】}」』〕〉》）］｝";
static bool AllTags(const wstr& in);
static std::vector<Span> Brackets(const wstr& s, int kind) {  // 짝이 맞는 가장 바깥 괄호. kind 0 모두, 1 [ ], 2 ( ), 3 { }, 4 그 밖, 5 설명만([ ] ( ) 【 】 가운데 상·하·외전·숫자가 든 것은 남김), 6 아는 꼬리표만(번역·수정 등. 모르는 말은 남김)
    std::vector<Span> v; for (size_t i = 0; i < s.size(); ++i) {
        const wchar_t* p = wcschr(kOpen, s[i]); if (!p) continue; int k = (int)(p - kOpen); int g = k == 0 || k == 10 ? 1 : k == 1 || k == 9 ? 2 : k == 3 || k == 11 ? 3 : 4; if (kind >= 5 ? g > 2 && k != 2 : kind && kind != g) continue;
        int d = 0; size_t j = i; for (; j < s.size(); ++j) { if (s[j] == kOpen[k]) ++d; else if (s[j] == kShut[k] && !--d) break; } if (j >= s.size()) continue; if (kind == 6 && !AllTags(Trim(s.substr(i + 1, j - i - 1)))) { i = j; continue; } if (kind == 5) { wstr in = Trim(s.substr(i + 1, j - i - 1)); static const wchar_t* const keep[] = {L"상", L"중", L"하", L"전", L"후", L"上", L"中", L"下", L"외전", L"본편", L"본전", L"번외", L"에필로그", L"프롤로그", L"후기", L"특별편", L"完外"}; bool k2 = !Numbers(in).empty(); for (auto w : keep) k2 |= in == w; if (k2) { i = j; continue; } } v.push_back({i, j + 1}); i = j;
    } return v;
}
static wstr CutSpans(const wstr& s, const std::vector<Span>& v) {  // 지운 자리에 빈칸이 두 개 남지 않게
    wstr o = s; for (size_t k = v.size(); k-- > 0;) { size_t a = v[k].a, b = v[k].b; if (b < o.size() && o[b] == L' ' && (a == 0 || o[a - 1] == L' ')) ++b; else if (b == o.size() && a > 0 && o[a - 1] == L' ') --a; o.erase(a, b - a); } return o;
}
static wstr DateText(const SYSTEMTIME& t, const wstr& fmt) {
    wstr o; wchar_t b[16]; for (size_t i = 0; i < fmt.size();) {
        static const struct { const wchar_t* k; int w; } u[] = {{L"YYYY", 0}, {L"YY", 1}, {L"MM", 2}, {L"DD", 3}, {L"hh", 4}, {L"mm", 5}, {L"ss", 6}}; int hit = -1; for (auto& x : u) if (fmt.compare(i, wcslen(x.k), x.k) == 0) { hit = x.w; i += wcslen(x.k); break; }
        if (hit < 0) { o += fmt[i++]; continue; } int v[] = {t.wYear, t.wYear % 100, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond}; swprintf(b, 16, hit ? L"%02d" : L"%04d", v[hit]); o += b;
    } return o;
}
static SYSTEMTIME LocalOf(u64 ft) { FILETIME f = {(DWORD)ft, (DWORD)(ft >> 32)}; SYSTEMTIME u = {}, t = {}; if (ft && FileTimeToSystemTime(&f, &u)) SystemTimeToTzSpecificLocalTime(nullptr, &u, &t); return t; }

// ---------------------------------------------------------------- 이름 하나의 상태
struct Work { NameFile* f; wstr s, e; size_t total = 0; bool skip = false, fall = false; wstr bad; wstr full() const { return e.empty() ? s : s + L"." + e; } };  // s 이름, e 확장자(점 없이)
static void Split(const wstr& n, bool dir, wstr& s, wstr& e) { size_t d = dir ? wstr::npos : n.find_last_of(L'.'); if (d == wstr::npos || d == 0 || n.size() - d > 21 || (d + 1 < n.size() && n.find(L' ', d) != wstr::npos)) { s = n; e.clear(); return; } s = n.substr(0, d); e = n.substr(d + 1); if (std::any_of(e.begin(), e.end(), [](wchar_t c) { return Hangul(c) || Han(c) || (c >= 0x3041 && c < 0x3100); })) { s = n; e.clear(); } if (e.empty()) s = n; }  // 제목.1화 의 1화 는 확장자가 아님
static bool CondOk(const Step& t, const Work& w) {
    if (t.condK == CK_NONE || t.condT.empty()) return true; wstr c = LowerText(t.condT);
    if (t.condK == CK_HAS || t.condK == CK_NOT) { bool has = false; wstr n = LowerText(w.full()); size_t i = 0; while (i <= c.size()) { size_t e = c.find(L'|', i); if (e == wstr::npos) e = c.size(); if (e > i && n.find(c.substr(i, e - i)) != wstr::npos) has = true; i = e + 1; } return has == (t.condK == CK_HAS); }
    if (t.condK == CK_EXT) { wstr l = L" "; for (wchar_t x : c) l += wcschr(L",;.*|", x) ? L' ' : x; return !w.e.empty() && (l + L" ").find(L" " + LowerText(w.e) + L" ") != wstr::npos; }
    if (t.condK == CK_SIZE) { double v = wcstod(c.c_str(), nullptr); if (c.find(L'g') != wstr::npos) v *= 1073741824.0; else if (c.find(L'm') != wstr::npos) v *= 1048576.0; else if (c.find(L'k') != wstr::npos) v *= 1024.0; return (double)w.f->size >= v; }
    int y = 0, m = 1, d = 1; wstr q = c; for (auto& x : q) if (!Dig(x)) x = L' '; swscanf(q.c_str(), L"%d %d %d", &y, &m, &d); if (y > 9999999) { d = y % 100; m = y / 100 % 100; y /= 10000; } SYSTEMTIME a = LocalOf(w.f->mtime); return a.wYear * 10000 + a.wMonth * 100 + a.wDay >= y * 10000 + m * 100 + d;
}

// ---------------------------------------------------------------- {넣을 것}
static wstr Token(const wstr& raw, Work& w, long long no, bool& known) {
    wstr k = raw, a, b; size_t c = raw.find(L':'); if (c != wstr::npos) { k = raw.substr(0, c); a = raw.substr(c + 1); } known = true; NameFile& f = *w.f; const NameMeta* m = f.meta.get();
    auto need = [&](bool ok, const wchar_t* what) { if (!ok && w.bad.empty()) w.bad = wstr(what) + L" 정보가 없음"; return ok; };
    auto last = [](wstr p) { while (!p.empty() && p.back() == L'\\') p.pop_back(); size_t s = p.find_last_of(L'\\'); return s == wstr::npos ? p.substr(0, p.find(L':')) : p.substr(s + 1); };
    if (k == L"번호") { int wd = _wtoi(a.c_str()); size_t q = a.find(L':'); if (q != wstr::npos) no += _wtoi(a.c_str() + q + 1) - 1; return Pad(no, std::min(wd, 12)); }
    if (k == L"이름") return w.s; if (k == L"확장자") return w.e; if (k == L"전체") return std::to_wstring(w.total);
    if (k == L"낱말") { int want = _wtoi(a.c_str()); std::vector<wstr> q(1); for (wchar_t c2 : w.s) if (wcschr(L" _-.,", c2)) { if (!q.back().empty()) q.push_back(L""); } else q.back() += c2; if (q.back().empty()) q.pop_back(); int at = want < 0 ? (int)q.size() + want : want - 1; return need(at >= 0 && at < (int)q.size(), L"낱말") ? q[at] : L""; }
    if (k == L"처음이름") { wstr s, e; Split(f.name, f.isDir, s, e); return s; }
    if (k == L"폴더") return last(f.dir); if (k == L"윗폴더") { size_t s = f.dir.find_last_of(L'\\'); return need(s != wstr::npos && s > 2, L"윗폴더") ? last(f.dir.substr(0, s)) : L""; }
    if (a.empty()) a = L"YYYY-MM-DD";
    if (k == L"수정한날") return DateText(LocalOf(f.mtime), a); if (k == L"만든날") return DateText(LocalOf(f.ctime), a); if (k == L"오늘") { SYSTEMTIME t; GetLocalTime(&t); return DateText(t, a); }
    if (k == L"찍은날" && w.fall && !(m && m->shot.wYear)) return DateText(LocalOf(f.mtime), a); if (k == L"찍은날") return need(m && m->shot.wYear, L"찍은 날") ? DateText(m->shot, a) : L"";
    if (k == L"가로") return need(m && m->w, L"사진 크기") ? std::to_wstring(m->w) : L""; if (k == L"세로") return need(m && m->h, L"사진 크기") ? std::to_wstring(m->h) : L"";
    if (k == L"가수") return need(m && !m->artist.empty(), L"가수") ? m->artist : L""; if (k == L"곡명") return need(m && !m->title.empty(), L"곡명") ? m->title : L""; if (k == L"앨범") return need(m && !m->album.empty(), L"앨범") ? m->album : L""; if (k == L"트랙") return need(m && m->track, L"트랙") ? Pad(m->track, 2) : L"";
    if (k == L"크기") return SizeText(f.size); if (k == L"카메라") return need(m && !m->camera.empty(), L"카메라") ? m->camera : L"";
    if (k == L"무작위") { int len = std::max(1, std::min(32, a == L"YYYY-MM-DD" ? 6 : _wtoi(a.c_str()))); u64 h = 1469598103934665603ull; for (wchar_t c2 : LowerText(f.path())) h = (h ^ c2) * 1099511628211ull; h ^= f.mtime * 0x9E3779B97F4A7C15ull; wstr o; for (int i = 0; i < len; ++i) { h ^= h >> 30; h *= 0xbf58476d1ce4e5b9ull; h ^= h >> 27; o += L"abcdefghijkmnpqrstuvwxyz23456789"[(h >> 40) & 31]; } return o; }  // 같은 파일은 늘 같은 값이라 미리 본 그대로 바뀜
    known = false; return L"";
}
static wstr Safe(const wstr& s) { wstr o = s; for (auto& c : o) if (c < 32 || wcschr(L"\\/:*?\"<>|", c)) c = L'_'; return o; }  // 곡명 등에 든 금지 글자
static wstr Expand(const wstr& t, Work& w, long long no, std::vector<wstr>* later = nullptr) {  // 모르는 {글자}는 그대로 둠. later: 정규식용. $1 뒤에 숫자가 붙지 않게 자리 표시만 해 두고 나중에 채움
    wstr o; for (size_t i = 0; i < t.size();) { if (t[i] == L'{') { size_t e = t.find(L'}', i); if (e != wstr::npos) { bool ok; wstr v = Token(t.substr(i + 1, e - i - 1), w, no, ok); if (ok) { v = Safe(v); if (later && later->size() < 32) { o += (wchar_t)(0xFDD0 + later->size()); later->push_back(v); } else o += v; i = e + 1; continue; } } } o += t[i++]; } return o;
}

// ---------------------------------------------------------------- 회차
struct Epi { size_t a = 0, b = 0; int from = -1, to = -1; wstr unit; bool range = false; };
static bool WordEnd(const wstr& s, size_t i) { if (i >= s.size()) return true; wchar_t c = s[i]; if (c == L'완' || c == L'完') return i + 1 >= s.size() || !Hangul(s[i + 1]) || s[i + 1] == L'결'; return !(Hangul(c) || Han(c) || IsCharAlphaW(c)); }  // 숫자·단위 뒤에서 말이 끝나는가 (3부작, 2장의, 1-2학년 은 아님)
static Epi FindEpi(const wstr& s) {  // 1-44, 1화~44화, 제1화 - 제44화 / 없으면 12화·第12話, 맨 끝의 숫자
    static const wchar_t U[] = L"화장회권편부話章回巻集话"; Epi r; auto num = [&](size_t& i) { long long v = 0; while (i < s.size() && Dig(s[i])) { v = std::min(v * 10 + (s[i] - L'0'), 10000000ll); ++i; } return (int)v; };
    for (size_t i = 0; i < s.size();) {
        if (!Dig(s[i])) { ++i; continue; } size_t a = i; int x = num(i); size_t na = i - a, j = i; wstr u; while (j < s.size() && s[j] == L' ') ++j; if (j < s.size() && wcschr(U, s[j])) { u = s[j]; ++j; } while (j < s.size() && s[j] == L' ') ++j;
        if (na > 5 || j >= s.size() || !wcschr(L"-~～–—∼", s[j]) || (a > 0 && (s[a - 1] == L'.' || s[a - 1] == L'-') && a > 1 && Dig(s[a - 2]))) continue; ++j; while (j < s.size() && s[j] == L' ') ++j; if (j < s.size() && (s[j] == L'제' || s[j] == L'第')) ++j; size_t d = j; if (j >= s.size() || !Dig(s[j])) continue; int y = num(j); if (j - d > 5 || y < x) continue;
        if (j + 1 < s.size() && wcschr(L"-.", s[j]) && Dig(s[j + 1])) { i = j; continue; }  // 날짜
        size_t k = j; while (k < s.size() && s[k] == L' ') ++k; if (k < s.size() && wcschr(U, s[k])) { u = s[k]; j = k + 1; } if (!WordEnd(s, j)) { i = j; continue; } if (a > 0 && (s[a - 1] == L'제' || s[a - 1] == L'第')) --a; r.a = a; r.b = j; r.from = x; r.to = y; r.unit = u; r.range = true; i = j;
    }
    if (r.range) return r; auto br = Brackets(s, 0); auto in = [&](size_t p) { for (auto& b : br) if (p > b.a && p < b.b) return true; return false; };
    auto v = Numbers(s); for (size_t k = v.size(); k-- > 0;) { size_t a = v[k].a, b = v[k].b; if (b - a > 5 || in(a)) continue; if (b < s.size() && wcschr(U, s[b]) && WordEnd(s, b + 1)) { size_t i = a; r.from = r.to = num(i); r.unit = s[b]; r.b = b + 1; r.a = a > 0 && (s[a - 1] == L'제' || s[a - 1] == L'第') ? a - 1 : a; return r; } }
    if (!v.empty()) { Span x = v.back(); size_t e = x.b; if (x.b - x.a <= 4 && e == s.size() && x.a > 0 && wcschr(L" _", s[x.a - 1]) && !in(x.a)) { size_t i = x.a; r.from = r.to = num(i); r.a = x.a; r.b = e; } } return r;
}
struct Blank { size_t a = 0, b = 0; int from = 0, wd = 1; bool ok = false; };
static Blank FindBlank(const wstr& s) {  // 1-00, 001~000화, 1-N 처럼 끝 회차를 비워 둔 자리 (뒤쪽 것)
    static const wchar_t U[] = L"화장회話章回话"; Blank r; for (size_t i = 0; i < s.size();) {
        if (!Dig(s[i])) { ++i; continue; } size_t a = i; long long x = 0; while (i < s.size() && Dig(s[i])) { x = std::min(x * 10 + (s[i] - L'0'), 10000000ll); ++i; } size_t n = i - a, j = i; if (n > 4 || (a > 1 && wcschr(L".-", s[a - 1]) && Dig(s[a - 2]))) continue;
        auto sp = [&] { while (j < s.size() && s[j] == L' ') ++j; }; sp(); if (j < s.size() && wcschr(U, s[j])) ++j; sp(); if (j >= s.size() || !wcschr(L"-~～–—∼", s[j])) continue; ++j; sp(); if (j < s.size() && (s[j] == L'제' || s[j] == L'第')) ++j;
        size_t d = j; while (j < s.size() && s[j] == L'0') ++j; if (j == d) while (j < s.size() && (s[j] == L'N' || s[j] == L'n')) ++j; if (j == d || j - d > 4 || (j < s.size() && Dig(s[j])) || (j + 1 < s.size() && wcschr(L"-.", s[j]) && Dig(s[j + 1]))) continue;
        size_t k = j; if (k < s.size() && wcschr(U, s[k])) ++k; if (!WordEnd(s, k)) continue; if (a > 0 && (s[a - 1] == L'제' || s[a - 1] == L'第')) --a; r.a = a; r.b = j; r.from = (int)x; r.wd = n > 1 && s[i - n] == L'0' ? (int)n : 1; r.ok = true; i = j;
    } return r;
}
bool EpiBlank(const wstr& name) { return FindBlank(Nfc(name)).ok; }
static wstr Tail(const wstr& s0, const wstr& put, bool keepMark);
// 본문에서 읽은 회차로 고침. mode 1: 비어 있을 때만, 2: 늘 본문대로(회차가 없으면 끝에 넣음)
static wstr FillEpi(const wstr& s, int mode, Work& w, const wchar_t* gap) {
    const NameMeta* m = w.f->meta.get(); bool got = m && m->epCount > 1; auto first = [&](int x) { return got && std::abs(m->epFrom - x) > 3 ? m->epFrom : x; };  // 첫 회차 제목이 빠진 글은 이름의 숫자를 믿음
    Blank q = FindBlank(s); if (q.ok) { if (!got || m->epTo < first(q.from)) { if (w.bad.empty()) w.bad = L"본문에서 회차를 찾지 못함"; return s; } return s.substr(0, q.a) + Pad(first(q.from), q.wd) + L"-" + Pad(m->epTo, q.wd) + s.substr(q.b); }
    if (mode != 2 || !got || m->epCount * 10 < (m->epTo - m->epFrom + 1) * 6) return s; Epi e = FindEpi(s); wstr n = std::to_wstring(m->epFrom) + L"-" + std::to_wstring(m->epTo);
    if (e.from < 0) { wstr h = Tail(s, L"", false); return !h.empty() && s.compare(0, h.size(), h) == 0 ? h + gap + n + s.substr(h.size()) : s + gap + n; }  // 끝의 검수 표시 앞에
    if (!e.range || (!e.unit.empty() && wcschr(L"권편부巻集", e.unit[0])) || FindEpi(s.substr(0, e.a)).range) return s;  // 3권, 본편 1-200 외전 1-12 는 그대로
    if (e.to == m->epTo && first(e.from) == e.from) return s; size_t a = e.a; while (a < e.b && !Dig(s[a])) ++a; size_t z = a; while (z < e.b && Dig(s[z])) ++z; int wd = s[a] == L'0' ? (int)(z - a) : 1; return s.substr(0, e.a) + Pad(first(e.from), wd) + L"-" + Pad(m->epTo, wd) + e.unit + s.substr(e.b);
}
// 회차 뒤(없으면 이름 끝)의 검수·번역 표시를 떼고 꼬리글 하나로 맞춤. 완결·19금과 뜻을 모르는 말은 남김
static wstr Tail(const wstr& s0, const wstr& put, bool keepMark) {
    wstr s = Trim(s0), num; { size_t o = s.find_last_of(L'('); if (s.size() > 2 && s.back() == L')' && o != wstr::npos && o > 0 && s.size() - o <= 5 && o + 2 < s.size() && std::all_of(s.begin() + o + 1, s.end() - 1, Dig)) { num = L" " + s.substr(o); s = Trim(s.substr(0, o)); } }  // 끝의 (1)은 그대로
    auto kind = [](wstr t) {  // 1 떼는 표시, 2 완결, 3 19금, 0 모르는 말
        t = LowerText(t); for (bool go = true; go;) { go = false; if (t.size() > 1 && wcschr(kOpen, t[0]) && t.back() == kShut[wcschr(kOpen, t[0]) - kOpen]) { t = Trim(t.substr(1, t.size() - 2)); go = true; } }
        for (auto x : {L"완", L"완결", L"完", L"完結", L"完结"}) if (t == x) return 2; for (auto x : {L"19禁", L"19금", L"19세", L"19", L"19+", L"r19", L"r18", L"18禁", L"성인"}) if (t == x) return 3;
        for (auto x : {L"검", L"검수", L"검수완료", L"검수완", L"검수중", L"미검", L"미검수", L"재검", L"교정", L"교정완료", L"교열", L"퇴고", L"정제", L"정제완료", L"번역", L"번역완료", L"번역본", L"기계번역", L"최종", L"최종본", L"완료", L"수정", L"수정본", L"수정완료", L"校", L"校对", L"精校", L"t"}) if (t == x) return 1; return 0; };
    auto gap = [](wchar_t c) { return c == L' ' || c == L'_' || c == 0xFF3F || c == 0x3000 || c == L'-' || c == L'.'; };
    Epi e = FindEpi(s); size_t at = e.from >= 0 ? e.b : 0; struct Tok { wstr gap, t; int k; }; std::vector<Tok> v; for (size_t i = at; i < s.size();) { size_t a = i; while (i < s.size() && gap(s[i])) ++i; size_t b = i; while (i < s.size() && !gap(s[i])) { const wchar_t* p = wcschr(kOpen, s[i]); size_t z = p ? s.find(kShut[p - kOpen], i) : wstr::npos; if (p && i > b) break; if (z != wstr::npos) { i = z + 1; break; } ++i; } if (i > b) v.push_back({s.substr(a, b - a), s.substr(b, i - b), kind(s.substr(b, i - b))}); }
    if (e.from < 0) { size_t n = v.size(); while (n > 1 && v[n - 1].k && (!v[n - 1].gap.empty() || wcschr(kOpen, v[n - 1].t[0])) && v[n - 1].t != L"19") --n; wstr h; for (size_t i = 0; i < n; ++i) h += v[i].gap + v[i].t; v.erase(v.begin(), v.begin() + n); s = h; } else s.resize(at);
    bool d = false, r = false; { size_t i = 0; while (i < put.size()) { size_t z = i; while (z < put.size() && !gap(put[z])) ++z; int k = kind(put.substr(i, z - i)); d |= k == 2; r |= k == 3; i = z + 1; } }
    for (auto& x : v) { bool stay = x.k == 0 || (keepMark && ((x.k == 2 && !d) || (x.k == 3 && !r))); if (!stay) continue; if (x.k == 2) d = true; if (x.k == 3) r = true; wstr g = x.gap.empty() ? wstr() : wstr(1, x.gap[0]); if (x.k && !g.empty() && !put.empty() && wcschr(L"_ -", put[0])) g = wstr(1, put[0]); s += g + x.t; } return s + put + num;
}
static bool CutDeco(wstr& s);
static bool CutDone(wstr& s) {  // 완결 표시를 떼고, 있었는지 알려 줌
    bool any = CutDeco(s); for (bool go = true; go;) { go = false; auto b = Brackets(s, 0); for (size_t k = b.size(); k-- > 0;) { wstr in = Trim(s.substr(b[k].a + 1, b[k].b - b[k].a - 2)); if (in == L"완결" || in == L"완" || in == L"完" || in == L"完結" || in == L"完结") { s = CutSpans(s, {b[k]}); any = go = true; break; } } }
    s = Trim(s); for (const wchar_t* w : {L"완결", L"完結", L"完结", L"완", L"完"}) { size_t n = wcslen(w); if (s.size() > n && s.compare(s.size() - n, n, w) == 0 && (wcschr(L" _-.", s[s.size() - n - 1]) || Dig(s[s.size() - n - 1]) || wcschr(L"])", s[s.size() - n - 1]) || (s.size() > n + 1 && Dig(s[s.size() - n - 2]) && wcschr(L"화장회권편부話章回巻集话", s[s.size() - n - 1])))) { s.resize(s.size() - n); while (!s.empty() && wcschr(L" _-.", s.back())) s.pop_back(); any = true; break; } }
    Epi e = FindEpi(s); if (e.range && !any) { size_t p = e.b; while (p < s.size() && wcschr(L" _", s[p])) ++p; for (const wchar_t* w : {L"완결", L"완", L"完"}) { size_t n = wcslen(w); if (s.compare(p, n, w) == 0 && (p + n == s.size() || wcschr(L" _[(@.", s[p + n]))) { s.erase(e.b, p + n - e.b); any = true; break; } } } return any;
}

static bool HyphenDone(wstr& s, int mode) {  // 작가-작품-1-44-완결-무협: '-'로 이은 이름은 그 자리에서 고침. mode 1 '완'으로, 2 없앰
    for (size_t i = 0; i < s.size(); ++i) { if (s[i] != L'-') continue; size_t a = i + 1; while (a < s.size() && s[a] == L' ') ++a; for (const wchar_t* w : {L"완결", L"完結", L"完结", L"완", L"完"}) { size_t n = wcslen(w), b = a + n; if (s.compare(a, n, w)) continue; size_t e = b; while (e < s.size() && s[e] == L' ') ++e; Epi q = FindEpi(s); bool mid = e < s.size() && s[e] == L'-', end = e == s.size() && q.from >= 0 && q.a > 0 && s[q.a - 1] == L'-'; if (!mid && !end) continue; if (mode == 1) s.replace(a, n, L"완"); else { size_t p = i; while (p > 0 && s[p - 1] == L' ') --p; s.erase(p, b - p); } return true; } } return false;
}

// ---------------------------------------------------------------- 깨진 이름
static wstr Percent(const wstr& s) {  // %EA%B0%80 → 가
    if (s.find(L'%') == wstr::npos) return s; wstr o; for (size_t i = 0; i < s.size();) { std::string b; size_t j = i; while (j + 2 < s.size() && s[j] == L'%' && iswxdigit(s[j + 1]) && iswxdigit(s[j + 2])) { b += (char)wcstol(s.substr(j + 1, 2).c_str(), nullptr, 16); j += 3; }
        if (b.empty()) { o += s[i++]; continue; } wchar_t w[1024]; int n = b.size() < 1000 ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, b.data(), (int)b.size(), w, 1024) : 0; if (n > 0) o.append(w, n); else o.append(s, i, j - i); i = j; } return o;
}
static wstr Entity(wstr s) { static const wchar_t* const t[][2] = {{L"&lt;", L"＜"}, {L"&gt;", L"＞"}, {L"&quot;", L"'"}, {L"&#39;", L"'"}, {L"&#039;", L"'"}, {L"&apos;", L"'"}, {L"&nbsp;", L" "}, {L"&amp;", L"&"}}; if (s.find(L'&') == wstr::npos) return s; for (auto& x : t) { size_t i = 0; while ((i = s.find(x[0], i)) != wstr::npos) { s.replace(i, wcslen(x[0]), x[1]); i += wcslen(x[1]); } } return s; }
static wstr Mojibake(const wstr& s) {  // ¾ß¹® → 야문: 한글 코드(949)를 서유럽 글자로 잘못 푼 이름. 멀쩡한 한글과 섞여 있으면 깨진 토막만 고침
    auto fix = [](const wstr& t) { std::string b; int hi = 0; for (wchar_t c : t) { if (c < 0x100) { b += (char)c; hi += c >= 0x80; continue; } char q[4]; BOOL no = FALSE; WideCharToMultiByte(1252, WC_NO_BEST_FIT_CHARS, &c, 1, q, 4, nullptr, &no); b += q[0]; ++hi; } if (hi < 2) return t;
        std::vector<wchar_t> w(b.size() + 1); int n = MultiByteToWideChar(949, MB_ERR_INVALID_CHARS, b.data(), (int)b.size(), &w[0], (int)w.size()); if (n <= 0) return t; int ko = 0, etc = 0; for (int i = 0; i < n; ++i) if (w[i] >= 0x80) (Hangul(w[i]) ? ko : etc)++; return ko > etc * 3 ? wstr(&w[0], n) : t; };
    auto west = [](wchar_t c) { if (c < 0x100) return true; char q[4]; BOOL no = FALSE; int n = WideCharToMultiByte(1252, WC_NO_BEST_FIT_CHARS, &c, 1, q, 4, nullptr, &no); return n == 1 && !no; };
    wstr o; for (size_t i = 0; i < s.size();) { size_t j = i; bool w = west(s[i]); while (j < s.size() && west(s[j]) == w) ++j; o += w ? fix(s.substr(i, j - i)) : s.substr(i, j - i); i = j; } return o;
}
static bool Unseen(wchar_t c) { return c < 32 || c == 0xAD || (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || c == 0xFEFF || (c >= 0x7F && c < 0xA0); }
static wstr Forbid(const wstr& s) { static const wchar_t a[] = L"\\/:*?\"<>|", b[] = L"＼／：＊？＂＜＞｜"; auto glue = [&](size_t i) { if (s[i] != 0x200C && s[i] != 0x200D) return false; if (!i || i + 1 >= s.size()) return false; wchar_t p = s[i - 1], n = s[i + 1]; auto joins = [](wchar_t x) { return (x >= 0x0600 && x < 0x0E00) || (x >= 0xFB50 && x < 0xFF00) || (x >= 0x2600 && x < 0x2800) || x == 0xFE0F || (x >= 0xD800 && x < 0xE000); }; return joins(p) && joins(n); };  // 이모지와 아랍·인도 글자를 잇는 문자는 뜻이 있음
    wstr o; for (size_t i = 0; i < s.size(); ++i) { wchar_t c = s[i]; if (glue(i)) { o += c; continue; }
    if (c >= 0xF001 && c <= 0xF07F) { static const wchar_t mac[] = L"\"*:<>?\\| ."; wchar_t d = c >= 0xF020 && c <= 0xF029 ? mac[c - 0xF020] : (wchar_t)(c - 0xF000); if (d > 32 && wcschr(a, d)) c = d; else if (d == L' ' || d == L'.') c = d; }  // 맥이나 공유 폴더가 금지 글자 대신 넣은 자리표
    const wchar_t* p = c >= 32 ? wcschr(a, c) : nullptr; if (p) o += b[p - a]; else if (!Unseen(c)) o += c; } return o; }
wstr BadName(const wstr& n) {
    if (n.empty()) return L"이름이 비게 됨"; if (n.size() > 255) return L"이름이 너무 김 (255자까지)"; for (wchar_t c : n) if (c < 32 || wcschr(L"\\/:*?\"<>|", c)) return L"쓸 수 없는 글자 " + (c < 32 ? wstr(L"(제어 문자)") : wstr(1, c)); if (n.back() == L'.' || n.back() == L' ') return L"점이나 빈칸으로 끝남"; return OddPath(n) ? L"윈도우가 쓰는 이름" : L"";
}

// ---------------------------------------------------------------- 소설 이름을 작가·작품·회차·완결·장르·번역으로 나눔
// 이름 정리(아는 꼬리표), 형식 맞추기, 폴더로 나누기, 같은 작품 찾기(scan.cpp)가 함께 씀
enum { W_NONE, W_DONE, W_STAT, W_GENRE, W_TAG, W_TRANS, W_KEEP };  // 모르는 말, 완결, 미완·연재, 장르, 지워도 되는 꼬리표, 번역 표시, 작품의 일부이거나 판을 가리키는 말
static wstr Key(const wstr& s) { wstr o; for (wchar_t c : LowerText(s)) if (!(c < 0x80 && !IsCharAlphaNumericW(c)) && c != 0x3000 && c != 0xB7) o += c; return o; }
static int WordKind(const wstr& w0) {
    static const std::unordered_map<wstr, int> m = [] { std::unordered_map<wstr, int> r; auto put = [&](int k, const wchar_t* l) { wstr w; for (const wchar_t* p = l;; ++p) if (!*p || *p == L' ') { if (!w.empty()) r[w] = k; w.clear(); if (!*p) break; } else w += *p; };
        put(W_DONE, L"완 완결 完 完結 完结"); put(W_STAT, L"미완 미완결 연재 연재중 연재본 연중 연재중단 휴재 휴재중 중단");
        put(W_GENRE, L"무협 신무협 구무협 선협 무협소설 판타지 퓨전 퓨전판타지 정통판타지 현판 현대판타지 게임 게임판타지 겜판 스포츠 역사 대체역사 대역 밀리터리 전쟁 sf 추리 미스터리 스릴러 공포 호러 로맨스 로판 로맨스판타지 로맨스소설 현로 현대로맨스 동양로맨스 bl gl ts 백합 라노벨 라이트노벨 학원물 학원 일상 일상물 드라마 코미디 팬픽 패러디 야설 성인소설 헌터물 이세계 회귀물 아포칼립스 좀비");
        put(W_TAG, L"검수 검수완료 검수완 미검수 재검 교정 교정본 교정완료 교열 퇴고 정제 정제완료 최종 최종본 최종수정 수정 수정본 수정완료 재수정 텍본 텍스트 텍스트본 txt epub 정리 정리본 공유 재업 재업로드 업로드");
        put(W_TRANS, L"번역 번역본 번역완료 완역 ai번역 기계번역 기번 초벌번역 팬번역 정식번역 공식번역 개인번역");
        put(W_KEEP, L"상 중 하 전 후 上 中 下 외전 본편 본전 번외 에필로그 프롤로그 후기 특별편 完外 개정판 신판 구판 리메이크 무삭제 무삭제판 완전판 단편 단편집 합본 외전포함 완결포함 에필로그포함 단독 단독공개 독점 선공개 스캔본 원본 원문 영문판 이북 e북 합본판 통합본 애장판"); return r; }();
    auto a = m.find(Key(w0)); return a == m.end() ? W_NONE : a->second;
}
static wstr TransWord(const wstr& w) { wstr k = Key(w); return k == L"번역본" || k == L"번역완료" ? L"번역" : k == L"기번" ? L"기계번역" : k == L"ai번역" ? L"AI번역" : k; }
static std::vector<wstr> Cut(const wstr& s, const wchar_t* sep) { std::vector<wstr> v; wstr w; for (size_t i = 0; i <= s.size(); ++i) if (i == s.size() || wcschr(sep, s[i])) { if (!Trim(w).empty()) v.push_back(Trim(w)); w.clear(); } else w += s[i]; return v; }
static bool AllTags(const wstr& in) { if (WordKind(in) == W_TAG || WordKind(in) == W_TRANS) return true; auto v = Cut(in, L" ,/·+&|"); return !v.empty() && std::all_of(v.begin(), v.end(), [](const wstr& w) { int k = WordKind(w); return k == W_TAG || k == W_TRANS; }); }  // [번역], [검수, 수정]
static bool CutDeco(wstr& s) {  // ★완결★, ♥완♥, 맨 앞의 '완결)'
    static const wchar_t D[] = L"★☆◆◇●○■□♥♡※▶◀"; bool any = false; for (const wchar_t* w : {L"완결", L"完結", L"完结", L"완", L"完"}) { size_t n = wcslen(w), i = 0; while ((i = s.find(w, i)) != wstr::npos) { size_t a = i, b = i + n; while (a > 0 && wcschr(D, s[a - 1])) --a; while (b < s.size() && wcschr(D, s[b])) ++b; bool l = a < i, r = b > i + n; if ((l && (r || b == s.size() || s[b] == L' ')) || (r && (a == 0 || s[a - 1] == L' '))) { s = CutSpans(s, {{a, b}}); any = true; i = 0; } else i = i + n; }
        if (s.size() > n + 1 && s.compare(0, n, w) == 0 && s[n] == L')') { s = Trim(s.substr(n + 1)); any = true; } } return any;
}
struct Nov { wstr title, author, epi, done, stat, genre, trans, extra, at, a, b; std::vector<wstr> part; int st = 0; bool strict = false; };  // strict: 회차까지 -로 이은 이름. st: 0 나눔, 1 a·b 가운데 어느 쪽이 작가인지 모름, 2 조각이 셋 이상, 3 작품 이름이 없음
static void AddTo(wstr& o, const wstr& w, const wchar_t* sep = L" ") { if (!w.empty()) o += (o.empty() ? L"" : sep) + w; }
static wstr EpiText(const Epi& e, int style) {  // style 0: 001-044·03권, 1: 01-44·03권, 2: 1-44·3권
    int wd = style == 0 ? 3 : style == 1 ? 2 : 1; bool drop = e.unit.empty() || wcschr(L"화장회話章回话", e.unit[0]); if (!drop) wd = std::min(wd, wcschr(L"권巻集", e.unit[0]) ? 2 : e.unit[0] == L'부' ? 1 : 3); return Pad(e.from, wd) + (e.range ? L"-" + Pad(e.to, wd) : L"") + (drop ? L"" : e.unit);
}
static bool AllOf(const wstr& e) { return !e.empty() && (e.back() == L'총' || e.back() == L'전' || e.back() == L'全') && (e.size() < 2 || e[e.size() - 2] == L' ' || e[e.size() - 2] == L'-'); }  // '총 44화', '전3권'
static Nov ParseNovel(const wstr& s0, int style) {
    Nov n; wstr s = s0; for (auto& c : s) if (c == L'_') c = L' '; s = OneSpace(s); DropCopyMark(s); if (CutDeco(s)) n.done = L"완";
    { size_t i = 0; while ((i = s.find(L'@', i)) != wstr::npos) { size_t e = i + 1; while (e < s.size() && !wcschr(L" [(【@", s[e])) ++e; if (e > i + 1) { AddTo(n.at, s.substr(i, e - i)); s = Trim(CutSpans(s, {{i, e}})); } else ++i; } DropCopyMark(s); }
    // 괄호: 아는 말은 제자리로, 숫자나 상·하는 이름에 그대로, 맨 앞이나 맨 끝의 모르는 [이름]은 작가로
    auto br = Brackets(s, 0); std::vector<Span> cut; size_t front = 0;
    for (auto& x : br) {
        if (!wcschr(L"[(【（［", s[x.a])) continue; wstr raw = s.substr(x.a, x.b - x.a), in = Trim(raw.substr(1, raw.size() - 2)); bool lead = Trim(s.substr(front, x.a - front)).empty(), last = true; { wstr left = s.substr(x.b); for (auto z = Brackets(left, 0); !z.empty(); z = Brackets(left, 0)) left = CutSpans(left, {z[0]}); last = Trim(left).empty(); } auto take = [&] { cut.push_back(x); if (lead) front = x.b; };
        if (in.empty()) { take(); continue; } int k = WordKind(in); std::vector<wstr> v = k == W_NONE ? Cut(in, L",/·+&|") : std::vector<wstr>{in}; if (k == W_NONE && v.size() < 2) v = Cut(in, L" "); bool known = !v.empty(); for (auto& w : v) { int q = WordKind(w); known &= q != W_NONE && q != W_KEEP; }
        if (known) { for (auto& w : v) { int q = WordKind(w); if (q == W_DONE) n.done = L"완"; else if (q == W_STAT) AddTo(n.stat, w); else if (q == W_GENRE) AddTo(n.genre, w, L", "); else if (q == W_TRANS) { if (n.trans.empty()) n.trans = TransWord(w); } } take(); continue; }  // 검수·수정 같은 꼬리표는 버림
        wstr who; for (const wchar_t* p : {L"작가 ", L"작가:", L"저자 ", L"저자:", L"글 ", L"글:", L"지은이 ", L"지은이:"}) if (in.compare(0, wcslen(p), p) == 0) who = Trim(in.substr(wcslen(p))); if (who.empty()) for (const wchar_t* p : {L" 작가", L" 지음", L" 저"}) { size_t z = wcslen(p); if (in.size() > z && in.compare(in.size() - z, z, p) == 0) who = Trim(in.substr(0, in.size() - z)); }
        if (!who.empty() && n.author.empty()) { n.author = who; take(); continue; } bool num = !Numbers(in).empty(); if (num && lead) { AddTo(n.extra, raw); take(); continue; } if (num || Hangul(in[0]) ? num || wstr(L"|상|중|하|전|후|외전|본편|본전|번외|에필로그|프롤로그|후기|특별편|").find(L"|" + in + L"|") != wstr::npos : wstr(L"|上|中|下|").find(L"|" + in + L"|") != wstr::npos) { if (num && last && FindEpi(s.substr(0, x.a)).range) { AddTo(n.extra, raw); take(); } continue; }
        bool name = k == W_NONE && in.size() <= 20 && (lead || (last && raw[0] == L'[' && in.size() <= 8 && in.find(L' ') == wstr::npos)); if (name && n.author.empty() && !Trim(s.substr(0, x.a) + s.substr(x.b)).empty()) { n.author = in; take(); continue; }
        AddTo(n.extra, raw); take();
    }
    s = OneSpace(CutSpans(s, cut)); { size_t i = LowerText(s).find(L" by "); if (i != wstr::npos && i && n.author.empty()) { size_t e = s.find(L' ', i + 4); if (e == wstr::npos) e = s.size(); n.author = s.substr(i + 4, e - i - 4); s = Trim(s.substr(0, i) + s.substr(e)); } }
    // 회차. 본편 1-200 외전 1-12 처럼 이어지면 함께 묶음
    Epi e = FindEpi(s); wstr head = s, tail; if (e.from >= 0) {
        size_t lo = e.a; head = s.substr(0, lo); if (!e.range && AllOf(Trim(head))) { wstr h = Trim(head); lo = h.size() - 1; n.epi = s.substr(lo, e.b - lo); head = s.substr(0, lo); } else n.epi = EpiText(e, style);
        while (e.range) { Epi q = FindEpi(head); if (!q.range) break; wstr mid = Trim(head.substr(q.b)); if (!(WordKind(mid) == W_KEEP || (!mid.empty() && Dig(mid[0]) && mid.size() <= 3))) break; n.epi = EpiText(q, style) + L" " + mid + L" " + n.epi; head = head.substr(0, q.a); } tail = s.substr(e.b);
    }
    auto word = [&](const wstr& w, bool g) { int k = WordKind(w); if (k == W_DONE) n.done = L"완"; else if (k == W_STAT) AddTo(n.stat, w); else if (k == W_GENRE && g) AddTo(n.genre, w, L", "); else if (k == W_TRANS) { if (n.trans.empty()) n.trans = TransWord(w); } else return false; return true; };
    if (e.from >= 0) { wstr rest; for (auto& w : Cut(tail, L" -.")) if (!word(w, true)) AddTo(rest, w); if (Trim(head).empty()) head = rest; else AddTo(n.extra, rest); }
    else for (;;) { size_t p = head.find_last_of(L" -."); if (p == wstr::npos || !p) break; wstr w = head.substr(p + 1); if (w.empty() || !word(w, head[p] == L'-')) break; head = Trim(head.substr(0, p)); while (!head.empty() && wcschr(L" -.", head.back())) head.pop_back(); }
    // 앞부분: 작가-작품
    auto trim = [](wstr t) { size_t a = 0; while (a < t.size() && wcschr(L" -.,", t[a])) ++a; while (t.size() > a && wcschr(L" -,.", t.back())) t.pop_back(); return t.substr(a); }; n.strict = !head.empty() && Trim(head).back() == L'-'; head = trim(head);
    std::vector<wstr> pc; bool wide = head.find(L" - ") != wstr::npos; size_t at = 0; for (size_t i = 0; i <= head.size(); ++i) { bool cutHere = i == head.size() || (head[i] == L'-' && (wide ? i && head[i - 1] == L' ' && i + 1 < head.size() && head[i + 1] == L' ' : !(i && i + 1 < head.size() && head[i - 1] < 0x80 && head[i + 1] < 0x80 && head[i - 1] != L' '))); if (cutHere) { wstr w = trim(head.substr(at, i - at)); if (!w.empty()) pc.push_back(w); at = i + 1; } }
    if (pc.size() > 1) { std::vector<wstr> q; size_t plain = 0; for (auto& w : pc) plain += WordKind(w) == W_NONE; for (auto& w : pc) { int k = WordKind(w); if (plain && word(w, true)) continue; if (!q.empty() && (k == W_KEEP || (w.size() <= 4 && Dig(w[0])))) q.back() += L" " + w; else q.push_back(w); } pc = q; }
    if (pc.empty()) n.st = 3; else if (pc.size() == 1) n.title = pc[0]; else if (!n.author.empty()) n.title = head; else if (pc.size() == 2) { n.a = pc[0]; n.b = pc[1]; n.st = 1; } else { n.part = pc; n.st = 2; n.title = head; } return n;
}
// 여러 이름을 견주어 어느 쪽이 작가인지 정함. 근거: 직접 적은 작가 이름, 다른 파일의 [작가]와 작품 이름, 세 작품 이상에 되풀이되는 짧은 이름
std::unordered_set<wstr> g_knownWho; wstr NovelKey(const wstr& name) { return Key(name); }
static void SplitNovels(std::vector<Nov>& v, const std::vector<wstr>& who) {
    std::unordered_set<wstr> A = g_knownWho, T, me; for (auto& w : who) me.insert(Key(w)); for (auto& w : who) if (!Key(w).empty()) A.insert(Key(w)); std::unordered_map<wstr, std::unordered_set<wstr>> mate; for (auto& n : v) { if (n.st == 0) { if (!n.author.empty()) A.insert(Key(n.author)); T.insert(Key(n.title)); } if (n.st == 1) { mate[Key(n.a)].insert(Key(n.b)); mate[Key(n.b)].insert(Key(n.a)); } }
    auto tail = [](const Nov& n) { return n.st == 0 && n.author.empty() && !n.extra.empty() && n.extra.size() <= 8 && n.extra.find(L' ') == wstr::npos && !wcschr(kOpen, n.extra[0]) && WordKind(n.extra) == W_NONE ? Key(n.extra) : wstr(); }; std::unordered_set<wstr> X; for (auto& n : v) if (!tail(n).empty()) X.insert(tail(n));  // 하늘검객 1-44 홍길동: 다른 파일의 조각과 같으면 작가로 봄
    auto many = [&](const wstr& w) { return w.size() <= 8 && w.find(L' ') == wstr::npos && mate[Key(w)].size() >= 3; };
    for (int pass = 0; pass < 6; ++pass) { bool any = false; for (auto& n : v) { if (n.st == 2) { for (size_t k : {(size_t)0, n.part.size() - 1}) if (n.st == 2 && A.count(Key(n.part[k]))) { n.author = n.part[k]; n.title.clear(); for (size_t i = 0; i < n.part.size(); ++i) if (i != k) AddTo(n.title, n.part[i], L" - "); n.st = 0; any = true; } continue; }
            if (n.st != 1) continue; wstr a = Key(n.a), b = Key(n.b); int s = (int)me.count(a) - (int)me.count(b); if (!s) s = (int)A.count(a) - (int)A.count(b); if (!s) s = (int)T.count(b) - (n.strict ? (int)T.count(a) : 0); if (!s) s = (int)X.count(a) - (int)X.count(b); if (!s && pass > 1) s = (int)many(n.a) - (int)many(n.b); if (!s) continue; n.author = s > 0 ? n.a : n.b; n.title = s > 0 ? n.b : n.a; n.st = 0; A.insert(Key(n.author)); T.insert(Key(n.title)); any = true; } if (!any && pass > 1) break; }
    for (auto& n : v) if (n.st == 0 && n.author.empty() && !n.extra.empty()) { auto w = Cut(n.extra, L" "); if (w.size() == 1 && w[0].size() > 2 && w[0][0] == L'[') w[0] = w[0].substr(1, w[0].size() - 2); if (w.size() == 1 && A.count(Key(w[0]))) { n.author = w[0]; n.extra.clear(); } }  // 하늘검객 1-44 홍길동
}
const wchar_t* const kNovelForm[] = {L"[{번역}] {작가} - {작품} {권수} {완결} ({장르})", L"[{번역}] [{작가}] {작품} {권수} {완결} ({장르})", L"[{번역}] {작품} {권수} {완결} [{작가}] ({장르})", L"[{번역}] {작품} {권수} {완결} ({장르})", L"{번역}-{작가}-{작품}-{권수}-{완결}-{장르}"};
static wstr NovelForm(const Step& t) { return t.n[0] >= 0 && t.n[0] < 5 ? wstr(kNovelForm[t.n[0]]) : t.t[0]; }
static wstr PutNovel(const Nov& n, const wstr& form, const Step& t) {  // 빈 자리는 둘레의 괄호와 이음 글자까지 함께 없앰
    static const wchar_t* const dw[] = {L"완", L"완결", L"完"}; static const wchar_t* const tw[] = {L"", L"번역", L"AI번역", L"기계번역"}; wstr extra = n.extra; if (t.n[4] == 0) AddTo(extra, n.at); wstr done = n.done.empty() ? n.stat : dw[std::max(0, std::min(2, t.n[3]))]; if (!n.done.empty()) AddTo(extra, n.stat); wstr tr = t.n[5] == 4 ? L"" : t.n[5] > 0 && t.n[5] < 4 ? wstr(tw[t.n[5]]) : n.trans; bool rest = false;
    const wchar_t H = 0xFDEF; wstr o; for (size_t i = 0; i < form.size();) { size_t e = form[i] == L'{' ? form.find(L'}', i) : wstr::npos; if (e != wstr::npos) { wstr k = form.substr(i + 1, e - i - 1), v; bool ok = true; if (k == L"작가") v = n.author; else if (k == L"작품") v = n.title; else if (k == L"권수" || k == L"회차") v = n.epi; else if (k == L"완결") v = done; else if (k == L"장르") v = n.genre; else if (k == L"번역") v = tr; else if (k == L"그밖") { v = extra; rest = true; } else ok = false; if (ok) { o += v.empty() ? wstr(1, H) : v; i = e + 1; continue; } } o += form[i++]; }
    for (size_t i; (i = o.find(H)) != wstr::npos;) { size_t a = i, b = i + 1; for (;;) { size_t l = a, r = b; while (l > 0 && o[l - 1] == L' ') --l; while (r < o.size() && o[r] == L' ') ++r; const wchar_t* p = l ? wcschr(kOpen, o[l - 1]) : nullptr; if (!p || r >= o.size() || o[r] != kShut[p - kOpen]) break; a = l - 1; b = r + 1; }
        static const wchar_t sep[] = L" -_·,@~"; if (a == 0) while (b < o.size() && wcschr(sep, o[b])) ++b; else while (a > 0 && wcschr(sep, o[a - 1])) --a; bool shut = a > 0 && wcschr(kShut, o[a - 1]); if (shut) while (b < o.size() && wcschr(sep, o[b])) ++b; o.erase(a, b - a); if (shut && a < o.size() && !wcschr(kShut, o[a])) o.insert(a, L" "); }
    if (!rest && !extra.empty()) o += L" " + extra; return OneSpace(o);
}
static void DoFormat(const Step& t, std::vector<Work>& w, const std::vector<int>& v) {
    std::vector<Nov> n; std::vector<wstr> src, who = Lines(t.t[1]); for (int i : v) { wstr s = Trim(Forbid(Nfc(w[i].s))); src.push_back(s); n.push_back(ParseNovel(s, std::max(0, std::min(2, t.n[2])))); if (t.n[4] == 1 && n.back().author.empty() && !n.back().at.empty() && n.back().st < 2) { Nov& x = n.back(); wstr a = x.at.substr(1); if (x.st == 1) { if (Key(a) != Key(x.a) && Key(a) != Key(x.b)) { x.title = x.a + L" - " + x.b; } else x.title = Key(a) == Key(x.a) ? x.b : x.a; } x.author = a; x.at.clear(); x.st = 0; } else if (t.n[4] == 1 && !n.back().at.empty()) { AddTo(n.back().extra, n.back().at); n.back().at.clear(); } }
    SplitNovels(n, who); wstr form = NovelForm(t); for (size_t k = 0; k < v.size(); ++k) { Nov& x = n[k]; Work& y = w[v[k]]; if (x.st == 3) { y.bad = L"작품 이름을 찾지 못함"; continue; }
        if (x.st) {  // 가릴 수 없음: 이미 고른 형식이면 그대로 두고, 아니면 고른 대로
            Nov p = x; p.st = 0; if (x.st == 1) { p.author = x.a; p.title = x.b; if (PutNovel(p, form, t) == src[k]) continue; p.author = x.b; p.title = x.a; if (PutNovel(p, form, t) == src[k]) continue; }
            if (t.n[1] == 1) { x.author = x.st == 1 ? x.a : x.part[0]; x.title = x.b; if (x.st == 2) { x.title.clear(); for (size_t i = 1; i < x.part.size(); ++i) AddTo(x.title, x.part[i], L" - "); } } else if (t.n[1] == 2 && x.st == 1) { x.author = x.b; x.title = x.a; } else { y.bad = x.st == 1 ? L"어느 쪽이 작가인지 모름: " + x.a + L" / " + x.b + L"  (오른쪽 단추로 고르세요)" : wstr(L"작가와 작품을 가리지 못함"); continue; } }
        y.f->who = x.author; y.s = PutNovel(x, form, t); }
}
bool NovelPair(const wstr& name, wstr& a, wstr& b) {  // '작가-작품-1-44-완결-무협' 처럼 이은 이름의 두 조각(작가가 없으면 b는 빔). 그런 꼴이 아니면 false
    if (name.find(L'-') == wstr::npos) return false; Nov n = ParseNovel(name, 0); if (n.epi.empty() || !n.author.empty()) return false; if (n.st == 1) { a = n.a; b = n.b; return true; } size_t h = 0; for (wchar_t c : name) h += c == L'-'; if (n.st || h < 2 || n.title.empty()) return false; a = n.title; b.clear(); return n.genre.size() || n.done.size() || n.stat.size();
}
bool NovelChoice(const wstr& name, wstr& a, wstr& b) { size_t d = name.find_last_of(L'.'); Nov n = ParseNovel(Trim(Forbid(Nfc(name.substr(0, d)))), 0); if (n.st != 1) return false; a = n.a; b = n.b; return true; }  // 오른쪽 단추 메뉴: 어느 쪽이 작가인지 고르기
void NovelFolders(const std::vector<wstr>& names, std::vector<std::pair<wstr, wstr>>& out) {  // 파일마다 (작가, 작품). 모르면 빈 글자. 철자만 다른 같은 이름은 먼저 나온 것으로 맞춤
    std::vector<Nov> n; for (auto& x : names) { wstr s, e; Split(Nfc(x), false, s, e); n.push_back(ParseNovel(Trim(Forbid(s)), 0)); } SplitNovels(n, {}); std::unordered_map<wstr, wstr> A, T; out.clear();
    for (auto& x : n) { wstr t = x.st == 1 ? x.a + L" - " + x.b : x.title, a = x.author; auto one = [](std::unordered_map<wstr, wstr>& m, const wstr& w) -> wstr { if (w.empty()) return w; wstr z = SafeName(w); while (!z.empty() && (z.back() == L'.' || z.back() == L' ')) z.pop_back(); if (z.empty()) return z; if (OddPath(z) || z[0] == L'.') z = L"_" + z; auto r = m.emplace(Key(w), z); return r.first->second; }; out.push_back({one(A, a), one(T, t)}); }
}
// 지금 이름에는 있는데 바뀔 이름에는 없는 글자. 숫자는 자릿수가 달라도 같은 것으로 보고, 자리만 옮긴 말은 넣지 않음
std::vector<std::pair<size_t, size_t>> LostText(const wstr& a, const wstr& b) {
    std::vector<std::pair<size_t, size_t>> r; if (a == b) return r; wstr la = LowerText(a), lb = LowerText(b); std::unordered_set<long long> num; auto val = [](const wstr& s, size_t i, size_t e) { return _wcstoi64(s.substr(i, std::min<size_t>(e - i, 18)).c_str(), nullptr, 10); }; for (auto& x : Numbers(lb)) num.insert(val(lb, x.a, x.b));
    auto let = [](wchar_t c) { return Hangul(c) || Han(c) || (c >= 0x3041 && c < 0x3100 && c != 0x30FB) || (IsCharAlphaW(c) && !(c >= 0x3000 && c < 0x3041)); }; bool done = lb.find(L'완') != wstr::npos || lb.find(L'完') != wstr::npos;
    for (size_t i = 0; i < la.size();) { size_t e = i; if (Dig(la[i])) { while (e < la.size() && Dig(la[e])) ++e; long long v = val(la, i, e); if (v && !num.count(v)) r.push_back({i, e}); i = e; continue; } if (!let(la[i])) { ++i; continue; } while (e < la.size() && let(la[e])) ++e; wstr w = la.substr(i, e - i); size_t p = i; i = e;
        bool dg = p && Dig(la[p - 1]); if (dg && wcschr(L"화회장话話章回", w[0])) { w.erase(0, 1); ++p; } if (w.empty() || ((w == L"제" || w == L"第") && e < la.size() && Dig(la[e]))) continue; if (lb.find(w) != wstr::npos || (done && WordKind(w) == W_DONE)) continue;
        size_t keep = w.size() - 1; for (; keep > 1; --keep) { if (lb.find(w.substr(0, keep)) != wstr::npos) { p += keep; break; } if (lb.find(w.substr(w.size() - keep)) != wstr::npos) { e -= keep; break; } } if (e > p) r.push_back({p, e}); }
    return r;
}

// ---------------------------------------------------------------- 날짜 모양
static wstr FixDates(const wstr& s, const wstr& fmt, bool six) {
    wstr o; for (size_t i = 0; i < s.size();) {
        if (!Dig(s[i]) || (i && Dig(s[i - 1]))) { o += s[i++]; continue; } size_t j = i; while (j < s.size() && Dig(s[j])) ++j; size_t n = j - i, e = j; int y = 0, m = 0, d = 0; auto two = [&](size_t p) { return (s[p] - L'0') * 10 + s[p + 1] - L'0'; };
        if (n == 8) { y = two(i) * 100 + two(i + 2); m = two(i + 4); d = two(i + 6); } else if (n == 6 && six) { y = 2000 + two(i); if (y > 2069) y -= 100; m = two(i + 2); d = two(i + 4); }
        else if (n == 4 || (n == 2 && six)) { size_t p = j; auto sep = [&](wchar_t a) { size_t q = p; while (q < s.size() && s[q] == L' ') ++q; if (q < s.size() && (wcschr(L"-._/", s[q]) || s[q] == a)) { ++q; while (q < s.size() && s[q] == L' ') ++q; p = q; return true; } return false; }; auto num = [&] { int v = 0; size_t q = p; while (q < s.size() && Dig(s[q]) && q - p < 3) v = v * 10 + (s[q++] - L'0'); bool ok = q > p && q - p < 3; p = q; return ok ? v : 0; };
            int yy = n == 4 ? two(i) * 100 + two(i + 2) : 2000 + two(i); if (sep(L'년')) { m = num(); if (m && sep(L'월')) { d = num(); if (d) { size_t q = p; while (q < s.size() && s[q] == L' ') ++q; if (q < s.size() && s[q] == L'일') p = q + 1; y = yy; e = p; } } } }
        if (y >= 1900 && y < 2100 && m >= 1 && m <= 12 && d >= 1 && d <= 31) { SYSTEMTIME t = {}; t.wYear = (WORD)y; t.wMonth = (WORD)m; t.wDay = (WORD)d; o += DateText(t, fmt); i = e; } else { o.append(s, i, j - i); i = j; }
    } return o;
}

// ---------------------------------------------------------------- 단계 하나를 이름 하나에
static wstr RxText(const wstr& s, const Step& t, const std::wregex& r, const wstr& to) { try { return std::regex_replace(s, r, to, t.n[0] == 1 ? std::regex_constants::format_first_only : std::regex_constants::format_default); } catch (const std::exception&) { return s; } }
static wstr Wild(const wstr& f) { wstr o; for (size_t i = 0; i < f.size(); ++i) { wchar_t c = f[i]; if (c == L'*') o += i + 1 == f.size() ? L".*" : L".*?"; else if (c == L'?') o += L'.'; else { if (wcschr(L"\\^$.|+()[]{}", c)) o += L'\\'; o += c; } } return o; }
static wstr Apply(const Step& t, wstr s, Work& w, long long no) {
    switch (t.op) {
    case OP_REPLACE: { auto a = Lines(t.t[0]), b = Lines(t.t[1]); for (size_t i = 0; i < a.size(); ++i) { if (a[i].empty()) continue; wstr to = Expand(i < b.size() ? b[i] : wstr(), w, no);
        if (t.n[2] && a[i].find_first_of(L"*?") != wstr::npos) { auto* r = (const std::wregex*)NameRegex(Wild(a[i]), t.n[1], nullptr); if (r) { wstr q; for (wchar_t c : to) { if (c == L'$') q += c; q += c; } s = RxText(s, t, *r, q); } } else s = Swap(s, Finds(s, a[i], t.n[1], t.n[0]), to); } return s; }
    case OP_REMOVE: {
        auto keep = [&](std::function<bool(wchar_t)> f) { wstr o; for (wchar_t c : s) if (!f(c)) o += c; return OneSpace(o); };
        switch (t.n[0]) {
        case RM_BRACKET: return CutSpans(s, Brackets(s, t.n[1]));
        case RM_TEXT: for (auto& l : Lines(t.t[0])) s = CutSpans(s, Finds(s, l, t.n[2], t.n[1])); return s;
        case RM_COPY: DropCopyMark(s); return s;
        case RM_DIGIT: return keep(Dig); case RM_SYMBOL: return keep([](wchar_t c) { return (c > 32 && c < 0x80 && !IsCharAlphaNumericW(c)) || (c >= 0x2010 && c < 0x2070) || (c >= 0x2190 && c < 0x2C00) || (c >= 0x3001 && c < 0x3030) || (c >= 0xFF01 && c < 0xFF10); });
        case RM_FRONT: return s.substr(Nth(s, t.n[1])); case RM_BACK: return s.substr(0, NthBack(s, t.n[1])); case RM_KEEP: return s.substr(0, Nth(s, t.n[1]));
        case RM_AT: { size_t a = Nth(s, std::max(1, t.n[1]) - 1), b = a + Nth(s.substr(a), t.n[2]); return s.erase(a, b - a); }
        case RM_BEFORE: case RM_AFTER: { auto v = Finds(s, t.t[0], false, t.n[3] ? 2 : 1); if (v.empty()) return s; bool in = t.n[2]; return t.n[0] == RM_BEFORE ? Trim(s.substr(in ? v[0].b : v[0].a)) : Trim(s.substr(0, in ? v[0].a : v[0].b)); }
        case RM_BETWEEN: { if (t.t[0].empty() || t.t[1].empty()) return s; for (size_t at = 0;;) { wstr low = LowerText(s); size_t a = low.find(LowerText(t.t[0]), at); if (a == wstr::npos) break; size_t b = low.find(LowerText(t.t[1]), a + t.t[0].size()); if (b == wstr::npos) break; if (t.n[2]) { s = CutSpans(s, {{a, b + t.t[1].size()}}); at = a ? a - 1 : 0; } else { s.erase(a + t.t[0].size(), b - a - t.t[0].size()); at = a + t.t[0].size() + t.t[1].size(); } } return s; }
        case RM_HANGUL: return keep(Hangul); case RM_LATIN: return keep([](wchar_t c) { return (c | 32) >= L'a' && (c | 32) <= L'z'; }); case RM_HAN: return keep(Han); case RM_KANA: return keep([](wchar_t c) { return c >= 0x3041 && c < 0x3100; }); case RM_ALL: return L""; case RM_ONLYNUM: { wstr o; for (auto& v : Numbers(s)) o += (o.empty() ? L"" : L" ") + s.substr(v.a, v.b - v.a); return o; }
        } return s; }
    case OP_INSERT: { wstr x = Expand(t.t[0], w, no); if (t.n[0] == 0) return x + s; if (t.n[0] == 1) return s + x; if (t.n[0] == 2) { size_t i = Nth(s, t.n[1]); return s.substr(0, i) + x + s.substr(i); } auto v = Finds(s, t.t[1], false, 1); if (v.empty()) return s; return s.insert(t.n[0] == 3 ? v[0].a : v[0].b, x); }
    case OP_SHIFT: { Span q = {0, 0}; if (t.n[0] <= 1) { auto v = Brackets(s, 0); if (v.empty()) return s; q = t.n[0] ? v.back() : v[0]; } else if (t.n[0] == 2) { auto v = Finds(s, t.t[0], false, 1); if (v.empty()) return s; q = v[0]; } else if (t.n[0] == 3) q = {0, Nth(s, t.n[1])}; else q = {NthBack(s, t.n[1]), s.size()};
        wstr x = Trim(s.substr(q.a, q.b - q.a)), r = Trim(CutSpans(s, {q})); if (x.empty() || r.empty()) return s; return t.n[2] ? r + t.t[1] + x : x + t.t[1] + r; }
    case OP_CASE: { if (s.empty()) return s; if (t.n[0] == 4) { wstr o; for (wchar_t c : s) o += c == 0x3000 ? L' ' : c >= 0xFF01 && c <= 0xFF5E && !wcschr(L"\\/:*?\"<>|", (wchar_t)(c - 0xFEE0)) ? (wchar_t)(c - 0xFEE0) : c; return o; } if (t.n[0] == 5) return SimplifyText(s); if (t.n[0] == 6) { int z = NormalizeString(NormalizationD, s.data(), (int)s.size(), nullptr, 0); if (z <= 0) return s; wstr d(z, 0), o; z = NormalizeString(NormalizationD, s.data(), (int)s.size(), &d[0], z); if (z <= 0) return s; d.resize(z); for (wchar_t c : d) if (c < 0x300 || c >= 0x370) o += c; return Nfc(o); } if (t.n[0] == 1) { CharUpperBuffW(&s[0], (DWORD)s.size()); return s; } s = LowerText(s); if (t.n[0] == 0) return s;
        bool st = true; for (auto& c : s) { if (IsCharAlphaNumericW(c)) { if (st) CharUpperBuffW(&c, 1); st = false; } else if (t.n[0] == 2 && c != L'\'') st = true; } return s; }
    case OP_TIDY: { for (auto& c : s) if ((t.n[0] && c == L'_') || (t.n[1] && c == L'.')) c = L' '; if (t.n[2]) s = OneSpace(s); if (t.n[3]) { wstr o; for (wchar_t c : s) if (c != L' ') o += c; else if (t.n[3] == 1) o += L'_'; else if (t.n[3] == 2) o += L'-'; s = o; } return s; }
    case OP_NUMBER: { wstr x = Count((long long)t.n[0] + (no - 1) * t.n[1], std::min(t.n[2], 12), t.n[5]); return t.n[3] == 0 ? x + t.t[0] + s : t.n[3] == 1 ? s + t.t[0] + x : x; }
    case OP_PAD: { auto v = Numbers(s); if (v.empty()) return s; if (t.n[2] == 1) v.resize(1); if (t.n[2] == 2) v.erase(v.begin(), v.end() - 1); for (size_t k = v.size(); k-- > 0;) { if (v[k].b - v[k].a > 15) continue; long long x = _wcstoi64(s.substr(v[k].a, v[k].b - v[k].a).c_str(), nullptr, 10) + t.n[1]; int wd = t.n[0] ? t.n[0] : (int)(v[k].b - v[k].a); s.replace(v[k].a, v[k].b - v[k].a, Pad(std::max(0ll, x), std::min(wd, 12))); } return s; }
    case OP_EPISODE: { wstr was = s; bool done = t.n[2] && !HyphenDone(s, t.n[2]) && CutDone(s); Epi e = FindEpi(s); if (e.from >= 0 && !e.range && AllOf(Trim(s.substr(0, e.a)))) { if (done && t.n[2] == 1) s = s.substr(0, e.b) + L" 완" + (e.b < s.size() ? L" " + Trim(s.substr(e.b)) : wstr()); return s; } auto wide = [&](const wstr& u) { return !t.n[4] || u.empty() || !wcschr(L"권巻集부", u[0]) ? t.n[0] : std::min(t.n[0], u[0] == L'부' ? 1 : t.n[4] == 1 ? 2 : 1); }; if (e.from >= 0) { int wd = wide(e.unit); wstr u = t.n[1] && (e.unit.empty() || wcschr(L"화장회話章回话", e.unit[0])) ? L"" : e.unit, x = Pad(e.from, wd); if (e.range) x += (t.t[0].empty() ? L"-" : t.t[0]) + Pad(e.to, wd); x += u; if (done && t.n[2] == 1) { x += L" 완"; done = false; } if (e.a > 0 && s[e.a - 1] != L' ' && !wcschr(L"_-([.", s[e.a - 1]) && s[e.a - 1] >= 0x80) x = L" " + x; if (e.b < s.size() && !wcschr(L" _-)].,", s[e.b])) x += L" "; s.replace(e.a, e.b - e.a, x); for (size_t at = e.a; e.range;) { wstr h = s.substr(0, at); Epi q = FindEpi(h); if (!q.range) break; wd = wide(q.unit); wstr y = Pad(q.from, wd) + (t.t[0].empty() ? L"-" : t.t[0]) + Pad(q.to, wd) + (t.n[1] && (q.unit.empty() || wcschr(L"화장회話章回话", q.unit[0])) ? L"" : q.unit); s.replace(q.a, q.b - q.a, y); at = q.a; } }  // 본편 1-200 외전 1-12 처럼 여럿이면 앞의 것도
        if (Trim(s).empty()) return was; if (done && t.n[2] == 1) s = Trim(s) + L" 완"; return s; }
    case OP_TAIL: { static const wchar_t* const k[] = {L"", L"_검", L"_完_검", L"_19禁_검", L""}; int c = std::max(0, std::min(5, t.n[0])); return c == 0 ? s : Tail(s, c == 5 ? Expand(t.t[0], w, no) : wstr(k[c]), t.n[2] != 0); }
    case OP_DATE: return FixDates(s, t.t[0].empty() ? L"YYYY-MM-DD" : t.t[0], t.n[0]);
    case OP_TEMPLATE: return t.t[0].empty() ? s : Expand(t.t[0], w, no);
    case OP_SPLIT: { if (t.t[0].empty() || t.t[1].empty()) return s; std::vector<wstr> p; size_t i = 0; for (;;) { size_t e = s.find(t.t[0], i); if (e == wstr::npos) { p.push_back(Trim(s.substr(i))); break; } p.push_back(Trim(s.substr(i, e - i))); i = e + t.t[0].size(); } if (p.size() < 2) return s;
        wstr o; for (size_t i = 0; i < t.t[1].size();) { const wstr& q = t.t[1]; if (q[i] == L'{' && i + 1 < q.size() && Dig(q[i + 1])) { size_t e = q.find(L'}', i); if (e != wstr::npos) { size_t k = (size_t)_wtoi(q.c_str() + i + 1); if (!k || k > p.size()) return s; o += p[k - 1]; if (q[e - 1] == L'+') for (size_t z = k; z < p.size(); ++z) o += t.t[0] + p[z]; i = e + 1; continue; } } if (q[i] == L'{') { size_t e = q.find(L'}', i); if (e != wstr::npos) { o += Expand(q.substr(i, e - i + 1), w, no); i = e + 1; continue; } } o += q[i++]; } return o; }
    case OP_FIX: { if (t.n[0]) s = Nfc(s); if (t.n[1]) s = Entity(Percent(s)); if (t.n[2]) s = Mojibake(s); if (t.n[3]) { s = Forbid(s); while (!s.empty() && (s.back() == L' ' || s.back() == L'.')) s.pop_back(); s = Trim(s); if (!s.empty() && OddPath(s)) s = L"_" + s; } return s; }
    case OP_REGEX: { if (t.t[0].empty()) return s; auto* r = (const std::wregex*)NameRegex(t.t[0], t.n[1], nullptr); if (!r) return s; std::vector<wstr> v; wstr o = RxText(s, t, *r, Expand(t.t[1], w, no, &v)); if (v.empty()) return o; wstr z; for (wchar_t c : o) if (c >= 0xFDD0 && (size_t)(c - 0xFDD0) < v.size()) z += v[c - 0xFDD0]; else z += c; return z; }
    } return s;
}

// ---------------------------------------------------------------- 여러 파일을 함께 보는 단계
static void DoList(const Step& t, std::vector<Work>& w, const std::vector<int>& v) {
    auto l = Lines(t.t[0]); if (l.empty()) return; auto put = [](Work& x, wstr n) { n = Trim(n); wstr e = L"." + LowerText(x.e); if (!x.e.empty() && n.size() > e.size() && LowerText(n).compare(n.size() - e.size(), e.size(), e) == 0) n.resize(n.size() - e.size()); if (n.empty()) x.bad = L"목록의 줄이 비어 있음"; else x.s = n; };
    if (!t.n[0]) { for (size_t k = 0; k < v.size(); ++k) { if (k < l.size()) put(w[v[k]], l[k]); else w[v[k]].bad = L"목록의 줄이 모자람"; } return; }
    std::unordered_map<wstr, wstr> m; for (auto& x : l) { size_t c = x.find(L'\t'); size_t n = 1; if (c == wstr::npos) { c = x.find(L"→"); } if (c == wstr::npos) c = x.find(L'|'); if (c == wstr::npos) c = x.find(L','); if (c != wstr::npos) m[LowerText(Trim(x.substr(0, c)))] = x.substr(c + n); }
    for (int i : v) { auto a = m.find(LowerText(w[i].full())); if (a == m.end()) a = m.find(LowerText(w[i].s)); if (a != m.end()) put(w[i], a->second); }
}
static void DoMatch(const Step& t, std::vector<Work>& w, const std::vector<int>& v) {
    static const wchar_t kSub[] = L"srt smi ass ssa sub vtt idx", kVid[] = L"mp4 mkv avi mov wmv ts m2ts webm flv m4v mpg mpeg"; wstr a = t.n[0] == 0 ? kSub : t.n[0] == 1 ? kVid : t.t[0], b = t.n[0] == 0 ? kVid : t.n[0] == 1 ? kSub : t.t[1];
    auto has = [](const wstr& l, const wstr& e) { wstr q = L" "; for (wchar_t c : l) q += wcschr(L",;.*|", c) ? L' ' : c; return !e.empty() && (LowerText(q) + L" ").find(L" " + LowerText(e) + L" ") != wstr::npos; }; std::vector<char> can(w.size(), 0); for (int i : v) can[i] = 1;
    std::map<wstr, std::pair<std::vector<int>, std::vector<int>>> g; for (int i = 0; i < (int)w.size(); ++i) { if (w[i].f->isDir) continue; auto& q = g[LowerText(w[i].f->dir)]; if (has(a, w[i].e)) { if (can[i]) q.first.push_back(i); } else if (has(b, w[i].e)) q.second.push_back(i); }
    // 파일마다 달라지는 숫자 자리를 찾음 (앞에서 k번째 또는 뒤에서 k번째)
    auto nums = [&](const std::vector<int>& x) { std::vector<std::vector<long long>> n; size_t most = 0; for (int i : x) { std::vector<long long> r; wstr nm = w[i].s; for (auto& s : Numbers(nm)) if (s.b - s.a < 10) r.push_back(_wcstoi64(nm.substr(s.a, s.b - s.a).c_str(), nullptr, 10)); most = std::max(most, r.size()); n.push_back(r); } std::vector<long long> o; if (x.size() < 2) return o;
        for (int back = 0; back < 2; ++back) for (size_t k = 0; k < most; ++k) { std::unordered_set<long long> s; std::vector<long long> r; for (auto& q : n) { if (q.size() <= k) break; long long y = back ? q[q.size() - 1 - k] : q[k]; if (!s.insert(y).second) break; r.push_back(y); } if (r.size() == n.size()) return r; } return o; };
    static const wchar_t kLang[] = L"ko kor kr en eng ja jp jpn zh chs cht chi forced sdh default"; auto tail = [&](int i) { size_t cut = w[i].s.size(); for (;;) { size_t d = w[i].s.substr(0, cut).find_last_of(L'.'); if (d == wstr::npos || !d || !has(kLang, w[i].s.substr(d + 1, cut - d - 1))) break; cut = d; } return cut; };  // 끝의 .ko .en 같은 말 표시가 시작하는 자리
    auto cmp = [&](int p, int q) { return CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE | 8 /*숫자 차례로*/, w[p].s.c_str(), -1, w[q].s.c_str(), -1) == CSTR_LESS_THAN; };
    auto numsOf = [&](int i) { std::vector<long long> r; wstr n = w[i].s.substr(0, tail(i)); for (auto& s : Numbers(n)) if (s.b - s.a < 10) r.push_back(_wcstoi64(n.substr(s.a, s.b - s.a).c_str(), nullptr, 10)); return r; };
    for (auto& z : g) {
        std::vector<std::vector<int>> side[2]; for (int k = 0; k < 2; ++k) { auto v2 = k ? z.second.second : z.second.first; std::stable_sort(v2.begin(), v2.end(), cmp); std::unordered_map<wstr, size_t> at; for (int i : v2) { wstr key = LowerText(w[i].s.substr(0, tail(i))); auto a2 = at.find(key); if (a2 == at.end()) { at[key] = side[k].size(); side[k].push_back({i}); } else side[k][a2->second].push_back(i); } }
        auto &x = side[0], &y = side[1]; if (x.empty()) continue; std::vector<int> to(x.size(), -1), hx, hy; for (auto& q : x) hx.push_back(q[0]); for (auto& q : y) hy.push_back(q[0]);
        if (x.size() == 1 && y.size() == 1) to[0] = 0; else if (t.n[1]) { if (x.size() == y.size()) for (size_t i = 0; i < x.size(); ++i) to[i] = (int)i; }
        else { auto p = nums(hx), q = nums(hy); if (x.size() == 1) { int hit = -1, c = 0; for (size_t j = 0; j < q.size(); ++j) for (long long n : numsOf(hx[0])) if (n == q[j]) { hit = (int)j; ++c; break; } if (c == 1) to[0] = hit; } else if (y.size() == 1) { int hit = -1, c = 0; for (size_t i = 0; i < p.size(); ++i) for (long long n : numsOf(hy[0])) if (n == p[i]) { hit = (int)i; ++c; break; } if (c == 1) to[hit] = 0; } else for (size_t i = 0; i < p.size(); ++i) for (size_t j = 0; j < q.size(); ++j) if (p[i] == q[j]) to[i] = (int)j; }
        std::vector<wstr> base; for (int i : hy) base.push_back(w[i].s.substr(0, tail(i))); for (size_t i = 0; i < x.size(); ++i) for (int f : x[i]) { if (to[i] < 0) w[f].bad = y.empty() ? L"같은 폴더에 짝 파일이 없음" : L"짝을 찾지 못함"; else w[f].s = base[to[i]] + w[f].s.substr(tail(f)); }
    }
}

// ---------------------------------------------------------------- 전체
int NeedMeta(const std::vector<Step>& v) {
    int m = 0; for (auto& s : v) { if (!s.on) continue; if (s.op == OP_EXT && s.n[0] == 5) m |= META_EXT; if (s.op == OP_NOVEL) m |= META_EPI; if ((s.op == OP_EPISODE || s.op == OP_TAIL) && s.n[3]) m |= s.n[3] == 2 ? META_EPI | META_EPIALL : META_EPI; for (auto& t : s.t) { if (t.find(L"{찍은날") != wstr::npos) m |= META_SHOT; if (t.find(L"{가로") != wstr::npos || t.find(L"{세로") != wstr::npos) m |= META_SIZE; if (t.find(L"{카메라") != wstr::npos) m |= META_CAM; if (t.find(L"{가수") != wstr::npos || t.find(L"{곡명") != wstr::npos || t.find(L"{앨범") != wstr::npos || t.find(L"{트랙") != wstr::npos) m |= META_MUSIC; } } return m;
}
void MakeNames(std::vector<NameFile>& f, const std::vector<Step>& steps, const DirNames& all, int clash) {
    std::vector<Work> w(f.size()); for (size_t i = 0; i < f.size(); ++i) { w[i].f = &f[i]; w[i].total = f.size(); wstr n = Nfc(f[i].name); if (f[i].hand && f[i].on) n = f[i].handName; Split(n, f[i].isDir, w[i].s, w[i].e); w[i].skip = !f[i].on || f[i].hand; }
    for (auto& t : steps) {
        wstr why; if (!t.on || !StepOk(t, why)) continue; std::vector<int> v; for (size_t i = 0; i < w.size(); ++i) if (!w[i].skip && w[i].bad.empty() && CondOk(t, w[i])) v.push_back((int)i);
        if (t.op == OP_LIST) { DoList(t, w, v); continue; } if (t.op == OP_MATCH) { DoMatch(t, w, v); continue; }
        if (t.op == OP_NOVEL) { for (int i : v) if (!w[i].f->isDir) w[i].s = FillEpi(w[i].s, 1, w[i], L" "); v.erase(std::remove_if(v.begin(), v.end(), [&](int i) { return !w[i].bad.empty(); }), v.end()); DoFormat(t, w, v); continue; }
        if ((t.op == OP_EPISODE || t.op == OP_TAIL) && t.n[3] && t.scope != 1) for (int i : v) if (!w[i].f->isDir) w[i].s = FillEpi(w[i].s, t.n[3], w[i], t.op == OP_TAIL && w[i].s.find(L' ') == wstr::npos ? L"_" : L" ");
        Step q = t; std::unordered_map<wstr, int> wide; if (t.op == OP_EPISODE && !t.n[0]) for (int i : v) { Epi e = FindEpi(w[i].s); if (e.from >= 0) { int& x = wide[w[i].f->dir]; x = std::max({x, 2, (int)std::to_wstring(e.to).size()}); } }  // 자동: 같은 폴더에서 가장 긴 회차에 맞춤
        std::unordered_map<wstr, long long> cnt, pair; long long no = 0; bool twin = (t.op == OP_NUMBER || t.op == OP_TEMPLATE) && t.n[6], each = (t.op == OP_NUMBER || t.op == OP_TEMPLATE) && t.n[4];
        for (int i : v) {
            Work& x = w[i]; x.fall = t.op == OP_TEMPLATE && t.n[7]; long long k; wstr key; if (twin) { wstr a, b; Split(x.f->name, x.f->isDir, a, b); key = LowerText(x.f->dir + L"\\" + a); } auto had = pair.find(key); if (twin && had != pair.end()) k = had->second; else { k = each ? ++cnt[x.f->dir] : ++no; if (twin) pair[key] = k; } /* 이름이 같고 확장자만 다른 파일은 같은 번호 */ if (t.op == OP_EPISODE && !t.n[0]) { auto z = wide.find(x.f->dir); q.n[0] = z == wide.end() ? 2 : z->second; }
            if (t.op == OP_EXT) { if (x.f->isDir) continue; wstr e = Trim(t.t[0]); while (!e.empty() && e[0] == L'.') e = e.substr(1); switch (t.n[0]) { case 0: x.e = LowerText(x.e); break; case 1: if (!x.e.empty()) CharUpperBuffW(&x.e[0], (DWORD)x.e.size()); break; case 2: if (!e.empty()) x.e = e; break; case 3: if (!e.empty()) { x.s = x.full(); x.e = e; } break; case 4: x.e.clear(); break; case 5: if (x.f->meta && !x.f->meta->ext.empty()) x.e = x.f->meta->ext; break; } continue; }
            if (t.scope == 0 || x.f->isDir) x.s = Apply(q, x.s, x, k); else if (t.scope == 1) { if (!x.e.empty()) x.e = Apply(q, x.e, x, k); } else { wstr n = Apply(q, x.full(), x, k); Split(n, false, x.s, x.e); }
        }
    }
    std::unordered_map<wstr, std::vector<int>> by; for (size_t i = 0; i < f.size(); ++i) by[LowerText(f[i].dir)].push_back((int)i);
    for (auto& g : by) {
        std::unordered_set<wstr> used; auto a = all.find(g.first); if (a != all.end()) used = a->second; std::vector<int> go;
        for (int i : g.second) {
            NameFile& x = f[i]; x.msg.clear(); x.out = x.name; if (!x.on) x.who.clear(); if (!x.on) { x.st = NS_OFF; continue; } x.st = NS_SAME; if (!w[i].bad.empty()) { x.st = NS_BAD; x.msg = w[i].bad; continue; }
            wstr n = w[i].s.empty() && !w[i].e.empty() ? wstr() : w[i].full(); bool fix = x.hand; for (auto& t : steps) fix |= t.on && t.op == OP_FIX && t.n[0]; if (n == x.name || (!fix && n == Nfc(x.name))) continue; wstr b = BadName(n); if (!b.empty()) { x.st = NS_BAD; x.msg = b; if (!n.empty()) x.out = n; continue; } x.out = n; x.st = NS_CHANGE; go.push_back(i);
        }
        if (clash == 2) for (bool again = true; again;) {  // 겹치는 것은 그대로 두고, 그 때문에 새로 겹치는 것이 없을 때까지 봄
            again = false; auto u = used; for (int i : go) u.erase(LowerText(f[i].name)); std::vector<int> ok; for (int i : go) { if (u.insert(LowerText(f[i].out)).second) { ok.push_back(i); continue; } f[i].st = NS_BAD; f[i].msg = L"같은 이름이 이미 있음"; again = true; } go = ok;
        }
        for (int i : go) used.erase(LowerText(f[i].name));  // 비워질 이름은 다른 파일이 쓸 수 있음
        for (int i : go) {
            NameFile& x = f[i]; if (used.insert(LowerText(x.out)).second) continue; wstr s, e; Split(x.out, x.isDir, s, e); wstr n; int k = 2; do { n = s + (clash == 1 ? L"_" + std::to_wstring(k) : L" (" + std::to_wstring(k) + L")") + (e.empty() ? L"" : L"." + e); ++k; } while (used.count(LowerText(n))); used.insert(LowerText(n));
            if (n == x.name) { x.out = x.name; x.st = NS_SAME; continue; } x.out = n; x.st = n.size() > 255 ? NS_BAD : NS_NUMBER; x.msg = n.size() > 255 ? L"이름이 너무 김 (255자까지)" : L"이름이 겹쳐 번호를 붙임"; if (x.st == NS_NUMBER) { wstr z; for (auto& q : LostText(x.name, x.out)) AddTo(z, x.name.substr(q.first, q.second - q.first), L", "); if (!z.empty()) x.msg += L" · 없어지는 글자가 있어 다른 작품일 수 있음: " + z; }
        }
    }
}

// ---------------------------------------------------------------- 단계 만들기·설명·저장
Step NewStep(int op) {
    Step s; s.op = op; switch (op) { case OP_SHIFT: s.n[2] = 1; s.n[1] = 1; s.t[1] = L" "; break; case OP_REMOVE: s.n[0] = RM_TEXT; break; case OP_TIDY: s.n[0] = 1; s.n[2] = 1; break; case OP_NUMBER: s.n[0] = 1; s.n[1] = 1; s.n[2] = 3; s.n[3] = 1; s.t[0] = L" "; break; case OP_PAD: s.n[0] = 3; s.n[2] = 2; break;
    case OP_EPISODE: s.n[1] = 1; s.n[2] = 1; s.t[0] = L"-"; break; case OP_TAIL: s.n[0] = s.n[2] = s.n[3] = 1; break; case OP_DATE: s.t[0] = L"YYYY-MM-DD"; break; case OP_TEMPLATE: s.t[0] = L"{폴더} {번호:3}"; break; case OP_SPLIT: s.t[0] = L" - "; s.t[1] = L"{2} - {1}"; break; case OP_FIX: s.n[0] = s.n[1] = s.n[2] = s.n[3] = 1; s.scope = 2; break; } return s;
}
const wchar_t kNovelExt[] = L"txt, epub, zip, 7z, rar, cbz, cbr, pdf, hwp, hwpx, docx, doc, odt, rtf, mobi, azw, azw3, fb2, md, cap";
std::vector<Step> NovelSteps() {
    std::vector<Step> v; for (int o : {OP_FIX, OP_REGEX, OP_REMOVE, OP_TIDY, OP_EPISODE, OP_REMOVE, OP_TIDY}) { Step s = NewStep(o); s.condK = CK_EXT; s.condT = kNovelExt; if (o == OP_REMOVE) { s.n[0] = v.size() < 4 ? RM_COPY : RM_BRACKET; if (s.n[0] == RM_BRACKET) s.n[1] = 6; } if (o == OP_EPISODE) { s.n[0] = 3; s.n[3] = 1; s.n[4] = 1; } if (o == OP_REGEX) s.t[0] = L"\\s*@[^\\s_]+"; v.push_back(s); }  // @닉네임을 먼저 지워야 그 앞의 (1)이 끝에 와서 복사본 표시로 보임
    return v;
}
bool StepOk(const Step& s, wstr& why) { if (s.op == OP_REGEX && !s.t[0].empty() && !NameRegex(s.t[0], s.n[1], &why)) return false; if (s.op == OP_NOVEL && NovelForm(s).find(L"{작품}") == wstr::npos) { why = L"형식에 {작품}이 있어야 합니다."; return false; } return true; }
static wstr Q(const wstr& s) { if (s.empty()) return L"(없음)"; wstr o; for (wchar_t c : s) o += c == L'\r' ? L' ' : c == L'\n' ? L',' : c; if (o.size() > 24) o = o.substr(0, 24) + L"…"; return L"'" + o + L"'"; }
wstr StepText(const Step& s) {
    wstr r; auto N = [](int n) { return std::to_wstring(n); };
    switch (s.op) {
    case OP_REPLACE: { auto a = Lines(s.t[0]), b = Lines(s.t[1]); r = a.empty() ? L"찾을 글자를 적으세요" : Q(a[0]) + L" → " + Q(b.empty() ? wstr() : b[0]) + (a.size() > 1 ? L" 외 " + N((int)a.size() - 1) + L"개" : L""); break; }
    case OP_REMOVE: { static const wchar_t* const k[] = {L"괄호와 그 속 글자", L"", L"복사본 표시: (1), - 복사본", L"숫자 모두", L"기호 모두", L"", L"", L"", L"", L"", L"", L"한글 모두", L"영문 모두", L"한자 모두", L"가나 모두", L"", L"이름 전체", L"숫자만 남김"}; int m = s.n[0]; r = m == RM_TEXT ? (s.t[0].empty() ? L"지울 글자를 적으세요" : Q(s.t[0])) : m == RM_FRONT ? L"앞에서 " + N(s.n[1]) + L"글자" : m == RM_BACK ? L"뒤에서 " + N(s.n[1]) + L"글자" : m == RM_AT ? N(s.n[1]) + L"번째부터 " + N(s.n[2]) + L"글자" : m == RM_BEFORE ? Q(s.t[0]) + L" 앞쪽 모두" : m == RM_AFTER ? Q(s.t[0]) + L" 뒤쪽 모두" : m == RM_BETWEEN ? Q(s.t[0]) + L"와 " + Q(s.t[1]) + L" 사이" : m == RM_KEEP ? L"앞 " + N(s.n[1]) + L"글자만 남김" : m >= 0 && m <= RM_ONLYNUM ? k[m] : L""; break; }
    case OP_INSERT: r = s.t[0].empty() ? L"넣을 글자를 적으세요" : Q(s.t[0]) + (s.n[0] == 0 ? L" 맨 앞에" : s.n[0] == 1 ? L" 맨 뒤에" : s.n[0] == 2 ? L" " + N(s.n[1]) + L"번째 글자 뒤에" : L" " + Q(s.t[1]) + (s.n[0] == 3 ? L" 앞에" : L" 뒤에")); break;
    case OP_SHIFT: r = (s.n[0] == 0 ? wstr(L"첫 괄호 묶음") : s.n[0] == 1 ? L"마지막 괄호 묶음" : s.n[0] == 2 ? Q(s.t[0]) : (s.n[0] == 3 ? L"앞 " : L"뒤 ") + N(s.n[1]) + L"글자") + (s.n[2] ? L" → 맨 뒤로" : L" → 맨 앞으로"); break;
    case OP_CASE: { static const wchar_t* const k[] = {L"모두 소문자", L"모두 대문자", L"낱말마다 첫 글자 대문자", L"첫 글자만 대문자", L"전각 → 반각 (ＡＢ１ → AB1)", L"번체 → 간체", L"악센트 없앰 (é → e)"}; r = k[std::max(0, std::min(6, s.n[0]))]; break; }
    case OP_TIDY: { if (s.n[0]) r = L"밑줄→빈칸"; if (s.n[1]) r += wstr(r.empty() ? L"" : L", ") + L"점→빈칸"; if (s.n[2]) r += wstr(r.empty() ? L"" : L", ") + L"겹친 빈칸 정리"; if (s.n[3]) r += wstr(r.empty() ? L"" : L", ") + (s.n[3] == 1 ? L"빈칸→밑줄" : s.n[3] == 2 ? L"빈칸→붙임표" : L"빈칸 없앰"); break; }
    case OP_NUMBER: r = Count(s.n[0], s.n[2], s.n[5]) + L"부터 " + (s.n[3] == 0 ? L"맨 앞에" : s.n[3] == 1 ? L"맨 뒤에" : L"이름 대신") + (s.n[4] ? L" · 폴더마다 새로" : L""); break;
    case OP_PAD: r = wstr(s.n[2] == 0 ? L"모든 숫자" : s.n[2] == 1 ? L"첫 숫자" : L"마지막 숫자") + (s.n[0] == 1 ? L" 앞의 0 없앰" : s.n[0] ? L" " + N(s.n[0]) + L"자리로" : L"") + (s.n[1] ? (s.n[1] > 0 ? L", +" : L", ") + N(s.n[1]) : L""); break;
    case OP_EPISODE: r = wstr(L"1" + (s.t[0].empty() ? wstr(L"-") : s.t[0]) + L"44 → ") + Pad(1, s.n[0] ? s.n[0] : 2) + (s.t[0].empty() ? L"-" : s.t[0]) + Pad(44, s.n[0] ? s.n[0] : 2) + (s.n[2] == 1 ? L" · 완결은 '완'으로" : s.n[2] == 2 ? L" · 완결 표시 없앰" : L""); break;
    case OP_TAIL: { static const wchar_t* const k[] = {L"꼬리글은 그대로", L"_검", L"_完_검", L"_19禁_검", L"꼬리글 없앰"}; r = s.n[0] == 5 ? (s.t[0].empty() ? wstr(L"꼬리글을 적으세요") : Q(s.t[0])) : wstr(k[std::max(0, std::min(4, s.n[0]))]); if (s.n[3]) r += s.n[3] == 2 ? L" · 회차는 본문대로" : L" · 1-00은 본문에서"; break; }
    case OP_DATE: r = L"20261224, 2026.12.24 → " + (s.t[0].empty() ? wstr(L"YYYY-MM-DD") : s.t[0]); break;
    case OP_TEMPLATE: r = Q(s.t[0]); break; case OP_SPLIT: r = Q(s.t[0]) + L" 기준으로 나눠 " + Q(s.t[1]); break;
    case OP_LIST: r = s.t[0].empty() ? L"이름 목록을 붙여넣으세요" : L"목록 " + N((int)Lines(s.t[0]).size()) + L"줄" + (s.n[0] ? L" · 옛 이름으로 찾기" : L" · 차례대로"); break;
    case OP_MATCH: r = s.n[0] == 0 ? L"자막 이름을 영상에 맞춤" : s.n[0] == 1 ? L"영상 이름을 자막에 맞춤" : Q(s.t[0]) + L"을 " + Q(s.t[1]) + L"에 맞춤"; break;
    case OP_FIX: r = L"풀린 자모, %EA%B0%80, 깨진 한글, 금지 글자"; break;
    case OP_EXT: { static const wchar_t* const k[] = {L"소문자로", L"대문자로", L"", L"", L"없앰", L"실제 형식에 맞춤"}; r = s.n[0] == 2 ? Q(s.t[0]) + L"(으)로 바꿈" : s.n[0] == 3 ? Q(s.t[0]) + L"을 끝에 붙임" : k[std::max(0, std::min(5, s.n[0]))]; break; }
    case OP_NOVEL: r = NovelForm(s); break;
    case OP_REGEX: r = s.t[0].empty() ? L"찾을 규칙을 적으세요" : Q(s.t[0]) + L" → " + Q(s.t[1]); break;
    }
    if (s.condK && !s.condT.empty()) r += L" · 조건 있음"; return r;
}
std::string PackStep(const Step& s) {  // 한 줄로: 숫자들, 글자들(탭·줄바꿈은 바꿔 적음)
    wstr o = std::to_wstring(s.op) + L"\t" + std::to_wstring((int)s.on) + L"\t" + std::to_wstring(s.scope) + L"\t" + std::to_wstring(s.condK); for (int n : s.n) o += L"\t" + std::to_wstring(n); auto E = [](const wstr& t) { wstr r; for (wchar_t c : t) { if (c == L'\\') r += L"\\\\"; else if (c == L'\t') r += L"\\t"; else if (c == L'\n') r += L"\\n"; else if (c != L'\r') r += c; } return r; };
    o += L"\t" + E(s.t[0]) + L"\t" + E(s.t[1]) + L"\t" + E(s.condT); int z = WideCharToMultiByte(CP_UTF8, 0, o.data(), (int)o.size(), nullptr, 0, nullptr, nullptr); std::string b(z, 0); WideCharToMultiByte(CP_UTF8, 0, o.data(), (int)o.size(), &b[0], z, nullptr, nullptr); return b;
}
bool UnpackStep(const std::string& l, Step& s) {
    int z = MultiByteToWideChar(CP_UTF8, 0, l.data(), (int)l.size(), nullptr, 0); if (z <= 0) return false; wstr w(z, 0); MultiByteToWideChar(CP_UTF8, 0, l.data(), (int)l.size(), &w[0], z); std::vector<wstr> v; size_t i = 0; while (i <= w.size()) { size_t e = w.find(L'\t', i); if (e == wstr::npos) e = w.size(); v.push_back(w.substr(i, e - i)); i = e + 1; } if (v.size() != 15) return false;
    s = Step(); s.op = _wtoi(v[0].c_str()); if (s.op < 0 || s.op >= OP_N) return false; s.on = v[1] != L"0"; s.scope = std::max(0, std::min(2, _wtoi(v[2].c_str()))); s.condK = std::max(0, std::min(5, _wtoi(v[3].c_str()))); for (int k = 0; k < 8; ++k) s.n[k] = std::max(-1000000, std::min(1000000000, _wtoi(v[4 + k].c_str())));
    auto D = [](const wstr& t) { wstr r; for (size_t k = 0; k < t.size(); ++k) { if (t[k] == L'\\' && k + 1 < t.size()) { ++k; if (t[k] == L'n') r += L"\r\n"; else r += t[k] == L't' ? L'\t' : t[k]; } else r += t[k]; } return r; }; s.t[0] = D(v[12]); s.t[1] = D(v[13]); s.condT = D(v[14]); return true;
}
