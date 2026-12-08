// Listens for AirPods BLE advertisements and posts parsed ap::Status
// objects (heap-allocated, receiver deletes) to a window.
#pragma once
#include <windows.h>

#include <memory>

class BleScanner {
public:
    BleScanner();
    ~BleScanner();
    bool Start(HWND target, UINT message);  // false if no usable Bluetooth LE radio
    void Stop();
    bool IsRunning() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
