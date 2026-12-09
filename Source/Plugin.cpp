#include <cmath>

#include <juce_audio_utils/juce_audio_utils.h>
#include <BinaryData.h>

#include "Engine.h"
#include "Factory.h"

using namespace juce;

namespace
{
constexpr int numParameters = 10;
constexpr int numFactoryPrograms = (int) (sizeof (factory) / sizeof (factory[0]));
constexpr int numFactoryCategories = 5;
constexpr int presetsPerCategory = 10;

enum ParameterIndex { age = 0, dust, drift, loss, warmth, tone, mix, output, mode, evolveTime };

const char* const parameterIds[] = {
    "age", "dust", "drift", "loss", "warmth", "tone", "mix", "output", "mode", "time"
};

const char* const parameterNames[] = {
    "AGE", "DUST", "DRIFT", "LOSS", "WARMTH", "TONE", "MIX", "OUTPUT", "MODE", "EVOLVE TIME"
};

/** Human readable value, used for host automation display and the editor text boxes. */
String formatParameterValue (int index, float value)
{
    switch (index)
    {
        case tone:       return String (value, 2);
        case output:     return String (value, 1) + " dB";
        case evolveTime: return String (roundToInt (value)) + " s";
        case mode:       return value > 0.5f ? "EVOLVE" : "STATIC";
        default:         return String (roundToInt (value * 100.0f)) + " %";
    }
}

float parseParameterValue (int index, const String& text)
{
    const String trimmed = text.trim();

    if (index == mode)
        return trimmed.containsIgnoreCase ("EVOLVE") ? 1.0f : 0.0f;

    const float number = trimmed.getFloatValue();

    switch (index)
    {
        case tone:       return jlimit (-1.0f, 1.0f, number);
        case output:     return jlimit (-24.0f, 12.0f, number);
        case evolveTime: return jlimit (5.0f, 600.0f, number);
        default:         return jlimit (0.0f, 1.0f, (trimmed.containsChar ('%') || std::abs (number) > 1.0f)
                                                     ? number * 0.01f : number);
    }
}

Image loadAsset (const void* data, int size)
{
    return ImageCache::getFromMemory (data, size);
}
} // namespace

//==============================================================================
class TimeDustProcessor final : public AudioProcessor
{
public:
    TimeDustProcessor()
        : AudioProcessor (BusesProperties()
                              .withInput  ("Input",  AudioChannelSet::stereo(), true)
                              .withOutput ("Output", AudioChannelSet::stereo(), true)),
          state (*this, &undoManager, "TIME_DUST", createLayout())
    {
        for (int i = 0; i < numParameters; ++i)
            rawValues[(size_t) i] = state.getRawParameterValue (parameterIds[i]);

        for (int i = 0; i < numFactoryPrograms; ++i)
            programNames.add (factory[i].name);
    }

    //==============================================================================
    const String getName() const override           { return "TIME DUST"; }
    bool acceptsMidi() const override               { return false; }
    bool producesMidi() const override              { return false; }
    bool isMidiEffect() const override              { return false; }
    double getTailLengthSeconds() const override    { return 0.30; }
    bool hasEditor() const override                 { return true; }

    int getNumPrograms() override                   { return numFactoryPrograms; }
    int getCurrentProgram() override                { return currentProgram.load(); }

    const String getProgramName (int index) override
    {
        const int i = jlimit (0, numFactoryPrograms - 1, index);
        return isPositiveAndBelow (i, programNames.size()) ? programNames[i] : String (factory[i].name);
    }

    void changeProgramName (int index, const String& newName) override
    {
        const int i = jlimit (0, numFactoryPrograms - 1, index);

        if (isPositiveAndBelow (i, programNames.size()) && newName.isNotEmpty())
            programNames.set (i, newName);
    }

