#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>

/** DSP von FH Bass Control - ohne JUCE-Processor, damit der Test ihn direkt messen kann.

    Weiche (Linkwitz-Riley 4. Ordnung, Summe = Allpass) bei "freq": nur der Bass darunter wird bearbeitet.
    Drei Hüllkurven auf dem Bass (schnell, langsam, Spitzenhalter) liefern:
      - Balance (-100 % Punch ... +100 % Sustain): verschiebt das Gewicht zwischen Anschlag und Ausklang
      - Punch: hebt nur die Anschläge
      - Sustain Power: hebt den Ausklang gegenüber der letzten Spitze (Aufwärtskompression, Rauschen bleibt unten)
      - Peak Control: begrenzt Bass-Spitzen relativ zum eigenen RMS (Scheitelfaktor 18 dB ... 4 dB), damit ein
        Limiter danach weniger zu tun hat
      - Gain: Pegel des Basses
    Latenz 0. */
class BassControlDsp
{
public:
    struct Settings
    {
        float freqHz = 120.0f;   // obere Kante des Basses
        float balance = 0.0f;    // -1 Punch .. +1 Sustain
        float punch = 0.0f;      // 0..1
        float sustain = 0.0f;    // 0..1
        float peak = 0.0f;       // 0..1
        float gainDb = 0.0f;     // -12..+12
        bool solo = false;       // nur den Bass hören
    };

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    /** Verarbeitet den Block an Ort und Stelle. Einstellungen werden pro Block übernommen und geglättet. */
    void process (juce::AudioBuffer<float>&, const Settings&);

    /** Erlaubter Scheitelfaktor (dB) bei Peak Control 0..1. */
    static float allowedCrestDb (float peak) { return 18.0f - 14.0f * peak; }

    //--- Anzeige (Audio-Thread schreibt, Editor liest) ------------------------------------
    static constexpr int ringSize = 1 << 14;
    std::array<float, ringSize> ringIn {}, ringOut {};   // Bass vor und nach der Bearbeitung, Mono
    std::atomic<int> ringWrite { 0 };
    std::atomic<float> peakReductionDb { 0.0f };   // größte Absenkung durch Peak Control im Block (>= 0)
    std::atomic<float> ceiling { 0.0f };           // aktuelle Grenze (linear), 0 = aus
    double getSampleRate() const noexcept { return sampleRate; }

private:
    double sampleRate = 44100.0;
    int channels = 2;

    juce::dsp::LinkwitzRileyFilter<float> split;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> freqHz { 120.0f };
    juce::SmoothedValue<float> balance, punch, sustain, peak, gainDb, solo;

    float fastEnv = 0.0f, slowEnv = 0.0f, holdEnv = 0.0f, gainState = 0.0f;   // gainState in dB
    float meanSquare = 0.0f, peakEnv = 0.0f, reduction = 1.0f;
    float cFastAtt = 0, cFastRel = 0, cSlowAtt = 0, cSlowRel = 0, cHoldAtt = 0, cHoldRel = 0, cGainUp = 0, cGainDown = 0;
    int fastHoldSamples = 0, fastHold = 0, onsetHold = 0;
    float onsetEnv = 0.0f, cOnsetAtt = 0.0f, susState = 0.0f, cSusUp = 0.0f, cSusDown = 0.0f;
    float cMs = 0, cPeakAtt = 0, cPeakRel = 0, cRedAtt = 0, cRedRel = 0;
};
