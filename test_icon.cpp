#include <windows.h>
#include <iostream>
#include "resource.h"

// Check the compiled resources without loading the driver or opening a window.
int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 1;
    for (int i = 1; i < argc; ++i) {
        HMODULE module = LoadLibraryExW(argv[i], nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        if (!module) return 1;
        auto id = MAKEINTRESOURCEW(IDI_SCARLETT);
        auto group = FindResourceW(module, id, RT_GROUP_ICON);
        if (!group) {
            std::wcerr << L"Missing icon group in " << argv[i] << L"\n";
            return 1;
        }
        for (int size : {16, 24, 32, 48, 64, 128, 256}) {
            auto icon = static_cast<HICON>(LoadImageW(module, id, IMAGE_ICON, size, size, 0));
            if (!icon) {
                std::wcerr << L"Cannot load " << size << L" px icon from " << argv[i] << L"\n";
                return 1;
            }
            DestroyIcon(icon);
        }
        FreeLibrary(module);
    }
    return 0;
}
