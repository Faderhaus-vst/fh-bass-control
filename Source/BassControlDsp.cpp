#include "BassControlDsp.h"

namespace
{
    float coeffFor (double sr, float ms) { return (float) std::exp (-1.0 / (sr * 0.001 * (double) ms)); }

    void follow (float& env, float x, float att, float rel)
    {
        const float c = x > env ? att : rel;
        env = x + c * (env - x);
    }

    float toDb (float x) { return 20.0f * std::log10 (x + 1.0e-12f); }
}

void BassControlDsp::prepare (double newSampleRate, int maxBlockSize, int numChannels)
{
    sampleRate = newSampleRate;
    channels = juce::jmax (1, numChannels);
    split.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
    split.prepare ({ sampleRate, (juce::uint32) juce::jmax (1, maxBlockSize), (juce::uint32) channels });

    for (auto* s : { &balance, &punch, &sustain, &peak, &gainDb, &solo })
        s->reset (sampleRate, 0.03);
    freqHz.reset (sampleRate, 0.05);

    // Gegen Knacken: Der schnelle Folger hält seine Spitze eine halbe Periode (15 ms, bis 33 Hz ohne Welligkeit),
    // statt zwischen den Wellenbergen abzufallen, und das Gain steigt in 4 ms statt in 1 ms (keine Modulation in Audiorate); nach unten 1,5 ms, damit ein neuer
    // Anschlag nicht noch vom angehobenen Ausklang davor (Sustain Power) mit angehoben wird.
    // Der Spitzenhalter (Sustain Power) greift genauso schnell an, sonst hebt Sustain Power den Anschlag mit an.
    cFastAtt = coeffFor (sampleRate, 3.0f);   cFastRel = coeffFor (sampleRate, 40.0f);
    fastHoldSamples = juce::roundToInt (sampleRate * 0.015);
    cSlowAtt = coeffFor (sampleRate, 20.0f);  cSlowRel = coeffFor (sampleRate, 220.0f);
    cOnsetAtt = coeffFor (sampleRate, 0.5f);
    cSusUp = coeffFor (sampleRate, 20.0f);    cSusDown = coeffFor (sampleRate, 4.0f);
    cHoldAtt = coeffFor (sampleRate, 3.0f);   cHoldRel = coeffFor (sampleRate, 600.0f);
    cGainUp = coeffFor (sampleRate, 4.0f);    cGainDown = coeffFor (sampleRate, 1.5f);
    cMs = coeffFor (sampleRate, 60.0f);
    cPeakAtt = coeffFor (sampleRate, 0.3f);   cPeakRel = coeffFor (sampleRate, 80.0f);
    cRedAtt = coeffFor (sampleRate, 0.3f);    cRedRel = coeffFor (sampleRate, 80.0f);
    reset();
}

void BassControlDsp::reset()
{
    split.reset();
    fastEnv = slowEnv = holdEnv = gainState = meanSquare = peakEnv = 0.0f;
    fastHold = onsetHold = 0;
    onsetEnv = susState = 0.0f;
    reduction = 1.0f;
    peakReductionDb.store (0.0f);
    ceiling.store (0.0f);
}

