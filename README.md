# BS Scarlett 2i2

**An independent ASIO driver for the Focusrite Scarlett 2i2 (3rd Gen), built for x64 audio software on Windows 11 on Arm.**

Record two analogue inputs and play through two monitor outputs at 44.1 kHz with 24-bit PCM. The optional Windows helper lets you send music, videos and other desktop audio to the same interface while your DAW is open.

> I made this because I use a Lenovo YOGA with an ARM processor. I couldn’t get my Scarlett 2i2 3rd Gen working well enough with the other options I tried.
>
> So enjoy and peace out.  
> **Breathing Statue**

## Before you install

This project grew out of testing with **Ableton Live 11 x64** on a Windows 11 Arm laptop. The ASIO DLL is x64. Native Arm64 and 32-bit hosts cannot load it directly. Other Scarlett generations, other DAWs and Intel/AMD PCs have not been verified.

Connect your 2i2 and give Windows a moment to set it up. In **Settings → System → Sound**, check that the interface appears under both **Output** and **Input**. The inputs may be labelled **Microphone**.

BS Scarlett automatically detects the interface, including when Windows uses its built-in USB Audio 2.0 support. Leave your existing USB setup in place. If you have several audio interfaces connected, keep just one 2i2 connected while setting up.

The **DAW and Windows** option includes BS Early Start. It starts the audio helper at sign-in, including the first sign-in after installation. Windows can still take a moment to initialise the interface and virtual cable.

**New in 0.5.7** — The redesigned settings panels put the three presets and all four buffer sizes side by side. Windows Output now focuses on the helper and USB power saving. The helper reconnects automatically. Upgrading preserves your ASIO settings.

## Install

1. In **Releases**, download `BS-Scarlett-2i2-0.5.7-Setup.exe`. The project installer is unsigned. Check its SHA-256 against `SHA256SUMS.txt`. Save your work and close your DAW.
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

Open **Hardware Setup** in Live or **BS Scarlett 2i2 Settings** from Start. Choose a preset or select **128**, **256**, **512** or **1024** samples. A fresh install starts at 512 samples with extra buffering and Windows sharing off.

Each preset turns off sharing. You can change any setting before clicking **OK**. The highlighted preset clears when your settings no longer match it. **Cancel** discards your ASIO edits.

| Preset | ASIO block | Extra buffering | When to use it |
| --- | ---: | --- | --- |
| **Record Optimum** | 512 samples | On | Hear the input through the Scarlett's Direct Monitor. Set the armed audio track's Monitor switch to Off to avoid a delayed echo. |
| **Software Synth Optimum** | 256 samples | Off | Play virtual instruments or monitor through DAW effects. Try 512 if a heavy project crackles. |
| **Mix & Mastering Optimum** | 1,024 samples | On | Give plug-ins more time per block. Expect a delay when starting playback or adjusting controls. |

**Extra buffering** queues about 186 ms of DAW output and increases input storage. This can help if the DAW is late processing a block. It cannot restore samples already lost at the USB input. The separate Windows helper still targets 22 ms. Before a critical session, make a short test take and check its timing against a click. See [recording checks](docs/diagnostics.md#recording-checks).

Change settings between takes. Applying them in Live can briefly interrupt playback. If you used the standalone panel, reopen the driver in Live to pick up all changes.

## Hear Windows audio alongside your DAW

With **DAW and Windows** installed, select **BS Scarlett 2i2 (VB-Audio Virtual Cable)** in **Windows Sound**. Leave music and other apps on the default output. Adjust **System Sounds** separately in the Windows volume mixer.

| What you want | What to change |
| --- | --- |
| Hear music and notifications while Live uses the Scarlett | In **Hardware Setup**, turn on **Play Windows sounds alongside the DAW** after choosing a preset. The two analogue inputs stay exclusive to the DAW. |
| Keep Windows quiet during a take | Turn that switch off. The DAW takes exclusive output access. The helper stays enabled and resumes when the DAW releases the Scarlett. Stopping the transport may leave the audio engine open. Select **No Device** in Live to release it. |
| Stop routing Windows through the virtual cable altogether | Choose another output in **Windows Sound**, then select **Disable helper** in **Windows Output**. This stops the helper, removes its automatic startup and releases the cable. Your DAW sharing preference stays saved. |

Open **Windows Output** from the settings panel or **BS Scarlett 2i2 Windows Output** from Start. Changes in this window take effect immediately. To restore routing, choose **Enable helper** and select the stereo device in Windows Sound again.

## Windows playback and recovery

BS Early Start uses a scheduled task for the installing user. It runs with normal permissions on battery or AC power. The regular Windows startup entry stays available as a fallback. To use regular startup alone, disable **BS Scarlett 2i2 Early Start** for your account in Task Scheduler. **DAW only** installs no startup task.

The helper forwards the stereo virtual mix to the interface using [WASAPI loopback](https://learn.microsoft.com/en-us/windows/win32/coreaudio/loopback-recording). Protected streams may be unavailable. The helper buffers about 22 ms to accommodate clock drift. Monitor instruments through your DAW or the hardware.

If playback cuts out, the helper checks for stalled clocks, a blocked queue and missing audio packets. It can reopen the route automatically. Windows can still report healthy audio while the analogue outputs are silent.

- If sound stays off, check that the Scarlett is connected and selected through the stereo virtual device. Check app volume and output overrides in the Windows volume mixer. Release the Scarlett in your DAW if it has exclusive access.
- If sound fails after pauses, try **Keep Scarlett USB active during silence** in **Windows Output**. It sends silence to help prevent USB power saving. It can increase power use and delay sleep. Changing it briefly restarts playback.
- If the stereo output is missing, open **Windows Sound → More sound settings → Playback**. Enable **CABLE Input** and disable **CABLE In 16ch**. If **Windows Output** offers **Enable helper**, choose it. If automatic naming fails, rename the stereo endpoint to **BS Scarlett 2i2** manually.

## Change mode or uninstall

Rerun the installer to change modes. Choosing **DAW only** on an upgrade removes the previous Windows helper. To return the cable to other applications, select another Windows output and choose **Disable helper**. The helper restores the stereo label and 16-channel visibility where it can identify the devices it changed.

Remove BS Scarlett from **Settings → Apps → Installed apps**. VB-CABLE remains installed. Remove it separately only if you no longer need it.

## Build and licence

See [Build from source](docs/build.md) and [third-party notices](THIRD_PARTY.md). BS Scarlett 2i2 is copyright © 2026 Breathing Statue and distributed under the [GNU General Public License, version 3 only](LICENSE), without warranty. Each installer release should include a matching source ZIP with the required Steinberg headers.

- **Steinberg Media Technologies GmbH** provides the ASIO SDK, used under GPLv3. ASIO is a registered trademark of Steinberg Media Technologies GmbH.
- **VB-Audio** provides [VB-CABLE](https://www.vb-cable.com/). It is separately licensed donationware. Contributions are welcome. See the [distribution and professional-use terms](https://vb-audio.com/Services/licensing.htm).
- **Inno Setup** by Jordan Russell and Martijn Laan builds the installer.

This is a community project by Breathing Statue. It has no affiliation with or endorsement from Focusrite, Steinberg, VB-Audio, Ableton or Lenovo.