    void setCurrentProgram (int index) override
    {
        const int i = jlimit (0, numFactoryPrograms - 1, index);

        // No early-out when the index is unchanged: recalling the same preset
        // must restore its values after the user has tweaked them.
        undoManager.beginNewTransaction();

        for (int p = 0; p < numParameters; ++p)
        {
            if (auto* parameter = state.getParameter (parameterIds[p]))
            {
                parameter->beginChangeGesture();
                parameter->setValueNotifyingHost (parameter->convertTo0to1 (factory[i].v[p]));
                parameter->endChangeGesture();
            }
        }

        currentProgram.store (i);
    }

    //==============================================================================
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        const auto& out = layouts.getMainOutputChannelSet();

        return layouts.getMainInputChannelSet() == out
            && (out == AudioChannelSet::mono() || out == AudioChannelSet::stereo());
    }

    void prepareToPlay (double sampleRate, int) override
    {
        engine.prepare (sampleRate);
        setLatencySamples (engine.getLatencySamples());

        elapsedSeconds = 0.0;
        wasPlaying = false;
        peak[0].store (0.0f);
        peak[1].store (0.0f);

        for (int i = 0; i < numParameters; ++i)
            if (i != mode)
                smoothing[(size_t) smoothingSlot (i)].reset (sampleRate, 0.035);

        snapSmoothingToParameters();
    }

    void releaseResources() override {}

    void reset() override
    {
        engine.reset();
        elapsedSeconds = 0.0;
        wasPlaying = false;
        peak[0].store (0.0f);
        peak[1].store (0.0f);
        snapSmoothingToParameters();
    }

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer&) override
    {
        ScopedNoDenormals noDenormals;

        // Parameter smoothing (35 ms): automation and preset recalls never click.
        for (int i = 0; i < numParameters; ++i)
            if (i != mode)
                smoothing[(size_t) smoothingSlot (i)].setTargetValue (rawValues[(size_t) i]->load());

        bool isPlaying = true;
        double transportSeconds = -1.0;

        if (auto* playHead = getPlayHead())
        {
            if (const auto position = playHead->getPosition())
            {
                isPlaying = position->getIsPlaying();

                if (const auto seconds = position->getTimeInSeconds())
                    transportSeconds = *seconds;
            }
        }

        if (isPlaying && ! wasPlaying)
            elapsedSeconds = 0.0;

        wasPlaying = isPlaying;

        const bool evolving = rawValues[(size_t) mode]->load() > 0.5f;
        const double evolveSeconds = jmax (1.0f, rawValues[(size_t) evolveTime]->load());
        const double sampleRate = engine.getSampleRate();

        const int numSamples = buffer.getNumSamples();
        const int numChannels = jmin (2, buffer.getNumChannels());

        float blockPeak[2] = { 0.0f, 0.0f };

        for (int n = 0; n < numSamples; ++n)
        {
            float v[9];

            for (int i = 0; i < 9; ++i)
                v[i] = smoothing[(size_t) i].getNextValue();

            float progress = 0.0f;

            if (evolving)
            {
                const double positionSeconds = transportSeconds >= 0.0
                                                   ? transportSeconds + (double) n / sampleRate
                                                   : elapsedSeconds;

                progress = jlimit (0.0f, 1.0f, (float) (positionSeconds / evolveSeconds));

                if (isPlaying)
                    elapsedSeconds += 1.0 / sampleRate;
            }

            engine.tick (v[0] + (1.0f - v[0]) * progress);

            const float gain = Decibels::decibelsToGain (v[7]);

            for (int c = 0; c < numChannels; ++c)
            {
                const float y = engine.process (c, buffer.getSample (c, n),
                                                v[1], v[2], v[3], v[4], v[5], v[6], gain);
                buffer.setSample (c, n, y);
                blockPeak[c] = jmax (blockPeak[c], std::abs (y));
            }
        }

        peak[0].store (blockPeak[0]);
        peak[1].store (numChannels > 1 ? blockPeak[1] : 0.0f);
    }

    //==============================================================================
    void getStateInformation (MemoryBlock& destination) override
    {
        auto tree = state.copyState();
        tree.setProperty ("preset", currentProgram.load(), nullptr);
        tree.setProperty ("version", 1, nullptr);

        if (auto xml = tree.createXml())
            copyXmlToBinary (*xml, destination);
    }

    void setStateInformation (const void* data, int size) override
    {
        const auto xml = getXmlFromBinary (data, size);

        if (xml == nullptr || ! xml->hasTagName (state.state.getType()))
            return;

        auto tree = ValueTree::fromXml (*xml);
        currentProgram.store (jlimit (0, numFactoryPrograms - 1, (int) tree.getProperty ("preset", 0)));
        state.replaceState (tree);
    }

    //==============================================================================
    AudioProcessorEditor* createEditor() override;

    float getValue (int index) const noexcept
    {
        return rawValues[(size_t) jlimit (0, numParameters - 1, index)]->load();
    }

    int getProgramIndex() const noexcept            { return currentProgram.load(); }
    UndoManager& getUndoManager() noexcept          { return undoManager; }
    AudioProcessorValueTreeState& getState() noexcept { return state; }

    float getPeakLevel (int channel) const noexcept
    {
        return peak[(size_t) jlimit (0, 1, channel)].load();
    }

    /** True when any parameter differs from the selected factory preset. */
    bool isProgramModified() const
    {
        const int index = currentProgram.load();

        for (int i = 0; i < numParameters; ++i)
            if (std::abs (getValue (i) - factory[index].v[i]) > 0.002f)
                return true;

        return false;
    }

    UndoManager undoManager;
    AudioProcessorValueTreeState state;

