// vox3d_win.c - 3D view window for voxel terrain parts (OpenGL, built into Windows).
// Opened with Vox3DOpen(); each window loads one part folder from the game dump, builds a smooth
// surface in a background thread and shows it. Left-drag rotates, right-drag moves, wheel zooms.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
void UiSkinWindow(HWND top);
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <GL/gl.h>
#include <wchar.h>
#include <stdio.h>
#include <stdarg.h>
#include <ctype.h>
#include "nupfs.h"     // (.341) game files can be read straight from a .nup archive
#include "dkb_jp.h"    // (.344) voxel material labels in English

#define V3_MAXTEX 16384             // (was 4096: walking with a big full-detail area (6000 x 6000) and all the foliage met more
                                   // textures than that, and everything past it was drawn untextured)
typedef wchar_t VOXCHAR;
#define VOXSTR(x) L##x
#define VOXFMT L"ls"
#define VOXSEP L"\\"
#define VOXSPRINTF swprintf

static unsigned char *VoxReadFile(const wchar_t *path, size_t *size) {
    wchar_t lp[4200];
    if (wcsncmp(path, L"\\\\?\\", 4) == 0) swprintf(lp, 4200, L"%ls", path);
    else if (wcsncmp(path, L"\\\\", 2) == 0) swprintf(lp, 4200, L"\\\\?\\UNC\\%ls", path + 2);
    else swprintf(lp, 4200, L"\\\\?\\%ls", path);
    HANDLE h = CreateFileW(lp, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER sz; GetFileSizeEx(h, &sz);
    if (sz.QuadPart < 0 || sz.QuadPart > 0x7FFFFFFFLL) { CloseHandle(h); return NULL; }
    unsigned char *b = (unsigned char *)malloc((size_t)sz.QuadPart + 1);
    DWORD got = 0;
    if (!b || !ReadFile(h, b, (DWORD)sz.QuadPart, &got, NULL)) { free(b); CloseHandle(h); return NULL; }
    CloseHandle(h);
    *size = got;
    return b;
}
#include "vox3d_core.h"
#include "ui_theme.h"
#include "arc_util.h"
#include "byml_mini.h"
#include "msg_core.h"
#include "helper_core.h"
#include "tex_core.h"
static void xfree(void *p) { if (p) HeapFree(GetProcessHeap(), 0, p); }
#include "deflate_lite.h"

/* ------------------------------------------------------------------ GL 1.5 buffer functions (optional) */
#ifndef APIENTRY
#define APIENTRY __stdcall
#endif
typedef ptrdiff_t GLsizeiptr_;
typedef void (APIENTRY *PFNGenBuffers)(GLsizei, GLuint *);
typedef void (APIENTRY *PFNBindBuffer)(GLenum, GLuint);
typedef void (APIENTRY *PFNBufferData)(GLenum, GLsizeiptr_, const void *, GLenum);
typedef void (APIENTRY *PFNDeleteBuffers)(GLsizei, const GLuint *);
#define GL_ARRAY_BUFFER_ 0x8892
#define GL_ELEMENT_ARRAY_BUFFER_ 0x8893
#define GL_STATIC_DRAW_ 0x88E4
#ifndef GL_LIGHT_MODEL_TWO_SIDE
#define GL_LIGHT_MODEL_TWO_SIDE 0x0B52
#endif

#define WM_V3_LOADED  (WM_APP + 60)   // lp = 1 ok / 0 failed
#define WM_V3_MESHED  (WM_APP + 61)   // wp = generation, lp = VoxMesh* (or NULL)
#define WM_V3_EXPORTED (WM_APP + 62)  // lp = V3Export* (finished)
#define WM_V3_HMAPDONE (WM_APP + 63)  // lp = V3HmJob* (Height map finished / failed)
#define WM_V3_BATCH    (WM_APP + 64)  // (.337) a batch export: this window's model is ready - save it, then close
/* (.337) batch export from the main window's file tree (several files selected, right-click): each file is opened in a 3D
   view of its own, saved without asking (into one folder, named as the single exports name them) and closed again; the
   main window is told when each one is done (g_v3b.msg, wp = 1 saved / 0 not) and opens the next */
static struct { int on, mode, fmt, opened; wchar_t dir[2048]; HWND notify; UINT msg; wchar_t why[300]; } g_v3b;   // mode 1 3D file, 2 PNG (view), 3 PNG (all)
void Vox3DBatchBegin(int mode, int fmt, const wchar_t *dir, HWND notify, UINT msg) {
    g_v3b.on = 1; g_v3b.mode = mode; g_v3b.fmt = fmt; swprintf(g_v3b.dir, 2048, L"%ls", dir); g_v3b.notify = notify; g_v3b.msg = msg; }
void Vox3DBatchEnd(void) { g_v3b.on = 0; }
int Vox3DBatchOpened(void) { return g_v3b.opened; }
const wchar_t *Vox3DBatchWhy(void) { return g_v3b.why; }   // (.340) why the last item wasn't saved (for the batch log)   // (how many batch windows were made: the main window sees whether an open worked)
#define V3_TIMER_REBUILD 1
#define V3_TIMER_PROGRESS 2
#define V3_TIMER_ANIM 3
#define V3_TIMER_FX 4
#define V3_TIMER_CSIZE 5
#define V3_TIMER_WALK 6
#define V3_TIMER_HMAP 8           // Height map: its progress in the info box
#define V3_TIMER_WATER 7          // moving water ripples: a redraw about 30 times a second while water is on screen
enum { V3_PROPS = 1986, V3_LANDMARKS = 1987, V3_HELPER = 1988, V3_CLOTHSIM = 1989, V3_CLOTH = 1990, V3_LOD = 2001, V3_CUT, V3_RESET, V3_EXPORT, V3_LIST, V3_ALL, V3_NONE, V3_INFO, V3_HELP, V3_CUTLBL, V3_MATLBL, V3_ANIM, V3_PLAY, V3_FRAME, V3_ANIMFILE, V3_ATTACH, V3_SPEED, V3_KEEP, V3_SORT, V3_FIND, V3_COLOUR, V3_OVERLAY, V3_TOPVIEW, V3_PNG, V3_PROBES, V3_CTLBTN, V3_COORD, V3_SOUNDS, V3_SAVEVIEW, V3_CSIZE, V3_CSIZELBL, V3_WALK, V3_WDET, V3_WDETLBL, V3_WCOLL, V3_WHGT, V3_WHGTLBL, V3_WJMP, V3_WJMPLBL, V3_WSPD, V3_WSPDLBL, V3_WRIP, V3_WRIPLBL, V3_WRSP, V3_WRSPLBL, V3_RES, V3_RESLBL, V3_WX, V3_WY, V3_WZ, V3_WXL, V3_WYL, V3_WZL, V3_PNGALL, V3_HMAP, V3_FACE, V3_SCN, V3_SUBL, V3_STLBL, V3_STLIST };

/* placed objects of the MKW world (Banc\World_Game03 + World_Game03-Free), read once per dump and kept: */
typedef struct { char nm[96]; float T[3], R[3], S[3]; unsigned char gridify, resident, sphere, prefab, isl; } V3Act;   // sphere: the PrimitiveType - 0 none / other (Cone, Camera...), 1 Sphere, 2 Cylinder(HighRes), 3 Cube; prefab: from a course placed whole (Rainbow Road)
typedef struct { wchar_t path[2400], file[96]; float T[3], ry; } V3Pref;   // a course placed whole by a point: its placement file and where it's put
// one record per object name: how many are placed in the whole world, its model's size, and what the last load did
// with it (ent: the list entry it's drawn as; why: why it isn't) - the "objects near" list reports from this
typedef struct { char nm[96]; int count; float rad; signed char model; int ci; char ent[64]; char why[72]; } V3Name;   // (ci: this load's model)
typedef struct {
    HWND csl, cslbl; float collWant; int collUser;    // the collectibles' size slider (1-100 x, log scale) and the size it's moving to
    HWND wnd, gl, info, lod, cut, cutlbl, reset, topb, pngb, pngAllb, hmapb, exportb, matlbl, list, all, none, help, animCb, play, frame, animFileCb, attachCb, clothCb;
    HANDLE exportThread; volatile long exporting;
    HFONT font; int dpi;
    HDC dc; HGLRC rc;
    // data
    wchar_t dir[2048], title[512], geom[2048];   // geom: VoxelGeometry JSON for voxel objects (dir = archive), else empty
    VoxPart part; int partOk;
    unsigned char hidden[VOX_MAXMAT];
    int lodSel;                      // 1 or 2
    HANDLE thread; volatile long cancel, progress; long gen; int rebuildPending; int loading; int reloadPending; HWND owner; POINT rdown; int rmoved;
    // GL mesh
    int haveMesh, useVbo; GLuint vbo[2]; GLsizei nidx;
    float *cpuVert; uint32_t *cpuIdx; // fallback (no VBOs)
    int stride;                       // bytes per vertex: 20, or 28 with texture coordinates
    struct { int mat; GLsizei first, count; } *runs; int nruns;   // triangles grouped by part (models)
    // model textures: decoded in the loader thread, uploaded on WM_V3_LOADED
    struct { char key[200]; unsigned char *rgba; int w, h, alpha; GLuint id; } tex[V3_MAXTEX]; int ntex; int texDropped;   // (texDropped: textures that didn't fit in the table)
    char (*mtexName)[128]; int *mtexTex; int nmtex, capmtex; unsigned char *mtexBig;   // MKW terrain: textures of placed scenery (slot -> name, -> tex index)
    int partTex[VOX_MAXMAT];                 // part -> tex index, -1 none
    int partMix[VOX_MAXMAT];                 // part -> its eye-shine (EmmMix) texture, -1 none
    int texWanted, texFound, showTex;
    unsigned char waterBlend[VOX_MAXMAT];   // MKW terrain: materials drawn see-through (water), after everything else
    int terrTex;                     // Mario Kart World terrain: ground detail textures loaded (drawn over the colour map)
    // skeletal animation (models): X.anim.bfres next to the model
    BfAnimFile anims; BfSkelAnim anim; BfSkelAnim eyeAnim; char eyeFor[128];   /* eyeAnim: the bind pose's open eyelids (user 00:11), for the model eyeFor */ int animSel, playing; float animFrame; DWORD animT0; float animF0; BfShapeAnim shAnim; BfVisAnim visAnim; BfMatAnim matAnim; unsigned char visCtl[VOX_MAXMAT], visOn[VOX_MAXMAT], uvCtl[VOX_MAXMAT], uvCtl1[VOX_MAXMAT]; float uvM[VOX_MAXMAT][6], uvM1[VOX_MAXMAT][6]; float *morphP; float keepOff[3]; HWND speedCb, keepCb, sortCb, findEd; int sortMode, sortDesc; float fps; float *worldM;
    // animation files to choose from: found for this model by name (X.anim, PlayerAnimation for DK...) or picked by hand
    wchar_t animFiles[16][1024]; int animFileCount[16], nAnimFiles, animFileSel; int hasSkeleton;
    // models attached to this one (DK's head and ties): bones lo..hi-1 and parts partLo..partHi-1 of the merged model
    struct { int lo, hi, partLo, partHi, defShown; char name[64]; int fi[4], nfi; BfSkelAnim anim; BfShapeAnim sh; BfVisAnim vis; BfMatAnim mat; float Tb[12]; } att[16]; int tieSel, tieWasShown[16];
    int nAtt, bodyN, attOn;
    int nCloth; char clothInfo[300]; float drawCentre[3];
    int hasLandmarks, landmarksOff; HWND lmCb; HWND propCb; int propsOn;
    V3Pref pref[8]; int npref;   // whole courses placed by a point (Rainbow Road): their placement files, read by V3GatherActors
    char (*keepName)[VOX_MATN]; unsigned char *keepHidden; int nkeep, ovlFresh, dropKeep;   // terrain: which list entries were ticked, kept over a reload (by name)   // propsOn: "Show props" (full-detail areas; loads them)   // MKW terrain: "Landmarks" - the other objects in WorldResident (mountains, cranes...)
    int hasCliffs, cliffsOff;        // MKW terrain: cliffs / ice models placed in the world (the helper-bones box becomes "Show cliffs and ice")
    HWND prbCb; int prbSel; float *prb; int nprb; float prbLo[3], prbHi[3]; char prbFile[96]; float *prbLoad; int nprbLoad; char prbFileLoad[96]; int nprbFine, nprbFineLoad;   // (fine: the .dlpg probes at the end of the list, full-detail areas)
    HWND sndCb; int sndSel, sndHot; float *snd; int nsnd; float sndLo, sndHi; float *sndLoad; int nsndLoad, sndOrient, sndOrientLoad;   // sound (acoustic) probes, full-detail areas
    HWND ctlBtn, coord, ctlWnd, prbTip; int prbHot; wchar_t prbTipText[400]; int arrowHot; POINT hoverPt; int tracking;          // Controls button + window, cursor position read-out, area arrows   // (loaded by the worker, taken over when it's done)   // MKW terrain: baked light probes (Env\World_<scene>.dlpr) as dots
    HWND scnCb; int scnN; char scnLbl[12][96]; int dkbNF, dkbBan, dkbBanW, dkbFos; char dkbVox[128], dkbErr[300]; char (*dkbTip)[200]; int dkbObj, dkbObjModels, dkbNoModel, dkbNoModelKinds, dkbVoxEd; char dkbNoModelEx[200]; struct V3DkbNm { float T[3]; char nm[64]; } *dkbNmPt; int dkbNm, dkbNmCap; int dkbSurf, dkbSurfSkip, dkbSurfKinds, dkbSurfFile; float dkbFieldLo[3], dkbFieldHi[3];
    int dkbRained, dkbRainN, dkbGameCol; struct { int e; char m[48]; } dkbBoxMat[16]; int dkbNBoxMat; struct { int e, sl; } dkbVt[256]; int dkbNVt, dkbTexMats; struct { char nm[48]; uint16_t sl; } dkbFitC[64]; int dkbNFitC, dkbFitParts; int dkbWaterE[64], dkbNWaterE, dkbFallE, dkbFalls, dkbCollMdl; float dkbStart[3]; int dkbHaveStart;
    struct V3Src { size_t v0, v1; char nm[72]; float T[3]; } *dkbSrc; int dkbNSrc, dkbSrcCap;   /* what made each run of vertices (Objects near here: the surface clicked) */
    HWND slCb; int dkbLinkedObj; int dkbWantFloor; struct { int f; float T[3], S[3]; } dkbFlr[32]; int dkbNFlr; VoxMatVol *dkbMv; struct V3MatLab { char nm[48]; char jp[160]; char en[240]; char type[40]; char nff[32]; } *matLab; int nMatLab, capMatLab; struct V3DkbArea { float T[3], R[3], S[3]; } dkbWorldEnd[4]; int dkbNWorldEnd; struct { float a[3], b[3]; } dkbZip[32]; int dkbNZip;   /* zip line cables: post to post */   /* the sublayer box (user 10:44); the stage's map boxes per sublayer */ char dkbUntex[3200]; int dkbNUntex; char dkbReplMiss[1200]; int dkbNReplMiss; struct { char o[40], pt[48]; uint16_t sl; unsigned char fit; } dkbFigP[1024]; int dkbNFigP; char dkbFigTxt[2400]; char dkbPreK[8][24], dkbPreV[8][64]; int dkbNPre;   // (stage pack: material preset per key)
    /* (.364) Smashin' Stats (the game's destruction tally, per layer and scenario): under Show all / Hide all, one row per
       stat - its English name (Mals\USen Glossary/Material.msbt, by the voxel material's NameForFocus or its material type),
       the objects that hold it (a list on click: picking one flies there) and its cubic metres */
    HWND stLbl, stList; struct V3StRec { char obj[48]; short row; float T[3]; double m3; } *stRec; int nStRec, capStRec;
    struct V3StRow { wchar_t nm[40]; double m3; int nItem, item0; unsigned char dash; } stRow[96]; int nStRow; int stOrd[96];
    struct V3StItem { char obj[48]; int copies; double m3; } *stItem; int nStItem, capStItem;
    struct V3StNm { char key[40]; wchar_t en[40]; } *stNm; int nStNm, stNmTried; struct { char t[40]; unsigned char unb; } stTy[128]; int nStTy, stTyTried;
    char dkbCurObj[48]; double stTerr[96];
    unsigned char *dkbPreArc, *dkbNatArc; size_t dkbPreArcN, dkbNatArcN; int dkbArcTried; char dkbSky[64]; char dkbStg[48]; char dkbDummyMat[48]; int batch, batchDone, batchOk; int dkbSkyE; float dkbSkyR, dkbSkyC[3]; float dkbFarR; struct V3DkbSlotC { char k[64]; char nm[48]; } dkbSlotC[128]; int dkbNSlotC;   // dkbTip: per marker (cinst), its hover text                      // DKB layer maps: the scenario list (geom "dkblayer:<n>", n from 1)
    HWND ovlCb; int ovlSel, ovlFromParent, viewPending;          // MKW terrain: "Ground: ..." - colour the ground by another layer (VOV_...)
    int hasWater, waterOff;          // MKW terrain with water / lava surfaces: the cloth check box becomes "Show water and lava"
    ClothSim sim[16]; int nsim; HWND simCb; float simLast; int simReset;   // cloth simulation (tie, hair)
    float *facePose; int faceRows, faceSel; HWND faceCb; char faceFile[128]; float *faceSkin, *faceP;   // MKW drivers: face poses (rows x face bones x 10), the chosen row (-1 = as stored)
    HelperBones hb; HWND hbCb; char hbFile[64];                             // helper bones (Phive\HelperBone.alsarc.zs)   // cloth physics overlays added; where the drawn mesh was centred
    BfAnimFile attFile[8]; wchar_t attFilePath[8][1024]; int nAttFile;   // their animation files (shared)
    // colour clips (fur / pants colours, damage flashes, adrenaline glow): the files holding them, the list, and
    // what is applied: a look per part (albedo swap + tint, layered as clips are picked) and one animated effect
    HWND colCb; BfAnimFile colF[4]; int ncolF; char colNameErr[160];
    struct V3Col { char name[64]; short f, i; char animated; wchar_t title[64]; } col[400]; int ncol;
    float lookTint[256][3], lookEmis[256][3]; int origTex[256]; char origAlb[256][128]; unsigned char colChanged[256]; int origSaved;
    BfColAnim fx; int fxOn; DWORD fxT0;
    unsigned char *patOn, *patRGB, partPat[VOX_MAXMAT]; int patTex[VOX_MAXMAT];   // gradient furs: per model vertex the pattern colour + strength (RGBA), and per part a grey copy of its fur texture
    uint32_t *meshSrc; size_t meshNv; float meshCentre[3]; unsigned char *animBuf; float *skinM, *posedP, *posedN;
    float bmin[3], bmax[3], radius;
    size_t tris, verts;
    // camera
    float yaw, pitch, dist, panx, pany, zoomHint;
    char amName[256][VOX_MATN]; unsigned char amMode[256]; int nam;   /* areas: how each is drawn, by name - 0 see-through, 1 solid, 2 lines on the ground */
    float *agl; unsigned short *aglMat; size_t nagl, capAgl;          /* those lines: 2 points (xyz, the part's coordinates) each, and the entry */   /* zoomHint: how far the surface the wheel last zoomed to is (0: none) - the near plane and pan speed */
    // walk the world (first person, Minecraft-style flying): position in the part's units, look angles, mouse captured
    HWND walkCb, collCb; int wColl, wFly, wOnGround; float wVy;
    int wStartPending, wTicksDone, wLiftKeep;   /* walk start: waiting for the ticks' rebuild; started at a save point */
    char (*wPreKeepName)[VOX_MATN]; unsigned char *wPreKeepHid; int wPreNkeep; char (*wPreKgName)[VOX_MATN]; unsigned char *wPreKgState; int wPreNkg;   /* the ticks before walking */
    int walk, wCap; float wpos[3], wyaw, wpitch, wEye, wMetre, wSpeedMul; DWORD wLastT, wLastSpace; POINT wCentre;
    // walking's streaming: the whole world at low resolution kept as a backdrop, the previous full-detail square while the
    // next one loads, the square's centre / size, the ground heights of the whole world, the "full detail" slider
    struct V3Snap { int ok, stride; GLuint vbo[2]; float *cpuV; uint32_t *cpuI; float centre[3]; GLsizei nidx;
                    struct V3SnapRun { GLsizei first, count; GLuint tex; float uvs; unsigned char kind, alpha; short rank; unsigned char col[3], wt, scroll; } *run; int nrun; } wBack;
    // the full-detail tiles: a fixed grid of squares (size = the slider); the 2 x 2 nearest you are kept loaded, a spare
    // or so more are kept so going back doesn't load again. Loaded one at a time through the normal area pipeline.
    struct V3Tile { int tx, tz, stale; struct V3Snap s; float *h, ox, oz, st, cb[4]; int G;
                    float *ct; int nct, cw, chh; int *cStart, *cIdx; float cx0, cz0, ccs; char (*en)[VOX_MATN]; uint64_t *ec; int nen; int colOnly; } wTile[6];   /* en / ec: its list entries and their counts (the walking list shows every kept tile's) */ uint64_t listCnt[VOX_MAXMAT];   /* ct: its solid triangles (9 floats), in a grid of cells for collisions */ int wLoadTx, wLoadTz, wTileLoading, wLoadBuild, wLift, wGridN, wDbgBack;
    char (*kgName)[VOX_MATN]; unsigned char *kgState; int nkg;   // list groups all ticked (1) / all unticked (2) before a reload
    float *wGrid; int wGridW; float wGox, wGoz, wGst, wWorldW[4], wRadius; int wDet, wAreaOn; HWND wDetLbl, wDetSl, wHgtLbl, wHgtSl, wJmpLbl, wJmpSl, wSpdLbl, wSpdSl; float wHeight, wJump, wBR[4], wBRg[4]; int wBROk, wBRgOk;
    // terrain water, for the water shader: wRip the ripple pattern's repeat, wRsp its speed (game units / a second) - both our
    // choices, not in the game's files; wDrew: water was drawn since the last redraw tick (moving ripples redraw only then)
    HWND wRipLbl, wRipSl, wRspLbl, wRspSl; float wRip, wRsp; int wDrew;
    HWND resLbl, resSl; int resFull;
    HWND wEd[3], wEdL[3];             // walking: x / y / z boxes under the walking line - type a place and press Enter to warp there
    int loadUI;                      // a load running: the resolution box / slider and the cut hidden, the buttons greyed (V3LoadUI)   // terrain views: the resolution slider (low / high / full); resFull: full = every object on the whole map
    HWND rowTip; int rowTipItem;     // the list's tooltip over the whole row (the built-in one only showed over the # column) and its row
    int dragging; POINT last;
    int cutPos;                      // 0..1000 (1000 = no cut)
    int fillingList;
    int listMat[VOX_MAXMAT * 2], nlist;   // list row -> entry (>= 0) or group (-1 - group)
    // the list's groups (V3FillList): name, its entries (grpIds from grpStart, grpN of them), its row (-1 none);
    // per entry its group and row (-1: in a closed group / not listed); the groups left open (by name)
    char grpName[VOX_MAXMAT][VOX_MATN]; int grpStart[VOX_MAXMAT], grpN[VOX_MAXMAT], grpIds[VOX_MAXMAT], grpRow[VOX_MAXMAT], ngrp;
    short grpOfMat[VOX_MAXMAT], grpParent[VOX_MAXMAT]; int ngrpTop; int matRow[VOX_MAXMAT]; char (*expName)[VOX_MATN]; int nexp, capexp; unsigned char grpSome[VOX_MAXMAT];   // grpSome: only some shown (drawn as a square in the box)
    int panelW96, col0W96, col2W96, splitDrag, colsSet;    // left panel and list column widths (at 96 dpi; saved with the view); dragging the divider
    PFNGenBuffers glGenBuffers_; PFNBindBuffer glBindBuffer_; PFNBufferData glBufferData_; PFNDeleteBuffers glDeleteBuffers_;
    wchar_t status[256];
    V3Act *allAct; int nAllAct; wchar_t allRoot[1024];       // MKW: every placed object (see V3GatherActors)
    V3Name *names; int capNames, nNames;                     // MKW: per object name (see V3Name)
    // loading status over the bottom of the view: the step (set by the loading thread) and how far it is (0-1000;
    // -1: unknown, the bar just moves); a counted step: base + span x done / n
    char *restoreTxt; int restoreLeft; HWND saveb;              // saved view being put back (V3RestorePass); the Save button
    unsigned char *actArc, *miArc, *genArc; size_t actArcN, miArcN, genArcN; int gyArcTried, genArcTried;
    int ncoll; struct { int mat, list; char txt[600]; } coll[8];
    // P-switch missions / stickers: placed objects that name a mission (V3GatherActors), the collectible lists' points
    // (all of them), the sticker names by id (murmur3 of the name) and the mission texts (Mals\USen\MsgMain.msarc)
    struct V3Wta { float T[3]; char ms[56]; } *wta; int nwta;
    struct V3Isl { uint64_t hash; float T[3], LT[3]; int noPos; char nm[64], island[48], ms[56]; } *isl; int nisl;
    char islName[33][48]; int nislName; float islPos[33][4];   // (+ the entrance x, y, z and the island's drawn origin height)   // the islands drawn under their entrances: "Island: <name>" (V3Act.isl = index + 1)   // actors inside the islands (drawn at the entrance)
    struct V3CPt { float T[3], R[3], S[3]; int list, placed, noPos; char stk[40]; char ms[56]; char island[48], inm[64], an[96]; } *cpt; int ncpt;
    char clist[8][40], clfile[8][120], clact[8][4][96]; int nclist, clnact[8], clall[8], cltot[8]; unsigned char *actColl;
    int tileOn, noSwap; double tileF[6]; struct V3HmJob *hm; HANDLE hmThread;   /* hm: a Height map export running */
       /* PNG (all): a part of the frustum (l r b t near far) for one tile; no SwapBuffers */
    struct V3CInst { size_t v0, v1; float A[3], h; int cpt, mat; } *cinst; signed char matList[VOX_MAXMAT];   /* matList: the collectible list an entry is one of (-1 none) */ int ncinst, cHot, glowAll; HWND stkWnd; unsigned char *stkPx; int stkW, stkH; char stkName[48]; size_t cv0; float *corig, collScale;   // the collectibles drawn (V3AddCollectibles)
    struct V3Stk { uint32_t id; char nm[40]; } *stk; int nstk, stkTried; Msbt missMsg; int missMsgTried; char missMsgFrom[200];      // the game's collectible lists drawn this load (V3AddCollectibles)   // the game's actor settings / model info archives (V3ActorModelFile)
    char *pieceTxt[VOX_MAXMAT];                              // terrain: per entry, the ground-piece part names drawn as it (\n-separated)
    unsigned char fromPiece[VOX_MAXMAT];                     // terrain: entries with triangles from the merged ground pieces
    size_t capV, capT;                                       // terrain load: room in the part's vertex / triangle arrays (V3Reserve)
    HWND ldText, ldBar; volatile long ldProg, ldDone, ldN, ldBase, ldSpan; wchar_t ldStage[160]; DWORD busyT0; int busyOn, busyMarq;
} V3;
static void V3StReset(V3 *v); static void V3StAdd(V3 *v, const char *obj, const char *mat, const float T[3], double m3); static void V3StBuild(V3 *v, VoxPart *p);
static void V3BatchFinish(V3 *v, int ok) {
    if (v->batchDone) return; v->batchDone = 1;
    if (ok) g_v3b.why[0] = 0; else if (!g_v3b.why[0]) swprintf(g_v3b.why, 300, L"%ls", v->status[0] ? v->status : L"(no reason given)");
    PostMessageW(v->wnd, WM_CLOSE, 0, 0);                  // (closed first: the main window then opens the next)
    if (g_v3b.notify) PostMessageW(g_v3b.notify, g_v3b.msg, ok ? 1 : 0, 0);
}

static int V3S(V3 *v, int x) { return MulDiv(x, v->dpi, 96); }

/* ------------------------------------------------------------------ model textures (romfs\\Tex\\<name>.bntx.zs) */
// romfs folders to look in for a file's companions: its own romfs, then the dump's updates and base
static int V3RomfsRoots(const wchar_t *modelPath, wchar_t roots[12][1024]) {
    int nr = 0;
    size_t n = wcslen(modelPath), at = (size_t)-1;
    for (size_t i = 0; i + 7 <= n; i++) if (!_wcsnicmp(modelPath + i, L"\\romfs\\", 7)) { at = i; break; }
    if (at == (size_t)-1) return 0;
    swprintf(roots[nr++], 1024, L"%.*ls", (int)(at + 6), modelPath);
    wchar_t own[1024]; swprintf(own, 1024, L"%.*ls", (int)at, modelPath);
    {   wchar_t *dl = NULL; for (wchar_t *q = own; (q = wcsstr(q, L"\\dlc\\")) != NULL; q++) dl = q;   // a DLC's romfs (...\dlc\<id>\<ver>\romfs):
        if (dl) { *dl = 0; wcscat(own, L"\\base"); }       //  the game's own update / base after it (DK Island's stage, user 10:44)
    }
    int topOk = 0;
    wchar_t *s = wcsrchr(own, L'\\');
    if (s) {
        int ok = 0;
        if (!_wcsicmp(s + 1, L"base")) { *s = 0; ok = 1; }
        else { *s = 0; wchar_t *s2 = wcsrchr(own, L'\\'); if (s2 && !_wcsicmp(s2 + 1, L"updates")) { *s2 = 0; ok = 1; } }
        if (ok) {
            wchar_t pat[1100]; swprintf(pat, 1100, L"%ls\\updates\\*", own);
            WIN32_FIND_DATAW fd; HANDLE fh = FindFirstFileW(pat, &fd);
            if (fh != INVALID_HANDLE_VALUE) {
                do if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.' && nr < 11)
                    swprintf(roots[nr++], 1024, L"%ls\\updates\\%ls\\romfs", own, fd.cFileName);
                while (FindNextFileW(fh, &fd));
                FindClose(fh);
            }
            if (nr < 12) swprintf(roots[nr++], 1024, L"%ls\\base\\romfs", own);
            topOk = 1;
        }
    }
    // the DLCs' romfs after them (...\dlc\<id>\<ver>\romfs - DK Island's terrain, user 10:58: the stage is in the update,
    //  its Voxel\Const in dlc\040074a01bf13001\0\romfs)
    if (topOk) {
        wchar_t pat[1100]; swprintf(pat, 1100, L"%ls\\dlc\\*", own);
        WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
                wchar_t p2[1100]; swprintf(p2, 1100, L"%ls\\dlc\\%ls\\*", own, fd.cFileName);
                WIN32_FIND_DATAW f2; HANDLE h2 = FindFirstFileW(p2, &f2);
                if (h2 == INVALID_HANDLE_VALUE) continue;
                do if ((f2.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && f2.cFileName[0] != L'.' && nr < 12) {
                    wchar_t rr[1024]; swprintf(rr, 1024, L"%ls\\dlc\\%ls\\%ls\\romfs", own, fd.cFileName, f2.cFileName);
                    int dup = 0; for (int q = 0; q < nr; q++) if (!_wcsicmp(roots[q], rr)) dup = 1;
                    if (!dup && GetFileAttributesW(rr) != INVALID_FILE_ATTRIBUTES) swprintf(roots[nr++], 1024, L"%ls", rr);
                } while (FindNextFileW(h2, &f2));
                FindClose(h2);
            } while (FindNextFileW(h, &fd) && nr < 12);
            FindClose(h);
        }
    }
    return nr;
}
// one layer of a texture (array textures: e.g. a ? panel's faces); *nl: how many layers it has
static unsigned char *V3ReadTexL(const wchar_t *modelPath, const char *name, int layer, int *w, int *h, int *nl) {
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(modelPath, roots);
    if (nl) *nl = 0;
    for (int r = 0; r < nr; r++) {
        wchar_t f[1200]; swprintf(f, 1200, L"%ls\\Tex\\%hs.bntx.zs", roots[r], name);
        size_t zn; unsigned char *z = VoxReadFile(f, &zn); if (!z) continue;
        size_t bn; unsigned char *b = VoxUnzstd(z, zn, &bn); free(z); if (!b) continue;
        TexFile tf; unsigned char *px = NULL;
        if (TexOpen(&tf, b, bn) && tf.n > 0) {
            TexInfo t = tf.t[0]; int L = t.layers > 1 ? t.layers : 1;
            if (nl) *nl = L;
            if (layer > 0 && layer < L) { uint32_t st = t.size / (uint32_t)L; t.data += (uint64_t)st * layer; t.size = st; }   // (layers: equal slices of the data)
            char err[200]; px = TexDecode(b, bn, &t, tf.ounce, err, sizeof err);
            if (px) { *w = t.w; *h = t.h; }
            TexClose(&tf);
        }
        free(b);
        if (px) return px;
    }
    return NULL;
}
// a single-channel mask texture's value per texel (a BC4 mask can decode as white with the value in alpha): alpha when
// the texture has any alpha, else red
static unsigned char *V3MaskOf(unsigned char *px, int w, int h) {
    if (!px) return NULL; size_t n = (size_t)w * h; int useA = 0;
    for (size_t k = 0; k < n; k++) if (px[k * 4 + 3] != 255) { useA = 1; break; }
    unsigned char *m = (unsigned char *)malloc(n ? n : 1); if (!m) { free(px); return NULL; }
    for (size_t k = 0; k < n; k++) m[k] = px[k * 4 + (useA ? 3 : 0)];
    free(px); return m;
}
// a texture's average brightness (each texel's brightest channel; sampled)
static double V3TexBright(const unsigned char *px, int w, int h) {
    size_t n = (size_t)w * h, step = n > 65536 ? n / 65536 : 1, c = 0; double sum = 0;
    for (size_t k = 0; k < n; k += step, c++) { const unsigned char *q = px + k * 4; int m = q[0] > q[1] ? q[0] : q[1]; sum += m > q[2] ? m : q[2]; }
    return c ? sum / c : 0;
}
static unsigned char *V3ReadTex(const wchar_t *modelPath, const char *name, int *w, int *h) {
    const char *tl = strchr(name, '~');
    if (tl) {
        // "a1~a0" (a material's second colour texture, then its first): the second unless it's darker than the first
        // (then it's a pattern blended on top, e.g. DK Pass's near-black SnowLine_00 lines over the snow)
        char an[128]; snprintf(an, sizeof an, "%.*s", (int)(tl - name), name);
        int w1 = 0, h1 = 0, w0 = 0, h0 = 0;
        unsigned char *p1 = V3ReadTex(modelPath, an, &w1, &h1), *p0 = V3ReadTex(modelPath, tl + 1, &w0, &h0);
        if (p1 && (!p0 || V3TexBright(p1, w1, h1) >= V3TexBright(p0, w0, h0))) { free(p0); *w = w1; *h = h1; return p1; }
        free(p1); if (p0) { *w = w0; *h = h0; } return p0;
    }
    if (!strncmp(name, "*Glow:", 6)) {
        // a strongly glowing material drawn from its glow texture (the boost arches): brightened x2.2, lit as in the game
        unsigned char *px = V3ReadTex(modelPath, name + 6, w, h); if (!px) return NULL;
        for (size_t k = 0; k < (size_t)*w * *h; k++) for (int c = 0; c < 3; c++) {
            int v2 = px[k * 4 + c] * 11 / 5; px[k * 4 + c] = (unsigned char)(v2 > 255 ? 255 : v2); }
        return px;
    }
    if (!strncmp(name, "*Aurora:", 8)) {
        /* the Aurora track's water, as the game builds it (lighting aside): "*Aurora:<layer below>^<road glow>" (not "|": that's a ? panel's albedo|glow array pair to the texture jobs - .224 went flat blue).
           The road's colour is black and its glows are at strength 202 (x2.2): the speckled glow of the water layer below
           (its bright edge columns and lighter sides evened out - they repeated along the road as stripes in .218-.219)
           x2.2, plus the road's own glow (its average) x2.2 through the water shader's flow streaks
           (CmnTex_Special_RainbowRiver_1_Mip_BC4U), plus its sparkles (_2) */
        char un[128], gn[128]; const char *bar = strchr(name + 8, '^');
        snprintf(un, sizeof un, "%.*s", bar ? (int)(bar - name - 8) : 127, name + 8); snprintf(gn, sizeof gn, "%s", bar ? bar + 1 : "");
        int W = 0, H = 0; unsigned char *px = V3ReadTex(modelPath, un, &W, &H); if (!px) return NULL;
        double G[3] = { 7, 59, 77 };                                          // (the road glow's average, if it can't be read)
        if (gn[0]) { int tw = 0, th = 0; unsigned char *q = V3ReadTex(modelPath, gn, &tw, &th);
            if (q) { double sm[3] = { 0, 0, 0 }; size_t nn = (size_t)tw * th; for (size_t k = 0; k < nn; k++) for (int c = 0; c < 3; c++) sm[c] += q[k * 4 + c];
                     if (nn) for (int c = 0; c < 3; c++) G[c] = sm[c] / nn; free(q); } }
        int E = W * 3 / 100;
        double *cm = (double *)calloc((size_t)W * 3, sizeof(double)); if (!cm) { free(px); return NULL; }
        double g[3] = { 0, 0, 0 };
        for (int x = 0; x < W; x++) {
            int sx = x < E ? x + 2 * E : x >= W - E ? x - 2 * E : x; if (sx < 0 || sx >= W) sx = x;
            for (int y = 0; y < H; y++) for (int c = 0; c < 3; c++) cm[x * 3 + c] += px[((size_t)y * W + sx) * 4 + c];
            for (int c = 0; c < 3; c++) { cm[x * 3 + c] /= H; g[c] += cm[x * 3 + c] / W; }
        }
        int fw = 0, fh = 0, sw = 0, shh = 0;
        unsigned char *fl = V3ReadTex(modelPath, "CmnTex_Special_RainbowRiver_1_Mip_BC4U", &fw, &fh), *sp = V3ReadTex(modelPath, "CmnTex_Special_RainbowRiver_2_Mip_BC4U", &sw, &shh);
        fl = V3MaskOf(fl, fw, fh); sp = V3MaskOf(sp, sw, shh);
        int OW = fl ? fw : W, OH = fl ? fh : H;
        unsigned char *o = (unsigned char *)malloc((size_t)OW * OH * 4);
        if (!o) { free(cm); free(px); free(fl); free(sp); return NULL; }
        for (int y = 0; y < OH; y++) for (int x = 0; x < OW; x++) {
            int ux = (int)((long long)x * W / OW), uy = (int)((long long)y * H / OH);
            int sx = ux < E ? ux + 2 * E : ux >= W - E ? ux - 2 * E : ux; if (sx < 0 || sx >= W) sx = ux;
            size_t k = (size_t)y * OW + x;
            double f = fl ? fl[k] / 255.0 : 0.5, sk = sp ? sp[((size_t)(y % shh)) * sw + (x % sw)] / 255.0 : 0;
            for (int c = 0; c < 3; c++) {
                double v2 = (px[((size_t)uy * W + sx) * 4 + c] - cm[ux * 3 + c] + g[c]) * 2.2 + G[c] * 2.2 * f * 0.6 + sk * 200;
                o[k * 4 + c] = (unsigned char)(v2 < 0 ? 0 : v2 > 255 ? 255 : v2);
            }
            o[k * 4 + 3] = 255;
        }
        free(cm); free(px); free(fl); free(sp); *w = OW; *h = OH; return o;
    }
    if (!strncmp(name, "*RainbowRiver:", 14)) {
        // Rainbow Road's river: <colour>^<glow> textures' average colours, the glow through the game's flow streaks
        // (CmnTex_Special_RainbowRiver_1_Mip_BC4U), its sparkles (_2) on top; the patterns' own size
        char an[128], en[128]; const char *bar = strchr(name + 14, '^');
        snprintf(an, sizeof an, "%.*s", bar ? (int)(bar - name - 14) : 127, name + 14); snprintf(en, sizeof en, "%s", bar ? bar + 1 : an);
        double A[3] = { 22, 146, 221 }, E[3] = { 1, 110, 234 };          // (the textures' averages, if they can't be read)
        for (int t = 0; t < 2; t++) { int tw = 0, th = 0; unsigned char *q = V3ReadTex(modelPath, t ? en : an, &tw, &th); if (!q) continue;
            double sm[3] = { 0, 0, 0 }; size_t nn = (size_t)tw * th; for (size_t k = 0; k < nn; k++) for (int c = 0; c < 3; c++) sm[c] += q[k * 4 + c];
            if (nn) for (int c = 0; c < 3; c++) (t ? E : A)[c] = sm[c] / nn; free(q); }
        int fw = 0, fh = 0, sw = 0, shh = 0;
        unsigned char *fl = V3ReadTex(modelPath, "CmnTex_Special_RainbowRiver_1_Mip_BC4U", &fw, &fh), *sp = V3ReadTex(modelPath, "CmnTex_Special_RainbowRiver_2_Mip_BC4U", &sw, &shh);
        fl = V3MaskOf(fl, fw, fh); sp = V3MaskOf(sp, sw, shh);
        int W = fl ? fw : sp ? sw : 4, H = fl ? fh : sp ? shh : 4;
        unsigned char *px = (unsigned char *)malloc((size_t)W * H * 4); if (!px) { free(fl); free(sp); return NULL; }
        for (int y2 = 0; y2 < H; y2++) for (int x2 = 0; x2 < W; x2++) {
            size_t k = (size_t)y2 * W + x2;
            double f = fl ? fl[k] / 255.0 : 0.5, sk = sp ? sp[((size_t)(y2 % shh)) * sw + (x2 % sw)] / 255.0 : 0;
            for (int c = 0; c < 3; c++) { double v2 = A[c] + E[c] * f * 0.6 + sk * 200; px[k * 4 + c] = (unsigned char)(v2 > 255 ? 255 : v2); }
            px[k * 4 + 3] = 255;
        }
        free(fl); free(sp); *w = W; *h = H; return px;
    }
    if (!strncmp(name, "*Col:", 5)) {
        // one plain colour: RRGGBB
        unsigned c0[3] = { 255, 255, 255 }; sscanf(name + 5, "%2x%2x%2x", &c0[0], &c0[1], &c0[2]);
        unsigned char *px = (unsigned char *)malloc(4 * 4 * 4); if (!px) return NULL;
        for (int k = 0; k < 16; k++) { px[k * 4] = (unsigned char)c0[0]; px[k * 4 + 1] = (unsigned char)c0[1]; px[k * 4 + 2] = (unsigned char)c0[2]; px[k * 4 + 3] = 255; }
        *w = *h = 4; return px;
    }
    if (!strncmp(name, "*NeonMix:", 9)) {
        // glowing tubes (DKB neon): <glow>^<colour strip> - each pixel the strip's colour at the same height, by the glow's
        // brightness, over a dark grey (40)
        char tn[128], sn[128] = ""; const char *b1 = strchr(name + 9, '^');
        snprintf(tn, sizeof tn, "%.*s", b1 ? (int)(b1 - name - 9) : 127, name + 9); if (b1) snprintf(sn, sizeof sn, "%s", b1 + 1);
        unsigned char *px = V3ReadTex(modelPath, tn, w, h); if (!px) return NULL;
        int sw = 0, sh = 0; unsigned char *sp = sn[0] ? V3ReadTex(modelPath, sn, &sw, &sh) : NULL;
        for (int y = 0; y < *h; y++) for (int x = 0; x < *w; x++) {
            unsigned char *q = px + ((size_t)y * *w + x) * 4; int m = q[0] > q[1] ? q[0] : q[1]; if (q[2] > m) m = q[2];
            unsigned c[3] = { 255, 255, 255 };
            if (sp && sw > 0 && sh > 0) { const unsigned char *s2 = sp + ((size_t)((long long)y * sh / *h) * sw + sw / 2) * 4; c[0] = s2[0]; c[1] = s2[1]; c[2] = s2[2]; }
            for (int k = 0; k < 3; k++) q[k] = (unsigned char)(40 + ((int)c[k] - 40) * m / 255);
            q[3] = 255;
        }
        free(sp); return px;
    }
    if (!strncmp(name, "*Mul:", 5)) {
        // a colour texture times the material's colour (DKB basecolor_const): <texture>^RRGGBB
        char tn[128]; unsigned c0[3] = { 255, 255, 255 }; const char *b1 = strchr(name + 5, '^');
        snprintf(tn, sizeof tn, "%.*s", b1 ? (int)(b1 - name - 5) : 127, name + 5);
        if (b1) sscanf(b1 + 1, "%2x%2x%2x", &c0[0], &c0[1], &c0[2]);
        unsigned char *px = V3ReadTex(modelPath, tn, w, h); if (!px) return NULL;
        size_t nn = (size_t)*w * *h;
        for (size_t k = 0; k < nn; k++) for (int c = 0; c < 3; c++) px[k * 4 + c] = (unsigned char)(px[k * 4 + c] * c0[c] / 255);
        return px;
    }
    if (!strncmp(name, "*Tint:", 6)) {
        // a grey pattern tinted by two colours (waterfalls): <texture>^RRGGBB^RRGGBB - the first where it's dark, the
        // second on its brightest streaks; see-through kept
        char tn[128]; unsigned c0[3] = { 82, 120, 124 }, c1[3] = { 218, 218, 218 }; const char *b1 = strchr(name + 6, '^');
        snprintf(tn, sizeof tn, "%.*s", b1 ? (int)(b1 - name - 6) : 127, name + 6);
        if (b1) { sscanf(b1 + 1, "%2x%2x%2x", &c0[0], &c0[1], &c0[2]); const char *b2 = strchr(b1 + 1, '^'); if (b2) sscanf(b2 + 1, "%2x%2x%2x", &c1[0], &c1[1], &c1[2]); }
        unsigned char *px = V3ReadTex(modelPath, tn, w, h); if (!px) return NULL;
        size_t nn = (size_t)*w * *h;
        for (size_t k = 0; k < nn; k++) {
            unsigned char *q = px + k * 4; int m = q[0] > q[1] ? q[0] : q[1]; if (q[2] > m) m = q[2];
            // white only on the brightest streaks: t = ((brightness - 0.5) / 0.5)^2 (our choice, picked by the user
            // from a preview - a straight mix by brightness came out mostly pale grey in .228)
            int u = m * 2 - 255; if (u < 0) u = 0;
            int t = u * u / 255;
            for (int c = 0; c < 3; c++) q[c] = (unsigned char)(c0[c] + ((int)c1[c] - (int)c0[c]) * t / 255);
            // see-through like water: the teal 55% solid, the white streaks solid (ours - the game blends its falls; the
            // material's alpha comes from its shader graph, not in the files) - drawn blended after the solid scenery
            q[3] = (unsigned char)(140 + 115 * t / 255);
        }
        return px;
    }
    if (!strncmp(name, "*Neon:", 6)) {
        // a glowing coloured part (DKB neon signs): <texture>^RRGGBB^RRGGBB - the first colour where the texture is dark,
        // the second where it's bright, by brightness; solid
        char tn[128]; unsigned c0[3] = { 255, 255, 255 }, c1[3] = { 255, 255, 255 }; const char *b1 = strchr(name + 6, '^');
        snprintf(tn, sizeof tn, "%.*s", b1 ? (int)(b1 - name - 6) : 127, name + 6);
        if (b1) { sscanf(b1 + 1, "%2x%2x%2x", &c0[0], &c0[1], &c0[2]); const char *b2 = strchr(b1 + 1, '^'); if (b2) sscanf(b2 + 1, "%2x%2x%2x", &c1[0], &c1[1], &c1[2]); }
        unsigned char *px = V3ReadTex(modelPath, tn, w, h); if (!px) return NULL;
        size_t nn = (size_t)*w * *h;
        for (size_t k = 0; k < nn; k++) {
            unsigned char *q = px + k * 4; int m = q[0] > q[1] ? q[0] : q[1]; if (q[2] > m) m = q[2];
            for (int c = 0; c < 3; c++) q[c] = (unsigned char)(c0[c] + ((int)c1[c] - (int)c0[c]) * m / 255);
            q[3] = 255;
        }
        return px;
    }
    if (!strncmp(name, "*Hdr:", 5)) {
        /* an HDR (BC6H) colour texture - DKB's sky, HillLevelSky00Sky00_Hdr: its values are tiny (around 0.008; the game
           brightens them with its own exposure, which isn't in these files). Brightened so its brightest 1% reach 0.85,
           then linear -> sRGB (OUR exposure: it gives the pale cream-yellow of the game's sky) */
        wchar_t rh[12][1024]; int nh = V3RomfsRoots(modelPath, rh);
        for (int r = 0; r < nh; r++) {
            wchar_t f[1200]; swprintf(f, 1200, L"%ls\\Tex\\%hs.bntx.zs", rh[r], name + 5);
            size_t zn; unsigned char *z = VoxReadFile(f, &zn); if (!z) continue;
            size_t bn; unsigned char *b = VoxUnzstd(z, zn, &bn); free(z); if (!b) continue;
            TexFile tf; float *fl = NULL; int W = 0, H = 0;
            if (TexOpen(&tf, b, bn) && tf.n > 0) { fl = TexDecodeHdr(b, bn, &tf.t[0], tf.ounce); W = tf.t[0].w; H = tf.t[0].h; TexClose(&tf); }
            free(b); if (!fl || W < 1 || H < 1) { free(fl); continue; }
            /* (.358) the Canyon's sky, WildLevelSkySunset01_Hdr: its rows below the horizon glow (the sphere's lower part, from
               25 m below the horizon down to its bottom 3 km down) are near-black (0.006) - the game hides them with its
               cloud seas and fog. Seen under the layer as a large black floor (user .357). Filled down from each column's last
               lit row, dimmed to 60% - a red-brown cloud floor, OUR colours from the sky's own */
            /* (.359) the Tempest's sky, StormLevelSky00Sky00_Hdr (a whole sphere, 6 km): from the horizon down (v 0.948 - row 971 of
               1024 - to the bottom) it is a flat white 0.55 - drawn as a white floor under the layer; in the game it's dark purple
               storm cloud (user 22:28, screenshot). Those rows are filled with a dark purple - OUR colour, from the screenshot */
            if (strstr(name + 5, "StormLevelSky0")) for (int yy = (int)(H * 0.952f); yy < H; yy++) for (int x = 0; x < W; x++) {
                float *c = fl + ((size_t)yy * W + x) * 3; c[0] = 0.016f; c[1] = 0.008f; c[2] = 0.045f; }
            if (strstr(name + 5, "WildLevelSkySunset01")) for (int x = 0; x < W; x++) {
                int last = -1; for (int yy = H - 1; yy >= 0; yy--) { const float *c = fl + ((size_t)yy * W + x) * 3; float m = c[0] > c[1] ? c[0] : c[1]; if (c[2] > m) m = c[2]; if (m >= 0.05f) { last = yy; break; } }
                if (last < 0) continue;
                for (int yy = last + 1; yy < H; yy++) for (int c = 0; c < 3; c++) fl[((size_t)yy * W + x) * 3 + c] = fl[((size_t)last * W + x) * 3 + c] * 0.6f;
            }
            size_t nn = (size_t)W * H; unsigned hist[1024] = { 0 }; float mx = 0;
            for (size_t k = 0; k < nn; k++) { float m = fl[k * 3]; if (fl[k * 3 + 1] > m) m = fl[k * 3 + 1]; if (fl[k * 3 + 2] > m) m = fl[k * 3 + 2]; if (m > mx) mx = m; }
            if (mx <= 0) mx = 1;
            for (size_t k = 0; k < nn; k++) { float m = fl[k * 3]; if (fl[k * 3 + 1] > m) m = fl[k * 3 + 1]; if (fl[k * 3 + 2] > m) m = fl[k * 3 + 2];
                int bi = (int)(m / mx * 1023); if (bi < 0) bi = 0; if (bi > 1023) bi = 1023; hist[bi]++; }
            size_t acc = 0; int p99 = 1023; for (int i = 1023; i >= 0; i--) { acc += hist[i]; if (acc >= nn / 100) { p99 = i; break; } }
            float ref = (p99 + 0.5f) / 1024 * mx, sc = ref > 0 ? 0.85f / ref : 1;
            unsigned char *px = (unsigned char *)malloc(nn * 4); if (!px) { free(fl); return NULL; }
            for (size_t k = 0; k < nn; k++) for (int c = 0; c < 4; c++) {
                if (c == 3) { px[k * 4 + 3] = 255; continue; }
                float l = fl[k * 3 + c] * sc; if (l < 0) l = 0; if (l > 1) l = 1;
                float g = l <= 0.0031308f ? l * 12.92f : 1.055f * powf(l, 1 / 2.4f) - 0.055f; px[k * 4 + c] = (unsigned char)(g * 255 + 0.5f);
            }
            free(fl); *w = W; *h = H; return px;
        }
        return NULL;
    }
    if (!strncmp(name, "*Gold:", 6)) {
        /* DKB's bananas (BananamondSub / Boss / Chip: Mt_Body, its colour texture <x>Body_Alb is an olive green; the game
           makes them a glowing gold in its shader, with a rainbow sheen - user 02:59): the bananas' part of the texture as a
           gold ramp by its brightness, dark orange-gold to pale yellow (our colours, from the game's artwork); the rainbow
           diamond kept as it is - where <x>Body_Msk.0 is white, else where the texture isn't yellow-green */
        int W = 0, H = 0; unsigned char *px = V3ReadTex(modelPath, name + 6, &W, &H); if (!px) return NULL;
        char mn[140]; snprintf(mn, sizeof mn, "%.120s", name + 6); char *al = strstr(mn, "_Alb"); if (al) snprintf(al, sizeof mn - (size_t)(al - mn), "_Msk.0");
        int mw = 0, mh = 0; unsigned char *mk = al ? V3ReadTex(modelPath, mn, &mw, &mh) : NULL;
        size_t nn = (size_t)W * H; unsigned char *body = (unsigned char *)malloc(nn ? nn : 1); if (!body) { free(mk); free(px); return NULL; }
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            size_t k = (size_t)y * W + x; const unsigned char *q = px + k * 4;
            if (mk && mw > 0 && mh > 0) body[k] = mk[((size_t)(y * mh / H) * mw + (size_t)(x * mw / W)) * 4] < 128;
            else { int mx = q[0] > q[1] ? (q[0] > q[2] ? q[0] : q[2]) : (q[1] > q[2] ? q[1] : q[2]), mi = q[0] < q[1] ? (q[0] < q[2] ? q[0] : q[2]) : (q[1] < q[2] ? q[1] : q[2]);
                   float h = 0, d = (float)(mx - mi); if (d > 0) { if (mx == q[0]) h = 60 * fmodf((q[1] - q[2]) / d, 6); else if (mx == q[1]) h = 60 * ((q[2] - q[0]) / d + 2); else h = 60 * ((q[0] - q[1]) / d + 4); } if (h < 0) h += 360;
                   body[k] = h >= 35 && h <= 110; }
        }
        free(mk);
        unsigned hist[256] = { 0 }; size_t nb = 0;                     // the bananas' brightness range (2% - 98%)
        for (size_t k = 0; k < nn; k++) if (body[k]) { const unsigned char *q = px + k * 4; hist[(q[0] * 30 + q[1] * 59 + q[2] * 11) / 100]++; nb++; }
        int lo = 0, hi = 255; size_t acc = 0; for (int i = 0; i < 256; i++) { acc += hist[i]; if (acc > nb / 50) { lo = i; break; } }
        acc = 0; for (int i = 255; i >= 0; i--) { acc += hist[i]; if (acc > nb / 50) { hi = i; break; } }
        if (hi <= lo) hi = lo + 1;
        static const float c0[3] = { 226, 140, 0 }, c1[3] = { 255, 236, 110 };
        for (size_t k = 0; k < nn; k++) if (body[k]) { unsigned char *q = px + k * 4; float t = ((q[0] * 30 + q[1] * 59 + q[2] * 11) / 100.0f - lo) / (hi - lo); if (t < 0) t = 0; if (t > 1) t = 1;
            for (int c = 0; c < 3; c++) q[c] = (unsigned char)(c0[c] + (c1[c] - c0[c]) * t + 0.5f); }
        free(body); *w = W; *h = H; return px;
    }
    if (!strncmp(name, "*Holo:", 6)) {
        /* DKB's hand-slap sign (HandSlapMark / Large, Mt_Body: HandSlapMarkBody_Alb is white-grey with fine grooves, _Mtl
           metal, _Emm black): the game's shader gives it a rainbow foil sheen that shifts with the view (user .308, from
           the game: pink / teal). Baked here as ONE fixed sweep of soft colours across the texture, its grooves and light /
           dark kept (OUR colours and pattern - the shader isn't in the files) */
        int W = 0, H = 0; unsigned char *px = V3ReadTex(modelPath, name + 6, &W, &H); if (!px) return NULL;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            unsigned char *q = px + ((size_t)y * W + x) * 4; float L = (q[0] * 30 + q[1] * 59 + q[2] * 11) / 25500.0f;
            float hue = fmodf((x / (float)W) * 0.6f + (y / (float)H) * 0.4f + 0.85f, 1.0f) * 6, f = hue - floorf(hue), sat = 0.5f;
            float rgb[3]; int i = (int)hue % 6;
            float pp = 1 - sat, qq = 1 - sat * f, tt = 1 - sat * (1 - f);
            switch (i) { case 0: rgb[0] = 1; rgb[1] = tt; rgb[2] = pp; break; case 1: rgb[0] = qq; rgb[1] = 1; rgb[2] = pp; break; case 2: rgb[0] = pp; rgb[1] = 1; rgb[2] = tt; break;
                         case 3: rgb[0] = pp; rgb[1] = qq; rgb[2] = 1; break; case 4: rgb[0] = tt; rgb[1] = pp; rgb[2] = 1; break; default: rgb[0] = 1; rgb[1] = pp; rgb[2] = qq; }
            float v = 0.45f + 0.55f * L;
            for (int c = 0; c < 3; c++) { float o2 = rgb[c] * v * 255 + 0.5f; q[c] = (unsigned char)(o2 > 255 ? 255 : o2); }
        }
        *w = W; *h = H; return px;
    }
    if (!strncmp(name, "*Haze:", 6)) {               // a see-through solid colour: *Haze:RRGGBB^AA^w (drawn blended, last)
        unsigned c[3] = { 255, 255, 255 }, a = 0x59; sscanf(name + 6, "%2x%2x%2x^%2x", &c[0], &c[1], &c[2], &a);
        unsigned char *px = (unsigned char *)malloc(4 * 4 * 4); if (!px) return NULL;
        for (int k = 0; k < 16; k++) { px[k * 4] = (unsigned char)c[0]; px[k * 4 + 1] = (unsigned char)c[1]; px[k * 4 + 2] = (unsigned char)c[2]; px[k * 4 + 3] = (unsigned char)a; }
        *w = *h = 4; return px;
    }
    if (!strcmp(name, "*Cloud")) {               // Rainbow Road's clouds: a soft white (the view's lighting shades them)
        unsigned char *px = (unsigned char *)malloc(4 * 4 * 4); if (!px) return NULL;
        for (int k = 0; k < 16; k++) { px[k * 4] = 240; px[k * 4 + 1] = 241; px[k * 4 + 2] = 247; px[k * 4 + 3] = 255; }
        *w = *h = 4; return px;
    }
    if (!strcmp(name, "*Dark")) {                    // a material with no colour texture whose colour is black (drive_albedo_color 900)
        unsigned char *px = (unsigned char *)malloc(4 * 4 * 4); if (!px) return NULL;
        for (int i = 0; i < 16; i++) { px[i * 4] = 22; px[i * 4 + 1] = 22; px[i * 4 + 2] = 24; px[i * 4 + 3] = 255; }
        *w = *h = 4; return px;
    }
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(modelPath, roots);
    for (int r = 0; r < nr; r++) {
        wchar_t f[1200]; swprintf(f, 1200, L"%ls\\Tex\\%hs.bntx.zs", roots[r], name);
        size_t zn; unsigned char *z = VoxReadFile(f, &zn); if (!z) continue;
        size_t bn; unsigned char *b = VoxUnzstd(z, zn, &bn); free(z); if (!b) continue;
        TexFile tf; unsigned char *px = NULL;
        if (TexOpen(&tf, b, bn) && tf.n > 0) {
            char err[200]; px = TexDecode(b, bn, &tf.t[0], tf.ounce, err, sizeof err);
            if (px) { *w = tf.t[0].w; *h = tf.t[0].h; }
            TexClose(&tf);
        }
        free(b);
        if (px) return px;
    }
    return NULL;
}
// which channel of an opacity map / mask holds the cut-out: its alpha when it has one (some under 250), else red
static int V3OpcChan(const unsigned char *op, int ow, int oh) {
    for (size_t k = 0; k < (size_t)ow * oh; k++) if (op[k * 4 + 3] < 250) return 3;
    return 0;
}
// a material's colour texture as RGBA (the albedo, with the opacity map in alpha for fur cards); NULL if not found
static unsigned char *V3ReadMatTex(const wchar_t *dir, const VoxPart *p, int id, int *w, int *h, int *alpha) {
    *alpha = 0;
    unsigned char *px = V3ReadTex(dir, p->texAlb[id], w, h);
    if (px && p->texOpc[id][0]) {                  // opacity map -> alpha (fur cards)
        int ow = 0, oh = 0; unsigned char *op = V3ReadTex(dir, p->texOpc[id], &ow, &oh);
        if (op) {
            int ch = V3OpcChan(op, ow, oh);
            for (int y = 0; y < *h; y++) for (int x = 0; x < *w; x++)
                px[((size_t)y * *w + x) * 4 + 3] = op[((size_t)(y * oh / *h) * ow + (x * ow / *w)) * 4 + ch];
            free(op); *alpha = 1;
        }
    }
    return px;
}
/* a face shape for one expression of several (Rambi's Pg_EyeClose / Pg_EyeHalfClose / Pg_EyeSmile, Dixie Kong's
   Eyelid_Close / Halfopen / Anger / Sad and her PursedMouth head - user 23:31): the game shows one. Left out in the layer
   map, and in a single model's bind pose (user 00:07 - with a clip playing its visibility tracks decide) */
static int V3ExprPart(const char *mn) {
    static const char *const ex[] = { "Close", "HalfClose", "Halfopen", "Smile", "Anger", "Angry", "Sad", "Surprise", NULL };
    const char *us = strstr(mn, "__"); int L = us ? (int)(us - mn) : (int)strlen(mn);
    const char *sx = !strncmp(mn, "Pg_Eye", 6) ? mn + 6 : !strncmp(mn, "Eyelid_", 7) ? mn + 7 : NULL;
    if (sx) for (int q = 0; ex[q]; q++) if ((int)strlen(ex[q]) == L - (int)(sx - mn) && !strncmp(sx, ex[q], strlen(ex[q]))) return 1;   // (Pg_EyeL - FigureChunkyKong's eye - isn't one)
    return L == 11 && !strncmp(mn, "PursedMouth", 11);
}
static int V3ExprHid(V3 *v, int m) {   // (per part of the single model, worked out once per model)
    static const void *who = NULL; static int nm = -1; static unsigned char hid[VOX_MAXMAT]; static char mdl[128], m0[VOX_MATN];
    if (who != (const void *)v || nm != v->part.nmat || strcmp(mdl, v->part.modelName) || (nm > 0 && strcmp(m0, v->part.matName[0]))) {
        who = v; nm = v->part.nmat; snprintf(mdl, sizeof mdl, "%s", v->part.modelName); snprintf(m0, sizeof m0, "%s", nm > 0 ? v->part.matName[0] : "");
        for (int k = 0; k < VOX_MAXMAT; k++) hid[k] = k < nm && V3ExprPart(v->part.matName[k]); }
    return m >= 0 && m < VOX_MAXMAT && hid[m];
}
static void V3LoadTextures(V3 *v) {
    VoxPart *p = &v->part;
    for (int i = 0; i < VOX_MAXMAT; i++) v->partTex[i] = -1;
    for (int id = 0; id < p->nmat && id < 256; id++) {
        if (!p->texAlb[id][0]) continue;
        char key[200]; snprintf(key, sizeof key, "%s|%s%s", p->texAlb[id], p->texOpc[id], p->texClamp[id] ? "!c" : "");   // (.319: "!c" = clamped - the figures' eyes, in the single model view too)
        int k = -1;
        for (int t = 0; t < v->ntex; t++) if (!strcmp(v->tex[t].key, key)) k = t;
        if (k < 0 && v->ntex < V3_MAXTEX) {
            k = v->ntex++; snprintf(v->tex[k].key, sizeof v->tex[k].key, "%s", key);
            v->texWanted++;
            int w = 0, h = 0, al = 0; unsigned char *px = V3ReadMatTex(v->dir, p, id, &w, &h, &al);
            if (px) { v->tex[k].rgba = px; v->tex[k].w = w; v->tex[k].h = h; v->tex[k].alpha = al; v->texFound++; }
        }
        if (k >= 0 && (v->tex[k].rgba || v->tex[k].id)) v->partTex[id] = k;
    }
    // eye shine textures (added on top of the eye)
    for (int id = 0; id < VOX_MAXMAT; id++) v->partMix[id] = -1;
    for (int id = 0; id < p->nmat && id < 256; id++) {
        if (!p->texMix[id][0]) continue;
        char key[200]; snprintf(key, sizeof key, "%s|mix", p->texMix[id]);
        int k = -1; for (int t = 0; t < v->ntex; t++) if (!strcmp(v->tex[t].key, key)) k = t;
        if (k < 0 && v->ntex < V3_MAXTEX) {
            int w = 0, h = 0; unsigned char *px = V3ReadTex(v->dir, p->texMix[id], &w, &h);
            k = v->ntex++; snprintf(v->tex[k].key, sizeof v->tex[k].key, "%s", key);
            if (px) { v->tex[k].rgba = px; v->tex[k].w = w; v->tex[k].h = h; v->tex[k].alpha = 0; }
        }
        if (k >= 0 && (v->tex[k].rgba || v->tex[k].id)) v->partMix[id] = k;
    }
}
static void V3UploadTextures(V3 *v) {
    if (!v->rc) return;
    wglMakeCurrent(v->dc, v->rc);
    for (int t = 0; t < v->ntex; t++) {
        if (!v->tex[t].rgba || v->tex[t].id) continue;
        glGenTextures(1, &v->tex[t].id); glBindTexture(GL_TEXTURE_2D, v->tex[t].id);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        int mip = !strncmp(v->tex[t].key, "tera|", 5) || !strncmp(v->tex[t].key, "mdl|", 4) || !strncmp(v->tex[t].key, "water|", 6);            // ground textures repeat thousands of times: mipmaps
        if (mip) { glTexParameteri(GL_TEXTURE_2D, 0x8191 /*GL_GENERATE_MIPMAP*/, GL_TRUE); glTexParameterf(GL_TEXTURE_2D, 0x84FE /*max anisotropy*/, 8.0f); }
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, v->tex[t].w, v->tex[t].h, 0, GL_RGBA, GL_UNSIGNED_BYTE, v->tex[t].rgba);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mip ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        while (glGetError() != GL_NO_ERROR) {}                     // (anisotropy isn't on every card)
        {   size_t L = strlen(v->tex[t].key); int cl = L > 2 && !strcmp(v->tex[t].key + L - 2, "!c");   // (clamped textures: the figures' eyes)
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, cl ? 0x812F : GL_REPEAT); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, cl ? 0x812F : GL_REPEAT); }
        free(v->tex[t].rgba); v->tex[t].rgba = NULL;
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}

/* ------------------------------------------------------------------ animation files */
// names of .anim.bfres files that may animate model "base": its own, then shared ones the game uses under another
// name (DK's body moves are in PlayerAnimation, Pauline's in PaulineAnimation...)
// MKW drivers' face poses: Tex\CmnTex_Motion_<model>_FullyConnected_Mot.bntx.zs, RGBA16F, one column per face bone and
// one row per pose, 3 layers: scale (x y z), rotation (quaternion x y z w), position (x y z) - each relative to its parent
// face bone. Outfits use the base character's (Driver_MarioDesert -> Driver_Mario: the name cut at capitals).
static void V3LoadFace(V3 *v) {
    VoxPart *p = &v->part; free(v->facePose); v->facePose = NULL; v->faceRows = 0; v->faceSel = -1; v->faceFile[0] = 0;
    if (!p->vpN || !p->vpI) return;
    const wchar_t *fn = wcsrchr(v->dir, L'\\'); fn = fn ? fn + 1 : v->dir;
    char base[200]; snprintf(base, sizeof base, "%ls", fn); char *dot = strchr(base, '.'); if (dot) *dot = 0;
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
    for (int cut = 0; cut < 4 && base[0] && !v->facePose; cut++) {
        char name[200]; snprintf(name, sizeof name, "CmnTex_Motion_%s_FullyConnected_Mot", base);
        for (int r = 0; r < nr && !v->facePose; r++) {
            wchar_t f[1200]; swprintf(f, 1200, L"%ls\\Tex\\%hs.bntx.zs", roots[r], name);
            size_t zn; unsigned char *z = VoxReadFile(f, &zn); if (!z) continue;
            size_t bn; unsigned char *b = VoxUnzstd(z, zn, &bn); free(z); if (!b) continue;
            TexFile tf;
            if (TexOpen(&tf, b, bn) && tf.n > 0) {
                TexInfo t = tf.t[0];
                if (t.fmt == 0x1505 && t.w == p->vpN && t.h > 0 && t.h <= 4096 && t.layers == 3 && t.depth <= 1) {
                    uint32_t st = t.size / 3; size_t lin = (size_t)t.w * t.h * 8;
                    unsigned char *l = (unsigned char *)malloc(lin * 3 + 16); float *P = (float *)calloc((size_t)t.h * t.w * 10 + 10, sizeof(float));
                    if (l && P && t.data + t.size <= bn) {
                        for (int L = 0; L < 3; L++) {
                            if (t.tile == 0) TexUntile(b + t.data + (size_t)st * L, st, l + lin * L, t.w, t.h, 8, t.bhl, tf.ounce);
                            else memcpy(l + lin * L, b + t.data + (size_t)st * L, lin <= st ? lin : st);
                        }
                        for (int row = 0; row < t.h; row++) for (int i = 0; i < t.w; i++) {
                            float *o = P + ((size_t)row * t.w + i) * 10; const unsigned char *q;
                            q = l + ((size_t)row * t.w + i) * 8;            for (int c = 0; c < 3; c++) o[c] = BfHalf(q[c * 2] | (q[c * 2 + 1] << 8));
                            q = l + lin + ((size_t)row * t.w + i) * 8;      for (int c = 0; c < 4; c++) o[3 + c] = BfHalf(q[c * 2] | (q[c * 2 + 1] << 8));
                            q = l + lin * 2 + ((size_t)row * t.w + i) * 8;  for (int c = 0; c < 3; c++) o[7 + c] = BfHalf(q[c * 2] | (q[c * 2 + 1] << 8));
                            float ql = sqrtf(o[3] * o[3] + o[4] * o[4] + o[5] * o[5] + o[6] * o[6]);
                            if (ql > 1e-6f) for (int c = 3; c < 7; c++) o[c] /= ql; else { o[3] = o[4] = o[5] = 0; o[6] = 1; }
                        }
                        v->facePose = P; P = NULL; v->faceRows = t.h; v->faceSel = 0; snprintf(v->faceFile, sizeof v->faceFile, "%s", name);
                    }
                    free(l); free(P);
                }
                TexClose(&tf);
            }
            free(b);
        }
        size_t L = strlen(base); int i = (int)L - 1; while (i > 0 && !(base[i] >= 'A' && base[i] <= 'Z')) i--;
        if (i <= 0 || (i > 0 && base[i - 1] == '_')) break;     // (not past "Driver_")
        base[i] = 0;
    }
}
// how open each eye is in each face pose, measured: the mean height change of the vertices that mostly follow the upper
// eyelid bones (Vp_Eyelid_..._L / _R, not the lower _D_ ones), rated against that eye's widest and most-closed pose
static void V3FaceEyes(V3 *v, int *state /* rows x 2: 0 open, 1 half closed, 2 closed, -1 unknown */) {
    VoxPart *p = &v->part; for (int r = 0; r < v->faceRows * 2; r++) state[r] = -1;
    if (!p->vpI || !p->tv) return;
    float *skin = (float *)malloc((size_t)p->vpN * 48), *dy = (float *)calloc((size_t)v->faceRows * 2, sizeof(float));
    unsigned char *side = (unsigned char *)calloc(p->vpN, 1);
    if (!skin || !dy || !side) { free(skin); free(dy); free(side); return; }
    for (int i = 0; i < p->vpN; i++) {
        const char *n = p->vpName[i]; size_t L = strlen(n);
        if (strncmp(n, "Vp_Eyelid", 9) || strstr(n, "_D_") || L < 2) continue;
        if (!strcmp(n + L - 2, "_L")) side[i] = 1; else if (!strcmp(n + L - 2, "_R")) side[i] = 2;
    }
    for (int r = 0; r < v->faceRows; r++) {
        VpSkinMats(p, v->facePose + (size_t)r * p->vpN * 10, skin);
        double sum[2] = { 0, 0 }; int cnt[2] = { 0, 0 };
        for (size_t q = 0; q < p->vpNv && q < p->ntv; q++) {
            int k0 = 0; for (int k = 1; k < 4; k++) if (p->vpW[q * 4 + k] > p->vpW[q * 4 + k0]) k0 = k;
            if (p->vpW[q * 4 + k0] < 0.5f) continue;
            int sd = side[p->vpI[q * 4 + k0]]; if (!sd) continue;
            const float *P = p->tv + q * 3; float y = 0;
            for (int k = 0; k < 4; k++) {
                float w = p->vpW[q * 4 + k]; if (w <= 0) continue;
                const float *M = skin + (size_t)p->vpI[q * 4 + k] * 12;
                y += w * (M[4] * P[0] + M[5] * P[1] + M[6] * P[2] + M[7]);
            }
            sum[sd - 1] += y - P[1]; cnt[sd - 1]++;
        }
        for (int e = 0; e < 2; e++) dy[r * 2 + e] = cnt[e] ? (float)(sum[e] / cnt[e]) : 0;
    }
    for (int e = 0; e < 2; e++) {
        float lo = 1e9f, hi = -1e9f; for (int r = 0; r < v->faceRows; r++) { float d = dy[r * 2 + e]; if (d < lo) lo = d; if (d > hi) hi = d; }
        if (hi - lo < 1e-4f) continue;
        for (int r = 0; r < v->faceRows; r++) { float t = (dy[r * 2 + e] - lo) / (hi - lo); state[r * 2 + e] = t > 0.75f ? 0 : t < 0.25f ? 2 : 1; }
    }
    free(skin); free(dy); free(side);
}
static void V3FillFace(V3 *v) {
    SendMessageW(v->faceCb, CB_RESETCONTENT, 0, 0);
    SendMessageW(v->faceCb, CB_ADDSTRING, 0, (LPARAM)L"Face: as stored in the model (no face pose)");
    static const wchar_t *eye[3] = { L"open", L"half closed", L"closed" };
    int *st = (int *)malloc((size_t)v->faceRows * 2 * sizeof(int));
    if (st) V3FaceEyes(v, st);
    for (int r = 0; r < v->faceRows; r++) {
        wchar_t t[200], e[120] = L"";
        if (st && st[r * 2] >= 0 && st[r * 2 + 1] >= 0) {
            int l = st[r * 2], rr = st[r * 2 + 1];
            if (l == rr) swprintf(e, 120, L", eyes %ls", eye[l]);
            else swprintf(e, 120, L", left eye %ls, right %ls", eye[l], eye[rr]);    // (the character's left and right)
        }
        if (v->faceRows % 3 == 0) swprintf(t, 200, L"Face pose %d: set %d%ls%ls", r, r / 3 + 1, e, r == 0 ? L" (default)" : L"");
        else swprintf(t, 200, L"Face pose %d%ls%ls", r, e, r == 0 ? L" (default)" : L"");
        SendMessageW(v->faceCb, CB_ADDSTRING, 0, (LPARAM)t);
    }
    free(st);
    SendMessageW(v->faceCb, CB_SETCURSEL, v->faceSel + 1, 0);
}
#define V3AN_MAX 24
static int V3AnimNames(const wchar_t *base, wchar_t out[V3AN_MAX][300]) {
    int n = 0;
    #define V3ADD(...) do { if (n < V3AN_MAX) { swprintf(out[n], 300, __VA_ARGS__); int dup = 0; for (int q = 0; q < n; q++) if (!_wcsicmp(out[q], out[n])) dup = 1; if (!dup && out[n][0]) n++; } } while (0)
    V3ADD(L"%ls", base);
    if (!wcsncmp(base, L"DonkeyKong", 10) || !wcsncmp(base, L"FigureDonkeyKong", 16)) {
        if (wcsstr(base, L"Head")) V3ADD(L"PlayerHeadAnimation");
        else if (wcsstr(base, L"Tie")) V3ADD(L"PlayerTieAnimation");
        else if (!wcsstr(base, L"Helmet") && !wcsstr(base, L"Rock")) {
            V3ADD(L"PlayerAnimation");
            V3ADD(L"DonkeyKongAnimation"); V3ADD(L"DonkeyKong");   // DK's colour clips (fur, pants), also for DonkeyKongNaked
        }
    }
    // MKW drivers: Driver_X's own file has only eye clips; the moves are in DriverA_X_Common (character select,
    // waiting, race intro) and one file per vehicle class (_Kart, _SBike, _MBike, _LBike). Outfits have their own
    // vehicle files but no Common, and many outfits (MarioCasual...) have none: each is taken from the longest
    // name that has it, cutting the name at capitals (KoopaJrRiders -> KoopaJr -> Koopa). The loader keeps the first
    // file found per ending.
    if (!wcsncmp(base, L"Driver_", 7) && base[7]) {
        static const wchar_t *cls[5] = { L"Kart", L"Common", L"SBike", L"MBike", L"LBike" };
        wchar_t w[300]; swprintf(w, 300, L"%ls", base + 7);
        for (int cut = 0; cut < 4 && w[0]; cut++) {
            for (int c = 0; c < 5; c++) V3ADD(L"DriverA_%ls_%ls", w, cls[c]);
            int i = (int)wcslen(w) - 1; while (i > 0 && !(w[i] >= L'A' && w[i] <= L'Z')) i--;
            if (i <= 0) break;
            w[i] = 0;
        }
        return n;
    }
    V3ADD(L"%lsAnimation", base);
    { wchar_t w[300]; int i = 1; swprintf(w, 300, L"%ls", base); while (w[i] && !(w[i] >= L'A' && w[i] <= L'Z')) i++;   // first word: MonkeyMiner -> Monkey
      if (w[i]) { w[i] = 0; V3ADD(L"%lsAnimation", w); V3ADD(L"%ls", w); } }
    #undef V3ADD
    return n;
}

// a model file X.X.bfres.zs beside this one or in another romfs folder's Model
static int V3FindModel(V3 *v, const wchar_t *name, wchar_t *out) {
    swprintf(out, 1024, L"%ls", v->dir);
    wchar_t *slash = wcsrchr(out, L'\\'); if (slash) swprintf(slash + 1, 1024 - (slash + 1 - out), L"%ls.%ls.bfres.zs", name, name);
    if (GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES) return 1;
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
    for (int r = 0; r < nr; r++) { swprintf(out, 1024, L"%ls\\Model\\%ls.%ls.bfres.zs", roots[r], name, name); if (GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES) return 1; }
    return 0;
}
// an animation file for an attached model, shared between attachments (all 13 ties use PlayerTieAnimation)
static int V3AttAnimFile(V3 *v, const wchar_t *path) {
    for (int i = 0; i < v->nAttFile; i++) if (!_wcsicmp(v->attFilePath[i], path)) return v->attFile[i].count ? i : -1;
    if (v->nAttFile >= 8) return -1;
    int i = v->nAttFile;
    if (!BfAnimFileOpen(&v->attFile[i], path)) memset(&v->attFile[i], 0, sizeof v->attFile[i]);
    swprintf(v->attFilePath[i], 1024, L"%ls", path); v->nAttFile++;
    return v->attFile[i].count ? i : -1;
}
// colour clips in an animation file: listed, and the file kept open (a copy) for when one is picked
static void V3ColScan(V3 *v, const BfAnimFile *f, const wchar_t *path) {
    if (v->ncolF >= 4) return;
    int fi = -1;
    for (int i = 0; i < f->count && v->ncol < 400; i++) {
        BfColAnim a; if (!BfColAnimLoad(f, i, &v->part, &a)) continue;
        if (fi < 0) { fi = v->ncolF; if (!BfAnimFileOpen(&v->colF[fi], path)) { BfColAnimFree(&a); return; } v->ncolF++; }
        struct V3Col *c = &v->col[v->ncol++]; snprintf(c->name, sizeof c->name, "%s", a.name); c->f = (short)fi; c->i = (short)i; c->animated = (char)a.animated;
        BfColAnimFree(&a);
    }
}
static void V3RequestBuild(V3 *v);
static void V3ColReset(V3 *v) {
    for (int m = 0; m < 256; m++) { v->lookTint[m][0] = v->lookTint[m][1] = v->lookTint[m][2] = 1; v->lookEmis[m][0] = v->lookEmis[m][1] = v->lookEmis[m][2] = 0; }
    for (int m = 0; m < v->part.nmat && m < 256; m++) if (v->colChanged[m]) { v->partTex[m] = v->origTex[m]; snprintf(v->part.texAlb[m], sizeof v->part.texAlb[m], "%s", v->origAlb[m]); v->colChanged[m] = 0; }
    v->origSaved = 0;
    if (v->fxOn) { BfColAnimFree(&v->fx); v->fxOn = 0; KillTimer(v->wnd, V3_TIMER_FX); }
    if (v->patOn) { free(v->patOn); free(v->patRGB); v->patOn = v->patRGB = NULL; memset(v->partPat, 0, sizeof v->partPat); V3RequestBuild(v); }
    for (int m = 0; m < VOX_MAXMAT; m++) v->patTex[m] = -1;
}
static int V3TexFor(V3 *v, const char *name);
static int V3TexForPart(V3 *v, int m, const char *albedo);
static int V3LumTexFor(V3 *v, int m, const char *albedo);
static unsigned char *V3ReadMatTex(const wchar_t *dir, const VoxPart *p, int id, int *w, int *h, int *alpha);
static unsigned char *V3ReadTex(const wchar_t *modelPath, const char *name, int *w, int *h);
// a grey copy of a fur texture (brightness only, average about 0.8), keeping its opacity: the pattern colour is
// drawn through it so the strands keep their light and dark
static int V3LumTexFor(V3 *v, int m, const char *albedo) {
    const char *opc = m < v->part.nmat ? v->part.texOpc[m] : "";
    char key[200]; snprintf(key, sizeof key, "lum|%s|%s", albedo, opc);
    for (int t = 0; t < v->ntex; t++) if (!strcmp(v->tex[t].key, key)) return v->tex[t].rgba || v->tex[t].id ? t : -1;
    if (v->ntex >= V3_MAXTEX) return -1;
    VoxPart *tmp = (VoxPart *)calloc(1, sizeof(VoxPart)); if (!tmp) return -1;
    snprintf(tmp->texAlb[0], sizeof tmp->texAlb[0], "%s", albedo); snprintf(tmp->texOpc[0], sizeof tmp->texOpc[0], "%s", opc);
    int w = 0, h = 0, alpha = 0; unsigned char *px = V3ReadMatTex(v->dir, tmp, 0, &w, &h, &alpha); free(tmp);
    int k = v->ntex++; snprintf(v->tex[k].key, sizeof v->tex[k].key, "%s", key);
    if (!px) return -1;
    size_t cnt = (size_t)w * h; double sum = 0;
    for (size_t i = 0; i < cnt; i++) sum += 0.299 * px[i * 4] + 0.587 * px[i * 4 + 1] + 0.114 * px[i * 4 + 2];
    double mean = cnt ? sum / cnt : 128; if (mean < 4) mean = 4;
    for (size_t i = 0; i < cnt; i++) {
        double l = (0.299 * px[i * 4] + 0.587 * px[i * 4 + 1] + 0.114 * px[i * 4 + 2]) / mean * 0.8 * 255; if (l > 255) l = 255;
        px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = (unsigned char)l; if (!alpha) px[i * 4 + 3] = 255;
    }
    v->tex[k].rgba = px; v->tex[k].w = w; v->tex[k].h = h; v->tex[k].alpha = 1;
    V3UploadTextures(v);
    return k;
}
/* the pattern of a gradient fur on part m: the mask projected from the front onto each vertex (bind pose), giving
   each vertex a colour multiplier. The game blends per pixel in its shader; here the pattern colour is matched to
   the fur texture's brightness and given per vertex, which suits the dense fur cards. */
static int V3ApplyPattern(V3 *v, const BfColTrack *T) {
    int m = T->part; VoxPart *p = &v->part; if (m >= 256 || !p->tv || !p->ti) return 0;
    int mw = 0, mh = 0; unsigned char *mask = V3ReadTex(v->dir, T->mask, &mw, &mh); if (!mask) return 0;
    int lt = V3LumTexFor(v, m, T->albedo[0] ? T->albedo : p->texAlb[m]); if (lt < 0) { free(mask); return 0; }
    if (!v->patOn) { v->patOn = (unsigned char *)calloc(p->ntv, 1); v->patRGB = (unsigned char *)calloc(p->ntv, 4); if (!v->patOn || !v->patRGB) { free(mask); return 0; } }
    // the pattern colour, on the same scale as the fur colours (0.25 = the neutral strength these clips use)
    float pc[3]; for (int c = 0; c < 3; c++) { float x = T->pCol[c] / 0.25f; pc[c] = powf(x > 0 ? (x > 1 ? 1 : x) : 0, 1 / 2.2f); }
    float a = T->pCol[3] > 1 ? 1 : T->pCol[3];
    for (size_t t = 0; t < p->nti; t++) {
        if (p->tmat[t] != m) continue;
        for (int k = 0; k < 3; k++) {
            uint32_t i = p->ti[t * 3 + k]; if (i >= p->ntv) continue;
            float x = p->tv[i * 3], y = p->tv[i * 3 + 1];
            float mu = (x - T->pOff[0]) / T->pScale[0] + 0.5f, mv = 1 - ((y - T->pOff[1]) / T->pScale[1] + 0.5f);
            mu = mu < 0 ? 0 : mu > 1 ? 1 : mu; mv = mv < 0 ? 0 : mv > 1 ? 1 : mv;
            float fx = mu * (mw - 1), fy = mv * (mh - 1); int x0 = (int)fx, y0 = (int)fy, x1 = x0 + 1 < mw ? x0 + 1 : x0, y1 = y0 + 1 < mh ? y0 + 1 : y0;
            float tx = fx - x0, ty = fy - y0;
            float w = ((mask[((size_t)y0 * mw + x0) * 4] * (1 - tx) + mask[((size_t)y0 * mw + x1) * 4] * tx) * (1 - ty) +
                       (mask[((size_t)y1 * mw + x0) * 4] * (1 - tx) + mask[((size_t)y1 * mw + x1) * 4] * tx) * ty) / 255.f * a;
            for (int c = 0; c < 3; c++) v->patRGB[i * 4 + c] = (unsigned char)(pc[c] * 255 + 0.5f);
            v->patRGB[i * 4 + 3] = (unsigned char)(w < 0 ? 0 : w > 1 ? 255 : w * 255 + 0.5f);
            v->patOn[i] = 1;
        }
    }
    free(mask); v->partPat[m] = 1; v->patTex[m] = lt;
    return 1;
}
static void V3ClearPattern(V3 *v, int m) {
    if (!v->patOn || m >= VOX_MAXMAT || !v->partPat[m]) return;
    for (size_t t = 0; t < v->part.nti; t++) if (v->part.tmat[t] == m) for (int k = 0; k < 3; k++) { uint32_t i = v->part.ti[t * 3 + k]; if (i < v->part.ntv) v->patOn[i] = 0; }
    v->partPat[m] = 0;
}
// pick colour clip k (0 = as modelled): a still one is layered onto the parts it names; an animated one plays on a loop
static void V3PickColour(V3 *v, int k) {
    if (k <= 0 || k > v->ncol) { V3ColReset(v); InvalidateRect(v->gl, NULL, FALSE); return; }
    struct V3Col *c = &v->col[k - 1];
    BfColAnim a; if (!BfColAnimLoad(&v->colF[c->f], c->i, &v->part, &a)) return;
    v->origSaved = 1;                                    // (colours are now drawn per part)
    if (a.animated) {
        if (v->fxOn) BfColAnimFree(&v->fx);
        v->fx = a; v->fxOn = 1; v->fxT0 = GetTickCount(); SetTimer(v->wnd, V3_TIMER_FX, 16, NULL);
    } else {
        int rebuild = 0;
        for (int t = 0; t < a.n; t++) {
            const BfColTrack *T = &a.t[t]; int m = T->part; if (m >= 256) continue;
            if (v->partPat[m]) { V3ClearPattern(v, m); rebuild = 1; }
            if (T->hasPat && V3ApplyPattern(v, T)) rebuild = 1;
            if (T->albedo[0]) {
                int tx = V3TexForPart(v, m, T->albedo);
                if (tx >= 0) {
                    if (!v->colChanged[m]) { v->origTex[m] = v->partTex[m]; snprintf(v->origAlb[m], 128, "%s", v->part.texAlb[m]); v->colChanged[m] = 1; }
                    v->partTex[m] = tx; snprintf(v->part.texAlb[m], sizeof v->part.texAlb[m], "%s", T->albedo);
                }
            }
            // basecolor_const: these clips use 0.25 as normal strength (Leaf-Green, 0.25, is as bright in the game as the
            // natural fur, 1.0); Cloud-White 0.4 is brighter, Sesame 0.1 darker
            int allOne = T->has[0] && T->v[0][0] == 1 && T->v[0][1] == 1 && T->v[0][2] == 1;
            for (int ch = 0; ch < 3; ch++) { v->lookTint[m][ch] = T->has[0] && !allOne ? T->v[0][ch] / 0.25f : 1; v->lookEmis[m][ch] = (T->has[1] ? T->v[1][ch] : 0) + (T->has[2] ? T->v[2][ch] : 0); }
        }
        BfColAnimFree(&a);
        if (rebuild) V3RequestBuild(v);                  // the pattern goes into the vertex colours
    }
    InvalidateRect(v->gl, NULL, FALSE);
}
// a part's colour multiplier and glow for drawing (the game's values are linear and can exceed 1: brighter than
// white goes into the glow)
static void V3PartColour(V3 *v, int m, float fxFrame, float tint[3], float em[3]) {
    float base[3] = { 1, 1, 1 }, glow[3] = { 0, 0, 0 };
    if (m < 256) for (int ch = 0; ch < 3; ch++) { base[ch] = v->lookTint[m][ch]; glow[ch] = v->lookEmis[m][ch]; }
    if (v->fxOn) for (int t = 0; t < v->fx.n; t++) if (v->fx.t[t].part == m) {
        float o[3][3]; BfColAt(&v->fx, &v->fx.t[t], fxFrame, o);
        for (int ch = 0; ch < 3; ch++) { if (v->fx.t[t].has[0]) base[ch] *= o[0][ch]; glow[ch] += o[1][ch] + o[2][ch]; }
    }
    for (int ch = 0; ch < 3; ch++) {
        float d = powf(base[ch] > 0 ? base[ch] : 0, 1 / 2.2f), g = powf(glow[ch] > 0 ? glow[ch] : 0, 1 / 2.2f);
        tint[ch] = d > 1 ? 1 : d; g += d > 1 ? (d - 1) * 0.3f : 0; em[ch] = g > 1 ? 1 : g;
    }
}
static void V3FillColours(V3 *v) {
    SendMessageW(v->colCb, CB_RESETCONTENT, 0, 0);
    {   wchar_t t0[300]; swprintf(t0, 300, L"Colours: as modelled%ls%hs%ls", v->colNameErr[0] ? L"   (no fur names: " : L"", v->colNameErr, v->colNameErr[0] ? L")" : L"");
        SendMessageW(v->colCb, CB_ADDSTRING, 0, (LPARAM)t0); }
    for (int i = 0; i < v->ncol; i++) {
        wchar_t t[200]; swprintf(t, 200, L"%hs%ls%ls%ls", v->col[i].name, v->col[i].title[0] ? L" \x2013 " : L"", v->col[i].title, v->col[i].animated ? L"  (animated)" : L"");
        if (!strncmp(v->col[i].name, "FurMaxColor", 11) && v->col[i].title[0]) wcscat(t, L" (full adrenaline)");
        SendMessageW(v->colCb, CB_ADDSTRING, 0, (LPARAM)t);
    }
    SendMessageW(v->colCb, CB_SETCURSEL, 0, 0);
}

static int V3AnimNames(const wchar_t *base, wchar_t out[V3AN_MAX][300]);
// load model 'name' and join it to the bone 'bone'; returns the new attachment's index or -1
static int V3AttachOne(V3 *v, const wchar_t *name, int bone, const char *label, int shown, const char extraAnim[2][64], int nExtra, const float *fix) {
    wchar_t path[1024];
    if (bone < 0 || v->nAtt >= 16 || !V3FindModel(v, name, path)) return -1;
    VoxPart *sub = (VoxPart *)calloc(1, sizeof(VoxPart)); if (!sub) return -1;     // (too big for the stack)
    if (!VoxLoadBfres(sub, path)) { VoxFreePart(sub); free(sub); return -1; }
    float Tb[12]; int partLo = 0, lo = VoxAttachModel(&v->part, sub, bone, label, &partLo, Tb, fix);
    VoxFreePart(sub); free(sub);
    if (lo < 0) return -1;
    int a = v->nAtt++;
    v->att[a].lo = lo; v->att[a].hi = v->part.skN; v->att[a].partLo = partLo; v->att[a].partHi = v->part.nmat;
    v->att[a].defShown = shown; snprintf(v->att[a].name, 64, "%ls", name); memcpy(v->att[a].Tb, Tb, 48);
    if (!shown) for (int m = partLo; m < v->part.nmat; m++) v->part.startHidden[m] = 1;
    // its animations: the ones its actor names (ModelParam AnimArc3), then the same discovery as for a model on its
    // own (DonkeyKongHead -> PlayerHeadAnimation...)
    wchar_t names[2 + V3AN_MAX][300]; int nn = 0;
    for (int e = 0; e < nExtra && nn < 2; e++) swprintf(names[nn++], 300, L"%hs", extraAnim[e]);
    // parts from an actor pack: only their own banks (<name>.anim, <name>Animation). The first-word guess would
    // give PaulineHair the body's PaulineAnimation, whose Root / Skl_Root moves flung the hair off her head.
    if (fix) { swprintf(names[nn++], 300, L"%ls", name); swprintf(names[nn++], 300, L"%lsAnimation", name); }
    else nn += V3AnimNames(name, (wchar_t (*)[300])names[nn]);
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
    for (int k = 0; k < nn && v->att[a].nfi < 4; k++) {
        wchar_t ap[1024]; swprintf(ap, 1024, L"%ls", v->dir);
        wchar_t *slash = wcsrchr(ap, L'\\'); if (slash) swprintf(slash + 1, 1024 - (slash + 1 - ap), L"%ls.anim.bfres.zs", names[k]);
        int found = GetFileAttributesW(ap) != INVALID_FILE_ATTRIBUTES;
        for (int r = 0; r < nr && !found; r++) { swprintf(ap, 1024, L"%ls\\Model\\%ls.anim.bfres.zs", roots[r], names[k]); found = GetFileAttributesW(ap) != INVALID_FILE_ATTRIBUTES; }
        if (!found) continue;
        int fi = V3AttAnimFile(v, ap), dup = 0;
        for (int q = 0; q < v->att[a].nfi; q++) if (v->att[a].fi[q] == fi) dup = 1;
        if (fi >= 0 && !dup) v->att[a].fi[v->att[a].nfi++] = fi;
    }
    return a;
}

/* Actor packs (Pack\Actor\X.pack.zs) say how the game puts a character together: SubActorParam's CreatorList names
   each sub-actor (ArchiveName) and the bone it is fixed to (FixInfo.JointName); the sub-actor's own ModelParam gives
   its model (ModelArcName) and animation banks (AnimArc3). Pauline: body -> PaulineHead on NeckPoint -> PaulineHair
   on the head's Head bone. */
typedef struct { unsigned char *sarc; size_t n; } V3Pack;
static int V3OpenPack(V3 *v, const char *actor, V3Pack *pk) {
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
    pk->sarc = NULL; pk->n = 0;
    for (int r = 0; r < nr && !pk->sarc; r++) {           // the file's own romfs, then the updates, then base, then DLCs (.298: this went
                                                          //  backwards - base before the update, and now the DLCs first)
        wchar_t p[1200]; swprintf(p, 1200, L"%ls\\Pack\\Actor\\%hs.pack.zs", roots[r], actor);
        size_t n; unsigned char *b = ArcReadAll(p, &n); if (!b) continue;
        pk->sarc = ArcUnzstd(b, n, &pk->n);
        if (pk->sarc && (pk->n < 4 || memcmp(pk->sarc, "SARC", 4))) { free(pk->sarc); pk->sarc = NULL; }
    }
    return pk->sarc != NULL;
}
typedef struct { const char *suffix; unsigned char *out; size_t n; } V3PackFind_;
static int V3PackFindCb_(const char *name, const unsigned char *d, size_t n, void *u) {
    V3PackFind_ *f = (V3PackFind_ *)u; size_t ln = strlen(name), ls = strlen(f->suffix);
    if (ln < ls || strcmp(name + ln - ls, f->suffix)) return 0;
    f->out = (unsigned char *)malloc(n + 1); if (f->out) { memcpy(f->out, d, n); f->n = n; }
    return 1;
}
static unsigned char *V3PackMember(V3Pack *pk, const char *suffix, size_t *n) {
    V3PackFind_ f = { suffix, NULL, 0 }; ArcSarcEach(pk->sarc, pk->n, V3PackFindCb_, &f); *n = f.n; return f.out;
}
// an actor's model name and up to 2 animation bank names (from "Work/ActorData/Model/Npc/PaulineAnimation/workspace...")
static void V3ActorModel(V3 *v, const char *actor, char model[64], char anim[2][64], int *nAnim) {
    snprintf(model, 64, "%s", actor); *nAnim = 0;
    V3Pack pk; if (!V3OpenPack(v, actor, &pk)) return;
    size_t n; unsigned char *b = V3PackMember(&pk, "__Actor__ModelParam.bgyml", &n);
    if (b) {
        Byml y; BymlNode root = BymlOpen(&y, b, n);
        const char *m = BymlStr(&y, BymlGet(&y, root, "ModelArcName")); if (m && *m) snprintf(model, 64, "%s", m);
        BymlNode arr = BymlGet(&y, root, "AnimArc3");
        for (int i = 0; i < BymlCount(&y, arr) && *nAnim < 2; i++) {
            const char *ap = BymlStr(&y, BymlGet(&y, BymlAt(&y, arr, i), "ArchivePath")); if (!ap) continue;
            const char *e = strstr(ap, "/workspace"); if (!e) continue;
            const char *s0 = e; while (s0 > ap && s0[-1] != '/') s0--;
            if (e - s0 > 0 && e - s0 < 64) { memcpy(anim[*nAnim], s0, e - s0); anim[*nAnim][e - s0] = 0; (*nAnim)++; }
        }
        free(b);
    }
    free(pk.sarc);
}
// returns -1 if the model has no actor pack (then the old name rules are used), else the number of models joined
static int V3AttachSubActors(V3 *v, const char *actor) {
    struct { char actor[64]; int parent; } q[16]; int nq = 0, done = 0;
    V3Pack pk0; if (!V3OpenPack(v, actor, &pk0)) return -1; free(pk0.sarc);
    snprintf(q[nq].actor, 64, "%s", actor); q[nq].parent = -1; nq++;
    for (int qi = 0; qi < nq; qi++) {
        V3Pack pk; if (!V3OpenPack(v, q[qi].actor, &pk)) continue;
        size_t n; unsigned char *b = V3PackMember(&pk, "SubActorParam.bgyml", &n);
        free(pk.sarc);
        if (!b) continue;
        Byml y; BymlNode root = BymlOpen(&y, b, n), list = BymlGet(&y, root, "CreatorList");
        for (int i = 0; i < BymlCount(&y, list) && v->nAtt < 16; i++) {
            BymlNode c = BymlAt(&y, list, i), fix = BymlGet(&y, c, "FixInfo");
            const char *arc = BymlStr(&y, BymlGet(&y, c, "ArchiveName")), *joint = BymlStr(&y, BymlGet(&y, fix, "JointName"));
            if (!arc || !*arc || !joint || !*joint) continue;
            // the joint is looked up on the parent's own model (the head's Head bone, not the body's)
            int lo = 0, hi = v->bodyN, bone = -1;
            if (q[qi].parent >= 0) { lo = v->att[q[qi].parent].lo; hi = v->att[q[qi].parent].hi; }
            for (int k = lo; k < hi && k < v->part.skN; k++) if (!strcmp(v->part.skName[k], joint)) { bone = k; break; }
            if (bone < 0) continue;
            char model[64], anim[2][64]; int na; V3ActorModel(v, arc, model, anim, &na);
            const char *lab = arc; size_t al = strlen(actor); if (!strncmp(arc, actor, al) && arc[al]) lab = arc + al;   // "Head", "Hair"
            char label[40]; snprintf(label, sizeof label, "%s", lab);
            wchar_t wm[300]; swprintf(wm, 300, L"%hs", model);
            // placed as the game does: the joint times LocalRotate (degrees) and LocalTrans
            BymlNode lr = BymlGet(&y, fix, "LocalRotate"), lt = BymlGet(&y, fix, "LocalTrans");
            float fx[6] = { BymlFloat(BymlGet(&y, lr, "X"), 0), BymlFloat(BymlGet(&y, lr, "Y"), 0), BymlFloat(BymlGet(&y, lr, "Z"), 0),
                            BymlFloat(BymlGet(&y, lt, "X"), 0), BymlFloat(BymlGet(&y, lt, "Y"), 0), BymlFloat(BymlGet(&y, lt, "Z"), 0) };
            int a = V3AttachOne(v, wm, bone, label, BymlBool(BymlGet(&y, c, "IsAlive"), 1), (const char (*)[64])anim, na, fx);
            if (a < 0) continue;
            done++;
            if (nq < 16) { snprintf(q[nq].actor, 64, "%s", arc); q[nq].parent = a; nq++; }
        }
        free(b);
    }
    return done;
}

// the fur names players see ("Fractone Gradient Fur"): Glossary/Cloth.msbt in the newest English message archive.
// FurColorNN / FurMaxColorNN = Player_Color_NN_A
// every member of a message archive whose name ends in Cloth.msbt (Glossary/Cloth.msbt holds the names; an NPC's
// NpcMsg/.../Cloth.msbt is something else): copies, Glossary first
typedef struct { char name[128]; unsigned char *d; size_t n; } V3MsgPick;
typedef struct { V3MsgPick p[8]; int n; } V3MsgPicks;
static int V3ClothCb_(const char *name, const unsigned char *d, size_t n, void *u) {
    V3MsgPicks *q = (V3MsgPicks *)u; size_t ln = strlen(name);
    if (ln < 10 || strcmp(name + ln - 10, "Cloth.msbt") || q->n >= 8) return 0;
    V3MsgPick *k = &q->p[q->n]; k->d = (unsigned char *)malloc(n + 1); if (!k->d) return 0;
    memcpy(k->d, d, n); k->n = n; snprintf(k->name, sizeof k->name, "%s", name);
    if (strstr(name, "Glossary") && q->n) { V3MsgPick t = q->p[0]; q->p[0] = *k; *k = t; }
    q->n++; return 0;
}
// does message label lab name fur colour num? "Player_Color_32_A", or another spelling with "Color" and the number
static int V3FurLabel(const char *lab, int num) {
    const char *c = strstr(lab, "Color"); if (!c) return 0;
    for (const char *q = c + 5; *q; q++) if (*q >= '0' && *q <= '9') { return atoi(q) == num && (q == lab || q[-1] < '0' || q[-1] > '9'); }
    return 0;
}
static void V3ColourNames(V3 *v) {
    // every English archive (USen, EUen, AUen) in every romfs root, newest first: the base game's Cloth.msbt has
    // older labels, the update's has Player_Color_NN_A
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
    static const wchar_t *langs[3] = { L"USen", L"EUen", L"AUen" };
    struct { wchar_t path[1200]; int ver, lang; } arc[24]; int na = 0;
    for (int r = 0; r < nr; r++) for (int l = 0; l < 3; l++) {
        wchar_t pat[1200]; swprintf(pat, 1200, L"%ls\\Mals\\%ls.Product.*.sarc.zs", roots[r], langs[l]);
        WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd); if (h == INVALID_HANDLE_VALUE) continue;
        do { if (na < 24) { const wchar_t *pv = wcsstr(fd.cFileName, L".Product."); arc[na].ver = pv ? _wtoi(pv + 9) : 0; arc[na].lang = l;
                            swprintf(arc[na].path, 1200, L"%ls\\Mals\\%ls", roots[r], fd.cFileName); na++; } } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!na) { snprintf(v->colNameErr, sizeof v->colNameErr, "no English .Product.*.sarc.zs in romfs\\Mals"); return; }
    for (int a = 0; a < na; a++) for (int b2 = a + 1; b2 < na; b2++)               // best first: language, then newest
        if (arc[b2].lang < arc[a].lang || (arc[b2].lang == arc[a].lang && arc[b2].ver > arc[a].ver)) { char t[sizeof arc[0]]; memcpy(t, &arc[a], sizeof t); memcpy(&arc[a], &arc[b2], sizeof t); memcpy(&arc[b2], t, sizeof t); }
    int found = 0; char seen[160] = "";
    for (int a = 0; a < na && !found; a++) {
        size_t n; unsigned char *b = ArcReadAll(arc[a].path, &n); if (!b) continue;
        size_t sn; unsigned char *sarc = ArcUnzstd(b, n, &sn); if (!sarc) continue;
        V3MsgPicks q; memset(&q, 0, sizeof q); ArcSarcEach(sarc, sn, V3ClothCb_, &q); free(sarc);
        for (int c = 0; c < q.n; c++) {
            Msbt m; if (!MsbtParse(&m, q.p[c].d, q.p[c].n)) continue;
            int here = 0;
            for (int i = 0; i < v->ncol; i++) {
                int num; const char *nm = v->col[i].name;
                if (sscanf(nm, "FurColor%d", &num) != 1 && sscanf(nm, "FurMaxColor%d", &num) != 1) continue;
                int pick = -1;
                for (int e = 0; e < m.n; e++) if (m.e[e].label && m.e[e].b && V3FurLabel(m.e[e].label, num)) {
                    if (pick < 0) pick = e;
                    const char *L = m.e[e].label; size_t ll = strlen(L); if (ll > 2 && !strcmp(L + ll - 2, "_A")) { pick = e; break; }   // the name (_B / _C are descriptions)
                }
                if (pick < 0) continue;
                int at = 0; const unsigned char *u = m.e[pick].b;
                for (int k = 0; k + 1 < m.e[pick].nb && at < 63; ) {       // the text, without tags
                    unsigned ch = u[k] | (u[k + 1] << 8);
                    if (ch == 0x0E && k + 8 <= m.e[pick].nb) { k += 8 + (u[k + 6] | (u[k + 7] << 8)); continue; }
                    if (ch == 0x0F && k + 6 <= m.e[pick].nb) { k += 6; continue; }
                    if (ch == 0 || ch == '\n') break;
                    v->col[i].title[at++] = (wchar_t)ch; k += 2;
                }
                v->col[i].title[at] = 0; here++;
            }
            if (!here && strlen(seen) < 100) { size_t l = strlen(seen); snprintf(seen + l, sizeof seen - l, "%s%s (%d labels)", l ? ", " : "", q.p[c].name, m.n); }
            found += here;
            MsbtFree(&m);
            if (here) break;
        }
        for (int c = 0; c < q.n; c++) free(q.p[c].d);
    }
    if (found) v->colNameErr[0] = 0;
    else snprintf(v->colNameErr, sizeof v->colNameErr, "%s", seen[0] ? seen : "no Cloth.msbt in the English archives");
}
// the model's helper bones: Phive\HelperBone.alsarc.zs\<name>.bphhb (DonkeyKongNaked uses DonkeyKong's)
static void V3LoadHelperBones(V3 *v, const char *base) {
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
    char names[2][64]; int nn = 0; snprintf(names[nn++], 64, "%s.bphhb", base);
    if (!strncmp(base, "DonkeyKong", 10) && strcmp(base, "DonkeyKong")) snprintf(names[nn++], 64, "DonkeyKong.bphhb");
    for (int r = 0; r < nr; r++) {                         // (own, updates, base, DLCs - .298)
        wchar_t pth[1200]; swprintf(pth, 1200, L"%ls\\Phive\\HelperBone.alsarc.zs", roots[r]);
        size_t n; unsigned char *b = ArcReadAll(pth, &n); if (!b) continue;
        size_t sn; unsigned char *sarc = ArcUnzstd(b, n, &sn); if (!sarc) continue;
        for (int k = 0; k < nn; k++) {
            size_t mn; unsigned char *m = ArcSarcMember(sarc, sn, names[k], &mn);
            if (!m) continue;
            HelperBones h; if (HbParse(&h, m, mn) && HbBind(&h, &v->part) > 0) { v->hb = h; snprintf(v->hbFile, sizeof v->hbFile, "%s", names[k]); free(m); free(sarc); return; }
            HbFree(&h); free(m);
        }
        free(sarc);
    }
}

// DK (and the Bananza forms) are put together from several models: the body, a head on the body's NeckPoint bone and
// a tie on TiePoint. Load them and join them to the body; all ties are added, only the first is shown.
static void V3AttachParts(V3 *v) {
    const wchar_t *fn = wcsrchr(v->dir, L'\\'); fn = fn ? fn + 1 : v->dir;
    wchar_t base[300]; swprintf(base, 300, L"%ls", fn); wchar_t *dot = wcschr(base, L'.'); if (dot) *dot = 0;
    if (wcsstr(base, L"Head") || wcsstr(base, L"Tie") || wcsstr(base, L"Helmet")) return;
    if (wcsncmp(base, L"DonkeyKong", 10)) {            // other characters: as their actor packs say, if found
        char ab[300]; snprintf(ab, sizeof ab, "%ls", base);
        if (V3AttachSubActors(v, ab) >= 0) { v->attOn = v->nAtt > 0; return; }
    }
    struct { wchar_t name[300]; const char *bone, *label; int shown; } want[20]; int nw = 0;
    wchar_t path[1024];
    swprintf(want[nw].name, 300, L"%lsHead", base);
    if (!V3FindModel(v, want[nw].name, path) && !wcsncmp(base, L"DonkeyKong", 10)) swprintf(want[nw].name, 300, L"DonkeyKongHead");
    want[nw].bone = "NeckPoint"; want[nw].label = "Head"; want[nw].shown = 1; nw++;
    if (!wcscmp(base, L"DonkeyKong"))
        for (int t = 0; t <= 15 && nw < 20; t++) { swprintf(want[nw].name, 300, L"DonkeyKongTie%02d", t); want[nw].bone = "TiePoint"; want[nw].label = NULL; want[nw].shown = t == 0; nw++; }
    for (int w = 0; w < nw && v->nAtt < 16; w++) {
        char label[40]; if (want[w].label) snprintf(label, sizeof label, "%s", want[w].label); else snprintf(label, sizeof label, "%ls", want[w].name + 10);  // "Tie03"
        V3AttachOne(v, want[w].name, BfBoneIndex(&v->part, want[w].bone), label, want[w].shown, NULL, 0, NULL);
    }
    v->attOn = v->nAtt > 0;
    // the body has two neck bands under the tie knot: Tie (coloured to match the tie) and Tie_09 (grey, for tie 09
    // only). With Tie00 shown, start with Tie_09's band hidden.
    if (v->nAtt) for (int m = 0; m < v->part.nmat; m++) if (!strncmp(v->part.matName[m], "Tie_09__", 8)) v->part.startHidden[m] = 1;
}


/* DK's neck band (body part Tie__Mt_Tie) is coloured to match the tie: the game swaps its colour texture to
   DonkeyKongTie_Alb.<tie number>. Tie 09 uses the body's own Tie_09 band instead; ties whose texture is a 1x1
   placeholder (10, 11) bring their own neck piece, so the band is hidden. */
static int V3TexFor(V3 *v, const char *name) {          // tex[] index for a colour texture by name, loaded on demand
    for (int t = 0; t < v->ntex; t++) if (!strncmp(v->tex[t].key, name, strlen(name)) && v->tex[t].key[strlen(name)] == '|') return v->tex[t].rgba || v->tex[t].id ? t : -1;
    if (v->ntex >= V3_MAXTEX) return -1;
    int k = v->ntex++; snprintf(v->tex[k].key, sizeof v->tex[k].key, "%s|", name);
    int w = 0, h = 0; unsigned char *px = V3ReadTex(v->dir, name, &w, &h);
    if (!px) return -1;
    v->tex[k].rgba = px; v->tex[k].w = w; v->tex[k].h = h; v->tex[k].alpha = 0;
    V3UploadTextures(v);
    return k;
}
// part m's colour texture with another albedo, keeping its opacity map (fur cards) - loaded on demand
static int V3TexForPart(V3 *v, int m, const char *albedo) {
    const char *opc = m < v->part.nmat ? v->part.texOpc[m] : "";
    if (!opc[0]) return V3TexFor(v, albedo);
    char key[200]; snprintf(key, sizeof key, "%s|%s", albedo, opc);
    for (int t = 0; t < v->ntex; t++) if (!strcmp(v->tex[t].key, key)) return v->tex[t].rgba || v->tex[t].id ? t : -1;
    if (v->ntex >= V3_MAXTEX) return -1;
    VoxPart *tmp = (VoxPart *)calloc(1, sizeof(VoxPart)); if (!tmp) return -1;   // V3ReadMatTex reads names from a part
    snprintf(tmp->texAlb[0], sizeof tmp->texAlb[0], "%s", albedo); snprintf(tmp->texOpc[0], sizeof tmp->texOpc[0], "%s", opc);
    int w = 0, h = 0, alpha = 0; unsigned char *px = V3ReadMatTex(v->dir, tmp, 0, &w, &h, &alpha); free(tmp);
    int k = v->ntex++; snprintf(v->tex[k].key, sizeof v->tex[k].key, "%s", key);
    if (!px) return -1;
    v->tex[k].rgba = px; v->tex[k].w = w; v->tex[k].h = h; v->tex[k].alpha = alpha;
    V3UploadTextures(v);
    return k;
}
static int V3UpdateTieNeck(V3 *v) {                       // returns 1 if any part's visibility changed
    VoxPart *p = &v->part; int band = -1, band9 = -1;
    for (int m = 0; m < p->nmat; m++) { if (!strncmp(p->matName[m], "Tie__", 5)) band = m; else if (!strncmp(p->matName[m], "Tie_09__", 8)) band9 = m; }
    if (band < 0 && band9 < 0) return 0;
    // which tie is showing: a newly ticked one wins, else the one already chosen, else the first visible
    int shown[16] = { 0 }, pick = -1;
    for (int a = 0; a < v->nAtt; a++) {
        if (strncmp(v->att[a].name, "DonkeyKongTie", 13)) continue;
        for (int m = v->att[a].partLo; m < v->att[a].partHi; m++) if (!v->hidden[m]) { shown[a] = 1; break; }
        if (shown[a] && !v->tieWasShown[a]) pick = a;
    }
    if (pick < 0 && v->tieSel >= 0 && v->tieSel < v->nAtt && shown[v->tieSel]) pick = v->tieSel;
    for (int a = 0; a < v->nAtt && pick < 0; a++) if (shown[a]) pick = a;
    for (int a = 0; a < v->nAtt; a++) v->tieWasShown[a] = shown[a];
    v->tieSel = pick;
    int num = pick >= 0 ? atoi(v->att[pick].name + 13) : -1;
    int showBand = 0, showBand9 = 0;
    if (pick >= 0 && v->attOn) {
        if (num == 9) showBand9 = 1;
        else {
            char tn[64]; snprintf(tn, sizeof tn, "DonkeyKongTie_Alb.%d", num);
            int k = V3TexFor(v, tn);
            if (k < 0) { k = V3TexFor(v, "DonkeyKongTie_Alb.0"); snprintf(tn, sizeof tn, "DonkeyKongTie_Alb.0"); }
            if (k >= 0 && v->tex[k].w <= 1 && v->tex[k].h <= 1) showBand = 0;      // placeholder: the tie has its own neck piece
            else {
                showBand = 1;
                if (band >= 0 && k >= 0) { v->partTex[band] = k; snprintf(p->texAlb[band], sizeof p->texAlb[band], "%s", tn); p->texOpc[band][0] = 0; }
            }
        }
    }
    int changed = 0;
    if (band >= 0 && v->hidden[band] != !showBand) { v->hidden[band] = (unsigned char)!showBand; changed = 1; }
    if (band9 >= 0 && v->hidden[band9] != !showBand9) { v->hidden[band9] = (unsigned char)!showBand9; changed = 1; }
    return changed;
}
/* ------------------------------------------------------------------ cloth physics overlay */
// Phive\Cloth\<name>.bphcl in this or another romfs folder (newest first)
static int V3FindCloth(V3 *v, const char *name, wchar_t *out) {
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
    for (int r = 0; r < nr; r++) for (int z = 0; z < 2; z++) {
        swprintf(out, 1024, L"%ls\\Phive\\Cloth\\%hs.bphcl%ls", roots[r], name, z ? L".zs" : L"");
        if (GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES) return 1;
    }
    return 0;
}
// overlay: draw it (particles, links, shapes); lo..hi: the bones of the model it belongs to, for the simulation
static int V3AddClothFile2(V3 *v, const wchar_t *path, const float *X, const char *prefix, int overlay, int lo, int hi) {
    size_t zn; unsigned char *z = VoxReadFile(path, &zn); if (!z) return 0;
    size_t n; unsigned char *b = VoxUnzstd(z, zn, &n); free(z); if (!b) return 0;
    ClothVis c; char err[200] = ""; int k = 0;
    if (ClothRead(&c, b, n, err, sizeof err)) {
        if (v->nsim < 16 && v->part.skN && ClothSimInit(&v->sim[v->nsim], &c, X, &v->part, lo, hi)) v->nsim++;
        if (!overlay) { ClothFree(&c); free(b); return 0; }
        k = VoxAddCloth(&v->part, &c, X, prefix);
        if (k > 0) {
            v->nCloth++;
            size_t l = strlen(v->clothInfo);
            snprintf(v->clothInfo + l, sizeof v->clothInfo - l, "%s%s (%d particles, %d shapes)", l ? ", " : "", c.name, c.np, c.nsh);
        }
    }
    ClothFree(&c); free(b);
    return k;
}
static int V3AddClothFile(V3 *v, const wchar_t *path, const float *X, const char *prefix) { return V3AddClothFile2(v, path, X, prefix, 1, 0, v->part.skN); }
// the model's own cloth, and its attached head's / default tie's (moved to where they are attached)
static void V3AddCloths(V3 *v, const char *base) {
    wchar_t p[1024];
    if (V3FindCloth(v, base, p)) V3AddClothFile2(v, p, NULL, "", 1, 0, v->bodyN ? v->bodyN : v->part.skN);
    for (int a = 0; a < v->nAtt; a++) {
        if (!V3FindCloth(v, v->att[a].name, p)) continue;
        char pre[40]; const char *nm = v->att[a].name; if (!strncmp(nm, "DonkeyKong", 10) && nm[10]) nm += 10;
        snprintf(pre, sizeof pre, "%s: ", nm);
        // the overlay for the attachments shown at the start; the simulation for all (every tie swings)
        V3AddClothFile2(v, p, v->att[a].Tb, pre, v->att[a].defShown, v->att[a].lo, v->att[a].hi);
    }
}
// a .bphcl opened on its own: the model of the same name with the cloth on it, or just the cloth
static int V3LoadClothView(V3 *v) {
    const wchar_t *fn = wcsrchr(v->dir, L'\\'); fn = fn ? fn + 1 : v->dir;
    wchar_t base[300]; swprintf(base, 300, L"%ls", fn); wchar_t *dot = wcschr(base, L'.'); if (dot) *dot = 0;
    wchar_t mp[1024];
    if (V3FindModel(v, base, mp) && VoxLoadBfres(&v->part, mp)) return 1;
    VoxFreePart(&v->part);
    v->part.isTriMesh = 1; v->part.isModel = 1; v->part.scale[0] = v->part.scale[1] = v->part.scale[2] = 1;
    snprintf(v->part.modelName, sizeof v->part.modelName, "%ls (no model of that name found - cloth only)", base);
    return 1;
}

/* ------------------------------------------------------------------ worker */
typedef struct { V3 *v; long gen; int lod; unsigned char hidden[VOX_MAXMAT]; int doLoad; } V3Job;

// the whole Mario Kart World terrain ("terrainworld") or one area of it ("terrainarea:x,z,size" in .tscb units),
// stitched from the tiles beside the .tscb. Low resolution: 1025 x 1025 points; full: 2049 x 2049.
static int V3IsWaterMat(const char *n) {
    static const char *k[] = { "Water", "Muddy water", "Lava", "Ghost swamp water", "Chocolate", "Aurora" };
    for (int i = 0; i < 6; i++) { size_t l = strlen(k[i]); if (!strncmp(n, k[i], l) && (!n[l] || n[l] == ':')) return 1; }
    if (!strncmp(n, "Water kind ", 11)) return 1;     // the water layer's other kind bytes (4+)
    return 0;
}
// drawn as water (blue, see-through, the ripple texture): the water layer's entries, and the game's water surface models
// (CmnObj_WaterSurface000_E: Peach Stadium's waterfall and pools - their own texture is a grey pattern meant for a water shader)
static int V3DrawAsWater(const char *n) { return (V3IsWaterMat(n) && strncmp(n, "Lava", 4) && !strchr(n, ':')) || strstr(n, "WaterSurface") != NULL || (!strncmp(n, "Surface: Water", 14) && !strstr(n, "(walls)")); }
/* the romfs folder a terrain scene belongs to: ...\TerrainArc\<scene>.tscb (Mario Kart World) -> ...; any other
   <romfs>\<folder>\<scene>.tscb -> <romfs> (the folder above the scene's folder; a tile <folder>\<scene>\<t>.hght: one more).
   In place; 0 if it can't tell. */
static int V3SceneRoot(wchar_t *root) {
    wchar_t *ta = wcsstr(root, L"\\TerrainArc\\"); if (ta) { *ta = 0; return 1; }
    size_t L = wcslen(root); int up = L > 5 && !_wcsicmp(root + L - 5, L".tscb") ? 2 : 3;
    for (int k = 0; k < up; k++) { wchar_t *s = wcsrchr(root, L'\\'); if (!s) return 0; *s = 0; }
    return root[0] != 0;
}
// the scene's name (the .tscb's file name without ".tscb": "Game03_Proc", "DemoIsland")
static void V3SceneName(const wchar_t *dir, char *out, size_t n) {
    const wchar_t *f = wcsrchr(dir, L'\\'); f = f ? f + 1 : dir;
    snprintf(out, n, "%ls", f); char *d = strrchr(out, '.'); if (d && !_stricmp(d, ".tscb")) *d = 0;
}
static int V3IsTerrainGrid(const V3 *v) { return !wcscmp(v->geom, L"terrainworld") || !wcsncmp(v->geom, L"terrainarea:", 12); }
// terrain views' resolution: 0 low (lodSel 2, the default), 1 high (lodSel 1: the finer ground), 2 full (high + resFull: on the whole
// map every object as well - the small ones, the markers, the fine ground pieces and the full models, as walking at 16000 loads)
static int V3ResPos(const V3 *v) { return v->resFull ? 2 : v->lodSel == 1 ? 1 : 0; }
static int V3IsDkbLayer(const V3 *v);
/* DKB layer maps use the same slider (user 02:16): 0 low - the terrain at half resolution (2 x 2 x 2 voxels a point), a
   quarter of the surface objects' room (the most numerous kinds left out); 1 high - half-resolution terrain, every
   surface object (the old "Low resolution"); 2 full - every voxel, every surface object (the old unticked box) */
static int V3DkbFieldLod(const V3 *v) { return V3ResPos(v) == 2 ? 1 : 2; }
static void V3ResLabel(V3 *v) {
    if (V3IsDkbLayer(v)) {
        static const wchar_t *const d[3] = { L"Resolution: low (half-size voxels, fewer grass / plants - quick)", L"Resolution: high (half-size voxels, all grass / plants)", L"Resolution: full (every voxel, all grass / plants)" };
        SetWindowTextW(v->resLbl, d[V3ResPos(v)]); return;
    }
    int area = !wcsncmp(v->geom, L"terrainarea:", 12);
    static const wchar_t *const t[3] = { L"Resolution: low (quick to open)", L"Resolution: high (finer ground)", L"Resolution: full (every object - slower to open)" };
    SetWindowTextW(v->resLbl, area && V3ResPos(v) == 2 ? L"Resolution: full (in an area: the same as high)" : t[V3ResPos(v)]);
}
static void V3DrawArrows(V3 *v);
static void V3SetInfo(V3 *v, const wchar_t *t);
static float V3GridH(const VoxPart *p, float x, float z, int *in);
// the ground detail textures: Tex\CmnTex_Tera_Product_Proc_Alb.bntx.zs beside TerrainArc in the dump, one layer per
// material (kTeraMatLayer). Mostly grey patterns: scaled so their average is mid-grey, then drawn x2 over the colour map.
static void V3ParallelFor(int n, void (*fn)(void *, int), void *ctx);
typedef struct { int want, layer; const unsigned char *b; size_t n; const TexFile *tf; unsigned char *px; int w, h; const wchar_t *dir; } V3LayerJob;
static int V3SourceStamp(const wchar_t *modelPath, const char *name, uint64_t *sz, uint64_t *tm);
static void V3CachePath(const wchar_t *modelPath, const char *name, int size, const char *kind, wchar_t *out, size_t n);
static unsigned char *V3CacheLoad(const wchar_t *path, uint64_t sz, uint64_t tm, int *w, int *h, int *alpha);
static void V3CacheSave(const wchar_t *path, uint64_t sz, uint64_t tm, const unsigned char *px, int w, int h, int alpha);
// one ground detail layer: from the cache, else decoded, halved (512) and scaled so its average is mid-grey
static void V3LayerJobFn(void *ctx, int i) {
    V3LayerJob *j = ((V3LayerJob **)ctx)[i];
    char nm[64]; snprintf(nm, sizeof nm, "CmnTex_Tera_Product_Proc_Alb#%d", j->layer);
    uint64_t sz = 0, tm = 0; wchar_t cp[1200];
    int stamp = V3SourceStamp(j->dir, "CmnTex_Tera_Product_Proc_Alb", &sz, &tm);
    if (stamp) { V3CachePath(j->dir, nm, 512, "tera", cp, 1200); int a; j->px = V3CacheLoad(cp, sz, tm, &j->w, &j->h, &a); if (j->px) return; }
    if (!j->b) return;
    const TexInfo *t = &j->tf->t[0];
    int nl = t->layers > 0 ? t->layers : 1, L = j->layer < nl ? j->layer : nl - 1;
    size_t stride = t->size / (size_t)nl;
    TexInfo u = *t; u.size = (uint32_t)stride; u.data = t->data + (uint64_t)stride * L;
    char err[200]; unsigned char *px = TexDecode(j->b, j->n, &u, j->tf->ounce, err, sizeof err);
    if (!px) return;
    int W = t->w / 2, H = t->h / 2;
    unsigned char *h = (unsigned char *)malloc((size_t)W * H * 4);
    if (h) {
        double sum = 0;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int c = 0; c < 3; c++) {
            const unsigned char *q = px + ((size_t)(y * 2) * t->w + x * 2) * 4 + c;
            unsigned vv = (q[0] + q[4] + q[t->w * 4] + q[t->w * 4 + 4] + 2) / 4;
            h[((size_t)y * W + x) * 4 + c] = (unsigned char)vv; sum += vv;
        }
        double mean = sum / ((double)W * H * 3); float sc = mean > 1 ? (float)(128.0 / mean) : 1;
        for (size_t k = 0; k < (size_t)W * H; k++) {
            for (int c = 0; c < 3; c++) { float f = h[k * 4 + c] * sc; h[k * 4 + c] = (unsigned char)(f > 255 ? 255 : f); }
            h[k * 4 + 3] = 255;
        }
        if (stamp) V3CacheSave(cp, sz, tm, h, W, H, 0);
    }
    free(px);
    j->px = h; j->w = W; j->h = H;
}
static int V3IsWaterMat(const char *n);
static int V3IsFallTex(V3 *v, int sl);
static void V3LoadUI(V3 *v, int on);
// islands drawn under their tunnel entrances (N.221): a move per island (game units: x, up, z) on top of "highest point 60 m
// below the entrance" - set from the user's look at each one (the place is ours; the game never puts islands in the world)
// a thing's rotation (X, then Y, then Z, as the view turns models: M = Rz Ry Rx) turned by t about the world's Y axis:
// Ry(t) M back to X / Y / Z angles. (.247: adding t to the Y angle alone left ShyGuyBazaar_01's tunnel pipes sideways -
// their rotations have X / Z parts too)
static void V3TurnRotY(float R[3], float t) {
    float cx = cosf(R[0]), sx = sinf(R[0]), cy = cosf(R[1]), sy = sinf(R[1]), cz = cosf(R[2]), sz = sinf(R[2]);
    float M[3][3] = { { cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx },
                      { sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx },
                      { -sy,     cy * sx,                cy * cx } };
    float c = cosf(t), s = sinf(t), N[3][3];
    for (int j = 0; j < 3; j++) { N[0][j] = c * M[0][j] + s * M[2][j]; N[1][j] = M[1][j]; N[2][j] = -s * M[0][j] + c * M[2][j]; }
    float ny = -N[2][0]; if (ny > 1) ny = 1; if (ny < -1) ny = -1;
    R[1] = asinf(ny);
    if (fabsf(ny) < 0.99999f) { R[0] = atan2f(N[2][1], N[2][2]); R[2] = atan2f(N[1][0], N[0][0]); }
    else { R[2] = 0; R[0] = atan2f(-N[1][2], N[1][1]); }
}
// each island's move from "top 60 m under the entrance" (the user's checks, .246): x / y / z in metres, then a turn about
// the island's own origin, seen from above (degrees, + clockwise - the view's Y rotation the other way round)
static const struct { const char *island; float dx, dy, dz, turn; } kIslandMove[] = {
    { "StormClouds_00",      0, -25,  0,   0 },
    { "KoopaTroopaBeach_00", 0,   0,  0,   0 },
    { "ShyGuyBazaar_00",   170, -13,  0,   0 },     // (towards x 0: its entrance is at x -6576; 70, +80, +10, +10; down 5 + 8 - .249)
    { "ChocoMountain_00",    0, -96,  0,   0 },
    { "ShyGuyBazaar_01",     0, -13, 170, 90 },     // (towards z 0: its entrance is at z -179; 77, +73, +10, +10; down 5 + 8 - .249; turned 90 clockwise)
};
static unsigned char *V3ReadTex(const wchar_t *modelPath, const char *name, int *w, int *h);
// water, muddy water, ghost swamp: the game's water texture (CmnTex_Tera_Water_Emm, first layer) as a grey ripple pattern over
// their colour, a little see-through (drawn last, blended). Lava keeps its plain colour.
static void V3LoadWaterTexture(V3 *v) {
    VoxPart *p = &v->part;
    int any = 0; for (int k = 0; k < p->nmat && k < VOX_MAXMAT; k++) { v->waterBlend[k] = 0; if (V3DrawAsWater(p->matName[k])) any = 1; }
    if (!any || !p->tuv) return;
    // CmnTex_Tera_Water_Wat is only a 7 x 1 colour table; the ripple / foam patterns are in _Emm (128 x 128, BC1, 3 layers)
    char sname[200]; const char *name = "CmnTex_Tera_Water_Emm";
    if (p->terrGeneric) { char sc[160]; V3SceneName(v->dir, sc, sizeof sc); snprintf(sname, sizeof sname, "%s_Water", sc); name = sname; }   // (another scene: Tex\<scene>_Water)
    char key[200]; snprintf(key, sizeof key, "water|%s", name);
    int k = -1; for (int t = 0; t < v->ntex; t++) if (!strcmp(v->tex[t].key, key)) k = t;
    if (k < 0 && v->ntex < V3_MAXTEX) {
        uint64_t sz = 0, tm = 0; wchar_t cp[1200]; int stamp = V3SourceStamp(v->dir, name, &sz, &tm), w = 0, h = 0, a = 0;
        unsigned char *px = NULL;
        if (stamp) { V3CachePath(v->dir, name, 256, "water", cp, 1200); px = V3CacheLoad(cp, sz, tm, &w, &h, &a); }
        if (!px) {
            int sw = 0, shh = 0; unsigned char *src = V3ReadTex(v->dir, name, &sw, &shh);
            if (src && sw > 0 && shh > 0) {
                w = sw; h = shh; while (w > 256 || h > 256) { w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1; }
                px = (unsigned char *)malloc((size_t)w * h * 4);
                if (px) {
                    int fx = sw / w, fy = shh / h; double sum = 0;
                    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {      // brightness only (it may be a normal map)
                        unsigned acc = 0;
                        for (int yy = 0; yy < fy; yy++) for (int xx = 0; xx < fx; xx++) { const unsigned char *q = src + ((size_t)(y * fy + yy) * sw + x * fx + xx) * 4; acc += (q[0] * 3 + q[1] * 6 + q[2]) / 10; }
                        unsigned g = acc / (fx * fy); px[((size_t)y * w + x) * 4] = (unsigned char)g; sum += g;
                    }
                    {   // soften the fine speckle: two 3 x 3 blurs (wrapping, the texture repeats)
                        unsigned char *t2 = (unsigned char *)malloc((size_t)w * h);
                        for (int pass = 0; pass < 2 && t2; pass++) {
                            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
                                unsigned a = 0; for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) a += px[((size_t)((y + dy + h) % h) * w + (x + dx + w) % w) * 4];
                                t2[(size_t)y * w + x] = (unsigned char)(a / 9);
                            }
                            for (size_t i = 0; i < (size_t)w * h; i++) px[i * 4] = t2[i];
                        }
                        free(t2);
                    }
                    double mean = sum / ((double)w * h); float sc = mean > 1 ? (float)(128.0 / mean) : 1;
                    for (size_t i = 0; i < (size_t)w * h; i++) {
                        float f = 128 + (px[i * 4] * sc - 128) * 0.22f;           // a faint ripple (stronger looked like tiles, not water)
                        unsigned char g = (unsigned char)(f < 0 ? 0 : f > 255 ? 255 : f);
                        px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = g; px[i * 4 + 3] = 200;   // 200/255: slightly see-through
                    }
                    if (stamp) V3CacheSave(cp, sz, tm, px, w, h, 1);
                }
            }
            free(src);
        }
        if (!px && (px = (unsigned char *)malloc(16)) != NULL) {     // texture not found: plain, still see-through
            w = h = 2; for (int i = 0; i < 4; i++) { px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = 128; px[i * 4 + 3] = 200; }
        }
        if (px) { k = v->ntex++; snprintf(v->tex[k].key, sizeof v->tex[k].key, "%s", key); v->tex[k].rgba = px; v->tex[k].w = w; v->tex[k].h = h; v->tex[k].alpha = 1; v->tex[k].id = 0; }
    }
    if (k < 0 || (!v->tex[k].rgba && !v->tex[k].id)) return;
    for (int m = 0; m < p->nmat && m < VOX_MAXMAT; m++)
        if (V3DrawAsWater(p->matName[m])) { v->partTex[m] = k; v->waterBlend[m] = 1; v->terrTex++; }
}
static void V3LoadTerrainTextures(V3 *v) {
    VoxPart *p = &v->part;
    for (int i = 0; i < VOX_MAXMAT; i++) { v->partTex[i] = -1; v->waterBlend[i] = 0; }
    v->terrTex = 0;
    if (p->overlay) return;                          // ground coloured by a layer: no ground / water textures over it
    int need = 0; for (int k = 0; k < p->nmat && k < VOX_MAXMAT; k++) if (p->terrMat[k] >= 0) need = 1;
    if (!need) return;
    // the layers still needed: from the cache if they're there; the 13 MB texture file is only read for the rest
    V3LayerJob lj[46]; memset(lj, 0, sizeof lj);
    V3LayerJob *todo[46]; int nt = 0;
    for (int mi = 0; mi < p->nmat && mi < VOX_MAXMAT; mi++) {
        int gm = p->terrMat[mi]; if (gm < 0 || gm >= 62) continue;
        int layer = p->terrGeneric ? (gm < 46 ? gm : 45) : kTeraMatLayer[gm];   // (another scene: material n = layer n) if (layer < 0 || layer >= 46 || lj[layer].want) continue;
        char key[200]; snprintf(key, sizeof key, "tera|%d", layer);
        int have = 0; for (int t = 0; t < v->ntex; t++) if (!strcmp(v->tex[t].key, key)) have = 1;
        if (!have) { lj[layer].want = 1; lj[layer].layer = layer; lj[layer].dir = v->dir; todo[nt++] = &lj[layer]; }
    }
    V3ParallelFor(nt, V3LayerJobFn, todo);                    // pass 1: cache only (no file given yet)
    int missing = 0; for (int k = 0; k < nt; k++) if (!todo[k]->px) missing = 1;
    unsigned char *b = NULL; size_t n = 0; TexFile tf; memset(&tf, 0, sizeof tf);
    if (missing) {
        wchar_t path[2100]; swprintf(path, 2100, L"%ls", v->dir);
        if (V3SceneRoot(path)) {
            // the ground texture array: Mario Kart World's, else another scene's own Tex\<scene>_Ground.bntx.zs (one layer per material)
            wchar_t rt[2100]; swprintf(rt, 2100, L"%ls", path); char sc[200]; V3SceneName(v->dir, sc, sizeof sc);
            if (p->terrGeneric) swprintf(path, 2100, L"%ls\\Tex\\%hs_Ground.bntx.zs", rt, sc);
            else swprintf(path, 2100, L"%ls\\Tex\\CmnTex_Tera_Product_Proc_Alb.bntx.zs", rt);
            size_t zn; unsigned char *z = VoxReadFile(path, &zn);
            if (z) {
                unsigned long long dn = ZSTD_getFrameContentSize(z, zn);
                if (dn != ZSTD_CONTENTSIZE_ERROR && dn != ZSTD_CONTENTSIZE_UNKNOWN && dn <= (256ull << 20)) {
                    b = (unsigned char *)malloc((size_t)dn + 16);
                    if (b && ZSTD_isError(ZSTD_decompress(b, (size_t)dn, z, zn))) { free(b); b = NULL; }
                    n = (size_t)dn;
                }
                free(z);
            }
            if (b && (!TexOpen(&tf, b, n) || tf.n < 1 || tf.t[0].layers < (p->terrGeneric ? 1 : 46))) { TexClose(&tf); free(b); b = NULL; }
        }
        if (b) {
            V3LayerJob *todo2[46]; int n2 = 0;
            for (int k = 0; k < nt; k++) if (!todo[k]->px) { todo[k]->b = b; todo[k]->n = n; todo[k]->tf = &tf; todo2[n2++] = todo[k]; }
            V3ParallelFor(n2, V3LayerJobFn, todo2);           // pass 2: decode the rest
        }
    }
    for (int mi = 0; mi < p->nmat && mi < VOX_MAXMAT; mi++) {
        int gm = p->terrMat[mi]; if (gm < 0 || gm >= 62) continue;
        int layer = p->terrGeneric ? (gm < 46 ? gm : 45) : kTeraMatLayer[gm];   // (another scene: material n = layer n)
        char key[200]; snprintf(key, sizeof key, "tera|%d", layer);
        int k = -1; for (int t = 0; t < v->ntex; t++) if (!strcmp(v->tex[t].key, key)) k = t;
        if (k < 0 && lj[layer].want && v->ntex < V3_MAXTEX) {
            k = v->ntex++; snprintf(v->tex[k].key, sizeof v->tex[k].key, "%s", key);
            v->tex[k].rgba = lj[layer].px; v->tex[k].w = lj[layer].w; v->tex[k].h = lj[layer].h; v->tex[k].alpha = 0; v->tex[k].id = 0;
            lj[layer].px = NULL;
        }
        if (k >= 0 && (v->tex[k].rgba || v->tex[k].id)) { v->partTex[mi] = k; v->terrTex++; }
    }
    for (int l = 0; l < 46; l++) free(lj[l].px);
    if (b) { TexClose(&tf); free(b); }
    V3LoadWaterTexture(v);
}
// Lava, chocolate, ghost-swamp... surfaces that aren't in the terrain's water layer: "special surface" objects placed
// in the world (Banc\World_Game03\WorldResident.bcett.byml.zs, actors CmnObj_SpecialSurface<Kind>000_<X>_00 with
// Translate / Rotate / Scale in world units). Those with a model (Model\<base>.<base>_<X>.bfres.zs) are added to the
// terrain as one material per kind. World x / z are the terrain's (centre 0); the terrain grid starts at -size / 2.
static const char *V3SurfaceKind(const char *n) {
    if (strstr(n, "Lava") || strstr(n, "Volcano") || strstr(n, "AirshipFortress") || strstr(n, "DinoBones")) return "Lava";
    if (strstr(n, "Ghost")) return "Ghost swamp water";
    if (strstr(n, "Choco")) return "Chocolate";
    if (strstr(n, "Aurora")) return "Aurora";
    return "Water";
}
/* ------------------------------------------------------------------ parallel loading helpers */
// the loading thread's cancel flag (set by V3Worker for its own thread): closing the view / loading again stops the
// parallel jobs too - .239 crashed when a full-resolution load outlived the window (the close waited 15 s, then freed)
static __thread volatile long *t_v3Cancel;
typedef struct { volatile LONG next; int n; void (*fn)(void *, int); void *ctx; volatile long *cancel; } V3Par;
static DWORD WINAPI V3ParWorker(LPVOID a) {
    V3Par *P = (V3Par *)a;
    for (;;) { int i = (int)InterlockedIncrement(&P->next) - 1; if (i >= P->n || (P->cancel && *P->cancel)) break; P->fn(P->ctx, i); }
    return 0;
}
// fn(ctx, i) for i = 0 .. n-1 on all the processor's cores
static void V3ParallelFor(int n, void (*fn)(void *, int), void *ctx) {
    if (n <= 0) return;
    SYSTEM_INFO si; GetSystemInfo(&si);
    int nt = (int)si.dwNumberOfProcessors; if (nt < 1) nt = 1; if (nt > 16) nt = 16; if (nt > n) nt = n;
    V3Par P = { -0 + 0, n, fn, ctx, t_v3Cancel }; P.next = 0;
    HANDLE th[16]; int k = 0;
    for (int i = 1; i < nt; i++) { th[k] = CreateThread(NULL, 1 << 20, V3ParWorker, &P, 0, NULL); if (th[k]) k++; }
    V3ParWorker(&P);                                         // this thread works too
    if (k) WaitForMultipleObjects(k, th, TRUE, INFINITE);
    for (int i = 0; i < k; i++) CloseHandle(th[i]);
}
typedef struct { wchar_t *path; VoxPart *part; volatile long *done; } V3LoadJob;
static void V3LoadJobFn(void *ctx, int i) {
    V3LoadJob *j = (V3LoadJob *)ctx + i;
    VoxPart *m = (VoxPart *)calloc(1, sizeof(VoxPart));
    if (m && (!VoxLoadBfres(m, j->path) || !m->nti)) { VoxFreePart(m); free(m); m = NULL; }
    j->part = m;
    if (j->done) InterlockedIncrement(j->done);
}
// the loading status (from the loading thread): a step with a fixed position, or a counted one
static void V3Stage(V3 *v, const wchar_t *t, long prog) { swprintf(v->ldStage, 160, L"%ls", t); v->ldN = 0; v->ldProg = prog; }
static void V3StageCount(V3 *v, const wchar_t *t, long base, long span, long n) {
    swprintf(v->ldStage, 160, L"%ls", t); v->ldDone = 0; v->ldBase = base; v->ldSpan = span; v->ldProg = base; v->ldN = n > 0 ? n : 0;
}
// the terrain part grows: keep its per-vertex texture coordinates and per-triangle texture slots the same length
static int V3GrowExtras(VoxPart *p, size_t nv, size_t nt) {
    float *u = (float *)realloc(p->tuv, (nv + 1) * 2 * sizeof(float)); if (!u) return 0;
    if (!p->tuv) memset(u, 0, (nv + 1) * 2 * sizeof(float));
    p->tuv = u;
    uint16_t *t = (uint16_t *)realloc(p->ttex, (nt + 1) * sizeof(uint16_t)); if (!t) return 0;
    if (!p->ttex) for (size_t k = 0; k < nt + 1; k++) t[k] = 0xFFFF;
    p->ttex = t;
    return 1;
}
// room for nv vertices / nt triangles in the terrain part's arrays, grown by half again each time (growing them to the
// exact size for every placed object copied the whole map's arrays over and over)
static int V3Reserve(V3 *v, VoxPart *p, size_t nv, size_t nt) {
    if (nv > v->capV || !p->tv || !p->tuv) {
        size_t c = v->capV + v->capV / 2; if (c < nv) c = nv; c += 4096;
        float *a = (float *)realloc(p->tv, c * 3 * sizeof(float)); if (!a) return 0; p->tv = a;
        float *u = (float *)realloc(p->tuv, (c + 1) * 2 * sizeof(float)); if (!u) return 0;
        if (!p->tuv) memset(u, 0, (c + 1) * 2 * sizeof(float));
        p->tuv = u; v->capV = c;
    }
    if (nt > v->capT || !p->ti || !p->tmat || !p->ttex) {
        size_t c = v->capT + v->capT / 2; if (c < nt) c = nt; c += 4096;
        uint32_t *a = (uint32_t *)realloc(p->ti, c * 3 * sizeof(uint32_t)); if (!a) return 0; p->ti = a;
        uint16_t *m = (uint16_t *)realloc(p->tmat, (c + 1) * sizeof(uint16_t)); if (!m) return 0; p->tmat = m;
        uint16_t *t = (uint16_t *)realloc(p->ttex, (c + 1) * sizeof(uint16_t)); if (!t) return 0;
        if (!p->ttex) for (size_t k = 0; k < c + 1; k++) t[k] = 0xFFFF;
        p->ttex = t; v->capT = c;
    }
    return 1;
}
// a placed model's albedo texture -> slot (0xFFFF if none)
static uint16_t V3TexSlotName(V3 *v, const char *nm);
static uint16_t V3TexSlot(V3 *v, const VoxPart *m, unsigned part) {
    if (part >= 256 || !m->texAlb[part][0] || !m->tuv) return 0xFFFF;
    // a state panel (array albedo + emission, the ? panels: its glowing "?" is in the emission): "albedo|emission"
    char nm[128]; snprintf(nm, sizeof nm, "%s", m->texAlb[part]);
    // (only the ? panels: the P-switch's array faces looked wrong with their glow - plain albedo, first layer, for them)
    if (strstr(m->texAlb[part], "HatenaPanel_Array_") && m->texEmm[part][0] && strlen(m->texAlb[part]) + strlen(m->texEmm[part]) + 2 <= sizeof nm)
        snprintf(nm, sizeof nm, "%s|%s", m->texAlb[part], m->texEmm[part]);
    // an opacity map (_o0) cuts the shape: "albedo#opacity" (e.g. the _Far suspension bridges' cable cards - without
    // it the cards were solid black rectangles)
    else if (m->texOpc[part][0] && strlen(m->texAlb[part]) + strlen(m->texOpc[part]) + 2 <= sizeof nm)
        snprintf(nm, sizeof nm, "%s#%s", m->texAlb[part], m->texOpc[part]);
    if (m->texClamp[part] && nm[0] != '*' && strlen(nm) + 3 < sizeof nm) strcat(nm, "!c");   // (clamped, not repeated: its own texture)
    return V3TexSlotName(v, nm);
}
static uint16_t V3TexSlotName(V3 *v, const char *nm) {
    for (int i = 0; i < v->nmtex; i++) if (!strcmp(v->mtexName[i], nm)) return (uint16_t)i;
    if (v->nmtex >= 0xFFF0) return 0xFFFF;
    if (v->nmtex == v->capmtex) {
        int c = v->capmtex ? v->capmtex * 2 : 256;
        char (*nn)[128] = (char (*)[128])realloc(v->mtexName, (size_t)c * 128); if (!nn) return 0xFFFF; v->mtexName = nn;
        int *nt = (int *)realloc(v->mtexTex, (size_t)c * sizeof(int)); if (!nt) return 0xFFFF; v->mtexTex = nt;
        unsigned char *nbg = (unsigned char *)realloc(v->mtexBig, (size_t)c); if (!nbg) return 0xFFFF; v->mtexBig = nbg;
        v->capmtex = c;
    }
    snprintf(v->mtexName[v->nmtex], 128, "%s", nm); v->mtexTex[v->nmtex] = -1; v->mtexBig[v->nmtex] = 0;
    return (uint16_t)v->nmtex++;
}
// cliffs and ice placed as models (rock faces, overhangs, ice shelves and icebergs aren't in the height map):
// CmnObj_Cliff<area>... (Proc = one generated model per 1000 x 1000 world square; Simple / Deformed / Unique / Bump /
// ExtraGuide = hand-placed pieces) and CmnObj_Iceberg... The list entry is by area; NULL = not one of these.
static const char *V3CliffKind(const char *n) {
    if (!strncmp(n, "Stage_", 6)) return "Stage";                   // the race courses' own models (Stage_SnowMountain...)
    if (strncmp(n, "CmnObj_", 7)) return NULL;
    if (!strncmp(n + 7, "Iceberg", 7)) return "Iceberg";
    if (strstr(n, "SpecialSurface")) return NULL;                 // lava, aurora, chocolate...: drawn as special surfaces (their own entries)
    if (strncmp(n + 7, "Cliff", 5)) return "Landmark";             // other always-present objects: mountains (RoundMountain), cranes, gates...
    return "Cliff";                                               // (CmnObj_Cliff<area code>...: VL, DT, IC...)
}
// an object's name for the list: without "CmnObj_" / "Stage_" in front or "_00" at the end
// the three collectible lists' names in the list (user .250): "Collectable: P-Switch / ? Panel / Peach medallion: ..."
static const char *V3CollName(const char *list) {
    return !strcmp(list, "PSwitch") ? "P-Switch" : !strcmp(list, "HatenaPanel") ? "? Panel" : !strcmp(list, "SpecialCoin") ? "Peach medallion" : NULL;
}
static void V3ObjShort(const char *nm, char *out, size_t n) {
    const char *s = !strncmp(nm, "CmnObj_", 7) ? nm + 7 : !strncmp(nm, "Stage_", 6) ? nm + 6 : nm;
    snprintf(out, n, "%s", s);
    size_t L = strlen(out); if (L > 3 && !strcmp(out + L - 3, "_00")) out[L - 3] = 0;
}
// WorldResident's objects, one entry each, grouped by kind: "Stage: DonkeyKong_A", "Landmark: RoundMountain000_A",
// "Cliff: CliffVL012_A", "Iceberg: Iceberg001_A"
static void V3ResidentEntry(const char *nm, char *out, size_t n) {
    const char *k = V3CliffKind(nm); if (!k) { out[0] = 0; return; }
    char g[24]; snprintf(g, sizeof g, "%s", k); char *c = strchr(g, ':'); if (c) *c = 0;   // (just the group)
    char s[VOX_MATN]; V3ObjShort(nm, s, sizeof s);
    snprintf(out, n, "%s: %s", g, s);
}
static int V3IsCliffMat(const char *n) { return !strncmp(n, "Iceberg:", 8) || !strncmp(n, "Cliff:", 6) || !strncmp(n, "Scenery", 7) || !strncmp(n, "Stage:", 6); }
/* ---- the per-name records (V3Name), an open-addressing table keyed by the object name */
static unsigned V3StrHash(const char *s) { unsigned h = 2166136261u; while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; } return h; }
static V3Name *V3NameGet(V3 *v, const char *name, int add) {
    char nm[96]; snprintf(nm, sizeof nm, "%s", name);
    if (!v->names) { if (!add) return NULL; v->capNames = 16384; v->names = (V3Name *)calloc((size_t)v->capNames, sizeof(V3Name)); v->nNames = 0; if (!v->names) return NULL; }
    if (add && v->nNames * 2 >= v->capNames) {                       // grow: twice the size, everything placed again
        int nc = v->capNames * 2; V3Name *nn = (V3Name *)calloc((size_t)nc, sizeof(V3Name));
        if (nn) {
            for (int i = 0; i < v->capNames; i++) if (v->names[i].nm[0]) { unsigned q = V3StrHash(v->names[i].nm) & (nc - 1); while (nn[q].nm[0]) q = (q + 1) & (nc - 1); nn[q] = v->names[i]; }
            free(v->names); v->names = nn; v->capNames = nc;
        }
    }
    unsigned i = V3StrHash(nm) & (v->capNames - 1);
    while (v->names[i].nm[0]) { if (!strcmp(v->names[i].nm, nm)) return &v->names[i]; i = (i + 1) & (v->capNames - 1); }
    if (!add || v->nNames * 4 >= v->capNames * 3) return NULL;
    memset(&v->names[i], 0, sizeof(V3Name)); snprintf(v->names[i].nm, sizeof v->names[i].nm, "%s", nm); v->names[i].rad = -1; v->names[i].model = -1; v->nNames++;
    return &v->names[i];
}
// what the load did with an object: drawn as list entry 'ent', or not drawn because 'why'
static void V3MarkDrawn(V3 *v, const char *nm, const char *ent) {
    V3Name *e = V3NameGet(v, nm, 1); if (!e || !ent || !ent[0]) return;
    e->why[0] = 0;
    if (!e->ent[0]) snprintf(e->ent, sizeof e->ent, "%s", ent);
    else if (strcmp(e->ent, ent) && !strstr(e->ent, " (+ more)") && strlen(e->ent) < sizeof e->ent - 10) strcat(e->ent, " (+ more)");
}
static void V3MarkWhy(V3 *v, const char *nm, const char *why) {
    V3Name *e = V3NameGet(v, nm, 1); if (!e || e->ent[0]) return;
    snprintf(e->why, sizeof e->why, "%s", why);
}
/* Every placed object of the world: Banc\World_Game03\*.bcett (WorldResident = always-present scenery, the rest by
   area) and Banc\World_Game03-Free\*.bcett (free roam's objects: coins, item boxes...). Read once per dump and kept.
   The same object at the same spot in both folders is kept once. Counts per name go to the name records. */
static void V3GenArc(V3 *v);
static const unsigned char *V3SarcGet(const unsigned char *s, size_t sn, const char *name, size_t *outN);
static void V3GymlMember(const char *ref, char *out, size_t n);
// the scene's object folders in Banc: Mario Kart World's World_Game03 + World_Game03-Free; another scene: World_<scene>
static int V3BancFolders(V3 *v, wchar_t f[2][200]) {
    if (v->part.terrGeneric) { char sc[160]; V3SceneName(v->dir, sc, sizeof sc); swprintf(f[0], 200, L"World_%hs", sc); f[1][0] = 0; return 1; }
    swprintf(f[0], 200, L"World_Game03"); swprintf(f[1], 200, L"World_Game03-Free"); return 2;
}
static void V3GatherActors(V3 *v, const wchar_t *root) {
    wchar_t fold[2][200]; int nfold = V3BancFolders(v, fold);
    wchar_t key[1100]; swprintf(key, 1100, L"%ls|%ls", root, fold[0]);   // (cached per dump and scene)
    if (v->allAct && !_wcsicmp(v->allRoot, key)) return;
    free(v->allAct); v->allAct = NULL; v->nAllAct = 0; free(v->names); v->names = NULL; v->capNames = v->nNames = 0;
    free(v->wta); v->wta = NULL; v->nwta = 0; int capW = 0;
    free(v->isl); v->isl = NULL; v->nisl = 0; int capI = 0; v->nislName = 0;
    struct { float T[3]; char info[160]; } sens[32]; int nsens = 0;      // the island tunnels' sensors (WorldResident)
    struct { float T[3], ry; char path[160]; } pts[8]; int npts = 0;      // whole courses placed by a point (Rainbow Road)
    swprintf(v->allRoot, 1024, L"%ls", key);
    int cap = 8192; V3Act *act = (V3Act *)malloc((size_t)cap * sizeof(V3Act)); if (!act) return;
    const int HS = 1 << 21; uint64_t *seen = (uint64_t *)calloc(HS, sizeof(uint64_t)); int nseen = 0;   // (name, spot) already taken
    for (int fo = 0; fo < nfold; fo++) {
        wchar_t pat[2300]; swprintf(pat, 2300, L"%ls\\Banc\\%ls\\*.bcett.byml.zs", root, fold[fo]);
        WIN32_FIND_DATAW fd; HANDLE fh = FindFirstFileW(pat, &fd);
        if (fh == INVALID_HANDLE_VALUE) continue;
        do {
            int resident = fo == 0 && !wcsncmp(fd.cFileName, L"WorldResident.", 14);
            wchar_t path[2400]; swprintf(path, 2400, L"%ls\\Banc\\%ls\\%ls", root, fold[fo], fd.cFileName);
            size_t zn; unsigned char *z = VoxReadFile(path, &zn); if (!z) continue;
            size_t n; unsigned char *b = VoxUnzstd(z, zn, &n); free(z); if (!b) continue;
            Byml y; BymlNode r = BymlOpen(&y, b, n), acts = BymlGet(&y, r, "Actors");
            for (int i = 0; i < BymlCount(&y, acts); i++) {
                BymlNode a = BymlAt(&y, acts, i);
                const char *nm = BymlStr(&y, BymlGet(&y, a, "Name"));
                char gclean[96];                                   // (no Name: the Gyaml path's file name)
                if (!nm) { const char *g = BymlStr(&y, BymlGet(&y, a, "Gyaml")); if (!g) continue; const char *sl = strrchr(g, '/');
                           snprintf(gclean, sizeof gclean, "%s", sl ? sl + 1 : g); char *e = strstr(gclean, ".gear__"); if (e) *e = 0; nm = gclean; }
                if (!nm[0]) continue;
                V3Act A; memset(&A, 0, sizeof A); snprintf(A.nm, sizeof A.nm, "%s", nm); A.resident = (unsigned char)resident;
                BymlNode t = BymlGet(&y, a, "Translate"), ro = BymlGet(&y, a, "Rotate"), sc = BymlGet(&y, a, "Scale");
                for (int k = 0; k < 3; k++) { A.T[k] = BymlFloat(BymlAt(&y, t, k), 0); A.R[k] = BymlFloat(BymlAt(&y, ro, k), 0); A.S[k] = 1; }
                if (sc.type == 0xC0) for (int k = 0; k < 3; k++) A.S[k] = BymlFloat(BymlAt(&y, sc, k), 1);
                else if (sc.type) A.S[0] = A.S[1] = A.S[2] = BymlFloat(sc, 1);
                A.gridify = (unsigned char)BymlBool(BymlGet(&y, a, "IsGridify"), 0);
                const char *prim = BymlStr(&y, BymlGet(&y, a, "PrimitiveType")); A.sphere = (unsigned char)(!prim ? 0 : !strcmp(prim, "Sphere") ? 1 : !strncmp(prim, "Cylinder", 8) ? 2 : !strcmp(prim, "Cube") ? 3 : 0);
                if (seen && nseen < HS / 2) {                      // the same thing at the same spot (to 10 cm): once
                    char key[160]; snprintf(key, sizeof key, "%s|%d|%d|%d", A.nm, (int)lroundf(A.T[0] * 10), (int)lroundf(A.T[1] * 10), (int)lroundf(A.T[2] * 10));
                    uint64_t h = 1469598103934665603ULL; for (const char *q = key; *q; q++) { h ^= (unsigned char)*q; h *= 1099511628211ULL; } if (!h) h = 1;
                    unsigned s = (unsigned)(h & (HS - 1)); int dup = 0;
                    while (seen[s]) { if (seen[s] == h) { dup = 1; break; } s = (s + 1) & (HS - 1); }
                    if (dup) continue;
                    seen[s] = h; nseen++;
                }
                if (resident && !strncmp(nm, "SystemObj_Point", 15) && npts < 8) {   // a course placed whole: Dynamic.PrefabPath
                    const char *pp = BymlStr(&y, BymlGet(&y, BymlGet(&y, a, "Dynamic"), "PrefabPath"));
                    if (pp && *pp) { memcpy(pts[npts].T, A.T, sizeof A.T); pts[npts].ry = A.R[1]; snprintf(pts[npts].path, sizeof pts[npts].path, "%s", pp); npts++; }
                }
                if (!strcmp(nm, "SystemObj_IslandTunnelSensor_00") && nsens < 32) {   // an island's way in: Dynamic.IslandInfo
                    const char *ii = BymlStr(&y, BymlGet(&y, BymlGet(&y, a, "Dynamic"), "IslandInfo"));
                    if (ii && *ii) { memcpy(sens[nsens].T, A.T, sizeof A.T); snprintf(sens[nsens].info, sizeof sens[nsens].info, "%s", ii); nsens++; }
                }
                {   const char *wt = BymlStr(&y, BymlGet(&y, BymlGet(&y, a, "Dynamic"), "WTAType"));   // a P-switch's mission
                    if (wt && *wt) {
                        if (v->nwta == capW) { int nc = capW ? capW * 2 : 512; struct V3Wta *nw = (struct V3Wta *)realloc(v->wta, (size_t)nc * sizeof *nw); if (nw) { v->wta = nw; capW = nc; } }
                        if (v->nwta < capW) { struct V3Wta *w = &v->wta[v->nwta++]; memcpy(w->T, A.T, sizeof w->T);
                            const char *sl = strrchr(wt, '/'); snprintf(w->ms, sizeof w->ms, "%s", sl ? sl + 1 : wt); char *d = strchr(w->ms, '.'); if (d) *d = 0; }
                    }
                }
                if (v->nAllAct == cap) { V3Act *na = (V3Act *)realloc(act, (size_t)cap * 2 * sizeof(V3Act)); if (!na) break; act = na; cap *= 2; }
                act[v->nAllAct++] = A;
                V3Name *e = V3NameGet(v, A.nm, 1); if (e) e->count++;
            }
            free(b);
        } while (FindNextFileW(fh, &fd));
        FindClose(fh);
    }
    /* Rainbow Road: WorldResident's SystemObj_PointRainbow_01 has no Translate / Rotate (so 0, 0, 0) and Dynamic.PrefabPath
       "Work/Banc/Scene/Rainbow_00.bcett.json" = Banc\Rainbow_00_Fix.bcett.byml.zs, whose coordinates are therefore the
       world's: the track floats 2,800-5,100 up from just above the bay bridge (x -1,400..800, z 3,200..7,700). Its
       Stage_RainbowGround_A (a full-size low-poly copy of the island, ±27,500 - what the old fall-off glitch landed on)
       isn't drawn: it would cover the real island. Every one of its things is listed as "Rainbow Road: ..." (one group). */
    v->npref = 0;
    for (int k = 0; k < npts; k++) {
        char bn[96]; { const char *sl = strrchr(pts[k].path, '/'); snprintf(bn, sizeof bn, "%s", sl ? sl + 1 : pts[k].path); char *d = strchr(bn, '.'); if (d) *d = 0; }
        static const wchar_t *const fmts[] = { L"%ls\\Banc\\%hs_Fix.bcett.byml.zs", L"%ls\\Banc\\%hs.bcett.byml.zs", L"%ls\\Banc\\Scene\\%hs_Fix.bcett.byml.zs", L"%ls\\Banc\\Scene\\%hs.bcett.byml.zs" };
        unsigned char *z = NULL; size_t zn = 0; wchar_t path[2400];
        for (int f = 0; f < 4 && !z; f++) { swprintf(path, 2400, fmts[f], root, bn); z = VoxReadFile(path, &zn); }
        if (!z) continue;
        if (v->npref < 8) { V3Pref *pf = &v->pref[v->npref++]; swprintf(pf->path, 2400, L"%ls", path); memcpy(pf->T, pts[k].T, sizeof pf->T); pf->ry = pts[k].ry;
                            const wchar_t *fn = wcsrchr(path, L'\\'); swprintf(pf->file, 96, L"%ls", fn ? fn + 1 : path); wchar_t *e = wcsstr(pf->file, L".bcett"); if (e) *e = 0; }
        size_t n; unsigned char *b = VoxUnzstd(z, zn, &n); free(z); if (!b) continue;
        float cr = cosf(pts[k].ry), sr = sinf(pts[k].ry);
        Byml y; BymlNode r = BymlOpen(&y, b, n), acts = BymlGet(&y, r, "Actors");
        for (int i = 0; i < BymlCount(&y, acts); i++) {
            BymlNode a = BymlAt(&y, acts, i);
            const char *nm = BymlStr(&y, BymlGet(&y, a, "Name")); char gclean[96];
            if (!nm) { const char *g = BymlStr(&y, BymlGet(&y, a, "Gyaml")); if (!g) continue; const char *sl = strrchr(g, '/');
                       snprintf(gclean, sizeof gclean, "%s", sl ? sl + 1 : g); char *e = strstr(gclean, ".gear__"); if (e) *e = 0; nm = gclean; }
            if (!nm[0] || (!strncmp(nm, "Stage_", 6) && strstr(nm, "Ground_"))) continue;     // (the low-poly island copy)
            V3Act A; memset(&A, 0, sizeof A); snprintf(A.nm, sizeof A.nm, "%s", nm); A.prefab = 1;
            BymlNode t = BymlGet(&y, a, "Translate"), ro = BymlGet(&y, a, "Rotate"), sc = BymlGet(&y, a, "Scale");
            float L[3]; for (int q = 0; q < 3; q++) { L[q] = BymlFloat(BymlAt(&y, t, q), 0); A.R[q] = BymlFloat(BymlAt(&y, ro, q), 0); A.S[q] = 1; }
            A.T[0] = pts[k].T[0] + L[0] * cr + L[2] * sr; A.T[1] = pts[k].T[1] + L[1]; A.T[2] = pts[k].T[2] - L[0] * sr + L[2] * cr; A.R[1] += pts[k].ry;
            if (sc.type == 0xC0) for (int q = 0; q < 3; q++) A.S[q] = BymlFloat(BymlAt(&y, sc, q), 1);
            else if (sc.type) A.S[0] = A.S[1] = A.S[2] = BymlFloat(sc, 1);
            const char *prim = BymlStr(&y, BymlGet(&y, a, "PrimitiveType")); A.sphere = (unsigned char)(!prim ? 0 : !strcmp(prim, "Sphere") ? 1 : !strncmp(prim, "Cylinder", 8) ? 2 : !strcmp(prim, "Cube") ? 3 : 0);
            if (v->nAllAct == cap) { V3Act *na = (V3Act *)realloc(act, (size_t)cap * 2 * sizeof(V3Act)); if (!na) break; act = na; cap *= 2; }
            act[v->nAllAct++] = A;
            V3Name *e = V3NameGet(v, A.nm, 1); if (e) e->count++;
        }
        free(b);
    }
    // foliage: trees, bushes, grass tufts, stones, flowers... (MKW: ~59,000) aren't in the Banc placement files but in
    // Foliage\<scene>\FoliageInstance.byml - an array of { actor_name, pos, rot (radians), scale, guid, ... }.
    // (FoliageImpostor.byml = the far-off stand-ins of some of the same ones, same guids: not read.)
    {   const wchar_t *sc = !wcsncmp(fold[0], L"World_", 6) ? fold[0] + 6 : fold[0];
        wchar_t fp[2300]; swprintf(fp, 2300, L"%ls\\Foliage\\%ls\\FoliageInstance.byml", root, sc);
        size_t zn; unsigned char *z = VoxReadFile(fp, &zn);
        if (!z) { swprintf(fp, 2300, L"%ls\\Foliage\\%ls\\FoliageInstance.byml.zs", root, sc); z = VoxReadFile(fp, &zn); }
        size_t n = 0; unsigned char *b = z ? VoxUnzstd(z, zn, &n) : NULL; free(z);
        if (b) {
            Byml y; BymlNode r = BymlOpen(&y, b, n);
            int cnt = BymlCount(&y, r);
            for (int i = 0; i < cnt; i++) {
                BymlNode a = BymlAt(&y, r, i);
                const char *nm = BymlStr(&y, BymlGet(&y, a, "actor_name")); if (!nm || !nm[0]) continue;
                V3Act A; memset(&A, 0, sizeof A); snprintf(A.nm, sizeof A.nm, "%s", nm);
                BymlNode t = BymlGet(&y, a, "pos"), ro = BymlGet(&y, a, "rot"), scl = BymlGet(&y, a, "scale");
                for (int k = 0; k < 3; k++) { A.T[k] = BymlFloat(BymlAt(&y, t, k), 0); A.R[k] = BymlFloat(BymlAt(&y, ro, k), 0); A.S[k] = scl.type == 0xC0 ? BymlFloat(BymlAt(&y, scl, k), 1) : 1; }
                if (v->nAllAct == cap) { V3Act *na = (V3Act *)realloc(act, (size_t)cap * 2 * sizeof(V3Act)); if (!na) break; act = na; cap *= 2; }
                act[v->nAllAct++] = A;
                V3Name *e = V3NameGet(v, A.nm, 1); if (e) e->count++;
            }
            free(b);
        }
    }
    free(seen);
    v->allAct = act;
    /* the islands: small areas of their own (Banc\Island_<name>.bcett.byml.zs and its _Fix), entered by a tunnel.
       The sensor's IslandInfo (general_format: Gyml/IslandInfo/<x>.game__IslandInfo.bgyml) names the island's Banc
       ("Work/Banc/Scene/Island_ChocoMountain_00.bcett.json"). Their actors have the island's own coordinates, so
       they're kept apart (by the game's Hash, which the collectible lists use as BancId) and shown at the way in. */
    // each sensor's island: its IslandInfo's Banc ("Work/Banc/Scene/Island_ChocoMountain_00.bcett.json")
    char sisl[32][64]; for (int k = 0; k < nsens; k++) sisl[k][0] = 0;
    if (nsens) V3GenArc(v);
    for (int k = 0; k < nsens; k++) {
        char mem[200]; V3GymlMember(sens[k].info, mem, sizeof mem);
        size_t gn; const unsigned char *g = V3SarcGet(v->genArc, v->genArcN, mem, &gn);
        const char *bn = NULL; Byml gy;
        if (g) { BymlNode gr = BymlOpen(&gy, g, gn); bn = BymlStr(&gy, BymlGet(&gy, gr, "Banc")); }
        if (!bn) bn = sens[k].info;                                   // (else the IslandInfo's own name: "Chocomountain_00")
        const char *sl = strrchr(bn, '/'); snprintf(sisl[k], sizeof sisl[k], "%s", sl ? sl + 1 : bn); char *d = strchr(sisl[k], '.'); if (d) *d = 0;
    }
    // every island file (Banc\Island_<name>.bcett.byml.zs and its _Fix), matched to its sensor by name (case and the
    // "Island_" prefix ignored); an island whose way in isn't found keeps no position
    wchar_t ipat[2300]; swprintf(ipat, 2300, L"%ls\\Banc\\Island_*.bcett.byml.zs", root);
    WIN32_FIND_DATAW ifd; HANDLE ifh = FindFirstFileW(ipat, &ifd);
    if (ifh != INVALID_HANDLE_VALUE) do {
        char isl[64]; snprintf(isl, sizeof isl, "%ls", ifd.cFileName); { char *d = strstr(isl, ".bcett"); if (d) *d = 0; }
        size_t il = strlen(isl); if (il > 4 && !_stricmp(isl + il - 4, "_Fix")) isl[il - 4] = 0;
        const char *ib = !_strnicmp(isl, "Island_", 7) ? isl + 7 : isl;
        int ks = -1;
        for (int k = 0; k < nsens && ks < 0; k++) { const char *sb = !_strnicmp(sisl[k], "Island_", 7) ? sisl[k] + 7 : sisl[k]; if (!_stricmp(sb, ib)) ks = k; }
        wchar_t path[2400]; swprintf(path, 2400, L"%ls\\Banc\\%ls", root, ifd.cFileName);
        size_t zn; unsigned char *z = VoxReadFile(path, &zn); if (!z) continue;
        size_t n; unsigned char *b = VoxUnzstd(z, zn, &n); free(z); if (!b) continue;
        Byml y; BymlNode r = BymlOpen(&y, b, n), acts = BymlGet(&y, r, "Actors");
        /* drawn under its way in (user .241, option 2): the island's own objects, offset so the island's highest point sits
           60 m below the tunnel sensor - the place is OURS (the game loads an island as a scene of its own, never in the
           world). One entry per island, "Island: <name>", unticked at first. The _Fix file wins over the plain one. */
        int fixToo = 0;
        if (!wcsstr(ifd.cFileName, L"_Fix")) { wchar_t fx[2400]; swprintf(fx, 2400, L"%ls", path); wchar_t *d = wcsstr(fx, L".bcett"); if (d) { wmemmove(d + 4, d, wcslen(d) + 1); memcpy(d, L"_Fix", 4 * sizeof(wchar_t)); fixToo = GetFileAttributesW(fx) != INVALID_FILE_ATTRIBUTES; } }
        if (ks >= 0 && !fixToo && v->nislName < 32) {
            int ii = v->nislName++; snprintf(v->islName[ii], sizeof v->islName[ii], "%s", ib);
            float top = -1e30f;
            for (int i = 0; i < BymlCount(&y, acts); i++) { BymlNode tr = BymlGet(&y, BymlAt(&y, acts, i), "Translate"); if (tr.type) { float ty = BymlFloat(BymlAt(&y, tr, 1), 0); if (ty > top) top = ty; } }
            if (top < -1e29f) top = 0;
            float O[3] = { sens[ks].T[0], sens[ks].T[1] - 60 - top, sens[ks].T[2] }, turn = 0;
            for (size_t q = 0; q < sizeof kIslandMove / sizeof kIslandMove[0]; q++)
                if (!_stricmp(kIslandMove[q].island, ib)) { O[0] += kIslandMove[q].dx; O[1] += kIslandMove[q].dy; O[2] += kIslandMove[q].dz; turn = -kIslandMove[q].turn * 3.14159265f / 180; }
            v->islPos[ii][0] = sens[ks].T[0]; v->islPos[ii][1] = sens[ks].T[1]; v->islPos[ii][2] = sens[ks].T[2]; v->islPos[ii][3] = O[1];
            for (int i = 0; i < BymlCount(&y, acts); i++) {
                BymlNode a = BymlAt(&y, acts, i);
                const char *nm = BymlStr(&y, BymlGet(&y, a, "Name")); char gclean[96];
                if (!nm) { const char *g = BymlStr(&y, BymlGet(&y, a, "Gyaml")); if (!g) continue; const char *sl = strrchr(g, '/');
                           snprintf(gclean, sizeof gclean, "%s", sl ? sl + 1 : g); char *e = strstr(gclean, ".gear__"); if (e) *e = 0; nm = gclean; }
                if (!nm[0]) continue;
                V3Act A; memset(&A, 0, sizeof A); snprintf(A.nm, sizeof A.nm, "%s", nm); A.prefab = 2; A.isl = (unsigned char)(ii + 1);
                BymlNode t = BymlGet(&y, a, "Translate"), ro = BymlGet(&y, a, "Rotate"), sc = BymlGet(&y, a, "Scale");
                for (int q = 0; q < 3; q++) { A.T[q] = O[q] + BymlFloat(BymlAt(&y, t, q), 0); A.R[q] = BymlFloat(BymlAt(&y, ro, q), 0); A.S[q] = 1; }
                if (turn != 0) {                    // turned about the island's origin (each thing's own rotation turned with it)
                    float lx = A.T[0] - O[0], lz = A.T[2] - O[2], c = cosf(turn), sn = sinf(turn);
                    A.T[0] = O[0] + lx * c + lz * sn; A.T[2] = O[2] - lx * sn + lz * c; V3TurnRotY(A.R, turn);
                }
                if (sc.type == 0xC0) for (int q = 0; q < 3; q++) A.S[q] = BymlFloat(BymlAt(&y, sc, q), 1);
                else if (sc.type) A.S[0] = A.S[1] = A.S[2] = BymlFloat(sc, 1);
                const char *prim = BymlStr(&y, BymlGet(&y, a, "PrimitiveType")); A.sphere = (unsigned char)(!prim ? 0 : !strcmp(prim, "Sphere") ? 1 : !strncmp(prim, "Cylinder", 8) ? 2 : !strcmp(prim, "Cube") ? 3 : 0);
                if (v->nAllAct == cap) { V3Act *na = (V3Act *)realloc(act, (size_t)cap * 2 * sizeof(V3Act)); if (!na) break; act = na; cap *= 2; v->allAct = act; }
                act[v->nAllAct++] = A;
                V3NameGet(v, A.nm, 1);                          // (not counted: an island's things don't change the world's "how many placed")
            }
        }
        for (int i = 0; i < BymlCount(&y, acts); i++) {
            BymlNode a = BymlAt(&y, acts, i);
            uint64_t hh = BymlU64(&y, BymlGet(&y, a, "Hash"), 0); if (!hh) continue;
            const char *nm = BymlStr(&y, BymlGet(&y, a, "Name")); char gclean[96];
            if (!nm) { const char *g = BymlStr(&y, BymlGet(&y, a, "Gyaml")); if (!g) continue; const char *sl = strrchr(g, '/');   // (no Name: the Gyaml's file name)
                       snprintf(gclean, sizeof gclean, "%s", sl ? sl + 1 : g); char *e2 = strchr(gclean, '.'); if (e2) *e2 = 0; nm = gclean; }
            if (v->nisl == capI) { int nc = capI ? capI * 2 : 256; struct V3Isl *ni = (struct V3Isl *)realloc(v->isl, (size_t)nc * sizeof *ni); if (!ni) break; v->isl = ni; capI = nc; }
            struct V3Isl *e = &v->isl[v->nisl++]; e->hash = hh; e->noPos = ks < 0;
            {   BymlNode tr = BymlGet(&y, a, "Translate"); for (int q = 0; q < 3; q++) e->LT[q] = BymlFloat(BymlAt(&y, tr, q), 0); }   // (its own coordinates)
            if (ks >= 0) memcpy(e->T, sens[ks].T, sizeof e->T); else e->T[0] = e->T[1] = e->T[2] = 0;
            snprintf(e->nm, sizeof e->nm, "%s", nm); snprintf(e->island, sizeof e->island, "%ls", ifd.cFileName); { char *d = strstr(e->island, ".bcett"); if (d) *d = 0; }
            e->ms[0] = 0;
            const char *wt = BymlStr(&y, BymlGet(&y, BymlGet(&y, a, "Dynamic"), "WTAType"));
            if (wt && *wt) { const char *sl = strrchr(wt, '/'); snprintf(e->ms, sizeof e->ms, "%s", sl ? sl + 1 : wt); char *d = strchr(e->ms, '.'); if (d) *d = 0; }
        }
        free(b);
    } while (FindNextFileW(ifh, &ifd));
    if (ifh != INVALID_HANDLE_VALUE) FindClose(ifh);
    v->allAct = act;                                       // (the islands' things may have grown it)
}
// the invisible areas: list entry for an area object (NULL: not an area); *shown: ticked at first
static int V3AreaKnown(const char *nm) {                 // the area kinds that come first (and get their own colours)
    static const char *const k[] = { "SystemObj_WorldEndArea_00", "SystemObj_RescueArea_00", "SystemObj_ValleyArea_00", "SystemObj_RideKeepOutArea_00",
                                     "Area_CourseAreaCube", "Area_CourseAreaSphere", "SystemObj_GlideArea_00", "SystemObj_WaterShallowArea_00" };
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) if (!strcmp(nm, k[i])) return 1;
    return 0;
}
// an invisible area's list entry, by its game name without the prefix and "_00" ("Area: WorldEndArea"); NULL: not an
// area. *shown: ticked at first (only the free-roam out of bounds)
static const char *V3AreaLabel(const char *nm, int *shown, char buf[40]) {
    if (!((!strncmp(nm, "SystemObj_", 10) || !strncmp(nm, "Area_", 5)) && strstr(nm, "Area"))) return NULL;
    const char *s = strchr(nm, '_') + 1; char t[40]; snprintf(t, sizeof t, "%s", s);
    size_t L = strlen(t); if (L > 3 && !strcmp(t + L - 3, "_00")) t[L - 3] = 0;
    snprintf(buf, 40, "Area: %s", t);
    if (shown) *shown = !strcmp(nm, "SystemObj_WorldEndArea_00");
    return buf;
}
// an area's drawing (user 29 Nov): see-through (0, as before), solid (1), or only coloured lines where it meets the ground
// (2) - kept by name, so it stays through reloads and walking's tiles
static int V3AreaModeName(const V3 *v, const char *n) {
    if (strncmp(n, "Area:", 5)) return 0;
    for (int i = 0; i < v->nam; i++) if (!strcmp(v->amName[i], n)) return v->amMode[i];
    return 0;
}
static int V3AreaModeOfMat(const V3 *v, int k) { return k >= 0 && k < v->part.nmat && k < VOX_MAXMAT ? V3AreaModeName(v, v->part.matName[k]) : 0; }
static void V3AreaModeSet(V3 *v, const char *n, int m) {
    for (int i = 0; i < v->nam; i++) if (!strcmp(v->amName[i], n)) { v->amMode[i] = (unsigned char)m; return; }
    if (v->nam < 256 && m) { snprintf(v->amName[v->nam], VOX_MATN, "%s", n); v->amMode[v->nam++] = (unsigned char)m; }
}
static void V3AglAdd(V3 *v, const float a[3], const float b[3], int mat) {
    if (v->nagl == v->capAgl) {
        size_t nc = v->capAgl ? v->capAgl * 2 : 4096;
        float *np = (float *)realloc(v->agl, nc * 6 * sizeof(float)); if (!np) return; v->agl = np;
        unsigned short *nm = (unsigned short *)realloc(v->aglMat, nc * sizeof(unsigned short)); if (!nm) return; v->aglMat = nm;
        v->capAgl = nc;
    }
    memcpy(v->agl + v->nagl * 6, a, 12); memcpy(v->agl + v->nagl * 6 + 3, b, 12); v->aglMat[v->nagl++] = (unsigned short)mat;
}
// the lines where the areas drawn as "lines on the ground" meet it: for each such area's shapes, how far inside the shape
// each ground point is (box: the largest of |x|, |y|, |z| in the shape's own space, less 1; ball: its length less 1;
// cylinder: round in x / z, 2 high), then the edge between inside and out across the ground's squares (marching squares),
// at the ground's own height (a little above). Normal 3D view (not walking's tiles).
static void V3AreaLines(V3 *v) {
    v->nagl = 0;
    VoxPart *p = &v->part;
    int G = p->gridW; if (G < 2 || !p->tv || !v->allAct || (size_t)G * G > p->ntv || v->walk) return;
    int any = 0; for (int i = 0; i < v->nam; i++) if (v->amMode[i] == 2) any = 1;
    if (!any) return;
    float half = p->terrWorld[3] * p->terrWorld[2] / 2, x0 = p->tv[0], z0 = p->tv[2];
    float sx = p->tv[3] - p->tv[0], sz = p->tv[(size_t)G * 3 + 2] - p->tv[2];
    if (!(sx > 0) || !(sz > 0)) return;
    float lift = sx * 0.05f + 0.2f;
    // the top of what's drawn at each ground point (user .256: cliffs and other things on the ground were missed): every
    // shown triangle except areas / markers, sampled at the ground's points inside it - the highest wins
    float *top = (float *)malloc((size_t)G * G * sizeof(float));
    if (!top) return;
    for (size_t i = 0; i < (size_t)G * G; i++) top[i] = p->tv[i * 3 + 1];
    for (size_t t = 0; t < p->nti; t++) {
        unsigned m = p->tmat[t]; if (m >= VOX_MAXMAT || v->hidden[m] || v->waterBlend[m] == 2) continue;
        const float *A = p->tv + (size_t)p->ti[t * 3] * 3, *B = p->tv + (size_t)p->ti[t * 3 + 1] * 3, *C = p->tv + (size_t)p->ti[t * 3 + 2] * 3;
        float mnx = fminf(A[0], fminf(B[0], C[0])), mxx = fmaxf(A[0], fmaxf(B[0], C[0])), mnz = fminf(A[2], fminf(B[2], C[2])), mxz = fmaxf(A[2], fmaxf(B[2], C[2]));
        int ca = (int)ceilf((mnx - x0) / sx), cb2 = (int)floorf((mxx - x0) / sx), ra = (int)ceilf((mnz - z0) / sz), rb = (int)floorf((mxz - z0) / sz);
        if (ca < 0) ca = 0; if (ra < 0) ra = 0; if (cb2 > G - 1) cb2 = G - 1; if (rb > G - 1) rb = G - 1;
        if (cb2 < ca || rb < ra) continue;
        float den = (B[2] - C[2]) * (A[0] - C[0]) + (C[0] - B[0]) * (A[2] - C[2]);
        if (fabsf(den) < 1e-9f) continue;                  // (seen edge-on from above: walls - their tops come from the faces round them)
        for (int r = ra; r <= rb; r++) for (int c = ca; c <= cb2; c++) {
            float px = x0 + c * sx, pz = z0 + r * sz;
            float a = ((B[2] - C[2]) * (px - C[0]) + (C[0] - B[0]) * (pz - C[2])) / den, b = ((C[2] - A[2]) * (px - C[0]) + (A[0] - C[0]) * (pz - C[2])) / den, cc = 1 - a - b;
            if (a < -1e-4f || b < -1e-4f || cc < -1e-4f) continue;
            float y = a * A[1] + b * B[1] + cc * C[1]; size_t gi = (size_t)r * G + c;
            if (y > top[gi]) top[gi] = y;
        }
    }
    float *f = NULL; size_t capf = 0;
    for (int i = 0; i < v->nAllAct; i++) {
        const V3Act *A = &v->allAct[i]; if (A->isl) continue;
        int shown = 0; char abuf[40]; const char *label = V3AreaLabel(A->nm, &shown, abuf);
        if (!label || V3AreaModeName(v, label) != 2) continue;
        int mat = -1; for (int k = 0; k < p->nmat && k < VOX_MAXMAT; k++) if (!strcmp(p->matName[k], label)) { mat = k; break; }
        if (mat < 0) continue;
        float S[3] = { A->S[0], A->S[1], A->S[2] }; if (!(S[0] > 0) || !(S[1] > 0) || !(S[2] > 0)) continue;
        float T[3] = { A->T[0] + half, A->T[1], A->T[2] + half }, reach = fmaxf(S[0], fmaxf(S[1], S[2])) * 1.8f;
        int c0 = (int)floorf((T[0] - reach - x0) / sx) - 1, c1 = (int)ceilf((T[0] + reach - x0) / sx) + 1;
        int r0 = (int)floorf((T[2] - reach - z0) / sz) - 1, r1 = (int)ceilf((T[2] + reach - z0) / sz) + 1;
        if (c0 < 0) c0 = 0; if (r0 < 0) r0 = 0; if (c1 > G - 1) c1 = G - 1; if (r1 > G - 1) r1 = G - 1;
        if (c1 <= c0 || r1 <= r0) continue;
        int W = c1 - c0 + 1, H = r1 - r0 + 1; size_t need = (size_t)W * H;
        if (need > capf) { float *nf = (float *)realloc(f, need * sizeof(float)); if (!nf) break; f = nf; capf = need; }
        float cx = cosf(A->R[0]), snx = sinf(A->R[0]), cy = cosf(A->R[1]), sny = sinf(A->R[1]), cz = cosf(A->R[2]), snz = sinf(A->R[2]);
        for (int r = 0; r < H; r++) for (int c = 0; c < W; c++) {
            const float *P = p->tv + ((size_t)(r0 + r) * G + (c0 + c)) * 3;
            float x = P[0] - T[0], y = top[(size_t)(r0 + r) * G + (c0 + c)] - T[1], z = P[2] - T[2];
            float xa = x * cz + y * snz, ya = -x * snz + y * cz;                 // undo Z, then Y, then X (the shape: X, Y, Z)
            float xb = xa * cy - z * sny, zb = xa * sny + z * cy;
            float yc = ya * cx + zb * snx, zc = -ya * snx + zb * cx;
            float lx = xb / S[0], ly = yc / S[1], lz = zc / S[2], d;
            if (A->sphere == 1) d = sqrtf(lx * lx + ly * ly + lz * lz) - 1;
            else if (A->sphere == 2) d = fmaxf(sqrtf(lx * lx + lz * lz), fabsf(ly)) - 1;
            else d = fmaxf(fabsf(lx), fmaxf(fabsf(ly), fabsf(lz))) - 1;
            f[(size_t)r * W + c] = d;
        }
        for (int r = 0; r + 1 < H; r++) for (int c = 0; c + 1 < W; c++) {
            const int cr[4][2] = { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 1, 0 } };   // (corners round the square)
            float d[4], P[4][3]; int in = 0;
            for (int q = 0; q < 4; q++) {
                d[q] = f[(size_t)(r + cr[q][0]) * W + c + cr[q][1]];
                memcpy(P[q], p->tv + ((size_t)(r0 + r + cr[q][0]) * G + (c0 + c + cr[q][1])) * 3, 12);
                P[q][1] = top[(size_t)(r0 + r + cr[q][0]) * G + (c0 + c + cr[q][1])];   // (the top of what's drawn there)
                if (d[q] <= 0) in |= 1 << q;
            }
            if (!in || in == 15) continue;
            float X[4][3]; int nx = 0;
            for (int q = 0; q < 4 && nx < 4; q++) {                              // where each side crosses
                int q2 = (q + 1) & 3; if ((d[q] <= 0) == (d[q2] <= 0)) continue;
                float t = d[q] / (d[q] - d[q2]);
                for (int k = 0; k < 3; k++) X[nx][k] = P[q][k] + (P[q2][k] - P[q][k]) * t;
                X[nx][1] += lift; nx++;
            }
            if (nx >= 2) V3AglAdd(v, X[0], X[1], mat);
            if (nx == 4) V3AglAdd(v, X[2], X[3], mat);
        }
    }
    free(f); free(top);
}
// list entry for an object drawn as one piece: "Props: Coin" (CmnObj_), "Other: EffectObj Steam" (any other kind);
// once 'full' the rest share "Props: other" / "Other: other"
// an object drawn as itself: "Props: Coin000_A" (CmnObj_), "Other: EffectObj_WarioStadiumEngineSteam" (any other
// kind); once 'full' the rest share "Props: other" / "Other: other"
static void V3GenericKind(const char *nm, int full, char *out, size_t n) {
    int cmn = !strncmp(nm, "CmnObj_", 7);
    if (full) { snprintf(out, n, cmn ? "Object: other" : "Other: other"); return; }
    char s[VOX_MATN]; V3ObjShort(nm, s, sizeof s);
    snprintf(out, n, !strncmp(nm, "CmnObj_SFC", 10) ? "Surface: %s" : cmn ? "Object: %s" : "Other: %s", s);   // (SFC...: surfaces)
}
/* ---- which model the game gives a placed object: its settings (System\GymlArchive\actor_general_format...sarc.zs,
   Gyml/ActorGParam/<name>.gear__ActorGParam.bgyml; follow "$parent" until one has Components.ModelInfoRef) ->
   that model info (modelinfo_general_format...sarc.zs, Gyml/Component/ModelInfoGParam/...; follow "$parent" until one
   has ModelResource) -> its first Fmdb "Work/Model/CmnObj/CmnObj_MissionGate000/output/CmnObj_MissionGate000_S.fmdb"
   = Model\CmnObj_MissionGate000.CmnObj_MissionGate000_S.bfres.zs. (CmnObj_MissionGate001_S_00 has no model of its
   own: its parent is MissionGate000_S.) The two archives are read once and kept. */
// a SARC member by name: binary search of the archive's name-hash table (no copy; NULL if not there)
static const unsigned char *V3SarcGet(const unsigned char *s, size_t sn, const char *name, size_t *outN) {
    if (!s || sn < 0x20 || memcmp(s, "SARC", 4)) return NULL;
    uint32_t dataOff = ArcRd32(s + 0x0C); size_t o = s[4] | (s[5] << 8);
    if (o + 12 > sn || memcmp(s + o, "SFAT", 4)) return NULL;
    int nf = s[o + 6] | (s[o + 7] << 8); uint32_t mult = ArcRd32(s + o + 8);
    size_t ents = o + 12, names = ents + (size_t)nf * 16 + 8;
    uint32_t h = 0; for (const unsigned char *c = (const unsigned char *)name; *c; c++) h = h * mult + (uint32_t)(signed char)*c;
    int lo = 0, hi = nf - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2; const unsigned char *e = s + ents + (size_t)mid * 16; uint32_t eh = ArcRd32(e);
        if (eh < h) lo = mid + 1; else if (eh > h) hi = mid - 1;
        else {
            for (int f = mid; f >= 0 && ArcRd32(s + ents + (size_t)f * 16) == h; f--)        // (equal hashes: check the names)
                {
                    const unsigned char *e2 = s + ents + (size_t)f * 16; uint32_t attr = ArcRd32(e2 + 4), st = ArcRd32(e2 + 8), en = ArcRd32(e2 + 12);
                    size_t no = names + (size_t)(attr & 0xFFFFFF) * 4;
                    if ((attr >> 24) && no < sn && !strcmp((const char *)s + no, name) && (size_t)dataOff + en <= sn && en >= st) { *outN = en - st; return s + dataOff + st; }
                }
            for (int f = mid + 1; f < nf && ArcRd32(s + ents + (size_t)f * 16) == h; f++) {
                const unsigned char *e2 = s + ents + (size_t)f * 16; uint32_t attr = ArcRd32(e2 + 4), st = ArcRd32(e2 + 8), en = ArcRd32(e2 + 12);
                size_t no = names + (size_t)(attr & 0xFFFFFF) * 4;
                if ((attr >> 24) && no < sn && !strcmp((const char *)s + no, name) && (size_t)dataOff + en <= sn && en >= st) { *outN = en - st; return s + dataOff + st; }
            }
            return NULL;
        }
    }
    return NULL;
}
// the newest copy of System\GymlArchive\<kind>_general_format.Product_*.sarc.zs (updates first), unpacked
static unsigned char *V3ReadGymlArc(V3 *v, const char *kind, size_t *n) {
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
    *n = 0;
    for (int r = 0; r < nr; r++) {                           // (own, updates, base, DLCs - .298: this went backwards)
        wchar_t pat[1200]; swprintf(pat, 1200, L"%ls\\System\\GymlArchive\\%hs%hsgeneral_format.Product_*.sarc.zs", roots[r], kind, *kind ? "_" : "");   // ("": general_format...)
        WIN32_FIND_DATAW fd; HANDLE fh = FindFirstFileW(pat, &fd); if (fh == INVALID_HANDLE_VALUE) continue;
        wchar_t best[300] = L""; do { if (wcscmp(fd.cFileName, best) > 0) swprintf(best, 300, L"%ls", fd.cFileName); } while (FindNextFileW(fh, &fd));
        FindClose(fh);
        wchar_t p[1600]; swprintf(p, 1600, L"%ls\\System\\GymlArchive\\%ls", roots[r], best);
        size_t zn; unsigned char *z = ArcReadAll(p, &zn); if (!z) continue;
        unsigned char *s = ArcUnzstd(z, zn, n);
        if (s && *n >= 4 && !memcmp(s, "SARC", 4)) return s;
        free(s); *n = 0;
    }
    return NULL;
}
// "Work/Gyml/X/Y.gear__Z.gyml" -> the archive member "Gyml/X/Y.gear__Z.bgyml"
static void V3GymlMember(const char *ref, char *out, size_t n) {
    snprintf(out, n, "%s", !strncmp(ref, "Work/", 5) ? ref + 5 : ref);
    size_t L = strlen(out); if (L > 5 && !strcmp(out + L - 5, ".gyml") && L + 2 < n) { memmove(out + L - 4, out + L - 5, 6); out[L - 4] = 'b'; }
}
// the model the game gives object 'actor': proj + fmdb ("CmnObj_MissionGate000", "CmnObj_MissionGate000_S"); 0 if unknown
static int V3ActorModelFile(V3 *v, const char *actor, char *proj, size_t pn, char *fmdb, size_t fn) {
    if (!v->gyArcTried) { v->gyArcTried = 1; v->actArc = V3ReadGymlArc(v, "actor", &v->actArcN); v->miArc = V3ReadGymlArc(v, "modelinfo", &v->miArcN); }
    if (!v->actArc || !v->miArc) return 0;
    char mem[512]; snprintf(mem, sizeof mem, "Gyml/ActorGParam/%s.gear__ActorGParam.bgyml", actor);
    char mi[512] = "";
    for (int depth = 0; depth < 10 && !mi[0]; depth++) {      // the actor, then its parents, until one names its model info
        size_t n; const unsigned char *b = V3SarcGet(v->actArc, v->actArcN, mem, &n); if (!b) return 0;
        Byml y; BymlNode r = BymlOpen(&y, b, n);
        const char *ref = BymlStr(&y, BymlGet(&y, BymlGet(&y, r, "Components"), "ModelInfoRef"));
        if (ref && *ref) { V3GymlMember(ref, mi, sizeof mi); break; }
        const char *par = BymlStr(&y, BymlGet(&y, r, "$parent")); if (!par || !*par) return 0;
        V3GymlMember(par, mem, sizeof mem);
    }
    if (!mi[0]) return 0;
    for (int depth = 0; depth < 10; depth++) {                // the model info, then its parents, until one has a model
        size_t n; const unsigned char *b = V3SarcGet(v->miArc, v->miArcN, mi, &n); if (!b) return 0;
        Byml y; BymlNode r = BymlOpen(&y, b, n);
        BymlNode res = BymlGet(&y, r, "ModelResource");
        if (res.type && BymlCount(&y, res) > 0) {
            const char *f = BymlStr(&y, BymlGet(&y, BymlAt(&y, res, 0), "Fmdb")); if (!f) return 0;
            const char *out = strstr(f, "/output/"); const char *base = strrchr(f, '/');
            if (!out || !base) return 0;
            const char *ps = out; while (ps > f && ps[-1] != '/') ps--;               // the folder before /output/
            snprintf(proj, pn, "%.*s", (int)(out - ps), ps);
            snprintf(fmdb, fn, "%s", base + 1); char *dot = strrchr(fmdb, '.'); if (dot) *dot = 0;
            return proj[0] && fmdb[0];
        }
        const char *par = BymlStr(&y, BymlGet(&y, r, "$parent")); if (!par || !*par) return 0;
        V3GymlMember(par, mi, sizeof mi);
    }
    return 0;
}
// model file of an object name: Model\<base>.<base>_<variant>.bfres.zs (name <base>_<variant>[_00]), else
// Model\<name>.<name>.bfres.zs; far: the lighter _Far version when there is one. 0 if there's none.
static int V3ModelPath(V3 *v, const wchar_t *root, const char *nm, int useFar, wchar_t *mp, size_t mpn) {
    char pj[160], fm[160];                                     // first: the model the game's own settings give it
    if (v && V3ActorModelFile(v, nm, pj, sizeof pj, fm, sizeof fm)) {
        if (useFar) { swprintf(mp, mpn, L"%ls\\Model\\%hs.%hs_Far.bfres.zs", root, pj, fm); if (GetFileAttributesW(mp) != INVALID_FILE_ATTRIBUTES) return 1; }
        swprintf(mp, mpn, L"%ls\\Model\\%hs.%hs.bfres.zs", root, pj, fm); if (GetFileAttributesW(mp) != INVALID_FILE_ATTRIBUTES) return 1;
    }
    char base[200]; snprintf(base, sizeof base, "%s", nm);
    size_t L = strlen(base); if (L > 5 && !strcmp(base + L - 3, "_00")) base[L -= 3] = 0;
    char *us = strrchr(base, '_');
    if (us) {
        char variant[40]; snprintf(variant, sizeof variant, "%s", us + 1); *us = 0;
        if (useFar) { swprintf(mp, mpn, L"%ls\\Model\\%hs.%hs_%hs_Far.bfres.zs", root, base, base, variant); if (GetFileAttributesW(mp) != INVALID_FILE_ATTRIBUTES) return 1; }
        swprintf(mp, mpn, L"%ls\\Model\\%hs.%hs_%hs.bfres.zs", root, base, base, variant); if (GetFileAttributesW(mp) != INVALID_FILE_ATTRIBUTES) return 1;
    }
    swprintf(mp, mpn, L"%ls\\Model\\%hs.%hs.bfres.zs", root, nm, nm); if (GetFileAttributesW(mp) != INVALID_FILE_ATTRIBUTES) return 1;
    mp[0] = 0; return 0;
}
static void V3AddMarker(V3 *v, VoxPart *p, const float *T, float half, const char *ent);
static int V3AddShape(V3 *v, const V3Act *A, const char *label, int shown);
static const char *V3PieceKind(const char *shape);
static void V3PieceEntry(const char *shape, char *out, size_t n);
static void V3CollectPoints(V3 *v);
static void V3AddSurfaceObjects(V3 *v) {
    VoxPart *p = &v->part;
    if (!(p->terrWorld[2] > 0) || p->gridW < 2) return;

    wchar_t root[2100]; swprintf(root, 2100, L"%ls", v->dir);
    if (!V3SceneRoot(root)) return;                                                    // ...\romfs
    float ws = p->terrWorld[2], half = p->terrWorld[3] * ws / 2;               // world -> terrain part coordinates: + half
    int whole = !(p->terrArea[2] > 0);
    int sparse = whole && !v->resFull;      // the whole map at low / high resolution: big and rare objects only (full: everything, as walking at 16000)
    float ax0 = -1e30f, az0 = -1e30f, ax1 = 1e30f, az1 = 1e30f;                 // an area view: only what's inside it
    if (!whole) { ax0 = (p->terrArea[0] - p->terrWorld[0]) * ws; az0 = (p->terrArea[1] - p->terrWorld[1]) * ws; ax1 = ax0 + p->terrArea[2] * ws; az1 = az0 + p->terrArea[2] * ws; }
    V3Stage(v, L"Reading the placed objects...", 150);
    V3GatherActors(v, root);
    if (!v->allAct || !v->names) return;
    V3CollectPoints(v);                                  // (the collectibles: drawn by V3AddCollectibles)
    for (int i = 0; i < v->capNames; i++) { v->names[i].ent[0] = v->names[i].why[0] = 0; v->names[i].ci = -1; }   // this load's record
    // the list holds VOX_MAXMAT entries: keep room for the areas (added after this) and the ground pieces' kinds; past
    // 'budget' objects share "Props: other" / "Other: other" / "<kind>: other parts"
    int nAreaKinds = 0;
    {   char seenA[64][40]; int ns = 0;
        for (int i = 0; i < v->capNames; i++) {
            if (!v->names[i].nm[0]) continue;
            int sh; char ab[40]; const char *l = V3AreaLabel(v->names[i].nm, &sh, ab); if (!l) continue;
            int q = 0; while (q < ns && strcmp(seenA[q], l)) q++;
            if (q == ns && ns < 64) snprintf(seenA[ns++], 40, "%s", l);
        }
        nAreaKinds = ns;
    }
    int budget = VOX_MAXMAT - 2 - (nAreaKinds < 60 ? nAreaKinds : 60) - 24;
    const V3Act *act = v->allAct; int nact = v->nAllAct;
    /* What's drawn (everything placed in the two folders gets a list entry or a reason in the name record):
       - areas: by V3AddAreas;  - WorldResident's special surfaces (lava, water...), cliffs / ice / courses / landmarks;
       - everything else with a model: "Object: <name>" (CmnObj_) / "Other: <kind>" - in full-detail areas all of them,
         on the whole map the large ones (25 m across or more) and the rare ones (30 or fewer in the world);
       - no model: a small marker, "Marker: <name>" (full-detail areas, hidden at first). */
    V3LoadJob *cache = (V3LoadJob *)calloc(4096, sizeof *cache); int ncache = 0;
    float *crad = (float *)calloc(4096, sizeof(float));
    if (!cache || !crad) { free(cache); free(crad); return; }
    #define V3_RELEASE(mm) do { (void)(mm); } while (0)      /* models stay in the cache until the end */
    for (int phase = 0; phase < 2; phase++) {           // 0: list the models needed, then load them all at once; 1: place them
    if (phase == 1) {
        V3StageCount(v, L"Loading the objects' models", 200, 400, ncache);
        for (int c = 0; c < ncache; c++) cache[c].done = &v->ldDone;
        V3ParallelFor(ncache, V3LoadJobFn, cache);
        V3StageCount(v, L"Placing the objects", 600, 50, nact);
        for (int c = 0; c < ncache; c++) {                 // each model's size (half its largest extent)
            VoxPart *m = cache[c].part; crad[c] = -1; if (!m || !m->ntv) continue;
            float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
            for (size_t k = 0; k < m->ntv; k++) for (int q = 0; q < 3; q++) { float t = m->tv[k * 3 + q]; if (t < lo[q]) lo[q] = t; if (t > hi[q]) hi[q] = t; }
            crad[c] = fmaxf(hi[0] - lo[0], fmaxf(hi[1] - lo[1], hi[2] - lo[2])) / 2;
        }
    }
    for (int i = 0; i < nact && !v->cancel; i++) {
        if (phase == 1 && !(i & 255)) v->ldDone = i;
        const char *nm = act[i].nm;
        V3Name *e = V3NameGet(v, nm, 1); if (!e) continue;
        int shownA; char abuf[40];
        if (V3AreaLabel(nm, &shownA, abuf)) continue;                       // drawn by V3AddAreas
        if (v->actColl && v->actColl[i]) {                                  // a collectible: drawn by V3AddCollectibles
            if (phase) { char ce[VOX_MATN]; const char *cn = V3CollName(v->clist[v->actColl[i] - 1]);   // (the name record: what it's drawn as)
                         if (cn) snprintf(ce, sizeof ce, "Collectable: %s", cn); else snprintf(ce, sizeof ce, "Marker: %s", v->clist[v->actColl[i] - 1]); V3MarkDrawn(v, nm, ce); }
            continue;
        }
        const float *T = act[i].T, *Rr = act[i].R, *S = act[i].S;
        float ms = fmaxf(fabsf(S[0]), fmaxf(fabsf(S[1]), fabsf(S[2])));
        int special = act[i].resident && strstr(nm, "SpecialSurface") != NULL;
        const char *ck = NULL; char kind[VOX_MATN]; int generic = 0;
        if (special) ck = NULL;
        else if (act[i].resident && V3CliffKind(nm)) { V3ResidentEntry(nm, kind, sizeof kind); ck = kind; }
        else if (!act[i].resident && !act[i].isl && !strncmp(nm, "CmnObj_", 7) && (!strncmp(nm + 7, "Cliff", 5) || !strncmp(nm + 7, "Iceberg", 7))) {   // (an island's own cliffs: kept - it has no ground pieces)
            if (phase) V3MarkWhy(v, nm, "cliff / iceberg outside WorldResident: skipped (cliffs come from WorldResident and the ground pieces)");
            continue;
        } else { generic = 1; V3GenericKind(nm, p->nmat >= budget, kind, sizeof kind); ck = kind; }
        if (act[i].prefab == 2 && act[i].isl) {   // an island's things: one entry per island, "Island: <name>" (drawn under its way in)
            char sh[VOX_MATN]; V3ObjShort(nm, sh, sizeof sh);
            snprintf(kind, sizeof kind, "Island: %s: %s", v->islName[act[i].isl - 1], !strncmp(nm, "Stage_", 6) ? nm + 6 : sh);
            for (int l = 0; l < v->nclist; l++) for (int a = 0; a < v->clnact[l]; a++)      // an island's own P-switch / medallion (its
                if (!strcmp(nm, v->clact[l][a]) && V3CollName(v->clist[l])) {                // real model, MissionGate002_S / Coin001_A): under
                    int nth = 0, cnt = 0;                                                    // Collectable, numbered as its list's entry (user .250:
                    for (int c = 0; c < v->ncpt && !nth; c++) {                              // counted once, drawn only inside the island)
                        if (v->cpt[c].list != l) continue; cnt++;
                        const char *ci = v->cpt[c].island; if (!ci[0]) continue;
                        const char *cb = !_strnicmp(ci, "Island_", 7) ? ci + 7 : ci; size_t L = strlen(v->islName[act[i].isl - 1]);
                        if (!_strnicmp(cb, v->islName[act[i].isl - 1], L) && (!cb[L] || !_stricmp(cb + L, "_Fix"))) nth = cnt;
                    }
                    if (nth) snprintf(kind, sizeof kind, "Collectable: %s: %03d in %s", V3CollName(v->clist[l]), nth, v->islName[act[i].isl - 1]);
                    else snprintf(kind, sizeof kind, "Collectable: %s: in %s", V3CollName(v->clist[l]), v->islName[act[i].isl - 1]);
                }   // (two levels in the list: Island > the island > its things - user .244)
            ck = kind; special = 0; generic = 0;
        } else if (act[i].prefab) {              // Rainbow Road's things: one group of their own, "Rainbow Road: <name>"
            char sh[VOX_MATN]; V3ObjShort(nm, sh, sizeof sh); snprintf(kind, sizeof kind, "Stage: Rainbow Road: %s", !strncmp(nm, "Stage_", 6) ? nm + 6 : sh);   // (in the Stage group: user .244)
            { size_t L = strlen(kind); if (L > 3 && !strcmp(kind + L - 3, "_00")) kind[L - 3] = 0; }
            ck = kind; special = 0;
        }
        if (ck && strncmp(nm, "Stage_", 6) && act[i].gridify) {               // merged into the gridify pieces (loaded there)
            if (phase) {
                if (sparse) V3MarkWhy(v, nm, "merged into the ground pieces (Gridify): shown in full-detail areas and at full resolution");
                else { char t[VOX_MATN]; V3PieceEntry(nm, t, sizeof t); if (t[0]) V3MarkDrawn(v, nm, t); }
            }
            continue;
        }
        float mg = !strncmp(nm, "Stage_", 6) ? 4000.0f : 1500.0f;                                     // courses reach far from their origin
        if (T[0] + half < ax0 - mg || T[0] + half > ax1 + mg || T[2] + half < az0 - mg || T[2] + half > az1 + mg) continue;
        float gm = 300 + (e->rad > 0 ? e->rad * ms : 0);                 // (big objects reach in from further off)
        if (generic && !whole && (T[0] + half < ax0 - gm || T[0] + half > ax1 + gm || T[2] + half < az0 - gm || T[2] + half > az1 + gm)) continue;
        if (generic && sparse && e->count > 30 && e->rad >= 0 && e->rad * ms < 25) {
            if (phase) { char t[96]; snprintf(t, sizeof t, "%d placed, small: shown in full-detail areas and at full resolution", e->count); V3MarkWhy(v, nm, t); }
            continue;
        }
        // the model (found once per name this load)
        if (e->ci == -1) {
            wchar_t mp[2300];
            if (!V3ModelPath(v, root, nm, sparse && ck != NULL, mp, 2300)) e->ci = -2;
            else {
                int c = 0; while (c < ncache && wcscmp(cache[c].path, mp)) c++;
                if (c == ncache) { if (ncache >= 4096) { e->ci = -3; } else { cache[ncache].path = _wcsdup(mp); cache[ncache].part = NULL; ncache++; } }
                if (e->ci == -1) e->ci = c;
            }
        }
        if (phase == 0) continue;
        if (e->ci == -2) {                                          // no model: a marker (full-detail areas)
            if (sparse) { V3MarkWhy(v, nm, "no model file: a marker in full-detail areas and at full resolution"); continue; }
            char ent[VOX_MATN], sh[VOX_MATN]; V3ObjShort(nm, sh, sizeof sh);
            if (act[i].prefab == 2 && act[i].isl) snprintf(ent, sizeof ent, "Island: %s: %s", v->islName[act[i].isl - 1], sh);   // (an island's markers: under its island, each kind its own entry)
            else if (act[i].prefab) snprintf(ent, sizeof ent, "Stage: Rainbow Road: marker %s", sh);   // (unticked at first, like Marker)
            else if (strstr(nm, "SpecialSurface") || !strncmp(nm, "CmnObj_SFC", 10))     // surfaces without a model: with the other surfaces
                snprintf(ent, sizeof ent, "Surface: %s (no model)", !strncmp(sh, "SpecialSurface", 14) ? sh + 14 : sh);
            else snprintf(ent, sizeof ent, "Marker: %s", sh);
            if (act[i].sphere) { if (V3AddShape(v, &act[i], ent, 0)) V3MarkDrawn(v, nm, ent); continue; }   // a box / ball / cylinder of its own (warp zones, triggers...)
            V3AddMarker(v, p, T, half, ent); V3MarkDrawn(v, nm, ent);
            continue;
        }
        if (e->ci == -3) { V3MarkWhy(v, nm, "too many different models in view (4096)"); continue; }
        VoxPart *m = cache[e->ci].part;
        if (!m) { V3MarkWhy(v, nm, "model can't be read"); continue; }
        if (e->rad < 0) e->rad = crad[e->ci];
        if (generic && sparse && e->count > 30 && e->rad * ms < 25) {
            char t[96]; snprintf(t, sizeof t, "%d placed, small: shown in full-detail areas and at full resolution", e->count); V3MarkWhy(v, nm, t); continue;
        }
        char base[200]; snprintf(base, sizeof base, "%s", nm);       // (special surfaces: their kind comes from the base name)
        { size_t L = strlen(base); if (L > 5 && !strcmp(base + L - 3, "_00")) base[L -= 3] = 0; char *us = strrchr(base, '_'); if (us) *us = 0; }
        // rotation: X, then Y, then Z (radians)
        float cx = cosf(Rr[0]), sx = sinf(Rr[0]), cy = cosf(Rr[1]), sy = sinf(Rr[1]), cz = cosf(Rr[2]), sz = sinf(Rr[2]);
        size_t nv0 = p->ntv, nt0 = p->nti;
        if (!V3Reserve(v, p, nv0 + m->ntv, nt0 + m->nti)) { V3_RELEASE(m); break; }
        for (size_t k = 0; k < m->ntv; k++) {
            float x = m->tv[k * 3] * S[0], yy = m->tv[k * 3 + 1] * S[1], zz = m->tv[k * 3 + 2] * S[2];
            float y1 = yy * cx - zz * sx, z1 = yy * sx + zz * cx;                    // about X
            float x2 = x * cy + z1 * sy, z2 = -x * sy + z1 * cy;                     // about Y
            float x3 = x2 * cz - y1 * sz, y3 = x2 * sz + y1 * cz;                    // about Z
            float *o = p->tv + (nv0 + k) * 3; o[0] = x3 + T[0] + half; o[1] = y3 + T[1]; o[2] = z2 + T[2] + half;
        }
        int hadMats = p->nmat, matOf[256]; for (int k = 0; k < 256; k++) matOf[k] = -1;   // [part * 2 + steep]
        int32_t *remap = (int32_t *)malloc(m->ntv * sizeof(int32_t));     // only the vertices of kept triangles (keeps the view's bounds right)
        if (!remap) { V3_RELEASE(m); break; }
        for (size_t k = 0; k < m->ntv; k++) remap[k] = -1;
        size_t added = 0, used = 0;
        float *tmp = (float *)malloc(m->ntv * 3 * sizeof(float));
        if (!tmp) { free(remap); V3_RELEASE(m); break; }
        memcpy(tmp, p->tv + nv0 * 3, m->ntv * 3 * sizeof(float));
        for (size_t k = 0; k < m->nti; k++) {
            if ((!ck || !strncmp(nm, "Stage_", 6) || !strncmp(ck, "Landmark:", 9)) && m->tmat && m->startHidden[m->tmat[k]]) continue;                // far / spare versions (cliffs: keep every part -
                                                                                       // their walls are flagged hidden too)
            const uint32_t *q = m->ti + k * 3;
            if (q[0] >= m->ntv || q[1] >= m->ntv || q[2] >= m->ntv) continue;   // (a bad index would write past the arrays: crash)
            float mx = 0, mz = 0; for (int c = 0; c < 3; c++) { mx += tmp[q[c] * 3] / 3; mz += tmp[q[c] * 3 + 2] / 3; }
            if (v->walk) {      // walking's tiles: every triangle reaching into the tile (a big lake / sea surface triangle whose middle is
                                // in a tile not loaded left a gap); water is cut to the tile's own square when drawn
                float x0 = 1e30f, x1 = -1e30f, z0 = 1e30f, z1 = -1e30f;
                for (int c = 0; c < 3; c++) { float X = tmp[q[c] * 3], Z = tmp[q[c] * 3 + 2]; if (X < x0) x0 = X; if (X > x1) x1 = X; if (Z < z0) z0 = Z; if (Z > z1) z1 = Z; }
                if (x1 < ax0 || x0 > ax1 || z1 < az0 || z0 > az1) continue;
            } else if (mx < ax0 || mx > ax1 || mz < az0 || mz > az1) continue;
            uint32_t *o = p->ti + (nt0 + added) * 3;
            for (int c = 0; c < 3; c++) {
                if (remap[q[c]] < 0) {
                    remap[q[c]] = (int32_t)used; memcpy(p->tv + (nv0 + used) * 3, tmp + q[c] * 3, 12);
                    if (m->tuv) memcpy(p->tuv + (nv0 + used) * 2, m->tuv + (size_t)q[c] * 2, 8);
                    used++;
                }
                o[c] = (uint32_t)(nv0 + remap[q[c]]);
            }
            // one list entry per part of the model ("Lava: <part>"): edge strips / glow cards can be told apart and
            // hidden; parts with an opacity texture are see-through in the game, so they start hidden
            // steep triangles (the upright strips round a pool) get their own entry "... (walls)", hidden at first:
            // in the game they line castle walls / rock that isn't drawn here, so on their own they stand in mid-air
            unsigned mp2 = m->tmat ? m->tmat[k] : 0;
            int steep = 0;
            {   const float *A = tmp + q[0] * 3, *B = tmp + q[1] * 3, *C = tmp + q[2] * 3;
                float e1[3] = { B[0] - A[0], B[1] - A[1], B[2] - A[2] }, e2[3] = { C[0] - A[0], C[1] - A[1], C[2] - A[2] };
                float nx = e1[1] * e2[2] - e1[2] * e2[1], ny = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0];
                float l = sqrtf(nx * nx + ny * ny + nz * nz); steep = l > 0 && fabsf(ny) / l < 0.5f; }
            if (ck) steep = 0;
            int slot = ck ? 0 : (int)mp2 * 2 + steep; if (slot > 255) slot = 255;
            // a stage's / landmark's river surface (MKW Stage_RaftingRiver_A: Mt_Water_Deep / Mt_Water_Shallow, colour
            // texture CmnObj_WaterSurface000_RaftingRiver_Alb - an opaque brown riverbed pattern the game draws its water
            // shader over): its own entry "<entry> (WaterSurface)", drawn as water (V3DrawAsWater) - drawn plain it was
            // brown like the ground and the river looked missing (.229)
            int wsurf = ck && mp2 < (unsigned)m->nmat && strstr(m->texAlb[mp2], "WaterSurface") && !strstr(m->texAlb[mp2], "aterfall");
            if (wsurf) slot = 254;
            if (matOf[slot] < 0 && wsurf) { char wn[VOX_MATN + 16]; snprintf(wn, sizeof wn, "%.*s (WaterSurface)", VOX_MATN - 20, ck); matOf[slot] = PhMat(p, wn); }
            if (matOf[slot] < 0 && ck) matOf[slot] = PhMat(p, ck);
            if (matOf[slot] < 0) {
                char nm3[VOX_MATN + 16]; const char *sk = V3SurfaceKind(base);
                (void)sk;
                if (p->nmat >= budget) snprintf(nm3, sizeof nm3, "Surface: other parts");
                else {                                       // one entry per object and part: "Surface: Lava000_A - <part> (walls)"
                    char so[VOX_MATN]; V3ObjShort(nm, so, sizeof so);
                    const char *s2 = !strncmp(so, "SpecialSurface", 14) ? so + 14 : so;
                    snprintf(nm3, sizeof nm3, "Surface: %s - %s", s2, mp2 < (unsigned)m->nmat ? m->matName[mp2] : "?");
                    nm3[VOX_MATN - 9] = 0; if (steep) strcat(nm3, " (walls)");
                }
                matOf[slot] = PhMat(p, nm3);
                if (matOf[slot] >= 0 && matOf[slot] < VOX_MAXMAT && (steep || m->texOpc[mp2][0])) p->startHidden[matOf[slot]] = 1;
            }
            p->ttex[nt0 + added] = V3TexSlot(v, m, mp2);     // their own textures (lava: CmnTex_Special_Lava_Alb...)
            p->tmat[nt0 + added] = (uint16_t)matOf[slot]; p->matCount[matOf[slot]]++; added++;
        }
        free(tmp); free(remap);
        p->ntv = nv0 + used; p->nti = nt0 + added; p->solid = p->nti;
        if (!added && p->nmat > hadMats) p->nmat = hadMats;          // nothing of it here: no empty list entry
        if (added) { for (int k = 0; k < 256; k++) if (matOf[k] >= 0 && matOf[k] < p->nmat) { V3MarkDrawn(v, nm, p->matName[matOf[k]]); break; } }
        else V3MarkWhy(v, nm, "nothing of it drawn here (outside this area, or only spare / far parts)");
        V3_RELEASE(m);
    }
    }                                                  // (phase loop)
    for (int c = 0; c < ncache; c++) { free(cache[c].path); if (cache[c].part) { VoxFreePart(cache[c].part); free(cache[c].part); } }
    free(cache); free(crad);
}
// a small marker (a 4 m diamond) for an object without a model, hidden at first
static int V3AddMarkerSz(V3 *v, VoxPart *p, const float *T, float half, const char *ent, float r, int hidden);
static void V3AddMarker(V3 *v, VoxPart *p, const float *T, float half, const char *ent) { V3AddMarkerSz(v, p, T, half, ent, 2, 1); }
// a diamond 'r' each way from its centre, its lowest point at T (world); returns its list entry (-1: none)
static int V3AddMarkerSz(V3 *v, VoxPart *p, const float *T, float half, const char *ent, float r, int hidden) {
    const float pv[6][3] = { { r, 0, 0 }, { -r, 0, 0 }, { 0, r, 0 }, { 0, -r, 0 }, { 0, 0, r }, { 0, 0, -r } };
    static const int ft[8][3] = { { 0, 2, 4 }, { 4, 2, 1 }, { 1, 2, 5 }, { 5, 2, 0 }, { 4, 3, 0 }, { 1, 3, 4 }, { 5, 3, 1 }, { 0, 3, 5 } };
    size_t nv0 = p->ntv, nt0 = p->nti;
    if (!V3Reserve(v, p, nv0 + 6, nt0 + 8)) return -1;
    int had = p->nmat, mi = PhMat(p, ent); if (mi < 0 || mi >= VOX_MAXMAT) return -1;
    if (mi >= had && hidden) p->startHidden[mi] = 1;
    for (int k = 0; k < 6; k++) { float *o = p->tv + (nv0 + k) * 3; o[0] = T[0] + half + pv[k][0]; o[1] = T[1] + r + pv[k][1]; o[2] = T[2] + half + pv[k][2]; p->tuv[(nv0 + k) * 2] = p->tuv[(nv0 + k) * 2 + 1] = 0; }
    for (int k = 0; k < 8; k++) { uint32_t *o = p->ti + (nt0 + k) * 3; for (int c = 0; c < 3; c++) o[c] = (uint32_t)(nv0 + ft[k][c]); p->tmat[nt0 + k] = (uint16_t)mi; p->ttex[nt0 + k] = 0xFFFF; p->matCount[mi]++; }
    p->ntv = nv0 + 6; p->nti = nt0 + 8; p->solid = p->nti;
    return mi;
}
// MurmurHash3 (32-bit, seed 0): the game's sticker ids are this of the sticker's name (537258079 = "Sticker_1120000")
static uint32_t V3Murmur3(const char *str) {
    const unsigned char *b = (const unsigned char *)str; size_t n = strlen(str); uint32_t h = 0, k;
    for (size_t i = 0; i + 4 <= n; i += 4) {
        k = b[i] | (b[i + 1] << 8) | (b[i + 2] << 16) | ((uint32_t)b[i + 3] << 24);
        k *= 0xcc9e2d51u; k = (k << 15) | (k >> 17); k *= 0x1b873593u; h ^= k; h = (h << 13) | (h >> 19); h = h * 5 + 0xe6546b64u;
    }
    k = 0; size_t t = n & 3;
    if (t) { for (size_t i = 0; i < t; i++) k |= (uint32_t)b[n - t + i] << (8 * i); k *= 0xcc9e2d51u; k = (k << 15) | (k >> 17); k *= 0x1b873593u; h ^= k; }
    h ^= (uint32_t)n; h ^= h >> 16; h *= 0x85ebca6bu; h ^= h >> 13; h *= 0xc2b2ae35u; h ^= h >> 16; return h;
}
static void V3GenArc(V3 *v) { if (!v->genArcTried) { v->genArcTried = 1; v->genArc = V3ReadGymlArc(v, "", &v->genArcN); } }
// a sticker's name from its id: the general_format archive's Gyml/StickerInfoGParam/<name>.game__StickerInfoGParam.bgyml
static const char *V3StickerName(V3 *v, uint32_t id) {
    if (!v->stkTried) {
        v->stkTried = 1; V3GenArc(v);
        const unsigned char *s = v->genArc; size_t sn = v->genArcN;
        if (s && sn >= 0x20 && !memcmp(s, "SARC", 4)) {
            size_t o = s[4] | (s[5] << 8);
            if (o + 12 <= sn && !memcmp(s + o, "SFAT", 4)) {
                int nf = s[o + 6] | (s[o + 7] << 8); size_t ents = o + 12, names = ents + (size_t)nf * 16 + 8;
                static const char pre[] = "Gyml/StickerInfoGParam/";
                v->stk = (struct V3Stk *)malloc((size_t)(nf ? nf : 1) * sizeof *v->stk);
                for (int f = 0; v->stk && f < nf; f++) {
                    uint32_t attr = ArcRd32(s + ents + (size_t)f * 16 + 4); size_t no = names + (size_t)(attr & 0xFFFFFF) * 4;
                    if (!(attr >> 24) || no >= sn || strncmp((const char *)s + no, pre, sizeof pre - 1)) continue;
                    struct V3Stk *k = &v->stk[v->nstk]; snprintf(k->nm, sizeof k->nm, "%s", (const char *)s + no + sizeof pre - 1);
                    char *d = strchr(k->nm, '.'); if (d) *d = 0;
                    k->id = V3Murmur3(k->nm); v->nstk++;
                }
            }
        }
    }
    for (int i = 0; i < v->nstk; i++) if (v->stk[i].id == id) return v->stk[i].nm;
    return NULL;
}
// a message's text without its tags (icons and other private-use characters dropped)
static void V3MsgText(const MsgEnt *e, wchar_t *out, int n) {
    int at = 0; const unsigned char *u = e->b;
    for (int k = 0; u && k + 1 < e->nb && at < n - 1; ) {
        unsigned ch = u[k] | (u[k + 1] << 8);
        if (ch == 0x0E && k + 8 <= e->nb) { k += 8 + (u[k + 6] | (u[k + 7] << 8)); continue; }
        if (ch == 0x0F && k + 6 <= e->nb) { k += 6; continue; }
        if (ch == 0) break;
        if (ch == '\n') ch = ' ';
        if (!(ch >= 0xE000 && ch < 0xF900)) out[at++] = (wchar_t)ch;
        k += 2;
    }
    out[at] = 0;
}
// the mission texts: Mission.msbt in romfs\Mals\<USen / EUen / AUen>\MsgMain.msarc (any romfs of the dump)
static const wchar_t *V3MissionText(V3 *v, const char *msgId, wchar_t *buf, int n) {
    if (!v->missMsgTried) {
        v->missMsgTried = 1;
        wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
        static const wchar_t *const langs[3] = { L"USen", L"EUen", L"AUen" };
        for (int l = 0; l < 3 && !v->missMsg.n; l++) for (int r = 0; r < nr && !v->missMsg.n; r++) for (int z = 0; z < 2 && !v->missMsg.n; z++) {
            wchar_t p[1200]; swprintf(p, 1200, L"%ls\\Mals\\%ls\\MsgMain.msarc%ls", roots[r], langs[l], z ? L".zs" : L"");
            size_t bn; unsigned char *b = ArcReadAll(p, &bn); if (!b) continue;
            b = ArcUnzstd(b, bn, &bn); if (!b) continue;
            size_t mn; const unsigned char *m = V3SarcGet(b, bn, "Mission.msbt", &mn);
            if (m && MsbtParse(&v->missMsg, m, mn)) snprintf(v->missMsgFrom, sizeof v->missMsgFrom, "%ls", p);
            free(b);
        }
    }
    for (int i = 0; i < v->missMsg.n; i++) if (v->missMsg.e[i].label && !strcmp(v->missMsg.e[i].label, msgId)) { V3MsgText(&v->missMsg.e[i], buf, n); return buf; }
    return NULL;
}
// a P-switch mission in one line: its text, time limit and reward sticker (Gyml/WTAMission/<ms>.game__WTAMission.bgyml)
// a mission's reward sticker ("Sticker_1010002"; NULL if none)
static const char *V3MissionSticker(V3 *v, const char *ms) {
    V3GenArc(v);
    char mem[160]; snprintf(mem, sizeof mem, "Gyml/WTAMission/%s.game__WTAMission.bgyml", ms);
    size_t bn; const unsigned char *b = V3SarcGet(v->genArc, v->genArcN, mem, &bn); if (!b) return NULL;
    Byml y; BymlNode r = BymlOpen(&y, b, bn), sid = BymlGet(&y, r, "RewardStickerId");
    uint32_t id = sid.type == 0xD1 || sid.type == 0xD3 ? sid.v : 0;
    return id ? V3StickerName(v, id) : NULL;
}
/* a sticker's picture: its StickerInfoGParam gives RefAlb / RefMsk ("Work/Model/CmnTex/.../CmnTex_Sticker_Sticker_1010002_Alb.ftxb"),
   which are romfs\Tex\<name>.bntx.zs; the mask cuts its shape. RGBA (alpha = the mask), NULL if not found. */
static unsigned char *V3StickerImage(V3 *v, const char *stk, int *w, int *h) {
    V3GenArc(v);
    char mem[160], an[128] = "", mn[128] = ""; snprintf(mem, sizeof mem, "Gyml/StickerInfoGParam/%s.game__StickerInfoGParam.bgyml", stk);
    size_t bn; const unsigned char *b = V3SarcGet(v->genArc, v->genArcN, mem, &bn);
    if (b) {
        Byml y; BymlNode r = BymlOpen(&y, b, bn);
        const char *ra = BymlStr(&y, BymlGet(&y, r, "RefAlb")), *rm = BymlStr(&y, BymlGet(&y, r, "RefMsk"));
        if (ra) { const char *sl = strrchr(ra, '/'); snprintf(an, sizeof an, "%s", sl ? sl + 1 : ra); char *d = strrchr(an, '.'); if (d) *d = 0; }
        if (rm) { const char *sl = strrchr(rm, '/'); snprintf(mn, sizeof mn, "%s", sl ? sl + 1 : rm); char *d = strrchr(mn, '.'); if (d) *d = 0; }
    }
    if (!an[0]) { snprintf(an, sizeof an, "CmnTex_Sticker_%s_Alb", stk); snprintf(mn, sizeof mn, "CmnTex_Sticker_%s_Msk", stk); }
    unsigned char *px = V3ReadTex(v->dir, an, w, h); if (!px) return NULL;
    int mw = 0, mh = 0; unsigned char *mk = mn[0] ? V3ReadTex(v->dir, mn, &mw, &mh) : NULL;
    if (mk && mw > 0 && mh > 0) {
        int useA = 0; for (size_t k = 0; k < (size_t)mw * mh && !useA; k++) if (mk[k * 4 + 3] < 250) useA = 1;   // (the mask in alpha, else in red)
        for (int yy = 0; yy < *h; yy++) for (int xx = 0; xx < *w; xx++) {
            const unsigned char *q = mk + ((size_t)(yy * mh / *h) * mw + xx * mw / *w) * 4;
            px[((size_t)yy * *w + xx) * 4 + 3] = useA ? q[3] : q[0];
        }
    }
    free(mk);
    return px;
}
static LRESULT CALLBACK V3StkProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_PAINT) {
        V3 *v = (V3 *)GetWindowLongPtrW(h, GWLP_USERDATA);
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT rc; GetClientRect(h, &rc);
        HBRUSH bg = CreateSolidBrush(UI_BG); FillRect(dc, &rc, bg); DeleteObject(bg);
        if (v && v->stkPx && v->stkW > 0 && v->stkH > 0) {               // the sticker over the background, by its mask
            int W = v->stkW, H = v->stkH; unsigned char *o = (unsigned char *)malloc((size_t)W * H * 4);
            if (o) {
                int br = GetRValue(UI_BG), bgc = GetGValue(UI_BG), bb = GetBValue(UI_BG);
                for (size_t k = 0; k < (size_t)W * H; k++) { const unsigned char *q = v->stkPx + k * 4; int a = q[3];
                    o[k * 4 + 0] = (unsigned char)((q[2] * a + bb * (255 - a)) / 255); o[k * 4 + 1] = (unsigned char)((q[1] * a + bgc * (255 - a)) / 255);
                    o[k * 4 + 2] = (unsigned char)((q[0] * a + br * (255 - a)) / 255); o[k * 4 + 3] = 0; }
                BITMAPINFO bi; ZeroMemory(&bi, sizeof bi); bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
                bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
                int m = 4, side = rc.right - 2 * m; SetStretchBltMode(dc, HALFTONE); SetBrushOrgEx(dc, 0, 0, NULL);
                StretchDIBits(dc, m, m, side, rc.bottom - 2 * m, 0, 0, W, H, o, &bi, DIB_RGB_COLORS, SRCCOPY);
                free(o);
            }
        }
        EndPaint(h, &ps); return 0;
    }
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    return DefWindowProcW(h, msg, wp, lp);
}
// show (stk set) or hide the sticker picture just below the hover tip
static void V3StickerShow(V3 *v, const char *stk) {
    if (!stk || !stk[0]) { if (v->stkWnd) ShowWindow(v->stkWnd, SW_HIDE); return; }
    if (strcmp(stk, v->stkName)) {
        free(v->stkPx); v->stkPx = NULL; v->stkW = v->stkH = 0; snprintf(v->stkName, sizeof v->stkName, "%s", stk);
        v->stkPx = V3StickerImage(v, stk, &v->stkW, &v->stkH);
        if (v->stkWnd) InvalidateRect(v->stkWnd, NULL, FALSE);
    }
    if (!v->stkPx) { if (v->stkWnd) ShowWindow(v->stkWnd, SW_HIDE); return; }
    if (!v->stkWnd) {
        static int reg = 0;
        if (!reg) { WNDCLASSEXW wc; ZeroMemory(&wc, sizeof wc); wc.cbSize = sizeof wc; wc.lpfnWndProc = V3StkProc; wc.hInstance = GetModuleHandleW(NULL);
                    wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.lpszClassName = L"AlsarcVox3DSticker"; RegisterClassExW(&wc); reg = 1; }
        v->stkWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"AlsarcVox3DSticker", L"", WS_POPUP | WS_BORDER, 0, 0, 10, 10, v->wnd, NULL, GetModuleHandleW(NULL), NULL);
        if (!v->stkWnd) return;
        SetWindowLongPtrW(v->stkWnd, GWLP_USERDATA, (LONG_PTR)v);
    }
    RECT tr = { 0 }; if (v->prbTip) GetWindowRect(v->prbTip, &tr);
    int side = V3S(v, 136);
    SetWindowPos(v->stkWnd, HWND_TOPMOST, tr.left, tr.bottom + V3S(v, 4), side, side, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(v->stkWnd, NULL, FALSE);
}
static void V3MissionLine(V3 *v, const char *ms, wchar_t *out, int n) {
    V3GenArc(v);
    char mem[160]; snprintf(mem, sizeof mem, "Gyml/WTAMission/%s.game__WTAMission.bgyml", ms);
    size_t bn; const unsigned char *b = V3SarcGet(v->genArc, v->genArcN, mem, &bn);
    if (!b) { swprintf(out, n, L"mission %hs (its file isn't in the general_format archive)", ms); return; }
    Byml y; BymlNode r = BymlOpen(&y, b, bn);
    const char *mid = BymlStr(&y, BymlGet(&y, r, "MessageId")); float lim = BymlFloat(BymlGet(&y, r, "LimitSec"), 0);
    BymlNode sid = BymlGet(&y, r, "RewardStickerId"); uint32_t id = sid.type == 0xD1 || sid.type == 0xD3 ? sid.v : 0;
    const char *sn = id ? V3StickerName(v, id) : NULL;
    wchar_t tb[300]; const wchar_t *tx = mid ? V3MissionText(v, mid, tb, 300) : NULL;
    int o = swprintf(out, n, L"mission %hs", ms);
    if (tx) o += swprintf(out + o, n - o, L": \"%ls\"", tx);
    if (lim > 0) o += swprintf(out + o, n - o, L"  (%g s)", lim);
    if (sn) o += swprintf(out + o, n - o, L"  sticker %hs", sn);
    else if (id) o += swprintf(out + o, n - o, L"  sticker id %u", id);
}
/* The game's collectibles, from its own lists (System\GymlArchive\general_format.Product_*.sarc.zs,
   Gyml/FreerunCollectionListGParam/<Name>.game__FreerunCollectionListGParam.bgyml: ActorNames, TotalNum and
   Collection[].BancData[]: BancId (= the placed object's Hash), Pos (world), StickerName): PSwitch (the P-switches,
   CmnObj_MissionGate000-003_S), SpecialCoin (Peach medallions, CmnObj_Coin001_A), HatenaPanel (? panels,
   CmnObj_HatenaBlockPanel000_A). V3CollectPoints reads every point (and finds its placed object: rotation, scale,
   mission) before the objects are placed - those placed objects are then left to V3AddCollectibles, which draws each
   as the game's model at its real size, one entry per list ("Marker: PSwitch"), on the whole map too. The size can
   be enlarged (the size slider under the options, 1-100 x), about each one's lowest point so it stays on its ground.
   Inside an island (its own coordinates): drawn at the island's way in. */
static void V3CollectPoints(V3 *v) {
    v->ncpt = 0; v->nclist = 0;
    free(v->actColl); v->actColl = v->nAllAct ? (unsigned char *)calloc((size_t)v->nAllAct, 1) : NULL;
    V3GenArc(v);
    const unsigned char *s = v->genArc; size_t sn = v->genArcN;
    if (!s || sn < 0x20 || memcmp(s, "SARC", 4)) return;
    uint32_t dataOff = ArcRd32(s + 0x0C); size_t o = s[4] | (s[5] << 8);
    if (o + 12 > sn || memcmp(s + o, "SFAT", 4)) return;
    int nf = s[o + 6] | (s[o + 7] << 8);
    size_t ents = o + 12, names = ents + (size_t)nf * 16 + 8;
    static const char pre[] = "Gyml/FreerunCollectionListGParam/";
    int capP = 0;
    for (int f = 0; f < nf && v->nclist < 8; f++) {
        const unsigned char *e = s + ents + (size_t)f * 16; uint32_t attr = ArcRd32(e + 4), st = ArcRd32(e + 8), en = ArcRd32(e + 12);
        size_t no = names + (size_t)(attr & 0xFFFFFF) * 4;
        if (!(attr >> 24) || no >= sn || strncmp((const char *)s + no, pre, sizeof pre - 1)) continue;
        if ((size_t)dataOff + en > sn || en < st) continue;
        const char *fn = (const char *)s + no + sizeof pre - 1;
        int li = v->nclist++;
        snprintf(v->clist[li], sizeof v->clist[li], "%s", fn); { char *dt = strchr(v->clist[li], '.'); if (dt) *dt = 0; }
        snprintf(v->clfile[li], sizeof v->clfile[li], "%s%s", pre, fn);
        Byml y; BymlNode root = BymlOpen(&y, s + dataOff + st, en - st);
        BymlNode tot = BymlGet(&y, root, "TotalNum"), an = BymlGet(&y, root, "ActorNames"), col = BymlGet(&y, root, "Collection");
        v->cltot[li] = tot.type == 0xD1 || tot.type == 0xD3 ? (int)tot.v : -1; v->clall[li] = 0; v->clnact[li] = 0;
        for (int a = 0; a < BymlCount(&y, an) && v->clnact[li] < 4; a++) {      // "Work/Gyml/ActorGParam/CmnObj_Coin001_A_00.gear__..." -> CmnObj_Coin001_A_00
            const char *nmA = BymlStr(&y, BymlAt(&y, an, a)); if (!nmA) continue;
            const char *b0 = strrchr(nmA, '/'); b0 = b0 ? b0 + 1 : nmA;
            char *d = v->clact[li][v->clnact[li]++]; snprintf(d, 96, "%s", b0); char *g = strchr(d, '.'); if (g) *g = 0;
        }
        for (int c = 0; c < BymlCount(&y, col); c++) {
            BymlNode bd = BymlGet(&y, BymlAt(&y, col, c), "BancData");
            for (int b = 0; b < BymlCount(&y, bd); b++) {
                BymlNode it = BymlAt(&y, bd, b), pos = BymlGet(&y, it, "Pos");
                float T[3] = { BymlFloat(BymlGet(&y, pos, "X"), 0), BymlFloat(BymlGet(&y, pos, "Y"), 0), BymlFloat(BymlGet(&y, pos, "Z"), 0) };
                v->clall[li]++;
                if (v->ncpt == capP) { int nc = capP ? capP * 2 : 1024; struct V3CPt *np = (struct V3CPt *)realloc(v->cpt, (size_t)nc * sizeof *np); if (!np) continue; v->cpt = np; capP = nc; }
                struct V3CPt *cp = &v->cpt[v->ncpt++]; memset(cp, 0, sizeof *cp);
                memcpy(cp->T, T, sizeof T); cp->list = li; cp->S[0] = cp->S[1] = cp->S[2] = 1;
                snprintf(cp->an, sizeof cp->an, "%s", v->clnact[li] ? v->clact[li][0] : "");
                uint64_t bid = BymlU64(&y, BymlGet(&y, it, "BancId"), 0);
                int qi = -1;
                for (int q = 0; bid && q < v->nisl; q++) if (v->isl[q].hash == bid) { qi = q; break; }   // inside an island: shown at the way in
                // (the list can name the island's original placement, whose Hash the _Fix file doesn't keep: then the same
                // object at the same spot in the island's own coordinates - Island_ShyGuyBazaar_00_Fix's P-switch)
                if (qi < 0 && !(T[0] == 0 && T[1] == 0 && T[2] == 0))
                    for (int q = 0; q < v->nisl && qi < 0; q++) {
                        const struct V3Isl *I = &v->isl[q];
                        if (fabsf(I->LT[0] - T[0]) > 0.05f || fabsf(I->LT[1] - T[1]) > 3.0f || fabsf(I->LT[2] - T[2]) > 0.05f) continue;
                        for (int a = 0; a < v->clnact[li]; a++) if (!strcmp(I->nm, v->clact[li][a])) { qi = q; break; }
                    }
                if (qi >= 0) {
                    const struct V3Isl *I = &v->isl[qi]; memcpy(cp->T, I->T, sizeof cp->T);
                    snprintf(cp->inm, sizeof cp->inm, "%s", I->nm); snprintf(cp->an, sizeof cp->an, "%s", I->nm);
                    snprintf(cp->island, sizeof cp->island, "%s", I->island); snprintf(cp->ms, sizeof cp->ms, "%s", I->ms); cp->noPos = I->noPos;
                }
                const char *sk = BymlStr(&y, BymlGet(&y, it, "StickerName"));
                if (sk && *sk) { const char *sl = strrchr(sk, '/'); snprintf(cp->stk, sizeof cp->stk, "%s", sl ? sl + 1 : sk); char *d2 = strchr(cp->stk, '.'); if (d2) *d2 = 0; }
                for (int w = 0; !cp->island[0] && w < v->nwta; w++)  // the placed object here that names a mission
                    if (fabsf(v->wta[w].T[0] - T[0]) < 0.05f && fabsf(v->wta[w].T[2] - T[2]) < 0.05f && fabsf(v->wta[w].T[1] - T[1]) < 0.05f) { snprintf(cp->ms, sizeof cp->ms, "%s", v->wta[w].ms); break; }
            }
        }
    }
    // the placed objects that are these points: their name (which model), rotation and scale; they're drawn here,
    // not by V3AddSurfaceObjects
    for (int i = 0; v->actColl && i < v->nAllAct; i++) {
        const V3Act *A = &v->allAct[i]; int lst = -1;
        for (int l = 0; l < v->nclist && lst < 0; l++) for (int a = 0; a < v->clnact[l]; a++) if (!strcmp(A->nm, v->clact[l][a])) { lst = l; break; }
        if (lst < 0) continue;
        // the nearest list point within 2 m across and 3 m up: a medallion's list position is its object's position less
        // its 1.8 m "up" - turned with the object, so a tilted one is off across too (0209: list -5804.83, 332.0, 1987.65,
        // object -5804.6, 333.8, 1987.6). Drawn where the object is.
        int best = -1; float bd = 1e30f;
        for (int c = 0; c < v->ncpt; c++) {
            const struct V3CPt *cp = &v->cpt[c];
            if (cp->list != lst || cp->island[0] || cp->placed) continue;
            float dx = cp->T[0] - A->T[0], dz = cp->T[2] - A->T[2], dy = cp->T[1] - A->T[1], d2 = dx * dx + dz * dz;
            if (d2 > 4.0f || fabsf(dy) > 3.0f || d2 + dy * dy * 0.01f >= bd) continue;
            bd = d2 + dy * dy * 0.01f; best = c;
        }
        if (best >= 0) {
            struct V3CPt *cp = &v->cpt[best];
            cp->placed = 1; memcpy(cp->T, A->T, sizeof cp->T);
            snprintf(cp->an, sizeof cp->an, "%s", A->nm); memcpy(cp->R, A->R, sizeof cp->R); memcpy(cp->S, A->S, sizeof cp->S);
            v->actColl[i] = (unsigned char)(lst + 1);
        }
    }
}
static int V3IsDkbLayer(const V3 *v);
// the collectibles' size: each one scaled by v->collScale about its lowest point (no reload)
static float V3CollS(const V3 *v) { return v->collScale > 0 ? v->collScale : 1; }
static void V3CollApplyScale(V3 *v) {
    VoxPart *p = &v->part; float s = V3CollS(v);
    if (!v->corig) return;
    for (int i = 0; i < v->ncinst; i++) {
        const struct V3CInst *c = &v->cinst[i];
        for (size_t k = c->v0; k < c->v1 && k < p->ntv; k++) {
            const float *o = v->corig + (k - v->cv0) * 3; float *t = p->tv + k * 3;
            for (int q = 0; q < 3; q++) t[q] = c->A[q] + (o[q] - c->A[q]) * s;
        }
    }
}
// the size slider: position 0-200 = 1 x to 100 x on a log scale (10 ^ (pos / 100)); 0.1 steps below 10 x, whole ones above
static float V3CollFromPos(int pos) { float s = powf(10.0f, pos / 100.0f); return s < 10 ? roundf(s * 10) / 10 : roundf(s); }
static int V3CollToPos(float s) { int p = (int)lroundf(100.0f * log10f(s > 1 ? s : 1)); return p < 0 ? 0 : p > 200 ? 200 : p; }
static void V3CollLabel(V3 *v, float s) {
    wchar_t t[120];
    if (V3IsDkbLayer(v)) swprintf(t, 120, L"Bananas and fossils: %g \x00D7 marker size (3 m)", s); else
    if (s <= 1) swprintf(t, 120, L"P-switches, ? panels, medallions: real size");
    else swprintf(t, 120, L"P-switches, ? panels, medallions: %g \x00D7 their size", s);
    SetWindowTextW(v->cslbl, t);
}
static void V3CollSliderSync(V3 *v) {               // the slider shows the current size
    if (!v->csl) return;
    SendMessageW(v->csl, TBM_SETPOS, TRUE, V3CollToPos(V3CollS(v))); V3CollLabel(v, V3CollS(v));
}
// the info text's "shown N x their size" line for each collectible list
static void V3CollTexts(V3 *v) {
    for (int k = 0; k < v->ncoll; k++) { char *t3 = strstr(v->coll[k].txt, "\nshown "); if (t3) *t3 = 0;
        if (V3CollS(v) != 1) { size_t L = strlen(v->coll[k].txt); snprintf(v->coll[k].txt + L, sizeof v->coll[k].txt - L, "\nshown %g x their size", V3CollS(v)); } }
}
static void V3AddCollectibles(V3 *v) {
    VoxPart *p = &v->part; v->ncoll = 0; v->ncinst = 0; memset(v->matList, -1, sizeof v->matList); free(v->cinst); v->cinst = NULL; free(v->corig); v->corig = NULL;
    if (!(p->terrWorld[2] > 0) || p->gridW < 2 || !v->ncpt) return;
    wchar_t root[2100]; swprintf(root, 2100, L"%ls", v->dir);
    if (!V3SceneRoot(root)) return;
    float ws = p->terrWorld[2], half = p->terrWorld[3] * ws / 2;
    int whole = !(p->terrArea[2] > 0);
    float ax0 = -1e30f, az0 = -1e30f, ax1 = 1e30f, az1 = 1e30f;
    if (!whole) { ax0 = (p->terrArea[0] - p->terrWorld[0]) * ws; az0 = (p->terrArea[1] - p->terrWorld[1]) * ws; ax1 = ax0 + p->terrArea[2] * ws; az1 = az0 + p->terrArea[2] * ws; }
    struct { char an[96]; VoxPart *m; float lowY; } mc[16]; int nmc = 0;     // the models, loaded once each
    v->cinst = (struct V3CInst *)calloc((size_t)v->ncpt, sizeof *v->cinst);
    if (!v->cinst) return;
    v->cv0 = p->ntv; v->glowAll = 1;                                // (their glow textures added: the "not yet done" look)
    int here[8] = { 0 }, mat[8], num[8] = { 0 }; for (int l = 0; l < 8; l++) mat[l] = -1;
    for (int c = 0; c < v->ncpt; c++) {
        const struct V3CPt *cp = &v->cpt[c];
        int nth = ++num[cp->list < 8 ? cp->list : 7];                  // (its number in its list, whether drawn here or not)
        if (cp->island[0] && V3CollName(v->clist[cp->list])) continue;   // inside an island: drawn there, as the island's own model (user .250)
        // not drawn: an island with no known way in, or a point with no placed object that looks like an island's own
        // coordinates (near 0, 0, 0). Others with no placed object found (the medallions) are drawn at the list's position.
        if (cp->noPos || (!cp->placed && !cp->island[0] && fabsf(cp->T[0]) < 300 && fabsf(cp->T[2]) < 300 && fabsf(cp->T[1]) < 50)) continue;
        if (cp->T[0] + half < ax0 || cp->T[0] + half > ax1 || cp->T[2] + half < az0 || cp->T[2] + half > az1) continue;
        char ent[VOX_MATN]; const char *lab = V3CollName(v->clist[cp->list]);
        if (!lab) snprintf(ent, sizeof ent, "Marker: %s", v->clist[cp->list]);
        else if (cp->island[0]) {                                   // each one its own entry (user .250): "Collectable: P-Switch: 012 at -2294, 3317"
            const char *ib = !_strnicmp(cp->island, "Island_", 7) ? cp->island + 7 : cp->island; char isn[40]; snprintf(isn, sizeof isn, "%s", ib);
            size_t L = strlen(isn); if (L > 4 && !_stricmp(isn + L - 4, "_Fix")) isn[L - 4] = 0;
            snprintf(ent, sizeof ent, "Collectable: %s: %03d at %s tunnel", lab, nth, isn);
        } else snprintf(ent, sizeof ent, "Collectable: %s: %03d at %.0f, %.0f", lab, nth, cp->T[0], cp->T[2]);
        int k = 0; while (k < nmc && strcmp(mc[k].an, cp->an)) k++;
        if (k == nmc && nmc < 16) {
            snprintf(mc[k].an, sizeof mc[k].an, "%s", cp->an); mc[k].m = NULL; mc[k].lowY = 0; nmc++;
            wchar_t mp[2300];
            if (cp->an[0] && V3ModelPath(v, root, cp->an, 0, mp, 2300)) {
                VoxPart *m = (VoxPart *)calloc(1, sizeof(VoxPart));
                if (m && (!VoxLoadBfres(m, mp) || !m->nti)) { VoxFreePart(m); free(m); m = NULL; }
                mc[k].m = m;
            }
        }
        VoxPart *m = k < nmc ? mc[k].m : NULL;
        struct V3CInst *in = &v->cinst[v->ncinst]; in->cpt = c; in->v0 = p->ntv; in->mat = -1;
        if (!m) {                                                   // no model: a small diamond
            int mi = V3AddMarkerSz(v, p, cp->T, half, ent, 1.5f, 0); if (mi < 0) continue;
            mat[cp->list] = mi; in->mat = mi; v->matList[mi] = (signed char)cp->list;
        } else {
            const float *T = cp->T, *Rr = cp->R, *S = cp->S;
            float cx = cosf(Rr[0]), sx = sinf(Rr[0]), cy = cosf(Rr[1]), sy = sinf(Rr[1]), cz = cosf(Rr[2]), sz = sinf(Rr[2]);
            size_t nv0 = p->ntv, nt0 = p->nti;
            if (!V3Reserve(v, p, nv0 + m->ntv, nt0 + m->nti)) break;
            for (size_t q = 0; q < m->ntv; q++) {                   // (as the placed objects: scale, then about X, Y, Z)
                float x = m->tv[q * 3] * S[0], yy = m->tv[q * 3 + 1] * S[1], zz = m->tv[q * 3 + 2] * S[2];
                float y1 = yy * cx - zz * sx, z1 = yy * sx + zz * cx, x2 = x * cy + z1 * sy, z2 = -x * sy + z1 * cy, x3 = x2 * cz - y1 * sz, y3 = x2 * sz + y1 * cz;
                float *o = p->tv + (nv0 + q) * 3; o[0] = x3 + T[0] + half; o[1] = y3 + T[1]; o[2] = z2 + T[2] + half;
                if (p->tuv) { if (m->tuv) memcpy(p->tuv + (nv0 + q) * 2, m->tuv + q * 2, 8); else p->tuv[(nv0 + q) * 2] = p->tuv[(nv0 + q) * 2 + 1] = 0; }
            }
            int had = p->nmat, mi = PhMat(p, ent); if (mi < 0 || mi >= VOX_MAXMAT) break;
            if (mi >= had) p->startHidden[mi] = 0;
            size_t added = 0;
            for (size_t q = 0; q < m->nti; q++) {
                if (m->tmat && m->startHidden[m->tmat[q]]) continue;      // (far / spare versions)
                for (int e = 0; e < 3; e++) p->ti[(nt0 + added) * 3 + e] = (uint32_t)(nv0 + m->ti[q * 3 + e]);
                p->ttex[nt0 + added] = V3TexSlot(v, m, m->tmat ? m->tmat[q] : 0);
                p->tmat[nt0 + added] = (uint16_t)mi; p->matCount[mi]++; added++;
            }
            p->ntv = nv0 + m->ntv; p->nti = nt0 + added; p->solid = p->nti;
            mat[cp->list] = mi; in->mat = mi; v->matList[mi] = (signed char)cp->list;
        }
        in->v1 = p->ntv;
        float lo = 1e30f, hi = -1e30f; for (size_t q = in->v0; q < in->v1; q++) { float yv = p->tv[q * 3 + 1]; if (yv < lo) lo = yv; if (yv > hi) hi = yv; }
        in->A[0] = cp->T[0] + half; in->A[1] = lo < 1e29f ? lo : cp->T[1]; in->A[2] = cp->T[2] + half; in->h = hi > lo ? (hi - lo) / 2 : 1;
        here[cp->list]++; v->ncinst++;
    }
    v->glowAll = 0;
    for (int k = 0; k < nmc; k++) if (mc[k].m) { VoxFreePart(mc[k].m); free(mc[k].m); }
    size_t nv = p->ntv - v->cv0;                                     // (the real-size copy, for enlarging)
    v->corig = nv ? (float *)malloc(nv * 3 * sizeof(float)) : NULL;
    if (v->corig) memcpy(v->corig, p->tv + v->cv0 * 3, nv * 3 * sizeof(float));
    if (V3CollS(v) != 1) V3CollApplyScale(v);
    for (int l = 0; l < v->nclist && v->ncoll < 8; l++) {
        if (mat[l] < 0) continue;
        int k = v->ncoll++; v->coll[k].mat = mat[l]; v->coll[k].list = l;
        int q = snprintf(v->coll[k].txt, sizeof v->coll[k].txt, "the game's collectible list %s\n%d here, of %d in the list", v->clfile[l], here[l], v->clall[l]);
        if (v->cltot[l] >= 0) q += snprintf(v->coll[k].txt + q, sizeof v->coll[k].txt - q, " (TotalNum %d)", v->cltot[l]);
        for (int a = 0; a < v->clnact[l] && q < (int)sizeof v->coll[k].txt - 100; a++) q += snprintf(v->coll[k].txt + q, sizeof v->coll[k].txt - q, "%s%s", a ? ", " : "\nobjects: ", v->clact[l][a]);
        if (V3CollS(v) != 1 && q < (int)sizeof v->coll[k].txt - 40) snprintf(v->coll[k].txt + q, sizeof v->coll[k].txt - q, "\nshown %g x their size", V3CollS(v));
    }
}
// Most cliffs, rocks and other fixed scenery are merged by the game into "gridify" pieces, one set per 1000 x 1000
// world square (X 0-15, Z 0-15; square X's centre is at (X - 7.5) x 1000): Model\Piece_Gridify_Game03_X12_Z04.
// Gridify_Game03_X12_Z04_<row><col>.bfres.zs (4 x 4 per square; Piece_Gridify_..._<row><col> are the coarser 2 x 2).
// Each part's name says what it came from (..._Mt_CmnObj_CliffICProc..._Mt_CliffWall_Blend): cliffs and ice are
// listed by area, everything else as "Scenery (other)", hidden at first. Area views only (the whole map would need
// about a thousand of these files).
static const char *V3PieceKind(const char *shape) {
    if (strstr(shape, "SpecialSurface")) return NULL;                 // drawn from its own placement already
    if (strstr(shape, "Iceberg")) return "Iceberg";
    const char *c = strstr(shape, "CmnObj_Cliff"); if (c) { const char *k = V3CliffKind(c); if (k) return k; }
    return "Scenery (other)";
}
// a ground piece's part (or a merged object) -> its entry: the object it came from, grouped by kind -
// "Cliffs: CliffVL012_A", "Ice cliffs: ...", "Icebergs: ...", "Scenery: Rock003_A" ("Scenery: other pieces" if the
// part doesn't name its object); "" for special surfaces (drawn from their own placements)
static void V3PieceEntry(const char *shape, char *out, size_t n) {
    out[0] = 0;
    const char *k = V3PieceKind(shape); if (!k) return;
    char g[24]; snprintf(g, sizeof g, "%s", k); char *cc = strchr(g, ':'); if (cc) *cc = 0;
    if (!strcmp(g, "Scenery (other)")) snprintf(g, sizeof g, "Scenery");
    // the object the part came from: the first of the game's object prefixes in its name (CmnObj_ dropped, like
    // everywhere in the list; the others kept: "EditObj_RoadsideMesh_Game03_X04_Z12")
    static const char *const pre[] = { "CmnObj_", "EditObj_", "Stage_", "EffectObj_", "SystemObj_", "MapObj_", "Npc_", "Enemy_" };
    const char *o = NULL; int cmn = 0;
    for (size_t i = 0; i < sizeof pre / sizeof pre[0]; i++) { const char *f = strstr(shape, pre[i]); if (f && (!o || f < o)) { o = f; cmn = i == 0; } }
    if (!o) {
        // no object name: per-square meshes say what and where in their material - "Mt_Road_Game03_X04_Z12_13_..."
        // (the road of map square X04 Z12, ground-piece cell 13) -> group "Road", entry "Game03_X04_Z12"
        for (const char *q = strstr(shape, "Mt_"); q; q = strstr(q + 3, "Mt_")) {
            const char *wd = q + 3, *us = strchr(wd, '_');
            if (!us || us == wd || us - wd > 20 || strncmp(us + 1, "Game03_X", 8)) continue;
            const char *sq = us + 1; size_t L2 = 0;                      // "Game03_X04_Z12"
            while (sq[L2] && L2 < 14) L2++;
            if (L2 < 14 || sq[10] != '_' || sq[11] != 'Z') continue;
            snprintf(out, n, "%.*s: %.*s", (int)(us - wd), wd, 14, sq);
            return;
        }
        snprintf(out, n, "%s: other pieces", g); return;
    }
    char nm[VOX_MATN]; size_t L = 0; if (cmn) o += 7;
    while (o[L] && o[L] != '|' && L + 1 < sizeof nm && strncmp(o + L, "_Mt_", 4) && strncmp(o + L, "__", 2)) L++;
    memcpy(nm, o, L); nm[L] = 0;
    if (L > 3 && !strcmp(nm + L - 3, "_00")) nm[L - 3] = 0;
    if (!strncmp(nm, "SFC", 3)) snprintf(g, sizeof g, "Surface");          // the game's surface objects (SFCGhostValley...)
    snprintf(out, n, "%s: %s", g, nm);
}
static void V3AddGridifyPieces(V3 *v) {
    VoxPart *p = &v->part;
    if (!(p->terrWorld[2] > 0) || p->gridW < 2) return;
    int whole = p->terrArea[2] <= 0;
    int coarse = whole && !v->resFull;     // the whole map at low / high: the coarse pieces (2 x 2 a square); full resolution: the fine ones (4 x 4)
    wchar_t root[2100]; swprintf(root, 2100, L"%ls", v->dir);
    if (!V3SceneRoot(root)) return;
    float ws = p->terrWorld[2], half = p->terrWorld[3] * ws / 2;
    float ax0 = -1e30f, az0 = -1e30f, ax1 = 1e30f, az1 = 1e30f;
    if (!whole) { ax0 = (p->terrArea[0] - p->terrWorld[0]) * ws; az0 = (p->terrArea[1] - p->terrWorld[1]) * ws; ax1 = ax0 + p->terrArea[2] * ws; az1 = az0 + p->terrArea[2] * ws; }
    int cx0 = 0, cx1 = 15, cz0 = 0, cz1 = 15;
    if (!whole) { cx0 = (int)floorf((ax0 - half) / 1000 + 8); cx1 = (int)floorf((ax1 - half) / 1000 + 8); cz0 = (int)floorf((az0 - half) / 1000 + 8); cz1 = (int)floorf((az1 - half) / 1000 + 8); }
    float cell = coarse ? 500.0f : 250.0f;                                 // fine pieces (4 x 4) in areas and at full resolution, coarse (2 x 2) on the whole map
    // every piece file of the squares in view, with where its cell's centre is
    typedef struct { wchar_t *path; float offx, offz; } V3Piece;
    V3Piece *list = NULL; int nlist = 0, caplist = 0;
    for (int cz = cz0; cz <= cz1; cz++) for (int cx = cx0; cx <= cx1; cx++) {
        if (cx < 0 || cz < 0 || cx > 15 || cz > 15) continue;
        wchar_t pat[2300]; swprintf(pat, 2300, coarse ? L"%ls\\Model\\Piece_Gridify_Game03_X%02d_Z%02d.Piece_Gridify_Game03_X%02d_Z%02d_*.bfres.zs"
                                                    : L"%ls\\Model\\Piece_Gridify_Game03_X%02d_Z%02d.Gridify_Game03_X%02d_Z%02d_*.bfres.zs", root, cx, cz, cx, cz);
        WIN32_FIND_DATAW fd; HANDLE fh = FindFirstFileW(pat, &fd);
        if (fh == INVALID_HANDLE_VALUE) continue;
        do {
            // which cell: the two digits before ".bfres.zs" = row (z) then column (x); a piece's vertices are relative to
            // its cell's centre (checked: the same cliff in a fine and a coarse piece lines up exactly that way)
            const wchar_t *dot = wcsstr(fd.cFileName, L".bfres.zs"); if (!dot || dot - fd.cFileName < 3) continue;
            int row = dot[-2] - L'0', col = dot[-1] - L'0'; if (row < 0 || row > 3 || col < 0 || col > 3) continue;
            if (nlist == caplist) { int c2 = caplist ? caplist * 2 : 256; V3Piece *nl = (V3Piece *)realloc(list, (size_t)c2 * sizeof *nl); if (!nl) break; list = nl; caplist = c2; }
            wchar_t mp[2300]; swprintf(mp, 2300, L"%ls\\Model\\%ls", root, fd.cFileName);
            list[nlist].path = _wcsdup(mp);
            list[nlist].offx = (cx - 8) * 1000 + (col + 0.5f) * cell; list[nlist].offz = (cz - 8) * 1000 + (row + 0.5f) * cell;
            nlist++;
        } while (FindNextFileW(fh, &fd));
        FindClose(fh);
    }
    // load them on all cores, a batch at a time (each loaded piece is held until it's merged), then merge in order
    V3StageCount(v, L"Loading the ground pieces (cliffs, rocks...)", 650, 150, nlist);
    for (int b0 = 0; b0 < nlist && !v->cancel; b0 += 48) {
        int bn = nlist - b0 < 48 ? nlist - b0 : 48;
        V3LoadJob jobs[48]; memset(jobs, 0, sizeof jobs);
        for (int j = 0; j < bn; j++) { jobs[j].path = list[b0 + j].path; jobs[j].done = &v->ldDone; }
        V3ParallelFor(bn, V3LoadJobFn, jobs);
        for (int j = 0; j < bn; j++) {
            VoxPart *m = jobs[j].part; if (!m) continue;
            float offx = list[b0 + j].offx, offz = list[b0 + j].offz;
            size_t nv0 = p->ntv, nt0 = p->nti;
            int32_t *remap = V3Reserve(v, p, nv0 + m->ntv, nt0 + m->nti) ? (int32_t *)malloc(m->ntv * sizeof(int32_t)) : NULL;
            if (!remap) { VoxFreePart(m); free(m); continue; }
            for (size_t k = 0; k < m->ntv; k++) remap[k] = -1;
            int matOf[256]; for (int k = 0; k < 256; k++) matOf[k] = -2;
            size_t added = 0, used = 0;
            for (size_t k = 0; k < m->nti; k++) {
                unsigned pt = m->tmat ? m->tmat[k] : 0;          // (every part, even ones whose bone starts hidden)
                if (matOf[pt] == -2) {
                    char both[200]; snprintf(both, sizeof both, "%s|%s", m->shapeFull[pt][0] ? m->shapeFull[pt] : m->matName[pt], m->matFull[pt]);
                    char ent[VOX_MATN]; V3PieceEntry(both, ent, sizeof ent);
                    // a special surface merged into the ground pieces whose object has no model file of its own (MKW's
                    // ghost swamp, CmnObj_SpecialSurfaceGhostValley000_A: only a marker from its placement) is drawn from
                    // here: "Surface: GhostValley000_A - Marsh00". (Those with a model are drawn from it - skipped here.)
                    const char *ss = strstr(both, "CmnObj_SpecialSurface");
                    if (!ent[0] && ss) {
                        char obj[128]; size_t ol = 0;
                        while (ss[ol] && ol < sizeof obj - 1 && strncmp(ss + ol, "_Mt_", 4) && ss[ol] != '|') { obj[ol] = ss[ol]; ol++; }
                        obj[ol] = 0;
                        char base2[128]; snprintf(base2, sizeof base2, "%s", obj); char *us = strrchr(base2, '_'); if (us) *us = 0;
                        const wchar_t *mdir = wcsstr(jobs[j].path, L"\\Model\\");
                        BOOL hasModel = TRUE;
                        if (mdir && us) {
                            wchar_t mf[2400]; swprintf(mf, 2400, L"%.*ls\\Model\\%hs.%hs.bfres.zs", (int)(mdir - jobs[j].path), jobs[j].path, base2, obj);
                            hasModel = GetFileAttributesW(mf) != INVALID_FILE_ATTRIBUTES;
                        }
                        if (!hasModel) {
                            char sh[128]; V3ObjShort(obj, sh, sizeof sh);
                            const char *s2 = !strncmp(sh, "SpecialSurface", 14) ? sh + 14 : sh;
                            const char *part = strstr(both, "_Mt_"); part = part ? part + 4 : (m->matName[pt]);
                            char pn[64]; snprintf(pn, sizeof pn, "%s", part); char *bar = strchr(pn, '|'); if (bar) *bar = 0;
                            snprintf(ent, sizeof ent, "Surface: %s - %s", s2, pn);
                        }
                    }
                    int had = p->nmat;
                    matOf[pt] = ent[0] ? PhMat(p, ent) : -1;
                    // (scenery starts hidden - except the game's water surfaces and waterfalls merged into the pieces:
                    // "Scenery: WaterSurface000_K" (rivers / rapids, e.g. at the foot of ShortWaterFall000_E) and
                    // "Scenery: ShortWaterFall000_E" - hidden, the rivers looked missing in .228)
                    int wet = strstr(ent, "WaterSurface") || strstr(ent, "WaterFall") || strstr(ent, "Waterfall");
                    if (ent[0] && !strncmp(ent, "Scenery:", 8) && !wet && matOf[pt] >= had && matOf[pt] < VOX_MAXMAT) p->startHidden[matOf[pt]] = 1;
                    if (matOf[pt] >= 0 && matOf[pt] < VOX_MAXMAT) {
                        int mi = matOf[pt]; v->fromPiece[mi] = 1;
                        char line[260]; snprintf(line, sizeof line, "%s\n", both);           // (each part name once per entry, up to 64 KB)
                        size_t ol = v->pieceTxt[mi] ? strlen(v->pieceTxt[mi]) : 0;
                        if (ol < 65536 && (!v->pieceTxt[mi] || !strstr(v->pieceTxt[mi], line))) {
                            char *nt = (char *)realloc(v->pieceTxt[mi], ol + strlen(line) + 1);
                            if (nt) { strcpy(nt + ol, line); v->pieceTxt[mi] = nt; }
                        }
                    }
                }
                if (matOf[pt] < 0) continue;
                const uint32_t *q = m->ti + k * 3;
                if (q[0] >= m->ntv || q[1] >= m->ntv || q[2] >= m->ntv) continue;   // (a bad index would write past the arrays: crash)
                float tx = 0, tz = 0; for (int c = 0; c < 3; c++) { tx += (m->tv[q[c] * 3] + offx + half) / 3; tz += (m->tv[q[c] * 3 + 2] + offz + half) / 3; }
                if (v->walk) {  // walking's tiles: every triangle reaching into the tile (see the placed objects)
                    float x0 = 1e30f, x1 = -1e30f, z0 = 1e30f, z1 = -1e30f;
                    for (int c = 0; c < 3; c++) { float X = m->tv[q[c] * 3] + offx + half, Z = m->tv[q[c] * 3 + 2] + offz + half; if (X < x0) x0 = X; if (X > x1) x1 = X; if (Z < z0) z0 = Z; if (Z > z1) z1 = Z; }
                    if (x1 < ax0 || x0 > ax1 || z1 < az0 || z0 > az1) continue;
                } else if (tx < ax0 || tx > ax1 || tz < az0 || tz > az1) continue;
                uint32_t *o = p->ti + (nt0 + added) * 3;
                for (int c = 0; c < 3; c++) {
                    if (remap[q[c]] < 0) {
                        remap[q[c]] = (int32_t)used; float *d = p->tv + (nv0 + used) * 3; const float *sv = m->tv + q[c] * 3;
                        d[0] = sv[0] + offx + half; d[1] = sv[1]; d[2] = sv[2] + offz + half;
                        if (m->tuv) memcpy(p->tuv + (nv0 + used) * 2, m->tuv + (size_t)q[c] * 2, 8);
                        used++;
                    }
                    o[c] = (uint32_t)(nv0 + remap[q[c]]);
                }
                p->ttex[nt0 + added] = V3TexSlot(v, m, pt);
                p->tmat[nt0 + added] = (uint16_t)matOf[pt]; p->matCount[matOf[pt]]++; added++;
            }
            free(remap);
            p->ntv = nv0 + used; p->nti = nt0 + added; p->solid = p->nti;
            VoxFreePart(m); free(m);
        }
    }
    for (int i = 0; i < nlist; i++) free(list[i].path);
    free(list);
}
/* ------------------------------------------------------------------ texture cache
   Shrunk textures are kept in <exe folder>\tex_cache\<hash>.bin (header: "NSTC", width, height, see-through flag,
   the source file's size and time; then RGBA), so the next opening doesn't decode them again. A changed source file
   (another game version / a new dump) is decoded again. */
typedef struct { char magic[4]; int w, h, alpha; uint64_t srcSize, srcTime; } V3CacheHead;
static int V3SourceStamp(const wchar_t *modelPath, const char *name, uint64_t *sz, uint64_t *tm) {
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(modelPath, roots);
    for (int r = 0; r < nr; r++) {
        wchar_t f[1200]; swprintf(f, 1200, L"%ls\\Tex\\%hs.bntx.zs", roots[r], name);
        WIN32_FILE_ATTRIBUTE_DATA a;
        if (GetFileAttributesExW(f, GetFileExInfoStandard, &a)) {
            *sz = ((uint64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow; *tm = ((uint64_t)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
            return 1;
        }
    }
    return 0;
}
static void V3CachePath(const wchar_t *modelPath, const char *name, int size, const char *kind, wchar_t *out, size_t n) {
    wchar_t exe[1024]; GetModuleFileNameW(NULL, exe, 1024); wchar_t *sl = wcsrchr(exe, L'\\'); if (sl) *sl = 0;
    char key[1400]; snprintf(key, sizeof key, "%ls|%s|%d|%s", modelPath, name, size, kind);
    const char *k2 = key;
    unsigned long long h = 1469598103934665603ULL; for (const char *q = k2; *q; q++) { h ^= (unsigned char)*q; h *= 1099511628211ULL; }
    swprintf(out, n, L"%ls\\tex_cache\\%016llx.bin", exe, h);
}
#define V3_DISK_CACHE 0     // off: it saved only a few seconds per opening for ~50 MB of disk
static unsigned char *V3CacheLoad(const wchar_t *path, uint64_t sz, uint64_t tm, int *w, int *h, int *alpha) {
    if (!V3_DISK_CACHE) return NULL;
    size_t n; unsigned char *b = VoxReadFile(path, &n); if (!b) return NULL;
    V3CacheHead hd; if (n < sizeof hd) { free(b); return NULL; }
    memcpy(&hd, b, sizeof hd);
    if (memcmp(hd.magic, "NSTC", 4) || hd.srcSize != sz || hd.srcTime != tm || hd.w < 1 || hd.h < 1 || hd.w > 8192 || hd.h > 8192 ||
        n < sizeof hd + (size_t)hd.w * hd.h * 4) { free(b); return NULL; }
    unsigned char *px = (unsigned char *)malloc((size_t)hd.w * hd.h * 4);
    if (px) memcpy(px, b + sizeof hd, (size_t)hd.w * hd.h * 4);
    free(b); *w = hd.w; *h = hd.h; *alpha = hd.alpha; return px;
}
static void V3CacheSave(const wchar_t *path, uint64_t sz, uint64_t tm, const unsigned char *px, int w, int h, int alpha) {
    if (!V3_DISK_CACHE) return;
    wchar_t dir[1100]; swprintf(dir, 1100, L"%ls", path); wchar_t *sl = wcsrchr(dir, L'\\'); if (sl) { *sl = 0; CreateDirectoryW(dir, NULL); }
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); if (f == INVALID_HANDLE_VALUE) return;
    V3CacheHead hd; memcpy(hd.magic, "NSTC", 4); hd.w = w; hd.h = h; hd.alpha = alpha; hd.srcSize = sz; hd.srcTime = tm;
    DWORD wr; WriteFile(f, &hd, sizeof hd, &wr, NULL); WriteFile(f, px, (DWORD)((size_t)w * h * 4), &wr, NULL); CloseHandle(f);
}
// the placed scenery's textures: each read from Tex\<name>.bntx.zs, made small (they're seen from far off) and decoded
// on all cores. Kept between loads.
typedef struct { V3 *v; int slot, size; unsigned char *px; int w, h, alpha; } V3TexJob;
static void V3TexJobFn(void *ctx, int i) {
    V3TexJob *j = (V3TexJob *)ctx + i;
    char nmc[128]; snprintf(nmc, sizeof nmc, "%s", j->v->mtexName[j->slot]);
    { size_t L = strlen(nmc); if (L > 2 && !strcmp(nmc + L - 2, "!c")) nmc[L - 2] = 0; }   // (the clamp mark: the same file)
    const char *name = nmc;
    uint64_t sz = 0, tm = 0; wchar_t cp[1200]; int haveStamp = V3SourceStamp(j->v->dir, name, &sz, &tm);
    if (haveStamp) {
        V3CachePath(j->v->dir, name, j->size, "mdl", cp, 1200);
        int cw, ch, ca; unsigned char *c = V3CacheLoad(cp, sz, tm, &cw, &ch, &ca);
        if (c) { j->px = c; j->w = cw; j->h = ch; j->alpha = ca; return; }
    }
    int w = 0, h = 0, cut = 0; unsigned char *px = NULL;
    const char *bar = strchr(name, '|');
    if (bar) {
        // "albedo|emission", both array textures (one layer per state): the state whose glow is brightest (a ? panel
        // not yet driven through: its yellow "?"), albedo + glow
        char an[128], en[128]; snprintf(an, sizeof an, "%.*s", (int)(bar - name), name); snprintf(en, sizeof en, "%s", bar + 1);
        int nl = 0, best = 0; double bestL = -1; unsigned char *em = NULL; int ew = 0, eh = 0;
        for (int L = 0; L < 8; L++) {
            int w2 = 0, h2 = 0, n2 = 0; unsigned char *q = V3ReadTexL(j->v->dir, en, L, &w2, &h2, &n2);
            if (!L) nl = n2;
            // (the most COLOURFUL glow, not the brightest: a P-switch's brightest layer is a plain white flash, which
            // turned it grey with a white P; the ? panel's is its yellow "?")
            if (q) { double sum = 0; for (size_t k = 0; k < (size_t)w2 * h2; k++) { int a = q[k * 4], b2 = q[k * 4 + 1], c2 = q[k * 4 + 2];
                     int mx = a > b2 ? (a > c2 ? a : c2) : (b2 > c2 ? b2 : c2), mn = a < b2 ? (a < c2 ? a : c2) : (b2 < c2 ? b2 : c2); sum += mx - mn; }
                     if (sum > bestL) { bestL = sum; best = L; free(em); em = q; ew = w2; eh = h2; } else free(q); }
            if (L + 1 >= nl) break;
        }
        px = V3ReadTexL(j->v->dir, an, best, &w, &h, NULL);
        if (px && em && ew > 0 && eh > 0)
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
                unsigned char *d = px + ((size_t)y * w + x) * 4; const unsigned char *q = em + ((size_t)(y * eh / h) * ew + x * ew / w) * 4;
                for (int c = 0; c < 3; c++) { int v2 = d[c] + q[c] * 5 / 2; d[c] = (unsigned char)(v2 > 255 ? 255 : v2); }   // (glow x2.5: lit as in the game, not shaded)
            }
        free(em);
    } else if (strchr(name, '#')) {
        // "albedo#opacity": the opacity map (its red channel) goes into alpha
        const char *hs = strchr(name, '#'); char an[128]; snprintf(an, sizeof an, "%.*s", (int)(hs - name), name);
        px = V3ReadTex(j->v->dir, an, &w, &h);
        int ow = 0, oh = 0; unsigned char *op = px ? V3ReadTex(j->v->dir, hs + 1, &ow, &oh) : NULL;
        if (op && ow > 0 && oh > 0) {
            int ch = V3OpcChan(op, ow, oh);
            /* a see-through glass rather than a cut-out shape (IslandLevelModel12's Mt_GlassVoidHouseEmeraldBox01, user 23:47:
               a jagged ring of holes where the game draws a solid patterned disc): mostly in-between values, which the
               game blends; cutting them at half made holes. Over 40% of the map between 30 and 225: drawn solid (our
               choice - the map doesn't blend models) */
            size_t mid = 0, tot = (size_t)ow * oh;
            for (size_t k = 0; k < tot; k++) { int a = op[k * 4 + ch]; if (a > 30 && a < 225) mid++; }
            if (mid * 10 <= tot * 4) {
                cut = 1;
                for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
                    px[((size_t)y * w + x) * 4 + 3] = op[((size_t)(y * oh / h) * ow + (x * ow / w)) * 4 + ch];
            }
        }
        free(op);
    } else px = V3ReadTex(j->v->dir, name, &w, &h);
    if (!px || w < 1 || h < 1) { free(px); return; }
    if (strstr(name, "Lava") && strlen(name) > 4 && !strcmp(name + strlen(name) - 4, "_Alb")) {
        // lava glows in the game (its _Emm texture); added on top so it isn't a dull brown
        char en[160]; snprintf(en, sizeof en, "%.*s_Emm", (int)strlen(name) - 4, name);
        int ew = 0, eh = 0; unsigned char *em = V3ReadTex(j->v->dir, en, &ew, &eh);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            unsigned char *d = px + ((size_t)y * w + x) * 4;
            int e[3];
            if (em && ew > 0 && eh > 0) {
                const unsigned char *q = em + ((size_t)(y * eh / h) * ew + x * ew / w) * 4;
                int g = (q[0] * 3 + q[1] * 6 + q[2]) / 10, grey = abs(q[0] - q[1]) < 12 && abs(q[1] - q[2]) < 12;
                if (grey) { e[0] = g; e[1] = g * 45 / 100; e[2] = g / 10; } else { e[0] = q[0]; e[1] = q[1]; e[2] = q[2]; }
            } else {                                     // no glow map: brighten the bright parts toward orange
                int g = (d[0] * 3 + d[1] * 6 + d[2]) / 10; e[0] = g; e[1] = g * 40 / 100; e[2] = 0;
            }
            for (int c = 0; c < 3; c++) { int v2 = d[c] + e[c] * 2; d[c] = (unsigned char)(v2 > 255 ? 255 : v2); }
        }
        free(em);
    }
    int W = w, H = h; while (W > j->size || H > j->size) { W = W > 1 ? W / 2 : 1; H = H > 1 ? H / 2 : 1; }
    unsigned char *o = (unsigned char *)malloc((size_t)W * H * 4); if (!o) { free(px); return; }
    int sx = w / W, sy = h / H, al = 0;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {               // box filter
        unsigned acc[4] = { 0, 0, 0, 0 }, wc[3] = { 0, 0, 0 }, aw = 0, amax = 0;
        for (int yy = 0; yy < sy; yy++) for (int xx = 0; xx < sx; xx++) {
            const unsigned char *q = px + ((size_t)(y * sy + yy) * w + x * sx + xx) * 4; for (int c = 0; c < 4; c++) acc[c] += q[c];
            for (int c = 0; c < 3; c++) wc[c] += q[c] * q[3];
            aw += q[3]; if (q[3] > amax) amax = q[3];
        }
        unsigned char *d = o + ((size_t)y * W + x) * 4; for (int c = 0; c < 4; c++) d[c] = (unsigned char)(acc[c] / (sx * sy));
        if (cut) {
            // cut-out by an opacity map (thin cables, wires): shrinking by averaging would fade them below the cut-off
            // and they'd vanish - keep a texel solid if any of its source texels is, coloured by the solid ones only
            d[3] = (unsigned char)amax;
            if (aw) for (int c = 0; c < 3; c++) d[c] = (unsigned char)(wc[c] / aw);
        }
        if (d[3] < 128) al = 1;
    }
    free(px);
    j->px = o; j->w = W; j->h = H; j->alpha = al;
    if (haveStamp) V3CacheSave(cp, sz, tm, o, W, H, al);
}
static void V3TexJobCounted(void *ctx, int i) { V3TexJobFn(ctx, i); InterlockedIncrement(&((V3TexJob *)ctx)[i].v->ldDone); }
static void V3LoadModelTextures(V3 *v) {
    int size = v->part.terrArea[2] > 0 ? 256 : 64;
    V3TexJob *jobs = (V3TexJob *)calloc(v->nmtex + 1, sizeof *jobs); int nj = 0;
    if (!jobs) return;
    // the textures already loaded, by name (a hash table: with thousands of each, comparing every pair took seconds)
    unsigned hn = 1; while (hn < (unsigned)v->ntex * 2 + 2) hn <<= 1;
    int *ht = (int *)malloc(hn * sizeof(int));
    #define V3KEYHASH(s_) ({ unsigned h_ = 2166136261u; for (const unsigned char *c_ = (const unsigned char *)(s_); *c_; c_++) h_ = (h_ ^ *c_) * 16777619u; h_; })
    if (ht) { for (unsigned i = 0; i < hn; i++) ht[i] = -1;
              for (int t = 0; t < v->ntex; t++) { unsigned h = V3KEYHASH(v->tex[t].key) & (hn - 1); while (ht[h] >= 0) h = (h + 1) & (hn - 1); ht[h] = t; } }
    for (int i = 0; i < v->nmtex; i++) {
        int sz = v->mtexBig && v->mtexBig[i] ? (v->mtexBig[i] == 2 ? 2048 : 256) : size;   // (DKB voxel materials: tiled over the ground, so bigger)
        char key[200]; snprintf(key, sizeof key, "mdl|%d|%s", sz, v->mtexName[i]);
        int k = -1;
        if (ht) { unsigned h = V3KEYHASH(key) & (hn - 1); while (ht[h] >= 0) { if (!strcmp(v->tex[ht[h]].key, key)) { k = ht[h]; break; } h = (h + 1) & (hn - 1); } }
        else for (int t = 0; t < v->ntex; t++) if (!strcmp(v->tex[t].key, key)) { k = t; break; }
        v->mtexTex[i] = k;
        if (k < 0) { jobs[nj].v = v; jobs[nj].slot = i; jobs[nj].size = sz; nj++; }
    }
    #undef V3KEYHASH
    free(ht);
    V3StageCount(v, L"Loading the objects' textures", 840, 90, nj);
    V3ParallelFor(nj, V3TexJobCounted, jobs);
    for (int j = 0; j < nj; j++) {
        if (v->ntex >= V3_MAXTEX) { if (jobs[j].px) v->texDropped++; free(jobs[j].px); continue; }
        int k = v->ntex++; snprintf(v->tex[k].key, sizeof v->tex[k].key, "mdl|%d|%s", jobs[j].size, v->mtexName[jobs[j].slot]);
        v->tex[k].rgba = jobs[j].px; v->tex[k].w = jobs[j].w; v->tex[k].h = jobs[j].h; v->tex[k].alpha = jobs[j].alpha; v->tex[k].id = 0;
        v->mtexTex[jobs[j].slot] = jobs[j].px ? k : -1;
    }
    free(jobs);
}
/* Baked light probes for the whole course: Env\World_<scene>.dlpr.zs. After "DLPR", version: a 128 x 128 map of
   the world (one byte per 125-unit square: how many probes are in use there, 0-4; row = z, column = x), then one
   block of 164 floats per square in the same order: 4 probes of 40 floats (32 light values, then position slots
   that are empty here) and the stack: lowest height, then the spacing up to the 2nd, 3rd and 4th probe. The
   square's probes stand at its corner: x = column x 125 - 8000, z = row x 125 - 8000 (checked against the .dlpg
   files, which give the positions). Kept per probe: x, y, z in this view's coordinates, then the 32 values. */
#define V3_PRB_STRIDE 35
static void V3LoadProbes(V3 *v) {
    free(v->prbLoad); v->prbLoad = NULL; v->nprbLoad = 0; v->nprbFineLoad = 0; v->prbFileLoad[0] = 0;
    VoxPart *p = &v->part;
    if (!(p->terrWorld[2] > 0)) return;
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
    wchar_t path[1200] = L""; int found = 0;
    for (int r = 0; r < nr && !found; r++) {
        wchar_t pat[1200]; swprintf(pat, 1200, L"%ls\\Env\\World_*.dlpr.zs", roots[r]);
        WIN32_FIND_DATAW fd; HANDLE fh = FindFirstFileW(pat, &fd);
        if (fh == INVALID_HANDLE_VALUE) continue;
        do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { swprintf(path, 1200, L"%ls\\Env\\%ls", roots[r], fd.cFileName); found = 1; } } while (!found && FindNextFileW(fh, &fd));
        FindClose(fh);
    }
    if (!found) return;
    size_t n = 0; unsigned char *f = VoxReadFile(path, &n); if (!f) return;
    size_t dn = 0; unsigned char *d = VoxUnzstd(f, n, &dn); free(f);
    if (!d || dn < 8 + 16384 + (size_t)16384 * 656 || memcmp(d, "DLPR", 4)) { free(d); return; }
    const unsigned char *map = d + 8; const float *blk = (const float *)(d + 8 + 16384);
    float ws = p->terrWorld[2], half = p->terrWorld[3] * ws / 2;
    float ax0 = -1e30f, az0 = -1e30f, ax1 = 1e30f, az1 = 1e30f;                    // an area view: its probes only
    if (p->terrArea[2] > 0) { ax0 = (p->terrArea[0] - p->terrWorld[0]) * ws; az0 = (p->terrArea[1] - p->terrWorld[1]) * ws; ax1 = ax0 + p->terrArea[2] * ws; az1 = az0 + p->terrArea[2] * ws; }
    int total = 0; for (int i = 0; i < 16384; i++) total += map[i] > 4 ? 4 : map[i];
    v->prbLoad = (float *)malloc((size_t)(total ? total : 1) * V3_PRB_STRIDE * sizeof(float));
    if (!v->prbLoad) { free(d); return; }
    for (int i = 0; i < 16384; i++) {
        int L = map[i] > 4 ? 4 : map[i]; if (!L) continue;
        const float *b = blk + (size_t)i * 164;
        float x = (i % 128) * 125.0f - 8000 + half, z = (i / 128) * 125.0f - 8000 + half;
        if (x < ax0 || x > ax1 || z < az0 || z > az1) continue;
        float y = b[160];
        for (int k = 0; k < L; k++) {
            if (k) y += b[160 + k];
            float *o = v->prbLoad + (size_t)v->nprbLoad * V3_PRB_STRIDE;
            o[0] = x; o[1] = y; o[2] = z; memcpy(o + 3, b + k * 40, 32 * sizeof(float));
            v->nprbLoad++;
        }
    }
    free(d);
    const wchar_t *fn = wcsrchr(path, L'\\'); snprintf(v->prbFileLoad, sizeof v->prbFileLoad, "%ls", fn ? fn + 1 : path);
    v->nprbFineLoad = 0;
    if (!(p->terrArea[2] > 0)) return;
    /* a full-detail area: the finer grids too - Env\World_<scene>_X###_Z###_<n>.dlpg.zs, one per 125-unit square that
       needs more detail (towns, tunnels, bridges...): 40-float probes with their own position (floats 33-35, world
       coordinates), each vertical stack followed by 4 floats (lowest height, spacing x 3) */
    wchar_t edir[1200]; swprintf(edir, 1200, L"%ls", path); { wchar_t *sl = wcsrchr(edir, L'\\'); if (sl) *sl = 0; }
    int X0 = (int)floorf((ax0 - half + 8000) / 125), X1 = (int)ceilf((ax1 - half + 8000) / 125) - 1;
    int Z0 = (int)floorf((az0 - half + 8000) / 125), Z1 = (int)ceilf((az1 - half + 8000) / 125) - 1;
    if (X0 < 0) X0 = 0; if (Z0 < 0) Z0 = 0; if (X1 > 127) X1 = 127; if (Z1 > 127) Z1 = 127;
    int cap = total ? total : 1;                         // (what the list was made for)
    for (int Z = Z0; Z <= Z1; Z++) for (int X = X0; X <= X1; X++) {
        wchar_t pat[1300]; swprintf(pat, 1300, L"%ls\\World_*_X%03d_Z%03d_*.dlpg.zs", edir, X, Z);
        WIN32_FIND_DATAW fd; HANDLE fh = FindFirstFileW(pat, &fd);
        if (fh == INVALID_HANDLE_VALUE) continue;
        do {
            wchar_t gp[1400]; swprintf(gp, 1400, L"%ls\\%ls", edir, fd.cFileName);
            size_t gn = 0; unsigned char *gf = VoxReadFile(gp, &gn); if (!gf) continue;
            size_t gdn = 0; unsigned char *g = VoxUnzstd(gf, gn, &gdn); free(gf);
            if (!g || gdn < 8 + 160 || memcmp(g, "DLPG", 4)) { free(g); continue; }
            size_t n = (gdn - 8) / 4; float *f = (float *)malloc(n * sizeof(float)); if (!f) { free(g); continue; }
            memcpy(f, g + 8, n * sizeof(float)); free(g);
            for (size_t o = 0; o + 40 <= n; ) {
                int stack = f[o + 1] > 0.01f && fabsf(f[o + 1] - f[o + 2]) < 1e-3f && fabsf(f[o + 2] - f[o + 3]) < 1e-3f;
                if (!stack && f[o + 35] == 0.0f && fabsf(f[o + 39]) < 1e-30f && fabsf(f[o + 32]) < 1e6f && fabsf(f[o + 33]) < 1e6f && fabsf(f[o + 34]) < 1e6f) {
                    if (v->nprbLoad >= cap) {
                        cap = cap * 2; float *np = (float *)realloc(v->prbLoad, (size_t)cap * V3_PRB_STRIDE * sizeof(float));
                        if (!np) break; v->prbLoad = np;
                    }
                    float *q = v->prbLoad + (size_t)v->nprbLoad * V3_PRB_STRIDE;
                    q[0] = f[o + 32] + half; q[1] = f[o + 33]; q[2] = f[o + 34] + half; memcpy(q + 3, f + o, 32 * sizeof(float));
                    v->nprbLoad++; v->nprbFineLoad++;
                    o += 40;
                } else o += 4;
            }
            free(f);
        } while (FindNextFileW(fh, &fd));
        FindClose(fh);
    }
}
/* Sound (acoustic) probes, full-detail areas only: Sound\\Acoustic\\Probe\\<scene>\\A_B.dapg.zs, 32 x 32 files of
   500 x 500 m covering the 16 km world, each a 64 x 64 grid of 7.8 m cells: u32 64, then 64 x 64 u16 (running total
   of records up to that cell), then 124-byte records: lowest and highest height (2 floats), 2 u16, 4 floats, and 12
   pairs of (distance, u32 code) - probably the distance to the nearest surface in 12 directions and what it is made
   of. Which file number is x and which z, and the cell order, aren't known: all 4 ways are tried against the ground
   heights (a cell's lowest height should sit on the ground) and the best kept.
   Kept per record: x, y (lowest height), z, then lo, hi, n1, n2, 4 values, 12 distances, 12 codes (low byte). */
#define V3_SND_STRIDE 35
static void V3LoadSounds(V3 *v) {
    free(v->sndLoad); v->sndLoad = NULL; v->nsndLoad = 0; v->sndOrientLoad = -1;
    VoxPart *p = &v->part;
    if (!(p->terrArea[2] > 0) || !(p->terrWorld[2] > 0) || p->gridW < 2) return;
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
    wchar_t dir[1200] = L""; int found = 0;
    for (int r = 0; r < nr && !found; r++) {
        wchar_t pat[1200]; swprintf(pat, 1200, L"%ls\\Sound\\Acoustic\\Probe\\*", roots[r]);
        WIN32_FIND_DATAW fd; HANDLE fh = FindFirstFileW(pat, &fd); if (fh == INVALID_HANDLE_VALUE) continue;
        do { if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.') { swprintf(dir, 1200, L"%ls\\Sound\\Acoustic\\Probe\\%ls", roots[r], fd.cFileName); found = 1; } } while (!found && FindNextFileW(fh, &fd));
        FindClose(fh);
    }
    if (!found) return;
    float ws = p->terrWorld[2], half = p->terrWorld[3] * ws / 2;
    float ax0 = (p->terrArea[0] - p->terrWorld[0]) * ws, az0 = (p->terrArea[1] - p->terrWorld[1]) * ws, ax1 = ax0 + p->terrArea[2] * ws, az1 = az0 + p->terrArea[2] * ws;
    int F0x = (int)floorf((ax0 - half + 8000) / 500), F1x = (int)ceilf((ax1 - half + 8000) / 500) - 1;
    int F0z = (int)floorf((az0 - half + 8000) / 500), F1z = (int)ceilf((az1 - half + 8000) / 500) - 1;
    if (F0x < 0) F0x = 0; if (F0z < 0) F0z = 0; if (F1x > 31) F1x = 31; if (F1z > 31) F1z = 31;
    // read the files of the area's 500 m squares under both namings (A = x or A = z); keep them to place after choosing
    typedef struct { int fx, fz, swap; unsigned char *d; size_t n; } SndFile;
    SndFile fl[64]; int nf = 0;
    for (int fz = F0z; fz <= F1z; fz++) for (int fx = F0x; fx <= F1x; fx++) for (int sw = 0; sw < 2 && nf < 64; sw++) {
        wchar_t fp[1300]; swprintf(fp, 1300, L"%ls\\%d_%d.dapg.zs", dir, sw ? fz : fx, sw ? fx : fz);
        size_t n = 0; unsigned char *f = VoxReadFile(fp, &n); if (!f) continue;
        size_t dn = 0; unsigned char *d = VoxUnzstd(f, n, &dn); free(f);
        if (!d || dn < 4 + 8192 || *(uint32_t *)d != 64) { free(d); continue; }
        fl[nf].fx = fx; fl[nf].fz = fz; fl[nf].swap = sw; fl[nf].d = d; fl[nf].n = dn; nf++;
    }
    // choose: file naming (swap) x cell order (z-major or x-major) by how well the lowest heights match the ground
    double err[4] = { 0, 0, 0, 0 }; int cnt[4] = { 0, 0, 0, 0 };
    for (int i = 0; i < nf; i++) {
        const unsigned char *d = fl[i].d; const uint16_t *ix = (const uint16_t *)(d + 4); const unsigned char *rec = d + 4 + 8192;
        size_t nrec = (fl[i].n - 4 - 8192) / 124;
        for (int c = 0; c < 4096; c += 7) {
            unsigned r0 = c ? ix[c - 1] : 0; if (r0 >= nrec || ix[c] <= r0) continue;
            float lo = *(const float *)(rec + (size_t)r0 * 124);
            for (int order = 0; order < 2; order++) {
                int cx = order ? c / 64 : c % 64, cz = order ? c % 64 : c / 64;
                float x = fl[i].fx * 500.0f - 8000 + (cx + 0.5f) * 7.8125f + half, z = fl[i].fz * 500.0f - 8000 + (cz + 0.5f) * 7.8125f + half;
                int in; float gh = V3GridH(p, x, z, &in); if (!in) continue;
                int k = fl[i].swap * 2 + order; err[k] += fabs(lo - gh); cnt[k]++;
            }
        }
    }
    int best = -1; double be = 1e30;
    for (int k = 0; k < 4; k++) if (cnt[k] > 20) { double e = err[k] / cnt[k]; if (e < be) { be = e; best = k; } }
    if (best < 0) best = 0;                                        // (all sea: any way looks the same)
    v->sndOrientLoad = best;
    int cap = 4096; v->sndLoad = (float *)malloc((size_t)cap * V3_SND_STRIDE * sizeof(float));
    for (int i = 0; i < nf && v->sndLoad; i++) {
        if (fl[i].swap != best / 2) continue;
        const unsigned char *d = fl[i].d; const uint16_t *ix = (const uint16_t *)(d + 4); const unsigned char *rec = d + 4 + 8192;
        size_t nrec = (fl[i].n - 4 - 8192) / 124;
        for (int c = 0; c < 4096; c++) {
            int cx = (best & 1) ? c / 64 : c % 64, cz = (best & 1) ? c % 64 : c / 64;
            float x = fl[i].fx * 500.0f - 8000 + (cx + 0.5f) * 7.8125f + half, z = fl[i].fz * 500.0f - 8000 + (cz + 0.5f) * 7.8125f + half;
            if (x < ax0 || x > ax1 || z < az0 || z > az1) continue;
            unsigned r0 = c ? ix[c - 1] : 0, r1 = ix[c]; if (r1 > nrec) r1 = (unsigned)nrec;
            for (unsigned r = r0; r < r1; r++) {
                if (v->nsndLoad >= cap) { cap *= 2; float *np = (float *)realloc(v->sndLoad, (size_t)cap * V3_SND_STRIDE * sizeof(float)); if (!np) break; v->sndLoad = np; }
                const unsigned char *R = rec + (size_t)r * 124; float *o = v->sndLoad + (size_t)v->nsndLoad * V3_SND_STRIDE;
                float lo = *(const float *)R, hi = *(const float *)(R + 4);
                o[0] = x; o[1] = lo; o[2] = z; o[3] = lo; o[4] = hi; o[5] = *(const uint16_t *)(R + 8); o[6] = *(const uint16_t *)(R + 10);
                for (int k = 0; k < 4; k++) o[7 + k] = *(const float *)(R + 12 + 4 * k);
                for (int k = 0; k < 12; k++) { o[11 + k] = *(const float *)(R + 28 + 8 * k); o[23 + k] = (float)R[32 + 8 * k]; }
                v->nsndLoad++;
            }
        }
    }
    for (int i = 0; i < nf; i++) free(fl[i].d);
}
static int V3PrbCmp(const void *a, const void *b);
static void V3SoundRange(V3 *v) {
    if (!v->nsnd || v->sndSel <= 0) return;
    float *t = (float *)malloc((size_t)v->nsnd * sizeof(float)); if (!t) return;
    int n = 0, c = 2 + v->sndSel;
    for (int i = 0; i < v->nsnd; i++) { float q = v->snd[(size_t)i * V3_SND_STRIDE + c]; if (q == q && fabsf(q) < 1e20f) t[n++] = q; }
    qsort(t, n, sizeof(float), V3PrbCmp);
    v->sndLo = n ? t[n / 100] : 0; v->sndHi = n ? t[n * 99 / 100] : 1; if (!(v->sndHi > v->sndLo)) v->sndHi = v->sndLo + 1e-6f;
    free(t);
}
static const char *V3SoundName(int sel) {                         // the drop-down's fields (sel 1..32)
    static char b[64];
    if (sel == 1) return "lowest height (the ground)"; if (sel == 2) return "highest height (ground + 90 m)";
    if (sel <= 4) { snprintf(b, sizeof b, "surface type %d (road, grass, rail, water...)", sel - 2); return b; }
    if (sel == 5) return "value 1 (distance from the sea: - at sea, + inland)";
    if (sel <= 8) { snprintf(b, sizeof b, "value %d (%s)", sel - 4, sel == 6 ? "5 at sea, 0 inland" : sel == 7 ? "about 0.2 at sea" : "1 at sea"); return b; }
    static const char *ring[3] = { "low", "up", "steeply up" }, *dir[4] = { "north-east", "north-west", "south-west", "south-east" };
    if (sel <= 20) { int k = sel - 9; snprintf(b, sizeof b, "distance %d (%s, %s)", k + 1, ring[k / 4], dir[k % 4]); return b; }
    { int k = sel - 21; snprintf(b, sizeof b, "enclosed %d (%s, %s; 0-100)", k + 1, ring[k / 4], dir[k % 4]); return b; }
}

// the colour range for the chosen entry: 1st-99th percentile (single values), or the 99th percentile of the brightest channel (colours)
static int V3PrbCmp(const void *a, const void *b) { float x = *(const float *)a, y = *(const float *)b; return x < y ? -1 : x > y; }
static void V3ProbeRange(V3 *v) {
    if (!v->nprb || v->prbSel <= 0) return;
    float *t = (float *)malloc((size_t)v->nprb * sizeof(float)); if (!t) return;
    int n = 0;
    if (v->prbSel <= 8) {                                                    // a set of 3 as a colour
        int b = 3 + (v->prbSel - 1) * 3;
        for (int i = 0; i < v->nprb; i++) { const float *q = v->prb + (size_t)i * V3_PRB_STRIDE + b; float m = fabsf(q[0]); if (fabsf(q[1]) > m) m = fabsf(q[1]); if (fabsf(q[2]) > m) m = fabsf(q[2]); if (m == m) t[n++] = m; }
        qsort(t, n, sizeof(float), V3PrbCmp);
        v->prbLo[0] = 0; v->prbHi[0] = n ? t[n * 95 / 100] : 1; if (!(v->prbHi[0] > 1e-9f)) v->prbHi[0] = 1;
    } else {
        int c = 3 + v->prbSel - 9;
        for (int i = 0; i < v->nprb; i++) { float q = v->prb[(size_t)i * V3_PRB_STRIDE + c]; if (q == q) t[n++] = q; }
        qsort(t, n, sizeof(float), V3PrbCmp);
        v->prbLo[0] = n ? t[n / 100] : 0; v->prbHi[0] = n ? t[n * 99 / 100] : 1; if (!(v->prbHi[0] > v->prbLo[0])) v->prbHi[0] = v->prbLo[0] + 1e-6f;
    }
    free(t);
}
static void V3ProbeColour(V3 *v, const float *q, unsigned char *o) {
    if (v->prbSel <= 8) {
        const float *c = q + 3 + (v->prbSel - 1) * 3;
        for (int k = 0; k < 3; k++) { float x = fabsf(c[k]) / v->prbHi[0]; if (!(x > 0)) x = 0; if (x > 1) x = 1; o[k] = (unsigned char)(sqrtf(x) * 255); }   // (square root: dim light still shows; direction sets: size only)
        o[3] = 255;
    } else {
        float x = (q[3 + v->prbSel - 9] - v->prbLo[0]) / (v->prbHi[0] - v->prbLo[0]); if (!(x > 0)) x = 0; if (x > 1) x = 1;
        VoxHeat((unsigned)(x * 255), o);
    }
}
/* Invisible areas from WorldResident, drawn as see-through boxes / balls (Translate, Rotate X-Y-Z, Scale = half
   the size; PrimitiveType Cube or Sphere): the free-roam out-of-bounds zones (SystemObj_WorldEndArea - drive in
   and you're picked up and put back), rescue, valley (fall) and keep-out areas, and each course's area. Each kind is
   its own list entry; only the out-of-bounds zones start ticked. */
// one object's shape (the game's PrimitiveType: box, ball or cylinder) as list entry 'label', see-through; in a
// full-detail area cut off at its edges. 0 if nothing of it was added
static int V3AddShape(V3 *v, const V3Act *A, const char *label, int shown) {
    VoxPart *p = &v->part;
    float ws = p->terrWorld[2], half = p->terrWorld[3] * ws / 2;
    float ax0 = -1e30f, az0 = -1e30f, ax1 = 1e30f, az1 = 1e30f;
    if (p->terrArea[2] > 0) { ax0 = (p->terrArea[0] - p->terrWorld[0]) * ws; az0 = (p->terrArea[1] - p->terrWorld[1]) * ws; ax1 = ax0 + p->terrArea[2] * ws; az1 = az0 + p->terrArea[2] * ws; }
    int sphere = A->sphere;
    float T[3], R[3], S[3];
    for (int k = 0; k < 3; k++) { T[k] = A->T[k]; R[k] = A->R[k]; S[k] = A->S[k]; }
    float reach = fmaxf(S[0], fmaxf(S[1], S[2])) * 1.8f;
    if (T[0] + half + reach < ax0 || T[0] + half - reach > ax1 || T[2] + half + reach < az0 || T[2] + half - reach > az1) return 0;
    // the shape around 0 (the game's PrimitiveType): a box of +-1, a ball (12 x 8 bands), or a cylinder round in x / z
    // and 2 high in y (24 sides; the game's CylinderHighRes - the warp pipes' zones, IslandTunnelSensor...)
    float pv[200][3]; int np = 0; uint32_t pt[400][3]; int nt = 0;
    if (sphere == 2) {
        const int K = 24;
        for (int k = 0; k < K; k++) for (int e = 0; e < 2; e++) { float a = 6.2831853f * k / K; pv[np][0] = cosf(a); pv[np][1] = e ? 1.f : -1.f; pv[np][2] = sinf(a); np++; }
        int cb = np; pv[np][0] = 0; pv[np][1] = -1; pv[np][2] = 0; np++; pv[np][0] = 0; pv[np][1] = 1; pv[np][2] = 0; np++;
        for (int k = 0; k < K; k++) {
            uint32_t b0 = k * 2, t0 = k * 2 + 1, b1 = ((k + 1) % K) * 2, t1 = b1 + 1;
            pt[nt][0] = b0; pt[nt][1] = t0; pt[nt][2] = b1; nt++; pt[nt][0] = b1; pt[nt][1] = t0; pt[nt][2] = t1; nt++;   // side
            pt[nt][0] = cb; pt[nt][1] = b0; pt[nt][2] = b1; nt++; pt[nt][0] = cb + 1; pt[nt][1] = t1; pt[nt][2] = t0; nt++; // ends
        }
    } else if (sphere != 1) {
        for (int c = 0; c < 8; c++) { pv[np][0] = c & 1 ? 1 : -1; pv[np][1] = c & 2 ? 1 : -1; pv[np][2] = c & 4 ? 1 : -1; np++; }
        static const int f[6][4] = { { 0, 1, 3, 2 }, { 4, 6, 7, 5 }, { 0, 4, 5, 1 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 5, 7, 3 } };
        for (int q = 0; q < 6; q++) { pt[nt][0] = f[q][0]; pt[nt][1] = f[q][1]; pt[nt][2] = f[q][2]; nt++; pt[nt][0] = f[q][0]; pt[nt][1] = f[q][2]; pt[nt][2] = f[q][3]; nt++; }
    } else {
        for (int la = 0; la <= 8; la++) for (int lo = 0; lo < 12; lo++) {
            float th = 3.14159265f * la / 8, ph = 6.2831853f * lo / 12;
            pv[np][0] = sinf(th) * cosf(ph); pv[np][1] = cosf(th); pv[np][2] = sinf(th) * sinf(ph); np++;
        }
        for (int la = 0; la < 8; la++) for (int lo = 0; lo < 12; lo++) {
            uint32_t a0 = la * 12 + lo, a1 = la * 12 + (lo + 1) % 12, b0 = a0 + 12, b1 = a1 + 12;
            pt[nt][0] = a0; pt[nt][1] = b0; pt[nt][2] = a1; nt++; pt[nt][0] = a1; pt[nt][1] = b0; pt[nt][2] = b1; nt++;
        }
    }
    float cx = cosf(R[0]), sx = sinf(R[0]), cy = cosf(R[1]), sy = sinf(R[1]), cz = cosf(R[2]), sz = sinf(R[2]);
    float wv[200][3];
    for (int k = 0; k < np; k++) {
        float x = pv[k][0] * S[0], yy = pv[k][1] * S[1], zz = pv[k][2] * S[2];
        float y1 = yy * cx - zz * sx, z1 = yy * sx + zz * cx, x2 = x * cy + z1 * sy, z2 = -x * sy + z1 * cy, x3 = x2 * cz - y1 * sz, y3 = x2 * sz + y1 * cz;
        wv[k][0] = x3 + T[0] + half; wv[k][1] = y3 + T[1]; wv[k][2] = z2 + T[2] + half;
    }
    size_t nv0 = p->ntv, nt0 = p->nti, maxv = (size_t)nt * 9, maxt = (size_t)nt * 7;
    if (!V3Reserve(v, p, nv0 + maxv, nt0 + maxt)) return 0;
    int mi = PhMat(p, label);
    if (mi >= 0 && mi < VOX_MAXMAT && p->matCount[mi] == 0) p->startHidden[mi] = (unsigned char)!shown;
    V3MarkDrawn(v, A->nm, p->matName[mi]);
    size_t av = 0, at = 0;
    for (int k = 0; k < nt; k++) {
        // cut to the area shown (a full-detail area): the triangle clipped to x0..x1, z0..z1, then a fan
        float poly[12][3], tmpp[12][3]; int n2 = 3;
        for (int c = 0; c < 3; c++) memcpy(poly[c], wv[pt[k][c]], 12);
        if (p->terrArea[2] > 0) {
            const float lim[4] = { ax0, ax1, az0, az1 }; const int axis[4] = { 0, 0, 2, 2 }, side[4] = { 1, -1, 1, -1 };
            for (int e = 0; e < 4 && n2 >= 3; e++) {
                int m = 0;
                for (int c = 0; c < n2 && m < 11; c++) {
                    const float *A = poly[c], *B = poly[(c + 1) % n2];
                    float da = (A[axis[e]] - lim[e]) * side[e], db = (B[axis[e]] - lim[e]) * side[e];
                    if (da >= 0) memcpy(tmpp[m++], A, 12);
                    if ((da >= 0) != (db >= 0) && m < 11) { float t2 = da / (da - db); for (int q = 0; q < 3; q++) tmpp[m][q] = A[q] + (B[q] - A[q]) * t2; m++; }
                }
                n2 = m; memcpy(poly, tmpp, sizeof(float) * 3 * (size_t)m);
            }
        }
        if (n2 < 3) continue;                         // (this triangle is outside the area shown - the rest of the shape still is)
        for (int c = 0; c < n2; c++) { memcpy(p->tv + (nv0 + av + c) * 3, poly[c], 12); p->tuv[(nv0 + av + c) * 2] = p->tuv[(nv0 + av + c) * 2 + 1] = 0; }
        for (int c = 1; c + 1 < n2; c++) {
            uint32_t *o = p->ti + (nt0 + at) * 3; o[0] = (uint32_t)(nv0 + av); o[1] = (uint32_t)(nv0 + av + c); o[2] = (uint32_t)(nv0 + av + c + 1);
            p->tmat[nt0 + at] = (uint16_t)mi; p->ttex[nt0 + at] = 0xFFFF; p->matCount[mi]++; at++;
        }
        av += (size_t)n2;
    }
    p->ntv = nv0 + av; p->nti = nt0 + at; p->solid = p->nti;
    return 1;
}
static void V3AddAreas(V3 *v) {
    VoxPart *p = &v->part;
    if (!(p->terrWorld[2] > 0) || p->gridW < 2 || !v->allAct) return;
    V3StageCount(v, L"Adding the areas", 800, 10, v->nAllAct * 2);
    for (int pass = 0; pass < 2; pass++)                 // the known kinds (out of bounds...) first, then any others
    for (int i = 0; i < v->nAllAct; i++) {
        if (!(i & 255)) v->ldDone = pass * v->nAllAct + i;
        const V3Act *A = &v->allAct[i];
        if (A->isl) continue;                             // (an island's own areas: not among the world's)
        int shown = 0; char abuf[40]; const char *label = V3AreaLabel(A->nm, &shown, abuf);
        if (!label || V3AreaKnown(A->nm) == pass) continue;
        if (pass && p->nmat >= VOX_MAXMAT - 6) label = "Area: other";
        V3AddShape(v, A, label, shown);
    }
}
static int V3LoadTerrainGrid(V3 *v) {
    int grid = v->lodSel == 1 ? 2048 : 1024;
    float x = 0, z = 0, sz = 0; int ovl = -1;
    if (!wcsncmp(v->geom, L"terrainarea:", 12)) swscanf(v->geom + 12, L"%f,%f,%f,%d", &x, &z, &sz, &ovl);
    if (v->walk && v->wGridN > 0) grid = v->wGridN;     // walking's tiles: the finest samples, the same spacing in every tile
    if (ovl > 0 && ovl < VOV_COUNT && !v->ovlFromParent) { v->ovlSel = ovl; v->ovlFromParent = 1; v->ovlFresh = 1; }   // opened from a view showing a layer
    g_voxOverlay = v->ovlSel;                        // (this loading thread only)
    V3Stage(v, L"Loading the ground tiles...", 20);
    int ok = VoxLoadTerrainRegion(&v->part, v->dir, grid, x, z, sz);
    if (ok) {
        v->capV = v->part.ntv; v->capT = v->part.nti;          // (the ground's arrays are exactly that big)
        memset(v->fromPiece, 0, sizeof v->fromPiece);
        for (int k = 0; k < VOX_MAXMAT; k++) { free(v->pieceTxt[k]); v->pieceTxt[k] = NULL; }
        // (v->cancel: the view is closing / loading again - stop between the steps; the steps stop inside too)
        v->nmtex = 0; if (!v->cancel) V3AddSurfaceObjects(v); if (!v->cancel) V3AddGridifyPieces(v);
        if (!v->cancel) V3AddAreas(v); if (!v->cancel) V3AddCollectibles(v);
        if (v->cancel) return ok;
        V3Stage(v, L"Loading the ground textures...", 810); V3LoadTerrainTextures(v);
        if (v->cancel) return ok;
        V3LoadModelTextures(v);
        if (v->cancel) return ok;
        if (!v->walk) {                                   // (walking: not needed, and slow)
            V3Stage(v, L"Loading the light probes...", 930); V3LoadProbes(v);
            V3Stage(v, L"Loading the sound probes...", 960); V3LoadSounds(v);
        }
        V3Stage(v, L"Finishing...", 990);
        for (int k = 0; k < v->part.nmat && k < VOX_MAXMAT; k++)                     // see-through, drawn last: areas, markers / shapes
            if (!strncmp(v->part.matName[k], "Area:", 5) || !strncmp(v->part.matName[k], "Marker:", 7) || strstr(v->part.matName[k], "(no model)")) {
                int solid = k < VOX_MAXMAT && v->matList[k] >= 0;   // (collectibles: solid)
                if (!solid) v->waterBlend[k] = 2;
            }
        VoxPart *p = &v->part;
        if (p->ttex) for (size_t t = 0; t < p->nti; t++)                       // water surface models: drawn as water, not with their own texture
            if (p->ttex[t] != 0xFFFF && p->tmat[t] < p->nmat && V3DrawAsWater(p->matName[p->tmat[t]])) p->ttex[t] = 0xFFFF;
        // a texture that couldn't be read: that scenery keeps its plain colour
        if (p->ttex) for (size_t t = 0; t < p->nti; t++) if (p->ttex[t] != 0xFFFF && (p->ttex[t] >= v->nmtex || v->mtexTex[p->ttex[t]] < 0)) p->ttex[t] = 0xFFFF;
    }
    return ok;
}

/* ------------------------------------------------------------------ DKB layer maps (geom "dkblayer:<scenario>", dir =
   romfs\StageData\<stage>.alsarc.zs in the dump). The stage file's root is one placement per scenario. Terrain: its
   VoxelField entries, each a folder Voxel\Const\<voxel scenario>\<field Id> (the voxel scenario: the name of the
   ConstructedVoxelFieldParam file in Pack\SceneParam\<stage>ScenarioNN.pack.zs - Hill's 2 uses 01, 5 uses 04).
   Bananas: BananamondInfoList\<level>.ss__BananamondInfoList (ObjId = a placed object, or the Id a reward link of another
   object points at - then that object's position); fossils: FossilList\Fossil<level>[Rare|RareSuper].ss__FossilList IdList. */
static int V3IsDkbLayer(const V3 *v) { return !wcsncmp(v->geom, L"dkblayer:", 9); }
/* The sublayer box (user 10:44): every sublayer in the game's order. The numbers: each layer's BananamondInfoList
   (InfoType Floor, FloorNum) and the game's English text (Mals USen: LayoutMsg/MapElevator "SL100 Lagoon Layer",
   HudEmerush "SL903 Sinkhole", Glossary/Level "Level_Name_Tower" ...); the order and the "DLC: " / "Boss: " labels are
   the user's. (.346) "> Interval<From><To>Stage": the sinkhole stage between two layers, placed (user) between
   the sublayers it goes from and to - which pair it joins is read from its name (OUR reading); floor 0 = its whole map. Each sublayer's file: its layer's stage, StageData\<stage>.alsarc.zs (one stage holds all its sublayers);
   the camera goes to the sublayer's own map box (the stage's MapCameraBorderArea with Floor = the number). */
static const struct V3Subl { const char *lbl; const char *stage; int floor; } g_subl[] = {
    { "DLC: DK Island", "IslandLevelStage", 0 },
    { "SL1: Ingot Isle", "GroundLevelStage", 1 },
    { "SL10: Ingot Isle Cave-In", "UnderLevelStage", 10 },
    { "> DemoSinkholeFirst", "DemoSinkholeFirst", 0 }, { "> DemoUnderground", "DemoUnderground", 0 },   // (.351: the first sinkhole, SL10 -> these two cutscenes -> SL100 - checked in game by the user)
    { "SL100: Lagoon Layer", "LakeLevelStage", 100 }, { "SL101: Lagoon Layer", "LakeLevelStage", 101 }, { "SL102: Lagoon Layer", "LakeLevelStage", 102 },
    { "> IntervalLakeHillStage", "IntervalLakeHillStage", 0 },
    { "SL200: Hilltop Layer", "HillLevelStage", 200 },
    { "> IntervalHillWildStage", "IntervalHillWildStage", 0 },
    { "SL300: Canyon Layer", "WildLevelStage", 300 }, { "SL301: Canyon Layer", "WildLevelStage", 301 }, { "SL302: Canyon Layer", "WildLevelStage", 302 },
    { "> IntervalWildBranchStage", "IntervalWildBranchStage", 0 },
    { "SL400: The Divide", "BranchLevelStage", 400 },
    { "> IntervalBranchForestStage", "IntervalBranchForestStage", 0 }, { "> IntervalBranchIceStage", "IntervalBranchIceStage", 0 },   // (.351: both start at SL400 - Forest to SL600, Ice to SL500; user)
    { "SL500: Freezer Layer", "IceLevelStage", 500 }, { "SL501: Freezer Layer", "IceLevelStage", 501 }, { "SL502: Freezer Layer", "IceLevelStage", 502 }, { "SL503: Freezer Layer", "IceLevelStage", 503 },
    { "> IntervalIceFortStage", "IntervalIceFortStage", 0 },
    { "SL600: Forest Layer", "ForestLevelStage", 600 }, { "SL601: Forest Layer", "ForestLevelStage", 601 }, { "SL602: Forest Layer", "ForestLevelStage", 602 },
    { "> IntervalForestFortStage", "IntervalForestFortStage", 0 },
    { "SL700: The Junction", "FortLevelStage", 700 },
    { "> IntervalFortResortStage", "IntervalFortResortStage", 0 },
    { "SL800: Resort Layer", "ResortLevelStage", 800 },
    { "> IntervalResortStormStage", "IntervalResortStormStage", 0 },
    { "SL900: Tempest Layer", "StormLevelStage", 900 }, { "SL901: Tempest Layer", "StormLevelStage", 901 }, { "SL902: Tempest Layer", "StormLevelStage", 902 }, { "SL903: Tempest Layer", "StormLevelStage", 903 },
    { "> IntervalStormArenaStage", "IntervalStormArenaStage", 0 },
    { "SL1000: Landfill Layer", "ArenaLevelStage", 1000 }, { "SL1001: Landfill Layer", "ArenaLevelStage", 1001 },
    { "> IntervalArenaRaceStage", "IntervalArenaRaceStage", 0 },
    { "SL1100: Racing Layer", "RaceLevelStage", 1100 },
    { "> IntervalRaceDesertStage", "IntervalRaceDesertStage", 0 },
    { "SL1200: Radiance Layer", "DesertLevelStage", 1200 }, { "SL1201: Radiance Layer", "DesertLevelStage", 1201 }, { "SL1202: Radiance Layer", "DesertLevelStage", 1202 },
    { "SL1203: Radiance Layer", "DesertLevelStage", 1203 }, { "SL1204: Radiance Layer", "DesertLevelStage", 1204 },
    { "> DemoPaulineTakeAway", "DemoPaulineTakeAway", 0 },   // (.351: on SL1204 - the eel takes Pauline to SL1300; user)
    { "> IntervalSkyDivingBossStage", "IntervalSkyDivingBossStage", 0 },   // (.351: carries on from DemoPaulineTakeAway, inside the eel's stomach; user)
    { "> IntervalDesertSoundStage", "IntervalDesertSoundStage", 0 }, { "> IntervalDesertMeltStage", "IntervalDesertMeltStage", 0 },   // (.351: both start at SL1204 - Sound from the beast's hole in the boss room, Melt from the floor 5 peg; user)
    { "SL1300: Groove Layer", "SoundLevelStage", 1300 },
    { "SL1400: Feast Layer", "MeltLevelStage", 1400 }, { "SL1401: Feast Layer", "MeltLevelStage", 1401 },
    { "> IntervalMeltKeepOutStage", "IntervalMeltKeepOutStage", 0 },
    { "SL1500: Forbidden Layer", "KeepOutLevelStage", 1500 },
    { "> IntervalKeepOutCoreStage", "IntervalKeepOutCoreStage", 0 },
    { "SL1600: Planet Core", "CoreLevelStage", 1600 }, { "SL1601: Planet Core", "CoreLevelStage", 1601 }, { "SL1602: Planet Core", "CoreLevelStage", 1602 },
    { "SL1603: Planet Core", "CoreLevelStage", 1603 }, { "SL1604: Planet Core", "CoreLevelStage", 1604 }, { "SL1605: Planet Core", "CoreLevelStage", 1605 },
    { "SL1606: Planet Core", "CoreLevelStage", 1606 }, { "SL1607: Planet Core", "CoreLevelStage", 1607 }, { "SL1609: Planet Core", "CoreLevelStage", 1609 },
    { "Boss: Banandium Root Tower", "TowerLevelStage", 0 },
    { "Boss: New Donk City", "CityLevelStage", 0 },
};
#define V3_NSUBL ((int)(sizeof g_subl / sizeof g_subl[0]))
// the stage now shown (the dir's file name, up to the first dot)
static void V3DkbStageName(const V3 *v, char *out, size_t on) {
    const wchar_t *fn = wcsrchr(v->dir, L'\\'); fn = fn ? fn + 1 : v->dir;
    snprintf(out, on, "%ls", fn); char *d = strchr(out, '.'); if (d) *d = 0;
}
// the box's row for what's shown: the stage's sublayer asked for, else its first; -1 if it isn't in the list
static int V3SublRow(const V3 *v) {
    char st[128]; V3DkbStageName(v, st, sizeof st); int first = -1;
    for (int i = 0; i < V3_NSUBL; i++) if (!_stricmp(g_subl[i].stage, st)) { if (first < 0) first = i; if (v->dkbWantFloor && g_subl[i].floor == v->dkbWantFloor) return i; }
    return first;
}
// the camera on a sublayer's map box (MapCameraBorderArea: centre Translate, Scale taken as half the size - OUR reading);
// 0 if the stage has no box for it
static int V3DkbFrameFloor(V3 *v) {
    if (!v->dkbWantFloor) return 0;
    for (int i = 0; i < v->dkbNFlr; i++) if (v->dkbFlr[i].f == v->dkbWantFloor) {
        float P[3], side = 0;
        for (int c = 0; c < 3; c++) { P[c] = v->dkbFlr[i].T[c] - v->drawCentre[c]; float e = 2 * fabsf(v->dkbFlr[i].S[c]); if (c != 1 && e > side) side = e; }
        if (side < 10) side = 10;
        float cy = cosf(v->yaw * 3.14159265f / 180), sy = sinf(v->yaw * 3.14159265f / 180), cp = cosf(v->pitch * 3.14159265f / 180), sp = sinf(v->pitch * 3.14159265f / 180);
        float x1 = P[0] * cy + P[2] * sy, z1 = -P[0] * sy + P[2] * cy, y2 = P[1] * cp - z1 * sp, z2 = P[1] * sp + z1 * cp;
        float fit = side * 0.7071f * 2.4f;
        v->panx = -x1; v->pany = -y2; v->dist = fit + z2; v->zoomHint = fit;
        return 1;
    }
    return 0;
}
static unsigned char *V3ReadUnz(const wchar_t *path, size_t *n) {
    size_t zn; unsigned char *z = VoxReadFile(path, &zn); if (!z) return NULL;
    unsigned char *b = VoxUnzstd(z, zn, n); free(z); return b;
}
// a dictionary's i-th entry (byml_mini has key lookups only)
static BymlNode V3BymlDictAt(const Byml *y, BymlNode d, int i, const char **key) {
    BymlNode r = { 0, 0 }; *key = NULL;
    if (d.type != 0xC1 || i < 0 || i >= BymlCount(y, d)) return r;
    size_t p = d.v + 4 + (size_t)i * 8; if (p + 8 > y->n) return r;
    *key = BymlTabStr_(y, y->keys, Byml24_(y, p)); r.type = y->b[p + 3]; r.v = Byml32_(y, p + 4); return r;
}
// a flag: these are BYML bools (type D0), which BymlFloat doesn't read (.271: IsCreateActor came back as "no" - no houses)
static int V3BymlBool(const Byml *y, BymlNode o, const char *key, int def) {
    BymlNode n = BymlGet(y, o, key);
    if (n.type == 0xD0) return n.v != 0;
    if (n.type == 0xD1 || n.type == 0xD2 || n.type == 0xD3) return BymlFloat(n, 0) != 0;
    return def;
}
static void V3BymlVec(const Byml *y, BymlNode o, const char *key, float out[3]) {
    BymlNode t = BymlGet(y, o, key);
    out[0] = BymlFloat(BymlGet(y, t, "X"), 0); out[1] = BymlFloat(BymlGet(y, t, "Y"), 0); out[2] = BymlFloat(BymlGet(y, t, "Z"), 0);
}
// where the object with this Id (or Guid) is in one scenario: placed (*linked 0), else the object whose Links point at it
// (*linked 1, name = that object). 0: not in this scenario.
static int V3DkbFind(const Byml *y, BymlNode sc, const char *id, float T[3], char *name, size_t nn, int *linked, float R[3]) {
    for (int pass = 0; pass < 2; pass++)
        for (int li = 0; li < BymlCount(y, sc); li++) {
            const char *lk; BymlNode lst = V3BymlDictAt(y, sc, li, &lk);
            if (lst.type != 0xC0) continue;
            for (int i = 0; i < BymlCount(y, lst); i++) {
                BymlNode o = BymlAt(y, lst, i); if (o.type != 0xC1) continue;
                int hit = 0;
                if (!pass) {
                    const char *a = BymlStr(y, BymlGet(y, o, "Id")), *b = BymlStr(y, BymlGet(y, o, "Guid"));
                    hit = (a && !strcmp(a, id)) || (b && !strcmp(b, id));
                } else {
                    BymlNode L = BymlGet(y, o, "Links");
                    for (int k = 0; k < BymlCount(y, L) && !hit; k++) {
                        const char *kk; BymlNode arr = V3BymlDictAt(y, L, k, &kk);
                        for (int j = 0; j < BymlCount(y, arr) && !hit; j++) {
                            BymlNode lo = BymlAt(y, arr, j); const char *t = BymlStr(y, BymlGet(y, lo, "Id")), *g = BymlStr(y, BymlGet(y, lo, "Guid"));
                            hit = (t && !strcmp(t, id)) || (g && !strcmp(g, id));
                        }
                    }
                }
                if (!hit) continue;
                V3BymlVec(y, o, "Translate", T); if (R) V3BymlVec(y, o, "Rotate", R);   // (Rotate: the placement's turn - a fossil lies on its surface)
                const char *on = BymlStr(y, BymlGet(y, o, "ObjectName")); snprintf(name, nn, "%s", on ? on : "?");
                *linked = pass; return 1;
            }
        }
    return 0;
}
// the first of romfs\<rel> in the dump's romfs folders (update first)
static int V3DkbFile(V3 *v, const wchar_t *rel, wchar_t *out) {
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
    for (int r = 0; r < nr; r++) { swprintf(out, 1024, L"%ls\\%ls", roots[r], rel); if (GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES) return 1; }
    return 0;
}
typedef struct { char found[128]; V3 *v; } V3CvfFind;
// "Work/Voxel/X/HillLevel00.al__Y.gyml" -> "HillLevel00"
static void V3DkbBase(const char *path, char *out, size_t on) {
    const char *b = strrchr(path, '/'); b = b ? b + 1 : path; snprintf(out, on, "%s", b);
    char *e = strstr(out, ".al__"); if (e) *e = 0; else { e = strchr(out, '.'); if (e) *e = 0; }
}
static int V3CvfCb(const char *name, const unsigned char *d, size_t n, void *u) {
    V3CvfFind *f = (V3CvfFind *)u;
    if (!strncmp(name, "Stage/Component/VoxelMaterialPreset/", 36) && f->v) {   // VoxelMaterialPresetList: key ("Default"...) -> preset
        Byml y; BymlNode r = BymlOpen(&y, d, n), l = BymlGet(&y, r, "VoxelMaterialPresetList");
        for (int i = 0; l.type == 0xC1 && i < BymlCount(&y, l) && f->v->dkbNPre < 8; i++) {
            const char *k = NULL; BymlNode e = V3BymlDictAt(&y, l, i, &k); const char *sv = BymlStr(&y, e);
            if (!k || !sv) continue;
            snprintf(f->v->dkbPreK[f->v->dkbNPre], 24, "%s", k); V3DkbBase(sv, f->v->dkbPreV[f->v->dkbNPre], 64); f->v->dkbNPre++;
        }
        return 0;
    }
    if (!strncmp(name, "Stage/Component/Graphic/", 24) && f->v) {   // SkyModel {Default: ".../Sky/HillLevelSky00/output/HillLevelSky00.fmdb"}
        Byml y; BymlNode r = BymlOpen(&y, d, n), sm = BymlGet(&y, r, "SkyModel");
        const char *sv = BymlStr(&y, BymlGet(&y, sm, "Default"));
        if (sv) V3DkbBase(sv, f->v->dkbSky, sizeof f->v->dkbSky);
        return 0;
    }
    if (strncmp(name, "ConstructedVoxelFieldParam/", 27)) return 0;
    snprintf(f->found, sizeof f->found, "%s", name + 27); char *e = strstr(f->found, ".al__"); if (e) *e = 0; else { e = strchr(f->found, '.'); if (e) *e = 0; }
    return 0;
}
/* the game's colour for each voxel material: Voxel\VoxelMaterial\<name>.vmat.zs holds <name>.al__VoxelMaterialShaderType
   with AverageTextureValues (the albedo texture's average, linear: Grass050 is a dark blue-teal, Rock131 a mid grey) -
   shown as sRGB. Entries without a vmat keep our colours. */
typedef struct { float c[4]; int ok; char alb[64]; } V3VmatAvg;
static int V3VmatCb(const char *name, const unsigned char *d, size_t n, void *u) {
    V3VmatAvg *a = (V3VmatAvg *)u;
    if (!strstr(name, "VoxelMaterialShaderType")) return 0;
    Byml y; BymlNode r = BymlOpen(&y, d, n), av = BymlGet(&y, r, "AverageTextureValues");
    const char *bt = BymlStr(&y, BymlGet(&y, r, "BaseColorTextureName")); if (bt) V3DkbBase(bt, a->alb, sizeof a->alb);
    if (!av.type) return 0;
    a->c[0] = BymlFloat(BymlGet(&y, av, "R"), -1); a->c[1] = BymlFloat(BymlGet(&y, av, "G"), -1); a->c[2] = BymlFloat(BymlGet(&y, av, "B"), -1);
    a->ok = a->c[0] >= 0 && a->c[1] >= 0 && a->c[2] >= 0;
    return 1;
}
static int V3VmatRgb(V3 *v, const char *mat, unsigned char rgb[3], char *alb) {
    wchar_t rel[200], f[1024]; swprintf(rel, 200, L"Voxel\\VoxelMaterial\\%.60hs.vmat.zs", mat);
    if (!V3DkbFile(v, rel, f)) return 0;
    size_t n = 0; unsigned char *b = V3ReadUnz(f, &n); if (!b) return 0;
    V3VmatAvg a; memset(&a, 0, sizeof a); ArcSarcEach(b, n, V3VmatCb, &a); free(b);
    if (alb) snprintf(alb, 64, "%s", a.alb);
    if (!a.ok) return 0;
    for (int c = 0; c < 3; c++) { float x = a.c[c] > 1 ? 1 : a.c[c];
        x = x <= 0.0031308f ? x * 12.92f : 1.055f * powf(x, 1 / 2.4f) - 0.055f;
        rgb[c] = (unsigned char)(x * 255 + 0.5f); }
    return 1;
}
static int V3DkbGameColours(V3 *v, VoxPart *p) {
    int got = 0; unsigned char rgb[3];
    if (!p->entRgb) { p->entRgb = (unsigned char *)calloc(VOX_MAXMAT, 4); if (!p->entRgb) return 0; }
    for (int e = 0; e < p->nmat && e < VOX_MAXMAT; e++) {
        const char *nm = p->matName[e]; if (strncmp(nm, "Material: ", 10)) continue;
        const char *last = strrchr(nm, ':'); if (!last) continue; last++; while (*last == ' ') last++;
        if (!*last || strchr(last, ' ') || strchr(last, '(')) continue;          // (only real material names like Grass050)
        char alb[64] = "";
        if (!V3VmatRgb(v, last, rgb, alb)) continue;
        memcpy(p->entRgb + e * 4, rgb, 3); p->entRgb[e * 4 + 3] = 1; got++;
        if (alb[0] && v->dkbNVt < 256) {                            // its albedo texture: romfs\Tex\<name>.bntx.zs, put on after loading
            uint16_t sl = V3TexSlotName(v, alb);
            if (sl != 0xFFFF) { v->mtexBig[sl] = 1; v->dkbVt[v->dkbNVt].e = e; v->dkbVt[v->dkbNVt].sl = sl; v->dkbNVt++; }
        }
    }
    for (int k = 0; k < v->dkbNWaterE; k++) {                   // puddles: see-through (drawn last, blended - waterBlend 3)
        unsigned char *c = p->entRgb + v->dkbWaterE[k] * 4; c[0] = 150; c[1] = 175; c[2] = 190; c[3] = 1;   // (list colour: ours)
        if (v->dkbWaterE[k] < VOX_MAXMAT) v->waterBlend[v->dkbWaterE[k]] = 3;
        if (p->ttex) for (size_t t = 0; t < p->nti; t++) if (p->tmat[t] == v->dkbWaterE[k]) p->ttex[t] = 0xFFFF; }   // (one run, drawn by the water pass)
    if (v->dkbFallE >= 0 && v->dkbFallE < VOX_MAXMAT) {          // waterfalls: a pale water blue, see-through (waterBlend 4; colour ours)
        unsigned char *c = p->entRgb + v->dkbFallE * 4; c[0] = 150; c[1] = 205; c[2] = 235; c[3] = 1; v->waterBlend[v->dkbFallE] = 4; }
    // voxel water (material type Water - "Material: Water: Water001"...; not HardWater): the pools the falls land in drew
    // white (their vmat's average colour; the game draws them with its water shader) - the same see-through blue (user .288)
    for (int e = 0; e < p->nmat && e < VOX_MAXMAT; e++) if (!strncmp(p->matName[e], "Material: Water: Water", 22)) {
        unsigned char *c = p->entRgb + e * 4; c[0] = 150; c[1] = 205; c[2] = 235; c[3] = 1; v->waterBlend[e] = 4; }
    for (int e = 0; e < p->nmat && e < VOX_MAXMAT; e++) {       // gold veins / glittering spots / crystal veins: our colours
        unsigned char *c = p->entRgb + e * 4; const char *nm = p->matName[e];
        if (strstr(nm, "(gold vein)")) { c[0] = 236; c[1] = 190; c[2] = 40; c[3] = 1; }
        else if (strstr(nm, "(ocean)")) { c[0] = 11; c[1] = 56; c[2] = 118; c[3] = 1; v->waterBlend[e] = 5; }
        else if (!strncmp(nm, "Area: ", 6)) v->waterBlend[e] = 2;            // (see-through, as MKW's areas)
        else if (strstr(nm, "(glittering spot)")) { c[0] = 255; c[1] = 222; c[2] = 90; c[3] = 1; }
        else if (strstr(nm, "(crystal vein)")) { c[0] = 210; c[1] = 130; c[2] = 220; c[3] = 1; } }
    for (int k = 0; k < v->dkbNBoxMat; k++) {                     // generated boxes: their material's colour and texture
        char alb[64] = ""; int e = v->dkbBoxMat[k].e;
        if (!V3VmatRgb(v, v->dkbBoxMat[k].m, rgb, alb)) continue;
        memcpy(p->entRgb + e * 4, rgb, 3); p->entRgb[e * 4 + 3] = 1;
        if (alb[0] && v->dkbNVt < 256) { uint16_t sl = V3TexSlotName(v, alb);
            if (sl != 0xFFFF) { v->mtexBig[sl] = 1; v->dkbVt[v->dkbNVt].e = e; v->dkbVt[v->dkbNVt].sl = sl; v->dkbNVt++; } }
    }
    return got;
}
/* the voxel materials' own textures (vmat BaseColorTextureName -> Tex\<name>.bntx.zs), laid on from above / the side
   by the vertex's main facing (the game blends three such projections; ours picks one per vertex, so a few triangles
   where the facing changes show a stretched strip). One repeat every V3_VOXTEX_M metres - OUR GUESS. The vertex colour
   becomes mid-grey (x 2 in the drawing = the texture as it is); the list keeps the average colour. */
#define V3_VOXTEX_M 4.0f
static int V3DkbNeedTex(VoxPart *p);
static void V3DkbVoxTex(V3 *v, VoxPart *p) {
    if (!v->dkbNVt || !p->entRgb || !V3DkbNeedTex(p)) return;
    unsigned char *tx = (unsigned char *)calloc(VOX_MAXMAT, 1); if (!tx) return;
    for (int k = 0; k < v->dkbNVt; k++) {
        int e = v->dkbVt[k].e, sl = v->dkbVt[k].sl, t = sl < v->nmtex ? v->mtexTex[sl] : -1;
        if (t < 0 || e < 0 || e >= VOX_MAXMAT) continue;
        v->partTex[e] = t; p->entRgb[e * 4 + 3] = 2; tx[e] = 1; v->dkbTexMats++;
    }
    for (size_t i = 0; i < p->ntv; i++) {
        unsigned e = p->tvm[i]; if (e >= VOX_MAXMAT || !tx[e]) continue;
        const float *w = p->tv + i * 3; const signed char *n = p->tn + i * 4;
        int ax = abs(n[0]), ay = abs(n[1]), az = abs(n[2]); float u, t2;
        if (ay >= ax && ay >= az) { u = w[0]; t2 = w[2]; } else if (ax >= az) { u = w[2]; t2 = w[1]; } else { u = w[0]; t2 = w[1]; }
        p->tuv[i * 2] = u / V3_VOXTEX_M; p->tuv[i * 2 + 1] = -t2 / V3_VOXTEX_M;
    }
    free(tx);
}
/* the info box's list of what is drawn without a texture: voxel materials with no texture of their own, and objects /
   surface objects none of whose triangles found one (a texture missing from romfs\Tex, or a model without any) */
static void V3DkbUntextured(V3 *v, VoxPart *p) {
    v->dkbUntex[0] = 0; v->dkbNUntex = 0;
    unsigned char *tri = (unsigned char *)calloc(VOX_MAXMAT, 1); if (!tri) return;   // 1 = has triangles, 2 = one is textured
    for (size_t t = 0; t < p->nti; t++) { unsigned e = p->tmat[t]; if (e >= VOX_MAXMAT) continue;
        if (p->ttex && p->ttex[t] != 0xFFFF) tri[e] = 2; else if (!tri[e]) tri[e] = 1; }
    size_t L = 0;
    for (int e = 0; e < p->nmat && e < VOX_MAXMAT; e++) {
        const char *nm = p->matName[e]; int bad = 0;
        if (!strncmp(nm, "Material: ", 10)) bad = tri[e] && v->partTex[e] < 0;
        else if (!strncmp(nm, "Object: ", 8) || !strncmp(nm, "Surface object: ", 16)) bad = tri[e] == 1 && v->partTex[e] < 0;
        if (!bad) continue;
        v->dkbNUntex++;
        if (L < sizeof v->dkbUntex - 80) L += (size_t)snprintf(v->dkbUntex + L, sizeof v->dkbUntex - L, "%s%s", L ? "; " : "", nm);
        else if (L < sizeof v->dkbUntex - 6) { L += (size_t)snprintf(v->dkbUntex + L, sizeof v->dkbUntex - L, "; ..."); L = sizeof v->dkbUntex; }
    }
    free(tri);
}
/* a material slot -> the game's material name: the stage's VoxelMaterialPreset for the key ("Default" -> HillLevel00,
   Stage/Component/VoxelMaterialPreset in the scenario pack) names a VoxelMaterialNatureList per type (Rock ->
   RockHillLevel00), whose MaterialList[slot] is the material (Rock131, Rock224...). A type the preset doesn't list
   comes from the Default preset. Both archives: romfs\Voxel. */
typedef struct { const char *want; const char *key; int slot; char out[64]; int found; } V3SlotQ;
static int V3PresetCb(const char *name, const unsigned char *d, size_t n, void *u) {
    V3SlotQ *q = (V3SlotQ *)u; size_t l = strlen(q->want);
    if (strncmp(name, q->want, l) || strncmp(name + l, ".al__", 5)) return 0;
    Byml y; BymlNode r = BymlOpen(&y, d, n);
    if (q->slot < 0) { const char *sv = BymlStr(&y, BymlGet(&y, r, q->key)); if (sv) { V3DkbBase(sv, q->out, sizeof q->out); q->found = 1; } }
    else {
        BymlNode ml = BymlGet(&y, r, "MaterialList"); int c = ml.type == 0xC0 ? BymlCount(&y, ml) : 0;
        if (c > 0) { const char *sv = BymlStr(&y, BymlAt(&y, ml, q->slot < c ? q->slot : c - 1)); if (sv) { V3DkbBase(sv, q->out, sizeof q->out); q->found = 1; } }
    }
    return 1;
}
static int V3DkbSlot(V3 *v, const char *key, const char *type, int slot, char *out, size_t on) {
    if (!type || !type[0] || !strcmp(type, "Invalid")) return 0;
    char ck[64]; snprintf(ck, sizeof ck, "%.20s|%.30s|%d", key ? key : "Default", type, slot);
    for (int i = 0; i < v->dkbNSlotC; i++) if (!strcmp(v->dkbSlotC[i].k, ck)) { snprintf(out, on, "%s", v->dkbSlotC[i].nm); return out[0] != 0; }
    if (!v->dkbArcTried) {
        v->dkbArcTried = 1; wchar_t f[1024];
        if (V3DkbFile(v, L"Voxel\\VoxelMaterialPreset.alsarc.zs", f)) v->dkbPreArc = V3ReadUnz(f, &v->dkbPreArcN);
        if (V3DkbFile(v, L"Voxel\\VoxelMaterialNatureList.alsarc.zs", f)) v->dkbNatArc = V3ReadUnz(f, &v->dkbNatArcN);
    }
    char res[48] = "";
    if (v->dkbPreArc && v->dkbNatArc) {
        const char *pre = "Default";
        for (int i = 0; i < v->dkbNPre; i++) if (!strcmp(v->dkbPreK[i], key ? key : "Default")) { pre = v->dkbPreV[i]; break; }
        V3SlotQ q; memset(&q, 0, sizeof q); q.want = pre; q.key = type; q.slot = -1; ArcSarcEach(v->dkbPreArc, v->dkbPreArcN, V3PresetCb, &q);
        if (!q.found && strcmp(pre, "Default")) { q.want = "Default"; ArcSarcEach(v->dkbPreArc, v->dkbPreArcN, V3PresetCb, &q); }
        if (!q.found) { snprintf(q.out, sizeof q.out, "%.40sDefault", type); q.found = 1; }   // (no preset names it - Mud on Hill: MudDefault)
        if (q.found) {
            char nl[64]; snprintf(nl, sizeof nl, "%s", q.out);
            V3SlotQ q2; memset(&q2, 0, sizeof q2); q2.want = nl; q2.slot = slot < 0 ? 0 : slot; ArcSarcEach(v->dkbNatArc, v->dkbNatArcN, V3PresetCb, &q2);
            if (q2.found) snprintf(res, sizeof res, "%s", q2.out);
        }
    }
    if (v->dkbNSlotC < 128) { struct V3DkbSlotC *c = &v->dkbSlotC[v->dkbNSlotC++]; snprintf(c->k, sizeof c->k, "%s", ck); snprintf(c->nm, sizeof c->nm, "%s", res); }
    snprintf(out, on, "%s", res); return res[0] != 0;
}
// a voxel object's layer "Rock_Type_00" -> the material for type Rock, slot 0 (Rock131 on Hill); else the name as it is
static void V3DkbLayerName(V3 *v, const char *layer, char *out, size_t on) {
    const char *t = strstr(layer, "_Type_");
    if (t && t > layer && t[6] >= '0' && t[6] <= '9') {
        char ty[40]; snprintf(ty, sizeof ty, "%.*s", (int)(t - layer) < 39 ? (int)(t - layer) : 39, layer);
        if (V3DkbSlot(v, "Default", ty, atoi(t + 6), out, on)) return;
    }
    snprintf(out, on, "%s", layer);
}
/* models drawn with the voxel materials (shader SilverStarVoxelFitting, textures CommonDummyTexture_*: gold rocks,
   blow-break parts, lights, grass clumps): the game textures them by the material's name - Mt_<Type><NN> = the stage's
   material of that type and slot (Mt_Grass00 -> Grass050 on Hill), Mt_Replace = the placement's MaterialType. Laid on
   like the terrain (from above / the side). "Gold" isn't a material type: read as Money (OUR GUESS). */
static uint16_t V3DkbVmatTex(V3 *v, const char *vm) {          // a voxel material's albedo texture slot (cached)
    for (int i = 0; i < v->dkbNFitC; i++) if (!strcmp(v->dkbFitC[i].nm, vm)) return v->dkbFitC[i].sl;
    unsigned char rgb[3]; char alb[64] = ""; uint16_t sl = 0xFFFF;
    V3VmatRgb(v, vm, rgb, alb);
    if (alb[0]) { sl = V3TexSlotName(v, alb); if (sl != 0xFFFF) v->mtexBig[sl] = 1; }
    if (v->dkbNFitC < 64) { snprintf(v->dkbFitC[v->dkbNFitC].nm, 48, "%s", vm); v->dkbFitC[v->dkbNFitC].sl = sl; v->dkbNFitC++; }
    return sl;
}
// the actor's MaterialFittingParam (HillLevelModel07, the hole down to the layer: TargetMaterialList [{FittingAllMaterial,
// VoxelMaterial ".../Rock131.al__VoxelMaterial.gyml"}]): the voxel material all its parts are drawn with, or "" if none
// (also per material: {MaterialName "Mt_Hill00", VoxelMaterial Grass052, VoxelMaterial2 Grass050} - HillLevelDistantView00's
//  hills; the first material is used)
typedef struct { char mat[64][48], vm[64][48]; int n; } V3FitList;   // (.298: was 8 - IslandLevelDistantView01 lists 14, the last 6 drew untextured)
static void V3ActorFitAll(V3 *v, const char *actor, char *vm, size_t vn, V3FitList *fl) {
    vm[0] = 0; if (fl) fl->n = 0;
    V3Pack pk; if (!V3OpenPack(v, actor, &pk)) return;
    size_t n; unsigned char *b = V3PackMember(&pk, "__Actor__MaterialFittingParam.bgyml", &n);
    if (b) {
        Byml y; BymlNode root = BymlOpen(&y, b, n), l = BymlGet(&y, root, "TargetMaterialList");
        for (int i = 0; i < BymlCount(&y, l); i++) {
            BymlNode e = BymlAt(&y, l, i); const char *pth = BymlStr(&y, BymlGet(&y, e, "VoxelMaterial"));
            const char *mn = BymlStr(&y, BymlGet(&y, e, "MaterialName"));
            // (DisableTextureFitting: the voxel material is for the game's own use - sounds, physics - not the look:
            //  HillLevelModel03's cavern pool Mt_Water00 -> Water005 drew white, user .288)
            if (V3BymlBool(&y, e, "DisableTextureFitting", 0)) continue;
            if (pth && V3BymlBool(&y, e, "FittingAllMaterial", 0)) { if (!vm[0]) V3DkbBase(pth, vm, vn); }
            else if (pth && mn && fl && fl->n < 64) { snprintf(fl->mat[fl->n], 48, "%s", mn); V3DkbBase(pth, fl->vm[fl->n], 48); fl->n++; }
        }
        free(b);
    }
    free(pk.sarc);
}
// the actor's sub-models (SubActorParam CreatorList, ClassName MapModel: HillLevelDistantView00 -> HillLevelModel08), up to 4
static int V3ActorSubModels(V3 *v, const char *actor, char out[4][64]) {
    int k = 0; V3Pack pk; if (!V3OpenPack(v, actor, &pk)) return 0;
    size_t n; unsigned char *b = V3PackMember(&pk, "__Actor__SubActorParam.bgyml", &n);
    if (b) {
        Byml y; BymlNode root = BymlOpen(&y, b, n), l = BymlGet(&y, root, "CreatorList");
        for (int i = 0; i < BymlCount(&y, l) && k < 4; i++) {
            BymlNode e = BymlAt(&y, l, i); const char *an = BymlStr(&y, BymlGet(&y, e, "ArchiveName")), *cn = BymlStr(&y, BymlGet(&y, e, "ClassName"));
            /* (.319: also a sub-actor that moves with it - IsSyncMovement: Void's rocket-banana pod, Npc2KongTalkerVoidPod
               (TalkerNpcVoidPod, ポッド), model VoidPod; user 23:58: missing. Drawn at the same place - our reading) */
            /* (.358: and the fruit's stem - FruitSwitch / FruitSwitchExtraLarge, IsUseHostPlacementInfo: put where the fruit is;
               the stem you pull to break it, user .357: none showing. FruitSwitch's model stands 5 m below to 4.1 m above its
               origin, so it pokes out of the fruit's top - the game's numbers, the same place is OUR reading of the flag) */
            if (an && cn && (!strcmp(cn, "MapModel") || BymlBool(BymlGet(&y, e, "IsSyncMovement"), 0)
                             || (!strncmp(an, "FruitSwitch", 11) && BymlBool(BymlGet(&y, e, "IsUseHostPlacementInfo"), 0)))) snprintf(out[k++], 64, "%s", an);
        }
        free(b);
    }
    free(pk.sarc);
    return k;
}
// per part: fit 1 = textured from its material name (slot set), 2 = from the placement's material (Mt_Replace)
static void V3DkbFitSlots(V3 *v, const VoxPart *m, uint16_t slot[256], unsigned char fit[256]) {
    for (int k = 0; k < 256; k++) {
        fit[k] = 0; if (k >= m->nmat) continue;
        if (m->texAlb[k][0] && strncmp(m->texAlb[k], "CommonDummyTexture", 18)) continue;
        const char *mt = strstr(m->matName[k], "__"); mt = mt ? mt + 2 : m->matName[k];
        if (strncmp(mt, "Mt_", 3)) continue;
        if (!strncmp(mt + 3, "Replace", 7) && strspn(mt + 10, "0123456789") == strlen(mt + 10)) { fit[k] = 2; continue; }   // (Mt_Replace, or numbered: DK Island's cover parts' Mt_Replace3 - user .309: grey)
        if (!strncmp(mt + 3, "Void", 4)) { fit[k] = 3; continue; }
        if (!strncmp(mt + 3, "Break", 5)) continue;          // (.326: cracks, not a voxel material - KeyStand)   // Mt_Void00: the material of the voxel part in its place
        char ty[40]; int L = 0; const char *c = mt + 3;
        while (*c && !(*c >= '0' && *c <= '9') && L < 39) ty[L++] = *c++; ty[L] = 0;
        if (L && !*c) {                                        // Mt_Body (StoneMonument: shader SilverStarVoxel): the placement's material
            // (.314: when the model marks its fitted parts (material_id 8 - the figures' Mt_Body / Mt_Voxel), only those: the
            //  figures' Mt_Clear, Mt_Glasses, Mt_EffectAlpha, Mt_Energy aren't voxel materials, user .313)
            int anyMk = 0; for (int q = 0; q < m->nmat && q < 256; q++) if (m->fitMark[q]) anyMk = 1;
            if (!anyMk || m->fitMark[k]) fit[k] = 2;
            continue; }
        if (!L || !(*c >= '0' && *c <= '9')) continue;
        if (!strcmp(ty, "Gold")) snprintf(ty, sizeof ty, "Money");
        char vm[48]; if (!V3DkbSlot(v, "Default", ty, atoi(c), vm, sizeof vm)) continue;
        uint16_t sl = V3DkbVmatTex(v, vm); if (sl == 0xFFFF) continue;
        slot[k] = sl; fit[k] = 1; v->dkbFitParts++;
    }
}
// the texture coordinates of a fitted part's vertex: world position, by its main facing
static void V3DkbFitUV(VoxPart *p, size_t vi) {
    const float *w = p->tv + vi * 3; const signed char *n = p->tn + vi * 4;
    int ax = abs(n[0]), ay = abs(n[1]), az = abs(n[2]); float u, t2;
    if (ay >= ax && ay >= az) { u = w[0]; t2 = w[2]; } else if (ax >= az) { u = w[2]; t2 = w[1]; } else { u = w[0]; t2 = w[1]; }
    p->tuv[vi * 2] = u / 4.0f; p->tuv[vi * 2 + 1] = -t2 / 4.0f;
}
// the scenario labels (RSDB\Stage table: Japanese) in English - ours, from the words they use
static void V3DkbScnLabels(V3 *v, const char *stage) {
    for (int i = 0; i < 12; i++) snprintf(v->scnLbl[i], 96, "Scenario %d", i + 1);
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
    for (int r = 0; r < nr; r++) {
        wchar_t pat[1100]; swprintf(pat, 1100, L"%ls\\RSDB\\Stage.Product.*.rstbl.byml.zs", roots[r]);
        WIN32_FIND_DATAW fd; HANDLE fh = FindFirstFileW(pat, &fd); if (fh == INVALID_HANDLE_VALUE) continue;
        wchar_t f[1100]; swprintf(f, 1100, L"%ls\\RSDB\\%ls", roots[r], fd.cFileName); FindClose(fh);
        size_t n; unsigned char *b = V3ReadUnz(f, &n); if (!b) continue;
        Byml y; BymlNode root = BymlOpen(&y, b, n);
        char want[160]; snprintf(want, sizeof want, "/%s.al__StageParam", stage);
        for (int i = 0; i < BymlCount(&y, root); i++) {
            BymlNode row = BymlAt(&y, root, i); const char *rid = BymlStr(&y, BymlGet(&y, row, "__RowId"));
            if (!rid || !strstr(rid, want)) continue;
            BymlNode sc = BymlGet(&y, row, "Scenario");
            for (int k = 0; k < BymlCount(&y, sc) && k < 12; k++) {
                const char *L = BymlStr(&y, BymlGet(&y, BymlAt(&y, sc, k), "Label")); if (!L) continue;
                /* DK Island's labels (user 23:50: no names): Default, 夕方 (evening), 昼（エメラッシュ） (day, Emerald Rush - the
                   short form), 夕方（エメラッシュ）, シナリオ5:回想 (flashback), シナリオ6:NUPエンディング (the NUP ending - NUP is
                   the game's own abbreviation, not explained), シナリオ7:ヴォイド戦 (the Void fight) */
                int er = strstr(L, "エメラルドラッシュ") || strstr(L, "エメラッシュ");
                const char *e = er && strstr(L, "夕方") ? "sunset, Emerald Rush" : er && strstr(L, "昼") ? "day, Emerald Rush" : er ? "Emerald Rush"
                              : strstr(L, "ヴォイド戦") || strstr(L, "ボイド戦") ? "the fight with the Void" : strstr(L, "ボイド") ? "chasing the Void"
                              : strstr(L, "回想") ? "flashback" : strstr(L, "NUPエンディング") ? "the NUP ending"
                              : strstr(L, "エンディング前") ? "after clearing, before the ending" : strstr(L, "クリア前") ? "before the layer is cleared"
                              : strstr(L, "エンディング後") ? "after the ending" : strstr(L, "夕方") ? "sunset" : !strcmp(L, "Default") ? "day (the default)" : NULL;
                if (e) snprintf(v->scnLbl[k], 96, "Scenario %d: %s", k + 1, e);
            }
            break;
        }
        free(b); return;
    }
}
/* the stage's placed objects with a model (buildings, decorations, breakable parts, grass clumps...): ObjectList,
   PlacementList and HighPriorityObjectList; the model is Model\<ModelName>.<ModelName>.bfres.zs (ModelName, else the
   ObjectName), placed by Translate / Rotate (degrees, Rz * Ry * Rx as the fields) / Scale. Bananas and fossils are left
   to their markers; VoxelObjList is already in the fields. List entries "Object: <model>", counting placements. */

/* DKB: the dump's romfs folders plus the DLC's (dlc\<id>\<n>\romfs - Emerald Rush's scenario files are there) */
static int V3DkbRoots(V3 *v, wchar_t roots[16][1024]) {
    wchar_t r12[12][1024]; int nr = V3RomfsRoots(v->dir, r12), n = 0;
    for (int i = 0; i < nr; i++) swprintf(roots[n++], 1024, L"%ls", r12[i]);
    const wchar_t *at = NULL; size_t L = wcslen(v->dir);
    for (size_t i = 0; i + 7 <= L; i++) if (!_wcsnicmp(v->dir + i, L"\\romfs\\", 7)) { at = v->dir + i; break; }
    if (!at) return n;
    wchar_t top[1024]; swprintf(top, 1024, L"%.*ls", (int)(at - v->dir), v->dir);
    wchar_t *s1 = wcsrchr(top, L'\\'); if (!s1) return n;
    if (!_wcsicmp(s1 + 1, L"base")) *s1 = 0; else { *s1 = 0; wchar_t *s2 = wcsrchr(top, L'\\'); if (!s2 || _wcsicmp(s2 + 1, L"updates")) return n; *s2 = 0; }
    wchar_t pat[1100]; swprintf(pat, 1100, L"%ls\\dlc\\*", top);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return n;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        wchar_t p2[1100]; swprintf(p2, 1100, L"%ls\\dlc\\%ls\\*", top, fd.cFileName);
        WIN32_FIND_DATAW f2; HANDLE h2 = FindFirstFileW(p2, &f2);
        if (h2 == INVALID_HANDLE_VALUE) continue;
        do if ((f2.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && f2.cFileName[0] != L'.' && n < 16) {
            wchar_t rr[1024]; swprintf(rr, 1024, L"%ls\\dlc\\%ls\\%ls\\romfs", top, fd.cFileName, f2.cFileName);
            if (GetFileAttributesW(rr) != INVALID_FILE_ATTRIBUTES) swprintf(roots[n++], 1024, L"%ls", rr);
        } while (FindNextFileW(h2, &f2));
        FindClose(h2);
    } while (FindNextFileW(h, &fd) && n < 16);
    FindClose(h);
    return n;
}
// a BFRES model ready to be placed many times: its normals (own, else summed from its faces), the triangles kept
// (not the far / spare versions) and a texture slot per part
typedef struct { VoxPart *m; float *N; uint16_t slot[256]; unsigned char fit[256]; size_t keepT; unsigned char ocean[256]; int hasOcean; char nm[64]; } V3DkbMdl;
static void V3DkbMdlFree(V3DkbMdl *d) { if (d->m) { VoxFreePart(d->m); free(d->m); } free(d->N); memset(d, 0, sizeof *d); }
static int V3DkbMdlLoad(V3 *v, const char *nm, const char *actor, wchar_t roots[][1024], int nr, V3DkbMdl *d) {
    memset(d, 0, sizeof *d);
    wchar_t mp[1300]; int found = 0;
    for (int r = 0; r < nr && !found; r++) { swprintf(mp, 1300, L"%ls\\Model\\%hs.%hs.bfres.zs", roots[r], nm, nm); found = GetFileAttributesW(mp) != INVALID_FILE_ATTRIBUTES; }
    if (!found && actor) {
        char am[64], an[2][64]; int na = 0; V3ActorModel(v, actor, am, an, &na);
        for (int r = 0; r < nr && !found; r++) { swprintf(mp, 1300, L"%ls\\Model\\%hs.%hs.bfres.zs", roots[r], am, am); found = GetFileAttributesW(mp) != INVALID_FILE_ATTRIBUTES; }
    }
    if (!found) return 0;
    VoxPart *m = (VoxPart *)calloc(1, sizeof(VoxPart)); if (!m) return 0;
    if (!VoxLoadBfres(m, mp) || !m->nti || !m->ntv) { VoxFreePart(m); free(m); return 0; }
    d->m = m; d->N = (float *)calloc(m->ntv * 3 + 3, sizeof(float)); if (!d->N) { V3DkbMdlFree(d); return 0; }
    for (int k = 0; k < 256; k++) d->slot[k] = V3TexSlot(v, m, (unsigned)k);
    V3DkbFitSlots(v, m, d->slot, d->fit);
    snprintf(d->nm, sizeof d->nm, "%s", nm);
    for (int k = 0; k < 256 && k < m->nmat; k++) {                // the sea (Mt_Ocean, no colour texture): its top face only, own entry
        const char *mt = strstr(m->matName[k], "__"); mt = mt ? mt + 2 : m->matName[k];
        if (strncmp(mt, "Mt_Ocean", 8) || m->texAlb[k][0] || !m->tmat) continue;
        d->ocean[k] = 1; d->hasOcean = 1; d->slot[k] = 0xFFFF; d->fit[k] = 0;
        if (m->nmat < 256) {
            float top = -1e30f; for (size_t q = 0; q < m->nti; q++) if (m->tmat[q] == k) for (int c = 0; c < 3; c++) { float yv = m->tv[m->ti[q * 3 + c] * 3 + 1]; if (yv > top) top = yv; }
            int hk = m->nmat; snprintf(m->matName[hk], sizeof m->matName[hk], "%s (sides)", m->matName[k]); m->startHidden[hk] = 1; m->nmat++;
            for (size_t q = 0; q < m->nti; q++) if (m->tmat[q] == k) { int up = 1; for (int c = 0; c < 3; c++) if (m->tv[m->ti[q * 3 + c] * 3 + 1] < top - 0.5f) up = 0; if (!up) m->tmat[q] = (uint16_t)hk; }
        }
    }
    for (size_t q = 0; q < m->nti; q++) if (!(m->tmat && m->tmat[q] < 256 && m->startHidden[m->tmat[q]])) d->keepT++;
    if (m->tn) for (size_t q = 0; q < m->ntv; q++) for (int k = 0; k < 3; k++) d->N[q * 3 + k] = m->tn[q * 4 + k] / 127.0f;
    else for (size_t q = 0; q < m->nti; q++) {
        const uint32_t *t3 = m->ti + q * 3; const float *A = m->tv + t3[0] * 3, *B = m->tv + t3[1] * 3, *C = m->tv + t3[2] * 3;
        float e1[3] = { B[0] - A[0], B[1] - A[1], B[2] - A[2] }, e2[3] = { C[0] - A[0], C[1] - A[1], C[2] - A[2] };
        float c3[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
        for (int c = 0; c < 3; c++) for (int k = 0; k < 3; k++) d->N[t3[c] * 3 + k] += c3[k];
    }
    return 1;
}
// the part's texture coordinates and texture slots, made before the first model goes in (the fields have none)
static int V3DkbNeedTex(VoxPart *p) {
    if (!p->tuv) p->tuv = (float *)calloc((p->ntv + 1) * 2, sizeof(float));
    if (!p->ttex) { p->ttex = (uint16_t *)malloc((p->nti + 1) * 2); if (p->ttex) for (size_t t = 0; t <= p->nti; t++) p->ttex[t] = 0xFFFF; }
    return p->tuv && p->ttex;
}
// one placement: scale S, rotate M, move to T
/* a bone's bind-pose world matrix from a model file that may be only a skeleton (VoxelNPC: the live voxel NPCs' bones -
   EyeCenter_<body shape>, where the game puts their eyes) */
static int V3BoneW(V3 *v, wchar_t roots[][1024], int nr, const char *model, const char *bone, BfM *out) {
    wchar_t mp[1300]; int found = 0;
    for (int r = 0; r < nr && !found; r++) { swprintf(mp, 1300, L"%ls\\Model\\%hs.%hs.bfres.zs", roots[r], model, model); found = GetFileAttributesW(mp) != INVALID_FILE_ATTRIBUTES; }
    if (!found) return 0;
    size_t n; unsigned char *b = V3ReadUnz(mp, &n); if (!b) return 0;
    int ok = 0;
    if (n > 0x100 && !memcmp(b, "FRES", 4)) {
        size_t mo = 0; for (size_t k = 0; k + 4 < n; k += 4) if (!memcmp(b + k, "FMDL", 4)) { mo = k; break; }
        uint64_t sk = mo ? BfU64(b + mo + 0x18) : 0;
        if (sk && sk + 0x40 <= n) {
            int nb = VoxRd16(b + sk + 0x38); uint64_t ba = BfU64(b + sk + 0x10);
            BfM *W = (BfM *)calloc((size_t)nb + 1, sizeof(BfM));
            for (int i = 0; W && i < nb; i++) {
                size_t bo = ba + (size_t)i * 0x58; if (bo + 0x58 > n) break;
                float s3[3], r4[4], t3[3]; for (int k = 0; k < 3; k++) { s3[k] = BfF(b + bo + 0x30 + k * 4); t3[k] = BfF(b + bo + 0x4C + k * 4); }
                for (int k = 0; k < 4; k++) r4[k] = BfF(b + bo + 0x3C + k * 4);
                int eul = (VoxRd32(b + bo + 0x2C) & 0x1000) != 0; BfM L = BfLocal(s3, r4, t3, eul);
                int par = (int16_t)VoxRd16(b + bo + 0x22); W[i] = par >= 0 && par < i ? BfMul(&W[par], &L) : L;
                char nm[64]; BfStr(b, n, bo, nm, sizeof nm);
                if (!strcmp(nm, bone)) { *out = W[i]; ok = 1; break; }
            }
            free(W);
        }
    }
    free(b); return ok;
}
static int V3DkbMdlPut(VoxPart *p, const V3DkbMdl *d, int e, const float M[9], const float S[3], const float T[3]) {
    const VoxPart *m = d->m;
    if (!V3DkbNeedTex(p)) return 0;
    if (!VoxLayerGrow(p, m->ntv, d->keepT)) return 0;
    size_t v0 = p->ntv;
    for (size_t k = 0; k < m->ntv; k++) {
        float x[3] = { m->tv[k * 3] * S[0], m->tv[k * 3 + 1] * S[1], m->tv[k * 3 + 2] * S[2] }, nn[3], l = 0;
        float *o = p->tv + (v0 + k) * 3;
        for (int r = 0; r < 3; r++) { o[r] = M[r * 3] * x[0] + M[r * 3 + 1] * x[1] + M[r * 3 + 2] * x[2] + T[r];
                                      nn[r] = M[r * 3] * d->N[k * 3] + M[r * 3 + 1] * d->N[k * 3 + 1] + M[r * 3 + 2] * d->N[k * 3 + 2]; l += nn[r] * nn[r]; }
        l = l > 0 ? 127 / sqrtf(l) : 0;
        for (int r = 0; r < 3; r++) p->tn[(v0 + k) * 4 + r] = (signed char)(nn[r] * l);
        p->tn[(v0 + k) * 4 + 3] = 0; p->tvm[v0 + k] = (uint16_t)e;
        if (m->tuv) memcpy(p->tuv + (v0 + k) * 2, m->tuv + k * 2, 8);
    }
    p->ntv += m->ntv;
    int oe = -1;                                                  // the sea's own entry (see V3DkbMdlLoad)
    if (d->hasOcean) { char wn[VOX_MATN]; snprintf(wn, sizeof wn, "Object: %.40s (ocean)", d->nm); int hw = p->nmat; oe = VoxEntryNamed(p, wn);
        if (oe >= hw && oe >= 0 && e >= 0) { p->startHidden[oe] = p->startHidden[e]; } if (oe >= 0) p->matCount[oe]++; }
    for (size_t t = 0; t < m->nti; t++) {
        unsigned part = m->tmat ? m->tmat[t] : 0;
        if (part < 256 && m->startHidden[part]) continue;
        if (oe >= 0 && part < 256 && d->ocean[part]) { for (int c = 0; c < 3; c++) p->ti[p->nti * 3 + c] = (uint32_t)(v0 + m->ti[t * 3 + c]); p->tmat[p->nti] = (uint16_t)oe; p->ttex[p->nti] = 0xFFFF; p->nti++; continue; }
        for (int c = 0; c < 3; c++) p->ti[p->nti * 3 + c] = (uint32_t)(v0 + m->ti[t * 3 + c]);
        if (part < 256 && d->fit[part] == 1) for (int c = 0; c < 3; c++) V3DkbFitUV(p, v0 + m->ti[t * 3 + c]);
        p->tmat[p->nti] = (uint16_t)e; p->ttex[p->nti] = part < 256 ? d->slot[part] : 0xFFFF; p->nti++;
    }
    p->matCount[e]++;
    return 1;
}
/* the stage's sky: the scenario pack's Stage/Component/Graphic names SkyModel Default (Hilltop: HillLevelSky00, a hollow
   sphere of radius 6000 facing inwards - Mt_Sky00, its 4096 x 1024 sky texture, unlit (basecolor 0, emission 1) - and
   a ring of far banana roots, Mt_Banaroot00, 3.2-4.2 km out). The files give it no position: it's put at the world's
   0,0,0 like the distant view (OUR choice - the game may keep it round the camera). Its own entry, unticked at first.
   Drawn unlit, its sphere's outward side left out, so from outside it's a bowl you can see the layer in. */
static void V3DkbSkyPut(V3 *v, VoxPart *p) {
    if (!v->dkbSky[0]) return;
    wchar_t rr[16][1024]; int nr = V3DkbRoots(v, rr);
    V3DkbMdl d; if (!V3DkbMdlLoad(v, v->dkbSky, NULL, rr, nr, &d)) return;
    char en[VOX_MATN]; snprintf(en, sizeof en, "Object: %.40s (sky)", v->dkbSky);
    int had = p->nmat, e = VoxEntryNamed(p, en);
    if (e < 0) { V3DkbMdlFree(&d); return; }
    if (e >= had) p->startHidden[e] = 1;
    /* (.357) the sky's sun glow parts - the Resort's ResortLevelSky00: pSphere570__Mt_ResortLevelSky00Sun01, a 3.5 km ball
       with no colour texture (only a see-through map and a glow texture, ResortLevelSky00Sun01_Opc / _Emm), and the
       pPlane3__Mt_ResortLevelSky00Sun00 card (CommonDummyTexture_Alb, the same pair): the game blends them in as a soft
       glow; drawn solid they were a giant grey disc (user 21:09). Sky parts with no colour texture of their own, or only
       the dummy one, are left out - OUR choice */
    for (int k = 0; k < 256 && k < d.m->nmat; k++)
        if (!d.m->texAlb[k][0] || !strncmp(d.m->texAlb[k], "CommonDummyTexture", 18)) d.m->startHidden[k] = 1;
    for (int k = 0; k < 256 && k < d.m->nmat; k++) if (d.slot[k] != 0xFFFF && v->mtexBig) {
        // the sky texture (2048 wide, not 256; unlit, inside only): Hilltop's Mt_Sky00, or any part drawn with an HDR sky
        // texture - DK Island's Mt_IslandLevelSkySunny00 / Sunset00 (user .305: it was missed, small and lit)
        if (strstr(d.m->matName[k], "Mt_Sky") || !strncmp(d.m->texAlb[k], "*Hdr:", 5)) v->mtexBig[d.slot[k]] = 2;
    }
    /* (.356) The Divide (BranchLevelStage) has the shared black sky, LevelCommonSkyBlack00: in the game it's hidden by the
       layer's blue-teal haze, the same colour as its cloud-sea floor (user .355 screenshots: black high up, grey at the
       horizon). Drawn in the floor's blue-teal there - OUR colours; other layers keep their black sky */
    /* (.357: a plain blue-teal of its own, unlit and seen from inside like the other skies - the .356 floor texture was lit
       and tiled, a grey textured band at the horizon, user .356) */
    if (!strcmp(v->dkbSky, "LevelCommonSkyBlack00") && !strcmp(v->dkbStg, "BranchLevelStage"))
        for (int k = 0; k < 256 && k < d.m->nmat; k++) { uint16_t cs = V3TexSlotName(v, "*Col:6FC7CF"); if (cs != 0xFFFF) { d.slot[k] = cs; if (v->mtexBig) v->mtexBig[cs] = 2; } }
    float M[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 }, S[3] = { 1, 1, 1 }, T[3] = { 0, 0, 0 };
    V3DkbMdlPut(p, &d, e, M, S, T);
    float R2 = 0; for (size_t q = 0; q < d.m->ntv; q++) { const float *x = d.m->tv + q * 3; float r = x[0] * x[0] + x[1] * x[1] + x[2] * x[2]; if (r > R2) R2 = r; }
    v->dkbSkyE = e; v->dkbSkyR = sqrtf(R2); v->dkbSkyC[0] = T[0]; v->dkbSkyC[1] = T[1]; v->dkbSkyC[2] = T[2];   // (the view's far limit reaches it)
    V3DkbMdlFree(&d);
}
/* the scattered surface objects (grass, flowers, small rocks...): ClusteredRendering\StageData\<stage>\<stage>ScenarioNN
   .ProceduralPlacement.byml (big-endian BYML). ModelClusterRegions[].ModelClusterRegion.CellList[].ModelData[]:
   ModelName + Posture[] (X / Y / Z, quaternion QX..QW, scale SX..SZ). It also holds the stage's placeholder actors
   (PlacementList "Placeholder..."), so those are skipped when this file is there. Kinds with fewest first; past
   V3_SURF_BUDGET vertices in the whole map the rest are left out (said in the info box). */
#define V3_SURF_BUDGET 14000000u
typedef struct { char nm[64]; int n; } V3SurfKind;
/* the terrain's voxel material by place (user .310: DK Island's IslandLevelSurfaceObj44 / 45 - stones, one Mt_Replace part
   - and 50 - fragments, Mt_Fragment00 - drew untextured: the scatter file gives no material, so they take the ground's,
   OUR reading). A 2 m grid over the fields' triangles; each cell keeps up to 8 (height, entry) samples (.312: 4 missed a stone on a
   vertical wall - one cell spans the wall's whole height) */
typedef struct { float x0, z0; int nx, nz; float *y; short *e; } V3GroundGrid;
static void V3GroundGridBuild(VoxPart *p, V3GroundGrid *g) {
    memset(g, 0, sizeof *g); float lo[2] = { 1e30f, 1e30f }, hi[2] = { -1e30f, -1e30f };
    for (size_t t = 0; t < p->nti; t++) { unsigned m = p->tmat[t]; if (m >= (unsigned)p->nmat || strncmp(p->matName[m], "Material: ", 10)) continue;
        const float *A = p->tv + p->ti[t * 3] * 3; if (A[0] < lo[0]) lo[0] = A[0]; if (A[0] > hi[0]) hi[0] = A[0]; if (A[2] < lo[1]) lo[1] = A[2]; if (A[2] > hi[1]) hi[1] = A[2]; }
    if (hi[0] < lo[0]) return;
    g->x0 = lo[0] - 2; g->z0 = lo[1] - 2; g->nx = (int)((hi[0] - lo[0]) / 2) + 3; g->nz = (int)((hi[1] - lo[1]) / 2) + 3;
    size_t nc = (size_t)g->nx * g->nz; if (nc > 2000000) { g->nx = 0; return; }   // (up to 96 MB)
    g->y = (float *)malloc(nc * 8 * sizeof(float)); g->e = (short *)malloc(nc * 8 * sizeof(short));
    if (!g->y || !g->e) { free(g->y); free(g->e); g->y = NULL; g->e = NULL; g->nx = 0; return; }
    for (size_t i = 0; i < nc * 8; i++) g->e[i] = -1;
    for (size_t t = 0; t < p->nti; t++) { unsigned m = p->tmat[t]; if (m >= (unsigned)p->nmat || strncmp(p->matName[m], "Material: ", 10)) continue;
        const float *A = p->tv + p->ti[t * 3] * 3, *B = p->tv + p->ti[t * 3 + 1] * 3, *C = p->tv + p->ti[t * 3 + 2] * 3;
        float cx = (A[0] + B[0] + C[0]) / 3, cy = (A[1] + B[1] + C[1]) / 3, cz = (A[2] + B[2] + C[2]) / 3;
        int ix = (int)((cx - g->x0) / 2), iz = (int)((cz - g->z0) / 2); if (ix < 0 || iz < 0 || ix >= g->nx || iz >= g->nz) continue;
        size_t c = ((size_t)iz * g->nx + ix) * 8; int k;
        for (k = 0; k < 8; k++) if (g->e[c + k] >= 0 && fabsf(g->y[c + k] - cy) < 1.0f) break;
        if (k < 8) continue;
        for (k = 0; k < 8; k++) if (g->e[c + k] < 0) { g->e[c + k] = (short)m; g->y[c + k] = cy; break; } }
}
static int V3GroundGridAt(const V3GroundGrid *g, float x, float yy, float z) {   // the entry nearest in height at x, z (-1 none)
    if (!g->nx) return -1; int best = -1; float bd = 1e30f;      // (nearest sample in 3-D within 2 cells - a wall's stones too)
    int ix = (int)((x - g->x0) / 2), iz = (int)((z - g->z0) / 2);
    for (int dz = -2; dz <= 2; dz++) for (int dx = -2; dx <= 2; dx++) { int cx = ix + dx, cz = iz + dz; if (cx < 0 || cz < 0 || cx >= g->nx || cz >= g->nz) continue;
        float hx = (g->x0 + (cx + 0.5f) * 2) - x, hz = (g->z0 + (cz + 0.5f) * 2) - z;
        size_t c = ((size_t)cz * g->nx + cx) * 8; for (int k = 0; k < 8; k++) if (g->e[c + k] >= 0) { float dy = g->y[c + k] - yy, d = dy * dy + hx * hx + hz * hz; if (d < bd) { bd = d; best = g->e[c + k]; } } }
    return best;
}
static int V3SurfCmp(const void *a, const void *b) { return ((const V3SurfKind *)a)->n - ((const V3SurfKind *)b)->n; }
static int V3DkbSurface(V3 *v, VoxPart *p, const char *stage, int scn) {
    v->dkbSurf = v->dkbSurfSkip = v->dkbSurfKinds = 0; v->dkbSurfFile = 0;
    wchar_t roots[16][1024]; int nr = V3DkbRoots(v, roots);
    wchar_t f[1300]; int found = 0;
    for (int r = 0; r < nr && !found; r++) { swprintf(f, 1300, L"%ls\\ClusteredRendering\\StageData\\%hs\\%hsScenario%02d.ProceduralPlacement.byml", roots[r], stage, stage, scn); found = GetFileAttributesW(f) != INVALID_FILE_ATTRIBUTES; }
    if (!found) return 0;
    size_t n; unsigned char *b = V3ReadUnz(f, &n); if (!b) return 0;
    Byml y; BymlNode root = BymlOpen(&y, b, n), regs = BymlGet(&y, root, "ModelClusterRegions");
    if (!root.type) { free(b); return 0; }
    v->dkbSurfFile = 1;
    V3SurfKind kinds[256]; int nk = 0;
    for (int ri = 0; ri < BymlCount(&y, regs); ri++) {
        BymlNode cl = BymlGet(&y, BymlGet(&y, BymlAt(&y, regs, ri), "ModelClusterRegion"), "CellList");
        for (int c = 0; c < BymlCount(&y, cl); c++) {
            BymlNode md = BymlGet(&y, BymlAt(&y, cl, c), "ModelData");
            for (int k = 0; k < BymlCount(&y, md); k++) {
                BymlNode e = BymlAt(&y, md, k); const char *nm = BymlStr(&y, BymlGet(&y, e, "ModelName")); if (!nm) continue;
                int cnt = BymlCount(&y, BymlGet(&y, e, "Posture")), q = 0;
                while (q < nk && strcmp(kinds[q].nm, nm)) q++;
                if (q == nk) { if (nk >= 256) continue; snprintf(kinds[nk].nm, 64, "%s", nm); kinds[nk].n = 0; nk++; }
                kinds[q].n += cnt;
            }
        }
    }
    qsort(kinds, (size_t)nk, sizeof *kinds, V3SurfCmp);
    V3GroundGrid gg; memset(&gg, 0, sizeof gg); int ggTried = 0;
    for (int ki = 0; ki < nk && !v->cancel; ki++) {
        wchar_t st[200]; swprintf(st, 200, L"Placing the surface objects (%d of %d kinds)...", ki + 1, nk); V3Stage(v, st, 450 + 150L * (ki + 1) / (nk ? nk : 1));
        V3DkbMdl d; if (!V3DkbMdlLoad(v, kinds[ki].nm, NULL, roots, nr, &d)) { v->dkbSurfSkip += kinds[ki].n; continue; }
        char en[VOX_MATN]; snprintf(en, sizeof en, "Surface object: %.46s", kinds[ki].nm);
        int e = VoxEntryNamed(p, en); v->dkbSurfKinds++;
        int fromGround = d.m->nmat > 0;                              // every part a stand-in for the ground's material (Mt_Replace*, Mt_Fragment*, no texture)
        for (int k = 0; k < d.m->nmat && k < 256; k++) { const char *mt = strstr(d.m->matName[k], "__"); mt = mt ? mt + 2 : d.m->matName[k];
            if ((d.m->texAlb[k][0] && strncmp(d.m->texAlb[k], "CommonDummyTexture", 18)) || (strncmp(mt, "Mt_Replace", 10) && strncmp(mt, "Mt_Fragment", 11))) fromGround = 0; }
        if (fromGround && !gg.nx && !ggTried) { ggTried = 1; V3GroundGridBuild(p, &gg); }
        for (int ri = 0; ri < BymlCount(&y, regs) && e >= 0; ri++) {
            BymlNode cl = BymlGet(&y, BymlGet(&y, BymlAt(&y, regs, ri), "ModelClusterRegion"), "CellList");
            for (int c = 0; c < BymlCount(&y, cl); c++) {
                BymlNode md = BymlGet(&y, BymlAt(&y, cl, c), "ModelData");
                for (int k = 0; k < BymlCount(&y, md); k++) {
                    BymlNode me = BymlAt(&y, md, k); const char *nm = BymlStr(&y, BymlGet(&y, me, "ModelName"));
                    if (!nm || strcmp(nm, kinds[ki].nm)) continue;
                    BymlNode ps = BymlGet(&y, me, "Posture");
                    for (int q = 0; q < BymlCount(&y, ps); q++) {
                        if (p->ntv + d.m->ntv > (V3ResPos(v) == 0 ? V3_SURF_BUDGET / 4 : V3_SURF_BUDGET)) { v->dkbSurfSkip++; continue; }   // (Low: a quarter)
                        BymlNode po = BymlAt(&y, ps, q);
                        float T[3] = { BymlFloat(BymlGet(&y, po, "X"), 0), BymlFloat(BymlGet(&y, po, "Y"), 0), BymlFloat(BymlGet(&y, po, "Z"), 0) };
                        float S[3] = { BymlFloat(BymlGet(&y, po, "SX"), 1), BymlFloat(BymlGet(&y, po, "SY"), 1), BymlFloat(BymlGet(&y, po, "SZ"), 1) };
                        float qx = BymlFloat(BymlGet(&y, po, "QX"), 0), qy = BymlFloat(BymlGet(&y, po, "QY"), 0), qz = BymlFloat(BymlGet(&y, po, "QZ"), 0), qw = BymlFloat(BymlGet(&y, po, "QW"), 1);
                        float M[9] = { 1 - 2 * (qy * qy + qz * qz), 2 * (qx * qy - qz * qw), 2 * (qx * qz + qy * qw),
                                       2 * (qx * qy + qz * qw), 1 - 2 * (qx * qx + qz * qz), 2 * (qy * qz - qx * qw),
                                       2 * (qx * qz - qy * qw), 2 * (qy * qz + qx * qw), 1 - 2 * (qx * qx + qy * qy) };
                        size_t t0 = p->nti;
                        if (V3DkbMdlPut(p, &d, e, M, S, T)) v->dkbSurf++;
                        if (fromGround && p->ttex) { int ge = V3GroundGridAt(&gg, T[0], T[1], T[2]);
                            if (ge >= 0) { const char *c2 = strrchr(p->matName[ge], ':'); char vm[48]; snprintf(vm, sizeof vm, "%s", c2 ? c2 + 2 : "");
                                { char *sp = strchr(vm, ' '); if (sp) *sp = 0; }
                                uint16_t sl = vm[0] ? V3DkbVmatTex(v, vm) : 0xFFFF;
                                if (sl != 0xFFFF) for (size_t t = t0; t < p->nti; t++) p->ttex[t] = sl; } }
                    }
                }
            }
        }
        V3DkbMdlFree(&d);
    }
    free(gg.y); free(gg.e);
    free(b);
    return 1;
}
typedef struct { const char *nm, *on; BymlNode o; int voidA; } V3DkbObj;   // (voidA: linked from a peg's VoidMaterialAreaParts)
// records which placement / field made the vertices v0..v1 (.304: Objects near here names the surface you clicked)
static int V3SubOf(const char *n, char out[VOX_MATN]);   // (.356: below - the list's groups)
static void V3SrcMark(V3 *v, size_t v0, size_t v1, const char *nm, const float T[3]) {
    if (v1 <= v0) return;
    if (v->dkbNSrc >= v->dkbSrcCap) { int c = v->dkbSrcCap ? v->dkbSrcCap * 2 : 1024; void *t = realloc(v->dkbSrc, (size_t)c * sizeof *v->dkbSrc); if (!t) return; v->dkbSrc = t; v->dkbSrcCap = c; }
    struct V3Src *r = &v->dkbSrc[v->dkbNSrc++]; r->v0 = v0; r->v1 = v1; snprintf(r->nm, sizeof r->nm, "%s", nm ? nm : "?");
    if (T) memcpy(r->T, T, 12); else r->T[0] = r->T[1] = r->T[2] = 0;
}
/* objects that are only inside another's Links (user 11:12, DK Island: 1282 of them - decorations, breakable parts,
   NPCs, the RandomPutSelector's choices; Hilltop 576): the stage file keeps a linked object whole inside the object
   linking to it, not in the lists. Collected (any depth) unless its Guid is already a listed object's. */
typedef struct { const char **k; size_t cap, n; } V3GuidSet;
static unsigned long V3GuidHash(const char *g) { unsigned long h = 5381; while (*g) h = h * 33 + (unsigned char)*g++; return h; }
static int V3GuidAdd(V3GuidSet *s, const char *g) {           // 1 = new, 0 = already in (or no room)
    if (!g) return 1;
    if (s->n * 2 >= s->cap) { size_t nc = s->cap ? s->cap * 2 : 4096; const char **nk = (const char **)calloc(nc, sizeof *nk); if (!nk) return 0;
        for (size_t i = 0; i < s->cap; i++) if (s->k[i]) { size_t h = V3GuidHash(s->k[i]) & (nc - 1); while (nk[h]) h = (h + 1) & (nc - 1); nk[h] = s->k[i]; }
        free(s->k); s->k = nk; s->cap = nc; }
    size_t h = V3GuidHash(g) & (s->cap - 1);
    while (s->k[h]) { if (!strcmp(s->k[h], g)) return 0; h = (h + 1) & (s->cap - 1); }
    s->k[h] = g; s->n++; return 1;
}
static int V3NonAscii(const char *t) { for (; *t; t++) if ((unsigned char)*t >= 0x80) return 1; return 0; }
static void V3DkbLinkedObjs(const Byml *y, BymlNode o, V3GuidSet *gs, V3DkbObj **a, int *n, int *cap, int depth) {
    if (depth > 6) return;
    BymlNode L = BymlGet(y, o, "Links");
    for (int k = 0; k < BymlCount(y, L); k++) {
        const char *kk; BymlNode arr = V3BymlDictAt(y, L, k, &kk); if (arr.type != 0xC0) continue;
        for (int j = 0; j < BymlCount(y, arr); j++) {
            BymlNode lo = BymlAt(y, arr, j); if (lo.type != 0xC1) continue;
            const char *on = BymlStr(y, BymlGet(y, lo, "ObjectName"));
            if (!on || BymlGet(y, lo, "Translate").type != 0xC1) continue;
            if (!V3GuidAdd(gs, BymlStr(y, BymlGet(y, lo, "Guid")))) continue;
            /* a moving object's path stops (KeyMoveNext: the same object again at its next stop - user .304: Hilltop's
               banana platform was drawn 7 more times along its route): not drawn, only what is linked inside them */
            if (kk && !strcmp(kk, "KeyMoveNext")) { V3DkbLinkedObjs(y, lo, gs, a, n, cap, depth + 1); continue; }
            {   /* an area linked from an object (a plain Area* shape, ParameterClassName ...Area: DK Island's OceanMaskArea,
                   DKFamilyEventArea_AreaCubeBase_Area) - not drawn, like the AreaList ones (user .305: listed as "No model") */
                const char *mn0 = BymlStr(y, BymlGet(y, lo, "ModelName")), *pc0 = BymlStr(y, BymlGet(y, lo, "ParameterClassName"));
                if (mn0 && !strncmp(mn0, "Area", 4) && pc0 && strstr(pc0, "Area")) { V3DkbLinkedObjs(y, lo, gs, a, n, cap, depth + 1); continue; } }
            if (*n >= *cap) { int nc = *cap * 2 + 256; V3DkbObj *t = (V3DkbObj *)realloc(*a, (size_t)nc * sizeof *t); if (!t) return; *a = t; *cap = nc; }
            const char *mn = BymlStr(y, BymlGet(y, lo, "ModelName")); if (mn && V3NonAscii(mn)) mn = NULL;
            (*a)[*n].on = on; (*a)[*n].nm = mn; (*a)[*n].o = lo;
            (*a)[*n].voidA = kk && !strcmp(kk, "VoidMaterialAreaParts"); (*n)++;
            V3DkbLinkedObjs(y, lo, gs, a, n, cap, depth + 1);
        }
    }
}
typedef struct { int ok, hasBox; double g[3], cs, mn[3], mx[3]; } V3GeomFind;
static int V3GeomCb(const char *name, const unsigned char *d, size_t n, void *u);
// voxel objects of one kind, meshed once (up to 4 parts)
typedef struct { VoxPart *q; VoxMesh m; float org[3]; float pre[12]; int hasPre; float top; } V3VoxOne;   // (top: .358, the geometry box's top, own coordinates)   // (pre: a 3x4 placed before the scale - a joint of the model, GrowNpc's branches)   // org: where grid cell 0 is, from the object's own origin
typedef struct { V3VoxOne k[4]; int n; } V3VoxK;
static void V3DkbVoxFree(V3VoxK *vk) { for (int g = 0; g < vk->n; g++) { VoxFreeMesh(&vk->k[g].m); VoxFreePart(vk->k[g].q); free(vk->k[g].q); } vk->n = 0; }
static int V3DkbVoxLoad(V3 *v, wchar_t roots[][1024], int nr, const char *nm, V3VoxK *vk, int feet) {
    if (vk->n >= 4) return 0;
    wchar_t ap[1300], gp[1300]; int fa = 0, fg = 0;
    for (int r = 0; r < nr && !fa; r++) { swprintf(ap, 1300, L"%ls\\ObjectData\\Voxel\\%hs.alsarc.zs", roots[r], nm); fa = GetFileAttributesW(ap) != INVALID_FILE_ATTRIBUTES; }
    for (int r = 0; r < nr && !fg; r++) { swprintf(gp, 1300, L"%ls\\Voxel\\Geometry\\%hs.alsarc.zs", roots[r], nm); fg = GetFileAttributesW(gp) != INVALID_FILE_ATTRIBUTES; }
    if (!fa || !fg) return 0;
    size_t gn; unsigned char *g = V3ReadUnz(gp, &gn); V3GeomFind gf; memset(&gf, 0, sizeof gf);
    if (g) { ArcSarcEach(g, gn, V3GeomCb, &gf); free(g); }
    if (!gf.ok || gf.g[0] < 1 || gf.g[1] < 1 || gf.g[2] < 1) return 0;
    V3VoxOne *o = &vk->k[vk->n]; memset(o, 0, sizeof *o);
    o->q = (VoxPart *)calloc(1, sizeof(VoxPart)); if (!o->q) return 0;
    if (!VoxLoadObjectG(o->q, ap, gf.g[0], gf.g[1], gf.g[2], gf.cs) || !VoxBuildMesh(o->q, &o->m, 1, NULL, &v->cancel, NULL) || !o->m.nv) {
        VoxFreeMesh(&o->m); VoxFreePart(o->q); free(o->q); o->q = NULL; return 0; }
    // the grid sits centred on the geometry's AABB (AABBMin / AABBMax, the object's own coordinates; the grid is a
    // few cells bigger): checked against the baked field with HillLevelParts07 (at 0,0,0) - matches to within a
    // field voxel; the .271 / .272 bottom-centre guess put Hill's houses 1.6 m high and 20 m forward
    for (int k = 0; k < 3; k++) {
        double G = (k == 0 ? gf.g[0] : k == 1 ? gf.g[1] : gf.g[2]) * gf.cs;
        o->org[k] = (float)(gf.hasBox ? (gf.mn[k] + gf.mx[k]) / 2 - G / 2 : -G / 2) + (float)gf.cs / 2;   // (+ half a cell: samples at the cells' middles, as the terrain)
    }
    // voxel NPC bodies stand on their place: the box's bottom at Translate (checked: Hill's clothes shop NPC at y 69.9,
    // the ground under it 69.6; centred, its 5.3 m body sank 2.7 m into the ground)
    if (feet) o->org[1] += (float)(gf.hasBox ? -gf.mn[1] : (gf.g[1] * gf.cs) / 2);
    o->top = (float)(gf.hasBox ? gf.mx[1] : (gf.g[1] * gf.cs) / 2) + (feet ? (float)(gf.hasBox ? -gf.mn[1] : (gf.g[1] * gf.cs) / 2) : 0);
    vk->n++; return 1;
}
// the voxel parts an actor's pack names: Component/VoxelParts/*.bgyml VoxelPartsMap.<part>.Geometry ".../<name>.al__gen__VoxelGeometry.gyml"
typedef struct { char (*gn)[64]; int n, max; const char *actor; char shape[64]; int primitive, npcPart, sizeByProg; } V3PackGeo;
static int V3PackGeoCb(const char *name, const unsigned char *d, size_t n, void *u) {
    V3PackGeo *pg = (V3PackGeo *)u;
    if (!strncmp(name, "Component/NpcVoxelParam/", 24)) {         // voxel NPCs: VoxelShape "House" -> the voxel object VoxelBodyHouse
        Byml y; BymlNode r = BymlOpen(&y, d, n); const char *sh = BymlStr(&y, BymlGet(&y, r, "VoxelShape"));
        if (sh && *sh) snprintf(pg->shape, sizeof pg->shape, "VoxelBody%.50s", sh);
        return 0;
    }
    if (strncmp(name, "Component/VoxelParts/", 21)) return 0;
    Byml y; BymlNode r = BymlOpen(&y, d, n), mp = BymlGet(&y, r, "VoxelPartsMap");
    for (int i = 0; i < BymlCount(&y, mp) && pg->n < pg->max; i++) {
        const char *k; BymlNode e = V3BymlDictAt(&y, mp, i, &k);
        const char *ist = BymlStr(&y, BymlGet(&y, e, "InitShapeType"));
        if (ist && !strcmp(ist, "Primitive")) {          // PrimitiveType: Cylinder (HillLevelFragmentRotateParts00), else a cube
            const char *pt = BymlStr(&y, BymlGet(&y, e, "PrimitiveType"));
            pg->primitive = pt && !strcmp(pt, "Cylinder") ? 2 : 1;
        }
        const char *ty = BymlStr(&y, BymlGet(&y, e, "Type")); if (ty && strstr(ty, "VoxelPartsType/VoxelNpc.")) pg->npcPart = 1;
        if (BymlBool(BymlGet(&y, e, "IsAssignSizeByProgram"), 0)) pg->sizeByProg = 1;   // (.350: BattanWall - its voxel body sized from the placement's Scale)
        const char *g = BymlStr(&y, BymlGet(&y, e, "Geometry")); if (!g) continue;
        const char *b = strrchr(g, '/'); b = b ? b + 1 : g; const char *dot = strstr(b, ".al__"); if (!dot) dot = strchr(b, '.');
        int L = dot ? (int)(dot - b) : (int)strlen(b); if (L <= 0 || L >= 64) continue;
        int dup = 0; for (int q = 0; q < pg->n; q++) if ((int)strlen(pg->gn[q]) == L && !strncmp(pg->gn[q], b, (size_t)L)) dup = 1;
        if (!dup) { snprintf(pg->gn[pg->n], 64, "%.*s", L, b); pg->n++; }
    }
    return 0;
}
/* a voxel NPC body with a direction in its shape's name (Npc2VoxelTalkerArrowLeft: VoxelShape "ArrowLeft"; the ROM also has
   ArrowRight / Up / Down NPCs) - there's no VoxelBodyArrowLeft, only VoxelBodyArrow: that, turned. VoxelBodyArrow points
   along +x in its own file (its head - 6 m tall - at x 5-10 m of the 10.5 m grid, the shaft 2.5 m tall at x 0-4) and is
   2 m thick in z, its face side. Read as the NPC facing +z (OUR assumption), +x is to the right as you face it, so
   Right = as it is, Left = mirrored, Up / Down = turned 90 degrees about z (stood on end, on the ground) */
static int V3DkbVoxDir(V3 *v, wchar_t roots[][1024], int nr, const char *shape, V3VoxK *vk) {
    static const char *const dn[4] = { "Right", "Left", "Up", "Down" };
    size_t L = strlen(shape); int d = -1; size_t dl = 0;
    for (int k = 0; k < 4 && d < 0; k++) { size_t n = strlen(dn[k]); if (L > n + 9 && !strcmp(shape + L - n, dn[k])) { d = k; dl = n; } }
    if (d < 0) return 0;
    char base[64]; snprintf(base, sizeof base, "%.*s", (int)(L - dl), shape);
    int had = vk->n; if (!V3DkbVoxLoad(v, roots, nr, base, vk, 1) || vk->n <= had) return 0;
    V3VoxOne *o = &vk->k[vk->n - 1];
    float lo = 1e30f, hi = -1e30f, xl = 1e30f, xh = -1e30f;              // (its size as placed: feet at y 0)
    for (size_t k = 0; k < o->m.nv; k++) { float y = o->m.pos[k * 3 + 1] + o->m.centre[1] + o->org[1], x = o->m.pos[k * 3] + o->m.centre[0] + o->org[0];
        if (y < lo) lo = y; if (y > hi) hi = y; if (x < xl) xl = x; if (x > xh) xh = x; }
    float cy = (lo + hi) / 2, cx = (xl + xh) / 2, hw = (xh - xl) / 2;
    float *P = o->pre; memset(P, 0, 48);
    if (d == 0) { P[0] = 1; P[5] = 1; P[10] = 1; }
    else if (d == 1) { P[0] = -1; P[3] = 2 * cx; P[5] = 1; P[10] = 1; }                          // mirrored across its middle
    else {                                                                                    // about z through its middle, then feet on the ground
        float sgn = d == 2 ? 1.0f : -1.0f;                                                    // (+x -> +y: up)
        P[0] = 0; P[1] = -sgn; P[3] = cx + sgn * cy; P[4] = sgn; P[5] = 0; P[7] = -sgn * cx + cy; P[10] = 1;
        P[7] += (hw + lo) - cy;                                                               // (its new bottom at the old bottom)
    }
    o->hasPre = 1;
    return 1;
}
static int V3DkbPackGeoms(V3 *v, const char *actor, char gn[][64], int max, int *primitive) {
    *primitive = 0;
    V3Pack pk; if (!actor || !V3OpenPack(v, actor, &pk)) return 0;
    V3PackGeo pg; memset(&pg, 0, sizeof pg); pg.gn = gn; pg.max = max; pg.actor = actor;
    ArcSarcEach(pk.sarc, pk.n, V3PackGeoCb, &pg); free(pk.sarc);
    *primitive = pg.primitive;
    // a voxel NPC part with no shape and no geometry of its own (TadoruyaNpc, "タドルヤの民": VoxelParts VoxelNpcNormal,
    // Type VoxelNpc, InitShapeType None, MaterialResource VoxelNPCNormal): the default body - OUR guess, as for NPCs whose
    // shape isn't found
    if (!pg.shape[0] && !pg.n && pg.npcPart) snprintf(pg.shape, sizeof pg.shape, "VoxelBodyDefault");
    if (pg.shape[0]) { snprintf(gn[0], 64, "%s", pg.shape); return -1; }   // (-1: the NPC's shape, else its first part)
    return pg.n;
}
/* (.350) an actor with a model AND voxel parts whose size the game sets (VoxelPartsMap.<part>.IsAssignSizeByProgram: BattanWall
   - model "Battan", voxel part "バッタンウォール" InitShapeType None, BattanVoxel material): the placement's Scale (10 x 10 x 2,
   15 x 10 x 2, 25 x 10 x 2) is the voxel body's size, not the model's - drawn scaled by it the walls were far too big
   (user .349). Then: the model at its own size, and the body as a box of Scale, its bottom at Translate (FixInfo
   LocalTrans Y 0.5 = half its height up - OUR reading), coloured as the placement's MaterialType */
static int V3DkbPackSizeByProg(V3 *v, const char *actor) {
    static char last[64]; static int lastR = -1;
    if (!actor) return 0;
    if (lastR >= 0 && !strcmp(last, actor)) return lastR;
    char gn[4][64]; V3Pack pk; int r = 0;
    if (V3OpenPack(v, actor, &pk)) { V3PackGeo pg; memset(&pg, 0, sizeof pg); pg.gn = gn; pg.max = 4; pg.actor = actor;
        ArcSarcEach(pk.sarc, pk.n, V3PackGeoCb, &pg); free(pk.sarc); r = pg.sizeByProg; }
    snprintf(last, sizeof last, "%s", actor); lastR = r; return r;
}
/* what an actor with nothing to draw is, from its pack's components (user 00:54-00:59: the 17 "No model" kinds' packs):
   "Not found" - it has a Model / VoxelParts component, so it should have a look we couldn't find; "Effect only" - an
   Effect component and no model (EffectObj light shafts / fish, MissionPoint, MoneyRush: particles); "Logic only" -
   neither (cameras, generators, watchers, selectors, sound objects, CheckPointTmp, TransparentWall: nothing drawn) */
typedef struct { int model, effect; } V3PackKind;
static int V3PackKindCb(const char *name, const unsigned char *d, size_t n, void *u) {
    V3PackKind *k = (V3PackKind *)u; (void)d; (void)n;
    if (!strncmp(name, "Component/Model/", 16) || !strncmp(name, "Component/VoxelParts/", 21) || !strncmp(name, "Component/SubActor/", 19)) k->model = 1;
    if (!strncmp(name, "Component/Effect/", 17)) k->effect = 1;
    return 0;
}
static const char *V3DkbNoModelKind(V3 *v, const char *actor) {
    V3Pack pk; if (!actor || !V3OpenPack(v, actor, &pk)) return "Not found";
    V3PackKind k = { 0, 0 }; ArcSarcEach(pk.sarc, pk.n, V3PackKindCb, &k); free(pk.sarc);
    return k.model ? "Not found" : k.effect ? "Effect only" : "Logic only";
}
// a box (Scale = its size, centred on Translate - our reading), turned (degrees, Rz * Ry * Rx); flat faces
static void V3DkbBoxPut(VoxPart *p, int e, const float T[3], const float R[3], const float S[3]) {
    if (e < 0 || !VoxLayerGrow(p, 24, 12)) return;
    static const int F[6][4] = { {0,2,6,4}, {1,5,7,3}, {0,4,5,1}, {2,3,7,6}, {0,1,3,2}, {4,6,7,5} };   // -x +x -y +y -z +z
    static const float Nn[6][3] = { {-1,0,0}, {1,0,0}, {0,-1,0}, {0,1,0}, {0,0,-1}, {0,0,1} };
    float M[9]; VoxRotDeg(R, M);
    for (int f = 0; f < 6; f++) {
        size_t v0 = p->ntv;
        for (int k = 0; k < 4; k++) {
            int c = F[f][k]; float L[3] = { ((c & 1) ? 0.5f : -0.5f) * S[0], ((c & 2) ? 0.5f : -0.5f) * S[1], ((c & 4) ? 0.5f : -0.5f) * S[2] };
            float *w = p->tv + (v0 + k) * 3;
            for (int r = 0; r < 3; r++) { w[r] = M[r * 3] * L[0] + M[r * 3 + 1] * L[1] + M[r * 3 + 2] * L[2] + T[r];
                                          p->tn[(v0 + k) * 4 + r] = (signed char)((M[r * 3] * Nn[f][0] + M[r * 3 + 1] * Nn[f][1] + M[r * 3 + 2] * Nn[f][2]) * 127); }
            p->tn[(v0 + k) * 4 + 3] = 0; p->tvm[v0 + k] = (uint16_t)e;
        }
        p->ntv += 4;
        static const int tri[6] = { 0, 1, 2, 0, 2, 3 };
        for (int t = 0; t < 2; t++) { for (int k = 0; k < 3; k++) p->ti[p->nti * 3 + k] = (uint32_t)(v0 + tri[t * 3 + k]); if (p->ttex) p->ttex[p->nti] = 0xFFFF; p->tmat[p->nti++] = (uint16_t)e; }
    }
    p->matCount[e] += (uint64_t)(S[0] * S[1] * S[2] > 0 ? S[0] * S[1] * S[2] : 1);
}
// a cylinder (PrimitiveType Cylinder): Scale X / Z across, Y tall, centred on Translate (our reading, like the cube), upright
// along its own Y, turned; 32 sides, flat caps
/* one triangle (both faces when two = 1) from three points with one normal - helper for the shapes below */
static void V3DkbTri(VoxPart *p, int e, const float *A, const float *B, const float *C, const float N[3]) {
    size_t v0 = p->ntv; const float *P[3] = { A, B, C };
    for (int k = 0; k < 3; k++) { float *w = p->tv + (v0 + k) * 3; for (int r = 0; r < 3; r++) { w[r] = P[k][r]; p->tn[(v0 + k) * 4 + r] = (signed char)(N[r] * 127); }
        p->tn[(v0 + k) * 4 + 3] = 0; p->tvm[v0 + k] = (uint16_t)e; }
    p->ntv += 3;
    for (int k = 0; k < 3; k++) p->ti[p->nti * 3 + k] = (uint32_t)(v0 + k);
    if (p->ttex) p->ttex[p->nti] = 0xFFFF; p->tmat[p->nti++] = (uint16_t)e;
}
/* a straight bar from A to B, a square 2 * hw across (DKB gold veins, VoxelMoneyRail: their rail's line, user 11:12) */
static void V3DkbBeamPut(VoxPart *p, int e, const float A[3], const float B[3], float hw) {
    float u[3] = { B[0] - A[0], B[1] - A[1], B[2] - A[2] }, L = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    if (e < 0 || L < 1e-4f || !VoxLayerGrow(p, 36, 12)) return;
    for (int c = 0; c < 3; c++) u[c] /= L;
    float up[3] = { 0, 1, 0 }; if (fabsf(u[1]) > 0.9f) { up[0] = 1; up[1] = 0; }
    float w[3] = { u[1] * up[2] - u[2] * up[1], u[2] * up[0] - u[0] * up[2], u[0] * up[1] - u[1] * up[0] };
    float wl = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]); for (int c = 0; c < 3; c++) w[c] /= wl;
    float vv[3] = { w[1] * u[2] - w[2] * u[1], w[2] * u[0] - w[0] * u[2], w[0] * u[1] - w[1] * u[0] };
    float Cn[8][3];
    for (int k = 0; k < 8; k++) { const float *O = (k & 4) ? B : A; float sw = (k & 1) ? hw : -hw, sv = (k & 2) ? hw : -hw;
        for (int c = 0; c < 3; c++) Cn[k][c] = O[c] + w[c] * sw + vv[c] * sv; }
    static const int F[6][4] = { {0,2,6,4}, {1,5,7,3}, {0,4,5,1}, {2,3,7,6}, {0,1,3,2}, {4,6,7,5} };   // -w +w -v +v -u (A end) +u (B end)
    for (int f = 0; f < 6; f++) {
        float N[3]; const float *ax = f < 2 ? w : f < 4 ? vv : u; float sg = (f & 1) ? 1.f : -1.f; for (int c = 0; c < 3; c++) N[c] = ax[c] * sg;
        V3DkbTri(p, e, Cn[F[f][0]], Cn[F[f][1]], Cn[F[f][2]], N); V3DkbTri(p, e, Cn[F[f][0]], Cn[F[f][2]], Cn[F[f][3]], N);
    }
    p->matCount[e]++;
}
/* a glittering spot (MoneyRush, user 11:12: "a static glittering spot"): a gold four-pointed star, r across, in three
   planes at right angles so it shows from any side, both faces, lit from above; centred r * 0.4 above its place.
   Shape, size and colour: OUR choice - the game shows a particle effect there (EffectParam "MoneyRush") */
static void V3DkbStarPut(VoxPart *p, int e, const float T[3], float r) {
    if (e < 0 || !VoxLayerGrow(p, 3 * 16 * 3 * 2, 3 * 16 * 2)) return;
    float C[3] = { T[0], T[1] + r * 0.4f, T[2] }; const float N[3] = { 0, 1, 0 };
    for (int pl = 0; pl < 3; pl++) {
        int a = pl == 0 ? 0 : pl == 1 ? 2 : 0, b = pl == 2 ? 2 : 1;     // planes: x-y, z-y, x-z
        float P[8][3];
        for (int k = 0; k < 8; k++) { float ang = k * 3.14159265f / 4, rr = (k & 1) ? r * 0.18f : r * 0.5f;
            for (int c = 0; c < 3; c++) P[k][c] = C[c]; P[k][a] += cosf(ang) * rr; P[k][b] += sinf(ang) * rr; }
        for (int k = 0; k < 8; k++) { const float *q0 = P[k], *q1 = P[(k + 1) & 7]; V3DkbTri(p, e, C, q0, q1, N); V3DkbTri(p, e, C, q1, q0, N); }
    }
    p->matCount[e]++;
}
static void V3DkbCylPut(VoxPart *p, int e, const float T[3], const float R[3], const float S[3]) {
    enum { NS = 32 };
    if (e < 0 || !VoxLayerGrow(p, NS * 4 + 2, NS * 4)) return;
    float M[9]; VoxRotDeg(R, M);
    size_t v0 = p->ntv;
    #define V3CYL_V(LX, LY, LZ, NX, NY, NZ) do { float L_[3] = { LX, LY, LZ }, N_[3] = { NX, NY, NZ }; float *w_ = p->tv + p->ntv * 3; \
        for (int r_ = 0; r_ < 3; r_++) { w_[r_] = M[r_ * 3] * L_[0] + M[r_ * 3 + 1] * L_[1] + M[r_ * 3 + 2] * L_[2] + T[r_]; \
            p->tn[p->ntv * 4 + r_] = (signed char)((M[r_ * 3] * N_[0] + M[r_ * 3 + 1] * N_[1] + M[r_ * 3 + 2] * N_[2]) * 127); } \
        p->tn[p->ntv * 4 + 3] = 0; p->tvm[p->ntv] = (uint16_t)e; p->ntv++; } while (0)
    #define V3CYL_T(A, B, C) do { p->ti[p->nti * 3] = (uint32_t)(A); p->ti[p->nti * 3 + 1] = (uint32_t)(B); p->ti[p->nti * 3 + 2] = (uint32_t)(C); \
        if (p->ttex) p->ttex[p->nti] = 0xFFFF; p->tmat[p->nti++] = (uint16_t)e; } while (0)
    float rx = S[0] / 2, rz = S[2] / 2, hy = S[1] / 2;
    for (int k = 0; k < NS; k++) {                       // sides: two rings (bottom, top), own normals
        float a = 6.2831853f * k / NS, c = cosf(a), s2 = sinf(a);
        V3CYL_V(c * rx, -hy, s2 * rz, c, 0, s2); V3CYL_V(c * rx, hy, s2 * rz, c, 0, s2);
    }
    for (int k = 0; k < NS; k++) { size_t a0 = v0 + k * 2, b0 = v0 + ((k + 1) % NS) * 2; V3CYL_T(a0, a0 + 1, b0 + 1); V3CYL_T(a0, b0 + 1, b0); }
    size_t c0 = p->ntv;                                  // caps: rings with flat normals + centres
    for (int k = 0; k < NS; k++) { float a = 6.2831853f * k / NS; V3CYL_V(cosf(a) * rx, -hy, sinf(a) * rz, 0, -1, 0); V3CYL_V(cosf(a) * rx, hy, sinf(a) * rz, 0, 1, 0); }
    size_t cb = p->ntv; V3CYL_V(0, -hy, 0, 0, -1, 0); size_t ct = p->ntv; V3CYL_V(0, hy, 0, 0, 1, 0);
    for (int k = 0; k < NS; k++) { size_t a0 = c0 + k * 2, b0 = c0 + ((k + 1) % NS) * 2; V3CYL_T(cb, b0, a0); V3CYL_T(ct, a0 + 1, b0 + 1); }
    #undef V3CYL_V
    #undef V3CYL_T
    p->matCount[e] += (uint64_t)(S[0] * S[1] * S[2] > 0 ? S[0] * S[1] * S[2] : 1);
}
// one voxel object placed: scale, rotate (degrees, Rz * Ry * Rx), move; its voxels go to the Material entries
// ("Material: Dirt: Soil_Type_00") - or all to the placement's MaterialType when it has one
// (placeMat: one material for the whole part - the game's name (Rock131) or, not found, the type; layers from ownFrom on
//  are the part's own all the same: the materials the stage's rainfall procedures painted onto it)
static int V3DkbVoxPut(V3 *v, VoxPart *p, const V3VoxOne *o, const char *placeMat, int ownFrom, const float R[3], const float S[3], const float T[3]) {
    const VoxMesh *vm = &o->m; size_t nt = vm->ni / 3;
    int ent[256]; char g[48], nm2[VOX_MATN], ln[48];
    for (int i = 0; i < 256; i++) ent[i] = -1;
    if (placeMat) {
        int dig = 0; for (const char *c = placeMat; *c; c++) if (*c >= '0' && *c <= '9') dig = 1;
        VoxDkbGroup(placeMat, g, sizeof g); snprintf(nm2, sizeof nm2, "Material: %s: %.40s%s", g, placeMat, dig ? "" : " (placed parts)");
        int e0 = VoxEntryNamed(p, nm2); for (int k = 0; k < 256; k++) ent[k] = e0;
        if (e0 >= 0) p->matCount[e0] += o->q->solid;
    }
    for (int i = placeMat ? ownFrom : 0; i < 256 && i < o->q->nmat; i++) {
        if (!o->q->matCount[i]) continue;
        V3DkbLayerName(v, o->q->matName[i], ln, sizeof ln);
        if (v->dkbDummyMat[0] && !strncmp(ln, "Dummy", 5)) snprintf(ln, sizeof ln, "%s", v->dkbDummyMat);   // (.326: the placeholder layer -> the placement's material, see V3PlaceMat)
        VoxDkbGroup(ln, g, sizeof g); snprintf(nm2, sizeof nm2, "Material: %s: %.40s", g, ln);
        ent[i] = VoxEntryNamed(p, nm2);
        if (ent[i] >= 0) p->matCount[ent[i]] += o->q->matCount[i];
    }
    if (v->dkbMv) {   // (.344) object layers' volumes (cells x cell size x the placement's scale), and layers that kept no cell
        double c3 = fabs((double)o->q->cell * o->q->cell * o->q->cell * S[0] * S[1] * S[2]);
        for (int i = 0; i < 256 && i < o->q->nmat; i++) {
            if (!o->q->rawCount[i]) continue;
            int e = ent[i];
            if (e < 0) {   // (a layer every cell of which went to another: name it as it would be)
                V3DkbLayerName(v, o->q->matName[i], ln, sizeof ln);
                if (v->dkbDummyMat[0] && !strncmp(ln, "Dummy", 5)) snprintf(ln, sizeof ln, "%s", v->dkbDummyMat);
                VoxDkbGroup(ln, g, sizeof g); snprintf(nm2, sizeof nm2, "Material: %s: %.40s", g, ln);
                e = VoxEntryNamed(p, nm2);
            }
            if (e < 0) continue;
            v->dkbMv->obj[e] += (double)o->q->rawCount[i] * c3;
            if (!o->q->matCount[i]) v->dkbMv->objHid[e] += (double)o->q->rawCount[i] * c3;
        }
        // (.364) Smashin' Stats: this copy's share of each material (cells as filled before overlaps: what the object holds)
        for (int i = 0; i < 256 && i < o->q->nmat; i++) {
            if (!o->q->rawCount[i]) continue;
            if (placeMat && i < ownFrom) snprintf(ln, sizeof ln, "%s", placeMat);
            else { V3DkbLayerName(v, o->q->matName[i], ln, sizeof ln); if (v->dkbDummyMat[0] && !strncmp(ln, "Dummy", 5)) snprintf(ln, sizeof ln, "%s", v->dkbDummyMat); }
            V3StAdd(v, v->dkbCurObj, ln, T, (double)o->q->rawCount[i] * c3);
        }
    }
    float M[9]; VoxRotDeg(R, M);
    if (!VoxLayerGrow(p, vm->nv, nt)) return 0;
    size_t v0 = p->ntv;
    for (size_t k = 0; k < vm->nv; k++) {
        float L[3], nn[3], l = 0, N0[3] = { vm->nrm[k * 4], vm->nrm[k * 4 + 1], vm->nrm[k * 4 + 2] };
        for (int c = 0; c < 3; c++) L[c] = vm->pos[k * 3 + c] + vm->centre[c] + o->org[c];
        if (o->hasPre) { const float *P = o->pre; float a[3], b[3];
            for (int r = 0; r < 3; r++) { a[r] = P[r * 4] * L[0] + P[r * 4 + 1] * L[1] + P[r * 4 + 2] * L[2] + P[r * 4 + 3]; b[r] = P[r * 4] * N0[0] + P[r * 4 + 1] * N0[1] + P[r * 4 + 2] * N0[2]; }
            memcpy(L, a, 12); memcpy(N0, b, 12); }
        for (int c = 0; c < 3; c++) L[c] *= S[c];
        float *w = p->tv + (v0 + k) * 3;
        for (int r = 0; r < 3; r++) { w[r] = M[r * 3] * L[0] + M[r * 3 + 1] * L[1] + M[r * 3 + 2] * L[2] + T[r];
                                      nn[r] = M[r * 3] * N0[0] + M[r * 3 + 1] * N0[1] + M[r * 3 + 2] * N0[2]; l += nn[r] * nn[r]; }
        l = l > 0 ? 127 / sqrtf(l) : 0;
        for (int r = 0; r < 3; r++) p->tn[(v0 + k) * 4 + r] = (signed char)(nn[r] * l);
        p->tn[(v0 + k) * 4 + 3] = 0;
        int e = ent[vm->col[k * 4 + 3]]; if (e < 0) e = VoxEntryNamed(p, "Material: Other: unnamed material"); if (e < 0) e = 0;
        p->tvm[v0 + k] = (uint16_t)e;
    }
    p->ntv += vm->nv;
    for (size_t t = 0; t < nt; t++) { for (int c = 0; c < 3; c++) p->ti[p->nti * 3 + c] = (uint32_t)(v0 + vm->idx[t * 3 + c]); p->tmat[p->nti] = p->tvm[v0 + vm->idx[t * 3]]; p->nti++; }
    return 1;
}
/* the stage's rainfall procedures on a voxel part that is its own actor (Links.VoxelArrange, class
   VoxelObjectProcedureRainfall2): the game drops material onto the part when it's created - Hill's houses get Rock slot 1
   (Rock224) over their Rock slot 0 roofs, banana rocks Grass050 on their tops, others Mud / Soil. From the game's
   settings: the area (AreaCubeCenter / AreaCylinderBase, Translate / Rotate / Scale), MaterialType + slot (what is
   dropped), TargetMaterialType + slot (what it may land on), CheckInterval (ray spacing), ShapeWidth / ShapeHeight,
   EditThresholdDegree (steepest surface). OUR GUESSES: the area is a 10 m unit shape (cube centred / cylinder from its
   base) times Scale - it then matches the houses' roofs; rays go straight down the area's own up axis on a CheckInterval
   grid (the game adds a random spread); where a ray first meets the part, an ellipsoid ShapeWidth wide and ShapeHeight
   tall round the hit repaints the target material's voxels (no voxels are added - only their material changes). */
typedef struct { uint32_t *b; uint16_t *i; unsigned char *old; size_t n, cap; } V3PaintUndo;
static int V3UndoAdd(V3PaintUndo *u, uint32_t b, uint16_t i, unsigned char old) {
    if (u->n == u->cap) { size_t c = u->cap ? u->cap * 2 : 4096;
        uint32_t *nb = (uint32_t *)realloc(u->b, c * 4); if (nb) u->b = nb; uint16_t *ni = (uint16_t *)realloc(u->i, c * 2); if (ni) u->i = ni;
        unsigned char *no = (unsigned char *)realloc(u->old, c); if (no) u->old = no; if (!nb || !ni || !no) return 0; u->cap = c; }
    u->b[u->n] = b; u->i[u->n] = i; u->old[u->n] = old; u->n++; return 1;
}
static int V3DkbRain(V3 *v, const Byml *y, BymlNode inst, const float Ti[3], const float Ri[3], const float Si[3], V3VoxOne *o, const char *placeName, V3PaintUndo *u) {
    BymlNode lk = BymlGet(y, BymlGet(y, inst, "Links"), "VoxelArrange");
    if (lk.type != 0xC0) return 0;
    VoxPart *q = o->q; float cs = q->scale[0] > 0 ? q->scale[0] : 0.5f, Mi[9]; VoxRotDeg(Ri, Mi);
    int GX = q->bx * 8, GY = q->by * 8, GZ = q->bz * 8, painted = 0;
    float smin = fabsf(Si[0]); if (fabsf(Si[1]) < smin) smin = fabsf(Si[1]); if (fabsf(Si[2]) < smin) smin = fabsf(Si[2]); if (smin < 0.01f) smin = 0.01f;
    static char nameOf[256][48]; int nn = q->nmat < 256 ? q->nmat : 256;
    for (int i = 0; i < nn; i++) { if (placeName) snprintf(nameOf[i], 48, "%s", placeName); else V3DkbLayerName(v, q->matName[i], nameOf[i], 48); }
    for (int li = 0; li < BymlCount(y, lk) && !v->cancel; li++) {
        BymlNode a = BymlAt(y, lk, li);
        const char *cls = BymlStr(y, BymlGet(y, a, "ParameterClassName")); if (!cls || strcmp(cls, "VoxelObjectProcedureRainfall2")) continue;
        const char *key = BymlStr(y, BymlGet(y, a, "MaterialPresetKeyName")), *mt = BymlStr(y, BymlGet(y, a, "MaterialType")), *tt = BymlStr(y, BymlGet(y, a, "TargetMaterialType"));
        const char *model = BymlStr(y, BymlGet(y, a, "ModelName"));
        char pn[48], tn[48] = "";
        if (!V3DkbSlot(v, key, mt, (int)BymlFloat(BymlGet(y, a, "MaterialTypeSlotId"), 0), pn, sizeof pn)) continue;
        int anyT = !tt || !tt[0] || !strcmp(tt, "Invalid");
        if (!anyT && !V3DkbSlot(v, key, tt, (int)BymlFloat(BymlGet(y, a, "TargetMaterialTypeSlotId"), 0), tn, sizeof tn)) continue;
        int pi = -1; for (int i = 0; i < nn; i++) if (!strcmp(q->matName[i], pn)) { pi = i; break; }
        if (pi < 0) { if (nn >= 256 || q->nmat >= VOX_MAXMAT) continue; pi = nn++; q->nmat = nn; snprintf(q->matName[pi], VOX_MATN, "%s", pn); q->matCount[pi] = 0; }
        snprintf(nameOf[pi], 48, "%s", pn);
        float Ta[3], Ra[3], Sa[3], Ma[9]; V3BymlVec(y, a, "Translate", Ta); V3BymlVec(y, a, "Rotate", Ra);
        BymlNode sn = BymlGet(y, a, "Scale"); Sa[0] = BymlFloat(BymlGet(y, sn, "X"), 1); Sa[1] = BymlFloat(BymlGet(y, sn, "Y"), 1); Sa[2] = BymlFloat(BymlGet(y, sn, "Z"), 1);
        VoxRotDeg(Ra, Ma);
        int cyl = model && strstr(model, "Cylinder") != NULL;
        float hx = 5 * fabsf(Sa[0]), hz = 5 * fabsf(Sa[2]), y0 = cyl ? 0 : -5 * fabsf(Sa[1]), y1 = cyl ? 10 * fabsf(Sa[1]) : 5 * fabsf(Sa[1]);
        float ci = BymlFloat(BymlGet(y, a, "CheckInterval"), 2); if (ci < 0.5f) ci = 0.5f;
        float rw = BymlFloat(BymlGet(y, a, "ShapeWidth"), 2) / 2, rh = BymlFloat(BymlGet(y, a, "ShapeHeight"), 2) / 2; if (rw < cs) rw = cs; if (rh < cs) rh = cs;
        float thr = BymlFloat(BymlGet(y, a, "EditThresholdDegree"), 180); if (thr <= 0) thr = 180;
        float up[3] = { Ma[1], Ma[4], Ma[7] }, step = cs * smin * 0.5f;
        if ((hx / ci) * (hz / ci) > 400000) continue;                 // (absurdly big: skip)
        int done = 0;
        for (float lx = -hx; lx <= hx; lx += ci) for (float lz = -hz; lz <= hz; lz += ci) {
            if (cyl && (lx * lx) / (hx * hx + 1e-6f) + (lz * lz) / (hz * hz + 1e-6f) > 1) continue;
            for (float ly = y1; ly >= y0; ly -= step) {
                float W[3], d[3], L[3]; int gi[3];
                for (int r = 0; r < 3; r++) W[r] = Ma[r * 3] * lx + Ma[r * 3 + 1] * ly + Ma[r * 3 + 2] * lz + Ta[r];
                for (int r = 0; r < 3; r++) d[r] = W[r] - Ti[r];
                for (int c = 0; c < 3; c++) L[c] = (Mi[c] * d[0] + Mi[3 + c] * d[1] + Mi[6 + c] * d[2]) / (Si[c] != 0 ? Si[c] : 1);
                for (int c = 0; c < 3; c++) gi[c] = (int)floorf((L[c] - o->org[c]) / cs + 0.5f);
                if (gi[0] < 0 || gi[1] < 0 || gi[2] < 0 || gi[0] >= GX || gi[1] >= GY || gi[2] >= GZ) continue;
                int f, m; VoxAt(q, NULL, gi[0], gi[1], gi[2], &f, &m); if (f <= VOX_ISO_INT) continue;
                int fp, fm, mm2; float nv[3], nw[3], nl = 0;     // hit: the surface's slope (fill gradient, into the world) against the area's up
                for (int c = 0; c < 3; c++) { int a1[3] = { gi[0], gi[1], gi[2] }, a2[3] = { gi[0], gi[1], gi[2] }; a1[c]++; a2[c]--;
                    VoxAt(q, NULL, a1[0], a1[1], a1[2], &fp, &mm2); VoxAt(q, NULL, a2[0], a2[1], a2[2], &fm, &mm2); nv[c] = -(float)(fp - fm) / (Si[c] != 0 ? Si[c] : 1); }
                for (int r = 0; r < 3; r++) { nw[r] = Mi[r * 3] * nv[0] + Mi[r * 3 + 1] * nv[1] + Mi[r * 3 + 2] * nv[2]; nl += nw[r] * nw[r]; }
                float cang = nl > 0 ? (nw[0] * up[0] + nw[1] * up[1] + nw[2] * up[2]) / sqrtf(nl) : 1;
                if (cang > 1) cang = 1;
                if (cang < -1) cang = -1;
                if (acosf(cang) * 57.29578f > thr) break;
                if (!anyT && (m >= nn || strcmp(nameOf[m], tn))) break;
                int R = (int)ceilf((rw > rh ? rw : rh) / (cs * smin)) + 1;
                for (int dz = -R; dz <= R; dz++) for (int dy = -R; dy <= R; dy++) for (int dx = -R; dx <= R; dx++) {
                    int x = gi[0] + dx, yy = gi[1] + dy, z = gi[2] + dz;
                    if (x < 0 || yy < 0 || z < 0 || x >= GX || yy >= GY || z >= GZ) continue;
                    size_t b = ((size_t)(z >> 3) * q->by + (yy >> 3)) * q->bx + (x >> 3);
                    if (!q->fill[b] || !q->mat[b]) continue;
                    int k = ((z & 7) * 8 + (yy & 7)) * 8 + (x & 7);
                    if (!q->fill[b][k]) continue;
                    int cm = q->mat[b][k]; if (cm == pi || (!anyT && (cm >= nn || strcmp(nameOf[cm], tn)))) continue;
                    float D[3] = { dx * cs * Si[0], dy * cs * Si[1], dz * cs * Si[2] }, Dw[3];
                    for (int r = 0; r < 3; r++) Dw[r] = Mi[r * 3] * D[0] + Mi[r * 3 + 1] * D[1] + Mi[r * 3 + 2] * D[2];
                    float dv = Dw[0] * up[0] + Dw[1] * up[1] + Dw[2] * up[2], dh2 = Dw[0] * Dw[0] + Dw[1] * Dw[1] + Dw[2] * Dw[2] - dv * dv;
                    if (dh2 / (rw * rw) + dv * dv / (rh * rh) > 1) continue;
                    if (!V3UndoAdd(u, (uint32_t)b, (uint16_t)k, (unsigned char)cm)) return painted;
                    q->mat[b][k] = (unsigned char)pi;
                    if (q->fill[b][k] > VOX_ISO_INT) { if (q->matCount[cm]) q->matCount[cm]--; q->matCount[pi]++; }
                    painted++; done++;
                }
                break;
            }
        }
        if (done) v->dkbRainN++;
    }
    return painted;
}
static int V3GeomCb(const char *name, const unsigned char *d, size_t n, void *u) {   // Voxel\Geometry\<name>: GridNum X / Y / Z, CellSize
    V3GeomFind *f = (V3GeomFind *)u; size_t l = strlen(name);
    if (l < 6 || strcmp(name + l - 6, ".bgyml")) return 0;
    Byml y; BymlNode r = BymlOpen(&y, d, n), g = BymlGet(&y, r, "GridNum");
    for (int i = 0; g.type != 0xC1 && i < BymlCount(&y, r); i++) {     // (one level down, in case it's nested)
        const char *k; BymlNode c = V3BymlDictAt(&y, r, i, &k); if (c.type != 0xC1) continue;
        BymlNode g2 = BymlGet(&y, c, "GridNum"); if (g2.type == 0xC1) { g = g2; r = c; }
    }
    if (g.type != 0xC1) return 0;
    f->g[0] = BymlFloat(BymlGet(&y, g, "X"), 0); f->g[1] = BymlFloat(BymlGet(&y, g, "Y"), 0); f->g[2] = BymlFloat(BymlGet(&y, g, "Z"), 0);
    f->cs = BymlFloat(BymlGet(&y, r, "CellSize"), 1); if (!(f->cs > 0.0001)) f->cs = 1;
    BymlNode a = BymlGet(&y, r, "AABBMin"), b = BymlGet(&y, r, "AABBMax");
    if (a.type == 0xC1 && b.type == 0xC1) {
        static const char *const xyz[3] = { "X", "Y", "Z" };
        for (int k = 0; k < 3; k++) { f->mn[k] = BymlFloat(BymlGet(&y, a, xyz[k]), 0); f->mx[k] = BymlFloat(BymlGet(&y, b, xyz[k]), 0); }
        f->hasBox = 1;
    }
    f->ok = 1; return 1;
}
static int V3DkbObjCmp(const void *a, const void *b) { return strcmp(((const V3DkbObj *)a)->nm, ((const V3DkbObj *)b)->nm); }
/* GrowNpc (ノビルヤの民, the tree NPC in Hill's scenarios 4-5): its model is only the decoration - the orange shards, the leaf
   crown and the three leaf clusters on joints. The tree itself is voxel parts in its pack (VoxelPartsMap: 本体 GrowNpc,
   幹 GrowNpcStem, 枝 GrowNpcBranch, written into its body as it grows). Drawn fully grown: the model in the last frame of
   its GrowStem clip (the crown rises from 35 to 44 m), the trunk GrowNpcStem at the model's origin, and GrowNpcBranch on
   each of the joints BranchPoint_1 / 2 / 3 (14, 22 and 31 m up, turned outward). Which clip and which joints are our
   reading of the files (checked: the leaf clusters sit at the branches' tips, as in the game). */
static float *V3GrowNpcPose(V3 *v, wchar_t roots[][1024], int nr, VoxPart *m) {   // returns the bones' world matrices (12 each) or NULL
    if (!m->skN) return NULL;
    wchar_t ap[1300]; int found = 0;
    for (int r = 0; r < nr && !found; r++) { swprintf(ap, 1300, L"%ls\\Model\\GrowNpc.anim.bfres.zs", roots[r]); found = GetFileAttributesW(ap) != INVALID_FILE_ATTRIBUTES; }
    if (!found) return NULL;
    BfAnimFile f; if (!BfAnimFileOpen(&f, ap)) return NULL;
    int ci = BfSkelAnimFind(&f, "GrowStem"); BfSkelAnim a; memset(&a, 0, sizeof a);
    float *sk = (float *)malloc((size_t)m->skN * 48), *wo = (float *)malloc((size_t)m->skN * 48);
    if (ci < 0 || !sk || !wo || !BfSkelAnimLoad(&f, ci, m, &a)) { free(sk); free(wo); BfAnimFileFree(&f); return NULL; }
    BfPoseEx(m, &a, (float)(a.frames > 1 ? a.frames - 1 : 0), sk, wo);
    float *np = (float *)malloc(m->ntv * 12), *nn = (float *)malloc(m->ntv * 12);
    if (np && nn) {
        for (size_t i = 0; i < m->ntv; i++) BfSkinVertex(m, sk, i, np + i * 3, nn + i * 3);
        memcpy(m->tv, np, m->ntv * 12);
        if (m->tn) for (size_t i = 0; i < m->ntv; i++) { float l = sqrtf(nn[i * 3] * nn[i * 3] + nn[i * 3 + 1] * nn[i * 3 + 1] + nn[i * 3 + 2] * nn[i * 3 + 2]); l = l > 0 ? 127 / l : 0;
            for (int c = 0; c < 3; c++) m->tn[i * 4 + c] = (signed char)(nn[i * 3 + c] * l); }
    }
    free(np); free(nn); free(sk); BfSkelAnimFree(&a); BfAnimFileFree(&f);
    return wo;
}
/* talking NPCs in their idle pose (user 23:31: Npc2KongTalkerVoid's eyes closed - its eyelids are skinned to the
   Eyelid_Upper / Lower bones and shut in the model's own pose; the game opens them with its animations): the pack's
   ModelParam AnimArc3 names the animation project (".../Boss/VoidNPC/workspace...") -> Model\<VoidNPC>.anim.bfres.zs, its
   clip Wait<VoidNPC> (else Wait), first frame. Which clip and frame is OUR choice (checked: Void's eyes open) */
static void V3NpcWaitPose(V3 *v, wchar_t roots[][1024], int nr, const char *actor, VoxPart *m) {
    if (!m->skN || !m->vBone || !actor || strncmp(actor, "Npc", 3)) return;
    char an[64] = ""; V3Pack pk; if (!V3OpenPack(v, actor, &pk)) return;
    size_t n; unsigned char *b = V3PackMember(&pk, "__Actor__ModelParam.bgyml", &n);
    if (b) { Byml y; BymlNode r = BymlOpen(&y, b, n), aa = BymlGet(&y, r, "AnimArc3");
        const char *ap = BymlCount(&y, aa) > 0 ? BymlStr(&y, BymlGet(&y, BymlAt(&y, aa, 0), "ArchivePath")) : NULL;
        const char *ws = ap ? strstr(ap, "/workspace") : NULL;
        if (ws) { const char *st = ws; while (st > ap && st[-1] != '/') st--; if (ws - st > 0 && ws - st < 60) snprintf(an, sizeof an, "%.*s", (int)(ws - st), st); }
        free(b); }
    free(pk.sarc);
    if (!an[0]) return;
    wchar_t ap[1300]; int found = 0;
    for (int r = 0; r < nr && !found; r++) { swprintf(ap, 1300, L"%ls\\Model\\%hs.anim.bfres.zs", roots[r], an); found = GetFileAttributesW(ap) != INVALID_FILE_ATTRIBUTES; }
    if (!found) return;
    BfAnimFile f; if (!BfAnimFileOpen(&f, ap)) return;
    char cn[80]; snprintf(cn, sizeof cn, "Wait%s", an);
    int ci = BfSkelAnimFind(&f, cn); if (ci < 0) ci = BfSkelAnimFind(&f, "Wait");
    BfSkelAnim a; memset(&a, 0, sizeof a);
    float *sk = (float *)malloc((size_t)m->skN * 48), *np = (float *)malloc(m->ntv * 12), *nn = (float *)malloc(m->ntv * 12);
    if (ci >= 0 && sk && np && nn && BfSkelAnimLoad(&f, ci, m, &a)) {
        BfPoseEx(m, &a, 0, sk, NULL);
        for (size_t i = 0; i < m->ntv; i++) BfSkinVertex(m, sk, i, np + i * 3, nn + i * 3);
        memcpy(m->tv, np, m->ntv * 12);
        if (m->tn) for (size_t i = 0; i < m->ntv; i++) { float l = sqrtf(nn[i * 3] * nn[i * 3] + nn[i * 3 + 1] * nn[i * 3 + 1] + nn[i * 3 + 2] * nn[i * 3 + 2]); l = l > 0 ? 127 / l : 0;
            for (int c = 0; c < 3; c++) m->tn[i * 4 + c] = (signed char)(nn[i * 3 + c] * l); }
        BfSkelAnimFree(&a);
    }
    free(sk); free(np); free(nn); BfAnimFileFree(&f);
}
/* a model whose pack adds a voxel body fixed to one of its joints (LifeVoxelItemRegenerate, the fruit you eat down to its
   core, user 23:39: drawn as the bare core): VoxelParts "Body" (FixInfo JointName, InitShapeType VgeoData) names the voxel
   shape (LifeVoxelItemRegenerateVoxel - one layer, Energy_Type_00), UnitMaterialParam "Outer" its look (Melon000). The
   shape's own coordinates (0 - 7.4 m up, from its AABB) fit the core's two ends (0 - 1.5 and 6 - 7.5 m), so it's placed at
   the model's origin, not at the joint (Body, 3 m up) - OUR reading */
/* (.326) "Dummy" everywhere (user .325: Debrischan's lump, Zain's body, KeyStand / Zain parts with no material): a voxel part's
   own layer Dummy000 ("unused ID") is a placeholder the game fills from the placement - the pack's VoxelPartsParam says
   which setting (IsOverwriteMaterialByPlacement, MaterialParameterName: MaterialType, or MatName_Type - Debrischan,
   Zain's "Rock"). This finds that setting's name for an actor (the first such entry; "" if none) */
/* (.332) an actor with voxel parts and no model of its own (CrystalA: VoxelPartsMap Default, InitShapeType VgeoData, Geometry
   CrystalA; no Model component - the CrystalA model file is only its MaterialResource, a holder). User .331: drawn as an
   untextured cube - the holder. Its voxels are drawn instead */
static int V3PackVoxOnly(V3 *v, const char *actor) {
    V3Pack pk; if (!actor || !V3OpenPack(v, actor, &pk)) return 0;
    size_t n1 = 0, n2 = 0; unsigned char *mp = V3PackMember(&pk, "__Actor__ModelParam.bgyml", &n1), *vp = V3PackMember(&pk, "__Actor__VoxelPartsParam.bgyml", &n2);
    int r = 0;
    if (!mp && vp) { Byml y; BymlNode rt = BymlOpen(&y, vp, n2), d = BymlGet(&y, BymlGet(&y, rt, "VoxelPartsMap"), "Default");
        const char *ist = BymlStr(&y, BymlGet(&y, d, "InitShapeType")); r = ist && !strcmp(ist, "VgeoData"); }
    free(mp); free(vp); free(pk.sarc); return r;
}
static void V3PackMatParam(V3 *v, const char *actor, char out[48]) {
    out[0] = 0; V3Pack pk; if (!actor || !V3OpenPack(v, actor, &pk)) return;
    size_t n; unsigned char *b = V3PackMember(&pk, "__Actor__VoxelPartsParam.bgyml", &n);
    if (b) { Byml y; BymlNode r = BymlOpen(&y, b, n), mp = BymlGet(&y, r, "VoxelPartsMap");
        for (int i = 0; i < BymlCount(&y, mp) && !out[0]; i++) { const char *k; BymlNode e = V3BymlDictAt(&y, mp, i, &k);
            const char *pn = BymlStr(&y, BymlGet(&y, e, "MaterialParameterName"));
            if (pn && pn[0] && BymlBool(BymlGet(&y, e, "IsOverwriteMaterialByPlacement"), 0)) snprintf(out, 48, "%s", pn); }
        free(b); }
    free(pk.sarc);
}
/* ... and the voxel material a placement gives through it: the setting's type (Rock) in the layer's preset, slot from
   "<setting>SlotId" (MatName_TypeSlotId) or MaterialTypeSlotId; falls back to MaterialType; "" if none */
static int V3PlaceMat(V3 *v, const Byml *y, BymlNode o, const char *param, char *out, size_t on) {
    out[0] = 0;
    const char *names[2] = { param && param[0] ? param : "MaterialType", "MaterialType" };
    for (int k = 0; k < 2 && !out[0]; k++) {
        const char *ty = BymlStr(y, BymlGet(y, o, names[k])); if (!ty || !ty[0] || !strcmp(ty, "Invalid")) continue;
        char sk[64]; snprintf(sk, sizeof sk, "%sSlotId", names[k]);
        BymlNode sn = BymlGet(y, o, sk); if (!sn.type) sn = BymlGet(y, o, "MaterialTypeSlotId");
        if (!V3DkbSlot(v, BymlStr(y, BymlGet(y, o, "MaterialPresetKeyName")), ty, (int)BymlFloat(sn, 0), out, on)) out[0] = 0;
    }
    return out[0] != 0;
}
static int V3PackVoxBody(V3 *v, const char *actor, char geo[64], char outer[48], char *fragParam) {
    geo[0] = outer[0] = 0; if (fragParam) memset(fragParam, 0, 48); V3Pack pk; if (!actor || !V3OpenPack(v, actor, &pk)) return 0;
    size_t n; unsigned char *b = V3PackMember(&pk, "__Actor__VoxelPartsParam.bgyml", &n);
    if (b) { Byml y; BymlNode r = BymlOpen(&y, b, n), bd = BymlGet(&y, BymlGet(&y, r, "VoxelPartsMap"), "Body");
        const char *ist = BymlStr(&y, BymlGet(&y, bd, "InitShapeType")), *jn = BymlStr(&y, BymlGet(&y, BymlGet(&y, bd, "FixInfo"), "JointName")), *g = BymlStr(&y, BymlGet(&y, bd, "Geometry"));
        if (ist && !strcmp(ist, "VgeoData") && jn && g) { const char *s0 = strrchr(g, '/'); s0 = s0 ? s0 + 1 : g; const char *d = strstr(s0, ".al__"); if (d && d - s0 < 63) snprintf(geo, 64, "%.*s", (int)(d - s0), s0); }
        /* (.323) a voxel lump carried inside the model (Debrischan: VoxelPartsMap FragmentBody, 体内破片 = "fragment inside the
           body", Geometry DebrischanFragmentBody - its own material Dummy000, IsOverwriteMaterialByPlacement, MaterialParameterName
           MatName_Type: the placement's MatName_Type, MoneyCheap on Ingot Isle). User .322: not drawn. Its RewardFragment (the
           piece left after) isn't drawn */
        if (!geo[0] && fragParam) { BymlNode fb = BymlGet(&y, BymlGet(&y, r, "VoxelPartsMap"), "FragmentBody");
            const char *g2 = BymlStr(&y, BymlGet(&y, fb, "Geometry")), *mp = BymlStr(&y, BymlGet(&y, fb, "MaterialParameterName"));
            if (g2) { const char *s0 = strrchr(g2, '/'); s0 = s0 ? s0 + 1 : g2; const char *d = strstr(s0, ".al__"); if (d && d - s0 < 63) snprintf(geo, 64, "%.*s", (int)(d - s0), s0);
                      if (geo[0] && mp && BymlBool(BymlGet(&y, fb, "IsOverwriteMaterialByPlacement"), 0)) snprintf(fragParam, 48, "%s", mp);
                      if (geo[0]) fragParam[47] = 1; } }
        /* (.357) the fruit (FruitSmall / Medium / Large - strawberry, orange, pear; the Resort's FruitObj): the whole fruit is the
           voxel body VoxelPartsMap FruitDefault (Geometry FruitSmall ..., no joint), its 16-20 Fragment_N pieces only appear
           when it breaks (IsAlive false). The placements say UseMaterialFromVoxelBinary (MaterialType Invalid): the voxels'
           own materials. User 21:11: drawn as a grey cube (the model only). fragParam[46] = 1 marks it */
        if (!geo[0]) { BymlNode vpm = BymlGet(&y, r, "VoxelPartsMap"), fd = BymlGet(&y, vpm, "FruitDefault");
            // (.358: FruitExtraLarge, the Resort's giant watermelon on the sinkhole peg at 150, 170, 300 - not drawn in .357,
            //  user: its whole-fruit part may have another name: any Fruit* actor's first part that isn't a Fragment_N piece)
            if (!fd.type && !strncmp(actor, "Fruit", 5)) for (int i = 0; i < BymlCount(&y, vpm); i++) {
                const char *k; BymlNode e2 = V3BymlDictAt(&y, vpm, i, &k);
                if (k && strncmp(k, "Fragment", 8) && BymlStr(&y, BymlGet(&y, e2, "Geometry"))) { fd = e2; break; } }
            const char *g3 = BymlStr(&y, BymlGet(&y, fd, "Geometry"));
            if (g3) { const char *s0 = strrchr(g3, '/'); s0 = s0 ? s0 + 1 : g3; const char *d = strstr(s0, ".al__"); if (d && d - s0 < 63) snprintf(geo, 64, "%.*s", (int)(d - s0), s0);
                      if (geo[0] && fragParam) fragParam[46] = 1; } }
        free(b); }
    b = V3PackMember(&pk, "__Actor__UnitMaterialParam.bgyml", &n);
    if (b) { Byml y; BymlNode r = BymlOpen(&y, b, n); const char *o = BymlStr(&y, BymlGet(&y, BymlGet(&y, r, "MaterialKeyMap"), "Outer"));
        if (o) { const char *s0 = strrchr(o, '/'); s0 = s0 ? s0 + 1 : o; const char *d = strstr(s0, ".al__"); if (d && d - s0 < 47) snprintf(outer, 48, "%.*s", (int)(d - s0), s0); }
        free(b); }
    free(pk.sarc);
    return geo[0] != 0;
}
static void V3GrowNpcVoxels(V3 *v, VoxPart *p, wchar_t roots[][1024], int nr, const VoxPart *m, const float *wo, const float R[3], const float S[3], const float T[3]) {
    V3VoxK vk; memset(&vk, 0, sizeof vk);
    snprintf(v->dkbCurObj, sizeof v->dkbCurObj, "GrowNpc");
    if (V3DkbVoxLoad(v, roots, nr, "GrowNpcStem", &vk, 0)) for (int g = 0; g < vk.n; g++) V3DkbVoxPut(v, p, &vk.k[g], NULL, 0, R, S, T);
    V3DkbVoxFree(&vk);
    if (!wo) return;
    memset(&vk, 0, sizeof vk);
    if (!V3DkbVoxLoad(v, roots, nr, "GrowNpcBranch", &vk, 0)) return;
    for (int b = 0; b < m->skN; b++) {
        if (strncmp(m->skName[b], "BranchPoint_", 12)) continue;
        for (int g = 0; g < vk.n; g++) { V3VoxOne o = vk.k[g]; memcpy(o.pre, wo + (size_t)b * 12, 48); o.hasPre = 1; V3DkbVoxPut(v, p, &o, NULL, 0, R, S, T); }
    }
    V3DkbVoxFree(&vk);
}
/* the nearest terrain / voxel surface straight above (dir +1) or below (dir -1) x, z from height y: the triangles of
   the "Material: " entries (the fields and voxel objects placed so far); -1 if none within maxd */
static float V3DkbRayY(VoxPart *p, float x, float z, float y, int dir, float maxd) {
    static unsigned char isMat[VOX_MAXMAT];
    for (int k = 0; k < p->nmat && k < VOX_MAXMAT; k++) { const char *nm = p->matName[k];   // (the ground / rock: the fields, voxel objects and models; .296: models too - not the sky, clouds, falls, far view)
        isMat[k] = !strncmp(nm, "Material: ", 10) || (!strncmp(nm, "Object: ", 8) && !strstr(nm, "(sky)") && !strstr(nm, "(waterfall)") && !strstr(nm, "(cloud material holder)") && !strstr(nm, "DistantView")
                     && !strstr(nm, "(water)") && !strstr(nm, "(ocean)") && !strstr(nm, "WaterSurface")
                     && !strstr(nm, "BananamondChip") && !strstr(nm, "(glittering spot)")); }   // (.313: not water - DK Island's falls stopped at the sea, y -1.5; .325: not chips - Hilltop's fall at 169.9, -72.6 stopped at the chips in it, user .324)
    float best = -1;
    for (size_t t = 0; t < p->nti; t++) {
        unsigned m = p->tmat[t]; if (m >= VOX_MAXMAT || !isMat[m]) continue;
        const float *A = p->tv + p->ti[t * 3] * 3, *B = p->tv + p->ti[t * 3 + 1] * 3, *C = p->tv + p->ti[t * 3 + 2] * 3;
        float mnx = fminf(A[0], fminf(B[0], C[0])), mxx = fmaxf(A[0], fmaxf(B[0], C[0])); if (x < mnx || x > mxx) continue;
        float mnz = fminf(A[2], fminf(B[2], C[2])), mxz = fmaxf(A[2], fmaxf(B[2], C[2])); if (z < mnz || z > mxz) continue;
        float d = (B[0] - A[0]) * (C[2] - A[2]) - (C[0] - A[0]) * (B[2] - A[2]); if (fabsf(d) < 1e-9f) continue;
        float u = ((x - A[0]) * (C[2] - A[2]) - (C[0] - A[0]) * (z - A[2])) / d, w = ((B[0] - A[0]) * (z - A[2]) - (x - A[0]) * (B[2] - A[2])) / d;
        if (u < 0 || w < 0 || u + w > 1) continue;
        float hy = A[1] + u * (B[1] - A[1]) + w * (C[1] - A[1]), dist = (hy - y) * dir;
        if (dist <= 0.05f || dist > maxd) continue;
        // (.314: only faces turned towards the ray - from inside a rock the first face met is its far side: one of DK
        //  Island's five falls under the gold platform stood in the rock at its foot and drew as a short disc, user .313)
        if (p->tn) { float ny = p->tn[p->ti[t * 3] * 4 + 1] + p->tn[p->ti[t * 3 + 1] * 4 + 1] + p->tn[p->ti[t * 3 + 2] * 4 + 1];
                     if (ny * dir > 0) continue; }
        if (best < 0 || dist < best) best = dist;
    }
    return best;
}
/* the terrain's voxel material straight below x, z (from y down, within maxd): the entry of the nearest "Material: "
   triangle under it, -1 if none (HandSlapVoxelObj's UseGroundMaterial - it takes the ground's material) */
static int V3DkbGroundEnt(VoxPart *p, float x, float z, float y, float maxd) {
    int ent = -1; float best = -1;
    for (size_t t = 0; t < p->nti; t++) {
        unsigned m = p->tmat[t]; if (m >= (unsigned)p->nmat || strncmp(p->matName[m], "Material: ", 10)) continue;
        const float *A = p->tv + p->ti[t * 3] * 3, *B = p->tv + p->ti[t * 3 + 1] * 3, *C = p->tv + p->ti[t * 3 + 2] * 3;
        if (x < fminf(A[0], fminf(B[0], C[0])) || x > fmaxf(A[0], fmaxf(B[0], C[0]))) continue;
        if (z < fminf(A[2], fminf(B[2], C[2])) || z > fmaxf(A[2], fmaxf(B[2], C[2]))) continue;
        float d = (B[0] - A[0]) * (C[2] - A[2]) - (C[0] - A[0]) * (B[2] - A[2]); if (fabsf(d) < 1e-9f) continue;
        float u = ((x - A[0]) * (C[2] - A[2]) - (C[0] - A[0]) * (z - A[2])) / d, w = ((B[0] - A[0]) * (z - A[2]) - (x - A[0]) * (B[2] - A[2])) / d;
        if (u < 0 || w < 0 || u + w > 1) continue;
        float hy = A[1] + u * (B[1] - A[1]) + w * (C[1] - A[1]), dist = y - hy;
        if (dist < -0.05f || dist > maxd) continue;
        if (best < 0 || dist < best) { best = dist; ent = (int)m; }
    }
    return ent;
}
/* DKB's waterfalls (WaterVoxelFlow, "ボクセル水流" = voxel water flow; user 01:08: the falls in the layer's underground
   cavern): their pack has a voxel part "Flow" whose size the game's code works out (IsAssignSizeByProgram), shaped as a
   cylinder (its sound shape), material WaterVoxelMaterial03, and a FlowRadius setting of 4 m by default. Drawn as a
   see-through water cylinder, 8 m across, from its place straight down to the ground under it - or, if the ground is
   right there, up to the rock above (the length and direction are OUR guess: the code that sizes it isn't in the files) */
static int V3DkbFallPut(V3 *v, VoxPart *p, const float T[3], const float R[3], const char *nm) {
    char en[VOX_MATN]; snprintf(en, sizeof en, "Object: %.36s (waterfall)", nm);
    int e = VoxEntryNamed(p, en); if (e < 0) return 0;
    if (v->dkbFallE < 0) v->dkbFallE = e;
    // (.296, user: from the rock above down to the ground below - both ways from its place; nothing above: from its
    //  place; nothing below within 300 m: 30 m down)
    float down = V3DkbRayY(p, T[0], T[2], T[1] + 0.5f, -1, 300), up = V3DkbRayY(p, T[0], T[2], T[1], 1, 300), y0, y1;
    y0 = down >= 0 ? T[1] + 0.5f - down : T[1] - 30;
    y1 = up > 0 ? T[1] + up : T[1];
    if (y1 - y0 < 1) y1 = y0 + 1;
    float C[3] = { T[0], (y0 + y1) / 2, T[2] }, S[3] = { 8, y1 - y0, 8 }, R0[3] = { 0, R[1], 0 };
    V3DkbCylPut(p, e, C, R0, S); p->matCount[e]++;
    v->dkbFalls++;
    return 1;
}
/* a DKB placement's game names for the list's tips and right-click lists: its ObjectName, with the game's own label
   (DisplayName, Japanese) after it - one record per name + label, counting placements (user 00:54: with none, a
   category's list showed each entry's name twice) */
static void V3DkbNameMark(V3 *v, const char *on, const char *dn, const char *ent) {
    if (!on || !on[0] || !ent || !ent[0]) return;
    char k[96]; if (dn && dn[0]) snprintf(k, sizeof k, "%s  (%s)", on, dn); else snprintf(k, sizeof k, "%s", on);
    V3Name *e = V3NameGet(v, k, 1); if (!e) return;
    e->count++; V3MarkDrawn(v, k, ent);
}
/* Banandium chips onto the ground (user .300: right size, still floating): the placement's point isn't on a surface -
   OUR reading: its Scale (4-8) is how far the game looks for one, and the chip goes where the nearest surface is. Each
   chip's middle is moved to the nearest point of the ground / rock / a model within that distance (its turn kept),
   so it sits half in it like the fossils. Not moved if nothing is that close. */
typedef struct { size_t v0, v1; float C[3], r; } V3Chip;
static void V3NearestOnTri(const float *P, const float *A, const float *B, const float *C, float *out) {
    float ab[3], ac[3], ap[3]; for (int c = 0; c < 3; c++) { ab[c] = B[c] - A[c]; ac[c] = C[c] - A[c]; ap[c] = P[c] - A[c]; }
    float d1 = ab[0]*ap[0]+ab[1]*ap[1]+ab[2]*ap[2], d2 = ac[0]*ap[0]+ac[1]*ap[1]+ac[2]*ap[2];
    if (d1 <= 0 && d2 <= 0) { memcpy(out, A, 12); return; }
    float bp[3]; for (int c = 0; c < 3; c++) bp[c] = P[c] - B[c];
    float d3 = ab[0]*bp[0]+ab[1]*bp[1]+ab[2]*bp[2], d4 = ac[0]*bp[0]+ac[1]*bp[1]+ac[2]*bp[2];
    if (d3 >= 0 && d4 <= d3) { memcpy(out, B, 12); return; }
    float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) { float t = d1 / (d1 - d3); for (int c = 0; c < 3; c++) out[c] = A[c] + ab[c] * t; return; }
    float cp[3]; for (int c = 0; c < 3; c++) cp[c] = P[c] - C[c];
    float d5 = ab[0]*cp[0]+ab[1]*cp[1]+ab[2]*cp[2], d6 = ac[0]*cp[0]+ac[1]*cp[1]+ac[2]*cp[2];
    if (d6 >= 0 && d5 <= d6) { memcpy(out, C, 12); return; }
    float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) { float t = d2 / (d2 - d6); for (int c = 0; c < 3; c++) out[c] = A[c] + ac[c] * t; return; }
    float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) { float t = (d4 - d3) / ((d4 - d3) + (d5 - d6)); for (int c = 0; c < 3; c++) out[c] = B[c] + (C[c] - B[c]) * t; return; }
    float den = 1 / (va + vb + vc), vv = vb * den, ww = vc * den;
    for (int c = 0; c < 3; c++) out[c] = A[c] + ab[c] * vv + ac[c] * ww;
}
static void V3DkbChipsDown(VoxPart *p, V3Chip *ch, int nc) {
    static unsigned char solid[VOX_MAXMAT];
    for (int k = 0; k < p->nmat && k < VOX_MAXMAT; k++) { const char *nm = p->matName[k];
        solid[k] = !strncmp(nm, "Material: ", 10) || (!strncmp(nm, "Object: ", 8) && !strstr(nm, "(sky)") && !strstr(nm, "(waterfall)") && !strstr(nm, "(ocean)")
                   && !strstr(nm, "(water)") && !strstr(nm, "material holder") && !strstr(nm, "DistantView") && !strstr(nm, "BananamondChip") && !strstr(nm, "(glittering spot)")); }
    // a grid over x / z (16 m cells) of which chips can reach each cell
    float x0 = 1e30f, z0 = 1e30f, x1 = -1e30f, z1 = -1e30f;
    for (int i = 0; i < nc; i++) { if (ch[i].C[0] - ch[i].r < x0) x0 = ch[i].C[0] - ch[i].r; if (ch[i].C[0] + ch[i].r > x1) x1 = ch[i].C[0] + ch[i].r;
                                   if (ch[i].C[2] - ch[i].r < z0) z0 = ch[i].C[2] - ch[i].r; if (ch[i].C[2] + ch[i].r > z1) z1 = ch[i].C[2] + ch[i].r; }
    const float cs = 16; int gw = (int)((x1 - x0) / cs) + 1, gh = (int)((z1 - z0) / cs) + 1;
    if (gw < 1 || gh < 1 || (size_t)gw * gh > 4000000) return;
    int *head = (int *)malloc((size_t)gw * gh * sizeof(int)); int cap = nc * 16, nl = 0; int *nxt = (int *)malloc((size_t)cap * sizeof(int)), *who = (int *)malloc((size_t)cap * sizeof(int));
    float *best = (float *)malloc((size_t)nc * 4 * sizeof(float));
    if (!head || !nxt || !who || !best) { free(head); free(nxt); free(who); free(best); return; }
    for (int g = 0; g < gw * gh; g++) head[g] = -1;
    for (int i = 0; i < nc; i++) { best[i * 4 + 3] = ch[i].r * ch[i].r;
        int gx0 = (int)((ch[i].C[0] - ch[i].r - x0) / cs), gx1 = (int)((ch[i].C[0] + ch[i].r - x0) / cs), gz0 = (int)((ch[i].C[2] - ch[i].r - z0) / cs), gz1 = (int)((ch[i].C[2] + ch[i].r - z0) / cs);
        for (int gz = gz0; gz <= gz1; gz++) for (int gx = gx0; gx <= gx1; gx++) { if (gx < 0 || gz < 0 || gx >= gw || gz >= gh) continue;
            if (nl >= cap) { cap *= 2; int *a1 = (int *)realloc(nxt, (size_t)cap * sizeof(int)), *a2 = (int *)realloc(who, (size_t)cap * sizeof(int)); if (!a1 || !a2) { if (a1) nxt = a1; if (a2) who = a2; continue; } nxt = a1; who = a2; }
            int g = gz * gw + gx; who[nl] = i; nxt[nl] = head[g]; head[g] = nl++; } }
    int *found = (int *)calloc((size_t)nc, sizeof(int));
    for (size_t t = 0; t < p->nti && found; t++) {
        unsigned mt = p->tmat[t]; if (mt >= VOX_MAXMAT || !solid[mt]) continue;
        const float *A = p->tv + (size_t)p->ti[t * 3] * 3, *B = p->tv + (size_t)p->ti[t * 3 + 1] * 3, *C = p->tv + (size_t)p->ti[t * 3 + 2] * 3;
        float mnx = fminf(A[0], fminf(B[0], C[0])), mxx = fmaxf(A[0], fmaxf(B[0], C[0])), mnz = fminf(A[2], fminf(B[2], C[2])), mxz = fmaxf(A[2], fmaxf(B[2], C[2]));
        if (mxx < x0 || mnx > x1 || mxz < z0 || mnz > z1) continue;
        int gx0 = (int)((mnx - x0) / cs), gx1 = (int)((mxx - x0) / cs), gz0 = (int)((mnz - z0) / cs), gz1 = (int)((mxz - z0) / cs);
        if (gx0 < 0) gx0 = 0; if (gz0 < 0) gz0 = 0; if (gx1 >= gw) gx1 = gw - 1; if (gz1 >= gh) gz1 = gh - 1;
        if ((gx1 - gx0 + 1) * (gz1 - gz0 + 1) > 64) continue;        // (huge triangles: far ground discs)
        for (int gz = gz0; gz <= gz1; gz++) for (int gx = gx0; gx <= gx1; gx++)
            for (int l = head[gz * gw + gx]; l >= 0; l = nxt[l]) {
                int i = who[l]; const float *P = ch[i].C; float r = ch[i].r;
                if (P[0] + r < mnx || P[0] - r > mxx || P[2] + r < mnz || P[2] - r > mxz) continue;
                float q[3]; V3NearestOnTri(P, A, B, C, q);
                float d2 = (q[0] - P[0]) * (q[0] - P[0]) + (q[1] - P[1]) * (q[1] - P[1]) + (q[2] - P[2]) * (q[2] - P[2]);
                if (d2 < best[i * 4 + 3]) { memcpy(best + i * 4, q, 12); best[i * 4 + 3] = d2; found[i] = 1; }
            }
    }
    for (int i = 0; found && i < nc; i++) if (found[i]) {
        float d[3] = { best[i * 4] - ch[i].C[0], best[i * 4 + 1] - ch[i].C[1], best[i * 4 + 2] - ch[i].C[2] };
        for (size_t k = ch[i].v0; k < ch[i].v1 && k < p->ntv; k++) for (int c = 0; c < 3; c++) p->tv[k * 3 + c] += d[c];
    }
    free(found); free(head); free(nxt); free(who); free(best);
}
/* (.334) a model's fitting shared by every object using it (SL100: LakeLevelModel38, the containers behind the elder, has no
   MaterialFittingParam; LakeLevelModel116, the same model for the 3D map, fits its Mt_Grass01 - the yellow moss dripping down
   them - to Grass021 "【貯水湖の階層】草00_黄色". Model38's moss drew untextured, 116's on top of it, user .333): the fits the
   layer's packs name, by model, used for a part of that model that no fit of its own reaches - OUR reading */
typedef struct { char mdl[64], mat[48], vm[48]; } V3MdlFit;
static V3MdlFit g_mfit[256]; static int g_nmfit;
static void V3DkbObjects(V3 *v, VoxPart *p, const Byml *y, BymlNode sc) {
    // (VoxelObjList: only its VoxelFixMapParts with IsCreateActor - the village houses, banana rocks...: they are their
    //  own actors, NOT in the fields - checked on Hill; the rest of that list is already in the fields)
    static const char *const lists[] = { "ObjectList", "PlacementList", "HighPriorityObjectList", "DemoObjList", "VoxelObjList" };   // (.348: DemoObjList - the cutscene stages' actors and scenery)
    enum { NL = 5, VOXL = 4 };
    int tot = 0; for (int l = 0; l < NL; l++) tot += BymlCount(y, BymlGet(y, sc, lists[l]));
    v->dkbObj = v->dkbObjModels = v->dkbNoModel = v->dkbNoModelKinds = v->dkbVoxEd = 0; v->dkbNoModelEx[0] = 0; v->dkbNm = 0;
    free(v->names); v->names = NULL; v->capNames = v->nNames = 0;     // (this scenario's game names only)
    if (!tot) return;
    V3DkbObj *a = (V3DkbObj *)calloc((size_t)tot, sizeof *a); int n = 0, cap = tot; if (!a) return;
    V3Chip *chips = NULL; int nChip = 0, capChip = 0;
    int fallQ[64], nFall = 0; char fallNm[64][64];
    V3GuidSet gs = { 0 };                                         // the listed objects' Guids (a linked copy of one isn't drawn twice)
    for (int l = 0; l < NL; l++) { BymlNode lst = BymlGet(y, sc, lists[l]);
        for (int i = 0; i < BymlCount(y, lst); i++) V3GuidAdd(&gs, BymlStr(y, BymlGet(y, BymlAt(y, lst, i), "Guid"))); }
    int nTop = 0;
    for (int l = 0; l < NL; l++) {
        BymlNode lst = BymlGet(y, sc, lists[l]);
        for (int i = 0; i < BymlCount(y, lst); i++) {
            BymlNode o = BymlAt(y, lst, i); if (o.type != 0xC1) continue;
            const char *on = BymlStr(y, BymlGet(y, o, "ObjectName")), *mn = BymlStr(y, BymlGet(y, o, "ModelName"));
            if (!on) continue;
            if (l == VOXL) {
                const char *pc = BymlStr(y, BymlGet(y, o, "ParameterClassName"));
                /* (.349) a stage whose voxel field isn't built into the dump (110 of them - the challenge / Versus / Bonus
                   stages: no Voxel\Const folder for their field anywhere): the game builds the terrain when the stage
                   loads, from this list - "write" shapes (CubeWrite, HexPrismWrite...: SdfType, MaterialType), voxel parts
                   (VoxelFixMapParts) and erase / dig shapes (CubeErase, SphereDig: they cut what's written). We draw the
                   write shapes as solid shapes Scale in size (OUR reading, as the primitive boxes), every non-eraser part,
                   and the erase / dig shapes as their own unticked entry - they are NOT cut away (no voxel sums here) */
                if (!v->dkbNF && pc) {
                    const char *mode = BymlStr(y, BymlGet(y, o, "VoxelEditMode")), *sdf = BymlStr(y, BymlGet(y, o, "SdfType"));
                    if (mode && sdf) {
                        float T[3], R[3], S[3]; V3BymlVec(y, o, "Translate", T); V3BymlVec(y, o, "Rotate", R);
                        BymlNode sn = BymlGet(y, o, "Scale"); S[0] = BymlFloat(BymlGet(y, sn, "X"), 1); S[1] = BymlFloat(BymlGet(y, sn, "Y"), 1); S[2] = BymlFloat(BymlGet(y, sn, "Z"), 1);
                        int wr = !strcmp(mode, "Write"); char en[VOX_MATN];
                        const char *mt = BymlStr(y, BymlGet(y, o, "MaterialType")); if (!mt || !mt[0] || !strcmp(mt, "Invalid")) mt = "Rock";
                        if (wr) snprintf(en, sizeof en, "Terrain: %.20s written (%.24s)", sdf, mt);
                        else snprintf(en, sizeof en, "Not applied: %.20s %.20s (cuts terrain)", sdf, mode);
                        int had = p->nmat, e = VoxEntryNamed(p, en);
                        if (e >= 0 && e >= had && !wr) p->startHidden[e] = 1;
                        if (e >= 0 && wr && v->dkbNBoxMat < 16) { int k = 0; while (k < v->dkbNBoxMat && v->dkbBoxMat[k].e != e) k++;
                            if (k == v->dkbNBoxMat) { v->dkbBoxMat[k].e = e; if (!V3DkbSlot(v, BymlStr(y, BymlGet(y, o, "MaterialPresetKeyName")), mt, (int)BymlFloat(BymlGet(y, o, "MaterialTypeSlotId"), 0), v->dkbBoxMat[k].m, 48)) snprintf(v->dkbBoxMat[k].m, 48, "%s", mt); v->dkbNBoxMat++; } }
                        if (e >= 0) { if (!strcmp(sdf, "Cube")) V3DkbBoxPut(p, e, T, R, S); else V3DkbCylPut(p, e, T, R, S);   // (Sphere / HexPrism / others: a cylinder - OUR stand-in)
                            V3DkbNameMark(v, on, BymlStr(y, BymlGet(y, o, "DisplayName")), en); v->dkbObj++; v->dkbVoxEd++; }
                        continue;
                    }
                    if (!strcmp(pc, "VoxelFixMapParts") && !V3BymlBool(y, o, "IsEraser", 0)) goto take;
                }
                if (!pc || strcmp(pc, "VoxelFixMapParts") || !V3BymlBool(y, o, "IsCreateActor", 0) || V3BymlBool(y, o, "IsEraser", 0)) continue;
            }
            take:
            if ((!strncmp(on, "Bananamond", 10) && strncmp(on, "BananamondChip", 14)) || !strncmp(on, "Fossil", 6)) continue;
            if (!mn || !*mn || strchr(mn, '/') || strchr(mn, '.') || V3NonAscii(mn)) mn = on;   // (.331: a Japanese ModelName - SL10's DoorOneWay..., user .330: listed by it - the ObjectName instead)
            if (!strcmp(on, "BananamondChipRandomPut")) mn = "BananamondChip";   // (its pack has no model: it makes a BananamondChip there, .299)
            if (strstr(mn, "ManualPlacement") || strstr(on, "ManualPlacement")) continue;
            if (v->dkbSurfFile && !strncmp(on, "Placeholder", 11)) continue;   // (in the ProceduralPlacement file, drawn from there)   // (editor-only guides: yellow cylinders with Japanese text, user .268)
            a[n].nm = mn; a[n].on = on; a[n].o = o; a[n].voidA = 0; n++;
        }
    }
    nTop = n;
    {   int nl0 = n;                                              // + the objects only inside others' Links (any list's objects)
        for (int l = 0; l < VOXL; l++) { BymlNode lst = BymlGet(y, sc, lists[l]);
            for (int i = 0; i < BymlCount(y, lst); i++) V3DkbLinkedObjs(y, BymlAt(y, lst, i), &gs, &a, &n, &cap, 0); }
        for (int i = nl0; i < n; ) {                              // the same filters as the listed ones
            const char *on = a[i].on, *mn = a[i].nm; int drop = 0;
            if ((!strncmp(on, "Bananamond", 10) && strncmp(on, "BananamondChip", 14)) || !strncmp(on, "Fossil", 6)) drop = 1;
            if (!mn || !*mn || strchr(mn, '/') || strchr(mn, '.') || V3NonAscii(mn)) mn = on;   // (.331: a Japanese ModelName - SL10's DoorOneWay..., user .330: listed by it - the ObjectName instead)
            if (!strcmp(on, "BananamondChipRandomPut")) mn = "BananamondChip";
            if (strstr(mn, "ManualPlacement") || strstr(on, "ManualPlacement")) drop = 1;
            if (v->dkbSurfFile && !strncmp(on, "Placeholder", 11)) drop = 1;
            if (drop) { a[i] = a[--n]; continue; }
            a[i].nm = mn; i++;
        }
        v->dkbLinkedObj = n - nl0;
    }
    (void)nTop; free(gs.k);
    /* before / after pairs (user 16:08: Hilltop's banana rock drawn plain bedrock, not purple): an object that appears when a
       switch turns on (its Links: SwitchAppear / SwitchSaveAppear - HillLevelModel04, "bedrock banana rock") in the same spot
       as one that the switch removes (SwitchKill / SwitchSaveKill - HillLevelModel05, "...(ボイド化)", Void-covered): the
       layer as it starts has the second; the first is left out. Things that only appear later with nothing in their
       place (DK Island's zip lines, Void, Rambi) are still drawn */
    for (int i = 0; i < n; i++) {                                 // the parts a Void peg covers (by Guid: 2 of Hilltop's are also
        BymlNode vl = BymlGet(y, BymlGet(y, a[i].o, "Links"), "VoidMaterialAreaParts");   //  in another object's VoxelArrange link)
        for (int j = 0; j < BymlCount(y, vl); j++) { const char *g = BymlStr(y, BymlGet(y, BymlAt(y, vl, j), "Guid")); if (!g) continue;
            for (int k = 0; k < n; k++) { const char *gk = BymlStr(y, BymlGet(y, a[k].o, "Guid")); if (gk && !strcmp(gk, g)) a[k].voidA = 1; } }
    }
    for (int i = 0; i < n; i++) {
        BymlNode Li = BymlGet(y, a[i].o, "Links");
        if (BymlGet(y, Li, "SwitchAppear").type != 0xC0 && BymlGet(y, Li, "SwitchSaveAppear").type != 0xC0) continue;
        float Ti[3]; V3BymlVec(y, a[i].o, "Translate", Ti); int drop = 0;
        for (int k = 0; k < n && !drop; k++) {
            if (k == i) continue;
            BymlNode Lk = BymlGet(y, a[k].o, "Links");
            if (BymlGet(y, Lk, "SwitchKill").type != 0xC0 && BymlGet(y, Lk, "SwitchSaveKill").type != 0xC0) continue;
            float Tk[3]; V3BymlVec(y, a[k].o, "Translate", Tk);
            if (fabsf(Ti[0] - Tk[0]) < 0.5f && fabsf(Ti[1] - Tk[1]) < 0.5f && fabsf(Ti[2] - Tk[2]) < 0.5f) drop = 1;
        }
        if (drop) { a[i] = a[--n]; i--; }
    }
    /* talking NPCs placed several times in one spot, one per point in the story (DK Island's Void: Npc2KongTalkerVoidSad
       for VoidKongIslandLevel1, Npc2KongTalkerVoid for Level2 and Level4 - turned round, at 0, 14.2, 641.5; the game shows
       one at a time - user 17:53: drawn as three at once): only the latest one is kept - the highest Level number in its
       EventFileParamPath (Level4, facing north). Which one to keep is OUR choice */
    for (int i = 0; i < n; i++) {
        if (!a[i].on || strncmp(a[i].on, "Npc", 3)) continue;
        float Ti[3]; V3BymlVec(y, a[i].o, "Translate", Ti);
        for (int k = i + 1; k < n; k++) {
            if (!a[k].on || strncmp(a[k].on, "Npc", 3)) continue;
            float Tk[3]; V3BymlVec(y, a[k].o, "Translate", Tk);
            if (fabsf(Ti[0] - Tk[0]) > 0.5f || fabsf(Ti[1] - Tk[1]) > 0.5f || fabsf(Ti[2] - Tk[2]) > 0.5f) continue;
            const char *ei = BymlStr(y, BymlGet(y, a[i].o, "EventFileParamPath")), *ek = BymlStr(y, BymlGet(y, a[k].o, "EventFileParamPath"));
            if (!ei || !ek) continue;
            const char *li = strstr(ei, "Level"), *lk = strstr(ek, "Level");
            int ni = li ? atoi(li + 5) : 0, nk = lk ? atoi(lk + 5) : 0;
            if (nk > ni) { a[i] = a[k]; memcpy(Ti, Tk, sizeof Ti); }      // (the later one takes i's place)
            a[k] = a[--n]; k = i;                                          // (k dropped; look through the rest again)
        }
    }
    qsort(a, (size_t)n, sizeof *a, V3DkbObjCmp);
    if (!V3DkbNeedTex(p)) { free(a); return; }
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
    int kinds = 0; for (int i = 0; i < n; ) { int j = i; while (j < n && !strcmp(a[j].nm, a[i].nm)) j++; kinds++; i = j; }
    g_nmfit = 0;
    for (int i = 0; i < n && !v->cancel; ) {
        int j = i; while (j < n && !strcmp(a[j].nm, a[i].nm)) j++;
        if (a[i].on) { char fa[48]; V3FitList fl; V3ActorFitAll(v, a[i].on, fa, sizeof fa, &fl);
            if (fl.n > 0) { char am[64], an[2][64]; int na = 0; V3ActorModel(v, a[i].on, am, an, &na);
                for (int f = 0; f < fl.n && g_nmfit < 256; f++) { V3MdlFit *g = &g_mfit[g_nmfit++];
                    snprintf(g->mdl, 64, "%s", am); snprintf(g->mat, 48, "%s", fl.mat[f]); snprintf(g->vm, 48, "%s", fl.vm[f]); } } }
        i = j;
    }
    int kd = 0;
    V3DkbMdl npcEye; memset(&npcEye, 0, sizeof npcEye); int npcEyeOk = 0;   // (the live voxel NPCs' eyes: loaded once)
    for (int i = 0; i < n && !v->cancel; ) {
        int j = i; while (j < n && !strcmp(a[j].nm, a[i].nm)) j++;
        const char *nm = a[i].nm; kd++;
        char kParam[48]; V3PackMatParam(v, a[i].on, kParam); v->dkbDummyMat[0] = 0;   // (.326: which placement setting fills its Dummy layers)
        wchar_t st[200]; swprintf(st, 200, L"Placing the objects (%d of %d kinds)...", kd, kinds); V3Stage(v, st, 600 + 230L * kd / (kinds ? kinds : 1));
        wchar_t mp[1300]; int found = 0;
        for (int r = 0; r < nr && !found; r++) { swprintf(mp, 1300, L"%ls\\Model\\%hs.%hs.bfres.zs", roots[r], nm, nm); found = GetFileAttributesW(mp) != INVALID_FILE_ATTRIBUTES; }
        if (!found) {                                          // the actor's own settings: Pack\Actor\<ObjectName>.pack.zs ModelArcName
            char am[64], an[2][64]; int na = 0; V3ActorModel(v, a[i].on, am, an, &na);
            if (!strncmp(am, "Template", 8)) am[0] = 0;        // (TemplateVoxelRotateMapParts...: a stand-in - the part is generated)
            for (int r = 0; r < nr && !found && am[0]; r++) { swprintf(mp, 1300, L"%ls\\Model\\%hs.%hs.bfres.zs", roots[r], am, am); found = GetFileAttributesW(mp) != INVALID_FILE_ATTRIBUTES; }
        }
        /* (.323: the lighting switches - GraphicsEnvChangeObj, DemoGraphicsEnvChangeObj, "グラフィックス環境書き換えオブジェ" =
            graphics environment rewrite object: they change the lighting, nothing to see; the model their pack names is an
            editor marker - user .322: an untextured prism at Ingot Isle's 0, 0, 0. Listed as No model: Logic only - our reading) */
        const char *pcE = BymlStr(y, BymlGet(y, a[i].o, "ParameterClassName"));
        int envObj = pcE && strstr(pcE, "GraphicsEnvChange") != NULL;
        if (envObj) found = 0;
        if (found && V3PackVoxOnly(v, a[i].on)) found = 0;
        /* (.332) the elder's stone statue (StoneStatue, 長老（石像）: its pack names no model - the game loads it some other way).
           The Lagoon's elder is Elder Kong (user): his model, ElderKong, with his own textures (.333: the game shows him fully
           coloured, not stone - user .332) */
        int stoneStatue = 0;
        if (!found && !strcmp(a[i].on, "StoneStatue"))
            for (int r = 0; r < nr && !found; r++) { swprintf(mp, 1300, L"%ls\\Model\\ElderKong.ElderKong.bfres.zs", roots[r]); found = stoneStatue = GetFileAttributesW(mp) != INVALID_FILE_ATTRIBUTES; }
        VoxPart *m = NULL; int isVox = 0, isBox = 0; VoxMesh vm; memset(&vm, 0, sizeof vm); float vhalf[3] = { 0, 0, 0 };
        if (found) { m = (VoxPart *)calloc(1, sizeof(VoxPart)); if (m && (!VoxLoadBfres(m, mp) || !m->nti || !m->ntv)) { VoxFreePart(m); free(m); m = NULL; } }
        // a voxel object: ObjectData\\Voxel\\<name>.alsarc.zs (its grid in Voxel\\Geometry\\<name>.alsarc.zs), else the voxel
        // parts the actor's pack names (Component\\VoxelParts: VoxelPartsMap.*.Geometry - LevelCommonParts46 -> 46A + 46B)
        V3VoxK vk; memset(&vk, 0, sizeof vk); char npcShape[64] = "";
        int primOverVox = 0;
        if (!m && !envObj) {
            char gn[4][64]; int ng = 0;
            snprintf(gn[ng++], 64, "%s", nm);
            /* (.352) a pack whose voxel part is generated (InitShapeType Primitive) while a voxel object of the same name is also
               in the dump (WildLevelFragmentRotateParts00 / 01, the Canyon's and the Divide's turning rock pillars - VoxelParts
               "PrimitiveType": "Cylinder", label 回転破片壊れパーツ000（未使用） = rotating fragment part (unused); their
               Rock064.vgeob is a stand-in 10 / 20 m wide and 15 m tall): the game makes the cylinder from the placement's Scale,
               but the stand-in was drawn scaled by it - 85 m wide, 180 m tall (user 18:40, "giant cylinders"). Now the
               generated cylinder: Scale in size (8.5 x 12 x 8.5 = 8.5 m across, 12 m tall), standing on the placement point
               as the stand-in does (its grid starts at y 0) - the size reading is OURS, as for the other primitive shapes */
            { char g2[4][64]; int pr = 0; int n2 = V3DkbPackGeoms(v, a[i].on, g2, 4, &pr); if (n2 != -1 && pr) primOverVox = pr; }
            if (primOverVox) isBox = primOverVox;
            else if (!V3DkbVoxLoad(v, roots, nr, gn[0], &vk, 0)) {
                int prim = 0; ng = V3DkbPackGeoms(v, a[i].on, gn, 4, &prim);
                if (ng == -1) {                                // a voxel NPC: its shape's body, else the default body
                    snprintf(npcShape, sizeof npcShape, "%s", gn[0]);
                    if (!V3DkbVoxLoad(v, roots, nr, gn[0], &vk, 1) && !V3DkbVoxDir(v, roots, nr, gn[0], &vk)) { V3DkbVoxLoad(v, roots, nr, "VoxelBodyDefault", &vk, 1); snprintf(npcShape, sizeof npcShape, "VoxelBodyDefault"); }
                } else {                                       // (voxel NPCs without a shape of their own - Npc2VoxelTalkerDefault /
                    // Horizontal: the body their VoxelParts names - stand on their place too; centred they were half buried, .282)
                    int npc = a[i].on && strncmp(a[i].on, "Npc", 3) == 0;
                    for (int g = 0; g < ng; g++) V3DkbVoxLoad(v, roots, nr, gn[g], &vk, npc);
                    if (npc && ng > 0 && !strncmp(gn[0], "VoxelBody", 9)) snprintf(npcShape, sizeof npcShape, "%s", gn[0]);
                }
                if (!vk.n && prim) isBox = prim;                // a generated shape (InitShapeType Primitive): a box / cylinder the size of Scale
            }
            if (vk.n) isVox = 1;
        }
        if (isBox) {
            for (int q = i; q < j && !v->cancel; q++) {
                float T[3], R[3], S[3]; V3BymlVec(y, a[q].o, "Translate", T); V3BymlVec(y, a[q].o, "Rotate", R);
                BymlNode sn = BymlGet(y, a[q].o, "Scale");
                S[0] = BymlFloat(BymlGet(y, sn, "X"), 1); S[1] = BymlFloat(BymlGet(y, sn, "Y"), 1); S[2] = BymlFloat(BymlGet(y, sn, "Z"), 1);
                const char *mt = BymlStr(y, BymlGet(y, a[q].o, "MaterialType"));
                if (!mt || !mt[0] || !strcmp(mt, "Invalid")) mt = BymlStr(y, BymlGet(y, a[q].o, "MatName_Type"));   // (HandSlapVoxelObj's key for it)
                if (!mt || !mt[0] || !strcmp(mt, "Invalid")) mt = "Rock";
                char en[VOX_MATN]; snprintf(en, sizeof en, "Object: %.50s", nm);   // (its own entry; coloured as its material)
                /* (.359) boxes of one kind in different materials (the Racing layer's start / finish line: 32 glass cubes,
                   LevelCommonParts33, "generic glass (cube)", MaterialType Crystal slot 1 / 2 alternating - a checkerboard; user
                   22:28: one untextured block): every box took the first one's material. Now one entry per material when they
                   differ, "Object: <name> (<material>)" */
                {   char vq[48] = "", v0[48] = "";
                    const char *pk = BymlStr(y, BymlGet(y, a[q].o, "MaterialPresetKeyName")), *pk0 = BymlStr(y, BymlGet(y, a[i].o, "MaterialPresetKeyName"));
                    const char *m0 = BymlStr(y, BymlGet(y, a[i].o, "MaterialType"));
                    if (m0 && m0[0] && strcmp(m0, "Invalid") && mt && strcmp(mt, "Rock")
                        && V3DkbSlot(v, pk, mt, (int)BymlFloat(BymlGet(y, a[q].o, "MaterialTypeSlotId"), 0), vq, sizeof vq)
                        && V3DkbSlot(v, pk0, m0, (int)BymlFloat(BymlGet(y, a[i].o, "MaterialTypeSlotId"), 0), v0, sizeof v0)) {
                        int differ = strcmp(vq, v0) != 0;
                        for (int w = i + 1; w < j && !differ; w++) { char vw[48] = ""; const char *mw = BymlStr(y, BymlGet(y, a[w].o, "MaterialType"));
                            if (mw && V3DkbSlot(v, BymlStr(y, BymlGet(y, a[w].o, "MaterialPresetKeyName")), mw, (int)BymlFloat(BymlGet(y, a[w].o, "MaterialTypeSlotId"), 0), vw, sizeof vw) && strcmp(vw, v0)) differ = 1; }
                        if (differ) snprintf(en, sizeof en, "Object: %.30s (%.30s)", nm, vq);
                    } }
                char gvm[48] = "";   /* UseGroundMaterial (HandSlapVoxelObj, user .307: very grey): the ground's voxel material under it -
                                        its own entry per material, "Object: <name> (<material>)" */
                if (BymlBool(BymlGet(y, a[q].o, "UseGroundMaterial"), 0)) {
                    int ge = V3DkbGroundEnt(p, T[0], T[2], T[1] + 1.0f + S[1], 40.0f);
                    if (ge >= 0) { const char *c = strrchr(p->matName[ge], ':'); if (c) { snprintf(gvm, sizeof gvm, "%s", c + 2); { char *sp = strchr(gvm, ' '); if (sp) *sp = 0; } snprintf(en, sizeof en, "Object: %.30s (%.30s)", nm, gvm); } } }
                int e = VoxEntryNamed(p, en); V3DkbNameMark(v, a[q].on, BymlStr(y, BymlGet(y, a[q].o, "DisplayName")), en);
                if (e >= 0 && v->dkbNBoxMat < 16) { int k = 0; while (k < v->dkbNBoxMat && v->dkbBoxMat[k].e != e) k++;
                    if (k == v->dkbNBoxMat && gvm[0]) { v->dkbBoxMat[k].e = e; snprintf(v->dkbBoxMat[k].m, 48, "%s", gvm); v->dkbNBoxMat++; }
                    else if (k == v->dkbNBoxMat) { v->dkbBoxMat[k].e = e; if (!V3DkbSlot(v, BymlStr(y, BymlGet(y, a[q].o, "MaterialPresetKeyName")), mt, (int)BymlFloat(BymlGet(y, a[q].o, "MaterialTypeSlotId"), 0), v->dkbBoxMat[k].m, 48)) snprintf(v->dkbBoxMat[k].m, 48, "%s", mt); v->dkbNBoxMat++; } }
                if (e >= 0) p->matCount[e]++;
                if (primOverVox) { float M2[9]; VoxRotDeg(R, M2); for (int c = 0; c < 3; c++) T[c] += M2[c * 3 + 1] * 0.5f * S[1]; }   // (standing on its point)
                if (isBox == 2) V3DkbCylPut(p, e, T, R, S); else V3DkbBoxPut(p, e, T, R, S);
                v->dkbObj++;
            }
            v->dkbObjModels++; i = j; continue;
        }
        (void)vm; (void)vhalf;
        if (!m && !isVox && strstr(nm, "WaterVoxelFlow")) {    // the waterfalls: water cylinders (see V3DkbFallPut) - placed last,
            for (int q = i; q < j && nFall < 64; q++) { fallQ[nFall] = q; snprintf(fallNm[nFall], 64, "%s", nm); nFall++; }   // once every rock / model is in
            v->dkbObjModels++; i = j; continue;
        }
        if (!m && !isVox && !strcmp(nm, "MoneyRush")) {         // glittering spots (see V3DkbStarPut)
            int e = VoxEntryNamed(p, "Object: MoneyRush (glittering spot)");
            for (int q = i; q < j && e >= 0; q++) { float T[3]; V3BymlVec(y, a[q].o, "Translate", T); V3DkbStarPut(p, e, T, 2.0f);
                V3DkbNameMark(v, a[q].on, BymlStr(y, BymlGet(y, a[q].o, "DisplayName")), "Object: MoneyRush (glittering spot)"); v->dkbObj++; }
            v->dkbObjModels++; i = j; continue;
        }
        if (!m && !isVox && !strncmp(nm, "VoxelMoneyRail", 14)) {   // gold veins: a voxel part sized by the game's code along its rail
            int cry = strstr(nm, "Crystal") != NULL;              //  (Links.GraphRail[].Edges[].ControlPoints) - drawn as a bar along the
            char en[VOX_MATN]; snprintf(en, sizeof en, "Object: %s (%s)", nm, cry ? "crystal vein" : "gold vein");   // line, 1.5 m square (OUR guess)
            int e = VoxEntryNamed(p, en), segs = 0;
            for (int q = i; q < j && e >= 0; q++) {
                BymlNode gr = BymlGet(y, BymlGet(y, a[q].o, "Links"), "GraphRail");
                for (int g = 0; g < BymlCount(y, gr); g++) { BymlNode ed = BymlGet(y, BymlAt(y, gr, g), "Edges");
                    for (int k = 0; k < BymlCount(y, ed); k++) { BymlNode cp = BymlGet(y, BymlAt(y, ed, k), "ControlPoints"); int nc = BymlCount(y, cp);
                        for (int c = 0; c + 1 < nc; c++) { float A[3], B[3]; BymlNode p0 = BymlAt(y, cp, c), p1 = BymlAt(y, cp, c + 1);
                            A[0] = BymlFloat(BymlGet(y, p0, "X"), 0); A[1] = BymlFloat(BymlGet(y, p0, "Y"), 0); A[2] = BymlFloat(BymlGet(y, p0, "Z"), 0);
                            B[0] = BymlFloat(BymlGet(y, p1, "X"), 0); B[1] = BymlFloat(BymlGet(y, p1, "Y"), 0); B[2] = BymlFloat(BymlGet(y, p1, "Z"), 0);
                            V3DkbBeamPut(p, e, A, B, 0.75f); segs++; } } }
                V3DkbNameMark(v, a[q].on, BymlStr(y, BymlGet(y, a[q].o, "DisplayName")), en); v->dkbObj++;
            }
            if (segs) { v->dkbObjModels++; i = j; continue; }
        }
        if (!m && !isVox) {
            v->dkbNoModel += j - i; v->dkbNoModelKinds++;
            size_t L = strlen(v->dkbNoModelEx); if (L < 150) snprintf(v->dkbNoModelEx + L, sizeof v->dkbNoModelEx - L, "%s%s", L ? ", " : "", nm);
            const char *nk = envObj ? "Logic only" : V3DkbNoModelKind(v, a[i].on);   // ("No model: Logic only: MissionPoint" - a sub-group each)
            for (int q = i; q < j; q++) {                      // drawn later as grey boxes, "No model: <kind>: <name>" (unticked at first)
                if (v->dkbNm >= v->dkbNmCap) { int c = v->dkbNmCap ? v->dkbNmCap * 2 : 128; void *t = realloc(v->dkbNmPt, (size_t)c * sizeof *v->dkbNmPt); if (!t) break; v->dkbNmPt = t; v->dkbNmCap = c; }
                V3BymlVec(y, a[q].o, "Translate", v->dkbNmPt[v->dkbNm].T); snprintf(v->dkbNmPt[v->dkbNm].nm, 64, "%s: %s", nk, nm); v->dkbNm++;
                { char en0[VOX_MATN]; snprintf(en0, sizeof en0, "No model: %.53s", v->dkbNmPt[v->dkbNm - 1].nm); V3DkbNameMark(v, a[q].on, BymlStr(y, BymlGet(y, a[q].o, "DisplayName")), en0); }
            }
            i = j; continue;
        }
        if (isVox) {                                           // placed with its grid's bottom centre at Translate (Hill's houses stand on it)
            for (int q = i; q < j && !v->cancel; q++) {
                V3PlaceMat(v, y, a[q].o, kParam, v->dkbDummyMat, sizeof v->dkbDummyMat);
                float T[3], R[3], S[3]; V3BymlVec(y, a[q].o, "Translate", T); V3BymlVec(y, a[q].o, "Rotate", R);
                BymlNode sn = BymlGet(y, a[q].o, "Scale");
                S[0] = BymlFloat(BymlGet(y, sn, "X"), 1); S[1] = BymlFloat(BymlGet(y, sn, "Y"), 1); S[2] = BymlFloat(BymlGet(y, sn, "Z"), 1);
                // its materials: the object's own layers (Soil_Type_00 -> Material: Dirt...), or one placement material
                const char *mt = BymlStr(y, BymlGet(y, a[q].o, "MaterialType"));
                int own = V3BymlBool(y, a[q].o, "UseMaterialFromVoxelBinary", 1) || !mt || !strcmp(mt, "Invalid") || !mt[0];
                char pm[48] = "";
                /* (.321: the parts a Void peg covers - VoidMaterialObj's Links.VoidMaterialAreaParts, Hilltop's LevelCommonParts34-38:
                    the game draws them in its Void material, Void000 (Voxel\VoxelMaterial\Void000.vmat.zs, label ボイド, texture
                    Void000_Alb - the purple circles) until the peg is freed; their own layers are BaseRock026 etc. User .320: dark.
                    The swap is done in the game's code; using Void000 for every layer of those parts is our reading) */
                if (a[q].voidA) {   /* (.322: they are volumes, not voxels - IsCreateActor false, "ボイド化エリアパーツ" = void-ify
                    area parts: the terrain inside them takes the Void look. Drawn as solid parts they stood up out of the ground,
                    user .321. Now: the voxel-material corners already placed (the terrain) that lie inside one of the part's
                    solid voxels, or 1 voxel from one, get Void000 - the 1-voxel margin is ours) */
                    int ve = VoxEntryNamed(p, "Material: Void: Void000"); float M[9]; VoxRotDeg(R, M); size_t nTri = 0;
                    for (int g = 0; g < vk.n && ve >= 0; g++) {
                        const V3VoxOne *o = &vk.k[g]; const VoxPart *vq = o->q; float lo[3], hi[3];
                        for (int c = 0; c < 3; c++) { lo[c] = 1e30f; hi[c] = -1e30f; }
                        for (int cx = 0; cx < 8; cx++) { float L[3], w[3];
                            for (int c = 0; c < 3; c++) L[c] = ((cx >> c) & 1 ? o->m.bmax[c] : o->m.bmin[c]) + o->m.centre[c] + o->org[c];
                            for (int c = 0; c < 3; c++) L[c] *= S[c];
                            for (int r = 0; r < 3; r++) { w[r] = M[r * 3] * L[0] + M[r * 3 + 1] * L[1] + M[r * 3 + 2] * L[2] + T[r];
                                if (w[r] < lo[r]) lo[r] = w[r]; if (w[r] > hi[r]) hi[r] = w[r]; } }
                        for (int c = 0; c < 3; c++) { float pad = 2 * vq->scale[c] * fabsf(S[c]) + 0.5f; lo[c] -= pad; hi[c] += pad; }
                        for (size_t i2 = 0; i2 < p->ntv; i2++) {          // (per corner, as the terrain's own materials)
                            int te = p->tvm[i2]; if (te == ve || te >= p->nmat || strncmp(p->matName[te], "Material: ", 10)) continue;
                            const float *w = p->tv + i2 * 3;
                            if (w[0] < lo[0] || w[0] > hi[0] || w[1] < lo[1] || w[1] > hi[1] || w[2] < lo[2] || w[2] > hi[2]) continue;
                            float d[3] = { w[0] - T[0], w[1] - T[1], w[2] - T[2] }, L[3]; int ix[3], hit = 0;
                            for (int c = 0; c < 3; c++) { L[c] = M[c] * d[0] + M[3 + c] * d[1] + M[6 + c] * d[2];
                                L[c] = S[c] != 0 ? L[c] / S[c] : 0; L[c] -= o->org[c];
                                ix[c] = (int)floorf(L[c] / (vq->scale[c] > 0 ? vq->scale[c] : 1) + 0.5f); }
                            for (int dz = -1; dz <= 1 && !hit; dz++) for (int dy = -1; dy <= 1 && !hit; dy++) for (int dx = -1; dx <= 1 && !hit; dx++) {
                                int f, mm; VoxAt(vq, NULL, ix[0] + dx, ix[1] + dy, ix[2] + dz, &f, &mm); if (f > 0) hit = 1; }
                            if (hit) { p->tvm[i2] = (uint16_t)ve; nTri++; }
                        }
                    }
                    if (nTri) for (size_t t = 0; t < p->nti; t++) { uint16_t e0 = p->tvm[p->ti[t * 3]]; if (e0 == ve) p->tmat[t] = e0; }
                    if (ve >= 0) p->matCount[ve] += nTri;
                    continue;
                }
                if (!own && !V3DkbSlot(v, BymlStr(y, BymlGet(y, a[q].o, "MaterialPresetKeyName")), mt, (int)BymlFloat(BymlGet(y, a[q].o, "MaterialTypeSlotId"), 0), pm, sizeof pm)) snprintf(pm, sizeof pm, "%s", mt);
                /* (.323) a conveyor's voxel parts (VoxelConveyorMapParts - Ingot Isle's GroundLevelConveyorParts00, コンベアパーツ：砂利 =
                   conveyor parts: gravel): the game sends a new copy every PartsInterval (10 m) from this point toward its next
                   key (Links KeyMoveNext) and takes it in at the far end - user .322: the channel was empty. Drawn standing
                   still, a copy every PartsInterval along the whole run (our reading: the belt as if full) */
                float Tc0[3] = { T[0], T[1], T[2] }, cDir[3] = { 0, 0, 0 }, cIv = 0; int nCopy = 1;
                {   const char *pc = BymlStr(y, BymlGet(y, a[q].o, "ParameterClassName"));
                    BymlNode kn = BymlGet(y, BymlGet(y, a[q].o, "Links"), "KeyMoveNext");
                    if (pc && !strcmp(pc, "VoxelConveyorMapParts") && BymlCount(y, kn) > 0) {
                        float T1[3]; V3BymlVec(y, BymlAt(y, kn, 0), "Translate", T1);
                        float L = sqrtf((T1[0] - T[0]) * (T1[0] - T[0]) + (T1[1] - T[1]) * (T1[1] - T[1]) + (T1[2] - T[2]) * (T1[2] - T[2]));
                        cIv = BymlFloat(BymlGet(y, a[q].o, "PartsInterval"), 0);
                        if (L > 0.1f && cIv > 0.5f) { for (int c = 0; c < 3; c++) cDir[c] = (T1[c] - T[c]) / L; nCopy = (int)(L / cIv) + 1; if (nCopy > 64) nCopy = 64; } } }
                for (int cp = 0; cp < nCopy; cp++) {
                for (int c = 0; c < 3; c++) T[c] = Tc0[c] + cDir[c] * cIv * cp;
                    size_t vxV0 = p->ntv; snprintf(v->dkbCurObj, sizeof v->dkbCurObj, "%s", a[q].on ? a[q].on : "");
                    for (int g = 0; g < vk.n; g++) {
                        V3VoxOne *o = &vk.k[g]; V3PaintUndo un; memset(&un, 0, sizeof un);
                        int nm0 = o->q->nmat; uint64_t mc0[256]; memcpy(mc0, o->q->matCount, sizeof mc0);
                        int pd = V3DkbRain(v, y, a[q].o, T, R, S, o, own ? NULL : pm, &un), ok = 1;
                        if (pd > 0) {                                  // its own surface, with the procedures' materials
                            V3VoxOne t2 = *o; memset(&t2.m, 0, sizeof t2.m);
                            if (VoxBuildMesh(o->q, &t2.m, 1, NULL, &v->cancel, NULL) && t2.m.nv) ok = V3DkbVoxPut(v, p, &t2, own ? NULL : pm, nm0, R, S, T);
                            else ok = V3DkbVoxPut(v, p, o, own ? NULL : pm, nm0, R, S, T);
                            VoxFreeMesh(&t2.m); v->dkbRained += pd;
                        } else ok = V3DkbVoxPut(v, p, o, own ? NULL : pm, nm0, R, S, T);
                        for (size_t k = un.n; k-- > 0;) o->q->mat[un.b[k]][un.i[k]] = un.old[k];
                        free(un.b); free(un.i); free(un.old); o->q->nmat = nm0; memcpy(o->q->matCount, mc0, sizeof mc0);
                        if (!ok) break;
                    }
                    { char vn[72]; snprintf(vn, sizeof vn, "%s (placed voxel part)", a[q].on); V3SrcMark(v, vxV0, p->ntv, vn, T); }
                }
                for (int c = 0; c < 3; c++) T[c] = Tc0[c];
                if (npcShape[0] && npcEyeOk >= 0) {
                    /* the live voxel NPCs' eyes (user 23:14: none drawn): the game adds them as a sub-actor (the pack's
                       SubActorParam: VoxelNPCEyeCenter, class VoxelNpcEyes, 両目 "both eyes"), at the body's bone
                       EyeCenter_<shape> in VoxelNPC's skeleton (Default: 3.71 m up, 1.04 m forward). Its eyelid set
                       Eyelid00 only (01-03 are other expressions, parked 3 m away in the file); the socket and lids
                       (Mt_Replace) in VoxelNPC000, the voxel NPC material the figures name for theirs */
                    if (!npcEyeOk) {
                        npcEyeOk = -1;
                        if (V3DkbMdlLoad(v, "VoxelNPCEyeCenter", NULL, roots, nr, &npcEye)) {
                            VoxPart *em = npcEye.m; uint16_t vs = V3DkbVmatTex(v, "VoxelNPC000");
                            for (int k = 0; k < 256 && k < em->nmat; k++) {
                                if (strstr(em->matName[k], "Eyelid0") && !strstr(em->matName[k], "Eyelid00")) em->startHidden[k] = 1;
                                if (strstr(em->matName[k], "Mt_Replace") && vs != 0xFFFF) { npcEye.slot[k] = vs; npcEye.fit[k] = 1; }
                            }
                            npcEye.keepT = 0; for (size_t t = 0; t < em->nti; t++) if (!(em->tmat && em->tmat[t] < 256 && em->startHidden[em->tmat[t]])) npcEye.keepT++;
                            npcEyeOk = 1;
                        }
                    }
                    BfM B; char bn[80]; const char *sh = npcShape + 9; int haveB = 0;
                    if (!strcmp(sh, "ArrowLeft")) sh = "Arrow_L"; else if (!strcmp(sh, "ArrowRight")) sh = "Arrow_R";
                    snprintf(bn, sizeof bn, "EyeCenter_%s", sh);
                    haveB = V3BoneW(v, roots, nr, "VoxelNPC", bn, &B) || V3BoneW(v, roots, nr, "VoxelNPC", "EyeCenter", &B);
                    if (npcEyeOk > 0 && haveB) {
                        float Mp[9], Mf[9], Tf[3], one[3] = { 1, 1, 1 }; VoxRotDeg(R, Mp);
                        for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) Mf[r * 3 + c] = (Mp[r * 3] * B.m[0][c] * S[0] + Mp[r * 3 + 1] * B.m[1][c] * S[1] + Mp[r * 3 + 2] * B.m[2][c] * S[2]);
                        for (int r = 0; r < 3; r++) Tf[r] = T[r] + Mp[r * 3] * B.m[0][3] * S[0] + Mp[r * 3 + 1] * B.m[1][3] * S[1] + Mp[r * 3 + 2] * B.m[2][3] * S[2];
                        char en[VOX_MATN]; snprintf(en, sizeof en, "Object: %.40s (eyes)", nm);
                        int ee = VoxEntryNamed(p, en);
                        if (ee >= 0) { V3DkbMdlPut(p, &npcEye, ee, Mf, one, Tf); V3DkbNameMark(v, "VoxelNPCEyeCenter", "両目", en); }
                    }
                }
                v->dkbObj++;
            }
            for (int g = 0; g < vk.n; g++) { VoxFreeMesh(&vk.k[g].m); VoxFreePart(vk.k[g].q); free(vk.k[g].q); }
            v->dkbObjModels++;
            i = j; continue;
        }
        /* a stand-in model: every part named "Dummy__..." (HillLevelModel06, "丘：天井の雲00" = hill: ceiling clouds 00 - a 1 m
           cube 500 m under the layer carrying the cloud material Mt_Cloud00 and WildLevelCommonRainbowCloud01 textures;
           our reading: it brings the material into the stage for the game's cloud drawing, and is never seen). Named as
           a material holder, unticked at first (user 01:07) */
        int dummy = m && m->nmat > 0, dummyCloud = 0;
        for (int k = 0; m && k < m->nmat && k < 256; k++) { if (strncmp(m->matName[k], "Dummy__", 7)) dummy = 0; if (strstr(m->matName[k], "Cloud")) dummyCloud = 1; }
        // ("Dummy__" is only the shape's name: DK Island's ship lamp IslandLevelDecoModel150, anchor IslandLevelModel13 and
        //  mine sign IslandLevelBlowBreakParts15 are single "Dummy__Mt_..." parts with real textures, 2.5-22 m - user .298.
        //  A stand-in is also tiny: at most 2 m across, like HillLevelModel06's 1 m cube)
        if (dummy && m->ntv) { float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
            for (size_t q = 0; q < m->ntv; q++) for (int c = 0; c < 3; c++) { float w = m->tv[q * 3 + c]; if (w < lo[c]) lo[c] = w; if (w > hi[c]) hi[c] = w; }
            if (hi[0] - lo[0] > 2 || hi[1] - lo[1] > 2 || hi[2] - lo[2] > 2) dummy = 0; }
        char en[VOX_MATN];
        if (dummy) snprintf(en, sizeof en, "Object: %.24s (%smaterial holder)", nm, dummyCloud ? "cloud " : "");
        else snprintf(en, sizeof en, "Object: %.54s", nm);
        int had = p->nmat, e = VoxEntryNamed(p, en);
        // the layer's backdrop (a far DistantView disc, a model in the sky): unticked at first, and left out of the view's
        // first framing (user .273: HillLevelDistantView00, HillLevelModel07 at height 1750)
        if (e >= had && e >= 0) {
            float T0[3]; V3BymlVec(y, a[i].o, "Translate", T0);
            int isFar = T0[1] > v->dkbFieldHi[1] + 300 || T0[1] < v->dkbFieldLo[1] - 300 || T0[0] > v->dkbFieldHi[0] + 600 || T0[0] < v->dkbFieldLo[0] - 600 || T0[2] > v->dkbFieldHi[2] + 600 || T0[2] < v->dkbFieldLo[2] - 600;
            if (strstr(nm, "DistantView") || (isFar && v->dkbFieldHi[0] > v->dkbFieldLo[0])) p->startHidden[e] = 1;
            int shadow = 0, other = 0, puddle = 0;
            for (int k = 0; k < m->nmat; k++) { if (strstr(m->matName[k], "Mt_Shadow")) shadow = 1; else if (!(k < 256 && m->startHidden[k])) other = 1; if (strstr(m->matName[k], "Mt_Puddle")) puddle = 1; }
            // unticked at first: a fake shadow (HillLevelModel09 - all Mt_Shadow). A model with a shadow part AND other parts
            // (user 11:25: IslandLevelDecoModel150, IslandLevelModel13, IslandLevelBlowBreakParts15 were unticked) stays
            // ticked - only its shadow part is left out (below)
            if ((shadow && !other) || dummy) p->startHidden[e] = 1;
            /* (.326) a battle barrier (BarrierWallZain, バリア壁【ザイン戦】 = barrier wall [Zain battle]: a wall round the whole arena,
               no colour texture, put up by a switch - Links SwitchAppear - when the fight starts; user .325: an untextured wall
               boxing the area in): unticked at first - the layer as you arrive has none. Tick it to see where it goes */
            if (!strncmp(a[i].on, "BarrierWall", 11) && BymlCount(y, BymlGet(y, BymlGet(y, a[i].o, "Links"), "SwitchAppear")) > 0) p->startHidden[e] = 1;
            /* (.332) the pause screen's 3D map pieces (SL100's LakeLevelModel51 / 63 / 117, "F1 / F3 / F2の仕切り（3Dマップ）" = floor
               partition (3D map): flat planes between the sublayers, not seen while playing): unticked at first (user .331) */
            {   const char *dn = BymlStr(y, BymlGet(y, a[i].o, "DisplayName"));
                if (dn && (strstr(dn, "3Dマップ") || strstr(dn, "３Dマップ")) && strstr(dn, "仕切り")) p->startHidden[e] = 1;
                /* (.352) the same plates named "フロアNNの仕切" / "フロアの仕切り" (floor partition) without "3Dマップ" (SL300's
                   WildLevelModel86 / 87 / 88, user 18:40; Storm's StormLevelModel49-52, Radiance's DesertLevelModel101 / 102 /
                   104 / 107, Racing's RaceLevelModel15, DesertTrialFragmentParts00): unticked at first too. "フロア" is needed -
                   DK Island's ヴォイドの家（仕切り板）, the Void house's partition board, is a real wall */
                if (dn && strstr(dn, "フロア") && strstr(dn, "仕切")) p->startHidden[e] = 1;
                /* (.355) decals (ParameterClassName DecorationDecalMapParts - the Forest's ForestLevelDecorationDecalMapParts00,
                   原生林：年輪A01 = "primeval forest: tree rings A01", ProjectionDistance 4): the game projects the decal's
                   picture onto the surfaces within that distance; drawn as its own flat model it covered real surfaces
                   with a brown sheet (user 20:14). Unticked at first - tick it to see where a decal is */
                {   const char *pcD = BymlStr(y, BymlGet(y, a[i].o, "ParameterClassName"));
                    if (pcD && strstr(pcD, "DecorationDecal")) p->startHidden[e] = 1; } }   // (.334: only the partitions, 仕切り - LakeLevelModel116, "dungeon behind the elder (3D map)", is the rust on the containers, user .333)
            /* (.333) a model that is only a water sheet (SL100's LakeLevelModel52: one part, WaterSurface1, the water shader, no
               colour texture) where the layer's own water already is (user .332): unticked at first, like the partitions */
            {   int allW = m->nmat > 0; for (int k = 0; k < m->nmat; k++) if (!strstr(m->matName[k], "WaterSurface")) allW = 0;
                if (allW && !strstr(a[i].on, "WaterSurface")) p->startHidden[e] = 1; }
            // (the figures: ticked at first since .313 - user; unticked from 11:25 to .312)
            if (puddle && v->dkbNWaterE < 64) v->dkbWaterE[v->dkbNWaterE++] = e;   // puddles (water shader, no colour texture)
        }
        {   int sh = 0, ot = 0;                                   // a model with a fake-shadow part and other parts: the shadow part left out
            for (int k = 0; k < m->nmat && k < 256; k++) { if (strstr(m->matName[k], "Mt_Shadow")) sh = 1; else if (!m->startHidden[k]) ot = 1; }
            if (sh && ot) for (int k = 0; k < m->nmat && k < 256; k++) if (strstr(m->matName[k], "Mt_Shadow")) m->startHidden[k] = 1; }
        /* faces with every expression in the file at once (user 23:31: Rambi showed several eye stages, DixieKong's eyes
           closed): the model holds one shape per expression, named by it, and the game shows one. Kept: the open eyes -
           Rambi Pg_Eye (not Pg_EyeClose / Pg_EyeHalfClose / Pg_EyeSmile), DixieKong Eyelid_Fullopen (not Eyelid_Close /
           Halfopen / Anger / Sad) and her default head Pg_Head (not PursedMouth). Which expression to show is OUR choice */
        for (int k = 0; k < m->nmat && k < 256; k++) if (V3ExprPart(m->matName[k])) m->startHidden[k] = 1;
        /* (.327) cracks shown only as it breaks (KeyStand's Mt_Break: no textures, plain white, texture coordinates all 0 - the
           game shows no cracks until the key is turned, then they glow as it breaks apart; user .325 screenshots). They fill
           gaps cut in the body, so leaving them out left holes (user .326). Drawn as the body round them: each corner takes
           the texture coordinates of the nearest corner of a textured part, and that part's texture - OUR choice */
        for (int k = 0; k < m->nmat && k < 256; k++) { const char *mb = strstr(m->matName[k], "__Mt_Break");
            if (!mb || !(mb[10] == 0 || (mb[10] >= '0' && mb[10] <= '9')) || m->texAlb[k][0] || !m->tuv || !m->tmat) continue;
            unsigned char *isK = (unsigned char *)calloc(m->ntv + 1, 1), *isT = (unsigned char *)calloc(m->ntv + 1, 1); int src = -1;
            if (!isK || !isT) { free(isK); free(isT); continue; }
            for (size_t t = 0; t < m->nti; t++) { int pt = m->tmat[t];
                for (int c = 0; c < 3; c++) { uint32_t vi = m->ti[t * 3 + c]; if (vi >= m->ntv) continue;
                    if (pt == k) isK[vi] = 1; else if (pt < 256 && m->texAlb[pt][0] && m->texAlb[pt][0] != '*' && !m->startHidden[pt]) { isT[vi] = 1; if (src < 0) src = pt; } } }
            if (src >= 0) {
                for (size_t vi = 0; vi < m->ntv; vi++) if (isK[vi]) {
                    const float *P = m->tv + vi * 3; float bd = 1e30f; size_t bj = vi;
                    for (size_t wj = 0; wj < m->ntv; wj++) if (isT[wj]) { const float *Q = m->tv + wj * 3;
                        float d2 = (P[0] - Q[0]) * (P[0] - Q[0]) + (P[1] - Q[1]) * (P[1] - Q[1]) + (P[2] - Q[2]) * (P[2] - Q[2]); if (d2 < bd) { bd = d2; bj = wj; } }
                    m->tuv[vi * 2] = m->tuv[bj * 2]; m->tuv[vi * 2 + 1] = m->tuv[bj * 2 + 1]; }
                snprintf(m->texAlb[k], sizeof m->texAlb[k], "%s", m->texAlb[src]); m->texOpc[k][0] = 0; m->texClamp[k] = m->texClamp[src];
            }
            free(isK); free(isT); }
        {   /* (.324) a clear crystal's inner face (Debrischan: Inner__Mt_Body, just inside the see-through Outer__Mt_BodyOpc, the
               whole shell's size): drawn solid it hid the gold lump - user .323: "not see through". The game draws it through
               its crystal shader; not drawn here - OUR choice */
            int glass = 0; for (int k = 0; k < m->nmat && k < 256; k++) if (!strncmp(m->texAlb[k], "*Haze:", 6) && strstr(m->texAlb[k], "^40^")) glass = 1;
            if (glass) for (int k = 0; k < m->nmat && k < 256; k++) if (!strncmp(m->matName[k], "Inner__", 7)) m->startHidden[k] = 1; }
        float *growW = !strcmp(a[i].on ? a[i].on : "", "GrowNpc") ? V3GrowNpcPose(v, roots, nr, m) : NULL;   // (the tree NPC: grown)
        if (!growW) V3NpcWaitPose(v, roots, nr, a[i].on, m);   // (talking NPCs: their idle pose - eyes open)
        V3VoxK fruitK; memset(&fruitK, 0, sizeof fruitK); char fruitMat[48] = "", fragP[48]; int isFrag = 0;
        {   char fg[64]; if (V3PackVoxBody(v, a[i].on, fg, fruitMat, fragP)) {
                V3DkbVoxLoad(v, roots, nr, fg, &fruitK, 0); isFrag = fragP[47] == 1; fragP[47] = 0;
                if (fragP[46] == 1) {   // (.357) a fruit: its model's parts with no colour texture of their own are left out when its
                    fragP[46] = 0;       //  voxels loaded - the grey cube (user 21:11) - OUR reading: the voxels are the fruit
                    if (fruitK.n > 0) for (int k = 0; k < m->nmat && k < 256; k++)
                        if (!m->texAlb[k][0] || !strncmp(m->texAlb[k], "CommonDummyTexture", 18)) m->startHidden[k] = 1; }
                if (isFrag) {   // (centred on the model's Voxel_Attach joint - Debrischan's 0, 2.78, -1.35, the shell's middle)
                    int bj = -1; for (int b2 = 0; b2 < m->skN && m->skBindW; b2++) if (!strcmp(m->skName[b2], "Voxel_Attach")) bj = b2;
                    if (bj < 0) V3DkbVoxFree(&fruitK);
                    else for (int g = 0; g < fruitK.n; g++) { memcpy(fruitK.k[g].pre, m->skBindW + (size_t)bj * 12, 48); fruitK.k[g].hasPre = 1; }
                }
                // its cage decoration comes in six copies, one per cage material (Pg_Cage = the placement's material,
                // Pg_CageConcrete / Crystal / HardRubber / Light / SoftRubber): the game shows one - the placement's
                for (int k = 0; k < m->nmat && k < 256; k++) if (!strncmp(m->matName[k], "Pg_Cage", 7) && strncmp(m->matName[k], "Pg_Cage__", 9)) m->startHidden[k] = 1;
            } }
        // per model: its normals (its own, else from its faces), the triangles kept (not the far / spare versions), texture per part
        float *N = (float *)calloc(m->ntv * 3 + 3, sizeof(float)); uint16_t slot[256]; size_t keepT = 0;
        for (int k = 0; k < 256; k++) slot[k] = V3TexSlot(v, m, (unsigned)k);
        unsigned char fit[256]; V3DkbFitSlots(v, m, slot, fit);
        int nFitL = 0;
        { char fa[48]; V3FitList fl; V3ActorFitAll(v, a[i].on, fa, sizeof fa, &fl);   // all its parts in one voxel material (the hole: Rock131)
          { V3Pack pk0; if (V3OpenPack(v, a[i].on, &pk0)) { nFitL = fl.n; free(pk0.sarc); } else nFitL = -1; }
          uint16_t fs = fa[0] ? V3DkbVmatTex(v, fa) : 0xFFFF;
          // (only the parts marked for fitting - material_id 8: the hole's Mt_Hole03, not its haze discs Mt_Sky00 / 01 -
          //  when the model marks any; else all of them, as before)
          int anyMark = 0; for (int k = 0; k < 256 && k < m->nmat; k++) if (m->fitMark[k]) anyMark = 1;
          if (fs != 0xFFFF) for (int k = 0; k < 256 && k < m->nmat; k++) if (!anyMark || m->fitMark[k]) { slot[k] = fs; fit[k] = 1; }
          // the cloud sea: the distant view's flat 8.5 km disc at height -30 (part Buttom__Mt_Black, no texture - the game colours
          // it with its fog light); drawn a flat pale pink (our colour, from screenshots). (HillLevelModel08, its sub-model, is
          // the cloudy floor under the layer's own outline, 30-40 m down - it keeps its cloud pattern.)
          if (strstr(a[i].on, "DistantView")) { for (int k = 0; k < 256 && k < m->nmat; k++)
              if (strstr(m->matName[k], "Mt_Black")) { uint16_t cs2 = V3TexSlotName(v, !strncmp(a[i].on, "WildLevel", 9)
                      /* (.356) the Canyon's backdrops' Mt_Black / Mt_BlackRoof parts (WildLevelDistantView11, 荒野：底面の蓋00 =
                         Canyon: bottom lid - only 25 m; the cloud sea itself is WildLevelOnOffDistantView00's Mt_Black00, .357;
                         user 20:33: black, a sea of red-brown cloud in the game): a dusky red, through the cloud mask - OUR colours, from the user's screenshot */
                      ? "*Neon:CommonMapFallOutFieldTexture_Msk^7E2C3A^C8606E" : "*Neon:CommonMapFallOutFieldTexture_Msk^DFC6D4^DFC6D4"); if (cs2 != 0xFFFF) slot[k] = cs2;
                  // (the disc is at -30 in the files and the cloudy floor's top at -29: 1 m apart, they shimmered into each
                  //  other at a distance - the disc is drawn 3 m lower, at -33: OUR change; the game draws its distant view
                  //  in a pass of its own)
                  unsigned char *mv = (unsigned char *)calloc(m->ntv + 1, 1);
                  if (mv) { for (size_t t = 0; t < m->nti; t++) if (m->tmat && m->tmat[t] == k) for (int c = 0; c < 3; c++) mv[m->ti[t * 3 + c]] = 1;
                            for (size_t q2 = 0; q2 < m->ntv; q2++) if (mv[q2]) m->tv[q2 * 3 + 1] -= 3.0f; free(mv); } } }
          /* (.352) elsewhere a Mt_Black part with no colour texture (WildLevelModel23, SL302's floor 03 structure: pPlane1__Mt_Black01,
             no textures at all, and the cylinder cap pCylinder..__Mt_Black00, only the shared CommonMapFallOutFieldTexture mask /
             normal / dust - user 18:40: its top face untextured) drew white: drawn near-black, as the material's name says
             (the game's colour for it comes from its shader settings - the near-black is OUR colour) */
          else for (int k = 0; k < 256 && k < m->nmat; k++)
              if (strstr(m->matName[k], "Mt_Black") && !m->texAlb[k][0] && !fit[k]) { uint16_t cs3 = V3TexSlotName(v, "*Neon:CommonMapFallOutFieldTexture_Msk^141414^1E1E1E"); if (cs3 != 0xFFFF) slot[k] = cs3; }
          /* (.354) a part with no colour texture but a glow one (ForestLevelOnOffDistantView00's Cover__Mt_FarCeiling00: only
             ForestLevelOnOffDistantView00FarCeiling00_Emm - the Forest's sparkling green canopy-sky, drawn black / grey,
             user .353): its glow texture is what shows, brightened ("*Glow:"); and a far ring with no textures at all
             (its pCylinder581__Mt_FarAround02 - a grey band, user .353): left out, as the game's fog would hide it - OUR reading */
          /* (.354) SneakingManGolden (Hilltop): its body, Mt_Body, has no colour texture - only a normal map, a metalness of 0
             and SneakingManGoldenBody_Val, a grey detail texture (rings, wedges, cracks); its basecolor_const is white, so the
             colour is made in the game's shader. Drawn as that detail texture in dark bronze-brown, dark to light by its
             brightness (OUR colours, from the user's picture, 20:05: the creature is dark brown; the gold is the chip it
             carries; user 20:03: the head, neck and legs untextured) */
          /* (.357) the Canyon's ceiling clouds (WildLevelDistantView08, pSphere4__Mt_Body00 - a 7.9 km dome 760-1130 m up): their
             colour texture, WildLevelCommonRainbowCloud01_Alb, is rainbow blobs - the game recolours it in its shader (the
             material's const_color0 is red 1 0 0.02, const_color1 orange 1 0.53 0); drawn rainbow, user .356: in the game
             they're red-brown. Drawn between a dusky red and orange-brown - OUR colours */
          for (int k = 0; k < 256 && k < m->nmat; k++) if (strstr(m->texAlb[k], "RainbowCloud") && m->texAlb[k][0] != '*') {
              char rc[160]; snprintf(rc, sizeof rc, "*Neon:%s^5A1E1A^C8643A", m->texOpc[k][0] ? m->texOpc[k] : m->texAlb[k]);
              uint16_t cs6 = V3TexSlotName(v, rc); if (cs6 != 0xFFFF) slot[k] = cs6; }   // (by its opacity map - the cloud's thickness - when it has one: the rainbow's brightness is near-even)
          if (!strcmp(a[i].on, "SneakingManGolden"))
              for (int k = 0; k < 256 && k < m->nmat; k++) if (!m->texAlb[k][0] && strstr(m->matName[k], "Mt_Body")) {
                  uint16_t cs5 = V3TexSlotName(v, "*Neon:SneakingManGoldenBody_Val^1A110B^6B4A33"); if (cs5 != 0xFFFF) slot[k] = cs5; }
          for (int k = 0; k < 256 && k < m->nmat; k++) {
              if (fit[k]) continue;
              if (!m->texAlb[k][0] && m->texEmm[k][0]) { char gl[160]; snprintf(gl, sizeof gl, "*Glow:%s", m->texEmm[k]); uint16_t cs4 = V3TexSlotName(v, gl); if (cs4 != 0xFFFF) slot[k] = cs4; }
              else if (!m->texAlb[k][0] && !m->texOpc[k][0] && !m->texEmm[k][0] && strstr(m->matName[k], "Mt_FarAround")) m->startHidden[k] = 1;
          }
          /* (.358) a shadow-only shell: the Landfill's ArenaLevelModel00 has Wall_Shadow__Mt_WallShadow - no textures, wrapped round
             the whole tower (0-330 m) just outside its walls: it only casts the shadow, it isn't seen (user 21:57: the outside
             untextured). A part whose material name has "Shadow" and no textures at all is left out - OUR reading */
          for (int k = 0; k < 256 && k < m->nmat; k++)
              if (strstr(m->matName[k], "Shadow") && !m->texAlb[k][0] && !m->texOpc[k][0] && !m->texEmm[k][0]) m->startHidden[k] = 1;
          /* (.360) the Groove's plain parts (user 22:46, its info box): Mt_Shade (DoorChallengeCourse, SoundLevelModel00 - only a
             see-through map, black: a soft shade drawn over a wall) left out; lights with no textures (SoundLevelDistantView01's
             Mt_Light - "the record pedestal's light part", SoundLevelModel42's Mt_LightPlate00, SoundLevelModel00's Mt_FarPlate00,
             emission 0.7 grey) drawn a pale warm white; a record's edge with no texture (RecordPlayer's Mt_RecordSide) in its
             face's texture (Mt_RecordBody). All OUR readings */
          /* (.362) New Donk City's rising abyss (VoxelRisingAbyss -> model CityLevelModel20): pPlane1__Mt_Moya00 ("moya" = haze), a
             16 km sheet whose texture coordinates run 0-1 across the whole sheet - its texture (CityLevelModel20Moya00_Alb) once over
             16 km, stretched (user 00:05). The material's tex_mtx_albedo (scale 0.5) doesn't shrink it; the game must lay it on
             another way, not in the files. Repeated every 32 m instead - OUR GUESS */
          if (!strcmp(a[i].on, "VoxelRisingAbyss") && m->tuv && m->tmat) {
              unsigned char *mv = (unsigned char *)calloc(m->ntv + 1, 1);
              if (mv) { for (size_t t = 0; t < m->nti; t++) { unsigned k = m->tmat[t]; if (k < 256 && strstr(m->matName[k], "Mt_Moya")) for (int c = 0; c < 3; c++) mv[m->ti[t * 3 + c]] = 1; }
                        float lo = 1e30f, hi = -1e30f; for (size_t q2 = 0; q2 < m->ntv; q2++) if (mv[q2]) { float x = m->tv[q2 * 3]; if (x < lo) lo = x; if (x > hi) hi = x; }
                        float span = hi - lo; float f = span > 64 ? span / 32.0f : 1;
                        for (size_t q2 = 0; q2 < m->ntv; q2++) if (mv[q2] && fabsf(m->tuv[q2 * 2]) <= 1.01f) { m->tuv[q2 * 2] *= f; m->tuv[q2 * 2 + 1] *= f; }
                        free(mv); } }
          for (int k = 0; k < 256 && k < m->nmat; k++) {
              if (m->texAlb[k][0]) continue;   // (these were taken for voxel-material parts - fit - by their names: no longer)
              const char *mt = strstr(m->matName[k], "__"); mt = mt ? mt + 2 : m->matName[k];
              if (!strncmp(mt, "Mt_Shade", 8)) { m->startHidden[k] = 1; fit[k] = 0; }
              else if (!m->texEmm[k][0] && (!strcmp(mt, "Mt_Light") || !strncmp(mt, "Mt_LightPlate", 13) || !strncmp(mt, "Mt_FarPlate", 11))) {
                  uint16_t cl = V3TexSlotName(v, "*Col:FFF4DC"); if (cl != 0xFFFF) { slot[k] = cl; fit[k] = 0; } }
              /* (.361) the Feast's boiling oil (MeltLevelOilSurface00-06, Mt_OilSurface00: no colour texture, the pack fits it to
                 HotOil000 with DisableTextureFitting): its material's basecolor_const 0.91 0.55 0.05 -> sRGB F4C43F, the golden
                 yellow of the user's screenshot (23:18) - the game's colour, drawn solid */
              else if (!strncmp(mt, "Mt_OilSurface", 13)) { uint16_t co = V3TexSlotName(v, "*Col:F4C43F"); if (co != 0xFFFF) { slot[k] = co; fit[k] = 0; } }
              else if (!strcmp(mt, "Mt_RecordSide")) for (int k2 = 0; k2 < 256 && k2 < m->nmat; k2++) if (strstr(m->matName[k2], "Mt_RecordBody") && slot[k2] != 0xFFFF) { slot[k] = slot[k2]; fit[k] = 0; break; }
          }
          /* (.358) the Tempest's backdrop StormLevelOnOffDistantView00 has a large floor with no colour texture (user 21:45:
             untextured, to be hidden while the backdrop is shown): its flat (under 2 m tall), wide (over 300 m) parts with no
             colour texture of their own are left out - OUR rule; the game covers it with its storm */
          if (!strncmp(a[i].on, "StormLevelOnOffDistantView", 26) && m->tmat)
              for (int k = 0; k < 256 && k < m->nmat; k++) {
                  if (m->texAlb[k][0] && strncmp(m->texAlb[k], "CommonDummyTexture", 18)) continue;
                  float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f }; int any = 0;
                  for (size_t t = 0; t < m->nti; t++) if (m->tmat[t] == k) { any = 1; for (int c = 0; c < 3; c++) { const float *x = m->tv + (size_t)m->ti[t * 3 + c] * 3;
                      for (int d2 = 0; d2 < 3; d2++) { if (x[d2] < lo[d2]) lo[d2] = x[d2]; if (x[d2] > hi[d2]) hi[d2] = x[d2]; } } }
                  if (any && hi[1] - lo[1] < 2.0f && (hi[0] - lo[0] > 300.0f || hi[2] - lo[2] > 300.0f)) m->startHidden[k] = 1;
              }
          for (int f = 0; f < fl.n; f++) {                            // or named materials (the distant view's hills: Grass052)
              uint16_t s2 = V3DkbVmatTex(v, fl.vm[f]);
              if (s2 == 0xFFFF) {   // (.313: say why in the info box - the Figures' Mt_Body / Mt_Voxel parts drew white, user 16:30)
                  // (.332: not when the part has a texture of its own, which it keeps - SL100's LakeLevelForwardBackModel00: its
                  //  pack fits every part to BaseRock029, a fitting placeholder with no texture; its parts are iron / rope / junk)
                  int used = 0; for (int k = 0; k < 256 && k < m->nmat; k++) { const char *mt = strstr(m->matName[k], "__"); mt = mt ? mt + 2 : m->matName[k];
                      if (!strcmp(mt, fl.mat[f]) && (!m->texAlb[k][0] || strstr(m->texAlb[k], "Dummy"))) used = 1; }
                  if (used) { unsigned char rgb[3]; char alb[64] = ""; int got = V3VmatRgb(v, fl.vm[f], rgb, alb); char why[200];
                      if (!got && !alb[0]) snprintf(why, sizeof why, "%s: %s = %s (its MaterialFittingParam) - Voxel\\VoxelMaterial\\%s.vmat.zs not found", a[i].on, fl.mat[f], fl.vm[f], fl.vm[f]);
                      else if (!alb[0]) snprintf(why, sizeof why, "%s: %s = %s (its MaterialFittingParam) - names no colour texture", a[i].on, fl.mat[f], fl.vm[f]);
                      else snprintf(why, sizeof why, "%s: %s = %s (its MaterialFittingParam) - texture %s not found", a[i].on, fl.mat[f], fl.vm[f], alb);
                      if (!strstr(v->dkbReplMiss, why)) { size_t L = strlen(v->dkbReplMiss); v->dkbNReplMiss++;
                          if (L + strlen(why) + 4 < sizeof v->dkbReplMiss) snprintf(v->dkbReplMiss + L, sizeof v->dkbReplMiss - L, "%s%s", L ? "; " : "", why); } }
                  continue; }
              int usedF = 0;
              for (int k = 0; k < 256 && k < m->nmat; k++) { const char *mt = strstr(m->matName[k], "__"); mt = mt ? mt + 2 : m->matName[k];
                  if (!strcmp(mt, fl.mat[f])) { slot[k] = s2; fit[k] = 1; usedF = 1; } }
              if (usedF && s2 < v->nmtex) {   // (.313: the material's texture file itself missing - it would draw white)
                  wchar_t rel[200], ff[1024]; swprintf(rel, 200, L"Tex\\%.100hs.bntx.zs", v->mtexName[s2]);
                  if (!V3DkbFile(v, rel, ff)) { char why[200]; snprintf(why, sizeof why, "%s: %s = %s (its MaterialFittingParam) - Tex\\%s.bntx.zs not found", a[i].on, fl.mat[f], fl.vm[f], v->mtexName[s2]);
                      if (!strstr(v->dkbReplMiss, why)) { size_t L = strlen(v->dkbReplMiss); v->dkbNReplMiss++;
                          if (L + strlen(why) + 4 < sizeof v->dkbReplMiss) snprintf(v->dkbReplMiss + L, sizeof v->dkbReplMiss - L, "%s%s", L ? "; " : "", why); } } }
          } }
        /* (.355) The Divide's backdrop, BranchLevelDistantView00 (user 20:19, with a game screenshot): its cloud-sea floor,
           pCylinder3172__Mt_Bottom00 (no colour texture, only the shared CommonMapFallOutFieldTexture mask / dust - drew
           a flat grey-lilac), is a misty blue-teal in the game: drawn so, through that mask (OUR colours, from the
           screenshot). Its pPlane17__Mt_Light00 (the light shafts from above: a placeholder colour texture,
           CommonDummyTexture_Alb - drew as a green repeating wall - and the glow BranchLevelDistantView00Light00_Emm,
           see-through in the game): left out */
        if (!strcmp(a[i].on, "BranchLevelDistantView00"))
            for (int k = 0; k < 256 && k < m->nmat; k++) {
                if (strstr(m->matName[k], "Mt_Bottom")) { uint16_t cs6 = V3TexSlotName(v, "*Neon:CommonMapFallOutFieldTexture_Msk^4FB3BE^8FDCE0"); if (cs6 != 0xFFFF) { slot[k] = cs6; fit[k] = 0; } }
                if (strstr(m->matName[k], "Mt_Light")) m->startHidden[k] = 1;
            }
        if (g_nmfit > 0) {   // (.334: another object's fit for the same model - see g_mfit)
            char amx[64], anx[2][64]; int nax = 0; V3ActorModel(v, a[i].on, amx, anx, &nax);
            char fa2[48]; V3FitList fl2; V3ActorFitAll(v, a[i].on, fa2, sizeof fa2, &fl2);
            for (int k = 0; k < 256 && k < m->nmat; k++) {
                // (.335: also over the layer preset's slot fit - Model38's Mt_Grass01 got the preset's grass, user .334: unchanged;
                //  not over its own pack's fit, nor a FittingAllMaterial)
                if (fa2[0] || m->startHidden[k] || (m->texAlb[k][0] && !strstr(m->texAlb[k], "Dummy"))) continue;
                const char *mt = strstr(m->matName[k], "__"); mt = mt ? mt + 2 : m->matName[k];
                int own = 0; for (int f = 0; f < fl2.n; f++) if (!strcmp(fl2.mat[f], mt)) own = 1; if (own) continue;
                for (int g = 0; g < g_nmfit; g++) if (!strcmp(g_mfit[g].mdl, amx) && !strcmp(g_mfit[g].mat, mt)) {
                    uint16_t s3 = V3DkbVmatTex(v, g_mfit[g].vm); if (s3 != 0xFFFF) { slot[k] = s3; fit[k] = 1; } break; } } }
        int anyRepl = 0, anyVoid = 0; for (int k = 0; k < 256; k++) { if (k < m->nmat && m->startHidden[k]) continue; if (fit[k] == 2) anyRepl = 1; if (fit[k] == 3) anyVoid = 1; }   // (.313: not hidden parts - every figure's fake shadow Mt_Shadow listed)
        /* water parts of a bigger model (HillLevelModel03, the cavern: pCylinder21__Mt_Water00 - no colour texture, lets 75%
           through (transparent_color 0.75) over a near-black base (basecolor_const 0.01), like the puddles' Mt_Puddle00):
           their own entry "Object: <name> (water)", drawn as the puddles' see-through film */
        int partE[256], puddleWhole = 0; uint16_t partT[256]; for (int k = 0; k < 256; k++) { partE[k] = -1; partT[k] = 0xFFFF; }   // (partT: .356 - a split-off part's texture, else drawn plain)
        for (int k = 0; k < m->nmat && k < 256; k++) if (strstr(m->matName[k], "Mt_Puddle")) puddleWhole = 1;
        if (e >= 0 && !puddleWhole) for (int k = 0; k < 256 && k < m->nmat; k++) {
            const char *mt = strstr(m->matName[k], "__"); mt = mt ? mt + 2 : m->matName[k];
            // (.313: also any untextured part of a water-surface object - DK Island's IslandLevelWaterSurface00, 水面00, the pool
            //  round the gold platform above the falls, drew as a white disc; its part isn't named Mt_Water)
            // (.332: or a part whose shape is a water surface - SL100's LakeLevelModel52: WaterSurface1__Mt_Body01, the water shader,
            //  no colour texture, user .331: untextured on top of the water. And up to 64 water entries - Lagoon has 16)
            if ((strncmp(mt, "Mt_Water", 8) && !strstr(nm, "WaterSurface") && !strstr(m->matName[k], "WaterSurface")) || (m->texAlb[k][0] && strncmp(m->texAlb[k], "CommonDummyTexture", 18))) continue;
            char wn[VOX_MATN]; snprintf(wn, sizeof wn, "Object: %.40s (water)", nm);
            int hw = p->nmat, we = VoxEntryNamed(p, wn); if (we < 0) continue;
            if (we >= hw) { p->startHidden[we] = p->startHidden[e]; if (v->dkbNWaterE < 64) v->dkbWaterE[v->dkbNWaterE++] = we; }
            partE[k] = we; slot[k] = 0xFFFF; fit[k] = 0;
        }
        /* (.356) an abyss part (the Freezer's IceLevelOnOffDistantView00: Light_A_Emm_1__Mt_Abyss00 - a large flat floor with no
           colour texture, only the shared CommonMapFallOutFieldTexture mask / dust: the haze over the bottomless drop. Ticked
           with its object it covered the real floor, while its object's distant buildings are wanted - user 20:40): its own
           entry, "Object: <name> (abyss)", unticked at first, not ticked for walking. In the Freezer it's a cloudy lavender
           through that mask, as in the user's screenshot (OUR colours; the game draws it see-through over the floor below) */
        if (e >= 0) for (int k = 0; k < 256 && k < m->nmat; k++) {
            const char *mt = strstr(m->matName[k], "__"); mt = mt ? mt + 2 : m->matName[k];
            if (strncmp(mt, "Mt_Abyss", 8) || m->texAlb[k][0]) continue;
            char wn[VOX_MATN]; snprintf(wn, sizeof wn, "Object: %.40s (abyss)", nm);
            int hw = p->nmat, we = VoxEntryNamed(p, wn); if (we < 0) continue;
            if (we >= hw) p->startHidden[we] = 1;
            partE[k] = we; slot[k] = 0xFFFF; fit[k] = 0;
            if (!strncmp(nm, "IceLevel", 8)) partT[k] = V3TexSlotName(v, "*Neon:CommonMapFallOutFieldTexture_Msk^8E6CC4^D8C4F4");
        }
        /* (.357) the Canyon's cloud sea: WildLevelOnOffDistantView00's polySurface1433__Mt_Black00 - a flat 7 km disc at height -40,
           no colour texture (the .356 guess, WildLevelDistantView11, is only a 25 m lid). Its object is the far rock and was not
           ticked for walking, so the sea under the layer showed the sky's black lower half (user .356). Its own entry,
           "Object: <name> (cloud sea)", in the dusky red given above (OUR colours), ticked while walking */
        if (e >= 0 && !strncmp(nm, "WildLevelOnOffDistantView", 25)) for (int k = 0; k < 256 && k < m->nmat; k++) {
            const char *mt = strstr(m->matName[k], "__"); mt = mt ? mt + 2 : m->matName[k];
            if ((strcmp(mt, "Mt_Black00") && strcmp(mt, "Mt_Black")) || m->texAlb[k][0] || partE[k] >= 0) continue;
            char wn[VOX_MATN]; snprintf(wn, sizeof wn, "Object: %.40s (cloud sea)", nm);
            int hw = p->nmat, we = VoxEntryNamed(p, wn); if (we < 0) continue;
            /* (.358) unticked, and not ticked for walking: each floor has its own - 00's at -40 (between SL300 and SL301),
               01's pCube907__Mt_Black at -238 (01 is placed 165 m down) - the game switches these backdrops per floor
               (切り替え遠景, "switching distant view"); in the whole layer the -40 one covered the floors below (user .357) */
            if (we >= hw) p->startHidden[we] = 1;
            partE[k] = we; partT[k] = slot[k]; slot[k] = 0xFFFF; fit[k] = 0;
        }
        /* the sea (DK Island's IslandLevelModel68, pCylinder6__Mt_Ocean00 - a 1.8 km disc 10 m deep, no colour texture: the
           game's water shader, xlu_water, with CommonMapWaterTexture_Nrm / _Dst): its own entry "Object: <name> (ocean)",
           only its top face (the sides and bottom left out), drawn see-through in its material's base colour
           (basecolor_const 0.0033 0.040 0.181 -> sRGB 11 56 118) - waterBlend 5 (user 12:36) */
        if (e >= 0) for (int k = 0; k < 256 && k < m->nmat; k++) {
            const char *mt = strstr(m->matName[k], "__"); mt = mt ? mt + 2 : m->matName[k];
            if (strncmp(mt, "Mt_Ocean", 8) || m->texAlb[k][0]) continue;
            char wn[VOX_MATN]; snprintf(wn, sizeof wn, "Object: %.40s (ocean)", nm);
            int hw = p->nmat, we = VoxEntryNamed(p, wn); if (we < 0) continue;
            if (we >= hw) p->startHidden[we] = p->startHidden[e];
            partE[k] = we; slot[k] = 0xFFFF; fit[k] = 0;
            if (m->nmat < 256 && m->tmat) {                       // its sides / bottom -> a hidden part of their own
                float top = -1e30f; for (size_t q = 0; q < m->nti; q++) if (m->tmat[q] == k) for (int c = 0; c < 3; c++) { float yv = m->tv[m->ti[q * 3 + c] * 3 + 1]; if (yv > top) top = yv; }
                int hk = m->nmat; snprintf(m->matName[hk], sizeof m->matName[hk], "%s (sides)", m->matName[k]); m->startHidden[hk] = 1; m->nmat++;
                for (size_t q = 0; q < m->nti; q++) if (m->tmat[q] == k) { int up = 1; for (int c = 0; c < 3; c++) if (m->tv[m->ti[q * 3 + c] * 3 + 1] < top - 0.5f) up = 0; if (!up) m->tmat[q] = (uint16_t)hk; }
            }
        }
        for (size_t q = 0; q < m->nti; q++) if (!(m->tmat && m->tmat[q] < 256 && m->startHidden[m->tmat[q]])) keepT++;
        if (N) {
            if (m->tn) for (size_t q = 0; q < m->ntv; q++) for (int k = 0; k < 3; k++) N[q * 3 + k] = m->tn[q * 4 + k] / 127.0f;
            else for (size_t q = 0; q < m->nti; q++) {
                const uint32_t *t3 = m->ti + q * 3; const float *A = m->tv + t3[0] * 3, *B = m->tv + t3[1] * 3, *C = m->tv + t3[2] * 3;
                float e1[3] = { B[0] - A[0], B[1] - A[1], B[2] - A[2] }, e2[3] = { C[0] - A[0], C[1] - A[1], C[2] - A[2] };
                float c3[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
                for (int c = 0; c < 3; c++) for (int k = 0; k < 3; k++) N[t3[c] * 3 + k] += c3[k];
            }
        }
        int sizeByProg = (e >= 0 && N) ? V3DkbPackSizeByProg(v, a[i].on) : 0;   // (.350, see V3DkbPackSizeByProg)
        for (int q = i; q < j && e >= 0 && N && !v->cancel; q++) {
            V3PlaceMat(v, y, a[q].o, kParam, v->dkbDummyMat, sizeof v->dkbDummyMat);
            size_t srcV0 = p->ntv;
            float T[3], R[3], S[3]; V3BymlVec(y, a[q].o, "Translate", T); V3BymlVec(y, a[q].o, "Rotate", R);
            BymlNode sn = BymlGet(y, a[q].o, "Scale");
            S[0] = BymlFloat(BymlGet(y, sn, "X"), 1); S[1] = BymlFloat(BymlGet(y, sn, "Y"), 1); S[2] = BymlFloat(BymlGet(y, sn, "Z"), 1);
            float M[9]; VoxRotDeg(R, M);
            if (sizeByProg) {
                float Tb[3]; for (int c = 0; c < 3; c++) Tb[c] = T[c] + M[c * 3 + 1] * 0.5f * S[1];
                const char *mt = BymlStr(y, BymlGet(y, a[q].o, "MaterialType")); if (!mt || !mt[0] || !strcmp(mt, "Invalid")) mt = "Rock";
                char en[VOX_MATN]; snprintf(en, sizeof en, "Object: %.40s (voxel body)", nm);
                int eb = VoxEntryNamed(p, en);
                if (eb >= 0 && v->dkbNBoxMat < 16) { int k = 0; while (k < v->dkbNBoxMat && v->dkbBoxMat[k].e != eb) k++;
                    if (k == v->dkbNBoxMat) { v->dkbBoxMat[k].e = eb; if (!V3DkbSlot(v, BymlStr(y, BymlGet(y, a[q].o, "MaterialPresetKeyName")), mt, (int)BymlFloat(BymlGet(y, a[q].o, "MaterialTypeSlotId"), 0), v->dkbBoxMat[k].m, 48)) snprintf(v->dkbBoxMat[k].m, 48, "%s", mt); v->dkbNBoxMat++; } }
                if (eb >= 0) { V3DkbBoxPut(p, eb, Tb, R, S); V3DkbNameMark(v, a[q].on, BymlStr(y, BymlGet(y, a[q].o, "DisplayName")), en); }
                S[0] = S[1] = S[2] = 1; srcV0 = p->ntv;
            }
            int isChip = a[q].on && !strcmp(a[q].on, "BananamondChipRandomPut"); float chipR = S[0];
            if (isChip) {                                         // Banandium chips (user .299: floating, too big): the placement's
                S[0] = S[1] = S[2] = 1;                           //  Scale (4-8) sizes the random spot, not the chip - the chip is its own
                for (int c = 0; c < 3; c++) T[c] -= M[c * 3 + 1] * 1.0f;   //  2 m; its middle (1 m up its own axis) at the spot, so it sits half in
            }                                                     //  the ground like the fossils - OUR reading of both
            /* (.323) placed chips (BananamondChip - PlacementType OnVoxel / InVoxel / InAir): their point is the chip's middle as
               well, not its edge (the model's origin) - Ingot Isle's OnVoxel chips stood out of the tunnel walls on an edge, user
               .322; the game shows them half in the wall, as DK Island's. OUR reading, as for the random ones. .324: and, as
               those, moved onto the nearest surface within 3 m at the end (V3DkbChipsDown) - user .323: they hadn't moved;
               OnVoxel / InVoxel only - InAir ones float in the game and are left as placed (user .324) */
            int plainChip = !isChip && a[q].on && !strcmp(a[q].on, "BananamondChip");
            {   const char *pt = plainChip ? BymlStr(y, BymlGet(y, a[q].o, "PlacementType")) : NULL;   // (.325: InAir ones float in the game - user .324)
                if (plainChip && pt && !strcmp(pt, "InAir")) plainChip = 0; }
            if (plainChip) { for (int c = 0; c < 3; c++) T[c] -= M[c * 3 + 1] * 1.0f * S[1]; chipR = 3; }
            V3DkbNameMark(v, a[q].on, BymlStr(y, BymlGet(y, a[q].o, "DisplayName")), p->matName[e]);
            uint16_t rsl = 0xFFFF, vsl = 0xFFFF, rsl2 = 0xFFFF;   // Mt_Replace: the placement's material (rsl2: .358, Mt_Replace2 when the placement names a MaterialB)
            if (anyVoid) {   /* Mt_Void (LevelCommonModel28, "banana route prefab (large) 04_ボイド化" = made void): the model
                                fits to the voxel part placed with it - LevelCommonParts13 (Money, 1.1 m away) - our reading;
                                the nearest object within 3 m that has a MaterialType */
                float bd = 9; const char *bm = NULL, *bk = NULL; int bs = 0;
                for (int w = 0; w < n; w++) {
                    if (w >= i && w < j) continue;
                    const char *mt2 = BymlStr(y, BymlGet(y, a[w].o, "MaterialType")); if (!mt2 || !mt2[0] || !strcmp(mt2, "Invalid")) continue;
                    float T2[3]; V3BymlVec(y, a[w].o, "Translate", T2);
                    float dd = (T2[0] - T[0]) * (T2[0] - T[0]) + (T2[1] - T[1]) * (T2[1] - T[1]) + (T2[2] - T[2]) * (T2[2] - T[2]);
                    if (dd < bd) { bd = dd; bm = mt2; bk = BymlStr(y, BymlGet(y, a[w].o, "MaterialPresetKeyName")); bs = (int)BymlFloat(BymlGet(y, a[w].o, "MaterialTypeSlotId"), 0); }
                }
                char vm[48]; if (bm && V3DkbSlot(v, bk, bm, bs, vm, sizeof vm)) vsl = V3DkbVmatTex(v, vm);
                /* (.328) nothing placed with it (SL10's VoidCannonBarrel, ボイド化タル大砲 = void-covered barrel cannon: model
                   CannonBarrelVoid, pCylinder3__Mt_Void - the 5.5 m lump under the barrel; user .327: untextured): the game's Void
                   material, Void000 (the purple circles, as Hilltop's covered parts) - OUR reading */
                if (vsl == 0xFFFF) vsl = V3DkbVmatTex(v, "Void000");
            }
            if (anyRepl) { const char *mt = BymlStr(y, BymlGet(y, a[q].o, "MaterialType")); char vm[48] = "";
                const char *pk = BymlStr(y, BymlGet(y, a[q].o, "MaterialPresetKeyName")); int sid = (int)BymlFloat(BymlGet(y, a[q].o, "MaterialTypeSlotId"), 0);
                int okS = mt && mt[0] && strcmp(mt, "Invalid") && V3DkbSlot(v, pk, mt, sid, vm, sizeof vm);
                if (!okS && kParam[0] && strcmp(kParam, "MaterialType")) okS = V3PlaceMat(v, y, a[q].o, kParam, vm, sizeof vm);   // (.326: Zain's MatName_Type Rock)
                /* (.332) or the material of its own voxel body (BossMimichi: Mt_Replace arms, no colour texture, no MaterialType on
                   the placement; its pack's VoxelPartsMap Body - the voxel body at VoxelAttach - is drawn in its own layers):
                   that body's first layer - OUR reading (user .331: the arms untextured) */
                if (!okS && !isFrag && fruitK.n > 0 && fruitK.k[0].q && fruitK.k[0].q->nmat > 0) {
                    char ln[64]; V3DkbLayerName(v, fruitK.k[0].q->matName[0], ln, sizeof ln);
                    if (ln[0] && strncmp(ln, "Dummy", 5)) { snprintf(vm, sizeof vm, "%s", ln); okS = 1; } }
                /* (.358) a material switch (SwitchMaterial / SwitchMaterialLarge - the Racing layer's, model MaterialSwitchLarge): its
                   placement names two materials, MaterialA / MaterialB (+ SlotId: Grass slot 2, Mud slot 1), not MaterialType. Its
                   Mt_Replace parts (MaterialA__Mt_Replace, the ring half MaterialBB) take MaterialA, its Mt_Replace2 parts
                   (MaterialB__Mt_Replace2, MaterialAA) MaterialB - by the shape names MaterialA / MaterialB, the game's. User 22:01:
                   the ring of blocks untextured */
                /* (.360) the Groove's gold / rubber bars (SoundLevelPrisonGridMaterialChangeLarge / Small, "iron bars that switch between
                   gold and rubber"): no material on the placement or in the pack - the game sets it. Drawn gold (Money000, a voxel
                   material of the layer) - OUR choice of the two */
                if (!okS && !strncmp(a[q].on, "SoundLevelPrisonGridMaterialChange", 34)) { snprintf(vm, sizeof vm, "Money000"); okS = 1; }
                if (!okS) { char vb[48]; okS = V3PlaceMat(v, y, a[q].o, "MaterialA", vm, sizeof vm);
                    if (okS && V3PlaceMat(v, y, a[q].o, "MaterialB", vb, sizeof vb)) rsl2 = V3DkbVmatTex(v, vb); }
                if (okS) rsl = V3DkbVmatTex(v, vm);
                if (rsl == 0xFFFF) {   // (the info box says which Mt_Replace parts drew plain, and why - user .307: DK Island's cover parts grey)
                    const char *pre = "Default"; for (int z = 0; z < v->dkbNPre; z++) if (!strcmp(v->dkbPreK[z], pk ? pk : "Default")) { pre = v->dkbPreV[z]; break; }
                    char why[160];
                    if (!mt || !mt[0] || !strcmp(mt, "Invalid")) {   // (none given - the Figures: not listed, user .308; .313: listed
                        why[0] = 0;                                  //  when the actor's pack gives no material for the part either)
                        for (int k = 0; k < 256 && k < m->nmat && !why[0]; k++) if (fit[k] == 2 && !m->startHidden[k]) {
                            const char *pn = strstr(m->matName[k], "__"); pn = pn ? pn + 2 : m->matName[k];
                            snprintf(why, sizeof why, "%s: %s - no MaterialType, and %s", a[q].on, pn, nFitL < 0 ? "its pack (Pack\\Actor) not found" : "its pack's MaterialFittingParam doesn't name it"); } }
                    else if (!okS) snprintf(why, sizeof why, "%s: %s slot %d - not in preset %s (key %s)", a[q].on, mt, sid, pre, pk ? pk : "Default");
                    else snprintf(why, sizeof why, "%s: %s slot %d = %s - its texture not found", a[q].on, mt, sid, vm);
                    if (why[0] && !strstr(v->dkbReplMiss, why)) { size_t L = strlen(v->dkbReplMiss); v->dkbNReplMiss++;
                        if (L + strlen(why) + 4 < sizeof v->dkbReplMiss) snprintf(v->dkbReplMiss + L, sizeof v->dkbReplMiss - L, "%s%s", L ? "; " : "", why); } } }
            if (!VoxLayerGrow(p, m->ntv, keepT)) break;
            size_t v0 = p->ntv;
            for (size_t k = 0; k < m->ntv; k++) {
                float x[3] = { m->tv[k * 3] * S[0], m->tv[k * 3 + 1] * S[1], m->tv[k * 3 + 2] * S[2] }, nn[3], l = 0;
                float *o = p->tv + (v0 + k) * 3;
                for (int r = 0; r < 3; r++) { o[r] = M[r * 3] * x[0] + M[r * 3 + 1] * x[1] + M[r * 3 + 2] * x[2] + T[r];
                                              nn[r] = M[r * 3] * N[k * 3] + M[r * 3 + 1] * N[k * 3 + 1] + M[r * 3 + 2] * N[k * 3 + 2]; l += nn[r] * nn[r]; }
                l = l > 0 ? 127 / sqrtf(l) : 0;
                for (int r = 0; r < 3; r++) p->tn[(v0 + k) * 4 + r] = (signed char)(nn[r] * l);
                p->tn[(v0 + k) * 4 + 3] = 0; p->tvm[v0 + k] = (uint16_t)e;
                if (m->tuv) memcpy(p->tuv + (v0 + k) * 2, m->tuv + k * 2, 8);
            }
            if ((isChip || plainChip) && nChip < 1024) {                          // (moved onto the nearest surface at the end - V3DkbChipsDown)
                if (nChip >= capChip) { int nc = capChip ? capChip * 2 : 64; void *t2 = realloc(chips, (size_t)nc * sizeof *chips); if (t2) { chips = t2; capChip = nc; } }
                if (nChip < capChip) { chips[nChip].v0 = v0; chips[nChip].v1 = v0 + m->ntv; for (int c = 0; c < 3; c++) chips[nChip].C[c] = T[c] + M[c * 3 + 1] * 1.0f;
                    chips[nChip].r = chipR > 3 ? chipR : 3; nChip++; } }
            p->ntv += m->ntv;
            for (size_t t = 0; t < m->nti; t++) {
                unsigned part = m->tmat ? m->tmat[t] : 0;
                if (part < 256 && m->startHidden[part]) continue;
                for (int c = 0; c < 3; c++) p->ti[p->nti * 3 + c] = (uint32_t)(v0 + m->ti[t * 3 + c]);
                uint16_t ts = part < 256 ? slot[part] : 0xFFFF;
                if (part < 256 && fit[part]) {
                    uint16_t fs2 = fit[part] == 2 ? (rsl2 != 0xFFFF && strstr(m->matName[part], "Mt_Replace2") ? rsl2 : rsl) : fit[part] == 3 ? vsl : ts;
                    if (fit[part] != 1) ts = fs2 != 0xFFFF ? fs2 : ts;
                    if (fit[part] == 1 || fs2 != 0xFFFF) for (int c = 0; c < 3; c++) V3DkbFitUV(p, v0 + m->ti[t * 3 + c]);
                }
                if (part < 256 && partE[part] >= 0) { p->tmat[p->nti] = (uint16_t)partE[part]; p->ttex[p->nti] = partT[part]; p->nti++; continue; }
                p->tmat[p->nti] = (uint16_t)e; p->ttex[p->nti] = ts; p->nti++;
            }
            if (q == i && a[i].on && !strncmp(a[i].on, "Figure", 6))   // (.313: the info box lists the figures' parts drawn plain - user 16:30)
                for (int k = 0; k < 256 && k < m->nmat; k++) { if (m->startHidden[k] || partE[k] >= 0 || v->dkbNFigP >= 1024) continue;   // (.314: was 96 - filled by the first dozen figures, user .313)
                    uint16_t fs3 = fit[k] == 2 ? rsl : fit[k] == 3 ? vsl : slot[k]; if (fit[k] && fit[k] != 1 && fs3 == 0xFFFF) fs3 = slot[k];
                    snprintf(v->dkbFigP[v->dkbNFigP].o, 40, "%s", a[i].on); snprintf(v->dkbFigP[v->dkbNFigP].pt, 48, "%s", m->matName[k]);
                    v->dkbFigP[v->dkbNFigP].sl = fs3; v->dkbFigP[v->dkbNFigP].fit = fit[k]; v->dkbNFigP++; }
            for (int k = 0; k < 256; k++) if (partE[k] >= 0) { p->matCount[partE[k]]++; break; }
            p->matCount[e]++; v->dkbObj++;
            snprintf(v->dkbCurObj, sizeof v->dkbCurObj, "%s", a[q].on ? a[q].on : "");
            {   /* (.364) Smashin' Stats: a model that breaks (ParameterClassName ...Break...: BreakMapParts, BlowBreakMapParts...) and
                   holds no voxels here: listed with no volume, under its placement's material - none: Inorganic Matter (ObjectDefault) */
                const char *pc = BymlStr(y, BymlGet(y, a[q].o, "ParameterClassName"));
                if (!fruitK.n && pc && strstr(pc, "Break") && !strstr(pc, "Fragment")) {
                    const char *mt2 = BymlStr(y, BymlGet(y, a[q].o, "MaterialType")); char vm2[48] = "ObjectDefault";
                    if (mt2 && mt2[0] && strcmp(mt2, "Invalid")) { if (!V3DkbSlot(v, BymlStr(y, BymlGet(y, a[q].o, "MaterialPresetKeyName")), mt2, (int)BymlFloat(BymlGet(y, a[q].o, "MaterialTypeSlotId"), 0), vm2, sizeof vm2)) snprintf(vm2, sizeof vm2, "%s", mt2); }
                    float T0[3]; V3BymlVec(y, a[q].o, "Translate", T0); V3StAdd(v, v->dkbCurObj, vm2, T0, -1); } }
            if (a[i].on && !strcmp(a[i].on, "GrowNpc")) V3GrowNpcVoxels(v, p, roots, nr, m, growW, R, S, T);
            if (isFrag) {   // the placement's material for it (MatName_Type: MoneyCheap -> its preset's voxel material)
                char fm[48] = ""; const char *ty = fragP[0] ? BymlStr(y, BymlGet(y, a[q].o, fragP)) : NULL;
                if (ty && ty[0] && !V3DkbSlot(v, BymlStr(y, BymlGet(y, a[q].o, "MaterialPresetKeyName")), ty, (int)BymlFloat(BymlGet(y, a[q].o, "MaterialTypeSlotId"), 0), fm, sizeof fm)) snprintf(fm, sizeof fm, "%s", ty);
                // (.325: every own layer replaced - ownFrom = its layer count; 0 kept its own Dummy000 over it, user .324: white)
                for (int g = 0; g < fruitK.n; g++) V3DkbVoxPut(v, p, &fruitK.k[g], fm[0] ? fm : NULL, fruitK.k[g].q->nmat, R, S, T);
            } else
            for (int g = 0; g < fruitK.n; g++) V3DkbVoxPut(v, p, &fruitK.k[g], fruitMat[0] ? fruitMat : NULL, 0, R, S, T);   // (the fruit's voxels, whole)
            { float T0[3]; V3BymlVec(y, a[q].o, "Translate", T0); V3SrcMark(v, srcV0, p->ntv, a[q].on, T0); }
        }
        float fruitTop = fruitK.n > 0 ? fruitK.k[0].top : 0;   // (.358: where the fruit's stem goes)
        free(growW); V3DkbVoxFree(&fruitK);
        {   char sm[4][64]; int ns = V3ActorSubModels(v, a[i].on, sm);   // its sub-models in the same place, same entry
            wchar_t rr[16][1024]; int nr2 = V3DkbRoots(v, rr);
            for (int k = 0; k < ns && e >= 0 && !v->cancel; k++) {
                V3DkbMdl d; if (!V3DkbMdlLoad(v, sm[k], sm[k], rr, nr2, &d)) continue;
                char en2[VOX_MATN]; snprintf(en2, sizeof en2, "Object: %.54s", sm[k]);   // (its own entry, unticked with its parent)
                int had2 = p->nmat, e2 = VoxEntryNamed(p, en2); if (e2 < 0) e2 = e;
                if (e2 >= had2 && e2 != e) p->startHidden[e2] = p->startHidden[e];
                {   // (.334: a sub-model that is only a water sheet - SL100's LakeLevelModel52 is one, user .333: still ticked): unticked
                    int allW = d.m->nmat > 0; for (int k2 = 0; k2 < d.m->nmat; k2++) if (!strstr(d.m->matName[k2], "WaterSurface")) allW = 0;
                    if (allW && e2 >= had2 && e2 != e) p->startHidden[e2] = 1; }
                for (int q = i; q < j; q++) {
                    float T[3], R[3], S[3], M[9]; V3BymlVec(y, a[q].o, "Translate", T); V3BymlVec(y, a[q].o, "Rotate", R);
                    BymlNode sn = BymlGet(y, a[q].o, "Scale"); S[0] = BymlFloat(BymlGet(y, sn, "X"), 1); S[1] = BymlFloat(BymlGet(y, sn, "Y"), 1); S[2] = BymlFloat(BymlGet(y, sn, "Z"), 1);
                    VoxRotDeg(R, M);
                    /* (.358) the fruit's stem: the fruit stands on its place (its geometry box runs from 0 up - FruitSmall 0 to 19.2 m,
                       the watermelon 0 to 180 m), so at the place itself the stem was under the ground (user .358: none seen).
                       Put on the fruit's top instead - its 5 m (watermelon 9.6 m) root inside, the rest standing out - OUR reading */
                    if (!strncmp(sm[k], "FruitSwitch", 11) && fruitTop > 0) for (int c = 0; c < 3; c++) T[c] += M[c * 3 + 1] * fruitTop * S[1];
                    size_t sv0 = p->ntv; V3DkbMdlPut(p, &d, e2, M, S, T); V3SrcMark(v, sv0, p->ntv, sm[k], T);
                }
                {   // "what it draws" for the sub-model's entries names the object that brings it in (user .307: DK Island's sea,
                    // IslandLevelModel68, had no game names - which object it's a part of wasn't shown)
                    char who[96]; snprintf(who, sizeof who, "%.40s (as its part %.40s)", a[i].on, sm[k]);
                    const char *dn = BymlStr(y, BymlGet(y, a[i].o, "DisplayName"));
                    char eo[VOX_MATN]; snprintf(eo, sizeof eo, "%s (ocean)", en2);
                    for (int q = i; q < j; q++) V3DkbNameMark(v, who, dn, p->matName[e2]);
                    char who2[96]; snprintf(who2, sizeof who2, "%.40s (as its part %.30s, sea surface)", a[i].on, sm[k]);   // (own name: one entry per name - user .308)
                    for (int x = 0; x < p->nmat; x++) if (!strcmp(p->matName[x], eo)) { for (int q = i; q < j; q++) V3DkbNameMark(v, who2, dn, eo); break; }
                }
                V3DkbMdlFree(&d);
            }
        }
        free(N); VoxFreePart(m); free(m); v->dkbObjModels++;
        i = j;
    }
    if (npcEyeOk > 0) V3DkbMdlFree(&npcEye);
    v->dkbDummyMat[0] = 0;
    if (nChip && !v->cancel) V3DkbChipsDown(p, chips, nChip);
    free(chips);
    for (int f = 0; f < nFall && !v->cancel; f++) {          // the waterfalls (.296: after the models, so they reach the rock above / ground below)
        int q = fallQ[f]; float T[3], R[3]; V3BymlVec(y, a[q].o, "Translate", T); V3BymlVec(y, a[q].o, "Rotate", R);
        if (V3DkbFallPut(v, p, T, R, fallNm[f])) { char en[VOX_MATN]; snprintf(en, sizeof en, "Object: %.36s (waterfall)", fallNm[f]); V3DkbNameMark(v, a[q].on, BymlStr(y, BymlGet(y, a[q].o, "DisplayName")), en); v->dkbObj++; }
    }
    free(a);
}
// a marker that the size slider and the hover text know about (an entry in v->cinst; cpt -1, its text in dkbTip)
static void V3DkbMarker(V3 *v, VoxPart *p, int e, const float T[3], float r, int shape, const char *tip, int *cap) {
    if (e < 0) return;
    if (v->ncinst >= *cap) {
        int nc = *cap ? *cap * 2 : 64;
        struct V3CInst *ci = (struct V3CInst *)realloc(v->cinst, (size_t)nc * sizeof *ci); if (!ci) return; v->cinst = ci;
        char (*tt)[200] = (char (*)[200])realloc(v->dkbTip, (size_t)nc * 200); if (!tt) return; v->dkbTip = tt;
        *cap = nc;
    }
    struct V3CInst *in = &v->cinst[v->ncinst]; memset(in, 0, sizeof *in);
    in->v0 = p->ntv; VoxLayerAddMarker(p, e, T, r, shape); in->v1 = p->ntv;
    if (in->v1 == in->v0) return;
    float lo = 1e30f, hi = -1e30f; for (size_t q = in->v0; q < in->v1; q++) { float yv = p->tv[q * 3 + 1]; if (yv < lo) lo = yv; if (yv > hi) hi = yv; }
    in->A[0] = T[0]; in->A[1] = lo; in->A[2] = T[2]; in->h = (hi - lo) / 2; in->cpt = -1; in->mat = e;
    snprintf(v->dkbTip[v->ncinst], 200, "%s", tip);
    v->ncinst++;
}
/* a DKB area drawn as a see-through shape (user .305: DK Island's WorldEndBorderArea, "the world's end" - shown like
   MKW's red out-of-bounds zones). AreaCylinder: centred on Translate, round in x / z, radius 5 x Scale X / Z, 5 x Scale Y
   above and below (user .306: Scale as metres made it 160 m - a third of the island. 5 m a unit is our reading: it
   puts DK Island's wall 800 m out, inside the sea disc's 905 m edge, and Hilltop's hanging banana's attack zone,
   Scale 3 x 6 x 3 centred 30 m below the banana, reaches exactly up to it); Rotate in degrees */
static int V3DkbCable(V3 *v, VoxPart *p, const char *label, const float A[3], const float B[3], float rad) {
    const int K = 8; size_t nv0 = p->ntv;
    float d[3] = { B[0] - A[0], B[1] - A[1], B[2] - A[2] }; float L = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); if (L < 0.01f) return 0;
    for (int r = 0; r < 3; r++) d[r] /= L;
    float a[3] = { 0, 1, 0 }; if (fabsf(d[1]) > 0.9f) { a[0] = 1; a[1] = 0; }
    float u[3] = { d[1] * a[2] - d[2] * a[1], d[2] * a[0] - d[0] * a[2], d[0] * a[1] - d[1] * a[0] };
    float ul = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]); for (int r = 0; r < 3; r++) u[r] /= ul;
    float w[3] = { d[1] * u[2] - d[2] * u[1], d[2] * u[0] - d[0] * u[2], d[0] * u[1] - d[1] * u[0] };
    if (!V3Reserve(v, p, nv0 + (size_t)K * 2, p->nti + (size_t)K * 2)) return 0;
    int mi = PhMat(p, label); if (mi < 0) return 0;
    if (!p->entRgb) p->entRgb = (unsigned char *)calloc(VOX_MAXMAT, 4);
    if (p->entRgb && mi < VOX_MAXMAT) { unsigned char *c = p->entRgb + mi * 4; c[0] = 60; c[1] = 60; c[2] = 64; c[3] = 1; }
    for (int k = 0; k < K; k++) { float an = 6.2831853f * k / K, cs = cosf(an) * rad, sn = sinf(an) * rad;
        for (int e = 0; e < 2; e++) { const float *P = e ? B : A; size_t q = p->ntv++;
            for (int r = 0; r < 3; r++) p->tv[q * 3 + r] = P[r] + u[r] * cs + w[r] * sn;
            p->tuv[q * 2] = p->tuv[q * 2 + 1] = 0; } }
    for (int k = 0; k < K; k++) {
        uint32_t a0 = (uint32_t)(nv0 + k * 2), b0 = a0 + 1, a1 = (uint32_t)(nv0 + ((k + 1) % K) * 2), b1 = a1 + 1;
        uint32_t tr[2][3] = { { a0, b0, a1 }, { a1, b0, b1 } };
        for (int j = 0; j < 2; j++) { uint32_t *o = p->ti + p->nti * 3; o[0] = tr[j][0]; o[1] = tr[j][1]; o[2] = tr[j][2];
            p->tmat[p->nti] = (uint16_t)mi; if (p->ttex) p->ttex[p->nti] = 0xFFFF; p->matCount[mi]++; p->nti++; }
    }
    return 1;
}
static int V3DkbAreaCyl(V3 *v, VoxPart *p, const char *label, const float T[3], const float R[3], const float S[3]) {
    const int K = 48; size_t nv0 = p->ntv, nt0 = p->nti;
    if (!V3Reserve(v, p, nv0 + (size_t)K * 2 + 2, nt0 + (size_t)K * 4)) return 0;
    int mi = PhMat(p, label); if (mi < 0) return 0;
    if (p->matCount[mi] == 0) p->startHidden[mi] = 1;           // (unticked at first - user .307)
    float M[9]; VoxRotDeg(R, M);
    float Sm[3] = { S[0] * 5, S[1] * 5, S[2] * 5 }; S = Sm;
    if (!p->entRgb) p->entRgb = (unsigned char *)calloc(VOX_MAXMAT, 4);
    if (p->entRgb && mi < VOX_MAXMAT) { unsigned char *c = p->entRgb + mi * 4; c[0] = 255; c[1] = 112; c[2] = 84; c[3] = 1; }   // MKW's out-of-bounds red, see-through
    {
        if (mi < VOX_MAXMAT) v->waterBlend[mi] = 2; }       // (set here: the layer's colour pass has run before this is added)
    for (int k = 0; k <= K; k++) for (int e = 0; e < 2; e++) {
        if (k == K && e) break;
        float L[3]; if (k < K) { float a = 6.2831853f * k / K; L[0] = cosf(a) * S[0]; L[1] = (e ? 1.f : -1.f) * S[1]; L[2] = sinf(a) * S[2]; }
        else { L[0] = 0; L[1] = -S[1]; L[2] = 0; }
        size_t q = p->ntv;
        if (k == K) { size_t q2 = q + 1; float L2[3] = { 0, S[1], 0 };
            for (int r = 0; r < 3; r++) p->tv[q2 * 3 + r] = M[r * 3] * L2[0] + M[r * 3 + 1] * L2[1] + M[r * 3 + 2] * L2[2] + T[r];
            p->tuv[q2 * 2] = p->tuv[q2 * 2 + 1] = 0; }
        for (int r = 0; r < 3; r++) p->tv[q * 3 + r] = M[r * 3] * L[0] + M[r * 3 + 1] * L[1] + M[r * 3 + 2] * L[2] + T[r];
        p->tuv[q * 2] = p->tuv[q * 2 + 1] = 0; p->ntv += k == K ? 2 : 1;
    }
    uint32_t cb = (uint32_t)(nv0 + K * 2);
    for (int k = 0; k < K; k++) {
        uint32_t b0 = (uint32_t)(nv0 + k * 2), t0 = b0 + 1, b1 = (uint32_t)(nv0 + ((k + 1) % K) * 2), t1 = b1 + 1;
        uint32_t tr[4][3] = { { b0, t0, b1 }, { b1, t0, t1 }, { cb, b0, b1 }, { cb + 1, t1, t0 } };
        for (int j = 0; j < 4; j++) { uint32_t *o = p->ti + p->nti * 3; o[0] = tr[j][0]; o[1] = tr[j][1]; o[2] = tr[j][2];
            p->tmat[p->nti] = (uint16_t)mi; if (p->ttex) p->ttex[p->nti] = 0xFFFF; p->matCount[mi]++; p->nti++; }
    }
    return 1;
}
/* bananas and fossils as their game models (user 02:32): the actor's own model (Pack\Actor\<actor> ModelParam
   ModelArcName - BananamondSub / BananamondBoss / BananamondChip; FossilHill -> FossilAmmoniteSub), standing at the
   place, unturned (the game spins them). Their damaged versions (parts "Damage...") are left out, and the hanging stalk
   ("Hang...") is drawn only for the hanging kind (BananamondSubHang). Each one is a marker like the boxes it replaces
   (the size slider scales it about its base - 1 x = the game's size). Models loaded once per actor. */
typedef struct { char actor[64]; V3DkbMdl d; int ok; float drop; } V3CollMdl;
static int V3DkbModelMarker(V3 *v, VoxPart *p, int e, const float T[3], const float R[3], const char *actor, const char *tip, int *cap, V3CollMdl *cm, int *ncm) {
    if (e < 0 || !actor || !actor[0]) return 0;
    int k = 0; while (k < *ncm && strcmp(cm[k].actor, actor)) k++;
    if (k == *ncm) {
        if (*ncm >= 8) return 0;
        V3CollMdl *c = &cm[(*ncm)++]; memset(c, 0, sizeof *c); snprintf(c->actor, sizeof c->actor, "%s", actor);
        wchar_t rr[16][1024]; int nr = V3DkbRoots(v, rr);
        c->ok = V3DkbMdlLoad(v, "", actor, rr, nr, &c->d);
        if (c->ok) { int hang = strstr(actor, "Hang") != NULL; VoxPart *m = c->d.m;
            for (int q = 0; q < m->nmat && q < 256; q++) { const char *pn = m->matName[q];
                if (strstr(pn, "Damage") || (!hang && !strncmp(pn, "Hang", 4))) m->startHidden[q] = 1; }
            int any = 0; for (int q = 0; q < m->nmat && q < 256; q++) if (!m->startHidden[q]) any = 1;
            if (!any) { V3DkbMdlFree(&c->d); c->ok = 0; }
            /* a hanging banana: its place is where it hangs from. The model is built standing, its stalk ("Hang") reaching up
               at an angle, the stalk's big flat end (21 m2, facing 47 degrees off straight up) being what sticks to the
               thing above (user .291-.292: drawn standing it poked through; dropped, it was 45 degrees out). So the model
               is turned so that flat end faces straight up, and moved so its middle is at the place (our reading). */
            if (c->ok && hang) {
                float cn[64][3]; double ca[64], cc[64][3]; int nc = 0;
                for (size_t t = 0; t < m->nti; t++) { unsigned pt = m->tmat ? m->tmat[t] : 0; if (pt >= 256 || strncmp(m->matName[pt], "Hang", 4)) continue;
                    const float *A = m->tv + m->ti[t * 3] * 3, *B = m->tv + m->ti[t * 3 + 1] * 3, *C = m->tv + m->ti[t * 3 + 2] * 3;
                    float e1[3] = { B[0] - A[0], B[1] - A[1], B[2] - A[2] }, e2[3] = { C[0] - A[0], C[1] - A[1], C[2] - A[2] };
                    float n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
                    float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]); if (l < 1e-9f) continue; for (int q = 0; q < 3; q++) n[q] /= l;
                    int f = -1; for (int q = 0; q < nc; q++) if (n[0] * cn[q][0] + n[1] * cn[q][1] + n[2] * cn[q][2] > 0.98f) { f = q; break; }
                    if (f < 0) { if (nc >= 64) continue; f = nc++; memcpy(cn[f], n, 12); ca[f] = 0; cc[f][0] = cc[f][1] = cc[f][2] = 0; }
                    double ar = l / 2; ca[f] += ar; for (int q = 0; q < 3; q++) cc[f][q] += ar * (A[q] + B[q] + C[q]) / 3;
                }
                int bi = -1; for (int q = 0; q < nc; q++) if (bi < 0 || ca[q] > ca[bi]) bi = q;
                if (bi >= 0 && ca[bi] > 0) {
                    float n[3] = { cn[bi][0], cn[bi][1], cn[bi][2] }, ctr[3] = { (float)(cc[bi][0] / ca[bi]), (float)(cc[bi][1] / ca[bi]), (float)(cc[bi][2] / ca[bi]) };
                    // the turn taking n to straight up (Rodrigues: about n x up)
                    float ax[3] = { -n[2], 0, n[0] }, sn = sqrtf(ax[0] * ax[0] + ax[2] * ax[2]), cs = n[1], Rm[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
                    if (sn > 1e-6f) { for (int q = 0; q < 3; q++) ax[q] /= sn; float K[9] = { 0, -ax[2], ax[1], ax[2], 0, -ax[0], -ax[1], ax[0], 0 }, K2[9];
                        for (int r = 0; r < 3; r++) for (int q = 0; q < 3; q++) { K2[r * 3 + q] = 0; for (int u = 0; u < 3; u++) K2[r * 3 + q] += K[r * 3 + u] * K[u * 3 + q]; }
                        for (int q = 0; q < 9; q++) Rm[q] += sn * K[q] + (1 - cs) * K2[q]; }
                    for (size_t q = 0; q < m->ntv; q++) { float *x = m->tv + q * 3, d0 = x[0] - ctr[0], d1 = x[1] - ctr[1], d2 = x[2] - ctr[2];
                        for (int r = 0; r < 3; r++) x[r] = Rm[r * 3] * d0 + Rm[r * 3 + 1] * d1 + Rm[r * 3 + 2] * d2; }
                    if (c->d.N) for (size_t q = 0; q < m->ntv; q++) { float *x = c->d.N + q * 3, a0 = x[0], a1 = x[1], a2 = x[2];
                        for (int r = 0; r < 3; r++) x[r] = Rm[r * 3] * a0 + Rm[r * 3 + 1] * a1 + Rm[r * 3 + 2] * a2; }
                }
            } }
    }
    if (!cm[k].ok) return 0;
    if (v->ncinst >= *cap) {
        int nc = *cap ? *cap * 2 : 64;
        struct V3CInst *ci = (struct V3CInst *)realloc(v->cinst, (size_t)nc * sizeof *ci); if (!ci) return 0; v->cinst = ci;
        char (*tt)[200] = (char (*)[200])realloc(v->dkbTip, (size_t)nc * 200); if (!tt) return 0; v->dkbTip = tt;
        *cap = nc;
    }
    struct V3CInst *in = &v->cinst[v->ncinst]; memset(in, 0, sizeof *in);
    float M[9], S[3] = { 1, 1, 1 }; VoxRotDeg(R, M);
    in->v0 = p->ntv; if (!V3DkbMdlPut(p, &cm[k].d, e, M, S, T)) return 0; in->v1 = p->ntv;
    float lo = 1e30f, hi = -1e30f; for (size_t q = in->v0; q < in->v1; q++) { float yv = p->tv[q * 3 + 1]; if (yv < lo) lo = yv; if (yv > hi) hi = yv; }
    in->A[0] = T[0]; in->A[1] = lo; in->A[2] = T[2]; in->h = (hi - lo) / 2; in->cpt = -1; in->mat = e;
    snprintf(v->dkbTip[v->ncinst], 200, "%s", tip);
    v->ncinst++; v->dkbCollMdl++;
    return 1;
}
static int V3LoadDkbLayer(V3 *v) {
    VoxPart *p = &v->part; memset(p, 0, sizeof *p);
    int scn = _wtoi(v->geom + 9); if (scn < 1) scn = 1;
    const wchar_t *fn = wcsrchr(v->dir, L'\\'); fn = fn ? fn + 1 : v->dir;
    char stage[128]; snprintf(stage, sizeof stage, "%ls", fn); { char *d = strchr(stage, '.'); if (d) *d = 0; }
    char level[128]; snprintf(level, sizeof level, "%s", stage);
    { size_t l = strlen(level); if (l > 10 && !strcmp(level + l - 10, "LevelStage")) level[l - 10] = 0; else if (l > 5 && !strcmp(level + l - 5, "Stage")) level[l - 5] = 0; }
    V3Stage(v, L"Reading the stage...", 10);
    size_t sn; unsigned char *sarc = V3ReadUnz(v->dir, &sn);
    char bn[160]; snprintf(bn, sizeof bn, "%s.byml", stage);
    size_t yn = 0; const unsigned char *yb = sarc ? V3SarcGet(sarc, sn, bn, &yn) : NULL;
    if (!yb) { free(sarc); snprintf(p->err, sizeof p->err, "%s wasn't found in this stage file.", bn); return 0; }
    Byml y; BymlNode root = BymlOpen(&y, yb, yn);
    v->scnN = root.type == 0xC0 ? BymlCount(&y, root) : root.type == 0xC1 ? 1 : 0;
    if (!v->scnN) { free(sarc); snprintf(p->err, sizeof p->err, "The stage file isn't the expected BYML."); return 0; }
    if (scn > v->scnN) scn = v->scnN;
    V3DkbScnLabels(v, stage);
    BymlNode sc = root.type == 0xC0 ? BymlAt(&y, root, scn - 1) : root;
    v->dkbNFlr = 0; v->dkbNWorldEnd = 0; v->dkbNZip = 0; v->dkbReplMiss[0] = 0; v->dkbNReplMiss = 0; v->dkbNFigP = 0; v->dkbFigTxt[0] = 0;                          // each sublayer's map box (MapCameraBorderArea, Floor = its number)
    {   /* zip lines (DK Island, user 23:04): each ZipLine (the top post) links its other end - Links / Point (次の点, "next
           point"), itself a ZipLine post, which may link on again. The game draws the cable in its code (the model,
           ZipLine.ZipLine.bfres, is only the post; its bone LinePoint, 7.92 m up, is where the cable meets it). Drawn
           here as a straight dark-grey cable 0.15 m thick from LinePoint to LinePoint - the straight line, thickness and
           colour are OUR choice. */
        BymlNode ol = BymlGet(&y, sc, "ObjectList"); int no = BymlCount(&y, ol);
        for (int i = 0; i < no && v->dkbNZip < 32; i++) {
            BymlNode o = BymlAt(&y, ol, i); const char *on = BymlStr(&y, BymlGet(&y, o, "ObjectName"));
            if (!on || strcmp(on, "ZipLine")) continue;
            for (int depth = 0; depth < 8 && v->dkbNZip < 32; depth++) {
                BymlNode pl = BymlGet(&y, BymlGet(&y, o, "Links"), "Point"); if (BymlCount(&y, pl) < 1) break;
                BymlNode q = BymlAt(&y, pl, 0);
                float T0[3], R0[3], T1[3], R1[3], M[9], up[3] = { 0, 7.92f, 0 };
                V3BymlVec(&y, o, "Translate", T0); V3BymlVec(&y, o, "Rotate", R0); V3BymlVec(&y, q, "Translate", T1); V3BymlVec(&y, q, "Rotate", R1);
                VoxRotDeg(R0, M); for (int r = 0; r < 3; r++) v->dkbZip[v->dkbNZip].a[r] = T0[r] + M[r * 3] * up[0] + M[r * 3 + 1] * up[1] + M[r * 3 + 2] * up[2];
                VoxRotDeg(R1, M); for (int r = 0; r < 3; r++) v->dkbZip[v->dkbNZip].b[r] = T1[r] + M[r * 3] * up[0] + M[r * 3 + 1] * up[1] + M[r * 3 + 2] * up[2];
                v->dkbNZip++; o = q;
            }
        }
    }
    {   BymlNode al = BymlGet(&y, sc, "AreaList"); int na = BymlCount(&y, al);
        for (int i = 0; i < na && v->dkbNFlr < 32; i++) { BymlNode o = BymlAt(&y, al, i); const char *on = BymlStr(&y, BymlGet(&y, o, "ObjectName"));
            if (on && !strcmp(on, "WorldEndBorderArea")) {          // the world's end (DK Island): a red see-through cylinder
                const char *mn = BymlStr(&y, BymlGet(&y, o, "ModelName")); float T[3], R[3], S[3];
                V3BymlVec(&y, o, "Translate", T); V3BymlVec(&y, o, "Rotate", R);
                BymlNode sn = BymlGet(&y, o, "Scale"); S[0] = BymlFloat(BymlGet(&y, sn, "X"), 1); S[1] = BymlFloat(BymlGet(&y, sn, "Y"), 1); S[2] = BymlFloat(BymlGet(&y, sn, "Z"), 1);
                if (mn && !strcmp(mn, "AreaCylinder")) v->dkbWorldEnd[v->dkbNWorldEnd < 4 ? v->dkbNWorldEnd++ : 3] = (struct V3DkbArea){ { T[0], T[1], T[2] }, { R[0], R[1], R[2] }, { S[0], S[1], S[2] } };
                continue; }
            if (!on || strcmp(on, "MapCameraBorderArea")) continue;
            int f = (int)BymlFloat(BymlGet(&y, o, "Floor"), 0); if (f <= 0) continue;
            v->dkbFlr[v->dkbNFlr].f = f; V3BymlVec(&y, o, "Translate", v->dkbFlr[v->dkbNFlr].T);
            BymlNode sn = BymlGet(&y, o, "Scale"); float *S = v->dkbFlr[v->dkbNFlr].S;
            S[0] = BymlFloat(BymlGet(&y, sn, "X"), 1); S[1] = BymlFloat(BymlGet(&y, sn, "Y"), 1); S[2] = BymlFloat(BymlGet(&y, sn, "Z"), 1);
            v->dkbNFlr++; } }
    // the voxel scenario folder
    char vox[128]; snprintf(vox, sizeof vox, "%sScenario%02d", stage, scn);
    {   wchar_t rel[300], f[1024]; swprintf(rel, 300, L"Pack\\SceneParam\\%hsScenario%02d.pack.zs", stage, scn);
        if (V3DkbFile(v, rel, f)) { size_t pn; unsigned char *pk = V3ReadUnz(f, &pn); V3CvfFind cf = { "", v }; v->dkbNPre = 0; v->dkbSky[0] = 0; v->dkbSkyR = 0; v->dkbSkyE = -1; v->dkbFarR = 0;
            if (pk) { ArcSarcEach(pk, pn, V3CvfCb, &cf); free(pk); } if (cf.found[0]) snprintf(vox, sizeof vox, "%s", cf.found); } }
    v->dkbBan = v->dkbBanW = v->dkbFos = 0; snprintf(v->dkbVox, sizeof v->dkbVox, "%s", vox);
    v->dkbNSrc = 0; v->dkbRained = v->dkbRainN = 0; v->dkbNSlotC = 0; v->dkbNBoxMat = 0; v->dkbNVt = 0; v->dkbTexMats = 0; v->dkbNFitC = 0; v->dkbFitParts = 0; v->dkbNWaterE = 0; v->dkbFallE = -1; v->dkbFalls = 0;
    v->ncoll = 0; v->ncinst = 0; memset(v->matList, -1, sizeof v->matList); free(v->cinst); v->cinst = NULL; free(v->corig); v->corig = NULL; free(v->dkbTip); v->dkbTip = NULL;
    if (!v->dkbMv) v->dkbMv = (VoxMatVol *)calloc(1, sizeof(VoxMatVol)); else memset(v->dkbMv, 0, sizeof(VoxMatVol));   // (.344)
    V3StReset(v);                                                // (.364: Smashin' Stats)
    // terrain: every VoxelField
    BymlNode vf = BymlGet(&y, sc, "VoxelField");
    int nField = BymlCount(&y, vf), okField = 0; char ferr[300] = "";
    for (int i = 0; i < nField && !v->cancel; i++) {
        BymlNode o = BymlAt(&y, vf, i); const char *id = BymlStr(&y, BymlGet(&y, o, "Id")); if (!id) continue;
        float T[3], R[3]; V3BymlVec(&y, o, "Translate", T); V3BymlVec(&y, o, "Rotate", R);
        wchar_t rel[400], dir[1024]; swprintf(rel, 400, L"Voxel\\Const\\%hs\\%hs\\Info.bin", vox, id);
        if (!V3DkbFile(v, rel, dir)) { snprintf(ferr, sizeof ferr, "Voxel\\Const\\%s\\%s isn't in the dump.", vox, id); continue; }
        *wcsrchr(dir, L'\\') = 0;
        wchar_t st[160]; swprintf(st, 160, L"Building the terrain (%d of %d)...", i + 1, nField); V3Stage(v, st, 100 + 700 * i / (nField ? nField : 1));
        char e2[300] = "";
        size_t fv0 = p->ntv;
        if (VoxLayerAddField(p, dir, T, R, V3DkbFieldLod(v), &v->cancel, e2, sizeof e2, NULL, NULL, v->dkbMv)) { okField++; char fnm[72]; snprintf(fnm, sizeof fnm, "terrain field %.36s", id); V3SrcMark(v, fv0, p->ntv, fnm, T); }
        else snprintf(ferr, sizeof ferr, "%s: %s", id, e2);
    }
    v->dkbNF = okField;
    for (int k = 0; k < 3; k++) { v->dkbFieldLo[k] = 1e30f; v->dkbFieldHi[k] = -1e30f; }        // (the fields' extent: what "far" means)
    for (size_t q = 0; q < p->ntv; q++) for (int k = 0; k < 3; k++) { float w = p->tv[q * 3 + k]; if (w < v->dkbFieldLo[k]) v->dkbFieldLo[k] = w; if (w > v->dkbFieldHi[k]) v->dkbFieldHi[k] = w; }
    /* (.349) the stage names voxel fields but none could be loaded (AppearLavaStage, BattanWallTowerStage...: their
       Voxel\Const\<scenario> folder isn't in the dump - user .348): its objects are still shown, and the info box says
       which field is missing (before: nothing opened) */
    /* (.347) a stage with no VoxelField at all (the cutscenes - Demo...: their own scenery models and actors -, prefabs,
       the staff roll): no terrain, only its placed objects, where each is placed in the file (a cutscene's start; its
       animation isn't played). Its extent: its objects' (below) */
    // placed objects (models), then their textures
    v->nmtex = 0; for (int i = 0; i < VOX_MAXMAT; i++) { v->partTex[i] = -1; v->waterBlend[i] = 0; } v->terrTex = 0;
    snprintf(v->dkbStg, sizeof v->dkbStg, "%s", stage);   // (the layer's stage file name: per-layer walk starts)
    if (!v->cancel) V3DkbSurface(v, p, stage, scn);
    v->dkbHaveStart = 0;                                          // (walking the layer: where the player starts - PlayerList's first)
    {   BymlNode pl = BymlGet(&y, sc, "PlayerList");
        if (BymlCount(&y, pl) > 0) { V3BymlVec(&y, BymlAt(&y, pl, 0), "Translate", v->dkbStart); v->dkbHaveStart = 1; } }
    if (!v->cancel) V3DkbObjects(v, p, &y, sc);
    if (!v->cancel) V3DkbSkyPut(v, p);
    /* (.353) unticked at first by name (user 19:32, the Forest Layer): ForestLevelBioWaterSurface02 (a water sheet) and
       SunbeamLightActor (the sunbeams) - the user's choice; every entry of theirs, whatever drew it */
    for (int k = 0; k < p->nmat; k++) {
        const char *mn = p->matName[k];
        if (!strncmp(mn, "Object: ForestLevelBioWaterSurface02", 36) || !strncmp(mn, "Object: SunbeamLightActor", 25) || !strncmp(mn, "No model: Not found: SunbeamLightActor", 38)) p->startHidden[k] = 1;
        // (.358: the Landfill's ArenaLevelModel02, 06 and 13 - user 21:57; the whole name, and its split-off entries)
        static const char *const arena[3] = { "Object: ArenaLevelModel02", "Object: ArenaLevelModel06", "Object: ArenaLevelModel13" };
        for (int z = 0; z < 3; z++) if (!strncmp(mn, arena[z], 25) && (mn[25] == 0 || mn[25] == ' ')) p->startHidden[k] = 1;
        // (.359: the Groove's SoundLevelShadowModel00 - user 22:39)
        if (!strncmp(mn, "Object: SoundLevelShadowModel00", 31) && (mn[31] == 0 || mn[31] == ' ')) p->startHidden[k] = 1;
        // (.361: the Feast's MeltLevelModel61 and 96 - user 23:15)
        if ((!strncmp(mn, "Object: MeltLevelModel61", 24) || !strncmp(mn, "Object: MeltLevelModel96", 24)) && (mn[24] == 0 || mn[24] == ' ')) p->startHidden[k] = 1;
        // (.362: Planet Core's CoreLevelModel04 - user 23:43; not ticked for walking either)
        if (!strncmp(mn, "Object: CoreLevelModel04", 24) && (mn[24] == 0 || mn[24] == ' ')) p->startHidden[k] = 1;
        /* (.362) New Donk City (user 00:01): ticked at first - every CityLevelModelNN but 00, 09 and 21 (left as they were), and
           DemoActorNDCFloatingDisplayLarge, NDCFloatingDisplayLarge, DemoActorCityLevelModel79 / 85 / BossStage, KingKRoolLv2,
           KingKRoolNormalModel, CannonBarrelTarget - whatever unticked them before (their names, switches, demo actors) */
        if (!strncmp(mn, "Object: CityLevelModel", 22) && mn[22] >= '0' && mn[22] <= '9' && mn[23] >= '0' && mn[23] <= '9' && (mn[24] == 0 || mn[24] == ' ')
            && strncmp(mn + 22, "00", 2) && strncmp(mn + 22, "09", 2) && strncmp(mn + 22, "21", 2)) p->startHidden[k] = 0;
        {   static const char *const ndc[] = { "DemoActorNDCFloatingDisplayLarge", "NDCFloatingDisplayLarge", "DemoActorCityLevelModel79",
                "DemoActorCityLevelModel85", "DemoActorCityLevelModelBossStage", "KingKRoolLv2", "KingKRoolNormalModel", "CannonBarrelTarget",
                "CityLevelDecoModel89" };   // (.363: user .362)
            for (int z = 0; z < 9; z++) { size_t L = strlen(ndc[z]);
                if (!strncmp(mn, "Object: ", 8) && !strncmp(mn + 8, ndc[z], L) && (mn[8 + L] == 0 || mn[8 + L] == ' ')) p->startHidden[k] = 0; } }
    }
    if (!okField) {                                              // (.347: no terrain - the objects' extent instead; .349: or none loaded)
        for (size_t q = 0; q < p->ntv; q++) for (int k = 0; k < 3; k++) { float w = p->tv[q * 3 + k]; if (w < v->dkbFieldLo[k]) v->dkbFieldLo[k] = w; if (w > v->dkbFieldHi[k]) v->dkbFieldHi[k] = w; }
        if (!p->ntv) { for (int k = 0; k < 3; k++) { v->dkbFieldLo[k] = -50; v->dkbFieldHi[k] = 50; } }
        if (!ferr[0]) snprintf(ferr, sizeof ferr, "this stage has no terrain (no VoxelField) - only its placed objects are shown");
        else { char t[300]; snprintf(t, sizeof t, "the voxel field isn't in the dump (%.120s) - the terrain is drawn from the stage's %d voxel shapes and parts instead; erase / dig shapes aren't cut away (in the list, unticked)", ferr, v->dkbVoxEd); snprintf(ferr, sizeof ferr, "%s", t); }
    }
    free(v->dkbPreArc); free(v->dkbNatArc); v->dkbPreArc = v->dkbNatArc = NULL; v->dkbArcTried = 0;
    v->dkbNSlotC = 0;
    if (!v->cancel) v->dkbGameCol = V3DkbGameColours(v, p);
    if (!v->cancel && v->nmtex) V3LoadModelTextures(v);
    if (!v->cancel) V3DkbVoxTex(v, p);
    if (!v->cancel) V3DkbUntextured(v, p);
    if (!v->cancel && v->dkbMv) {   /* (.344) materials found only as a field voxel's second material, or only in object layers every cell
                                       of which went to another layer: listed too (nothing to draw - ticking them does nothing), named so */
        VoxMatVol *mv = v->dkbMv;
        for (int e = 0; e < p->nmat && e < VOX_MAXMAT; e++) {
            if (p->matCount[e] || strncmp(p->matName[e], "Material: ", 10)) continue;
            const char *suf = mv->blend[e] > 0 && mv->objHid[e] > 0 ? " (blended / inside)" : mv->blend[e] > 0 ? " (blended only)" : mv->objHid[e] > 0 ? " (inside other layers)" : NULL;
            if (!suf) continue;
            char nm[VOX_MATN]; snprintf(nm, sizeof nm, "%.*s%s", (int)(VOX_MATN - 1 - strlen(suf)), p->matName[e], suf);
            snprintf(p->matName[e], VOX_MATN, "%s", nm);
            p->matCount[e] = mv->blendN[e] ? mv->blendN[e] : 1;
        }
    }
    if (p->ttex) for (size_t t = 0; t < p->nti; t++) if (p->ttex[t] != 0xFFFF && (p->ttex[t] >= v->nmtex || v->mtexTex[p->ttex[t]] < 0)) p->ttex[t] = 0xFFFF;   // (a texture not found: plain colour)
    if (!v->cancel) V3StBuild(v, p);                             // (.364: Smashin' Stats)
    {   size_t L = 0; v->dkbFigTxt[0] = 0;                           // the figures' plain parts, and why
        for (int f = 0; f < v->dkbNFigP; f++) { uint16_t sl = v->dkbFigP[f].sl; char w[200];
            if (sl == 0xFFFF) snprintf(w, sizeof w, "%s %s (no texture given)", v->dkbFigP[f].o, v->dkbFigP[f].pt);
            else if (sl >= v->nmtex || v->mtexTex[sl] < 0) snprintf(w, sizeof w, "%s %s (texture %s didn't load)", v->dkbFigP[f].o, v->dkbFigP[f].pt, sl < v->nmtex ? v->mtexName[sl] : "?");
            else if (v->dkbFigP[f].fit) snprintf(w, sizeof w, "%s %s (fitted: %s, loaded)", v->dkbFigP[f].o, v->dkbFigP[f].pt, v->mtexName[sl]);   // (.314: the fitted ones too - Dangoro's ball still plain in .313 with nothing listed)
            else continue;
            if (L + strlen(w) + 4 < sizeof v->dkbFigTxt) L += (size_t)snprintf(v->dkbFigTxt + L, sizeof v->dkbFigTxt - L, "%s%s", L ? "; " : "", w); } }
    // bananas
    V3Stage(v, L"Placing the bananas and fossils...", 850);
    const float mr = 1.5f;   // marker half size (our choice; the size slider multiplies it - 2 x at first)
    int capM = 0; v->cv0 = p->ntv;
    V3CollMdl cmdl[8]; int ncm = 0; v->dkbCollMdl = 0; char fosActor[64] = "";
    {   wchar_t f[1024]; size_t n; unsigned char *a = V3DkbFile(v, L"BananamondInfoList.alsarc.zs", f) ? V3ReadUnz(f, &n) : NULL;
        char mem[160]; snprintf(mem, sizeof mem, "%s.ss__BananamondInfoList.bgyml", level);
        size_t ln = 0; const unsigned char *lb = a ? V3SarcGet(a, n, mem, &ln) : NULL;
        if (lb) {
            Byml by; BymlNode br = BymlOpen(&by, lb, ln), list = BymlGet(&by, br, "Bananamond");
            for (int i = 0; i < BymlCount(&by, list); i++) {
                BymlNode e = BymlAt(&by, list, i);
                const char *oid = BymlStr(&by, BymlGet(&by, e, "ObjId")), *st = BymlStr(&by, BymlGet(&by, e, "Stage"));
                if (!oid || !st || strcmp(st, stage)) continue;
                int num = (int)BymlFloat(BymlGet(&by, e, "BananamondNum"), 1);
                float T[3]; char on[96]; int linked = 0;
                float Rr[3] = { 0, 0, 0 }; if (!V3DkbFind(&y, sc, oid, T, on, sizeof on, &linked, Rr)) continue; if (linked) Rr[0] = Rr[1] = Rr[2] = 0;
                char en[VOX_MATN];
                if (linked) snprintf(en, sizeof en, "Collectable: Banana: reward from %.28s", on);
                else if (num > 1) snprintf(en, sizeof en, "Collectable: Banana: %.26s (worth %d)", on, num);
                else snprintf(en, sizeof en, "Collectable: Banana: %.40s", on);
                char tip[200], worth[24] = ""; if (num > 1 && linked) snprintf(worth, sizeof worth, " (worth %d)", num);
                snprintf(tip, sizeof tip, "%s%s  at x %.1f, z %.1f, height %.1f", en + 13, worth, T[0], T[2], T[1]);   // (after "Collectable: ")
                {   int eb = VoxEntryNamed(p, en);   // (a reward from something else: the plain banana - ours)
                    if (!V3DkbModelMarker(v, p, eb, T, Rr, !strncmp(on, "Bananamond", 10) ? on : "BananamondSub", tip, &capM, cmdl, &ncm)) V3DkbMarker(v, p, eb, T, mr, 0, tip, &capM); }
                V3DkbNameMark(v, on, NULL, en); v->dkbBan++; v->dkbBanW += num > 0 ? num : 1;
            }
        }
        free(a);
    }
    // fossils
    {   wchar_t f[1024]; size_t n; unsigned char *a = V3DkbFile(v, L"FossilList.alsarc.zs", f) ? V3ReadUnz(f, &n) : NULL;
        static const char *const kind[3] = { "", "Rare", "RareSuper" };
        for (int k = 0; a && k < 3; k++) {
            char mem[160]; snprintf(mem, sizeof mem, "Fossil%s%s.ss__FossilList.bgyml", level, kind[k]);
            size_t ln = 0; const unsigned char *lb = V3SarcGet(a, n, mem, &ln); if (!lb) continue;
            Byml fy; BymlNode fr = BymlOpen(&fy, lb, ln), ids = BymlGet(&fy, fr, "IdList");
            char en[VOX_MATN]; snprintf(en, sizeof en, "Collectable: Fossil: %s", k ? kind[k] : "Normal");
            for (int i = 0; i < BymlCount(&fy, ids); i++) {
                const char *oid = BymlStr(&fy, BymlAt(&fy, ids, i)); if (!oid) continue;
                float T[3]; char on[96]; int linked = 0;
                float Rr[3] = { 0, 0, 0 }; if (!V3DkbFind(&y, sc, oid, T, on, sizeof on, &linked, Rr)) continue; if (linked) Rr[0] = Rr[1] = Rr[2] = 0;
                char en2[VOX_MATN]; if (linked) snprintf(en2, sizeof en2, "%s (reward)", en); else snprintf(en2, sizeof en2, "%s", en);
                char tip[200], from[80] = ""; if (linked) snprintf(from, sizeof from, " from %s", on);
                snprintf(tip, sizeof tip, "%s%s  at x %.1f, z %.1f, height %.1f", en2 + 13, from, T[0], T[2], T[1]);
                if (!strncmp(on, "Fossil", 6)) snprintf(fosActor, sizeof fosActor, "%s", on);
                {   int ef = VoxEntryNamed(p, en2); char fa[64]; snprintf(fa, sizeof fa, "%s", !strncmp(on, "Fossil", 6) ? on : fosActor[0] ? fosActor : "");
                    if (!fa[0]) snprintf(fa, sizeof fa, "Fossil%.40s", level);   // (a reward with no fossil placed yet: the stage's fossil - ours)
                    if (!V3DkbModelMarker(v, p, ef, T, Rr, fa, tip, &capM, cmdl, &ncm)) V3DkbMarker(v, p, ef, T, mr, 1, tip, &capM); }
                V3DkbNameMark(v, on, NULL, en2); v->dkbFos++;
            }
        }
        free(a);
    }
    for (int i = 0; i < v->dkbNm; i++) {                             // things placed without a model: grey boxes, unticked at first
        char en[VOX_MATN]; snprintf(en, sizeof en, "No model: %.53s", v->dkbNmPt[i].nm);
        int had = p->nmat, e = VoxEntryNamed(p, en); if (e >= had && e >= 0) p->startHidden[e] = 1;
        const char *why = !strncmp(v->dkbNmPt[i].nm, "Effect only", 11) ? " (a particle effect in the game, no model)" : !strncmp(v->dkbNmPt[i].nm, "Logic only", 10) ? " (nothing drawn in the game)" : " (has a model setting we couldn't follow)";
        char tip[200]; snprintf(tip, sizeof tip, "%s%s  at x %.1f, z %.1f, height %.1f", v->dkbNmPt[i].nm, why, v->dkbNmPt[i].T[0], v->dkbNmPt[i].T[2], v->dkbNmPt[i].T[1]);
        V3DkbMarker(v, p, e, v->dkbNmPt[i].T, mr * 0.6f, 1, tip, &capM);
    }
    for (int k = 0; k < v->dkbNZip; k++)                       // the zip lines' cables (straight, our choice)
        V3DkbCable(v, p, "Object: ZipLine (cable)", v->dkbZip[k].a, v->dkbZip[k].b, 0.075f);
    for (int k = 0; k < v->dkbNWorldEnd; k++)                  // the world's end (WorldEndBorderArea): see-through red, unticked at first
        V3DkbAreaCyl(v, p, "Area: WorldEndBorderArea", v->dkbWorldEnd[k].T, v->dkbWorldEnd[k].R, v->dkbWorldEnd[k].S);
    for (int k = 0; k < ncm; k++) if (cmdl[k].ok) V3DkbMdlFree(&cmdl[k].d);
    if (v->dkbCollMdl && !v->cancel) {                              // their textures (the others were loaded before them)
        V3LoadModelTextures(v);
        if (p->ttex) for (size_t t = 0; t < p->nti; t++) if (p->ttex[t] != 0xFFFF && (p->ttex[t] >= v->nmtex || v->mtexTex[p->ttex[t]] < 0)) p->ttex[t] = 0xFFFF;
    }
    free(sarc);
    {   size_t nv = p->ntv - v->cv0;                                 // (the 1 x copy, for the size slider)
        v->corig = nv ? (float *)malloc(nv * 3 * sizeof(float)) : NULL;
        if (v->corig) memcpy(v->corig, p->tv + v->cv0 * 3, nv * 3 * sizeof(float));
        /* every layer starts at 1 x unless you've moved the slider - then your size is kept (user .305: DK Island
           started at 2 x - its plain markers' old default - and that was carried on to Hilltop) */
        if (v->collScale <= 0 || !v->collUser) v->collScale = 1;
        if (V3CollS(v) != 1) V3CollApplyScale(v); }
    p->isTriMesh = 1; p->tShared = 1;
    snprintf(v->dkbErr, sizeof v->dkbErr, "%s", ferr);          // (some field missing: said in the info box, the rest still drawn)
    V3Stage(v, L"Finishing...", 990);
    return 1;
}

static DWORD WINAPI V3Worker(LPVOID p) {
    V3Job *j = (V3Job *)p;
    V3 *v = j->v;
    t_v3Cancel = &v->cancel;                              // (this thread's parallel jobs stop when the view closes / loads again)
    if (j->doLoad) {
        int ok = !wcscmp(v->geom, L"phive") ? VoxLoadPhive(&v->part, v->dir) : !wcscmp(v->geom, L"terrain") ? VoxLoadTerrain(&v->part, v->dir) : V3IsTerrainGrid(v) ? V3LoadTerrainGrid(v) : !wcscmp(v->geom, L"bfres") ? VoxLoadBfres(&v->part, v->dir)
               : !wcscmp(v->geom, L"cloth") ? V3LoadClothView(v) : V3IsDkbLayer(v) ? V3LoadDkbLayer(v)
               : v->geom[0] ? VoxLoadObject(&v->part, v->dir, v->geom) : VoxLoad(&v->part, v->dir);
        if (ok && v->part.isModel) {
            v->bodyN = v->part.skN;
            if (v->part.skN && v->part.vBone) {
                V3AttachParts(v);
                const wchar_t *fh = wcsrchr(v->dir, L'\\'); fh = fh ? fh + 1 : v->dir;
                char hbBase[300]; snprintf(hbBase, sizeof hbBase, "%ls", fh); char *dt = strchr(hbBase, '.'); if (dt) *dt = 0;
                V3LoadHelperBones(v, hbBase);
            }
            {   // cloth physics: the opened .bphcl, or the model's own and its attachments'
                const wchar_t *fn = wcsrchr(v->dir, L'\\'); fn = fn ? fn + 1 : v->dir;
                char base[300]; snprintf(base, sizeof base, "%ls", fn); char *dot = strchr(base, '.'); if (dot) *dot = 0;
                if (!wcscmp(v->geom, L"cloth")) { V3AddClothFile(v, v->dir, NULL, ""); for (int a = 0; a < v->nAtt; a++) { wchar_t p[1024]; if (v->att[a].defShown && V3FindCloth(v, v->att[a].name, p)) { char pre[40]; snprintf(pre, sizeof pre, "%s: ", v->att[a].name); V3AddClothFile(v, p, v->att[a].Tb, pre); } } }
                else V3AddCloths(v, base);
            }
            V3LoadTextures(v);
            V3LoadFace(v);
            // animation files: X.anim.bfres.zs beside X.Y.bfres.zs, plus files shared under another name
            if (v->part.skN && v->part.vBone) {
                v->hasSkeleton = 1;
                const wchar_t *fn = wcsrchr(v->dir, L'\\'); fn = fn ? fn + 1 : v->dir;
                wchar_t base[300]; swprintf(base, 300, L"%ls", fn); wchar_t *dot = wcschr(base, L'.'); if (dot) *dot = 0;
                wchar_t names[V3AN_MAX][300]; int nn = V3AnimNames(base, names);
                wchar_t gotEnd[8][16]; int ngot = 0;              // DriverA_..._Kart etc.: the first file per ending
                wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
                for (int k = 0; k < nn && v->nAnimFiles < 15; k++) {
                    wchar_t ap[1024]; swprintf(ap, 1024, L"%ls", v->dir);
                    wchar_t *slash = wcsrchr(ap, L'\\'); if (slash) swprintf(slash + 1, 1024 - (slash + 1 - ap), L"%ls.anim.bfres.zs", names[k]);
                    int found = GetFileAttributesW(ap) != INVALID_FILE_ATTRIBUTES;
                    for (int r = 0; r < nr && !found; r++) { swprintf(ap, 1024, L"%ls\\Model\\%ls.anim.bfres.zs", roots[r], names[k]); found = GetFileAttributesW(ap) != INVALID_FILE_ATTRIBUTES; }
                    if (!found) continue;
                    const wchar_t *end = !wcsncmp(names[k], L"DriverA_", 8) ? wcsrchr(names[k], L'_') : NULL;
                    if (end) { int dup = 0; for (int q = 0; q < ngot; q++) if (!wcscmp(gotEnd[q], end)) dup = 1; if (dup) continue; if (ngot < 8) swprintf(gotEnd[ngot++], 16, L"%ls", end); }
                    BfAnimFile f;
                    if (!BfAnimFileOpen(&f, ap)) continue;
                    V3ColScan(v, &f, ap);                                       // colour clips, for the Colours list
                    if (!f.nplay) { BfAnimFileFree(&f); continue; }            // material colour clips only
                    int i = v->nAnimFiles++;
                    swprintf(v->animFiles[i], 1024, L"%ls", ap); v->animFileCount[i] = f.count;
                    // start with the file that moves bones and has the most clips (PlayerAnimation for DK,
                    // PaulineAnimation rather than Pauline's own 1-clip file), else the first one
                    if (!v->anims.count || (!v->anims.nsk && f.nsk) || (!v->anims.nsk == !f.nsk && f.count > v->anims.count)) { BfAnimFileFree(&v->anims); v->anims = f; v->animFileSel = i; } else BfAnimFileFree(&f);
                }
            }
        }
        PostMessageW(v->wnd, WM_V3_LOADED, 0, ok);
        if (!ok) { free(j); return 0; }
        // window picks LOD and starts the mesh build after LOADED
        free(j); return 0;
    }
    VoxMesh *m = (VoxMesh *)calloc(1, sizeof(VoxMesh));
    if (m && !VoxBuildMesh(&v->part, m, j->lod, j->hidden, &v->cancel, &v->progress)) { free(m); m = NULL; }
    PostMessageW(v->wnd, WM_V3_MESHED, (WPARAM)j->gen, (LPARAM)m);
    free(j);
    return 0;
}

static void V3StartJob(V3 *v, int doLoad) {
    V3Job *j = (V3Job *)calloc(1, sizeof(V3Job));
    if (!j) return;
    j->v = v; j->doLoad = doLoad; j->lod = v->lodSel; j->gen = ++v->gen;
    memcpy(j->hidden, v->hidden, sizeof j->hidden);
    for (int m = 0; m < VOX_MAXMAT; m++) if (v->visCtl[m]) j->hidden[m] = 0;      // shown / hidden while drawing instead
    v->cancel = 0; v->progress = 0;
    if (doLoad) { V3Stage(v, L"Loading...", -1); V3LoadUI(v, 1); }
    if (!v->busyOn) v->busyT0 = GetTickCount();
    v->thread = CreateThread(NULL, 0, V3Worker, j, 0, NULL);
    if (!v->thread) { free(j); return; }
    SetTimer(v->wnd, V3_TIMER_PROGRESS, 200, NULL);
}

// the whole terrain: load it again from the tiles for the chosen resolution (low: the 21 biggest tiles; full: 85)
static void V3MatCat(V3 *v, int id, char out[VOX_MATN]);
static void V3ReloadWorld(V3 *v) {
    if (v->thread) { v->reloadPending = 1; v->cancel = 1; return; }
    if (v->partOk && v->part.nmat) {                      // remember the list's ticks by name (the next area / level has its own entries)
        int n = v->part.nmat < VOX_MAXMAT ? v->part.nmat : VOX_MAXMAT;
        char (*nn)[VOX_MATN] = (char (*)[VOX_MATN])realloc(v->keepName, (size_t)(v->nkeep + n) * VOX_MATN); unsigned char *nh = (unsigned char *)realloc(v->keepHidden, (size_t)(v->nkeep + n));
        if (nn) v->keepName = nn; if (nh) v->keepHidden = nh;
        if (nn && nh) for (int k = 0; k < n; k++) {
            int q = 0; while (q < v->nkeep && strcmp(v->keepName[q], v->part.matName[k])) q++;
            if (q == v->nkeep) { snprintf(v->keepName[q], VOX_MATN, "%s", v->part.matName[k]); v->nkeep++; }
            v->keepHidden[q] = v->hidden[k];
        }
    }
    // (whole groups: only what you tick / untick as a group counts - V3KgSet in V3ListTicked. Worked out from each area, a
    // square with only some of a group's things, all ticked, made the whole group "all ticked" for every square after it)
    if (v->dropKeep) { v->nkeep = 0; v->dropKeep = 0; v->nkg = 0; }   // back to game colours from a layer: the usual ticks again
    v->partOk = 0; v->rebuildPending = 0;
    VoxFreePart(&v->part);
    memset(v->hidden, 0, sizeof v->hidden);
    if (V3IsDkbLayer(v)) swprintf(v->status, 256, V3ResPos(v) == 2 ? L"Loading the layer at full resolution..." : V3ResPos(v) == 1 ? L"Loading the layer at high resolution..." : L"Loading the layer at low resolution..."); else
    swprintf(v->status, 256, v->resFull ? L"Loading the terrain at full resolution (every object - this takes a while)..." : v->lodSel == 1 ? L"Loading the terrain at high resolution..." : L"Loading the terrain at low resolution...");
    V3SetInfo(v, v->status);
    v->loading = 1;
    V3StartJob(v, 1);
}
/* a sublayer chosen in the box: its stage (StageData\<stage>.alsarc.zs - the update's copy first, then the base game's,
   then the DLC's), opened as the 3D view button would (scenario 1, the usual ticks), the camera on its map box; the
   same stage: just the camera */
static void V3WalkStop(V3 *v);
static void V3ResetView(V3 *v);
static void V3SublPick(V3 *v, int row) {
    if (row < 0 || row >= V3_NSUBL || !V3IsDkbLayer(v)) return;
    const struct V3Subl *e = &g_subl[row];
    char st[128]; V3DkbStageName(v, st, sizeof st);
    if (!_stricmp(st, e->stage) && v->partOk && !v->thread) {        // the same stage: move the camera
        v->dkbWantFloor = e->floor;
        if (!V3DkbFrameFloor(v)) V3ResetView(v);
        InvalidateRect(v->gl, NULL, FALSE); return;
    }
    wchar_t rel[200], f[1024]; swprintf(rel, 200, L"StageData\\%hs.alsarc.zs", e->stage);
    wchar_t roots[16][1024]; int nr = V3DkbRoots(v, roots), found = 0;
    for (int pass = 0; pass < 3 && !found; pass++) for (int r = 0; r < nr && !found; r++) {   // updates, then base, then the rest (DLC)
        int up = wcsstr(roots[r], L"\\updates\\") != NULL, base = wcsstr(roots[r], L"\\base\\") != NULL;
        if ((pass == 0 && !up) || (pass == 1 && !base) || (pass == 2 && (up || base))) continue;
        swprintf(f, 1024, L"%ls\\%ls", roots[r], rel); if (GetFileAttributesW(f) != INVALID_FILE_ATTRIBUTES) found = 1;
    }
    if (!found) {
        wchar_t msg[1200]; swprintf(msg, 1200, L"%hs: its file, StageData\\%hs.alsarc.zs, isn't in the dump (looked in the update's, the base game's and the DLC's romfs).", e->lbl, e->stage);
        MessageBoxW(v->wnd, msg, L"Sublayer", MB_OK | MB_ICONINFORMATION);
        SendMessageW(v->slCb, CB_SETCURSEL, V3SublRow(v), 0); return;
    }
    if (v->walk) { SendMessageW(v->walkCb, BM_SETCHECK, BST_UNCHECKED, 0); V3WalkStop(v); }
    swprintf(v->dir, 2048, L"%ls", f); swprintf(v->geom, 2048, L"dkblayer:1");
    {   const wchar_t *t = NULL, *k;                       // the title: from updates\ / base\ / dlc\ (else romfs\) on
        if ((k = wcsstr(f, L"\\updates\\")) || (k = wcsstr(f, L"\\base\\")) || (k = wcsstr(f, L"\\dlc\\")) || (k = wcsstr(f, L"\\romfs\\"))) t = k + 1; else t = f;
        swprintf(v->title, 512, L"3D view - %ls - layer map", t); SetWindowTextW(v->wnd, v->title); }
    v->dkbWantFloor = e->floor; v->dropKeep = 1; v->viewPending = 1;
    V3ReloadWorld(v);
}
static void V3WalkPump(V3 *v);
static void V3RequestBuild(V3 *v) {
    if (!v->partOk) return;
    if (v->walk && v->wAreaOn) {
        // a tick changed: the kept tiles load again with the new ticks (by name), nearest first. A tile that has just
        // loaded (wLoadBuild) is built as usual - that's how its mesh is made.
        if (!v->wLoadBuild) for (int t = 0; t < 6; t++) v->wTile[t].stale = 1;
        if (!v->wTileLoading) { V3WalkPump(v); return; }
    }
    if (v->thread) { v->rebuildPending = 1; v->cancel = 1; return; }
    swprintf(v->status, 256, L"Building the surface...");
    V3StartJob(v, 0);
    InvalidateRect(v->info, NULL, TRUE);
}

/* ------------------------------------------------------------------ info text */
static void V3Num(wchar_t *out, size_t n, double x) {
    if (x >= 1e6) swprintf(out, n, L"%.2f million", x / 1e6);
    else if (x >= 1e4) swprintf(out, n, L"%.0f,%03.0f", floor(x / 1000), fmod(x, 1000));
    else swprintf(out, n, L"%.0f", x);
}
static void V3SetInfo(V3 *v, const wchar_t *t) {                  // the info box: new text, same scroll position
    wchar_t old[6300]; GetWindowTextW(v->info, old, 6300); if (!wcscmp(old, t)) return;
    int first = (int)SendMessageW(v->info, EM_GETFIRSTVISIBLELINE, 0, 0);
    SetWindowTextW(v->info, t);
    if (first > 0) SendMessageW(v->info, EM_LINESCROLL, 0, first);
}
static const wchar_t *V3W(const char *s);
static void V3UpdateInfo(V3 *v) {
    wchar_t t[12288], a[64], b[64], c[64];
    if (!v->partOk) { V3SetInfo(v, v->status); return; }
    VoxPart *p = &v->part;
    V3Num(a, 64, (double)p->solid); V3Num(b, 64, (double)p->surface); V3Num(c, 64, (double)v->tris);
    if (p->isModel) {
        float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
        for (size_t i = 0; i < p->ntv; i++) for (int k = 0; k < 3; k++) { float q = p->tv[i * 3 + k]; if (q < lo[k]) lo[k] = q; if (q > hi[k]) hi[k] = q; }
        wchar_t tv[64], tt[64]; V3Num(tv, 64, (double)p->ntv); V3Num(tt, 64, (double)p->nti);
        wchar_t attTxt[600] = L"";
        if (v->nAtt) {
            int ties = 0; for (int a = 0; a < v->nAtt; a++) if (strstr(v->att[a].name, "Tie")) ties++;
            swprintf(attTxt, 600, L"Attached: %ls%ls\r\n", v->nAtt > ties ? L"head (on NeckPoint)" : L"",
                     ties ? (v->nAtt > ties ? L", ties (on TiePoint; Tie00 shown, tick others below)" : L"ties (on TiePoint)") : L"");
        } else if (!v->anims.count && v->hasSkeleton) swprintf(attTxt, 600, L"No animation file found for it: pick one from the list\r\n");
        if (v->nCloth) { size_t l = wcslen(attTxt); swprintf(attTxt + l, 600 - l, L"Cloth physics: %hs\r\n", v->clothInfo); }
        swprintf(t, 1600, L"Model (BFRES): %hs%ls\r\nSize: %.2f \x00D7 %.2f \x00D7 %.2f   Bones: %d\r\n"
                          L"Parts (shapes): %d   Materials: %d\r\nVertices: %ls   Triangles: %ls\r\n"
                          L"Textures (colour maps) found: %d of %d%ls\r\n%ls%ls",
                 p->modelName, p->nmodels > 1 ? L" (several models)" : L"", p->ntv ? hi[0] - lo[0] : 0, p->ntv ? hi[1] - lo[1] : 0, p->ntv ? hi[2] - lo[2] : 0,
                 p->nbones, p->sections, p->nmaterials, tv, tt, v->texFound, v->texWanted,
                 v->texFound < v->texWanted ? L" (looked in romfs\\Tex; parts without one use a plain colour)" : L"",
                 attTxt, v->status);
        V3SetInfo(v, t); return;
    }
    if (p->isTriMesh) {
        float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
        for (size_t i = 0; i < p->ntv; i++) for (int k = 0; k < 3; k++) { float q = p->tv[i * 3 + k]; if (q < lo[k]) lo[k] = q; if (q > hi[k]) hi[k] = q; }
        wchar_t tv[64], tt[64]; V3Num(tv, 64, (double)p->ntv); V3Num(tt, 64, (double)p->nti);
        if (!strncmp(p->shapeType, "terrain", 7)) {
            swprintf(t, 1600, L"Terrain height map: %hs\r\nSize: %.1f \x00D7 %.1f \x00D7 %.1f\r\nVertices: %ls   Triangles: %ls\r\n%ls: %d%ls%ls\r\n%ls",
                     p->shapeType, p->ntv ? hi[0] - lo[0] : 0, p->ntv ? hi[1] - lo[1] : 0, p->ntv ? hi[2] - lo[2] : 0, tv, tt,
                     p->gcol && p->overlay ? L"Ground coloured by the chosen layer; ground materials" : p->gcol ? L"Game colours (color_mul2); ground materials" : !strncmp(p->matName[0], "height band", 11) ? L"Height bands (no .mate file beside it)" : L"Ground materials (from the .mate file)", p->nmat,
                     v->walk ? L"" : L"\r\nTriangles shown: ", v->walk ? L"" : v->haveMesh ? c : L"-", v->status);
            {   // textures held, and roughly what they take on the graphics card (RGBA, + 1/3 for the smaller copies)
                double mb = 0; int held = 0;
                for (int k = 0; k < v->ntex; k++) if (v->tex[k].id || v->tex[k].rgba) { held++; mb += (double)v->tex[k].w * v->tex[k].h * 4 * 4 / 3 / 1048576.0; }
                wchar_t hn[64], dn[64]; V3Num(hn, 64, (double)held); V3Num(dn, 64, (double)v->texDropped);
                size_t l = wcslen(t);
                swprintf(t + l, 1600 - l, L"\r\nTextures: %ls, ~%.0f MB GPU%ls%ls%ls", hn, mb,
                         v->texDropped ? L" (" : L"", v->texDropped ? dn : L"", v->texDropped ? L" didn't fit - drawn without)" : L"");
            }
            if (v->nprb && v->prbSel > 0) {
                size_t l = wcslen(t); wchar_t pn[64]; V3Num(pn, 64, (double)v->nprb);
                if (v->prbSel <= 8) swprintf(t + l, 1600 - l, L"\r\nLight probes (%hs%hs): %ls dots, values %d-%d as red, green, blue (square root; full at %.3g)", v->prbFile, v->nprbFine ? " + finer .dlpg grids" : "", pn, (v->prbSel - 1) * 3 + 1, (v->prbSel - 1) * 3 + 3, v->prbHi[0]);
                else swprintf(t + l, 1600 - l, L"\r\nLight probes (%hs%hs): %ls dots, value %d: blue %.3g ... red %.3g", v->prbFile, v->nprbFine ? " + finer .dlpg grids" : "", pn, v->prbSel - 8, v->prbLo[0], v->prbHi[0]);
            }
            if (v->nsnd && v->sndSel > 0) {
                size_t l = wcslen(t); wchar_t pn[64]; V3Num(pn, 64, (double)v->nsnd);
                static const char *how[4] = { "files A_B = x_z, cells row by row", "files A_B = x_z, cells column by column", "files A_B = z_x, cells row by row", "files A_B = z_x, cells column by column" };
                swprintf(t + l, 1600 - l, L"\r\nSound probes: %ls, %hs: blue %.3g ... red %.3g (placed: %hs)", pn, V3SoundName(v->sndSel), v->sndLo, v->sndHi, v->sndOrient >= 0 && v->sndOrient < 4 ? how[v->sndOrient] : "?");
            }
            V3SetInfo(v, t); return;
        }
        if (V3IsDkbLayer(v)) {
            int sc = _wtoi(v->geom + 9); const char *sl = sc >= 1 && sc <= 12 ? v->scnLbl[sc - 1] : "";
            wchar_t nmTxt[260] = L"", nmMore[40] = L"", sfTxt[200] = L"none (no ProceduralPlacement file for this scenario)";
            if (v->dkbSurfFile) swprintf(sfTxt, 200, L"%d placed (%d models)%ls", v->dkbSurf, v->dkbSurfKinds, v->dkbSurfSkip ? L" - some left out (no model / too many to draw)" : L"");
            if (v->dkbNoModel) { swprintf(nmTxt, 260, L"%d (%d kinds", v->dkbNoModel, v->dkbNoModelKinds); swprintf(nmMore, 40, L" - in the list as No model)"); }
            wchar_t blendTxt[1200] = L"";   // (.344) second (blended) materials, biggest first, and object layers wholly inside others
            if (v->dkbMv) {
                const VoxMatVol *mv = v->dkbMv; int used[VOX_MAXMAT] = { 0 }, o = 0, nb = 0;
                for (int pass = 0; pass < 2; pass++) {
                    const double *a = pass ? mv->objHid : mv->blend; int shown = 0; double rest = 0; int restN = 0;
                    for (int e = 0; e < p->nmat && e < VOX_MAXMAT; e++) used[e] = 0;
                    for (;;) {
                        int best = -1; for (int e = 0; e < p->nmat && e < VOX_MAXMAT; e++) if (!used[e] && a[e] > 0 && (best < 0 || a[e] > a[best])) best = e;
                        if (best < 0) break; used[best] = 1;
                        if (shown < 10 && o < 1000) {
                            const char *nm = p->matName[best] + 10; const char *c2 = strstr(nm, ": "); if (c2) nm = c2 + 2;
                            if (!shown) o += swprintf(blendTxt + o, 1200 - o, pass ? L"\r\nVoxel object layers wholly inside other layers (m\x00B3): " : L"\r\nSecond (blended) materials in the terrain voxels, not drawn (m\x00B3): ");
                            o += swprintf(blendTxt + o, 1200 - o, L"%ls%ls %.1f%ls", shown ? L", " : L"", V3W(nm), a[best], !pass && mv->first[best] <= 0 && mv->obj[best] <= 0 ? L" (only blended)" : L"");
                            shown++; nb++;
                        } else { rest += a[best]; restN++; }
                    }
                    if (restN && o < 1100) o += swprintf(blendTxt + o, 1200 - o, L" and %d more (%.1f)", restN, rest);
                }
                (void)nb;
            }
            swprintf(t, 12288, L"Layer map: %hs\r\nSize: %.0f \x00D7 %.0f \x00D7 %.0f   Voxel fields: %d (Voxel\\Const\\%hs)%hs%hs\r\n"
                              L"Bananas: %d (%d places)   Fossils: %d\r\nObjects: %d placed (%d models; %d only inside other objects' links)%ls%ls%ls\r\nSurface objects (grass, flowers, small rocks): %ls\r\nMaterial colours from the game: %d   Material changes on placed voxel parts: %d (%d voxels)%ls\r\nWithout a texture: %d%hs%hs%hs%hs%hs%hs\r\nVertices: %ls   Triangles: %ls\r\nTriangles shown: %ls\r\n%ls",
                     sl, p->ntv ? hi[0] - lo[0] : 0, p->ntv ? hi[1] - lo[1] : 0, p->ntv ? hi[2] - lo[2] : 0, v->dkbNF, v->dkbVox,
                     v->dkbErr[0] ? (v->dkbNF ? "\r\nMissing: " : "\r\nNote: ") : "", v->dkbErr, v->dkbBanW, v->dkbBan, v->dkbFos, v->dkbObj, v->dkbObjModels, v->dkbLinkedObj, nmTxt[0] ? L"; without a model file: " : L"", nmTxt, nmMore, sfTxt, v->dkbGameCol, v->dkbRainN, v->dkbRained, blendTxt, v->dkbNUntex, v->dkbNUntex ? " - " : "", v->dkbUntex, v->dkbNReplMiss ? "\r\nVoxel material for a part not found: " : "", v->dkbReplMiss, v->dkbFigTxt[0] ? "\r\nFigure parts drawn plain / fitted: " : "", v->dkbFigTxt, tv, tt, v->haveMesh ? c : L"-", v->status);
            V3SetInfo(v, t); return;
        }
        swprintf(t, 1600, L"Collision mesh (Phive / Havok %hs)\r\nSize: %.1f \x00D7 %.1f \x00D7 %.1f   %ls: %d\r\n"
                          L"Vertices: %ls   Triangles: %ls\r\nCollision materials: %d\r\nTriangles shown: %ls\r\n%ls",
                 p->shapeType, p->ntv ? hi[0] - lo[0] : 0, p->ntv ? hi[1] - lo[1] : 0, p->ntv ? hi[2] - lo[2] : 0, strstr(p->shapeType, "Compound") ? L"Shapes placed" : L"Sections", p->sections,
                 tv, tt, p->nmat, v->haveMesh ? c : L"-", v->status);
        V3SetInfo(v, t); return;
    }
    if (p->isObject) {
        swprintf(t, 1600, L"Voxel object (VGEOB signed distance)\r\nGrid: %d \x00D7 %d \x00D7 %d cells\r\nCell size: %g   Layers: %d\r\n"
                          L"Cells inside: %ls\r\nCells near the surface: %ls\r\nTriangles shown: %ls\r\n%ls",
                 p->nx, p->ny, p->nz, p->cell, p->nmat, a, b, v->haveMesh ? c : L"-", v->status);
        V3SetInfo(v, t); return;
    }
    swprintf(t, 1600, L"Size: %d \x00D7 %d \x00D7 %d voxels\r\nVoxel size: %g   Blocks: %d   (%d bytes per voxel)\r\n"
                      L"Solid voxels: %ls\r\nSurface voxels: %ls\r\nTriangles shown: %ls\r\n%ls",
             p->nx, p->ny, p->nz, p->scale[0], p->nblocks, p->bytesPerVoxel, a, b, v->haveMesh ? c : L"-", v->status);
    V3SetInfo(v, t);
}

/* ------------------------------------------------------------------ GL */
static void V3InitGL(V3 *v) {
    v->dc = GetDC(v->gl);
    PIXELFORMATDESCRIPTOR pfd; ZeroMemory(&pfd, sizeof(pfd));
    pfd.nSize = sizeof(pfd); pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA; pfd.cColorBits = 24; pfd.cDepthBits = 24; pfd.cStencilBits = 8; pfd.iLayerType = PFD_MAIN_PLANE;   // (stencil: walking's detail over the backdrop)
    int pf = ChoosePixelFormat(v->dc, &pfd);
    if (!pf || !SetPixelFormat(v->dc, pf, &pfd)) return;
    v->rc = wglCreateContext(v->dc);
    if (!v->rc) return;
    wglMakeCurrent(v->dc, v->rc);
    v->glGenBuffers_ = (PFNGenBuffers)(void *)wglGetProcAddress("glGenBuffers");
    v->glBindBuffer_ = (PFNBindBuffer)(void *)wglGetProcAddress("glBindBuffer");
    v->glBufferData_ = (PFNBufferData)(void *)wglGetProcAddress("glBufferData");
    v->glDeleteBuffers_ = (PFNDeleteBuffers)(void *)wglGetProcAddress("glDeleteBuffers");
    v->useVbo = v->glGenBuffers_ && v->glBindBuffer_ && v->glBufferData_ && v->glDeleteBuffers_;
}

static void V3FreeGLMesh(V3 *v) {
    if (v->rc) wglMakeCurrent(v->dc, v->rc);
    if (v->useVbo && v->vbo[0]) { v->glDeleteBuffers_(2, v->vbo); v->vbo[0] = v->vbo[1] = 0; }
    free(v->cpuVert); free(v->cpuIdx); v->cpuVert = NULL; v->cpuIdx = NULL;
    v->haveMesh = 0;
}

/* Top view (T): straight down, world x to the right and world z down the screen. Terrain maps: the world's
   square fills the height of the view in the top-left corner (fitted at the lowest ground level), the same
   view for every ground layer so they can be compared. Anything else: the whole thing centred. */
static void V3TopView(V3 *v) {
    v->zoomHint = 0;
    RECT rc; GetClientRect(v->gl, &rc);
    float a = rc.bottom > 1 ? (float)rc.right / rc.bottom : 1.5f, k = 0.45f;   // k: the projection's tan(half height)
    float bmin[3], bmax[3]; memcpy(bmin, v->bmin, sizeof bmin); memcpy(bmax, v->bmax, sizeof bmax);
    int terr = V3IsTerrainGrid(v);
    VoxPart *p = &v->part;
    if (terr && p->terrWorld[2] > 0 && p->gridW > 1 && p->tv) {
        // the map's (or area's) own square, not the box round everything drawn: that also holds the big invisible
        // areas and far objects, which pushed the square to the right (as in V3ResetView)
        float ws = p->terrWorld[2], x0 = 0, z0 = 0, side = p->terrWorld[3] * ws;
        if (p->terrArea[2] > 0) { x0 = (p->terrArea[0] - p->terrWorld[0]) * ws; z0 = (p->terrArea[1] - p->terrWorld[1]) * ws; side = p->terrArea[2] * ws; }
        size_t ng = (size_t)p->gridW * p->gridW; if (ng > p->ntv) ng = p->ntv;
        float lo = 1e30f; for (size_t i = 0; i < ng; i++) if (p->tv[i * 3 + 1] < lo) lo = p->tv[i * 3 + 1];
        if (lo > 1e29f) lo = v->bmin[1] + v->drawCentre[1];
        bmin[0] = x0 - v->drawCentre[0]; bmax[0] = bmin[0] + side;
        bmin[2] = z0 - v->drawCentre[2]; bmax[2] = bmin[2] + side;
        bmin[1] = lo - v->drawCentre[1];
    }
    float sx = bmax[0] - bmin[0], sz = bmax[2] - bmin[2];
    if (sx <= 0 && sz <= 0) return;
    float fit = terr ? 0.98f : 0.9f;
    float d = sz / (2 * k * fit), dw = sx / (2 * k * a * fit); if (dw > d) d = dw;
    if (d < 1e-3f) d = 1;
    v->yaw = 0; v->pitch = 90.f;
    if (terr) {
        v->panx = -fit * k * d * a - bmin[0];         // left edge of the square at the left of the view
        v->pany = fit * k * d + bmin[2];              // top edge at the top
        v->dist = d + bmin[1];
    } else {
        v->panx = -(bmin[0] + bmax[0]) / 2;
        v->pany = (bmin[2] + bmax[2]) / 2;
        v->dist = d + bmax[1];                        // fitted at the top of the object (nearest the camera)
    }
}
// the orbit view's near / far planes. The camera's distance can go through zero and below (user .253: zoom on into the
// ground, through the model and out the other side) - so by its size, with a floor tied to the model's size
static float V3OrbitNear(const V3 *v) {
    float n = fabsf(v->dist) * 0.02f, mn = v->radius * 0.00005f; if (mn < 0.05f) mn = 0.05f;
    if (v->zoomHint > 0 && v->zoomHint * 0.3f < n) n = v->zoomHint * 0.3f;   // (zoomed close to ground away from the view's centre: not cut by the near plane)
    return n > mn ? n : mn;
}
static float V3OrbitFar(const V3 *v) {
    float f = fabsf(v->dist) + v->radius * 4 + 10;
    // the DKB sky, when ticked: its far side (.285: the middle of the far side was cut off - a dark disc in the sky)
    if (v->dkbSkyR > 0 && V3IsDkbLayer(v) && v->dkbSkyE >= 0 && v->dkbSkyE < VOX_MAXMAT && !v->hidden[v->dkbSkyE]) {
        float dx = v->drawCentre[0] - v->dkbSkyC[0], dy = v->drawCentre[1] - v->dkbSkyC[1], dz = v->drawCentre[2] - v->dkbSkyC[2];
        float g = fabsf(v->dist) + sqrtf(v->panx * v->panx + v->pany * v->pany) + sqrtf(dx * dx + dy * dy + dz * dz) + v->dkbSkyR * 1.05f + 10;
        if (g > f) f = g;
    }
    return f;
}
static float V3OrbitSize(const V3 *v) { float a = fabsf(v->dist), fl = v->radius * 0.002f; if (v->zoomHint > 0 && v->zoomHint < a) a = v->zoomHint; if (fl < 0.01f) fl = 0.01f; return a > fl ? a : fl; }   // (zoom steps, pan, dot sizes)
static void V3ResetView(V3 *v) {
    v->yaw = 35.f; v->pitch = 30.f; v->panx = v->pany = 0; v->zoomHint = 0;
    v->dist = v->radius * 2.4f; if (v->dist < 1) v->dist = 100;
    if (V3IsDkbLayer(v) && V3DkbFrameFloor(v)) return;     // (DKB: the sublayer chosen in the box - its map box)
    if (V3IsDkbLayer(v) && v->part.tv) {
        /* DKB without a map box (DK Island): fit what's shown, leaving out the sky, areas and the sand plains round the
           island that run far past the sea - DK Island's IslandLevelModel48 / 50 / 51 / 53 (seabed 02 / 03 / 04...) - so the
           view starts on the island and the sea disc (user .312; they stay ticked) */
        VoxPart *q = &v->part; static unsigned char skip[VOX_MAXMAT];
        for (int k = 0; k < q->nmat && k < VOX_MAXMAT; k++) { const char *nm = q->matName[k];
            skip[k] = v->hidden[k] || strstr(nm, "(sky)") || !strncmp(nm, "Area: ", 6) || !strncmp(nm, "No model", 8)
                   || !strcmp(nm, "Object: IslandLevelModel48") || !strcmp(nm, "Object: IslandLevelModel50")
                   || !strcmp(nm, "Object: IslandLevelModel51") || !strcmp(nm, "Object: IslandLevelModel53"); }
        float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
        for (size_t t = 0; t < q->nti; t++) { unsigned m = q->tmat[t]; if (m >= VOX_MAXMAT || skip[m]) continue;
            for (int j = 0; j < 3; j++) { const float *A = q->tv + q->ti[t * 3 + j] * 3; for (int c = 0; c < 3; c++) { if (A[c] < lo[c]) lo[c] = A[c]; if (A[c] > hi[c]) hi[c] = A[c]; } } }
        if (hi[0] > lo[0]) {
            float P[3], side = fmaxf(hi[0] - lo[0], hi[2] - lo[2]); if (side < 10) side = 10;
            for (int c = 0; c < 3; c++) P[c] = (lo[c] + hi[c]) / 2 - v->drawCentre[c];
            float cy = cosf(v->yaw * 3.14159265f / 180), sy = sinf(v->yaw * 3.14159265f / 180), cp = cosf(v->pitch * 3.14159265f / 180), sp = sinf(v->pitch * 3.14159265f / 180);
            float x1 = P[0] * cy + P[2] * sy, z1 = -P[0] * sy + P[2] * cy, y2 = P[1] * cp - z1 * sp, z2 = P[1] * sp + z1 * cp;
            float fit = side * 0.7071f * 2.4f;
            v->panx = -x1; v->pany = -y2; v->dist = fit + z2; v->zoomHint = fit;
            return;
        }
    }
    // terrain maps: aim at the middle of the map's (or area's) square and fit it - the box round everything drawn
    // also holds the big invisible areas and far objects, whose middle is off to one side
    VoxPart *p = &v->part;
    if (V3IsTerrainGrid(v) && p->terrWorld[2] > 0 && p->gridW > 1 && p->tv) {
        float ws = p->terrWorld[2], x0 = 0, z0 = 0, side = p->terrWorld[3] * ws;
        if (p->terrArea[2] > 0) { x0 = (p->terrArea[0] - p->terrWorld[0]) * ws; z0 = (p->terrArea[1] - p->terrWorld[1]) * ws; side = p->terrArea[2] * ws; }
        size_t ng = (size_t)p->gridW * p->gridW; if (ng > p->ntv) ng = p->ntv;
        double hy = 0; for (size_t i = 0; i < ng; i++) hy += p->tv[i * 3 + 1];
        float P[3] = { x0 + side / 2 - v->drawCentre[0], (float)(ng ? hy / ng : 0) - v->drawCentre[1], z0 + side / 2 - v->drawCentre[2] };
        // where that point is after the view's turn (yaw about y, then pitch about x - as drawn)
        float cy = cosf(v->yaw * 3.14159265f / 180), sy = sinf(v->yaw * 3.14159265f / 180), cp = cosf(v->pitch * 3.14159265f / 180), sp = sinf(v->pitch * 3.14159265f / 180);
        float x1 = P[0] * cy + P[2] * sy, z1 = -P[0] * sy + P[2] * cy, y2 = P[1] * cp - z1 * sp, z2 = P[1] * sp + z1 * cp;
        v->panx = -x1; v->pany = -y2;
        v->dist = side * 0.7071f * 2.4f + z2;
    }
}

static void V3ApplyPose(V3 *v);
static void V3Upload(V3 *v, VoxMesh *m) {
    V3FreeGLMesh(v);
    if (!v->rc) return;
    wglMakeCurrent(v->dc, v->rc);
    // interleave: pos 12 bytes, normal 4, colour 4 (+ texture coordinates 8)
    int st = m->uv ? 28 : 20; v->stride = st;
    float *iv = (float *)malloc(m->nv * st + st);
    if (!iv) return;
    for (size_t i = 0; i < m->nv; i++) {
        unsigned char *o = (unsigned char *)iv + i * st;
        memcpy(o, m->pos + i * 3, 12); memcpy(o + 12, m->nrm + i * 4, 4); memcpy(o + 16, m->col + i * 4, 4);
        if (v->patOn && m->src && m->src[i] < v->part.ntv && v->patOn[m->src[i]]) memcpy(o + 16, v->patRGB + (size_t)m->src[i] * 4, 4);   // (byte 3 was the part number, only needed above)
        if (m->uv) memcpy(o + 20, m->uv + i * 2, 8);
    }
    free(v->animBuf); v->animBuf = NULL;
    if (m->src) { v->animBuf = (unsigned char *)malloc(m->nv * st + st); if (v->animBuf) memcpy(v->animBuf, iv, m->nv * st); }
    // runs of triangles by part (texture per part)
    free(v->runs); v->runs = NULL; v->nruns = 0;
    if (m->uv) {
        int cap = 0;
        for (size_t t = 0; t < m->ni / 3; t++) {
            int mat = m->tkeyOut ? (int)m->tkeyOut[t] : m->tmatOut ? m->tmatOut[t] : m->col[m->idx[t * 3] * 4 + 3];
            if (v->nruns && v->runs[v->nruns - 1].mat == mat) { v->runs[v->nruns - 1].count += 3; continue; }
            if (v->nruns == cap) { cap = cap ? cap * 2 : 64; void *nr = realloc(v->runs, cap * sizeof(*v->runs)); if (!nr) break; v->runs = nr; }
            v->runs[v->nruns].mat = mat; v->runs[v->nruns].first = (GLsizei)(t * 3); v->runs[v->nruns].count = 3; v->nruns++;
        }
    }
    v->nidx = (GLsizei)m->ni;
    if (v->useVbo) {
        v->glGenBuffers_(2, v->vbo);
        v->glBindBuffer_(GL_ARRAY_BUFFER_, v->vbo[0]);
        v->glBufferData_(GL_ARRAY_BUFFER_, (GLsizeiptr_)(m->nv * st), iv, GL_STATIC_DRAW_);
        v->glBindBuffer_(GL_ELEMENT_ARRAY_BUFFER_, v->vbo[1]);
        v->glBufferData_(GL_ELEMENT_ARRAY_BUFFER_, (GLsizeiptr_)(m->ni * 4), m->idx, GL_STATIC_DRAW_);
        v->glBindBuffer_(GL_ARRAY_BUFFER_, 0); v->glBindBuffer_(GL_ELEMENT_ARRAY_BUFFER_, 0);
        free(iv);
        if (glGetError() != GL_NO_ERROR) {                    // e.g. out of video memory: fall back
            v->glDeleteBuffers_(2, v->vbo); v->vbo[0] = v->vbo[1] = 0; v->useVbo = 0;
            V3Upload(v, m); return;
        }
    } else {
        v->cpuVert = iv;
        v->cpuIdx = m->idx; m->idx = NULL;                     // keep the index array
    }
    free(v->meshSrc); v->meshSrc = NULL; v->meshNv = 0;
    if (m->src) {                                         // keep what's needed to re-pose the mesh per frame
        v->meshSrc = m->src; m->src = NULL; v->meshNv = m->nv; memcpy(v->meshCentre, m->centre, 12);
    }
    int first = v->radius == 0;
    memcpy(v->drawCentre, m->centre, 12);
    for (int k = 0; k < 3; k++) { v->bmin[k] = m->bmin[k]; v->bmax[k] = m->bmax[k]; }
    float r = 0; for (int k = 0; k < 3; k++) { float e = m->bmax[k] - m->bmin[k]; r += e * e; }
    v->radius = sqrtf(r) / 2;
    if (first || v->viewPending) { v->viewPending = 0; V3ResetView(v); }
    v->tris = m->ni / 3; v->verts = m->nv;
    v->haveMesh = 1;
    if ((v->facePose && v->faceSel >= 0 && v->part.isModel) || (v->animSel <= 0 && v->eyeAnim.nb && !strcmp(v->eyeFor, v->part.modelName))) V3ApplyPose(v);   // (the face pose / open eyelids show without an animation)
}

// poses the model at the current animation frame and re-sends the vertices (positions and normals change)
static void V3ApplyPose(V3 *v) {
    VoxPart *p = &v->part;
    if (!v->haveMesh || !v->meshSrc || !v->animBuf || !p->skN || !v->rc) return;
    size_t nv = p->ntv;
    if (!v->skinM) v->skinM = (float *)malloc((size_t)p->skN * 48);
    if (!v->posedP) v->posedP = (float *)malloc(nv * 12 + 12);
    if (!v->posedN) v->posedN = (float *)malloc(nv * 12 + 12);
    if (!v->skinM || !v->posedP || !v->posedN) return;
    {
        const BfSkelAnim *as[17]; int na = 0;
        if (v->animSel > 0) as[na++] = &v->anim;
        for (int a = 0; a < v->nAtt; a++) if (v->att[a].anim.nb) as[na++] = &v->att[a].anim;
        if (v->animSel <= 0 && v->eyeAnim.nb && !strcmp(v->eyeFor, p->modelName)) as[na++] = &v->eyeAnim;      // (bind pose: the eyelids open)
        if (!v->worldM) v->worldM = (float *)malloc((size_t)p->skN * 48);
        BfPoseMulti(p, as, na, v->animSel > 0 ? v->animFrame : 0, v->skinM, v->worldM);
    }
    // helper bones (Sub_...): moved from the other bones' rotation, as the game does
    if (v->hb.ok && v->hbCb && v->animSel > 0 && SendMessageW(v->hbCb, BM_GETCHECK, 0, 0) == BST_CHECKED) HbApply(&v->hb, p, v->skinM, v->worldM);
    // cloth simulation while an animation runs: step by the frames moved (a jump or going backwards starts it again)
    if (v->nsim && v->simCb && v->animSel > 0 && SendMessageW(v->simCb, BM_GETCHECK, 0, 0) == BST_CHECKED) {
        float df = v->animFrame - v->simLast;
        if (df < 0 && v->playing && v->anim.loop && v->anim.frames > 1 && -df > (v->anim.frames - 1) / 2.0f) df += (float)(v->anim.frames - 1);   // looped round: carry on
        if (v->simReset || df < 0 || df > 8) { for (int c = 0; c < v->nsim; c++) ClothSimReset(&v->sim[c], v->skinM); v->simReset = 0; df = 0; }
        if (df > 0) for (int c = 0; c < v->nsim; c++) ClothSimStep(&v->sim[c], v->skinM, df / 60.0f, 9.8f);
        for (int c = 0; c < v->nsim; c++) ClothSimApply(&v->sim[c], p, v->skinM, v->worldM);
        v->simLast = v->animFrame;
    } else v->simReset = 1;
    // cutscene clips move the whole character far from where it stands: optionally take the Root bone's movement out
    float keep[3] = { 0, 0, 0 };
    if (v->worldM && v->keepCb && SendMessageW(v->keepCb, BM_GETCHECK, 0, 0) == BST_CHECKED && v->animSel > 0) {
        int r = BfBoneIndex(p, "Root"); if (r < 0) r = 0;
        const float *Wp = v->worldM + (size_t)r * 12, *Wb = p->skBindW + (size_t)r * 12;
        keep[0] = Wp[3] - Wb[3]; keep[1] = Wp[7] - Wb[7]; keep[2] = Wp[11] - Wb[11];
        if (!isfinite(keep[0]) || !isfinite(keep[1]) || !isfinite(keep[2])) keep[0] = keep[1] = keep[2] = 0;
    }
    memcpy(v->keepOff, keep, 12);
    // eyelids (visibility clips) and eyes (texture moves) at this frame
    memset(v->uvCtl, 0, sizeof v->uvCtl); memset(v->uvCtl1, 0, sizeof v->uvCtl1);
    if (v->animSel > 0) {
        const BfVisAnim *va[17]; int nva = 0; if (v->visAnim.n) va[nva++] = &v->visAnim;
        const BfMatAnim *mv[17]; int nma = 0; if (v->matAnim.n) mv[nma++] = &v->matAnim;
        for (int a = 0; a < v->nAtt; a++) { if (v->att[a].vis.n) va[nva++] = &v->att[a].vis; if (v->att[a].mat.n) mv[nma++] = &v->att[a].mat; }
        for (int i = 0; i < nva; i++) {
            float f = v->animFrame, last = va[i]->frames > 1 ? (float)(va[i]->frames - 1) : 0; if (f > last) f = last > 0 ? fmodf(f, last) : 0;
            for (int t = 0; t < va[i]->n; t++) { int on = BfVisAt(&va[i]->t[t], f);
                for (int m = 0; m < p->nmat; m++) if (p->partBone[m] == va[i]->t[t].bone) v->visOn[m] = (unsigned char)on; }
        }
        for (int i = 0; i < nma; i++) {
            float f = v->animFrame, last = mv[i]->frames > 1 ? (float)(mv[i]->frames - 1) : 0; if (f > last) f = last > 0 ? fmodf(f, last) : 0;
            for (int t = 0; t < mv[i]->n; t++) { int m = mv[i]->t[t].part; if (m < 0 || m >= 256) continue;
                if (mv[i]->t[t].which == 1) { BfUvAt(mv[i], &mv[i]->t[t], f, v->uvM1[m]); v->uvCtl1[m] = 1; }
                else { BfUvAt(mv[i], &mv[i]->t[t], f, v->uvM[m]); v->uvCtl[m] = 1; } }
        }
    }
    // face: key shapes blended by the shape clips (the model's own and the attached head's)
    const float *basePos = NULL;
    {   const BfShapeAnim *sa[17]; int ns = 0;
        if (v->animSel > 0 && v->shAnim.nk) sa[ns++] = &v->shAnim;
        if (v->animSel > 0) for (int a = 0; a < v->nAtt; a++) if (v->att[a].sh.nk) sa[ns++] = &v->att[a].sh;
        if (ns) {
            if (!v->morphP) v->morphP = (float *)malloc(nv * 12 + 12);
            if (v->morphP) { BfShapeApply(p, sa, ns, v->animFrame, v->morphP); basePos = v->morphP; }
        }
    }
    // face (MKW drivers): the chosen face pose moves the face's bind positions, before the body's bones
    if (v->facePose && v->faceSel >= 0 && v->faceSel < v->faceRows && p->vpN) {
        if (!v->faceSkin) v->faceSkin = (float *)malloc((size_t)p->vpN * 48);
        if (!v->faceP) v->faceP = (float *)malloc(nv * 12 + 12);
        if (v->faceSkin && v->faceP) {
            VpSkinMats(p, v->facePose + (size_t)v->faceSel * p->vpN * 10, v->faceSkin);
            VpApply(p, v->faceSkin, basePos ? basePos : p->tv, v->faceP); basePos = v->faceP;
        }
    }
    unsigned char *seen = (unsigned char *)calloc(nv + 1, 1); if (!seen) return;
    int st = v->stride ? v->stride : 20;
    for (size_t i = 0; i < v->meshNv; i++) {
        uint32_t sv = v->meshSrc[i]; if (sv >= nv) continue;
        if (!seen[sv]) { BfSkinVertexAt(p, v->skinM, sv, basePos ? basePos + (size_t)sv * 3 : p->tv + (size_t)sv * 3, v->posedP + (size_t)sv * 3, v->posedN + (size_t)sv * 3); seen[sv] = 1; }
        unsigned char *o = v->animBuf + i * st;
        float q[3] = { v->posedP[sv * 3] - keep[0] - v->meshCentre[0], v->posedP[sv * 3 + 1] - keep[1] - v->meshCentre[1], v->posedP[sv * 3 + 2] - keep[2] - v->meshCentre[2] };
        memcpy(o, q, 12);
        signed char nn[4] = { (signed char)(v->posedN[sv * 3] * 127), (signed char)(v->posedN[sv * 3 + 1] * 127), (signed char)(v->posedN[sv * 3 + 2] * 127), 0 };
        memcpy(o + 12, nn, 4);
    }
    free(seen);
    wglMakeCurrent(v->dc, v->rc);
    if (v->useVbo && v->vbo[0]) {
        v->glBindBuffer_(GL_ARRAY_BUFFER_, v->vbo[0]);
        v->glBufferData_(GL_ARRAY_BUFFER_, (GLsizeiptr_)(v->meshNv * st), v->animBuf, GL_STATIC_DRAW_);
        v->glBindBuffer_(GL_ARRAY_BUFFER_, 0);
    } else if (v->cpuVert) memcpy(v->cpuVert, v->animBuf, v->meshNv * st);
}
static void V3UpdateFrameLabel(V3 *v) {
    if (!v->play) return;
    SetWindowTextW(v->play, v->playing ? L"Pause" : L"Play");
    if (v->animSel > 0) SendMessageW(v->frame, TBM_SETPOS, TRUE, (LPARAM)(int)v->animFrame);
}
/* the bind pose with the eyes open (user 00:11: Void's eyes closed in "Bind pose (no animation)" - his eyelids are skinned to
   Eyelid_... bones, shut in the model's own pose): the eyelid bones only, from the first frame of the open animation file's
   Wait clip ("Wait", else the first "Wait..."); every other bone stays in the bind pose. Our choice of clip and frame */
static void V3LoadEyeOpen(V3 *v) {
    BfSkelAnimFree(&v->eyeAnim);
    if (!v->anims.count || !v->part.skN) return;
    int ci = BfSkelAnimFind(&v->anims, "Wait");
    for (int i = 0; i < v->anims.count && ci < 0; i++) if (!strncmp(v->anims.names[i], "Wait", 4) && v->anims.sk[i] >= 0) ci = i;
    if (ci < 0 || !BfSkelAnimLoadRange(&v->anims, ci, &v->part, &v->eyeAnim, 0, v->bodyN ? v->bodyN : v->part.skN)) return;
    int k = 0;
    for (int i = 0; i < v->eyeAnim.nb; i++) {
        int b = v->eyeAnim.b[i].skBone;
        if (b >= 0 && b < v->part.skN && strstr(v->part.skName[b], "Eyelid")) { v->eyeAnim.b[k++] = v->eyeAnim.b[i]; continue; }
        for (int c = 0; c < v->eyeAnim.b[i].ncurve; c++) { free(v->eyeAnim.b[i].c[c].fr); free(v->eyeAnim.b[i].c[c].key); }
        free(v->eyeAnim.b[i].c);
    }
    v->eyeAnim.nb = k;
    if (!k) BfSkelAnimFree(&v->eyeAnim); else snprintf(v->eyeFor, sizeof v->eyeFor, "%s", v->part.modelName);
}
static void V3SelectAnim(V3 *v, int sel) {
    BfSkelAnimFree(&v->anim); BfShapeAnimFree(&v->shAnim); BfVisAnimFree(&v->visAnim); BfMatAnimFree(&v->matAnim);
    v->animSel = sel; v->animFrame = 0; v->playing = 0;
    for (int a = 0; a < v->nAtt; a++) { BfSkelAnimFree(&v->att[a].anim); BfShapeAnimFree(&v->att[a].sh); BfVisAnimFree(&v->att[a].vis); BfMatAnimFree(&v->att[a].mat); }
    unsigned char oldCtl[VOX_MAXMAT]; memcpy(oldCtl, v->visCtl, sizeof oldCtl);
    if (sel > 0 && BfSkelAnimLoadRange(&v->anims, sel - 1, &v->part, &v->anim, 0, v->bodyN ? v->bodyN : v->part.skN)) {
        // the model's own face (key shape) clip of this name, if the file has one
        {   int pHi = v->nAtt ? v->att[0].partLo : v->part.nmat, bHi = v->bodyN ? v->bodyN : v->part.skN;
            BfShapeAnimLoad(&v->anims, sel - 1, &v->part, 0, pHi, &v->shAnim);
            BfVisAnimLoad(&v->anims, sel - 1, &v->part, 0, bHi, &v->visAnim);        // eyelids etc. shown / hidden
            BfMatAnimLoad(&v->anims, sel - 1, &v->part, 0, pHi, &v->matAnim); }    // eyes looking around (texture moves)
        // the head and tie play the clip of the same name from their own animation files: bones from the first
        // file that has them, the face from the first that has a face clip (DonkeyKongHead.anim)
        for (int a = 0; a < v->nAtt; a++) {
            int gotSk = 0, gotSh = 0, gotVi = 0, gotMa = 0;
            for (int k = 0; k < v->att[a].nfi; k++) {
                BfAnimFile *f = &v->attFile[v->att[a].fi[k]]; int idx = BfSkelAnimFind(f, v->anim.name); if (idx < 0) continue;
                if (!gotSk && f->sk[idx] >= 0 && BfSkelAnimLoadRange(f, idx, &v->part, &v->att[a].anim, v->att[a].lo, v->att[a].hi)) gotSk = 1;
                if (!gotSh && f->sh[idx] >= 0 && BfShapeAnimLoad(f, idx, &v->part, v->att[a].partLo, v->att[a].partHi, &v->att[a].sh)) gotSh = 1;
                if (!gotVi && f->vi[idx] >= 0 && BfVisAnimLoad(f, idx, &v->part, v->att[a].lo, v->att[a].hi, &v->att[a].vis)) gotVi = 1;
                if (!gotMa && f->ma[idx] >= 0 && BfMatAnimLoad(f, idx, &v->part, v->att[a].partLo, v->att[a].partHi, &v->att[a].mat)) gotMa = 1;
            }
        }
        SendMessageW(v->frame, TBM_SETRANGE, TRUE, MAKELPARAM(0, v->anim.frames > 0 ? v->anim.frames - 1 : 0));
        EnableWindow(v->frame, TRUE); EnableWindow(v->play, TRUE);
        v->playing = 1; v->animT0 = GetTickCount(); v->animF0 = 0;
        SetTimer(v->wnd, V3_TIMER_ANIM, 16, NULL);
    } else {
        v->animSel = 0; EnableWindow(v->frame, FALSE); EnableWindow(v->play, FALSE); KillTimer(v->wnd, V3_TIMER_ANIM);
    }
    if (v->animSel <= 0) V3LoadEyeOpen(v); else BfSkelAnimFree(&v->eyeAnim);
    // parts on bones a visibility clip controls are put in the mesh and shown / hidden while drawing
    memset(v->visCtl, 0, sizeof v->visCtl);
    if (v->animSel > 0) {
        const BfVisAnim *va[17]; int nva = 0; if (v->visAnim.n) va[nva++] = &v->visAnim;
        for (int a = 0; a < v->nAtt; a++) if (v->att[a].vis.n) va[nva++] = &v->att[a].vis;
        for (int m = 0; m < v->part.nmat; m++) { int bo = v->part.partBone[m]; if (bo < 0) continue;
            for (int i = 0; i < nva; i++) for (int t = 0; t < va[i]->n; t++) if (va[i]->t[t].bone == bo) v->visCtl[m] = 1; }
    }
    if (memcmp(oldCtl, v->visCtl, sizeof oldCtl)) V3RequestBuild(v);
    V3ApplyPose(v); V3UpdateFrameLabel(v);
    InvalidateRect(v->gl, NULL, FALSE);
}

// the animation-file list: files found for this model, then "Other animation file..."
static void V3FillAnimFiles(V3 *v) {
    SendMessageW(v->animFileCb, CB_RESETCONTENT, 0, 0);
    wchar_t t[400];
    for (int i = 0; i < v->nAnimFiles; i++) {
        const wchar_t *fn = wcsrchr(v->animFiles[i], L'\\'); fn = fn ? fn + 1 : v->animFiles[i];
        swprintf(t, 400, L"%ls  (%d animations)", fn, v->animFileCount[i]); SendMessageW(v->animFileCb, CB_ADDSTRING, 0, (LPARAM)t);
    }
    if (!v->nAnimFiles) SendMessageW(v->animFileCb, CB_ADDSTRING, 0, (LPARAM)L"(no animation file found for this model)");
    SendMessageW(v->animFileCb, CB_ADDSTRING, 0, (LPARAM)L"Other animation file...");
    SendMessageW(v->animFileCb, CB_SETCURSEL, v->nAnimFiles ? v->animFileSel : 0, 0);
}
static void V3FillAnims(V3 *v) {
    SendMessageW(v->animCb, CB_RESETCONTENT, 0, 0);
    wchar_t t[160];
    if (v->anims.count) swprintf(t, 160, L"Bind pose (no animation) - %d animations", v->anims.count);
    else swprintf(t, 160, L"Bind pose (no animations loaded)");
    SendMessageW(v->animCb, CB_ADDSTRING, 0, (LPARAM)t);
    for (int i = 0; i < v->anims.count; i++) { swprintf(t, 160, L"%hs  (%d frames)", v->anims.names[i], v->anims.frames[i]); SendMessageW(v->animCb, CB_ADDSTRING, 0, (LPARAM)t); }
    SendMessageW(v->animCb, CB_SETCURSEL, 0, 0);
    EnableWindow(v->animCb, v->anims.count > 0);
    EnableWindow(v->play, FALSE); EnableWindow(v->frame, FALSE);
}
static void V3SelectAnim(V3 *v, int sel);
static void V3UpdateInfo(V3 *v);
// switch to animation file i (or, past the end of the list, ask for one)
static void V3PickAnimFile(V3 *v, int i) {
    if (!v->nAnimFiles && i == 0) return;                      // the "(none found)" line
    if (i >= v->nAnimFiles) {
        wchar_t path[1024] = L"", dir[1024]; swprintf(dir, 1024, L"%ls", v->dir);
        wchar_t *slash = wcsrchr(dir, L'\\'); if (slash) *slash = 0;
        OPENFILENAMEW of; ZeroMemory(&of, sizeof of); of.lStructSize = sizeof of; of.hwndOwner = v->wnd;
        of.lpstrFilter = L"Animation files (*.anim.bfres.zs)\0*.anim.bfres.zs;*.anim.bfres\0All files\0*.*\0";
        of.lpstrFile = path; of.nMaxFile = 1024; of.lpstrInitialDir = dir; of.lpstrTitle = L"Pick an animation file for this model";
        of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (!GetOpenFileNameW(&of)) { V3FillAnimFiles(v); return; }
        for (i = 0; i < v->nAnimFiles; i++) if (!_wcsicmp(v->animFiles[i], path)) break;
        if (i == v->nAnimFiles) {
            BfAnimFile f;
            HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
            int ok = BfAnimFileOpen(&f, path);
            SetCursor(old);
            if (!ok || !f.nplay) {
                if (ok) BfAnimFileFree(&f);
                MessageBoxW(v->wnd, ok ? L"That file has no animations this viewer can play."
                                       : L"That file couldn't be read as a BFRES animation file.", L"3D view", MB_ICONINFORMATION);
                V3FillAnimFiles(v); return;
            }
            if (v->nAnimFiles == 16) v->nAnimFiles = 15;
            i = v->nAnimFiles++;
            swprintf(v->animFiles[i], 1024, L"%ls", path); v->animFileCount[i] = f.count;
            V3SelectAnim(v, 0); BfAnimFileFree(&v->anims); v->anims = f; v->animFileSel = i;
            V3FillAnimFiles(v); V3FillAnims(v); V3UpdateInfo(v);
            if (v->animSel <= 0) { V3LoadEyeOpen(v); V3ApplyPose(v); InvalidateRect(v->gl, NULL, FALSE); }
            return;
        }
    }
    if (i == v->animFileSel && v->anims.count) return;
    V3SelectAnim(v, 0); BfAnimFileFree(&v->anims);
    HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    BfAnimFileOpen(&v->anims, v->animFiles[i]);
    SetCursor(old);
    v->animFileSel = i;
    V3FillAnimFiles(v); V3FillAnims(v); V3UpdateInfo(v);
    if (v->animSel <= 0) { V3LoadEyeOpen(v); V3ApplyPose(v); InvalidateRect(v->gl, NULL, FALSE); }
}


/* ------------------------------------------------------------------ walk the world (first person)
   The whole-world view seen from inside it, the right way up (Y up), at a person's eye height. Minecraft-style flying:
   WASD move, the mouse looks around (click the view to capture it, Esc lets it go), Space up, Shift down, Ctrl faster,
   the scroll wheel sets the speed. Stage 1: the loaded world mesh as it is (streaming in full detail and collisions come next). */
static void V3WalkRelease(V3 *v) {
    if (!v->wCap) return;
    v->wCap = 0; ClipCursor(NULL); ShowCursor(TRUE); ReleaseCapture();
}
static void V3WalkCapture(V3 *v) {
    if (v->wCap) return;
    RECT rc; GetClientRect(v->gl, &rc); MapWindowPoints(v->gl, NULL, (POINT *)&rc, 2);
    v->wCentre.x = (rc.left + rc.right) / 2; v->wCentre.y = (rc.top + rc.bottom) / 2;
    ClipCursor(&rc); ShowCursor(FALSE); SetCapture(v->gl); SetCursorPos(v->wCentre.x, v->wCentre.y);
    v->wCap = 1; SetFocus(v->gl);
}
static void V3WalkInfo(V3 *v);

// ---- snapshots: a mesh kept on the graphics card with what's needed to draw it (the world backdrop, the last square)
// walking: mouse up / down turned round (the Controls window's tick box), kept in the program's .ini ([3d] walk_invert)
static int g_walkInvert = -1;
static void V3WalkIni(wchar_t *ini, size_t n) { GetModuleFileNameW(NULL, ini, (DWORD)n); wchar_t *d = wcsrchr(ini, L'.'); if (d) wcscpy(d, L".ini"); }
static int V3WalkInverted(void) {
    if (g_walkInvert < 0) { wchar_t ini[1024]; V3WalkIni(ini, 1024); g_walkInvert = GetPrivateProfileIntW(L"3d", L"walk_invert", 0, ini) ? 1 : 0; }
    return g_walkInvert;
}
static void V3WalkSetInverted(int on) {
    g_walkInvert = on ? 1 : 0; wchar_t ini[1024]; V3WalkIni(ini, 1024);
    WritePrivateProfileStringW(L"3d", L"walk_invert", on ? L"1" : L"0", ini);
}
static void V3UploadTextures(V3 *v);
static void V3Layout(V3 *v);
static void V3SnapFree(V3 *v, struct V3Snap *S) {
    if (!S->ok) return;
    if (v->rc) wglMakeCurrent(v->dc, v->rc);
    if (S->vbo[0] && v->glDeleteBuffers_) v->glDeleteBuffers_(2, S->vbo);
    free(S->cpuV); free(S->cpuI); free(S->run);
    memset(S, 0, sizeof *S);
}
// moves the current mesh into S (the viewer then has no mesh of its own until the next one arrives)
static int V3WaterType(const char *n);
static void V3SnapTake(V3 *v, struct V3Snap *S) {
    V3SnapFree(v, S);
    if (!v->haveMesh) return;
    V3UploadTextures(v);
    S->stride = v->stride ? v->stride : 20; S->nidx = v->nidx; memcpy(S->centre, v->drawCentre, 12);
    S->vbo[0] = v->vbo[0]; S->vbo[1] = v->vbo[1]; v->vbo[0] = v->vbo[1] = 0;
    S->cpuV = v->cpuVert; S->cpuI = v->cpuIdx; v->cpuVert = NULL; v->cpuIdx = NULL;
    int terr = S->stride == 28 && v->nruns && (v->terrTex || v->nmtex);
    S->run = (struct V3SnapRun *)calloc(terr ? v->nruns : 1, sizeof *S->run);
    if (!S->run) { S->ok = 1; V3SnapFree(v, S); v->haveMesh = 0; return; }
    if (!terr) { S->run[0].first = 0; S->run[0].count = v->nidx; S->run[0].kind = 4; S->nrun = 1; }
    else for (int r = 0; r < v->nruns; r++) {
        struct V3SnapRun *R = &S->run[S->nrun]; int rm = v->runs[r].mat;
        R->first = v->runs[r].first; R->count = v->runs[r].count; R->uvs = 1;
        if (rm >= VOX_MAXMAT) {                          // placed scenery: its own texture
            int sl = rm - VOX_MAXMAT, k = sl < v->nmtex ? v->mtexTex[sl] : -1;
            R->tex = k >= 0 ? v->tex[k].id : 0; R->alpha = k >= 0 && v->tex[k].alpha; R->rank = (short)(sl < 4000 ? sl : 4000);
            R->kind = R->tex && sl < v->nmtex && strstr(v->mtexName[sl], "Lava") ? 3 : 2;
            R->scroll = (unsigned char)(R->tex && V3IsFallTex(v, sl));
        } else if (v->waterBlend[rm] == 2) {              // invisible areas / markers (when ticked): their list colour, see-through
            R->kind = 5; VoxMatColour(&v->part, rm, R->col); R->alpha = (unsigned char)V3AreaModeOfMat(v, rm);   // (alpha: the area's drawing)
        } else {
            int k = v->partTex[rm]; R->tex = k >= 0 ? v->tex[k].id : 0;
            if (v->waterBlend[rm]) { if (!R->tex) continue; R->kind = 1; R->wt = (unsigned char)V3WaterType(v->part.matName[rm]); }
            else {
                int gm = v->part.terrMat[rm]; R->uvs = gm >= 0 ? VoxTeraUVScale((unsigned)gm) : 1;
                // the ground itself (0), or a placed thing without a texture of its own / a ground piece ("Scenery: ...", 6):
                // drawn alike, but 6 counts as scenery (the far-off world's copy is cut out of the loaded squares)
                R->kind = gm >= 0 && rm < v->part.nmat && !strstr(v->part.matName[rm], ": ") ? 0 : 6;
            }
        }
        S->nrun++;
    }
    free(v->runs); v->runs = NULL; v->nruns = 0;
    v->haveMesh = 0; S->ok = 1;
}
// cb: x0, z0, x1, z1 (the part's units) - the ground and water are cut to that square (a tile's own; its neighbours have the rest)
/* ---- The water shader (terrain water: seas, lakes, rivers, mud, the ghost swamp) ----
   Copies what the game's water is made of (TeraModel_Water.TeraWater, material Translucent: colour from a water-colour map,
   glossy, see-through; the colours from Gyml\TerrainWaterMaterialGParam\<Deep / Mud / GhostSwamp>), lighting aside:
     - the colour by depth (the water height minus the ground height under it, carried per vertex in the colour's 4th byte by
       the terrain loader, 0.25 m steps): SubColor in the shallows -> BaseColor in deep water (over 10 m - our choice)
     - see-through in the shallows, more solid deeper (our choice: 35 % -> 92 %)
     - towards SolidColor at low angles (Fresnel, F0 0.02 - water's usual value)
     - a sun glint from the game's roughness (BaseRoughness 0.07 water, 0.3 for mud - our choice; SolidRoughness is 0.8)
     - foam (WhiteWaveColor) where it's under 1.2 m deep (our choice), broken up by the ripple pattern
     - the ripple pattern (CmnTex_Tera_Water_Emm, as before) bends the surface for the glints, repeating every v->wRip units
   The game's colours are linear; below they're as sRGB 0-255. Without OpenGL 2 shaders: the old water (colour x ripple). */
typedef unsigned int (APIENTRY *PFNCreateShader)(GLenum); typedef void (APIENTRY *PFNShaderSource)(unsigned int, GLsizei, const char *const *, const GLint *);
typedef void (APIENTRY *PFNCompileShader)(unsigned int); typedef void (APIENTRY *PFNGetShaderiv)(unsigned int, GLenum, GLint *);
typedef unsigned int (APIENTRY *PFNCreateProgram)(void); typedef void (APIENTRY *PFNAttachShader)(unsigned int, unsigned int);
typedef void (APIENTRY *PFNLinkProgram)(unsigned int); typedef void (APIENTRY *PFNGetProgramiv)(unsigned int, GLenum, GLint *);
typedef void (APIENTRY *PFNUseProgram)(unsigned int); typedef GLint (APIENTRY *PFNGetUniformLocation)(unsigned int, const char *);
typedef void (APIENTRY *PFNUniform1f)(GLint, GLfloat); typedef void (APIENTRY *PFNUniform3f)(GLint, GLfloat, GLfloat, GLfloat); typedef void (APIENTRY *PFNUniform1i)(GLint, GLint);
// (one per OpenGL context: each 3D view window has its own, and a shader made in one can't be used in another)
typedef struct { HGLRC rc; int state; unsigned int prog; PFNUseProgram use; PFNUniform1f u1f; PFNUniform3f u3f; PFNUniform1i u1i;
                 GLint uRip, uScl, uShal, uDeep, uSolid, uFoam, uUseDep, uRough, uSun, uTim; } V3Wsh;   // state: 0 not tried, 1 ready, -1 not available
static V3Wsh g_wshAll[16], g_wsh;     // g_wsh: the current context's (copied in by V3WaterShaderInit)
static const char *const kWaterVS =
    "#version 120\n"
    "varying vec2 uv; varying float dep; varying vec3 ep, on, vc;\n"
    "void main() { uv = gl_MultiTexCoord0.xy; dep = gl_Color.a * 63.75; vc = gl_Color.rgb; on = gl_Normal;\n"
    "  vec4 e = gl_ModelViewMatrix * gl_Vertex; ep = e.xyz; gl_ClipVertex = e; gl_Position = gl_ProjectionMatrix * e; }\n";
// useDep 1: the terrain's water (flat, depth in the colour's 4th byte); 0: another water surface (waterfalls, placed
// water models - any slope): the same game colours and see-through as if 4 m deep (our choice - they have no depth;
// their own blue 40,110,190 was too bright beside the sea in .227-.228), a weaker low-angle sheen, and on steep parts
// (falls / rapids) foam streaks from the ripple pattern (whitewater; .232's pale, 80%-solid falls). Both: the game's
// TerrainWaterMaterialGParam colours
static const char *const kWaterFS =
    "#version 120\n"
    "uniform sampler2D rip; uniform float scl, useDep, rough, tim; uniform vec3 cShal, cDeep, cSolid, cFoam, sunE;\n"
    "varying vec2 uv; varying float dep; varying vec3 ep, on, vc;\n"
    "void main() {\n"
    "  vec2 t = uv * scl, d1 = vec2(0.8, 0.6) * tim, d2 = vec2(-0.6, 0.8) * tim; float px = 1.0 / 256.0;\n"
    "  vec2 t1 = t + d1, t2 = t * 0.83 + d2;\n"
    "  float r = texture2D(rip, t1).r, rx = texture2D(rip, t1 + vec2(px, 0.0)).r, rz = texture2D(rip, t1 + vec2(0.0, px)).r;\n"
    "  float q = texture2D(rip, t2).r, qx = texture2D(rip, t2 + vec2(px, 0.0)).r, qz = texture2D(rip, t2 + vec2(0.0, px)).r;\n"
    "  vec3 n = length(on) > 0.01 ? normalize(on) : vec3(0.0, 1.0, 0.0);\n"
    "  vec3 tx = normalize(abs(n.y) < 0.9 ? cross(n, vec3(0.0, 1.0, 0.0)) : cross(vec3(0.0, 0.0, 1.0), n)), tz = cross(tx, n);\n"
    "  vec3 N = normalize(gl_NormalMatrix * (n - tx * ((rx - r) + (qx - q)) * 28.0 - tz * ((rz - r) + (qz - q)) * 28.0));\n"
    "  vec3 V = normalize(-ep); if (dot(N, V) < 0.0) N = -N;\n"
    "  float d = useDep > 0.5 ? dep : 4.0, td = clamp(d / 10.0, 0.0, 1.0);\n"
    "  vec3 col = mix(cShal, cDeep, sqrt(td)) * (0.9 + (r - 0.5) * 0.6);\n"
    "  float fr = clamp(0.02 + 0.98 * pow(1.0 - max(dot(N, V), 0.0), 5.0), 0.0, 1.0);\n"
    "  col = mix(col, cSolid, fr * (useDep > 0.5 ? 0.85 : 0.25));\n"
    "  vec3 H = normalize(normalize(sunE) + V);\n"
    "  col += vec3(pow(max(dot(N, H), 0.0), 2.0 / (rough * rough + 0.0001)) * 0.6);\n"
    "  float steep = 1.0 - smoothstep(0.55, 0.95, abs(n.y));\n"
    "  float foam = useDep > 0.5 ? (1.0 - smoothstep(0.0, 1.2, d)) * smoothstep(0.42, 0.55, r + 0.1) : steep * smoothstep(0.45, 0.6, r) * 0.6;\n"
    "  col = mix(col, cFoam, foam * 0.8);\n"
    "  float al = max(max(mix(0.35, 0.92, td), fr * (useDep > 0.5 ? 1.0 : 0.6)), foam * 0.9);\n"
    "  gl_FragColor = vec4(col, al); }\n";
static void V3WaterShaderInit(void) {
    HGLRC rc = wglGetCurrentContext(); if (!rc) { g_wsh.state = 0; return; }
    for (int i = 0; i < 16; i++) if (g_wshAll[i].rc == rc) { g_wsh = g_wshAll[i]; return; }
    memset(&g_wsh, 0, sizeof g_wsh); g_wsh.rc = rc;
    g_wsh.state = -1;
    PFNCreateShader cs = (PFNCreateShader)(void *)wglGetProcAddress("glCreateShader"); PFNShaderSource ss = (PFNShaderSource)(void *)wglGetProcAddress("glShaderSource");
    PFNCompileShader cm = (PFNCompileShader)(void *)wglGetProcAddress("glCompileShader"); PFNGetShaderiv gs = (PFNGetShaderiv)(void *)wglGetProcAddress("glGetShaderiv");
    PFNCreateProgram cp = (PFNCreateProgram)(void *)wglGetProcAddress("glCreateProgram"); PFNAttachShader as = (PFNAttachShader)(void *)wglGetProcAddress("glAttachShader");
    PFNLinkProgram lk = (PFNLinkProgram)(void *)wglGetProcAddress("glLinkProgram"); PFNGetProgramiv gp = (PFNGetProgramiv)(void *)wglGetProcAddress("glGetProgramiv");
    PFNGetUniformLocation gu = (PFNGetUniformLocation)(void *)wglGetProcAddress("glGetUniformLocation");
    g_wsh.use = (PFNUseProgram)(void *)wglGetProcAddress("glUseProgram"); g_wsh.u1f = (PFNUniform1f)(void *)wglGetProcAddress("glUniform1f");
    g_wsh.u3f = (PFNUniform3f)(void *)wglGetProcAddress("glUniform3f"); g_wsh.u1i = (PFNUniform1i)(void *)wglGetProcAddress("glUniform1i");
    if (!cs || !ss || !cm || !gs || !cp || !as || !lk || !gp || !gu || !g_wsh.use || !g_wsh.u1f || !g_wsh.u3f || !g_wsh.u1i) return;
    unsigned int vs = cs(0x8B31 /*VERTEX*/), fs = cs(0x8B30 /*FRAGMENT*/); GLint ok = 0;
    if (!vs || !fs) return;
    ss(vs, 1, &kWaterVS, NULL); cm(vs); gs(vs, 0x8B81 /*COMPILE_STATUS*/, &ok); if (!ok) return;
    ss(fs, 1, &kWaterFS, NULL); cm(fs); gs(fs, 0x8B81, &ok); if (!ok) return;
    unsigned int pr = cp(); if (!pr) return;
    as(pr, vs); as(pr, fs); lk(pr); gp(pr, 0x8B82 /*LINK_STATUS*/, &ok); if (!ok) return;
    g_wsh.prog = pr;
    g_wsh.uRip = gu(pr, "rip"); g_wsh.uScl = gu(pr, "scl"); g_wsh.uShal = gu(pr, "cShal"); g_wsh.uDeep = gu(pr, "cDeep"); g_wsh.uSolid = gu(pr, "cSolid");
    g_wsh.uFoam = gu(pr, "cFoam"); g_wsh.uUseDep = gu(pr, "useDep"); g_wsh.uRough = gu(pr, "rough"); g_wsh.uSun = gu(pr, "sunE"); g_wsh.uTim = gu(pr, "tim");
    g_wsh.state = 1;
}
static void V3WaterShaderKeep(void) {               // (store the current context's result)
    for (int i = 0; i < 16; i++) if (g_wshAll[i].rc == g_wsh.rc || !g_wshAll[i].rc) { g_wshAll[i] = g_wsh; return; }
    g_wshAll[15] = g_wsh;
}
// which water a list entry is: 1 the terrain's water (Deep), 2 muddy, 3 the ghost swamp, 4 another water surface (no depth)
static int V3WaterType(const char *n) {
    if (!strcmp(n, "Muddy water")) return 2;
    if (!strcmp(n, "Ghost swamp water")) return 3;
    if (!strcmp(n, "Water") || !strncmp(n, "Water kind ", 11)) return 1;
    return 4;
}
// start drawing water of type wt with the shader (1) - or 0: not available, draw the old way. base / st: the vertex data
static int V3WaterBegin(V3 *v, int wt, const char *base, int st) {
    { HGLRC rc = wglGetCurrentContext(); int known = 0; for (int i = 0; i < 16; i++) if (g_wshAll[i].rc == rc && rc) known = 1;
      V3WaterShaderInit(); if (!known && g_wsh.rc) V3WaterShaderKeep(); }
    if (g_wsh.state != 1 || st != 28) return 0;
    static const float W[2][4][3] = {     // the game's colours (Deep; Mud = GhostSwamp), sRGB: shallow, deep, solid, foam
        { { 7, 131, 139 }, { 21, 47, 62 }, { 142, 229, 252 }, { 218, 218, 218 } },      // Deep: SubColor, BaseColor, SolidColor, WhiteWaveColor
        { { 77, 69, 42 },  { 71, 53, 0 },  { 77, 69, 42 },    { 132, 102, 42 } } };     // Mud: SolidColor, BaseColor, SolidColor, WhiteWaveColor
    const float (*c)[3] = W[wt == 2 || wt == 3];
    g_wsh.use(g_wsh.prog);
    g_wsh.u1i(g_wsh.uRip, 0);
    g_wsh.u1f(g_wsh.uScl, wt == 4 ? 1.0f : TERA_WATER_REPEAT / (v->wRip > 1 ? v->wRip : 160));   // (terrain water's coordinates are world / 160)
    g_wsh.u3f(g_wsh.uShal, c[0][0] / 255, c[0][1] / 255, c[0][2] / 255); g_wsh.u3f(g_wsh.uDeep, c[1][0] / 255, c[1][1] / 255, c[1][2] / 255);
    g_wsh.u3f(g_wsh.uSolid, c[2][0] / 255, c[2][1] / 255, c[2][2] / 255); g_wsh.u3f(g_wsh.uFoam, c[3][0] / 255, c[3][1] / 255, c[3][2] / 255);
    g_wsh.u1f(g_wsh.uUseDep, wt == 4 ? 0.0f : 1.0f); g_wsh.u1f(g_wsh.uRough, wt == 2 || wt == 3 ? 0.3f : 0.07f);
    GLfloat lp[4] = { 0, 1, 0, 0 }; glGetLightfv(GL_LIGHT0, GL_POSITION, lp); g_wsh.u3f(g_wsh.uSun, lp[0], lp[1], lp[2]);
    {   // moving ripples: the patterns drift wRsp game units a second (our choice - the game's speed isn't in its files);
        // in pattern repeats, wrapped every 5 (the drift directions are (4,3)/5 and (-3,4)/5, so that's seamless)
        double sec = (double)GetTickCount64() / 1000.0, size = wt == 4 ? 160.0 : (v->wRip > 1 ? v->wRip : 160);
        g_wsh.u1f(g_wsh.uTim, (float)fmod(sec * v->wRsp / size, 5.0));
        v->wDrew = 1;
    }
    glEnableClientState(GL_COLOR_ARRAY); glColorPointer(4, GL_UNSIGNED_BYTE, st, base + 16);   // (the 4th byte: the depth)
    return 1;
}
static void V3WaterEnd(const char *base, int st) {
    g_wsh.use(0); glColorPointer(3, GL_UNSIGNED_BYTE, st, base + 16);
}
static void V3WaterRipLabel(V3 *v) {
    wchar_t t[160]; swprintf(t, 160, g_wsh.state == -1 ? L"Water ripple size: %.0f (needs OpenGL 2 shaders - not available)" : L"Water ripple size: %.0f units (160 at first)", v->wRip);
    SetWindowTextW(v->wRipLbl, t);
}
// waterfalls (parts tinted from CmnTex_Special_Waterfall_Alb, "*Tint:..."): the texture slides down the fall with the
// "Water ripple speed" (0.06 texture repeats a second per unit - our choice; the game's scroll isn't in its files).
// Sets the texture matrix (call with GL_TEXTURE's matrix at identity) and notes water drawn, for the redraw timer.
static int V3IsFallTex(V3 *v, int sl) { return sl >= 0 && sl < v->nmtex && !strncmp(v->mtexName[sl], "*Tint:", 6); }
static int V3IsHazeTex(V3 *v, int sl) { return sl >= 0 && sl < v->nmtex && !strncmp(v->mtexName[sl], "*Haze:", 6); }
static void V3FallScroll(V3 *v) {
    double sec = (double)GetTickCount64() / 1000.0;
    float off = (float)fmod(sec * v->wRsp * 0.06, 1.0);
    glMatrixMode(GL_TEXTURE); glLoadIdentity(); glTranslatef(0, -off, 0); glMatrixMode(GL_MODELVIEW);
    v->wDrew = 1;
}
static void V3WaterSpdLabel(V3 *v) {
    wchar_t t[160]; swprintf(t, 160, v->wRsp > 0 ? L"Water ripple speed: %.0f units a second (4 at first)" : L"Water ripple speed: still (4 at first)", v->wRsp);
    SetWindowTextW(v->wRspLbl, t);
}
static void V3SnapDraw(V3 *v, struct V3Snap *S, const float *cb, int passes) {
    if (!S->ok) return;
    if (cb) {                                              // (planes in the current view's space: the part's units - drawCentre)
        double e[4][4] = { { 1, 0, 0, -(cb[0] - v->drawCentre[0]) }, { -1, 0, 0, cb[2] - v->drawCentre[0] },
                           { 0, 0, 1, -(cb[1] - v->drawCentre[2]) }, { 0, 0, -1, cb[3] - v->drawCentre[2] } };
        for (int k = 0; k < 4; k++) glClipPlane(GL_CLIP_PLANE0 + k, e[k]);
    }
    glPushMatrix(); glTranslatef(S->centre[0] - v->drawCentre[0], S->centre[1] - v->drawCentre[1], S->centre[2] - v->drawCentre[2]);
    const char *base = NULL; int vbo = S->vbo[0] != 0;
    if (vbo) { v->glBindBuffer_(GL_ARRAY_BUFFER_, S->vbo[0]); v->glBindBuffer_(GL_ELEMENT_ARRAY_BUFFER_, S->vbo[1]); } else base = (const char *)S->cpuV;
    int st = S->stride;
    glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_NORMAL_ARRAY); glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, st, base); glNormalPointer(GL_BYTE, st, base + 12); glColorPointer(3, GL_UNSIGNED_BYTE, st, base + 16);
    if (st == 28) glTexCoordPointer(2, GL_FLOAT, st, base + 20);
    for (int pass = 0; pass < 3; pass++) {                 // opaque, then water (blended, not hiding what's under it), then waterfalls
        // (passes: 1 = solid, 2 = water, areas and waterfalls, 3 = everything, 4 = water only, 8 = areas only, 16 = waterfalls only)
        // (the see-through waterfalls last and once: in .234-.235 walking drew them in the areas round and the water round)
        if (pass == 2 ? !(passes & (2 | 16)) : pass ? !(passes & (2 | 4 | 8)) : !(passes & 1)) continue;
        if (pass) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); }
        for (int r = 0; r < S->nrun; r++) {
            const struct V3SnapRun *R = &S->run[r];
            int solidArea = R->kind == 5 && R->alpha == 1;   // (a solid area: with the solid things - .256 drew it in the see-through round,
                                                             //  and the far world, in its own depth range, showed through)
            if ((R->scroll ? 2 : solidArea ? 0 : R->kind == 1 || R->kind == 5) != pass) continue;     // (waterfalls: blended, after the water)
            if (R->kind == 1 && !(passes & (2 | 4))) continue;
            if (R->kind == 5 && !solidArea && !(passes & (2 | 8))) continue;
            if (R->kind == 5 && R->alpha == 2) continue;      // (lines on the ground: not while walking)
            if (R->kind == 5) {                                // an area: see-through sides in its list colour, stronger edges
                const void *at = vbo ? (const void *)((size_t)R->first * 4) : (const void *)(S->cpuI + R->first);
                if (R->alpha == 1) {                           // solid (in the opaque round: depth, stencil as everything solid)
                    if (cb) for (int k = 0; k < 4; k++) glEnable(GL_CLIP_PLANE0 + k);
                    glDisableClientState(GL_COLOR_ARRAY); glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisable(GL_TEXTURE_2D);
                    glColor4ub(R->col[0], R->col[1], R->col[2], 255); glDrawElements(GL_TRIANGLES, R->count, GL_UNSIGNED_INT, at);
                    glEnableClientState(GL_COLOR_ARRAY);
                    for (int k = 0; k < 4; k++) glDisable(GL_CLIP_PLANE0 + k);
                    continue;
                }
                if (cb) for (int k = 0; k < 4; k++) glEnable(GL_CLIP_PLANE0 + k);     // (each tile draws its own part of a big area)
                glDisableClientState(GL_COLOR_ARRAY); glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisable(GL_TEXTURE_2D); glDisable(GL_LIGHTING);
                glStencilMask(0);                              // (see-through: the far-off world behind it must still be drawn)
                glColor4ub(R->col[0], R->col[1], R->col[2], 95); glDrawElements(GL_TRIANGLES, R->count, GL_UNSIGNED_INT, at);
                glPolygonMode(GL_FRONT_AND_BACK, GL_LINE); glLineWidth(1.5f);
                glColor4ub(R->col[0], R->col[1], R->col[2], 200); glDrawElements(GL_TRIANGLES, R->count, GL_UNSIGNED_INT, at);
                glPolygonMode(GL_FRONT_AND_BACK, GL_FILL); glLineWidth(1); glEnable(GL_LIGHTING); glEnableClientState(GL_COLOR_ARRAY); glStencilMask(0xFF);
                for (int k = 0; k < 4; k++) glDisable(GL_CLIP_PLANE0 + k);
                continue;
            }
            if (R->tex && st == 28) {
                glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, R->tex);
                if (R->kind <= 1 || R->kind == 6) {            // ground / water (and ground pieces): colour x detail texture, x2
                    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, 0x8570); glTexEnvi(GL_TEXTURE_ENV, 0x8571, GL_MODULATE);
                    glTexEnvi(GL_TEXTURE_ENV, 0x8580, GL_TEXTURE); glTexEnvi(GL_TEXTURE_ENV, 0x8581, 0x8577); glTexEnvf(GL_TEXTURE_ENV, 0x8573, 2.0f);
                    glMatrixMode(GL_TEXTURE); glLoadIdentity(); glScalef(R->uvs, R->uvs, 1); glMatrixMode(GL_MODELVIEW);
                } else {
                    glTexEnvf(GL_TEXTURE_ENV, 0x8573, 1.0f); glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
                    glMatrixMode(GL_TEXTURE); glLoadIdentity(); glMatrixMode(GL_MODELVIEW);
                    if (R->scroll) V3FallScroll(v);                  // waterfalls: the texture slides down
                    if (R->alpha) { glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER, 0.4f); }
                }
            } else { glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisable(GL_TEXTURE_2D); }
            if (R->kind == 3) glDisable(GL_LIGHTING);
            int wsh = R->kind == 1 && V3WaterBegin(v, R->wt, base, st);      // water: the water shader (or the old way)
            if (S == &v->wBack && v->wBROk && (R->kind == 2 || R->kind == 3 || R->kind == 6)) {
                // the far-off world's scenery: only outside the loaded squares (inside, the squares have it - or it's unticked):
                // four pieces round the squares' rectangle, each cut by planes (in this snapshot's own space)
                const float *B = v->wBR; float c0 = S->centre[0], c2 = S->centre[2];
                double pl[4][3][4] = { { { -1, 0, 0, B[0] - c0 } }, { { 1, 0, 0, -(B[2] - c0) } },
                                       { { 1, 0, 0, -(B[0] - c0) }, { -1, 0, 0, B[2] - c0 }, { 0, 0, -1, B[1] - c2 } },
                                       { { 1, 0, 0, -(B[0] - c0) }, { -1, 0, 0, B[2] - c0 }, { 0, 0, 1, -(B[3] - c2) } } };
                int npl[4] = { 1, 1, 3, 3 };
                if (R->alpha) { glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-1.5f, -6); }
                for (int q = 0; q < 4; q++) {
                    for (int k = 0; k < npl[q]; k++) { glClipPlane(GL_CLIP_PLANE0 + k, pl[q][k]); glEnable(GL_CLIP_PLANE0 + k); }
                    glDrawElements(GL_TRIANGLES, R->count, GL_UNSIGNED_INT, vbo ? (const void *)((size_t)R->first * 4) : (const void *)(S->cpuI + R->first));
                    for (int k = 0; k < npl[q]; k++) glDisable(GL_CLIP_PLANE0 + k);
                }
                glDisable(GL_POLYGON_OFFSET_FILL);
                if (R->kind == 3) glEnable(GL_LIGHTING);
                glDisable(GL_ALPHA_TEST);
                continue;
            }
            // (walking's tiles hold every triangle reaching into them: water - and the see-through waterfalls, else drawn
            // twice where a fall crosses a tile edge, more solid than in the area view (.234) - is cut to the tile's square)
            if (cb && (R->kind <= 1 || R->scroll)) for (int k = 0; k < 4; k++) glEnable(GL_CLIP_PLANE0 + k);
            // layering: the ground a little behind, see-through decals (road lines) a little in front of what they lie on
            if (R->kind == 0) { glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.5f, 6); }
            else if (R->kind == 2 && R->alpha) { glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-1.5f, -6); }
            if (S == &v->wBack && v->wBRgOk && v->walk && (R->kind == 0 || R->kind == 1 || R->kind == 4)) {
                // the far-off world's ground / water: whole outside the loaded squares; inside them only BELOW your eyes (it
                // fills the squares' edges and shows the sea floor through their water) - its coarse ground can be above
                // you in a dip and was then seen from underneath over your head, moving with you ("a mirror of the ground in
                // the sky"; like the unticked pipe before). Planes in this snapshot's own space; 4 stays the caller's.
                const float *B = v->wBRg; float c0 = S->centre[0], c1 = S->centre[1], c2 = S->centre[2];
                double pl[5][3][4] = { { { -1, 0, 0, B[0] - c0 } }, { { 1, 0, 0, -(B[2] - c0) } },
                                       { { 1, 0, 0, -(B[0] - c0) }, { -1, 0, 0, B[2] - c0 }, { 0, 0, -1, B[1] - c2 } },
                                       { { 1, 0, 0, -(B[0] - c0) }, { -1, 0, 0, B[2] - c0 }, { 0, 0, 1, -(B[3] - c2) } },
                                       { { 0, -1, 0, (v->wpos[1] - c1) - 0.05 } } };
                int npl[5] = { 1, 1, 3, 3, 1 };
                for (int q = 0; q < 5; q++) {
                    // (the last piece is the inside: its x / z bounds from the 4 box planes, 0-3, plus the height plane on 5)
                    if (q == 4) {
                        double bx[4][4] = { { 1, 0, 0, -(B[0] - c0) }, { -1, 0, 0, B[2] - c0 }, { 0, 0, 1, -(B[1] - c2) }, { 0, 0, -1, B[3] - c2 } };
                        for (int k = 0; k < 4; k++) { glClipPlane(GL_CLIP_PLANE0 + k, bx[k]); glEnable(GL_CLIP_PLANE0 + k); }
                        glClipPlane(GL_CLIP_PLANE5, pl[4][0]); glEnable(GL_CLIP_PLANE5);
                    } else for (int k = 0; k < npl[q]; k++) { glClipPlane(GL_CLIP_PLANE0 + k, pl[q][k]); glEnable(GL_CLIP_PLANE0 + k); }
                    glDrawElements(GL_TRIANGLES, R->count, GL_UNSIGNED_INT, vbo ? (const void *)((size_t)R->first * 4) : (const void *)(S->cpuI + R->first));
                    for (int k = 0; k < 4; k++) glDisable(GL_CLIP_PLANE0 + k);
                    glDisable(GL_CLIP_PLANE5);
                }
            } else
            glDrawElements(GL_TRIANGLES, R->count, GL_UNSIGNED_INT, vbo ? (const void *)((size_t)R->first * 4) : (const void *)(S->cpuI + R->first));
            glDisable(GL_POLYGON_OFFSET_FILL);
            for (int k = 0; k < 4; k++) glDisable(GL_CLIP_PLANE0 + k);
            if (wsh) V3WaterEnd(base, st);
            if (R->kind == 3) glEnable(GL_LIGHTING);
            glDisable(GL_ALPHA_TEST);
        }
        if (pass) { glDisable(GL_BLEND); glDepthMask(GL_TRUE); }
    }
    glMatrixMode(GL_TEXTURE); glLoadIdentity(); glMatrixMode(GL_MODELVIEW);
    glTexEnvf(GL_TEXTURE_ENV, 0x8573, 1.0f); glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glDisable(GL_TEXTURE_2D); glDisableClientState(GL_TEXTURE_COORD_ARRAY); glBindTexture(GL_TEXTURE_2D, 0);
    if (vbo) { v->glBindBuffer_(GL_ARRAY_BUFFER_, 0); v->glBindBuffer_(GL_ELEMENT_ARRAY_BUFFER_, 0); }
    glDisableClientState(GL_VERTEX_ARRAY); glDisableClientState(GL_NORMAL_ARRAY); glDisableClientState(GL_COLOR_ARRAY);
    glPopMatrix();
}
// after the current full-detail square: the previous one where the new one hasn't drawn, then the world where neither has
#define V3_NWALKDET 17
static const float kWalkDet[V3_NWALKDET] = { 2, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60, 64 };   // full-detail square sizes (.tscb units; x250 = game units: 500, then 1000 .. 16000 in steps of 1000)
static const float kWalkDetOld[11] = { 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64 };   // (save points from before .218 stored a place in this list)
static int V3WalkDetNearest(float a) { int b = 0; for (int i = 1; i < V3_NWALKDET; i++) if (fabsf(kWalkDet[i] - a) < fabsf(kWalkDet[b] - a)) b = i; return b; }
static float V3WalkNear(V3 *v);
static void V3WalkStep(V3 *v);
static int V3WalkWanted(V3 *v, int out[4][2]);
static int V3WalkTileFind(V3 *v, int tx, int tz);
static void V3WalkDrawSnaps(V3 *v) {
    {   // the rectangle the loaded squares round you fill (only if they fill it): the far-off world's scenery isn't drawn inside it
        int w[4][2], n = V3WalkWanted(v, w), x0 = 1 << 30, z0 = 1 << 30, x1 = -1, z1 = -1, got = 0;
        for (int k = 0; k < n; k++) { int t = V3WalkTileFind(v, w[k][0], w[k][1]); if (t < 0) continue; got++;
            if (w[k][0] < x0) x0 = w[k][0]; if (w[k][0] > x1) x1 = w[k][0]; if (w[k][1] < z0) z0 = w[k][1]; if (w[k][1] > z1) z1 = w[k][1]; }
        v->wBROk = got && got == (x1 - x0 + 1) * (z1 - z0 + 1);
        float A = kWalkDet[v->wDet], W2 = v->wWorldW[2], W3 = v->wWorldW[3];
        if (v->wBROk) {
            v->wBR[0] = x0 * A * W2; v->wBR[1] = z0 * A * W2; v->wBR[2] = fminf((x1 + 1) * A, W3) * W2; v->wBR[3] = fminf((z1 + 1) * A, W3) * W2;
            memcpy(v->wBRg, v->wBR, sizeof v->wBR); v->wBRgOk = 1;
        } else {
            // (squares still loading: the far-off world's ground is still kept out from above your eyes over the square
            // you stand on, if it's loaded - else it showed overhead in a dip again while the next square loaded)
            v->wBRgOk = 0;
            if (A * W2 > 0) {
                int tx = (int)floorf(v->wpos[0] / (A * W2)), tz = (int)floorf(v->wpos[2] / (A * W2));
                if (V3WalkTileFind(v, tx, tz) >= 0) {
                    v->wBRg[0] = tx * A * W2; v->wBRg[1] = tz * A * W2; v->wBRg[2] = fminf((tx + 1) * A, W3) * W2; v->wBRg[3] = fminf((tz + 1) * A, W3) * W2;
                    v->wBRgOk = 1;
                }
            }
        }
    }
    glEnable(GL_DEPTH_TEST); glEnable(GL_LIGHTING); glEnable(GL_LIGHT0); glEnable(GL_COLOR_MATERIAL); glEnable(GL_NORMALIZE);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 1, 0xFF); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);       // the tiles mark their pixels
    // every tile's solid parts first, then every tile's water: water drawn before a neighbour's sea floor was painted over
    // by it where you look through the water across the tiles' edge (strips "opening up" in lakes and the sea)
    for (int t = 0; t < 6; t++) if (v->wTile[t].s.ok) V3SnapDraw(v, &v->wTile[t].s, v->wTile[t].cb, 1);
    // the tiles' water: first only marked (stencil bit 2, nothing drawn) where it's seen. Looking through it near a tile's edge the
    // ray goes on past the tile's cut sea floor - there the far-off world's sea floor must be drawn UNDER this water (before,
    // the far-off world's floor and its own water were drawn over it: a lighter strip along the tiles' edges near land)
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE); glStencilMask(2); glStencilFunc(GL_ALWAYS, 2, 2); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    for (int t = 0; t < 6; t++) if (v->wTile[t].s.ok) V3SnapDraw(v, &v->wTile[t].s, v->wTile[t].cb, 4);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glStencilMask(0); glStencilFunc(GL_ALWAYS, 0, 0xFF); glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);   // areas: see-through, marking nothing
    for (int t = 0; t < 6; t++) if (v->wTile[t].s.ok) V3SnapDraw(v, &v->wTile[t].s, v->wTile[t].cb, 8);
    glStencilMask(0xFF);
    if (v->wBack.ok) {
        // the backdrop, only where no tile is (stencil), in two depth ranges of its own: the far part (horizon) first, then
        // the near part over it - each with fine depth steps (no flicker), and nothing near you cut away by a far-off near plane
        GLfloat pm[16]; glGetFloatv(GL_PROJECTION_MATRIX, pm);
        RECT rc; GetClientRect(v->gl, &rc); float w = (float)(rc.right > 1 ? rc.right : 1), h = (float)(rc.bottom > 1 ? rc.bottom : 1);
        float split = kWalkDet[v->wDet] * (v->wWorldW[2] > 0 ? v->wWorldW[2] : 250);
        // the two ranges overlap a little for the solid parts (no crack where the sea floor crosses from one to the other - seen
        // through the water as a thin light line moving with you); the far range's water starts exactly at the split (a cut
        // plane), so the water isn't drawn twice in the overlap
        float rng[2][2] = { { split * 0.9f, v->wRadius * 2.5f + 10 }, { V3WalkNear(v), split } };
        glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        for (int r = 0; r < 2; r++) {
            float nearp = rng[r][0], farp = rng[r][1], fy = nearp * 0.62f, fx = fy * w / h;
            glClear(GL_DEPTH_BUFFER_BIT);
            glMatrixMode(GL_PROJECTION); glLoadIdentity(); glFrustum(-fx, fx, -fy, fy, nearp, farp); glMatrixMode(GL_MODELVIEW);
            glStencilFunc(GL_EQUAL, 0, 1);                      // solids: wherever no tile's solid is (also under a tile's water)
            V3SnapDraw(v, &v->wBack, NULL, 1);
            glStencilFunc(GL_EQUAL, 0, 3);                      // water / areas: only where no tile's water will be drawn either
            if (r == 0) {
                glPushMatrix(); glLoadIdentity();
                { double e[4] = { 0, 0, -1, -split }; glClipPlane(GL_CLIP_PLANE4, e); }      // (eye space: only beyond the split)
                glPopMatrix(); glEnable(GL_CLIP_PLANE4);
                V3SnapDraw(v, &v->wBack, NULL, 2);
                glDisable(GL_CLIP_PLANE4);
            } else V3SnapDraw(v, &v->wBack, NULL, 2);
        }
        glMatrixMode(GL_PROJECTION); glLoadMatrixf(pm); glMatrixMode(GL_MODELVIEW);
    }
    // now the tiles' water, over whatever is under it. The depth buffer holds the far-off world's by now, so the tiles' solid parts
    // go into it again (depth only, nothing drawn) and the water is drawn with the usual depth test - every layer, nearest in
    // front (a waterfall in front of a lake, pools beside the sea, water under an island stays hidden)
    if (v->wBack.ok) {
        glClear(GL_DEPTH_BUFFER_BIT);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE); glStencilMask(0); glStencilFunc(GL_ALWAYS, 0, 0xFF);
        for (int t = 0; t < 6; t++) if (v->wTile[t].s.ok) V3SnapDraw(v, &v->wTile[t].s, v->wTile[t].cb, 1);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
    glStencilMask(0); glStencilFunc(GL_ALWAYS, 0, 0xFF); glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    for (int t = 0; t < 6; t++) if (v->wTile[t].s.ok) V3SnapDraw(v, &v->wTile[t].s, v->wTile[t].cb, 4);
    for (int t = 0; t < 6; t++) if (v->wTile[t].s.ok) V3SnapDraw(v, &v->wTile[t].s, v->wTile[t].cb, 16);   // waterfalls: last, once
    glStencilMask(0xFF);
    if (v->wDbgBack) {                                          // B: everything drawn by the low-detail world gets a red tint
        glStencilFunc(GL_EQUAL, 0, 1); glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT);
        glDisable(GL_DEPTH_TEST); glDisable(GL_TEXTURE_2D); glDisable(GL_LIGHTING); glDisable(GL_FOG); glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
        glDisableClientState(GL_COLOR_ARRAY);
        glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity(); glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
        glColor4f(1, 0, 0, 0.35f);
        glBegin(GL_QUADS); glVertex2f(-1, -1); glVertex2f(1, -1); glVertex2f(1, 1); glVertex2f(-1, 1); glEnd();
        glPopMatrix(); glMatrixMode(GL_PROJECTION); glPopMatrix(); glMatrixMode(GL_MODELVIEW);
        glPopAttrib(); glDepthMask(GL_TRUE); glEnableClientState(GL_COLOR_ARRAY);
    }
    glDisable(GL_STENCIL_TEST);
}
// the ground under x, z: the full-detail square if it covers the spot, else the whole world's heights; 0 = no ground known
struct V3ColQ;
static void V3ColVisit(V3 *v, float x, float z, float rad, void (*fn)(void *, const float *), void *ctx);
static void V3ColFloorFn(void *ctx, const float *c);
static float V3WalkGround(V3 *v, float x, float z, int *in) {
    if (V3IsDkbLayer(v)) {                               // DKB layers: the highest solid surface under the eyes (no height grid)
        struct { float x, z, lim, best; } q = { x, z, v->wpos[1], -1e30f };
        V3ColVisit(v, x, z, 0, V3ColFloorFn, &q);
        *in = q.best > -1e29f; return *in ? q.best : 0;
    }
    for (int t = 0; t < 6; t++) {                       // the full-detail tiles' own ground (the same heights as drawn)
        struct V3Tile *T = &v->wTile[t]; if (!T->s.ok || !T->h || T->G < 2) continue;
        float fx = (x - T->ox) / T->st, fz = (z - T->oz) / T->st; int G = T->G;
        if (!(fx >= 0 && fz >= 0 && fx <= G - 1 && fz <= G - 1)) continue;     // (written so a NaN position is outside too)
        int ix = (int)fx, iz = (int)fz; if (ix > G - 2) ix = G - 2; if (iz > G - 2) iz = G - 2;
        float ax = fx - ix, az = fz - iz; const float *H = T->h + (size_t)iz * G + ix;
        *in = 1; return (H[0] * (1 - ax) + H[1] * ax) * (1 - az) + (H[G] * (1 - ax) + H[G + 1] * ax) * az;
    }
    if (v->partOk && v->part.gridW > 1) { float g = V3GridH(&v->part, x, z, in); if (*in) return g; }
    *in = 0;
    if (!v->wGrid || v->wGridW < 2) return 0;
    float fx = (x - v->wGox) / v->wGst, fz = (z - v->wGoz) / v->wGst; int G = v->wGridW;
    if (!(fx >= 0 && fz >= 0 && fx <= G - 1 && fz <= G - 1)) return 0;
    int ix = (int)fx, iz = (int)fz; if (ix > G - 2) ix = G - 2; if (iz > G - 2) iz = G - 2;
    float tx = fx - ix, tz = fz - iz; const float *H = v->wGrid;
    float a = H[(size_t)iz * G + ix] * (1 - tx) + H[(size_t)iz * G + ix + 1] * tx, b = H[(size_t)(iz + 1) * G + ix] * (1 - tx) + H[(size_t)(iz + 1) * G + ix + 1] * tx;
    *in = 1; return a * (1 - tz) + b * tz;
}
// the player's height (game units: the map's metres), from the slider: 1 to 10 in halves; eyes at 93 % of it
static void V3WalkHgtLabel(V3 *v) {
    wchar_t t[120]; swprintf(t, 120, L"Player height: %.1f (eyes %.1f above the feet)", v->wHeight, v->wHeight * 0.93f);
    SetWindowTextW(v->wHgtLbl, t);
}
static void V3WalkJmpLabel(V3 *v);
static void V3WalkSetHeight(V3 *v, float h) {
    if (h < 1) h = 1; if (h > 10) h = 10;
    float feet = v->wpos[1] - v->wEye;
    v->wHeight = h; v->wEye = h * 0.93f; if (v->walk) v->wpos[1] = feet + v->wEye;
    wchar_t ini[1024], b[16]; V3WalkIni(ini, 1024); swprintf(b, 16, L"%d", (int)(h * 10 + 0.5f)); WritePrivateProfileStringW(L"3d", L"walk_player_height", b, ini);
    if (v->wHgtSl) SendMessageW(v->wHgtSl, TBM_SETPOS, TRUE, (LPARAM)(int)((h - 1) * 2 + 0.5f));
    if (v->wHgtLbl) V3WalkHgtLabel(v);
    if (v->wJmpLbl) V3WalkJmpLabel(v);
}
// the jump's height: a share of the player's height, 25 % to 500 % in quarters (slider 0-19)
static void V3WalkJmpLabel(V3 *v) {
    wchar_t t[120]; swprintf(t, 120, L"Jump height: %.0f %% of the player (%.1f)", v->wJump * 100, v->wJump * v->wHeight);
    SetWindowTextW(v->wJmpLbl, t);
}
static void V3WalkSetJump(V3 *v, float j) {
    if (j < 0.25f) j = 0.25f; if (j > 5) j = 5; v->wJump = j;
    wchar_t ini[1024], b[16]; V3WalkIni(ini, 1024); swprintf(b, 16, L"%d", (int)(j * 100 + 0.5f)); WritePrivateProfileStringW(L"3d", L"walk_jump_pct", b, ini);
    if (v->wJmpSl) SendMessageW(v->wJmpSl, TBM_SETPOS, TRUE, (LPARAM)(int)(j * 4 - 1 + 0.5f));
    if (v->wJmpLbl) V3WalkJmpLabel(v);
}
// the speed (1 x to 100 x): the slider and the mouse wheel
static void V3WalkSetSpeed(V3 *v, float m) {
    m = roundf(m); if (m < 1) m = 1; if (m > 100) m = 100; v->wSpeedMul = m;
    if (v->wSpdSl) SendMessageW(v->wSpdSl, TBM_SETPOS, TRUE, (LPARAM)(int)m);
    if (v->wSpdLbl) { wchar_t t[80]; swprintf(t, 80, L"Walking speed: %.0f\x00D7 (the mouse wheel too)", m); SetWindowTextW(v->wSpdLbl, t); }
}
static float V3WalkNear(V3 *v) { float n = v->wHeight * 0.08f; return n > 0.02f ? n : 0.02f; }   // (well inside the body's radius: no seeing into walls)
static void V3WalkDetLabel(V3 *v) {
    wchar_t t[120]; float W2 = v->part.terrWorld[2] > 0 ? v->part.terrWorld[2] : 250;
    swprintf(t, 120, L"Full detail around you: %.0f \x00D7 %.0f units", kWalkDet[v->wDet] * W2, kWalkDet[v->wDet] * W2);
    SetWindowTextW(v->wDetLbl, t);
}
// ---- tiles: (tx, tz) covers .tscb x from world min x + tx * size (the slider's size), the same for z
static int V3WalkTileCount(V3 *v) { float A = kWalkDet[v->wDet]; int n = (int)ceilf(v->wWorldW[3] / A - 0.001f); return n > 0 ? n : 1; }
static int V3WalkTileFind(V3 *v, int tx, int tz) { for (int t = 0; t < 6; t++) if (v->wTile[t].s.ok && v->wTile[t].tx == tx && v->wTile[t].tz == tz) return t; return -1; }
// the 2 x 2 tiles nearest you (the one you're in first), as tx / tz pairs; returns how many
static int V3WalkWanted(V3 *v, int out[4][2]) {
    float A = kWalkDet[v->wDet] * v->wWorldW[2]; int N = V3WalkTileCount(v), n = 0;
    float fx = v->wpos[0] / A, fz = v->wpos[2] / A;
    int cx = (int)floorf(fx), cz = (int)floorf(fz); if (cx < 0) cx = 0; if (cz < 0) cz = 0; if (cx > N - 1) cx = N - 1; if (cz > N - 1) cz = N - 1;
    int nx = fx - cx < 0.5f ? cx - 1 : cx + 1, nz = fz - cz < 0.5f ? cz - 1 : cz + 1;   // the neighbours on the nearer sides
    int c[4][2] = { { cx, cz }, { nx, cz }, { cx, nz }, { nx, nz } };
    for (int k = 0; k < 4; k++) if (c[k][0] >= 0 && c[k][1] >= 0 && c[k][0] < N && c[k][1] < N) { out[n][0] = c[k][0]; out[n][1] = c[k][1]; n++; }
    return n;
}
// walking keeps every texture it has met (so going back is quick); at the big tile sizes that filled the table (4096) and
// everything loaded after that had no textures at all - plain colours, even back at small sizes. When it's 3/4 full, the
// textures no kept tile / the backdrop draws with are let go (the ground layers and water stay).
static void V3WalkTexTidy(V3 *v) {
    if (v->ntex < V3_MAXTEX * 3 / 4) return;
    GLuint *used = NULL; size_t nu = 0, cu = 0;
    struct V3Snap *S[7]; int ns = 0; for (int t = 0; t < 6; t++) if (v->wTile[t].s.ok) S[ns++] = &v->wTile[t].s; if (v->wBack.ok) S[ns++] = &v->wBack;
    for (int i = 0; i < ns; i++) for (int r = 0; r < S[i]->nrun; r++) if (S[i]->run[r].tex) {
        if (nu == cu) { cu = cu ? cu * 2 : 1024; GLuint *u = (GLuint *)realloc(used, cu * sizeof *u); if (!u) { free(used); return; } used = u; }
        used[nu++] = S[i]->run[r].tex;
    }
    int out = 0;
    for (int t = 0; t < v->ntex; t++) {
        int keep = !strncmp(v->tex[t].key, "tera|", 5) || !strncmp(v->tex[t].key, "water|", 6);
        for (size_t k = 0; k < nu && !keep; k++) if (v->tex[t].id && used[k] == v->tex[t].id) keep = 1;
        if (keep) { if (out != t) v->tex[out] = v->tex[t]; out++; }
        else { if (v->tex[t].id) glDeleteTextures(1, &v->tex[t].id); free(v->tex[t].rgba); }
    }
    for (int t = out; t < v->ntex; t++) { v->tex[t].rgba = NULL; v->tex[t].id = 0; v->tex[t].key[0] = 0; }
    v->ntex = out; v->nmtex = 0;            // (the part is about to load again: its own texture list is rebuilt)
    free(used);
}
// starts loading tile (tx, tz) through the normal area pipeline; its mesh becomes a tile when it arrives
static void V3WalkLoadTile(V3 *v, int tx, int tz) {
    V3WalkTexTidy(v);
    float A = kWalkDet[v->wDet], W0 = v->wWorldW[0], W1 = v->wWorldW[1], W3 = v->wWorldW[3];
    float ax = W0 + tx * A, az = W1 + tz * A;
    if (ax + A > W0 + W3) ax = W0 + W3 - A; if (az + A > W1 + W3) az = W1 + W3 - A;      // (the last row / column: kept inside the world)
    if (ax < W0) ax = W0; if (az < W1) az = W1;
    // loaded 4 ground samples bigger on every side, on the same sample spacing as its neighbours (so the edges match);
    // drawn cut to its own square, so no gap or crack shows where two tiles meet
    int G0 = (int)(A * 512); if (G0 < 1024) G0 = 1024; if (G0 > 2048) G0 = 2048;
    float st = A / G0;
    v->wGridN = G0 + 8;
    swprintf(v->geom, 2048, L"terrainarea:%.9g,%.9g,%.9g,%d", ax - 4 * st, az - 4 * st, A + 8 * st, v->ovlSel);
    v->wLoadTx = tx; v->wLoadTz = tz; v->wTileLoading = 1; v->wAreaOn = 1;
    V3ReloadWorld(v);
}
// the next tile to load, if any: the one you're in first, then the nearest; stale ones (ticks changed) again
static void V3WalkPump(V3 *v) {
    if (V3IsDkbLayer(v)) return;                        // (DKB layers: no tiles)
    if (!v->walk || v->thread || v->loading || v->wTileLoading) return;
    int w[4][2], n = V3WalkWanted(v, w);
    for (int k = 0; k < n; k++) { int t = V3WalkTileFind(v, w[k][0], w[k][1]); if (t < 0 || v->wTile[t].stale) { V3WalkLoadTile(v, w[k][0], w[k][1]); return; } }
}
// collisions: the tile's solid triangles (not the gridded ground - its heights do that - nor water, areas, markers or what's
// unticked), kept in a grid of cells over the tile's square so the few near you are found at once
static void V3ColFree(struct V3Tile *T);
static void V3ColBuild(V3 *v, struct V3Tile *T) {
    V3ColFree(T);
    VoxPart *p = &v->part; if (!p->tv || !p->ti || !p->tmat) return;
    size_t g0 = p->gridW > 1 ? (size_t)(p->gridW - 1) * (p->gridW - 1) * 2 : 0;     // (the gridded ground comes first)
    float m = v->wEye * 2, x0 = T->cb[0] - m, z0 = T->cb[1] - m, x1 = T->cb[2] + m, z1 = T->cb[3] + m;
    size_t n = 0;
    // (DKB layers: not solid - the grass / plants, the banana / fossil markers, the grey "No model" boxes)
    static unsigned char dkbSkip[VOX_MAXMAT]; memset(dkbSkip, 0, sizeof dkbSkip);
    if (V3IsDkbLayer(v)) for (int k = 0; k < p->nmat && k < VOX_MAXMAT; k++) { const char *nm = p->matName[k];
        dkbSkip[k] = !strncmp(nm, "Surface object: ", 16) || !strncmp(nm, "Collectable: ", 13) || !strncmp(nm, "No model: ", 10) || !strncmp(nm, "Area: ", 6) || k == v->dkbSkyE; }
    for (int pass = 0; pass < 2; pass++) {
        for (size_t t = g0; t < p->nti; t++) {
            unsigned mt = p->tmat[t]; if (mt >= VOX_MAXMAT || v->hidden[mt] || v->waterBlend[mt]) continue;
            if (dkbSkip[mt]) continue;
            const uint32_t *q = p->ti + t * 3; if (q[0] >= p->ntv || q[1] >= p->ntv || q[2] >= p->ntv) continue;
            const float *a = p->tv + q[0] * 3, *b = p->tv + q[1] * 3, *c = p->tv + q[2] * 3;
            float lx = fminf(a[0], fminf(b[0], c[0])), hx = fmaxf(a[0], fmaxf(b[0], c[0])), lz = fminf(a[2], fminf(b[2], c[2])), hz = fmaxf(a[2], fmaxf(b[2], c[2]));
            if (hx < x0 || lx > x1 || hz < z0 || lz > z1) continue;
            if (pass) { memcpy(T->ct + n * 9, a, 12); memcpy(T->ct + n * 9 + 3, b, 12); memcpy(T->ct + n * 9 + 6, c, 12); }
            n++;
        }
        if (!pass) { if (!n || !(T->ct = (float *)malloc(n * 9 * sizeof(float)))) return; n = 0; }
    }
    T->nct = (int)n;
    T->ccs = v->wEye * 1.5f; if (T->ccs < 1) T->ccs = 1;
    T->cx0 = x0; T->cz0 = z0; T->cw = (int)ceilf((x1 - x0) / T->ccs); T->chh = (int)ceilf((z1 - z0) / T->ccs);
    if (T->cw < 1) T->cw = 1; if (T->chh < 1) T->chh = 1;
    if ((size_t)T->cw * T->chh > 4000000) { T->ccs *= 4; T->cw = (int)ceilf((x1 - x0) / T->ccs); T->chh = (int)ceilf((z1 - z0) / T->ccs); }
    size_t nc = (size_t)T->cw * T->chh;
    T->cStart = (int *)calloc(nc + 1, sizeof(int)); int *cur = NULL;
    if (!T->cStart) { V3ColFree(T); return; }
    for (int pass = 0; pass < 2; pass++) {                 // count per cell, then fill (cell ci's triangles: cIdx[cStart[ci] .. cStart[ci + 1]))
        for (int i = 0; i < T->nct; i++) {
            const float *c = T->ct + (size_t)i * 9;
            int ax = (int)((fminf(c[0], fminf(c[3], c[6])) - x0) / T->ccs), bx = (int)((fmaxf(c[0], fmaxf(c[3], c[6])) - x0) / T->ccs);
            int az = (int)((fminf(c[2], fminf(c[5], c[8])) - z0) / T->ccs), bz = (int)((fmaxf(c[2], fmaxf(c[5], c[8])) - z0) / T->ccs);
            if (ax < 0) ax = 0; if (az < 0) az = 0; if (bx >= T->cw) bx = T->cw - 1; if (bz >= T->chh) bz = T->chh - 1;
            for (int zz = az; zz <= bz; zz++) for (int xx = ax; xx <= bx; xx++) {
                size_t ci = (size_t)zz * T->cw + xx;
                if (!pass) T->cStart[ci + 1]++; else T->cIdx[cur[ci]++] = i;
            }
        }
        if (!pass) {
            for (size_t ci = 0; ci < nc; ci++) T->cStart[ci + 1] += T->cStart[ci];
            size_t tot = (size_t)T->cStart[nc];
            if (tot > 200000000 || !(T->cIdx = (int *)malloc((tot ? tot : 1) * sizeof(int))) || !(cur = (int *)malloc(nc * sizeof(int)))) { free(cur); V3ColFree(T); return; }
            memcpy(cur, T->cStart, nc * sizeof(int));
        }
    }
    free(cur);
}
// the tile that was loading has its mesh: keep it (replacing the same tile, else a free slot, else the farthest one not wanted)
static void V3WalkTileArrived(V3 *v) {
    v->wTileLoading = 0;
    if (!v->haveMesh) return;
    int t = V3WalkTileFind(v, v->wLoadTx, v->wLoadTz);
    if (t < 0) for (int k = 0; k < 6 && t < 0; k++) if (!v->wTile[k].s.ok) t = k;
    if (t < 0) {
        int w[4][2], n = V3WalkWanted(v, w); float A = kWalkDet[v->wDet] * v->wWorldW[2], best = -1;
        for (int k = 0; k < 6; k++) {
            int want = 0; for (int q = 0; q < n; q++) if (v->wTile[k].tx == w[q][0] && v->wTile[k].tz == w[q][1]) want = 1;
            if (want) continue;
            float dx = (v->wTile[k].tx + 0.5f) * A - v->wpos[0], dz = (v->wTile[k].tz + 0.5f) * A - v->wpos[2], d = dx * dx + dz * dz;
            if (d > best) { best = d; t = k; }
        }
        if (t < 0) t = 0;
    }
    V3SnapTake(v, &v->wTile[t].s);
    struct V3Tile *T = &v->wTile[t];
    {   // its list entries, by name (.245: the walking list showed only the last tile loaded - an island whose things were in
        // another tile showed just the markers that reached into this one)
        free(T->en); free(T->ec); T->en = NULL; T->ec = NULL; T->nen = 0;
        int ne = 0; for (int k = 0; k < v->part.nmat && k < VOX_MAXMAT; k++) if (v->part.matCount[k]) ne++;
        if (ne && (T->en = (char (*)[VOX_MATN])malloc((size_t)ne * VOX_MATN)) && (T->ec = (uint64_t *)malloc((size_t)ne * sizeof(uint64_t))))
            for (int k = 0; k < v->part.nmat && k < VOX_MAXMAT; k++) if (v->part.matCount[k]) { memcpy(T->en[T->nen], v->part.matName[k], VOX_MATN); T->ec[T->nen++] = v->part.matCount[k]; }
    }
    T->tx = v->wLoadTx; T->tz = v->wLoadTz; T->stale = 0;
    {   float A = kWalkDet[v->wDet], W2 = v->wWorldW[2], W3 = v->wWorldW[3];
        T->cb[0] = T->tx * A * W2; T->cb[1] = T->tz * A * W2;
        T->cb[2] = fminf((T->tx + 1) * A, W3) * W2; T->cb[3] = fminf((T->tz + 1) * A, W3) * W2; }
    free(T->h); T->h = NULL; T->G = 0;                    // its ground heights, for walking on it (the drawn ground, not the backdrop's)
    VoxPart *p = &v->part; int G = p->gridW;
    if (G > 1 && p->tv && (T->h = (float *)malloc((size_t)G * G * sizeof(float))) != NULL) {
        for (size_t i = 0; i < (size_t)G * G; i++) T->h[i] = p->tv[i * 3 + 1];
        T->G = G; T->ox = p->tv[0]; T->oz = p->tv[2]; T->st = p->tv[3] - p->tv[0];
    }
    V3ColBuild(v, T);                                     // its solid triangles, for collisions
    if (v->wLift) {                                       // just started: 5 above this tile's ground, once it's known
        int in = 0; float g = V3WalkGround(v, v->wpos[0], v->wpos[2], &in);
        if (in) { if (!v->wLiftKeep) v->wpos[1] = g + v->wEye + 21; v->wLift = 0; v->wLiftKeep = 0; v->wVy = 0; v->wOnGround = 0; V3WalkInfo(v); }
    }
}
static void V3ColFree(struct V3Tile *T) { free(T->ct); free(T->cStart); free(T->cIdx); T->ct = NULL; T->cStart = T->cIdx = NULL; T->nct = T->cw = T->chh = 0; }
static void V3WalkTilesFree(V3 *v) { for (int t = 0; t < 6; t++) { free(v->wTile[t].en); free(v->wTile[t].ec); v->wTile[t].en = NULL; v->wTile[t].ec = NULL; v->wTile[t].nen = 0; V3SnapFree(v, &v->wTile[t].s); free(v->wTile[t].h); v->wTile[t].h = NULL; v->wTile[t].G = 0; V3ColFree(&v->wTile[t]); } v->wTileLoading = 0; }
static void V3KeepSet(V3 *v, const char *name, unsigned char hid);
static void V3KgSet(V3 *v, const char *g, unsigned char st);
static void V3FillList(V3 *v);
/* a name from the game's files (UTF-8: DKB's Japanese model / display names) for showing: "%hs" read each byte as its
   own character, so 一方通行円形ドア（天面） came out as "ä¸æ¹éè¡..." (.286). Eight turns of buffers, for a few in one
   swprintf; the UI thread only. A name cut mid-character (a fixed-size field) loses only that last character. */
static const wchar_t *V3W(const char *s) {
    static wchar_t buf[8][600]; static int turn = 0; wchar_t *o = buf[turn]; turn = (turn + 1) & 7;
    if (!s) { o[0] = 0; return o; }
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, o, 600);
    if (n <= 0) { int i = 0; for (; s[i] && i < 599; i++) o[i] = (unsigned char)s[i]; o[i] = 0; }   // (too long / not UTF-8: as before)
    o[599] = 0;
    for (wchar_t *q = o; *q; q++) if (*q == 0xFFFD) { *q = 0; break; }   // (a character cut in half at the end)
    return o;
}
// ---- the walk's save point (Save while walking): where you are, which way you look, the options and every tick, in
// <exe folder>\saved_views\walk_<hash>.txt (one per world: its folder). Ticking Walk the world again starts there.
static void V3WalkSavePath(const V3 *v, wchar_t *out, size_t n, int makeDir) {
    unsigned long long h = 1469598103934665603ULL; const wchar_t *k = v->dir;
    for (const wchar_t *q = k; *q; q++) { h ^= (unsigned)*q; h *= 1099511628211ULL; }
    for (const char *q = "|walk"; *q; q++) { h ^= (unsigned char)*q; h *= 1099511628211ULL; }
    if (V3IsDkbLayer(v)) for (const wchar_t *q = v->geom; *q; q++) { h ^= (unsigned)*q; h *= 1099511628211ULL; }   // (DKB: one save point per layer / scenario)
    wchar_t exe[1024]; GetModuleFileNameW(NULL, exe, 1024); wchar_t *sl = wcsrchr(exe, L'\\'); if (sl) *sl = 0;
    wchar_t d[1100]; swprintf(d, 1100, L"%ls\\saved_views", exe); if (makeDir) CreateDirectoryW(d, NULL);
    swprintf(out, n, L"%ls\\walk_%016llx.txt", d, h);
}
static int V3WalkSave(V3 *v) {
    if (!v->walk) return 0;
    size_t cap = 8192 + (size_t)(v->nkeep + v->nkg + VOX_MAXMAT) * (VOX_MATN + 12), o = 0; char *t = (char *)malloc(cap); if (!t) return 0;
    o += snprintf(t + o, cap - o, "ns2dig walk 1\npos %.4f %.4f %.4f\nlook %.4f %.4f\ncoll %d\nfly %d\nspeed %g\nheight %g\njump %g\ndetu %g\n",
                  v->wpos[0], v->wpos[1] - v->wEye, v->wpos[2], v->wyaw, v->wpitch, v->wColl, v->wFly, v->wSpeedMul, v->wHeight, v->wJump, kWalkDet[v->wDet]);
    o += snprintf(t + o, cap - o, "wrip %g\nwrsp %g\n", v->wRip, v->wRsp);      // the water sliders: ripple size and speed
    for (int q = 0; q < v->nkg && o + VOX_MATN + 12 < cap; q++) if (v->kgState[q] == 1 || v->kgState[q] == 2) o += snprintf(t + o, cap - o, "grp %d %s\n", v->kgState[q], v->kgName[q]);
    for (int q = 0; q < v->nkeep && o + VOX_MATN + 12 < cap; q++) o += snprintf(t + o, cap - o, "hide %d %s\n", v->keepHidden[q] ? 1 : 0, v->keepName[q]);
    if (v->partOk) for (int k = 0; k < v->part.nmat && k < VOX_MAXMAT && o + VOX_MATN + 12 < cap; k++) o += snprintf(t + o, cap - o, "hide %d %s\n", v->hidden[k] ? 1 : 0, v->part.matName[k]);
    wchar_t path[1300]; V3WalkSavePath(v, path, 1300, 1);
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); int ok = 0;
    if (f != INVALID_HANDLE_VALUE) { DWORD wr; ok = WriteFile(f, t, (DWORD)o, &wr, NULL) && wr == o; CloseHandle(f); }
    free(t); return ok;
}
static char *V3WalkReadSave(V3 *v) {
    wchar_t path[1300]; V3WalkSavePath(v, path, 1300, 0);
    size_t n; unsigned char *b = VoxReadFile(path, &n); if (!b) return NULL;
    char *t = (char *)realloc(b, n + 1); if (!t) { free(b); return NULL; } t[n] = 0;
    if (strncmp(t, "ns2dig walk 1\n", 14)) { free(t); return NULL; }
    return t;
}
// the walk's ticks, before it starts: from the save point, else Area off and Marker off except P-switches, ? panels and
// special coins. Applied to the whole world (its far-off copy is built with them) and remembered by name for the squares.
// Returns 1 if the whole world's ticks changed (it's built again first).
static int V3WalkApplyTicks(V3 *v, const char *sv) {
    // (the ticks before walking: put back when walking stops)
    free(v->wPreKeepName); free(v->wPreKeepHid); free(v->wPreKgName); free(v->wPreKgState);
    v->wPreNkeep = v->nkeep; v->wPreNkg = v->nkg;
    v->wPreKeepName = v->nkeep ? (char (*)[VOX_MATN])malloc((size_t)v->nkeep * VOX_MATN) : NULL; v->wPreKeepHid = v->nkeep ? (unsigned char *)malloc((size_t)v->nkeep) : NULL;
    v->wPreKgName = v->nkg ? (char (*)[VOX_MATN])malloc((size_t)v->nkg * VOX_MATN) : NULL; v->wPreKgState = v->nkg ? (unsigned char *)malloc((size_t)v->nkg) : NULL;
    if (v->wPreKeepName && v->wPreKeepHid) { memcpy(v->wPreKeepName, v->keepName, (size_t)v->nkeep * VOX_MATN); memcpy(v->wPreKeepHid, v->keepHidden, (size_t)v->nkeep); } else v->wPreNkeep = 0;
    if (v->wPreKgName && v->wPreKgState) { memcpy(v->wPreKgName, v->kgName, (size_t)v->nkg * VOX_MATN); memcpy(v->wPreKgState, v->kgState, (size_t)v->nkg); } else v->wPreNkg = 0;
    for (int k = 0; k < v->part.nmat && k < VOX_MAXMAT; k++) V3KeepSet(v, v->part.matName[k], v->hidden[k]);   // (the world view's own, by name)
    if (sv) {
        for (const char *q = strstr(sv, "\ngrp "); q; q = strstr(q + 1, "\ngrp ")) {
            int st = q[5] - '0'; const char *nm = q + 7, *e = strchr(nm, '\n'); char g[VOX_MATN];
            snprintf(g, sizeof g, "%.*s", (int)(e ? e - nm : (long)strlen(nm)), nm); if (st == 1 || st == 2) V3KgSet(v, g, (unsigned char)st);
        }
        for (const char *q = strstr(sv, "\nhide "); q; q = strstr(q + 1, "\nhide ")) {
            int hid = q[6] == '1'; const char *nm = q + 8, *e = strchr(nm, '\n'); char nmb[VOX_MATN];
            snprintf(nmb, sizeof nmb, "%.*s", (int)(e ? e - nm : (long)strlen(nm)), nm); V3KeepSet(v, nmb, (unsigned char)hid);
        }
    } else {
        V3KgSet(v, "Area", 2); V3KgSet(v, "Marker", 0);
        for (int q = 0; q < v->nkeep; q++) {                  // (no save point: everything shown except Area and most markers)
            const char *n = v->keepName[q];
            if (!strncmp(n, "Area: ", 6)) v->keepHidden[q] = 1;
            else if (!strncmp(n, "Marker: ", 8)) v->keepHidden[q] = strcmp(n + 8, "PSwitch") && strcmp(n + 8, "HatenaPanel") && strcmp(n + 8, "SpecialCoin");
            else if (!strncmp(n, "Island: ", 8) || !strncmp(n, "Stage: Rainbow Road: marker ", 28)) v->keepHidden[q] = 1;   // (unticked at first, as in the world view - .244: StormClouds_00's 3 model-less objects shown as blue diamonds in the sky)
            else v->keepHidden[q] = 0;
        }
    }
    // the whole world's own entries now: whole-group rules first, then each one's own (kept) tick
    int changed = 0;
    for (int k = 0; k < v->part.nmat && k < VOX_MAXMAT; k++) {
        unsigned char h = v->hidden[k]; char g[VOX_MATN]; V3MatCat(v, k, g);
        for (int q = 0; q < v->nkeep; q++) if (!strcmp(v->keepName[q], v->part.matName[k])) { h = v->keepHidden[q]; break; }
        for (int q = 0; q < v->nkg; q++) if (!strcmp(v->kgName[q], g)) { if (v->kgState[q] == 1) h = 0; else if (v->kgState[q] == 2) h = 1; break; }
        if (h != v->hidden[k]) { v->hidden[k] = h; changed = 1; }
    }
    return changed;
}
static void V3WalkStartDkb(V3 *v);
static void V3WalkStart(V3 *v) {
    VoxPart *p = &v->part;
    if (V3IsDkbLayer(v)) { V3WalkStartDkb(v); return; }
    if (!v->haveMesh || !v->partOk || v->thread || !(p->terrWorld[2] > 0) || p->gridW < 2 || wcscmp(v->geom, L"terrainworld")) {
        SendMessageW(v->walkCb, BM_SETCHECK, BST_UNCHECKED, 0);
        if (v->thread) MessageBoxW(v->wnd, L"Wait for the view to finish loading first.", L"Walk the world", MB_OK | MB_ICONINFORMATION);
        return;
    }
    char *sv = V3WalkReadSave(v);
    if (!v->wTicksDone) {                                   // the walk's ticks first; if the world's change, it's built again, then on
        if (V3WalkApplyTicks(v, sv)) {
            V3FillList(v); v->wStartPending = 1;
            swprintf(v->status, 256, L"Getting the world ready for walking..."); V3UpdateInfo(v);
            V3RequestBuild(v); free(sv); return;
        }
    }
    v->wTicksDone = 0;
    // eye height: about 1.7 times a P-switch (the collectibles are the game's own models at real size), else 1.7 units
    float eye = 1.7f;
    if (v->ncinst) { float hs[64]; int nh = 0; for (int i = 0; i < v->ncinst && nh < 64; i++) if (v->cinst[i].h > 0) hs[nh++] = v->cinst[i].h;
        if (nh) { for (int a = 0; a < nh; a++) for (int b = a + 1; b < nh; b++) if (hs[b] < hs[a]) { float t = hs[a]; hs[a] = hs[b]; hs[b] = t; }
                  float med = hs[nh / 2] / (v->collScale > 1 ? v->collScale : 1); if (med > 0.05f && med < 50) eye = med * 1.7f; } }
    // a game-sized person: the collectibles' height is about a metre; the player is about 3 m tall (eyes at 2.8 m) - not real,
    // but at a person's real height the world looks as if seen from near the ground (user 23:31)
    v->wMetre = eye / 1.7f;                                 // (speeds and gravity: in these "metres")
    {   wchar_t ini[1024]; V3WalkIni(ini, 1024); int hh = GetPrivateProfileIntW(L"3d", L"walk_player_height", 35, ini);
        v->wHeight = hh / 10.0f; if (v->wHeight < 1) v->wHeight = 1; if (v->wHeight > 10) v->wHeight = 10; }
    v->wEye = v->wHeight * 0.93f; eye = v->wEye;
    {   wchar_t ini[1024]; V3WalkIni(ini, 1024); v->wJump = GetPrivateProfileIntW(L"3d", L"walk_jump_pct", 75, ini) / 100.0f;
        if (v->wJump < 0.25f) v->wJump = 0.25f; if (v->wJump > 5) v->wJump = 5; }
    // the whole world: its square, its ground heights (for walking outside the detailed square) and the mesh as a backdrop
    int G1 = p->gridW; v->wGox = p->tv[0]; v->wGoz = p->tv[2]; v->wGst = p->tv[3] - p->tv[0];
    memcpy(v->wWorldW, p->terrWorld, sizeof v->wWorldW);
    free(v->wGrid); v->wGrid = (float *)malloc((size_t)G1 * G1 * sizeof(float)); v->wGridW = v->wGrid ? G1 : 0;
    if (v->wGrid) for (size_t i = 0; i < (size_t)G1 * G1; i++) v->wGrid[i] = p->tv[i * 3 + 1];
    float cx = v->wGox + v->wGst * (G1 - 1) / 2, cz = v->wGoz + v->wGst * (G1 - 1) / 2; int in = 0;
    float gy = V3GridH(p, cx, cz, &in);
    {   // start at x 0, z 0 (as shown: the world's middle), height 5 - lifted to eye height if the ground there is higher
        float half = p->terrWorld[3] * p->terrWorld[2] / 2;
        cx = half; cz = half; gy = V3GridH(p, cx, cz, &in);
        v->wpos[0] = cx; v->wpos[2] = cz; v->wpos[1] = (in ? gy : 0) + eye + 21;  // ("21 above the ground" in the info box: you drop onto it)
    }
    v->wyaw = 0; v->wpitch = 0; v->walk = 1; v->wLastT = GetTickCount(); v->wLift = 1; v->wLiftKeep = 0;
    {   wchar_t ini[1024]; V3WalkIni(ini, 1024); v->wColl = GetPrivateProfileIntW(L"3d", L"walk_collide", 1, ini) ? 1 : 0; }
    v->wFly = 0; v->wVy = 0; v->wOnGround = 0; v->wLastSpace = 0;
    if (sv) {                                               // the save point: there, looking that way, with its options
        float x, fy, z, yw, pt, sp, ht, jp; int c, fl, dt;
        const char *q;
        if ((q = strstr(sv, "\nheight ")) && sscanf(q + 8, "%f", &ht) == 1 && ht >= 1 && ht <= 10) { v->wHeight = ht; v->wEye = ht * 0.93f; eye = v->wEye; }
        if ((q = strstr(sv, "\njump ")) && sscanf(q + 6, "%f", &jp) == 1 && jp >= 0.25f && jp <= 5) v->wJump = jp;
        if ((q = strstr(sv, "\nspeed ")) && sscanf(q + 7, "%f", &sp) == 1 && sp >= 1 && sp <= 100) v->wSpeedMul = roundf(sp);
        float du;
        if ((q = strstr(sv, "\ndetu ")) && sscanf(q + 6, "%f", &du) == 1 && du > 0) { v->wDet = V3WalkDetNearest(du); SendMessageW(v->wDetSl, TBM_SETPOS, TRUE, v->wDet); }
        else if ((q = strstr(sv, "\ndet ")) && sscanf(q + 5, "%d", &dt) == 1 && dt >= 0 && dt <= 10) { v->wDet = V3WalkDetNearest(kWalkDetOld[dt]); SendMessageW(v->wDetSl, TBM_SETPOS, TRUE, v->wDet); }
        {   float wr, ws;                                   // the water sliders (save points from .237 on; older ones keep the current values)
            if ((q = strstr(sv, "\nwrip ")) && sscanf(q + 6, "%f", &wr) == 1 && wr >= 20 && wr <= 400) {
                v->wRip = roundf(wr / 10) * 10; SendMessageW(v->wRipSl, TBM_SETPOS, TRUE, (LPARAM)(v->wRip / 10)); V3WaterRipLabel(v); }
            if ((q = strstr(sv, "\nwrsp ")) && sscanf(q + 6, "%f", &ws) == 1 && ws >= 0 && ws <= 20) {
                v->wRsp = roundf(ws); SendMessageW(v->wRspSl, TBM_SETPOS, TRUE, (LPARAM)v->wRsp); V3WaterSpdLabel(v); }
        }
        if ((q = strstr(sv, "\ncoll ")) && sscanf(q + 6, "%d", &c) == 1) v->wColl = c ? 1 : 0;
        if ((q = strstr(sv, "\nfly ")) && sscanf(q + 5, "%d", &fl) == 1) v->wFly = fl ? 1 : 0;
        if ((q = strstr(sv, "\nlook ")) && sscanf(q + 6, "%f %f", &yw, &pt) == 2 && isfinite(yw) && isfinite(pt)) { v->wyaw = yw; v->wpitch = pt; }
        if ((q = strstr(sv, "\npos ")) && sscanf(q + 5, "%f %f %f", &x, &fy, &z) == 3 && isfinite(x) && isfinite(fy) && isfinite(z)) {
            v->wpos[0] = x; v->wpos[1] = fy + v->wEye; v->wpos[2] = z; v->wLiftKeep = 1;   // (wait in the air there until the ground has loaded)
        }
    }
    free(sv);
    SendMessageW(v->collCb, BM_SETCHECK, v->wColl ? BST_CHECKED : BST_UNCHECKED, 0); ShowWindow(v->collCb, SW_SHOW);
    v->wRadius = v->radius; V3SnapTake(v, &v->wBack);
    ShowWindow(v->lod, SW_HIDE); ShowWindow(v->resLbl, SW_HIDE); ShowWindow(v->resSl, SW_HIDE);   // (the resolution: the squares are full detail, the backdrop as loaded - none while walking)
    ShowWindow(v->wDetLbl, SW_SHOW); ShowWindow(v->wDetSl, SW_SHOW); V3WalkDetLabel(v);
    SendMessageW(v->wHgtSl, TBM_SETPOS, TRUE, (LPARAM)(int)((v->wHeight - 1) * 2 + 0.5f)); V3WalkHgtLabel(v);
    ShowWindow(v->wHgtLbl, SW_SHOW); ShowWindow(v->wHgtSl, SW_SHOW);
    SendMessageW(v->wJmpSl, TBM_SETPOS, TRUE, (LPARAM)(int)(v->wJump * 4 - 1 + 0.5f)); V3WalkJmpLabel(v);
    ShowWindow(v->wJmpLbl, SW_SHOW); ShowWindow(v->wJmpSl, SW_SHOW);
    V3WalkSetSpeed(v, v->wSpeedMul); ShowWindow(v->wSpdLbl, SW_SHOW); ShowWindow(v->wSpdSl, SW_SHOW);
    ShowWindow(v->ovlCb, SW_HIDE); V3Layout(v);
    SetTimer(v->wnd, V3_TIMER_WALK, 15, NULL);
    V3WalkPump(v);                                          // the full-detail tiles around you
    V3WalkCapture(v); V3WalkInfo(v);
    InvalidateRect(v->gl, NULL, FALSE);
}
/* Walk the layer (DKB layer maps, user 03:04): the same controls as Walk the world - click the view, WASD, mouse, Space /
   Shift, Ctrl, C collisions, double-Space fly, the height / jump / speed sliders, the x / y / z warp boxes, the save
   point. The whole layer is already loaded, so there are no tiles: the solid things are the shown triangles (not the
   grass / plants, markers or grey boxes, not water), in a grid of cells, made once when walking starts. You start 20 m
   above the player's own start (the scenario's PlayerList), else over the middle of the layer. Sizes are the game's
   metres. */
static float g_walkSpdOther; static int g_walkSkyOn; static unsigned char g_walkFarOn[VOX_MAXMAT];   // (entries ticked for the walk, unticked after)
static int V3DkbHilltop(const V3 *v) { return !strncmp(v->dkbSky, "HillLevel", 9); }   // (the Hilltop layer: its sky model is HillLevelSky00)
static void V3WalkStartDkb(V3 *v) {
    VoxPart *p = &v->part;
    /* (.351) the layer's extent (what "fell out of the layer" is measured by) came from the terrain fields' triangles only:
       a stage whose fields gave none here (IntervalSkyDivingBossStage - the box wouldn't stay ticked, user 17:43) had no
       extent, and walking was refused without a word. Now: from everything drawn, and a message if there's nothing */
    if (!v->thread && p->tv && p->ntv && !(v->dkbFieldHi[0] > v->dkbFieldLo[0]))
        for (size_t q = 0; q < p->ntv; q++) for (int k = 0; k < 3; k++) { float w = p->tv[q * 3 + k]; if (w < v->dkbFieldLo[k]) v->dkbFieldLo[k] = w; if (w > v->dkbFieldHi[k]) v->dkbFieldHi[k] = w; }
    if (!v->haveMesh || !v->partOk || v->thread || !p->tv || !p->ntv || !(v->dkbFieldHi[0] > v->dkbFieldLo[0])) {
        SendMessageW(v->walkCb, BM_SETCHECK, BST_UNCHECKED, 0);
        if (v->thread) MessageBoxW(v->wnd, L"Wait for the layer to finish loading first.", L"Walk the layer", MB_OK | MB_ICONINFORMATION);
        else { wchar_t m[300]; swprintf(m, 300, L"There's nothing to walk on in this view (%ls).", !v->partOk ? L"the layer didn't load" : !p->tv || !p->ntv ? L"no terrain or models were drawn" : L"no extent");
            MessageBoxW(v->wnd, m, L"Walk the layer", MB_OK | MB_ICONINFORMATION); }
        return;
    }
    HCURSOR oc = SetCursor(LoadCursor(NULL, IDC_WAIT));
    char *sv = V3WalkReadSave(v);
    g_walkSpdOther = v->wSpeedMul; v->wSpeedMul = 1;      // (the speed: 1 here unless saved - the world's own speed is kept for it)
    {   wchar_t ini[1024]; V3WalkIni(ini, 1024); int hh = GetPrivateProfileIntW(L"3d", L"walk_player_height", 35, ini);
        v->wHeight = hh / 10.0f; if (v->wHeight < 1) v->wHeight = 1; if (v->wHeight > 10) v->wHeight = 10;
        v->wJump = GetPrivateProfileIntW(L"3d", L"walk_jump_pct", 75, ini) / 100.0f; if (v->wJump < 0.25f) v->wJump = 0.25f; if (v->wJump > 5) v->wJump = 5;
        v->wColl = GetPrivateProfileIntW(L"3d", L"walk_collide", 1, ini) ? 1 : 0; }
    v->wEye = v->wHeight * 0.93f;
    memset(v->wWorldW, 0, sizeof v->wWorldW); free(v->wGrid); v->wGrid = NULL; v->wGridW = 0; v->wAreaOn = 0;
    if (V3DkbHilltop(v)) { v->dkbStart[0] = 132; v->dkbStart[1] = 60; v->dkbStart[2] = 352; v->dkbHaveStart = 1; }   // (Hilltop: the user's chosen start - feet at 132, 80, 352 after the 20 m drop; .294)
    if (!strcmp(v->dkbStg, "LakeLevelStage")) { v->dkbStart[0] = -2; v->dkbStart[1] = 41; v->dkbStart[2] = 409; v->dkbHaveStart = 1; }   // (Lagoon, SL100: the user's chosen start, x -2, y 61, z 409; .332)
    if (!strcmp(v->dkbStg, "UnderLevelStage")) { v->dkbStart[0] = -155; v->dkbStart[1] = 8; v->dkbStart[2] = 18; v->dkbHaveStart = 1; }   // (Ingot Isle Cave-In, SL10: the user's chosen start, x -155, y 28, z 18; .325)
    if (!strncmp(v->dkbSky, "GroundLevel", 11)) { v->dkbStart[0] = 0; v->dkbStart[1] = -14; v->dkbStart[2] = -89; v->dkbHaveStart = 1; }   // (Ingot Isle, SL1: the user's chosen start, x 0, y 6, z -89 - as Hilltop's; .323)
    float sx = v->dkbHaveStart ? v->dkbStart[0] : (v->dkbFieldLo[0] + v->dkbFieldHi[0]) / 2, sz = v->dkbHaveStart ? v->dkbStart[2] : (v->dkbFieldLo[2] + v->dkbFieldHi[2]) / 2;
    float sy = v->dkbHaveStart ? v->dkbStart[1] : v->dkbFieldHi[1];
    v->wpos[0] = sx; v->wpos[1] = sy + v->wEye + 20; v->wpos[2] = sz;
    v->wyaw = 0; v->wpitch = 0; v->wFly = 0; v->wVy = 0; v->wOnGround = 0; v->wLastSpace = 0;
    if (!strncmp(v->dkbSky, "GroundLevel", 11)) v->wyaw = 180;   // (Ingot Isle: facing south, +z - the user's choice, .326; yaw 0 faces north, -z)
    if (sv) {                                               // the save point
        float x, fy, z, yw, pt, sp, ht, jp; int c, fl; const char *q;
        if ((q = strstr(sv, "\nheight ")) && sscanf(q + 8, "%f", &ht) == 1 && ht >= 1 && ht <= 10) { v->wHeight = ht; v->wEye = ht * 0.93f; }
        if ((q = strstr(sv, "\njump ")) && sscanf(q + 6, "%f", &jp) == 1 && jp >= 0.25f && jp <= 5) v->wJump = jp;
        if ((q = strstr(sv, "\nspeed ")) && sscanf(q + 7, "%f", &sp) == 1 && sp >= 1 && sp <= 100) v->wSpeedMul = roundf(sp);
        if ((q = strstr(sv, "\ncoll ")) && sscanf(q + 6, "%d", &c) == 1) v->wColl = c ? 1 : 0;
        if ((q = strstr(sv, "\nfly ")) && sscanf(q + 5, "%d", &fl) == 1) v->wFly = fl ? 1 : 0;
        if ((q = strstr(sv, "\nlook ")) && sscanf(q + 6, "%f %f", &yw, &pt) == 2 && isfinite(yw) && isfinite(pt)) { v->wyaw = yw; v->wpitch = pt; }
        if ((q = strstr(sv, "\npos ")) && sscanf(q + 5, "%f %f %f", &x, &fy, &z) == 3 && isfinite(x) && isfinite(fy) && isfinite(z)) { v->wpos[0] = x; v->wpos[1] = fy + v->wEye; v->wpos[2] = z; }
        free(sv);
    }
    v->wMetre = v->wEye / 1.7f;                             // (speeds and gravity in "metres" of your height, as in Walk the world)
    // the solid triangles: one collision "tile" over the whole layer (plus 100 m round it)
    V3WalkTilesFree(v);
    struct V3Tile *T = &v->wTile[0]; memset(T, 0, sizeof *T);
    T->cb[0] = v->dkbFieldLo[0] - 100; T->cb[1] = v->dkbFieldLo[2] - 100; T->cb[2] = v->dkbFieldHi[0] + 100; T->cb[3] = v->dkbFieldHi[2] + 100;
    V3ColBuild(v, T); T->colOnly = T->cIdx != NULL;
    SetCursor(oc);
    if (!T->colOnly) { MessageBoxW(v->wnd, L"Not enough memory for walking (the layer's solid surfaces). Collisions are off.", L"Walk the layer", MB_OK | MB_ICONWARNING); v->wColl = 0; }
    v->walk = 1; v->wLastT = GetTickCount(); v->wLift = 0; v->wLiftKeep = 0; v->wRadius = v->radius;
    g_walkSkyOn = 0;                                       // the game's sky model: ticked while walking (unticked again after, if it was)
    if (v->dkbSkyE >= 0 && v->dkbSkyE < VOX_MAXMAT && v->hidden[v->dkbSkyE]) { v->hidden[v->dkbSkyE] = 0; g_walkSkyOn = 1; V3FillList(v); V3RequestBuild(v); }
    {   // DK Island's backdrop (IslandLevelDistantView01, the far islands and hills): ticked while walking, unticked again after
        // if it was (user 17:51). After the collisions are built: it isn't walked on
        int any = 0; memset(g_walkFarOn, 0, sizeof g_walkFarOn);
        for (int e = 0; e < v->part.nmat && e < VOX_MAXMAT; e++)
            {   const char *mn = v->part.matName[e];   // (.331: and Ingot Isle's backdrop - GroundLevelOnOffDistantView02 to 05: terrain, red trees,
                                                        //  banana mine, moon - user's choice)
                int fv2 = !strncmp(mn, "Object: IslandLevelDistantView01", 32)
                       || (!strncmp(mn, "Object: GroundLevelOnOffDistantView0", 36) && mn[36] >= '2' && mn[36] <= '5')
                       || !strncmp(mn, "Object: LakeLevelDistantView10", 30) || !strncmp(mn, "Object: LakeLevelOnOffDistantView00", 35)   // (.333: the Lagoon's cloud sea and monkey islands - user)
                       /* (.353) the Forest, Freezer and Divide layers' backdrops (user 19:46: in the game they hide most of the sky):
                          ForestLevelOnOffDistantView00-05, IceLevelOnOffDistantView00-02, BranchLevelDistantView00 / 01. Not
                          ForestLevelDistantView00-03: named 遠景_…_影専用 = backdrop, for shadows only (not seen) */
                       || (!strncmp(mn, "Object: ForestLevelOnOffDistantView", 35) && strncmp(mn + 35, "01", 2) && strncmp(mn + 35, "03", 2))   // (.354: not 01 / 03 - the middle and lower levels' backdrops, rock that covers other floors; user .353)
                       || (!strncmp(mn, "Object: IceLevelOnOffDistantView", 32) && !strstr(mn, "(abyss)"))
                       || !strncmp(mn, "Object: BranchLevelDistantView", 30)
                       || !strncmp(mn, "Object: StormLevelOnOffDistantView00", 36) || !strncmp(mn, "Object: StormLevelOnOffDistantView01", 36)   // (.358: the Tempest's backdrops - user 21:45)
                       || (!strncmp(mn, "Object: MeltLevelOnOffDistantView0", 34) && mn[34] >= '0' && mn[34] <= '4' && mn[34] != '2')   // (.361: the Feast's backdrops 00-04 but not 02, the abyss - user 23:15 / 23:18)
                       || !strncmp(mn, "Object: CoreLevelOnOffDistantView00", 35) || !strncmp(mn, "Object: CoreLevelOnOffDistantView01", 35)   // (.362: Planet Core's backdrops - user 23:43)
                       || !strncmp(mn, "Object: CityLevelDistantView00", 30) || !strncmp(mn, "Object: CityLevelDistantView07", 30)   // (.362: New Donk City's - user 00:01)
                       || !strncmp(mn, "Object: WildLevelDistantView08", 30) || !strncmp(mn, "Object: WildLevelDistantView11", 30);   // (.356: the Canyon's ceiling clouds, and a small lid)   // (.357's Canyon cloud sea taken out again in .358 - it covered the lower floors)
                if (fv2 && v->hidden[e]) { v->hidden[e] = 0; g_walkFarOn[e] = 1; any = 1; } }
        if (any) { V3FillList(v); V3RequestBuild(v); } }
    SendMessageW(v->collCb, BM_SETCHECK, v->wColl ? BST_CHECKED : BST_UNCHECKED, 0); ShowWindow(v->collCb, SW_SHOW);
    ShowWindow(v->lod, SW_HIDE); ShowWindow(v->resLbl, SW_HIDE); ShowWindow(v->resSl, SW_HIDE);
    ShowWindow(v->wDetLbl, SW_HIDE); ShowWindow(v->wDetSl, SW_HIDE);            // (no full-detail square: the whole layer is loaded)
    SendMessageW(v->wHgtSl, TBM_SETPOS, TRUE, (LPARAM)(int)((v->wHeight - 1) * 2 + 0.5f)); V3WalkHgtLabel(v);
    ShowWindow(v->wHgtLbl, SW_SHOW); ShowWindow(v->wHgtSl, SW_SHOW);
    SendMessageW(v->wJmpSl, TBM_SETPOS, TRUE, (LPARAM)(int)(v->wJump * 4 - 1 + 0.5f)); V3WalkJmpLabel(v);
    ShowWindow(v->wJmpLbl, SW_SHOW); ShowWindow(v->wJmpSl, SW_SHOW);
    V3WalkSetSpeed(v, v->wSpeedMul); ShowWindow(v->wSpdLbl, SW_SHOW); ShowWindow(v->wSpdSl, SW_SHOW);
    ShowWindow(v->ovlCb, SW_HIDE); V3Layout(v);
    SetTimer(v->wnd, V3_TIMER_WALK, 15, NULL);
    V3WalkCapture(v); V3WalkInfo(v);
    InvalidateRect(v->gl, NULL, FALSE);
}
static void V3WalkStop(V3 *v) {
    if (v->walk && V3IsDkbLayer(v) && g_walkSpdOther >= 1) { v->wSpeedMul = g_walkSpdOther; g_walkSpdOther = 0; }
    if (v->walk && V3IsDkbLayer(v) && g_walkSkyOn && v->dkbSkyE >= 0 && v->dkbSkyE < VOX_MAXMAT && !v->hidden[v->dkbSkyE]) { v->hidden[v->dkbSkyE] = 1; V3FillList(v); V3RequestBuild(v); }
    g_walkSkyOn = 0;
    {   int any = 0; for (int e = 0; e < VOX_MAXMAT; e++) if (g_walkFarOn[e]) { if (v->walk && e < v->part.nmat && !v->hidden[e]) { v->hidden[e] = 1; any = 1; } g_walkFarOn[e] = 0; }
        if (any) { V3FillList(v); V3RequestBuild(v); } }
    V3WalkRelease(v); v->walk = 0; v->wStartPending = 0; KillTimer(v->wnd, V3_TIMER_WALK);
    if (v->walkCb) SendMessageW(v->walkCb, BM_SETCHECK, BST_UNCHECKED, 0);
    ShowWindow(v->wDetLbl, SW_HIDE); ShowWindow(v->wDetSl, SW_HIDE); ShowWindow(v->wHgtLbl, SW_HIDE); ShowWindow(v->wHgtSl, SW_HIDE); ShowWindow(v->wJmpLbl, SW_HIDE); ShowWindow(v->wJmpSl, SW_HIDE); ShowWindow(v->wSpdLbl, SW_HIDE); ShowWindow(v->wSpdSl, SW_HIDE); ShowWindow(v->collCb, SW_HIDE); ShowWindow(v->resLbl, SW_SHOW); ShowWindow(v->resSl, SW_SHOW); EnableWindow(v->lod, TRUE);
    V3WalkTilesFree(v); V3SnapFree(v, &v->wBack); free(v->wGrid); v->wGrid = NULL; v->wGridW = 0;
    if (v->wAreaOn) {                                        // back to the whole world
        v->wAreaOn = 0; swprintf(v->geom, 2048, L"terrainworld");
        if (v->haveMesh) V3FreeGLMesh(v);
        v->viewPending = 1; V3ReloadWorld(v);
    }
    if (!V3IsDkbLayer(v) && (v->wPreKeepName || v->wPreKgName || !v->wPreNkeep)) {   // the ticks from before walking, for the world view again
        v->nkeep = 0; for (int q = 0; q < v->wPreNkeep; q++) V3KeepSet(v, v->wPreKeepName[q], v->wPreKeepHid[q]);
        v->nkg = 0; for (int q = 0; q < v->wPreNkg; q++) V3KgSet(v, v->wPreKgName[q], v->wPreKgState[q]);
        free(v->wPreKeepName); free(v->wPreKeepHid); free(v->wPreKgName); free(v->wPreKgState);
        v->wPreKeepName = NULL; v->wPreKeepHid = NULL; v->wPreKgName = NULL; v->wPreKgState = NULL; v->wPreNkeep = v->wPreNkg = 0;
    }
    swprintf(v->status, 256, L""); V3UpdateInfo(v); V3Layout(v);
    InvalidateRect(v->gl, NULL, FALSE);
}
static void V3WalkInfo(V3 *v) {
    float half = v->wWorldW[3] * v->wWorldW[2] / 2; int in = 0;
    float g = V3WalkGround(v, v->wpos[0], v->wpos[2], &in);
    // where you are: under Show all / Hide all (like the place under the cursor in the normal view); the keys: the Controls window
    // line 1: walking / flying, collisions, the height above the ground; line 2: x / y (the feet's height) / z boxes - type
    // a place and press Enter to warp there (user .243: walking between the islands took too long)
    wchar_t c[200];
    const wchar_t *mode = !v->wColl ? L"Flying, collisions off" : v->wFly ? L"Flying, collisions on" : L"Walking, collisions on";
    if (in) swprintf(c, 200, L"%ls - %.0f above the ground", mode, v->wpos[1] - v->wEye - g);
    else swprintf(c, 200, L"%ls - no ground here", mode);
    wchar_t old[200]; GetWindowTextW(v->coord, old, 200); if (wcscmp(old, c)) SetWindowTextW(v->coord, c);
    float val[3] = { v->wpos[0] - half, v->wpos[1] - v->wEye, v->wpos[2] - half };
    HWND foc = GetFocus();
    for (int k = 0; k < 3; k++) if (v->wEd[k] && foc != v->wEd[k]) {      // (not while you're typing in it)
        wchar_t t[40], o2[40]; swprintf(t, 40, L"%.0f", val[k]); GetWindowTextW(v->wEd[k], o2, 40); if (wcscmp(o2, t)) SetWindowTextW(v->wEd[k], t);
    }
    const wchar_t *st = v->loading ? L"Loading the full detail around you..." : L"";
    if (wcscmp(v->status, st)) { swprintf(v->status, 256, L"%ls", st); V3UpdateInfo(v); }
}
static void V3WalkCheckArea(V3 *v) {
    if (V3IsDkbLayer(v)) {                                 // DKB layers: all loaded already - no tiles to wait for
        if (v->wLift) { v->wLift = 0; v->wLiftKeep = 0; v->wVy = 0; v->wOnGround = 0; }
        return;
    }
    V3WalkPump(v);
}
// the warp: x / y / z from the three boxes (y = the feet's height, as shown); no safeguards (inside a hill: collisions off
// and walk out). Collisions on: wait in the air until the ground there has loaded, as when walking starts.
static void V3WalkWarp(V3 *v) {
    if (!v->walk) return;
    float half = v->wWorldW[3] * v->wWorldW[2] / 2, val[3];
    for (int k = 0; k < 3; k++) {
        wchar_t t[64]; GetWindowTextW(v->wEd[k], t, 64); wchar_t *e = NULL; double d = wcstod(t, &e);
        if (e == t) { MessageBeep(MB_ICONWARNING); SetFocus(v->wEd[k]); return; }     // (not a number)
        val[k] = (float)d;
    }
    v->wpos[0] = val[0] + half; v->wpos[1] = val[1] + v->wEye; v->wpos[2] = val[2] + half;
    v->wVy = 0; if (v->wColl) { v->wLift = 1; v->wLiftKeep = 0; }
    V3WalkCheckArea(v); V3WalkInfo(v); InvalidateRect(v->gl, NULL, FALSE);
    SetFocus(v->gl);
}
static LRESULT CALLBACK V3WarpEdSub(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
    (void)id; V3 *v = (V3 *)ref;
    if (msg == WM_KEYDOWN && wp == VK_RETURN) { V3WalkWarp(v); return 0; }
    if (msg == WM_CHAR && (wp == '\r' || wp == '\n')) return 0;           // (no beep)
    if (msg == WM_KEYDOWN && wp == VK_TAB) {                                // Tab: the next box
        int k = 0; while (k < 3 && v->wEd[k] != h) k++;
        HWND nx = v->wEd[(k + (GetKeyState(VK_SHIFT) < 0 ? 2 : 1)) % 3]; SetFocus(nx); SendMessageW(nx, EM_SETSEL, 0, -1); return 0;
    }
    return DefSubclassProc(h, msg, wp, lp);
}
// ---- collisions (stage 4): the body is an upright capsule (feet .. head, radius) in the tiles' solid triangles, on their ground
static void V3ColVisit(V3 *v, float x, float z, float rad, void (*fn)(void *, const float *), void *ctx) {
    for (int t = 0; t < 6; t++) {
        struct V3Tile *T = &v->wTile[t]; if (!(T->s.ok || T->colOnly) || !T->cIdx || !T->cStart) continue;
        int ax = (int)floorf((x - rad - T->cx0) / T->ccs), bx = (int)floorf((x + rad - T->cx0) / T->ccs);
        int az = (int)floorf((z - rad - T->cz0) / T->ccs), bz = (int)floorf((z + rad - T->cz0) / T->ccs);
        if (bx < 0 || bz < 0 || ax >= T->cw || az >= T->chh) continue;
        if (ax < 0) ax = 0; if (az < 0) az = 0; if (bx >= T->cw) bx = T->cw - 1; if (bz >= T->chh) bz = T->chh - 1;
        for (int zz = az; zz <= bz; zz++) for (int xx = ax; xx <= bx; xx++) {
            size_t ci = (size_t)zz * T->cw + xx;
            for (int k = T->cStart[ci]; k < T->cStart[ci + 1]; k++) fn(ctx, T->ct + (size_t)T->cIdx[k] * 9);
        }
    }
}
static void V3TriNormal(const float *c, float n[3]) {
    float e1[3] = { c[3] - c[0], c[4] - c[1], c[5] - c[2] }, e2[3] = { c[6] - c[0], c[7] - c[1], c[8] - c[2] };
    n[0] = e1[1] * e2[2] - e1[2] * e2[1]; n[1] = e1[2] * e2[0] - e1[0] * e2[2]; n[2] = e1[0] * e2[1] - e1[1] * e2[0];
    float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l > 1e-12f && isfinite(l)) { n[0] /= l; n[1] /= l; n[2] /= l; } else n[0] = n[1] = n[2] = 0;   // (0: a flat sliver - ignored)
}
// the height of a triangle above / below (x, z), if (x, z) is inside it seen from above
static int V3TriYAt(const float *c, float x, float z, float *y) {
    float d = (c[5] - c[8]) * (c[0] - c[6]) + (c[6] - c[3]) * (c[2] - c[8]); if (fabsf(d) < 1e-12f) return 0;
    float l1 = ((c[5] - c[8]) * (x - c[6]) + (c[6] - c[3]) * (z - c[8])) / d, l2 = ((c[8] - c[2]) * (x - c[6]) + (c[0] - c[6]) * (z - c[8])) / d, l3 = 1 - l1 - l2;
    if (l1 < -1e-4f || l2 < -1e-4f || l3 < -1e-4f) return 0;
    *y = l1 * c[1] + l2 * c[4] + l3 * c[7]; return 1;
}
struct V3ColQ { float x, z, lim, best; };
static void V3ColFloorFn(void *ctx, const float *c) {      // highest floor not above lim
    struct V3ColQ *q = (struct V3ColQ *)ctx; float n[3], y; V3TriNormal(c, n);
    if (fabsf(n[1]) < 0.35f || !V3TriYAt(c, q->x, q->z, &y)) return;
    if (y <= q->lim && y > q->best) q->best = y;
}
static void V3ColCeilFn(void *ctx, const float *c) {       // lowest ceiling not below lim
    struct V3ColQ *q = (struct V3ColQ *)ctx; float n[3], y; V3TriNormal(c, n);
    if (fabsf(n[1]) < 0.2f || !V3TriYAt(c, q->x, q->z, &y)) return;
    if (y >= q->lim && y < q->best) q->best = y;
}
// what you stand on at (x, z): the ground, or a solid surface no higher than lim (your knee: steps up, not onto walls)
static float V3ColGround(V3 *v, float x, float z, float lim) {
    int in = 0; float g = V3IsDkbLayer(v) ? 0 : V3WalkGround(v, x, z, &in);
    struct V3ColQ q = { x, z, lim, in ? g : -1e30f };
    V3ColVisit(v, x, z, 0, V3ColFloorFn, &q);
    return q.best;
}
static float V3ColCeil(V3 *v, float x, float z, float lim) { struct V3ColQ q = { x, z, lim, 1e30f }; V3ColVisit(v, x, z, 0, V3ColCeilFn, &q); return q.best; }
// the point of triangle c nearest p (Ericson, Real-Time Collision Detection 5.1.5)
static void V3TriClosest(const float *p, const float *c, float o[3]) {
    const float *a = c, *b = c + 3, *cc = c + 6; float ab[3], ac[3], ap[3], bp[3], cp[3];
    for (int i = 0; i < 3; i++) { ab[i] = b[i] - a[i]; ac[i] = cc[i] - a[i]; ap[i] = p[i] - a[i]; bp[i] = p[i] - b[i]; cp[i] = p[i] - cc[i]; }
    #define DOT(u, w) ((u)[0] * (w)[0] + (u)[1] * (w)[1] + (u)[2] * (w)[2])
    float d1 = DOT(ab, ap), d2 = DOT(ac, ap); if (d1 <= 0 && d2 <= 0) { memcpy(o, a, 12); return; }
    float d3 = DOT(ab, bp), d4 = DOT(ac, bp); if (d3 >= 0 && d4 <= d3) { memcpy(o, b, 12); return; }
    float vc = d1 * d4 - d3 * d2; if (vc <= 0 && d1 >= 0 && d3 <= 0) { float t = d1 / (d1 - d3); for (int i = 0; i < 3; i++) o[i] = a[i] + t * ab[i]; return; }
    float d5 = DOT(ab, cp), d6 = DOT(ac, cp); if (d6 >= 0 && d5 <= d6) { memcpy(o, cc, 12); return; }
    float vb = d5 * d2 - d1 * d6; if (vb <= 0 && d2 >= 0 && d6 <= 0) { float t = d2 / (d2 - d6); for (int i = 0; i < 3; i++) o[i] = a[i] + t * ac[i]; return; }
    float va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { float t = (d4 - d3) / ((d4 - d3) + (d5 - d6)); for (int i = 0; i < 3; i++) o[i] = b[i] + t * (cc[i] - b[i]); return; }
    #undef DOT
    float den = 1 / (va + vb + vc), vv = vb * den, ww = vc * den; for (int i = 0; i < 3; i++) o[i] = a[i] + ab[i] * vv + ac[i] * ww;
}
struct V3ColPush { float c[3], r; int hit; };
static void V3ColPushFn(void *ctx, const float *t) {       // a ball against walls: pushed out sideways (floors / ceilings: see above)
    struct V3ColPush *q = (struct V3ColPush *)ctx; float n[3]; V3TriNormal(t, n);
    if (fabsf(n[1]) >= 0.7f || (n[0] == 0 && n[1] == 0 && n[2] == 0)) return;
    float o[3]; V3TriClosest(q->c, t, o);
    float dx = q->c[0] - o[0], dy = q->c[1] - o[1], dz = q->c[2] - o[2], d = sqrtf(dx * dx + dy * dy + dz * dz);
    if (!(d < q->r)) return;                                   // (also a NaN distance)
    float hx = dx, hz = dz, hl = sqrtf(hx * hx + hz * hz);
    if (hl < 1e-5f) { hx = n[0]; hz = n[2]; hl = sqrtf(hx * hx + hz * hz); if (hl < 1e-5f) return; }
    float push = q->r - d; if (d < 1e-5f) push = q->r;
    q->c[0] += hx / hl * push; q->c[2] += hz / hl * push; q->hit = 1;
}
// a step with collisions on: sideways move (sliding along walls), then up / down (gravity or flying, the ground, ceilings)
static void V3WalkPhys(V3 *v, float f, float r, float u, int sprint, float dt, float sa, float ca) {
    float sc = v->wMetre > 0 ? v->wMetre : 1, H = v->wHeight > 0 ? v->wHeight : 3;
    float rad = H * 0.17f, step = H * 0.25f, bodyH = H + H * 0.1f;          // (a bit of room over the eyes and round you: no seeing into walls / roofs)
    float grav = 60.0f * sc * v->wSpeedMul, jumpV = sqrtf(2 * grav * H * (v->wJump > 0 ? v->wJump : 0.75f));   // gravity x the wheel speed; the jump: the slider's share of your height
    float spd = (v->wFly ? 10.9f : 4.3f) * sc * v->wSpeedMul * (sprint ? (v->wFly ? 2.0f : 1.3f) : 1.0f);   // Minecraft: walk 4.3, fly 10.9 blocks a second
    float mx = (sa * f + ca * r) * spd * dt, mz = (-ca * f + sa * r) * spd * dt;
    float feet = v->wpos[1] - v->wEye, x = v->wpos[0], z = v->wpos[2];
    int ns = (int)ceilf(sqrtf(mx * mx + mz * mz) / (rad * 0.5f)); if (ns < 1) ns = 1; if (ns > 64) ns = 64;
    float sub = sqrtf(mx * mx + mz * mz) / ns;
    for (int i = 0; i < ns; i++) {
        x += mx / ns; z += mz / ns;
        if (!v->wFly && v->wOnGround) {                    // walking up a slope (any speed): onto the floor ahead if it's within reach
            float g2 = V3ColGround(v, x, z, feet + step + sub * 2.5f);   // (up to ~68 degrees)
            if (g2 > feet) feet = g2;
        }
        for (int it = 0; it < 2; it++) {
            float ys[3] = { feet + step + rad, feet + bodyH * 0.55f, feet + bodyH - rad };
            for (int k = 0; k < 3; k++) {
                if (k && ys[k] <= ys[0]) continue;
                struct V3ColPush q = { { x, ys[k], z }, rad, 0 };
                V3ColVisit(v, x, z, rad, V3ColPushFn, &q);
                x = q.c[0]; z = q.c[2];
            }
        }
    }
    float dy;
    if (v->wFly) { dy = u * spd * dt; v->wVy = 0; }
    else {
        if (u > 0 && v->wOnGround) v->wVy = jumpV;                        // jump (held: jumps again on landing)
        v->wVy -= grav * dt; if (v->wVy < -120.0f * sc * v->wSpeedMul) v->wVy = -120.0f * sc * v->wSpeedMul;
        dy = v->wVy * dt;
    }
    float nf = feet + dy;
    if (dy > 0) {                                                          // a ceiling over your head
        float c = V3ColCeil(v, x, z, feet + bodyH - 0.001f);
        if (nf + bodyH > c) { nf = c - bodyH - 0.001f; if (nf < feet) nf = feet; v->wVy = 0; }
    }
    float gr = V3ColGround(v, x, z, (nf > feet ? nf : feet) + step);
    int was = v->wOnGround;
    if (nf <= gr) {
        nf = gr; v->wOnGround = 1; if (!v->wFly) v->wVy = 0;
        if (v->wFly && u < 0) v->wFly = 0;                                 // flying down onto the ground: landed (as in Minecraft)
    } else if (!v->wFly && was && v->wVy <= 0 && nf - gr <= step) { nf = gr; v->wVy = 0; v->wOnGround = 1; }   // down a step
    else v->wOnGround = 0;
    if (!isfinite(x) || !isfinite(z) || !isfinite(nf)) { v->wVy = 0; return; }   // (never move to a NaN place: stay put)
    v->wpos[0] = x; v->wpos[2] = z; v->wpos[1] = nf + v->wEye;
}
// collisions on / off (C or the tick box); remembered in the program's .ini ([3d] walk_collide)
static void V3WalkSetColl(V3 *v, int on) {
    v->wColl = on ? 1 : 0;
    wchar_t ini[1024]; V3WalkIni(ini, 1024); WritePrivateProfileStringW(L"3d", L"walk_collide", on ? L"1" : L"0", ini);
    if (v->collCb) SendMessageW(v->collCb, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
    v->wVy = 0; v->wOnGround = 0;
    if (on) {                                             // turned on in the air: keep flying (double-tap Space to drop)
        int in = 0; float g = V3WalkGround(v, v->wpos[0], v->wpos[2], &in);
        v->wFly = in && v->wpos[1] - v->wEye - g > v->wHeight * 0.25f + 0.01f;
    }
    V3WalkInfo(v);
}
// one step of movement (the timer, about 60 a second): keys held now, scaled by the time since the last step
static void V3WalkStep(V3 *v) {
    DWORD now = GetTickCount(); float dt = (now - v->wLastT) / 1000.0f; v->wLastT = now;
    if (dt > 0.1f) dt = 0.1f;
    if (!v->wCap || GetForegroundWindow() != v->wnd) return;
    #define KD(k) (GetAsyncKeyState(k) & 0x8000)
    float f = 0, r = 0, u = 0;
    if (KD('W')) f += 1; if (KD('S')) f -= 1; if (KD('D')) r += 1; if (KD('A')) r -= 1;
    if (KD(VK_SPACE)) u += 1; if (KD(VK_SHIFT)) u -= 1;
    float speed = 10.9f * v->wMetre * v->wSpeedMul * (KD(VK_CONTROL) ? 2.0f : 1.0f);   // Minecraft creative flight: ~11 blocks a second
    int sprint = KD(VK_CONTROL) ? 1 : 0;
    #undef KD
    if (v->wColl && v->wLift) { V3WalkCheckArea(v); return; }   // (starting: wait in the air until the ground around you has loaded)
    if (v->wColl) {                                       // collisions: gravity etc. every step, keys or not
        float a = v->wyaw * 3.14159265f / 180, p0 = v->wpos[0], p1 = v->wpos[1], p2 = v->wpos[2];
        float l = sqrtf(f * f + r * r); if (l > 1) { f /= l; r /= l; }
        V3WalkPhys(v, f, r, u, sprint, dt, sinf(a), cosf(a));
        if (V3IsDkbLayer(v) && v->wpos[1] < v->dkbFieldLo[1] - 200) {   // DKB: fell out of the layer - back to the start, 20 m up
            v->wpos[0] = v->dkbHaveStart ? v->dkbStart[0] : (v->dkbFieldLo[0] + v->dkbFieldHi[0]) / 2;
            v->wpos[2] = v->dkbHaveStart ? v->dkbStart[2] : (v->dkbFieldLo[2] + v->dkbFieldHi[2]) / 2;
            v->wpos[1] = (v->dkbHaveStart ? v->dkbStart[1] : v->dkbFieldHi[1]) + v->wEye + 20; v->wVy = 0; v->wOnGround = 0;
        }
        float ox = v->wGox, oz = v->wGoz, ext = v->wGst * (v->wGridW - 1);
        if (v->wGridW > 1) {
            if (v->wpos[0] < ox) v->wpos[0] = ox; if (v->wpos[0] > ox + ext) v->wpos[0] = ox + ext;
            if (v->wpos[2] < oz) v->wpos[2] = oz; if (v->wpos[2] > oz + ext) v->wpos[2] = oz + ext;
        }
        V3WalkCheckArea(v);
        if (p0 != v->wpos[0] || p1 != v->wpos[1] || p2 != v->wpos[2]) { V3WalkInfo(v); InvalidateRect(v->gl, NULL, FALSE); }
        return;
    }
    if (!f && !r && !u) { V3WalkCheckArea(v); return; }
    float l = sqrtf(f * f + r * r); if (l > 1) { f /= l; r /= l; }
    float a = v->wyaw * 3.14159265f / 180, sa = sinf(a), ca = cosf(a);
    v->wpos[0] += (sa * f + ca * r) * speed * dt;
    v->wpos[2] += (-ca * f + sa * r) * speed * dt;
    v->wpos[1] += u * speed * dt;
    // collisions off: free flight - through the ground, under the world and out past its 16000 x 16000 square (user,
    // .242: to look at the islands drawn under their entrances); the tiles loaded stay the nearest ones inside the world
    V3WalkCheckArea(v);
    V3WalkInfo(v);
    InvalidateRect(v->gl, NULL, FALSE);
}
static void V3Render(V3 *v) {
    if (!v->rc) return;
    wglMakeCurrent(v->dc, v->rc);
    RECT rc; GetClientRect(v->gl, &rc);
    int w = rc.right > 0 ? rc.right : 1, h = rc.bottom > 0 ? rc.bottom : 1;
    glViewport(0, 0, w, h);
    if (v->walk && !V3IsDkbLayer(v)) glClearColor(0.58f, 0.76f, 0.95f, 1); else glClearColor(0.13f, 0.14f, 0.16f, 1);   // walking the MKW world: a sky (our choice; DKB layers: the game's sky model instead)
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (v->walk && (v->haveMesh || v->wBack.ok)) {   // first person: perspective from the eye, the world the right way up
        float wfar = (v->wRadius > 0 ? v->wRadius : v->radius) * 2.5f + 10;     // (the whole world's size: the haze)
        float nearp = V3WalkNear(v), farp = kWalkDet[v->wDet] * (v->wWorldW[2] > 0 ? v->wWorldW[2] : 250) * 3 + 500;   // the tiles' range (fine depth steps)
        if (!v->wAreaOn) farp = wfar;
        if (V3IsDkbLayer(v) && v->dkbSkyR > 0 && v->dkbSkyE >= 0 && v->dkbSkyE < VOX_MAXMAT && !v->hidden[v->dkbSkyE]) {   // DKB: the sky's far side
            float dx = v->wpos[0] - v->dkbSkyC[0], dy = v->wpos[1] - v->dkbSkyC[1], dz = v->wpos[2] - v->dkbSkyC[2];
            float g = sqrtf(dx * dx + dy * dy + dz * dz) + v->dkbSkyR * 1.05f + 10; if (g > farp) farp = g;
        }
        /* (.362) and the backdrops (the "DistantView" entries, while ticked): the Feast has no sky - its rock-salt dome,
           MeltLevelOnOffDistantView01, 4.6 km round, is its sky - and the walk's far limit (the layer's size) cut through the
           dome: a grey patch, the empty background, following the view (user 23:27). Their farthest point from 0,0,0, once */
        if (V3IsDkbLayer(v)) {
            if (v->dkbFarR == 0) { float R2 = 0; static unsigned char isFar[VOX_MAXMAT];
                for (int e = 0; e < v->part.nmat && e < VOX_MAXMAT; e++) isFar[e] = strstr(v->part.matName[e], "DistantView") != NULL;
                if (v->part.tvm) for (size_t q = 0; q < v->part.ntv; q++) { unsigned e = v->part.tvm[q]; if (e >= VOX_MAXMAT || !isFar[e]) continue;
                    const float *x = v->part.tv + q * 3; float r = x[0] * x[0] + x[1] * x[1] + x[2] * x[2]; if (r > R2) R2 = r; }
                v->dkbFarR = R2 > 0 ? sqrtf(R2) : -1; }
            if (v->dkbFarR > 0) { float g = sqrtf(v->wpos[0] * v->wpos[0] + v->wpos[1] * v->wpos[1] + v->wpos[2] * v->wpos[2]) + v->dkbFarR * 1.05f + 10; if (g > farp) farp = g; }
        }
        if (nearp < 0.02f) nearp = 0.02f;
        float fy = nearp * 0.62f, fx = fy * w / h;          // ~64 degree vertical field of view (a game's view)
        glMatrixMode(GL_PROJECTION); glLoadIdentity(); glFrustum(-fx, fx, -fy, fy, nearp, farp);
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        GLfloat amb[4] = { 0.42f, 0.42f, 0.45f, 1 }, dif[4] = { 0.72f, 0.72f, 0.68f, 1 };
        glLightfv(GL_LIGHT0, GL_AMBIENT, amb); glLightfv(GL_LIGHT0, GL_DIFFUSE, dif);
        glRotatef(v->wpitch, 1, 0, 0); glRotatef(v->wyaw, 0, 1, 0);
        GLfloat sun[4] = { 0.35f, 0.85f, 0.4f, 0 }; glLightfv(GL_LIGHT0, GL_POSITION, sun);   // fixed in the world: a sun
        glTranslatef(-(v->wpos[0] - v->drawCentre[0]), -(v->wpos[1] - v->drawCentre[1]), -(v->wpos[2] - v->drawCentre[2]));
        GLfloat fc[4] = { 0.58f, 0.76f, 0.95f, 1 };          // distance haze into the sky colour
        glFogi(GL_FOG_MODE, GL_LINEAR); glFogfv(GL_FOG_COLOR, fc); glFogf(GL_FOG_START, wfar * 0.25f); glFogf(GL_FOG_END, wfar * 0.9f); if (V3IsDkbLayer(v)) glDisable(GL_FOG); else glEnable(GL_FOG);   // (DKB layers: no blue haze - it hid the sky)
        glClear(GL_STENCIL_BUFFER_BIT);                        // the detailed square marks its pixels (1); the backdrop fills the rest
        glEnable(GL_STENCIL_TEST); glStencilFunc(GL_ALWAYS, 1, 0xFF); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        if (!v->haveMesh) { glDisable(GL_STENCIL_TEST); V3WalkDrawSnaps(v); }
    } else if (v->haveMesh) {
        glDisable(GL_FOG);
        float nearp = V3OrbitNear(v), farp = V3OrbitFar(v);
        float fy = nearp * 0.45f, fx = fy * w / h;          // ~48 degree vertical field of view
        glMatrixMode(GL_PROJECTION); glLoadIdentity();
        if (v->tileOn) glOrtho(v->tileF[0], v->tileF[1], v->tileF[2], v->tileF[3], v->tileF[4], v->tileF[5]);   // (PNG (all): one tile, flat - .252: by perspective, zooming in shrank the model)
        else glFrustum(-fx, fx, -fy, fy, nearp, farp);
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        GLfloat lp[4] = { 0.35f, 0.7f, 0.6f, 0 }, amb[4] = { 0.38f, 0.38f, 0.40f, 1 }, dif[4] = { 0.75f, 0.75f, 0.72f, 1 };
        glLightfv(GL_LIGHT0, GL_POSITION, lp);                 // fixed to the camera
        glLightfv(GL_LIGHT0, GL_AMBIENT, amb); glLightfv(GL_LIGHT0, GL_DIFFUSE, dif);
        glTranslatef(v->panx, v->pany, -v->dist);
        glRotatef(v->pitch, 1, 0, 0);
        glRotatef(v->yaw, 0, 1, 0);
    }
    if (v->haveMesh) {
        glEnable(GL_DEPTH_TEST); glEnable(GL_LIGHTING); glEnable(GL_LIGHT0);
        glEnable(GL_COLOR_MATERIAL); glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
        glEnable(GL_NORMALIZE); glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, 1);
        glShadeModel(GL_SMOOTH); glDisable(GL_CULL_FACE);
        if (v->cutPos < 1000) {
            double y = v->bmin[1] + (v->bmax[1] - v->bmin[1]) * v->cutPos / 1000.0;
            GLdouble eq[4] = { 0, -1, 0, y };
            glClipPlane(GL_CLIP_PLANE0, eq); glEnable(GL_CLIP_PLANE0);
        } else glDisable(GL_CLIP_PLANE0);
        glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_NORMAL_ARRAY); glEnableClientState(GL_COLOR_ARRAY);
        const char *base = NULL;
        if (v->useVbo) { v->glBindBuffer_(GL_ARRAY_BUFFER_, v->vbo[0]); v->glBindBuffer_(GL_ELEMENT_ARRAY_BUFFER_, v->vbo[1]); }
        else base = (const char *)v->cpuVert;
        int st = v->stride ? v->stride : 20;
        glVertexPointer(3, GL_FLOAT, st, base);
        glNormalPointer(GL_BYTE, st, base + 12);
        glColorPointer(3, GL_UNSIGNED_BYTE, st, base + 16);
        int anyCtl = 0; if (v->animSel > 0) for (int m = 0; m < VOX_MAXMAT; m++) if (v->visCtl[m]) { anyCtl = 1; break; }
        float fxFrame = 0;
        if (v->fxOn) { int len = v->fx.frames > 1 ? v->fx.frames : 1; fxFrame = fmodf((GetTickCount() - v->fxT0) * 60 / 1000.0f, (float)len); }
        int colours = v->origSaved || v->fxOn;
        if (st == 28 && v->nruns && (v->terrTex || v->nmtex)) {           // MKW terrain: colour map x ground detail texture (x2, so the average stays)
            glTexCoordPointer(2, GL_FLOAT, st, base + 20);
            glEnableClientState(GL_COLOR_ARRAY);
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, 0x8570 /*GL_COMBINE*/);
            glTexEnvi(GL_TEXTURE_ENV, 0x8571 /*COMBINE_RGB*/, GL_MODULATE);
            glTexEnvi(GL_TEXTURE_ENV, 0x8580 /*SOURCE0_RGB*/, GL_TEXTURE); glTexEnvi(GL_TEXTURE_ENV, 0x8581 /*SOURCE1_RGB*/, 0x8577 /*PRIMARY_COLOR*/);
            glTexEnvf(GL_TEXTURE_ENV, 0x8573 /*RGB_SCALE*/, 2.0f);
            for (int r = 0; r < v->nruns; r++) {
                int rm = v->runs[r].mat;
                if (rm >= VOX_MAXMAT) {                         // placed scenery: its own texture, plain (lit colour x texture)
                    int sl = rm - VOX_MAXMAT, k = sl < v->nmtex ? v->mtexTex[sl] : -1;
                    GLuint id = k >= 0 ? v->tex[k].id : 0;
                    glMatrixMode(GL_TEXTURE); glLoadIdentity(); glMatrixMode(GL_MODELVIEW);
                    if (id) {
                        glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, id);
                        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
                        if (v->tex[k].alpha) { glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER, 0.4f); } else glDisable(GL_ALPHA_TEST);
                        if (V3IsFallTex(v, sl)) V3FallScroll(v);      // waterfalls: the texture slides down
                    } else { glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisable(GL_TEXTURE_2D); glDisable(GL_ALPHA_TEST); }
                    const uint32_t *ip2 = v->useVbo ? NULL : v->cpuIdx;
                    if (V3IsFallTex(v, sl) || V3IsHazeTex(v, sl)) { glDisable(GL_ALPHA_TEST); continue; }   // waterfalls, haze: blended, after the water (below)
                    int glow = id && sl < v->nmtex && strstr(v->mtexName[sl], "Lava");    // lava glows: not shaded
                    int sky = id && sl < v->nmtex && v->mtexBig && v->mtexBig[sl] == 2;       // DKB sky: unlit, inside only
                    if (glow || sky) glDisable(GL_LIGHTING);
                    if (sky) { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW); }
                    glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, v->useVbo ? (const void *)((size_t)v->runs[r].first * 4) : (const void *)(ip2 + v->runs[r].first));
                    if (sky) glDisable(GL_CULL_FACE);
                    if (glow || sky) glEnable(GL_LIGHTING);
                    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, 0x8570);
                    glDisable(GL_ALPHA_TEST);
                    continue;
                }
                if (rm < VOX_MAXMAT && v->waterBlend[rm]) continue;           // water: see-through, drawn after everything else
                int k = rm < VOX_MAXMAT ? v->partTex[rm] : -1;
                GLuint id = k >= 0 ? v->tex[k].id : 0;
                if (id) {
                    glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, id);
                    int gm = rm < VOX_MAXMAT ? v->part.terrMat[rm] : -1; float sc = gm >= 0 ? VoxTeraUVScale((unsigned)gm) : 1;
                    glMatrixMode(GL_TEXTURE); glLoadIdentity(); glScalef(sc, sc, 1); glMatrixMode(GL_MODELVIEW);
                } else { glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisable(GL_TEXTURE_2D); }
                const uint32_t *ip = v->useVbo ? NULL : v->cpuIdx;
                glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, v->useVbo ? (const void *)((size_t)v->runs[r].first * 4) : (const void *)(ip + v->runs[r].first));
            }
            glMatrixMode(GL_TEXTURE); glLoadIdentity(); glMatrixMode(GL_MODELVIEW);
            // water last: colour x ripple texture (x2), blended by the texture's alpha, not hiding what's under it
            glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
            for (int r = 0; r < v->nruns; r++) {
                int rm = v->runs[r].mat; if (rm >= VOX_MAXMAT || !v->waterBlend[rm]) continue;
                if (v->waterBlend[rm] == 4) {                  // DKB waterfalls: pale blue water, 55% solid, unlit (ours)
                    glDisableClientState(GL_COLOR_ARRAY); glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisable(GL_TEXTURE_2D); glDisable(GL_LIGHTING);
                    const uint32_t *ip = v->useVbo ? NULL : v->cpuIdx;
                    glColor4ub(150, 205, 235, 140);
                    glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, v->useVbo ? (const void *)((size_t)v->runs[r].first * 4) : (const void *)(ip + v->runs[r].first));
                    glEnable(GL_LIGHTING); glEnableClientState(GL_COLOR_ARRAY);
                    continue;
                }
                if (v->waterBlend[rm] == 5) {                  // DKB sea: its material's base colour (deep blue), 80% solid, unlit
                    glDisableClientState(GL_COLOR_ARRAY); glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisable(GL_TEXTURE_2D); glDisable(GL_LIGHTING);
                    const uint32_t *ip = v->useVbo ? NULL : v->cpuIdx; unsigned char c5[3]; VoxMatColour(&v->part, rm, c5);
                    glColor4ub(c5[0], c5[1], c5[2], 205);
                    glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, v->useVbo ? (const void *)((size_t)v->runs[r].first * 4) : (const void *)(ip + v->runs[r].first));
                    glEnable(GL_LIGHTING); glEnableClientState(GL_COLOR_ARRAY);
                    continue;
                }
                if (v->waterBlend[rm] == 3) {                  // DKB puddles: the game's Mt_Puddle00 lets 75% through (transparent_color
                    // 0.75) over a near-black base colour (basecolor_const 0.05): a faint dark film, unlit, depth kept
                    glDisableClientState(GL_COLOR_ARRAY); glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisable(GL_TEXTURE_2D); glDisable(GL_LIGHTING);
                    const uint32_t *ip = v->useVbo ? NULL : v->cpuIdx;
                    glColor4ub(13, 13, 10, 64);
                    glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, v->useVbo ? (const void *)((size_t)v->runs[r].first * 4) : (const void *)(ip + v->runs[r].first));
                    glEnable(GL_LIGHTING); glEnableClientState(GL_COLOR_ARRAY);
                    continue;
                }
                if (v->waterBlend[rm] == 2) {                  // invisible areas: their list colour, mostly see-through
                    int am = V3AreaModeOfMat(v, rm);
                    if (am == 2) continue;                      // (only its lines on the ground: drawn below)
                    unsigned char c[3]; VoxMatColour(&v->part, rm, c);
                    glDisableClientState(GL_COLOR_ARRAY); glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisable(GL_TEXTURE_2D);
                    const uint32_t *ip = v->useVbo ? NULL : v->cpuIdx;
                    const void *at = v->useVbo ? (const void *)((size_t)v->runs[r].first * 4) : (const void *)(ip + v->runs[r].first);
                    if (am == 1) {                              // solid: lit, in its list colour, hiding what's behind it
                        glDisable(GL_BLEND); glDepthMask(GL_TRUE);
                        glColor4ub(c[0], c[1], c[2], 255); glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, at);
                        glEnable(GL_BLEND); glDepthMask(GL_FALSE);
                        glEnableClientState(GL_COLOR_ARRAY);
                        continue;
                    }
                    glDisable(GL_LIGHTING);
                    glColor4ub(c[0], c[1], c[2], 95); glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, at);       // see-through sides
                    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE); glLineWidth(1.5f);                                                     // and their edges, stronger
                    glColor4ub(c[0], c[1], c[2], 200); glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, at);
                    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL); glLineWidth(1); glEnable(GL_LIGHTING);
                    glEnableClientState(GL_COLOR_ARRAY);
                    continue;
                }
                int k = v->partTex[rm]; GLuint id = k >= 0 ? v->tex[k].id : 0; if (!id) continue;
                glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, id);
                const uint32_t *ip = v->useVbo ? NULL : v->cpuIdx;
                int wsh = V3WaterBegin(v, V3WaterType(v->part.matName[rm]), base, st);   // the water shader (or the old way)
                glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, v->useVbo ? (const void *)((size_t)v->runs[r].first * 4) : (const void *)(ip + v->runs[r].first));
                if (wsh) V3WaterEnd(base, st);
            }
            // waterfalls (the tinted waterfall texture, see-through, sliding down): blended like the water
            glTexEnvf(GL_TEXTURE_ENV, 0x8573, 1.0f); glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE); glDisable(GL_ALPHA_TEST);
            for (int r = 0; r < v->nruns; r++) {
                int rm = v->runs[r].mat; if (rm < VOX_MAXMAT) continue;
                int sl = rm - VOX_MAXMAT; if (!V3IsFallTex(v, sl)) continue;
                int k = v->mtexTex[sl]; GLuint id = k >= 0 ? v->tex[k].id : 0; if (!id) continue;
                glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, id);
                V3FallScroll(v);
                const uint32_t *ip = v->useVbo ? NULL : v->cpuIdx;
                glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, v->useVbo ? (const void *)((size_t)v->runs[r].first * 4) : (const void *)(ip + v->runs[r].first));
            }
            // haze (DKB's discs over a layer's hole): their colour, see-through, unlit; depth written only where the
            // material's render info says so (Mt_Sky00 yes, Mt_Sky01 no)
            glMatrixMode(GL_TEXTURE); glLoadIdentity(); glMatrixMode(GL_MODELVIEW);
            for (int r = 0; r < v->nruns; r++) {
                int rm = v->runs[r].mat; if (rm < VOX_MAXMAT) continue;
                int sl = rm - VOX_MAXMAT; if (!V3IsHazeTex(v, sl)) continue;
                int k = v->mtexTex[sl]; GLuint id = k >= 0 ? v->tex[k].id : 0; if (!id) continue;
                const char *hw = strrchr(v->mtexName[sl], '^');
                glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, id); glDisable(GL_LIGHTING);
                glDepthMask(hw && hw[1] == 'w' ? GL_TRUE : GL_FALSE);
                const uint32_t *ip = v->useVbo ? NULL : v->cpuIdx;
                glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, v->useVbo ? (const void *)((size_t)v->runs[r].first * 4) : (const void *)(ip + v->runs[r].first));
                glDepthMask(GL_FALSE); glEnable(GL_LIGHTING);
            }
            glMatrixMode(GL_TEXTURE); glLoadIdentity(); glMatrixMode(GL_MODELVIEW);
            glDisable(GL_BLEND); glDepthMask(GL_TRUE);
            glTexEnvf(GL_TEXTURE_ENV, 0x8573, 1.0f); glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
            glDisable(GL_TEXTURE_2D); glDisableClientState(GL_TEXTURE_COORD_ARRAY); glBindTexture(GL_TEXTURE_2D, 0);
        } else
        if (st == 28 && v->nruns && v->showTex && v->texFound) {
            glTexCoordPointer(2, GL_FLOAT, st, base + 20);
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
            glAlphaFunc(GL_GREATER, 0.4f);
            for (int r = 0; r < v->nruns; r++) {
                int rm = v->runs[r].mat;
                if (rm < VOX_MAXMAT && v->animSel > 0 && v->visCtl[rm] && !v->visOn[rm]) continue;   // hidden by a visibility clip
                if (rm < VOX_MAXMAT && v->animSel <= 0 && v->part.isModel && V3ExprHid(v, rm)) continue;   // (bind pose: one expression - the open eyes)
                int k = rm < VOX_MAXMAT ? v->partTex[rm] : -1;
                GLuint id = k >= 0 ? v->tex[k].id : 0;
                float tint[3] = { 1, 1, 1 }, em[4] = { 0, 0, 0, 1 };
                if (colours) V3PartColour(v, rm, fxFrame, tint, em);
                glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, em);
                if (id) {
                    glDisableClientState(GL_COLOR_ARRAY); glColor3f(tint[0], tint[1], tint[2]);
                    glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, id);
                    if (v->tex[k].alpha) glEnable(GL_ALPHA_TEST); else glDisable(GL_ALPHA_TEST);
                } else {
                    glEnableClientState(GL_COLOR_ARRAY); glDisableClientState(GL_TEXTURE_COORD_ARRAY);
                    glDisable(GL_TEXTURE_2D); glDisable(GL_ALPHA_TEST);
                }
                int uv = id && rm < VOX_MAXMAT && v->animSel > 0 && v->uvCtl[rm];
                if (uv) {                                   // the eye's texture moved by a material clip
                    const float *M = v->uvM[rm];
                    GLfloat tm[16] = { M[0], M[3], 0, 0,  M[1], M[4], 0, 0,  0, 0, 1, 0,  M[2], M[5], 0, 1 };
                    glMatrixMode(GL_TEXTURE); glLoadMatrixf(tm); glMatrixMode(GL_MODELVIEW);
                }
                const uint32_t *ip = v->useVbo ? NULL : v->cpuIdx;
                glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, v->useVbo ? (const void *)((size_t)v->runs[r].first * 4) : (const void *)(ip + v->runs[r].first));
                if (uv) { glMatrixMode(GL_TEXTURE); glLoadIdentity(); glMatrixMode(GL_MODELVIEW); }
            }
            { GLfloat none[4] = { 0, 0, 0, 1 }; glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, none); }
            // gradient furs: the pattern colour blended over the fur, as strong as the mask says (vertex alpha),
            // through a grey copy of the fur texture
            if (v->patOn) {
                glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthFunc(GL_LEQUAL); glDepthMask(GL_FALSE);
                glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER, 0.02f);
                glColorPointer(4, GL_UNSIGNED_BYTE, st, base + 16); glEnableClientState(GL_COLOR_ARRAY);
                glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnable(GL_TEXTURE_2D);
                for (int r = 0; r < v->nruns; r++) {
                    int rm = v->runs[r].mat; if (rm >= VOX_MAXMAT || !v->partPat[rm] || v->patTex[rm] < 0) continue;
                    if (v->animSel > 0 && v->visCtl[rm] && !v->visOn[rm]) continue;
                if (v->animSel <= 0 && v->part.isModel && V3ExprHid(v, rm)) continue;
                    if (v->animSel <= 0 && v->part.isModel && V3ExprHid(v, rm)) continue;
                    GLuint id = v->tex[v->patTex[rm]].id; if (!id) continue;
                    glBindTexture(GL_TEXTURE_2D, id);
                    const uint32_t *ip = v->useVbo ? NULL : v->cpuIdx;
                    glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, v->useVbo ? (const void *)((size_t)v->runs[r].first * 4) : (const void *)(ip + v->runs[r].first));
                }
                glColorPointer(3, GL_UNSIGNED_BYTE, st, base + 16);
                glDisable(GL_BLEND); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE); glAlphaFunc(GL_GREATER, 0.4f);
            }
            // eye shine: the EmmMix texture added on top (moved by tex_mtx1 clips such as EyeHighlight)
            glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE); glDepthFunc(GL_LEQUAL); glDepthMask(GL_FALSE); glDisable(GL_LIGHTING); glDisable(GL_ALPHA_TEST);
            for (int r = 0; r < v->nruns; r++) {
                int rm = v->runs[r].mat; if (rm >= VOX_MAXMAT || v->partMix[rm] < 0) continue;
                if (v->animSel > 0 && v->visCtl[rm] && !v->visOn[rm]) continue;
                GLuint id = v->tex[v->partMix[rm]].id; if (!id) continue;
                glDisableClientState(GL_COLOR_ARRAY); glColor3f(1, 1, 1);
                glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, id);
                int uv = v->animSel > 0 && v->uvCtl1[rm];
                if (uv) { const float *M = v->uvM1[rm]; GLfloat tm[16] = { M[0], M[3], 0, 0,  M[1], M[4], 0, 0,  0, 0, 1, 0,  M[2], M[5], 0, 1 };
                          glMatrixMode(GL_TEXTURE); glLoadMatrixf(tm); glMatrixMode(GL_MODELVIEW); }
                const uint32_t *ip = v->useVbo ? NULL : v->cpuIdx;
                glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, v->useVbo ? (const void *)((size_t)v->runs[r].first * 4) : (const void *)(ip + v->runs[r].first));
                if (uv) { glMatrixMode(GL_TEXTURE); glLoadIdentity(); glMatrixMode(GL_MODELVIEW); }
            }
            glDisable(GL_BLEND); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE); glEnable(GL_LIGHTING);
            glDisable(GL_TEXTURE_2D); glDisable(GL_ALPHA_TEST); glDisableClientState(GL_TEXTURE_COORD_ARRAY); glBindTexture(GL_TEXTURE_2D, 0);
        } else if (anyCtl && v->nruns) {
            for (int r = 0; r < v->nruns; r++) {
                int rm = v->runs[r].mat; if (rm < VOX_MAXMAT && v->visCtl[rm] && !v->visOn[rm]) continue;
                if (rm < VOX_MAXMAT && v->animSel <= 0 && v->part.isModel && V3ExprHid(v, rm)) continue;
                const uint32_t *ip = v->useVbo ? NULL : v->cpuIdx;
                glDrawElements(GL_TRIANGLES, v->runs[r].count, GL_UNSIGNED_INT, v->useVbo ? (const void *)((size_t)v->runs[r].first * 4) : (const void *)(ip + v->runs[r].first));
            }
        } else
            glDrawElements(GL_TRIANGLES, v->nidx, GL_UNSIGNED_INT, v->useVbo ? NULL : v->cpuIdx);
        if (v->useVbo) { v->glBindBuffer_(GL_ARRAY_BUFFER_, 0); v->glBindBuffer_(GL_ELEMENT_ARRAY_BUFFER_, 0); }
        glDisableClientState(GL_VERTEX_ARRAY); glDisableClientState(GL_NORMAL_ARRAY); glDisableClientState(GL_COLOR_ARRAY);
        glDisable(GL_CLIP_PLANE0);
        if (v->walk) V3WalkDrawSnaps(v);                     // walking: the previous square and the low-detail world around
        glDisable(GL_STENCIL_TEST);
        if (!v->walk && v->nagl) {                            // areas drawn as lines where they meet the ground
            glDisable(GL_LIGHTING); glDisable(GL_TEXTURE_2D); glDisable(GL_BLEND); glLineWidth(2.5f);
            glBegin(GL_LINES); int last = -1;
            for (size_t i = 0; i < v->nagl; i++) {
                int m = v->aglMat[i]; if (m >= VOX_MAXMAT || v->hidden[m] || V3AreaModeOfMat(v, m) != 2) continue;
                if (m != last) { unsigned char c[3]; VoxMatColour(&v->part, m, c); glColor3ub(c[0], c[1], c[2]); last = m; }
                const float *q = v->agl + i * 6;
                glVertex3f(q[0] - v->drawCentre[0], q[1] - v->drawCentre[1], q[2] - v->drawCentre[2]);
                glVertex3f(q[3] - v->drawCentre[0], q[4] - v->drawCentre[1], q[5] - v->drawCentre[2]);
            }
            glEnd(); glLineWidth(1); glEnable(GL_LIGHTING);
        }
        if (v->nprb && v->prbSel > 0 && V3IsTerrainGrid(v)) {   // baked light probes: dots, coloured by the chosen value
            glDisable(GL_LIGHTING); glDisable(GL_TEXTURE_2D); glDisable(GL_BLEND);
            RECT gr; GetClientRect(v->gl, &gr);
            for (int pass = 0; pass < 2; pass++) {                    // the whole-world probes, then (areas) the finer .dlpg ones, smaller
                int i0 = pass ? v->nprb - v->nprbFine : 0, i1 = pass ? v->nprb : v->nprb - v->nprbFine;
                if (i1 <= i0) continue;
                // the dots grow as you zoom in: about 6 m (whole-world probes) / 2 m (finer grids) across at the view's centre
                float px = (pass ? 2.0f : 6.0f) * gr.bottom / (0.9f * (V3OrbitSize(v) > 1 ? V3OrbitSize(v) : 1));
                float mn = pass ? 3.0f : 4.0f; if (px < mn) px = mn; if (px > 48) px = 48;
                glPointSize(px);
                glBegin(GL_POINTS);
                for (int i = i0; i < i1; i++) {
                    const float *q = v->prb + (size_t)i * V3_PRB_STRIDE; unsigned char c[4]; V3ProbeColour(v, q, c);
                    glColor3ub(c[0], c[1], c[2]); glVertex3f(q[0] - v->drawCentre[0], q[1] - v->drawCentre[1], q[2] - v->drawCentre[2]);
                }
                glEnd();
            }
            if (v->prbHot >= 0 && v->prbHot < v->nprb) {             // the hovered dot: bigger, with a white then dark ring
                const float *q = v->prb + (size_t)v->prbHot * V3_PRB_STRIDE; unsigned char c[4]; V3ProbeColour(v, q, c);
                float base = (v->prbHot >= v->nprb - v->nprbFine ? 2.0f : 6.0f) * gr.bottom / (0.9f * (V3OrbitSize(v) > 1 ? V3OrbitSize(v) : 1)); if (base < 4) base = 4; if (base > 48) base = 48;
                glDisable(GL_DEPTH_TEST);
                float P[3] = { q[0] - v->drawCentre[0], q[1] - v->drawCentre[1], q[2] - v->drawCentre[2] };
                glPointSize(base + 10); glColor3ub(20, 20, 20); glBegin(GL_POINTS); glVertex3fv(P); glEnd();
                glPointSize(base + 6); glColor3ub(255, 255, 255); glBegin(GL_POINTS); glVertex3fv(P); glEnd();
                glPointSize(base + 2); glColor3ub(c[0], c[1], c[2]); glBegin(GL_POINTS); glVertex3fv(P); glEnd();
                glEnable(GL_DEPTH_TEST);
            }
            glPointSize(1); glEnable(GL_LIGHTING);
        }
        if (v->nsnd && v->sndSel > 0 && V3IsTerrainGrid(v)) {   // sound probes: one dot per record at its lowest height
            glDisable(GL_LIGHTING); glDisable(GL_TEXTURE_2D); glDisable(GL_BLEND);
            RECT gr; GetClientRect(v->gl, &gr);
            float px = 2.5f * gr.bottom / (0.9f * (V3OrbitSize(v) > 1 ? V3OrbitSize(v) : 1)); if (px < 3) px = 3; if (px > 40) px = 40;
            glPointSize(px); glBegin(GL_POINTS);
            for (int i = 0; i < v->nsnd; i++) {
                const float *q = v->snd + (size_t)i * V3_SND_STRIDE; float x = (q[2 + v->sndSel] - v->sndLo) / (v->sndHi - v->sndLo); if (!(x > 0)) x = 0; if (x > 1) x = 1;
                unsigned char c[4]; VoxHeat((unsigned)(x * 255), c); glColor3ub(c[0], c[1], c[2]);
                glVertex3f(q[0] - v->drawCentre[0], q[1] + 0.5f - v->drawCentre[1], q[2] - v->drawCentre[2]);
            }
            glEnd();
            if (v->sndHot >= 0 && v->sndHot < v->nsnd) {
                const float *q = v->snd + (size_t)v->sndHot * V3_SND_STRIDE; float P[3] = { q[0] - v->drawCentre[0], q[1] + 0.5f - v->drawCentre[1], q[2] - v->drawCentre[2] };
                glDisable(GL_DEPTH_TEST);
                glPointSize(px + 10); glColor3ub(20, 20, 20); glBegin(GL_POINTS); glVertex3fv(P); glEnd();
                glPointSize(px + 6); glColor3ub(255, 255, 255); glBegin(GL_POINTS); glVertex3fv(P); glEnd();
                glEnable(GL_DEPTH_TEST);
            }
            glPointSize(1); glEnable(GL_LIGHTING);
        }
        if (!v->walk && v->part.terrArea[2] > 0 && V3IsTerrainGrid(v) && v->partOk) V3DrawArrows(v);   // full-detail area: arrows to the next areas
        if (v->part.nl) {                     // cloth links and collision shapes: lines, drawn over the model so they stay visible
            glDisable(GL_LIGHTING); glDisable(GL_DEPTH_TEST); glDisable(GL_TEXTURE_2D);
            glLineWidth(1.5f);
            int anim = v->animSel > 0 && v->skinM && v->part.skN;
            glBegin(GL_LINES);
            int lastM = -1;
            for (size_t i = 0; i < v->part.nl; i++) {
                int m = v->part.lmat[i]; if (v->hidden[m]) continue;
                if (m != lastM) { unsigned char rgb[3]; VoxMatColour(&v->part, m, rgb); glColor3ub(rgb[0], rgb[1], rgb[2]); lastM = m; }
                const float *q = v->part.lv + i * 6;
                float e[6]; memcpy(e, q, 24);
                if (anim && v->part.lbone) for (int k = 0; k < 2; k++) {        // follow the bone while animating
                    unsigned bi = v->part.lbone[i * 2 + k]; if (bi >= (unsigned)v->part.skN) continue;
                    const float *M = v->skinM + (size_t)bi * 12, *P = q + k * 3;
                    for (int r = 0; r < 3; r++) e[k * 3 + r] = M[r * 4] * P[0] + M[r * 4 + 1] * P[1] + M[r * 4 + 2] * P[2] + M[r * 4 + 3] - v->keepOff[r];
                }
                glVertex3f(e[0] - v->drawCentre[0], e[1] - v->drawCentre[1], e[2] - v->drawCentre[2]);
                glVertex3f(e[3] - v->drawCentre[0], e[4] - v->drawCentre[1], e[5] - v->drawCentre[2]);
            }
            glEnd();
            glEnable(GL_DEPTH_TEST); glLineWidth(1.0f);
        }
    }
    if (!v->noSwap) SwapBuffers(v->dc);
}


/* ------------------------------------------------------------------ export (OBJ + MTL, PLY, STL) */
typedef struct {
    V3 *v; wchar_t path[2048]; int fmt;              // 1 OBJ, 2 PLY, 3 STL, 4 GLB
    int lod; unsigned char hidden[VOX_MAXMAT];
    int ok; size_t tris; wchar_t err[300];
    unsigned char **tpx; int ntpx;                    // MKW terrain: the shown textures, read back from the graphics card (per v->tex index)
    size_t catTris[6];                                // MKW terrain: triangles per kind (ground, water/lava, cliffs/ice, courses, scenery, other)
} V3Export;

static FILE *V3Open(const wchar_t *p) {
    wchar_t lp[2200];
    if (wcsncmp(p, L"\\\\", 2) == 0) swprintf(lp, 2200, L"%ls", p); else swprintf(lp, 2200, L"\\\\?\\%ls", p);
    FILE *f = _wfopen(lp, L"wb");
    if (!f) f = _wfopen(p, L"wb");
    if (f) setvbuf(f, NULL, _IOFBF, 1 << 20);
    return f;
}

static int V3CmpTriMat(const void *x, const void *y) { return (int)((const uint32_t *)x)[3] - (int)((const uint32_t *)y)[3]; }

/* PNG in memory (for textures inside GLB files and beside OBJ files) */
static unsigned char *V3Png(const unsigned char *rgba, int w, int h, int alpha, size_t *outN) {
    static int crcReady = 0; if (!crcReady) { CrcInit(); crcReady = 1; }
    int ch = alpha ? 4 : 3; size_t row = (size_t)w * ch + 1, rawN = row * h;
    unsigned char *raw = (unsigned char *)malloc(rawN); if (!raw) return NULL;
    for (int y = 0; y < h; y++) {
        unsigned char *o = raw + (size_t)y * row; o[0] = 0;
        const unsigned char *src = rgba + (size_t)y * w * 4;
        if (alpha) memcpy(o + 1, src, (size_t)w * 4);
        else for (int x = 0; x < w; x++) { o[1 + x * 3] = src[x * 4]; o[2 + x * 3] = src[x * 4 + 1]; o[3 + x * 3] = src[x * 4 + 2]; }
    }
    size_t dn = 0; unsigned char *def = DeflateBuf(raw, rawN, &dn);
    uint32_t a1 = 1, a2 = 0;
    for (size_t i = 0; i < rawN; i++) { a1 = (a1 + raw[i]) % 65521; a2 = (a2 + a1) % 65521; }
    free(raw);
    if (!def) return NULL;
    size_t n = 8 + 25 + 12 + dn + 6 + 12;
    unsigned char *f = (unsigned char *)malloc(n); if (!f) { xfree(def); return NULL; }
    size_t at = 0;
    #define P8(x) (f[at++] = (unsigned char)(x))
    #define P32(x) do { uint32_t q_ = (uint32_t)(x); P8(q_ >> 24); P8(q_ >> 16); P8(q_ >> 8); P8(q_); } while (0)
    static const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 }; memcpy(f, sig, 8); at = 8;
    P32(13); size_t c0 = at; memcpy(f + at, "IHDR", 4); at += 4; P32(w); P32(h); P8(8); P8(alpha ? 6 : 2); P8(0); P8(0); P8(0); P32(Crc32(f + c0, at - c0));
    P32(dn + 6); c0 = at; memcpy(f + at, "IDAT", 4); at += 4; P8(0x78); P8(0x01); memcpy(f + at, def, dn); at += dn;
    P8(a2 >> 8); P8(a2); P8(a1 >> 8); P8(a1); P32(Crc32(f + c0, at - c0));
    P32(0); c0 = at; memcpy(f + at, "IEND", 4); at += 4; P32(Crc32(f + c0, 4));
    #undef P8
    #undef P32
    xfree(def); *outN = at;
    return f;
}
// the textures the exported materials use, read again from the game dump (the window's copies live on the graphics card)
typedef struct { int n; char key[128][200]; unsigned char *png[128]; size_t pngN[128]; int alpha[128]; int ofMat[256]; } V3ExpTex;
static void V3ExpTexLoad(V3Export *e, VoxMesh *m, V3ExpTex *t) {
    memset(t, 0, sizeof *t); for (int i = 0; i < 256; i++) t->ofMat[i] = -1;
    VoxPart *p = &e->v->part;
    if (!p->isModel || !m->uv) return;
    unsigned char used[256] = { 0 };
    for (size_t v = 0; v < m->nv; v++) used[m->col[v * 4 + 3]] = 1;
    for (int id = 0; id < 256 && id < p->nmat; id++) {
        if (!used[id] || !p->texAlb[id][0] || e->v->cancel) continue;
        char key[200]; snprintf(key, sizeof key, "%s|%s", p->texAlb[id], p->texOpc[id]);
        int k = -1; for (int i = 0; i < t->n; i++) if (!strcmp(t->key[i], key)) k = i;
        if (k < 0) {
            if (t->n >= 128) continue;
            int w = 0, h = 0, al = 0; unsigned char *px = V3ReadMatTex(e->v->dir, p, id, &w, &h, &al);
            if (!px) continue;
            k = t->n++; snprintf(t->key[k], 200, "%s", key); t->alpha[k] = al;
            t->png[k] = V3Png(px, w, h, al, &t->pngN[k]); free(px);
        }
        if (t->png[k]) t->ofMat[id] = k;
    }
}
static void V3ExpTexFree(V3ExpTex *t) { for (int i = 0; i < t->n; i++) free(t->png[i]); }
static void V3SafeFile(const char *in, char *out, size_t n) {
    snprintf(out, n, "%s", in); for (char *q = out; *q; q++) if (strchr("\\/:*?\"<>| |", *q)) *q = '_';
}

/* the export's triangle groups: one per material, or for MKW terrain one per draw group (ground material, or placed
   scenery texture), each with its texture as PNG - the same split the window draws with */
typedef struct {
    int n; uint32_t *key; size_t *start, *count; int *mat, *tex; float *uvs; unsigned char *blend;
    int npng; unsigned char **png; size_t *pngN; int *palpha; char (*pname)[64];
    uint32_t *t4;                                     // triangles (3 indices + key), grouped
    int haveUv;
} V3Groups;
static void V3GroupsFree(V3Groups *g) {
    for (int i = 0; i < g->npng; i++) free(g->png[i]);
    free(g->png); free(g->pngN); free(g->palpha); free(g->pname);
    free(g->key); free(g->start); free(g->count); free(g->mat); free(g->tex); free(g->uvs); free(g->blend); free(g->t4);
    memset(g, 0, sizeof *g);
}
static int V3BuildGroups(V3Export *e, VoxMesh *m, V3Groups *g) {
    memset(g, 0, sizeof *g);
    V3 *v = e->v; VoxPart *p = &v->part;
    size_t nt = m->ni / 3;
    int terr = m->tkeyOut != NULL;
    g->t4 = (uint32_t *)malloc(nt * 16 + 16); if (!g->t4) return 0;
    for (size_t t = 0; t < nt; t++) { memcpy(g->t4 + t * 4, m->idx + t * 3, 12); g->t4[t * 4 + 3] = terr ? m->tkeyOut[t] : m->col[m->idx[t * 3] * 4 + 3]; }
    if (!terr) qsort(g->t4, nt, 16, V3CmpTriMat);        // (terrain triangles are already grouped)
    size_t ng = 0; for (size_t t = 0; t < nt; t++) if (!t || g->t4[t * 4 + 3] != g->t4[t * 4 - 1]) ng++;
    g->key = (uint32_t *)calloc(ng + 1, 4); g->start = (size_t *)calloc(ng + 1, sizeof(size_t)); g->count = (size_t *)calloc(ng + 1, sizeof(size_t));
    g->mat = (int *)calloc(ng + 1, sizeof(int)); g->tex = (int *)calloc(ng + 1, sizeof(int)); g->uvs = (float *)calloc(ng + 1, sizeof(float)); g->blend = (unsigned char *)calloc(ng + 1, 1);
    if (!g->key || !g->start || !g->count || !g->mat || !g->tex || !g->uvs || !g->blend) return 0;
    for (size_t t = 0; t < nt; t++) {
        if (!t || g->t4[t * 4 + 3] != g->t4[t * 4 - 1]) {
            int i = g->n++; g->key[i] = g->t4[t * 4 + 3]; g->start[i] = t;
            g->mat[i] = terr ? (int)m->tmatOut[t] : (int)g->key[i]; g->tex[i] = -1; g->uvs[i] = 1;
        }
        g->count[g->n - 1]++;
    }
    int cap = 0;
    #define V3ADDPNG(pp, nn, al, nm) do { if (g->npng >= cap) { cap = cap ? cap * 2 : 64; \
            g->png = (unsigned char **)realloc(g->png, cap * sizeof(void *)); g->pngN = (size_t *)realloc(g->pngN, cap * sizeof(size_t)); \
            g->palpha = (int *)realloc(g->palpha, cap * sizeof(int)); g->pname = (char (*)[64])realloc(g->pname, (size_t)cap * 64); } \
            g->png[g->npng] = (pp); g->pngN[g->npng] = (nn); g->palpha[g->npng] = (al); snprintf(g->pname[g->npng], sizeof g->pname[g->npng], "%s", (nm)); g->npng++; } while (0)
    if (!terr) {
        V3ExpTex tx; V3ExpTexLoad(e, m, &tx);
        for (int i = 0; i < tx.n; i++) { char nm[200]; snprintf(nm, sizeof nm, "%s", tx.key[i]); char *bar = strchr(nm, '|'); if (bar) *bar = 0; V3ADDPNG(tx.png[i], tx.pngN[i], tx.alpha[i], nm); }
        for (int i = 0; i < g->n; i++) g->tex[i] = g->key[i] < 256 ? tx.ofMat[g->key[i]] : -1;
        g->haveUv = m->uv && tx.n > 0;
        return 1;                                       // (the PNGs now belong to the groups)
    }
    // terrain: the textures the window shows (ground detail, water, scenery), as PNGs
    int *pngOf = (int *)malloc(sizeof(int) * (v->ntex + 1)); if (!pngOf) return 0;
    for (int t = 0; t <= v->ntex; t++) pngOf[t] = -1;
    unsigned char *bright = (unsigned char *)calloc(m->nv + 1, 1);
    for (int i = 0; i < g->n && !v->cancel; i++) {
        uint32_t k = g->key[i]; int ti = -1;
        if (k < VOX_MAXMAT) ti = v->partTex[k];
        else if ((int)(k - VOX_MAXMAT) < v->nmtex) ti = v->mtexTex[k - VOX_MAXMAT];
        if (ti < 0 || ti >= e->ntpx || !e->tpx[ti]) continue;
        int ground = k < VOX_MAXMAT;                            // ground / water: drawn as colour x texture x 2 in the window
        if (pngOf[ti] < 0) {
            int w = v->tex[ti].w, h = v->tex[ti].h, al = v->tex[ti].alpha;
            unsigned char *px = e->tpx[ti];
            if (ground) for (size_t q = 0; q < (size_t)w * h; q++) for (int c = 0; c < 3; c++) { int x = px[q * 4 + c] * 16 / 10; px[q * 4 + c] = (unsigned char)(x > 255 ? 255 : x); }
            size_t pn = 0; unsigned char *png = V3Png(px, w, h, al, &pn);
            if (png) {
                const char *nm = v->tex[ti].key; const char *bar = strrchr(nm, '|'); nm = bar ? bar + 1 : nm;
                char nm2[64];
                if (!strncmp(v->tex[ti].key, "tera|", 5)) { int gm = p->terrMat[k]; snprintf(nm2, sizeof nm2, "Ground_%s", gm >= 0 && gm < 62 ? kTeraMatNames[gm] : nm); }
                else if (!strncmp(v->tex[ti].key, "water|", 6)) snprintf(nm2, sizeof nm2, "Water");
                else snprintf(nm2, sizeof nm2, "%s", nm);
                pngOf[ti] = g->npng; V3ADDPNG(png, pn, al, nm2);
            }
        }
        g->tex[i] = pngOf[ti];
        if (ground) {
            int gm = p->terrMat[k]; g->uvs[i] = gm >= 0 ? VoxTeraUVScale((unsigned)gm) : 1;
            g->blend[i] = v->waterBlend[k];
            if (bright) for (size_t t = g->start[i]; t < g->start[i] + g->count[i]; t++) for (int c = 0; c < 3; c++) bright[g->t4[t * 4 + c]] = 1;
        }
    }
    #undef V3ADDPNG
    // the other half of the window's "x 2": the colour map a little brighter (texture x 1.6, colour x 1.25)
    if (bright) for (size_t q = 0; q < m->nv; q++) if (bright[q]) for (int c = 0; c < 3; c++) { int x = m->col[q * 4 + c] * 5 / 4; m->col[q * 4 + c] = (unsigned char)(x > 255 ? 255 : x); }
    free(bright); free(pngOf);
    g->haveUv = m->uv != NULL;
    return 1;
}
// a group's name: material, plus the texture for placed scenery
static void V3GroupName(V3Export *e, V3Groups *g, int i, char *out, size_t n) {
    VoxPart *p = &e->v->part; int id = g->mat[i];
    const char *mn = id >= 0 && id < p->nmat && p->matName[id][0] ? p->matName[id] : "unknown";
    if (g->key[i] >= VOX_MAXMAT && g->tex[i] >= 0) snprintf(out, n, "%03d %s - %s", id, mn, g->pname[g->tex[i]]);
    else if (g->key[i] >= VOX_MAXMAT) snprintf(out, n, "%03d %s - %u", id, mn, g->key[i] - VOX_MAXMAT);
    else snprintf(out, n, "%03d %s", id, mn);
}
static int V3WriteObj(V3Export *e, VoxMesh *m) {
    // file.obj + file.mtl; faces grouped by material (terrain: by material and texture) so other programs can recolour them
    wchar_t mtl[2100]; swprintf(mtl, 2100, L"%ls", e->path);
    wchar_t *dot = wcsrchr(mtl, L'.'); wchar_t *bs = wcsrchr(mtl, L'\\');
    if (dot && (!bs || dot > bs)) wcscpy(dot, L".mtl"); else wcscat(mtl, L".mtl");
    const wchar_t *mtlName = wcsrchr(mtl, L'\\'); mtlName = mtlName ? mtlName + 1 : mtl;
    VoxPart *p = &e->v->part;
    V3Groups g; if (!V3BuildGroups(e, m, &g)) { V3GroupsFree(&g); swprintf(e->err, 300, L"Out of memory."); return 0; }
    FILE *fm = V3Open(mtl);
    if (!fm) { V3GroupsFree(&g); swprintf(e->err, 300, L"Couldn't create %ls", mtl); return 0; }
    int haveUv = g.haveUv;
    // texture PNGs beside the .obj: <file>_<texture>.png
    char (*texFile)[300] = (char (*)[300])calloc(g.npng + 1, 300);
    if (texFile) {
        wchar_t base[2100]; swprintf(base, 2100, L"%ls", e->path); wchar_t *d2 = wcsrchr(base, L'.'); wchar_t *b2 = wcsrchr(base, L'\\'); if (d2 && (!b2 || d2 > b2)) *d2 = 0;
        const wchar_t *bn = wcsrchr(base, L'\\'); bn = bn ? bn + 1 : base;
        char bnA[600]; WideCharToMultiByte(CP_UTF8, 0, bn, -1, bnA, sizeof bnA, NULL, NULL);
        for (int i = 0; i < g.npng; i++) {
            char sf[140]; V3SafeFile(g.pname[i], sf, sizeof sf);
            snprintf(texFile[i], 300, "%s_%s.png", bnA, sf);
            for (int j = 0; j < i; j++) if (!strcmp(texFile[j], texFile[i])) { snprintf(texFile[i], 300, "%s_%s_%d.png", bnA, sf, i); break; }
            wchar_t full[2400], tw[300]; MultiByteToWideChar(CP_UTF8, 0, texFile[i], -1, tw, 300);
            wchar_t dir[2100]; swprintf(dir, 2100, L"%ls", e->path); wchar_t *b3 = wcsrchr(dir, L'\\'); if (b3) b3[1] = 0; else dir[0] = 0;
            swprintf(full, 2400, L"%ls%ls", dir, tw);
            FILE *pf = g.png[i] ? V3Open(full) : NULL;
            if (pf) { fwrite(g.png[i], 1, g.pngN[i], pf); fclose(pf); } else texFile[i][0] = 0;
        }
    }
    char (*safe)[100] = (char (*)[100])calloc(g.n + 1, 100);
    if (!safe) { fclose(fm); free(texFile); V3GroupsFree(&g); swprintf(e->err, 300, L"Out of memory."); return 0; }
    fprintf(fm, "# %s materials%s\n", p->isModel ? "model" : p->isTriMesh ? "collision / terrain" : "voxel", haveUv ? "" : " (colours are only a guide)");
    for (int i = 0; i < g.n; i++) {
        V3GroupName(e, &g, i, safe[i], 100);
        for (char *q = safe[i]; *q; q++) if (strchr(" /\\():|", *q)) *q = '_';
        unsigned char rgb[3]; VoxMatColour(p, g.mat[i] >= 0 && g.mat[i] < VOX_MAXMAT ? g.mat[i] : 0, rgb);
        int t = haveUv ? g.tex[i] : -1;
        const char *d = g.blend[i] ? "0.8" : "1";
        if (t >= 0 && texFile && texFile[t][0]) {
            char sc[64] = ""; if (g.uvs[i] != 1) snprintf(sc, sizeof sc, "-s %g %g 1 ", g.uvs[i], g.uvs[i]);
            fprintf(fm, "newmtl %s\nKd 1 1 1\nKa 0 0 0\nKs 0 0 0\nd %s\nillum 1\nmap_Kd %s%s\n%s%s%s\n", safe[i], d, sc, texFile[t],
                    g.palpha[t] ? "map_d " : "", g.palpha[t] ? texFile[t] : "", g.palpha[t] ? "\n" : "");
        } else
            fprintf(fm, "newmtl %s\nKd %.3f %.3f %.3f\nKa 0 0 0\nKs 0 0 0\nd %s\nillum 1\n\n", safe[i], rgb[0] / 255.0, rgb[1] / 255.0, rgb[2] / 255.0, d);
    }
    fclose(fm); free(texFile);
    FILE *f = V3Open(e->path);
    if (!f) { free(safe); V3GroupsFree(&g); swprintf(e->err, 300, L"Couldn't create the file."); return 0; }
    char mtlA[600]; WideCharToMultiByte(CP_UTF8, 0, mtlName, -1, mtlA, sizeof mtlA, NULL, NULL);
    if (p->isModel) fprintf(f, "# model (BFRES) %s, bind pose, exported by ns2dig\n# units: game units, Y up\nmtllib %s\n", p->modelName, mtlA);
    else if (p->isTriMesh) fprintf(f, "# collision shape (Phive) or terrain, exported by ns2dig\n# units: game units, Y up\nmtllib %s\n", mtlA);
    else fprintf(f, "# voxel terrain, exported by ns2dig\n# units: game units (voxel size %g), Y up\nmtllib %s\n", p->scale[0], mtlA);
    for (size_t v = 0; v < m->nv; v++) {
        unsigned char *c = m->col + v * 4;
        fprintf(f, "v %.3f %.3f %.3f %.3f %.3f %.3f\n", m->pos[v * 3], m->pos[v * 3 + 1], m->pos[v * 3 + 2], c[0] / 255.0, c[1] / 255.0, c[2] / 255.0);
    }
    for (size_t v = 0; v < m->nv; v++)
        fprintf(f, "vn %.4f %.4f %.4f\n", m->nrm[v * 4] / 127.0, m->nrm[v * 4 + 1] / 127.0, m->nrm[v * 4 + 2] / 127.0);
    if (haveUv) for (size_t v = 0; v < m->nv; v++) fprintf(f, "vt %.5f %.5f\n", m->uv[v * 2], 1.0 - m->uv[v * 2 + 1]);   // OBJ: v up
    for (int i = 0; i < g.n; i++) {
        fprintf(f, "g %s\nusemtl %s\n", safe[i], safe[i]);
        for (size_t t = g.start[i]; t < g.start[i] + g.count[i]; t++) {
            uint32_t *q = g.t4 + t * 4;
            if (haveUv) fprintf(f, "f %u/%u/%u %u/%u/%u %u/%u/%u\n", q[0] + 1, q[0] + 1, q[0] + 1, q[1] + 1, q[1] + 1, q[1] + 1, q[2] + 1, q[2] + 1, q[2] + 1);
            else fprintf(f, "f %u//%u %u//%u %u//%u\n", q[0] + 1, q[0] + 1, q[1] + 1, q[1] + 1, q[2] + 1, q[2] + 1);
        }
    }
    free(safe); V3GroupsFree(&g);
    int bad = ferror(f); fclose(f);
    if (bad) { swprintf(e->err, 300, L"Writing the file failed (disk full?)."); return 0; }
    return 1;
}
static int V3WritePly(V3Export *e, VoxMesh *m) {
    FILE *f = V3Open(e->path);
    if (!f) { swprintf(e->err, 300, L"Couldn't create the file."); return 0; }
    size_t nt = m->ni / 3;
    fprintf(f, "ply\nformat binary_little_endian 1.0\ncomment voxel terrain, exported by ns2dig (Y up)\n"
               "element vertex %zu\nproperty float x\nproperty float y\nproperty float z\n"
               "property float nx\nproperty float ny\nproperty float nz\n"
               "property uchar red\nproperty uchar green\nproperty uchar blue\nproperty uchar material\n"
               "element face %zu\nproperty list uchar int vertex_indices\nend_header\n", m->nv, nt);
    for (size_t v = 0; v < m->nv; v++) {
        float n[3] = { m->nrm[v * 4] / 127.f, m->nrm[v * 4 + 1] / 127.f, m->nrm[v * 4 + 2] / 127.f };
        fwrite(m->pos + v * 3, 4, 3, f); fwrite(n, 4, 3, f); fwrite(m->col + v * 4, 1, 4, f);
    }
    for (size_t t = 0; t < nt; t++) { unsigned char three = 3; fwrite(&three, 1, 1, f); fwrite(m->idx + t * 3, 4, 3, f); }
    int bad = ferror(f); fclose(f);
    if (bad) { swprintf(e->err, 300, L"Writing the file failed (disk full?)."); return 0; }
    return 1;
}

static int V3WriteStl(V3Export *e, VoxMesh *m) {
    FILE *f = V3Open(e->path);
    if (!f) { swprintf(e->err, 300, L"Couldn't create the file."); return 0; }
    // Z up for printers: (x, y, z) -> (x, -z, y), then rest the lowest point on z = 0
    float zmin = m->bmin[1];
    char head[80]; memset(head, 0, 80);
    snprintf(head, 80, "voxel terrain - ns2dig - game units, Z up");
    fwrite(head, 1, 80, f);
    uint32_t nt = (uint32_t)(m->ni / 3); fwrite(&nt, 4, 1, f);
    for (size_t t = 0; t < nt; t++) {
        float rec[12]; unsigned short attr = 0;
        float P[3][3];
        for (int k = 0; k < 3; k++) {
            float *s = m->pos + m->idx[t * 3 + k] * 3;
            P[k][0] = s[0]; P[k][1] = -s[2]; P[k][2] = s[1] - zmin;
        }
        float ux = P[1][0] - P[0][0], uy = P[1][1] - P[0][1], uz = P[1][2] - P[0][2];
        float wx = P[2][0] - P[0][0], wy = P[2][1] - P[0][1], wz = P[2][2] - P[0][2];
        float nx = uy * wz - uz * wy, ny = uz * wx - ux * wz, nz = ux * wy - uy * wx, l = sqrtf(nx * nx + ny * ny + nz * nz);
        if (l > 0) { nx /= l; ny /= l; nz /= l; }
        rec[0] = nx; rec[1] = ny; rec[2] = nz;
        for (int k = 0; k < 3; k++) { rec[3 + k * 3] = P[k][0]; rec[4 + k * 3] = P[k][1]; rec[5 + k * 3] = P[k][2]; }
        fwrite(rec, 4, 12, f); fwrite(&attr, 2, 1, f);
    }
    int bad = ferror(f); fclose(f);
    if (bad) { swprintf(e->err, 300, L"Writing the file failed (disk full?)."); return 0; }
    return 1;
}


/* GLB (binary glTF 2.0): one file; one primitive per material so each can be hidden or recoloured */
typedef struct { unsigned char *p; size_t n, cap; int fail; } V3Buf;
static void V3Put(V3Buf *b, const void *d, size_t n) {
    if (b->fail) return;
    if (b->n + n > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 1 << 16; while (nc < b->n + n) nc *= 2;
        unsigned char *np = (unsigned char *)realloc(b->p, nc); if (!np) { b->fail = 1; return; }
        b->p = np; b->cap = nc;
    }
    memcpy(b->p + b->n, d, n); b->n += n;
}
static void V3PutS(V3Buf *b, const char *s) { V3Put(b, s, strlen(s)); }
static void V3PutF(V3Buf *b, const char *fmt, ...) {
    char t[1024]; va_list ap; va_start(ap, fmt); vsnprintf(t, sizeof t, fmt, ap); va_end(ap); V3PutS(b, t);
}
static void V3JsonStr(V3Buf *b, const char *s) {        // material names are plain ASCII, but be safe
    V3PutS(b, "\"");
    for (; *s; s++) { char c = *s; if (c == '"' || c == '\\') { char e[2] = { '\\', c }; V3Put(b, e, 2); } else if ((unsigned char)c >= 32) V3Put(b, &c, 1); }
    V3PutS(b, "\"");
}
static double V3Lin(int c) { double x = c / 255.0; return x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4); }

static int V3WriteGlb(V3Export *e, VoxMesh *m) {
    VoxPart *p = &e->v->part;
    size_t nt = m->ni / 3;
    V3Groups g; if (!V3BuildGroups(e, m, &g)) { V3GroupsFree(&g); swprintf(e->err, 300, L"Out of memory."); return 0; }
    int haveUv = g.haveUv && g.npng > 0, terr = m->tkeyOut != NULL;   // terrain: vertex colours (the colour map) too
    // binary chunk: positions | normals | (uvs) | (colours) | indices (by group) | (PNG images)
    V3Buf bin = { 0 };
    float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
    for (size_t v = 0; v < m->nv; v++) for (int k = 0; k < 3; k++) { float x = m->pos[v * 3 + k]; if (x < lo[k]) lo[k] = x; if (x > hi[k]) hi[k] = x; }
    V3Put(&bin, m->pos, m->nv * 12);
    size_t nrmOff = bin.n;
    for (size_t v = 0; v < m->nv; v++) {
        float n[3] = { m->nrm[v * 4] / 127.f, m->nrm[v * 4 + 1] / 127.f, m->nrm[v * 4 + 2] / 127.f };
        float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (l < 1e-6f) { n[0] = 0; n[1] = 1; n[2] = 0; } else { n[0] /= l; n[1] /= l; n[2] /= l; }
        V3Put(&bin, n, 12);
    }
    size_t uvOff = bin.n;
    if (haveUv) V3Put(&bin, m->uv, m->nv * 8);
    size_t colOff = bin.n;
    if (terr) for (size_t v = 0; v < m->nv; v++) { unsigned char c[4] = { m->col[v * 4], m->col[v * 4 + 1], m->col[v * 4 + 2], 255 }; V3Put(&bin, c, 4); }
    size_t idxOff = bin.n;
    for (size_t t = 0; t < nt; t++) V3Put(&bin, g.t4 + t * 4, 12);
    size_t *imgOff = (size_t *)calloc(g.npng + 1, sizeof(size_t));
    for (int i = 0; i < g.npng && imgOff; i++) {
        while (bin.n % 4) { unsigned char z = 0; V3Put(&bin, &z, 1); }
        imgOff[i] = bin.n; if (g.png[i]) V3Put(&bin, g.png[i], g.pngN[i]);
    }
    while (bin.n % 4) { unsigned char z = 0; V3Put(&bin, &z, 1); }
    if (bin.fail || !imgOff) { free(bin.p); free(imgOff); V3GroupsFree(&g); swprintf(e->err, 300, L"Out of memory."); return 0; }

    // bufferViews: 0 positions, 1 normals, [uv], [colours], indices, images...
    int view = 2, uvView = haveUv ? view++ : -1, colView = terr ? view++ : -1, idxView = view++, imgView0 = view;
    // accessors: 0 positions, 1 normals, [uv], [colours], then one per group
    int acc = 2, uvAcc = haveUv ? acc++ : -1, colAcc = terr ? acc++ : -1, idxAcc0 = acc;
    int anyScale = 0; for (int i = 0; i < g.n; i++) if (g.tex[i] >= 0 && g.uvs[i] != 1) anyScale = 1;
    V3Buf js = { 0 };
    V3PutF(&js, "{\"asset\":{\"version\":\"2.0\",\"generator\":\"ns2dig - %s\"},", p->isModel ? "model" : p->isTriMesh ? "collision / terrain" : "voxel terrain");
    if (anyScale && haveUv) V3PutS(&js, "\"extensionsUsed\":[\"KHR_texture_transform\"],");
    V3PutS(&js, "\"scene\":0,\"scenes\":[{\"nodes\":[0]}],");
    char title[600]; WideCharToMultiByte(CP_UTF8, 0, e->v->title, -1, title, sizeof title, NULL, NULL);
    V3PutS(&js, "\"nodes\":[{\"mesh\":0,\"name\":"); V3JsonStr(&js, title); V3PutS(&js, "}],");
    V3PutF(&js, "\"meshes\":[{\"name\":\"%s\",\"primitives\":[", p->isModel ? "model" : "terrain");
    for (int i = 0; i < g.n; i++) {
        int tex = haveUv ? g.tex[i] : -1;
        V3PutF(&js, "%s{\"attributes\":{\"POSITION\":0,\"NORMAL\":1", i ? "," : "");
        if (tex >= 0) V3PutF(&js, ",\"TEXCOORD_0\":%d", uvAcc);
        if (terr) V3PutF(&js, ",\"COLOR_0\":%d", colAcc);
        V3PutF(&js, "},\"indices\":%d,\"material\":%d,\"mode\":4}", idxAcc0 + i, i);
    }
    V3PutS(&js, "]}],\"materials\":[");
    for (int i = 0; i < g.n; i++) {
        int id = g.mat[i] >= 0 && g.mat[i] < VOX_MAXMAT ? g.mat[i] : 0;
        int tex = haveUv ? g.tex[i] : -1;
        unsigned char rgb[3]; VoxMatColour(p, id, rgb);
        const char *nmn = id < p->nmat && p->matName[id][0] ? p->matName[id] : "unknown";
        int metal = !terr && (VoxStartsWith(nmn, "Money") || VoxStartsWith(nmn, "DarkGold") || VoxStartsWith(nmn, "Iron") || VoxStartsWith(nmn, "ElectricIron"));
        char nm2[160]; V3GroupName(e, &g, i, nm2, sizeof nm2);
        // terrain: drawn from both sides, as in the window; water a little see-through
        const char *ds = terr ? "true" : (tex >= 0 && g.palpha[tex]) ? "true" : "false";
        char alpha[80] = "";
        if (g.blend[i]) snprintf(alpha, sizeof alpha, ",\"alphaMode\":\"BLEND\"");
        else if (tex >= 0 && g.palpha[tex]) snprintf(alpha, sizeof alpha, ",\"alphaMode\":\"MASK\",\"alphaCutoff\":0.5");
        V3PutF(&js, "%s{\"name\":", i ? "," : ""); V3JsonStr(&js, nm2);
        if (tex >= 0) {
            V3PutF(&js, ",\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":%d", tex);
            if (g.uvs[i] != 1) V3PutF(&js, ",\"extensions\":{\"KHR_texture_transform\":{\"scale\":[%g,%g]}}", g.uvs[i], g.uvs[i]);
            V3PutF(&js, "},\"metallicFactor\":0,\"roughnessFactor\":0.8}%s,\"doubleSided\":%s}", alpha, ds);
        } else if (terr)                                 // the vertex colours carry the colour
            V3PutF(&js, ",\"pbrMetallicRoughness\":{\"baseColorFactor\":[1,1,1,%s],\"metallicFactor\":0,\"roughnessFactor\":0.9}%s,\"doubleSided\":true}",
                   g.blend[i] ? "0.8" : "1", g.blend[i] ? ",\"alphaMode\":\"BLEND\"" : "");
        else
            V3PutF(&js, ",\"pbrMetallicRoughness\":{\"baseColorFactor\":[%.4f,%.4f,%.4f,1],\"metallicFactor\":%s,\"roughnessFactor\":%s},\"doubleSided\":false}",
                   V3Lin(rgb[0]), V3Lin(rgb[1]), V3Lin(rgb[2]), metal ? "0.8" : "0", metal ? "0.35" : "0.9");
    }
    V3PutS(&js, "],");
    if (haveUv) {
        V3PutS(&js, "\"samplers\":[{\"magFilter\":9729,\"minFilter\":9987,\"wrapS\":10497,\"wrapT\":10497}],\"images\":[");
        for (int i = 0; i < g.npng; i++) {
            V3PutF(&js, "%s{\"bufferView\":%d,\"mimeType\":\"image/png\",\"name\":", i ? "," : "", imgView0 + i); V3JsonStr(&js, g.pname[i]); V3PutS(&js, "}");
        }
        V3PutS(&js, "],\"textures\":[");
        for (int i = 0; i < g.npng; i++) V3PutF(&js, "%s{\"sampler\":0,\"source\":%d}", i ? "," : "", i);
        V3PutS(&js, "],");
    }
    V3PutS(&js, "\"accessors\":[");
    V3PutF(&js, "{\"bufferView\":0,\"componentType\":5126,\"count\":%zu,\"type\":\"VEC3\",\"min\":[%.9g,%.9g,%.9g],\"max\":[%.9g,%.9g,%.9g]},",
           m->nv, (double)lo[0], (double)lo[1], (double)lo[2], (double)hi[0], (double)hi[1], (double)hi[2]);   // exact float values
    V3PutF(&js, "{\"bufferView\":1,\"componentType\":5126,\"count\":%zu,\"type\":\"VEC3\"}", m->nv);
    if (haveUv) V3PutF(&js, ",{\"bufferView\":%d,\"componentType\":5126,\"count\":%zu,\"type\":\"VEC2\"}", uvView, m->nv);
    if (terr) V3PutF(&js, ",{\"bufferView\":%d,\"componentType\":5121,\"normalized\":true,\"count\":%zu,\"type\":\"VEC4\"}", colView, m->nv);
    for (int i = 0; i < g.n; i++)
        V3PutF(&js, ",{\"bufferView\":%d,\"byteOffset\":%zu,\"componentType\":5125,\"count\":%zu,\"type\":\"SCALAR\"}", idxView, g.start[i] * 12, g.count[i] * 3);
    V3PutF(&js, "],\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":%zu,\"target\":34962},"
                "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu,\"target\":34962}",
           m->nv * 12, nrmOff, m->nv * 12);
    if (haveUv) V3PutF(&js, ",{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu,\"target\":34962}", uvOff, m->nv * 8);
    if (terr) V3PutF(&js, ",{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu,\"target\":34962}", colOff, m->nv * 4);
    V3PutF(&js, ",{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu,\"target\":34963}", idxOff, nt * 12);
    if (haveUv) for (int i = 0; i < g.npng; i++) V3PutF(&js, ",{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}", imgOff[i], g.png[i] ? g.pngN[i] : (size_t)0);
    V3PutF(&js, "],\"buffers\":[{\"byteLength\":%zu}]}", bin.n);
    free(imgOff); V3GroupsFree(&g);
    while (js.n % 4) V3PutS(&js, " ");
    if (js.fail) { free(js.p); free(bin.p); swprintf(e->err, 300, L"Out of memory."); return 0; }

    unsigned long long total = 12 + 8 + js.n + 8 + bin.n;
    if (total >= 0xFFFFFFFFULL) { free(js.p); free(bin.p); swprintf(e->err, 300, L"Too big for a GLB file (over 4 GB) - try Low resolution."); return 0; }
    FILE *f = V3Open(e->path);
    if (!f) { free(js.p); free(bin.p); swprintf(e->err, 300, L"Couldn't create the file."); return 0; }
    uint32_t h[3] = { 0x46546C67u, 2, (uint32_t)total };                 // "glTF", version 2, length
    uint32_t cj[2] = { (uint32_t)js.n, 0x4E4F534Au }, cb[2] = { (uint32_t)bin.n, 0x004E4942u };   // "JSON", "BIN\0"
    fwrite(h, 4, 3, f); fwrite(cj, 4, 2, f); fwrite(js.p, 1, js.n, f); fwrite(cb, 4, 2, f); fwrite(bin.p, 1, bin.n, f);
    free(js.p); free(bin.p);
    int bad = ferror(f); fclose(f);
    if (bad) { swprintf(e->err, 300, L"Writing the file failed (disk full?)."); return 0; }
    return 1;
}

static DWORD V3ExportRun(V3Export *e) {
    VoxMesh m;
    if (!VoxBuildMesh(&e->v->part, &m, e->lod, e->hidden, &e->v->cancel, NULL)) {
        swprintf(e->err, 300, L"Building the surface failed (out of memory?)."); return 0;
    }
    if (!m.ni) { swprintf(e->err, 300, L"Nothing to export - every material is hidden."); VoxFreeMesh(&m); return 0; }
    // (the surface's own winding is already consistent and points outwards - no fixing needed)
    e->tris = m.ni / 3;
    if (m.tmatOut) for (size_t t = 0; t < m.ni / 3; t++) {         // terrain: what went in, by kind (shown when done)
        const char *n = e->v->part.matName[m.tmatOut[t]];
        int k = V3IsWaterMat(n) || !strncmp(n, "Surface:", 8) ? 1 : (!strncmp(n, "Iceberg:", 8) || !strncmp(n, "Cliff:", 6)) ? 2 :
                !strncmp(n, "Stage:", 6) ? 3 : !strncmp(n, "Scenery", 7) || !strncmp(n, "Landmark:", 9) || !strncmp(n, "Object:", 7) ? 4 : e->v->part.terrMat[m.tmatOut[t]] >= 0 ? 0 : 5;
        e->catTris[k]++;
    }
    e->ok = e->fmt == 1 ? V3WriteObj(e, &m) : e->fmt == 2 ? V3WritePly(e, &m) : e->fmt == 4 ? V3WriteGlb(e, &m) : V3WriteStl(e, &m);
    VoxFreeMesh(&m);
    return 0;
}
static DWORD WINAPI V3ExportWorker(LPVOID p) {
    V3Export *e = (V3Export *)p;
    DWORD r = V3ExportRun(e);
    if (e->tpx) { for (int i = 0; i < e->ntpx; i++) free(e->tpx[i]); free(e->tpx); e->tpx = NULL; }
    PostMessageW(e->v->wnd, WM_V3_EXPORTED, 0, (LPARAM)e);
    return r;
}

int UiWritePngFile(const wchar_t *path, const unsigned char *rgba, int w, int h);   // tex_win.c
/* Export PNG: the 3D view exactly as shown, at the window's size */
static void V3SavePng(V3 *v) {
    if (!v->rc || !v->haveMesh) return;
    RECT rc; GetClientRect(v->gl, &rc); int w = rc.right, h = rc.bottom;
    if (w < 1 || h < 1) return;
    unsigned char *px = (unsigned char *)malloc((size_t)w * h * 4), *flip = (unsigned char *)malloc((size_t)w * h * 4);
    if (!px || !flip) { free(px); free(flip); return; }
    V3Render(v); wglMakeCurrent(v->dc, v->rc);
    glFinish(); glReadBuffer(GL_FRONT); glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    for (int y = 0; y < h; y++) memcpy(flip + (size_t)y * w * 4, px + (size_t)(h - 1 - y) * w * 4, (size_t)w * 4);
    for (size_t i = 0; i < (size_t)w * h; i++) flip[i * 4 + 3] = 255;
    free(px);
    wchar_t path[2048]; const wchar_t *t = wcsstr(v->title, L" - "); swprintf(path, 2048, L"%ls", t ? t + 3 : L"view");
    for (wchar_t *q = path; *q; q++) if (wcschr(L"\\/:*?\"<>| ", *q)) *q = L'_';
    { size_t l = wcslen(path); if (l > 120) memmove(path, path + l - 120, 121 * sizeof(wchar_t)); }
    if (V3IsTerrainGrid(v) && v->ovlSel > 0 && v->ovlSel < VOV_COUNT) {          // name the ground layer
        wchar_t g[80]; swprintf(g, 80, L"_%hs", kVovNames[v->ovlSel]);
        for (wchar_t *q = g; *q; q++) if (wcschr(L"\\/:*?\"<>| +", *q)) *q = L'_';
        if (wcslen(path) + wcslen(g) < 2000) wcscat(path, g);
    }
    if (v->batch) {                                       // (.337) batch: no dialog - into the chosen folder
        wchar_t bp[2048]; swprintf(bp, 2048, L"%ls\\%ls.png", g_v3b.dir, path);
        int ok = UiWritePngFile(bp, flip, w, h); free(flip); if (!ok) swprintf(g_v3b.why, 300, L"couldn't write the PNG"); V3BatchFinish(v, ok); return;
    }
    OPENFILENAMEW of; ZeroMemory(&of, sizeof of);
    of.lStructSize = sizeof of; of.hwndOwner = v->wnd; of.lpstrFilter = L"PNG image (*.png)\0*.png\0"; of.lpstrFile = path; of.nMaxFile = 2048;
    of.lpstrDefExt = L"png"; of.lpstrTitle = L"Export PNG (the view as shown)"; of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (GetSaveFileNameW(&of)) {
        if (UiWritePngFile(path, flip, w, h)) { swprintf(v->status, 256, L"Saved the view (%d \x00D7 %d) as %ls", w, h, wcsrchr(path, L'\\') ? wcsrchr(path, L'\\') + 1 : path); V3UpdateInfo(v); }
        else MessageBoxW(v->wnd, L"Saving the PNG failed.", L"Export PNG", MB_ICONWARNING);
    }
    free(flip);
}
/* Export PNG (all): the whole model seen from the angle you're looking at it (only the angle - not where the camera is or
   how far you've zoomed: .252 kept the camera, and zoomed in, perspective made the model small), drawn flat (orthographic),
   cropped to what's actually drawn, filling a large image (8192 pixels on its long side). Drawn in window-sized tiles off
   screen (not swapped) and joined. Hidden entries and the top cut are left out as in the view. */
static void V3SavePngAll(V3 *v) {
    if (!v->rc || !v->haveMesh) return;
    if (v->walk) { MessageBoxW(v->wnd, L"PNG (all) works in the normal 3D view - untick Walk the world first.", L"PNG (all)", MB_ICONINFORMATION); return; }
    RECT rc; GetClientRect(v->gl, &rc); int w = rc.right, h = rc.bottom;
    if (w < 16 || h < 16) return;
    float bmin[3], bmax[3]; memcpy(bmin, v->bmin, sizeof bmin); memcpy(bmax, v->bmax, sizeof bmax);
    if (v->cutPos < 1000) bmax[1] = bmin[1] + (bmax[1] - bmin[1]) * v->cutPos / 1000.0f;
    double cp = cos(v->pitch * 3.14159265358979 / 180), sp = sin(v->pitch * 3.14159265358979 / 180);
    double cy = cos(v->yaw * 3.14159265358979 / 180), sy = sin(v->yaw * 3.14159265358979 / 180);
    double l = 1e30, r = -1e30, b = 1e30, t = -1e30, zmin = 1e30, zmax = -1e30, dist = v->dist;
    for (int k = 0; k < 8; k++) {                       // the box's corners as the view turns them (yaw, then pitch; plus the pan)
        double x = k & 1 ? bmax[0] : bmin[0], y = k & 2 ? bmax[1] : bmin[1], z = k & 4 ? bmax[2] : bmin[2];
        double x1 = x * cy + z * sy, z1 = -x * sy + z * cy, y2 = y * cp - z1 * sp, z2 = y * sp + z1 * cp;
        double ex = x1 + v->panx, ey = y2 + v->pany, ez = z2 - dist;
        if (ex < l) l = ex; if (ex > r) r = ex; if (ey < b) b = ey; if (ey > t) t = ey; if (ez < zmin) zmin = ez; if (ez > zmax) zmax = ez;
    }
    double zm = (zmax - zmin) * 0.01 + 1, nearp = -zmax - zm, farp = -zmin + zm;
    if (!(r > l) || !(t > b)) return;
    float oldPan[2] = { v->panx, v->pany };
    {   // a first, window-sized pass of the whole box: where something is actually drawn (the depth isn't the far end) - the crop
        float *dep = (float *)malloc((size_t)w * h * sizeof(float));
        if (dep) {
            v->tileOn = 1; v->noSwap = 1;
            v->tileF[0] = l; v->tileF[1] = r; v->tileF[2] = b; v->tileF[3] = t; v->tileF[4] = nearp; v->tileF[5] = farp;
            V3Render(v); wglMakeCurrent(v->dc, v->rc); glFinish();
            glReadBuffer(GL_BACK); glPixelStorei(GL_PACK_ALIGNMENT, 1); glReadPixels(0, 0, w, h, GL_DEPTH_COMPONENT, GL_FLOAT, dep);
            int x0 = w, x1 = -1, y0 = h, y1 = -1;
            for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++) if (dep[(size_t)yy * w + xx] < 0.99999f) {
                if (xx < x0) x0 = xx; if (xx > x1) x1 = xx; if (yy < y0) y0 = yy; if (yy > y1) y1 = yy;
            }
            if (x1 >= x0 && y1 >= y0) {
                double nl = l + (r - l) * (x0 - 1) / w, nr = l + (r - l) * (x1 + 2) / w, nb = b + (t - b) * (y0 - 1) / h, nt = b + (t - b) * (y1 + 2) / h;
                l = nl > l ? nl : l; r = nr < r ? nr : r; b = nb > b ? nb : b; t = nt < t ? nt : t;
            }
            v->tileOn = 0; v->noSwap = 0; free(dep);
        }
    }
    double mw = (r - l) * 0.01, mh = (t - b) * 0.01; l -= mw; r += mw; b -= mh; t += mh;
    int W, H; const int LONG = 8192;
    if (r - l >= t - b) { W = LONG; H = (int)(LONG * (t - b) / (r - l) + 0.5); } else { H = LONG; W = (int)(LONG * (r - l) / (t - b) + 0.5); }
    if (W < 16) W = 16; if (H < 16) H = 16;
    unsigned char *big = (unsigned char *)malloc((size_t)W * H * 4), *tile = (unsigned char *)malloc((size_t)w * h * 4);
    if (!big || !tile) { free(big); free(tile); MessageBoxW(v->wnd, L"Not enough memory for the large image.", L"PNG (all)", MB_ICONWARNING); V3Render(v); return; }
    HCURSOR oc = SetCursor(LoadCursor(NULL, IDC_WAIT));
    v->tileOn = 1; v->noSwap = 1;
    for (int ty = 0; ty * h < H; ty++) for (int tx = 0; tx * w < W; tx++) {
        v->tileF[0] = l + (r - l) * (double)(tx * w) / W; v->tileF[1] = l + (r - l) * (double)((tx + 1) * w) / W;
        v->tileF[3] = t - (t - b) * (double)(ty * h) / H; v->tileF[2] = t - (t - b) * (double)((ty + 1) * h) / H;   // (rows from the top)
        v->tileF[4] = nearp; v->tileF[5] = farp;
        V3Render(v); wglMakeCurrent(v->dc, v->rc);
        glFinish(); glReadBuffer(GL_BACK); glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, tile);
        for (int yy = 0; yy < h; yy++) {                // (GL rows are bottom-up)
            int oy = ty * h + yy; if (oy >= H) break;
            int cw = W - tx * w < w ? W - tx * w : w;
            memcpy(big + ((size_t)oy * W + (size_t)tx * w) * 4, tile + (size_t)(h - 1 - yy) * w * 4, (size_t)cw * 4);
        }
    }
    v->tileOn = 0; v->noSwap = 0; v->panx = oldPan[0]; v->pany = oldPan[1];
    V3Render(v);
    free(tile);
    for (size_t i = 0; i < (size_t)W * H; i++) big[i * 4 + 3] = 255;
    SetCursor(oc);
    wchar_t path[2048]; const wchar_t *tt = wcsstr(v->title, L" - "); swprintf(path, 2048, L"%ls_all", tt ? tt + 3 : L"view");
    for (wchar_t *q = path; *q; q++) if (wcschr(L"\\/:*?\"<>| ", *q)) *q = L'_';
    { size_t ln = wcslen(path); if (ln > 120) memmove(path, path + ln - 120, 121 * sizeof(wchar_t)); }
    if (v->batch) {                                       // (.337) batch: no dialog - into the chosen folder
        wchar_t bp[2048]; swprintf(bp, 2048, L"%ls\\%ls.png", g_v3b.dir, path);
        oc = SetCursor(LoadCursor(NULL, IDC_WAIT)); int ok = UiWritePngFile(bp, big, W, H); SetCursor(oc);
        free(big); if (!ok) swprintf(g_v3b.why, 300, L"couldn't write the PNG"); V3BatchFinish(v, ok); return;
    }
    OPENFILENAMEW of; ZeroMemory(&of, sizeof of);
    of.lStructSize = sizeof of; of.hwndOwner = v->wnd; of.lpstrFilter = L"PNG image (*.png)\0*.png\0"; of.lpstrFile = path; of.nMaxFile = 2048;
    of.lpstrDefExt = L"png"; of.lpstrTitle = L"PNG (all): the whole model, large"; of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (GetSaveFileNameW(&of)) {
        oc = SetCursor(LoadCursor(NULL, IDC_WAIT));
        int ok = UiWritePngFile(path, big, W, H);
        SetCursor(oc);
        if (ok) { swprintf(v->status, 256, L"Saved the whole model (%d \x00D7 %d) as %ls", W, H, wcsrchr(path, L'\\') ? wcsrchr(path, L'\\') + 1 : path); V3UpdateInfo(v); }
        else MessageBoxW(v->wnd, L"Saving the PNG failed.", L"PNG (all)", MB_ICONWARNING);
    }
    free(big);
}
/* Height map (MKW terrain, user 30 Nov): the whole world's heights stitched from every .hght tile into one 16-bit
   greyscale PNG - the game's own values (0-65535 = 0 to the .tscb's height range, 2000), row 0 = the smallest z, column
   0 = the smallest x. Squares painted big to small, each sampled bilinearly (as the 3D view does), only the levels that
   are fine enough for the size; worked and written a band of rows at a time (a few hundred MB at most), the PNG's
   deflate stream made block by block across the bands. Beside it a .txt: size, units a pixel, the corners' game
   coordinates, the height scale. Pixels no square covers: 0. */
typedef struct V3HmJob {
    wchar_t tscb[4096], out[2048]; int G; HWND wnd; volatile long cancel, prog; int ok; wchar_t err[200];
    float ws, mh, wx0, wz0, big;
    // "Ground + everything shown" (user 30 Nov): a copy of the shown triangles (not the ground's own, not areas /
    // markers) in the view's part coordinates (x / z = game + half); their tops raise the ground's heights
    int withObj; float *ov; uint32_t *oi; size_t nov, noi; float half; long clipped;
    // DKB layer maps (user 02:29): the shown triangles' tops, rasterised from above over the terrain fields' extent
    int dkb, W, H; float x0, z0, mpp, ymin, ymax; size_t hit;
} V3HmJob;
typedef struct { float x, z, s; char name[24]; } V3HmArea;
static V3HmArea *V3TscbAreas(const wchar_t *path, int *nOut, float *ws, float *mh, float *big, float *wx0, float *wz0, float *minS) {
    size_t n; unsigned char *b = VoxReadFile(path, &n); *nOut = 0;
    if (!b) return NULL;
    if (n < 0x80 || memcmp(b, "TSCB", 4)) { free(b); return NULL; }
    memcpy(ws, b + 0x10, 4); memcpy(mh, b + 0x14, 4);
    if (!(*ws > 0 && *ws < 1e6f)) *ws = 250; if (!(*mh > 0 && *mh < 1e6f)) *mh = 2000;
    uint32_t na = TrRd32(b + 0x38); if (na > 200000) na = 200000;
    size_t A = 0x78 + (size_t)TrRd32(b + 0x78);
    V3HmArea *ar = (V3HmArea *)calloc(na + 1, sizeof(V3HmArea)); int k2 = 0; *big = 0; *minS = 1e30f;
    for (uint32_t i = 0; ar && i < na; i++) {
        if (A + 4 * i + 4 > n) break;
        size_t o = A + 4 * i + TrRd32(b + A + 4 * i); if (o + 0x64 > n) break;
        V3HmArea *t = &ar[k2]; memcpy(&t->x, b + o, 4); memcpy(&t->z, b + o + 4, 4); memcpy(&t->s, b + o + 8, 4);
        size_t no = o + 0x60 + TrRd32(b + o + 0x60); int k = 0;
        while (no + k < n && b[no + k] && k < 23) { t->name[k] = (char)b[no + k]; k++; } t->name[k] = 0;
        if (!(t->s > 0) || !k) continue;
        if (t->s > *big) { *big = t->s; *wx0 = t->x - t->s / 2; *wz0 = t->z - t->s / 2; }
        if (t->s < *minS) *minS = t->s;
        k2++;
    }
    free(b); *nOut = k2; return ar;
}
// one deflate block (fixed Huffman, LZ77 within this block) into o; the caller writes o's whole bytes out
static int V3DeflBlock(BitOut *o, const unsigned char *in, size_t n, int final, int *head, int *prev) {
    for (int i = 0; i < (1 << ZHBITS); i++) head[i] = -1;
    PutBits(o, final ? 1 : 0, 1); PutBits(o, 1, 2);
    size_t i = 0;
    #define ZH2(p) ((((unsigned)in[p] << 11) ^ ((unsigned)in[(p) + 1] << 5) ^ in[(p) + 2] ^ ((unsigned)in[(p) + 1] >> 3)) & ((1u << ZHBITS) - 1))
    while (i < n && !o->fail) {
        size_t best = 0, bdist = 0;
        if (i + 2 < n) {
            unsigned h = ZH2(i); int cand = head[h], chain = 32; size_t maxl = n - i < 258 ? n - i : 258;
            while (cand >= 0 && chain--) {
                size_t d = i - (size_t)cand; if (d > 32768) break;
                if (in[cand + best] == in[i + best] && in[cand] == in[i]) {
                    size_t l = 0; while (l < maxl && in[cand + l] == in[i + l]) l++;
                    if (l > best) { best = l; bdist = d; if (l == maxl) break; }
                }
                int pc = prev[cand & 32767]; if (pc >= cand) break; cand = pc;
            }
            prev[i & 32767] = head[h]; head[h] = (int)i;
        }
        if (best >= 3) {
            PutMatch(o, (int)best, (int)bdist);
            for (size_t q = 1; q < best; q++) { size_t j = i + q; if (j + 2 < n) { unsigned h = ZH2(j); prev[j & 32767] = head[h]; head[h] = (int)j; } }
            i += best;
        } else { PutLit(o, in[i]); i++; }
    }
    #undef ZH2
    PutLit(o, 256);
    if (final && o->bits) PutBits(o, 0, 8 - o->bits);
    return !o->fail;
}
static int V3PngChunk(FILE *f, const char *type, const unsigned char *d, size_t n) {
    unsigned char hd[8] = { (unsigned char)(n >> 24), (unsigned char)(n >> 16), (unsigned char)(n >> 8), (unsigned char)n, (unsigned char)type[0], (unsigned char)type[1], (unsigned char)type[2], (unsigned char)type[3] };
    fwrite(hd, 1, 8, f); if (n) fwrite(d, 1, n, f);
    DWORD c = 0xFFFFFFFFu; for (int i = 4; i < 8; i++) c = g_crcTab[(c ^ hd[i]) & 0xFF] ^ (c >> 8);
    for (size_t i = 0; i < n; i++) c = g_crcTab[(c ^ d[i]) & 0xFF] ^ (c >> 8);
    c ^= 0xFFFFFFFFu; unsigned char cc[4] = { (unsigned char)(c >> 24), (unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c };
    fwrite(cc, 1, 4, f); return !ferror(f);
}
static DWORD WINAPI V3HmWorker(LPVOID arg) {
    V3HmJob *j = (V3HmJob *)arg;
    static int crcReady = 0; if (!crcReady) { CrcInit(); crcReady = 1; }
    int na = 0; float ws, mh, big, wx0 = 0, wz0 = 0, minS;
    V3HmArea *ar = V3TscbAreas(j->tscb, &na, &ws, &mh, &big, &wx0, &wz0, &minS);
    if (!ar || !na) { free(ar); swprintf(j->err, 200, L"The .tscb couldn't be read."); PostMessageW(j->wnd, WM_V3_HMAPDONE, 0, (LPARAM)j); return 0; }
    j->ws = ws; j->mh = mh; j->wx0 = wx0; j->wz0 = wz0; j->big = big;
    int G = j->G; float rs = big, gpu = G / rs, minLv = rs * 256.0f / G * 0.999f;
    wchar_t dir[4096]; swprintf(dir, 4096, L"%ls", j->tscb); { size_t L = wcslen(dir); if (L > 5 && dir[L - 5] == L'.') dir[L - 5] = 0; }
    int band = (int)(((size_t)96 << 20) / ((size_t)G * 2)); if (band < 16) band = 16; if (band > G) band = G;
    uint16_t *bh = (uint16_t *)malloc((size_t)band * G * 2), *h = (uint16_t *)malloc(257 * 257 * 2);
    size_t rawN = (size_t)band * ((size_t)G * 2 + 1); unsigned char *raw = (unsigned char *)malloc(rawN);
    int *head = (int *)malloc(sizeof(int) << ZHBITS), *prev = (int *)malloc(sizeof(int) * 32768);
    FILE *f = _wfopen(j->out, L"wb");
    BitOut o = { 0 }; uint32_t a1 = 1, a2 = 0; int ok = 1;
    // with objects: an 8-bit mask beside it (255 = an object's top, 0 = the ground) - its own file and deflate stream
    wchar_t mp[2100]; FILE *mf = NULL; BitOut mo = { 0 }; uint32_t m1 = 1, m2 = 0; unsigned char *mk = NULL, *mraw = NULL;
    if (j->withObj) {
        swprintf(mp, 2100, L"%ls", j->out); wchar_t *dot = wcsrchr(mp, L'.'); if (dot) *dot = 0; wcscat(mp, L"_objects.png");
        mf = _wfopen(mp, L"wb"); mk = (unsigned char *)malloc((size_t)band * G); mraw = (unsigned char *)malloc((size_t)band * ((size_t)G + 1));
        if (!mf || !mk || !mraw) ok = 0;
    }
    if (!bh || !h || !raw || !head || !prev || !f) { ok = 0; swprintf(j->err, 200, f ? L"Out of memory." : L"The file couldn't be written."); }
    if (ok) {
        static const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 }; fwrite(sig, 1, 8, f);
        unsigned char ih[13] = { (unsigned char)(G >> 24), (unsigned char)(G >> 16), (unsigned char)(G >> 8), (unsigned char)G,
                                 (unsigned char)(G >> 24), (unsigned char)(G >> 16), (unsigned char)(G >> 8), (unsigned char)G, 16, 0, 0, 0, 0 };
        V3PngChunk(f, "IHDR", ih, 13);
        static const unsigned char zh[2] = { 0x78, 0x01 }; V3PngChunk(f, "IDAT", zh, 2);
        if (mf) { fwrite(sig, 1, 8, mf); ih[8] = 8; V3PngChunk(mf, "IHDR", ih, 13); V3PngChunk(mf, "IDAT", zh, 2); }
    }
    for (int Y0 = 0; ok && Y0 < G && !j->cancel; Y0 += band) {
        int Y1 = Y0 + band < G ? Y0 + band : G, BH = Y1 - Y0;
        memset(bh, 0, (size_t)BH * G * 2);
        float bz0 = wz0 + (float)Y0 / gpu, bz1 = wz0 + (float)Y1 / gpu;
        for (float lv = big; lv >= minLv && !j->cancel; lv /= 2)
            for (int i = 0; i < na && !j->cancel; i++) {
                V3HmArea *t = &ar[i]; if (fabsf(t->s - lv) > lv * 1e-3f) continue;
                float tx0 = t->x - t->s / 2, tz0 = t->z - t->s / 2;
                if (tz0 >= bz1 || tz0 + t->s <= bz0) continue;
                int X0 = (int)ceilf((tx0 - wx0) * gpu - 0.5f), X1 = (int)floorf((tx0 + t->s - wx0) * gpu - 0.5f);
                int Z0 = (int)ceilf((tz0 - wz0) * gpu - 0.5f), Z1 = (int)floorf((tz0 + t->s - wz0) * gpu - 0.5f);
                if (X0 < 0) X0 = 0; if (X1 > G - 1) X1 = G - 1; if (Z0 < Y0) Z0 = Y0; if (Z1 > Y1 - 1) Z1 = Y1 - 1;
                if (X0 > X1 || Z0 > Z1) continue;
                wchar_t fp[4200]; swprintf(fp, 4200, L"%ls\\%hs.hght", dir, t->name);
                size_t fn; unsigned char *fb = VoxReadFile(fp, &fn);
                size_t dn = 0; unsigned char *d = fb ? TarbUnpack(fb, fn, &dn) : NULL; free(fb);
                if (!d || !TarbHeights(d, dn, h)) { free(d); continue; }
                free(d);
                float spu = 256.0f / t->s;
                for (int Z = Z0; Z <= Z1; Z++) {
                    float fz = (wz0 + (Z + 0.5f) / gpu - tz0) * spu; if (fz < 0) fz = 0; if (fz > 256) fz = 256;
                    int iz = (int)fz; if (iz > 255) iz = 255; float az = fz - iz;
                    uint16_t *row = bh + (size_t)(Z - Y0) * G;
                    for (int X = X0; X <= X1; X++) {
                        float fx = (wx0 + (X + 0.5f) / gpu - tx0) * spu; if (fx < 0) fx = 0; if (fx > 256) fx = 256;
                        int ix = (int)fx; if (ix > 255) ix = 255; float ax = fx - ix;
                        const uint16_t *r0 = h + iz * 257 + ix, *r1 = r0 + 257;
                        float hv = (r0[0] * (1 - ax) + r0[1] * ax) * (1 - az) + (r1[0] * (1 - ax) + r1[1] * ax) * az;
                        row[X] = (uint16_t)(hv + 0.5f);
                    }
                }
            }
        if (j->withObj && j->ov) {                            // the shown things' tops: each triangle at the pixel centres inside it
            memset(mk, 0, (size_t)BH * G);
            float sc = 65535.0f / mh;
            for (size_t t = 0; t + 2 < j->noi && !j->cancel; t += 3) {
                float P[3][3];
                for (int c = 0; c < 3; c++) { const float *q = j->ov + (size_t)j->oi[t + c] * 3;
                    P[c][0] = ((q[0] - j->half) / ws - wx0) * gpu - 0.5f; P[c][2] = ((q[2] - j->half) / ws - wz0) * gpu - 0.5f; P[c][1] = q[1] * sc; }
                float mnz = fminf(P[0][2], fminf(P[1][2], P[2][2])), mxz = fmaxf(P[0][2], fmaxf(P[1][2], P[2][2]));
                if (mxz < Y0 - 1 || mnz > Y1) continue;
                float mnx = fminf(P[0][0], fminf(P[1][0], P[2][0])), mxx = fmaxf(P[0][0], fmaxf(P[1][0], P[2][0]));
                int xa = (int)ceilf(mnx), xb = (int)floorf(mxx), za = (int)ceilf(mnz), zb = (int)floorf(mxz);
                float den = (P[1][2] - P[2][2]) * (P[0][0] - P[2][0]) + (P[2][0] - P[1][0]) * (P[0][2] - P[2][2]);
                int hitAny = 0;
                if (xa <= xb && za <= zb && fabsf(den) > 1e-12f) {
                    if (xa < 0) xa = 0; if (xb > G - 1) xb = G - 1; if (za < Y0) za = Y0; if (zb > Y1 - 1) zb = Y1 - 1;
                    for (int Z = za; Z <= zb; Z++) for (int X = xa; X <= xb; X++) {
                        float a = ((P[1][2] - P[2][2]) * (X - P[2][0]) + (P[2][0] - P[1][0]) * (Z - P[2][2])) / den;
                        float b = ((P[2][2] - P[0][2]) * (X - P[2][0]) + (P[0][0] - P[2][0]) * (Z - P[2][2])) / den, c = 1 - a - b;
                        if (a < -1e-4f || b < -1e-4f || c < -1e-4f) continue;
                        hitAny = 1;
                        float y = a * P[0][1] + b * P[1][1] + c * P[2][1]; if (y > 65535) { y = 65535; j->clipped++; } if (y < 0) y = 0;
                        size_t gi = (size_t)(Z - Y0) * G + X;
                        if ((uint16_t)(y + 0.5f) > bh[gi]) { bh[gi] = (uint16_t)(y + 0.5f); mk[gi] = 255; }
                    }
                }
                if (!hitAny) for (int c = 0; c < 3; c++) {      // (smaller than a pixel: its corners, at their nearest pixels)
                    int X = (int)floorf(P[c][0] + 0.5f), Z = (int)floorf(P[c][2] + 0.5f);
                    if (X < 0 || X >= G || Z < Y0 || Z >= Y1) continue;
                    float y = P[c][1]; if (y > 65535) y = 65535; if (y < 0) y = 0;
                    size_t gi = (size_t)(Z - Y0) * G + X;
                    if ((uint16_t)(y + 0.5f) > bh[gi]) { bh[gi] = (uint16_t)(y + 0.5f); mk[gi] = 255; }
                }
            }
        }
        // rows -> PNG (filter Sub, 2 bytes a pixel, big-endian), one deflate block for the band
        size_t rn = 0;
        for (int r = 0; r < BH; r++) {
            const uint16_t *row = bh + (size_t)r * G; raw[rn++] = 1;
            unsigned char p0 = 0, p1 = 0;
            for (int x = 0; x < G; x++) { unsigned char hi = (unsigned char)(row[x] >> 8), lo = (unsigned char)row[x]; raw[rn++] = (unsigned char)(hi - p0); raw[rn++] = (unsigned char)(lo - p1); p0 = hi; p1 = lo; }
        }
        for (size_t i = 0; i < rn; ) { size_t e = i + 5552 < rn ? i + 5552 : rn; for (; i < e; i++) { a1 += raw[i]; a2 += a1; } a1 %= 65521; a2 %= 65521; }
        int last = Y1 >= G;
        if (!V3DeflBlock(&o, raw, rn, last, head, prev)) { ok = 0; swprintf(j->err, 200, L"Out of memory."); break; }
        if (last) { BoGrow(&o, 4); if (!o.fail) { o.p[o.n++] = (unsigned char)(a2 >> 8); o.p[o.n++] = (unsigned char)a2; o.p[o.n++] = (unsigned char)(a1 >> 8); o.p[o.n++] = (unsigned char)a1; } }
        if (o.n && !V3PngChunk(f, "IDAT", o.p, o.n)) { ok = 0; swprintf(j->err, 200, L"The file couldn't be written (disk full?)."); break; }
        o.n = 0;
        if (mf) {                                          // the mask's rows (filter none - it's mostly runs)
            size_t mn = 0;
            for (int r = 0; r < BH; r++) { mraw[mn++] = 0; memcpy(mraw + mn, mk + (size_t)r * G, (size_t)G); mn += (size_t)G; }
            for (size_t i = 0; i < mn; ) { size_t e = i + 5552 < mn ? i + 5552 : mn; for (; i < e; i++) { m1 += mraw[i]; m2 += m1; } m1 %= 65521; m2 %= 65521; }
            if (!V3DeflBlock(&mo, mraw, mn, last, head, prev)) { ok = 0; swprintf(j->err, 200, L"Out of memory."); break; }
            if (last) { BoGrow(&mo, 4); if (!mo.fail) { mo.p[mo.n++] = (unsigned char)(m2 >> 8); mo.p[mo.n++] = (unsigned char)m2; mo.p[mo.n++] = (unsigned char)(m1 >> 8); mo.p[mo.n++] = (unsigned char)m1; } }
            if (mo.n && !V3PngChunk(mf, "IDAT", mo.p, mo.n)) { ok = 0; swprintf(j->err, 200, L"The file couldn't be written (disk full?)."); break; }
            mo.n = 0;
        }
        j->prog = (long)((double)Y1 * 1000 / G);
    }
    if (ok && !j->cancel) { V3PngChunk(f, "IEND", NULL, 0); if (ferror(f)) { ok = 0; swprintf(j->err, 200, L"The file couldn't be written (disk full?)."); } }
    if (ok && !j->cancel && mf) { V3PngChunk(mf, "IEND", NULL, 0); if (ferror(mf)) { ok = 0; swprintf(j->err, 200, L"The file couldn't be written (disk full?)."); } }
    if (f) fclose(f);
    if (mf) fclose(mf);
    if ((!ok || j->cancel) && f) _wremove(j->out);
    if ((!ok || j->cancel) && mf) _wremove(mp);
    if (!ok && !j->err[0]) swprintf(j->err, 200, L"Out of memory, or the file couldn't be written.");
    if (ok && !j->cancel) {                                // the notes beside it
        wchar_t tp[2100]; swprintf(tp, 2100, L"%ls", j->out); wchar_t *dot = wcsrchr(tp, L'.'); if (dot) *dot = 0; wcscat(tp, L".txt");
        FILE *tf = _wfopen(tp, L"w");
        if (tf) {
            double upp = (double)big * ws / G;
            fprintf(tf, "Height map from %ls\n%d x %d pixels, 16-bit greyscale, the game's own height values.\n", j->tscb, G, G);
            fprintf(tf, "Height: value / 65535 x %.1f units (0 = 0, 65535 = %.1f).\n", mh, mh);
            fprintf(tf, "%.4f units a pixel (the .tscb's world scale %.1f).\n", upp, ws);
            fprintf(tf, "Column 0 = the smallest x, row 0 = the smallest z; each pixel is sampled at its centre.\n");
            fprintf(tf, "Corners (game coordinates, x / z): left edge x %.1f, right edge x %.1f, top edge z %.1f, bottom edge z %.1f.\n", wx0 * ws, (wx0 + big) * ws, wz0 * ws, (wz0 + big) * ws);
            fprintf(tf, "Pixels no terrain square covers: 0.\n");
            if (j->withObj) {
                fprintf(tf, "Ground + everything shown: the top of every model shown in the 3D view when saved (cliffs, buildings, trees, water...; not areas or markers) raises the ground's height where it's higher.\n");
                fprintf(tf, "Beside it, *_objects.png (8-bit): 255 where the height comes from a model, 0 where it's the ground.\n");
                if (j->clipped) fprintf(tf, "Some models are higher than the height range (e.g. Rainbow Road): those pixels are 65535.\n");
            }
            fclose(tf);
        }
    }
    j->ok = ok && !j->cancel;
    free(ar); free(bh); free(h); free(raw); free(head); free(prev); xfree(o.p); xfree(mo.p); free(mk); free(mraw);
    PostMessageW(j->wnd, WM_V3_HMAPDONE, 0, (LPARAM)j);
    return 0;
}
/* DKB layer maps: a height map of what's drawn, seen from straight above - each pixel the highest surface there (so
   caves and overhangs show their roof / top). Over the terrain fields' extent (x / z), 16-bit greyscale: 1..65535 from
   the lowest to the highest height found, 0 where nothing is drawn; a .txt beside it gives the heights and corners. */
static int V3PngGrey16(const wchar_t *path, int W, int H, const uint16_t *px, volatile long *cancel, volatile long *prog) {
    static int crcReady = 0; if (!crcReady) { CrcInit(); crcReady = 1; }
    FILE *f = _wfopen(path, L"wb"); if (!f) return 0;
    int band = (int)(((size_t)32 << 20) / ((size_t)W * 2 + 1)); if (band < 1) band = 1; if (band > H) band = H;
    size_t rawN = (size_t)band * ((size_t)W * 2 + 1); unsigned char *raw = (unsigned char *)malloc(rawN);
    int *head = (int *)malloc(sizeof(int) << ZHBITS), *prev = (int *)malloc(sizeof(int) * 32768);
    BitOut o = { 0 }; uint32_t a1 = 1, a2 = 0; int ok = raw && head && prev;
    if (ok) {
        static const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 }; fwrite(sig, 1, 8, f);
        unsigned char ih[13] = { (unsigned char)(W >> 24), (unsigned char)(W >> 16), (unsigned char)(W >> 8), (unsigned char)W,
                                 (unsigned char)(H >> 24), (unsigned char)(H >> 16), (unsigned char)(H >> 8), (unsigned char)H, 16, 0, 0, 0, 0 };
        V3PngChunk(f, "IHDR", ih, 13);
        static const unsigned char zh[2] = { 0x78, 0x01 }; V3PngChunk(f, "IDAT", zh, 2);
    }
    for (int Y0 = 0; ok && Y0 < H && !*cancel; Y0 += band) {
        int Y1 = Y0 + band < H ? Y0 + band : H; size_t rn = 0;
        for (int r = Y0; r < Y1; r++) {
            const uint16_t *row = px + (size_t)r * W; raw[rn++] = 1; unsigned char p0 = 0, p1 = 0;
            for (int x = 0; x < W; x++) { unsigned char hi = (unsigned char)(row[x] >> 8), lo = (unsigned char)row[x]; raw[rn++] = (unsigned char)(hi - p0); raw[rn++] = (unsigned char)(lo - p1); p0 = hi; p1 = lo; }
        }
        for (size_t i = 0; i < rn; ) { size_t e = i + 5552 < rn ? i + 5552 : rn; for (; i < e; i++) { a1 += raw[i]; a2 += a1; } a1 %= 65521; a2 %= 65521; }
        int last = Y1 >= H;
        if (!V3DeflBlock(&o, raw, rn, last, head, prev)) { ok = 0; break; }
        if (last) { BoGrow(&o, 4); if (!o.fail) { o.p[o.n++] = (unsigned char)(a2 >> 8); o.p[o.n++] = (unsigned char)a2; o.p[o.n++] = (unsigned char)(a1 >> 8); o.p[o.n++] = (unsigned char)a1; } }
        if (o.n && !V3PngChunk(f, "IDAT", o.p, o.n)) { ok = 0; break; }
        o.n = 0; if (prog) *prog = 500 + (long)((double)Y1 * 500 / H);
    }
    if (ok && !*cancel) { V3PngChunk(f, "IEND", NULL, 0); if (ferror(f)) ok = 0; }
    fclose(f); free(raw); free(head); free(prev); xfree(o.p);
    if (!ok || *cancel) { _wremove(path); return 0; }
    return 1;
}
static DWORD WINAPI V3DkbHmWorker(LPVOID arg) {
    V3HmJob *j = (V3HmJob *)arg; int W = j->W, H = j->H;
    uint16_t *px = (uint16_t *)calloc((size_t)W * H, 2);
    if (!px) { swprintf(j->err, 200, L"Out of memory (try a smaller size)."); PostMessageW(j->wnd, WM_V3_HMAPDONE, 0, (LPARAM)j); return 0; }
    float rng = j->ymax - j->ymin; if (!(rng > 0)) rng = 1; float sc = 65534.0f / rng;
    for (size_t t = 0; t + 2 < j->noi && !j->cancel; t += 3) {
        float P[3][3];
        for (int c = 0; c < 3; c++) { const float *q = j->ov + (size_t)j->oi[t + c] * 3;
            P[c][0] = (q[0] - j->x0) / j->mpp - 0.5f; P[c][2] = (q[2] - j->z0) / j->mpp - 0.5f; P[c][1] = (q[1] - j->ymin) * sc + 1; }
        float mnx = fminf(P[0][0], fminf(P[1][0], P[2][0])), mxx = fmaxf(P[0][0], fmaxf(P[1][0], P[2][0]));
        float mnz = fminf(P[0][2], fminf(P[1][2], P[2][2])), mxz = fmaxf(P[0][2], fmaxf(P[1][2], P[2][2]));
        if (mxx < 0 || mxz < 0 || mnx > W - 1 || mnz > H - 1) continue;
        int xa = (int)ceilf(mnx), xb = (int)floorf(mxx), za = (int)ceilf(mnz), zb = (int)floorf(mxz);
        float den = (P[1][2] - P[2][2]) * (P[0][0] - P[2][0]) + (P[2][0] - P[1][0]) * (P[0][2] - P[2][2]); int hitAny = 0;
        if (xa <= xb && za <= zb && fabsf(den) > 1e-12f) {
            if (xa < 0) xa = 0; if (xb > W - 1) xb = W - 1; if (za < 0) za = 0; if (zb > H - 1) zb = H - 1;
            for (int Z = za; Z <= zb; Z++) for (int X = xa; X <= xb; X++) {
                float a = ((P[1][2] - P[2][2]) * (X - P[2][0]) + (P[2][0] - P[1][0]) * (Z - P[2][2])) / den;
                float b = ((P[2][2] - P[0][2]) * (X - P[2][0]) + (P[0][0] - P[2][0]) * (Z - P[2][2])) / den, c = 1 - a - b;
                if (a < -1e-4f || b < -1e-4f || c < -1e-4f) continue;
                hitAny = 1; float y = a * P[0][1] + b * P[1][1] + c * P[2][1]; if (y > 65535) y = 65535; if (y < 1) y = 1;
                uint16_t u = (uint16_t)(y + 0.5f); size_t gi = (size_t)Z * W + X; if (u > px[gi]) { if (!px[gi]) j->hit++; px[gi] = u; }
            }
        }
        if (!hitAny) for (int c = 0; c < 3; c++) {          // (smaller than a pixel: its corners)
            int X = (int)floorf(P[c][0] + 0.5f), Z = (int)floorf(P[c][2] + 0.5f); if (X < 0 || X >= W || Z < 0 || Z >= H) continue;
            float y = P[c][1]; if (y > 65535) y = 65535; if (y < 1) y = 1;
            uint16_t u = (uint16_t)(y + 0.5f); size_t gi = (size_t)Z * W + X; if (u > px[gi]) { if (!px[gi]) j->hit++; px[gi] = u; }
        }
        if (!((t / 3) & 65535)) j->prog = (long)((double)t * 500 / (j->noi ? j->noi : 1));
    }
    int ok = !j->cancel && V3PngGrey16(j->out, W, H, px, &j->cancel, &j->prog);
    if (!ok && !j->cancel) swprintf(j->err, 200, L"The file couldn't be written (disk full?).");
    free(px);
    if (ok) {
        wchar_t tp[2100]; swprintf(tp, 2100, L"%ls", j->out); wchar_t *dot = wcsrchr(tp, L'.'); if (dot) *dot = 0; wcscat(tp, L".txt");
        FILE *tf = _wfopen(tp, L"w");
        if (tf) {
            fprintf(tf, "Height map of %ls (DKB layer map), seen from straight above.\n", j->tscb);
            fprintf(tf, "%d x %d pixels, 16-bit greyscale, %.3f m a pixel.\n", W, H, j->mpp);
            fprintf(tf, "%s\n", j->withObj ? "Everything shown in the 3D view when saved (terrain, objects, models, water...; not markers or grey boxes)." : "The terrain only: the voxel fields and the voxel parts drawn into them (the Material entries shown).");
            fprintf(tf, "Each pixel is the HIGHEST surface there: caves and overhangs show their roof or top, not the floor below.\n");
            fprintf(tf, "Height: 0 = nothing drawn; 1..65535 = %.3f .. %.3f m (height = %.3f + (value - 1) / 65534 x %.3f).\n", j->ymin, j->ymax, j->ymin, j->ymax - j->ymin);
            fprintf(tf, "Column 0 = the smallest x, row 0 = the smallest z; each pixel is sampled at its centre.\n");
            fprintf(tf, "Edges (game coordinates): left x %.1f, right x %.1f, top z %.1f, bottom z %.1f.\n", j->x0, j->x0 + W * j->mpp, j->z0, j->z0 + H * j->mpp);
            fprintf(tf, "Pixels with a surface: %zu of %zu.\n", j->hit, (size_t)W * H);
            fclose(tf);
        }
    }
    j->ok = ok;
    PostMessageW(j->wnd, WM_V3_HMAPDONE, 0, (LPARAM)j);
    return 0;
}
static void V3DkbHeightMap(V3 *v) {
    VoxPart *p = &v->part;
    if (!v->partOk || v->loading || !p->tv || !(v->dkbFieldHi[0] > v->dkbFieldLo[0])) { MessageBoxW(v->wnd, L"Wait for the layer to finish loading first.", L"Height map", MB_ICONINFORMATION); return; }
    float ex = v->dkbFieldHi[0] - v->dkbFieldLo[0], ez = v->dkbFieldHi[2] - v->dkbFieldLo[2];
    static const float mp[4] = { 1.0f, 0.5f, 0.25f, 0.125f }; HMENU m = CreatePopupMenu();
    for (int w2 = 0; w2 < 2; w2++) {
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, w2 ? L"Everything shown (terrain, objects, models, water):" : L"Terrain only (the voxel fields - the Material entries shown):");
        for (int i = 0; i < 4; i++) {
            int W = (int)ceilf(ex / mp[i]), H = (int)ceilf(ez / mp[i]); if (W > 16384 || H > 16384) continue;
            wchar_t t[200]; swprintf(t, 200, L"    %d \x00D7 %d (%.3g m a pixel)%ls", W, H, mp[i], (double)W * H > 64e6 ? L" - slow, large" : L"");
            AppendMenuW(m, MF_STRING, (UINT_PTR)(w2 * 10 + i + 1), t);
        }
        if (!w2) AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    }
    RECT br; GetWindowRect(v->hmapb, &br);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, br.left, br.bottom, 0, v->wnd, NULL); DestroyMenu(m);
    int withObj = cmd > 10; if (withObj) cmd -= 10;
    if (cmd < 1 || cmd > 4) return;
    float mpp = mp[cmd - 1]; int W = (int)ceilf(ex / mpp), H = (int)ceilf(ez / mpp);
    wchar_t path[2048]; const wchar_t *bn = wcsrchr(v->dir, L'\\'); bn = bn ? bn + 1 : v->dir;
    swprintf(path, 2048, L"%ls", bn); { wchar_t *d = wcsstr(path, L".alsarc"); if (!d) d = wcsrchr(path, L'.'); if (d) *d = 0; }
    { size_t L = wcslen(path); swprintf(path + L, 2048 - L, L"_scenario%d_heightmap%ls_%dx%d", _wtoi(v->geom + 9) > 0 ? _wtoi(v->geom + 9) : 1, withObj ? L"_all" : L"", W, H); }
    OPENFILENAMEW of; ZeroMemory(&of, sizeof of);
    of.lStructSize = sizeof of; of.hwndOwner = v->wnd; of.lpstrFilter = L"16-bit PNG (*.png)\0*.png\0"; of.lpstrFile = path; of.nMaxFile = 2048;
    of.lpstrDefExt = L"png"; of.lpstrTitle = L"Save the height map"; of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&of)) return;
    V3HmJob *j = (V3HmJob *)calloc(1, sizeof(V3HmJob)); if (!j) return;
    swprintf(j->tscb, 4096, L"%ls", v->dir); swprintf(j->out, 2048, L"%ls", path); j->wnd = v->wnd; j->dkb = 1; j->withObj = withObj;
    j->W = W; j->H = H; j->G = W; j->mpp = mpp; j->x0 = v->dkbFieldLo[0]; j->z0 = v->dkbFieldLo[2];
    // a copy of what's shown now (the view can change while it saves)
    size_t n = 0; float ylo = 1e30f, yhi = -1e30f;
    #define V3HM_KEEP(t_) ({ unsigned mt_ = p->tmat[t_]; mt_ < VOX_MAXMAT && mt_ < (unsigned)p->nmat && !v->hidden[mt_] && v->waterBlend[mt_] != 2 && \
        (withObj ? (strncmp(p->matName[mt_], "Collectable: ", 13) && strncmp(p->matName[mt_], "No model: ", 10)) : !strncmp(p->matName[mt_], "Material: ", 10)); })
    for (size_t t = 0; t < p->nti; t++) if (V3HM_KEEP(t)) n++;
    j->ov = (float *)malloc(p->ntv * 12 + 12); j->oi = (uint32_t *)malloc((n ? n : 1) * 12);
    if (!j->ov || !j->oi) { free(j->ov); free(j->oi); free(j); MessageBoxW(v->wnd, L"Not enough memory to copy what's shown.", L"Height map", MB_ICONWARNING); return; }
    memcpy(j->ov, p->tv, p->ntv * 12); j->nov = p->ntv;
    for (size_t t = 0; t < p->nti; t++) if (V3HM_KEEP(t)) {
        memcpy(j->oi + j->noi, p->ti + t * 3, 12); j->noi += 3;
        for (int c = 0; c < 3; c++) { const float *q = p->tv + (size_t)p->ti[t * 3 + c] * 3;
            if (q[0] < j->x0 || q[0] > j->x0 + ex || q[2] < j->z0 || q[2] > j->z0 + ez) continue;   // (heights: only inside the map's square)
            if (q[1] < ylo) ylo = q[1]; if (q[1] > yhi) yhi = q[1]; }
    }
    #undef V3HM_KEEP
    if (!j->noi || !(yhi >= ylo)) { free(j->ov); free(j->oi); free(j); MessageBoxW(v->wnd, L"Nothing shown to make a height map from.", L"Height map", MB_ICONINFORMATION); return; }
    j->ymin = ylo; j->ymax = yhi;
    v->hm = j; v->hmThread = CreateThread(NULL, 0, V3DkbHmWorker, j, 0, NULL);
    if (!v->hmThread) { v->hm = NULL; free(j->ov); free(j->oi); free(j); return; }
    EnableWindow(v->hmapb, FALSE);
    SetTimer(v->wnd, V3_TIMER_HMAP, 300, NULL);
}
static void V3HeightMapExport(V3 *v) {
    if (v->hm) { MessageBoxW(v->wnd, L"A height map is already being saved.", L"Height map", MB_ICONINFORMATION); return; }
    if (V3IsDkbLayer(v)) { V3DkbHeightMap(v); return; }
    int na = 0; float ws, mh, big, wx0, wz0, minS;
    V3HmArea *ar = V3TscbAreas(v->dir, &na, &ws, &mh, &big, &wx0, &wz0, &minS); free(ar);
    if (!na || !(big > 0)) { MessageBoxW(v->wnd, L"The .tscb couldn't be read.", L"Height map", MB_ICONWARNING); return; }
    int full = (int)(big * 256.0f / minS + 0.5f); if (full > 65536) full = 65536;
    int sz[4] = { 4096, 8192, 16384, full }; HMENU m = CreatePopupMenu();
    for (int w2 = 0; w2 < 2; w2++) {                     // the ground only, then the ground + everything shown
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, w2 ? L"Ground + everything shown (what's loaded in the view):" : L"Ground only (the terrain's own heights):");
        for (int i = 0; i < 4; i++) {
            if (i < 3 && sz[i] >= full) continue;
            wchar_t t[200]; double upp = (double)big * ws / sz[i];
            swprintf(t, 200, i == 3 ? L"    Full detail: %d \x00D7 %d (%.2f units a pixel - slow)" : L"    %d \x00D7 %d (%.2f units a pixel)", sz[i], sz[i], upp);
            AppendMenuW(m, MF_STRING, (UINT_PTR)(w2 * 10 + i + 1), t);
        }
        if (!w2) AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    }
    RECT br; GetWindowRect(v->hmapb, &br);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, br.left, br.bottom, 0, v->wnd, NULL); DestroyMenu(m);
    int withObj = cmd > 10; if (withObj) cmd -= 10;
    if (cmd < 1 || cmd > 4) return;
    int G = sz[cmd - 1];
    wchar_t path[2048]; const wchar_t *bn = wcsrchr(v->dir, L'\\'); bn = bn ? bn + 1 : v->dir;
    swprintf(path, 2048, L"%ls", bn); { wchar_t *d = wcsrchr(path, L'.'); if (d) *d = 0; }
    { size_t L = wcslen(path); swprintf(path + L, 2048 - L, withObj ? L"_heightmap_all_%d" : L"_heightmap_%d", G); }
    OPENFILENAMEW of; ZeroMemory(&of, sizeof of);
    of.lStructSize = sizeof of; of.hwndOwner = v->wnd; of.lpstrFilter = L"16-bit PNG (*.png)\0*.png\0"; of.lpstrFile = path; of.nMaxFile = 2048;
    of.lpstrDefExt = L"png"; of.lpstrTitle = L"Save the height map"; of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&of)) return;
    V3HmJob *j = (V3HmJob *)calloc(1, sizeof(V3HmJob)); if (!j) return;
    swprintf(j->tscb, 4096, L"%ls", v->dir); swprintf(j->out, 2048, L"%ls", path); j->G = G; j->wnd = v->wnd;
    if (withObj) {                                       // a copy of what's shown now (the view can change while it saves)
        VoxPart *p = &v->part; size_t gv = (size_t)p->gridW * p->gridW, n = 0;
        for (size_t t = 0; t < p->nti; t++) {
            unsigned mt = p->tmat[t]; if (mt >= VOX_MAXMAT || v->hidden[mt] || v->waterBlend[mt] == 2) continue;
            if (p->ti[t * 3] < gv && p->ti[t * 3 + 1] < gv && p->ti[t * 3 + 2] < gv) continue;   // (the ground's own: from the tiles instead)
            n++;
        }
        j->withObj = 1; j->half = p->terrWorld[3] * p->terrWorld[2] / 2;
        j->ov = (float *)malloc(p->ntv * 12); j->oi = (uint32_t *)malloc((n ? n : 1) * 12);
        if (!j->ov || !j->oi) { free(j->ov); free(j->oi); free(j); MessageBoxW(v->wnd, L"Not enough memory to copy what's shown.", L"Height map", MB_ICONWARNING); return; }
        memcpy(j->ov, p->tv, p->ntv * 12); j->nov = p->ntv;
        for (size_t t = 0; t < p->nti; t++) {
            unsigned mt = p->tmat[t]; if (mt >= VOX_MAXMAT || v->hidden[mt] || v->waterBlend[mt] == 2) continue;
            if (p->ti[t * 3] < gv && p->ti[t * 3 + 1] < gv && p->ti[t * 3 + 2] < gv) continue;
            memcpy(j->oi + j->noi, p->ti + t * 3, 12); j->noi += 3;
        }
    }
    v->hm = j; v->hmThread = CreateThread(NULL, 0, V3HmWorker, j, 0, NULL);
    if (!v->hmThread) { v->hm = NULL; free(j); return; }
    EnableWindow(v->hmapb, FALSE);
    SetTimer(v->wnd, V3_TIMER_HMAP, 300, NULL);
}
static void V3StartExport(V3 *v) {
    if (!v->partOk || v->exporting) return;
    if (v->thread) { MessageBoxW(v->wnd, L"Wait for the surface to finish building first.", L"Export", MB_ICONINFORMATION); return; }
    V3Export *e = (V3Export *)calloc(1, sizeof(V3Export));
    if (!e) return;
    // default name from the window title (folder path within the scan)
    wchar_t name[600]; const wchar_t *t = wcsstr(v->title, L" - "); swprintf(name, 600, L"%ls", t ? t + 3 : L"terrain");
    for (wchar_t *q = name; *q; q++) if (wcschr(L"\\/:*?\"<>| ", *q)) *q = L'_';
    { size_t l = wcslen(name); if (l > 120) memmove(name, name + l - 120, 121 * sizeof(wchar_t)); }   // keep the end (part name)
    swprintf(e->path, 2048, L"%ls", name);
    if (v->batch) {                                       // (.337) batch: no dialog - the chosen folder and format
        static const wchar_t *ext[5] = { L"glb", L"obj", L"ply", L"stl", L"glb" };
        e->fmt = g_v3b.fmt >= 1 && g_v3b.fmt <= 4 ? g_v3b.fmt : 4;
        swprintf(e->path, 2048, L"%ls\\%ls.%ls", g_v3b.dir, name, ext[e->fmt]);
        goto haveName;
    }
    OPENFILENAMEW of; ZeroMemory(&of, sizeof(of));
    of.lStructSize = sizeof(of); of.hwndOwner = v->wnd;
    of.lpstrFilter = L"GLB - one file with textures/colours: 3D Viewer, Blender, game engines, web (*.glb)\0*.glb\0"
                     L"OBJ - most 3D programs; textures saved as PNG files beside it (*.obj)\0*.obj\0"
                     L"PLY - colours per vertex, compact (*.ply)\0*.ply\0"
                     L"STL - for 3D printing, no colour (*.stl)\0*.stl\0";
    of.nFilterIndex = 1;
    of.lpstrFile = e->path; of.nMaxFile = 2048;
    of.lpstrDefExt = L"glb"; of.lpstrTitle = L"Export 3D file";
    of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&of)) { free(e); return; }
    { static const int map[5] = { 4, 4, 1, 2, 3 };    // list order: GLB, OBJ, PLY, STL
      e->fmt = of.nFilterIndex <= 4 ? map[of.nFilterIndex] : 4; }
    // the typed extension wins over the list choice
    const wchar_t *dot = wcsrchr(e->path, L'.');
    if (dot) { if (!_wcsicmp(dot, L".obj")) e->fmt = 1; else if (!_wcsicmp(dot, L".ply")) e->fmt = 2; else if (!_wcsicmp(dot, L".stl")) e->fmt = 3; else if (!_wcsicmp(dot, L".glb")) e->fmt = 4; }
    if (e->fmt < 1 || e->fmt > 4) e->fmt = 4;
haveName:
    e->v = v; e->lod = v->lodSel; memcpy(e->hidden, v->hidden, sizeof e->hidden);
    if (V3IsTerrainGrid(v) && v->rc && v->ntex) {      // the textures as shown (the window's copies live on the graphics card)
        e->tpx = (unsigned char **)calloc(v->ntex, sizeof(void *)); e->ntpx = e->tpx ? v->ntex : 0;
        unsigned char *want = (unsigned char *)calloc(v->ntex + 1, 1);
        if (e->tpx && want) {
            for (int k = 0; k < v->part.nmat && k < VOX_MAXMAT; k++) if (!v->hidden[k] && v->partTex[k] >= 0 && v->partTex[k] < v->ntex) want[v->partTex[k]] = 1;
            for (int r = 0; r < v->nruns; r++) { int k = v->runs[r].mat - VOX_MAXMAT; if (k >= 0 && k < v->nmtex && v->mtexTex[k] >= 0 && v->mtexTex[k] < v->ntex) want[v->mtexTex[k]] = 1; }
            wglMakeCurrent(v->dc, v->rc);
            for (int t = 0; t < v->ntex; t++) {
                if (!want[t] || !v->tex[t].id || v->tex[t].w < 1 || v->tex[t].h < 1) continue;
                e->tpx[t] = (unsigned char *)malloc((size_t)v->tex[t].w * v->tex[t].h * 4);
                if (!e->tpx[t]) continue;
                glBindTexture(GL_TEXTURE_2D, v->tex[t].id); glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, e->tpx[t]);
            }
            glBindTexture(GL_TEXTURE_2D, 0);
        }
        free(want);
    }
    v->cancel = 0;
    v->exporting = 1;
    EnableWindow(v->exportb, FALSE); EnableWindow(v->lod, FALSE); EnableWindow(v->list, FALSE);
    EnableWindow(v->all, FALSE); EnableWindow(v->none, FALSE);
    swprintf(v->status, 256, L"Exporting...");
    V3UpdateInfo(v);
    v->exportThread = CreateThread(NULL, 0, V3ExportWorker, e, 0, NULL);
    if (!v->exportThread) { v->exporting = 0; if (e->tpx) { for (int i = 0; i < e->ntpx; i++) free(e->tpx[i]); free(e->tpx); } free(e); }
}

void Vox3DOpen(HWND owner, const wchar_t *partDir, const wchar_t *geomJson, const wchar_t *title, HFONT font, int dpi);
static WINDOWPLACEMENT g_v3Place; static int g_v3PlaceSet;      // the next window's size (an area opened from a view)
/* ------------------------------------------------------------------ terrain: right-click a spot -> that area in full detail */
// the ground point under the mouse (part coordinates), by following the view ray over the height grid. 0 if none.
static float V3GridH(const VoxPart *p, float x, float z, int *in) {
    int G1 = p->gridW; float ox = p->tv[0], oz = p->tv[2], st = p->tv[3] - p->tv[0];
    float fx = (x - ox) / st, fz = (z - oz) / st;
    if (!(fx >= 0 && fz >= 0 && fx <= G1 - 1 && fz <= G1 - 1)) { *in = 0; return 0; }   // (NaN: outside too)
    *in = 1;
    int ix = (int)fx, iz = (int)fz; if (ix > G1 - 2) ix = G1 - 2; if (iz > G1 - 2) iz = G1 - 2;
    float ax = fx - ix, az = fz - iz;
    const float *a = p->tv + ((size_t)iz * G1 + ix) * 3, *b = a + 3, *c = a + (size_t)G1 * 3, *d = c + 3;
    return (a[1] * (1 - ax) + b[1] * ax) * (1 - az) + (c[1] * (1 - ax) + d[1] * ax) * az;
}
static int V3PickGround(V3 *v, int mx, int my, float out[3]) {
    RECT rc; GetClientRect(v->gl, &rc);
    int w = rc.right > 0 ? rc.right : 1, h = rc.bottom > 0 ? rc.bottom : 1;
    float nearp = V3OrbitNear(v);
    float fy = nearp * 0.45f, fx = fy * w / h;
    // ray in eye space (camera at 0, looking down -z), then undo the view: translate (pan, -dist), rotate pitch about x, yaw about y
    float d[3] = { (2.0f * (mx + 0.5f) / w - 1) * fx, (1 - 2.0f * (my + 0.5f) / h) * fy, -nearp };
    float o[3] = { -v->panx, -v->pany, v->dist };
    float cp = cosf(-v->pitch * 3.14159265f / 180), sp = sinf(-v->pitch * 3.14159265f / 180);
    float cy = cosf(-v->yaw * 3.14159265f / 180), sy = sinf(-v->yaw * 3.14159265f / 180);
    float *vv[2] = { o, d };
    for (int k = 0; k < 2; k++) {
        float *q = vv[k];
        float y1 = q[1] * cp - q[2] * sp, z1 = q[1] * sp + q[2] * cp; q[1] = y1; q[2] = z1;      // about x
        float x2 = q[0] * cy + q[2] * sy, z2 = -q[0] * sy + q[2] * cy; q[0] = x2; q[2] = z2;     // about y
        if (k == 0) for (int i = 0; i < 3; i++) q[i] += v->drawCentre[i];                        // back to part coordinates
    }
    float L = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); for (int i = 0; i < 3; i++) d[i] /= L;
    const VoxPart *p = &v->part;
    float st = (p->tv[3] - p->tv[0]) * 0.5f, tMax = fabsf(v->dist) + v->radius * 4;
    float prevT = 0; int was = -1;
    for (float t = 0; t < tMax; t += st) {
        float P[3] = { o[0] + d[0] * t, o[1] + d[1] * t, o[2] + d[2] * t };
        int in; float gh = V3GridH(p, P[0], P[2], &in);
        if (!in) { was = -1; prevT = t; continue; }
        int below = P[1] <= gh;
        if (below && was == 0) {                       // crossed the ground between prevT and t: narrow it down
            float a = prevT, b = t;
            for (int k = 0; k < 30; k++) { float m = (a + b) / 2; float Q[3] = { o[0] + d[0] * m, o[1] + d[1] * m, o[2] + d[2] * m };
                int i2; float g2 = V3GridH(p, Q[0], Q[2], &i2); if (Q[1] <= g2) b = m; else a = m; }
            for (int i = 0; i < 3; i++) out[i] = o[i] + d[i] * b;
            return 1;
        }
        was = below; prevT = t;
    }
    return 0;
}
#define V3_AREA 4.0f                                       // area size in .tscb units (x250 = 1,000 game units)
// a point in part coordinates -> window pixels (as V3Render draws it); 0 if behind the camera
static int V3Project(V3 *v, const float P[3], float *sx, float *sy) {
    RECT rc; GetClientRect(v->gl, &rc);
    int w = rc.right > 0 ? rc.right : 1, h = rc.bottom > 0 ? rc.bottom : 1;
    float nearp = V3OrbitNear(v);
    float fy = nearp * 0.45f, fx = fy * w / h;
    float q[3] = { P[0] - v->drawCentre[0], P[1] - v->drawCentre[1], P[2] - v->drawCentre[2] };
    float cy = cosf(v->yaw * 3.14159265f / 180), sy_ = sinf(v->yaw * 3.14159265f / 180);
    float x1 = q[0] * cy + q[2] * sy_, z1 = -q[0] * sy_ + q[2] * cy; q[0] = x1; q[2] = z1;             // about y
    float cp = cosf(v->pitch * 3.14159265f / 180), sp = sinf(v->pitch * 3.14159265f / 180);
    float y2 = q[1] * cp - q[2] * sp, z2 = q[1] * sp + q[2] * cp; q[1] = y2; q[2] = z2;             // about x
    q[0] += v->panx; q[1] += v->pany; q[2] -= v->dist;
    if (q[2] > -nearp * 0.5f) return 0;
    float xn = q[0] * nearp / -q[2] / fx, yn = q[1] * nearp / -q[2] / fy;
    *sx = (xn + 1) * 0.5f * w; *sy = (1 - yn) * 0.5f * h;
    return 1;
}
/* Full-detail area views: an arrow on each edge (0 north = -z, 1 south, 2 west = -x, 3 east) to load the next area.
   tri: the arrow's 3 corners (part coordinates), lying flat a little above the ground at the middle of that edge.
   Returns 0 where there's no area beyond (the edge of the world). */
static int V3ArrowTri(V3 *v, int k, float tri[3][3], float *nx, float *nz) {
    const VoxPart *p = &v->part;
    if (!v->partOk || !p->tv || !(p->terrArea[2] > 0) || !(p->terrWorld[2] > 0) || p->gridW < 2) return 0;   // (not while the next area loads)
    const float *W = p->terrWorld, *A = p->terrArea;
    static const int dx[4] = { 0, 0, -1, 1 }, dz[4] = { -1, 1, 0, 0 };
    float ax = A[0] + dx[k] * A[2], az = A[1] + dz[k] * A[2];
    if (ax < W[0] - 1e-3f) { if (A[0] <= W[0] + 1e-3f) return 0; ax = W[0]; }
    if (az < W[1] - 1e-3f) { if (A[1] <= W[1] + 1e-3f) return 0; az = W[1]; }
    if (ax + A[2] > W[0] + W[3] + 1e-3f) { if (A[0] + A[2] >= W[0] + W[3] - 1e-3f) return 0; ax = W[0] + W[3] - A[2]; }
    if (az + A[2] > W[1] + W[3] + 1e-3f) { if (A[1] + A[2] >= W[1] + W[3] - 1e-3f) return 0; az = W[1] + W[3] - A[2]; }
    if (nx) *nx = ax; if (nz) *nz = az;
    float ws = W[2], x0 = (A[0] - W[0]) * ws, z0 = (A[1] - W[1]) * ws, S = A[2] * ws;
    float mx = x0 + S / 2 + dx[k] * S / 2, mz = z0 + S / 2 + dz[k] * S / 2;
    float in = S * 0.03f, L = S * 0.08f, gap = S * 0.06f;           // clear of the area's edge
    int ok; float gh = V3GridH(p, mx - dx[k] * in, mz - dz[k] * in, &ok); if (!ok) gh = (v->bmin[1] + v->bmax[1]) / 2 + v->drawCentre[1];
    float y = gh + S * 0.02f;
    mx += dx[k] * gap; mz += dz[k] * gap;
    float px = -dz[k], pz = dx[k];                                   // across the arrow
    tri[0][0] = mx + dx[k] * L; tri[0][1] = y; tri[0][2] = mz + dz[k] * L;                     // the tip, pointing away
    tri[1][0] = mx - dx[k] * L * 0.3f + px * L * 0.75f; tri[1][1] = y; tri[1][2] = mz - dz[k] * L * 0.3f + pz * L * 0.75f;
    tri[2][0] = mx - dx[k] * L * 0.3f - px * L * 0.75f; tri[2][1] = y; tri[2][2] = mz - dz[k] * L * 0.3f - pz * L * 0.75f;
    return 1;
}
static int V3ArrowAt(V3 *v, int mx, int my) {
    for (int k = 0; k < 4; k++) {
        float t[3][3], s[3][2];
        if (!V3ArrowTri(v, k, t, NULL, NULL)) continue;
        int ok = 1; for (int i = 0; i < 3 && ok; i++) ok = V3Project(v, t[i], &s[i][0], &s[i][1]);
        if (!ok) continue;
        float cx = (s[0][0] + s[1][0] + s[2][0]) / 3, cy = (s[0][1] + s[1][1] + s[2][1]) / 3;
        for (int i = 0; i < 3; i++) { s[i][0] = cx + (s[i][0] - cx) * 1.4f; s[i][1] = cy + (s[i][1] - cy) * 1.4f; }   // a little easier to hit
        float d1 = (mx - s[1][0]) * (s[0][1] - s[1][1]) - (s[0][0] - s[1][0]) * (my - s[1][1]);
        float d2 = (mx - s[2][0]) * (s[1][1] - s[2][1]) - (s[1][0] - s[2][0]) * (my - s[2][1]);
        float d3 = (mx - s[0][0]) * (s[2][1] - s[0][1]) - (s[2][0] - s[0][0]) * (my - s[0][1]);
        int neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;
        if (!(neg && pos)) return k;
        float r = fmaxf(fabsf(s[0][0] - cx), fabsf(s[0][1] - cy)); if (r < 14) { if ((mx - cx) * (mx - cx) + (my - cy) * (my - cy) < 14 * 14) return k; }
    }
    return -1;
}
static void V3DrawArrows(V3 *v) {
    glDisable(GL_LIGHTING); glDisable(GL_TEXTURE_2D); glDisable(GL_DEPTH_TEST); glDisable(GL_CLIP_PLANE0);
    for (int k = 0; k < 4; k++) {
        float t[3][3]; if (!V3ArrowTri(v, k, t, NULL, NULL)) continue;
        if (v->arrowHot == k) glColor3ub(255, 214, 90); else glColor3ub(255, 112, 84);
        glBegin(GL_TRIANGLES); for (int i = 0; i < 3; i++) glVertex3f(t[i][0] - v->drawCentre[0], t[i][1] - v->drawCentre[1], t[i][2] - v->drawCentre[2]); glEnd();
        glColor3ub(30, 20, 18); glLineWidth(2);
        glBegin(GL_LINE_LOOP); for (int i = 0; i < 3; i++) glVertex3f(t[i][0] - v->drawCentre[0], t[i][1] - v->drawCentre[1], t[i][2] - v->drawCentre[2]); glEnd();
        // its compass letter, flat on the arrow (top of the letter = north, as in the top view)
        static const float ltr[4][12][2] = {                       // strokes as pairs of points in -1..1 (y up = north)
            { { -.6f, -1 }, { -.6f, 1 }, { -.6f, 1 }, { .6f, -1 }, { .6f, -1 }, { .6f, 1 } },                                              // N
            { { .6f, .8f }, { -.6f, .8f }, { -.6f, .8f }, { -.6f, 0 }, { -.6f, 0 }, { .6f, 0 }, { .6f, 0 }, { .6f, -.8f }, { .6f, -.8f }, { -.6f, -.8f } },   // S
            { { -.7f, 1 }, { -.35f, -1 }, { -.35f, -1 }, { 0, .3f }, { 0, .3f }, { .35f, -1 }, { .35f, -1 }, { .7f, 1 } },                   // W
            { { .6f, 1 }, { -.6f, 1 }, { -.6f, 1 }, { -.6f, -1 }, { -.6f, -1 }, { .6f, -1 }, { -.6f, 0 }, { .4f, 0 } } };                  // E
        static const int nl[4] = { 6, 10, 8, 8 };
        float cxp = (t[0][0] + t[1][0] + t[2][0]) / 3, czp = (t[0][2] + t[1][2] + t[2][2]) / 3, sz = sqrtf((t[1][0] - t[2][0]) * (t[1][0] - t[2][0]) + (t[1][2] - t[2][2]) * (t[1][2] - t[2][2])) * 0.16f;
        glLineWidth(3); glColor3ub(25, 25, 25);
        glBegin(GL_LINES);
        for (int i = 0; i < nl[k]; i++) glVertex3f(cxp + ltr[k][i][0] * sz - v->drawCentre[0], t[0][1] - v->drawCentre[1], czp - ltr[k][i][1] * sz - v->drawCentre[2]);
        glEnd();
        glLineWidth(1);
    }
    glEnable(GL_DEPTH_TEST); glEnable(GL_LIGHTING);
}
static void V3ReloadWorld(V3 *v);
// load the area beyond edge k in this window (same view, same choices)
static void V3GoArea(V3 *v, int k) {
    float nx, nz, t[3][3];
    if (v->thread || !V3ArrowTri(v, k, t, &nx, &nz)) return;
    float x = 0, z = 0, sz = 0; int ovl = 0;
    swscanf(v->geom + 12, L"%f,%f,%f,%d", &x, &z, &sz, &ovl);
    swprintf(v->geom, 2048, L"terrainarea:%g,%g,%g,%d", nx, nz, sz, v->ovlSel);
    const float *W = v->part.terrWorld;
    wchar_t *at = wcsstr(v->title, L" - area at "); if (at) *at = 0;
    size_t l = wcslen(v->title); swprintf(v->title + l, 512 - l, L" - area at x %.0f, z %.0f", (nx + sz / 2) * W[2], (nz + sz / 2) * W[2]);
    SetWindowTextW(v->wnd, v->title);
    v->arrowHot = -1;
    V3ReloadWorld(v);
}
// a small tip beside the cursor with the hovered probe's numbers (-1: hide); that dot is drawn larger and outlined
static void V3TipShow(V3 *v, int show, int mx, int my) {     // the tip by the cursor, with v->prbTipText
    if (!v->prbTip) {
        if (!show) return;
        v->prbTip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0, v->wnd, NULL, GetModuleHandleW(NULL), NULL);
        if (!v->prbTip) return;
        TOOLINFOW ti; ZeroMemory(&ti, sizeof ti); ti.cbSize = sizeof ti; ti.uFlags = TTF_TRACK | TTF_ABSOLUTE; ti.hwnd = v->gl; ti.uId = 1; ti.lpszText = v->prbTipText;
        SendMessageW(v->prbTip, TTM_ADDTOOLW, 0, (LPARAM)&ti); SendMessageW(v->prbTip, TTM_SETMAXTIPWIDTH, 0, V3S(v, 600));
        SendMessageW(v->prbTip, WM_SETFONT, (WPARAM)v->font, FALSE);
    }
    TOOLINFOW ti; ZeroMemory(&ti, sizeof ti); ti.cbSize = sizeof ti; ti.hwnd = v->gl; ti.uId = 1;
    if (!show) { SendMessageW(v->prbTip, TTM_TRACKACTIVATE, FALSE, (LPARAM)&ti); return; }
    ti.lpszText = v->prbTipText; SendMessageW(v->prbTip, TTM_UPDATETIPTEXTW, 0, (LPARAM)&ti);
    POINT pt = { mx + V3S(v, 18), my + V3S(v, 18) }; ClientToScreen(v->gl, &pt);
    SendMessageW(v->prbTip, TTM_TRACKPOSITION, 0, MAKELPARAM(pt.x, pt.y));
    SendMessageW(v->prbTip, TTM_TRACKACTIVATE, TRUE, (LPARAM)&ti);
}
static void V3ProbeTip(V3 *v, int idx, int mx, int my) {
    if (idx != v->prbHot) { v->prbHot = idx; InvalidateRect(v->gl, NULL, FALSE); }
    if (idx < 0) { if (v->sndHot < 0) V3TipShow(v, 0, 0, 0); return; }
    const float *q = v->prb + (size_t)idx * V3_PRB_STRIDE;
    float half = v->part.terrWorld[3] * v->part.terrWorld[2] / 2;
    const wchar_t *kind = idx >= v->nprb - v->nprbFine ? L"finer grid probe" : L"probe";
    if (v->prbSel <= 8) { const float *c = q + 3 + (v->prbSel - 1) * 3;
        swprintf(v->prbTipText, 400, L"%ls at x %.1f, z %.1f, height %.1f\r\nvalues %d-%d: %.4g   %.4g   %.4g", kind, q[0] - half, q[2] - half, q[1], (v->prbSel - 1) * 3 + 1, (v->prbSel - 1) * 3 + 3, c[0], c[1], c[2]); }
    else swprintf(v->prbTipText, 400, L"%ls at x %.1f, z %.1f, height %.1f\r\nvalue %d = %.4g", kind, q[0] - half, q[2] - half, q[1], v->prbSel - 8, q[3 + v->prbSel - 9]);
    V3TipShow(v, 1, mx, my);
}
// the sound probe record under the cursor: all its numbers
static void V3SoundTip(V3 *v, int idx, int mx, int my) {
    if (idx != v->sndHot) { v->sndHot = idx; InvalidateRect(v->gl, NULL, FALSE); }
    if (idx < 0) { if (v->prbHot < 0) V3TipShow(v, 0, 0, 0); return; }
    const float *q = v->snd + (size_t)idx * V3_SND_STRIDE;
    float half = v->part.terrWorld[3] * v->part.terrWorld[2] / 2;
    wchar_t *t = v->prbTipText; size_t L = 400;
    int n = swprintf(t, L, L"sound probe at x %.1f, z %.1f\r\nheights %.1f - %.1f, surface type %.0f %.0f\r\nvalues %.4g  %.4g  %.4g  %.4g\r\ndistances",
                     q[0] - half, q[2] - half, q[3], q[4], q[5], q[6], q[7], q[8], q[9], q[10]);
    for (int k = 0; k < 12 && n > 0 && (size_t)n < L - 12; k++) n += swprintf(t + n, L - n, L" %.1f", q[11 + k]);
    if (n > 0 && (size_t)n < L - 20) { n += swprintf(t + n, L - n, L"\r\nenclosed"); for (int k = 0; k < 12 && (size_t)n < L - 6; k++) n += swprintf(t + n, L - n, L" %.0f", q[23 + k]); }
    V3TipShow(v, 1, mx, my);
}
// the wheel's zoom (user .254): towards (or away from) what's under the cursor, each notch 15% of the way to it - so it
// slows as you near the ground you're pointing at, wherever that is - never less than a small step, so it goes on into the
// ground, through and out the other side. Nothing under the cursor: along the cursor's line, 1% of the whole range (20 x
// the model's size each side). The camera moves in the view's own space: pan x / y and the distance.
static void V3WheelZoom(V3 *v, float k, int mx, int my) {
    RECT rc; GetClientRect(v->gl, &rc); int w = rc.right > 0 ? rc.right : 1, h = rc.bottom > 0 ? rc.bottom : 1;
    float nearp = V3OrbitNear(v), fy = nearp * 0.45f, fx = fy * w / h;
    float dir[3] = { (2.0f * (mx + 0.5f) / w - 1) * fx, (1 - 2.0f * (my + 0.5f) / h) * fy, -nearp };
    float e[3]; int hit = 0;
    if (v->part.gridW > 1 && v->part.terrWorld[2] > 0) {           // terrain: the ground under the cursor
        float P[3];
        if (V3PickGround(v, mx, my, P)) {
            float q[3] = { P[0] - v->drawCentre[0], P[1] - v->drawCentre[1], P[2] - v->drawCentre[2] };
            float cy = cosf(v->yaw * 3.14159265f / 180), sy = sinf(v->yaw * 3.14159265f / 180), cp = cosf(v->pitch * 3.14159265f / 180), sp = sinf(v->pitch * 3.14159265f / 180);
            float x1 = q[0] * cy + q[2] * sy, z1 = -q[0] * sy + q[2] * cy, y2 = q[1] * cp - z1 * sp, z2 = q[1] * sp + z1 * cp;
            e[0] = x1 + v->panx; e[1] = y2 + v->pany; e[2] = z2 - v->dist; hit = e[2] < 0;
        }
    } else if (v->rc && v->haveMesh) {                               // anything else: the depth buffer
        wglMakeCurrent(v->dc, v->rc); float d = 1; glReadPixels(mx, h - 1 - my, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
        if (d < 1.0f && d > 0) {
            float farp = V3OrbitFar(v), zn = 2 * d - 1, ze = -(2 * farp * nearp) / ((farp + nearp) - zn * (farp - nearp));
            e[0] = dir[0] * -ze / nearp; e[1] = dir[1] * -ze / nearp; e[2] = ze; hit = 1;
        }
    }
    float range = v->radius * 40, minStep = v->radius * 0.0005f; if (minStep < 0.002f) minStep = 0.002f;
    float dl = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]); for (int i = 0; i < 3; i++) dir[i] /= dl;
    int n = (int)(fabsf(k) + 0.5f); float one = k > 0 ? 1.f : -1.f; if (!n) { n = 1; one = k; }
    for (int s = 0; s < n; s++) {
        float m[3];
        if (hit) {
            float D = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]), st = D * 0.15f; if (st < minStep) st = minStep;
            for (int i = 0; i < 3; i++) m[i] = (D > 0 ? e[i] / D : dir[i]) * st * one;
            if (D <= 0) for (int i = 0; i < 3; i++) m[i] = dir[i] * st * one;
        } else for (int i = 0; i < 3; i++) m[i] = dir[i] * range * 0.01f * one;
        v->panx -= m[0]; v->pany -= m[1]; v->dist += m[2];            // (the camera moves by m: the world by -m)
        for (int i = 0; i < 3; i++) e[i] -= m[i];
    }
    if (v->dist > v->radius * 20) v->dist = v->radius * 20;
    if (v->dist < -v->radius * 20) v->dist = -v->radius * 20;
    v->zoomHint = 0;
    if (hit && e[2] < 0) v->zoomHint = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);   // (still in front: how far it is now)
}
// the cursor's place: terrain views - the ground under it, in the game's world coordinates (metres, 0 = the middle of
// the map) and its 125 m square (the .dlpg file names' X / Z); anything else - the surface under it (from the depth buffer)
static void V3UpdateCoord(V3 *v, int mx, int my, int inside) {
    wchar_t t[200] = L"";
    if (inside && v->haveMesh && v->partOk) {
        if (v->part.gridW > 1 && v->part.terrWorld[2] > 0) {
            float P[3];
            if (V3PickGround(v, mx, my, P)) {
                float half = v->part.terrWorld[3] * v->part.terrWorld[2] / 2, X = P[0] - half, Z = P[2] - half;
                swprintf(t, 200, L"x %.1f   z %.1f\r\nheight %.1f   square X%03d Z%03d", X, Z, P[1], (int)floorf((X + 8000) / 125), (int)floorf((Z + 8000) / 125));
            }
        } else if (v->rc) {
            RECT rc; GetClientRect(v->gl, &rc); int w = rc.right > 0 ? rc.right : 1, h = rc.bottom > 0 ? rc.bottom : 1;
            wglMakeCurrent(v->dc, v->rc); float d = 1; glReadPixels(mx, h - 1 - my, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
            if (d < 1.0f && d > 0) {
                float nearp = V3OrbitNear(v);
                float farp = V3OrbitFar(v), fy = nearp * 0.45f, fx = fy * w / h;
                float zn = 2 * d - 1, ze = -(2 * farp * nearp) / ((farp + nearp) - zn * (farp - nearp));
                float q[3] = { (2.0f * (mx + 0.5f) / w - 1) * fx * -ze / nearp, (1 - 2.0f * (my + 0.5f) / h) * fy * -ze / nearp, ze };
                q[0] -= v->panx; q[1] -= v->pany; q[2] += v->dist;
                float cp = cosf(-v->pitch * 3.14159265f / 180), sp = sinf(-v->pitch * 3.14159265f / 180);
                float y1 = q[1] * cp - q[2] * sp, z1 = q[1] * sp + q[2] * cp; q[1] = y1; q[2] = z1;
                float cy = cosf(-v->yaw * 3.14159265f / 180), sy_ = sinf(-v->yaw * 3.14159265f / 180);
                float x2 = q[0] * cy + q[2] * sy_, z2 = -q[0] * sy_ + q[2] * cy; q[0] = x2; q[2] = z2;
                for (int i = 0; i < 3; i++) q[i] += v->drawCentre[i];
                swprintf(t, 200, L"x %.3f   y %.3f\r\nz %.3f", q[0], q[1], q[2]);
            }
        }
    }
    if (inside && v->nprb && v->prbSel > 0 && v->partOk && V3IsTerrainGrid(v)) {   // the light probe dot under the cursor: its actual numbers (a tip by the cursor)
        RECT gr; GetClientRect(v->gl, &gr);
        float dot = 6.0f * gr.bottom / (0.9f * (V3OrbitSize(v) > 1 ? V3OrbitSize(v) : 1)); if (dot > 48) dot = 48;
        int best = -1; float bd = fmaxf(10.0f * v->dpi / 96, dot / 2 + 4); bd *= bd;   // the nearest dot on screen, within 10 pixels (or the dot's size)
        for (int i = 0; i < v->nprb; i++) {
            const float *q = v->prb + (size_t)i * V3_PRB_STRIDE; float sx, sy;
            if (!V3Project(v, q, &sx, &sy)) continue;
            float d2 = (sx - mx) * (sx - mx) + (sy - my) * (sy - my);
            if (d2 < bd) { bd = d2; best = i; }
        }
        V3ProbeTip(v, best, mx, my);
    } else V3ProbeTip(v, -1, 0, 0);
    if (inside && v->nsnd && v->sndSel > 0 && v->partOk && V3IsTerrainGrid(v) && v->prbHot < 0) {
        RECT gr; GetClientRect(v->gl, &gr);
        float dot = 2.5f * gr.bottom / (0.9f * (V3OrbitSize(v) > 1 ? V3OrbitSize(v) : 1)); if (dot > 40) dot = 40;
        int best = -1; float bd = fmaxf(10.0f * v->dpi / 96, dot / 2 + 4); bd *= bd;
        for (int i = 0; i < v->nsnd; i++) {
            const float *q = v->snd + (size_t)i * V3_SND_STRIDE; float P[3] = { q[0], q[1] + 0.5f, q[2] }, sx, sy;
            if (!V3Project(v, P, &sx, &sy)) continue;
            float d2 = (sx - mx) * (sx - mx) + (sy - my) * (sy - my); if (d2 < bd) { bd = d2; best = i; }
        }
        V3SoundTip(v, best, mx, my);
    } else if (v->sndHot >= 0) V3SoundTip(v, -1, 0, 0);
    {   // a collectible under the cursor (P-switch, ? panel, medallion): what it is, its mission / sticker
        int best = -1;
        if (inside && v->ncinst && v->partOk && v->prbHot < 0 && v->sndHot < 0) {
            float bd = 14.0f * v->dpi / 96; bd *= bd;
            for (int i = 0; i < v->ncinst; i++) {
                const struct V3CInst *c = &v->cinst[i];
                int mi = c->mat;
                if (mi < 0 || mi >= VOX_MAXMAT || v->hidden[mi]) continue;
                float P[3] = { c->A[0], c->A[1] + c->h * V3CollS(v), c->A[2] }, sx, sy;
                if (!V3Project(v, P, &sx, &sy)) continue;
                float d2 = (sx - mx) * (sx - mx) + (sy - my) * (sy - my); if (d2 < bd) { bd = d2; best = i; }
            }
        }
        if (best >= 0 && v->cinst[best].cpt < 0) {                    // (DKB layer maps: bananas / fossils)
            swprintf(v->prbTipText, 400, L"%ls", V3W(v->dkbTip ? v->dkbTip[best] : ""));
            v->cHot = best + 1; V3TipShow(v, 1, mx, my);
        } else
        if (best >= 0) {
            const struct V3CPt *q = &v->cpt[v->cinst[best].cpt]; wchar_t *t2 = v->prbTipText; int n = 0;
            n += swprintf(t2 + n, 400 - n, L"%hs (%hs)  at x %.1f, z %.1f, height %.1f", v->clist[q->list], q->an, q->T[0], q->T[2], q->T[1]);
            if (q->island[0]) n += swprintf(t2 + n, 400 - n, L"\r\ninside %hs (this is its way in)", q->island);
            if (q->ms[0]) { wchar_t ml[600]; V3MissionLine(v, q->ms, ml, 600); n += swprintf(t2 + n, 400 - n, L"\r\n%.300ls", ml); }
            if (q->stk[0]) n += swprintf(t2 + n, 400 - n, L"\r\nsticker %hs", q->stk);
            v->cHot = best + 1; V3TipShow(v, 1, mx, my);
            const char *stk = q->stk[0] ? q->stk : q->ms[0] ? V3MissionSticker(v, q->ms) : NULL;   // (and its picture below the tip)
            V3StickerShow(v, stk);
        } else if (v->cHot) { v->cHot = 0; V3StickerShow(v, NULL); if (v->prbHot < 0 && v->sndHot < 0) V3TipShow(v, 0, 0, 0); }
    }
    wchar_t old[200]; GetWindowTextW(v->coord, old, 200);
    if (wcscmp(old, t)) SetWindowTextW(v->coord, t);
}

/* Right-click > "List placed objects near here": every actor in Banc\\World_<scene>\\*.bcett.byml.zs within 200 m
   (across the ground), nearest first, with its height and whether a model file for it exists - to find what a
   shape the viewer doesn't draw (but the probes outline) is. */
static void V3ShowText(V3 *v, const wchar_t *title, const wchar_t *text);
static void V3ListObjectsNear(V3 *v, float wx, float wz) {
    wchar_t root[2100]; swprintf(root, 2100, L"%ls", v->dir);
    if (!V3SceneRoot(root)) return;
    typedef struct { float d, x, y, z; char name[96]; wchar_t file[96]; int model; char kind[160]; wchar_t mpath[300]; char prim[24]; wchar_t extra[400]; } Hit;
    VoxPart *P = &v->part; float ws = P->terrWorld[2], half = P->terrWorld[3] * ws / 2;   // (the area shown, world coordinates)
    float bx0 = -1e30f, bz0 = -1e30f, bx1 = 1e30f, bz1 = 1e30f;
    if (P->terrArea[2] > 0) { bx0 = (P->terrArea[0] - P->terrWorld[0]) * ws - half; bz0 = (P->terrArea[1] - P->terrWorld[1]) * ws - half; bx1 = bx0 + P->terrArea[2] * ws; bz1 = bz0 + P->terrArea[2] * ws; }
    int cap = 4096, n = 0; Hit *h = (Hit *)malloc(cap * sizeof(Hit)); if (!h) return;
    wchar_t pat[2300]; swprintf(pat, 2300, L"%ls\\Banc\\World_*", root);
    WIN32_FIND_DATAW dd; HANDLE dh = FindFirstFileW(pat, &dd);
    HCURSOR oc = SetCursor(LoadCursor(NULL, IDC_WAIT));
    int files = 0;
    if (dh != INVALID_HANDLE_VALUE) do {
        if (!(dd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        wchar_t fp[2300]; swprintf(fp, 2300, L"%ls\\Banc\\%ls\\*.bcett.byml.zs", root, dd.cFileName);
        WIN32_FIND_DATAW fd; HANDLE fh = FindFirstFileW(fp, &fd); if (fh == INVALID_HANDLE_VALUE) continue;
        do {
            wchar_t path[2400]; swprintf(path, 2400, L"%ls\\Banc\\%ls\\%ls", root, dd.cFileName, fd.cFileName);
            size_t zn; unsigned char *z = VoxReadFile(path, &zn); if (!z) continue;
            size_t bn; unsigned char *b = VoxUnzstd(z, zn, &bn); free(z); if (!b) continue;
            files++;
            Byml y; BymlNode r = BymlOpen(&y, b, bn), acts = BymlGet(&y, r, "Actors");
            for (int i = 0; i < BymlCount(&y, acts); i++) {
                BymlNode a = BymlAt(&y, acts, i);
                const char *nm = BymlStr(&y, BymlGet(&y, a, "Name")); if (!nm) nm = BymlStr(&y, BymlGet(&y, a, "Gyaml")); if (!nm) continue;
                char clean[96]; { const char *sl = strrchr(nm, '/'); snprintf(clean, sizeof clean, "%s", sl ? sl + 1 : nm); char *g = strstr(clean, ".gear__"); if (g) *g = 0; } nm = clean;
                BymlNode t = BymlGet(&y, a, "Translate");
                float x = BymlFloat(BymlAt(&y, t, 0), 0), yy = BymlFloat(BymlAt(&y, t, 1), 0), zz = BymlFloat(BymlAt(&y, t, 2), 0);
                float d = sqrtf((x - wx) * (x - wx) + (zz - wz) * (zz - wz)); if (d > 200) continue;
                if (n == cap) { Hit *nh = (Hit *)realloc(h, (size_t)cap * 2 * sizeof(Hit)); if (!nh) break; h = nh; cap *= 2; }
                Hit *o = h + n++; o->d = d; o->x = x; o->y = yy; o->z = zz; snprintf(o->name, sizeof o->name, "%s", nm);
                {   const char *pr = BymlStr(&y, BymlGet(&y, a, "PrimitiveType")); snprintf(o->prim, sizeof o->prim, "%s", pr ? pr : ""); }   // (an area's / point's shape)
                o->extra[0] = 0;
                {   int eo = 0;                                     // in one of the game's collectible lists? its mission / sticker
                    for (int c = 0; c < v->ncpt; c++) if (fabsf(v->cpt[c].T[0] - x) < 0.05f && fabsf(v->cpt[c].T[2] - zz) < 0.05f && fabsf(v->cpt[c].T[1] - yy) < 3.0f) {
                        eo += swprintf(o->extra + eo, 400 - eo, L"   [list: %hs]", v->clist[v->cpt[c].list]);
                        if (v->cpt[c].stk[0]) eo += swprintf(o->extra + eo, 400 - eo, L" [sticker %hs]", v->cpt[c].stk);
                        break;
                    }
                    const char *wt = BymlStr(&y, BymlGet(&y, BymlGet(&y, a, "Dynamic"), "WTAType"));
                    if (wt && *wt && eo < 300) {
                        char ms[64]; const char *sl = strrchr(wt, '/'); snprintf(ms, sizeof ms, "%s", sl ? sl + 1 : wt); char *d = strchr(ms, '.'); if (d) *d = 0;
                        wchar_t ml[600]; V3MissionLine(v, ms, ml, 600); swprintf(o->extra + eo, 400 - eo, L"   [%ls]", ml);
                    }
                }
                swprintf(o->file, 96, L"%ls\\%ls", dd.cFileName, fd.cFileName); { wchar_t *e = wcsstr(o->file, L".bcett"); if (e) *e = 0; }
                // what this view did with it (the loader's record per name; see V3Name)
                {   wchar_t bf[2][200]; int nbf = V3BancFolders(v, bf), ours = 0; for (int q = 0; q < nbf; q++) if (!_wcsicmp(dd.cFileName, bf[q])) ours = 1;
                    V3Name *e = ours ? V3NameGet(v, nm, 0) : NULL;
                    int shA; char ab[40];
                    if (!ours) snprintf(o->kind, sizeof o->kind, "[not drawn: the view doesn't read the %ls folder]", dd.cFileName);
                    else if ((x < bx0 || x > bx1 || zz < bz0 || zz > bz1) && !V3AreaLabel(nm, &shA, ab)) snprintf(o->kind, sizeof o->kind, "[outside this area]");
                    else if (e && e->ent[0]) snprintf(o->kind, sizeof o->kind, "[drawn: %s]", e->ent);
                    else if (e && e->why[0]) snprintf(o->kind, sizeof o->kind, "[not drawn: %s]", e->why);
                    else snprintf(o->kind, sizeof o->kind, "[not drawn: not handled by the view]");
                }
                wchar_t mp[2400]; o->model = V3ModelPath(v, root, nm, 0, mp, 2400);   // (the game's settings first, then by name)
                swprintf(o->mpath, 300, L"%ls", o->model ? mp : L"");
            }
            free(b);
        } while (FindNextFileW(fh, &fd));
        FindClose(fh);
    } while (FindNextFileW(dh, &dd));
    if (dh != INVALID_HANDLE_VALUE) FindClose(dh);
    for (int k = 0; k < v->npref; k++) {        // a course placed whole (Rainbow Road: Banc\Rainbow_00_Fix, at the world's own coordinates)
        const V3Pref *pf = &v->pref[k];
        size_t zn; unsigned char *z = VoxReadFile(pf->path, &zn); if (!z) continue;
        size_t bn; unsigned char *b = VoxUnzstd(z, zn, &bn); free(z); if (!b) continue;
        files++;
        float cr = cosf(pf->ry), sr = sinf(pf->ry);
        Byml y; BymlNode r = BymlOpen(&y, b, bn), acts = BymlGet(&y, r, "Actors");
        for (int i = 0; i < BymlCount(&y, acts); i++) {
            BymlNode a = BymlAt(&y, acts, i);
            const char *nm = BymlStr(&y, BymlGet(&y, a, "Name")); if (!nm) nm = BymlStr(&y, BymlGet(&y, a, "Gyaml")); if (!nm) continue;
            char clean[96]; { const char *sl = strrchr(nm, '/'); snprintf(clean, sizeof clean, "%s", sl ? sl + 1 : nm); char *g = strstr(clean, ".gear__"); if (g) *g = 0; } nm = clean;
            BymlNode t = BymlGet(&y, a, "Translate");
            float lx = BymlFloat(BymlAt(&y, t, 0), 0), ly = BymlFloat(BymlAt(&y, t, 1), 0), lz = BymlFloat(BymlAt(&y, t, 2), 0);
            float x = pf->T[0] + lx * cr + lz * sr, yy = pf->T[1] + ly, zz = pf->T[2] - lx * sr + lz * cr;
            float d = sqrtf((x - wx) * (x - wx) + (zz - wz) * (zz - wz)); if (d > 200) continue;
            if (n == cap) { Hit *nh = (Hit *)realloc(h, (size_t)cap * 2 * sizeof(Hit)); if (!nh) break; h = nh; cap *= 2; }
            Hit *o = h + n++; o->d = d; o->x = x; o->y = yy; o->z = zz; snprintf(o->name, sizeof o->name, "%s", nm);
            {   const char *pr = BymlStr(&y, BymlGet(&y, a, "PrimitiveType")); snprintf(o->prim, sizeof o->prim, "%s", pr ? pr : ""); }
            o->extra[0] = 0;
            swprintf(o->file, 96, L"%ls", pf->file);
            V3Name *e = V3NameGet(v, nm, 0); int shA; char ab[40];
            if (!strncmp(nm, "Stage_", 6) && strstr(nm, "Ground_")) snprintf(o->kind, sizeof o->kind, "[not drawn: the low-poly copy of the island under Rainbow Road]");
            else if (V3AreaLabel(nm, &shA, ab)) snprintf(o->kind, sizeof o->kind, e && e->ent[0] ? "[drawn: %s]" : "[not drawn: not handled by the view]", e ? e->ent : "");
            else { char sh[VOX_MATN], kd[VOX_MATN]; V3ObjShort(nm, sh, sizeof sh); snprintf(kd, sizeof kd, "%s", !strncmp(nm, "Stage_", 6) ? nm + 6 : sh);
                   size_t L = strlen(kd); if (L > 3 && !strcmp(kd + L - 3, "_00")) kd[L - 3] = 0;
                   snprintf(o->kind, sizeof o->kind, "[in the list as: Stage > Rainbow Road > %s]", kd); }
            wchar_t mp[2400]; o->model = V3ModelPath(v, root, nm, 0, mp, 2400);
            swprintf(o->mpath, 300, L"%ls", o->model ? mp : L"");
        }
        free(b);
    }
    {   // the foliage (Foliage\<scene>\FoliageInstance.byml: trees, bushes, grass...; see V3GatherActors)
        wchar_t bf[2][200]; V3BancFolders(v, bf); const wchar_t *sc = !wcsncmp(bf[0], L"World_", 6) ? bf[0] + 6 : bf[0];
        wchar_t fp[2300]; swprintf(fp, 2300, L"%ls\\Foliage\\%ls\\FoliageInstance.byml", root, sc);
        size_t zn; unsigned char *z = VoxReadFile(fp, &zn);
        if (!z) { swprintf(fp, 2300, L"%ls\\Foliage\\%ls\\FoliageInstance.byml.zs", root, sc); z = VoxReadFile(fp, &zn); }
        size_t bn = 0; unsigned char *b = z ? VoxUnzstd(z, zn, &bn) : NULL; free(z);
        if (b) {
            files++;
            Byml y; BymlNode r = BymlOpen(&y, b, bn);
            for (int i = 0; i < BymlCount(&y, r); i++) {
                BymlNode a = BymlAt(&y, r, i);
                const char *nm = BymlStr(&y, BymlGet(&y, a, "actor_name")); if (!nm) continue;
                BymlNode t = BymlGet(&y, a, "pos");
                float x = BymlFloat(BymlAt(&y, t, 0), 0), yy = BymlFloat(BymlAt(&y, t, 1), 0), zz = BymlFloat(BymlAt(&y, t, 2), 0);
                float d = sqrtf((x - wx) * (x - wx) + (zz - wz) * (zz - wz)); if (d > 200) continue;
                if (n == cap) { Hit *nh = (Hit *)realloc(h, (size_t)cap * 2 * sizeof(Hit)); if (!nh) break; h = nh; cap *= 2; }
                Hit *o = h + n++; o->d = d; o->x = x; o->y = yy; o->z = zz; snprintf(o->name, sizeof o->name, "%s", nm);
                o->prim[0] = 0; o->extra[0] = 0;
                swprintf(o->file, 96, L"Foliage\\%ls", sc);
                V3Name *e = V3NameGet(v, nm, 0);
                if (x < bx0 || x > bx1 || zz < bz0 || zz > bz1) snprintf(o->kind, sizeof o->kind, "[outside this area]");
                else if (e && e->ent[0]) snprintf(o->kind, sizeof o->kind, "[drawn: %s]", e->ent);
                else if (e && e->why[0]) snprintf(o->kind, sizeof o->kind, "[not drawn: %s]", e->why);
                else snprintf(o->kind, sizeof o->kind, "[not drawn: not handled by the view]");
                wchar_t mp[2400]; o->model = V3ModelPath(v, root, nm, 0, mp, 2400);
                swprintf(o->mpath, 300, L"%ls", o->model ? mp : L"");
            }
            free(b);
        }
    }
    for (int c = 0; c < v->ncpt; c++) {                     // collectibles inside an island whose way in is near here
        const struct V3CPt *q = &v->cpt[c]; if (!q->island[0]) continue;
        float d = sqrtf((q->T[0] - wx) * (q->T[0] - wx) + (q->T[2] - wz) * (q->T[2] - wz)); if (d > 200) continue;
        if (n == cap) { Hit *nh = (Hit *)realloc(h, (size_t)cap * 2 * sizeof(Hit)); if (!nh) break; h = nh; cap *= 2; }
        Hit *o = h + n++; memset(o, 0, sizeof *o); o->d = d; o->x = q->T[0]; o->y = q->T[1]; o->z = q->T[2];
        snprintf(o->name, sizeof o->name, "%s", q->inm); swprintf(o->file, 96, L"%hs", q->island);
        if (V3CollName(v->clist[q->list])) snprintf(o->kind, sizeof o->kind, "[drawn: Collectable > %s, inside the drawn island]", V3CollName(v->clist[q->list]));
        else snprintf(o->kind, sizeof o->kind, "[drawn: Marker: %s, at the island's way in]", v->clist[q->list]);
        int eo = swprintf(o->extra, 400, L"   [list: %hs] [inside %hs]", v->clist[q->list], q->island);
        if (q->ms[0]) { wchar_t ml[600]; V3MissionLine(v, q->ms, ml, 600); swprintf(o->extra + eo, 400 - eo, L"   [%ls]", ml); }
        o->model = 1;
    }
    SetCursor(oc);
    for (int i = 1; i < n; i++) { Hit t = h[i]; int j = i - 1; while (j >= 0 && h[j].d > t.d) { h[j + 1] = h[j]; j--; } h[j + 1] = t; }   // nearest first
    // can the view read each model? (tried once per model file, for the first 1500 shown)
    wchar_t (*seen)[300] = (wchar_t (*)[300])calloc(400, sizeof *seen); int *seenOk = (int *)calloc(400, sizeof(int)), nseen = 0;
    int *rd = (int *)calloc((size_t)(n ? n : 1), sizeof(int));     // 0 unknown, 1 reads, -1 can't be read
    for (int i = 0; i < n && i < 1500 && seen && seenOk && rd; i++) {
        if (!h[i].model || !h[i].mpath[0]) continue;
        int q = 0; while (q < nseen && wcscmp(seen[q], h[i].mpath)) q++;
        if (q == nseen) {
            if (nseen >= 400) continue;
            VoxPart *m = (VoxPart *)calloc(1, sizeof(VoxPart)); int ok = m && VoxLoadBfres(m, h[i].mpath) && m->nti;
            if (m) { VoxFreePart(m); free(m); }
            wcscpy(seen[q], h[i].mpath); seenOk[q] = ok ? 1 : -1; nseen++;
        }
        rd[i] = seenOk[q];
    }
    size_t cap2 = 600 + (size_t)n * 960; wchar_t *txt = (wchar_t *)malloc(cap2 * sizeof(wchar_t)); if (!txt) { free(h); return; }
    size_t o = (size_t)swprintf(txt, cap2, L"Placed objects within 200 m of x %.1f, z %.1f (%d placement files read). Nearest first:\r\n"
                                L"distance   position x, y (height), z   name   (folder\\file)   [model file found / can't be read / no model]   [drawn: list entry] or [not drawn: why]\r\n\r\n", wx, wz, files);
    for (int i = 0; i < n && i < 1500; i++)
        o += (size_t)swprintf(txt + o, cap2 - o, L"%6.0f m   %.1f, %.1f, %.1f   %hs%hs%hs%hs   (%ls)%ls   %hs%ls\r\n", h[i].d, h[i].x, h[i].y, h[i].z, h[i].name,
                              h[i].prim[0] ? "   [shape: " : "", h[i].prim, h[i].prim[0] ? "]" : "", h[i].file,
                              h[i].model ? (rd && rd[i] < 0 ? L"   [model, can't be read]" : L"   [model]") : L"   [no model]", h[i].kind, h[i].extra);
    if (!n) swprintf(txt + o, cap2 - o, L"(none)");
    wchar_t tt[120]; swprintf(tt, 120, L"Objects near x %.0f, z %.0f", wx, wz);
    V3ShowText(v, tt, txt);
    free(txt); free(h); free(seen); free(seenOk); free(rd);
}

static LRESULT CALLBACK V3TextProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SIZE) { HWND e = GetDlgItem(h, 1); if (e) MoveWindow(e, 0, 0, LOWORD(lp), HIWORD(lp), TRUE); return 0; }
    return DefWindowProcW(h, msg, wp, lp);
}
/* the Controls window (not modal: it can stay open beside the view) */
static LRESULT CALLBACK V3CtlProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_COMMAND:
        if (LOWORD(wp) == IDCANCEL || LOWORD(wp) == IDOK) { DestroyWindow(h); return 0; }
        if (LOWORD(wp) == 101 && HIWORD(wp) == BN_CLICKED) { V3WalkSetInverted(SendMessageW((HWND)lp, BM_GETCHECK, 0, 0) == BST_CHECKED); return 0; }
        break;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY: { V3 *v = (V3 *)GetWindowLongPtrW(h, GWLP_USERDATA); if (v && v->ctlWnd == h) v->ctlWnd = NULL; return 0; }
    }
    return DefWindowProcW(h, msg, wp, lp);
}
void UiSkinWindow(HWND top);
// the text window's box: Ctrl+A selects everything (a multi-line edit box doesn't by itself)
static LRESULT CALLBACK V3TextEditSub(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
    (void)id; (void)ref;
    if (msg == WM_KEYDOWN && wp == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) { SendMessageW(h, EM_SETSEL, 0, -1); return 0; }
    if (msg == WM_CHAR && wp == 1) return 0;                 // (Ctrl+A's character: no beep)
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, V3TextEditSub, 32);
    return DefSubclassProc(h, msg, wp, lp);
}
static void V3ShowText(V3 *v, const wchar_t *title, const wchar_t *text) {   // a resizable, non-modal window with read-only text
    static int reg = 0;
    if (!reg) {
        WNDCLASSEXW wc; ZeroMemory(&wc, sizeof wc); wc.cbSize = sizeof wc; wc.lpfnWndProc = V3TextProc; wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hbrBackground = CreateSolidBrush(UI_BG); wc.lpszClassName = L"AlsarcVox3DText";
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1)); RegisterClassExW(&wc); reg = 1;
    }
    RECT r; GetWindowRect(v->wnd, &r);
    HWND h = CreateWindowExW(0, L"AlsarcVox3DText", title, WS_OVERLAPPEDWINDOW | WS_VISIBLE, r.left + V3S(v, 60), r.top + V3S(v, 60), V3S(v, 760), V3S(v, 560), v->wnd, NULL, GetModuleHandleW(NULL), NULL);
    if (!h) return;
    HWND e = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | WS_VSCROLL | WS_HSCROLL | ES_AUTOVSCROLL | ES_AUTOHSCROLL, 0, 0, 10, 10, h, (HMENU)1, NULL, NULL);
    if (e) SetWindowSubclass(e, V3TextEditSub, 32, 0);
    SendMessageW(e, WM_SETFONT, (WPARAM)v->font, TRUE); SendMessageW(e, EM_SETLIMITTEXT, 0, 0);
    SetWindowTextW(e, text);
    UiSkinWindow(h);
    RECT cr; GetClientRect(h, &cr); MoveWindow(e, 0, 0, cr.right, cr.bottom, TRUE);
}
static void V3ShowControls(V3 *v) {
    if (v->ctlWnd) { SetForegroundWindow(v->ctlWnd); return; }
    static int reg = 0;
    if (!reg) {
        WNDCLASSEXW wc; ZeroMemory(&wc, sizeof wc); wc.cbSize = sizeof wc; wc.lpfnWndProc = V3CtlProc; wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hbrBackground = CreateSolidBrush(UI_BG); wc.lpszClassName = L"AlsarcVox3DControls";
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1)); RegisterClassExW(&wc); reg = 1;
    }
    const wchar_t *txt =
        L"Mouse\r\n"
        L"   Left-drag\tturn the view around\r\n"
        L"   Right-drag or middle-drag\tmove the view\r\n"
        L"   Wheel\tzoom in and out\r\n"
        L"   Double-click\treset the view\r\n"
        L"   Right-click the ground\t(terrain maps) open that area in full\r\n\tdetail, copy the coordinates, or list the\r\n\tplaced objects near there\r\n"
        L"   Right-click the map\t(DKB layer maps) copy the coordinates, or\r\n\tlist the placed objects near there\r\n"
        L"   Click an edge arrow\t(full-detail areas) move to the next area\r\n"
        L"\r\nKeys (click the view first)\r\n"
        L"   R or Home\treset the view\r\n"
        L"   T\tlook straight down (top view)\r\n"
        L"\r\nWalk the world (Mario Kart World's whole map: tick it in the panel)\r\n"
        L"   Click the view\tcapture the mouse (Esc lets it go)\r\n"
        L"   Mouse\tlook around\r\n"
        L"   W A S D\tmove forward, left, back, right\r\n"
        L"   C\tcollisions on / off (the tick box too)\r\n"
        L"   Collisions on\twalk with gravity: Space jumps, Ctrl runs\r\n"
        L"   Space twice\tfly / stop flying (flying down onto the ground lands)\r\n"
        L"   Flying\tSpace / Shift up / down, Ctrl twice as fast\r\n"
        L"   Wheel\tslower / faster: 1 x a notch (1 to 100 times, 10 at first)\r\n"
        L"   Save\ta save point: where you are, the options and ticks (walking starts there next time)\r\n"
        L"\r\nBelow the Controls button: the place under the cursor. On terrain maps: the\r\n"
        L"game's world coordinates in metres (0 = the middle of the map), the height,\r\n"
        L"and the 125 m square (the X / Z in the light probe file names).";
    int W = V3S(v, 540), H = V3S(v, 420);
    RECT r; GetWindowRect(v->wnd, &r);
    HWND h = CreateWindowExW(WS_EX_TOOLWINDOW, L"AlsarcVox3DControls", L"3D view controls", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                             r.left + V3S(v, 40), r.bottom - H - V3S(v, 60), W, H, v->wnd, NULL, GetModuleHandleW(NULL), NULL);
    if (!h) return;
    SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)v);
    RECT cr; GetClientRect(h, &cr); int m = V3S(v, 14);
    HWND st = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, m, m, cr.right - 2 * m, cr.bottom - 3 * m - V3S(v, 30), h, NULL, NULL, NULL);
    SendMessageW(st, WM_SETFONT, (WPARAM)v->font, TRUE);
    {   // tab stops for the two columns: a STATIC doesn't expand tabs to a set position, so lay the text out with spaces
        HDC dc = GetDC(st); HGDIOBJ of = SelectObject(dc, v->font);
        wchar_t out[3000]; size_t o = 0; const wchar_t *s2 = txt; int col = V3S(v, 200);
        SIZE sp; GetTextExtentPoint32W(dc, L" ", 1, &sp); if (sp.cx < 1) sp.cx = 4;
        while (*s2 && o < 2900) {
            const wchar_t *e = wcsstr(s2, L"\r\n"); size_t ln = e ? (size_t)(e - s2) : wcslen(s2);
            const wchar_t *tab = wmemchr(s2, L'\t', ln);
            if (tab) {
                size_t a = (size_t)(tab - s2); wmemcpy(out + o, s2, a); o += a;
                SIZE ts; GetTextExtentPoint32W(dc, s2, (int)a, &ts);
                int pad = (col - ts.cx) / sp.cx; if (pad < 2) pad = 2; for (int i = 0; i < pad && o < 2900; i++) out[o++] = L' ';
                wmemcpy(out + o, tab + 1, ln - a - 1); o += ln - a - 1;
            } else { wmemcpy(out + o, s2, ln); o += ln; }
            if (e) { out[o++] = L'\r'; out[o++] = L'\n'; s2 = e + 2; } else break;
        }
        out[o] = 0;
        RECT need = { 0, 0, 2000, 0 }; DrawTextW(dc, out, -1, &need, DT_CALCRECT | DT_NOPREFIX | DT_LEFT);      // size the window to the text
        SelectObject(dc, of); ReleaseDC(st, dc); SetWindowTextW(st, out);
        int cw = need.right + 2 * m + V3S(v, 8), ch = need.bottom + 3 * m + V3S(v, 30) + V3S(v, 6);
        RECT wr = { 0, 0, cw, ch }; AdjustWindowRectEx(&wr, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_TOOLWINDOW);
        int ww = wr.right - wr.left, wh = wr.bottom - wr.top, top = r.bottom - wh - V3S(v, 60); if (top < r.top) top = r.top;
        SetWindowPos(h, NULL, r.left + V3S(v, 40), top, ww, wh, SWP_NOZORDER | SWP_NOACTIVATE);
        GetClientRect(h, &cr);
        MoveWindow(st, m, m, cr.right - 2 * m, need.bottom + V3S(v, 6), FALSE);
    }
    HWND b = CreateWindowExW(0, L"BUTTON", L"Close", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, cr.right - m - V3S(v, 100), cr.bottom - m - V3S(v, 30), V3S(v, 100), V3S(v, 30), h, (HMENU)IDCANCEL, NULL, NULL);
    SendMessageW(b, WM_SETFONT, (WPARAM)v->font, TRUE);
    HWND inv = CreateWindowExW(0, L"BUTTON", L"Invert mouse up / down when walking", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                               m, cr.bottom - m - V3S(v, 30), cr.right - 3 * m - V3S(v, 100), V3S(v, 30), h, (HMENU)(INT_PTR)101, NULL, NULL);
    SendMessageW(inv, WM_SETFONT, (WPARAM)v->font, TRUE); SendMessageW(inv, BM_SETCHECK, V3WalkInverted() ? BST_CHECKED : BST_UNCHECKED, 0);
    UiSkinWindow(h);
    v->ctlWnd = h;
}

static void V3TerrainMenu(V3 *v, int mx, int my) {
    float P[3];
    int hit = V3PickGround(v, mx, my, P);
    const float *W = v->part.terrWorld;
    HMENU m = CreatePopupMenu();
    wchar_t t[200];
    if (hit) swprintf(t, 200, L"Open this area in full detail (%.0f \x00D7 %.0f units around here)", V3_AREA * W[2], V3_AREA * W[2]);
    AppendMenuW(m, MF_STRING | (hit ? 0 : MF_GRAYED), 1, hit ? t : L"Right-click the ground to open that area in full detail");
    wchar_t ct[160] = L"";
    if (hit) {
        float half = v->part.terrWorld[3] * v->part.terrWorld[2] / 2;
        swprintf(ct, 160, L"x %.1f, z %.1f, height %.1f", P[0] - half, P[2] - half, P[1]);
        wchar_t mt[200]; swprintf(mt, 200, L"Copy coordinates (%ls)", ct); AppendMenuW(m, MF_STRING, 2, mt);
        AppendMenuW(m, MF_STRING, 3, L"List placed objects near here (200 m)...");
    }
    POINT pt = { mx, my }; ClientToScreen(v->gl, &pt);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, v->wnd, NULL);
    DestroyMenu(m);
    if (cmd == 2 && OpenClipboard(v->wnd)) {
        EmptyClipboard(); size_t n = (wcslen(ct) + 1) * sizeof(wchar_t);
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n); if (g) { memcpy(GlobalLock(g), ct, n); GlobalUnlock(g); SetClipboardData(CF_UNICODETEXT, g); }
        CloseClipboard(); return;
    }
    if (cmd == 3 && hit && v->loading) { MessageBoxW(v->wnd, L"The view is still loading - try again when it has finished.", L"Objects near here", MB_OK | MB_ICONINFORMATION); return; }
    if (cmd == 3 && hit) { float half = v->part.terrWorld[3] * v->part.terrWorld[2] / 2; V3ListObjectsNear(v, P[0] - half, P[2] - half); return; }
    if (cmd != 1 || !hit || !(W[2] > 0)) return;
    // the spot in .tscb units; the area snapped to the smallest tiles' grid (0.5) so their samples line up exactly
    float cx = W[0] + P[0] / W[2], cz = W[1] + P[2] / W[2];
    float ax = W[0] + roundf((cx - V3_AREA / 2 - W[0]) * 2) / 2, az = W[1] + roundf((cz - V3_AREA / 2 - W[1]) * 2) / 2;
    if (ax < W[0]) ax = W[0]; if (az < W[1]) az = W[1];
    if (ax + V3_AREA > W[0] + W[3]) ax = W[0] + W[3] - V3_AREA; if (az + V3_AREA > W[1] + W[3]) az = W[1] + W[3] - V3_AREA;
    wchar_t geom[120]; swprintf(geom, 120, L"terrainarea:%g,%g,%g,%d", ax, az, V3_AREA, v->ovlSel);   // (same ground colouring)
    wchar_t title[600]; const wchar_t *base = wcsncmp(v->title, L"3D view - ", 10) ? v->title : v->title + 10;
    wchar_t b2[512]; swprintf(b2, 512, L"%ls", base); wchar_t *at = wcsstr(b2, L" - area at "); if (at) *at = 0;
    swprintf(title, 600, L"%ls - area at x %.0f, z %.0f", b2, (ax + V3_AREA / 2) * W[2], (az + V3_AREA / 2) * W[2]);
    g_v3Place.length = sizeof g_v3Place;                 // the area's window: the same size as this one (maximised if it is)
    g_v3PlaceSet = GetWindowPlacement(v->wnd, &g_v3Place);
    Vox3DOpen(v->owner, v->dir, geom, title, v->font, v->dpi);
    g_v3PlaceSet = 0;
}

/* ---- DKB layer maps: right-click menu (copy the coordinates, list what's placed near there) ---- */
// the point under the cursor, from the depth buffer (the layer's own world coordinates); 0 if nothing is there
static int V3PickDepth(V3 *v, int mx, int my, float q[3]) {
    if (!v->rc) return 0;
    RECT rc; GetClientRect(v->gl, &rc); int w = rc.right > 0 ? rc.right : 1, h = rc.bottom > 0 ? rc.bottom : 1;
    wglMakeCurrent(v->dc, v->rc); float d = 1; glReadPixels(mx, h - 1 - my, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
    if (!(d < 1.0f && d > 0)) return 0;
    float nearp = V3OrbitNear(v), farp = V3OrbitFar(v), fy = nearp * 0.45f, fx = fy * w / h;
    float zn = 2 * d - 1, ze = -(2 * farp * nearp) / ((farp + nearp) - zn * (farp - nearp));
    q[0] = (2.0f * (mx + 0.5f) / w - 1) * fx * -ze / nearp; q[1] = (1 - 2.0f * (my + 0.5f) / h) * fy * -ze / nearp; q[2] = ze;
    q[0] -= v->panx; q[1] -= v->pany; q[2] += v->dist;
    float cp = cosf(-v->pitch * 3.14159265f / 180), sp = sinf(-v->pitch * 3.14159265f / 180);
    float y1 = q[1] * cp - q[2] * sp, z1 = q[1] * sp + q[2] * cp; q[1] = y1; q[2] = z1;
    float cy = cosf(-v->yaw * 3.14159265f / 180), sy_ = sinf(-v->yaw * 3.14159265f / 180);
    float x2 = q[0] * cy + q[2] * sy_, z2 = -q[0] * sy_ + q[2] * cy; q[0] = x2; q[2] = z2;
    for (int i = 0; i < 3; i++) q[i] += v->drawCentre[i];
    return 1;
}
static int V3EntryNamed(const V3 *v, const char *nm) {
    for (int e = 0; e < v->part.nmat && e < VOX_MAXMAT; e++) if (!strcmp(v->part.matName[e], nm)) return e;
    return -1;
}
// the stage's placements within V3_NEAR_M metres (across the ground) of a point: the open scenario's lists, nearest first,
// with what the map did with each
#define V3_NEAR_M 100.0f
// the "No model: <kind>: <name>" entry drawn for an object name, if any
static int V3NoModelEntry(V3 *v, const char *nm, char *en, size_t n) {
    static const char *const k[3] = { "Not found", "Effect only", "Logic only" };
    for (int q = 0; q < 3; q++) { char t[80]; snprintf(t, sizeof t, "%s: %s", k[q], nm); snprintf(en, n, "No model: %.53s", t); if (V3EntryNamed(v, en) >= 0) return 1; }
    return 0;
}
static void V3DkbListNear(V3 *v, const float P[3]) {
    int scn = _wtoi(v->geom + 9); if (scn < 1) scn = 1;
    const wchar_t *fn = wcsrchr(v->dir, L'\\'); fn = fn ? fn + 1 : v->dir;
    char stage[128]; snprintf(stage, sizeof stage, "%ls", fn); { char *d = strchr(stage, '.'); if (d) *d = 0; }
    HCURSOR oc = SetCursor(LoadCursor(NULL, IDC_WAIT));
    size_t sn; unsigned char *sarc = V3ReadUnz(v->dir, &sn);
    char bn[160]; snprintf(bn, sizeof bn, "%s.byml", stage);
    size_t yn = 0; const unsigned char *yb = sarc ? V3SarcGet(sarc, sn, bn, &yn) : NULL;
    if (!yb) { SetCursor(oc); free(sarc); MessageBoxW(v->wnd, L"The stage file couldn't be read.", L"Objects near here", MB_OK | MB_ICONWARNING); return; }
    Byml y; BymlNode root = BymlOpen(&y, yb, yn);
    BymlNode sc = root.type == 0xC0 ? BymlAt(&y, root, (scn <= BymlCount(&y, root) ? scn : BymlCount(&y, root)) - 1) : root;
    typedef struct { float d, x, y, z; char name[80], list[24], label[200], mat[40]; char kind[200]; } Hit;
    int cap = 1024, n = 0; Hit *h = (Hit *)malloc(cap * sizeof(Hit)); if (!h) { free(sarc); SetCursor(oc); return; }
    static const char *lists[] = { "ObjectList", "PlacementList", "HighPriorityObjectList", "VoxelObjList", "AreaList", "PlayerList", "DebugList" };
    for (int li = 0; li < 7; li++) {
        BymlNode L = BymlGet(&y, sc, lists[li]);
        for (int i = 0; i < BymlCount(&y, L); i++) {
            BymlNode o = BymlAt(&y, L, i);
            const char *nm = BymlStr(&y, BymlGet(&y, o, "ObjectName")); if (!nm) nm = BymlStr(&y, BymlGet(&y, o, "UnitConfigName")); if (!nm) continue;
            float T[3]; V3BymlVec(&y, o, "Translate", T);
            float d = sqrtf((T[0] - P[0]) * (T[0] - P[0]) + (T[2] - P[2]) * (T[2] - P[2])); if (d > V3_NEAR_M) continue;
            if (n == cap) { Hit *nh = (Hit *)realloc(h, (size_t)cap * 2 * sizeof(Hit)); if (!nh) break; h = nh; cap *= 2; }
            Hit *e = h + n++; memset(e, 0, sizeof *e); e->d = d; e->x = T[0]; e->y = T[1]; e->z = T[2];
            snprintf(e->name, sizeof e->name, "%s", nm); snprintf(e->list, sizeof e->list, "%s", lists[li]);
            const char *dn = BymlStr(&y, BymlGet(&y, o, "DisplayName")); if (dn) snprintf(e->label, sizeof e->label, "%s", dn);
            const char *mt = BymlStr(&y, BymlGet(&y, o, "MaterialType"));
            if (mt && mt[0] && strcmp(mt, "Invalid")) snprintf(e->mat, sizeof e->mat, "%s %d", mt, (int)BymlFloat(BymlGet(&y, o, "MaterialTypeSlotId"), 0));
            // what the map did with it
            char en[VOX_MATN];
            if (!strncmp(nm, "Bananamond", 10) || !strncmp(nm, "Fossil", 6)) snprintf(e->kind, sizeof e->kind, "[drawn: Collectable (if in the game's list for this stage)]");
            else if (strstr(nm, "ManualPlacement")) snprintf(e->kind, sizeof e->kind, "[not drawn: an editor guide]");
            else if (!strncmp(nm, "Placeholder", 11)) {   // (.355: say whether it really was drawn - PlaceholderForestLevelSurfaceObj19, user 20:14)
                snprintf(en, sizeof en, "Surface object: %.46s", nm + 11);
                if (V3EntryNamed(v, en) >= 0) {   // (.356: and where it is in the list - grouped with its kind's others: user .355 couldn't find it)
                    char grp[VOX_MATN]; if (V3SubOf(en, grp)) snprintf(e->kind, sizeof e->kind, "[drawn: %s - inside the list group \"%s\"]", en, grp);
                    else snprintf(e->kind, sizeof e->kind, "[drawn: %s]", en); }
                else if (v->dkbSurfFile) snprintf(e->kind, sizeof e->kind, "[not drawn: its kind was left out of the surface objects (%s) - too many to draw at this resolution, or no model; try a higher resolution]", en);
                else snprintf(e->kind, sizeof e->kind, "[not drawn: a surface object, and this scenario has no surface placement file]"); }
            else if (li == 3 && !V3BymlBool(&y, o, "IsCreateActor", 0)) snprintf(e->kind, sizeof e->kind, "[drawn: baked into the terrain field]");
            else if (li >= 4) snprintf(e->kind, sizeof e->kind, "[not drawn: %s]", li == 4 ? "an area" : li == 5 ? "a player start" : "a debug point");
            else if ((snprintf(en, sizeof en, "Object: %.54s", nm), V3EntryNamed(v, en) >= 0) || (snprintf(en, sizeof en, "Object: %.24s (cloud material holder)", nm), V3EntryNamed(v, en) >= 0) || (snprintf(en, sizeof en, "Object: %.24s (material holder)", nm), V3EntryNamed(v, en) >= 0)) snprintf(e->kind, sizeof e->kind, "[drawn: %s]", en);
            else if (V3NoModelEntry(v, nm, en, sizeof en)) snprintf(e->kind, sizeof e->kind, "[drawn: %s - a grey box]", en);
            else snprintf(e->kind, sizeof e->kind, "[drawn into the Material entries (a voxel part), or not drawn]");
        }
    }
    free(sarc); SetCursor(oc);
    for (int i = 1; i < n; i++) { Hit t = h[i]; int j = i - 1; while (j >= 0 && h[j].d > t.d) { h[j + 1] = h[j]; j--; } h[j + 1] = t; }   // nearest first
    size_t cap2 = 600 + (size_t)n * 700; wchar_t *txt = (wchar_t *)malloc(cap2 * sizeof(wchar_t)); if (!txt) { free(h); return; }
    size_t o = (size_t)swprintf(txt, cap2, L"Placed objects within %.0f m of x %.1f, z %.1f (height %.1f), scenario %d. Nearest first:\r\n"
                                L"distance   position x, y (height), z   name   (list)   [material]   game label   [drawn: list entry] or [not drawn: why]\r\n\r\n", V3_NEAR_M, P[0], P[2], P[1], scn);
    {   // the surface clicked: the nearest drawn (ticked) vertex within 3 m, its list entry and what made it (.304)
        VoxPart *pp = &v->part; size_t bv = (size_t)-1; float bd = 9;
        if (pp->tv && pp->tvm) for (size_t q = 0; q < pp->ntv; q++) { unsigned e = pp->tvm[q]; if (e >= VOX_MAXMAT || v->hidden[e]) continue;
            const float *w = pp->tv + q * 3; float d = (w[0] - P[0]) * (w[0] - P[0]) + (w[1] - P[1]) * (w[1] - P[1]) + (w[2] - P[2]) * (w[2] - P[2]); if (d < bd) { bd = d; bv = q; } }
        if (bv != (size_t)-1) {
            const char *src = "(not recorded: a marker, box, surface object or the like)"; float sT[3] = { 0, 0, 0 }; int hasT = 0;
            for (int r = 0; r < v->dkbNSrc; r++) if (bv >= v->dkbSrc[r].v0 && bv < v->dkbSrc[r].v1) { src = v->dkbSrc[r].nm; memcpy(sT, v->dkbSrc[r].T, 12); hasT = 1; break; }
            const float *w = pp->tv + bv * 3;
            o += (size_t)swprintf(txt + o, cap2 - o, L"The surface clicked (%.1f, %.1f, %.1f): %ls - made by %ls", w[0], w[1], w[2], V3W(pp->matName[pp->tvm[bv]]), V3W(src));
            if (hasT) o += (size_t)swprintf(txt + o, cap2 - o, L" placed at %.1f, %.1f, %.1f", sT[0], sT[1], sT[2]);
            o += (size_t)swprintf(txt + o, cap2 - o, L"\r\n\r\n");
        } else o += (size_t)swprintf(txt + o, cap2 - o, L"The surface clicked: nothing drawn within 3 m\r\n\r\n");
    }
    for (int i = 0; i < n && i < 2000; i++) {
        wchar_t lab[200] = L""; if (h[i].label[0]) MultiByteToWideChar(CP_UTF8, 0, h[i].label, -1, lab, 200);
        o += (size_t)swprintf(txt + o, cap2 - o, L"%6.1f m   %.1f, %.1f, %.1f   %ls   (%hs)%hs%hs%hs   %ls   %ls\r\n", h[i].d, h[i].x, h[i].y, h[i].z, V3W(h[i].name), h[i].list,
                              h[i].mat[0] ? "   [" : "", h[i].mat, h[i].mat[0] ? "]" : "", lab, V3W(h[i].kind));
    }
    if (!n) swprintf(txt + o, cap2 - o, L"(none)");
    wchar_t tt[120]; swprintf(tt, 120, L"Objects near x %.0f, z %.0f", P[0], P[2]);
    V3ShowText(v, tt, txt);
    free(txt); free(h);
}
static void V3LayerMenu(V3 *v, int mx, int my) {
    float P[3]; int hit = V3PickDepth(v, mx, my, P);
    HMENU m = CreatePopupMenu(); wchar_t ct[160] = L"";
    if (hit) {
        swprintf(ct, 160, L"x %.1f, y %.1f, z %.1f", P[0], P[1], P[2]);
        wchar_t mt[200]; swprintf(mt, 200, L"Copy coordinates (%ls)", ct); AppendMenuW(m, MF_STRING, 2, mt);
        wchar_t lt[120]; swprintf(lt, 120, L"List placed objects near here (%.0f m)...", V3_NEAR_M); AppendMenuW(m, MF_STRING, 3, lt);
    } else AppendMenuW(m, MF_STRING | MF_GRAYED, 1, L"Right-click something in the map to copy its coordinates or list what's near it");
    POINT pt = { mx, my }; ClientToScreen(v->gl, &pt);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, v->wnd, NULL);
    DestroyMenu(m);
    if (cmd == 2 && OpenClipboard(v->wnd)) {
        EmptyClipboard(); size_t nb = (wcslen(ct) + 1) * sizeof(wchar_t);
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, nb); if (g) { memcpy(GlobalLock(g), ct, nb); GlobalUnlock(g); SetClipboardData(CF_UNICODETEXT, g); }
        CloseClipboard(); return;
    }
    if (cmd == 3 && v->loading) { MessageBoxW(v->wnd, L"The view is still loading - try again when it has finished.", L"Objects near here", MB_OK | MB_ICONINFORMATION); return; }
    if (cmd == 3) V3DkbListNear(v, P);
}

/* ------------------------------------------------------------------ GL child window: mouse and paint */
static LRESULT CALLBACK V3GLProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    V3 *v = (V3 *)GetWindowLongPtrW(GetParent(hwnd), GWLP_USERDATA);
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(hwnd, &ps); if (v && v->rc) V3Render(v); EndPaint(hwnd, &ps); return 0; }
    case WM_SIZE: InvalidateRect(hwnd, NULL, FALSE); return 0;
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
        if (!v) break;
        if (v->walk) { V3WalkCapture(v); V3WalkInfo(v); return 0; }          // walking: a click captures the mouse
        v->rdown.x = (short)LOWORD(lp); v->rdown.y = (short)HIWORD(lp); v->rmoved = 0; V3ProbeTip(v, -1, 0, 0); V3SoundTip(v, -1, 0, 0);          // (a click: no movement till the button is let go)
        SetFocus(hwnd); SetCapture(hwnd);
        v->dragging = msg == WM_LBUTTONDOWN ? 1 : 2;
        v->last.x = (short)LOWORD(lp); v->last.y = (short)HIWORD(lp);
        return 0;
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP:
        if (v && v->walk) return 0;
        if (v) v->dragging = 0;
        ReleaseCapture();
        if (v && msg == WM_RBUTTONUP && !v->rmoved && v->partOk && v->haveMesh && v->part.gridW > 1) V3TerrainMenu(v, (short)LOWORD(lp), (short)HIWORD(lp));
        else if (v && msg == WM_RBUTTONUP && !v->rmoved && v->partOk && v->haveMesh && V3IsDkbLayer(v)) V3LayerMenu(v, (short)LOWORD(lp), (short)HIWORD(lp));
        if (v && msg == WM_LBUTTONUP && !v->rmoved && v->haveMesh) { int k = V3ArrowAt(v, (short)LOWORD(lp), (short)HIWORD(lp)); if (k >= 0) V3GoArea(v, k); }
        return 0;
    case WM_SETCURSOR:
        if (v && LOWORD(lp) == HTCLIENT && v->arrowHot >= 0) { SetCursor(LoadCursor(NULL, IDC_HAND)); return TRUE; }
        break;
    case WM_MOUSELEAVE: if (v) { v->tracking = 0; V3UpdateCoord(v, 0, 0, 0); if (v->arrowHot >= 0) { v->arrowHot = -1; InvalidateRect(hwnd, NULL, FALSE); } } return 0;
    case WM_LBUTTONDBLCLK: if (v && v->walk) return 0; if (v) { V3ResetView(v); InvalidateRect(hwnd, NULL, FALSE); } return 0;
    case WM_CAPTURECHANGED: if (v && v->walk && v->wCap && (HWND)lp != hwnd) { v->wCap = 0; ClipCursor(NULL); ShowCursor(TRUE); V3WalkInfo(v); } return 0;
    case WM_KILLFOCUS: if (v && v->walk) { V3WalkRelease(v); V3WalkInfo(v); } return 0;
    case WM_MOUSEMOVE:
        if (v && v->walk) {                                   // walking: look around (the cursor is kept in the middle)
            if (!v->wCap) return 0;
            POINT pt; GetCursorPos(&pt);
            int dx = pt.x - v->wCentre.x, dy = pt.y - v->wCentre.y;
            if (!dx && !dy) return 0;
            v->wyaw += dx * 0.15f; v->wpitch += (V3WalkInverted() ? -dy : dy) * 0.15f;   // (Controls: invert up / down)
            if (v->wyaw >= 360) v->wyaw -= 360; if (v->wyaw < 0) v->wyaw += 360;
            if (v->wpitch > 89) v->wpitch = 89; if (v->wpitch < -89) v->wpitch = -89;
            SetCursorPos(v->wCentre.x, v->wCentre.y);
            // (the movement timer gets no turn while mouse moves keep coming: a step here too - it goes by the time since the last)
            if (GetTickCount() - v->wLastT >= 10) V3WalkStep(v);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        if (v && v->dragging) {
            int x = (short)LOWORD(lp), y = (short)HIWORD(lp), dx = x - v->last.x, dy = y - v->last.y;
            if (abs(x - v->rdown.x) > 3 || abs(y - v->rdown.y) > 3) v->rmoved = 1;
            v->last.x = x; v->last.y = y;
            if (v->dragging == 1) {
                v->yaw += dx * 0.4f; v->pitch += dy * 0.4f;
                if (v->pitch > 89) v->pitch = 89; if (v->pitch < -89) v->pitch = -89;
            } else {
                RECT rc; GetClientRect(hwnd, &rc);
                float per = V3OrbitSize(v) * 0.9f / (rc.bottom > 1 ? rc.bottom : 1);
                v->panx += dx * per; v->pany -= dy * per;
            }
            InvalidateRect(hwnd, NULL, FALSE);
        } else if (v) {
            int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
            if (!v->tracking) { TRACKMOUSEEVENT te = { sizeof te, TME_LEAVE, hwnd, 0 }; TrackMouseEvent(&te); v->tracking = 1; }
            if (x != v->hoverPt.x || y != v->hoverPt.y) {
                v->hoverPt.x = x; v->hoverPt.y = y;
                V3UpdateCoord(v, x, y, 1);
                int k = v->haveMesh ? V3ArrowAt(v, x, y) : -1;
                if (k != v->arrowHot) { v->arrowHot = k; InvalidateRect(hwnd, NULL, FALSE); }
            }
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (v && v->walk) {                                   // walking: the speed, 1 x a notch (1 x to 100 x)
            static int acc = 0; acc += (short)HIWORD(wp);
            int n = acc / 120; acc -= n * 120;
            V3WalkSetSpeed(v, roundf(v->wSpeedMul) + n);
            V3WalkInfo(v); return 0;
        }
        if (v) {
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) }; ScreenToClient(v->gl, &pt);
            V3WheelZoom(v, (short)HIWORD(wp) / 120.f, pt.x, pt.y);
            if (v->dist > v->radius * 20) v->dist = v->radius * 20;
            if (v->dist < -v->radius * 20) v->dist = -v->radius * 20;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case WM_KEYDOWN:
        if (v && v->walk) {
            if (wp == VK_ESCAPE) { V3WalkRelease(v); V3WalkInfo(v); }
            else if (wp == 'B') { v->wDbgBack = !v->wDbgBack; InvalidateRect(v->gl, NULL, FALSE); }   // (finding faults: tint the low-detail world red)
            else if (wp == 'C' && !(lp & 0x40000000)) V3WalkSetColl(v, !v->wColl);
            else if (wp == VK_SPACE && !(lp & 0x40000000) && v->wColl) {         // Space twice quickly: fly / stop flying
                DWORD now = GetTickCount();
                if (v->wLastSpace && now - v->wLastSpace < 300) { v->wFly = !v->wFly; v->wVy = 0; v->wOnGround = 0; v->wLastSpace = 0; V3WalkInfo(v); }
                else v->wLastSpace = now;
            }
            return 0;   // (movement keys: read by the timer)
        }
        if (v && (wp == 'R' || wp == VK_HOME)) { V3ResetView(v); InvalidateRect(hwnd, NULL, FALSE); }
        if (v && wp == 'T' && v->haveMesh) { V3TopView(v); InvalidateRect(hwnd, NULL, FALSE); }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ------------------------------------------------------------------ material list */
static HBITMAP V3Swatch(int w, int h, const unsigned char rgb[3]) {
    BITMAPINFO bi; ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HBITMAP bm = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bm) return NULL;
    DWORD *px = (DWORD *)bits;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        int edge = x == 0 || y == 0 || x == w - 1 || y == h - 1;
        px[y * w + x] = 0xFF000000u | (edge ? 0x404040u : ((DWORD)rgb[0] << 16) | ((DWORD)rgb[1] << 8) | rgb[2]);
    }
    return bm;
}

// which model a part comes from: 0 = the opened model, k + 1 = attachment k (head, ties)
static int V3PartGroup(V3 *v, int id) { for (int a = 0; a < v->nAtt; a++) if (id >= v->att[a].partLo && id < v->att[a].partHi) return a + 1; return 0; }
static V3 *g_sortV;
static int V3CmpParts(const void *x, const void *y) {
    V3 *v = g_sortV; int a = *(const int *)x, b = *(const int *)y, r = 0;
    const char *na = a < v->part.nmat ? v->part.matName[a] : "", *nb = b < v->part.nmat ? v->part.matName[b] : "";
    switch (v->sortMode) {
    case 0: r = v->listCnt[a] < v->listCnt[b] ? 1 : v->listCnt[a] > v->listCnt[b] ? -1 : 0; break;   // most first
    case 1: r = _stricmp(na, nb); break;
    case 2: r = a - b; break;
    case 3: r = V3PartGroup(v, a) - V3PartGroup(v, b); if (!r) r = _stricmp(na, nb); break;
    case 4: r = (int)v->hidden[a] - (int)v->hidden[b]; if (!r) r = _stricmp(na, nb); break;
    }
    if (!r) r = a - b;
    return v->sortDesc ? -r : r;
}
// a count in at most 4 characters: 9999, then 10K ... 999K, then 1.0M ... 9.9M, 10M ...
static void V3Short(wchar_t *out, size_t n, double x) {
    if (x < 10000) swprintf(out, n, L"%.0f", x);
    else if (x < 999500) swprintf(out, n, L"%.0fK", floor(x / 1000));
    else if (x < 9.95e6) swprintf(out, n, L"%.1fM", floor(x / 1e5) / 10);
    else if (x < 9.995e8) swprintf(out, n, L"%.0fM", floor(x / 1e6));
    else swprintf(out, n, L"%.1fB", floor(x / 1e8) / 10);
}
// an entry's own group under its group (a second level, user .244 / 23:00); 0: none, 1: only when 2 or more share it,
// 2: always.
//   "Island: <island>: <thing>" / "Stage: Rainbow Road: <thing>" -> "Island: <island>" / "Stage: Rainbow Road" (always)
//   "Object: Tree..." -> "Object: Tree", for the user's list of name starts (always; Mob: cars, planes and boats)
//   "Stage: WestCity_B" -> "Stage: WestCity" (the name up to its first "_")
//   "Surface: LavaLake000_F - <part>" -> "Surface: LavaLake000_F" (the object, before " - " / " (")
//   "Scenery: Rock003_A" -> "Scenery: Rock" (the name up to its first digit; "EditObj_RoadsideMesh_Game03_..." ->
//   "Scenery: EditObj_RoadsideMesh")
static int g_subDkb;   // (V3SubOf: a DKB layer map's list - its "Object: " entries split by name, not MKW's starts)
static int V3SubOf(const char *n, char out[VOX_MATN]) {
    if (!strncmp(n, "Material: ", 10) || !strncmp(n, "No model: ", 10)) {     // DKB layer maps: "Material: Gold: Money000" -> "Material: Gold" (and "No model: Logic only")
        const char *c = strstr(n + 10, ": "); if (!c) return 0;
        snprintf(out, VOX_MATN, "%.*s", (int)(c - n), n); return 2;
    }
    if ((g_subDkb && !strncmp(n, "Object: ", 8)) || !strncmp(n, "Surface object: ", 16)) {  // ... "Object: HillLevelDecoModel07" -> "Object: HillLevelDecoModel"
        size_t pre = n[0] == 'O' ? 8 : 16;
        if (pre == 8 && !strncmp(n + 8, "Figure", 6)) { snprintf(out, VOX_MATN, "Object: Figure"); return 2; }   // (DKB: the figures, user 11:25)
        const char *q = n + pre; while (*q && !(*q >= '0' && *q <= '9')) q++;
        size_t L = (size_t)(q - n); while (L > pre && (n[L - 1] == '_' || n[L - 1] == ' ')) L--;
        if (L <= pre || !*q) return 0;
        snprintf(out, VOX_MATN, "%.*s", (int)L, n); return 1;
    }
    if (!strncmp(n, "Island: ", 8) || !strncmp(n, "Stage: Rainbow Road: ", 21) || !strncmp(n, "Collectable: ", 13)) {
        const char *c = strstr(!strncmp(n, "Island: ", 8) ? n + 8 : !strncmp(n, "Collectable: ", 13) ? n + 13 : n + 7, ": "); if (!c) return 0;
        snprintf(out, VOX_MATN, "%.*s", (int)(c - n), n); return 2;
    }
    if (!strncmp(n, "Object: ", 8)) {
        static const char *const pre[] = { "AccelRing", "Airship", "Audience", "Citizen", "Curtain", "Dash", "Fence", "Flag", "Flower", "FoodShop", "Geyser", "Glide", "Guardrail", "Jump", "Lamp", "LapGate", "Mob", "Plant", "Start", "StreetLight", "TrafficSign", "Trampoline", "Tree", "Water" };   // (+ AccelRing...StreetLight: user .245)
        for (size_t i = 0; i < sizeof pre / sizeof pre[0]; i++) if (!strncmp(n + 8, pre[i], strlen(pre[i]))) { snprintf(out, VOX_MATN, "Object: %s", pre[i]); return 2; }
        return 0;
    }
    if (!strncmp(n, "Stage: ", 7)) {
        const char *u = strchr(n + 7, '_'); if (!u || u == n + 7) return 0;
        snprintf(out, VOX_MATN, "%.*s", (int)(u - n), n); return 1;
    }
    if (!strncmp(n, "Surface: ", 9)) {
        const char *e = strstr(n + 9, " - "), *b = strstr(n + 9, " ("); if (!e || (b && b < e)) e = b; if (!e || e == n + 9) return 0;
        snprintf(out, VOX_MATN, "%.*s", (int)(e - n), n); return 1;
    }
    if (!strncmp(n, "Scenery: ", 9)) {
        const char *q = n + 9; while (*q && !(*q >= '0' && *q <= '9')) q++;
        size_t L = (size_t)(q - n);
        if (L > 5 && !strncmp(n + L - 5, "_Game", 5)) L -= 5;
        while (L > 9 && (n[L - 1] == '_' || n[L - 1] == ' ')) L--;
        if (L <= 9 || !*q) return 0;
        snprintf(out, VOX_MATN, "%.*s", (int)L, n); return 1;
    }
    return 0;
}
// the group a list entry belongs to: the text before ": " ("Props: Coin" -> "Props"); terrain ground materials ->
// "Ground"; otherwise its own name (so "Lava" joins "Lava: walls")
static void V3MatCat(V3 *v, int id, char out[VOX_MATN]) {
    const char *n = id < v->part.nmat ? v->part.matName[id] : "";
    const char *c = strstr(n, ": ");
    if (c && c > n) { snprintf(out, VOX_MATN, "%.*s", (int)(c - n), n); return; }
    if (V3IsTerrainGrid(v) && v->part.terrMat[id] >= 0) { snprintf(out, VOX_MATN, "Ground"); return; }
    snprintf(out, VOX_MATN, "%s", n);
}
static int V3IsExpanded(V3 *v, const char *g) { for (int i = 0; i < v->nexp; i++) if (!strcmp(v->expName[i], g)) return 1; return 0; }
static void V3SetExpanded(V3 *v, const char *g, int on) {
    for (int i = 0; i < v->nexp; i++) if (!strcmp(v->expName[i], g)) { if (!on) { v->expName[i][0] = 0; memmove(v->expName[i], v->expName[i + 1], (size_t)(v->nexp - i - 1) * VOX_MATN); v->nexp--; } return; }
    if (!on) return;
    if (v->nexp == v->capexp) { int c = v->capexp ? v->capexp * 2 : 32; char (*nn)[VOX_MATN] = (char (*)[VOX_MATN])realloc(v->expName, (size_t)c * VOX_MATN); if (!nn) return; v->expName = nn; v->capexp = c; }
    snprintf(v->expName[v->nexp++], VOX_MATN, "%s", g);
}
// a group's tick: 2 all shown, 1 none, 3 some (the faded tick)
static int V3GroupState(V3 *v, int g) {
    int on = 0; for (int k = 0; k < v->grpN[g]; k++) if (!v->hidden[v->grpIds[v->grpStart[g] + k]]) on++;
    return on == v->grpN[g] ? 2 : on ? 3 : 1;
}
static void V3SetRowState(V3 *v, int row, int s) { if (row >= 0) ListView_SetItemState(v->list, row, INDEXTOSTATEIMAGEMASK(s == 2 ? 2 : 1), LVIS_STATEIMAGEMASK); }
// a group's row: its tick from its entries (some shown: an unticked box with a square drawn in it, see V3ListDraw)
static void V3SetGroupRow(V3 *v, int g) {
    if (g < 0 || v->grpRow[g] < 0) return;
    int s = V3GroupState(v, g), was = v->grpSome[g];
    v->grpSome[g] = (unsigned char)(s == 3);
    V3SetRowState(v, v->grpRow[g], s);
    if (was != v->grpSome[g]) ListView_RedrawItems(v->list, v->grpRow[g], v->grpRow[g]);
}
// the list's own drawing: the "some shown" square in a group's box
static LRESULT V3ListDraw(V3 *v, LPARAM lp) {
    NMLVCUSTOMDRAW *cd = (NMLVCUSTOMDRAW *)lp;
    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
    int row = (int)cd->nmcd.dwItemSpec;
    if (row < 0 || row >= v->nlist || v->listMat[row] >= 0 || !v->grpSome[-1 - v->listMat[row]]) return CDRF_DODEFAULT;
    if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) return CDRF_NOTIFYPOSTPAINT;
    if (cd->nmcd.dwDrawStage == CDDS_ITEMPOSTPAINT) {
        RECT ic; if (!ListView_GetItemRect(v->list, row, &ic, LVIR_ICON)) return CDRF_DODEFAULT;
        int sw = 16, sh = 16; HIMAGELIST st = ListView_GetImageList(v->list, LVSIL_STATE); if (st) ImageList_GetIconSize(st, &sw, &sh);
        int bx = ic.left - sw, by = ic.top + (ic.bottom - ic.top - sh) / 2;       // the tick box sits just left of the swatch
        int q = sw * 5 / 16, x0 = bx + (sw - q * 2 + 1) / 2, y0 = by + (sh - q * 2 + 1) / 2;
        // like a ticked box (coral) with a dark square in place of the tick
        HDC dc = cd->nmcd.hdc; HPEN pn = (HPEN)SelectObject(dc, GetStockObject(NULL_PEN));
        HBRUSH b = CreateSolidBrush(UI_ACC); HBRUSH ob = (HBRUSH)SelectObject(dc, b);
        RoundRect(dc, bx, by, bx + sw + 1, by + sh + 1, V3S(v, 8), V3S(v, 8));
        HBRUSH b2 = CreateSolidBrush(UI_ACC_INK); SelectObject(dc, b2);
        RoundRect(dc, x0, y0, x0 + q * 2 + 1, y0 + q * 2 + 1, V3S(v, 3), V3S(v, 3));
        SelectObject(dc, ob); SelectObject(dc, pn); DeleteObject(b); DeleteObject(b2);
    }
    return CDRF_DODEFAULT;
}
/* The list as a tree: entries sharing a group ("Object: Coin000_A", "Object: StreetLight000_A"...) sit under one row for the
   group - its tick shows / hides them all (faded when only some are shown), its arrow column opens / closes it.
   An entry alone in its group is a row of its own. The chosen order decides where each group sits (its first entry). */
// the list's count for each entry: its own triangles; walking: also every other kept tile's (by name - an entry only in
// another tile is added here, empty, with its tick from the remembered ticks / the starting rules)
static void V3ListCounts(V3 *v) {
    VoxPart *p = &v->part;
    for (int k = 0; k < VOX_MAXMAT; k++) v->listCnt[k] = k < p->nmat ? p->matCount[k] : 0;
    if (!v->walk || !V3IsTerrainGrid(v)) return;
    enum { HN = 16384 }; static short ht[HN];
    for (int i = 0; i < HN; i++) ht[i] = -1;
    for (int k = 0; k < p->nmat && k < VOX_MAXMAT; k++) { unsigned h = V3StrHash(p->matName[k]) & (HN - 1); while (ht[h] >= 0) h = (h + 1) & (HN - 1); ht[h] = (short)k; }
    for (int t = 0; t < 6; t++) {
        const struct V3Tile *T = &v->wTile[t];
        if (!T->s.ok || !T->en || (T->tx == v->wLoadTx && T->tz == v->wLoadTz)) continue;   // (the tile just loaded: its own counts are p's)
        for (int e = 0; e < T->nen; e++) {
            unsigned h = V3StrHash(T->en[e]) & (HN - 1); int id = -1;
            while (ht[h] >= 0) { if (!strcmp(p->matName[ht[h]], T->en[e])) { id = ht[h]; break; } h = (h + 1) & (HN - 1); }
            if (id < 0) {
                if (p->nmat >= VOX_MAXMAT - 2) continue;
                id = p->nmat++; snprintf(p->matName[id], VOX_MATN, "%s", T->en[e]); p->matCount[id] = 0; p->startHidden[id] = 0;
                ht[h] = (short)id; v->listCnt[id] = 0;
                {   // a ground material ("30 CM00BaseGrass" / "ground material 30"): back in Ground (.246: they were plain rows)
                    unsigned gk; int used = 0; p->terrMat[id] = -1;
                    if (sscanf(T->en[e], "%u %n", &gk, &used) == 1 && used > 0 && gk < 62 && !strcmp(T->en[e] + used, kTeraMatNames[gk])) p->terrMat[id] = (int)gk;
                    else if (sscanf(T->en[e], "ground material %u", &gk) == 1) p->terrMat[id] = (int)gk;
                }
                const char *n = p->matName[id]; char g[VOX_MATN]; V3MatCat(v, id, g);
                v->hidden[id] = !strcmp(g, "Area") ? 1 : !strcmp(g, "Marker") ? (unsigned char)(strcmp(n, "Marker: PSwitch") && strcmp(n, "Marker: HatenaPanel") && strcmp(n, "Marker: SpecialCoin"))
                              : (!strncmp(n, "Island: ", 8) || !strncmp(n, "Stage: Rainbow Road: marker ", 28)) ? 1 : 0;
                for (int q = 0; q < v->nkeep; q++) if (!strcmp(v->keepName[q], n)) { v->hidden[id] = v->keepHidden[q]; break; }
                for (int q = 0; q < v->nkg; q++) if (!strcmp(v->kgName[q], g)) { if (v->kgState[q] == 1) v->hidden[id] = 0; else if (v->kgState[q] == 2) v->hidden[id] = 1; break; }
            }
            v->listCnt[id] += T->ec[e];
        }
    }
}
static void V3FillList(V3 *v) {
    v->rowTipItem = -2;                                       // (the rows change: the tooltip text is made again)
    v->fillingList = 1;
    int top = ListView_GetTopIndex(v->list);
    ListView_DeleteAllItems(v->list);
    int sw = V3S(v, 16);
    HIMAGELIST il = ImageList_Create(sw, sw, ILC_COLOR32, 32, 32);
    { HIMAGELIST old0 = ListView_SetImageList(v->list, il, LVSIL_SMALL); if (old0 && old0 != il) ImageList_Destroy(old0); }   // (before the rows: indents line up)
    // materials present, filtered by the Find box, in the chosen order
    wchar_t fw[100] = L""; char fa[100] = ""; if (v->findEd) { GetWindowTextW(v->findEd, fw, 100); WideCharToMultiByte(CP_UTF8, 0, fw, -1, fa, sizeof fa, NULL, NULL); }
    for (char *q = fa; *q; q++) *q = (char)tolower((unsigned char)*q);
    static int ids[VOX_MAXMAT]; int n = 0;
    V3ListCounts(v);
    for (int i = 0; i < v->part.nmat && i < VOX_MAXMAT; i++) if (v->listCnt[i]) {
        if (fa[0]) {
            char nm[64]; snprintf(nm, sizeof nm, "%d %s", i, v->part.matName[i]);
            for (char *q = nm; *q; q++) *q = (char)tolower((unsigned char)*q);
            if (!strstr(nm, fa)) continue;
        }
        ids[n++] = i;
    }
    g_sortV = v; qsort(ids, n, sizeof(int), V3CmpParts);
    // groups, in order of their first entry
    static int gOf[VOX_MAXMAT];
    v->ngrp = 0;
    for (int i = 0; i < VOX_MAXMAT; i++) { v->grpOfMat[i] = -1; v->matRow[i] = -1; }
    for (int i = 0; i < n; i++) {
        char c[VOX_MATN]; V3MatCat(v, ids[i], c);
        int g = 0; while (g < v->ngrp && strcmp(v->grpName[g], c)) g++;
        if (g == v->ngrp) { snprintf(v->grpName[g], VOX_MATN, "%s", c); v->grpN[g] = 0; v->ngrp++; }
        gOf[i] = g; v->grpN[g]++;
    }
    for (int g = 0, s = 0; g < v->ngrp; g++) { v->grpStart[g] = s; s += v->grpN[g]; v->grpN[g] = 0; v->grpRow[g] = -1; }
    for (int i = 0; i < n; i++) { int g = gOf[i]; v->grpIds[v->grpStart[g] + v->grpN[g]++] = ids[i]; v->grpOfMat[ids[i]] = (short)g; }
    // a second level (user .244): "Island: <island>: <thing>" - under Island, a group for each island. Its entries are put
    // next to each other (in the order their islands first come) and the island's group is that run of grpIds.
    v->ngrpTop = v->ngrp;
    for (int g = 0; g < v->ngrpTop; g++) v->grpParent[g] = -1;
    for (int g = 0; g < v->ngrpTop; g++) {
        int s0 = v->grpStart[g], gn = v->grpN[g], any = 0;
        static char key[VOX_MAXMAT][VOX_MATN]; static unsigned char kr[VOX_MAXMAT];
        g_subDkb = V3IsDkbLayer(v);
        for (int k = 0; k < gn; k++) { kr[k] = (unsigned char)V3SubOf(v->part.matName[v->grpIds[s0 + k]], key[k]); if (!kr[k]) key[k][0] = 0; }
        for (int k = 0; k < gn; k++) if (kr[k] == 1) {     // (only when 2 or more share it)
            int c = 0; for (int j = 0; j < gn && c < 2; j++) if (kr[j] && !strcmp(key[j], key[k])) c++;
            if (c < 2) { kr[k] = 0; key[k][0] = 0; }
        }
        for (int k = 0; k < gn && !any; k++) any = kr[k] != 0;
        if (!any) continue;
        static int tmp[VOX_MAXMAT]; static unsigned char used[VOX_MAXMAT]; int nt = 0;
        for (int k = 0; k < gn; k++) used[k] = 0;
        for (int k = 0; k < gn; k++) {
            if (used[k]) continue;
            const char *sk = key[k]; int hs = kr[k] != 0;
            tmp[nt++] = v->grpIds[s0 + k]; used[k] = 1;
            if (!hs) continue;
            int sg = v->ngrp < VOX_MAXMAT ? v->ngrp++ : -1;
            if (sg >= 0) { snprintf(v->grpName[sg], VOX_MATN, "%s", sk); v->grpStart[sg] = s0 + nt - 1; v->grpN[sg] = 1; v->grpRow[sg] = -1; v->grpParent[sg] = (short)g; v->grpSome[sg] = 0; v->grpOfMat[tmp[nt - 1]] = (short)sg; }
            for (int j = k + 1; j < gn; j++) {
                if (used[j] || !kr[j] || strcmp(key[j], sk)) continue;
                tmp[nt++] = v->grpIds[s0 + j]; used[j] = 1;
                if (sg >= 0) { v->grpN[sg]++; v->grpOfMat[tmp[nt - 1]] = (short)sg; }
            }
        }
        memcpy(v->grpIds + s0, tmp, (size_t)gn * sizeof(int));
    }
    // rows: a group of 2 or more -> its row (+ its entries when open, or while finding); otherwise the entry itself
    int nrow = 0, img = 0;
    // order of the groups: where their first entry falls; sorting by name: by the name shown (a group's own name -
    // its entries' names would put Ground, whose first is "Beach sand", before Cliffs)
    static int gord[VOX_MAXMAT]; for (int g = 0; g < v->ngrpTop; g++) gord[g] = g;
    if (v->sortMode == 1)
        for (int a = 1; a < v->ngrpTop; a++) {
            int t = gord[a], b = a - 1;
            const char *kt = v->grpN[t] > 1 ? v->grpName[t] : v->part.matName[v->grpIds[v->grpStart[t]]];
            while (b >= 0) {
                int u = gord[b]; const char *ku = v->grpN[u] > 1 ? v->grpName[u] : v->part.matName[v->grpIds[v->grpStart[u]]];
                int r = _stricmp(ku, kt); if (v->sortDesc) r = -r;
                if (r <= 0) break;
                gord[b + 1] = u; b--;
            }
            gord[b + 1] = t;
        }
    for (int gi = 0; gi < v->ngrpTop; gi++) {
        int g = gord[gi];
        int hasSub = 0; for (int q = v->ngrpTop; q < v->ngrp && !hasSub; q++) hasSub = v->grpParent[q] == g;
        int multi = v->grpN[g] > 1 || hasSub || strcmp(v->grpName[g], v->part.matName[v->grpIds[v->grpStart[g]]]), open = multi && (fa[0] || V3IsExpanded(v, v->grpName[g]));
        int curSub = -1, subOpen = 0;
        for (int k = -1; k < v->grpN[g]; k++) {
            if (k < 0 && !multi) continue;                  // (an entry that is its own group - "Water": no group row; a group of one - one Area - keeps its row: user .245)
            if (k >= 0 && multi && !open) break;
            int id = k < 0 ? v->grpIds[v->grpStart[g]] : v->grpIds[v->grpStart[g] + k];
            int sg = k >= 0 && v->grpOfMat[id] != g ? v->grpOfMat[id] : -1;   // (an entry in one of the group's own groups)
            if (sg >= 0 && sg != curSub) {                  // that group's own row first
                curSub = sg; subOpen = fa[0] || V3IsExpanded(v, v->grpName[sg]);
                unsigned char rgb[3]; VoxMatColour(&v->part, id, rgb);
                HBITMAP bm = V3Swatch(sw, sw, rgb); ImageList_Add(il, bm, NULL); DeleteObject(bm);
                wchar_t num[16], name[96], cnt[16]; uint64_t tot = 0;
                for (int q = 0; q < v->grpN[sg]; q++) tot += v->listCnt[v->grpIds[v->grpStart[sg] + q]];
                const char *c = strstr(v->grpName[sg], ": ");
                swprintf(num, 16, L"%lc", subOpen ? 0x25BE : 0x25B8); swprintf(name, 96, L"%ls (%d)", V3W(c ? c + 2 : v->grpName[sg]), v->grpN[sg]); V3Short(cnt, 16, (double)tot);
                LVITEMW it; ZeroMemory(&it, sizeof(it));
                it.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM | LVIF_INDENT; it.iItem = nrow; it.pszText = num; it.iImage = img++; it.lParam = -1 - sg; it.iIndent = 1;
                int row = (int)SendMessageW(v->list, LVM_INSERTITEMW, 0, (LPARAM)&it);
                LVITEMW st; ZeroMemory(&st, sizeof(st)); st.iSubItem = 1; st.pszText = name; SendMessageW(v->list, LVM_SETITEMTEXTW, row, (LPARAM)&st);
                st.iSubItem = 2; st.pszText = cnt; SendMessageW(v->list, LVM_SETITEMTEXTW, row, (LPARAM)&st);
                v->grpRow[sg] = row; v->listMat[nrow] = -1 - sg; v->grpSome[sg] = 0; V3SetGroupRow(v, sg);
                nrow++;
            }
            if (sg < 0) curSub = -1;
            if (sg >= 0 && !subOpen) continue;
            unsigned char rgb[3]; VoxMatColour(&v->part, id, rgb);
            HBITMAP bm = V3Swatch(sw, sw, rgb); ImageList_Add(il, bm, NULL); DeleteObject(bm);
            wchar_t num[16], name[96], cnt[16];
            if (k < 0) {                                    // the group's row
                uint64_t tot = 0; for (int q = 0; q < v->grpN[g]; q++) tot += v->listCnt[v->grpIds[v->grpStart[g] + q]];
                swprintf(num, 16, L"%lc", open ? 0x25BE : 0x25B8);   // (down / right-pointing triangle)
                swprintf(name, 96, L"%ls (%d)", V3W(v->grpName[g]), v->grpN[g]);
                V3Short(cnt, 16, (double)tot);
            } else {
                swprintf(num, 16, L"%d", id);
                const char *nm = v->part.matName[id], *c = strstr(nm, ": ");
                if (!nm[0]) swprintf(name, 96, L"(unnamed)");
                else if (sg >= 0 && c && strstr(c + 2, ": ")) swprintf(name, 96, L"%ls", V3W(strstr(c + 2, ": ") + 2));   // (in an island's group: the thing's own name)
                else swprintf(name, 96, L"%ls", V3W(multi && c ? c + 2 : nm));
                V3Short(cnt, 16, (double)v->listCnt[id]);
            }
            LVITEMW it; ZeroMemory(&it, sizeof(it));
            it.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM | LVIF_INDENT; it.iItem = nrow; it.pszText = num; it.iImage = img++;
            it.lParam = k < 0 ? -1 - g : id; it.iIndent = k >= 0 && multi ? (sg >= 0 ? 2 : 1) : 0;
            int row = (int)SendMessageW(v->list, LVM_INSERTITEMW, 0, (LPARAM)&it);
            LVITEMW st; ZeroMemory(&st, sizeof(st)); st.iSubItem = 1; st.pszText = name;
            SendMessageW(v->list, LVM_SETITEMTEXTW, row, (LPARAM)&st);
            st.iSubItem = 2; st.pszText = cnt; SendMessageW(v->list, LVM_SETITEMTEXTW, row, (LPARAM)&st);
            if (k < 0) { v->grpRow[g] = row; v->listMat[nrow] = -1 - g; v->grpSome[g] = 0; V3SetGroupRow(v, g); }
            else { ListView_SetCheckState(v->list, row, !v->hidden[id]); v->matRow[id] = row; v->listMat[nrow] = id; }
            nrow++;
        }
    }
    v->nlist = nrow;
    if (top > 0 && top < nrow) {                            // keep roughly the same scroll position
        int per = ListView_GetCountPerPage(v->list);
        (void)ListView_EnsureVisible(v->list, top + per - 1 < nrow ? top + per - 1 : nrow - 1, FALSE); (void)ListView_EnsureVisible(v->list, top, FALSE);
    }
    v->fillingList = 0;
}

// a list row's tooltip: the game's own name(s) for what the entry draws
static void V3EntryTipId(V3 *v, int lm, wchar_t *out, int n, int maxNames);
static void V3EntryTipEx(V3 *v, int row, wchar_t *out, int n, int maxNames) {
    out[0] = 0;
    if (row < 0 || row >= v->nlist) return;
    int lm = v->listMat[row];
    if (lm < 0) { int g = -1 - lm; swprintf(out, n, L"%ls: %d entries - open the group to see each one's game name (right-click: all of them, to copy)", V3W(v->grpName[g]), v->grpN[g]); return; }
    V3EntryTipId(v, lm, out, n, maxNames);
}
/* (.344) a DKB voxel material's label and type from its Voxel\VoxelMaterial\<name>.vmat (a SARC holding
   <name>.al__VoxelMaterial.bgyml: Label - Japanese, e.g. 【貯水湖の階層】土01_珊瑚 - and MaterialType), with our English for
   the label. Remembered per name; NULL if there's no such file (placement names, objects' own layers) */
typedef struct { const char *want; char jp[160]; char type[40]; char nff[32]; int ok; } V3VmatFind;
static int V3VmatLabCb(const char *name, const unsigned char *d, size_t n, void *u) {
    V3VmatFind *f = (V3VmatFind *)u;
    if (!strstr(name, ".al__VoxelMaterial.bgyml")) return 0;
    Byml y; BymlNode r = BymlOpen(&y, d, n);
    const char *lb = BymlStr(&y, BymlGet(&y, r, "Label")), *mt = BymlStr(&y, BymlGet(&y, r, "MaterialType"));
    if (lb) { snprintf(f->jp, sizeof f->jp, "%s", lb); f->ok = 1; }
    if (mt) V3DkbBase(mt, f->type, sizeof f->type);
    const char *nf = BymlStr(&y, BymlGet(&y, r, "NameForFocus")); if (nf) snprintf(f->nff, sizeof f->nff, "%s", nf);   // (.364: the Smashin' Stats name key)
    return 1;
}
static const struct V3MatLab *V3VmatLabKey(V3 *v, const char *key);
static const struct V3MatLab *V3MatLabel(V3 *v, const char *entry) {
    if (strncmp(entry, "Material: ", 10)) return NULL;
    const char *nm = entry + 10, *c; while ((c = strstr(nm, ": ")) != NULL) nm = c + 2;     // the last part: the game's material name
    char key[48]; snprintf(key, sizeof key, "%s", nm); char *sp = strstr(key, " ("); if (sp) *sp = 0;
    return V3VmatLabKey(v, key);
}
// a voxel material's label / type / NameForFocus by its name (Rock131); NULL: not a material name, or no such file
static const struct V3MatLab *V3VmatLabKey(V3 *v, const char *key) {
    int dig = 0; for (const char *q = key; *q; q++) { if (*q >= '0' && *q <= '9') dig = 1; if (!((*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9'))) return NULL; }
    if (!dig || !key[0]) return NULL;
    for (int i = 0; i < v->nMatLab; i++) if (!strcmp(v->matLab[i].nm, key)) return v->matLab[i].jp[0] ? &v->matLab[i] : NULL;
    if (v->nMatLab >= v->capMatLab) { int nc = v->capMatLab ? v->capMatLab * 2 : 64; struct V3MatLab *x = (struct V3MatLab *)realloc(v->matLab, nc * sizeof *x); if (!x) return NULL; v->matLab = x; v->capMatLab = nc; }
    struct V3MatLab *L = &v->matLab[v->nMatLab++]; memset(L, 0, sizeof *L); snprintf(L->nm, sizeof L->nm, "%s", key);
    wchar_t rel[160], f[1024]; swprintf(rel, 160, L"Voxel\\VoxelMaterial\\%hs.vmat.zs", key);
    if (!V3DkbFile(v, rel, f)) return NULL;
    size_t n; unsigned char *b = V3ReadUnz(f, &n); if (!b) return NULL;
    V3VmatFind q; memset(&q, 0, sizeof q); q.want = key; ArcSarcEach(b, n, V3VmatLabCb, &q); free(b);
    if (!q.ok) return NULL;
    snprintf(L->jp, sizeof L->jp, "%s", q.jp); snprintf(L->type, sizeof L->type, "%s", q.type); snprintf(L->nff, sizeof L->nff, "%s", q.nff);
    DkbJpLabel(L->jp, L->en, sizeof L->en);
    return L;
}
/* ------------------------------------------------------------------ Smashin' Stats (.364)
   The game's destruction tally per layer: every voxel smashed counts under a name. That name is the English text
   (Mals\<USen...>.Product.*.sarc.zs: Glossary/Material.msbt) for the voxel material's NameForFocus (Voxel\VoxelMaterial
   \<name>.vmat: WatermelonGreen, Strawberry, Bread...) or else for its material type (Rock -> Stone, Soil -> Dirt, Healing
   -> Apple). Our readings: Money and the Emerald materials count as Gold (the Emerald Rush's emeralds replace the gold;
   Money is the one type whose destruction label changes); NameForFocus UseNature = the type's name; RawBanana = Banana;
   types marked HardnessType Unbreakable (Voxel\VoxelMaterialType.alsarc.zs) aren't counted; model objects that break
   (ParameterClassName ...Break...) but hold no voxels have no volume (a dash) - under their placement's material, or with
   none "Inorganic Matter" (ObjectDefault, the game's type for objects). The rows: every stat the wiki lists for the
   layers (mariowiki.com Smashin' Stats, in its order) - the user's wish - plus any other counted name a layer holds. */
static const char *const g_stAll[] = { "Gold", "Banandium Melon", "Apple", "Fractonium", "Switcheroo Goo", "Shifty Stone", "Passage Stone",
    "Crumbly Crust", "Sand", "Dirt", "Crystal", "Thorns", "Grass", "Mud", "Snow", "Fresh Snow", "Water", "Salt", "Fragile Rubber", "Stone",
    "Boom Rock", "Ice", "Lava", "Obsidian", "Glow Stone", "Wood", "Liftoff Ore", "Concrete", "Spiked Concrete", "Shade Ore", "Bright Ore",
    "Shade Cloud", "Eggshell", "Muck", "Cheese", "Grated Cheese", "Melty Cheese", "Potato", "Ketchup", "Bacon", "Lettuce", "Tomato", "Meat",
    "Bread", "Strawberry", "Orange", "Pear", "Melon", "White Melon Rind", "Green Melon Rind", "Banandium Mush", "Pure Banandium",
    "Inorganic Matter" };
#define V3_NSTALL ((int)(sizeof g_stAll / sizeof g_stAll[0]))
typedef struct { unsigned char *d; size_t n; } V3StMsg;
static int V3StMsgCb_(const char *name, const unsigned char *d, size_t n, void *u) {
    V3StMsg *q = (V3StMsg *)u; if (q->d || strcmp(name, "Glossary/Material.msbt")) return 0;
    q->d = (unsigned char *)malloc(n + 1); if (q->d) { memcpy(q->d, d, n); q->n = n; } return 1;
}
static void V3StNames(V3 *v) {          // Glossary/Material.msbt: label (type / NameForFocus) -> English, newest English archive
    if (v->stNmTried) return; v->stNmTried = 1;
    wchar_t roots[12][1024]; int nr = V3RomfsRoots(v->dir, roots);
    static const wchar_t *langs[3] = { L"USen", L"EUen", L"AUen" };
    wchar_t best[1200] = L""; int bv = -1, bl = 9;
    for (int r = 0; r < nr; r++) for (int l = 0; l < 3; l++) {
        wchar_t pat[1200]; swprintf(pat, 1200, L"%ls\\Mals\\%ls.Product.*.sarc.zs", roots[r], langs[l]);
        WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd); if (h == INVALID_HANDLE_VALUE) continue;
        do { const wchar_t *pv = wcsstr(fd.cFileName, L".Product."); int ver = pv ? _wtoi(pv + 9) : 0;
             if (l < bl || (l == bl && ver > bv)) { bl = l; bv = ver; swprintf(best, 1200, L"%ls\\Mals\\%ls", roots[r], fd.cFileName); } } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!best[0]) return;
    size_t n; unsigned char *b = ArcReadAll(best, &n); if (!b) return;
    size_t sn; unsigned char *sarc = ArcUnzstd(b, n, &sn); if (!sarc) return;
    V3StMsg q; memset(&q, 0, sizeof q); ArcSarcEach(sarc, sn, V3StMsgCb_, &q); free(sarc);
    if (!q.d) return;
    Msbt m; if (MsbtParse(&m, q.d, q.n)) {
        v->stNm = (struct V3StNm *)calloc(m.n + 1, sizeof *v->stNm);
        for (int e = 0; v->stNm && e < m.n; e++) { if (!m.e[e].label || !m.e[e].b) continue;
            struct V3StNm *o = &v->stNm[v->nStNm]; snprintf(o->key, sizeof o->key, "%s", m.e[e].label);
            int at = 0; const unsigned char *u = m.e[e].b;
            for (int k = 0; k + 1 < m.e[e].nb && at < 39; ) {      // the text, without tags
                unsigned ch = u[k] | (u[k + 1] << 8);
                if (ch == 0x0E && k + 8 <= m.e[e].nb) { k += 8 + (u[k + 6] | (u[k + 7] << 8)); continue; }
                if (ch == 0x0F && k + 6 <= m.e[e].nb) { k += 6; continue; }
                if (ch == 0 || ch == '\n') break;
                o->en[at++] = (wchar_t)ch; k += 2; }
            o->en[at] = 0; if (at) v->nStNm++; }
        MsbtFree(&m);
    }
    free(q.d);
}
static int V3StTyCb_(const char *name, const unsigned char *d, size_t n, void *u) {
    V3 *v = (V3 *)u; const char *al = strstr(name, ".al__VoxelMaterialType"); if (!al || v->nStTy >= 128) return 0;
    Byml y; BymlNode r = BymlOpen(&y, d, n); const char *h = BymlStr(&y, BymlGet(&y, r, "HardnessType"));
    const char *s0 = strrchr(name, '/'); s0 = s0 ? s0 + 1 : name;
    snprintf(v->stTy[v->nStTy].t, 40, "%.*s", (int)(al - s0) < 39 ? (int)(al - s0) : 39, s0);
    v->stTy[v->nStTy].unb = h && !strcmp(h, "Unbreakable"); v->nStTy++;
    return 0;
}
static void V3StTypes(V3 *v) {          // Voxel\VoxelMaterialType.alsarc.zs: which types can't be broken
    if (v->stTyTried) return; v->stTyTried = 1;
    wchar_t f[1024]; if (!V3DkbFile(v, L"Voxel\\VoxelMaterialType.alsarc.zs", f)) return;
    size_t n; unsigned char *b = V3ReadUnz(f, &n); if (!b) return;
    ArcSarcEach(b, n, V3StTyCb_, v); free(b);
}
// a material (a voxel material's name - Rock131 -, or a material type's - Rock -) -> its Smashin' Stats name; 0: not counted
static int V3StatOf(V3 *v, const char *mat, wchar_t out[40]) {
    V3StNames(v); V3StTypes(v);
    char key[48]; snprintf(key, sizeof key, "%s", mat); char *sp = strstr(key, " ("); if (sp) *sp = 0;
    char type[40] = "", nff[32] = "";
    int dig = 0; for (const char *q = key; *q; q++) if (*q >= '0' && *q <= '9') dig = 1;
    if (dig) { const struct V3MatLab *L = V3VmatLabKey(v, key);
        if (L) { snprintf(type, sizeof type, "%s", L->type); snprintf(nff, sizeof nff, "%s", L->nff); }
        else { snprintf(type, sizeof type, "%s", key); size_t l = strlen(type); while (l && type[l - 1] >= '0' && type[l - 1] <= '9') type[--l] = 0; } }
    else snprintf(type, sizeof type, "%s", key);
    if (!type[0] || !strncmp(type, "Dummy", 5)) return 0;
    for (int i = 0; i < v->nStTy; i++) if (!strcmp(v->stTy[i].t, type)) { if (v->stTy[i].unb) return 0; break; }
    const char *k = nff[0] && strcmp(nff, "UseNature") ? nff : type;
    if (!strcmp(k, "RawBanana")) { wcscpy(out, L"Banana"); return 1; }
    if (!strcmp(k, "Emerald") || !strcmp(k, "Money")) k = "MoneyCheap";
    for (int i = 0; i < v->nStNm; i++) if (!strcmp(v->stNm[i].key, k)) {
        if (v->stNm[i].en[0] == L'?' || v->stNm[i].en[0] == L'[') return 0;
        wcsncpy(out, v->stNm[i].en, 39); out[39] = 0; return 1; }
    return 0;
}
static void V3StReset(V3 *v) {
    v->nStRec = 0; v->nStItem = 0; v->nStRow = 0;
    for (int i = 0; i < V3_NSTALL && i < 96; i++) { memset(&v->stRow[i], 0, sizeof v->stRow[i]); swprintf(v->stRow[i].nm, 40, L"%hs", g_stAll[i]); v->nStRow++; }
    for (int i = 0; i < 96; i++) v->stTerr[i] = 0;
    v->dkbCurObj[0] = 0;
}
static int V3StRowFor(V3 *v, const wchar_t *nm) {
    for (int i = 0; i < v->nStRow; i++) if (!wcscmp(v->stRow[i].nm, nm)) return i;
    if (v->nStRow >= 96) return -1;
    memset(&v->stRow[v->nStRow], 0, sizeof v->stRow[0]); wcsncpy(v->stRow[v->nStRow].nm, nm, 39); return v->nStRow++;
}
// one placed object's share of a material (m3 < 0: it holds none we can measure - a model)
static void V3StAdd(V3 *v, const char *obj, const char *mat, const float T[3], double m3) {
    wchar_t nm[40]; if (!mat || !mat[0] || !V3StatOf(v, mat, nm)) return;
    int row = V3StRowFor(v, nm); if (row < 0) return;
    if (!obj || !obj[0]) obj = "(voxel object)";
    for (int i = v->nStRec - 1; i >= 0 && i >= v->nStRec - 64; i--) {    // the same copy (same place): added together
        struct V3StRec *r = &v->stRec[i];
        if (r->row == row && !strcmp(r->obj, obj) && r->T[0] == T[0] && r->T[1] == T[1] && r->T[2] == T[2]) {
            if (m3 >= 0) r->m3 = r->m3 < 0 ? m3 : r->m3 + m3; return; } }
    if (v->nStRec >= v->capStRec) { int nc = v->capStRec ? v->capStRec * 2 : 1024; struct V3StRec *x = (struct V3StRec *)realloc(v->stRec, (size_t)nc * sizeof *x); if (!x) return; v->stRec = x; v->capStRec = nc; }
    struct V3StRec *r = &v->stRec[v->nStRec++]; snprintf(r->obj, sizeof r->obj, "%s", obj); r->row = (short)row; memcpy(r->T, T, 12); r->m3 = m3;
}
// after a layer has loaded: the terrain's share (field voxels, by entry), then each row's objects and total
static void V3StBuild(V3 *v, VoxPart *p) {
    if (v->dkbMv) for (int e = 0; e < p->nmat && e < VOX_MAXMAT; e++) {
        if (v->dkbMv->first[e] <= 0 || strncmp(p->matName[e], "Material: ", 10)) continue;
        const char *nm = p->matName[e] + 10, *c; while ((c = strstr(nm, ": ")) != NULL) nm = c + 2;
        wchar_t sn[40]; if (!V3StatOf(v, nm, sn)) continue;
        int row = V3StRowFor(v, sn); if (row >= 0) v->stTerr[row] += v->dkbMv->first[e];
    }
    v->nStItem = 0;
    for (int r = 0; r < v->nStRow; r++) {
        struct V3StRow *R = &v->stRow[r]; R->item0 = v->nStItem; R->nItem = 0; R->m3 = 0; R->dash = 0;
        #define V3ST_ITEM() (v->nStItem < v->capStItem || ((v->capStItem = v->capStItem ? v->capStItem * 2 : 256), (v->stItem = (struct V3StItem *)realloc(v->stItem, (size_t)v->capStItem * sizeof *v->stItem)) != NULL))
        if (v->stTerr[r] > 0 && V3ST_ITEM()) { struct V3StItem *it = &v->stItem[v->nStItem++]; snprintf(it->obj, sizeof it->obj, "Terrain (whole layer)"); it->copies = 0; it->m3 = v->stTerr[r]; R->m3 += it->m3; R->nItem++; }
        int i0 = v->nStItem;
        for (int i = 0; i < v->nStRec; i++) { const struct V3StRec *q = &v->stRec[i]; if (q->row != r) continue;
            int k = i0; for (; k < v->nStItem; k++) if (!strcmp(v->stItem[k].obj, q->obj)) break;
            if (k == v->nStItem) { if (!V3ST_ITEM()) break; struct V3StItem *it = &v->stItem[v->nStItem++]; snprintf(it->obj, sizeof it->obj, "%s", q->obj); it->copies = 0; it->m3 = -1; R->nItem++; }
            struct V3StItem *it = &v->stItem[k]; it->copies++;
            if (q->m3 >= 0) { it->m3 = it->m3 < 0 ? q->m3 : it->m3 + q->m3; R->m3 += q->m3; } }
        #undef V3ST_ITEM
        for (int a = i0; a < v->nStItem; a++) for (int b2 = a + 1; b2 < v->nStItem; b2++)   // the objects: biggest first, models (no volume) last
            if (v->stItem[b2].m3 > v->stItem[a].m3) { struct V3StItem t = v->stItem[a]; v->stItem[a] = v->stItem[b2]; v->stItem[b2] = t; }
        R->dash = R->m3 <= 0 && R->nItem > 0;
    }
    int n = 0; for (int r = 0; r < v->nStRow; r++) v->stOrd[n++] = r;             // the rows: most first; the empty ones in the game's order
    for (int a = 1; a < n; a++) { int x = v->stOrd[a], b2 = a - 1;
        while (b2 >= 0 && v->stRow[v->stOrd[b2]].m3 < v->stRow[x].m3) { v->stOrd[b2 + 1] = v->stOrd[b2]; b2--; } v->stOrd[b2 + 1] = x; }
}
/* (.366) the table's top row fully under its header: after a fill or a resize (a new layer, scenario or resolution) the list
   kept a few pixels' scroll (user .364 / .365) - scrolled back by the pixel, then nudged 1 px and back so it lays out again */
static void V3StTop(V3 *v) {
    if (!v->stList || !ListView_GetItemCount(v->stList)) return;
    RECT ir; if (ListView_GetItemRect(v->stList, 0, &ir, LVIR_BOUNDS)) { HWND hd = ListView_GetHeader(v->stList); RECT hr = { 0, 0, 0, 0 }; if (hd) GetWindowRect(hd, &hr);
        int want = hr.bottom - hr.top; if (ir.top != want && ListView_GetTopIndex(v->stList) == 0) ListView_Scroll(v->stList, 0, ir.top - want); }
    ListView_EnsureVisible(v->stList, 0, FALSE);
    RECT r; GetWindowRect(v->stList, &r); POINT p0 = { r.left, r.top }; ScreenToClient(GetParent(v->stList), &p0);
    SetWindowPos(v->stList, NULL, p0.x, p0.y, r.right - r.left, r.bottom - r.top - 1, SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(v->stList, NULL, p0.x, p0.y, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(v->stList, NULL, TRUE);
}
static void V3StNum(wchar_t *out, int n, double x) {   // 182340.5 -> "182,340.5"
    wchar_t t[64]; swprintf(t, 64, L"%.1f", x); int L = (int)wcslen(t), dot = L - 2, o = 0;
    for (int i = 0; i < L && o < n - 1; i++) { if (i > 0 && i < dot && (dot - i) % 3 == 0 && t[i - 1] != L'-') out[o++] = L','; out[o++] = t[i]; }
    out[o] = 0;
}
static const char *V3StLayerName(V3 *v) {
    for (int i = 0; i < V3_NSUBL; i++) if (!_stricmp(g_subl[i].stage, v->dkbStg) && g_subl[i].lbl[0] != '>') { const char *c = strstr(g_subl[i].lbl, ": "); return c ? c + 2 : g_subl[i].lbl; }   // (.365: DK Island too - floor 0)
    return v->dkbStg;
}
static void V3StFill(V3 *v) {
    if (!v->stList) return;
    int sc = _wtoi(v->geom + 9); const char *sl = sc >= 1 && sc <= 12 ? v->scnLbl[sc - 1] : "";
    wchar_t h[300]; swprintf(h, 300, L"Smashin' Stats - %hs%hs%hs", V3StLayerName(v), sl[0] ? ", " : "", sl);
    SetWindowTextW(v->stLbl, h);
    ListView_DeleteAllItems(v->stList);   // (.366: no WM_SETREDRAW - with it the list kept a few pixels' scroll, user .365)
    for (int i = 0; i < v->nStRow; i++) {
        const struct V3StRow *R = &v->stRow[v->stOrd[i]];
        LVITEMW it; ZeroMemory(&it, sizeof it); it.mask = LVIF_TEXT; it.iItem = i; it.pszText = (LPWSTR)R->nm;
        SendMessageW(v->stList, LVM_INSERTITEMW, 0, (LPARAM)&it);
        wchar_t c1[64] = L"", c2[64]; if (R->nItem) swprintf(c1, 64, L"%d object%ls  \x25BE", R->nItem, R->nItem > 1 ? L"s" : L"");
        if (R->dash) wcscpy(c2, L"\x2014"); else V3StNum(c2, 64, R->m3);
        it.iSubItem = 1; it.pszText = c1; SendMessageW(v->stList, LVM_SETITEMTEXTW, i, (LPARAM)&it);
        it.iSubItem = 2; it.pszText = c2; SendMessageW(v->stList, LVM_SETITEMTEXTW, i, (LPARAM)&it);
    }
    V3StTop(v);
}
// fly the view to one of a row's objects: the biggest copy, or (all the same size) the one nearest the view
static void V3StFly(V3 *v, int row, int item) {
    const struct V3StItem *it = &v->stItem[v->stRow[row].item0 + item];
    if (v->walk) { swprintf(v->status, 256, L"Leave walking (Esc) to fly to %hs.", it->obj); V3UpdateInfo(v); return; }
    if (!strcmp(it->obj, "Terrain (whole layer)")) { V3ResetView(v); InvalidateRect(v->gl, NULL, FALSE); return; }
    float cy = cosf(v->yaw * 3.14159265f / 180), sy = sinf(v->yaw * 3.14159265f / 180), cp = cosf(v->pitch * 3.14159265f / 180), sp = sinf(v->pitch * 3.14159265f / 180);
    int best = -1, same = 1; double bm = -2, m0 = -3; float bd = 1e30f;
    for (int i = 0; i < v->nStRec; i++) { const struct V3StRec *q = &v->stRec[i]; if (q->row != row || strcmp(q->obj, it->obj)) continue;
        if (m0 < -2) m0 = q->m3; else if (fabs(q->m3 - m0) > 0.005 * (fabs(m0) + 1)) same = 0; }
    for (int i = 0; i < v->nStRec; i++) { const struct V3StRec *q = &v->stRec[i]; if (q->row != row || strcmp(q->obj, it->obj)) continue;
        float P[3]; for (int c = 0; c < 3; c++) P[c] = q->T[c] - v->drawCentre[c];
        float x1 = P[0] * cy + P[2] * sy, z1 = -P[0] * sy + P[2] * cy, y2 = P[1] * cp - z1 * sp, z2 = P[1] * sp + z1 * cp;
        float d = (x1 + v->panx) * (x1 + v->panx) + (y2 + v->pany) * (y2 + v->pany) + (z2 - v->dist) * (z2 - v->dist);   // (from the eye)
        if (same ? d < bd : q->m3 > bm) { best = i; bd = d; bm = q->m3; } }
    if (best < 0) return;
    const struct V3StRec *q = &v->stRec[best];
    float P[3]; for (int c = 0; c < 3; c++) P[c] = q->T[c] - v->drawCentre[c];
    float x1 = P[0] * cy + P[2] * sy, z1 = -P[0] * sy + P[2] * cy, y2 = P[1] * cp - z1 * sp, z2 = P[1] * sp + z1 * cp;
    float sz = q->m3 > 0 ? cbrtf((float)q->m3) : 12; if (sz < 6) sz = 6; if (sz > 400) sz = 400;
    float fit = sz * 3.0f + 10;
    v->panx = -x1; v->pany = -y2; v->dist = fit + z2; v->zoomHint = fit;
    wchar_t m3[64]; if (q->m3 >= 0) V3StNum(m3, 64, q->m3); else wcscpy(m3, L"\x2014");
    swprintf(v->status, 256, L"%hs (%ls): %ls m\x00B3 at %.1f, %.1f, %.1f%ls", it->obj, v->stRow[row].nm, m3, q->T[0], q->T[1], q->T[2],
             it->copies > 1 ? (same ? L" - the copy nearest the view" : L" - the biggest copy") : L"");
    V3UpdateInfo(v); InvalidateRect(v->gl, NULL, FALSE);
}
static void V3ShowText(V3 *v, const wchar_t *title, const wchar_t *text);
// (.365) right-click: the whole table as tab-delimited text - per stat a total line, then its objects
static void V3StText(V3 *v) {
    size_t cap = 4096 + (size_t)(v->nStRow + v->nStItem) * 200; wchar_t *t = (wchar_t *)malloc(cap * sizeof *t); if (!t) return;
    int sc = _wtoi(v->geom + 9); const char *sl = sc >= 1 && sc <= 12 ? v->scnLbl[sc - 1] : "";
    size_t o = (size_t)swprintf(t, cap, L"Smashin' Stats - %hs%hs%hs\r\nMaterial\tObject\tCopies\tm\x00B3\r\n", V3StLayerName(v), sl[0] ? ", " : "", sl);
    for (int i = 0; i < v->nStRow && o < cap - 400; i++) {
        const struct V3StRow *R = &v->stRow[v->stOrd[i]];
        if (R->dash) o += swprintf(t + o, cap - o, L"%ls\t(total)\t\t-\r\n", R->nm); else o += swprintf(t + o, cap - o, L"%ls\t(total)\t\t%.1f\r\n", R->nm, R->m3);
        for (int k = 0; k < R->nItem && o < cap - 300; k++) { const struct V3StItem *it = &v->stItem[R->item0 + k];
            wchar_t cp[16] = L""; if (it->copies) swprintf(cp, 16, L"%d", it->copies);
            if (it->m3 >= 0) o += swprintf(t + o, cap - o, L"%ls\t%hs\t%ls\t%.1f\r\n", R->nm, it->obj, cp, it->m3);
            else o += swprintf(t + o, cap - o, L"%ls\t%hs\t%ls\t-\r\n", R->nm, it->obj, cp); }
    }
    wchar_t tt[200]; swprintf(tt, 200, L"Smashin' Stats - %hs (tab-delimited: select, Ctrl+A, Ctrl+C)", V3StLayerName(v));
    V3ShowText(v, tt, t); free(t);
}
/* a row clicked: its objects in a dark drop-down list under the Objects cell (.366: our own pop-up list box - the menu
   used before didn't scroll with the mouse wheel, user .365); a click / Enter picks (flown to), Esc / a click elsewhere closes */
static int g_stDropDone, g_stDropPick;
static LRESULT CALLBACK V3StDropProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_COMMAND:
        return 0;   // (.367: a click is caught on the button's release, in V3StClick's loop)
    case WM_ACTIVATE: if (LOWORD(wp) == WA_INACTIVE) g_stDropDone = 1; return 0;
    case WM_SIZE: { HWND lb = GetDlgItem(h, 1); if (lb) MoveWindow(lb, 0, 0, LOWORD(lp), HIWORD(lp), TRUE); return 0; }
    }
    return DefWindowProcW(h, msg, wp, lp);
}
static void V3StClick(V3 *v, int disp) {
    if (v->loading || disp < 0 || disp >= v->nStRow) return;
    int row = v->stOrd[disp]; const struct V3StRow *R = &v->stRow[row]; if (!R->nItem) return;
    static int reg = 0;
    if (!reg) { WNDCLASSEXW wc; ZeroMemory(&wc, sizeof wc); wc.cbSize = sizeof wc; wc.lpfnWndProc = V3StDropProc; wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.lpszClassName = L"Ns2digStatDrop"; wc.style = CS_DROPSHADOW; RegisterClassExW(&wc); reg = 1; }
    HWND h = CreateWindowExW(WS_EX_TOOLWINDOW, L"Ns2digStatDrop", L"", WS_POPUP | WS_BORDER, 0, 0, 10, 10, v->wnd, NULL, GetModuleHandleW(NULL), NULL);
    if (!h) return;
    HWND lb = CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
                              0, 0, 10, 10, h, (HMENU)1, GetModuleHandleW(NULL), NULL);
    SendMessageW(lb, WM_SETFONT, (WPARAM)v->font, TRUE);
    int wmax = 0; HDC dc = GetDC(lb); HGDIOBJ of = SelectObject(dc, v->font);
    for (int k = 0; k < R->nItem; k++) { const struct V3StItem *it = &v->stItem[R->item0 + k];
        wchar_t m3[64], t[200]; if (it->m3 >= 0) V3StNum(m3, 64, it->m3); else wcscpy(m3, L"\x2014");
        if (it->copies > 1) swprintf(t, 200, L"%hs \x00D7%d  -  %ls m\x00B3", it->obj, it->copies, m3); else swprintf(t, 200, L"%hs  -  %ls m\x00B3", it->obj, m3);
        SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)t);
        SIZE sz; if (GetTextExtentPoint32W(dc, t, (int)wcslen(t), &sz) && sz.cx > wmax) wmax = sz.cx; }
    SelectObject(dc, of); ReleaseDC(lb, dc);
    UiSkinWindow(h);                                                  // (dark rows - its owner-drawn list box)
    int rowH = (int)SendMessageW(lb, LB_GETITEMHEIGHT, 0, 0); if (rowH < 8) rowH = V3S(v, 24);
    RECT rc; ListView_GetSubItemRect(v->stList, disp, 1, LVIR_BOUNDS, &rc); POINT pt = { rc.left, rc.bottom }; ClientToScreen(v->stList, &pt);
    int w = wmax + V3S(v, 40) + GetSystemMetrics(SM_CXVSCROLL); if (w < rc.right - rc.left) w = rc.right - rc.left;
    int shown = R->nItem < 20 ? R->nItem : 20, hgt = shown * rowH + 2;
    MONITORINFO mi = { sizeof mi }; GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi);
    if (pt.y + hgt > mi.rcWork.bottom) { POINT up = { rc.left, rc.top }; ClientToScreen(v->stList, &up); pt.y = up.y - hgt; if (pt.y < mi.rcWork.top) pt.y = mi.rcWork.top; }
    if (pt.x + w > mi.rcWork.right) pt.x = mi.rcWork.right - w; if (pt.x < mi.rcWork.left) pt.x = mi.rcWork.left;
    SetWindowPos(h, HWND_TOP, pt.x, pt.y, w, hgt, SWP_SHOWWINDOW);
    SetFocus(lb);
    g_stDropDone = 0; g_stDropPick = -1;
    MSG m;
    while (!g_stDropDone && GetMessageW(&m, NULL, 0, 0)) {
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE) { g_stDropDone = 1; break; }
        if (m.message == WM_KEYDOWN && m.wParam == VK_RETURN) { g_stDropPick = (int)SendMessageW(lb, LB_GETCURSEL, 0, 0); g_stDropDone = 1; break; }
        if ((m.message == WM_LBUTTONDOWN || m.message == WM_RBUTTONDOWN || m.message == WM_NCLBUTTONDOWN) && m.hwnd != lb && GetParent(m.hwnd) != h && m.hwnd != h) { g_stDropDone = 1; break; }   // (a click elsewhere: closes; not passed on)
        if (m.message == WM_QUIT) { PostQuitMessage((int)m.wParam); break; }
        TranslateMessage(&m); DispatchMessageW(&m);
        if (m.message == WM_LBUTTONUP && m.hwnd == lb) {   // (.367: a click on a row picks it - user .366: it needed Enter too)
            LRESULT r2 = SendMessageW(lb, LB_ITEMFROMPOINT, 0, m.lParam);
            if (!HIWORD(r2)) { g_stDropPick = (int)LOWORD(r2); g_stDropDone = 1; } }
    }
    DestroyWindow(h);
    if (g_stDropPick >= 0 && g_stDropPick < R->nItem) V3StFly(v, row, g_stDropPick);
}

// one entry's game names (lm: its part entry)
static void V3EntryTipId(V3 *v, int lm, wchar_t *out, int n, int maxNames) {
    out[0] = 0; VoxPart *p = &v->part;
    if (lm < 0 || lm >= VOX_MAXMAT) return;
    const char *nm = lm < p->nmat ? p->matName[lm] : "";
    if (V3IsTerrainGrid(v) && p->terrMat[lm] >= 0 && p->terrGeneric) { swprintf(out, n, L"ground material %d (the number in the scene's .mate tiles; its texture: layer %d of Tex\\<scene>_Ground)", p->terrMat[lm], p->terrMat[lm] < 46 ? p->terrMat[lm] : 45); return; }
    if (V3IsTerrainGrid(v) && p->terrMat[lm] >= 0) {                     // ground: the game's terrain material
        int k = p->terrMat[lm];
        if (k < 62) swprintf(out, n, L"%hs\n(terrain material %d: TerrainMaterialGParam CmnTex_Tera_Product_Proc_%hs)", kTeraMatNames[k], k, kTeraMatNames[k]);
        else swprintf(out, n, L"terrain material %d", k);
        return;
    }
    if (p->isModel && lm < 256) {                                         // model part: its shape and material
        swprintf(out, n, L"Shape: %ls\nMaterial: %ls", V3W(p->shapeFull[lm][0] ? p->shapeFull[lm] : nm), V3W(p->matFull[lm][0] ? p->matFull[lm] : "?"));
        return;
    }
    int o = 0;
    static const char *const wk[4] = { "Water", "Muddy water", "Lava", "Ghost swamp water" };
    int isW = !strncmp(nm, "Water kind ", 11);
    for (int k = 0; k < 4; k++) if (!strcmp(nm, wk[k])) { isW = 1; o += swprintf(out + o, n - o, L"the terrain's water layer (<tile>.water.extm), kind %d\n", k); }
    if (isW) {                                                          // what the loaded tiles' water cells hold
        o += swprintf(out + o, n - o, L"water cells in the tiles loaded, by kind byte:");
        for (int k = 0; k < 256 && o < n - 40; k++) if (p->waterKindN[k]) o += swprintf(out + o, n - o, L"  %d: %u", k, p->waterKindN[k]);
        o += swprintf(out + o, n - o, L"\n");
    }
    if (V3IsTerrainGrid(v) && v->fromPiece[lm])               // (only entries that really have triangles from them)
        o += swprintf(out + o, n - o, L"parts of the merged ground pieces (Model\\Piece_Gridify_Game03_X.._Z..)\n");
    for (int c = 0; c < v->ncoll; c++) if (lm < VOX_MAXMAT && v->matList[lm] == v->coll[c].list && o < n - 700) o += swprintf(out + o, n - o, L"%hs\n", v->coll[c].txt);
    for (int i = 0; i < v->ncinst && o < n - 800; i++) if (v->cinst[i].mat == lm && v->cinst[i].cpt >= 0 && v->cinst[i].cpt < v->ncpt && !strncmp(nm, "Collectable: ", 13)) {   // (DKB markers: cpt -1)
          // this one: where, its mission / sticker
        const struct V3CPt *q = &v->cpt[v->cinst[i].cpt];
        o += swprintf(out + o, n - o, L"this one: %.1f, %.1f, %.1f%hs%hs\n", q->T[0], q->T[1], q->T[2], q->island[0] ? " - inside " : "", q->island[0] ? q->island : "");
        if (q->ms[0]) { wchar_t ml[600]; V3MissionLine(v, q->ms, ml, 600); o += swprintf(out + o, n - o, L"%ls\n", ml); }
        if (q->stk[0]) o += swprintf(out + o, n - o, L"sticker %hs\n", q->stk);
        break;
    }
    // the placed objects the loader drew as this entry (by the game's object name)
    int shown = 0, more = 0; size_t L = strlen(nm);
    for (int i = 0; v->names && !v->loading && i < v->capNames; i++) {   // (not while loading: a DKB load remakes the table)
        const V3Name *e = &v->names[i]; if (!e->nm[0] || !e->ent[0]) continue;
        if (strncmp(e->ent, nm, L) || (e->ent[L] && e->ent[L] != ' ')) continue;
        if (shown < maxNames && o < n - 120) { o += swprintf(out + o, n - o, L"%ls  (%d placed)\n", V3W(e->nm), e->count); shown++; } else more++;
    }
    if (more) o += swprintf(out + o, n - o, L"... and %d more\n", more);
    if (V3IsDkbLayer(v) && !strncmp(nm, "Material: ", 10) && o < n - 700) {   // (.344) the material's label from the game, and our English
        const struct V3MatLab *L = V3MatLabel(v, nm);
        if (L) { if (!o) o += swprintf(out + o, n - o, L"%ls\n", V3W(nm));
                 o += swprintf(out + o, n - o, L"%ls\n%ls (our translation)%ls%ls\n", V3W(L->jp), V3W(L->en), L->type[0] ? L"; material type: " : L"", V3W(L->type)); }
    }
    if (v->dkbMv && V3IsDkbLayer(v) && !strncmp(nm, "Material: ", 10) && o < n - 400) {   // (.344) how much of it the layer holds
        const VoxMatVol *mv = v->dkbMv;
        if (!o) o += swprintf(out + o, n - o, L"%ls\n", V3W(nm));
        o += swprintf(out + o, n - o, L"In this layer (m\x00B3, voxels \x00D7 their size): %.1f as terrain voxels; %.1f as a terrain voxel's second (blended) material - not drawn; %.1f in voxel objects' layers%ls",
                      mv->first[lm], mv->blend[lm], mv->obj[lm], mv->objHid[lm] > 0 ? L" (" : L"");
        if (mv->objHid[lm] > 0) o += swprintf(out + o, n - o, L"%.1f of it in layers wholly inside other layers)", mv->objHid[lm]);
        o += swprintf(out + o, n - o, L"\n");
    }
    if (!o) swprintf(out, n, L"%ls", V3W(nm));
    else if (o > 0 && out[o - 1] == L'\n') out[o - 1] = 0;
}
static void V3EntryTip(V3 *v, int row, wchar_t *out, int n) {
    V3EntryTipEx(v, row, out, n, 16);
    if (row < 0 || row >= v->nlist) return;
    int lm = v->listMat[row];
    const char *nm = lm >= 0 ? v->part.matName[lm] : v->grpName[-1 - lm];   // an island (its group or one of its things): where to find it
    if (strncmp(nm, "Island: ", 8)) return;
    const char *c = strstr(nm + 8, ": "); size_t L = c ? (size_t)(c - nm - 8) : strlen(nm + 8);
    for (int i = 0; i < v->nislName; i++) if (strlen(v->islName[i]) == L && !strncmp(nm + 8, v->islName[i], L)) {
        int o = (int)wcslen(out);
        if (o < n - 300) swprintf(out + o, n - o, L"\nTunnel entrance: x %.0f, z %.0f (height %.0f). Drawn under it, its origin at height %.0f - the place is ours (the game loads an island as a scene of its own).",
                                  v->islPos[i][0], v->islPos[i][2], v->islPos[i][1], v->islPos[i][3]);
        break;
    }
}
// right-click an entry: everything it draws, in a window whose text can be copied - the placed objects (all of them)
// and the ground-piece parts' own names
static void V3EntryList(V3 *v, int row) {
    if (row < 0 || row >= v->nlist) return;
    int lm = v->listMat[row];
    size_t cap = 2000000; wchar_t *t = (wchar_t *)malloc(cap * sizeof(wchar_t)); if (!t) return;
    if (lm < 0) {      // a category / sub-category row (user 00:37): every entry in it, each with its game names
        int g = -1 - lm, o = swprintf(t, cap, L"%ls - %d entries, each with the game names it draws\r\n", V3W(v->grpName[g]), v->grpN[g]);
        HCURSOR oc = SetCursor(LoadCursor(NULL, IDC_WAIT));
        for (int q = 0; q < v->grpN[g] && (size_t)o < cap - 300000; q++) {
            int id = v->grpIds[v->grpStart[g] + q];
            o += swprintf(t + o, cap - o, L"\r\n%ls\r\n", V3W(v->part.matName[id]));
            int o0 = o; V3EntryTipId(v, id, t + o, (int)(cap - o - 200000), 1000000);
            if (!wcscmp(t + o0, V3W(v->part.matName[id]))) { wcscpy(t + o0, L"(no game names recorded for it)"); }   // (only its own name came back: .287 listed it twice)
            for (wchar_t *z = t + o0; *z; z++) if (*z == L'\n' && (z == t || z[-1] != L'\r')) { memmove(z + 1, z, (wcslen(z) + 1) * sizeof(wchar_t)); *z = L'\r'; z++; }
            o = (int)wcslen(t);
            if (o > o0) o += swprintf(t + o, cap - o, L"\r\n");
        }
        SetCursor(oc);
        wchar_t tt[120]; swprintf(tt, 120, L"What \"%ls\" draws", V3W(v->grpName[g]));
        V3ShowText(v, tt, t); free(t); return;
    }
    int o = swprintf(t, cap, L"%ls\r\n\r\n", V3W(v->part.matName[lm]));
    V3EntryTipEx(v, row, t + o, (int)(cap - o - 200000), 1000000);
    for (wchar_t *q = t + o; *q; q++) if (*q == L'\n' && q[-1] != L'\r') { memmove(q + 1, q, (wcslen(q) + 1) * sizeof(wchar_t)); *q = L'\r'; q++; }
    o = (int)wcslen(t);
    if (v->pieceTxt[lm]) {
        o += swprintf(t + o, cap - o, L"\r\n\r\nGround-piece parts drawn as this entry (shape | material):\r\n");
        for (const char *q = v->pieceTxt[lm]; *q && (size_t)o < cap - 4; q++) { if (*q == '\n') t[o++] = L'\r'; t[o++] = (wchar_t)(unsigned char)*q; }
        t[o] = 0;
    }
    for (int c = 0; c < v->ncoll; c++) if (lm < VOX_MAXMAT && v->matList[lm] == v->coll[c].list) {      // a collectible list: every one of them
        HCURSOR oc = SetCursor(LoadCursor(NULL, IDC_WAIT));
        o += swprintf(t + o, cap - o, L"\r\n\r\nEvery one in the list (x, y (height), z, then its mission or sticker):\r\n");
        for (int i = 0; i < v->ncpt && (size_t)o < cap - 1000; i++) {
            const struct V3CPt *q = &v->cpt[i]; if (q->list != v->coll[c].list) continue;
            o += swprintf(t + o, cap - o, L"%.1f, %.1f, %.1f", q->T[0], q->T[1], q->T[2]);
            if (q->island[0] && !q->noPos) o += swprintf(t + o, cap - o, V3CollName(v->clist[q->list]) ? L"   (inside %hs: drawn in the island, as the island's own model)" : L"   (inside %hs: shown at its way in)", q->island);
            else if (q->island[0]) o += swprintf(t + o, cap - o, L"   (inside %hs: its way in isn't known - not drawn)", q->island);
            else if (!q->placed && fabsf(q->T[0]) < 300 && fabsf(q->T[2]) < 300 && fabsf(q->T[1]) < 50) o += swprintf(t + o, cap - o, L"   (not found in the placement files, and looks like an island's own coordinates - not drawn)");
            else if (!q->placed) o += swprintf(t + o, cap - o, L"   (no placed object found at this spot - drawn at the list's position, unturned)");
            if (q->ms[0]) { wchar_t ml[600]; V3MissionLine(v, q->ms, ml, 600); o += swprintf(t + o, cap - o, L"   %ls", ml); }
            if (q->stk[0]) o += swprintf(t + o, cap - o, L"   sticker %hs", q->stk);
            o += swprintf(t + o, cap - o, L"\r\n");
        }
        if (v->missMsgFrom[0]) o += swprintf(t + o, cap - o, L"\r\n(mission texts: %hs)\r\n", v->missMsgFrom);
        else if (v->missMsgTried) o += swprintf(t + o, cap - o, L"\r\n(no mission texts: romfs\\Mals\\USen\\MsgMain.msarc not found)\r\n");
        SetCursor(oc);
    }
    wchar_t tt[120]; swprintf(tt, 120, L"What \"%ls\" draws", V3W(v->part.matName[lm]));
    V3ShowText(v, tt, t);
    free(t);
}
/* right-click > Zoom to this entry (user 01:36): the view turned as it is, moved and zoomed so everything the entry (or the
   category's entries) draws fills the middle - tiny or far-off things like a 1 m cube 500 m under the layer. An unticked
   entry is ticked first. (The view still turns about the model's middle, as after any pan.) */
static void V3ZoomToEntry(V3 *v, int row) {
    if (row < 0 || row >= v->nlist || v->walk) return;
    VoxPart *p = &v->part; if (!p->tv) return;
    static unsigned char want[VOX_MAXMAT]; memset(want, 0, sizeof want);
    int lm = v->listMat[row];
    if (lm >= 0) { if (lm < VOX_MAXMAT) want[lm] = 1; }
    else { int g = -1 - lm; for (int q = 0; q < v->grpN[g]; q++) { int id = v->grpIds[v->grpStart[g] + q]; if (id >= 0 && id < VOX_MAXMAT) want[id] = 1; } }
    float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f }; size_t n = 0;
    if (p->tvm) for (size_t k = 0; k < p->ntv; k++) { unsigned e = p->tvm[k]; if (e >= VOX_MAXMAT || !want[e]) continue;
        const float *x = p->tv + k * 3; for (int c = 0; c < 3; c++) { if (x[c] < lo[c]) lo[c] = x[c]; if (x[c] > hi[c]) hi[c] = x[c]; } n++; }
    else if (p->ti && p->tmat) for (size_t t = 0; t < p->nti; t++) { unsigned e = p->tmat[t]; if (e >= VOX_MAXMAT || !want[e]) continue;   // (other views: by triangle)
        for (int j = 0; j < 3; j++) { const float *x = p->tv + (size_t)p->ti[t * 3 + j] * 3; for (int c = 0; c < 3; c++) { if (x[c] < lo[c]) lo[c] = x[c]; if (x[c] > hi[c]) hi[c] = x[c]; } } n++; }
    if (!n) { MessageBoxW(v->wnd, L"This entry has nothing drawn to zoom to.", L"Zoom to this entry", MB_OK | MB_ICONINFORMATION); return; }
    if (lm >= 0 && lm < VOX_MAXMAT && v->hidden[lm]) ListView_SetCheckState(v->list, row, TRUE);   // (ticked: shown)
    float P[3], side = 0;
    for (int c = 0; c < 3; c++) { P[c] = (lo[c] + hi[c]) / 2 - v->drawCentre[c]; float e = hi[c] - lo[c]; if (e > side) side = e; }
    if (side < 0.5f) side = 0.5f;
    float cy = cosf(v->yaw * 3.14159265f / 180), sy = sinf(v->yaw * 3.14159265f / 180), cp = cosf(v->pitch * 3.14159265f / 180), sp = sinf(v->pitch * 3.14159265f / 180);
    float x1 = P[0] * cy + P[2] * sy, z1 = -P[0] * sy + P[2] * cy, y2 = P[1] * cp - z1 * sp, z2 = P[1] * sp + z1 * cp;
    float fit = side * 2.4f;
    v->panx = -x1; v->pany = -y2; v->dist = fit + z2; v->zoomHint = fit;
    InvalidateRect(v->gl, NULL, FALSE);
}
// the list's tooltips: shown only once the mouse has rested a while, gone as soon as it moves
static LRESULT CALLBACK V3ListSub(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
    (void)id;
    V3 *v = (V3 *)ref;
    if (msg == WM_MOUSEMOVE && v && v->rowTip) {             // the tooltip follows the row under the pointer (any column)
        LVHITTESTINFO hi; ZeroMemory(&hi, sizeof hi); hi.pt.x = (short)LOWORD(lp); hi.pt.y = (short)HIWORD(lp);
        int it = ListView_SubItemHitTest(h, &hi); if (it < 0 || hi.iItem < 0) it = -1;
        if (it != v->rowTipItem) {
            static wchar_t buf[8192]; buf[0] = 0;
            v->rowTipItem = it;
            SendMessageW(v->rowTip, TTM_POP, 0, 0);
            if (it >= 0) V3EntryTip(v, it, buf, 8192);
            TOOLINFOW ti; ZeroMemory(&ti, sizeof ti); ti.cbSize = TTTOOLINFOW_V2_SIZE; ti.hwnd = h; ti.uId = 1; ti.lpszText = buf;
            SendMessageW(v->rowTip, TTM_UPDATETIPTEXTW, 0, (LPARAM)&ti);   // (empty: no tooltip there)
        }
    }
    if (msg == WM_MOUSELEAVE && v) v->rowTipItem = -2;       // (back over the same row later: its text again, the list may have changed)
    if (msg == WM_MOUSEMOVE) {
        static LPARAM last = -1;
        if (lp != last) { last = lp; HWND tt = ListView_GetToolTips(h); if (tt && IsWindowVisible(tt)) SendMessageW(tt, TTM_POP, 0, 0); }
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, V3ListSub, 31);
    return DefSubclassProc(h, msg, wp, lp);
}
// Show all / Hide all: every entry (also those in closed groups)
static void V3SetAll(V3 *v, int show) {
    for (int k = 0; k < v->part.nmat && k < VOX_MAXMAT; k++) if (v->part.matCount[k]) v->hidden[k] = (unsigned char)!show;
    V3FillList(v);
    V3RequestBuild(v);
}
// a tick changed in the list (by click or keyboard): an entry, or a whole group
// a whole group ticked / unticked: remembered by name at once - walking is nearly always loading the next square, and a
// tick made then (the list's entries already gone) was lost; things in the group follow it in every square loaded after
// a thing's tick remembered by name (things in the next area / square with that name follow it)
static void V3KeepSet(V3 *v, const char *name, unsigned char hid) {
    int q = 0; while (q < v->nkeep && strcmp(v->keepName[q], name)) q++;
    if (q == v->nkeep) {
        char (*nn)[VOX_MATN] = (char (*)[VOX_MATN])realloc(v->keepName, (size_t)(v->nkeep + 1) * VOX_MATN); if (nn) v->keepName = nn;
        unsigned char *nh = (unsigned char *)realloc(v->keepHidden, (size_t)(v->nkeep + 1)); if (nh) v->keepHidden = nh;
        if (!nn || !nh) return;
        snprintf(v->keepName[q], VOX_MATN, "%s", name); v->nkeep++;
    }
    v->keepHidden[q] = hid;
}
static void V3KgSet(V3 *v, const char *g, unsigned char st) {
    int r = 0; while (r < v->nkg && strcmp(v->kgName[r], g)) r++;
    if (r == v->nkg) {
        char (*kn)[VOX_MATN] = (char (*)[VOX_MATN])realloc(v->kgName, (size_t)(v->nkg + 1) * VOX_MATN); if (kn) v->kgName = kn;
        unsigned char *ks = (unsigned char *)realloc(v->kgState, (size_t)(v->nkg + 1)); if (ks) v->kgState = ks;
        if (!kn || !ks) return;
        snprintf(v->kgName[r], VOX_MATN, "%s", g); v->nkg++;
    }
    v->kgState[r] = st;
}
static void V3ListTicked(V3 *v, int row, int oldState, int newState) {
    if (row < 0 || row >= v->nlist) return;
    int lm = v->listMat[row];
    v->fillingList = 1;
    if (lm < 0) {                                           // a group: from all shown -> hide all; from none / some -> show all
        int g = -1 - lm, show = oldState != 2 || v->grpSome[g]; (void)newState;
        int par = g < v->ngrp ? v->grpParent[g] : -1;
        if (par < 0) V3KgSet(v, v->grpName[g], show ? 1 : 2);
        else for (int q = 0; q < v->nkg; q++) if (!strcmp(v->kgName[q], v->grpName[par])) v->kgState[q] = 0;   // (one island: its group is mixed now)
        for (int k = 0; k < v->grpN[g]; k++) {
            int id = v->grpIds[v->grpStart[g] + k]; v->hidden[id] = (unsigned char)!show; if (v->matRow[id] >= 0) ListView_SetCheckState(v->list, v->matRow[id], show);
            if (par >= 0) V3KeepSet(v, v->part.matName[id], v->hidden[id]);                // (an island's: remembered by name)
        }
        V3SetGroupRow(v, g); if (par >= 0) V3SetGroupRow(v, par);
        for (int q = v->ngrpTop; q < v->ngrp; q++) if (v->grpParent[q] == g) V3SetGroupRow(v, q);   // (the islands under Island)
    } else {
        v->hidden[lm] = (unsigned char)(newState != 2);
        V3SetGroupRow(v, v->grpOfMat[lm]);
        { int gp = v->grpOfMat[lm] >= 0 ? v->grpParent[v->grpOfMat[lm]] : -1; if (gp >= 0) V3SetGroupRow(v, gp); }
        char g[VOX_MATN]; V3MatCat(v, lm, g);
        for (int q = 0; q < v->nkg; q++) if (!strcmp(v->kgName[q], g)) v->kgState[q] = 0;   // (one thing on its own: the group is mixed now)
        V3KeepSet(v, v->part.matName[lm], v->hidden[lm]);                                    // (remembered by name at once)
    }
    v->fillingList = 0;
}

/* ------------------------------------------------------------------ layout */
static void V3Layout(V3 *v) {
    RECT rc; GetClientRect(v->wnd, &rc);
    if (!v->panelW96) v->panelW96 = 340;
    int m = V3S(v, 8), pw = V3S(v, v->panelW96), rh = V3S(v, 24), y = m, gap = V3S(v, 6);
    if (pw > rc.right - V3S(v, 200)) pw = rc.right - V3S(v, 200);       // (the view keeps some room)
    if (pw < V3S(v, 240)) pw = V3S(v, 240);
    int infoH = V3S(v, v->nCloth ? 150 : 128);
    MoveWindow(v->info, m, y, pw, infoH, TRUE); y += infoH + gap;
    if (IsWindowVisible(v->lod)) { MoveWindow(v->lod, m, y, pw, rh, TRUE); y += rh + gap; }
    if (IsWindowVisible(v->resSl)) {
        MoveWindow(v->resLbl, m, y + V3S(v, 3), pw, rh - V3S(v, 3), TRUE); y += rh;
        MoveWindow(v->resSl, m, y, pw, rh + V3S(v, 4), TRUE); y += rh + V3S(v, 4) + gap;
    }
    if (IsWindowVisible(v->walkCb)) { MoveWindow(v->walkCb, m, y, pw, rh, TRUE); y += rh + gap; }
    if (IsWindowVisible(v->slCb)) { MoveWindow(v->slCb, m, y, pw, V3S(v, 480), TRUE); y += rh + gap; }   // DKB: the sublayer
    if (IsWindowVisible(v->collCb)) { MoveWindow(v->collCb, m, y, pw, rh, TRUE); y += rh + gap; }
    if (IsWindowVisible(v->wDetSl)) {                     // walking: how far full detail reaches
        MoveWindow(v->wDetLbl, m, y + V3S(v, 3), pw, rh - V3S(v, 3), TRUE); y += rh;
        MoveWindow(v->wDetSl, m, y, pw, rh + V3S(v, 4), TRUE); y += rh + V3S(v, 4) + gap;
    }
    if (IsWindowVisible(v->wSpdSl)) {                     // walking: the speed
        MoveWindow(v->wSpdLbl, m, y + V3S(v, 3), pw, rh - V3S(v, 3), TRUE); y += rh;
        MoveWindow(v->wSpdSl, m, y, pw, rh + V3S(v, 4), TRUE); y += rh + V3S(v, 4) + gap;
    }
    if (IsWindowVisible(v->wHgtSl)) {                     // walking: the player's height
        MoveWindow(v->wHgtLbl, m, y + V3S(v, 3), pw, rh - V3S(v, 3), TRUE); y += rh;
        MoveWindow(v->wHgtSl, m, y, pw, rh + V3S(v, 4), TRUE); y += rh + V3S(v, 4) + gap;
    }
    if (IsWindowVisible(v->wJmpSl)) {                     // walking: the jump's height
        MoveWindow(v->wJmpLbl, m, y + V3S(v, 3), pw, rh - V3S(v, 3), TRUE); y += rh;
        MoveWindow(v->wJmpSl, m, y, pw, rh + V3S(v, 4), TRUE); y += rh + V3S(v, 4) + gap;
    }
    if (IsWindowVisible(v->ovlCb)) { MoveWindow(v->ovlCb, m, y, pw, V3S(v, 360), TRUE); y += rh + gap; }
    if (IsWindowVisible(v->scnCb)) { MoveWindow(v->scnCb, m, y, pw, V3S(v, 360), TRUE); y += rh + gap; }
    if (IsWindowVisible(v->prbCb)) { MoveWindow(v->prbCb, m, y, pw, V3S(v, 480), TRUE); y += rh + gap; }
    if (IsWindowVisible(v->sndCb)) { MoveWindow(v->sndCb, m, y, pw, V3S(v, 480), TRUE); y += rh + gap; }
    if (v->nCloth || v->hasWater) { MoveWindow(v->clothCb, m, y, pw, rh, TRUE); y += rh + gap; }
    if (v->nsim && v->part.isModel && v->hasSkeleton) { MoveWindow(v->simCb, m, y, pw, rh, TRUE); y += rh + gap; }
    if ((v->hb.ok && v->part.isModel && v->hasSkeleton) || v->hasCliffs) { MoveWindow(v->hbCb, m, y, pw, rh, TRUE); y += rh + gap; }
    if (v->hasLandmarks) { MoveWindow(v->lmCb, m, y, pw, rh, TRUE); y += rh + gap; }
    if (IsWindowVisible(v->propCb)) { MoveWindow(v->propCb, m, y, pw, rh, TRUE); y += rh + gap; }
    if (IsWindowVisible(v->wRipSl)) {                     // terrain water: the ripple pattern's size
        MoveWindow(v->wRipLbl, m, y + V3S(v, 3), pw, rh - V3S(v, 3), TRUE); y += rh;
        MoveWindow(v->wRipSl, m, y, pw, rh + V3S(v, 4), TRUE); y += rh + V3S(v, 4) + gap;
        MoveWindow(v->wRspLbl, m, y + V3S(v, 3), pw, rh - V3S(v, 3), TRUE); y += rh;
        MoveWindow(v->wRspSl, m, y, pw, rh + V3S(v, 4), TRUE); y += rh + V3S(v, 4) + gap;
    }
    if (IsWindowVisible(v->csl)) {                        // the collectibles' size
        MoveWindow(v->cslbl, m, y + V3S(v, 3), pw, rh - V3S(v, 3), TRUE); y += rh;
        MoveWindow(v->csl, m, y, pw, rh + V3S(v, 4), TRUE); y += rh + V3S(v, 4) + gap;
    }
    if (v->part.isModel && v->hasSkeleton) {                 // models: animation file and list, Play and the frame slider instead of the cut
        if (v->nAtt) { MoveWindow(v->attachCb, m, y, pw, rh, TRUE); y += rh + gap; }
        MoveWindow(v->keepCb, m, y, pw, rh, TRUE); y += rh + gap;

        MoveWindow(v->animFileCb, m, y, pw, V3S(v, 300), TRUE); y += rh + gap;
        MoveWindow(v->animCb, m, y, pw, V3S(v, 400), TRUE); y += rh + gap;
        int pb = V3S(v, 60), sb = V3S(v, 92);
        MoveWindow(v->play, m, y, pb, rh, TRUE); MoveWindow(v->speedCb, m + pb + gap, y, sb, V3S(v, 200), TRUE);
        MoveWindow(v->frame, m + pb + sb + 2 * gap, y, pw - pb - sb - 2 * gap, rh + V3S(v, 4), TRUE); y += rh + V3S(v, 4) + gap;
        if (v->ncol) { MoveWindow(v->colCb, m, y, pw, V3S(v, 400), TRUE); y += rh + gap; }
        if (v->faceRows) { MoveWindow(v->faceCb, m, y, pw, V3S(v, 400), TRUE); y += rh + gap; }
    } else if (!v->walk && !v->loadUI) {                  // (walking, or a load running: no cut)
        ShowWindow(v->cutlbl, SW_SHOW); ShowWindow(v->cut, SW_SHOW);
        MoveWindow(v->cutlbl, m, y + V3S(v, 3), pw, rh - V3S(v, 3), TRUE); y += rh;
        MoveWindow(v->cut, m, y, pw, rh + V3S(v, 4), TRUE); y += rh + V3S(v, 4) + gap;
    } else { ShowWindow(v->cutlbl, SW_HIDE); ShowWindow(v->cut, SW_HIDE); }   // (walking: no ground layers, no cut)
    {   int bw4 = (pw - 3 * gap) / 4;                     // Controls (a little wider) | Reset | Top | Save
        MoveWindow(v->ctlBtn, m, y, bw4 + V3S(v, 8), rh + V3S(v, 2), TRUE);
        int x2 = m + bw4 + V3S(v, 8) + gap, bw3 = (pw - (x2 - m) - 2 * gap) / 3;
        MoveWindow(v->reset, x2, y, bw3, rh + V3S(v, 2), TRUE); MoveWindow(v->topb, x2 + bw3 + gap, y, bw3, rh + V3S(v, 2), TRUE);
        MoveWindow(v->saveb, x2 + 2 * (bw3 + gap), y, m + pw - (x2 + 2 * (bw3 + gap)), rh + V3S(v, 2), TRUE); }
    y += rh + V3S(v, 2) + gap;
    MoveWindow(v->exportb, m, y, pw, rh + V3S(v, 2), TRUE); y += rh + V3S(v, 2) + gap;
    if ((V3IsTerrainGrid(v) || V3IsDkbLayer(v)) && !v->walk) {   // PNG (view) | PNG (all) | Height map (the world's terrain / a DKB layer)
        int tw = (pw - 2 * gap) / 3; ShowWindow(v->hmapb, SW_SHOW);
        MoveWindow(v->pngb, m, y, tw, rh + V3S(v, 2), TRUE); MoveWindow(v->pngAllb, m + tw + gap, y, tw, rh + V3S(v, 2), TRUE);
        MoveWindow(v->hmapb, m + 2 * (tw + gap), y, pw - 2 * (tw + gap), rh + V3S(v, 2), TRUE);
    } else {                                              // PNG (view) | PNG (all)
        int hw = (pw - gap) / 2; ShowWindow(v->hmapb, SW_HIDE);
        MoveWindow(v->pngb, m, y, hw, rh + V3S(v, 2), TRUE); MoveWindow(v->pngAllb, m + hw + gap, y, pw - hw - gap, rh + V3S(v, 2), TRUE); }
    y += rh + V3S(v, 2) + gap * 2;
    MoveWindow(v->matlbl, m, y + V3S(v, 3), pw, rh - V3S(v, 3), TRUE); y += rh;
    {   int sb2 = V3S(v, 150);                          // sort order + find box
        MoveWindow(v->sortCb, m, y, sb2, V3S(v, 200), TRUE); MoveWindow(v->findEd, m + sb2 + gap, y, pw - sb2 - gap, rh, TRUE); y += rh + gap; }
    int helpH = v->walk ? V3S(v, 22) + rh + V3S(v, 4) : V3S(v, 40);     // (walking: the walking line + the x / y / z boxes)
    int bw = (pw - gap) / 2;
    int listH = rc.bottom - y - m - rh - gap - helpH - gap; if (listH < V3S(v, 60)) listH = V3S(v, 60);
    int stOn = v->stList && V3IsDkbLayer(v) && v->partOk, stH = 0;   // (.364: Smashin' Stats under the buttons - the list gets half)
    if (stOn) { int a2 = listH - rh - gap; listH = a2 / 2; stH = a2 - listH - gap; if (listH < V3S(v, 60)) listH = V3S(v, 60); if (stH < V3S(v, 60)) stH = V3S(v, 60); }
    ShowWindow(v->stLbl, stOn ? SW_SHOW : SW_HIDE); ShowWindow(v->stList, stOn ? SW_SHOW : SW_HIDE);
    MoveWindow(v->list, m, y, pw, listH, TRUE); y += listH + gap;
    MoveWindow(v->all, m, y, bw, rh, TRUE); MoveWindow(v->none, m + bw + gap, y, bw, rh, TRUE); y += rh + gap;
    if (stOn) {
        MoveWindow(v->stLbl, m, y + V3S(v, 3), pw, rh - V3S(v, 3), TRUE); y += rh;
        MoveWindow(v->stList, m, y, pw, stH, TRUE); y += stH + gap;
        int s2 = V3S(v, 86), s0 = (pw - s2 - V3S(v, 24)) * 45 / 100, s1 = pw - s2 - s0 - V3S(v, 24);
        ListView_SetColumnWidth(v->stList, 0, s0); ListView_SetColumnWidth(v->stList, 1, s1); ListView_SetColumnWidth(v->stList, 2, s2);
        V3StTop(v);
    }
    if (v->walk && v->wEd[0]) {                           // walking: the walking line, then the x / y / z warp boxes
        MoveWindow(v->coord, m, y, pw, V3S(v, 22), TRUE);
        int ly = y + V3S(v, 22) + V3S(v, 4), lw = V3S(v, 14), cw = (pw - 3 * lw - 2 * gap) / 3;
        for (int k = 0; k < 3; k++) {
            int x0 = m + k * (lw + cw + gap);
            MoveWindow(v->wEdL[k], x0, ly + V3S(v, 3), lw - V3S(v, 3), rh - V3S(v, 3), TRUE);
            MoveWindow(v->wEd[k], x0 + lw, ly, cw, rh, TRUE);
            ShowWindow(v->wEdL[k], SW_SHOW); ShowWindow(v->wEd[k], SW_SHOW);
        }
    } else {
        MoveWindow(v->coord, m, y, pw, helpH, TRUE);      // the place under the cursor
        for (int k = 0; k < 3; k++) if (v->wEd[k]) { ShowWindow(v->wEdL[k], SW_HIDE); ShowWindow(v->wEd[k], SW_HIDE); }
    }
    ShowWindow(v->help, SW_HIDE);
    // list columns: # (an indented tick, swatch and 3 digits) and the count keep their width (dragged ones too),
    // the name takes the rest
    if (v->colsSet) { int a = ListView_GetColumnWidth(v->list, 0), c = ListView_GetColumnWidth(v->list, 2); if (a > 0) v->col0W96 = MulDiv(a, 96, v->dpi); if (c > 0) v->col2W96 = MulDiv(c, 96, v->dpi); }
    if (!v->col0W96) v->col0W96 = 92; if (!v->col2W96) v->col2W96 = 48;
    int c0 = V3S(v, v->col0W96), c2 = V3S(v, v->col2W96), c1 = pw - c0 - c2 - V3S(v, 24); if (c1 < V3S(v, 60)) c1 = V3S(v, 60);
    ListView_SetColumnWidth(v->list, 0, c0); ListView_SetColumnWidth(v->list, 1, c1); ListView_SetColumnWidth(v->list, 2, c2);
    v->colsSet = 1;
    int gx = m + pw + m;
    MoveWindow(v->gl, gx, m, rc.right - gx - m > 10 ? rc.right - gx - m : 10, rc.bottom - 2 * m > 10 ? rc.bottom - 2 * m : 10, TRUE);
    if (v->ldText) {                                     // the loading status: over the bottom of the view
        int sw = rc.right - gx - m - V3S(v, 4); if (sw < 10) sw = 10;
        int bh = V3S(v, 8), th = rh, sy = rc.bottom - m - V3S(v, 2) - bh - th;
        SetWindowPos(v->ldText, HWND_TOP, gx + V3S(v, 2), sy, sw, th, SWP_NOACTIVATE);
        SetWindowPos(v->ldBar, HWND_TOP, gx + V3S(v, 2), sy + th, sw, bh, SWP_NOACTIVATE);
    }
}
// the loading status line and bar: shown once a load / build has taken more than 0.4 s, until it's finished
/* ------------------------------------------------------------------ saved views
   "Save" keeps how a view looks - the camera, the options (resolution / textures, ground layer, probes, sounds,
   animation, colours, check boxes, list order), the cut, and which list entries are ticked - in
   <exe folder>\saved_views\<hash>.txt, one file per object / area (the key: the part's folder and what's loaded).
   Opening that object / area again puts it all back once it has loaded. */
static void V3UpdateCutLabel(V3 *v);
int UiChoiceDialog(HWND owner, const wchar_t *title, const wchar_t *heading, const wchar_t *text,
                   const wchar_t *const *titles, const wchar_t *const *descs, int n, int def);
static const int kV3SavedCtl[] = { V3_LOD, V3_OVERLAY, V3_PROBES, V3_SOUNDS, V3_ATTACH, V3_KEEP, V3_CLOTH, V3_HELPER, V3_LANDMARKS, V3_PROPS,
                                   V3_CLOTHSIM, V3_ANIMFILE, V3_ANIM, V3_SPEED, V3_COLOUR, V3_SORT };
static void V3ViewKey(const V3 *v, wchar_t *key, size_t n) {
    wchar_t g[2048]; swprintf(g, 2048, L"%ls", v->geom);
    if (!wcsncmp(g, L"terrainarea:", 12)) { wchar_t *c = g; for (int k = 0; k < 3 && c; k++) c = wcschr(c + 1, L','); if (c) *c = 0; }   // (not the ground layer)
    swprintf(key, n, L"%ls|%ls", v->dir, g);
}
static void V3ViewPath(const V3 *v, wchar_t *out, size_t n, int makeDir) {
    wchar_t key[4200]; V3ViewKey(v, key, 4200);
    unsigned long long h = 1469598103934665603ULL; for (const wchar_t *q = key; *q; q++) { h ^= (unsigned)*q; h *= 1099511628211ULL; }
    wchar_t exe[1024]; GetModuleFileNameW(NULL, exe, 1024); wchar_t *sl = wcsrchr(exe, L'\\'); if (sl) *sl = 0;
    wchar_t d[1100]; swprintf(d, 1100, L"%ls\\saved_views", exe); if (makeDir) CreateDirectoryW(d, NULL);
    swprintf(out, n, L"%ls\\%016llx.txt", d, h);
}
static int V3IsCombo(HWND h) { wchar_t c[32]; GetClassNameW(h, c, 32); return !_wcsicmp(c, L"ComboBox"); }
// the view's state as text (UTF-8)
static char *V3ViewText(V3 *v) {
    size_t cap = 4096 + (size_t)VOX_MAXMAT * (VOX_MATN + 16), o = 0; char *t = (char *)malloc(cap); if (!t) return NULL;
    wchar_t key[4200]; V3ViewKey(v, key, 4200);
    char k8[8400]; WideCharToMultiByte(CP_UTF8, 0, key, -1, k8, sizeof k8, NULL, NULL);
    o += snprintf(t + o, cap - o, "ns2dig view 1\nkey %s\nlod %d\novl %d\ncut %d\ncam %.6g %.6g %.6g %.6g %.6g\n", k8, v->lodSel, v->ovlSel, v->cutPos, v->yaw, v->pitch, v->dist, v->panx, v->pany);
    if (V3IsTerrainGrid(v)) o += snprintf(t + o, cap - o, "res %d\n", V3ResPos(v));                  // (terrain: the resolution slider)
    if (v->ncinst && V3CollS(v) != 1) o += snprintf(t + o, cap - o, "csize %g\n", V3CollS(v));      // (the collectibles' size)
    if (IsWindowVisible(v->wRipSl)) o += snprintf(t + o, cap - o, "wrip %g\nwrsp %g\n", v->wRip, v->wRsp);   // (the water sliders)
    if (v->animSel > 0 && !v->playing) o += snprintf(t + o, cap - o, "frame %d\n", (int)v->animFrame);       // (a paused animation's frame)
    {   int a = ListView_GetColumnWidth(v->list, 0), c = ListView_GetColumnWidth(v->list, 2);
        o += snprintf(t + o, cap - o, "panel %d\ncol0 %d\ncol2 %d\n", v->panelW96, a > 0 ? MulDiv(a, 96, v->dpi) : v->col0W96, c > 0 ? MulDiv(c, 96, v->dpi) : v->col2W96); }
    for (size_t i = 0; i < sizeof kV3SavedCtl / sizeof kV3SavedCtl[0]; i++) {
        HWND h = GetDlgItem(v->wnd, kV3SavedCtl[i]); if (!h || !IsWindowVisible(h)) continue;
        long val = V3IsCombo(h) ? (long)SendMessageW(h, CB_GETCURSEL, 0, 0) : (long)(SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED);
        o += snprintf(t + o, cap - o, "ctl %d %ld\n", kV3SavedCtl[i], val);
    }
    for (int k = 0; k < v->part.nmat && k < VOX_MAXMAT && o + VOX_MATN + 16 < cap; k++) o += snprintf(t + o, cap - o, "hide %d %s\n", v->hidden[k] ? 1 : 0, v->part.matName[k]);
    return t;
}
static char *V3ReadSavedView(V3 *v) {
    wchar_t path[1300]; V3ViewPath(v, path, 1300, 0);
    size_t n; unsigned char *b = VoxReadFile(path, &n); if (!b) return NULL;
    char *t = (char *)realloc(b, n + 1); if (!t) { free(b); return NULL; }
    t[n] = 0;
    if (strncmp(t, "ns2dig view 1\n", 14)) { free(t); return NULL; }
    return t;
}
static int V3SaveView(V3 *v) {
    char *t = V3ViewText(v); if (!t) return 0;
    wchar_t path[1300]; V3ViewPath(v, path, 1300, 1);
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    int ok = 0;
    if (f != INVALID_HANDLE_VALUE) { DWORD wr; ok = WriteFile(f, t, (DWORD)strlen(t), &wr, NULL) && wr == strlen(t); CloseHandle(f); }
    free(t);
    return ok;
}
// a saved number from the text ("lod 2")
static int V3SavedInt(const char *t, const char *what, int *out) {
    char k[40]; snprintf(k, sizeof k, "\n%s ", what); const char *q = strstr(t, k); if (!q) return 0;
    *out = atoi(q + strlen(k)); return 1;
}
// put a saved view back, a step at a time: options that load again (resolution, ground layer...) wait for that
// load to finish (called again when the view has been built); then the ticks, the cut and the camera
static void V3RestorePass(V3 *v) {
    if (!v->restoreTxt || v->thread) return;
    if (--v->restoreLeft < 0) { free(v->restoreTxt); v->restoreTxt = NULL; return; }
    const char *t = v->restoreTxt; int changed = 0;
    for (const char *q = strstr(t, "\nctl "); q; q = strstr(q + 1, "\nctl ")) {
        int id = 0; long val = 0; if (sscanf(q + 5, "%d %ld", &id, &val) != 2) continue;
        HWND h = GetDlgItem(v->wnd, id); if (!h || !IsWindowVisible(h) || !IsWindowEnabled(h)) continue;
        if (V3IsCombo(h)) {
            if (val < 0 || val >= (long)SendMessageW(h, CB_GETCOUNT, 0, 0) || (long)SendMessageW(h, CB_GETCURSEL, 0, 0) == val) continue;
            SendMessageW(h, CB_SETCURSEL, (WPARAM)val, 0); SendMessageW(v->wnd, WM_COMMAND, MAKEWPARAM(id, CBN_SELCHANGE), (LPARAM)h);
        } else {
            if ((SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED) == (val != 0)) continue;
            SendMessageW(h, BM_SETCHECK, val ? BST_CHECKED : BST_UNCHECKED, 0); SendMessageW(v->wnd, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), (LPARAM)h);
        }
        changed = 1;
        if (v->thread) return;                                // loading again: carry on when it's done
    }
    int cut; if (V3SavedInt(t, "cut", &cut) && cut != v->cutPos && cut >= 0 && cut <= 1000) { v->cutPos = cut; SendMessageW(v->cut, TBM_SETPOS, TRUE, cut); V3UpdateCutLabel(v); }
    int hc = 0;
    {   const char *q = strstr(t, "\ncsize "); float cs;            // the collectibles' size
        if (q && sscanf(q + 7, "%f", &cs) == 1 && cs >= 1 && cs <= 100 && cs != V3CollS(v) && v->ncinst) { v->collUser = 1; v->collScale = cs; V3CollApplyScale(v); V3CollTexts(v); V3CollSliderSync(v); hc = 1; } }
    {   float wr, ws; const char *q;                          // the water sliders (views saved from .238 on)
        if ((q = strstr(t, "\nwrip ")) && sscanf(q + 6, "%f", &wr) == 1 && wr >= 20 && wr <= 400) {
            v->wRip = roundf(wr / 10) * 10; SendMessageW(v->wRipSl, TBM_SETPOS, TRUE, (LPARAM)(v->wRip / 10)); V3WaterRipLabel(v); }
        if ((q = strstr(t, "\nwrsp ")) && sscanf(q + 6, "%f", &ws) == 1 && ws >= 0 && ws <= 20) {
            v->wRsp = roundf(ws); SendMessageW(v->wRspSl, TBM_SETPOS, TRUE, (LPARAM)v->wRsp); V3WaterSpdLabel(v); }
    }
    {   int fr;                                               // a paused animation's frame (after the animation itself is back)
        if (V3SavedInt(t, "frame", &fr) && v->animSel > 0 && fr >= 0 && fr < (v->anim.frames > 0 ? v->anim.frames : 1) && (int)v->animFrame != fr) {
            v->playing = 0; v->animFrame = (float)fr; SendMessageW(v->frame, TBM_SETPOS, TRUE, fr); V3ApplyPose(v); V3UpdateFrameLabel(v); }
    }
    for (const char *q = strstr(t, "\nhide "); q; q = strstr(q + 1, "\nhide ")) {
        int hid = q[6] == '1'; const char *nm = q + 8; const char *e = strchr(nm, '\n'); size_t L = e ? (size_t)(e - nm) : strlen(nm);
        for (int k = 0; k < v->part.nmat && k < VOX_MAXMAT; k++)
            if (strlen(v->part.matName[k]) == L && !strncmp(v->part.matName[k], nm, L) && v->hidden[k] != hid) { v->hidden[k] = (unsigned char)hid; hc = 1; }
    }
    float c[5];
    { const char *q = strstr(t, "\ncam "); if (q && sscanf(q + 5, "%f %f %f %f %f", &c[0], &c[1], &c[2], &c[3], &c[4]) == 5) { v->yaw = c[0]; v->pitch = c[1]; v->dist = c[2]; v->zoomHint = 0; v->panx = c[3]; v->pany = c[4]; } }
    if (hc) { V3FillList(v); V3RequestBuild(v); }
    InvalidateRect(v->gl, NULL, FALSE);
    if (!changed && !hc) { free(v->restoreTxt); v->restoreTxt = NULL; }
}
// closing with the window's X: offer to save over the saved view when it has changed (nothing saved: just close)
static int V3AskSaveOnClose(V3 *v) {
    if (!v->partOk || !v->haveMesh || v->restoreTxt || v->walk) return 1;   // (walking: Save is the save point - no question)
    char *old = V3ReadSavedView(v); if (!old) return 1;
    char *now = V3ViewText(v);
    int same = now && !strcmp(old, now);
    free(old); free(now);
    if (same) return 1;
    static const wchar_t *const ct[2] = { L"Save and close", L"Close without saving" };
    static const wchar_t *const cd[2] = { L"Save the view as it is now over the saved one - it opens like this next time.",
                                          L"Keep the saved view as it was." };
    int r = UiChoiceDialog(v->wnd, L"Save the view?", L"This view has changed since it was saved.",
                           L"Save it over the saved view? (Cancel keeps the window open.)", ct, cd, 2, 1);   // 1 save, 2 don't, 0 cancel
    if (r == 0) return 0;
    if (r == 1 && !V3SaveView(v)) MessageBoxW(v->wnd, L"The view couldn't be saved (the saved_views folder beside ns2dig.exe couldn't be written).", L"Save the view", MB_OK | MB_ICONWARNING);
    return 1;
}
// while a part / the map loads: no resolution box or slider and no cut (they'd act on something not there yet), and the
// buttons greyed (Controls, Reset, Top, Save, the exports, Show / Hide all, the walk / landmark / prop boxes) - .239 had
// them all live during the load. Back when the load is done (V3BusyOff); the box / slider then as the loaded part needs.
static void V3Layout(V3 *v);
static void V3LoadUI(V3 *v, int on) {
    v->loadUI = on;
    HWND b[] = { v->ctlBtn, v->reset, v->topb, v->saveb, v->exportb, v->pngb, v->pngAllb, v->all, v->none, v->walkCb, v->lmCb, v->propCb };
    for (size_t i = 0; i < sizeof b / sizeof b[0]; i++) if (b[i]) EnableWindow(b[i], !on);
    if (on) {
        if (v->lod) ShowWindow(v->lod, SW_HIDE);
        // terrain views keep the resolution slider while loading (user, .240): moving it stops this load (cancel checks)
        // and loads the new resolution at once; walking has none
        if (v->resLbl) {
            int keep = (V3IsTerrainGrid(v) || V3IsDkbLayer(v)) && !v->walk;
            ShowWindow(v->resLbl, keep ? SW_SHOW : SW_HIDE); ShowWindow(v->resSl, keep ? SW_SHOW : SW_HIDE);
            if (keep) { EnableWindow(v->resSl, TRUE); SendMessageW(v->resSl, TBM_SETPOS, TRUE, V3ResPos(v)); V3ResLabel(v); }
        }
    }
    if (v->lod) V3Layout(v);
}
static void V3BusyOff(V3 *v) {
    v->busyOn = 0;
    if (v->loadUI) V3LoadUI(v, 0);
    if (v->ldText) { ShowWindow(v->ldText, SW_HIDE); ShowWindow(v->ldBar, SW_HIDE); }
}
static void V3BusyUpdate(V3 *v) {
    if (!v->ldText || !v->thread) return;
    wchar_t t[220]; long prog;
    if (v->loading) {
        long n = v->ldN, d = v->ldDone; if (d > n) d = n;
        if (n > 0) { prog = v->ldBase + (long)((long long)v->ldSpan * d / n); swprintf(t, 220, L"%ls... %ld of %ld", v->ldStage, d, n); }
        else { prog = v->ldProg; swprintf(t, 220, L"%ls", v->ldStage); }
    } else { prog = v->progress; swprintf(t, 220, L"Building the surface... %ld%%", v->progress / 10); }
    if (!v->busyOn) {
        if (GetTickCount() - v->busyT0 < 400) return;
        v->busyOn = 1; V3Layout(v);
        ShowWindow(v->ldText, SW_SHOWNOACTIVATE); ShowWindow(v->ldBar, SW_SHOWNOACTIVATE);
    }
    wchar_t old[220]; GetWindowTextW(v->ldText, old, 220); if (wcscmp(old, t)) SetWindowTextW(v->ldText, t);
    int marq = prog < 0;
    if (marq != v->busyMarq) {                          // step of unknown length: the bar just moves
        LONG_PTR st = GetWindowLongPtrW(v->ldBar, GWL_STYLE);
        SetWindowLongPtrW(v->ldBar, GWL_STYLE, marq ? (st | PBS_MARQUEE) : (st & ~(LONG_PTR)PBS_MARQUEE));
        SendMessageW(v->ldBar, PBM_SETMARQUEE, marq, 30); v->busyMarq = marq;
    }
    if (!marq) SendMessageW(v->ldBar, PBM_SETPOS, prog > 1000 ? 1000 : prog, 0);
}

static HWND V3Ctl(V3 *v, const wchar_t *cls, const wchar_t *text, DWORD style, DWORD ex, int id) {
    HWND h = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, v->wnd, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SendMessageW(h, WM_SETFONT, (WPARAM)v->font, TRUE);
    return h;
}

static void V3UpdateCutLabel(V3 *v) {
    wchar_t t[128];
    if (v->cutPos >= 1000) swprintf(t, 128, L"Cut off the top: none (drag to look inside)");
    else swprintf(t, 128, L"Cut off the top: showing the lowest %d%%", v->cutPos / 10);
    SetWindowTextW(v->cutlbl, t);
}

static LRESULT CALLBACK V3Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    V3 *v = (V3 *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    // before WM_CREATE and after WM_NCDESTROY there is no state: controls being destroyed can still
    // send notifications here
    if (!v && msg != WM_CREATE) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_CREATE: {
        v = (V3 *)((CREATESTRUCTW *)lp)->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)v);
        v->wnd = hwnd;
        v->info  = V3Ctl(v, L"EDIT", L"Loading...", ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL, 0, V3_INFO);   // scrolls when the text is longer than the box
        v->lod   = V3Ctl(v, L"BUTTON", L"Low resolution (faster - untick for full detail)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, V3_LOD);
        v->resLbl = V3Ctl(v, L"STATIC", L"", SS_LEFT, 0, V3_RESLBL);             // terrain views: the resolution slider (in place of the box)
        v->resSl  = V3Ctl(v, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP, 0, V3_RES);
        SendMessageW(v->resSl, TBM_SETRANGE, TRUE, MAKELPARAM(0, 2)); SendMessageW(v->resSl, TBM_SETPOS, TRUE, V3ResPos(v));
        ShowWindow(v->resLbl, SW_HIDE); ShowWindow(v->resSl, SW_HIDE);
        v->cutlbl = V3Ctl(v, L"STATIC", L"", SS_LEFT, 0, V3_CUTLBL);
        v->cut   = V3Ctl(v, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 0, V3_CUT);
        SendMessageW(v->cut, TBM_SETRANGE, TRUE, MAKELPARAM(0, 1000));
        SendMessageW(v->cut, TBM_SETPAGESIZE, 0, 50);
        SendMessageW(v->cut, TBM_SETPOS, TRUE, 1000);
        v->cutPos = 1000;
        v->cslbl = V3Ctl(v, L"STATIC", L"", SS_LEFT, 0, V3_CSIZELBL);
        v->csl   = V3Ctl(v, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 0, V3_CSIZE);
        SendMessageW(v->csl, TBM_SETRANGE, TRUE, MAKELPARAM(0, 200));
        SendMessageW(v->csl, TBM_SETLINESIZE, 0, 1); SendMessageW(v->csl, TBM_SETPAGESIZE, 0, 10);
        ShowWindow(v->cslbl, SW_HIDE); ShowWindow(v->csl, SW_HIDE);
        v->attachCb = V3Ctl(v, L"BUTTON", L"Head and tie attached", BS_AUTOCHECKBOX | WS_TABSTOP, 0, V3_ATTACH);
        ShowWindow(v->attachCb, SW_HIDE);
        v->keepCb = V3Ctl(v, L"BUTTON", L"Keep in place (ignore the Root bone's travel)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, V3_KEEP);
        ShowWindow(v->keepCb, SW_HIDE); SendMessageW(v->keepCb, BM_SETCHECK, BST_CHECKED, 0);
        v->clothCb = V3Ctl(v, L"BUTTON", L"Cloth physics (particles, links, collision)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, V3_CLOTH);
        ShowWindow(v->clothCb, SW_HIDE);
        v->hbCb = V3Ctl(v, L"BUTTON", L"Helper bones (shoulders, elbows, knees keep their shape)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, V3_HELPER);
        ShowWindow(v->hbCb, SW_HIDE); SendMessageW(v->hbCb, BM_SETCHECK, BST_CHECKED, 0);
        v->lmCb = V3Ctl(v, L"BUTTON", L"Show landmarks (mountains, cranes, gates...)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, V3_LANDMARKS);
        ShowWindow(v->lmCb, SW_HIDE); SendMessageW(v->lmCb, BM_SETCHECK, BST_CHECKED, 0);
        v->propCb = V3Ctl(v, L"BUTTON", L"Show props (coins, item boxes, lights, cars, signs...)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, V3_PROPS);
        v->walkCb = V3Ctl(v, L"BUTTON", L"Walk the world (first person: click the view, WASD, Esc)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, V3_WALK);
        ShowWindow(v->walkCb, SW_HIDE); v->wSpeedMul = 10; v->wDet = 1;
        v->collCb = V3Ctl(v, L"BUTTON", L"Collisions (C): walk with gravity, Space twice = fly", BS_AUTOCHECKBOX | WS_TABSTOP, 0, V3_WCOLL);
        ShowWindow(v->collCb, SW_HIDE);
        v->wDetLbl = V3Ctl(v, L"STATIC", L"", SS_LEFT, 0, V3_WDETLBL);
        v->wDetSl  = V3Ctl(v, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP, 0, V3_WDET);
        SendMessageW(v->wDetSl, TBM_SETRANGE, TRUE, MAKELPARAM(0, V3_NWALKDET - 1)); SendMessageW(v->wDetSl, TBM_SETPOS, TRUE, 1);
        ShowWindow(v->wDetLbl, SW_HIDE); ShowWindow(v->wDetSl, SW_HIDE);
        v->wRipLbl = V3Ctl(v, L"STATIC", L"", SS_LEFT, 0, V3_WRIPLBL);          // terrain water: the ripple pattern's size (20-400, steps of 10)
        v->wRipSl  = V3Ctl(v, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 0, V3_WRIP);
        SendMessageW(v->wRipSl, TBM_SETRANGE, TRUE, MAKELPARAM(2, 40)); SendMessageW(v->wRipSl, TBM_SETPOS, TRUE, 16); v->wRip = TERA_WATER_REPEAT;
        ShowWindow(v->wRipLbl, SW_HIDE); ShowWindow(v->wRipSl, SW_HIDE); V3WaterRipLabel(v);
        v->wRspLbl = V3Ctl(v, L"STATIC", L"", SS_LEFT, 0, V3_WRSPLBL);          // terrain water: the ripples' speed (0 = still - 20 units a second)
        v->wRspSl  = V3Ctl(v, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 0, V3_WRSP);
        SendMessageW(v->wRspSl, TBM_SETRANGE, TRUE, MAKELPARAM(0, 20)); SendMessageW(v->wRspSl, TBM_SETPOS, TRUE, 4); v->wRsp = 4;
        ShowWindow(v->wRspLbl, SW_HIDE); ShowWindow(v->wRspSl, SW_HIDE); V3WaterSpdLabel(v);
        SetTimer(v->wnd, V3_TIMER_WATER, 33, NULL);
        v->wHgtLbl = V3Ctl(v, L"STATIC", L"", SS_LEFT, 0, V3_WHGTLBL);
        v->wHgtSl  = V3Ctl(v, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP, 0, V3_WHGT);
        SendMessageW(v->wHgtSl, TBM_SETRANGE, TRUE, MAKELPARAM(0, 18)); SendMessageW(v->wHgtSl, TBM_SETPOS, TRUE, 5); v->wHeight = 3.5f;
        ShowWindow(v->wHgtLbl, SW_HIDE); ShowWindow(v->wHgtSl, SW_HIDE);
        v->wJmpLbl = V3Ctl(v, L"STATIC", L"", SS_LEFT, 0, V3_WJMPLBL);
        v->wJmpSl  = V3Ctl(v, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP, 0, V3_WJMP);
        SendMessageW(v->wJmpSl, TBM_SETRANGE, TRUE, MAKELPARAM(0, 19)); SendMessageW(v->wJmpSl, TBM_SETPOS, TRUE, 2); v->wJump = 0.75f;
        ShowWindow(v->wJmpLbl, SW_HIDE); ShowWindow(v->wJmpSl, SW_HIDE);
        v->wSpdLbl = V3Ctl(v, L"STATIC", L"", SS_LEFT, 0, V3_WSPDLBL);
        v->wSpdSl  = V3Ctl(v, TRACKBAR_CLASSW, L"", TBS_HORZ | WS_TABSTOP, 0, V3_WSPD);
        SendMessageW(v->wSpdSl, TBM_SETRANGE, TRUE, MAKELPARAM(1, 100)); SendMessageW(v->wSpdSl, TBM_SETPOS, TRUE, 10);
        ShowWindow(v->wSpdLbl, SW_HIDE); ShowWindow(v->wSpdSl, SW_HIDE);
        ShowWindow(v->propCb, SW_HIDE);
        v->simCb = V3Ctl(v, L"BUTTON", L"Simulate cloth while playing (tie and hair swing)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, V3_CLOTHSIM);
        ShowWindow(v->simCb, SW_HIDE); SendMessageW(v->simCb, BM_SETCHECK, BST_CHECKED, 0); v->simReset = 1;
        v->animFileCb = V3Ctl(v, L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP, 0, V3_ANIMFILE);
        v->animCb = V3Ctl(v, L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP, 0, V3_ANIM);
        SendMessageW(v->animCb, CB_SETMINVISIBLE, 25, 0);
        v->play = V3Ctl(v, L"BUTTON", L"Play", BS_PUSHBUTTON | WS_TABSTOP, 0, V3_PLAY);
        v->frame = V3Ctl(v, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 0, V3_FRAME);
        v->speedCb = V3Ctl(v, L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_TABSTOP, 0, V3_SPEED);
        v->colCb = V3Ctl(v, L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP, 0, V3_COLOUR);
        v->faceCb = V3Ctl(v, L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP, 0, V3_FACE);
        SendMessageW(v->faceCb, CB_SETMINVISIBLE, 25, 0); ShowWindow(v->faceCb, SW_HIDE);
        v->ovlCb = V3Ctl(v, L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP, 0, V3_OVERLAY);
        for (int k = 0; k < VOV_COUNT; k++) { wchar_t t[96]; swprintf(t, 96, L"Ground: %hs", kVovNames[k]); SendMessageW(v->ovlCb, CB_ADDSTRING, 0, (LPARAM)t); }
        SendMessageW(v->ovlCb, CB_SETCURSEL, 0, 0);
        ShowWindow(v->ovlCb, SW_HIDE);
        v->scnCb = V3Ctl(v, L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP, 0, V3_SCN);
        ShowWindow(v->scnCb, SW_HIDE);
        v->slCb = V3Ctl(v, L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP, 0, V3_SUBL);
        for (int i = 0; i < V3_NSUBL; i++) { wchar_t t[80]; swprintf(t, 80, L"%hs", g_subl[i].lbl); SendMessageW(v->slCb, CB_ADDSTRING, 0, (LPARAM)t); }
        ShowWindow(v->slCb, SW_HIDE);
        v->prbCb = V3Ctl(v, L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP, 0, V3_PROBES);
        SendMessageW(v->prbCb, CB_ADDSTRING, 0, (LPARAM)L"Light probes: off");
        for (int k = 0; k < 8; k++) {
            static const wchar_t *what[8] = { L" (light A: bounced daylight)", L" (light A: direction)", L" (light A: direction)", L" (light A: direction)",
                                              L" (light B: nearby lights)", L" (light B: direction)", L" (light B: direction)", L" (light B: direction)" };
            wchar_t t[96]; swprintf(t, 96, L"Light probes: values %d-%d as colour%ls", k * 3 + 1, k * 3 + 3, what[k]); SendMessageW(v->prbCb, CB_ADDSTRING, 0, (LPARAM)t);
        }
        for (int k = 1; k <= 32; k++) {
            wchar_t t[96]; static const wchar_t *rgb[3] = { L"R", L"G", L"B" };
            if (k <= 24) swprintf(t, 96, L"Light probes: value %d (light %hs %ls %ls)", k, k <= 12 ? "A" : "B", ((k - 1) % 12) < 3 ? L"average" : L"direction", rgb[(k - 1) % 3]);
            else if (k == 29) swprintf(t, 96, L"Light probes: value 29 (fade sun / moon: shade or lamps, high = fade)");
            else if (k == 30) swprintf(t, 96, L"Light probes: value 30 (fade changes: up / down)");
            else if (k >= 31) swprintf(t, 96, L"Light probes: value %d (fade changes: sideways %d)", k, k - 30);
            else if (k == 25) swprintf(t, 96, L"Light probes: value 25 (open sky: how much)");
            else if (k == 26) swprintf(t, 96, L"Light probes: value 26 (open sky: how much overhead)");
            else if (k == 27) swprintf(t, 96, L"Light probes: value 27 (open sky: to the south + / north -)");
            else swprintf(t, 96, L"Light probes: value 28 (open sky: to the east + / west -)");
            SendMessageW(v->prbCb, CB_ADDSTRING, 0, (LPARAM)t);
        }
        SendMessageW(v->prbCb, CB_SETCURSEL, 0, 0); SendMessageW(v->prbCb, CB_SETMINVISIBLE, 25, 0);
        ShowWindow(v->prbCb, SW_HIDE);
        v->sndCb = V3Ctl(v, L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP, 0, V3_SOUNDS);
        SendMessageW(v->sndCb, CB_ADDSTRING, 0, (LPARAM)L"Sound probes: off");
        for (int k = 1; k <= 32; k++) { wchar_t t[96]; swprintf(t, 96, L"Sound probes: %hs", V3SoundName(k)); SendMessageW(v->sndCb, CB_ADDSTRING, 0, (LPARAM)t); }
        SendMessageW(v->sndCb, CB_SETCURSEL, 0, 0); SendMessageW(v->sndCb, CB_SETMINVISIBLE, 25, 0);
        ShowWindow(v->sndCb, SW_HIDE);
        SendMessageW(v->colCb, CB_SETMINVISIBLE, 25, 0); SendMessageW(v->colCb, CB_SETDROPPEDWIDTH, V3S(v, 700), 0); ShowWindow(v->colCb, SW_HIDE);
        for (int m = 0; m < 256; m++) { v->lookTint[m][0] = v->lookTint[m][1] = v->lookTint[m][2] = 1; }
        for (int m = 0; m < VOX_MAXMAT; m++) v->patTex[m] = -1;
        {   static const wchar_t *sp[] = { L"0.25\x00D7 (15 fps)", L"0.5\x00D7 (30 fps)", L"1\x00D7 (60 fps)", L"2\x00D7 (120 fps)" };
            for (int k = 0; k < 4; k++) SendMessageW(v->speedCb, CB_ADDSTRING, 0, (LPARAM)sp[k]);
            SendMessageW(v->speedCb, CB_SETCURSEL, 2, 0); v->fps = 60; }
        ShowWindow(v->speedCb, SW_HIDE);
        ShowWindow(v->animCb, SW_HIDE); ShowWindow(v->play, SW_HIDE); ShowWindow(v->frame, SW_HIDE); ShowWindow(v->animFileCb, SW_HIDE);
        v->reset = V3Ctl(v, L"BUTTON", L"Reset", BS_PUSHBUTTON | WS_TABSTOP, 0, V3_RESET);
        v->topb = V3Ctl(v, L"BUTTON", L"Top", BS_PUSHBUTTON | WS_TABSTOP, 0, V3_TOPVIEW);
        v->saveb = V3Ctl(v, L"BUTTON", L"Save", BS_PUSHBUTTON | WS_TABSTOP, 0, V3_SAVEVIEW);
        v->exportb = V3Ctl(v, L"BUTTON", L"Export 3D file (GLB, OBJ, PLY or STL)...", BS_PUSHBUTTON | WS_TABSTOP, 0, V3_EXPORT);
        v->pngb = V3Ctl(v, L"BUTTON", L"PNG (view)", BS_PUSHBUTTON | WS_TABSTOP, 0, V3_PNG);
        v->pngAllb = V3Ctl(v, L"BUTTON", L"PNG (all)", BS_PUSHBUTTON | WS_TABSTOP, 0, V3_PNGALL);
        v->hmapb = V3Ctl(v, L"BUTTON", L"Height map", BS_PUSHBUTTON | WS_TABSTOP, 0, V3_HMAP);
        v->matlbl = V3Ctl(v, L"STATIC", L"Materials (untick to hide):", SS_LEFT, 0, V3_MATLBL);
        v->sortCb = V3Ctl(v, L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_TABSTOP, 0, V3_SORT);
        {   static const wchar_t *so[] = { L"Biggest first", L"Name A\x2013Z", L"Number", L"By model (body, head, ties)", L"Shown first" };
            for (int k = 0; k < 5; k++) SendMessageW(v->sortCb, CB_ADDSTRING, 0, (LPARAM)so[k]);
            v->sortMode = 1; v->sortDesc = 0; SendMessageW(v->sortCb, CB_SETCURSEL, 1, 0); }   // (Name A-Z at first: user 00:59; was Biggest first)
        v->findEd = V3Ctl(v, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, V3_FIND);
        SendMessageW(v->findEd, EM_SETCUEBANNER, TRUE, (LPARAM)L"Find a part...");
        v->list  = V3Ctl(v, WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP, WS_EX_CLIENTEDGE, V3_LIST);
        ListView_SetExtendedListViewStyle(v->list, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);   // (tooltips: our own, below)
        SetPropW(v->list, L"ns2digOwnCol0", (HANDLE)1);
        {   HWND tt = ListView_GetToolTips(v->list);           // tooltips: after 1.2 s of the mouse resting on an entry
            if (tt) { SendMessageW(tt, TTM_SETDELAYTIME, TTDT_INITIAL, 1200); SendMessageW(tt, TTM_SETDELAYTIME, TTDT_RESHOW, 1200); SendMessageW(tt, TTM_SETDELAYTIME, TTDT_AUTOPOP, 30000); }
            SetWindowSubclass(v->list, V3ListSub, 31, (DWORD_PTR)v); }   // (the first column opens groups: the skin's row click leaves it alone)
        {   // the entries' tooltips (the game's names, what an entry draws...) over the whole row - the list's own info tips only
            // came over the # column: one tool covering the list, its text set for the row under the pointer (V3ListSub)
            v->rowTip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0, v->wnd, NULL, GetModuleHandleW(NULL), NULL);
            v->rowTipItem = -2;
            if (v->rowTip) {
                TOOLINFOW ti; ZeroMemory(&ti, sizeof ti); ti.cbSize = TTTOOLINFOW_V2_SIZE; ti.uFlags = TTF_SUBCLASS; ti.hwnd = v->list; ti.uId = 1;
                ti.rect.right = 32000; ti.rect.bottom = 32000; ti.lpszText = (LPWSTR)L"";
                SendMessageW(v->rowTip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
                SendMessageW(v->rowTip, TTM_SETMAXTIPWIDTH, 0, V3S(v, 520));               // (several lines)
                SendMessageW(v->rowTip, TTM_SETDELAYTIME, TTDT_INITIAL, 1200); SendMessageW(v->rowTip, TTM_SETDELAYTIME, TTDT_RESHOW, 1200);
                SendMessageW(v->rowTip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 30000);
            }
        }
        { LVCOLUMNW c; ZeroMemory(&c, sizeof(c)); c.mask = LVCF_WIDTH | LVCF_TEXT; c.cx = 60; c.pszText = (LPWSTR)L"#";
          SendMessageW(v->list, LVM_INSERTCOLUMNW, 0, (LPARAM)&c);
          c.cx = 150; c.pszText = (LPWSTR)L"Material"; SendMessageW(v->list, LVM_INSERTCOLUMNW, 1, (LPARAM)&c);
          c.mask |= LVCF_FMT; c.fmt = LVCFMT_RIGHT; c.cx = 80; c.pszText = (LPWSTR)L"Voxels"; SendMessageW(v->list, LVM_INSERTCOLUMNW, 2, (LPARAM)&c); }
        v->all  = V3Ctl(v, L"BUTTON", L"Show all", BS_PUSHBUTTON | WS_TABSTOP, 0, V3_ALL);
        v->none = V3Ctl(v, L"BUTTON", L"Hide all", BS_PUSHBUTTON | WS_TABSTOP, 0, V3_NONE);
        // (.364) Smashin' Stats (DKB layer maps): a heading and a list - stat, its objects (click), cubic metres
        v->stLbl = V3Ctl(v, L"STATIC", L"Smashin' Stats:", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, V3_STLBL); ShowWindow(v->stLbl, SW_HIDE);
        v->stList = V3Ctl(v, WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER | WS_TABSTOP, WS_EX_CLIENTEDGE, V3_STLIST);
        ListView_SetExtendedListViewStyle(v->stList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        { LVCOLUMNW c; ZeroMemory(&c, sizeof(c)); c.mask = LVCF_WIDTH | LVCF_TEXT; c.cx = 120; c.pszText = (LPWSTR)L"Material";
          SendMessageW(v->stList, LVM_INSERTCOLUMNW, 0, (LPARAM)&c);
          c.cx = 120; c.pszText = (LPWSTR)L"Objects"; SendMessageW(v->stList, LVM_INSERTCOLUMNW, 1, (LPARAM)&c);
          c.mask |= LVCF_FMT; c.fmt = LVCFMT_RIGHT; c.cx = 80; c.pszText = (LPWSTR)L"m\x00B3"; SendMessageW(v->stList, LVM_INSERTCOLUMNW, 2, (LPARAM)&c); }
        ShowWindow(v->stList, SW_HIDE);
        v->help = V3Ctl(v, L"STATIC", L"", SS_LEFT, 0, V3_HELP);   // (kept hidden: the Controls window has the hints)
        v->ctlBtn = V3Ctl(v, L"BUTTON", L"Controls", BS_PUSHBUTTON | WS_TABSTOP, 0, V3_CTLBTN);
        v->coord = V3Ctl(v, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, V3_COORD);
        {   static const wchar_t *const ln[3] = { L"x", L"y", L"z" };       // walking: the warp boxes (shown while walking)
            for (int k = 0; k < 3; k++) {
                v->wEdL[k] = V3Ctl(v, L"STATIC", ln[k], SS_RIGHT | SS_NOPREFIX, 0, V3_WXL + k);
                v->wEd[k] = V3Ctl(v, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP | WS_BORDER, 0, V3_WX + k);
                SetWindowSubclass(v->wEd[k], V3WarpEdSub, 41, (DWORD_PTR)v);
                ShowWindow(v->wEdL[k], SW_HIDE); ShowWindow(v->wEd[k], SW_HIDE);
            }
        }
        v->arrowHot = -1; v->prbHot = -1; v->sndHot = -1;
        v->gl = CreateWindowExW(WS_EX_CLIENTEDGE, L"AlsarcVox3DGL", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                                0, 0, 10, 10, hwnd, NULL, GetModuleHandleW(NULL), NULL);
        V3InitGL(v);
        v->ldText = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS, 0, 0, 10, 10, hwnd, NULL, GetModuleHandleW(NULL), NULL);
        SendMessageW(v->ldText, WM_SETFONT, (WPARAM)v->font, TRUE);
        v->ldBar = CreateWindowExW(0, PROGRESS_CLASSW, L"", WS_CHILD | PBS_SMOOTH, 0, 0, 10, 10, hwnd, NULL, GetModuleHandleW(NULL), NULL);
        SendMessageW(v->ldBar, PBM_SETRANGE32, 0, 1000);
        V3UpdateCutLabel(v);
        V3Layout(v);
        swprintf(v->status, 256, L"Loading the part...");
        V3SetInfo(v, v->status);
        v->loading = 1;
        V3StartJob(v, 1);
        return 0;
    }
    case WM_SIZE: if (v) { V3Layout(v); InvalidateRect(v->gl, NULL, FALSE); } return 0;
    case WM_SETCURSOR:
        if (v && (HWND)wp == hwnd && LOWORD(lp) == HTCLIENT) {
            POINT pt; GetCursorPos(&pt); ScreenToClient(hwnd, &pt);
            RECT g; GetWindowRect(v->gl, &g); MapWindowPoints(NULL, hwnd, (POINT *)&g, 2);
            if (pt.x >= g.left - V3S(v, 10) && pt.x < g.left) { SetCursor(LoadCursor(NULL, IDC_SIZEWE)); return TRUE; }
        }
        break;
    case WM_LBUTTONDOWN:
        if (v) {
            RECT g; GetWindowRect(v->gl, &g); MapWindowPoints(NULL, hwnd, (POINT *)&g, 2);
            int x = (short)LOWORD(lp); if (x >= g.left - V3S(v, 10) && x < g.left) { v->splitDrag = 1; SetCapture(hwnd); return 0; }
        }
        break;
    case WM_MOUSEMOVE:
        if (v && v->splitDrag) {
            RECT rc; GetClientRect(hwnd, &rc);
            int x = (short)LOWORD(lp) - V3S(v, 8) - V3S(v, 4);         // (the panel starts at the margin; grabbed mid-gap)
            if (x < V3S(v, 240)) x = V3S(v, 240); if (x > rc.right - V3S(v, 200)) x = rc.right - V3S(v, 200);
            int w96 = MulDiv(x, 96, v->dpi); if (w96 != v->panelW96) { v->panelW96 = w96; V3Layout(v); UpdateWindow(hwnd); }
            return 0;
        }
        break;
    case WM_LBUTTONUP: if (v && v->splitDrag) { v->splitDrag = 0; ReleaseCapture(); InvalidateRect(v->gl, NULL, FALSE); return 0; } break;
    case WM_CAPTURECHANGED: if (v) v->splitDrag = 0; break;
    case WM_GETMINMAXINFO: if (v) { ((MINMAXINFO *)lp)->ptMinTrackSize.x = V3S(v, 700); ((MINMAXINFO *)lp)->ptMinTrackSize.y = V3S(v, 520); } return 0;
    case WM_CTLCOLORSTATIC: break;
    case WM_TIMER:
        if (wp == V3_TIMER_PROGRESS && v && v->thread) {
            V3BusyUpdate(v);
            if (!v->loading) {
                swprintf(v->status, 256, L"Building the surface... %ld%%", v->progress / 10);
                V3UpdateInfo(v);
            }
        } else if (wp == V3_TIMER_WALK && v) {
            if (v->walk) V3WalkStep(v); else KillTimer(hwnd, V3_TIMER_WALK);
        } else if (wp == V3_TIMER_CSIZE && v) {         // the size slider moved: resize once no build is running
            if (v->thread) return 0;                         // (the timer comes back)
            KillTimer(hwnd, V3_TIMER_CSIZE);
            if (v->ncinst && v->collWant >= 1 && v->collWant != V3CollS(v)) { v->collScale = v->collWant; V3CollApplyScale(v); V3CollTexts(v); V3RequestBuild(v); }
        } else if (wp == V3_TIMER_HMAP) {
            if (v->hm) { swprintf(v->status, 256, L"Saving the height map... %ld%%", v->hm->prog / 10); V3UpdateInfo(v); }
        } else if (wp == V3_TIMER_REBUILD) { KillTimer(hwnd, V3_TIMER_REBUILD); if (v->nAtt && V3UpdateTieNeck(v)) V3FillList(v); V3RequestBuild(v); }
        else if (wp == V3_TIMER_WATER && v) {      // moving ripples: redraw while water was on screen and the window is shown
            if (v->wRsp > 0 && v->wDrew && !v->thread && IsWindowVisible(hwnd) && !IsIconic(hwnd)) { v->wDrew = 0; InvalidateRect(v->gl, NULL, FALSE); }
        }
        else if (wp == V3_TIMER_FX && v->fxOn) { if (!(v->animSel > 0 && v->playing)) InvalidateRect(v->gl, NULL, FALSE); }
        else if (wp == V3_TIMER_ANIM && v->animSel > 0 && v->playing) {
            float f = v->animF0 + (GetTickCount() - v->animT0) * v->fps / 1000.0f;   // 1x = 60 frames a second (the game's rate)
            int len = v->anim.frames > 1 ? v->anim.frames - 1 : 1;
            if (f >= len) { if (v->anim.loop) f = fmodf(f, (float)len); else { f = (float)len; v->playing = 0; } }
            v->animFrame = f; V3ApplyPose(v); V3UpdateFrameLabel(v); InvalidateRect(v->gl, NULL, FALSE);
        }
        return 0;
    case WM_V3_HMAPDONE: {
        V3HmJob *j = (V3HmJob *)lp;
        if (v->hmThread) { WaitForSingleObject(v->hmThread, INFINITE); CloseHandle(v->hmThread); v->hmThread = NULL; }
        KillTimer(hwnd, V3_TIMER_HMAP); EnableWindow(v->hmapb, TRUE);
        if (j->ok && j->dkb) swprintf(v->status, 256, L"Saved the height map (%d \x00D7 %d, 16-bit, %.3g m a pixel) as %ls, with a .txt beside it", j->W, j->H, j->mpp, wcsrchr(j->out, L'\\') ? wcsrchr(j->out, L'\\') + 1 : j->out);
        else if (j->ok) swprintf(v->status, 256, j->withObj ? L"Saved the height map with everything shown (%d \x00D7 %d, 16-bit) as %ls, with *_objects.png and a .txt beside it" : L"Saved the height map (%d \x00D7 %d, 16-bit) as %ls, with a .txt beside it", j->G, j->G, wcsrchr(j->out, L'\\') ? wcsrchr(j->out, L'\\') + 1 : j->out);
        else if (j->err[0]) { swprintf(v->status, 256, L"The height map wasn't saved: %ls", j->err); MessageBoxW(hwnd, j->err, L"Height map", MB_ICONWARNING); }
        else swprintf(v->status, 256, L"The height map was stopped.");
        V3UpdateInfo(v);
        v->hm = NULL; free(j->ov); free(j->oi); free(j);
        return 0;
    }
    case WM_V3_LOADED:
        if (v->thread) { WaitForSingleObject(v->thread, INFINITE); CloseHandle(v->thread); v->thread = NULL; }
        v->loading = 0;
        if (v->reloadPending) {                            // the resolution changed while loading: this load stopped part-way -
            v->reloadPending = 0;                           // straight on to the new one (no mesh of the half-loaded world)
            V3ReloadWorld(v);
            return 0;
        }
        if (!lp) {
            KillTimer(hwnd, V3_TIMER_PROGRESS); V3BusyOff(v);
            swprintf(v->status, 256, L"Couldn't load this part:\r\n%hs", v->part.err);
            V3SetInfo(v, v->status);
            if (v->batch) { swprintf(g_v3b.why, 300, L"couldn't load: %hs", v->part.err); V3BatchFinish(v, 0); }
            return 0;
        }
        v->partOk = 1;
        if (v->terrTex || v->nmtex) V3UploadTextures(v);
        ShowWindow(v->ovlCb, V3IsTerrainGrid(v) && !v->part.terrGeneric && !v->walk ? SW_SHOW : SW_HIDE); SendMessageW(v->ovlCb, CB_SETCURSEL, v->ovlSel, 0);   // (Mario Kart World's layers only)
        if (V3IsDkbLayer(v)) {                                          // DKB layer maps: the scenario list, and the ticks kept over a reload (by name)
            SendMessageW(v->scnCb, CB_RESETCONTENT, 0, 0);
            for (int k = 0; k < v->scnN && k < 12; k++) { wchar_t t[120]; swprintf(t, 120, L"%hs", v->scnLbl[k]); SendMessageW(v->scnCb, CB_ADDSTRING, 0, (LPARAM)t); }
            int sc = _wtoi(v->geom + 9); if (sc < 1) sc = 1; if (sc > v->scnN) sc = v->scnN;
            SendMessageW(v->scnCb, CB_SETCURSEL, sc - 1, 0); ShowWindow(v->scnCb, v->scnN > 1 ? SW_SHOW : SW_HIDE);
            SendMessageW(v->slCb, CB_SETCURSEL, V3SublRow(v), 0); ShowWindow(v->slCb, SW_SHOW);
            V3StFill(v);                                              // (.364: Smashin' Stats)
            for (int k = 0; k < v->part.nmat && k < VOX_MAXMAT; k++) {
                v->hidden[k] = v->part.startHidden[k];
                for (int q = 0; q < v->nkeep; q++) if (!strcmp(v->keepName[q], v->part.matName[k])) { v->hidden[k] = v->keepHidden[q]; break; }
            }
            V3Layout(v);
        }
        ShowWindow(v->walkCb, !wcscmp(v->geom, L"terrainworld") || V3IsDkbLayer(v) || v->walk ? SW_SHOW : SW_HIDE);       // walking: from the whole world / a DKB layer
        SetWindowTextW(v->walkCb, V3IsDkbLayer(v) ? L"Walk the layer (first person: click the view, WASD, Esc)" : L"Walk the world (first person: click the view, WASD, Esc)");
        v->prbHot = -1; v->sndHot = -1; if (v->prbTip) { TOOLINFOW ti0; ZeroMemory(&ti0, sizeof ti0); ti0.cbSize = sizeof ti0; ti0.hwnd = v->gl; ti0.uId = 1; SendMessageW(v->prbTip, TTM_TRACKACTIVATE, FALSE, (LPARAM)&ti0); }
        free(v->snd); v->snd = v->sndLoad; v->nsnd = v->nsndLoad; v->sndOrient = v->sndOrientLoad; v->sndLoad = NULL; v->nsndLoad = 0;
        ShowWindow(v->sndCb, V3IsTerrainGrid(v) && v->nsnd ? SW_SHOW : SW_HIDE); SendMessageW(v->sndCb, CB_SETCURSEL, v->sndSel, 0); V3SoundRange(v);
        free(v->prb); v->prb = v->prbLoad; v->nprb = v->nprbLoad; v->nprbFine = v->nprbFineLoad; v->prbLoad = NULL; v->nprbLoad = 0; v->nprbFineLoad = 0; memcpy(v->prbFile, v->prbFileLoad, sizeof v->prbFile);
        ShowWindow(v->prbCb, V3IsTerrainGrid(v) && v->nprb ? SW_SHOW : SW_HIDE); SendMessageW(v->prbCb, CB_SETCURSEL, v->prbSel, 0); V3ProbeRange(v);
        ShowWindow(v->cslbl, v->ncinst ? SW_SHOW : SW_HIDE); ShowWindow(v->csl, v->ncinst ? SW_SHOW : SW_HIDE); V3CollSliderSync(v); V3Layout(v);
        v->hasWater = v->hasCliffs = v->hasLandmarks = 0;           // terrain: every kind of thing is its own entry in the list (no tick boxes)
        {   int tw = V3IsTerrainGrid(v); ShowWindow(v->wRipLbl, tw ? SW_SHOW : SW_HIDE); ShowWindow(v->wRipSl, tw ? SW_SHOW : SW_HIDE); V3WaterRipLabel(v);
            ShowWindow(v->wRspLbl, tw && g_wsh.state != -1 ? SW_SHOW : SW_HIDE); ShowWindow(v->wRspSl, tw && g_wsh.state != -1 ? SW_SHOW : SW_HIDE); V3WaterSpdLabel(v); }
        if (V3IsTerrainGrid(v)) {
            ShowWindow(v->clothCb, SW_HIDE); ShowWindow(v->hbCb, SW_HIDE); ShowWindow(v->lmCb, SW_HIDE); ShowWindow(v->propCb, SW_HIDE);
            int fresh = !v->nkeep && !v->nkg && !v->walk;     // just opened: the world view's own starting ticks
            for (int k = 0; k < v->part.nmat && k < VOX_MAXMAT; k++) {
                v->hidden[k] = v->part.startHidden[k];
                if (fresh || v->walk) {                            // the starting ticks (things not remembered by name / group):
                    char g[VOX_MATN]; V3MatCat(v, k, g);           //  world view: everything except Area; walking: also Marker only
                    const char *n = v->part.matName[k];            //  P-switches, ? panels, special coins (a saved view / point puts its own back)
                    v->hidden[k] = !strcmp(g, "Area") ? 1 : (v->walk && !strcmp(g, "Marker")) ? (unsigned char)(strcmp(n, "Marker: PSwitch") && strcmp(n, "Marker: HatenaPanel") && strcmp(n, "Marker: SpecialCoin")) : 0;
                    // Rainbow Road's things without a model (SystemObj_RainbowChangeSpace: huge boxes - the switch between the world
                    // and the course; seen as solid blue sheets and blocks around the track in .221): unticked at first, like Marker
                    if (!strncmp(n, "Stage: Rainbow Road: marker ", 28)) v->hidden[k] = 1;
                    if (!strncmp(n, "Island: ", 8)) v->hidden[k] = 1;       // the islands (under their entrances): unticked at first
                }
                for (int q = 0; q < v->nkeep; q++) if (!strcmp(v->keepName[q], v->part.matName[k])) { v->hidden[k] = v->keepHidden[q]; break; }   // as it was before reloading
                if (v->kgName) {                                   // a whole group ticked / unticked: everything in it follows (also things met before)
                    char g[VOX_MATN]; V3MatCat(v, k, g);
                    for (int q = 0; q < v->nkg; q++) if (!strcmp(v->kgName[q], g)) { if (v->kgState[q] == 1) v->hidden[k] = 0; else if (v->kgState[q] == 2) v->hidden[k] = 1; break; }
                }
            }
            V3Layout(v);
        }
        if (V3IsTerrainGrid(v) && v->ovlSel > 0 && v->ovlFresh) {    // a ground layer just chosen: just the ground and the sea / lakes
            for (int k = 0; k < v->part.nmat && k < VOX_MAXMAT; k++) {
                const char *n = v->part.matName[k];
                int lq = V3IsWaterMat(n) && !strchr(n, ':');          // (not the "Aurora: ..." pieces)
                v->hidden[k] = (unsigned char)!(v->part.terrMat[k] >= 0 || lq);
            }
        }
        v->ovlFresh = 0;
        if (v->part.isModel) { memcpy(v->hidden, v->part.startHidden, sizeof v->hidden); V3UploadTextures(v); v->showTex = 1; v->tieSel = -1; memset(v->tieWasShown, 0, sizeof v->tieWasShown); if (v->nAtt) V3UpdateTieNeck(v); }
        // the voxel material 0 ("Invalid") and the editor-only "Collision..." materials start hidden? keep all visible
        SendMessageW(v->lod, BM_SETCHECK, v->lodSel == 2 ? BST_CHECKED : BST_UNCHECKED, 0);
        { int has = !v->part.isTriMesh || V3IsTerrainGrid(v) || v->part.isModel || V3IsDkbLayer(v);     // a ready-made mesh: nothing to reduce, so no box
          int tg = V3IsTerrainGrid(v) || V3IsDkbLayer(v);                       // terrain / DKB layers: the resolution slider instead of the box
          ShowWindow(v->lod, has && !tg && !v->walk ? SW_SHOW : SW_HIDE); EnableWindow(v->lod, has);
          ShowWindow(v->resLbl, tg && !v->walk ? SW_SHOW : SW_HIDE); ShowWindow(v->resSl, tg && !v->walk ? SW_SHOW : SW_HIDE);
          SendMessageW(v->resSl, TBM_SETPOS, TRUE, V3ResPos(v)); V3ResLabel(v); V3Layout(v); }   // (walking: always full detail around you - no box; .237 showed it again after the load)    // (terrain grids reload with smaller tiles)
        V3FillList(v);
        if (v->part.isTriMesh) {                                    // columns: name / triangles
            LVCOLUMNW c; ZeroMemory(&c, sizeof(c)); c.mask = LVCF_TEXT;
            c.pszText = (LPWSTR)(v->part.isModel ? L"Part" : L"Material"); ListView_SetColumn(v->list, 1, &c);
            c.pszText = (LPWSTR)(V3IsDkbLayer(v) ? L"Voxels / items" : L"Triangles"); ListView_SetColumn(v->list, 2, &c);
        }
        if (v->part.isModel) {
            if (v->nCloth) { ShowWindow(v->clothCb, SW_SHOW); SendMessageW(v->clothCb, BM_SETCHECK, BST_CHECKED, 0); V3Layout(v); }
            if (v->nsim && v->hasSkeleton) { ShowWindow(v->simCb, SW_SHOW); V3Layout(v); }
            if (v->hb.ok && v->hasSkeleton) { ShowWindow(v->hbCb, SW_SHOW); V3Layout(v); }
            SetWindowTextW(v->matlbl, L"Parts (untick to hide):");
            SetWindowTextW(v->lod, L"Textures");                  // the half-resolution box becomes a textures switch
            EnableWindow(v->lod, v->texFound > 0); SendMessageW(v->lod, BM_SETCHECK, v->texFound ? BST_CHECKED : BST_UNCHECKED, 0);
            if (v->hasSkeleton) {
                ShowWindow(v->cut, SW_HIDE); ShowWindow(v->cutlbl, SW_HIDE);
                ShowWindow(v->animFileCb, SW_SHOW); ShowWindow(v->animCb, SW_SHOW); ShowWindow(v->play, SW_SHOW); ShowWindow(v->frame, SW_SHOW); ShowWindow(v->speedCb, SW_SHOW); ShowWindow(v->keepCb, SW_SHOW);
                V3FillAnimFiles(v); V3FillAnims(v);
                if (v->animSel <= 0) V3LoadEyeOpen(v);   // (.320: the bind pose's open eyelids from the file loaded with the model - user .319: Void's still shut)
                if (v->ncol) { V3ColourNames(v); V3FillColours(v); ShowWindow(v->colCb, SW_SHOW); }
                if (v->faceRows) { V3FillFace(v); ShowWindow(v->faceCb, SW_SHOW); }
                if (v->nAtt) {
                    int head = 0, ties = 0; for (int a = 0; a < v->nAtt; a++) { if (strstr(v->att[a].name, "Tie")) ties++; else head++; }
                    SetWindowTextW(v->attachCb, head && ties ? L"Head and tie attached" : head ? L"Head attached" : L"Tie attached");
                    ShowWindow(v->attachCb, SW_SHOW); SendMessageW(v->attachCb, BM_SETCHECK, BST_CHECKED, 0);
                }
                V3Layout(v);
            }
        }
        if (v->part.err[0]) swprintf(v->status, 256, L"Warning: %hs", v->part.err);
        v->wLoadBuild = 1; V3RequestBuild(v); v->wLoadBuild = 0;
        V3UpdateInfo(v);
        return 0;
    case WM_V3_MESHED: {
        VoxMesh *m = (VoxMesh *)lp;
        if (v->thread) { WaitForSingleObject(v->thread, INFINITE); CloseHandle(v->thread); v->thread = NULL; }
        KillTimer(hwnd, V3_TIMER_PROGRESS);
        if (!v->reloadPending && !v->rebuildPending) { V3BusyOff(v); V3AreaLines(v); }   // (areas' ground lines: on the top of what's shown now)
        if (v->reloadPending) {
            v->reloadPending = 0;
            if (m) { VoxFreeMesh(m); free(m); }
            V3ReloadWorld(v);
            return 0;
        }
        if (v->rebuildPending) {
            v->rebuildPending = 0;
            if (m) { VoxFreeMesh(m); free(m); }
            V3RequestBuild(v);
            return 0;
        }
        if (m) {
            V3Upload(v, m);
            VoxFreeMesh(m); free(m);
            if (v->walk && v->wTileLoading) { V3WalkTileArrived(v); V3WalkPump(v); V3WalkInfo(v); }
            if (v->walk && V3IsDkbLayer(v)) {              // walking a DKB layer: its solid triangles again (ticks changed)
                struct V3Tile *T = &v->wTile[0]; V3ColFree(T);
                T->cb[0] = v->dkbFieldLo[0] - 100; T->cb[1] = v->dkbFieldLo[2] - 100; T->cb[2] = v->dkbFieldHi[0] + 100; T->cb[3] = v->dkbFieldHi[2] + 100;
                V3ColBuild(v, T); T->colOnly = T->cIdx != NULL; v->wOnGround = 0; V3WalkInfo(v);
            }
            else if (v->wStartPending && !v->walk) { v->wStartPending = 0; v->wTicksDone = 1; swprintf(v->status, 256, L""); V3WalkStart(v); }   // (the world built with the walk's ticks: go)   // walking: the mesh becomes a tile; on to the next
            if (v->animSel > 0) V3ApplyPose(v);
            swprintf(v->status, 256, v->useVbo ? L"" : L"(Using basic OpenGL - rotating may be slow.)");
        } else swprintf(v->status, 256, L"Building the surface failed (out of memory?) - try Low resolution.");
        V3UpdateInfo(v);
        InvalidateRect(v->gl, NULL, FALSE);
        if (m && v->restoreTxt) V3RestorePass(v);            // a saved view being put back
        if (v->batch && !v->batchDone) { if (m) { UpdateWindow(v->gl); PostMessageW(hwnd, WM_V3_BATCH, 0, 0); } else { swprintf(g_v3b.why, 300, L"the surface couldn't be built (out of memory?)"); V3BatchFinish(v, 0); } }   // (.337)
        return 0;
    }
    case WM_V3_EXPORTED: {
        V3Export *e = (V3Export *)lp;
        if (v->exportThread) { WaitForSingleObject(v->exportThread, INFINITE); CloseHandle(v->exportThread); v->exportThread = NULL; }
        v->exporting = 0;
        if (v->batch) { if (!e->ok) swprintf(g_v3b.why, 300, L"export: %ls", e->err); V3BatchFinish(v, e->ok); free(e); return 0; }   // (.337) batch: no message - on to the next
        EnableWindow(v->exportb, TRUE); EnableWindow(v->lod, !v->walk); EnableWindow(v->list, TRUE);
        EnableWindow(v->all, TRUE); EnableWindow(v->none, TRUE);
        if (e->ok) {
            wchar_t n[64]; V3Num(n, 64, (double)e->tris);
            swprintf(v->status, 256, L"Exported %ls triangles.", n);
            V3UpdateInfo(v);
            wchar_t m[2600], kinds[600] = L"";
            if (e->catTris[0] + e->catTris[1] + e->catTris[2] + e->catTris[3] + e->catTris[4] + e->catTris[5]) {
                static const wchar_t *kn[6] = { L"ground", L"water and lava", L"cliffs and ice", L"courses", L"scenery", L"other" };
                wcscpy(kinds, L"\n\nIncluded:");
                for (int k = 0; k < 6; k++) if (e->catTris[k]) { wchar_t q[64], line[120]; V3Num(q, 64, (double)e->catTris[k]); swprintf(line, 120, L"\n  %ls: %ls triangles", kn[k], q); wcscat(kinds, line); }
            }
            swprintf(m, 2600, L"Saved %ls triangles to:\n%ls%ls%ls\n\nShow it in Explorer?", n, e->path, kinds,
                     e->fmt == 1 ? L"\n(plus a .mtl file with the material colours)" :
                     e->fmt == 3 ? L"\n\nSizes are in game units (1 voxel = about 1 unit), so scale it down in your slicer." : L"");
            (void)0;
            if (MessageBoxW(hwnd, m, L"Export 3D file", MB_YESNO | MB_ICONINFORMATION) == IDYES) {
                wchar_t arg[2200]; swprintf(arg, 2200, L"/select,\"%ls\"", e->path);
                ShellExecuteW(hwnd, L"open", L"explorer.exe", arg, NULL, SW_SHOWNORMAL);
            }
        } else if (!v->cancel) {
            swprintf(v->status, 256, L"Export failed.");
            V3UpdateInfo(v);
            MessageBoxW(hwnd, e->err[0] ? e->err : L"Export failed.", L"Export 3D file", MB_ICONWARNING);
        }
        free(e);
        return 0;
    }
    case WM_HSCROLL:
        if ((HWND)lp == v->frame && v->animSel > 0) {
            v->playing = 0; v->animFrame = (float)SendMessageW(v->frame, TBM_GETPOS, 0, 0);
            V3ApplyPose(v); V3UpdateFrameLabel(v); InvalidateRect(v->gl, NULL, FALSE);
            return 0;
        }
        if ((HWND)lp == v->resSl) {                        // terrain: the resolution (loads again when let go)
            int pos = (int)SendMessageW(v->resSl, TBM_GETPOS, 0, 0); if (pos < 0) pos = 0; if (pos > 2) pos = 2;
            if (LOWORD(wp) == TB_THUMBTRACK) {                // (while dragging: the label only)
                int ol = v->lodSel, of = v->resFull; v->lodSel = pos ? 1 : 2; v->resFull = pos == 2; V3ResLabel(v); v->lodSel = ol; v->resFull = of;
                return 0;
            }
            if (pos != V3ResPos(v)) { v->lodSel = pos ? 1 : 2; v->resFull = pos == 2; V3ResLabel(v); if (V3IsTerrainGrid(v) || V3IsDkbLayer(v)) V3ReloadWorld(v); }
            SetFocus(v->gl);
            return 0;
        }
        if ((HWND)lp == v->wRipSl) {                       // terrain water: the ripple size (at once - the shader reads it every frame)
            int pos = (int)SendMessageW(v->wRipSl, TBM_GETPOS, 0, 0); if (pos < 2) pos = 2; if (pos > 40) pos = 40;
            v->wRip = pos * 10.0f; V3WaterRipLabel(v); InvalidateRect(v->gl, NULL, FALSE);
            if (LOWORD(wp) != TB_THUMBTRACK) SetFocus(v->gl);
            return 0;
        }
        if ((HWND)lp == v->wRspSl) {                       // terrain water: the ripples' speed (0 = still: no redrawing for it)
            int pos = (int)SendMessageW(v->wRspSl, TBM_GETPOS, 0, 0); if (pos < 0) pos = 0; if (pos > 20) pos = 20;
            v->wRsp = (float)pos; V3WaterSpdLabel(v); InvalidateRect(v->gl, NULL, FALSE);
            if (LOWORD(wp) != TB_THUMBTRACK) SetFocus(v->gl);
            return 0;
        }
        if ((HWND)lp == v->wSpdSl) {                       // walking: the speed
            V3WalkSetSpeed(v, (float)SendMessageW(v->wSpdSl, TBM_GETPOS, 0, 0)); return 0;
        }
        if ((HWND)lp == v->wJmpSl) {                       // walking: the jump's height
            int pos = (int)SendMessageW(v->wJmpSl, TBM_GETPOS, 0, 0); if (pos < 0) pos = 0; if (pos > 19) pos = 19;
            V3WalkSetJump(v, (pos + 1) * 0.25f); return 0;
        }
        if ((HWND)lp == v->wHgtSl) {                       // walking: the player's height (at once)
            int pos = (int)SendMessageW(v->wHgtSl, TBM_GETPOS, 0, 0); if (pos < 0) pos = 0; if (pos > 18) pos = 18;
            V3WalkSetHeight(v, 1 + pos * 0.5f); V3WalkInfo(v); InvalidateRect(v->gl, NULL, FALSE); return 0;
        }
        if ((HWND)lp == v->wDetSl) {                       // walking: the full-detail square's size (applied when the slider stops)
            int pos = (int)SendMessageW(v->wDetSl, TBM_GETPOS, 0, 0); if (pos < 0) pos = 0; if (pos > V3_NWALKDET - 1) pos = V3_NWALKDET - 1;
            int old = v->wDet; v->wDet = pos; V3WalkDetLabel(v);
            if (LOWORD(wp) != TB_THUMBTRACK && pos != old && v->walk) {      // another tile size: all tiles again
                V3WalkTilesFree(v); if (v->haveMesh) V3FreeGLMesh(v);
                if (v->thread) { v->cancel = 1; v->reloadPending = 0; v->wTileLoading = 0; } else V3WalkPump(v);
            }
            if (LOWORD(wp) == TB_THUMBTRACK) v->wDet = old;
            SetFocus(v->gl);
            return 0;
        }
        if ((HWND)lp == v->csl) {                          // the collectibles' size: the label follows at once, the view
            float s = V3CollFromPos((int)SendMessageW(v->csl, TBM_GETPOS, 0, 0));   // a moment after the slider stops
            V3CollLabel(v, s); v->collWant = s; v->collUser = 1;
            SetTimer(hwnd, V3_TIMER_CSIZE, LOWORD(wp) == TB_THUMBTRACK ? 250 : 60, NULL);
            return 0;
        }
        if ((HWND)lp == v->cut) {
            v->cutPos = (int)SendMessageW(v->cut, TBM_GETPOS, 0, 0);
            V3UpdateCutLabel(v);
            InvalidateRect(v->gl, NULL, FALSE);
        }
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case V3_LOD:
            if (v->part.isModel) { v->showTex = SendMessageW(v->lod, BM_GETCHECK, 0, 0) == BST_CHECKED; InvalidateRect(v->gl, NULL, FALSE); break; }
            v->lodSel = SendMessageW(v->lod, BM_GETCHECK, 0, 0) == BST_CHECKED ? 2 : 1;
            if (V3IsTerrainGrid(v) || V3IsDkbLayer(v)) { V3ReloadWorld(v); break; }    // other tiles: load again (DKB layers: the fields meshed again)
            V3RequestBuild(v); V3UpdateInfo(v);
            break;
        case V3_RESET: V3ResetView(v); InvalidateRect(v->gl, NULL, FALSE); SetFocus(v->gl); break;
        case V3_CTLBTN: V3ShowControls(v); break;
        case V3_SAVEVIEW:
            if (v->walk) {                                     // walking: the save point
                if (V3WalkSave(v)) swprintf(v->status, 256, L"Save point saved: Walk the world starts here next time.");
                else swprintf(v->status, 256, L"The save point couldn't be saved (the saved_views folder beside ns2dig.exe couldn't be written).");
                V3UpdateInfo(v); SetFocus(v->gl); break;
            }
            if (!v->partOk || !v->haveMesh) break;
            if (V3SaveView(v)) { swprintf(v->status, 256, L"View saved: it opens like this next time."); free(v->restoreTxt); v->restoreTxt = NULL; }
            else swprintf(v->status, 256, L"The view couldn't be saved (the saved_views folder beside ns2dig.exe couldn't be written).");
            V3UpdateInfo(v); SetFocus(v->gl); break;
        case V3_TOPVIEW: if (v->haveMesh) { V3TopView(v); InvalidateRect(v->gl, NULL, FALSE); } SetFocus(v->gl); break;
        case V3_PNG: V3SavePng(v); break;
        case V3_PNGALL: V3SavePngAll(v); break;
        case V3_HMAP: V3HeightMapExport(v); break;
        case V3_WALK:
            if (SendMessageW(v->walkCb, BM_GETCHECK, 0, 0) == BST_CHECKED) V3WalkStart(v); else V3WalkStop(v);
            break;
        case V3_WCOLL: V3WalkSetColl(v, SendMessageW(v->collCb, BM_GETCHECK, 0, 0) == BST_CHECKED); SetFocus(v->gl); break;
        case V3_PROPS: {                                 // loaded only when wanted (thousands of small objects): reload the area
            int on = SendMessageW(v->propCb, BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (on != v->propsOn) { v->propsOn = on; V3ReloadWorld(v); }
            break;
        }
        case V3_LANDMARKS:
            if (v->hasLandmarks) {
                int on = SendMessageW(v->lmCb, BM_GETCHECK, 0, 0) == BST_CHECKED; v->landmarksOff = !on;
                for (int m = 0; m < v->part.nmat && m < VOX_MAXMAT; m++) if (!strncmp(v->part.matName[m], "Landmark:", 9)) v->hidden[m] = (unsigned char)!on;
                V3FillList(v); V3RequestBuild(v);
            }
            break;
        case V3_HELPER:
            if (v->hasCliffs) {                     // terrain: cliffs and ice on / off
                int on = SendMessageW(v->hbCb, BM_GETCHECK, 0, 0) == BST_CHECKED; v->cliffsOff = !on;
                for (int m = 0; m < v->part.nmat && m < VOX_MAXMAT; m++) if (V3IsCliffMat(v->part.matName[m])) v->hidden[m] = (unsigned char)(!on || v->part.startHidden[m]);
                V3FillList(v); V3RequestBuild(v); break;
            }
            V3ApplyPose(v); InvalidateRect(v->gl, NULL, FALSE); break;
        case V3_CLOTHSIM: v->simReset = 1; V3ApplyPose(v); InvalidateRect(v->gl, NULL, FALSE); break;
        case V3_CLOTH: if (v->hasWater) {               // terrain: water and lava on / off
            int on = SendMessageW(v->clothCb, BM_GETCHECK, 0, 0) == BST_CHECKED; v->waterOff = !on;
            for (int m = 0; m < v->part.nmat && m < VOX_MAXMAT; m++) if (V3IsWaterMat(v->part.matName[m])) v->hidden[m] = (unsigned char)(!on || v->part.startHidden[m]);
            V3FillList(v); V3RequestBuild(v);
            break;
        } else {
            // all the cloth overlay parts on or off (on: as they started - the Bananza forms' shapes stay off)
            int on = SendMessageW(v->clothCb, BM_GETCHECK, 0, 0) == BST_CHECKED;
            for (int m = 0; m < v->part.nmat; m++)
                if (strstr(v->part.matName[m], "Cloth ") || strstr(v->part.matName[m], "Collision ")) v->hidden[m] = (unsigned char)(on ? v->part.startHidden[m] : 1);
            V3FillList(v); V3RequestBuild(v);
            break;
        }
        case V3_ATTACH: {
            // show/hide the attached models: on = the default head and tie (other ties stay as ticked in the list)
            int on = SendMessageW(v->attachCb, BM_GETCHECK, 0, 0) == BST_CHECKED; v->attOn = on;
            for (int a = 0; a < v->nAtt; a++)
                for (int m = v->att[a].partLo; m < v->att[a].partHi; m++)
                    v->hidden[m] = (unsigned char)(!on ? 1 : v->att[a].defShown ? v->part.startHidden[m] : v->hidden[m]);
            V3UpdateTieNeck(v); V3FillList(v); V3RequestBuild(v);
            break;
        }
        case V3_ANIMFILE: if (HIWORD(wp) == CBN_SELCHANGE) V3PickAnimFile(v, (int)SendMessageW(v->animFileCb, CB_GETCURSEL, 0, 0)); break;
        case V3_SORT: if (HIWORD(wp) == CBN_SELCHANGE) { v->sortMode = (int)SendMessageW(v->sortCb, CB_GETCURSEL, 0, 0); v->sortDesc = 0; V3FillList(v); } break;
        case V3_FIND: if (HIWORD(wp) == EN_CHANGE) V3FillList(v); break;
        case V3_KEEP: V3ApplyPose(v); InvalidateRect(v->gl, NULL, FALSE); break;
        case V3_SPEED: if (HIWORD(wp) == CBN_SELCHANGE) {
            static const float fp[] = { 15, 30, 60, 120 };
            int k = (int)SendMessageW(v->speedCb, CB_GETCURSEL, 0, 0);
            v->animF0 = v->animFrame; v->animT0 = GetTickCount();     // keep the current frame
            v->fps = k >= 0 && k < 4 ? fp[k] : 60;
        } break;
        case V3_COLOUR: if (HIWORD(wp) == CBN_SELCHANGE) V3PickColour(v, (int)SendMessageW(v->colCb, CB_GETCURSEL, 0, 0)); break;
        case V3_FACE: if (HIWORD(wp) == CBN_SELCHANGE) {
            int k = (int)SendMessageW(v->faceCb, CB_GETCURSEL, 0, 0); v->faceSel = k - 1;
            V3ApplyPose(v); InvalidateRect(v->gl, NULL, FALSE);
        } break;
        case V3_SUBL:
            if (HIWORD(wp) == CBN_SELCHANGE) { V3SublPick(v, (int)SendMessageW(v->slCb, CB_GETCURSEL, 0, 0)); SetFocus(v->gl); }
            break;
        case V3_SCN:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(v->scnCb, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel + 1 != _wtoi(v->geom + 9)) { swprintf(v->geom, 2048, L"dkblayer:%d", sel + 1); V3ReloadWorld(v); }
                SetFocus(v->gl);
            }
            break;
        case V3_OVERLAY:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(v->ovlCb, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < VOV_COUNT && sel != v->ovlSel) { v->dropKeep = sel == 0 && v->ovlSel > 0; v->ovlSel = sel; v->ovlFresh = sel > 0; V3ReloadWorld(v); }   // (same view: the camera isn't moved)
            }
            break;
        case V3_SOUNDS:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(v->sndCb, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel <= 32) { v->sndSel = sel; V3SoundRange(v); V3UpdateInfo(v); InvalidateRect(v->gl, NULL, FALSE); }
                SetFocus(v->gl);
            }
            break;
        case V3_PROBES:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(v->prbCb, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel <= 40) { v->prbSel = sel; V3ProbeRange(v); V3UpdateInfo(v); InvalidateRect(v->gl, NULL, FALSE); }
                SetFocus(v->gl);
            }
            break;
        case V3_ANIM: if (HIWORD(wp) == CBN_SELCHANGE) V3SelectAnim(v, (int)SendMessageW(v->animCb, CB_GETCURSEL, 0, 0)); break;
        case V3_PLAY:
            if (v->animSel > 0) {
                v->playing = !v->playing;
                if (v->playing) {
                    if (!v->anim.loop && v->animFrame >= v->anim.frames - 1) v->animFrame = 0;
                    v->animT0 = GetTickCount(); v->animF0 = v->animFrame; SetTimer(hwnd, V3_TIMER_ANIM, 16, NULL);
                }
                V3UpdateFrameLabel(v);
            }
            break;
        case V3_EXPORT: V3StartExport(v); break;
        case V3_ALL: V3SetAll(v, 1); break;
        case V3_NONE: V3SetAll(v, 0); break;
        }
        return 0;
    case WM_NOTIFY: {
        NMHDR *nh = (NMHDR *)lp;
        if (nh->hwndFrom == v->list && nh->code == NM_CUSTOMDRAW) return V3ListDraw(v, lp);
        if (nh->hwndFrom == v->stList && (nh->code == NM_CLICK || nh->code == NM_RETURN)) {   // (.364: a Smashin' Stats row: its objects)
            int it = nh->code == NM_CLICK ? ((NMITEMACTIVATE *)lp)->iItem : ListView_GetNextItem(v->stList, -1, LVNI_SELECTED);
            V3StClick(v, it); return 0; }
        if (nh->hwndFrom == v->stList && nh->code == NM_RCLICK && !v->loading) {   // (.365) right-click: List as text
            HMENU mn = CreatePopupMenu(); if (mn) { AppendMenuW(mn, MF_STRING, 1, L"List as text"); POINT pt; GetCursorPos(&pt);
                int pick = (int)TrackPopupMenu(mn, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, v->wnd, NULL); DestroyMenu(mn);
                if (pick == 1) V3StText(v); }
            return 0; }
        if (nh->hwndFrom == v->list && nh->code == LVN_GETINFOTIPW) {
            NMLVGETINFOTIPW *gt = (NMLVGETINFOTIPW *)lp;
            if (gt->pszText && gt->cchTextMax > 1) V3EntryTip(v, gt->iItem, gt->pszText, gt->cchTextMax);
            SendMessageW(ListView_GetToolTips(v->list), TTM_SETMAXTIPWIDTH, 0, V3S(v, 520));   // (several lines)
            return 0;
        }
        if (nh->hwndFrom == v->list && nh->code == LVN_COLUMNCLICK) {      // # / name / triangles headers sort; again = reverse
            int col = ((NMLISTVIEW *)lp)->iSubItem, mode = col == 0 ? 2 : col == 1 ? 1 : 0;
            if (v->sortMode == mode) v->sortDesc = !v->sortDesc; else { v->sortMode = mode; v->sortDesc = 0; }
            SendMessageW(v->sortCb, CB_SETCURSEL, mode, 0); V3FillList(v);
            return 0;
        }
        if (nh->hwndFrom == v->list && nh->code == LVN_ITEMCHANGED && !v->fillingList) {
            NMLISTVIEW *nl = (NMLISTVIEW *)lp;
            if ((nl->uChanged & LVIF_STATE) && ((nl->uNewState ^ nl->uOldState) & LVIS_STATEIMAGEMASK) && nl->iItem >= 0 && nl->iItem < v->nlist) {
                V3ListTicked(v, nl->iItem, (int)((nl->uOldState & LVIS_STATEIMAGEMASK) >> 12), (int)((nl->uNewState & LVIS_STATEIMAGEMASK) >> 12));
                SetTimer(hwnd, V3_TIMER_REBUILD, 350, NULL);   // wait a moment in case more boxes are clicked
            }
        }
        if (nh->hwndFrom == v->list && nh->code == NM_RCLICK && !v->loading) {   // right-click an entry: what it draws, as a list
            LVHITTESTINFO ht = { 0 }; GetCursorPos(&ht.pt); POINT sp = ht.pt; ScreenToClient(v->list, &ht.pt);
            int row = ListView_SubItemHitTest(v->list, &ht);
            if (row >= 0 && row < v->nlist) {
                int lm = v->listMat[row], ids[VOX_MAXMAT], nid = 0;     // the area entries it covers (a group row: all of them)
                if (lm >= 0) { if (!strncmp(v->part.matName[lm], "Area:", 5)) ids[nid++] = lm; }
                else { int g = -1 - lm; for (int q = 0; q < v->grpN[g]; q++) { int id = v->grpIds[v->grpStart[g] + q]; if (!strncmp(v->part.matName[id], "Area:", 5)) ids[nid++] = id; } }
                {
                    int cur = nid ? V3AreaModeOfMat(v, ids[0]) : 0;
                    HMENU m = CreatePopupMenu();
                    AppendMenuW(m, MF_STRING, 1, lm >= 0 ? L"List what this entry draws (game names, can be copied)..." : L"List what this category draws (every entry, game names, can be copied)...");
                    if (!v->walk) AppendMenuW(m, MF_STRING, 4, lm >= 0 ? L"Zoom to this entry" : L"Zoom to this category");
                    if (nid) {
                        AppendMenuW(m, MF_STRING, 2, cur == 1 ? L"Draw translucent" : L"Draw solid");
                        AppendMenuW(m, MF_STRING | (cur == 2 ? MF_CHECKED : 0), 3, L"Only lines where it meets the ground");
                    }
                    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, sp.x, sp.y, 0, hwnd, NULL); DestroyMenu(m);
                    if (cmd == 1) V3EntryList(v, row);
                    else if (cmd == 4) V3ZoomToEntry(v, row);
                    else if (cmd == 2 || cmd == 3) {
                        int nm = cmd == 2 ? (cur == 1 ? 0 : 1) : (cur == 2 ? 0 : 2);
                        for (int q = 0; q < nid; q++) V3AreaModeSet(v, v->part.matName[ids[q]], nm);
                        V3AreaLines(v);
                        if (v->walk) V3RequestBuild(v);         // (walking: the tiles again, with the new drawing)
                        InvalidateRect(v->gl, NULL, FALSE);
                    }
                }
            }
            return 0;
        }
        if (nh->hwndFrom == v->list && nh->code == NM_CLICK) {             // the first column: a group opens / closes, an entry ticks
            LVHITTESTINFO ht = { 0 }; ht.pt = ((NMITEMACTIVATE *)lp)->ptAction;
            int row = ListView_SubItemHitTest(v->list, &ht);
            if (row >= 0 && row < v->nlist && ht.iSubItem == 0 && !(ht.flags & LVHT_ONITEMSTATEICON)) {
                int lm = v->listMat[row];
                if (lm < 0) { int g = -1 - lm; V3SetExpanded(v, v->grpName[g], !V3IsExpanded(v, v->grpName[g])); V3FillList(v); }
                else ListView_SetCheckState(v->list, row, !ListView_GetCheckState(v->list, row));
            }
        }
        return 0;
    }
    case WM_CLOSE: if (v && !v->batch && !V3AskSaveOnClose(v)) return 0; DestroyWindow(hwnd); return 0;
    case WM_V3_BATCH:                                  // (.337) batch export: the model is built - save it as asked
        if (!v->batch || v->batchDone) return 0;
        if (v->thread || v->loading || v->rebuildPending || v->reloadPending) return 0;   // (another build coming: its WM_V3_MESHED asks again)
        if (!v->haveMesh) { swprintf(g_v3b.why, 300, L"nothing drawn%ls", v->rc ? L"" : L" - the 3D view couldn't start OpenGL (graphics resources used up?)"); V3BatchFinish(v, 0); return 0; }
        if (g_v3b.mode == 1) { V3StartExport(v); if (!v->exporting) { swprintf(g_v3b.why, 300, L"the export didn't start"); V3BatchFinish(v, 0); } }
        else if (g_v3b.mode == 2) { V3SavePng(v); V3BatchFinish(v, 0); }        // (each saves and finishes itself; these only catch the early returns)
        else { if (v->walk) { V3BatchFinish(v, 0); return 0; } V3SavePngAll(v); V3BatchFinish(v, 0); }
        return 0;
    case WM_DESTROY:
        if (v && v->batch && !v->batchDone) { v->batchDone = 1; if (g_v3b.notify) PostMessageW(g_v3b.notify, g_v3b.msg, 0, 0); }   // (closed by hand: on to the next)
        // stop the worker and timers now; free everything in WM_NCDESTROY, after the child controls are gone
        KillTimer(hwnd, V3_TIMER_PROGRESS); KillTimer(hwnd, V3_TIMER_REBUILD); KillTimer(hwnd, V3_TIMER_ANIM); KillTimer(hwnd, V3_TIMER_CSIZE); KillTimer(hwnd, V3_TIMER_WALK); if (v->wCap) { ClipCursor(NULL); ShowCursor(TRUE); v->wCap = 0; }
        if (v->hmThread) { v->hm->cancel = 1; WaitForSingleObject(v->hmThread, INFINITE); CloseHandle(v->hmThread); v->hmThread = NULL; KillTimer(hwnd, V3_TIMER_HMAP); free(v->hm->ov); free(v->hm->oi); free(v->hm); v->hm = NULL; }   // (a height map being saved: stopped, its file removed)
        V3WalkTilesFree(v); V3SnapFree(v, &v->wBack); free(v->wGrid); v->wGrid = NULL;
        if (v->thread) { v->cancel = 1; WaitForSingleObject(v->thread, INFINITE); CloseHandle(v->thread); v->thread = NULL; }   // (it stops soon: cancel checks; never free under it)
        if (v->exportThread) { v->cancel = 1; WaitForSingleObject(v->exportThread, 60000); CloseHandle(v->exportThread); v->exportThread = NULL; }
        // GL: the drawing area still exists at this point (children are destroyed after this message)
        if (v->rc) {
            wglMakeCurrent(v->dc, v->rc);
            if (v->useVbo && v->vbo[0]) { v->glDeleteBuffers_(2, v->vbo); v->vbo[0] = v->vbo[1] = 0; }
            for (int t = 0; t < v->ntex; t++) { if (v->tex[t].id) glDeleteTextures(1, &v->tex[t].id); free(v->tex[t].rgba); v->tex[t].rgba = NULL; v->tex[t].id = 0; }
            for (int i = 0; i < 16; i++) if (g_wshAll[i].rc == v->rc) memset(&g_wshAll[i], 0, sizeof g_wshAll[i]);   // (its water shader goes with it)
            if (g_wsh.rc == v->rc) memset(&g_wsh, 0, sizeof g_wsh);
            wglMakeCurrent(NULL, NULL); wglDeleteContext(v->rc); v->rc = NULL;
        }
        for (int t = 0; t < v->ntex; t++) { free(v->tex[t].rgba); v->tex[t].rgba = NULL; }   // (.340: also when OpenGL never started - they were kept then)
        v->haveMesh = 0;
        return 0;
    case WM_NCDESTROY: {
        MSG mm;   // meshes the worker posted but nobody picked up
        while (PeekMessageW(&mm, hwnd, WM_V3_MESHED, WM_V3_MESHED, PM_REMOVE)) { VoxMesh *m = (VoxMesh *)mm.lParam; if (m) { VoxFreeMesh(m); free(m); } }
        while (PeekMessageW(&mm, hwnd, WM_V3_EXPORTED, WM_V3_EXPORTED, PM_REMOVE)) free((void *)mm.lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        free(v->agl); free(v->aglMat); v->agl = NULL; v->aglMat = NULL;
        free(v->cpuVert); free(v->cpuIdx); free(v->runs);
        free(v->keepName); free(v->keepHidden); free(v->kgName); free(v->kgState); free(v->wPreKeepName); free(v->wPreKeepHid); free(v->wPreKgName); free(v->wPreKgState); free(v->allAct); free(v->names); free(v->restoreTxt); free(v->expName); free(v->actArc); free(v->miArc); free(v->genArc); free(v->wta); free(v->isl); free(v->cpt); free(v->actColl); free(v->cinst); free(v->corig); free(v->dkbTip); free(v->dkbNmPt); free(v->stkPx); if (v->stkWnd) DestroyWindow(v->stkWnd); free(v->stk); MsbtFree(&v->missMsg); for (int k = 0; k < VOX_MAXMAT; k++) free(v->pieceTxt[k]); free(v->prb); free(v->prbLoad); free(v->snd); free(v->sndLoad); free(v->meshSrc); free(v->animBuf); free(v->skinM); free(v->worldM); free(v->morphP); BfShapeAnimFree(&v->shAnim); BfVisAnimFree(&v->visAnim); BfMatAnimFree(&v->matAnim); BfSkelAnimFree(&v->eyeAnim); for (int a = 0; a < v->nAtt; a++) { BfShapeAnimFree(&v->att[a].sh); BfVisAnimFree(&v->att[a].vis); BfMatAnimFree(&v->att[a].mat); } free(v->posedP); free(v->posedN); free(v->facePose); free(v->faceSkin); free(v->faceP);
        BfSkelAnimFree(&v->anim); BfAnimFileFree(&v->anims); for (int c = 0; c < v->nsim; c++) ClothSimFree(&v->sim[c]); HbFree(&v->hb); free(v->patOn); free(v->patRGB); if (v->fxOn) BfColAnimFree(&v->fx); for (int k = 0; k < v->ncolF; k++) BfAnimFileFree(&v->colF[k]);
        for (int a = 0; a < v->nAtt; a++) BfSkelAnimFree(&v->att[a].anim);
        for (int i = 0; i < v->nAttFile; i++) BfAnimFileFree(&v->attFile[i]);
        // (the GL child's DC and the list's image list go away with those windows)
        free(v->mtexName); free(v->mtexTex); free(v->mtexBig); free(v->dkbSrc); free(v->dkbPreArc); free(v->dkbNatArc); free(v->dkbMv); free(v->matLab);   // (.339: these were left behind at close)
        VoxFreePart(&v->part);
        free(v);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// partDir: the part folder in the game dump (with Info.bin, vhead.bin, vbody.bin)
// geomJson: NULL for a terrain part; for a voxel object partDir is its .alsarc.zs in the dump and geomJson the
// extracted <name>.al__gen__VoxelGeometry.bgyml.json (grid size)
void Vox3DOpen(HWND owner, const wchar_t *partDir, const wchar_t *geomJson, const wchar_t *title, HFONT font, int dpi) {
    static int registered = 0;
    HINSTANCE inst = GetModuleHandleW(NULL);
    if (!registered) {
        WNDCLASSEXW wc; ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc); wc.lpfnWndProc = V3Proc; wc.hInstance = inst;
        wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); wc.lpszClassName = L"AlsarcVox3D";
        RegisterClassExW(&wc);
        WNDCLASSEXW gc; ZeroMemory(&gc, sizeof(gc));
        gc.cbSize = sizeof(gc); gc.style = CS_OWNDC | CS_DBLCLKS; gc.lpfnWndProc = V3GLProc; gc.hInstance = inst;
        gc.hCursor = LoadCursor(NULL, IDC_SIZEALL); gc.lpszClassName = L"AlsarcVox3DGL";
        RegisterClassExW(&gc);
        INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES };
        InitCommonControlsEx(&icc);
        registered = 1;
    }
    V3 *v = (V3 *)calloc(1, sizeof(V3));
    if (!v) return;
    v->font = font; v->dpi = dpi > 0 ? dpi : 96;
    swprintf(v->dir, 2048, L"%ls", partDir);
    swprintf(v->geom, 2048, L"%ls", geomJson ? geomJson : L"");
    v->lodSel = 2;                                  // "Low resolution" starts ticked: quicker to open
    v->restoreTxt = V3ReadSavedView(v);             // a saved view: put back once loaded (resolution and ground layer now)
    if (v->restoreTxt) {
        int lod, ovl; v->restoreLeft = 8;
        if (V3SavedInt(v->restoreTxt, "lod", &lod) && (lod == 1 || lod == 2)) v->lodSel = lod;   // (older saves: ticked = low, unticked = high)
        int res; if (V3SavedInt(v->restoreTxt, "res", &res) && res >= 0 && res <= 2) { v->lodSel = res ? 1 : 2; v->resFull = res == 2; }   // the resolution slider
        int pw, c0, c2;                                  // the panel and list column widths, before the window is laid out
        if (V3SavedInt(v->restoreTxt, "panel", &pw) && pw >= 200 && pw <= 2000) v->panelW96 = pw;
        if (V3SavedInt(v->restoreTxt, "col0", &c0) && c0 >= 20 && c0 <= 600) v->col0W96 = c0;
        if (V3SavedInt(v->restoreTxt, "col2", &c2) && c2 >= 20 && c2 <= 600) v->col2W96 = c2;
        if (V3IsTerrainGrid(v) && V3SavedInt(v->restoreTxt, "ovl", &ovl) && ovl >= 0 && ovl < VOV_COUNT) { v->ovlSel = ovl; v->ovlFromParent = 1; }
    }
    v->owner = owner;
    swprintf(v->title, 512, L"3D view - %ls", title);
    v->batch = g_v3b.on;                         // (.337) opened for a batch export: saves itself and closes
    if (v->batch) g_v3b.why[0] = 0;
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int w = MulDiv(1280, v->dpi, 96), h = MulDiv(820, v->dpi, 96);
    if (w > wa.right - wa.left) w = wa.right - wa.left;
    if (h > wa.bottom - wa.top) h = wa.bottom - wa.top;
    int x0 = wa.left + (wa.right - wa.left - w) / 2, y0 = wa.top + (wa.bottom - wa.top - h) / 2, maxed = 0;
    if (g_v3PlaceSet) {                             // opened from another view: its size, a little down and right
        RECT r = g_v3Place.rcNormalPosition; int off = MulDiv(30, v->dpi, 96);
        w = r.right - r.left; h = r.bottom - r.top; x0 = r.left + off; y0 = r.top + off;
        if (x0 + w > wa.right) x0 = wa.right - w; if (y0 + h > wa.bottom) y0 = wa.bottom - h;
        if (x0 < wa.left) x0 = wa.left; if (y0 < wa.top) y0 = wa.top;
        maxed = g_v3Place.showCmd == SW_SHOWMAXIMIZED || (g_v3Place.showCmd == SW_SHOWMINIMIZED && (g_v3Place.flags & WPF_RESTORETOMAXIMIZED));
    }
    HWND wnd = CreateWindowExW(0, L"AlsarcVox3D", v->title, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                               x0, y0, w, h, NULL, NULL, inst, v);
    (void)owner;
    if (wnd) UiSkinWindow(wnd);                 // the main window's dark look
    if (wnd) SendMessageW(v->info, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(0, V3S(v, 2)));   // (text lined up with the controls below)
    if (wnd && v->batch) g_v3b.opened++;
    if (wnd) { ShowWindow(wnd, maxed ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL); UpdateWindow(wnd); }
    else free(v);
}

/* ------------------------------------------------------------------ preview for the main window */
// a small shaded picture of a model / collision shape / cloth's model / terrain tile, drawn by a tiny software
// renderer (no OpenGL needed): seen from the front-left and a little above, lit from the top left, material
// colours, background transparent. kind: L"bfres", L"phive", L"terrain", L"cloth".
unsigned char *Vox3DThumbnail(const wchar_t *dumpFile, const wchar_t *kind, int boxW, int boxH, int *ow, int *oh, wchar_t *note, int noteN) {
    note[0] = 0;
    if (boxW < 8 || boxH < 8) return NULL;
    V3 *v = (V3 *)calloc(1, sizeof(V3)); if (!v) return NULL;
    swprintf(v->dir, 2048, L"%ls", dumpFile); swprintf(v->geom, 2048, L"%ls", kind);
    int ok = !wcscmp(kind, L"phive") ? VoxLoadPhive(&v->part, v->dir) : !wcscmp(kind, L"terrain") ? VoxLoadTerrain(&v->part, v->dir) : !wcscmp(kind, L"terrainworld") ? VoxLoadTerrainWorld(&v->part, v->dir, 256)
           : !wcscmp(kind, L"bfres") ? VoxLoadBfres(&v->part, v->dir) : !wcscmp(kind, L"cloth") ? V3LoadClothView(v) : 0;
    unsigned char *out = NULL;
    VoxMesh m; memset(&m, 0, sizeof m);
    if (ok && v->part.isTriMesh && v->part.nti && VoxBuildTriMesh(&v->part, &m, v->part.isModel ? v->part.startHidden : NULL) && m.ni) {
        int SS = 2, W = boxW * SS, H = boxH * SS;                 // drawn at twice the size, then shrunk (smooth edges)
        float *zb = (float *)malloc((size_t)W * H * sizeof(float));
        unsigned char *img = (unsigned char *)calloc((size_t)W * H, 4);
        float *sp = (float *)malloc(m.nv * 3 * sizeof(float));    // screen x, y, depth
        float *li = (float *)malloc(m.nv * sizeof(float));          // light per vertex
        if (zb && img && sp && li) {
            for (size_t i = 0; i < (size_t)W * H; i++) zb[i] = 1e30f;
            int terrain = !wcscmp(kind, L"terrain") || !wcscmp(kind, L"terrainworld");
            float yaw = terrain ? 0.6f : 0.65f, pitch = terrain ? 0.75f : 0.32f;     // terrain: looked at more from above
            float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), spp = sinf(pitch);
            // fit: the rotated bounding box's corners
            float lo[2] = { 1e30f, 1e30f }, hi[2] = { -1e30f, -1e30f };
            for (int c = 0; c < 8; c++) {
                float x = c & 1 ? m.bmax[0] : m.bmin[0], y = c & 2 ? m.bmax[1] : m.bmin[1], z = c & 4 ? m.bmax[2] : m.bmin[2];
                float rx = x * cy + z * sy, rz = -x * sy + z * cy, ry = y * cp - rz * spp;
                if (rx < lo[0]) lo[0] = rx; if (rx > hi[0]) hi[0] = rx; if (ry < lo[1]) lo[1] = ry; if (ry > hi[1]) hi[1] = ry;
            }
            float ext = (hi[0] - lo[0]) / W > (hi[1] - lo[1]) / H ? (hi[0] - lo[0]) / W : (hi[1] - lo[1]) / H;
            float sc = ext > 0 ? 0.92f / ext : 1, ox = W / 2.0f - (lo[0] + hi[0]) / 2 * sc, oy = H / 2.0f + (lo[1] + hi[1]) / 2 * sc;
            float L[3] = { -0.45f, 0.75f, 0.5f }; { float l = sqrtf(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]); L[0] /= l; L[1] /= l; L[2] /= l; }
            for (size_t i = 0; i < m.nv; i++) {
                float x = m.pos[i * 3], y = m.pos[i * 3 + 1], z = m.pos[i * 3 + 2];
                float rx = x * cy + z * sy, rz = -x * sy + z * cy, ry = y * cp - rz * spp, rd = y * spp + rz * cp;
                sp[i * 3] = ox + rx * sc; sp[i * 3 + 1] = oy - ry * sc; sp[i * 3 + 2] = -rd;
                float nx = m.nrm[i * 4] / 127.0f, ny = m.nrm[i * 4 + 1] / 127.0f, nz = m.nrm[i * 4 + 2] / 127.0f;
                float d = nx * L[0] + ny * L[1] + nz * L[2]; if (d < 0) d = -d * 0.35f;        // two-sided, back faces dimmer
                li[i] = 0.35f + 0.65f * d;
            }
            DWORD t0 = GetTickCount();
            for (size_t t = 0; t + 2 < m.ni; t += 3) {
                if ((t & 0xFFFF) == 0 && GetTickCount() - t0 > 8000) break;          // give up on enormous meshes
                uint32_t a = m.idx[t], b = m.idx[t + 1], c = m.idx[t + 2];
                float x0 = sp[a * 3], y0 = sp[a * 3 + 1], z0 = sp[a * 3 + 2], x1 = sp[b * 3], y1 = sp[b * 3 + 1], z1 = sp[b * 3 + 2], x2 = sp[c * 3], y2 = sp[c * 3 + 1], z2 = sp[c * 3 + 2];
                float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
                if (area == 0) continue;
                int minx = (int)floorf(fminf(x0, fminf(x1, x2))), maxx = (int)ceilf(fmaxf(x0, fmaxf(x1, x2)));
                int miny = (int)floorf(fminf(y0, fminf(y1, y2))), maxy = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
                if (minx < 0) minx = 0; if (miny < 0) miny = 0; if (maxx > W - 1) maxx = W - 1; if (maxy > H - 1) maxy = H - 1;
                if (minx > maxx || miny > maxy) continue;
                float ia = 1.0f / area;
                for (int py = miny; py <= maxy; py++) for (int px = minx; px <= maxx; px++) {
                    float fx = px + 0.5f, fy = py + 0.5f;
                    float w0 = ((x1 - fx) * (y2 - fy) - (x2 - fx) * (y1 - fy)) * ia, w1 = ((x2 - fx) * (y0 - fy) - (x0 - fx) * (y2 - fy)) * ia, w2 = 1 - w0 - w1;
                    if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                    float z = w0 * z0 + w1 * z1 + w2 * z2;
                    size_t k = (size_t)py * W + px;
                    if (z >= zb[k]) continue;
                    zb[k] = z;
                    float l = w0 * li[a] + w1 * li[b] + w2 * li[c];
                    const unsigned char *col = m.col + a * 4;
                    int r = (int)(col[0] * l), g = (int)(col[1] * l), bl = (int)(col[2] * l);
                    unsigned char *o = img + k * 4;
                    o[0] = (unsigned char)(bl > 255 ? 255 : bl); o[1] = (unsigned char)(g > 255 ? 255 : g); o[2] = (unsigned char)(r > 255 ? 255 : r); o[3] = 255;
                }
            }
            out = UiScaleToBox(img, W, H, boxW, boxH, ow, oh);
            size_t tris = m.ni / 3;
            if (tris >= 1000000) swprintf(note, noteN, L"%.1f million triangles", tris / 1e6);
            else swprintf(note, noteN, L"%zu triangles", tris);
        }
        free(zb); free(img); free(sp); free(li);
    }
    VoxFreeMesh(&m); VoxFreePart(&v->part); free(v);
    return out;
}
