#include "pch.h"
#include "MenuOptions.h"

namespace {
    void addBool(SettingGroup& group, std::string const& name, std::wstring const& label, std::wstring const& desc,
                 ValueType& value) {
        auto set = std::make_shared<Setting>(name, label, desc);
        set->value = &value;
        set->defaultValue = value;
        group.addSetting(set);
    }

    void addFloat(SettingGroup& group, std::string const& name, std::wstring const& label, std::wstring const& desc,
                  ValueType& value, float min, float max, float step) {
        auto set = std::make_shared<Setting>(name, label, desc);
        set->value = &value;
        set->min = FloatValue(min);
        set->max = FloatValue(max);
        set->interval = FloatValue(step);
        set->defaultValue = value;
        group.addSetting(set);
    }

    void addColor(SettingGroup& group, std::string const& name, std::wstring const& label, std::wstring const& desc,
                  ValueType& value) {
        auto set = std::make_shared<Setting>(name, label, desc);
        set->value = &value;
        set->defaultValue = value;
        group.addSetting(set);
    }
}

MenuOptions::MenuOptions() {
    brand = std::make_shared<SettingGroup>("Menu Brand");
    addBool(*brand, "menuBrandVisible", L"Show brand", L"Draw the icon and wordmark above the menu.", brandVisible);
    addBool(*brand, "menuBrandIcon", L"Show brand icon", L"Draw the portrait mark below the wordmark.", brandIcon);
    addBool(*brand, "menuBrandCustomFont", L"Use brand font",
            L"Use the font from Assets/fonts. Turn off to use the normal UI font.", brandCustomFont);
    addFloat(*brand, "menuBrandScale", L"Brand scale", L"Scales the wordmark, icon and gap together.", brandScale, 0.2f,
             4.f, 0.01f);
    addFloat(*brand, "menuBrandLetterSpacing", L"Letter spacing", L"Space between letters, in reference pixels.",
             brandLetterSpacing, -3.f, 40.f, 0.1f);
    addFloat(*brand, "menuBrandIconGap", L"Icon gap", L"Space between the icon and the wordmark.", brandIconGap, 0.f,
             80.f, 0.1f);
    addFloat(*brand, "menuBrandOffsetX", L"Brand offset X", L"Moves the brand horizontally.", brandOffsetX, -600.f,
             600.f, 0.1f);
    addFloat(*brand, "menuBrandOffsetY", L"Brand offset Y", L"Moves the brand vertically.", brandOffsetY, -400.f, 400.f,
             0.1f);
    addFloat(*brand, "menuBrandTextAlpha", L"Brand text opacity", L"Opacity of the wordmark.", brandTextAlpha, 0.f, 1.f,
             0.01f);

    plate = std::make_shared<SettingGroup>("Menu Plate");
    addBool(*plate, "menuPlateVisible", L"Show plate", L"Draw the dark plate behind the brand.", plateVisible);
    addColor(*plate, "menuPlateColor", L"Plate colour", L"Fill colour of the plate. The alpha controls opacity.",
             plateColor);
    addFloat(*plate, "menuPlateWidth", L"Plate width", L"Extra width around the brand.", plateWidthScale, 0.f, 3.f,
             0.01f);
    addFloat(*plate, "menuPlateHeight", L"Plate height", L"Extra height around the brand.", plateHeightScale, 0.f, 3.f,
             0.01f);
    addFloat(*plate, "menuPlateRadius", L"Plate corner radius", L"0 gives square corners.", plateRadius, 0.f, 40.f,
             0.1f);
    addFloat(*plate, "menuPlateFeather", L"Plate edge fade", L"How far the plate edge fades out.", plateFeather, 0.f,
             12.f, 0.1f);

    colours = std::make_shared<SettingGroup>("Menu Colours");
    addColor(*colours, "menuColorPanel", L"Panel", L"Background of the main menu panel.", colorPanel);
    addColor(*colours, "menuColorSidebar", L"Sidebar", L"Background of the sidebar.", colorSidebar);
    addColor(*colours, "menuColorCard", L"Card", L"Background of cards, tiles and fields.", colorCard);
    addColor(*colours, "menuColorOutline", L"Outline", L"Hairlines and borders.", colorOutline);
    addColor(*colours, "menuColorText", L"Text", L"Primary text colour.", colorText);
    addColor(*colours, "menuColorMuted", L"Muted text", L"Secondary text colour.", colorMuted);

    shapes = std::make_shared<SettingGroup>("Menu Shapes");
    addFloat(*shapes, "menuPanelRadius", L"Panel radius", L"Corner radius of the menu panel.", shapePanelRadius, 0.f,
             40.f, 0.1f);
    addFloat(*shapes, "menuCardRadius", L"Card radius", L"Corner radius of cards and tiles.", shapeCardRadius, 0.f, 40.f,
             0.1f);
    addFloat(*shapes, "menuControlRadius", L"Control radius", L"Corner radius of buttons and fields.",
             shapeControlRadius, 0.f, 20.f, 0.1f);

    typography = std::make_shared<SettingGroup>("Menu Typography");
    addFloat(*typography, "menuTypeScale", L"Text scale", L"Scales all text inside the menu.", typeScale, 0.8f, 1.3f,
             0.01f);
    addBool(*typography, "menuTypeUppercase", L"Uppercase titles",
            L"Draw sidebar and group titles in capitals.", typeUppercase);
    addBool(*typography, "menuTypeDescriptions", L"Show descriptions",
            L"Show a setting's description under it while hovered.", typeDescriptions);

    motionGroup = std::make_shared<SettingGroup>("Menu Motion");
    addFloat(*motionGroup, "menuMotionSpeed", L"Motion speed", L"Multiplier for every menu animation.", motionSpeed,
             0.f, 3.f, 0.01f);
    addBool(*motionGroup, "menuMotionPanel", L"Animate opening", L"Scale the panel in when it opens.", motionPanel);

    layout = std::make_shared<SettingGroup>("Menu Layout");
    addFloat(*layout, "menuSidebarWidth", L"Sidebar width", L"Sidebar width as a percentage of the default.",
             layoutSidebarWidth, 50.f, 150.f, 1.f);
    addFloat(*layout, "menuDensity", L"Density", L"Height multiplier for tiles and sidebar rows.", layoutDensity, 0.7f,
             1.4f, 0.01f);
}
