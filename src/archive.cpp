// 야문 파일 정리기 - 압축 파일의 속 목록 읽기 (압축을 풀지 않음)
// ZIP(ZIP64 포함) · RAR4 · RAR5 · 7z 의 목록에 적힌 이름·크기·CRC32만 읽음
#include "archive.h"
#include <cstring>
#include <algorithm>
typedef unsigned char u8;
typedef uint32_t u32;
typedef uint64_t u64;
using std::string;

static u32 L16(const u8* p) { return p[0] | (p[1] << 8); }
static u32 L32(const u8* p) { return L16(p) | (L16(p + 2) << 16); }
static u64 L64(const u8* p) { return L32(p) | ((u64)L32(p + 4) << 32); }
static const u64 kMaxHeader = 64ull << 20;  // 목록 영역 상한 (망가진 파일이 메모리를 다 쓰지 않게)

static bool ReadAt(ArcReader& r, u64 off, u64 n, string& out) {
    if (n > kMaxHeader || off > r.size || n > r.size - off) return false;
    out.resize((size_t)n);
    return n == 0 || r.read(off, &out[0], (size_t)n);
}

// ---------------------------------------------------------------- ZIP
static bool ListZip(ArcReader& r, std::vector<ArcEntry>& es) {
    if (r.size < 22) return false;
    u64 tail = std::min<u64>(r.size, 65557 + 20);
    string t;
    if (!ReadAt(r, r.size - tail, tail, t)) return false;
    const u8* b = (const u8*)t.data();
    size_t e = string::npos;
    for (size_t p = t.size() - 22 + 1; p-- > 0;) if (L32(b + p) == 0x06054b50) { e = p; break; }
    if (e == string::npos) return false;
    if (L16(b + e + 4) != 0 && L16(b + e + 4) != 0xFFFF) return false;  // 나눈 압축
    u64 n = L16(b + e + 10), csz = L32(b + e + 12), coff = L32(b + e + 16);
    u64 eocd = r.size - tail + e;
    if ((n == 0xFFFF || csz == 0xFFFFFFFFu || coff == 0xFFFFFFFFu) && e >= 20 && L32(b + e - 20) == 0x07064b50) {
        string z;
        if (!ReadAt(r, L64(b + e - 20 + 8), 56, z) || L32((const u8*)z.data()) != 0x06064b50) return false;
        const u8* q = (const u8*)z.data();
        n = L64(q + 32); csz = L64(q + 40); coff = L64(q + 48);
    } else if (coff + csz < eocd && coff + csz <= r.size) {
        string probe;  // 앞에 다른 자료가 붙은 압축(자동 풀림 등)
        if (ReadAt(r, coff, 4, probe) && L32((const u8*)probe.data()) != 0x02014b50 && eocd >= csz) coff = eocd - csz;
    }
    string cd;
    if (!ReadAt(r, coff, csz, cd)) return false;
    const u8* c = (const u8*)cd.data();
    size_t p = 0;
    for (u64 i = 0; i < n; ++i) {
        if (p + 46 > cd.size() || L32(c + p) != 0x02014b50) return false;
        ArcEntry en;
        u32 flag = L16(c + p + 8), method = L16(c + p + 10);
        en.crc = L32(c + p + 16);
        u64 comp = L32(c + p + 20);
        en.size = L32(c + p + 24);
        size_t nl = L16(c + p + 28), xl = L16(c + p + 30), cl = L16(c + p + 32);
        if (p + 46 + nl + xl > cd.size()) return false;
        en.name = cd.substr(p + 46, nl);
        en.utf8 = (flag & 0x800) != 0;
        for (size_t x = p + 46 + nl, xe = x + xl; x + 4 <= xe;) {
            u32 id = L16(c + x), sz = L16(c + x + 2);
            if (x + 4 + sz > xe) break;
            if (id == 1 && en.size == 0xFFFFFFFFu && sz >= 8) en.size = L64(c + x + 4);
            x += 4 + sz;
        }
        (void)comp;
        if (method == 99 || ((flag & 1) && en.crc == 0 && en.size)) return false;  // CRC를 적지 않는 암호화
        en.dir = !en.name.empty() && (en.name.back() == '/' || en.name.back() == '\\');
        es.push_back(en);
        p += 46 + nl + xl + cl;
    }
    return true;
}

