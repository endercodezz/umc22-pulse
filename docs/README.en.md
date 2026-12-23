<h1 align="center">
  <img src="pulse.svg" alt="UMC22 Pulse — ASIO for Windows x64" width="100%">
</h1>

<p align="center">
  <strong><a href="https://github.com/timrogoz5-afk/umc22-pulse/releases/download/v3.5/UMC22-Pulse-3.5-win-x64.zip">Download 3.5 for Windows x64</a></strong> ·
  <a href="../README.md">Русский</a> ·
  <a href="https://github.com/timrogoz5-afk/umc22-pulse/issues/new/choose">Report an issue</a>
</p>

**UMC22 Pulse** is an unofficial ASIO driver for the Behringer UMC22. It gives FL Studio two named mono inputs, a stereo output and five buffer sizes. Its control panel shows the active audio path, estimated latency and buffer errors while you work.

## Install

1. Keep **Behringer USB WDM 2.8.40** installed. Pulse uses the vendor's **BEHRINGER USB AUDIO** driver for direct ASIO. Set it to **48 kHz**.
2. Download and extract the [Windows x64 ZIP](https://github.com/timrogoz5-afk/umc22-pulse/releases/download/v3.5/UMC22-Pulse-3.5-win-x64.zip). The GitHub source archives require a local build.
3. Save your project and close FL Studio. Run `Install.cmd` **as administrator**. It copies an unsigned DLL to `Program Files\UMC22 Pulse` and registers it for all users.
4. In FL Studio x64, go to **F10 → Audio**. Choose **UMC22 Pulse** and **48000 Hz**. Open **Show ASIO panel**, select **256**, enable **MIC/LINE + Instrument** and click **Apply**.

> [!IMPORTANT]
> Pulse supports **48 kHz only**. If direct ASIO fails to start, Pulse tries WASAPI shared. Version 3.5 has hard-coded Windows audio endpoint IDs for the original PC. The fallback can fail on another machine or after moving the interface to a different USB port. The IDs are in `Driver::engine()` in [UMC22Pulse.cpp](../UMC22Pulse.cpp).

## Record in FL Studio

Press **F9**, pick an empty mixer insert and select one mono input under **IN**.

| Physical input | FL Studio channel |
| --- | --- |
| Mic or line source on input 1 | `Vocal 1 - MIC LINE` |
| Instrument on input 2 | `Instrument 2 - INST` |

Arm the insert and choose **Record → Audio, into the playlist as an audio clip**. Check a short take for timing. If you're monitoring through the UMC22's **Direct Monitor** switch, turn off software monitoring for that input to avoid hearing it twice.

The stereo limiter caps playback peaks at **−1 dBFS** with **2 ms** of lookahead. It leaves the recording untouched. Adjust the interface's gain if the input clips.

<p align="center"><img src="panel.png" alt="Pulse control panel with a 256-sample buffer" width="415"></p>

Start at **256** samples for recording. Try **128** for lower latency, **512** for everyday use or **1024–2048** for heavier mixes. The offline panel in `Settings.cmd` shows the duration of a single buffer. Open the panel from the running host for estimated input and output latencies.

## Troubleshooting

- **Inputs missing** — Enable them in the panel, reselect Pulse and check Windows microphone access for desktop apps. Close FL Studio and run `MicCheck.cmd` for a five-second peak check. It saves no audio.
- **Dropouts** — Raise the buffer size. If **Slow blocks** keeps climbing, bypass expensive effects. **Empty** counts output underruns and **Gaps** tracks missing data.
- **Other apps are silent** — Direct ASIO may take exclusive control of the interface. Select another audio device in FL Studio to release it.
- **Uninstall** — Select a different driver, close FL Studio, then run `Uninstall.cmd` as administrator. Your per-user profile is retained.

## Build from source

Install Visual Studio 2022 Build Tools with the MSVC x64 toolchain and Windows SDK. Run `.\build.cmd` in the project root. It builds the DLL, tests panel resets and audio queues, then lists the local DLL's inputs. Installation is a separate step.
