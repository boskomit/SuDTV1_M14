package rs.m14.iptv

import android.content.Context

/** Production-side connection configuration, kept apart from viewer logic (NFR-33). Override via prefs "m14". */
object Settings {
    const val DEFAULT_METADATA = "http://10.0.2.2:8080"
    fun metadataBase(c: Context): String = c.getSharedPreferences("m14", 0).getString("metadataBase", DEFAULT_METADATA)!!
    /** TR-24: MediaCodec is preferred; decodebin falls back to libav (on the API 36 TV emulator image it selects avdec_h264, see evidence). */
    fun softwareDecoders(c: Context): Boolean = c.getSharedPreferences("m14", 0).getBoolean("softwareDecoders", false)
}
