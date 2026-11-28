#include "pch.h"
#include "Keystrokes.h"
#include "HudText.h"
#include "client/Latite.h"
#include "client/input/Keyboard.h"
#include "client/event/events/ClickEvent.h"

namespace {
constexpr float labelSize = 18.f;
constexpr float keyWidth = 28.f;
constexpr float keyHeight = 26.f;
constexpr float keyGap = 4.f;
constexpr float keyRadius = 4.f;

bool isKeyDown(int key) {
    return Latite::getKeyboard().isKeyDown(key);
}

float brightness(d2d::Color const& color) {
    return color.r * 0.2126f + color.g * 0.7152f + color.b * 0.0722f;
}
}

Keystrokes::Keystrokes()
    : HUDModule("keystrokes", L"Keystrokes", L"Shows movement, jump and mouse buttons.", Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background around the keys.", plate);

    // Plate specs stay visible but greyed out until the plate is turned on.
    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the key labels.", textColor);
    addSetting("bold", L"Bold text", L"Draw the key labels in a heavier weight.", bold);
    addSetting("keyColor", L"Key colour", L"Fill of keys that are not pressed.", keyColor);
    addSetting("pressedColor", L"Pressed colour", L"Fill of keys while they are held.", pressedColor);
    addSetting("showSpace", L"Show space bar", L"Show the space bar below the movement keys.", showSpace);
    addSetting("showMouse", L"Show mouse buttons", L"Show LMB and RMB below the keyboard keys.", showMouse);
    addSetting("textOutput", L"Text Output",
               L"How each key label is written. Variables: {key}, {pressed}", textOutput);

    addSyncThemeSetting();
}

void Keystrokes::onInit() {
    // Watch mouse state even while a menu is open, so the HUD does not stick
    // when a button is released over the interface.
    listen<ClickEvent>(static_cast<EventListenerFunc>(&Keystrokes::onClick), true, 5);
}

void Keystrokes::onEnable() {
    // The module was not listening while disabled, so start clean rather than
    // showing a button that was held before it was enabled.
    mouseLeft = false;
    mouseRight = false;
}

void Keystrokes::onClick(Event& evGeneric) {
    auto& ev = reinterpret_cast<ClickEvent&>(evGeneric);

    switch (ev.getClickType()) {
    case ClickEvent::ClickType::Left:
        mouseLeft = ev.isDown() != 0;
        break;
    case ClickEvent::ClickType::Right:
        mouseRight = ev.isDown() != 0;
        break;
    default:
        break;
    }
}

void Keystrokes::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    (void)isDefault;
    (void)inEditor;

    const auto font = std::get<BoolValue>(bold) ? Renderer::FontSelection::PrimaryBold
                                                : Renderer::FontSelection::PrimaryRegular;
    const bool drawPlate = std::get<BoolValue>(plate);
    const bool showSpaceRow = std::get<BoolValue>(showSpace);
    const bool showMouseRow = std::get<BoolValue>(showMouse);
    const int rows = 2 + (showSpaceRow ? 1 : 0) + (showMouseRow ? 1 : 0);

    const float contentWidth = keyWidth * 3.f + keyGap * 2.f;
    const float contentHeight = keyHeight * static_cast<float>(rows) + keyGap * static_cast<float>(rows - 1);
    const float padX = drawPlate ? 7.f : 0.f;
    const float padY = drawPlate ? 6.f : 0.f;

    d2d::Rect box { 0.f, 0.f, contentWidth + padX * 2.f, contentHeight + padY * 2.f };
    if (drawPlate) {
        d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
        fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
        ctx.fillRoundedRectangle(box, fill, 5.f);
    }

    const d2d::Color labelColor = std::get<ColorValue>(textColor).getMainColor();
    const d2d::Color keyFill = std::get<ColorValue>(keyColor).getMainColor();
    const d2d::Color pressedFill = std::get<ColorValue>(pressedColor).getMainColor();
    const float wideKey = (contentWidth - keyGap) * 0.5f;
    int nextRow = 2;

    auto rowTop = [&](int row) {
        return padY + static_cast<float>(row) * (keyHeight + keyGap);
    };

    auto drawKey = [&](float x, int row, float width, std::wstring const& label, bool down) {
        d2d::Rect key { x, rowTop(row), x + width, rowTop(row) + keyHeight };
        const std::wstring formatted = hudtext::format(
            std::get<TextValue>(textOutput).str,
            { { L"key", label }, { L"pressed", down ? L"1" : L"0" } });

        ctx.fillRoundedRectangle(key, down ? pressedFill : keyFill, keyRadius);

        d2d::Color border = down ? pressedFill : labelColor;
        border.a *= down ? 0.90f : 0.22f;
        ctx.drawRoundedRectangle(key, border, keyRadius, 1.f, DrawUtil::OutlinePosition::Inside);

        // Auto-contrast the label on a bright pressed key, so the default
        // white pressed fill does not turn the white label invisible.
        d2d::Color keyLabel = labelColor;
        if (down && brightness(pressedFill) > 0.60f) {
            keyLabel = d2d::Color(0.04f, 0.04f, 0.04f, 0.95f);
        }

        ctx.drawText(key, formatted, keyLabel, font, labelSize, DWRITE_TEXT_ALIGNMENT_CENTER,
                     DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    };

    // W sits over S in the middle column.
    drawKey(padX + keyWidth + keyGap, 0, keyWidth, L"W", isKeyDown('W'));

    drawKey(padX, 1, keyWidth, L"A", isKeyDown('A'));
    drawKey(padX + keyWidth + keyGap, 1, keyWidth, L"S", isKeyDown('S'));
    drawKey(padX + (keyWidth + keyGap) * 2.f, 1, keyWidth, L"D", isKeyDown('D'));

    if (showSpaceRow) {
        drawKey(padX, nextRow++, contentWidth, L"SPACE", isKeyDown(VK_SPACE));
    }

    if (showMouseRow) {
        drawKey(padX, nextRow, wideKey, L"LMB", mouseLeft);
        drawKey(padX + wideKey + keyGap, nextRow, wideKey, L"RMB", mouseRight);
    }

    rect.right = rect.left + box.right;
    rect.bottom = rect.top + box.bottom;

    ctx.flush();
}
