#pragma once

// Anzeige von FH Bass Control: Oszilloskop der tiefen Welle (Bass unter der Weiche), auf steigende Nulldurchgänge
// getriggert. Eingang als blasse Linie, Ausgang in pc mit Glow, Peak-Control-Grenze gestrichelt, rechts die
// Absenkung durch Peak Control. Farben nur aus dem Alu-Theme oder der Plugin-Farbe pc.

#include "PbPlugin.h"
#include "BassControlDsp.h"
#include <functional>
#include <vector>

class ScopeDisplay : public pb::Display,
                     public juce::SettableTooltipClient,
                     private juce::Timer
{
public:
    ScopeDisplay (BassControlDsp& source, std::function<float()> frequency)
        : dsp (&source), freq (std::move (frequency))
    {
        in.resize (maxWindow);
        out.resize (maxWindow);
        startTimerHz (30);
    }

    ~ScopeDisplay() override { stopTimer(); }

    /** Für das Editor-Bild: anderen DSP (mit Testsignal gefüllt) zeigen. */
    void showStatic (BassControlDsp& source)
    {
        dsp = &source;
        for (int k = 0; k < 30; ++k)
            capture();
        repaint();
    }

    void paintBackground (juce::Graphics& g, juce::Rectangle<float>, const ds::AluTheme& t, juce::Colour) override
    {
        const auto plot = plotArea();
        // Raster (Soll-Bild): senkrecht alle 20 ms, waagerecht nur die Nulllinie
        for (int k = 1; k < 4; ++k)
        {
            const float x = plot.getX() + plot.getWidth() * (float) k / 4.0f;
            g.setColour (t.grid);
            g.fillRect (juce::Rectangle<float> (x, plot.getY(), 1.0f, plot.getHeight()));
        }
        g.setColour (t.gridStrong);
        g.fillRect (juce::Rectangle<float> (plot.getX(), plot.getCentreY(), plot.getWidth(), 1.0f));

        // Zeitachse unten (Fenster 80 ms)
        g.setFont (ds::alu::scaleFont());
        g.setColour (t.scale);
        for (int k = 0; k <= 4; ++k)
        {
            const float x = plot.getX() + plot.getWidth() * (float) k / 4.0f;
            const float left = k == 0 ? x : k == 4 ? x - 48.0f : x - 24.0f;
            g.drawText (juce::String (k * 20) + " ms", juce::Rectangle<float> (left, plot.getBottom() + 3.0f, 48.0f, 13.0f),
                        k == 0 ? juce::Justification::centredLeft : k == 4 ? juce::Justification::centredRight
                                                                           : juce::Justification::centred);
        }

        // Meter-Schiene rechts
        const auto m = meterArea();
        g.setColour (t.ledOff);
        g.fillRoundedRectangle (m, 2.0f);
        for (float db : { 0.0f, 6.0f, 12.0f })
        {
            const float y = m.getY() + m.getHeight() * db / 12.0f;
            g.setColour (t.scale);
            g.drawText (db == 0.0f ? "0" : ds::alu::withRealMinus ("-" + juce::String ((int) db)),
                        juce::Rectangle<float> (m.getRight() + 4.0f, y - 6.0f, 26.0f, 13.0f), juce::Justification::centredLeft);
        }
    }

    void paintContent (juce::Graphics& g, juce::Rectangle<float>, const ds::AluTheme& t, juce::Colour pc) override
    {
        const auto plot = plotArea();
        const float half = plot.getHeight() * 0.5f * 0.8f, mid = plot.getCentreY();
        const float scale = 1.0f / juce::jmax (0.02f, shownPeak);
        const auto yFor = [&] (float v) { return mid - juce::jlimit (-1.1f, 1.1f, v * scale) * half; };

        const int len = juce::jmin (window, (int) in.size());
        auto pathOf = [&] (const std::vector<float>& v)
        {
            juce::Path p;
            const int cols = juce::jmax (2, (int) plot.getWidth());
            for (int c = 0; c <= cols; ++c)
            {
                const int idx = juce::jlimit (0, len - 1, (int) ((float) c / (float) cols * (float) (len - 1)));
                const float x = plot.getX() + (float) c * plot.getWidth() / (float) cols, y = yFor (v[(size_t) idx]);
                if (c == 0) p.startNewSubPath (x, y);
                else        p.lineTo (x, y);
            }
            return p;
        };

        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (plot.toNearestInt());

            // Grenze von Peak Control (gestrichelt, oben und unten)
            if (shownCeiling > 0.0f && shownCeiling * scale < 1.2f)   // nur, wenn die Grenze im Bild liegt
                for (float sign : { 1.0f, -1.0f })
                {
                    const float y = yFor (sign * shownCeiling);
                    juce::Path line;
                    line.startNewSubPath (plot.getX(), y);
                    line.lineTo (plot.getRight(), y);
                    juce::Path dashed;
                    const float dash[] = { 5.0f, 4.0f };
                    juce::PathStrokeType (1.0f).createDashedStroke (dashed, line, dash, 2);
                    g.setColour (pc.withAlpha (0.55f));
                    g.fillPath (dashed);
                }

            g.setColour (t.readout.withAlpha (0.30f));
            g.strokePath (pathOf (in), juce::PathStrokeType (1.2f));
            ds::alu::strokeGlow (g, pathOf (out), pc, 2.0f, 2.2f);
        }

        // Statuszeile oben links (7a, Kit): pc, 11 px SemiBold, Großbuchstaben, Einheiten bleiben
        drawStatus (g, plot, pb::tr ("label.scope", juce::roundToInt (freq())), juce::Justification::topLeft);

        // Absenkung durch Peak Control, von oben
        const auto m = meterArea();
        const float reduction = juce::jlimit (0.0f, 1.0f, shownReduction / 12.0f);
        ds::alu::drawReductionBar (g, m, reduction, reduction, pc, t);
        g.setFont (ds::alu::scaleFont());
        g.setColour (t.scale);
        g.drawText (pb::tr ("label.peak"), juce::Rectangle<float> (m.getX() - 14.0f, m.getY() - 16.0f, m.getWidth() + 28.0f, 13.0f),
                    juce::Justification::centred);
    }

