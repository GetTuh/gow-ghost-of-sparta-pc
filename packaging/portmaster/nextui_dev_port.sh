#!/bin/bash
# Ghost of Sparta, development build (the PSP recompilation on PortableKit).
# Starts the test install in /mnt/SDCARD/sparta-dev/sparta; its log goes to
# /mnt/SDCARD/sparta-dev/port.log. In the game, MENU opens the port's menu
# (settings, quit).
GAMEDIR="/mnt/SDCARD/sparta-dev/sparta"
cd "$GAMEDIR" || exit 1
# The pad as tested: SDL's own mapping, not PortMaster's file.
unset SDL_GAMECONTROLLERCONFIG_FILE SDL_GAMECONTROLLERCONFIG
# Frame skip off: every frame the game makes is drawn.
export SPARTA_FRAME_SKIP=0
./run.sh > "$GAMEDIR/../port.log" 2>&1
