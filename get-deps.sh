#!/bin/bash
# Downloads the build packages with apt and unpacks them into deps/. Nothing is installed, no root needed. For Ubuntu 26.10 (amd64).
set -e
cd "$(dirname "$(readlink -f "$0")")"; mkdir -p deps/packages; cd deps/packages
apt-get download libblas3 libblkid-dev libffi-dev libfprint-2-dev libfprint-2-tod-dev libgfortran5 libgio-2.0-dev libglib2.0-dev libgudev-1.0-dev libgusb-dev libjson-glib-dev liblapack3 libmount-dev libopencv-calib3d410 libopencv-calib3d-dev libopencv-core410 libopencv-core-dev libopencv-features2d410 libopencv-features2d-dev libopencv-flann410 libopencv-flann-dev libopencv-imgproc410 libopencv-imgproc-dev libpcre2-dev libsepol-dev libtbb12 libusb-1.0-0-dev 
for f in *.deb; do dpkg-deb -x "$f" ..; done
