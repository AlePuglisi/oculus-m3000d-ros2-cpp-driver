#!/bin/bash
# Build (first time) and run the Oculus sonar driver container on Linux.
#
#   ./run_linux.sh                    open a shell in the container
#   ./run_linux.sh COMMAND [ARGS...]  run a command, e.g. ros2 launch oculus_ros2 oculus_ros2.launch.py
#   ./run_linux.sh --build [...]      rebuild the image first (after a change in the sources)
#   ./run_linux.sh --stop             stop and remove the container

set -euo pipefail
die() { echo "ERROR: $*" >&2; exit 1; }

if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
  sed -n '2,7s/^#[[:space:]]\{0,1\}//p' "$0"
  exit 0
fi

cd "$(dirname "$(readlink -f "$0")")"

command -v docker > /dev/null || die "Docker is not installed: https://docs.docker.com/engine/install/"
docker info > /dev/null 2>&1 || die "cannot reach the Docker daemon (not running, or your user is not in the 'docker' group)."
docker compose version > /dev/null 2>&1 || die "the Docker Compose plugin is missing (package docker-compose-plugin)."

files=(-f docker-compose.yaml)
[ -e /dev/dri ] && files+=(-f docker-compose.gpu.yaml)
compose() { docker compose "${files[@]}" "$@"; }

case "${1:-}" in
  --stop)    compose down; exit 0 ;;
  --build)   shift; compose build ;;
esac

docker image inspect oculus_ros2:jazzy > /dev/null 2>&1 || compose build

# Let the container (local user root) open windows, and undo it on exit
if [ -n "${DISPLAY:-}" ] && command -v xhost > /dev/null; then
  xhost +si:localuser:root > /dev/null && trap 'xhost -si:localuser:root > /dev/null' EXIT
else
  echo "No X display: RViz and rqt will not open, the other nodes work."
fi

mkdir -p data   # otherwise Docker creates it, owned by root
compose up -d

[ $# -eq 0 ] && set -- bash
tty=(); [ -t 0 ] && [ -t 1 ] || tty=(-T)
# exec does not use the image entrypoint: call it, so that ROS is sourced
compose exec "${tty[@]}" oculus_sonar /ros2_entrypoint.sh "$@"

echo "The container is still running. Stop it with: $0 --stop"
