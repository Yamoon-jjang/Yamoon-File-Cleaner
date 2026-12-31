// 야문 파일 정리기 - 찾기·옮기기·되돌리기 엔진 (화면과 분리)
// 바뀔 이름을 계산하는 부분은 rename.*, 구성은 '개발 메모.txt' 참고
#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
typedef std::wstring wstr;
typedef uint64_t u64;
typedef uint32_t u32;

enum Cat { C_IMG, C_TEXT, C_ARC, C_MEDIA, C_ETC, C_N };
extern const wchar_t* const kCatName[C_N];
// 비교 상대(base)와의 관계
enum Rel { R_KEEP, R_EXACT, R_SAME, R_INSIDE, R_NEAR, R_NAME, R_UNPACKED, R_DIFF };
enum { ROOT_SCAN = 0, ROOT_PROTECT = 1, ROOT_SKIP = 2 };
struct Root { wstr path; int kind = ROOT_SCAN; };

struct Options {
    std::vector<wstr> files;  // 비어 있지 않으면 폴더 대신 이 파일들끼리만 비교 (둘이면 달라도 결과를 보여 줌)
    std::vector<Root> roots;
    bool sub = true, cats[C_N] = {true, true, true, true, true};
    int nearLevel = 2;      // 0 찾지 않음, 1 거의 같은 것만, 2 비슷한 것까지, 3 넓게
    bool byName = true;     // 본문은 다르지만 이름·회차가 겹치는 것도 보여 줌
    int keepRule = 0;       // 0 자동 추천, 1 최근 파일, 2 오래된 파일, 3 폴더 목록 위쪽, 4 경로가 짧은 파일, 5 큰 파일 우선
    u64 minSize = 1024;
    bool skipProgram = true;
    wstr skipName, dropName;  // 정규식: 건너뛸 파일·폴더 이름 / 이름을 견줄 때 지울 부분
    wstr quarantine;        // 직접 고른 보관 폴더 (검사에서 뺌)
    wstr dataDir;           // 기억 파일(다시 검사할 때 빠르게)을 두는 곳. 비우면 쓰지 않음
    std::vector<u64> ignored; // '중복 아님'으로 표시한 짝 (정렬됨)
};

struct TextInfo {
    u64 chars = 0, h1 = 0, h2 = 0, s1 = 0, s2 = 0;  // h: 글자만, s: 기호·숫자 줄까지 모두 (Strict)
    bool broken = false;    // 읽지 못한 글자가 있음
    bool plain = true;      // 글자뿐인 형식(txt·cap·md). 문서·전자책은 그림·서식이 따로 있음
    int script = 0;         // 1 한글, 2 한자, 3 가나, 4 로마자
    int chFirst = 0, chLast = 0, chCount = 0;
    std::vector<int> missing;
    wstr enc, head;
};
struct ImageInfo {
    int w = 0, h = 0, bpp = 0;
    bool multi = false, flat = false, metaKnown = false;
    u64 phash = 0, p1 = 0, p2 = 0, metaLen = 0, metaHash = 0;
    char shot[24];          // 찍은 시각(소수 초 포함). 모르면 빈 글
    unsigned char thumb[16 * 16 * 3];
};
struct ArcInfo { size_t files = 0; u64 total = 0; std::vector<std::pair<u64, u64>> sig; std::vector<wstr> names; };  // sig: (크기·CRC, 이름)

struct Item {
    wstr path;
    u64 size = 0, mtime = 0;
    int root = 0;
    bool prot = false;
    Cat cat = C_ETC;
    unsigned char sha[32] = {};
    bool hashed = false, fromCache = false;
    int group = -1, base = -1;
    Rel rel = R_KEEP;
    bool can = false;       // 자동 선택 대상
    bool sel = false;       // 옮기기 선택
    bool otherShot = false; // 비슷하지만 따로 찍은 사진
    double score = 0;       // 비슷한 정도(%)
    wstr note;              // 판정 설명
    std::vector<wstr> only; // 이 파일에만 있는 내용
    std::vector<std::pair<wstr, u64>> refs; // 풀어 둔 파일(R_UNPACKED): 경로와 크기
    std::unique_ptr<TextInfo> text;
    std::unique_ptr<ImageInfo> img;
    std::unique_ptr<ArcInfo> arc;
    wstr name() const { size_t p = path.find_last_of(L'\\'); return p == wstr::npos ? path : path.substr(p + 1); }
    wstr dir() const { size_t p = path.find_last_of(L'\\'); return p == wstr::npos ? L"" : path.substr(0, p); }
};
struct Group { std::vector<int> items; Cat cat = C_ETC; std::vector<wstr> dirs; };  // items[0] = 남길 파일 · dirs: 폴더째 같은 묶음(dirs[0] = 남길 폴더)
struct Result {
    std::vector<Item> items;
    std::vector<Group> groups;
    u64 files = 0, bytes = 0;
    std::vector<wstr> errors;   // 읽지 못한 파일·폴더
    std::vector<u64> seen;      // 검사한 모든 파일의 표시(경로·크기·날짜). 나중에 새 파일이 생겼는지 알아봄
    u64 fresh = 0, lost = 0;    // 지난 결과를 연 때: 새로 생기거나 고친 파일, 없어지거나 고친 파일
    u64 when = 0;               // 검사한 때
    u64 thumbDirs = 0;          // 건너뛴 썸네일 폴더
    u64 badImages = 0;          // 열 수 없는 형식의 사진(똑같은 파일만 비교함)
    bool partial = false;       // 검사를 중간에 멈춰, 그때까지 확인한 것만 있음
    u64 cloud = 0;              // PC에 내려받지 않은 클라우드 파일(건너뜀)
};
struct Progress {
    std::atomic<bool> cancel{false};
    std::atomic<int> stage{0};              // 1 목록, 2 같은 파일, 3 글, 4 사진, 5 압축, 6 정리, 7 옮기기, 9 이름 변경, 10 이동, 11 복사, 12 파일 정보
    std::atomic<u64> done{0}, total{0};
};

