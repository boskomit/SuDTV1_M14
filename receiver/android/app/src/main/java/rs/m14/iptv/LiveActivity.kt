package rs.m14.iptv

import android.content.ComponentName
import android.media.tv.TvContract
import android.media.tv.TvInputManager
import android.media.tv.TvView
import android.net.Uri
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.KeyEvent
import android.view.View
import android.widget.TextView
import android.app.Activity
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone
import kotlin.math.abs

/**
 * Project-owned Live TV activity (TR-05/09): a thin View/Presenter over TvView. It never plays media
 * itself; channel selection uses TvView.tune, other operations use namespaced private commands, and
 * every indicator is rendered from the native snapshot (success is never inferred from a key press).
 */
class LiveActivity : Activity(), SessionBridge.Listener {
    private enum class Ui { NORMAL, REWIND, LIST, GUIDE, QUALITY, INFO }

    private val tag = "LiveActivity"
    private val main = Handler(Looper.getMainLooper())
    private lateinit var tv: TvView
    private lateinit var inputId: String
    private lateinit var repo: MetadataRepository
    private var catalogue: Catalogue? = null
    private var channelIds: Map<String, Long> = emptyMap()
    private var snap = PlaybackSnapshot.EMPTY
    private var ui = Ui.NORMAL
    private var digits = StringBuilder()
    private var rewindSteps = 1
    private var dialogIndex = 0
    private var volume = 0.7f
    private var muted = false
    private var lastActive: String? = null
    private var delayText = ""
    private var qualityText = ""
    private var lastNotice = 0
    private var staleCatalogue = false
    private val hide = Runnable { }
    private val clearDigits = Runnable { digits.clear(); updateNumber() }
    private val hideInfo = Runnable { v(R.id.panelInfo).visibility = View.GONE; if (ui == Ui.INFO) ui = Ui.NORMAL }
    private val hideNotice = Runnable { v(R.id.txtNotice).visibility = View.GONE }

