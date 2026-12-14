# Playback and diagnostics

## If sound starts late after sign-in

With **DAW and Windows**, check `%USERPROFILE%\CodexLocal\ScarlettDriver\early-start.txt` after signing in. The latest run shows the local time the task started, whether it launched first-run setup or normal playback, and when it observed the stereo route connect. A connected route means the helper opened the virtual cable and found the physical output. It does not confirm audible sound at the speakers.

The launcher checks for a connection for up to 45 seconds after starting the helper. The helper works independently during that time and can keep retrying afterwards. If the report says the helper was already running, another startup entry got there first.

In Task Scheduler Library, look for **BS Scarlett 2i2 Early Start** followed by your Windows user SID. Disabling just the task leaves ordinary startup available. The launcher respects the audio startup switch in Windows. To remove the task and stop the helper, choose **Disable helper** in BS Scarlett 2i2 Windows Output. Enabling output again registers the task. If task creation is unavailable, the regular startup entry still works.

## Windows playback timing

The helper targets 22 ms of queued audio before the next packet arrives. This is 1,056 frames at 48 kHz or 970 frames at 44.1 kHz. The Windows render buffer has 100 ms of capacity to accept bursts. The actual queue can vary with packet timing, and the cable, Windows mixer and USB device add their own delay. The ASIO buffer is independent.

## Notifications during music

Open **Windows Sound** and select **BS Scarlett 2i2 (VB-Audio Virtual Cable)**. Leave the music player on the default output and check the separate **System Sounds** volume in the volume mixer. Apps with an explicit output choice can bypass the default. The helper's `--status` command lists the system and media defaults.

## If Windows playback goes silent

During playback the helper checks the queue, the Windows stream position and, where available, the [hardware frame counter](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nf-audioclient-iaudioclock2-getdeviceposition). A queue that won't accept audio or a counter that stops advancing for about 0.8 seconds triggers a reconnect. The hardware check starts after the counter has shown movement. The helper also watches for missing loopback packets while the virtual meter shows repeated rises. If a previously active Scarlett meter falls to zero for two seconds, the helper checks for continuing signal in both the virtual meter and the audio packets. A fading meter over silent samples no longer triggers a reconnect. Before reconnecting for a meter mismatch, it checks both endpoint volumes and the helper's mixer volume.

On recovery the helper releases both streams and waits 650 ms before trying again. Repeated failures slow retries to 1.5 seconds. The default device stays unchanged. If Windows continues to report progress and signal all the way to the USB driver, the helper cannot tell whether sound reaches the analogue outputs.

Open **BS Scarlett 2i2 Windows Output** from Start.

- Check the stereo output selection and the app’s volume and output in Windows Sound. If the DAW is holding exclusive access, release it or enable sharing in Hardware Setup.
- If sound fails after a pause, try **Keep Scarlett USB active during silence**. Normally the helper releases the Scarlett after a second without audio. With this option on, the first sound opens a shared stream that stays open and plays silence during pauses, even if you later switch Windows outputs. It still yields to exclusive BS ASIO. This option is off by default because it can increase power use and delay sleep. Changing it briefly reopens the route.

For a live comparison without opening another audio stream, pipe `ScarlettWindows.exe --levels` to `Out-String` in PowerShell. It displays the selected output, mute and volume states, session process IDs and two seconds of meter values.

## Use in Live

