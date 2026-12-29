// Standalone control-center example. Windows manages the default output.
#include "platform/windows/control_center/bluetooth_audio.h"
#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <chrono>
#include <future>
#include <thread>

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {
using namespace lume::platform::windows::control_center;
using namespace std::chrono_literals;
constexpr int kRefresh = 100, kSettings = 101, kFirstDevice = 200;
using Devices = std::vector<BluetoothAudioDevice>;

struct Apartment {
    explicit Apartment(DWORD model) : hr(CoInitializeEx(nullptr, model)) {}
    HRESULT hr;
    ~Apartment() { if (SUCCEEDED(hr)) CoUninitialize(); }
};

std::wstring Connect(const GUID id) {
    Apartment worker(COINIT_MULTITHREADED);
    if (FAILED(worker.hr)) return L"无法初始化音频服务。";
    switch (RequestBluetoothAudioReconnect(id)) {
    case ReconnectResult::AlreadyConnected: return L"设备已连接。";
    case ReconnectResult::Unsupported: return L"设备不可用，请在蓝牙设置中检查配对。";
    case ReconnectResult::Failed: return L"连接请求失败，请在蓝牙设置中重试。";
    case ReconnectResult::Requested: break;
    }
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    do {
        std::this_thread::sleep_for(500ms);
        if (auto rows = ReadBluetoothAudio()) {
            for (const auto& row : *rows)
                if (row.containerId == id && row.connected) return L"蓝牙音频已连接。";
        }
    } while (std::chrono::steady_clock::now() < deadline);
    return L"尚未确认连接。请检查设备是否开机、在附近或正被其他设备占用。";
}

struct Dialog {
    const Devices& rows;
    std::future<std::wstring> pending;
    std::wstring message;

    static HRESULT CALLBACK Event(HWND window, UINT event, WPARAM button, LPARAM, LONG_PTR data) {
        auto& self = *reinterpret_cast<Dialog*>(data);
        if (event == TDN_CREATED) {
            for (size_t i = 0; i < self.rows.size(); ++i)
                if (self.rows[i].connected) SendMessageW(window, TDM_ENABLE_BUTTON, kFirstDevice + i, FALSE);
        } else if (event == TDN_BUTTON_CLICKED && button >= kFirstDevice && button - kFirstDevice < self.rows.size()) {
            const auto& row = self.rows[button - kFirstDevice];
            if (row.connected || self.pending.valid()) return S_FALSE;
            for (size_t i = 0; i < self.rows.size(); ++i)
                SendMessageW(window, TDM_ENABLE_BUTTON, kFirstDevice + i, FALSE);
            SendMessageW(window, TDM_ENABLE_BUTTON, kRefresh, FALSE);
            self.message = L"正在连接 " + row.name + L"…";
            SendMessageW(window, TDM_SET_ELEMENT_TEXT, TDE_CONTENT, reinterpret_cast<LPARAM>(self.message.c_str()));
            try {
                std::packaged_task<std::wstring(GUID)> task(Connect);
                self.pending = task.get_future();
                std::thread(std::move(task), row.containerId).detach();
            } catch (...) {
                self.message = L"无法启动连接任务。";
                return S_OK;
            }
            return S_FALSE;
        } else if (event == TDN_TIMER && self.pending.valid() && self.pending.wait_for(0s) == std::future_status::ready) {
            try { self.message = self.pending.get(); }
            catch (...) { self.message = L"连接失败，请重试。"; }
            SendMessageW(window, TDM_ENABLE_BUTTON, kRefresh, TRUE);
            SendMessageW(window, TDM_CLICK_BUTTON, kRefresh, 0);
        }
        return S_OK;
    }
};
}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    Apartment apartment(COINIT_APARTMENTTHREADED);
    if (FAILED(apartment.hr)) return 1;
    std::wstring message;
    for (;;) {
        auto devices = ReadBluetoothAudio();
        if (!devices) message = L"无法读取音频设备，请刷新或打开蓝牙设置。";
        else if (devices->empty()) message = L"没有支持快速重连的音频设备，请打开蓝牙设置。";
        if (!devices) devices.emplace();
        Dialog dialog{*devices};
        std::vector<std::wstring> labels;
        for (auto& row : *devices) {
            if (row.name.empty()) row.name = L"蓝牙音频设备";
            // Command links use a newline to separate title from action.
            for (auto& ch : row.name) if (ch == L'\r' || ch == L'\n') ch = L' ';
            labels.push_back(row.name + (row.connected ? L"\n已连接" : L"\n点击连接"));
        }
        std::vector<TASKDIALOG_BUTTON> buttons;
        for (const auto& label : labels)
            buttons.push_back({kFirstDevice + static_cast<int>(buttons.size()), label.c_str()});
        buttons.push_back({kRefresh, L"刷新列表"});
        buttons.push_back({kSettings, L"打开 Windows 蓝牙设置"});

        TASKDIALOGCONFIG config{sizeof config};
        config.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION | TDF_CALLBACK_TIMER;
        config.dwCommonButtons = TDCBF_CLOSE_BUTTON;
        config.pszWindowTitle = L"蓝牙音频";
        config.pszMainInstruction = L"选择耳机或音箱";
        config.pszContent = message.empty() ? L"只显示支持快速重连的播放设备。" : message.c_str();
        config.pButtons = buttons.data();
        config.cButtons = static_cast<UINT>(buttons.size());
        config.nDefaultButton = IDCLOSE;
        config.pfCallback = Dialog::Event;
        config.lpCallbackData = reinterpret_cast<LONG_PTR>(&dialog);
        int selected = 0;
        if (FAILED(TaskDialogIndirect(&config, &selected, nullptr, nullptr))) return 1;
        message = std::move(dialog.message);
        if (selected == kSettings) {
            if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", L"ms-settings:bluetooth",
                                                       nullptr, nullptr, SW_SHOWNORMAL)) > 32) return 0;
            message = L"无法打开设置。请按 Win + I，选择“蓝牙和设备”。";
        } else if (selected != kRefresh && selected < kFirstDevice) return 0;
    }
}
