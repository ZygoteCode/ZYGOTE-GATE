// zygate_ui_snapshot - renders the plugin editor off-screen to a PNG after processing synthetic
// speech-like audio over a noise floor, so the interface can be reviewed without a host.
//
//   zygate_ui_snapshot <out.png> [width height [main|curves|engineering[-cb]] [scale]]
//
// scale (e.g. 2) renders at that pixel density (HiDPI check); a page name ending in -cb uses the
// colour-blind palette (not stored as the user's preference).

#include "PluginEditor/PluginEditor.h"
#include "PluginProcessor/PluginProcessor.h"

#include <cmath>

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("usage: zygate_ui_snapshot <out.png> [width height [main|curves|engineering[-cb]] [scale]]\n");
        return 2;
    }
    const juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    const int width = argc >= 4 ? std::atoi (argv[2]) : 1280;
    const int height = argc >= 4 ? std::atoi (argv[3]) : 930;
    juce::String pageName = argc >= 5 ? juce::String (argv[4]) : juce::String ("main");
    const float scale = argc >= 6 ? (float) std::atof (argv[5]) : 1.0f;
    const bool colourBlind = pageName.endsWith ("-cb");
    if (colourBlind)
        pageName = pageName.dropLastCharacters (3);

    juce::ScopedJuceInitialiser_GUI juceInit;
    zygote::ZygoteGateProcessor processor;
    if (auto* mode = processor.getValueTreeState().getParameter (zygote::params::id::mode))
        mode->setValueNotifyingHost (mode->convertTo0to1 ((float) zygote::dsp::ZscaMode::Podcast));
    zygote::params::applyModeDefaults (processor.getValueTreeState(), zygote::dsp::ZscaMode::Podcast);
    if (auto* neural = processor.getValueTreeState().getParameter (zygote::params::id::neuralMode); neural != nullptr && processor.hasNeuralModel())
        neural->setValueNotifyingHost (neural->convertTo0to1 ((float) zygote::dsp::NeuralMode::Live));
    const double fs = 48000.0;
    const int block = 480; // 10 ms
    processor.setPlayConfigDetails (2, 2, fs, block);
    processor.prepareToPlay (fs, block);

    std::unique_ptr<juce::AudioProcessorEditor> editorBase (processor.createEditorAndMakeActive());
    auto* editor = dynamic_cast<zygote::ZygoteGateEditor*> (editorBase.get());
    if (editor == nullptr)
        return 1;
    editor->setSize (width, height);
    if (pageName == "engineering")
        editor->setCentreView (zygote::ZygoteGateEditor::CentreView::Engineering);
    else if (pageName == "curves")
        editor->setCentreView (zygote::ZygoteGateEditor::CentreView::Curves);
    if (colourBlind)
        editor->setColourBlindPalette (true, false);

    // ~6 s: words (syllables with decaying tails, a pitch that falls and trembles, formants that move:
    // the neural gate takes a steady buzzer for a machine), pauses with room noise at about -66 dBFS,
    // a breath before each phrase and an occasional loud peak for the limiter.
    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;
    juce::Random rng (42);
    double phase = 0.0, env = 0.0, shakeFrom = 0.0, shakeTo = 0.0;
    const int totalBlocks = 700;
    for (int b = 0; b < totalBlocks; ++b)
    {
        const double t0 = b * block / fs;
        for (int i = 0; i < block; ++i)
        {
            const double t = t0 + i / fs;
            const double inPhrase = std::fmod (t, 3.0);
            const bool speaking = inPhrase > 0.35 && inPhrase < 1.75;
            const double syl = std::fmod (inPhrase, 0.22);
            const double target = speaking ? (syl < 0.15 ? 0.25 * (1.0 + 0.4 * std::sin (t * 2.1)) : 0.02) : 0.0;
            env = target > env ? target + 0.995 * (env - target) : target + 0.9993 * (env - target);
            const int beat = (b * block + i) % 960;
            if (beat == 0)
            {
                shakeFrom = shakeTo;
                shakeTo = rng.nextDouble() + rng.nextDouble() + rng.nextDouble() - 1.5;
            }
            const double fall = juce::jlimit (0.0, 1.0, (inPhrase - 0.35) / 1.4);
            const double f0 = 135.0 * std::pow (2.0, 0.3 * std::cos (juce::MathConstants<double>::pi * fall)) * (1.0 + 0.024 * (shakeFrom + (shakeTo - shakeFrom) * beat / 960.0));
            phase = std::fmod (phase + 2.0 * juce::MathConstants<double>::pi * f0 / fs, 2.0 * juce::MathConstants<double>::pi);
            const double w = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * inPhrase / 0.44); // from vowel to vowel
            const double formants[4][3] = { { 750.0 - 400.0 * w, 90.0, 1.0 }, { 1200.0 + 900.0 * w, 110.0, 0.6 }, { 2550.0 + 250.0 * w, 160.0, 0.25 }, { 3400.0, 220.0, 0.15 } };
            double v = 0.0;
            for (int k = 1; k <= 30; ++k)
            {
                double a = 0.01 / k;
                for (const auto& f : formants)
                    a += f[2] / ((1.0 + std::pow ((k * f0 - f[0]) / f[1], 2.0)) * std::pow ((double) k, 0.6));
                v += a * std::sin (k * phase);
            }
            v *= 2.2 * env;
            if (inPhrase > 0.05 && inPhrase < 0.3)
                v += 0.012 * std::sin (juce::MathConstants<double>::pi * (inPhrase - 0.05) / 0.25) * (rng.nextFloat() * 2.0f - 1.0f); // breath
            if (std::fmod (t + 1.0, 3.0) < 0.004)
                v += 0.9 * (rng.nextFloat() * 2.0f - 1.0f); // occasional peak
            v += 0.0006 * (rng.nextFloat() * 2.0f - 1.0f);  // room noise (about -66 dBFS)
            buffer.setSample (0, i, (float) v);
            buffer.setSample (1, i, (float) (v * 0.95));
        }
        processor.processBlock (buffer, midi);
        if (b % 2 == 0)
            editor->refreshFromProcessor();
    }

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, scale);
    out.deleteFile();
    juce::FileOutputStream stream (out);
    juce::PNGImageFormat png;
    if (! stream.openedOk() || ! png.writeImageToStream (image, stream))
        return 1;
    std::printf ("wrote %s (%dx%d)\n", out.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    editorBase.reset();
    return 0;
}
