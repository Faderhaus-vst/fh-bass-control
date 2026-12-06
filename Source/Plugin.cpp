#include "PbPlugin.h"
#include "BassControlDsp.h"
#include "ScopeDisplay.h"

using namespace juce;

/** FH Bass Control: Balance Punch/Sustain, Punch, Sustain Power, Peak Control, Bass-Gain, Oszilloskop. Latenz 0. */
class BassControlProcessor : public pb::Processor
{
public:
    BassControlProcessor() : pb::Processor (createLayout()) {}

    static pb::Layout createLayout()
    {
        pb::Layout layout;
        layout.add (pb::hzParam ("freq", "param.freq", 60.0f, 300.0f, 120.0f));
        layout.add (pb::floatParam ("balance", "param.balance", -100.0f, 100.0f, 0.0f, "%", 0.0f, 0));
        layout.add (pb::percentParam ("punch", "param.punch", 0.0f));
        layout.add (pb::percentParam ("sustain", "param.sustain", 0.0f));
        layout.add (pb::percentParam ("peak", "param.peak", 0.0f));
        layout.add (pb::dbParam ("gain", "param.gain", -12.0f, 12.0f, 0.0f));
        layout.add (pb::boolParam ("solo", "param.solo", false));
        return layout;
    }

    StringArray getEditorParameters() const override { return { "freq", "balance", "punch", "sustain", "peak", "gain", "solo" }; }
    Point<int> getEditorSize() const override { return { 820, 400 }; }
    Colour getPluginColour() const override { return Colour (0xffff6a3d); }   // Schema 7b: Bass Control

    // Bass-Pegel ist ein Pegel (Fader, 7b); Sustain Power ist keine Hüllkurven-Sustain-Zeit (ohne Symbol)
    pb::ControlStyle getControlStyle (const String& id) const override
    {
        pb::ControlStyle s;
        if (id == "gain")    s.widget = pb::Widget::fader;
        if (id == "sustain") s.function = pb::Function::none;
        return s;
    }

    // Werks-Presets: je Kategorie von zurückhaltend bis extrem. Nur Abweichungen vom Standard
    // (120 Hz, Balance 0 %, Punch 0 %, Sustain Power 0 %, Peak Control 0 %, Gain 0 dB, Solo aus).
    std::vector<pb::Preset> getFactoryPresets() const override
    {
        return {
            { "cat.master", "preset.limiterFriendly", { { "peak", 45 } } },
            { "cat.master", "preset.masterBalance",   { { "balance", -20 }, { "peak", 30 } } },
            { "cat.master", "preset.fullerLows",      { { "balance", 15 }, { "sustain", 30 }, { "peak", 25 } } },
            { "cat.master", "preset.tightMaster",     { { "freq", 100 }, { "punch", 25 }, { "peak", 55 } } },

            { "cat.kickBass", "preset.kickForward",   { { "freq", 110 }, { "balance", -50 }, { "punch", 40 } } },
            { "cat.kickBass", "preset.punchyBass",    { { "freq", 160 }, { "balance", -30 }, { "punch", 50 } } },
            { "cat.kickBass", "preset.sustained808",  { { "freq", 90 }, { "balance", 50 }, { "sustain", 50 }, { "peak", 40 } } },
            { "cat.kickBass", "preset.tamePeaks",     { { "freq", 150 }, { "peak", 80 } } },

            { "cat.bus", "preset.drumBus",            { { "freq", 130 }, { "punch", 35 }, { "peak", 30 } } },
            { "cat.bus", "preset.groovyBus",          { { "balance", 20 }, { "sustain", 25 } } },

            { "Kreativ", "preset.allPunch",           { { "balance", -100 }, { "punch", 100 } } },
            { "Kreativ", "preset.allSustain",         { { "balance", 100 }, { "sustain", 100 }, { "peak", 60 } } },
        };
    }

    std::unique_ptr<Component> createDisplay() override
    {
        auto d = std::make_unique<ScopeDisplay> (dsp, [this] { return param ("freq"); });
        pb::setTooltipKey (*d, "tip.display");

        // Editor-Bild ohne Host: echter DSP-Lauf mit einem Testsignal (Kick + Bass)
        if (SystemStats::getEnvironmentVariable ("PB_DEMO", {}).isNotEmpty())
        {
            demo = std::make_unique<BassControlDsp>();
            constexpr double sr = 48000.0;
            demo->prepare (sr, 1000, 2);
            AudioBuffer<float> b (2, 1000);
            int pos = 0;
            const int total = (int) (sr * 1.14);   // endet kurz nach einem Schlag
            while (pos < total)
            {
                for (int i = 0; i < b.getNumSamples(); ++i, ++pos)
                {
                    const double t = pos / sr, beat = std::fmod (t, 0.5);
                    double x = 0.8 * std::exp (-beat / 0.09) * std::sin (MathConstants<double>::twoPi * (50.0 + 70.0 * std::exp (-beat / 0.015)) * beat);
                    x += 0.22 * std::sin (MathConstants<double>::twoPi * 55.0 * t);
                    x += 0.05 * std::sin (MathConstants<double>::twoPi * 880.0 * t);
                    b.setSample (0, i, (float) x);
                    b.setSample (1, i, (float) x);
                }
                demo->process (b, settings());
            }
            d->showStatic (*demo);
        }
        return d;
    }

    void prepareDsp (double newSampleRate, int maxBlockSize, int numChannels) override
    {
        dsp.prepare (newSampleRate, maxBlockSize, numChannels);
    }

    void resetDsp() override { dsp.reset(); }

    void processDsp (AudioBuffer<float>& buffer) override { dsp.process (buffer, settings()); }

private:
    BassControlDsp::Settings settings() const
    {
        BassControlDsp::Settings s;
        s.freqHz = param ("freq");
        s.balance = param ("balance") / 100.0f;
        s.punch = param ("punch");
        s.sustain = param ("sustain");
        s.peak = param ("peak");
        s.gainDb = param ("gain");
        s.solo = param ("solo") > 0.5f;
        return s;
    }

    BassControlDsp dsp;
    std::unique_ptr<BassControlDsp> demo;   // nur für das Editor-Bild (PB_DEMO)
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BassControlProcessor(); }
