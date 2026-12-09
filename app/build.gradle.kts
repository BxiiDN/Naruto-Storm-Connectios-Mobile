import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
    id("org.jetbrains.kotlin.plugin.serialization")
}

// Artwork resmi (milik pemegang hak cipta) tidak di-commit ke repo publik.
// tools/make_branding.sh membuat app/src/branding/res dari branding/artwork.webp.
// Jika tidak ada, dipakai artwork pengganti (vector) dari src/placeholder/res.
val brandingRes = file("src/branding/res")
val hasBranding = brandingRes.isDirectory

// Penandatanganan: keystore.properties (tidak di-commit) bila ada; jika tidak,
// kunci pengembangan bersama di app/keystore agar update APK tidak menghapus data.
val keystoreProps = rootProject.file("keystore.properties")

android {
    namespace = "com.narutostorm.cm"
    compileSdk = 35
    ndkVersion = "27.2.12479018"

    defaultConfig {
        applicationId = "com.narutostorm.cm"
        minSdk = 29
        targetSdk = 35
        versionCode = 1
        versionName = "0.1.0-launcher"
        ndk { abiFilters += listOf("arm64-v8a") }
        buildConfigField("boolean", "HAS_OFFICIAL_ARTWORK", hasBranding.toString())
        externalNativeBuild {
            cmake {
                arguments += listOf("-DANDROID_STL=c++_static", "-DBUILD_SHARED_LIBS=OFF")
            }
        }
    }

    signingConfigs {
        create("shared") {
            if (keystoreProps.exists()) {
                val p = Properties().apply { keystoreProps.inputStream().use { load(it) } }
                storeFile = rootProject.file(p.getProperty("storeFile"))
                storePassword = p.getProperty("storePassword")
                keyAlias = p.getProperty("keyAlias")
                keyPassword = p.getProperty("keyPassword")
            } else {
                storeFile = file("keystore/nscm-dev.jks")
                storePassword = "nscm-dev-key"
                keyAlias = "nscm-dev"
                keyPassword = "nscm-dev-key"
            }
        }
    }

    buildTypes {
        debug {
            signingConfig = signingConfigs.getByName("shared")
            applicationIdSuffix = ""
        }
        release {
            signingConfig = signingConfigs.getByName("shared")
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
        }
    }

    sourceSets["main"].res.srcDir(if (hasBranding) "src/branding/res" else "src/placeholder/res")

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    packaging {
        // libadrenotools wajib: hook harus berada di nativeLibraryDir (diekstrak).
        jniLibs.useLegacyPackaging = true
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
    buildFeatures {
        compose = true
        buildConfig = true
    }
    testOptions {
        unitTests.isReturnDefaultValues = true
        unitTests.isIncludeAndroidResources = true
        unitTests.all {
            // Robolectric mengunduh android-all sekali; gunakan mirror jika Maven Central membatasi.
            (project.findProperty("robolectricRepo") as String?)?.let { url -> it.systemProperty("robolectric.dependency.repo.url", url) }
            System.getenv("NSCM_SCREENS")?.let { d -> it.environment("NSCM_SCREENS", d) }
            it.maxHeapSize = "2g"
        }
    }
    lint {
        abortOnError = true
        checkReleaseBuilds = true
        disable += listOf("ExpiredTargetSdkVersion", "GradleDependency", "NewerVersionAvailable", "AndroidGradlePluginVersion")
    }
}

dependencies {
    val composeBom = platform("androidx.compose:compose-bom:2024.12.01")
    implementation(composeBom)
    implementation("androidx.core:core-ktx:1.15.0")
    implementation("androidx.activity:activity-compose:1.9.3")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.8.7")
    implementation("androidx.lifecycle:lifecycle-process:2.8.7")
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.foundation:foundation")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-extended")
    implementation("androidx.compose.ui:ui-tooling-preview")
    implementation("org.jetbrains.kotlinx:kotlinx-serialization-json:1.7.3")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.9.0")
    debugImplementation("androidx.compose.ui:ui-tooling")

    testImplementation("junit:junit:4.13.2")
    testImplementation("org.jetbrains.kotlinx:kotlinx-coroutines-test:1.9.0")
    // Uji layar Compose di JVM (Robolectric, grafis native) — tanpa emulator.
    testImplementation("org.robolectric:robolectric:4.14.1")
    testImplementation("androidx.test.ext:junit:1.2.1")
    testImplementation("androidx.compose.ui:ui-test-junit4")
    debugImplementation("androidx.compose.ui:ui-test-manifest")
}
