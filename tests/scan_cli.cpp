// 시험용 명령줄: scan_cli <옵션> 폴더... → 결과를 UTF-8로 출력
#include "../src/scan.h"
#include "../src/dup_select.h"
#include <cstdio>
#include <thread>
static void P(const wstr& s) { int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr); std::string o(n, 0); WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &o[0], n, nullptr, nullptr); fwrite(o.data(), 1, o.size(), stdout); fputc('\n', stdout); }
int wmain(int c, wchar_t** v) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED); Options o; o.minSize = 1; u64 mstop = 0; int stopAt = 0; u64 stopN = 0; bool mv = false, undo = false, quiet = false, cmp = false; int kind = 0; wstr last, pickTest, scopeTest;
    for (int i = 1; i < c; ++i) { wstr a = v[i];
        if (a.compare(0, 7, L"--pick=") == 0) pickTest = a.substr(7); else if (a.compare(0, 8, L"--scope=") == 0) scopeTest = a.substr(8); else if (a == L"--move") mv = true; else if (a.compare(0, 11, L"--skipname=") == 0) o.skipName = a.substr(11); else if (a.compare(0, 11, L"--dropname=") == 0) o.dropName = a.substr(11); else if (a.compare(0, 8, L"--mstop=") == 0) mstop = _wcstoui64(a.c_str() + 8, nullptr, 10); else if (a.compare(0, 7, L"--stop=") == 0) { stopAt = _wtoi(a.c_str() + 7); size_t q = a.find(L','); if (q != wstr::npos) stopN = _wcstoui64(a.c_str() + q + 1, nullptr, 10); } else if (a == L"--undo") undo = true; else if (a == L"--quiet") quiet = true; else if (a == L"--protect") kind = 1; else if (a == L"--cmp") cmp = true; else if (a.compare(0, 7, L"--last=") == 0) last = a.substr(7); else if (a == L"--skip") kind = 2;
        else if (a.compare(0, 7, L"--near=") == 0) o.nearLevel = _wtoi(a.c_str() + 7); else if (a.compare(0, 4, L"--q=") == 0) o.quarantine = a.substr(4); else if (a.compare(0, 7, L"--data=") == 0) o.dataDir = a.substr(7);
        else if (a.compare(0, 7, L"--keep=") == 0) o.keepRule = _wtoi(a.c_str() + 7);
        else if (cmp) { o.files.push_back(a); o.nearLevel = 3; } else { o.roots.push_back({a, kind}); kind = 0; } }
    Progress p; MoveReport m;
    if (undo) { for (auto& s : ListSessions(o.quarantine)) { P(L"SESSION " + s.label + L" " + std::to_wstring(s.count)); UndoSession(s.dir, m, p); } P(L"UNDO " + std::to_wstring(m.moved) + L" fail " + std::to_wstring(m.failed)); for (auto& e : m.errors) P(L"  ! " + e); return 0; }
    Result r; DWORD t = GetTickCount(); if (!last.empty() && o.roots.empty()) { if (!LoadResult(last, o, r, p)) { P(L"LOADFAIL"); return 3; } } else { std::thread w; std::atomic<bool> end{false}; if (stopAt) w = std::thread([&] { while (!end && !(p.stage >= stopAt && p.done >= stopN)) std::this_thread::yield(); p.cancel = true; }); bool ok = Scan(o, r, p); end = true; if (w.joinable()) w.join(); p.cancel = false; if (!ok && !r.partial) { P(L"STOPPED"); return 2; } if (r.partial) P(L"PARTIAL"); }
    if (!last.empty() && !o.roots.empty() && !r.partial) SaveResult(r, o.roots, last);
    std::vector<int> held;
    if (!pickTest.empty()) {
        std::vector<char> all(r.items.size(), 1), scope(r.items.size(), 0);
        DupSelect::Apply(r, all, DupSelect::SafeAll, false);
        auto k = pickTest == L"exact" ? DupSelect::ExactOnly : pickTest == L"text" ? DupSelect::TextOnly : pickTest == L"inside" ? DupSelect::InsideOnly : DupSelect::SafeAll;
        DupSelect::Apply(r, all, k, true);
        if (!scopeTest.empty()) {
            for (size_t i = 0; i < r.items.size(); ++i) scope[i] = r.items[i].path.find(scopeTest) != wstr::npos;
            held = DupSelect::HoldOutside(r, scope);
            P(L"HELD " + std::to_wstring(held.size()));
        }
    }
    static const wchar_t* R[] = {L"KEEP", L"EXACT", L"SAME", L"INSIDE", L"NEAR", L"NAME", L"UNPACKED", L"DIFF"};
    P(L"files " + std::to_wstring(r.files) + L" groups " + std::to_wstring(r.groups.size()) + L" ms " + std::to_wstring(GetTickCount() - t) + L" errors " + std::to_wstring(r.errors.size()));
    if (r.fresh || r.lost) P(L"CHANGED " + std::to_wstring(r.fresh) + L" " + std::to_wstring(r.lost));
    if (!quiet) for (auto& g : r.groups) { P(L"GROUP " + wstr(kCatName[g.cat]) + (g.dirs.empty() ? L"" : L" DIRS " + g.dirs[0])); for (int i : g.items) { auto& x = r.items[i]; P(wstr(x.sel ? L" [x] " : L" [ ] ") + R[x.rel] + L"\t" + x.path + L"\t" + x.note + (x.text && x.text->chCount ? L"\t회차 " + std::to_wstring(x.text->chFirst) + L"~" + std::to_wstring(x.text->chLast) + L" 빠짐 " + std::to_wstring(x.text->missing.size()) : L"")); for (auto& s : x.only) P(L"        + " + s); } }
    if (r.badImages) P(L"BADIMG " + std::to_wstring(r.badImages));
    for (auto& e : r.errors) P(L"ERR " + e);
    if (mv) { p.done = 0; std::atomic<bool> end{false}; std::thread w([&] { while (mstop && !end) { if (p.stage == 7 && p.done >= mstop) p.cancel = true; std::this_thread::yield(); } }); struct J { std::thread& w; std::atomic<bool>& e; ~J() { e = true; w.join(); } } j{w, end}; MoveSelected(r, [&](const wstr&) { return o.quarantine; }, m, p); DupSelect::RestoreHeld(r, held); P(L"MOVED " + std::to_wstring(m.moved) + L" fail " + std::to_wstring(m.failed) + L" skip " + std::to_wstring(m.skipped)); for (auto& e : m.errors) P(L"  ! " + e); }
    return 0;
}
