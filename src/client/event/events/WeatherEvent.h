#pragma once
#include "client/event/Event.h"
#include "util/Crypto.h"
#include <optional>

class WeatherEvent : public Event {
public:
    static const uint32_t hash = TOHASH(WeatherEvent);

    WeatherEvent() {}

    void setShowWeather(bool showWeather) { this->showWeather = showWeather; }

    bool shouldShowWeather() { return showWeather; }

    // Forced weather is applied after Dimension::tick so the game cannot
    // immediately overwrite it with its own weather cycle.
    void setForcedWeather(float rain, float thunder) {
        forcedRain = rain;
        forcedThunder = thunder;
    }

    [[nodiscard]] bool hasForcedWeather() const { return forcedRain.has_value() && forcedThunder.has_value(); }
    [[nodiscard]] float getForcedRain() const { return forcedRain.value_or(0.f); }
    [[nodiscard]] float getForcedThunder() const { return forcedThunder.value_or(0.f); }

protected:
    bool showWeather = true;
    std::optional<float> forcedRain;
    std::optional<float> forcedThunder;
};
