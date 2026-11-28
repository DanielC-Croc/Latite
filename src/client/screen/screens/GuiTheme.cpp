#include "pch.h"
#include "GuiTheme.h"

namespace {
    struct RawPreset {
        d2d::Color panel;
        d2d::Color sidebar;
        d2d::Color card;
        d2d::Color dropdown;
        d2d::Color outline;
        d2d::Color text;
        d2d::Color track;
    };

    // Neutral greys only: the accent stays the single source of colour.
    const std::array<RawPreset, 4>& presets() {
        static const std::array<RawPreset, 4> value = {
            RawPreset { // Slate (default)
                        d2d::Color::RGB(0x14, 0x15, 0x18, 0xF2), d2d::Color::RGB(0x0E, 0x0F, 0x12, 0xD8),
                        d2d::Color::RGB(0x22, 0x24, 0x29, 0xE0), d2d::Color::RGB(0x1B, 0x1D, 0x21, 0xF7),
                        d2d::Color::RGB(0xFF, 0xFF, 0xFF, 0x14), d2d::Color::RGB(0xEC, 0xEF, 0xF4, 0xFF),
                        d2d::Color::RGB(0xFF, 0xFF, 0xFF, 0x1A) },
            RawPreset { // Graphite
                        d2d::Color::RGB(0x1B, 0x1B, 0x1C, 0xF2), d2d::Color::RGB(0x15, 0x15, 0x16, 0xD8),
                        d2d::Color::RGB(0x27, 0x27, 0x29, 0xE0), d2d::Color::RGB(0x21, 0x21, 0x23, 0xF7),
                        d2d::Color::RGB(0xFF, 0xFF, 0xFF, 0x10), d2d::Color::RGB(0xF0, 0xEF, 0xEC, 0xFF),
                        d2d::Color::RGB(0xFF, 0xFF, 0xFF, 0x18) },
            RawPreset { // Midnight (cool)
                        d2d::Color::RGB(0x10, 0x13, 0x1C, 0xF2), d2d::Color::RGB(0x0B, 0x0D, 0x14, 0xD8),
                        d2d::Color::RGB(0x19, 0x1E, 0x2A, 0xE0), d2d::Color::RGB(0x14, 0x18, 0x22, 0xF7),
                        d2d::Color::RGB(0xA9, 0xC0, 0xFF, 0x16), d2d::Color::RGB(0xE6, 0xEB, 0xF7, 0xFF),
                        d2d::Color::RGB(0xA9, 0xC0, 0xFF, 0x1A) },
            RawPreset { // Porcelain (light)
                        d2d::Color::RGB(0xF4, 0xF4, 0xF6, 0xF4), d2d::Color::RGB(0xE8, 0xE8, 0xEC, 0xE4),
                        d2d::Color::RGB(0xFF, 0xFF, 0xFF, 0xF0), d2d::Color::RGB(0xFA, 0xFA, 0xFC, 0xFA),
                        d2d::Color::RGB(0x00, 0x00, 0x00, 0x1C), d2d::Color::RGB(0x14, 0x16, 0x1A, 0xFF),
                        d2d::Color::RGB(0x00, 0x00, 0x00, 0x14) },
        };
        return value;
    }
}

std::vector<std::wstring> GuiTheme::presetNames() {
    return { L"Slate", L"Graphite", L"Midnight", L"Porcelain" };
}

GuiTheme GuiTheme::preset(int index) {
    const auto& raw = presets()[static_cast<size_t>(std::clamp(index, 0, static_cast<int>(presets().size()) - 1))];

    GuiTheme theme {};
    theme.panel = raw.panel;
    theme.sidebar = raw.sidebar;
    theme.card = raw.card;
    theme.dropdown = raw.dropdown;
    theme.outline = raw.outline;
    theme.text = raw.text;
    theme.track = raw.track;
    theme.hover = raw.text.asAlpha(alphaHover);
    theme.thumb = raw.text.asAlpha(0.62f);
    theme.textMuted = raw.text;
    return theme;
}

void GuiTheme::apply(int presetIndex, d2d::Color accentColor) {
    *this = preset(presetIndex);
    this->accent = accentColor;
}
