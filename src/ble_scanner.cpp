#include "ble_scanner.h"

#include <winrt/Windows.Devices.Bluetooth.Advertisement.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>

#include <vector>

#include "proximity.h"

using namespace winrt;
using namespace winrt::Windows::Devices::Bluetooth::Advertisement;
using namespace winrt::Windows::Storage::Streams;

namespace {
constexpr uint16_t kAppleCompanyId = 0x004C;
}

struct BleScanner::Impl {
    BluetoothLEAdvertisementWatcher watcher{nullptr};
    event_token receivedToken{};
};

BleScanner::BleScanner() : impl_(std::make_unique<Impl>()) {}
BleScanner::~BleScanner() { Stop(); }

bool BleScanner::Start(HWND target, UINT message) {
    Stop();
    try {
        auto watcher = BluetoothLEAdvertisementWatcher();
        // Passive scanning: we only listen, never send scan requests (saves power).
        watcher.ScanningMode(BluetoothLEScanningMode::Passive);

        BluetoothLEManufacturerData filter;
        filter.CompanyId(kAppleCompanyId);
        DataWriter w;
        w.WriteByte(0x07);  // only "proximity pairing" messages
        filter.Data(w.DetachBuffer());
        watcher.AdvertisementFilter().Advertisement().ManufacturerData().Append(filter);

        impl_->receivedToken = watcher.Received(
            [target, message](BluetoothLEAdvertisementWatcher const&,
                              BluetoothLEAdvertisementReceivedEventArgs const& args) {
                try {
                    const int rssi = args.RawSignalStrengthInDBm();
                    for (auto const& md : args.Advertisement().GetManufacturerDataByCompanyId(kAppleCompanyId)) {
                        IBuffer buf = md.Data();
                        std::vector<uint8_t> bytes(buf.Length());
                        DataReader::FromBuffer(buf).ReadBytes(bytes);
                        if (auto s = ap::ParseProximityPairing(bytes.data(), bytes.size())) {
                            auto* p = new ap::Status(*s);
                            p->rssi = rssi;
                            if (!PostMessageW(target, message, 0, reinterpret_cast<LPARAM>(p))) delete p;
                        }
                    }
                } catch (...) {
                }
            });
        watcher.Start();
        impl_->watcher = watcher;
        return true;
    } catch (...) {
        impl_->watcher = nullptr;
        return false;
    }
}

void BleScanner::Stop() {
    if (!impl_->watcher) return;
    try {
        impl_->watcher.Received(impl_->receivedToken);
        impl_->watcher.Stop();
    } catch (...) {
    }
    impl_->watcher = nullptr;
}

bool BleScanner::IsRunning() const {
    if (!impl_->watcher) return false;
    try {
        return impl_->watcher.Status() == BluetoothLEAdvertisementWatcherStatus::Started ||
               impl_->watcher.Status() == BluetoothLEAdvertisementWatcherStatus::Created;
    } catch (...) {
        return false;
    }
}
