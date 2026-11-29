package rs.m14.iptv

import android.os.Bundle
import org.json.JSONObject

/** Immutable view of the native playback snapshot. */
data class PlaybackSnapshot(
    val state: String, val generation: Long, val active: String?, val quality: String?, val mode: String,
    val presentedUs: Long?, val delayUs: Long?, val error: Int, val notice: Int, val desired: String,
    val volume: Float = 0.7f, val muted: Boolean = false, val noticeSeq: Int = 0
) {
    val stable get() = state == "live" || state == "rewind"
    companion object {
        val EMPTY = PlaybackSnapshot("idle", 0, null, null, "live", null, null, 0, 0, "", 0.7f, false, 0)
        fun parse(json: String): PlaybackSnapshot {
            val j = JSONObject(json)
            fun nl(k: String) = if (j.isNull(k)) null else j.getLong(k)
            return PlaybackSnapshot(j.getString("state"), j.getLong("generation"),
                if (j.isNull("active")) null else j.getString("active"),
                if (j.isNull("quality")) null else j.getString("quality"),
                j.getString("mode"), nl("presentedUs"), nl("delayUs"), j.getInt("error"), j.getInt("notice"), j.getString("desired"),
                j.optDouble("volume", 0.7).toFloat(), j.optBoolean("muted", false), j.optInt("noticeSeq", 0))
        }
    }
}

/**
 * Same-app, explicitly scoped event bridge between the TIF session and the Live TV activity (TR-09).
 * Commands travel to the session through TvView.sendAppPrivateCommand; this object only carries
 * snapshots back (listeners must unregister in onStop/onDestroy).
 */
object SessionBridge {
    const val ACTION_REWIND = "rs.m14.iptv.REWIND"
    const val ACTION_QUALITY = "rs.m14.iptv.QUALITY"
    const val ACTION_GO_LIVE = "rs.m14.iptv.GO_LIVE"
    const val ACTION_VOLUME = "rs.m14.iptv.VOLUME"
    const val ACTION_MUTE = "rs.m14.iptv.MUTE"

    fun interface Listener { fun onSnapshot(s: PlaybackSnapshot) }
    private val listeners = java.util.concurrent.CopyOnWriteArrayList<Listener>()
    @Volatile var last: PlaybackSnapshot = PlaybackSnapshot.EMPTY; private set
    @Volatile var psiJson: String = ""

    fun register(l: Listener) { listeners.add(l); l.onSnapshot(last) }
    fun unregister(l: Listener) { listeners.remove(l) }
    fun publish(s: PlaybackSnapshot) { last = s; listeners.forEach { it.onSnapshot(s) } }

    fun rewindArgs(steps: Int) = Bundle().apply { putInt("steps", steps) }
    fun qualityArgs(q: Int) = Bundle().apply { putInt("quality", q) }
    fun volumeArgs(v: Float) = Bundle().apply { putFloat("volume", v) }
    fun muteArgs(m: Boolean) = Bundle().apply { putBoolean("muted", m) }
}
