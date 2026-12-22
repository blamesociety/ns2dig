// snd_core.h - Nintendo BWAV / BARS parsing and decoding (portable C, no Windows headers).
//
// BWAV:  "BWAV", BOM FEFF, u16 version, u32 crc, u16 prefetch, u16 channel count at 0x0E,
//        then per channel 0x4C bytes from 0x10:
//          u16 codec (0 PCM16, 1 DSP-ADPCM), u16 pan, u32 rate, u32 samples, u32 samples (prefetch),
//          16 x s16 DSP coefficients, u32 data offset, u32 data offset (prefetch),
//          u32 loop flag, u32 loop end (FFFFFFFF = no loop), u32 loop start, u16 ps, s16 hist1, s16 hist2
//        Offsets are from the start of the BWAV. u16 0x0C = 1 with a smaller prefetch sample count means only
//        the start is stored (Mario Kart World BARS); the full sound is a separate stream BWAV.
//        (.369) codec 2 = Opus (MKW's longer music, Stream\BGM_...): each channel's data is a Nintendo Opus stream -
//          u32 0x80000001, u32 header size, u8 version, u8 channels, u16 frame size, u32 rate, u32 data offset (from
//          the 0x80000001), u32 -, u32 context offset, u16 pre-skip; at the data offset u32 0x80000004, u32 size, then
//          packets: u32 BE size, u32 BE final range, the Opus packet. Decoded with libopus (opus\, BSD licence).
// (.385) Wwise (Star Fox): RIFF/WAVE .wem - fmt tag 0x8311 = PTADPCM ("Platinum" ADPCM: per channel 36-byte frames of
//        s16 hist2, s16 hist1, u8 index, nibbles; decoding and table from vgmstream, ISC licence - see below), 0x0001 /
//        0xFFFE = 16-bit PCM - and sound banks (BKHD) whose DIDX/DATA sections hold such sounds. OUR reading.
// (.392) 0xFFFF = Wwise Vorbis: rebuilt into a standard Ogg Vorbis stream by wwvorbis_core.h (vgmstream's port of hcs's
//        ww2ogg - ISC / BSD-style licences, notices there) and decoded with stb_vorbis (Sean Barrett, public domain / MIT).
// BARS:  "BARS", u32 size, BOM, u16 version, u32 count, count x u32 name hashes,
//        then count x (u32 AMTA offset, u32 BWAV offset). AMTA + 0x24: u32 offset (from that field) of the name.
#ifndef SND_CORE_H
#define SND_CORE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "opus/include/opus.h"
#include "opus/include/opus_multistream.h"
#include "wwvorbis_core.h"   // (.392) Wwise Vorbis -> standard Vorbis (from vgmstream / ww2ogg, see that file)
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"      // (.392) stb_vorbis by Sean Barrett, public domain / MIT
#define SND_MAX_CH 8
typedef struct {
    char name[128];
    size_t base;                  // offset of the BWAV in the file
    int nch, codec, rate;
    uint32_t samples, loopStart, loopEnd;   // loopEnd = 0 when the sound doesn't loop
    uint32_t stored;              // samples actually stored here (less than samples for a prefetch-only BWAV)
    int prefetch;                 // 1 = only the start is stored; the rest is in a stream file (Stream\<name>.bwav)
    int ok;
    uint32_t chOff[SND_MAX_CH];   // each channel's data, from the BWAV's start
    uint32_t align, dataLen;      // (.385) Wwise RIFF: block size (all channels) and data size; base = the data's offset
    uint32_t opTab, opCount; int opSkip, opStreams, opCoupled; unsigned char opMap[SND_MAX_CH];   // (.386) Wwise Opus
    size_t vbRiff, vbLen;         // (.392) Wwise Vorbis: the whole RIFF (it's rebuilt into Ogg Vorbis to decode)
    size_t riff, riffLen;         // (.393) any Wwise RIFF: where the whole file is
    uint32_t wwLink; int hasLink; // (.393) first 4 bytes of its 'hash' block - finds the full streamed file
} SndEntry;
enum { SND_WW_PTADPCM = 10, SND_WW_PCM = 11, SND_WW_OPUS = 12, SND_WW_VORBIS = 13 };

