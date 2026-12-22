/* nupfs.c - see nupfs.h. Reads the NUP v1 format (github.com/a55uka/nup, SPEC.md, MIT): a superblock,
   a table of contents (packages, directories, files, a child list and a string pool) and the files'
   data, each stored raw or as one zstd frame. Nothing in a .nup is encrypted, so no keys are needed.

   What is our choice rather than the format's:
   - the folder names the packages appear under (base, updates\<version>, dlc\<title id>\<n>) are the
     layout the format's own packer reads and unpacker writes; n counts a title's DLC packages from 0
   - names are matched without regard to case, as Windows matches file names (the format's are
     case-sensitive; two names differing only in case would show the first)
   - the TOC's SHA-256 is not checked; every offset and size is checked against the file instead
   - a file opened inside the archive is unpacked into a temporary file that Windows deletes when it
     is closed (in %TEMP%\ns2dig_nup), so code that reads files with Windows calls reads it as usual */
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NUPFS_IMPL
#include <windows.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <io.h>
#include <fcntl.h>
#include <errno.h>
#include "zstd.h"
#include "nupfs.h"

typedef struct {
    wchar_t *name;           // the name shown (UTF-16)
    wchar_t *key;            // the lower-case path below the archive, components joined by '\'
    int parent, first, next; // first child, next sibling (-1 none)
    int dir;
    uint64_t size, off, esz; int codec;
} NupNode;

typedef struct NupArc {
    wchar_t path[1024], lpath[1024];  // the .nup as given (no \\?\ prefix) and lower-case
    int ok;                           // 0: a file named .nup that isn't a NUP this reads
    uint64_t fsize; FILETIME ft;
    NupNode *n; int nn, cn;
    int *hash; int hcap;              // node index + 1 by key hash (0 empty)
    struct NupArc *nextArc;
} NupArc;

static wchar_t g_why[200];   // why the last archive couldn't be read
const wchar_t *NupWhy(void) { return g_why; }
#define WHY(...) swprintf(g_why, 200, __VA_ARGS__)
static CRITICAL_SECTION g_cs; static volatile LONG g_csInit;
static NupArc *g_arcs;

static void NupLock(void) {
    if (InterlockedCompareExchange(&g_csInit, 1, 0) == 0) { InitializeCriticalSection(&g_cs); InterlockedExchange(&g_csInit, 2); }
    while (g_csInit != 2) Sleep(0);
    EnterCriticalSection(&g_cs);
}
static void NupUnlock(void) { LeaveCriticalSection(&g_cs); }

static uint32_t Rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t Rd64(const uint8_t *p) { return Rd32(p) | (uint64_t)Rd32(p + 4) << 32; }

static uint32_t HashKey(const wchar_t *k) { uint32_t h = 2166136261u; for (; *k; k++) { h ^= (uint16_t)*k; h *= 16777619u; } return h; }

static int ReadAt(HANDLE h, uint64_t off, void *buf, DWORD len) {
    OVERLAPPED ov; ZeroMemory(&ov, sizeof ov); ov.Offset = (DWORD)off; ov.OffsetHigh = (DWORD)(off >> 32);
    DWORD got = 0; return ReadFile(h, buf, len, &got, &ov) && got == len;
}

static int AddNode(NupArc *a, const wchar_t *name, int parent, int dir) {
    if (a->nn >= a->cn) {
        int nc = a->cn ? a->cn * 2 : 1024; NupNode *x = (NupNode *)realloc(a->n, nc * sizeof *x); if (!x) return -1;
        a->n = x; a->cn = nc;
    }
    int id = a->nn++; NupNode *d = &a->n[id]; ZeroMemory(d, sizeof *d);
    d->parent = parent; d->first = d->next = -1; d->dir = dir;
    d->name = _wcsdup(name ? name : L"");
    if (parent < 0) d->key = _wcsdup(L"");
    else {
        const wchar_t *pk = a->n[parent].key; size_t l = wcslen(pk) + wcslen(d->name) + 2;
        d->key = (wchar_t *)malloc(l * sizeof(wchar_t));
        if (d->key) { if (*pk) swprintf(d->key, l, L"%ls\\%ls", pk, d->name); else swprintf(d->key, l, L"%ls", d->name); CharLowerW(d->key); }
        // link as the last child (keeps the archive's sorted order)
        int *pp = &a->n[parent].first; while (*pp >= 0) pp = &a->n[*pp].next; *pp = id;
    }
    if (!d->name || !d->key) return -1;
    return id;
}
// a child of 'parent' by name (case-insensitive), or -1
static int Child(NupArc *a, int parent, const wchar_t *name) {
    for (int c = a->n[parent].first; c >= 0; c = a->n[c].next) if (!_wcsicmp(a->n[c].name, name)) return c;
    return -1;
}
static int Lookup(NupArc *a, const wchar_t *key) {
    if (!a->hcap) return -1;
    uint32_t h = HashKey(key) & (a->hcap - 1);
    for (;;) { int v = a->hash[h]; if (!v) return -1; if (!wcscmp(a->n[v - 1].key, key)) return v - 1; h = (h + 1) & (a->hcap - 1); }
}

