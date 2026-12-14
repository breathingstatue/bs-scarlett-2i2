# BS Scarlett 2i2

**An independent ASIO driver for the Focusrite Scarlett 2i2 (3rd Gen), built for x64 audio software on Windows 11 on Arm.**

Record two analogue inputs and play through two monitor outputs at 44.1 kHz. The optional Windows helper lets you send music, videos and other desktop audio to the same interface while your DAW is open.

> I made this because I use a Lenovo YOGA with an ARM processor. I couldn’t get my Scarlett 2i2 3rd Gen working well enough with the other options I tried.
>
> So enjoy and peace out.  
> **Breathing Statue**

## Before you install

This project grew out of testing with **Ableton Live 11 x64** on a Windows 11 Arm laptop. The ASIO DLL is x64. Native Arm64 and 32-bit hosts cannot load it directly. Other Scarlett generations, other DAWs and Intel/AMD PCs have not been verified.

Connect your 2i2 and give Windows a moment to set it up. In **Settings → System → Sound**, check that the interface appears under both **Output** and **Input**. The inputs may be labelled **Microphone**.

BS Scarlett automatically detects the interface, including when Windows uses its built-in USB Audio 2.0 support. Leave your existing USB setup in place. If you have several audio interfaces connected, keep just one 2i2 connected while setting up.

The **DAW and Windows** option includes BS Early Start. It starts the audio helper at sign-in, including the first sign-in after installation. Windows can still take a moment to initialise the interface and virtual cable.

**New in 0.5.3** — Windows playback now checks the audio samples before reconnecting after a sound fades. A larger buffer helps cover brief scheduling delays during music. ASIO latency settings are unchanged.

## Install

1. In **Releases**, download `BS-Scarlett-2i2-0.5.3-Setup.exe`. The project installer is unsigned. Check its SHA-256 against `SHA256SUMS.txt`. Save your work and close your DAW.
2. Run Setup with administrator approval. Choose the option that fits your setup.

| Option | What it installs | Choose it when… |
| --- | --- | --- |
| **DAW only** | ASIO driver and settings panel | You only need the driver in your DAW, or already use VB-CABLE for something else. |
| **DAW and Windows** | Everything above, a Windows playback helper, and standard VB-CABLE if missing | You want a separate **BS Scarlett 2i2** device in Windows Sound. |

3. If the **VB-Audio** installer opens, choose **Install Driver** and let it finish. The standard package is included. Setup reuses an existing installation. This option dedicates the stereo **CABLE Input** to BS Scarlett and disables **CABLE In 16ch**. This can change other apps’ routing.
4. Choose **Restart now** or **Restart later**. **Restart Windows before using the driver in either mode.** Signing out is insufficient. Setup leaves running programs alone and replaces locked files during restart.
5. After signing in, give Windows a moment to initialise the audio devices. If you chose **DAW and Windows**, press **Win + Ctrl + V** and select **BS Scarlett 2i2 (VB-Audio Virtual Cable)**. Recheck this selection if Windows changes the default output after you reconnect the interface.

## Set up your DAW

In Live, open **Preferences → Audio**, select **ASIO** as the driver type and **BS Scarlett 2i2** as the audio device. Set the sample rate to **44,100 Hz**.

| Setting | Behaviour |
| --- | --- |
| Channels | 2 in, 2 out, packed 24-bit PCM |
| Buffer size | 128, 256, 512 or 1024 samples. Start at 512. |
| **Play simultaneous audio with Windows** on | Live and Windows share the Scarlett outputs. |
| **Play simultaneous audio with Windows** off | The DAW takes exclusive output access. This is the default. |

Change these settings in **Hardware Setup** between takes. Inputs remain exclusive in both modes. If changes do not take effect immediately, reselect the driver. Stopping the transport may leave the audio engine open. Select **No Device** in Live to release it.

## Windows playback and recovery

BS Early Start uses a scheduled task for the installing user. It runs with normal permissions on battery or AC power. The regular Windows startup entry stays available as a fallback. To use regular startup alone, disable **BS Scarlett 2i2 Early Start** for your account in Task Scheduler. **DAW only** installs no startup task.

The helper forwards the stereo virtual mix to the interface using [WASAPI loopback](https://learn.microsoft.com/en-us/windows/win32/coreaudio/loopback-recording). Protected streams may be unavailable. The helper buffers about 50 ms to accommodate clock drift. Monitor instruments through your DAW or the hardware.

If playback cuts out, the helper checks for stalled clocks, a blocked queue and missing audio packets. It can reopen the route automatically. Windows can still report healthy audio while the analogue outputs are silent.

- If sound stays off, leave the player running. Open **BS Scarlett 2i2 Windows Output** from Start, click **Save report**, then **Reconnect**.
- If sound fails after pauses, try **Keep Scarlett USB active during silence**. It uses more power and may delay sleep.
- If the stereo output is missing, check **Windows Sound → More sound settings → Playback**. Enable **CABLE Input** and disable **CABLE In 16ch**. Open **BS Scarlett 2i2 Windows Output** and enable the output. If automatic naming fails, rename the stereo endpoint to **BS Scarlett 2i2** manually. Windows endpoint naming and visibility use an undocumented policy interface that may change.

Settings and numeric reports are in `%USERPROFILE%\CodexLocal\ScarlettDriver`. The helper does not save audio recordings. See [diagnostics and tests](docs/diagnostics.md) before opening an issue. Include your Windows version, processor architecture, interface generation, DAW, buffer size and steps to reproduce. Review reports before posting them.

## Change mode or uninstall

Rerun the installer to change modes. Choosing **DAW only** on an upgrade removes the previous Windows helper. To return the cable to other applications, switch Windows to another output and choose **Disable output** in the helper. It restores the stereo label and 16-channel visibility when it changed them and can still identify the same endpoints.

Remove BS Scarlett from **Settings → Apps → Installed apps**. VB-CABLE remains installed. Remove it separately only if you no longer need it.

## Build and licence

See [Build from source](docs/build.md) and [third-party notices](THIRD_PARTY.md). BS Scarlett 2i2 is copyright © 2026 Breathing Statue and distributed under the [GNU General Public License, version 3 only](LICENSE), without warranty. Each installer release should include a matching source ZIP with the required Steinberg headers.

- **Steinberg Media Technologies GmbH** provides the ASIO SDK, used under GPLv3. ASIO is a registered trademark of Steinberg Media Technologies GmbH.
- **VB-Audio** provides [VB-CABLE](https://www.vb-cable.com/). It is separately licensed donationware. Contributions are welcome. See the [distribution and professional-use terms](https://vb-audio.com/Services/licensing.htm).
- **Inno Setup** by Jordan Russell and Martijn Laan builds the installer.

This is a community project by Breathing Statue. It has no affiliation with or endorsement from Focusrite, Steinberg, VB-Audio, Ableton or Lenovo.
