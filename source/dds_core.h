/* dds_core.h - (.403) DDS textures (Microsoft's DirectDraw Surface), and Pokémon Legends Z-A's TRTX ("TRTX0010":
   a Trinity texture header, then a whole DDS file at the offset in the header's third u32). The top level is
   decoded to RGBA; DDS data is linear (not swizzled). Block formats through T2D_Decode (texture2ddecoder, MIT);
   uncompressed 8-bit RGBA / BGRA copied. Needs tex_core.h's T2D_Decode declaration. */
#ifndef DDS_CORE_H
#define DDS_CORE_H
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
static uint32_t DdsU32(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
/* DXGI format -> (name, bytes per 4x4 block or per pixel, T2D kind; 0 kind = plain 32-bit) */
static int DdsDxgi(uint32_t f, const char **name, int *bpb, int *kind, int *bgra) {
    *bgra = 0;
    switch (f) {
    case 70: case 71: case 72: *name = f == 72 ? "BC1 (sRGB)" : "BC1"; *bpb = 8; *kind = 1; return 1;
    case 73: case 74: case 75: *name = "BC2"; *bpb = 16; *kind = 0; return 0;   // BC2 not in the decoder
    case 76: case 77: case 78: *name = f == 78 ? "BC3 (sRGB)" : "BC3"; *bpb = 16; *kind = 3; return 1;
    case 79: case 80: case 81: *name = "BC4"; *bpb = 8; *kind = 4; return 1;
    case 82: case 83: case 84: *name = "BC5"; *bpb = 16; *kind = 5; return 1;
    case 94: case 95: case 96: *name = "BC6H"; *bpb = 16; *kind = 6; return 1;
    case 97: case 98: case 99: *name = f == 99 ? "BC7 (sRGB)" : "BC7"; *bpb = 16; *kind = 7; return 1;
    case 27: case 28: case 29: *name = f == 29 ? "RGBA8 (sRGB)" : "RGBA8"; *bpb = 4; *kind = 0; return 1;
    case 87: case 90: case 91: *name = "BGRA8"; *bpb = 4; *kind = 0; *bgra = 1; return 1;
    }
    *name = NULL; return 0;
}
static unsigned char *DdsToRGBA(const unsigned char *b, size_t n, int *ow, int *oh, char *desc, size_t descN, char *err, size_t errN) {
    const char *pre = "";
    if (n > 0x10 && !memcmp(b, "TRTX", 4)) {               // Trinity texture: the DDS starts at the offset in the header
        uint32_t o = DdsU32(b + 8);
        if (o >= n || n - o < 128 || memcmp(b + o, "DDS ", 4)) { snprintf(err, errN, "This TRTX texture has no DDS inside where its header says."); return NULL; }
        b += o; n -= o; pre = "TRTX (Trinity texture) holding a DDS: ";
    }
    if (n < 128 || memcmp(b, "DDS ", 4)) { snprintf(err, errN, "Not a DDS texture."); return NULL; }
    int h = (int)DdsU32(b + 12), w = (int)DdsU32(b + 16), mips = (int)DdsU32(b + 28);
    uint32_t pff = DdsU32(b + 80); const unsigned char *cc = b + 84;
    size_t data = 128; uint32_t dxgi = 0;
    if ((pff & 4) && !memcmp(cc, "DX10", 4)) { if (n < 148) { snprintf(err, errN, "The DDS header is cut short."); return NULL; } dxgi = DdsU32(b + 128); data = 148; }
    else if (pff & 4) {
        if (!memcmp(cc, "DXT1", 4)) dxgi = 71; else if (!memcmp(cc, "DXT5", 4)) dxgi = 77; else if (!memcmp(cc, "ATI1", 4) || !memcmp(cc, "BC4U", 4)) dxgi = 80;
        else if (!memcmp(cc, "ATI2", 4) || !memcmp(cc, "BC5U", 4)) dxgi = 83;
        else { snprintf(err, errN, "DDS compression %.4s isn't known yet.", (const char *)cc); return NULL; }
    } else if ((pff & 0x40) && DdsU32(b + 88) == 32) dxgi = DdsU32(b + 92) == 0xFF ? 28 : 87;
    else { snprintf(err, errN, "This DDS pixel format (flags 0x%X) isn't known yet.", pff); return NULL; }
    const char *name; int bpb, kind, bgra;
    if (!DdsDxgi(dxgi, &name, &bpb, &kind, &bgra)) { snprintf(err, errN, "DDS format %u (%s) can't be shown yet.", dxgi, name ? name : "DXGI"); return NULL; }
    if (w < 1 || h < 1 || w > 16384 || h > 16384) { snprintf(err, errN, "The DDS size %dx%d isn't sensible.", w, h); return NULL; }
    size_t need = kind ? (size_t)((w + 3) / 4) * ((h + 3) / 4) * bpb : (size_t)w * h * 4;
    if (data + need > n) { snprintf(err, errN, "The DDS data is shorter than its top level."); return NULL; }
    unsigned char *out = (unsigned char *)malloc((size_t)w * h * 4);
    if (!out) { snprintf(err, errN, "Out of memory."); return NULL; }
    if (kind) {
        uint32_t *px = (uint32_t *)malloc((size_t)((w + 3) & ~3) * ((h + 3) & ~3) * 4 + 64);
        if (!px || !T2D_Decode(kind, b + data, w, h, 4, 4, px)) { free(px); free(out); snprintf(err, errN, "The %s data couldn't be decoded.", name); return NULL; }
        for (size_t i = 0; i < (size_t)w * h; i++) { uint32_t c = px[i]; out[i * 4] = (unsigned char)(c >> 16); out[i * 4 + 1] = (unsigned char)(c >> 8); out[i * 4 + 2] = (unsigned char)c; out[i * 4 + 3] = (unsigned char)(c >> 24); }
        free(px);
    } else {
        memcpy(out, b + data, (size_t)w * h * 4);
        if (bgra) for (size_t i = 0; i < (size_t)w * h; i++) { unsigned char t = out[i * 4]; out[i * 4] = out[i * 4 + 2]; out[i * 4 + 2] = t; }
    }
    snprintf(desc, descN, "%s%s, %dx%d, %d level%s (DXGI format %u)", pre, name, w, h, mips ? mips : 1, mips == 1 ? "" : "s", dxgi);
    *ow = w; *oh = h;
    return out;
}
#endif
