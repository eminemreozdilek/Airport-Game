#!/bin/bash
# Builds AERODROME for Android: bin/Aerodrome.apk (phones and tablets with Android 7.0 or newer and
# OpenGL ES 3; 64-bit ARM, 32-bit ARM, and x86_64 for the emulator).
#
#   bash android/build_android.sh          (Git Bash or MSYS2 on Windows)
#
# The tools come from android/setup_android.sh, into tools/android (git-ignored): the Android NDK,
# the SDK build tools and platform, a JDK (to sign the APK), raylib 5.5's source and the DejaVu font.
#
# What it does: raylib for Android (OpenGL ES 3), the game with the touch layer (AERO_MOBILE,
# src/mobile_input.h in front of every file), one libmain.so per processor for a NativeActivity, then
# the APK: manifest + icon + font (aapt2), the libraries, aligned and signed with a key of this computer
# (tools/android/aerodrome.keystore - keep it: an update installs over the old app only with the same key).
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd -W)"   # C:/... : bash and the Windows tools both take it
T="$ROOT/tools/android"
NDK="$T/android-ndk-r27d"
TC="$NDK/toolchains/llvm/prebuilt/windows-x86_64/bin"
BT="$T/sdk/build-tools/android-15"            # build-tools 35.0.1
JAR="$T/sdk/platforms/android-35/android.jar"
JDK="$(ls -d "$T"/jdk-17* 2>/dev/null | head -1)"
RL="$T/raylib-5.5/src"
FONT="$T/font/DejaVuSansMono-Bold.ttf"
GLUE="$NDK/sources/android/native_app_glue"
API=24
B="$ROOT/build/android"
JOBS=8
ABIS="${ABIS:-arm64-v8a armeabi-v7a x86_64}"

for need in "$TC/clang++.exe" "$BT/aapt2.exe" "$JAR" "$JDK/bin/keytool.exe" "$RL/rcore.c" "$FONT"; do
    [ -e "$need" ] || { echo "Missing $need - run: bash android/setup_android.sh"; exit 1; }
done
export JAVA_HOME="$JDK"
export PATH="$JDK/bin:$PATH"
rm -rf "$B/assets"; mkdir -p "$B/assets" "$ROOT/bin"

# raylib 5.5 asks EGL for an OpenGL ES 2 context even when it is built for ES 3, and calls an
# ES 2 extension where ES 3 has the core function: two one-line fixes to the downloaded source
if ! grep -q "EGL_CONTEXT_CLIENT_VERSION, (rlGetVersion()" "$RL/platforms/rcore_android.c"; then
    sed -i 's/EGL_CONTEXT_CLIENT_VERSION, 2,/EGL_CONTEXT_CLIENT_VERSION, (rlGetVersion() == RL_OPENGL_ES_30)? 3 : 2,/' "$RL/platforms/rcore_android.c"
fi
sed -i 's/            glDrawBuffersEXT(count, buffers);/            glDrawBuffers(count, buffers);/' "$RL/rlgl.h"
# ... and when no EGL config has the ES 3 bit (drivers that list ES 3 under the ES 2 bit, the emulator)
# it gives up; ask again with the ES 2 bit and without MSAA - the context is still ES 3
if ! grep -q "AERODROME: retry" "$RL/platforms/rcore_android.c"; then
    perl -0pi -e 's/(    eglChooseConfig\(platform\.device, framebufferAttribs, &platform\.config, 1, &numConfigs\);\n)/$1    if (numConfigs == 0)   \/\/ AERODROME: retry with the ES 2 bit, without MSAA\n    {\n        EGLint retry[sizeof(framebufferAttribs)\/sizeof(EGLint)];\n        memcpy(retry, framebufferAttribs, sizeof(framebufferAttribs));\n        for (int i = 0; retry[i] != EGL_NONE; i += 2)\n        {\n            if (retry[i] == EGL_RENDERABLE_TYPE) retry[i + 1] = EGL_OPENGL_ES2_BIT;\n            if ((retry[i] == EGL_SAMPLE_BUFFERS) || (retry[i] == EGL_SAMPLES)) retry[i + 1] = 0;\n        }\n        eglChooseConfig(platform.device, retry, &platform.config, 1, &numConfigs);\n    }\n/' "$RL/platforms/rcore_android.c"
    grep -q "AERODROME: retry" "$RL/platforms/rcore_android.c" || { echo "could not patch rcore_android.c"; exit 1; }
fi

# one compile of a game file: gcomp <target> <obj dir> <name>
gcomp() {
    "$TC/clang++.exe" --target="$1" -O2 -fPIC -ffunction-sections -fdata-sections -funwind-tables -fstack-protector-strong -DANDROID \
        -std=c++17 -DAERO_MOBILE -include "$ROOT/src/mobile_input.h" -I"$ROOT/src" -I"$RL" -I"$GLUE" -Wno-unused-parameter \
        -MMD -MF "$2/$3.d" -c "$ROOT/src/$3.cpp" -o "$2/$3.o" 2> "$2/$3.log" || echo "$3" >> "$2/fail.txt"
}
export -f gcomp
export TC ROOT RL GLUE

