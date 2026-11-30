package rs.m14.iptv

import android.content.ComponentName
import android.content.Context
import android.media.tv.TvContract
import android.util.Log
import java.io.File
import java.util.UUID
import java.util.concurrent.Executors

/**
 * Process-wide owner of the native receiver handle (TR-08 registry entry). The C++ core performs all metadata retrieval,
 * caching and playback arbitration; this object only forwards commands, relays immutable events and projects the validated
 * snapshots into the TV Provider (TR-11). TIF sessions attach to it; releasing a session detaches the surface (stopping
 * presentation) but never touches metadata state.
 */
object ReceiverHost : NativeCallback {
    private const val TAG = "ReceiverHost"
    @Volatile private var handle = 0L
    private lateinit var appCtx: Context
    private val projector = Executors.newSingleThreadExecutor()   // serializes provider writes
    @Volatile var catalogue: Catalogue? = null; private set
    @Volatile var catalogueStale = false; private set
    @Volatile var channelIds: Map<String, Long> = emptyMap(); private set
    private val epgs = java.util.concurrent.ConcurrentHashMap<String, Pair<Epg, Boolean>>()
    @Volatile var metadataError: String = ""; private set
    @Volatile var session: IptvSession? = null

    fun interface Listener { fun onModelChanged(kind: String) }
    private val listeners = java.util.concurrent.CopyOnWriteArrayList<Listener>()
    fun addListener(l: Listener) { listeners.add(l) }
    fun removeListener(l: Listener) { listeners.remove(l) }

    fun inputId(ctx: Context): String = TvContract.buildInputId(ComponentName(ctx, IptvInputService::class.java))
    fun epg(serviceId: String): Epg? = epgs[serviceId]?.first?.takeIf { it.instance == catalogue?.instance }

    @Synchronized fun ensure(ctx: Context): Long {
        if (handle != 0L) return handle
        appCtx = ctx.applicationContext
        NativeBridge.initGst(appCtx)
        handle = NativeBridge.nativeCreate(this, Settings.metadataBase(appCtx), File(appCtx.filesDir, "m14.sqlite3").path,
            UUID.randomUUID().toString().replace("-", "").take(8), Settings.softwareDecoders(appCtx))
        Log.i(TAG, "native receiver created handle=$handle")
        return handle
    }

    private fun h() = handle
    fun tune(serviceId: String) { if (h() != 0L) NativeBridge.nativeTune(h(), serviceId) }
    fun rewind(steps: Int) { if (h() != 0L) NativeBridge.nativeRewind(h(), steps) }
    fun selectQuality(q: Int) { if (h() != 0L) NativeBridge.nativeSelectQuality(h(), q) }
    fun goLive() { if (h() != 0L) NativeBridge.nativeGoLive(h()) }
    fun setVolume(v: Float) { if (h() != 0L) NativeBridge.nativeSetVolume(h(), v) }
    fun setMuted(m: Boolean) { if (h() != 0L) NativeBridge.nativeSetMuted(h(), m) }
    fun setFrameworkGain(g: Float) { if (h() != 0L) NativeBridge.nativeSetFrameworkGain(h(), g) }
    fun retryMetadata() { if (h() != 0L) NativeBridge.nativeRetryMetadata(h()) }
    fun requestGuide() { if (h() != 0L) NativeBridge.nativeRequestGuide(h()) }
    fun setSurface(s: android.view.Surface?) { if (h() != 0L) NativeBridge.nativeSetSurface(h(), s) }

    // ---- NativeCallback (control executor thread) ----
    override fun onSnapshot(json: String) {
        val s = try { PlaybackSnapshot.parse(json) } catch (e: Exception) { return }
        SessionBridge.publish(s)
        session?.onSnapshot(s)
    }

    override fun onCatalogue(json: String, stale: Boolean) {
        val c = try { Models.catalogue(json) } catch (e: Exception) { Log.e(TAG, "catalogue event: ${e.message}"); return }
        catalogue = c; catalogueStale = stale
        projector.execute {
            try {
                channelIds = ProviderProjector.syncChannels(appCtx, inputId(appCtx), c.services)   // reconcile by stable key
                Log.i(TAG, "channels projected: ${channelIds.size}")
            } catch (e: Exception) { Log.e(TAG, "channel projection failed: ${e.message}") }
            listeners.forEach { it.onModelChanged("catalogue") }
        }
    }

    override fun onEpg(serviceId: String, json: String, stale: Boolean) {
        val e = try { Models.epg(serviceId, json) } catch (ex: Exception) { Log.e(TAG, "epg event: ${ex.message}"); return }
        epgs[serviceId] = e to stale
        listeners.forEach { it.onModelChanged("epg:$serviceId") }
        projector.execute {
            channelIds[serviceId]?.let { ch -> try { ProviderProjector.syncPrograms(appCtx, ch, e) } catch (ex: Exception) { Log.e(TAG, "program projection failed: ${ex.message}") } }
        }
    }

    override fun onMetadataStatus(json: String) {
        metadataError = org.json.JSONObject(json).optString("error", "")
        listeners.forEach { it.onModelChanged("status") }
    }

    override fun onPsi(json: String) { SessionBridge.psiJson = json; Log.i("PSI", json) }
    override fun onTrace(line: String) { /* also mirrored to logcat tag M14TRACE by the native sink */ }
}
