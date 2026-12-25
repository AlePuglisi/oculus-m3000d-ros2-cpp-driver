#!/bin/bash
# Build (first time) and run the Oculus C++ application in a container on Linux.
#
#   ./run_linux.sh [gui] [OPTIONS]    Qt interface: image and control panels
#   ./run_linux.sh viewer [OPTIONS]   OpenCV window with a small control window
#   ./run_linux.sh simulator          simulated sonar, to try the programs without hardware
#   ./run_linux.sh shell              shell in the container
#   ./run_linux.sh --build [...]      rebuild the image first (after a change in the sources)
#
# The OPTIONS are those of the programs, for example: ./run_linux.sh gui --standby
# The folder docker/data of the host is /data in the container.

set -euo pipefail
die() { echo "ERROR: $*" >&2; exit 1; }

if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
  sed -n '2,11s/^#[[:space:]]\{0,1\}//p' "$0"
  exit 0
fi

cd "$(dirname "$(readlink -f "$0")")"

command -v docker > /dev/null || die "Docker is not installed: https://docs.docker.com/engine/install/"
docker info > /dev/null 2>&1 || die "cannot reach the Docker daemon (not running, or your user is not in the 'docker' group)."
docker compose version > /dev/null 2>&1 || die "the Docker Compose plugin is missing (package docker-compose-plugin)."

if [ "${1:-}" = "--build" ]; then
  shift
  docker compose build
elif ! docker image inspect oculus_app:latest > /dev/null 2>&1; then
  docker compose build
fi

case "${1:-gui}" in
  gui)       program=oculus_gui ;;
  viewer)    program=oculus_cv_viewer ;;
  simulator) program=oculus_simulator ;;
  shell)     program=bash ;;
  -*)        program=oculus_gui; set -- gui "$@" ;;
  *)         die "unknown command '$1' (see $0 --help)" ;;
esac
[ $# -eq 0 ] || shift

HOST_UID=$(id -u)
HOST_GID=$(id -g)
export HOST_UID HOST_GID
mkdir -p data   # otherwise Docker creates it, owned by root

# The display normally accepts all the programs of your user. If not, allow them until the end.
if [ "$program" != oculus_simulator ]; then
  if [ -z "${DISPLAY:-}" ]; then
    echo "WARNING: no X display (DISPLAY is empty), the windows cannot open." >&2
  elif command -v xhost > /dev/null; then
    allowed=$(xhost 2> /dev/null || true)
    if ! grep -qix "SI:localuser:$(id -un)" <<< "$allowed"; then
      xhost "+si:localuser:$(id -un)" > /dev/null && trap 'xhost "-si:localuser:$(id -un)" > /dev/null' EXIT
    fi
  fi
fi

tty=()
[ -t 0 ] && [ -t 1 ] || tty=(-T)
docker compose run --rm "${tty[@]}" oculus_app "$program" "$@"
