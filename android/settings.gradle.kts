pluginManagement {
  repositories {
    google {
      content {
        includeGroupByRegex("com\\.android.*")
        includeGroupByRegex("com\\.google.*")
        includeGroupByRegex("androidx.*")
      }
    }
    mavenCentral()
    gradlePluginPortal()
  }
}

dependencyResolutionManagement {
  repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
  repositories {
    google()
    mavenCentral()
  }
}

rootProject.name = "focus-glasses-android"

// Ray-Ban Meta (camera glasses, no display): phone app built on the Meta Wearables Device Access Toolkit.
include(":meta-rayban")

// Galaxy XR (Android XR headset, video passthrough): native OpenXR app.
include(":galaxy-xr")