typedef struct { const uint8_t *toc; uint64_t tsz; uint32_t P, npk; uint64_t nd, nf, nch; uint64_t pkOff, dOff, fOff, cOff, sOff, sSz; uint64_t fsize, blob; int al; uint32_t oSize, oOff, oEsz, oCodec; } Toc;   // al: 1 = fields on natural boundaries (the files made by the format's tools), 0 = the spec's offset table

static int NameAt(const Toc *t, uint32_t off, uint32_t len, wchar_t *out, int cap) {
    if ((uint64_t)off + len > t->sSz || len > 4096) return 0;
    int n = MultiByteToWideChar(CP_UTF8, 0, (const char *)t->toc + t->sOff + off, (int)len, out, cap - 1);
    if (n <= 0 && len) return 0;
    out[n] = 0;
    for (int i = 0; i < n; i++) if (out[i] == L'\\' || out[i] == L'/') return 0;   // a name is one path component
    return 1;
}
// copy the archive directory 'di' (its children) under our node 'vp'
static int AddTree(NupArc *a, const Toc *t, uint32_t di, int vp, int depth) {
    if (depth > 64 || di >= t->nd) return 0;
    const uint8_t *d = t->toc + t->dOff + (uint64_t)di * 0x18;
    uint32_t first = Rd32(d + 8), cnt = Rd32(d + 12);
    if ((uint64_t)first + cnt > t->nch) return 0;
    for (uint32_t k = 0; k < cnt; k++) {
        uint32_t id = Rd32(t->toc + t->cOff + (uint64_t)(first + k) * 4);
        wchar_t nm[1100];
        if (id < t->nd) {
            const uint8_t *c = t->toc + t->dOff + (uint64_t)id * 0x18;
            if (!NameAt(t, Rd32(c), Rd32(c + 4), nm, 1100)) return 0;
            if (Child(a, vp, nm) >= 0) continue;
            int v = AddNode(a, nm, vp, 1); if (v < 0 || !AddTree(a, t, id, v, depth + 1)) return 0;
        } else {
            uint64_t fi = (uint64_t)id - t->nd; if (fi >= t->nf) return 0;
            const uint8_t *f = t->toc + t->fOff + fi * 0x50;
            if (!NameAt(t, Rd32(f), Rd32(f + 4), nm, 1100)) return 0;
            uint64_t size = Rd64(f + t->oSize), off = Rd64(f + t->oOff), esz = Rd64(f + t->oEsz); int codec = f[t->oCodec];
            if (codec > 1) { WHY(L"%ls is stored with codec %d (this reads 0 raw and 1 zstd)", nm, codec); return 0; }
            if (esz && (off < t->blob || off + esz > t->fsize || off + esz < off)) { WHY(L"%ls: data at %llu size %llu is outside the file", nm, (unsigned long long)off, (unsigned long long)esz); return 0; }
            if (codec == 0 && esz != size) { WHY(L"%ls: stored raw but %llu bytes for %llu", nm, (unsigned long long)esz, (unsigned long long)size); return 0; }
            if (Child(a, vp, nm) >= 0) continue;
            int v = AddNode(a, nm, vp, 0); if (v < 0) return 0;
            a->n[v].size = size; a->n[v].off = off; a->n[v].esz = esz; a->n[v].codec = codec;
        }
    }
    return 1;
}
// does a package record size P give a consistent TOC?
static int TryLayout(Toc *t, uint32_t P, int al) {
    uint64_t fixed = 0x30 + (uint64_t)P * t->npk + 0x18 * t->nd + 0x50 * t->nf;
    if (t->sOff < fixed || (t->sOff - fixed) % 4) return 0;
    t->al = al;
    if (al) { t->oSize = 0x08; t->oOff = 0x10; t->oEsz = 0x18; t->oCodec = 0x40; } else { t->oSize = 0x0C; t->oOff = 0x34; t->oEsz = 0x3C; t->oCodec = 0x44; }
    t->P = P; t->pkOff = 0x30; t->dOff = 0x30 + (uint64_t)P * t->npk; t->fOff = t->dOff + 0x18 * t->nd; t->cOff = t->fOff + 0x50 * t->nf;
    t->nch = (t->sOff - fixed) / 4;
    uint64_t sum = 0;
    for (uint64_t i = 0; i < t->nd; i++) {
        const uint8_t *d = t->toc + t->dOff + i * 0x18;
        uint32_t no = Rd32(d), nl = Rd32(d + 4), fc = Rd32(d + 8), cc = Rd32(d + 12);
        if ((uint64_t)no + nl > t->sSz || (uint64_t)fc + cc > t->nch) return 0;
        sum += cc;
    }
    if (sum > t->nch || t->nch - sum > 3) return 0;                       // (the child list fills the gap, bar padding)
    for (uint32_t i = 0; i < t->npk; i++) {
        const uint8_t *p = t->toc + t->pkOff + (uint64_t)i * P;
        if (Rd32(p + 8) >= t->nd || p[0x18] > 4 || p[0x19] > 1 || p[0x1A] || p[0x1B]) return 0;   // (kind, flags, zero fields)
        if (al ? (Rd32(p + 0x1C) || Rd32(p + 0x2C)) : Rd32(p + 0x28)) return 0;
        uint32_t ex = Rd32(p + 0x0C), ro = Rd32(p + 0x10);
        if ((ex != 0xFFFFFFFFu && ex >= t->nd) || (ro != 0xFFFFFFFFu && ro >= t->nd)) return 0;
    }
    // every file's data inside the file, codec known, raw sizes matching
    for (uint64_t i = 0; i < t->nf; i++) {
        const uint8_t *f = t->toc + t->fOff + i * 0x50;
        uint64_t size = Rd64(f + t->oSize), off = Rd64(f + t->oOff), esz = Rd64(f + t->oEsz); int codec = f[t->oCodec];
        if (codec > 3 || (esz && (off < t->blob || off + esz > t->fsize || off + esz < off)) || (codec == 0 && esz != size)) return 0;
    }
    return sum == t->nch ? 2 : 1;
}

