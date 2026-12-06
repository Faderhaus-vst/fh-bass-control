// Messprogramm für FH Bass Control - läuft im Release-CI, Release nur wenn alles grün ist.
#include "BassControlDsp.h"
#include "PbTest.h"

using pbtest::Buffer;

namespace
{
    constexpr double sr = 48000.0;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    /** Bass-Schläge: 55 Hz, Ausklang 150 ms, alle 0,5 s. */
    Buffer kicks (double seconds, double hz = 55.0, float amp = 0.6f)
    {
        auto b = pbtest::silence (seconds, sr);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr, beat = std::fmod (t, 0.5);
            const float x = amp * (float) (std::exp (-beat / 0.15) * std::sin (twoPi * hz * beat));
            b.setSample (0, i, x);
            b.setSample (1, i, x);
        }
        return b;
    }

    void addSine (Buffer& b, double hz, float amp)
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.addSample (ch, i, amp * (float) std::sin (twoPi * hz * i / sr));
    }

    Buffer processed (Buffer b, const BassControlDsp::Settings& s, int channels = 2, int block = 512)
    {
        BassControlDsp dsp;
        dsp.prepare (sr, block, channels);
        for (int pos = 0; pos < b.getNumSamples(); pos += block)
        {
            Buffer view (b.getArrayOfWritePointers(), b.getNumChannels(), pos, juce::jmin (block, b.getNumSamples() - pos));
            dsp.process (view, s);
        }
        return b;
    }

    float crestDb (const Buffer& b)
    {
        const int start = b.getNumSamples() / 2, len = b.getNumSamples() - start;
        return pbtest::toDb (pbtest::peak (b, start, len)) - pbtest::rmsDb (b, start, len);
    }

    float sineDb (const Buffer& b, double hz)
    {
        const int start = b.getNumSamples() / 2;
        return pbtest::toDb (pbtest::magnitudeAt (b, hz, sr, 0, start, b.getNumSamples() - start));
    }

    /** Pegel im Ausklang (250..450 ms nach dem Schlag) und Spitze im Anschlag (0..40 ms), über die Schläge ab 1 s. */
    void beatLevels (const Buffer& b, float& attackPeakDb, float& tailRmsDb)
    {
        float pk = 0.0f;
        double sum = 0.0;
        int count = 0;
        const int beat = (int) (sr * 0.5);
        for (int start = 2 * beat; start + beat <= b.getNumSamples(); start += beat)
        {
            pk = juce::jmax (pk, pbtest::peak (b, start, (int) (sr * 0.04)));
            const int t0 = start + (int) (sr * 0.25), len = (int) (sr * 0.2);
            const float r = pbtest::rms (b, t0, len);
            sum += (double) r * r;
            ++count;
        }
        attackPeakDb = pbtest::toDb (pk);
        tailRmsDb = pbtest::toDb ((float) std::sqrt (sum / juce::jmax (1, count)));
    }
}

