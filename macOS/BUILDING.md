# Building Rotating Black for macOS

This client is based on **1.0.1 Build 6**, a development snapshot. The public Mac download is **1.0.1 RC2 Build 3**. This tree has its own bundle identifier, `app.k12.rotatingblack.source`, so local builds use a separate sandbox. Quit any other copy before testing desktop playback.

The [repository license](../LICENSE.md) permits noncommercial use under its terms. The original author credit is preserved in the app metadata.

## Build the app

Use a Mac with macOS 14 or later, Metal support and a full Xcode installation selected for command-line builds. The project uses Swift 5 language mode and Apple SDK frameworks. It has no Swift package dependencies. Python 3 is used for project regeneration and by an optional signing verification step.

From the repository root, run the following commands.

```sh
cd macOS
/bin/zsh ./Build.command Release
```

The script builds the shared `Rotating Black` scheme and checks the local ad hoc signature. It leaves the app at `Build/DerivedData/Build/Products/Release/Rotating Black.app`. It does not install or launch the app. No developer account, service credentials, packaging tools or DMG are required to build it.

For debugging, run `/bin/zsh ./Build.command Debug` or open `Rotating Black.xcodeproj` in Xcode and select **Rotating Black** on **My Mac**. After adding, moving or removing Swift files or top-level resources, regenerate the project from this directory with `python3 GenerateProject.py`. Keep the `Resources/Scenes` folder intact. The app loads its shaders and offline player by filename.

## Checks

From `macOS/`, run `/bin/zsh ./Verify.command` to compile and run the catalog transfer checks. The test executable links the real catalog client against local fixtures and intercepts requests through a mock URL protocol. It runs separately from the app.

On a Mac, also check the menu bar, the Nocturne wallpaper, the Midnight Snow editor example, local imports, per-display playback and offline export. The source snapshot was prepared on Windows. Swift syntax, project and scheme references, property lists and bundled resource paths were checked statically. Xcode compilation, Swift type checking, code signing, Metal rendering and runtime tests still need verification on macOS.

## What is included

- The desktop client, library, editor, local media and web playback, display controls and catalog client.
- The original Nocturne and Studio Metal shader sources and the offline JavaScript player. Midnight Snow is rendered locally from Nocturne.
- Public catalog and update endpoints plus the public key for verifying release signatures. Online features depend on the availability of the corresponding services. Catalog previews are fetched on demand and cached locally.

## What is omitted

The source distribution excludes the 120 bundled catalog covers and their index, stock images, video and GIF files, HTML sample wallpapers and their dedicated renderers, prebuilt scene documents, artwork for the app and menu icons, and internal recording and profiling tools. The app uses the generic application icon and a system menu bar symbol.

No catalog media, server implementation, signing secrets, installer, disk image tooling, vendored packaging dependencies or user profiles are included. The client license does not grant rights to media retrieved from external services.
