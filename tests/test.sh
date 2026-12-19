set -eu
export CPPFLAGS="-DQT_WIDGETS_LIB -DQT_GUI_LIB"
cd "$(dirname "$0")/.."
root=/tmp/opencode/usr
$root/bin/g++ -DWITH_SID -B/usr/libexec/gcc/x86_64-redhat-linux/16/ -B/usr/lib/gcc/x86_64-redhat-linux/16/ -std=c++20 -I. -I$root/include -I$root/include/qt6 -I$root/include/qt6/Qt{Widgets,Gui,Core,Multimedia,Test,Network,Concurrent} tests/smoke.cpp build/CMakeFiles/hippo.dir/{audio,modland,furnace_backend}.cpp.o -o build/smoke /usr/lib64/lib{Qt6Widgets.so.6,Qt6Core.so.6,Qt6Gui.so.6,Qt6Multimedia.so.6,Qt6Network.so.6,Qt6Concurrent.so.6,Qt6Test.so.6,openmpt.so.0,gme.so.0,archive.so.13} build/libsidplayfp.so.6 build/third_party/furnace/libfurnace_engine.a build/third_party/furnace/extern/fmt/libfmt.a build/third_party/furnace/extern/klattsch-cpp/libklattsch.a build/third_party/furnace/extern/fftw/libfftw3.a -L/tmp/opencode/usr/lib64 -lGL -lz -ldl -lm -lpthread '-Wl,-rpath,$ORIGIN'
QT_QPA_PLATFORM=offscreen XDG_CACHE_HOME=/tmp/opencode/testcache XDG_CONFIG_HOME=/tmp/opencode/smokecfg build/smoke "$PWD"/tests/{tone.*,test.mod}
