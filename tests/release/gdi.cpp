#include <windows.h>
#include <psapi.h>
#include <cstdio>
int main() { HWND w = FindWindowW(L"YamoonFileCleaner", 0); if (!w) { printf("창 없음\n"); return 1; } DWORD p; GetWindowThreadProcessId(w, &p); HANDLE h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, 0, p); PROCESS_MEMORY_COUNTERS m = {}; GetProcessMemoryInfo(h, &m, sizeof m); DWORD n = 0; GetProcessHandleCount(h, &n); DWORD_PTR r; bool ok = SendMessageTimeoutW(w, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 8000, &r); printf("gdi %lu user %lu handle %lu mem %zuMB 응답 %d\n", GetGuiResources(h, 0), GetGuiResources(h, 1), n, m.WorkingSetSize >> 20, ok); return !ok; }
