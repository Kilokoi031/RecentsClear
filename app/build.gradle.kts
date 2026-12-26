plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.compose)
}

android {
    namespace = "com.kilokoi.recentsclear"
    compileSdk {
        version = release(37) { minorApiLevel = 2 }
    }

    defaultConfig {
        applicationId = "com.kilokoi.recentsclear"
        minSdk = 35
        targetSdk = 37
        versionCode = 2
        versionName = "1.1.0"
        ndk {
            // The native patcher only supports arm64 (com.miui.home's libapp.so).
            abiFilters += "arm64-v8a"
        }
    }

    signingConfigs {
        // The release keystore is deliberately NOT committed (see .gitignore) — a private
        // signing key must never live in a public repo. When it is absent, fall back to
        // the debug key so a fresh clone still builds an installable APK.
        if (file("recentsclear.jks").exists()) {
            create("release") {
                storeFile = file("recentsclear.jks")
                storePassword = "recentsclear"
                keyAlias = "recentsclear"
                keyPassword = "recentsclear"
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            signingConfig = signingConfigs.findByName("release")
                ?: signingConfigs.getByName("debug")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    packaging {
        jniLibs {
            // Keep librecentsclear.so stored uncompressed so LSPosed can load it straight
            // from the APK without extraction.
            useLegacyPackaging = false
        }
        resources {
            excludes += setOf("META-INF/*.version", "META-INF/*.kotlin_module")
        }
    }
}

dependencies {
    // Modern Xposed API (LSPosed). Provided by the framework at runtime; never bundled.
    compileOnly("io.github.libxposed:api:102.0.0")

    implementation(platform(libs.androidx.compose.bom))
    implementation(libs.androidx.activity.compose)
    implementation(libs.androidx.compose.ui)
    implementation(libs.androidx.compose.ui.graphics)
    implementation(libs.androidx.compose.foundation)
    implementation(libs.androidx.core.ktx)

    implementation(libs.miuix.core)
    implementation(libs.miuix.ui)
    implementation(libs.miuix.material)
    implementation(libs.miuix.icons.symbol)
    implementation(libs.miuix.preference)
}
