# Mobile workbench

> **Status:** current · **Authority:** usage guide · **Owner:** applications

The [shared view](../../applications/workbench/src/workbench/view.meo)
runs on [desktop](workbench.md), Android Emulator and iOS Simulator.
The [mobile loop](../../applications/workbench/mobile/host.meo) owns one
session and one view. Counter, Calc, Notes and Settings use the same Meo
code on each target. The Records view is desktop-only. Mobile launches
without the sample file grant.
These are local test deployments. Store distribution and physical devices
remain outside this result.

## Build inputs

Start with an [installed compiler and meo-bind](../../../docs/getting-started/installation.md) on each
build host, Python 3.9+, CMake 3.31.10 and make. Put the exact
[SDL 3.4.22 source archive](sdl.md#prepare-an-offline-project) in a
dedicated, initially empty cache directory. Use the pinned
[Nuklear header](nuklear.md#source-and-abi). Run the commands from the
repository root, with `MEO`, `CACHE` and `NUKLEAR` set to absolute paths
to the compiler, that directory and the header. Use a separate trusted
cache per SDK and host. The archive is checked before extraction.
Rebuild in a new cache after changing any extracted source or build flags.

The [builder](../../applications/workbench/mobile/build.py) stages the
packages and the two workbench files in a temporary source tree. It uses
the installed Meo C emitter, then the target SDK to compile and link the
unchanged output with the platform entry point. This is an application
recipe for the existing standalone emitter. The desktop CLI project and
package driver are unchanged. The Mac driver accepts standalone emission
on arm64. CMake selects the simulator SDK and target when compiling C.
The Android emitter also takes the explicit Meo target. Choose fresh
output directories so a failed build leaves the last bundle intact.
Both packages carry the Meo and SDL licenses and the pinned Nuklear header
with its license. The bitmap atlas is generated in memory.

## Android

The native build used WSL x86_64 and NDK r28c. Set `ANDROID_NDK` to its
Linux installation. Build both x86_64 and arm64-v8a at API 35.

```sh
python3 -B meow/applications/workbench/mobile/build.py --compiler "$MEO" \
  --header "$NUKLEAR" --cache "$CACHE" --ndk "$ANDROID_NDK" \
  --output dist/wb-android --checks
```

For Windows packaging copy the output's `assets`, `java` and `jniLibs`
directories together to `dist/wb-android` on Windows. Use JDK 25,
Android SDK 37, Android Gradle Plugin 9.5.3 and Gradle 9.6.0. Set
`ANDROID_HOME` and put Gradle and platform tools on PATH. With the
dependencies cached and a fresh Medium Phone API 37 emulator running,
set `$serial` to its adb serial. Use the default 1080 × 2400 portrait
display, auto-rotation and US Gboard.

```powershell
$bundle = (Resolve-Path dist/wb-android).Path
gradle --offline -p meow/applications/workbench/mobile/android "-PmeoBundle=$bundle" assembleDebug
$apk = Get-ChildItem meow/applications/workbench/mobile/android/build/outputs/apk/debug/*.apk
adb -s $serial install $apk.FullName
python -B tests/integration/mobile/workbench_mobile.py --emulator $serial
```

The Gradle app includes SDL's Java sources from the same archive,
`libSDL3.so` and `libmain.so` for each ABI. For ordinary use omit
`--checks`, rebuild with the new bundle path and install the resulting
debug-signed APK. Launch with

```powershell
adb -s $serial shell am start -W -n org.meo.workbench/org.libsdl.app.WorkbenchActivity
```

## iOS Simulator

Use Apple silicon with Xcode 27.2 and the iOS 27.2 Simulator SDK.
The [CMake target](../../applications/workbench/mobile/CMakeLists.txt)
links SDL statically, targets arm64 Simulator with deployment floor 15.0
and signs the app ad hoc. Use a disposable iPhone 17 Pro on iOS 26.3
with the US software keyboard available.

```sh
python3 -B meow/applications/workbench/mobile/build.py --compiler "$MEO" \
  --header "$NUKLEAR" --cache "$CACHE" --output dist/wb-ios --checks
id=$(xcrun simctl create MeoWorkbench com.apple.CoreSimulator.SimDeviceType.iPhone-17-Pro com.apple.CoreSimulator.SimRuntime.iOS-26-3)
xcrun simctl bootstatus "$id" -b
xcrun simctl install "$id" dist/wb-ios/Workbench.app
python3 -B tests/integration/mobile/workbench_mobile.py --simulator "$id"
```

For ordinary use omit `--checks`, install the new bundle and run
`xcrun simctl launch "$id" org.meo.workbench`. The iOS button restarts
the workbench because returning from SDL main leaves UIKit running.
The diagnostic build closes after a second session to measure teardown.
When finished use `xcrun simctl shutdown "$id"` and
`xcrun simctl delete "$id"` for this disposable simulator.

## Ownership and interaction

* [SDL startup](../../applications/workbench/mobile/entry.c) runs the
  synchronous Meo loop on SDL's application thread. Android owns its Java
  views on the UI thread. UIKit observes the active text field on the
  main thread. The [mobile adapter](../../packages/sdl/native/mobile.h)
  permits one window, watches lifecycle transitions and uses SDL's
  platform renderer. It disables touch-to-mouse and mouse-to-touch
  synthesis on each startup.
* The safe rectangle is in window units. Its origin and extent are scaled
  into the pixel viewport. Portrait uses 480 logical units across.
  Landscape uses 420 logical units vertically. The other axis follows
  the safe aspect ratio. Touch uses the same rectangle, subtracting
  the origin and normalizing by its extent. Re-query after rotation.
* [Android composition](../../applications/workbench/mobile/android/src/main/java/org/libsdl/app/WorkbenchActivity.java)
  and the [UIKit observer](../../applications/workbench/mobile/ios.m)
  copy marked text into an SDL event. A generation number excludes old
  editor callbacks. Oversized previews show three dots. Only SDL's commit
  changes the note. There is no candidate positioning, grapheme-aware
  editing or full Unicode font. Copy note writes the whole note. Append
  paste requests text on a tap, checks the single-line and 128-byte limits
  and preserves the note on rejection. The mobile clipboard is exercised
  only on disposable test targets.
* Background transitions suppress drawing and invalidate the editor.
  Focus loss and suspension cancel input. SDL reset and loss events use
  the existing renderer recreation and atlas upload path. Closing stops
  text input, clears the UI, drains pending preview writers and removes
  the event watch before SDL shutdown. UIKit observer tokens are removed
  on return. The host retains no Meo references.

## Evidence and limits

The [mobile harness](../../../tests/integration/mobile/workbench_mobile.py) checks
application events independently of automation success. Both targets use
real software key taps. An opt-in diagnostic action also drives the
platform composition protocol on the actual input connection or first
responder. It marks `e` while the initial nine-byte note stays unchanged,
then commits `é` once, reaching eleven bytes. Two keyboard taps reach
thirteen bytes. Copy and append reach twenty-six. The harness checks
dismissal, rotation, Home and resume, a second counter increment and
orderly teardown. Android also checks Back followed by a tap to reopen
the keyboard. The harness logs byte counts and event kinds without note text.

On API 37 the harness waits for the new application process, stable SDL
focus, an active Workbench input connection and a visible Gboard input
view. It checks that the app received the marked commit, then uses two
90 ms stationary presses. The first must commit a letter or produce a
new composition before the space press. The harness waits for the
thirteen-byte commit before Back. On iOS the
test dismisses the optional QuickPath tutorial within the keyboard,
resolves the US letter and space keys by label and waits for them
to be hittable. Each key gets one tap. A timeout fails the run. There
is no key injection or automatic replay to replace a missed tap.

| Target | Linked and packaged | Interaction |
| --- | --- | --- |
| Android x86_64 | API 35 native libraries in a debug-signed APK | API 37 emulator, adb taps on Gboard and the workbench |
| Android arm64-v8a | Same APK, both native libraries | No ARM device execution |
| iOS Simulator arm64 | Ad hoc Workbench.app | iOS 26.3, [XCUITest](../../applications/workbench/mobile/uitest/Keyboard.swift) and UIKit software keyboard |

Both diagnostic runs passed. Android reopened its activity and iOS
recreated the SDL window and session within UIKit. Each replacement
started with the original note and zero count, accepted one increment
and closed without old text or synthetic mouse events. Both finished
with zero [tracked Meo blocks and bytes](../../applications/workbench/mobile/program_host.c),
balanced adapter allocations, no active editor and SDL video shutdown.
The ordinary APK and simulator app also ran separately without probes in 25E.
During the 25F recheck the first run on each fresh virtual device committed
`é` but reported no subsequent text events for the two software key taps.
The application saw eleven bytes instead of thirteen and the clipboard
append reached twenty-two instead of twenty-six. Both event checks failed.
XCUITest logged a notification interruption and reported successful taps.
In 25F.6 a fresh iOS 26.3 simulator reproduced a QuickPath tutorial
covering the keys. XCTest could find the letter underneath the tutorial
but reported it was not hittable. A second fresh simulator passed after
the test tapped Continue, then the letter and space. The simultaneous
notification banner alone did not explain the obstruction.

The original Android miss could not be attributed to a specific cause.
Several fresh Gboard checks delivered both keys. On one fresh profile
only the letter arrived. The note reached twelve bytes and the visible
space bar responded to a separate short press after the test failed.
The checks also exposed races around process startup, focus and rotation.
The test now waits for the device and app to report those transitions.
The revised test passed on the existing emulator and on first launch on
a fresh profile. The fresh run reported eleven, twelve and thirteen
bytes, then twenty-six after paste and zero tracked allocations at both
shutdowns. Check the event sequence even when the UI runner reports success.

The desktop suite separately injects failed frames, lost renderers and
allocation failures. No forced GPU loss or low-memory kill was tested
on mobile. Platform internals, third-party allocations, the Java heap
and GPU memory are outside the mobile ledger. Repeat on physical devices
using the [release checklist](workbench.md#device-and-release-checklist).

---

[Application guides](../../../docs/guides/README.md) · [Documentation index](../../../docs/README.md)
