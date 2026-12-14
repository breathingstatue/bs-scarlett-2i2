# BS Scarlett 2i2

**An independent ASIO driver for the Focusrite Scarlett 2i2 (3rd Gen), built for x64 audio software on Windows 11 on Arm.**

Record two analogue inputs and play through two monitor outputs at 44.1 kHz. The optional Windows helper lets you send music, videos and other desktop audio to the same interface while your DAW is open.

> I made this driver because I use a Lenovo YOGA with an ARM processor. The official audio drivers and the other custom drivers I tried didn’t work well enough with my Scarlett 2i2 3rd Gen.
>
> So enjoy and peace out.  
> **Breathing Statue**

## Before you install

This project grew out of testing with **Ableton Live 11 x64** on a Windows 11 Arm laptop. The ASIO DLL is x64. Native Arm64 and 32-bit hosts cannot load it directly. Other Scarlett generations, other DAWs and Intel/AMD PCs have not been verified.

Install the [Focusrite USB Audio driver](https://downloads.focusrite.com/focusrite) separately. Connect your 2i2 and check that its speakers and analogue inputs appear in Windows Sound. BS Scarlett uses those endpoints through WASAPI. It depends on the underlying USB driver even if the vendor’s ASIO option did not work in your DAW.

## Install

1. In **Releases**, download `BS-Scarlett-2i2-0.4.0-Setup.exe`. The project installer is unsigned. Check its SHA-256 against the release checksum file. Save your work and close your DAW.
2. Run Setup with administrator approval. Choose the option that fits your setup.

| Option | What it installs | Choose it when… |
| --- | --- | --- |
| **DAW only** | ASIO driver and settings panel | You only need the driver in your DAW, or already use VB-CABLE for something else. |
| **DAW and Windows** | Everything above, a Windows playback helper, and standard VB-CABLE if missing | You want a separate **BS Scarlett 2i2** device in Windows Sound. |

3. If the **VB-Audio** installer opens, choose **Install Driver** and let it finish. The standard package is included. Setup reuses an existing installation. This option dedicates the stereo **CABLE Input** to BS Scarlett and disables **CABLE In 16ch**. This can change other apps’ routing.
4. Choose **Restart now** or **Restart later**. **Restart Windows before using the driver in either mode.** Signing out is insufficient. Setup leaves running programs alone and replaces locked files during restart.
5. After signing in, give Windows a moment to initialise the audio devices. For desktop playback, press **Win + Ctrl + V** and select **BS Scarlett 2i2 (VB-Audio Virtual Cable)**. You can still select the physical Focusrite speakers separately.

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

The helper starts at sign-in for the installing user. It forwards the stereo virtual mix to the Focusrite using [WASAPI loopback](https://learn.microsoft.com/en-us/windows/win32/coreaudio/loopback-recording). Protected streams may be unavailable. The helper buffers about 30 ms to accommodate clock drift. Monitor instruments through your DAW or the hardware.

If playback cuts out, the helper checks for stalled clocks, a blocked queue and missing audio packets. It can reopen the route automatically. Windows can still report healthy audio while the analogue outputs are silent.

- If sound stays off, leave the player running. Open **BS Scarlett 2i2 Windows Output** from Start, click **Save report**, then **Reconnect**.
- If sound fails after pauses, try **Keep Scarlett active between sounds**. It uses more power and may delay sleep.
- If the stereo output is missing, check **Windows Sound → More sound settings → Playback**. Enable **CABLE Input** and disable **CABLE In 16ch**. Open **BS Scarlett 2i2 Windows Output** and enable the output. If automatic naming fails, rename the stereo endpoint to **BS Scarlett 2i2** manually. Windows endpoint naming and visibility use an undocumented policy interface that may change.

Settings and numeric reports are in `%USERPROFILE%\CodexLocal\ScarlettDriver`. The helper does not save audio recordings. See [diagnostics and tests](docs/diagnostics.md) before opening an issue. Include your Windows version, processor architecture, interface generation, DAW, buffer size and steps to reproduce. Review reports before posting them.

## Change mode or uninstall

Rerun the installer to change modes. Choosing **DAW only** on an upgrade removes the previous Windows helper. To return the cable to other applications, switch Windows to another output and choose **Disable output** in the helper. It restores the stereo label and 16-channel visibility when it changed them and can still identify the same endpoints.

Remove BS Scarlett from **Settings → Apps → Installed apps**. VB-CABLE and Focusrite USB Audio remain installed. Remove them separately only if you no longer need them.

## Build and licence

See [Build from source](docs/build.md) and [third-party notices](THIRD_PARTY.md). BS Scarlett 2i2 is copyright © 2026 Breathing Statue and distributed under the [GNU General Public License, version 3 only](LICENSE), without warranty. Each installer release should include a matching source ZIP with the required Steinberg headers.

- **Steinberg Media Technologies GmbH** provides the ASIO SDK, used under GPLv3. ASIO is a registered trademark of Steinberg Media Technologies GmbH.
- **VB-Audio** provides [VB-CABLE](https://www.vb-cable.com/). It is separately licensed donationware. Contributions are welcome. See the [distribution and professional-use terms](https://vb-audio.com/Services/licensing.htm).
- **Focusrite** provides the required USB driver separately. The installer uses **Inno Setup** by Jordan Russell and Martijn Laan.

This is a community project by Breathing Statue. It has no affiliation with or endorsement from Focusrite, Steinberg, VB-Audio, Ableton or Lenovo.
