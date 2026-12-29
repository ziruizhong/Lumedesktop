#pragma once
#include "platform/windows/control_center/bluetooth_audio.h"
#include <algorithm>
#include <utility>

namespace lume::platform::windows::control_center::detail {
// Keep the endpoint handle alongside its description so the driver request
// always targets the exact endpoint selected during this enumeration.
template<class Handle>
struct AudioCandidate {
    BluetoothAudioDevice device;
    bool handsFree;
    Handle handle;
};

template<class Handle>
void AddAudioCandidate(std::vector<AudioCandidate<Handle>>& devices, AudioCandidate<Handle> candidate) {
    const auto& id = candidate.device.containerId;
    if (id == GUID{}) return;
    auto it = std::find_if(devices.begin(), devices.end(), [&](const auto& entry) {
        return entry.device.containerId == id;
    });
    if (it == devices.end()) {
        devices.push_back(std::move(candidate));
        return;
    }
    // Prefer a live output over an unplugged sibling. Otherwise prefer
    // the music endpoint to the telephony headset, independent of locale.
    if (candidate.device.connected != it->device.connected) {
        if (candidate.device.connected) *it = std::move(candidate);
    } else if (it->handsFree && !candidate.handsFree) {
        *it = std::move(candidate);
    }
}

template<class Handle, class Request>
ReconnectResult RequestReconnect(const std::vector<AudioCandidate<Handle>>& devices,
                                 const GUID& id, Request request) {
    for (const auto& entry : devices) {
        if (entry.device.containerId != id) continue;
        if (entry.device.connected) return ReconnectResult::AlreadyConnected;
        return request(entry.handle) ? ReconnectResult::Requested : ReconnectResult::Failed;
    }
    return ReconnectResult::Unsupported;
}
}  // namespace lume::platform::windows::control_center::detail
