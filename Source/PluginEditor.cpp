#include "PluginEditor.h"
#include "Engine/RoutingGraph.h"
#include "Modulation/ModulationEngine.h"
#include "AcnaUserPaths.h"
#include "AcnaBrandTheme.h"
#include "AcnaBrand.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <vector>

namespace acna::ui
{
//==============================================================================
juce::Colour bg       (0xff07080b);
juce::Colour panel    (0xff0d0f14);
juce::Colour panel2   (0xff12151c);
juce::Colour panel3   (0xff181c25);
juce::Colour line     (0xff242833);
juce::Colour lineSoft (0xff1a1e27);
juce::Colour ink      (0xffe9ebf2);
juce::Colour muted    (0xff7c8394);
juce::Colour accent   (0xffa78bfa);
juce::Colour accent2  (0xff7c5cf0);
juce::Colour mint     (0xff5eead4);
juce::Colour danger   (0xffff7b8a);

void refreshBrandPalette()
{
    const auto& p = acna::brandtheme::palette();
    bg = p.background;
    panel = p.surface;
    panel2 = p.surfaceAlt;
    panel3 = p.surfaceAlt;
    line = p.border;
    lineSoft = p.border.darker (0.4f);
    ink = p.text;
    muted = p.textMuted;
    accent = p.accent;
    accent2 = p.secondary;
    mint = p.secondarySoft;
    danger = p.danger;
}

struct BrandThemeInit
{
    BrandThemeInit()
    {
        acna::brandtheme::initProduct (acna::brandtheme::Product::Temporal);
        refreshBrandPalette();
        acna::brandtheme::addListener ([] { refreshBrandPalette(); });
    }
} brandThemeInit;

static juce::Font fnt (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
}

static void panelBackground (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill = panel, float radius = 10.0f)
{
    g.setColour (fill);
    g.fillRoundedRectangle (r, radius);
    g.setColour (line);
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

static void styleLabel (juce::Label& l, const juce::String& text, float size, juce::Colour colour, bool bold = false)
{
    l.setText (text, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, colour);
    l.setFont (fnt (size, bold));
}

static juce::File presetFolder()
{
    return acna::userpaths::presets ("TEMPORAL");
}

static void formatSlider (juce::Slider& s, const juce::String& suffix, int decimals, bool percent)
{
    if (percent)
    {
        s.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + " %"; };
        s.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue() / 100.0; };
    }
    else
    {
        s.textFromValueFunction = [decimals, suffix] (double v) { return juce::String (v, decimals) + suffix; };
        s.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue(); };
    }
    s.updateText();
}

static void sectionLabel (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& text, juce::Colour colour = muted)
{
    g.setColour (colour);
    g.setFont (fnt (9.5f, true));
    g.drawText (text.toUpperCase(), r, juce::Justification::centredLeft);
}

static juce::String moduleSubtitle (int slot)
{
    switch (slot)
    {
        case 0: return "FFT Delay / Feedback";
        case 1: return "Freeze / Buffer / Grain";
        case 2: return "+/- 12 st / Formant";
        case 3: return "+/- 2.00 kHz / Ring";
        case 4: return "1/16 / Stutter / Gate";
    }
    return {};
}

static juce::String parameterGroup (const juce::String& id)
{
    if (id.startsWith ("spectral_")) return "SPECTRAL DELAY";
    if (id.startsWith ("timestop_") || id == "freeze" || id == "freeze_mix") return "TIME STOP";
    if (id.startsWith ("pitch_")) return "PITCH SHIFTER";
    if (id.startsWith ("frequency_")) return "FREQUENCY SHIFTER";
    if (id.startsWith ("repeat_")) return "BEAT REPEATER";
    return "MASTER / GLOBAL";
}

static void drawModuleIcon (juce::Graphics& g, juce::Rectangle<float> r, int slot, juce::Colour colour)
{
    g.setColour (colour);
    juce::Path p;
    const auto c = r.getCentre();
    const auto w = r.getWidth();
    const auto h = r.getHeight();

    switch (slot)
    {
        case 0: // waveform
            p.startNewSubPath (r.getX(), c.y);
            for (int i = 0; i <= 24; ++i)
            {
                const float t = (float) i / 24.0f;
                p.lineTo (r.getX() + t * w, c.y - std::sin (t * juce::MathConstants<float>::twoPi * 2.0f) * h * 0.28f);
            }
            break;
        case 1: // pause / hold
            p.addRectangle (r.getX() + w * 0.22f, r.getY() + h * 0.2f, w * 0.18f, h * 0.6f);
            p.addRectangle (r.getX() + w * 0.56f, r.getY() + h * 0.2f, w * 0.18f, h * 0.6f);
            break;
        case 2: // pitch lines
            for (int i = 0; i < 3; ++i)
                p.addRectangle (r.getX() + w * (0.2f + i * 0.2f), r.getY() + h * (0.25f + i * 0.15f), w * 0.14f, h * 0.5f);
            break;
        case 3: // frequency sweep
            p.startNewSubPath (r.getX(), r.getBottom() - h * 0.25f);
            p.cubicTo (r.getX() + w * 0.3f, r.getY() + h * 0.1f,
                       r.getX() + w * 0.6f, r.getBottom() - h * 0.1f,
                       r.getRight(), r.getY() + h * 0.3f);
            break;
        case 4: // repeat steps
            for (int i = 0; i < 4; ++i)
                p.addRectangle (r.getX() + w * (0.15f + i * 0.19f), c.y - h * (i == 0 ? 0.3f : 0.14f), w * 0.1f, h * (i == 0 ? 0.6f : 0.28f));
            break;
    }

    if (slot == 0 || slot == 3)
        g.strokePath (p, juce::PathStrokeType (1.6f));
    else
        g.fillPath (p);
}

//==============================================================================
class AcnaLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    AcnaLookAndFeel()
    {
        setColour (juce::ResizableWindow::backgroundColourId, bg);
        setColour (juce::PopupMenu::backgroundColourId, panel2);
        setColour (juce::PopupMenu::textColourId, ink);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.22f));
        setColour (juce::PopupMenu::highlightedTextColourId, ink);
        setColour (juce::TextEditor::backgroundColourId, panel3);
        setColour (juce::TextEditor::textColourId, ink);
        setColour (juce::TextEditor::outlineColourId, line);
        setColour (juce::ScrollBar::thumbColourId, line);
    }

    juce::Font getLabelFont (juce::Label&) override { return fnt (11.0f); }
    juce::Font getTextButtonFont (juce::TextButton&, int height) override { return fnt (juce::jmin (11.5f, (float) height * 0.55f)); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return fnt (11.0f); }
    juce::Font getPopupMenuFont() override { return fnt (12.0f); }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider& slider) override
    {
        auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (5.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.40f;
        const auto centre = bounds.getCentre();
        const float from = juce::MathConstants<float>::pi * 1.25f;
        const float to = juce::MathConstants<float>::pi * 2.75f;
        const float angle = from + (to - from) * juce::jlimit (0.0f, 1.0f, sliderPos);
        const auto colour = slider.isEnabled() ? accent : line;

        g.setColour (panel3);
        g.fillEllipse (centre.x - radius * 0.82f, centre.y - radius * 0.82f, radius * 1.64f, radius * 1.64f);
        g.setColour (line);
        g.drawEllipse (centre.x - radius * 0.82f, centre.y - radius * 0.82f, radius * 1.64f, radius * 1.64f, 1.0f);

        juce::Path track;
        track.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, from, to, true);
        g.setColour (line);
        g.strokePath (track, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path value;
        value.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, from, angle, true);
        g.setColour (colour);
        g.strokePath (value, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const auto tip = centre.getPointOnCircumference (radius * 0.92f, angle);
        const auto base = centre.getPointOnCircumference (radius * 0.38f, angle);
        g.setColour (ink);
        g.drawLine ({ base, tip }, 1.8f);
        g.fillEllipse (centre.x - 1.6f, centre.y - 1.6f, 3.2f, 3.2f);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           const juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        juce::ignoreUnused (minSliderPos, maxSliderPos);

        if (style == juce::Slider::LinearHorizontal || style == juce::Slider::LinearBar)
        {
            auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
            const float cy = area.getCentreY();
            const float left = area.getX();
            const float right = area.getRight();
            const float pos = juce::jlimit (left, right, sliderPos);

            g.setColour (line);
            g.fillRoundedRectangle (left, cy - 2.0f, right - left, 4.0f, 2.0f);
            g.setColour (slider.isEnabled() ? accent : line);
            g.fillRoundedRectangle (left, cy - 2.0f, pos - left, 4.0f, 2.0f);
            g.setColour (ink);
            g.fillEllipse (pos - 6.0f, cy - 6.0f, 12.0f, 12.0f);
            return;
        }

        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
    }

    void drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override
    {
        juce::ignoreUnused (buttonX, buttonY, buttonW, buttonH);
        auto r = juce::Rectangle<int> (0, 0, width, height).toFloat();
        g.setColour (isButtonDown ? panel3.brighter (0.05f) : panel3);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (line);
        g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);

        juce::Path chevron;
        const float cx = (float) width - 14.0f;
        const float cy = (float) height * 0.5f;
        chevron.startNewSubPath (cx - 4.0f, cy - 2.0f);
        chevron.lineTo (cx, cy + 2.0f);
        chevron.lineTo (cx + 4.0f, cy - 2.0f);
        g.setColour (muted);
        g.strokePath (chevron, juce::PathStrokeType (1.4f));
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (8, 1, box.getWidth() - 26, box.getHeight() - 2);
        label.setFont (fnt (11.0f));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                               bool isMouseOverButton, bool isButtonDown) override
    {
        auto r = button.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = button.getToggleState();
        auto fill = on ? accent.withAlpha (0.24f) : panel3;
        if (isButtonDown) fill = fill.brighter (0.10f);
        else if (isMouseOverButton) fill = fill.brighter (0.05f);

        g.setColour (fill);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (on ? accent.withAlpha (0.65f) : line);
        g.drawRoundedRectangle (r, 5.0f, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool) override
    {
        g.setColour (button.getToggleState() ? ink : muted);
        g.setFont (getTextButtonFont (button, button.getHeight()));
        g.drawFittedText (button.getButtonText(), button.getLocalBounds().reduced (4, 0),
                          juce::Justification::centred, 1);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool isMouseOver, bool) override
    {
        auto r = button.getLocalBounds().toFloat();
        const float switchW = 30.0f;
        auto switchArea = r.removeFromRight (switchW).withSizeKeepingCentre (switchW, 15.0f);
        switchArea.setY (r.getCentreY() - 7.5f);

        g.setColour (button.getToggleState() ? accent : line);
        g.fillRoundedRectangle (switchArea, 7.5f);

        const float knobX = button.getToggleState() ? switchArea.getRight() - 13.0f : switchArea.getX() + 2.0f;
        g.setColour (ink);
        g.fillEllipse (knobX, switchArea.getY() + 2.0f, 11.0f, 11.0f);

        g.setColour (isMouseOver ? ink : muted);
        g.setFont (fnt (10.0f, true));
        g.drawText (button.getButtonText(), r.reduced (2, 0), juce::Justification::centredLeft);
    }

    void drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                        bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                        bool isMouseOver, bool isMouseDown) override
    {
        juce::ignoreUnused (isScrollbarVertical, isMouseDown);
        g.setColour (lineSoft);
        g.fillRoundedRectangle ((float) x, (float) y, (float) width, (float) height, 3.0f);
        g.setColour (isMouseOver ? accent.withAlpha (0.6f) : line);
        if (isScrollbarVertical)
            g.fillRoundedRectangle ((float) x + 2.0f, (float) thumbStartPosition, (float) width - 4.0f, (float) thumbSize, 3.0f);
        else
            g.fillRoundedRectangle ((float) thumbStartPosition, (float) y + 2.0f, (float) thumbSize, (float) height - 4.0f, 3.0f);
    }
};

//==============================================================================
class ParamSlider final : public juce::Slider
{
public:
    std::function<void()> onContextMenu;

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (onContextMenu != nullptr)
                onContextMenu();
            return;
        }
        juce::Slider::mouseDown (e);
    }
};

class ValueKnob final : public juce::Component,
                        public juce::SettableTooltipClient,
                        public juce::DragAndDropTarget
{
public:
    explicit ValueKnob (juce::String captionText) : caption (std::move (captionText))
    {
        addAndMakeVisible (slider);
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 82, 16);
        slider.setColour (juce::Slider::textBoxTextColourId, ink);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        slider.setColour (juce::Slider::rotarySliderOutlineColourId, line);
        slider.onContextMenu = [this] { if (onContextMenu != nullptr) onContextMenu(); };
    }

    juce::Slider& getSlider() noexcept { return slider; }

    void setCaption (const juce::String& text)
    {
        caption = text;
        setName (text);
        slider.setName (text);
        repaint();
    }
    void setParamId (juce::String id) { paramId = std::move (id); }

    std::function<float()> modulationDepth;
    std::function<juce::String()> modulationLabel;
    std::function<void()> onContextMenu;
    std::function<void (const juce::String&, int)> onModulationDropped;

    bool isInterestedInDragSource (const SourceDetails& details) override
    {
        return paramId.isNotEmpty() && details.description.isInt();
    }

    void itemDragEnter (const SourceDetails&) override { dragOver = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { dragOver = false; repaint(); }

    void itemDropped (const SourceDetails& details) override
    {
        dragOver = false;
        repaint();
        if (onModulationDropped != nullptr)
            onModulationDropped (paramId, (int) details.description);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (muted);
        g.setFont (fnt (9.5f, true));
        g.drawText (caption.toUpperCase(), getLocalBounds().removeFromTop (13),
                    juce::Justification::centred);

        if (dragOver)
        {
            g.setColour (accent.withAlpha (0.20f));
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 7.0f);
            g.setColour (accent);
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 7.0f, 1.5f);
        }

        if (modulationDepth != nullptr)
        {
            const float depth = juce::jlimit (-1.0f, 1.0f, modulationDepth());
            if (std::abs (depth) > 0.01f)
            {
                auto area = slider.getBounds().toFloat().reduced (1.0f);
                const auto centre = area.getCentre();
                const float radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 1.0f;
                const float start = juce::MathConstants<float>::pi * 1.5f;
                const float end = start + depth * juce::MathConstants<float>::pi * 0.75f;

                juce::Path ring;
                ring.addCentredArc (centre.x, centre.y, radius, radius, 0.0f,
                                    juce::jmin (start, end), juce::jmax (start, end), true);
                g.setColour (mint.withAlpha (0.85f));
                g.strokePath (ring, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved,
                                                          juce::PathStrokeType::rounded));

                const auto tip = centre.getPointOnCircumference (radius, end);
                g.fillEllipse (tip.x - 2.2f, tip.y - 2.2f, 4.4f, 4.4f);
            }
        }

        if (modulationLabel != nullptr)
        {
            const auto summary = modulationLabel();
            if (summary.isNotEmpty())
            {
                if (summary != lastSummary)
                {
                    lastSummary = summary;
                    setTooltip ("Modulation: " + summary);
                    slider.setTooltip ("Modulation: " + summary);
                }
                g.setColour (mint);
                g.fillEllipse ((float) getWidth() - 9.0f, 3.0f, 6.0f, 6.0f);
            }
        }
    }

    void resized() override
    {
        slider.setBounds (getLocalBounds().withTrimmedTop (13));
    }

private:
    ParamSlider slider;
    juce::String caption;
    juce::String paramId;
    juce::String lastSummary;
    bool dragOver = false;
};