// ---------------------------------------------------------------- RAR
static bool ListRar4(ArcReader& r, std::vector<ArcEntry>& es) {
    u64 pos = 7;
    string h;
    while (pos + 7 <= r.size) {
        if (!ReadAt(r, pos, 7, h)) return false;
        const u8* p = (const u8*)h.data();
        u32 type = p[2], flags = L16(p + 3), hs = L16(p + 5);
        if (hs < 7) return false;
        if (type == 0x7B) return true;
        if (type == 0x73 && (flags & 0x0081)) return false;  // 나눈 압축(1) · 목록 암호화(0x80)
        if (!ReadAt(r, pos, hs, h)) return false;
        p = (const u8*)h.data();
        u64 add = 0;
        if (type == 0x74 || type == 0x7A) {
            if (hs < 32) return false;
            u64 pack = L32(p + 7), un = L32(p + 11);
            u32 crc = L32(p + 16), nl = L16(p + 26), at = 32;
            if (flags & 0x100) { if (hs < 40) return false; pack |= (u64)L32(p + 32) << 32; un |= (u64)L32(p + 36) << 32; at = 40; }
            if (at + nl > hs) return false;
            if (type == 0x74) {
                if (flags & 0x0007) return false;  // 나뉜 파일 · 암호
                ArcEntry en;
                en.size = un; en.crc = crc;
                en.dir = (flags & 0xE0) == 0xE0;
                en.name.assign((const char*)p + at, nl);
                size_t z = en.name.find('\0');  // 유니코드 이름은 옛 이름 뒤에 붙음 - 앞의 이름만 씀
                if (z != string::npos) en.name.resize(z);
                es.push_back(en);
            }
            add = pack;
        } else if (flags & 0x8000) {
            if (hs < 11) return false;
            add = L32(p + 7);
        }
        if (add > r.size) return false;
        pos += hs + add;
    }
    return !es.empty();
}
struct VInt {
    const u8* p; const u8* e; bool ok = true;
    u64 get() {
        u64 v = 0;
        for (int s = 0; s < 64; s += 7) {
            if (p >= e) { ok = false; return 0; }
            u8 c = *p++;
            v |= (u64)(c & 0x7F) << s;
            if (!(c & 0x80)) return v;
        }
        ok = false; return 0;
    }
};
static bool ListRar5(ArcReader& r, std::vector<ArcEntry>& es) {
    u64 pos = 8;
    string h;
    while (pos + 7 <= r.size) {
        u64 want = std::min<u64>(r.size - pos, 14);
        if (!ReadAt(r, pos, want, h)) return false;
        VInt v{(const u8*)h.data() + 4, (const u8*)h.data() + h.size()};
        u64 hs = v.get();
        if (!v.ok || hs == 0) return false;
        u64 pre = v.p - (const u8*)h.data();
        if (!ReadAt(r, pos + pre, hs, h)) return false;
        v = VInt{(const u8*)h.data(), (const u8*)h.data() + h.size()};
        u64 type = v.get(), flags = v.get(), extra = 0, data = 0;
        if (flags & 1) extra = v.get();
        if (flags & 2) data = v.get();
        if (!v.ok) return false;
        if (type == 4) return false;            // 목록 암호화
        if (type == 5) return true;
        if (type == 1 && (v.get() & 1)) return false;  // 나눈 압축
        if (type == 2) {
            if (flags & 0x18) return false;     // 다른 조각으로 이어짐
            u64 ff = v.get(), un = v.get();
            v.get();
            if (ff & 2) { if (v.e - v.p < 4) return false; v.p += 4; }
            u32 crc = 0;
            if (ff & 4) { if (v.e - v.p < 4) return false; crc = L32(v.p); v.p += 4; }
            v.get(); v.get();
            u64 nl = v.get();
            if (!v.ok || nl > (u64)(v.e - v.p)) return false;
            ArcEntry en;
            en.name.assign((const char*)v.p, (size_t)nl);
            en.utf8 = true; en.size = un; en.crc = crc; en.dir = (ff & 1) != 0;
            v.p += nl;
            if (extra && extra <= (u64)(v.e - v.p)) {  // 암호화된 파일의 CRC는 그대로 비교할 수 없음
                VInt x{v.e - extra, v.e};
                while (x.p < x.e) {
                    u64 sz = x.get(); const u8* s = x.p; u64 id = x.get();
                    if (!x.ok || sz > (u64)(x.e - s)) break;
                    if (id == 1) return false;
                    x.p = s + sz;
                }
            }
            if (!en.dir && !(ff & 4) && un) return false;  // CRC가 없는 압축
            es.push_back(en);
        }
        if (data > r.size) return false;
        pos += pre + hs + data;
    }
    return false;
}

