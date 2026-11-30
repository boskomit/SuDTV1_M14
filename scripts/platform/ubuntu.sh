# Ubuntu and Debian host defaults.
platform_python=python3
platform_gpu=swiftshader_indirect
platform_emulator_env=()
platform_package_manager=apt-get
platform_packages=(
  build-essential cmake ninja-build pkg-config git curl unzip xz-utils rsync
  python3 python3-venv python3-pip ffmpeg netcat-openbsd fonts-dejavu-core
  libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libgstrtspserver-1.0-dev
  gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad
  gstreamer1.0-plugins-ugly gstreamer1.0-libav gstreamer1.0-rtsp
  libavformat-dev libavcodec-dev libavutil-dev libswscale-dev
)

platform_package_installed() {
  dpkg-query -W -f='${db:Status-Status}\n' "$1" 2>/dev/null | grep -qx installed
}

platform_install_packages() {
  local -a elevate=()
  [ "$(id -u)" = 0 ] || elevate=(sudo)
  run "${elevate[@]}" apt-get update
  run "${elevate[@]}" apt-get install -y "$@"
}