private:
    static AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        AudioProcessorValueTreeState::ParameterLayout parameterLayout;

        for (int i = 0; i < numParameters; ++i)
        {
            float minValue = 0.0f;
            float maxValue = 1.0f;
            float interval = 0.001f;

            if (i == tone)             minValue = -1.0f;
            else if (i == output)     { minValue = -24.0f; maxValue = 12.0f; interval = 0.1f; }
            else if (i == mode)       { interval = 1.0f; }
            else if (i == evolveTime) { minValue = 5.0f; maxValue = 600.0f; interval = 1.0f; }

            const int index = i;

            auto attributes = AudioParameterFloatAttributes()
                                  .withStringFromValueFunction ([index] (float value, int)
                                                                { return formatParameterValue (index, value); })
                                  .withValueFromStringFunction ([index] (const String& text)
                                                                { return parseParameterValue (index, text); });

            parameterLayout.add (std::make_unique<AudioParameterFloat> (ParameterID (parameterIds[i], 1),
                                                                        parameterNames[i],
                                                                        NormalisableRange<float> (minValue, maxValue, interval),
                                                                        factory[0].v[i],
                                                                        attributes));
        }

        return parameterLayout;
    }

    static int smoothingSlot (int parameterIndex) noexcept
    {
        return parameterIndex > mode ? parameterIndex - 1 : parameterIndex;
    }

    void snapSmoothingToParameters()
    {
        for (int i = 0; i < numParameters; ++i)
            if (i != mode)
                smoothing[(size_t) smoothingSlot (i)].setCurrentAndTargetValue (rawValues[(size_t) i]->load());
    }

    TapeEngine engine;

    std::array<std::atomic<float>*, (size_t) numParameters> rawValues {};
    std::array<SmoothedValue<float>, 9> smoothing;

    std::atomic<float> peak[2] { { 0.0f }, { 0.0f } };
    std::atomic<int> currentProgram { 0 };

    double elapsedSeconds = 0.0;
    bool wasPlaying = false;

    StringArray programNames;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TimeDustProcessor)
};

