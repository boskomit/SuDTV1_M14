plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}
android {
    namespace = "rs.m14.iptv"
    compileSdk = 34
    ndkVersion = "27.1.12297006"
    defaultConfig {
        applicationId = "rs.m14.iptv"
        minSdk = 28
        targetSdk = 34
        versionCode = 1
        versionName = "0.1.0"
        // Emulator image is x86; extend after the GStreamer ABI gate.
        ndk { abiFilters += listOf("x86", "x86_64") }
        externalNativeBuild {
            cmake {
                cppFlags += "-std=c++17"
                val gst = System.getenv("GSTREAMER_ROOT_ANDROID") ?: ""
                arguments += listOf("-DGSTREAMER_ROOT_ANDROID=$gst", "-DANDROID_STL=c++_shared")
            }
        }
    }
    externalNativeBuild { cmake { path = file("src/main/cpp/CMakeLists.txt"); version = "3.22.1" } }
    compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
    kotlinOptions { jvmTarget = "17" }
    buildTypes { release { isMinifyEnabled = false } }
}
dependencies {
    implementation("androidx.core:core-ktx:1.13.1")
}
