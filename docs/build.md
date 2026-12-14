# Building BS Scarlett 2i2

Use Windows 11 with Visual Studio 2022 or 2026. Install **Desktop development with C++**, the x64 MSVC toolchain, the Windows SDK and the Visual Studio CMake tools. These instructions also work from Windows PowerShell 5.1. The installer build uses [Inno Setup 6](https://jrsoftware.org/isdl.php), tested with 6.7.1.

## Driver and helper

Run this in the repository root to compile the x64 DLL, settings app, Windows helper and test programs without making an installer.

~~~powershell
.\build.ps1 -NoInstaller
~~~

The script runs the automated tests. It uses the SDK headers bundled with the matching release source ZIP when present. For a Git checkout it fetches Steinberg ASIO SDK 2.3.4 and verifies its SHA-256 before extraction. No VB-CABLE package or Inno Setup installation is needed for this command.

To preview the settings panels without enabling audio, run `TestPresets.exe` from the Release directory with an existing output directory as its only argument. It writes PNGs of the hardware and helper controls in both states using sample settings.

The default build directory is `%USERPROFILE%\CodexLocal\ScarlettDriver\public\build`. The binaries are in its Release subfolder. Use `-BuildRoot` to put the build tree elsewhere. Use a fresh build directory when changing the source checkout or Visual Studio generator.

## Installer and release

Run the following command to build a distributable installer, verify its package contents and prepare a matching source archive. Adjust the compiler path to your installation.

~~~powershell
.\release.ps1 -InnoCompiler 'C:\SOFTWARE\Inno Setup 6\ISCC.exe'
~~~

For the installer alone use `.\build.ps1` with the same `-InnoCompiler` argument. The full build downloads the original [VB-CABLE Pack 46](https://vb-audio.com/Cable/) to the external package cache and checks its SHA-256. The vendor package remains separate from the Git source. To build offline, use `-PackageCache` with a directory containing `VBCABLE_Driver_Pack46.zip` and, for Git checkouts, `asio-2.3.4.zip`. The pinned names, URLs and checksums are in [build.ps1](../build.ps1).

The verification executable runs without elevation. It exercises both wizard selections and extracts the same vendor archive into a temporary directory. It verifies the archive, vendor installer, ARM64 driver and licence. It never runs the VB installer or registers an audio driver. Before declaring a stable release, also try both real installation paths and a reboot on a spare Windows system.

### Publishing a GitHub release

1. Commit the project source, documentation and scripts. Keep the vendor binaries, personal settings, compiler, build directories and reports outside Git.
2. Tag the exact revision used to build the installer. For this release use `v0.5.7`.
3. Attach all three files from the release directory alongside the build directory. The default is `%USERPROFILE%\CodexLocal\ScarlettDriver\public\release`.

| Asset | Purpose |
| --- | --- |
| BS-Scarlett-2i2-0.5.7-Setup.exe | Installer with optional VB-CABLE |
| `BS-Scarlett-2i2-0.5.7-source.zip` | Matching source, project scripts, GPL and the three ASIO SDK headers with their licence |
| `SHA256SUMS.txt` | SHA-256 values for the two assets |

GitHub’s automatically generated archives contain only the Git files. Keep the separate matching source ZIP available with the binary release. Preserve the [third-party notices](../THIRD_PARTY.md) and check current redistribution terms before publishing.

Use the following command in the download directory to compare the installer hash with `SHA256SUMS.txt`.

~~~powershell
Get-FileHash .\BS-Scarlett-2i2-0.5.7-Setup.exe -Algorithm SHA256
~~~

## Runtime checks

The Windows mode registers **BS Scarlett 2i2 Early Start** for the installation account. Its only action runs the installed `ScarlettWindows.exe --early-start` at sign-in under that user's interactive token. The audio-only launcher checks the exact startup command and Windows startup approval before starting `--first-run` or `--run`. It never executes arbitrary registry commands. The normal Windows startup entry remains as a fallback. The installer leaves unrelated tasks alone.

`TestStartup.exe` checks both launch modes, paths with spaces, disabled startup, existing instances and modified commands. After installing, compare the timestamps in [the startup report](diagnostics.md) with sign-in time. Check both the first sign-in after restarting and a later sign-in.

The optional setup argument `/BSMODE=windows` preselects **DAW and Windows**. Without it, upgrades detect an existing Windows helper startup entry. New installations default to **DAW only**. The user can change the selection in the wizard.

See [diagnostics](diagnostics.md) for the optional hardware tests. The installer registers a volatile machine key to prevent the new driver from opening during the same boot. After a Windows restart the key is gone. The Windows option registers a first-run command for the installing account. At sign-in it waits for the cable, disables the standard 16-channel playback endpoint if present, labels the stereo endpoint and replaces its own startup command with the normal helper command. The helper waits for the physical interface if it is disconnected.
