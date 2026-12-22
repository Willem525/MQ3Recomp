# MagicalQuest3 Recomp

[Português](README.md) · **English**

Launcher 0.1.0 for local recompilation of Magical Quest 3 on Windows x64.

Download the launcher from [Releases](https://github.com/Willem525/magicalquest3gbar/releases). Open it, check the requirements, and select a compatible US GBA ROM (BMQE) and an output folder. Click **Rebuild**, then **Play** when the build finishes.

Building requires Visual Studio Build Tools with x64 MSVC and the Windows SDK. The launcher includes CMake and SDL3. Each player supplies their own ROM.

Under **Video**, choose the window scale, antialiasing (**None**, **2x**, or **4x**), and renderer. The antialiasing options use an edge filter for pixel art. If your existing game build predates internal runtime version 0.78.41, click **Rebuild** before using them.

## Updates

The **Update** button checks the public GitHub Releases API over HTTPS, downloads a newer version, verifies its size and SHA-256 against the API metadata, keeps a recovery copy of the previous launcher beside it, and restarts. GitHub CLI, an account, and a token are not required.

Older release candidate launchers still use their previous update mechanism to reach version 0.1.0. You can also download 0.1.0 directly from Releases. Starting with 0.1.0, the button uses HTTPS only. Your built game and save remain in the selected output folder. If an update changes the internal runtime version, use **Rebuild** in the new launcher.

## Independence notice

**The ROM and other files needed to run the game are not included. You must provide your own decrypted ROM; the launcher recompiles it locally on your PC.**

**This project is not affiliated with or endorsed by Nintendo, Capcom, or Disney.** The project does not claim rights to the game, its characters, or its trademarks.
