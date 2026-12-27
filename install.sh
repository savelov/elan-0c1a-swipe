#!/bin/bash
# sudo bash install.sh            install the plug-in for unlocking the screen (not the login screen, not sudo)
# sudo bash install.sh remove     take everything out again, including your fingers saved with this plug-in
Z=$TEST_ROOT   # only for tests: a pretend system folder
[ $EUID = 0 ] || [ -n "$Z" ] || { echo "run with sudo"; exit 1; }
U=${SUDO_USER:-$USER}; [ "$U" != root ] && id "$U" >/dev/null || { echo "run it with sudo from your own account"; exit 1; }
B=$(dirname "$(readlink -f "$0")")/build P=$Z/usr/lib/x86_64-linux-gnu/libfprint-2 G=$Z/etc/gdm3/greeter.dconf-defaults
STORE=$Z/var/lib/fprint/$U/elan_swipe
LINE='enable-fingerprint-authentication=false' MARK='# added by elan-swipe: no fingerprint at the login screen'
stop() { [ -n "$Z" ] || systemctl stop fprintd; }
undo() {
  rm -f $P/tod-1/libelan_swipe.so; rm -rf $P/elan-swipe-lib; rmdir $P/tod-1 $P 2>/dev/null
  rm -rf "$STORE"; sed -i "/^$MARK\$/,+1d" $G; stop; }
case "$1" in
remove) bash "$(dirname "$(readlink -f "$0")")/login-finger.sh" off >/dev/null; undo; echo "Removed, including your fingers saved with this plug-in." ;;
"") [ -f $B/tod/libelan_swipe.so ] || { echo "not built"; exit 1; }
  [ ! -e $P/tod-1/libelan_swipe.so ] || { echo "Already installed. To install again, first run it with: remove"; exit 1; }
  [ "$(grep -c '^\[org/gnome/login-screen\]$' $G)" = 1 ] && ! grep -q '^enable-fingerprint' $G || { echo "$G looks different than expected, nothing changed"; exit 1; }
  ! ldd $B/tod/libelan_swipe.so | grep 'not found' || exit 1
  set -eE; trap 'echo "Failed, undoing"; trap - ERR; set +e; undo; exit 1' ERR
  stop
  install -d -m 755 $P $P/tod-1 $P/elan-swipe-lib
  install -m 644 $B/elan-swipe-lib/* $P/elan-swipe-lib/
  install -m 644 $B/tod/libelan_swipe.so $P/tod-1/
  sed -i "s|^\[org/gnome/login-screen\]\$|&\n$MARK\n$LINE|" $G
  stop
  echo "Installed. Now add your finger in Settings > System > Users > Fingerprint Login. The login screen setting takes effect after a restart." ;;
*) sed -n 2,3p "$0"; exit 2 ;;
esac
