#include "OpenDialog.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <process.h>
 #include <shobjidl.h>

 #include <atomic>
 #include <mutex>
 #include <vector>
#endif

namespace julienne
{

/** A name without one of the endings gets the suggested one. Nobody was asked about that file, so it isn't replaced. */
static juce::File withEnding (const juce::File& f, const juce::File& suggested, const juce::StringArray& kinds)
{
    if (kinds.contains (f.getFileExtension().substring (1), true))
        return f;
    return f.getSiblingFile (f.getFileName() + suggested.getFileExtension()).getNonexistentSibling();
}

#if JUCE_WINDOWS

/** Shared by the window and the dialog's thread; whichever is done last deletes it. */
struct OpenDialog::State
{
    HWND owner = nullptr;
    juce::String title, filter;
    juce::File suggested;
    juce::StringArray kinds;                        // only for a name to save under
    std::function<void (const juce::File&)> chosen;

    std::mutex lock;                                // for the next one: a file may only be sent off while the window is there
    bool wanted = true;

    std::atomic<DWORD> thread { 0 };
    std::atomic<bool> closed { false };             // the dialog is gone from the screen, and its owner works again

    static void run (const std::shared_ptr<State>&);
    static void choose (const std::shared_ptr<State>&);
    static unsigned __stdcall entry (void*);
};

namespace
{
template <typename T> struct Com
{
    T* p = nullptr;
    ~Com() { if (p != nullptr) p->Release(); }
    T* operator->() const { return p; }
};

/** The dialog, or a message that it shows on top of itself. */
template <typename Do> void forEachDialog (DWORD thread, Do action)
{
    EnumThreadWindows (thread, [] (HWND window, LPARAM a) -> BOOL
    {
        if (IsWindowVisible (window) && IsWindowEnabled (window))
            (*reinterpret_cast<Do*> (a)) (window);
        return TRUE;
    }, reinterpret_cast<LPARAM> (&action));
}
}

void OpenDialog::State::choose (const std::shared_ptr<State>& state)
{
    const bool saves = ! state->kinds.isEmpty();
    Com<IFileDialog> dialog;
    if (FAILED (CoCreateInstance (saves ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS (&dialog.p))))
        return;

    FILEOPENDIALOGOPTIONS options = 0;
    dialog->GetOptions (&options);
    dialog->SetOptions (options | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | (saves ? FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST : FOS_FILEMUSTEXIST));
    dialog->SetTitle (state->title.toWideCharPointer());
    if (saves)
    {
        juce::StringArray patterns;
        for (const auto& kind : state->kinds)
            patterns.add ("*." + kind.toLowerCase());
        std::vector<COMDLG_FILTERSPEC> types;
        for (int i = 0; i < patterns.size(); ++i)
            types.push_back ({ state->kinds[i].toWideCharPointer(), patterns[i].toWideCharPointer() });
        dialog->SetFileTypes ((UINT) types.size(), types.data());
        const juce::String ending = state->suggested.getFileExtension().substring (1);
        dialog->SetFileTypeIndex ((UINT) juce::jmax (0, state->kinds.indexOf (ending, true)) + 1);
        dialog->SetDefaultExtension (ending.toWideCharPointer());       // follows the kind that is chosen
        dialog->SetFileName (state->suggested.getFileName().toWideCharPointer());
        Com<IShellItem> folder;
        if (SUCCEEDED (SHCreateItemFromParsingName (state->suggested.getParentDirectory().getFullPathName().toWideCharPointer(), nullptr, IID_PPV_ARGS (&folder.p))))
            dialog->SetFolder (folder.p);
    }
    else
    {
        const COMDLG_FILTERSPEC types[] = { { L"Sounds", state->filter.toWideCharPointer() } };
        dialog->SetFileTypes (1, types);
    }

    {
        const std::lock_guard<std::mutex> guard (state->lock);
        if (! state->wanted)
            return;
    }
    const bool accepted = dialog->Show (state->owner) == S_OK;
    state->closed = true;
    if (! accepted)
        return;

    Com<IShellItem> item;
    wchar_t* path = nullptr;
    if (FAILED (dialog->GetResult (&item.p)) || FAILED (item->GetDisplayName (SIGDN_FILESYSPATH, &path)))
        return;
    const juce::File file { juce::String (path) };
    CoTaskMemFree (path);

    const std::lock_guard<std::mutex> guard (state->lock);
    if (state->wanted)
        juce::MessageManager::callAsync ([state, file]
        {
            if (state->wanted)                      // changes on the message thread only, which is where we are
                state->chosen (file);
        });
}

void OpenDialog::State::run (const std::shared_ptr<State>& state)
{
    const bool ready = SUCCEEDED (CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    choose (state);
    state->closed = true;
    if (ready)
        CoUninitialize();                           // may take its time: see the top of the header
}

unsigned __stdcall OpenDialog::State::entry (void* argument)
{
    {
        const std::unique_ptr<std::shared_ptr<State>> state (static_cast<std::shared_ptr<State>*> (argument));
        run (*state);
    }
    // This thread kept the plugin in memory, however long it took. Its last call can't be in code that it lets go of.
    HMODULE self = nullptr;
    GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR> (&State::entry), &self);
    FreeLibraryAndExitThread (self, 0);
}

void OpenDialog::show (juce::Component& owner, const juce::String& title, const juce::String& filter, std::function<void (const juce::File&)> chosen)
{
    auto next = std::make_shared<State>();
    next->title = title;
    next->filter = filter;
    next->chosen = std::move (chosen);
    begin (owner, std::move (next));
}

void OpenDialog::showSave (juce::Component& owner, const juce::String& title, const juce::File& suggested, const juce::StringArray& kinds, std::function<void (const juce::File&)> chosen)
{
    auto next = std::make_shared<State>();
    next->title = title;
    next->suggested = suggested;
    next->kinds = kinds;
    next->chosen = [kinds, suggested, then = std::move (chosen)] (const juce::File& f) { then (withEnding (f, suggested, kinds)); };
    begin (owner, std::move (next));
}

void OpenDialog::begin (juce::Component& owner, std::shared_ptr<State> next)
{
    if (state != nullptr && ! state->closed)
    {
        forEachDialog (state->thread, [] (HWND window) { SetForegroundWindow (window); });
        return;
    }

    state = std::move (next);
    state->owner = GetAncestor (static_cast<HWND> (owner.getWindowHandle()), GA_ROOT);

    HMODULE self = nullptr;
    GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR> (&State::entry), &self);
    auto shared = std::make_unique<std::shared_ptr<State>> (state);
    unsigned id = 0;
    if (const auto thread = _beginthreadex (nullptr, 0, &State::entry, shared.get(), CREATE_SUSPENDED, &id); thread != 0)
    {
        shared.release();
        state->thread = id;
        ResumeThread (reinterpret_cast<HANDLE> (thread));
        CloseHandle (reinterpret_cast<HANDLE> (thread));
    }
    else
    {
        state->closed = true;
        FreeLibrary (self);
    }
}

