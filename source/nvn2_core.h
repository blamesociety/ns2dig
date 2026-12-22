/* nvn2_core.h - (.388) Star Fox's built textures, <source>.<n>.nvn_gen2.raw: headerless Switch 2 GPU data. Its size and
   format come from the texture's asset record <source>.import (VIPR), which lists each version as u16 format code,
   u16 width, u16 height, u16 depth (1), u16 mip levels, u16 layers (1). OUR reading, from samples:
   - format codes 0x91 / 0x92 are BC7 (0x92 colour, 0x91 a normal map); others aren't known yet
   - the data is the Switch's block-linear layout (64-byte x 8-row 'GOBs'), but inside a GOB the 16-byte pieces are in
     a different order from the Switch 1: piece index bits (lowest first) = row bit 0, row bit 1, column bit 0, row bit 2,
     column bit 1 (Switch 1: row 0, column 0, row 1, row 2, column 1). Checked on the Nintendo logo and a normal map.
   - a level's block height is the largest power of two up to 16 GOBs that divides its height in GOB rows; levels follow
     each other. A file may hold all levels (.0) or only the small ones (.1: 128x128 down) - found by matching sizes.
   Needs T2D_Decode (t2d_c.cpp). */
#ifndef NVN2_CORE_H
#define NVN2_CORE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

int T2D_Decode(int kind, const uint8_t *data, int w, int h, int bw, int bh, uint32_t *out);

