#!/bin/bash
# Downloads and unpacks what android/build_android.sh needs, into tools/android (git-ignored).
# Official sources only: Google (NDK r27d, SDK platform 35, build tools 35.0.1, platform tools for
# adb), Microsoft (OpenJDK 17, to sign the APK), raylib 5.5's source (GitHub), the DejaVu font.
#
#   bash android/setup_android.sh          (Git Bash on Windows; about 1.2 GB of downloads)
#
# Already unpacked tools are skipped, so it can run again after a failed download.
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
T="$ROOT/tools/android"
DL="$T/dl"
TAR=/c/Windows/System32/tar.exe   # Windows' bsdtar unpacks .zip (Git Bash's GNU tar does not)
mkdir -p "$DL" "$T/sdk/platforms" "$T/sdk/build-tools" "$T/font"

get() {   # get <file> <url>
    [ -s "$DL/$1" ] && return 0
    echo "download $1 ..."
    curl -fL --retry 3 -o "$DL/$1.part" "$2" && mv "$DL/$1.part" "$DL/$1"
}
get android-ndk-r27d-windows.zip https://dl.google.com/android/repository/android-ndk-r27d-windows.zip &
get platform-35_r02.zip https://dl.google.com/android/repository/platform-35_r02.zip &
get build-tools_r35.0.1_windows.zip https://dl.google.com/android/repository/build-tools_r35.0.1_windows.zip &
get platform-tools-latest-windows.zip https://dl.google.com/android/repository/platform-tools-latest-windows.zip &
get microsoft-jdk-17-windows-x64.zip https://aka.ms/download-jdk/microsoft-jdk-17-windows-x64.zip &
get raylib-5.5-src.zip https://github.com/raysan5/raylib/archive/refs/tags/5.5.zip &
get dejavu-fonts-ttf-2.37.zip https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.zip &
wait

# Google publishes SHA-1 sums for its packages (repository2-3.xml)
(cd "$DL" && sha1sum -c - <<'EOF'
56607cbccd3642d4a1991f6bb3114a00f884f426  android-ndk-r27d-windows.zip
0bb560a90a7a2cbd0dd8348224d518b638fe7949  platform-35_r02.zip
1cbfa5564b62504a1111352edda35914cf723a20  build-tools_r35.0.1_windows.zip
EOF
)

unpack() {   # unpack <zip> <into folder> <what it makes there>
    [ -e "$2/$3" ] && return 0
    echo "unpack $1 ..."
    "$TAR" -xf "$(cygpath -w "$DL/$1")" -C "$(cygpath -w "$2")"
}
unpack android-ndk-r27d-windows.zip "$T" android-ndk-r27d
unpack platform-35_r02.zip "$T/sdk/platforms" android-35
unpack build-tools_r35.0.1_windows.zip "$T/sdk/build-tools" android-15
unpack platform-tools-latest-windows.zip "$T/sdk" platform-tools
[ -n "$(ls -d "$T"/jdk-17* 2>/dev/null)" ] || unpack microsoft-jdk-17-windows-x64.zip "$T" jdk-17
unpack raylib-5.5-src.zip "$T" raylib-5.5   # build_android.sh patches its Android files
if [ ! -e "$T/font/DejaVuSansMono-Bold.ttf" ]; then
    unpack dejavu-fonts-ttf-2.37.zip "$DL" dejavu-fonts-ttf-2.37
    cp "$DL/dejavu-fonts-ttf-2.37/ttf/DejaVuSansMono-Bold.ttf" "$DL/dejavu-fonts-ttf-2.37/LICENSE" "$T/font/"
fi
echo "Android tools ready in tools/android - now: bash android/build_android.sh"
