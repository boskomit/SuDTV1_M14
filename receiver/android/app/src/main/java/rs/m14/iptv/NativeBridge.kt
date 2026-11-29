package rs.m14.iptv

import android.view.Surface

/** Callback target for native events; methods are looked up by name from JNI (immutable JSON strings). */
interface NativeCallback {
    fun onSnapshot(json: String)
    fun onLog(line: String)
    fun onPsi(json: String)
}

object NativeBridge {
    init { System.loadLibrary("m14jni") }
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
