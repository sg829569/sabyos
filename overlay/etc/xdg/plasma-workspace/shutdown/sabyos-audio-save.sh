#!/bin/sh
# sabyOS Hotfix 70: save the output volume and mute state when Plasma logs out.
[ -x /usr/local/bin/sabyos-audio-user ] || exit 0
/usr/local/bin/sabyos-audio-user --save >/dev/null 2>&1 || true
exit 0