// ---------------------------------------------------------------- 7z
// 목록이 LZMA로 눌려 있어, 그 부분만 풀기 위한 작은 LZMA 해제기 (공개된 형식 설명을 보고 작성)
namespace {
struct Lzma {
    const u8* p; const u8* e;
    u32 range = 0xFFFFFFFFu, code = 0;
    bool bad = false;
    u8 next() { if (p >= e) { bad = true; return 0; } return *p++; }
    void norm() { if (range < (1u << 24)) { range <<= 8; code = (code << 8) | next(); } }
    int bit(uint16_t& pr) {
        norm();
        u32 bound = (range >> 11) * pr;
        if (code < bound) { range = bound; pr += (2048 - pr) >> 5; return 0; }
        range -= bound; code -= bound; pr -= pr >> 5; return 1;
    }
    u32 direct(int n) {
        u32 v = 0;
        while (n--) { norm(); range >>= 1; u32 t = code >= range ? 1 : 0; if (t) code -= range; v = (v << 1) | t; }
        return v;
    }
    u32 tree(uint16_t* pr, int bits) { u32 m = 1; for (int i = 0; i < bits; ++i) m = (m << 1) | bit(pr[m]); return m - (1u << bits); }
    u32 rtree(uint16_t* pr, int bits) { u32 m = 1, v = 0; for (int i = 0; i < bits; ++i) { int b = bit(pr[m]); m = (m << 1) | b; v |= (u32)b << i; } return v; }
};
struct LenDec {
    uint16_t c1, c2, low[16][8], mid[16][8], high[256];
    void init() { std::fill((uint16_t*)this, (uint16_t*)(this + 1), 1024); }
    u32 get(Lzma& d, u32 ps) {
        if (!d.bit(c1)) return d.tree(low[ps], 3);
        if (!d.bit(c2)) return 8 + d.tree(mid[ps], 3);
        return 16 + d.tree(high, 8);
    }
};
}
static bool LzmaDecode(const u8* prop, const u8* in, size_t inLen, string& out, size_t outLen) {
    u32 d = prop[0];
    if (d >= 225) return false;
    int lc = d % 9; d /= 9; int lp = d % 5, pb = d / 5;
    if (inLen < 5 || outLen > kMaxHeader) return false;
    Lzma z{in, in + inLen};
    z.next();
    for (int i = 0; i < 4; ++i) z.code = (z.code << 8) | z.next();
    auto P = [](size_t n) { return std::vector<uint16_t>(n, 1024); };
    auto lit = P((size_t)0x300 << (lc + lp)), isMatch = P(12 * 16), isRep = P(12), g0 = P(12), g1 = P(12), g2 = P(12), rep0l = P(12 * 16),
         slot = P(4 * 64), spec = P(128 + 1), align = P(16);
    LenDec len, rlen; len.init(); rlen.init();
    u32 st = 0, r0 = 0, r1 = 0, r2 = 0, r3 = 0;
    out.clear(); out.reserve(outLen);
    while (out.size() < outLen) {
        if (z.bad) return false;
        u32 ps = (u32)out.size() & ((1u << pb) - 1);
        if (!z.bit(isMatch[st * 16 + ps])) {
            u32 prev = out.empty() ? 0 : (u8)out.back();
            uint16_t* pr = &lit[(size_t)0x300 * ((((u32)out.size() & ((1u << lp) - 1)) << lc) + (prev >> (8 - lc)))];
            u32 s = 1;
            if (st >= 7) {
                if (r0 >= out.size()) return false;
                u32 mb = (u8)out[out.size() - r0 - 1];
                do {
                    u32 m = (mb >> 7) & 1; mb <<= 1;
                    u32 b = z.bit(pr[((1 + m) << 8) + s]);
                    s = (s << 1) | b;
                    if (m != b) break;
                } while (s < 0x100);
            }
            while (s < 0x100) s = (s << 1) | z.bit(pr[s]);
            out += (char)s;
            st = st < 4 ? 0 : st < 10 ? st - 3 : st - 6;
            continue;
        }
        u32 n;
        if (z.bit(isRep[st])) {
            if (out.empty()) return false;
            if (!z.bit(g0[st])) {
                if (!z.bit(rep0l[st * 16 + ps])) {
                    st = st < 7 ? 9 : 11;
                    if (r0 >= out.size()) return false;
                    out += out[out.size() - r0 - 1];
                    continue;
                }
            } else {
                u32 t;
                if (!z.bit(g1[st])) t = r1;
                else { if (!z.bit(g2[st])) t = r2; else { t = r3; r3 = r2; } r2 = r1; }
                r1 = r0; r0 = t;
            }
            n = rlen.get(z, ps);
            st = st < 7 ? 8 : 11;
        } else {
            r3 = r2; r2 = r1; r1 = r0;
            n = len.get(z, ps);
            st = st < 7 ? 7 : 10;
            u32 sl = z.tree(&slot[std::min<u32>(n, 3) * 64], 6);
            if (sl < 4) r0 = sl;
            else {
                int nb = (sl >> 1) - 1;
                r0 = (2 | (sl & 1)) << nb;
                if (sl < 14) r0 += z.rtree(&spec[r0 - sl], nb);
                else { r0 += z.direct(nb - 4) << 4; r0 += z.rtree(&align[0], 4); }
            }
            if (r0 == 0xFFFFFFFFu) break;
        }
        n += 2;
        if (r0 >= out.size()) return false;
        while (n-- && out.size() < outLen) out += out[out.size() - r0 - 1];
    }
    return !z.bad && out.size() == outLen;
}

