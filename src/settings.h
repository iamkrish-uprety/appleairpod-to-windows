#pragma once
#include <cstdint>

struct Settings {
    uint64_t deviceAddress = 0;   // selected paired Bluetooth device (0 = auto)
    bool autoConnect = true;      // connect when the case is opened nearby
    bool earPause = true;         // pause media when a pod is taken out
    bool showPopup = true;        // battery popup when the case is opened
    int rssiThreshold = -60;      // dBm; how close the case must be to react

    void Load();
    void Save() const;
};

bool IsStartWithWindows();
void SetStartWithWindows(bool enable);
