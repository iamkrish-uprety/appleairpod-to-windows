// Parser for Apple "Proximity Pairing" BLE advertisements (manufacturer
// data, company id 0x004C, message type 0x07). AirPods and Beats broadcast
// these constantly while out of the case / while the case lid is open.
// Pure C++, no Windows dependencies, so it can be unit-tested anywhere.
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>

namespace ap {

struct Status {
    uint16_t modelId = 0;
    std::optional<int> left, right, caseBattery;  // percent (0..100), nullopt = unknown
    bool leftCharging = false, rightCharging = false, caseCharging = false;
    bool leftInEar = false, rightInEar = false;
    bool bothInCase = false;
    bool lidOpen = false;  // heuristic, only used as a hint
    int rssi = -127;

    int InEarCount() const { return (leftInEar ? 1 : 0) + (rightInEar ? 1 : 0); }
};

struct ModelInfo {
    uint16_t id;
    const wchar_t* name;
    bool singleUnit;  // headphones without left/right/case (e.g. AirPods Max)
};

inline const ModelInfo* FindModel(uint16_t id) {
    static const ModelInfo kModels[] = {
        {0x2002, L"AirPods (1st gen)", false},
        {0x200F, L"AirPods (2nd gen)", false},
        {0x2013, L"AirPods (3rd gen)", false},
        {0x2019, L"AirPods 4", false},
        {0x201B, L"AirPods 4 (ANC)", false},
        {0x200E, L"AirPods Pro", false},
        {0x2014, L"AirPods Pro 2", false},
        {0x2024, L"AirPods Pro 2 (USB-C)", false},
        {0x200A, L"AirPods Max", true},
        {0x201F, L"AirPods Max (USB-C)", true},
        {0x200B, L"Powerbeats Pro", false},
        {0x2012, L"Beats Fit Pro", false},
        {0x2011, L"Beats Studio Buds", false},
    };
    for (const auto& m : kModels)
        if (m.id == id) return &m;
    return nullptr;
}

inline std::optional<int> NibbleToPercent(uint8_t v) {
    if (v <= 10) return v * 10;
    return std::nullopt;  // 0xF = not available
}

// `d` is the manufacturer data payload WITHOUT the 2-byte company id.
inline std::optional<Status> ParseProximityPairing(const uint8_t* d, size_t n) {
    // byte 0: type (0x07), byte 1: remaining length, byte 2: prefix,
    // bytes 3-4: model id (LE), 5: status, 6: pod batteries,
    // 7: charging flags (hi) + case battery (lo), 8: lid indicator
    if (d == nullptr || n < 9 || d[0] != 0x07 || d[1] < 7) return std::nullopt;

    Status s;
    s.modelId = static_cast<uint16_t>(d[3] | (d[4] << 8));
    if ((s.modelId & 0xFF00) != 0x2000) return std::nullopt;  // not an audio product

    const uint8_t status = d[5];
    const uint8_t pods = d[6];
    const uint8_t flags = d[7];
    const uint8_t lid = d[8];

    // Bit 5 set: the broadcasting pod is the left one ("current" = low nibble).
    const bool leftIsCurrent = (status & 0x20) != 0;
    const uint8_t cur = pods & 0x0F, other = (pods >> 4) & 0x0F;
    s.left = NibbleToPercent(leftIsCurrent ? cur : other);
    s.right = NibbleToPercent(leftIsCurrent ? other : cur);
    s.caseBattery = NibbleToPercent(flags & 0x0F);

    const uint8_t chg = (flags >> 4) & 0x0F;
    s.leftCharging = (chg & (leftIsCurrent ? 0x01 : 0x02)) != 0;
    s.rightCharging = (chg & (leftIsCurrent ? 0x02 : 0x01)) != 0;
    s.caseCharging = (chg & 0x04) != 0;

    const bool curInEar = (status & 0x02) != 0;
    const bool otherInEar = (status & 0x08) != 0;
    s.leftInEar = leftIsCurrent ? curInEar : otherInEar;
    s.rightInEar = leftIsCurrent ? otherInEar : curInEar;
    s.bothInCase = (status & 0x04) != 0;
    s.lidOpen = (lid & 0x08) == 0;
    return s;
}

}  // namespace ap
