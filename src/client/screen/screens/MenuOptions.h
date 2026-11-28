#pragma once

#include "client/feature/setting/SettingGroup.h"

#include <memory>
#include <string>

// Every appearance knob for the ClickGUI. These are regular settings (they
// persist with the config and are edited from Config -> Menu), grouped into the
// sub-pages the sidebar shows under Menu.
struct MenuOptions {
    // Brand
    ValueType brandVisible = BoolValue(true);
    ValueType brandIcon = BoolValue(true);
    ValueType brandCustomFont = BoolValue(true);
    ValueType brandScale = FloatValue(1.f);
    ValueType brandLetterSpacing = FloatValue(4.f);
    ValueType brandIconGap = FloatValue(11.f);
    ValueType brandOffsetX = FloatValue(0.f);
    ValueType brandOffsetY = FloatValue(0.f);
    ValueType brandTextAlpha = FloatValue(0.94f);

    // Plate
    ValueType plateVisible = BoolValue(true);
    ValueType plateColor = ColorValue(0.02f, 0.02f, 0.04f, 0.64f);
    ValueType plateWidthScale = FloatValue(1.f);
    ValueType plateHeightScale = FloatValue(1.f);
    ValueType plateRadius = FloatValue(10.f);
    ValueType plateFeather = FloatValue(3.f);

    // Colours
    // Defaults mirror the Slate palette, so adding these settings does not
    // change how the menu looks until they are edited.
    ValueType colorPanel = ColorValue(0x14 / 255.f, 0x15 / 255.f, 0x18 / 255.f, 0xF2 / 255.f);
    ValueType colorSidebar = ColorValue(0x0E / 255.f, 0x0F / 255.f, 0x12 / 255.f, 0xD8 / 255.f);
    ValueType colorCard = ColorValue(0x22 / 255.f, 0x24 / 255.f, 0x29 / 255.f, 0xE0 / 255.f);
    ValueType colorOutline = ColorValue(1.f, 1.f, 1.f, 0x14 / 255.f);
    ValueType colorText = ColorValue(0xEC / 255.f, 0xEF / 255.f, 0xF4 / 255.f, 1.f);
    ValueType colorMuted = ColorValue(0xEC / 255.f, 0xEF / 255.f, 0xF4 / 255.f, 1.f);

    // Shapes
    ValueType shapePanelRadius = FloatValue(16.f);
    ValueType shapeCardRadius = FloatValue(10.f);
    ValueType shapeControlRadius = FloatValue(6.f);

    // Typography
    ValueType typeScale = FloatValue(1.f);
    ValueType typeUppercase = BoolValue(false);
    ValueType typeDescriptions = BoolValue(true);

    // Motion
    ValueType motionSpeed = FloatValue(1.f);
    ValueType motionPanel = BoolValue(true);

    // Layout
    ValueType layoutSidebarWidth = FloatValue(100.f);
    ValueType layoutDensity = FloatValue(1.f);

    std::shared_ptr<SettingGroup> brand;
    std::shared_ptr<SettingGroup> plate;
    std::shared_ptr<SettingGroup> colours;
    std::shared_ptr<SettingGroup> shapes;
    std::shared_ptr<SettingGroup> typography;
    std::shared_ptr<SettingGroup> motionGroup;
    std::shared_ptr<SettingGroup> layout;

    MenuOptions();

    [[nodiscard]] SettingGroup* groupByName(std::string const& name) {
        for (auto* grp : { brand.get(), plate.get(), colours.get(), shapes.get(), typography.get(), motionGroup.get(),
                           layout.get() }) {
            if (grp && grp->name() == name) return grp;
        }
        return nullptr;
    }

    [[nodiscard]] std::vector<std::shared_ptr<SettingGroup>> allGroups() {
        return { brand, plate, colours, shapes, typography, motionGroup, layout };
    }
};