static void ArcFreeNodes(NupArc *a) {
    for (int i = 0; i < a->nn; i++) { free(a->n[i].name); free(a->n[i].key); }
    free(a->n); a->n = NULL; a->nn = a->cn = 0; free(a->hash); a->hash = NULL; a->hcap = 0;
}

static int ArcLoad(NupArc *a) {
    g_why[0] = 0;
    HANDLE h = CreateFileW(a->path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) { WHY(L"the file couldn't be opened (error %lu)", GetLastError()); return 0; }
    int ok = 0; uint8_t sb[0x80]; uint8_t *toc = NULL;
    LARGE_INTEGER fs; BY_HANDLE_FILE_INFORMATION bi;
    if (!GetFileSizeEx(h, &fs) || !GetFileInformationByHandle(h, &bi)) { WHY(L"its size couldn't be read"); goto done; }
    a->fsize = (uint64_t)fs.QuadPart; a->ft = bi.ftLastWriteTime;
    if (!ReadAt(h, 0, sb, 0x80)) { WHY(L"the header couldn't be read"); goto done; }
    if (memcmp(sb, "NUP\x01", 4)) { WHY(L"it starts with %02X %02X %02X %02X, not NUP 01", sb[0], sb[1], sb[2], sb[3]); goto done; }
    {
        uint32_t hsz = sb[4] | sb[5] << 8; uint64_t tocOff = Rd64(sb + 8), tocSz = Rd64(sb + 0x10), blob = Rd64(sb + 0x38), fsz = Rd64(sb + 0x40);
        uint32_t npk = Rd32(sb + 0x48), flags = Rd32(sb + 0x4C);
        if (hsz < 0x80 || tocOff != hsz || tocSz < 0x30 || tocSz > (1ull << 30) || blob < tocOff + tocSz || fsz != a->fsize || !npk || flags) {
            WHY(L"header: size %u, TOC at %llu size %llu, data at %llu, file size %llu (actual %llu), %u packages, flags %X", hsz, (unsigned long long)tocOff, (unsigned long long)tocSz, (unsigned long long)blob, (unsigned long long)fsz, (unsigned long long)a->fsize, npk, flags); goto done; }
        toc = (uint8_t *)malloc((size_t)tocSz); if (!toc || !ReadAt(h, tocOff, toc, (DWORD)tocSz)) { WHY(L"the table of contents (%llu bytes) couldn't be read", (unsigned long long)tocSz); goto done; }
        if (memcmp(toc, "TOC\x01", 4) || Rd32(toc + 4) != npk) { WHY(L"the table of contents starts %02X %02X %02X %02X, %u packages (header: %u)", toc[0], toc[1], toc[2], toc[3], Rd32(toc + 4), npk); goto done; }
        Toc t; ZeroMemory(&t, sizeof t);
        t.toc = toc; t.tsz = tocSz; t.npk = npk; t.nd = Rd64(toc + 8); t.nf = Rd64(toc + 0x10); t.sOff = Rd64(toc + 0x18); t.sSz = Rd64(toc + 0x20);
        t.fsize = a->fsize; t.blob = blob;
        if (t.nd > (1u << 26) || t.nf > (1u << 26) || t.sOff > tocSz || t.sSz > tocSz - t.sOff) { WHY(L"TOC counts: %llu folders, %llu files, names at %llu size %llu (TOC %llu)", (unsigned long long)t.nd, (unsigned long long)t.nf, (unsigned long long)t.sOff, (unsigned long long)t.sSz, (unsigned long long)tocSz); goto done; }
        // (the spec gives the package record as 0x40 bytes, but its last field runs to 0x44: either is read)
        /* (the spec's offset table puts the 64-bit fields of the package and file records off their natural boundaries,
           and makes the package record 0x44 bytes against its stated 0x40; the files the format's own tools write have
           those fields on natural boundaries, in 0x40 / 0x50 byte records (a real file, .341). Those first, then the table) */
        { static const struct { uint32_t P; int al; } L[3] = { { 0x40, 1 }, { 0x40, 0 }, { 0x44, 0 } };
          int best = 0, bi = -1;
          for (int k = 0; k < 3; k++) { Toc tk = t; int r = TryLayout(&tk, L[k].P, L[k].al); if (r > best) { best = r; bi = k; } }
          if (bi >= 0) TryLayout(&t, L[bi].P, L[bi].al);
          if (bi < 0) { WHY(L"the TOC's tables don't add up (%u packages, %llu folders, %llu files, names at %llu)", npk, (unsigned long long)t.nd, (unsigned long long)t.nf, (unsigned long long)t.sOff); goto done; } }
        int root = AddNode(a, L"", -1, 1); if (root < 0) goto done;
        int dlcSeen[64]; uint64_t dlcTid[64]; int ndlc = 0;
        for (uint32_t i = 0; i < npk; i++) {
            const uint8_t *p = toc + t.pkOff + (uint64_t)i * t.P;
            uint64_t tid = Rd64(p); uint32_t rootDir = Rd32(p + 8), ver = Rd32(p + 0x14); int kind = p[0x18];
            int vp = -1; wchar_t nm[64];
            if (kind == 0) { vp = Child(a, root, L"base"); if (vp < 0) vp = AddNode(a, L"base", root, 1); }
            else if (kind == 1 || kind == 3) {
                int up = Child(a, root, L"updates"); if (up < 0) up = AddNode(a, L"updates", root, 1); if (up < 0) goto done;
                swprintf(nm, 64, L"%u", ver); vp = Child(a, up, nm); if (vp < 0) vp = AddNode(a, nm, up, 1);
            } else if (kind == 2) {
                int dl = Child(a, root, L"dlc"); if (dl < 0) dl = AddNode(a, L"dlc", root, 1); if (dl < 0) goto done;
                swprintf(nm, 64, L"%016llx", (unsigned long long)tid); int td = Child(a, dl, nm); if (td < 0) td = AddNode(a, nm, dl, 1); if (td < 0) goto done;
                int k = 0; for (; k < ndlc; k++) if (dlcTid[k] == tid) break;
                if (k == ndlc && ndlc < 64) { dlcTid[ndlc] = tid; dlcSeen[ndlc] = 0; ndlc++; }
                int idx = k < 64 ? dlcSeen[k]++ : 0;
                swprintf(nm, 64, L"%d", idx); vp = Child(a, td, nm); if (vp < 0) vp = AddNode(a, nm, td, 1);
            } else continue;                                                // (system packages: not shown)
            if (vp < 0 || !AddTree(a, &t, rootDir, vp, 0)) { if (!g_why[0]) WHY(L"package %u's files couldn't be read", i); goto done; }
        }
        // the lookup table
        int cap = 1; while (cap < a->nn * 2) cap <<= 1;
        a->hash = (int *)calloc(cap, sizeof(int)); if (!a->hash) goto done; a->hcap = cap;
        for (int i = 0; i < a->nn; i++) { uint32_t hh = HashKey(a->n[i].key) & (cap - 1); while (a->hash[hh]) hh = (hh + 1) & (cap - 1); a->hash[hh] = i + 1; }
        ok = 1;
    }
done:
    free(toc); CloseHandle(h);
    if (!ok) ArcFreeNodes(a);
    return ok;
}