bool Scan(const Options& o, Result& r, Progress& p);   // 멈추면 false. 그때까지 확인한 것이 있으면 r.partial
double LookScore(const Item& a, const Item& b);        // 두 사진이 얼마나 닮아 보이는가(%)
void Prune(Result& r, const std::vector<char>& gone, const std::vector<int>& stale);  // 없어진 파일을 목록에서 빼고 관계를 다시 이음
bool SaveResult(const Result& r, const std::vector<Root>& roots, const wstr& file);
struct LastInfo { bool ok = false; u64 when = 0; u32 groups = 0; std::vector<Root> roots; };
LastInfo PeekResult(const wstr& file);
bool LoadResult(const wstr& file, const Options& now, Result& r, Progress& p);  // 그 뒤 바뀌거나 없어진 파일은 뺌
bool RenameItem(Result& r, int item, const wstr& name, wstr& why);  // 파일 이름을 바꾸고 결과도 맞춤. 덮어쓰지 않음
void MakeKeeper(Result& r, int item);                  // 내용이 같은 상대와 남길 파일을 맞바꿈
u64 PairKey(const Item& a, const Item& b);              // '중복 아님' 기억용
std::vector<int> Peers(const Result& r, int item);     // 같은 기준을 둔 파일들(자신 제외). 이 가운데 하나는 남아야 함
bool Unchanged(const Item& it);                        // 검사한 뒤 바뀌지 않았는가

struct FileOp { wstr from, to; u64 size = 0, mtime = 0; bool dir = false; int idx = -1; u32 vf = 0, vt = 0; };  // 이름 변경·이동·복사 하나
struct MoveReport { int moved = 0, failed = 0, skipped = 0; u64 bytes = 0; wstr session; std::vector<wstr> errors; std::vector<int> movedItems, staleItems; std::vector<FileOp> pairs; };
typedef std::function<wstr(const wstr& path)> RecoverFn;  // 파일 경로 → 그 파일을 옮겨 둘 보관 폴더
void MoveSelected(Result& r, const RecoverFn& recover, MoveReport& rep, Progress& p);
struct Session { wstr dir, label; int count = 0; u64 bytes = 0; int kind = -1; };
std::vector<Session> ListSessions(const wstr& recoverDir);
bool IsUsbDrive(wchar_t letter);                      // USB 메모리·USB로 연결한 외장하드인가
extern const wchar_t kRecoverName[]; extern const wchar_t* const kRecoverOld[2]; bool IsRecoverName(const wstr& n);    // 보관 폴더 이름 (지금 / 예전)
bool TrashSession(const wstr& dir, HWND w);              // 한 번에 옮긴 파일과 기록을 휴지통으로
void UndoSession(const wstr& dir, MoveReport& rep, Progress& p);
enum { OPS_RENAME, OPS_MOVE, OPS_COPY }; wstr OpsName(int kind);
void RunOps(std::vector<FileOp>& v, int kind, const wstr& logDir, MoveReport& rep, Progress& p);  // 덮어쓰지 않음. 이름을 맞바꾸는 것도 됨. 복사는 기록하지 않음
std::vector<Session> ListOps(const wstr& logDir);     // 되돌릴 수 있는 이름 변경·이동 (Session.dir = 기록 파일)
void UndoOps(const wstr& log, MoveReport& rep, Progress& p);
void Relink(Result& r, const std::vector<FileOp>& pairs);  // 바뀐 경로를 검사 결과에도 반영
wstr FreePath(const wstr& p);                         // 이미 있으면 (2)를 붙인 빈 이름

wstr LongPath(const wstr& p);
wstr Nfc(const wstr& s);                              // 맥처럼 자모로 풀린 글자를 합침 (비교·표시용. 파일을 열 때는 원래 이름을 씀)
bool OddPath(const wstr& p);                          // 탐색기나 일반 프로그램이 열 수 없는 이름 (끝이 점·공백, CON·NUL, 금지 문자)
bool NameRule(const wstr& rule, const wstr& name, bool drop, wstr& out);  // 정규식을 이름에 적용. 맞으면 out: 지운 이름. 규칙이 틀리면 out에 까닭을 넣고 예외 없이 false
bool RuleOk(const wstr& rule, wstr& why);
wstr IoPath(const wstr& p);                           // 다른 라이브러리에 넘길 경로
wstr SizeText(u64 n);
wstr NumText(u64 n);
wstr TimeText(u64 ft);
std::vector<wstr> SafeFolderProblem(const wstr& p);    // 검사하면 안 되는 폴더면 이유
