#include "pch.h"
#include "EffectTimer.h"
#include "HudText.h"
#include "client/Latite.h"
#include "client/event/events/PacketReceiveEvent.h"
#include "client/event/events/TickEvent.h"
#include "mc/common/client/renderer/TexturePtr.h"

namespace {
// Bedrock's MobEffectPacket is 0x1C. The handler hook dispatches every packet
// to PacketReceiveEvent; the SDK has no MobEffectPacket class, so the payload
// is read with the runtime member order used by the game's packet object.
constexpr uint8_t mobEffectPacketId = 0x1C;
constexpr float textSize = 22.f;

struct MobEffectLayoutA : SDK::Packet {
    uint64_t runtimeId;
    int32_t durationTicks;
    uint8_t eventId;
    int32_t effectId;
    int32_t amplifier;
    bool particles;
    bool ambient;
    int64_t tick;
};

// Wire-order fallback if the compiler order above is not the runtime order.
struct MobEffectLayoutB : SDK::Packet {
    uint64_t runtimeId;
    uint8_t eventId;
    int32_t effectId;
    int32_t amplifier;
    bool particles;
    int32_t durationTicks;
    int64_t tick;
    bool ambient;
};

const wchar_t* effectName(int id) {
    switch (id) {
    case 1: return L"Speed";
    case 2: return L"Slowness";
    case 3: return L"Haste";
    case 4: return L"Mining Fatigue";
    case 5: return L"Strength";
    case 6: return L"Instant Health";
    case 7: return L"Instant Damage";
    case 8: return L"Jump Boost";
    case 9: return L"Nausea";
    case 10: return L"Regeneration";
    case 11: return L"Resistance";
    case 12: return L"Fire Resistance";
    case 13: return L"Water Breathing";
    case 14: return L"Invisibility";
    case 15: return L"Blindness";
    case 16: return L"Night Vision";
    case 17: return L"Hunger";
    case 18: return L"Weakness";
    case 19: return L"Poison";
    case 20: return L"Wither";
    case 21: return L"Health Boost";
    case 22: return L"Absorption";
    case 23: return L"Saturation";
    case 24: return L"Levitation";
    case 25: return L"Fatal Poison";
    case 26: return L"Conduit Power";
    case 27: return L"Slow Falling";
    case 28: return L"Bad Omen";
    case 29: return L"Hero of the Village";
    case 30: return L"Darkness";
    case 31: return L"Trial Omen";
    case 32: return L"Raid Omen";
    case 33: return L"Wind Charged";
    case 34: return L"Weaving";
    case 35: return L"Oozing";
    case 36: return L"Infested";
    default: return L"Effect";
    }
}

const char* effectTexture(int id) {
    switch (id) {
    case 1: return "textures/ui/speed_effect";
    case 2: return "textures/ui/slowness_effect";
    case 3: return "textures/ui/haste_effect";
    case 4: return "textures/ui/mining_fatigue_effect";
    case 5: return "textures/ui/strength_effect";
    case 6: return "textures/ui/instant_health_effect";
    case 7: return "textures/ui/instant_damage_effect";
    case 8: return "textures/ui/jump_boost_effect";
    case 9: return "textures/ui/nausea_effect";
    case 10: return "textures/ui/regeneration_effect";
    case 11: return "textures/ui/resistance_effect";
    case 12: return "textures/ui/fire_resistance_effect";
    case 13: return "textures/ui/water_breathing_effect";
    case 14: return "textures/ui/invisibility_effect";
    case 15: return "textures/ui/blindness_effect";
    case 16: return "textures/ui/night_vision_effect";
    case 17: return "textures/ui/hunger_effect";
    case 18: return "textures/ui/weakness_effect";
    case 19: return "textures/ui/poison_effect";
    case 20: return "textures/ui/wither_effect";
    case 21: return "textures/ui/health_boost_effect";
    case 22: return "textures/ui/absorption_effect";
    case 23: return "textures/ui/saturation_effect";
    case 24: return "textures/ui/levitation_effect";
    case 25: return "textures/ui/fatal_poison_effect";
    case 26: return "textures/ui/conduit_power_effect";
    case 27: return "textures/ui/slow_falling_effect";
    case 28: return "textures/ui/bad_omen_effect";
    case 29: return "textures/ui/hero_of_the_village_effect";
    case 30: return "textures/ui/darkness_effect";
    case 31: return "textures/ui/trial_omen_effect";
    case 32: return "textures/ui/raid_omen_effect";
    case 33: return "textures/ui/wind_charged_effect";
    case 34: return "textures/ui/weaving_effect";
    case 35: return "textures/ui/oozing_effect";
    case 36: return "textures/ui/infested_effect";
    default: return nullptr;
    }
}

std::wstring effectLevel(int amplifier) {
    static const wchar_t* roman[] = { L"I", L"II", L"III", L"IV", L"V", L"VI", L"VII", L"VIII", L"IX", L"X" };
    const int level = std::max(1, amplifier + 1);
    if (level <= 10) return roman[level - 1];
    return L"x" + std::to_wstring(level);
}

std::wstring formatDuration(int ticks) {
    if (ticks < 0) return L"\u221E";
    const int seconds = ticks / 20;
    const int minutes = seconds / 60;
    const int rest = seconds % 60;
    return std::to_wstring(minutes) + L":" + (rest < 10 ? L"0" : L"") + std::to_wstring(rest);
}

void drawEffectIcon(MCDrawUtil& dc, int effectId, float x, float y, float size) {
    const char* path = effectTexture(effectId);
    if (!path) return;

    SDK::TexturePtr texture {};
    dc.renderCtx->getTexture(&texture, SDK::ResourceLocation(path, 0), false);
    if (!texture.textureData) return;

    dc.drawImage(texture, { x, y }, { size, size }, d2d::Colors::WHITE);
}
}

