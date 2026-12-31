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
    std::cout<<"Selection tests passed (mixed groups, protections, scope, reset, 10000 items)\n";
}
