<img align="left" width="100" height="100" src="indra/newview/icons/release/firestorm_256.png" alt="Backdraft logo"/>

**Backdraft is a third-party viewer for Second Life, based on the [Firestorm](https://www.firestormviewer.org) viewer.**

<br clear="left"/>

## What's different from Firestorm

- **Inventory sorting.** Choose the folder when you accept, buy or unpack something, or set one for automatically accepted items. Subfolders can be named after the date, the region or the sender, and nearby chat shows where automatically accepted items went. Based on "Accept in" from the Catznip viewer, by Kitty Barnett.
- **Its own name, artwork and settings.** Backdraft installs next to Firestorm and keeps its settings, cache and logs in separate folders.
- **No startup downloads from Firestorm's servers.** Firestorm's online data, such as client tags, agent lists, script libraries and the grid list, is no longer fetched.
- **Linden Lab's login page and grid status feed** are used in place of Firestorm's.
- **Second Life only.** OpenSim support is left out, along with Vivox, the older voice software. Second Life voice uses WebRTC, which is included.

Everything else is Firestorm, and most of the credit belongs to its developers and to the Second Life viewer it is built on.

## An independent project

Backdraft is an independent project. It is not made, endorsed or supported by the Firestorm team (The Phoenix Firestorm Project, Inc.) or by Linden Lab. Please don't take Backdraft problems to Firestorm support.

## Download

There is no public release yet. When there is one, it will be on the [releases page](https://github.com/twoprims/backdraft-viewer/releases). Windows is the only platform being built and tested so far.

## Building

Firestorm's build instructions apply:

- [Windows](doc/building_windows.md)
- [Mac](doc/building_macos.md) (not tested with Backdraft)
- [Linux](doc/building_linux.md) (not tested with Backdraft)

## Branches

- **`backdraft`** is the main branch.
- **`master`** is a leftover copy of Firestorm's code and isn't used here.

Backdraft follows the versions Firestorm tags as betas and releases, not its nightly code. A [workflow](.github/workflows/backdraft-sync.yml) opens a pull request when there is a new one, and it is reviewed before being merged.

## Help and support

Help links inside the viewer still open Firestorm's wiki, which covers most features. There is no support channel or bug tracker for Backdraft yet. Please only report a problem to Firestorm if it also happens in an unmodified Firestorm.

## License

The source code is available under the GNU Lesser General Public License, version 2.1. See [LICENSE](LICENSE) and the [doc](doc) folder for the full terms, including those for the Second Life artwork.

Second Life is a trademark of Linden Research, Inc.