EffectTimer::EffectTimer()
    : HUDModule("effecttimer", L"Effect Timer", L"Shows your active potion effects and how long they last.",
                Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the effects.", plate);

    // Plate specs stay visible but greyed out until the plate is turned on.
    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the effects.", textColor);
    addSetting("bold", L"Bold text", L"Draw the effects in a heavier weight.", bold);
    addSetting("showIcon", L"Show icon", L"Draw the effect icon next to each timer.", showIcon);

    Setting::Condition iconCondition("showIcon");
    iconCondition.hideWhenUnmet = false;
    addSliderSetting("iconSize", L"Icon size", L"Size of the effect icon in pixels.", iconSize, FloatValue(8.f),
                     FloatValue(64.f), FloatValue(1.f), iconCondition);
    addSetting("textOutput", L"Text Output",
               L"Applied to each active effect. Variables: {effect}, {level}, {duration}", textOutput);

    addSyncThemeSetting();
}

void EffectTimer::onInit() {
    // Keep tracking while disabled, so enabling the module shows effects that
    // were already active.
    listen<PacketReceiveEvent>(static_cast<EventListenerFunc>(&EffectTimer::onPacket), true);
    listen<TickEvent>(static_cast<EventListenerFunc>(&EffectTimer::onTick), true);
}

void EffectTimer::onPacket(Event& evGeneric) {
    auto& ev = reinterpret_cast<PacketReceiveEvent&>(evGeneric);
    SDK::Packet* packet = ev.getPacket();
    if (!packet) return;

    // Changing dimension clears the client's effects; do not carry stale
    // timers into the new world.
    if (static_cast<uint8_t>(packet->getID()) == 0x3D) {
        effects.clear();
        trackedRuntimeId = 0;
        return;
    }
    if (static_cast<uint8_t>(packet->getID()) != mobEffectPacketId) return;

    auto* player = SDK::ClientInstance::get()->getLocalPlayer();
    if (!player) return;

    auto* a = reinterpret_cast<MobEffectLayoutA*>(packet);
    if (a->runtimeId != player->getRuntimeID()) return;

    uint8_t event = a->eventId;
    int effectId = a->effectId;
    int amplifier = a->amplifier;
    int duration = a->durationTicks;

    if (event < 1 || event > 3) {
        auto* b = reinterpret_cast<MobEffectLayoutB*>(packet);
        event = b->eventId;
        effectId = b->effectId;
        amplifier = b->amplifier;
        duration = b->durationTicks;
    }

    if (event == 3) {
        effects.erase(effectId);
        return;
    }
    if (event != 1 && event != 2) return;
    if (effectId <= 0 || duration == 0) return;

    effects[effectId] = Effect { amplifier, duration };
}

void EffectTimer::onTick(Event&) {
    auto* player = SDK::ClientInstance::get()->getLocalPlayer();
    if (!player) {
        effects.clear();
        trackedRuntimeId = 0;
        return;
    }

    const uint64_t runtimeId = player->getRuntimeID();
    if (runtimeId != trackedRuntimeId) {
        effects.clear();
        trackedRuntimeId = runtimeId;
    }

    for (auto it = effects.begin(); it != effects.end();) {
        Effect& effect = it->second;
        if (effect.remainingTicks < 0) {
            ++it;
        } else if (--effect.remainingTicks <= 0) {
            it = effects.erase(it);
        } else {
            ++it;
        }
    }
}

