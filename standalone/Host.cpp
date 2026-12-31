#include "Host.h"

namespace julienne::tahdistin
{

static juce::PropertiesFile::Options asXml()
{
    juce::PropertiesFile::Options o;
    o.millisecondsBeforeSaving = 500;
    o.storageFormat = juce::PropertiesFile::storeAsXML;
    return o;
}

Host::Host (std::unique_ptr<juce::AudioIODeviceType> devices, const juce::File& folder)
    : card (session.player, std::move (devices)),
      remembered (folder.getChildFile ("Settings.xml"), asXml()),
      keeper (session, folder.getChildFile ("Latest take"))
{
    session.eachSideAnInput = true;
    session.setSongBpm (remembered.getDoubleValue ("songTempo"));
    session.onChange = [this] { changed(); };
    card.choose ({ remembered.getValue ("input"), remembered.getValue ("output"), remembered.getIntValue ("channel") });
    card.onLost = [this] (const juce::String& why)
    {
        session.stopRecording();
        session.complain (why);
    };
    keeper.onProblem = [this]
    {
        const juce::String why = keeper.problem();
        session.complain (why.isEmpty() ? juce::String() : "This take can't be kept for next time, because " + why + " Save it as a WAV.");
    };
}

Host::~Host()
{
    session.onChange = nullptr;
}

//==============================================================================
HostTools Host::tools()
{
    HostTools t;
    t.openSound = [this] (bool recording) { return card.open (recording ? SoundCard::Side::input : SoundCard::Side::output); };
    t.chooseSound = [this] (juce::Component& owner) { showSoundMenu (owner); };
    t.watchInput = [this] (bool on) { return card.watch (on); };
    t.watchesInput = [this] { return card.isOpen (SoundCard::Side::input); };
    t.songTempo = [this] (double bpm) { remembered.setValue ("songTempo", bpm); };
    t.beforeReplacing = [this] (std::function<void()> go) { beforeReplacing (std::move (go)); };
    return t;
}

void Host::start()
{
    const juce::String problem = keeper.open();
    fromLastTime = session.source();
    if (problem.isNotEmpty())
        session.complain (problem);
}

void Host::open (const juce::File& file)
{
    if (session.isRecording())
        session.complain ("Stop the recording before you open " + file.getFileName() + ".");
    else
        beforeReplacing ([this, file] { session.load (file); });
}

juce::String Host::finish()
{
    session.stopRecording();
    session.waitUntilLoaded();
    card.close();
    remembered.saveIfNeeded();
    return keeper.finish();
}

void Host::changed()
{
    // A recording that ends without a take was only a slip of the finger.
    const bool ended = std::exchange (wasRecording, session.isRecording()) && ! wasRecording && session.isLoading();
    keeper.look();
    if (const juce::String missing = ended && session.problem().isEmpty() ? card.whatIsMissing() : juce::String(); missing.isNotEmpty())
        session.complain (missing);                 // which comes back here
    else if (onChange)
        onChange();
}

//==============================================================================
/** Undo has the take before until the app is closed, and only the latest one is there the next time. So it asks if that
    would lose some work, but not when a recording that didn't work out is just played once more. */
void Host::beforeReplacing (std::function<void()> go)
{
    const auto& take = session.source();
    const bool recordedHere = take != nullptr && take->path.isEmpty();
    if (take == nullptr || session.hasWav() || ! (session.isWorkedOn() || (recordedHere && take == fromLastTime)) || ! ask)
        return go();
    if (std::exchange (asking, true))
        return;
    // Into the file that Save has for this take, if it has one.
    const juce::File known = session.savedAs();
    const bool again = known.hasFileExtension ("wav") && known.getParentDirectory().isDirectory();
    const juce::String place = again ? known.getFullPathName() : Session::standardFolder().getFullPathName();
    ask ("Save " + take->name + " first?",
         "It isn't saved as a WAV yet. Once there is a new take, only Undo brings this one back, and only until you close Tahdistin.\n\n"
         "Save puts it in " + place + ".",
         { "Save", "Don't save", "Cancel" },
         [self = juce::WeakReference<Host> (this), go = std::move (go), known, again, place] (int answer)
         {
             if (self == nullptr)
                 return;
             self->asking = false;
             if (answer == 0 && ! (again ? self->session.writeWavAs (known) : self->session.writeWav (Session::standardFolder()) != juce::File()))
                 self->session.complain ("The WAV couldn't be written to " + place + ".");
             else if (answer == 0 || answer == 1)
                 go();
         });
}

//==============================================================================
void Host::choose (const SoundCard::Choice& c)
{
    remembered.setValue ("input", c.input);
    remembered.setValue ("output", c.output);
    remembered.setValue ("channel", c.channel);
    session.complain (card.choose (c));
}

void Host::showSoundMenu (juce::Component& owner)
{
    juce::PopupMenu menu;
    const SoundCard::Choice now = card.choice();
    auto devices = [&] (SoundCard::Side side, const char* title, const juce::String& chosen, auto change)
    {
        const juce::StringArray names = card.names (side);
        auto item = [&] (const juce::String& text, const juce::String& name, bool there)
        {
            menu.addItem (text, there, name == chosen, [this, now, name, change] { SoundCard::Choice c = now; change (c, name); choose (c); });
        };
        menu.addSectionHeader (title);
        item (names.isEmpty() ? juce::String ("None found") : "Same as Windows: " + names[0], {}, ! names.isEmpty());
        for (const juce::String& name : names)
            item (name, name, true);
        if (chosen.isNotEmpty() && ! names.contains (chosen))
            item (chosen + " (not connected)", chosen, false);
    };
    devices (SoundCard::Side::input, "Record from", now.input, [] (SoundCard::Choice& c, const juce::String& name) { c.input = name; c.channel = 0; });
    if (const int count = card.inputs(); count > 1)
    {
        juce::PopupMenu which;
        for (int i = 0; i <= count; ++i)
            which.addItem (i == 0 ? juce::String ("1 and 2") : "Only " + juce::String (i), true, i == now.channel, [this, now, i] { SoundCard::Choice c = now; c.channel = i; choose (c); });
        menu.addSubMenu ("Its inputs: " + (now.channel == 0 ? juce::String ("1 and 2") : "only " + juce::String (now.channel)), which);
    }
    devices (SoundCard::Side::output, "Play through", now.output, [] (SoundCard::Choice& c, const juce::String& name) { c.output = name; });
   #if JUCE_WINDOWS
    menu.addSeparator();
    menu.addItem ("Windows sound settings", [] { juce::Process::openDocument ("ms-settings:sound", {}); });
   #endif
    menu.setLookAndFeel (&owner.getLookAndFeel());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (owner).withDeletionCheck (owner));
}

} // namespace julienne::tahdistin
