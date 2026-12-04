# ON Mobile

Android app (Kotlin + Jetpack Compose) for the ON protocol: captures camera,
microphone, screen and media files and publishes them as an ON source over the
network (DNS-SD `_on._tcp`, TCP listener from port 6400).

## Build

Requires JDK 17, Android SDK (compileSdk 34) and NDK 26+ (CMake 3.22.1).

```bash
./gradlew :app:assembleDebug
```

Release (minified) build:

```bash
./gradlew :app:assembleRelease
```

CI builds the release APK on every push to `main` and uploads it as an artifact.