void EffectTimer::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    std::vector<std::wstring> lines;
    if (effects.empty()) {
        lines.push_back(L"No active effects");
    } else {
        for (const auto& [id, effect] : effects) {
            lines.push_back(hudtext::format(
                std::get<TextValue>(textOutput).str,
                { { L"effect", effectName(id) },
                  { L"level", effectLevel(effect.amplifier) },
                  { L"duration", formatDuration(effect.remainingTicks) } }));
        }
    }

    const auto font = std::get<BoolValue>(bold) ? Renderer::FontSelection::PrimaryBold
                                                : Renderer::FontSelection::PrimaryRegular;
    const bool drawPlate = std::get<BoolValue>(plate);
    const float padX = drawPlate ? 7.f : 0.f;
    const float padY = drawPlate ? 3.f : 0.f;
    const bool canIcon = !effects.empty() && std::get<BoolValue>(showIcon);
    const float iconPx = std::clamp(static_cast<float>(std::get<FloatValue>(iconSize)), 8.f, 64.f);
    const float iconColumn = iconPx + 6.f;

    const bool hasText = std::any_of(lines.begin(), lines.end(), [](std::wstring const& line) { return !line.empty(); });
    if (!hasText && !canIcon) {
        rect.right = rect.left;
        rect.bottom = rect.top;
        backdropBox = {};
        backdropLineHeight = 0.f;
        mcBackdropDrawn = false;
        return;
    }

    if (ctx.isMinecraft()) {
        auto& dc = static_cast<MCDrawUtil&>(ctx);
        const float column = canIcon ? iconColumn : 0.f;
        float width = 0.f;
        float lineHeight = textSize;
        for (const auto& line : lines) {
            const Vec2 measured = dc.getTextSize(line, font, textSize, false);
            width = std::max(width, measured.x);
            lineHeight = std::max(lineHeight, measured.y);
        }
        if (canIcon) lineHeight = std::max(lineHeight, iconPx + 2.f);

        d2d::Rect box { 0.f, 0.f, column + width + padX * 2.f, lineHeight * static_cast<float>(lines.size()) + padY * 2.f };
        if (drawPlate) {
            d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
            fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
            dc.fillRoundedRectangle(box, fill, 5.f);
            dc.flush(false, true);
        }

        size_t iconIndex = 0;
        for (const auto& [id, effect] : effects) {
            if (canIcon) {
                drawEffectIcon(dc, id, padX,
                               padY + static_cast<float>(iconIndex) * lineHeight + (lineHeight - iconPx) / 2.f,
                               iconPx);
            }
            ++iconIndex;
        }

        for (size_t i = 0; i < lines.size(); ++i) {
            dc.drawText({ padX + column, padY + static_cast<float>(i) * lineHeight, box.right - padX,
                         padY + static_cast<float>(i + 1) * lineHeight },
                        lines[i], std::get<ColorValue>(textColor).getMainColor(), font, textSize,
                        DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        }

        rect.right = rect.left + box.right;
        rect.bottom = rect.top + box.bottom;
        mcBackdropDrawn = false;
        dc.flush();
        return;
    }

    const bool withIcon = mcBackdropDrawn && canIcon;
    const float column = withIcon ? iconColumn : 0.f;
    float width = 0.f;
    float lineHeight = textSize;
    for (const auto& line : lines) {
        const Vec2 measured = ctx.getTextSize(line, font, textSize, false);
        width = std::max(width, measured.x);
        lineHeight = std::max(lineHeight, measured.y);
    }
    if (withIcon) lineHeight = std::max(lineHeight, iconPx + 2.f);

    d2d::Rect box { 0.f, 0.f, column + width + padX * 2.f, lineHeight * static_cast<float>(lines.size()) + padY * 2.f };

    backdropBox = box;
    backdropLineHeight = lineHeight;
    backdropIconColumn = column;
    backdropIconSize = iconPx;

    if (drawPlate && !withIcon) {
        d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
        fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
        ctx.fillRoundedRectangle(box, fill, 5.f);
    }

    for (size_t i = 0; i < lines.size(); ++i) {
        ctx.drawText({ padX + column, padY + static_cast<float>(i) * lineHeight, box.right - padX,
                       padY + static_cast<float>(i + 1) * lineHeight },
                     lines[i], std::get<ColorValue>(textColor).getMainColor(), font, textSize,
                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    }

    rect.right = rect.left + box.right;
    rect.bottom = rect.top + box.bottom;
    mcBackdropDrawn = false;

    ctx.flush();
}

void EffectTimer::renderMcBackdrop(MCDrawUtil& dc) {
    mcBackdropDrawn = false;
    if (effects.empty() || !std::get<BoolValue>(showIcon)) return;
    if (backdropBox.getWidth() <= 0.f || backdropLineHeight <= 0.f) return;

    if (std::get<BoolValue>(plate)) {
        d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
        fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
        dc.fillRoundedRectangle(backdropBox, fill, 5.f);
        // Flush the batched plate before the icons so it cannot cover them.
        dc.flush(false, true);
    }

    const float padX = std::get<BoolValue>(plate) ? 7.f : 0.f;
    const float padY = std::get<BoolValue>(plate) ? 3.f : 0.f;
    size_t i = 0;
    for (const auto& [id, effect] : effects) {
        drawEffectIcon(dc, id, padX,
                       padY + static_cast<float>(i) * backdropLineHeight +
                           (backdropLineHeight - backdropIconSize) / 2.f,
                       backdropIconSize);
        ++i;
    }

    mcBackdropDrawn = true;
}
