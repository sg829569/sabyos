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
fi
read -n 1 -p "Press Enter to close..."
exit $RC
