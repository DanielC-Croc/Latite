#include "pch.h"
#include "ServerDisplay.h"
#include "HudText.h"
#include "mc/common/network/RemoteConnectorComposite.h"

ServerDisplay::ServerDisplay()
    : HUDModule("serverdisplay", L"Server Display", L"Shows the server you are connected to.", Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the address.", plate);

    // Plate specs stay visible but greyed out until the plate is turned on.
    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the address.", textColor);
    addSetting("bold", L"Bold text", L"Draw the address in a heavier weight.", bold);

    showPort.addEntry({ 0, L"Hide default port", L"Only show the port when it is not 19132." });
    showPort.addEntry({ 1, L"Always show port", L"Always append the port to the address." });
    showPort.addEntry({ 2, L"Never show port", L"Show the address without a port." });
    addEnumSetting("showPort", L"Show port", L"When the port is appended to the address.", showPort);

    addSetting("featuredName", L"Prefer server name",
               L"Show the featured server name instead of the address when the server provides one.",
               featuredName);
    addSetting("textOutput", L"Text Output",
               L"How the server is written. Variables: {server}, {address}, {port}", textOutput);

    addSyncThemeSetting();
}

void ServerDisplay::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    std::wstring server = L"none";
    std::wstring address = L"none";
    std::wstring port = L"--";

    if (auto* info = SDK::RemoteConnectorComposite::getConnectionInfo();
        info && !info->hostIpAddress.empty()) {
        const std::string& raw = info->unresolvedUrl.empty() ? info->hostIpAddress : info->unresolvedUrl;

        address = util::StrToWStr(raw);
        port = std::to_wstring(info->port);

        const std::wstring featured = util::StrToWStr(info->thirdPartyServerInfo.creatorName);
        if (std::get<BoolValue>(featuredName) && !featured.empty()) {
            server = featured;
        } else {
            const int mode = showPort.getSelectedKey();
            const bool withPort = mode == 1 || (mode == 0 && info->port != 19132);
            server = withPort ? address + L":" + port : address;
        }
    }

    const std::wstring text = hudtext::format(std::get<TextValue>(textOutput).str,
                                              { { L"server", server }, { L"address", address }, { L"port", port } });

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

    // The HUD editor and the screen-size retainer work in this local space.
    rect.right = rect.left + box.right;
    rect.bottom = rect.top + box.bottom;

    ctx.flush();
}
