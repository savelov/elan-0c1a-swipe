# elan-0c1a-swipe

A libfprint plug-in for the ELAN `04f3:0c1a` fingerprint sensor, as built into the Xiaomi Mi Notebook Pro 15.6 (TM1701).

libfprint's own `elan` driver lets you add a finger on this sensor, but on my laptop it then didn't recognise it. The sensor is
only 144x64 pixels, so one image shows too little of the finger. This plug-in uses it as a **swipe** sensor: it joins the images
of a swipe into one larger picture, finds its feature points and compares those. Only the points are saved, not the picture.

**Experimental.** Tested on one laptop (Ubuntu 26.10, firmware 0x0142) with one user. Use it to unlock the screen, not for `sudo`
or anything that needs real security, and keep your password.

## Results

Recorded swipes, 25 learned swipes per finger. "Wrong" includes other fingers of the same person and a second person:

| Test | Feature points (now) | Comparing pictures (until December 2026) |
|---|---|---|
| Own finger, normal and slow swipes | 80 of 80 | 80 of 80 |
| Own finger, very fast swipes (0.45 s) | 13 of 20 | 9 of 20 |
| Wrong finger accepted | 0 of 290 | 0 of 302 |
| Own finger, live, the day after learning | 19 of 20 | 18 of 20 |
| Another finger, live | 0 of 10 | 0 of 10 |

The rule was fixed before it saw 50 of the 80 normal and slow swipes and 70 of the 290 wrong comparisons. In that part the weakest own
swipe scored 0.081 and the best wrong one 0.011.

All results in the table are for a limit of 0.045. The one live miss scored 0.044, so the limit has since been lowered to 0.035. No wrong
finger has scored above 0.017 so far, in recordings or live. Swipes that show too little of the finger are not counted as misses; you are
asked to swipe again (8 times during the 20 live swipes).

The learned swipes in these tests came from a separate recorder. A set learned with this plug-in did much worse (3 of 20) because it
accepted small pictures. The minimum for learning has been raised since then, but learning with the new limit has not been tested on a
real finger yet. If your finger is often refused, please open an issue with the output of `try.sh diagnose`.

These are small tests. They only suggest a false accept rate below 1 to 2 percent per swipe.

This plug-in was written with an AI assistant (Claude) and tested by me on my own laptop. The results above are from real swipes,
including the misses. Please read the scripts before running them with `sudo`.

## Install

Check that you have this sensor: `lsusb -d 04f3:0c1a`. Then, on Ubuntu 26.10 with GNOME:

```
sudo apt install build-essential
bash get-deps.sh              # downloads and unpacks the build packages into deps/, installs nothing
bash build.sh
bash tests/smoke.sh           # made-up patterns, no sensor needed
sudo bash install.sh
```

Fingers saved with the first version of this plug-in keep working, but their files still contain pictures until you add the finger again.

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

This plug-in supports only `04f3:0c1a` with 144x64 pixels and refuses anything else. libfprint's `elan` driver lists about 60 more ELAN
sensors and treats them all as swipe sensors, but many are small pads made for **pressing**. They often enrol and then never match. For
those, a press driver is the better choice. These projects are by other people and I have not tested them; most were tried on one or a
few laptops:

| Sensor | Seen in | Project |
|---|---|---|
| `04f3:0c6e` | ASUS Zenbook, Vivobook Pro, ROG Flow X13 | [filip-rs/libfprint](https://github.com/filip-rs/libfprint) |
| `04f3:0c4f` | Acer Aspire 5, Nitro, Predator Triton | [mmhanda/elan-touch](https://github.com/mmhanda/elan-touch) |
| `04f3:0903`, tested with 96x96 pixels | ASUS Vivobook | [ravenZ3/libfprint-elan0903](https://github.com/ravenZ3/libfprint-elan0903) |
| `04f3:0c4d`, revision 24.10 only | Lenovo IdeaPad 5 14IAL7 | [libfprint-tod-elan-04f3-0c4d](https://github.com/andresgarcia0313/libfprint-tod-elan-04f3-0c4d) |
| `04f3:0c4b` | Lenovo ThinkPad E14 | [guide using Lenovo's own driver](https://github.com/artur-rozados/guide-elan-fingerprint-thinkpad-e14-gen5) |
| `04f3:0c3d`, partly `04f3:0c4b` | USB readers, Lenovo laptops | [libfprint request 654](https://gitlab.freedesktop.org/libfprint/libfprint/-/merge_requests/654) |
| `04f3:0c28` | USB readers, Lenovo ThinkPlus F1 mouse | [vrichv/libfprint-sigfm-elan-0c28](https://github.com/vrichv/libfprint-sigfm-elan-0c28) |

For other readers, see this [collection of drivers by USB ID](https://github.com/jedbillyb/linux-fingerprint-drivers).

The method used here might help where one image is too small and a finger can be **swiped** over the sensor, but sizes and settings are
fixed to `0c1a`, so each sensor needs its own work and testing. I found no separate project for `04f3:0c58` (Lenovo IdeaPad 5) or
`04f3:0c26` (a USB reader). If you have one of them and want to help, open an issue with the USB ID and the `sensor dimensions` line from
libfprint's debug output.

## See also

Two other projects for the same `0c1a` sensor have you **press** instead of swipe. If swiping doesn't suit you, try one of them, but don't
install it together with this plug-in, because both would use the same sensor.

- [pustoslov/libfprint-0c1a](https://github.com/pustoslov/libfprint-0c1a), a libfprint fork
- [Argyriss/libfprint-elan-0c1a-ubuntu](https://github.com/Argyriss/libfprint-elan-0c1a-ubuntu), based on it, packaged for Ubuntu 26.10

## How it works

1. An image of the empty sensor is taken, then images are read back to back while the finger is on (about 17 a second).
2. The sensor reads line by line, so a moving finger comes out slanted. The speed is measured and the slant removed.
3. Neighbouring images are lined up and joined into one picture.
4. SIFT finds feature points in the picture, typically around 1300, and describes the surroundings of each.
5. Similar points suggest up to five ways to lay the swipe over a learned one. Under each, a point counts if its partner is in the right
   place, points the right way and has moved like its neighbours. That last condition allows for skin that stretches.
6. Many ridges look alike, so some points agree by chance. The same count with the finger deliberately misplaced measures how many, and
   that is subtracted. The score is the share of points in the overlap that agree beyond chance.
7. The swipe is accepted if at least 5 of the 25 learned swipes score 0.035 or more.

If a finger is refused, the reason is in the log (numbers only): `journalctl -u fprintd`.

| File | |
|---|---|
| `swipe_engine.*` | building and comparing pictures (C++, OpenCV) |
| `swipe_bridge.*` | C interface and storage format |
| `elan_swipe.c` | libfprint driver |
| `fptool.c` | learn and check a finger through libfprint, without fprintd |

## Privacy

Saved fingers contain feature points, not pictures. They are still sensitive, because ridges can partly be rebuilt from such points. The
files are readable only by root but not encrypted. Never attach a `.print` file or anything from
`/var/lib/fprint` to an issue. The output of `try.sh diagnose` contains only numbers. This repository contains no fingerprint data.

## License

LGPL-2.1-or-later. The sensor commands are those of libfprint's `elan` driver.