namespace {
struct B7 {
    const u8* p; const u8* e; bool ok = true;
    u32 byte() { if (p >= e) { ok = false; return 0; } return *p++; }
    u64 num() {
        u32 f = byte(); u64 v = 0;
        for (int i = 0, m = 0x80; i < 8; ++i, m >>= 1) {
            if (!(f & m)) return v | ((u64)(f & (m - 1)) << (8 * i));
            v |= (u64)byte() << (8 * i);
        }
        return v;
    }
    u32 le32() { if (e - p < 4) { ok = false; return 0; } u32 v = L32(p); p += 4; return v; }
    void skip(u64 n) { if (n > (u64)(e - p)) { ok = false; p = e; } else p += n; }
    std::vector<bool> bits(size_t n) {
        std::vector<bool> r(n);
        u32 b = 0, m = 0;
        for (size_t i = 0; i < n && ok; ++i) { if (!m) { b = byte(); m = 0x80; } r[i] = (b & m) != 0; m >>= 1; }
        return r;
    }
    std::vector<bool> optBits(size_t n) { return byte() ? std::vector<bool>(n, true) : bits(n); }
};
struct Folder { std::vector<u64> un; int bindOut = -1; std::vector<bool> bound; bool hasCrc = false; u32 crc = 0; string prop; u64 method = 0; size_t coders = 0; bool aes = false;
    u64 size() const { for (size_t i = un.size(); i-- > 0;) if (!bound[i]) return un[i]; return 0; } };
struct Streams { u64 packPos = 0; std::vector<u64> pack; std::vector<Folder> fo; std::vector<u64> sz; std::vector<u32> crc; std::vector<bool> has; };
}
static const size_t kMaxN = 2000000;
static bool Digests(B7& b, size_t n, std::vector<bool>& has, std::vector<u32>& crc) {
    has = b.optBits(n); crc.assign(n, 0);
    for (size_t i = 0; i < n && b.ok; ++i) if (has[i]) crc[i] = b.le32();
    return b.ok;
}
static bool ReadStreams(B7& b, Streams& s) {
    u64 id = b.num();
    if (id == 6) {
        s.packPos = b.num(); u64 n = b.num();
        if (n > kMaxN) return false;
        while (b.ok && (id = b.num()) != 0) {
            if (id == 9) { for (u64 i = 0; i < n && b.ok; ++i) s.pack.push_back(b.num()); }
            else if (id == 10) { std::vector<bool> h; std::vector<u32> c; if (!Digests(b, (size_t)n, h, c)) return false; }
            else return false;
        }
        id = b.num();
    }
    if (id == 7) {
        if (b.num() != 11) return false;
        u64 n = b.num();
        if (n > kMaxN || b.byte() != 0) return false;
        for (u64 i = 0; i < n && b.ok; ++i) {
            Folder f; u64 nc = b.num(), in = 0, out = 0;
            if (nc == 0 || nc > 32) return false;
            f.coders = (size_t)nc;
            for (u64 c = 0; c < nc && b.ok; ++c) {
                u32 fl = b.byte(); int il = fl & 15; u64 m = 0;
                for (int k = 0; k < il; ++k) m = (m << 8) | b.byte();
                u64 ni = 1, no = 1;
                if (fl & 0x10) { ni = b.num(); no = b.num(); }
                if (ni > 32 || no > 32) return false;
                if (fl & 0x20) { u64 ps = b.num(); if (ps > (u64)(b.e - b.p)) return false; if (c == 0) f.prop.assign((const char*)b.p, (size_t)ps); b.p += ps; }
                if (c == 0) f.method = m;
                if (m == 0x06F10701) f.aes = true;
                in += ni; out += no;
            }
            f.bound.assign((size_t)out, false);
            for (u64 k = 0; k + 1 < out && b.ok; ++k) { b.num(); u64 o = b.num(); if (o >= out) return false; f.bound[(size_t)o] = true; }
            if (in + 1 < out) return false;
            u64 np = in - (out - 1);
            if (np > 1) for (u64 k = 0; k < np && b.ok; ++k) b.num();
            f.un.assign((size_t)out, 0);
            s.fo.push_back(f);
        }
        if (b.num() != 12) return false;
        for (auto& f : s.fo) for (auto& u : f.un) u = b.num();
        while (b.ok && (id = b.num()) != 0) {
            if (id != 10) return false;
            std::vector<bool> h; std::vector<u32> c;
            if (!Digests(b, s.fo.size(), h, c)) return false;
            for (size_t i = 0; i < s.fo.size(); ++i) { s.fo[i].hasCrc = h[i]; s.fo[i].crc = c[i]; }
        }
        id = b.num();
    }
    if (!b.ok) return false;
    std::vector<u64> cnt(s.fo.size(), 1);
    bool sub = id == 8;
    if (sub) {
        id = b.num();
        if (id == 13) { u64 t = 0; for (auto& c : cnt) { c = b.num(); if (c > kMaxN || (t += c) > kMaxN) return false; } id = b.num(); }
    }
    for (size_t i = 0; i < s.fo.size(); ++i) {
        u64 left = s.fo[i].size();
        for (u64 k = 0; k < cnt[i]; ++k) {
            if (k + 1 < cnt[i]) { u64 v = sub && id == 9 ? b.num() : 0; if (v > left) return false; s.sz.push_back(v); left -= v; }
            else s.sz.push_back(left);
        }
    }
    if (sub && id == 9) id = b.num();
    s.crc.assign(s.sz.size(), 0); s.has.assign(s.sz.size(), false);
    std::vector<size_t> need; size_t at = 0;
    for (size_t i = 0; i < s.fo.size(); ++i) {
        if (cnt[i] == 1 && s.fo[i].hasCrc) { s.crc[at] = s.fo[i].crc; s.has[at] = true; }
        else for (u64 k = 0; k < cnt[i]; ++k) need.push_back(at + (size_t)k);
        at += (size_t)cnt[i];
    }
    while (sub && b.ok && id != 0) {
        if (id == 10) {
            std::vector<bool> h; std::vector<u32> c;
            if (!Digests(b, need.size(), h, c)) return false;
            for (size_t i = 0; i < need.size(); ++i) { s.crc[need[i]] = c[i]; s.has[need[i]] = h[i]; }
        } else b.skip(b.num());
        id = b.num();
    }
    if (sub && b.num() != 0) return false;
    return b.ok;
}
static bool List7z(ArcReader& r, std::vector<ArcEntry>& es) {
    string h;
    if (!ReadAt(r, 0, 32, h)) return false;
    u64 off = L64((const u8*)h.data() + 12), sz = L64((const u8*)h.data() + 20);
    if (sz == 0) return true;
    if (off > r.size || !ReadAt(r, 32 + off, sz, h)) return false;
    for (int depth = 0; depth < 4; ++depth) {
        B7 b{(const u8*)h.data(), (const u8*)h.data() + h.size()};
        u64 id = b.num();
        if (id == 0x17) {  // 눌러 둔 목록
            Streams s;
            if (!ReadStreams(b, s) || s.fo.empty() || s.pack.empty()) return false;
            const Folder& f = s.fo[0];
            if (f.coders != 1 || f.aes) return false;
            string pk, un;
            if (!ReadAt(r, 32 + s.packPos, s.pack[0], pk)) return false;
            if (f.method == 0) un = pk;
            else if (f.method != 0x030101 || f.prop.size() < 5 || !LzmaDecode((const u8*)f.prop.data(), (const u8*)pk.data(), pk.size(), un, (size_t)f.size())) return false;
            h.swap(un);
            continue;
        }
        if (id != 1) return false;
        Streams s;
        id = b.num();
        if (id == 2) { while (b.ok && b.num() != 0) b.skip(b.num()); id = b.num(); }
        if (id == 3) return false;
        if (id == 4) { if (!ReadStreams(b, s)) return false; id = b.num(); }
        if (id != 5) return id == 0;
        u64 n = b.num();
        if (n > kMaxN) return false;
        std::vector<ArcEntry> v((size_t)n);
        std::vector<bool> empty((size_t)n, false), emptyFile;
        size_t ne = 0;
        while (b.ok && (id = b.num()) != 0) {
            u64 ps = b.num();
            if (ps > (u64)(b.e - b.p)) return false;
            B7 q{b.p, b.p + ps};
            if (id == 14) { empty = q.bits((size_t)n); ne = std::count(empty.begin(), empty.end(), true); }
            else if (id == 15) emptyFile = q.bits(ne);
            else if (id == 17) {
                if (q.byte()) return false;
                for (auto& f : v) {
                    for (;;) {
                        if (q.e - q.p < 2) return false;
                        u32 c = L16(q.p); q.p += 2;
                        if (!c) break;
                        if (c >= 0xD800 && c < 0xDC00 && q.e - q.p >= 2) { u32 d = L16(q.p); q.p += 2; c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); }
                        if (c < 0x80) f.name += (char)c;
                        else if (c < 0x800) { f.name += (char)(0xC0 | c >> 6); f.name += (char)(0x80 | (c & 63)); }
                        else if (c < 0x10000) { f.name += (char)(0xE0 | c >> 12); f.name += (char)(0x80 | (c >> 6 & 63)); f.name += (char)(0x80 | (c & 63)); }
                        else { f.name += (char)(0xF0 | (c >> 18 & 7)); f.name += (char)(0x80 | (c >> 12 & 63)); f.name += (char)(0x80 | (c >> 6 & 63)); f.name += (char)(0x80 | (c & 63)); }
                    }
                }
            }
            b.p += ps;
        }
        for (auto& f : s.fo) if (f.aes) return false;
        size_t si = 0, ei = 0;
        for (size_t i = 0; i < v.size(); ++i) {
            v[i].utf8 = true;
            if (empty[i]) { v[i].dir = ei >= emptyFile.size() || !emptyFile[ei]; ++ei; continue; }
            if (si >= s.sz.size() || !s.has[si]) return false;
            v[i].size = s.sz[si]; v[i].crc = s.crc[si]; ++si;
        }
        es.swap(v);
        return b.ok;
    }
    return false;
}

bool ArcList(ArcReader& r, std::vector<ArcEntry>& es) {
    es.clear();
    string h;
    if (r.size < 22 || !ReadAt(r, 0, 8, h)) return false;
    bool ok;
    if (!memcmp(h.data(), "Rar!\x1A\x07\x01\x00", 8)) ok = ListRar5(r, es);
    else if (!memcmp(h.data(), "Rar!\x1A\x07\x00", 7)) ok = ListRar4(r, es);
    else if (!memcmp(h.data(), "7z\xBC\xAF\x27\x1C", 6)) ok = List7z(r, es);
    else ok = ListZip(r, es);
    if (!ok) es.clear();
    return ok;
}
