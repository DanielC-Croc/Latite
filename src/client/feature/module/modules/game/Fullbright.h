#pragma once
#include "client/feature/module/Module.h"

// Overrides the game's gamma option so the world is fully lit.
class Fullbright : public Module {
public:
    Fullbright();

private:
    void onGamma(Event& ev);
};
