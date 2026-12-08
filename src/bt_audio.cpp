#include "bt_audio.h"

#include <windows.h>
// clang-format off
#include <bluetoothapis.h>
#include <bthdef.h>
#include <cfgmgr32.h>
#include <setupapi.h>
#include <winioctl.h>
// clang-format on

#include <algorithm>
#include <cwctype>

namespace {

// {6994AD04-93EF-11D0-A3CC-00A0C9223196}
constexpr GUID kKsCategoryAudio = {0x6994AD04, 0x93EF, 0x11D0, {0xA3, 0xCC, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96}};
// KSPROPSETID_BtAudio {7FA06C40-B8F6-4C7E-8556-E8C33A12E54D} (bthhfpddi.h)
constexpr GUID kKsPropSetBtAudio = {0x7FA06C40, 0xB8F6, 0x4C7E, {0x85, 0x56, 0xE8, 0xC3, 0x3A, 0x12, 0xE5, 0x4D}};
constexpr ULONG kKsPropOneshotReconnect = 0;
constexpr ULONG kKsPropOneshotDisconnect = 1;
constexpr ULONG kKsPropertyTypeGet = 0x00000001;
constexpr DWORD kIoctlKsProperty = CTL_CODE(0x0000002F /*FILE_DEVICE_KS*/, 0x000, METHOD_NEITHER, FILE_ANY_ACCESS);

struct KsProperty {
    GUID Set;
    ULONG Id;
    ULONG Flags;
};

BtDevice FromInfo(const BLUETOOTH_DEVICE_INFO& di) {
    BtDevice d;
    d.address = di.Address.ullLong;
    d.name = di.szName;
    d.connected = di.fConnected != FALSE;
    std::wstring lower = d.name;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](wchar_t c) { return std::towlower(c); });
    d.looksLikeAirPods = lower.find(L"airpods") != std::wstring::npos || lower.find(L"beats") != std::wstring::npos;
    return d;
}

std::wstring ToUpper(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return std::towupper(c); });
    return s;
}

// Does this device node (or one of its parents) belong to the given BT address?
bool DevNodeMatchesAddress(DEVINST inst, const std::wstring& addrHex) {
    for (int depth = 0; depth < 4 && inst; ++depth) {
        wchar_t id[MAX_DEVICE_ID_LEN] = {};
        if (CM_Get_Device_IDW(inst, id, MAX_DEVICE_ID_LEN, 0) == CR_SUCCESS) {
            const std::wstring up = ToUpper(id);
            if (up.find(addrHex) != std::wstring::npos &&
                (up.rfind(L"BTHENUM", 0) == 0 || up.rfind(L"BTHHFENUM", 0) == 0))
                return true;
        }
        DEVINST parent = 0;
        if (CM_Get_Parent(&parent, inst, 0) != CR_SUCCESS) break;
        inst = parent;
    }
    return false;
}

bool SendKsProperty(const wchar_t* path, ULONG id) {
    HANDLE h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;

    KsProperty prop{kKsPropSetBtAudio, id, kKsPropertyTypeGet};
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    DWORD returned = 0;
    BOOL ok = DeviceIoControl(h, kIoctlKsProperty, &prop, sizeof(prop), nullptr, 0, &returned, &ov);
    if (!ok && GetLastError() == ERROR_IO_PENDING) ok = GetOverlappedResult(h, &ov, &returned, TRUE);
    if (ov.hEvent) CloseHandle(ov.hEvent);
    CloseHandle(h);
    return ok != FALSE;
}

}  // namespace

std::vector<BtDevice> ListPairedAudioDevices() {
    std::vector<BtDevice> out;
    BLUETOOTH_DEVICE_SEARCH_PARAMS sp{sizeof(sp)};
    sp.fReturnAuthenticated = TRUE;
    sp.fReturnRemembered = TRUE;
    sp.fReturnConnected = TRUE;
    sp.fReturnUnknown = FALSE;
    sp.fIssueInquiry = FALSE;
    BLUETOOTH_DEVICE_INFO di{sizeof(di)};
    HBLUETOOTH_DEVICE_FIND f = BluetoothFindFirstDevice(&sp, &di);
    if (!f) return out;
    do {
        if (GET_COD_MAJOR(di.ulClassofDevice) == COD_MAJOR_AUDIO || FromInfo(di).looksLikeAirPods) {
            BtDevice d = FromInfo(di);
            if (std::none_of(out.begin(), out.end(), [&](const BtDevice& x) { return x.address == d.address; }))
                out.push_back(std::move(d));
        }
        di = BLUETOOTH_DEVICE_INFO{sizeof(di)};
    } while (BluetoothFindNextDevice(f, &di));
    BluetoothFindDeviceClose(f);
    // AirPods first.
    std::stable_sort(out.begin(), out.end(),
                     [](const BtDevice& a, const BtDevice& b) { return a.looksLikeAirPods > b.looksLikeAirPods; });
    return out;
}

std::optional<BtDevice> GetPairedDevice(uint64_t address) {
    if (!address) return std::nullopt;
    BLUETOOTH_DEVICE_INFO di{sizeof(di)};
    di.Address.ullLong = address;
    if (BluetoothGetDeviceInfo(nullptr, &di) != ERROR_SUCCESS) return std::nullopt;
    if (!di.fRemembered && !di.fAuthenticated) return std::nullopt;
    return FromInfo(di);
}

int SetAudioConnection(uint64_t address, bool connect) {
    wchar_t buf[16];
    swprintf_s(buf, L"%012llX", static_cast<unsigned long long>(address));
    const std::wstring addrHex = buf;

    HDEVINFO set = SetupDiGetClassDevsW(&kKsCategoryAudio, nullptr, nullptr, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) return 0;

    int succeeded = 0;
    SP_DEVICE_INTERFACE_DATA ifd{sizeof(ifd)};
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &kKsCategoryAudio, i, &ifd); ++i) {
        DWORD size = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &ifd, nullptr, 0, &size, nullptr);
        if (size == 0) continue;
        std::vector<BYTE> mem(size);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(mem.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        SP_DEVINFO_DATA dev{sizeof(dev)};
        if (!SetupDiGetDeviceInterfaceDetailW(set, &ifd, detail, size, nullptr, &dev)) continue;
        if (!DevNodeMatchesAddress(dev.DevInst, addrHex)) continue;
        if (SendKsProperty(detail->DevicePath, connect ? kKsPropOneshotReconnect : kKsPropOneshotDisconnect))
            ++succeeded;
    }
    SetupDiDestroyDeviceInfoList(set);
    return succeeded;
}