// strip \\?\ (and \\?\UNC\ -> \\), turn / into \, drop trailing \ (but not of a drive root)
static void Norm(const wchar_t *in, wchar_t *out, size_t cap) {
    if (!wcsncmp(in, L"\\\\?\\UNC\\", 8)) { swprintf(out, cap, L"\\\\%ls", in + 8); }
    else if (!wcsncmp(in, L"\\\\?\\", 4)) swprintf(out, cap, L"%ls", in + 4);
    else swprintf(out, cap, L"%ls", in);
    for (wchar_t *q = out; *q; q++) if (*q == L'/') *q = L'\\';
    size_t l = wcslen(out); while (l > 3 && out[l - 1] == L'\\') out[--l] = 0;
}

// the archive a path goes through and the node it names: 1 found (node may be -1: missing inside), 0 not ours
static int Resolve(const wchar_t *path, NupArc **arcOut, int *node) {
    if (!path) return 0;
    // quick test: no ".nup" anywhere -> not ours
    { const wchar_t *q = path; int hit = 0; for (; *q; q++) if (q[0] == L'.' && (q[1] | 32) == L'n' && (q[2] | 32) == L'u' && (q[3] | 32) == L'p' && (q[4] == 0 || q[4] == L'\\' || q[4] == L'/')) { hit = 1; break; } if (!hit) return 0; }
    wchar_t p[1200]; Norm(path, p, 1200);
    size_t L = wcslen(p);
    for (size_t i = 0; i + 4 <= L; i++) {
        if (p[i] != L'.' || _wcsnicmp(p + i, L".nup", 4) || (p[i + 4] && p[i + 4] != L'\\')) continue;
        wchar_t ap[1024]; if (i + 4 >= 1024) return 0;
        wcsncpy(ap, p, i + 4); ap[i + 4] = 0;
        wchar_t lp[1024]; wcscpy(lp, ap); CharLowerW(lp);
        NupLock();
        NupArc *a = g_arcs; while (a && wcscmp(a->lpath, lp)) a = a->nextArc;
        if (!a) {
            DWORD at = GetFileAttributesW(ap);
            if (at == INVALID_FILE_ATTRIBUTES || (at & FILE_ATTRIBUTE_DIRECTORY)) { NupUnlock(); continue; }   // (a real folder named .nup)
            a = (NupArc *)calloc(1, sizeof *a);
            if (!a) { NupUnlock(); return 0; }
            wcscpy(a->path, ap); wcscpy(a->lpath, lp);
            a->ok = ArcLoad(a);
            a->nextArc = g_arcs; g_arcs = a;
        }
        NupUnlock();
        if (!a->ok) return 0;                                              // (not a NUP we read: left to Windows)
        wchar_t key[1200]; const wchar_t *rest = p + i + 4; if (*rest == L'\\') rest++;
        swprintf(key, 1200, L"%ls", rest); CharLowerW(key);
        *arcOut = a; *node = Lookup(a, key);
        return 1;
    }
    return 0;
}