//==============================================================================
class LevelMeter final : public juce::Component, private juce::Timer
{
public:
    explicit LevelMeter (std::function<float()> source) : readLevel (std::move (source))
    {
        startTimerHz (30);
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (panel3);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (lineSoft);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);

        const int segments = 26;
        const float gap = 2.0f;
        const float segH = (r.getHeight() - gap * (segments - 1)) / (float) segments;
        const int lit = juce::roundToInt (level * (float) segments);

        for (int i = 0; i < segments; ++i)
        {
            const float y = r.getBottom() - (float) (i + 1) * segH - (float) i * gap;
            juce::Colour colour = accent;
            if (i > segments - 5) colour = danger;
            else if (i > segments - 12) colour = mint;

            g.setColour (i < lit ? colour : lineSoft);
            g.fillRoundedRectangle (r.getX() + 3.0f, y, r.getWidth() - 6.0f, segH, 1.0f);
        }
    }

    void timerCallback() override
    {
        const float value = juce::jlimit (0.0f, 1.0f, readLevel != nullptr ? readLevel() : 0.0f);
        level = juce::jmax (value, level * 0.88f);
        repaint();
    }

private:
    std::function<float()> readLevel;
    float level = 0.0f;
};

//==============================================================================
class SpectrumDisplay final : public juce::Component, private juce::Timer
{
public:
    explicit SpectrumDisplay (ACNATemporalAudioProcessor& p) : processor (p)
    {
        bins.fill (0.0f);
        startTimerHz (30);
    }

    void setAccentColour (juce::Colour c) { accentColour = c; repaint(); }

    void timerCallback() override
    {
        bool changed = false;
        for (int i = 0; i < ACNATemporalAudioProcessor::numSpectrumBins; ++i)
        {
            const float target = processor.getSpectrumBin (i);
            const float next = juce::jmax (target, bins[(size_t) i] * 0.90f);
            if (std::abs (next - bins[(size_t) i]) > 0.002f) changed = true;
            bins[(size_t) i] = next;
        }
        if (changed) repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff090a0f));
        g.fillRoundedRectangle (area, 8.0f);

        auto inner = area.reduced (10.0f, 8.0f);
        auto plot = inner.withTrimmedBottom (18.0f);

        // grid + frequency labels
        const double freqs[] { 20, 50, 100, 250, 500, 1000, 2000, 5000, 10000, 20000 };
        for (double f : freqs)
        {
            const float x = plot.getX() + plot.getWidth() * (float) (std::log10 (f / 20.0) / 3.0);
            g.setColour (lineSoft.withAlpha (0.7f));
            g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
            g.setColour (muted.withAlpha (0.8f));
            g.setFont (fnt (8.5f));
            g.drawText (f >= 1000.0 ? juce::String (juce::roundToInt (f / 1000.0)) + "k"
                                    : juce::String (juce::roundToInt (f)),
                        juce::Rectangle<int> ((int) x - 18, (int) inner.getBottom() - 16, 36, 14),
                        juce::Justification::centred);
        }
        for (int db : { 0, -12, -24, -36, -48, -60 })
        {
            const float y = plot.getY() + plot.getHeight() * (1.0f - (float) (db + 72) / 72.0f);
            g.setColour (lineSoft.withAlpha (0.5f));
            g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
            g.setColour (muted.withAlpha (0.7f));
            g.setFont (fnt (8.0f));
            g.drawText (juce::String (db), juce::Rectangle<int> (0, (int) y - 7, (int) inner.getX() - 2, 14),
                        juce::Justification::centredRight);
        }

        // spectrum bars
        juce::ColourGradient grad (accent.withAlpha (0.85f), plot.getX(), plot.getBottom(),
                                   accent2.withAlpha (0.15f), plot.getX(), plot.getY(), false);
        grad.addColour (0.45, accent2.withAlpha (0.55f));

        const int binCount = ACNATemporalAudioProcessor::numSpectrumBins;
        const float barW = plot.getWidth() / (float) binCount;
        for (int i = 0; i < binCount; ++i)
        {
            const float value = juce::jlimit (0.0f, 1.0f, bins[(size_t) i]);
            const float h = plot.getHeight() * std::pow (value, 1.25f);
            if (h < 0.5f) continue;
            juce::Rectangle<float> bar (plot.getX() + (float) i * barW, plot.getBottom() - h,
                                        juce::jmax (1.0f, barW - 1.0f), h);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (bar, 1.0f);
        }

        // glowing curve + nodes (the mockup's spectral contour)
        juce::Path curve;
        const int nodes = 8;
        juce::Point<float> pts[nodes];
        for (int i = 0; i < nodes; ++i)
        {
            const float t = (float) i / (float) (nodes - 1);
            const float x = plot.getX() + plot.getWidth() * (0.03f + t * 0.94f);
            const int bin = juce::jlimit (0, binCount - 1, (int) (t * (binCount - 1)));
            const float energy = juce::jlimit (0.0f, 1.0f, bins[(size_t) bin] * 1.3f);
            const float shape = 0.55f + 0.22f * std::sin (t * 5.2f + 1.1f);
            const float y = plot.getBottom() - plot.getHeight() * juce::jlimit (0.05f, 0.9f, shape * 0.7f + energy * 0.3f);
            pts[i] = { x, y };
        }

        curve.startNewSubPath (pts[0]);
        for (int i = 1; i < nodes; ++i)
        {
            const auto prev = pts[i - 1];
            const auto cur = pts[i];
            const float midX = (prev.x + cur.x) * 0.5f;
            curve.cubicTo (midX, prev.y, midX, cur.y, cur.x, cur.y);
        }

        g.setColour (accent.withAlpha (0.25f));
        g.strokePath (curve, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (ink.withAlpha (0.85f));
        g.strokePath (curve, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        for (auto pt : pts)
        {
            g.setColour (accent.withAlpha (0.25f));
            g.fillEllipse (pt.x - 5.0f, pt.y - 5.0f, 10.0f, 10.0f);
            g.setColour (juce::Colour (0xff0b0c10));
            g.fillEllipse (pt.x - 3.6f, pt.y - 3.6f, 7.2f, 7.2f);
            g.setColour (ink);
            g.drawEllipse (pt.x - 3.6f, pt.y - 3.6f, 7.2f, 7.2f, 1.4f);
        }
    }

private:
    ACNATemporalAudioProcessor& processor;
    std::array<float, ACNATemporalAudioProcessor::numSpectrumBins> bins {};
    juce::Colour accentColour = accent;
};

//==============================================================================
class LfoDisplay final : public juce::Component
{
public:
    void setShape (int s) { shape = s; repaint(); }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff090a0f));
        g.fillRoundedRectangle (area, 8.0f);

        auto plot = area.reduced (12.0f, 10.0f);
        g.setColour (lineSoft);
        for (int i = 1; i < 8; ++i)
            g.drawVerticalLine ((int) (plot.getX() + plot.getWidth() * (float) i / 8.0f), plot.getY(), plot.getBottom());
        for (int i = 0; i < 5; ++i)
            g.drawHorizontalLine ((int) (plot.getY() + plot.getHeight() * (float) i / 4.0f), plot.getX(), plot.getRight());

        juce::Path p;
        for (int i = 0; i <= 400; ++i)
        {
            const float t = (float) i / 400.0f;
            const float phase = std::fmod (t * 2.0f, 1.0f);
            float v = 0.0f;
            switch (shape)
            {
                case 0: v = std::sin (phase * juce::MathConstants<float>::twoPi); break;
                case 1: v = 1.0f - 4.0f * std::abs (phase - 0.5f); break;
                case 2: v = phase < 0.5f ? 1.0f : -1.0f; break;
                case 3: v = phase * 2.0f - 1.0f; break;
                case 4: v = 1.0f - phase * 2.0f; break;
                case 5: v = std::sin (phase * juce::MathConstants<float>::twoPi * 3.0f) > 0.0f ? 0.6f : -0.6f; break;
                default: v = std::sin (phase * juce::MathConstants<float>::twoPi * 2.0f) * 0.7f; break;
            }
            const float x = plot.getX() + plot.getWidth() * t;
            const float y = plot.getCentreY() - v * plot.getHeight() * 0.4f;
            if (i == 0) p.startNewSubPath (x, y);
            else p.lineTo (x, y);
        }

        g.setColour (accent.withAlpha (0.18f));
        g.strokePath (p, juce::PathStrokeType (8.0f));
        g.setColour (accent);
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));
    }

private:
    int shape = 0;
};

//==============================================================================
class MsegEditor final : public juce::Component
{
public:
    explicit MsegEditor (ACNATemporalAudioProcessor& p) : processor (p) {}

    void setSource (int sourceId)
    {
        index = juce::jlimit (0, 3, sourceId);
        refresh();
    }

    void setCurve (float c)
    {
        for (auto& pt : points)
            pt.curve = c;
        writeToState();
        repaint();
    }

    void refresh()
    {
        points.clear();
        auto mseg = findMseg();
        for (const auto child : mseg)
        {
            if (! child.hasType ("POINT")) continue;
            points.push_back ({ (float) (double) child.getProperty ("x", 0.0),
                                (float) (double) child.getProperty ("y", 0.0),
                                (float) (double) child.getProperty ("curve", 0.0) });
        }
        if (points.size() < 2)
        {
            points = { { 0.0f, -1.0f, 0.0f }, { 0.35f, 0.5f, 0.0f }, { 0.7f, -0.2f, 0.0f }, { 1.0f, 0.0f, 0.0f } };
        }
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff090a0f));
        g.fillRoundedRectangle (area, 8.0f);

        auto plot = area.reduced (10.0f, 10.0f);
        g.setColour (lineSoft);
        for (int i = 0; i <= 8; ++i)
            g.drawVerticalLine ((int) (plot.getX() + plot.getWidth() * (float) i / 8.0f), plot.getY(), plot.getBottom());
        for (int i = 0; i <= 4; ++i)
            g.drawHorizontalLine ((int) (plot.getY() + plot.getHeight() * (float) i / 4.0f), plot.getX(), plot.getRight());

        g.setColour (muted.withAlpha (0.7f));
        g.setFont (fnt (8.5f));
        g.drawText ("+1", juce::Rectangle<int> (0, (int) plot.getY() - 2, (int) plot.getX() - 4, 12), juce::Justification::centredRight);
        g.drawText ("0", juce::Rectangle<int> (0, (int) plot.getCentreY() - 6, (int) plot.getX() - 4, 12), juce::Justification::centredRight);
        g.drawText ("-1", juce::Rectangle<int> (0, (int) plot.getBottom() - 12, (int) plot.getX() - 4, 12), juce::Justification::centredRight);

        if (points.size() < 2)
            return;

        juce::Path curve;
        curve.startNewSubPath (toScreen (points[0], plot));
        for (size_t i = 0; i + 1 < points.size(); ++i)
        {
            const auto& a = points[i];
            const auto& b = points[i + 1];
            const auto exponent = std::pow (2.0f, juce::jlimit (-1.0f, 1.0f, a.curve));
            for (int step = 1; step <= 24; ++step)
            {
                const float t = (float) step / 24.0f;
                const float curved = std::pow (t, exponent);
                const Breakpoint sample { a.x + (b.x - a.x) * t,
                                          a.y + (b.y - a.y) * curved,
                                          0.0f };
                curve.lineTo (toScreen (sample, plot));
            }
        }

        juce::Path filled = curve;
        filled.lineTo (plot.getRight(), plot.getCentreY());
        filled.lineTo (plot.getX(), plot.getCentreY());
        filled.closeSubPath();

        g.setColour (accent.withAlpha (0.16f));
        g.fillPath (filled);
        g.setColour (accent);
        g.strokePath (curve, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved));

        for (const auto& pt : points)
        {
            const auto screen = toScreen (pt, plot);
            g.setColour (juce::Colours::black);
            g.fillEllipse (screen.x - 5.0f, screen.y - 5.0f, 10.0f, 10.0f);
            g.setColour (ink);
            g.drawEllipse (screen.x - 4.0f, screen.y - 4.0f, 8.0f, 8.0f, 1.4f);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragIndex = findPoint (e.position);
        if (e.mods.isPopupMenu() && dragIndex >= 0 && points.size() > 2)
        {
            points.erase (points.begin() + dragIndex);
            dragIndex = -1;
            writeToState();
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragIndex < 0 || dragIndex >= (int) points.size())
            return;

        auto plot = getLocalBounds().toFloat().reduced (10.0f, 10.0f);
        const float x = juce::jlimit (0.0f, 1.0f, (e.position.x - plot.getX()) / juce::jmax (1.0f, plot.getWidth()));
        const float y = juce::jlimit (-1.0f, 1.0f, 1.0f - 2.0f * (e.position.y - plot.getY()) / juce::jmax (1.0f, plot.getHeight()));

        if (dragIndex == 0) points[0].x = 0.0f;
        else if (dragIndex == (int) points.size() - 1) points[(size_t) dragIndex].x = 1.0f;
        else points[(size_t) dragIndex].x = juce::jlimit (points[(size_t) dragIndex - 1].x + 0.01f,
                                                          points[(size_t) dragIndex + 1].x - 0.01f, x);
        points[(size_t) dragIndex].y = y;
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragIndex >= 0)
        {
            writeToState();
            dragIndex = -1;
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        auto plot = getLocalBounds().toFloat().reduced (10.0f, 10.0f);
        const float x = juce::jlimit (0.02f, 0.98f, (e.position.x - plot.getX()) / juce::jmax (1.0f, plot.getWidth()));
        const float y = juce::jlimit (-1.0f, 1.0f, 1.0f - 2.0f * (e.position.y - plot.getY()) / juce::jmax (1.0f, plot.getHeight()));

        for (size_t i = 0; i + 1 < points.size(); ++i)
        {
            if (x > points[i].x && x < points[i + 1].x)
            {
                points.insert (points.begin() + (long) i + 1, { x, y, 0.0f });
                break;
            }
        }
        writeToState();
        repaint();
    }

private:
    struct Breakpoint { float x, y, curve; };

    static juce::Point<float> toScreen (const Breakpoint& p, juce::Rectangle<float> plot)
    {
        return { plot.getX() + p.x * plot.getWidth(),
                 plot.getY() + (1.0f - (p.y + 1.0f) * 0.5f) * plot.getHeight() };
    }

    int findPoint (juce::Point<float> pos) const
    {
        auto plot = getLocalBounds().toFloat().reduced (10.0f, 10.0f);
        int best = -1;
        float bestDistance = 12.0f;
        for (size_t i = 0; i < points.size(); ++i)
        {
            const auto screen = toScreen (points[i], plot);
            const float d = screen.getDistanceFrom (pos);
            if (d < bestDistance)
            {
                bestDistance = d;
                best = (int) i;
            }
        }
        return best;
    }

    juce::ValueTree findMseg() const
    {
        for (const auto child : processor.getModulationState())
            if (child.hasType ("MSEG") && (int) child.getProperty ("index", 0) == index)
                return child;
        return {};
    }

    void writeToState()
    {
        auto modulation = processor.getModulationState();
        auto mseg = findMseg();
        if (! mseg.isValid())
            return;

        while (mseg.getNumChildren() > 0)
            mseg.removeChild (mseg.getChild (mseg.getNumChildren() - 1), nullptr);

        for (const auto& pt : points)
        {
            juce::ValueTree point ("POINT");
            point.setProperty ("x", pt.x, nullptr);
            point.setProperty ("y", pt.y, nullptr);
            point.setProperty ("curve", pt.curve, nullptr);
            mseg.addChild (point, -1, nullptr);
        }

        processor.rebuildStructure();
    }

    ACNATemporalAudioProcessor& processor;
    std::vector<Breakpoint> points;
    int index = 0;
    int dragIndex = -1;
};

