// FH Bass Control: Wörterbuch Englisch/Deutsch (Schlüssel, Englisch, Deutsch). Anleitung: FH Kit\I18N.md.
#include "PbI18n.h"

const pb::i18n::Table& pb::i18n::pluginStrings()
{
    static const Table table {
        // Parameter (Host und Editor)
        { "param.freq",     "Frequency",     "Frequenz" },
        { "param.balance",  "Balance",       "Balance" },
        { "param.punch",    "Punch",         "Punch" },
        { "param.sustain",  "Sustain Power", "Sustain Power" },
        { "param.peak",     "Peak Control",  "Peak Control" },
        { "param.gain",     "Bass Gain",     "Bass-Pegel" },
        { "param.solo",     "Solo Bass",     "Bass solo" },

        // Anzeige
        { "label.scope", "Low wave below {0} Hz", "Tiefe Welle unter {0} Hz" },
        { "label.peak",  "PEAK",                  "PEAK" },
        { "tip.display", "Oscilloscope of the low band: input (pale), output (bright), Peak Control limit (dashed). "
                         "Right: reduction by Peak Control.",
                         "Oszilloskop des Bassbands: Eingang (blass), Ausgang (hell), Grenze von Peak Control (gestrichelt). "
                         "Rechts: Absenkung durch Peak Control." },

        // Preset-Kategorien
        { "cat.master",   "Master",      "Master" },
        { "cat.kickBass", "Kick & Bass", "Kick & Bass" },
        { "cat.bus",      "Mix Bus",     "Mixbus" },

        // Werks-Presets
        { "preset.limiterFriendly", "Limiter Friendly", "Limiter-freundlich" },
        { "preset.masterBalance",   "Master Balance",   "Master ausgewogen" },
        { "preset.fullerLows",      "Fuller Lows",      "Voller Bass" },
        { "preset.tightMaster",     "Tight Master",     "Master straff" },
        { "preset.kickForward",     "Kick Forward",     "Kick nach vorn" },
        { "preset.punchyBass",      "Punchy Bass",      "Bass mit Punch" },
        { "preset.sustained808",    "Long 808",         "Lange 808" },
        { "preset.tamePeaks",       "Tame Bass Peaks",  "Bass-Spitzen zähmen" },
        { "preset.drumBus",         "Drum Bus Punch",   "Drumbus mit Punch" },
        { "preset.groovyBus",       "Rounder Bus",      "Bus runder" },
        { "preset.allPunch",        "All Punch",        "Nur Punch" },
        { "preset.allSustain",      "All Sustain",      "Nur Sustain" },
    };
    return table;
}
