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
