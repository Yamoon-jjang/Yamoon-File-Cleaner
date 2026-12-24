// 야문 파일 정리기 - 화면 (Win32, 한 창에 직접 그림)
#include "scan.h"
#include <windowsx.h>
#include <commctrl.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
namespace G = Gdiplus;
static const wchar_t kApp[] = L"야문 파일 정리기", kVersion[] = L"1.0", kIniName[] = L"YamoonFileCleaner.ini";

// ---------------------------------------------------------------- 색 (야문 클린리더와 같은 세 벌)
struct Skin { COLORREF bg, pane, paper, line, edge, ink, sub, faint, ac, acHover, on, sel, strip, ok, warn, dis, disText, head[4], src, dst, bar; };
static const Skin kSkins[3] = {
    {RGB(236, 239, 248), RGB(247, 249, 253), RGB(255, 255, 255), RGB(203, 210, 224), RGB(140, 150, 169), RGB(27, 33, 48), RGB(86, 96, 118), RGB(94, 104, 124), RGB(46, 98, 196), RGB(38, 84, 172), RGB(255, 255, 255),
     RGB(220, 231, 250), RGB(233, 237, 246), RGB(30, 122, 82), RGB(166, 92, 8), RGB(214, 221, 235), RGB(96, 108, 134), {RGB(208, 224, 255), RGB(213, 238, 223), RGB(228, 219, 255), RGB(249, 230, 205)}, RGB(224, 233, 250), RGB(223, 242, 232), RGB(61, 84, 134)},
    {RGB(241, 235, 221), RGB(249, 245, 234), RGB(255, 253, 246), RGB(217, 207, 184), RGB(156, 143, 115), RGB(43, 36, 24), RGB(106, 94, 72), RGB(112, 100, 78), RGB(138, 90, 22), RGB(118, 76, 16), RGB(255, 255, 255),
     RGB(239, 226, 194), RGB(239, 231, 211), RGB(30, 122, 82), RGB(168, 72, 20), RGB(226, 217, 196), RGB(118, 106, 84), {RGB(211, 226, 245), RGB(216, 233, 208), RGB(230, 218, 245), RGB(244, 221, 184)}, RGB(230, 230, 224), RGB(226, 234, 211), RGB(107, 86, 56)},
    {RGB(29, 33, 43), RGB(36, 41, 53), RGB(42, 48, 61), RGB(59, 67, 84), RGB(120, 131, 154), RGB(230, 234, 242), RGB(167, 177, 196), RGB(152, 163, 184), RGB(141, 180, 255), RGB(165, 196, 255), RGB(17, 22, 34),
     RGB(52, 66, 94), RGB(50, 58, 74), RGB(127, 211, 168), RGB(240, 180, 110), RGB(56, 64, 82), RGB(146, 157, 179), {RGB(47, 76, 128), RGB(42, 74, 61), RGB(68, 58, 112), RGB(84, 66, 46)}, RGB(43, 58, 87), RGB(38, 63, 54), RGB(53, 71, 110)},
};
static Skin C = kSkins[0];
static int g_theme = 1;  // 0 Windows 설정, 1 청회색, 2 어두운 색, 3 미색

// ---------------------------------------------------------------- 상태
static HWND g_wnd, g_find;
static HINSTANCE g_inst;
static int g_dpi = 96;
static int S(int v) { return MulDiv(v, g_dpi, 96); }
static HFONT g_f, g_fb, g_ft, g_fs;
static HBRUSH g_brPaper;
static Options g_o;
static std::unique_ptr<Result> g_r;
static Progress g_p;
static std::thread g_th;
static int g_busy = 0;  // 1 찾는 중, 2 옮기는 중, 3 되돌리는 중
static wstr g_status = L"폴더를 넣고 [검사 시작]을 누르세요.", g_hint;
static DWORD g_t0 = 0;
static bool g_scanned = false;
static struct { bool on = false; int stage = 0; u64 done = 0, total = 0; std::unique_ptr<Result> part; } g_stop;  // 검사를 멈춘 자리
static std::vector<Root> g_resRoots;  // 지금 결과를 얻은 폴더 (그 뒤 폴더 목록을 바꿔도 그대로)
enum RowType { RT_HEAD, RT_ITEM, RT_DIR };
struct Row { RowType t; int g, i; };
static std::vector<Row> g_rows;
static std::map<int, bool> g_open;      // 폴더째 묶음을 펼쳤는가
static std::vector<wstr> g_cmp;   // 고른 파일끼리만 비교할 때 그 파일들
static LastInfo g_last;          // 저장해 둔 지난 결과
static int g_rootSel = -1;       // 이 폴더의 결과만 보기
static bool g_optsOpen = false;  // 옵션 상자를 펼쳤는가
static int g_top = 0, g_cur = -1, g_tab = -1, g_view = 0, g_sort = 0, g_folderTop = 0, g_pvTop = 0, g_pvMax = 0, g_page = 10;
static int g_pvW = 300;  // 비교 칸 폭 (본문 폭에 대한 천분율. 창 크기를 따라감)
static u64 g_selBytes = 0; static int g_selCount = 0, g_catCount[C_N] = {}, g_autoCount = 0;
static wstr g_filter;
static wstr g_exeDir;
static int g_recMode = 0;  // 보관 폴더: 0 자동, 1 앱 폴더, 2 직접 고른 폴더, 3 파일과 같은 드라이브
static std::vector<wstr> g_recUsed;  // 지금까지 쓴 보관 폴더 (되돌리기 목록에 씀)
static wstr RecoverText();

enum Id { H_NONE, H_ADD, H_ROOTKIND, H_ROOTDEL, H_SCAN, H_UNDO, H_QOPEN, H_EXPORT, H_THEME, H_ABOUT, H_CAT, H_SUB, H_NEAR, H_KEEP, H_NAME, H_QUAR, H_MIN, H_PROG,
          H_TAB, H_VIEW, H_PICK, H_ROW, H_CHECK, H_OPENDIR, H_MOVE, H_SB, H_SPLIT, H_ROOTS, H_PV, H_PVPIC, H_OPTS, H_MORE, H_HOME, H_CMP, H_LAST, H_PART, H_RULE, H_HEAD, H_ROOTSEL };
struct Hit { RECT r; int id, arg; const wchar_t* tip; };
static std::vector<Hit> g_hits;
static Hit g_hot = {}, g_down = {};
static RECT g_listR, g_sbTrack, g_sbThumb, g_rootsR, g_pvR;
static int g_dragOff = 0; static bool g_drag = false, g_split = false;
static bool IsHot(int id, int arg) { return g_hot.id == id && g_hot.arg == arg; }

// ---------------------------------------------------------------- 그리기 도구
static HDC g_dc; static G::Graphics* g_g;
static G::Color GC(COLORREF c, int a = 255) { return G::Color((BYTE)a, GetRValue(c), GetGValue(c), GetBValue(c)); }
static RECT RC(int l, int t, int r, int b) { RECT x = {l, t, r, b}; return x; }
static int W(const RECT& r) { return r.right - r.left; }
static int H(const RECT& r) { return r.bottom - r.top; }
static void Fill(const RECT& r, COLORREF c) { SetDCBrushColor(g_dc, c); FillRect(g_dc, &r, (HBRUSH)GetStockObject(DC_BRUSH)); }
static void Path(G::GraphicsPath& p, const RECT& r, int rad, bool topOnly = false) {
    int d = rad * 2, w = W(r) - 1, h = H(r) - 1; if (d < 1) { p.AddRectangle(G::Rect(r.left, r.top, w, h)); return; }
    p.AddArc(r.left, r.top, d, d, 180, 90); p.AddArc(r.left + w - d, (INT)r.top, d, d, 270, 90);
    if (topOnly) { p.AddLine((INT)(r.left + w), (INT)(r.top + h), (INT)r.left, (INT)(r.top + h)); }
    else { p.AddArc(r.left + w - d, r.top + h - d, d, d, 0, 90); p.AddArc((INT)r.left, r.top + h - d, d, d, 90, 90); }
    p.CloseFigure();
}
static void RR(const RECT& r, int rad, COLORREF fill, COLORREF edge, bool topOnly = false) {
    if (W(r) < 2 || H(r) < 2) return;
    G::GraphicsPath p; Path(p, r, S(rad), topOnly); G::SolidBrush b(GC(fill)); g_g->FillPath(&b, &p); G::Pen q(GC(edge), 1.0f); g_g->DrawPath(&q, &p);
    g_g->Flush(G::FlushIntentionSync);
}
// 폭이 없어 원래 보이지 않는 문자. 글꼴에 따라 네모로 그려지므로 화면에서는 뺌 (파일은 그대로)
static bool NoWidth(wchar_t c) { return (c < 32 && c != 9 && c != 10 && c != 13) || (c >= 0x7F && c < 0xA0) || c == 0xAD || c == 0x34F || c == 0x61C || (c >= 0x17B4 && c <= 0x17B5) || (c >= 0x180B && c <= 0x180F) || (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF || (c >= 0xFFF0 && c <= 0xFFFB); }
static wstr Clean(const wstr& s, bool name = true) {  // 화면용: 맥의 풀린 자모는 합침. 이름에서는 글 방향을 뒤집어 확장자를 속이는 문자를 □로 드러냄
    auto odd = [](wchar_t c) { return NoWidth(c) || (c >= 0xD800 && c < 0xE000) || (c >= 0x1100 && c < 0x1200) || (c >= 0x300 && c < 0x370) || c == 0x3099 || c == 0x309A; }; size_t k = 0; while (k < s.size() && !odd(s[k])) ++k; if (k == s.size()) return s;
    wstr o = Nfc(s), r; auto lo = [](wchar_t c) { return c >= 0xDC00 && c < 0xE000; }; auto hi = [](wchar_t c) { return c >= 0xD800 && c < 0xDC00; };
    for (size_t i = 0; i < o.size(); ++i) {
        wchar_t c = o[i]; if (hi(c) && i + 1 < o.size() && lo(o[i + 1])) { ++i; if (c != 0xDB40) { r += c; r += o[i]; } continue; }  // DB40: 보이지 않는 꼬리표 문자
        if (hi(c) || lo(c)) { r += (wchar_t)0x25A1; continue; } if (!NoWidth(c)) { r += c; continue; }
        if (name && (c == 0x202D || c == 0x202E)) r += (wchar_t)0x25A1; else if (c == 0x200D && !r.empty() && lo(r.back()) && i + 1 < o.size() && hi(o[i + 1])) r += c;  // 이모지를 잇는 자리만 남김
    } return r;
}
static void T(const wstr& raw, RECT r, HFONT f, COLORREF c, UINT fl = DT_LEFT) { wstr s = Clean(raw);
    if (W(r) <= 0) return; SelectObject(g_dc, f); SetTextColor(g_dc, c); SetBkMode(g_dc, TRANSPARENT);
    DrawTextW(g_dc, s.c_str(), (int)s.size(), &r, fl | DT_NOPREFIX | ((fl & DT_WORDBREAK) ? 0 : DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS));
}
static int TW(const wstr& raw, HFONT f) { wstr s = Clean(raw); SelectObject(g_dc, f); SIZE z; GetTextExtentPoint32W(g_dc, s.c_str(), (int)s.size(), &z); return z.cx; }
static void Add(const RECT& r, int id, int arg = 0, const wchar_t* tip = nullptr) { g_hits.push_back({r, id, arg, tip}); }
enum Ico { I_NONE, I_FOLDER, I_PLAY, I_UNDO, I_LIST, I_MOON, I_INFO, I_X, I_LOCK, I_DOWN, I_SEARCH, I_CHECK, I_STOP, I_BOX, I_EYE, I_RIGHT, I_GEAR, I_MORE, I_UP, I_HOME, I_TWO };
static void Icon(int k, int cx, int cy, COLORREF c, int size = 16) {
    float u = S(size) / 16.0f, x = cx - 8 * u, y = cy - 8 * u; G::Pen p(GC(c), 1.5f * u); p.SetLineJoin(G::LineJoinRound); p.SetStartCap(G::LineCapRound); p.SetEndCap(G::LineCapRound); G::SolidBrush b(GC(c));
    auto L = [&](std::initializer_list<float> v, bool close = false) { std::vector<G::PointF> q; auto i = v.begin(); while (i != v.end()) { float a = *i++, d = *i++; q.push_back(G::PointF(x + a * u, y + d * u)); } if (close) g_g->DrawPolygon(&p, &q[0], (INT)q.size()); else g_g->DrawLines(&p, &q[0], (INT)q.size()); };
    auto E = [&](float a, float d, float w, float h) { g_g->DrawEllipse(&p, x + a * u, y + d * u, w * u, h * u); };
    switch (k) {
    case I_FOLDER: L({1.5, 13, 1.5, 3, 6, 3, 7.5, 5, 14.5, 5, 14.5, 13}, true); break;
    case I_PLAY: { G::PointF q[] = {{x + 4 * u, y + 2.5f * u}, {x + 13 * u, y + 8 * u}, {x + 4 * u, y + 13.5f * u}}; g_g->FillPolygon(&b, q, 3); break; }
    case I_STOP: g_g->FillRectangle(&b, x + 4 * u, y + 4 * u, 8 * u, 8 * u); break;
    case I_UNDO: L({5.5, 2, 2, 5.5, 5.5, 9}); g_g->DrawArc(&p, x + 5 * u, y + 5.5f * u, 9 * u, 8 * u, -90, 200); L({2, 5.5, 9.5, 5.5}); break;
    case I_LIST: L({5.5, 4, 14, 4}); L({5.5, 8, 14, 8}); L({5.5, 12, 14, 12}); for (int i = 0; i < 3; ++i) g_g->FillEllipse(&b, x + 1.8f * u, y + (3 + 4 * i) * u, 2 * u, 2 * u); break;
    case I_MOON: { G::GraphicsPath m; m.AddArc(x + 2 * u, y + 2 * u, 12 * u, 12 * u, 60, 250); m.AddArc(x + 6 * u, y + 1 * u, 9 * u, 9 * u, 260, -190); m.CloseFigure(); g_g->FillPath(&b, &m); break; }
    case I_INFO: E(1.5, 1.5, 13, 13); L({8, 7.3f, 8, 11.5}); g_g->FillEllipse(&b, x + 7.1f * u, y + 4 * u, 1.9f * u, 1.9f * u); break;
    case I_X: L({4.5, 4.5, 11.5, 11.5}); L({11.5, 4.5, 4.5, 11.5}); break;
    case I_LOCK: g_g->FillRectangle(&b, x + 3 * u, y + 7 * u, 10 * u, 7 * u); g_g->DrawArc(&p, x + 5 * u, y + 2 * u, 6 * u, 8 * u, 180, 180); break;
    case I_DOWN: L({4.5, 6.3f, 8, 9.8f, 11.5, 6.3f}); break;
    case I_HOME: L({1.8f, 8, 8, 2.5, 14.2f, 8}); L({3.8f, 7, 3.8f, 13.5, 12.2f, 13.5, 12.2f, 7}); break;
    case I_TWO: L({2, 3, 7, 3, 7, 13, 2, 13}, true); L({9, 3, 14, 3, 14, 13, 9, 13}, true); break;
    case I_UP: L({4.5, 9.8f, 8, 6.3f, 11.5, 9.8f}); break;
    case I_MORE: for (int i = 0; i < 3; ++i) g_g->FillEllipse(&b, x + (2.2f + 4.6f * i) * u, y + 6.8f * u, 2.4f * u, 2.4f * u); break;
    case I_GEAR: L({2, 4, 14, 4}); L({2, 8, 14, 8}); L({2, 12, 14, 12}); g_g->FillEllipse(&b, x + 8.6f * u, y + 1.9f * u, 4.2f * u, 4.2f * u); g_g->FillEllipse(&b, x + 3 * u, y + 5.9f * u, 4.2f * u, 4.2f * u); g_g->FillEllipse(&b, x + 8.6f * u, y + 9.9f * u, 4.2f * u, 4.2f * u); break;
    case I_RIGHT: L({6.3f, 4.5, 9.8f, 8, 6.3f, 11.5}); break;
    case I_SEARCH: E(2, 2, 8.5, 8.5); L({9.5, 9.5, 14, 14}); break;
    case I_CHECK: L({3.5, 8.3f, 6.8f, 11.5, 12.7f, 4.8f}); break;
    case I_BOX: L({2, 5, 8, 2, 14, 5, 14, 12, 8, 15, 2, 12}, true); L({2, 5, 8, 8, 14, 5}); L({8, 8, 8, 15}); break;
    case I_EYE: g_g->DrawArc(&p, x + 0.5f * u, y + 3.5f * u, 15 * u, 11 * u, 205, 130); g_g->DrawArc(&p, x + 0.5f * u, y + 1.5f * u, 15 * u, 11 * u, 25, 130); E(5.8f, 5.8f, 4.4f, 4.4f); break;
    }
    g_g->Flush(G::FlushIntentionSync);
}
static int Btn(int x, int y, int h, const wstr& s, int ico, int id, bool primary = false, bool on = true, const wchar_t* tip = nullptr, int arg = 0, int fixW = 0) {
    int w = fixW ? fixW : (s.empty() ? h : TW(s, g_f) + S(24) + (ico ? S(22) : 0)); RECT r = RC(x, y, x + w, y + h); bool hot = on && IsHot(id, arg);
    COLORREF bg = !on ? C.dis : primary ? (hot ? C.acHover : C.ac) : hot ? C.sel : C.paper, tx = !on ? C.disText : primary ? C.on : C.ink;
    RR(r, 7, bg, !on ? C.line : primary ? bg : hot ? C.ac : C.edge);
    int tx0 = r.left + S(12); if (ico) { Icon(ico, s.empty() ? (r.left + r.right) / 2 : r.left + S(18), (r.top + r.bottom) / 2, primary || !on ? tx : C.sub); tx0 = r.left + S(32); }
    if (!s.empty()) T(s, RC(tx0, r.top, r.right - S(4), r.bottom), g_f, tx);
    if (on) Add(r, id, arg, tip); return w;
}
static void Check(int x, int y, int h, const wstr& s, bool v, int id, int arg = 0, const wchar_t* tip = nullptr, bool on = true, int w = 0) {
    int z = S(17), cy = y + h / 2; RECT b = RC(x, cy - z / 2, x + z, cy - z / 2 + z); bool hot = IsHot(id, arg);
    RR(b, 3, v ? (on ? C.ac : C.disText) : C.paper, v ? (on ? C.ac : C.disText) : hot ? C.ac : C.edge); if (v) Icon(I_CHECK, (b.left + b.right) / 2, cy, C.on, 13);
    if (!s.empty()) { int e = w ? x + w : x + z + S(8) + TW(s, g_f); T(s, RC(x + z + S(7), y, e, y + h), g_f, on ? C.ink : C.disText); b.right = e; }
    b.top = y; b.bottom = y + h; if (on) Add(b, id, arg, tip);
}
static void Combo(RECT r, const wstr& s, int id, const wchar_t* tip = nullptr) {
    bool hot = IsHot(id, 0); RR(r, 6, hot ? C.strip : C.paper, hot ? C.ac : C.edge); T(s, RC(r.left + S(10), r.top, r.right - S(22), r.bottom), g_f, C.ink); Icon(I_DOWN, r.right - S(13), (r.top + r.bottom) / 2, C.sub, 14); Add(r, id, 0, tip);
}
static const wchar_t* const kNear[] = {L"찾지 않음", L"거의 같은 것만", L"비슷한 것까지", L"넓게 (돌린 사진 포함)"};
static const wchar_t* const kKeep[] = {L"자동 추천", L"가장 최근 파일", L"가장 오래된 파일", L"폴더 목록 위쪽 먼저", L"경로가 짧은 파일"};
static const struct { u64 v; const wchar_t* s; } kMin[] = {{1, L"모두"}, {1024, L"1KB 이상"}, {10240, L"10KB 이상"}, {102400, L"100KB 이상"}, {1048576, L"1MB 이상"}, {104857600, L"100MB 이상"}};
static const wchar_t* const kView[] = {L"모두 보기", L"자동으로 고른 것", L"직접 확인할 것", L"따로 찍은 사진 빼고"};
static const wchar_t* const kSort[] = {L"바로 정리할 것 먼저", L"절약 큰 순", L"이름 순", L"폴더 순", L"크기 순", L"날짜 순"}; static bool g_flip = false;  // g_flip: 제목 줄을 한 번 더 눌러 거꾸로
static const wchar_t* const kStage[] = {L"준비하는 중", L"파일 목록을 만드는 중", L"똑같은 파일을 찾는 중", L"글의 본문을 비교하는 중", L"사진을 비교하는 중", L"압축 속을 비교하는 중", L"결과를 정리하는 중", L"파일을 옮기는 중", L"지난 결과를 확인하는 중"};

// ---------------------------------------------------------------- 결과 줄
static void Recount() {
    g_selBytes = 0; g_selCount = 0; g_autoCount = 0; if (!g_r) return;
    for (auto& g : g_r->groups) for (int i : g.items) { auto& x = g_r->items[i]; if (x.sel) { ++g_selCount; g_selBytes += x.size; } if (x.can) ++g_autoCount; }
}
static wstr LowerN(const wstr& s); static wstr LowerW(wstr s) { if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
static wstr LowerN(const wstr& s) { return LowerW(Nfc(s)); }
static u64 GroupSave(const Group& g) { u64 s = 0; for (int i : g.items) { auto& x = g_r->items[i]; if (x.rel != R_KEEP) s += x.size; } return s; }
static bool HasGroups() { if (g_r) for (auto& g : g_r->groups) if (!g.items.empty()) return true; return false; }
static void BuildRows(bool keepCur = true) {
    Row cur = {RT_HEAD, -1, -1}; if (keepCur && g_cur >= 0 && g_cur < (int)g_rows.size()) cur = g_rows[g_cur];
    g_rows.clear(); g_cur = -1; std::fill(g_catCount, g_catCount + C_N, 0); if (!g_r) return;
    std::vector<int> v; wstr f = LowerN(g_filter);
    for (size_t k = 0; k < g_r->groups.size(); ++k) {
        Group& g = g_r->groups[k]; if (g.items.empty()) continue; bool ok = f.empty(), a = false, m = false;
        for (int i : g.items) { auto& x = g_r->items[i]; if (!ok && LowerN(x.path).find(f) != wstr::npos) ok = true; if (x.can) a = true; else if (x.rel != R_KEEP) m = true; }
        if (g_view == 3) { bool any = false; for (int i : g.items) { auto& x = g_r->items[i]; if ((x.rel != R_KEEP || g.items.size() == 1) && !x.otherShot) any = true; } if (!any) continue; }
        if (g_rootSel >= 0 && g_rootSel < (int)g_o.roots.size()) { wstr rp = LowerW(g_o.roots[g_rootSel].path); if (rp.back() != L'\\') rp += L'\\'; bool in = false; for (int i : g.items) if (LowerW(g_r->items[i].path).compare(0, rp.size(), rp) == 0) { in = true; break; } if (!in) continue; }
        if (!ok || (g_view == 1 && !a) || (g_view == 2 && !m)) continue;
        ++g_catCount[g.cat]; if (g_tab < 0 || g.cat == g_tab) v.push_back((int)k);
    }
    auto& gs = g_r->groups; std::vector<u64> sv(gs.size()); std::vector<char> rdy(gs.size(), 0); for (int k : v) { sv[k] = GroupSave(gs[k]); for (int i : gs[k].items) if (g_r->items[i].can) rdy[k] = 1; }
    std::stable_sort(v.begin(), v.end(), [&](int a, int b) {  // 묶음째 늘어놓음. 기준은 남길 파일(맨 위 줄)
        if (g_flip) std::swap(a, b); const Item &x = g_r->items[gs[a].items[0]], &y = g_r->items[gs[b].items[0]];
        switch (g_sort) { case 2: return StrCmpLogicalW(x.name().c_str(), y.name().c_str()) < 0; case 3: return StrCmpLogicalW(x.path.c_str(), y.path.c_str()) < 0; case 4: return x.size > y.size; case 5: return x.mtime > y.mtime; }
        if (g_sort == 0 && rdy[a] != rdy[b]) return rdy[a] > rdy[b]; return sv[a] > sv[b]; });
    for (int k : v) {
        g_rows.push_back({RT_HEAD, k, -1}); Group& g = gs[k];
        if (!g.dirs.empty()) { for (size_t d = 0; d < g.dirs.size(); ++d) g_rows.push_back({RT_DIR, k, (int)d}); if (!g_open[k]) continue; }
        for (int i : g.items) g_rows.push_back({RT_ITEM, k, i});
    }
    for (size_t i = 0; i < g_rows.size(); ++i) if (g_rows[i].t == cur.t && g_rows[i].g == cur.g && g_rows[i].i == cur.i) g_cur = (int)i;
    if (g_cur < 0) for (size_t i = 0; i < g_rows.size(); ++i) if (g_rows[i].t != RT_HEAD) { g_cur = (int)i; if (g_rows[i].t == RT_ITEM && g_r->items[g_rows[i].i].rel == R_KEEP) ++g_cur; if (g_cur >= (int)g_rows.size()) g_cur = (int)i; break; }
    g_top = std::max(0, std::min(g_top, (int)g_rows.size() - 1)); g_pvTop = 0;
}
static std::vector<int> DirItems(const Group& g, int d) { size_t n = g.items.size() / g.dirs.size(); return std::vector<int>(g.items.begin() + n * d, g.items.begin() + n * (d + 1)); }
static int DirState(const Group& g, int d) { int a = 0, n = 0; for (int i : DirItems(g, d)) { a += g_r->items[i].sel; ++n; } return a == 0 ? 0 : a == n ? 2 : 1; }

// ---------------------------------------------------------------- 미리보기 그림
static HBITMAP LoadThumb(const wstr& path, int max, int& w, int& h) {
    IWICImagingFactory* f = nullptr; IWICBitmapDecoder* d = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICBitmapScaler* s = nullptr; IWICFormatConverter* c = nullptr; HBITMAP bm = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&f)) && SUCCEEDED(f->CreateDecoderFromFilename(IoPath(path).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) && SUCCEEDED(d->GetFrame(0, &fr))) {
        UINT a = 0, b = 0; fr->GetSize(&a, &b); if (a && b && (u64)a * b <= 200000000ull) {
            double k = std::min(1.0, (double)max / std::max(a, b)); w = std::max(1, (int)(a * k)); h = std::max(1, (int)(b * k));
            if (SUCCEEDED(f->CreateFormatConverter(&c)) && SUCCEEDED(f->CreateBitmapScaler(&s)) && SUCCEEDED(c->Initialize(fr, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) && SUCCEEDED(s->Initialize(c, w, h, WICBitmapInterpolationModeFant))) {
                BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; void* bits;
                bm = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); if (bm && FAILED(s->CopyPixels(nullptr, w * 4, w * 4 * h, (BYTE*)bits))) { DeleteObject(bm); bm = nullptr; }
            }
        }
    }
    if (s) s->Release(); if (c) c->Release(); if (fr) fr->Release(); if (d) d->Release(); if (f) f->Release(); return bm;
}
// 그림은 화면이 멈추지 않게 뒤에서 읽음. 사진이 아니면 윈도우가 만들어 주는 미리보기(영상 장면·문서 표지)나 파일 아이콘을 씀
struct Pic { wstr path; int mode = 0; HBITMAP b = nullptr; int w = 0, h = 0; bool ready = false; }; static std::vector<Pic> g_pics;
enum { PM_IMAGE, PM_SHELL, PM_ICON };
static HBITMAP ShellPic(const wstr& path, int size, bool icon, int& w, int& h) {
    IShellItemImageFactory* f = nullptr; HBITMAP s = nullptr, out = nullptr; if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_IShellItemImageFactory, (void**)&f))) return nullptr;
    SIZE z = {size, size}; if (FAILED(f->GetImage(z, icon ? SIIGBF_ICONONLY : SIIGBF_BIGGERSIZEOK, &s))) s = nullptr; f->Release(); if (!s) return nullptr;
    BITMAP bm; if (GetObjectW(s, sizeof bm, &bm) && bm.bmWidth >= 8 && bm.bmHeight >= 8) {
        w = bm.bmWidth; h = bm.bmHeight; BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; void* p = nullptr;
        out = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &p, nullptr, 0); HDC d = GetDC(nullptr); bool ok = out && GetDIBits(d, s, 0, h, p, &bi, DIB_RGB_COLORS) == h; ReleaseDC(nullptr, d);
        if (!ok) { if (out) DeleteObject(out); out = nullptr; } else { u32* q = (u32*)p; bool al = false; for (int i = 0; i < w * h; ++i) if (q[i] >> 24) { al = true; break; } if (!al) for (int i = 0; i < w * h; ++i) q[i] |= 0xFF000000u; }
    }
    DeleteObject(s); return out;
}
struct Loader { std::mutex m; std::condition_variable cv; std::vector<Pic> q; bool on = false; };
static Loader& Ld() { static Loader* l = new Loader; return *l; }  // 끝날 때 기다리지 않도록 일부러 지우지 않음
static Pic& GetPic(const wstr& p, int mode) {
    for (auto& x : g_pics) if (x.path == p && x.mode == mode) return x;
    if (g_pics.size() >= 8) { if (g_pics[0].b) DeleteObject(g_pics[0].b); g_pics.erase(g_pics.begin()); }
    Pic x; x.path = p; x.mode = mode; Loader& l = Ld(); std::lock_guard<std::mutex> k(l.m); l.q.push_back(x);
    if (l.q.size() > 4) { Pic o = l.q.front(); l.q.erase(l.q.begin()); for (size_t i = 0; i < g_pics.size(); ++i) if (g_pics[i].path == o.path && g_pics[i].mode == o.mode) { g_pics.erase(g_pics.begin() + i); break; } }  // 오래된 요청은 버리고, 다시 보게 되면 새로 부름
    g_pics.push_back(x);
    if (!l.on) { l.on = true; std::thread([] { CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); Loader& l = Ld(); for (;;) { Pic* x; { std::unique_lock<std::mutex> k(l.m); l.cv.wait(k, [&] { return !l.q.empty(); }); x = new Pic(l.q.back()); l.q.pop_back(); }
        x->b = x->mode == PM_IMAGE ? LoadThumb(x->path, 1600, x->w, x->h) : ShellPic(x->path, x->mode == PM_ICON ? S(48) : 512, x->mode == PM_ICON, x->w, x->h); x->ready = true; if (!PostMessageW(g_wnd, WM_APP + 2, 0, (LPARAM)x)) { if (x->b) DeleteObject(x->b); delete x; } } }).detach(); }
    l.cv.notify_one(); return g_pics.back();
}

