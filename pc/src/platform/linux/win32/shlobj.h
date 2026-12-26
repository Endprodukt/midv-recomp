#pragma once
#include "windows.h"
#define BIF_RETURNONLYFSDIRS 1
#define BIF_NEWDIALOGSTYLE 0x40
#define BIF_NONEWFOLDERBUTTON 0x200
#define BFFM_INITIALIZED 1
#define BFFM_SETSELECTIONA 0x466
struct ITEMIDLIST; using PIDLIST_ABSOLUTE = ITEMIDLIST *;
struct BROWSEINFOA { HWND hwndOwner; LPSTR pszDisplayName; LPCSTR lpszTitle; UINT ulFlags; int (*lpfn)(HWND, UINT, LPARAM, LPARAM); LPARAM lParam; };
PIDLIST_ABSOLUTE SHBrowseForFolderA(BROWSEINFOA *bi);   // (lParam: the folder it opens in, as the launcher gives it)
BOOL SHGetPathFromIDListA(PIDLIST_ABSOLUTE id, LPSTR out);
