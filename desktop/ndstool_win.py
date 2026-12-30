#!/usr/bin/env python3
"""Modification by regularfoot, 2026-12-30. Adapt the Windows ndstool 2.3.1 directory scan for Unicode parent paths.

The DS builder passes the relative, ASCII name "banks" and uses ASCII bank
filenames. MinGW's narrow opendir can lose directory entries if an ancestor
cannot be represented in the active code page. Use its wide traversal API.
"""
from pathlib import Path
import sys

def adapt(path):
    s=path.read_text(encoding="utf-8")
    if "FEZ DS Builder: wide" in s:
        return
    assert "DIR *dir = opendir(path);" in s and "while ((de = readdir(dir)))" in s
    s=s.replace("DIR *dir = opendir(path);",r"""// FEZ DS Builder: wide lookup for Unicode work directories.
    wchar_t search[MAXPATHLEN];
    if (mbstowcs(search, path, MAXPATHLEN) >= MAXPATHLEN) exit(1);
    _WDIR *dir = _wopendir(search);""")
    s=s.replace("struct dirent *de;", "struct _wdirent *wide;")
    s=s.replace("de->d_name", "entryName")
    s=s.replace("while ((de = readdir(dir)))\n\t{",r"""while ((wide = _wreaddir(dir)))
    {
        char entryName[MAXPATHLEN];
        if (wcstombs(entryName, wide->d_name, sizeof entryName) >= sizeof entryName) exit(1);""")
    assert "char entryName[" in s
    s=s.replace("closedir(dir);", "_wclosedir(dir);")
    path.write_text(s, encoding="utf-8")

if __name__=="__main__":
    adapt(Path(sys.argv[1]))