// ---------------------------------------------------------------- 창 그리기
static wstr FolderName(const wstr& p) { size_t s = p.find_last_of(L'\\'); return s == wstr::npos || s + 1 >= p.size() ? p : p.substr(s + 1); }
static void DrawMainBar(int x0, int y, int w, int h) {  // 늘 보이는 한 줄: 검사할 폴더 | 찾을 파일
    bool on = !g_busy; int tw = S(24) + TW(L"찾을 파일", g_fb) + S(14); for (int c = 0; c < C_N; ++c) tw += S(17) + S(8) + TW(kCatName[c], g_f) + S(16);
    RECT f = RC(x0, y, x0 + w - tw - S(9), y + h), t = RC(f.right + S(9), y, x0 + w, y + h); RR(f, 8, C.paper, C.line); RR(t, 8, C.paper, C.line); g_rootsR = f;
    Icon(I_FOLDER, f.left + S(20), y + h / 2, C.ac, 17); int x = f.left + S(38), e = f.right - S(6); wstr ad = g_o.roots.empty() ? L"폴더 고르기" : L"+ 폴더 추가"; int aw = TW(ad, g_f) + S(22); RECT ar = RC(e - aw, y + S(6), e, y + h - S(6));
    RR(ar, 6, on && IsHot(H_ADD, 0) ? C.sel : C.paper, on ? C.edge : C.line); T(ad, ar, g_f, on ? C.ink : C.disText, DT_CENTER); if (on) Add(ar, H_ADD, 0, L"검사할 폴더를 고릅니다. 탐색기에서 끌어다 놓아도 됩니다."); e = ar.left - S(8);
    if (!g_cmp.empty()) {  // 고른 파일끼리 비교
        wstr fl = g_cmp.size() == 2 ? wstr(L"파일 비교") : L"고른 파일 " + NumText(g_cmp.size()) + L"개"; T(fl, RC(x, y, x + S(160), y + h), g_fb, C.ink); x += TW(fl, g_fb) + S(12); for (auto& f : g_cmp) { int cw = std::min(TW(FolderName(f), g_f), S(220)) + S(20); if (x + cw > e) break; RECT r = RC(x, y + S(7), x + cw, y + h - S(7)); RR(r, 6, C.src, C.src); T(FolderName(f), RC(r.left + S(9), r.top, r.right - S(6), r.bottom), g_f, C.ink); Add(r, H_NONE, 0, f.c_str()); x += cw + S(6); }
    } else if (g_o.roots.empty()) T(L"검사할 폴더를 넣어 주세요", RC(x, y, e, y + h), g_f, C.sub);
    else for (size_t i = 0; i < g_o.roots.size(); ++i) {
        const Root& q = g_o.roots[i]; wstr s = (q.kind == 1 ? L"보호 · " : q.kind == 2 ? L"제외 · " : L"") + FolderName(q.path); int left = (int)(g_o.roots.size() - i - 1), mw = left ? S(64) : 0, cw = std::min(TW(s, g_f), S(190)) + S(60);
        if (x + cw + mw > e) { if (i == 0 && e - x > S(110)) cw = e - x - mw; else { wstr m = L"외 " + std::to_wstring(left + 1) + L"개"; RECT r = RC(x, y + S(7), x + TW(m, g_f) + S(18), y + h - S(7)); RR(r, 6, C.dis, C.dis); T(m, r, g_f, C.ink, DT_CENTER); Add(r, H_ROOTS, 1, L"누르면 나머지 폴더를 볼 수 있습니다."); break; } }
        RECT r = RC(x, y + S(7), x + cw, y + h - S(7)); COLORREF bg = q.kind == 1 ? C.dst : q.kind == 2 ? C.dis : C.src; int n = (int)i; bool cur = g_rootSel == n; RR(r, 6, bg, cur || (on && IsHot(H_ROOTSEL, n)) ? C.ac : bg); int cy = (r.top + r.bottom) / 2;
        T(s, RC(r.left + S(9), r.top, r.right - S(42), r.bottom), cur ? g_fb : g_f, q.kind == 2 ? C.faint : cur ? C.ac : C.ink); Icon(I_DOWN, r.right - S(31), cy, on && IsHot(H_ROOTKIND, n) ? C.ac : C.sub, 13); Icon(I_X, r.right - S(12), cy, on && IsHot(H_ROOTDEL, n) ? C.warn : C.sub, 12);
        if (on) { Add(r, H_ROOTSEL, n, q.path.c_str()); Add(RC(r.right - S(40), r.top, r.right - S(23), r.bottom), H_ROOTKIND, n, L"검사: 비교하고 정리 · 보호: 비교만 하고 절대 옮기지 않음 · 제외: 건너뜀"); Add(RC(r.right - S(23), r.top, r.right, r.bottom), H_ROOTDEL, n, L"목록에서 뺍니다. 폴더는 지워지지 않습니다."); } x += cw + S(6);
    }
    x = t.left + S(12); T(L"찾을 파일", RC(x, y, x + S(90), y + h), g_fb, C.ink); x += TW(L"찾을 파일", g_fb) + S(16);
    for (int c = 0; c < C_N; ++c) { Check(x, y, h, kCatName[c], g_o.cats[c], H_CAT, c, c == C_TEXT ? L"txt·epub·docx·hwp·hwpx·pdf 는 본문까지 비교하고, 그 밖의 문서는 똑같은 파일만 찾습니다." : c == C_ARC ? L"zip·rar·7z는 압축을 풀지 않고 속 파일까지 비교합니다." : c == C_IMG ? L"크기나 형식이 다른 같은 사진도 찾습니다." : c == C_MEDIA ? L"똑같은 파일과, 제목 같은 정보만 다른 mp3·flac·m4a·mp4·mov를 찾습니다." : L"그 외 모든 파일에서 똑같은 파일을 찾습니다.", on); x += S(17) + S(8) + TW(kCatName[c], g_f) + S(16); }
}
static void DrawCards(int x0, int y, int w, int h) {  // 접어 두는 옵션
    int gap = S(9), rest = w - gap * 2, w1 = rest * 36 / 100, w2 = rest * 27 / 100, ws[] = {w1, w2, rest - w1 - w2}, x = x0, hh = S(30), rh = S(31); bool on = !g_busy;
    static const wchar_t* const nm[] = {L"찾는 방법", L"건너뛸 것", L"옮길 곳"}; static const int ic[] = {I_SEARCH, I_LIST, I_BOX};
    for (int k = 0; k < 3; ++k) {
        RR(RC(x, y, x + ws[k], y + h), 8, C.paper, C.line); RR(RC(x, y, x + ws[k], y + hh), 8, C.head[k + 1], C.line, true); Icon(ic[k], x + S(18), y + hh / 2, C.ink, 15); T(nm[k], RC(x + S(33), y, x + ws[k], y + hh), g_fb, C.ink);
        if (k == 1) { bool act = !g_o.skipName.empty() || !g_o.dropName.empty(); wstr s = act ? L"이름 규칙 쓰는 중" : L"이름 규칙(정규식)…"; int tw = TW(s, act ? g_fb : g_f); RECT r = RC(x + ws[k] - S(12) - tw, y, x + ws[k] - S(12), y + hh); if (tw + S(110) < ws[k]) { T(s, r, act ? g_fb : g_f, on && (act || IsHot(H_RULE, 0)) ? C.ac : C.sub); if (on) Add(r, H_RULE, 0, L"건너뛸 이름이나, 이름을 비교할 때 지울 부분을 정규식으로 정합니다."); } }
        int l = x + S(12), e = x + ws[k] - S(12), t = y + hh + S(8), lb = S(72); auto lab = [&](int i, const wchar_t* s) { T(s, RC(l, t + i * rh, l + lb, t + i * rh + S(25)), g_f, C.sub); }; auto cr = [&](int i) { return RC(l + lb, t + i * rh, e, t + i * rh + S(25)); };
        if (k == 0) {
            lab(0, L"비슷한 것"); Combo(cr(0), kNear[g_o.nearLevel], H_NEAR, L"비슷한 파일은 보여 주기만 하고 자동으로 고르지 않습니다."); lab(1, L"남길 파일"); Combo(cr(1), kKeep[g_o.keepRule], H_KEEP, L"내용이 같은 파일 가운데 어느 것을 남길지 정합니다.");
            Check(l, t + 2 * rh, S(24), L"이름·회차만 겹치는 문서도 보기", g_o.byName, H_NAME, 0, L"본문은 다르지만 제목과 회차가 겹치는 파일(다른 번역본 등)도 함께 보여 줍니다.", on, e - l);
        } else if (k == 1) {
            lab(0, L"파일 크기"); wstr m; for (auto& q : kMin) if (q.v == g_o.minSize) m = q.s; Combo(cr(0), m, H_MIN, L"이보다 작은 파일은 검사하지 않습니다.");
            Check(l, t + rh, S(24), L"하위 폴더도 검사", g_o.sub, H_SUB, 0, L"폴더 안의 폴더까지 검사합니다.", on, e - l); Check(l, t + 2 * rh, S(24), L"프로그램·숨김·썸네일 폴더 건너뛰기", g_o.skipProgram, H_PROG, 0, L"프로그램이 쓰는 폴더와 뷰어·NAS가 만든 썸네일 폴더는 건너뜁니다.", on, e - l);
        } else {
            lab(0, L"보관 폴더"); Combo(cr(0), RecoverText(), H_QUAR, L"고른 파일은 지우지 않고 보관 폴더로 옮깁니다. USB를 비우려면 PC에 있는 폴더를 고르세요.");
            static const wchar_t* const ex[] = {L"내장 드라이브는 그 드라이브 안에, USB와 외장하드의 파일은 앱 폴더로 옮깁니다.", L"모두 앱이 있는 폴더 안으로 옮깁니다.", L"모두 고른 폴더 한 곳으로 옮깁니다.", L"바로 끝나지만, 공간은 보관 폴더를 비운 뒤에 생깁니다."}; T(ex[g_recMode], RC(l, t + rh + S(2), e, t + 3 * rh), g_f, C.sub, DT_WORDBREAK);
        }
        x += ws[k] + gap;
    }
}
static const wchar_t* RelName(const Item& x) { static const wchar_t* const n[] = {L"남김", L"똑같음", L"내용 같음", L"포함됨", L"비슷함", L"이름만", L"풀려 있음", L"다름"}; return x.rel == R_KEEP ? (x.sel ? L"기준" : L"남김") : n[x.rel]; }
static wstr NoteOf(const Item& x) {  // 따로 찍은 사진은 늘 이 묶음의 남길 사진과 견준 값으로 보여 줌
    if (!x.otherShot || !x.img || x.group < 0 || g_r->groups[x.group].items.empty()) return x.note; const Item& h = g_r->items[g_r->groups[x.group].items[0]]; if (&h == &x || !h.img) return x.note;
    return L"따로 찍은 사진 · " + std::to_wstring((int)std::min(99.0, LookScore(h, x))) + L"% 비슷함";
}
static wstr ProgText(int st, u64 d, u64 t) { return st == 1 ? NumText(d) + L"개 확인" : !t ? wstr(L"잠시만 기다려 주세요") : st == 2 || st == 3 || st == 7 ? SizeText(std::min(d, t)) + L" / " + SizeText(t) : NumText(std::min(d, t)) + L" / " + NumText(t) + L"개"; }
static COLORREF RelColor(const Item& x) { return x.rel == R_KEEP ? C.dst : x.rel <= R_INSIDE ? C.src : x.rel == R_DIFF ? C.dis : C.head[3]; }
static bool SameRoots();
static void DrawList(RECT r) {
    bool res = HasGroups() && !g_busy; int hh = res ? S(38) : 0; RR(r, 8, C.paper, C.line); if (res) RR(RC(r.left, r.top, r.right, r.top + hh), 8, C.src, C.line, true);
    int x = r.left + S(8), cy = r.top; int all = 0; for (int c : g_catCount) all += c; int roomR = S(320), tabEnd = r.right - roomR;
    for (int c = -1; res && c < C_N; ++c) {
        if (c >= 0 && !g_catCount[c] && g_tab != c) continue;  // 찾은 것이 없는 종류는 숨김
        wstr s = c < 0 ? L"전체 " : wstr(kCatName[c]) + L" "; s += NumText(c < 0 ? all : g_catCount[c]); int w = TW(s, g_tab == c ? g_fb : g_f) + S(16); if (x + w > tabEnd) break; RECT b = RC(x, cy + S(6), x + w, cy + hh - S(6));
        if (g_tab == c) RR(b, 6, C.paper, C.ac); else if (IsHot(H_TAB, c)) RR(b, 6, C.sel, C.line); T(s, b, g_tab == c ? g_fb : g_f, g_tab == c ? C.ac : C.ink, DT_CENTER); Add(b, H_TAB, c); x += w + S(2);
    }
    int e = r.right - S(8), cb = S(176); if (res) Combo(RC(e - cb, cy + S(6), e, cy + hh - S(6)), g_view ? kView[g_view] : kSort[g_sort], H_VIEW, L"보여 줄 묶음과 늘어놓는 차례를 고릅니다."); e -= cb + S(6);
    RECT fr = RC(r.right - roomR + S(4) - S(56), cy + S(6), e, cy + hh - S(6)); if (x > fr.left - S(4)) fr.left = x + S(4);
    bool showFind = W(fr) > S(60) && res; if (showFind) { RR(fr, 6, C.paper, C.edge); Icon(I_SEARCH, fr.left + S(13), (fr.top + fr.bottom) / 2, C.sub, 13); int eh = S(18); RECT nr = RC(fr.left + S(24), (fr.top + fr.bottom - eh) / 2, fr.right - S(6), (fr.top + fr.bottom - eh) / 2 + eh); static RECT was = {}; if (!EqualRect(&nr, &was)) { was = nr; SetWindowPos(g_find, nullptr, nr.left, nr.top, W(nr), H(nr), SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS); InvalidateRect(g_find, nullptr, TRUE); } }
    if (IsWindowVisible(g_find) != (showFind && g_r != nullptr)) ShowWindow(g_find, showFind && g_r ? SW_SHOWNA : SW_HIDE);
    RECT b = RC(r.left + 1, r.top + hh, r.right - 1, r.bottom - S(4)); g_listR = b;
    if (g_busy || g_rows.empty()) {
        int my = (b.top + b.bottom) / 2, mx = (b.left + b.right) / 2;
        if (g_busy) {
            int st = g_p.stage; u64 d = g_p.done, t = g_p.total; wstr s = g_p.cancel ? L"멈추는 중" : g_busy == 3 ? L"되돌리는 중" : kStage[std::min(st, 8)]; T(s, RC(b.left, my - S(62), b.right, my - S(34)), g_ft, C.ink, DT_CENTER);
            int bw = std::min(S(420), W(b) - S(60)); RECT q = RC(mx - bw / 2, my - S(20), mx + bw / 2, my - S(8)); RR(q, 5, C.strip, C.line);
            if (t && d) { int f = (int)(bw * std::min(1.0, (double)d / t)); if (f > S(12)) RR(RC(q.left, q.top, q.left + f, q.bottom), 5, C.ac, C.ac); }
            wstr n = g_p.cancel ? wstr(L"지금 읽던 파일까지만 마칩니다") : ProgText(st, d, t);
            T(n + L" · " + std::to_wstring((GetTickCount() - g_t0) / 1000) + L"초", RC(b.left, my, b.right, my + S(26)), g_f, C.sub, DT_CENTER);
        } else {
            if (g_stop.on) {  // 검사를 멈춘 뒤: 이어서 하기 / 여기까지 보기 / 돌아가기
                int ng = g_stop.part ? (int)g_stop.part->groups.size() : 0; Icon(I_STOP, mx, my - S(112), C.ac, 40); T(L"검사를 멈췄습니다", RC(b.left, my - S(80), b.right, my - S(48)), g_ft, C.ink, DT_CENTER);
                T(L"멈춘 곳: " + wstr(kStage[std::min(g_stop.stage, 8)]) + (g_stop.total || g_stop.stage == 1 ? L" · " + ProgText(g_stop.stage, g_stop.done, g_stop.total) : L"") + (ng ? L" · 지금까지 찾은 묶음 " + NumText(ng) + L"개" : L""), RC(b.left, my - S(48), b.right, my - S(24)), g_f, C.sub, DT_CENTER);
                wstr n = L"이어서 검사"; int bw = TW(n, g_f) + S(56); Btn(mx - bw / 2, my - S(12), S(38), n, I_PLAY, H_SCAN, true, true, nullptr, 1, bw);
                std::vector<std::pair<wstr, int>> v; if (ng) v.push_back({L"여기까지 찾은 결과 보기", H_PART}); if (g_last.ok) v.push_back({g_cmp.empty() && SameRoots() ? L"이전 결과로 돌아가기" : L"지난 결과 보기", H_LAST}); v.push_back({L"처음으로", H_HOME});
                int tw = -S(8); for (auto& q : v) tw += TW(q.first, g_f) + S(46) + S(8); int x = mx - tw / 2; for (auto& q : v) { int w1 = TW(q.first, g_f) + S(46); Btn(x, my + S(38), S(32), q.first, q.second == H_HOME ? I_HOME : q.second == H_PART ? I_EYE : I_LIST, q.second, false, true, nullptr, 1, w1); x += w1 + S(8); }
                T(L"이미 읽은 사진과 큰 파일은 기억해 두어, 이어서 하면 빠르게 지나갑니다. 파일은 하나도 옮기지 않았습니다.", RC(b.left, my + S(82), b.right, my + S(106)), g_f, C.faint, DT_CENTER); return;
            }
            if (!g_scanned) {  // 처음 화면: 할 일 하나만
                bool no = g_o.roots.empty(); Icon(no ? I_FOLDER : I_PLAY, mx, my - S(104), C.ac, 46); T(no ? L"중복을 찾을 폴더를 여기에 끌어다 놓으세요" : L"준비됐습니다", RC(b.left, my - S(70), b.right, my - S(38)), g_ft, C.ink, DT_CENTER);
                wstr n = no ? L"폴더 고르기" : L"검사 시작"; int bw = TW(n, g_f) + S(56); Btn(mx - bw / 2, my - S(28), S(38), n, no ? I_FOLDER : I_PLAY, no ? H_ADD : H_SCAN, true, true, nullptr, 1, bw);
                wstr l = L"지난 결과 보기", f = L"파일끼리 비교"; int w1 = g_last.ok ? TW(l, g_f) + S(46) : 0, w2 = TW(f, g_f) + S(46), x = mx - (w1 + w2 + (w1 ? S(8) : 0)) / 2; static wstr tip; if (w1) { tip = L"지난 검사: " + TimeText(g_last.when) + L" · " + NumText(g_last.groups) + L"묶음"; Btn(x, my + S(20), S(32), l, I_LIST, H_LAST, false, true, tip.c_str(), 0, w1); x += w1 + S(8); }
                Btn(x, my + S(20), S(32), f, I_TWO, H_CMP, false, true, L"사진이나 문서 두 개를 골라 얼마나 같은지, 어디가 다른지 봅니다. 파일을 창에 끌어다 놓아도 됩니다.", 0, w2); if (w1) T(tip, RC(b.left, my + S(56), b.right, my + S(78)), g_f, C.sub, DT_CENTER);
                T(L"① 폴더 넣기   →   ② 검사 시작   →   ③ 확인하고 옮기기", RC(b.left, my + S(88), b.right, my + S(110)), g_f, C.sub, DT_CENTER); T(L"검사만으로는 어떤 파일도 바뀌지 않으며, 옮긴 파일은 되돌릴 수 있습니다.", RC(b.left, my + S(110), b.right, my + S(132)), g_f, C.faint, DT_CENTER); return;
            }
            if (g_r && !g_r->groups.empty() && !HasGroups()) {  // 찾은 것을 모두 옮긴 뒤
                Icon(I_CHECK, mx, my - S(80), C.ok, 46); T(L"모두 정리했습니다", RC(b.left, my - S(46), b.right, my - S(14)), g_ft, C.ink, DT_CENTER); T(g_r->partial ? L"멈춘 데까지 찾은 것은 모두 정리했습니다. [이어서 검사]를 누르면 나머지를 찾습니다." : L"옮긴 파일을 확인한 뒤 보관 폴더를 비우면 공간이 생깁니다. 잘못 옮긴 것은 [되돌리기]로 돌려놓을 수 있습니다.", RC(b.left, my - S(10), b.right, my + S(14)), g_f, C.sub, DT_CENTER);
                wstr n = L"보관 폴더 열기", m = L"다른 폴더 검사"; int w1 = TW(n, g_f) + S(50), w2 = TW(m, g_f) + S(50), x = mx - (w1 + w2 + S(8)) / 2; Btn(x, my + S(26), S(36), n, I_BOX, H_QOPEN, true, true, nullptr, 1, w1); Btn(x + w1 + S(8), my + S(26), S(36), m, I_HOME, H_HOME, false, true, nullptr, 1, w2); return;
            }
            if (g_r && g_r->groups.empty()) {  // 찾은 것이 없을 때: 왜인지 알려 줌
                bool none = g_r->files == 0; Icon(none ? I_FOLDER : I_CHECK, mx, my - S(80), none ? C.faint : C.ok, 46); T(none ? L"검사할 파일이 없습니다" : L"중복 파일이 없습니다", RC(b.left, my - S(46), b.right, my - S(14)), g_ft, C.ink, DT_CENTER);
                T(none ? wstr(L"폴더가 비어 있거나, 옵션에서 건너뛰기로 한 폴더뿐입니다.") : L"파일 " + NumText(g_r->files) + L"개를 확인했습니다. 찾을 파일 종류와 옵션의 파일 크기에 따라 빠진 것이 있을 수 있습니다.", RC(b.left, my - S(10), b.right, my + S(14)), g_f, C.sub, DT_CENTER);
                wstr n = L"다른 폴더 검사"; int bw = TW(n, g_f) + S(50); Btn(mx - bw / 2, my + S(26), S(36), n, I_HOME, H_HOME, true, true, nullptr, 1, bw); return;
            }
            wstr a = g_scanned ? (g_r && !g_r->groups.empty() ? g_rootSel >= 0 ? L"이 폴더에는 중복이 없습니다" : L"이 조건에 맞는 묶음이 없습니다" : L"중복 파일이 없습니다") : L"이름이 아니라 내용을 읽어 중복을 찾습니다";
            wstr c = g_scanned ? L"" : L"폴더를 넣고 [검사 시작]을 누르세요. 찾기만 할 뿐, 누르기 전에는 어떤 파일도 옮기지 않습니다."; T(a, RC(b.left, my - S(40), b.right, my - S(8)), g_ft, C.ink, DT_CENTER); T(c, RC(b.left, my - S(4), b.right, my + S(24)), g_f, C.sub, DT_CENTER);
        }
        return;
    }
    // 머리글
    int ch = S(26), sb = S(12), cw = W(b) - sb; Fill(RC(b.left, b.top, b.right, b.top + ch), C.strip); int cName = b.left + S(40), wSize = S(76), wDate = cw > S(760) ? S(122) : 0, flex = cw - S(40) - wSize - wDate, cRel = cName + flex * 33 / 100, cSize = cRel + flex * 38 / 100, cDate = cSize + wSize, cDir = cDate + wDate, right = b.right - sb - S(4);
    auto head = [&](const wchar_t* s, int l, int r, int id, bool rt = false) {  // 제목 줄: 누르면 그 차례로, 한 번 더 누르면 거꾸로
        bool cur = g_sort == id, hot = IsHot(H_HEAD, id); RECT q = RC(l, b.top, r, b.top + ch); HFONT f = cur ? g_fb : g_f; int w = TW(s, f), x = rt ? r - w - (cur ? S(13) : 0) : l; T(s, RC(x, b.top, std::min(r, x + w + S(2)), b.top + ch), f, cur || hot ? C.ac : C.sub); if (cur && x + w + S(14) <= r + S(2)) Icon((id == 2 || id == 3) != g_flip ? I_UP : I_DOWN, x + w + S(8), b.top + ch / 2, C.ac, 11); Add(q, H_HEAD, id, L"누르면 이 차례로 늘어놓고, 한 번 더 누르면 거꾸로 놓습니다."); };
    head(L"파일 이름", cName, cRel - S(8), 2); head(L"판정", cRel, cSize, 0); head(L"크기", cSize, cDate - S(12), 4, true); if (wDate) head(L"수정한 때", cDate, cDir - S(6), 5); head(L"폴더", cDir, right, 3);
    RECT q = RC(b.left, b.top + ch, b.right, b.bottom); g_listR = q; int rh = S(27); g_page = std::max(1, H(q) / rh); g_top = std::max(0, std::min(g_top, (int)g_rows.size() - g_page));
    HRGN rg = CreateRectRgn(q.left, q.top, q.right, q.bottom); SelectClipRgn(g_dc, rg); g_g->SetClip(G::Rect(q.left, q.top, W(q), H(q)));
    for (int i = 0; i <= g_page && i + g_top < (int)g_rows.size(); ++i) {
        int n = i + g_top; const Row& w = g_rows[n]; const Group& g = g_r->groups[w.g]; RECT a = RC(q.left, q.top + i * rh, q.right - sb, q.top + (i + 1) * rh); if (a.top >= q.bottom) break;
        if (w.t == RT_HEAD) {
            Fill(a, C.pane); Fill(RC(a.left, a.top, a.right, a.top + 1), C.line); Fill(RC(a.left, a.top, a.left + S(3), a.bottom), g.cat == C_IMG ? C.ok : C.ac); int cnt = (int)g.items.size();
            wstr s = g.dirs.empty() ? wstr(kCatName[g.cat]) + L" · " + std::to_wstring(cnt) + L"개" : L"폴더째 같음 · 폴더 " + std::to_wstring(g.dirs.size()) + L"개 · 폴더마다 파일 " + NumText(cnt / g.dirs.size()) + L"개"; u64 sv = 0; int sc = 0; for (int k : g.items) if (g_r->items[k].sel) { sv += g_r->items[k].size; ++sc; }
            s += sc ? L" · " + std::to_wstring(sc) + L"개를 옮기면 " + SizeText(sv) + L" 절약" : L" · 고른 파일 없음"; T(s, RC(a.left + S(14), a.top, a.right - S(110), a.bottom), g_fb, C.sub);
            if (!g.dirs.empty()) { RECT o = RC(a.right - S(108), a.top, a.right - S(8), a.bottom); T(g_open[w.g] ? L"파일 접기" : L"파일 펼치기", o, g_f, IsHot(H_OPENDIR, w.g) ? C.ac : C.sub, DT_RIGHT); Add(o, H_OPENDIR, w.g); }
            continue;
        }
        bool cur = n == g_cur, hot = IsHot(H_ROW, n) || IsHot(H_CHECK, n); if (cur) Fill(a, C.sel); else if (hot) Fill(a, C.strip); Add(a, H_ROW, n);
        if (w.t == RT_DIR) {
            auto di = DirItems(g, w.i); u64 z = 0; for (int k : di) z += g_r->items[k].size; int st = DirState(g, w.i); bool pr = g_r->items[di[0]].prot; const wstr& d = g.dirs[w.i]; size_t sl = d.find_last_of(L'\\');
            if (pr) Icon(I_LOCK, a.left + S(20), (a.top + a.bottom) / 2, C.sub, 13); else Check(a.left + S(12), a.top, rh, L"", st > 0, H_CHECK, n); Icon(I_FOLDER, cName + S(8), (a.top + a.bottom) / 2, C.sub, 14);
            T(d.substr(sl + 1), RC(cName + S(22), a.top, cRel - S(8), a.bottom), w.i ? g_f : g_fb, C.ink); wstr p = w.i ? L"폴더째 같음" : st ? L"기준" : L"남김"; int pw = TW(p, g_fs) + S(14); RR(RC(cRel, a.top + S(4), cRel + pw, a.bottom - S(4)), 8, w.i ? C.src : C.dst, w.i ? C.src : C.dst); T(p, RC(cRel, a.top, cRel + pw, a.bottom), g_fs, C.ink, DT_CENTER);
            T(SizeText(z), RC(cSize, a.top, cDate - S(12), a.bottom), g_f, C.ink, DT_RIGHT); T(sl == wstr::npos ? L"" : d.substr(0, sl), RC(cDir, a.top, right, a.bottom), g_f, C.sub, DT_PATH_ELLIPSIS); continue;
        }
        const Item& it = g_r->items[w.i];
        if (it.prot) Icon(I_LOCK, a.left + S(20), (a.top + a.bottom) / 2, C.sub, 13); else Check(a.left + S(12), a.top, rh, L"", it.sel, H_CHECK, n);
        T(it.name(), RC(cName, a.top, cRel - S(8), a.bottom), it.rel == R_KEEP ? g_fb : g_f, C.ink); wstr p = RelName(it); int pw = TW(p, g_fs) + S(14); COLORREF pc = RelColor(it); RR(RC(cRel, a.top + S(4), cRel + pw, a.bottom - S(4)), 8, pc, pc); T(p, RC(cRel, a.top, cRel + pw, a.bottom), g_fs, C.ink, DT_CENTER);
        wstr note = it.rel == R_KEEP ? (it.prot ? L"보호한 폴더의 파일" : L"") : it.prot ? L"보호한 폴더 · " + NoteOf(it) : NoteOf(it); T(note, RC(cRel + pw + S(7), a.top, cSize - S(4), a.bottom), g_f, it.can || it.rel == R_KEEP ? C.sub : C.warn);
        T(SizeText(it.size), RC(cSize, a.top, cDate - S(12), a.bottom), g_f, C.ink, DT_RIGHT); if (wDate) T(TimeText(it.mtime), RC(cDate, a.top, cDir - S(6), a.bottom), g_f, C.sub); T(it.dir(), RC(cDir, a.top, right, a.bottom), g_f, C.sub, DT_PATH_ELLIPSIS);
    }
    SelectClipRgn(g_dc, nullptr); g_g->ResetClip(); DeleteObject(rg);
    if ((int)g_rows.size() > g_page) {
        g_sbTrack = RC(q.right - sb + S(2), q.top + S(2), q.right - S(2), q.bottom - S(2)); int th = std::max(S(28), H(g_sbTrack) * g_page / (int)g_rows.size()), ty = g_sbTrack.top + (int)((double)(H(g_sbTrack) - th) * g_top / ((int)g_rows.size() - g_page));
        g_sbThumb = RC(g_sbTrack.left, ty, g_sbTrack.right, ty + th); RR(g_sbThumb, 4, g_drag || g_hot.id == H_SB ? C.edge : C.line, g_drag ? C.edge : C.line); Add(RC(q.right - sb, q.top, q.right, q.bottom), H_SB);
    } else g_sbTrack = g_sbThumb = RC(0, 0, 0, 0);
}
static int Lines(const wstr& raw, int x, int y, int w, HFONT f, COLORREF c, int maxH = 0) {
    wstr s = Clean(raw, false); RECT m = RC(x, 0, x + w, 10); SelectObject(g_dc, f); DrawTextW(g_dc, s.c_str(), (int)s.size(), &m, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT | DT_EDITCONTROL); int h = H(m); if (maxH && h > maxH) h = maxH;
    T(s, RC(x, y, x + w, y + h), f, c, DT_WORDBREAK | DT_EDITCONTROL); return h;
}
static wstr ChapterText(const TextInfo& t) {
    if (!t.chCount) return L"회차 표시를 찾지 못함"; wstr s = L"회차 " + std::to_wstring(t.chFirst) + L"~" + std::to_wstring(t.chLast); int span = t.chLast - t.chFirst + 1;
    if (t.missing.empty()) return s + (t.chCount == span ? L" · 빠진 회차 없음" : L" (띄엄띄엄 " + std::to_wstring(t.chCount) + L"개)");
    s += L" · 빠진 회차 " + NumText(t.missing.size()) + L"개: "; int n = 0; for (size_t i = 0; i < t.missing.size() && n < 8; ++n) { size_t j = i; while (j + 1 < t.missing.size() && t.missing[j + 1] == t.missing[j] + 1) ++j; if (n) s += L", "; s += std::to_wstring(t.missing[i]) + (j > i ? L"~" + std::to_wstring(t.missing[j]) : L""); i = j + 1; if (n == 7 && i < t.missing.size()) s += L" …"; }
    return s;
}
static void DrawPreview(RECT r) {
    int hh = S(38); RR(r, 8, C.paper, C.line); RR(RC(r.left, r.top, r.right, r.top + hh), 8, C.dst, C.line, true); Icon(I_EYE, r.left + S(19), r.top + hh / 2, C.ink, 15); T(L"나란히 비교", RC(r.left + S(34), r.top, r.right, r.top + hh), g_fb, C.ink);
    RECT b = RC(r.left + S(12), r.top + hh + S(4), r.right - S(12), r.bottom - S(8)); g_pvR = b; g_pvMax = 0; Add(b, H_PV);
    if (g_busy || !g_r || g_cur < 0 || g_cur >= (int)g_rows.size() || g_rows[g_cur].t == RT_HEAD) { T(L"목록에서 파일을 고르면 여기에 보입니다", b, g_f, C.faint, DT_CENTER); return; }
    HRGN rg = CreateRectRgn(b.left, b.top, b.right, b.bottom); SelectClipRgn(g_dc, rg); g_g->SetClip(G::Rect(b.left, b.top, W(b), H(b))); int y = b.top + S(6) - g_pvTop, w = W(b), x = b.left; const Row& q = g_rows[g_cur];
    if (q.t == RT_DIR) {
        const Group& g = g_r->groups[q.g]; y += Lines(L"아래 폴더들은 속 파일의 이름과 내용이 모두 똑같습니다.", x, y, w, g_f, C.sub) + S(10);
        for (size_t k = 0; k < g.dirs.size(); ++k) y += Lines((k ? L"같은 폴더: " : L"남길 폴더: ") + g.dirs[k], x, y, w, k ? g_f : g_fb, C.ink) + S(8);
        y += S(4); auto di = DirItems(g, q.i); for (size_t k = 0; k < di.size() && k < 200; ++k) y += Lines(g_r->items[di[k]].path.substr(g.dirs[q.i].size() + 1) + L"  (" + SizeText(g_r->items[di[k]].size) + L")", x, y, w, g_f, C.sub) + S(2);
    } else {
        const Item& a = g_r->items[q.i]; const Item* base = a.base >= 0 ? &g_r->items[a.base] : nullptr; int more = 0;
        const Item* via = nullptr; const Group& gg = g_r->groups[q.g];
        if (gg.dirs.empty() && a.base >= 0) {  // 어느 줄을 눌러도 맨 위는 늘 이 묶음의 남길 파일. 판정이 다른 파일과 견준 것이면 그 파일도 아래에 보여 줌
            int b = a.base, n = 0; while (b != gg.items[0] && g_r->items[b].rel <= R_SAME && g_r->items[b].base >= 0 && n++ < 1000) b = g_r->items[b].base;
            if (b != gg.items[0] && !a.otherShot) via = &g_r->items[a.base]; base = &g_r->items[gg.items[0]];
        }
        if (!base && a.rel != R_UNPACKED) { const Item* any = nullptr; for (int k : Peers(*g_r, q.i)) { const Item& z = g_r->items[k]; ++more; if (!any) any = &z; if (!base && z.base == q.i) base = &z; } if (!base) base = any; if (more) --more; }  // 남길 파일을 골라도 짝을 함께 보여 줌
        const Item& sub = a.base < 0 && a.rel != R_UNPACKED && base ? *base : a;  // 판정을 설명할 파일
        if (sub.rel != R_KEEP) { wstr nt = NoteOf(sub); y += Lines(wstr(RelName(sub)) + (nt.empty() ? L"" : L" - " + nt) + (via ? L"\n(아래 '" + via->name() + L"'와 견준 결과)" : L""), x, y, w, g_fb, sub.can ? C.ok : C.warn) + S(8); }
        // 칸이 넓으면 좌우로, 좁으면 위아래로 놓음. 그림은 남는 자리에 맞춰 커지고 작아짐
        bool two = base && w >= S(500); int room = H(b) - (y + g_pvTop - (int)b.top), top = y, low = y;
        const ImageInfo* im = a.img ? a.img.get() : base && base->img ? base->img.get() : nullptr;
        if (base && im && im->w > 0 && im->h > 0) {  // 사진은 더 크게 보이는 쪽으로 놓음
            double side = std::min((w - S(14)) / 2.0 / im->w, std::max(S(90), room - S(120)) / (double)im->h), stack = std::min((double)w / im->w, std::max(S(90), room / 2 - S(120)) / (double)im->h); two = side > stack;
        }
        int cw = two ? (w - S(14)) / 2 : w;
        auto one = [&](const Item& t, const wchar_t* head, int x) {
            int w = cw, y0 = y; T(head, RC(x, y, x + w, y + S(22)), g_fb, C.ac); y += S(22);
            int mode = t.cat == C_IMG && (t.img || t.rel == R_KEEP || t.rel == R_EXACT) ? PM_IMAGE : t.cat == C_MEDIA || (t.cat == C_TEXT && !t.text && t.rel != R_EXACT) ? PM_SHELL : PM_ICON; bool hasBody = t.text || t.arc || (t.rel == R_EXACT && t.base >= 0 && (g_r->items[t.base].text || g_r->items[t.base].arc));
            if (!hasBody) {  // 글과 압축은 그림 대신 본문·속 파일을 보여 줌
                Pic& p = GetPic(t.path, mode); int bh = mode == PM_ICON ? S(52) : std::max(S(90), base && !two ? room / 2 - S(120) : room - S(120)); if (mode == PM_SHELL) bh = std::min(bh, S(240));
                if (p.b) { double k = std::min(1.0, std::min((double)w / p.w, (double)bh / p.h)); int pw = std::max(1, (int)(p.w * k)), ph = std::max(1, (int)(p.h * k)); HDC m = CreateCompatibleDC(g_dc); HGDIOBJ o = SelectObject(m, p.b); SetStretchBltMode(g_dc, HALFTONE); SetBrushOrgEx(g_dc, 0, 0, nullptr); int px = mode == PM_ICON ? x : x + (w - pw) / 2; if (mode == PM_IMAGE) Fill(RC(px, y, px + pw, y + ph), RGB(255, 255, 255)); BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA}; AlphaBlend(g_dc, px, y, pw, ph, m, 0, 0, p.w, p.h, bf); SelectObject(m, o); DeleteDC(m); y += ph + S(6); }
                else if (!p.ready) { T(L"불러오는 중…", RC(x, y, x + w, y + (mode == PM_ICON ? S(48) : bh)), g_f, C.faint, DT_CENTER); y += (mode == PM_ICON ? S(48) : bh) + S(6); }
                else if (mode != PM_IMAGE) { Icon(t.cat == C_MEDIA ? I_PLAY : t.cat == C_TEXT ? I_LIST : I_BOX, x + S(20), y + S(24), C.faint, 36); y += S(52); }
                else { T(L"(이 PC에서 열 수 없는 사진 형식)", RC(x, y, x + w, y + S(24)), g_f, C.faint, DT_CENTER); y += S(26); }
            }
            y += Lines(t.name(), x, y, w, g_f, C.ink) + S(2); wstr s = SizeText(t.size) + L" · " + TimeText(t.mtime);
            const Item& u = t.rel == R_EXACT && t.base >= 0 ? g_r->items[t.base] : t;  // 완전히 같은 파일은 짝의 정보를 그대로 씀
            if (u.img) s += L"\n" + std::to_wstring(u.img->w) + L"×" + std::to_wstring(u.img->h) + L"\n부가 정보 " + (u.img->metaLen ? SizeText(u.img->metaLen) : u.img->metaKnown ? L"없음" : L"확인 안 됨") + (u.img->shot[0] ? L"\n찍은 때 " + wstr(u.img->shot, u.img->shot + strlen(u.img->shot)) : L"");
            if (u.text) s += L"\n글자 " + NumText(u.text->chars) + L"자 · " + u.text->enc + L"\n" + ChapterText(*u.text);
            if (u.arc) s += L"\n속 파일 " + NumText(u.arc->files) + L"개 · 풀면 " + SizeText(u.arc->total);
            y += Lines(s + L"\n" + t.dir(), x, y, w, g_f, C.sub) + S(10);
            { RECT o = RC(x, y0 + S(22), x + w, y), z; if (IntersectRect(&z, &o, &b)) Add(z, H_PVPIC, (int)(&t - &g_r->items[0]), L"두 번 누르면 연결된 프로그램으로 엽니다. 오른쪽 단추로는 더 많은 일을 할 수 있습니다."); }
        };
        wstr mh = &sub != &a ? wstr(sub.sel ? L"옮길 파일" : L"비교한 파일") + (more ? L" (이 밖에 " + std::to_wstring(more) + L"개)" : L"") : wstr();
        bool cmp = g_cmp.size() == 2, keepFirst = base && &sub == &a;  // 남길 파일을 늘 위(왼쪽)에 놓음
        const Item &p1 = keepFirst ? *base : a; const Item* p2 = keepFirst ? &a : base; wstr h1 = cmp ? L"파일 1" : p1.sel ? L"옮길 파일" : p1.rel == R_KEEP ? L"남길 파일" : keepFirst ? L"비교한 파일" : L"지금 보는 파일", h2 = cmp ? L"파일 2" : keepFirst ? (a.sel ? L"옮길 파일" : L"지금 보는 파일") : mh.c_str();
        one(p1, h1.c_str(), x); if (p2) { low = y; if (two) y = top; one(*p2, h2.c_str(), two ? x + cw + S(14) : x); y = std::max(y, low); }
        if (via) one(*via, L"이 파일과 견줌", x);
        if (!sub.only.empty()) { Fill(RC(x, y, x + w, y + 1), C.line); y += S(8); y += Lines(sub.rel == R_UNPACKED ? wstr(L"풀어 둔 폴더") : sub.cat == C_ARC ? sub.name() + L"에만 있는 파일" : sub.name() + L"에만 있는 글", x, y, w, g_fb, C.warn) + S(4); for (auto& s : sub.only) { y += Lines(L"· " + s, x, y, w, g_f, C.ink) + S(4); } y += S(6); }
        if (cmp && base && !p1.only.empty()) { Fill(RC(x, y, x + w, y + 1), C.line); y += S(8); y += Lines(p1.name() + L"에만 있는 내용", x, y, w, g_fb, C.warn) + S(4); for (auto& s : p1.only) y += Lines(L"· " + s, x, y, w, g_f, C.ink) + S(4); y += S(6); }
        const Item& hd = a.rel == R_EXACT && base ? *base : a; if (hd.text && !hd.text->head.empty()) { Fill(RC(x, y, x + w, y + 1), C.line); y += S(8); y += Lines(L"첫머리", x, y, w, g_fb, C.ac) + S(4); y += Lines(hd.text->head, x, y, w, g_f, C.sub) + S(4); }
        if (hd.arc) { Fill(RC(x, y, x + w, y + 1), C.line); y += S(8); y += Lines(L"속 파일", x, y, w, g_fb, C.ac) + S(4); for (size_t k = 0; k < hd.arc->names.size() && k < 60; ++k) y += Lines(hd.arc->names[k], x, y, w, g_f, C.sub) + S(1); }
    }
    SelectClipRgn(g_dc, nullptr); g_g->ResetClip(); DeleteObject(rg); g_pvMax = std::max(0, y + g_pvTop - (int)b.bottom); if (g_pvTop > g_pvMax) { g_pvTop = g_pvMax; InvalidateRect(g_wnd, nullptr, FALSE); }
    if (g_pvMax) { int tot = g_pvMax + H(b), th = std::max(S(24), H(b) * H(b) / tot), ty = b.top + (H(b) - th) * g_pvTop / g_pvMax; Fill(RC(b.right + S(5), ty, b.right + S(9), ty + th), C.line); }
}
static void Paint(HDC dst) {
    RECT c; GetClientRect(g_wnd, &c); if (W(c) < 10 || H(c) < 10) return; HDC m = CreateCompatibleDC(dst); HBITMAP bm = CreateCompatibleBitmap(dst, W(c), H(c)); HGDIOBJ o = SelectObject(m, bm);
    g_dc = m; { G::Graphics g(m); g_g = &g; g.SetSmoothingMode(G::SmoothingModeAntiAlias); g.SetPixelOffsetMode(G::PixelOffsetModeNone); g_hits.clear(); Fill(c, C.bg);
        int p = S(10), y = S(9), h = S(34); HICON ic = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON, S(28), S(28), LR_SHARED); DrawIconEx(m, p + S(2), y + S(3), ic, S(28), S(28), 0, nullptr, DI_NORMAL); T(kApp, RC(p + S(38), y, p + S(240), y + h), g_ft, C.ink);
        bool on = !g_busy; int x = p + S(38) + TW(kApp, g_ft) + S(22);
        if (g_busy) x += Btn(x, y, h, g_p.cancel ? L"멈추는 중" : L"멈추기", I_STOP, H_SCAN, false, !g_p.cancel, L"지금 하는 일을 멈춥니다. (Esc)") + S(8); else { x += Btn(x, y, h, g_stop.on || (g_r && g_r->partial) ? L"이어서 검사" : g_scanned ? L"다시 검사" : L"검사 시작", I_PLAY, H_SCAN, true, true, L"중복을 찾습니다. 이 단계에서는 파일을 옮기지 않습니다. (F5)") + S(8); if (g_scanned || !g_o.roots.empty() || !g_cmp.empty()) x += Btn(x, y, h, L"처음으로", I_HOME, H_HOME, false, true, L"폴더 목록과 결과를 비우고 처음 화면으로 갑니다. 파일은 그대로입니다.") + S(8); }
        int e = c.right - p; e -= h; Btn(e, y, h, L"", I_MORE, H_MORE, false, true, L"보관 폴더 열기 · 결과 목록 저장 · 화면 색 · 사용법"); e -= S(6);
        auto rb = [&](const wchar_t* s, int i, int id, bool v, const wchar_t* tip) { int w = TW(s, g_f) + S(46); e -= w; Btn(e, y, h, s, i, id, false, v, tip); e -= S(6); };
        rb(g_optsOpen ? L"옵션 접기" : L"옵션", g_optsOpen ? I_UP : I_GEAR, H_OPTS, true, L"비슷한 정도, 남길 파일, 파일 크기, 보관 폴더 위치를 정합니다. 그대로 두어도 됩니다."); rb(L"되돌리기", I_UNDO, H_UNDO, on, L"옮긴 파일을 원래 자리로 되돌립니다.");
        y += h + S(9); int mh = S(40); DrawMainBar(p, y, W(c) - p * 2, mh); y += mh + S(9); if (g_optsOpen) { int ch = S(132); DrawCards(p, y, W(c) - p * 2, ch); y += ch + S(9); } int fh = S(48); RECT body = RC(p, y, c.right - p, c.bottom - fh); int pv = std::max(S(270), std::min(MulDiv(W(body), g_pvW, 1000), W(body) - S(640))); if (g_cmp.size() == 2) pv = W(body) * 62 / 100;  // 두 파일만 볼 때는 비교 칸을 크게
        bool res = !g_busy && HasGroups();  // 결과가 있을 때만 비교 칸과 옮기기 단추를 보임
        if (!res) { g_pvR = RC(0, 0, 0, 0); DrawList(body); } else { DrawList(RC(body.left, body.top, body.right - pv - S(9), body.bottom)); DrawPreview(RC(body.right - pv, body.top, body.right, body.bottom)); Add(RC(body.right - pv - S(9), body.top, body.right - pv, body.bottom), H_SPLIT); }
        int fy = c.bottom - fh + S(8), bh = S(32); wstr mv = g_selCount ? NumText(g_selCount) + L"개를 보관 폴더로 옮기기" : L"보관 폴더로 옮기기"; int bw = TW(mv, g_f) + S(46); e = c.right - p; if (res) { e -= bw; Btn(e, fy, bh, mv, I_BOX, H_MOVE, true, on && g_selCount > 0, L"고른 파일을 지우지 않고 보관 폴더로 옮깁니다. 언제든 되돌릴 수 있습니다."); e -= S(8); }
        int pw = TW(L"고르기", g_f) + S(46); e -= pw; if (res) Btn(e, fy, bh, L"고르기", I_CHECK, H_PICK, false, true, L"한꺼번에 고르거나 풉니다."); e -= S(12); if (g_selCount && on) { wstr s = SizeText(g_selBytes) + L" 절약"; int w = TW(s, g_fb); T(s, RC(e - w, fy, e, fy + bh), g_fb, C.ok); e -= w + S(12); }
        T(g_hint.empty() ? g_status : g_hint, RC(p + S(4), fy, e, fy + bh), g_f, C.sub); g.Flush(G::FlushIntentionSync); g_g = nullptr; }
    BitBlt(dst, 0, 0, W(c), H(c), m, 0, 0, SRCCOPY); SelectObject(m, o); DeleteObject(bm); DeleteDC(m);
}
static void Redraw() { InvalidateRect(g_wnd, nullptr, FALSE); }