//==============================================================================
class TimeDustLookAndFeel final : public LookAndFeel_V4
{
public:
    TimeDustLookAndFeel()
        : knobImage (loadAsset (BinaryData::knob_png, BinaryData::knob_pngSize)),
          largeKnobImage (loadAsset (BinaryData::large_png, BinaryData::large_pngSize)),
          buttonImage (loadAsset (BinaryData::button_png, BinaryData::button_pngSize))
    {
        setColour (PopupMenu::backgroundColourId, Colour (0xff241a12));
        setColour (PopupMenu::textColourId, Colour (0xfff1d8b7));
        setColour (PopupMenu::headerTextColourId, Colour (0xffffb052));
        setColour (PopupMenu::highlightedBackgroundColourId, Colour (0xffffb052));
        setColour (PopupMenu::highlightedTextColourId, Colour (0xff21170f));
        setColour (TextButton::textColourOffId, Colour (0xfff1d8b7));
        setColour (TextButton::textColourOnId, Colour (0xff21170f));
    }

    void drawRotarySlider (Graphics& g, int x, int y, int width, int height,
                           float position, float startAngle, float endAngle, Slider& slider) override
    {
        const bool isAge = slider.getName() == "AGE";
        const float radius = (float) jmin (width, height) * 0.43f;
        const Point<float> centre { (float) x + (float) width * 0.5f,
                                    (float) y + (float) height * 0.5f };
        const float angle = startAngle + position * (endAngle - startAngle);

        g.setColour (Colours::black.withAlpha (0.42f));
        g.fillEllipse (centre.x - radius, centre.y - radius + 5.0f, radius * 2.0f, radius * 2.0f);

        const auto& image = isAge ? largeKnobImage : knobImage;

        if (image.isValid())
            g.drawImage (image, Rectangle<float> (centre.x - radius, centre.y - radius,
                                                  radius * 2.0f, radius * 2.0f));

        g.setColour (Colour (0xff35271d));

        for (int i = 0; i <= 30; ++i)
        {
            const float t = startAngle + (endAngle - startAngle) * (float) i / 30.0f;
            const float inner = radius * 1.07f;
            const float outer = radius * 1.15f;

            g.drawLine (centre.x + std::sin (t) * inner, centre.y - std::cos (t) * inner,
                        centre.x + std::sin (t) * outer, centre.y - std::cos (t) * outer,
                        i % 5 == 0 ? 1.8f : 0.8f);
        }

        g.setColour (amber);
        g.drawLine (centre.x + std::sin (angle) * radius * 0.60f,
                    centre.y - std::cos (angle) * radius * 0.60f,
                    centre.x + std::sin (angle) * radius * 0.88f,
                    centre.y - std::cos (angle) * radius * 0.88f,
                    isAge ? 4.0f : 2.5f);

        if (isAge && position > 0.0f)
        {
            Path arc;
            arc.addCentredArc (centre.x, centre.y, radius * 0.95f, radius * 0.95f, 0.0f,
                               startAngle, angle, true);
            g.strokePath (arc, PathStrokeType (4.0f));
        }
    }

    void drawButtonBackground (Graphics& g, Button& button, const Colour&,
                               bool isOver, bool isDown) override
    {
        if (buttonImage.isValid())
            g.drawImage (buttonImage, button.getLocalBounds().toFloat());

        if (isOver || isDown || button.getToggleState())
        {
            g.setColour (amber.withAlpha (0.24f));
            g.fillRoundedRectangle (button.getLocalBounds().toFloat().reduced (3.0f), 4.0f);
        }
    }

    Font getTextButtonFont (TextButton&, int height) override
    {
        return Font (FontOptions ("Georgia", (float) jlimit (12, 21, height / 2), Font::plain));
    }

    Font getPopupMenuFont() override
    {
        return Font (FontOptions ("Georgia", 17.0f, Font::plain));
    }

    Colour amber { 0xffffb052 };

private:
    Image knobImage, largeKnobImage, buttonImage;
};

