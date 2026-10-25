<div align="center">
  <img src="Assets/Wide310x150Logo.scale-200.png" alt="Last Rich Presence" width="420" />

  <h1>Last Rich Presence</h1>
  <p><strong>Windows app for accurate, polished Discord Rich Presence across media, creative, and productivity workflows.</strong></p>

  <p>
    <img src="https://img.shields.io/badge/platform-Windows%2010%2F11-0078D4?style=for-the-badge&logo=windows&logoColor=white" alt="Windows 10/11" />
    <img src="https://img.shields.io/badge/UI-WinUI%203-0A5A9C?style=for-the-badge" alt="WinUI 3" />
    <img src="https://img.shields.io/badge/language-C%2B%2B20-00599C?style=for-the-badge&logo=cplusplus&logoColor=white" alt="C++20" />
    <img src="https://img.shields.io/badge/extension-Chromium%20MV3-3C873A?style=for-the-badge&logo=googlechrome&logoColor=white" alt="Chromium MV3" />
  </p>
</div>

## What It Does

Last Rich Presence keeps Discord aligned with what you are doing on Windows across three activity lanes:

- **Media:** music and video from players and streaming services you allow, nothing else.
- **Creativity:** Adobe-family desktop apps.
- **Productivity:** Microsoft Office apps and Codex.

The app is single-instance, tray-first, can start minimized to tray, and remembers every setting between launches.

## Interface Preview

<p align="center">
  <img src="Assets/v2.0.0-preview.png" alt="Last Rich Presence Interface" width="980" />
</p>

## Media: Only What You Allow

Windows reports every app that plays audio or video, including browsers, messaging apps, and games. Version 3 shares media only from sources you have allowed, in three layers:

1. **Players & services.** A curated list of music sources. Each one can be switched off on the Music page. All are on by default.
   - Streaming services: Spotify, Apple Music, YouTube Music, YouTube, Amazon Music, Deezer, TIDAL, SoundCloud, Bandcamp, Mixcloud, Twitch, JioSaavn, Gaana, Wynk Music, Pandora, Qobuz, Audiomack, Anghami, KKBOX, Yandex Music, NetEase Cloud Music, QQ Music, KuGou, Melon, SiriusXM, IDAGIO.
   - Third-party and self-hosted clients: Cider, Spotube, Plexamp, Roon, Feishin, Supersonic, Sonixd, Finamp.
   - Local players: Media Player, iTunes, foobar2000, MusicBee, MediaMonkey, AIMP, Winamp, WACUP, Strawberry, Dopamine, Harmonoid, Audacious, Tauon, fooyin, VLC.
   - Installed web apps (for example YouTube or YouTube Music installed from Edge) count as the service itself. Websites in a browser tab need the companion extension. It does not recognise the websites of Pandora and the services listed after it yet, so those are matched as desktop apps only.
2. **Discovered apps.** Any other app that plays media through Windows is listed the first time it plays something, unchecked. It stays hidden from Discord until you check it. Forget removes it from the list.
3. **Browsers.** A browser tab is shared only when the companion extension confirms it is one of the supported sites and that site is enabled. Every other tab is hidden, whatever its title says. Firefox has no companion extension, so Firefox media is never shared.

On top of the allowlist, a privacy layer still hides allowed media whose title, artist, or source matches the built-in adult/NSFW keyword list or your own blocked terms (Settings, Privacy & Safety). Messaging apps such as WhatsApp and Telegram are never shared.

When several allowed sources play at once, the one that is playing wins over one that is paused, then the session Windows considers current, then the most recently changed one.

When something is playing but hidden, the Home and Music pages say which source it is and why, for example "Chrome is hidden: no supported site confirmed by the browser extension".

## Creativity and Productivity

- Detect supported apps from foreground and visible windows (`ForegroundPreferredVisibleFallback`, `ForegroundOnly`, `VisibleWindowOnly`).
- Per-app filters, project or file-name display, idle behavior, and activity type override.
- Creativity privacy modes: `Normal`, `AppOnly`, `Private`.
- Each lane publishes under its own Discord application, so all three can show at once.

Supported desktop apps:

- Creativity: Adobe Photoshop, Illustrator, Premiere Pro, After Effects, InDesign, Audition, Media Encoder, Lightroom, Lightroom Classic, InCopy, Dreamweaver, Animate, XD, Bridge, Character Animator, Fresco, Dimension, Substance 3D Painter, Designer, Sampler, Stager, Modeler, Acrobat.
- Productivity: Word, Excel, PowerPoint, OneNote, Access, Publisher, Visio, Project, Codex.

## Settings and Data

Settings live in `%LOCALAPPDATA%\LastProjects\LastRichPresence\settings.json`. The file is written atomically, and an unreadable file is kept as `settings.invalid.json` instead of being overwritten. Settings export and import use `settings-export.json` in the same folder and the same JSON format (schema version 3). Exports from version 2 still import.

Launch-on-startup and start-minimized are mirrored to `HKCU\Software\LastProjects\LastRichPresence` so they apply before the window loads.

