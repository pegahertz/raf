#include "ValueText.h"

namespace ValueText
{
juce::String clean (const juce::String& text)
{
    return text.toLowerCase()
               .replaceCharacter ((juce::juce_wchar) 0x2212, '-')                 // typographic minus
               .removeCharacters (juce::String (" \t\r\n") + juce::String::charToString ((juce::juce_wchar) 0xa0));
}

static bool isDigit (juce::juce_wchar c) { return c >= '0' && c <= '9'; }

static void classify (Quantity& q)
{
    const auto& s = q.suffix;

    if      (s.isEmpty())                    q.unit = Unit::none;
    else if (s == "hz")                      q.unit = Unit::hz;
    else if (s == "k" || s == "khz")       { q.unit = Unit::hz; q.scale = 1000; }
    else if (s == "db")                      q.unit = Unit::db;
    else if (s == "%")                       q.unit = Unit::percent;
    else if (s == "ms" || s == "msec")       q.unit = Unit::ms;
    else if (s == "s" || s == "sec")       { q.unit = Unit::ms; q.scale = 1000; }
    else                                     q.unit = Unit::other;
}

std::optional<Quantity> quantity (const juce::String& text)
{
    auto s = clean (text);
    if (s.startsWithChar ('%')) s = s.substring (1) + "%";                        // "%45"

    int i = 0;
    const bool negative = s[0] == '-';
    if (negative || s[0] == '+') ++i;

    const int first = i;
    while (isDigit (s[i]) || s[i] == '.' || s[i] == ',') ++i;
    auto digits = s.substring (first, i);
    if (! digits.containsAnyOf ("0123456789")) return {};

    // With two kinds of separators the last one is the decimal ("1.500,5"); one that repeats is a thousands separator ("1,500,000")
    const int dot = digits.lastIndexOfChar ('.'), comma = digits.lastIndexOfChar (',');
    const int last = juce::jmax (dot, comma);
    if (last >= 0)
    {
        const bool thousandsOnly = juce::jmin (dot, comma) < 0 && digits.indexOfChar (digits[last]) != last;
        const auto whole = digits.substring (0, last).removeCharacters (".,"), fraction = digits.substring (last + 1);
        digits = thousandsOnly ? whole + fraction : whole + "." + fraction;
    }

    Quantity q;
    q.suffix = s.substring (i);
    classify (q);
    q.value = digits.getDoubleValue() * q.scale * (negative ? -1.0 : 1.0);
    return q;
}

std::optional<double> midiNote (const juce::String& text)
{
    const auto s = clean (text);
    const int letter = juce::String ("c_d_ef_g_a_b").indexOfChar (s[0]);
    if (s.isEmpty() || letter < 0 || s[0] == '_') return {};

    double note = letter;
    int i = 1;
    if (s[i] == '#' || s[i] == (juce::juce_wchar) 0x266f)      { note += 1; ++i; }
    else if (s[i] == 'b' || s[i] == (juce::juce_wchar) 0x266d) { note -= 1; ++i; }

    const int octaveAt = i;
    if (s[i] == '-') ++i;
    const int octaveDigits = i;
    while (isDigit (s[i])) ++i;
    if (i == octaveDigits || i - octaveDigits > 2) return {};
    note += 12 * (s.substring (octaveAt, i).getIntValue() + 1);

    if (i < s.length())                                                          // a deviation such as "+21c" in the graph
    {
        const auto cents = s.substring (i);
        if (! (cents.startsWithChar ('+') || cents.startsWithChar ('-')) || ! cents.endsWithChar ('c')) return {};
        const auto number = cents.substring (1, cents.length() - 1);
        if (number.isEmpty() || ! number.containsOnly ("0123456789")) return {};
        note += (cents[0] == '-' ? -0.01 : 0.01) * number.getIntValue();
    }
    return note;
}

//------------------------------------------------------------------------------
static Unit unitOf (const juce::String& unit)
{
    return unit.isEmpty() ? Unit::none : unit == "Hz" ? Unit::hz : unit == "dB" ? Unit::db
         : unit == "%" ? Unit::percent : unit == "ms" ? Unit::ms : Unit::other;
}

// units such as st, ct, x, :1, dB/o: their own spelling and the common names
static bool namesUnit (const juce::String& suffix, const juce::String& unit)
{
    if (suffix == clean (unit)) return true;
    if (unit == "st")   return juce::StringArray { "semi", "semis", "semitone", "semitones" }.contains (suffix);
    if (unit == "ct")   return juce::StringArray { "c", "cent", "cents" }.contains (suffix);
    if (unit == "dB/o") return juce::StringArray { "db", "db/oct" }.contains (suffix);
    return false;
}

static bool saysMinusInfinity (const juce::String& s) { return s.startsWith ("-inf") || s == juce::String ("-") + juce::String::charToString ((juce::juce_wchar) 0x221e); }

// Parameters that make their own text (loaded VST3s, number of steps): the typed value is searched among the values shown on screen
static std::optional<float> matchDisplay (const ParamDef& d, const juce::String& typed)
{
    constexpr int steps = 256;
    const auto want = quantity (typed);
    const auto key = clean (typed);

    // The typed unit must match the one shown; if the screen shows none, known units are accepted
    auto fits = [&] (const std::optional<Quantity>& s)
    {
        if (! s) return false;
        if (want->unit == Unit::none) return true;
        if (want->unit == Unit::other) return s->suffix == want->suffix;
        return s->unit == want->unit || s->unit == Unit::none;
    };

    std::vector<std::optional<Quantity>> grid ((size_t) steps + 1);
    int firstSame = -1, lastSame = -1, numbers = 0;
    double commonScale = 0;
    for (int i = 0; i <= steps; ++i)
    {
        const float n = (float) i / steps;
        const auto text = d.textFn (n);
        if (clean (text) == key && (firstSame < 0 || lastSame == i - 1)) { if (firstSame < 0) firstSame = i; lastSame = i; }
        if (const auto q = quantity (text)) { grid[(size_t) i] = q; commonScale = numbers++ == 0 || juce::exactlyEqual (commonScale, q->scale) ? q->scale : 1; }
    }

    // names such as "Saw", "Low Pass 24"
    if (firstSame >= 0 && (! want || numbers <= steps / 2)) return (float) (firstSame + lastSame) * 0.5f / steps;
    if (! want || numbers == 0) return {};

    // A number without a unit: kHz if the screen always shows kHz, otherwise the base unit
    const double target = want->unit == Unit::none ? want->value * commonScale : want->value;

    // "0 dB" must be exactly zero: if the default value shows the same text it is chosen, not the middle of the rounding range
    const float home = d.toNorm (d.def);
    if (const auto q = quantity (d.textFn (home)); fits (q) && std::abs (q->value - target) < 1.0e-6) return home;

    int previous = -1, lowest = -1, highest = -1;
    for (int i = 0; i <= steps; ++i)
    {
        const auto& s = grid[(size_t) i];
        if (! fits (s)) continue;
        if (lowest < 0 || s->value < grid[(size_t) lowest]->value) lowest = i;
        if (highest < 0 || s->value > grid[(size_t) highest]->value) highest = i;

        if (previous >= 0 && (grid[(size_t) previous]->value - target) * (s->value - target) <= 0)
        {
            // Rounded text stands for a range: both ends are found and the middle is taken
            const double start = grid[(size_t) previous]->value;
            const bool rising = s->value >= start;
            auto edge = [&] (bool inclusive)
            {
                float a = (float) previous / steps, b = (float) i / steps;
                for (int k = 0; k < 18; ++k)
                {
                    const float m = 0.5f * (a + b);
                    const auto at = quantity (d.textFn (m));
                    const double v = at ? at->value : start;
                    const bool past = rising ? (inclusive ? v >= target : v > target) : (inclusive ? v <= target : v < target);
                    (past ? b : a) = m;
                }
                return 0.5f * (a + b);
            };
            return 0.5f * (edge (true) + edge (false));
        }
        previous = i;
    }
    if (lowest < 0) return {};
    return (float) (target < grid[(size_t) lowest]->value ? lowest : highest) / steps;       // out of range: the nearest end
}
}

//==============================================================================
std::optional<float> ParamDef::read (const juce::String& typed) const
{
    using namespace ValueText;
    const auto s = clean (typed);
    if (s.isEmpty()) return {};
    if (parseFn) return parseFn (typed);

    if (scale == Scale::toggle)
    {
        if (s == "on" || s == "yes" || s == "1")  return 1.0f;
        if (s == "off" || s == "no" || s == "0")  return 0.0f;
    }
    for (int i = 0; i < choices.size(); ++i)
        if (clean (choices[i]) == s) return toNorm ((float) i);

    if (textFn) return matchDisplay (*this, typed);
    if (unit == "dB" && saysMinusInfinity (s)) return 0.0f;
    if (unit == "Hz" && max >= 1000)
        if (const auto note = midiNote (s)) return toNorm (440.0f * (float) std::pow (2.0, (*note - 69) / 12));

    const auto q = quantity (s);
    if (! q || (q->unit != Unit::none && q->unit != unitOf (unit))) return {};
    if (q->unit == Unit::other && ! namesUnit (q->suffix, unit)) return {};
    return toNorm ((float) (unit == "%" ? q->value * 0.01 : q->value));                    // toNorm pulls anything beyond the limit to the end
}
