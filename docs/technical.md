<p align="center">🌐 &nbsp; English &nbsp; · &nbsp; <a href="technical.ru.md"><strong>Переключить на русский →</strong></a></p>

# How UMC22 Pulse 4.0 works

[Overview](../README.md) · [Changelog](../CHANGELOG.md)

Pulse exposes two outputs to the ASIO host and two inputs when capture is enabled. The host uses 32-bit floating-point samples. The sample rate is fixed at 48,000 Hz. Pulse performs no resampling.

## Connecting to the interface

**BEHRINGER ASIO.** At startup, Pulse tries to open the manufacturer's driver for any of the five buffer sizes. The driver must run at 48 kHz, deliver 32-bit integer samples and use a packet size of at most `max(256, N)`, where `N` is the selected Pulse block size. Pulse allows 250 ms for warm-up after the first packet.

The manufacturer's driver callback only transfers samples. The Pulse thread assembles an input block and calls the host. For `N ≥ 512`, Pulse allows two block periods to process the mix. At 1024 samples, that works out to about 42.7 ms. For recording with software monitoring, start with 128 or 256 samples.

<a id="wasapi"></a>

### WASAPI shared

If direct ASIO fails to start, Pulse tries to open Windows audio devices in shared mode. The mix format must be stereo, 48 kHz, 32-bit floating point. Both queues have extra capacity at buffer sizes of 512 samples and above.

The [WASAPI module](../src/wasapi.rs) checks active output and input devices separately. It only requires an input if the host requests capture. Pulse looks for device names containing `UMC22`, `BEHRINGER USB WDM AUDIO` or `BEHRINGER USB AUDIO`, ignoring case. Startup fails unless exactly one device matches in each required direction. To check the names, run this command in PowerShell.

```powershell
Get-PnpDevice -Class AudioEndpoint -PresentOnly |
    Select-Object FriendlyName, InstanceId |
    Format-List
```

If you have several similar interfaces, leave only the one you want connected. A device name alone cannot identify the exact model reliably. You can now change USB ports without rebuilding Pulse.

To switch back to direct ASIO, release the interface in other applications and reselect Pulse in the host.

<a id="counters"></a>

## Reading the control panel

The panel refreshes four times per second while the driver is running. The counters reset each time the stream starts.

| Field | Meaning | What to check |
| --- | --- | --- |
| **In / Out** | Input and output latency reported to the host | Check the timing of a short take against your project. |
| **Empty** | The queue had too little data for the next output packet | Check the buffer size and plugin load. |
| **Gaps** | Data loss or a break in the input stream | Check the queue status in `MicCheck.cmd`. |
| **Slow blocks** | Processing a block took longer than one period | Check individual effects and instruments in the project. |
| **I/O errors** | An error occurred while starting or running the audio stream | Check USB connectivity, device access and the 48 kHz setting. |

The 3.5 test notes document four runs of `Check.exe small-inputs` with 48-sample Behringer packets. At a buffer size of 128 samples, the driver reported 224 samples of input latency and 617 samples of output latency. At 256, it reported 352 and 681 samples, respectively. All four runs completed without dropouts or errors. These estimates apply to one configuration. The tests did not measure actual round-trip latency through an analog loopback.

## Building

Install stable Rust with the `x86_64-pc-windows-msvc` target, Visual Studio Build Tools with MSVC x64 and the Windows SDK. Cargo builds the project and the Windows SDK compiles the panel resources. The first build requires access to crates.io.

```powershell
cargo fmt --check
.\build.cmd
```

To build a previous version in a separate directory, run `git worktree add --detach ..\umc22-pulse-3.5 v3.5` and then run `build.cmd` in that directory. To install it, close FL Studio and run the corresponding `Install.cmd` as administrator.

## Diagnostics

Run these checks from the extracted package or build directory. Before running tests that use the interface, close FL Studio and any other applications using it.

| Command | What it checks | Interface access |
| --- | --- | --- |
| `.\ResetTest.exe` | Apply, cancel, buffer size and input changes in a test host with a separate profile | None |
| `.\QueueTest.exe` | Input and output samples for 20 combinations of block and packet sizes | None |
| `.\MicTest.exe local list` | Channels exposed by the DLL in the current directory. Enable inputs first. | None |
| `.\Test.cmd` | Silent playback at all five buffer sizes | Output |
| `.\MicCheck.cmd` | Peak levels over five seconds using the local DLL | Input and output |
| `.\MicTest.exe installed` | The same peak levels using the DLL in `C:\Program Files\UMC22 Pulse` | Input and output |
| `.\Check.exe small-inputs` | Two four-second runs each at 128 and 256 samples, with a simulated load of 30% of one period | Input and output |

`QueueTest.exe` simulates processing time without accessing the audio interface. For blocks of 512 samples or more, every eighth call takes 175% of a period in the simulation. The rest take 75%. The test compares every sample with a reference value. The microphone utilities neither save nor play back captured audio.

## Source files

- [lib.rs](../src/lib.rs) and [asio.rs](../src/asio.rs) define the ASIO interface, COM factory and session management.
- [engine.rs](../src/engine.rs) manages the stream, double buffering and the limiter with 96 samples of lookahead.
- [native.rs](../src/native.rs) handles direct ASIO and USB queues. [wasapi.rs](../src/wasapi.rs) handles the fallback mode.
- [panel.rs](../src/panel.rs), [panel.h](../panel.h) and [panel.rc](../panel.rc) define the panel's behavior and appearance.
- The [utilities](../src/bin), [queue model](../src/queue.rs) and [ASIO simulator](../src/mock.rs) test the DLL and engine.

Pulse stores the profile under `HKCU\Software\UMC22 Pulse` as a DWORD named `Profile`. The lowest three bits encode an index from 0 to 4. The buffer size is `128 << index`. Bit `0x8` enables both inputs. The default value of 10 selects 512 samples and enables both inputs.
