# Android receiver: prerequisites, build, install

Prerequisites (versions actually used, see also `evidence/environment.md`):
- Android SDK with `platforms;android-34`, `build-tools;34.0.0`, NDK `27.1.12297006`, `system-images;android-36;android-tv;x86`
  (`cmdline-tools/latest` installed manually from dl.google.com).
- GStreamer Android SDK 1.24.13 (universal) extracted to `~/Android/gstreamer-sdk` (only the `x86` tree is kept; re-download for other ABIs).
- JDK 21 (baseline says 17), Gradle wrapper 8.9, AGP 8.7.3, Kotlin 2.0.21.
- `rsync`. The GStreamer ndk-build integration cannot handle spaces in paths, so `scripts/build_android.sh`
  mirrors `receiver/` to `~/.m14-build` and builds there.

Build and install: `scripts/build_android.sh install`

Emulator networking: the host servers are reached at `10.0.2.2` (metadata :8080, anchor :8081, RTSP :8556).
RTP/UDP towards the emulator needs a port redirect for the fixed client ports used by the receiver:
`adb emu redir add udp:5000:5000 && adb emu redir add udp:5001:5001` (re-run after each emulator start).

Note on screenshots: TvView renders into a *secure* surface, so `adb screencap` shows black video; the HUD, dialogs
and indicators are captured. Look at the emulator window to see the picture.
