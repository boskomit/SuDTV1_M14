package rs.m14.iptv

import android.content.Context
import android.media.tv.TvInputManager
import android.media.tv.TvInputService
import android.net.Uri
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.Surface

class IptvInputService : TvInputService() {
    override fun onCreateSession(inputId: String): Session = IptvSession(this, inputId)
}

/**
 * TIF session: framework callbacks only (TR-07). onTune returns acceptance and queues a native command; availability is
 * reported to TIF only after the native core confirms actual presentation (FR-11.07). Release detaches the surface so
 * delivery stops, and no callback reaches the framework afterwards.
 */
class IptvSession(private val ctx: Context, private val inputId: String) : TvInputService.Session(ctx) {
    private val tag = "IptvSession"
    private val main = Handler(Looper.getMainLooper())
    @Volatile private var released = false
    private var lastGen = -1L
    private var lastStable = false
    private var lastLogged = ""

    init {
        ReceiverHost.ensure(ctx)
        ReceiverHost.session = this
        Log.i(tag, "session created")
    }

    override fun onTune(channelUri: Uri): Boolean {
        val id = ProviderProjector.serviceIdOf(ctx, channelUri) ?: return false   // resolve through the owned provider rows
        Log.i(tag, "tune $channelUri -> $id")
        notifyVideoUnavailable(TvInputManager.VIDEO_UNAVAILABLE_REASON_TUNING)
        ReceiverHost.tune(id)
        return true
    }

    override fun onSetSurface(surface: Surface?): Boolean {
        Log.i(tag, "surface=$surface")
        ReceiverHost.setSurface(surface)
        return true
    }

    override fun onSetStreamVolume(v: Float) { ReceiverHost.setFrameworkGain(v) }   // mapped to the adapter; one canonical owner
    override fun onSetCaptionEnabled(enabled: Boolean) {}

    override fun onAppPrivateCommand(action: String, data: Bundle?) {
        when (action) {
            SessionBridge.ACTION_REWIND -> ReceiverHost.rewind(data?.getInt("steps") ?: return)
            SessionBridge.ACTION_QUALITY -> ReceiverHost.selectQuality(data?.getInt("quality") ?: return)
            SessionBridge.ACTION_GO_LIVE -> ReceiverHost.goLive()
            SessionBridge.ACTION_VOLUME -> ReceiverHost.setVolume(data?.getFloat("volume") ?: return)
            SessionBridge.ACTION_MUTE -> ReceiverHost.setMuted(data?.getBoolean("muted") ?: return)
        }
    }

    override fun onRelease() {
        released = true
        if (ReceiverHost.session === this) ReceiverHost.session = null
        ReceiverHost.setSurface(null)   // stops presentation and cancels pending success; delivery ends
        Log.i(tag, "released")
    }

    /** Called by the host with each native snapshot. */
    fun onSnapshot(s: PlaybackSnapshot) {
        if (released) return
        val key = "${s.state}/${s.generation}/${s.error}"
        if (key != lastLogged) { lastLogged = key; Log.i("M14STATE", "state=${s.state} gen=${s.generation} mode=${s.mode} quality=${s.quality} error=${s.error}") }
        main.post {
            if (released) return@post
            if (s.stable && (!lastStable || s.generation != lastGen)) { Log.i("M14EVT", "presented gen=${s.generation} mode=${s.mode} quality=${s.quality} svc=${s.active}"); notifyVideoAvailable() }
            else if (!s.stable && lastStable) notifyVideoUnavailable(
                if (s.state == "unavailable") TvInputManager.VIDEO_UNAVAILABLE_REASON_UNKNOWN else TvInputManager.VIDEO_UNAVAILABLE_REASON_TUNING)
            else if (s.state == "unavailable") notifyVideoUnavailable(TvInputManager.VIDEO_UNAVAILABLE_REASON_UNKNOWN)
            lastStable = s.stable; lastGen = s.generation
        }
    }
}
