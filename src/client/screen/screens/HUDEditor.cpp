#include "pch.h"
#include "HUDEditor.h"
#include "client/event/events/RenderOverlayEvent.h"
#include "client/event/events/RenderLayerEvent.h"
#include "client/event/events/ClickEvent.h"

#include "client/event/Eventing.h"
#include "client/event/events/DrawHUDModulesEvent.h"
#include "client/Latite.h"
#include "client/config/ConfigManager.h"
#include "client/localization/LocalizeString.h"
#include "client/feature/module/ModuleManager.h"
#include "client/feature/module/HUDModule.h"
#include "client/feature/module/script/JsHudModule.h"
#include "client/input/Keyboard.h"
#include "../ScreenManager.h"

#include "mc/common/client/gui/controls/VisualTree.h"
#include "mc/common/client/gui/controls/UIControl.h"
#include <client/script/globals/D2DScriptingObject.h>
#include <client/feature/module/script/JsTextModule.h>
#include <glm/gtc/matrix_transform.hpp>

namespace {
    bool isFreeMoveHeld() {
        auto& keyboard = Latite::getKeyboard();
        return keyboard.isKeyDown(VK_SHIFT) || keyboard.isKeyDown(VK_LSHIFT) || keyboard.isKeyDown(VK_RSHIFT);
    }
}

HUDEditor::HUDEditor()
    : dragMod(nullptr)
    , resizeMod(nullptr) {
    // Opened from the HUD category of the ClickGUI instead of a global hotkey.
    this->key = KeyValue();

    Eventing::get().listen<RenderOverlayEvent>(this, (EventListenerFunc)&HUDEditor::onRender, 2, true);
    Eventing::get().listen<RenderLayerEvent>(this, (EventListenerFunc)&HUDEditor::onRenderLayer, 1, true);
    Eventing::get().listen<ClickEvent>(this, (EventListenerFunc)&HUDEditor::onClick, 4);
    Eventing::get().listen<KeyUpdateEvent>(this, (EventListenerFunc)&HUDEditor::onKey);
}

void HUDEditor::onRender(Event& ev) {
    D2DUtil dc;
    bool mcRenderer = Latite::get().useMinecraftRenderer();

    std::vector<d2d::Rect> maskRects = {};

    if (isActive()) {
        Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
            if (mod->isHud() && mod->isEnabled()) {
                auto rMod = reinterpret_cast<HUDModule*>(mod.get());
                if (Latite::get().getMenuBlur() > 0.f && (mcRenderer || rMod->forceMinecraftRenderer()))
                    maskRects.push_back(rMod->getRect());
                if (rMod->isActive()) return;
                addLayer(rMod->getRect());
            }
        });

        auto alpha = Latite::getRenderer().getDeltaTime() / 10.f;
        anim = std::lerp(anim, 1.f, alpha);

        const float toBlur = Latite::get().getMenuBlur();
        if (toBlur > 0.f) dc.drawGaussianBlur(toBlur * anim);
        // cut out stuff, for movable scoreboard and paperdoll in future

        for (auto& control : maskRects) {
            auto bmp = Latite::getRenderer().getCopiedBitmap(control);

            dc.ctx->DrawBitmap(bmp);

            bmp->Release();
        }
        Latite::getRenderer().getDeviceContext()->Flush();

        auto& cursorPos = SDK::ClientInstance::get()->cursorPos;

        // Center Button
        {
            float buttonWidth = 200.f;
            float buttonHeight = 60.f;

            auto ss = Latite::getRenderer().getScreenSize();

            d2d::Rect ssRec = { 0.f, 0.f, ss.width, ss.height };
            Vec2 btnPos = ssRec.center({ 200.f, 60.f });
            d2d::Rect btnRect = { btnPos, Vec2(btnPos.x + buttonWidth, btnPos.y + buttonHeight) };

            d2d::Color oCol = d2d::Color::RGB(0x7, 0x7, 0x7).asAlpha(0.75f);
            static d2d::Color col = oCol;
            d2d::Color outlineCol = d2d::Color::RGB(0, 0, 0).asAlpha(0.28f);

            // A HUD element under the cursor wins over this button, otherwise
            // modules parked in the middle of the screen cannot be dragged.
            bool overModule = false;
            Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
                if (overModule || !mod->isEnabled() || !mod->isHud()) return;
                auto* hud = static_cast<HUDModule*>(mod.get());
                if (hud->isActive() && shouldSelect(hud->getRect(), cursorPos)) overModule = true;
            });

            bool state = shouldSelect(btnRect, cursorPos) && !overModule;
            if (state && justClicked[0]) {
                Latite::getScreenManager().exitCurrentScreen();
                Latite::getScreenManager().showScreen<ClickGUI>();
                playClickSound();
            }

            col = util::LerpColorState(col, oCol + 0.1f, oCol, state);
            dc.fillRoundedRectangle(btnRect, col, 20.f);
            dc.drawRoundedRectangle(btnRect, outlineCol, 20.f, 2.f, DrawUtil::OutlinePosition::Outside);

            dc.drawText(btnRect, LocalizeString::get("client.ui.hudEditor.modSettings.name"),
                        d2d::Color(0.9f, 0.9f, 0.9f, 1.f), Renderer::FontSelection::PrimaryRegular, 20.f,
                        DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }

        clearLayers();
    }

    if (isActive()) doDragging();
    doSnapping(dragOffset);
    if (!mcRenderer) {
        renderModules(nullptr);
        keepModulesInBounds(
            Vec2(Latite::getRenderer().getScreenSize().width, Latite::getRenderer().getScreenSize().height));
    } else {
        keepModulesInBounds(SDK::ClientInstance::get()->getGuiData()->screenSize);
    }
}