//==============================================================================
class TimeDustEditor final : public AudioProcessorEditor, private Timer
{
public:
    explicit TimeDustEditor (TimeDustProcessor& processorToEdit)
        : AudioProcessorEditor (processorToEdit), processor (processorToEdit)
    {
        setLookAndFeel (&lookAndFeel);

        panelImage  = loadAsset (BinaryData::panel_png,  BinaryData::panel_pngSize);
        waveImage   = loadAsset (BinaryData::wave_png,   BinaryData::wave_pngSize);
        reelImage   = loadAsset (BinaryData::reel_png,   BinaryData::reel_pngSize);
        windowImage = loadAsset (BinaryData::window_png, BinaryData::window_pngSize);

        for (int i = 0; i < 9; ++i)
        {
            auto& slider = sliders[(size_t) i];
            const int parameterIndex = i == 8 ? (int) evolveTime : i;

            slider.setName (parameterNames[parameterIndex]);
            slider.setSliderStyle (i == 8 ? Slider::IncDecButtons : Slider::RotaryHorizontalVerticalDrag);
            slider.setTextBoxStyle (i == 8 ? Slider::TextBoxLeft : Slider::NoTextBox, false, 90, 26);
            slider.setRotaryParameters (MathConstants<float>::pi * 1.25f,
                                        MathConstants<float>::pi * 2.75f, true);
            slider.setDoubleClickReturnValue (true, factory[0].v[parameterIndex]);
            addAndMakeVisible (slider);

            sliderAttachments[(size_t) i] =
                std::make_unique<AudioProcessorValueTreeState::SliderAttachment>
                    (processor.state, parameterIds[parameterIndex], slider);
        }

        for (auto* button : { &browserButton, &previousButton, &nextButton, &presetButton, &modeButton,
                              &abButton, &undoButton, &redoButton, &menuButton })
        {
            addAndMakeVisible (*button);
            button->setColour (TextButton::textColourOffId, Colour (0xfff1d8b7));
        }

        browserButton.onClick = [this] { showPresetBrowser(); };
        presetButton.onClick  = [this] { showPresetBrowser(); };
        menuButton.onClick    = [this] { showMenu(); };

        previousButton.onClick = [this]
        {
            processor.setCurrentProgram ((processor.getProgramIndex() + numFactoryPrograms - 1) % numFactoryPrograms);
        };

        nextButton.onClick = [this]
        {
            processor.setCurrentProgram ((processor.getProgramIndex() + 1) % numFactoryPrograms);
        };

        // BUG FIX: undo/redo previously did nothing visible and A/B never showed
        // which bank was active. Both are wired up properly now.
        undoButton.onClick = [this] { processor.getUndoManager().undo(); };
        redoButton.onClick = [this] { processor.getUndoManager().redo(); };
        abButton.onClick   = [this] { switchToOtherBank(); };

        modeButton.onClick = [this]
        {
            if (auto* parameter = processor.state.getParameter (parameterIds[mode]))
            {
                parameter->beginChangeGesture();
                parameter->setValueNotifyingHost (processor.getValue (mode) > 0.5f ? 0.0f : 1.0f);
                parameter->endChangeGesture();
            }
        };

        undoButton.setEnabled (false);
        redoButton.setEnabled (false);

        captureBank (0);
        captureBank (1);
        abButton.setButtonText ("A");

        setResizable (true, true);
        setResizeLimits (800, 450, 2000, 1125);
        getConstrainer()->setFixedAspectRatio (1600.0 / 900.0);
        setSize (1120, 630);
        startTimerHz (24);
    }

    ~TimeDustEditor() override
    {
        stopTimer();
        setLookAndFeel (nullptr);
    }

    //==============================================================================
    void resized() override
    {
        refreshScaledImages();

        browserButton.setBounds (scaledRect (120, 153, 320, 55));
        previousButton.setBounds (scaledRect (490, 153, 85, 55));
        presetButton.setBounds (scaledRect (575, 153, 510, 55));
        nextButton.setBounds (scaledRect (1085, 153, 85, 55));
        abButton.setBounds (scaledRect (1200, 61, 120, 44));
        undoButton.setBounds (scaledRect (1330, 61, 75, 44));
        redoButton.setBounds (scaledRect (1410, 61, 75, 44));
        menuButton.setBounds (scaledRect (1490, 61, 75, 44));

        sliders[0].setBounds (scaledRect (595, 220, 410, 410));

        const int knobX[] = { 85, 270, 455, 1010, 1195, 1380 };
        for (int i = 1; i <= 6; ++i)
            sliders[(size_t) i].setBounds (scaledRect (knobX[i - 1], 440, 145, 145));

        sliders[7].setBounds (scaledRect (1320, 690, 155, 155));
        sliders[8].setBounds (scaledRect (320, 738, 180, 55));
        modeButton.setBounds (scaledRect (80, 738, 200, 55));

        animationArea = scaledRect (500, 676, 660, 182).getUnion (scaledRect (1486, 686, 62, 176));
    }

