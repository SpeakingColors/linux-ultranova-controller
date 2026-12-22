// Menus and dialogs in the plugin's own colours, so nothing falls back to the plain JUCE look.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
namespace unova
{
struct DialogLook : juce::LookAndFeel_V4
{
    DialogLook() : juce::LookAndFeel_V4(juce::LookAndFeel_V4::ColourScheme(juce::Colour(0xff15171C), juce::Colour(0xff0E1220), juce::Colour(0xff15171C), juce::Colour(0xff6F80AC), juce::Colour(0xffE8EAF0), juce::Colour(0xff2E4D80), juce::Colour(0xffFFFFFF), juce::Colour(0xff2E4D80), juce::Colour(0xffE8EAF0)))
    {
        setColour(juce::AlertWindow::backgroundColourId, juce::Colour(0xff15171C)); setColour(juce::AlertWindow::outlineColourId, juce::Colour(0xff6F80AC)); setColour(juce::AlertWindow::textColourId, juce::Colour(0xffE8EAF0));
        setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff15171C)); setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(0xff2E4D80));
        setColour(juce::TooltipWindow::backgroundColourId, juce::Colour(0xff0B0E16)); setColour(juce::TooltipWindow::textColourId, juce::Colour(0xffE8EAF0)); setColour(juce::TooltipWindow::outlineColourId, juce::Colour(0xff6F80AC));
    }
};
}