void HUDEditor::onClick(Event& evGeneric) {
    auto& ev = reinterpret_cast<ClickEvent&>(evGeneric);

    if (ev.getMouseButton() == 4) {
        ev.setCancelled();
    }

    Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
        if (!mod->isHud()) return;
        auto hudMod = reinterpret_cast<HUDModule*>(mod.get());

        if (!hudMod->isActive()) return;

        if (!shouldSelect(hudMod->getRect(), SDK::ClientInstance::get()->cursorPos)) return;
        ev.setCancelled(true);

        if (ev.getMouseButton() == 4) {
            if (!hudMod->isResizable()) return;
            hudMod->setScale(std::clamp(hudMod->getScale() - static_cast<float>(ev.getWheelDelta()) / 1000.f,
                                        HUDModule::min_scale, HUDModule::max_scale));
        } else if (ev.getMouseButton() == 3) {
            hudMod->setEnabled(false);
        } else if (ev.getMouseButton() == 2) {
            Latite::getScreenManager().get<ClickGUI>().jumpToModule(hudMod->name());
            close();
            Latite::getScreenManager().showScreen<ClickGUI>(true);
        } else {
            ev.setCancelled(false);
        }
    });
}

void HUDEditor::onRenderLayer(Event& evGeneric) {
    // Ejecting disables the modules and shuts the renderer down before the
    // game stops running its UI pass. This event is registered with
    // callWhenInactive, so it still arrives for a frame after that and every
    // line below touches game or renderer state that is already gone.
    if (Latite::get().isEjectQueued()) return;

    auto& ev = static_cast<RenderLayerEvent&>(evGeneric);
    bool mcRenderer = Latite::get().useMinecraftRenderer();

    if (ev.getScreenView()->visualTree->rootControl->name == "debug_screen") {
        if (isActive() || SDK::ClientInstance::get()->minecraftGame->isCursorGrabbed()) {
            Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
                if (mod->isHud() && mod->isEnabled() && reinterpret_cast<HUDModule*>(mod.get())->isActive() &&
                    Latite::getRenderer().getDeviceContext()) {
                    auto rMod = reinterpret_cast<HUDModule*>(mod.get());

                    if (rMod->getCategory() == Module::SCRIPT) {
                        if (!rMod->isTextual()) {
                            auto jsRMod = reinterpret_cast<JsHUDModule*>(mod.get());

                            auto oMat = jsRMod->script->getObject<D2DScriptingObject>()->getMatrix();
                            jsRMod->script->getObject<D2DScriptingObject>()->setMatrix(
                                D2D1::Matrix3x2F::Scale(rMod->getScale(), rMod->getScale()) *
                                D2D1::Matrix3x2F::Translation(rMod->getRect().left, rMod->getRect().top));
                            rMod->preRender(mcRenderer, false, isActive());
                            jsRMod->script->getObject<D2DScriptingObject>()->setMatrix(oMat);
                        } else {
                            auto jsRMod = reinterpret_cast<JsTextModule*>(mod.get());

                            auto oMat = jsRMod->script->getObject<D2DScriptingObject>()->getMatrix();
                            jsRMod->script->getObject<D2DScriptingObject>()->setMatrix(
                                D2D1::Matrix3x2F::Scale(rMod->getScale(), rMod->getScale()) *
                                D2D1::Matrix3x2F::Translation(rMod->getRect().left, rMod->getRect().top));
                            rMod->preRender(mcRenderer, false, isActive());
                            jsRMod->script->getObject<D2DScriptingObject>()->setMatrix(oMat);
                        }
                    }
                }
            });
        }

        if (!mcRenderer) {
            this->renderModules(ev.getUIRenderContext(), true);
            return;
        }

        MCDrawUtil dc = { ev.getUIRenderContext(), Latite::get().getFont() };

        auto& ss = SDK::ClientInstance::get()->getGuiData()->screenSize;
        // if (isActive()) dc.fillRectangle({ 0.f, 0.f, ss.x, ss.y }, { 0.4f, 0.4f, 0.4f, 0.4f * this->anim });
        dc.setImmediate(false);

        this->renderModules(ev.getUIRenderContext());
        keepModulesInBounds(SDK::ClientInstance::get()->getGuiData()->screenSize);
    }

    if (!SDK::ClientInstance::get()->minecraftGame->isCursorGrabbed()) {
        Latite::getModuleManager().forEach([](std::shared_ptr<Module> mod) {
            if (mod->isEnabled() && mod->shouldHoldToToggle()) {
                mod->setEnabled(false);
            }
        });
    }

    // auto view = ev.getScreenView();

    // float uiscale = sdk::ClientInstance::get()->getGuiData()->guiScale;

    // auto root = view->visualTree->rootControl;
    // if (root && root->name == "hud_screen") {
    // controls.clear();
    //  TODO: xor string
    // auto hotbarRend = root->findFirstDescendantWithName("hotbar_renderer");
    // auto paperdoll = root->findFirstDescendantWithName("hud_player");
    // auto playerPos = root->findFirstDescendantWithName("player_position");

    // if (hotbarRend) {
    //	d2d::Rect rec = hotbarRend->getRect();
    //	//rec.bottom = 0.f;
    //	rec.right = rec.left + (rec.getWidth() * 9.f);
    //	rec.right += 1.f;
    //	rec.left -= 1.f;
    //
    //	rec.left *= uiscale;
    //	rec.right *= uiscale;
    //	rec.top *= uiscale;
    //	rec.bottom *= uiscale;
    //	controls.push_back(rec);
    // }

    /*if (paperdoll) {
        d2d::Rect rec = paperdoll->getRect();
        rec.bottom += rec.getHeight();

     * //rec.bottom = 0.f;
        if (((sdk::CustomRenderComponent*)paperdoll->uiComponents[4])->rend->timeToClose >
     * 0.05f) {

            rec.left *= uiscale;
            rec.right *= uiscale;
            rec.top *= uiscale;

     * rec.bottom *= uiscale;
            controls.push_back(rec);
        }
    }

    if (playerPos) {
 d2d::Rect rec
     * = playerPos->getRect();
        //rec.bottom = 0.f;
        rec.right = rec.left + (rec.getWidth());

 rec.left
     * *= uiscale;
        rec.right *= uiscale;
        rec.top *= uiscale;
        rec.bottom *= uiscale;

     * controls.push_back(rec);
    }*/
    //}
}