// ---------------------------------------------------------------- 설정 저장
static wstr IniPath() { return g_exeDir + L"\\" + kIniName; }
static wstr IniGet(const wchar_t* k, const wchar_t* d) { std::vector<wchar_t> b(33000); GetPrivateProfileStringW(L"설정", k, d, &b[0], (DWORD)b.size(), IniPath().c_str()); return &b[0]; }
static void IniSet(const wchar_t* k, const wstr& v) { WritePrivateProfileStringW(L"설정", k, v.c_str(), IniPath().c_str()); }
static bool CanWrite(const wstr& d) { wstr f = d + L"\\~yamoon.tmp"; HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr); if (h == INVALID_HANDLE_VALUE) return false; CloseHandle(h); return true; }
static void SaveSettings() {
    wstr f = IniPath(); if (GetFileAttributesW(f.c_str()) == INVALID_FILE_ATTRIBUTES) { HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr); if (h != INVALID_HANDLE_VALUE) { DWORD w; const wchar_t b = 0xFEFF; WriteFile(h, &b, 2, &w, nullptr); CloseHandle(h); } }
    auto N = [](u64 v) { return std::to_wstring(v); }; IniSet(L"theme", N(g_theme)); IniSet(L"near", N(g_o.nearLevel)); IniSet(L"keep", N(g_o.keepRule)); IniSet(L"byname", N(g_o.byName)); IniSet(L"sub", N(g_o.sub)); IniSet(L"skipprogram", N(g_o.skipProgram)); IniSet(L"minsize", N(g_o.minSize)); IniSet(L"skipname", L"/" + g_o.skipName + L"/"); IniSet(L"dropname", L"/" + g_o.dropName + L"/"); IniSet(L"recovermode", N(g_recMode)); IniSet(L"quarantine", g_o.quarantine); { wstr u; for (auto& s : g_recUsed) u += (u.empty() ? L"" : L"|") + s; IniSet(L"recoverused", u); } IniSet(L"previewratio", N(g_pvW)); IniSet(L"options", N(g_optsOpen));
    wstr c; for (bool b : g_o.cats) c += b ? L'1' : L'0'; IniSet(L"cats", c); int old = _wtoi(IniGet(L"folders", L"0").c_str()); IniSet(L"folders", N(g_o.roots.size()));
    for (size_t i = 0; i < g_o.roots.size(); ++i) IniSet((L"folder" + N(i + 1)).c_str(), N(g_o.roots[i].kind) + L"|" + g_o.roots[i].path + (g_o.roots[i].path.back() == L' ' ? L"\\" : L"")); for (int i = (int)g_o.roots.size(); i < old; ++i) WritePrivateProfileStringW(L"설정", (L"folder" + N(i + 1)).c_str(), nullptr, f.c_str());
    WINDOWPLACEMENT wp = {sizeof(wp)}; if (GetWindowPlacement(g_wnd, &wp)) { RECT& r = wp.rcNormalPosition; IniSet(L"window", N(r.left + 100000) + L"," + N(r.top + 100000) + L"," + N(W(r)) + L"," + N(H(r)) + L"," + N(wp.showCmd == SW_SHOWMAXIMIZED)); }
}
static wstr IgnFile() { return g_exeDir + L"\\YamoonFileCleaner_중복아님.txt"; }
static void LoadIgnored() { g_o.ignored.clear(); FILE* f = _wfopen(IgnFile().c_str(), L"rb"); if (!f) return; unsigned long long v; while (fscanf(f, "%llx", &v) == 1) g_o.ignored.push_back(v); fclose(f); std::sort(g_o.ignored.begin(), g_o.ignored.end()); }
static bool SaveIgnored() { std::sort(g_o.ignored.begin(), g_o.ignored.end()); g_o.ignored.erase(std::unique(g_o.ignored.begin(), g_o.ignored.end()), g_o.ignored.end()); FILE* f = _wfopen(IgnFile().c_str(), L"wb"); if (!f) return false; for (u64 v : g_o.ignored) fprintf(f, "%016llx\r\n", (unsigned long long)v); return fclose(f) == 0; }
static wstr AppRecover() { return g_exeDir + L"\\" + kRecoverName; }
static wstr RecoverText() { return g_recMode == 1 ? L"앱 폴더" : g_recMode == 2 ? g_o.quarantine : g_recMode == 3 ? L"같은 드라이브" : L"자동"; }
// 파일마다 옮겨 둘 곳. 자동: 내장 드라이브는 그 드라이브 안(바로 끝남), USB·외장하드·네트워크는 앱 폴더(그쪽 공간이 바로 생김)
static wstr RecoverFor(const wstr& path) {
    if (g_recMode == 2 && !g_o.quarantine.empty()) return g_o.quarantine;
    if (g_recMode == 1 || path.size() < 3 || path[1] != L':') return AppRecover();
    static std::map<int, wstr> memo; static DWORD when = 0; if (GetTickCount() - when > 5000) { memo.clear(); when = GetTickCount(); }
    wchar_t d = towupper(path[0]); int key = d * 10 + g_recMode; auto it = memo.find(key); if (it != memo.end()) return it->second;
    wstr root = wstr(1, d) + L":", r = AppRecover(); if (g_exeDir.size() > 1 && towupper(g_exeDir[0]) != d && !(g_recMode == 0 && IsUsbDrive(d)) && CanWrite(root)) r = root + L"\\" + kRecoverName;
    return memo[key] = r;
}
static std::vector<wstr> RecoverDirs() {  // 되돌릴 파일이 있을 수 있는 모든 보관 폴더
    std::vector<wstr> v = g_recUsed; v.push_back(AppRecover()); for (auto o : kRecoverOld) v.push_back(g_exeDir + L"\\" + o); if (!g_o.quarantine.empty()) v.push_back(g_o.quarantine); wchar_t b[MAX_PATH] = {}; SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, b); if (b[0]) v.push_back(wstr(b) + L"\\" + kRecoverOld[1]);
    DWORD m = GetLogicalDrives(); for (int i = 0; i < 26; ++i) if (m >> i & 1) { wstr d = wstr(1, (wchar_t)(L'A' + i)) + L":\\"; UINT t = GetDriveTypeW(d.c_str()); if (t == DRIVE_FIXED || t == DRIVE_REMOVABLE) { v.push_back(d + kRecoverName); for (auto o : kRecoverOld) v.push_back(d + o); } }
    std::vector<wstr> o; for (auto& s : v) { DWORD a = GetFileAttributesW(LongPath(s).c_str()); if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) continue; bool dup = false; for (auto& q : o) dup |= LowerW(q) == LowerW(s); if (!dup) o.push_back(s); } return o;
}
struct UndoSet { wstr label; std::vector<wstr> dirs; int count = 0; u64 bytes = 0; };
static std::vector<UndoSet> UndoSets() {  // 한 번에 옮긴 것은 보관 폴더가 여러 곳이어도 하나로 묶음
    std::map<wstr, UndoSet> m; for (auto& d : RecoverDirs()) for (auto& s : ListSessions(d)) { UndoSet& u = m[s.dir.substr(s.dir.find_last_of(L'\\') + 1)]; u.label = s.label; u.dirs.push_back(s.dir); u.count += s.count; u.bytes += s.bytes; }
    std::vector<UndoSet> v; for (auto i = m.rbegin(); i != m.rend(); ++i) v.push_back(i->second); return v;
}
static void CountLeft() {  // 남은 파일을 뒤에서 세어 알려 줌 (시작이 느려지지 않게)
    std::thread([] { int n = 0; u64 b = 0; for (auto& s : UndoSets()) { n += s.count; b += s.bytes; } if (n) { u64* q = new u64[2]{(u64)n, b}; if (!PostMessageW(g_wnd, WM_APP + 3, 0, (LPARAM)q)) delete[] q; } }).detach();
}
static void LoadSettings() {
    if (GetFileAttributesW(IniPath().c_str()) == INVALID_FILE_ATTRIBUTES) { CopyFileW((g_exeDir + L"\\YamoonDupCleaner.ini").c_str(), IniPath().c_str(), TRUE); CopyFileW((g_exeDir + L"\\YamoonDupCleaner_중복아님.txt").c_str(), IgnFile().c_str(), TRUE); }  // 이름을 바꾸기 전 시험판의 설정
    auto I = [](const wchar_t* k, int d, int a, int b) { int v = _wtoi(IniGet(k, std::to_wstring(d).c_str()).c_str()); return v < a || v > b ? d : v; };
    g_theme = I(L"theme", 1, 0, 3); g_o.nearLevel = I(L"near", 2, 0, 3); g_o.keepRule = I(L"keep", 0, 0, 4); g_o.byName = I(L"byname", 1, 0, 1); g_o.sub = I(L"sub", 1, 0, 1); g_o.skipProgram = I(L"skipprogram", 1, 0, 1); g_pvW = I(L"previewratio", 300, 150, 700); g_optsOpen = I(L"options", 0, 0, 1); int ms = I(L"minsize", 1024, 1, 1 << 30); g_o.minSize = 1024; for (auto& q : kMin) if (q.v == (u64)ms) g_o.minSize = ms;
    wstr c = IniGet(L"cats", L"11111"); for (int i = 0; i < C_N && i < (int)c.size(); ++i) g_o.cats[i] = c[i] != L'0'; int n = I(L"folders", 0, 0, 500); for (int i = 1; i <= n; ++i) { wstr s = IniGet((L"folder" + std::to_wstring(i)).c_str(), L""); if (s.size() > 2 && s[1] == L'|' && s[0] >= L'0' && s[0] <= L'2') { wstr q = s.substr(2); while (q.size() > 3 && q.back() == L'\\') q.pop_back(); g_o.roots.push_back({q, s[0] - L'0'}); } }
    for (int i = 0; i < 2; ++i) { wstr s = IniGet(i ? L"dropname" : L"skipname", L""), y; if (s.size() > 2 && s[0] == L'/' && s.back() == L'/' && RuleOk(s.substr(1, s.size() - 2), y)) (i ? g_o.dropName : g_o.skipName) = s.substr(1, s.size() - 2); }
    g_o.quarantine = IniGet(L"quarantine", L""); g_recMode = I(L"recovermode", g_o.quarantine.empty() ? 0 : 2, 0, 3); if (g_recMode == 2 && g_o.quarantine.empty()) g_recMode = 0; { wstr u = IniGet(L"recoverused", L""); size_t i = 0; while (i < u.size()) { size_t e = u.find(L'|', i); if (e == wstr::npos) e = u.size(); if (e > i) g_recUsed.push_back(u.substr(i, e - i)); i = e + 1; } } g_o.dataDir = g_exeDir; g_last = PeekResult(g_exeDir + L"\\YamoonFileCleaner.last"); LoadIgnored();
}
static bool SysDark() { DWORD v = 1, z = 4, t = 0; return SHGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", &t, &v, &z) == ERROR_SUCCESS && v == 0; }
static void ApplyTheme() {
    int k = g_theme == 2 || (g_theme == 0 && SysDark()) ? 2 : g_theme == 3 ? 1 : 0; C = kSkins[k]; if (g_brPaper) DeleteObject(g_brPaper); g_brPaper = CreateSolidBrush(C.paper);
    static HMODULE d = LoadLibraryW(L"dwmapi.dll"); typedef HRESULT(WINAPI * F)(HWND, DWORD, LPCVOID, DWORD); if (d && g_wnd) if (F f = (F)(void*)GetProcAddress(d, "DwmSetWindowAttribute")) { COLORREF w = RGB(255, 255, 255); BOOL dk = SUCCEEDED(f(g_wnd, 35, &C.bar, 4)) || k == 2; f(g_wnd, 20, &dk, 4); f(g_wnd, 36, &w, 4); f(g_wnd, 34, &C.bar, 4); }
    if (g_find) InvalidateRect(g_find, nullptr, TRUE);
}

// ---------------------------------------------------------------- 동작
static int Ask(const wstr& title, const wstr& body, UINT fl) { return MessageBoxW(g_wnd, (title + L"\n\n" + body).c_str(), kApp, fl); }
static bool AnyFile(const wstr& top) {  // 파일이 하나라도 있는가. 폴더가 아주 많으면 있다고 봄
    std::vector<wstr> st{top}; DWORD t = GetTickCount();
    while (!st.empty()) { wstr d = st.back(); st.pop_back(); WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW((LongPath(d.back() == L'\\' ? d : d + L"\\") + L"*").c_str(), &f); if (h == INVALID_HANDLE_VALUE) { if (GetLastError() == ERROR_ACCESS_DENIED) return true; continue; } bool hit = false;
        do { wstr n = f.cFileName; if (n == L"." || n == L"..") continue; if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (!(f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) st.push_back((d.back() == L'\\' ? d : d + L"\\") + n); } else if (LowerW(n) != L"desktop.ini" && LowerW(n) != L"thumbs.db") { hit = true; break; } } while (FindNextFileW(h, &f)); FindClose(h); if (hit || GetTickCount() - t > 2000) return true; }
    return false;
}
static bool AddFolder(wstr p, wstr& why) {
    while (p.size() > 3 && p.back() == L'\\') p.pop_back(); DWORD a = GetFileAttributesW(LongPath(p).c_str()); if (a == INVALID_FILE_ATTRIBUTES) { why = p + L"\n폴더를 찾을 수 없습니다."; return false; }
    if (!(a & FILE_ATTRIBUTE_DIRECTORY)) { size_t s = p.find_last_of(L'\\'); p = p.substr(0, s); if (p.size() == 2) p += L'\\'; } auto q = SafeFolderProblem(p); if (!q.empty()) { why = p + L"\n" + q[0]; return false; }
    if (!AnyFile(p)) { why = p + L"\n파일이 하나도 없는 빈 폴더입니다."; return false; }
    for (auto& r : g_o.roots) if (LowerW(r.path) == LowerW(p)) return true; g_o.roots.push_back({p, 0}); return true;
}
static wstr PickFolder(const wchar_t* title, std::vector<wstr>* many = nullptr) {
    wstr res; IFileOpenDialog* d = nullptr; if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, (void**)&d))) return res; DWORD o; d->GetOptions(&o); d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | (many ? FOS_ALLOWMULTISELECT : 0)); d->SetTitle(title);
    if (SUCCEEDED(d->Show(g_wnd))) { IShellItemArray* a = nullptr; if (SUCCEEDED(d->GetResults(&a))) { DWORD n = 0; a->GetCount(&n); for (DWORD i = 0; i < n; ++i) { IShellItem* s = nullptr; PWSTR w = nullptr; if (SUCCEEDED(a->GetItemAt(i, &s))) { if (SUCCEEDED(s->GetDisplayName(SIGDN_FILESYSPATH, &w))) { res = w; if (many) many->push_back(w); CoTaskMemFree(w); } s->Release(); } } a->Release(); } } d->Release(); return res;
}
static wstr LastFile() { return g_exeDir + L"\\YamoonFileCleaner.last"; }
static void KeepLast() { if (g_r && g_cmp.empty() && g_scanned && !g_r->partial) { SaveResult(*g_r, g_resRoots, LastFile()); g_last = PeekResult(LastFile()); } }
static void DropStop() { g_stop.on = false; g_stop.part.reset(); }
static void ClearResult() { DropStop(); g_r.reset(); g_rows.clear(); BuildRows(false); Recount(); g_open.clear(); for (auto& p : g_pics) if (p.b) DeleteObject(p.b); g_pics.clear(); g_scanned = false; g_tab = -1; g_rootSel = -1; g_view = 0; g_filter.clear(); SetWindowTextW(g_find, L""); }
static void DoScan();
static void Compare(const std::vector<wstr>& v) { KeepLast(); ClearResult(); g_cmp = v; DoScan(); }
static void AddMany(const std::vector<wstr>& v) {
    std::vector<wstr> files; for (auto& p : v) { DWORD a = GetFileAttributesW(LongPath(p).c_str()); if (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY)) { bool dup = false; for (auto& f : files) dup |= LowerW(f) == LowerW(p); if (!dup) files.push_back(p); } }
    if (files.size() >= 2 && files.size() == v.size()) { Compare(files); return; }  // 파일만 여럿 놓으면 그 파일끼리 비교
    if (!g_cmp.empty()) { g_cmp.clear(); ClearResult(); }
    wstr bad; size_t before = g_o.roots.size(); for (auto& p : v) { wstr w; if (!AddFolder(p, w)) bad += w + L"\n\n"; } g_folderTop = 1 << 20; SaveSettings(); if (!bad.empty()) Ask(L"넣지 못한 폴더가 있습니다.", bad, MB_ICONWARNING);
    if (g_o.roots.size() > before) DropStop();
    if (g_o.roots.size() > before) g_status = g_scanned ? L"폴더를 넣었습니다. [다시 검사]를 누르면 함께 비교합니다." : L"폴더 " + std::to_wstring(g_o.roots.size()) + L"개. [검사 시작]을 누르세요."; if (g_o.roots.size() > before && !files.empty()) g_status = L"'" + FolderName(files[0]) + (files.size() > 1 ? L"' 등이" : L"'이(가)") + L" 들어 있는 폴더를 넣었습니다. 파일끼리만 비교하려면 파일만 두 개 이상 놓으세요."; Redraw();
}
static void Start(int kind, std::function<void()> f) { if (g_th.joinable()) g_th.join(); g_p.cancel = false; g_p.stage = 0; g_p.done = 0; g_p.total = 0; g_busy = kind; g_t0 = GetTickCount(); g_hint.clear(); EnableWindow(g_find, FALSE); SetTimer(g_wnd, 1, 100, nullptr); Redraw(); g_th = std::thread([f] { CoInitializeEx(nullptr, COINIT_MULTITHREADED); f(); CoUninitialize(); }); }
static Result* g_new; static MoveReport g_rep;
static void DoScan() {
    if (g_busy) { g_p.cancel = true; g_status = L"멈추는 중…"; Redraw(); return; } bool any = !g_cmp.empty(); for (auto& r : g_o.roots) any |= r.kind != ROOT_SKIP;
    if (!any) { if (g_o.roots.empty()) { std::vector<wstr> v; PickFolder(L"검사할 폴더 고르기", &v); if (v.empty()) return; AddMany(v); if (g_o.roots.empty()) return; } else { Ask(L"검사할 폴더가 없습니다.", L"폴더 목록이 모두 '제외'로 되어 있습니다.", MB_ICONINFORMATION); return; } }
    if (g_cmp.empty() && std::none_of(g_o.cats, g_o.cats + C_N, [](bool b) { return b; })) { Ask(L"찾을 파일 종류를 하나 이상 고르세요.", L"", MB_ICONINFORMATION); return; }
    KeepLast(); ClearResult(); g_resRoots = g_o.roots; g_status = L"찾는 중입니다. 파일은 옮기지 않습니다."; Options o = g_o; if (!g_cmp.empty()) { o.files = g_cmp; if (g_cmp.size() == 2) o.nearLevel = 3; o.minSize = 1; std::fill(o.cats, o.cats + C_N, true); }
    Start(1, [o] { auto* r = new Result; bool ok = false; try { ok = Scan(o, *r, g_p); } catch (const std::exception&) { PostMessageW(g_wnd, WM_APP + 1, 2, 0); delete r; return; } if (!ok && !(r->partial && !r->groups.empty())) { delete r; r = nullptr; } g_new = r; PostMessageW(g_wnd, WM_APP + 1, 1, 0); });
}
static void ShowLast() {
    if (!g_last.ok) return; g_cmp.clear(); ClearResult(); g_resRoots = g_o.roots = g_last.roots; g_status = L"지난 결과를 확인하는 중입니다."; Options o = g_o; Start(4, [o] { auto* r = new Result; bool ok = false; try { ok = LoadResult(LastFile(), o, *r, g_p); } catch (const std::exception&) {} if (!ok) { delete r; r = nullptr; } g_new = r; PostMessageW(g_wnd, WM_APP + 1, 1, 0); });
}
static bool SameRoots() { if (!g_last.ok || g_last.roots.size() != g_o.roots.size()) return false; for (size_t i = 0; i < g_o.roots.size(); ++i) if (g_last.roots[i].kind != g_o.roots[i].kind || LowerW(g_last.roots[i].path) != LowerW(g_o.roots[i].path)) return false; return true; }
static void GoHome() { KeepLast(); g_cmp.clear(); g_o.roots.clear(); ClearResult(); g_status = L"폴더를 넣고 [검사 시작]을 누르세요."; SaveSettings(); Redraw(); }
static bool TwinStays(int i) {  // 내용이 같은 짝이 남는가
    const Item& x = g_r->items[i]; for (int k : Peers(*g_r, i)) { const Item& y = g_r->items[k]; if (!y.sel && ((y.base == i && y.rel <= R_SAME) || (x.base == k && x.rel <= R_SAME) || (x.base >= 0 && x.base == y.base && x.rel <= R_SAME && y.rel <= R_SAME))) return true; } return false;
}
static wstr ErrList(const std::vector<wstr>& e, size_t n = 12) { wstr s; for (size_t i = 0; i < e.size() && i < n; ++i) s += L"· " + e[i] + L"\n"; if (e.size() > n) s += L"… 그 밖 " + NumText(e.size() - n) + L"개\n"; return s; }
static const wchar_t* CloudName(const wstr& path) {  // 인터넷 저장소와 동기화되는 폴더인가
    wstr l = LowerW(path); static const struct { const wchar_t *k, *n; } t[] = {{L"\\내 드라이브\\", L"구글 드라이브"}, {L"\\my drive\\", L"구글 드라이브"}, {L"\\google drive\\", L"구글 드라이브"}, {L"\\구글 드라이브\\", L"구글 드라이브"}, {L"\\공유 드라이브\\", L"구글 드라이브"}, {L"\\shared drives\\", L"구글 드라이브"}, {L"\\onedrive", L"원드라이브"}, {L"\\dropbox", L"드롭박스"}, {L"\\iclouddrive\\", L"아이클라우드"}, {L"\\mybox\\", L"네이버 MYBOX"}};
    for (auto& k : t) if (l.find(k.k) != wstr::npos) return k.n; return nullptr;
}
static void DoMove() {
    if (g_busy || !g_r || !g_selCount) return; int n[R_DIFF + 1] = {}; int hand = 0; for (auto& g : g_r->groups) for (int i : g.items) { auto& x = g_r->items[i]; if (x.sel) { bool tw = x.can || x.rel == R_EXACT || (x.rel == R_KEEP && TwinStays(i)); ++n[x.rel == R_KEEP && tw ? R_EXACT : x.rel]; if (!tw && x.rel != R_UNPACKED) ++hand; } }
    wstr s; static const wchar_t* const nm[] = {L"기준이던 파일", L"완전히 같은 파일", L"내용이 같은 파일", L"다른 파일에 모두 들어 있는 파일", L"비슷한 파일", L"이름만 같은 파일", L"풀어 둔 폴더가 있는 압축", L"서로 다른 파일"}; for (int k : {1, 2, 3, 4, 5, 6, 7, 0}) if (n[k]) s += wstr(L"· ") + nm[k] + L" " + NumText(n[k]) + L"개\n";
    struct To { u64 bytes = 0; int n = 0; bool copy = false; }; std::map<std::pair<wstr, wstr>, To> to; std::map<wstr, u64> need;  // (원래 드라이브, 보관 폴더)
    for (auto& g : g_r->groups) for (int i : g.items) { auto& x = g_r->items[i]; if (!x.sel) continue; wstr q = RecoverFor(x.path), a = x.path.substr(0, 2), b = q.substr(0, 2); if (a == L"\\\\") a = L"네트워크"; else CharUpperW(&a[0]); if (b != L"\\\\") CharUpperW(&b[0]); To& t = to[{a, q}]; t.bytes += x.size; ++t.n; t.copy = a != b; if (t.copy) need[q] += x.size; }
    s += L"\n"; bool later = false; for (auto& t : to) { s += t.first.first + L" → " + t.first.second + L"\n    " + NumText(t.second.n) + L"개, " + SizeText(t.second.bytes) + (t.second.copy ? L" · 복사해서 옮김, " + t.first.first + L"에 바로 공간이 생김\n" : L" · 자리만 옮겨 바로 끝남\n"); later |= !t.second.copy; }
    for (auto& k : need) { wstr dv = k.first.compare(0, 2, L"\\\\") == 0 ? k.first : k.first.substr(0, 3); ULARGE_INTEGER fr; if (GetDiskFreeSpaceExW(dv.c_str(), &fr, nullptr, nullptr) && fr.QuadPart < k.second + (256ull << 20)) { Ask(L"보관 폴더가 있는 드라이브에 공간이 부족합니다.", k.first + L"\n\n필요한 공간: " + SizeText(k.second) + L"\n남은 공간: " + SizeText(fr.QuadPart) + L"\n\n[옮길 곳]에서 공간이 넉넉한 다른 폴더를 고르거나, 옮길 파일을 나누어 주세요.", MB_ICONWARNING); return; } }
    std::map<wstr, int> cl; for (auto& g : g_r->groups) for (int i : g.items) { auto& x = g_r->items[i]; if (!x.sel) continue; const wchar_t* n = CloudName(x.path); if (n && !(CloudName(RecoverFor(x.path)) && !wcscmp(CloudName(RecoverFor(x.path)), n))) ++cl[n]; }
    for (auto& k : cl) s += L"\n[주의] " + NumText(k.second) + L"개는 " + k.first + L"와 동기화되는 폴더에 있습니다. 옮기면 인터넷과 다른 기기에서도 지워집니다. 되돌리면 다시 올라갑니다.\n";
    { std::map<int, char> shown; for (auto& w : g_rows) if (w.t == RT_HEAD) shown[w.g] = 1; int hid = 0; for (size_t i = 0; i < g_r->groups.size(); ++i) if (!shown.count((int)i)) for (int k : g_r->groups[i].items) hid += g_r->items[k].sel; if (hid) s += L"\n[확인] 지금 화면에 보이지 않는 묶음에서 고른 " + NumText(hid) + L"개도 함께 옮깁니다. 보이는 것만 옮기려면 취소한 뒤 [고르기]에서 모두 풀고 다시 고르세요.\n"; }
    if (hand) s += L"\n직접 고른 파일 " + NumText(hand) + L"개는 남는 파일과 내용이 다를 수 있습니다.\n"; s += L"\n지우지 않고 옮기며, [되돌리기]로 원래 자리에 돌릴 수 있습니다."; if (later) s += L"\n자리만 옮긴 파일의 공간은 보관 폴더를 비워야 생깁니다.";
    if (Ask(L"파일 " + NumText(g_selCount) + L"개(" + SizeText(g_selBytes) + L")를 보관 폴더로 옮길까요?", s, MB_OKCANCEL | (hand || !cl.empty() ? MB_ICONWARNING | MB_DEFBUTTON2 : MB_ICONQUESTION)) != IDOK) return;
    for (auto& t : to) { bool have = false; for (auto& u : g_recUsed) have |= LowerW(u) == LowerW(t.first.second); if (!have) g_recUsed.push_back(t.first.second); } SaveSettings();
    std::map<wstr, wstr> plan; for (auto& g : g_r->groups) for (int i : g.items) { auto& x = g_r->items[i]; if (x.sel) plan[x.path] = RecoverFor(x.path); }
    g_status = L"옮기는 중입니다."; g_rep = MoveReport(); Start(2, [plan] { MoveSelected(*g_r, [&](const wstr& f) { auto i = plan.find(f); return i == plan.end() ? AppRecover() : i->second; }, g_rep, g_p); PostMessageW(g_wnd, WM_APP + 1, 0, 0); });
}
static int Menu(HWND h, const std::vector<std::pair<wstr, int>>& v, POINT p, int checked = -1) { HMENU m = CreatePopupMenu(); for (auto& x : v) if (x.first.empty()) AppendMenuW(m, MF_SEPARATOR, 0, nullptr); else AppendMenuW(m, MF_STRING | (x.second < 0 ? MF_GRAYED : 0) | (checked >= 0 && x.second == checked ? MF_CHECKED : 0), x.second < 0 ? 0 : x.second + 1, x.first.c_str()); int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, h, nullptr); DestroyMenu(m); return r - 1; }
static int DropMenu(const std::vector<std::pair<wstr, int>>& v, const RECT& r, int checked = -1) { POINT p = {r.left, r.bottom}; ClientToScreen(g_wnd, &p); return Menu(g_wnd, v, p, checked); }
static void DoUndo(const RECT& r) {
    auto v = UndoSets(); if (v.empty()) { Ask(L"되돌릴 파일이 없습니다.", L"USB나 외장하드에 옮겨 두었다면 연결한 뒤 다시 눌러 주세요.", MB_ICONINFORMATION); return; } std::vector<std::pair<wstr, int>> m; for (size_t i = 0; i < v.size() && i < 20; ++i) m.push_back({v[i].label + L"에 옮긴 " + NumText(v[i].count) + L"개 (" + SizeText(v[i].bytes) + L")", (int)i}); int k = DropMenu(m, r); if (k < 0) return;
    if (Ask(L"파일 " + NumText(v[k].count) + L"개를 원래 자리로 되돌릴까요?", L"원래 자리에 같은 이름의 파일이 있으면 덮어쓰지 않고 이름을 바꿔 돌립니다.", MB_OKCANCEL | MB_ICONQUESTION) != IDOK) return; g_status = L"되돌리는 중입니다."; g_rep = MoveReport(); auto d = v[k].dirs; Start(3, [d] { for (auto& s : d) if (!g_p.cancel) UndoSession(s, g_rep, g_p); PostMessageW(g_wnd, WM_APP + 1, 0, 0); });
}
static void EmptyPast(const RECT& r) {
    auto v = UndoSets(); if (v.empty()) { Ask(L"비울 것이 없습니다.", L"보관 폴더에 옮겨 둔 파일이 없습니다.", MB_ICONINFORMATION); return; } std::vector<std::pair<wstr, int>> m; int all = 0; u64 b = 0; for (auto& s : v) { all += s.count; b += s.bytes; } for (size_t i = 0; i < v.size() && i < 20; ++i) m.push_back({v[i].label + L"에 옮긴 " + NumText(v[i].count) + L"개 (" + SizeText(v[i].bytes) + L")", (int)i}); if (v.size() > 1) { m.push_back({L"", 0}); m.push_back({L"모두 " + NumText(all) + L"개 (" + SizeText(b) + L")", 1000}); }
    int k = DropMenu(m, r); if (k < 0) return; std::vector<UndoSet> go; if (k == 1000) go = v; else go.push_back(v[k]); int n = 0; b = 0; for (auto& s : go) { n += s.count; b += s.bytes; }
    if (Ask(L"옮겨 둔 파일 " + NumText(n) + L"개(" + SizeText(b) + L")를 휴지통으로 보낼까요?", L"[없어지는 것]\n· 보관 폴더에 옮겨 둔 파일 (휴지통으로 갑니다)\n· 그 정리 기록 → [되돌리기]를 할 수 없음\n\n[그대로 두는 것]\n· 내 폴더에 남아 있는 파일 모두\n· 고르지 않은 다른 날의 정리 기록\n\n필요한 파일이 없는지 먼저 확인하세요. 휴지통을 비우기 전에는 휴지통에서 다시 꺼낼 수 있고, 공간은 휴지통을 비워야 생깁니다.", MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK) return;
    int ok = 0, no = 0; for (auto& s : go) for (auto& d : s.dirs) (TrashSession(d, g_wnd) ? ok : no)++; g_status = !no ? NumText(n) + L"개를 휴지통으로 보냈습니다 (" + SizeText(b) + L")" : L"비우지 못한 것이 있습니다. 보관 폴더의 파일이 열려 있는지 확인하세요."; Redraw();
}
static void Reset(int k) {  // 1 설정, 2 지난 결과·기억 파일, 3 중복 아님, 4 모두
    static const wchar_t* const t[] = {L"", L"설정을 처음 상태로 돌릴까요?", L"지난 결과와 기억 파일을 지울까요?", L"'중복 아님' 표시를 모두 지울까요?", L"모두 처음 상태로 돌릴까요?"};
    static const wchar_t* const d[] = {L"",
        L"[처음 상태가 되는 것]\n· 옵션 전체와 찾을 파일 종류\n· 화면 색, 창 나눔 비율\n· 넣어 둔 폴더 목록 (폴더 자체는 그대로)\n· 보관 폴더를 둘 위치 → 자동",
        L"[지워지는 것]\n· 저장해 둔 지난 검사 결과 → [지난 결과 보기]를 할 수 없음\n· 다시 검사할 때 쓰는 기억 파일 → 다음 검사는 처음부터 읽어 더 걸림",
        L"[지워지는 것]\n· 묶지 않기로 표시한 기억 → 그 파일들이 다음 검사부터 다시 나옴",
        L"[처음 상태가 되는 것]\n· 옵션, 찾을 파일 종류, 화면 색, 폴더 목록, 보관 폴더를 둘 위치\n· 저장해 둔 지난 검사 결과와 기억 파일\n· '중복 아님' 표시"};
    static const wchar_t* const e[] = {L"", L"· 지난 검사 결과, '중복 아님' 표시\n", L"· 옵션과 폴더 목록, '중복 아님' 표시\n", L"· 옵션과 폴더 목록, 지난 검사 결과\n", L""};
    if (Ask(t[k], wstr(d[k]) + L"\n\n[그대로 두는 것]\n· 내 폴더의 모든 파일\n· 보관 폴더에 옮겨 둔 파일과 정리 기록 → [되돌리기]를 그대로 할 수 있음\n" + e[k], MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK) return;
    g_cmp.clear(); ClearResult();
    if (k == 1 || k == 4) { if (!g_o.quarantine.empty()) { bool have = false; for (auto& u : g_recUsed) have |= LowerW(u) == LowerW(g_o.quarantine); if (!have) g_recUsed.push_back(g_o.quarantine); } Options n; n.dataDir = g_o.dataDir; n.ignored = g_o.ignored; g_o = n; g_recMode = 0; g_theme = 1; g_pvW = 300; g_optsOpen = false; g_sort = 0; g_flip = false; ApplyTheme(); }
    if (k == 2 || k == 4) { DeleteFileW(LongPath(LastFile()).c_str()); DeleteFileW(LongPath(g_o.dataDir + L"\\YamoonFileCleaner.cache").c_str()); g_last = LastInfo(); }
    if (k == 3 || k == 4) { g_o.ignored.clear(); DeleteFileW(LongPath(IgnFile()).c_str()); }
    SaveSettings(); g_status = L"처음 상태로 돌렸습니다."; if (k == 2) g_status = L"지난 결과와 기억 파일을 지웠습니다."; if (k == 3) g_status = L"'중복 아님' 표시를 모두 지웠습니다."; Redraw();
}
static void Export() {
    wchar_t b[1024] = L"중복 파일 목록.csv"; OPENFILENAMEW f = {}; f.lStructSize = sizeof f; f.hwndOwner = g_wnd; f.lpstrFilter = L"CSV 파일 (*.csv)\0*.csv\0"; f.lpstrFile = b; f.nMaxFile = 1024; f.lpstrDefExt = L"csv"; f.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST; if (!GetSaveFileNameW(&f)) return;
    wstr s = L"묶음,종류,처리,판정,설명,파일 이름,크기(바이트),수정한 때,폴더\r\n"; auto Q = [](wstr v) { if (!v.empty() && wcschr(L"=+-@", v[0])) v = L"'" + v; wstr r = L"\""; for (wchar_t c : v) { if (c == L'"') r += L'"'; r += c; } return r + L"\""; }; int n = 0;
    for (auto& g : g_r->groups) { ++n; for (int i : g.items) { auto& x = g_r->items[i]; s += std::to_wstring(n) + L"," + kCatName[g.cat] + L"," + (x.sel ? L"옮김" : L"남김") + L"," + Q(RelName(x)) + L"," + Q(x.rel == R_KEEP ? L"" : NoteOf(x)) + L"," + Q(x.name()) + L"," + std::to_wstring(x.size) + L"," + TimeText(x.mtime) + L"," + Q(x.dir()) + L"\r\n"; } }
    int z = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr); std::string o(z, 0); WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &o[0], z, nullptr, nullptr); FILE* h = _wfopen(b, L"wb"); bool ok = h && fwrite("\xEF\xBB\xBF", 1, 3, h) == 3 && fwrite(o.data(), 1, o.size(), h) == o.size(); if (h) ok = fclose(h) == 0 && ok; g_status = ok ? wstr(L"저장했습니다: ") + b : L"저장하지 못했습니다. 파일이 다른 프로그램에서 열려 있는지 확인하세요."; Redraw();
}
static void SetSel(int i, bool v) {
    Item& x = g_r->items[i]; if (x.prot || x.sel == v) return; if (!v) { x.sel = false; return; } Group& g = g_r->groups[x.group]; if (x.rel == R_UNPACKED) { x.sel = true; return; }
    int left = 0; bool same = false; std::vector<int> pe = Peers(*g_r, i);
    for (int k : pe) if (!g_r->items[k].sel) { ++left; const Item& y = g_r->items[k]; if ((y.base == i && y.rel <= R_SAME) || (x.base == k && x.rel <= R_INSIDE) || (x.base >= 0 && x.rel <= R_SAME && y.base == x.base && y.rel <= R_SAME)) same = true; }
    if (!same) for (int k : pe) {  // 내용이 같은 짝이 이미 골라져 있으면 남길 파일을 서로 바꿈
        Item& y = g_r->items[k]; bool twin = (y.base == i && y.rel <= R_SAME) || (x.base == k && x.rel <= R_SAME); if (!twin || !y.sel) continue;
        if (g.dirs.empty() && y.base == i) MakeKeeper(*g_r, k); y.sel = false; x.sel = true; g_status = L"남길 파일을 서로 바꿨습니다."; BuildRows(); return;
    }
    if (!left) { g_status = L"묶음에서 적어도 한 파일은 남겨야 합니다. 먼저 남길 파일의 표시를 푸세요."; MessageBeep(MB_ICONWARNING); return; }
    if (!same && x.rel == R_KEEP && Ask(L"기준 파일을 옮길까요?", x.name() + L"\n\n이 파일에만 있는 내용이 남는 파일에는 없을 수 있습니다.", MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK) return; x.sel = true;
}
static void Toggle(int n) {
    if (n < 0 || n >= (int)g_rows.size() || !g_r) return; const Row w = g_rows[n]; Group& g = g_r->groups[w.g];
    if (w.t == RT_ITEM) SetSel(w.i, !g_r->items[w.i].sel);
    else if (w.t == RT_DIR) { bool v = DirState(g, w.i) == 0; if (v) { bool left = false; for (size_t d = 0; d < g.dirs.size(); ++d) if ((int)d != w.i && DirState(g, (int)d) == 0) left = true; if (!left) for (size_t d = 0; d < g.dirs.size(); ++d) if ((int)d != w.i && !left) { for (int i : DirItems(g, (int)d)) g_r->items[i].sel = false; left = true; g_status = L"남길 폴더를 서로 바꿨습니다."; } } for (int i : DirItems(g, w.i)) if (!g_r->items[i].prot) g_r->items[i].sel = v; }
    Recount(); Redraw();
}
static void PickAll(int k) {
    for (auto& g : g_r->groups) for (int i : g.items) { Item& x = g_r->items[i]; if (k == 0) x.sel = x.can; else if (k == 1) x.sel = false; }
    if (k == 4) { std::map<wstr, char> going; for (auto& x : g_r->items) if (x.sel) going[LowerW(x.path)] = 1; int n = 0, no = 0; for (auto& w : g_rows) if (w.t == RT_ITEM) { Item& x = g_r->items[w.i]; if (x.rel != R_UNPACKED || x.sel || x.prot) continue; bool ok = true; for (auto& f : x.refs) if (going.count(LowerW(f.first))) { ok = false; break; } if (ok) { x.sel = true; ++n; } else ++no; } g_status = L"압축 " + NumText(n) + L"개를 더 골랐습니다. 압축을 푼 파일은 그대로 남습니다." + (no ? L" 풀어 둔 파일을 옮기기로 한 압축 " + NumText(no) + L"개는 뺐습니다." : L""); }
    if (k == 5) { int n = 0; for (auto& w : g_rows) if (w.t == RT_ITEM) { Item& x = g_r->items[w.i]; if (!((x.rel == R_NEAR && x.score >= 99) || (x.rel == R_SAME && !x.can)) || x.sel || x.prot || !x.text || !x.text->plain || x.base < 0 || g_r->items[x.base].sel) continue; x.sel = true; ++n; } g_status = L"99% 이상 같은 문서 " + NumText(n) + L"개를 더 골랐습니다. 남는 파일과 조금 다를 수 있습니다."; }
    if (k == 6) { int n = 0; for (auto& w : g_rows) if (w.t == RT_ITEM) { Item& x = g_r->items[w.i]; if (x.rel != R_NAME || x.score < 100 || x.sel || x.prot || x.base < 0 || g_r->items[x.base].sel) continue; x.sel = true; ++n; } g_status = L"회차가 더 긴 파일에 들어가는 " + NumText(n) + L"개를 더 골랐습니다. 이름만 보고 고른 것이라 번역이나 내용이 다를 수 있습니다."; }
    if (k == 2 || k == 3) { std::vector<int> gs; for (auto& w : g_rows) if (w.t == RT_HEAD) gs.push_back(w.g); for (int q : gs) for (int i : g_r->groups[q].items) { Item& x = g_r->items[i]; x.sel = k == 2 && x.can; } } Recount(); Redraw();
}
static void OpenItem(const wstr& p) {
    if (OddPath(p)) { if (Ask(L"윈도우가 열 수 없는 이름입니다.", FolderName(p) + L"\n\n이름의 끝이 점·공백이거나 윈도우가 허용하지 않는 글자가 있어 다른 프로그램으로 열 수 없습니다. 비교하고 옮기고 되돌리는 것은 그대로 됩니다.\n\n파일이 있는 폴더를 열까요?", MB_YESNO | MB_ICONINFORMATION) != IDYES) return; wstr d = p; while (OddPath(d) && d.find(L'\\') != wstr::npos) d = d.substr(0, d.find_last_of(L'\\')); if (d.size() == 2) d += L'\\'; ShellExecuteW(g_wnd, L"open", d.c_str(), nullptr, nullptr, SW_SHOWNORMAL); return; }
    if (GetFileAttributesW(LongPath(p).c_str()) == INVALID_FILE_ATTRIBUTES) { Ask(L"파일이나 폴더를 찾을 수 없습니다.", p + L"\n\n검사한 뒤 옮기거나 지웠거나, 드라이브 연결이 끊겼을 수 있습니다.", MB_ICONINFORMATION); return; }
    INT_PTR e = (INT_PTR)ShellExecuteW(g_wnd, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); if (e == SE_ERR_NOASSOC) ShellExecuteW(g_wnd, L"openas", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); else if (e <= 32) { g_status = L"파일을 열지 못했습니다: " + FolderName(p); Redraw(); }
}
static void ShowInFolder(const wstr& p) { if (OddPath(p)) { OpenItem(p); return; } PIDLIST_ABSOLUTE i = ILCreateFromPathW(p.c_str()); if (i) { SHOpenFolderAndSelectItems(i, 0, nullptr, 0); ILFree(i); } }
static bool ToClip(UINT fmt, const void* d, size_t n) { HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n); if (!h) return false; memcpy(GlobalLock(h), d, n); GlobalUnlock(h); if (!OpenClipboard(g_wnd)) { GlobalFree(h); return false; } EmptyClipboard(); bool ok = SetClipboardData(fmt, h) != nullptr; if (!ok) GlobalFree(h); CloseClipboard(); return ok; }
static void CopyText(const wstr& s) { g_status = ToClip(CF_UNICODETEXT, s.c_str(), (s.size() + 1) * 2) ? L"복사했습니다: " + s : L"복사하지 못했습니다. 잠시 뒤 다시 해 주세요."; }
static void CopyFileTo(const wstr& p) { DROPFILES d = {}; d.pFiles = sizeof d; d.fWide = TRUE; std::string b((char*)&d, sizeof d); b.append((const char*)p.c_str(), (p.size() + 1) * 2); b.append(2, 0); g_status = ToClip(CF_HDROP, b.data(), b.size()) ? L"파일을 복사했습니다. 탐색기에서 붙여넣기(Ctrl+V)하세요: " + FolderName(p) : L"복사하지 못했습니다. 잠시 뒤 다시 해 주세요."; }
static wstr g_ren; static int g_renItem;
static INT_PTR CALLBACK NameProc(HWND d, UINT m, WPARAM w, LPARAM) {
    if (m == WM_INITDIALOG) { const Item& x = g_r->items[g_renItem]; wstr n = x.name(); SetWindowTextW(d, L"이름 바꾸기"); SetDlgItemTextW(d, 101, x.dir().c_str()); SetDlgItemTextW(d, 201, n.c_str()); SetDlgItemTextW(d, IDOK, L"바꾸기"); SetDlgItemTextW(d, IDCANCEL, L"취소"); SendDlgItemMessageW(d, 201, EM_SETLIMITTEXT, 250, 0); size_t e = n.find_last_of(L'.'); if (e == wstr::npos || !e) e = n.size(); SetFocus(GetDlgItem(d, 201)); SendDlgItemMessageW(d, 201, EM_SETSEL, 0, e); return FALSE; }
    if (m == WM_COMMAND && LOWORD(w) == IDCANCEL) { EndDialog(d, 0); return TRUE; } if (m != WM_COMMAND || LOWORD(w) != IDOK) return FALSE;
    wchar_t b[300]; GetDlgItemTextW(d, 201, b, 300); g_ren = b; wstr old = g_r->items[g_renItem].name(), why; auto ext = [](const wstr& s) { size_t e = s.find_last_of(L'.'); return e == wstr::npos ? wstr() : LowerW(s.substr(e)); };
    if (ext(old) != ext(g_ren) && MessageBoxW(d, L"확장자가 바뀝니다. 파일을 열 수 없게 될 수 있습니다.\n그래도 바꿀까요?", kApp, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return TRUE;
    if (RenameItem(*g_r, g_renItem, g_ren, why)) EndDialog(d, 1); else MessageBoxW(d, (L"이름을 바꾸지 못했습니다.\n\n" + why).c_str(), kApp, MB_ICONWARNING); return TRUE;
}
static void Rename(int n) {
    if (n < 0 || n >= (int)g_rows.size() || g_rows[n].t != RT_ITEM || g_busy) return; g_renItem = g_rows[n].i; wstr old = g_r->items[g_renItem].name(); if (g_r->groups[g_rows[n].g].dirs.size()) { g_status = L"폴더째 같은 묶음의 파일은 이름을 바꿀 수 없습니다."; Redraw(); return; }
    if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(201), g_wnd, NameProc, 0) != 1 || g_ren == old) return;
    BuildRows(); if (g_cur >= 0 && (g_cur < g_top || g_cur >= g_top + g_page)) g_top = std::max(0, g_cur - g_page / 2); KeepLast(); g_status = L"이름을 바꿨습니다: " + old + L" → " + g_ren; Redraw();  // 목록을 다시 늘어놓고, 바꾼 줄이 보이게 함
}
static void Refresh() {  // 다른 프로그램에서 지우거나 바꾼 파일을 목록에서 뺌. 지금 보이는 줄만 가볍게 확인
    if (g_busy || !g_r || !IsWindowEnabled(g_wnd)) return; std::vector<char> gone(g_r->items.size(), 0); int n = 0; for (int i = g_top; i < (int)g_rows.size() && i <= g_top + g_page; ++i) if (g_rows[i].t == RT_ITEM) { const Item& x = g_r->items[g_rows[i].i]; if (!Unchanged(x)) { gone[g_rows[i].i] = 1; ++n; } }
    if (!n) return; Prune(*g_r, gone, {}); BuildRows(); Recount(); g_status = L"다른 곳에서 바뀌거나 없어진 파일 " + NumText(n) + L"개를 목록에서 뺐습니다. 새로 비교하려면 [다시 검사]를 누르세요."; Redraw();
}
static void RowMenu(int n, POINT p) {
    const Row w = g_rows[n]; if (w.t == RT_HEAD) return; if (w.t == RT_DIR) { wstr d = g_r->groups[w.g].dirs[w.i]; if (Menu(g_wnd, {{L"폴더 열기", 0}}, p) == 0) OpenItem(d); return; }
    Item& x = g_r->items[w.i]; wstr dir = x.dir(), low = LowerW(dir); size_t sl = dir.find_last_of(L'\\'); wstr dn = dir.substr(sl == wstr::npos ? 0 : sl + 1); if (dn.size() > 24) dn = dn.substr(0, 24) + L"…"; bool sw = (x.rel == R_EXACT || x.rel == R_SAME) && g_r->groups[x.group].dirs.empty();
    int k = Menu(g_wnd, {{L"파일 열기", 0}, {L"탐색기에서 보기", 1}, {L"", 0}, {L"파일 복사 (탐색기에 붙여넣기)", 7}, {L"이름 복사", 8}, {L"경로 복사", 2}, {L"이름 바꾸기…\tF2", g_r->groups[x.group].dirs.empty() ? 9 : -1}, {L"", 0}, {L"이 파일을 남기고 짝을 옮기기", sw ? 3 : -1}, {L"중복 아님 (다음부터 묶지 않기)", x.base >= 0 && g_r->groups[x.group].dirs.empty() ? 4 : -1}, {L"", 0}, {L"'" + dn + L"' 폴더의 파일은 모두 남기기", 5}, {L"'" + dn + L"' 폴더에서 먼저 옮기기", 6}}, p);
    if (k == 0) OpenItem(x.path); if (k == 1) ShowInFolder(x.path);
    if (k == 2) CopyText(x.path); if (k == 7) CopyFileTo(x.path); if (k == 8) CopyText(x.name()); if (k == 9) { Rename(n); return; }
    if (k == 3) MakeKeeper(*g_r, w.i);
    if (k == 4) { g_o.ignored.push_back(PairKey(x, g_r->items[x.base])); bool ok = SaveIgnored(); Group& g = g_r->groups[x.group]; bool par = false; for (int i : g.items) if (g_r->items[i].base == w.i) par = true;
        if (par) { x.sel = x.can = false; g_status = L"기억했습니다. 다음 검사부터 이 짝은 묶지 않습니다."; } else { g.items.erase(std::find(g.items.begin(), g.items.end(), w.i)); x.sel = x.can = false; x.group = -1; if (g.items.size() < 2) { for (int i : g.items) g_r->items[i].sel = false; g.items.clear(); } g_status = L"목록에서 빼고 기억했습니다."; } if (!ok) g_status = L"'중복 아님' 기억을 저장하지 못했습니다. 프로그램 폴더에 쓸 수 있는지 확인하세요."; }
    if (k == 5) for (auto& g : g_r->groups) for (int i : g.items) { Item& y = g_r->items[i]; if (LowerW(y.dir()) == low) y.sel = false; }
    if (k == 6) { int c = 0; for (auto& g : g_r->groups) { if (!g.dirs.empty()) continue; std::vector<int> it = g.items; for (int i : it) { Item& y = g_r->items[i]; if (LowerW(y.dir()) != low || y.prot || y.sel) continue; if (y.can) { y.sel = true; ++c; continue; } for (int j : it) { Item& z = g_r->items[j]; if (z.base == i && (z.rel == R_EXACT || z.rel == R_SAME) && z.can && LowerW(z.dir()) != low) { MakeKeeper(*g_r, j); ++c; break; } } } } g_status = NumText(c) + L"개를 이 폴더 쪽에서 옮기도록 바꿨습니다."; }
    if (k >= 3 && k <= 6) { BuildRows(); Recount(); } Redraw();
}
static void About() {
    wchar_t me[32768]; GetModuleFileNameW(nullptr, me, 32768); wstr md = me; md = md.substr(0, md.find_last_of(L'\\')); wstr rd = md + L"\\사용 설명서.html"; if (GetFileAttributesW(rd.c_str()) == INVALID_FILE_ATTRIBUTES) rd = md + L"\\README.txt"; bool has = GetFileAttributesW(rd.c_str()) != INVALID_FILE_ATTRIBUTES;
    wstr s = L"1. 검사할 폴더를 넣습니다. 절대 건드리면 안 되는 폴더는 '보호'로 바꿉니다.\n2. [검사 시작]을 누르면 내용을 읽어 중복을 찾습니다.\n3. 똑같거나 다른 파일에 모두 들어 있는 파일만 자동으로 골라 둡니다. 비슷한 파일은 오른쪽 비교를 보고 직접 고르세요.\n4. [보관 폴더로 옮기기]를 누릅니다. 파일을 지우지 않으며 [되돌리기]로 돌릴 수 있습니다.\n\n판올림 " + wstr(kVersion) + L" · 야문 짱 & Claude 협동작"; if (has) s += L"\n\n그림이 있는 자세한 사용 설명서를 열까요?"; if (Ask(L"사용법", s, has ? MB_YESNO | MB_ICONINFORMATION : MB_ICONINFORMATION) == IDYES) ShellExecuteW(g_wnd, L"open", rd.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
static INT_PTR CALLBACK RuleProc(HWND d, UINT m, WPARAM w, LPARAM) {
    auto get = [&](int id) { wchar_t b[1024]; GetDlgItemTextW(d, id, b, 1024); return wstr(b); };
    auto look = [&] {
        wstr a = get(201), b = get(202), n = get(203), y, s, z; if (!RuleOk(a, y)) s = L"[건너뛸 이름] " + y; else if (!RuleOk(b, y)) s = L"[지울 부분] " + y; EnableWindow(GetDlgItem(d, IDOK), s.empty());
        if (s.empty() && !n.empty()) { if (NameRule(a, n, false, z)) s = L"→ 검사에서 건너뜁니다."; else { size_t p = n.find_last_of(L'.'); wstr st = p == wstr::npos || !p ? n : n.substr(0, p); bool hit = NameRule(b, st, true, z); s = L"→ 검사합니다.\n" + (hit ? L"→ 비교할 때 쓰는 이름: " + (z.empty() ? wstr(L"(모두 지워짐)") : z) : wstr(L"→ 이름에서 지울 부분은 없습니다.")); } } SetDlgItemTextW(d, 106, s.c_str()); };
    switch (m) {
    case WM_INITDIALOG:
        SetWindowTextW(d, L"이름 규칙 (정규식)"); SetDlgItemTextW(d, 101, L"건너뛸 파일·폴더 이름"); SetDlgItemTextW(d, 102, L"예) 샘플|미리보기   → 이름에 '샘플'이나 '미리보기'가 있으면 검사하지 않음\n예) \\.(srt|nfo)$   → 끝이 .srt 나 .nfo 인 파일은 검사하지 않음"); SetDlgItemTextW(d, 103, L"이름과 회차를 비교할 때 지울 부분"); SetDlgItemTextW(d, 104, L"예) \\[.*?\\]|@\\S+   → [완결] 이나 @작가명 을 빼고 비교함\n본문이 같은지는 이 규칙과 상관없이 늘 내용으로 가립니다."); SetDlgItemTextW(d, 105, L"파일 이름을 넣어 시험해 보기 (저장하지 않음)"); SetDlgItemTextW(d, 204, L"모두 비우기"); SetDlgItemTextW(d, IDOK, L"확인"); SetDlgItemTextW(d, IDCANCEL, L"취소");
        SetDlgItemTextW(d, 201, g_o.skipName.c_str()); SetDlgItemTextW(d, 202, g_o.dropName.c_str()); SetDlgItemTextW(d, 203, L"[완결] 하늘 1-44 @작가.txt"); for (int i : {201, 202}) SendDlgItemMessageW(d, i, EM_SETLIMITTEXT, 300, 0); look(); return TRUE;
    case WM_COMMAND: if (HIWORD(w) == EN_CHANGE) { look(); return TRUE; } if (LOWORD(w) == 204) { SetDlgItemTextW(d, 201, L""); SetDlgItemTextW(d, 202, L""); return TRUE; }
        if (LOWORD(w) == IDOK) { if (!IsWindowEnabled(GetDlgItem(d, IDOK))) return TRUE; g_o.skipName = get(201); g_o.dropName = get(202); EndDialog(d, 1); return TRUE; } if (LOWORD(w) == IDCANCEL) { EndDialog(d, 0); return TRUE; }
    } return FALSE;
}
static void Click(const Hit& h) {
    auto opts = [](std::initializer_list<const wchar_t*> v) { std::vector<std::pair<wstr, int>> m; int i = 0; for (auto s : v) m.push_back({s, i++}); return m; }; bool dirty = false; int k;
    if (g_busy && h.id != H_SCAN && h.id != H_THEME && h.id != H_ABOUT && h.id != H_QOPEN && h.id != H_OPTS && h.id != H_MORE) return;
    switch (h.id) {
    case H_ADD: { std::vector<wstr> v; PickFolder(L"검사할 폴더 고르기 (여러 개를 함께 고를 수 있습니다)", &v); if (!v.empty()) AddMany(v); return; }
    case H_ROOTDEL: if (h.arg < (int)g_o.roots.size()) g_o.roots.erase(g_o.roots.begin() + h.arg); g_rootSel = -1; if (g_o.roots.empty()) { GoHome(); return; } dirty = true; break;
    case H_ROOTKIND: k = DropMenu(opts({L"검사 - 비교하고 정리", L"보호 - 비교만 하고 절대 옮기지 않음", L"제외 - 건너뜀", L"목록에서 빼기"}), h.r, g_o.roots[h.arg].kind); if (k == 3) { g_o.roots.erase(g_o.roots.begin() + h.arg); g_rootSel = -1; dirty = true; } else if (k >= 0) { g_o.roots[h.arg].kind = k; dirty = true; } break;
    case H_HOME: GoHome(); return;
    case H_LAST: ShowLast(); return;
    case H_HEAD: g_flip = g_sort == h.arg && !g_flip; g_sort = h.arg; g_top = 0; BuildRows(false); break;
    case H_RULE: if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(200), g_wnd, RuleProc, 0) == 1) dirty = true; break;
    case H_PART: if (g_stop.part) { g_r = std::move(g_stop.part); DropStop(); g_scanned = true; g_top = 0; BuildRows(false); Recount(); g_status = L"멈춘 데까지 찾은 결과입니다. 이것만 먼저 정리해도 되고, [이어서 검사]로 끝까지 찾을 수도 있습니다."; } break;
    case H_CMP: { std::vector<wchar_t> b(65536); OPENFILENAMEW f = {}; f.lStructSize = sizeof f; f.hwndOwner = g_wnd; f.lpstrTitle = L"비교할 파일을 두 개 이상 고르세요 (Ctrl을 누른 채 고르기)"; f.lpstrFilter = L"모든 파일 (*.*)\0*.*\0"; f.lpstrFile = &b[0]; f.nMaxFile = 65536; f.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST; if (!GetOpenFileNameW(&f)) return;
        std::vector<wstr> v; wstr d = &b[0]; const wchar_t* q = &b[0] + d.size() + 1; if (!*q) v.push_back(d); else for (; *q; q += wcslen(q) + 1) v.push_back(d + (d.back() == L'\\' ? L"" : L"\\") + q); if (v.size() < 2) { f.lpstrTitle = L"비교할 다른 파일을 고르세요"; std::fill(b.begin(), b.end(), 0); f.Flags &= ~OFN_ALLOWMULTISELECT; if (!GetOpenFileNameW(&f)) return; if (LowerW(&b[0]) == LowerW(v[0])) { Ask(L"같은 파일을 두 번 골랐습니다.", L"서로 다른 파일을 골라 주세요.", MB_ICONINFORMATION); return; } v.push_back(&b[0]); } Compare(v); return; }
    case H_ROOTSEL: if (g_r) { g_rootSel = g_rootSel == h.arg ? -1 : h.arg; g_top = 0; g_tab = -1; BuildRows(false); g_status = g_rootSel >= 0 ? L"'" + FolderName(g_o.roots[g_rootSel].path) + L"' 폴더의 결과만 보고 있습니다. 다시 누르면 모두 보입니다." : L"모든 폴더의 결과를 보고 있습니다."; } else if (SameRoots()) { ShowLast(); return; } else { DoScan(); return; } break;
    case H_ROOTS: if (h.arg == 1) { std::vector<std::pair<wstr, int>> m; for (size_t i = 0; i < g_o.roots.size(); ++i) m.push_back({(g_o.roots[i].kind == 1 ? L"[보호] " : g_o.roots[i].kind == 2 ? L"[제외] " : L"") + g_o.roots[i].path, (int)i}); k = DropMenu(m, h.r); if (k >= 0) { Hit q = h; q.arg = k; q.id = H_ROOTKIND; Click(q); return; } } break;
    case H_OPTS: g_optsOpen = !g_optsOpen; SaveSettings(); break;
    case H_MORE: { k = DropMenu({{L"보관 폴더 열기", 1}, {L"지난 정리 비우기 (휴지통으로)…", g_busy ? -1 : 6}, {L"", 0}, {L"결과 목록 저장…", g_r && !g_r->groups.empty() && !g_busy ? 2 : -1}, {L"파일끼리 비교…", g_busy ? -1 : 3}, {L"", 0}, {L"화면 색 바꾸기…", 4}, {L"초기화…", g_busy ? -1 : 7}, {L"사용법", 5}}, h.r); if (k == 6) { EmptyPast(h.r); return; } if (k == 7) { k = DropMenu({{L"설정을 처음 상태로", 1}, {L"지난 결과와 기억 파일 지우기", 2}, {L"'중복 아님' 표시 모두 지우기", g_o.ignored.empty() ? -1 : 3}, {L"", 0}, {L"모두 처음 상태로", 4}}, h.r); if (k > 0) Reset(k); return; } Hit q = h; q.arg = 0; q.id = k == 1 ? H_QOPEN : k == 2 ? H_EXPORT : k == 3 ? H_CMP : k == 4 ? H_THEME : k == 5 ? H_ABOUT : H_NONE; if (q.id) Click(q); return; }
    case H_SCAN: DoScan(); return; case H_UNDO: DoUndo(h.r); return; case H_EXPORT: Export(); return; case H_ABOUT: About(); return; case H_MOVE: DoMove(); return;
    case H_QOPEN: { auto v = RecoverDirs(); if (v.empty()) { g_status = L"아직 옮긴 파일이 없습니다."; break; } k = 0; if (v.size() > 1) { std::vector<std::pair<wstr, int>> m; for (size_t i = 0; i < v.size(); ++i) m.push_back({v[i], (int)i}); k = DropMenu(m, h.r); } if (k >= 0) ShellExecuteW(g_wnd, L"open", v[k].c_str(), nullptr, nullptr, SW_SHOWNORMAL); break; }
    case H_THEME: k = DropMenu({{L"청회색 (기본)", 1}, {L"미색", 3}, {L"어두운 색", 2}, {L"", 0}, {L"Windows 설정 따르기", 0}}, h.r, g_theme); if (k >= 0) { g_theme = k; ApplyTheme(); SaveSettings(); } break;
    case H_CAT: g_o.cats[h.arg] = !g_o.cats[h.arg]; dirty = true; break; case H_SUB: g_o.sub = !g_o.sub; dirty = true; break; case H_NAME: g_o.byName = !g_o.byName; dirty = true; break; case H_PROG: g_o.skipProgram = !g_o.skipProgram; dirty = true; break;
    case H_NEAR: k = DropMenu(opts({kNear[0], kNear[1], kNear[2], kNear[3]}), h.r, g_o.nearLevel); if (k >= 0) { g_o.nearLevel = k; dirty = true; } break;
    case H_KEEP: k = DropMenu(opts({kKeep[0], kKeep[1], kKeep[2], kKeep[3], kKeep[4]}), h.r, g_o.keepRule); if (k >= 0) { g_o.keepRule = k; dirty = true; } break;
    case H_MIN: { std::vector<std::pair<wstr, int>> m; int c = 0; for (int i = 0; i < 6; ++i) { m.push_back({kMin[i].s, i}); if (kMin[i].v == g_o.minSize) c = i; } k = DropMenu(m, h.r, c); if (k >= 0) { g_o.minSize = kMin[k].v; dirty = true; } break; }
    case H_QUAR: {
        k = DropMenu({{L"자동 - 내장 드라이브는 그 안에, USB·외장하드는 앱 폴더로", 0}, {L"앱 폴더 - 모두 " + AppRecover(), 1}, {L"같은 드라이브 - 바로 끝나지만 공간은 비운 뒤에 생김", 3}, {L"", 0}, {L"폴더 직접 고르기…", 9}, {g_o.quarantine.empty() ? L"직접 고른 폴더 없음" : g_o.quarantine, g_o.quarantine.empty() ? -1 : 2}}, h.r, g_recMode); if (k < 0) break;
        if (k == 9) { wstr p = PickFolder(L"옮긴 파일을 모아 둘 보관 폴더"); if (p.empty()) break; while (p.size() > 3 && p.back() == L'\\') p.pop_back(); auto bad = SafeFolderProblem(p); if (!bad.empty() || !CanWrite(p)) { Ask(L"이 폴더는 쓸 수 없습니다.", p + L"\n\n파일을 만들 수 있는 다른 폴더를 골라 주세요.", MB_ICONWARNING); break; } wstr nm = p.substr(p.find_last_of(L'\\') + 1); if (!IsRecoverName(nm)) p += (p.back() == L'\\' ? L"" : L"\\") + wstr(kRecoverName); g_o.quarantine = p; k = 2; }
        g_recMode = k; SaveSettings(); g_status = L"보관 폴더: " + (k == 2 ? g_o.quarantine : k == 1 ? AppRecover() : k == 3 ? L"파일이 있던 드라이브 안" : L"자동"); break; }
    case H_TAB: g_tab = h.arg; g_top = 0; BuildRows(false); break; case H_VIEW: { std::vector<std::pair<wstr, int>> m; for (int i = 0; i < 4; ++i) m.push_back({(g_view == i ? L"✓ " : L"    ") + wstr(kView[i]), i}); m.push_back({L"", 0}); for (int i = 0; i < 6; ++i) m.push_back({(g_sort == i ? L"✓ " : L"    ") + wstr(kSort[i]), 10 + i}); k = DropMenu(m, h.r); if (k >= 0) { if (k < 10) g_view = k; else { g_sort = k - 10; g_flip = false; } g_top = 0; BuildRows(false); } break; } 
    case H_PICK: k = DropMenu({{L"자동 추천대로 고르기", 0}, {L"모두 풀기", 1}, {L"", 0}, {L"더 고르기: 풀어 둔 폴더가 있는 압축", 4}, {L"더 고르기: 99% 이상 같은 문서(txt)", 5}, {L"더 고르기: 회차가 더 긴 파일에 들어가는 것 (1-23 / 1-44, 본문은 다를 수 있음)", 6}, {L"", 0}, {L"지금 보이는 묶음만 추천대로", 2}, {L"지금 보이는 묶음만 풀기", 3}}, h.r); if (k >= 0) PickAll(k); break; case H_OPENDIR: g_open[h.arg] = !g_open[h.arg]; BuildRows(); break; case H_CHECK: g_cur = h.arg; g_pvTop = 0; Toggle(h.arg); return;
    }
    if (dirty) { DropStop(); SaveSettings(); if (g_r) g_status = L"바뀐 설정은 다시 검사하면 반영됩니다."; } Redraw();
}
static const Hit* At(int x, int y) { POINT p = {x, y}; for (size_t i = g_hits.size(); i-- > 0;) if (PtInRect(&g_hits[i].r, p)) return &g_hits[i]; return nullptr; }
static void Cur(int n, int dir) { if (g_rows.empty()) return; n = std::max(0, std::min(n, (int)g_rows.size() - 1)); while (n >= 0 && n < (int)g_rows.size() && g_rows[n].t == RT_HEAD) n += dir; if (n < 0) { g_top = 0; Redraw(); return; } if (n >= (int)g_rows.size()) return; g_cur = n; g_pvTop = 0; if (n < g_top) g_top = n > 0 && g_rows[n - 1].t == RT_HEAD ? n - 1 : n; if (n >= g_top + g_page) g_top = n - g_page + 1; Redraw(); }

