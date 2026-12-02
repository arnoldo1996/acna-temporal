#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <memory>

namespace acna::ui
{
class AcnaLookAndFeel;
class RackPanel;
class ModuleEditorPanel;
class MasterPanel;
class ModulationStudio;
}

class ACNATemporalAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                              public juce::DragAndDropContainer,
                                              private juce::Timer
{
public:
    explicit ACNATemporalAudioProcessorEditor (ACNATemporalAudioProcessor&);
    ~ACNATemporalAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void timerCallback() override;
    void selectModule (int slot);
    void refreshHeader();
    void showPresetMenu();
    void refreshPresetBox();
    void parametersReset();
    void undo();
    void redo();
    void captureSnapshot (bool force);
    void restoreSnapshot (const juce::MemoryBlock&);
    void updateUndoButtons();

    ACNATemporalAudioProcessor& processor;

    std::unique_ptr<acna::ui::AcnaLookAndFeel> lookAndFeel;
    std::unique_ptr<acna::ui::RackPanel> rack;
    std::unique_ptr<acna::ui::ModuleEditorPanel> moduleEditor;
    std::unique_ptr<acna::ui::MasterPanel> master;
    std::unique_ptr<acna::ui::ModulationStudio> modulation;

    juce::Label brand, title, subtitle, bpmLabel;
    juce::ComboBox presetBox;
    std::unique_ptr<juce::Button> presetPrev, presetStar, presetFolder, presetMore,
                                  undoButton, redoButton, settingsButton;
    juce::ToggleButton syncButton { "SYNC" };

    int selectedSlot = 0;

    std::vector<juce::MemoryBlock> undoHistory;
    juce::MemoryBlock lastSnapshot;
    int undoIndex = -1;
    bool restoring = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ACNATemporalAudioProcessorEditor)
};
