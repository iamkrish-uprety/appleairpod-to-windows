#include "settings.h"

#include <windows.h>

#include <string>

namespace {
constexpr wchar_t kKey[] = L"Software\\PodBridge";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"PodBridge";

DWORD ReadDword(HKEY k, const wchar_t* name, DWORD def) {
    DWORD v = 0, size = sizeof(v);
    return RegGetValueW(k, nullptr, name, RRF_RT_REG_DWORD, nullptr, &v, &size) == ERROR_SUCCESS ? v : def;
}
uint64_t ReadQword(HKEY k, const wchar_t* name, uint64_t def) {
    uint64_t v = 0;
    DWORD size = sizeof(v);
    return RegGetValueW(k, nullptr, name, RRF_RT_REG_QWORD, nullptr, &v, &size) == ERROR_SUCCESS ? v : def;
}
void WriteDword(HKEY k, const wchar_t* name, DWORD v) {
    RegSetValueExW(k, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&v), sizeof(v));
}
}  // namespace

void Settings::Load() {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return;
    deviceAddress = ReadQword(k, L"DeviceAddress", deviceAddress);
    autoConnect = ReadDword(k, L"AutoConnect", autoConnect) != 0;
    earPause = ReadDword(k, L"EarPause", earPause) != 0;
    showPopup = ReadDword(k, L"ShowPopup", showPopup) != 0;
    rssiThreshold = static_cast<int>(ReadDword(k, L"RssiThreshold", static_cast<DWORD>(rssiThreshold)));
    if (rssiThreshold > -20 || rssiThreshold < -100) rssiThreshold = -60;
    RegCloseKey(k);
}

void Settings::Save() const {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kKey, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return;
    RegSetValueExW(k, L"DeviceAddress", 0, REG_QWORD, reinterpret_cast<const BYTE*>(&deviceAddress),
                   sizeof(deviceAddress));
    WriteDword(k, L"AutoConnect", autoConnect);
    WriteDword(k, L"EarPause", earPause);
    WriteDword(k, L"ShowPopup", showPopup);
    WriteDword(k, L"RssiThreshold", static_cast<DWORD>(rssiThreshold));
    RegCloseKey(k);
}

bool IsStartWithWindows() {
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) ==
           ERROR_SUCCESS;
}

void SetStartWithWindows(bool enable) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_WRITE, &k) != ERROR_SUCCESS) return;
    if (enable) {
        wchar_t path[MAX_PATH];
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        std::wstring cmd = L"\"" + std::wstring(path) + L"\" --background";
        RegSetValueExW(k, kRunValue, 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()),
                       static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(k, kRunValue);
    }
    RegCloseKey(k);
}
