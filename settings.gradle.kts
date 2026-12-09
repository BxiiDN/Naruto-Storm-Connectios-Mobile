pluginManagement {
    repositories {
        google()
        // Mirror resmi Google untuk Maven Central (dipakai lebih dulu karena Maven Central
        // kadang membatasi unduhan). mavenCentral() tetap menjadi cadangan.
        maven("https://maven-central.storage-download.googleapis.com/maven2/")
        mavenCentral()
        gradlePluginPortal()
    }
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        // Mirror resmi Google untuk Maven Central (dipakai lebih dulu karena Maven Central
        // kadang membatasi unduhan). mavenCentral() tetap menjadi cadangan.
        maven("https://maven-central.storage-download.googleapis.com/maven2/")
        mavenCentral()
    }
}
rootProject.name = "NarutoStormCM"
include(":app")