1. Select **Preferences → Audio → Driver Type → ASIO**, then choose **BS Scarlett 2i2** under **Audio Device**. Use **44,100 Hz**.
2. Open **Hardware Setup** and choose a [preset](../README.md#set-up-your-daw) or set **128**, **256**, **512** or **1024** samples manually. A fresh installation starts at **512** with extra buffering off. An upgrade keeps the previous buffer setting. Manual changes clear the preset selection if the combination no longer matches.
3. Turn on **Play Windows sounds alongside the DAW** to hear both Live and Windows through the Scarlett. Turn it off for exclusive ASIO playback. The helper then releases the Scarlett and discards Windows playback during the exclusive session. Windows playback resumes automatically when Live releases its audio engine. Stopping the transport may leave the audio engine open. The option only affects audio sent to the Scarlett. Recording keeps exclusive access to the analogue inputs in both modes.
4. Click **OK** between takes. The driver asks Live to reopen its audio engine. If the host leaves the previous settings active, reselect the driver in Audio preferences. Changes saved from the standalone **BS Scarlett 2i2 Settings** shortcut apply at the next stream start for sharing and the next driver open for block size and extra buffering.

Sharing is off by default. Upgrades preserve the earlier **Share outputs with Windows** setting. You can also use the physical speakers directly for Windows without the helper. When using exclusive mode, ensure Windows allows exclusive control of the physical Scarlett speakers and close other applications using them directly.

## USB audio detection

BS Scarlett checks active Windows audio devices each time it opens a stream. It accepts the existing adapter and the Windows USB Audio 2.0 interface for the 3rd Gen 2i2 (USB VID 1235, PID 8210, interface 00). Setup leaves the USB binding unchanged. Multiple matching outputs or inputs can prevent selection. Disconnect extra interfaces and reopen the DAW if this happens.

The DAW always uses packed 24-bit samples. In exclusive mode the hardware may require 24 valid bits in a 32-bit slot. The session report shows the render and capture client widths in bits. A value of zero means that stream was not opened. Shared playback can use Windows format conversion.

Windows can briefly invalidate newly created audio devices. If you just connected the interface, wait for both inputs and outputs to appear and stabilise before opening your DAW. If the DAW reports an unavailable device, reselect BS Scarlett once Windows finishes setup.

The output endpoint supplies the pacing clock even when only inputs are selected. Recording additionally opens the capture endpoint. If Windows reports an endpoint is busy, release it in the other application and reopen the driver.

## How playback works

The worker uses a high-resolution timer and the Windows Pro Audio scheduling class. Each wake checks the actual render queue depth. The driver normally targets three blocks and submits the previous ASIO output half before invoking Live to fill the next one. Shared playback also accounts for the Windows audio engine period. The driver collects capture packets in a bounded FIFO to accommodate differences between USB packets and ASIO blocks. It primes capture before starting playback.

With **Extra buffering** on, the driver requests storage for 16,384 frames on each open endpoint. It queues 8,192 output frames (about 186 ms at 44.1 kHz) and reports the longer output latency to the host. Input collection starts at the usual block cadence. The larger input buffer lets Windows keep samples during a late host callback. Catch-up callbacks drain input between blocks. Software monitoring, transport and instrument response are delayed. Use the interface's Direct Monitor for live inputs.

The input and output latencies reported to Live are estimates. Measuring physical round-trip latency requires an analogue loopback. The stream clock uses a sample-frame counter and performance-counter timestamps at host callbacks.

## Diagnostics

`TestUsb.exe` checks device matching and stereo PCM conversion without hardware. To test a release build before installing, start its Windows helper with `--run` while the installed helper is stopped. Run `TestRouting.exe --local <helper-process-id>` beside the new DLL to test that copy with the running helper.

Run `TestRecovery.exe` from the Release build directory to simulate clock and queue stalls, missing packets, normal pauses and resumption. Add `--hardware` to exercise separate shared Scarlett streams with zero-valued samples. The test delays two batches of packets by 15 ms and checks for empty queues and dropped frames. It then keeps a stream active through a pause and stops its own client to simulate a stall. It then substitutes a frozen device counter in the test process while the real Windows mixer advances. It checks that the helper's recovery loop detects the stall, saves the history under `verification`, reopens playback exactly once and observes both clocks moving. This test requires a working device counter. It does not change the default output or stop the installed helper.

For a silent hardware check of the playback handoff, close Live, disable the helper and run `%USERPROFILE%\CodexLocal\ScarlettDriver\public\build\Release\TestRouting.exe` after building. This checks simultaneous playback of the local ASIO DLL and a 48 kHz Windows stream, exclusive takeover, rejection of a second shared stream and recovery. It uses disposable settings under `verification` and substitutes silent packets for the virtual device.

With the helper running and Live closed, run `TestRouting.exe <helper-process-id>` from the build directory to exercise the installed ASIO DLL, virtual output and actual helper. Use the process ID of `ScarlettWindows.exe --run` or `ScarlettWindows.exe --resume`. This test sends silent packets through VB-CABLE and checks the helper's Windows audio session on the Focusrite during both modes and after ASIO stops.

The build's `ScarlettWindows.exe --status` reports the connection state and endpoints on redirected standard output. `ScarlettWindows.exe --enable-installed` assigns the stereo cable and enables the installed helper at sign-in, just like confirming **Enable helper** in the panel. It leaves the Windows default unchanged.

To check the full route, enable the helper, select the virtual output, and play a Windows audio file. Confirm audio at the Scarlett with Live closed. Open Live using the BS ASIO driver and enable simultaneous playback. Confirm both sources are audible. Turn sharing off, check that only Live is audible. Select **No Device** in Live and confirm Windows playback returns.

After each stop or stream failure, the driver writes the latest session for that host process to `%USERPROFILE%\CodexLocal\ScarlettDriver\session-<process-id>.txt`. The counters include occasions when the worker observed an empty render queue, callbacks that took longer than a block, capture discontinuities, and input frames padded or dropped. A zero empty-queue count only covers the points at which the worker sampled the Windows endpoint. Downstream USB or analogue glitches can escape these counters.

## Recording checks

Before a critical take, pause large backups if practical. Choose **Record Optimum** for hardware monitoring. Confirm that the input meters move and that the recorded part lines up with a click. If a take is irreplaceable, an independent recorder provides a second copy.

To check the driver separately, release the Scarlett in Live. Run this PowerShell command from the installation directory. It uses your saved mode, opens both inputs exclusively, discards incoming samples and sends silence for 35 seconds. In exclusive mode Windows sound pauses during the test. The test spends about 45% of each block interval in the simulated host callback.

```powershell
.\ScarlettSettings.exe --test 35 45
```

For a stress test, run `.\ScarlettSettings.exe --stress-local 15 45` beside the DLL with extra buffering enabled. It deliberately adds two 30 ms and two 118 ms callback delays. Actual delays can be longer. It uses the adjacent DLL and never saves audio. Slow callback counts are expected during this test.

The test prints the report path and fails on callback sequence errors, an empty output queue, or failed or incomplete capture checks. **Capture checks = PASS** requires input data, continuous reported capture positions, no discontinuity flags after startup, no padding, no dropped frames and no stream errors. An invalid timestamp can make the check incomplete. These are digital checks. They cannot establish analogue sound quality, the timing of the final DAW recording, or the absence of problems during a future take. The Windows helper's loopback counters describe desktop audio only.
