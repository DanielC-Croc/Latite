#include "pch.h"
#include "TextBox.h"
#include "client/Latite.h"

namespace {
    bool isRightToLeftText() {
        try {
            return Latite::get().getL10nData().isSelectedLanguageRightToLeft();
        } catch (...) {
            return false;
        }
    }
}

bool TextBox::isSelected() {
    return isSelectedBool;
}

void TextBox::setSelected(bool b) {
    this->isSelectedBool = b;
    if (b) {
        startTime = std::chrono::high_resolution_clock::now();
    }
}

bool TextBox::shouldBlink() {
    auto time = std::chrono::high_resolution_clock::now();
    auto diff = std::chrono::duration_cast<std::chrono::milliseconds>(time - startTime);
    return (diff.count() % 1000) < 500;
}

void TextBox::onChar(wchar_t character) {
    if (character == '\b' && text.size() > 0) {
        place = std::max(place - 1, 0);
        text.erase(text.begin() + std::min(static_cast<int>(text.size()), place));
    } else if (character > 31 && text.size() < maxChars) {
        text.insert(text.begin() + std::min(static_cast<int>(text.size()), place), character);
        place++;
    }
    startTime = std::chrono::high_resolution_clock::now();
}

void TextBox::onKeyDown(int key) {
    const bool rtl = isRightToLeftText();
    if (key == VK_LEFT) {
        place = rtl ? std::min(place + 1, static_cast<int>(text.size())) : std::max(place - 1, 0);
        startTime = std::chrono::high_resolution_clock::now();
    } else if (key == VK_RIGHT) {
        place = rtl ? std::max(place - 1, 0) : std::min(place + 1, static_cast<int>(text.size()));
        startTime = std::chrono::high_resolution_clock::now();
    }
}

void TextBox::setText(std::wstring const& str) {
    text = str;
    if (place > str.size()) place = static_cast<int>(str.size());
}

void TextBox::setCaretFromMouse(DrawUtil& dc, float mouseX) {
    const float textSize = rect.getHeight() * 0.7f;
    const bool rtl = isRightToLeftText();

    int best = 0;
    float bestDistance = 1e30f;
    for (int i = 0; i <= static_cast<int>(text.size()); ++i) {
        const Vec2 beforeCaret = dc.getTextSize(text.substr(0, i), Renderer::FontSelection::PrimaryRegular, textSize);
        const float caretX = rtl ? rect.right - beforeCaret.x - 2.f : rect.left + beforeCaret.x;
        const float distance = std::abs(mouseX - caretX);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }

    place = best;
    startTime = std::chrono::high_resolution_clock::now();
}

void TextBox::reset() {
    text.clear();
    place = 0;
}

d2d::Rect TextBox::getRect() {
    return this->rect;
}

void TextBox::render(DrawUtil& dc, float rounding, d2d::Color backgroundColor, d2d::Color textColor,
                     DWRITE_TEXT_ALIGNMENT textAlignment) {
    if (rounding == 0.f) {
        dc.fillRectangle(rect, backgroundColor);
    } else {
        dc.fillRoundedRectangle(rect, backgroundColor, rounding);
    }

    // draw text
    float textSize = rect.getHeight() * 0.7f;
    dc.drawText(rect, getText(), textColor, Renderer::FontSelection::PrimaryRegular, textSize, textAlignment,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false); // Don't cache

    // draw blinker
    Vec2 ts = dc.getTextSize(text.substr(0, this->place), Renderer::FontSelection::PrimaryRegular, textSize);
    const bool rtl = isRightToLeftText();
    float blinkerX = 0.f;
    if (textAlignment == DWRITE_TEXT_ALIGNMENT_CENTER) {
        float fullTextWidth = dc.getTextSize(text, Renderer::FontSelection::PrimaryRegular, textSize).x;
        blinkerX = rect.centerX() - (fullTextWidth / 2.f) + ts.x;
    } else {
        blinkerX = rtl ? rect.right - ts.x - 2.f : rect.left + ts.x;
    }
    d2d::Rect blinkerRect = { blinkerX, rect.top + 2.f, blinkerX + 2.f, rect.bottom - 2.f };
    if (isSelected() && shouldBlink()) dc.fillRectangle(blinkerRect, textColor);
}
