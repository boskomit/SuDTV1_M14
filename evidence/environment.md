# Environment fingerprint (actual)
- Host: Ubuntu 24.04.4 LTS, 16 cores, 30 GB RAM; g++ 13.3, CMake 3.28.3, Python 3.12, ffmpeg/ffprobe (apt),
  GStreamer 1.24.2 (apt) incl. gst-rtsp-server, libav 60.x; FastAPI 0.115.6 / uvicorn 0.34.0 (servers/metadata/requirements.txt).
- Android: SDK platform 34, build-tools 34.0.0, NDK 27.1.12297006, AGP 8.7.3, Gradle 8.9, Kotlin 2.0.21, JDK 21.
- GStreamer Android SDK 1.24.13 universal (x86 used). Plugins: coreelements app audioconvert audioresample videoconvertscale
  typefindfunctions volume rtsp rtp rtpmanager udp playback mpegtsdemux videoparsersbad audioparsers androidmedia opengl opensles autodetect libav.
- Emulator: Television_1080p, system-images android-36 android-tv x86, fingerprint google/sdk_google_atv_x86/emulator_x86_arm:16/BT2A.260319.001/15058170:user/dev-keys,
  KVM acceleration, swiftshader GL, audio disabled (-no-audio).
- Decoders: libav software decoders (MediaCodec path demoted; not verified on this image).
- JDK 17.0.21.1 Temurin (build_android.sh); libcurl 8.10.1, SQLite 3.46.1, nlohmann/json 3.11.3 (scripts/fetch_deps.sh).
- Android native deps: libcurl static (cmake + NDK toolchain, x86), SQLite amalgamation compiled in, GStreamer 1.24.13 static plugins.