void HUDEditor::onKey(Event& evGeneric) {
    auto& ev = reinterpret_cast<KeyUpdateEvent&>(evGeneric);
    if (ev.getKey() == VK_F11) return;
    if (ev.getKey() == VK_ESCAPE) close();

    ev.setCancelled();
}

void HUDEditor::renderInMenu() {
    renderModules(nullptr, false, true);
}

void HUDEditor::renderModules(SDK::MinecraftUIRenderContext* ctx, bool forceMinecraftOnly, bool forMenu) {
    if (!isActive()) {
        DrawHUDModulesEvent ev {};
        if (Eventing::get().dispatch(ev)) return; // if cancelled
    }

    auto guiData = SDK::ClientInstance::get()->getGuiData();
    const Vec2 guiSize = guiData->screenSize;
    const D2D1_SIZE_F pixelSize = Latite::getRenderer().getScreenSize();
    const Vec2 pixelSpace = { pixelSize.width, pixelSize.height };
    const bool mcRenderer = Latite::get().useMinecraftRenderer();

    // A HUD rect is in GUI units when the Minecraft renderer draws it and in
    // raw pixels when D2D does. Rescaling both against guiData->screenSize
    // used the wrong ratio for D2D modules whenever the GUI scale changed with
    // the window, so they drifted and never came back in fullscreen.
    auto rescaleHud = [&](bool guiSpace, Vec2 const& from, Vec2 const& to) {
        if (from.x <= 0.f || from.y <= 0.f || to.x <= 0.f || to.y <= 0.f) return;
        Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
            if (!mod->isHud()) return;
            auto* hud = static_cast<HUDModule*>(mod.get());
            if ((mcRenderer || hud->forceMinecraftRenderer()) != guiSpace) return;
            const Vec2 pos = hud->getRect().getPos();
            hud->setPos({ pos.x / from.x * to.x, pos.y / from.y * to.y });
        });
    };

    // While the swap chain is being recreated for a windowed/fullscreen
    // switch, the reported size can be 0 for a frame. Do not scale from or
    // into that, and keep the last real size so the change back is applied
    // against the right one.
    const bool guiSizeValid = guiSize.x > 0.f && guiSize.y > 0.f;
    const bool pixelSizeValid = pixelSpace.x > 0.f && pixelSpace.y > 0.f;

    if (!lastGuiSize) {
        if (guiSizeValid) lastGuiSize = guiSize;
    } else if (guiSizeValid && *lastGuiSize != guiSize) {
        rescaleHud(true, *lastGuiSize, guiSize);
        lastGuiSize = guiSize;
    }

    if (!lastPixelSize) {
        if (pixelSizeValid) lastPixelSize = pixelSpace;
    } else if (pixelSizeValid && *lastPixelSize != pixelSpace) {
        rescaleHud(false, *lastPixelSize, pixelSpace);
        lastPixelSize = pixelSpace;
    }

    if (isActive() || SDK::ClientInstance::get()->minecraftGame->isCursorGrabbed() || forMenu) {
        Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
            if (!Latite::get().useMinecraftRenderer()) {
                if ((forceMinecraftOnly || Latite::get().useMinecraftRenderer()) ^
                    static_cast<Module*>(mod.get())->forceMinecraftRenderer())
                    return;
            }
            if (mod->isHud() && mod->isEnabled() && reinterpret_cast<HUDModule*>(mod.get())->isActive()) {
                auto hudModule = static_cast<HUDModule*>(mod.get());
                renderModule(hudModule, ctx);
                hudModule->storePos(ctx ? SDK::ClientInstance::get()->getGuiData()->screenSize
                                        : Vec2(Latite::getRenderer().getScreenSize().width,
                                               Latite::getRenderer().getScreenSize().height));
            }
        });

        // In D2D mode the Minecraft pass also paints the opaque part of hybrid
        // modules: their plate and real item icons. The D2D pass above draws
        // their text over the top with the client font.
        if (ctx && !Latite::get().useMinecraftRenderer()) {
            Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
                if (!mod->isHud() || !mod->isEnabled()) return;
                auto* hud = static_cast<HUDModule*>(mod.get());
                if (!hud->isActive() || !hud->hasMcBackdrop() || hud->forceMinecraftRenderer()) return;
                if (hud->getRect().getWidth() <= 0.f || hud->getRect().getHeight() <= 0.f) return;

                MCDrawUtil dc { ctx, Latite::get().getFont() };
                dc.setImmediate(false);
                glm::mat4 transform { 1.f };
                transform = glm::translate(transform, glm::vec3(hud->getRect().left * dc.guiScale,
                                                                hud->getRect().top * dc.guiScale, 0.f));
                transform = glm::scale(transform, glm::vec3(hud->getScaleX(), hud->getScaleY(), 1.f));
                dc.scn->matrix->matrixStack.push(transform);
                hud->renderMcBackdrop(dc);
                dc.flush();
                dc.scn->matrix->matrixStack.pop();
            });
        }
    }
}

