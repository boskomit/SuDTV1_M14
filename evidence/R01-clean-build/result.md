# R01 / NFR-31: clean checkout build (scripts/verify_clean_build.sh, branch impl/m0-m3-core)
Fresh `git clone` into a temporary directory, then only the documented commands: fetch pinned deps, host C++ build + 7 ctest cases (pass), streaming build + test (pass),
Python venv + pytest 7 passed, media generation, asset verification by the streaming process, Android APK (ndk-build + Gradle, JDK 17) built.
The first attempt failed (third_party/ did not exist after cloning); fixed in the script and rerun. Prerequisites that are not installed by the scripts: cmake, g++, python3, ffmpeg,
GStreamer 1.24 dev packages, Android SDK/NDK/cmake, GStreamer Android SDK, rsync (docs/ANDROID.md).