void BassControlDsp::process (juce::AudioBuffer<float>& buffer, const Settings& s)
{
    const int n = buffer.getNumSamples();
    const int numCh = juce::jmin (buffer.getNumChannels(), channels);
    if (n == 0 || numCh == 0)
        return;

    freqHz.setTargetValue (juce::jlimit (40.0f, 400.0f, s.freqHz));
    balance.setTargetValue (juce::jlimit (-1.0f, 1.0f, s.balance));
    punch.setTargetValue (juce::jlimit (0.0f, 1.0f, s.punch));
    sustain.setTargetValue (juce::jlimit (0.0f, 1.0f, s.sustain));
    peak.setTargetValue (juce::jlimit (0.0f, 1.0f, s.peak));
    gainDb.setTargetValue (juce::jlimit (-24.0f, 24.0f, s.gainDb));
    solo.setTargetValue (s.solo ? 1.0f : 0.0f);

    float* data[2] = { buffer.getWritePointer (0), buffer.getWritePointer (numCh > 1 ? 1 : 0) };
    int w = ringWrite.load (std::memory_order_relaxed);
    float maxReduction = 0.0f, lastCeiling = 0.0f;
    constexpr float floorLevel = 1.0e-4f;   // -80 dBFS: darunter nichts anheben

    for (int i = 0; i < n; ++i)
    {
        const float f = freqHz.getNextValue();
        if ((i & 15) == 0)
            split.setCutoffFrequency (f);

        float lo[2] {}, hi[2] {};
        float level = 0.0f, inMono = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
        {
            split.processSample (ch, data[ch][i], lo[ch], hi[ch]);
            level = juce::jmax (level, std::abs (lo[ch]));
            inMono += lo[ch];
        }

        // schneller Folger mit Haltezeit: fällt erst, wenn eine halbe Periode lang kein höherer Wert kam
        if (level >= fastEnv)
        {
            fastEnv = level + cFastAtt * (fastEnv - level);
            fastHold = fastHoldSamples;
        }
        else if (fastHold > 0)
            --fastHold;
        else
            fastEnv = level + cFastRel * (fastEnv - level);
        // Anschlag-Folger für Sustain Power: steigt sofort (0,5 ms), hält wie oben, damit das Anheben des Ausklangs
        // bei einem neuen Anschlag gleich endet (sonst hebt Sustain Power die ersten Wellenberge mit an)
        if (level >= onsetEnv)
        {
            onsetEnv = level + cOnsetAtt * (onsetEnv - level);
            onsetHold = fastHoldSamples;
        }
        else if (onsetHold > 0)
            --onsetHold;
        else
            onsetEnv = level + cFastRel * (onsetEnv - level);
        follow (slowEnv, level, cSlowAtt, cSlowRel);
        follow (holdEnv, level, cHoldAtt, cHoldRel);

        // Anschlag (> 0) bzw. Ausklang (< 0) gegenüber dem eigenen Mittel. Weich über -80..-68 dBFS eingeblendet,
        // damit ein Einsatz aus der Stille nicht sofort den vollen Abstand (und damit einen Gain-Sprung) liefert.
        const float slowPresence = juce::jlimit (0.0f, 1.0f, (toDb (slowEnv) + 80.0f) / 12.0f);
        const float diffDb = slowEnv > floorLevel ? slowPresence * juce::jlimit (-30.0f, 30.0f, toDb (fastEnv) - toDb (slowEnv)) : 0.0f;
        const float bal = balance.getNextValue(), pun = punch.getNextValue(), sus = sustain.getNextValue();

        // Liegt der Pegel mehr als 18..24 dB unter dem Mittel, ist die Note zu Ende (Pause) - kein Ausklang mehr, den man
        // anheben könnte. Ohne diese Grenze hebt der Einsatz der nächsten Note für ein paar ms an (Klick).
        const auto endedWeight = [] (float belowDb) { return juce::jlimit (0.0f, 1.0f, (24.0f - belowDb) / 6.0f); };

        float targetDb = juce::jlimit (-9.0f, 9.0f, -bal * 0.6f * diffDb * (diffDb < 0.0f ? endedWeight (-diffDb) : 1.0f));
        targetDb += juce::jlimit (0.0f, 12.0f, pun * 0.8f * juce::jmax (0.0f, diffDb));

        // Sustain Power: Abstand zum Mittel anheben, über -80..-60 dBFS weich eingeblendet
        const float presence = juce::jlimit (0.0f, 1.0f, (toDb (onsetEnv) + 80.0f) / 20.0f);
        const float belowDb = slowEnv > floorLevel ? juce::jmax (0.0f, toDb (slowEnv) - toDb (onsetEnv)) : 0.0f;
        const float tailDb = belowDb * endedWeight (belowDb);
        // eigene, langsamere Glättung: der Ausklang wird in 20 ms angehoben und bei einem neuen Anschlag in 4 ms
        // zurückgenommen - ein schnelleres Zurücknehmen von bis zu 10 dB wäre selbst ein Klick
        const float susTarget = juce::jlimit (0.0f, 10.0f, sus * 0.5f * tailDb * presence);
        susState = susTarget + (susTarget > susState ? cSusUp : cSusDown) * (susState - susTarget);

        targetDb = juce::jlimit (-15.0f, 15.0f, targetDb);
        gainState = targetDb + (targetDb > gainState ? cGainUp : cGainDown) * (gainState - targetDb);
        const float g = juce::Decibels::decibelsToGain (juce::jlimit (-15.0f, 15.0f, gainState + susState) + gainDb.getNextValue());

        float y[2] {};
        float yLevel = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
        {
            y[ch] = lo[ch] * g;
            yLevel = juce::jmax (yLevel, std::abs (y[ch]));
        }

        // Peak Control: Spitze darf höchstens "allowedCrest" über dem RMS (60 ms) liegen
        meanSquare = yLevel * yLevel + cMs * (meanSquare - yLevel * yLevel);
        follow (peakEnv, yLevel, cPeakAtt, cPeakRel);
        const float pk = peak.getNextValue();
        float need = 1.0f;
        if (pk > 0.001f)
        {
            const float crest = juce::Decibels::decibelsToGain (allowedCrestDb (pk));
            const float ceil = juce::jmax (1.0e-6f, std::sqrt (meanSquare) * crest);
            lastCeiling = ceil;
            if (peakEnv > ceil)
                need = ceil / peakEnv;
            // weich eingeblendet, damit 0 % -> wenig % keinen Sprung macht
            need = 1.0f + juce::jmin (1.0f, pk * 20.0f) * (need - 1.0f);
        }
        follow (reduction, need, cRedRel, cRedAtt);   // nach unten schnell (Attack), nach oben langsam
        maxReduction = juce::jmax (maxReduction, -toDb (reduction));

        const float sl = solo.getNextValue();
        float outMono = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
        {
            const float bass = y[ch] * reduction;
            data[ch][i] = bass + (1.0f - sl) * hi[ch];
            outMono += bass;
        }

        ringIn[(size_t) w] = inMono / (float) numCh;
        ringOut[(size_t) w] = outMono / (float) numCh;
        w = (w + 1) & (ringSize - 1);
    }

    ringWrite.store (w, std::memory_order_release);
    peakReductionDb.store (maxReduction);
    ceiling.store (lastCeiling);
    split.snapToZero();
}
