#pragma once
#include "util/DrawContext.h"
#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>

namespace hudtext {
struct Variable {
    std::wstring_view name;
    std::wstring value;
};

// Replaces every {name} token with its variable. Unknown tokens are left
// untouched so a typo is visible instead of silently deleting text. Double
// braces produce a literal brace.
inline std::wstring format(std::wstring_view pattern, std::initializer_list<Variable> variables) {
    std::wstring result;
    result.reserve(pattern.size() + 16);

    for (std::size_t i = 0; i < pattern.size();) {
        const wchar_t ch = pattern[i];

        if (ch == L'{') {
            if (i + 1 < pattern.size() && pattern[i + 1] == L'{') {
                result += L'{';
                i += 2;
                continue;
            }

            const auto close = pattern.find(L'}', i + 1);
            if (close == std::wstring_view::npos) {
                result.append(pattern.substr(i));
                break;
            }

            const auto name = pattern.substr(i + 1, close - i - 1);
            bool replaced = false;
            for (auto const& variable : variables) {
                if (variable.name == name) {
                    result += variable.value;
                    replaced = true;
                    break;
                }
            }
            if (!replaced) result.append(pattern.substr(i, close - i + 1));
            i = close + 1;
            continue;
        }

        if (ch == L'}' && i + 1 < pattern.size() && pattern[i + 1] == L'}') {
            result += L'}';
            i += 2;
            continue;
        }

        result += ch;
        ++i;
    }

    return result;
}

struct IconSplit {
    bool hasIcon = false;
    std::wstring before;
    std::wstring after;
};

// Splits a format around an unescaped {icon} token. The token is kept out of
// both halves so the caller can draw the real item icon at that position.
inline IconSplit splitIcon(std::wstring_view pattern) {
    for (std::size_t i = 0; i < pattern.size();) {
        if (pattern[i] != L'{') {
            ++i;
            continue;
        }

        if (i + 1 < pattern.size() && pattern[i + 1] == L'{') {
            i += 2;
            continue;
        }

        const auto close = pattern.find(L'}', i + 1);
        if (close == std::wstring_view::npos) break;

        if (pattern.substr(i + 1, close - i - 1) == L"icon") {
            return { true, std::wstring(pattern.substr(0, i)), std::wstring(pattern.substr(close + 1)) };
        }
        i = close + 1;
    }

    return { false, std::wstring(pattern), {} };
}

struct IconLayout {
    std::wstring before;
    std::wstring after;
    bool iconToken = false;
    bool iconShown = false;
    bool iconFirst = false;
    float beforeWidth = 0.f;
    float afterWidth = 0.f;
    float beforeX = 0.f;
    float iconX = 0.f;
    float afterX = 0.f;
    float width = 0.f;
    float height = 0.f;

    [[nodiscard]] bool visible() const {
        return !before.empty() || !after.empty() || (iconToken && iconShown);
    }
};

inline IconLayout layoutIconText(DrawUtil& dc, std::wstring_view pattern, std::initializer_list<Variable> variables,
                                 bool iconAvailable, float iconSize, float iconGap, Renderer::FontSelection font,
                                 float textSize) {
    const auto split = splitIcon(pattern);
    const std::wstring before = format(split.before, variables);
    const std::wstring after = split.hasIcon ? format(split.after, variables) : std::wstring {};

    IconLayout layout;
    layout.iconToken = split.hasIcon;

    if (split.hasIcon) {
        layout.iconShown = iconAvailable;
        if (iconAvailable) {
            layout.before = before;
            layout.after = after;
        } else {
            layout.before = before + after;
        }
    } else {
        layout.before = before;
        layout.iconShown = iconAvailable;
        layout.iconFirst = iconAvailable;
    }

    if (!layout.before.empty()) {
        layout.beforeWidth = dc.getTextSize(layout.before, font, textSize, false).x;
    }
    if (!layout.after.empty()) {
        layout.afterWidth = dc.getTextSize(layout.after, font, textSize, false).x;
    }

    const float textHeight = std::max(!layout.before.empty() ? dc.getTextSize(layout.before, font, textSize, false).y : 0.f,
                                      !layout.after.empty() ? dc.getTextSize(layout.after, font, textSize, false).y : 0.f);

    if (layout.iconShown && layout.iconFirst) {
        layout.iconX = 0.f;
        layout.beforeX = iconSize + (layout.before.empty() ? 0.f : iconGap);
        layout.width = layout.beforeX + layout.beforeWidth;
        layout.height = std::max(iconSize, textHeight);
    } else if (layout.iconShown) {
        layout.beforeX = 0.f;
        layout.iconX = layout.beforeWidth;
        layout.afterX = layout.beforeWidth + iconSize;
        layout.width = layout.beforeWidth + iconSize + layout.afterWidth;
        layout.height = std::max(iconSize, textHeight);
    } else {
        layout.beforeX = 0.f;
        layout.width = layout.beforeWidth;
        layout.height = textHeight;
    }

    return layout;
}
}
