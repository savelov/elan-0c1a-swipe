#!/bin/bash
# sudo bash login-finger.sh on     also offer the fingerprint on the login screen (GNOME 51 only does so for unlocking)
# sudo bash login-finger.sh off    undo
# GNOME's own files stay as they are: the login screen gets a changed copy of one script, and only while GNOME Shell is exactly the
# version it was made from. After a GNOME update the login screen goes back to password only; run "on" again then.
Z=$TEST_ROOT; [ $EUID = 0 ] || [ -n "$Z" ] || { echo "run with sudo"; exit 1; }
D=$Z/usr/local/share/elan-swipe-login G=$Z/etc/systemd/user-environment-generators/90-elan-swipe-login
R=/org/gnome/shell/gdm/authServicesLegacy.js
C=$Z/etc/gdm3/greeter.dconf-defaults MARK='# added by elan-swipe: no fingerprint at the login screen'   # as in install.sh
case "$1" in
off) rm -f $G; rm -rf $D
  grep -q '^enable-fingerprint' $C || sed -i "s|^\[org/gnome/login-screen\]\$|&\n$MARK\nenable-fingerprint-authentication=false|" $C
  echo "Off after the next restart." ;;
on) L=$(ls /usr/lib/gnome-shell/libshell-*.so); [ -f "$L" ] || { echo "GNOME Shell not found"; exit 1; }
  T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
  gresource extract "$L" $R > $T/js || exit 1
  python3 -I - $T/js <<'P' || { echo "This GNOME version looks different, nothing changed."; exit 1; }
import sys
s=open(sys.argv[1]).read()
def change(old,new):
    global s
    if s.count(old)!=1: sys.exit(1)
    s=s.replace(old,new)
change('''    _connectFingerprintManager() {
        if (!this._reauthOnly)
            return;

''','''    _connectFingerprintManager() {
''')
guard='''    _onFingerprintChanged() {
        if (!this._enabledRoles.includes(Role.FINGERPRINT))
            return;
'''
change(guard,guard+'''
        // Login screen, nobody chosen yet: this would restart the prompt
        // without a user. _handleBeginVerification() catches up later.
        if (!this._reauthOnly && !this._userName)
            return;
''')
begin='''        this._fingerprintManager?.checkReaderType(this._cancellable);

        this.emit('mechanisms-changed');
'''
change(begin,begin+'''
        // Login screen: the reader was found before the user was chosen
        if (!this._reauthOnly && this._userName &&
            this._fingerprintManager?.readerFound &&
            !this._enabledMechanisms.some(m => m.role === Role.FINGERPRINT))
            this._onFingerprintChanged();
''')
open(sys.argv[1],'w').write(s)
P
  install -d -m 755 $D ${G%/*}; install -m 644 $T/js $D/authServicesLegacy.js
  cat > $T/gen <<P
#!/bin/sh
# made by elan-swipe/login-finger.sh; only for the login screen's own user and this exact GNOME Shell
case "\$(id -un)" in gdm-greeter*|gdm) ;; *) exit 0 ;; esac
[ -r $D/authServicesLegacy.js ] && [ "\$(sha256sum < $L)" = "$(sha256sum < $L)" ] || exit 0
echo "G_RESOURCE_OVERLAYS=$R=$D/authServicesLegacy.js"
P
  install -m 755 $T/gen $G
  sed -i "/^$MARK\$/,+1d" $C
  grep -q '^enable-fingerprint-authentication=false' $C && echo "Note: /etc/gdm3/greeter.dconf-defaults still turns the fingerprint off."
  echo "On after the next restart." ;;
*) sed -n 2,3p "$0"; exit 2 ;;
esac
