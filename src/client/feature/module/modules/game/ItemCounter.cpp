#include "pch.h"
#include "ItemCounter.h"
#include "../hud/HudText.h"
#include "util/DrawContext.h"
#include "util/WorldToScreen.h"
#include "client/event/Eventing.h"
#include "client/event/events/RenderOverlayEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/world/Minecraft.h"
#include "mc/common/world/Item.h"
#include "mc/common/world/ItemStack.h"
#include "mc/common/world/actor/Actor.h"
#include "mc/common/world/actor/item/ItemActor.h"

#include <map>
#include <string>
#include <vector>

namespace {
    std::string itemKey(SDK::ItemStack* stack) {
        if (!stack || !stack->item || IsBadReadPtr(stack->item, sizeof(void*))) return {};
        SDK::Item* item = *stack->item;
        if (!item || IsBadReadPtr(item, sizeof(SDK::Item))) return {};
        return item->id.getString();
    }
}

ItemCounter::ItemCounter()
    : Module("itemcounter", L"Item Counter", L"Shows the total count of nearby dropped item types.",
             Module::GAME) {
    Eventing::get().listen<RenderOverlayEvent, &ItemCounter::onRenderOverlay>(this, 4, true);

    addSliderSetting("range", L"Range", L"How far away dropped items are labelled.", range, FloatValue(4.f),
                     FloatValue(64.f), FloatValue(1.f));
    addSetting("showSingle", L"Show single items", L"Label types with a total of one as well.", showSingle);
    addSliderSetting("size", L"Text size", L"Size of the label.", size, FloatValue(8.f), FloatValue(32.f),
                     FloatValue(1.f));
    addSetting("textColor", L"Text colour", L"Colour of the count.", textColor);
    addSetting("plate", L"Plate", L"Draw a small dark background behind the count.", plate);
    addSetting("textOutput", L"Text Output", L"How the count is written. Variables: {count}", textOutput);

    auto combine = addSliderSetting("combineThreshold", L"Combine threshold",
                                    L"Stacks of the same item within this many blocks of each other share one "
                                    L"count. Lower it if distant piles are being merged.",
                                    combineThreshold, FloatValue(0.5f), FloatValue(16.f), FloatValue(0.5f));
    combine->advanced = true;
}

void ItemCounter::onRenderOverlay(Event& evGeneric) {
    if (!isEnabled()) return;

    auto& ev = reinterpret_cast<RenderOverlayEvent&>(evGeneric);
    if (!ev.getDeviceContext()) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraft) return;

    SDK::LocalPlayer* player = client->getLocalPlayer();
    SDK::Level* level = client->minecraft->getLevel();
    if (!player || !level) return;

    const auto& pattern = std::get<TextValue>(textOutput).str;
    const float maxRange = std::get<FloatValue>(range);
    const bool labelSingle = std::get<BoolValue>(showSingle).value;
    const float fontSize = std::get<FloatValue>(size);
    const bool drawPlate = std::get<BoolValue>(plate).value;
    const d2d::Color color = std::get<ColorValue>(textColor).getMainColor();
    const Vec3 playerPos = player->getPos();
    const float combineRange = std::get<FloatValue>(combineThreshold);

    // Clusters of one item type. A stack joins an existing cluster when it is
    // within the combine threshold of that cluster's centre; otherwise it starts
    // a new label, so a distant pile is not folded into the same count.
    struct Cluster {
        int total = 0;
        int stacks = 0;
        Vec3 sum { 0.f, 0.f, 0.f };
    };
    std::map<std::string, std::vector<Cluster>> clusters;

    for (SDK::Actor* actor : level->getRuntimeActorList()) {
        if (!actor || IsBadReadPtr(actor, sizeof(SDK::Actor)) || !actor->isItem()) continue;

        auto* itemActor = reinterpret_cast<SDK::ItemActor*>(actor);
        if (IsBadReadPtr(itemActor, sizeof(SDK::ItemActor))) continue;

        SDK::ItemStack* stack = itemActor->getItemStack();
        if (!stack || IsBadReadPtr(stack, sizeof(SDK::ItemStackBase))) continue;

        const int count = static_cast<int>(stack->itemCount);
        if (count <= 0) continue;

        const Vec3 pos = actor->getPos();
        if (playerPos.distance(pos) > maxRange) continue;

        const std::string key = itemKey(stack);
        if (key.empty()) continue;

        auto& list = clusters[key];
        Cluster* target = nullptr;
        for (auto& cluster : list) {
            const Vec3 center = cluster.sum * (1.f / static_cast<float>(cluster.stacks));
            if (center.distance(pos) <= combineRange) {
                target = &cluster;
                break;
            }
        }
        if (!target) {
            list.push_back(Cluster {});
            target = &list.back();
        }
        target->total += count;
        target->stacks += 1;
        target->sum = target->sum + pos;
    }

    D2DUtil dc;

    for (const auto& [key, list] : clusters) {
        for (const auto& cluster : list) {
            if (cluster.stacks <= 0) continue;
            if (cluster.total == 1 && !labelSingle) continue;

            const Vec3 center = cluster.sum * (1.f / static_cast<float>(cluster.stacks));
            auto screen = WorldToScreen::convert(Vec3 { center.x, center.y + 0.9f, center.z });
            if (!screen) continue;

            const std::wstring text = hudtext::format(pattern, { { L"count", std::to_wstring(cluster.total) } });
            if (text.empty()) continue;

            const Vec2 measured = dc.getTextSize(text, Renderer::FontSelection::PrimaryRegular, fontSize, false);
            const float left = screen->x - measured.x * 0.5f;
            const float top = screen->y - measured.y;
            d2d::Rect box { left, top, left + measured.x, top + measured.y };

            if (drawPlate) {
                d2d::Rect plateRect { box.left - 3.f, box.top - 1.f, box.right + 3.f, box.bottom + 1.f };
                dc.fillRoundedRectangle(plateRect, d2d::Color(0.f, 0.f, 0.f, 0.55f), 3.f);
            }

            dc.drawText(box, text, color, Renderer::FontSelection::PrimaryRegular, fontSize,
                        DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        }
    }
}