//==============================================================================
class IconButton final : public juce::Button
{
public:
    std::function<void (juce::Graphics&, juce::Rectangle<float>, bool)> painter;

    IconButton() : juce::Button ({}) {}

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        if (painter != nullptr)
            painter (g, getLocalBounds().toFloat(), highlighted || down);
    }
};

//==============================================================================
class GlyphButton final : public juce::Button
{
public:
    enum class Icon { prev, next, star, folder, more, undo, redo, gear };

    GlyphButton (Icon i, const juce::String& tooltip = {}) : juce::Button ({}), icon (i)
    {
        setTooltip (tooltip);
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (4.0f);
        const auto c = r.getCentre();
        const bool on = getToggleState();
        g.setColour (on ? accent : (highlighted || down ? ink : muted));

        const float s = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;
        const auto stroke = juce::PathStrokeType (1.5f, juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded);

        juce::Path p;
        switch (icon)
        {
            case Icon::prev:
                p.startNewSubPath (c.x + s * 0.25f, c.y - s * 0.5f);
                p.lineTo (c.x - s * 0.3f, c.y);
                p.lineTo (c.x + s * 0.25f, c.y + s * 0.5f);
                g.strokePath (p, stroke);
                break;

            case Icon::next:
                p.startNewSubPath (c.x - s * 0.25f, c.y - s * 0.5f);
                p.lineTo (c.x + s * 0.3f, c.y);
                p.lineTo (c.x - s * 0.25f, c.y + s * 0.5f);
                g.strokePath (p, stroke);
                break;

            case Icon::star:
                for (int i = 0; i < 10; ++i)
                {
                    const float angle = -juce::MathConstants<float>::halfPi
                                        + (float) i * juce::MathConstants<float>::pi / 5.0f;
                    const float radius = (i % 2 == 0) ? s * 0.9f : s * 0.38f;
                    const juce::Point<float> pt (c.x + std::cos (angle) * radius,
                                                 c.y + std::sin (angle) * radius);
                    if (i == 0) p.startNewSubPath (pt);
                    else p.lineTo (pt);
                }
                p.closeSubPath();
                if (on) g.fillPath (p);
                else g.strokePath (p, stroke);
                break;

            case Icon::folder:
                g.drawRoundedRectangle (c.x - s * 0.8f, c.y - s * 0.42f, s * 1.6f, s * 1.0f, 1.8f, 1.3f);
                g.drawLine (c.x - s * 0.55f, c.y - s * 0.55f, c.x - s * 0.2f, c.y - s * 0.42f, 1.3f);
                break;

            case Icon::more:
                for (int i = -1; i <= 1; ++i)
                    g.fillEllipse (c.x + (float) i * 5.0f - 1.5f, c.y - 1.5f, 3.0f, 3.0f);
                break;

            case Icon::undo:
            case Icon::redo:
            {
                const float dir = icon == Icon::undo ? -1.0f : 1.0f;
                const float from = dir < 0.0f ? juce::MathConstants<float>::pi * 1.15f
                                              : juce::MathConstants<float>::pi * 1.85f;
                const float to = dir < 0.0f ? juce::MathConstants<float>::pi * 2.4f
                                            : juce::MathConstants<float>::pi * 1.15f;
                juce::Path arc;
                arc.addCentredArc (c.x, c.y + s * 0.08f, s * 0.58f, s * 0.58f, 0.0f, from, to, true);
                g.strokePath (arc, stroke);
                const float ax = c.x + dir * s * 0.55f;
                const float ay = c.y - s * 0.02f;
                g.drawLine (ax, ay, ax - dir * s * 0.28f, ay - s * 0.18f, 1.5f);
                g.drawLine (ax, ay, ax - dir * s * 0.02f, ay + s * 0.26f, 1.5f);
                break;
            }

            case Icon::gear:
                g.drawEllipse (c.x - s * 0.26f, c.y - s * 0.26f, s * 0.52f, s * 0.52f, 1.3f);
                for (int i = 0; i < 8; ++i)
                {
                    const float angle = (float) i * juce::MathConstants<float>::twoPi / 8.0f;
                    g.drawLine (c.x + std::cos (angle) * s * 0.42f, c.y + std::sin (angle) * s * 0.42f,
                                c.x + std::cos (angle) * s * 0.72f, c.y + std::sin (angle) * s * 0.72f, 1.4f);
                }
                break;
        }
    }

private:
    Icon icon;
};

//==============================================================================
class ModuleCard final : public juce::Component
{
public:
    ModuleCard (ACNATemporalAudioProcessor& p, int s)
        : processor (p), slot (s)
    {
        power.setClickingTogglesState (true);
        power.setButtonText ("");
        power.painter = [this] (juce::Graphics& g, juce::Rectangle<float> r, bool hot)
        {
            auto c = r.getCentre();
            const float radius = juce::jmin (r.getWidth(), r.getHeight()) * 0.26f;
            g.setColour (power.getToggleState() ? accent : (hot ? ink : muted));
            g.drawEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f, 1.4f);
            g.drawLine (c.x, c.y - radius * 0.9f, c.x, c.y, 1.4f);
            g.fillEllipse (c.x - 1.6f, c.y - 1.6f, 3.2f, 3.2f);
        };
        addAndMakeVisible (power);
        powerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            processor.parameters, "mod" + juce::String (slot) + "_on", power);

        menu.setButtonText ("");
        menu.painter = [] (juce::Graphics& g, juce::Rectangle<float> r, bool hot)
        {
            g.setColour (hot ? ink : muted);
            const float cy = r.getCentreY();
            for (int i = -1; i <= 1; ++i)
                g.fillEllipse (r.getCentreX() + (float) i * 5.0f - 1.5f, cy - 1.5f, 3.0f, 3.0f);
        };
        menu.onClick = [this] { showRoutingMenu(); };
        addAndMakeVisible (menu);
    }

    void setSelected (bool s) { selected = s; repaint(); }

    void refresh()
    {
        power.setToggleState (processor.parameters.getRawParameterValue ("mod" + juce::String (slot) + "_on")->load() > 0.5f,
                              juce::dontSendNotification);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (selected ? panel3 : panel2);
        g.fillRoundedRectangle (r, 9.0f);
        g.setColour (selected ? accent.withAlpha (0.75f) : line);
        g.drawRoundedRectangle (r, 9.0f, selected ? 1.4f : 1.0f);

        if (selected)
        {
            g.setColour (accent);
            g.fillRoundedRectangle (r.getX(), r.getY() + 10.0f, 2.5f, r.getHeight() - 20.0f, 1.25f);
        }

        // drag handle
        g.setColour (muted.withAlpha (0.55f));
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 2; ++col)
                g.fillEllipse (12.0f + (float) col * 5.0f, r.getCentreY() - 8.0f + (float) row * 7.0f, 2.4f, 2.4f);

        drawModuleIcon (g, { 30.0f, r.getCentreY() - 11.0f, 22.0f, 22.0f }, slot,
                        selected ? accent : muted);

        g.setColour (selected ? ink : ink.withAlpha (0.9f));
        g.setFont (fnt (13.5f, true));
        g.drawText (acna::moduleNameFromSlot (slot), 62, 12, getWidth() - 120, 20, juce::Justification::centredLeft);

        g.setColour (muted);
        g.setFont (fnt (9.5f));
        g.drawText (moduleSubtitle (slot), 62, 34, getWidth() - 120, 16, juce::Justification::centredLeft);

        g.setColour (line);
        g.fillRoundedRectangle (62.0f, 55.0f, (float) getWidth() - 130.0f, 2.0f, 1.0f);
        const float fill = selected ? 1.0f : 0.35f;
        g.setColour (selected ? accent : muted.withAlpha (0.4f));
        g.fillRoundedRectangle (62.0f, 55.0f, ((float) getWidth() - 130.0f) * fill, 2.0f, 1.0f);
    }

    void resized() override
    {
        power.setBounds (getWidth() - 74, 14, 28, 28);
        menu.setBounds (getWidth() - 40, 16, 24, 24);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (onSelect != nullptr) onSelect (slot);
        dragStartY = getY();
        dragOffset = e.getEventRelativeTo (getParentComponent()).position.y;
        dragging = false;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 5) return;
        dragging = true;
        const auto parentPos = e.getEventRelativeTo (getParentComponent()).position;
        setTopLeftPosition (getX(), dragStartY + juce::roundToInt (parentPos.y - dragOffset));
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging && onDrop != nullptr)
            onDrop (slot, getY() + getHeight() / 2);
        dragging = false;
    }

    std::function<void (int)> onSelect;
    std::function<void (int, int)> onDrop;

private:
    void showRoutingMenu()
    {
        juce::PopupMenu m;
        m.addSectionHeader ("SIGNAL PATH");
        m.addItem (1, "Main chain", true, currentPath() == acna::RoutePath::main);
        m.addItem (2, "Parallel A", true, currentPath() == acna::RoutePath::parallelA);
        m.addItem (3, "Parallel B", true, currentPath() == acna::RoutePath::parallelB);
        m.addItem (4, "Bypass", true, currentPath() == acna::RoutePath::bypass);
        m.addSeparator();
        m.addItem (5, "Move up");
        m.addItem (6, "Move down");

        juce::Component::SafePointer<ModuleCard> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menu),
            [safe] (int result)
            {
                if (safe == nullptr || result == 0) return;
                switch (result)
                {
                    case 1: safe->processor.setModulePath (safe->slot, acna::RoutePath::main); break;
                    case 2: safe->processor.setModulePath (safe->slot, acna::RoutePath::parallelA); break;
                    case 3: safe->processor.setModulePath (safe->slot, acna::RoutePath::parallelB); break;
                    case 4: safe->processor.setModulePath (safe->slot, acna::RoutePath::bypass); break;
                    case 5: safe->processor.moveModuleToIndex (safe->slot, safe->processor.getModuleOrderIndex (safe->slot) - 1); break;
                    case 6: safe->processor.moveModuleToIndex (safe->slot, safe->processor.getModuleOrderIndex (safe->slot) + 1); break;
                }
            });
    }

    acna::RoutePath currentPath() const
    {
        for (const auto child : processor.getRoutingState())
        {
            if (! child.hasType ("MODULE")) continue;
            if (child.getProperty ("id").toString() == acna::moduleIdFromSlot (slot))
                return acna::pathFromString (child.getProperty ("path", "main").toString());
        }
        return acna::RoutePath::main;
    }

    ACNATemporalAudioProcessor& processor;
    int slot = 0;
    IconButton power, menu;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAttachment;
    bool selected = false;
    bool dragging = false;
    float dragStartY = 0.0f, dragOffset = 0.0f;
};

//==============================================================================
class LaneChip final : public juce::Component
{
public:
    LaneChip (ACNATemporalAudioProcessor& p, int s) : processor (p), slot (s)
    {
        setRepaintsOnMouseActivity (true);
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (isMouseOver() ? panel3.brighter (0.06f) : panel3);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (line);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        drawModuleIcon (g, { 8.0f, r.getCentreY() - 7.0f, 14.0f, 14.0f }, slot, accent);
        g.setColour (ink);
        g.setFont (fnt (10.0f, true));
        g.drawText (acna::moduleNameFromSlot (slot), 28, 0, getWidth() - 32, getHeight(), juce::Justification::centredLeft);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragStartY = getY();
        dragOffset = e.getEventRelativeTo (getParentComponent()).position.y;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto parentPos = e.getEventRelativeTo (getParentComponent()).position;
        setTopLeftPosition (getX(), dragStartY + juce::roundToInt (parentPos.y - dragOffset));
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (onDrop != nullptr)
            onDrop (slot, getY() + getHeight() / 2);
    }

    std::function<void (int, int)> onDrop;

private:
    ACNATemporalAudioProcessor& processor;
    int slot = 0;
    float dragStartY = 0.0f, dragOffset = 0.0f;
};

//==============================================================================
static juce::String shortModuleName (int slot)
{
    switch (slot)
    {
        case 0: return "Spec";
        case 1: return "Time";
        case 2: return "Pitch";
        case 3: return "Freq";
        case 4: return "Beat";
    }
    return {};
}

class RoutingBoard final : public juce::Component
{
public:
    explicit RoutingBoard (ACNATemporalAudioProcessor& p) : processor (p)
    {
        for (int i = 0; i < 5; ++i)
        {
            chips[(size_t) i] = std::make_unique<Chip> (p, i);
            chips[(size_t) i]->onDrop = [this] (int slot, int y) { dropChip (slot, y); };
            addAndMakeVisible (*chips[(size_t) i]);
        }

        styleButton (feedbackToggle);
        feedbackToggle.setClickingTogglesState (true);
        feedbackToggle.onClick = [this]
        {
            auto routing = processor.getRoutingState();
            auto fb = routing.getChildWithName ("FEEDBACK");
            if (fb.isValid())
            {
                fb.setProperty ("enabled", feedbackToggle.getToggleState() ? 1 : 0, nullptr);
                processor.rebuildStructure();
            }
        };
        addAndMakeVisible (feedbackToggle);

        setupSlider (feedbackTime, 10.0, 2000.0, 1.0, " ms");
        feedbackTime.onValueChange = [this]
        {
            auto fb = processor.getRoutingState().getChildWithName ("FEEDBACK");
            if (fb.isValid())
            {
                fb.setProperty ("timeMs", feedbackTime.getValue(), nullptr);
                processor.rebuildStructure();
            }
        };
        addAndMakeVisible (feedbackTime);

        const char* labels[] { "A LEVEL", "A PAN", "B LEVEL", "B PAN" };
        for (int i = 0; i < 4; ++i)
        {
            setupSlider (branchSliders[(size_t) i], i % 2 == 0 ? 0.0 : -1.0, i % 2 == 0 ? 2.0 : 1.0, 0.01, {});
            branchLabels[(size_t) i].setText (labels[i], juce::dontSendNotification);
            branchLabels[(size_t) i].setColour (juce::Label::textColourId, muted);
            branchLabels[(size_t) i].setFont (fnt (9.0f, true));
            addAndMakeVisible (branchLabels[(size_t) i]);
            addAndMakeVisible (branchSliders[(size_t) i]);

            const int branch = i / 2;
            const bool pan = (i % 2) != 0;
            branchSliders[(size_t) i].onValueChange = [this, branch, pan, i]
            {
                auto routing = processor.getRoutingState();
                for (auto child : routing)
                {
                    if (! child.hasType ("BRANCH")) continue;
                    if ((int) child.getProperty ("index", 0) != branch) continue;
                    child.setProperty (pan ? "pan" : "gain", branchSliders[(size_t) i].getValue(), nullptr);
                    processor.rebuildStructure();
                    break;
                }
            };
        }

        refresh();
    }

