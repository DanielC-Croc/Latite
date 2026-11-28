#include "pch.h"
#include "ComboDisplay.h"
#include "HudText.h"
#include "client/Latite.h"
#include "client/event/Eventing.h"
#include "client/event/events/AttackEvent.h"
#include "client/event/events/UpdateEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/world/Minecraft.h"
#include "mc/common/world/actor/Actor.h"
#include "mc/common/world/level/Level.h"

ComboDisplay::ComboDisplay()
    : HUDModule("combodisplay", L"Combo Display",
                L"Counts your consecutive hits until you take damage.", Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the counter.", plate);

    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the combo text.", textColor);
    addSetting("bold", L"Bold text", L"Draw the combo in a heavier weight.", bold);
    addSetting("includeMobs", L"Include mobs", L"Count hits on mobs as well as players.", includeMobs);
    addSetting("alwaysShow", L"Always show", L"Keep the counter visible even without a combo.",
               alwaysShow);
    addSetting("textOutput", L"Text Output", L"How the combo is written. Variables: {combo}", textOutput);

    Eventing::get().listen<AttackEvent, &ComboDisplay::onAttack>(this, 0, false);
    Eventing::get().listen<UpdateEvent, &ComboDisplay::onUpdate>(this, 0, false);

    addSyncThemeSetting();
}

void ComboDisplay::onEnable() {
    combo = 0;
    targetId = 0;
    lastHealth = -1.f;
    lastHurtTime = -1;
}

void ComboDisplay::onDisable() {
    combo = 0;
    targetId = 0;
    lastHealth = -1.f;
    lastHurtTime = -1;
}

void ComboDisplay::onAttack(Event& evGeneric) {
    auto& ev = reinterpret_cast<AttackEvent&>(evGeneric);
    SDK::Actor* target = ev.getActor();
    if (!target) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || target == client->getLocalPlayer()) return;

    const bool player = target->isPlayer();
    if (!player && !std::get<BoolValue>(includeMobs)) return;

    // Non-living actors (boats, item entities) have no attributes component,
    // and Actor::getHealth() dereferences it without a check.
    if (!target->getAttributesComponent()) return;

    const auto health = target->getHealth();
    if (!health || *health <= 0.f) return;

    // The game calls the attack path even while the target is in its hurt
    // cooldown, but those hits are rejected and deal no damage.
    if (target->invulnerableTime > 0) return;

    ++combo;
    targetId = target->getRuntimeID();
}

void ComboDisplay::onUpdate(Event&) {
    SDK::ClientInstance* client = SDK::ClientInstance::get();
    SDK::LocalPlayer* player = client ? client->getLocalPlayer() : nullptr;
    if (!player) {
        combo = 0;
        targetId = 0;
        lastHealth = -1.f;
        lastHurtTime = -1;
        return;
    }

    const auto health = player->getHealth();
    if (!health) return;

    // Any damage taken breaks the combo; healing just updates the baseline.
    // The hurt-time check also catches hits absorbed by armour or absorption
    // hearts, which leave the health value untouched.
    const int hurtTime = player->invulnerableTime;
    if (lastHealth >= 0.f && *health < lastHealth - 0.05f) {
        combo = 0;
        targetId = 0;
    }
    if (lastHurtTime >= 0 && hurtTime > lastHurtTime) {
        combo = 0;
        targetId = 0;
    }
    if (*health <= 0.f) {
        combo = 0;
        targetId = 0;
    }
    lastHealth = *health;
    lastHurtTime = hurtTime;

    // The combo is only valid while the last target is still alive in the
    // level; dying, despawning or leaving the area clears it.
    if (combo > 0 && targetId != 0) {
        bool alive = false;
        SDK::Level* level = client->minecraft ? client->minecraft->getLevel() : nullptr;
        if (level) {
            for (SDK::Actor* actor : level->getRuntimeActorList()) {
                if (actor->getRuntimeID() == targetId) {
                    const auto targetHealth = actor->getHealth();
                    alive = targetHealth && *targetHealth > 0.f;
                    break;
                }
            }
        }

        if (!alive) {
            combo = 0;
            targetId = 0;
        }
    }
}

void ComboDisplay::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    (void)isDefault;

    // Stay collapsed outside the editor until there is a combo to show.
    if (combo <= 0 && !inEditor && !std::get<BoolValue>(alwaysShow)) {
        rect.right = rect.left;
        rect.bottom = rect.top;
        return;
    }

    const std::wstring text =
        hudtext::format(std::get<TextValue>(textOutput).str, { { L"combo", std::to_wstring(combo) } });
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