void HUDEditor::renderModule(HUDModule* mod, SDK::MinecraftUIRenderContext* ctx) {
    auto& cursorPos = SDK::ClientInstance::get()->cursorPos;
    bool hovering = shouldSelect(mod->getRect(), cursorPos);

    if (!ctx) {
        D2DUtil dc;
        D2D1::Matrix3x2F oTrans;
        if (isActive()) mod->renderFrame(dc);
        dc.ctx->GetTransform(&oTrans);
        dc.ctx->SetTransform(D2D1::Matrix3x2F::Scale(mod->getScaleX(), mod->getScaleY()) *
                             D2D1::Matrix3x2F::Translation(mod->getRect().left, mod->getRect().top));
        mod->render(dc, false, isActive());
        dc.ctx->SetTransform(oTrans);
    } else {
        MCDrawUtil dc { ctx, Latite::get().getFont() };
        if (isActive()) mod->renderFrame(dc);
        dc.setImmediate(false);
        dc.flush();
        glm::mat4 transform { 1.f };
        transform = glm::translate(transform,
                                   glm::vec3(mod->getRect().left * dc.guiScale, mod->getRect().top * dc.guiScale, 0.f));
        transform = glm::scale(transform, glm::vec3(mod->getScaleX(), mod->getScaleY(), 1.f));
        dc.scn->matrix->matrixStack.push(transform);
        mod->render(dc, false, isActive());
        dc.flush();
        dc.scn->matrix->matrixStack.pop();
    }

    if (isActive()) {
        if (ctx) {
            MCDrawUtil dc { ctx, Latite::get().getFont() };
            if (hovering) mod->renderSelected(dc);
            mod->renderPost(dc);
            drawResizeHandle(dc, mod);
            dc.flush();
        } else {
            D2DUtil dc;
            if (hovering) mod->renderSelected(dc);
            mod->renderPost(dc);
            drawResizeHandle(dc, mod);
        }
    }

    // A first-run module rendered at the centre of the screen gets shifted by
    // half its size so the element itself, not its corner, sits in the middle.
    mod->applyPendingCenter();
}

