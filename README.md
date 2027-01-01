<p align="center">
  <a href="https://backdraftviewer.app"><img src=".github/backdraft-banner.png" alt="Backdraft, a third-party viewer for Second Life"></a>
</p>

<p align="center">
  <a href="https://backdraftviewer.app/#download"><b>Download</b></a> &nbsp;|&nbsp;
  <a href="https://backdraftviewer.app/release-notes">Release notes</a> &nbsp;|&nbsp;
  <a href="https://backdraftviewer.app/help">Help</a> &nbsp;|&nbsp;
  <a href="https://backdraftviewer.app/verify">Check a download</a>
</p>

**Backdraft is a third-party viewer for Second Life, based on the [Firestorm](https://www.firestormviewer.org) viewer.**

## What's different from Firestorm

- **Inventory sorting.** Choose the folder when you accept, buy or unpack something, or set one for automatically accepted items. Subfolders can be named after the date, the region or the sender, and nearby chat shows where automatically accepted items went. Based on "Accept in" from the Catznip viewer, by Kitty Barnett.
- **Use it from your own programs.** A script or app on your computer can work in your logged-in session, over HTTP or MCP. It is off until you turn it on, needs a token, and you choose what a program may do. Programs can't pay, buy or let a script take your L$. See [how it works](https://backdraftviewer.app/help#programs).
- **Copy many asset UUIDs at once.** Select several items in your inventory and copy a list of their names and UUIDs.
- **Its own name, artwork and settings.** Backdraft installs next to Firestorm and keeps its settings, cache and logs in separate folders.
- **No startup downloads from Firestorm's servers.** Firestorm's online data, such as client tags, agent lists, script libraries and the grid list, is no longer fetched.
- **Its own login page.** It shows Backdraft news, Second Life's grid status and Linden Lab's destinations. The viewer tells it which version you have, so it can say when there's an update.
- **Second Life only.** OpenSim support is left out, along with Vivox, the older voice software. Second Life voice uses WebRTC, which is included.

Everything else is Firestorm, and most of the credit belongs to its developers and to the Second Life viewer it is built on.

## An independent project

Backdraft is an independent project. It is not made, endorsed or supported by the Firestorm team (The Phoenix Firestorm Project, Inc.) or by Linden Lab. Please don't take Backdraft problems to Firestorm support.

## Download

Get it from [backdraftviewer.app](https://backdraftviewer.app) or the [releases page](https://github.com/twoprims/backdraft-viewer/releases). There are versions for Windows, macOS and Linux.

## Building

Firestorm's build instructions apply:

- [Windows](doc/building_windows.md)
- [Mac](doc/building_macos.md)
- [Linux](doc/building_linux.md)

## Branches

- **`backdraft`** is the main branch.

Backdraft follows the versions Firestorm tags as betas and releases, not its nightly code. A [workflow](.github/workflows/backdraft-sync.yml) opens a pull request when there is a new one, and it is reviewed before being merged.

## Help and support

Help links inside the viewer still open Firestorm's wiki, which covers most features. There is no support channel or bug tracker for Backdraft yet. Please only report a problem to Firestorm if it also happens in an unmodified Firestorm.

## License

The source code is available under the GNU Lesser General Public License, version 2.1. See [LICENSE](LICENSE) and the [doc](doc) folder for the full terms, including those for the Second Life artwork.

Second Life is a trademark of Linden Research, Inc.
