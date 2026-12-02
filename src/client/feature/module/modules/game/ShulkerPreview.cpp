#include "pch.h"
#include "ShulkerPreview.h"
#include "client/Latite.h"
#include "client/event/Eventing.h"
#include "client/event/events/RenderLayerEvent.h"
#include "client/event/events/RenderOverlayEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/gui/GuiData.h"
#include "mc/common/client/gui/ScreenView.h"
#include "mc/common/client/gui/controls/UIControl.h"
#include "mc/common/client/renderer/TexturePtr.h"
#include "mc/common/client/renderer/screen/MinecraftUIRenderContext.h"
#include "mc/common/client/renderer/screen/ScreenContext.h"
#include "mc/common/client/gui/controls/VisualTree.h"
#include "mc/common/nbt/CompoundTagVariant.h"
#include "mc/common/world/Item.h"
#include "mc/common/world/ItemStack.h"
#include "mc/common/world/ItemStackBase.h"
#include "mc/common/world/actor/player/Inventory.h"
#include "mc/common/world/actor/player/Player.h"
#include "mc/common/world/actor/player/PlayerInventory.h"
#include "util/DrawContext.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace {
constexpr int columns = 9;
constexpr int rows = 3;
constexpr int slotCount = columns * rows;
constexpr float slotSize = 18.f;
constexpr float slotStride = slotSize + 2.f;
constexpr float panelPad = 5.f;
constexpr float panelWidth = columns * slotStride + panelPad * 2.f - 2.f;
constexpr float panelHeight = rows * slotStride + panelPad * 2.f - 2.f;

// SlotData is std::string collection + int index (40 bytes with padding).
constexpr std::size_t slotRecordSize = 0x28;
constexpr std::size_t indexWithinSlot = 0x20;

// ContainerScreenController member layout, in declaration order:
//   mSelectedSlotData (SlotData)      +0x00
//   mLastSelectedSlotData (SlotData)  +0x28
//   mHoveredSlotData (SlotData)       +0x50
//   mShowHoverText .. mHoverTextSkipNextGamepadHover (bools/ints)
//   mLastHoverTime (steady_clock::time_point)  +0x88
//   mStartDraggingSlotData (SlotData) +0x90
//   mPointerHasMoved (bool)           +0xB8
constexpr std::size_t hoveredWithinGroup = 0x50;
constexpr std::size_t groupSpan = 0xB9;

bool hasItem(SDK::ItemStackBase* stack) {
    if (!stack || IsBadReadPtr(stack, sizeof(SDK::ItemStackBase))) return false;
    if (!stack->item || IsBadReadPtr(stack->item, sizeof(void*))) return false;
    return *stack->item != nullptr && stack->itemCount > 0;
}

