#!/bin/bash
# sabyOS Gaming Setup: installs Steam from Valve's official Steam website/repository.
# Not Flatpak. Run in a terminal or from the "Steam and Proton Setup" app.
set -u
echo "sabyOS Gaming Setup"
echo "==================="
echo
/usr/local/bin/sabyos-steam-install
RC=$?
echo
if [ $RC -ne 0 ]; then
    echo "Steam setup did not finish. Read the message above."
else
    echo "Steam launch options (right-click a game > Properties):"
    echo "  GameMode:  gamemoderun %command%"
    echo "  Portal: First Slice, if it closes at launch:"
    echo "  LD_PRELOAD=/usr/lib/i386-linux-gnu/libtcmalloc_minimal.so.4 gamemoderun %command%"
fi
echo
read -n 1 -p "Press Enter to close..."
exit $RC
