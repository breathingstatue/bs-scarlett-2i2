#pragma once
#include "common.h"
#include <wrl/client.h>

inline Microsoft::WRL::ComPtr<IASIO> loadDriver(bool local) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IASIO> driver;
    HRESULT hr{};
    if (local) {
        wchar_t exe[32768]{};
        GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe));
        auto dll = std::filesystem::path(exe).parent_path() / L"ScarlettPersonal.dll";
        HMODULE module = LoadLibraryExW(dll.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module) throw std::runtime_error("Cannot load adjacent driver DLL");
        auto getFactory = reinterpret_cast<decltype(&DllGetClassObject)>(GetProcAddress(module, "DllGetClassObject"));
        ComPtr<IClassFactory> factory;
        if (!getFactory || FAILED(getFactory(driverId, IID_PPV_ARGS(&factory)))) throw std::runtime_error("Cannot load ASIO factory");
        hr = factory->CreateInstance(nullptr, driverId, reinterpret_cast<void**>(driver.GetAddressOf()));
    } else hr = CoCreateInstance(driverId, nullptr, CLSCTX_INPROC_SERVER, driverId, reinterpret_cast<void**>(driver.GetAddressOf()));
    if (FAILED(hr) || !driver) throw std::runtime_error("Cannot activate x64 BS Scarlett 2i2 driver");
    return driver;
}
