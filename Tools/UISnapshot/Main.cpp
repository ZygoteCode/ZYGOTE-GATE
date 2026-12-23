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

    // ~6 s: words (vowel-like syllables with decaying tails), pauses with room noise at about
    // -66 dBFS, a breath before each phrase and an occasional loud peak for the limiter.
    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;
    juce::Random rng (42);
    double phase = 0.0, env = 0.0;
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
            phase += 2.0 * juce::MathConstants<double>::pi * 150.0 / fs;
            double v = 0.0;
            for (int k = 1; k < 18; ++k)
                v += std::sin (k * phase) / k;
            v *= env;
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
