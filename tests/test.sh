# HippoPlayer for Linux
# Copyright (C) 2026 HippoPlayer contributors
#
# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License along
# with this program; if not, write to the Free Software Foundation, Inc.,
# 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
#
# Portions adapted from HippoPlayer by Kari-Pekka Koljonen remain under
# the MIT notice in assets/LICENSE.md.
set -eu
export CPPFLAGS="-DQT_WIDGETS_LIB -DQT_GUI_LIB"
cd "$(dirname "$0")/.."
root=/tmp/opencode/usr
$root/bin/g++ -DWITH_SID -B/usr/libexec/gcc/x86_64-redhat-linux/16/ -B/usr/lib/gcc/x86_64-redhat-linux/16/ -std=c++20 -I. -I$root/include -I$root/include/qt6 -I$root/include/qt6/Qt{Widgets,Gui,Core,Multimedia,Test,Network,Concurrent} tests/smoke.cpp build/CMakeFiles/hippo.dir/{audio,modland,furnace_backend,streaminfo}.cpp.o -o build/smoke /usr/lib64/lib{Qt6Widgets.so.6,Qt6Core.so.6,Qt6Gui.so.6,Qt6Multimedia.so.6,Qt6Network.so.6,Qt6Concurrent.so.6,Qt6Test.so.6,openmpt.so.0,gme.so.0,archive.so.13} build/libsidplayfp.so.6 build/third_party/furnace/libfurnace_engine.a build/third_party/furnace/extern/fmt/libfmt.a build/third_party/furnace/extern/klattsch-cpp/libklattsch.a build/third_party/furnace/extern/fftw/libfftw3.a -L/tmp/opencode/usr/lib64 -lGL -lz -ldl -lm -lpthread '-Wl,-rpath,$ORIGIN'
QT_QPA_PLATFORM=offscreen XDG_CACHE_HOME=/tmp/opencode/testcache XDG_CONFIG_HOME=/tmp/opencode/smokecfg build/smoke "$PWD"/tests/{tone.*,test.mod}