d2d::Rect HUDEditor::resizeHandleRect(HUDModule* mod) {
    constexpr float handle = 13.f;
    const d2d::Rect rc = mod->getRect();
    return { rc.right - handle, rc.bottom - handle, rc.right, rc.bottom };
}

void HUDEditor::drawResizeHandle(DrawUtil& dc, HUDModule* mod) {
    const d2d::Rect rc = resizeHandleRect(mod);
    const d2d::Color fill = resizeMod == mod ? d2d::Color(0.5f, 1.f, 1.f, 1.f) : d2d::Color(1.f, 1.f, 1.f, 0.55f);
    dc.fillRoundedRectangle(rc, fill, 3.f);
    dc.drawRoundedRectangle(rc, d2d::Color(0.f, 0.f, 0.f, 0.45f), 3.f, 1.f);
}

void HUDEditor::doResize(Vec2 const& cursorPos) {
    if (!resizeMod) return;

    const float dx = cursorPos.x - resizeStartMouse.x;
    const float dy = cursorPos.y - resizeStartMouse.y;
    const float step = std::max(1.f, Latite::get().getHudResizeStep());
    const float base = std::max(0.01f, resizeMod->getScale());

    // Holding Ctrl locks the aspect ratio: the dominant drag axis chooses one
    // factor, then both size multipliers use it. Without Ctrl both axes follow
    // the mouse independently. Quantising to the step keeps a couple of pixels
    // of jitter from changing anything.
    auto& keyboard = Latite::getKeyboard();
    const bool uniform = keyboard.isKeyDown(VK_CONTROL) || keyboard.isKeyDown(VK_LCONTROL) ||
                         keyboard.isKeyDown(VK_RCONTROL);

    if (uniform) {
        const float startWidth = std::max(1.f, resizeStartWidth);
        const float startHeight = std::max(1.f, resizeStartHeight);
        const bool useWidth = std::abs(dx) / startWidth >= std::abs(dy) / startHeight;
        const float start = useWidth ? startWidth : startHeight;
        const float delta = useWidth ? dx : dy;
        const float target = std::max(step, start + std::round(delta / step) * step);
        const float factor = std::max(0.05f, target / start);

        resizeMod->setSizeX(resizeStartSizeX * factor);
        resizeMod->setSizeY(resizeStartSizeY * factor);
        return;
    }

    if (resizeNaturalWidth > 0.f) {
        const float target = std::max(step, resizeStartWidth + std::round(dx / step) * step);
        resizeMod->setSizeX(target / resizeNaturalWidth / base);
    }

    if (resizeNaturalHeight > 0.f) {
        const float target = std::max(step, resizeStartHeight + std::round(dy / step) * step);
        resizeMod->setSizeY(target / resizeNaturalHeight / base);
    }
}

void HUDEditor::doDragging() {
    auto& cursorPos = SDK::ClientInstance::get()->cursorPos;
    const bool isDown = mouseButtons[0];

    if (resizeMod) {
        if (!isDown) {
            resizeMod = nullptr;
        } else {
            doResize(cursorPos);
        }
        return;
    }

    if (dragMod) {
        if (!isDown) {
            dragMod = nullptr;
        } else {
            dragMod->setPos(cursorPos - dragOffset);
            if (isFreeMoveHeld()) {
                // Shift means pixel-perfect placement: clear the stored snap so
                // the module does not jump back to an alignment after release.
                dragMod->snappingX = SnapValue();
                dragMod->snappingY = SnapValue();
            }
        }
        return;
    }

    if (!isDown) return;

    // The corner handle wins over moving, so a module cannot be dragged out
    // from under the resize grip.
    bool grabbed = false;
    Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
        if (grabbed) return;
        if (!mod->isEnabled() || !mod->isHud()) return;

        auto* hud = static_cast<HUDModule*>(mod.get());
        if (!hud->isActive()) return;
        if (!resizeHandleRect(hud).contains(cursorPos)) return;

        resizeMod = hud;
        resizeStartMouse = cursorPos;
        resizeStartWidth = hud->getRect().getWidth();
        resizeStartHeight = hud->getRect().getHeight();
        resizeNaturalWidth = hud->getRectNonScaled().getWidth();
        resizeNaturalHeight = hud->getRectNonScaled().getHeight();
        const float baseScale = std::max(0.01f, hud->getScale());
        resizeStartSizeX = hud->getScaleX() / baseScale;
        resizeStartSizeY = hud->getScaleY() / baseScale;
        grabbed = true;
    });
    if (grabbed) return;

    bool doDrag = true;
    Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
        if (doDrag) {
            if (mod->isEnabled() && mod->isHud()) {
                HUDModule* rMod = static_cast<HUDModule*>(mod.get());
                if (!rMod->isActive()) return;
                if (shouldSelect(rMod->getRect(), cursorPos)) {
                    dragMod = rMod;
                    dragOffset = cursorPos - rMod->getRect().getPos();
                    doDrag = false;
                }
            }
        }
    });
}