    void refresh()
    {
        std::array<int, 3> counts { 0, 0, 0 };

        for (int slot = 0; slot < 5; ++slot)
        {
            acna::RoutePath path = acna::RoutePath::main;
            for (const auto child : processor.getRoutingState())
                if (child.hasType ("MODULE") && child.getProperty ("id").toString() == acna::moduleIdFromSlot (slot))
                    path = acna::pathFromString (child.getProperty ("path", "main").toString());

            auto& chip = *chips[(size_t) slot];
            chip.setVisible (path != acna::RoutePath::bypass);

            const int lane = path == acna::RoutePath::parallelA ? 1 : path == acna::RoutePath::parallelB ? 2 : 0;
            const int index = counts[(size_t) lane]++;
            chip.setBounds (laneX + 8 + index * (chipW + 4), laneY[lane] + 28, chipW, chipH);
        }

        const auto routing = processor.getRoutingState();
        const auto fb = routing.getChildWithName ("FEEDBACK");
        feedbackToggle.setToggleState (fb.isValid() && (int) fb.getProperty ("enabled", 0) != 0, juce::dontSendNotification);
        if (fb.isValid())
            feedbackTime.setValue ((double) fb.getProperty ("timeMs", 350.0), juce::dontSendNotification);

        for (const auto child : routing)
        {
            if (! child.hasType ("BRANCH")) continue;
            const int branch = juce::jlimit (0, 1, (int) child.getProperty ("index", 0));
            branchSliders[(size_t) (branch * 2)].setValue ((double) child.getProperty ("gain", 1.0), juce::dontSendNotification);
            branchSliders[(size_t) (branch * 2 + 1)].setValue ((double) child.getProperty ("pan", 0.0), juce::dontSendNotification);
        }

        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        sectionLabel (g, getLocalBounds().removeFromTop (20), "SIGNAL FLOW");
        const char* names[] { "MAIN CHAIN", "PARALLEL A", "PARALLEL B" };

        for (int i = 0; i < 3; ++i)
        {
            juce::Rectangle<float> lane ((float) laneX, (float) laneY[i], (float) getWidth() - laneX - 14.0f, 54.0f);
            g.setColour (panel2);
            g.fillRoundedRectangle (lane, 7.0f);
            g.setColour (i == 0 ? accent.withAlpha (0.20f) : lineSoft);
            g.drawRoundedRectangle (lane, 7.0f, 1.0f);
            g.setColour (i == 0 ? accent : muted);
            g.setFont (fnt (8.5f, true));
            g.drawText (names[i], (int) lane.getX() + 8, (int) lane.getY() + 7, 120, 12, juce::Justification::centredLeft);

            g.setColour (lineSoft);
            g.fillRoundedRectangle (lane.getX() + 10.0f, lane.getBottom() - 10.0f, lane.getWidth() - 20.0f, 1.5f, 1.0f);
            if (i == 0)
            {
                g.setColour (accent.withAlpha (0.5f));
                g.fillRoundedRectangle (lane.getX() + 10.0f, lane.getBottom() - 10.0f,
                                        (lane.getWidth() - 20.0f) * 0.65f, 1.5f, 1.0f);
            }
        }

        g.setColour (muted);
        g.setFont (fnt (8.0f));
        g.drawText ("DRAG MODULES BETWEEN LANES", (int) laneX + 6, laneY[2] + 60, getWidth() - laneX - 12, 14,
                    juce::Justification::centredLeft);
    }

    void resized() override
    {
        feedbackToggle.setBounds (14, getHeight() - 142, getWidth() - 28, 26);
        feedbackTime.setBounds (76, getHeight() - 110, getWidth() - 90, 22);
        for (int i = 0; i < 4; ++i)
        {
            const int col = i % 2;
            const int row = i / 2;
            const int w = (getWidth() - 28) / 2;
            branchLabels[(size_t) i].setBounds (14 + col * w, getHeight() - 82 + row * 34, w, 12);
            branchSliders[(size_t) i].setBounds (14 + col * w, getHeight() - 72 + row * 34, w - 6, 18);
        }
    }

private:
    class Chip final : public juce::Component
    {
    public:
        Chip (ACNATemporalAudioProcessor&, int s) : slot (s) { setRepaintsOnMouseActivity (true); }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (isMouseOver() ? panel3.brighter (0.07f) : panel3);
            g.fillRoundedRectangle (r, 6.0f);
            g.setColour (line);
            g.drawRoundedRectangle (r, 6.0f, 1.0f);
            drawModuleIcon (g, { 5.0f, r.getCentreY() - 6.0f, 12.0f, 12.0f }, slot, accent);
            g.setColour (ink);
            g.setFont (fnt (9.0f, true));
            g.drawText (shortModuleName (slot), 22, 0, getWidth() - 24, getHeight(), juce::Justification::centredLeft);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            startY = getY();
            offset = e.getEventRelativeTo (getParentComponent()).position.y;
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            const auto p = e.getEventRelativeTo (getParentComponent()).position;
            setTopLeftPosition (getX(), startY + juce::roundToInt (p.y - offset));
        }
        void mouseUp (const juce::MouseEvent&) override
        {
            if (onDrop != nullptr) onDrop (slot, getY() + getHeight() / 2);
        }

        std::function<void (int, int)> onDrop;
        const int slot;
        float startY = 0.0f, offset = 0.0f;
    };

    void dropChip (int slot, int y)
    {
        int lane = 0;
        if (y > laneY[1] + 10) lane = 1;
        if (y > laneY[2] + 10) lane = 2;

        const auto path = lane == 0 ? acna::RoutePath::main
                        : lane == 1 ? acna::RoutePath::parallelA
                                    : acna::RoutePath::parallelB;
        processor.setModulePath (slot, path);
        refresh();
    }

    static void styleButton (juce::TextButton& b)
    {
        b.setClickingTogglesState (true);
    }

    static void setupSlider (juce::Slider& s, double lo, double hi, double step, const juce::String& suffix)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 54, 16);
        s.setRange (lo, hi, step);
        if (suffix.isNotEmpty()) s.setTextValueSuffix (suffix);
        s.setColour (juce::Slider::textBoxTextColourId, ink);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setNumDecimalPlacesToDisplay (1);
    }

    static constexpr int laneX = 12;
    static constexpr int laneY[3] { 26, 92, 158 };
    static constexpr int chipW = 58;
    static constexpr int chipH = 22;

    ACNATemporalAudioProcessor& processor;
    std::array<std::unique_ptr<Chip>, 5> chips;
    juce::TextButton feedbackToggle { "FEEDBACK EDGE" };
    juce::Slider feedbackTime;
    std::array<juce::Slider, 4> branchSliders;
    std::array<juce::Label, 4> branchLabels;
};

//==============================================================================
class RackPanel final : public juce::Component
{
public:
    explicit RackPanel (ACNATemporalAudioProcessor& p) : processor (p)
    {
        for (auto* b : { &rackTab, &routingTab, &presetsTab })
        {
            b->setClickingTogglesState (true);
            b->setRadioGroupId (9001);
            addAndMakeVisible (*b);
        }
        rackTab.setToggleState (true, juce::dontSendNotification);
        rackTab.onClick = [this] { setView (0); };
        routingTab.onClick = [this] { setView (1); };
        presetsTab.onClick = [this] { setView (2); };

        chainMode.addItem ("Hybrid", 1);
        chainMode.addItem ("Serial", 2);
        chainMode.setSelectedId (1, juce::dontSendNotification);
        chainMode.onChange = [this]
        {
            if (chainMode.getSelectedId() != 2)
                return;
            auto routing = processor.getRoutingState();
            for (auto child : routing)
                if (child.hasType ("MODULE"))
                    child.setProperty ("path", "main", nullptr);
            processor.rebuildStructure();
            refresh();
        };
        addAndMakeVisible (chainMode);

        for (int i = 0; i < 5; ++i)
        {
            cards[(size_t) i] = std::make_unique<ModuleCard> (processor, i);
            cards[(size_t) i]->onSelect = [this] (int slot)
            {
                selectedSlot = slot;
                refresh();
                if (onSelectModule) onSelectModule (slot);
            };
            cards[(size_t) i]->onDrop = [this] (int slot, int y) { dropCard (slot, y); };
            addAndMakeVisible (*cards[(size_t) i]);
        }

        board = std::make_unique<RoutingBoard> (processor);
        addChildComponent (*board);

        addModule.setButtonText ("+  ADD MODULE");
        addModule.onClick = [this] { showAddMenu(); };
        addAndMakeVisible (addModule);

        savePresetButton.onClick = [this] { savePreset(); };
        refreshPresetsButton.onClick = [this] { refreshPresets(); };
        deletePresetButton.onClick = [this] { deletePreset(); };
        addChildComponent (savePresetButton);
        addChildComponent (refreshPresetsButton);
        addChildComponent (deletePresetButton);

        presetViewport.setViewedComponent (&presetList, false);
        presetViewport.setScrollBarsShown (true, false);
        addChildComponent (presetViewport);

        refreshPresets();

        refresh();
        setView (0);
    }

    void setSelectedSlot (int slot) { selectedSlot = slot; refresh(); }

    std::function<void (int)> onSelectModule;
    std::function<void()> onPresetLoaded;
    std::function<void()> onPresetsChanged;

    void refresh()
    {
        chainMode.setSelectedId (allMain() ? 2 : 1, juce::dontSendNotification);

        for (int slot = 0; slot < 5; ++slot)
        {
            cards[(size_t) slot]->setSelected (slot == selectedSlot);
            cards[(size_t) slot]->refresh();
        }

        if (board != nullptr) board->refresh();
        resized();
    }

    void setView (int view)
    {
        currentView = view;
        for (auto& card : cards) card->setVisible (view == 0);
        board->setVisible (view == 1);
        savePresetButton.setVisible (view == 2);
        refreshPresetsButton.setVisible (view == 2);
        deletePresetButton.setVisible (view == 2);
        presetViewport.setVisible (view == 2);
        chainMode.setVisible (view == 0);
        addModule.setVisible (view == 0);
        if (view == 2) refreshPresets();
        resized();
    }

    void paint (juce::Graphics& g) override
    {
        panelBackground (g, getLocalBounds().toFloat());
        g.setColour (line);
        g.drawHorizontalLine (38, 14.0f, (float) getWidth() - 14.0f);

        g.setColour (muted);
        g.setFont (fnt (9.0f, true));
        g.drawText ("PROCESSING CHAIN", 16, 44, 150, 14, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto tabs = r.removeFromTop (38).reduced (12, 7);
        const int tw = tabs.getWidth() / 3;
        rackTab.setBounds (tabs.removeFromLeft (tw));
        routingTab.setBounds (tabs.removeFromLeft (tw));
        presetsTab.setBounds (tabs);

        r.removeFromTop (20);
        if (currentView == 0)
        {
            chainMode.setBounds (r.removeFromTop (24).withTrimmedLeft (14).withTrimmedRight (14));
            r.removeFromTop (8);
            addModule.setBounds (r.removeFromBottom (32).reduced (14, 0));
            r.removeFromBottom (8);
            cardsTop = r.getY();
            cardsBottom = r.getBottom();
            relayoutCards();
        }
        else if (currentView == 1)
        {
            board->setBounds (r.reduced (10, 4));
        }
        else
        {
            auto top = r.removeFromTop (28);
            savePresetButton.setBounds (top.removeFromLeft (106).reduced (2));
            refreshPresetsButton.setBounds (top.removeFromLeft (78).reduced (2));
            deletePresetButton.setBounds (top.removeFromLeft (70).reduced (2));
            r.removeFromTop (6);
            presetViewport.setBounds (r.reduced (14, 4));
            layoutPresetRows();
        }
    }

private:
    bool allMain() const
    {
        for (const auto child : processor.getRoutingState())
            if (child.hasType ("MODULE") && child.getProperty ("path").toString() != "main")
                return false;
        return true;
    }

    void relayoutCards()
    {
        std::array<int, 5> order {};
        for (int slot = 0; slot < 5; ++slot)
        {
            const int index = juce::jlimit (0, 4, processor.getModuleOrderIndex (slot));
            order[(size_t) index] = slot;
        }

        const int gap = 6;
        const int height = cardHeight();
        int y = cardsTop;
        for (int i = 0; i < 5; ++i)
        {
            cards[(size_t) order[(size_t) i]]->setBounds (14, y, getWidth() - 28, height);
            y += height + gap;
        }
    }

    int cardHeight() const
    {
        const int available = juce::jmax (0, cardsBottom - cardsTop);
        return juce::jlimit (46, 74, (available - 4 * 6) / 5);
    }

    void dropCard (int slot, int centreY)
    {
        const int height = cardHeight() + 6;
        const int index = juce::jlimit (0, 4, (centreY - cardsTop) / juce::jmax (1, height));
        processor.moveModuleToIndex (slot, index);
        relayoutCards();
    }

    void refreshPresets()
    {
        presetRows.clear();
        presetList.removeAllChildren();
        presetFiles.clear();

        auto folder = presetFolder();
        folder.createDirectory();
        auto files = folder.findChildFiles (juce::File::findFiles, false, "*.xml");
        files.sort();

        for (const auto& file : files)
        {
            presetFiles.push_back (file);
            const int index = (int) presetFiles.size() - 1;

            auto button = std::make_unique<juce::TextButton> (file.getFileNameWithoutExtension());
            button->setColour (juce::TextButton::buttonColourId, panel2);
            button->setColour (juce::TextButton::textColourOffId, ink);
            button->onClick = [this, index] { loadPreset (index); };
            presetList.addAndMakeVisible (*button);
            presetRows.push_back (std::move (button));
        }

        selectedPreset = -1;
        layoutPresetRows();
    }

    void layoutPresetRows()
    {
        if (presetViewport.getWidth() <= 0)
            return;

        presetList.setSize (juce::jmax (100, presetViewport.getWidth() - 10),
                            juce::jmax (presetViewport.getHeight(), (int) presetRows.size() * 28 + 4));

        for (int i = 0; i < (int) presetRows.size(); ++i)
            presetRows[(size_t) i]->setBounds (0, i * 28 + 2, presetList.getWidth(), 26);
    }

    void loadPreset (int index)
    {
        if (index < 0 || index >= (int) presetFiles.size())
            return;

        if (auto xml = juce::XmlDocument::parse (presetFiles[(size_t) index]))
        {
            juce::MemoryBlock block;
            juce::AudioProcessor::copyXmlToBinary (*xml, block);
            processor.setStateInformation (block.getData(), (int) block.getSize());
            selectedPreset = index;
            if (onPresetLoaded) onPresetLoaded();
        }
    }

    void savePreset()
    {
        auto folder = presetFolder();
        folder.createDirectory();

        juce::MemoryBlock block;
        processor.getStateInformation (block);
        if (auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize()))
        {
            const int index = folder.getNumberOfChildFiles (juce::File::findFiles, "*.xml") + 1;
            xml->writeTo (folder.getChildFile ("Preset " + juce::String (index) + ".xml"));
        }

        refreshPresets();
        if (onPresetsChanged) onPresetsChanged();
    }

    void deletePreset()
    {
        if (selectedPreset < 0 || selectedPreset >= (int) presetFiles.size())
            return;

        presetFiles[(size_t) selectedPreset].deleteFile();
        refreshPresets();
        if (onPresetsChanged) onPresetsChanged();
    }

