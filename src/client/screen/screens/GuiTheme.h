#pragma once

// Every colour, radius, alpha and spacing value the ClickGUI uses. Values are
// expressed at a 1920x1080 reference and multiplied by the screen scale, so the
// UI keeps its proportions instead of stretching with the window.
struct GuiTheme {
    struct Preset {
        std::wstring name;
        d2d::Color panel;
        d2d::Color sidebar;
        d2d::Color card;
        d2d::Color dropdown;
        d2d::Color hover;
        d2d::Color outline;
        d2d::Color text;
        d2d::Color textMuted;
        d2d::Color track;
        d2d::Color thumb;
    };

    // Static spacing scale (reference pixels, already multiplied by the scale).
    static constexpr float spaceXs = 6.f;
    static constexpr float spaceSm = 10.f;
    static constexpr float spaceMd = 16.f;

    static constexpr float panelRadius = 16.f;
    static constexpr float cardRadius = 10.f;
    static constexpr float controlRadius = 6.f;

    // Fixed control heights in reference pixels.
    static constexpr float toolbarHeight = 42.f;
    static constexpr float tileHeightList = 52.f;
    static constexpr float tileHeightGrid = 64.f;

    static constexpr float headerTextSize = 15.f;

    // Text alphas: one ramp, so hierarchy stays consistent everywhere.
    static constexpr float alphaText = 1.f;
    static constexpr float alphaTextMuted = 0.62f;
    static constexpr float alphaTextDescription = 0.52f;
    static constexpr float alphaTextDisabled = 0.32f;

    // Accent is used only for three things: the selected row, enabled toggles
    // and the focused caret.
    static constexpr float alphaAccentFill = 0.22f;
    static constexpr float alphaAccentLine = 0.92f;

    static constexpr float alphaHover = 0.055f;

    // Easing.
    static constexpr float easeHover = 18.f;
    static constexpr float easePanel = 14.f;
    static constexpr float easeCollapse = 16.f;

    d2d::Color panel {};
    d2d::Color sidebar {};
    d2d::Color card {};
    d2d::Color dropdown {};
    d2d::Color hover {};
    d2d::Color outline {};
    d2d::Color text {};
    d2d::Color textMuted {};
    d2d::Color track {};
    d2d::Color thumb {};
    d2d::Color accent {};

    // Mixes two colours; used for hover fades.
    static d2d::Color Mix(d2d::Color a, d2d::Color b, float t) {
        return d2d::Color(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t,
                          a.a + (b.a - a.a) * t);
    }

    static std::vector<std::wstring> presetNames();

    static GuiTheme preset(int index);

    // Populates the colour fields from the settings.
    void apply(int presetIndex, d2d::Color accentColor);

    GuiTheme() = default;

    [[nodiscard]] d2d::Color textAt(float alpha) const { return text.asAlpha(text.a * alpha); }

    [[nodiscard]] d2d::Color mutedAt(float alpha) const { return textMuted.asAlpha(alpha); }
};
