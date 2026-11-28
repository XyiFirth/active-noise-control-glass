import org.jetbrains.kotlin.gradle.dsl.JvmTarget

plugins {
  alias(libs.plugins.android.application)
  alias(libs.plugins.jetbrains.kotlin.android)
}

android {
  namespace = "io.github.xyifirth.focusxr"
  compileSdk = 36

  defaultConfig {
    applicationId = "io.github.xyifirth.focusxr"
    // Android XR is Android 14+.
    minSdk = 34
    targetSdk = 36
    versionCode = 1
    versionName = "0.1.0"

    ndk { abiFilters += "arm64-v8a" }
    externalNativeBuild {
      cmake {
        arguments += "-DANDROID_STL=c++_shared"
        cppFlags += "-std=c++17"
      }
    }
  }

  signingConfigs {
    getByName("debug") {
      storeFile = rootProject.file("debug.keystore")
      storePassword = "android"
      keyAlias = "androiddebugkey"
      keyPassword = "android"
    }
  }

  buildTypes {
    release {
      isMinifyEnabled = false
      signingConfig = signingConfigs.getByName("debug")
    }
  }

  buildFeatures { prefab = true }

  externalNativeBuild {
    cmake {
      path = file("src/main/cpp/CMakeLists.txt")
      version = "3.22.1"
    }
  }

  // Release builds are signed with the shared debug key for sideloading; skip the release lint gate.
  lint { checkReleaseBuilds = false }

  compileOptions {
    sourceCompatibility = JavaVersion.VERSION_17
    targetCompatibility = JavaVersion.VERSION_17
  }
}

kotlin { compilerOptions { jvmTarget = JvmTarget.JVM_17 } }

dependencies {
  implementation(libs.openxr.loader)
}