    void showAddMenu()    {
        juce::PopupMenu menu;
        for (int i = 0; i < 5; ++i)
        {
            const bool on = processor.parameters.getRawParameterValue ("mod" + juce::String (i) + "_on")->load() > 0.5f;
            menu.addItem (i + 1, acna::moduleNameFromSlot (i), true, on);
        }

        juce::Component::SafePointer<RackPanel> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addModule),
            [safe] (int result)
            {
                if (safe == nullptr || result == 0) return;
                const juce::String id = "mod" + juce::String (result - 1) + "_on";
                if (auto* p = safe->processor.parameters.getParameter (id))
                    p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f);
                safe->refresh();
            });
    }

    ACNATemporalAudioProcessor& processor;
    juce::TextButton rackTab { "RACK" }, routingTab { "ROUTING" }, presetsTab { "PRESETS" };
    juce::ComboBox chainMode;
    std::array<std::unique_ptr<ModuleCard>, 5> cards;
    std::unique_ptr<RoutingBoard> board;
    juce::TextButton addModule;
    juce::Component presetList;
    juce::Viewport presetViewport;
    juce::TextButton savePresetButton { "SAVE CURRENT" }, refreshPresetsButton { "REFRESH" }, deletePresetButton { "DELETE" };
    std::vector<std::unique_ptr<juce::TextButton>> presetRows;
    std::vector<juce::File> presetFiles;
    int selectedPreset = -1;
    int selectedSlot = 0;
    int currentView = 0;
    int cardsTop = 0;
    int cardsBottom = 0;
};

//==============================================================================
class ModuleEditorPanel final : public juce::Component
{
public:
    explicit ModuleEditorPanel (ACNATemporalAudioProcessor& p) : processor (p), spectrum (p)
    {
        addAndMakeVisible (content);
        addAndMakeVisible (headerPower);
        addAndMakeVisible (headerMenu);
        addAndMakeVisible (prevButton);
        addAndMakeVisible (nextButton);

        headerPower.painter = [] (juce::Graphics& g, juce::Rectangle<float> r, bool hot)
        {
            auto c = r.getCentre();
            const float radius = juce::jmin (r.getWidth(), r.getHeight()) * 0.27f;
            g.setColour (hot ? accent : muted);
            g.drawEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f, 1.5f);
            g.drawLine (c.x, c.y - radius * 0.9f, c.x, c.y, 1.5f);
            g.fillEllipse (c.x - 1.8f, c.y - 1.8f, 3.6f, 3.6f);
        };
        headerPower.setClickingTogglesState (true);

        headerMenu.painter = [] (juce::Graphics& g, juce::Rectangle<float> r, bool hot)
        {
            g.setColour (hot ? ink : muted);
            const float cy = r.getCentreY();
            for (int i = -1; i <= 1; ++i)
                g.fillEllipse (r.getCentreX() + (float) i * 5.0f - 1.5f, cy - 1.5f, 3.0f, 3.0f);
        };
        headerMenu.onClick = [this] { showModuleMenu(); };

        prevButton.onClick = [this] { stepModule (-1); };
        nextButton.onClick = [this] { stepModule (1); };

        addAndMakeVisible (spectrum);
        setModule (0);
    }

    void setModule (int slotIndex)
    {
        slot = juce::jlimit (0, 4, slotIndex);
        rebuild();
        updatePowerAttachment();
        repaint();
    }

    std::function<void (int)> onSelectModule;
    std::function<void (const juce::String&, int)> onModulationAssigned;
    std::function<void (const juce::String&, int)> onModulationToggled;
    std::function<void (const juce::String&)> onModulationCleared;

    void paint (juce::Graphics& g) override
    {
        panelBackground (g, getLocalBounds().toFloat());

        drawModuleIcon (g, { 16.0f, 14.0f, 22.0f, 22.0f }, slot, accent);
        g.setColour (ink);
        g.setFont (fnt (19.0f, true));
        g.drawText (acna::moduleNameFromSlot (slot), 48, 8, getWidth() - 220, 26, juce::Justification::centredLeft);
        g.setColour (muted);
        g.setFont (fnt (9.0f, true));
        g.drawText (moduleSubtitle (slot).toUpperCase(), 49, 30, getWidth() - 220, 14, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto header = r.removeFromTop (48);
        prevButton.setBounds (header.getRight() - 180, 14, 24, 24);
        nextButton.setBounds (header.getRight() - 152, 14, 24, 24);
        headerPower.setBounds (header.getRight() - 108, 12, 28, 28);
        headerMenu.setBounds (header.getRight() - 66, 14, 24, 24);
        content.setBounds (r.reduced (12, 6));
        layoutContent();
    }

private:
    struct RailItem
    {
        juce::Label* label = nullptr;
        juce::Component* control = nullptr;
        int height = 40;
    };

    void clearDynamic()
    {
        sliderAttachments.clear();
        comboAttachments.clear();
        buttonAttachments.clear();
        mixAttachment.reset();
        powerAttachment.reset();

        owned.clear();
        knobs.clear();
        railKnobs.clear();
        railItems.clear();
        stereoButtons.clear();
        mixSlider = nullptr;
        mixLabel = nullptr;
    }

    void rebuild()
    {
        clearDynamic();
        content.removeAllChildren();
        content.addAndMakeVisible (spectrum);

        const auto addKnob = [this] (const juce::String& caption, const juce::String& id,
                                     const juce::String& suffix, int decimals, bool percent)
        {
            auto knob = std::make_unique<ValueKnob> (caption);
            knob->setParamId (id);
            knob->modulationDepth = [this, id] { return processor.getModulationDepth (id); };
            knob->modulationLabel = [this, id] { return processor.getModulationSummary (id); };
            knob->onContextMenu = [this, id, target = knob.get()] { showModulationMenu (id, target); };
            knob->onModulationDropped = [this] (const juce::String& parameter, int source)
            {
                if (onModulationAssigned) onModulationAssigned (parameter, source);
            };
            content.addAndMakeVisible (*knob);
            auto attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
                processor.parameters, id, knob->getSlider());
            auto& s = knob->getSlider();
            formatSlider (s, suffix, decimals, percent);
            knobs.push_back (knob.get());
            sliderAttachments.push_back (std::move (attachment));
            owned.push_back (std::move (knob));
        };

        const auto addRailCombo = [this] (const juce::String& caption, const juce::String& id)
        {
            auto* parameter = processor.parameters.getParameter (id);
            auto* choice = dynamic_cast<juce::AudioParameterChoice*> (parameter);
            if (choice == nullptr) return;

            auto label = std::make_unique<juce::Label>();
            label->setText (caption, juce::dontSendNotification);
            label->setColour (juce::Label::textColourId, muted);
            label->setFont (fnt (8.5f, true));
            content.addAndMakeVisible (*label);

            auto box = std::make_unique<juce::ComboBox>();
            int itemId = 1;
            for (const auto& text : choice->choices)
                box->addItem (text, itemId++);
            box->setSelectedItemIndex (choice->getIndex(), juce::dontSendNotification);
            content.addAndMakeVisible (*box);

            auto attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
                processor.parameters, id, *box);
            comboAttachments.push_back (std::move (attachment));

            railItems.push_back ({ label.get(), box.get(), 36 });
            owned.push_back (std::move (label));
            owned.push_back (std::move (box));
        };

        const auto addRailKnob = [this, &addKnob] (const juce::String& caption, const juce::String& id,
                                                   const juce::String& suffix, int decimals, bool percent)
        {
            const size_t before = owned.size();
            addKnob (caption, id, suffix, decimals, percent);
            if (owned.size() > before)
            {
                auto* knob = knobs.back();
                knobs.pop_back();
                railKnobs.push_back (knob);
                railItems.push_back ({ nullptr, knob, 60 });
            }
        };

        const auto addRailToggle = [this] (const juce::String& text, const juce::String& id)
        {
            auto button = std::make_unique<juce::TextButton> (text);
            button->setClickingTogglesState (true);
            content.addAndMakeVisible (*button);
            auto attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
                processor.parameters, id, *button);
            buttonAttachments.push_back (std::move (attachment));
            railItems.push_back ({ nullptr, button.get(), 26 });
            owned.push_back (std::move (button));
        };

        const auto addMix = [this] (const juce::String& id, const juce::String& caption)
        {
            auto label = std::make_unique<juce::Label>();
            label->setText (caption, juce::dontSendNotification);
            label->setColour (juce::Label::textColourId, muted);
            label->setFont (fnt (8.5f, true));
            content.addAndMakeVisible (*label);
            mixLabel = label.get();
            owned.push_back (std::move (label));

            auto slider = std::make_unique<juce::Slider>();
            slider->setSliderStyle (juce::Slider::LinearHorizontal);
            slider->setTextBoxStyle (juce::Slider::TextBoxRight, false, 54, 18);
            slider->setColour (juce::Slider::textBoxTextColourId, ink);
            content.addAndMakeVisible (*slider);
            mixSlider = slider.get();
            mixAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
                processor.parameters, id, *slider);
            formatSlider (*slider, {}, 0, true);
            owned.push_back (std::move (slider));
        };

        switch (slot)
        {
            case 0:
                addRailCombo ("MODE", "spectral_mode");
                addRailCombo ("FFT SIZE", "spectral_fft");
                addRailKnob ("BANDS", "spectral_bands", {}, 0, false);
                addRailKnob ("COLOR", "spectral_color", {}, 2, false);
                addRailToggle ("FREEZE BANDS", "spectral_freeze");
                addKnob ("DELAY", "spectral_time", " ms", 0, false);
                addKnob ("FEEDBACK", "spectral_feedback", {}, 0, true);
                addKnob ("SPREAD", "spectral_spread", {}, 2, false);
                addKnob ("DIFFUSION", "spectral_diffusion", {}, 0, true);
                addKnob ("BLUR", "spectral_blur", {}, 0, true);
                addKnob ("SHIFT", "spectral_shift", " st", 2, false);
                addMix ("spectral_mix", "MIX");
                addStereoButtons();
                break;

            case 1:
                addRailCombo ("MODE", "timestop_mode");
                addKnob ("BUFFER", "timestop_buffer", {}, 2, true);
                addKnob ("GRAIN", "timestop_grain", " ms", 0, false);
                addKnob ("DECAY", "timestop_decay", {}, 0, true);
                addMix ("freeze_mix", "MIX");
                break;

            case 2:
                addRailCombo ("MODE", "pitch_mode");
                addKnob ("SEMITONES", "pitch_semitones", " st", 1, false);
                addKnob ("CENTS", "pitch_cents", " ct", 0, false);
                addKnob ("FORMANT", "pitch_formant", " st", 1, false);
                addMix ("pitch_mix", "MIX");
                break;

            case 3:
                addRailCombo ("MODE", "frequency_mode");
                addKnob ("SHIFT", "frequency_hz", " Hz", 0, false);
                addKnob ("FEEDBACK", "frequency_feedback", {}, 0, true);
                addMix ("frequency_mix", "MIX");
                break;

            case 4:
                addRailCombo ("STUTTER", "repeat_stutter");
                addRailToggle ("TRANSIENT", "repeat_transient");
                addKnob ("DIVISION", "repeat_division", {}, 0, false);
                addKnob ("SWING", "repeat_swing", {}, 0, true);
                addKnob ("PROB", "repeat_probability", {}, 0, true);
                addMix ("repeat_mix", "MIX");
                break;
        }

        resized();
    }

    void addStereoButtons()
    {
        const char* names[] { "STEREO", "MID", "SIDE" };
        for (int i = 0; i < 3; ++i)
        {
            auto button = std::make_unique<juce::TextButton> (names[i]);
            button->setClickingTogglesState (true);
            button->setRadioGroupId (7000 + slot);
            button->onClick = [this, i]
            {
                if (auto* parameter = processor.parameters.getParameter ("spectral_stereo"))
                {
                    const auto range = parameter->getNormalisableRange();
                    parameter->setValueNotifyingHost (range.convertTo0to1 ((float) i));
                }
                updateStereoButtons();
            };
            content.addAndMakeVisible (*button);
            stereoButtons.push_back (button.get());
            owned.push_back (std::move (button));
        }
        updateStereoButtons();
    }

    void updateStereoButtons()
    {
        if (stereoButtons.empty())
            return;

        int index = 0;
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (processor.parameters.getParameter ("spectral_stereo")))
            index = choice->getIndex();

        for (int i = 0; i < (int) stereoButtons.size(); ++i)
            stereoButtons[(size_t) i]->setToggleState (i == index, juce::dontSendNotification);
    }

    void layoutContent()
    {
        auto r = content.getLocalBounds();
        if (r.isEmpty()) return;

        auto bottom = r.removeFromBottom (34);
        auto knobRow = r.removeFromBottom (juce::jmax (100, juce::jmin (140, r.getHeight() / 3)));
        r.removeFromBottom (6);

        auto rail = r.removeFromRight (156);
        spectrum.setBounds (r.withTrimmedRight (8));

        int y = rail.getY();
        for (auto& item : railItems)
        {
            if (item.label != nullptr)
            {
                item.label->setBounds (rail.getX(), y, rail.getWidth(), 12);
                y += 12;
                item.control->setBounds (rail.getX(), y, rail.getWidth(), item.height - 12);
                y += item.height - 12 + 4;
            }
            else
            {
                item.control->setBounds (rail.getX(), y, rail.getWidth(), item.height);
                y += item.height + 4;
            }
        }

        const int count = (int) knobs.size();
        if (count > 0)
        {
            const int width = knobRow.getWidth() / count;
            for (int i = 0; i < count; ++i)
                knobs[(size_t) i]->setBounds (knobRow.getX() + i * width, knobRow.getY(), width, knobRow.getHeight());
        }

        if (mixSlider != nullptr)
        {
            mixLabel->setBounds (bottom.getX(), bottom.getY(), 40, bottom.getHeight());
            mixSlider->setBounds (bottom.getX() + 42, bottom.getY(), bottom.getWidth() - 250, bottom.getHeight());
        }

        if (! stereoButtons.empty())
        {
            const int w = 58;
            int x = bottom.getRight() - w * 3 - 4;
            for (auto* b : stereoButtons)
            {
                b->setBounds (x, bottom.getY() + 2, w, bottom.getHeight() - 4);
                x += w + 2;
            }
        }
    }

    void showModulationMenu (const juce::String& parameterId, juce::Component* target)
    {
        const int index = processor.parameterRegistry.indexFor (parameterId);
        const auto title = index >= 0 ? processor.parameterRegistry.nameFor (index) : parameterId;

        juce::PopupMenu menu;
        menu.addSectionHeader ("MODULATE " + title.toUpperCase());
        for (int source = 0; source < acna::numModSources; ++source)
            menu.addItem (source + 1, acna::modSourceName (source), true,
                          processor.hasModulationRoute (source, parameterId));
        menu.addSeparator();
        menu.addItem (100, "Remove all modulation", true,
                      processor.getModulationSummary (parameterId).isNotEmpty());

        juce::Component::SafePointer<ModuleEditorPanel> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target),
            [safe, parameterId] (int result)
            {
                if (safe == nullptr || result == 0)
                    return;

                if (result == 100)
                {
                    if (safe->onModulationCleared) safe->onModulationCleared (parameterId);
                }
                else if (safe->onModulationToggled)
                {
                    safe->onModulationToggled (parameterId, result - 1);
                }
            });
    }

    void updatePowerAttachment()
    {
        powerAttachment.reset();        headerPower.setToggleState (
            processor.parameters.getRawParameterValue ("mod" + juce::String (slot) + "_on")->load() > 0.5f,
            juce::dontSendNotification);
        powerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            processor.parameters, "mod" + juce::String (slot) + "_on", headerPower);
    }

    void stepModule (int delta)
    {
        const int index = processor.getModuleOrderIndex (slot);
        if (index < 0) return;
        std::array<int, 5> order {};
        for (int s = 0; s < 5; ++s)
            order[(size_t) juce::jlimit (0, 4, processor.getModuleOrderIndex (s))] = s;
        const int next = juce::jlimit (0, 4, index + delta);
        if (onSelectModule) onSelectModule (order[(size_t) next]);
    }

    void showModuleMenu()
    {
        juce::PopupMenu menu;
        menu.addSectionHeader ("SIGNAL PATH");
        menu.addItem (1, "Main chain");
        menu.addItem (2, "Parallel A");
        menu.addItem (3, "Parallel B");
        menu.addItem (4, "Bypass");

        juce::Component::SafePointer<ModuleEditorPanel> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&headerMenu),
            [safe] (int result)
            {
                if (safe == nullptr || result == 0) return;
                const auto path = result == 2 ? acna::RoutePath::parallelA
                                : result == 3 ? acna::RoutePath::parallelB
                                : result == 4 ? acna::RoutePath::bypass
                                              : acna::RoutePath::main;
                safe->processor.setModulePath (safe->slot, path);
            });
    }

    ACNATemporalAudioProcessor& processor;
    int slot = 0;
    juce::Component content;
    SpectrumDisplay spectrum;
    IconButton headerPower, headerMenu;
    GlyphButton prevButton { GlyphButton::Icon::prev, "Previous module" },
                nextButton { GlyphButton::Icon::next, "Next module" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAttachment;

    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<ValueKnob*> knobs;
    std::vector<ValueKnob*> railKnobs;
    std::vector<RailItem> railItems;
    std::vector<juce::TextButton*> stereoButtons;

    juce::Slider* mixSlider = nullptr;
    juce::Label* mixLabel = nullptr;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAttachment;

    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAttachments;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonAttachments;
};

