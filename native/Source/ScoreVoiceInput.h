#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>

namespace fengyin::score_demo
{
class VoiceInput final
{
public:
    using Report = std::function<void(juce::String id, juce::String phase,
                                      juce::String text, juce::String notice)>;

    explicit VoiceInput(Report);
    ~VoiceInput();

   #if JUCE_WINDOWS
    void prepare();
   #endif
    void start(juce::String id);
    void release(const juce::String& id);
    void cancel(const juce::String& id);

private:
    struct State;
    std::shared_ptr<State> state;
};
}