    private fun v(id: Int): View = findViewById(id)
    private fun t(id: Int): TextView = findViewById(id)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_live)
        tv = v(R.id.tvView) as TvView
        repo = MetadataRepository(this)
        inputId = TvContract.buildInputId(ComponentName(this, IptvInputService::class.java))
        tv.setCallback(object : TvView.TvInputCallback() {
            override fun onVideoAvailable(id: String) { Log.i(tag, "TIF video available") }
            override fun onVideoUnavailable(id: String, reason: Int) { Log.i(tag, "TIF video unavailable reason=$reason") }
        })
        Log.i(tag, NativeBridge.coreSelfTest() + " input=$inputId")
        updateHud()
        Thread { bootstrap() }.start()
    }

    override fun onStart() { super.onStart(); SessionBridge.register(this) }
    override fun onStop() { SessionBridge.unregister(this); super.onStop() }

    /** Startup: refresh catalogue (5 s deadline), keep last valid on failure, publish to provider, tune first service. */
    private fun bootstrap() {
        var cat = repo.refreshCatalogue()
        if (cat == null) { cat = repo.cachedCatalogue(); staleCatalogue = cat != null }
        if (cat == null) { main.post { showError("Service list unavailable. Check the network and press Enter to retry.") }; return }
        catalogue = cat
        try { channelIds = ProviderProjector.syncChannels(this, inputId, cat.services) }
        catch (e: Exception) { Log.e(tag, "provider sync failed: ${e.message}") }
        val first = cat.services.first()
        refreshEpgIfNeeded(first.id)
        main.post {
            Log.i(tag, "catalogue ${cat.services.size} services, channels=${channelIds.size}")
            tuneService(first.id)   // FR-02.08 first available service
            scheduleEpgRefresh()
        }
    }

    private fun refreshEpgIfNeeded(serviceId: String, force: Boolean = false) {
        if (!force && !repo.epgStale(serviceId)) return
        val epg = repo.refreshEpg(serviceId) ?: return
        val ch = channelIds[serviceId] ?: return
        try { ProviderProjector.syncPrograms(this, ch, epg) } catch (e: Exception) { Log.e(tag, "program sync failed: ${e.message}") }
    }

    private fun scheduleEpgRefresh() {
        main.postDelayed({
            snap.active?.let { id -> Thread { refreshEpgIfNeeded(id, true) }.start() }
            scheduleEpgRefresh()
        }, MetadataRepository.EPG_MAX_AGE_MS)
    }

    // ---- commands ----
    private fun tuneService(id: String) {
        val ch = channelIds[id] ?: run { Log.w(tag, "no channel for $id"); return }
        v(R.id.txtError).visibility = View.GONE
        Log.i("M14CMD", "zap $id")
        tv.tune(inputId, TvContract.buildChannelUri(ch))
    }
    private fun services() = catalogue?.services.orEmpty()
    private fun relative(dir: Int) {
        val s = services(); if (s.isEmpty()) return
        val ref = snap.desired.ifEmpty { snap.active ?: s.first().id }
        val i = s.indexOfFirst { it.id == ref }.coerceAtLeast(0)
        tuneService(s[(i + dir + s.size) % s.size].id)
    }
    private fun private_(action: String, b: Bundle? = null) {
        if (action != SessionBridge.ACTION_VOLUME) Log.i("M14CMD", action.substringAfterLast('.').lowercase())
        tv.sendAppPrivateCommand(action, b ?: Bundle())
    }

    // ---- snapshot rendering ----
    override fun onSnapshot(s: PlaybackSnapshot) { main.post { render(s) } }

    private fun render(s: PlaybackSnapshot) {
        snap = s
        if (s.stable) {
            delayText = if (s.mode == "live") "LIVE" else "-" + hms((s.delayUs ?: 0) / 1_000_000)
            qualityText = if (s.quality == "high") "High" else "Low"
            v(R.id.txtError).visibility = View.GONE
            if (s.active != lastActive) { lastActive = s.active; showInfo(s.active) ; s.active?.let { id -> Thread { refreshEpgIfNeeded(id) }.start() } }
        } else if (s.state == "unavailable") {
            showError(errorText(s.error))
        }
        if (s.notice != lastNotice) { lastNotice = s.notice; if (s.notice != 0) showNotice(if (s.notice == 1) "Start of available history reached" else "No earlier content available") }
        updateHud()
    }

    private fun updateHud() {
        t(R.id.txtDelay).text = if (snap.stable) delayText else if (snap.state == "idle") "" else "…"
        t(R.id.txtQuality).text = if (qualityText.isEmpty()) "" else "Quality: $qualityText"
        t(R.id.txtVolume).text = if (muted) "Muted" else "Vol ${(volume * 10).toInt()}/10"
    }
    private fun hms(sec: Long) = String.format(Locale.US, "%02d:%02d:%02d", sec / 3600, (sec / 60) % 60, sec % 60)
    private fun errorText(code: Int) = when (code) {
        1 -> "Playback did not start in time."
        2 -> "Playback failed."
        3 -> "Media stream was lost."
        4 -> "Could not restore the previous playback."
        else -> "Playback unavailable."
    } + "\nSpace: Go Live  •  Up/Down: change channel  •  L: service list"

    private fun showError(msg: String) { t(R.id.txtError).text = msg; v(R.id.txtError).visibility = View.VISIBLE }
    private fun showNotice(msg: String) { t(R.id.txtNotice).text = msg; v(R.id.txtNotice).visibility = View.VISIBLE; main.removeCallbacks(hideNotice); main.postDelayed(hideNotice, 2000) }

    private fun currentProgramme(serviceId: String): String? {
        val now = System.currentTimeMillis()
        return repo.cachedEpg(serviceId)?.programmes?.firstOrNull { now >= it.startUtcMs && now < it.endUtcMs }?.title
    }
    private fun showInfo(serviceId: String?) {
        val svc = services().firstOrNull { it.id == serviceId } ?: return
        val prog = currentProgramme(svc.id)
        t(R.id.txtInfo).text = "${svc.number}  ${svc.name}" + (if (prog != null) "  —  $prog" else "")
        v(R.id.panelInfo).visibility = View.VISIBLE
        main.removeCallbacks(hideInfo); main.postDelayed(hideInfo, 3000)
    }
    private fun updateNumber() { val n = t(R.id.txtNumber); n.text = digits.toString(); n.visibility = if (digits.isEmpty()) View.GONE else View.VISIBLE }

    // ---- dialogs ----
    private fun openDialog(mode: Ui) {
        ui = mode; dialogIndex = 0
        when (mode) {
            Ui.LIST -> dialogIndex = services().indexOfFirst { it.id == snap.active }.coerceAtLeast(0)
            Ui.QUALITY -> dialogIndex = if (snap.quality == "low") 1 else 0
            Ui.GUIDE -> dialogIndex = snap.active?.let { id -> val now = System.currentTimeMillis(); repo.cachedEpg(id)?.programmes?.indexOfFirst { now >= it.startUtcMs && now < it.endUtcMs } } ?: 0
            Ui.REWIND -> rewindSteps = 1
            else -> {}
        }
        renderDialog()
    }
    private fun closeDialog() { ui = Ui.NORMAL; v(R.id.panelDialog).visibility = View.GONE }
    private fun renderDialog() {
        val title: String; val body: String; val hint: String
        when (ui) {
            Ui.REWIND -> { title = "Rewind"; body = "Go back  ${hms(rewindSteps * 30L)}"; hint = "Left: +30 s   Right: −30 s   Enter: confirm   Esc: cancel" }
            Ui.QUALITY -> { title = "Quality"; body = listOf("High", "Low").mapIndexed { i, s -> (if (i == dialogIndex) "▶ " else "   ") + s + (if ((i == 0) == (snap.quality == "high")) "   (active)" else "") }.joinToString("\n"); hint = "Up/Down: choose   Enter: select   Esc: close" }
            Ui.LIST -> { title = "Services"; val s = services(); body = window(s.map { "${it.number}  ${it.name}" }); hint = "Up/Down: choose   Enter: tune   Esc: close" }
            Ui.GUIDE -> {
                val id = snap.active ?: snap.desired
                val svc = services().firstOrNull { it.id == id }
                val epg = repo.cachedEpg(id)
                val fmt = SimpleDateFormat("HH:mm:ss", Locale.US).apply { timeZone = TimeZone.getDefault() }
                title = "Guide — ${svc?.name ?: "?"}" + (if (epg != null && repo.epgStale(id)) " (stale)" else "")
                body = if (epg == null || epg.programmes.isEmpty()) "No schedule available" else window(epg.programmes.map { "${fmt.format(Date(it.startUtcMs))}–${fmt.format(Date(it.endUtcMs))}  ${it.title}" })
                hint = "Up/Down: scroll   Esc: close"
            }
            else -> return
        }
        t(R.id.txtDialogTitle).text = title; t(R.id.txtDialogBody).text = body; t(R.id.txtDialogHint).text = hint
        v(R.id.panelDialog).visibility = View.VISIBLE
    }
    private fun window(items: List<String>): String {
        if (items.isEmpty()) return ""
        dialogIndex = dialogIndex.coerceIn(0, items.size - 1)
        val from = (dialogIndex - 4).coerceAtLeast(0); val to = (from + 9).coerceAtMost(items.size)
        return (from until to).joinToString("\n") { (if (it == dialogIndex) "▶ " else "   ") + items[it] }
    }
    private fun dialogSize(): Int = when (ui) {
        Ui.LIST -> services().size
        Ui.QUALITY -> 2
        Ui.GUIDE -> repo.cachedEpg(snap.active ?: snap.desired)?.programmes?.size ?: 0
        else -> 0
    }

    // ---- keyboard (FR-04.05) ----
    override fun onKeyDown(keyCode: Int, e: KeyEvent): Boolean {
        val handled = if (ui == Ui.NORMAL || ui == Ui.INFO) normalKey(keyCode, e) else dialogKey(keyCode)
        return handled || super.onKeyDown(keyCode, e)
    }

    private fun normalKey(k: Int, e: KeyEvent): Boolean {
        when (k) {
            KeyEvent.KEYCODE_DPAD_UP -> relative(+1)
            KeyEvent.KEYCODE_DPAD_DOWN -> relative(-1)
            KeyEvent.KEYCODE_DPAD_RIGHT -> setVolume(volume + 0.1f)
            KeyEvent.KEYCODE_DPAD_LEFT -> setVolume(volume - 0.1f)
            KeyEvent.KEYCODE_M -> { muted = !muted; sendVolume(); updateHud() }
            KeyEvent.KEYCODE_SPACE -> { if (snap.active != null) private_(SessionBridge.ACTION_GO_LIVE) }
            KeyEvent.KEYCODE_G -> openDialog(Ui.GUIDE)
            KeyEvent.KEYCODE_Q -> openDialog(Ui.QUALITY)
            KeyEvent.KEYCODE_L -> openDialog(Ui.LIST)
            KeyEvent.KEYCODE_I -> showInfo(snap.active)
            KeyEvent.KEYCODE_DEL -> openDialog(Ui.REWIND)          // first Backspace: 30 s
            KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER, KeyEvent.KEYCODE_DPAD_CENTER -> confirmNumber()
            KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_BACK -> { digits.clear(); updateNumber(); return k == KeyEvent.KEYCODE_ESCAPE }
            else -> {
                val d = digitOf(k) ?: return false
                if (digits.length < 4) digits.append(d)
                updateNumber(); main.removeCallbacks(clearDigits); main.postDelayed(clearDigits, 4000)
            }
        }
        return true
    }
    private fun digitOf(k: Int): Int? = when (k) { in KeyEvent.KEYCODE_0..KeyEvent.KEYCODE_9 -> k - KeyEvent.KEYCODE_0; in KeyEvent.KEYCODE_NUMPAD_0..KeyEvent.KEYCODE_NUMPAD_9 -> k - KeyEvent.KEYCODE_NUMPAD_0; else -> null }

    private fun confirmNumber() {
        if (digits.isEmpty()) { if (v(R.id.txtError).visibility == View.VISIBLE && catalogue == null) Thread { bootstrap() }.start(); return }
        val n = digits.toString().toIntOrNull(); digits.clear(); updateNumber()
        val svc = services().firstOrNull { it.number == n } ?: return      // invalid number: silently ignored
        tuneService(svc.id)
    }
    private fun setVolume(x: Float) { volume = x.coerceIn(0f, 1f); sendVolume(); updateHud() }
    private fun sendVolume() = private_(SessionBridge.ACTION_VOLUME, SessionBridge.volumeArgs(volume, muted))

    private fun dialogKey(k: Int): Boolean {
        when (k) {
            KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_BACK -> closeDialog()
            else -> if (ui == Ui.REWIND) rewindKey(k) else listKey(k)
        }
        return true
    }
    private fun rewindKey(k: Int) {
        when (k) {
            KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DEL -> rewindSteps += 1
            KeyEvent.KEYCODE_DPAD_RIGHT -> rewindSteps = maxOf(1, rewindSteps - 1)
            KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER, KeyEvent.KEYCODE_DPAD_CENTER -> { val n = rewindSteps; closeDialog(); private_(SessionBridge.ACTION_REWIND, SessionBridge.rewindArgs(n)); return }
        }
        renderDialog()   // selection alone never seeks; playback continues underneath
    }
    private fun listKey(k: Int) {
        val n = dialogSize()
        when (k) {
            KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_LEFT -> dialogIndex = (dialogIndex - 1).coerceAtLeast(0)
            KeyEvent.KEYCODE_DPAD_DOWN, KeyEvent.KEYCODE_DPAD_RIGHT -> dialogIndex = (dialogIndex + 1).coerceAtMost(maxOf(0, n - 1))
            KeyEvent.KEYCODE_PAGE_UP -> dialogIndex = (dialogIndex - 9).coerceAtLeast(0)
            KeyEvent.KEYCODE_PAGE_DOWN -> dialogIndex = (dialogIndex + 9).coerceAtMost(maxOf(0, n - 1))
            KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER, KeyEvent.KEYCODE_DPAD_CENTER -> {
                val mode = ui; val idx = dialogIndex; closeDialog()
                when (mode) {
                    Ui.LIST -> services().getOrNull(idx)?.let { tuneService(it.id) }
                    Ui.QUALITY -> private_(SessionBridge.ACTION_QUALITY, SessionBridge.qualityArgs(idx))
                    else -> {}
                }
                return
            }
        }
        renderDialog()
    }

    override fun onDestroy() { main.removeCallbacksAndMessages(null); super.onDestroy() }
}