//==============================================================================
class MasterPanel final : public juce::Component
{
public:
    std::function<void (const juce::String&, int)> onModulationAssigned;
    std::function<void (const juce::String&, int)> onModulationToggled;
    std::function<void (const juce::String&)> onModulationCleared;

    explicit MasterPanel (ACNATemporalAudioProcessor& p)
        : processor (p),
          meterL ([ptr = &p] { return ptr->getOutputMeter (0); }),
          meterR ([ptr = &p] { return ptr->getOutputMeter (1); })
    {
        addKnob (input, "INPUT", "input_gain", " dB", 1, false);
        addKnob (output, "OUTPUT", "output_gain", " dB", 1, false);
        addKnob (feedback, "FEEDBACK", "global_feedback", {}, 0, true);
        addKnob (mix, "MIX", "global_mix", {}, 0, true);
        addKnob (width, "WIDTH", "width", {}, 0, true);
        addKnob (ceiling, "CEILING", "limiter_ceiling", " dB", 1, false);
        addKnob (attack, "ATTACK", "limiter_attack", " ms", 1, false);
        addKnob (release, "RELEASE", "limiter_release", " ms", 0, false);

        addAndMakeVisible (meterL);
        addAndMakeVisible (meterR);

        freeze.setClickingTogglesState (true);
        limiter.setClickingTogglesState (true);
        addAndMakeVisible (freeze);
        addAndMakeVisible (limiter);
        freezeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            processor.parameters, "freeze", freeze);
        limiterAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            processor.parameters, "limiter_on", limiter);
    }

    void paint (juce::Graphics& g) override
    {
        panelBackground (g, getLocalBounds().toFloat());
        g.setColour (muted);
        g.setFont (fnt (9.5f, true));
        g.drawText ("MASTER", 16, 10, 200, 16, juce::Justification::centredLeft);
        auto limiterBox = getLocalBounds().toFloat().removeFromBottom (160.0f).reduced (12.0f, 8.0f);
        g.setColour (panel2);
        g.fillRoundedRectangle (limiterBox, 8.0f);
        g.setColour (line);
        g.drawRoundedRectangle (limiterBox, 8.0f, 1.0f);
        g.setColour (muted);
        g.setFont (fnt (8.5f, true));
        g.drawText ("LIMITER", (int) limiterBox.getX() + 10, (int) limiterBox.getY() + 6, 100, 12, juce::Justification::centredLeft);

        // gain reduction strip
        g.setColour (lineSoft);
        g.fillRoundedRectangle (limiterBox.getRight() - 14.0f, limiterBox.getY() + 30.0f, 4.0f, limiterBox.getHeight() - 40.0f, 2.0f);
        g.setColour (accent.withAlpha (0.7f));
        g.fillRoundedRectangle (limiterBox.getRight() - 14.0f, limiterBox.getY() + 30.0f, 4.0f, (limiterBox.getHeight() - 40.0f) * 0.55f, 2.0f);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 10);
        r.removeFromTop (22);
        auto meters = r.removeFromRight (34);

        auto io = r.removeFromTop (88);
        const int half = io.getWidth() / 2;
        input.setBounds (io.getX(), io.getY(), half - 4, io.getHeight());
        output.setBounds (io.getX() + half + 4, io.getY(), half - 4, io.getHeight());
        meterL.setBounds (meters.removeFromLeft (14).reduced (2, 0));
        meters.removeFromLeft (2);
        meterR.setBounds (meters.removeFromLeft (14).reduced (2, 0));

        r.removeFromTop (6);
        auto row2 = r.removeFromTop (64);
        feedback.setBounds (row2.removeFromLeft (half - 4));
        freeze.setBounds (row2.withTrimmedRight (4).withTrimmedTop (12).withHeight (30));

        auto row3 = r.removeFromTop (64);
        auto mixArea = row3.removeFromLeft (half - 4);
        mix.setBounds (mixArea);
        width.setBounds (row3.withTrimmedLeft (8).withTrimmedRight (4));

        auto limiterBox = getLocalBounds().removeFromBottom (160).reduced (12, 8);
        limiterBox.removeFromTop (24);
        limiter.setBounds (limiterBox.removeFromRight (64).removeFromTop (24));
        const int w = limiterBox.getWidth() / 3;
        ceiling.setBounds (limiterBox.getX(), limiterBox.getY(), w, 90);
        attack.setBounds (limiterBox.getX() + w, limiterBox.getY(), w, 90);
        release.setBounds (limiterBox.getX() + w * 2, limiterBox.getY(), w, 90);
    }

private:
    void showModulationMenu (const juce::String& parameterId, juce::Component* target)
    {
        const int index = processor.parameterRegistry.indexFor (parameterId);
        const auto title = index >= 0 ? processor.parameterRegistry.nameFor (index) : parameterId;

        juce::PopupMenu menu;
        menu.addSectionHeader ("MODULATE " + title.toUpperCase());
        for (int source = 0; source < acna::numModSources; ++source)
            menu.addItem (source + 1, acna::modSourceName (source), true,
                          processor.hasModulationRoute (source, parameterId));
        menu.addSeparator();
        menu.addItem (100, "Remove all modulation", true,
                      processor.getModulationSummary (parameterId).isNotEmpty());

        juce::Component::SafePointer<MasterPanel> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target),
            [safe, parameterId] (int result)
            {
                if (safe == nullptr || result == 0)
                    return;

                if (result == 100)
                {
                    if (safe->onModulationCleared) safe->onModulationCleared (parameterId);
                }
                else if (safe->onModulationToggled)
                {
                    safe->onModulationToggled (parameterId, result - 1);
                }
            });
    }

    void addKnob (ValueKnob& knob, const juce::String& caption, const juce::String& id,
                  const juce::String& suffix, int decimals, bool percent)
    {
        knob.setCaption (caption);
        knob.setParamId (id);
        knob.modulationDepth = [this, id] { return processor.getModulationDepth (id); };
        knob.modulationLabel = [this, id] { return processor.getModulationSummary (id); };
        knob.onContextMenu = [this, id, target = &knob] { showModulationMenu (id, target); };
        knob.onModulationDropped = [this] (const juce::String& parameter, int source)
        {
            if (onModulationAssigned) onModulationAssigned (parameter, source);
        };
        addAndMakeVisible (knob);
        auto attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            processor.parameters, id, knob.getSlider());
        auto& s = knob.getSlider();
        formatSlider (s, suffix, decimals, percent);
        attachments.push_back (std::move (attachment));
    }

    ACNATemporalAudioProcessor& processor;
    ValueKnob input { "INPUT" }, output { "OUTPUT" }, feedback { "FEEDBACK" }, mix { "MIX" },
              width { "WIDTH" }, ceiling { "CEILING" }, attack { "ATTACK" }, release { "RELEASE" };
    LevelMeter meterL, meterR;
    juce::TextButton freeze { "FREEZE" }, limiter { "LIMITER" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> freezeAttachment, limiterAttachment;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> attachments;
};

//==============================================================================
class ModMatrixPanel final : public juce::Component
{
public:
    explicit ModMatrixPanel (ACNATemporalAudioProcessor& p) : processor (p), content (p)
    {
        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport);

        add.setButtonText ("+");
        add.onClick = [this] { addRoute(); };
        addAndMakeVisible (add);
        refresh();
    }

    void refresh()
    {
        content.refresh();
        resized();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (muted);
        g.setFont (fnt (9.0f, true));
        const int count = content.routeCount();
        g.drawText ("MODULATION MATRIX (" + juce::String (count) + ")", 10, 4, getWidth() - 50, 16, juce::Justification::centredLeft);
    }

    void resized() override
    {
        add.setBounds (getWidth() - 28, 2, 22, 20);
        viewport.setBounds (0, 24, getWidth(), juce::jmax (40, getHeight() - 24));
        content.setSize (juce::jmax (100, viewport.getWidth() - 10), content.preferredHeight());
        content.resized();
    }

private:
    class Content final : public juce::Component
    {
    public:
        explicit Content (ACNATemporalAudioProcessor& p) : processor (p) { refresh(); }

        int routeCount() const { return (int) rows.size(); }
        int preferredHeight() const { return 4 + (int) rows.size() * 30; }

        void refresh()
        {
            attachments.clear();
            rows.clear();
            removeAllChildren();

            auto modulation = processor.getModulationState();
            for (const auto route : modulation)
            {
                if (! route.hasType ("ROUTE")) continue;
                auto row = std::make_unique<Row>();
                row->route = route;

                row->source = std::make_unique<juce::ComboBox>();
                for (int s = 0; s < acna::numModSources; ++s)
                {
                    if (s == 0) row->source->addSectionHeading ("LFO");
                    else if (s == 4) row->source->addSectionHeading ("MSEG");
                    else if (s == 8) row->source->addSectionHeading ("OTHER");
                    row->source->addItem (acna::modSourceName (s), s + 1);
                }
                row->source->setSelectedId (acna::modSourceFromId (route.getProperty ("source").toString()) + 1,
                                            juce::dontSendNotification);
                row->source->onChange = [this, r = route, box = row->source.get()]() mutable
                {
                    r.setProperty ("source", acna::modSourceToString (box->getSelectedId() - 1), nullptr);
                    processor.rebuildStructure();
                };
                addAndMakeVisible (*row->source);

                row->dest = std::make_unique<juce::ComboBox>();
                {
                    juce::String group;
                    for (int i = 0; i < processor.parameterRegistry.size(); ++i)
                    {
                        if (! processor.parameterRegistry.isModulatable (i))
                            continue;

                        const auto id = processor.parameterRegistry.idFor (i);
                        const auto nextGroup = parameterGroup (id);
                        if (nextGroup != group)
                        {
                            row->dest->addSectionHeading (nextGroup);
                            group = nextGroup;
                        }
                        row->dest->addItem (processor.parameterRegistry.nameFor (i), i + 1);
                    }
                }
                row->dest->setSelectedId (processor.parameterRegistry.indexFor (route.getProperty ("dest").toString()) + 1,
                                          juce::dontSendNotification);
                row->dest->onChange = [this, r = route, box = row->dest.get()]() mutable
                {
                    const int index = box->getSelectedId() - 1;
                    if (index >= 0)
                    {
                        r.setProperty ("dest", processor.parameterRegistry.idFor (index), nullptr);
                        processor.rebuildStructure();
                    }
                };
                addAndMakeVisible (*row->dest);

                row->depth = std::make_unique<juce::Slider>();
                row->depth->setSliderStyle (juce::Slider::LinearHorizontal);
                row->depth->setTextBoxStyle (juce::Slider::TextBoxRight, false, 68, 16);
                row->depth->setRange (-100.0, 100.0, 1.0);
                row->depth->setValue ((double) (float) route.getProperty ("depth", 0.0) * 100.0, juce::dontSendNotification);
                row->depth->textFromValueFunction = [] (double v)
                {
                    const auto value = juce::roundToInt (v);
                    return juce::String (value > 0 ? "+" : "") + juce::String (value) + " %";
                };
                row->depth->valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue(); };
                row->depth->setColour (juce::Slider::textBoxTextColourId, ink);
                row->depth->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
                row->depth->onValueChange = [this, r = route, sl = row->depth.get()]() mutable
                {
                    r.setProperty ("depth", (double) (float) sl->getValue() / 100.0, nullptr);
                    processor.rebuildStructure();
                };
                row->depth->updateText();
                addAndMakeVisible (*row->depth);

                row->remove = std::make_unique<juce::TextButton> ("x");
                juce::Component::SafePointer<Content> safe (this);
                row->remove->onClick = [safe, r = route]() mutable
                {
                    juce::MessageManager::callAsync ([safe, r]() mutable
                    {
                        if (safe == nullptr) return;
                        if (auto parent = r.getParent(); parent.isValid())
                            parent.removeChild (r, nullptr);
                        safe->processor.rebuildStructure();
                        safe->refresh();
                    });
                };
                addAndMakeVisible (*row->remove);

                rows.push_back (std::move (row));
            }

            setSize (juce::jmax (100, getWidth()), preferredHeight());
            resized();
        }

        void paint (juce::Graphics& g) override
        {
            if (rows.empty())
            {
                g.setColour (muted.withAlpha (0.7f));
                g.setFont (fnt (10.5f));
                g.drawText ("No routes. Press + to assign a source.", getLocalBounds(), juce::Justification::centred);
            }
        }

        void resized() override
        {
            auto r = getLocalBounds();
            r.removeFromTop (4);
            for (auto& row : rows)
            {
                auto line = r.removeFromTop (26);
                r.removeFromTop (4);
                row->remove->setBounds (line.removeFromRight (20).reduced (0, 3));
                line.removeFromRight (4);
                row->depth->setBounds (line.removeFromRight (juce::jmax (90, line.getWidth() / 3)));
                line.removeFromRight (4);
                row->dest->setBounds (line.removeFromRight (juce::jmax (100, line.getWidth() / 2)));
                line.removeFromRight (4);
                row->source->setBounds (line);
            }
        }

    private:
        struct Row
        {
            juce::ValueTree route;
            std::unique_ptr<juce::ComboBox> source, dest;
            std::unique_ptr<juce::Slider> depth;
            std::unique_ptr<juce::TextButton> remove;
        };

        ACNATemporalAudioProcessor& processor;
        std::vector<std::unique_ptr<Row>> rows;
        std::vector<std::unique_ptr<juce::Component>> attachments;
    };

    void addRoute()
    {
        auto modulation = processor.getModulationState();
        juce::ValueTree route ("ROUTE");
        route.setProperty ("source", "lfo1", nullptr);
        route.setProperty ("dest", "spectral_mix", nullptr);
        route.setProperty ("depth", 0.3, nullptr);
        route.setProperty ("enabled", 1, nullptr);
        modulation.addChild (route, -1, nullptr);
        processor.rebuildStructure();
        content.refresh();
        resized();
    }

    ACNATemporalAudioProcessor& processor;
    juce::Viewport viewport;
    Content content;
    juce::TextButton add;
};

