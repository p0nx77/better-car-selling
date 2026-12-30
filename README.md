# Better car selling

By p0nx77

Better car selling is a GTA VI Story Mode mod for selling vehicles at Pay 'n' Spray and other buyers.

- Removes the daily Pay 'n' Spray sales cap and lets eligible vehicles stolen nearby be sold.
- Removes the post-sale cooldown at Pay 'n' Spray and Moses.
- Removes the repeat-sale discount from sale quotes and map previews, including for models sold in existing saves.
- Removes fitted trackers and clears keyless immobilizers when you take the driver's seat.

## Install

Requires GTA VI build 1.0.2.1 on Windows x64 and VISE. The mod accepts the game image layouts reported by VODKA and Tequila Native. Nearby-theft and repeat-sale features require the VISE hooks capability.

1. Close the game.
2. Copy **Better car selling.asi** and **Better car selling.ini** into the VISE plugins folder for your launcher. For VODKA, use %LOCALAPPDATA%\vodka\plugins.
3. Start GTA VI and load Story Mode.

All six options are enabled in the bundled INI. Set any option to 0 and restart the game to disable it. See [README.txt](README.txt) for the settings and their scope.

## Build from source

Install Visual Studio 2022 Build Tools with the C++ x64 tools and a Windows SDK. From the repository root, run these commands in PowerShell.

    .\Build.ps1
    .\tests\Run.cmd

The build writes an ASI and INI ZIP to the release folder. The offline tests use a simulated VISE host and check mod behavior with stock and alternate image sizes. Python 3 is required only for the optional executable verification in tests/VerifyGameImage.py.

The repository includes the required VISE 1.0.0 SDK headers and their MIT license. [VISE 1.0.0](https://github.com/letilav0/VISE/tree/v1.0.0)
