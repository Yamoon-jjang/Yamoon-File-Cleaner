#include <windows.h>
#include <string>
int wmain(int c, wchar_t** v) { std::wstring d = std::wstring(L"\\\\?\\") + v[1] + L"\\"; const wchar_t* n[] = {L"깨진\xD83D글자.txt", L"\xDE00뒤.txt", L"끝점.txt.", L"끝공백.txt ", L"NUL.txt", L"con", L"탭\x01제어.txt", L"물음\xF03F표.txt", L"오른쪽\x202E" L"txt.exe", L"폭없는\x200B공백.txt"};
  int k = 0; for (auto s : n) { HANDLE h = CreateFileW((d + s).c_str(), GENERIC_WRITE, 0, 0, CREATE_NEW, 0, 0); if (h == INVALID_HANDLE_VALUE) { printf("make fail %d err %lu\n", k, GetLastError()); ++k; continue; } char b[2000]; memset(b, 'a' + k, 2000); DWORD w; WriteFile(h, b, 2000, &w, 0); CloseHandle(h);
    wchar_t t[64]; swprintf(t, 64, L"정상 %d.txt", k); h = CreateFileW((d + t).c_str(), GENERIC_WRITE, 0, 0, CREATE_NEW, 0, 0); WriteFile(h, b, 2000, &w, 0); CloseHandle(h); ++k; } }
