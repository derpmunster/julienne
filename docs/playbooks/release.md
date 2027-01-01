# Versions, dev build, installers, guides, website

Read this to prepare a version of either product, or to update a guide or the website. **Merging into `main`, publishing and the website need the owner's yes,** given for that version.

## What a release is here

Neither product has ever had a tag or a GitHub release of its own. There is one release, `dev`, a pre-release that each green push to `main` deletes and makes anew: Setup files of both products, a zip of Julienne, two pictures. See it with `gh api repos/derpmunster/julienne/releases/tags/dev --jq '[.published_at, .target_commitish, (.assets[].name)]'`.

The versions people get are on eetusalin.fi. How a file gets from `dev` to the website is not recorded in this repository: OPEN (Q5). Do not guess it. Hand the owner the Setup files of a named commit.

## Steps

1. **Settle what is in it:** `git log --oneline <commit of the last version>..main -- engine app ui fl` for Julienne; add `guitar tahdistin standalone` for Tahdistin. Changes of `engine/` belong to both.
2. **The number,** one line each in `CMakeLists.txt`: `project (Julienne VERSION ...)`, `set (TAHDISTIN_VERSION ...)`. DLL, app and CI's installer step read them there, the last with a pattern, so keep the spelling: digits and dots only. Each product counts by itself. Never give a build with other content the number of one that is on the website: Windows shows only the number.
   - Julienne: `main` is newer than what was first called 0.0.10 (`27c9654` changed the sound). The next number is OPEN (Q2), 0.0.11 recommended.
   - Tahdistin: whether 0.6.1 goes out before it was tried by hand is OPEN (Q3).
3. **Texts:** README table, the guide, pictures ([windows](windows.md#look-at-it)), `installer/windows/README.txt` if installing Julienne by hand changed.
4. **Pull request** without `[skip ci]`. Wait for Windows; it takes the pictures, builds both Setup files, installs them, and updates over one made with the number 0.0.1.
5. **Ask the owner** with the Setup file from that run (`Windows-x64` among its files), what changes in old projects, and what nobody has tried.
6. **After the yes:** squash-merge, without `[skip ci]`. Check that `dev` carries the new commit.
7. **Website:** the owner's step (Q5). Then [STATUS](../STATUS.md).

## The guides

`docs/Julienne Users Guide.pdf` and `docs/Tahdistin Users Guide.pdf` are exported from online documents that are private: the owner has them. Never write their addresses here, and never edit or rebuild the PDF by other means, since it would lose its source. Without access, put the text that has to change into your report.

- The file names stay: installer, zip and README use them.
- Every feature a user can see belongs in the guide, in the same pull request.
- Neither guide names its version.
- **Julienne's guide promises three things that are not always so:** that Punch and Tails work on the whole loop (reversed slices get neither), that the loop stays when the file is moved or deleted (not above 16 MB of FLAC), and that double-click brings back the found tempo (not after a project was opened). Tahdistin's says that everything is saved in the FL project, the recording too (not for the very longest), and that Clean cuts the empty ends (for a take recorded with the song only once Cut the empty ends is ticked). It does not say that a finished project keeps its old sound after an update, and how to get the new one ([saved-state](../tahdistin/saved-state.md#marks-for-an-old-sound)). See the known faults of [Julienne](../julienne/README.md#known-faults-not-fixed) and [Tahdistin](../tahdistin/README.md#known-faults-and-limits-not-fixed).

## Installers

`installer/windows/Julienne.iss` and `installer/windows/Tahdistin.iss` have names, page and ID; `common.iss` does the work.

- **`PluginId` never changes.** It is how an update finds the old version.
- Setup finds each FL Studio in Program Files, and one more from the registry; `/FL="folder"` adds one by hand.
- Julienne's Setup stops where there is no FL Studio; Tahdistin's then installs the app.
- `/DWithoutApp` builds Tahdistin's Setup with the plugin alone, as up to 0.1.2, to test updates from it.
- Everything that is in the plugin's folder is installed. A file anywhere else needs a line in `[Files]` and a check in `CheckAll` in `test-installer.ps1`, or nobody notices that it is missing.
- **CI names each file it hands out** (`.github/workflows/build.yml`: Collect the files, `upload-artifact`, `gh release create`). A new file has to be added there, or it is missing from `dev` without an error. A renamed one makes `gh release create` fail, after the old `dev` was already deleted (read in the workflow).
- **Julienne's zip** holds the plugin's folder, `LICENSE.txt`, `THIRD_PARTY_NOTICES.md`, the guide and `installer/windows/README.txt`, which is about Julienne alone: how to copy it by hand.
- Tahdistin has no zip. Whether that is on purpose is not recorded.
- Nothing is signed: Windows warns, and the texts say so.

## Website and links

People are sent to https://eetusalin.fi/projects/julienne/ and https://eetusalin.fi/projects/tahdistin/, never to GitHub: in installers, guides, windows and the license. In the README, GitHub links are for building and source (owner, 2026-12-31). Neither product has a reel. For products that have one, agents make it by script and the owner approves it (owner, 2026-12-31).

## A complete answer or change also covers

- Which commit, which Setup file, and that the number is new.
- The other product: `dev` always has both, and a change in shared code is in both.
- Old projects and takes, updates over an older version, a copy made by hand from the zip.
- README, guide and website saying the same; "planned" for Julienne's other formats.
- What nobody has tried by hand, said plainly.
