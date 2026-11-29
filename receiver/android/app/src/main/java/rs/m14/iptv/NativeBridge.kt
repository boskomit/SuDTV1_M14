package rs.m14.iptv

import android.view.Surface
import org.freedesktop.gstreamer.GStreamer

/** Callback target for native events; methods are looked up by name from JNI (immutable JSON strings). */
interface NativeCallback {
    fun onSnapshot(json: String)
    fun onLog(line: String)
    fun onPsi(json: String)
}

object NativeBridge {
    private var gstReady = false
    init { System.loadLibrary("gstreamer_android"); System.loadLibrary("m14jni") }
    /** Initializes the GStreamer Android runtime once (needs an application context). */
    @Synchronized fun initGst(ctx: android.content.Context) {
        if (gstReady) return
        try { android.system.Os.setenv("GST_DEBUG", "2,glcontext:4,glwindow:4,glimagesink:4", true) } catch (_: Exception) {}
        GStreamer.init(ctx.applicationContext)
        gstReady = true
    }
    @JvmStatic external fun coreSelfTest(): String
    @JvmStatic external fun create(cb: NativeCallback, rtspMap: String, anchorBase: String): Long
    @JvmStatic external fun setCatalogue(h: Long, ids: Array<String>, numbers: IntArray)
    @JvmStatic external fun setLiveAnchor(h: Long, liveUs: Long, ageUs: Long)
    @JvmStatic external fun tune(h: Long, serviceId: String)
    @JvmStatic external fun rewind(h: Long, steps: Int)
    @JvmStatic external fun selectQuality(h: Long, quality: Int)
    @JvmStatic external fun goLive(h: Long)
    @JvmStatic external fun setVolume(h: Long, volume: Float, muted: Boolean)
    @JvmStatic external fun setSurface(h: Long, surface: Surface?)
    @JvmStatic external fun release(h: Long)
}
