#include <windows.h>
#include <initguid.h>
#include "endpoints.h"
#include "usb_audio.h"
#include "cable.h"
#include <functiondiscoverykeys_devpkey.h>

using Microsoft::WRL::ComPtr;
namespace scarlett {
namespace {
std::wstring property(IPropertyStore* props, REFPROPERTYKEY key) {
    PROPVARIANT value{};
    std::wstring result;
    if (SUCCEEDED(props->GetValue(key, &value)) && value.vt == VT_LPWSTR && value.pwszVal)
        result = value.pwszVal;
    PropVariantClear(&value);
    return result;
}
constexpr PROPERTYKEY parentId{{0xb3f8fa53,0x0004,0x438e,{0x90,0x03,0x51,0xa4,0x6e,0x13,0x9b,0xfc}},2};
}

std::wstring endpointName(IMMDevice* device) {
    ComPtr<IPropertyStore> props;
    check(device->OpenPropertyStore(STGM_READ, &props), "Read Scarlett properties");
    return property(props.Get(), PKEY_Device_FriendlyName);
}

std::wstring endpointLabel(IMMDevice* device) {
    ComPtr<IPropertyStore> props;
    check(device->OpenPropertyStore(STGM_READ, &props), "Read output label");
    return property(props.Get(), PKEY_Device_DeviceDesc);
}

namespace {
template<class Predicate>
ComPtr<IMMDevice> findUnique(IMMDeviceEnumerator* devices, EDataFlow flow, Predicate matches, const char* missing,
                             DWORD states = DEVICE_STATE_ACTIVE) {
    ComPtr<IMMDeviceCollection> collection;
    check(devices->EnumAudioEndpoints(flow, states, &collection), "Enumerate endpoints");
    UINT count{};
    check(collection->GetCount(&count), "Count endpoints");
    ComPtr<IMMDevice> match;
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device;
        ComPtr<IPropertyStore> props;
        if (FAILED(collection->Item(i, &device)) || FAILED(device->OpenPropertyStore(STGM_READ, &props))) continue;
        if (!matches(props.Get())) continue;
        if (match) throw Failure{"Multiple matching audio endpoints", E_UNEXPECTED};
        match = device;
    }
    if (!match && missing) throw Failure{missing, HRESULT_FROM_WIN32(ERROR_NOT_FOUND)};
    return match;
}
}

ComPtr<IMMDevice> findEndpoint(IMMDeviceEnumerator* devices, EDataFlow flow, std::wstring* parent) {
    // Windows lets users rename the endpoint independently of the USB adapter.
    return findUnique(devices, flow, [parent](IPropertyStore* props) {
        auto id = property(props, parentId);
        if (!matchesInterface(property(props, PKEY_DeviceInterface_FriendlyName),
                              property(props, PKEY_Device_MatchingDeviceId),
                              property(props, PKEY_Device_DriverInfPath), id)) return false;
        if (parent) *parent = id;
        return true;
    }, flow == eRender ? "Find Scarlett speakers" : "Find Scarlett analogue inputs");
}

ComPtr<IMMDevice> wideCable(IMMDeviceEnumerator* devices) {
    return findUnique(devices, eRender, [](IPropertyStore* props) {
        return isWideCable(property(props, PKEY_Device_MatchingDeviceId),
                           property(props, PKEY_Device_DeviceDesc), property(props, PKEY_AudioEndpoint_JackSubType));
    }, nullptr, DEVICE_STATE_ACTIVE | DEVICE_STATE_DISABLED);
}

ComPtr<IMMDevice> findVirtualOutput(IMMDeviceEnumerator* devices, bool allowSetup) {
    return findUnique(devices, eRender, [allowSetup](IPropertyStore* props) {
        if (_wcsicmp(property(props, PKEY_DeviceInterface_FriendlyName).c_str(), L"VB-Audio Virtual Cable") &&
            _wcsicmp(property(props, PKEY_Device_MatchingDeviceId).c_str(), L"VBAudioVACWDM")) return false;
        auto label = property(props, PKEY_Device_DeviceDesc);
        if (isWideCable(property(props, PKEY_Device_MatchingDeviceId), label,
                        property(props, PKEY_AudioEndpoint_JackSubType))) return false;
        return label == virtualName || (allowSetup && !_wcsicmp(label.c_str(), L"CABLE Input"));
    }, "Cannot find the stereo VB-CABLE playback device. Install VB-CABLE and restart Windows.");
}
}