void HUDEditor::doSnapping(Vec2 const&) {
    // Holding Shift while dragging disables all alignment: no guide lines, no
    // snapping to edges/centres, and no re-application of an old snap. Only do
    // this in the editor; Shift is also the sneak key during normal gameplay.
    if (isActive() && isFreeMoveHeld()) return;

    auto ssx = Latite::getRenderer().getScreenSize();
    Vec2 ss = { ssx.width, ssx.height };
    auto& mousePos = SDK::ClientInstance::get()->cursorPos;

    std::vector<float> snapLinesX = { 0.f, ss.x / 4.f, ss.x / 2.f, ss.x / 2 + (ss.x / 4), ss.x };
    std::vector<float> snapLinesY = { ss.y / 2.f };

    std::vector<std::pair<float, float>> snapLinesControlsX = {};
    std::vector<float> snapLinesControlsY = {};

    // Be able to snap to the minecraft ui (like hotbar)

    for (auto& rec : controls) {
        if (rec.left > 0.f && rec.bottom < ss.y) snapLinesControlsX.emplace_back(rec.left, rec.top);
        if (rec.right > 0.f && rec.bottom < ss.y) snapLinesControlsX.emplace_back(rec.right, rec.top);
        if (rec.top > 0.f && rec.bottom < ss.y) snapLinesControlsY.push_back(rec.top);
        if (rec.bottom > 0.f && rec.bottom < ss.y) snapLinesControlsY.push_back(rec.bottom);
    }

    if (isActive() && dragMod && Latite::get().getDoSnapLines()) {
        auto pos = mousePos - dragOffset;

        float snapRange = 10.f;

        D2DUtil dc;

        Color col = d2d::Color(0.5, 1.0, 1.0);
        float thickness = 1.f;

        dragMod->snappingX = SnapValue();
        dragMod->snappingY = SnapValue();

        auto& snapX = std::get<SnapValue>(dragMod->snappingX);
        auto& snapY = std::get<SnapValue>(dragMod->snappingY);

        for (int i = 0; i < snapLinesX.size(); i++) {
            float snap = snapLinesX[i];
            SnapLine pred(dragMod, snap, false);
            pred.color = col;
            pred.thickness = thickness;

            d2d::Color col = pred.color;
            float thickness = pred.thickness;

            if (std::abs(pos.x - pred.right) < snapRange) {
                snapX.snap(SnapValue::Normal, SnapValue::Right, i);
                dc.brush->SetColor(col.get());
                dc.ctx->DrawLine({ snap, 0 }, { snap, ss.y }, dc.brush, thickness);
                dragMod->setPos({ snap, dragMod->getRect().getPos().y });
            }

            if (std::abs(pos.x - pred.middle) < snapRange) {
                snapX.snap(SnapValue::Normal, SnapValue::Middle, i);
                dc.brush->SetColor(col.get());
                dc.ctx->DrawLine({ snap, 0 }, { snap, ss.y }, dc.brush, thickness);
                dragMod->setPos({ pred.middle, dragMod->getRect().getPos().y });
            }

            if (std::abs(pos.x - pred.left) < snapRange) {
                snapX.snap(SnapValue::Normal, SnapValue::Left, i);
                dc.brush->SetColor(col.get());
                dc.ctx->DrawLine({ snap, 0 }, { snap, ss.y }, dc.brush, thickness);
                dragMod->setPos({ pred.left, dragMod->getRect().getPos().y });
            }
        }

        for (int i = 0; i < snapLinesY.size(); i++) {
            float snap = snapLinesY[i];
            SnapLine pred(dragMod, snap, true);
            pred.color = col;
            pred.thickness = thickness;

            d2d::Color col = pred.color;
            float thickness = pred.thickness;

            if (std::abs(pos.y - pred.right) < snapRange) {
                snapY.snap(SnapValue::Normal, SnapValue::Right, i);
                dc.brush->SetColor(col.get());
                dc.ctx->DrawLine({ 0.f, snap }, { ss.x, snap }, dc.brush, thickness);
                dragMod->setPos({ dragMod->getRect().getPos().x, snap });
            }

            if (std::abs(pos.y - pred.middle) < snapRange) {
                snapY.snap(SnapValue::Normal, SnapValue::Middle, i);
                dc.brush->SetColor(col.get());
                dc.ctx->DrawLine({ 0.f, snap }, { ss.x, snap }, dc.brush, thickness);
                dragMod->setPos({ dragMod->getRect().getPos().x, pred.middle });
            }

            if (std::abs(pos.y - pred.left) < snapRange) {
                snapY.snap(SnapValue::Normal, SnapValue::Left, i);
                dc.brush->SetColor(col.get());
                dc.ctx->DrawLine({ 0.f, snap }, { ss.x, snap }, dc.brush, thickness);
                dragMod->setPos({ dragMod->getRect().getPos().x, pred.left });
            }
        }

        for (int i = 0; i < snapLinesControlsX.size(); i++) {
            auto& snaps = snapLinesControlsX[i];
            float snap = snaps.first;
            if (std::abs(pos.y - snaps.second) > 100.f) {
                continue;
            }

            SnapLine pred(dragMod, snap, false);
            pred.color = d2d::Colors::YELLOW;
            pred.thickness = 0.5f;

            d2d::Color col = pred.color;
            float thickness = pred.thickness;

            if (std::abs(pos.x - pred.right) < 5.f) {
                snapX.snap(SnapValue::MCUI, SnapValue::Right, i);
                dc.brush->SetColor(col.get());
                dc.ctx->DrawLine({ snap, 0 }, { snap, ss.y }, dc.brush, thickness);
                dragMod->setPos({ snap, dragMod->getRect().getPos().y });
            }

            if (std::abs(pos.x - pred.middle) < 5.f) {
                snapX.snap(SnapValue::MCUI, SnapValue::Middle, i);
                dc.brush->SetColor(col.get());
                dc.ctx->DrawLine({ snap, 0 }, { snap, ss.y }, dc.brush, thickness);
                dragMod->setPos({ pred.middle, dragMod->getRect().getPos().y });
            }

            if (std::abs(pos.x - pred.left) < 5.f) {
                snapX.snap(SnapValue::MCUI, SnapValue::Left, i);
                dc.brush->SetColor(col.get());
                dc.ctx->DrawLine({ snap, 0 }, { snap, ss.y }, dc.brush, thickness);
                dragMod->setPos({ pred.left, dragMod->getRect().getPos().y });
            }
        }

        for (int i = 0; i < snapLinesControlsY.size(); i++) {
            auto snap = snapLinesControlsY[i];
            SnapLine pred(dragMod, snap, true);
            pred.color = d2d::Colors::YELLOW;
            pred.thickness = 0.5f;

            d2d::Color col = pred.color;
            float thickness = pred.thickness;

            if (std::abs(pos.y - pred.right) < 5.f) {
                snapY.snap(SnapValue::MCUI, SnapValue::Right, i);
                dc.brush->SetColor(col.get());
                dc.ctx->DrawLine({ 0.f, snap }, { ss.x, snap }, dc.brush, thickness);
                dragMod->setPos({ dragMod->getRect().getPos().x, snap });
            }

            if (std::abs(pos.y - pred.middle) < 5.f) {
                snapY.snap(SnapValue::MCUI, SnapValue::Middle, i);
                dc.brush->SetColor(col.get());
                dc.ctx->DrawLine({ 0.f, snap }, { ss.x, snap }, dc.brush, thickness);
                dragMod->setPos({ dragMod->getRect().getPos().x, pred.middle });
            }

            if (std::abs(pos.y - pred.left) < 5.f) {
                snapY.snap(SnapValue::MCUI, SnapValue::Left, i);
                dc.brush->SetColor(col.get());
                dc.ctx->DrawLine({ 0.f, snap }, { ss.x, snap }, dc.brush, thickness);
                dragMod->setPos({ dragMod->getRect().getPos().x, pred.left });
            }
        }
        // Snap to the other HUD modules: edges and centres on both axes, so
        // objects sit flush beside each other and line up at similar heights.
        {
            const d2d::Rect me = dragMod->getRect();
            float bestX = snapRange;
            float bestY = snapRange;
            float offsetX = 0.f;
            float offsetY = 0.f;
            float lineX = 0.f;
            float lineY = 0.f;
            bool haveX = false;
            bool haveY = false;

            Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
                if (!mod->isEnabled() || !mod->isHud() || mod.get() == dragMod) return;

                auto* other = static_cast<HUDModule*>(mod.get());
                if (!other->isActive()) return;

                const d2d::Rect rc = other->getRect();
                const float mineX[3] = { me.left, me.center().x, me.right };
                const float theirsX[3] = { rc.left, rc.center().x, rc.right };
                const float mineY[3] = { me.top, me.center().y, me.bottom };
                const float theirsY[3] = { rc.top, rc.center().y, rc.bottom };

                for (float a : mineX) {
                    for (float b : theirsX) {
                        const float diff = b - a;
                        if (std::abs(diff) < bestX) {
                            bestX = std::abs(diff);
                            offsetX = diff;
                            lineX = b;
                            haveX = true;
                        }
                    }
                }

                for (float a : mineY) {
                    for (float b : theirsY) {
                        const float diff = b - a;
                        if (std::abs(diff) < bestY) {
                            bestY = std::abs(diff);
                            offsetY = diff;
                            lineY = b;
                            haveY = true;
                        }
                    }
                }
            });

            if (haveX || haveY) {
                const Vec2 current = dragMod->getRect().getPos();
                dragMod->setPos({ current.x + (haveX ? offsetX : 0.f), current.y + (haveY ? offsetY : 0.f) });

                const d2d::Color guide(0.5f, 1.f, 1.f, 0.9f);
                dc.brush->SetColor(guide.get());
                if (haveX) dc.ctx->DrawLine({ lineX, 0.f }, { lineX, ss.y }, dc.brush, 1.f);
                if (haveY) dc.ctx->DrawLine({ 0.f, lineY }, { ss.x, lineY }, dc.brush, 1.f);
            }
        }
    } else {
        // Keep modules in their snapped state
        Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
            if (mod->isHud() && mod->isEnabled()) {
                auto rMod = static_cast<HUDModule*>(mod.get());
                if (!rMod->isActive()) return;
                auto& snapX = std::get<SnapValue>(rMod->snappingX);
                auto& snapY = std::get<SnapValue>(rMod->snappingY);
                auto pos = rMod->getRect().getPos();
                if (snapX.doSnapping) {
                    if (snapX.type != SnapValue::Module) {
                        auto type = snapX.type;
                        using Snapping = SnapValue;
                        auto place = snapX.position;
                        auto idx = snapX.index;

                        auto& vector = snapLinesX;
                        auto idk = snapLinesX[idx];

                        // TODO: controls

                        if (type == Snapping::MCUI && snapLinesControlsX.size() > 0) {
                            idk = snapLinesControlsX[idx].first;
                        }

                        SnapLine snap(rMod, idk, false);
                        switch (place) {
                        case Snapping::Left:
                            rMod->setPos({ snap.left, pos.y });
                            break;
                        case Snapping::Middle:
                            rMod->setPos({ snap.middle, pos.y });
                            break;
                        case Snapping::Right:
                            rMod->setPos({ snap.right, pos.y });
                            break;
                        default:
                            throw std::runtime_error("invalid snapping");
                            break;
                        }
                    }
                }
                pos = rMod->getRect().getPos();
                if (snapY.doSnapping) {
                    auto type = snapY.type;
                    if (snapY.type != SnapValue::Module) {
                        using Snapping = SnapValue;
                        auto place = snapY.position;
                        auto idx = snapY.index;

                        auto& vector = snapLinesY;
                        auto idk = snapLinesY[idx];

                        // TODO: controls

                        if (type == Snapping::MCUI && snapLinesControlsY.size() > 0) {
                            idk = snapLinesControlsY[idx];
                        }

                        SnapLine snap(rMod, idk, true);
                        switch (place) {
                        case Snapping::Left:
                            rMod->setPos({ pos.x, snap.left });
                            break;
                        case Snapping::Middle:
                            rMod->setPos({ pos.x, snap.middle });
                            break;
                        case Snapping::Right:
                            rMod->setPos({ pos.x, snap.right });
                            break;
                        default:
                            throw std::runtime_error("invalid snapping");
                            break;
                        }
                    }
                }
            }
        });
    }
}

