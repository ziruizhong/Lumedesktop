#include "platform/windows/control_center/bluetooth_audio_selection.h"
#include <cstdio>

using namespace lume::platform::windows::control_center;
namespace {
int failures = 0;
void Check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        ++failures;
    }
}
}

int main() {
    using Endpoint = detail::AudioCandidate<int>;
    const GUID first{1}, second{2}, missing{3};
    std::vector<Endpoint> devices;
    detail::AddAudioCandidate(devices, Endpoint{{GUID{}, L"Unknown", false}, false, 0});
    Check(devices.empty(), "missing identity is ignored");
    Check(RequestBluetoothAudioReconnect(GUID{}) == ReconnectResult::Unsupported,
          "empty selection does not enumerate or send a request");

    detail::AddAudioCandidate(devices, Endpoint{{first, L"Same", false}, true, 1});
    detail::AddAudioCandidate(devices, Endpoint{{first, L"Same", false}, false, 2});
    detail::AddAudioCandidate(devices, Endpoint{{first, L"Same", false}, true, 3});
    detail::AddAudioCandidate(devices, Endpoint{{second, L"Same", false}, false, 4});
    Check(devices.size() == 2, "group by container, not by display name");

    std::vector<int> requests;
    auto request = [&](int handle) {
        requests.push_back(handle);
        return handle == 2;
    };
    Check(detail::RequestReconnect(devices, first, request) == ReconnectResult::Requested,
          "accepted does not imply connected");
    Check(requests == std::vector<int>{2}, "prefer stereo in either enumeration order");
    Check(detail::RequestReconnect(devices, second, request) == ReconnectResult::Failed,
          "driver refusal is reported");
    Check(detail::RequestReconnect(devices, missing, request) == ReconnectResult::Unsupported,
          "stale selection has no fallback to another device");

    detail::AddAudioCandidate(devices, Endpoint{{first, L"Same", true}, true, 5});
    detail::AddAudioCandidate(devices, Endpoint{{first, L"Same", false}, false, 6});
    Check(detail::RequestReconnect(devices, first, request) == ReconnectResult::AlreadyConnected,
          "live sibling takes priority over unplugged endpoint");
    Check(requests == std::vector<int>({2, 4}), "no extra request on missing or connected devices");
    return failures ? 1 : 0;
}
