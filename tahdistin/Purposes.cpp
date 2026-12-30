#include "Purposes.h"

namespace julienne::tahdistin
{

const std::vector<Purpose>& standardPurposes()
{
    // Measured on five real takes with noise and pops added: more than 50 % of noise removal gains next to nothing, and
    // above 20 % crackle removal begins to mend picks that were never broken. Loud spikes are left to whoever hears them.
    static const std::vector<Purpose> all = []
    {
        const auto amounts = [] (float timing, float loudness, bool grid)
        {
            return std::vector<std::pair<Setting, float>> { { settingTiming, timing }, { settingLoudness, loudness }, { settingExtreme, grid ? 1.0f : 0.0f },
                                                            { settingNoise, 0.5f }, { settingClicks, 0.2f }, { settingPeaks, 0.0f } };
        };
        return std::vector<Purpose> {
            { "Just clean it", "Solos, singing, free playing", { { settingNoise, 0.5f }, { settingClicks, 0.2f }, { settingPeaks, 0.0f } }, false, false },
            { "Keep my feel", "Tidy, but still me", amounts (0.5f, 0.2f, false), true, false },
            { "Sit with the drums", "To a song or a loop", amounts (0.9f, 0.5f, false), true, true },
            { "Tight to the grid", "Every strum exactly on it", amounts (1.0f, 1.0f, true), true, true }
        };
    }();
    return all;
}

static constexpr const char* names[] { "on", "timing", "loudness", "extreme", "noise", "clicks", "peaks", "withSong", "clean" };
static_assert (std::size (names) == settingCount);

Preferences::Preferences (const juce::File& f) : file (f) { read(); }

juce::File Preferences::standardFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Tahdistin").getChildFile ("Preferences.xml");
}

/** Another plugin may have written it since. */
void Preferences::read()
{
    if (file == juce::File() || ! file.existsAsFile())
        return;
    if (const auto xml = juce::parseXML (file))
        if (const auto t = juce::ValueTree::fromXml (*xml); t.hasType ("Preferences"))
            state = t;
}

bool Preferences::write() const
{
    if (file == juce::File())
        return true;
    const auto xml = state.createXml();
    return xml != nullptr && file.getParentDirectory().createDirectory() && xml->writeTo (file);
}

bool Preferences::set (const juce::String& what, const juce::var& value)
{
    read();
    state.setProperty (what, value, nullptr);
    return write();
}

std::vector<Purpose> Preferences::own() const
{
    const_cast<Preferences*> (this)->read();
    std::vector<Purpose> out;
    for (const auto& t : state)
    {
        Purpose p;
        p.name = t["name"].toString().substring (0, 40);
        if (p.name.isEmpty())
            continue;
        for (int s = 0; s < settingCount; ++s)
            if (t.hasProperty (names[s]))
                p.amounts.emplace_back ((Setting) s, juce::jlimit (0.0f, 1.0f, (float) t[names[s]]));
        p.quantizes = t["quantizes"];
        p.exactly = t["exactly"];
        out.push_back (std::move (p));
    }
    return out;
}

bool Preferences::save (const Purpose& p)
{
    forget (p.name);
    juce::ValueTree t ("Purpose");
    t.setProperty ("name", p.name, nullptr);
    for (const auto& [s, value] : p.amounts)
        t.setProperty (names[s], value, nullptr);
    t.setProperty ("quantizes", p.quantizes, nullptr);
    t.setProperty ("exactly", p.exactly, nullptr);
    state.appendChild (t, nullptr);
    return write();
}

void Preferences::forget (const juce::String& name)
{
    read();
    for (int i = state.getNumChildren(); --i >= 0;)
        if (state.getChild (i)["name"].toString() == name)
            state.removeChild (i, nullptr);
    write();
}

} // namespace julienne::tahdistin
