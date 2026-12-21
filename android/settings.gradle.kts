pluginManagement {
    repositories {
        google()
        mavenCentral()
    }
    // spotless publishes its plugin marker only to the plugin portal, which
    // now and then answers that it does not exist; the plugin itself is on
    // maven central
    resolutionStrategy {
        eachPlugin {
            if (requested.id.id == "com.diffplug.spotless") {
                useModule("com.diffplug.spotless:spotless-plugin-gradle:${requested.version}")
            }
        }
    }
}

dependencyResolutionManagement {
    repositoriesMode = RepositoriesMode.FAIL_ON_PROJECT_REPOS
    repositories {
        google()
        mavenCentral()
    }
}

// also the maven artifactId of the AAR
rootProject.name = "odr-core-android"