typedef struct {
    unsigned char *data; size_t size;
    SndEntry *e; int n;
    char err[200];
    int isBars;
    int isBank;                   // (.393) a Wwise bank: its sounds may be only the start of a streamed .wem
} SndFile;

static uint32_t SndU32(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint16_t SndU16(const unsigned char *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static int SndParseBwav(const unsigned char *d, size_t size, size_t base, SndEntry *e) {
    if (base + 0x10 > size || memcmp(d + base, "BWAV", 4)) return 0;
    int nch = SndU16(d + base + 0x0E);
    if (nch < 1 || nch > SND_MAX_CH || base + 0x10 + (size_t)nch * 0x4C > size) return 0;
    const unsigned char *c = d + base + 0x10;
    e->base = base; e->nch = nch;
    e->codec = SndU16(c); e->rate = (int)SndU32(c + 4); e->samples = SndU32(c + 8);
    uint32_t le = SndU32(c + 0x3C), ls = SndU32(c + 0x40);
    e->loopEnd = (le == 0xFFFFFFFFu || le > e->samples || ls >= le) ? 0 : le;
    e->loopStart = e->loopEnd ? ls : 0;
    if (e->codec != 0 && e->codec != 1 && e->codec != 2) return 0;
    if (e->rate < 1000 || e->rate > 192000 || !e->samples) return 0;
    // prefetch-only (MKW BARS): u16 at 0x0C = 1 and the channel's prefetch sample count is smaller
    uint32_t ps = SndU32(c + 0x0C);
    e->prefetch = (SndU16(d + base + 0x0C) == 1 && ps > 0 && ps < e->samples);
    /* (.370) DKB's Voice\...\Addon\Demo*.bars: NO samples stored (prefetch count 0, and the flag at 0x0C is 0 too) -
       the BWAV is only a reference to its Stream file. Taken as that only when the full sound's data really isn't in
       the file, so a full BWAV with 0 there still reads as before */
    if (!e->prefetch && ps == 0 && e->codec != 2) {
        size_t r0 = e->samples % 14, full = e->codec == 1 ? (size_t)(e->samples / 14) * 8 + (r0 ? 1 + (r0 + 1) / 2 : 0) : (size_t)e->samples * 2;
        if (base + SndU32(c + 0x30) + full > size) e->prefetch = 1;
    }
    e->stored = e->prefetch ? ps : e->samples;
    // DSP: 8-byte frames of 14 samples; the last frame is stored only as far as it is used
    size_t rem = e->stored % 14;
    size_t need = e->codec == 1 ? (size_t)(e->stored / 14) * 8 + (rem ? 1 + (rem + 1) / 2 : 0) : (size_t)e->stored * 2;
    uint32_t off0 = SndU32(d + base + 0x10 + 0x30);
    for (int ch = 0; ch < nch; ch++) {           // every channel's data must fit
        const unsigned char *cc = d + base + 0x10 + ch * 0x4C;
        uint32_t off = SndU32(cc + 0x30);
        /* (.368) a prefetch-only BWAV (DKB's Atmos... ambient loops): the channels' offsets after the first are where they
           sit in the full stream file; here each channel's start follows the one before (the first's offset + ch x its
           size) - with the stream's offsets none of the sounds could be read (user, AtmosAmbArena.bars) */
        if (!e->stored) { e->chOff[ch] = 0; continue; }   // (.370) nothing stored here - all of it is in the Stream file
        if (e->codec == 2) { if (base + off + 0x28 > size || SndU32(d + base + off) != 0x80000001u) return 0; e->chOff[ch] = off; continue; }   // (.369: Opus)
        if (e->prefetch && ch > 0 && base + off + need > size) off = off0 + (uint32_t)(ch * ((need + 0x1F) & ~(size_t)0x1F));
        if (base + off + need > size) return 0;
        e->chOff[ch] = off;
    }
    e->ok = 1;
    return 1;
}

/* (.385) a Wwise RIFF/WAVE (.wem) at base (len bytes): PTADPCM or 16-bit PCM. 0 = not one this plays (why in why). */
static int SndParseRiff(const unsigned char *d, size_t size, size_t base, size_t len, SndEntry *e, char *why, size_t whyN) {
    (void)0;
    if (base + 12 > size || len < 12 || memcmp(d + base, "RIFF", 4) || memcmp(d + base + 8, "WAVE", 4)) { snprintf(why, whyN, "not a RIFF/WAVE"); return 0; }
    size_t end = base + len; if (end > size) end = size;
    size_t o = base + 12, fmt = 0, dat = 0, seek = 0; uint32_t datN = 0, fmtN = 0, seekN = 0;
    while (o + 8 <= end) { uint32_t n = SndU32(d + o + 4);
        if (!memcmp(d + o, "fmt ", 4)) { fmt = o + 8; fmtN = n; }
        if (!memcmp(d + o, "seek", 4)) { seek = o + 8; seekN = n; }
        if (!memcmp(d + o, "data", 4)) { dat = o + 8; datN = n; }
        o += 8 + (size_t)n + (n & 1); }
    if (!fmt || !dat) { snprintf(why, whyN, "no fmt / data chunk"); return 0; }
    e->riff = base; e->riffLen = end - base; e->hasLink = 0;
    for (size_t q = base + 12; q + 12 <= end; ) { uint32_t n = SndU32(d + q + 4);
        if (!memcmp(d + q, "hash", 4) && n >= 4) { e->wwLink = SndU32(d + q + 8); e->hasLink = 1; break; }
        if (!memcmp(d + q, "data", 4)) break;
        q += 8 + (size_t)n + (n & 1); }
    if (dat + datN > end) datN = (uint32_t)(end - dat);
    int tag = SndU16(d + fmt), nch = SndU16(d + fmt + 2), rate = (int)SndU32(d + fmt + 4), align = SndU16(d + fmt + 12), bits = SndU16(d + fmt + 14);
    if (nch < 1 || nch > SND_MAX_CH || rate < 1000 || rate > 192000) { snprintf(why, whyN, "odd channel count or rate"); return 0; }
    e->base = dat; e->nch = nch; e->rate = rate; e->align = (uint32_t)align; e->dataLen = datN; e->loopEnd = e->loopStart = 0;
    if (tag == 0x8311) {
        int fr = align / nch;
        if (fr < 6 || fr > 0x104 || align % nch) { snprintf(why, whyN, "odd PTADPCM block size"); return 0; }
        e->codec = SND_WW_PTADPCM; e->samples = (uint32_t)(datN / align) * (uint32_t)(2 + (fr - 5) * 2);
    } else if (tag == 0x3041) {
        /* (.386) Wwise "Opus WEM" (Wwise 2019.2.3+): raw Opus packets at 48 kHz, their sizes a table of u16 in the 'seek'
           chunk; fmt + 0x18 samples, + 0x1C packet count, + 0x20 pre-skip, + 0x22 version (1), + 0x23 channel mapping
           (0 = plain mono/stereo, 1 = Wwise's multichannel order). Layout per vgmstream (meta/wwise.c, ISC licence). */
        if (fmtN < 0x24 || !seek || dat + datN > end) { snprintf(why, whyN, "Wwise Opus without its packet table"); return 0; }
        uint32_t cnt = SndU32(d + fmt + 0x1C); int ver = d[fmt + 0x22], map = d[fmt + 0x23];
        if (ver != 1 || cnt == 0 || (size_t)cnt * 2 > seekN) { snprintf(why, whyN, "a Wwise Opus layout the player doesn't know"); return 0; }
        e->codec = SND_WW_OPUS; e->rate = 48000; e->samples = SndU32(d + fmt + 0x18);
        e->opTab = (uint32_t)seek; e->opCount = cnt; e->opSkip = SndU16(d + fmt + 0x20);
        uint32_t lay = SndU32(d + fmt + 0x14); int ctype = 0;
        if ((lay & 0xFF) == (uint32_t)nch) { ctype = (lay >> 8) & 0x0F; lay >>= 12; }
        for (int i = 0; i < nch; i++) e->opMap[i] = (unsigned char)i;
        if (map == 1 && ctype == 1) {
            static const signed char mm[8][8] = { {0}, {0,1}, {0,2,1}, {0,1,2,3}, {0,4,1,2,3}, {0,4,1,2,3,5}, {0,6,1,2,3,4,5}, {0,6,1,2,3,4,5,7} };
            const uint32_t FL = 1, FR = 2, FC = 4, LFE = 8, BL = 16, BR = 32, SL = 512, SR = 1024;
            int cp = lay == (FL|FR|FC|LFE|BL|BR|SL|SR) ? 3 : (lay == (FL|FR|FC|LFE|SL|SR) || lay == (FL|FR|FC|SL|SR) || lay == (FL|FR|SL|SR)) ? 2 : (lay == (FL|FR|FC) || lay == (FL|FR)) ? 1 : 0;
            e->opCoupled = cp; e->opStreams = nch - cp;
            for (int i = 0; i < nch; i++) e->opMap[i] = (unsigned char)mm[nch - 1][i];
        } else if (map == 0 && nch <= 2) { e->opStreams = 1; e->opCoupled = nch == 2; }
        else if (map == 255) { e->opCoupled = 0; e->opStreams = nch; }
        else { e->opCoupled = 0; e->opStreams = nch; }
    } else if (tag == 0xFFFF && fmtN >= 0x42 && SndU16(d + fmt + 0x10) == 0x30) {
        /* (.392) Wwise Vorbis (Wwise 2012 and later layout): rebuilt into a standard Ogg Vorbis stream when played
           (wwvorbis_core.h); fmt + 0x18 = the sample count */
        e->codec = SND_WW_VORBIS; e->samples = SndU32(d + fmt + 0x18); e->vbRiff = base; e->vbLen = end - base;
    } else if ((tag == 1 || tag == 0xFFFE) && bits == 16) {
        e->codec = SND_WW_PCM; e->samples = datN / (2 * nch);
    } else {
        const char *nm = tag == 0xFFFF ? "Wwise Vorbis (an older layout)" : tag == 0x3040 ? "Wwise Ogg Opus" : tag == 0x3039 ? "Wwise Opus (old Switch layout)" : tag == 0x0002 ? "Wwise IMA ADPCM" : NULL;
        if (nm) snprintf(why, whyN, "%s - a codec the player can't decode yet", nm); else snprintf(why, whyN, "codec 0x%04X - not one the player decodes", tag);
        return 0;
    }
    if (!e->samples) { snprintf(why, whyN, "no samples"); return 0; }
    e->stored = e->samples; e->ok = 1;
    return 1;
}
// takes ownership of data (malloc'd)
static int SndOpenData(SndFile *f, unsigned char *data, size_t size) {
    memset(f, 0, sizeof(*f));
    f->data = data; f->size = size;
    if (size >= 4 && !memcmp(data, "BWAV", 4)) {
        f->e = (SndEntry *)calloc(1, sizeof(SndEntry)); f->n = 1;
        if (!SndParseBwav(data, size, 0, &f->e[0])) { snprintf(f->err, sizeof f->err, "This BWAV file uses a layout or encoding the player doesn't know."); return 0; }
        snprintf(f->e[0].name, sizeof f->e[0].name, "(the whole file)");
        return 1;
    }
    if (size >= 0x10 && !memcmp(data, "BARS", 4)) {
        f->isBars = 1;
        uint32_t n = SndU32(data + 0x0C);
        if (n == 0 || n > 100000 || 0x10 + (size_t)n * 12 > size) { snprintf(f->err, sizeof f->err, "This BARS file has an odd header."); return 0; }
        f->e = (SndEntry *)calloc(n, sizeof(SndEntry)); f->n = (int)n;
        if (!f->e) { snprintf(f->err, sizeof f->err, "Out of memory."); return 0; }
        size_t tab = 0x10 + (size_t)n * 4;
        int good = 0;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t amta = SndU32(data + tab + i * 8), bw = SndU32(data + tab + i * 8 + 4);
            SndEntry *e = &f->e[i];
            snprintf(e->name, sizeof e->name, "sound %u", i);
            if (amta + 0x28 <= size && !memcmp(data + amta, "AMTA", 4)) {
                size_t no = amta + 0x24 + SndU32(data + amta + 0x24);
                if (no < size) {
                    size_t k = 0;
                    while (no + k < size && data[no + k] && k < sizeof e->name - 1) { char ch = (char)data[no + k]; e->name[k] = (ch >= 32 && ch < 127) ? ch : '?'; k++; }
                    if (k) e->name[k] = 0;
                }
            }
            if (SndParseBwav(data, size, bw, e)) good++;
        }
        if (!good) { snprintf(f->err, sizeof f->err, "None of the %u sounds in this BARS file could be read.", n); return 0; }
        return 1;
    }
    if (size >= 12 && !memcmp(data, "RIFF", 4) && !memcmp(data + 8, "WAVE", 4)) {      // (.385) Wwise .wem
        f->e = (SndEntry *)calloc(1, sizeof(SndEntry)); f->n = 1;
        char why[150];
        if (!f->e || !SndParseRiff(data, size, 0, size, &f->e[0], why, sizeof why)) { snprintf(f->err, sizeof f->err, "This Wwise sound can't be played: %s.", f->e ? why : "out of memory"); return 0; }
        snprintf(f->e[0].name, sizeof f->e[0].name, "(the whole file)");
        return 1;
    }
    if (size >= 8 && !memcmp(data, "BKHD", 4)) {                                      // (.385) Wwise sound bank
        size_t o = 0, didx = 0, dat = 0; uint32_t didxN = 0;
        while (o + 8 <= size) { uint32_t n = SndU32(data + o + 4); if (o + 8 + (size_t)n > size) break;
            if (!memcmp(data + o, "DIDX", 4)) { didx = o + 8; didxN = n; }
            if (!memcmp(data + o, "DATA", 4)) dat = o + 8;
            o += 8 + (size_t)n; }
        if (!didx || !dat || didxN < 12) { snprintf(f->err, sizeof f->err, "This Wwise sound bank holds no sounds of its own (only sound objects - the sounds are separate .wem files)."); return 0; }
        int n = (int)(didxN / 12); f->isBars = 1; f->isBank = 1;
        f->e = (SndEntry *)calloc(n, sizeof(SndEntry)); f->n = n;
        if (!f->e) { snprintf(f->err, sizeof f->err, "Out of memory."); return 0; }
        int good = 0; char why[150] = "";
        for (int i = 0; i < n; i++) {
            uint32_t id = SndU32(data + didx + i * 12), off = SndU32(data + didx + i * 12 + 4), sz = SndU32(data + didx + i * 12 + 8);
            snprintf(f->e[i].name, sizeof f->e[i].name, "%u", id);
            if (SndParseRiff(data, size, dat + off, sz, &f->e[i], why, sizeof why)) good++;
        }
        if (!good) { snprintf(f->err, sizeof f->err, "None of the %d sounds in this bank could be read (%s).", n, why); return 0; }
        return 1;
    }
    snprintf(f->err, sizeof f->err, "Not a BWAV, BARS or Wwise sound file.");
    return 0;
}

/* (.385) PTADPCM decoding and table: from vgmstream (src/coding/ptadpcm_decoder.c, "Platinum PtADPCM custom ADPCM for
   Wwise (reverse engineered from .exes)"). vgmstream: Copyright (c) 2008-2025 Adam Gashlin, Fastelbja, Ronny Elfert, bnnm,
   Christopher Snowhill, NicknineTheEagle, bxaimc, Thealexbarney, CyberBotX, EdnessP, et al. Permission to use, copy,
   modify, and distribute this software for any purpose with or without fee is hereby granted, provided that the above
   copyright notice and this permission notice appear in all copies. THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR
   DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS. IN
   NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER
   RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION,
   ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE. */
static const int32_t snd_ptadpcm_table[16][16][2] = {
    { {-14,2},{-10,2},{-7,1},{-5,1},{-3,0},{-2,0},{-1,0},{0,0},{0,0},{1,0},{2,0},{3,0},{5,1},{7,1},{10,2},{14,2} },
    { {-28,3},{-20,3},{-14,2},{-10,2},{-7,1},{-5,1},{-3,1},{-1,0},{1,0},{3,1},{5,1},{7,1},{10,2},{14,2},{20,3},{28,3} },
    { {-56,4},{-40,4},{-28,3},{-20,3},{-14,2},{-10,2},{-6,2},{-2,1},{2,1},{6,2},{10,2},{14,2},{20,3},{28,3},{40,4},{56,4} },
    { {-112,5},{-80,5},{-56,4},{-40,4},{-28,3},{-20,3},{-12,3},{-4,2},{4,2},{12,3},{20,3},{28,3},{40,4},{56,4},{80,5},{112,5} },
    { {-224,6},{-160,6},{-112,5},{-80,5},{-56,4},{-40,4},{-24,4},{-8,3},{8,3},{24,4},{40,4},{56,4},{80,5},{112,5},{160,6},{224,6} },
    { {-448,7},{-320,7},{-224,6},{-160,6},{-112,5},{-80,5},{-48,5},{-16,4},{16,4},{48,5},{80,5},{112,5},{160,6},{224,6},{320,7},{448,7} },
    { {-896,8},{-640,8},{-448,7},{-320,7},{-224,6},{-160,6},{-96,6},{-32,5},{32,5},{96,6},{160,6},{224,6},{320,7},{448,7},{640,8},{896,8} },
    { {-1792,9},{-1280,9},{-896,8},{-640,8},{-448,7},{-320,7},{-192,7},{-64,6},{64,6},{192,7},{320,7},{448,7},{640,8},{896,8},{1280,9},{1792,9} },
    { {-3584,10},{-2560,10},{-1792,9},{-1280,9},{-896,8},{-640,8},{-384,8},{-128,7},{128,7},{384,8},{640,8},{896,8},{1280,9},{1792,9},{2560,10},{3584,10} },
    { {-7168,11},{-5120,11},{-3584,10},{-2560,10},{-1792,9},{-1280,9},{-768,9},{-256,8},{256,8},{768,9},{1280,9},{1792,9},{2560,10},{3584,10},{5120,11},{7168,11} },
    { {-14336,11},{-10240,11},{-7168,11},{-5120,11},{-3584,10},{-2560,10},{-1536,10},{-512,9},{512,9},{1536,10},{2560,10},{3584,10},{5120,11},{7168,11},{10240,11},{14336,11} },
    { {-28672,11},{-20480,11},{-14336,11},{-10240,11},{-7168,11},{-5120,11},{-3072,11},{-1024,10},{1024,10},{3072,11},{5120,11},{7168,11},{10240,11},{14336,11},{20480,11},{28672,11} },
};
static void SndDecodePtadpcm(const SndFile *f, const SndEntry *e, int ch, int16_t *out) {
    int fr = (int)e->align / e->nch, spf = 2 + (fr - 5) * 2;
    uint32_t nb = e->dataLen / e->align, got = 0;
    for (uint32_t b = 0; b < nb && got < e->samples; b++) {
        const unsigned char *p = f->data + e->base + (size_t)b * e->align + (size_t)ch * fr;
        int h2 = (int16_t)SndU16(p), h1 = (int16_t)SndU16(p + 2), idx = p[4] > 12 ? 12 : p[4];
        if (got < e->samples) out[got++] = (int16_t)h2;
        if (got < e->samples) out[got++] = (int16_t)h1;
        for (int i = 0; i < spf - 2 && got < e->samples; i++) {
            int nib = (i & 1) ? (p[5 + i / 2] >> 4) & 15 : p[5 + i / 2] & 15;
            int step = snd_ptadpcm_table[idx][nib][0]; idx = snd_ptadpcm_table[idx][nib][1];
            int smp = step + 2 * h1 - h2; if (smp > 32767) smp = 32767; else if (smp < -32768) smp = -32768;
            out[got++] = (int16_t)smp; h2 = h1; h1 = smp;
        }
    }
    while (got < e->samples) out[got++] = 0;
}

static void SndClose(SndFile *f) { free(f->data); free(f->e); memset(f, 0, sizeof(*f)); }

// decode one channel to s16
static void SndDecodeChannel(const SndFile *f, const SndEntry *e, int ch, int16_t *out) {
    const unsigned char *c = f->data + e->base + 0x10 + ch * 0x4C;
    const unsigned char *src = f->data + e->base + e->chOff[ch];
    uint32_t ns = e->stored;   // (.368: only what is here - a prefetch-only BWAV holds just its start)
    if (e->codec == SND_WW_PTADPCM) { SndDecodePtadpcm(f, e, ch, out); return; }
    if (e->codec == SND_WW_OPUS) {           // (.386) every channel is decoded; this one is kept
        uint32_t got = 0; int nch = e->nch, skip = e->opSkip, err = 0;
        OpusMSDecoder *dec = opus_multistream_decoder_create(48000, nch, e->opStreams, e->opCoupled, e->opMap, &err);
        int16_t *buf = dec ? (int16_t *)malloc(5760 * sizeof(int16_t) * nch) : NULL;
        const unsigned char *p = f->data + e->base, *endD = p + e->dataLen;
        for (uint32_t k = 0; dec && buf && k < e->opCount && got < ns; k++) {
            uint32_t psz = SndU16(f->data + e->opTab + k * 2);
            if (!psz || p + psz > endD) break;
            int n = opus_multistream_decode(dec, p, (opus_int32)psz, buf, 5760, 0); p += psz;
            if (n < 0) continue;
            int s0 = 0; if (skip > 0) { s0 = skip < n ? skip : n; skip -= s0; }
            for (int i = s0; i < n && got < ns; i++) out[got++] = buf[i * nch + ch];
        }
        free(buf); if (dec) opus_multistream_decoder_destroy(dec);
        while (got < ns) out[got++] = 0;
        return;
    }
    if (e->codec == SND_WW_VORBIS) {         // (.392) rebuilt as Ogg Vorbis, decoded by stb_vorbis; this channel kept
        uint32_t got = 0; size_t on = 0; uint32_t nsamp = 0; char er[200];
        unsigned char *ogg = WwVorbisToOgg(f->data + e->vbRiff, e->vbLen, &on, &nsamp, er, sizeof er);
        if (ogg) {
            int vch = 0, vrate = 0; short *pcm = NULL;
            int fr = stb_vorbis_decode_memory(ogg, (int)on, &vch, &vrate, &pcm);
            for (int i = 0; i < fr && got < ns && ch < vch; i++) out[got++] = pcm[(size_t)i * vch + ch];
            free(pcm); free(ogg);
        }
        while (got < ns) out[got++] = 0;
        return;
    }
    if (e->codec == SND_WW_PCM) { const unsigned char *pp = f->data + e->base; for (uint32_t i = 0; i < ns; i++) out[i] = (int16_t)SndU16(pp + ((size_t)i * e->nch + ch) * 2); return; }
    if (e->codec == 0) { for (uint32_t i = 0; i < ns; i++) out[i] = (int16_t)SndU16(src + i * 2); return; }
    if (e->codec == 2) {                     // (.369) Nintendo Opus: one stream per channel
        uint32_t got = 0; const unsigned char *endAll = f->data + f->size;
        int sch = src[9] ? src[9] : 1, skip = SndU16(src + 0x1C);
        const unsigned char *dch = src + SndU32(src + 0x10);
        if (dch + 8 <= endAll && SndU32(dch) == 0x80000004u) {
            const unsigned char *p = dch + 8, *end = p + SndU32(dch + 4); if (end > endAll) end = endAll;
            int err = 0; OpusDecoder *dec = opus_decoder_create(48000, sch, &err);
            int16_t *buf = dec ? (int16_t *)malloc(5760 * sizeof(int16_t) * sch) : NULL;
            while (dec && buf && p + 8 <= end && got < ns) {
                uint32_t psz = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; p += 8;
                if (!psz || p + psz > end) break;
                int n = opus_decode(dec, p, (opus_int32)psz, buf, 5760, 0); p += psz;
                if (n < 0) continue;
                int s0 = 0; if (skip > 0) { s0 = skip < n ? skip : n; skip -= s0; }
                for (int k = s0; k < n && got < ns; k++) out[got++] = buf[k * sch];
            }
            free(buf); if (dec) opus_decoder_destroy(dec);
        }
        while (got < ns) out[got++] = 0;
        return;
    }
    int16_t coef[16];
    for (int k = 0; k < 16; k++) coef[k] = (int16_t)SndU16(c + 0x10 + k * 2);
    int h1 = 0, h2 = 0;
    uint32_t i = 0;
    for (size_t fr = 0; i < ns; fr++) {
        const unsigned char *p = src + fr * 8;
        int pred = (p[0] >> 4) & 7, scale = 1 << (p[0] & 15);
        int c1 = coef[pred * 2], c2 = coef[pred * 2 + 1];
        for (int k = 0; k < 14 && i < ns; k++, i++) {
            int nib = (k & 1) ? (p[1 + k / 2] & 15) : (p[1 + k / 2] >> 4);
            if (nib >= 8) nib -= 16;
            int s = ((nib * scale) << 11) + 1024 + c1 * h1 + c2 * h2;
            s >>= 11;
            if (s > 32767) s = 32767; else if (s < -32768) s = -32768;
            out[i] = (int16_t)s; h2 = h1; h1 = s;
        }
    }
}

// decode a whole entry to interleaved s16 with 1 or 2 output channels (more channels are mixed to stereo)
static int16_t *SndDecode(const SndFile *f, const SndEntry *e, int *outCh) {
    int oc = e->nch == 1 ? 1 : 2;
    size_t ns = e->samples;
    int16_t *pcm = (int16_t *)malloc(ns * oc * sizeof(int16_t));
    int16_t *tmp = (int16_t *)malloc(ns * sizeof(int16_t));
    int32_t *acc = e->nch > 2 ? (int32_t *)calloc(ns * 2, sizeof(int32_t)) : NULL;
    if (!pcm || !tmp || (e->nch > 2 && !acc)) { free(pcm); free(tmp); free(acc); return NULL; }
    for (int ch = 0; ch < e->nch; ch++) {
        SndDecodeChannel(f, e, ch, tmp);
        if (e->nch <= 2) { for (size_t i = 0; i < ns; i++) pcm[i * oc + ch] = tmp[i]; }
        else { int side = ch & 1; for (size_t i = 0; i < ns; i++) acc[i * 2 + side] += tmp[i]; }
    }
    if (acc) {
        int per = (e->nch + 1) / 2;
        for (size_t i = 0; i < ns * 2; i++) { int v = acc[i] / per; pcm[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
    }
    free(tmp); free(acc);
    *outCh = oc;
    return pcm;
}
#endif
