# Android Studio consumer

This project loads the standalone [calculator library](../93_c_library/README.md)
and calls its generated C interface through JNI. It displays `Vo4 says 42`.

Build the calculator package with the Linux-hosted Vo4 compiler and Android NDK
API 35 backend, selecting `--target android-x86_64` or `--target android-arm64`.
Keep the printed bundle directory. The Android ABI must match the bundle.

Open this directory in Android Studio. Configure Gradle with an installed Android
SDK platform 37 and Android NDK, and pass these project properties when building:

```
-Pvo4Bundle=<bundle-directory> -Pvo4Ndk=<ndk-directory> -Pvo4Abi=x86_64
```

Use `arm64-v8a` for an ARM64 bundle. `ANDROID_NDK_HOME` may replace `vo4Ndk`.
For builds started inside Android Studio, set `ORG_GRADLE_PROJECT_vo4Bundle`,
`ORG_GRADLE_PROJECT_vo4Ndk`, and `ORG_GRADLE_PROJECT_vo4Abi` in the environment
before starting Android Studio, or put the corresponding properties in your
local Gradle user properties.
From a terminal, run `gradlew.bat assembleDebug` on Windows or
`sh gradlew assembleDebug` on Linux with the same properties.
The generated JNI library and copied Vo4 shared object stay under `app/build/`.
Install the debug APK on a compatible API 35+ emulator or device. Android and
the Vo4 C ABI are experimental; an ARM64 cross-build is not a native-device test.
