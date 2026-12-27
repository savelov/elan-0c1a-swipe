# elan-0c1a-swipe

A libfprint plug-in for the ELAN `04f3:0c1a` fingerprint sensor, as built into the Xiaomi Mi Notebook Pro 15.6 (TM1701).

libfprint's own `elan` driver lets you add a finger on this sensor, but on my laptop it then didn't recognise it. The sensor is
only 144x64 pixels, so one image shows too little of the finger. This plug-in uses it as a **swipe** sensor: it joins the images
of a swipe into one larger picture and compares that.

**Experimental.** Tested on one laptop (Ubuntu 26.10, firmware 0x0142) with one user. Use it to unlock the screen, not for `sudo`
or anything that needs real security, and keep your password.

## Results

| Test | Matched |
|---|---|
| Own finger, live, the day after learning | 18 of 20 |
| Another finger of the same person, live | 0 of 10 |
| Wrong fingers in recordings, from a few people | 0 of 232 |

The learned swipes in these tests came from a separate recorder. A set learned with this plug-in did much worse (3 of 20) because it
accepted small pictures. The minimum for learning has been raised since then, but learning with the new limit has not been tested on a
real finger yet. If your finger is often refused, please open an issue with the output of `try.sh diagnose`.

These are small tests. They only suggest a false accept rate below 1 to 2 percent per swipe.

## Install

Check that you have this sensor: `lsusb -d 04f3:0c1a`. Then, on Ubuntu 26.10 with GNOME:

```
sudo apt install build-essential
bash get-deps.sh              # downloads and unpacks the build packages into deps/, installs nothing
bash build.sh
bash tests/smoke.sh           # made-up patterns, no sensor needed
sudo bash install.sh
```

Add your finger in Settings > System > Users > Fingerprint Login: 25 swipes of about 0.6 to 0.9 seconds. Small or fast pictures
are refused while learning ("too fast"), because everything later depends on them. Fingers added with the old driver don't carry over.

To try it before installing: `sudo bash try.sh enroll right`, then `sudo bash try.sh verify right 10`. `try.sh diagnose` shows the
numbers behind each swipe.

`install.sh` adds one folder, `/usr/lib/x86_64-linux-gnu/libfprint-2`, and turns fingerprint off on the GDM login screen (in
`/etc/gdm3/greeter.dconf-defaults`), so it is only used for unlocking. `sudo bash install.sh remove` undoes both and deletes the
fingers saved with this plug-in. After a libfprint update it may have to be rebuilt.

### Fingerprint on the login screen (optional)

GNOME 51 only looks for a fingerprint reader when unlocking, not on the login screen. `sudo bash login-finger.sh on` changes that,
`off` undoes it; both take effect after a restart. Choose your user first, then swipe.

- The login screen gets a changed copy of one GNOME script, and only while GNOME Shell is exactly the version it was made from. After a
  GNOME update the login screen is back to password only; run `on` again.
- It is less secure than a password, and your keyring (saved passwords) may stay locked until you type your password.
- If the login screen misbehaves: Ctrl+Alt+F3, log in there, run `sudo bash login-finger.sh off`, restart.

## Testers wanted

So far this has run on one laptop. If you have a `04f3:0c1a` sensor, please open an issue with your laptop model, distribution, and the
output of

```
sudo bash try.sh enroll right
sudo bash try.sh diagnose right 20     # the same finger
sudo bash try.sh diagnose right 10     # a different finger, should never match
```

This installs nothing and prints only numbers. **Never attach `.print` files or pictures of your finger.** Afterwards,
`sudo rm -r /var/lib/elan-swipe-test` deletes what was saved.

## Other ELAN sensors

Only `04f3:0c1a` with 144x64 pixels is supported; the plug-in refuses anything else. libfprint's `elan` driver uses the same commands
for about 60 other ELAN sensors, and several have similar reports (enrolls, never matches). The method may work for other **swipe**
sensors of that driver, but sizes and settings are fixed to this one, so each needs its own work and testing. Sensors that match on
the chip (`elanmoc`) or are connected over SPI (`elanspi`) work differently. If you have another swipe sensor of the `elan` driver and
want to help, open an issue with its USB ID and the `sensor dimensions` line from libfprint's debug output.

## See also

[pustoslov/libfprint-0c1a](https://github.com/pustoslov/libfprint-0c1a) is an independent libfprint fork for the same sensor that has you
**press** instead of swipe and stores features instead of pictures. If swiping doesn't suit you, try that one.

## How it works

1. An image of the empty sensor is taken, then images are read back to back while the finger is on (about 17 a second).
2. The sensor reads line by line, so a moving finger comes out slanted. The speed is measured and the slant removed.
3. Neighbouring images are lined up and joined into one picture.
4. SIFT proposes ways to lay the picture over a learned one. They are compared in strips that may shift a little against each
   other, because skin stretches.
5. The swipe is accepted if at least 7 of the 25 learned swipes score 0.43 or more.

| File | |
|---|---|
| `swipe_engine.*` | building and comparing pictures (C++, OpenCV) |
| `swipe_bridge.*` | C interface and storage format |
| `elan_swipe.c` | libfprint driver |
| `fptool.c` | learn and check a finger through libfprint, without fprintd |

## Privacy

Saved fingers contain pictures of your finger, readable only by root but not encrypted. Never attach a `.print` file or anything from
`/var/lib/fprint` to an issue. The output of `try.sh diagnose` contains only numbers. This repository contains no fingerprint data.

## License

LGPL-2.1-or-later. The sensor commands are those of libfprint's `elan` driver.
