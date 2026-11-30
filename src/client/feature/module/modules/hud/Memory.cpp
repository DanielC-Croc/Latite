#include "pch.h"
#include "Memory.h"
#include "HudText.h"

#include <windows.h>
#include <psapi.h>

namespace {
    using ProcessMemoryInfoFn = BOOL(WINAPI*)(HANDLE, PROCESS_MEMORY_COUNTERS*, DWORD);

    // K32GetProcessMemoryInfo lives in kernel32 on Windows 7 and later, so it
    // can be resolved at runtime and no psapi.lib import is needed.
    ProcessMemoryInfoFn processMemoryInfo() {
        static ProcessMemoryInfoFn fn = [] {
            HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
            if (!kernel32) return static_cast<ProcessMemoryInfoFn>(nullptr);
            return reinterpret_cast<ProcessMemoryInfoFn>(
                reinterpret_cast<void*>(GetProcAddress(kernel32, "K32GetProcessMemoryInfo")));
        }();
        return fn;
    }

    double toMegabytes(std::size_t bytes) {
        return static_cast<double>(bytes) / (1024.0 * 1024.0);
    }

    std::wstring megabytes(std::size_t bytes) {
        return std::format(L"{:.0f}", toMegabytes(bytes));
    }
}

Memory::Memory()
    : HUDModule("memory", L"Memory", L"Shows memory usage.", Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the readout.", plate);

    // Plate specs stay visible but greyed out until the plate is turned on.
    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the readout.", textColor);
    addSetting("bold", L"Bold text", L"Draw the readout in a heavier weight.", bold);
    addSetting("textOutput", L"Text Output",
               L"How the memory is written. Variables: {process}, {used}, {total}, {percent}", textOutput);

    addSyncThemeSetting();
}

void Memory::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    const auto& pattern = std::get<TextValue>(textOutput).str;

    std::wstring processText = L"--";
    if (ProcessMemoryInfoFn fn = processMemoryInfo()) {
        PROCESS_MEMORY_COUNTERS counters {};
        counters.cb = sizeof(counters);
        if (fn(GetCurrentProcess(), &counters, sizeof(counters))) {
            processText = megabytes(counters.WorkingSetSize);
        }
    }

    std::wstring usedText = L"--";
    std::wstring totalText = L"--";
    std::wstring percentText = L"--";
    MEMORYSTATUSEX status {};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status)) {
        usedText = megabytes(static_cast<std::size_t>(status.ullTotalPhys - status.ullAvailPhys));
        totalText = megabytes(static_cast<std::size_t>(status.ullTotalPhys));
        percentText = std::format(L"{:.0f}", static_cast<double>(status.dwMemoryLoad));
    }

    const std::wstring text = hudtext::format(pattern, { { L"process", processText },
                                                         { L"used", usedText },
                                                         { L"total", totalText },
                                                         { L"percent", percentText } });
    if (text.empty()) {
        rect.right = rect.left;
        rect.bottom = rect.top;
        return;
    }

    const auto font = std::get<BoolValue>(bold) ? Renderer::FontSelection::PrimaryBold
                                                : Renderer::FontSelection::PrimaryRegular;

    constexpr float textSize = 22.f;
    const bool drawPlate = std::get<BoolValue>(plate);
    const float padX = drawPlate ? 7.f : 0.f;
    const float padY = drawPlate ? 3.f : 0.f;

    const Vec2 measured = ctx.getTextSize(text, font, textSize, false);
    d2d::Rect box { 0.f, 0.f, measured.x + padX * 2.f, measured.y + padY * 2.f };

    if (drawPlate) {
        d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
        fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
        ctx.fillRoundedRectangle(box, fill, 5.f);
    }

    ctx.drawText(box, text, std::get<ColorValue>(textColor).getMainColor(), font, textSize,
                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

    rect.right = rect.left + box.right;
    rect.bottom = rect.top + box.bottom;

    ctx.flush();
}