    //==============================================================================
    void paint (Graphics& g) override
    {
        if (panelScaled.isValid())
            g.drawImageAt (panelScaled, 0, 0);

        if (waveScaled.isValid())
            g.drawImage (waveScaled, scaledRect (18, 212, 1564, 240).toFloat());

        {
            Graphics::ScopedSaveState state (g);
            g.addTransform (AffineTransform::scale ((float) getWidth() / 1600.0f,
                                                    (float) getHeight() / 900.0f));

            const Colour dark (0xff251b14);
            const Colour light (0xfff4d8b7);

            drawText (g, "D.A PRODUCTION", 45, 42, 255, 75, 28.0f, dark);
            drawText (g, "T I M E  D U S T", 320, 14, 850, 85, 74.0f, dark);
            drawText (g, "P R O G R E S S I V E   T A P E   D E T E R I O R A T I O N",
                      325, 98, 850, 35, 19.0f, dark);

            const int knobX[] = { 85, 270, 455, 1010, 1195, 1380 };
            for (int i = 1; i <= 6; ++i)
            {
                drawText (g, parameterNames[i], knobX[i - 1] - 10, 583, 165, 32, 25.0f, dark);
                drawText (g, formatParameterValue (i, processor.getValue (i)),
                          knobX[i - 1] - 10, 615, 165, 30, 22.0f, dark);
            }

            drawText (g, "MODE", 80, 690, 200, 35, 23.0f, light);
            drawText (g, "EVOLVE TIME", 300, 690, 220, 35, 23.0f, light);
            drawText (g, "OUTPUT", 1145, 690, 165, 35, 23.0f, light);
            drawText (g, formatParameterValue (output, processor.getValue (output)),
                      1145, 740, 165, 55, 24.0f, light);
        }

        if (windowScaled.isValid())
            g.drawImage (windowScaled, scaledRect (500, 682, 620, 165).toFloat());

        {
            Graphics::ScopedSaveState state (g);
            g.addTransform (AffineTransform::scale ((float) getWidth() / 1600.0f,
                                                    (float) getHeight() / 900.0f));

            drawReels (g);
            drawLevelMeters (g);
        }
    }

    void paintOverChildren (Graphics& g) override
    {
        Graphics::ScopedSaveState state (g);
        g.addTransform (AffineTransform::scale ((float) getWidth() / 1600.0f,
                                                (float) getHeight() / 900.0f));

        const Colour dark (0xff21170f);
        drawText (g, "AGE", 730, 438, 140, 38, 33.0f, dark);
        drawText (g, formatParameterValue (age, processor.getValue (age)), 730, 475, 140, 32, 25.0f, dark);
    }

private:
    //==============================================================================
    Rectangle<int> scaledRect (int x, int y, int w, int h) const
    {
        return { roundToInt ((float) x * (float) getWidth()  / 1600.0f),
                 roundToInt ((float) y * (float) getHeight() / 900.0f),
                 roundToInt ((float) w * (float) getWidth()  / 1600.0f),
                 roundToInt ((float) h * (float) getHeight() / 900.0f) };
    }

    void drawText (Graphics& g, const String& text, int x, int y, int w, int h,
                   float size, Colour colour) const
    {
        g.setColour (colour);
        g.setFont (Font (FontOptions ("Georgia", size, Font::plain)));
        g.drawFittedText (text, x, y, w, h, Justification::centred, 1);
    }

