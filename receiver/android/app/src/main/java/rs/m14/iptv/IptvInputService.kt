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
import java.net.HttpURLConnection
import java.net.URL
import org.json.JSONObject

class IptvInputService : TvInputService() {
    override fun onCreateSession(inputId: String): Session = IptvSession(this, inputId)
}

/**
 * TIF session: framework callbacks only. onTune returns acceptance and queues a native command;
 * availability is reported to TIF only after the native core confirms actual presentation (FR-11.07).
 */
class IptvSession(private val ctx: Context, private val inputId: String) : TvInputService.Session(ctx), NativeCallback {
    private val tag = "IptvSession"
    private val main = Handler(Looper.getMainLooper())
    private val repo = MetadataRepository(ctx)
    private var handle = 0L
    private var frameworkGain = 1f
    private var volume = 0.7f
    private var muted = false
    @Volatile private var released = false
    private var lastGen = -1L
    private var lastStable = false
    private var clockThread: Thread? = null

    init {
        val cat = repo.cachedCatalogue()
        // advertised rtspUri is the playable prefix base already: "<host>/v1/play/<svc>/<quality>"
        val sb = StringBuilder()
        cat?.services?.forEach { s -> s.variants.forEach { v -> sb.append("${s.id}/${v.id}=${v.rtspUri}\n") } }
        NativeBridge.initGst(ctx)
        handle = NativeBridge.create(this, sb.toString(), Settings.anchorBase(ctx))
        if (cat != null) NativeBridge.setCatalogue(handle, cat.services.map { it.id }.toTypedArray(), cat.services.map { it.number }.toIntArray())
        applyGain()
        startClockSampler()
        Log.i(tag, "session created handle=$handle services=${cat?.services?.size}")
    }

    private fun applyGain() { if (handle != 0L) NativeBridge.setVolume(handle, volume * frameworkGain, muted) }

    /** TR-16: sample the authoritative clock every 10 s; discard samples with RTT > 500 ms. */
    private fun startClockSampler() {
        clockThread = Thread {
            while (!released) {
                try {
                    val t0 = System.nanoTime()
                    val c = URL(Settings.metadataBase(ctx) + "/v1/clock").openConnection() as HttpURLConnection
                    c.connectTimeout = 2000; c.readTimeout = 2000
                    val body = c.inputStream.bufferedReader().readText(); c.disconnect()
                    val rttUs = (System.nanoTime() - t0) / 1000
                    if (rttUs <= 500_000) {
                        val live = JSONObject(body).getLong("livePositionUs")
                        if (!released && handle != 0L) NativeBridge.setLiveAnchor(handle, live, rttUs / 2)
                    }
                } catch (e: Exception) { Log.w(tag, "clock sample failed: ${e.message}") }
                try { Thread.sleep(10_000) } catch (_: InterruptedException) { return@Thread }
            }
        }.also { it.isDaemon = true; it.start() }
    }

    override fun onTune(channelUri: Uri): Boolean {
        val id = ProviderProjector.serviceIdOf(ctx, channelUri) ?: return false
        Log.i(tag, "tune $channelUri -> $id")
        notifyVideoUnavailable(TvInputManager.VIDEO_UNAVAILABLE_REASON_TUNING)
        NativeBridge.tune(handle, id)
        return true
    }

    override fun onSetSurface(surface: Surface?): Boolean {
        Log.i(tag, "surface=$surface")
        if (handle != 0L) NativeBridge.setSurface(handle, surface)
        return true
    }

    override fun onSetStreamVolume(v: Float) { frameworkGain = v; applyGain() }
    override fun onSetCaptionEnabled(enabled: Boolean) {}

    override fun onAppPrivateCommand(action: String, data: Bundle?) {
        if (handle == 0L) return
        when (action) {
            SessionBridge.ACTION_REWIND -> NativeBridge.rewind(handle, data?.getInt("steps") ?: return)
            SessionBridge.ACTION_QUALITY -> NativeBridge.selectQuality(handle, data?.getInt("quality") ?: return)
            SessionBridge.ACTION_GO_LIVE -> NativeBridge.goLive(handle)
            SessionBridge.ACTION_VOLUME -> { volume = data?.getFloat("volume") ?: volume; muted = data?.getBoolean("muted") ?: muted; applyGain() }
        }
    }

    override fun onRelease() {
        released = true
        clockThread?.interrupt()
        val h = handle; handle = 0L
        if (h != 0L) Thread { NativeBridge.release(h) }.start()  // bounded drain off the UI thread
        Log.i(tag, "released")
    }

    // ---- native callbacks (arrive on the control thread) ----
    override fun onSnapshot(json: String) {
        if (released) return
        val s = try { PlaybackSnapshot.parse(json) } catch (e: Exception) { return }
        SessionBridge.publish(s)
        main.post {
            if (released) return@post
            if (s.stable && (!lastStable || s.generation != lastGen)) { Log.i("M14EVT", "presented gen=${s.generation} mode=${s.mode} quality=${s.quality} svc=${s.active}"); notifyVideoAvailable() }
            else if (!s.stable && lastStable) notifyVideoUnavailable(
                if (s.state == "unavailable") TvInputManager.VIDEO_UNAVAILABLE_REASON_UNKNOWN else TvInputManager.VIDEO_UNAVAILABLE_REASON_TUNING)
            else if (s.state == "unavailable") notifyVideoUnavailable(TvInputManager.VIDEO_UNAVAILABLE_REASON_UNKNOWN)
            lastStable = s.stable; lastGen = s.generation
        }
    }
    override fun onLog(line: String) { Log.i(tag, line) }
    override fun onPsi(json: String) { SessionBridge.psiJson = json; Log.i("PSI", json) }
}
