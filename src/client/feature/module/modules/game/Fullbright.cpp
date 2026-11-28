#include "pch.h"
#include "Fullbright.h"
#include "client/event/events/GammaEvent.h"

Fullbright::Fullbright()
    : Module("fullbright", L"Fullbright", L"Lights up the world by overriding the gamma option.", Module::GAME,
             Module::nokeybind) {
    listen<GammaEvent>(static_cast<EventListenerFunc>(&Fullbright::onGamma));
}

void Fullbright::onGamma(Event& evGeneric) {
    auto& ev = reinterpret_cast<GammaEvent&>(evGeneric);
    ev.getGamma() = 10.f;
}