int NupIsArchive(const wchar_t *path) { NupArc *a; int n; return Resolve(path, &a, &n) && n == 0; }
int NupInside(const wchar_t *path) { NupArc *a; int n; return Resolve(path, &a, &n); }

DWORD NupGetFileAttributesW(LPCWSTR path) {
    NupArc *a; int n;
    if (!Resolve(path, &a, &n)) return GetFileAttributesW(path);
    if (n < 0) { SetLastError(ERROR_FILE_NOT_FOUND); return INVALID_FILE_ATTRIBUTES; }
    return a->n[n].dir ? (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY) : (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_ARCHIVE);
}
BOOL NupGetFileAttributesExW(LPCWSTR path, GET_FILEEX_INFO_LEVELS lvl, LPVOID info) {
    NupArc *a; int n;
    if (!Resolve(path, &a, &n)) return GetFileAttributesExW(path, lvl, info);
    if (n < 0) { SetLastError(ERROR_FILE_NOT_FOUND); return FALSE; }
    WIN32_FILE_ATTRIBUTE_DATA *d = (WIN32_FILE_ATTRIBUTE_DATA *)info; ZeroMemory(d, sizeof *d);
    d->dwFileAttributes = NupGetFileAttributesW(path);
    d->ftCreationTime = d->ftLastAccessTime = d->ftLastWriteTime = a->ft;
    if (!a->n[n].dir) { d->nFileSizeLow = (DWORD)a->n[n].size; d->nFileSizeHigh = (DWORD)(a->n[n].size >> 32); }
    return TRUE;
}

