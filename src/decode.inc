// 야문 중복 정리기 - 글자 인코딩 판별·읽기 (야문 클린리더 v2.10.0과 같은 판별 코드)
enum { E_UTF8, E_UTF8BOM, E_CP949, E_UTF16LE, E_UTF16BE, E_SJIS, E_GBK, E_BIG5, E_W1252, E_JOHAB,
       E_W1251, E_KOI8R, E_W1250, E_W1253, E_W1254, E_W1255, E_W1256, E_W1257, E_W1258, E_W874, E_EUCJP };
static const wchar_t* kEncName[] = {L"UTF-8", L"UTF-8 (BOM)", L"ANSI (CP949)", L"UTF-16 LE", L"UTF-16 BE",
                                    L"일본어 (Shift-JIS)", L"중국어 간체 (GBK·GB18030)", L"중국어 번체 (Big5)", L"서유럽 (Windows-1252)", L"한글 조합형 (Johab)",
                                    L"키릴 (Windows-1251)", L"러시아어 (KOI8-R)", L"중·동유럽 (Windows-1250)", L"그리스어 (Windows-1253)",
                                    L"터키어 (Windows-1254)", L"히브리어 (Windows-1255)", L"아랍어 (Windows-1256)", L"발트어 (Windows-1257)",
                                    L"베트남어 (Windows-1258)", L"태국어 (Windows-874)", L"일본어 (EUC-JP)"};
// 코드 페이지로 읽고 쓰는 인코딩 (유니코드가 아닌 것)
static UINT EncCp(int enc) {
    switch (enc) {
    case E_CP949: return 949; case E_SJIS: return 932; case E_GBK: return 54936;  // GB18030: GBK의 상위 규격 (GBK 글자는 같은 바이트)
    case E_BIG5: return 950; case E_W1252: return 1252; case E_JOHAB: return 1361; case E_EUCJP: return 20932;
    case E_W1251: return 1251; case E_KOI8R: return 20866; case E_W1250: return 1250; case E_W1253: return 1253;
    case E_W1254: return 1254; case E_W1255: return 1255; case E_W1256: return 1256; case E_W1257: return 1257;
    case E_W1258: return 1258; case E_W874: return 874;
    default: return 0;
    }
}

