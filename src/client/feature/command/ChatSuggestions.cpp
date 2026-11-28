#include "pch.h"
#include "ChatSuggestions.h"
#include "CommandManager.h"
#include "client/Latite.h"
#include "client/event/Eventing.h"
#include "client/event/events/RenderLayerEvent.h"
#include "util/DrawContext.h"
#include "mc/common/client/gui/controls/UIControl.h"
#include "mc/common/client/gui/controls/VisualTree.h"
#include "mc/common/client/game/MinecraftGame.h"
#include "mc/common/client/game/FontRepository.h"

namespace {
    // The chat bar's text field, under the "hud_screen" control.
    constexpr std::string_view chatInputName = "chat_control_input";
    constexpr std::string_view chatInputBoxName = "text_edit_box";
    constexpr int maxRows = 6;

    SDK::UIControl* findChatBox(SDK::UIControl* root) {
        auto* input = root->findFirstDescendantWithName(std::string(chatInputName));
        if (!input) return nullptr;
        auto* box = input->findFirstDescendantWithName(std::string(chatInputBoxName));
        return box ? box : input;
    }

    std::string boxText(SDK::UIControl* box) {
        for (auto* component : box->uiComponents) {
            if (!component || component->control != box) continue;
            return reinterpret_cast<SDK::TextComponent*>(component)->resolvedText;
        }
        return {};
    }
}

ChatSuggestions::ChatSuggestions() {
    // Runs after the HUD editor (priority 1) so the list draws on top of it.
    Eventing::get().listen<RenderLayerEvent, &ChatSuggestions::onRenderLayer>(this, 3, true);
}

void ChatSuggestions::onRenderLayer(Event& evG) {
    auto& ev = reinterpret_cast<RenderLayerEvent&>(evG);
    auto* view = ev.getScreenView();
    if (!view || !view->visualTree) return;

    auto* root = view->visualTree->rootControl;
    if (!root || root->name != "hud_screen") return;

    // Without the text field the typed line is unknown, so nothing to list.
    auto* box = findChatBox(root);
    if (!box) return;

    const std::string typed = boxText(box);
    const auto& prefix = Latite::getCommandManager().prefix;
    if (typed.size() < prefix.size() || typed.compare(0, prefix.size(), prefix) != 0) return;
    // Only the command word, before the first argument.
    if (typed.find(' ') != std::string::npos) return;

    const std::string partial = util::ToLower(typed.substr(prefix.size()));

    std::vector<std::string> matches;
    Latite::getCommandManager().forEach([&](std::shared_ptr<ICommand> cmd) {
        if (cmd->name().starts_with(partial)) matches.push_back(cmd->name());
    });
    if (matches.empty()) return;

    float scale = 1.f;
    d2d::Rect inputRect = box->getRect();
    if (auto* guiData = SDK::ClientInstance::get()->getGuiData()) {
        scale = guiData->guiScaleFrac;
        // Control bounds are in game GUI pixels; fall back to just above the
        // hotbar where the chat bar sits if the control reports no size.
        if (inputRect.getWidth() <= 1.f || inputRect.getHeight() <= 1.f) {
            const Vec2 screen = guiData->screenSize;
            inputRect = d2d::Rect { 8.f, screen.y - 60.f, screen.x * 0.5f, screen.y - 40.f };
        }
    }
    const float rowHeight = inputRect.getHeight() * scale + 2.f;
    const int rows = std::min<int>(maxRows, static_cast<int>(matches.size()));
    // Wider than the chat bar itself so long commands such as ".setprefix" fit.
    const float listWidth = std::min(300.f, (inputRect.getWidth() * scale) + 60.f);
    d2d::Rect listRect { inputRect.left * scale, inputRect.top * scale - rowHeight * rows,
                         inputRect.left * scale + listWidth, inputRect.top * scale };

    // The game's own bitmap font: same metrics the chat bar uses, so the rows
    // line up with the text above them.
    MCDrawUtil dc { ev.getUIRenderContext(),
                    SDK::ClientInstance::get()->minecraftGame->getFontRepository()->getMinecraftFont() };
    dc.fillRoundedRectangle(listRect, d2d::Color::RGB(0, 0, 0, 160), 2.f);

    // Best match sits directly above the chat bar; the list grows upwards.
    float y = listRect.bottom - rowHeight;
    for (int i = 0; i < rows; i++) {
        const d2d::Rect rowRect { listRect.left + 4.f, y, listRect.right - 4.f, y + rowHeight };
        dc.drawText(rowRect, util::StrToWStr(prefix + matches[i]), d2d::Color(1.f, 1.f, 1.f, 0.95f),
                    Renderer::FontSelection::PrimaryRegular, rowHeight * 0.8f, DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        y -= rowHeight;
    }
    dc.flush(false, true);
}
