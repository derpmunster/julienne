; Tahdistin for Windows. Built on GitHub by .github/workflows/build.yml:
;   ISCC /DAppVersion=0.1.0 /DFiles=<folder with the built files> Tahdistin.iss
; The folder has the plugin in Tahdistin and the program in app. With /DWithoutApp it is a Setup like the ones
; up to 0.1.2, which had the plugin alone, for testing an update from those.

#define PluginName "Tahdistin"
#define PluginWhat "An editor for recorded guitar takes that cuts, cleans and brings them onto the beat, free to use."
#define PluginKind "effects"
#define PluginFolder "Effects"
#define PluginArt "tahdistin-"
#define PluginPage "https://eetusalin.fi/projects/tahdistin/"
; Never change this: it is how a new version finds and replaces the old one.
#define PluginId "{{46FA788C-84AF-4916-A380-6E880E1A9274}"

#ifndef WithoutApp
  #define WithApp
#endif

#include "common.iss"
