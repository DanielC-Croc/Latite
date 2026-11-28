#include "pch.h"
#include "Ping.h"
#include "HudText.h"
#include "client/Latite.h"
#include "mc/common/network/NetworkSystem.h"
#include "mc/common/network/PacketSender.h"

Ping::Ping()
    : HUDModule("ping", L"Ping", L"Shows your average server latency.", Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the ping.", plate);

    // Plate specs stay visible but greyed out until the plate is turned on.
    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the ping.", textColor);
    addSetting("bold", L"Bold text", L"Draw the ping in a heavier weight.", bold);
    addSetting("textOutput", L"Text Output", L"How the ping is written. Variables: {ping}", textOutput);

    addSyncThemeSetting();
}

void Ping::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    int latency = 0;
    bool found = false;

    auto* client = SDK::ClientInstance::get();
    if (client && client->packetSender && client->packetSender->networkSystem) {
        for (auto& connection : client->packetSender->networkSystem->getConnections()) {
            if (!connection || connection->shouldSkip || !connection->networkPeer) continue;

            const SDK::NetworkStatus status = connection->networkPeer->getNetworkStatus();
            latency = static_cast<int>(status.currentPing > 0 ? status.currentPing : status.averagePing);
            found = latency > 0;
            break;
        }
    }

    const std::wstring text = hudtext::format(
        std::get<TextValue>(textOutput).str,
        { { L"ping", found ? std::to_wstring(latency) : std::wstring(L"--") } });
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
