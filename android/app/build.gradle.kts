plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "com.on.mobile"
    compileSdk = 34
    // Pinned so local builds and CI resolve the same NDK (see README).
    ndkVersion = "26.1.10909125"

    defaultConfig {
        applicationId = "com.on.mobile"
        minSdk = 29
        targetSdk = 34
        versionCode = 1
        versionName = "0.1.0"

        ndk {
            // Phones/tablets: 64-bit ARM is the primary target. The other ABIs
            // are kept so the same APK also runs on emulators and older devices.
            abiFilters += listOf("arm64-v8a", "armeabi-v7a", "x86_64")
        }

        externalNativeBuild {
            cmake {
                arguments += listOf("-DANDROID_STL=c++_static")
                cppFlags += listOf("-std=c++17")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    kotlinOptions {
        jvmTarget = "17"
    }
}

// No AndroidX / external runtime dependencies: the app uses platform APIs only,
// plus the vendored libopus built by the NDK through CMake.
dependencies {
    testImplementation("junit:junit:4.13.2")
}