//==============================================================================
class SourceList final : public juce::Component
{
public:
    SourceList() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }

    void setActiveRow (int row) { active = juce::jlimit (0, 7, row); repaint(); }

    void paint (juce::Graphics& g) override
    {
        g.setColour (muted);
        g.setFont (fnt (9.0f, true));
        g.drawText ("SOURCES", 8, 4, 120, 16, juce::Justification::centredLeft);
        g.setColour (accent);
        g.setFont (fnt (15.0f));
        g.drawText ("+", getWidth() - 30, 0, 24, 20, juce::Justification::centred);

        const char* names[] { "LFO 1", "LFO 2", "LFO 3", "LFO 4", "MSEG 1", "MSEG 2", "MSEG 3", "MSEG 4" };

        for (int i = 0; i < 8; ++i)
        {
            auto row = juce::Rectangle<int> (0, 22 + i * 22, getWidth(), 20);            if (i == active)
            {
                g.setColour (panel3);
                g.fillRoundedRectangle (row.toFloat().reduced (2.0f, 1.0f), 5.0f);
                g.setColour (accent.withAlpha (0.25f));
                g.drawRoundedRectangle (row.toFloat().reduced (2.0f, 1.0f), 5.0f, 1.0f);
            }

            g.setColour (i == active ? accent : muted.withAlpha (0.6f));
            g.fillEllipse (10.0f, (float) row.getCentreY() - 2.5f, 5.0f, 5.0f);
            g.setColour (i == active ? ink : muted);
            g.setFont (fnt (10.5f));
            g.drawText (names[i], 24, row.getY(), getWidth() - 54, row.getHeight(), juce::Justification::centredLeft);
            g.setColour (muted.withAlpha (0.45f));
            g.setFont (fnt (11.0f));
            for (int rowDot = 0; rowDot < 2; ++rowDot)
                for (int colDot = 0; colDot < 3; ++colDot)
                    g.fillEllipse ((float) getWidth() - 28.0f + (float) colDot * 3.5f,
                                   (float) row.getCentreY() - 2.5f + (float) rowDot * 3.0f,
                                   1.6f, 1.6f);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int row = (e.y - 22) / 22;
        if (row < 0 || row > 7) return;
        active = row;
        repaint();
        if (onSelect) onSelect (row);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging || e.getDistanceFromDragStart() < 5)
            return;

        dragging = true;
        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
            container->startDragging (juce::var (active), this);
    }

    void mouseUp (const juce::MouseEvent&) override { dragging = false; }

    std::function<void (int)> onSelect;

private:
    int active = 4;
    bool dragging = false;
};

//==============================================================================
class ModulationStudio final : public juce::Component
{
public:
    explicit ModulationStudio (ACNATemporalAudioProcessor& p)
        : processor (p), msegEditor (p), matrix (p)
    {
        const char* tabNames[] { "MODULATION", "LFO 1", "LFO 2", "LFO 3", "LFO 4",
                                 "MSEG 1", "MSEG 2", "MSEG 3", "MSEG 4", "ENV", "RANDOM", "STEP" };
        for (int i = 0; i < 12; ++i)
        {
            tabs[(size_t) i].setButtonText (tabNames[i]);
            tabs[(size_t) i].setClickingTogglesState (true);
            tabs[(size_t) i].setRadioGroupId (5100);
            tabs[(size_t) i].onClick = [this, i] { onTab (i); };
            addAndMakeVisible (tabs[(size_t) i]);
        }

        sourceList.onSelect = [this] (int source) { setActiveSource (source); };
        addAndMakeVisible (sourceList);

        addAndMakeVisible (msegEditor);
        addAndMakeVisible (lfoDisplay);

        juce::StringArray shapes { "SINE", "TRIANGLE", "SQUARE", "SAW UP", "SAW DOWN", "SAMPLE & HOLD", "SMOOTH RANDOM" };
        shapeBox.addItemList (shapes, 1);
        shapeBox.onChange = [this] { writeInt ("shape", shapeBox.getSelectedId() - 1); };
        addAndMakeVisible (shapeBox);

        modeBox.addItem ("LOOP", 1);
        modeBox.addItem ("ONE-SHOT", 2);
        modeBox.onChange = [this] { writeInt ("loop", modeBox.getSelectedId() == 1 ? 1 : 0); };
        addAndMakeVisible (modeBox);

        lengthBox.addItem ("1 BAR", 1);
        lengthBox.addItem ("2 BARS", 2);
        lengthBox.addItem ("4 BARS", 3);
        lengthBox.addItem ("8 BARS", 4);
        lengthBox.onChange = [this]
        {
            const float beats[] { 4.0f, 8.0f, 16.0f, 32.0f };
            writeFloat ("lengthBeats", beats[juce::jlimit (0, 3, lengthBox.getSelectedId() - 1)]);
        };
        addAndMakeVisible (lengthBox);

        setupSlider (rateSlider, 0.01, 40.0, 0.01, " Hz", [this] { writeFloat ("rate", (float) rateSlider.getValue()); });
        setupSlider (divisionSlider, 0.25, 32.0, 0.25, " beats", [this] { writeFloat ("division", (float) divisionSlider.getValue()); });
        setupSlider (curveSlider, -1.0, 1.0, 0.01, {}, [this] { if (! updating) msegEditor.setCurve ((float) curveSlider.getValue()); });
        setupSlider (depthSlider, 0.0, 100.0, 1.0, " %", [this] { writeFloat ("depth", (float) depthSlider.getValue() / 100.0f); });
        addAndMakeVisible (rateSlider);
        addAndMakeVisible (divisionSlider);
        addAndMakeVisible (curveSlider);
        addAndMakeVisible (depthSlider);

        syncToggle.onClick = [this] { if (! updating) writeInt ("sync", syncToggle.getToggleState() ? 1 : 0); };
        sustainToggle.onClick = [this] { if (! updating) writeInt ("sustain", sustainToggle.getToggleState() ? 1 : 0); };
        addAndMakeVisible (syncToggle);
        addAndMakeVisible (sustainToggle);

        for (auto* l : { &shapeLabel, &modeLabel, &lengthLabel, &rateLabel, &divisionLabel, &curveLabel, &depthLabel })
        {
            l->setColour (juce::Label::textColourId, muted);
            l->setFont (fnt (8.5f, true));
            addAndMakeVisible (*l);
        }
        shapeLabel.setText ("SHAPE", juce::dontSendNotification);
        modeLabel.setText ("MODE", juce::dontSendNotification);
        lengthLabel.setText ("LENGTH", juce::dontSendNotification);
        rateLabel.setText ("RATE", juce::dontSendNotification);
        divisionLabel.setText ("DIVISION", juce::dontSendNotification);
        curveLabel.setText ("CURVE", juce::dontSendNotification);
        depthLabel.setText ("DEPTH", juce::dontSendNotification);

        noteLabel.setColour (juce::Label::textColourId, muted);
        noteLabel.setFont (fnt (11.0f));
        noteLabel.setJustificationType (juce::Justification::centred);
        noteLabel.setText ("This source has no editable shape yet.\nIt runs from the input envelope / random generator.",
                           juce::dontSendNotification);
        addChildComponent (noteLabel);

        addAndMakeVisible (matrix);

        assignButton.setButtonText ("ASSIGN SOURCE...");
        assignButton.setTooltip ("Assign the selected modulation source to a destination");
        assignButton.onClick = [this] { showAssignMenu(); };
        addAndMakeVisible (assignButton);

        setActiveSource (4);
    }

    std::function<void()> onRoutesChanged;

    void refresh()
    {
        matrix.refresh();
        setActiveSource (activeSource);
    }

    void paint (juce::Graphics& g) override
    {
        panelBackground (g, getLocalBounds().toFloat());
        g.setColour (line);
        g.drawHorizontalLine (34, 10.0f, (float) getWidth() - 10.0f);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 6);
        auto tabRow = r.removeFromTop (26);
        const int tw = tabRow.getWidth() / 12;
        for (int i = 0; i < 12; ++i)
            tabs[(size_t) i].setBounds (tabRow.getX() + i * tw, tabRow.getY(), tw, tabRow.getHeight());
        r.removeFromTop (6);

        auto sources = r.removeFromLeft (188);
        r.removeFromLeft (8);
        auto matrixArea = r.removeFromRight (juce::jmin (430, r.getWidth() / 2));
        r.removeFromRight (8);
        auto settings = r.removeFromRight (168);
        r.removeFromRight (8);

        sourceList.setBounds (sources.removeFromTop (sources.getHeight() - 24));
        assignButton.setBounds (sources.removeFromBottom (20));
        msegEditor.setBounds (r);
        lfoDisplay.setBounds (r);
        noteLabel.setBounds (r);
        matrix.setBounds (matrixArea);

        int y = settings.getY() + 18;
        auto place = [&settings, &y] (juce::Label& label, juce::Component& control, int h)
        {
            if (! control.isVisible()) return;
            label.setBounds (settings.getX(), y, settings.getWidth(), 12);
            y += 13;
            control.setBounds (settings.getX(), y, settings.getWidth(), h);
            y += h + 6;
        };

        place (shapeLabel, shapeBox, 24);
        place (rateLabel, rateSlider, 20);
        place (divisionLabel, divisionSlider, 20);
        place (modeLabel, modeBox, 24);
        place (lengthLabel, lengthBox, 24);
        place (curveLabel, curveSlider, 20);
        place (depthLabel, depthSlider, 20);

        if (syncToggle.isVisible())
        {
            syncToggle.setBounds (settings.getX(), y, settings.getWidth() / 2 - 2, 20);
            if (sustainToggle.isVisible())
                sustainToggle.setBounds (settings.getX() + settings.getWidth() / 2, y, settings.getWidth() / 2, 20);
            y += 24;
        }
    }

private:
    void showAssignMenu()
    {
        juce::PopupMenu menu;
        menu.addSectionHeader ("ASSIGN " + acna::modSourceName (activeSource).toUpperCase());

        juce::String group;
        for (int i = 0; i < processor.parameterRegistry.size(); ++i)
        {
            if (! processor.parameterRegistry.isModulatable (i))
                continue;

            const auto id = processor.parameterRegistry.idFor (i);
            const auto nextGroup = parameterGroup (id);
            if (nextGroup != group)
            {
                menu.addSectionHeader (nextGroup);
                group = nextGroup;
            }

            menu.addItem (i + 1, processor.parameterRegistry.nameFor (i), true,
                          processor.hasModulationRoute (activeSource, id));
        }

        juce::Component::SafePointer<ModulationStudio> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&assignButton),
            [safe] (int result)
            {
                if (safe == nullptr || result <= 0)
                    return;

                const auto dest = safe->processor.parameterRegistry.idFor (result - 1);
                safe->processor.toggleModulationRoute (safe->activeSource, dest, 0.3f);
                safe->matrix.refresh();
                if (safe->onRoutesChanged) safe->onRoutesChanged();
            });
    }

    void onTab (int index)
    {        if (index == 0)
            setActiveSource (activeSource);
        else if (index >= 1 && index <= 10)
            setActiveSource (index - 1);
        else
            setActiveSource (activeSource);
    }

    void setActiveSource (int source)
    {
        activeSource = juce::jlimit (0, 9, source);        sourceList.setActiveRow (activeSource);

        for (int i = 0; i < 12; ++i)
            tabs[(size_t) i].setToggleState (i == activeSource + 1, juce::dontSendNotification);

        const bool isLfo = activeSource < 4;
        const bool isMseg = activeSource >= 4 && activeSource < 8;
        msegEditor.setVisible (isMseg);
        lfoDisplay.setVisible (isLfo);
        noteLabel.setVisible (! isLfo && ! isMseg);

        if (isMseg) msegEditor.setSource (activeSource - 4);
        if (isLfo) lfoDisplay.setShape (lfoShape (activeSource));

        refreshSettings();
        resized();
        repaint();
    }

    juce::ValueTree sourceChild() const
    {
        if (activeSource < 4)
            for (const auto child : processor.getModulationState())
                if (child.hasType ("LFO") && (int) child.getProperty ("index", 0) == activeSource)
                    return child;
        if (activeSource < 8)
            for (const auto child : processor.getModulationState())
                if (child.hasType ("MSEG") && (int) child.getProperty ("index", 0) == activeSource - 4)
                    return child;
        return {};
    }

    int lfoShape (int lfo) const
    {
        for (const auto child : processor.getModulationState())
            if (child.hasType ("LFO") && (int) child.getProperty ("index", 0) == lfo)
                return (int) child.getProperty ("shape", 0);
        return 0;
    }

    void refreshSettings()
    {
        updating = true;
        const auto child = sourceChild();
        const bool isLfo = activeSource < 4;
        const bool isMseg = activeSource >= 4 && activeSource < 8;

        shapeLabel.setVisible (isLfo);
        shapeBox.setVisible (isLfo);
        rateLabel.setVisible (isLfo);
        rateSlider.setVisible (isLfo);
        divisionLabel.setVisible (isLfo);
        divisionSlider.setVisible (isLfo);

        modeLabel.setVisible (isMseg);
        modeBox.setVisible (isMseg);
        lengthLabel.setVisible (isMseg);
        lengthBox.setVisible (isMseg);
        curveLabel.setVisible (isMseg);
        curveSlider.setVisible (isMseg);
        depthLabel.setVisible (isLfo || isMseg);
        depthSlider.setVisible (isLfo || isMseg);
        syncToggle.setVisible (isLfo || isMseg);
        sustainToggle.setVisible (isMseg);

        if (child.isValid())
        {
            if (isLfo)
            {
                shapeBox.setSelectedId ((int) child.getProperty ("shape", 0) + 1, juce::dontSendNotification);
                rateSlider.setValue ((double) child.getProperty ("rate", 0.25), juce::dontSendNotification);
                divisionSlider.setValue ((double) child.getProperty ("division", 4.0), juce::dontSendNotification);
            }
            else if (isMseg)
            {
                modeBox.setSelectedId ((int) child.getProperty ("loop", 1) ? 1 : 2, juce::dontSendNotification);
                const float beats = (float) (double) child.getProperty ("lengthBeats", 16.0);
                lengthBox.setSelectedId (beats <= 4.0f ? 1 : beats <= 8.0f ? 2 : beats <= 16.0f ? 3 : 4,
                                         juce::dontSendNotification);
                syncToggle.setToggleState ((int) child.getProperty ("sync", 1) != 0, juce::dontSendNotification);
                sustainToggle.setToggleState ((int) child.getProperty ("sustain", 0) != 0, juce::dontSendNotification);
                float curve = 0.0f;
                for (const auto point : child)
                    if (point.hasType ("POINT")) { curve = (float) (double) point.getProperty ("curve", 0.0); break; }
                curveSlider.setValue (curve, juce::dontSendNotification);
            }

            depthSlider.setValue ((double) (float) child.getProperty ("depth", 1.0) * 100.0, juce::dontSendNotification);
            syncToggle.setToggleState ((int) child.getProperty ("sync", isLfo ? 0 : 1) != 0, juce::dontSendNotification);
        }

        updating = false;
    }

    void writeInt (const juce::String& name, int value)
    {
        if (updating) return;
        auto child = sourceChild();
        if (child.isValid())
        {
            child.setProperty (name, value, nullptr);
            processor.rebuildStructure();
            if (name == "sync") refreshSettings();
            if (name == "loop") refreshSettings();
        }
    }

    void writeFloat (const juce::String& name, float value)
    {
        if (updating) return;
        auto child = sourceChild();
        if (child.isValid())
        {
            child.setProperty (name, (double) value, nullptr);
            processor.rebuildStructure();
        }
    }

    static void setupSlider (juce::Slider& s, double lo, double hi, double step, const juce::String& suffix,
                             std::function<void()> callback)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 16);
        s.setRange (lo, hi, step);
        if (suffix.isNotEmpty()) s.setTextValueSuffix (suffix);
        s.setColour (juce::Slider::textBoxTextColourId, ink);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.onValueChange = std::move (callback);
    }

    ACNATemporalAudioProcessor& processor;
    std::array<juce::TextButton, 12> tabs;
    SourceList sourceList;
    MsegEditor msegEditor;
    LfoDisplay lfoDisplay;
    ModMatrixPanel matrix;
    juce::TextButton assignButton;

    juce::ComboBox shapeBox, modeBox, lengthBox;
    juce::Slider rateSlider, divisionSlider, curveSlider, depthSlider;
    juce::ToggleButton syncToggle { "SYNC" }, sustainToggle { "SUSTAIN" };
    juce::Label shapeLabel, modeLabel, lengthLabel, rateLabel, divisionLabel, curveLabel, depthLabel, noteLabel;

    int activeSource = 4;
    bool updating = false;
};

} // namespace acna::ui

