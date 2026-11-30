# Sourced by the install and demo entry points from the repository root.
select_platform() {
  local requested="${1:-}"
  local ID=unknown platform
  . /etc/os-release
  case "$ID" in
    ubuntu|debian) platform=ubuntu;;
    fedora) platform=fedora;;
    *) echo "Unsupported distribution ($ID). See docs/RUNBOOK.md." >&2; return 1;;
  esac
  if [ -n "$requested" ] && [ "$requested" != "$platform" ]; then
    echo "The --$requested option cannot run on $ID. Use --$platform on this host." >&2
    return 1
  fi
  . "scripts/platform/$platform.sh"
}