void OpenDialog::close()
{
    if (state == nullptr)
        return;
    {
        const std::lock_guard<std::mutex> guard (state->lock);
        state->wanted = false;
    }

    // Windows switches the host's window back on when the dialog closes. The two talk to each other while that happens,
    // so what the dialog sends has to be answered here, but nothing else may run: the host is in the middle of closing us.
    for (const auto start = GetTickCount64(); ! state->closed && GetTickCount64() - start < 2000;)
    {
        forEachDialog (state->thread, [] (HWND window) { PostMessageW (window, WM_CLOSE, 0, 0); });
        MsgWaitForMultipleObjects (0, nullptr, FALSE, 10, QS_SENDMESSAGE);
        MSG message;
        PeekMessageW (&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    }
}

#else

void OpenDialog::show (juce::Component& owner, const juce::String& title, const juce::String& filter, std::function<void (const juce::File&)> chosen)
{
    chooser = std::make_unique<juce::FileChooser> (title, juce::File(), filter, true, false, &owner);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [chosen = std::move (chosen)] (const juce::FileChooser& c)
                          {
                              if (c.getResult() != juce::File())
                                  chosen (c.getResult());
                          });
}

void OpenDialog::showSave (juce::Component& owner, const juce::String& title, const juce::File& suggested, const juce::StringArray& kinds, std::function<void (const juce::File&)> chosen)
{
    juce::StringArray patterns;
    for (const auto& kind : kinds)
        patterns.add ("*." + kind.toLowerCase());
    chooser = std::make_unique<juce::FileChooser> (title, suggested, patterns.joinIntoString (";"), true, false, &owner);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [chosen = std::move (chosen), suggested, kinds] (const juce::FileChooser& c)
                          {
                              if (c.getResult() != juce::File())
                                  chosen (withEnding (c.getResult(), suggested, kinds));
                          });
}

void OpenDialog::close() { chooser.reset(); }

#endif

} // namespace julienne
