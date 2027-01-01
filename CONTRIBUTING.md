# Contributing to Tsuzuku

[正體中文](CONTRIBUTING.zh-TW.md)

Thank you for helping. Tsuzuku is made in an unusual way: an AI (Claude Code) writes the code, and its owner decides what is done and accepts the work one milestone at a time, as described in [docs/development_process.md](docs/development_process.md) (in Traditional Chinese). So the way to take part is through issues.

## Reporting a bug

Open an issue with the **Bug report** form, and include:

- **The version**: Help → About Tsuzuku, then Copy, and paste it. Besides the version, the system and the libraries, it lists the folders where Tsuzuku keeps its data, which may show your user name: replace it if you like
- **What happened**: what you did, what happened and what you expected; whether it happens every time
- **The log**: Help → Open Log Folder, the newest `tsuzuku-<date>-<time>.log`. It has the paths of the files you opened: look through it and replace what you would rather not show
- **After a crash on Windows**: the `.dmp` file in the same folder. It holds a part of the program's memory, which can include the names of your files: attach it only if you are fine with that
- **A file that does not open or shows wrong**: what kind of file it is (its format and size, the program that made it). Do not attach manga or pictures you have no right to share; if you can, make a small file that shows the same problem

## Security problems

A file made to crash Tsuzuku or to misuse its memory, for example: report it privately, not in an issue. See [SECURITY.md](SECURITY.md).

## Suggesting a feature

Open an issue with the **Feature request** form: what you want to do, and how you do it now. Tsuzuku aims to be a fast and simple viewer in the spirit of MangaMeeyaCE ([docs/project_plan.md](docs/project_plan.md), in Traditional Chinese); the owner decides what is done and when.

## Pull requests

Please open an issue first and talk about what you want to change. The code is written by an AI following the plan, one milestone at a time, so a pull request sent without talking first may not fit in and may be closed. The owner decides whether a change is made and how: by merging your pull request, or by having it written in a milestone.

## Translations

The interface is in English, Traditional Chinese and Simplified Chinese. The Simplified Chinese translation was made with AI, following a glossary of the interface's terms, and checked in parts by the owner: if you find a mistake, please open an issue. The translations are Qt Linguist files in [resources/translations](resources/translations). If you would like to add a language, open an issue first.

## Building and the code

How to build and run the tests on each platform: [docs/BUILD.md](docs/BUILD.md). The conventions of the code and the tests are in [CLAUDE.md](CLAUDE.md), the instructions the AI follows (both in Traditional Chinese).

## License

By contributing, you agree that your contributions are licensed under the GNU General Public License, version 3 or later, as Tsuzuku is.
