package rs.m14.iptv

import android.view.Surface
import org.freedesktop.gstreamer.GStreamer

/** Callback target for native events. All payloads are immutable JSON strings produced by the C++ core. */
interface NativeCallback {
    fun onSnapshot(json: String)
    fun onCatalogue(json: String, stale: Boolean)
    fun onEpg(serviceId: String, json: String, stale: Boolean)
    fun onMetadataStatus(json: String)
    fun onPsi(json: String)
    fun onTrace(line: String)
}

object NativeBridge {
    private var gstReady = false
    init { System.loadLibrary("gstreamer_android"); System.loadLibrary("m14jni") }

    /** Initializes the GStreamer Android runtime once (needs an application context). */
    @Synchronized fun initGst(ctx: android.content.Context) {
        if (gstReady) return
        GStreamer.init(ctx.applicationContext)
        gstReady = true
    }

    @JvmStatic external fun coreSelfTest(): String
    @JvmStatic external fun nativeCreate(cb: NativeCallback, metadataBase: String, dbPath: String, sessionToken: String, softwareDecoders: Boolean): Long
    @JvmStatic external fun nativeTune(h: Long, serviceId: String)
    @JvmStatic external fun nativeRewind(h: Long, steps: Int)
    @JvmStatic external fun nativeSelectQuality(h: Long, quality: Int)
    @JvmStatic external fun nativeGoLive(h: Long)
    @JvmStatic external fun nativeSetVolume(h: Long, volume: Float)
    @JvmStatic external fun nativeSetMuted(h: Long, muted: Boolean)
    @JvmStatic external fun nativeSetFrameworkGain(h: Long, gain: Float)
    @JvmStatic external fun nativeRetryMetadata(h: Long)
    @JvmStatic external fun nativeRequestGuide(h: Long)
    @JvmStatic external fun nativeSetSurface(h: Long, surface: Surface?)
    @JvmStatic external fun nativeRelease(h: Long)
}