static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT p; HDC d = BeginPaint(h, &p); Paint(d); EndPaint(h, &p); return 0; }
    case WM_SIZE: Redraw(); return 0;
    case WM_GETMINMAXINFO: { auto* q = (MINMAXINFO*)l; RECT a = {}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &a, 0); q->ptMinTrackSize.x = std::min(S(1060), std::max(S(760), W(a))); q->ptMinTrackSize.y = std::min(S(600), std::max(S(480), H(a))); return 0; }  // 작은 노트북·큰 배율에서도 화면 밖으로 나가지 않게
    case WM_CTLCOLOREDIT: SetTextColor((HDC)w, C.ink); SetBkColor((HDC)w, C.paper); return (LRESULT)g_brPaper;
    case WM_COMMAND: if ((HWND)l == g_find && HIWORD(w) == EN_CHANGE) { wchar_t b[256]; GetWindowTextW(g_find, b, 256); g_filter = b; g_top = 0; BuildRows(); if (g_cur >= g_page && g_page > 0) g_top = std::max(0, g_cur - g_page / 2); Redraw(); } return 0;
    case WM_TIMER: if (g_busy) Redraw(); return 0;
    case WM_DROPFILES: { HDROP d = (HDROP)w; UINT n = DragQueryFileW(d, 0xFFFFFFFF, nullptr, 0); std::vector<wstr> v; for (UINT i = 0; i < n; ++i) { UINT z = DragQueryFileW(d, i, nullptr, 0); wstr s(z + 1, 0); DragQueryFileW(d, i, &s[0], z + 1); s.resize(z); v.push_back(s); } DragFinish(d); if (!g_busy) AddMany(v); return 0; }
    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l); if (g_drag) { int rng = H(g_sbTrack) - H(g_sbThumb); if (rng > 0) g_top = (int)((double)(y - g_dragOff - g_sbTrack.top) * ((int)g_rows.size() - g_page) / rng + .5); g_top = std::max(0, std::min(g_top, (int)g_rows.size() - g_page)); Redraw(); return 0; }
        if (g_split) { RECT c; GetClientRect(h, &c); g_pvW = std::max(150, std::min(700, MulDiv(c.right - S(10) - x, 1000, std::max<int>(1, c.right - S(20))))); Redraw(); return 0; }
        const Hit* q = At(x, y); Hit n = q ? *q : Hit{}; if (n.id != g_hot.id || n.arg != g_hot.arg) { g_hot = n; g_hint = n.tip ? n.tip : L""; Redraw(); } TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); return 0; }
    case WM_MOUSELEAVE: if (!g_drag && !g_split) { g_hot = {}; g_hint.clear(); Redraw(); } return 0;
    case WM_SETCURSOR: if (LOWORD(l) == HTCLIENT && (HWND)w == h) { int k = g_hot.id; SetCursor(LoadCursorW(nullptr, k == H_SPLIT ? IDC_SIZEWE : k && k != H_ROW && !(k == H_ROOTS && !g_hot.arg) && k != H_PV && k != H_SB ? IDC_HAND : IDC_ARROW)); return TRUE; } break;
    case WM_LBUTTONDOWN: { SetFocus(h); const Hit* q = At(GET_X_LPARAM(l), GET_Y_LPARAM(l)); g_down = q ? *q : Hit{}; if (g_down.id == H_ROW) { g_cur = g_down.arg; g_pvTop = 0; Redraw(); } if (g_down.id == H_SPLIT) { g_split = true; SetCapture(h); }
        if (g_down.id == H_SB) { int y = GET_Y_LPARAM(l); if (y < g_sbThumb.top || y >= g_sbThumb.bottom) { g_top += y < g_sbThumb.top ? -g_page : g_page; Redraw(); } else { g_drag = true; g_dragOff = y - g_sbThumb.top; SetCapture(h); } } return 0; }
    case WM_LBUTTONUP: { if (g_drag || g_split) { if (g_split) SaveSettings(); g_drag = g_split = false; ReleaseCapture(); Redraw(); return 0; } const Hit* q = At(GET_X_LPARAM(l), GET_Y_LPARAM(l)); if (q && q->id == g_down.id && q->arg == g_down.arg && q->id != H_ROW) { Hit c = *q; g_down = {}; Click(c); } return 0; }
    case WM_CAPTURECHANGED: g_drag = g_split = false; return 0;
    case WM_LBUTTONDBLCLK: { const Hit* q = At(GET_X_LPARAM(l), GET_Y_LPARAM(l)); if (!q) return 0; if (q->id == H_PVPIC) { OpenItem(g_r->items[q->arg].path); return 0; } if (q->id != H_ROW) return SendMessageW(h, WM_LBUTTONDOWN, w, l); const Row& r = g_rows[q->arg]; wstr p = r.t == RT_ITEM ? g_r->items[r.i].path : r.t == RT_DIR ? g_r->groups[r.g].dirs[r.i] : L""; if (!p.empty()) OpenItem(p); return 0; }
    case WM_RBUTTONUP: { const Hit* q = At(GET_X_LPARAM(l), GET_Y_LPARAM(l)); if (q && q->id == H_PVPIC && !g_busy) { for (size_t n = 0; n < g_rows.size(); ++n) if (g_rows[n].t == RT_ITEM && g_rows[n].i == q->arg) { POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ClientToScreen(h, &p); RowMenu((int)n, p); break; } return 0; } if (q && (q->id == H_ROW || q->id == H_CHECK) && !g_busy) { int n = q->arg; g_cur = n; g_pvTop = 0; Redraw(); UpdateWindow(h); POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ClientToScreen(h, &p); RowMenu(n, p); } return 0; }
    case WM_MOUSEWHEEL: { POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ScreenToClient(h, &p); static int acc = 0; acc += GET_WHEEL_DELTA_WPARAM(w); int st = acc / 40; acc -= st * 40; if (PtInRect(&g_rootsR, p)) g_folderTop = std::max(0, g_folderTop - (st > 0 ? 1 : st < 0 ? -1 : 0)); else if (PtInRect(&g_pvR, p)) g_pvTop = std::max(0, std::min(g_pvMax, g_pvTop - st * S(24))); else g_top = std::max(0, std::min(std::max(0, (int)g_rows.size() - g_page), g_top - st)); Redraw(); return 0; }
    case WM_KEYDOWN: { bool ct = GetKeyState(VK_CONTROL) < 0; if (w == VK_F5 && !g_busy) DoScan(); else if (w == VK_ESCAPE && g_busy) DoScan(); else if (g_busy) return 0; else if (ct && w == 'F' && g_r) SetFocus(g_find); else if (ct && w == 'O') { Hit q = {}; q.id = H_ADD; Click(q); } else if (ct && w == 'Z') { for (auto& q : g_hits) if (q.id == H_UNDO) { DoUndo(q.r); break; } }
        else if (w == VK_DOWN) Cur(g_cur + 1, 1); else if (w == VK_UP) Cur(g_cur - 1, -1); else if (w == VK_NEXT) Cur(g_cur + g_page, 1); else if (w == VK_PRIOR) Cur(g_cur - g_page, 1); else if (w == VK_HOME) Cur(0, 1); else if (w == VK_END) Cur((int)g_rows.size() - 1, 1); else if (w == VK_SPACE) Toggle(g_cur); else if (w == VK_F2) Rename(g_cur); else if (ct && w == 'C' && g_r && g_cur >= 0 && g_cur < (int)g_rows.size() && g_rows[g_cur].t == RT_ITEM) { CopyFileTo(g_r->items[g_rows[g_cur].i].path); Redraw(); }
        else if (w == VK_RETURN && g_cur >= 0 && g_cur < (int)g_rows.size() && g_rows[g_cur].t == RT_ITEM) OpenItem(g_r->items[g_rows[g_cur].i].path); return 0; }
    case WM_APP + 1: {
        if (g_th.joinable()) g_th.join(); KillTimer(h, 1); int k = g_busy; g_busy = 0; EnableWindow(g_find, TRUE);
        if (k == 1 || k == 4) {
            if (k == 1 && g_p.cancel && w != 2 && (!g_new || g_new->partial)) { g_stop.on = true; g_stop.stage = g_p.stage; g_stop.done = g_p.done; g_stop.total = g_p.total; g_stop.part.reset(g_new); g_new = nullptr; g_status = L"검사를 멈췄습니다. 이어서 할 수 있습니다."; Redraw(); return 0; }
            if (k == 4 && g_p.cancel) { delete g_new; g_new = nullptr; g_status = L"지난 결과 열기를 멈췄습니다."; Redraw(); return 0; }
            g_r.reset(g_new); g_new = nullptr; if (!g_r) { g_status = w == 2 ? L"메모리가 부족해 멈췄습니다. 폴더를 나누어 검사해 주세요." : k == 4 ? L"지난 결과를 열 수 없습니다. 다시 검사해 주세요." : L"검사를 멈췄습니다."; if (k == 4) g_last = LastInfo(); Redraw(); return 0; } g_scanned = true; g_top = 0; BuildRows(false); Recount();
            int look = 0; for (auto& g : g_r->groups) { bool can = false; for (int i : g.items) can |= g_r->items[i].can; look += !can; }
            g_status = (g_selCount ? L"바로 정리할 파일 " + NumText(g_selCount) + L"개를 골라 두었습니다" : wstr(L"자동으로 고른 파일은 없습니다")) + (look ? L" · 직접 볼 묶음 " + NumText(look) + L"개" : L"") + L" · 파일 " + NumText(g_r->files) + L"개 검사, " + std::to_wstring((GetTickCount() - g_t0 + 500) / 1000) + L"초"; if (k == 4) g_status = L"지난 결과입니다 (" + TimeText(g_last.when) + L"). 새 파일까지 보려면 [다시 검사]를 누르세요."; else if (!g_cmp.empty()) { if (g_cmp.size() == 2) g_status = L"고른 두 파일을 비교했습니다."; else g_status = L"고른 파일 " + NumText(g_cmp.size()) + L"개 안에서만 찾았습니다" + (g_selCount ? L" · 바로 정리할 파일 " + NumText(g_selCount) + L"개를 골라 두었습니다" : wstr(L"")); } else KeepLast(); if (k == 1 && g_r->thumbDirs) g_status += L" · 썸네일 폴더 " + NumText(g_r->thumbDirs) + L"개 건너뜀"; if (k == 1 && g_r->groups.empty() && g_r->files == 0) Ask(L"검사할 파일이 없습니다.", L"고른 폴더가 비어 있거나, 옵션에서 건너뛰기로 한 폴더뿐입니다.", MB_ICONINFORMATION); if (!g_r->errors.empty()) g_status += L" · 읽지 못한 것 " + NumText(g_r->errors.size()) + L"개"; if (g_r->badImages) g_status += L" · 이 PC에서 열 수 없는 사진 " + NumText(g_r->badImages) + L"개는 똑같은 파일만 비교"; if (g_r->cloud) g_status += L" · 내려받지 않은 클라우드 파일 " + NumText(g_r->cloud) + L"개는 건너뜀";
            if (k == 4 && (g_r->fresh || g_r->lost)) {  // 앱을 끈 사이 폴더가 달라졌음
                Redraw(); UpdateWindow(h); wstr s = g_r->fresh ? L"새로 생기거나 고친 파일 " + NumText(g_r->fresh) + L"개\n" : L""; if (g_r->lost) s += L"없어지거나 고친 파일 " + NumText(g_r->lost) + L"개\n"; s += L"\n없어지거나 고친 파일은 목록에서 이미 뺐습니다." + wstr(g_r->fresh ? L" 새 파일까지 비교하려면 다시 검사해야 합니다." : L"") + L"\n\n지금 다시 검사할까요?";
                if (Ask(L"지난 검사 뒤에 폴더의 파일이 달라졌습니다.", s, MB_YESNO | MB_ICONINFORMATION | (g_r->fresh ? 0 : MB_DEFBUTTON2)) == IDYES) { DoScan(); return 0; }
            }
        } else {
            MoveReport& q = g_rep; if (k == 2) { std::vector<char> gone(g_r->items.size(), 0); for (int i : q.movedItems) gone[i] = 1; Prune(*g_r, gone, q.staleItems);
                BuildRows(false); Recount(); KeepLast(); }
            else { ClearResult(); g_cmp.clear(); DeleteFileW(LongPath(LastFile()).c_str()); g_last = LastInfo(); }  // 되돌리면 지난 결과는 맞지 않으므로 버림
            g_status = !q.moved ? wstr(k == 2 ? L"옮긴 파일이 없습니다" : L"되돌린 파일이 없습니다") : NumText(q.moved) + (k == 2 ? L"개를 보관 폴더로 옮겼습니다 (" : L"개를 원래 자리로 되돌렸습니다 (") + SizeText(q.bytes) + L")"; if (g_p.cancel) g_status = (k == 2 ? L"중간에 멈췄습니다. 나머지는 그대로 있습니다 · " : L"중간에 멈췄습니다. 나머지는 [되돌리기]로 이어서 할 수 있습니다 · ") + g_status; Redraw(); UpdateWindow(h);
            if (!q.errors.empty()) Ask(g_status, (q.failed ? L"옮기지 못함 " + NumText(q.failed) + L"개\n" : L"") + (q.skipped ? L"안전을 위해 건너뜀 " + NumText(q.skipped) + L"개\n" : L"") + L"\n" + ErrList(q.errors), MB_ICONWARNING);
        } Redraw(); return 0; }
    case WM_APP + 3: { u64* q = (u64*)l; if (!g_busy && !g_scanned) { g_status = L"보관 폴더에 옮겨 둔 파일 " + NumText(q[0]) + L"개(" + SizeText(q[1]) + L")가 있습니다. 확인한 뒤 비우면 공간이 생깁니다."; Redraw(); } delete[] q; return 0; }
    case WM_APP + 2: { Pic* x = (Pic*)l; bool used = false; for (auto& q : g_pics) if (q.path == x->path && q.mode == x->mode && !q.ready) { q = *x; used = true; } if (!used && x->b) DeleteObject(x->b); delete x; Redraw(); return 0; }
    case WM_ACTIVATE: if (LOWORD(w) != WA_INACTIVE) PostMessageW(h, WM_APP + 4, 0, 0); break;
    case WM_APP + 4: Refresh(); return 0;
    case WM_COPYDATA: { auto* d = (COPYDATASTRUCT*)l; if (d->dwData != 0x59464331 || !d->lpData || d->cbData > (4u << 20)) return FALSE; if (g_busy || !IsWindowEnabled(h)) { g_status = L"지금 하는 일이 끝난 뒤에 다시 넣어 주세요."; Redraw(); return TRUE; } auto* s = new wstr((const wchar_t*)d->lpData, d->cbData / 2); if (!PostMessageW(h, WM_APP + 5, 0, (LPARAM)s)) delete s; return TRUE; }
    case WM_APP + 5: { std::unique_ptr<wstr> s((wstr*)l); std::vector<wstr> v; size_t i = 0; while (i < s->size()) { size_t e = s->find(L'\n', i); if (e == wstr::npos) e = s->size(); if (e > i) v.push_back(s->substr(i, e - i)); i = e + 1; } if (!v.empty() && !g_busy) AddMany(v); return 0; }
    case WM_SETTINGCHANGE: if (g_theme == 0) { ApplyTheme(); Redraw(); } break;
    case WM_CLOSE: if (g_busy >= 2 && Ask(L"파일을 옮기는 중입니다. 멈추고 끝낼까요?", L"이미 옮긴 파일은 나중에 되돌릴 수 있습니다.", MB_OKCANCEL | MB_ICONWARNING) != IDOK) return 0; g_p.cancel = true; if (g_th.joinable()) g_th.join(); KeepLast(); SaveSettings(); DestroyWindow(h); return 0;
    case WM_ENDSESSION: if (w) { g_p.cancel = true; if (g_th.joinable()) g_th.join(); SaveSettings(); } return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static WNDPROC g_editProc;