void HUDEditor::keepModulesInBounds(Vec2 const& ss) {
    // A zero/tiny size happens for a frame during a fullscreen toggle. Clamping
    // against it would move every module off screen and save that position.
    if (ss.x < 1.f || ss.y < 1.f) return;

    Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
        if (mod->isEnabled() && mod->isHud()) {
            HUDModule* rMod = static_cast<HUDModule*>(mod.get());
            if (!rMod->isActive()) return false;
            d2d::Rect rc = rMod->getRect();
            Vec2 modPos = rc.getPos();

            if (rc.left < 0) {
                rMod->setPos({ 0.f, modPos.y });
            }

            if (rc.top < 0) {
                rMod->setPos({ modPos.x, 0.f });
            }

            if (rc.right > ss.x) {
                rMod->setPos({ ss.x - rc.getWidth(), modPos.y });
            }

            if (rc.bottom > ss.y) {
                rMod->setPos({ modPos.x, ss.y - rc.getHeight() });
            }

            auto round2 = [](float& f) {
                f = std::round(f);
            };

            // auto oPos = rc.getPos();
            // round2(rc.left);
            // round2(rc.top);
            // round2(rc.right);
            // round2(rc.bottom);
            // rMod->setRect(rc);
        }
        return false;
    });
}

void HUDEditor::onEnable(bool ignoreAnims) {
    if (ignoreAnims)
        anim = 1.f;
    else
        anim = 0.f;
    mouseButtons = {};
    activeMouseButtons = {};
    justClicked = {};
}

void HUDEditor::onDisable() {
    dragMod = nullptr;
    clearLayers();
    if (!Latite::get().isEjectQueued()) {
        Latite::getConfigManager().saveCurrentConfig();
    }
}
