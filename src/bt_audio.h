// Classic Bluetooth side: list paired audio devices and ask Windows to
// (re)connect / disconnect their audio profiles (A2DP + Hands-Free).
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct BtDevice {
    uint64_t address = 0;
    std::wstring name;
    bool connected = false;
    bool looksLikeAirPods = false;
};

std::vector<BtDevice> ListPairedAudioDevices();
std::optional<BtDevice> GetPairedDevice(uint64_t address);

// Uses the same driver call as the "Connect" button in Windows Sound settings
// (KSPROPERTY_ONESHOT_RECONNECT / DISCONNECT on the device's audio filters).
// Returns the number of audio filters that accepted the request (0 = failed).
int SetAudioConnection(uint64_t address, bool connect);
