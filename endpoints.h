#pragma once
#include <windows.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <string>

namespace scarlett {
struct Failure { const char* operation; HRESULT code; };
inline void check(HRESULT hr, const char* operation) {
    if (FAILED(hr)) throw Failure{operation, hr};
}
Microsoft::WRL::ComPtr<IMMDevice> findEndpoint(IMMDeviceEnumerator* devices, EDataFlow flow, std::wstring* parent = nullptr);
Microsoft::WRL::ComPtr<IMMDevice> findVirtualOutput(IMMDeviceEnumerator* devices, bool allowSetup = false);
Microsoft::WRL::ComPtr<IMMDevice> wideCable(IMMDeviceEnumerator* devices);
inline constexpr wchar_t virtualName[] = L"BS Scarlett 2i2";
std::wstring endpointName(IMMDevice* device);
std::wstring endpointLabel(IMMDevice* device);
}
