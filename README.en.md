# MagicalQuest3 Recomp - GBA

[Português](README.md) · **English**

Launcher 0.1.3 for local recompilation of Magical Quest 3 on Windows x64.

Download the `mq3r-v0.1.3.exe` installer from [Releases](https://github.com/Willem525/MQ3Recomp/releases). It includes the matching launcher, installs it to `%LocalAppData%\Programs\MQ3 Recomp` without administrator rights, and creates an **MQ3 Recomp** desktop shortcut. Open the launcher, check the requirements, and select a compatible US GBA ROM (BMQE) and an output folder. Click **Rebuild**, then **Play** when the build finishes.

Building requires Visual Studio Build Tools with x64 MSVC and the Windows SDK. The launcher includes CMake and SDL3. Each player supplies their own ROM.

Under **Video**, choose the window size, antialiasing (**None**, **2x**, or **4x**), and renderer. The antialiasing options use an edge filter for pixel art.

During gameplay, press **ESC** to open the pause menu. You can resume, adjust the volume, restart the game, or exit to the desktop. Restarting and exiting require confirmation.

## Customize characters

Click **Customize Characters** in the launcher. On first use, it builds a catalog of Mickey's four forms locally from the selected ROM and stores it beside the installed launcher. Choose a color, click the idle pose, save, and restart the game to apply it. You do not need to rebuild for each color change. **Clear existing customization** removes the color profile after confirmation. The game also works without opening the editor or saving a profile.

| Character | Base | Knight | Climber | Magician |
| --- | --- | --- | --- | --- |
| **Mickey** | ![Base Mickey](docs/images/mickey-base.png)<br>Editable | ![Knight Mickey](docs/images/mickey-knight.png)<br>Editable | ![Climber Mickey](docs/images/mickey-climber.png)<br>Editable | ![Magician Mickey](docs/images/mickey-magician.png)<br>Editable |
| **Donald** | ![Locked base Donald](docs/images/donald-base-locked.png)<br>Locked | ![Locked knight Donald](docs/images/donald-knight-locked.png)<br>Locked | ![Locked climber Donald](docs/images/donald-climber-locked.png)<br>Locked | ![Locked magician Donald](docs/images/donald-magician-locked.png)<br>Locked |

The images show Mickey's idle poses and locked silhouettes of Donald's forms. Character customization is at an early stage: parts sharing a palette index may change together, and some animation frames may retain their original color. Precise editing by sprite sector is planned for future versions. Donald customization follows next.

## Roadmap

1. **Character customization:** expand Mickey animation coverage, separate colors by sector, and unlock Donald's four forms.
2. **Graphics validation:** expand reproducible differential tests for editable poses and sectors.
3. **Netplay:** study deterministic synchronization, implement a prototype, and test it in gameplay sessions. Netplay is not available yet.

## Updates

On startup, the launcher checks public GitHub Releases and announces a newer version if one exists. Updating is optional. The **Update** button downloads the `mq3r-vVERSION.exe` installer over HTTPS, verifies its size and SHA-256 against the API metadata, closes the launcher, and applies the update directly. The desktop shortcut continues to point to the installed launcher. GitHub CLI, an account, and a token are not required.

Versions 0.1.1 and 0.1.2 recognize the 0.1.3 installer through their **Update** button. Your built game and save remain in the selected output folder. If you are updating from version 0.1.1, click **Rebuild** once. The build automatically recovers the save lock after an unexpected exit.

## Independence notice

**The ROM and other files needed to run the game are not included. You must provide your own decrypted ROM; the launcher recompiles it locally on your PC.**

**This project is not affiliated with or endorsed by Nintendo, Capcom, or Disney.** The project does not claim rights to the game, its characters, or its trademarks.
