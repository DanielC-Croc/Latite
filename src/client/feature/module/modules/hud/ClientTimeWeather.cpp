#include "pch.h"
#include "ClientTimeWeather.h"
#include "client/Latite.h"
#include "client/event/events/FogColorEvent.h"
#include "client/event/events/GetTimeEvent.h"
#include "client/event/events/WeatherEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/world/level/Dimension.h"
#include "mc/common/world/Weather.h"
#include <cmath>
#include <ctime>
#include <sstream>

namespace {
std::wstring formatClock(int hour, int minute, bool use24Hour) {
    std::wstring suffix;

    if (!use24Hour) {
        suffix = hour >= 12 ? L" PM" : L" AM";
        hour %= 12;
        if (hour == 0) hour = 12;
    }

    std::wstringstream wss;
    wss << hour << L":" << (minute < 10 ? L"0" : L"") << minute << suffix;
    return wss.str();
}

std::wstring currentClock(bool use24Hour) {
    const std::time_t now = std::time(nullptr);
    std::tm local {};
    if (localtime_s(&local, &now) != 0) return L"--:--";

    return formatClock(local.tm_hour, local.tm_min, use24Hour);
}

std::wstring currentWeather() {
    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client) return L"Clear";

    SDK::LocalPlayer* player = client->getLocalPlayer();
    if (!player) return L"Clear";

    // The dimension and weather pointers come from the game, so treat them as
    // suspect: a bad read inside the HUD render would silently kill the draw.
    SDK::Dimension* dimension = player->dimension.get();
    if (!dimension || IsBadReadPtr(dimension, 0x10)) return L"Clear";

    SDK::Weather* weather = dimension->weather;
    if (!weather || IsBadReadPtr(weather, 0x50)) return L"Clear";

    auto const& data = weather->data;
    if (!std::isfinite(data.rain) || !std::isfinite(data.thunder)) return L"Clear";

    if (data.thunder > 0.2f) return L"Thunder";
    if (data.rain > 0.2f) return L"Rain";
    return L"Clear";
}

// Dimension::getTimeOfDay uses the game's clock-time scale: 0 = noon,
// 0.25 = sunset, 0.5 = midnight, 0.75 = sunrise. Map the 0-23 hour slider onto
// that scale so forcing 12:00 produces a noon sky.
float gameTimeFromHour(float hour) {
    return std::fmod(hour - 12.f + 24.f, 24.f) / 24.f;
}
}

ClientTimeWeather::ClientTimeWeather()
    : HUDModule("clienttimeweather", L"Client Time & Weather",
                L"Shows your local time and the current weather.", Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the text.", plate);

    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the text.", textColor);
    addSetting("bold", L"Bold text", L"Draw the text in a heavier weight.", bold);
    addSetting("use24Hour", L"24-hour clock", L"Show the time as 15:42 instead of 3:42 PM.", use24Hour);

    // Show HUD group.
    addSetting("showHud", L"Show HUD", L"Show the client time and weather.", showHud);
    Setting::Condition hudCondition("showHud");
    addSetting("showTime", L"Show time", L"Show the time in the HUD.", showTime, hudCondition);
    addSetting("showWeather", L"Show weather", L"Show the weather in the HUD.", showWeather, hudCondition);

    // Force Client group. Forcing always shows its own values, even when the
    // normal HUD is hidden.
    addSetting("force", L"Force Client",
               L"Show and apply the forced time and weather below instead of the real ones.", force);
    Setting::Condition forceCondition("force");

    addSliderSetting("forcedHour", L"Time", L"Hour of the day to force (0-23).", forcedHour, FloatValue(0.f),
                     FloatValue(23.f), FloatValue(1.f), forceCondition);

    forcedWeather.addEntry({ 0, L"Clear" });
    forcedWeather.addEntry({ 1, L"Rain" });
    forcedWeather.addEntry({ 2, L"Thunder" });
    addEnumSetting("forcedWeather", L"Weather", L"Weather to force.", forcedWeather, forceCondition);

    // Sky colour override. This is independent of Force Client so the sky can
    // be recoloured without changing the time or weather.
    addSetting("setFogColor", L"Change sky colour", L"Override the fog and sky colour.", setFogColor);
    Setting::Condition fogCondition("setFogColor");
    addSetting("fogColor", L"Sky colour", L"Colour used for the sky and fog.", fogColor, fogCondition);

    addSyncThemeSetting();

    listen<GetTimeEvent>((EventListenerFunc)&ClientTimeWeather::onTime);
    listen<WeatherEvent>((EventListenerFunc)&ClientTimeWeather::onWeather);
    listen<FogColorEvent>((EventListenerFunc)&ClientTimeWeather::onFogColor);
}

void ClientTimeWeather::onTime(Event& evGeneric) {
    if (!std::get<BoolValue>(force)) return;

    auto& ev = reinterpret_cast<GetTimeEvent&>(evGeneric);
    const float hour = std::clamp(static_cast<float>(std::get<FloatValue>(forcedHour)), 0.f, 23.f);
    ev.setTime(gameTimeFromHour(hour));
}

void ClientTimeWeather::onWeather(Event& evGeneric) {
    if (!std::get<BoolValue>(force)) return;

    auto& ev = reinterpret_cast<WeatherEvent&>(evGeneric);

    switch (forcedWeather.getSelectedKey()) {
    case 2: // Thunder
        ev.setForcedWeather(1.f, 1.f);
        break;
    case 1: // Rain
        ev.setForcedWeather(1.f, 0.f);
        break;
    default: // Clear
        ev.setForcedWeather(0.f, 0.f);
        break;
    }
}

void ClientTimeWeather::onFogColor(Event& evGeneric) {
    if (!std::get<BoolValue>(setFogColor)) return;

    auto& ev = reinterpret_cast<FogColorEvent&>(evGeneric);
    const auto col = std::get<ColorValue>(fogColor).getMainColor();
    ev.setColor(col.r, col.g, col.b);
}

void ClientTimeWeather::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    const bool forcing = std::get<BoolValue>(force);
    const bool normal = std::get<BoolValue>(showHud);

    if (!forcing && !normal) {
        rect.right = rect.left;
        rect.bottom = rect.top;
        return;
    }

    const bool use24Hour = std::get<BoolValue>(this->use24Hour);

    std::wstring time;
    std::wstring weather;

    if (forcing) {
        const int hour = std::clamp(static_cast<int>(std::lround(static_cast<float>(
                                        std::get<FloatValue>(forcedHour)))),
                                    0, 23);
        time = formatClock(hour, 0, use24Hour);
        weather = forcedWeather.getSelectedName();
    } else {
        if (std::get<BoolValue>(showTime)) time = currentClock(use24Hour);
        if (std::get<BoolValue>(showWeather)) weather = currentWeather();
    }

    if (time.empty() && weather.empty()) {
        rect.right = rect.left;
        rect.bottom = rect.top;
        return;
    }

    std::wstring text = time;
    if (!time.empty() && !weather.empty()) text += L"  \u00b7  ";
    text += weather;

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