private:
    static constexpr int maxWindow = 8192;

    BassControlDsp* dsp;
    std::function<float()> freq;
    std::vector<float> in, out;
    int window = 3840;
    float shownPeak = 0.1f, shownCeiling = 0.0f, shownReduction = 0.0f;

    juce::Rectangle<float> plotArea() const
    {
        return wellArea().reduced (10.0f, 8.0f).withTrimmedBottom (14.0f).withTrimmedRight (46.0f);
    }

    juce::Rectangle<float> meterArea() const
    {
        const auto p = plotArea();
        return { p.getRight() + 12.0f, p.getY() + 18.0f, 6.0f, p.getHeight() - 22.0f };
    }

    void capture()
    {
        window = juce::jlimit (256, maxWindow, (int) (dsp->getSampleRate() * 0.08));
        const int end = dsp->ringWrite.load (std::memory_order_acquire);
        constexpr int mask = BassControlDsp::ringSize - 1;
        const auto at = [&] (const std::array<float, BassControlDsp::ringSize>& r, int i) { return r[(size_t) (i & mask)]; };

        // Trigger: letzter steigender Nulldurchgang des Eingangs, so dass danach ein ganzes Fenster passt
        int start = end - window - 1;
        float peakIn = 0.0f;
        for (int k = 0; k < window; ++k)
            peakIn = juce::jmax (peakIn, std::abs (at (dsp->ringIn, start + k)));
        const float hysteresis = peakIn * 0.02f;
        for (int k = 0; k < 4096; ++k)
        {
            const int i = end - window - 1 - k;
            if (at (dsp->ringIn, i - 1) <= 0.0f && at (dsp->ringIn, i) > 0.0f &&at (dsp->ringIn, i + 8) > hysteresis)
            {
                start = i;
                break;
            }
        }

        float peakNow = 0.0f;
        for (int k = 0; k < window; ++k)
        {
            in[(size_t) k] = at (dsp->ringIn, start + k);
            out[(size_t) k] = at (dsp->ringOut, start + k);
            peakNow = juce::jmax (peakNow, std::abs (in[(size_t) k]), std::abs (out[(size_t) k]));
        }

        // Maßstab weich nachführen (schnell größer, langsam kleiner)
        shownPeak = peakNow > shownPeak ? peakNow : shownPeak * 0.97f + peakNow * 0.03f;
        shownCeiling = dsp->ceiling.load();
        const float red = dsp->peakReductionDb.load();
        shownReduction = red > shownReduction ? red : shownReduction * 0.85f + red * 0.15f;
    }

    void timerCallback() override
    {
        capture();
        repaint();
    }
};