//==============================================================================
ACNATemporalAudioProcessorEditor::ACNATemporalAudioProcessorEditor (ACNATemporalAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setOpaque (true);
    lookAndFeel = std::make_unique<acna::ui::AcnaLookAndFeel>();
#if JUCE_WINDOWS
    lookAndFeel->setDefaultSansSerifTypefaceName ("Segoe UI");
#endif
    setLookAndFeel (lookAndFeel.get());

    setResizable (true, true);
    setResizeLimits (1180, 760, 2400, 1500);

    brand.setText ({}, juce::dontSendNotification);
    brand.setVisible (false);
    brand.setJustificationType (juce::Justification::centredLeft);
    acna::ui::styleLabel (title, "TEMPORAL", 24.0f, acna::ui::ink, true);
    acna::ui::styleLabel (subtitle, "SPECTRAL / TEMPORAL / RHYTHMIC MULTI-EFFECT", 8.5f, acna::ui::muted);
    addAndMakeVisible (brand);
    addAndMakeVisible (title);
    addAndMakeVisible (subtitle);

    presetBox.setColour (juce::ComboBox::backgroundColourId, acna::ui::panel3);
    presetBox.setColour (juce::ComboBox::textColourId, acna::ui::ink);
    presetBox.setColour (juce::ComboBox::outlineColourId, acna::ui::line);
    presetBox.onChange = [this]
    {
        const int id = presetBox.getSelectedId();
        if (id <= 1) return;
        const auto file = acna::ui::presetFolder().getChildFile (presetBox.getItemText (id - 1));
        if (! file.existsAsFile()) return;
        if (auto xml = juce::XmlDocument::parse (file))
        {
            juce::MemoryBlock block;
            juce::AudioProcessor::copyXmlToBinary (*xml, block);
            processor.setStateInformation (block.getData(), (int) block.getSize());
            rack->refresh();
            moduleEditor->setModule (selectedSlot);
            modulation->refresh();
        }
    };
    addAndMakeVisible (presetBox);

    presetPrev = std::make_unique<acna::ui::GlyphButton> (acna::ui::GlyphButton::Icon::prev, "Previous preset");
    presetStar = std::make_unique<acna::ui::GlyphButton> (acna::ui::GlyphButton::Icon::star, "Favourite");
    presetFolder = std::make_unique<acna::ui::GlyphButton> (acna::ui::GlyphButton::Icon::folder, "Preset folder");
    presetMore = std::make_unique<acna::ui::GlyphButton> (acna::ui::GlyphButton::Icon::more, "Preset menu");
    undoButton = std::make_unique<acna::ui::GlyphButton> (acna::ui::GlyphButton::Icon::undo, "Undo");
    redoButton = std::make_unique<acna::ui::GlyphButton> (acna::ui::GlyphButton::Icon::redo, "Redo");
    settingsButton = std::make_unique<acna::ui::GlyphButton> (acna::ui::GlyphButton::Icon::gear, "Settings");

    for (auto* b : { presetPrev.get(), presetStar.get(), presetFolder.get(), presetMore.get(),
                     undoButton.get(), redoButton.get(), settingsButton.get() })
        addAndMakeVisible (*b);

    presetPrev->onClick = [this]
    {
        if (presetBox.getNumItems() > 1)
            presetBox.setSelectedItemIndex ((presetBox.getSelectedItemIndex() + 1) % presetBox.getNumItems(),
                                            juce::sendNotificationSync);
    };
    presetStar->setClickingTogglesState (true);
    presetFolder->onClick = [this] { acna::ui::presetFolder().revealToUser(); };
    presetMore->onClick = [this] { showPresetMenu(); };
    undoButton->setEnabled (false);
    redoButton->setEnabled (false);
    undoButton->onClick = [this] { undo(); };
    redoButton->onClick = [this] { redo(); };

    acna::ui::styleLabel (bpmLabel, "120.0 BPM", 10.0f, acna::ui::muted);
    bpmLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (bpmLabel);
    syncButton.setColour (juce::ToggleButton::textColourId, acna::ui::muted);
    addAndMakeVisible (syncButton);

    rack = std::make_unique<acna::ui::RackPanel> (processor);
    rack->onSelectModule = [this] (int slot) { selectModule (slot); };
    addAndMakeVisible (*rack);

    moduleEditor = std::make_unique<acna::ui::ModuleEditorPanel> (processor);
    moduleEditor->onSelectModule = [this] (int slot) { selectModule (slot); };
    addAndMakeVisible (*moduleEditor);

    master = std::make_unique<acna::ui::MasterPanel> (processor);
    addAndMakeVisible (*master);

    modulation = std::make_unique<acna::ui::ModulationStudio> (processor);
    addAndMakeVisible (*modulation);

    const auto assignModulation = [this] (const juce::String& parameter, int source)
    {
        processor.addModulationRoute (source, parameter, 0.3f);
        modulation->refresh();
        moduleEditor->repaint();
        master->repaint();
    };
    const auto toggleModulation = [this] (const juce::String& parameter, int source)
    {
        processor.toggleModulationRoute (source, parameter, 0.3f);
        modulation->refresh();
        moduleEditor->repaint();
        master->repaint();
    };
    const auto clearModulation = [this] (const juce::String& parameter)
    {
        processor.clearModulationRoutes (parameter);
        modulation->refresh();
        moduleEditor->repaint();
        master->repaint();
    };

    moduleEditor->onModulationAssigned = assignModulation;
    master->onModulationAssigned = assignModulation;
    moduleEditor->onModulationToggled = toggleModulation;
    master->onModulationToggled = toggleModulation;
    moduleEditor->onModulationCleared = clearModulation;
    master->onModulationCleared = clearModulation;
    modulation->onRoutesChanged = [this]
    {
        moduleEditor->repaint();
        master->repaint();
    };
    rack->onPresetLoaded = [this]
    {
        moduleEditor->setModule (selectedSlot);
        modulation->refresh();
        refreshPresetBox();
    };
    rack->onPresetsChanged = [this] { refreshPresetBox(); };

    refreshPresetBox();
    setSize (1500, 960);
    startTimerHz (4);
    captureSnapshot (true);
    updateUndoButtons();
}

ACNATemporalAudioProcessorEditor::~ACNATemporalAudioProcessorEditor()
{
    setLookAndFeel (nullptr);
}

void ACNATemporalAudioProcessorEditor::timerCallback()
{
    double bpm = 120.0;
    if (auto* ph = processor.getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto value = pos->getBpm())
                bpm = *value;
    bpmLabel.setText (juce::String (bpm, 1) + " BPM", juce::dontSendNotification);

    // Keep modulation depth rings in sync with matrix edits.
    moduleEditor->repaint();
    master->repaint();
    captureSnapshot (false);
}

void ACNATemporalAudioProcessorEditor::selectModule (int slot)
{
    selectedSlot = juce::jlimit (0, 4, slot);
    rack->setSelectedSlot (selectedSlot);
    moduleEditor->setModule (selectedSlot);
}

void ACNATemporalAudioProcessorEditor::refreshHeader()
{
    refreshPresetBox();
}

void ACNATemporalAudioProcessorEditor::refreshPresetBox()
{
    presetBox.clear (juce::dontSendNotification);
    presetBox.addItem ("Init Patch", 1);
    presetBox.setSelectedId (1, juce::dontSendNotification);

    auto folder = acna::ui::presetFolder();
    if (! folder.isDirectory()) return;
    int id = 2;
    for (const auto& file : folder.findChildFiles (juce::File::findFiles, false, "*.xml"))
    {
        presetBox.addItem (file.getFileNameWithoutExtension(), id++);
    }
}

void ACNATemporalAudioProcessorEditor::showPresetMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "Save preset");
    menu.addItem (2, "Open preset folder");
    menu.addSeparator();
    menu.addItem (3, "Init patch");

    juce::Component::SafePointer<ACNATemporalAudioProcessorEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetMore.get()),
        [safe] (int result)
        {
            if (safe == nullptr || result == 0) return;
            if (result == 1)
            {
                auto folder = acna::ui::presetFolder();
                folder.createDirectory();
                juce::MemoryBlock block;
                safe->processor.getStateInformation (block);
                if (auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize()))
                {
                    const int index = folder.getNumberOfChildFiles (juce::File::findFiles, "*.xml") + 1;
                    xml->writeTo (folder.getChildFile ("Preset " + juce::String (index) + ".xml"));
                }
                safe->refreshPresetBox();
            }
            else if (result == 2)
            {
                acna::ui::presetFolder().createDirectory();
                acna::ui::presetFolder().revealToUser();
            }
            else if (result == 3)
            {
                safe->parametersReset();
            }
        });
}

void ACNATemporalAudioProcessorEditor::parametersReset()
{
    // Restore the structural defaults and let the host parameter defaults apply.
    processor.parameters.state.removeChild (processor.parameters.state.getChildWithName ("ROUTING"), nullptr);
    processor.parameters.state.removeChild (processor.parameters.state.getChildWithName ("MODULATION"), nullptr);
    processor.rebuildStructure();
    rack->refresh();
    moduleEditor->setModule (selectedSlot);
    modulation->refresh();
    refreshPresetBox();
}

void ACNATemporalAudioProcessorEditor::captureSnapshot (bool force)
{
    juce::MemoryBlock current;
    processor.getStateInformation (current);
    if (current.getSize() == 0)
        return;

    if (! force
        && current.getSize() == lastSnapshot.getSize()
        && std::memcmp (current.getData(), lastSnapshot.getData(), current.getSize()) == 0)
        return;

    if (restoring)
    {
        lastSnapshot = current;
        return;
    }

    if (undoIndex >= 0 && undoIndex + 1 < (int) undoHistory.size())
        undoHistory.resize ((size_t) undoIndex + 1);

    undoHistory.push_back (current);
    if (undoHistory.size() > 80)
        undoHistory.erase (undoHistory.begin());

    undoIndex = (int) undoHistory.size() - 1;
    lastSnapshot = current;
    updateUndoButtons();
}

void ACNATemporalAudioProcessorEditor::restoreSnapshot (const juce::MemoryBlock& snapshot)
{
    if (snapshot.getSize() == 0)
        return;

    restoring = true;
    processor.setStateInformation (snapshot.getData(), (int) snapshot.getSize());
    lastSnapshot = snapshot;
    rack->refresh();
    moduleEditor->setModule (selectedSlot);
    modulation->refresh();
    refreshPresetBox();
    restoring = false;
    updateUndoButtons();
}

void ACNATemporalAudioProcessorEditor::undo()
{
    captureSnapshot (false);
    if (undoIndex <= 0)
        return;

    --undoIndex;
    restoreSnapshot (undoHistory[(size_t) undoIndex]);
}

void ACNATemporalAudioProcessorEditor::redo()
{
    if (undoIndex < 0 || undoIndex + 1 >= (int) undoHistory.size())
        return;

    ++undoIndex;
    restoreSnapshot (undoHistory[(size_t) undoIndex]);
}

void ACNATemporalAudioProcessorEditor::updateUndoButtons()
{
    if (undoButton == nullptr || redoButton == nullptr)
        return;

    undoButton->setEnabled (undoIndex > 0);
    redoButton->setEnabled (undoIndex >= 0 && undoIndex + 1 < (int) undoHistory.size());
}

bool ACNATemporalAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    if (acna::brandtheme::handleThemeKey (key))
    {
        acna::ui::refreshBrandPalette();
        sendLookAndFeelChange();
        repaint();
        return true;
    }
    return false;
}

void ACNATemporalAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (acna::ui::bg);

    auto header = getLocalBounds().removeFromTop (66);
    g.setColour (acna::ui::panel);
    g.fillRect (header);
    g.setColour (acna::ui::accent);
    g.fillRect (0, 0, getWidth(), 2);
    g.setColour (acna::ui::line);
    g.drawHorizontalLine (65, 0.0f, (float) getWidth());

    g.setColour (acna::ui::lineSoft);
    g.fillRect (4, 10, 2, 46);

    acna::brand::drawMark (g, brand.getBounds().toFloat().withSizeKeepingCentre (14.0f, 14.0f),
                           acna::ui::ink, acna::ui::accent);
}

void ACNATemporalAudioProcessorEditor::resized()
{
    if (rack == nullptr || moduleEditor == nullptr || master == nullptr || modulation == nullptr)
        return; // construction not finished yet

    auto r = getLocalBounds();
    auto header = r.removeFromTop (66);

    auto left = header.removeFromLeft (320).reduced (18, 8);
    brand.setBounds (left.removeFromTop (14));
    title.setBounds (left.removeFromTop (28));
    subtitle.setBounds (left);

    auto right = header.removeFromRight (360).reduced (10, 0);
    settingsButton->setBounds (right.removeFromRight (28).withSizeKeepingCentre (24, 24));
    right.removeFromRight (8);
    syncButton.setBounds (right.removeFromRight (62).withSizeKeepingCentre (62, 20));
    right.removeFromRight (6);
    bpmLabel.setBounds (right.removeFromRight (110).withSizeKeepingCentre (110, 20));
    right.removeFromRight (8);
    redoButton->setBounds (right.removeFromRight (24).withSizeKeepingCentre (24, 22));
    right.removeFromRight (4);
    undoButton->setBounds (right.removeFromRight (24).withSizeKeepingCentre (24, 22));

    auto centre = header.reduced (0, 14);
    auto presetRow = centre.withSizeKeepingCentre (juce::jmin (440, centre.getWidth()), 30);
    presetPrev->setBounds (presetRow.removeFromLeft (24));
    presetRow.removeFromLeft (4);
    presetStar->setBounds (presetRow.removeFromLeft (24));
    presetRow.removeFromLeft (4);
    presetMore->setBounds (presetRow.removeFromRight (24));
    presetRow.removeFromRight (4);
    presetFolder->setBounds (presetRow.removeFromRight (26));
    presetRow.removeFromRight (4);
    presetBox.setBounds (presetRow);

    auto body = r;
    const int modHeight = juce::jlimit (250, 320, (int) (body.getHeight() * 0.32f));
    auto modArea = body.removeFromBottom (modHeight);

    rack->setBounds (body.removeFromLeft (340).reduced (8));
    master->setBounds (body.removeFromRight (306).reduced (8));
    moduleEditor->setBounds (body.reduced (8));
    modulation->setBounds (modArea.reduced (8));
}





