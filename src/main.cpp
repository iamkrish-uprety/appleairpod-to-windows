// PodBridge - lightweight AirPods companion for Windows.
//   * battery popup when you open the AirPods case near your PC
//   * one-click / automatic connect (no digging through Bluetooth settings)
//   * pause media when you take a pod out, resume when you put it back
//   * lives in the system tray, ~250 KB on disk, a few MB of RAM
#include <windows.h>
#include <shellapi.h>

#include <winrt/base.h>

#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "ble_scanner.h"
#include "bt_audio.h"
#include "media.h"
#include "popup.h"
#include "proximity.h"
#include "resource.h"
#include "settings.h"

namespace {

constexpr wchar_t kAppName[] = L"PodBridge";
constexpr wchar_t kRepoUrl[] = L"https://github.com/iamkrish-uprety/appleairpod-to-windows";
constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT WM_ADVERT = WM_APP + 2;          // lParam = ap::Status*
constexpr UINT WM_CONNECT_DONE = WM_APP + 3;    // wParam = connect?, lParam = filters ok
constexpr UINT_PTR kTickTimer = 1;
constexpr UINT kTickMs = 5000;
constexpr ULONGLONG kGoneAfterMs = 8000;        // no adverts for this long = case closed / away
constexpr ULONGLONG kStaleAfterMs = 60000;
constexpr int kRssiHysteresis = 15;

enum MenuId : UINT {
    ID_CONNECT = 100,
    ID_DISCONNECT,
    ID_SHOW_POPUP,
    ID_AUTO_CONNECT,
    ID_EAR_PAUSE,
    ID_SHOW_ON_OPEN,
    ID_STARTUP,
    ID_BT_SETTINGS,
    ID_ABOUT,
    ID_EXIT,
    ID_DEVICE_BASE = 1000,
};

struct App {
    HINSTANCE inst = nullptr;
    HWND hwnd = nullptr;
    UINT taskbarCreatedMsg = 0;
    NOTIFYICONDATAW nid{};
    Settings settings;
    BleScanner scanner;
    Popup popup;

    std::optional<BtDevice> device;  // selected paired device (refreshed periodically)
    std::vector<BtDevice> menuDevices;

    std::optional<ap::Status> status;  // last AirPods advert we accepted
    ULONGLONG lastSeen = 0;
    bool lastLidOpen = false;
    bool connecting = false;
    ULONGLONG lastAutoConnect = 0;

