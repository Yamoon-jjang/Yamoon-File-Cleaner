#include "../src/dup_select.h"
#include <cassert>
#include <iostream>
using namespace DupSelect;
static int add(Result& r, Group& g, Rel rel, int base, bool can = false, bool prot = false, Cat cat = C_TEXT) {
    Item x; x.rel = rel; x.base = base; x.can = can; x.prot = prot; x.cat = cat; x.group = 0; x.size = 100;
    if (cat == C_TEXT) x.text = std::make_unique<TextInfo>();
    int i = (int)r.items.size(); g.items.push_back(i); r.items.push_back(std::move(x)); return i;
}
static std::vector<char> full(const Result& r) { return std::vector<char>(r.items.size(), 1); }
static std::vector<int> chosen(const Result& r) { return SelectedItems(r); }
int main() {
    Result r; Group g;
    add(r,g,R_KEEP,-1,false,true); // protected keeper
    add(r,g,R_EXACT,0,true);
    add(r,g,R_SAME,0,true); // strict plain text
    add(r,g,R_INSIDE,0,true);
    add(r,g,R_SAME,0,false); // punctuation/format differs
    add(r,g,R_NEAR,0,false);
    add(r,g,R_NAME,0,false);
    add(r,g,R_EXACT,0,false); // program / manual-only
    add(r,g,R_EXACT,0,true,true); // protected even if stale can
    add(r,g,R_SAME,0,true,false,C_IMG);
    add(r,g,R_SAME,0,false,false,C_TEXT); r.items.back().text->plain = false;
    add(r,g,R_UNPACKED,-1,false);
    r.groups.push_back(std::move(g));
    auto all=full(r);
    Apply(r,all,SafeAll,false);
    Apply(r,all,ExactOnly,true,true); assert((chosen(r)==std::vector<int>{1}));
    Apply(r,all,TextOnly,true,true); assert((chosen(r)==std::vector<int>{2}));
    Apply(r,all,InsideOnly,true,true); assert((chosen(r)==std::vector<int>{3}));
    Apply(r,all,SafeAll,true,true); assert((chosen(r)==std::vector<int>{1,2,3,9}));
    std::vector<char> filt(r.items.size(),0); filt[1]=filt[3]=1;
    Apply(r,filt,SafeAll,false); assert((chosen(r)==std::vector<int>{2,9}));
    Apply(r,filt,SafeAll,true); assert((chosen(r)==std::vector<int>{1,2,3,9}));
    assert((SelectedItems(r,&filt)==std::vector<int>{1,3}));
    auto held=HoldOutside(r,filt); assert((held==std::vector<int>{2,9}) && (chosen(r)==std::vector<int>{1,3}));
    RestoreHeld(r,held); assert((chosen(r)==std::vector<int>{1,2,3,9}));
    Apply(r,all,SafeAll,false); assert(chosen(r).empty());
    Apply(r,filt,ExactOnly,true); assert((chosen(r)==std::vector<int>{1}));
    assert(Matches(r.items[1],Exact) && !Matches(r.items[2],Exact));
    assert(Matches(r.items[4],TextSame) && !Eligible(r.items[4],TextOnly));
    assert(Matches(r.items[1],Selected) && !Matches(r.items[3],Selected));
    // Mixed group: the exact/body filter shows only matching rows and their direct reference.
    std::vector<char> justExact(r.items.size(),0); justExact[1]=1;
    assert((DisplayItems(r,r.groups[0],justExact,Exact)==std::vector<int>{0,1}));
    assert(DisplayItems(r,r.groups[0],justExact,All)==r.groups[0].items);
    std::vector<char> justBody(r.items.size(),0); justBody[2]=1;
    assert((DisplayItems(r,r.groups[0],justBody,TextSame)==std::vector<int>{0,2}));
    assert(AfterSelectionView(r,Selected)==Selected);
    Apply(r,all,SafeAll,false);
    assert(AfterSelectionView(r,Selected)==All && AfterSelectionView(r,Exact)==Exact);

    // Mixed chain: do not select a byte-identical child if its only exact witness was selected
    // and the next link is only similar. Keep manual selection unchanged.
    Result m; Group mg; add(m,mg,R_KEEP,-1); add(m,mg,R_NEAR,0,false);
    add(m,mg,R_EXACT,1,true); m.items[1].sel = true; m.groups.push_back(std::move(mg));
    auto z=Apply(m,full(m),ExactOnly,true); assert(z.skipped==1 && (chosen(m)==std::vector<int>{1}));
    Apply(m,full(m),ExactOnly,true,true); assert((chosen(m)==std::vector<int>{2}));
    // Exact chain with final exact survivor: safe to select both duplicates.
    Result a; Group ag; add(a,ag,R_KEEP,-1); add(a,ag,R_EXACT,0,true); add(a,ag,R_EXACT,1,true);
    a.groups.push_back(std::move(ag)); Apply(a,full(a),ExactOnly,true,true); assert((chosen(a)==std::vector<int>{1,2}));
    // Malformed cycle or missing keeper cannot auto-select every copy.
    Result c; Group cg; add(c,cg,R_EXACT,1,true); add(c,cg,R_EXACT,0,true); c.groups.push_back(std::move(cg));
    // Cycle is not a valid engine result: a conservative skip must leave at least one.
    Apply(c,full(c),ExactOnly,true); assert(chosen(c).size()<2);
    // Very large group, independent of visible row/scroll position.
    Result b; Group bg; add(b,bg,R_KEEP,-1);
    for (int i=0;i<10000;++i) add(b,bg,R_EXACT,0,true);
    b.groups.push_back(std::move(bg)); Apply(b,full(b),ExactOnly,true,true); assert(chosen(b).size()==10000);
    std::vector<char> half(b.items.size(),0); for (int i=1;i<=5000;++i) half[i]=1;
    Apply(b,half,SafeAll,false); assert(chosen(b).size()==5000 && SelectedItems(b,&half).empty());
    Apply(b,half,ExactOnly,true); assert(chosen(b).size()==10000 && SelectedItems(b,&half).size()==5000);
    // Four and three file groups: an existing check in each, then select the rest.
    Result m4; Group g4, g3, g2;
    add(m4,g4,R_KEEP,-1); add(m4,g4,R_EXACT,0,true); add(m4,g4,R_NEAR,0); add(m4,g4,R_NAME,0);
    add(m4,g3,R_KEEP,-1); add(m4,g3,R_EXACT,4,true); add(m4,g3,R_NEAR,4);
    add(m4,g2,R_KEEP,-1); add(m4,g2,R_NEAR,7);
    m4.groups.push_back(std::move(g4)); m4.groups.push_back(std::move(g3)); m4.groups.push_back(std::move(g2));
    m4.items[1].sel = m4.items[5].sel = true;
    std::vector<char> selectedView(m4.items.size(),0); selectedView[1]=selectedView[5]=1;
    auto narrow = PlanExceptKeeper(m4,selectedView,false); assert(narrow.add.empty());
    auto rest = PlanExceptKeeper(m4,selectedView,true);
    assert(rest.groups==2 && rest.outside==3 && rest.review==3 && rest.nameOnly==1);
    assert((rest.add==std::vector<int>{2,3,6}));
    // Preview/cancel must not alter any existing checks.
    assert((chosen(m4)==std::vector<int>{1,5}));
    ApplyExceptKeeper(m4,rest); assert((chosen(m4)==std::vector<int>{1,2,3,5,6}));
    assert(PlanExceptKeeper(m4,selectedView,true).add.empty());
    std::vector<char> onlyOne(m4.items.size(),0); onlyOne[8]=1;
    auto more=PlanExceptKeeper(m4,onlyOne,false); assert((more.add==std::vector<int>{8}) && more.outside==0);
    ApplyExceptKeeper(m4,more); assert(!m4.items[0].sel && !m4.items[4].sel && !m4.items[7].sel);
    // Clear, then reselect all groups, without requiring prior checks.
    Apply(m4,full(m4),SafeAll,false); auto again=PlanExceptKeeper(m4,full(m4),true);
    assert(again.groups==3 && again.add.size()==6); ApplyExceptKeeper(m4,again); assert(chosen(m4).size()==6);

    // A selected keeper means user's preservation choice is ambiguous: leave entire group as-is.
    Result k; Group kg; add(k,kg,R_KEEP,-1); add(k,kg,R_NEAR,0); add(k,kg,R_EXACT,0,true);
    k.groups.push_back(std::move(kg)); k.items[0].sel=true;
    auto kp=PlanExceptKeeper(k,full(k),true); assert(kp.add.empty() && kp.skippedGroups==1 && (chosen(k)==std::vector<int>{0}));

    // Protected, separately shot, different, program parts, folder groups, and standalone unpacked.
    Result e; Group eg, folder, unpacked;
    add(e,eg,R_KEEP,-1,false,true); add(e,eg,R_NEAR,0,false,true);
    add(e,eg,R_NEAR,0); e.items.back().otherShot=true;
    add(e,eg,R_DIFF,0); add(e,eg,R_EXACT,0,false);
    add(e,eg,R_SAME,0,false); e.items.back().note=L"프로그램 폴더 안";
    add(e,eg,R_EXACT,3,true); // descendant of an explicitly different item
    add(e,eg,R_NEAR,0); add(e,eg,R_EXACT,7,true); // valid chain across a near link
    add(e,folder,R_KEEP,-1); add(e,folder,R_EXACT,9,true); folder.dirs={L"a",L"b"};
    add(e,unpacked,R_UNPACKED,-1);
    e.groups.push_back(std::move(eg)); e.groups.push_back(std::move(folder)); e.groups.push_back(std::move(unpacked));
    auto ep=PlanExceptKeeper(e,full(e),true);
    assert((ep.add==std::vector<int>{7,8}) && ep.review==2 && ep.skippedGroups==2 && ep.excluded==6);
    ApplyExceptKeeper(e,ep); assert((chosen(e)==std::vector<int>{7,8}));
    // Scope applies to files, not just visible group headers, unless wholeGroup was requested.
    Apply(e,full(e),SafeAll,false); std::vector<char> scoped(e.items.size(),0); scoped[8]=1;
    ep=PlanExceptKeeper(e,scoped,false);
    assert((ep.add==std::vector<int>{8}) && ep.review==0 && ep.outside==0);
    // Broken base links and cycles cannot select files without a real surviving reference.
    Result bad; Group badg; add(bad,badg,R_KEEP,-1); add(bad,badg,R_NEAR,2); add(bad,badg,R_NEAR,1); add(bad,badg,R_NEAR,99);
    bad.groups.push_back(std::move(badg));
    auto bp=PlanExceptKeeper(bad,full(bad),true); assert(bp.add.empty() && bp.excluded==3);
    // Long lists: no reliance on scrolling, visibility, or group size.
    Apply(b,full(b),SafeAll,false); auto big=PlanExceptKeeper(b,full(b),true);
    assert(big.groups==1 && big.add.size()==10000 && big.review==0);
    ApplyExceptKeeper(b,big); assert(chosen(b).size()==10000 && !b.items[0].sel);
    std::cout<<"Selection tests passed (mixed groups, protections, scope, reset, group-wide selection, 10000 items)\n";
}