Upgrading from 2.x: earlier unpackaged builds could not save settings at all, so a fresh install of 3.0 starts from defaults. Packaged (MSIX) installs have their previous settings moved into `settings.json` on first launch.

## Requirements

### Runtime

- Windows 10/11
- Discord desktop client
- For browser media: Chrome or Edge with the companion extension

### Build

- Visual Studio 2026 with Desktop development for C++
- MSVC toolset `v145`
- Windows SDK 10.0.26100
- Node.js on `PATH` for browser-extension syntax checks
- Inno Setup 6 (per-machine or per-user install) for the unpackaged installer

## Build and Verify

Open [Last Rich Presence.sln](Last%20Rich%20Presence.sln) in Visual Studio and build one of these configurations:

| Configuration | Purpose |
| --- | --- |
| `Debug` / `Release` | Standard development builds |
| `Release-Inno` | Unpackaged, self-contained build for the Inno installer |
| `Release-MSIX` | Packaged MSIX build |

All build output goes to `build/` (binaries in `build/bin/<Platform>/<Configuration>/`, NuGet packages in `build/packages/`, installers in `build/dist/`). Deleting `build/` is always safe.

Quick verification:

```powershell
.\scripts\verify.ps1 -Configuration Debug -Platform x64
```

Also supported:

```powershell
.\scripts\verify.ps1 -Configuration Release -Platform x64
.\scripts\verify.ps1 -Configuration Release-Inno -Platform x64
.\scripts\verify.ps1 -Configuration Release-MSIX -Platform x64
```

The script restores NuGet packages, builds the solution, runs the extension JavaScript syntax checks, runs the native tests, validates release artifacts for `Release-Inno` and `Release-MSIX`, and performs a launch smoke test unless you pass `-SkipLaunchSmoke`.

The `Release-MSIX` run installs the freshly built package, launches it by packaged identity, verifies the top-level window, checks second-launch restore, uninstalls the package during cleanup, and removes any dev-certificate trust entries it added.

The GitHub Actions workflow in [.github/workflows/verify.yml](.github/workflows/verify.yml) runs the same script. It targets self-hosted Windows runners and is started manually (`workflow_dispatch`).

## Browser Extension Setup

1. Open `chrome://extensions` or `edge://extensions`.
2. Enable **Developer mode**.
3. Click **Load unpacked** and select the `browser-extension/` folder.
4. Launch the desktop app once so it registers the native-messaging host for its install path.
5. Choose which sites may appear on Discord in the app, on the Music page under Players & services. The extension popup only switches hints on or off.
6. Keep the committed extension `key` stable unless you also update the app-side allow-list, because native messaging is bound to the fixed extension ID.

The extension talks to the app through Chromium native messaging (host `com.lastprojects.lastrichpresence`). The native host forwards each hint into the running app over a local named pipe, and it does not launch the app if it is closed.

## Release Packaging

See [packaging/INSTALLER_GUIDE.md](packaging/INSTALLER_GUIDE.md).

- Inno installer: `build\dist\LastRichPresence-Setup-x64.exe`
- MSIX artifacts: `build\AppPackages\`

## Privacy and Network Notes

- Browser hints stay on your machine: native messaging plus a local named pipe.
- Album art lookups may query `itunes.apple.com`.
- When no album art is found and the player provides a thumbnail, the app can upload the image to Imgur to get a URL Discord can display. Turn off Show Album Art (Music page), or Suppress browser album art (Settings) for browser sources, to avoid this.

## Project Structure

```text
Last Rich Presence/
|- src/
|  |- core/                  # Detectors, Discord IPC, settings storage, startup registration
|  |  |- media/              # Media lane: source catalog and allowlist, session arbitration,
|  |  |                      #   browser-hint bridge, privacy filter
|  |  |- lanes/              # Creativity and Productivity lane controllers
|  |  |- settings/           # Settings controller, JSON codec, launch-on-startup
|  |- ui/                    # WinUI shell, pages, presenters, page state builders, tray
|- browser-extension/        # Chromium MV3 companion extension
|- packaging/                # App/MSIX manifests, icon resource, Inno Setup script and guide
|- scripts/                  # Build and verification scripts
|- tests/RefactorGuardTests/ # Native tests (media pipeline, settings, Discord IPC, lanes)
|- Assets/                   # App branding and curated fallback logos
|- Directory.Build.props     # Routes all build output into build/
|- Last Rich Presence.sln
```

## Troubleshooting

- **Something is playing but not on Discord.** Open the Home or Music page; it names the hidden source and the reason. Enable the app under Discovered apps, the service under Players & services, or install the browser extension.
- **Build fails with `LNK1201` or `LNK1104`.** Close the running app and rebuild.
- **Rich Presence does not update.** Make sure the Discord desktop app is running.
- **Extension changes do not appear.** Reload the unpacked extension.
- **Startup setting does not apply on unpackaged installs.** Check `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\LastRichPresence`.
- **A second launch seems to do nothing.** The app is already running in the tray; secondary launches bring the existing window back.