static LRESULT CALLBACK FindProc(HWND h, UINT m, WPARAM w, LPARAM l) { if (m == WM_KEYDOWN && (w == VK_ESCAPE || w == VK_DOWN || w == VK_RETURN)) { if (w == VK_ESCAPE) SetWindowTextW(h, L""); SetFocus(g_wnd); return 0; } if (m == WM_CHAR && (w == 27 || w == 13)) return 0; if (m == WM_MOUSEWHEEL) return SendMessageW(g_wnd, m, w, l); return CallWindowProcW(g_editProc, h, m, w, l); }

static bool HandOver() {  // 이미 떠 있으면 그 창을 앞으로 내고, 받은 폴더·파일을 넘김. 창이 둘이면 같은 설정과 기록을 함께 써서 엉킬 수 있음
    CreateMutexW(nullptr, FALSE, L"Local\\YamoonFileCleaner.One"); if (GetLastError() != ERROR_ALREADY_EXISTS) return false;
    HWND w = nullptr; for (int i = 0; i < 50 && !(w = FindWindowW(L"YamoonFileCleaner", nullptr)); ++i) Sleep(100); if (!w) return false;  // 막 켜지는 중이면 잠시 기다림
    DWORD id = 0; GetWindowThreadProcessId(w, &id); AllowSetForegroundWindow(id); if (IsIconic(w)) ShowWindowAsync(w, SW_RESTORE); HWND top = GetLastActivePopup(w); SetForegroundWindow(top ? top : w);
    int n = 0; LPWSTR* v = CommandLineToArgvW(GetCommandLineW(), &n); wstr s; for (int i = 1; i < n; ++i) { wchar_t b[32768]; DWORD k = GetFullPathNameW(v[i], 32768, b, nullptr); s += (k && k < 32768 ? wstr(b) : wstr(v[i])) + L"\n"; } LocalFree(v);
    if (!s.empty()) { COPYDATASTRUCT d = {0x59464331, (DWORD)(s.size() * 2), &s[0]}; DWORD_PTR r; SendMessageTimeoutW(w, WM_COPYDATA, 0, (LPARAM)&d, SMTO_ABORTIFHUNG, 3000, &r); } return true;
}
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR, int show) {
    if (HandOver()) return 0;
    g_inst = hi; CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); INITCOMMONCONTROLSEX ic = {sizeof ic, ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic); G::GdiplusStartupInput gi; ULONG_PTR tk; G::GdiplusStartup(&tk, &gi, nullptr); HDC d = GetDC(nullptr); g_dpi = GetDeviceCaps(d, LOGPIXELSX); ReleaseDC(nullptr, d);
    wchar_t b[32768]; GetModuleFileNameW(nullptr, b, 32768); g_exeDir = b; g_exeDir = g_exeDir.substr(0, g_exeDir.find_last_of(L'\\')); if (!CanWrite(g_exeDir)) { wchar_t a[MAX_PATH]; if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, a))) { CreateDirectoryW((wstr(a) + L"\\YamoonFileCleaner").c_str(), nullptr); g_exeDir = wstr(a) + L"\\YamoonFileCleaner"; } }
    auto F = [](int pt, int wt) { return CreateFontW(-MulDiv(pt, g_dpi, 720), 0, 0, 0, wt, 0, 0, 0, HANGUL_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"맑은 고딕"); }; g_f = F(95, FW_NORMAL); g_fb = F(95, FW_BOLD); g_ft = F(135, FW_BOLD); g_fs = F(85, FW_NORMAL);
    LoadSettings(); ApplyTheme(); WNDCLASSW wc = {}; wc.style = CS_DBLCLKS; wc.lpfnWndProc = Proc; wc.hInstance = hi; wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1)); wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.lpszClassName = L"YamoonFileCleaner"; RegisterClassW(&wc);
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT, ww = S(1320), hh = S(820), mx = 0; int a[5]; if (swscanf(IniGet(L"window", L"").c_str(), L"%d,%d,%d,%d,%d", a, a + 1, a + 2, a + 3, a + 4) == 5) { RECT r = RC(a[0] - 100000, a[1] - 100000, a[0] - 100000 + a[2], a[1] - 100000 + a[3]); if (MonitorFromRect(&r, MONITOR_DEFAULTTONULL)) { x = r.left; y = r.top; ww = a[2]; hh = a[3]; mx = a[4]; } } else { RECT r; SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0); ww = std::min(ww, W(r)); hh = std::min(hh, H(r)); }
    g_wnd = CreateWindowExW(WS_EX_ACCEPTFILES, L"YamoonFileCleaner", kApp, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y, ww, hh, nullptr, nullptr, hi, nullptr); g_find = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, g_wnd, nullptr, hi, nullptr); SendMessageW(g_find, WM_SETFONT, (WPARAM)g_f, 0); g_editProc = (WNDPROC)SetWindowLongPtrW(g_find, GWLP_WNDPROC, (LONG_PTR)FindProc); ApplyTheme();
    int n = 0; LPWSTR* v = CommandLineToArgvW(GetCommandLineW(), &n); std::vector<wstr> ad; for (int i = 1; i < n; ++i) ad.push_back(v[i]); LocalFree(v); ShowWindow(g_wnd, mx ? SW_SHOWMAXIMIZED : show); if (!ad.empty()) AddMany(ad); CountLeft();
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); } G::GdiplusShutdown(tk); CoUninitialize(); return 0;
}
