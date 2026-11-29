import com.android.build.gradle.internal.api.ApkVariantOutputImpl
import com.launchers_plugin.renderer.buildscript.RendererConfig
import com.launchers_plugin.renderer.buildscript.buildEnvs
import com.launchers_plugin.renderer.buildscript.buildJsonValue
import com.launchers_plugin.renderer.buildscript.legacyManifest
import com.launchers_plugin.renderer.buildscript.nativePath
import com.launchers_plugin.renderer.buildscript.renderer

buildscript {
    repositories {
        maven("https://jitpack.io")
    }
    dependencies {
        classpath("com.github.ZalithLauncher.RendererPlugin-v2:dsl:1.0-alpha6")
    }
}

plugins {
    id("com.android.application")
}

apply(plugin = "com.launchers_plugin.renderer.dsl")

fun Project.mobileGlAbiFilters(): List<String> {
    val abiList = (findProperty("mobilegl.abis") ?: System.getenv("MOBILEGL_ABIS") ?: "arm64-v8a").toString()
    return if (abiList.equals("all", ignoreCase = true)) {
        listOf("arm64-v8a", "x86_64")
    } else {
        abiList.split(',').map(String::trim).filter(String::isNotEmpty)
    }
}

fun Project.mobileGlCmakeCompilerLauncher(): String =
    (findProperty("mobilegl.cmakeCompilerLauncher") ?: System.getenv("MOBILEGL_CMAKE_COMPILER_LAUNCHER") ?: "").toString().trim()

// Match the native module's two switches, including INPROC implying the parent
// option. A D/P plugin must ask its launcher to select the transport at runtime;
// compiling MG_Remote alone leaves ConfigLoader's default on monolith. The native module
// builds the split shape by default in a standalone build (it carries the render server),
// so this is only the opt-in for the launcher-selected in-process TRANSPORT: unset, the
// plugin still runs monolith.
fun Project.mobileGlDisaggregatedEnabled(): Boolean {
    fun enabled(value: Any?): Boolean = value?.toString()?.trim()?.uppercase().orEmpty() in setOf("1", "ON", "YES", "TRUE", "Y")
    return enabled(findProperty("mobilegl.buildDisaggregated") ?: System.getenv("MOBILEGL_BUILD_DISAGGREGATED")) ||
        enabled(findProperty("mobilegl.buildDisaggregatedInproc") ?: System.getenv("MOBILEGL_BUILD_DISAGGREGATED_INPROC"))
}

// Optional application-id suffix, so a development build can sit next to an
// already-installed plugin instead of having to replace it - a differently
// signed APK cannot upgrade one in place, and uninstalling costs the user their
// plugin settings and the launcher's binding to it.
fun Project.mobileGlApplicationIdSuffix(): String =
    (findProperty("mobilegl.applicationIdSuffix") ?: "").toString().trim()

// The Android API level of the build (the library's build.gradle reads the same property). Above
// the shipped 26 the APK is a separate artifact: it gets an ".apiNN" id suffix and "-apiNN" version
// suffix unless an explicit application-id suffix is given, so both installs can coexist.
fun Project.mobileGlAndroidApi(): Int =
    (findProperty("mobilegl.androidApi") ?: System.getenv("MOBILEGL_ANDROID_API") ?: "26").toString().trim().toInt()

fun Project.runGit(vararg arguments: String): String? = runCatching {
    ProcessBuilder("git", *arguments)
        .directory(rootDir)
        .redirectErrorStream(true)
        .start()
        .let { process ->
            val output = process.inputStream.bufferedReader().use { it.readText().trim() }
            output.takeIf { process.waitFor() == 0 && it.isNotEmpty() }
        }
}.getOrNull()

val signingStoreFile = file("../keystore.jks")
val signingStorePassword = System.getenv("SIGNING_STORE_PASSWORD")
val signingKeyAlias = System.getenv("SIGNING_KEY_ALIAS")
val signingKeyPassword = System.getenv("SIGNING_KEY_PASSWORD")
val releaseSigningReady = signingStoreFile.exists()
    && !signingStorePassword.isNullOrEmpty()
    && !signingKeyAlias.isNullOrEmpty()
    && !signingKeyPassword.isNullOrEmpty()
val debuggableRelease = (findProperty("mobilegl.debuggableRelease") ?: "false").toString().toBoolean()

val mobileGlVersionMajor = 26
val mobileGlVersionMinor = 11
val mobileGlGitShortHash = runGit("rev-parse", "--short=7", "HEAD") ?: "nogit"
val mobileGlMonthlyRevision = runGit(
    "rev-list",
    "--count",
    "--since=${String.format("%d-%02d-01T00:00:00", 2000 + mobileGlVersionMajor, mobileGlVersionMinor)}",
    "HEAD",
)?.toIntOrNull() ?: 0
val mobileGlApkSuffix = (findProperty("mobilegl.apkSuffix") ?: System.getenv("MOBILEGL_APK_SUFFIX") ?: mobileGlGitShortHash)
    .toString()
    .ifBlank { "nogit" }
