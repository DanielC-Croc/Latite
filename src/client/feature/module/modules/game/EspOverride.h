#pragma once

// What ESP asks another module to do while it is enabled. The module keeps its
// own settings; this only replaces them for as long as ESP passes active.
struct EspOverride {
    bool active = false;
    bool throughWalls = false;
    bool showInvisible = false;
    bool playersOnly = true;
};
