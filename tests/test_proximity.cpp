// Build & run: g++ -std=c++17 -Isrc tests/test_proximity.cpp -o test && ./test
#include "proximity.h"
#include <cstdio>
#include <cstdlib>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

int main() {
    // AirPods Pro 2, left pod broadcasting (bit5), left=80% right=90%, case=60%,
    // case charging, left in ear (bit1), right in ear (bit3).
    const uint8_t pkt1[] = {0x07, 0x19, 0x01, 0x14, 0x20, 0x2A, 0x98, 0x46, 0x00,
                            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    auto s = ap::ParseProximityPairing(pkt1, sizeof(pkt1));
    CHECK(s.has_value());
    CHECK(s->modelId == 0x2014);
    CHECK(ap::FindModel(s->modelId) != nullptr);
    CHECK(*s->left == 80);
    CHECK(*s->right == 90);
    CHECK(*s->caseBattery == 60);
    CHECK(s->caseCharging && !s->leftCharging && !s->rightCharging);
    CHECK(s->leftInEar && s->rightInEar && s->InEarCount() == 2);
    CHECK(s->lidOpen);

    // Same pods, now RIGHT pod broadcasting (bit5 clear): nibbles swap meaning.
    // cur(low)=right=90, other(high)=left=80; right charging (bit0), case unknown.
    const uint8_t pkt2[] = {0x07, 0x19, 0x01, 0x14, 0x20, 0x02, 0x89, 0x1F, 0x08};
    s = ap::ParseProximityPairing(pkt2, sizeof(pkt2));
    CHECK(s.has_value());
    CHECK(*s->left == 80 && *s->right == 90);
    CHECK(!s->caseBattery.has_value());
    CHECK(s->rightCharging && !s->leftCharging);
    CHECK(s->rightInEar && !s->leftInEar);
    CHECK(!s->lidOpen);

    // Rejections: wrong type, too short, non-audio model.
    const uint8_t bad1[] = {0x10, 0x05, 0x01, 0x14, 0x20, 0, 0, 0, 0};
    const uint8_t bad2[] = {0x07, 0x19, 0x01};
    const uint8_t bad3[] = {0x07, 0x19, 0x01, 0x14, 0x55, 0, 0, 0, 0};
    CHECK(!ap::ParseProximityPairing(bad1, sizeof(bad1)));
    CHECK(!ap::ParseProximityPairing(bad2, sizeof(bad2)));
    CHECK(!ap::ParseProximityPairing(bad3, sizeof(bad3)));
    CHECK(!ap::ParseProximityPairing(nullptr, 0));

    if (failures == 0) std::printf("All proximity parser tests passed.\n");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
