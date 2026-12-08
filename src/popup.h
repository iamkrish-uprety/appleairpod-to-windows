// Small Mac/iPhone-style card shown in the bottom-right corner with the
// battery of the left pod, right pod and case.
#pragma once
#include <windows.h>

#include <functional>
#include <optional>
#include <string>

struct PopupView {
    std::wstring title;     // device / model name
    std::wstring subtitle;  // connection state
    std::optional<int> left, right, caseBattery;
    bool leftCharging = false, rightCharging = false, caseCharging = false;
    bool singleUnit = false;  // AirPods Max: one battery only
};

class Popup {
public:
    bool Create(HINSTANCE inst, std::function<void()> onClick);
    void Show(const PopupView& view);
    void Update(const PopupView& view);  // only repaints if visible
    void Hide();
    bool IsVisible() const;

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    void Paint(HDC dc, const RECT& rc);
    int S(int v) const { return MulDiv(v, dpi_, 96); }

    HWND hwnd_ = nullptr;
    PopupView view_;
    std::function<void()> onClick_;
    UINT dpi_ = 96;
    bool tracking_ = false;
};
