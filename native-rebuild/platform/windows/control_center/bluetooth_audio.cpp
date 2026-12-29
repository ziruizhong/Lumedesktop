#include "platform/windows/control_center/bluetooth_audio_selection.h"
#include <initguid.h>
#include <mmdeviceapi.h>
#include <devicetopology.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ks.h>
#include <ksmedia.h>
#include <ksproxy.h>
#include <winrt/base.h>

namespace lume::platform::windows::control_center {
namespace {
using winrt::com_ptr;
using Candidate = detail::AudioCandidate<com_ptr<IKsControl>>;

// The property belongs to the Bluetooth adapter filter, not the MMDevice
// endpoint. Resolve the adapter through the endpoint's topology connector.
com_ptr<IKsControl> ReconnectControl(IMMDeviceEnumerator* devices, IMMDevice* endpoint) {
    com_ptr<IDeviceTopology> topology;
    com_ptr<IConnector> connector;
    if (FAILED(endpoint->Activate(__uuidof(IDeviceTopology), CLSCTX_ALL, nullptr, topology.put_void())) ||
        FAILED(topology->GetConnector(0, connector.put()))) return {};

    LPWSTR id = nullptr;
    if (FAILED(connector->GetDeviceIdConnectedTo(&id)) || !id) return {};
    com_ptr<IMMDevice> adapter;
    const auto result = devices->GetDevice(id, adapter.put());
    CoTaskMemFree(id);
    if (FAILED(result)) return {};

    com_ptr<IKsControl> control;
    if (FAILED(adapter->Activate(__uuidof(IKsControl), CLSCTX_ALL, nullptr, control.put_void()))) return {};
    KSPROPERTY query{KSPROPSETID_BtAudio, KSPROPERTY_ONESHOT_RECONNECT, KSPROPERTY_TYPE_BASICSUPPORT};
    ULONG access = 0, bytes = 0;
    if (FAILED(control->KsProperty(&query, sizeof query, &access, sizeof access, &bytes)) ||
        !(access & KSPROPERTY_TYPE_GET)) return {};
    return control;
}

std::optional<std::vector<Candidate>> Candidates(const GUID* selected = nullptr) {
    com_ptr<IMMDeviceEnumerator> devices;
    com_ptr<IMMDeviceCollection> endpoints;
    UINT count = 0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(devices.put()))) ||
        FAILED(devices->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE | DEVICE_STATE_UNPLUGGED, endpoints.put())) ||
        FAILED(endpoints->GetCount(&count))) return std::nullopt;

    std::vector<Candidate> result;
    for (UINT i = 0; i < count; ++i) {
        com_ptr<IMMDevice> endpoint;
        com_ptr<IPropertyStore> props;
        DWORD state = 0;
        if (FAILED(endpoints->Item(i, endpoint.put())) || FAILED(endpoint->GetState(&state)) ||
            (state != DEVICE_STATE_ACTIVE && state != DEVICE_STATE_UNPLUGGED) ||
            FAILED(endpoint->OpenPropertyStore(STGM_READ, props.put()))) continue;

        PROPVARIANT value{};
        GUID id{};
        if (SUCCEEDED(props->GetValue(PKEY_Device_ContainerId, &value)) && value.vt == VT_CLSID && value.puuid)
            id = *value.puuid;
        PropVariantClear(&value);
        if (id == GUID{} || (selected && *selected != id)) continue;
        auto control = ReconnectControl(devices.get(), endpoint.get());
        if (!control) continue;

        std::wstring name;
        if (SUCCEEDED(props->GetValue(PKEY_DeviceInterface_FriendlyName, &value)) &&
            value.vt == VT_LPWSTR && value.pwszVal) name = value.pwszVal;
        PropVariantClear(&value);
        const bool handsFree = SUCCEEDED(props->GetValue(PKEY_AudioEndpoint_FormFactor, &value)) &&
                               value.vt == VT_UI4 && value.ulVal == Headset;
        PropVariantClear(&value);
        detail::AddAudioCandidate(result, Candidate{{id, std::move(name), state == DEVICE_STATE_ACTIVE},
                                                     handsFree, std::move(control)});
    }
    return result;
}
}  // namespace

std::optional<std::vector<BluetoothAudioDevice>> ReadBluetoothAudio() {
    auto candidates = Candidates();
    if (!candidates) return std::nullopt;
    std::vector<BluetoothAudioDevice> devices;
    for (auto& entry : *candidates) devices.push_back(std::move(entry.device));
    return devices;
}

ReconnectResult RequestBluetoothAudioReconnect(const GUID& containerId) {
    if (containerId == GUID{}) return ReconnectResult::Unsupported;
    const auto candidates = Candidates(&containerId);
    if (!candidates) return ReconnectResult::Failed;
    return detail::RequestReconnect(*candidates, containerId, [](const auto& control) {
        // KSPROPERTY_ONESHOT_RECONNECT is a GET with no value, not a SET.
        KSPROPERTY request{KSPROPSETID_BtAudio, KSPROPERTY_ONESHOT_RECONNECT, KSPROPERTY_TYPE_GET};
        ULONG bytes = 0;
        return SUCCEEDED(control->KsProperty(&request, sizeof request, nullptr, 0, &bytes));
    });
}
}  // namespace lume::platform::windows::control_center
