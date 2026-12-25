@echo off
REM Run the Oculus ROS 2 container with Docker Desktop on Windows (bag replay, see README.md).
REM   run_windows.bat            open a shell in the container
REM   run_windows.bat --build    rebuild the image first
setlocal
cd /d "%~dp0"

docker info >nul 2>&1
if errorlevel 1 (
    echo ERROR: Docker is not running. Start Docker Desktop and try again.
    exit /b 1
)

REM X server on Windows (VcXsrv: display 0, "Disable access control" checked)
if "%DISPLAY%"=="" set DISPLAY=host.docker.internal:0.0
echo RViz and rqt need an X server such as VcXsrv. DISPLAY=%DISPLAY%

if not exist data mkdir data

if "%~1"=="--build" (
    docker compose build || exit /b 1
) else (
    docker image inspect oculus_ros2:jazzy >nul 2>&1 || docker compose build || exit /b 1
)

docker compose up -d || exit /b 1
docker compose exec oculus_sonar /ros2_entrypoint.sh bash

echo The container is still running. Stop it with: docker compose down
endlocal
