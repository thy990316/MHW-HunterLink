#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>

typedef void (*InitializeFn)(void);
int wmain(int argc,wchar_t **argv) {
    if(argc!=2)return 2;
    HMODULE dll=LoadLibraryW(argv[1]);
    if(!dll)return 3;
    InitializeFn initialize=(InitializeFn)GetProcAddress(dll,"Initialize");
    if(!initialize)return 4;
    // Stracker may call Initialize after DLL_PROCESS_ATTACH has already queued
    // startup. Both documented loading paths must remain safe and idempotent.
    initialize();
    Sleep(250);
    FreeLibrary(dll);
    return 0;
}