static U32 Utf8ToU32(const unsigned char* p, size_t n) {
    U32 r; r.reserve(n);
    size_t i = 0;
    while (i < n) {
        unsigned c = p[i];
        int len; char32_t cp;
        if (c < 0x80) { cp = c; len = 1; }
        else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; len = 2; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; len = 3; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; len = 4; }
        else { r += 0xFFFD; ++i; continue; }
        if (i + len > n) { r += 0xFFFD; break; }
        bool bad = false;
        for (int k = 1; k < len; ++k) { if ((p[i + k] & 0xC0) != 0x80) { bad = true; break; } cp = (cp << 6) | (p[i + k] & 0x3F); }
        if (bad) { r += 0xFFFD; ++i; continue; }
        r += cp; i += len;
    }
    return r;
}
// UTF-8로 올바른 멀티바이트 글자 수와 잘못된 바이트 수
static void Utf8Stats(const unsigned char* p, size_t n, size_t& goodMulti, size_t& bad) {
    goodMulti = bad = 0;
    size_t i = 0;
    while (i < n) {
        unsigned c = p[i];
        int len;
        if (c < 0x80) { ++i; continue; }
        else if (c >= 0xC2 && c <= 0xDF) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if (c >= 0xF0 && c <= 0xF4) len = 4;
        else { bad++; ++i; continue; }
        if (i + len > n) { if (n - i >= 4 || i == 0) bad++; break; }  // 파일 끝에서 잘린 글자는 봐줌
        bool ok = true;
        for (int k = 1; k < len; ++k) if ((p[i + k] & 0xC0) != 0x80) { ok = false; break; }
        if (ok && len == 3) {
            unsigned c1 = p[i + 1];
            if ((c == 0xE0 && c1 < 0xA0) || (c == 0xED && c1 >= 0xA0)) ok = false;
        }
        if (!ok) { bad++; ++i; continue; }
        goodMulti++;
        i += len;
    }
}
// BOM 없는 UTF-16 판별: 0 아님, 1 LE, 2 BE
// (1) 영문·숫자가 섞인 글: 한쪽 바이트에만 0이 많이 나옴
// (2) 한글만 있는 글: 윗바이트가 한글 영역(AC~D7)이고 아랫바이트는 0x80 미만도 고르게 나옴
//     (CP949 한글은 두 바이트 모두 0x81 이상이라 섞일 일이 없음)
static int SniffUtf16(const unsigned char* u, size_t n) {
    if (n < 4) return 0;
    size_t pairs = n / 2 < 8192 ? n / 2 : 8192, zo = 0, ze = 0;
    for (size_t i = 0; i < pairs; ++i) { if (u[2 * i + 1] == 0) zo++; if (u[2 * i] == 0) ze++; }
    if (zo > pairs * 3 / 10 && ze < pairs / 20) return 1;
    if (ze > pairs * 3 / 10 && zo < pairs / 20) return 2;
    if (n % 2 != 0 || pairs < 4) return 0;
    for (int be = 0; be < 2; ++be) {
        size_t hang = 0, lowSmall = 0, other = 0;
        for (size_t i = 0; i < pairs; ++i) {
            unsigned hi = be ? u[2 * i] : u[2 * i + 1], lo = be ? u[2 * i + 1] : u[2 * i];
            if (hi >= 0xAC && hi <= 0xD7) { hang++; if (lo < 0x80) lowSmall++; }
            else if (hi == 0x00 || hi == 0x20 || hi == 0x30 || hi == 0x31 || hi == 0xFF) {}
            else other++;
        }
        if (hang >= pairs / 2 && other <= pairs / 20 && lowSmall * 5 >= hang) return be ? 2 : 1;
    }
    // (3) 중국어·일본어만 있는 글: 윗바이트가 한자(4E~9F)·가나와 문장부호(30)·전각(FF)·“…”(20)·줄바꿈(00)뿐이고,
    //     한자 글자의 아랫바이트는 0x80 이상도 고르게 나옴 (영문 글은 아랫바이트가 모두 0x80 미만이라 걸러짐;
    //     GBK·Shift-JIS·UTF-8 글은 윗바이트 자리에 다른 값이 많이 나와 걸러짐)
    for (int be = 0; be < 2; ++be) {
        size_t cjk = 0, lowBig = 0, other = 0;
        for (size_t i = 0; i < pairs; ++i) {
            unsigned hi = be ? u[2 * i] : u[2 * i + 1], lo = be ? u[2 * i + 1] : u[2 * i];
            if ((hi >= 0x4E && hi <= 0x9F) || hi == 0x30) { cjk++; if (lo >= 0x80) lowBig++; }
            else if (hi == 0x00 || hi == 0x20 || hi == 0xFF) {}
            else other++;
        }
        if (pairs >= 32 && cjk >= pairs / 2 && other <= pairs / 20 && lowBig * 4 >= cjk) return be ? 2 : 1;
    }
    return 0;
}

static U32 Utf16ToU32(const unsigned char* p, size_t n, bool be) {
    U32 r; r.reserve(n / 2);
    size_t cnt = n / 2;
    auto at = [&](size_t i) -> unsigned { return be ? (p[2 * i] << 8) | p[2 * i + 1] : p[2 * i] | (p[2 * i + 1] << 8); };
    for (size_t i = 0; i < cnt; ++i) {
        unsigned u = at(i);
        if (u >= 0xD800 && u <= 0xDBFF && i + 1 < cnt) {
            unsigned v = at(i + 1);
            if (v >= 0xDC00 && v <= 0xDFFF) { r += (char32_t)(0x10000 + ((u - 0xD800) << 10) + (v - 0xDC00)); ++i; continue; }
        }
        r += (char32_t)u;
    }
    return r;
}
static U32 WToU32(const wchar_t* p, size_t n) {
    U32 r; r.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        unsigned u = (unsigned short)p[i];
        if (u >= 0xD800 && u <= 0xDBFF && i + 1 < n) {
            unsigned v = (unsigned short)p[i + 1];
            if (v >= 0xDC00 && v <= 0xDFFF) { r += (char32_t)(0x10000 + ((u - 0xD800) << 10) + (v - 0xDC00)); ++i; continue; }
        }
        r += (char32_t)u;
    }
    return r;
}
static wstring U32ToW(const U32& s, bool crlf) {
    wstring r; r.reserve(s.size() + s.size() / 16);
    for (char32_t c : s) {
        if (c == '\n' && crlf) { r += L"\r\n"; continue; }
        if (c >= 0x10000) { c -= 0x10000; r += (wchar_t)(0xD800 + (c >> 10)); r += (wchar_t)(0xDC00 + (c & 0x3FF)); }
        else r += (wchar_t)c;
    }
    return r;
}