    // Ear detection debounce.
    int earCount = -1;
    int earCandidate = -1;
    ULONGLONG earCandidateSince = 0;
} g;

std::wstring Pct(const std::optional<int>& v) { return v ? std::to_wstring(*v) + L"%" : L"--"; }

const ap::ModelInfo* CurrentModel() { return g.status ? ap::FindModel(g.status->modelId) : nullptr; }

bool BatteryFresh() { return g.status && GetTickCount64() - g.lastSeen < kStaleAfterMs; }

std::wstring DeviceTitle() {
    if (g.device) return g.device->name;
    if (auto m = CurrentModel()) return m->name;
    return L"AirPods";
}

std::wstring BatteryLine() {
    if (!BatteryFresh()) return L"Open the case near your PC to see battery";
    auto m = CurrentModel();
    if (m && m->singleUnit) return L"Battery " + Pct(g.status->left ? g.status->left : g.status->right);
    return L"L " + Pct(g.status->left) + L"   R " + Pct(g.status->right) + L"   Case " + Pct(g.status->caseBattery);
}

std::wstring ConnectionLine() {
    if (!g.device) return L"No AirPods paired - pair them in Bluetooth settings first";
    if (g.connecting) return L"Connecting...";
    return g.device->connected ? L"Connected" : L"Not connected - click to connect";
}

PopupView MakeView() {
    PopupView v;
    v.title = DeviceTitle();
    v.subtitle = ConnectionLine();
    if (BatteryFresh()) {
        v.left = g.status->left;
        v.right = g.status->right;
        v.caseBattery = g.status->caseBattery;
        v.leftCharging = g.status->leftCharging;
        v.rightCharging = g.status->rightCharging;
        v.caseCharging = g.status->caseCharging;
    }
    if (auto m = CurrentModel()) v.singleUnit = m->singleUnit;
    return v;
}

void UpdateTray() {
    std::wstring tip = DeviceTitle() + L"\n" + (g.device && g.device->connected ? L"Connected" : L"Not connected");
    if (BatteryFresh()) tip += L"\n" + BatteryLine();
    if (tip.size() >= ARRAYSIZE(g.nid.szTip)) tip.resize(ARRAYSIZE(g.nid.szTip) - 1);
    if (tip == g.nid.szTip) return;
    wcscpy_s(g.nid.szTip, tip.c_str());
    g.nid.uFlags = NIF_TIP | NIF_SHOWTIP;
    Shell_NotifyIconW(NIM_MODIFY, &g.nid);
}

void AddTrayIcon() {
    g.nid = NOTIFYICONDATAW{sizeof(g.nid)};
    g.nid.hWnd = g.hwnd;
    g.nid.uID = 1;
    g.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    g.nid.uCallbackMessage = WM_TRAY;
    g.nid.hIcon = static_cast<HICON>(LoadImageW(g.inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                                                GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    wcscpy_s(g.nid.szTip, kAppName);
    Shell_NotifyIconW(NIM_ADD, &g.nid);
    g.nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &g.nid);
}

void RefreshDevice() {
    if (g.settings.deviceAddress) {
        g.device = GetPairedDevice(g.settings.deviceAddress);
        if (g.device) return;
    }
    // Auto-pick the first paired AirPods/Beats.
    g.device.reset();
    for (auto& d : ListPairedAudioDevices()) {
        if (d.looksLikeAirPods) {
            g.device = d;
            g.settings.deviceAddress = d.address;
            g.settings.Save();
            break;
        }
    }
}

void RefreshUi() {
    UpdateTray();
    g.popup.Update(MakeView());
}

void StartConnect(bool connect) {
    if (!g.device || g.connecting) return;
    g.connecting = connect;
    RefreshUi();
    const uint64_t addr = g.device->address;
    HWND hwnd = g.hwnd;
    // Driver calls can take a moment; keep the UI responsive.
    std::thread([=] {
        int ok = SetAudioConnection(addr, connect);
        PostMessageW(hwnd, WM_CONNECT_DONE, connect, ok);
    }).detach();
}

void ShowPopup() {
    RefreshDevice();
    g.popup.Show(MakeView());
}

void HandleEar(const ap::Status& s) {
    if (!g.settings.earPause || !g.device || !g.device->connected) {
        g.earCount = -1;
        return;
    }
    // Earbuds: "worn" = both pods in. AirPods Max: "worn" = on your head (any in-ear bit).
    const auto* model = ap::FindModel(s.modelId);
    const bool single = model && model->singleUnit;
    const int full = single ? 1 : 2;
    const int now = single ? (s.InEarCount() > 0 ? 1 : 0) : s.InEarCount();
    const ULONGLONG t = GetTickCount64();
    if (now != g.earCandidate) {
        g.earCandidate = now;
        g.earCandidateSince = t;
        return;
    }
    if (t - g.earCandidateSince < 600 || now == g.earCount) return;  // debounce
    const int prev = g.earCount;
    g.earCount = now;
    if (prev == full && now < full) PauseMediaIfPlaying();                   // taken out / off
    else if (prev >= 0 && prev < full && now == full) ResumeMediaIfWePaused();  // back in / on
}

void OnAdvert(const ap::Status& s) {
    const ULONGLONG t = GetTickCount64();
    const bool tracking = g.status && t - g.lastSeen < kGoneAfterMs;
    // Only react to AirPods that are close to this PC (ignores other people's).
    const int threshold = g.settings.rssiThreshold - (tracking ? kRssiHysteresis : 0);
    if (s.rssi < threshold) return;
    if (tracking && g.status->modelId != s.modelId && s.rssi < g.settings.rssiThreshold) return;

    const bool appeared = !tracking;
    // AirPods Max have no lid; that byte means something else for them.
    const auto* model = ap::FindModel(s.modelId);
    const bool hasLid = !(model && model->singleUnit);
    const bool lidOpened = hasLid && s.lidOpen && !g.lastLidOpen && !appeared;
    g.status = s;
    g.lastSeen = t;
    g.lastLidOpen = s.lidOpen;

    if (appeared || lidOpened) {
        RefreshDevice();
        if (g.settings.showPopup && g.device) g.popup.Show(MakeView());
        if (g.settings.autoConnect && g.device && !g.device->connected && !g.connecting &&
            t - g.lastAutoConnect > 15000) {
            g.lastAutoConnect = t;
            StartConnect(true);
        }
    }
    HandleEar(s);
    RefreshUi();
}

void OnTick() {
    if (!g.scanner.IsRunning()) g.scanner.Start(g.hwnd, WM_ADVERT);  // e.g. Bluetooth was turned back on
    const bool wasConnected = g.device && g.device->connected;
    RefreshDevice();
    if (wasConnected && !(g.device && g.device->connected)) g.earCount = -1;
    RefreshUi();
}

void ShowMenu() {
    RefreshDevice();
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, (DeviceTitle() + L" - " + ConnectionLine()).c_str());
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, BatteryLine().c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    if (g.device && g.device->connected)
        AppendMenuW(menu, MF_STRING, ID_DISCONNECT, L"Disconnect");
    else
        AppendMenuW(menu, MF_STRING | (g.device && !g.connecting ? 0 : MF_GRAYED), ID_CONNECT, L"Connect");
    AppendMenuW(menu, MF_STRING, ID_SHOW_POPUP, L"Show battery");

    HMENU devMenu = CreatePopupMenu();
    g.menuDevices = ListPairedAudioDevices();
    for (size_t i = 0; i < g.menuDevices.size() && i < 50; ++i) {
        const auto& d = g.menuDevices[i];
        UINT flags = MF_STRING | (g.device && g.device->address == d.address ? MF_CHECKED : 0);
        AppendMenuW(devMenu, flags, ID_DEVICE_BASE + static_cast<UINT>(i), d.name.c_str());
    }
    if (g.menuDevices.empty()) AppendMenuW(devMenu, MF_STRING | MF_GRAYED, 0, L"No paired audio devices");
    AppendMenuW(devMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(devMenu, MF_STRING, ID_BT_SETTINGS, L"Pair new AirPods (Bluetooth settings)...");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(devMenu), L"Device");

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    auto check = [](bool on) { return MF_STRING | (on ? MF_CHECKED : MF_UNCHECKED); };
    AppendMenuW(menu, check(g.settings.autoConnect), ID_AUTO_CONNECT, L"Auto-connect when case opens");
    AppendMenuW(menu, check(g.settings.showPopup), ID_SHOW_ON_OPEN, L"Show battery when case opens");
    AppendMenuW(menu, check(g.settings.earPause), ID_EAR_PAUSE, L"Pause media when a pod is removed");
    AppendMenuW(menu, check(IsStartWithWindows()), ID_STARTUP, L"Start with Windows");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_ABOUT, L"About PodBridge");
    AppendMenuW(menu, MF_STRING, ID_EXIT, L"Exit");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(g.hwnd);
    TrackPopupMenuEx(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, g.hwnd, nullptr);
    PostMessageW(g.hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

void OnCommand(UINT id) {
    switch (id) {
        case ID_CONNECT: StartConnect(true); break;
        case ID_DISCONNECT: StartConnect(false); break;
        case ID_SHOW_POPUP: ShowPopup(); break;
        case ID_AUTO_CONNECT: g.settings.autoConnect = !g.settings.autoConnect; g.settings.Save(); break;
        case ID_SHOW_ON_OPEN: g.settings.showPopup = !g.settings.showPopup; g.settings.Save(); break;
        case ID_EAR_PAUSE: g.settings.earPause = !g.settings.earPause; g.settings.Save(); break;
        case ID_STARTUP: SetStartWithWindows(!IsStartWithWindows()); break;
        case ID_BT_SETTINGS: ShellExecuteW(nullptr, L"open", L"ms-settings:bluetooth", nullptr, nullptr, SW_SHOW); break;
        case ID_ABOUT: ShellExecuteW(nullptr, L"open", kRepoUrl, nullptr, nullptr, SW_SHOW); break;
        case ID_EXIT: DestroyWindow(g.hwnd); break;
        default:
            if (id >= ID_DEVICE_BASE && id - ID_DEVICE_BASE < g.menuDevices.size()) {
                g.settings.deviceAddress = g.menuDevices[id - ID_DEVICE_BASE].address;
                g.settings.Save();
                RefreshDevice();
                RefreshUi();
            }
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g.taskbarCreatedMsg && msg != 0) {  // Explorer restarted
        AddTrayIcon();
        return 0;
    }
    switch (msg) {
        case WM_TRAY:
            switch (LOWORD(lp)) {
                case NIN_SELECT:
                case NIN_KEYSELECT:
                    if (g.popup.IsVisible()) g.popup.Hide(); else ShowPopup();
                    return 0;
                case WM_CONTEXTMENU:
                    ShowMenu();
                    return 0;
            }
            return 0;
        case WM_ADVERT: {
            std::unique_ptr<ap::Status> s(reinterpret_cast<ap::Status*>(lp));
            OnAdvert(*s);
            return 0;
        }
        case WM_CONNECT_DONE:
            g.connecting = false;
            if (lp == 0 && wp) {
                g.nid.uFlags = NIF_INFO;
                wcscpy_s(g.nid.szInfoTitle, L"Couldn't connect");
                wcscpy_s(g.nid.szInfo, L"Make sure the AirPods are paired and the case is open, then try again.");
                g.nid.dwInfoFlags = NIIF_WARNING;
                Shell_NotifyIconW(NIM_MODIFY, &g.nid);
            }
            // The connection state settles over a few seconds; re-check soon.
            SetTimer(hwnd, kTickTimer, 1500, nullptr);
            RefreshDevice();
            RefreshUi();
            return 0;
        case WM_TIMER:
            if (wp == kTickTimer) {
                SetTimer(hwnd, kTickTimer, kTickMs, nullptr);
                OnTick();
            }
            return 0;
        case WM_COMMAND:
            OnCommand(LOWORD(wp));
            return 0;
        case WM_DESTROY:
            g.scanner.Stop();
            Shell_NotifyIconW(NIM_DELETE, &g.nid);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    // Single instance: a second launch just shows the battery card of the first.
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\PodBridgeSingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND other = FindWindowW(L"PodBridgeMain", nullptr)) PostMessageW(other, WM_COMMAND, ID_SHOW_POPUP, 0);
        return 0;
    }

    winrt::init_apartment(winrt::apartment_type::single_threaded);
    g.inst = inst;
    g.settings.Load();

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"PodBridgeMain";
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP));
    RegisterClassExW(&wc);
    // Hidden top-level window (not message-only, so it receives the TaskbarCreated broadcast).
    g.hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, kAppName, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                             inst, nullptr);
    if (!g.hwnd) return 1;
    g.taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");

    g.popup.Create(inst, [] {
        RefreshDevice();
        if (g.device && !g.device->connected) StartConnect(true);
    });
    AddTrayIcon();
    RefreshDevice();

    if (!g.scanner.Start(g.hwnd, WM_ADVERT)) {
        g.nid.uFlags = NIF_INFO;
        wcscpy_s(g.nid.szInfoTitle, L"Bluetooth is off or unavailable");
        wcscpy_s(g.nid.szInfo, L"PodBridge will start working as soon as Bluetooth is turned on.");
        g.nid.dwInfoFlags = NIIF_INFO;
        Shell_NotifyIconW(NIM_MODIFY, &g.nid);
    }
    SetTimer(g.hwnd, kTickTimer, kTickMs, nullptr);
    RefreshUi();

    // First run (not launched at login): show the card so the user sees it's alive.
    if (!cmdLine || wcsstr(cmdLine, L"--background") == nullptr) ShowPopup();

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (mutex) CloseHandle(mutex);
    return 0;
}
