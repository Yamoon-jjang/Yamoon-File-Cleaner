// 야문 파일 정리기 - 화면 (Win32, 한 창에 직접 그림)
#include "rename.h"
#include "name_ui.h"
#include "dup_select.h"
#if __has_include("build_info.h")
#include "build_info.h"
#else
#define BUILD_NO 0
#define BUILD_SHA L""
#define BUILD_UTC 0LL
#endif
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
static const wchar_t kApp[] = L"야문 파일 정리기", kVersion[] = L"2.4", kIniName[] = L"YamoonFileCleaner.ini";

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
static int g_mode = 0;  // 0 중복 정리, 1 파일명 일괄 변경. 켤 때는 늘 중복 정리
static int g_busy = 0;  // 1 찾는 중, 2 옮기는 중, 3 되돌리는 중, 4 지난 결과 여는 중, 5 이름 목록 만드는 중, 6 이름 변경·이동·복사 중, 7 그것을 되돌리는 중, 8 파일 정보 읽는 중
static wstr g_afterLoad;  // 목록을 새로 만든 뒤 보여 줄 말
static wstr g_status = L"폴더를 넣고 [검사 시작]을 누르세요.", g_hint;
static DWORD g_t0 = 0;
static bool g_scanSettingsPending = false;  // 화면의 결과는 이전 검사 기준으로 만든 것
static bool g_scanned = false, g_live = false;  // 검사를 했는가, 이번에 검사한 결과인가(지난 결과에는 짝이 없는 파일이 들어 있지 않음)
static struct { bool on = false; int stage = 0; u64 done = 0, total = 0; std::unique_ptr<Result> part; } g_stop;  // 검사를 멈춘 자리
static std::vector<Root> g_resRoots;  // 지금 결과를 얻은 폴더 (그 뒤 폴더 목록을 바꿔도 그대로)
enum RowType { RT_HEAD, RT_ITEM, RT_DIR };
struct Row { RowType t; int g, i; };
static std::vector<Row> g_rows;
static std::vector<char> g_dupDisplay; // 실제로 목록에 표시하는 파일
static std::vector<char> g_dupScope; // 현재 필터에 직접 맞는 파일(비교용 짝·스크롤과 구분)
static std::vector<int> g_moveHeld; // 현재 필터만 정리할 때 나머지 체크 복원용
static int g_scopeSelected = 0, g_scopeCount = 0;
static std::map<int, bool> g_open;      // 폴더째 묶음을 펼쳤는가
static std::vector<wstr> g_cmp;   // 고른 파일끼리만 비교할 때 그 파일들
struct Past { wstr file; LastInfo li; u64 bytes = 0; bool cmp() const { return !li.roots.empty() && li.roots[0].kind == 3; } };  // 저장해 둔 지난 결과 하나. 파일끼리 비교한 것은 그 파일들을 kind 3 으로 적어 둠
static std::vector<Past> g_past; static wstr g_pastNow; static bool g_pastPart = false;  // 최근 것부터, 지금 열려 있는 결과의 파일, 없어진 폴더가 있어 일부만 열었는가
static int g_rootSel = -1;       // 이 폴더의 결과만 보기
static bool g_optsOpen = true;  // 시작할 때 옵션 표시; 실행 중에는 접을 수 있음
static int g_top = 0, g_cur = -1, g_tab = -1, g_view = 0, g_sort = 0, g_folderTop = 0, g_pvTop = 0, g_pvMax = 0, g_page = 10;
static int g_pvW = 300, g_pvW2 = 620;  // 비교 칸 폭 (본문 폭에 대한 천분율. 창 크기를 따라감). 2는 파일 두 개를 비교할 때
static u64 g_selBytes = 0; static int g_selCount = 0, g_catCount[C_N] = {}, g_autoCount = 0;
static wstr g_filter;
static wstr g_exeDir;
static int g_recMode = 0;  // 보관 폴더: 0 자동, 1 앱 폴더, 2 직접 고른 폴더, 3 파일과 같은 드라이브
static std::vector<wstr> g_dest;     // 다른 폴더로 보낼 때 최근에 쓴 받는 곳
static std::vector<wstr> g_recUsed;  // 지금까지 쓴 보관 폴더 (되돌리기 목록에 씀)
static wstr RecoverText();

enum Id { H_NONE, H_ADD, H_ROOTKIND, H_ROOTDEL, H_SCAN, H_UNDO, H_QOPEN, H_EXPORT, H_THEME, H_ABOUT, H_CAT, H_SUB, H_NEAR, H_KEEP, H_NAME, H_QUAR, H_MIN, H_PROG,
          H_TAB, H_VIEW, H_PICK, H_ROW, H_CHECK, H_OPENDIR, H_MOVE, H_SB, H_SPLIT, H_ROOTS, H_PV, H_PVPIC, H_OPTS, H_MORE, H_HOME, H_CMP, H_LAST, H_PART, H_RULE, H_HEAD, H_ROOTSEL,
          H_MODE, H_SEND, H_DUP_SELECT, H_DUP_CLEAR, H_DUP_SHOW, H_DUP_KEEP, H_DUP_TRASH, H_DUP_GROUP, H_QUICK, H_SAVED, H_STBG, H_STEP, H_STON, H_STUP, H_STDN, H_STDEL, H_STADD, H_STCLR, H_FC, H_FK, H_FX, H_FB, H_FMORE, H_FSCOPE, H_FCOND, H_NTAB, H_NVIEW, H_NHEAD, H_NALL, H_NROW, H_NCHECK, H_NPICK, H_NGO, H_NFILES, H_ADV, H_NWHAT, H_NSUB, H_NCLASH, H_NKEEP, H_CHIP, H_COL, H_FINDX, H_NEW, H_NOVOPT, H_NCAT, H_NQUICKOP, H_NSELECT, H_NCLEAR, H_NSHOW };
struct Hit { RECT r; int id, arg; const wchar_t* tip; };
static struct { bool on = false; std::vector<wstr> v; RECT r = {}; } g_tip;  // 목록의 줄에 마우스를 올리면 뜨는 말풍선: 잘린 이름과 폴더를 모두 보여 줌
static std::vector<Hit> g_hits;
static Hit g_hot = {}, g_down = {};
static RECT g_listR, g_sbTrack, g_sbThumb, g_rootsR, g_pvR;
static int g_colA = 465, g_colB = 474, g_colL = 0, g_colW = 1, g_colX = 0;  // 이름 칸의 너비(뒤 칸과 합친 것에 대한 천분율): 중복 목록, 이름 목록. 뒤 셋은 지금 그린 자리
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
static wstr MidCut(const wstr& t, int w, HFONT f) {  // 긴 이름은 가운데를 줄임: 회차나 번호처럼 다른 점이 끝에 있는 이름이 많음
    int full = TW(t, f); if (full <= w || w <= 0 || t.size() < 6) return t; size_t n = std::max<size_t>(3, t.size() * w / full); for (; n > 3; --n) { size_t b = n * 45 / 100, a = n - b, z = t.size() - b; if (a && t[a - 1] >= 0xD800 && t[a - 1] < 0xDC00) --a; if (z < t.size() && t[z] >= 0xDC00 && t[z] < 0xE000) ++z; wstr o = t.substr(0, a) + L"…" + t.substr(z); if (TW(o, f) <= w) return o; } return t;
}
static void Add(const RECT& r, int id, int arg = 0, const wchar_t* tip = nullptr) { g_hits.push_back({r, id, arg, tip}); }
enum Ico { I_NONE, I_FOLDER, I_PLAY, I_UNDO, I_LIST, I_MOON, I_INFO, I_X, I_LOCK, I_DOWN, I_SEARCH, I_CHECK, I_STOP, I_BOX, I_EYE, I_RIGHT, I_GEAR, I_MORE, I_UP, I_HOME, I_TWO, I_PEN, I_PLUS, I_SEND, I_BACK };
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
    case I_PEN: L({2.5, 13.5, 3.4f, 10.2f, 10.8f, 2.8f, 13.2f, 5.2f, 5.8f, 12.6f}, true); L({9.2f, 4.4f, 11.6f, 6.8f}); break;
    case I_BACK: L({7, 3.5, 2.5, 8, 7, 12.5}); L({2.5, 8, 13.5, 8}); break;
    case I_PLUS: L({8, 3, 8, 13}); L({3, 8, 13, 8}); break;
    case I_SEND: L({1.5, 12.5, 1.5, 3.5, 5.5, 3.5, 7, 5.5, 13, 5.5}); L({5, 9.5, 14, 9.5}); L({11, 6.5, 14, 9.5, 11, 12.5}); break;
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
static const wchar_t* const kUICatName[C_N] = {L"사진", L"문서", L"압축", L"영상·음악", L"기타"};
static const wchar_t* const kNear[] = {L"찾지 않음", L"매우 비슷한 것만", L"비슷한 것까지", L"넓게 (회전 포함)"};
static const wchar_t* const kKeep[] = {L"자동 추천", L"최신 파일 우선", L"오래된 파일 우선", L"위쪽 폴더 우선", L"짧은 경로 우선", L"큰 파일 우선"};
static const struct { u64 v; const wchar_t* s; } kMin[] = {{1, L"모든 크기 (빈 파일 제외)"}, {1024, L"1KB 이상"}, {10240, L"10KB 이상"}, {102400, L"100KB 이상"}, {1048576, L"1MB 이상"}, {104857600, L"100MB 이상"}};
static const wchar_t* const kView[] = {L"전체 보기", L"자동 추천 파일", L"확인 필요", L"별도 촬영 사진 제외", L"파일 완전 동일", L"본문 비교 (내부)", L"다른 파일에 포함", L"선택 파일과 비교 대상"};
static const wchar_t* const kSort[] = {L"자동 추천 먼저", L"중복 용량 큰 순", L"이름 순", L"폴더 순", L"크기 순", L"수정일 순"}; static bool g_flip = false;  // g_flip: 제목 줄을 한 번 더 눌러 거꾸로
static const wchar_t* const kStage[] = {L"준비하는 중", L"파일 목록을 만드는 중", L"똑같은 파일을 찾는 중", L"글의 본문을 비교하는 중", L"사진을 비교하는 중", L"압축 속을 비교하는 중", L"결과를 정리하는 중", L"파일을 옮기는 중", L"지난 결과를 확인하는 중", L"파일 이름을 바꾸는 중", L"파일을 이동하는 중", L"파일을 복사하는 중", L"파일 정보를 읽는 중", L"본문에서 회차를 읽는 중"}; static const int kStageN = 13;

// ---------------------------------------------------------------- 결과 줄
static void Recount() {
    g_selBytes = 0; g_selCount = 0; g_autoCount = 0; g_scopeSelected = 0; if (!g_r) return;
    for (auto& g : g_r->groups) for (int i : g.items) { auto& x = g_r->items[i]; if (x.sel && !x.prot) { ++g_selCount; g_selBytes += x.size; g_scopeSelected += DupSelect::In(g_dupScope, i); } if (x.can && !x.prot) ++g_autoCount; }
}
static wstr LowerN(const wstr& s); static wstr LowerW(wstr s) { if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
static wstr LowerN(const wstr& s) { return LowerW(Nfc(s)); }
static u64 GroupSave(const Group& g) { u64 s = 0; for (int i : g.items) { auto& x = g_r->items[i]; if (x.rel != R_KEEP) s += x.size; } return s; }
static bool HasGroups() { if (g_r) for (auto& g : g_r->groups) if (!g.items.empty()) return true; return false; }
static void BuildRows(bool keepCur = true) {
    Row cur = {RT_HEAD, -1, -1}; if (keepCur && g_cur >= 0 && g_cur < (int)g_rows.size()) cur = g_rows[g_cur];
    g_rows.clear(); g_dupScope.clear(); g_dupDisplay.clear(); g_scopeCount = g_scopeSelected = 0; g_cur = -1; std::fill(g_catCount, g_catCount + C_N, 0); if (!g_r) return;
    g_view = DupSelect::AfterSelectionView(*g_r, g_view);
    g_dupScope.resize(g_r->items.size(), 0); g_dupDisplay.resize(g_r->items.size(),0);
    std::vector<int> v; wstr f = LowerN(g_filter), rp;
    if (g_rootSel >= 0 && g_rootSel < (int)g_o.roots.size()) { rp = LowerW(g_o.roots[g_rootSel].path); if (!rp.empty() && rp.back() != L'\\') rp += L'\\'; }
    for (size_t k = 0; k < g_r->groups.size(); ++k) {
        Group& g = g_r->groups[k]; if (g.items.empty()) continue;
        bool any = false;
        for (int i : g.items) {
            const Item& x = g_r->items[i];
            if (!(DupSelect::Matches(x, g_view) || (g_view == DupSelect::NoOtherShot && g.items.size() == 1 && !x.otherShot)) || (!f.empty() && LowerN(x.path).find(f) == wstr::npos) || (!rp.empty() && LowerW(x.path).compare(0, rp.size(), rp) != 0)) continue;
            any = true;
            if (g_tab < 0 || g.cat == g_tab) { g_dupScope[i] = 1; ++g_scopeCount; if (x.sel && !x.prot) ++g_scopeSelected; }
        }
        // 짝은 비교를 위해 전부 표시하지만, 일괄 선택은 필터와 직접 맞는 파일에만 적용.
        if (!any) continue;
        ++g_catCount[g.cat]; if (g_tab < 0 || g.cat == g_tab) v.push_back((int)k);
    }
    auto& gs = g_r->groups; std::vector<u64> sv(gs.size()); std::vector<char> rdy(gs.size(), 0); for (int k : v) { sv[k] = GroupSave(gs[k]); for (int i : gs[k].items) if (g_r->items[i].can) rdy[k] = 1; }
    std::stable_sort(v.begin(), v.end(), [&](int a, int b) {  // 묶음째 늘어놓음. 기준은 남길 파일(맨 위 줄)
        if (g_flip) std::swap(a, b); const Item &x = g_r->items[gs[a].items[0]], &y = g_r->items[gs[b].items[0]];
        switch (g_sort) { case 2: return StrCmpLogicalW(x.name().c_str(), y.name().c_str()) < 0; case 3: return StrCmpLogicalW(x.path.c_str(), y.path.c_str()) < 0; case 4: return x.size > y.size; case 5: return x.mtime > y.mtime; }
        if (g_sort == 0 && rdy[a] != rdy[b]) return rdy[a] > rdy[b]; return sv[a] > sv[b]; });
    for (int k : v) {
        g_rows.push_back({RT_HEAD, k, -1}); Group& g = gs[k];
        if (!g.dirs.empty()) { for (int i : g.items) g_dupDisplay[i] = 1; for (size_t d = 0; d < g.dirs.size(); ++d) g_rows.push_back({RT_DIR, k, (int)d}); if (!g_open[k]) continue; }
        for (int i : DupSelect::DisplayItems(*g_r,g,g_dupScope,g_view)) { g_dupDisplay[i] = 1; g_rows.push_back({RT_ITEM, k, i}); }
    }
    for (size_t i = 0; i < g_rows.size(); ++i) if (g_rows[i].t == cur.t && g_rows[i].g == cur.g && g_rows[i].i == cur.i) g_cur = (int)i;
    if (g_cur < 0) for (size_t i = 0; i < g_rows.size(); ++i) if (g_rows[i].t != RT_HEAD) { g_cur = (int)i; if (g_rows[i].t == RT_ITEM && g_r->items[g_rows[i].i].rel == R_KEEP) ++g_cur; if (g_cur >= (int)g_rows.size() || g_rows[g_cur].t == RT_HEAD) g_cur = (int)i; break; }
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
static std::vector<wstr> g_nonly; static int g_nroot = -1;
static void DrawMainBar(int x0, int y, int w, int h) {  // 늘 보이는 한 줄: 폴더 | 찾을 파일 | 검사 시작
    bool on = !g_busy; auto& only = g_mode ? g_nonly : g_cmp; const wchar_t* cat = L"파일 종류"; int wide = w;
    { bool home = g_mode ? !g_nonly.empty() || !g_o.roots.empty() : g_scanned || !g_o.roots.empty() || !g_cmp.empty(); int bh = S(34), by = y + (h - bh) / 2, x = x0 + w; auto put = [&](const wstr& s, int ic, int id, bool pri, bool en, const wchar_t* tip) { int bw = TW(s, g_f) + S(46); x -= bw; Btn(x, by, bh, s, ic, id, pri, en, tip); x -= S(8); };
        if (g_busy) put(g_p.cancel ? L"멈추는 중" : L"멈추기", I_STOP, H_SCAN, false, !g_p.cancel, L"지금 하는 일을 멈춥니다. (Esc)"); else { if (!g_mode) put(g_stop.on || (g_r && g_r->partial) ? L"이어서 검사" : g_scanned ? L"다시 검사" : L"검사 시작", I_PLAY, H_SCAN, true, true, L"중복을 찾습니다. 이 단계에서는 파일을 옮기지 않습니다. (F5)"); if (home && w >= S(940)) put(g_mode ? L"새 작업" : L"새 검사", I_HOME, H_HOME, false, true, L"폴더 목록과 결과를 비우고 처음 화면으로 갑니다. 파일은 그대로입니다."); } w = x - x0; if (w < wide) w -= S(1); } int tw = S(24) + TW(cat, g_fb) + S(14); for (int c = 0; c < C_N; ++c) tw += S(17) + S(8) + TW(kUICatName[c], g_f) + S(16);
    RECT f = RC(x0, y, x0 + w - tw - S(9), y + h), t = RC(f.right + S(9), y, x0 + w, y + h); RR(f, 8, C.paper, C.line); RR(t, 8, C.paper, C.line); g_rootsR = f;
    Icon(I_FOLDER, f.left + S(20), y + h / 2, C.ac, 17); int x = f.left + S(38), e = f.right - S(6); wstr ad = g_o.roots.empty() ? L"폴더 고르기" : L"+ 폴더 추가"; int aw = TW(ad, g_f) + S(22); RECT ar = RC(e - aw, y + S(6), e, y + h - S(6));
    RR(ar, 6, on && IsHot(H_ADD, 0) ? C.sel : C.paper, on ? C.edge : C.line); T(ad, ar, g_f, on ? C.ink : C.disText, DT_CENTER); if (on) Add(ar, H_ADD, 0, L"검사할 폴더를 고릅니다. 탐색기에서 끌어다 놓아도 됩니다."); e = ar.left - S(8);
    if (!only.empty()) {  // 고른 파일끼리 비교하거나, 고른 파일의 이름만 바꿈
        wstr fl = only.size() == 2 && !g_mode ? wstr(L"파일 비교") : L"고른 파일 " + NumText(only.size()) + L"개"; T(fl, RC(x, y, x + S(160), y + h), g_fb, C.ink); x += TW(fl, g_fb) + S(12); for (auto& f : only) { int left = (int)(only.size() - (&f - &only[0])), cw = std::min(TW(FolderName(f), g_f) + S(20), only.size() == 2 ? std::max(S(40), (e - x - S(6) * (left - 1)) / left) : S(240)); if (x + cw > e) break; RECT r = RC(x, y + S(7), x + cw, y + h - S(7)); RR(r, 6, C.src, C.src); T(MidCut(FolderName(f), W(r) - S(15), g_f), RC(r.left + S(9), r.top, r.right - S(4), r.bottom), g_f, C.ink); int ci = (int)(&f - &only[0]); Add(r, H_CHIP, ci, f.c_str()); if (IsHot(H_CHIP, ci)) { g_tip.v = {FolderName(f), f.substr(0, f.find_last_of(L'\\'))}; g_tip.r = r; } x += cw + S(6); }
    } else if (g_o.roots.empty()) T(g_mode ? L"이름을 바꿀 폴더나 파일을 넣어 주세요" : L"검사할 폴더를 넣어 주세요", RC(x, y, e, y + h), g_f, C.sub);
    else for (size_t i = 0; i < g_o.roots.size(); ++i) {
        const Root& q = g_o.roots[i]; wstr s = (q.kind == 1 ? L"보호 · " : q.kind == 2 ? L"제외 · " : L"") + FolderName(q.path); int left = (int)(g_o.roots.size() - i - 1), mw = left ? S(64) : 0, cw = std::min(TW(s, g_f), S(190)) + S(60);
        if (x + cw + mw > e) { if (i == 0 && e - x > S(110)) cw = e - x - mw; else { wstr m = L"외 " + std::to_wstring(left + 1) + L"개"; RECT r = RC(x, y + S(7), x + TW(m, g_f) + S(18), y + h - S(7)); RR(r, 6, C.dis, C.dis); T(m, r, g_f, C.ink, DT_CENTER); Add(r, H_ROOTS, 1, L"누르면 나머지 폴더를 볼 수 있습니다."); if (IsHot(H_ROOTS, 1)) { for (size_t z = i; z < g_o.roots.size() && z < i + 12; ++z) g_tip.v.push_back(g_o.roots[z].path); if (g_o.roots.size() > i + 12) g_tip.v.push_back(L"… 그 밖 " + NumText(g_o.roots.size() - i - 12) + L"개"); g_tip.r = r; } break; } }
        RECT r = RC(x, y + S(7), x + cw, y + h - S(7)); COLORREF bg = q.kind == 1 ? C.dst : q.kind == 2 ? C.dis : C.src; int n = (int)i; bool cur = (g_mode ? g_nroot : g_rootSel) == n; RR(r, 6, bg, cur || (on && IsHot(H_ROOTSEL, n)) ? C.ac : bg); int cy = (r.top + r.bottom) / 2;
        T(s, RC(r.left + S(9), r.top, r.right - S(42), r.bottom), cur ? g_fb : g_f, q.kind == 2 ? C.faint : cur ? C.ac : C.ink); Icon(I_DOWN, r.right - S(31), cy, on && IsHot(H_ROOTKIND, n) ? C.ac : C.sub, 13); Icon(I_X, r.right - S(12), cy, on && IsHot(H_ROOTDEL, n) ? C.warn : C.sub, 12);
        if (on) { Add(r, H_ROOTSEL, n, q.path.c_str()); if (IsHot(H_ROOTSEL, n)) { g_tip.v = {FolderName(q.path), q.path}; g_tip.r = r; } Add(RC(r.right - S(40), r.top, r.right - S(23), r.bottom), H_ROOTKIND, n, L"검사: 비교하고 정리 · 보호: 비교만 하고 절대 옮기지 않음 · 제외: 건너뜀"); Add(RC(r.right - S(23), r.top, r.right, r.bottom), H_ROOTDEL, n, L"목록에서 뺍니다. 폴더는 지워지지 않습니다."); } x += cw + S(6);
    }
    x = t.left + S(12); T(cat, RC(x, y, x + S(90), y + h), g_fb, C.ink); x += TW(cat, g_fb) + S(16);
    for (int c = 0; c < C_N; ++c) { Check(x, y, h, kUICatName[c], g_o.cats[c], H_CAT, c, c == C_TEXT ? L"txt·epub·docx·hwp·hwpx·pdf 는 본문까지 비교하고, 그 밖의 문서는 똑같은 파일만 찾습니다." : c == C_ARC ? L"zip·rar·7z는 압축을 풀지 않고 속 파일까지 비교합니다." : c == C_IMG ? L"크기나 형식이 다른 같은 사진도 찾습니다." : c == C_MEDIA ? L"똑같은 파일과, 제목 같은 정보만 다른 mp3·flac·m4a·mp4·mov를 찾습니다." : L"그 외 모든 파일에서 똑같은 파일을 찾습니다.", on); x += S(17) + S(8) + TW(kUICatName[c], g_f) + S(16); }
}
static void DrawCards(int x0, int y, int w, int h) {  // 접어 두는 옵션
    int gap = S(9), rest = w - gap * 2, w1 = rest * 36 / 100, w2 = rest * 27 / 100, ws[] = {w1, w2, rest - w1 - w2}, x = x0, hh = S(30), rh = S(31); bool on = !g_busy;
    static const wchar_t* const nm[] = {L"중복 찾기", L"검사 범위", L"보관 위치"}; static const int ic[] = {I_SEARCH, I_LIST, I_BOX};
    for (int k = 0; k < 3; ++k) {
        RR(RC(x, y, x + ws[k], y + h), 8, C.paper, C.line); RR(RC(x, y, x + ws[k], y + hh), 8, C.head[k + 1], C.line, true); Icon(ic[k], x + S(18), y + hh / 2, C.ink, 15); T(nm[k], RC(x + S(33), y, x + ws[k], y + hh), g_fb, C.ink);
        if (k == 1) { bool act = !g_o.skipName.empty() || !g_o.dropName.empty(); wstr s = act ? L"이름 규칙 적용 중" : L"이름 규칙…"; int tw = TW(s, act ? g_fb : g_f); RECT r = RC(x + ws[k] - S(12) - tw, y, x + ws[k] - S(12), y + hh); if (tw + S(110) < ws[k]) { T(s, r, act ? g_fb : g_f, on && (act || IsHot(H_RULE, 0)) ? C.ac : C.sub); if (on) Add(r, H_RULE, 0, L"건너뛸 이름이나, 이름을 비교할 때 지울 부분을 정규식으로 정합니다."); } }
        int l = x + S(12), e = x + ws[k] - S(12), t = y + hh + S(8), lb = S(72); auto lab = [&](int i, const wchar_t* s) { T(s, RC(l, t + i * rh, l + lb, t + i * rh + S(25)), g_f, C.sub); }; auto cr = [&](int i) { return RC(l + lb, t + i * rh, e, t + i * rh + S(25)); };
        if (k == 0) {
            lab(0, L"비슷한 파일"); Combo(cr(0), kNear[g_o.nearLevel], H_NEAR, L"비슷한 파일을 추가로 찾는 범위입니다. 찾지 않음을 골라도 완전히 같은 파일과 문서 본문 일치는 찾습니다."); lab(1, L"남길 파일"); Combo(cr(1), kKeep[g_o.keepRule], H_KEEP, L"내용이 같은 후보 중 남길 파일을 정합니다. 큰 쪽 우선은 보호 파일·정상 형식과 본문·사진 정보 보존보다 우선하지 않습니다. 변경하면 다시 검사합니다.");
            Check(l, t + 2 * rh, S(24), L"제목·회차가 겹치는 문서도 찾기", g_o.byName, H_NAME, 0, L"본문이 다르지만 제목·회차가 겹치는 문서도 확인용으로 표시합니다. 자동 정리하지 않습니다.", on, e - l);
        } else if (k == 1) {
            lab(0, L"최소 크기"); wstr m; for (auto& q : kMin) if (q.v == g_o.minSize) m = q.s; Combo(cr(0), m, H_MIN, L"설정한 크기보다 작은 파일과 빈 파일은 검사하지 않습니다.");
            Check(l, t + rh, S(24), L"하위 폴더 포함", g_o.sub, H_SUB, 0, L"폴더 안의 폴더까지 검사합니다.", on, e - l); Check(l, t + 2 * rh, S(24), L"프로그램·숨김·썸네일 폴더 제외", g_o.skipProgram, H_PROG, 0, L"프로그램이 쓰는 폴더와 뷰어·NAS가 만든 썸네일 폴더는 건너뜁니다.", on, e - l);
        } else {
            lab(0, L"보관 폴더"); Combo(cr(0), RecoverText(), H_QUAR, L"고른 파일은 지우지 않고 보관 폴더로 옮깁니다. USB를 비우려면 PC에 있는 폴더를 고르세요.");
            static const wchar_t* const ex[] = {L"내장 드라이브는 그 드라이브 안에, USB와 외장하드의 파일은 앱 폴더로 옮깁니다.", L"모두 앱이 있는 폴더 안으로 옮깁니다.", L"모두 고른 폴더 한 곳으로 옮깁니다.", L"바로 끝나지만, 공간은 보관 폴더를 비운 뒤에 생깁니다."}; T(ex[g_recMode], RC(l, t + rh + S(2), e, t + 3 * rh), g_f, C.sub, DT_WORDBREAK);
        }
        x += ws[k] + gap;
    }
}
static const wchar_t* RelName(const Item& x) { static const wchar_t* const n[] = {L"남김", L"파일 완전 동일", L"내용 비교 일치", L"다른 파일에 포함", L"비슷함", L"제목·회차 겹침", L"압축 해제본 있음", L"다름"}; return x.rel == R_KEEP ? (x.sel ? L"비교 기준" : L"남길 파일") : x.rel == R_SAME && x.cat == C_TEXT ? (x.can ? L"본문 비교(추천)" : L"본문 비교(확인)") : n[x.rel]; }
static wstr NoteOf(const Item& x) {  // 따로 찍은 사진은 늘 이 묶음의 남길 사진과 견준 값으로 보여 줌
    if (!x.otherShot || !x.img || x.group < 0 || g_r->groups[x.group].items.empty()) return x.note; const Item& h = g_r->items[g_r->groups[x.group].items[0]]; if (&h == &x || !h.img) return x.note;
    return L"따로 찍은 사진 · " + std::to_wstring((int)std::min(99.0, LookScore(h, x))) + L"% 비슷함";
}
static wstr ProgText(int st, u64 d, u64 t) { return st == 1 ? NumText(d) + L"개 확인" : !t ? wstr(L"잠시만 기다려 주세요") : st == 2 || st == 3 || st == 7 || st == 10 || st == 11 ? SizeText(std::min(d, t)) + L" / " + SizeText(t) : NumText(std::min(d, t)) + L" / " + NumText(t) + L"개"; }
static COLORREF RelColor(const Item& x) { return x.rel == R_KEEP ? C.dst : x.rel <= R_INSIDE ? C.src : x.rel == R_DIFF ? C.dis : C.head[3]; }
static bool CanNew(); static int SamePast(); static wstr PastText(const Past& p, size_t cut);
static void DrawBusy(RECT b) {
    int my = (b.top + b.bottom) / 2, mx = (b.left + b.right) / 2;
    int st = g_p.stage; u64 d = g_p.done, t = g_p.total; wstr s = g_p.cancel ? L"멈추는 중" : g_busy == 3 || g_busy == 7 ? L"되돌리는 중" : kStage[std::min(st, kStageN)]; T(s, RC(b.left, my - S(62), b.right, my - S(34)), g_ft, C.ink, DT_CENTER);
    int bw = std::min(S(420), W(b) - S(60)); RECT q = RC(mx - bw / 2, my - S(20), mx + bw / 2, my - S(8)); RR(q, 5, C.strip, C.line);
        if (t && d) { int f = (int)(bw * std::min(1.0, (double)d / t)); if (f > S(12)) RR(RC(q.left, q.top, q.left + f, q.bottom), 5, C.ac, C.ac); }
        wstr n = g_p.cancel ? wstr(L"지금 읽던 파일까지만 마칩니다") : ProgText(st, d, t);
        T(n + L" · " + std::to_wstring((GetTickCount() - g_t0) / 1000) + L"초", RC(b.left, my, b.right, my + S(26)), g_f, C.sub, DT_CENTER);
}
static void FindX(const RECT& fr, const wstr& t) { if (t.empty()) return; RECT q = RC(fr.right - S(24), fr.top, fr.right, fr.bottom); Icon(I_X, fr.right - S(12), (fr.top + fr.bottom) / 2, IsHot(H_FINDX, 0) ? C.ac : C.sub, 12); Add(q, H_FINDX, 0, L"찾기를 지우고 모두 봅니다. (Esc)"); }
static void ColGrip(int x, int y, int h) { bool hot = IsHot(H_COL, 0); Fill(RC(x - S(6), y + S(6), x - S(5), y + h - S(6)), hot ? C.ac : C.edge); Add(RC(x - S(11), y, x - S(1), y + h), H_COL, 0, L"끌면 이름 칸의 너비가 바뀝니다. 두 번 누르면 처음 너비로 돌아갑니다."); }
static void RowTip(const RECT& a, int x, std::vector<std::pair<wstr, int>> v, HFONT f0) {  // 글과 그 칸의 너비. 하나라도 잘렸을 때만 띄움
    bool cut = false; g_tip.v.clear(); for (size_t i = 0; i < v.size(); ++i) { if (v[i].first.empty()) continue; cut |= TW(v[i].first, i ? g_f : f0) > v[i].second; g_tip.v.push_back(v[i].first); } if (!cut) g_tip.v.clear(); g_tip.r = RC(x, a.top, a.right, a.bottom);
}
static void DrawList(RECT r) {
    bool res = HasGroups() && !g_busy; int hh = res ? S(38) : 0; RR(r, 8, C.paper, C.line); if (res) RR(RC(r.left, r.top, r.right, r.top + hh), 8, C.src, C.line, true);
    int x = r.left + S(8), cy = r.top; int all = 0; if (g_r) for (const auto& g : g_r->groups) all += !g.items.empty(); int roomR = S(320), tabEnd = r.right - roomR;
    for (int c = -1; res && c < C_N; ++c) {
        if (c >= 0 && !g_catCount[c] && g_tab != c) continue;  // 찾은 것이 없는 종류는 숨김
        wstr s = c < 0 ? L"전체 " : wstr(kUICatName[c]) + L" "; s += NumText(c < 0 ? all : g_catCount[c]); int w = TW(s, g_tab == c ? g_fb : g_f) + S(16); if (x + w > tabEnd) break; RECT b = RC(x, cy + S(6), x + w, cy + hh - S(6));
        if (g_tab == c) RR(b, 6, C.paper, C.ac); else if (IsHot(H_TAB, c)) RR(b, 6, C.sel, C.line); T(s, b, g_tab == c ? g_fb : g_f, g_tab == c ? C.ac : C.ink, DT_CENTER); Add(b, H_TAB, c); x += w + S(2);
    }
    int e = r.right - S(8), cb = S(176); if (res) Combo(RC(e - cb, cy + S(6), e, cy + hh - S(6)), kView[g_view], H_VIEW, L"판정별 해당 파일과 직접 비교 대상만 표시합니다. 파일 완전 동일은 이름과 무관하게 파일 데이터가 같은 경우입니다. 선택은 바뀌지 않습니다."); e -= cb + S(6);
    RECT fr = RC(r.right - roomR + S(4) - S(56), cy + S(6), e, cy + hh - S(6)); if (x > fr.left - S(4)) fr.left = x + S(4);
    bool showFind = W(fr) > S(60) && res; if (showFind) { RR(fr, 6, C.paper, C.edge); Icon(I_SEARCH, fr.left + S(13), (fr.top + fr.bottom) / 2, C.sub, 13); int eh = S(18); FindX(fr, g_filter); RECT nr = RC(fr.left + S(24), (fr.top + fr.bottom - eh) / 2, fr.right - S(g_filter.empty() ? 6 : 24), (fr.top + fr.bottom - eh) / 2 + eh); RECT was; GetWindowRect(g_find, &was); MapWindowPoints(nullptr, g_wnd, (POINT*)&was, 2); if (!EqualRect(&nr, &was)) { SetWindowPos(g_find, nullptr, nr.left, nr.top, W(nr), H(nr), SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS); InvalidateRect(g_find, nullptr, TRUE); } }
    if (IsWindowVisible(g_find) != (showFind && g_r != nullptr)) ShowWindow(g_find, showFind && g_r ? SW_SHOWNA : SW_HIDE);
    if (res) {
        int yy = r.top + hh + S(3), xx = r.left + S(8), bh = S(28);
        auto action = [&](const wstr& label, int id, bool on, const wchar_t* tip) {
            int bw = TW(label, g_f) + S(24);
            if (xx > r.left + S(8) && xx + bw > r.right - S(5)) { xx = r.left + S(8); yy += S(32); hh += S(32); }
            if (xx + bw <= r.right - S(5)) xx += Btn(xx, yy, bh, label, 0, id, false, on, tip) + S(4);
        };
        action(L"안전한 중복 모두 선택", H_DUP_SELECT, g_scopeCount > 0, L"현재 검색 결과에서 안전한 중복을 추가 선택합니다. 스크롤 아래까지 포함합니다.");
        action(L"남길 파일 빼고 선택…", H_DUP_GROUP, g_scopeCount > 0, L"묶음마다 비교 기준은 남기고 나머지 후보를 추가 선택합니다. 비슷하거나 이름만 같은 파일도 있으므로 확인이 필요합니다.");
        action(L"현재 결과 선택 해제", H_DUP_CLEAR, g_scopeSelected > 0, L"현재 결과에 맞는 파일만 선택 해제합니다.");
        bool back = g_view == DupSelect::Selected || g_rows.empty() || !g_selCount;
        wstr label = back ? L"전체 보기" : L"선택 파일 보기";
        action(label, H_DUP_SHOW, true, back ? L"검색·판정·폴더 필터를 모두 풀고 검사 결과를 표시합니다. 체크는 바꾸지 않습니다." : L"필터를 풀고 모든 정리 대상과 비교 대상을 봅니다.");
        hh += S(35);
        wstr info = L"전체 " + NumText(all) + L"묶음 · 선택 " + NumText(g_selCount) + L"개";
        if (g_selCount > g_scopeSelected) info += L" (현재 결과 밖 " + NumText(g_selCount - g_scopeSelected) + L"개)";
        info += L" · 체크=보관 이동";
        if (g_scanSettingsPending) info = L"검사 기준 변경됨 · 다시 검사 필요 · " + info;
        T(info, RC(r.left + S(10), r.top + hh, r.right - S(8), r.top + hh + S(22)), g_fs, g_scanSettingsPending || g_selCount > g_scopeSelected ? C.warn : C.sub);
        hh += S(22);
    }
    RECT b = RC(r.left + 1, r.top + hh, r.right - 1, r.bottom - S(4)); g_listR = b;
    if (g_busy || g_rows.empty()) {
        int my = (b.top + b.bottom) / 2, mx = (b.left + b.right) / 2;
        if (g_busy) {
            DrawBusy(b);
        } else {
            if (res && g_rows.empty()) {
                T(L"현재 조건에 맞는 결과가 없습니다", RC(b.left, b.top + S(12), b.right, b.top + S(42)), g_ft, C.ink, DT_CENTER);
                T(L"검사 결과와 파일은 그대로 있습니다.", RC(b.left, b.top + S(44), b.right, b.top + S(70)), g_f, C.sub, DT_CENTER);
                wstr z = L"전체 보기"; int bw = TW(z, g_f) + S(46); Btn(mx - bw / 2, b.top + S(78), S(32), z, I_LIST, H_DUP_SHOW, true, true); return;
            }
            if (g_stop.on) {  // 검사를 멈춘 뒤: 이어서 하기 / 여기까지 보기 / 돌아가기
                int ng = g_stop.part ? (int)g_stop.part->groups.size() : 0; Icon(I_STOP, mx, my - S(112), C.ac, 40); T(L"검사를 멈췄습니다", RC(b.left, my - S(80), b.right, my - S(48)), g_ft, C.ink, DT_CENTER);
                T(L"멈춘 곳: " + wstr(kStage[std::min(g_stop.stage, kStageN)]) + (g_stop.total || g_stop.stage == 1 ? L" · " + ProgText(g_stop.stage, g_stop.done, g_stop.total) : L"") + (ng ? L" · 지금까지 찾은 묶음 " + NumText(ng) + L"개" : L""), RC(b.left, my - S(48), b.right, my - S(24)), g_f, C.sub, DT_CENTER);
                wstr n = L"이어서 검사"; int bw = TW(n, g_f) + S(56); Btn(mx - bw / 2, my - S(12), S(38), n, I_PLAY, H_SCAN, true, true, nullptr, 1, bw);
                std::vector<std::pair<wstr, int>> v; if (ng) v.push_back({L"여기까지 찾은 결과 보기", H_PART}); if (!g_past.empty()) v.push_back({SamePast() >= 0 ? L"이전 결과로 돌아가기" : L"이전 검사 결과", H_LAST}); v.push_back({L"새 작업", H_HOME});
                int tw = -S(8); for (auto& q : v) tw += TW(q.first, g_f) + S(46) + S(8); int x = mx - tw / 2; for (auto& q : v) { int w1 = TW(q.first, g_f) + S(46); Btn(x, my + S(38), S(32), q.first, q.second == H_HOME ? I_HOME : q.second == H_PART ? I_EYE : I_LIST, q.second, false, true, nullptr, 1, w1); x += w1 + S(8); }
                T(L"이미 읽은 사진과 큰 파일은 기억해 두어, 이어서 하면 빠르게 지나갑니다. 파일은 하나도 옮기지 않았습니다.", RC(b.left, my + S(82), b.right, my + S(106)), g_f, C.faint, DT_CENTER); return;
            }
            if (!g_scanned) {  // 처음 화면: 할 일 하나만
                bool no = g_o.roots.empty(); Icon(no ? I_FOLDER : I_PLAY, mx, my - S(104), C.ac, 46); T(no ? L"중복을 찾을 폴더를 여기에 끌어다 놓으세요" : L"준비됐습니다", RC(b.left, my - S(70), b.right, my - S(38)), g_ft, C.ink, DT_CENTER);
                wstr n = no ? L"폴더 고르기" : L"검사 시작"; int bw = TW(n, g_f) + S(56); Btn(mx - bw / 2, my - S(28), S(38), n, no ? I_FOLDER : I_PLAY, no ? H_ADD : H_SCAN, true, true, nullptr, 1, bw);
                wstr l = L"이전 검사 결과", f = L"파일끼리 비교"; int w1 = g_past.empty() ? 0 : TW(l, g_f) + S(46), w2 = TW(f, g_f) + S(46), x = mx - (w1 + w2 + (w1 ? S(8) : 0)) / 2; static wstr tip; if (w1) { tip = g_past.size() > 1 ? L"지난 결과 " + NumText(g_past.size()) + L"개가 있습니다. 누르면 골라서 엽니다." : L"지난 " + PastText(g_past[0], 26); Btn(x, my + S(20), S(32), l, I_LIST, H_LAST, false, true, tip.c_str(), 0, w1); x += w1 + S(8); }
                Btn(x, my + S(20), S(32), f, I_TWO, H_CMP, false, true, L"사진이나 문서 두 개를 골라 얼마나 같은지, 어디가 다른지 봅니다. 파일을 창에 끌어다 놓아도 됩니다.", 0, w2); if (w1) T(tip, RC(b.left, my + S(56), b.right, my + S(78)), g_f, C.sub, DT_CENTER);
                T(L"① 폴더 넣기   →   ② 검사 시작   →   ③ 확인하고 옮기기", RC(b.left, my + S(88), b.right, my + S(110)), g_f, C.sub, DT_CENTER); T(L"검사만으로는 어떤 파일도 바뀌지 않으며, 옮긴 파일은 되돌릴 수 있습니다.", RC(b.left, my + S(110), b.right, my + S(132)), g_f, C.faint, DT_CENTER); { int pr = 0; for (auto& q : g_o.roots) pr += q.kind == ROOT_PROTECT; if (g_o.roots.size() > 1 && !pr) T(L"정리해 둔 폴더가 있으면 위의 폴더 이름 옆 화살표를 눌러 '보호'로 두세요. 기준으로만 쓰고 옮기지 않습니다.", RC(b.left, my + S(138), b.right, my + S(160)), g_f, C.ac, DT_CENTER); } return;
            }
            if (g_r && !g_r->groups.empty() && !HasGroups()) {  // 찾은 것을 모두 옮긴 뒤
                Icon(I_CHECK, mx, my - S(80), C.ok, 46); T(L"모두 정리했습니다", RC(b.left, my - S(46), b.right, my - S(14)), g_ft, C.ink, DT_CENTER); T(g_r->partial ? L"멈춘 데까지 찾은 것은 모두 정리했습니다. [이어서 검사]를 누르면 나머지를 찾습니다." : L"옮긴 파일을 확인한 뒤 보관 폴더를 비우면 공간이 생깁니다. 잘못 옮긴 것은 [되돌리기]로 돌려놓을 수 있습니다.", RC(b.left, my - S(10), b.right, my + S(14)), g_f, C.sub, DT_CENTER);
                wstr n = L"보관 폴더 열기", m = L"다른 폴더 검사"; int w1 = TW(n, g_f) + S(50), w2 = TW(m, g_f) + S(50), x = mx - (w1 + w2 + S(8)) / 2; Btn(x, my + S(26), S(36), n, I_BOX, H_QOPEN, true, true, nullptr, 1, w1); Btn(x + w1 + S(8), my + S(26), S(36), m, I_HOME, H_HOME, false, true, nullptr, 1, w2); if (CanNew() && g_live && !g_r->partial) { wstr z = L"새 파일만 보호 폴더로 옮기기"; int w3 = TW(z, g_f) + S(50); Btn(mx - w3 / 2, my + S(72), S(36), z, I_SEND, H_NEW, false, true, L"보호 폴더에 같거나 닮은 것이 없는 파일만 골라 옮깁니다. 옮기기 전에 개수와 자리를 보여 줍니다.", 1, w3); } return;
            }
            if (g_r && g_r->groups.empty()) {  // 찾은 것이 없을 때: 왜인지 알려 줌
                bool none = g_r->files == 0; Icon(none ? I_FOLDER : I_CHECK, mx, my - S(80), none ? C.faint : C.ok, 46); T(none ? L"검사할 파일이 없습니다" : L"중복 파일이 없습니다", RC(b.left, my - S(46), b.right, my - S(14)), g_ft, C.ink, DT_CENTER);
                T(none ? wstr(L"폴더가 비어 있거나, 옵션에서 건너뛰기로 한 폴더뿐입니다.") : L"파일 " + NumText(g_r->files) + L"개를 확인했습니다. 찾을 파일 종류와 옵션의 파일 크기에 따라 빠진 것이 있을 수 있습니다.", RC(b.left, my - S(10), b.right, my + S(14)), g_f, C.sub, DT_CENTER);
                wstr n = L"다른 폴더 검사"; int bw = TW(n, g_f) + S(50); Btn(mx - bw / 2, my + S(26), S(36), n, I_HOME, H_HOME, true, true, nullptr, 1, bw); if (!none) { if (CanNew() && g_live && !g_r->partial) { wstr z = L"새 파일만 보호 폴더로 옮기기"; int w3 = TW(z, g_f) + S(50); Btn(mx - w3 / 2, my + S(72), S(36), z, I_SEND, H_NEW, false, true, L"보호 폴더에 같거나 닮은 것이 없는 파일만 골라 옮깁니다. 옮기기 전에 개수와 자리를 보여 줍니다.", 1, w3); } } return;
            }
            wstr a = g_scanned ? (g_r && !g_r->groups.empty() ? g_rootSel >= 0 ? L"이 폴더에는 중복이 없습니다" : L"이 조건에 맞는 묶음이 없습니다" : L"중복 파일이 없습니다") : L"이름이 아니라 내용을 읽어 중복을 찾습니다";
            wstr c = g_scanned ? L"" : L"폴더를 넣고 [검사 시작]을 누르세요. 찾기만 할 뿐, 누르기 전에는 어떤 파일도 옮기지 않습니다."; T(a, RC(b.left, my - S(40), b.right, my - S(8)), g_ft, C.ink, DT_CENTER); T(c, RC(b.left, my - S(4), b.right, my + S(24)), g_f, C.sub, DT_CENTER);
        }
        return;
    }
    // 머리글
    int ch = S(26), sb = S(12), cw = W(b) - sb; Fill(RC(b.left, b.top, b.right, b.top + ch), C.strip); int cName = b.left + S(40), wSize = S(76), wDate = cw > S(760) ? S(122) : 0, flex = cw - S(40) - wSize - wDate, two = cw > S(520) ? flex * 71 / 100 : flex - S(6), cRel = cName + two * g_colA / 1000, cSize = cName + two, cDate = cSize + wSize, right = b.right - sb - S(4), cDir = cw > S(520) ? cDate + wDate : right; g_colL = cName; g_colW = two; g_colX = cRel;  // 좁으면 폴더 칸을 빼고 이름을 넓게(폴더는 말풍선에 나옴)
    auto head = [&](const wchar_t* s, int l, int r, int id, bool rt = false) {  // 제목 줄: 누르면 그 차례로, 한 번 더 누르면 거꾸로
        bool cur = g_sort == id, hot = IsHot(H_HEAD, id); RECT q = RC(l, b.top, r, b.top + ch); HFONT f = cur ? g_fb : g_f; int w = TW(s, f), x = rt ? r - w - (cur ? S(13) : 0) : l; T(s, RC(x, b.top, std::min(r, x + w + S(2)), b.top + ch), f, cur || hot ? C.ac : C.sub); if (cur && x + w + S(14) <= r + S(2)) Icon((id == 2 || id == 3) != g_flip ? I_UP : I_DOWN, x + w + S(8), b.top + ch / 2, C.ac, 11); Add(q, H_HEAD, id, L"누르면 이 차례로 늘어놓고, 한 번 더 누르면 거꾸로 놓습니다."); };
    head(L"파일 이름", cName, cRel - S(8), 2); head(L"상태 / 비교 결과", cRel, cSize, 0); head(L"크기", cSize, cDate - S(12), 4, true); if (wDate) head(L"수정일", cDate, cDir - S(6), 5); if (cDir < right) head(L"폴더", cDir, right, 3); ColGrip(cRel, b.top, ch);
    RECT q = RC(b.left, b.top + ch, b.right, b.bottom); g_listR = q; int rh = S(38); g_page = std::max(1, H(q) / rh); g_top = std::max(0, std::min(g_top, (int)g_rows.size() - g_page));
    HRGN rg = CreateRectRgn(q.left, q.top, q.right, q.bottom); SelectClipRgn(g_dc, rg); g_g->SetClip(G::Rect(q.left, q.top, W(q), H(q)));
    for (int i = 0; i <= g_page && i + g_top < (int)g_rows.size(); ++i) {
        int n = i + g_top; const Row& w = g_rows[n]; const Group& g = g_r->groups[w.g]; RECT a = RC(q.left, q.top + i * rh, q.right - sb, q.top + (i + 1) * rh); if (a.top >= q.bottom) break;
        if (w.t == RT_HEAD) {
            Fill(a, C.pane); Fill(RC(a.left, a.top, a.right, a.top + 1), C.line); Fill(RC(a.left, a.top, a.left + S(3), a.bottom), g.cat == C_IMG ? C.ok : C.ac); int cnt = (int)g.items.size(), shown = cnt; if (g.dirs.empty() && g_view != DupSelect::All) { shown = 0; for (int i : g.items) shown += DupSelect::In(g_dupDisplay,i); }
            wstr s = g.dirs.empty() ? wstr(kUICatName[g.cat]) + L" · " + std::to_wstring(cnt) + L"개" : L"같은 내용의 폴더 " + std::to_wstring(g.dirs.size()) + L"개 · 폴더마다 파일 " + NumText(cnt / g.dirs.size()) + L"개"; u64 sv = 0; int sc = 0; for (int k : g.items) if (g_r->items[k].sel) { sv += g_r->items[k].size; ++sc; }
            if (shown < cnt) s += L" (표시 " + NumText(shown) + L"개)"; s += L" · 남김 " + NumText(cnt - sc) + L" / 보관 " + NumText(sc) + L"개"; if (sc) s += L" (" + SizeText(sv) + L")"; T(s, RC(a.left + S(14), a.top, a.right - S(g.dirs.empty() ? 8 : 110), a.bottom), g_fb, C.sub);
            if (!g.dirs.empty()) { RECT o = RC(a.right - S(108), a.top, a.right - S(8), a.bottom); T(g_open[w.g] ? L"파일 접기" : L"파일 펼치기", o, g_f, IsHot(H_OPENDIR, w.g) ? C.ac : C.sub, DT_RIGHT); Add(o, H_OPENDIR, w.g); }
            continue;
        }
        bool cur = n == g_cur, hot = IsHot(H_ROW, n) || IsHot(H_CHECK, n); if (cur) Fill(a, C.sel); else if (hot) Fill(a, C.strip); Add(a, H_ROW, n);
        if (w.t == RT_DIR) {
            auto di = DirItems(g, w.i); u64 z = 0; for (int k : di) z += g_r->items[k].size; int st = DirState(g, w.i); bool pr = g_r->items[di[0]].prot; const wstr& d = g.dirs[w.i]; size_t sl = d.find_last_of(L'\\');
            if (pr) Icon(I_LOCK, a.left + S(20), (a.top + a.bottom) / 2, C.sub, 13); else { Check(a.left + S(12), a.top, rh, L"", st > 0, H_CHECK, n, L"폴더 전체의 정리 대상을 선택하거나 해제합니다. 일부만 처리하려면 파일을 펼치세요."); if (st == 1) { int cy = (a.top + a.bottom) / 2; Fill(RC(a.left + S(14), cy - S(6), a.left + S(27), cy + S(6)), C.ac); Fill(RC(a.left + S(16), cy - S(1), a.left + S(25), cy + S(1)), C.on); } } Icon(I_FOLDER, cName + S(8), (a.top + a.bottom) / 2, C.sub, 14);
            T(d.substr(sl + 1), RC(cName + S(22), a.top, cRel - S(8), a.bottom), w.i ? g_f : g_fb, C.ink); wstr p = pr ? L"보호" : st == 2 ? L"보관 예정" : st == 1 ? L"일부 보관" : L"남김"; int pw = std::min(TW(p, g_fs) + S(14), std::max(0, cSize - cRel - S(4))); COLORREF pc = st ? C.head[3] : C.dst; RR(RC(cRel, a.top + S(2), cRel + pw, a.top + S(20)), 6, pc, pc); T(p, RC(cRel, a.top + S(1), cRel + pw, a.top + S(21)), g_fs, C.ink, DT_CENTER);
            T(L"폴더 내용 동일", RC(cRel, a.top + S(20), cSize - S(4), a.bottom), g_fs, C.sub); T(SizeText(z), RC(cSize, a.top, cDate - S(12), a.bottom), g_f, C.ink, DT_RIGHT); T(sl == wstr::npos ? L"" : d.substr(0, sl), RC(cDir, a.top, right, a.bottom), g_f, C.sub, DT_PATH_ELLIPSIS); if (hot) RowTip(a, cName, {{d.substr(sl + 1), cRel - S(30) - cName}, {sl == wstr::npos ? L"" : d.substr(0, sl), right - cDir}}, w.i ? g_f : g_fb); continue;
        }
        const Item& it = g_r->items[w.i];
        if (it.prot) Icon(I_LOCK, a.left + S(20), (a.top + a.bottom) / 2, C.sub, 13); else Check(a.left + S(12), a.top, rh, L"", it.sel, H_CHECK, n, L"선택하면 보관 폴더로 이동할 대상, 해제하면 원래 위치에 남깁니다.");
        T(MidCut(it.name(), cRel - S(8) - cName, it.rel == R_KEEP ? g_fb : g_f), RC(cName, a.top, cRel - S(8), a.bottom), it.rel == R_KEEP ? g_fb : g_f, C.ink); wstr p = it.prot ? L"보호" : it.sel ? L"보관 예정" : L"남김"; int pw = std::min(TW(p, g_fs) + S(14), std::max(0, cSize - cRel - S(4))); COLORREF pc = it.sel ? C.head[3] : C.dst; RR(RC(cRel, a.top + S(2), cRel + pw, a.top + S(20)), 6, pc, pc); T(p, RC(cRel, a.top + S(1), cRel + pw, a.top + S(21)), g_fs, C.ink, DT_CENTER);
        wstr relation = it.rel == R_KEEP ? (it.sel ? L"비교 기준" : L"남길 파일") : it.rel == R_EXACT ? L"파일 완전 동일" : RelName(it);
        wstr note = relation + L" · " + NoteOf(it);
        if (!DupSelect::In(g_dupScope, w.i)) { T(g_view != DupSelect::All && g.dirs.empty() ? L"비교 대상" : L"결과 밖", RC(cRel + pw + S(3), a.top + S(1), cSize - S(4), a.top + S(21)), g_fs, C.warn); note = L"비교용·현재 선택 범위 밖 · " + note; }
        T(relation + (it.rel != R_KEEP ? L" · " + NoteOf(it) : L""), RC(cRel, a.top + S(20), cSize - S(4), a.bottom), g_fs, it.can || it.rel == R_KEEP ? C.sub : C.warn);
        T(SizeText(it.size), RC(cSize, a.top, cDate - S(12), a.bottom), g_f, C.ink, DT_RIGHT); if (wDate) T(TimeText(it.mtime), RC(cDate, a.top, cDir - S(6), a.bottom), g_f, C.sub); T(it.dir(), RC(cDir, a.top, right, a.bottom), g_f, C.sub, DT_PATH_ELLIPSIS);
        if (hot) RowTip(a, cName, {{p + L" · " + it.name(), cRel - S(8) - cName}, {note, cSize - S(4) - cRel}, {it.dir(), right - cDir}}, it.rel == R_KEEP ? g_fb : g_f);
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
    int hh = S(38); RR(r, 8, C.paper, C.line); RR(RC(r.left, r.top, r.right, r.top + hh), 8, C.dst, C.line, true); Icon(I_EYE, r.left + S(19), r.top + hh / 2, C.ink, 15); T(L"파일 비교", RC(r.left + S(34), r.top, r.right, r.top + hh), g_fb, C.ink);
    if (g_r && g_cur >= 0 && g_cur < (int)g_rows.size() && g_rows[g_cur].t == RT_ITEM) {
        const Item& it = g_r->items[g_rows[g_cur].i];
        if (!it.prot) { wstr label = it.sel ? L"이 파일 남기기" : L"보관 대상으로 선택"; int width = TW(label, g_f) + S(24);
            Btn(r.right - width - S(6), r.top + S(5), S(28), label, 0, H_DUP_KEEP, false, true, L"현재 파일의 체크 상태를 바꿉니다.", 0, width); }
    }
    RECT b = RC(r.left + S(12), r.top + hh + S(4), r.right - S(12), r.bottom - S(8)); g_pvR = b; g_pvMax = 0; Add(b, H_PV);
    if (g_busy || !g_r || g_cur < 0 || g_cur >= (int)g_rows.size() || g_rows[g_cur].t == RT_HEAD) { T(L"목록에서 파일을 고르면 여기에 보입니다", b, g_f, C.faint, DT_CENTER); return; }
    HRGN rg = CreateRectRgn(b.left, b.top, b.right, b.bottom); SelectClipRgn(g_dc, rg); g_g->SetClip(G::Rect(b.left, b.top, W(b), H(b))); int y = b.top + S(6) - g_pvTop, w = W(b), x = b.left; const Row& q = g_rows[g_cur];
    if (q.t == RT_DIR) {
        const Group& g = g_r->groups[q.g]; y += Lines(L"아래 폴더들은 속 파일의 이름과 내용이 모두 똑같습니다.", x, y, w, g_f, C.sub) + S(10);
        for (size_t k = 0; k < g.dirs.size(); ++k) y += Lines((DirState(g, (int)k) == 2 ? L"보관 예정: " : DirState(g, (int)k) == 1 ? L"일부 보관: " : L"남김: ") + g.dirs[k], x, y, w, k ? g_f : g_fb, C.ink) + S(8);
        y += S(4); auto di = DirItems(g, q.i); for (size_t k = 0; k < di.size() && k < 200; ++k) y += Lines(g_r->items[di[k]].path.substr(g.dirs[q.i].size() + 1) + L"  (" + SizeText(g_r->items[di[k]].size) + L")", x, y, w, g_f, C.sub) + S(2);
    } else {
        const Item& a = g_r->items[q.i]; y += Lines(a.prot ? L"보호 파일 · 그대로 남습니다" : a.sel ? L"보관 예정 · 보관 폴더로 이동" : L"남김 · 원래 위치에 유지", x, y, w, g_fb, a.sel ? C.warn : C.ok) + S(6); const Item* base = a.base >= 0 ? &g_r->items[a.base] : nullptr; int more = 0;
        const Item* via = nullptr; const Group& gg = g_r->groups[q.g];
        if (gg.dirs.empty() && a.base >= 0 && g_view != DupSelect::All) { base = &g_r->items[a.base]; }
        else if (gg.dirs.empty() && a.base >= 0) {  // 어느 줄을 눌러도 맨 위는 늘 이 묶음의 남길 파일. 판정이 다른 파일과 견준 것이면 그 파일도 아래에 보여 줌
            int b = a.base, n = 0; while (b != gg.items[0] && g_r->items[b].rel <= R_SAME && g_r->items[b].base >= 0 && n++ < 1000) b = g_r->items[b].base;
            if (b != gg.items[0] && !a.otherShot) via = &g_r->items[a.base]; base = &g_r->items[gg.items[0]];
        }
        if (!base && a.rel != R_UNPACKED) { const Item* any = nullptr; for (int k : Peers(*g_r, q.i)) { const Item& z = g_r->items[k]; ++more; if (!any) any = &z; if (!base && z.base == q.i && (g_view == DupSelect::All || DupSelect::In(g_dupScope,k))) base = &z; } if (!base) base = any; if (more) --more; }  // 남길 파일을 골라도 짝을 함께 보여 줌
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
        wstr mh = &sub != &a ? wstr(sub.sel ? L"옮길 파일" : L"비교 대상") + (more ? L" (이 밖에 " + std::to_wstring(more) + L"개)" : L"") : wstr();
        bool cmp = g_cmp.size() == 2, keepFirst = base && &sub == &a;  // 남길 파일을 늘 위(왼쪽)에 놓음
        const Item &p1 = keepFirst ? *base : a; const Item* p2 = keepFirst ? &a : base; wstr h1 = cmp ? L"파일 1" : p1.sel ? L"옮길 파일" : p1.rel == R_KEEP ? L"남길 파일" : keepFirst ? L"비교 대상" : L"현재 파일", h2 = cmp ? L"파일 2" : keepFirst ? (a.sel ? L"옮길 파일" : L"현재 파일") : mh.c_str();
        one(p1, h1.c_str(), x); if (p2) { low = y; if (two) y = top; one(*p2, h2.c_str(), two ? x + cw + S(14) : x); y = std::max(y, low); }
        if (via) one(*via, L"실제 비교 대상", x);
        if (!sub.only.empty()) { Fill(RC(x, y, x + w, y + 1), C.line); y += S(8); y += Lines(sub.rel == R_UNPACKED ? wstr(L"압축 해제 폴더") : sub.cat == C_ARC ? sub.name() + L"에만 있는 파일" : sub.name() + L"에만 있는 글", x, y, w, g_fb, C.warn) + S(4); for (auto& s : sub.only) { y += Lines(L"· " + s, x, y, w, g_f, C.ink) + S(4); } y += S(6); }
        if (cmp && base && !p1.only.empty()) { Fill(RC(x, y, x + w, y + 1), C.line); y += S(8); y += Lines(p1.name() + L"에만 있는 내용", x, y, w, g_fb, C.warn) + S(4); for (auto& s : p1.only) y += Lines(L"· " + s, x, y, w, g_f, C.ink) + S(4); y += S(6); }
        const Item& hd = a.rel == R_EXACT && base ? *base : a; if (hd.text && !hd.text->head.empty()) { Fill(RC(x, y, x + w, y + 1), C.line); y += S(8); y += Lines(L"본문 미리보기", x, y, w, g_fb, C.ac) + S(4); y += Lines(hd.text->head, x, y, w, g_f, C.sub) + S(4); }
        if (hd.arc) { Fill(RC(x, y, x + w, y + 1), C.line); y += S(8); y += Lines(L"압축 내부 파일", x, y, w, g_fb, C.ac) + S(4); for (size_t k = 0; k < hd.arc->names.size() && k < 60; ++k) y += Lines(hd.arc->names[k], x, y, w, g_f, C.sub) + S(1); }
    }
    SelectClipRgn(g_dc, nullptr); g_g->ResetClip(); DeleteObject(rg); g_pvMax = std::max(0, y + g_pvTop - (int)b.bottom); if (g_pvTop > g_pvMax) { g_pvTop = g_pvMax; InvalidateRect(g_wnd, nullptr, FALSE); }
    if (g_pvMax) { int tot = g_pvMax + H(b), th = std::max(S(24), H(b) * H(b) / tot), ty = b.top + (H(b) - th) * g_pvTop / g_pvMax; Fill(RC(b.right + S(5), ty, b.right + S(9), ty + th), C.line); }
}
// ---------------------------------------------------------------- 파일명 일괄 변경: 상태와 그리기
// 오른쪽 칸은 한 번에 한 단계만 펼침. 각 단계의 칸은 Fields() 한 곳에서 정함
static std::vector<NameFile> g_nf; static DirNames g_nd; static std::vector<int> g_nv; static std::vector<Step> g_st;
static int g_ncur = -1, g_stOpen = -1, g_stTop = 0, g_stMax = 0, g_ntab = 0, g_nsort = 0, g_nChg = 0, g_nChk = 0, g_nOn = 0, g_metaHave = 0; static u64 g_nProt = 0;
static bool g_nflip = false, g_nfold = false, g_ndirty = true, g_stMore = false; static wstr g_nfilter; static RECT g_stR, g_inR; static int g_inAt = -1, g_ndrag = -1; static POINT g_nd0; static bool g_nmoved = false;
struct Ed { HWND h = nullptr; int step = -1, kind = 0, idx = 0, epoch = -1; bool used = false; RECT r = {}; }; static Ed g_ed[9]; static const int kEdOne = 7;  // 앞 7개 한 줄, 뒤 2개 여러 줄
static int g_edEpoch = 0; static bool g_edLock = false; static HWND g_inEd;
static int g_nQuickCat = -1; // 간편 작업 분류, -1은 분류 목록
static bool g_adv = false, g_advTmp = false, g_nkeep = false; static int g_nclash = 0; static wstr g_job;  // 기본/고급, 바꾼 뒤 방법 남기기, 이름이 겹칠 때, 기본에서 고른 작업 이름
enum { FT, FM, FN, FC, FK, FX, FB, FI };  // 글자, 여러 줄, 숫자, 고르기, 켜고 끄기, 넣을 것, 단추, 설명
struct Fld { int k; wstr label; int idx; std::vector<const wchar_t*> opt; const wchar_t* tip; bool adv = false; };  // adv: 고급에서만 보임
// 메뉴 표시는 엔진의 작업 ID·저장 형식과 분리한다.
static const wchar_t* const kUIOpName[] = {L"글자 바꾸기", L"글자 지우기", L"글자 추가", L"글자 위치 바꾸기", L"글자 형식 바꾸기", L"공백·밑줄 정리", L"번호 붙이기", L"숫자 자릿수·값 변경", L"회차 맞추기", L"날짜 형식 통일", L"새 이름 만들기", L"이름 분리·재배치", L"이름 목록으로 변경", L"다른 파일과 이름 맞추기", L"깨진 이름 복구", L"확장자 변경", L"정규식으로 변경", L"회차 뒤 표시 정리", L"소설 이름 형식"};
static_assert(sizeof kUIOpName / sizeof kUIOpName[0] == OP_N, "Every rename operation must have a UI label");
static const wchar_t* const kNSort[] = {L"폴더·이름 순", L"이름 순", L"확장자 순", L"크기 순", L"수정일 순", L"사용자 지정 순서"};
static std::vector<Fld> Fields(const Step& s) {
    static const std::vector<const wchar_t*> kEpi = {L"이름 그대로", L"1-00이면 본문에서 읽어 채움", L"늘 본문에 맞춤"}; static const wchar_t kEpiTip[] = L"글을 읽어 1화~70화 같은 제목에서 마지막 회차를 찾습니다. 늘 본문에 맞춤은 모든 글을 읽으므로 오래 걸릴 수 있습니다.";
    std::vector<Fld> v; auto T1 = [&](const wchar_t* l, int i = 0, const wchar_t* t = nullptr) { v.push_back({FT, l, i, {}, t}); }; auto C1 = [&](const wchar_t* l, int i, std::vector<const wchar_t*> o, const wchar_t* t = nullptr) { v.push_back({FC, l, i, o, t}); }; auto N1 = [&](const wchar_t* l, int i) { v.push_back({FN, l, i, {}, nullptr}); }; auto K1 = [&](const wchar_t* l, int i, const wchar_t* t = nullptr) { v.push_back({FK, l, i, {}, t}); }; auto A = [&] { v.back().adv = true; }; auto X1 = [&](int i) { v.push_back({FX, L"", i, {}, L"누르면 글자 칸에 들어갑니다. 파일마다 알맞은 값으로 바뀝니다."}); }; auto I1 = [&](const wchar_t* l) { v.push_back({FI, l, 0, {}, nullptr}); };
    switch (s.op) {
    case OP_REPLACE: v.push_back({FM, L"찾을 글자 (한 줄에 하나씩)", 0, {}, nullptr}); v.push_back({FM, L"바꿀 글자 (비우면 지움)", 1, {}, nullptr}); C1(L"적용 위치", 0, {L"모두", L"처음 것만", L"마지막 것만"}); A(); K1(L"대소문자 구분", 1); A(); K1(L"* 와 ? 를 아무 글자로 보기", 2, L"예) [*] 는 대괄호와 그 속의 모든 글자"); A(); break;
    case OP_REMOVE: { C1(L"지울 것", 0, {L"괄호와 그 속", L"입력한 글자", L"복사본 표시 (1)", L"숫자 모두", L"기호 모두", L"앞부분 글자 수", L"뒷부분 글자 수", L"중간 글자 수", L"기준 글자 앞부분", L"기준 글자 뒷부분", L"두 글자 사이", L"한글 모두", L"영문 모두", L"한자 모두", L"일본어 가나 모두", L"앞 몇 글자만 남기기", L"이름 전체", L"숫자만 남기고 모두"}); int m = s.n[0];
        if (m == RM_BRACKET) C1(L"괄호", 1, {L"모든 괄호", L"[ ] 만", L"( ) 만", L"{ } 만", L"그 밖의 괄호만", L"설명만 (상·하·외전·숫자는 남김)", L"번역·수정 같은 꼬리표만"}); if (m == RM_TEXT) { v.push_back({FM, L"지울 글자 (한 줄에 하나씩)", 0, {}, nullptr}); C1(L"적용 위치", 1, {L"모두", L"처음 것만", L"마지막 것만"}); A(); K1(L"대소문자 구분", 2); A(); } if (m == RM_FRONT || m == RM_BACK || m == RM_KEEP) N1(L"글자 수", 1); if (m == RM_AT) { N1(L"시작 위치", 1); N1(L"글자 수", 2); }
        if (m == RM_BEFORE || m == RM_AFTER) { T1(L"기준 글자"); C1(L"기준 위치", 3, {L"처음 것 기준", L"마지막 것 기준"}); K1(L"기준 글자도 지움", 2); } if (m == RM_BETWEEN) { T1(L"시작 글자"); T1(L"끝 글자", 1); K1(L"시작·끝 글자도 지움", 2); } break; }
    case OP_INSERT: T1(L"추가할 글자"); X1(0); C1(L"위치", 0, {L"맨 앞", L"맨 뒤", L"몇 번째 글자 뒤", L"어떤 글자의 앞", L"어떤 글자의 뒤"}); if (s.n[0] == 2) N1(L"글자 위치", 1); if (s.n[0] > 2) T1(L"기준 글자", 1); break;
    case OP_SHIFT: C1(L"옮길 것", 0, {L"첫 괄호 묶음", L"마지막 괄호 묶음", L"입력한 글자", L"앞 몇 글자", L"뒤 몇 글자"}); if (s.n[0] == 2) T1(L"글자"); if (s.n[0] > 2) N1(L"글자 수", 1); C1(L"이동 위치", 2, {L"맨 앞으로", L"맨 뒤로"}); T1(L"구분 문자", 1); break;
    case OP_CASE: C1(L"바꾸기", 0, {L"모두 소문자", L"모두 대문자", L"낱말마다 첫 글자 대문자", L"첫 글자만 대문자", L"전각 → 반각", L"번체 → 간체", L"악센트 없애기 (é → e)"}); break;
    case OP_TIDY: K1(L"밑줄 _ 을 공백으로", 0); K1(L"점 . 을 공백으로", 1); K1(L"연속·앞뒤 공백 정리", 2); C1(L"공백 처리", 3, {L"그대로", L"밑줄 _ 로", L"붙임표 - 로", L"모두 없앰"}); break;
    case OP_NUMBER: C1(L"위치", 3, {L"맨 앞", L"맨 뒤", L"이름 대신"}); C1(L"번호 모양", 5, {L"1, 2, 3", L"A, B, C", L"a, b, c", L"가, 나, 다"}); A(); N1(L"시작 번호", 0); N1(L"증가값", 1); A(); if (!s.n[5]) N1(L"자릿수", 2); if (s.n[3] != 2) { T1(L"구분 문자"); A(); } K1(L"폴더마다 새로 시작", 4); A(); K1(L"확장자만 다른 짝은 같은 번호", 6, L"예) 사진1.jpg 와 사진1.raw, 영상과 자막"); A(); I1(L"목록에 보이는 차례로 붙습니다. 줄을 끌어 차례를 바꿀 수 있습니다."); break;
    case OP_PAD: C1(L"대상 숫자", 2, {L"모든 숫자", L"첫 숫자", L"마지막 숫자"}); N1(L"자릿수", 0); N1(L"더하거나 뺄 값", 1); A(); I1(L"자릿수 1은 앞의 0을 없앱니다. 0은 자릿수를 그대로 둡니다. 더할 값에는 -10처럼 뺄 값도 적을 수 있습니다."); A(); break;
    case OP_EPISODE: C1(L"자릿수", 0, {L"자동 (긴 회차에 맞춤)", L"1", L"2", L"3", L"4"}); T1(L"구분 문자"); C1(L"화·회 글자", 1, {L"그대로", L"없앰"}, L"권·부·편은 뜻이 달라질 수 있어 늘 남깁니다."); C1(L"권수 자릿수", 4, {L"회차와 같게", L"03권", L"3권"}); A(); C1(L"완결 표시", 2, {L"그대로", L"'완'으로 통일", L"없앰"}); C1(L"마지막 회차", 3, kEpi, kEpiTip); I1(L"1-44, 1화~44화, 제3화, 5권 같은 것을 알아봅니다."); break;
    case OP_TAIL: C1(L"회차 뒤 표시", 0, {L"그대로 둠", L"_검  (검수 완료)", L"_完_검  (완결+검수)", L"_19禁_검  (19금+검수)", L"없앰", L"직접 적기"}); if (s.n[0] == 5) T1(L"입력할 표시", 0, L"예) _교정"); C1(L"마지막 회차", 3, kEpi, kEpiTip); if (s.n[0]) K1(L"완결·19금 표시는 남기기", 2, L"끄면 완, 完, 19禁 같은 표시도 떼고 고른 꼬리글만 붙입니다."); I1(s.n[0] ? L"회차 뒤의 T, 검, 번역, 정제완료 같은 표시를 떼고 하나로 맞춥니다. (외전 포함)처럼 모르는 말은 남깁니다." : L"꼬리글은 건드리지 않고 회차만 고칩니다."); break;
    case OP_NOVEL: C1(L"형식", 0, {L"작가 - 작품 권수 완결 (장르)", L"[작가] 작품 권수 완결 (장르)", L"작품 권수 완결 [작가] (장르)", L"작품 권수 완결 (장르)", L"작가-작품-권수-완결-장르", L"직접 정하기"}, L"번역 표시는 맨 앞에 옵니다. 자리를 바꾸려면 '직접 정하기'를 고르세요."); if (s.n[0] == 5) { T1(L"사용자 지정 형식", 0, L"예) [{번역}] {작품} {권수} {완결} {장르}"); v.push_back({FX, L"N", 0, {}, L"누르면 내 형식에 들어갑니다. 파일에 없는 것은 괄호까지 함께 빠집니다."}); }
        C1(L"번역 표시", 5, {L"이름에 있는 대로", L"고른 파일 모두 '번역'", L"고른 파일 모두 'AI번역'", L"고른 파일 모두 '기계번역'", L"없앰"}, L"고른 파일에 한꺼번에 [번역], [AI번역] 같은 표시를 붙일 수 있습니다."); C1(L"작가를 모르면", 1, {L"그대로 두고 모아 보기", L"앞쪽을 작가로", L"뒤쪽을 작가로"}, L"'가-나 1-44'처럼 어느 쪽이 작가인지 알 수 없을 때입니다. 한 파일씩 고르려면 목록에서 오른쪽 단추를 누르세요."); C1(L"권수 모양", 2, {L"001-044 · 03권", L"01-44 · 03권", L"1-44 · 3권"}); C1(L"완결 표시", 3, {L"완", L"완결", L"完"}); C1(L"@이름은", 4, {L"끝에 그대로 둠", L"작가로 봄", L"지움"}, L"올린 이의 별명일 때가 많아 처음에는 끝에 남겨 둡니다."); v.push_back({FM, L"작가 이름 (한 줄에 하나씩)", 1, {}, nullptr}); if (s.t[1].empty()) A(); I1(L"이름에 없는 것은 비우고, 모르는 말은 지우지 않고 끝에 남깁니다."); break;
    case OP_DATE: T1(L"날짜 형식"); K1(L"여섯 자리(261224)도 날짜로 보기", 0); I1(L"YYYY 년, YY 두 자리 년, MM 월, DD 일"); break;
    case OP_TEMPLATE: T1(L"새 이름"); X1(0); if (s.t[0].find(L"{찍은날") != wstr::npos) K1(L"찍은 날이 없으면 수정한 날 쓰기", 7, L"화면 캡처나 메신저로 받은 사진에는 찍은 날이 없는 경우가 많습니다."); K1(L"번호를 폴더마다 새로 시작", 4); A(); K1(L"확장자만 다른 짝은 같은 번호", 6, L"예) 사진1.jpg 와 사진1.raw, 영상과 자막"); A(); break;
    case OP_SPLIT: T1(L"구분 문자"); T1(L"새 이름 형식", 1); X1(1); I1(L"{1} 첫 조각, {2} 둘째 조각, {2+} 둘째부터 끝까지"); break;
    case OP_LIST: C1(L"적용 방법", 0, {L"목록에 보이는 차례대로", L"옛 이름 → 새 이름"}); v.push_back({FM, s.n[0] ? L"옛 이름, 탭, 새 이름 (한 줄에 하나씩)" : L"새 이름 (한 줄에 하나씩)", 0, {}, nullptr}); v.push_back({FB, L"현재 이름 불러오기", 0, {}, L"지금 이름을 모두 넣습니다. 고치거나 엑셀에 붙여 바꾼 뒤 다시 붙여넣으세요."}); v.push_back({FB, L"목록 파일 불러오기…", 1, {}, L"txt나 csv 파일에서 읽습니다."}); break;
    case OP_MATCH: C1(L"맞출 것", 0, {L"자막 → 영상 이름", L"영상 → 자막 이름", L"확장자를 직접 적기"}); if (s.n[0] == 2) { T1(L"변경할 확장자"); T1(L"기준 확장자", 1); } C1(L"대상 찾기", 1, {L"회차 번호로", L"이름 차례대로"}); A(); I1(L"같은 폴더 안에서 짝을 찾습니다."); break;
    case OP_FIX: K1(L"맥에서 풀린 자모 합치기", 0); K1(L"%EA%B0%80 · &amp; 되돌리기", 1); K1(L"깨진 한글(¾ß¹®) 되살리기", 2); K1(L"금지 글자·보이지 않는 글자·끝의 점 고치기", 3); break;
    case OP_EXT: C1(L"바꾸기", 0, {L"소문자로", L"대문자로", L"다른 확장자로", L"끝에 하나 더 붙이기", L"없애기", L"실제 형식에 맞추기"}); if (s.n[0] == 2 || s.n[0] == 3) T1(L"확장자"); I1(s.n[0] == 5 ? L"파일 속을 보고 png인데 jpg로 된 것 등을 바로잡습니다." : L"이름표만 바뀌고 파일 형식은 변환되지 않습니다."); break;
    case OP_REGEX: T1(L"찾을 규칙"); T1(L"바꿀 글자", 1, L"찾은 묶음은 $1, $2 로 넣습니다."); X1(1); C1(L"적용 위치", 0, {L"모두", L"처음 것만"}); K1(L"대소문자 구분", 1); I1(L"\\d 숫자  \\s 빈칸  . 아무 글자  + 하나 이상\n(…) 묶음 → $1   예) (.+) (\\d+)화 → $2 $1"); break;
    } return v;
}
static bool HasScope(int op) { return op != OP_LIST && op != OP_MATCH && op != OP_EXT && op != OP_FIX; }
struct QuickJob { const wchar_t *name, *ex; int ico; };
static const QuickJob kQuick[] = {{L"소설 이름 정리", L"[완결] 검객_1-44(1) @이름 → 검객 001-044 완", I_LIST}, {L"소설 이름 형식 맞추기", L"작가 · 작품 · 권수 · 완결 · 장르 · 번역의 순서를 하나로", I_PEN}, {L"회차·완결 표시 정리", L"제목_1-00_T_검 → 제목_1-70_검", I_CHECK}, {L"글자 바꾸기", L"여러 글자를 한 번에 바꾸거나 지움", I_SEARCH}, {L"글자 지우기", L"앞·뒤 몇 글자, 괄호 속, 적은 글자", I_X}, {L"글자 추가", L"여행.jpg → 제주 여행.jpg", I_PEN}, {L"번호 붙이기", L"가.jpg, 나.jpg → 가 001.jpg, 나 002.jpg", I_LIST}, {L"번호 자릿수 맞추기", L"1화, 12화 → 001화, 012화", I_CHECK}, {L"촬영일로 이름 만들기", L"IMG_3921.jpg → 2026-12-24 001.jpg", I_EYE}, {L"자막 이름 맞추기", L"ep01.srt → [자막] 드라마 01.srt", I_TWO}, {L"괄호와 복사본 표시 지우기", L"[완결] 하늘 (1).txt → 하늘.txt", I_X}, {L"깨진 이름 고치기", L"%EA%B0%80, 풀린 자모, ¾ß¹® → 야문", I_INFO}, {L"이름 목록으로 변경", L"엑셀이나 메모장에서 만든 이름을 붙여넣기", I_FOLDER}};
struct QuickCat { const wchar_t* name; const wchar_t* ex; int ico; std::vector<int> quick, ops; };
static const QuickCat kQuickCat[] = {
    {L"글자 편집", L"글자 찾아 바꾸기, 앞뒤 글자, 괄호·복사본", I_PEN, {3,4,5,10}, {OP_SHIFT,OP_TIDY,OP_CASE,OP_SPLIT}},
    {L"번호·이름 만들기", L"번호 붙이기, 자릿수, 새 이름·기존 날짜", I_LIST, {6,7}, {OP_TEMPLATE,OP_DATE}},
    {L"소설 파일명 정리", L"제목·작가·회차·완결·번역 표시", I_CHECK, {0,1,2}, {OP_EPISODE}},
    {L"사진·영상·음악", L"찍은 날짜·자막·사진과 음악 정보", I_EYE, {8,9}, {OP_TEMPLATE,OP_MATCH}},
    {L"이름 복구·목록", L"깨진 이름, 목록 가져오기, 확장명·정규식", I_FOLDER, {11,12}, {OP_EXT,OP_REGEX}}
};

static int RowsN() { return g_mode ? (int)g_nv.size() : (int)g_rows.size(); }
static int& TopR() { static int nt = 0; return g_mode ? nt : g_top; }
static void HalfBtn(const RECT& r, bool left, COLORREF bg, COLORREF edge) { int d = S(7) * 2, w = W(r) - 1, h = H(r) - 1; G::GraphicsPath p; if (left) { p.AddArc(r.left, r.top, d, d, 180, 90); p.AddLine((INT)(r.left + d), (INT)r.top, (INT)(r.left + w), (INT)r.top); p.AddLine((INT)(r.left + w), (INT)r.top, (INT)(r.left + w), (INT)(r.top + h)); p.AddArc((INT)r.left, (INT)(r.top + h - d), d, d, 90, 90); } else { p.AddArc((INT)(r.left + w - d), (INT)r.top, d, d, 270, 90); p.AddArc((INT)(r.left + w - d), (INT)(r.top + h - d), d, d, 0, 90); p.AddLine((INT)(r.left + w - d), (INT)(r.top + h), (INT)r.left, (INT)(r.top + h)); p.AddLine((INT)r.left, (INT)(r.top + h), (INT)r.left, (INT)r.top); } p.CloseFigure(); G::SolidBrush b(GC(bg)); g_g->FillPath(&b, &p); G::Pen q(GC(edge), 1.0f); g_g->DrawPath(&q, &p); g_g->Flush(G::FlushIntentionSync); }
static int ModeBtns(int x, int y, int h) {  // [중복 정리 | 파일명 일괄 변경]
    static const wchar_t* const n[] = {L"중복 정리", L"파일명 일괄 변경"}; static const wchar_t* const tip[] = {L"내용이 같은 파일을 찾아 정리합니다.", L"여러 파일의 이름을 한꺼번에 바꿉니다. 바뀔 이름을 먼저 보고 나서 바꿉니다."}; RECT r[2]; int x0 = x; for (int i = 0; i < 2; ++i) { int w = TW(n[i], g_fb) + S(48); r[i] = RC(x, y, x + w, y + h); x += w - 1; }
    for (int k = 0; k < 2; ++k) { int i = k ? g_mode : 1 - g_mode; bool a = i == g_mode, hot = IsHot(H_MODE, i) && !g_busy; HalfBtn(r[i], i == 0, a ? C.sel : hot ? C.strip : C.paper, a ? C.ac : C.edge); Icon(i ? I_PEN : I_TWO, r[i].left + S(20), y + h / 2, a ? C.ac : C.sub, 15); T(n[i], RC(r[i].left + S(34), y, r[i].right, y + h), a ? g_fb : g_f, a ? C.ac : hot ? C.ink : C.sub); Add(r[i], H_MODE, i, tip[i]); } return x - x0;
}
static void BarFit(HWND h) { RECT r; GetClientRect(h, &r); bool need = (int)SendMessageW(h, EM_GETLINECOUNT, 0, 0) * S(16) > H(r) + S(2), has = GetWindowLongW(h, GWL_STYLE) & WS_VSCROLL; if (need != has) ShowScrollBar(h, SB_VERT, need); }  // 줄이 넘칠 때만 스크롤 막대
// 글자 칸: 틀은 직접 그리고 속에 윈도우 입력 칸을 올림
static void PutEd(bool multi, RECT box, const RECT& clip, int step, int kind, int idx, const wstr& text) {
    RR(box, 5, C.paper, C.edge); int a = multi ? kEdOne : 0, b = multi ? 9 : kEdOne; Ed* e = nullptr; for (int i = a; i < b && !e; ++i) if (!g_ed[i].used && g_ed[i].step == step && g_ed[i].kind == kind && g_ed[i].idx == idx) e = &g_ed[i]; for (int i = a; i < b && !e; ++i) if (!g_ed[i].used) { bool taken = false; if (g_ed[i].h == GetFocus()) taken = true; if (!taken) e = &g_ed[i]; } for (int i = a; i < b && !e; ++i) if (!g_ed[i].used) e = &g_ed[i]; if (!e) return; e->used = true;
    RECT r = multi ? RC(box.left + S(6), box.top + S(4), box.right - S(3), box.bottom - S(4)) : RC(box.left + S(8), (box.top + box.bottom - S(17)) / 2, box.right - S(5), (box.top + box.bottom - S(17)) / 2 + S(17)); bool in = r.top >= clip.top && r.bottom <= clip.bottom;
    if (!EqualRect(&r, &e->r)) { e->r = r; SetWindowPos(e->h, nullptr, r.left, r.top, W(r), H(r), SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS); InvalidateRect(e->h, nullptr, TRUE); }
    if (e->step != step || e->kind != kind || e->idx != idx || e->epoch != g_edEpoch) { e->step = step; e->kind = kind; e->idx = idx; e->epoch = g_edEpoch; g_edLock = true; SetWindowTextW(e->h, text.c_str()); SendMessageW(e->h, EM_SETSEL, 0, 0); SendMessageW(e->h, EM_SCROLLCARET, 0, 0); g_edLock = false; }
    if ((IsWindowVisible(e->h) != 0) != in) ShowWindow(e->h, in ? SW_SHOWNA : SW_HIDE); if (multi) BarFit(e->h);
}
static void HideEds() { for (auto& e : g_ed) { if (!e.used && e.h && IsWindowVisible(e.h)) { if (GetFocus() == e.h) SetFocus(g_wnd); ShowWindow(e.h, SW_HIDE); } if (!e.used) e.step = -1; } }
static int WrapH(const wstr& s, int w) { RECT m = RC(0, 0, w, 10); SelectObject(g_dc, g_f); DrawTextW(g_dc, s.c_str(), (int)s.size(), &m, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT); return H(m); }
static int DrawFields(int i, int x, int y, int w, const RECT& b) {  // 펼친 단계의 칸들. 쓴 높이를 돌려줌
    Step& s = g_st[i]; auto v = Fields(s); int y0 = y, lb = S(86), rh = S(31), cx = x + lb, e = x + w; auto lab = [&](const wstr& t, int y) { T(t, RC(x, y, cx - S(4), y + S(25)), g_f, C.sub); };
    if (g_adv && s.op != OP_LIST) { bool custom = s.scope != NewStep(s.op).scope || s.condK; bool more = g_stMore || custom; v.push_back({-1, custom ? L"적용 범위·조건 초기화…" : more ? L"상세 설정 접기" : L"적용 범위·조건 설정", custom ? 2 : more ? 1 : 0, {}, nullptr}); if (more) { if (HasScope(s.op)) v.push_back({-2, L"변경 범위", 0, {L"이름만", L"확장자만", L"확장자까지"}, L"확장자는 보통 그대로 두는 것이 안전합니다."}); v.push_back({-3, L"적용 조건", 0, {L"모든 파일", L"이 글자가 든 파일만", L"이 글자가 없는 파일만", L"이 확장자만", L"이 크기 이상만", L"이 날짜 이후만"}, L"조건에 맞는 파일에만 이 단계를 씁니다."}); } }
    for (size_t k = 0; k < v.size(); ++k) {
        auto& f = v[k]; int a = (int)k; if (f.adv && !g_adv) continue; auto hitIn = [&](RECT r, int id, const wchar_t* tip = nullptr) { RECT z; if (IntersectRect(&z, &r, &b)) Add(z, id, a, tip); };
        auto combo = [&](const wstr& val, int id) { RECT r = RC(cx, y, e, y + S(25)); bool hot = IsHot(id, a); RR(r, 6, hot ? C.strip : C.paper, hot ? C.ac : C.edge); T(val, RC(r.left + S(9), r.top, r.right - S(22), r.bottom), g_f, C.ink); Icon(I_DOWN, r.right - S(13), (r.top + r.bottom) / 2, C.sub, 14); hitIn(r, id, f.tip); };
        switch (f.k) {
        case FT: lab(f.label, y); PutEd(false, RC(cx, y, e, y + S(25)), b, i, FT, f.idx, s.t[f.idx]); y += rh; break;
        case FN: lab(f.label, y); PutEd(false, RC(cx, y, cx + S(84), y + S(25)), b, i, FN, f.idx, std::to_wstring(s.n[f.idx])); y += rh; break;
        case FM: { T(f.label, RC(x, y, e, y + S(20)), g_f, C.sub); y += S(21); int h = s.op == OP_LIST ? S(170) : S(56); PutEd(true, RC(x, y, e, y + h), b, i, FM, f.idx, s.t[f.idx]); y += h + S(8); break; }
        case FC: lab(f.label, y); combo(f.opt[std::max(0, std::min((int)f.opt.size() - 1, s.n[f.idx]))], H_FC); y += rh; break;
        case FK: { int z = S(17); RECT q = RC(x, y + S(3), x + z, y + S(3) + z); bool on = s.n[f.idx] != 0; RR(q, 3, on ? C.ac : C.paper, on || IsHot(H_FK, a) ? C.ac : C.edge); if (on) Icon(I_CHECK, (q.left + q.right) / 2, (q.top + q.bottom) / 2, C.on, 13); T(f.label, RC(x + z + S(7), y, e, y + S(23)), g_f, C.ink); hitIn(RC(x, y, e, y + S(23)), H_FK, f.tip); y += S(27); break; }
        case FX: if (f.label == L"N") { static const wchar_t* const nv[] = {L"번역", L"작가", L"작품", L"권수", L"완결", L"장르", L"그밖"}; int bx = x, by = y; for (int q = 0; q < 7; ++q) { int bw = TW(nv[q], g_f) + S(16); if (bx + bw > e) { bx = x; by += S(28); } RECT r = RC(bx, by, bx + bw, by + S(24)), z2; int ar = a + q * 100; bool hot = IsHot(H_FX, ar); RR(r, 6, hot ? C.sel : C.pane, hot ? C.ac : C.line); T(nv[q], RC(r.left + S(8), r.top, r.right - S(4), r.bottom), g_f, C.ink); if (IntersectRect(&z2, &r, &b)) Add(z2, H_FX, ar, f.tip); bx += bw + S(5); } y = by + rh; break; }
            { static const wchar_t* const ch[] = {L"번호", L"지금 이름", L"폴더", L"찍은 날", L"더 보기"}; int bx = x, by = y; for (int q = 0; q < 5; ++q) { int bw = TW(ch[q], g_f) + (q == 4 ? S(30) : S(16)); if (bx + bw > e) { bx = x; by += S(28); } RECT r = RC(bx, by, bx + bw, by + S(24)), z2; int ar = a + q * 100; bool hot = IsHot(H_FX, ar); RR(r, 6, hot ? C.sel : C.pane, hot ? C.ac : C.line); T(ch[q], RC(r.left + S(8), r.top, r.right - (q == 4 ? S(18) : S(4)), r.bottom), g_f, C.ink); if (q == 4) Icon(I_DOWN, r.right - S(11), (r.top + r.bottom) / 2, C.sub, 13); if (IntersectRect(&z2, &r, &b)) Add(z2, H_FX, ar, f.tip); bx += bw + S(5); } y = by + rh; break; }
        case FB: { int bw = TW(f.label, g_f) + (f.k == FX ? S(34) : S(20)); int bx = f.k == FX ? cx : x; if (bx + bw > e) bx = std::max(x, e - bw); RECT r = RC(bx, y, std::min(e, bx + bw), y + S(25)); int id = f.k == FX ? H_FX : H_FB; bool hot = IsHot(id, a); RR(r, 6, hot ? C.sel : C.pane, hot ? C.ac : C.line); T(f.label, RC(r.left + S(9), r.top, r.right - (f.k == FX ? S(20) : S(6)), r.bottom), g_f, C.ink); if (f.k == FX) Icon(I_DOWN, r.right - S(12), (r.top + r.bottom) / 2, C.sub, 13); hitIn(r, id, f.tip); y += rh; break; }
        case FI: { int h = WrapH(f.label, w); T(f.label, RC(x, y, e, y + h), g_f, C.faint, DT_WORDBREAK); y += h + S(6); break; }
        case -1: { Fill(RC(x, y + S(2), e, y + S(3)), C.line); y += S(6); RECT r = RC(x, y, x + TW(f.label, g_f) + S(22), y + S(22)); bool hot = IsHot(H_FMORE, a); T(f.label, RC(x, y, e, y + S(22)), g_f, hot ? C.ac : C.sub); Icon(f.idx == 2 ? I_X : f.idx ? I_UP : I_DOWN, r.right - S(9), y + S(11), hot ? C.ac : C.sub, 13); hitIn(r, H_FMORE); y += S(26); break; }
        case -2: lab(f.label, y); combo(f.opt[s.scope], H_FSCOPE); y += rh; break;
        case -3: { lab(f.label, y); combo(f.opt[s.condK], H_FCOND); y += rh; if (s.condK) { static const wchar_t* const h[] = {L"", L"여러 개는 | 로 나눔", L"여러 개는 | 로 나눔", L"예) jpg, png", L"예) 10MB", L"예) 2026-12-24"}; PutEd(false, RC(cx, y, e, y + S(25)), b, i, -3, 0, s.condT); y += S(27); T(h[s.condK], RC(cx, y, e, y + S(18)), g_fs, C.faint); y += S(22); } break; }
        }
    }
    wstr why; if (!StepOk(s, why)) { int h = WrapH(why, w); T(why, RC(x, y, e, y + h), g_f, C.warn, DT_WORDBREAK); y += h + S(6); } return y - y0;
}
static void DrawSteps(RECT r) {
    int hh = S(38); RR(r, 8, C.paper, C.line); RR(RC(r.left, r.top, r.right, r.top + hh), 8, C.dst, C.line, true); if (g_st.empty()) { Icon(I_PEN, r.left + S(19), r.top + hh / 2, C.ink, 15); T(L"변경 방법", RC(r.left + S(34), r.top, r.right, r.top + hh), g_fb, C.ink); } else Btn(r.left + S(8), r.top + S(5), hh - S(10), L"작업 목록", I_BACK, H_STCLR, false, !g_busy, L"처음 작업 목록으로 돌아갑니다. 파일 이름은 아직 바뀌지 않았습니다. (Esc)");
    { static const wchar_t* const nm[] = {L"간편 작업", L"여러 작업"}; static const wchar_t* const tip[] = {L"자주 쓰는 작업을 하나 골라 꼭 필요한 것만 정합니다.", L"여러 방법을 차례로 이어 쓰고, 조건과 정규식까지 정합니다."}; int e2 = r.right - S(8); for (int k = 1; k >= 0; --k) { bool on = g_adv == (k == 1); int w = TW(nm[k], on ? g_fb : g_f) + S(18); RECT q = RC(e2 - w, r.top + S(6), e2, r.top + hh - S(6)); if (on) RR(q, 6, C.paper, C.ac); else if (IsHot(H_ADV, k)) RR(q, 6, C.sel, C.line); T(nm[k], q, on ? g_fb : g_f, on ? C.ac : C.ink, DT_CENTER); Add(q, H_ADV, k, tip[k]); e2 -= w + S(2); } }
    int fh = S(46); RECT b = RC(r.left + S(10), r.top + hh + S(4), r.right - S(10), r.bottom - fh); g_stR = b; Add(RC(r.left, r.top + hh, r.right, b.bottom), H_STBG); HRGN rg = CreateRectRgn(b.left, b.top, b.right, b.bottom); SelectClipRgn(g_dc, rg); g_g->SetClip(G::Rect(b.left, b.top, W(b), H(b))); int y = b.top + S(5) - g_stTop, x = b.left, e = b.right;
    auto hit = [&](RECT q, int id, int a, const wchar_t* tip = nullptr) { RECT z; if (IntersectRect(&z, &q, &b)) Add(z, id, a, tip); };
    if (g_st.empty()) {
        if (g_adv) { T(L"[작업 추가]로 여러 작업을 위에서부터 적용합니다.", RC(x + S(2), y, e, y + S(20)), g_f, C.sub); y += S(24); }
        auto card = [&](const wchar_t* nm, const wchar_t* ex, int ico, int id, int a) {
            RECT q = RC(x, y, e, y + S(45)); bool hot = IsHot(id, a);
            RR(q, 7, hot ? C.sel : C.pane, hot ? C.ac : C.line); Icon(ico, x + S(20), y + S(22), hot ? C.ac : C.sub, 15);
            T(nm, RC(x + S(38), y + S(4), e - S(6), y + S(23)), g_fb, C.ink);
            T(ex, RC(x + S(38), y + S(22), e - S(6), y + S(41)), g_fs, C.sub); hit(q, id, a); y += S(50);
        };
        if (g_nQuickCat < 0) {
            T(L"어떻게 이름을 바꿀까요?", RC(x + S(2), y, e, y + S(25)), g_fb, C.ink); y += S(28);
            for (int i = 0; i < (int)(sizeof kQuickCat / sizeof kQuickCat[0]); ++i) { const auto& c = kQuickCat[i]; card(c.name,c.ex,c.ico,H_NCAT,i); }
        } else {
            const auto& c = kQuickCat[g_nQuickCat]; card(L"← 작업 분류", c.name, I_BACK, H_NCAT, -1);
            for (int i : c.quick) card(kQuick[i].name,kQuick[i].ex,kQuick[i].ico,H_QUICK,i);
            for (int op : c.ops) {
                const wchar_t* ex = op == OP_TEMPLATE ? L"예: 여행 {번호:3} → 여행 001" : op == OP_EXT ? L"확장자만 변경 (주의)" : op == OP_REGEX ? L"고급 규칙으로 변경" : L"필요한 설정을 고른 뒤 미리보기";
                card(op == OP_TEMPLATE ? L"새 이름 만들기" : kUIOpName[op],ex,I_PEN,H_NQUICKOP,op);
            }
        }
    } else if (!g_adv) {  // 기본: 고른 작업 하나만. 여러 단계로 된 작업은 하는 일만 보여 줌
        static int h1 = 0; bool one = g_st.size() == 1; wstr nm = !g_job.empty() ? g_job : one ? wstr(kUIOpName[g_st[0].op]) : L"여러 작업 설정"; RECT q = RC(x, y, e, y + std::max(S(60), h1)); RR(q, 7, C.paper, C.ac); T(nm, RC(x + S(12), y + S(4), e - S(10), y + S(28)), g_fb, C.ink); int y1 = y; y += S(36);
        if (one) y += DrawFields(0, x + S(12), y, W(q) - S(24), b); else if (g_job == kQuick[0].name) for (auto z : {L"깨진 이름과 금지 글자를 고침", L"(1), - 복사본 표시를 지움", L"밑줄과 겹친 빈칸을 정리", L"회차를 001-044 모양으로 맞춤 (1-00은 본문에서 읽음)", L"완결 표시는 회차 뒤에 '완'으로", L"모르는 말과 미완·개정판·[작가]는 남김"}) { Icon(I_CHECK, x + S(20), y + S(10), C.ok, 12); T(z, RC(x + S(34), y, e - S(10), y + S(21)), g_f, C.sub); y += S(23); if (z == wstr(L"모르는 말과 미완·개정판·[작가]는 남김")) { y += S(4); static const wchar_t* const ot[] = {L"@이름 지우기", L"[번역] · [수정] 같은 꼬리표 지우기"}; for (int k = 0; k < 2; ++k) { RECT zr, or_ = RC(x + S(12), y, e - S(10), y + S(24)); bool on = g_st[k ? 5 : 1].on; int sz = S(17); RECT bx = RC(or_.left, y + S(3), or_.left + sz, y + S(3) + sz); RR(bx, 3, on ? C.ac : C.paper, on || IsHot(H_NOVOPT, k) ? C.ac : C.edge); if (on) Icon(I_CHECK, (bx.left + bx.right) / 2, (bx.top + bx.bottom) / 2, C.on, 13); T(ot[k], RC(bx.right + S(7), y, or_.right, y + S(23)), g_f, C.ink); if (IntersectRect(&zr, &or_, &b)) Add(zr, H_NOVOPT, k); y += S(26); } } } else for (auto& s : g_st) if (s.on) { Icon(I_CHECK, x + S(20), y + S(10), C.ok, 12); wstr z = StepText(s); size_t c = z.find(L" · 조건 있음"); if (c != wstr::npos) z.resize(c); T(z, RC(x + S(34), y, e - S(10), y + S(21)), g_f, C.sub); y += S(23); }
        bool more = false; for (auto& s : g_st) { Step d = NewStep(s.op); if (one) for (auto& f : Fields(s)) if (f.adv && (f.k == FC || f.k == FK || f.k == FN) && s.n[f.idx] != d.n[f.idx]) more = true; more |= s.condK != 0; } if (more) { wstr z; for (auto& s : g_st) if (s.condK == CK_EXT) z = s.condT; z = z.empty() ? wstr(L"[여러 작업]에서 설정한 조건도 적용됩니다.") : L"대상: " + z; int h = WrapH(z, W(q) - S(24)); T(z, RC(x + S(12), y + S(2), e - S(12), y + S(2) + h), g_f, C.faint, DT_WORDBREAK); y += h + S(8); } y += S(6); if (y - y1 != h1) { h1 = y - y1; InvalidateRect(g_wnd, nullptr, FALSE); } y += S(7);
    } else for (int i = 0; i < (int)g_st.size(); ++i) {
        Step& s = g_st[i]; bool op = g_stOpen == i, over = g_hot.arg == i && (g_hot.id == H_STEP || g_hot.id == H_STUP || g_hot.id == H_STDN || g_hot.id == H_STDEL || g_hot.id == H_STON); int h0 = S(48); static std::vector<int> hs; hs.resize(g_st.size(), 0); int h = op ? std::max(h0, hs[i]) : h0; RECT q = RC(x, y, e, y + h);
        RR(q, 7, op ? C.paper : over ? C.strip : C.pane, op || over ? C.ac : C.line); hit(RC(x, y, e, y + (op ? S(30) : h0)), H_STEP, i, op ? L"누르면 접습니다." : L"누르면 펼쳐서 고칩니다.");
        int z = S(17); RECT k = RC(x + S(10), y + S(7), x + S(10) + z, y + S(7) + z); RR(k, 3, s.on ? C.ac : C.paper, s.on || IsHot(H_STON, i) ? C.ac : C.edge); if (s.on) Icon(I_CHECK, (k.left + k.right) / 2, (k.top + k.bottom) / 2, C.on, 13); hit(RC(x + S(4), y, k.right + S(4), y + S(30)), H_STON, i, L"이 단계를 잠시 끄거나 켭니다.");
        T(std::to_wstring(i + 1) + L". " + kUIOpName[s.op], RC(k.right + S(8), y + S(4), e - S(84), y + S(26)), g_fb, s.on ? C.ink : C.disText); int ix = e - S(16); auto ic = [&](int ico, int id, const wchar_t* tip, bool on) { if (on) { Icon(ico, ix, y + S(15), IsHot(id, i) ? (id == H_STDEL ? C.warn : C.ac) : C.sub, 13); hit(RC(ix - S(11), y, ix + S(11), y + S(30)), id, i, tip); } ix -= S(23); }; ic(I_X, H_STDEL, L"이 단계를 뺍니다.", true); if (op || over) { ic(I_DOWN, H_STDN, L"아래로", i + 1 < (int)g_st.size()); ic(I_UP, H_STUP, L"위로", i > 0); }
        if (op) { int u = DrawFields(i, x + S(12), y + S(34), W(q) - S(24), b); int nh = S(34) + u + S(6); if (nh != hs[i]) { hs[i] = nh; InvalidateRect(g_wnd, nullptr, FALSE); } h = nh; } else { wstr why; bool ok = StepOk(s, why); T(ok ? StepText(s) : why, RC(k.right + S(8), y + S(24), e - S(10), y + S(44)), g_fs, ok ? C.sub : C.warn); } y += h + S(7);
    }
    SelectClipRgn(g_dc, nullptr); g_g->ResetClip(); DeleteObject(rg); g_stMax = std::max(0, y + g_stTop - (int)b.bottom); if (g_stTop > g_stMax) { g_stTop = g_stMax; InvalidateRect(g_wnd, nullptr, FALSE); } if (g_stMax) { int tot = g_stMax + H(b), th = std::max(S(24), H(b) * H(b) / tot), ty = b.top + (H(b) - th) * g_stTop / g_stMax; Fill(RC(b.right + S(4), ty, b.right + S(8), ty + th), C.line); }
    int by = r.bottom - fh + S(7), bh = S(30), bx = r.left + S(10); auto bt = [&](const wchar_t* t, int ic, int id, const wchar_t* tip) { int w = TW(t, g_f) + (ic ? S(46) : S(24)); if (bx + w > r.right - S(8)) return; bx += Btn(bx, by, bh, t, ic, id, false, true, tip) + S(6); };
    if (g_adv) { bt(L"작업 추가", I_PLUS, H_STADD, L"글자·번호·날짜·정규식 등 모든 방법이 갈래별로 있습니다."); bt(L"저장한 작업", I_LIST, H_SAVED, L"자주 쓰는 조합에 이름을 붙여 저장하고 다시 불러옵니다."); }
    else { if (!g_st.empty()) bt(L"작업 추가", I_PLUS, H_STADD, L"지금 작업에 이어서 다른 방법을 함께 적용합니다. 몇 개든 더할 수 있습니다."); else bt(L"저장한 작업", I_LIST, H_SAVED, L"저장한 작업 설정이나 지난 작업을 불러옵니다."); }
}
static void Diff(const wstr& a, const wstr& b, RECT r, HFONT f, COLORREF c, COLORREF hi) {  // 바뀐 부분만 다른 색으로
    size_t p = 0, q = 0, n = std::min(a.size(), b.size()); while (p < n && a[p] == b[p]) ++p; while (q < n - p && a[a.size() - 1 - q] == b[b.size() - 1 - q]) ++q; if (p && p < b.size() && b[p] >= 0xDC00 && b[p] < 0xE000) --p; wstr s[3] = {b.substr(0, p), b.substr(p, b.size() - p - q), b.substr(b.size() - q)}; if (s[1].empty()) { T(MidCut(b, W(r), f), r, f, c); return; }
    { int over = TW(b, f) - W(r) + S(6), w0 = TW(s[0], f); if (over > 0) { if (w0 - over > S(30)) s[0] = MidCut(s[0], w0 - over, f); else if (w0 > S(60)) s[0] = MidCut(s[0], S(50), f); } }  // 좁으면 바뀐 곳이 보이도록 앞의 같은 부분을 줄임
    int x = r.left; for (int k = 0; k < 3 && x < r.right; ++k) { if (s[k].empty()) continue; wstr z = Clean(s[k]); SelectObject(g_dc, f); SIZE m; GetTextExtentPoint32W(g_dc, z.c_str(), (int)z.size(), &m); bool cut = x + m.cx > r.right; if (k == 1 && !cut) RR(RC(x - 1, r.top + S(4), x + m.cx + 1, r.bottom - S(4)), 3, C.src, C.src); T(s[k], RC(x, r.top, cut ? r.right : x + m.cx + S(2), r.bottom), f, k == 1 ? hi : c); x += m.cx; }
}
static void DrawOld(const NameFile& f, RECT r) {  // 지금 이름. 바뀐 뒤 없어지는 글자는 가운데 줄을 그어 보여 줌
    wstr z = MidCut(f.name, W(r), g_f); if (f.st != NS_CHANGE && f.st != NS_NUMBER) { T(z, r, g_f, f.st == NS_OFF ? C.disText : C.ink); return; } auto v = LostText(f.name, f.out); if (v.empty()) { T(z, r, g_f, C.ink); return; }
    std::vector<char> m(f.name.size(), 0), q(z.size(), 0); for (auto& x : v) for (size_t i = x.first; i < x.second && i < m.size(); ++i) m[i] = 1; size_t p = 0; while (p < z.size() && p < f.name.size() && z[p] == f.name[p]) { q[p] = m[p]; ++p; } for (size_t k = 1; z.size() >= p + k && k <= f.name.size() && p < z.size(); ++k) { size_t i = z.size() - k; if (i < p || z[i] != f.name[f.name.size() - k]) break; q[i] = m[f.name.size() - k]; }
    int x = r.left; for (size_t i = 0; i < z.size() && x < r.right;) { size_t e = i; while (e < z.size() && q[e] == q[i]) ++e; wstr w = Clean(z.substr(i, e - i)); SelectObject(g_dc, g_f); SIZE sz; GetTextExtentPoint32W(g_dc, w.c_str(), (int)w.size(), &sz); int to = std::min((int)r.right, x + (int)sz.cx); if (q[i]) RR(RC(x - 1, r.top + S(4), to + 1, r.bottom - S(4)), 3, C.head[3], C.head[3]); T(w, RC(x, r.top, std::min((int)r.right, x + (int)sz.cx + S(2)), r.bottom), g_f, q[i] ? C.warn : C.ink); if (q[i]) Fill(RC(x, (r.top + r.bottom) / 2, to, (r.top + r.bottom) / 2 + 1), C.warn); x += sz.cx; i = e; }
}
static void DrawNames(RECT r) {
    bool res = !g_nf.empty() && (!g_busy || g_busy == 6); int hh = res ? S(38) : 0; RR(r, 8, C.paper, C.line); RECT b = RC(r.left + 1, r.top + hh, r.right - 1, r.bottom - S(4)); g_listR = b; bool findOn = false;
    if (res && g_busy != 6) {
        RR(RC(r.left, r.top, r.right, r.top + hh), 8, C.src, C.line, true); int x = r.left + S(8), cy = r.top; wstr nm[3] = {(g_nfold ? L"전체 폴더 " : L"전체 ") + NumText(g_nf.size()), L"변경 예정 " + NumText(g_nChg), L"확인 필요 " + NumText(g_nChk)};
        for (int k = 0; k < 3; ++k) { if (k && g_st.empty() && !g_nChg && !g_nChk && g_ntab != k) continue; if (k == 2 && !g_nChk && g_ntab != 2) continue; int w = TW(nm[k], g_ntab == k ? g_fb : g_f) + S(16); RECT q = RC(x, cy + S(6), x + w, cy + hh - S(6)); if (g_ntab == k) RR(q, 6, C.paper, C.ac); else if (IsHot(H_NTAB, k)) RR(q, 6, C.sel, C.line); T(nm[k], q, g_ntab == k ? g_fb : g_f, g_ntab == k ? C.ac : k == 2 ? C.warn : C.ink, DT_CENTER); Add(q, H_NTAB, k, k == 2 ? L"이름이 겹치거나 바꿀 수 없는 것입니다." : nullptr); x += w + S(2); }
        int e = r.right - S(8), cb = S(160); Combo(RC(e - cb, cy + S(6), e, cy + hh - S(6)), kNSort[g_nsort], H_NVIEW, L"늘어놓는 차례입니다. 번호는 이 차례로 붙습니다."); e -= cb + S(6); RECT fr = RC(std::max(x + S(6), e - S(200)), cy + S(6), e, cy + hh - S(6));
        if (W(fr) > S(60)) { findOn = true; RR(fr, 6, C.paper, C.edge); Icon(I_SEARCH, fr.left + S(13), (fr.top + fr.bottom) / 2, C.sub, 13); int eh = S(18); FindX(fr, g_nfilter); RECT nr = RC(fr.left + S(24), (fr.top + fr.bottom - eh) / 2, fr.right - S(g_nfilter.empty() ? 6 : 24), (fr.top + fr.bottom - eh) / 2 + eh); RECT now; GetWindowRect(g_find, &now); MapWindowPoints(nullptr, g_wnd, (POINT*)&now, 2); if (!EqualRect(&nr, &now)) { SetWindowPos(g_find, nullptr, nr.left, nr.top, W(nr), H(nr), SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS); InvalidateRect(g_find, nullptr, TRUE); } }
    }
    if ((IsWindowVisible(g_find) != 0) != findOn) ShowWindow(g_find, findOn ? SW_SHOWNA : SW_HIDE);
    if (res && !g_busy) {
        int yy = b.top, xx = b.left + S(8), bh = S(28), n = 0; for (int i : g_nv) n += g_nf[i].on;
        xx += Btn(xx, yy, bh, L"현재 결과 모두 선택", 0, H_NSELECT, false, !g_nv.empty(), L"현재 조건의 모든 파일을 선택합니다. 스크롤 아래도 포함하며 현재 결과 밖 선택은 유지합니다.") + S(4);
        xx += Btn(xx, yy, bh, L"현재 결과 선택 해제", 0, H_NCLEAR, false, n > 0, L"현재 조건의 체크만 해제합니다.") + S(4);
        bool back = g_ntab >= 3 || g_nv.empty() || !g_nOn; wstr z = back ? L"전체 보기" : L"선택 파일 보기";
        if (xx + TW(z,g_f) + S(24) < b.right) Btn(xx, yy, bh, z, 0, H_NSHOW, false, true);
        wstr info = L"선택 " + NumText(g_nOn) + L"개 · 변경 예정 " + NumText(g_nChg) + L"개"; if (g_ntab == 3) info += L" · 선택 파일만"; if (g_ntab == 4) info += L" · 미선택 파일만"; if (g_nOn > n) info += L" · 현재 결과 밖 선택 " + NumText(g_nOn - n) + L"개";
        T(info, RC(b.left + S(9), yy + S(32), b.right - S(8), yy + S(54)), g_fs, g_nOn > n ? C.warn : C.sub); b.top += S(56);
    }
    int my = (b.top + b.bottom) / 2, mx = (b.left + b.right) / 2; g_inR = RC(0, 0, 0, 0);
    if (g_busy) { DrawBusy(b); return; }
    if (g_nf.empty()) {
        bool no = g_nonly.empty() && g_o.roots.empty(); Icon(no ? I_PEN : I_FOLDER, mx, my - S(104), C.ac, 44); T(no ? L"이름을 바꿀 폴더나 파일을 여기에 끌어다 놓으세요" : L"이름을 바꿀 파일이 없습니다", RC(b.left, my - S(70), b.right, my - S(38)), g_ft, C.ink, DT_CENTER); wstr n = L"폴더 고르기", m = L"파일 고르기"; int w1 = TW(n, g_f) + S(56), w2 = TW(m, g_f) + S(46), x = mx - (w1 + w2 + S(8)) / 2; Btn(x, my - S(26), S(38), n, I_FOLDER, H_ADD, true, true, nullptr, 1, w1); Btn(x + w1 + S(8), my - S(26), S(38), m, I_LIST, H_NFILES, false, true, nullptr, 1, w2);
        T(no ? L"① 폴더나 파일 넣기   →   ② 바꿀 방법 고르기   →   ③ 바뀔 이름 확인하고 바꾸기" : L"파일 종류를 모두 껐거나, 보호·제외한 폴더뿐이거나, 빈 폴더입니다.", RC(b.left, my + S(30), b.right, my + S(54)), g_f, C.sub, DT_CENTER); T(L"확인하기 전에는 아무 이름도 바뀌지 않으며, 바꾼 이름은 되돌릴 수 있습니다.", RC(b.left, my + S(54), b.right, my + S(78)), g_f, C.faint, DT_CENTER); return;
    }
    int ch = S(26), sb = S(12), cw = W(b) - sb; Fill(RC(b.left, b.top, b.right, b.top + ch), C.strip); int cName = b.left + S(40), wSt = S(108), flex = cw - S(40) - wSt, two = flex * 78 / 100, cNew = cName + two * g_colB / 1000, cSt = cName + two, cDir = cSt + wSt, right = b.right - sb - S(4); g_colL = cName; g_colW = two; g_colX = cNew; int picked = 0; for (int i : g_nv) picked += g_nf[i].on; bool all = picked > 0;
    { int z = S(17); RECT q = RC(b.left + S(12), b.top + (ch - z) / 2, b.left + S(12) + z, b.top + (ch - z) / 2 + z); bool full = !g_nv.empty() && picked == (int)g_nv.size(); RR(q, 3, all ? (full ? C.ac : C.sub) : C.paper, all ? (full ? C.ac : C.sub) : C.edge); if (all) Icon(I_CHECK, (q.left + q.right) / 2, (q.top + q.bottom) / 2, C.on, 13); Add(RC(b.left, b.top, cName - S(4), b.top + ch), H_NALL, 0, L"현재 조건의 파일 모두를 선택하거나 해제합니다."); }
    auto head = [&](const wchar_t* s, int l, int r, int id) { bool cur = g_nsort == id, hot = id >= 0 && IsHot(H_NHEAD, id); HFONT f = cur ? g_fb : g_f; int w = TW(s, f); T(s, RC(l, b.top, r, b.top + ch), f, cur || hot ? C.ac : C.sub); if (cur && l + w + S(14) < r) Icon(g_nflip ? I_DOWN : I_UP, l + w + S(8), b.top + ch / 2, C.ac, 11); if (id >= 0) Add(RC(l, b.top, r, b.top + ch), H_NHEAD, id, L"누르면 이 차례로 늘어놓고, 한 번 더 누르면 거꾸로 놓습니다."); }; head(L"현재 이름", cName, cNew - S(8), 1); head(L"변경 후 이름", cNew, cSt - S(8), -9); head(L"상태", cSt, cDir - S(6), -9); head(L"폴더", cDir, right, 0); ColGrip(cNew, b.top, ch);
    RECT q = RC(b.left, b.top + ch, b.right, b.bottom); g_listR = q; int rh = S(27); g_page = std::max(1, H(q) / rh); int& top = TopR(); top = std::max(0, std::min(top, (int)g_nv.size() - g_page));
    if (g_nv.empty()) { T(g_ntab == 1 ? (g_st.empty() ? L"오른쪽에서 바꿀 방법을 고르세요" : L"변경 예정 파일이 없습니다") : g_ntab == 2 ? L"확인할 것이 없습니다" : L"조건에 맞는 파일이 없습니다", RC(q.left, q.top + S(12), q.right, q.top + S(42)), g_ft, C.sub, DT_CENTER); wstr z = L"전체 보기"; int bw = TW(z,g_f)+S(46); Btn((q.left+q.right-bw)/2,q.top+S(48),S(32),z,I_LIST,H_NSHOW,true,true); g_sbTrack = g_sbThumb = RC(0, 0, 0, 0); return; }
    HRGN rg = CreateRectRgn(q.left, q.top, q.right, q.bottom); SelectClipRgn(g_dc, rg); g_g->SetClip(G::Rect(q.left, q.top, W(q), H(q)));
    for (int i = 0; i <= g_page && i + top < (int)g_nv.size(); ++i) {
        int n = i + top; NameFile& f = g_nf[g_nv[n]]; RECT a = RC(q.left, q.top + i * rh, q.right - sb, q.top + (i + 1) * rh); if (a.top >= q.bottom) break; bool cur = n == g_ncur, hot = IsHot(H_NROW, n) || IsHot(H_NCHECK, n); if (cur) Fill(a, C.sel); else if (hot) Fill(a, C.strip); else if (n & 1) Fill(a, C.pane); Add(a, H_NROW, n, f.msg.empty() ? nullptr : f.msg.c_str());
        Check(a.left + S(12), a.top, rh, L"", f.on, H_NCHECK, n); int nx = cName; if (f.isDir) { Icon(I_FOLDER, cName + S(7), (a.top + a.bottom) / 2, C.sub, 13); nx += S(18); } DrawOld(f, RC(nx, a.top, cNew - S(8), a.bottom));
        RECT nr = RC(cNew, a.top, cSt - S(8), a.bottom); if (g_inAt == g_nv[n]) g_inR = nr; if (f.st == NS_CHANGE || f.st == NS_NUMBER) Diff(f.name, f.out, nr, g_f, C.ink, f.st == NS_NUMBER ? C.warn : C.ac); else if (f.st == NS_BAD) T(f.out == f.name ? wstr(L"―") : MidCut(f.out, W(nr), g_f), nr, g_f, C.disText); else T(L"―", nr, g_f, C.disText);
        wstr s = f.st == NS_CHANGE ? (f.hand ? L"직접 입력" : L"변경 예정") : f.st == NS_NUMBER ? L"번호 추가 예정" : f.st == NS_BAD ? L"변경 불가" : f.st == NS_OFF ? L"미선택" : L"변경 없음"; if (f.st == NS_CHANGE || f.st == NS_NUMBER || f.st == NS_BAD) { int pw = TW(s, g_fs) + S(14); COLORREF pc = f.st == NS_CHANGE ? C.dst : C.head[3]; RR(RC(cSt, a.top + S(4), cSt + pw, a.bottom - S(4)), 8, pc, pc); T(s, RC(cSt, a.top, cSt + pw, a.bottom), g_fs, C.ink, DT_CENTER); } else T(s, RC(cSt + S(6), a.top, cDir - S(6), a.bottom), g_fs, C.faint);
        T(f.st == NS_BAD ? f.msg : f.dir, RC(cDir, a.top, right, a.bottom), g_f, f.st == NS_BAD ? C.warn : C.sub, f.st == NS_BAD ? DT_LEFT : DT_PATH_ELLIPSIS); if (g_nmoved && n == g_ncur) Fill(RC(a.left, a.top, a.right, a.top + S(2)), C.ac); if (hot && g_ndrag < 0) RowTip(a, cName, {{f.name, cNew - S(8) - nx}, {f.out != f.name ? L"→ " + f.out : wstr(), W(nr) + TW(L"→ ", g_f)}, {f.msg, right - cDir}, {f.dir, right - cDir}}, g_f);
    }
    SelectClipRgn(g_dc, nullptr); g_g->ResetClip(); DeleteObject(rg);
    if ((int)g_nv.size() > g_page) { g_sbTrack = RC(q.right - sb + S(2), q.top + S(2), q.right - S(2), q.bottom - S(2)); int th = std::max(S(28), (int)((double)H(g_sbTrack) * g_page / g_nv.size())), ty = g_sbTrack.top + (int)((double)(H(g_sbTrack) - th) * top / ((int)g_nv.size() - g_page)); g_sbThumb = RC(g_sbTrack.left, ty, g_sbTrack.right, ty + th); RR(g_sbThumb, 4, g_drag || g_hot.id == H_SB ? C.edge : C.line, g_drag ? C.edge : C.line); Add(RC(q.right - sb, q.top, q.right, q.bottom), H_SB); } else g_sbTrack = g_sbThumb = RC(0, 0, 0, 0);
}
static void DrawNameCards(int x0, int y, int w, int h) {  // 이름 화면의 옵션: 한 번 정하면 되는 것들
    int gap = S(9), cw = (w - gap * 2) / 3, hh = S(30), rh = S(31), x = x0; bool on = !g_busy; static const wchar_t* const nm[] = {L"변경 대상", L"중복 이름 처리", L"변경 후 설정"}; static const int ic[] = {I_FOLDER, I_TWO, I_CHECK};
    for (int k = 0; k < 3; ++k) {
        int e = k == 2 ? x0 + w : x + cw, l = x + S(12), t = y + hh + S(8); RR(RC(x, y, e, y + h), 8, C.paper, C.line); RR(RC(x, y, e, y + hh), 8, C.head[k + 1], C.line, true); Icon(ic[k], x + S(18), y + hh / 2, C.ink, 15); T(nm[k], RC(x + S(33), y, e, y + hh), g_fb, C.ink); int r = e - S(12), lb = S(72); auto lab = [&](const wchar_t* s) { T(s, RC(l, t, l + lb, t + S(25)), g_f, C.sub); };
        if (k == 0) { lab(L"대상"); Combo(RC(l + lb, t, r, t + S(25)), g_nfold ? L"폴더 이름" : L"파일 이름", H_NWHAT, L"파일 이름을 바꿀지, 폴더 이름을 바꿀지 정합니다."); Check(l, t + rh, S(24), L"하위 폴더 포함", g_o.sub, H_NSUB, 0, L"폴더 안의 폴더까지 모두 목록에 넣습니다.", on && g_nonly.empty(), r - l); }
        else if (k == 1) { lab(L"처리 방법"); static const wchar_t* const c[] = {L"(2)를 붙임", L"_2를 붙임", L"변경하지 않음"}; Combo(RC(l + lb, t, r, t + S(25)), c[g_nclash], H_NCLASH, L"어느 쪽이든 이미 있는 파일을 덮어쓰지 않습니다."); T(L"덮어쓰는 일은 없습니다.", RC(l, t + rh, r, t + rh + S(24)), g_f, C.sub); }
        else { Check(l, t, S(24), L"작업 설정 유지", g_nkeep, H_NKEEP, 0, L"끄면 바꾼 뒤 방법을 비웁니다. 비운 방법은 [저장한 작업]의 '지난 작업'에 있습니다.", on, r - l); T(L"폴더를 바꿔 가며 같은 작업을 되풀이할 때 켜세요.", RC(l, t + rh, r, t + rh + S(24)), g_f, C.sub); }
        x += cw + gap;
    }
}
static void PlaceIn() {  // 목록에서 이름을 직접 고치는 칸
    if (!g_inEd) return; bool on = g_mode == 1 && g_inAt >= 0 && W(g_inR) > 0 && !g_busy; if (on) { RECT r = RC(g_inR.left, g_inR.top + S(3), g_inR.right, g_inR.bottom - S(3)), n; GetWindowRect(g_inEd, &n); MapWindowPoints(nullptr, g_wnd, (POINT*)&n, 2); if (!EqualRect(&r, &n)) SetWindowPos(g_inEd, HWND_TOP, r.left, r.top, W(r), H(r), SWP_NOACTIVATE); } if ((IsWindowVisible(g_inEd) != 0) != on) ShowWindow(g_inEd, on ? SW_SHOWNA : SW_HIDE);
}

static bool TwoCmp() { return !g_mode && g_cmp.size() == 2; }
static void Paint(HDC dst) {
    RECT c; GetClientRect(g_wnd, &c); if (W(c) < 10 || H(c) < 10) return; HDC m = CreateCompatibleDC(dst); HBITMAP bm = CreateCompatibleBitmap(dst, W(c), H(c)); HGDIOBJ o = SelectObject(m, bm);
    g_dc = m; { G::Graphics g(m); g_g = &g; g.SetSmoothingMode(G::SmoothingModeAntiAlias); g.SetPixelOffsetMode(G::PixelOffsetModeNone); g_hits.clear(); g_tip.v.clear(); Fill(c, C.bg);
        int p = S(10), y = S(9), h = S(34); HICON ic = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON, S(28), S(28), LR_SHARED); DrawIconEx(m, p + S(2), y + S(3), ic, S(28), S(28), 0, nullptr, DI_NORMAL); T(kApp, RC(p + S(38), y, p + S(240), y + h), g_ft, C.ink);
        bool on = !g_busy; int x = p + S(38) + TW(kApp, g_ft) + S(22);
        for (auto& q : g_ed) q.used = false; x -= S(6); x += ModeBtns(x, y, h);
        int e = c.right - p; e -= h; Btn(e, y, h, L"", I_MORE, H_MORE, false, true, g_mode ? L"이름 목록 저장 · 화면 색 · 사용법" : L"보관 폴더 열기 · 결과 목록 저장 · 화면 색 · 사용법"); e -= S(6);
        auto rb = [&](const wchar_t* s, int i, int id, bool v, const wchar_t* tip) { int w = TW(s, g_f) + S(46); e -= w; Btn(e, y, h, s, i, id, false, v, tip); e -= S(6); };
        rb(g_optsOpen ? L"설정 접기" : L"설정 보기", g_optsOpen ? I_UP : I_GEAR, H_OPTS, true, g_mode ? L"파일·폴더, 하위 폴더, 이름이 겹칠 때를 정합니다. 그대로 두어도 됩니다." : L"비슷한 정도, 남길 파일, 파일 크기, 보관 폴더 위치를 정합니다. 그대로 두어도 됩니다."); rb(L"되돌리기", I_UNDO, H_UNDO, on, L"옮긴 파일을 원래 자리로, 바꾼 이름을 원래 이름으로 되돌립니다."); if (!g_mode && W(c) >= S(1020)) rb(L"보관 파일 관리", I_BOX, H_DUP_TRASH, on, L"보관한 파일을 열거나 휴지통으로 보냅니다.");
        y += h + S(9); int mh = S(40); DrawMainBar(p, y, W(c) - p * 2, mh); y += mh + S(9); if (g_optsOpen) { int ch = g_mode ? S(101) : S(132); (g_mode ? DrawNameCards : DrawCards)(p, y, W(c) - p * 2, ch); y += ch + S(9); } int fh = S(48); RECT body = RC(p, y, c.right - p, c.bottom - fh); bool two = TwoCmp(); int pv = std::max(S(270), std::min(MulDiv(W(body), two ? g_pvW2 : g_pvW, 1000), W(body) - S(two ? 330 : 420)));  // 두 파일만 볼 때는 비교 칸을 크게. 너비는 따로 기억함
        bool res = !g_busy && HasGroups();  // 결과가 있을 때만 비교 칸과 옮기기 단추를 보임
        int fy = c.bottom - fh + S(8), bh = S(32); e = c.right - p;
        if (g_mode) {
            int sw = std::max(S(330), std::min(pv, S(520))); g_pvR = RC(0, 0, 0, 0); DrawNames(RC(body.left, body.top, body.right - sw - S(9), body.bottom)); DrawSteps(RC(body.right - sw, body.top, body.right, body.bottom)); Add(RC(body.right - sw - S(9), body.top, body.right - sw, body.bottom), H_SPLIT);
            if (!g_nf.empty() && !g_busy) { wstr mv = g_nChg ? NumText(g_nChg) + L"개 이름 바꾸기" : L"이름 바꾸기"; int bw = TW(mv, g_f) + S(46); e -= bw; Btn(e, fy, bh, mv, I_PEN, H_NGO, true, g_nChg > 0, L"변경할 이름을 확인한 뒤 바꿉니다. 되돌리기를 지원합니다."); e -= S(8); bw = TW(L"이동·복사", g_f) + S(46); e -= bw; Btn(e, fy, bh, L"이동·복사", I_SEND, H_SEND, false, !g_nfold && g_nOn > 0, L"고른 파일을 원하는 폴더로 이동하거나 복사합니다."); e -= S(8); bw = TW(L"일괄 선택", g_f) + S(46); e -= bw; Btn(e, fy, bh, L"일괄 선택", I_CHECK, H_NPICK, false, true, L"한꺼번에 고르거나 풉니다."); e -= S(12); wstr s = L"선택 " + NumText(g_nOn) + L"개"; bw = TW(s, g_fb); T(s, RC(e - bw, fy, e, fy + bh), g_fb, C.ok); e -= bw + S(12); }
        } else if (!res) { g_pvR = RC(0, 0, 0, 0); DrawList(body); } else { DrawList(RC(body.left, body.top, body.right - pv - S(9), body.bottom)); DrawPreview(RC(body.right - pv, body.top, body.right, body.bottom)); Add(RC(body.right - pv - S(9), body.top, body.right - pv, body.bottom), H_SPLIT); }
        if (!g_mode) { wstr mv = g_scanSettingsPending ? L"새 기준으로 다시 검사" : L"보관 폴더로 이동"; int bw = TW(mv, g_f) + S(46); if (res) { e -= bw; Btn(e, fy, bh, mv, g_scanSettingsPending ? I_PLAY : I_BOX, g_scanSettingsPending ? H_SCAN : H_MOVE, true, on && (g_scanSettingsPending || g_selCount > 0), g_scanSettingsPending ? L"새 검사 기준을 적용하여 다시 검사합니다. 파일을 옮기지는 않습니다." : L"선택한 파일을 삭제하지 않고 보관 폴더로 이동합니다. 보관 상태에서 되돌리기를 지원합니다."); e -= S(8); int sw = TW(L"이동·복사", g_f) + S(46); e -= sw; Btn(e, fy, bh, L"이동·복사", I_SEND, H_SEND, false, on, L"고른 파일을 원하는 폴더로 이동하거나 복사합니다."); e -= S(8); }
        int pw = TW(L"일괄 선택", g_f) + S(46); e -= pw; if (res) Btn(e, fy, bh, L"일괄 선택", I_CHECK, H_PICK, false, true, L"전체 또는 현재 결과를 조건별로 선택·해제합니다."); else if (on && g_scanned) Btn(e, fy, bh, L"보관 파일 관리", I_BOX, H_DUP_TRASH, false, true, L"보관한 파일을 확인하거나 휴지통으로 보냅니다.", 0, pw); e -= S(12); if (g_selCount && on) { wstr s = L"선택 " + NumText(g_selCount) + L"개 · " + SizeText(g_selBytes); int w = TW(s, g_fb); T(s, RC(e - w, fy, e, fy + bh), g_fb, C.ok); e -= w + S(12); } }
        HideEds(); PlaceIn();
        T(g_hint.empty() ? g_status : g_hint, RC(p + S(4), fy, e, fy + bh), g_f, C.sub);
        if (g_tip.on && !g_tip.v.empty() && g_inAt < 0) {
            int mw = std::min(S(640), W(c) - S(60)), w = 0, tall = S(12); for (size_t i = 0; i < g_tip.v.size(); ++i) w = std::max(w, TW(g_tip.v[i], i ? g_f : g_fb)); w = std::min(w + S(2), mw); std::vector<int> hs; for (size_t i = 0; i < g_tip.v.size(); ++i) { wstr z = Clean(g_tip.v[i], false); RECT t = RC(0, 0, w, 10); SelectObject(m, i ? g_f : g_fb); DrawTextW(m, z.c_str(), (int)z.size(), &t, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT | DT_EDITCONTROL); hs.push_back(H(t) + S(3)); tall += hs.back(); }
            int tx = std::min<int>(g_tip.r.left, c.right - S(30) - w), ty = g_tip.r.bottom + S(3); if (ty + tall > c.bottom - S(6)) ty = std::max<int>(S(4), g_tip.r.top - S(3) - tall); if (g_tip.r.bottom < g_listR.top && g_tip.r.top - S(3) - tall >= S(3)) ty = g_tip.r.top - S(3) - tall;  // 이름표의 말풍선은 위로: 아래에는 찾기 칸(윈도우 입력 칸)이 있어 글자를 가림
            { RECT fr, z, me = RC(tx - S(10), ty, tx + w + S(12), ty + tall); GetWindowRect(g_find, &fr); MapWindowPoints(nullptr, g_wnd, (POINT*)&fr, 2); if (IsWindowVisible(g_find) && IntersectRect(&z, &fr, &me)) tx = std::max<int>(S(14), fr.left - S(42) - w); }
            RR(RC(tx - S(10), ty, tx + w + S(12), ty + tall), 7, C.paper, C.ac); ty += S(6); for (size_t i = 0; i < g_tip.v.size(); ++i) { Lines(g_tip.v[i], tx, ty, w, i ? g_f : g_fb, i ? C.sub : C.ink); ty += hs[i]; }
        }
        g.Flush(G::FlushIntentionSync); g_g = nullptr; }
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
    auto N = [](u64 v) { return std::to_wstring(v); }; IniSet(L"theme", N(g_theme)); IniSet(L"near", N(g_o.nearLevel)); IniSet(L"keep", N(g_o.keepRule)); IniSet(L"byname", N(g_o.byName)); IniSet(L"sub", N(g_o.sub)); IniSet(L"skipprogram", N(g_o.skipProgram)); IniSet(L"minsize", N(g_o.minSize)); IniSet(L"skipname", L"/" + g_o.skipName + L"/"); IniSet(L"dropname", L"/" + g_o.dropName + L"/"); IniSet(L"recovermode", N(g_recMode)); IniSet(L"quarantine", g_o.quarantine); { wstr u; for (auto& s : g_recUsed) u += (u.empty() ? L"" : L"|") + s; IniSet(L"recoverused", u); } IniSet(L"previewratio", N(g_pvW)); IniSet(L"previewratio2", N(g_pvW2)); IniSet(L"namecol", N(g_colA)); IniSet(L"namecol2", N(g_colB)); IniSet(L"options", N(g_optsOpen)); IniSet(L"nameadv", N(g_adv && !g_advTmp)); IniSet(L"nameclash", N(g_nclash)); IniSet(L"namekeep", N(g_nkeep)); { wstr u; for (auto& s : g_dest) u += (u.empty() ? L"" : L"|") + s; IniSet(L"sendto", u); }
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
struct UndoSet { wstr label; std::vector<wstr> dirs; int count = 0; u64 bytes = 0; int kind = -1; };  // kind: -1 보관 폴더로 옮김, 그 밖은 OPS_*
static wstr PastDir() { return g_exeDir + L"\\YamoonFileCleaner_지난결과"; }
static wstr PastFile(const std::vector<Root>& v) {  // 같은 폴더들(같은 파일들)은 늘 같은 이름이라 새 결과로 바뀜
    std::vector<wstr> k; for (auto& r : v) k.push_back(LowerW(r.path) + L"|" + std::to_wstring(r.kind)); std::sort(k.begin(), k.end()); u64 h = 1469598103934665603ull; for (auto& t : k) for (wchar_t c : t + L"\n") h = (h ^ c) * 1099511628211ull; wchar_t b[24]; swprintf(b, 24, L"%016llx", (unsigned long long)h); return PastDir() + L"\\" + b + L".last";
}
static void AddPast(const wstr& f) { Past p; p.file = f; p.li = PeekResult(f); WIN32_FILE_ATTRIBUTE_DATA a; if (GetFileAttributesExW(LongPath(f).c_str(), GetFileExInfoStandard, &a)) p.bytes = (u64)a.nFileSizeHigh << 32 | a.nFileSizeLow; if (p.li.ok) g_past.push_back(p); }
static void DropPast(const wstr& f) { DeleteFileW(LongPath(f).c_str()); g_past.erase(std::remove_if(g_past.begin(), g_past.end(), [&](const Past& p) { return p.file == f; }), g_past.end()); if (g_pastNow == f) g_pastNow.clear(); }
static void TrimPast() {  // 최근 20개, 모두 300MB까지만 남김
    std::stable_sort(g_past.begin(), g_past.end(), [](const Past& a, const Past& b) { return a.li.when > b.li.when; }); u64 z = 0; for (size_t i = 0; i < g_past.size();) { z += g_past[i].bytes; if (i && (i >= 20 || z > (300ull << 20)) && g_past[i].file != g_pastNow) { z -= g_past[i].bytes; DeleteFileW(LongPath(g_past[i].file).c_str()); g_past.erase(g_past.begin() + i); } else ++i; }
}
static void ReadPast() {
    g_past.clear(); wstr o = g_exeDir + L"\\YamoonFileCleaner.last"; LastInfo li = PeekResult(o); if (li.ok) { CreateDirectoryW(LongPath(PastDir()).c_str(), nullptr); MoveFileExW(LongPath(o).c_str(), LongPath(PastFile(li.roots)).c_str(), MOVEFILE_REPLACE_EXISTING); }  // v1.0은 하나만 저장했음
    WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(LongPath(PastDir() + L"\\*.last").c_str(), &d); if (h == INVALID_HANDLE_VALUE) return; do AddPast(PastDir() + L"\\" + d.cFileName); while (FindNextFileW(h, &d)); FindClose(h); TrimPast();
}
static wstr PastText(const Past& p, size_t cut = 26) {  // 메뉴 한 줄. 이름 끝의 회차와 번호로 구분하는 일이 많아 긴 이름은 가운데를 줄임
    auto nm = [&](const wstr& f) { wstr n = FolderName(f); return n.size() > cut + 2 ? n.substr(0, cut - 11) + L"…" + n.substr(n.size() - 11) : n; }; wstr s = TimeText(p.li.when) + L"   "; auto& r = p.li.roots; if (r.empty()) return s;
    if (p.cmp()) return s + nm(r[0].path) + (r.size() == 2 ? L"  ↔  " + nm(r[1].path) : L" 등 파일 " + NumText(r.size()) + L"개"); s += nm(r[0].path); if (r.size() > 1) s += L", " + nm(r[1].path); if (r.size() > 2) s += L" 외 " + NumText(r.size() - 2) + L"곳"; return s + L"  ·  " + NumText(p.li.groups) + L"묶음";
}
static wstr OpsDir() { return g_exeDir + L"\\되돌리기 기록"; }
static std::vector<UndoSet> UndoSets(bool ops = false) {  // 한 번에 옮긴 것은 보관 폴더가 여러 곳이어도 하나로 묶음
    std::map<wstr, UndoSet> m; for (auto& d : RecoverDirs()) for (auto& s : ListSessions(d)) { UndoSet& u = m[s.dir.substr(s.dir.find_last_of(L'\\') + 1)]; u.label = s.label; u.dirs.push_back(s.dir); u.count += s.count; u.bytes += s.bytes; }
    if (ops) for (auto& s : ListOps(OpsDir())) { UndoSet& u = m[s.dir.substr(s.dir.find_last_of(L'\\') + 1)]; u.label = s.label; u.dirs = {s.dir}; u.count = s.count; u.bytes = s.bytes; u.kind = s.kind; }
    std::vector<UndoSet> v; for (auto i = m.rbegin(); i != m.rend(); ++i) v.push_back(i->second); return v;
}
static void CountLeft() {  // 남은 파일을 뒤에서 세어 알려 줌 (시작이 느려지지 않게)
    std::thread([] { int n = 0; u64 b = 0; for (auto& s : UndoSets()) { n += s.count; b += s.bytes; } if (n) { u64* q = new u64[2]{(u64)n, b}; if (!PostMessageW(g_wnd, WM_APP + 3, 0, (LPARAM)q)) delete[] q; } }).detach();
}
static wstr WhoFile() { return g_exeDir + L"\\YamoonFileCleaner_작가.txt"; }
static void LoadWho() { g_knownWho.clear(); FILE* f = _wfopen(WhoFile().c_str(), L"rb"); if (!f) return; std::string b; char q[4096]; size_t n; while ((n = fread(q, 1, sizeof q, f)) > 0 && b.size() < (4u << 20)) b.append(q, n); fclose(f); if (b.compare(0, 3, "\xEF\xBB\xBF") == 0) b.erase(0, 3); for (size_t i = 0; i < b.size();) { size_t e = b.find('\n', i); if (e == std::string::npos) e = b.size(); std::string l = b.substr(i, e - i); i = e + 1; while (!l.empty() && l.back() == '\r') l.pop_back(); int z = MultiByteToWideChar(CP_UTF8, 0, l.data(), (int)l.size(), nullptr, 0); if (z <= 0) continue; wstr w(z, 0); MultiByteToWideChar(CP_UTF8, 0, l.data(), (int)l.size(), &w[0], z); w = NovelKey(w); if (!w.empty()) g_knownWho.insert(w); } }
static void SaveWho() { if (g_knownWho.empty()) { DeleteFileW(WhoFile().c_str()); return; } std::vector<wstr> v(g_knownWho.begin(), g_knownWho.end()); std::sort(v.begin(), v.end()); std::string b = "\xEF\xBB\xBF"; for (auto& w : v) { int z = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr); std::string n(z, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &n[0], z, nullptr, nullptr); b += n + "\r\n"; } if (FILE* f = _wfopen(WhoFile().c_str(), L"wb")) { fwrite(b.data(), 1, b.size(), f); fclose(f); } }
static void LoadSettings() {
    if (GetFileAttributesW(IniPath().c_str()) == INVALID_FILE_ATTRIBUTES) { CopyFileW((g_exeDir + L"\\YamoonDupCleaner.ini").c_str(), IniPath().c_str(), TRUE); CopyFileW((g_exeDir + L"\\YamoonDupCleaner_중복아님.txt").c_str(), IgnFile().c_str(), TRUE); }  // 이름을 바꾸기 전 시험판의 설정
    auto I = [](const wchar_t* k, int d, int a, int b) { int v = _wtoi(IniGet(k, std::to_wstring(d).c_str()).c_str()); return v < a || v > b ? d : v; };
    g_theme = I(L"theme", 1, 0, 3); g_o.nearLevel = I(L"near", 2, 0, 3); g_o.keepRule = I(L"keep", 0, 0, 5); g_o.byName = I(L"byname", 1, 0, 1); g_o.sub = I(L"sub", 1, 0, 1); g_o.skipProgram = I(L"skipprogram", 1, 0, 1); g_pvW = I(L"previewratio", 300, 150, 800); g_pvW2 = I(L"previewratio2", 620, 150, 800); g_colA = I(L"namecol", 465, 200, 820); g_colB = I(L"namecol2", 474, 200, 820); g_optsOpen = I(L"options", 1, 0, 1); g_adv = I(L"nameadv", 0, 0, 1); g_nclash = I(L"nameclash", 0, 0, 2); g_nkeep = I(L"namekeep", 0, 0, 1); int ms = I(L"minsize", 1024, 1, 1 << 30); g_o.minSize = 1024; for (auto& q : kMin) if (q.v == (u64)ms) g_o.minSize = ms;
    wstr c = IniGet(L"cats", L"11111"); for (int i = 0; i < C_N && i < (int)c.size(); ++i) g_o.cats[i] = c[i] != L'0'; int n = I(L"folders", 0, 0, 500); for (int i = 1; i <= n; ++i) { wstr s = IniGet((L"folder" + std::to_wstring(i)).c_str(), L""); if (s.size() > 2 && s[1] == L'|' && s[0] >= L'0' && s[0] <= L'2') { wstr q = s.substr(2); while (q.size() > 3 && q.back() == L'\\') q.pop_back(); g_o.roots.push_back({q, s[0] - L'0'}); } }
    for (int i = 0; i < 2; ++i) { wstr s = IniGet(i ? L"dropname" : L"skipname", L""), y; if (s.size() > 2 && s[0] == L'/' && s.back() == L'/' && RuleOk(s.substr(1, s.size() - 2), y)) (i ? g_o.dropName : g_o.skipName) = s.substr(1, s.size() - 2); }
    g_o.quarantine = IniGet(L"quarantine", L""); g_recMode = I(L"recovermode", g_o.quarantine.empty() ? 0 : 2, 0, 3); if (g_recMode == 2 && g_o.quarantine.empty()) g_recMode = 0; { wstr u = IniGet(L"recoverused", L""); size_t i = 0; while (i < u.size()) { size_t e = u.find(L'|', i); if (e == wstr::npos) e = u.size(); if (e > i) g_recUsed.push_back(u.substr(i, e - i)); i = e + 1; } } { wstr u = IniGet(L"sendto", L""); size_t i = 0; while (i < u.size()) { size_t e = u.find(L'|', i); if (e == wstr::npos) e = u.size(); if (e > i) g_dest.push_back(u.substr(i, e - i)); i = e + 1; } } g_o.dataDir = g_exeDir; ReadPast(); LoadIgnored();
}
static bool SysDark() { DWORD v = 1, z = 4, t = 0; return SHGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", &t, &v, &z) == ERROR_SUCCESS && v == 0; }
static void ApplyTheme() {
    int k = g_theme == 2 || (g_theme == 0 && SysDark()) ? 2 : g_theme == 3 ? 1 : 0; C = kSkins[k]; if (g_brPaper) DeleteObject(g_brPaper); g_brPaper = CreateSolidBrush(C.paper);
    static HMODULE d = LoadLibraryW(L"dwmapi.dll"); typedef HRESULT(WINAPI * F)(HWND, DWORD, LPCVOID, DWORD); if (d && g_wnd) if (F f = (F)(void*)GetProcAddress(d, "DwmSetWindowAttribute")) { COLORREF w = RGB(255, 255, 255); BOOL dk = SUCCEEDED(f(g_wnd, 35, &C.bar, 4)) || k == 2; f(g_wnd, 20, &dk, 4); f(g_wnd, 36, &w, 4); f(g_wnd, 34, &C.bar, 4); }
    if (g_wnd) RedrawWindow(g_wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_ERASE);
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
    for (auto& r : g_o.roots) if (LowerW(r.path) == LowerW(p)) return true; g_o.roots.push_back({p, 0}); if (g_r) g_scanSettingsPending = true; return true;
}
static wstr PickFolder(const wchar_t* title, std::vector<wstr>* many = nullptr, HWND own = nullptr) {
    wstr res; IFileOpenDialog* d = nullptr; if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, (void**)&d))) return res; DWORD o; d->GetOptions(&o); d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | (many ? FOS_ALLOWMULTISELECT : 0)); d->SetTitle(title);
    if (SUCCEEDED(d->Show(own ? own : g_wnd))) { IShellItemArray* a = nullptr; if (SUCCEEDED(d->GetResults(&a))) { DWORD n = 0; a->GetCount(&n); for (DWORD i = 0; i < n; ++i) { IShellItem* s = nullptr; PWSTR w = nullptr; if (SUCCEEDED(a->GetItemAt(i, &s))) { if (SUCCEEDED(s->GetDisplayName(SIGDN_FILESYSPATH, &w))) { res = w; if (many) many->push_back(w); CoTaskMemFree(w); } s->Release(); } } a->Release(); } } d->Release(); return res;
}
static void KeepLast() {
    if (!g_r || !g_scanned || g_pastPart || g_r->partial || (g_r->files == 0 && g_r->groups.empty()) || g_cmp.size() > 2000) return; std::vector<Root> v = g_resRoots; if (!g_cmp.empty()) { v.clear(); for (auto& f : g_cmp) { Root q; q.path = f; q.kind = 3; v.push_back(q); } }
    wstr f = PastFile(v), old = g_pastNow; CreateDirectoryW(LongPath(PastDir()).c_str(), nullptr); if (!SaveResult(*g_r, v, f)) return; if (!old.empty() && old != f) DropPast(old); g_pastNow = f;  // 비교한 파일의 이름이 바뀌었으면 옛 것을 지움
    g_past.erase(std::remove_if(g_past.begin(), g_past.end(), [&](const Past& p) { return p.file == f; }), g_past.end()); AddPast(f); TrimPast();
}
static void DropStop() { g_stop.on = false; g_stop.part.reset(); }
static void ClearResult() { g_scanSettingsPending = false; DropStop(); g_pastNow.clear(); g_pastPart = false; g_live = false; g_r.reset(); g_rows.clear(); BuildRows(false); Recount(); g_open.clear(); for (auto& p : g_pics) if (p.b) DeleteObject(p.b); g_pics.clear(); g_scanned = false; g_tab = -1; g_rootSel = -1; g_view = 0; g_filter.clear(); SetWindowTextW(g_find, L""); }
static void DoScan();
static void Compare(const std::vector<wstr>& v) { KeepLast(); ClearResult(); g_cmp = v; DoScan(); }
static bool NameAdd(const std::vector<wstr>& v);
static void AddMany(const std::vector<wstr>& v) {
    if (g_mode) { NameAdd(v); return; }
    std::vector<wstr> files; for (auto& p : v) { DWORD a = GetFileAttributesW(LongPath(p).c_str()); if (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY)) { bool dup = false; for (auto& f : files) dup |= LowerW(f) == LowerW(p); if (!dup) files.push_back(p); } }
    if (files.size() >= 2 && files.size() == v.size()) { Compare(files); return; }  // 파일만 여럿 놓으면 그 파일끼리 비교
    if (!g_cmp.empty()) { g_cmp.clear(); ClearResult(); }
    wstr bad; size_t before = g_o.roots.size(); for (auto& p : v) { wstr w; if (!AddFolder(p, w)) bad += w + L"\n\n"; } g_folderTop = 1 << 20; SaveSettings(); if (!bad.empty()) Ask(L"넣지 못한 폴더가 있습니다.", bad, MB_ICONWARNING);
    if (g_o.roots.size() > before) { DropStop(); if (g_r) g_scanSettingsPending = true; }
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
static int DropMenu(const std::vector<std::pair<wstr, int>>& v, const RECT& r, int checked);
static int SamePast() { wstr f = PastFile(g_o.roots); for (size_t i = 0; i < g_past.size(); ++i) if (g_cmp.empty() && !g_o.roots.empty() && g_past[i].file == f) return (int)i; return -1; }  // 지금 넣어 둔 폴더들의 지난 결과
static void OpenPast(int i) {
    if (i < 0 || i >= (int)g_past.size() || g_busy) return; Past p = g_past[i]; KeepLast(); std::vector<wstr> have, no; for (auto& r : p.li.roots) (GetFileAttributesW(LongPath(r.path).c_str()) == INVALID_FILE_ATTRIBUTES ? no : have).push_back(r.path);
    if (p.cmp() ? have.size() < 2 : have.empty()) {  // USB를 뺐을 수도 있으므로 기록은 물어보고 지움
        wstr t; for (size_t k = 0; k < no.size() && k < 5; ++k) t += no[k] + L"\n"; if (no.size() > 5) t += L"… 그 밖 " + NumText(no.size() - 5) + L"개\n"; if (Ask(p.cmp() ? L"비교했던 파일을 찾을 수 없습니다." : L"검사했던 폴더를 찾을 수 없습니다.", t + L"\n옮기거나 이름을 바꿨거나 지운 것 같습니다. USB나 외장하드라면 꽂고 다시 여세요.\n\n이 기록을 목록에서 지울까요?", MB_YESNO | MB_ICONINFORMATION | MB_DEFBUTTON2) == IDYES) { DropPast(p.file); g_status = L"지난 결과 하나를 목록에서 지웠습니다."; Redraw(); } return;
    }
    if (p.cmp() && !no.empty()) { Compare(have); return; }  // 여럿 가운데 일부만 없으면 남은 것끼리 다시 비교
    g_cmp.clear(); ClearResult(); g_pastPart = !no.empty(); if (p.cmp()) g_cmp = have; else g_o.roots = p.li.roots; g_resRoots = g_o.roots; g_pastNow = p.file; g_status = L"지난 결과를 확인하는 중입니다."; Options o = g_o;
    Start(4, [o, p] { auto* r = new Result; bool ok = false; try { ok = LoadResult(p.file, o, *r, g_p); } catch (const std::exception&) {} if (!ok) { delete r; r = nullptr; } g_new = r; PostMessageW(g_wnd, WM_APP + 1, 1, 0); });
}
static void ShowLast(const RECT& r) {  // 하나뿐이면 바로 열고, 여럿이면 고르게 함
    if (g_past.empty()) return; if (g_stop.on && SamePast() >= 0) { OpenPast(SamePast()); return; } if (g_past.size() == 1) { OpenPast(0); return; }
    std::vector<std::pair<wstr, int>> m; for (int c = 0; c < 2; ++c) { bool first = true; for (int i = 0; i < (int)g_past.size(); ++i) if (g_past[i].cmp() == (c == 1)) { if (first) { if (!m.empty()) m.push_back({L"", 0}); m.push_back({c ? L"파일끼리 비교한 것" : L"폴더를 검사한 것", -1}); first = false; } m.push_back({L"   " + PastText(g_past[i]), i}); } }
    m.push_back({L"", 0}); m.push_back({L">목록에서 지우기", 0}); for (int i = 0; i < (int)g_past.size(); ++i) m.push_back({PastText(g_past[i]), 1000 + i}); m.push_back({L"<", 0});
    int k = DropMenu(m, r, -1); if (k >= 1000) { if (g_past[k - 1000].file == g_pastNow) g_pastPart = true; DropPast(wstr(g_past[k - 1000].file)); g_status = L"지난 결과 하나를 목록에서 지웠습니다. 파일은 그대로입니다."; Redraw(); } else if (k >= 0) OpenPast(k);
}
static void GoHome() { KeepLast(); g_cmp.clear(); g_o.roots.clear(); ClearResult(); g_status = L"폴더를 넣고 [검사 시작]을 누르세요."; SaveSettings(); Redraw(); }
static bool TwinStays(int i) {  // 내용이 같은 짝이 남는가
    const Item& x = g_r->items[i]; for (int k : Peers(*g_r, i)) { const Item& y = g_r->items[k]; if (!y.sel && ((y.base == i && y.rel <= R_SAME) || (x.base == k && x.rel <= R_SAME) || (x.base >= 0 && x.base == y.base && x.rel <= R_SAME && y.rel <= R_SAME))) return true; } return false;
}
static wstr ErrList(const std::vector<wstr>& e, size_t n = 12) { wstr s; for (size_t i = 0; i < e.size() && i < n; ++i) s += L"· " + e[i] + L"\n"; if (e.size() > n) s += L"… 그 밖 " + NumText(e.size() - n) + L"개\n"; return s; }
static const wchar_t* CloudName(const wstr& path) {  // 인터넷 저장소와 동기화되는 폴더인가
    wstr l = LowerW(path); static const struct { const wchar_t *k, *n; } t[] = {{L"\\내 드라이브\\", L"구글 드라이브"}, {L"\\my drive\\", L"구글 드라이브"}, {L"\\google drive\\", L"구글 드라이브"}, {L"\\구글 드라이브\\", L"구글 드라이브"}, {L"\\공유 드라이브\\", L"구글 드라이브"}, {L"\\shared drives\\", L"구글 드라이브"}, {L"\\onedrive", L"원드라이브"}, {L"\\dropbox", L"드롭박스"}, {L"\\iclouddrive\\", L"아이클라우드"}, {L"\\mybox\\", L"네이버 MYBOX"}};
    for (auto& k : t) if (l.find(k.k) != wstr::npos) return k.n; return nullptr;
}
// 화면 밖(스크롤이 아니라 필터 조건 밖)의 선택은 실행 직전에 명시적으로 확인.
struct DupScopeDialog { int all, current; const wchar_t* act; };
static INT_PTR CALLBACK DupScopeProc(HWND d, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INITDIALOG) {
        const auto* q = reinterpret_cast<const DupScopeDialog*>(l);
        SetWindowTextW(d, L"선택 범위 확인");
        wstr s = wstr(q->act) + L"할 파일 중 현재 검색 결과 밖의 선택 파일도 있습니다.\n\n현재 결과에서 선택: " + NumText(q->current) + L"개\n현재 결과 밖에서 선택: " + NumText(q->all - q->current) + L"개\n전체 선택: " + NumText(q->all) + L"개\n\n스크롤 아래 파일도 포함됩니다. 현재 결과만 처리하면 나머지 선택은 그대로 유지합니다.";
        SetDlgItemTextW(d, 101, s.c_str()); SetDlgItemTextW(d, 201, (L"전체 선택 " + NumText(q->all) + L"개").c_str()); SetDlgItemTextW(d, 202, (L"현재 결과 " + NumText(q->current) + L"개").c_str()); EnableWindow(GetDlgItem(d, 202), q->current > 0); SetFocus(GetDlgItem(d, IDCANCEL)); return FALSE;
    }
    if (m == WM_CLOSE) { EndDialog(d, 0); return TRUE; }
    if (m == WM_COMMAND) { int k = LOWORD(w); if (k == 201 || k == 202 || k == IDCANCEL) { EndDialog(d, k == 201 ? 1 : k == 202 ? 2 : 0); return TRUE; } }
    return FALSE;
}
static int ConfirmDupScope(int all, int current, const wchar_t* act) {
    if (all == current) return 1;
    DupScopeDialog q{all, current, act}; int k = (int)DialogBoxParamW(g_inst, MAKEINTRESOURCEW(204), g_wnd, DupScopeProc, (LPARAM)&q);
    return k == 1 || k == 2 ? k : 0; // 창 생성 실패도 안전하게 취소
}
static bool DupCurrent() {
    if (g_mode || !g_scanSettingsPending || !g_r) return true;
    if (Ask(L"검사 기준이 바뀌었습니다.", L"지금 목록은 이전 검사 기준의 결과입니다. 새 기준으로 다시 검사해야 정리·이동할 수 있습니다.\n\n지금 다시 검사할까요? 검사만 하며 파일은 변경하지 않습니다.", MB_YESNO | MB_ICONINFORMATION | MB_DEFBUTTON2) == IDYES) DoScan();
    return false;
}
static void DoMove() {
    if (g_busy || !g_r || !g_selCount || !DupCurrent()) return;
    auto all = DupSelect::SelectedItems(*g_r); auto current = DupSelect::SelectedItems(*g_r, &g_dupScope);
    int scope = ConfirmDupScope((int)all.size(), (int)current.size(), L"정리"); if (!scope) return;
    auto& active = scope == 2 ? current : all; if (active.empty()) return;
    std::vector<char> chosen(g_r->items.size(), 0); u64 bytes = 0; for (int i : active) { chosen[i] = 1; bytes += g_r->items[i].size; }
    int n[R_DIFF + 1] = {}; int hand = 0; for (int i : active) { auto& x = g_r->items[i]; { bool tw = x.can || x.rel == R_EXACT || (x.rel == R_KEEP && TwinStays(i)); ++n[x.rel == R_KEEP && tw ? R_EXACT : x.rel]; if (!tw && x.rel != R_UNPACKED) ++hand; } }
    wstr s; static const wchar_t* const nm[] = {L"기준이던 파일", L"완전히 같은 파일", L"내용이 같은 파일", L"다른 파일에 모두 들어 있는 파일", L"비슷한 파일", L"이름만 같은 파일", L"압축 해제본이 있는 압축 파일", L"서로 다른 파일"}; for (int k : {1, 2, 3, 4, 5, 6, 7, 0}) if (n[k]) s += wstr(L"· ") + nm[k] + L" " + NumText(n[k]) + L"개\n";
    struct To { u64 bytes = 0; int n = 0; bool copy = false; }; std::map<std::pair<wstr, wstr>, To> to; std::map<wstr, u64> need;  // (원래 드라이브, 보관 폴더)
    for (int i : active) { auto& x = g_r->items[i]; wstr q = RecoverFor(x.path), a = x.path.substr(0, 2), b = q.substr(0, 2); if (a == L"\\\\") a = L"네트워크"; else CharUpperW(&a[0]); if (b != L"\\\\") CharUpperW(&b[0]); To& t = to[{a, q}]; t.bytes += x.size; ++t.n; t.copy = a != b; if (t.copy) need[q] += x.size; }
    s += L"\n"; bool later = false; for (auto& t : to) { s += t.first.first + L" → " + t.first.second + L"\n    " + NumText(t.second.n) + L"개, " + SizeText(t.second.bytes) + (t.second.copy ? L" · 복사해서 옮김, " + t.first.first + L"에 바로 공간이 생김\n" : L" · 자리만 옮겨 바로 끝남\n"); later |= !t.second.copy; }
    for (auto& k : need) { wstr dv = k.first.compare(0, 2, L"\\\\") == 0 ? k.first : k.first.substr(0, 3); ULARGE_INTEGER fr; if (GetDiskFreeSpaceExW(dv.c_str(), &fr, nullptr, nullptr) && fr.QuadPart < k.second + (256ull << 20)) { Ask(L"보관 폴더가 있는 드라이브에 공간이 부족합니다.", k.first + L"\n\n필요한 공간: " + SizeText(k.second) + L"\n남은 공간: " + SizeText(fr.QuadPart) + L"\n\n[옮길 곳]에서 공간이 넉넉한 다른 폴더를 고르거나, 옮길 파일을 나누어 주세요.", MB_ICONWARNING); return; } }
    std::map<wstr, int> cl; for (int i : active) { auto& x = g_r->items[i]; const wchar_t* n = CloudName(x.path); if (n && !(CloudName(RecoverFor(x.path)) && !wcscmp(CloudName(RecoverFor(x.path)), n))) ++cl[n]; }
    for (auto& k : cl) s += L"\n[주의] " + NumText(k.second) + L"개는 " + k.first + L"와 동기화되는 폴더에 있습니다. 옮기면 인터넷과 다른 기기에서도 지워집니다. 되돌리면 다시 올라갑니다.\n";
    if (scope == 2) s += L"\n현재 조건에 맞는 선택만 정리합니다. 나머지 " + NumText(all.size() - active.size()) + L"개는 체크 상태 그대로 남깁니다.\n";
    else if (all.size() != current.size()) s += L"\n전체 선택을 정리합니다. 현재 결과 밖 " + NumText(all.size() - current.size()) + L"개 포함.\n";
    s += L"\n스크롤 아래에 있는 선택 파일도 확정한 범위에 포함됩니다.\n[정리할 파일 예시]\n"; for (size_t j = 0; j < active.size() && j < 5; ++j) { wstr path = g_r->items[active[j]].path; if (path.size() > 160) path = L"…" + path.substr(path.size() - 159); s += L"· " + path + L"\n"; } if (active.size() > 5) s += L"… 외 " + NumText(active.size() - 5) + L"개 (전체 목록은 선택 파일 보기)\n";
    if (hand) s += L"\n직접 고른 파일 " + NumText(hand) + L"개는 남는 파일과 내용이 다를 수 있습니다.\n"; s += L"\n지우지 않고 옮기며, [되돌리기]로 원래 자리에 돌릴 수 있습니다."; if (later) s += L"\n자리만 옮긴 파일의 공간은 보관 폴더를 비워야 생깁니다.";
    if (Ask(L"파일 " + NumText(active.size()) + L"개(" + SizeText(bytes) + L")를 보관 폴더로 옮길까요?", s, MB_OKCANCEL | MB_DEFBUTTON2 | (hand || !cl.empty() ? MB_ICONWARNING : MB_ICONQUESTION)) != IDOK) return;
    for (auto& t : to) { bool have = false; for (auto& u : g_recUsed) have |= LowerW(u) == LowerW(t.first.second); if (!have) g_recUsed.push_back(t.first.second); } SaveSettings();
    std::map<wstr, wstr> plan; for (int i : active) { auto& x = g_r->items[i]; plan[x.path] = RecoverFor(x.path); }
    // 기존 이동 엔진의 계약(sel)을 그대로 사용. 범위 밖 체크는 작업이 끝난 뒤 UI 스레드에서 복원.
    g_moveHeld = DupSelect::HoldOutside(*g_r, chosen);
    g_status = L"옮기는 중입니다."; g_rep = MoveReport(); Start(2, [plan] { MoveSelected(*g_r, [&](const wstr& f) { auto i = plan.find(f); return i == plan.end() ? AppRecover() : i->second; }, g_rep, g_p); PostMessageW(g_wnd, WM_APP + 1, 0, 0); });
}
static int Menu(HWND h, const std::vector<std::pair<wstr, int>>& v, POINT p, int checked = -1) {  // 이름이 '>'로 시작하면 속 메뉴를 열고 '<'에서 닫음. 값이 음수면 흐리게
    std::vector<HMENU> st{CreatePopupMenu()}; for (auto& x : v) { HMENU m = st.back(); if (x.first.empty()) AppendMenuW(m, MF_SEPARATOR, 0, nullptr); else if (x.first[0] == L'>') { HMENU q = CreatePopupMenu(); AppendMenuW(m, MF_POPUP, (UINT_PTR)q, x.first.c_str() + 1); st.push_back(q); } else if (x.first == L"<") { if (st.size() > 1) st.pop_back(); } else { wstr t; for (wchar_t c : x.first) { if (c == L'&') t += c; t += c; } AppendMenuW(m, MF_STRING | (x.second < 0 ? MF_GRAYED : 0) | (checked >= 0 && x.second == checked ? MF_CHECKED : 0), x.second < 0 ? 0 : x.second + 1, t.c_str()); } }
    int r = TrackPopupMenu(st[0], TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, h, nullptr); DestroyMenu(st[0]); return r - 1;
}
static int DropMenu(const std::vector<std::pair<wstr, int>>& v, const RECT& r, int checked = -1) { POINT p = {r.left, r.bottom}; ClientToScreen(g_wnd, &p); return Menu(g_wnd, v, p, checked); }
static int g_opKind = 0;
static void DoUndo(const RECT& r) {
    KillTimer(g_wnd, 2);
    auto v = UndoSets(true); if (v.empty()) { Ask(L"되돌릴 것이 없습니다.", L"USB나 외장하드에 옮겨 두었다면 연결한 뒤 다시 눌러 주세요. 복사한 것은 원본이 그대로 있어 되돌리기에 나오지 않습니다.", MB_ICONINFORMATION); return; } std::vector<std::pair<wstr, int>> m;
    for (size_t i = 0; i < v.size() && i < 20; ++i) m.push_back({v[i].label + (v[i].kind == OPS_RENAME ? L"에 이름 바꾼 " + NumText(v[i].count) + L"개" : (v[i].kind == OPS_MOVE ? L"에 다른 폴더로 이동한 " : L"에 보관 폴더로 옮긴 ") + NumText(v[i].count) + L"개 (" + SizeText(v[i].bytes) + L")"), (int)i}); int k = DropMenu(m, r); if (k < 0) return; auto d = v[k].dirs; int kind = v[k].kind;
    if (Ask((kind == OPS_RENAME ? L"" : L"파일 ") + NumText(v[k].count) + (kind == OPS_RENAME ? L"개를 원래 이름으로 되돌릴까요?" : L"개를 원래 자리로 되돌릴까요?"), L"원래 자리에 같은 이름의 파일이 있으면 덮어쓰지 않고 이름을 바꿔 돌립니다.", MB_OKCANCEL | MB_ICONQUESTION) != IDOK || g_busy) return; g_status = L"되돌리는 중입니다."; g_rep = MoveReport();
    if (kind >= 0) { g_opKind = kind; Start(7, [d] { UndoOps(d[0], g_rep, g_p); PostMessageW(g_wnd, WM_APP + 1, 0, 0); }); return; } Start(3, [d] { for (auto& s : d) if (!g_p.cancel) UndoSession(s, g_rep, g_p); PostMessageW(g_wnd, WM_APP + 1, 0, 0); });
}
static void EmptyPast(const RECT& r) {
    auto v = UndoSets(); if (v.empty()) { Ask(L"비울 것이 없습니다.", L"보관 폴더에 옮겨 둔 파일이 없습니다.", MB_ICONINFORMATION); return; } std::vector<std::pair<wstr, int>> m; int all = 0; u64 b = 0; for (auto& s : v) { all += s.count; b += s.bytes; } for (size_t i = 0; i < v.size() && i < 20; ++i) m.push_back({v[i].label + L"에 옮긴 " + NumText(v[i].count) + L"개 (" + SizeText(v[i].bytes) + L")", (int)i}); if (v.size() > 1) { m.push_back({L"", 0}); m.push_back({L"모두 " + NumText(all) + L"개 (" + SizeText(b) + L")", 1000}); }
    int k = DropMenu(m, r); if (k < 0) return; std::vector<UndoSet> go; if (k == 1000) go = v; else go.push_back(v[k]); int n = 0; b = 0; for (auto& s : go) { n += s.count; b += s.bytes; }
    if (Ask(L"옮겨 둔 파일 " + NumText(n) + L"개(" + SizeText(b) + L")를 휴지통으로 보낼까요?", L"[없어지는 것]\n· 보관 폴더에 옮겨 둔 파일 (휴지통으로 갑니다)\n· 그 정리 기록 → [되돌리기]를 할 수 없음\n\n[그대로 두는 것]\n· 내 폴더에 남아 있는 파일 모두\n· 고르지 않은 다른 날의 정리 기록\n\n필요한 파일이 없는지 먼저 확인하세요. 휴지통을 비우기 전에는 휴지통에서 다시 꺼낼 수 있고, 공간은 휴지통을 비워야 생깁니다.", MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK) return;
    int ok = 0, no = 0; for (auto& s : go) for (auto& d : s.dirs) (TrashSession(d, g_wnd) ? ok : no)++; g_status = !no ? NumText(n) + L"개를 휴지통으로 보냈습니다 (" + SizeText(b) + L")" : L"비우지 못한 것이 있습니다. 보관 폴더의 파일이 열려 있는지 확인하세요."; Redraw();
}
static void LoadNames();
static void Reset(int k) {  // 1 설정, 2 지난 결과·기억 파일, 3 중복 아님, 4 모두
    static const wchar_t* const t[] = {L"", L"설정을 처음 상태로 돌릴까요?", L"지난 결과와 기억 파일을 지울까요?", L"'중복 아님' 표시를 모두 지울까요?", L"모두 처음 상태로 돌릴까요?"};
    static const wchar_t* const d[] = {L"",
        L"[처음 상태가 되는 것]\n· 옵션 전체와 찾을 파일 종류\n· 화면 색, 창 나눔 비율\n· 넣어 둔 폴더 목록 (폴더 자체는 그대로)\n· 보관 폴더를 둘 위치 → 자동",
        L"[지워지는 것]\n· 저장해 둔 지난 검사 결과 → [지난 결과 보기]를 할 수 없음\n· 다시 검사할 때 쓰는 기억 파일 → 다음 검사는 처음부터 읽어 더 걸림\n· 이름을 바꾸며 알아낸 작가 이름",
        L"[지워지는 것]\n· 묶지 않기로 표시한 기억 → 그 파일들이 다음 검사부터 다시 나옴",
        L"[처음 상태가 되는 것]\n· 옵션, 찾을 파일 종류, 화면 색, 폴더 목록, 보관 폴더를 둘 위치\n· 저장해 둔 지난 검사 결과와 기억 파일\n· '중복 아님' 표시"};
    static const wchar_t* const e[] = {L"", L"· 지난 검사 결과, '중복 아님' 표시\n", L"· 옵션과 폴더 목록, '중복 아님' 표시\n", L"· 옵션과 폴더 목록, 지난 검사 결과\n", L""};
    if (Ask(t[k], wstr(d[k]) + L"\n\n[그대로 두는 것]\n· 내 폴더의 모든 파일\n· 보관 폴더에 옮겨 둔 파일과 정리 기록 → [되돌리기]를 그대로 할 수 있음\n" + e[k], MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK) return;
    g_cmp.clear(); ClearResult();
    if (k == 1 || k == 4) { if (!g_o.quarantine.empty()) { bool have = false; for (auto& u : g_recUsed) have |= LowerW(u) == LowerW(g_o.quarantine); if (!have) g_recUsed.push_back(g_o.quarantine); } Options n; n.dataDir = g_o.dataDir; n.ignored = g_o.ignored; g_o = n; g_recMode = 0; g_theme = 1; g_pvW = 300; g_pvW2 = 620; g_colA = 465; g_colB = 474; g_optsOpen = true; g_sort = 0; g_flip = false; g_adv = g_advTmp = false; g_nclash = 0; g_nkeep = false; ApplyTheme(); }
    if (k == 2 || k == 4) { while (!g_past.empty()) DropPast(wstr(g_past[0].file)); RemoveDirectoryW(LongPath(PastDir()).c_str()); DeleteFileW(LongPath(g_o.dataDir + L"\\YamoonFileCleaner.cache").c_str()); g_knownWho.clear(); SaveWho(); }
    if (k == 3 || k == 4) { g_o.ignored.clear(); DeleteFileW(LongPath(IgnFile()).c_str()); }
    if (k == 1 || k == 4) { g_ndirty = true; g_nonly.clear(); g_st.clear(); g_job.clear(); g_stOpen = -1; g_nroot = -1; g_nfold = false; g_nsort = 0; g_nflip = false; g_ntab = 0; if (g_mode) { SaveSettings(); LoadNames(); } }
    SaveSettings(); g_status = L"처음 상태로 돌렸습니다."; if (k == 2) g_status = L"지난 결과와 기억 파일을 지웠습니다."; if (k == 3) g_status = L"'중복 아님' 표시를 모두 지웠습니다."; Redraw();
}
static void Export() {
    wchar_t b[1024] = L"중복 파일 목록.csv"; if (g_mode) wcscpy(b, L"파일 이름 목록.csv"); OPENFILENAMEW f = {}; f.lStructSize = sizeof f; f.hwndOwner = g_wnd; f.lpstrFilter = L"CSV 파일 (*.csv)\0*.csv\0"; f.lpstrFile = b; f.nMaxFile = 1024; f.lpstrDefExt = L"csv"; f.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST; if (!GetSaveFileNameW(&f)) return;
    wstr s = g_mode ? L"지금 이름,바뀔 이름,크기(바이트),수정한 때,폴더\r\n" : L"묶음,종류,처리,판정,설명,파일 이름,크기(바이트),수정한 때,폴더\r\n"; auto Q = [](wstr v) { if (!v.empty() && wcschr(L"=+-@", v[0])) v = L"'" + v; wstr r = L"\""; for (wchar_t c : v) { if (c == L'"') r += L'"'; r += c; } return r + L"\""; }; int n = 0;
    if (g_mode) { for (auto& f : g_nf) if (f.on) s += Q(f.name) + L"," + Q(f.out) + L"," + std::to_wstring(f.size) + L"," + TimeText(f.mtime) + L"," + Q(f.dir) + L"\r\n"; } else for (auto& g : g_r->groups) { ++n; for (int i : g.items) { auto& x = g_r->items[i]; s += std::to_wstring(n) + L"," + kCatName[g.cat] + L"," + (x.sel ? L"옮김" : L"남김") + L"," + Q(RelName(x)) + L"," + Q(x.rel == R_KEEP ? L"" : NoteOf(x)) + L"," + Q(x.name()) + L"," + std::to_wstring(x.size) + L"," + TimeText(x.mtime) + L"," + Q(x.dir()) + L"\r\n"; } }
    int z = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr); std::string o(z, 0); WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &o[0], z, nullptr, nullptr); FILE* h = _wfopen(b, L"wb"); bool ok = h && fwrite("\xEF\xBB\xBF", 1, 3, h) == 3 && fwrite(o.data(), 1, o.size(), h) == o.size(); if (h) ok = fclose(h) == 0 && ok; g_status = ok ? wstr(L"저장했습니다: ") + b : L"저장하지 못했습니다. 파일이 다른 프로그램에서 열려 있는지 확인하세요."; Redraw();
}
static void SetSel(int i, bool v) {
    Item& x = g_r->items[i]; if (x.prot || x.sel == v) return; if (!v) { x.sel = false; return; } Group& g = g_r->groups[x.group]; if (x.rel == R_UNPACKED) { x.sel = true; return; }
    int left = 0; bool same = false; std::vector<int> pe = Peers(*g_r, i);
    for (int k : pe) if (!g_r->items[k].sel) { ++left; const Item& y = g_r->items[k]; if ((y.base == i && y.rel <= R_SAME) || (x.base == k && x.rel <= R_INSIDE) || (x.base >= 0 && x.rel <= R_SAME && y.base == x.base && y.rel <= R_SAME)) same = true; }
    if (!same) for (int k : pe) {  // 내용이 같은 짝이 이미 골라져 있으면 남길 파일을 서로 바꿈
        Item& y = g_r->items[k]; bool twin = (y.base == i && y.rel <= R_SAME) || (x.base == k && x.rel <= R_SAME); if (!twin || !y.sel) continue;
        if (Ask(L"남길 파일을 바꿀까요?", L"보관 예정: " + x.path + L"\n\n대신 남김: " + y.path + L"\n\n아직 파일은 옮기지 않습니다.", MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2) != IDOK) return;
        if (g.dirs.empty() && y.base == i) MakeKeeper(*g_r, k); y.sel = false; x.sel = true; g_status = L"남길 파일을 서로 바꿨습니다."; BuildRows(); return;
    }
    if (!left) { g_status = L"묶음에서 적어도 한 파일은 남겨야 합니다. 먼저 남길 파일의 표시를 푸세요."; MessageBeep(MB_ICONWARNING); return; }
    if (!same && x.rel == R_KEEP && Ask(L"기준 파일을 옮길까요?", x.name() + L"\n\n이 파일에만 있는 내용이 남는 파일에는 없을 수 있습니다.", MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK) return; x.sel = true;
}
static void Toggle(int n) {
    if (n < 0 || n >= (int)g_rows.size() || !g_r) return; const Row w = g_rows[n]; Group& g = g_r->groups[w.g];
    if (w.t == RT_ITEM) SetSel(w.i, !g_r->items[w.i].sel);
    else if (w.t == RT_DIR) { bool v = DirState(g, w.i) == 0; if (v) { bool left = false; for (size_t d = 0; d < g.dirs.size(); ++d) if ((int)d != w.i && DirState(g, (int)d) == 0) left = true; if (!left) for (size_t d = 0; d < g.dirs.size(); ++d) if ((int)d != w.i && !left) { if (Ask(L"남길 폴더를 바꿀까요?", L"보관 예정: " + g.dirs[w.i] + L"\n\n대신 남김: " + g.dirs[d], MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2) != IDOK) return; for (int i : DirItems(g, (int)d)) g_r->items[i].sel = false; left = true; g_status = L"남길 폴더를 서로 바꿨습니다."; } } for (int i : DirItems(g, w.i)) if (!g_r->items[i].prot) g_r->items[i].sel = v; }
    if (g_view == DupSelect::Selected) BuildRows(); Recount(); Redraw();
}
static void PickExceptKeeper(bool wholeGroup) {
    if (!g_r || g_busy || !DupCurrent()) return;
    auto p = DupSelect::PlanExceptKeeper(*g_r, g_dupScope, wholeGroup);
    wstr details = wholeGroup ? L"범위: 검색된 묶음 전체 (현재 결과 밖의 파일도 포함)\n" : L"범위: 현재 결과에 맞는 파일만\n";
    details += L"스크롤 아래까지 적용합니다.\n\n";
    details += L"각 묶음의 남길 파일(맨 위)은 선택하지 않습니다. 나머지 후보는 보관 대상으로 선택합니다.\n";
    details += L"추가 선택: " + NumText(p.groups) + L"묶음 · " + NumText(p.add.size()) + L"개\n";
    if (p.outside) details += L"그중 현재 결과 밖 파일: " + NumText(p.outside) + L"개\n";
    if (p.review) details += L"내용·형식 등이 다를 수 있는 확인 대상: " + NumText(p.review) + L"개\n";
    if (p.nameOnly) details += L"그중 제목·회차만 겹치는 파일: " + NumText(p.nameOnly) + L"개\n";
    if (p.excluded) details += L"보호·별도 촬영·다름·프로그램 부품 등 제외: " + NumText(p.excluded) + L"개\n";
    if (p.skippedGroups) details += L"폴더 비교·남길 파일이 이미 선택됨 등 제외: " + NumText(p.skippedGroups) + L"묶음\n";
    if (p.add.empty()) {
        Ask(L"추가할 파일이 없습니다.", details + L"\n남길 파일이 이미 선택된 묶음은 먼저 남길 파일을 확인하세요.", MB_OK | MB_ICONINFORMATION); return;
    }
    details += L"\n전체 보관 예정: " + NumText(g_selCount + p.add.size()) + L"개 (기존 선택 유지)\n";
    details += L"\n비슷한 파일은 같은 내용이라는 뜻이 아닙니다. 필요한 파일까지 체크될 수 있으니 [선택 파일 보기]에서 반드시 확인하세요.\n지금은 체크만 바꾸며 실제 파일은 옮기거나 지우지 않습니다.";
    if (Ask(L"남길 파일을 빼고 나머지를 선택할까요?", details, MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK) return;
    DupSelect::ApplyExceptKeeper(*g_r, p);
    if (g_view == DupSelect::Selected) BuildRows();
    Recount();
    g_status = NumText(p.groups) + L"묶음 · " + NumText(p.add.size()) + L"개 추가 선택 · 남길 파일 유지";
    if (p.outside) g_status += L" · 현재 결과 밖 " + NumText(p.outside) + L"개 포함";
    Redraw();
}
static void PickAll(int k) {
    if (!g_r || g_busy) return;
    if (k <= 3 || (k >= 7 && k <= 12)) {
        bool current = k == 2 || k == 3 || k >= 10;
        std::vector<char> scope = current ? g_dupScope : std::vector<char>(g_r->items.size(), 1);
        bool select = k != 1 && k != 3;
        DupSelect::Pick p = k == 7 || k == 10 ? DupSelect::ExactOnly : k == 8 || k == 11 ? DupSelect::TextOnly : k == 9 || k == 12 ? DupSelect::InsideOnly : DupSelect::SafeAll;
        if (k == 2 && g_view == DupSelect::Exact) p = DupSelect::ExactOnly;
        if (k == 2 && g_view == DupSelect::TextSame) p = DupSelect::TextOnly;
        if (k == 2 && g_view == DupSelect::Inside) p = DupSelect::InsideOnly;
        auto c = DupSelect::Apply(*g_r, scope, p, select, k == 0 || (k >= 7 && k <= 9));
        g_status = (current ? L"현재 필터: " : L"전체 결과: ") + NumText(c.added) + L"개 추가 선택 · " + NumText(c.removed) + L"개 해제";
        if (c.skipped) g_status += L" · 남길 짝이 불확실한 " + NumText(c.skipped) + L"개 제외";
        if (!c.added && !c.removed) g_status += L" · 바뀐 선택 없음";
        if (g_view == DupSelect::Selected) { BuildRows(); if (g_view == DupSelect::All) g_status += L" · 전체 결과로 돌아왔습니다"; } Recount(); Redraw(); return;
    }
    if (k >= 4 && k <= 6 && Ask(L"확실하지 않은 파일도 추가 선택할까요?", L"현재 필터에 맞는 파일만 대상으로 합니다. 내용·그림·서식이 다를 수 있으니 선택 후 반드시 확인하세요.", MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK) return;
    if (k == 4) { std::map<wstr, char> going; for (auto& x : g_r->items) if (x.sel) going[LowerW(x.path)] = 1; int n = 0, no = 0; for (auto& w : g_rows) if (w.t == RT_ITEM && DupSelect::In(g_dupScope, w.i)) { Item& x = g_r->items[w.i]; if (x.rel != R_UNPACKED || x.sel || x.prot) continue; bool ok = true; for (auto& f : x.refs) if (going.count(LowerW(f.first))) { ok = false; break; } if (ok) { x.sel = true; ++n; } else ++no; } g_status = L"압축 " + NumText(n) + L"개를 더 골랐습니다. 압축을 푼 파일은 그대로 남습니다." + (no ? L" 풀어 둔 파일을 옮기기로 한 압축 " + NumText(no) + L"개는 뺐습니다." : L""); }
    if (k == 5) { int n = 0; for (auto& w : g_rows) if (w.t == RT_ITEM && DupSelect::In(g_dupScope, w.i)) { Item& x = g_r->items[w.i]; if (!((x.rel == R_NEAR && x.score >= 99) || (x.rel == R_SAME && !x.can)) || x.sel || x.prot || !x.text || !x.text->plain || x.base < 0 || g_r->items[x.base].sel) continue; x.sel = true; ++n; } g_status = L"본문 99% 이상 비슷한 문서 " + NumText(n) + L"개를 더 골랐습니다. 남는 파일과 조금 다를 수 있습니다."; }
    if (k == 6) { int n = 0; for (auto& w : g_rows) if (w.t == RT_ITEM && DupSelect::In(g_dupScope, w.i)) { Item& x = g_r->items[w.i]; if (x.rel != R_NAME || x.score < 100 || x.sel || x.prot || x.base < 0 || g_r->items[x.base].sel) continue; x.sel = true; ++n; } g_status = L"회차가 더 긴 파일에 들어가는 " + NumText(n) + L"개를 더 골랐습니다. 이름만 보고 고른 것이라 번역이나 내용이 다를 수 있습니다."; }
    if (g_view == DupSelect::Selected) BuildRows(); Recount(); Redraw();
}
static void OpenItem(const wstr& p) {
    if (OddPath(p)) { if (Ask(L"윈도우가 열 수 없는 이름입니다.", FolderName(p) + L"\n\n이름의 끝이 점·공백이거나 윈도우가 허용하지 않는 글자가 있어 다른 프로그램으로 열 수 없습니다. 비교하고 옮기고 되돌리는 것은 그대로 됩니다.\n\n파일이 있는 폴더를 열까요?", MB_YESNO | MB_ICONINFORMATION) != IDYES) return; wstr d = p; while (OddPath(d) && d.find(L'\\') != wstr::npos) d = d.substr(0, d.find_last_of(L'\\')); if (d.size() == 2) d += L'\\'; ShellExecuteW(g_wnd, L"open", d.c_str(), nullptr, nullptr, SW_SHOWNORMAL); return; }
    if (GetFileAttributesW(LongPath(p).c_str()) == INVALID_FILE_ATTRIBUTES) { Ask(L"파일이나 폴더를 찾을 수 없습니다.", p + L"\n\n검사한 뒤 옮기거나 지웠거나, 드라이브 연결이 끊겼을 수 있습니다.", MB_ICONINFORMATION); return; }
    INT_PTR e = (INT_PTR)ShellExecuteW(g_wnd, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); if (e == SE_ERR_NOASSOC) ShellExecuteW(g_wnd, L"openas", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); else if (e <= 32) { g_status = L"파일을 열지 못했습니다: " + FolderName(p); Redraw(); }
}
static void ShowInFolder(const wstr& p) { if (OddPath(p)) { OpenItem(p); return; } PIDLIST_ABSOLUTE i = ILCreateFromPathW(p.c_str()); if (i) { SHOpenFolderAndSelectItems(i, 0, nullptr, 0); ILFree(i); } }
static bool ToClip(UINT fmt, const void* d, size_t n) { HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n); if (!h) return false; memcpy(GlobalLock(h), d, n); GlobalUnlock(h); if (!OpenClipboard(g_wnd)) { GlobalFree(h); return false; } EmptyClipboard(); bool ok = SetClipboardData(fmt, h) != nullptr; if (!ok) GlobalFree(h); CloseClipboard(); return ok; }
static void CopyText(const wstr& s) { g_status = ToClip(CF_UNICODETEXT, s.c_str(), (s.size() + 1) * 2) ? L"복사했습니다: " + s : L"복사하지 못했습니다. 잠시 뒤 다시 해 주세요."; }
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
    if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(201), g_wnd, NameProc, 0) != 1 || g_ren == old) return; { wstr now = g_r->items[g_renItem].path; for (auto& f : g_cmp) if (LowerW(f) == LowerW(now.substr(0, now.find_last_of(L'\\') + 1) + old)) f = now; }
    BuildRows(); if (g_cur >= 0 && (g_cur < g_top || g_cur >= g_top + g_page)) g_top = std::max(0, g_cur - g_page / 2); KeepLast(); g_status = L"이름을 바꿨습니다: " + old + L" → " + g_ren; Redraw();  // 목록을 다시 늘어놓고, 바꾼 줄이 보이게 함
}
static void Refresh() {  // 다른 프로그램에서 지우거나 바꾼 파일을 목록에서 뺌. 지금 보이는 줄만 가볍게 확인
    if (g_mode || g_busy || !g_r || !IsWindowEnabled(g_wnd)) return; std::vector<char> gone(g_r->items.size(), 0); int n = 0; for (int i = g_top; i < (int)g_rows.size() && i <= g_top + g_page; ++i) if (g_rows[i].t == RT_ITEM) { const Item& x = g_r->items[g_rows[i].i]; if (!Unchanged(x)) { gone[g_rows[i].i] = 1; ++n; } }
    if (!n) return; Prune(*g_r, gone, {}); BuildRows(); Recount(); g_status = L"다른 곳에서 바뀌거나 없어진 파일 " + NumText(n) + L"개를 목록에서 뺐습니다. 새로 비교하려면 [다시 검사]를 누르세요."; Redraw();
}
static void SendTo(int kind, std::vector<FileOp> src); static std::vector<FileOp> PickedDup(int one); static bool ToFiles(const std::vector<FileOp>& v);
static std::vector<FileOp> ConfirmDupOps(std::vector<FileOp> v, const wchar_t* act) {
    if (!DupCurrent()) return {};
    int cur = 0; for (const auto& q : v) cur += DupSelect::In(g_dupScope, q.idx);
    int k = ConfirmDupScope((int)v.size(), cur, act); if (!k) return {};
    if (k == 2) v.erase(std::remove_if(v.begin(), v.end(), [](const FileOp& f) { return !DupSelect::In(g_dupScope, f.idx); }), v.end()); return v;
}
static void RowMenu(int n, POINT p) {
    const Row w = g_rows[n]; if (w.t == RT_HEAD) return; if (w.t == RT_DIR) { wstr d = g_r->groups[w.g].dirs[w.i]; if (Menu(g_wnd, {{L"폴더 열기", 0}}, p) == 0) OpenItem(d); return; }
    Item& x = g_r->items[w.i]; wstr dir = x.dir(), low = LowerW(dir); size_t sl = dir.find_last_of(L'\\'); wstr dn = dir.substr(sl == wstr::npos ? 0 : sl + 1); if (dn.size() > 24) dn = dn.substr(0, 24) + L"…"; bool sw = (x.rel == R_EXACT || x.rel == R_SAME) && g_r->groups[x.group].dirs.empty();
    bool many = x.sel && g_selCount > 1, dd = !g_r->groups[x.group].dirs.empty(); wstr who = many ? L"고른 " + NumText(g_selCount) + L"개를 " : L"이 파일을 ";  // 체크한 줄이면 체크한 전체에, 아니면 이 파일에만
    int k = Menu(g_wnd, {{L"파일 열기", 0}, {L"탐색기에서 보기", 1}, {L"이름 바꾸기…\tF2", dd ? -1 : 9}, {L">이름·경로 복사", 0}, {L"파일 이름", 8}, {L"전체 경로", 2}, {L"<", 0}, {L"", 0}, {who + L"다른 폴더로 이동…", x.prot ? -1 : 10}, {who + L"다른 폴더로 복사…", 11}, {who + L"탐색기에 붙여넣기용으로 복사\tCtrl+C", 7}, {L"", 0}, {L"이 파일 남기기 (비교 기준 변경)", sw ? 3 : -1}, {L"중복 아님 (다음 검사에서 제외)", x.base >= 0 && !dd ? 4 : -1}, {L">'" + dn + L"' 폴더 전체", 0}, {L"이 폴더의 파일은 모두 남기기", 5}, {L"이 폴더에서 먼저 옮기기", 6}, {L"<", 0}}, p);
    if (k == 0) OpenItem(x.path); if (k == 1) ShowInFolder(x.path); if (k == 10 || k == 11) { auto v = PickedDup(many ? -1 : w.i); SendTo(k == 10 ? OPS_MOVE : OPS_COPY, many ? ConfirmDupOps(std::move(v), k == 10 ? L"이동" : L"복사") : std::move(v)); return; }
    if (k == 2) CopyText(x.path); if (k == 7) { auto v = PickedDup(many ? -1 : w.i); ToFiles(many ? ConfirmDupOps(std::move(v), L"복사") : std::move(v)); } if (k == 8) CopyText(x.name()); if (k == 9) { Rename(n); return; }
    if (k == 3) MakeKeeper(*g_r, w.i);
    if (k == 4) { g_o.ignored.push_back(PairKey(x, g_r->items[x.base])); bool ok = SaveIgnored(); Group& g = g_r->groups[x.group]; bool par = false; for (int i : g.items) if (g_r->items[i].base == w.i) par = true;
        if (par) { x.sel = x.can = false; g_status = L"기억했습니다. 다음 검사부터 이 짝은 묶지 않습니다."; } else { g.items.erase(std::find(g.items.begin(), g.items.end(), w.i)); x.sel = x.can = false; x.group = -1; if (g.items.size() < 2) { for (int i : g.items) g_r->items[i].sel = false; g.items.clear(); } g_status = L"목록에서 빼고 기억했습니다."; } if (!ok) g_status = L"'중복 아님' 기억을 저장하지 못했습니다. 프로그램 폴더에 쓸 수 있는지 확인하세요."; }
    if (k == 5) for (auto& g : g_r->groups) for (int i : g.items) { Item& y = g_r->items[i]; if (LowerW(y.dir()) == low) y.sel = false; }
    if (k == 6) { int c = 0; for (auto& g : g_r->groups) { if (!g.dirs.empty()) continue; std::vector<int> it = g.items; for (int i : it) { Item& y = g_r->items[i]; if (LowerW(y.dir()) != low || y.prot || y.sel) continue; if (y.can) { y.sel = true; ++c; continue; } for (int j : it) { Item& z = g_r->items[j]; if (z.base == i && (z.rel == R_EXACT || z.rel == R_SAME) && z.can && LowerW(z.dir()) != low) { MakeKeeper(*g_r, j); ++c; break; } } } } g_status = NumText(c) + L"개를 이 폴더 쪽에서 옮기도록 바꿨습니다."; }
    if (k >= 3 && k <= 6) { BuildRows(); Recount(); } Redraw();
}
static void About() {
    wchar_t me[32768]; GetModuleFileNameW(nullptr, me, 32768); wstr md = me; md = md.substr(0, md.find_last_of(L'\\')); wstr rd = md + L"\\사용 설명서.html"; if (GetFileAttributesW(rd.c_str()) == INVALID_FILE_ATTRIBUTES) rd = md + L"\\README.txt"; bool has = GetFileAttributesW(rd.c_str()) != INVALID_FILE_ATTRIBUTES;
    wstr s = L"1. 검사할 폴더를 넣습니다. 절대 건드리면 안 되는 폴더는 '보호'로 바꿉니다.\n2. [검사 시작]을 누르면 내용을 읽어 중복을 찾습니다.\n3. 똑같거나 다른 파일에 모두 들어 있는 파일만 자동으로 골라 둡니다. 비슷한 파일은 오른쪽 비교를 보고 직접 고르세요.\n4. [보관 폴더로 옮기기]를 누릅니다. 원하는 폴더로 보내려면 [다른 폴더로]를 누릅니다.\n\n[파일명 일괄 변경]\n폴더나 파일을 넣고, 오른쪽에서 바꿀 방법을 고르면 바뀔 이름이 바로 보입니다. 확인한 뒤 [이름 바꾸기]를 누릅니다.\n\n옮긴 파일과 바꾼 이름은 모두 [되돌리기]로 돌릴 수 있습니다."; if (has) s += L"\n\n그림이 있는 자세한 사용 설명서를 열까요?"; if (Ask(L"사용 설명서", s, has ? MB_YESNO | MB_ICONINFORMATION : MB_ICONINFORMATION) == IDYES) ShellExecuteW(g_wnd, L"open", rd.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
static wstr BuildText() {  // 14  ·  2026-12-24 22:30  ·  8f8aa5b7
    wstr s = BUILD_NO ? std::to_wstring(BUILD_NO) : wstr(L"시험본"); if (BUILD_UTC) { u64 t = ((u64)BUILD_UTC + 11644473600ull) * 10000000ull; s += L"   ·   " + TimeText(t); } if (*BUILD_SHA) s += wstr(L"   ·   ") + BUILD_SHA; return s;
}
// 정보 창. 자리와 글씨 크기는 야문 클린리더·Novel Translator의 정보 창과 같게 맞춤 (480×460)
static INT_PTR CALLBACK InfoProc(HWND d, UINT m, WPARAM w, LPARAM l) {
    static const int IW = 480, IH = 460; switch (m) {
    case WM_INITDIALOG: { SetWindowTextW(d, (wstr(kApp) + L" 정보").c_str()); RECT r = RC(0, 0, S(IW), S(IH)), p; AdjustWindowRectEx(&r, (DWORD)GetWindowLongW(d, GWL_STYLE), FALSE, (DWORD)GetWindowLongW(d, GWL_EXSTYLE)); GetWindowRect(g_wnd, &p); int x = std::max<int>(0, (p.left + p.right - W(r)) / 2), y = std::max<int>(0, (p.top + p.bottom - H(r)) / 2); SetWindowPos(d, nullptr, x, y, W(r), H(r), SWP_NOZORDER);
        MoveWindow(GetDlgItem(d, IDOK), S(IW - 24 - 96), S(IH - 20 - 34), S(96), S(34), FALSE); MoveWindow(GetDlgItem(d, 205), S(28), S(IH - 20 - 34), S(140), S(34), FALSE); return TRUE; }
    case WM_ERASEBKGND: SetWindowLongPtrW(d, DWLP_MSGRESULT, 1); return TRUE;
    case WM_DRAWITEM: { auto* q = (DRAWITEMSTRUCT*)l; bool ok = q->CtlID == IDOK, hit = q->itemState & (ODS_SELECTED | ODS_FOCUS); HDC o = g_dc; G::Graphics* og = g_g; g_dc = q->hDC; { G::Graphics g(q->hDC); g.SetSmoothingMode(G::SmoothingModeAntiAlias); g_g = &g; Fill(q->rcItem, C.paper); RECT r = q->rcItem; RR(r, 6, ok ? C.ac : hit ? C.sel : C.paper, ok ? (hit ? C.ink : C.ac) : hit ? C.ac : C.edge); g.Flush(G::FlushIntentionSync); T(ok ? L"확인" : L"최신 배포본 확인", r, ok ? g_fb : g_f, ok ? C.on : C.ink, DT_CENTER); } g_dc = o; g_g = og; return TRUE; }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC h = BeginPaint(d, &ps), o = g_dc; G::Graphics* og = g_g; RECT c; GetClientRect(d, &c); HDC mem = CreateCompatibleDC(h); HBITMAP bm = CreateCompatibleBitmap(h, W(c), H(c)); HGDIOBJ ob = SelectObject(mem, bm); g_dc = mem; Fill(c, C.paper); Fill(RC(0, 0, W(c), S(118)), C.pane); Fill(RC(0, S(118), W(c), S(119)), C.line);
        HICON ic = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON, S(64), S(64), 0); if (ic) { DrawIconEx(mem, S(28), S(27), ic, S(64), S(64), 0, nullptr, DI_NORMAL); DestroyIcon(ic); }
        HFONT big = CreateFontW(-MulDiv(160, g_dpi, 720), 0, 0, 0, FW_BOLD, 0, 0, 0, HANGUL_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"맑은 고딕"); int x = S(110), e = W(c) - S(20); T(kApp, RC(x, S(28), e, S(62)), big, C.ink); DeleteObject(big); T(L"버전 " + wstr(kVersion) + (BUILD_NO ? L"   ·   빌드 " + std::to_wstring(BUILD_NO) : wstr(L"   ·   시험본")), RC(x, S(63), e, S(85)), g_f, C.sub); T(L"Windows 10 이상  ·  설치 없이 실행", RC(x, S(84), e, S(105)), g_f, C.sub);
        int lx = S(28), rw = W(c) - S(56), y = S(138); y += Lines(L"파일의 내용을 읽어 중복을 찾아 안전하게 정리하고, 여러 파일의 이름을 한꺼번에 바꾸는 프로그램입니다. 정리해 둔 폴더는 보호하고, 옮긴 파일과 바꾼 이름은 되돌릴 수 있습니다.", lx, y, rw, g_f, C.ink) + S(14);
        std::pair<wstr, wstr> row[] = {{L"제작", L"야문 짱  &  Claude  (협동작)"}, {L"버전", kVersion}, {L"빌드", BuildText()}, {L"라이선스", L"무료 프로그램 (MIT)"}}; for (auto& q : row) { T(q.first, RC(lx, y, lx + S(65), y + S(22)), g_f, C.sub); T(q.second, RC(lx + S(65), y, lx + rw, y + S(22)), g_f, C.ink); y += S(22); }
        y += S(8); Fill(RC(lx, y, lx + rw, y + S(1)), C.line); y += S(12); y += Lines(L"이 프로그램은 누구나 무료로 사용할 수 있습니다. 파일을 바로 지우지 않지만, 중요한 파일은 미리 백업해 두시기 바랍니다. 이 프로그램은 있는 그대로 제공되며, 사용으로 인해 생긴 문제에 대해 제작자는 책임지지 않습니다.", lx, y, rw, g_fs, C.sub) + S(10); Lines(L"Copyright © 2026 야문 짱. MIT License.", lx, y, rw, g_fs, C.sub);
        BitBlt(h, 0, 0, W(c), H(c), mem, 0, 0, SRCCOPY); SelectObject(mem, ob); DeleteObject(bm); DeleteDC(mem); g_dc = o; g_g = og; EndPaint(d, &ps); return TRUE; }
    case WM_COMMAND: if (LOWORD(w) == 205) { ShellExecuteW(d, L"open", L"https://github.com/Yamoon-jjang/Yamoon-File-Cleaner/releases/latest", nullptr, nullptr, SW_SHOWNORMAL); return TRUE; } if (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL) { EndDialog(d, 0); return TRUE; } return FALSE;
    } return FALSE;
}
static INT_PTR CALLBACK RuleProc(HWND d, UINT m, WPARAM w, LPARAM) {
    auto get = [&](int id) { wchar_t b[1024]; GetDlgItemTextW(d, id, b, 1024); return wstr(b); };
    auto look = [&] {
        wstr a = get(201), b = get(202), n = get(203), y, s, z; if (!RuleOk(a, y)) s = L"[건너뛸 이름] " + y; else if (!RuleOk(b, y)) s = L"[지울 부분] " + y; EnableWindow(GetDlgItem(d, IDOK), s.empty());
        if (s.empty() && !n.empty()) { if (NameRule(a, n, false, z)) s = L"→ 검사에서 건너뜁니다."; else { size_t p = n.find_last_of(L'.'); wstr st = p == wstr::npos || !p ? n : n.substr(0, p); bool hit = NameRule(b, st, true, z); s = L"→ 검사합니다.\n" + (hit ? L"→ 비교할 때 쓰는 이름: " + (z.empty() ? wstr(L"(모두 지워짐)") : z) : wstr(L"→ 이름에서 지울 부분은 없습니다.")); } } SetDlgItemTextW(d, 106, s.c_str()); };
    switch (m) {
    case WM_INITDIALOG:
        SetWindowTextW(d, L"이름 검사 규칙"); SetDlgItemTextW(d, 101, L"검사 제외할 파일·폴더 이름"); SetDlgItemTextW(d, 102, L"예) 샘플|미리보기   → 이름에 '샘플'이나 '미리보기'가 있으면 검사하지 않음\n예) \\.(srt|nfo)$   → 끝이 .srt 나 .nfo 인 파일은 검사하지 않음"); SetDlgItemTextW(d, 103, L"이름·회차 비교 시 무시할 글자"); SetDlgItemTextW(d, 104, L"예) \\[.*?\\]|@\\S+   → [완결] 이나 @작가명 을 빼고 비교함\n본문이 같은지는 이 규칙과 상관없이 늘 내용으로 가립니다."); SetDlgItemTextW(d, 105, L"파일 이름으로 규칙 테스트 (저장 안 됨)"); SetDlgItemTextW(d, 204, L"모두 비우기"); SetDlgItemTextW(d, IDOK, L"확인"); SetDlgItemTextW(d, IDCANCEL, L"취소");
        SetDlgItemTextW(d, 201, g_o.skipName.c_str()); SetDlgItemTextW(d, 202, g_o.dropName.c_str()); SetDlgItemTextW(d, 203, L"[완결] 하늘 1-44 @작가.txt"); for (int i : {201, 202}) SendDlgItemMessageW(d, i, EM_SETLIMITTEXT, 300, 0); look(); return TRUE;
    case WM_COMMAND: if (HIWORD(w) == EN_CHANGE) { look(); return TRUE; } if (LOWORD(w) == 204) { SetDlgItemTextW(d, 201, L""); SetDlgItemTextW(d, 202, L""); return TRUE; }
        if (LOWORD(w) == IDOK) { if (!IsWindowEnabled(GetDlgItem(d, IDOK))) return TRUE; g_o.skipName = get(201); g_o.dropName = get(202); EndDialog(d, 1); return TRUE; } if (LOWORD(w) == IDCANCEL) { EndDialog(d, 0); return TRUE; }
    } return FALSE;
}
// ---------------------------------------------------------------- 고른 파일을 다른 폴더로 (이동·복사)
static std::vector<FileOp> g_ops;
static bool BusyNow() { KillTimer(g_wnd, 2); if (!g_busy) return false; g_status = L"지금 하는 일이 끝난 뒤에 다시 해 주세요."; Redraw(); return true; }  // 창이 떠 있는 동안 다른 일이 시작됐으면 겹쳐 하지 않음
static void StartOps(std::vector<FileOp> v, int kind) { if (BusyNow()) return; g_opKind = kind; g_ops = std::move(v); g_rep = MoveReport(); g_status = kind == OPS_RENAME ? L"이름을 바꾸는 중입니다." : kind == OPS_MOVE ? L"이동하는 중입니다." : L"복사하는 중입니다."; wstr d = OpsDir(); Start(6, [d] { RunOps(g_ops, g_opKind, d, g_rep, g_p); PostMessageW(g_wnd, WM_APP + 1, 0, 0); }); }
static struct { int kind = 0; std::vector<FileOp> src, go; int how = 0; wstr stop, what, note; } g_send;  // how: 0 한 폴더에, 1 원래 폴더 모양대로, 2 작가별, 3 작품별, 4 작가\작품별
static const wchar_t kNoWho[] = L"작가 모름";
static wstr DriveOf(const wstr& p) { if (p.compare(0, 2, L"\\\\") == 0) return L"네트워크"; wstr d = p.substr(0, 2); CharUpperW(&d[0]); return d; }
static wstr SendPlan(const wstr& dest) {  // 받는 곳이 정해지면 파일마다 갈 자리를 정하고, 무슨 일이 일어나는지 글로 알려 줌
    auto& G = g_send; G.go.clear(); G.stop.clear(); if (dest.empty()) { G.stop = L"받는 곳을 골라 주세요."; return G.stop; } auto pr = SafeFolderProblem(dest); if (!pr.empty()) { G.stop = L"윈도우나 프로그램이 설치된 폴더로는 보낼 수 없습니다."; return G.stop; }
    std::map<wstr, char> used; int same = 0, num = 0; u64 need = 0, all = 0; std::map<wstr, int> cloud; wstr low = LowerW(dest); while (low.size() > 3 && low.back() == L'\\') low.pop_back(); wstr top = dest; while (top.size() > 3 && top.back() == L'\\') top.pop_back(); bool within = false; for (auto& r : g_o.roots) if (r.kind != ROOT_SKIP) { wstr q = LowerW(r.path); if (low == q || low.compare(0, q.size() + 1, q + L"\\") == 0) within = true; }
    std::vector<std::pair<wstr, wstr>> nv; std::map<wstr, int> made; int unknown = 0; if (G.how > 1) { std::vector<wstr> nm; for (auto& s : G.src) nm.push_back(FolderName(s.from)); NovelFolders(nm, nv); } size_t at = 0;
    for (auto& s : G.src) {
        size_t me = at++; FileOp x = s; size_t p = x.from.find_last_of(L'\\'); wstr dir = x.from.substr(0, p), nm = x.from.substr(p + 1), sub; if (G.how > 1) { auto& q = nv[me]; if (G.how != 3) { sub = L"\\" + (q.first.empty() ? wstr(kNoWho) : q.first); unknown += q.first.empty(); } if (G.how != 2 && !q.second.empty()) sub += L"\\" + q.second; } if (G.how == 1) { for (auto& r : g_o.roots) { wstr q = r.path; while (q.size() > 3 && q.back() == L'\\') q.pop_back(); if (LowerW(dir) == LowerW(q) || LowerW(dir).compare(0, q.size() + 1, LowerW(q) + L"\\") == 0) { sub = FolderName(q); if (sub.size() > 1 && sub[1] == L':') sub = sub.substr(0, 1) + L" 드라이브"; sub = L"\\" + sub + dir.substr(q.back() == L'\\' ? q.size() - 1 : q.size()); break; } } }
        wstr to = top + (top.back() == L'\\' && sub.empty() ? L"" : L""); if (to.back() == L'\\') to.pop_back(); to += sub + L"\\" + nm; if (LowerW(to) == LowerW(x.from) || (sub.empty() && LowerW(dir) == low)) { ++same; continue; }
        wstr t = FreePath(to); if (t == to) { size_t d = to.find_last_of(L'.'), s2 = to.find_last_of(L'\\'); if (d == wstr::npos || d <= s2 + 1) d = to.size(); for (int k = 2; used.count(LowerW(t)); ++k) { t = to.substr(0, d) + L" (" + std::to_wstring(k) + L")" + to.substr(d); if (FreePath(t) != t) { used[LowerW(t)] = 1; } } } else { size_t d = to.find_last_of(L'.'), s2 = to.find_last_of(L'\\'); if (d == wstr::npos || d <= s2 + 1) d = to.size(); for (int k = 2; used.count(LowerW(t)) || FreePath(t) != t; ++k) t = to.substr(0, d) + L" (" + std::to_wstring(k) + L")" + to.substr(d); }
        if (t != to) ++num; if (G.how > 1 && !sub.empty()) ++made[sub.substr(1)]; used[LowerW(t)] = 1; x.to = t; all += x.size; if (G.kind == OPS_COPY || DriveOf(x.from) != DriveOf(dest)) need += x.size; if (G.kind == OPS_MOVE) { const wchar_t* c = CloudName(x.from); if (c && !(CloudName(dest + L"\\") && !wcscmp(c, CloudName(dest + L"\\")))) ++cloud[c]; } G.go.push_back(x);
    }
    if (G.go.empty()) { G.stop = L"고른 파일이 모두 이미 그 폴더에 있습니다."; return G.stop; }
    ULARGE_INTEGER fr; wstr dv = dest.compare(0, 2, L"\\\\") == 0 ? dest : dest.substr(0, 3); if (need && GetDiskFreeSpaceExW(dv.c_str(), &fr, nullptr, nullptr) && fr.QuadPart < need + (64ull << 20)) { G.stop = L"받는 곳에 공간이 부족합니다. 필요한 공간 " + SizeText(need) + L", 남은 공간 " + SizeText(fr.QuadPart); return G.stop; }
    wstr o = L"받는 곳에 생기는 것: 파일 " + NumText(G.go.size()) + L"개 (" + SizeText(all) + L")\r\n원래 자리: " + (G.kind == OPS_COPY ? L"그대로 남음" : L"파일이 없어짐 ([되돌리기]로 돌릴 수 있음)"); if (!made.empty()) { o += L"\r\n나누어 넣는 폴더 " + NumText(made.size()) + L"개: "; int k = 0; for (auto& q : made) { if (k == 3) { o += L" …"; break; } o += (k++ ? L", " : L"") + q.first + L" (" + NumText(q.second) + L")"; } } if (unknown) o += L"\r\n작가를 알 수 없는 " + NumText(unknown) + L"개: '" + kNoWho + L"' 폴더에 넣음"; if (num) o += L"\r\n이름이 겹치는 " + NumText(num) + L"개: 덮어쓰지 않고 (2)를 붙임"; if (same) o += L"\r\n이미 그 폴더에 있는 " + NumText(same) + L"개: 건너뜀";
    for (auto& c : cloud) o += L"\r\n주의: " + NumText(c.second) + L"개는 " + c.first + L"에서도 없어집니다."; if (G.kind == OPS_COPY && within) o += L"\r\n참고: 검사하는 폴더 안이라, 다시 검사하면 중복으로 나옵니다."; if (!G.note.empty()) o += L"\r\n" + G.note; return o;
}
static INT_PTR CALLBACK SendProc(HWND d, UINT m, WPARAM w, LPARAM) {
    static wstr dest; auto look = [&] { SetDlgItemTextW(d, 102, SendPlan(dest).c_str()); EnableWindow(GetDlgItem(d, IDOK), g_send.stop.empty()); }; auto fill = [&] { SendDlgItemMessageW(d, 201, CB_RESETCONTENT, 0, 0); for (auto& s : g_dest) SendDlgItemMessageW(d, 201, CB_ADDSTRING, 0, (LPARAM)s.c_str()); if (!dest.empty()) SendDlgItemMessageW(d, 201, CB_SETCURSEL, 0, 0); };
    auto pick = [&] { wstr p = PickFolder(g_send.kind == OPS_COPY ? L"복사해 넣을 폴더" : L"옮겨 넣을 폴더", nullptr, d); if (p.empty()) return; g_dest.erase(std::remove_if(g_dest.begin(), g_dest.end(), [&](const wstr& s) { return LowerW(s) == LowerW(p); }), g_dest.end()); g_dest.insert(g_dest.begin(), p); if (g_dest.size() > 8) g_dest.resize(8); dest = p; fill(); look(); };
    switch (m) {
    case WM_INITDIALOG: { bool cp = g_send.kind == OPS_COPY; int n = (int)g_send.src.size(); u64 b = 0; std::map<wstr, int> from; for (auto& x : g_send.src) { b += x.size; ++from[x.from.substr(0, x.from.find_last_of(L'\\'))]; } SetWindowTextW(d, cp ? L"다른 폴더로 복사" : L"다른 폴더로 이동"); wstr s = (n == 1 ? L"'" + FolderName(g_send.src[0].from) + L"'" : (g_send.what.empty() ? wstr(L"고른 파일 ") : g_send.what) + NumText(n) + L"개") + L" (" + SizeText(b) + L")" + (cp ? L"를 복사합니다." : L"를 이동합니다."); SetDlgItemTextW(d, 101, s.c_str());
        s = L"보내는 곳: "; int k = 0; for (auto& q : from) { if (k == 3) { s += L"\r\n외 " + NumText(from.size() - 3) + L"개 폴더"; break; } if (k++) s += L"\r\n"; s += q.first + (from.size() > 1 ? L"  (" + NumText(q.second) + L"개)" : L""); } SetDlgItemTextW(d, 103, s.c_str()); SetDlgItemTextW(d, 104, L"받는 곳"); SetDlgItemTextW(d, 204, L"폴더 고르기…"); SetDlgItemTextW(d, 105, L"넣는 법"); for (auto t : {L"한 폴더에 모두 넣기", L"원래 폴더 모양대로 나누어 넣기", L"작가별 폴더로 나누어 넣기", L"작품별 폴더로 나누어 넣기", L"작가 폴더 안에 작품 폴더로 나누어 넣기"}) SendDlgItemMessageW(d, 203, CB_ADDSTRING, 0, (LPARAM)t); SetDlgItemTextW(d, IDOK, (NumText(n) + (cp ? L"개 복사" : L"개 이동")).c_str()); SetDlgItemTextW(d, IDCANCEL, L"취소"); SendDlgItemMessageW(d, 203, CB_SETCURSEL, g_send.how, 0);
        g_dest.erase(std::remove_if(g_dest.begin(), g_dest.end(), [](const wstr& s) { return !PathIsDirectoryW(s.c_str()); }), g_dest.end()); dest = g_dest.empty() ? L"" : g_dest[0]; fill(); look(); if (dest.empty()) PostMessageW(d, WM_APP, 0, 0); return TRUE; }
    case WM_APP: pick(); return TRUE;
    case WM_COMMAND: if (LOWORD(w) == 204) pick(); else if (LOWORD(w) == 203) { if (HIWORD(w) == CBN_SELCHANGE) { g_send.how = std::max(0, (int)SendDlgItemMessageW(d, 203, CB_GETCURSEL, 0, 0)); look(); } } else if (LOWORD(w) == 201 && HIWORD(w) == CBN_SELCHANGE) { int k = (int)SendDlgItemMessageW(d, 201, CB_GETCURSEL, 0, 0); if (k >= 0 && k < (int)g_dest.size()) { dest = g_dest[k]; look(); } } else if (LOWORD(w) == IDCANCEL) EndDialog(d, 0);
        else if (LOWORD(w) == IDOK && IsWindowEnabled(GetDlgItem(d, IDOK))) { SendPlan(dest); if (!g_send.stop.empty()) { look(); return TRUE; } g_dest.erase(std::remove(g_dest.begin(), g_dest.end(), dest), g_dest.end()); g_dest.insert(g_dest.begin(), dest); EndDialog(d, 1); } return TRUE;
    } return FALSE;
}
static void SendTo(int kind, std::vector<FileOp> src) { if (src.empty() || BusyNow() || !DupCurrent()) return; g_send.kind = kind; g_send.src = std::move(src); if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(202), g_wnd, SendProc, 0) != 1) { SaveSettings(); return; } SaveSettings(); StartOps(g_send.go, kind); }
static std::vector<FileOp> PickedDup(int one) { std::vector<FileOp> v; if (!g_r) return v; auto put = [&](int i) { const Item& x = g_r->items[i]; FileOp o; o.from = x.path; o.size = x.size; o.mtime = x.mtime; o.idx = i; v.push_back(o); }; if (one >= 0) put(one); else for (auto& g : g_r->groups) for (int i : g.items) if (g_r->items[i].sel && !g_r->items[i].prot) put(i); return v; }
static std::vector<FileOp> KeptDup() { std::vector<FileOp> v; std::map<int, char> seen; for (auto& w : g_rows) if (w.t == RT_HEAD && !seen[w.g]) { seen[w.g] = 1; for (int i : g_r->groups[w.g].items) if (!g_r->items[i].sel && DupSelect::In(g_dupDisplay,i)) { const Item& x = g_r->items[i]; FileOp o; o.from = x.path; o.size = x.size; o.mtime = x.mtime; o.idx = i; v.push_back(o); } } return v; }
static std::vector<FileOp> PickedName(int one = -1) { std::vector<FileOp> v; for (int i = 0; i < (int)g_nf.size(); ++i) { auto& f = g_nf[i]; if (f.isDir || (one >= 0 ? i != one : !f.on)) continue; FileOp o; o.from = f.path(); o.size = f.size; o.mtime = f.mtime; o.idx = i; v.push_back(o); } return v; }
static bool ToFiles(const std::vector<FileOp>& v) { if (v.empty()) return false; DROPFILES d = {}; d.pFiles = sizeof d; d.fWide = TRUE; std::string b((char*)&d, sizeof d); for (auto& x : v) b.append((const char*)x.from.c_str(), (x.from.size() + 1) * 2); b.append(2, 0); bool ok = ToClip(CF_HDROP, b.data(), b.size()); g_status = ok ? (v.size() == 1 ? L"파일을 복사했습니다. 탐색기에서 붙여넣기(Ctrl+V)하세요: " + FolderName(v[0].from) : L"파일 " + NumText(v.size()) + L"개를 복사했습니다. 탐색기에서 붙여넣기(Ctrl+V)하세요.") : L"복사하지 못했습니다. 잠시 뒤 다시 해 주세요."; return ok; }
static bool CanNew() { bool p = false, c = false; for (auto& r : g_o.roots) { p |= r.kind == ROOT_PROTECT; c |= r.kind == 0; } return !g_mode && g_cmp.empty() && p && c; }
static void SendNew() {  // 보호 폴더에 같거나 닮은 것이 없는 파일만 모아 보호 폴더로. 애매한 것은 빼고 개수를 알려 줌
    if (g_busy || !CanNew() || !DupCurrent()) return; if (!g_r || !g_live || g_r->partial || PastFile(g_resRoots) != PastFile(g_o.roots)) { if (Ask(L"먼저 다시 검사해야 합니다.", L"새 파일을 가려내려면 지금 폴더에 있는 모든 파일을 비교한 결과가 필요합니다. 지난 결과나 멈춘 결과, 검사한 뒤 폴더를 바꾼 결과로는 할 수 없습니다.\n\n지금 검사할까요? 끝나면 이 메뉴를 다시 누르세요.", MB_YESNO | MB_ICONINFORMATION) == IDYES) DoScan(); return; }
    HCURSOR oc = SetCursor(LoadCursorW(nullptr, IDC_WAIT)); std::vector<char> hp(g_r->groups.size() + 1, 0); for (auto& x : g_r->items) if (x.prot && x.group >= 0) hp[x.group] = 1; std::vector<FileOp> v; int alike = 0, dup = 0, etc = 0; auto& it = g_r->items;
    for (int i = 0; i < (int)it.size(); ++i) { const Item& x = it[i]; if (x.prot || GetFileAttributesW(LongPath(x.path).c_str()) == INVALID_FILE_ATTRIBUTES) continue; if (x.sel) { ++dup; continue; } if (x.group >= 0 && hp[x.group]) { ++alike; continue; } if (x.cat == C_ETC) { ++etc; continue; } FileOp o; o.from = x.path; o.size = x.size; o.mtime = x.mtime; o.idx = i; v.push_back(o); } SetCursor(oc);
    wstr n; if (dup) n += L"\r\n뺀 것: 체크된 중복 " + NumText(dup) + L"개"; if (alike) n += L"\r\n뺀 것: 보호 폴더의 파일과 닮았거나 겹치는 " + NumText(alike) + L"개 (목록에서 직접 확인)"; if (etc) n += L"\r\n뺀 것: '그 외' 종류 " + NumText(etc) + L"개 (프로그램이 쓰는 파일일 수 있음)"; if (!n.empty()) n.erase(0, 2);
    for (auto& r : g_o.roots) if (r.kind == 0 && r.path.size() <= 3) { n += wstr(n.empty() ? L"" : L"\r\n") + L"주의: 드라이브 전체에서 모은 파일입니다. 보내는 곳을 꼭 확인하세요."; break; }
    n += wstr(n.empty() ? L"" : L"\r\n") + L"참고: 찾을 파일과 옵션의 크기에서 뺀 파일은 들어 있지 않습니다.";
    if (v.empty()) { Ask(L"옮길 새 파일이 없습니다.", n.empty() ? wstr(L"다른 폴더의 파일이 모두 보호 폴더에 있습니다.") : n, MB_ICONINFORMATION); return; }
    for (size_t i = g_o.roots.size(); i-- > 0;) if (g_o.roots[i].kind == ROOT_PROTECT) { wstr p = g_o.roots[i].path; g_dest.erase(std::remove_if(g_dest.begin(), g_dest.end(), [&](const wstr& s) { return LowerW(s) == LowerW(p); }), g_dest.end()); g_dest.insert(g_dest.begin(), p); } if (g_dest.size() > 8) g_dest.resize(8);
    g_send.what = L"보호 폴더에 없는 새 파일 "; g_send.note = n; SendTo(OPS_MOVE, v); g_send.what.clear(); g_send.note.clear();
}
static std::vector<FileOp> ConfirmNameOps(std::vector<FileOp> v, const wchar_t* act) {
    std::vector<char> scope(g_nf.size(),0); for (int i : g_nv) scope[i] = 1;
    auto visible = [&](const FileOp& o) { return o.idx >= 0 && (size_t)o.idx < scope.size() && scope[o.idx]; };
    int cur = 0; for (const auto& o : v) cur += visible(o);
    int k = ConfirmDupScope((int)v.size(), cur, act); if (!k) return {};
    if (k == 2) v.erase(std::remove_if(v.begin(),v.end(),[&](const FileOp& o){return !visible(o);}),v.end());
    return v;
}
static void SendMenu(const RECT& r) {  // 아랫줄 [다른 폴더로]
    if (g_mode) { auto v = PickedName(); wstr n = NumText(v.size()); if (v.empty()) { g_status = g_nfold ? L"폴더 이름을 바꾸는 동안에는 쓸 수 없습니다." : L"먼저 파일을 고르세요."; Redraw(); return; } int k = DropMenu({{L"고른 " + n + L"개를 다른 폴더로 이동…", 1}, {L"고른 " + n + L"개를 다른 폴더로 복사…", 2}, {L"작가별·작품별 폴더로 나누어 이동…", 6}, {L"", 0}, {L"고른 " + n + L"개를 탐색기에 붙여넣기용으로 복사", 3}}, r); if (k < 0) return; v = ConfirmNameOps(std::move(v), k == 1 || k == 6 ? L"이동" : L"복사"); if (v.empty()) return; if (k == 6) { g_send.how = 4; SendTo(OPS_MOVE, v); return; } if (k == 1 || k == 2) SendTo(k == 1 ? OPS_MOVE : OPS_COPY, v); if (k == 3) { ToFiles(v); Redraw(); } return; }
    auto v = PickedDup(-1); auto kp = KeptDup(); wstr n = NumText(v.size()); int on = v.empty() ? -1 : 0; int k = DropMenu({{L"고른 " + n + L"개를 다른 폴더로 이동…", on ? -1 : 1}, {L"고른 " + n + L"개를 다른 폴더로 복사…", on ? -1 : 2}, {L"고른 " + n + L"개를 탐색기에 붙여넣기용으로 복사", on ? -1 : 3}, {L"", 0}, {L"표시된 결과에서 남길 파일 " + NumText(kp.size()) + L"개를 다른 폴더로 복사…", kp.empty() ? -1 : 4}, {CanNew() ? L"보호 폴더에 없는 새 파일만 보호 폴더로 이동…" : L"새 파일만 모으기 (먼저 한 폴더를 '보호'로 두세요)", CanNew() ? 5 : -1}}, r); if (k == 5) { SendNew(); return; }
    if (k == 1 || k == 2) SendTo(k == 1 ? OPS_MOVE : OPS_COPY, ConfirmDupOps(std::move(v), k == 1 ? L"이동" : L"복사")); if (k == 3) { ToFiles(ConfirmDupOps(std::move(v), L"복사")); Redraw(); } if (k == 4) SendTo(OPS_COPY, kp);
}

// ---------------------------------------------------------------- 파일명 일괄 변경: 동작
static std::vector<NameFile> g_newNf; static DirNames g_newNd; static ListReport g_newRep; static bool g_newOk;
static void BuildNames(bool keep = true) {
    int cur = keep && g_ncur >= 0 && g_ncur < (int)g_nv.size() ? g_nv[g_ncur] : -1; g_nv.clear(); g_ncur = -1; wstr f = LowerN(g_nfilter); wstr rp; if (g_nroot >= 0 && g_nroot < (int)g_o.roots.size()) { rp = LowerW(g_o.roots[g_nroot].path); if (rp.back() != L'\\') rp += L'\\'; }
    for (int i = 0; i < (int)g_nf.size(); ++i) { auto& x = g_nf[i]; if (g_ntab == 1 && x.st != NS_CHANGE && x.st != NS_NUMBER) continue; if (g_ntab == 2 && x.st != NS_BAD && x.st != NS_NUMBER) continue; if (g_ntab == 3 && !x.on) continue; if (g_ntab == 4 && x.on) continue; if (!rp.empty() && (LowerW(x.dir) + L"\\").compare(0, rp.size(), rp)) continue; if (!f.empty() && LowerN(x.name).find(f) == wstr::npos && LowerN(x.out).find(f) == wstr::npos && LowerN(x.dir).find(f) == wstr::npos) continue; if (i == cur) g_ncur = (int)g_nv.size(); g_nv.push_back(i); }
    if (g_nv.empty() && g_ntab >= 3 && g_nfilter.empty() && g_nroot < 0) { g_ntab = 0; BuildNames(false); }
}
static void CountNames() { g_nChg = g_nChk = g_nOn = 0; for (auto& x : g_nf) { g_nOn += x.on; g_nChg += x.st == NS_CHANGE || x.st == NS_NUMBER; g_nChk += x.st == NS_BAD || x.st == NS_NUMBER; } }
static bool g_seek = false;  // 방법을 고르거나 고친 뒤, 바뀌는 줄이 화면에 없으면 첫 바뀌는 줄로 옮김
static void PlanNames() {  // 바뀔 이름을 다시 계산
    if (g_busy) { SetTimer(g_wnd, 2, 100, nullptr); return; } int need = NeedMeta(g_st) & ~g_metaHave; if (need && !g_nf.empty()) { int m = need | g_metaHave; Start(8, [m] { LoadMeta(g_nf, m, g_p); PostMessageW(g_wnd, WM_APP + 1, (WPARAM)m, 0); }); return; }
    if (g_st.empty() && g_advTmp) g_adv = g_advTmp = false;  // 기본에서 잠시 펼친 고급은 비우면 기본으로
    MakeNames(g_nf, g_st, g_nd, g_nclash); CountNames(); BuildNames(); { int ask = 0; for (auto& x : g_nf) ask += x.st == NS_BAD && x.msg.compare(0, 11, L"어느 쪽이 작가인지 ") == 0; static bool told = false; if (ask) g_status = L"작가를 알 수 없는 파일 " + NumText(ask) + L"개는 그대로 둡니다. 그 줄에서 오른쪽 단추를 눌러 작가를 고를 수 있습니다."; else if (told && !g_st.empty()) g_status = L"왼쪽에서 바뀔 이름을 확인하세요. 맞으면 [이름 바꾸기]를 누릅니다."; told = ask > 0; } if (g_seek && g_nChg) { int& t = TopR(); int first = -1; bool seen = false; for (int i = 0; i < (int)g_nv.size() && !seen; ++i) if (g_nf[g_nv[i]].st == NS_CHANGE || g_nf[g_nv[i]].st == NS_NUMBER) { if (first < 0) first = i; seen = i >= t && i < t + g_page; if (i >= t + g_page) break; } if (!seen && first >= 0) t = std::max(0, first - 2); } g_seek = false; Redraw();
}
static void PlanSoon() { SetTimer(g_wnd, 2, g_nf.size() > 20000 ? 400 : 120, nullptr); }
static void SortNames() {
    int k = g_nsort; if (k < 5) std::stable_sort(g_nf.begin(), g_nf.end(), [&](const NameFile& p, const NameFile& q) { const NameFile &a = g_nflip ? q : p, &b = g_nflip ? p : q; int c = 0; auto ext = [](const wstr& n) { size_t d = n.find_last_of(L'.'); return d == wstr::npos ? wstr() : LowerW(n.substr(d + 1)); };
        if (k == 0) c = StrCmpLogicalW(a.dir.c_str(), b.dir.c_str()); else if (k == 2) c = StrCmpW(ext(a.name).c_str(), ext(b.name).c_str()); else if (k == 3) c = a.size > b.size ? -1 : a.size < b.size; else if (k == 4) c = a.mtime < b.mtime ? -1 : a.mtime > b.mtime; if (!c) c = StrCmpLogicalW(a.name.c_str(), b.name.c_str()); return c < 0; });
}
static void LoadNames() {
    if (g_busy) return; g_inAt = -1; g_ndirty = false; Options o = g_o; o.files = g_nonly; bool dirs = g_nfold && g_nonly.empty(); g_newNf.clear(); g_newNd.clear(); g_newRep = ListReport(); bool any = !o.files.empty(); for (auto& r : o.roots) any |= r.kind != ROOT_SKIP; if (!any) { g_nf.clear(); g_nd.clear(); g_nv.clear(); g_ncur = -1; g_metaHave = 0; CountNames(); g_status = L"이름을 바꿀 폴더나 파일을 넣으세요."; Redraw(); return; }
    Start(5, [o, dirs] { g_newOk = ListNames(o, dirs, g_newNf, g_newNd, g_newRep, g_p); PostMessageW(g_wnd, WM_APP + 1, 0, 0); });
}
static void NamesLoaded() {
    if (!g_newOk) { g_ndirty = true; g_status = L"목록 만들기를 멈췄습니다. F5를 누르면 다시 합니다."; return; } std::map<wstr, char> off; for (auto& x : g_nf) if (!x.on) off[LowerW(x.path())] = 1; g_nf = std::move(g_newNf); g_nd = std::move(g_newNd); g_newNf.clear(); g_newNd.clear(); g_metaHave = 0; if (!off.empty()) for (auto& x : g_nf) if (off.count(LowerW(x.path()))) x.on = false; g_nProt = g_newRep.prot; SortNames(); TopR() = 0; g_ncur = -1;
    g_status = (g_nfold ? L"폴더 " : L"파일 ") + NumText(g_nf.size()) + L"개" + (g_nProt ? L" · 보호한 폴더의 " + NumText(g_nProt) + L"개는 뺐습니다" : L"") + (g_newRep.errors.empty() ? L"" : L" · 읽지 못한 폴더 " + NumText(g_newRep.errors.size()) + L"개") + (g_st.empty() ? L" · 오른쪽에서 바꿀 방법을 고르세요" : L""); PlanNames();
}
static void SetMode(int m) {
    if (m == g_mode || g_busy) return; g_inAt = -1; g_mode = m; g_hint.clear(); g_edLock = true; SetWindowTextW(g_find, m ? g_nfilter.c_str() : g_filter.c_str()); g_edLock = false;
    if (m) { if (g_nonly.empty() && g_o.roots.empty() && !g_cmp.empty()) { g_nonly = g_cmp; g_ndirty = true; } if (g_ndirty || g_nf.empty()) LoadNames(); else g_status = L"파일 " + NumText(g_nf.size()) + L"개"; } else { g_status = g_r ? L"검사 결과로 돌아왔습니다." : L"폴더를 넣고 [검사 시작]을 누르세요."; if (g_r) BuildRows(); Refresh(); } Redraw();
}
static void EdRefresh() { ++g_edEpoch; }
static void AddSteps(const std::vector<Step>& v, int open) { if (!g_adv) { g_st.clear(); open = std::max(0, open); } int b = (int)g_st.size(); g_st.insert(g_st.end(), v.begin(), v.end()); g_stOpen = open < 0 ? -1 : b + open; g_stMore = false; g_stTop = 0; EdRefresh(); if (g_ntab == 2) g_ntab = 0; g_seek = true; if (!g_nf.empty()) g_status = L"왼쪽에서 바뀔 이름을 확인하세요. 맞으면 [이름 바꾸기]를 누릅니다."; PlanNames(); Redraw(); if (g_stOpen > 2) g_stTop = 1 << 20;
    if (g_stOpen >= 0 && !g_busy) { UpdateWindow(g_wnd); Ed* f = nullptr; for (auto& e : g_ed) if (e.used && e.step == g_stOpen && (e.kind == FT || e.kind == FM || e.kind == FN) && IsWindowVisible(e.h) && (!f || e.r.top < f->r.top)) f = &e; if (f) { SetFocus(f->h); int n = GetWindowTextLengthW(f->h); SendMessageW(f->h, EM_SETSEL, n, n); } }  // 바로 적을 수 있게
}
static void Quick(int k) {
    auto S1 = [](int op, std::initializer_list<int> n = {}, const wchar_t* a = nullptr, const wchar_t* b = nullptr) { Step s = NewStep(op); int i = 0; for (int x : n) s.n[i++] = x; if (a) s.t[0] = a; if (b) s.t[1] = b; return s; }; std::vector<Step> v; int open = 0;
    switch (k == 1 ? 98 : k == 2 ? 99 : k > 2 ? k - 2 : 0) {
    case 0: v = NovelSteps(); open = -1; break; case 98: { Step s = NewStep(OP_NOVEL); s.condK = CK_EXT; s.condT = kNovelExt; v = {s}; break; } case 99: { Step s = NewStep(OP_TAIL); s.condK = CK_EXT; s.condT = kNovelExt; v = {s}; break; }
    case 1: v = {NewStep(OP_REPLACE)}; break; case 2: v = {S1(OP_REMOVE, {RM_FRONT, 1})}; break; case 3: v = {NewStep(OP_INSERT)}; break; case 4: v = {NewStep(OP_NUMBER)}; break; case 5: v = {NewStep(OP_PAD)}; break;
    case 6: { Step s = S1(OP_TEMPLATE, {}, L"{찍은날} {번호:3}"); s.condK = CK_EXT; s.condT = L"jpg, jpeg, png, webp, heic, mp4, mov"; v = {s}; break; }
    case 7: v = {NewStep(OP_MATCH)}; break; case 8: v = {S1(OP_REMOVE, {RM_COPY}), S1(OP_REMOVE, {RM_BRACKET, 5})}; open = -1; break; case 9: v = {NewStep(OP_FIX)}; break; case 10: v = {NewStep(OP_LIST)}; break;
    } g_job = kQuick[k].name; AddSteps(v, open);
}
static wstr StepFile() { return g_exeDir + L"\\YamoonFileCleaner_이름조합.txt"; }
struct Saved { wstr name; std::vector<Step> v; }; static const wchar_t kLastSet[] = L"지난번에 쓴 조합";
static std::vector<Saved> LoadSaved() { std::vector<Saved> r; FILE* f = _wfopen(StepFile().c_str(), L"rb"); if (!f) return r; std::string b; char q[4096]; size_t n; while ((n = fread(q, 1, sizeof q, f)) > 0) b.append(q, n); fclose(f); if (b.compare(0, 3, "\xEF\xBB\xBF") == 0) b.erase(0, 3); size_t i = 0; while (i < b.size()) { size_t e = b.find('\n', i); if (e == std::string::npos) e = b.size(); std::string l = b.substr(i, e - i); i = e + 1; while (!l.empty() && l.back() == '\r') l.pop_back(); if (l.size() > 2 && l[0] == '[' && l.back() == ']') { int z = MultiByteToWideChar(CP_UTF8, 0, l.data() + 1, (int)l.size() - 2, nullptr, 0); Saved s; s.name.resize(z); MultiByteToWideChar(CP_UTF8, 0, l.data() + 1, (int)l.size() - 2, &s.name[0], z); r.push_back(s); } else { Step s; if (!r.empty() && UnpackStep(l, s)) r.back().v.push_back(s); } } return r; }
static bool StoreSaved(const std::vector<Saved>& v) { std::string b = "\xEF\xBB\xBF"; for (auto& s : v) { int z = WideCharToMultiByte(CP_UTF8, 0, s.name.data(), (int)s.name.size(), nullptr, 0, nullptr, nullptr); std::string n(z, 0); WideCharToMultiByte(CP_UTF8, 0, s.name.data(), (int)s.name.size(), &n[0], z, nullptr, nullptr); b += "[" + n + "]\r\n"; for (auto& t : s.v) b += PackStep(t) + "\r\n"; } FILE* f = _wfopen(StepFile().c_str(), L"wb"); if (!f) return false; bool ok = fwrite(b.data(), 1, b.size(), f) == b.size(); return fclose(f) == 0 && ok; }
static void KeepSet(const wstr& name, std::vector<Step> v) { for (auto& s : v) if (s.op == OP_LIST && name == kLastSet) s.t[0].clear(); auto a = LoadSaved(); a.erase(std::remove_if(a.begin(), a.end(), [&](const Saved& s) { return s.name == name; }), a.end()); if (name == kLastSet) a.insert(a.begin(), {name, v}); else a.push_back({name, v}); if (!StoreSaved(a)) g_status = L"조합을 저장하지 못했습니다. 프로그램 폴더에 쓸 수 있는지 확인하세요."; }
static wstr g_ask, g_askTitle, g_askText;
static INT_PTR CALLBACK AskProc(HWND d, UINT m, WPARAM w, LPARAM) { if (m == WM_INITDIALOG) { SetWindowTextW(d, g_askTitle.c_str()); SetDlgItemTextW(d, 101, g_askText.c_str()); SetDlgItemTextW(d, 201, g_ask.c_str()); SetDlgItemTextW(d, IDOK, L"저장"); SetDlgItemTextW(d, IDCANCEL, L"취소"); SendDlgItemMessageW(d, 201, EM_SETLIMITTEXT, 60, 0); return TRUE; } if (m != WM_COMMAND) return FALSE; if (LOWORD(w) == IDCANCEL) EndDialog(d, 0); if (LOWORD(w) == IDOK) { wchar_t b[100]; GetDlgItemTextW(d, 201, b, 100); g_ask = b; for (auto& c : g_ask) if (c < 32 || c == L'[' || c == L']') c = L' '; while (!g_ask.empty() && g_ask.back() == L' ') g_ask.pop_back(); while (!g_ask.empty() && g_ask[0] == L' ') g_ask.erase(0, 1); if (!g_ask.empty()) EndDialog(d, 1); } return TRUE; }
static void SavedMenu(const RECT& r) {
    auto a = LoadSaved(); std::vector<std::pair<wstr, int>> m; for (int i = 0; i < (int)a.size(); ++i) if (!a[i].v.empty()) m.push_back({(a[i].name == kLastSet ? wstr(L"지난 작업") : a[i].name) + L"  (" + std::to_wstring(a[i].v.size()) + L"단계)", i}); if (m.empty()) m.push_back({L"저장한 작업이 없습니다", -1}); m.push_back({L"", 0}); m.push_back({L"현재 작업 저장…", g_st.empty() ? -1 : 1000}); bool any = false; for (auto& s : a) any |= s.name != kLastSet; if (any) { m.push_back({L">저장한 작업 삭제", 0}); for (int i = 0; i < (int)a.size(); ++i) if (a[i].name != kLastSet) m.push_back({a[i].name, 2000 + i}); m.push_back({L"<", 0}); }
    int k = DropMenu(m, r); if (k < 0) return; if (k < 1000) { g_st.clear(); g_job = a[k].name; AddSteps(a[k].v, a[k].v.size() == 1 ? 0 : -1); g_status = L"'" + a[k].name + L"' 조합을 불러왔습니다."; } else if (k == 1000) { g_ask = L""; g_askTitle = L"작업 설정 저장"; g_askText = L"저장할 작업의 이름을 입력하세요."; if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(201), g_wnd, AskProc, 0) == 1) { g_status = L"'" + g_ask + L"' 조합을 저장했습니다."; KeepSet(g_ask, g_st); } } else { wstr n = a[k - 2000].name; a.erase(a.begin() + (k - 2000)); StoreSaved(a); g_status = L"'" + n + L"' 조합을 지웠습니다."; } Redraw();
}
static void StepMenu(const RECT& r) {  // 갈래별로 모아, 처음에는 여섯 줄만 보이게
    std::vector<std::pair<wstr, int>> m; auto grp = [&](const wchar_t* n, std::initializer_list<int> v) { m.push_back({wstr(L">") + n, 0}); for (int o : v) m.push_back({kUIOpName[o], o}); m.push_back({L"<", 0}); };
    m.push_back({L"글자 바꾸기", OP_REPLACE}); m.push_back({L"글자 지우기", OP_REMOVE}); m.push_back({L"글자 추가", OP_INSERT}); m.push_back({L"번호 붙이기", OP_NUMBER}); m.push_back({L"", 0}); grp(L"글자 편집", {OP_TIDY, OP_CASE, OP_SHIFT, OP_SPLIT}); grp(L"번호·회차·날짜", {OP_PAD, OP_EPISODE, OP_TAIL, OP_DATE}); grp(L"이름 만들기", {OP_NOVEL, OP_TEMPLATE, OP_LIST, OP_MATCH}); grp(L"오류 수정", {OP_FIX, OP_EXT}); m.push_back({L"", 0}); m.push_back({L"정규식", OP_REGEX});
    int k = DropMenu(m, r); if (k < 0) return; if (!g_adv) { g_adv = g_advTmp = true; }  // 기본에서 더하면 단계 목록으로 펼치고, 작업 목록으로 돌아가면 다시 기본
    g_job.clear(); AddSteps({NewStep(k)}, 0); if (g_st.size() > 1 && !g_nf.empty()) g_status = L"위에서부터 차례로 적용됩니다. 왼쪽에서 바뀔 이름을 확인하세요.";
}
static void TokenMenu(const RECT& r, int step, int idx, int quick) {  // quick 0~3: 바로 넣는 단추, 4: 모두 보기
    static const wchar_t* const t[] = {L"{번호:3}", L"{이름}", L"{처음이름}", L"{폴더}", L"{윗폴더}", L"{찍은날}", L"{수정한날}", L"{만든날}", L"{오늘}", L"{수정한날:YYYYMMDD}", L"{수정한날:YYYY-MM-DD hhmmss}", L"{가로}x{세로}", L"{크기}", L"{가수}", L"{곡명}", L"{앨범}", L"{트랙}", L"{확장자}", L"{카메라}", L"{무작위:6}", L"{낱말:1}", L"{낱말:-1}", L"{전체}", L"{번역}", L"{작가}", L"{작품}", L"{권수}", L"{완결}", L"{장르}", L"{그밖}"}; static const int qk[] = {0, 1, 3, 5};
    int k = g_st[step].op == OP_NOVEL ? 23 + std::min(quick, 6) : quick < 4 ? qk[quick] : DropMenu({{L"번호 (001부터)", 0}, {L"지금 이름", 1}, {L"폴더 이름", 3}, {L"윗폴더 이름", 4}, {L"", 0}, {L">날짜", 0}, {L"사진·영상을 찍은 날", 5}, {L"수정한 날", 6}, {L"만든 날", 7}, {L"오늘", 8}, {L"", 0}, {L"수정한 날 (20261224 모양)", 9}, {L"수정한 날과 시각", 10}, {L"<", 0}, {L">사진·음악 정보", 0}, {L"사진 크기 (가로x세로)", 11}, {L"카메라", 18}, {L"가수", 13}, {L"곡명", 14}, {L"앨범", 15}, {L"트랙 번호", 16}, {L"<", 0}, {L">그 밖", 0}, {L"바꾸기 전 처음 이름", 2}, {L"이름의 첫 낱말", 20}, {L"이름의 마지막 낱말", 21}, {L"목록의 전체 개수", 22}, {L"파일 크기", 12}, {L"확장자", 17}, {L"무작위 글자 여섯 자", 19}, {L"<", 0}}, r); if (k < 0) return;
    for (auto& e : g_ed) if (e.step == step && e.kind == FT && e.idx == idx && IsWindowVisible(e.h)) { SetFocus(e.h); SendMessageW(e.h, EM_REPLACESEL, TRUE, (LPARAM)t[k]); return; } g_st[step].t[idx] += t[k]; EdRefresh(); PlanSoon(); Redraw();
}
static wstr ReadText(const wstr& p) { HANDLE h = CreateFileW(LongPath(p).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return L""; std::string b(8 << 20, 0); DWORD n = 0; ReadFile(h, &b[0], (DWORD)b.size(), &n, nullptr); CloseHandle(h); b.resize(n); if (b.size() > 1 && (BYTE)b[0] == 0xFF && (BYTE)b[1] == 0xFE) return wstr((const wchar_t*)(b.data() + 2), (b.size() - 2) / 2); if (b.compare(0, 3, "\xEF\xBB\xBF") == 0) b.erase(0, 3); for (UINT cp : {(UINT)CP_UTF8, 949u}) { int z = MultiByteToWideChar(cp, cp == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0, b.data(), (int)b.size(), nullptr, 0); if (z > 0) { wstr w(z, 0); MultiByteToWideChar(cp, 0, b.data(), (int)b.size(), &w[0], z); return w; } } return L""; }
static wstr FromCsv(const wstr& t, bool& pair) {  // 따옴표와 쉼표를 풀고, 앱이 저장한 목록(지금 이름, 바뀔 이름, …)이면 두 칸을, 아니면 첫 칸만 씀
    std::vector<std::vector<wstr>> r(1); wstr c; bool q = false; for (size_t i = 0; i < t.size(); ++i) { wchar_t ch = t[i]; if (q) { if (ch == L'"') { if (i + 1 < t.size() && t[i + 1] == L'"') { c += ch; ++i; } else q = false; } else c += ch; } else if (ch == L'"') q = true; else if (ch == L',' || ch == L'\n') { r.back().push_back(c); c.clear(); if (ch == L'\n') r.emplace_back(); } else if (ch != L'\r') c += ch; } if (!c.empty() || !r.back().empty()) r.back().push_back(c);
    pair = r[0].size() > 1 && r[0][0] == L"지금 이름" && r[0][1] == L"바뀔 이름"; auto un = [](wstr s) { return s.size() > 1 && s[0] == L'\'' && wcschr(L"=+-@", s[1]) ? s.substr(1) : s; }; wstr o; for (size_t i = pair ? 1 : 0; i < r.size(); ++i) { if (r[i].empty()) continue; o += un(r[i][0]); if (pair) o += L"\t" + (r[i].size() > 1 ? un(r[i][1]) : wstr()); o += L"\n"; } return o;
}
static wstr PickFile(const wchar_t* title, const wchar_t* filter, std::vector<wstr>* many = nullptr) { std::vector<wchar_t> b(1 << 18); OPENFILENAMEW f = {}; f.lStructSize = sizeof f; f.hwndOwner = g_wnd; f.lpstrTitle = title; f.lpstrFilter = filter; f.lpstrFile = &b[0]; f.nMaxFile = (DWORD)b.size(); f.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | (many ? OFN_ALLOWMULTISELECT : 0); if (!GetOpenFileNameW(&f)) return L""; wstr d = &b[0]; if (!many) return d; const wchar_t* q = &b[0] + d.size() + 1; if (!*q) many->push_back(d); else for (; *q; q += wcslen(q) + 1) many->push_back(d + (d.back() == L'\\' ? L"" : L"\\") + q); return d; }
static void FieldClick(const Hit& h) {
    if (g_stOpen < 0 || g_stOpen >= (int)g_st.size()) return; Step& s = g_st[g_stOpen]; auto v = Fields(s); auto menu = [&](const std::vector<const wchar_t*>& o, int now) { std::vector<std::pair<wstr, int>> m; int i = 0; for (auto x : o) m.push_back({x, i++}); return DropMenu(m, h.r, now); }; int k;
    if (h.id == H_FMORE) {
        if (s.scope != NewStep(s.op).scope || s.condK) {
            if (Ask(L"이 작업의 범위와 조건을 초기화할까요?", L"설정한 변경 범위와 적용 조건을 기본값으로 되돌립니다. 아직 파일 이름은 바뀌지 않습니다.", MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2) != IDOK) return;
            s.scope = NewStep(s.op).scope; s.condK = CK_NONE; g_stMore = false;
        } else g_stMore = !g_stMore;
    }
    else if (h.id == H_FSCOPE) { k = menu({L"이름만", L"확장자만", L"확장자까지"}, s.scope); if (k >= 0) s.scope = k; }
    else if (h.id == H_FCOND) { k = menu({L"모든 파일", L"이 글자가 든 파일만", L"이 글자가 없는 파일만", L"이 확장자만", L"이 크기 이상만", L"이 날짜 이후만"}, s.condK); if (k >= 0 && k != s.condK) { if (!(k <= 2 && s.condK <= 2)) s.condT.clear(); s.condK = k; EdRefresh(); } }
    else if (h.id == H_FX) { if (h.arg % 100 < (int)v.size()) TokenMenu(h.r, g_stOpen, v[h.arg % 100].idx, h.arg / 100); return; }
    else if (h.arg >= (int)v.size()) return;
    else if (h.id == H_FC) { auto& f = v[h.arg]; bool easy = !g_adv && f.idx == 0 && (s.op == OP_REMOVE || s.op == OP_INSERT); if (easy) { std::vector<std::pair<wstr, int>> m; std::vector<int> q = s.op == OP_INSERT ? std::vector<int>{0, 1} : std::vector<int>{RM_FRONT, RM_BACK, RM_BRACKET, RM_TEXT, RM_COPY, RM_BEFORE, RM_AFTER}; for (int o : q) m.push_back({f.opt[o], o}); k = DropMenu(m, h.r, s.n[0]); } else k = menu(f.opt, s.n[f.idx]); if (k < 0 || k == s.n[f.idx]) return; if (s.op == OP_NOVEL && f.idx == 0 && k == 5 && s.t[0].empty()) s.t[0] = kNovelForm[std::max(0, std::min(4, s.n[0]))]; s.n[f.idx] = k; if (s.op == OP_REMOVE && f.idx == 0) { bool cnt = k == RM_FRONT || k == RM_BACK || k == RM_KEEP || k == RM_AT; s.n[1] = cnt ? (k == RM_KEEP ? 20 : 1) : 0; s.n[2] = k == RM_AT || k == RM_BEFORE || k == RM_AFTER || k == RM_BETWEEN; s.n[3] = 0; } EdRefresh(); }
    else if (h.id == H_FK) s.n[v[h.arg].idx] = !s.n[v[h.arg].idx];
    else if (h.id == H_FB) { if (v[h.arg].idx == 0) { wstr t; for (auto& x : g_nf) if (x.on) t += (s.n[0] ? x.name + L"\t" + x.name : x.name) + L"\r\n"; s.t[0] = t; } else { wstr p = PickFile(L"이름 목록 파일", L"글 파일 (*.txt;*.csv)\0*.txt;*.csv\0모든 파일\0*.*\0"); if (p.empty()) return; s.t[0] = ReadText(p); if (LowerW(p).size() > 4 && LowerW(p).substr(p.size() - 4) == L".csv") { bool pr = false; s.t[0] = FromCsv(s.t[0], pr); if (pr) s.n[0] = 1; } wstr q; for (wchar_t c : s.t[0]) { if (c == L'\r') continue; if (c == L'\n') q += L'\r'; q += c; } s.t[0] = q; } EdRefresh(); }
    PlanSoon(); Redraw();
}
static void DoRename() {
    KillTimer(g_wnd, 2); if (g_busy) return;
    if (NeedMeta(g_st) & ~g_metaHave) { PlanNames(); return; }
    for (size_t i = 0; i < g_st.size(); ++i) { wstr why; if (NameUi::Incomplete(g_st[i], why)) {
        g_stOpen = (int)i; EdRefresh(); Redraw();
        Ask(L"이름 변경 설정을 확인하세요", NumText(i+1) + L"단계: " + kUIOpName[g_st[i].op] + L"\n" + why + L"\n사용하지 않을 단계는 체크를 해제하세요. 아직 파일은 바꾸지 않았습니다.", MB_ICONWARNING); return;
    } }
    auto before = g_nf; MakeNames(g_nf, g_st, g_nd, g_nclash); CountNames(); BuildNames();
    if (!NameUi::SamePreview(before, g_nf)) { g_status = L"미리보기가 갱신되었습니다. 바뀔 이름을 확인하고 다시 실행하세요."; Redraw(); Ask(L"바뀔 이름을 다시 확인하세요", g_status + L"\n아직 파일은 바꾸지 않았습니다.", MB_ICONINFORMATION); return; }
    std::vector<char> scope(g_nf.size(),0); for (int i : g_nv) scope[i] = 1;
    int total = 0, current = 0; for (size_t i = 0; i < g_nf.size(); ++i) if (NameUi::Changed(g_nf[i])) { ++total; current += scope[i]; }
    if (!total) return;
    int choice = ConfirmDupScope(total, current, L"이름 변경"); if (!choice) return;
    if (choice == 2) {
        auto scoped = g_nf; for (size_t i = 0; i < scoped.size(); ++i) if (!scope[i]) scoped[i].on = false;
        MakeNames(scoped, g_st, g_nd, g_nclash);
        if (!NameUi::SamePreview(g_nf, scoped, &scope)) {
            if (Ask(L"현재 결과만 처리하면 변경할 이름이 달라집니다", L"번호 순서 또는 이름 충돌이 달라져 기존 미리보기와 다릅니다.\n현재 결과 밖 선택을 해제하고 새 미리보기를 볼까요?\n아직 이름 변경은 실행하지 않습니다.", MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) == IDOK) {
                g_nf = std::move(scoped); CountNames(); BuildNames(); g_status = L"현재 조건만 선택했습니다. 새 미리보기를 확인 후 다시 실행하세요."; Redraw();
            } return;
        }
    }
    std::vector<FileOp> v; int num = 0, ext = 0, no = 0, hid = 0, lng = 0, lost = 0; wstr lex; std::map<int, char> vis; for (int i : g_nv) vis[i] = 1; wstr ex; auto E = [](const wstr& n) { size_t d = n.find_last_of(L'.'); return d == wstr::npos ? wstr() : LowerW(n.substr(d)); };
    for (int i = 0; i < (int)g_nf.size(); ++i) { if (choice == 2 && !scope[i]) continue; auto& f = g_nf[i]; no += f.on && f.st == NS_BAD; if (!NameUi::Changed(f)) continue; FileOp o; o.from = f.path(); o.to = f.dir + (f.dir.back() == L'\\' ? L"" : L"\\") + f.out; o.size = f.size; o.mtime = f.mtime; o.dir = f.isDir; o.idx = i; { auto z = LostText(f.name, f.out); if (!z.empty() && !f.hand) { ++lost; wstr w = f.name.substr(z[0].first, z[0].second - z[0].first); if (std::count(lex.begin(), lex.end(), L',') < 2 && lex.find(w) == wstr::npos) lex += (lex.empty() ? L"" : L", ") + w; } } num += f.st == NS_NUMBER; ext += !f.isDir && E(f.name) != E(f.out); hid += !vis.count(i); lng += o.to.size() >= 260 && o.from.size() < 260; if (v.size() < 3) ex += L"· " + Clean(f.name) + L"\n   → " + Clean(f.out) + L"\n"; v.push_back(o); }
    if (v.empty()) return; wstr s = ex; if (v.size() > 3) s += L"… 그 밖 " + NumText(v.size() - 3) + L"개\n"; s += L"\n"; if (num) s += L"이름이 겹치는 " + NumText(num) + L"개는 뒤에 번호를 붙입니다.\n"; if (lost) s += L"이름에서 글자가 없어지는 파일 " + NumText(lost) + L"개 (예: " + Clean(lex) + L"). 목록의 줄 그은 글자를 확인하세요.\n"; if (ext) s += L"[주의] 확장자가 바뀌는 파일이 " + NumText(ext) + L"개 있습니다. 열리지 않게 될 수 있습니다.\n"; if (no) s += L"바꿀 수 없는 " + NumText(no) + L"개는 그대로 둡니다.\n"; if (hid) s += L"[확인] 현재 필터 밖 " + NumText(hid) + L"개도 함께 바뀝니다.\n"; if (choice == 2) s += L"현재 조건 밖 파일은 바꾸지 않습니다.\n"; s += L"스크롤 아래의 선택 파일도 처리 범위에 포함됩니다.\n"; if (lng) s += L"[확인] 경로가 260자를 넘게 되는 " + NumText(lng) + L"개는 일부 프로그램에서 열리지 않을 수 있습니다.\n"; if (g_nfold) s += L"폴더 이름을 바꾸면, 그 폴더를 쓰는 프로그램이나 바로 가기가 찾지 못할 수 있습니다.\n"; s += L"파일은 자리를 옮기지 않으며, [되돌리기]로 원래 이름으로 돌릴 수 있습니다.";
    if (Ask((g_nfold ? L"폴더 " : L"파일 ") + NumText(v.size()) + L"개의 이름을 바꿀까요?", s, MB_OKCANCEL | MB_DEFBUTTON2 | (ext || hid ? MB_ICONWARNING : MB_ICONQUESTION)) != IDOK) return; StartOps(v, OPS_RENAME);
}
static void PruneByPath(const std::vector<FileOp>& v) { if (!g_r) return; std::map<wstr, char> m; for (auto& x : v) m[LowerW(x.from)] = 1; std::vector<char> gone(g_r->items.size(), 0); bool any = false; for (size_t i = 0; i < gone.size(); ++i) if (m.count(LowerW(g_r->items[i].path))) gone[i] = any = true; if (any) { Prune(*g_r, gone, {}); BuildRows(false); Recount(); } }
static void OpsDone(int k) {  // 6 이름 변경·이동·복사가 끝남, 7 그것을 되돌림
    MoveReport& q = g_rep; bool undo = k == 7; int kind = g_opKind; bool stop = g_p.cancel;
    if (g_r && (undo || kind == OPS_RENAME)) { Relink(*g_r, q.pairs); BuildRows(); Recount(); } if (!undo && kind == OPS_MOVE) PruneByPath(q.pairs); if (!g_cmp.empty() || !g_nonly.empty()) { std::map<wstr, wstr> m; for (auto& x : q.pairs) m[LowerW(x.from)] = x.to; if (kind != OPS_COPY) for (auto* l : {&g_cmp, &g_nonly}) for (auto& p : *l) { auto a = m.find(LowerW(p)); if (a != m.end()) p = a->second; } } if (kind != OPS_COPY) KeepLast();
    g_status = !q.moved ? wstr(undo ? L"되돌린 것이 없습니다" : L"바뀐 것이 없습니다") : NumText(q.moved) + (undo ? wstr(kind == OPS_RENAME ? L"개를 원래 이름으로 되돌렸습니다" : L"개를 원래 자리로 되돌렸습니다") : wstr(kind == OPS_RENAME ? L"개의 이름을 바꿨습니다. 잘못됐으면 [되돌리기]를 누르세요" : kind == OPS_MOVE ? L"개를 이동했습니다 (" : L"개를 복사했습니다 (") + (kind == OPS_RENAME ? L"" : SizeText(q.bytes) + L")")); if (stop) g_status = L"중간에 멈췄습니다 · " + g_status; wstr keep = g_status;
    static std::vector<wstr> g_whoNew; if (undo && kind == OPS_RENAME && q.moved && !g_whoNew.empty()) { for (auto& w : g_whoNew) g_knownWho.erase(w); g_whoNew.clear(); SaveWho(); }  /* 방금 바꾼 것을 되돌리면 그때 알아낸 작가도 잊음 */ bool redo = undo || kind != OPS_COPY; if (!undo && kind == OPS_RENAME && q.moved) { size_t had = g_knownWho.size(); g_whoNew.clear(); for (auto& x : q.pairs) if (x.idx >= 0 && x.idx < (int)g_nf.size()) { wstr w = NovelKey(g_nf[x.idx].who); if (!w.empty() && g_knownWho.size() < 50000 && g_knownWho.insert(w).second) g_whoNew.push_back(w); } if (g_knownWho.size() != had) SaveWho(); KeepSet(kLastSet, g_st); if (g_nkeep) { for (auto& x : q.pairs) if (x.idx >= 0 && x.idx < (int)g_nf.size()) { g_nf[x.idx].name = FolderName(x.to); g_nf[x.idx].on = false; } keep += L" · 바꾼 파일은 다시 바뀌지 않게 체크를 풀었습니다"; } else { g_st.clear(); g_job.clear(); } g_stOpen = -1; g_ntab = 0; g_stTop = 0; g_nsort = g_nsort == 5 ? 0 : g_nsort; for (auto& f : g_nf) f.hand = false; }
    if (redo) g_ndirty = true; Redraw(); UpdateWindow(g_wnd); if (!q.errors.empty()) Ask(g_status, (q.failed ? L"하지 못함 " + NumText(q.failed) + L"개\n" : L"") + (q.skipped ? L"안전을 위해 건너뜀 " + NumText(q.skipped) + L"개\n" : L"") + L"\n" + ErrList(q.errors), MB_ICONWARNING); if (redo && g_mode) { LoadNames(); g_afterLoad = keep; }
}
static void EndEdit(bool save) {
    if (g_inAt < 0 || g_inAt >= (int)g_nf.size()) { g_inAt = -1; return; } int i = g_inAt; g_inAt = -1; if (save) { int n = GetWindowTextLengthW(g_inEd); wstr s(n + 1, 0); GetWindowTextW(g_inEd, &s[0], n + 1); s.resize(n); NameFile& f = g_nf[i]; if (!s.empty() && s != f.out) { f.hand = s != f.name; f.handName = s; if (f.hand) f.on = true; PlanNames(); } } PlaceIn(); Redraw();
}
static void EditName(int n) { if (n < 0 || n >= (int)g_nv.size() || g_busy) return; g_ncur = n; int& t = TopR(); if (n < t) t = n; if (n >= t + g_page) t = n - g_page + 1; NameFile& f = g_nf[g_nv[n]]; g_inAt = g_nv[n]; SetWindowTextW(g_inEd, f.out.c_str()); Redraw(); UpdateWindow(g_wnd); PlaceIn(); size_t e = f.out.find_last_of(L'.'); if (e == wstr::npos || !e || f.isDir) e = f.out.size(); SetFocus(g_inEd); SendMessageW(g_inEd, EM_SETSEL, 0, e); }
static void MoveRow(int a, int b) { if (g_busy || a == b || a < 0 || b < 0 || a >= (int)g_nv.size() || b >= (int)g_nv.size()) return; int x = g_nv[a], y = g_nv[b]; NameFile f = std::move(g_nf[x]); g_nf.erase(g_nf.begin() + x); g_nf.insert(g_nf.begin() + y, std::move(f)); g_nsort = 5; g_nflip = false; g_nv.clear(); g_ncur = -1; BuildNames(false); for (int i = 0; i < (int)g_nv.size(); ++i) if (g_nv[i] == y) g_ncur = i; PlanSoon(); Redraw(); }
static void NameMenu(int n, POINT p) {
    NameFile& f = g_nf[g_nv[n]]; int at = g_nv[n]; wstr was = f.path(); int cnt = 0; for (auto& x : g_nf) cnt += x.on && !x.isDir; bool many = f.on && cnt > 1; wstr who = many ? L"고른 " + NumText(cnt) + L"개를 " : L"이 파일을 ";
    Step* nv = nullptr; for (auto& s : g_st) if (s.on && s.op == OP_NOVEL) nv = &s; wstr na, nb; bool ch = nv && !f.isDir && NovelChoice(f.name, na, nb); std::vector<std::pair<wstr, int>> mi; if (ch) mi = {{L"작가는 '" + na + L"'", 20}, {L"작가는 '" + nb + L"'", 21}, {L"", 0}};
    for (auto& q : std::vector<std::pair<wstr, int>>{{f.isDir ? L"폴더 열기" : L"파일 열기", 0}, {L"탐색기에서 보기", 1}, {L"", 0}, {L"변경 이름 직접 입력\tF2", 2}, {L"직접 입력 취소", f.hand ? 3 : -1}, {L">순서 변경", 0}, {L"맨 위로", 4}, {L"위로\tAlt+↑", 5}, {L"아래로\tAlt+↓", 6}, {L"맨 아래로", 7}, {L"<", 0}, {L"", 0}, {who + L"다른 폴더로 이동…", f.isDir ? -1 : 10}, {who + L"다른 폴더로 복사…", f.isDir ? -1 : 11}, {who + L"탐색기에 붙여넣기용으로 복사", f.isDir ? -1 : 12}, {L"", 0}, {f.on ? L"선택 해제\tSpace" : L"다시 선택\tSpace", 8}}) mi.push_back(q); int k = Menu(g_wnd, mi, p);
    if (k < 0 || g_busy || at >= (int)g_nf.size() || &g_nf[at] != &f || f.path() != was || n >= (int)g_nv.size() || g_nv[n] != at) return; int one = many ? -1 : at;
    if (k == 20 || k == 21) { const wstr &yes = k == 20 ? na : nb, &no = k == 20 ? nb : na; wstr o; size_t i = 0; auto& t = nv->t[1]; while (i < t.size()) { size_t e = t.find(L'\n', i); if (e == wstr::npos) e = t.size(); wstr l = t.substr(i, e - i); while (!l.empty() && l.back() == L'\r') l.pop_back(); if (!l.empty() && l != yes && l != no) o += l + L"\r\n"; i = e + 1; } t = o + yes; if (g_knownWho.erase(NovelKey(no))) SaveWho(); EdRefresh(); g_status = L"'" + yes + L"'을(를) 작가로 봅니다. 같은 이름이 든 다른 파일에도 함께 쓰입니다."; wstr keep = g_status; PlanNames(); g_status = keep; Redraw(); return; }
    if (k == 0) OpenItem(f.path()); if (k == 1) ShowInFolder(f.path()); if (k == 2) EditName(n); if (k == 3) { f.hand = false; PlanNames(); } if (k == 4) MoveRow(n, 0); if (k == 5) MoveRow(n, n - 1); if (k == 6) MoveRow(n, n + 1); if (k == 7) MoveRow(n, (int)g_nv.size() - 1); if (k == 8) { f.on = !f.on; PlanNames(); } if (k == 10 || k == 11) SendTo(k == 10 ? OPS_MOVE : OPS_COPY, ConfirmNameOps(PickedName(one),k == 10 ? L"이동" : L"복사")); if (k == 12) { ToFiles(ConfirmNameOps(PickedName(one),L"복사")); Redraw(); }
}
static void CurN(int n) { if (g_nv.empty()) return; n = std::max(0, std::min(n, (int)g_nv.size() - 1)); g_ncur = n; int& t = TopR(); if (n < t) t = n; if (n >= t + g_page) t = n - g_page + 1; Redraw(); }
static void NameClick(const Hit& h);
static bool NameKey(WPARAM w, bool ct) {  // 이름 화면의 글쇠
    if (w == VK_ESCAPE) { if (!g_st.empty()) { Hit h = {}; h.id = H_STCLR; NameClick(h); } } else if (w == VK_F5) LoadNames(); else if (w == VK_DOWN) CurN(g_ncur + 1); else if (w == VK_UP) CurN(g_ncur - 1); else if (w == VK_NEXT) CurN(g_ncur + g_page); else if (w == VK_PRIOR) CurN(g_ncur - g_page); else if (w == VK_HOME) CurN(0); else if (w == VK_END) CurN(1 << 30); else if (w == VK_F2) EditName(g_ncur); else if (w == VK_SPACE && g_ncur >= 0) { auto& f = g_nf[g_nv[g_ncur]]; f.on = !f.on; PlanNames(); } else if (w == VK_RETURN && g_ncur >= 0) OpenItem(g_nf[g_nv[g_ncur]].path()); else if (ct && w == 'A') { for (auto& f : g_nf) f.on = true; PlanNames(); } else return false; return true;
}
static void NameClick(const Hit& h) {
    int k; int i = h.arg; auto okStep = [&] { return i >= 0 && i < (int)g_st.size(); };
    switch (h.id) {
    case H_NOVOPT: if (g_st.size() > 5) { auto& s = g_st[i ? 5 : 1]; s.on = !s.on; PlanSoon(); Redraw(); } return; case H_NCAT: if (i < -1 || i >= (int)(sizeof kQuickCat / sizeof kQuickCat[0])) return; g_nQuickCat = i; g_stTop = 0; break; case H_NQUICKOP: if (i >= 0 && i < OP_N) { Step t = NewStep(i); if (i == OP_TEMPLATE) t.t[0].clear(); g_job = kUIOpName[i]; AddSteps({t},0); } return; case H_QUICK: Quick(i); return; case H_STADD: StepMenu(h.r); return; case H_SAVED: SavedMenu(h.r); return; case H_STCLR: if (g_st.size() > 1 && g_job.empty() && Ask(L"만든 단계 " + std::to_wstring(g_st.size()) + L"개를 비우고 돌아갈까요?", L"다시 쓰려면 먼저 [저장한 작업]에서 저장해 두세요.\n파일 이름은 바뀌지 않습니다.", MB_OKCANCEL | MB_ICONQUESTION) != IDOK) return; SetFocus(g_wnd); g_st.clear(); g_job.clear(); g_stOpen = -1; g_stTop = 0; g_ntab = 0; g_nQuickCat = -1; PlanNames(); return;
    case H_STEP: if (okStep()) { g_stOpen = g_stOpen == i ? -1 : i; g_stMore = false; EdRefresh(); } break;
    case H_STON: if (okStep()) { g_st[i].on = !g_st[i].on; PlanNames(); } break; case H_STDEL: if (okStep()) { g_job.clear(); g_st.erase(g_st.begin() + i); if (g_stOpen == i) g_stOpen = -1; else if (g_stOpen > i) --g_stOpen; EdRefresh(); PlanNames(); } break;
    case H_STUP: case H_STDN: { int j = i + (h.id == H_STUP ? -1 : 1); if (okStep() && j >= 0 && j < (int)g_st.size()) { std::swap(g_st[i], g_st[j]); if (g_stOpen == i) g_stOpen = j; else if (g_stOpen == j) g_stOpen = i; EdRefresh(); PlanNames(); } break; }
    case H_NTAB: g_ntab = i; if (i == 0) { g_nroot = -1; g_nfilter.clear(); g_edLock = true; SetWindowTextW(g_find,L""); g_edLock = false; } TopR() = 0; BuildNames(false); break; case H_NHEAD: if (g_nsort == i) g_nflip = !g_nflip; else { g_nsort = i; g_nflip = false; } SortNames(); TopR() = 0; PlanNames(); break;
    case H_NALL: case H_NSELECT: case H_NCLEAR: { int n = 0; for (int j : g_nv) n += g_nf[j].on; bool v = h.id == H_NSELECT || (h.id == H_NALL && n != (int)g_nv.size()); for (int j : g_nv) g_nf[j].on = v; PlanNames(); break; } case H_NCHECK: if (i < (int)g_nv.size()) { g_ncur = i; g_nf[g_nv[i]].on = !g_nf[g_nv[i]].on; PlanNames(); } break;
    case H_NSHOW: { bool back = g_ntab >= 3 || g_nv.empty() || !g_nOn; g_ntab = back ? 0 : 3; g_nroot = -1; g_nfilter.clear(); g_edLock = true; SetWindowTextW(g_find,L""); g_edLock = false; TopR() = 0; BuildNames(false); break; }
    case H_NPICK: k = DropMenu({{L"모두 선택 (Ctrl+A)", 0}, {L"모두 해제", 1}, {L"선택 반전", 2}, {L"", 0}, {L"현재 결과 추가 선택", 3}, {L"현재 결과 선택 해제", 4}, {L"현재 결과만 선택 (나머지 해제)", 5}, {L"",0}, {L"선택 파일 보기", 6}, {L"미선택 파일 보기", 7}, {L"현재 결과 중 변경 가능 파일 선택",8}}, h.r); if (k >= 0) {
        if (k == 6 || k == 7) { g_ntab = k == 6 ? 3 : 4; g_nroot = -1; g_nfilter.clear(); g_edLock = true; SetWindowTextW(g_find,L""); g_edLock = false; TopR() = 0; BuildNames(false); break; }
        std::vector<char> v(g_nf.size(),0); for (int x : g_nv) v[x] = 1;
        if (k == 8) {
            auto trial = g_nf; for (int x = 0; x < (int)trial.size(); ++x) if (v[x]) trial[x].on = true;
            MakeNames(trial,g_st,g_nd,g_nclash);
            for (int x = 0; x < (int)g_nf.size(); ++x) if (v[x] && (trial[x].st == NS_CHANGE || trial[x].st == NS_NUMBER)) g_nf[x].on = true;
        } else for (int x = 0; x < (int)g_nf.size(); ++x) { bool& o = g_nf[x].on; o = k == 0 ? true : k == 1 ? false : k == 2 ? !o : k == 3 ? o || v[x] : k == 4 ? o && !v[x] : v[x] != 0; }
        PlanNames(); } break;
    case H_NVIEW: { std::vector<std::pair<wstr, int>> m; for (int x = 0; x < 5; ++x) m.push_back({(g_nsort == x ? L"✓ " : L"    ") + wstr(kNSort[x]), x}); m.push_back({L"", 0}); m.push_back({g_nflip ? L"✓ 거꾸로" : L"    거꾸로", 10}); k = DropMenu(m, h.r); if (k < 0) break; if (k < 5) { g_nsort = k; SortNames(); PlanNames(); } if (k == 10) { g_nflip = !g_nflip; SortNames(); PlanNames(); } break; }
    case H_ADV: if (g_adv != (i == 1)) { g_adv = i == 1; g_advTmp = false; g_stOpen = g_st.size() == 1 ? 0 : -1; g_stTop = 0; g_stMore = false; EdRefresh(); SaveSettings(); } break;
    case H_NWHAT: k = DropMenu({{L"파일 이름", 0}, {L"폴더 이름", g_nonly.empty() ? 1 : -1}}, h.r, g_nfold); if (k >= 0 && (k == 1) != g_nfold) { g_nfold = k == 1; g_ntab = 0; LoadNames(); return; } break;
    case H_NSUB: g_o.sub = !g_o.sub; if (g_r) g_scanSettingsPending = true; SaveSettings(); LoadNames(); return; case H_NCLASH: k = DropMenu({{L"(2)를 붙임", 0}, {L"_2를 붙임", 1}, {L"변경하지 않음", 2}}, h.r, g_nclash); if (k >= 0) { g_nclash = k; SaveSettings(); PlanNames(); } break; case H_NKEEP: g_nkeep = !g_nkeep; SaveSettings(); break;
    case H_NGO: DoRename(); return; case H_NFILES: { std::vector<wstr> v; PickFile(L"이름을 바꿀 파일 고르기 (여러 개를 함께 고를 수 있습니다)", L"모든 파일 (*.*)\0*.*\0", &v); if (!v.empty()) AddMany(v); return; }
    case H_FC: case H_FK: case H_FX: case H_FB: case H_FMORE: case H_FSCOPE: case H_FCOND: FieldClick(h); return;
    } Redraw();
}
static bool NameAdd(const std::vector<wstr>& v) {  // 이름 화면에 파일·폴더를 넣음
    std::vector<wstr> files, dirs; for (auto& p : v) { DWORD a = GetFileAttributesW(LongPath(p).c_str()); if (a == INVALID_FILE_ATTRIBUTES) continue; (a & FILE_ATTRIBUTE_DIRECTORY ? dirs : files).push_back(p); }
    if (dirs.empty()) { for (auto& f : files) { bool dup = false; for (auto& q : g_nonly) dup |= LowerW(q) == LowerW(f); if (!dup) g_nonly.push_back(f); } g_nfold = false; } else { g_nonly.clear(); wstr bad; for (auto& d : dirs) { wstr w; if (!AddFolder(d, w)) bad += w + L"\n\n"; } SaveSettings(); if (!bad.empty()) Ask(L"넣지 못한 폴더가 있습니다.", bad, MB_ICONWARNING); }
    g_nroot = -1; LoadNames(); return true;
}
static WNDPROC g_nedProc;
static LRESULT CALLBACK NedProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    bool in = h == g_inEd; LONG st = GetWindowLongW(h, GWL_STYLE); bool ml = st & ES_MULTILINE;
    if (m == WM_KEYDOWN) { if (w == VK_ESCAPE) { if (in) EndEdit(false); SetFocus(g_wnd); return 0; } if (w == VK_RETURN && !ml) { if (in) { int n = g_ncur; EndEdit(true); SetFocus(g_wnd); CurN(n + 1); } else SetFocus(g_wnd); return 0; } if (in && (w == VK_DOWN || w == VK_UP)) { int n = g_ncur + (w == VK_DOWN ? 1 : -1); EndEdit(true); if (!g_busy && n >= 0 && n < (int)g_nv.size()) EditName(n); return 0; } if (w == 'A' && GetKeyState(VK_CONTROL) < 0) { SendMessageW(h, EM_SETSEL, 0, -1); return 0; }
        if (w == VK_TAB) { std::vector<std::pair<int, HWND>> v; for (auto& e : g_ed) if (e.used && IsWindowVisible(e.h)) v.push_back({e.r.top, e.h}); std::sort(v.begin(), v.end()); for (size_t i = 0; i < v.size(); ++i) if (v[i].second == h) { HWND t = v[(i + (GetKeyState(VK_SHIFT) < 0 ? v.size() - 1 : 1)) % v.size()].second; SetFocus(t); if (!(GetWindowLongW(t, GWL_STYLE) & ES_MULTILINE)) SendMessageW(t, EM_SETSEL, 0, -1); break; } return 0; } }
    if (m == WM_CHAR && (w == 27 || w == 9 || w == 1 || (w == 13 && !ml))) return 0; if (m == WM_KILLFOCUS && in) { LRESULT r = CallWindowProcW(g_nedProc, h, m, w, l); if (g_inAt >= 0) EndEdit(true); return r; } if (m == WM_MOUSEWHEEL && !ml) return SendMessageW(g_wnd, m, w, l); return CallWindowProcW(g_nedProc, h, m, w, l);
}
static void MakeEds() { for (int i = 0; i < 9; ++i) { bool ml = i >= kEdOne; HWND h = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL | (ml ? ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN : 0), 0, 0, 10, 10, g_wnd, nullptr, g_inst, nullptr); SendMessageW(h, WM_SETFONT, (WPARAM)g_f, 0); SendMessageW(h, EM_SETLIMITTEXT, ml ? 16 << 20 : 1000, 0); g_nedProc = (WNDPROC)SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)NedProc); g_ed[i].h = h; } g_inEd = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_BORDER | ES_AUTOHSCROLL, 0, 0, 10, 10, g_wnd, nullptr, g_inst, nullptr); SendMessageW(g_inEd, WM_SETFONT, (WPARAM)g_f, 0); SetWindowLongPtrW(g_inEd, GWLP_WNDPROC, (LONG_PTR)NedProc); }
static void EdChanged(HWND h) {
    if (g_edLock || h == g_inEd) return; for (auto& e : g_ed) if (e.h == h && e.step >= 0 && e.step < (int)g_st.size()) { int n = GetWindowTextLengthW(h); wstr s(n + 1, 0); GetWindowTextW(h, &s[0], n + 1); s.resize(n); Step& t = g_st[e.step]; if (e.kind == FN) t.n[e.idx] = std::max(-1000000, std::min(1000000000, _wtoi(s.c_str()))); else if (e.kind == -3) t.condT = s; else t.t[e.idx] = s; if (e.kind == FM) BarFit(h); g_seek = true; PlanSoon(); }
}

static void Click(const Hit& h) {
    auto opts = [](std::initializer_list<const wchar_t*> v) { std::vector<std::pair<wstr, int>> m; int i = 0; for (auto s : v) m.push_back({s, i++}); return m; }; bool dirty = false; int k;
    if (g_busy && h.id != H_SCAN && h.id != H_THEME && h.id != H_ABOUT && h.id != H_QOPEN && h.id != H_OPTS && h.id != H_MORE) return;
    if (h.id == H_NEW) { SendNew(); return; } if (h.id == H_FINDX) { SetWindowTextW(g_find, L""); SetFocus(g_wnd); return; } if (h.id == H_CHIP || h.id == H_COL) return;  // 두 화면이 함께 쓰는 것
    if (h.id >= H_QUICK) { NameClick(h); return; }
    switch (h.id) {
    case H_MODE: SetMode(h.arg); return; case H_SEND: SendMenu(h.r); return; case H_STBG: return;
    case H_ADD: { std::vector<wstr> v; PickFolder(L"검사할 폴더 고르기 (여러 개를 함께 고를 수 있습니다)", &v); if (!v.empty()) AddMany(v); return; }
    case H_ROOTDEL: if (h.arg < (int)g_o.roots.size()) g_o.roots.erase(g_o.roots.begin() + h.arg); g_rootSel = -1; g_nroot = -1; if (g_o.roots.empty()) { GoHome(); g_ndirty = true; if (g_mode) LoadNames(); return; } dirty = true; break;
    case H_ROOTKIND: k = DropMenu(opts({L"검사 및 정리", L"보호 (비교만, 변경 금지)", L"검사 제외", L"목록에서 제외"}), h.r, g_o.roots[h.arg].kind); if (k == 3) { g_o.roots.erase(g_o.roots.begin() + h.arg); g_rootSel = -1; dirty = true; } else if (k >= 0 && k != g_o.roots[h.arg].kind) {
            g_o.roots[h.arg].kind = k; dirty = true; if (g_r) g_scanSettingsPending = true; if (k == ROOT_PROTECT && g_r && !g_mode) {  // 검사한 뒤에 보호로 바꿔도 그 자리에서 바로 지킴
                wstr q = LowerW(g_o.roots[h.arg].path); while (!q.empty() && q.back() == L'\\') q.pop_back(); q += L'\\'; int off = 0; for (auto& x : g_r->items) if (LowerW(x.path).compare(0, q.size(), q) == 0) { off += x.sel; x.prot = true; x.sel = x.can = false; } DropStop(); SaveSettings(); g_ndirty = true; BuildRows(); Recount(); Redraw(); UpdateWindow(g_wnd);
                if (Ask(L"'" + FolderName(g_o.roots[h.arg].path) + L"' 폴더를 보호했습니다.", L"이 폴더의 파일은 옮기지 않습니다." + (off ? L" 체크되어 있던 " + NumText(off) + L"개를 풀었습니다." : wstr()) + L"\n\n이 폴더를 기준으로 다른 폴더의 중복을 고르려면 다시 검사해야 합니다. 읽은 것은 기억하므로 처음보다 빠릅니다.\n\n지금 다시 검사할까요?", MB_YESNO | MB_ICONINFORMATION) == IDYES) { DoScan(); return; } g_status = L"보호한 폴더의 파일은 옮기지 않습니다. 다시 검사하면 이 폴더를 기준으로 고릅니다."; Redraw(); return;
            }
        } break;
    case H_HOME: if (g_mode) { g_nonly.clear(); g_st.clear(); g_stOpen = -1; g_ntab = 0; g_nroot = -1; } GoHome(); if (g_mode) LoadNames(); else g_ndirty = true; return;
    case H_LAST: ShowLast(h.r); return;
    case H_HEAD: g_flip = g_sort == h.arg && !g_flip; g_sort = h.arg; g_top = 0; BuildRows(false); break;
    case H_RULE: if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(200), g_wnd, RuleProc, 0) == 1) dirty = true; break;
    case H_PART: if (g_stop.part) { g_r = std::move(g_stop.part); DropStop(); g_scanned = true; g_top = 0; BuildRows(false); Recount(); g_status = L"멈춘 데까지 찾은 결과입니다. 이것만 먼저 정리해도 되고, [이어서 검사]로 끝까지 찾을 수도 있습니다."; } break;
    case H_CMP: { std::vector<wchar_t> b(65536); OPENFILENAMEW f = {}; f.lStructSize = sizeof f; f.hwndOwner = g_wnd; f.lpstrTitle = L"비교할 파일을 두 개 이상 고르세요 (Ctrl을 누른 채 고르기)"; f.lpstrFilter = L"모든 파일 (*.*)\0*.*\0"; f.lpstrFile = &b[0]; f.nMaxFile = 65536; f.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST; if (!GetOpenFileNameW(&f)) return;
        std::vector<wstr> v; wstr d = &b[0]; const wchar_t* q = &b[0] + d.size() + 1; if (!*q) v.push_back(d); else for (; *q; q += wcslen(q) + 1) v.push_back(d + (d.back() == L'\\' ? L"" : L"\\") + q); if (v.size() < 2) { f.lpstrTitle = L"비교할 다른 파일을 고르세요"; std::fill(b.begin(), b.end(), 0); f.Flags &= ~OFN_ALLOWMULTISELECT; if (!GetOpenFileNameW(&f)) return; if (LowerW(&b[0]) == LowerW(v[0])) { Ask(L"같은 파일을 두 번 골랐습니다.", L"서로 다른 파일을 골라 주세요.", MB_ICONINFORMATION); return; } v.push_back(&b[0]); } Compare(v); return; }
    case H_ROOTSEL: if (g_mode) { g_nroot = g_nroot == h.arg ? -1 : h.arg; TopR() = 0; BuildNames(false); g_status = g_nroot >= 0 ? L"'" + FolderName(g_o.roots[g_nroot].path) + L"' 폴더만 보고 있습니다. 다시 누르면 모두 보입니다." : L"모든 폴더를 보고 있습니다."; break; } if (g_r) { g_rootSel = g_rootSel == h.arg ? -1 : h.arg; g_top = 0; g_tab = -1; BuildRows(false); g_status = g_rootSel >= 0 ? L"'" + FolderName(g_o.roots[g_rootSel].path) + L"' 폴더의 결과만 보고 있습니다. 다시 누르면 모두 보입니다." : L"모든 폴더의 결과를 보고 있습니다."; } else if (SamePast() >= 0) { OpenPast(SamePast()); return; } else { DoScan(); return; } break;
    case H_ROOTS: if (h.arg == 1) { std::vector<std::pair<wstr, int>> m; for (size_t i = 0; i < g_o.roots.size(); ++i) m.push_back({(g_o.roots[i].kind == 1 ? L"[보호] " : g_o.roots[i].kind == 2 ? L"[제외] " : L"") + g_o.roots[i].path, (int)i}); k = DropMenu(m, h.r); if (k >= 0) { Hit q = h; q.arg = k; q.id = H_ROOTKIND; Click(q); return; } } break;
    case H_OPTS: g_optsOpen = !g_optsOpen; SaveSettings(); break;
    case H_MORE: { k = DropMenu({{L"보관 폴더 열기", 1}, {L"보관 파일을 휴지통으로…", g_busy ? -1 : 6}, {L"", 0}, {g_mode ? L"선택 파일 이름 목록 저장…" : L"검사 결과 저장…", !g_busy && (g_mode ? g_nOn > 0 : g_r && !g_r->groups.empty()) ? 2 : -1}, {L"파일끼리 비교…", g_busy || g_mode ? -1 : 3}, {L"이전 검사 결과…", g_busy || g_mode || g_past.empty() ? -1 : 8}, {L"", 0}, {L"화면 테마…", 4}, {L"설정·기록 초기화…", g_busy ? -1 : 7}, {L"사용 설명서", 5}, {L"정보", 9}}, h.r); if (k == 9) { DialogBoxParamW(g_inst, MAKEINTRESOURCEW(203), g_wnd, InfoProc, 0); return; } if (k == 6) { EmptyPast(h.r); return; } if (k == 8) { ShowLast(h.r); return; } if (k == 7) { k = DropMenu({{L"설정 초기화", 1}, {L"검사 기록 삭제", 2}, {L"'중복 아님' 기록 삭제", g_o.ignored.empty() ? -1 : 3}, {L"", 0}, {L"모든 설정·기록 초기화", 4}}, h.r); if (k > 0) Reset(k); return; } Hit q = h; q.arg = 0; q.id = k == 1 ? H_QOPEN : k == 2 ? H_EXPORT : k == 3 ? H_CMP : k == 4 ? H_THEME : k == 5 ? H_ABOUT : H_NONE; if (q.id) Click(q); return; }
    case H_SCAN: DoScan(); return; case H_UNDO: DoUndo(h.r); return; case H_EXPORT: Export(); return; case H_ABOUT: About(); return; case H_MOVE: DoMove(); return;
    case H_QOPEN: { auto v = RecoverDirs(); if (v.empty()) { g_status = L"아직 옮긴 파일이 없습니다."; break; } k = 0; if (v.size() > 1) { std::vector<std::pair<wstr, int>> m; for (size_t i = 0; i < v.size(); ++i) m.push_back({v[i], (int)i}); k = DropMenu(m, h.r); } if (k >= 0) ShellExecuteW(g_wnd, L"open", v[k].c_str(), nullptr, nullptr, SW_SHOWNORMAL); break; }
    case H_THEME: k = DropMenu({{L"청회색 (기본)", 1}, {L"미색", 3}, {L"어두운 색", 2}, {L"", 0}, {L"Windows 설정 따르기", 0}}, h.r, g_theme); if (k >= 0) { g_theme = k; ApplyTheme(); SaveSettings(); } break;
    case H_CAT: g_o.cats[h.arg] = !g_o.cats[h.arg]; dirty = true; break; case H_SUB: g_o.sub = !g_o.sub; dirty = true; break; case H_NAME: g_o.byName = !g_o.byName; dirty = true; break; case H_PROG: g_o.skipProgram = !g_o.skipProgram; dirty = true; break;
    case H_NEAR: k = DropMenu(opts({kNear[0], kNear[1], kNear[2], kNear[3]}), h.r, g_o.nearLevel); if (k >= 0 && k != g_o.nearLevel) { g_o.nearLevel = k; dirty = true; } break;
    case H_KEEP: k = DropMenu({{kKeep[0],0},{kKeep[5],5},{kKeep[1],1},{kKeep[2],2},{kKeep[3],3},{kKeep[4],4}}, h.r, g_o.keepRule); if (k >= 0 && k != g_o.keepRule) { g_o.keepRule = k; dirty = true; } break;
    case H_MIN: { std::vector<std::pair<wstr, int>> m; int c = 0; for (int i = 0; i < 6; ++i) { m.push_back({kMin[i].s, i}); if (kMin[i].v == g_o.minSize) c = i; } k = DropMenu(m, h.r, c); if (k >= 0 && g_o.minSize != kMin[k].v) { g_o.minSize = kMin[k].v; dirty = true; } break; }
    case H_QUAR: {
        k = DropMenu({{L"자동 (내장은 같은 드라이브, 외장은 앱 폴더)", 0}, {L"앱 폴더 - 모두 " + AppRecover(), 1}, {L"같은 드라이브 (보관함을 비우면 공간 확보)", 3}, {L"", 0}, {L"보관 폴더 선택…", 9}, {g_o.quarantine.empty() ? L"선택한 보관 폴더 없음" : g_o.quarantine, g_o.quarantine.empty() ? -1 : 2}}, h.r, g_recMode); if (k < 0) break;
        if (k == 9) { wstr p = PickFolder(L"옮긴 파일을 모아 둘 보관 폴더"); if (p.empty()) break; while (p.size() > 3 && p.back() == L'\\') p.pop_back(); auto bad = SafeFolderProblem(p); if (!bad.empty() || !CanWrite(p)) { Ask(L"이 폴더는 쓸 수 없습니다.", p + L"\n\n파일을 만들 수 있는 다른 폴더를 골라 주세요.", MB_ICONWARNING); break; } wstr nm = p.substr(p.find_last_of(L'\\') + 1); if (!IsRecoverName(nm)) p += (p.back() == L'\\' ? L"" : L"\\") + wstr(kRecoverName); g_o.quarantine = p; k = 2; }
        g_recMode = k; SaveSettings(); g_status = L"보관 폴더: " + (k == 2 ? g_o.quarantine : k == 1 ? AppRecover() : k == 3 ? L"파일이 있던 드라이브 안" : L"자동"); break; }
    case H_TAB: g_tab = h.arg; if (h.arg == -1) { g_view = DupSelect::All; g_rootSel = -1; g_filter.clear(); g_edLock = true; SetWindowTextW(g_find, L""); g_edLock = false; } g_top = 0; BuildRows(false); break; case H_VIEW: { std::vector<std::pair<wstr, int>> m; for (int i = 0; i < DupSelect::ViewCount; ++i) if (i != DupSelect::TextSame) m.push_back({(g_view == i ? L"✓ " : L"    ") + wstr(kView[i]), i}); m.push_back({L"", 0}); for (int i = 0; i < 6; ++i) m.push_back({(g_sort == i ? L"✓ " : L"    ") + wstr(kSort[i]), 10 + i}); k = DropMenu(m, h.r); if (k >= 0) { if (k < 10) g_view = k; else { g_sort = k - 10; g_flip = false; } g_top = 0; BuildRows(false); } break; } 
    case H_DUP_SELECT: PickAll(2); return;
    case H_DUP_GROUP: k = DropMenu({{L"검색된 묶음 전체 (결과 밖 포함)…", 16}, {L"현재 결과만…", 15}}, h.r); if (k == 15 || k == 16) PickExceptKeeper(k == 16); return;
    case H_DUP_CLEAR: PickAll(3); return;
    case H_DUP_SHOW: { bool back = h.arg != 1 && (g_view == DupSelect::Selected || g_rows.empty() || !g_selCount); g_tab = g_rootSel = -1; g_view = back || !g_selCount ? DupSelect::All : DupSelect::Selected; g_filter.clear(); g_edLock = true; SetWindowTextW(g_find, L""); g_edLock = false; g_top = 0; BuildRows(false); g_status = g_view == DupSelect::All ? L"전체 검사 결과를 표시합니다. 선택은 그대로입니다." : L"전체 정리 대상과 비교할 짝을 표시합니다."; break; }
    case H_DUP_KEEP: Toggle(g_cur); return;
    case H_DUP_TRASH: { k = DropMenu({{L"보관 폴더 열기", 1}, {L"보관 파일을 휴지통으로…", 2}}, h.r); if (k == 1) { Hit q = h; q.id = H_QOPEN; Click(q); } else if (k == 2) EmptyPast(h.r); return; }
    case H_PICK: k = DropMenu({{L">전체 결과에서 선택", 0}, {L"완전 동일만 선택 (나머지 해제)", 7}, {L"본문 일치 추천만 선택 (나머지 해제)", 8}, {L"내용 포함 추천만 선택 (나머지 해제)", 9}, {L"자동 추천으로 다시 선택", 0}, {L"모든 선택 해제", 1}, {L"<", 0}, {L">현재 결과에서 추가 선택", 0}, {L"안전한 중복 추가 선택", 2}, {L"완전 동일 추가 선택", 10}, {L"본문 일치 추천 추가 선택", 11}, {L"내용 포함 추천 추가 선택", 12}, {L"현재 결과 선택 해제", 3}, {L"<", 0}, {L">남길 파일 빼고 선택 (확인 필요)", 0}, {L"검색된 묶음 전체 (결과 밖 포함)…", 16}, {L"현재 결과만…", 15}, {L"<", 0}, {L">추가 선택 (확인 필요)", 0}, {L"압축 해제본이 있는 압축 파일", 4}, {L"본문 99% 이상 비슷한 문서(txt)", 5}, {L"제목·회차 겹침 (본문 다를 수 있음)", 6}, {L"<", 0}, {L"선택 파일 보기", 13}, {L"보관 파일 관리…", 14}}, h.r); if (k == 13 || k == 14) { Hit q = h; q.id = k == 13 ? H_DUP_SHOW : H_DUP_TRASH; q.arg = k == 13 ? 1 : 0; Click(q); return; } if (k == 15 || k == 16) { PickExceptKeeper(k == 16); return; } if (k >= 0) PickAll(k); break; case H_OPENDIR: g_open[h.arg] = !g_open[h.arg]; BuildRows(); break; case H_CHECK: g_cur = h.arg; g_pvTop = 0; Toggle(h.arg); return;
    }
    if (dirty) { if (g_r) g_scanSettingsPending = true; DropStop(); SaveSettings(); g_ndirty = true; if (g_mode) { LoadNames(); return; } if (g_r) g_status = L"검사 기준이 변경되었습니다. 다시 검사한 뒤 정리하세요."; } Redraw();
}
static const Hit* At(int x, int y) { if (GetUpdateRect(g_wnd, nullptr, FALSE)) UpdateWindow(g_wnd); POINT p = {x, y};  /* 목록이 바뀐 뒤 아직 그리지 않았으면 먼저 그려, 없어진 줄을 가리키지 않게 함 */ for (size_t i = g_hits.size(); i-- > 0;) if (PtInRect(&g_hits[i].r, p)) return &g_hits[i]; return nullptr; }
static void Cur(int n, int dir) { if (g_rows.empty()) return; n = std::max(0, std::min(n, (int)g_rows.size() - 1)); while (n >= 0 && n < (int)g_rows.size() && g_rows[n].t == RT_HEAD) n += dir; if (n < 0) { g_top = 0; Redraw(); return; } if (n >= (int)g_rows.size()) return; g_cur = n; g_pvTop = 0; if (n < g_top) g_top = n > 0 && g_rows[n - 1].t == RT_HEAD ? n - 1 : n; if (n >= g_top + g_page) g_top = n - g_page + 1; Redraw(); }

static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT p; HDC d = BeginPaint(h, &p); Paint(d); EndPaint(h, &p); return 0; }
    case WM_SIZE: Redraw(); return 0;
    case WM_GETMINMAXINFO: { auto* q = (MINMAXINFO*)l; RECT a = {}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &a, 0); q->ptMinTrackSize.x = std::min(S(1060), std::max(S(760), W(a))); q->ptMinTrackSize.y = std::min(S(600), std::max(S(480), H(a))); return 0; }  // 작은 노트북·큰 배율에서도 화면 밖으로 나가지 않게
    case WM_CTLCOLOREDIT: SetTextColor((HDC)w, C.ink); SetBkColor((HDC)w, C.paper); return (LRESULT)g_brPaper;
    case WM_COMMAND: if (HIWORD(w) == EN_CHANGE && l && (HWND)l != g_find) { EdChanged((HWND)l); return 0; } if ((HWND)l == g_find && HIWORD(w) == EN_CHANGE && !g_edLock) { wchar_t b[256]; GetWindowTextW(g_find, b, 256); if (g_mode) { g_nfilter = b; TopR() = 0; BuildNames(); Redraw(); return 0; } g_filter = b; g_top = 0; BuildRows(); if (g_cur >= g_page && g_page > 0) g_top = std::max(0, g_cur - g_page / 2); Redraw(); } return 0;
    case WM_TIMER: if (w == 3) { KillTimer(h, 3); g_tip.on = true; Redraw(); return 0; } if (w == 2) { KillTimer(h, 2); PlanNames(); return 0; } if (g_busy) Redraw(); return 0;
    case WM_DROPFILES: { HDROP d = (HDROP)w; UINT n = DragQueryFileW(d, 0xFFFFFFFF, nullptr, 0); std::vector<wstr> v; for (UINT i = 0; i < n; ++i) { UINT z = DragQueryFileW(d, i, nullptr, 0); wstr s(z + 1, 0); DragQueryFileW(d, i, &s[0], z + 1); s.resize(z); v.push_back(s); } DragFinish(d); if (!g_busy) AddMany(v); return 0; }
    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l); if (g_drag) { int rng = H(g_sbTrack) - H(g_sbThumb); int& top = TopR(); if (rng > 0) top = (int)((double)(y - g_dragOff - g_sbTrack.top) * (RowsN() - g_page) / rng + .5); top = std::max(0, std::min(top, RowsN() - g_page)); Redraw(); return 0; }
        if (g_ndrag >= 0) { if (!g_nmoved && abs(y - g_nd0.y) > S(8)) g_nmoved = true; if (g_nmoved) { int rh = S(27), n = TopR() + (y - g_listR.top) / rh; if (y < g_listR.top) { n = TopR() - 1; TopR() = std::max(0, n); } if (y >= g_listR.bottom) { TopR() = std::min(std::max(0, RowsN() - g_page), TopR() + 1); n = TopR() + g_page - 1; } n = std::max(0, std::min(n, RowsN() - 1)); if (n != g_ndrag) { MoveRow(g_ndrag, n); g_ndrag = n; } SetCursor(LoadCursorW(nullptr, IDC_SIZENS)); } return 0; }
        if (g_split && g_down.id == H_COL) { (g_mode ? g_colB : g_colA) = std::max(200, std::min(820, MulDiv(x + S(5) - g_colL, 1000, std::max(1, g_colW)))); Redraw(); return 0; }
        if (g_split) { RECT c; GetClientRect(h, &c); (TwoCmp() ? g_pvW2 : g_pvW) = std::max(150, std::min(800, MulDiv(c.right - S(10) - x, 1000, std::max<int>(1, c.right - S(20))))); Redraw(); return 0; }
        const Hit* q = At(x, y); Hit n = q ? *q : Hit{}; if (n.id != g_hot.id || n.arg != g_hot.arg) { g_hot = n; g_hint = n.tip ? n.tip : L""; bool row = n.id == H_ROW || n.id == H_CHECK || n.id == H_NROW || n.id == H_NCHECK || n.id == H_CHIP || n.id == H_ROOTSEL || (n.id == H_ROOTS && n.arg); if (!row) { g_tip.on = false; KillTimer(h, 3); } else if (!g_tip.on) SetTimer(h, 3, 350, nullptr); Redraw(); } TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); return 0; }
    case WM_MOUSELEAVE: if (!g_drag && !g_split) { g_hot = {}; g_hint.clear(); g_tip.on = false; KillTimer(h, 3); Redraw(); } return 0;
    case WM_SETCURSOR: if (LOWORD(l) == HTCLIENT && (HWND)w == h) { int k = g_hot.id; SetCursor(LoadCursorW(nullptr, k == H_SPLIT || k == H_COL ? IDC_SIZEWE : k && k != H_ROW && k != H_CHIP && k != H_NROW && k != H_STBG && !(k == H_ROOTS && !g_hot.arg) && k != H_PV && k != H_SB ? IDC_HAND : IDC_ARROW)); return TRUE; } break;
    case WM_LBUTTONDOWN: { g_tip.on = false; KillTimer(h, 3); SetFocus(h); const Hit* q = At(GET_X_LPARAM(l), GET_Y_LPARAM(l)); g_down = q ? *q : Hit{}; if (g_down.id == H_ROW) { g_cur = g_down.arg; g_pvTop = 0; Redraw(); } if (g_down.id == H_NROW && !g_busy) { g_ncur = g_down.arg; g_ndrag = g_ncur; g_nmoved = false; g_nd0 = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; SetCapture(h); Redraw(); } if (g_down.id == H_SPLIT || g_down.id == H_COL) { g_split = true; SetCapture(h); }
        if (g_down.id == H_SB) { int y = GET_Y_LPARAM(l); if (y < g_sbThumb.top || y >= g_sbThumb.bottom) { TopR() = std::max(0, TopR() + (y < g_sbThumb.top ? -g_page : g_page)); Redraw(); } else { g_drag = true; g_dragOff = y - g_sbThumb.top; SetCapture(h); } } return 0; }
    case WM_LBUTTONUP: { if (g_ndrag >= 0) { bool mv = g_nmoved; g_ndrag = -1; g_nmoved = false; ReleaseCapture(); if (mv) g_status = L"차례를 바꿨습니다. 번호는 이 차례로 붙습니다."; Redraw(); return 0; } if (g_drag || g_split) { if (g_split) SaveSettings(); g_drag = g_split = false; ReleaseCapture(); Redraw(); return 0; } const Hit* q = At(GET_X_LPARAM(l), GET_Y_LPARAM(l)); if (q && q->id == g_down.id && q->arg == g_down.arg && q->id != H_ROW && q->id != H_NROW) { Hit c = *q; g_down = {}; Click(c); } return 0; }
    case WM_CAPTURECHANGED: g_drag = g_split = false; g_ndrag = -1; g_nmoved = false; return 0;
    case WM_LBUTTONDBLCLK: { const Hit* q = At(GET_X_LPARAM(l), GET_Y_LPARAM(l)); if (!q) return 0; if (q->id == H_SPLIT || q->id == H_COL) { if (q->id == H_COL) (g_mode ? g_colB : g_colA) = g_mode ? 474 : 465; else if (TwoCmp()) g_pvW2 = 620; else g_pvW = 300; SaveSettings(); Redraw(); return 0; } if (q->id == H_PVPIC) { OpenItem(g_r->items[q->arg].path); return 0; } if (q->id == H_NROW) { if (!g_busy) { if (GET_X_LPARAM(l) < g_colX) OpenItem(g_nf[g_nv[q->arg]].path()); else EditName(q->arg); } return 0; } if (q->id != H_ROW) return SendMessageW(h, WM_LBUTTONDOWN, w, l); const Row& r = g_rows[q->arg]; wstr p = r.t == RT_ITEM ? g_r->items[r.i].path : r.t == RT_DIR ? g_r->groups[r.g].dirs[r.i] : L""; if (!p.empty()) OpenItem(p); return 0; }
    case WM_RBUTTONUP: { g_tip.on = false; KillTimer(h, 3); const Hit* q = At(GET_X_LPARAM(l), GET_Y_LPARAM(l)); if (q && (q->id == H_NROW || q->id == H_NCHECK) && !g_busy) { int n = q->arg; g_ncur = n; Redraw(); UpdateWindow(h); POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ClientToScreen(h, &p); NameMenu(n, p); return 0; } if (q && q->id == H_PVPIC && !g_busy) { for (size_t n = 0; n < g_rows.size(); ++n) if (g_rows[n].t == RT_ITEM && g_rows[n].i == q->arg) { POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ClientToScreen(h, &p); RowMenu((int)n, p); break; } return 0; } if (q && (q->id == H_ROW || q->id == H_CHECK) && !g_busy) { int n = q->arg; g_cur = n; g_pvTop = 0; Redraw(); UpdateWindow(h); POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ClientToScreen(h, &p); RowMenu(n, p); } return 0; }
    case WM_MOUSEWHEEL: { POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ScreenToClient(h, &p); static int acc = 0; acc += GET_WHEEL_DELTA_WPARAM(w); int st = acc / 40; acc -= st * 40; if (PtInRect(&g_rootsR, p)) g_folderTop = std::max(0, g_folderTop - (st > 0 ? 1 : st < 0 ? -1 : 0)); else if (PtInRect(&g_pvR, p)) g_pvTop = std::max(0, std::min(g_pvMax, g_pvTop - st * S(24))); else if (g_mode && PtInRect(&g_stR, p)) g_stTop = std::max(0, std::min(g_stMax, g_stTop - st * S(24))); else { if (g_inAt >= 0) EndEdit(true); int& top = TopR(); top = std::max(0, std::min(std::max(0, RowsN() - g_page), top - st)); } Redraw(); return 0; }
    case WM_KEYDOWN: { bool ct = GetKeyState(VK_CONTROL) < 0; if (w == VK_F5 && !g_busy && !g_mode) DoScan(); else if (w == VK_ESCAPE && g_busy) DoScan(); else if (g_busy) return 0; else if (g_mode && NameKey(w, ct)) return 0; else if (ct && w == 'F' && (g_mode || g_r)) SetFocus(g_find); else if (ct && w == 'O') { Hit q = {}; q.id = H_ADD; Click(q); } else if (ct && w == 'Z') { for (auto& q : g_hits) if (q.id == H_UNDO) { DoUndo(q.r); break; } }
        else if (g_mode) return 0; else if (w == VK_DOWN) Cur(g_cur + 1, 1); else if (w == VK_UP) Cur(g_cur - 1, -1); else if (w == VK_NEXT) Cur(g_cur + g_page, 1); else if (w == VK_PRIOR) Cur(g_cur - g_page, 1); else if (w == VK_HOME) Cur(0, 1); else if (w == VK_END) Cur((int)g_rows.size() - 1, 1); else if (w == VK_SPACE) Toggle(g_cur); else if (w == VK_F2) Rename(g_cur); else if (ct && w == 'C' && g_r && g_cur >= 0 && g_cur < (int)g_rows.size() && g_rows[g_cur].t == RT_ITEM) { int i = g_rows[g_cur].i; bool many = g_r->items[i].sel && g_selCount > 1; auto v = PickedDup(many ? -1 : i); ToFiles(many ? ConfirmDupOps(std::move(v), L"복사") : std::move(v)); Redraw(); }
        else if (w == VK_RETURN && g_cur >= 0 && g_cur < (int)g_rows.size() && g_rows[g_cur].t == RT_ITEM) OpenItem(g_r->items[g_rows[g_cur].i].path); return 0; }
    case WM_SYSKEYDOWN: if (g_mode && !g_busy && g_ncur >= 0 && (w == VK_UP || w == VK_DOWN)) { int n = g_ncur + (w == VK_UP ? -1 : 1); if (n >= 0 && n < (int)g_nv.size()) MoveRow(g_ncur, n); return 0; } break;
    case WM_APP + 1: {
        if (g_th.joinable()) g_th.join(); KillTimer(h, 1); int k = g_busy; g_busy = 0; EnableWindow(g_find, TRUE);
        if (k == 5) { NamesLoaded(); if (!g_afterLoad.empty()) { g_status = g_afterLoad; g_afterLoad.clear(); } Redraw(); return 0; } if (k == 6 || k == 7) { OpsDone(k); Redraw(); return 0; } if (k == 8) { g_metaHave |= (int)w; if (g_p.cancel) g_status = L"파일 정보 읽기를 멈췄습니다. 읽지 못한 파일은 바꾸지 않습니다."; PlanNames(); return 0; } g_ndirty = g_ndirty || k == 2 || k == 3;
        if (k == 1 || k == 4) {
            if (k == 1 && g_p.cancel && w != 2 && (!g_new || g_new->partial)) { g_stop.on = true; g_stop.stage = g_p.stage; g_stop.done = g_p.done; g_stop.total = g_p.total; g_stop.part.reset(g_new); g_new = nullptr; g_status = L"검사를 멈췄습니다. 이어서 할 수 있습니다."; Redraw(); return 0; }
            if (k == 4 && g_p.cancel) { delete g_new; g_new = nullptr; g_status = L"지난 결과 열기를 멈췄습니다."; Redraw(); return 0; }
            g_r.reset(g_new); g_new = nullptr; if (!g_r) { g_status = w == 2 ? L"메모리가 부족해 멈췄습니다. 폴더를 나누어 검사해 주세요." : k == 4 ? L"지난 결과를 열 수 없습니다. 다시 검사해 주세요." : L"검사를 멈췄습니다."; if (k == 4) DropPast(wstr(g_pastNow)); Redraw(); return 0; } g_scanned = true; g_live = k == 1; if (k == 4 && g_o.keepRule == 5) g_scanSettingsPending = true; g_top = 0; BuildRows(false); Recount();
            int look = 0; for (auto& g : g_r->groups) { bool can = false; for (int i : g.items) can |= g_r->items[i].can; look += !can; }
            g_status = (g_selCount ? L"바로 정리할 파일 " + NumText(g_selCount) + L"개를 골라 두었습니다" : wstr(L"자동으로 고른 파일은 없습니다")) + (look ? L" · 직접 볼 묶음 " + NumText(look) + L"개" : L"") + L" · 파일 " + NumText(g_r->files) + L"개 검사, " + std::to_wstring((GetTickCount() - g_t0 + 500) / 1000) + L"초"; if (k == 4) g_status = L"지난 결과입니다 (" + TimeText(g_r->when) + L"). 새 파일까지 보려면 [다시 검사]를 누르세요."; else if (!g_cmp.empty()) { if (g_cmp.size() == 2) g_status = L"고른 두 파일을 비교했습니다."; else g_status = L"고른 파일 " + NumText(g_cmp.size()) + L"개 안에서만 찾았습니다" + (g_selCount ? L" · 바로 정리할 파일 " + NumText(g_selCount) + L"개를 골라 두었습니다" : wstr(L"")); } if (k == 1) KeepLast(); if (k == 1 && g_r->thumbDirs) g_status += L" · 썸네일 폴더 " + NumText(g_r->thumbDirs) + L"개 건너뜀"; if (k == 1 && g_r->groups.empty() && g_r->files == 0) Ask(L"검사할 파일이 없습니다.", L"고른 폴더가 비어 있거나, 옵션에서 건너뛰기로 한 폴더뿐입니다.", MB_ICONINFORMATION); if (!g_r->errors.empty()) g_status += L" · 읽지 못한 것 " + NumText(g_r->errors.size()) + L"개"; if (g_r->badImages) g_status += L" · 이 PC에서 열 수 없는 사진 " + NumText(g_r->badImages) + L"개는 똑같은 파일만 비교"; if (g_r->cloud) g_status += L" · 내려받지 않은 클라우드 파일 " + NumText(g_r->cloud) + L"개는 건너뜀";
            if (k == 4 && !g_cmp.empty() && (g_r->fresh || g_r->lost)) { DoScan(); return 0; }  // 비교한 파일을 고쳤으면 바로 다시 비교
            if (k == 4 && (g_r->fresh || g_r->lost)) {  // 앱을 끈 사이 폴더가 달라졌음
                Redraw(); UpdateWindow(h); wstr s = g_r->fresh ? L"새로 생기거나 고친 파일 " + NumText(g_r->fresh) + L"개\n" : L""; if (g_r->lost) s += L"없어지거나 고친 파일 " + NumText(g_r->lost) + L"개\n"; s += L"\n없어지거나 고친 파일은 목록에서 이미 뺐습니다." + wstr(g_pastPart ? L"\n찾을 수 없는 폴더가 있습니다. USB나 외장하드라면 꽂고 다시 여세요. 기록은 그대로 둡니다." : L"") + wstr(g_r->fresh ? L" 새 파일까지 비교하려면 다시 검사해야 합니다." : L"") + L"\n\n지금 다시 검사할까요?";
                if (Ask(L"지난 검사 뒤에 폴더의 파일이 달라졌습니다.", s, MB_YESNO | MB_ICONINFORMATION | (g_r->fresh ? 0 : MB_DEFBUTTON2)) == IDYES) { DoScan(); return 0; }
            }
        } else {
            MoveReport& q = g_rep; if (k == 2) { DupSelect::RestoreHeld(*g_r, g_moveHeld); g_moveHeld.clear(); std::vector<char> gone(g_r->items.size(), 0); for (int i : q.movedItems) gone[i] = 1; Prune(*g_r, gone, q.staleItems);
                BuildRows(false); Recount(); KeepLast(); }
            else { if (!g_pastNow.empty()) DropPast(wstr(g_pastNow)); ClearResult(); g_cmp.clear(); }  // 되돌리면 지난 결과는 맞지 않으므로 버림
            g_status = !q.moved ? wstr(k == 2 ? L"옮긴 파일이 없습니다" : L"되돌린 파일이 없습니다") : NumText(q.moved) + (k == 2 ? L"개를 보관 폴더로 옮겼습니다 (" : L"개를 원래 자리로 되돌렸습니다 (") + SizeText(q.bytes) + L")"; if (k == 2 && q.moved && !g_p.cancel) g_status += L" · 일괄 선택/보관 관리에서 확인 가능"; if (g_p.cancel) g_status = (k == 2 ? L"중간에 멈췄습니다. 나머지는 그대로 있습니다 · " : L"중간에 멈췄습니다. 나머지는 [되돌리기]로 이어서 할 수 있습니다 · ") + g_status; Redraw(); UpdateWindow(h);
            if (!q.errors.empty()) Ask(g_status, (q.failed ? L"옮기지 못함 " + NumText(q.failed) + L"개\n" : L"") + (q.skipped ? L"안전을 위해 건너뜀 " + NumText(q.skipped) + L"개\n" : L"") + L"\n" + ErrList(q.errors), MB_ICONWARNING);
            if (g_mode) { g_afterLoad = g_status; LoadNames(); }
        } Redraw(); return 0; }
    case WM_APP + 3: { u64* q = (u64*)l; if (!g_busy && !g_scanned) { if (!g_mode) g_status = L"보관 폴더에 옮겨 둔 파일 " + NumText(q[0]) + L"개(" + SizeText(q[1]) + L")가 있습니다. 확인한 뒤 비우면 공간이 생깁니다."; Redraw(); } delete[] q; return 0; }
    case WM_APP + 2: { Pic* x = (Pic*)l; bool used = false; for (auto& q : g_pics) if (q.path == x->path && q.mode == x->mode && !q.ready) { q = *x; used = true; } if (!used && x->b) DeleteObject(x->b); delete x; Redraw(); return 0; }
    case WM_ACTIVATE: if (LOWORD(w) != WA_INACTIVE) PostMessageW(h, WM_APP + 4, 0, 0); break;
    case WM_APP + 4: Refresh(); return 0;
    case WM_COPYDATA: { auto* d = (COPYDATASTRUCT*)l; if (d->dwData != 0x59464331 || !d->lpData || d->cbData > (4u << 20)) return FALSE; if (g_busy || !IsWindowEnabled(h)) { g_status = L"지금 하는 일이 끝난 뒤에 다시 넣어 주세요."; Redraw(); return TRUE; } auto* s = new wstr((const wchar_t*)d->lpData, d->cbData / 2); if (!PostMessageW(h, WM_APP + 5, 0, (LPARAM)s)) delete s; return TRUE; }
    case WM_APP + 5: { std::unique_ptr<wstr> s((wstr*)l); std::vector<wstr> v; size_t i = 0; while (i < s->size()) { size_t e = s->find(L'\n', i); if (e == wstr::npos) e = s->size(); if (e > i) v.push_back(s->substr(i, e - i)); i = e + 1; } if (!v.empty() && !g_busy) AddMany(v); return 0; }
    case WM_SETTINGCHANGE: if (g_theme == 0) { ApplyTheme(); Redraw(); } break;
    case WM_CLOSE: if (g_busy >= 2 && g_busy != 4 && g_busy != 5 && g_busy != 8 && Ask(L"파일을 옮기는 중입니다. 멈추고 끝낼까요?", L"이미 옮긴 파일은 나중에 되돌릴 수 있습니다.", MB_OKCANCEL | MB_ICONWARNING) != IDOK) return 0; g_p.cancel = true; if (g_th.joinable()) g_th.join(); KeepLast(); SaveSettings(); DestroyWindow(h); return 0;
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
    LoadSettings(); LoadWho(); ApplyTheme(); WNDCLASSW wc = {}; wc.style = CS_DBLCLKS; wc.lpfnWndProc = Proc; wc.hInstance = hi; wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1)); wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.lpszClassName = L"YamoonFileCleaner"; RegisterClassW(&wc);
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT, ww = S(1320), hh = S(820), mx = 0; int a[5]; if (swscanf(IniGet(L"window", L"").c_str(), L"%d,%d,%d,%d,%d", a, a + 1, a + 2, a + 3, a + 4) == 5) { RECT r = RC(a[0] - 100000, a[1] - 100000, a[0] - 100000 + a[2], a[1] - 100000 + a[3]); if (MonitorFromRect(&r, MONITOR_DEFAULTTONULL)) { x = r.left; y = r.top; ww = a[2]; hh = a[3]; mx = a[4]; } } else { RECT r; SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0); ww = std::min(ww, W(r)); hh = std::min(hh, H(r)); }
    g_wnd = CreateWindowExW(WS_EX_ACCEPTFILES, L"YamoonFileCleaner", kApp, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y, ww, hh, nullptr, nullptr, hi, nullptr); g_find = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, g_wnd, nullptr, hi, nullptr); SendMessageW(g_find, WM_SETFONT, (WPARAM)g_f, 0); SendMessageW(g_find, 0x1501 /*EM_SETCUEBANNER*/, FALSE, (LPARAM)L"이름·폴더 찾기"); g_editProc = (WNDPROC)SetWindowLongPtrW(g_find, GWLP_WNDPROC, (LONG_PTR)FindProc); MakeEds(); ApplyTheme();
    int n = 0; LPWSTR* v = CommandLineToArgvW(GetCommandLineW(), &n); std::vector<wstr> ad; for (int i = 1; i < n; ++i) ad.push_back(v[i]); LocalFree(v); ShowWindow(g_wnd, mx ? SW_SHOWMAXIMIZED : show); if (!ad.empty()) AddMany(ad); CountLeft();
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); } G::GdiplusShutdown(tk); CoUninitialize(); return 0;
}