// 줄바꿈을 \n 하나로 통일 (CRLF를 그대로 두면 표시할 때 \r\r\n이 되어 줄이 붙어 보임)
static U32 NormalizeNL(const U32& s) {
    U32 r; r.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        char32_t c = s[i];
        if (c == '\r') { r += U'\n'; if (i + 1 < s.size() && s[i + 1] == '\n') ++i; }
        else r += c;
    }
    return r;
}

static U32 DecodeAuto(const std::string& b, int& enc);
// force: 0 자동, 1 UTF-8, 2 CP949, 3 UTF-16, 4 Shift-JIS, 5 GBK, 6 Big5, 7 Windows-1252, 8 Johab,
//        9 Windows-1251, 10 KOI8-R, 11 Windows-1250, 12 1253, 13 1254, 14 1255, 15 1256, 16 1257, 17 1258, 18 874, 19 EUC-JP
static U32 Decode(const std::string& b, int& enc, int force = -1);
static int g_forceEnc = 0;
static U32 Decode(const std::string& b, int& enc, int force) {
    if (force < 0) force = g_forceEnc;
    const unsigned char* u = (const unsigned char*)b.data();
    size_t n = b.size();
    if (force == 1) {
        bool bom = n >= 3 && u[0] == 0xEF && u[1] == 0xBB && u[2] == 0xBF;
        enc = bom ? E_UTF8BOM : E_UTF8;
        return bom ? Utf8ToU32(u + 3, n - 3) : Utf8ToU32(u, n);
    }
    if (force == 2 || (force >= 4 && force <= 19)) {
        static const int fe[] = {0, 0, E_CP949, 0, E_SJIS, E_GBK, E_BIG5, E_W1252, E_JOHAB,
                                 E_W1251, E_KOI8R, E_W1250, E_W1253, E_W1254, E_W1255, E_W1256, E_W1257, E_W1258, E_W874, E_EUCJP};
        enc = fe[force];
        UINT cp = EncCp(enc);
        int len = MultiByteToWideChar(cp, 0, b.data(), (int)n, nullptr, 0);
        wstring w(len > 0 ? len : 0, 0);
        if (len > 0) MultiByteToWideChar(cp, 0, b.data(), (int)n, &w[0], len);
        return WToU32(w.data(), w.size());
    }
    if (force == 3) {
        bool be = n >= 2 && u[0] == 0xFE && u[1] == 0xFF;
        bool bom = n >= 2 && ((u[0] == 0xFF && u[1] == 0xFE) || be);
        enc = be ? E_UTF16BE : E_UTF16LE;
        return bom ? Utf16ToU32(u + 2, n - 2, be) : Utf16ToU32(u, n, false);
    }
    return DecodeAuto(b, enc);
}
// 한 바이트 코드 페이지로 읽은 글에서, 그 언어에서 자주 쓰는 글자의 비율 (아스키 제외)
static double SbCover(const std::string& b, size_t sn, UINT cp, const wchar_t* set, unsigned lo, unsigned hi, double* inRange,
                      unsigned xlo = 1, unsigned xhi = 0) {  // xlo~xhi: 이 범위의 글자도 자주 쓰는 글자로 셈
    int len = MultiByteToWideChar(cp, 0, b.data(), (int)sn, nullptr, 0);
    if (len <= 0) { if (inRange) *inRange = 0; return 0; }
    wstring w(len, 0);
    MultiByteToWideChar(cp, 0, b.data(), (int)sn, &w[0], len);
    CharLowerBuffW(&w[0], (DWORD)w.size());  // 대문자도 같은 글자로 셈
    size_t na = 0, hit = 0, rg = 0;
    for (wchar_t c : w) {
        unsigned v = (unsigned short)c;
        if (v < 0x80) continue;
        na++;
        if (wcschr(set, c) || (v >= xlo && v <= xhi)) hit++;
        if (v >= lo && v <= hi) rg++;
    }
    if (inRange) *inRange = na ? (double)rg / na : 0;
    return na ? (double)hit / na : 0;
}
// 키릴·그리스·히브리·아랍·태국 문자의 옛 인코딩: 읽은 글자 대부분이 그 문자이고 자주 쓰는 글자가 많으면 그것으로 봄 (-1 아님)
static int SingleByteScript(const std::string& b, size_t sn) {
    struct Cand { int enc; UINT cp; const wchar_t* set; unsigned lo, hi; double need; };
    static const Cand cs[] = {
        {E_W1251, 1251, L"оеаинтсрвлкмдпуі", 0x400, 0x4FF, 0.35},
        {E_KOI8R, 20866, L"оеаинтсрвлкмдпуі", 0x400, 0x4FF, 0.35},
        {E_W1253, 1253, L"αοετιηνσρκπυλμςάέίόή", 0x384, 0x3CE, 0.35},
        {E_W1255, 1255, L"יוהלארמבנתשע", 0x591, 0x5F4, 0.35},
        {E_W1256, 1256, L"الينمرتوبهعدفقسك", 0x600, 0x6FF, 0.35},
        {E_W874, 874, L"านอรกเม่ิงยัีดลสวทต้", 0xE00, 0xE7F, 0.40},
    };
    // 이 문자들로 쓴 글은 글자 대부분이 아스키가 아님 (라틴 문자 글의 악센트 글자가 그리스·키릴 글자로 읽히는 것을 걸러 냄)
    size_t hi = 0, al = 0;
    for (size_t i = 0; i < sn; ++i) { unsigned char c = (unsigned char)b[i]; if (c >= 0x80) hi++; else if ((c | 0x20) >= 'a' && (c | 0x20) <= 'z') al++; }
    if (hi < al) return -1;
    int best = -1; double bc = 0;
    for (const Cand& c : cs) {
        double rg = 0, cv = SbCover(b, sn, c.cp, c.set, c.lo, c.hi, &rg);
        if (rg >= 0.85 && cv >= c.need && cv > bc) { bc = cv; best = c.enc; }
    }
    return best;
}
// 라틴 문자 글: 서유럽(1252)이 기본이고, 다른 코드 페이지가 그 언어 글자를 뚜렷이 더 많이 보여 줄 때만 바꿈
static int LatinFamily(const std::string& b, size_t sn) {
    static const wchar_t kCommon[] = L"–—…„“”‘’«»°·€";  // 어느 쪽으로 읽어도 같은 문장부호
    struct Cand { int enc; UINT cp; const wchar_t* set; };
    static const Cand cs[] = {
        {E_W1252, 1252, L"éèàçêâîôùëïüöäßñáíóúãìò¿¡ÉÈÀÇÊÂÎÔÙÜÖÄÑÁÍÓÚ"},  // õ û 는 헝가리어 ő ű 와 겹쳐 뺌
        {E_W1250, 1250, L"łąęśćżźńóčřšžěůýáíéťďňőűäöüôŁĄĘŚĆŻŹŃÓČŘŠŽĚŮÝÁÍÉŤĎŇŐŰ"},
        {E_W1254, 1254, L"çğıöşüâîûéàèêëïôùÇĞİÖŞÜÂÎÛÉ"},
        {E_W1257, 1257, L"ąčęėįšųūžāēīķļņõöüäĄČĘĖĮŠŲŪŽĀĒĪĶĻŅÕÖÜÄ"},
        {E_W1258, 1258, L"ăâêôơưđàáãèéìíòóõùúýĂÂÊÔƠƯĐ\x0300\x0301\x0303\x0309\x0323"},
    };
    // 라틴 문자 글은 글자 대부분이 아스키 영문자 (그렇지 않은 글은 예전처럼 서유럽으로)
    size_t hi = 0, al = 0;
    for (size_t i = 0; i < sn; ++i) { unsigned char c = (unsigned char)b[i]; if (c >= 0x80) hi++; else if ((c | 0x20) >= 'a' && (c | 0x20) <= 'z') al++; }
    if (hi > al) return E_W1252;
    double base = -1; int best = E_W1252; double bc = 0;
    for (const Cand& c : cs) {
        wstring set = wstring(c.set) + kCommon;
        // 베트남어(1258)는 Windows가 성조 부호를 합친 글자(ạ ở …)로 돌려줌
        double cv = c.enc == E_W1258 ? SbCover(b, sn, c.cp, set.c_str(), 0, 0, nullptr, 0x1EA0, 0x1EF9)
                                     : SbCover(b, sn, c.cp, set.c_str(), 0, 0, nullptr);
        if (base < 0) { base = cv; bc = cv; continue; }
        if (cv > bc && cv >= base + 0.10) { bc = cv; best = c.enc; }
    }
    return best;
}
static U32 DecodeAuto(const std::string& b, int& enc) {
    const unsigned char* u = (const unsigned char*)b.data();
    size_t n = b.size();
    if (n >= 3 && u[0] == 0xEF && u[1] == 0xBB && u[2] == 0xBF) { enc = E_UTF8BOM; return Utf8ToU32(u + 3, n - 3); }
    if (n >= 2 && u[0] == 0xFF && u[1] == 0xFE) { enc = E_UTF16LE; return Utf16ToU32(u + 2, n - 2, false); }
    if (n >= 2 && u[0] == 0xFE && u[1] == 0xFF) { enc = E_UTF16BE; return Utf16ToU32(u + 2, n - 2, true); }
    int u16 = SniffUtf16(u, n);  // BOM 없는 UTF-16
    if (u16 == 1) { enc = E_UTF16LE; return Utf16ToU32(u, n, false); }
    if (u16 == 2) { enc = E_UTF16BE; return Utf16ToU32(u, n, true); }
    {
        // UTF-8: 완전히 올바르거나, 일부 바이트만 손상된 UTF-8이면 UTF-8로 읽음
        // (손상된 한두 곳 때문에 글 전체가 깨져 보이지 않게, 그 자리만 표시)
        size_t good, bad;
        Utf8Stats(u, n, good, bad);
        // 일정 바이트마다 잘린 글처럼 손상이 흩어져 있어도 올바른 UTF-8 글자가 압도적이면 UTF-8
        // (CP949·GBK·Big5 글은 우연히 맞는 두 바이트보다 깨지는 바이트가 훨씬 많아 여기 오지 않음)
        if (bad == 0 || (good >= 20 && bad * 200 <= good) || (good >= 50 && bad * 4 <= good)) { enc = E_UTF8; return Utf8ToU32(u, n); }
    }
    // 유니코드가 아닌 글: 앞부분(최대 512KB, 줄 끝에서 자름)으로 어느 코드 페이지인지 판별
    enc = E_CP949;
    {
        // 0x30 미만 바이트(공백·줄바꿈·문장부호)는 어느 인코딩에서도 두 바이트 글자의 둘째 바이트가 아니므로 거기서 자름
        auto safeCut = [&](size_t from, size_t want) {
            size_t e = want;
            while (e > from && u[e - 1] >= 0x30) --e;
            return e > from ? e : want;
        };
        size_t sn = n > 512 * 1024 ? safeCut(0, 512 * 1024) : n;
        // 조각(줄 또는 4KB)마다 엄격히 읽어 보고, 98% 이상이 올바르면 그 인코딩일 수 있다고 봄
        // (손상된 바이트 한두 개 때문에 글 전체를 다른 인코딩으로 보지 않게) · 점수는 너그럽게 읽은 글로 셈
        auto strict = [&](UINT cp, wstring& w) -> bool {
            size_t chunks = 0, bad = 0, i = 0;
            while (i < sn) {
                size_t e = i;
                while (e < sn && u[e] != '\n' && e - i < 4096) ++e;
                if (e < sn && u[e] != '\n') e = safeCut(i, e);
                if (e < sn) ++e;  // 줄바꿈이나 자른 바이트 포함
                if (e <= i) e = std::min(sn, i + 4096);
                bool hi = false;
                for (size_t k = i; k < e; ++k) if (u[k] >= 0x80) { hi = true; break; }
                if (hi) {
                    chunks++;
                    bool okc = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, b.data() + i, (int)(e - i), nullptr, 0) > 0;
                    if (!okc && e < sn &&  // 두 바이트 글자 한가운데서 잘렸으면 한 바이트 늘려 다시
                        MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, b.data() + i, (int)(e + 1 - i), nullptr, 0) > 0) {
                        okc = true;
                        ++e;
                    }
                    if (!okc) bad++;
                }
                i = e;
            }
            if (chunks && bad * 50 > chunks) return false;
            int len = MultiByteToWideChar(cp, 0, b.data(), (int)sn, nullptr, 0);
            if (len <= 0) return false;
            w.assign(len, 0);
            return MultiByteToWideChar(cp, 0, b.data(), (int)sn, &w[0], len) > 0;
        };
        // 그 언어에서 가장 자주 쓰는 글자의 비율: 잘못 읽으면 엉뚱한 글자가 나와 비율이 크게 떨어짐
        auto cover = [](const wstring& w, const wchar_t* set) {
            size_t hit = 0, na = 0;
            for (wchar_t c : w) { if ((unsigned short)c < 0x80) continue; na++; if (wcschr(set, c)) hit++; }
            return na ? (double)hit / na : 0.0;
        };
        auto range = [](const wstring& w, unsigned lo, unsigned hi) {
            size_t hit = 0, na = 0;
            for (wchar_t c : w) { unsigned v = (unsigned short)c; if (v < 0x80) continue; na++; if (v >= lo && v <= hi) hit++; }
            return na ? (double)hit / na : 0.0;
        };
        static const wchar_t kKo[] = L"이다는의에고을를가한하지서로으기도사대수리자어아나게그니인일해있시내었것들정면만보라거요말았주우소오전";
        static const wchar_t kZhS[] = L"的一是不了在人有我他这个们中来上大为和国地到以说时要就出会可也你对生能而子那得于着下自之年过发后作里用道行所然家种事成方多经么去法学如都同现当没动面起看定天分还进好小部其些主样理心她本前开但因只从想实";
        static const wchar_t kZhT[] = L"的一是不了在人有我他這個們中來上大為和國地到以說時要就出會可也你對生能而子那得於著下自之年過發後作裡用道行所然家種事成方多經麼去法學如都同現當沒動面起看定天分還進好小部其些主樣理心她本前開但因只從想實";
        wstring w;
        bool ok949 = strict(949, w);
        if (!ok949) {  // 손상이 많아도 한국어 글이면 CP949로 (예전처럼)
            int len = MultiByteToWideChar(949, 0, b.data(), (int)sn, nullptr, 0);
            w.assign(len > 0 ? len : 0, 0);
            if (len > 0) MultiByteToWideChar(949, 0, b.data(), (int)sn, &w[0], len);
        }
        double ko949 = cover(w, kKo);
        double koJohab = strict(1361, w) ? cover(w, kKo) : 0;
        wstring w932;
        bool ok932 = strict(932, w932);
        double ja = ok932 ? range(w932, 0x3041, 0x309F) : 0;           // 히라가나 비율
        // 중국어: 몇 줄에 그 코드 페이지에 없는 글자(기호·이모지·홍콩자 등)가 있어도 글 전체를 버리지 않음 —
        // 엄격히 읽히지 않으면 너그럽게 읽어 자주 쓰는 한자 비율이 뚜렷이 높을 때만 인정 (손상된 자리만 깨져 보임)
        auto zhCover = [&](UINT cp, const wchar_t* set) {
            wstring z;
            if (strict(cp, z)) return cover(z, set);
            if (cp == 936 && strict(54936, z)) return cover(z, set);  // GB18030 (GBK에 없는 글자를 4바이트로 담은 글)
            int len = MultiByteToWideChar(cp, 0, b.data(), (int)sn, nullptr, 0);
            if (len <= 0) return 0.0;
            z.assign(len, 0);
            MultiByteToWideChar(cp, 0, b.data(), (int)sn, &z[0], len);
            double c = cover(z, set);
            return c >= 0.15 ? c : 0.0;
        };
        double zs = zhCover(936, kZhS);
        double zt = zhCover(950, kZhT);
        // 일본어 EUC-JP: 바이트 구조가 EUC이고 히라가나(A4 A1~F3) 비율이 일본어 글만큼 높을 때
        auto eucJpKana = [&]() {
            // 한국어 EUC-KR의 A4 줄은 자모(ㅋ ㅠ 등)라 같은 자리에 오므로, 일본어에서 흔하고 한국어에서는 쓰지 않는
            // 뒤쪽 가나(ま~ん: A4DE~F3, 옛 자모 자리)가 여러 가지 나와야 일본어로 봄
            size_t dbl = 0, kana = 0, bad = 0, late = 0;
            bool lateSeen[32] = {};
            for (size_t i = 0; i < sn;) {
                unsigned c = u[i];
                if (c < 0x80) { ++i; continue; }
                if (c == 0x8E && i + 1 < sn && u[i + 1] >= 0xA1 && u[i + 1] <= 0xDF) { i += 2; continue; }  // 반각 가타카나
                if (c == 0x8F && i + 2 < sn && u[i + 1] >= 0xA1 && u[i + 2] >= 0xA1) { dbl++; i += 3; continue; }  // 보조 한자
                if (c >= 0xA1 && c <= 0xFE && i + 1 < sn && u[i + 1] >= 0xA1 && u[i + 1] <= 0xFE) {
                    dbl++;
                    if (c == 0xA4 && u[i + 1] <= 0xF3) {
                        kana++;
                        if (u[i + 1] >= 0xDE) { late++; lateSeen[u[i + 1] - 0xDE] = true; }
                    }
                    i += 2; continue;
                }
                bad++; ++i;
            }
            if (!dbl || bad * 50 > dbl) return 0.0;
            int kinds = 0;
            for (bool x : lateSeen) kinds += x;
            if (kinds < 5 || late * 5 < kana) return 0.0;
            return (double)kana / dbl;
        };
        double eucja = ja < 0.12 ? eucJpKana() : 0;
        if (ko949 >= 0.12 && ko949 >= koJohab) enc = E_CP949;           // 한국어
        else if (koJohab >= 0.12) enc = E_JOHAB;                         // 옛 한글 조합형
        else if (ja >= 0.12) enc = E_SJIS;                               // 일본어
        else if (eucja >= 0.12) enc = E_EUCJP;                           // 일본어 (EUC-JP)
        else if (zs >= 0.08 || zt >= 0.08) enc = zs >= zt ? E_GBK : E_BIG5;  // 중국어
        else if (int se = ko949 < 0.05 ? SingleByteScript(b, sn) : -1; se >= 0) enc = se;  // 키릴·그리스·히브리·아랍·태국
        else if (ok949) enc = E_CP949;
        else if (ok932 && range(w932, 0x4E00, 0x9FFF) >= 0.5) enc = E_SJIS;  // 가나 없이 한자만 있는 일본어
        else if (strict(1252, w)) enc = LatinFamily(b, sn);              // 서유럽(기본)·중동유럽·터키·발트·베트남
        else enc = E_CP949;
    }
    UINT cp = EncCp(enc);
    int len = MultiByteToWideChar(cp, 0, b.data(), (int)n, nullptr, 0);
    if (len <= 0 && cp == 54936) { cp = 936; len = MultiByteToWideChar(cp, 0, b.data(), (int)n, nullptr, 0); }
    if (len <= 0) { cp = CP_ACP; len = MultiByteToWideChar(cp, 0, b.data(), (int)n, nullptr, 0); }
    wstring w(len, 0);
    if (len > 0) MultiByteToWideChar(cp, 0, b.data(), (int)n, &w[0], len);
    return WToU32(w.data(), w.size());
}