val mobileGlDisaggregated = mobileGlDisaggregatedEnabled()

val pluginRendererConfig = buildJsonValue {
    renderer(
        displayName = "MobileGL",
        rendererId = "opengles3",
        rendererGLPath = nativePath("libMobileGL.so"),
        rendererEGLPath = nativePath("libMobileGL.so"),
        dlopenLibPaths = emptyList(),
        env = buildEnvs {
            normal("LIBGL_ES", "3")
            if (mobileGlDisaggregated) normal("MOBILEGL_TRANSPORT", "inproc")
            selectable(
                key = "MOBILEGL_BACKEND_TYPE",
                title = RendererConfig.MetaString("mobilegl_backend_type_title"),
                items = RendererConfig.EnvItems("DirectGLES", listOf("DirectVulkan")),
            )
            toggleable("MOBILEGL_DISABLE_TIMERQUERY", "1", false, RendererConfig.MetaString("mobilegl_disable_timerquery_title"))
            selectable(
                key = "MOBILEGL_SUBGROUP_EMULATION",
                title = RendererConfig.MetaString("mobilegl_subgroup_emulation_title"),
                items = RendererConfig.EnvItems("Auto", listOf("ForceOn", "ForceOff")),
            )
            toggleable("MOBILEGL_MAGMA_R11G11B10F_FALLBACK", "1", false, RendererConfig.MetaString("mobilegl_magma_r11g11b10f_fallback_title"))
            customizable("MOBILEGL_FRAMES_IN_FLIGHT", "3", RendererConfig.MetaString("mobilegl_frames_inflight_title"))
            toggleable("MOBILEGL_ESPRYT_AVOID_SAMPLER_MIPMAP_MIN_FILTER", "1", false, RendererConfig.MetaString("mobilegl_avoid_sampler_mipmap_min_filter_title"))
            toggleable("MOBILEGL_COHERENT_AS_FLUSH", "1", false, RendererConfig.MetaString("mobilegl_coherent_as_flush_title"))
            toggleable("MOBILEGL_RELAXED_SEMANTICS", "1", false, RendererConfig.MetaString("mobilegl_relaxed_semantics_title"))
            toggleable("MOBILEGL_ESPRYT_USE_ANGLE", "1", false, RendererConfig.MetaString("mobilegl_use_angle_title"))
        },
        minMCVer = null,
        maxMCVer = null,
    )
}

