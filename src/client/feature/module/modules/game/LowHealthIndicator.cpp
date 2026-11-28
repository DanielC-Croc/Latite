#include "pch.h"
#include "LowHealthIndicator.h"
#include "client/Latite.h"
#include "client/event/Eventing.h"
#include "client/event/events/RenderOverlayEvent.h"
#include "mc/common/client/game/ClientInstance.h"

LowHealthIndicator::LowHealthIndicator()
    : Module("lowhealth", L"Low Health Indicator",
             L"Draws a vignette around the screen that intensifies as your health drops.", Module::GAME,
             Module::nokeybind) {
    addSetting("color", L"Vignette colour", L"Colour of the vignette.", color);
    addSliderSetting("threshold", L"Threshold", L"Start showing the vignette below this health value.", threshold,
                     FloatValue(1.f), FloatValue(20.f), FloatValue(0.5f));

    listen<RenderOverlayEvent>(static_cast<EventListenerFunc>(&LowHealthIndicator::onRenderOverlay));
}

void LowHealthIndicator::ensureVignetteBrush(ID2D1DeviceContext* ctx, D2D1_SIZE_F size) {
    const d2d::Color col = std::get<ColorValue>(color).getMainColor();
    const D2D1_COLOR_F target = col.get();

    if (brush && size.width == brushSize.width && size.height == brushSize.height &&
        target.r == brushColor.r && target.g == brushColor.g && target.b == brushColor.b &&
        target.a == brushColor.a) {
        return;
    }

    brush.Reset();

    const D2D1_GRADIENT_STOP stops[3] = {
        { 0.00f, D2D1::ColorF(target.r, target.g, target.b, 0.f) },
        { 0.55f, D2D1::ColorF(target.r, target.g, target.b, 0.f) },
        { 1.00f, D2D1::ColorF(target.r, target.g, target.b, target.a) },
    };

    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> collection;
    if (FAILED(ctx->CreateGradientStopCollection(stops, 3, &collection))) return;

    const D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES props = D2D1::RadialGradientBrushProperties(
        D2D1::Point2F(size.width * 0.5f, size.height * 0.5f), D2D1::Point2F(0.f, 0.f), size.width * 0.5f,
        size.height * 0.5f);

    if (FAILED(ctx->CreateRadialGradientBrush(props, collection.Get(), &brush))) return;

    brushSize = size;
    brushColor = target;
}

void LowHealthIndicator::onRenderOverlay(Event& evGeneric) {
    auto& ev = reinterpret_cast<RenderOverlayEvent&>(evGeneric);
    ID2D1DeviceContext* ctx = ev.getDeviceContext();
    if (!ctx) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraftGame || !client->minecraftGame->isCursorGrabbed()) return;

    SDK::LocalPlayer* player = client->getLocalPlayer();
    if (!player) return;

    const auto health = player->getHealth();
    if (!health) return;

    const float thresholdValue = std::max(1.f, static_cast<float>(std::get<FloatValue>(threshold)));
    if (*health >= thresholdValue) return;

    // 0 at the threshold, 1 at zero health.
    const float severity = std::clamp((thresholdValue - *health) / thresholdValue, 0.f, 1.f);
    if (severity <= 0.f) return;

    const D2D1_SIZE_F size = ctx->GetSize();
    if (size.width <= 0.f || size.height <= 0.f) return;

    ensureVignetteBrush(ctx, size);
    if (!brush) return;

    brush->SetOpacity(severity * 0.75f);
    ctx->FillRectangle(D2D1::RectF(0.f, 0.f, size.width, size.height), brush.Get());
}