std::string lower(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

bool containsNoCase(std::string_view text, std::string_view needle) {
    if (needle.empty() || text.size() < needle.size()) return false;

    auto lowerChar = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };

    for (std::size_t i = 0; i + needle.size() <= text.size(); ++i) {
        bool match = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            if (lowerChar(text[i + j]) != lowerChar(needle[j])) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

// Only screens that own item slots have a ContainerScreenController worth
// reading. HUD, chat and toast layers render through their own ScreenView and
// must not overwrite the controller we keep.
bool isContainerScreenName(std::string const& name) {
    const std::string n = lower(name);
    static constexpr std::string_view terms[] { "container", "inventory", "chest",     "shulker", "barrel",
                                                "hopper",    "furnace",   "crafting",  "anvil",   "beacon",
                                                "dispenser", "dropper",   "smithing",  "brew",    "creative" };
    for (auto term : terms) {
        if (n.find(term) != std::string::npos) return true;
    }
    return false;
}

bool endsWith(std::string const& text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool isSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string_view trimView(std::string_view text) {
    while (!text.empty() && isSpace(text.front())) text.remove_prefix(1);
    while (!text.empty() && isSpace(text.back())) text.remove_suffix(1);
    return text;
}

std::size_t matchingBracket(std::string_view text, std::size_t openPos) {
    if (openPos >= text.size()) return std::string_view::npos;

    const char open = text[openPos];
    const char close = open == '[' ? ']' : '}';
    if (open != '[' && open != '{') return std::string_view::npos;

    int depth = 0;
    bool inString = false;
    char quote = 0;

    for (std::size_t i = openPos; i < text.size(); ++i) {
        const char c = text[i];
        if (inString) {
            if (c == '\\') {
                ++i;
            } else if (c == quote) {
                inString = false;
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            inString = true;
            quote = c;
            continue;
        }
        if (c == open) {
            ++depth;
        } else if (c == close) {
            --depth;
            if (depth == 0) return i;
        }
    }
    return std::string_view::npos;
}

// Finds `"Items": [ ... ]` anywhere in the NBT text, so top-level and
// BlockEntityTag-style layouts both work.
std::string_view findList(std::string_view nbt, std::string_view key) {
    std::size_t pos = 0;
    while ((pos = nbt.find(key, pos)) != std::string_view::npos) {
        std::size_t after = pos + key.size();
        pos = after;

        if (pos - key.size() > 0) {
            const char before = nbt[pos - key.size() - 1];
            if (!isSpace(before) && before != '{' && before != ',' && before != '"' && before != '\'') continue;
        }

        std::size_t i = after;
        while (i < nbt.size() && isSpace(nbt[i])) ++i;
        if (i < nbt.size() && (nbt[i] == '"' || nbt[i] == '\'')) ++i;
        while (i < nbt.size() && isSpace(nbt[i])) ++i;
        if (i >= nbt.size() || nbt[i] != ':') continue;
        ++i;
        while (i < nbt.size() && isSpace(nbt[i])) ++i;
        if (i >= nbt.size() || nbt[i] != '[') continue;
        return nbt.substr(i);
    }
    return {};
}

std::string readStringValue(std::string_view value) {
    value = trimView(value);
    if (value.empty()) return {};

    if (value.front() == '"' || value.front() == '\'') {
        const char quote = value.front();
        std::string out;
        for (std::size_t i = 1; i < value.size(); ++i) {
            const char c = value[i];
            if (c == '\\' && i + 1 < value.size()) {
                const char escaped = value[++i];
                switch (escaped) {
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                default: out += escaped; break;
                }
                continue;
            }
            if (c == quote) break;
            out += c;
        }
        return out;
    }

    std::size_t end = 0;
    while (end < value.size() && value[end] != ',' && value[end] != '}' && value[end] != ']' &&
           !isSpace(value[end])) {
        ++end;
    }
    return std::string(value.substr(0, end));
}

std::string_view valueForKey(std::string_view compound, std::string_view key) {
    std::size_t pos = 0;
    while ((pos = compound.find(key, pos)) != std::string_view::npos) {
        std::size_t after = pos + key.size();

        // Match the key as a whole word so "Name" cannot hit "CustomName".
        if (pos > 0) {
            const char before = compound[pos - 1];
            const bool wordChar = (before >= 'a' && before <= 'z') || (before >= 'A' && before <= 'Z') ||
                                  (before >= '0' && before <= '9') || before == '_';
            if (wordChar) {
                pos = after;
                continue;
            }
        }

        std::size_t i = after;
        while (i < compound.size() && isSpace(compound[i])) ++i;
        if (i < compound.size() && (compound[i] == '"' || compound[i] == '\'')) ++i;
        while (i < compound.size() && isSpace(compound[i])) ++i;
        if (i >= compound.size() || compound[i] != ':') {
            pos = after;
            continue;
        }
        ++i;
        while (i < compound.size() && isSpace(compound[i])) ++i;
        return compound.substr(i);
    }
    return {};
}

int readIntValue(std::string_view value, int fallback) {
    value = trimView(value);
    if (value.empty()) return fallback;

    std::size_t i = 0;
    int sign = 1;
    if (value[i] == '-' || value[i] == '+') {
        if (value[i] == '-') sign = -1;
        ++i;
    }

    int result = 0;
    bool found = false;
    while (i < value.size() && value[i] >= '0' && value[i] <= '9') {
        found = true;
        result = result * 10 + (value[i] - '0');
        ++i;
    }
    return found ? result * sign : fallback;
}

std::string shortItemName(std::string name) {
    constexpr std::string_view prefix = "minecraft:";
    if (name.starts_with(prefix)) name.erase(0, prefix.size());

    std::string out;
    for (char c : name) {
        if (c == '_' || c == ':' || c == '.') break;
        if (out.size() >= 3) break;
        out += c;
    }
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return out;
}

// Texture paths an item icon can live at. Bedrock keeps item icons in
// textures/items and block items in textures/blocks, but many files kept their
// pre-1.13 name: golden_apple is apple_golden, cooked_beef is beef_cooked,
// oak_planks is planks_oak, stone_bricks is stonebrick, and wooden stairs and
// slabs are drawn with their planks. The rename table below holds the ones that
// were checked against the vanilla pack; anything still missing shows the short
// item name instead of a wrong picture.
std::vector<std::string> iconCandidates(std::string name) {
    if (name.starts_with("minecraft:")) name.erase(0, 10);

    std::vector<std::string> paths;
    auto add = [&paths](std::string path) {
        if (std::find(paths.begin(), paths.end(), path) == paths.end()) paths.push_back(std::move(path));
    };
    auto addBase = [&add](std::string const& base) {
        if (base.empty()) return;
        add("textures/items/" + base);
        add("textures/blocks/" + base);
    };

    // Ids whose icon file is named differently in the vanilla pack.
    struct Rename {
        std::string_view id;
        std::string_view path;
    };
    constexpr Rename renames[] {
        { "enchanted_golden_apple", "textures/items/apple_golden" },
        { "stone_bricks", "textures/blocks/stonebrick" },
        { "mossy_stone_bricks", "textures/blocks/stonebrick_mossy" },
        { "cracked_stone_bricks", "textures/blocks/stonebrick_cracked" },
        { "chiseled_stone_bricks", "textures/blocks/stonebrick_carved" },
        { "granite", "textures/blocks/stone_granite" },
        { "polished_granite", "textures/blocks/stone_granite_smooth" },
        { "diorite", "textures/blocks/stone_diorite" },
        { "polished_diorite", "textures/blocks/stone_diorite_smooth" },
        { "andesite", "textures/blocks/stone_andesite" },
        { "polished_andesite", "textures/blocks/stone_andesite_smooth" },
        { "crafting_table", "textures/blocks/crafting_table_front" },
        { "enchanting_table", "textures/blocks/enchanting_table_top" },
        { "oak_door", "textures/items/door_wood" },
        { "spruce_door", "textures/items/door_spruce" },
        { "birch_door", "textures/items/door_birch" },
        { "jungle_door", "textures/items/door_jungle" },
        { "acacia_door", "textures/items/door_acacia" },
        { "dark_oak_door", "textures/items/door_dark_oak" },
        { "iron_door", "textures/items/door_iron" },
        { "book", "textures/items/book_normal" },
        { "writable_book", "textures/items/book_writable" },
        { "written_book", "textures/items/book_written" },
        { "enchanted_book", "textures/items/book_enchanted" },
        { "dragon_breath", "textures/items/dragons_breath" },
        { "cod", "textures/items/fish_raw" },
        { "cooked_cod", "textures/items/fish_cooked" },
        { "salmon", "textures/items/fish_salmon_raw" },
        { "cooked_salmon", "textures/items/fish_salmon_cooked" },
        { "tropical_fish", "textures/items/fish_clownfish_raw" },
        { "pufferfish", "textures/items/fish_pufferfish_raw" },
        { "rabbit", "textures/items/rabbit_raw" },
        { "nautilus_shell", "textures/items/nautilus" },
        { "heart_of_the_sea", "textures/items/heartofthesea_closed" },
        { "recovery_compass", "textures/items/recovery_compass_item" },
        { "shield", "textures/entity/shield" },
        { "shulker_box", "textures/blocks/shulker_top_purple" },
    };
    for (auto const& rename : renames) {
        if (name == rename.id) add(std::string(rename.path));
    }

    // Wooden stairs, slabs, fences, gates and planks use the plank texture, and
    // dark oak kept its old "big oak" file names.
    struct Wood {
        std::string_view id;
        std::string_view planks;
    };
    constexpr Wood woods[] {
        { "oak", "planks_oak" },       { "spruce", "planks_spruce" }, { "birch", "planks_birch" },
        { "jungle", "planks_jungle" }, { "acacia", "planks_acacia" }, { "dark_oak", "planks_big_oak" },
        { "crimson", "crimson_planks" }, { "warped", "warped_planks" },
    };
    for (auto const& wood : woods) {
        if (!name.starts_with(wood.id)) continue;

        const std::string_view shape = std::string_view(name).substr(wood.id.size());
        if (shape != "_stairs" && shape != "_slab" && shape != "_fence" && shape != "_fence_gate" &&
            shape != "_planks") {
            continue;
        }
        add("textures/blocks/" + std::string(wood.planks));
        break;
    }
    if (name.starts_with("dark_oak_")) addBase(std::string(name.substr(9)) + "_big_oak");

    constexpr std::string_view colors[] { "white", "orange",  "magenta",    "light_blue", "yellow", "lime",
                                          "pink",  "gray",    "light_gray", "cyan",       "purple", "blue",
                                          "brown", "green",   "red",        "black" };
    struct Family {
        std::string_view suffix;
        std::string_view prefix;
    };
    constexpr Family families[] {
        { "_stained_glass_pane", "glass_pane_top_" }, { "_stained_glass", "glass_" },
        { "_concrete_powder", "concrete_powder_" },   { "_concrete", "concrete_" },
        { "_terracotta", "hardened_clay_stained_" },  { "_shulker_box", "shulker_top_" },
        { "_dye", "dye_powder_" },                    { "_carpet", "wool_colored_" },
        { "_wool", "wool_colored_" },
    };

    for (auto const& family : families) {
        if (!name.ends_with(family.suffix)) continue;

        const std::string colour = name.substr(0, name.size() - family.suffix.size());
        bool known = false;
        for (auto value : colors) known = known || value == colour;
        if (!known) break;

        // Bedrock kept the old name for this one colour.
        if (colour == "light_gray") add("textures/blocks/" + std::string(family.prefix) + "silver");
        add("textures/blocks/" + std::string(family.prefix) + colour);
        break;
    }
    if (name == "terracotta") add("textures/blocks/hardened_clay");

    // Spawn eggs live in their own folder under the old key spelling
    // (cow_spawn_egg -> spawn_eggs/spawn_egg_cow), so that path goes first: the
    // two generic candidates below it are guaranteed misses.
    constexpr std::string_view eggSuffix = "_spawn_egg";
    if (name.ends_with(eggSuffix) && name.size() > eggSuffix.size()) {
        const std::string mob = name.substr(0, name.size() - eggSuffix.size());
        add("textures/items/spawn_eggs/spawn_egg_" + mob);
    }

    addBase(name);
    // Swapping the two words knows golden_apple -> apple_golden and oak_planks ->
    // planks_oak, but only for a single split: cooked_beef works, while
    // light_gray_wool would turn into nonsense.
    const std::size_t split = name.find('_');
    if (split != std::string::npos && name.find('_', split + 1) == std::string::npos) {
        addBase(name.substr(split + 1) + "_" + name.substr(0, split));
    }

    // golden_sword -> gold_sword, wooden_axe -> wood_axe.
    if (name.starts_with("golden_")) addBase("gold_" + name.substr(7));
    if (name.starts_with("wooden_")) addBase("wood_" + name.substr(7));

    // Block items often borrow a face of the block model instead of a file
    // named after the id: furnace is furnace_front_off, chest is chest_front,
    // torch is torch_on, hopper is hopper_outside. Tried last, once every
    // direct name has missed.
    constexpr std::string_view faces[] { "_front_off", "_front",          "_front_on", "_front_horizontal",
                                         "_top",       "_top_normal",     "_side",     "_side1",
                                         "_outside",   "_base",           "_on",       "_other_side" };
    for (auto face : faces) add("textures/blocks/" + name + std::string(face));

    return paths;
}

// Bedrock names every dyed shulker box <colour>_shulker_box and paints its lid
// with the dye colour, so the panel can take the colour of the box itself.
d2d::Color shulkerColour(std::string name) {
    static constexpr struct {
        std::string_view name;
        std::uint32_t rgb;
    } colours[] {
        { "white", 0xF9FFFE },      { "orange", 0xF9801D }, { "magenta", 0xC74EBD }, { "light_blue", 0x3AB3DA },
        { "yellow", 0xFED83D },     { "lime", 0x80C71F },   { "pink", 0xF38BAA },    { "gray", 0x474F52 },
        { "light_gray", 0x9D9D97 }, { "cyan", 0x169C9C },   { "purple", 0x8932B8 },  { "blue", 0x3C44AA },
        { "brown", 0x835432 },      { "green", 0x5E7C16 },  { "red", 0xB02E26 },     { "black", 0x1D1D21 },
    };

    if (name.starts_with("minecraft:")) name.erase(0, 10);
    const std::size_t suffix = name.find("_shulker_box");
    if (suffix != std::string::npos) name.resize(suffix);

    for (auto const& colour : colours) {
        if (name != colour.name) continue;
        return d2d::Color(static_cast<float>((colour.rgb >> 16) & 0xFF) / 255.f,
                          static_cast<float>((colour.rgb >> 8) & 0xFF) / 255.f,
                          static_cast<float>(colour.rgb & 0xFF) / 255.f, 1.f);
    }

    // The undyed box is the purple one.
    return d2d::Color(0.54f, 0.20f, 0.72f, 1.f);
}

void drawDebugPanel(std::vector<std::wstring> const& lines) {
    if (lines.empty()) return;

    constexpr float size = 13.f;
    constexpr float lineHeight = 16.f;
    constexpr float pad = 5.f;

    D2DUtil dc;
    float width = 0.f;
    for (auto const& line : lines) {
        width = (std::max)(width, dc.getTextSize(line, Renderer::FontSelection::PrimaryRegular, size, false).x);
    }

    const d2d::Rect box { 8.f, 8.f, 8.f + width + pad * 2.f, 8.f + pad * 2.f + lineHeight * lines.size() };
    dc.fillRoundedRectangle(box, d2d::Color(0.f, 0.f, 0.f, 0.75f), 4.f);

    float y = box.top + pad;
    for (auto const& line : lines) {
        dc.drawText({ box.left + pad, y, box.right - pad, y + lineHeight }, line, d2d::Color(1.f, 1.f, 1.f, 1.f),
                    Renderer::FontSelection::PrimaryRegular, size, DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_NEAR, false);
        y += lineHeight;
    }
}

// Follows a single jump thunk if MSVC wrapped the virtual's target.
const unsigned char* resolveTagThunk(const unsigned char* code) {
    if (!code || IsBadReadPtr(code, 8)) return nullptr;
    if (code[0] == 0xE9) {
        int32_t rel = 0;
        std::memcpy(&rel, code + 1, sizeof(rel));
        const unsigned char* target = code + 5 + rel;
        if (!IsBadReadPtr(target, 8)) return target;
    }
    return code;
}

// CompoundTag::getId returns Tag::Type::Compound (0xA) and compiles to
// "mov al, 0Ah; ret" (or "mov eax, 0Ah; ret"). Finding that constant in the
// vtable gives the real getId slot for this game build, and by the Tag vtable
// order toString is the slot right before it. Slot numbers are not assumed:
// 1.26.65 does not match the client headers we have for 1.26.5x, where slot 5
// returned a size summary ("1 entries") instead of SNBT.
int findTagIdSlot(void* tag) {
    if (!tag || IsBadReadPtr(tag, sizeof(void*))) return -1;
    auto* vtable = *reinterpret_cast<void***>(tag);
    if (!vtable || IsBadReadPtr(vtable, 14 * sizeof(void*))) return -1;

    for (int slot = 2; slot < 12; ++slot) {
        const auto* code = resolveTagThunk(reinterpret_cast<const unsigned char*>(vtable[slot]));
        if (!code || IsBadReadPtr(code, 6)) continue;

        if (code[0] == 0xB0 && code[1] == 0x0A) return slot;                                            // mov al,0Ah
        if (code[0] == 0xB8 && code[1] == 0x0A && code[2] == 0 && code[3] == 0) return slot;             // mov eax,0Ah
    }
    return -1;
}

bool readStdString(char const* p, std::string& out) {
    if (IsBadReadPtr(p, 0x20)) return false;

    std::size_t size = 0;
    std::size_t capacity = 0;
    std::memcpy(&size, p + 0x10, sizeof(size));
    std::memcpy(&capacity, p + 0x18, sizeof(capacity));
    if (size == 0 || size > 64 || capacity < size) return false;

    // MSVC keeps strings of 15 characters or less inline: the characters start
    // at the object itself and +0x00 is not a pointer. Every NBT key ("Items",
    // "Name", "Count", "Slot") is that short, so reading +0x00 as a pointer
    // made the whole map walk fail on keys that were perfectly readable.
    char const* data = p;
    if (capacity > 15) std::memcpy(&data, p, sizeof(data));
    if (!data || IsBadReadPtr(data, size)) return false;

    for (std::size_t i = 0; i < size; ++i) {
        const char c = data[i];
        if (c < 0x20 || c > 0x7E) return false;
    }

    out.assign(data, size);
    return true;
}

// CompoundTag stores its children in an MSVC std::map at +0x8 (vtable first).
// Walk it without calling a single virtual: if a node key is the one we want,
// the object really is a compound tag and its vtable can be trusted afterwards.
bool compoundHasKey(void* tag, int mapOffset, std::string_view wanted) {
    if (!tag || IsBadReadPtr(tag, static_cast<std::size_t>(mapOffset) + 0x18)) return false;

    auto* base = reinterpret_cast<char*>(tag) + mapOffset;
    const std::size_t count = *reinterpret_cast<std::size_t*>(base + 0x08);
    if (count == 0 || count > 64) return false;

    auto* head = *reinterpret_cast<char**>(base);
    if (!head || IsBadReadPtr(head, 0x20)) return false;

    auto* node = *reinterpret_cast<char**>(head);
    for (std::size_t n = 0; n < 64; ++n) {
        if (!node || node == head || IsBadReadPtr(node, 0x40)) return false;

        std::string key;
        if (readStdString(node + 0x20, key) && key == wanted) return true;

        auto* right = *reinterpret_cast<char**>(node + 0x10);
        if (right && right != head) {
            auto* leftmost = *reinterpret_cast<char**>(right);
            node = (leftmost && leftmost != head) ? leftmost : right;
            continue;
        }

        auto* parent = *reinterpret_cast<char**>(node + 0x8);
        while (parent && parent != head && node == *reinterpret_cast<char**>(parent + 0x10)) {
            node = parent;
            parent = *reinterpret_cast<char**>(parent + 0x8);
        }
        node = parent;
    }

    return false;
}

bool callToStringRaw(void* tag, int slot, void* outBuffer) {
    __try {
        auto* vtable = *reinterpret_cast<void***>(tag);
        // MSVC returns std::string through a hidden pointer: RCX is the result
        // buffer and RDX is `this`, exactly matching this signature.
        auto toString = reinterpret_cast<void (*)(void*, void*)>(vtable[slot]);
        toString(outBuffer, tag);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::string callToString(void* tag, int slot) {
    std::string out;
    if (!callToStringRaw(tag, slot, &out)) return {};
    return out;
}

std::string hexOffset(int offset) { return std::format("{:02X}", offset); }

// Hex words of an object, so one run shows which slot holds a heap pointer and
// which holds a packed small value.
std::string describeWords(void const* object, std::size_t offset, int count) {
    auto const* bytes = static_cast<char const*>(object) + offset;
    if (IsBadReadPtr(bytes, static_cast<std::size_t>(count) * sizeof(std::uint64_t))) return "?";

    std::string out;
    for (int i = 0; i < count; ++i) {
        std::uint64_t word = 0;
        std::memcpy(&word, bytes + i * sizeof(word), sizeof(word));
        if (!out.empty()) out += ' ';
        out += std::format("{:016X}", word);
    }
    return out;
}

// Read-only summary of what sits at a candidate pointer. It does not assume the
// child map is at +0x08: it looks for an MSVC std::map in each 8-byte slot of the
// first 0x20 bytes and names the offset it found one at, so a moved member says
// where it moved to instead of printing "not a map" again.
std::string describeTagAt(void* tag) {
    if (!tag) return "null";
    if (IsBadReadPtr(tag, 0x28)) return "unreadable";

    std::string found;
    for (const int offset : {0x00, 0x08, 0x10, 0x18}) {
        auto* base = static_cast<char*>(tag) + offset;
        std::size_t size = 0;
        char* head = nullptr;
        std::memcpy(&head, base, sizeof(head));
        std::memcpy(&size, base + 0x08, sizeof(size));

        std::string entry;
        if (size == 0) {
            // An empty MSVC map has a sentinel whose left child points at itself
            // and whose _Isnil byte is set. Without both checks any object with a
            // non-null first word and a zero second word looks "empty".
            if (head && !IsBadReadPtr(head, 0x20)) {
                char* left = nullptr;
                unsigned char isNil = 0;
                std::memcpy(&left, head, sizeof(left));
                std::memcpy(&isNil, head + 0x19, sizeof(isNil));
                if (left == head && isNil != 0) entry = "empty map@" + hexOffset(offset);
            }
        } else if (size <= 64 && head && !IsBadReadPtr(head, 0x20)) {
            auto* node = *reinterpret_cast<char**>(head);
            if (node && node != head && !IsBadReadPtr(node, 0x40)) {
                std::string key;
                if (readStdString(node + 0x20, key) && !key.empty()) {
                    entry = "map@" + hexOffset(offset) + " '" + key + "' x" + std::to_string(size);
                }
            }
        }

        if (!entry.empty()) {
            if (!found.empty()) found += " | ";
            found += entry;
        }
    }

    return found.empty() ? "no map in first 0x20" : found;
}

// Why a structural read produced nothing. The next in-game test has to be able
// to tell these apart, otherwise the probe line is as opaque as it was before.
enum class ItemsFailure : int {
    None = 0,
    NoKey,
    NotAList,
    WrongElementType,
    EmptyList,
    Fault,
};

std::string describeItemsFailure(int failure, int detail) {
    switch (static_cast<ItemsFailure>(failure)) {
    case ItemsFailure::NoKey: return "no Items key";
    case ItemsFailure::NotAList: return "Items is not a list";
    case ItemsFailure::EmptyList: return "empty list";
    case ItemsFailure::Fault: return "fault while walking";
    case ItemsFailure::WrongElementType:
        return "element type " + std::to_string(detail) + ", expected Compound (10)";
    default: return "unknown";
    }
}

// One entry of a shulker's Items list, flattened to plain data so the reader can
// sit inside a __try block (MSVC cannot unwind a function that owns objects with
// destructors).
struct RawTagItem {
    void const* name = nullptr; // the std::string inside a StringTag
    int count = 1;
    int slot = 0;
};

// Walks CompoundTag::mTags -> "Items" -> ListTag -> each child CompoundTag and
// reads Name/Count/Slot. Every step is a plain read of the game's own
// std::map/std::vector layout using the ported NBT headers, so no virtual
// function is called and nothing can enter a foreign function. The map is
// validated by compoundHasKey() before this runs; the __try is only a backstop
// for a stale pointer deep in the tree.
bool readItemsRaw(void* tagPtr, int mapOffset, RawTagItem* out, int maxItems, int& outCount, int& failure,
                  int& detail) {
    outCount = 0;
    failure = static_cast<int>(ItemsFailure::NoKey);
    detail = 0;
    __try {
        auto const& tags =
            *reinterpret_cast<SDK::CompoundTag::TagMap const*>(static_cast<char const*>(tagPtr) + mapOffset);
        auto listIt = tags.find("Items");
        if (listIt == tags.end()) listIt = tags.find("items");
        if (listIt == tags.end()) return false;

        auto const* list = std::get_if<SDK::ListTag>(&listIt->second.mTagStorage);
        if (!list) {
            failure = static_cast<int>(ItemsFailure::NotAList);
            return false;
        }

        failure = static_cast<int>(ItemsFailure::EmptyList);
        // A list of anything other than compounds cannot hold item entries; the
        // element type is the field right after the vector, so this is free.
        if (list->listType() != SDK::Tag::Type::Compound) {
            failure = static_cast<int>(ItemsFailure::WrongElementType);
            detail = static_cast<int>(list->listType());
            return false;
        }

        int count = 0;
        for (auto const& child : *list) {
            if (count >= maxItems) break;

            auto const* compound = static_cast<SDK::CompoundTag const*>(child.get());
            if (!compound) continue;

            RawTagItem item {};
            item.slot = count;

            auto const& childTags = compound->tags();
            if (auto nameIt = childTags.find("Name"); nameIt != childTags.end()) {
                if (auto const* text = std::get_if<SDK::StringTag>(&nameIt->second.mTagStorage)) {
                    item.name = static_cast<std::string const*>(text);
                }
            }
            if (auto countIt = childTags.find("Count"); countIt != childTags.end()) {
                countIt->second.asInt(item.count);
            }
            if (auto slotIt = childTags.find("Slot"); slotIt != childTags.end()) {
                slotIt->second.asInt(item.slot);
            }

            out[count++] = item;
        }

        outCount = count;
        if (count > 0) failure = static_cast<int>(ItemsFailure::None);
        return count > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outCount = 0;
        failure = static_cast<int>(ItemsFailure::Fault);
        return false;
    }
}

struct TagRead {
    std::string text;
    std::string probe;
    int offset = -1;
    int idSlot = -1;
    int stringSlot = -1;
};

// The user data field is a unique_ptr<CompoundTag> at 0x10 in the headers we
// have, but 1.26.65 returns a coherent "1 entries" string from that object's
// slot 5, which is not SNBT, so the field may have moved. Try the neighbouring
// pointer slots and accept only an object that structurally holds an Items map.
TagRead readItemTag(SDK::ItemStackBase* stack) {
    TagRead result;
    if (!stack || IsBadReadPtr(stack, 0x28)) return result;

    auto* base = reinterpret_cast<char*>(stack);
    constexpr int offsets[] { 0x10, 0x18, 0x20 };

    for (const int offset : offsets) {
        if (IsBadReadPtr(base + offset, sizeof(void*))) continue;

        void* tag = *reinterpret_cast<void**>(base + offset);
        if (!result.probe.empty()) result.probe += " | ";
        result.probe += std::to_string(offset) + ": " + describeTagAt(tag);

        if (!tag || !compoundHasKey(tag, 0x08, "Items")) continue;

        const int idSlot = findTagIdSlot(tag);
        if (idSlot <= 1) continue;

        auto* vtable = *reinterpret_cast<void***>(tag);
        auto getId = reinterpret_cast<unsigned char (*)(void*)>(vtable[idSlot]);
        if (getId(tag) != 0x0A) continue;

        std::string text = callToString(tag, idSlot - 1);
        if (text.size() < 2 || text.front() != '{') continue;

        result.text = std::move(text);
        result.offset = offset;
        result.idSlot = idSlot;
        result.stringSlot = idSlot - 1;
        return result;
    }

    return result;
}

bool validSlotRecord(char* p) {
    if (IsBadReadPtr(p, slotRecordSize)) return false;

    auto& collection = *reinterpret_cast<std::string*>(p);
    const std::size_t size = collection.size();
    // Collection names are plain identifiers, but accept any printable text so
    // a screen with a decorated name does not reject the whole landmark.
    if (size > 40) return false;
    // Check the buffer for every non-empty string, not only heap ones: a garbage
    // record can have a small size with a bogus pointer, and copying it later
    // would fault.
    if (size > 0 && IsBadReadPtr(collection.data(), size)) return false;

    for (std::size_t i = 0; i < size; ++i) {
        const char c = collection[i];
        if (c < 0x20 || c > 0x7E) return false;
    }

    const int index = *reinterpret_cast<int*>(p + indexWithinSlot);
    return index >= -1 && index <= 255;
}
} // namespace

ShulkerPreview::ShulkerPreview()
    : Module("shulkerpreview", L"Shulker Preview", L"Shows the contents of the hovered shulker box.",
             Module::DEVELOPMENT) {
    instance = this;
    Eventing::get().listen<RenderLayerEvent, &ShulkerPreview::onRenderLayer>(this, 5, true);
    Eventing::get().listen<RenderOverlayEvent, &ShulkerPreview::onRenderOverlay>(this, 5, true);
    addSliderSetting("scale", L"Size", L"How large the preview panel is drawn.", panelScale, FloatValue(0.75f),
                     FloatValue(3.f), FloatValue(0.25f));
    addSliderSetting("offsetx", L"Offset X", L"Pixels right of the cursor. Negative moves it left.",
                     panelOffsetX, FloatValue(-400.f), FloatValue(400.f), FloatValue(1.f));
    addSliderSetting("offsety", L"Offset Y", L"Pixels below the cursor. Negative moves it up.",
                     panelOffsetY, FloatValue(-400.f), FloatValue(400.f), FloatValue(1.f));
    addSetting("counts", L"Show stack counts", L"Draw the item count in each occupied slot.", showCounts);
    addSetting("background", L"Background", L"Draw a plate behind the slots.", background);

    Setting::Condition backgroundCondition("background");
    backgroundCondition.hideWhenUnmet = false;

    addSliderSetting("bgOpacity", L"Background opacity", L"How solid the plate is.", bgOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.05f), backgroundCondition);
    addSetting("debug", L"Debug info",
               L"Draw the hover lookup stages on screen, for troubleshooting a missing preview.", showDebug);
}

ShulkerPreview::~ShulkerPreview() {
    if (instance == this) instance = nullptr;
}

void ShulkerPreview::onDisable() {
    lastController = nullptr;
    offsetController = nullptr;
    hoveredRecord = std::string::npos;
    cachedStack = nullptr;
    cachedContents.clear();
    cachedEmptyReason.clear();
    lastScreenName.clear();
    debugLines.clear();
    lastNbtLength = 0;
    lastNbt.clear();
    iconCache.clear();
    missingIcons.clear();
    debugAt = {};
}

std::size_t ShulkerPreview::findHoveredRecord(void* controller) {
    if (!controller) return std::string::npos;

    // Reading unverified game memory can fault; treat any exception as "no
    // hover" instead of taking the game down. The loop body holds no objects
    // with destructors so this compiles with SEH.
    __try {
    for (std::size_t offset = 0; offset + groupSpan < 0x2000; offset += 8) {
        auto* base = reinterpret_cast<char*>(controller) + offset;
        if (IsBadReadPtr(base, groupSpan)) break;

        // Three consecutive SlotData records, then the hover suppress fields,
        // a steady_clock time_point, a fourth SlotData and a bool.
        if (!validSlotRecord(base) || !validSlotRecord(base + 0x28) || !validSlotRecord(base + 0x50) ||
            !validSlotRecord(base + 0x90)) {
            continue;
        }

        const auto time = *reinterpret_cast<long long*>(base + 0x88);
        if (time != 0 && (time < 1'000'000'000LL || time > 4'000'000'000'000'000'000LL)) continue;

        const auto showHover = static_cast<unsigned char>(base[0x78]);
        const auto suppressed = static_cast<unsigned char>(base[0x79]);
        const auto skipNext = static_cast<unsigned char>(base[0x84]);
        const auto pointerMoved = static_cast<unsigned char>(base[0xB8]);
        if (showHover > 1 || suppressed > 1 || skipNext > 1 || pointerMoved > 1) continue;

        // An empty hovered record is not a real hover, and an all-zero region
        // would otherwise satisfy every check above. Requiring a player
        // collection makes the populated hover the only thing that matches.
        auto& hovered = *reinterpret_cast<std::string*>(base + hoveredWithinGroup);
        const std::size_t hoveredSize = hovered.size();
        if (hoveredSize == 0 || hoveredSize > 40) continue;
        if (IsBadReadPtr(hovered.data(), hoveredSize)) continue;

        // Compare as a view so no std::string is constructed from game memory.
        const std::string_view hoveredText(hovered.data(), hoveredSize);
        if (!containsNoCase(hoveredText, "hotbar") && !containsNoCase(hoveredText, "inventory")) {
            continue;
        }

        return offset + hoveredWithinGroup;
    }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return std::string::npos;
    }

    return std::string::npos;
}

SDK::ItemStackBase* ShulkerPreview::hoveredSlotStackSafe() {
    // Any fault while walking game memory must not take the game down.
    __try {
        return hoveredSlotStack();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

SDK::ItemStackBase* ShulkerPreview::hoveredSlotStack() {
    const bool debug = std::get<BoolValue>(showDebug);

    if (!lastController) {
        if (debug) debugLines.push_back(L"record: no controller");
        return nullptr;
    }

    // The landmark only matches while a slot is actually hovered, so a failed
    // scan has to be retried every frame instead of being cached.
    if (offsetController != lastController) {
        hoveredRecord = findHoveredRecord(lastController);
        offsetController = hoveredRecord == std::string::npos ? nullptr : lastController;
    }
    if (hoveredRecord == std::string::npos) {
        if (debug) debugLines.push_back(L"record: not found");
        return nullptr;
    }

    auto* record = reinterpret_cast<char*>(lastController) + hoveredRecord;
    if (IsBadReadPtr(record, slotRecordSize)) {
        hoveredRecord = std::string::npos;
        offsetController = nullptr;
        if (debug) debugLines.push_back(L"record: unreadable");
        return nullptr;
    }

    auto& collection = *reinterpret_cast<std::string*>(record);
    const std::size_t size = collection.size();
    if (size == 0 || size > 40) {
        if (debug) debugLines.push_back(L"record: bad collection");
        return nullptr;
    }
    if (IsBadReadPtr(collection.data(), size)) return nullptr;

    const int index = *reinterpret_cast<int*>(record + indexWithinSlot);
    if (index < 0) {
        if (debug) debugLines.push_back(L"record: no hovered index");
        return nullptr;
    }

    SDK::Player* player = SDK::ClientInstance::get()->getLocalPlayer();
    if (!player || !player->supplies || !player->supplies->inventory) return nullptr;

    const std::string name = lower(collection);
    int inventoryIndex = -1;
    if (name.find("hotbar") != std::string::npos) {
        inventoryIndex = index;
    } else if (name.find("inventory") != std::string::npos) {
        // The inventory_items collection numbers the 27 main slots 0-26; the
        // player inventory container holds them at 9-35 (0-8 are the hotbar).
        inventoryIndex = 9 + index;
    } else {
        if (debug) debugLines.push_back(L"slot: " + util::StrToWStr(name) + L" (unsupported collection)");
        return nullptr;
    }

    if (debug) {
        debugLines.push_back(L"slot: " + util::StrToWStr(name) + L"[" + std::to_wstring(index) + L"] -> " +
                             std::to_wstring(inventoryIndex));
    }

    if (inventoryIndex < 0 || inventoryIndex >= 36) return nullptr;

    SDK::ItemStack* stack = player->supplies->inventory->getItem(inventoryIndex);

    if (debug) {
        SDK::Item* item = hasItem(stack) ? stack->getItem() : nullptr;
        debugLines.push_back(item ? L"item: " + util::StrToWStr(lower(item->id.getString())) : L"item: empty");
    }

    return hasItem(stack) ? stack : nullptr;
}

bool ShulkerPreview::isShulker(SDK::ItemStackBase* stack) const {
    if (!hasItem(stack)) return false;

    // Bedrock names every shulker box <colour>_shulker_box (and the plain one
    // shulker_box), so the suffix identifies them all. The short id is the
    // field other modules already read successfully; namespacedId is only a
    // fallback in case the id string is not populated yet.
    if (SDK::Item* item = stack->getItem()) {
        const std::string id = lower(item->id.getString());
        if (!id.empty()) return endsWith(id, "shulker_box");
        return endsWith(lower(item->namespacedId.getString()), "shulker_box");
    }
    return false;
}

// Reads the Items list out of mUserData with the ported NBT headers: the map and
// the list are ordinary std::map/std::vector objects in game memory, so this is
// pure data access. An empty result means "not found here", never a crash.
bool ShulkerPreview::readContentsStructurally(SDK::ItemStackBase* stack, std::vector<ContentItem>& items,
                                              int& usedOffset, std::string& probe) {
    usedOffset = -1;
    if (!stack || IsBadReadPtr(stack, 0x28)) return false;

    auto* base = reinterpret_cast<char*>(stack);
    constexpr int offsets[] {0x10, 0x18, 0x20};

    for (const int offset : offsets) {
        if (IsBadReadPtr(base + offset, sizeof(void*))) continue;

        void* tag = *reinterpret_cast<void**>(base + offset);
        std::string const shape = describeTagAt(tag);
        if (!probe.empty()) probe += " | ";
        probe += std::to_string(offset) + ": " + shape;

        // compoundHasKey is the validation that the pointer really is a map, so it
        // has to run before std::map::find touches anything. Either key spelling
        // is accepted here, matching the text path below.
        // The child map is at +0x08 in the 1.26.60 headers, but this client is
        // 1.26.65; if it moved, every slot is tried and the one that really holds
        // an Items map is used. compoundHasKey validates each candidate first, so
        // an offset that is not a map is never handed to std::map.
        int mapOffset = -1;
        for (const int candidate : {0x08, 0x10, 0x00, 0x18}) {
            if (compoundHasKey(tag, candidate, "Items") || compoundHasKey(tag, candidate, "items")) {
                mapOffset = candidate;
                break;
            }
        }
        if (mapOffset < 0) {
            probe += shape.find("no map") != std::string::npos ? " [no map at 00/08/10/18]" : " [map without Items]";
            continue;
        }

        std::array<RawTagItem, slotCount> raw {};
        int count = 0;
        int failure = 0;
        int detail = 0;
        if (!readItemsRaw(tag, mapOffset, raw.data(), slotCount, count, failure, detail)) {
            probe += " [map@" + hexOffset(mapOffset) + ": ";
            probe += describeItemsFailure(failure, detail);
            probe += "]";
            continue;
        }
        probe += " [map@" + hexOffset(mapOffset) + "]";

        std::vector<ContentItem> parsed;
        parsed.reserve(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) {
            ContentItem entry;
            if (raw[i].name) readStdString(static_cast<char const*>(raw[i].name), entry.name);
            if (entry.name.empty()) continue;

            entry.count = raw[i].count > 0 ? raw[i].count : 1;
            entry.slot = raw[i].slot;
            if (entry.slot < 0 || entry.slot >= slotCount) entry.slot = static_cast<int>(parsed.size());
            parsed.push_back(std::move(entry));
        }

        if (!parsed.empty()) {
            items = std::move(parsed);
            usedOffset = offset;
            return true;
        }
    }

    return false;
}

std::vector<ShulkerPreview::ContentItem> ShulkerPreview::readContents(SDK::ItemStackBase* stack,
                                                                      std::wstring& emptyReason) {
    std::vector<ContentItem> items;
    emptyReason = L"no tag";
    lastNbtLength = 0;
    lastNbt.clear();

    if (!hasItem(stack)) return items;

    // 1. Structural read through the ported NBT headers. No virtual call is made,
    // so the worst case is "found nothing" and the text path below still runs.
    int structuralOffset = -1;
    std::string structuralProbe;
    if (readContentsStructurally(stack, items, structuralOffset, structuralProbe)) {
        lastTagProbe = structuralProbe;
        lastTagOffset = structuralOffset;
        lastTagIdSlot = -1;
        lastTagStringSlot = -1;
        // The text field is not used on this path; say so instead of leaving the
        // overlay reporting "nbt: 0 bytes" for a successful read.
        lastNbt = "(structural read: " + std::to_string(items.size()) + " items)";
        lastNbtLength = lastNbt.size();
        emptyReason.clear();
        return items;
    }

    // 2. Fall back to the SNBT text read, which is the only path that can report
    // what the item actually holds when the map walk finds nothing.
    const TagRead tag = readItemTag(stack);
    lastTagIdSlot = tag.idSlot;
    lastTagStringSlot = tag.stringSlot;
    lastTagOffset = tag.offset;
    lastTagProbe = structuralProbe.empty() ? tag.probe : structuralProbe;
    const std::string& nbt = tag.text;
    lastNbtLength = nbt.size();
    lastNbt = nbt;
    if (nbt.empty()) return items;
    if (nbt.size() > 256 * 1024) {
        emptyReason = L"NBT too large";
        return items;
    }

    emptyReason = L"no Items";
    std::string_view list = findList(nbt, "Items");
    if (list.empty()) list = findList(nbt, "items");
    if (list.empty()) return items;

    emptyReason = L"0 items";
    const std::size_t listEnd = matchingBracket(list, 0);
    if (listEnd == std::string_view::npos) return items;

    const std::string_view inner = list.substr(1, listEnd - 1);
    std::size_t i = 0;
    while (i < inner.size()) {
        while (i < inner.size() && (isSpace(inner[i]) || inner[i] == ',')) ++i;
        if (i >= inner.size()) break;
        if (inner[i] != '{') {
            ++i;
            continue;
        }

        const std::size_t close = matchingBracket(inner, i);
        if (close == std::string_view::npos) break;
        const std::string_view compound = inner.substr(i + 1, close - i - 1);

        ContentItem entry;
        entry.name = readStringValue(valueForKey(compound, "Name"));
        if (entry.name.empty()) entry.name = readStringValue(valueForKey(compound, "name"));
        entry.count = readIntValue(valueForKey(compound, "Count"), 1);
        if (entry.count == 1) {
            const int alternate = readIntValue(valueForKey(compound, "count"), 1);
            if (alternate != 1) entry.count = alternate;
        }
        entry.slot = readIntValue(valueForKey(compound, "Slot"), static_cast<int>(items.size()));
        if (entry.slot < 0 || entry.slot >= slotCount) entry.slot = static_cast<int>(items.size());
        if (!entry.name.empty() && entry.count > 0) items.push_back(std::move(entry));

        i = close + 1;
    }

    if (!items.empty()) emptyReason.clear();
    return items;
}

// Resolves the texture for an item id and remembers the path that worked. A
// miss is retried after a few seconds so a texture that loads late still
// appears, and it is reported once so the debug panel can name it.
bool ShulkerPreview::iconTexture(SDK::MinecraftUIRenderContext& ctx, std::string const& name,
                                 SDK::TexturePtr& out) {
    const auto now = std::chrono::steady_clock::now();
    IconEntry& entry = iconCache[name];

    if (!entry.path.empty()) {
        ctx.getTexture(&out, SDK::ResourceLocation(entry.path, 0), false);
        if (out.textureData) return true;

        // The texture was unloaded (resource pack reload); look again soon.
        entry.path.clear();
        entry.failedAt = now;
        return false;
    }

    const bool tried = entry.failedAt != std::chrono::steady_clock::time_point {};
    if (tried && now - entry.failedAt < std::chrono::seconds(5)) return false;

    for (auto const& path : iconCandidates(name)) {
        ctx.getTexture(&out, SDK::ResourceLocation(path, 0), false);
        if (!out.textureData) continue;

        entry.path = path;
        entry.failedAt = {};
        return true;
    }

    entry.failedAt = now;
    missingIcons.push_back(name);
    return false;
}

// Drawn through the game's UI renderer because only that path can draw item
// icons. Coordinates are pixels, like the D2D overlay and ClientInstance's
// cursor: MCDrawUtil converts them to the game's GUI units internally.
void ShulkerPreview::drawPreview(SDK::MinecraftUIRenderContext& ctx, std::vector<ContentItem> const& items,
                                 float panelX, float panelY) {
    MCDrawUtil dc { &ctx, Latite::get().getFont() };
    dc.setImmediate(false);

    // Draw on a clean transform. The container screen leaves its own matrix on
    // the stack, and the panel must not inherit that translate or scale.
    auto& matrixStack = dc.scn->matrix->matrixStack;
    matrixStack.push(glm::mat4 { 1.f });

    const float scale = std::clamp(static_cast<float>(std::get<FloatValue>(panelScale)), 0.5f, 3.f);
    const float cell = slotSize * scale;
    const float stride = slotStride * scale;
    const float pad = panelPad * scale;
    const float width = panelWidth * scale;
    const float height = panelHeight * scale;
    const float radius = 5.f * scale;

    const d2d::Rect panel { panelX, panelY, panelX + width, panelY + height };

    // The plate takes the shulker's own colour, so a white box gets a white
    // frame. Text and slot wells flip to dark on a light plate so they stay
    // readable on a white or yellow one.
    d2d::Color tint = shulkerColour(panelColour);
    // Pick the ink by contrast rather than by eye: relative luminance (sRGB
    // gamma), where white only wins above the crossover of the two ratios.
    const auto linear = [](float c) {
        return c <= 0.03928f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
    };
    const float luminance = 0.2126f * linear(tint.r) + 0.7152f * linear(tint.g) + 0.0722f * linear(tint.b);
    const bool lightPlate = luminance > 0.179f;
    const d2d::Color textColour =
        lightPlate ? d2d::Color(0.08f, 0.08f, 0.10f, 1.f) : d2d::Color(1.f, 1.f, 1.f, 1.f);
    const d2d::Color wellFill = lightPlate ? d2d::Color(0.f, 0.f, 0.f, 0.10f) : d2d::Color(1.f, 1.f, 1.f, 0.05f);
    const d2d::Color wellBorder =
        lightPlate ? d2d::Color(0.f, 0.f, 0.f, 0.18f) : d2d::Color(1.f, 1.f, 1.f, 0.10f);
    const d2d::Color shadowColour =
        lightPlate ? d2d::Color(1.f, 1.f, 1.f, 0.55f) : d2d::Color(0.f, 0.f, 0.f, 0.85f);
    d2d::Color emptyColour = textColour;
    emptyColour.a *= 0.75f;

    if (std::get<BoolValue>(background)) {
        d2d::Color fill = tint;
        fill.a = std::clamp(static_cast<float>(std::get<FloatValue>(bgOpacity)), 0.f, 1.f);
        dc.fillRoundedRectangle(panel, fill, radius);
    }
    // Built from channels so the alpha stays at 1 on a light plate and a bright
    // dye cannot push a channel past 1.0 on a dark one.
    const d2d::Color border =
        lightPlate ? d2d::Color(tint.r * 0.55f, tint.g * 0.55f, tint.b * 0.55f, 1.f)
                   : d2d::Color(std::min(tint.r + 0.28f, 1.f), std::min(tint.g + 0.28f, 1.f),
                                std::min(tint.b + 0.28f, 1.f), 1.f);
    dc.drawRoundedRectangle(panel, border, radius, 1.f);

    for (int slot = 0; slot < slotCount; ++slot) {
        const float x = panelX + pad + static_cast<float>(slot % columns) * stride;
        const float y = panelY + pad + static_cast<float>(slot / columns) * stride;
        const d2d::Rect well { x, y, x + cell, y + cell };
        dc.fillRoundedRectangle(well, wellFill, 3.f * scale);
        dc.drawRoundedRectangle(well, wellBorder, 3.f * scale, 1.f);
    }

    // The plate and well calls above already submitted their meshes; the icons
    // below are images, so they land on top of the wells rather than under.
    const bool drawCounts = std::get<BoolValue>(showCounts);
    const float inset = 2.f * scale;

    for (auto const& item : items) {
        const float x = panelX + pad + static_cast<float>(item.slot % columns) * stride;
        const float y = panelY + pad + static_cast<float>(item.slot / columns) * stride;

        SDK::TexturePtr texture {};
        const bool hasIcon = !item.name.empty() && iconTexture(ctx, item.name, texture) && texture.textureData;
        if (hasIcon) {
            dc.drawImage(texture, { x + inset, y + inset }, { cell - inset * 2.f, cell - inset * 2.f },
                         d2d::Colors::WHITE);
        } else {
            // No texture for this id: keep the slot readable with the short
            // name instead of leaving it blank.
            const std::string shortName = shortItemName(item.name);
            const std::wstring label(shortName.begin(), shortName.end());
            if (!label.empty()) {
                dc.drawText({ x, y, x + cell, y + cell }, label, textColour,
                            Renderer::FontSelection::PrimaryRegular, 8.f * scale, DWRITE_TEXT_ALIGNMENT_CENTER,
                            DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            }
        }

        if (drawCounts && item.count > 1) {
            const std::wstring text = std::to_wstring(item.count);
            const d2d::Rect countRect { x, y + cell * 0.45f, x + cell - scale, y + cell - scale };
            // Shadow first, so the count stays readable over bright icons.
            dc.drawText({ countRect.left + 1.f, countRect.top + 1.f, countRect.right + 1.f, countRect.bottom + 1.f },
                        text, shadowColour, Renderer::FontSelection::PrimaryRegular, 9.f * scale,
                        DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_FAR, false);
            dc.drawText(countRect, text, textColour, Renderer::FontSelection::PrimaryRegular, 9.f * scale,
                        DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_FAR, false);
        }
    }

    if (items.empty()) {
        dc.drawText({ panelX + pad, panelY + pad, panelX + width - pad, panelY + height - pad },
                    L"Empty (" + cachedEmptyReason + L")", emptyColour,
                    Renderer::FontSelection::PrimaryRegular, 9.f * scale, DWRITE_TEXT_ALIGNMENT_CENTER,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    }

    dc.flush();
    matrixStack.pop();
}

void ShulkerPreview::onRenderLayer(Event& evGeneric) {
    auto& ev = reinterpret_cast<RenderLayerEvent&>(evGeneric);
    SDK::ScreenView* view = ev.getScreenView();
    if (!view || !view->visualTree || !view->visualTree->rootControl) return;

    // Every UI layer renders through its own ScreenView, so keep the controller
    // of a screen that actually owns item slots only; otherwise this ends up
    // pointing at whatever rendered last (HUD, chat, toasts).
    const std::string& screenName = view->visualTree->rootControl->name;
    if (!isContainerScreenName(screenName)) return;

    lastController = view->screenController;
    lastScreenName = screenName;
    if (!isEnabled()) return;

    SDK::MinecraftUIRenderContext* renderCtx = ev.getUIRenderContext();
    if (!renderCtx) return;
    // MCDrawUtil draws through these; a screen that has not set them up yet
    // would otherwise be a null dereference on hover.
    SDK::ScreenContext* screenContext = renderCtx->screenContext;
    if (!screenContext || !screenContext->tess || !screenContext->matrix) return;

    // The panel is drawn here rather than in the D2D overlay because only the
    // game's UI renderer can draw item icons. setupAndRender dispatches after
    // the screen has drawn, so the panel lands on top of the container.
    const bool debug = std::get<BoolValue>(showDebug);
    debugLines.clear();
    missingIcons.clear();
    debugAt = std::chrono::steady_clock::now();
    if (debug) {
        debugLines.push_back(L"screen: " + util::StrToWStr(lastScreenName));
        debugLines.push_back(L"controller: live");
    }

    SDK::ItemStackBase* stack = hoveredSlotStackSafe();
    if (!hasItem(stack) || !isShulker(stack)) {
        if (debug) {
            if (hasItem(stack)) debugLines.push_back(L"not a shulker box");
            else debugLines.push_back(L"slot: no item under the cursor");
        }
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    if (stack != cachedStack || now - cachedAt > std::chrono::milliseconds(200)) {
        cachedAt = now;
        cachedStack = stack;
        cachedContents = readContents(stack, cachedEmptyReason);

        panelColour.clear();
        if (SDK::Item* item = stack->getItem()) {
            panelColour = lower(item->id.getString());
            if (panelColour.empty()) panelColour = lower(item->namespacedId.getString());
        }
    }

    if (debug) {
        debugLines.push_back(L"nbt: " + std::to_wstring(lastNbtLength) + L" bytes, " +
                             std::to_wstring(cachedContents.size()) + L" items");
        std::string raw = lastNbt;
        for (char& c : raw) {
            if (c < 0x20 || c > 0x7E) c = '?';
        }
        if (raw.size() > 110) raw.resize(110);
        if (!raw.empty()) debugLines.push_back(L"nbt raw: " + util::StrToWStr(raw));
        debugLines.push_back(L"tag: offset " + std::to_wstring(lastTagOffset) + L", id slot " +
                             std::to_wstring(lastTagIdSlot) + L", string slot " +
                             std::to_wstring(lastTagStringSlot));
        if (lastTagOffset < 0 && !lastTagProbe.empty()) {
            debugLines.push_back(L"tag probe: " + util::StrToWStr(lastTagProbe));
        }
        if (stack) {
            debugLines.push_back(L"obj +00: " + util::StrToWStr(describeWords(stack, 0x00, 6)));
            debugLines.push_back(L"obj +30: " + util::StrToWStr(describeWords(stack, 0x30, 6)));
        }
        if (cachedContents.empty()) debugLines.push_back(L"reason: " + cachedEmptyReason);
    }

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client) return;
    SDK::GuiData* guiData = client->getGuiData();
    if (!guiData) return;

    const Vec2 mouse = client->cursorPos;
    const Vec2 screen = guiData->screenSize;
    if (screen.x <= 1.f || screen.y <= 1.f) return;

    const float scale = std::clamp(static_cast<float>(std::get<FloatValue>(panelScale)), 0.5f, 3.f);
    const float width = panelWidth * scale;
    const float height = panelHeight * scale;

    // The offset lines the panel up with the tooltip, so it is honoured as given.
    // Clamping near an edge can slide it back under the pointer, which is exactly
    // what the offset is meant to avoid, so then it goes to the mirrored position
    // on the other side of the cursor.
    const float offsetX = static_cast<float>(std::get<FloatValue>(panelOffsetX));
    const float offsetY = static_cast<float>(std::get<FloatValue>(panelOffsetY));
    const auto place = [](float wanted, float size, float cursor, float limit) {
        const float maxPos = (std::max)(4.f, limit - size - 4.f);
        float pos = std::clamp(wanted, 4.f, maxPos);
        if (pos != wanted && cursor >= pos && cursor <= pos + size) {
            pos = std::clamp(2.f * cursor - wanted - size, 4.f, maxPos);
        }
        return pos;
    };
    const float panelX = place(mouse.x + offsetX, width, mouse.x, screen.x);
    const float panelY = place(mouse.y + offsetY, height, mouse.y, screen.y);

    // The container's own clipping rectangle must not cut the panel off, and
    // whatever it left set has to be restored for the layers after it.
    renderCtx->saveCurrentClippingRectangle();
    renderCtx->setFullClippingRectangle();
    drawPreview(*renderCtx, cachedContents, panelX, panelY);
    renderCtx->restoreSavedClippingRectangle();

    if (debug && !missingIcons.empty()) {
        // Names the ids whose texture could not be found, so a report says which
        // path to add instead of only "some icons are blank".
        std::string list;
        std::vector<std::string> seen;
        for (auto const& id : missingIcons) {
            std::string shortId = id;
            if (shortId.starts_with("minecraft:")) shortId.erase(0, 10);
            if (std::find(seen.begin(), seen.end(), shortId) != seen.end()) continue;
            seen.push_back(shortId);

            if (!list.empty()) list += ", ";
            list += shortId;
            if (list.size() > 80) break;
        }
        debugLines.push_back(L"icons missing: " + util::StrToWStr(list));
    }
}

void ShulkerPreview::onRenderOverlay(Event& evGeneric) {
    (void)evGeneric;

    // The panel itself lives in the container's render layer; only the
    // troubleshooting text stays here, on top of the finished frame.
    if (!isEnabled() || !std::get<BoolValue>(showDebug)) return;
    if (debugLines.empty()) return;
    if (std::chrono::steady_clock::now() - debugAt > std::chrono::milliseconds(250)) return;

    drawDebugPanel(debugLines);
}
