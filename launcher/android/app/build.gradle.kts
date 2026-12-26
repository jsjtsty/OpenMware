import org.jetbrains.kotlin.gradle.dsl.JvmTarget

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "org.openmware.app"
    compileSdk {
        version = release(37) {
            minorApiLevel = 2
        }
    }

    defaultConfig {
        applicationId = "org.openmware.app"
        minSdk = 26
        targetSdk = 35
        versionCode = 5
        versionName = "0.3.2"
        ndk { abiFilters += "arm64-v8a" }
    }

    sourceSets {
        getByName("main") {
            // sdl-java: SDL's Java classes, copied from the SDL source CMake fetched (matches libSDL3.so exactly).
            // jniLibs / assets: libmain.so, libSDL3.so, FFmpeg's libraries, the SPIR-V shaders, licence texts.
            // All three are filled by launcher/android/prepare_native.sh.
            java.srcDirs("src/main/java", "src/sdl-java")
            jniLibs.srcDirs("src/main/jniLibs")
            assets.srcDirs("src/main/assets")
        }
    }

    buildFeatures { compose = true }

    packaging {
        jniLibs { useLegacyPackaging = false }
    }

    // A fixed key from the environment (CI: GitHub secrets) so every build is signed alike and installs over the previous one.
    // Without it the default debug key is used, which Gradle generates per machine (a fresh CI runner gets a new one every time).
    val keystorePath = System.getenv("OMW_KEYSTORE_FILE")
    val fixedKey = if (!keystorePath.isNullOrEmpty()) signingConfigs.create("fixed") {
        storeFile = file(keystorePath)
        storePassword = System.getenv("OMW_KEYSTORE_PASSWORD")
        keyAlias = System.getenv("OMW_KEY_ALIAS")
        keyPassword = System.getenv("OMW_KEY_PASSWORD").takeUnless { it.isNullOrEmpty() } ?: System.getenv("OMW_KEYSTORE_PASSWORD")
    } else null

    buildTypes {
        debug {
            if (fixedKey != null) signingConfig = fixedKey
        }
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            signingConfig = fixedKey ?: signingConfigs.getByName("debug")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

kotlin {
    compilerOptions {
        jvmTarget = JvmTarget.JVM_17
    }
}

dependencies {
    val composeBom = platform("androidx.compose:compose-bom:2026.12.00")
    implementation(composeBom)
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.ui:ui-tooling-preview")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-extended")
    implementation("androidx.activity:activity-compose:1.13.1")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.11.1")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.11.1")
    implementation("androidx.core:core-ktx:1.20.0")
    implementation("androidx.documentfile:documentfile:1.1.0")
    debugImplementation("androidx.compose.ui:ui-tooling")
}
