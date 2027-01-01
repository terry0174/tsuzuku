# Tsuzuku

[正體中文](README.zh-TW.md)

A manga and picture viewer for Windows and Linux, in the spirit of MangaMeeyaCE. Its name is Japanese つづく, "to be continued", as at the end of each chapter of a manga.

![Thumbnails of the volumes in a folder](docs/images/thumbnails-en.png)

![Two pages side by side, read from right to left](docs/images/preview-en.png)

## What it does

- **Thumbnails** of folders and archives, with their covers, the page you reached, a search, and the usual file operations
- **Preview mode**: one page or two side by side, right to left or left to right, fit to the window or zoomed, a page slider showing the pages around; at the last page, on to the next volume
- **Reading mode**: all the pages one below the other, for webtoons
- **Pictures**: JPEG, PNG, GIF, WebP, AVIF, JPEG XL, TIFF, BMP; animations play
- **Archives**: ZIP (CBZ), RAR (CBR, RAR5 too), 7z (CB7), TAR (CBT); Japanese, Chinese and Korean file names inside them
- **Fast and light**: pages decoded in the background and preloaded, the memory used kept within limits you can set
- **Says what went wrong**: which file and why, on the page and in a log; crash dumps on Windows
- **Offline**: it does not connect to the internet and collects no data; its settings, history and logs stay on your computer
- Bookmarks, reading history, keyboard shortcuts and mouse buttons you can change, dark and light themes, English, Traditional Chinese and Simplified Chinese (the first start follows the system's language)
- A portable version for Windows

## Download

From the [Releases](https://github.com/terry0174/tsuzuku/releases):

- **Windows** 10 (1809 or later) and 11, 64-bit: the installer (`…-windows-x64-setup.exe`) or the portable version (`…-windows-x64-portable.zip`)
- **Linux**: the AppImage (`…-x86_64.AppImage`), for distributions with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later)

macOS is not supported: it is built and tested in CI only, never released.

Each file can be checked to come from this repository's release workflow: see [Checking the files](docs/USER_GUIDE.md#checking-the-files).

How to install and use it: the [User Guide](docs/USER_GUIDE.md).

## Building

With CMake 3.22 or later and Ninja, a C++20 compiler (MSVC on Windows, GCC or Clang on Linux, Xcode on macOS), Qt 6.12 and [vcpkg](https://github.com/microsoft/vcpkg), which builds the libraries for pictures and archives. The steps for each platform are in [docs/BUILD.md](docs/BUILD.md) (in Traditional Chinese). On Windows, after setting up `CMakeUserPresets.json` as described there:

```powershell
scripts\build.cmd test    # build and run the tests
```

The program is then `build/dev/tsuzuku.exe`.

## Development

Tsuzuku is written by an AI (Claude Code) and accepted by its owner one milestone at a time; the plan, the process and the progress are in [docs](docs): [project_plan.md](docs/project_plan.md), [development_process.md](docs/development_process.md), [roadmap.md](docs/roadmap.md); the rules and commands for the AI in [CLAUDE.md](CLAUDE.md) (all in Traditional Chinese). Bug reports and suggestions are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md). What changed in each version: [CHANGELOG.md](CHANGELOG.md).

## License

Copyright (C) 2026 terry0174

Tsuzuku is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version. See [LICENSE](LICENSE).

The third-party software in the packages (Qt and the libraries for pictures and archives) is under its own licenses, listed in `THIRD-PARTY-NOTICES.txt` beside the program, which [tools/make-notices](tools/make-notices) writes when packaging.
