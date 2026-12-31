/* trpfs_core.h - (.401) reading single files out of Pokémon Legends Z-A's data.trpfs (Game Freak's Trinity engine),
   for the viewers. OUR reading of the layout, the same as ns2dig.py's:
     data.trpfs: "ONEPACK\0", u64 offset of its index; the index is a FlatBuffer {pack hashes [u64], pack offsets [u64]};
       a pack runs to the next pack (or the index).
     data.trpfd (next to it): a FlatBuffer {file hashes [u64], pack names [string], per file {pack number}, ...}.
     a pack (.trpak): a FlatBuffer {file hashes [u64], files [{_, compression u8, _, size u64, data [u8]}]}:
       compression 3 = Oodle, 255 = stored.
   Every hash is FNV-1a 64 with Trinity's starting value 0xCBF29CE484222645 of the path (or pack name), case kept.
   Oodle: the user's own oo2core_*_win64.dll next to ns2dig.exe. Include from vzip_core.h. */
#ifndef TRPFS_CORE_H
#define TRPFS_CORE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef struct { uint64_t hash, off, end; } TrPack;
typedef struct { uint64_t hash; uint32_t pack; } TrFile;     // pack: index into TrArc.pk
typedef struct { wchar_t path[2100]; int ok; TrPack *pk; int npk; TrFile *f; int nf; } TrArc;
static TrArc g_tr;

