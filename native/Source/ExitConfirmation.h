#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace fengyin
{
class ExitConfirmation final : public juce::Component
{
public:
    ExitConfirmation(const juce::String& theme, juce::Rectangle<int> area,
                     std::function<void(bool)> closed)
        : colours(getColours(theme)), onClosed(std::move(closed)),
          cancel(juce::String::fromUTF8("取消"), colours.surface, colours.text, colours),
          confirm(juce::String::fromUTF8("退出"), colours.accent, colours.onAccent, colours)
    {
        const auto heading = juce::String::fromUTF8("退出风吟？");
        setName(heading);
        setTitle(heading);
        title.setText(heading, juce::dontSendNotification);
        title.setFont(juce::FontOptions(21.0f, juce::Font::bold));
        description.setText(juce::String::fromUTF8("当前演奏将结束。"), juce::dontSendNotification);
        description.setFont(juce::FontOptions(14.0f));
        title.setColour(juce::Label::textColourId, colours.text);
        description.setColour(juce::Label::textColourId, colours.text.interpolatedWith(colours.panel, 0.24f));
        for (auto* label : {&title, &description})
        {
            label->setBorderSize({});
            addAndMakeVisible(*label);
        }

        cancel.onClick = [this] { onClosed(false); };
        confirm.onClick = [this] { onClosed(true); };
        addAndMakeVisible(cancel);
        addAndMakeVisible(confirm);
        setBounds(area.withSizeKeepingCentre(juce::jmin(412, area.getWidth()), 164));
        setAlwaysOnTop(true);
        addToDesktop(juce::ComponentPeer::windowHasDropShadow | juce::ComponentPeer::windowIsTemporary);
        setVisible(true);
        enterModalState(true);
        cancel.grabKeyboardFocus();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key != juce::KeyPress::escapeKey) return false;
        onClosed(false);
        return true;
    }

    void userTriedToCloseWindow() override { onClosed(false); }

private:
    struct Colours
    {
        juce::Colour panel, surface, accent, text, onAccent;
    };

    static Colours getColours(const juce::String& theme)
    {
        const auto palette = [](uint32_t panel, uint32_t surface, uint32_t accent,
                                uint32_t text, uint32_t onAccent)
        {
            return Colours {juce::Colour(panel), juce::Colour(surface), juce::Colour(accent),
                            juce::Colour(text), juce::Colour(onAccent)};
        };
        if (theme == "dunhuang") return palette(0xff3e322a, 0xff48382e, 0xff805c46, 0xfffff4df, 0xfffff4df);
        if (theme == "midnight") return palette(0xff302732, 0xff392d3b, 0xff705566, 0xfffff0da, 0xfffff0da);
        if (theme == "rain") return palette(0xff385556, 0xff426364, 0xffa8c5b8, 0xfffff0da, 0xff203c3c);
        if (theme == "begonia") return palette(0xff59404e, 0xff725463, 0xff956176, 0xfffff0da, 0xfffff0da);
        return palette(0xff19312f, 0xff223e37, 0xff775e4d, 0xffe0e7dc, 0xffe0e7dc);
    }

    class Button final : public juce::TextButton
    {
    public:
        Button(juce::String text, juce::Colour background, juce::Colour foreground, const Colours& theme)
            : juce::TextButton(std::move(text)), fill(background), label(foreground), colours(theme) {}

        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
            g.setColour(down ? fill.darker(0.15f) : (over ? fill.brighter(0.1f) : fill));
            g.fillRoundedRectangle(bounds, 10.0f);
            g.setColour(colours.text.withAlpha(hasKeyboardFocus(false) ? 0.65f : 0.2f));
            g.drawRoundedRectangle(bounds, 10.0f, 1.0f);
            g.setColour(label);
            g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
            g.drawFittedText(getButtonText(), getLocalBounds(), juce::Justification::centred, 1);
        }

    private:
        juce::Colour fill, label;
        const Colours& colours;
    };

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        const auto icon = juce::Rectangle<float>(24, 24, 38, 38);
        g.setColour(colours.panel);
        g.fillRoundedRectangle(bounds, 20.0f);
        g.setColour(colours.text.withAlpha(0.2f));
        g.drawRoundedRectangle(bounds, 20.0f, 1.0f);
        g.setColour(colours.surface);
        g.fillRoundedRectangle(icon, 11.0f);
        g.setColour(colours.text.withAlpha(0.2f));
        g.drawRoundedRectangle(icon, 11.0f, 1.0f);
        g.setColour(colours.text);
        g.setFont(juce::FontOptions(25.0f));
        g.drawText(juce::String::fromUTF8("♪"), icon, juce::Justification::centred);
    }

    void resized() override
    {
        title.setBounds(76, 24, getWidth() - 100, 28);
        description.setBounds(76, 54, getWidth() - 100, 23);
        auto buttons = getLocalBounds().reduced(24).removeFromBottom(40);
        confirm.setBounds(buttons.removeFromRight(86));
        buttons.removeFromRight(10);
        cancel.setBounds(buttons.removeFromRight(86));
    }

    const Colours colours;
    std::function<void(bool)> onClosed;
    juce::Label title, description;
    Button cancel, confirm;
};
}
