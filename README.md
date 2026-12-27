# PicoTorrent

## About this fork

Unofficial fork of PicoTorrent with the following changes:

- "Last upload" / "Last download" no longer show "-" after a program restart
- No lag or flickering when scrolling the torrent list
- Restarting after a settings change no longer fails
- New "Dark" theme option
- Various crash, memory-safety and input validation fixes

## Building

Requirements: 
- Visual Studio 2022 (or Build Tools) with the C++ desktop workload
- MSVC v14.38 toolset
- .NET SDK 8 
- Git

Run in "Developer Command Prompt for VS 2022":

```
git clone --recursive https://github.com/KedarCZ/picotorrent
cd picotorrent
git -C vendor/wx apply ../../patches/wx.patch
git -C vendor/vcpkg apply ../../patches/vcpkg.patch
vendor\vcpkg\bootstrap-vcpkg.bat
dotnet tool restore
dotnet cake --platform=x64 --configuration=Release
```

OG README:

The binaries are in `build-x64\Release`.

![CI](https://github.com/picotorrent/picotorrent/workflows/CI/badge.svg)
[![Discord](https://img.shields.io/discord/759537913205227580)](https://discord.gg/tV3dFrv)

A tiny, hackable BitTorrent client written in modern C++. Based on
Rasterbar-libtorrent to provide high performance and low memory usage.

<p align="center">
    <img src="res/screenshot1.png?raw=true" width="614" />
</p>


## Quick facts

- Full support for BitTorrent 2.0 ([BEP-52](http://bittorrent.org/beps/bep_0052.html)), v1, v2 and v1+v2 hybrid torrents.
- Supports DHT, PeX, LSD, UPnP.
- (Azureus-style) peer ID: `-PI-`. Example: `-PI0151-` (major: 0, minor: 15, patch: 1).
- User agent: `PicoTorrent/x.y.z`.
- Native look-and-feel across Windows versions.
- Easy to use with high performance.

*The portable version of PicoTorrent requires manual installation of [the Microsoft Visual C++ Redistributable for Visual Studio 2019](https://visualstudio.microsoft.com/downloads/).*


## Download for Windows

[![Download zip](https://custom-icon-badges.demolab.com/badge/-Download-blue?style=for-the-badge&logo=download&logoColor=white "Download zip")](https://github.com/picotorrent/picotorrent/releases)


## Building PicoTorrent

To successfully build PicoTorrent, you need the following libraries and
applications installed,

 * [CMake (>= v3.14)](https://cmake.org/download/).
 * [Visual Studio 2019 Build Tools](https://visualstudio.microsoft.com/downloads/) (or regular Visual Studio 2019) with the C++ toolset.
 * [OpenSSL v1.1.1](https://slproweb.com/products/Win32OpenSSL.html) (*not*
   the light version) for the architecture you plan on building. Both Win32
   and Win64 can be installed side by side.
 * [Boost 1.73.0](https://www.boost.org).
 * [Chocolatey](https://chocolatey.org/install) (Optional) if you plan to build
   or test the Chocolatey package.
 * [.NET Core](https://dotnet.microsoft.com/download). Used for the build scripts.

```
λ git submodule update --init --recursive
λ dotnet tool restore
λ dotnet cake --platorm=[x86|x64] --configuration=[Debug|Release]
```


## Translations

PicoTorrent uses [Weblate](https://translate.picotorrent.org/) to handle the translation process. If you want to help, feel free to signup and give your contribution.


## License

Copyright (c) Viktor Elofsson and contributors. PicoTorrent is provided
as-is under the MIT license. For more information see [LICENSE](LICENSE).