val environmentSources = fileTree("../../MobileGL") {
    include("**/*.cpp", "**/*.h", "**/*.inc", "**/*.hpp", "**/*.c")
    exclude("MG_Test/**", "MG_IntegrationTest/**", "MG_Benchmark/**")
}
val environmentAssets = layout.buildDirectory.dir("generated/testEnvironment/assets")
val generateTestEnvironment = tasks.register("generateTestEnvironment") {
    inputs.files(environmentSources)
    outputs.dir(environmentAssets)
    doLast {
        val names = sortedSetOf("LIBGL_ES", "POJAV_RENDERER", "VK_ICD_FILENAMES", "VK_DRIVER_FILES", "VK_LAYER_PATH")
        val types = mutableMapOf<String, String>()
        val name = Regex(""""(MOBILEGL_[A-Z0-9_]+)"""")
        val query = Regex("""QueryEnv(Flag|QuirkOverride|Uint32|MultiDrawMode|GLESMultiDrawMode)\s*\(\s*"(MOBILEGL_[A-Z0-9_]+)"""")
        val choices = mapOf(
            "Flag" to "Off=0|On=1",
            "QuirkOverride" to "Auto|ForceOn|ForceOff",
            "Uint32" to "number",
            "MultiDrawMode" to "auto|ext|indirect|unroll",
            "GLESMultiDrawMode" to "auto|ext|multiindirect|indirect|basevertex|drawelements|compute",
        )
        environmentSources.forEach { source ->
            val text = source.readText()
            name.findAll(text).forEach { names.add(it.groupValues[1]) }
            query.findAll(text).forEach { types[it.groupValues[2]] = choices.getValue(it.groupValues[1]) }
        }
        types.putAll(mapOf(
            "MOBILEGL_BACKEND_TYPE" to "DirectGLES|DirectVulkan",
            "MOBILEGL_TRANSPORT" to "monolith|inproc|spawn",
            "MOBILEGL_IPC_DATA" to "auto|shm|stream",
            "MOBILEGL_IPC_SURFACE" to "offscreen|server",
            "MOBILEGL_IPC_RECOVER" to choices.getValue("Flag"),
            "MOBILEGL_FPS_LOG" to choices.getValue("Flag"),
            "MOBILEGL_ES_CONTEXT_IDENTITY" to choices.getValue("Flag"),
        ))
        names.remove("MOBILEGL_TEST_BACKEND_ENV_PRIORITY")
        val asset = environmentAssets.get().file("test-environment.tsv").asFile
        asset.parentFile.mkdirs()
        asset.writeText(names.joinToString("\n", postfix = "\n") { "$it\t${types[it].orEmpty()}" })
    }
}
tasks.named("preBuild").configure { dependsOn(generateTestEnvironment) }

android {
    sourceSets.getByName("main").assets.srcDir(environmentAssets)
    namespace = "top.mobilegl.plugin"
    compileSdk = 34
    ndkVersion = "27.3.13750724"

    defaultConfig {
        applicationId = "top.mobilegl.plugin"
        val androidApi = mobileGlAndroidApi()
        val idSuffix = mobileGlApplicationIdSuffix().ifEmpty { if (androidApi > 26) ".api$androidApi" else "" }
        idSuffix.takeIf { it.isNotEmpty() }?.let { applicationIdSuffix = it }
        if (androidApi > 26) versionNameSuffix = "-api$androidApi"
        minSdk = androidApi
        targetSdk = 34
        versionCode = mobileGlVersionMajor * 1_000_000 + mobileGlVersionMinor * 10_000 + mobileGlMonthlyRevision
        versionName = "%d.%02d.%s".format(mobileGlVersionMajor, mobileGlVersionMinor, mobileGlGitShortHash)
        resValue("string", "config", pluginRendererConfig)

        manifestPlaceholders.putAll(legacyManifest {
            displayName = "MobileGL"
            rendererName = "MobileGL"
            rendererLib = "libMobileGL.so"
            eglLib = "/libMobileGL.so"
            minMCVer = ""
            maxMCVer = ""
            boatEnv {
                put("LIBGL_ES", "3")
                put("POJAV_RENDERER", "opengles3")
                put("MOBILEGL_BACKEND_TYPE", "DirectGLES")
                if (mobileGlDisaggregated) put("MOBILEGL_TRANSPORT", "inproc")
            }
            pojavEnv {
                put("LIBGL_ES", "3")
                put("POJAV_RENDERER", "opengles3")
                put("MOBILEGL_BACKEND_TYPE", "DirectGLES")
                if (mobileGlDisaggregated) put("MOBILEGL_TRANSPORT", "inproc")
            }
        })
        manifestPlaceholders["appLabel"] = "MobileGL"

        ndk {
            abiFilters += mobileGlAbiFilters()
        }
        externalNativeBuild {
            cmake {
                mobileGlCmakeCompilerLauncher().takeIf(String::isNotEmpty)?.let { compilerLauncher ->
                    arguments += listOf(
                        "-DCMAKE_C_COMPILER_LAUNCHER=$compilerLauncher",
                        "-DCMAKE_CXX_COMPILER_LAUNCHER=$compilerLauncher",
                    )
                }
            }
        }
    }

    buildFeatures {
        resValues = true
        // P11 B1: ExternalClientHelper's default --server is BuildConfig.APPLICATION_ID - the package of
        // the very APK an app_process loaded it from (flavour and id suffix included).
        buildConfig = true
    }

    flavorDimensions += "profile"
    productFlavors {
        create("plugin") {
            dimension = "profile"
            // The shipped renderer plugin keeps its render-server components private; the
            // screen and NavBar start them from inside the app.
            manifestPlaceholders["serverComponentsExported"] = "false"
        }
        create("trace") {
            dimension = "profile"
            applicationIdSuffix = ".trace"
            versionNameSuffix = "-trace"
            // Debuggable dev APK: adb (tcp_device_server.py, the CI TCP lane) starts the
            // server components directly by explicit component name.
            manifestPlaceholders["serverComponentsExported"] = "true"
            // P11 B1 (gate tooling): -Pmobilegl.packageRetraceExe=ON packages the adb-shell retrace CLI
            // (tools/trace_replay) as nativeLibraryDir/libMobileGLRetrace.so, so an app - the external
            // client of the B1 device gate - can exec it (targetSdk 34 forbids exec anywhere else).
            val packageRetraceExe = (findProperty("mobilegl.packageRetraceExe") ?: "OFF").toString()
            externalNativeBuild {
                cmake {
                    arguments += "-DMOBILEGL_PACKAGE_RETRACE_EXE=$packageRetraceExe"
                }
            }
        }
    }

    if (releaseSigningReady) {
        signingConfigs {
            create("release") {
                storeFile = signingStoreFile
                storePassword = signingStorePassword
                keyAlias = signingKeyAlias
                keyPassword = signingKeyPassword
            }
        }
    }

    buildTypes {
        getByName("release") {
            isDebuggable = debuggableRelease
            isMinifyEnabled = false
            if (releaseSigningReady) {
                signingConfig = signingConfigs.getByName("release")
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/trace/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    packaging {
        jniLibs {
            useLegacyPackaging = true
            excludes += "**/libSPIRV-Tools-shared.so"
        }
    }
}

android.applicationVariants.configureEach {
    outputs.configureEach {
        (this as ApkVariantOutputImpl).outputFileName = when (flavorName) {
            "plugin" -> "MobileGL-plugin-release-$mobileGlApkSuffix.apk"
            "trace" -> "MobileGL-plugin-trace-release-$mobileGlApkSuffix.apk"
            else -> outputFileName
        }
    }
}

dependencies {
    implementation(project(":MobileGL"))
}
