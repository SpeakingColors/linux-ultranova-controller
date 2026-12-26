// Linux: the DAW keeps the computer keyboard while the plugin window is used. See KeysDaw.h. Run with xvfb-run.
#include "../src/Plugin.cpp"
#include "KeysDaw.h"

int main()
{
    XSetErrorHandler([] (Display*, XErrorEvent*) { return 0; });      // a server without a window manager misses some names JUCE uses
    juce::ScopedJuceInitialiser_GUI gui; Daw daw;
    CtlProcessor p; p.midiChoice = CtlProcessor::kOff; p.soundChoice = CtlProcessor::kOff; p.libraryRoot = juce::File::createTempFile("keys").getFullPathName(); std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    return keysTest(daw, ed, {});
}