static uint64_t TrFnv(const char *s, size_t n) { uint64_t h = 0xCBF29CE484222645ull; for (size_t i = 0; i < n; i++) h = (h ^ (unsigned char)s[i]) * 0x100000001B3ull; return h; }
static uint32_t TrU32(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint64_t TrU64(const unsigned char *p) { return TrU32(p) | ((uint64_t)TrU32(p + 4) << 32); }
static int TrIsOnepack(const wchar_t *path) { unsigned char h[8]; return NupReadAt(path, 0, h, 8, NULL) && !memcmp(h, "ONEPACK", 8); }

/* FlatBuffers: field i of the table at t -> its offset, or 0 */
static size_t TrFld(const unsigned char *b, size_t n, size_t t, int i) {
    if (t + 4 > n) return 0;
    int32_t so = (int32_t)TrU32(b + t); int64_t vt = (int64_t)t - so;
    if (vt < 0 || (size_t)vt + 4 > n) return 0;
    unsigned vl = b[vt] | (b[vt + 1] << 8);
    if ((unsigned)(4 + 2 * i + 2) > vl || (size_t)vt + 4 + 2 * i + 2 > n) return 0;
    unsigned fo = b[vt + 4 + 2 * i] | (b[vt + 5 + 2 * i] << 8);
    return fo ? t + fo : 0;
}
/* the vector a field points to -> its first element and count */
static size_t TrVec(const unsigned char *b, size_t n, size_t fld, uint32_t *cnt) {
    *cnt = 0; if (!fld || fld + 4 > n) return 0;
    size_t v = fld + TrU32(b + fld); if (v + 4 > n) return 0;
    *cnt = TrU32(b + v); return v + 4;
}
static int TrPackCmpOff(const void *a, const void *b) { uint64_t x = ((const TrPack *)a)->off, y = ((const TrPack *)b)->off; return x < y ? -1 : x > y; }
static int TrPackCmpHash(const void *a, const void *b) { uint64_t x = ((const TrPack *)a)->hash, y = ((const TrPack *)b)->hash; return x < y ? -1 : x > y; }
static int TrFileCmp(const void *a, const void *b) { uint64_t x = ((const TrFile *)a)->hash, y = ((const TrFile *)b)->hash; return x < y ? -1 : x > y; }

static unsigned char *TrReadAll(const wchar_t *path, uint64_t off, uint64_t len) {
    if (len > (1ull << 31)) return NULL;
    unsigned char *b = (unsigned char *)malloc((size_t)len + 1);
    if (b && !NupReadAt(path, off, b, (size_t)len, NULL)) { free(b); return NULL; }
    return b;
}

static int TrOpen(const wchar_t *path) {
    if (g_tr.ok && !_wcsicmp(g_tr.path, path)) return 1;
    free(g_tr.pk); free(g_tr.f); memset(&g_tr, 0, sizeof g_tr);
    swprintf(g_tr.path, 2100, L"%ls", path);
    unsigned char h[16]; uint64_t fsz = 0;
    if (!NupReadAt(path, 0, h, 16, &fsz) || memcmp(h, "ONEPACK", 8)) return 0;
    uint64_t io = TrU64(h + 8);
    if (io < 16 || io >= fsz) return 0;
    size_t in = (size_t)(fsz - io);
    unsigned char *ib = TrReadAll(path, io, in);
    if (!ib) return 0;
    size_t r = TrU32(ib); uint32_t hn = 0, on = 0;
    size_t hv = TrVec(ib, in, TrFld(ib, in, r, 0), &hn), ov = TrVec(ib, in, TrFld(ib, in, r, 1), &on);
    if (!hn || hn != on || hv + 8ull * hn > in || ov + 8ull * on > in) { free(ib); return 0; }
    g_tr.pk = (TrPack *)calloc(hn, sizeof(TrPack)); g_tr.npk = (int)hn;
    for (uint32_t i = 0; i < hn; i++) { g_tr.pk[i].hash = TrU64(ib + hv + 8 * i); g_tr.pk[i].off = TrU64(ib + ov + 8 * i); }
    free(ib);
    qsort(g_tr.pk, hn, sizeof(TrPack), TrPackCmpOff);
    for (uint32_t i = 0; i < hn; i++) g_tr.pk[i].end = i + 1 < hn ? g_tr.pk[i + 1].off : io;
    qsort(g_tr.pk, hn, sizeof(TrPack), TrPackCmpHash);
    // data.trpfd next to it: which pack each file is in
    wchar_t fd[2100]; swprintf(fd, 2100, L"%ls", path);
    wchar_t *bs = wcsrchr(fd, L'\\'); if (bs) swprintf(bs + 1, 2100 - (bs + 1 - fd), L"data.trpfd");
    uint64_t fdn = 0;
    if (NupReadAt(fd, 0, NULL, 0, &fdn) && fdn > 16 && fdn < (1ull << 30)) {
        // (.402) read whole: inside a .nup data.trpfd is stored compressed, which NupReadAt (ranges only) can't read
        unsigned char *b = (unsigned char *)malloc((size_t)fdn + 1);
        FILE *ff = b ? NupWfopen(fd, L"rb") : NULL;
        if (ff) { if (fread(b, 1, (size_t)fdn, ff) != (size_t)fdn) { free(b); b = NULL; } fclose(ff); }
        else { free(b); b = NULL; }
        if (b) {
            size_t n = (size_t)fdn, rt = TrU32(b); uint32_t fhn = 0, pnn = 0, fin = 0;
            size_t fh = TrVec(b, n, TrFld(b, n, rt, 0), &fhn), pn = TrVec(b, n, TrFld(b, n, rt, 1), &pnn), fi = TrVec(b, n, TrFld(b, n, rt, 2), &fin);
            if (fhn && fhn == fin && fh + 8ull * fhn <= n && pn + 4ull * pnn <= n && fi + 4ull * fin <= n) {
                uint64_t *ph = (uint64_t *)calloc(pnn + 1, 8);
                for (uint32_t i = 0; i < pnn; i++) {
                    size_t s = pn + 4 * i + TrU32(b + pn + 4 * i);
                    if (s + 4 > n) continue; uint32_t sl = TrU32(b + s);
                    if (s + 4 + sl <= n) ph[i] = TrFnv((const char *)b + s + 4, sl);
                }
                g_tr.f = (TrFile *)calloc(fhn, sizeof(TrFile));
                for (uint32_t i = 0; i < fhn; i++) {
                    size_t t = fi + 4 * i + TrU32(b + fi + 4 * i), f0 = TrFld(b, n, t, 0);
                    uint64_t pi = f0 && f0 + 8 <= n ? TrU64(b + f0) : 0;
                    TrPack key = { pi < pnn ? ph[pi] : 0, 0, 0 };
                    TrPack *p = (TrPack *)bsearch(&key, g_tr.pk, g_tr.npk, sizeof(TrPack), TrPackCmpHash);
                    g_tr.f[g_tr.nf].hash = TrU64(b + fh + 8 * i); g_tr.f[g_tr.nf].pack = p ? (uint32_t)(p - g_tr.pk) : 0xFFFFFFFFu;
                    g_tr.nf++;
                }
                qsort(g_tr.f, g_tr.nf, sizeof(TrFile), TrFileCmp);
                free(ph);
            }
            free(b);
        }
    }
    g_tr.ok = 1;
    return 1;
}

typedef int64_t (*TrOodleFn)(const void *, int64_t, void *, int64_t, int, int, int, void *, int64_t, void *, void *, void *, int64_t, int);
#ifdef TR_TEST
static TrOodleFn TrOodle(void);
#else
static TrOodleFn TrOodle(void) {
    static int tried; static TrOodleFn fn;
    if (tried) return fn;
    tried = 1;
    wchar_t d[2100]; DWORD l = GetModuleFileNameW(NULL, d, 2100);
    if (!l || l >= 2100) return NULL;
    wchar_t *bs = wcsrchr(d, L'\\'); if (!bs) return NULL; bs[1] = 0;
    wchar_t pat[2100]; swprintf(pat, 2100, L"%lsoo2core_*_win64.dll", d);
    WIN32_FIND_DATAW fdw; HANDLE fh = FindFirstFileW(pat, &fdw);
    if (fh == INVALID_HANDLE_VALUE) return NULL;
    wchar_t best[MAX_PATH] = L"";
    do { if (wcscmp(fdw.cFileName, best) > 0) swprintf(best, MAX_PATH, L"%ls", fdw.cFileName); } while (FindNextFileW(fh, &fdw));
    FindClose(fh);
    wchar_t full[2100]; swprintf(full, 2100, L"%ls%ls", d, best);
    HMODULE m = LoadLibraryW(full);
    if (m) fn = (TrOodleFn)(void *)GetProcAddress(m, "OodleLZ_Decompress");
    return fn;
}
#endif

/* inner: the path below data.trpfs as the scan shows it - its real path, or _unnamed/<pack>/<16-digit hash>.
   Returns the file, unpacked (malloc'd), or NULL with err set. */
static unsigned char *TrReadMember(const wchar_t *arch, const char *inner, size_t *outN, char *err, size_t errN) {
    err[0] = 0;
    if (!TrOpen(arch)) { snprintf(err, errN, "The Trinity pack file (data.trpfs) couldn't be read."); return NULL; }
    char p[1200]; snprintf(p, sizeof p, "%s", inner); for (char *q = p; *q; q++) if (*q == '\\') *q = '/';
    const char *s = p[0] == '/' ? p + 1 : p;
    uint64_t h; int packIx = -1;
    if (!strncmp(s, "_unnamed/", 9)) {
        const char *sl = strrchr(s, '/');
        h = strtoull(sl + 1, NULL, 16);
        char pn[1200]; snprintf(pn, sizeof pn, "arc/%.*s", (int)(sl - (s + 9)), s + 9);
        TrPack key = { TrFnv(pn, strlen(pn)), 0, 0 };
        TrPack *pk = (TrPack *)bsearch(&key, g_tr.pk, g_tr.npk, sizeof(TrPack), TrPackCmpHash);
        if (!pk) { key.hash = TrFnv(pn + 4, strlen(pn + 4)); pk = (TrPack *)bsearch(&key, g_tr.pk, g_tr.npk, sizeof(TrPack), TrPackCmpHash); }
        if (!pk) { snprintf(err, errN, "The pack of %s wasn't found.", inner); return NULL; }
        packIx = (int)(pk - g_tr.pk);
    } else h = TrFnv(s, strlen(s));
    if (packIx < 0) {
        TrFile key = { h, 0 };
        TrFile *f = g_tr.f ? (TrFile *)bsearch(&key, g_tr.f, g_tr.nf, sizeof(TrFile), TrFileCmp) : NULL;
        if (!f) { snprintf(err, errN, g_tr.f ? "%s isn't in this pack file." : "data.trpfd (next to data.trpfs) couldn't be read, so %s can't be found.", inner); return NULL; }
        if (f->pack == 0xFFFFFFFFu) { snprintf(err, errN, "The pack holding %s wasn't found.", inner); return NULL; }
        packIx = (int)f->pack;
    }
    TrPack *pk = &g_tr.pk[packIx];
    if (pk->end <= pk->off || pk->end - pk->off > (1ull << 31)) { snprintf(err, errN, "This file's pack is too large to open here."); return NULL; }
    size_t n = (size_t)(pk->end - pk->off);
    unsigned char *b = TrReadAll(arch, pk->off, n);
    if (!b) { snprintf(err, errN, "The pack couldn't be read."); return NULL; }
    size_t r = TrU32(b); uint32_t hn = 0, fnn = 0;
    size_t hv = TrVec(b, n, TrFld(b, n, r, 0), &hn), fv = TrVec(b, n, TrFld(b, n, r, 1), &fnn);
    unsigned char *out = NULL;
    for (uint32_t i = 0; i < hn && i < fnn && hv + 8ull * hn <= n && fv + 4ull * fnn <= n; i++) {
        if (TrU64(b + hv + 8 * i) != h) continue;
        size_t t = fv + 4 * i + TrU32(b + fv + 4 * i);
        size_t f1 = TrFld(b, n, t, 1), f3 = TrFld(b, n, t, 3); uint32_t dn = 0;
        size_t dv = TrVec(b, n, TrFld(b, n, t, 4), &dn);
        int comp = f1 ? b[f1] : 255;
        uint64_t size = f3 && f3 + 8 <= n ? TrU64(b + f3) : dn;
        if (dv + (uint64_t)dn > n || size > (1ull << 31)) { snprintf(err, errN, "The file's data is outside its pack."); break; }
        if (comp == 255 || (comp != 3 && size == dn)) { out = (unsigned char *)malloc(dn + 1); if (out) { memcpy(out, b + dv, dn); *outN = dn; } break; }
        if (comp != 3) { snprintf(err, errN, "Compression type %d isn't known.", comp); break; }
        TrOodleFn od = TrOodle();
        if (!od) { snprintf(err, errN, "This file is Oodle-compressed: put oo2core_9_win64.dll (from Unreal Engine or a PC game) next to ns2dig.exe to open it."); break; }
        out = (unsigned char *)malloc((size_t)size + 1);
        if (!out) { snprintf(err, errN, "Out of memory."); break; }
        int64_t got = od(b + dv, dn, out, (int64_t)size, 1, 0, 0, NULL, 0, NULL, NULL, NULL, 0, 3);
        if (got != (int64_t)size) { free(out); out = NULL; snprintf(err, errN, "Oodle couldn't unpack this file."); break; }
        *outN = (size_t)size; break;
    }
    if (!out && !err[0]) snprintf(err, errN, "%s isn't in its pack.", inner);
    free(b);
    return out;
}

/* (.401) Wwise .pck (AKPK): a bank or sound inside it, as the scan names it: <language>/<id>.bnk or .wem.
   Header: 'AKPK', u32 header size, u32 version, u32 sizes of the language map, the bank table, the sound table (and,
   with a 24-byte+ header, the external-sound table); each table: u32 count, then entries of 20 bytes (u32 id) or 24
   (u64 id): id, block size, size, start block, language id. OUR reading, the same as ns2dig.py's. */
static int AkIsPck(const wchar_t *path) { unsigned char h[4]; return NupReadAt(path, 0, h, 4, NULL) && !memcmp(h, "AKPK", 4); }
static unsigned char *AkReadMember(const wchar_t *arch, const char *inner, size_t *outN, char *err, size_t errN) {
    err[0] = 0;
    unsigned char h[28]; uint64_t fsz = 0;
    if (!NupReadAt(arch, 0, h, 28, &fsz) || memcmp(h, "AKPK", 4)) { snprintf(err, errN, "The Wwise package couldn't be read."); return NULL; }
    uint32_t hsz = TrU32(h + 4), lmap = TrU32(h + 12), blut = TrU32(h + 16), slut = TrU32(h + 20), ext = TrU32(h + 24);
    int hasExt = 20ull + lmap + blut + slut + ext == hsz;
    if (!hasExt) ext = 0;
    if (hsz > (1u << 28) || hsz + 8ull > fsz) { snprintf(err, errN, "The Wwise package's header is damaged."); return NULL; }
    unsigned char *hd = TrReadAll(arch, 8, hsz);
    if (!hd) { snprintf(err, errN, "The Wwise package couldn't be read."); return NULL; }
    char p[1200]; snprintf(p, sizeof p, "%s", inner); for (char *q = p; *q; q++) if (*q == '\\') *q = '/';
    char *sl = strrchr(p, '/'); const char *fn = sl ? sl + 1 : p; if (sl) *sl = 0;
    const char *lang = sl ? p : "";
    int isBnk = strstr(fn, ".bnk") != NULL;
    char *ide; uint64_t id = strtoull(fn, &ide, 10);
    if (ide == fn || *ide != '.') {                  // a bank shown by its name: Wwise's id of it (FNV-1 32, lower case)
        uint32_t w = 2166136261u; const char *dot = strrchr(fn, '.');
        for (const char *q = fn; *q && q != dot; q++) { unsigned char ch = (unsigned char)*q; if (ch >= 'A' && ch <= 'Z') ch += 32; w = (w * 16777619u) ^ ch; }
        id = w;
    }
    size_t o = hasExt ? 20 : 16;
    // the language's id
    int64_t lid = -1; char *endp; long ln = strtol(lang, &endp, 10); if (*lang && !*endp) lid = ln;
    if (lid < 0 && o + lmap <= hsz && lmap >= 4) {
        const unsigned char *lm = hd + o; uint32_t nl = TrU32(lm);
        for (uint32_t k = 0; k < nl && k < 64 && 4 + 8 * k + 8 <= lmap; k++) {
            uint32_t so = TrU32(lm + 4 + 8 * k), li = TrU32(lm + 8 + 8 * k);
            if (so >= lmap) continue;
            char nm[128]; int j = 0; const unsigned char *r = lm + so;
            int wide = so + 1 < lmap && r[1] == 0;
            for (size_t q = 0; j < 127 && so + q < lmap; q += wide ? 2 : 1) { if (!r[q]) break; nm[j++] = (char)r[q]; }
            nm[j] = 0;
            if (!_stricmp(nm, lang)) { lid = li; break; }
        }
    }
    o += lmap;
    uint32_t sizes[3] = { blut, slut, ext };
    unsigned char *out = NULL;
    for (int t = 0; t < 3 && !out; t++) {
        const unsigned char *tb = hd + o; uint32_t sz = sizes[t];
        if (o + sz > hsz) break;
        o += sz;
        if ((t == 0) != isBnk || sz < 4) continue;
        uint32_t n = TrU32(tb); if (!n) continue;
        uint32_t es = (sz - 4) / n; if (es != 20 && es != 24) continue;
        for (uint32_t k = 0; k < n; k++) {
            const unsigned char *e = tb + 4 + es * k;
            uint64_t eid = es == 24 ? TrU64(e) : TrU32(e); const unsigned char *r = e + (es == 24 ? 8 : 4);
            uint32_t bs = TrU32(r), size = TrU32(r + 4), sb = TrU32(r + 8), li = TrU32(r + 12);
            if (eid != id || (lid >= 0 && li != (uint32_t)lid)) continue;
            uint64_t off = (uint64_t)sb * (bs ? bs : 1);
            if (off + size > fsz) { snprintf(err, errN, "This file is outside the package."); break; }
            out = TrReadAll(arch, off, size);
            if (out) *outN = size; else snprintf(err, errN, "This file couldn't be read from the package.");
            break;
        }
    }
    free(hd);
    if (!out && !err[0]) snprintf(err, errN, "%s isn't in this Wwise package.", inner);
    return out;
}
#endif
