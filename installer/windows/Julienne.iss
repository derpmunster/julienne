; Julienne for Windows. Built on GitHub by .github/workflows/build.yml:
;   ISCC /DAppVersion=0.1.0 /DFiles=<folder with the built files> Julienne.iss

#define PluginName "Julienne"
#define PluginWhat "A sample slicer that follows your song's tempo, free to use."
#define PluginKind "generators"
#define PluginFolder "Generators"
#define PluginArt ""
#define PluginPage "https://eetusalin.fi/projects/julienne/"
; Never change this: it is how a new version finds and replaces the old one.
#define PluginId "{{5B7A1F0E-94C3-4D27-8E1B-7C02A6D3F958}"

#include "common.iss"
