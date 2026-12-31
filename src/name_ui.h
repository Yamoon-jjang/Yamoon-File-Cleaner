// 이름 변경 UI의 범위·미리보기 안전 규칙. 실제 이름 계산/이동 엔진과 별도.
#pragma once
#include "rename.h"
namespace NameUi {
inline bool Changed(const NameFile& f) { return f.on && (f.st == NS_CHANGE || f.st == NS_NUMBER); }
inline bool SamePreview(const std::vector<NameFile>& a, const std::vector<NameFile>& b, const std::vector<char>* scope = nullptr) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (scope && (i >= scope->size() || !(*scope)[i])) continue;
        if (Changed(a[i]) != Changed(b[i])) return false;
        if (Changed(a[i]) && (a[i].path() != b[i].path() || a[i].out != b[i].out || a[i].st != b[i].st)) return false;
    }
    return true;
}
inline bool Incomplete(const Step& s, wstr& why) {
    if (!s.on) return false;
    if (!StepOk(s, why)) return true;
    auto blank = [](const wstr& x) { return x.empty(); };
    if ((s.op == OP_REPLACE || (s.op == OP_REMOVE && s.n[0] == RM_TEXT) || s.op == OP_REGEX) && blank(s.t[0])) why = L"찾거나 지울 글자를 입력하세요.";
    else if ((s.op == OP_INSERT || s.op == OP_TEMPLATE || s.op == OP_LIST) && blank(s.t[0])) why = L"사용할 이름 또는 글자를 입력하세요.";
    else if (s.op == OP_REMOVE && (s.n[0] == RM_BEFORE || s.n[0] == RM_AFTER || s.n[0] == RM_BETWEEN) && (blank(s.t[0]) || (s.n[0] == RM_BETWEEN && blank(s.t[1])))) why = L"기준 글자를 입력하세요.";
    else if (s.op == OP_INSERT && s.n[0] > 2 && blank(s.t[1])) why = L"기준 글자를 입력하세요.";
    else if (s.op == OP_MATCH && s.n[0] == 2 && (blank(s.t[0]) || blank(s.t[1]))) why = L"비교할 확장자 두 가지를 입력하세요.";
    else if (s.op == OP_EXT && (s.n[0] == 2 || s.n[0] == 3) && blank(s.t[0])) why = L"확장자를 입력하세요.";
    else if (s.condK != CK_NONE && blank(s.condT)) why = L"적용 조건을 입력하거나 조건 사용을 끄세요.";
    else return false;
    return true;
}
}
