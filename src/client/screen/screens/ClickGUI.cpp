#include "pch.h"
#include "ClickGUI.h"
#include "client/event/Eventing.h"
#include "client/event/events/RenderOverlayEvent.h"
#include "client/event/events/RendererCleanupEvent.h"
#include "client/event/events/RendererInitEvent.h"
#include "client/event/events/KeyUpdateEvent.h"
#include "client/event/events/ClickEvent.h"
#include "client/event/events/CharEvent.h"
#include "client/render/Renderer.h"
#include "client/Latite.h"
#include "client/misc/InFlight.h"
#include "client/feature/module/Module.h"
#include "client/feature/module/ModuleManager.h"
#include "client/feature/module/modules/misc/CommandShortcuts.h"
#include "client/feature/module/HUDModule.h"
#include "util/DrawContext.h"
#include "../../render/asset/Assets.h"
#include "client/config/ConfigManager.h"
#include "client/script/PluginManager.h"
#include "util/Util.h"

#include <filesystem>
#include <shellapi.h>
#include <thread>

#include "../ScreenManager.h"

#include <type_traits>
#include <cwchar>
#include <cwctype>
#include <cmath>

#ifdef min
#undef min
#undef max
#endif

#include <optional>
#include <array>

using FontSelection = Renderer::FontSelection;
using RectF = d2d::Rect;

float calcAnim = 0.f;

namespace {
    static constexpr float setting_height_relative = 0.0168f;

    std::wstring lowercase(std::wstring text) {
        std::ranges::transform(text, text.begin(), [](wchar_t ch) {
            return static_cast<wchar_t>(std::towlower(ch));
        });
        return text;
    }

    bool containsSearch(std::wstring text, std::wstring const& search) {
        return lowercase(std::move(text)).find(search) != std::wstring::npos;
    }

    // Subsequence match, so "fb" finds "Fullbright".
    bool fuzzyContains(std::wstring text, std::wstring const& query) {
        if (query.empty()) return true;

        const auto lowered = lowercase(std::move(text));
        size_t pos = 0;
        for (wchar_t ch : lowered) {
            if (ch == query[pos] && ++pos == query.size()) return true;
        }
        return false;
    }

    std::optional<float> parseSliderValue(std::wstring const& text) {
        if (text.empty() || std::ranges::any_of(text, [](wchar_t character) {
                return std::iswspace(character) != 0;
            })) {
            return std::nullopt;
        }

        try {
            size_t parsedCharacters = 0;
            float value = std::stof(text, &parsedCharacters);
            if (parsedCharacters != text.size() || !std::isfinite(value)) return std::nullopt;
            return value;
        } catch (std::invalid_argument const&) {
            return std::nullopt;
        } catch (std::out_of_range const&) {
            return std::nullopt;
        }
    }
}

ClickGUI::ClickGUI() {
    Latite::get().addTextBox(&this->searchTextBox);
    Latite::get().addTextBox(&this->profileNameBox);

    this->key = Latite::get().getMenuKey();

    buildTree();

    // Restore the last selected node, falling back to the first module group.
    const auto saved = util::WStrToStr(Latite::get().getLastNode());
    auto* savedNode = saved.empty() ? nullptr : findNode(tree, saved);
    if (savedNode && !isNodeHidden(*savedNode)) {
        selectNode(saved);
    } else {
        selectNode("modules.game");
    }

    Eventing::get().listen<RenderOverlayEvent>(this, (EventListenerFunc)&ClickGUI::onRender, 1);
    Eventing::get().listen<RendererCleanupEvent>(this, (EventListenerFunc)&ClickGUI::onCleanup, 1, true);
    Eventing::get().listen<RendererInitEvent>(this, (EventListenerFunc)&ClickGUI::onInit, 1, true);
    Eventing::get().listen<KeyUpdateEvent>(this, (EventListenerFunc)&ClickGUI::onKey, 1);
    // Ahead of Screen (priority 3) so the modal can consume its click before the
    // button state is latched for the frame. Non-modal clicks fall through and
    // Screen still records and cancels them.
    Eventing::get().listen<ClickEvent>(this, (EventListenerFunc)&ClickGUI::onClick, 4);
}

void ClickGUI::buildTree() {
    tree.clear();

    GuiNode modules;
    modules.id = "modules";
    modules.label = L"Modules";
    modules.children.push_back({ "modules.game", L"Game", NodeKind::ModuleGroup, Module::GAME });
    modules.children.push_back({ "modules.cheat", L"Cheat", NodeKind::ModuleGroup, Module::CHEAT });
    modules.children.push_back({ "modules.development", L"Testing", NodeKind::ModuleGroup, Module::DEVELOPMENT });
    modules.children.push_back({ "modules.hud", L"HUD", NodeKind::ModuleGroup, Module::HUD });
    modules.children.push_back({ "modules.script", L"Scripts", NodeKind::ModuleGroup, Module::SCRIPT });
    {
        // Broken development leftovers get their own opt-in tab so the Testing
        // list stays readable. It is skipped entirely while the setting is off,
        // and it sits last because it is the tab that gets opened least.
        GuiNode notWorking;
        notWorking.id = "modules.notworking";
        notWorking.label = L"NOT WORKING";
        notWorking.kind = NodeKind::ModuleGroup;
        notWorking.category = Module::NOT_WORKING;
        notWorking.requiresNotWorkingTab = true;
        modules.children.push_back(std::move(notWorking));
    }

    GuiNode plugins;
    plugins.id = "plugins";
    plugins.label = L"Plugins";
    plugins.kind = NodeKind::Plugins;

    GuiNode config;
    config.id = "config";
    config.label = L"Config";
    config.children.push_back({ "config.client", L"Client", NodeKind::ConfigGroup, Module::GAME });
    config.children.push_back({ "config.profiles", L"Profiles", NodeKind::Profiles, Module::GAME });

    // Config -> Menu -> one page per appearance area.
    GuiNode menu;
    menu.id = "config.menu";
    menu.label = L"Menu";
    auto addMenuPage = [&](const char* id, const wchar_t* label, const char* groupName) {
        GuiNode page;
        page.id = id;
        page.label = label;
        page.kind = NodeKind::SettingGroup;
        page.settingGroup = groupName;
        menu.children.push_back(std::move(page));
    };
    addMenuPage("config.menu.brand", L"Brand", "Menu Brand");
    addMenuPage("config.menu.plate", L"Plate", "Menu Plate");
    addMenuPage("config.menu.colours", L"Colours", "Menu Colours");
    addMenuPage("config.menu.shapes", L"Shapes", "Menu Shapes");
    addMenuPage("config.menu.type", L"Typography", "Menu Typography");
    addMenuPage("config.menu.motion", L"Motion", "Menu Motion");
    addMenuPage("config.menu.layout", L"Layout", "Menu Layout");
    config.children.push_back(std::move(menu));

    GuiNode logs;
    logs.id = "logs";
    logs.label = L"Logs";
    auto addLogPage = [&](const char* id, const wchar_t* label, const char* folder) {
        GuiNode page;
        page.id = id;
        page.label = label;
        page.kind = NodeKind::LogFileList;
        page.logFolder = folder;
        logs.children.push_back(std::move(page));
    };
    addLogPage("logs.deaths", L"Death Logs", "Deaths");
    addLogPage("logs.messages", L"Message Logs", "ChatLogs");
    addLogPage("logs.players", L"Player Logs", "PlayerLogs");

    GuiNode hud;
    hud.id = "hud";
    hud.label = L"HUD";
    hud.children.push_back({ "hud.elements", L"HUD Elements", NodeKind::HudGroup, Module::GAME });

    tree.push_back(std::move(modules));
    tree.push_back(std::move(plugins));
    tree.push_back(std::move(config));
    tree.push_back(std::move(logs));
    tree.push_back(std::move(hud));
}

ClickGUI::GuiNode* ClickGUI::findNode(std::vector<GuiNode>& nodes, std::string const& id) {
    for (auto& node : nodes) {
        if (node.id == id) return &node;
        if (auto* found = findNode(node.children, id)) return found;
    }
    return nullptr;
}

ClickGUI::GuiNode* ClickGUI::selectedNode() {
    if (selectedNodeId.empty()) return nullptr;
    return findNode(tree, selectedNodeId);
}

bool ClickGUI::isNodeHidden(GuiNode const& node) const {
    return node.requiresNotWorkingTab && !Latite::get().isNotWorkingTabEnabled();
}

void ClickGUI::selectNode(std::string const& id) {
    if (selectedNodeId == id) return;
    if (auto* node = findNode(tree, id); node && isNodeHidden(*node)) return;
    selectedNodeId = id;
    contentAnim = 0.f;
    scroll = 0.f;
    lerpScroll = 0.f;
    draggingScrollbar = false;
    Latite::get().setLastNode(util::StrToWStr(id));
}

void ClickGUI::rebuildFlatNodes() {
    flatNodeIds.clear();

    // Only leaves can be selected, and keyboard navigation walks the same list
    // the sidebar renders in order (expanded nodes only).
    std::function<void(std::vector<GuiNode> const&)> walk = [&](std::vector<GuiNode> const& nodes) {
        for (auto const& node : nodes) {
            if (node.children.empty()) {
                if (!isNodeHidden(node)) flatNodeIds.push_back(node.id);
            } else if (node.expanded) {
                walk(node.children);
            }
        }
    };
    walk(tree);
}

std::string ClickGUI::nodeIdForCategory(Module::Category category) const {
    switch (category) {
    case Module::CHEAT:
        return "modules.cheat";
    case Module::DEVELOPMENT:
        return "modules.development";
    case Module::NOT_WORKING:
        return "modules.notworking";
    case Module::HUD:
    case Module::GAMEHUD:
        return "modules.hud";
    case Module::SCRIPT:
        return "modules.script";
    case Module::GAME:
    default:
        return "modules.game";
    }
}

std::vector<ClickGUI::GuiItem> ClickGUI::itemsFor(GuiNode& node) {
    std::vector<GuiItem> items;

    switch (node.kind) {
    case NodeKind::ModuleGroup:
        Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
            if (mod->isVisible() && mod->getCategory() == node.category) {
                GuiItem item;
                item.mod = mod.get();
                items.push_back(std::move(item));
            }
        });
        break;
    case NodeKind::HudGroup:
        Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
            if (mod->isVisible() && mod->isHud() && mod->getCategory() != Module::DEVELOPMENT &&
                mod->getCategory() != Module::NOT_WORKING) {
                GuiItem item;
                item.mod = mod.get();
                items.push_back(std::move(item));
            }
        });
        {
            GuiItem editor;
            editor.label = L"Open HUD Editor";
            editor.action = []() { Latite::getScreenManager().showScreen<HUDEditor>(true); };
            items.insert(items.begin(), std::move(editor));
        }
        break;
    case NodeKind::ConfigGroup:
        Latite::getSettings().forEach([&](std::shared_ptr<Setting> set) {
            if (!set->visible) return;
            GuiItem item;
            item.setting = set.get();
            items.push_back(std::move(item));
        });
        break;
    case NodeKind::SettingGroup:
        if (auto* group = Latite::get().menu.groupByName(node.settingGroup)) {
            group->forEach([&](std::shared_ptr<Setting> set) {
                if (!set->visible) return;
                GuiItem item;
                item.setting = set.get();
                items.push_back(std::move(item));
            });
        }
        break;
    case NodeKind::Plugins:
    case NodeKind::Profiles:
    case NodeKind::LogFileList:
    case NodeKind::Folder:
    default:
        break;
    }

    std::ranges::stable_sort(items, [](GuiItem const& left, GuiItem const& right) {
        if (left.mod && right.mod) return left.mod->getDisplayName() < right.mod->getDisplayName();
        return false;
    });

    return items;
}

void ClickGUI::loadLayouts() {
    globalLayout = GuiLayout::Grid;

    const auto raw = util::WStrToStr(Latite::get().getGuiLayouts());
    if (raw.empty()) return;

    try {
        const auto parsed = nlohmann::json::parse(raw);
        if (!parsed.is_object()) return;

        // "layout" is the current format. The old per-page map is ignored so
        // everyone lands on the same global layout.
        if (parsed.contains("layout") && parsed["layout"].is_number_integer()) {
            const int index = parsed["layout"].get<int>();
            if (index >= 0 && index <= 1) globalLayout = static_cast<GuiLayout>(index);
        }
    } catch (...) {
        // Corrupt layout data is not fatal, fall back to the default.
    }
}

void ClickGUI::saveLayouts() {
    nlohmann::json out = nlohmann::json::object();
    out["layout"] = static_cast<int>(globalLayout);
    Latite::get().setGuiLayouts(util::StrToWStr(out.dump()));
}

ClickGUI::GuiLayout ClickGUI::layoutFor(std::string const&) {
    return globalLayout;
}

void ClickGUI::setLayout(std::string const&, GuiLayout layout) {
    globalLayout = layout;
    saveLayouts();
}

void ClickGUI::updateScrollbarDrag(Vec2 const& mouse) {
    if (!draggingScrollbar) return;
    if (!mouseButtons[0] || scrollMax <= 0.f || scrollbarTrackRect.getHeight() <= scrollbarThumbRect.getHeight()) {
        draggingScrollbar = false;
        return;
    }

    float availableTrack = scrollbarTrackRect.getHeight() - scrollbarThumbRect.getHeight();
    float thumbTop = std::clamp(mouse.y - scrollbarDragOffset, scrollbarTrackRect.top,
                                scrollbarTrackRect.bottom - scrollbarThumbRect.getHeight());
    float normalized = (thumbTop - scrollbarTrackRect.top) / availableTrack;
    scroll = std::clamp(normalized * scrollMax, 0.f, scrollMax);
}
void ClickGUI::drawToggle(D2DUtil& dc, d2d::Rect const& rc, bool enabled, float hoverT, void const* owner) {
    // Keyed by the toggle's owner, not the rect's address: every tile in a frame
    // passes its rect through the same stack slot, so an address key made all
    // toggles fight over one animation value and jitter.
    const uintptr_t key = reinterpret_cast<uintptr_t>(owner);

    // Hover eases in and out per toggle so the state change reads as motion.
    auto& anim = toggleHoverAnim[key];
    anim = std::lerp(anim, hoverT, std::clamp(Latite::getRenderer().getDeltaTime() * style.motionSpeed / GuiTheme::easeHover, 0.f, 1.f));
    const d2d::Color track = enabled ? theme.accent : GuiTheme::Mix(theme.track, theme.hover, anim);
    dc.fillRoundedRectangle(rc, track, rc.getHeight() / 2.f);

    // The knob slides with the same easing instead of snapping.
    auto& knob = toggleKnobAnim[key];
    knob = std::lerp(knob, enabled ? 1.f : 0.f,
                     std::clamp(Latite::getRenderer().getDeltaTime() * style.motionSpeed / GuiTheme::easeHover, 0.f, 1.f));

    const float radius = rc.getHeight() * 0.36f;
    const float centerX = rc.left + rc.getHeight() * 0.5f +
                          (rc.getWidth() - rc.getHeight()) * knob;

    dc.brush->SetColor(theme.text.get());
    dc.ctx->FillEllipse(D2D1::Ellipse({ centerX, rc.centerY() }, radius, radius), dc.brush);
}