/* --- directory listing --- */
typedef struct NupFind { uint32_t magic; NupArc *a; int *kids; int nk, pos; struct NupFind *nextFind; } NupFind;
static NupFind *g_finds;
static void FillFind(NupArc *a, int id, WIN32_FIND_DATAW *fd) {
    ZeroMemory(fd, sizeof *fd);
    NupNode *d = &a->n[id];
    fd->dwFileAttributes = d->dir ? (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY) : (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_ARCHIVE);
    fd->ftCreationTime = fd->ftLastAccessTime = fd->ftLastWriteTime = a->ft;
    if (!d->dir) { fd->nFileSizeLow = (DWORD)d->size; fd->nFileSizeHigh = (DWORD)(d->size >> 32); }
    swprintf(fd->cFileName, MAX_PATH, L"%ls", d->name);
}
static int IsOurFind(HANDLE h) {
    NupLock(); NupFind *f = g_finds; while (f && (HANDLE)f != h) f = f->nextFind; NupUnlock();
    return f != NULL;
}
HANDLE NupFindFirstFileW(LPCWSTR pattern, LPWIN32_FIND_DATAW fd) {
    if (!pattern) return FindFirstFileW(pattern, fd);
    wchar_t dir[1200]; swprintf(dir, 1200, L"%ls", pattern);
    for (wchar_t *q = dir; *q; q++) if (*q == L'/') *q = L'\\';
    wchar_t *sl = wcsrchr(dir, L'\\'); const wchar_t *spec = L"*";
    if (sl) { *sl = 0; spec = sl + 1; }
    NupArc *a; int n;
    if (!sl || !Resolve(dir, &a, &n)) return FindFirstFileW(pattern, fd);
    if (n < 0 || !a->n[n].dir) { SetLastError(ERROR_PATH_NOT_FOUND); return INVALID_HANDLE_VALUE; }
    NupFind *f = (NupFind *)calloc(1, sizeof *f); if (!f) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return INVALID_HANDLE_VALUE; }
    f->magic = 0x4E555046; f->a = a;
    int cnt = 0; for (int c = a->n[n].first; c >= 0; c = a->n[c].next) cnt++;
    f->kids = (int *)malloc((cnt + 1) * sizeof(int));
    if (!f->kids) { free(f); SetLastError(ERROR_NOT_ENOUGH_MEMORY); return INVALID_HANDLE_VALUE; }
    int all = !wcscmp(spec, L"*") || !wcscmp(spec, L"*.*");
    for (int c = a->n[n].first; c >= 0; c = a->n[c].next) if (all || PathMatchSpecW(a->n[c].name, spec)) f->kids[f->nk++] = c;
    if (!f->nk) { free(f->kids); free(f); SetLastError(ERROR_FILE_NOT_FOUND); return INVALID_HANDLE_VALUE; }
    FillFind(a, f->kids[0], fd); f->pos = 1;
    NupLock(); f->nextFind = g_finds; g_finds = f; NupUnlock();
    return (HANDLE)f;
}
HANDLE NupFindFirstFileExW(LPCWSTR pattern, FINDEX_INFO_LEVELS lvl, LPVOID fd, FINDEX_SEARCH_OPS op, LPVOID filter, DWORD flags) {
    wchar_t dir[1200]; swprintf(dir, 1200, L"%ls", pattern ? pattern : L"");
    wchar_t *sl = wcsrchr(dir, L'\\'); if (sl) *sl = 0;
    NupArc *a; int n;
    if (!sl || !Resolve(dir, &a, &n)) return FindFirstFileExW(pattern, lvl, fd, op, filter, flags);
    return NupFindFirstFileW(pattern, (LPWIN32_FIND_DATAW)fd);
}
BOOL NupFindNextFileW(HANDLE h, LPWIN32_FIND_DATAW fd) {
    if (!IsOurFind(h)) return FindNextFileW(h, fd);
    NupFind *f = (NupFind *)h;
    if (f->pos >= f->nk) { SetLastError(ERROR_NO_MORE_FILES); return FALSE; }
    FillFind(f->a, f->kids[f->pos++], fd);
    return TRUE;
}
BOOL NupFindClose(HANDLE h) {
    NupLock();
    NupFind **pp = &g_finds; while (*pp && (HANDLE)*pp != h) pp = &(*pp)->nextFind;
    NupFind *f = *pp; if (f) *pp = f->nextFind;
    NupUnlock();
    if (!f) return FindClose(h);
    free(f->kids); free(f);
    return TRUE;
}