typedef struct { int fmt, w, h, mips; } Nvn2Ver;
typedef struct { const char *name; int bpb, kind; } Nvn2Fmt;
static int Nvn2Format(int code, Nvn2Fmt *f) {
    if (code == 0x83) { f->name = "BC1"; f->bpb = 8; f->kind = 1; return 1; }   // (.388) boss_bacoon _rmao, OUR reading
    if (code == 0x84) { f->name = "BC1 (colour)"; f->bpb = 8; f->kind = 1; return 1; }   // (.389) boss_bacoon _d (colour map), OUR reading
    if (code == 0x91 || code == 0x92) { f->name = code == 0x92 ? "BC7 (colour)" : "BC7"; f->bpb = 16; f->kind = 7; return 1; }
    f->name = NULL; f->bpb = 0; f->kind = 0; return 0;
}
// the versions listed in a texture's .import record
static int Nvn2Versions(const unsigned char *r, size_t n, Nvn2Ver *v, int maxv) {
    int k = 0;
    for (size_t o = 0; o + 12 <= n && k < maxv; o++) {
        int f = r[o] | r[o + 1] << 8, w = r[o + 2] | r[o + 3] << 8, h = r[o + 4] | r[o + 5] << 8;
        int d = r[o + 6] | r[o + 7] << 8, m = r[o + 8] | r[o + 9] << 8, l = r[o + 10] | r[o + 11] << 8;
        if (d != 1 || l != 1 || m < 1 || m > 16 || w < 1 || h < 1 || w > 16384 || h > 16384 || f < 0x40 || f > 0xFF) continue;
        int dup = 0; for (int i = 0; i < k; i++) if (v[i].fmt == f && v[i].w == w && v[i].h == h && v[i].mips == m) dup = 1;
        if (!dup) { v[k].fmt = f; v[k].w = w; v[k].h = h; v[k].mips = m; k++; }
        o += 11;
    }
    return k;
}
static int Nvn2Bh(int gobRows) { int b = 16; while (b > 1 && gobRows % b) b >>= 1; return b; }
static size_t Nvn2LevelSize(int w, int h, int bpb, int *bhOut) {
    int wb = (w + 3) / 4, hb = (h + 3) / 4, gw = (wb * bpb + 63) / 64, gr = (hb + 7) / 8, bh = Nvn2Bh(gr);
    if (bhOut) *bhOut = bh;
    return (size_t)gw * ((gr + bh - 1) / bh * bh) * 512;
}
// which version and first level this file holds (by its size). 1 = found.
static int Nvn2Match(const Nvn2Ver *v, int nv, size_t fileN, int *vi, int *first, int *levels) {
    for (int i = 0; i < nv; i++) {
        Nvn2Fmt f; if (!Nvn2Format(v[i].fmt, &f)) continue;
        for (int s = 0; s < v[i].mips; s++) {
            size_t tot = 0;
            for (int l = s; l < v[i].mips; l++) {
                int w = v[i].w >> l, h = v[i].h >> l; if (w < 1) w = 1; if (h < 1) h = 1;
                tot += Nvn2LevelSize(w, h, f.bpb, NULL);
            }
            if (tot == fileN) { *vi = i; *first = s; *levels = v[i].mips - s; return 1; }
        }
    }
    return 0;
}
// the file's top level as RGBA (malloc'd); desc: what it is. NULL with err set.
static unsigned char *Nvn2Decode(const unsigned char *raw, size_t rawN, const unsigned char *rec, size_t recN,
                                 int *ow, int *oh, char *desc, size_t descN, char *err, size_t errN) {
    Nvn2Ver v[32]; int nv = Nvn2Versions(rec, recN, v, 32);
    if (!nv) { snprintf(err, errN, "The texture's .import record lists no versions this viewer understands."); return NULL; }
    int vi, s, lv;
    if (!Nvn2Match(v, nv, rawN, &vi, &s, &lv)) {
        int o = snprintf(err, errN, "No version in the .import record fits this file's size (%zu bytes). Versions:", rawN);
        for (int i = 0; i < nv && o < (int)errN - 40; i++) o += snprintf(err + o, errN - o, " format 0x%02X %dx%d %d levels%s;", v[i].fmt, v[i].w, v[i].h, v[i].mips, Nvn2Format(v[i].fmt, &(Nvn2Fmt){0}) ? "" : " (format not known yet)");
        return NULL;
    }
    Nvn2Fmt f; Nvn2Format(v[vi].fmt, &f);
    int w = v[vi].w >> s, h = v[vi].h >> s; if (w < 1) w = 1; if (h < 1) h = 1;
    int bh; size_t ln = Nvn2LevelSize(w, h, f.bpb, &bh);
    if (ln > rawN) { snprintf(err, errN, "The data is shorter than its top level."); return NULL; }
    int wb = (w + 3) / 4, hb = (h + 3) / 4, gw = (wb * f.bpb + 63) / 64, rowB = wb * f.bpb, cols = (rowB + 15) / 16;
    unsigned char *lin = (unsigned char *)malloc((size_t)wb * hb * f.bpb);
    uint32_t *px = (uint32_t *)malloc((size_t)((w + 3) & ~3) * ((h + 3) & ~3) * 4 + 64);
    unsigned char *out = (unsigned char *)malloc((size_t)w * h * 4);
    if (!lin || !px || !out) { free(lin); free(px); free(out); snprintf(err, errN, "Out of memory."); return NULL; }
    int bhr = 8 * bh;
    for (int y = 0; y < hb; y++)
        for (int xc = 0; xc < cols; xc++) {
            int gx = xc >> 2, cx = xc & 3, ry = y & 7;
            int sec = (ry & 1) | ((ry >> 1 & 1) << 1) | ((cx & 1) << 2) | ((ry >> 2 & 1) << 3) | ((cx >> 1 & 1) << 4);
            size_t a = ((size_t)(y / bhr) * gw + gx) * (size_t)bh * 512 + (size_t)((y % bhr) / 8) * 512 + (size_t)sec * 16;
            int k = rowB - xc * 16; if (k > 16) k = 16;                 // 8-byte blocks: the last piece of a row may be half
            unsigned char *d = lin + (size_t)y * rowB + (size_t)xc * 16;
            if (a + k <= rawN) memcpy(d, raw + a, k); else memset(d, 0, k);
        }
    if (!T2D_Decode(f.kind, lin, w, h, 4, 4, px)) { free(lin); free(px); free(out); snprintf(err, errN, "The %s data couldn't be decoded.", f.name); return NULL; }
    for (size_t i = 0; i < (size_t)w * h; i++) {          // decoder gives BGRA
        uint32_t c = px[i]; out[i * 4] = (unsigned char)(c >> 16); out[i * 4 + 1] = (unsigned char)(c >> 8); out[i * 4 + 2] = (unsigned char)c; out[i * 4 + 3] = (unsigned char)(c >> 24);
    }
    free(lin); free(px);
    snprintf(desc, descN, "%s, %dx%d%s (format 0x%02X, %d level%s in this file, block height %d) - Switch 2 GPU data", f.name, w, h,
             s ? " - the small levels only" : "", v[vi].fmt, lv, lv == 1 ? "" : "s", bh);
    *ow = w; *oh = h;
    return out;
}
#endif
