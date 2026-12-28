/* Minimal address->symbol resolver using dbghelp.
 * usage: symtool.exe <image> <pdb> <addr> [addr...]  (addrs relative to image base) */
#include <windows.h>
#include <dbghelp.h>
#include <stdio.h>

int main(int argc, char **argv)
{
    if (argc < 4) { printf("usage: symtool image pdb addr...\n"); return 1; }
    HANDLE h = GetCurrentProcess();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
    if (!SymInitialize(h, NULL, TRUE)) { printf("SymInitialize failed\n"); return 1; }
    DWORD64 base = SymLoadModuleEx(h, NULL, argv[1], NULL, 0, 0, NULL, 0);
    if (!base) { printf("SymLoadModuleEx failed %lu\n", GetLastError()); return 1; }
    printf("base=%llX\n", (unsigned long long)base);
    /* try to load the pdb explicitly attached to the image dir */
    for (int i = 3; i < argc; ++i) {
        DWORD64 addr = base + strtoull(argv[i], NULL, 16);
        CHAR buf[sizeof(SYMBOL_INFO) + 256];
        SYMBOL_INFO *si = (SYMBOL_INFO *)buf;
        si->SizeOfStruct = sizeof(SYMBOL_INFO);
        si->MaxNameLen = 255;
        DWORD64 off = 0;
        if (SymFromAddr(h, addr, &off, si)) {
            IMAGEHLP_LINE64 line = {0};
            line.SizeOfStruct = sizeof(line);
            DWORD ldisp = 0;
            const char *fn = "", *fl = "";
            if (SymGetLineFromAddr64(h, addr, &ldisp, &line)) { fn = line.FileName; fl = ""; }
            printf("%s: %s +%lld  [%s:%lu]\n", argv[i], si->Name, (long long)off, fn ? fn : "", line.LineNumber);
        } else {
            printf("%s: <no symbol, err %lu>\n", argv[i], GetLastError());
        }
    }
    return 0;
}