/* --- reading a file: unpacked into a temporary file deleted when it is closed --- */
static int Unpack(NupArc *a, int id, HANDLE out) {
    NupNode *d = &a->n[id];
    if (!d->size) return 1;
    HANDLE in = CreateFileW(a->path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (in == INVALID_HANDLE_VALUE) return 0;
    int ok = 0; const DWORD CH = 1 << 20;
    uint8_t *ib = (uint8_t *)malloc(CH), *ob = (uint8_t *)malloc(CH);
    ZSTD_DStream *ds = d->codec == 1 ? ZSTD_createDStream() : NULL;
    if (!ib || !ob || (d->codec == 1 && !ds)) goto done;
    uint64_t pos = 0, total = 0;
    while (pos < d->esz) {
        DWORD want = (DWORD)(d->esz - pos < CH ? d->esz - pos : CH);
        if (!ReadAt(in, d->off + pos, ib, want)) goto done;
        pos += want;
        if (d->codec == 0) { DWORD w; if (!WriteFile(out, ib, want, &w, NULL) || w != want) goto done; total += want; continue; }
        ZSTD_inBuffer zi = { ib, want, 0 };
        while (zi.pos < zi.size) {
            ZSTD_outBuffer zo = { ob, CH, 0 };
            size_t r = ZSTD_decompressStream(ds, &zo, &zi);
            if (ZSTD_isError(r)) goto done;
            if (zo.pos) { DWORD w; if (!WriteFile(out, ob, (DWORD)zo.pos, &w, NULL) || w != zo.pos) goto done; total += zo.pos; }
            if (total > d->size) goto done;
        }
    }
    // flush what the decoder still holds
    if (d->codec == 1) for (int guard = 0; guard < 4096 && total < d->size; guard++) {
        ZSTD_inBuffer zi = { ib, 0, 0 }; ZSTD_outBuffer zo = { ob, CH, 0 };
        size_t r = ZSTD_decompressStream(ds, &zo, &zi); if (ZSTD_isError(r)) goto done;
        if (!zo.pos) break;
        DWORD w; if (!WriteFile(out, ob, (DWORD)zo.pos, &w, NULL) || w != zo.pos) goto done; total += zo.pos;
    }
    ok = total == d->size;
done:
    if (ds) ZSTD_freeDStream(ds);
    free(ib); free(ob); CloseHandle(in);
    return ok;
}
static HANDLE TempFor(void) {
    static volatile LONG seq;
    wchar_t dir[MAX_PATH + 32], tp[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, tp)) return INVALID_HANDLE_VALUE;
    swprintf(dir, MAX_PATH + 32, L"%lsns2dig_nup", tp); CreateDirectoryW(dir, NULL);
    wchar_t f[MAX_PATH + 96];
    swprintf(f, MAX_PATH + 96, L"%ls\\%lu_%lu_%ld.tmp", dir, GetCurrentProcessId(), GetTickCount(), InterlockedIncrement(&seq));
    return CreateFileW(f, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
}
HANDLE NupCreateFileW(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags, HANDLE tmpl) {
    NupArc *a; int n;
    if (!Resolve(path, &a, &n)) return CreateFileW(path, access, share, sa, disp, flags, tmpl);
    if ((access & (GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA | FILE_APPEND_DATA | DELETE)) || (disp != OPEN_EXISTING && disp != OPEN_ALWAYS)) {
        SetLastError(ERROR_WRITE_PROTECT); return INVALID_HANDLE_VALUE;   // (the archive is read-only)
    }
    if (n < 0) { SetLastError(ERROR_FILE_NOT_FOUND); return INVALID_HANDLE_VALUE; }
    if (a->n[n].dir) { SetLastError(ERROR_ACCESS_DENIED); return INVALID_HANDLE_VALUE; }
    HANDLE t = TempFor(); if (t == INVALID_HANDLE_VALUE) return t;
    if (!Unpack(a, n, t)) { CloseHandle(t); SetLastError(ERROR_FILE_CORRUPT); return INVALID_HANDLE_VALUE; }
    SetFilePointer(t, 0, NULL, FILE_BEGIN);
    return t;
}
/* (.385) read len bytes at off of a file - inside a .nup (stored files: read in place, nothing unpacked; zstd-compressed
   ones: not supported here) or a normal file. 1 = read; *size (if given) = the file's size. */
int NupReadAt(const wchar_t *path, unsigned long long off, void *buf, unsigned long len, unsigned long long *size) {
    NupArc *a; int n;
    if (!Resolve(path, &a, &n)) {
        HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) return 0;
        LARGE_INTEGER sz; GetFileSizeEx(h, &sz); if (size) *size = (unsigned long long)sz.QuadPart;
        int ok = !len || (off + len <= (unsigned long long)sz.QuadPart && ReadAt(h, off, buf, len));
        CloseHandle(h); return ok;
    }
    if (n < 0 || a->n[n].dir) { SetLastError(ERROR_FILE_NOT_FOUND); return 0; }
    NupNode *d = &a->n[n];
    if (size) *size = d->size;
    if (!len) return 1;
    if (d->codec != 0) { SetLastError(ERROR_NOT_SUPPORTED); return 0; }
    if (off + len > d->size) { SetLastError(ERROR_HANDLE_EOF); return 0; }
    HANDLE h = CreateFileW(a->path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int ok = ReadAt(h, d->off + off, buf, len);
    CloseHandle(h); return ok;
}
FILE *NupWfopen(const wchar_t *path, const wchar_t *mode) {
    NupArc *a; int n;
    if (!Resolve(path, &a, &n)) return _wfopen(path, mode);
    if (wcschr(mode, L'w') || wcschr(mode, L'a') || wcschr(mode, L'+')) { errno = EACCES; return NULL; }
    HANDLE h = NupCreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) { errno = ENOENT; return NULL; }
    int fd = _open_osfhandle((intptr_t)h, _O_RDONLY | (wcschr(mode, L't') || !wcschr(mode, L'b') ? _O_TEXT : _O_BINARY));
    if (fd < 0) { CloseHandle(h); return NULL; }
    FILE *f = _wfdopen(fd, mode); if (!f) _close(fd);
    return f;
}
BOOL NupCopyFileW(LPCWSTR src, LPCWSTR dst, BOOL failIfExists) {
    NupArc *a; int n;
    if (!Resolve(src, &a, &n)) return CopyFileW(src, dst, failIfExists);
    if (n < 0 || a->n[n].dir) { SetLastError(ERROR_FILE_NOT_FOUND); return FALSE; }
    HANDLE o = CreateFileW(dst, GENERIC_WRITE, 0, NULL, failIfExists ? CREATE_NEW : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (o == INVALID_HANDLE_VALUE) return FALSE;
    int ok = Unpack(a, n, o); CloseHandle(o);
    if (!ok) { DeleteFileW(dst); SetLastError(ERROR_FILE_CORRUPT); }
    return ok;
}
