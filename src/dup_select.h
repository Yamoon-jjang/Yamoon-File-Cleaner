// 중복 정리 UI의 선택 범위와 자동 선택. 검출·이동·복구 엔진은 변경하지 않음.
#pragma once
#include "scan.h"
#include <algorithm>
#include <unordered_set>
namespace DupSelect {
enum View { All, Auto, Review, NoOtherShot, Exact, TextSame, Inside, Selected, ViewCount };
enum Pick { SafeAll, ExactOnly, TextOnly, InsideOnly };
inline bool Matches(const Item& x, int view) {
    switch (view) {
    case Auto: return x.can && !x.prot;
    case Review: return !x.can && x.rel != R_KEEP;
    case NoOtherShot: return !x.otherShot && x.rel != R_KEEP;
    case Exact: return x.rel == R_EXACT;
    case TextSame: return x.rel == R_SAME && x.cat == C_TEXT;
    case Inside: return x.rel == R_INSIDE;
    case Selected: return x.sel && !x.prot;
    default: return true;
    }
}
// 선택 보기에서 마지막 체크를 해제해도 검사 결과가 사라지지 않는다.
inline int AfterSelectionView(const Result& r, int view) {
    if (view != Selected) return view;
    for (const auto& g : r.groups) for (int i : g.items)
        if (r.items[i].sel && !r.items[i].prot) return Selected;
    return All;
}
// 판정 필터: 해당 항목과 직접 비교 짝만 표시. 폴더 묶음은 기존 전체 표시를 유지.
inline std::vector<int> DisplayItems(const Result& r, const Group& g, const std::vector<char>& scope, int view) {
    if (view == All || !g.dirs.empty()) return g.items;
    std::unordered_set<int> wanted;
    for (int i : g.items) if (i >= 0 && (size_t)i < scope.size() && scope[i]) {
        wanted.insert(i); int base = r.items[i].base;
        if (base >= 0 && (size_t)base < r.items.size()) wanted.insert(base);
    }
    std::vector<int> shown; for (int i : g.items) if (wanted.count(i)) shown.push_back(i);
    return shown;
}
inline bool Eligible(const Item& x, Pick p) {
    if (x.prot || !x.can || x.base < 0) return false;
    if (x.rel != R_EXACT && x.rel != R_SAME && x.rel != R_INSIDE) return false;
    if (p == ExactOnly) return x.rel == R_EXACT;
    if (p == TextOnly) return x.rel == R_SAME && x.cat == C_TEXT && x.text && x.text->plain;
    if (p == InsideOnly) return x.rel == R_INSIDE;
    return true;
}
inline bool In(const std::vector<char>& scope, int i) {
    return i >= 0 && (size_t)i < scope.size() && scope[i];
}
// 후보가 직접 또는 검증된 관계 사슬을 통해 선택되지 않은 짝을 갖는지 확인.
// 마지막 검사 이후 바뀐 파일 확인과 실제 이동은 기존 MoveSelected가 맡는다.
inline bool Witness(const Result& r, int i, const std::vector<char>& chosen, Pick p) {
    for (size_t n = 0; n < r.items.size() && n < 1000; ++n) {
        if (i < 0 || (size_t)i >= r.items.size()) return false;
        const Item& x = r.items[i];
        if (x.base < 0 || (size_t)x.base >= r.items.size() || x.base == i) return false;
        if (!x.can || (x.rel != R_EXACT && x.rel != R_SAME && x.rel != R_INSIDE)) return false;
        if (p == ExactOnly && x.rel != R_EXACT) return false;
        if (p == TextOnly && x.rel != R_EXACT && (x.rel != R_SAME || x.cat != C_TEXT)) return false;
        if (!In(chosen, x.base)) return true;
        i = x.base;
    }
    return false;
}
struct Change { int added = 0, removed = 0, skipped = 0; };
// 명시적으로 선택한 범위 밖 상태와 보호 파일은 절대로 새로 체크하지 않는다.
// replace=true는 기존 전체/현재 범위 자동 추천 재선택과 같은 의미, false는 추가 선택.
inline Change Apply(Result& r, const std::vector<char>& scope, Pick p, bool select, bool replace = false) {
    Change z; std::vector<char> old(r.items.size()), want(r.items.size()), candidate(r.items.size());
    for (const auto& g : r.groups) for (int i : g.items) {
        const Item& x = r.items[i]; old[i] = want[i] = x.sel && !x.prot;
        if (!In(scope, i)) continue;
        if (!select || replace) want[i] = false;
        if (select && Eligible(x, p) && !want[i]) candidate[i] = want[i] = true;
    }
    // 모든 후보를 먼저 세운 뒤 최종 상태에서 보존 짝을 확인한다. 실패하면 그 후보만 뺀다.
    for (const auto& g : r.groups) for (int i : g.items)
        if (candidate[i] && !Witness(r, i, want, p)) { want[i] = false; ++z.skipped; }
    for (const auto& g : r.groups) for (int i : g.items) {
        if (!In(scope, i)) continue;
        auto& x = r.items[i]; bool on = want[i] && !x.prot;
        z.added += on && !old[i]; z.removed += !on && old[i]; x.sel = on;
    }
    return z;
}
inline std::vector<int> SelectedItems(const Result& r, const std::vector<char>* scope = nullptr) {
    std::vector<int> v;
    for (const auto& g : r.groups) for (int i : g.items)
        if (r.items[i].sel && !r.items[i].prot && (!scope || In(*scope, i))) v.push_back(i);
    return v;
}
// 처리 범위를 고른 뒤에만 사용. 범위 밖 체크를 잠시 멈추고 원래 그대로 되돌린다.
inline std::vector<int> HoldOutside(Result& r, const std::vector<char>& chosen) {
    std::vector<int> held;
    for (int i : SelectedItems(r)) if (!In(chosen, i)) { held.push_back(i); r.items[i].sel = false; }
    return held;
}
inline void RestoreHeld(Result& r, const std::vector<int>& held) {
    for (int i : held) if (i >= 0 && (size_t)i < r.items.size() && !r.items[i].prot) r.items[i].sel = true;
}

}
