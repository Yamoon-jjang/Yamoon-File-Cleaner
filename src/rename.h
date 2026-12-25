// 야문 파일 정리기 - 이름 짓기 엔진 (파일을 건드리지 않고 '바뀔 이름'만 계산함. 실제로 바꾸는 일은 scan.cpp 의 RunOps)
// 새 방법을 더할 때: Op 에 하나, OneStep() 에 계산 하나, main.cpp 의 Fields() 에 칸 하나
#pragma once
#include "scan.h"
#include <unordered_map>
#include <unordered_set>

// 순서를 바꾸면 저장한 조합이 달라지므로 새 것은 끝에 더할 것
enum Op { OP_REPLACE, OP_REMOVE, OP_INSERT, OP_SHIFT, OP_CASE, OP_TIDY, OP_NUMBER, OP_PAD, OP_EPISODE, OP_DATE, OP_TEMPLATE, OP_SPLIT, OP_LIST, OP_MATCH, OP_FIX, OP_EXT, OP_REGEX, OP_TAIL, OP_NOVEL, OP_N };
extern const wchar_t* const kOpName[OP_N];
enum RemoveMode { RM_BRACKET, RM_TEXT, RM_COPY, RM_DIGIT, RM_SYMBOL, RM_FRONT, RM_BACK, RM_AT, RM_BEFORE, RM_AFTER, RM_BETWEEN, RM_HANGUL, RM_LATIN, RM_HAN, RM_KANA, RM_KEEP, RM_ALL, RM_ONLYNUM };
enum CondKind { CK_NONE, CK_HAS, CK_NOT, CK_EXT, CK_SIZE, CK_DATE };
struct Step {
    int op = OP_REPLACE; bool on = true;
    wstr t[2]; int n[8] = {};
    int scope = 0;                 // 0 이름만, 1 확장자만, 2 확장자까지
    int condK = CK_NONE; wstr condT;
};
Step NewStep(int op); std::vector<Step> NovelSteps();  // 소설 이름 정리
wstr StepText(const Step& s);      // 한 줄 설명
bool StepOk(const Step& s, wstr& why);
std::string PackStep(const Step& s); bool UnpackStep(const std::string& l, Step& s);

struct NameMeta { SYSTEMTIME shot = {}; int w = 0, h = 0, track = 0, epFrom = 0, epTo = 0, epCount = 0; wstr artist, title, album, ext, camera; };  // ext: 속을 보고 알아낸 진짜 확장자. ep: 본문에서 읽은 첫 회차, 마지막 회차, 개수
enum NameState { NS_SAME, NS_OFF, NS_CHANGE, NS_NUMBER, NS_BAD };  // 그대로, 고르지 않음, 바뀜, 겹쳐서 번호를 붙임, 바꿀 수 없음
struct NameFile {
    wstr dir, name; u64 size = 0, mtime = 0, ctime = 0; bool isDir = false, on = true; Cat cat = C_ETC; int root = 0;
    std::shared_ptr<NameMeta> meta; bool hand = false; wstr who; wstr handName;  // 목록에서 직접 고친 이름. who: 형식 맞추기가 알아낸 작가
    wstr out, msg; int st = NS_SAME;
    wstr path() const { return dir + (dir.empty() || dir.back() == L'\\' ? L"" : L"\\") + name; }
};
typedef std::unordered_map<wstr, std::unordered_set<wstr>> DirNames;  // 폴더(소문자) → 그 안의 모든 이름(소문자)
enum { META_SHOT = 1, META_SIZE = 2, META_MUSIC = 4, META_EXT = 8, META_CAM = 16, META_EPI = 32, META_EPIALL = 64 };  // EPI: 이름이 1-00 인 글만, EPIALL: 모든 글
bool EpiBlank(const wstr& name);  // 마지막 회차가 1-00, 1-N 처럼 비어 있는가
int NeedMeta(const std::vector<Step>& s);
void MakeNames(std::vector<NameFile>& f, const std::vector<Step>& s, const DirNames& all, int clash = 0);  // clash: 이름이 겹치면 0 (2)를 붙임, 1 _2를 붙임, 2 바꾸지 않음
wstr BadName(const wstr& n);       // 윈도우에서 쓸 수 없는 이름이면 까닭

extern const wchar_t kNovelExt[]; extern const wchar_t* const kNovelForm[];  // 소설로 보는 확장자, 미리 정한 형식 다섯
bool NovelPair(const wstr& name, wstr& a, wstr& b); bool NovelChoice(const wstr& name, wstr& a, wstr& b);
extern std::unordered_set<wstr> g_knownWho; wstr NovelKey(const wstr& name);  // 전에 이름을 바꾸며 알아낸 작가들. 바꾼 뒤에도 "가 - 나" 가운데 어느 쪽이 작가인지 알 수 있게 함
void NovelFolders(const std::vector<wstr>& names, std::vector<std::pair<wstr, wstr>>& out);
std::vector<std::pair<size_t, size_t>> LostText(const wstr& a, const wstr& b);  // 지금 이름에서 없어지는 글자의 자리

// scan.cpp
const void* NameRegex(const wstr& s, bool cs, wstr* why);  // std::wregex. 틀리면 nullptr
wstr SimplifyText(const wstr& s); bool DropCopyMark(wstr& s); wstr LowerText(const wstr& s); wstr SafeName(const wstr& s);
struct ListReport { u64 prot = 0, cloud = 0; std::vector<wstr> errors; };
bool ListNames(const Options& o, bool dirs, std::vector<NameFile>& out, DirNames& all, ListReport& rep, Progress& p);
void LoadMeta(std::vector<NameFile>& f, int need, Progress& p);
