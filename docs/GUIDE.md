# M14 IPTV guide

M14 is an Android TV receiver for two simulated live channels. You can change channels, see what is airing, rewind in 30-second steps, switch between High and Low quality, and return to live playback.

## Install and start

Run the commands from the repository root as your regular user. The host installer prompts before installing missing packages. The Android setup downloads the SDK, emulator image, and GStreamer SDK, then builds the APK. Allow approximately 15 GB for Android setup and check that the Linux host has working KVM acceleration. The supplied TV image runs on an x86-64 host. [Android setup](ANDROID.md)

On **Ubuntu 24.04**:

```bash
scripts/install.sh --ubuntu all
scripts/run_demo.sh --ubuntu
```

On **Fedora 45**, first enable RPM Fusion Free and install the full FFmpeg build with `libx264` if you currently have `ffmpeg-free`. The installer uses DNF and Python 3.13 on Fedora. [Fedora package setup](RUNBOOK.md#fedora-45-workstation)

```bash
scripts/install.sh --fedora all
scripts/run_demo.sh --fedora
```

Use `host` or `android` in place of `all` to install only that part. The launcher starts both servers, boots or reuses the `Television_1080p` emulator, installs the APK, adds the UDP redirects, and opens the app. Focus its window to use the keyboard. Add `--no-emulator` to start just the servers. For app changes, use `scripts/build_android.sh` to rebuild the APK.

### Use your own videos

Put the source clips in one directory. The importer prepares an indexed MPEG-TS copy in both qualities for each clip. It distributes the files across the channels in alphabetical order unless you supply a `lineup.json`. Imported and default demo media are free of test markings. [Custom lineup format](UPUTSTVO.md#3a-sopstveni-videi-uvoz-iz-foldera)

```bash
scripts/use_my_videos.sh "/path/to/videos"
M14_MEDIA=media-user scripts/run_demo.sh --fedora
```

Use `--ubuntu` on Ubuntu. Stop the previous launch before switching media. The next launch creates a new broadcast timeline. Wait about 40 seconds after the servers start for the first full 30-second rewind.

### Stop the demo

Press **Ctrl+C** in the terminal that started the demo to stop both servers. Close the emulator window separately. If the servers were started from another terminal, find the launcher with `pgrep -af '^bash scripts/run_demo.sh( |$)'` and send `kill` to its PID.

## Keyboard controls

| Key | Action |
|---|---|
| Up / Down | Change channel while watching |
| Digits, then Enter | Tune directly by channel number |
| L | Open the channel list. Use Up / Down and Enter to tune |
| G | Open the live guide. Each channel with a programme airing now appears once |
| I | Show the current channel and programme, LIVE or rewind delay, and active quality |
| Backspace | Open rewind at 30 seconds. Left or Backspace adds 30 seconds, Right removes a step, and Enter confirms |
| Q | Choose High or Low with Up / Down, then Enter |
| Space | Go Live while watching |
| Left / Right, M | Adjust volume or toggle mute. The audio status appears briefly |
| Escape | Close the open menu |

## How the system works

- **Media preparation** uses FFmpeg to create aligned H.264/AAC MPEG-TS variants and record keyframe indexes. Both qualities use the same programme timeline. Pass `--test-markers` to `media-tools/prepare_media.py` only when you need the visible timecode and barcode for verification.
- **The streaming server** is a C++ process. It uses the shared broadcast epoch and the repeating playlist to resolve live and historical positions. It opens a new RTSP session for a channel change, rewind, quality switch, or Go Live. It seeks to an indexed keyframe, remuxes the streams, and delivers MPEG-TS over RTP/UDP. A quality switch stays live in Live mode and preserves the historical position in Rewind mode.
- **The metadata server** is a separate FastAPI process. It serves the channel catalogue and programme schedules. It also exposes the streaming server’s clock and read-only time anchors, which identify where the delivered video starts on the broadcast timeline.
- **The receiver** uses Android’s TV Input Framework and TV Provider for tuning, presentation, and catalogue projection. The native C++ core manages playback and metadata. Its GStreamer pipeline handles decoding, and the project’s C++ parser reads PAT and PMT from the received transport stream. The app uses presentation and timestamp data to confirm playback and compute the delay.

| Host port | Purpose |
|---|---|
| TCP 8080 | Metadata REST API |
| TCP 8556 | RTSP playback control |
| TCP 8081 | Streaming clock and anchor endpoint, loopback only |
| UDP 5000–5001 | RTP and RTCP redirects into the emulator |

The emulator reaches the host using `10.0.2.2`. The host itself can check the head-end at `http://127.0.0.1:8080/v1/clock` or `/v1/services`.

## Troubleshooting and checks

- **Server already listening on port 8080**. Stop the previous demo before launching another one.
- **Long startup with imported videos**. The streaming server verifies the prepared files and indexes at startup. Check `run/headend.log` for progress or a reported failure.
- **Emulator boot or keyboard issue**. Check `run/emulator.log`. If Escape is intercepted by a previously running emulator, close that emulator and let the launcher start it with keyboard forwarding. [Android setup](ANDROID.md)

The host installer runs the native receiver, streaming, and metadata tests. See the [runbook](RUNBOOK.md) for manual startup and the [verification status](../evidence/STATUS.md) for recorded results and limitations.
