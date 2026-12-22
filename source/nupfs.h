/* nupfs.h - read game files straight out of a .nup archive (NUP, the open container for decrypted
   Switch 1 / Switch 2 dumps: github.com/a55uka/nup, MIT spec v1.0-draft).

   A path that goes through a .nup file - C:\Games\Game.nup\updates\458752\romfs\Model\X.bfres.zs - is
   read from inside the archive. The archive looks like the folder layout its packer reads and its
   unpacker writes:
       Game.nup\base\...                    the base game (exefs, romfs)
       Game.nup\updates\<version>\...       each update (version in decimal, as in a dump: 458752)
       Game.nup\dlc\<title id>\<n>\...      each DLC (16 lowercase hex digits; n counts from 0)
   so everything that works on an unpacked dump works on the .nup unchanged.

   Include this after the Windows and C headers in each source file that reads game files: it routes
   the file calls below through nupfs.c, which passes every other path straight to Windows. */
#ifndef NUPFS_H
#define NUPFS_H
#include <windows.h>
#include <stdio.h>

DWORD  NupGetFileAttributesW(LPCWSTR path);
BOOL   NupGetFileAttributesExW(LPCWSTR path, GET_FILEEX_INFO_LEVELS lvl, LPVOID info);
HANDLE NupCreateFileW(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags, HANDLE tmpl);
HANDLE NupFindFirstFileW(LPCWSTR pattern, LPWIN32_FIND_DATAW fd);
HANDLE NupFindFirstFileExW(LPCWSTR pattern, FINDEX_INFO_LEVELS lvl, LPVOID fd, FINDEX_SEARCH_OPS op, LPVOID filter, DWORD flags);
BOOL   NupFindNextFileW(HANDLE h, LPWIN32_FIND_DATAW fd);
BOOL   NupFindClose(HANDLE h);
FILE  *NupWfopen(const wchar_t *path, const wchar_t *mode);
BOOL   NupCopyFileW(LPCWSTR src, LPCWSTR dst, BOOL failIfExists);
int    NupReadAt(const wchar_t *path, unsigned long long off, void *buf, unsigned long len, unsigned long long *size);   // (.385) a range, nothing unpacked
int    NupIsArchive(const wchar_t *path);     // 1 if the path is a .nup file this can read
int    NupInside(const wchar_t *path);
const wchar_t *NupWhy(void);                  // why the last .nup couldn't be read        // 1 if the path is a .nup or goes through one

#ifndef NUPFS_IMPL
#undef GetFileAttributes
#undef GetFileAttributesEx
#undef CreateFile
#undef FindFirstFile
#undef FindFirstFileEx
#undef FindNextFile
#undef CopyFile
#define GetFileAttributesW   NupGetFileAttributesW
#define GetFileAttributesExW NupGetFileAttributesExW
#define CreateFileW          NupCreateFileW
#define FindFirstFileW       NupFindFirstFileW
#define FindFirstFileExW     NupFindFirstFileExW
#define FindNextFileW        NupFindNextFileW
#define FindClose            NupFindClose
#define _wfopen              NupWfopen
#define CopyFileW            NupCopyFileW
#define GetFileAttributes    NupGetFileAttributesW
#define GetFileAttributesEx  NupGetFileAttributesExW
#define CreateFile           NupCreateFileW
#define FindFirstFile        NupFindFirstFileW
#define FindFirstFileEx      NupFindFirstFileExW
#define FindNextFile         NupFindNextFileW
#define CopyFile             NupCopyFileW
#endif
#endif
