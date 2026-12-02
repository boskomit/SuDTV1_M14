# Fedora Workstation host defaults.
platform_python=python3.13
platform_gpu=auto
platform_emulator_env=(QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}")
platform_package_manager=dnf
platform_packages=(
  gcc gcc-c++ make cmake ninja-build pkgconf-pkg-config git curl unzip xz rsync
  python3.13 ffmpeg ffmpeg-devel nmap-ncat dejavu-sans-fonts
  gstreamer1-devel gstreamer1-plugins-base-devel gstreamer1-rtsp-server-devel
  gstreamer1-plugins-base gstreamer1-plugins-good gstreamer1-plugins-bad-free gstreamer1-plugin-libav
)

platform_package_installed() {
  rpm -q --quiet "$1"
}

platform_install_packages() {
  local -a elevate=()
  [ "$(id -u)" = 0 ] || elevate=(sudo)
  echo "Fedora needs RPM Fusion Free for ffmpeg and ffmpeg-devel. See docs/RUNBOOK.md for setup."
  run "${elevate[@]}" dnf install -y "$@"
}
