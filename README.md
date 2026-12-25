<p align="center"><img src="docs/media/icon.png" width="86" alt="Rotating Black"></p>

<h1 align="center">Rotating Black</h1>

<p align="center"><b>One desk. Two worlds.</b><br>Live wallpapers for Windows and macOS, with a different view on every display.</p>

<p align="center"><a href="README.zh-CN.md">简体中文</a> · <a href="https://wanghcongcong-lulu.github.io/RotatingBlack/">Watch the 24-second film</a> · <a href="https://rotating-black.pages.dev/">Get the app</a> · <a href="NOTICE.md">Noncommercial license</a></p>

[![Two displays on a single desk, one showing a sunset reflected in a lake and the other a starry night](docs/media/hero.jpg)](https://wanghcongcong-lulu.github.io/RotatingBlack/)

Pick a quiet lake for the screen you work on and a moving night sky for the other. Keep one view all day, or let a playlist change it every half hour. Rotating Black is an independent desktop wallpaper app by **爱运动的Cc**.

## Try it with your own photos

1. Import a photo, GIF or local video into the library.
2. Choose a display and apply the wallpaper. Select your second display to give it a different scene.
3. Add a few favorites to a playlist and set a rotation interval. For a still photo, try the Studio's brush on the water and leave the shoreline still.

The artwork above and the [short film](docs/media/film.mp4) are concept illustrations. The film uses AI-assisted studio scenes, animated landscapes and an original score. The actual interface and feature set vary across platforms. The Windows interface is primarily in Chinese.

## Downloads and source

| Platform | Official download | Client code here |
| --- | --- | --- |
| Windows 10 / 11 x64 | [1.7.6](https://rotating-black.pages.dev/?platform=windows#get) | [C++20 / WebView2 / React](docs/BUILD-WINDOWS.md) based on 1.7.6 |
| macOS 14+ with Metal | [1.0.1 RC2 · Build 3](https://rotating-black.pages.dev/?platform=mac#get) | [SwiftUI / Metal](macOS/BUILDING.md) based on development Build 6 |

Official downloads are hosted on Quark and Baidu Netdisk. Access may require an account. The Windows installer lacks an Authenticode publisher signature. The Mac disk image is a release candidate and has not been notarized.

This source snapshot leaves out production services, catalog artwork, sample wallpaper packs and packaging tools. The public builds and the code here differ. Local media playback can be explored without bundling the online library. The Windows snapshot was compiled in Release mode with cached dependencies. The Mac snapshot has passed static checks and still needs an Xcode build and testing on a Mac.

## Where to start reading

- [Windows display host](engine/src/desktop/) and [playlist scheduler](engine/src/system/PlaylistScheduler.cpp) handle screen placement and timing.
- [Windows UI](ui/src/) and [Studio](ui/studio/) contain the library, controls and wallpaper editor.
- [Mac desktop](macOS/RotatingBlack/Desktop/) and [rendering](macOS/RotatingBlack/Rendering/) cover display tracking and scene playback.

[Report a problem or share a setup](https://github.com/wanghcongcong-lulu/RotatingBlack/issues). Please include your OS version, number of displays and media type. Leave personal file paths and account details out of screenshots.

## License

**Source available for noncommercial use.** Original client code is licensed under [PolyForm Noncommercial 1.0.0](LICENSE.md). Commercial use requires separate permission. See [license scope and inquiries](NOTICE.md) and [third-party notices](THIRD_PARTY_NOTICES.md). Artwork, branding and online wallpapers have separate rights.