    void drawReels (Graphics& g) const
    {
        g.setColour (Colour (0xfffca84a).withAlpha (0.35f));
        g.drawLine (620.0f, 765.0f, 990.0f, 765.0f, 3.0f);

        for (int i = 0; i < 2; ++i)
        {
            const float centreX = 620.0f + (float) i * 370.0f;
            const float centreY = 765.0f;
            const float size = 145.0f;

            if (! reelScaled.isValid())
                break;

            Graphics::ScopedSaveState state (g);
            g.addTransform (AffineTransform::rotation (i == 0 ? reelAngle : -reelAngle,
                                                       centreX, centreY));
            g.drawImage (reelScaled, Rectangle<float> (centreX - size * 0.5f, centreY - size * 0.5f,
                                                       size, size));
        }
    }

    void drawLevelMeters (Graphics& g) const
    {
        for (int c = 0; c < 2; ++c)
        {
            const float levelDb = Decibels::gainToDecibels (meters[(size_t) c], -60.0f);
            const int litBars = jlimit (0, 20, roundToInt ((levelDb + 60.0f) / 3.0f));

            for (int n = 0; n < 20; ++n)
            {
                g.setColour (n < litBars ? Colour (0xffffb14f) : Colour (0xff251a11));
                g.fillRoundedRectangle (1500.0f + (float) c * 17.0f, 835.0f - (float) n * 7.0f,
                                        12.0f, 5.0f, 1.0f);
            }
        }
    }

    void refreshScaledImages()
    {
        if (getWidth() <= 0 || getHeight() <= 0)
            return;

        if (panelImage.isValid())
            panelScaled = panelImage.rescaled (getWidth(), getHeight(), Graphics::highResamplingQuality);

        const auto waveRect = scaledRect (18, 212, 1564, 240);
        if (waveImage.isValid())
            waveScaled = waveImage.rescaled (jmax (1, waveRect.getWidth()),
                                             jmax (1, waveRect.getHeight()),
                                             Graphics::mediumResamplingQuality);

        const auto windowRect = scaledRect (500, 682, 620, 165);
        if (windowImage.isValid())
            windowScaled = windowImage.rescaled (jmax (1, windowRect.getWidth()),
                                                 jmax (1, windowRect.getHeight()),
                                                 Graphics::mediumResamplingQuality);

        if (reelImage.isValid())
        {
            const int reelSize = jmax (64, roundToInt (145.0f * (float) getWidth() / 1600.0f * 1.7f));
            reelScaled = reelImage.rescaled (reelSize, reelSize, Graphics::mediumResamplingQuality);
        }
    }

    void captureBank (int bank)
    {
        for (int i = 0; i < numParameters; ++i)
            banks[(size_t) bank][(size_t) i] = processor.getValue (i);
    }

    void switchToOtherBank()
    {
        const int next = 1 - activeBank;

        for (int i = 0; i < numParameters; ++i)
        {
            banks[(size_t) activeBank][(size_t) i] = processor.getValue (i);

            if (auto* parameter = processor.state.getParameter (parameterIds[i]))
            {
                parameter->beginChangeGesture();
                parameter->setValueNotifyingHost (parameter->convertTo0to1 (banks[(size_t) next][(size_t) i]));
                parameter->endChangeGesture();
            }
        }

        activeBank = next;
        abButton.setButtonText (activeBank == 0 ? "A" : "B");
        repaint();
    }

