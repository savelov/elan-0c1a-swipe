#!/bin/bash
# Try the plug-in on the real sensor without installing it. Run in a normal terminal:
#   sudo bash try.sh enroll right      learn a finger (25 swipes)
#   sudo bash try.sh verify right 10   check 10 swipes against it
#   sudo bash try.sh diagnose right 5  the same as verify, with numbers for every swipe
# Fingerprints go to /var/lib/elan-swipe-test (root only). fprintd is only paused; it starts again by itself when needed.
[ $EUID = 0 ] || { echo "run with sudo"; exit 1; }
case "$1/$2" in enroll/[a-z]*|verify/[a-z]*|diagnose/[a-z]*) ;; *) sed -n 2,6p "$0"; exit 2;; esac
[[ $2 =~ ^[a-z]+$ ]] || exit 2
B=$(dirname "$(readlink -f "$0")")/build; S=/var/lib/elan-swipe-test
install -d -m 700 $S; systemctl stop fprintd
[ "$1" = enroll ] && [ -e $S/$2.print ] && { echo "$S/$2.print exists already. To learn again, first: sudo rm $S/$2.print"; exit 1; }
A=$1; if [ $A = diagnose ]; then A=verify; export ELAN_SWIPE_INFO=1; fi
FP_TOD_DRIVERS_DIR=$B/tod "$B/fptool" "$A" $S/$2.print ${3:-10}
