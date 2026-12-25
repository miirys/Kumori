plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

// A throwaway test: can a USB Bluetooth adapter on an Android box pair with a Siri Remote and
// hear its microphone? It isn't part of Kumori or Kumori Link and isn't released.
android {
    namespace = "app.kumori.remotetest"
    compileSdk = 35

    defaultConfig {
        applicationId = "app.kumori.remotetest"
        minSdk = 28
        targetSdk = 34
        versionCode = 1
        versionName = "0.1"
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
    signingConfigs {
        create("release") {
            storeFile = file("../app/release.jks")
            storePassword = System.getenv("KUMORI_KEYSTORE_PASSWORD") ?: "gsC0D80K3hH8EkUCTqGTp71U"
            keyAlias = "kumori"
            keyPassword = storePassword
        }
    }
    buildTypes { release { signingConfig = signingConfigs.getByName("release") } }
    testOptions.unitTests.isIncludeAndroidResources = true
    testOptions.unitTests.all { test ->
        test.systemProperty("robolectric.dependency.repo.url", "https://maven-central.storage-download.googleapis.com/maven2")
        listOf("adapter", "out").forEach { name -> System.getProperty(name)?.let { test.systemProperty(name, it) } }
    }
}

dependencies {
    testImplementation("junit:junit:4.13.2")
    testImplementation("org.robolectric:robolectric:4.14.1")
}