int main()
{
    pbtest::Report r ("FH Bass Control");
    BassControlDsp::Settings neutral;

    // Stille bleibt Stille
    {
        BassControlDsp::Settings s; s.punch = 1.0f; s.sustain = 1.0f; s.peak = 1.0f; s.gainDb = 12.0f; s.balance = 1.0f;
        r.check (pbtest::peak (processed (pbtest::silence (0.5, sr), s)) < 1.0e-6f, "Stille bleibt still (alles auf Maximum)");
    }

    // Neutral: Frequenzgang flach
    for (double hz : { 30.0, 80.0, 120.0, 300.0, 1000.0, 8000.0 })
    {
        const float db = sineDb (processed (pbtest::sine (hz, 2.0, sr, 0.5f), neutral), hz) - pbtest::toDb (0.5f);
        r.check (pbtest::near (db, 0.0f, 0.1f), "neutral flach bei " + juce::String (hz, 0) + " Hz: " + pbtest::fmt (db) + " dB");
    }

    // Latenz 0
    {
        auto x = processed (pbtest::impulse (4800, 100), neutral);
        const int at = pbtest::indexOfPeak (x) - 100;
        r.check (at >= 0 && at <= 2, "Latenz 0: Impuls kommt bei " + juce::String (at) + " Samples");
    }

    const auto in = kicks (4.0);
    float inAttack = 0, inTail = 0;
    beatLevels (processed (in, neutral), inAttack, inTail);
    const float c0 = crestDb (processed (in, neutral));

    // Balance: Punch-Seite macht Schläge spitzer, Sustain-Seite hebt den Ausklang
    {
        BassControlDsp::Settings p; p.balance = -1.0f;
        BassControlDsp::Settings s; s.balance = 1.0f;
        const float cP = crestDb (processed (in, p));
        float a = 0, tail = 0;
        beatLevels (processed (in, s), a, tail);
        r.check (cP - c0 > 1.5f, "Balance -100 % (Punch): Scheitelfaktor +" + pbtest::fmt (cP - c0) + " dB (> 1,5)");
        r.check ((tail - a) - (inTail - inAttack) > 2.0f,
                 "Balance +100 % (Sustain): Ausklang gegenüber Anschlag +" + pbtest::fmt ((tail - a) - (inTail - inAttack)) + " dB (> 2)");
    }

    // Punch: nur Anschläge lauter
    {
        BassControlDsp::Settings s; s.punch = 1.0f;
        float a = 0, tail = 0;
        beatLevels (processed (in, s), a, tail);
        r.check (a - inAttack > 2.0f, "Punch 100 %: Anschlag +" + pbtest::fmt (a - inAttack) + " dB (> 2)");
        r.check (std::abs (tail - inTail) < 1.0f, "Punch 100 %: Ausklang fast gleich (" + pbtest::fmt (tail - inTail) + " dB)");
    }

    // Sustain Power: Ausklang lauter, Anschlag bleibt
    {
        BassControlDsp::Settings s; s.sustain = 1.0f;
        float a = 0, tail = 0;
        beatLevels (processed (in, s), a, tail);
        r.check (tail - inTail > 3.0f, "Sustain Power 100 %: Ausklang +" + pbtest::fmt (tail - inTail) + " dB (> 3)");
        // Ohne Lookahead wird die Anhebung des vorigen Ausklangs beim neuen Anschlag absichtlich in 4 ms zurückgenommen
        // (schneller wäre ein Klick, siehe Knack-Test unten) - die ersten Millisekunden des Anschlags sind daher etwas lauter.
        r.check (std::abs (a - inAttack) < 2.0f, "Sustain Power 100 %: Anschlag fast gleich (" + pbtest::fmt (a - inAttack) + " dB, < 2)");
    }

    // Peak Control: Bass-Spitzen sinken, gleichmäßiger Bass bleibt unberührt
    {
        auto mixIn = kicks (4.0, 55.0, 0.8f);
        addSine (mixIn, 45.0, 0.1f);
        BassControlDsp::Settings s; s.peak = 1.0f;
        const auto x = processed (mixIn, s), ref = processed (mixIn, neutral);
        const int half = x.getNumSamples() / 2;
        const float drop = pbtest::peakDb (ref, half) - pbtest::peakDb (x, half);
        r.check (drop > 3.0f, "Peak Control 100 %: Bass-Spitze -" + pbtest::fmt (drop) + " dB (> 3)");
        r.check (crestDb (ref) - crestDb (x) > 2.0f, "Peak Control 100 %: Scheitelfaktor -" + pbtest::fmt (crestDb (ref) - crestDb (x)) + " dB (> 2)");

        const auto steady = pbtest::sine (60.0, 2.0, sr, 0.5f);
        const float d = sineDb (processed (steady, s), 60.0) - sineDb (steady, 60.0);
        r.check (pbtest::near (d, 0.0f, 0.2f), "Peak Control 100 %: gleichmäßiger 60 Hz-Ton unverändert (" + pbtest::fmt (d) + " dB)");
    }

    // Nur im Bassbereich: 2 kHz bleibt bei allem auf Maximum
    {
        auto mixIn = kicks (3.0);
        addSine (mixIn, 2000.0, 0.2f);
        BassControlDsp::Settings s; s.balance = -1.0f; s.punch = 1.0f; s.sustain = 1.0f; s.peak = 1.0f; s.gainDb = 12.0f;
        const float d = sineDb (processed (mixIn, s), 2000.0) - sineDb (mixIn, 2000.0);
        r.check (pbtest::near (d, 0.0f, 0.2f), "2 kHz unverändert bei allem auf Maximum: " + pbtest::fmt (d) + " dB");
        s.balance = 1.0f; s.gainDb = -12.0f;
        const float d2 = sineDb (processed (mixIn, s), 2000.0) - sineDb (mixIn, 2000.0);
        r.check (pbtest::near (d2, 0.0f, 0.2f), "2 kHz unverändert bei Sustain-Seite/Gain -12: " + pbtest::fmt (d2) + " dB");
    }

    // Gain wirkt nur unter der Frequenz
    {
        BassControlDsp::Settings s; s.gainDb = 6.0f;
        const auto lo = pbtest::sine (40.0, 2.0, sr, 0.25f);
        const float d = sineDb (processed (lo, s), 40.0) - sineDb (lo, 40.0);
        r.check (d > 5.5f && d < 6.3f, "Gain +6 dB bei 40 Hz: " + pbtest::fmt (d) + " dB");
        const auto hi = pbtest::sine (1500.0, 2.0, sr, 0.25f);
        const float dHi = sineDb (processed (hi, s), 1500.0) - sineDb (hi, 1500.0);
        r.check (pbtest::near (dHi, 0.0f, 0.1f), "Gain +6 dB: 1,5 kHz unverändert " + pbtest::fmt (dHi) + " dB");
    }

    // Kein Knacken bei hohem Punch: die Gain-Modulation des Basses darf keine Höhen (Klicks) erzeugen.
    // Gemessen wird die Spitze über 400 Hz (Hochpass 8. Ordnung) dessen, was das Plugin am Signal ändert,
    // relativ zur Spitze des Ausgangs. Punch: unter -58 dB (0.1.0 mit 0,3-ms-Hüllkurve und 1-ms-Gain lag bei -48..-60 dB,
    // hörbares Knacken laut Hörtest). Sustain-Seite: unter -50 dB (die Anhebung muss beim Anschlag ohne Lookahead weichen).
    {
        const auto hfPeak = [] (const Buffer& b)
        {
            juce::IIRFilter f[4];
            for (auto& x : f)
                x.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 400.0, 0.7071));
            float pk = 0.0f;
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                float v = b.getSample (0, i);
                for (auto& x : f)
                    v = x.processSingleSampleRaw (v);
                if (i > (int) (sr * 0.05))   // Einschwingen des Prüffilters überspringen
                    pk = juce::jmax (pk, std::abs (v));
            }
            return pk;
        };

        // Prüfsignale: Kick, 808 mit Tonhöhenfall, Sinus-Bursts mit Note-On bei beliebiger Phase, Bassnoten mit Wechseln
        std::vector<std::pair<juce::String, Buffer>> signals;
        signals.push_back ({ "Kick", kicks (3.0) });
        {
            auto b = pbtest::silence (3.0, sr);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const double t = std::fmod (i / sr, 1.0);
                const double phase = twoPi * (45.0 * t + 40.0 * 0.03 * (1.0 - std::exp (-t / 0.03)));
                const float x = 0.7f * (float) (std::exp (-t / 0.6) * std::sin (phase));
                b.setSample (0, i, x);
                b.setSample (1, i, x);
            }
            signals.push_back ({ "808", b });
        }
        {
            auto b = pbtest::silence (3.0, sr);
            juce::Random rng (11);
            for (int start = 0; start < b.getNumSamples(); start += (int) (sr * 0.4))
            {
                const double ph = rng.nextDouble() * twoPi;
                const int len = (int) (sr * 0.15), ramp = (int) (sr * 0.01);   // 10 ms Ein-/Ausblenden (Signal selbst ohne Klick)
                for (int i = 0; i < len && start + i < b.getNumSamples(); ++i)
                {
                    const float env = (float) juce::jmin (1.0, juce::jmin (i, len - i) / (double) ramp);
                    const float x = 0.6f * env * (float) std::sin (ph + twoPi * 55.0 * i / sr);
                    b.setSample (0, start + i, x);
                    b.setSample (1, start + i, x);
                }
            }
            signals.push_back ({ "Sinus-Bursts", b });
        }
        {
            auto b = pbtest::silence (3.0, sr);
            double phase = 0.0;
            float amp = 0.0f;
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const int note = (int) (i / (sr * 0.25));
                const double hz = note % 3 == 0 ? 41.2 : note % 3 == 1 ? 55.0 : 73.4;
                const float target = note % 2 == 0 ? 0.6f : 0.2f;   // Note-On mit wechselnder Stärke
                amp += (target - amp) * 0.002f;                     // ~10 ms Übergang
                phase += twoPi * hz / sr;
                const float x = amp * (float) std::sin (phase);
                b.setSample (0, i, x);
                b.setSample (1, i, x);
            }
            signals.push_back ({ "Bassnoten", b });
        }

        BassControlDsp::Settings hard; hard.punch = 1.0f;
        BassControlDsp::Settings hardest; hardest.punch = 1.0f; hardest.balance = -1.0f;
        BassControlDsp::Settings sus; sus.sustain = 1.0f; sus.balance = 1.0f;
        for (auto& [name, sig] : signals)
            for (auto* s : { &hard, &hardest, &sus })
            {
                const juce::String what = s == &hard ? ", Punch 100 %" : s == &hardest ? ", Punch 100 % + Balance -100 %"
                                                                                       : ", Sustain Power 100 % + Balance +100 %";
                // Änderung durch das Plugin = Ausgang - neutraler Ausgang = (Gain - 1) * Bass. Der Bass selbst hat
                // über 400 Hz praktisch nichts (Weiche 24 dB/Okt.), Anteile darüber sind also Klicks der Modulation.
                const auto ref = processed (sig, neutral), y = processed (sig, *s);
                Buffer change (y);
                change.addFrom (0, 0, ref, 0, 0, ref.getNumSamples(), -1.0f);
                const float relDb = pbtest::toDb (hfPeak (change)) - pbtest::peakDb (y);
                const float limit = s == &sus ? -50.0f : -58.0f;
                r.check (relDb < limit,
                         "kein Knacken, " + name + what + ": Klick-Anteil über 400 Hz " + pbtest::fmt (relDb, 1)
                         + " dB unter Spitze (< " + pbtest::fmt (limit, 0) + ")");
            }
    }

    // Solo
    {
        auto x = pbtest::sine (50.0, 2.0, sr, 0.25f);
        addSine (x, 2000.0, 0.25f);
        BassControlDsp::Settings s; s.solo = true;
        const auto y = processed (x, s);
        r.check (sineDb (y, 2000.0) < sineDb (x, 2000.0) - 40.0f, "Solo: 2 kHz um mehr als 40 dB leiser");
        r.check (sineDb (y, 50.0) > sineDb (x, 50.0) - 1.0f, "Solo: 50 Hz bleibt");
    }

    // Keine Knackser beim Verstellen aller Regler
    {
        BassControlDsp dsp;
        dsp.prepare (sr, 256, 2);
        auto x = pbtest::sine (70.0, 3.0, sr, 0.3f);
        const float inStep = pbtest::maxStep (x);
        juce::Random rng (9);
        for (int pos = 0; pos < x.getNumSamples(); pos += 256)
        {
            BassControlDsp::Settings s;
            s.freqHz = 60.0f + rng.nextFloat() * 240.0f;
            s.balance = rng.nextFloat() * 2.0f - 1.0f;
            s.punch = rng.nextFloat();
            s.sustain = rng.nextFloat();
            s.peak = rng.nextFloat();
            s.gainDb = rng.nextFloat() * 24.0f - 12.0f;
            s.solo = rng.nextInt (8) == 0;
            Buffer view (x.getArrayOfWritePointers(), 2, pos, juce::jmin (256, x.getNumSamples() - pos));
            dsp.process (view, s);
        }
        const float step = pbtest::maxStep (x);
        r.check (pbtest::allFinite (x), "wilde Reglerwechsel: keine ungültigen Werte");
        r.check (step < inStep * 6.0f, "wilde Reglerwechsel: größter Sprung " + pbtest::fmt (step, 4) + " (Ton allein "
                                        + pbtest::fmt (inStep, 4) + ")");
    }

    // Keine NaN/Inf: lautes Rauschen, Gleichspannung, sehr leise Signale, Mono
    {
        BassControlDsp::Settings s; s.balance = 1.0f; s.punch = 1.0f; s.sustain = 1.0f; s.peak = 1.0f; s.gainDb = 12.0f; s.freqHz = 300.0f;
        r.check (pbtest::allFinite (processed (pbtest::noise (2.0, sr, 1.0f), s)), "lautes Rauschen: keine ungültigen Werte");

        auto dc = pbtest::silence (1.0, sr);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < dc.getNumSamples(); ++i)
                dc.setSample (ch, i, 1.0f);
        r.check (pbtest::allFinite (processed (dc, s)), "Gleichspannung: keine ungültigen Werte");

        s.gainDb = 0.0f;
        auto tiny = processed (pbtest::noise (1.0, sr, 1.0e-7f), s);
        r.check (pbtest::allFinite (tiny) && pbtest::peak (tiny) < 1.0e-6f, "sehr leises Rauschen wird nicht hochgezogen");

        auto mono = processed (kicks (2.0), s, 1);
        r.check (pbtest::allFinite (mono) && pbtest::peak (mono) > 0.1f, "Mono: läuft, Signal da");
    }

    return r.finish();
}
