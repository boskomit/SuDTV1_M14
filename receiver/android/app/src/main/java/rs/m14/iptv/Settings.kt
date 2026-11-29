package rs.m14.iptv

import android.content.Context

/** Production-side endpoints (NFR-33). Defaults target the emulator host alias; override via prefs "m14". */
object Settings {
    const val DEFAULT_METADATA = "http://10.0.2.2:8080"
    const val DEFAULT_ANCHOR = "http://10.0.2.2:8081"
    fun metadataBase(c: Context): String = c.getSharedPreferences("m14", 0).getString("metadataBase", DEFAULT_METADATA)!!
    fun anchorBase(c: Context): String = c.getSharedPreferences("m14", 0).getString("anchorBase", DEFAULT_ANCHOR)!!
}