for ABI in $ABIS; do
    case $ABI in
        arm64-v8a)   TGT=aarch64-linux-android$API ;;
        armeabi-v7a) TGT=armv7a-linux-androideabi$API ;;
        x86_64)      TGT=x86_64-linux-android$API ;;
        *) echo "unknown ABI $ABI"; exit 1 ;;
    esac
    O="$B/$ABI"
    mkdir -p "$O/raylib" "$O/game" "$B/apk/lib/$ABI"
    cc() { "$TC/clang.exe" --target=$TGT -O2 -fPIC -ffunction-sections -fdata-sections -funwind-tables -fstack-protector-strong -DANDROID "$@"; }

    # ---- raylib (once per processor)
    if [ ! -f "$O/libraylib.a" ]; then
        echo "$ABI: raylib ..."
        for f in rcore rshapes rtextures rtext rmodels utils raudio; do
            cc -std=gnu99 -DPLATFORM_ANDROID -DGRAPHICS_API_OPENGL_ES3 -I"$RL" -I"$RL/external/glfw/include" -I"$GLUE" \
                -Wno-everything -c "$RL/$f.c" -o "$O/raylib/$f.o" &
        done
        cc -I"$GLUE" -c "$GLUE/android_native_app_glue.c" -o "$O/raylib/android_native_app_glue.o" &
        wait
        "$TC/llvm-ar.exe" rcs "$O/libraylib.a" "$O"/raylib/*.o
    fi

    # ---- the game, only what changed since the last build
    echo "$ABI: game ..."
    for f in "$ROOT"/src/*.cpp; do
        b="$(basename "${f%.cpp}")"; need=0
        if [ ! -f "$O/game/$b.o" ] || [ ! -f "$O/game/$b.d" ]; then need=1; else
            # the paths hold escaped spaces ("Airport\ game"): keep each one in one piece
            for d in $(sed -e 's/\\$//' -e 's/^.*\.o://' -e 's/\\ /|/g' "$O/game/$b.d"); do
                d="${d//|/ }"
                if [ ! -e "$d" ] || [ "$d" -nt "$O/game/$b.o" ]; then need=1; break; fi
            done
        fi
        if [ $need = 1 ]; then echo "$b"; fi
    done > "$O/todo.txt"
    rm -f "$O/game/fail.txt"
    if [ -s "$O/todo.txt" ]; then
        xargs -P $JOBS -I{} bash -c "gcomp '$TGT' '$O/game' {}" < "$O/todo.txt"
        for b in $(cat "$O/todo.txt"); do grep -h "error" "$O/game/$b.log" | head -10 || true; done
        if [ -s "$O/game/fail.txt" ]; then
            echo "FAILED ($ABI): $(cat "$O/game/fail.txt")"
            for b in $(cat "$O/game/fail.txt"); do rm -f "$O/game/$b.o"; done
            exit 1
        fi
    fi

    # ---- libmain.so: what the NativeActivity loads (raylib's android_main calls the game's main)
    echo "$ABI: link ..."
    "$TC/clang++.exe" --target=$TGT -shared -o "$B/apk/lib/$ABI/libmain.so" "$O"/game/*.o "$O/libraylib.a" \
        -u ANativeActivity_onCreate -static-libstdc++ -Wl,--gc-sections -Wl,--no-undefined -Wl,-z,max-page-size=16384 \
        -llog -landroid -lEGL -lGLESv3 -lOpenSLES -lm
    "$TC/llvm-strip.exe" --strip-unneeded "$B/apk/lib/$ABI/libmain.so"
done

# ---- the APK
echo "package ..."
cp "$FONT" "$B/assets/"   # at the root: aapt2 on Windows names a sub-folder file with a backslash
"$BT/aapt2.exe" compile --dir "$ROOT/android/res" -o "$B/res.zip"
VCODE=$(( $(date +%s) / 60 - 29000000 ))   # newer builds get a higher number (minutes since mid-2025)
rm -f "$B/unsigned.apk" "$B/aligned.apk"
"$BT/aapt2.exe" link -o "$B/unsigned.apk" -I "$JAR" --manifest "$ROOT/android/AndroidManifest.xml" -R "$B/res.zip" \
    -A "$B/assets" --min-sdk-version $API --target-sdk-version 35 --version-code $VCODE --version-name "1.0.$VCODE" --auto-add-overlay
LIBS=()
for ABI in $ABIS; do LIBS+=("lib/$ABI/libmain.so"); done
(cd "$B/apk" && "$BT/aapt.exe" add "$B/unsigned.apk" "${LIBS[@]}" > /dev/null)
"$BT/zipalign.exe" -p -f 4 "$B/unsigned.apk" "$B/aligned.apk"
KS="$T/aerodrome.keystore"
if [ ! -f "$KS" ]; then
    "$JDK/bin/keytool.exe" -genkeypair -keystore "$KS" -storepass aerodrome -keypass aerodrome -alias aerodrome \
        -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Aerodrome" > /dev/null 2>&1
fi
"$JDK/bin/java.exe" -jar "$BT/lib/apksigner.jar" sign --ks "$KS" --ks-pass pass:aerodrome --key-pass pass:aerodrome \
    --out "$ROOT/bin/Aerodrome.apk" "$B/aligned.apk"
"$JDK/bin/java.exe" -jar "$BT/lib/apksigner.jar" verify "$ROOT/bin/Aerodrome.apk"
ls -la "$ROOT/bin/Aerodrome.apk"
echo "APK OK: bin/Aerodrome.apk  (version 1.0.$VCODE, $ABIS)"