    void showPresetBrowser()
    {
        PopupMenu menu;

        for (int category = 0; category < numFactoryCategories; ++category)
        {
            PopupMenu subMenu;

            for (int item = 0; item < presetsPerCategory; ++item)
            {
                const int index = category * presetsPerCategory + item;
                subMenu.addItem (index + 1, factory[index].name, true,
                                 processor.getProgramIndex() == index);
            }

            menu.addSubMenu (factory[category * presetsPerCategory].category, subMenu);
        }

        // MSVC cannot parse Component::SafePointer<T> (this) inside a lambda
        // init-capture, so build the pointer first and capture it by value.
        const Component::SafePointer<TimeDustEditor> safeEditor (this);

        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&browserButton),
                            [safeEditor] (int result)
                            {
                                if (safeEditor != nullptr && result > 0)
                                    safeEditor->processor.setCurrentProgram (result - 1);
                            });
    }

    void showMenu()
    {
        PopupMenu menu;
        menu.addItem (1, "Reset to Preserved Master");
        menu.addItem (2, "Reset A/B banks");
        menu.addSeparator();
        menu.addItem (3, "Undo", processor.getUndoManager().canUndo());
        menu.addItem (4, "Redo", processor.getUndoManager().canRedo());

        const Component::SafePointer<TimeDustEditor> safeEditor (this);

        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&menuButton),
                            [safeEditor] (int result)
                            {
                                if (safeEditor == nullptr)
                                    return;

                                switch (result)
                                {
                                    case 1:  safeEditor->processor.setCurrentProgram (0); break;
                                    case 2:  safeEditor->captureBank (0);
                                             safeEditor->captureBank (1);
                                             safeEditor->activeBank = 0;
                                             safeEditor->abButton.setButtonText ("A");
                                             break;
                                    case 3:  safeEditor->processor.getUndoManager().undo(); break;
                                    case 4:  safeEditor->processor.getUndoManager().redo(); break;
                                    default: break;
                                }
                            });
    }

    void timerCallback() override
    {
        const String presetLabel = String (factory[processor.getProgramIndex()].name)
                                 + (processor.isProgramModified() ? " *" : "");

        if (presetLabel != presetButton.getButtonText())
            presetButton.setButtonText (presetLabel);

        const String modeText = processor.getValue (mode) > 0.5f ? "EVOLVE" : "STATIC";

        if (modeText != modeButton.getButtonText())
            modeButton.setButtonText (modeText);

        if (undoButton.isEnabled() != processor.getUndoManager().canUndo())
            undoButton.setEnabled (processor.getUndoManager().canUndo());

        if (redoButton.isEnabled() != processor.getUndoManager().canRedo())
            redoButton.setEnabled (processor.getUndoManager().canRedo());

        for (int c = 0; c < 2; ++c)
            meters[(size_t) c] = jmax (processor.getPeakLevel (c), meters[(size_t) c] * 0.86f);

        bool valuesChanged = false;

        for (int i = 0; i < numParameters; ++i)
        {
            const float value = processor.getValue (i);

            if (std::abs (value - displayedValues[(size_t) i]) > 0.0005f)
            {
                displayedValues[(size_t) i] = value;
                valuesChanged = true;
            }
        }

        reelAngle = std::fmod (reelAngle + 0.035f, MathConstants<float>::twoPi);

        // PERF FIX: the panel is pre-scaled and only the animation strip is
        // repainted at full rate; the whole editor repaints only when a value changed.
        if (valuesChanged)
            repaint();
        else
            repaint (animationArea);
    }

    //==============================================================================
    TimeDustProcessor& processor;
    TimeDustLookAndFeel lookAndFeel;

    Image panelImage, waveImage, reelImage, windowImage;
    Image panelScaled, waveScaled, reelScaled, windowScaled;

    std::array<Slider, 9> sliders;
    std::array<std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment>, 9> sliderAttachments;

    TextButton browserButton { "PRESET BROWSER" }, previousButton { "<" }, nextButton { ">" },
               presetButton { "Preserved Master" }, modeButton { "STATIC" }, abButton { "A" },
               undoButton { "Undo" }, redoButton { "Redo" }, menuButton { "Menu" };

    std::array<std::array<float, (size_t) numParameters>, 2> banks {};
    std::array<float, (size_t) numParameters> displayedValues {};
    std::array<float, 2> meters {};

    float reelAngle = 0.0f;
    int activeBank = 0;
    Rectangle<int> animationArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TimeDustEditor)
};

//==============================================================================
AudioProcessorEditor* TimeDustProcessor::createEditor()
{
    return new TimeDustEditor (*this);
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TimeDustProcessor();
}
