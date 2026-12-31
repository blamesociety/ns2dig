/* vzip_core.h - (.385) reading single files out of a VZIP archive (Star Fox's data.zip) for the players, straight from
   the dump or a .nup (only the pieces needed are read). OUR reading of the layout, the same as ns2dig.py's:
     'VZIP', u32 count, count x 40-byte records (u32 id, u32 name offset, u32 0, u64 data offset, u64 stored size,
     u64 size, u32 1 = LZ4), then a table of names (16 hex digits each, 4 bytes in), then an ordinary ZIP64.
   A name is the FNV-1a 64-bit hash of the file's lower-case path. LZ4 data: 64 KB pieces, each a u32 length and an LZ4
   block that may refer back into the piece before it. In one file seen, a block of bytes neither index mentions sits
   between two zip entries: where it is is found by checking the zip's own entry headers (binary search).
   Include after nupfs.h. */
#ifndef VZIP_CORE_H
#define VZIP_CORE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef struct { uint64_t hash, off, stored, size; int lz4; } VzEnt;
typedef struct { wchar_t path[2100]; int ok; VzEnt *e; int n; uint64_t fsize, shift, cut; } VzArc;
static VzArc g_vz;                                   // the last archive opened (its index stays loaded)

static uint64_t VzFnv(const char *s) { uint64_t h = 0xCBF29CE484222325ull; for (; *s; s++) { unsigned char c = (unsigned char)*s; if (c >= 'A' && c <= 'Z') c += 32; h = (h ^ c) * 0x100000001B3ull; } return h; }
static uint32_t VzU32(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint64_t VzU64(const unsigned char *p) { return VzU32(p) | ((uint64_t)VzU32(p + 4) << 32); }
static int VzRead(const wchar_t *path, uint64_t off, void *buf, size_t len) {
    while (len) { unsigned long k = len > (1u << 30) ? (1u << 30) : (unsigned long)len;
        if (!NupReadAt(path, off, buf, k, NULL)) return 0; off += k; buf = (char *)buf + k; len -= k; }
    return 1;
}
// (.401) also Pokémon Z-A's data.trpfs (ONEPACK): files inside it are read the same way (trpfs_core.h)
static int VzIsVzip(const wchar_t *path) { unsigned char h[8]; return NupReadAt(path, 0, h, 8, NULL) && (!memcmp(h, "VZIP", 4) || !memcmp(h, "ONEPACK", 8) || !memcmp(h, "AKPK", 4)); }
#include "trpfs_core.h"
static int VzCmp(const void *a, const void *b) { uint64_t x = ((const VzEnt *)a)->hash, y = ((const VzEnt *)b)->hash; return x < y ? -1 : x > y; }

typedef struct { uint64_t lo; char name[17]; } VzLh;
static int VzLhCmp(const void *a, const void *b) { uint64_t x = ((const VzLh *)a)->lo, y = ((const VzLh *)b)->lo; return x < y ? -1 : x > y; }
static int VzLhAt(const wchar_t *path, const VzLh *z, uint64_t d) {
    unsigned char b[30 + 17];
    size_t nl = strlen(z->name);
    if (!VzRead(path, z->lo + d, b, 30 + nl)) return 0;
    return !memcmp(b, "PK\x03\x04", 4) && !memcmp(b + 30, z->name, nl);
}
// the zip's own offsets vs the file: shift and where it starts (cut); 0 = couldn't place it (offsets used as they are)
static void VzLayout(VzArc *a) {
    a->shift = 0; a->cut = 0;
    size_t tn = a->fsize < 65558 ? (size_t)a->fsize : 65558;
    unsigned char *t = (unsigned char *)malloc(tn); if (!t) return;
    uint64_t tb = a->fsize - tn;
    if (!VzRead(a->path, tb, t, tn)) { free(t); return; }
    long e = -1, l = -1;
    for (long i = (long)tn - 4; i >= 0; i--) {
        if (e < 0 && !memcmp(t + i, "PK\x06\x06", 4)) e = i;
        if (l < 0 && !memcmp(t + i, "PK\x06\x07", 4)) l = i;
        if (e >= 0 && l >= 0) break;
    }
    if (e < 0 || l < 0 || (size_t)e + 56 > tn) { free(t); return; }
    uint64_t cds = VzU64(t + e + 40), cdo = VzU64(t + e + 48), shift = (tb + e) - VzU64(t + l + 8);
    free(t);
    if (!shift) return;
    if (cds > 512u << 20) return;
    unsigned char *cd = (unsigned char *)malloc((size_t)cds); if (!cd) return;
    if (!VzRead(a->path, cdo + shift, cd, (size_t)cds)) { free(cd); return; }
    int cap = 1024, n = 0; VzLh *z = (VzLh *)malloc(cap * sizeof *z);
    size_t o = 0;
    while (z && o + 46 <= cds && !memcmp(cd + o, "PK\x01\x02", 4)) {
        uint32_t cs = VzU32(cd + o + 20), us = VzU32(cd + o + 24); uint16_t nl = cd[o + 28] | cd[o + 29] << 8, xl = cd[o + 30] | cd[o + 31] << 8, cl = cd[o + 32] | cd[o + 33] << 8;
        uint64_t lo = VzU32(cd + o + 42);
        if (o + 46 + nl + xl > cds) break;
        const unsigned char *x = cd + o + 46 + nl; size_t p = 0;
        while (p + 4 <= xl) { uint16_t id = x[p] | x[p + 1] << 8, hs = x[p + 2] | x[p + 3] << 8; size_t q = p + 4;
            if (id == 1) { if (us == 0xFFFFFFFFu) q += 8; if (cs == 0xFFFFFFFFu) q += 8; if (lo == 0xFFFFFFFFu && q + 8 <= p + 4 + hs) lo = VzU64(x + q); }
            p += 4 + hs; }
        if (n == cap) { VzLh *t2 = (VzLh *)realloc(z, (cap *= 2) * sizeof *z); if (!t2) break; z = t2; }
        z[n].lo = lo; size_t k = nl < 16 ? nl : 16; memcpy(z[n].name, cd + o + 46, k); z[n].name[k] = 0; n++;
        o += 46 + nl + xl + cl;
    }
    free(cd);
    if (!z || n < 2) { free(z); return; }
    qsort(z, n, sizeof *z, VzLhCmp);
    if (VzLhAt(a->path, &z[n - 1], 0) || !VzLhAt(a->path, &z[n - 1], shift) || !VzLhAt(a->path, &z[0], 0)) { free(z); return; }
    int lo = 0, hi = n - 1;
    while (hi - lo > 1) { int m = (lo + hi) / 2; if (VzLhAt(a->path, &z[m], 0)) lo = m; else if (VzLhAt(a->path, &z[m], shift)) hi = m; else { free(z); return; } }
    a->shift = shift; a->cut = z[hi].lo;
    free(z);
}
static int VzOpen(const wchar_t *path) {
    if (g_vz.ok && !_wcsicmp(g_vz.path, path)) return 1;
    free(g_vz.e); memset(&g_vz, 0, sizeof g_vz);
    swprintf(g_vz.path, 2100, L"%ls", path);
    unsigned char h[8];
    if (!NupReadAt(path, 0, h, 8, &g_vz.fsize) || memcmp(h, "VZIP", 4)) return 0;
    uint32_t n = VzU32(h + 4);
    if (!n || n > 50000000u) return 0;
    unsigned char *rec = (unsigned char *)malloc((size_t)n * 40);
    if (!rec || !VzRead(path, 8, rec, (size_t)n * 40)) { free(rec); return 0; }
    uint32_t maxNo = 0; for (uint32_t i = 0; i < n; i++) { uint32_t no = VzU32(rec + i * 40 + 4); if (no > maxNo) maxNo = no; }
    size_t nl = (size_t)maxNo + 64; unsigned char *nm = (unsigned char *)calloc(nl + 8, 1);
    if (!nm || !VzRead(path, 8 + (uint64_t)n * 40, nm, nl)) { free(rec); free(nm); return 0; }
    int base = 4;                                     // check the 4 bytes before the names, don't assume them
    for (int tryb = 0; tryb < 2; tryb++) {
        int b = tryb ? 0 : 4, good = 1;
        for (uint32_t i = 0; i < n && i < 50 && good; i++) { const unsigned char *s = nm + b + VzU32(rec + i * 40 + 4); int k = 0;
            while (k < 17 && s[k] && strchr("0123456789abcdefABCDEF", s[k])) k++; if (!k || s[k]) good = 0; }
        if (good) { base = b; break; }
    }
    g_vz.e = (VzEnt *)malloc((size_t)n * sizeof(VzEnt));
    if (!g_vz.e) { free(rec); free(nm); return 0; }
    for (uint32_t i = 0; i < n; i++) {
        const unsigned char *r = rec + i * 40; VzEnt *e = &g_vz.e[i];
        e->hash = strtoull((const char *)nm + base + VzU32(r + 4), NULL, 16);
        e->off = VzU64(r + 12); e->stored = VzU64(r + 20); e->size = VzU64(r + 28); e->lz4 = VzU32(r + 36) == 1;
    }
    free(rec); free(nm);
    g_vz.n = (int)n;
    qsort(g_vz.e, n, sizeof(VzEnt), VzCmp);
    VzLayout(&g_vz);
    g_vz.ok = 1;
    return 1;
}
// plain LZ4 block; prefix = output before it that matches may refer to (out points just after it). -1 on bad data.
static long VzLz4(const unsigned char *s, size_t n, unsigned char *out, size_t cap, size_t prefix) {
    size_t i = 0, o = 0;
    while (i < n) {
        unsigned tok = s[i++]; size_t ln = tok >> 4;
        if (ln == 15) { unsigned c; do { if (i >= n) return -1; c = s[i++]; ln += c; } while (c == 255); }
        if (i + ln > n || o + ln > cap) return -1;
        memcpy(out + o, s + i, ln); i += ln; o += ln;
        if (i >= n) break;
        if (i + 2 > n) return -1;
        size_t off = s[i] | (s[i + 1] << 8); i += 2;
        size_t ml = tok & 15;
        if (ml == 15) { unsigned c; do { if (i >= n) return -1; c = s[i++]; ml += c; } while (c == 255); }
        ml += 4;
        if (!off || off > o + prefix || o + ml > cap) return -1;
        unsigned char *d = out + o; const unsigned char *src = d - off;
        for (size_t k = 0; k < ml; k++) d[k] = src[k];
        o += ml;
    }
    return (long)o;
}
/* inner: the path below the archive as the scan shows it - its real path (data/eclipse/...) or its 16-digit name.
   Returns the file, unpacked (malloc'd), or NULL with err set. */
static unsigned char *VzReadMember(const wchar_t *arch, const char *inner, size_t *outN, char *err, size_t errN) {
    if (TrIsOnepack(arch)) return TrReadMember(arch, inner, outN, err, errN);
    if (AkIsPck(arch)) return AkReadMember(arch, inner, outN, err, errN);         // (.401) Wwise .pck
    if (!VzOpen(arch)) { snprintf(err, errN, "The VZIP archive couldn't be read."); return NULL; }
    char p[1200]; snprintf(p, sizeof p, "%s", inner); for (char *q = p; *q; q++) if (*q == '\\') *q = '/';
    uint64_t h; size_t pl = strlen(p);
    int hex = pl >= 1 && pl <= 16; for (size_t k = 0; k < pl && hex; k++) hex = strchr("0123456789abcdefABCDEF", p[k]) != NULL;
    h = hex ? strtoull(p, NULL, 16) : VzFnv(p[0] == '/' ? p + 1 : p);
    VzEnt key = { h, 0, 0, 0, 0 }; VzEnt *e = (VzEnt *)bsearch(&key, g_vz.e, g_vz.n, sizeof(VzEnt), VzCmp);
    if (!e) { snprintf(err, errN, "%s isn't in this archive.", inner); return NULL; }
    if (e->size > (1ull << 31) || e->stored > (1ull << 31)) { snprintf(err, errN, "This file is too large to open here."); return NULL; }
    uint64_t off = e->off + (g_vz.shift && e->off >= g_vz.cut ? g_vz.shift : 0);
    unsigned char *st = (unsigned char *)malloc((size_t)e->stored + 1);
    if (!st || !VzRead(arch, off, st, (size_t)e->stored)) { free(st); snprintf(err, errN, "The file's data couldn't be read from the archive."); return NULL; }
    if (!e->lz4) { *outN = (size_t)e->size <= e->stored ? (size_t)e->size : (size_t)e->stored; return st; }
    unsigned char *out = (unsigned char *)malloc((size_t)e->size + 1);
    if (!out) { free(st); snprintf(err, errN, "Out of memory."); return NULL; }
    size_t i = 0, o = 0;
    while (i + 4 <= e->stored && o < e->size) {
        uint32_t n = VzU32(st + i); i += 4;
        if (i + n > e->stored) break;
        size_t want = e->size - o < 65536 ? (size_t)(e->size - o) : 65536;
        long got = VzLz4(st + i, n, out + o, want, o < 65536 ? o : 65536);
        if (got <= 0) break;
        o += (size_t)got; i += n;
    }
    free(st);
    if (o != e->size) { free(out); snprintf(err, errN, "The file's LZ4 data couldn't be unpacked."); return NULL; }
    *outN = o; return out;
}
/* a dump path that goes into a VZIP archive (...\romfs\data.zip\data\eclipse\...): split it. 1 = yes. */
static __attribute__((unused)) int VzSplit(const wchar_t *path, wchar_t *arch, size_t archN, char *inner, size_t innerN) {
    wchar_t t[2100]; swprintf(t, 2100, L"%ls", path);
    for (size_t i = 0; t[i]; i++) {
        int el = !_wcsnicmp(t + i, L".zip\\", 5) ? 4 : !_wcsnicmp(t + i, L".trpfs\\", 7) ? 6 : !_wcsnicmp(t + i, L".pck\\", 5) ? 4 : 0;   // (.401) .trpfs, .pck
        if (t[i] != L'.' || !el) continue;
        t[i + el] = 0;
        DWORD at = GetFileAttributesW(t);
        int hit = at != INVALID_FILE_ATTRIBUTES && !(at & FILE_ATTRIBUTE_DIRECTORY) && VzIsVzip(t);
        t[i + el] = L'\\';
        if (hit) {
            swprintf(arch, archN, L"%.*ls", (int)(i + el), t);
            WideCharToMultiByte(CP_UTF8, 0, t + i + el + 1, -1, inner, (int)innerN, NULL, NULL);
            return 1;
        }
    }
    return 0;
}
#endif