void ClickGUI::renderTreeNode(D2DUtil& dc, GuiNode& node, int depth, float& y, d2d::Rect const& sidebar,
                              float rowHeight, float indent, Vec2 const& cursorPos,
                              std::optional<d2d::Rect> hitClip) {
    const float padX = px(10.f);
    d2d::Rect row { sidebar.left + padX + indent * static_cast<float>(depth), y, sidebar.right - padX,
                    y + rowHeight };

    const bool hasChildren = !node.children.empty();
    const bool isSelected = node.id == selectedNodeId && !hasChildren;
    // Children slide during expand/collapse and are visually clipped. Do not
    // let their hitboxes extend outside that clip, or a click on a parent row
    // can land on an invisible child and change the selected page.
    // Also require the cursor to be inside the panel itself, so rows that
    // scrolled out of the sidebar cannot be clicked through their parent's
    // clip rectangle.
    const bool pointerVisible =
        (!hitClip || hitClip->contains(cursorPos)) && cursorPos.y >= sidebar.top &&
        cursorPos.y <= sidebar.bottom;
    const bool hovered = pointerVisible && row.contains(cursorPos);
    const float round = px(style.controlRadius);

    if (hovered && !isSelected) {
        dc.fillRoundedRectangle(row, theme.hover, round);
    }

    if (isSelected) {
        // The pill itself is drawn once, animated, before the tree.
        selectionTargetRect = row;
        selectionTargetValid = true;
    }

    const float arrowSize = rowHeight * 0.34f;
    d2d::Rect arrowRect { row.left + rowHeight * 0.22f, row.centerY(arrowSize),
                          row.left + rowHeight * 0.22f + arrowSize, row.centerY(arrowSize) + arrowSize };
    if (hasChildren) {
        dc.drawBitmapRotated(Latite::getAssets().arrowIcon.getBitmap(), arrowRect, node.expanded ? 0.f : -90.f, 0.6f);
    }

    // Hierarchy weight: top-level categories are bold, sub-categories keep the
    // normal weight, and the third level is thin so it reads as the lightest.
    FontSelection labelFont = FontSelection::PrimaryRegular;
    float labelAlpha = 0.74f;
    float labelSize = px(GuiTheme::headerTextSize) * style.typeScale * 0.92f;
    if (hasChildren && depth == 0) {
        labelFont = FontSelection::PrimaryBold;
        labelAlpha = 0.95f;
    } else if (depth >= 2) {
        labelFont = FontSelection::PrimaryLight;
        labelAlpha = 0.60f;
        labelSize *= 0.97f;
    }
    if (isSelected) labelAlpha = GuiTheme::alphaText;

    d2d::Rect labelRect { arrowRect.right + rowHeight * 0.24f, row.top, row.right - rowHeight * 0.12f, row.bottom };
    dc.drawSingleLineFitted(labelRect, titleCase(node.label), theme.mutedAt(labelAlpha), labelFont, labelSize,
                            DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    if (justClicked[0] && hovered) {
        if (hasChildren) {
            node.expanded = !node.expanded;
            rebuildFlatNodes();
            if (!node.expanded) redirectAfterCollapse(node);
            playClickSound();
        } else {
            selectNode(node.id);
            playClickSound();
        }
    }

    y += rowHeight + px(GuiTheme::spaceXs);

    if (!hasChildren) return;

    // Expanding and collapsing: children slide out from under their parent,
    // clipped to the animated block height.
    const float blockHeight = subtreeHeight(node, rowHeight);
    float& expand = nodeExpandAnim[node.id];
    expand = std::lerp(expand, node.expanded ? 1.f : 0.f,
                       std::clamp(Latite::getRenderer().getDeltaTime() * style.motionSpeed * 0.30f, 0.f, 1.f));
    if (expand < 0.001f) expand = 0.f;
    if (expand > 0.999f) expand = 1.f;

    if (expand > 0.f && blockHeight > 0.f) {
        const float clipTop = y;
        d2d::Rect childClip { sidebar.left, clipTop, sidebar.right, clipTop + blockHeight * expand };
        dc.ctx->PushAxisAlignedClip({ sidebar.left, clipTop, sidebar.right, clipTop + blockHeight * expand },
                                    D2D1_ANTIALIAS_MODE_ALIASED);
        float childY = clipTop - blockHeight * (1.f - expand);
        for (auto& child : node.children) {
            if (isNodeHidden(child)) continue;
            renderTreeNode(dc, child, depth + 1, childY, sidebar, rowHeight, indent, cursorPos, childClip);
        }
        dc.ctx->PopAxisAlignedClip();
    }

    y += blockHeight * expand;
}

float ClickGUI::treeContentHeight(GuiNode& node, float rowHeight) const {
    const float gap = px(GuiTheme::spaceXs);
    float height = rowHeight + gap;
    if (node.children.empty()) return height;

    const auto it = nodeExpandAnim.find(node.id);
    const float expand = it == nodeExpandAnim.end() ? (node.expanded ? 1.f : 0.f) : it->second;
    height += subtreeHeight(node, rowHeight) * expand;
    return height;
}

float ClickGUI::subtreeHeight(GuiNode& node, float rowHeight) const {
    if (node.children.empty()) return 0.f;

    const float gap = px(GuiTheme::spaceXs);
    float height = gap;
    for (auto& child : node.children) {
        if (isNodeHidden(child)) continue;
        height += rowHeight + gap;
        if (!child.children.empty()) {
            const auto it = nodeExpandAnim.find(child.id);
            const float expand = it == nodeExpandAnim.end() ? (child.expanded ? 1.f : 0.f) : it->second;
            height += subtreeHeight(child, rowHeight) * expand;
        }
    }
    return height;
}

bool ClickGUI::nodeContains(GuiNode const& node, std::string const& id) {
    if (node.id == id) return true;
    for (auto const& child : node.children) {
        if (nodeContains(child, id)) return true;
    }
    return false;
}

std::string ClickGUI::firstVisibleLeaf(std::vector<GuiNode>& nodes) {
    for (auto& node : nodes) {
        if (node.children.empty()) return isNodeHidden(node) ? std::string {} : node.id;
        if (!node.expanded) continue;
        auto found = firstVisibleLeaf(node.children);
        if (!found.empty()) return found;
    }
    return {};
}

void ClickGUI::redirectAfterCollapse(GuiNode const& collapsed) {
    if (!nodeContains(collapsed, selectedNodeId)) return;

    auto leaf = firstVisibleLeaf(tree);
    if (leaf.empty()) {
        // Nothing is open: fall back to the top of the modules category.
        if (auto* modules = findNode(tree, "modules")) modules->expanded = true;
        leaf = "modules.game";
    }

    if (selectedNodeId != leaf) selectNode(leaf);
}

void ClickGUI::updateSelectionAnim(float motionDt) {
    if (!selectionTargetValid) return;

    if (!selectionAnimInit) {
        selectionX = selectionTargetRect.left;
        selectionY = selectionTargetRect.top;
        selectionW = selectionTargetRect.getWidth();
        selectionH = selectionTargetRect.getHeight();
        selectionAnimInit = true;
        return;
    }

    const float t = std::clamp(motionDt * 0.30f, 0.f, 1.f);
    selectionX = std::lerp(selectionX, selectionTargetRect.left, t);
    selectionY = std::lerp(selectionY, selectionTargetRect.top, t);
    selectionW = std::lerp(selectionW, selectionTargetRect.getWidth(), t);
    selectionH = std::lerp(selectionH, selectionTargetRect.getHeight(), t);
}

void ClickGUI::drawSelectionIndicator(D2DUtil& dc) {
    if (!selectionTargetValid || !selectionAnimInit) return;

    const d2d::Rect row { selectionX, selectionY, selectionX + selectionW, selectionY + selectionH };
    const float round = px(style.controlRadius);
    dc.fillRoundedRectangle(row, theme.accent.asAlpha(GuiTheme::alphaAccentFill), round);

    const float barWidth = std::max(2.f, px(3.f));
    dc.fillRoundedRectangle(
        { row.left, row.top + row.getHeight() * 0.18f, row.left + barWidth, row.bottom - row.getHeight() * 0.18f },
        theme.accent, barWidth * 0.5f);
}

void ClickGUI::renderLayoutSelector(D2DUtil& dc, d2d::Rect const& bounds, GuiNode& node, Vec2 const& cursorPos) {
    static constexpr std::array<std::pair<const wchar_t*, GuiLayout>, 2> entries = {
        std::pair { L"List", GuiLayout::List },
        std::pair { L"Grid", GuiLayout::Grid },
    };

    const GuiLayout current = layoutFor(node.id);
    const float gap = px(GuiTheme::spaceXs) * 0.5f;
    const float buttonWidth = px(46.f);
    float x = bounds.right - (buttonWidth * 2.f + gap);

    for (auto const& [label, mode] : entries) {
        d2d::Rect button { x, bounds.top, x + buttonWidth, bounds.bottom };
        const bool selected = current == mode;
        const bool hovered = button.contains(cursorPos);

        dc.fillRoundedRectangle(button,
                                selected ? theme.accent.asAlpha(GuiTheme::alphaAccentFill)
                                         : (hovered ? theme.hover : theme.track),
                                px(style.controlRadius));
        dc.drawSingleLineFitted(button, label,
                                theme.mutedAt(selected ? GuiTheme::alphaText : GuiTheme::alphaTextMuted),
                                FontSelection::PrimaryRegular, px(11.f), DWRITE_TEXT_ALIGNMENT_CENTER,
                                DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        if (justClicked[0] && hovered && !selected) {
            setLayout(node.id, mode);
            playClickSound();
        }

        x += buttonWidth + gap;
    }
}

void ClickGUI::renderEmptyState(D2DUtil& dc, d2d::Rect const& region, GuiNode& node, Vec2 const& cursorPos) {
    const std::wstring text =
        node.kind == NodeKind::HudGroup ? LocalizeString::get("client.ui.clickGui.empty.hud").value() : L"";
    const std::wstring message = text.empty() ? L"Nothing here yet" : text;

    d2d::Rect textRect { region.left, region.centerY(px(40.f)), region.right, region.centerY(px(40.f)) + px(20.f) };
    dc.drawText(textRect, message, theme.mutedAt(GuiTheme::alphaTextMuted), FontSelection::PrimaryRegular, px(13.f),
                DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

    if (node.kind == NodeKind::HudGroup) {
        d2d::Rect button { region.center().x - px(80.f), textRect.bottom + px(GuiTheme::spaceMd),
                           region.center().x + px(80.f), textRect.bottom + px(GuiTheme::spaceMd) + px(30.f) };
        const bool hovered = button.contains(cursorPos);
        dc.fillRoundedRectangle(button, hovered ? theme.accent.asAlpha(GuiTheme::alphaAccentFill) : theme.track,
                                px(style.controlRadius));
        dc.drawSingleLineFitted(button, L"Open HUD Editor", theme.mutedAt(GuiTheme::alphaText),
                                FontSelection::PrimaryRegular, px(12.f), DWRITE_TEXT_ALIGNMENT_CENTER,
                                DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (justClicked[0] && hovered) {
            playClickSound();
            Latite::getScreenManager().showScreen<HUDEditor>(true);
        }
    }
}

namespace {
bool isVisualSetting(Setting& set) {
    if (set.visual) return true;

    const std::string name = set.name();
    return name == "plate" || name == "plateColor" || name == "plateOpacity" || name == "textColor" ||
           name == "bold" || name == "showIcon" || name == "iconSize" || name == "keyColor" ||
           name == "pressedColor" || name == "forceMinecraftRend" || name == "syncTheme" ||
           name == "syncThemeTarget" || name == "syncThemeTargetButton";
}
}

float ClickGUI::drawCommandShortcutRows(D2DUtil& dc, CommandShortcuts* mod, float left, float right, float y,
                                        Vec2 const& cursorPos) {
    if (!mod) return y;

    const float gap = px(5.f);
    const float rowHeight = px(27.f);
    const float iconSize = px(22.f);
    const float keyWidth = px(64.f);
    const float round = px(style.controlRadius);
    const float commandWidth = std::max(px(70.f), (right - left) - keyWidth - iconSize * 2.f - gap * 3.f);

    const size_t count = mod->shortcutCount();
    bool addRequested = false;
    std::optional<size_t> deleteIndex;

    // Keep the newest keystrokes before another control takes focus.
    auto deselectBoxes = [&](Setting* keep) {
        for (auto& [set, box] : settingBoxes) {
            if (!box || set == keep) continue;
            if (box->isSelected() && set->value && std::holds_alternative<TextValue>(*set->value)) {
                std::get<TextValue>(*set->value).str = box->getText();
            }
            box->setSelected(false);
        }
    };

    for (size_t i = 0; i < count; ++i) {
        Setting* commandSetting = mod->commandSetting(i);
        Setting* keySetting = mod->keySetting(i);
        if (!commandSetting || !keySetting) continue;

        d2d::Rect commandRect { left, y, left + commandWidth, y + rowHeight };
        d2d::Rect keyRect { commandRect.right + gap, y, commandRect.right + gap + keyWidth, y + rowHeight };
        d2d::Rect plusRect { keyRect.right + gap, y, keyRect.right + gap + iconSize, y + rowHeight };
        d2d::Rect deleteRect { plusRect.right + gap, y, plusRect.right + gap + iconSize, y + rowHeight };

        auto& command = std::get<TextValue>(*commandSetting->value);
        auto boxIt = settingBoxes.find(commandSetting);
        if (boxIt == settingBoxes.end()) {
            auto box = std::make_shared<TextBox>(commandRect, 250);
            box->setText(command.str);
            box->setCaretLocation(static_cast<int>(command.str.size()));
            boxIt = settingBoxes.emplace(commandSetting, std::move(box)).first;
            Latite::get().addTextBox(boxIt->second.get());
        }

        auto& box = *boxIt->second;
        box.setRect(commandRect);
        if (box.isSelected()) {
            command.str = box.getText();
        } else {
            box.setText(command.str);
        }

        if (shortcutCommandFocus == commandSetting) {
            box.setSelected(true);
            box.setCaretLocation(static_cast<int>(box.getText().size()));
            shortcutCommandFocus = nullptr;
        }

        const bool commandHovered = shouldSelect(commandRect, cursorPos);
        box.render(dc, round, commandHovered ? theme.hover : theme.track, theme.text);
        if (box.isSelected()) {
            dc.drawRoundedRectangle(commandRect, theme.accent, round, 1.f);
        } else if (box.getText().empty()) {
            d2d::Rect placeholder = commandRect;
            placeholder.left += px(7.f);
            dc.drawSingleLineFitted(placeholder, L"Command", theme.mutedAt(GuiTheme::alphaTextMuted),
                                    FontSelection::PrimaryRegular, px(10.f), DWRITE_TEXT_ALIGNMENT_LEADING,
                                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        }

        if (justClicked[0] && commandHovered) {
            deselectBoxes(commandSetting);
            box.setSelected(true);
            box.setCaretFromMouse(dc, cursorPos.x);
            activeSetting = nullptr;
            capturedKey = 0;
            searchTextBox.setSelected(false);
        } else if (justClicked[0] && box.isSelected() && !commandHovered) {
            box.setSelected(false);
        }

        const bool keyActive = activeSetting == keySetting;
        const bool keyHovered = shouldSelect(keyRect, cursorPos);
        const int keyValue = std::get<KeyValue>(*keySetting->value).value;
        const std::wstring keyText =
            keyActive ? L"..." : keyValue == 0 ? L"None" : util::StrToWStr(util::KeyToString(keyValue));

        dc.fillRoundedRectangle(keyRect, keyHovered || keyActive ? theme.hover : theme.track, round);
        dc.drawSingleLineFitted(keyRect, keyText, theme.mutedAt(GuiTheme::alphaText), FontSelection::PrimaryRegular,
                                px(10.f), DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (keyActive) dc.drawRoundedRectangle(keyRect, theme.accent, round, 1.f);

        if (justClicked[0] && keyHovered) {
            activeSetting = keySetting;
            capturedKey = 0;
            searchTextBox.setSelected(false);
            deselectBoxes(nullptr);
            playClickSound();
        }
        if (justClicked[1] && keyHovered) {
            std::get<KeyValue>(*keySetting->value).value = 0;
            activeSetting = nullptr;
            capturedKey = 0;
            playClickSound();
        }
        if (keyActive && capturedKey > 0) {
            std::get<KeyValue>(*keySetting->value).value = capturedKey;
            activeSetting = nullptr;
            capturedKey = 0;
            playClickSound();
        }
        if (keyActive && (justClicked[0] || justClicked[1]) && !keyHovered) {
            activeSetting = nullptr;
            capturedKey = 0;
        }

        const bool canAdd = count < CommandShortcuts::maxShortcuts;
        const bool plusHovered = canAdd && shouldSelect(plusRect, cursorPos);
        dc.fillRoundedRectangle(plusRect, plusHovered ? theme.accent.asAlpha(GuiTheme::alphaAccentFill) : theme.track,
                                round);
        dc.drawSingleLineFitted(plusRect, L"+", theme.mutedAt(canAdd ? GuiTheme::alphaText : GuiTheme::alphaTextMuted),
                                FontSelection::PrimaryRegular, px(13.f), DWRITE_TEXT_ALIGNMENT_CENTER,
                                DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (plusHovered && justClicked[0]) {
            addRequested = true;
            playClickSound();
        }

        const bool deleteHovered = shouldSelect(deleteRect, cursorPos);
        dc.fillRoundedRectangle(deleteRect,
                                deleteHovered ? theme.accent.asAlpha(GuiTheme::alphaAccentFill) : theme.track, round);
        dc.drawSingleLineFitted(deleteRect, L"X", theme.mutedAt(GuiTheme::alphaTextDescription),
                                FontSelection::PrimaryRegular, px(13.f), DWRITE_TEXT_ALIGNMENT_CENTER,
                                DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (deleteHovered && justClicked[0]) {
            deleteIndex = i;
            playClickSound();
        }

        y += rowHeight + gap;
    }

    if (deleteIndex) {
        activeSetting = nullptr;
        capturedKey = 0;
        shortcutCommandFocus = nullptr;
        deselectBoxes(nullptr);
        mod->removeShortcut(*deleteIndex);
    }

    if (addRequested) {
        const size_t index = mod->addShortcut();
        if (index < CommandShortcuts::maxShortcuts) {
            shortcutCommandFocus = mod->commandSetting(index);
            activeSetting = nullptr;
            capturedKey = 0;
            deselectBoxes(nullptr);
        }
    }

    return y;
}

float ClickGUI::drawModuleCard(D2DUtil& dc, Module* mod, d2d::Rect const& tile, Vec2 const& cursorPos) {
    auto* backBuffer = Latite::getRenderer().getBitmap();

    const float headerHeight = tile.getHeight();
    const float pad = px(GuiTheme::spaceSm);
    const float toggleHeight = px(16.f);
    const float toggleWidth = toggleHeight * 2.1f;

    d2d::Rect header { tile.left, tile.top, tile.right, tile.top + headerHeight };
    d2d::Rect toggleRect { header.right - pad - toggleWidth, header.centerY(toggleHeight), header.right - pad,
                           header.centerY(toggleHeight) + toggleHeight };
    d2d::Rect nameRect { header.left + pad, header.top, toggleRect.left - pad, header.bottom };

    const float settingsWidth = header.getWidth() - pad * 2.f;
    const float settingsTop = header.bottom + px(GuiTheme::spaceSm);
    float settingsBottom = settingsTop;
    std::vector<std::pair<float, float>> disabledRows;

    // Draw the settings offscreen first so the card can be sized around them.
    dc.ctx->SetTarget(auxiliaryBitmap.Get());
    dc.ctx->Clear();
    {
        float y = settingsTop;

        const std::wstring description = mod->desc();
        if (!description.empty()) {
            d2d::Rect descRect { header.left + pad, y, header.right - pad, y + headerHeight };
            descRect.bottom = descRect.top + dc.getMeasuredTextHeight(descRect, description,
                                                                     FontSelection::PrimaryRegular, px(11.f), 4.f);
            dc.drawWrappedTextClipped(descRect, description, theme.mutedAt(GuiTheme::alphaTextDescription),
                                      FontSelection::PrimaryRegular, px(11.f));
            y = descRect.bottom + px(GuiTheme::spaceSm);
        }

        auto drawRow = [&](std::shared_ptr<Setting> set) {
            if (!set->visible) return;

            const bool conditionMet = set->shouldRender(*mod->settings);
            const bool disabled = !conditionMet && !set->condition.hideWhenUnmet;
            if (!conditionMet && set->condition.hideWhenUnmet) return;

            disableSettingInteraction = disabled;
            const float newY =
                drawSetting(set.get(), mod->settings.get(), { header.left + pad, y }, dc, settingsWidth, 0.34f);
            disableSettingInteraction = false;

            if ((newY - y) > 2.f) {
                if (disabled) disabledRows.push_back({ y, newY });
                y = newY + px(GuiTheme::spaceSm);
            }
        };

        // Basics stay visible; look-and-feel settings live under one collapsible
        // header so a card does not fill the whole page.
        mod->settings->forEach([&](std::shared_ptr<Setting> set) {
            if (!isVisualSetting(*set) && !set->advanced) drawRow(set);
        });

        // Command Shortcuts stores each row as a hidden Command/Key setting
        // pair, so it gets one custom editor instead of two settings per row.
        if (mod->name() == "commandshortcuts") {
            y = drawCommandShortcutRows(dc, static_cast<CommandShortcuts*>(mod), header.left + pad,
                                        header.right - pad, y, cursorPos);
        }

        bool hasVisuals = false;
        mod->settings->forEach([&](std::shared_ptr<Setting> set) {
            if (set->visible && isVisualSetting(*set)) hasVisuals = true;
        });

        if (hasVisuals) {
            const float headerHeight = px(24.f);
            d2d::Rect visualsHeader { header.left + pad, y, header.right - pad, y + headerHeight };
            bool expanded = expandedVisuals.contains(mod->name());
            const bool hovered = shouldSelect(visualsHeader, cursorPos);

            dc.fillRoundedRectangle(visualsHeader, hovered ? theme.hover : theme.track,
                                    px(style.controlRadius));
            dc.drawSingleLineFitted({ visualsHeader.left + px(10.f), visualsHeader.top,
                                      visualsHeader.right - px(26.f), visualsHeader.bottom },
                                    L"Visuals", theme.mutedAt(GuiTheme::alphaTextDescription),
                                    FontSelection::PrimaryRegular, px(11.f), DWRITE_TEXT_ALIGNMENT_LEADING,
                                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            dc.drawSingleLineFitted({ visualsHeader.right - px(22.f), visualsHeader.top,
                                      visualsHeader.right - px(8.f), visualsHeader.bottom },
                                    expanded ? L"-" : L"+", theme.mutedAt(GuiTheme::alphaTextMuted),
                                    FontSelection::PrimaryRegular, px(13.f), DWRITE_TEXT_ALIGNMENT_CENTER,
                                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

            if (hovered && justClicked[0]) {
                if (expanded) {
                    expandedVisuals.erase(mod->name());
                } else {
                    expandedVisuals.insert(mod->name());
                }
                expanded = !expanded;
                playClickSound();
            }

            y = visualsHeader.bottom + (expanded ? px(GuiTheme::spaceSm) : 0.f);

            if (expanded) {
                mod->settings->forEach([&](std::shared_ptr<Setting> set) {
                    if (isVisualSetting(*set)) drawRow(set);
                });
            }
        }

        // Rarely used settings live under their own collapsible header, so a
        // card stays short until they are needed.
        bool hasAdvanced = false;
        mod->settings->forEach([&](std::shared_ptr<Setting> set) {
            if (set->visible && set->advanced) hasAdvanced = true;
        });

        if (hasAdvanced) {
            const float advancedHeaderHeight = px(24.f);
            d2d::Rect advancedHeader { header.left + pad, y, header.right - pad,
                                       y + advancedHeaderHeight };
            bool expanded = expandedAdvanced.contains(mod->name());
            const bool hovered = shouldSelect(advancedHeader, cursorPos);

            dc.fillRoundedRectangle(advancedHeader, hovered ? theme.hover : theme.track,
                                    px(style.controlRadius));
            dc.drawSingleLineFitted({ advancedHeader.left + px(10.f), advancedHeader.top,
                                      advancedHeader.right - px(26.f), advancedHeader.bottom },
                                    L"Advanced", theme.mutedAt(GuiTheme::alphaTextDescription),
                                    FontSelection::PrimaryRegular, px(11.f), DWRITE_TEXT_ALIGNMENT_LEADING,
                                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            dc.drawSingleLineFitted({ advancedHeader.right - px(22.f), advancedHeader.top,
                                      advancedHeader.right - px(8.f), advancedHeader.bottom },
                                    expanded ? L"-" : L"+", theme.mutedAt(GuiTheme::alphaTextMuted),
                                    FontSelection::PrimaryRegular, px(13.f), DWRITE_TEXT_ALIGNMENT_CENTER,
                                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

            if (hovered && justClicked[0]) {
                if (expanded) {
                    expandedAdvanced.erase(mod->name());
                } else {
                    expandedAdvanced.insert(mod->name());
                }
                expanded = !expanded;
                playClickSound();
            }

            y = advancedHeader.bottom + (expanded ? px(GuiTheme::spaceSm) : 0.f);

            if (expanded) {
                mod->settings->forEach([&](std::shared_ptr<Setting> set) {
                    if (set->advanced) drawRow(set);
                });
            }
        }

        settingsBottom = y;
    }
    dc.ctx->SetTarget(backBuffer);

    const float cardBottom = settingsBottom + pad;
    d2d::Rect card { header.left, header.top, header.right, cardBottom };
    const float round = px(style.cardRadius);

    dc.fillRoundedRectangle(card, theme.card, round);
    dc.drawRoundedRectangle(card, theme.outline, round, 1.f, DrawUtil::OutlinePosition::Inside);

    dc.drawSingleLineFitted(nameRect, mod->getDisplayName(), theme.mutedAt(GuiTheme::alphaText),
                            FontSelection::PrimaryRegular, px(GuiTheme::headerTextSize) * style.typeScale, DWRITE_TEXT_ALIGNMENT_LEADING,
                            DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    if (mod->isNotWorking()) {
        const float badgeSize = px(9.f) * style.typeScale;
        const float nameWidth = dc.getTextSize(mod->getDisplayName(), FontSelection::PrimaryRegular,
                                               px(GuiTheme::headerTextSize) * style.typeScale, false)
                                    .x;
        d2d::Rect badgeRect { nameRect.left + nameWidth + px(7.f), nameRect.top, nameRect.right, nameRect.bottom };
        if (badgeRect.right > badgeRect.left) {
            dc.drawSingleLineFitted(badgeRect, L"* NOT WORKING", d2d::Color(1.f, 0.84f, 0.15f, 1.f),
                                    FontSelection::PrimaryBold, badgeSize, DWRITE_TEXT_ALIGNMENT_LEADING,
                                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        }
    }

    const bool toggleHovered = shouldSelect(toggleRect, cursorPos);
    drawToggle(dc, toggleRect, mod->isEnabled(), toggleHovered ? 1.f : 0.f, mod);

    if (settingsBottom > settingsTop) {
        dc.ctx->DrawBitmap(auxiliaryBitmap.Get());
    }

    for (auto const& [top, bottom] : disabledRows) {
        dc.fillRoundedRectangle({ header.left + pad, top, header.right - pad, bottom }, d2d::Color(0, 0, 0, 0.28f),
                                px(style.controlRadius));
    }

    if (toggleHovered && justClicked[0]) {
        if (mod->isToggleable()) {
            mod->setEnabled(!mod->isEnabled());
        } else {
            mod->setEnabled(true);
        }
        playClickSound();
    } else if (!toggleHovered && shouldSelect(header, cursorPos) && justClicked[0]) {
        expandedModules.erase(mod->name());
    }

    return cardBottom;
}

void ClickGUI::renderLogs(D2DUtil& dc, d2d::Rect const& region, Vec2 const& cursorPos,
                          std::string const& folderName) {
    namespace fs = std::filesystem;
    const fs::path folder = util::GetLatitePath() / folderName;
    std::error_code ec;

    struct Entry {
        fs::path path;
        std::wstring modified;
        unsigned long long size = 0;
    };
    std::vector<Entry> files;

    if (fs::is_directory(folder, ec)) {
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            const auto& item = *it;
            if (!item.is_regular_file(ec)) continue;

            Entry entry;
            entry.path = item.path();

            WIN32_FILE_ATTRIBUTE_DATA data {};
            if (GetFileAttributesExW(entry.path.c_str(), GetFileExInfoStandard, &data)) {
                SYSTEMTIME time {};
                if (FileTimeToSystemTime(&data.ftLastWriteTime, &time)) {
                    wchar_t buffer[32] {};
                    swprintf_s(buffer, L"%04d-%02d-%02d %02d:%02d", time.wYear, time.wMonth, time.wDay, time.wHour,
                               time.wMinute);
                    entry.modified = buffer;
                }
                entry.size = (static_cast<unsigned long long>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
            }
            files.push_back(std::move(entry));
        }
    }

    // Chat logs are named by date; newest first is the useful order for both.
    std::sort(files.begin(), files.end(), [](Entry const& a, Entry const& b) {
        return a.path.filename().wstring() > b.path.filename().wstring();
    });

    const float pad = px(GuiTheme::spaceSm);
    const float rowHeight = px(34.f);
    const float gap = px(6.f);
    float y = region.top - lerpScroll;

    d2d::Rect folderRect { region.left, y, region.right, y + rowHeight };
    const bool folderHovered = shouldSelect(folderRect, cursorPos);
    dc.fillRoundedRectangle(folderRect, folderHovered ? theme.hover : theme.card, px(style.cardRadius));
    dc.drawRoundedRectangle(folderRect, theme.outline, px(style.cardRadius), 1.f, DrawUtil::OutlinePosition::Inside);
    dc.drawSingleLineFitted({ folderRect.left + pad, folderRect.top, folderRect.right - pad - px(130.f), folderRect.bottom },
                            L"Open folder", theme.mutedAt(GuiTheme::alphaText), FontSelection::PrimaryRegular,
                            px(12.f), DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    dc.drawSingleLineFitted({ folderRect.right - pad - px(130.f), folderRect.top, folderRect.right - pad, folderRect.bottom },
                            util::StrToWStr(folderName), theme.mutedAt(GuiTheme::alphaTextMuted),
                            FontSelection::PrimaryRegular, px(10.f), DWRITE_TEXT_ALIGNMENT_TRAILING,
                            DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    if (folderHovered && justClicked[0]) {
        ShellExecuteW(nullptr, L"open", folder.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        playClickSound();
    }
    y = folderRect.bottom + pad;

    if (files.empty()) {
        d2d::Rect empty { region.left + pad, y, region.right - pad, y + px(44.f) };
        dc.drawWrappedTextClipped(empty, L"No log files yet.", theme.mutedAt(GuiTheme::alphaTextMuted),
                                  FontSelection::PrimaryRegular, px(11.f));
        y = empty.bottom;
    }

    for (const auto& entry : files) {
        d2d::Rect row { region.left, y, region.right, y + rowHeight };
        const bool hovered = shouldSelect(row, cursorPos);

        dc.fillRoundedRectangle(row, hovered ? theme.hover : theme.card, px(style.cardRadius));
        dc.drawRoundedRectangle(row, theme.outline, px(style.cardRadius), 1.f, DrawUtil::OutlinePosition::Inside);

        const float openWidth = px(54.f);
        const float metaWidth = px(150.f);
        dc.drawSingleLineFitted({ row.left + pad, row.top, row.right - pad - openWidth - metaWidth, row.bottom },
                                entry.path.filename().wstring(), theme.mutedAt(GuiTheme::alphaText),
                                FontSelection::PrimaryRegular, px(12.f), DWRITE_TEXT_ALIGNMENT_LEADING,
                                DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

        wchar_t meta[96] {};
        swprintf_s(meta, L"%s  %.1f KB", entry.modified.c_str(), static_cast<double>(entry.size) / 1024.0);
        dc.drawSingleLineFitted({ row.right - pad - openWidth - metaWidth, row.top, row.right - pad - openWidth,
                                  row.bottom },
                                meta, theme.mutedAt(GuiTheme::alphaTextMuted), FontSelection::PrimaryRegular,
                                px(10.f), DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

        d2d::Rect openRect { row.right - pad - openWidth, row.centerY(px(22.f)), row.right - pad,
                             row.centerY(px(22.f)) + px(22.f) };
        dc.fillRoundedRectangle(openRect, theme.track, px(style.controlRadius));
        dc.drawSingleLineFitted(openRect, L"Open", theme.mutedAt(GuiTheme::alphaText), FontSelection::PrimaryBold,
                                px(10.f), DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

        if (hovered && justClicked[0]) {
            ShellExecuteW(nullptr, L"open", entry.path.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            playClickSound();
        }

        y = row.bottom + gap;
    }

    scrollMax = std::max(0.f, (y + lerpScroll) - region.top - region.getHeight());
    scroll = std::clamp(scroll, 0.f, scrollMax);
}

void ClickGUI::renderItems(D2DUtil& dc, GuiNode& node, d2d::Rect const& region, Vec2 const& cursorPos) {
    if (node.kind == NodeKind::Plugins) {
        renderPlugins(dc, region, cursorPos);
        return;
    }

    if (node.kind == NodeKind::Profiles) {
        renderProfiles(dc, region, cursorPos);
        return;
    }

    if (node.kind == NodeKind::LogFileList) {
        renderLogs(dc, region, cursorPos, node.logFolder);
        return;
    }

    auto items = itemsFor(node);

    const std::wstring search = lowercase(searchTextBox.getText());
    if (!search.empty()) {
        const bool fuzzy = Latite::get().getFuzzySearch();
        auto matches = [&](std::wstring const& text) {
            return fuzzy ? fuzzyContains(text, search) : containsSearch(text, search);
        };

        std::erase_if(items, [&](GuiItem const& item) {
            if (item.mod) {
                return !(matches(item.mod->getDisplayName()) || matches(item.mod->desc()) ||
                         matches(util::StrToWStr(item.mod->name())));
            }
            if (item.setting) {
                auto& set = *item.setting;
                if (set.enumData) {
                    for (auto& entry : *set.enumData->getEntries()) {
                        if (matches(entry.name()) || matches(entry.desc())) return false;
                    }
                }
                return !(matches(set.getDisplayName()) || matches(set.desc()) ||
                         matches(util::StrToWStr(set.name())));
            }
            return !matches(item.label);
        });
    }

    if (node.kind == NodeKind::ConfigGroup || node.kind == NodeKind::SettingGroup) {
        SettingGroup* group = &Latite::getSettings();
        if (node.kind == NodeKind::SettingGroup) {
            if (auto* menuGroup = Latite::get().menu.groupByName(node.settingGroup)) group = menuGroup;
        }
        renderConfigItems(dc, items, region, cursorPos, *group);
        return;
    }

    if (items.empty() && search.empty()) {
        scrollMax = 0.f;
        renderEmptyState(dc, region, node, cursorPos);
        return;
    }

    const GuiLayout layout = layoutFor(node.id);
    const bool grid = layout == GuiLayout::Grid;
    const int columns = grid ? 3 : 1;
    const float gap = px(GuiTheme::spaceSm);
    const float itemWidth = (region.getWidth() - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    const float tileHeight = px(grid ? GuiTheme::tileHeightGrid : GuiTheme::tileHeightList) * style.density;
    const float round = px(style.cardRadius);

    scroll = std::clamp(scroll, 0.f, scrollMax);
    // Snappier follow, so scrolling does not feel like it lags behind the wheel.
    lerpScroll = std::lerp(lerpScroll, scroll,
                           std::clamp(Latite::getRenderer().getDeltaTime() * 0.45f * style.motionSpeed, 0.f, 1.f));

    float cursorY = 0.f;
    int column = 0;
    bool first = true;

    for (auto& item : items) {
        const bool expanded = item.mod != nullptr && expandedModules.contains(item.mod->name());

        if (expanded && column != 0) {
            cursorY += tileHeight + gap;
            column = 0;
        }

        const float width = expanded ? region.getWidth() : itemWidth;
        const float x = region.left + static_cast<float>(column) * (itemWidth + gap);
        const float top = region.top - lerpScroll + cursorY;
        d2d::Rect tile { x, top, x + width, top + tileHeight };

        if (expanded) {
            const float bottom = drawModuleCard(dc, item.mod, tile, cursorPos);
            cursorY += (bottom - top) + gap;
            column = 0;
            first = false;
            continue;
        }

        const bool hovered = shouldSelect(tile, cursorPos);
        dc.fillRoundedRectangle(tile, theme.card, round);

        if (item.mod && item.mod->isEnabled()) {
            dc.drawRoundedRectangle(tile, theme.accent.asAlpha(GuiTheme::alphaAccentLine), round, 1.f,
                                    DrawUtil::OutlinePosition::Inside);
        } else if (hovered) {
            dc.fillRoundedRectangle(tile, theme.hover, round);
        } else {
            dc.drawRoundedRectangle(tile, theme.outline, round, 1.f, DrawUtil::OutlinePosition::Inside);
        }

        const float pad = px(GuiTheme::spaceSm);

        if (item.setting) {
            drawSetting(item.setting, &Latite::getSettings(), { tile.left + pad, tile.top + pad }, dc,
                        tile.getWidth() - pad * 2.f, 0.38f);
        } else if (item.mod) {
            const float toggleHeight = px(16.f);
            const float toggleWidth = toggleHeight * 2.1f;
            d2d::Rect toggleRect { tile.right - pad - toggleWidth, tile.centerY(toggleHeight), tile.right - pad,
                                   tile.centerY(toggleHeight) + toggleHeight };
            d2d::Rect textRect { tile.left + pad, tile.top + px(6.f), toggleRect.left - pad, tile.bottom - px(4.f) };

            const bool toggleHovered = shouldSelect(toggleRect, cursorPos);
            if (toggleHovered && justClicked[0]) {
                if (item.mod->isToggleable()) {
                    item.mod->setEnabled(!item.mod->isEnabled());
                } else {
                    item.mod->setEnabled(true);
                }
                playClickSound();
            } else if (hovered && justClicked[0]) {
                expandedModules.insert(item.mod->name());
            }

            // Description is always present, in muted text under the label.
            const std::wstring description = item.mod->desc();
            if (description.empty()) {
                dc.drawSingleLineFitted(textRect, item.mod->getDisplayName(), theme.mutedAt(GuiTheme::alphaText),
                                        FontSelection::PrimaryRegular, px(GuiTheme::headerTextSize) * style.typeScale,
                                        DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            } else {
                const float labelHeight = px(17.f);
                d2d::Rect nameRect = textRect;
                nameRect.bottom = std::min(textRect.top + labelHeight, textRect.bottom);
                d2d::Rect descRect { textRect.left, nameRect.bottom, textRect.right, textRect.bottom };

                dc.drawSingleLineFitted(nameRect, item.mod->getDisplayName(), theme.mutedAt(GuiTheme::alphaText),
                                        FontSelection::PrimaryRegular, px(GuiTheme::headerTextSize) * style.typeScale,
                                        DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

                const float descSize = px(10.f);
                dc.drawSingleLineFitted(
                    descRect, dc.ellipsizeToWidth(description, FontSelection::PrimaryRegular, descSize,
                                                  descRect.getWidth()),
                    theme.mutedAt(GuiTheme::alphaTextDescription), FontSelection::PrimaryRegular, descSize,
                    DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
            drawToggle(dc, toggleRect, item.mod->isEnabled(), toggleHovered ? 1.f : 0.f, item.mod);
        } else {
            d2d::Rect buttonRect { tile.left + pad, tile.top + pad, tile.right - pad, tile.bottom - pad };
            dc.fillRoundedRectangle(buttonRect,
                                    hovered ? theme.accent.asAlpha(GuiTheme::alphaAccentFill) : theme.track,
                                    px(style.controlRadius));
            dc.drawSingleLineFitted(buttonRect, item.label, theme.mutedAt(GuiTheme::alphaText),
                                    FontSelection::PrimaryRegular, px(12.f), DWRITE_TEXT_ALIGNMENT_CENTER,
                                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

            if (hovered && justClicked[0]) {
                playClickSound();
                if (item.action) item.action();
            }
        }

        first = false;
        ++column;
        if (column >= columns) {
            column = 0;
            cursorY += tileHeight + gap;
        }
    }

    if (column != 0) cursorY += tileHeight + gap;

    scrollMax = std::max(0.f, cursorY - gap - region.getHeight());

    // Sticky header: once a long grid is scrolled, pin the name of the sidebar
    // group the rows belong to just under the toolbar so context never scrolls
    // away.
    stickyHeader.clear();
    if (grid && lerpScroll > px(GuiTheme::spaceMd)) stickyHeader = titleCase(node.label);

    drawScrollbar(dc, region, cursorPos);
}

void ClickGUI::drawScrollbar(D2DUtil& dc, d2d::Rect const& region, Vec2 const& cursorPos) {
    if (scrollMax <= 0.f) {
        scrollbarTrackRect = {};
        scrollbarThumbRect = {};
        return;
    }

    const float trackWidth = px(4.f);
    const float trackX = region.right - trackWidth;
    d2d::Rect track { trackX, region.top, trackX + trackWidth, region.bottom };
    const float thumbHeight =
        std::max(px(28.f), region.getHeight() * (region.getHeight() / (region.getHeight() + scrollMax)));
    float thumbY = track.top + ((track.getHeight() - thumbHeight) * (scroll / scrollMax));
    scrollbarTrackRect = track;
    scrollbarThumbRect = { track.left, thumbY, track.right, thumbY + thumbHeight };

    if (!colorPicker.setting && justClicked[0] && scrollbarTrackRect.contains(cursorPos)) {
        draggingScrollbar = true;
        if (scrollbarThumbRect.contains(cursorPos)) {
            scrollbarDragOffset = cursorPos.y - scrollbarThumbRect.top;
        } else {
            scrollbarDragOffset = scrollbarThumbRect.getHeight() * 0.5f;
            updateScrollbarDrag(cursorPos);
            thumbY = track.top + ((track.getHeight() - thumbHeight) * (scroll / scrollMax));
            scrollbarThumbRect = { track.left, thumbY, track.right, thumbY + thumbHeight };
        }
    }

    dc.fillRoundedRectangle(scrollbarTrackRect, theme.track, trackWidth * 0.5f);
    dc.fillRoundedRectangle(scrollbarThumbRect, draggingScrollbar || scrollbarThumbRect.contains(cursorPos)
                                                    ? theme.accent
                                                    : theme.thumb,
                            trackWidth * 0.5f);
}

void ClickGUI::renderProfiles(D2DUtil& dc, d2d::Rect const& region, Vec2 const& cursorPos) {
    stickyHeader.clear();
    disableSettingInteraction = false;

    scroll = std::clamp(scroll, 0.f, scrollMax);
    lerpScroll =
        std::lerp(lerpScroll, scroll, std::clamp(Latite::getRenderer().getDeltaTime() * 0.45f * style.motionSpeed, 0.f, 1.f));

    if (profilePending.action != ProfilePendingAction::None &&
        std::chrono::steady_clock::now() - profilePending.at > std::chrono::seconds(6)) {
        clearProfilePending();
    }

    auto& configs = Latite::getConfigManager();
    const auto profiles = configs.getProfiles();

    auto profileLabel = [](std::wstring const& name) {
        return _wcsicmp(name.c_str(), L"default") == 0 ? std::wstring(L"Default") : name;
    };

    std::wstring activeProfile;
    for (auto const& name : profiles) {
        if (configs.isProfileLoaded(name)) {
            activeProfile = name;
            break;
        }
    }

    const float gap = px(GuiTheme::spaceSm);
    const float width = region.getWidth() - px(12.f);
    const float pad = px(GuiTheme::spaceSm);
    const float round = px(style.cardRadius);
    const float addHeight = px(58.f);
    const float cardHeight = px(64.f);

    float y = region.top - lerpScroll;
    float contentHeight = 0.f;

    // Add is a normal card at the top of the page: one click opens the naming
    // dialog, and creating it snapshots the current client state.
    d2d::Rect addRect { region.left, y, region.left + width, y + addHeight };
    const bool addHovered = shouldSelect(addRect, cursorPos);
    dc.fillRoundedRectangle(addRect, theme.card, round);
    if (addHovered) dc.fillRoundedRectangle(addRect, theme.hover, round);
    dc.drawRoundedRectangle(addRect, theme.outline, round, 1.f, DrawUtil::OutlinePosition::Inside);

    const float plusSize = px(26.f);
    d2d::Rect plusRect { addRect.left + pad, addRect.centerY(plusSize), addRect.left + pad + plusSize,
                         addRect.centerY(plusSize) + plusSize };
    dc.fillRoundedRectangle(plusRect, theme.accent.asAlpha(GuiTheme::alphaAccentFill), plusSize * 0.5f);
    dc.drawSingleLineFitted(plusRect, L"+", theme.accent, FontSelection::PrimaryRegular, px(18.f),
                            DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    d2d::Rect addName { plusRect.right + px(10.f), addRect.top + px(8.f), addRect.right - pad,
                        addRect.top + px(31.f) };
    d2d::Rect addDesc { addName.left, addName.bottom - px(1.f), addName.right, addRect.bottom - px(7.f) };
    dc.drawSingleLineFitted(addName, L"Add profile", theme.mutedAt(GuiTheme::alphaText),
                            FontSelection::PrimarySemilight, px(13.f), DWRITE_TEXT_ALIGNMENT_LEADING,
                            DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    dc.drawSingleLineFitted(addDesc, L"Save your current settings as a new profile.",
                            theme.mutedAt(GuiTheme::alphaTextDescription), FontSelection::PrimaryRegular, px(10.f),
                            DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    if (addHovered && justClicked[0]) {
        playClickSound();
        openProfileDialog();
    }

    y += addHeight + gap;
    contentHeight += addHeight + gap;

    // Changes are still saved automatically when the menu closes; say so on
    // the page instead of leaving the user to guess where they go.
    const std::wstring autoSaveText =
        activeProfile.empty()
            ? L"Auto-saving: changes are saved to the active profile when this menu closes."
            : L"Auto-saving to \"" + profileLabel(activeProfile) + L"\" when this menu closes.";
    d2d::Rect autoSaveRect { region.left + px(2.f), y, region.left + width, y + px(22.f) };
    dc.drawSingleLineFitted(autoSaveRect, autoSaveText, theme.mutedAt(GuiTheme::alphaTextDescription),
                            FontSelection::PrimaryRegular, px(10.f), DWRITE_TEXT_ALIGNMENT_LEADING,
                            DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    y += px(22.f) + gap;
    contentHeight += px(22.f) + gap;

    if (profiles.empty()) {
        d2d::Rect empty { region.left + pad, y + px(10.f), region.left + width - pad, y + px(44.f) };
        dc.drawSingleLineFitted(empty, L"No profiles yet. Add one above to save your current setup.",
                                theme.mutedAt(GuiTheme::alphaTextMuted), FontSelection::PrimaryRegular, px(11.f),
                                DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        contentHeight += px(56.f);
    } else {
        for (auto const& name : profiles) {
            const bool active = configs.isProfileLoaded(name);
            const bool isDefault = _wcsicmp(name.c_str(), L"default") == 0;
            const std::wstring label = profileLabel(name);
            const bool loadArmed =
                profilePending.action == ProfilePendingAction::Load && profilePending.name == name;
            const bool deleteArmed =
                profilePending.action == ProfilePendingAction::Delete && profilePending.name == name;

            d2d::Rect card { region.left, y, region.left + width, y + cardHeight };
            const bool hovered = shouldSelect(card, cursorPos);

            dc.fillRoundedRectangle(card, theme.card, round);
            if (hovered) dc.fillRoundedRectangle(card, theme.hover, round);
            if (loadArmed || deleteArmed) {
                dc.fillRoundedRectangle(card, d2d::Color::RGB(0xC0, 0x4B, 0x3F).asAlpha(0.18f), round);
            }

            const d2d::Color border = loadArmed || deleteArmed
                                          ? d2d::Color::RGB(0xC0, 0x4B, 0x3F).asAlpha(0.90f)
                                          : (active ? theme.accent.asAlpha(GuiTheme::alphaAccentLine) : theme.outline);
            dc.drawRoundedRectangle(card, border, round, 1.f, DrawUtil::OutlinePosition::Inside);

            const float buttonHeight = px(26.f);
            const float buttonY = card.centerY(buttonHeight);
            const float deleteWidth = px(62.f);
            const float overwriteWidth = px(76.f);
            const float buttonGap = px(6.f);

            d2d::Rect deleteRect {};
            if (!isDefault) {
                deleteRect = { card.right - pad - deleteWidth, buttonY, card.right - pad, buttonY + buttonHeight };
            }
            const float overwriteRight = isDefault ? card.right - pad : deleteRect.left - buttonGap;
            d2d::Rect overwriteRect { overwriteRight - overwriteWidth, buttonY, overwriteRight,
                                      buttonY + buttonHeight };

            const bool deleteHovered = !isDefault && shouldSelect(deleteRect, cursorPos);
            const bool overwriteHovered = shouldSelect(overwriteRect, cursorPos);

            if (!isDefault) {
                dc.fillRoundedRectangle(deleteRect,
                                        deleteArmed ? d2d::Color::RGB(0xC0, 0x4B, 0x3F).asAlpha(0.55f)
                                                    : (deleteHovered ? theme.hover : theme.track),
                                        px(style.controlRadius));
                dc.drawRoundedRectangle(deleteRect, deleteArmed ? border : theme.outline, px(style.controlRadius),
                                        1.f, DrawUtil::OutlinePosition::Inside);
                dc.drawSingleLineFitted(deleteRect, deleteArmed ? L"Confirm" : L"Delete",
                                        theme.mutedAt(GuiTheme::alphaText), FontSelection::PrimaryRegular, px(10.f),
                                        DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }

            // Manual save into this profile; it writes the current settings
            // without switching the active profile.
            dc.fillRoundedRectangle(overwriteRect,
                                    overwriteHovered ? theme.accent.asAlpha(GuiTheme::alphaAccentFill)
                                                     : theme.track,
                                    px(style.controlRadius));
            dc.drawRoundedRectangle(overwriteRect,
                                    overwriteHovered ? theme.accent.asAlpha(GuiTheme::alphaAccentLine)
                                                     : theme.outline,
                                    px(style.controlRadius), 1.f, DrawUtil::OutlinePosition::Inside);
            dc.drawSingleLineFitted(overwriteRect, L"Overwrite", theme.mutedAt(GuiTheme::alphaText),
                                    FontSelection::PrimaryRegular, px(10.f), DWRITE_TEXT_ALIGNMENT_CENTER,
                                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

            d2d::Rect nameRect { card.left + pad, card.top + px(8.f), overwriteRect.left - pad,
                                 card.top + px(31.f) };
            d2d::Rect descRect { nameRect.left, nameRect.bottom - px(1.f), nameRect.right,
                                 card.bottom - px(7.f) };

            std::wstring description = active ? L"Active - auto-saves when the menu closes."
                                              : L"Click to load this profile.";
            if (isDefault && !active) description = L"Base profile. Click to load or overwrite it.";
            if (loadArmed) description = L"Click again to load and replace your current settings.";
            else if (deleteArmed) description = L"Click Confirm to delete this profile.";

            dc.drawSingleLineFitted(nameRect, label, active ? theme.accent : theme.mutedAt(GuiTheme::alphaText),
                                    FontSelection::PrimarySemilight, px(13.f), DWRITE_TEXT_ALIGNMENT_LEADING,
                                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            dc.drawSingleLineFitted(descRect, description,
                                    loadArmed || deleteArmed ? border
                                                             : theme.mutedAt(GuiTheme::alphaTextDescription),
                                    FontSelection::PrimaryRegular, px(10.f), DWRITE_TEXT_ALIGNMENT_LEADING,
                                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

            if (justClicked[0] && deleteHovered) {
                playClickSound();
                if (deleteArmed) {
                    deleteProfile(name);
                } else {
                    profilePending = { ProfilePendingAction::Delete, name, std::chrono::steady_clock::now() };
                }
            } else if (justClicked[0] && overwriteHovered) {
                playClickSound();
                if (configs.saveTo(name)) {
                    Latite::getNotifications().push(L"Saved current settings to \"" + label + L"\".");
                } else {
                    Latite::getNotifications().push(L"Could not overwrite \"" + label + L"\".");
                }
                clearProfilePending();
            } else if (justClicked[0] && hovered) {
                playClickSound();
                if (loadArmed) {
                    loadProfile(name);
                } else {
                    profilePending = { ProfilePendingAction::Load, name, std::chrono::steady_clock::now() };
                }
            }

            y += cardHeight + gap;
            contentHeight += cardHeight + gap;
        }
    }

    scrollMax = std::max(0.f, contentHeight - region.getHeight());
    drawScrollbar(dc, region, cursorPos);
}

void ClickGUI::sortMarketPlugins() {
    // Installed first, then by name, so the plugins you can uninstall stay at
    // the top of the page instead of being buried in the market list.
    std::ranges::stable_sort(marketPlugins, [](MarketPlugin const& left, MarketPlugin const& right) {
        if (left.installed != right.installed) return left.installed;
        return left.name < right.name;
    });
}

void ClickGUI::startMarketFetch() {
    if (!marketFetch) marketFetch = std::make_shared<MarketFetchState>();
    if (marketFetch->running.exchange(true)) return;

    auto state = marketFetch;
    std::thread([state]() {
        inflight::BackgroundTask task;
        auto plugins = Latite::getPluginManager().fetchPluginsFromMarket();

        std::vector<MarketPlugin> converted;
        converted.reserve(plugins.size());
        for (auto& plugin : plugins) {
            MarketPlugin entry;
            entry.id = std::move(plugin.id);
            entry.name = std::move(plugin.name);
            entry.author = std::move(plugin.author);
            entry.version = std::move(plugin.version);
            entry.desc = std::move(plugin.desc);
            entry.installed = PluginManager::isPluginInstalled(entry.id);
            converted.push_back(std::move(entry));
        }

        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->plugins = std::move(converted);
        }
        state->done.store(true);
        state->running.store(false);
    }).detach();
}

void ClickGUI::pollMarketFetch() {
    if (!marketFetch || !marketFetch->done.exchange(false)) return;

    std::vector<MarketPlugin> fetched;
    {
        std::lock_guard<std::mutex> lock(marketFetch->mutex);
        fetched.swap(marketFetch->plugins);
    }

    for (auto& plugin : fetched) {
        const bool known = std::ranges::any_of(
            marketPlugins, [&](MarketPlugin const& entry) { return entry.id == plugin.id; });
        if (known) continue;
        marketPlugins.push_back(std::move(plugin));
    }
    sortMarketPlugins();
}

void ClickGUI::loadMarketPlugins() {
    marketLoaded = true;
    marketPlugins.clear();

    // Local plugins are a fast filesystem read, so they appear at once instead
    // of waiting for the market's network requests.
    auto local = Latite::getPluginManager().fetchPlugins();
    marketPlugins.reserve(local.size());
    for (auto& plugin : local) {
        MarketPlugin entry;
        entry.id = std::move(plugin.id);
        entry.name = std::move(plugin.name);
        entry.author = std::move(plugin.author);
        entry.version = std::move(plugin.version);
        entry.desc = plugin.desc.empty() ? std::wstring(L"Installed locally.") : std::move(plugin.desc);
        entry.installed = true;
        marketPlugins.push_back(std::move(entry));
    }

    sortMarketPlugins();
    startMarketFetch();
}

void ClickGUI::renderPlugins(D2DUtil& dc, d2d::Rect const& region, Vec2 const& cursorPos) {
    stickyHeader.clear();
    disableSettingInteraction = false;

    // Local plugins load instantly; the market fetch fills in behind them.
    if (!marketLoaded) loadMarketPlugins();
    pollMarketFetch();

    scroll = std::clamp(scroll, 0.f, scrollMax);
    lerpScroll =
        std::lerp(lerpScroll, scroll, std::clamp(Latite::getRenderer().getDeltaTime() * 0.45f * style.motionSpeed, 0.f, 1.f));

    const float gap = px(GuiTheme::spaceSm);
    const float width = region.getWidth() - px(12.f);
    const float pad = px(GuiTheme::spaceSm);
    const float round = px(style.cardRadius);

    float y = region.top - lerpScroll;
    float contentHeight = 0.f;

    const float refreshWidth = px(72.f);
    d2d::Rect header { region.left, y, region.left + width, y + px(44.f) };
    d2d::Rect refresh { header.right - refreshWidth, header.top + px(2.f), header.right, header.bottom - px(2.f) };
    const bool refreshHovered = shouldSelect(refresh, cursorPos);

    d2d::Rect title { header.left, header.top, refresh.left - gap, header.top + px(25.f) };
    d2d::Rect subtitle { header.left, header.top + px(22.f), refresh.left - gap, header.bottom };
    dc.drawSingleLineFitted(title, L"Plugin Market", theme.mutedAt(GuiTheme::alphaText),
                            FontSelection::PrimarySemilight, px(16.f), DWRITE_TEXT_ALIGNMENT_LEADING,
                            DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    const std::wstring subtitleText = (marketFetch && marketFetch->running.load())
                                          ? L"Loading the market in the background..."
                                          : L"Community plugins from LatiteScripting.";
    dc.drawSingleLineFitted(subtitle, subtitleText,
                            theme.mutedAt(GuiTheme::alphaTextDescription), FontSelection::PrimaryRegular, px(10.f),
                            DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    dc.fillRoundedRectangle(refresh, refreshHovered ? theme.hover : theme.track, px(style.controlRadius));
    dc.drawSingleLineFitted(refresh, L"Refresh", theme.mutedAt(GuiTheme::alphaText), FontSelection::PrimaryRegular,
                            px(11.f), DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    if (justClicked[0] && refreshHovered) {
        playClickSound();
        loadMarketPlugins();
    }

    y += header.getHeight() + gap;
    contentHeight += header.getHeight() + gap;

    const std::wstring search = lowercase(searchTextBox.getText());
    const bool fuzzy = Latite::get().getFuzzySearch();
    auto matches = [&](MarketPlugin const& plugin) {
        if (search.empty()) return true;
        auto test = [&](std::wstring const& text) {
            return fuzzy ? fuzzyContains(text, search) : containsSearch(text, search);
        };
        return test(plugin.name) || test(plugin.author) || test(plugin.desc);
    };

    std::vector<MarketPlugin*> visible;
    visible.reserve(marketPlugins.size());
    for (auto& plugin : marketPlugins) {
        if (matches(plugin)) visible.push_back(&plugin);
    }

    if (visible.empty()) {
        d2d::Rect empty { region.left + pad, y + px(12.f), region.left + width - pad, y + px(60.f) };
        const std::wstring message = marketPlugins.empty()
                                         ? L"No plugins available. Check your connection and press Refresh."
                                         : L"No plugins match your search.";
        dc.drawSingleLineFitted(empty, message, theme.mutedAt(GuiTheme::alphaTextMuted),
                                FontSelection::PrimaryRegular, px(11.f), DWRITE_TEXT_ALIGNMENT_LEADING,
                                DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        contentHeight += px(72.f);
        scrollMax = std::max(0.f, contentHeight - region.getHeight());
        drawScrollbar(dc, region, cursorPos);
        return;
    }

    const float cardHeight = px(82.f);
    const float actionWidth = px(84.f);
    const float actionHeight = px(28.f);

    for (auto* plugin : visible) {
        d2d::Rect card { region.left, y, region.left + width, y + cardHeight };
        const bool hovered = shouldSelect(card, cursorPos);
        const bool installed = plugin->installed;

        dc.fillRoundedRectangle(card, theme.card, round);
        if (hovered) dc.fillRoundedRectangle(card, theme.hover, round);
        dc.drawRoundedRectangle(card, installed ? theme.accent.asAlpha(GuiTheme::alphaAccentLine) : theme.outline,
                                round, 1.f, DrawUtil::OutlinePosition::Inside);

        d2d::Rect action { card.right - pad - actionWidth, card.centerY(actionHeight), card.right - pad,
                           card.centerY(actionHeight) + actionHeight };
        const bool actionHovered = shouldSelect(action, cursorPos);
        const bool confirmingUninstall = installed && pendingUninstallPlugin == plugin->id;
        d2d::Rect name { card.left + pad, card.top + px(8.f), action.left - pad, card.top + px(30.f) };
        d2d::Rect meta { name.left, name.bottom - px(1.f), name.right, card.top + px(45.f) };
        d2d::Rect desc { name.left, meta.bottom - px(1.f), name.right, card.bottom - px(8.f) };

        std::wstring metaText = L"by " + plugin->author;
        if (!plugin->version.empty()) metaText += L"  \u00b7  v" + plugin->version;

        dc.drawSingleLineFitted(name, plugin->name, theme.mutedAt(GuiTheme::alphaText),
                                FontSelection::PrimaryRegular, px(15.f), DWRITE_TEXT_ALIGNMENT_LEADING,
                                DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        dc.drawSingleLineFitted(meta,
                                dc.ellipsizeToWidth(metaText, FontSelection::PrimaryRegular, px(10.f), meta.getWidth()),
                                theme.mutedAt(GuiTheme::alphaTextDescription), FontSelection::PrimaryRegular, px(10.f),
                                DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        dc.drawSingleLineFitted(desc,
                                dc.ellipsizeToWidth(plugin->desc, FontSelection::PrimaryRegular, px(10.f), desc.getWidth()),
                                theme.mutedAt(GuiTheme::alphaTextDescription), FontSelection::PrimaryRegular, px(10.f),
                                DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        const d2d::Color uninstallText = d2d::Color(1.f, 0.48f, 0.44f, 1.f);
        const d2d::Color actionFill = !installed && actionHovered ? theme.accent.asAlpha(GuiTheme::alphaAccentFill)
                                  : (confirmingUninstall && actionHovered ? theme.hover : theme.track);
        dc.fillRoundedRectangle(action, actionFill, px(style.controlRadius));
        dc.drawRoundedRectangle(action, installed ? theme.outline : theme.accent.asAlpha(GuiTheme::alphaAccentLine),
                                px(style.controlRadius), 1.f, DrawUtil::OutlinePosition::Inside);
        dc.drawSingleLineFitted(action, !installed ? L"Install" : (confirmingUninstall ? L"Confirm" : L"Uninstall"),
                                installed ? uninstallText : theme.mutedAt(GuiTheme::alphaText),
                                FontSelection::PrimaryRegular, px(10.f), DWRITE_TEXT_ALIGNMENT_CENTER,
                                DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        if (justClicked[0] && actionHovered) {
            playClickSound();
            if (!installed) {
                auto result = PluginManager::installScript(plugin->id);
                if (!result.has_value()) {
                    Latite::getNotifications().push(util::StrToWStr(result.error()));
                } else {
                    plugin->installed = true;
                    Latite::getNotifications().push(L"Installed " + plugin->name + L". Run .plugin load " +
                                                    util::StrToWStr(plugin->id) + L" to start it.");
                }
            } else if (confirmingUninstall) {
                // Unloading Chakra contexts on the render thread crashes, so the
                // uninstall runs through the plugin manager's game-thread queue.
                Latite::getPluginManager().queueUninstall(plugin->id);
                plugin->installed = false;
                pendingUninstallPlugin.clear();
                Latite::getNotifications().push(L"Uninstalling " + plugin->name + L"...");
            } else {
                pendingUninstallPlugin = plugin->id;
            }
        }

        y += cardHeight + gap;
        contentHeight += cardHeight + gap;
    }

    scrollMax = std::max(0.f, contentHeight - region.getHeight());
    drawScrollbar(dc, region, cursorPos);
}

void ClickGUI::openProfileDialog() {
    clearProfilePending();
    searchTextBox.setSelected(false);
    for (auto& [setting, box] : settingBoxes) {
        (void)setting;
        if (box) box->setSelected(false);
    }
    for (auto& box : pickerTextBoxes) box.setSelected(false);

    profileDialog = {};
    profileDialog.open = true;
    profileDialogRect = {};
    profileNameRect = {};
    profileCancelRect = {};
    profileCreateRect = {};
    profileCaretFromClick = false;
    profileCreateRequested = false;
    profileNameBox.reset();
    profileNameBox.setCaretLocation(0);
    profileNameBox.setSelected(true);
}

void ClickGUI::closeProfileDialog() {
    profileDialog.open = false;
    profileDialog.error.clear();
    profileDialog.errorFor.clear();
    profileCaretFromClick = false;
    profileCreateRequested = false;
    profileNameBox.setSelected(false);
}

void ClickGUI::clearProfilePending() {
    profilePending = {};
}

void ClickGUI::createProfileFromDialog() {
    auto& configs = Latite::getConfigManager();
    const std::wstring name = ConfigManager::normalizeProfileName(profileNameBox.getText());
    const std::wstring error = configs.profileNameError(name);
    if (!error.empty()) {
        profileDialog.error = error;
        profileDialog.errorFor = profileNameBox.getText();
        return;
    }

    if (!configs.saveTo(name)) {
        profileDialog.error = L"Could not save the profile. Check the Configs folder.";
        profileDialog.errorFor = profileNameBox.getText();
        return;
    }

    closeProfileDialog();
    Latite::getNotifications().push(L"Saved profile \"" + name + L"\".");
}

void ClickGUI::loadProfile(std::wstring const& name) {
    auto& configs = Latite::getConfigManager();
    if (!configs.saveCurrentConfig()) {
        Latite::getNotifications().push(L"Could not save the current settings before loading.");
        return;
    }
    if (!configs.loadUserConfig(name)) {
        Latite::getNotifications().push(L"Could not load profile \"" + name + L"\".");
        return;
    }

    configs.applyGlobalConfig();
    configs.applyModuleConfig();
    clearProfilePending();
    Latite::getNotifications().push(L"Loaded profile \"" + name + L"\".");
}

void ClickGUI::deleteProfile(std::wstring const& name) {
    if (!Latite::getConfigManager().deleteProfile(name)) {
        Latite::getNotifications().push(L"Could not delete profile \"" + name + L"\".");
        return;
    }

    clearProfilePending();
    Latite::getNotifications().push(L"Deleted profile \"" + name + L"\".");
}

void ClickGUI::drawProfileDialog(D2DUtil& dc) {
    const auto screen = Latite::getRenderer().getScreenSize();
    const auto cursorPos = SDK::ClientInstance::get()->cursorPos;

    // Keep the dialog in the same coordinate space as the rest of the menu.
    // Centering it on the screen instead made its small buttons hard to hit on
    // some window/DPI layouts.
    const float width = std::min(px(440.f), rect.getWidth() - px(48.f));
    const float height = std::min(px(244.f), rect.getHeight() - px(32.f));
    d2d::Rect dialog { rect.center().x - width * 0.5f, rect.center().y - height * 0.5f,
                       rect.center().x + width * 0.5f, rect.center().y + height * 0.5f };
    profileDialogRect = dialog;

    // The click handler tests raw cursor coordinates, so paint the modal in that
    // same space. A transform left on the context by another overlay would
    // otherwise shift the visible dialog away from its own hitboxes.
    D2D1::Matrix3x2F savedTransform;
    dc.ctx->GetTransform(&savedTransform);
    dc.ctx->SetTransform(D2D1::Matrix3x2F::Identity());

    if (!profileDialog.error.empty() && profileDialog.errorFor != profileNameBox.getText()) {
        profileDialog.error.clear();
    }

    dc.fillRectangle({ 0.f, 0.f, screen.width, screen.height }, d2d::Color(0.f, 0.f, 0.f, 0.48f));
    dc.fillRoundedRectangle(dialog, theme.panel, px(style.panelRadius));
    dc.drawRoundedRectangle(dialog, theme.outline, px(style.panelRadius), 1.f, DrawUtil::OutlinePosition::Inside);

    const float pad = px(GuiTheme::spaceMd);
    float y = dialog.top + px(18.f);

    d2d::Rect title { dialog.left + pad, y, dialog.right - pad, y + px(24.f) };
    dc.drawSingleLineFitted(title, L"New profile", theme.mutedAt(GuiTheme::alphaText),
                            FontSelection::PrimarySemilight, px(16.f), DWRITE_TEXT_ALIGNMENT_LEADING,
                            DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    y = title.bottom + px(2.f);

    d2d::Rect subtitle { dialog.left + pad, y, dialog.right - pad, y + px(18.f) };
    dc.drawSingleLineFitted(subtitle, L"Name this snapshot of your current settings.",
                            theme.mutedAt(GuiTheme::alphaTextDescription), FontSelection::PrimaryRegular, px(10.f),
                            DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    y = subtitle.bottom + px(12.f);

    d2d::Rect label { dialog.left + pad, y, dialog.right - pad, y + px(14.f) };
    dc.drawSingleLineFitted(label, L"Name", theme.mutedAt(GuiTheme::alphaTextDescription),
                            FontSelection::PrimaryRegular, px(10.f), DWRITE_TEXT_ALIGNMENT_LEADING,
                            DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    y = label.bottom + px(4.f);

    d2d::Rect nameRect { dialog.left + pad, y, dialog.right - pad, y + px(36.f) };
    profileNameRect = nameRect;
    profileNameBox.setRect(nameRect);
    profileNameBox.render(dc, px(style.controlRadius), theme.track, theme.mutedAt(GuiTheme::alphaText));
    if (profileNameBox.isSelected()) {
        dc.drawRoundedRectangle(nameRect, theme.accent, px(style.controlRadius), 1.f,
                                DrawUtil::OutlinePosition::Inside);
    }

    // The click handler cannot measure text, so a click in the field queues the
    // caret placement for the next draw.
    if (profileCaretFromClick) {
        profileNameBox.setCaretFromMouse(dc, profileCaretClickX);
        profileCaretFromClick = false;
    }

    if (!profileDialog.error.empty()) {
        d2d::Rect errorRect { nameRect.left, nameRect.bottom + px(4.f), nameRect.right,
                              nameRect.bottom + px(20.f) };
        dc.drawSingleLineFitted(errorRect, profileDialog.error,
                                d2d::Color::RGB(0xF0, 0x6B, 0x5F), FontSelection::PrimaryRegular, px(10.f),
                                DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    // Two wide footer buttons. The old compact pair was easy to miss, and a miss
    // inside the panel looks like the dialog ignoring clicks.
    const float buttonHeight = px(36.f);
    const float buttonGap = px(10.f);
    const float footerTop = dialog.bottom - pad - buttonHeight;
    const float buttonWidth = (dialog.getWidth() - pad * 2.f - buttonGap) * 0.5f;
    d2d::Rect cancelRect { dialog.left + pad, footerTop, dialog.left + pad + buttonWidth, dialog.bottom - pad };
    d2d::Rect createRect { cancelRect.right + buttonGap, footerTop, dialog.right - pad, dialog.bottom - pad };
    profileCancelRect = cancelRect;
    profileCreateRect = createRect;

    const bool cancelHovered = cancelRect.contains(cursorPos);
    const bool createHovered = createRect.contains(cursorPos);
    dc.fillRoundedRectangle(cancelRect, cancelHovered ? theme.hover : theme.track, px(style.controlRadius));
    if (cancelHovered) {
        dc.drawRoundedRectangle(cancelRect, theme.accent.asAlpha(0.55f), px(style.controlRadius), 1.f,
                                DrawUtil::OutlinePosition::Inside);
    }
    dc.drawSingleLineFitted(cancelRect, L"Cancel", theme.mutedAt(GuiTheme::alphaText),
                            FontSelection::PrimaryRegular, px(11.f), DWRITE_TEXT_ALIGNMENT_CENTER,
                            DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    dc.fillRoundedRectangle(createRect,
                            theme.accent.asAlpha(createHovered ? 0.52f : GuiTheme::alphaAccentFill),
                            px(style.controlRadius));
    if (createHovered) {
        dc.drawRoundedRectangle(createRect, theme.accent, px(style.controlRadius), 1.f,
                                DrawUtil::OutlinePosition::Inside);
    }
    dc.drawSingleLineFitted(createRect, L"Save profile", theme.mutedAt(GuiTheme::alphaText),
                            FontSelection::PrimaryRegular, px(11.f), DWRITE_TEXT_ALIGNMENT_CENTER,
                            DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    dc.ctx->SetTransform(savedTransform);
}

void ClickGUI::renderConfigItems(D2DUtil& dc, std::vector<GuiItem>& items, d2d::Rect const& region,
                                 Vec2 const& cursorPos, SettingGroup& globalGroup) {
    scroll = std::clamp(scroll, 0.f, scrollMax);
    lerpScroll =
        std::lerp(lerpScroll, scroll, std::clamp(Latite::getRenderer().getDeltaTime() * 0.45f * style.motionSpeed, 0.f, 1.f));

    auto* backBuffer = Latite::getRenderer().getBitmap();

    struct Row {
        float top;
        float bottom;
        std::string group;
        bool disabled;
    };

    std::vector<Row> rows;

    const float width = region.getWidth() - px(12.f);
    const float startY = region.top - lerpScroll;
    const float rowPad = px(GuiTheme::spaceXs);

    // Drawn offscreen so the group boxes can be placed behind the settings.
    dc.ctx->SetTarget(auxiliaryBitmap.Get());
    dc.ctx->Clear();

    float y = startY;
    for (auto& item : items) {
        if (!item.setting) continue;

        auto& set = *item.setting;
        const bool conditionMet = set.shouldRender(globalGroup);
        const bool disabled = !conditionMet && !set.condition.hideWhenUnmet;
        if (!conditionMet && set.condition.hideWhenUnmet) continue;

        disableSettingInteraction = disabled;
        // Rows sharing a group id sit inside one plate, so they are inset to
        // leave that plate visible padding on both sides.
        const float groupInset = set.group.empty() ? 0.f : px(GuiTheme::spaceSm);
        const float bottom =
            drawSetting(item.setting, &globalGroup, { region.left + groupInset, y }, dc, width - groupInset * 2.f, 0.34f);
        disableSettingInteraction = false;

        if ((bottom - y) < 2.f) continue;

        rows.push_back({ y, bottom, set.group, disabled });
        y = bottom + rowPad;
    }
    const float contentBottom = y;
    dc.ctx->SetTarget(backBuffer);

    if (rows.empty()) {
        scrollMax = 0.f;
        return;
    }

    // One box behind each run of settings sharing a group id.
    for (size_t i = 0; i < rows.size();) {
        if (rows[i].group.empty()) {
            ++i;
            continue;
        }

        size_t last = i;
        while (last + 1 < rows.size() && rows[last + 1].group == rows[i].group) ++last;

        {
            const float boxPadY = px(GuiTheme::spaceXs);
            d2d::Rect box { region.left, rows[i].top - boxPadY, region.left + width, rows[last].bottom + boxPadY };
            d2d::Color fill = theme.card;
            fill.a *= 0.65f;
            dc.fillRoundedRectangle(box, fill, px(style.cardRadius));
            dc.drawRoundedRectangle(box, theme.outline, px(style.cardRadius), 1.f,
                                    DrawUtil::OutlinePosition::Inside);
        }

        i = last + 1;
    }

    dc.ctx->DrawBitmap(auxiliaryBitmap.Get());

    for (auto const& row : rows) {
        if (!row.disabled) continue;
        dc.fillRoundedRectangle({ region.left, row.top, region.left + width, row.bottom }, d2d::Color(0, 0, 0, 0.28f),
                                px(style.controlRadius));
    }

    scrollMax = std::max(0.f, (contentBottom - startY) - region.getHeight());
    drawScrollbar(dc, region, cursorPos);
}
void ClickGUI::onRender(Event&) {
    {
        auto scn = Latite::getScreenManager().getActiveScreen();
        if (!isActive() && calcAnim < 0.03f) {
            calcAnim = 0.f;
            return;
        }
        if (scn && scn->get().getName() != this->getName()) {
            calcAnim = 0.f;
            return;
        }
    }

    // A saved selection can point at the opt-in tab after its setting is
    // turned back off; fall back to the normal Testing list.
    if (auto* node = selectedNode(); node && isNodeHidden(*node)) {
        selectNode("modules.game");
    }

    if (jumpModule) {
        if (auto mod = Latite::getModuleManager().find(*jumpModule)) {
            selectNode(nodeIdForCategory(mod->getCategory()));
            expandedModules.insert(mod->name());
        }
        jumpModule = std::nullopt;
    }

    // Saving touches config files, so it runs here on the render thread rather
    // than inside the game's mouse-input callback.
    if (profileCreateRequested) {
        profileCreateRequested = false;
        createProfileFromDialog();
    }

    bool shouldArrow = true;

    if (colorPicker.setting) addLayer(cPickerRect);

    D2DUtil dc;
    if (!isActive()) justClicked = { false, false, false };
    dc.ctx->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    Vec2& cursorPos = SDK::ClientInstance::get()->cursorPos;
    updateScrollbarDrag(cursorPos);
    if (!mouseButtons[0]) draggingScrollbar = false;
    rect.round();

    auto& rend = Latite::getRenderer();
    const auto ss = rend.getScreenSize();
    if (profileDialog.open) addLayer({ 0.f, 0.f, ss.width, ss.height });
    // Scale by the tighter axis so a narrow window shrinks the menu instead of
    // letting it spill past the screen edge.
    adaptedScale = std::min(ss.width / 1920.f, ss.height / 1080.f);

    refreshStyle();

    // Theme: one place for every colour, refreshed when the preset or accent changes.
    static d2d::Color appliedAccent {};
    const d2d::Color accentColor(Latite::get().getAccentColor().getMainColor());
    if (accentColor.r != appliedAccent.r || accentColor.g != appliedAccent.g || accentColor.b != appliedAccent.b) {
        theme.apply(0, accentColor);
        appliedAccent = accentColor;
    }

    // Config -> Menu -> Colours overrides the preset palette.
    theme.panel = style.panel;
    theme.sidebar = style.sidebar;
    theme.card = style.card;
    theme.outline = style.outline;
    theme.text = style.text;
    theme.textMuted = style.textMuted;

    // Motion: panel scale-in, hover easing and the sidebar collapse slide.
    const float dt = rend.getDeltaTime();
    const float motionDt = dt * style.motionSpeed;
    calcAnim = style.animatePanel ? std::lerp(calcAnim, isActive() ? 1.f : 0.f, std::clamp(motionDt * 0.2f, 0.f, 1.f))
                                  : (isActive() ? 1.f : 0.f);
    if (!isActive()) return;

    const bool sidebarOpen = Latite::get().getSidebarOpen();
    sidebarAnim = std::lerp(sidebarAnim, sidebarOpen ? 1.f : 0.f,
                            std::clamp(motionDt * GuiTheme::easeCollapse * 0.05f, 0.f, 1.f));
    if (sidebarAnim < 0.001f) sidebarAnim = 0.f;
    if (sidebarAnim > 0.999f) sidebarAnim = 1.f;

    hoverAnim = std::lerp(hoverAnim, 0.f, std::clamp(motionDt * 0.06f, 0.f, 1.f));
    contentAnim = std::lerp(contentAnim, 1.f, std::clamp(motionDt * 0.32f, 0.f, 1.f));

    {
        const float totalWidth = ss.height * (16.f / 9.f);
        const float realGuiX = totalWidth / 2.f;
        const float guiX = (ss.width / 2.25f) - (realGuiX / 2.f);
        const float guiY = ss.height / 5.f;

        d2d::Rect target { guiX, guiY, ss.width - guiX, ss.height - guiY };
        const float margin = std::max(6.f, ss.height * 0.012f);
        // Reserve the strip above the panel for the brand line.
        const float brandHeight = std::max(26.f, 72.f * adaptedScale);
        target.left = std::max(target.left, margin);
        target.top = std::max(target.top, margin + brandHeight);
        target.right = std::min(target.right, ss.width - margin);
        target.bottom = std::min(target.bottom, ss.height - margin);

        const float minPanelHeight = std::min(ss.height * 0.45f, 220.f);
        if (target.bottom - target.top < minPanelHeight) {
            target.top = std::max(margin, target.bottom - minPanelHeight);
        }
        rect = target;
    }

    const float width = rect.getWidth();
    const float height = rect.getHeight();

    if (const float blur = Latite::get().getMenuBlur(); blur > 0.f) dc.drawGaussianBlur(blur * calcAnim);

    // Enabled HUD modules draw on top of the blurred backdrop but under the
    // panel, so module settings can be tuned with live feedback.
    if (Latite::get().shouldSeeHudsInMenu()) {
        Latite::getScreenManager().get<HUDEditor>().renderInMenu();
    }

    D2D1::Matrix3x2F oTransform;
    D2D1::Matrix3x2F currentMatr;
    dc.ctx->GetTransform(&oTransform);
    dc.ctx->SetTransform(
        D2D1::Matrix3x2F::Scale({ calcAnim, calcAnim }, D2D1_POINT_2F(rect.center().x, rect.center().y)));
    dc.ctx->GetTransform(&currentMatr);

    const float offX = 0.f;

    // Brand: icon + name above the panel, on its own plate. Every value comes
    // from Config -> Menu -> Brand / Plate so the whole block can be styled.
    if (style.brandVisible) {
        const float brandScale = style.brandScale;
        const float brandTextSize = 34.f * adaptedScale * brandScale;
        const float brandOffX = style.brandOffsetX * adaptedScale;
        const float brandOffY = style.brandOffsetY * adaptedScale;
        const float brandBottom = rect.top - 8.f * adaptedScale + brandOffY;
        const float markHeight = brandTextSize * 1.55f;
        // The caliber icon is a tall portrait (237x563), so size by height.
        const float markWidth = markHeight * (237.f / 563.f);
        const float markGap = style.brandIconGap * adaptedScale * brandScale;
        const float brandTop = brandBottom - markHeight;
        const float padX = 12.f * adaptedScale * brandScale;
        const float padY = 7.f * adaptedScale * brandScale;
        const d2d::Rect markRect { rect.left + padX + brandOffX, brandTop, rect.left + padX + brandOffX + markWidth,
                                   brandBottom };

        const float nameTop = brandTop + markHeight * 0.16f;
        const float nameBottom = brandBottom - markHeight * 0.16f;

        // The wordmark is drawn as single glyphs so the tracking can be tuned.
        const float letterSpacing = style.brandLetterSpacing * adaptedScale * brandScale;
        const auto brandFont = style.brandCustomFont ? FontSelection::Brand : FontSelection::PrimaryRegular;
        constexpr const wchar_t* letters[] = { L"C", L"a", L"l", L"i", L"b", L"e", L"r" };
        float letterWidths[std::size(letters)] = {};
        float wordWidth = 0.f;
        for (size_t i = 0; i < std::size(letters); ++i) {
            letterWidths[i] = dc.getTextSize(letters[i], brandFont, brandTextSize).x;
            wordWidth += letterWidths[i];
        }
        wordWidth += letterSpacing * static_cast<float>(std::size(letters) - 1) + 2.f * adaptedScale;

        const float platePadX = padX * style.plateWidthScale;
        const float platePadY = padY * style.plateHeightScale;
        const d2d::Rect textRect { markRect.right + markGap, nameTop, markRect.right + markGap + wordWidth, nameBottom };
        const d2d::Rect plate { rect.left + brandOffX, brandTop - platePadY, textRect.right + platePadX,
                                brandBottom + platePadY };
        const float plateRadius = px(style.plateRadius);

        if (style.plateVisible) {
            const float feather = style.plateFeather * adaptedScale;
            const d2d::Color plateColor = style.plateColor;
            const float ringAlpha = plateColor.a * 0.2f;
            for (int i = 3; i >= 1; --i) {
                const float off = feather * (static_cast<float>(i) / 3.f);
                d2d::Rect r = plate;
                r.left -= off;
                r.right += off;
                r.top -= off;
                r.bottom += off;
                dc.fillRoundedRectangle(r, plateColor.asAlpha(ringAlpha), plateRadius + off);
            }
            dc.fillRoundedRectangle(plate, plateColor, plateRadius);
        }

        if (style.brandIcon) {
            if (auto* bitmap = Latite::getAssets().caliberLogo.getBitmap()) {
                dc.ctx->DrawBitmap(bitmap, markRect.get(), 0.92f);
            }
        }

        // No bold face exists in the font set, so weight is faked by drawing each
        // glyph a second time at a sub-pixel offset.
        auto drawBrand = [&](float dx, float dy) {
            float x = textRect.left + dx;
            for (size_t i = 0; i < std::size(letters); ++i) {
                const d2d::Rect glyph { x, textRect.top + dy, x + letterWidths[i] + 2.f * adaptedScale,
                                        textRect.bottom + dy };
                dc.drawText(glyph, letters[i], d2d::Color(1.f, 1.f, 1.f, style.brandTextAlpha), brandFont, brandTextSize,
                            DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
                x += letterWidths[i] + letterSpacing;
            }
        };

        const float fauxBold = 0.5f * adaptedScale * brandScale;
        drawBrand(0.f, 0.f);
        drawBrand(fauxBold, 0.f);
        drawBrand(0.f, fauxBold * 0.6f);
    }

    // Panel: one soft drop shadow, one hairline outline, no heavy border.
    {
        const float round = px(style.panelRadius);
        dc.ctx->PushAxisAlignedClip({ 0.f, rect.top, ss.width, ss.height }, D2D1_ANTIALIAS_MODE_ALIASED);
        for (int i = 3; i >= 1; --i) {
            const float spread = px(6.f) * static_cast<float>(i);
            d2d::Rect shadow = rect;
            shadow.left -= spread * 0.4f;
            shadow.right += spread * 0.4f;
            shadow.top += spread * 0.35f;
            shadow.bottom += spread;
            dc.fillRoundedRectangle(shadow, d2d::Color(0.f, 0.f, 0.f, 0.055f * static_cast<float>(4 - i)), round);
        }
        dc.ctx->PopAxisAlignedClip();
    }

    dc.fillRoundedRectangle(rect, theme.panel, px(style.panelRadius));
    dc.drawRoundedRectangle(rect, theme.outline, px(style.panelRadius), 1.f,
                            DrawUtil::OutlinePosition::Inside);

    const float bodyTop = rect.top + px(GuiTheme::spaceMd);
    const float bodyBottom = rect.bottom - px(GuiTheme::spaceMd);

    // Sidebar: fixed width, slides out when collapsed instead of resizing rows.
    const float sidebarWidth = px(180.f) * (style.sidebarWidth / 100.f);
    const float sidebarSlide = (1.f - sidebarAnim) * (sidebarWidth + px(GuiTheme::spaceMd));
    const RectF sidebarRect { rect.left + px(GuiTheme::spaceMd) - sidebarSlide, bodyTop,
                              rect.left + px(GuiTheme::spaceMd) - sidebarSlide + sidebarWidth, bodyBottom };
    sidebarPanelRect = sidebarRect;

    if (sidebarAnim > 0.f) {
        dc.ctx->PushAxisAlignedClip({ rect.left, bodyTop, rect.right, bodyBottom }, D2D1_ANTIALIAS_MODE_ALIASED);
        dc.fillRoundedRectangle(sidebarRect, theme.sidebar, px(style.cardRadius));

        const float rowHeight = px(28.f) * style.density;
        const float indent = px(12.f);
        const d2d::Rect sidebarClip { sidebarRect.left, sidebarRect.top + px(GuiTheme::spaceSm),
                                      sidebarRect.right, sidebarRect.bottom - px(GuiTheme::spaceSm) };

        // The tree can be taller than the panel once folders are expanded; it
        // scrolls inside this clip and the wheel is routed to it.
        float contentHeight = 0.f;
        for (auto& node : tree) {
            contentHeight += treeContentHeight(node, rowHeight);
        }
        sidebarScrollMax = std::max(0.f, contentHeight - sidebarClip.getHeight());
        sidebarScroll = std::clamp(sidebarScroll, 0.f, sidebarScrollMax);

        dc.ctx->PushAxisAlignedClip(sidebarClip.get(), D2D1_ANTIALIAS_MODE_ALIASED);
        updateSelectionAnim(motionDt);
        drawSelectionIndicator(dc);
        float treeY = sidebarClip.top - sidebarScroll;
        selectionTargetValid = false;
        for (auto& node : tree) {
            renderTreeNode(dc, node, 0, treeY, sidebarRect, rowHeight, indent, cursorPos, sidebarClip);
        }
        dc.ctx->PopAxisAlignedClip();
        dc.ctx->PopAxisAlignedClip();
    }

    // Content area
    const float contentGap = px(GuiTheme::spaceMd);
    const RectF contentArea { sidebarRect.right + contentGap,
                              bodyTop,
                              rect.right - px(GuiTheme::spaceMd),
                              bodyBottom };
    contentAreaRect = contentArea;
    const float contentWidth = contentArea.getWidth();

    const float toolbarHeight = px(GuiTheme::toolbarHeight);
    const RectF toolbarRect { contentArea.left, contentArea.top, contentArea.right,
                              contentArea.top + toolbarHeight };
    sidebarToggleRect = { toolbarRect.left, toolbarRect.top, toolbarRect.left + toolbarHeight, toolbarRect.bottom };

    {
        const bool hovered = sidebarToggleRect.contains(cursorPos);
        dc.fillRoundedRectangle(sidebarToggleRect,
                                sidebarOpen ? theme.accent.asAlpha(GuiTheme::alphaAccentFill)
                                            : (hovered ? theme.hover : theme.track),
                                px(style.controlRadius));

        const float barWidth = toolbarHeight * 0.40f;
        const float barHeight = std::max(1.5f, toolbarHeight * 0.055f);
        const float barSpacing = toolbarHeight * 0.13f;
        const float barLeft = sidebarToggleRect.centerX(barWidth);
        const float barMiddle = sidebarToggleRect.centerY(barHeight);
        for (int i = -1; i <= 1; ++i) {
            const float top = barMiddle + barSpacing * static_cast<float>(i);
            const float shorten = (i == 0 && !sidebarOpen) ? barWidth * 0.26f : 0.f;
            dc.fillRoundedRectangle({ barLeft + shorten * 0.5f, top, barLeft + barWidth - shorten * 0.5f,
                                      top + barHeight },
                                    theme.mutedAt(sidebarOpen ? 0.95f : 0.72f), barHeight * 0.5f);
        }

        if (justClicked[0] && hovered) {
            Latite::get().setSidebarOpen(!sidebarOpen);
            playClickSound();
        }
    }

    const float searchLeft = sidebarToggleRect.right + px(GuiTheme::spaceSm);
    const RectF searchRect { searchLeft, toolbarRect.top, searchLeft + contentWidth * 0.36f, toolbarRect.bottom };
    const float searchRound = px(style.controlRadius);

    if (searchRect.contains(cursorPos)) {
        cursor = Cursor::IBeam;
        shouldArrow = false;
    }

    if (justClicked[0]) {
        searchTextBox.setSelected(shouldSelect(searchRect, cursorPos));
    }

    dc.fillRoundedRectangle(searchRect, theme.track, searchRound);
    {
        std::wstring searchStr;
        if (searchTextBox.getText().empty() && !searchTextBox.isSelected()) {
            searchStr = LocalizeString::get("client.ui.clickGui.search.name").value();
            if (searchStr.empty()) searchStr = L"Search";
        } else {
            searchStr = searchTextBox.getText();
        }

        const float textSize = px(12.f);
        const float iconSize = searchRect.getHeight() * 0.40f;
        const RectF searchIconRect { searchRect.left + px(GuiTheme::spaceSm),
                                     searchRect.centerY(iconSize),
                                     searchRect.left + px(GuiTheme::spaceSm) + iconSize,
                                     searchRect.centerY(iconSize) + iconSize };

        const Vec2 ts = dc.getTextSize(searchTextBox.getText().substr(0, searchTextBox.getCaretLocation()),
                                       FontSelection::PrimaryRegular, textSize);
        const RectF textSearchRect { searchIconRect.right + px(GuiTheme::spaceXs), searchRect.top,
                                     searchRect.right - px(GuiTheme::spaceSm), searchRect.bottom };
        const float blinkerX = textSearchRect.left + ts.x;
        const d2d::Rect blinkerRect { blinkerX, searchRect.top + px(6.f), blinkerX + std::max(1.f, px(1.5f)),
                                      searchRect.bottom - px(6.f) };
        if (searchTextBox.isSelected() && searchTextBox.shouldBlink())
            dc.fillRectangle(blinkerRect, theme.accent);

        dc.drawSingleLineFitted(textSearchRect, searchStr,
                                theme.mutedAt(searchStr == searchTextBox.getText() ? GuiTheme::alphaText
                                                                                  : GuiTheme::alphaTextMuted),
                                FontSelection::PrimaryRegular, textSize, DWRITE_TEXT_ALIGNMENT_LEADING,
                                DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        if (auto* icon = Latite::getAssets().searchIcon.getBitmap()) {
            dc.ctx->DrawBitmap(icon, searchIconRect.get(), 0.55f);
        }
    }

    GuiNode* node = selectedNode();
    if (!node) {
        // Nothing selected yet, fall back to the first available leaf.
        if (auto* fallback = findNode(tree, "modules.game")) {
            selectNode(fallback->id);
            node = fallback;
        }
    }

    const bool fuzzyEnabled = Latite::get().getFuzzySearch();
    const RectF fuzzyRect { searchRect.right + px(GuiTheme::spaceSm), searchRect.top,
                            searchRect.right + px(GuiTheme::spaceSm) + px(58.f), searchRect.bottom };
    {
        const bool hovered = fuzzyRect.contains(cursorPos);
        dc.fillRoundedRectangle(
            fuzzyRect,
            fuzzyEnabled ? theme.accent.asAlpha(GuiTheme::alphaAccentFill) : (hovered ? theme.hover : theme.track),
            searchRound);
        dc.drawSingleLineFitted(fuzzyRect, L"Fuzzy",
                                theme.mutedAt(fuzzyEnabled ? GuiTheme::alphaText : GuiTheme::alphaTextMuted),
                                FontSelection::PrimaryRegular, px(11.f), DWRITE_TEXT_ALIGNMENT_CENTER,
                                DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (justClicked[0] && hovered) {
            Latite::get().setFuzzySearch(!fuzzyEnabled);
            playClickSound();
        }
    }

    if (node) {
        // Config is always a single column so grouped settings stay adjacent.
        // Layout only affects module tiles; settings pages are always a column.
        if (node->kind == NodeKind::ModuleGroup || node->kind == NodeKind::HudGroup) {
            const RectF selectorBounds { fuzzyRect.right, toolbarRect.top, contentArea.right, toolbarRect.bottom };
            renderLayoutSelector(dc, selectorBounds, *node, cursorPos);
        }

        const RectF itemRegion { contentArea.left, toolbarRect.bottom + px(GuiTheme::spaceMd), contentArea.right,
                                 contentArea.bottom };
        itemsRegionRect = itemRegion;

        modClip = itemRegion;
        dc.ctx->PushAxisAlignedClip(itemRegion.get(), D2D1_ANTIALIAS_MODE_ALIASED);

        // Switching nodes: content slides in from the side instead of cutting.
        D2D1::Matrix3x2F contentTransform;
        dc.ctx->GetTransform(&contentTransform);
        dc.ctx->SetTransform(contentTransform * D2D1::Matrix3x2F::Translation((1.f - contentAnim) * px(14.f), 0.f));
        renderItems(dc, *node, itemRegion, cursorPos);
        dc.ctx->SetTransform(contentTransform);

        // Pinned group label, drawn over the rows after they scroll.
        if (!stickyHeader.empty()) {
            const float headerHeight = px(22.f);
            const d2d::Rect headerRect { itemRegion.left, itemRegion.top, itemRegion.right,
                                         itemRegion.top + headerHeight };
            dc.fillRectangle(headerRect, theme.panel);
            dc.drawSingleLineFitted(headerRect, stickyHeader, theme.mutedAt(GuiTheme::alphaTextMuted),
                                    FontSelection::PrimaryRegular, px(11.f), DWRITE_TEXT_ALIGNMENT_LEADING,
                                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }

        dc.ctx->PopAxisAlignedClip();
        modClip = std::nullopt;
    }

    dc.ctx->SetTransform(oTransform);

    if (colorPicker.setting) {
        drawColorPicker();
        if (colorPicker.queueClose) {
            auto d2dCol = d2d::Color(util::HSVToColor(colorPicker.pickerColor)).asAlpha(colorPicker.opacityMod);
            *colorPicker.selectedColor = { d2dCol.r, d2dCol.g, d2dCol.b, d2dCol.a };
            colorPicker.setting->update();
            colorPicker.setting->userUpdate();
            colorPicker = ColorPicker();
        }
    }

    if (profileDialog.open) {
        drawProfileDialog(dc);
        if (profileNameBox.getRect().contains(cursorPos)) {
            cursor = Cursor::IBeam;
            shouldArrow = false;
        }
    }

    this->clearLayers();

    dc.ctx->SetTransform(oTransform);
    dc.ctx->SetTarget(Latite::getRenderer().getBitmap());

    if (shouldArrow) cursor = Cursor::Arrow;
}

void ClickGUI::onInit(Event&) {
    auto myBitmap = Latite::getRenderer().getBitmap();
    D2D1_SIZE_U bitmapSize = myBitmap->GetPixelSize();
    D2D1_PIXEL_FORMAT pixelFormat = myBitmap->GetPixelFormat();

    auto dc = Latite::getRenderer().getDeviceContext();

    dc->CreateBitmap(bitmapSize, nullptr, 0, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, pixelFormat),
                     shadowBitmap.GetAddressOf());
    dc->CreateBitmap(bitmapSize, nullptr, 0, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, pixelFormat),
                     auxiliaryBitmap.GetAddressOf());
    dc->CreateEffect(CLSID_D2D1Composite, compositeEffect.GetAddressOf());
}

void ClickGUI::onCleanup(Event&) {
    compositeEffect = nullptr;
    shadowBitmap = nullptr;
    auxiliaryBitmap = nullptr;
}

void ClickGUI::onKey(Event& evGeneric) {
    auto& ev = reinterpret_cast<KeyUpdateEvent&>(evGeneric);
    if (ev.getKey() == VK_F11) return;

    if (profileDialog.open) {
        if (ev.isDown() && ev.getKey() == VK_ESCAPE) {
            closeProfileDialog();
        } else if (ev.isDown() && ev.getKey() == VK_RETURN) {
            createProfileFromDialog();
        }
        ev.setCancelled(true);
        return;
    }

    if (searchTextBox.isSelected()) {
        ev.setCancelled(true);
        return;
    }
    if (this->dropdownSetting && ev.isDown() && ev.getKey() == VK_ESCAPE) {
        dropdownSetting = nullptr;
        ev.setCancelled(true);
        return;
    }
    if (this->activeSetting) {
        if (ev.isDown()) {
            if (ev.getKey() == VK_ESCAPE) {
                activeSetting = nullptr;
                ev.setCancelled(true);
                return;
            } else {
                this->capturedKey = ev.getKey();
            }
        }
    }

    // Keyboard navigation over the sidebar.
    if (ev.isDown() && !activeSetting && !dropdownSetting) {
        const int key = ev.getKey();
        if (key == VK_UP || key == VK_DOWN) {
            rebuildFlatNodes();
            if (!flatNodeIds.empty()) {
                auto it = std::ranges::find(flatNodeIds, selectedNodeId);
                int index = it == flatNodeIds.end() ? 0 : static_cast<int>(it - flatNodeIds.begin());
                index = std::clamp(index + (key == VK_DOWN ? 1 : -1), 0, static_cast<int>(flatNodeIds.size()) - 1);
                selectNode(flatNodeIds[static_cast<size_t>(index)]);
                playClickSound();
            }
            ev.setCancelled(true);
            return;
        }
        if (key == 'T') {
            Latite::get().setSidebarOpen(!Latite::get().getSidebarOpen());
            ev.setCancelled(true);
            return;
        }
        if (key == VK_RETURN) {
            // Enter opens the first module of the selected group.
            expandedModules.clear();
            ev.setCancelled(true);
            return;
        }
    }

    if (ev.isDown() && ev.getKey() == VK_ESCAPE) {
        if (colorPicker.setting) {
            colorPicker.queueClose = true;
        } else {
            this->close();
        }
    }

    ev.setCancelled(true);
}

void ClickGUI::onClick(Event& evGeneric) {
    auto& ev = reinterpret_cast<ClickEvent&>(evGeneric);

    // The modal is handled here, on the click itself, rather than while drawing:
    // no frame of button state has to line up for the buttons to respond.
    if (profileDialog.open) {
        if (ev.getClickType() == ClickEvent::ClickType::Left && ev.isDown()) {
            const auto cursorPos = SDK::ClientInstance::get()->cursorPos;
            if (profileCancelRect.contains(cursorPos)) {
                playClickSound();
                closeProfileDialog();
            } else if (profileCreateRect.contains(cursorPos)) {
                playClickSound();
                profileCreateRequested = true;
            } else if (profileNameRect.contains(cursorPos)) {
                profileNameBox.setSelected(true);
                profileCaretFromClick = true;
                profileCaretClickX = cursorPos.x;
            } else if (!profileDialogRect.contains(cursorPos)) {
                closeProfileDialog();
            }
            // Consume the press so the page under the modal never reacts to it.
            ev.setCancelled(true);
        } else if (ev.getClickType() == ClickEvent::ClickType::Wheel) {
            ev.setCancelled(true);
        }
        // Releases are left to Screen so it can clear the button state.
        return;
    }

    if (ev.isDown() &&
        (ev.getClickType() == ClickEvent::ClickType::Left || ev.getClickType() == ClickEvent::ClickType::Right) &&
        activeSetting) {
        activeSetting = nullptr;
        capturedKey = 0;
    }

    if (ev.getClickType() == ClickEvent::ClickType::Wheel) {
        const auto cursorPos = SDK::ClientInstance::get()->cursorPos;
        if (sidebarAnim > 0.f && sidebarPanelRect.contains(cursorPos)) {
            sidebarScroll = std::clamp(sidebarScroll - static_cast<float>(ev.getWheelDelta()) / 3.f, 0.f,
                                       sidebarScrollMax);
        } else {
            this->scroll =
                std::max(std::min(scroll - static_cast<float>(ev.getWheelDelta()) / 3.f, scrollMax), 0.f);
        }
        ev.setCancelled(true);
        return;
    }

    // Everything else falls through so Screen records the button state and
    // cancels the click before the game sees it.
}

void ClickGUI::onEnable(bool ignoreAnims) {
    calcAnim = ignoreAnims ? 1.f : 0.f;
    scroll = std::clamp(Latite::get().getLastScroll(), 0.f, 100000.f);
    lerpScroll = scroll;
    mouseButtons = {};
    justClicked = {};
    draggingScrollbar = false;
    dropdownSetting = nullptr;
    dropdownAnimations.clear();
    loadLayouts();
    rebuildFlatNodes();
    sidebarAnim = Latite::get().getSidebarOpen() ? 1.f : 0.f;
    sidebarScroll = 0.f;
    selectionAnimInit = false;
    selectionTargetValid = false;
    contentAnim = 1.f;
}

void ClickGUI::onDisable() {
    closeProfileDialog();
    clearProfilePending();
    capturedKey = 0;
    activeSetting = nullptr;
    shortcutCommandFocus = nullptr;
    dropdownSetting = nullptr;
    draggingScrollbar = false;
    dropdownAnimations.clear();
    searchTextBox.reset();
    searchTextBox.setSelected(false);

    for (auto& tb : this->settingBoxes) {
        tb.second->setSelected(false);
    }

    for (auto& tb : this->pickerTextBoxes) {
        tb.setSelected(false);
    }

    toggleHoverAnim.clear();
    descAnim.clear();
    toggleKnobAnim.clear();

    Latite::get().setLastScroll(scroll);
    saveLayouts();
    Latite::getConfigManager().saveCurrentConfig();
}
namespace {
    void drawAlphaBar(D2DUtil& dc, d2d::Rect rect, float nodeSize, int rows) {
        float endY = rect.top;
        endY += rect.getHeight() / rows;
        float beginY = rect.top;
        // gray part
        float bs = nodeSize;

        for (int i = 0; i < rows; i++) {
            if (i % 2 == 0) {
                for (float beginX = rect.left; beginX < rect.right; beginX += bs * 2.f) {
                    float endX = std::min(rect.right, beginX + bs);
                    dc.fillRectangle({ beginX, beginY, endX, endY }, { 1.f, 1.f, 1.f, 0.5f });
                }
            } else {
                for (float beginX = rect.left + bs; beginX < rect.right; beginX += bs * 2.f) {
                    float endX = std::min(rect.right, beginX + bs);
                    dc.fillRectangle({ beginX, beginY, endX, endY }, { 1.f, 1.f, 1.f, 0.5f });
                }
            }
            beginY = endY;
            endY += rect.getHeight() / rows;
        }
    }
}


float ClickGUI::drawSetting(Setting* set, SettingGroup*, Vec2 const& pos, D2DUtil& dc, float size, float fTextWidth,
                            bool bypassClickThrough) {
    if (set->beforeRender) set->beforeRender();
    contentBottom = pos.y;
    rowHovered = false;
    const float checkboxSize = rect.getWidth() * setting_height_relative;
    const float textSize = checkboxSize * 0.8f * style.typeScale;
    const auto cursorPos = SDK::ClientInstance::get()->cursorPos;
    const float round = px(style.controlRadius);
    const bool rtl = Latite::get().getL10nData().isSelectedLanguageRightToLeft();

    
    switch (static_cast<Setting::Type>(set->value->index())) {
    case Setting::Type::Text: {
        RectF rc = { pos.x, pos.y, (pos.x + size) - (fTextWidth * size), pos.y + checkboxSize };
        RectF txtRc = rc;
        RectF rightRc = rc;

        float labelWidth = rc.getWidth() * (fTextWidth * 1.5f);
        if (rtl) {
            txtRc.right -= labelWidth;
            rightRc.left = txtRc.right;
        } else {
            txtRc.left += labelWidth;
            rightRc.right = txtRc.left;
        }

        d2d::Color col = theme.track;
        std::shared_ptr<TextBox> tb;
        for (auto& items : settingBoxes) {
            if (items.first == set) {
                tb = items.second;
            }
        }

        auto& textVal = std::get<TextValue>(*set->value);
        if (!tb) {
            tb = std::make_shared<TextBox>(txtRc);
            tb->setText(textVal.str);
            tb->setCaretLocation(static_cast<int>(textVal.str.size()));
            settingBoxes[set] = tb;
            Latite::get().addTextBox(settingBoxes[set].get());
        }
        tb->setRect(txtRc);
        tb->render(dc, round, col, theme.accent);
        if (tb->isSelected()) {
            dc.drawRoundedRectangle(txtRc, theme.accent, round, 1.f);
        }

        if (justClicked[0]) {
            if (shouldSelect(tb->getRect(), cursorPos)) {
                tb->setSelected(true);
                tb->setCaretFromMouse(dc, cursorPos.x);
            } else {
                tb->setSelected(false);
            }
        }

        textVal.str = tb->getText();
        auto label = set->getDisplayName();
        rightRc.bottom = rightRc.top + dc.getMeasuredTextHeight(
                                           rightRc, label, Renderer::FontSelection::PrimarySemilight, textSize, 3.f);
        dc.drawWrappedTextClipped(rightRc, label, theme.mutedAt(GuiTheme::alphaText), Renderer::FontSelection::PrimarySemilight,
                                  textSize);
        contentBottom = std::max(txtRc.bottom, rightRc.bottom);
        break;
    } break;
    case Setting::Type::Bool: {
        RectF checkboxRect = d2d::controlAtStart(pos, size, checkboxSize, checkboxSize, rtl);
        float offs = checkboxSize * 0.66f;
        RectF textRect = d2d::labelAfterStartControl(checkboxRect, pos, size, offs, rtl);
        auto disp = set->getDisplayName();
        float labelHeight = dc.getMeasuredTextHeight(textRect, disp, FontSelection::PrimarySemilight, textSize, 3.f);
        float rowHeight = std::max(checkboxSize, labelHeight);
        checkboxRect = checkboxRect.translate(0.f, (rowHeight - checkboxSize) * 0.5f);
        textRect = d2d::labelAfterStartControl(checkboxRect, pos, size, offs, rtl);
        textRect.top = pos.y;
        textRect.bottom = pos.y + rowHeight;

        bool contains =
            bypassClickThrough ? checkboxRect.contains(cursorPos) : this->shouldSelect(checkboxRect, cursorPos);

        auto colOff = theme.track;
        if (!set->rendererInfo.init) {
            set->rendererInfo.init = true;
            set->rendererInfo.col[0] = colOff.r;
            set->rendererInfo.col[1] = colOff.g;
            set->rendererInfo.col[2] = colOff.b;
            set->rendererInfo.col[3] = colOff.a;
        }
        auto lerpedColor = util::LerpColorState(set->rendererInfo.col, GuiTheme::Mix(theme.track, theme.hover, 1.f), colOff, contains);
        set->rendererInfo.col[0] = lerpedColor.r;
        set->rendererInfo.col[1] = lerpedColor.g;
        set->rendererInfo.col[2] = lerpedColor.b;
        set->rendererInfo.col[3] = lerpedColor.a;

        if (contains && justClicked[0]) {
            std::get<BoolValue>(*set->value) = !std::get<BoolValue>(*set->value);
            set->update();
            set->userUpdate();
            playClickSound();
        }

        if (contains && justClicked[1] && resetSettingToDefault(*set)) playClickSound();

        dc.fillRoundedRectangle(checkboxRect, Color(set->rendererInfo.col), round);
        if (std::get<BoolValue>(*set->value)) {
            float checkWidth = 0.6f * checkboxSize;
            float checkHeight = 0.375f * checkboxSize;
            RectF markRect = { checkboxRect.left + checkWidth / 4.f, checkboxRect.top + checkHeight / 2.f,
                               checkboxRect.right - checkWidth / 4.f, checkboxRect.bottom - checkHeight / 2.f };

            dc.ctx->DrawBitmap(Latite::getAssets().checkmarkIcon.getBitmap(), markRect);
        }

        dc.drawWrappedTextClipped(textRect, disp, theme.mutedAt(GuiTheme::alphaText), FontSelection::PrimarySemilight, textSize);
        contentBottom = pos.y + rowHeight;
        break;
    } break;
    case Setting::Type::Action: {
        const std::wstring baseLabel = set->getDisplayName();
        // Long action labels used to be clipped by the fixed 46% button width.
        // Grow the button enough for the full label, up to the row width.
        const float labelWidth =
            dc.getTextSize(baseLabel, FontSelection::PrimarySemilight, textSize, false, false).x;
        float buttonWidth = std::min(size * 0.46f, checkboxSize * 7.f);
        buttonWidth = std::min(size, std::max(buttonWidth, labelWidth + checkboxSize * 0.5f));
        RectF actionRect = d2d::controlAtStart(pos, size, buttonWidth, checkboxSize, rtl);
        bool contains = bypassClickThrough ? actionRect.contains(cursorPos) : this->shouldSelect(actionRect, cursorPos);

        auto colOff = theme.track;
        if (!set->rendererInfo.init) {
            set->rendererInfo.init = true;
            set->rendererInfo.col[0] = colOff.r;
            set->rendererInfo.col[1] = colOff.g;
            set->rendererInfo.col[2] = colOff.b;
            set->rendererInfo.col[3] = colOff.a;
        }
        auto lerpedColor = util::LerpColorState(set->rendererInfo.col, theme.accent.asAlpha(0.35f), colOff, contains);
        set->rendererInfo.col[0] = lerpedColor.r;
        set->rendererInfo.col[1] = lerpedColor.g;
        set->rendererInfo.col[2] = lerpedColor.b;
        set->rendererInfo.col[3] = lerpedColor.a;

        if (contains && justClicked[0]) {
            if (set->action) set->action.value()();
            playClickSound();
        }

        // Right click reverts the setting to its default.
        if (contains && justClicked[1] && resetSettingToDefault(*set)) playClickSound();

        // The destructive reset needs a second click. While armed, the button
        // says so instead of acting like an ordinary button.
        const bool armed = (set->armedCheck && set->armedCheck()) ||
                           (Latite::get().isRestoreDefaultsSetting(set) && Latite::get().isRestoreDefaultsArmed());
        std::wstring label = baseLabel;
        if (armed) label = L"Click again to confirm";

        dc.fillRoundedRectangle(actionRect, armed ? d2d::Color::RGB(0xC0, 0x4B, 0x3F).asAlpha(0.55f)
                                                  : Color(set->rendererInfo.col),
                                round);
        dc.drawSingleLineFitted(actionRect, label, theme.mutedAt(GuiTheme::alphaText), FontSelection::PrimarySemilight,
                                textSize, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        if (!armed) {
            const std::wstring hint = LocalizeString::get("client.ui.clickGui.rightClickDefault.name").value();
            const float hintLeft = actionRect.right + checkboxSize * 0.5f;
            if (!hint.empty() && hintLeft + checkboxSize < pos.x + size) {
                d2d::Rect hintRect { hintLeft, pos.y, pos.x + size, pos.y + checkboxSize };
                dc.drawSingleLineFitted(hintRect, hint, theme.mutedAt(GuiTheme::alphaTextMuted),
                                        FontSelection::PrimaryRegular, textSize * 0.9f,
                                        DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }

        contentBottom = actionRect.bottom;
        break;
    } break;
    case Setting::Type::Key: {
        RectF keyRect = d2d::controlAtStart(pos, size, checkboxSize * 2.f, checkboxSize, rtl);
        std::wstring text = util::StrToWStr(util::KeyToString(std::get<KeyValue>(*set->value)));
        float keyTextSize = textSize * 0.9f;
        auto ts =
            dc.getTextSize(text, FontSelection::PrimaryRegular, keyTextSize, false, false, Vec2 { 10000.f, 10000.f }) +
            Vec2(8.f, 0.f);
        float maxKeyWidth = std::max(checkboxSize * 2.f, size * 0.38f);
        float keyWidth = std::clamp(ts.x, checkboxSize * 2.f, maxKeyWidth);
        if (rtl)
            keyRect.left = keyRect.right - keyWidth;
        else
            keyRect.right = keyRect.left + keyWidth;

        float padToName = 0.006335f * rect.getWidth();
        RectF textRect = d2d::labelAfterStartControl(keyRect, pos, size, padToName, rtl);
        auto disp = set->getDisplayName();
        float labelHeight = dc.getMeasuredTextHeight(textRect, disp, FontSelection::PrimarySemilight, textSize, 3.f);
        float rowHeight = std::max(checkboxSize, labelHeight);
        keyRect = keyRect.translate(0.f, (rowHeight - checkboxSize) * 0.5f);
        textRect = d2d::labelAfterStartControl(keyRect, pos, size, padToName, rtl);
        textRect.top = pos.y;
        textRect.bottom = pos.y + rowHeight;

        bool contains = this->shouldSelect(keyRect, cursorPos);

        auto colOff = theme.track;
        if (!set->rendererInfo.init) {
            set->rendererInfo.init = true;
            set->rendererInfo.col[0] = colOff.r;
            set->rendererInfo.col[1] = colOff.g;
            set->rendererInfo.col[2] = colOff.b;
            set->rendererInfo.col[3] = colOff.a;
        }
        auto lerpedColor = util::LerpColorState(set->rendererInfo.col, GuiTheme::Mix(theme.track, theme.hover, 1.f), colOff, contains);
        set->rendererInfo.col[0] = lerpedColor.r;
        set->rendererInfo.col[1] = lerpedColor.g;
        set->rendererInfo.col[2] = lerpedColor.b;
        set->rendererInfo.col[3] = lerpedColor.a;

        if (set == activeSetting) {
            if (justClicked[0] && !contains) {
                activeSetting = nullptr;
            }
        }

        // white outline
        if (set == activeSetting) {
            text = L"...";
        }

        dc.fillRoundedRectangle(keyRect, Color(set->rendererInfo.col), round);

        dc.drawSingleLineFitted(keyRect, text, theme.mutedAt(GuiTheme::alphaText), FontSelection::PrimaryRegular,
                                keyTextSize, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        if (activeSetting == set) {
            dc.drawRoundedRectangle(keyRect, theme.mutedAt(GuiTheme::alphaText), round);
        }
        if (activeSetting == set && this->capturedKey > 0) {
            std::get<KeyValue>(*set->value) = capturedKey;
            set->update();
            set->userUpdate();
            activeSetting = 0;
            capturedKey = 0;
        }

        dc.drawWrappedTextClipped(textRect, disp, theme.mutedAt(GuiTheme::alphaText), FontSelection::PrimarySemilight, textSize);
        if (shouldSelect(keyRect, cursorPos)) {
            if (justClicked[0]) {
                if (!this->activeSetting) activeSetting = set;
                playClickSound();
            }
            if (justClicked[1]) {
                activeSetting = nullptr;
                std::get<KeyValue>(*set->value) = 0;
                set->update();
                set->userUpdate();
                playClickSound();
            }
        }
        contentBottom = pos.y + rowHeight;
        break;
    }
    case Setting::Type::Enum: {
        RectF enumRect = d2d::controlAtStart(pos, size, checkboxSize * 2.f, checkboxSize, rtl);

        EnumValue& val = std::get<EnumValue>(*set->value);
        auto* entries = set->enumData->getEntries();
        if (!entries || entries->empty()) {
            contentBottom = enumRect.bottom;
            break;
        }

        val.val = std::clamp(val.val, 0, static_cast<int>(entries->size()) - 1);

        auto colOff = theme.track;
        if (!set->rendererInfo.init) {
            set->rendererInfo.init = true;
            set->rendererInfo.col[0] = colOff.r;
            set->rendererInfo.col[1] = colOff.g;
            set->rendererInfo.col[2] = colOff.b;
            set->rendererInfo.col[3] = colOff.a;
        }
        auto text = set->enumData->getSelectedName();

        float entryPadX = checkboxSize * 0.42f;
        float arrowSize = checkboxSize * 0.35f;
        float arrowPad = checkboxSize * 0.45f;
        float enumTextSize = textSize * 0.9f;
        auto ts = dc.getTextSize(text, FontSelection::PrimarySemilight, enumTextSize, false, false,
                                 Vec2 { 10000.f, 10000.f }) +
                  Vec2(8.f, 0.f);
        float maxEntryTextWidth = ts.x;
        for (auto& entry : *entries) {
            maxEntryTextWidth =
                std::max(maxEntryTextWidth, dc.getTextSize(entry.name(), FontSelection::PrimaryRegular, enumTextSize,
                                                           false, false, Vec2 { 10000.f, 10000.f })
                                                .x);
        }

        float maxDropdownWidth = std::max(checkboxSize * 2.f, size * 0.45f);
        float dropdownWidth =
            std::min(maxDropdownWidth,
                     std::max(enumRect.getWidth(), maxEntryTextWidth + entryPadX * 2.f + arrowSize + arrowPad));
        if (rtl)
            enumRect.left = enumRect.right - dropdownWidth;
        else
            enumRect.right = enumRect.left + dropdownWidth;

        float padToName = 0.006335f * rect.getWidth();
        RectF textRect = d2d::labelAfterStartControl(enumRect, pos, size, padToName, rtl);
        auto label = set->getDisplayName();
        float labelHeight = dc.getMeasuredTextHeight(textRect, label, FontSelection::PrimaryRegular, textSize, 3.f);
        float rowHeight = std::max(checkboxSize, labelHeight);
        enumRect = enumRect.translate(0.f, (rowHeight - checkboxSize) * 0.5f);
        textRect = d2d::labelAfterStartControl(enumRect, pos, size, padToName, rtl);
        textRect.top = pos.y;
        textRect.bottom = pos.y + rowHeight;
        float settingBottom = pos.y + rowHeight;

        bool contains = this->shouldSelect(enumRect, cursorPos);
        if (contains && justClicked[1] && resetSettingToDefault(*set)) playClickSound();
        bool dropdownOpen = dropdownSetting == set;
        float& dropdownAnim = dropdownAnimations[set];
        dropdownAnim = std::lerp(dropdownAnim, dropdownOpen ? 1.f : 0.f, Latite::getRenderer().getDeltaTime() * 0.3f);
        if (dropdownOpen && dropdownAnim > 0.995f)
            dropdownAnim = 1.f;
        else if (!dropdownOpen && dropdownAnim < 0.005f)
            dropdownAnim = 0.f;
        bool renderDropdown = dropdownAnim > 0.f;

        auto lerpedColor = util::LerpColorState(set->rendererInfo.col, GuiTheme::Mix(theme.track, theme.hover, 1.f), colOff, contains);
        set->rendererInfo.col[0] = lerpedColor.r;
        set->rendererInfo.col[1] = lerpedColor.g;
        set->rendererInfo.col[2] = lerpedColor.b;
        set->rendererInfo.col[3] = lerpedColor.a;

        dc.fillRoundedRectangle(enumRect, Color(set->rendererInfo.col), round);

        RectF arrowRect = rtl ? RectF { enumRect.left + arrowPad, enumRect.centerY(arrowSize),
                                        enumRect.left + arrowPad + arrowSize, enumRect.centerY(arrowSize) + arrowSize }
                              : RectF { enumRect.right - arrowPad - arrowSize, enumRect.centerY(arrowSize),
                                        enumRect.right - arrowPad, enumRect.centerY(arrowSize) + arrowSize };
        RectF selectedTextRect = rtl ? RectF { enumRect.left + arrowPad + arrowSize + entryPadX, enumRect.top,
                                               enumRect.right - entryPadX, enumRect.bottom }
                                     : RectF { enumRect.left + entryPadX, enumRect.top,
                                               enumRect.right - arrowPad - arrowSize - entryPadX, enumRect.bottom };
        dc.drawSingleLineFitted(selectedTextRect, text, theme.mutedAt(GuiTheme::alphaText), FontSelection::PrimaryRegular,
                                enumTextSize, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        dc.drawBitmapRotated(Latite::getAssets().arrowIcon.getBitmap(), arrowRect, dropdownAnim * 180.f, 0.92f);

        if (renderDropdown) {
            dc.drawRoundedRectangle(enumRect, theme.mutedAt(GuiTheme::alphaText), round);
        }

        dc.drawWrappedTextClipped(textRect, label, theme.mutedAt(GuiTheme::alphaText), FontSelection::PrimaryRegular, textSize);


        float dropdownBottom = enumRect.bottom;
        if (renderDropdown) {
            float entryHeight = checkboxSize * 1.16f;
            float dropdownPad = checkboxSize * 0.22f;
            RectF dropdownRect = { enumRect.left, enumRect.bottom + dropdownPad, enumRect.right,
                                   enumRect.bottom + dropdownPad + entryHeight * static_cast<float>(entries->size()) };
            RectF animatedDropdownRect = dropdownRect;
            animatedDropdownRect.bottom = dropdownRect.top + dropdownRect.getHeight() * dropdownAnim;

            dc.ctx->PushAxisAlignedClip(animatedDropdownRect.get(), D2D1_ANTIALIAS_MODE_ALIASED);
            dc.fillRoundedRectangle(dropdownRect, theme.dropdown, round);
            dc.drawRoundedRectangle(dropdownRect, theme.outline, round, 0.75f,
                                    DrawUtil::OutlinePosition::Inside);

            bool clickedEntry = false;
            for (int i = 0; i < static_cast<int>(entries->size()); ++i) {
                RectF entryRect = { dropdownRect.left, dropdownRect.top + entryHeight * static_cast<float>(i),
                                    dropdownRect.right, dropdownRect.top + entryHeight * static_cast<float>(i + 1) };
                bool entryHovered = dropdownOpen && animatedDropdownRect.contains(cursorPos) &&
                                    this->shouldSelect(entryRect, cursorPos);
                bool entrySelected = i == val.val;
                if (entryHovered || entrySelected) {
                    dc.fillRoundedRectangle(entryRect,
                                            (entrySelected ? theme.accent : d2d::Color::RGB(0xD9, 0xD9, 0xD9))
                                                .asAlpha(entrySelected ? 0.34f : 0.12f),
                                            round);
                }

                RectF entryTextRect = { entryRect.left + entryPadX, entryRect.top, entryRect.right - entryPadX,
                                        entryRect.bottom };
                dc.drawSingleLineFitted(entryTextRect, entries->at(i).name(), theme.mutedAt(GuiTheme::alphaText),
                                        FontSelection::PrimaryRegular, enumTextSize, DWRITE_TEXT_ALIGNMENT_LEADING,
                                        DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

                if (entryHovered) {
                    if (justClicked[0]) {
                        if (val.val != i) {
                            val.val = i;
                            set->update();
                            set->userUpdate();
                        }

                        dropdownSetting = nullptr;
                        clickedEntry = true;
                        playClickSound();
                    }
                }
            }
            dc.ctx->PopAxisAlignedClip();

            if (dropdownOpen && justClicked[0] && !contains && !this->shouldSelect(dropdownRect, cursorPos) &&
                !clickedEntry) {
                dropdownSetting = nullptr;
            }

            dropdownBottom = animatedDropdownRect.bottom;
        }

        if (contains && justClicked[0]) {
            dropdownSetting = dropdownOpen ? nullptr : set;
            activeSetting = nullptr;
            playClickSound();
        }

        contentBottom = renderDropdown ? std::max(dropdownBottom, settingBottom) : settingBottom;
        break;
    }
    case Setting::Type::Color: {
        float padToName = 0.006335f * rect.getWidth();

        RectF colRect = d2d::controlAtStart(pos, size, checkboxSize * 2.f, checkboxSize, rtl);
        bool contains = this->shouldSelect(colRect, cursorPos);
        std::wstring name = set->getDisplayName();

        auto& colVal = std::get<ColorValue>(*set->value);

        RectF textRect = d2d::labelAfterStartControl(colRect, pos, size, padToName, rtl);
        float labelHeight = dc.getMeasuredTextHeight(textRect, name, FontSelection::PrimarySemilight, textSize, 3.f);
        float rowHeight = std::max(checkboxSize, labelHeight);
        colRect = colRect.translate(0.f, (rowHeight - checkboxSize) * 0.5f);
        textRect = d2d::labelAfterStartControl(colRect, pos, size, padToName, rtl);
        textRect.top = pos.y;
        textRect.bottom = pos.y + rowHeight;
        contains = this->shouldSelect(colRect, cursorPos);
        if (contains && justClicked[1] && resetSettingToDefault(*set)) playClickSound();
        dc.drawWrappedTextClipped(textRect, name, theme.mutedAt(GuiTheme::alphaText), FontSelection::PrimarySemilight,
                                  textSize);

        ComPtr<ID2D1LinearGradientBrush> gradientBrush;
        ComPtr<ID2D1GradientStopCollection> gradientStopCollection;

        D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES prop {};
        auto ss = Latite::getRenderer().getScreenSize();
        prop.startPoint = { 0.f, ss.height / 2.f };
        prop.endPoint = { ss.width, ss.height / 2.f };

        d2d::Color col = { colVal.getMainColor().r, colVal.getMainColor().g, colVal.getMainColor().b,
                           colVal.getMainColor().a };

        const D2D1_GRADIENT_STOP stops[] = { 0.f, col.asAlpha(1.f).get(), 1.f, col.get() };

        dc.ctx->CreateGradientStopCollection(stops, _countof(stops), gradientStopCollection.GetAddressOf());
        dc.ctx->CreateLinearGradientBrush(prop, gradientStopCollection.Get(), gradientBrush.GetAddressOf());

        gradientBrush->SetStartPoint({ colRect.left, colRect.centerY() });
        gradientBrush->SetEndPoint({ colRect.right, colRect.centerY() });
        ComPtr<ID2D1GradientStopCollection> stopCol;

        dc.fillRoundedRectangle(colRect, theme.track, round);
        // alpha bar

        float apad = 1.f;
        dc.ctx->PushAxisAlignedClip(
            { colRect.left + apad, colRect.top + apad, colRect.right - apad, colRect.bottom - apad },
            D2D1_ANTIALIAS_MODE_ALIASED);
        drawAlphaBar(dc, colRect, colRect.getWidth() / 8.f, 6);
        dc.ctx->PopAxisAlignedClip();

        dc.fillRoundedRectangle(colRect, gradientBrush.Get(), round);
        dc.drawRoundedRectangle(colRect, gradientBrush.Get(), round, 1.f, DrawUtil::OutlinePosition::Inside);

        if (shouldSelect(colRect, cursorPos)) {
            if (justClicked[0]) {
                playClickSound();
                colorPicker.setting = set;
                colorPicker.dragging = false;
                float pickerWidth = 0.2419f * rect.getWidth();
                cPickerRect = rtl ? RectF { colRect.right - pickerWidth, colRect.bottom + 20.f, 0.f, 0.f }
                                  : RectF { colRect.left, colRect.bottom + 20.f, 0.f, 0.f };
                colorPicker.selectedColor = &colVal.color1;
                auto sCol = *colorPicker.selectedColor;
                colorPicker.pickerColor = util::ColorToHSV({ sCol.r, sCol.g, sCol.b, sCol.a });
                colorPicker.hueMod = colorPicker.pickerColor.h / 360.f;
                colorPicker.svModX = colorPicker.pickerColor.s;
                colorPicker.svModY = 1.f - colorPicker.pickerColor.v;
                colorPicker.opacityMod = sCol.a;
            }
        }
        contentBottom = pos.y + rowHeight;
        break;
    } break;
    case Setting::Type::Float: {
        float sliderHeight = (rect.getHeight() * 0.017730f);
        float textSz = textSize;
        std::wstringstream namew;
        namew << set->getDisplayName();

        std::wstringstream valueStream;
        valueStream << std::get<FloatValue>(*set->value);
        std::wstring formattedValue = valueStream.str();
        auto valueBoxIt = settingBoxes.find(set);
        std::wstring measuredValue = valueBoxIt != settingBoxes.end() && valueBoxIt->second->isSelected()
                                         ? valueBoxIt->second->getText()
                                         : formattedValue;

        RectF textRect = { pos.x, pos.y, pos.x + size, pos.y + checkboxSize };
        textRect.bottom = textRect.top +
                          dc.getMeasuredTextHeight(textRect, namew.str(), FontSelection::PrimarySemilight, textSz, 3.f);
        dc.drawWrappedTextClipped(textRect, namew.str(), theme.mutedAt(GuiTheme::alphaText),
                                  FontSelection::PrimarySemilight, textSz);

        float sliderPadTop = checkboxSize * 0.35f;
        float sliderTop = textRect.bottom + sliderPadTop;
        float valueTextSize = sliderHeight * 1.4f;
        float valuePadX = checkboxSize * 0.35f;
        float measuredValueWidth = dc.getTextSize(measuredValue, Renderer::FontSelection::PrimarySemilight,
                                                  valueTextSize, false, false, Vec2 { 10000.f, 10000.f })
                                       .x +
                                   valuePadX * 2.f;
        float valueWidth = std::min(std::max(measuredValueWidth, checkboxSize * 2.f), size * 0.35f);
        float gapToValue = checkboxSize * 0.35f;
        float valueTextHeight =
            std::max(sliderHeight, dc.getTextLineHeight(Renderer::FontSelection::PrimarySemilight, valueTextSize));
        float valueTextTop = sliderTop + (sliderHeight - valueTextHeight) * 0.5f;
        RectF rightRect =
            rtl ? RectF { pos.x, valueTextTop, pos.x + valueWidth, valueTextTop + valueTextHeight }
                : RectF { pos.x + size - valueWidth, valueTextTop, pos.x + size, valueTextTop + valueTextHeight };
        RectF sliderRect =
            rtl ? RectF { rightRect.right + gapToValue, sliderTop, pos.x + size, sliderTop + sliderHeight }
                : RectF { pos.x, sliderTop, rightRect.left - gapToValue, sliderTop + sliderHeight };
        if (sliderRect.getWidth() < checkboxSize * 3.f) {
            if (rtl)
                sliderRect.left = std::min(sliderRect.left, sliderRect.right - checkboxSize * 3.f);
            else
                sliderRect.right = std::max(sliderRect.right, sliderRect.left + checkboxSize * 3.f);
        }

        float innerPad = 0.2f * sliderRect.getHeight();
        RectF innerSliderRect = { sliderRect.left + innerPad, sliderRect.top + innerPad, sliderRect.right - innerPad,
                                  sliderRect.bottom - innerPad };

        float min = std::get<FloatValue>(set->min);
        float max = std::get<FloatValue>(set->max);
        float interval = std::get<FloatValue>(set->interval);

        if (valueBoxIt == settingBoxes.end()) {
            auto valueBox = std::make_shared<TextBox>(rightRect);
            valueBox->setText(formattedValue);
            valueBox->setCaretLocation(static_cast<int>(formattedValue.size()));
            valueBoxIt = settingBoxes.emplace(set, std::move(valueBox)).first;
            Latite::get().addTextBox(valueBoxIt->second.get());
        }

        auto& valueBox = *valueBoxIt->second;
        valueBox.setRect(rightRect);
        if (valueBox.isSelected()) {
            if (auto typedValue = parseSliderValue(valueBox.getText())) {
                float newValue = std::clamp(*typedValue, min, max);
                if (std::isfinite(interval) && interval > 0.f) {
                    newValue = std::round(newValue / interval) * interval;
                }
                newValue = std::clamp(newValue, min, max);
                auto& currentValue = std::get<FloatValue>(*set->value).value;
                if (newValue != currentValue) {
                    currentValue = newValue;
                    set->update();
                    set->userUpdate();
                }
            }
        } else {
            valueStream.str(L"");
            valueStream.clear();
            valueStream << std::get<FloatValue>(*set->value);
            formattedValue = valueStream.str();
            valueBox.setText(formattedValue);
            valueBox.setCaretLocation(static_cast<int>(formattedValue.size()));
        }

        auto valueBoxColor = theme.track;
        valueBox.render(dc, round, valueBoxColor, theme.accent, DWRITE_TEXT_ALIGNMENT_CENTER);
        if (valueBox.isSelected()) {
            dc.drawRoundedRectangle(rightRect, theme.accent, round, 1.f);
        }

        if (justClicked[0]) {
            bool selectValueBox = shouldSelect(rightRect, cursorPos);
            if (selectValueBox && !valueBox.isSelected()) playClickSound();
            valueBox.setSelected(selectValueBox);
        }


        if (!this->activeSetting) {
            if (justClicked[0] && shouldSelect(sliderRect, cursorPos)) {
                activeSetting = set;
                playClickSound();
            }
        } else {
            if (activeSetting == set) {
                if (!mouseButtons[0]) activeSetting = nullptr;

                float find = rtl ? (sliderRect.right - cursorPos.x) / sliderRect.getWidth()
                                 : (cursorPos.x - sliderRect.left) / sliderRect.getWidth();

                float percent = (find);

                float newVal = percent * (std::get<FloatValue>(set->max) - min);
                newVal += min;

                newVal = std::clamp(newVal, min, max);
                if (std::isfinite(interval) && interval > 0.f) {
                    newVal = std::round(newVal / interval) * interval;
                }
                newVal = std::clamp(newVal, min, max);

                std::get<FloatValue>(*set->value) = newVal;
                set->update();
                set->userUpdate();
            }
        }

        float range = max - min;
        float percent = range == 0.f ? 0.f : (std::get<FloatValue>(*set->value) - min) / range;
        percent = std::clamp(percent, 0.f, 1.f);
        float oRight = innerSliderRect.right;
        float oLeft = innerSliderRect.left;
        float newStop = 0.f;

        if (activeSetting == set) {
            newStop = cursorPos.x;
        } else {
            newStop = rtl ? sliderRect.right - (sliderRect.getWidth() * percent)
                          : sliderRect.left + (sliderRect.getWidth() * percent);
        }
        if (rtl) {
            innerSliderRect.left = std::clamp(newStop, oLeft, oRight);
        } else {
            innerSliderRect.right = std::clamp(newStop, oLeft, oRight);
        }

        dc.fillRoundedRectangle(sliderRect, theme.track,
                                sliderRect.getHeight() / 2.f);
        dc.fillRoundedRectangle(innerSliderRect, theme.accent, innerSliderRect.getHeight() / 2.f);

        dc.brush->SetColor(theme.text.get());
        dc.ctx->FillEllipse(D2D1::Ellipse({ rtl ? innerSliderRect.left : innerSliderRect.right, sliderRect.centerY() },
                                          sliderRect.getHeight() * 0.6f, sliderRect.getHeight() * 0.6f),
                            dc.brush);
        contentBottom = std::max(sliderRect.bottom, rightRect.bottom);
        break;
    }
    default:
        contentBottom = pos.y;
        break;
    }

    // Muted description under the row. Hovering anywhere on the row counts, so
    // pointing at the label (not only the control) shows it too. The extra
    // height eases in instead of snapping, otherwise the rows below jump.
    const std::wstring description = set->desc();
    const bool rowHover = style.showDescriptions &&
                          (rowHovered ||
                          shouldSelect({ pos.x, pos.y, pos.x + size, std::max(contentBottom, pos.y + 1.f) }, cursorPos));

    float& anim = descAnim[set];
    const float target = (!description.empty() && rowHover) ? 1.f : 0.f;
    anim = std::lerp(anim, target, std::clamp(Latite::getRenderer().getDeltaTime() * 0.35f * style.motionSpeed, 0.f, 1.f));
    if (anim < 0.002f) anim = 0.f;
    if (anim > 0.998f) anim = 1.f;

    if (anim > 0.f) {
        const float descSize = px(10.5f);
        const float lineHeight = dc.getTextLineHeight(FontSelection::PrimaryRegular, descSize);
        const float descTop = contentBottom + px(GuiTheme::spaceXs) * 0.5f * anim;
        const d2d::Rect descRect { pos.x, descTop, pos.x + size, descTop + lineHeight };
        if (anim > 0.06f) {
            dc.drawText(descRect,
                        dc.ellipsizeToWidth(description, FontSelection::PrimaryRegular, descSize, descRect.getWidth()),
                        theme.mutedAt(GuiTheme::alphaTextDescription * anim), FontSelection::PrimaryRegular, descSize,
                        DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, false);
        }
        contentBottom = descTop + lineHeight + px(GuiTheme::spaceXs) * anim;
    }

    return contentBottom;
}

namespace {
    std::wstring upperWide(std::wstring text) {
        for (auto& c : text) c = static_cast<wchar_t>(towupper(c));
        return text;
    }
}

void ClickGUI::refreshStyle() {
    auto& m = Latite::get().menu;
    auto f = [](ValueType& v) { return std::get<FloatValue>(v).value; };
    auto b = [](ValueType& v) { return std::get<BoolValue>(v).value; };
    auto c = [](ValueType& v) {
        const auto col = std::get<ColorValue>(v).getMainColor();
        return d2d::Color(col.r, col.g, col.b, col.a);
    };

    style.brandVisible = b(m.brandVisible);
    style.brandIcon = b(m.brandIcon);
    style.brandCustomFont = b(m.brandCustomFont);
    style.brandScale = f(m.brandScale);
    style.brandLetterSpacing = f(m.brandLetterSpacing);
    style.brandIconGap = f(m.brandIconGap);
    style.brandOffsetX = f(m.brandOffsetX);
    style.brandOffsetY = f(m.brandOffsetY);
    style.brandTextAlpha = f(m.brandTextAlpha);

    style.plateVisible = b(m.plateVisible);
    style.plateColor = c(m.plateColor);
    style.plateWidthScale = f(m.plateWidthScale);
    style.plateHeightScale = f(m.plateHeightScale);
    style.plateRadius = f(m.plateRadius);
    style.plateFeather = f(m.plateFeather);

    style.panel = c(m.colorPanel);
    style.sidebar = c(m.colorSidebar);
    style.card = c(m.colorCard);
    style.outline = c(m.colorOutline);
    style.text = c(m.colorText);
    style.textMuted = c(m.colorMuted);

    style.panelRadius = f(m.shapePanelRadius);
    style.cardRadius = f(m.shapeCardRadius);
    style.controlRadius = f(m.shapeControlRadius);

    style.typeScale = f(m.typeScale);
    style.uppercaseTitles = b(m.typeUppercase);
    style.showDescriptions = b(m.typeDescriptions);

    style.motionSpeed = f(m.motionSpeed);
    style.animatePanel = b(m.motionPanel);

    style.sidebarWidth = f(m.layoutSidebarWidth);
    style.density = f(m.layoutDensity);
}

std::wstring ClickGUI::titleCase(std::wstring const& text) const {
    return style.uppercaseTitles ? upperWide(text) : text;
}

bool ClickGUI::resetSettingToDefault(Setting& set) {
    if (!set.value) return false;
    if (std::holds_alternative<ActionValue>(*set.value)) return false;
    // Script-provided settings have no recorded default, so leave them alone.
    if (set.defaultValue.valueless_by_exception()) return false;
    if (set.defaultValue.index() != set.value->index()) return false;

    // Values are not all equality-comparable, so a restore is always applied.
    *set.value = set.defaultValue;
    set.update();
    set.userUpdate();
    return true;
}

bool ClickGUI::shouldSelect(d2d::Rect rc, Vec2 const& pt) {
    // Every hover test goes through here, so this is where a row learns it is
    // hovered for the inline description above.
    if (!disableSettingInteraction && Screen::shouldSelect(rc, pt)) rowHovered = true;

    if (modClip) {
        if (!modClip.value().contains(pt) || !Screen::shouldSelect(rc, pt)) {
            return false;
        }
    }
    return Screen::shouldSelect(rc, pt);
}

void ClickGUI::drawColorPicker() {
    auto& cursorPos = SDK::ClientInstance::get()->cursorPos;
    const bool rtl = Latite::get().getL10nData().isSelectedLanguageRightToLeft();
    D2DUtil dc;
    dc.ctx->SetTarget(auxiliaryBitmap.Get());
    dc.ctx->Clear();

    float rectWidth = 0.2419f * rect.getWidth();
    cPickerRect.right = cPickerRect.left + rectWidth;

    float boxWidth = 0.79f * rectWidth;
    float remPad = (rectWidth - boxWidth) / 2.f;

    // Color PIcker Text
    float textSize = 0.09f * rectWidth;
    RectF titleRect = { cPickerRect.left + remPad, cPickerRect.top + remPad, cPickerRect.right - remPad,
                        cPickerRect.top + remPad + textSize };

    {
        dc.drawSingleLineFitted(titleRect, LocalizeString::get("client.ui.clickGui.colorPicker.name"),
                                theme.mutedAt(GuiTheme::alphaText), Renderer::FontSelection::PrimaryLight, textSize,
                                DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    float boxTop = titleRect.bottom + remPad;

    RectF boxRect = { titleRect.left, boxTop, titleRect.right, boxTop + boxWidth };

    ComPtr<ID2D1LinearGradientBrush> mainColorBrush;
    ComPtr<ID2D1LinearGradientBrush> valueBrush;
    ComPtr<ID2D1LinearGradientBrush> hueBrush;
    ComPtr<ID2D1LinearGradientBrush> alphaBrush;

    // TODO: support chroma, multiple colors
    auto& colVal = std::get<ColorValue>(*colorPicker.setting->value);
    d2d::Color col = util::HSVToColor(colorPicker.pickerColor);
    d2d::Color sCol = { colorPicker.selectedColor->r, colorPicker.selectedColor->g, colorPicker.selectedColor->b,
                        colorPicker.selectedColor->a };
    d2d::Color nsCol = util::HSVToColor({ util::ColorToHSV(sCol).h, 1.f, 1.f });
    d2d::Color baseCol = util::HSVToColor({ colorPicker.pickerColor.h, 1.f, 1.f });

    // main brush
    {
        ComPtr<ID2D1GradientStopCollection> gradientStopCollection;

        D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES prop {};
        auto ss = Latite::getRenderer().getScreenSize();
        prop.startPoint = { boxRect.left, boxRect.top };
        prop.endPoint = { boxRect.right, boxRect.top };

        const D2D1_GRADIENT_STOP stops[] = { 0.f, theme.mutedAt(GuiTheme::alphaText).get(), 1.f, baseCol.get() };

        dc.ctx->CreateGradientStopCollection(stops, _countof(stops), gradientStopCollection.GetAddressOf());
        dc.ctx->CreateLinearGradientBrush(prop, gradientStopCollection.Get(), mainColorBrush.GetAddressOf());
    }

    // Value brush
    {
        ComPtr<ID2D1GradientStopCollection> gradientStopCollection;

        D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES prop {};
        auto ss = Latite::getRenderer().getScreenSize();
        prop.startPoint = { boxRect.left, boxRect.bottom };
        prop.endPoint = { boxRect.left, boxRect.top };

        const D2D1_GRADIENT_STOP stops[] = { 0.f, { 0.f, 0.f, 0.f, 1.f }, 1.f, { 0.f, 0.f, 0.f, 0.f } };

        dc.ctx->CreateGradientStopCollection(stops, _countof(stops), gradientStopCollection.GetAddressOf());
        dc.ctx->CreateLinearGradientBrush(prop, gradientStopCollection.Get(), valueBrush.GetAddressOf());
    }
    // Draw inner part of colorpicker

    dc.fillRectangle(boxRect, mainColorBrush.Get());
    dc.fillRectangle(boxRect, valueBrush.Get());
    dc.drawRectangle(boxRect, theme.track, 2.f);

    float hueBarHeight = boxRect.getHeight() * 0.0506329f;

    float padToHueBar = remPad * 0.6f;

    RectF hueBar = { boxRect.left, boxRect.bottom + padToHueBar, boxRect.right,
                     boxRect.bottom + hueBarHeight + padToHueBar };

    // Hue brush
    {
        ComPtr<ID2D1GradientStopCollection> gradientStopCollection;

        D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES prop {};
        auto ss = Latite::getRenderer().getScreenSize();
        prop.startPoint = { hueBar.left, hueBar.top };
        prop.endPoint = { hueBar.right, hueBar.top };

        float hueMod = 0.f;

        const D2D1_GRADIENT_STOP stops[] = {
            { 0.f, d2d::Color(util::HSVToColor({ 0.f, 1.f, 1.f })).get() },
            { 1.f / 7.f, d2d::Color(util::HSVToColor({ (1.f / 7.f) * 360.f, 1.f, 1.f })).get() },
            { 2.f / 7.f, d2d::Color(util::HSVToColor({ (2.f / 7.f) * 360.f, 1.f, 1.f })).get() },
            { 3.f / 7.f, d2d::Color(util::HSVToColor({ (3.f / 7.f) * 360.f, 1.f, 1.f })).get() },
            { 4.f / 7.f, d2d::Color(util::HSVToColor({ (4.f / 7.f) * 360.f, 1.f, 1.f })).get() },
            { 5.f / 7.f, d2d::Color(util::HSVToColor({ (5.f / 7.f) * 360.f, 1.f, 1.f })).get() },
            { 6.f / 7.f, d2d::Color(util::HSVToColor({ (6.f / 7.f) * 360.f, 1.f, 1.f })).get() },
            { 1.f, d2d::Color(util::HSVToColor({ 0.f, 1.f, 1.f })).get() },
        };

        dc.ctx->CreateGradientStopCollection(stops, 8, gradientStopCollection.GetAddressOf());
        dc.ctx->CreateLinearGradientBrush(prop, gradientStopCollection.Get(), hueBrush.GetAddressOf());
    }

    dc.fillRoundedRectangle(hueBar, hueBrush.Get(), hueBar.getHeight() / 2.f);
    dc.drawRoundedRectangle(hueBar, theme.track, hueBar.getHeight() / 2.f,
                            hueBar.getHeight() / 4.f, DrawUtil::OutlinePosition::Outside);

    RectF alphaBar = { hueBar.left, hueBar.bottom + padToHueBar, hueBar.right,
                       hueBar.bottom + padToHueBar + hueBarHeight };

    // Alpha brush
    {
        ComPtr<ID2D1GradientStopCollection> gradientStopCollection;

        D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES prop {};
        auto ss = Latite::getRenderer().getScreenSize();
        prop.startPoint = { alphaBar.left, alphaBar.top };
        prop.endPoint = { alphaBar.right, alphaBar.top };

        float hueMod = 0.f;

        const D2D1_GRADIENT_STOP stops[] = { { 0.f, col.asAlpha(0.f).get() }, { 1.f, col.asAlpha(1.f).get() } };

        dc.ctx->CreateGradientStopCollection(stops, _countof(stops), gradientStopCollection.GetAddressOf());
        dc.ctx->CreateLinearGradientBrush(prop, gradientStopCollection.Get(), alphaBrush.GetAddressOf());
    }

    dc.fillRoundedRectangle(alphaBar, { 1.f, 1.f, 1.f, 0.5f }, alphaBar.getHeight() / 2.f);

    drawAlphaBar(dc, alphaBar, alphaBar.getHeight() / 2.f, 2);
    // dc.fillRoundedRectangle(hueBar, hueBrush.Get(), hueBar.getHeight() / 2.f);
    dc.fillRoundedRectangle(alphaBar, alphaBrush.Get(), alphaBar.getHeight() / 2.f);
    dc.drawRoundedRectangle(alphaBar, d2d::Color::RGB(0x37, 0x37, 0x37).asAlpha(0.88f), alphaBar.getHeight() / 2.f,
                            alphaBar.getHeight() / 3.f, DrawUtil::OutlinePosition::Outside);

    // color hex edits/displays

    std::array<std::optional<StoredColor>, 3> cols = { colVal.getMainColor(), std::nullopt, std::nullopt };

    if (colVal.isChroma) {
        cols[1] = colVal.color2;
        cols[2] = colVal.color3;
    }

    RectF lastrc = alphaBar;
    for (size_t i = 0; i < cols.size(); ++i) {
        auto& c = cols[i];
        if (c.has_value()) {
            float colorModeWidth = alphaBar.getWidth() / 4.f;
            float hexBoxWidth = alphaBar.getWidth() * 0.617f;
            float boxHeight = alphaBar.getHeight() * 2.f;
            float colorDisplayWidth = boxHeight;

            float pad = (alphaBar.getWidth() - colorModeWidth - hexBoxWidth - colorDisplayWidth) / 3.f;

            RectF totalDisplayRect = lastrc.translate(0.f, padToHueBar);
            totalDisplayRect.bottom = totalDisplayRect.top + boxHeight;
            lastrc = totalDisplayRect;
            RectF colorModeRect = { totalDisplayRect.left, totalDisplayRect.top, totalDisplayRect.left + colorModeWidth,
                                    totalDisplayRect.bottom };
            RectF hexBox = { colorModeRect.right + pad, totalDisplayRect.top, colorModeRect.right + pad + hexBoxWidth,
                             totalDisplayRect.bottom };
            RectF colorDisplayRect = { totalDisplayRect.right - pad - colorDisplayWidth, totalDisplayRect.top,
                                       totalDisplayRect.right - pad, totalDisplayRect.bottom };

            if (pickerTextBoxes.size() <= i) {
                pickerTextBoxes.insert(pickerTextBoxes.begin() + i, TextBox(hexBox, 7));
                Latite::get().addTextBox(&pickerTextBoxes[i]);
            }
            auto& tb = pickerTextBoxes[i];

            auto bgCol = theme.track;

            auto round = 0.1875f * colorModeRect.getHeight();

            dc.fillRoundedRectangle(colorModeRect, bgCol, round);
            // dc.fillRoundedRectangle(hexBox, bgCol, round);
            dc.fillRoundedRectangle(colorDisplayRect, col.asAlpha(colorPicker.opacityMod), round);

            std::wstring alphaTxt = util::StrToWStr(std::format("{:.2f}", colorPicker.opacityMod));

            dc.drawText(colorDisplayRect, alphaTxt,
                        (colorPicker.opacityMod < 0.5f || colorPicker.pickerColor.v < 0.5f) ? theme.accent
                                                                                            : theme.text,
                        Renderer::FontSelection::PrimaryRegular, colorDisplayRect.getHeight() * 0.5f,
                        DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            tb.setRect(hexBox);

            if (!tb.isSelected()) {
                tb.setText(util::StrToWStr("#" + col.getHex()));
            }

            tb.render(dc, round, bgCol, theme.accent);
            if (tb.isSelected()) {
                d2d::Color newCol = col;
                std::string txt = util::WStrToStr(tb.getText());
                if (txt[0] == '#') {
                    txt = txt.substr(1);
                }
                if (txt.size() == 6) try {
                        newCol = d2d::Color::Hex(txt);
                    } catch (...) {}

                auto newHSV = util::ColorToHSV(newCol);
                colorPicker.svModX = newHSV.s;
                colorPicker.svModY = 1.f - newHSV.v;
                colorPicker.hueMod = newHSV.h / 360.f;
            } else {
                tb.setCaretLocation(static_cast<int>(tb.getText().size()));
            }

            if (justClicked[0]) {
                tb.setSelected(hexBox.contains(cursorPos));
            }

        }
    }

    float ellipseRadius = 0.75f * alphaBar.getHeight();

    // sv
    if (colorPicker.isEditingSV || (justClicked[0] && boxRect.contains(cursorPos))) {
        colorPicker.svModX =
            std::max(std::min(cursorPos.x - boxRect.left, boxRect.getWidth()) / boxRect.getWidth(), 0.f);
        colorPicker.svModY =
            std::max(std::min(cursorPos.y - boxRect.top, boxRect.getHeight()) / boxRect.getHeight(), 0.f);

        colorPicker.isEditingSV = true;
    }

    // hue
    if (colorPicker.isEditingHue || (justClicked[0] && hueBar.contains(cursorPos))) {
        colorPicker.hueMod = std::max(std::min(cursorPos.x - hueBar.left, hueBar.getWidth()) / hueBar.getWidth(), 0.f);
        colorPicker.isEditingHue = true;
    }

    // alpha
    if (colorPicker.isEditingOpacity || (justClicked[0] && alphaBar.contains(cursorPos))) {
        colorPicker.opacityMod =
            std::max(std::min(cursorPos.x - alphaBar.left, alphaBar.getWidth()) / alphaBar.getWidth(), 0.f);

        float val = colorPicker.opacityMod;

        float interval = 0.05f;

        // Find a good value to set to ("latch to nearest")
        val /= interval;
        val = std::round(val);
        val *= interval;

        colorPicker.opacityMod = val;
        colorPicker.isEditingOpacity = true;
    }

    if (!mouseButtons[0]) {
        colorPicker.isEditingSV = false;
        colorPicker.isEditingHue = false;
        colorPicker.isEditingOpacity = false;
    }

    {
        colorPicker.pickerColor.h = (colorPicker.hueMod * 360.f);
        colorPicker.pickerColor.s = colorPicker.svModX;
        colorPicker.pickerColor.v = 1.f - colorPicker.svModY;
    }

    // SV
    {
        auto ellipse = D2D1::Ellipse({ boxRect.left + (hueBar.getWidth() * colorPicker.svModX),
                                       boxRect.top + (boxRect.getHeight() * colorPicker.svModY) },
                                     ellipseRadius, ellipseRadius);
        dc.brush->SetColor(col.asAlpha(1.f).get());
        dc.ctx->FillEllipse(ellipse, dc.brush);
        dc.brush->SetColor(theme.text.get());
        dc.ctx->DrawEllipse(ellipse, dc.brush, ellipseRadius / 2.f);
    }

    // hue
    {
        auto ellipse = D2D1::Ellipse({ hueBar.left + (hueBar.getWidth() * colorPicker.hueMod), hueBar.centerY() },
                                     ellipseRadius, ellipseRadius);
        auto huedCol = util::HSVToColor({ colorPicker.hueMod * 360.f, 1.f, 1.f });
        dc.brush->SetColor(d2d::Color(huedCol).get());
        dc.ctx->FillEllipse(ellipse, dc.brush);
        dc.brush->SetColor(theme.text.get());
        dc.ctx->DrawEllipse(ellipse, dc.brush, ellipseRadius / 2.f);
    }

    // alpha
    {
        auto ellipse =
            D2D1::Ellipse({ alphaBar.left + (alphaBar.getWidth() * colorPicker.opacityMod), alphaBar.centerY() },
                          ellipseRadius, ellipseRadius);
        dc.brush->SetColor(col.asAlpha(colorPicker.opacityMod).get());
        dc.ctx->FillEllipse(ellipse, dc.brush);
        dc.brush->SetColor(theme.text.get());
        dc.ctx->DrawEllipse(ellipse, dc.brush, ellipseRadius / 2.f);
    }

    cPickerRect.bottom = alphaBar.bottom + remPad * 2.f + 50.f;

    dc.ctx->SetTarget(Latite::getRenderer().getBitmap());

    // draw menu

    dc.fillRoundedRectangle(cPickerRect, theme.panel, 19.f * adaptedScale);
    dc.drawRoundedRectangle(cPickerRect, theme.outline, 19.f * adaptedScale,
                            4.f * adaptedScale, DrawUtil::OutlinePosition::Outside);

    // x button
    float xWidth = 0.06f * rectWidth;
    RectF xRect = rtl ? RectF { cPickerRect.left + xWidth, cPickerRect.top + xWidth, cPickerRect.left + xWidth * 2.f,
                                cPickerRect.top + xWidth * 2.f }
                      : RectF { cPickerRect.right - xWidth * 2.f, cPickerRect.top + xWidth, cPickerRect.right - xWidth,
                                cPickerRect.top + xWidth * 2.f };
    dc.ctx->DrawBitmap(Latite::getAssets().xIcon.getBitmap(), xRect);

    if (justClicked[0] && xRect.contains(cursorPos)) {
        colorPicker.queueClose = true;
        playClickSound();
    }

    // inner contents
    dc.ctx->DrawBitmap(auxiliaryBitmap.Get());

    RectF pickerTopBar = { cPickerRect.left, cPickerRect.top, cPickerRect.right, boxRect.top };

    if (!colorPicker.dragging && justClicked[0] && pickerTopBar.contains(cursorPos)) {
        colorPicker.dragging = true;
        colorPicker.dragOffs = cursorPos - cPickerRect.getPos();
    }

    if (!mouseButtons[0]) colorPicker.dragging = false;

    if (colorPicker.dragging) {
        cPickerRect.setPos(cursorPos - colorPicker.dragOffs);
    }

    auto ss = Latite::getRenderer().getScreenSize();
    util::KeepInBounds(cPickerRect, { 0.f, 0.f, ss.width, ss.height });
}

