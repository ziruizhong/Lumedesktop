#pragma once
#include <windows.h>
#include <optional>
#include <string>
#include <vector>

namespace lume::platform::windows::control_center {
// One row per physical device, even if Windows exposes both stereo and
// hands-free render endpoints. Matches System.Devices.Aep.ContainerId.
struct BluetoothAudioDevice {
    GUID containerId;
    std::wstring name;
    bool connected;
};

enum class ReconnectResult { AlreadyConnected, Requested, Unsupported, Failed };

// Both calls are blocking. Use the Bluetooth worker with COM initialized.
// Only render endpoints with driver support for one-shot reconnect are listed.
// nullopt means enumeration failed; an empty list means no eligible endpoints.
std::optional<std::vector<BluetoothAudioDevice>> ReadBluetoothAudio();

// Pass the container of the selected paired device, never its display name.
// Requested means the driver accepted the request. Refresh ReadBluetoothAudio
// to confirm connection before updating the UI to Connected.
ReconnectResult RequestBluetoothAudioReconnect(const GUID& containerId);
}  // namespace lume::platform::windows::control_center
