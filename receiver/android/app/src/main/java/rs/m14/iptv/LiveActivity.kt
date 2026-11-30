package rs.m14.iptv

import android.media.tv.TvContract
import android.media.tv.TvView
import android.os.Bundle
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.KeyEvent
import android.view.View
import android.widget.TextView
import android.window.OnBackInvokedCallback
import android.window.OnBackInvokedDispatcher
import android.app.Activity
import java.util.Locale

/**
 * Project-owned Live TV activity (TR-05/09): a thin View/Presenter over TvView. It never plays media
 * itself; channel selection uses TvView.tune, other operations use namespaced private commands, and
 * every indicator is rendered from the native snapshot (success is never inferred from a key press).
 */
class LiveActivity : Activity(), SessionBridge.Listener {
    private enum class Ui { NORMAL, REWIND, LIST, GUIDE, QUALITY }

    private val tag = "LiveActivity"
    private val main = Handler(Looper.getMainLooper())
    private lateinit var tv: TvView
    private lateinit var inputId: String
    private var initialTuneDone = false
    private var snap = PlaybackSnapshot.EMPTY
    private var ui = Ui.NORMAL
    private var digits = StringBuilder()
    private var rewindSteps = 1
    private var dialogIndex = 0
    private var lastActive: String? = null
    private var infoDetails = false
    private var haveSnapshot = false
    private var dismissKey: Int? = null
    private val menuBackCallback = if (Build.VERSION.SDK_INT >= 33) {
        OnBackInvokedCallback { closeDialog() }
    } else null
    private var lastNoticeSeq = 0
    private val modelListener = ReceiverHost.Listener { kind -> main.post { onModelChanged(kind) } }
    private val hideInfo = Runnable { v(R.id.panelInfo).visibility = View.GONE }
    private val hideVolume = Runnable { v(R.id.txtVolume).visibility = View.GONE }
    private val hideNotice = Runnable { v(R.id.txtNotice).visibility = View.GONE }

    private fun v(id: Int): View = findViewById(id)
    private fun t(id: Int): TextView = findViewById(id)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_live)
        tv = v(R.id.tvView) as TvView
        inputId = ReceiverHost.inputId(this)
        tv.setCallback(object : TvView.TvInputCallback() {
            override fun onVideoAvailable(id: String) { Log.i(tag, "TIF video available") }
            override fun onVideoUnavailable(id: String, reason: Int) { Log.i(tag, "TIF video unavailable reason=$reason") }
        })
        Log.i(tag, NativeBridge.coreSelfTest() + " input=$inputId")
        ReceiverHost.addListener(modelListener)
        ReceiverHost.ensure(this)   // the native core starts catalogue retrieval itself (boot refresh)
        main.postDelayed({ if (ReceiverHost.catalogue == null) showError("Service list unavailable. Press Enter to retry.") }, 6000)
    }

    override fun onStart() { super.onStart(); SessionBridge.register(this) }
    override fun onStop() { SessionBridge.unregister(this); super.onStop() }

    /** Catalogue projected into the TV Provider: first available service is activated live (FR-02.08). */
    private fun onModelChanged(kind: String) {
        if (kind == "catalogue" && !initialTuneDone) {
            val first = services().firstOrNull() ?: return
            if (ReceiverHost.channelIds[first.id] == null) return
            initialTuneDone = true
            v(R.id.txtError).visibility = View.GONE
            tuneService(first.id)
        }
        if (kind == "catalogue" && ui == Ui.GUIDE) ReceiverHost.requestGuide()
        if (ui == Ui.GUIDE && (kind == "catalogue" || kind.startsWith("epg:"))) renderDialog()
        if (kind.startsWith("epg:")) updateInfo()
        if (kind == "catalogue" && v(R.id.txtError).visibility == View.VISIBLE && snap.state == "idle") v(R.id.txtError).visibility = View.GONE
    }

    // ---- commands ----
    private fun tuneService(id: String) {
        val ch = ReceiverHost.channelIds[id] ?: run { Log.w(tag, "no channel for $id"); return }
        v(R.id.txtError).visibility = View.GONE
        Log.i("M14CMD", "zap $id")
        tv.tune(inputId, TvContract.buildChannelUri(ch))
    }
    private fun services() = ReceiverHost.catalogue?.services.orEmpty()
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
        val volumeChanged = haveSnapshot && (s.volume != snap.volume || s.muted != snap.muted)
        haveSnapshot = true
        snap = s
        if (volumeChanged) showVolume()
        if (s.stable) {
            v(R.id.txtError).visibility = View.GONE
            if (s.active != lastActive) {
                lastActive = s.active
                if (ui == Ui.NORMAL) showInfo(details = false)
            }
        } else if (s.state == "unavailable") {
            showError(errorText(s.error))
        }
        if (s.noticeSeq != lastNoticeSeq) {
            lastNoticeSeq = s.noticeSeq
            when (s.notice) {
                1 -> showNotice("Start of available history reached")
                2 -> showNotice("No earlier content available")
                3 -> showNotice("Live position unknown - try again in a moment")
            }
        }
        updateInfo()
        if (ui == Ui.GUIDE) renderDialog()
    }

    private fun showVolume() {
        t(R.id.txtVolume).text = if (snap.muted) "Muted" else "Volume ${Math.round(snap.volume * 10)}/10"
        v(R.id.txtVolume).visibility = View.VISIBLE
        main.removeCallbacks(hideVolume)
        main.postDelayed(hideVolume, 2500)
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

    private fun currentProgramme(serviceId: String, now: Long): Programme? =
        ReceiverHost.epg(serviceId)?.programmes?.firstOrNull { now >= it.startUtcMs && now < it.endUtcMs }

    private fun showInfo(details: Boolean) {
        if (lastActive == null) return
        infoDetails = details
        v(R.id.panelInfo).visibility = View.VISIBLE
        updateInfo()
        main.removeCallbacks(hideInfo)
        main.postDelayed(hideInfo, 3000)
    }

    private fun updateInfo() {
        if (v(R.id.panelInfo).visibility != View.VISIBLE) return
        val svc = services().firstOrNull { it.id == lastActive } ?: return
        val programme = currentProgramme(svc.id, System.currentTimeMillis())
        t(R.id.txtInfo).text = "${svc.number}  ${svc.name}" + (programme?.let { "  —  ${it.title}" } ?: "")
        val details = t(R.id.txtPlaybackInfo)
        details.visibility = if (infoDetails && snap.stable) View.VISIBLE else View.GONE
        if (details.visibility == View.VISIBLE) {
            val position = if (snap.mode == "live") "LIVE" else snap.delayUs?.let { "-" + hms(it / 1_000_000) } ?: "Delay unavailable"
            val quality = if (snap.quality == "high") "High" else "Low"
            details.text = "$position  •  Quality: $quality"
        }
    }

    private fun guideRows(): List<String> {
        val now = System.currentTimeMillis()
        return services().mapNotNull { service ->
            currentProgramme(service.id, now)?.let { "${service.number}  ${service.name}  —  ${it.title}" }
        }
    }
    private fun updateNumber() { val n = t(R.id.txtNumber); n.text = digits.toString(); n.visibility = if (digits.isEmpty()) View.GONE else View.VISIBLE }

    // ---- dialogs ----
    private fun openDialog(mode: Ui) {
        hideInfo.run()
        if (Build.VERSION.SDK_INT >= 33 && ui == Ui.NORMAL && menuBackCallback != null) {
            onBackInvokedDispatcher.registerOnBackInvokedCallback(
                OnBackInvokedDispatcher.PRIORITY_DEFAULT, menuBackCallback
            )
        }
        ui = mode; dialogIndex = 0
        when (mode) {
            Ui.LIST -> dialogIndex = services().indexOfFirst { it.id == snap.active }.coerceAtLeast(0)
            Ui.QUALITY -> dialogIndex = if (snap.quality == "low") 1 else 0
            Ui.GUIDE -> ReceiverHost.requestGuide()
            Ui.REWIND -> rewindSteps = 1
            else -> {}
        }
        renderDialog()
    }
    private fun closeDialog() {
        if (ui == Ui.NORMAL) return
        if (Build.VERSION.SDK_INT >= 33 && menuBackCallback != null) {
            onBackInvokedDispatcher.unregisterOnBackInvokedCallback(menuBackCallback)
        }
        ui = Ui.NORMAL
        v(R.id.panelDialog).visibility = View.GONE
    }

    @Deprecated("Android 12 and earlier use the legacy Back callback.")
    override fun onBackPressed() {
        if (ui == Ui.NORMAL) super.onBackPressed() else closeDialog()
    }
    private fun renderDialog() {
        val title: String; val body: String; val hint: String
        when (ui) {
            Ui.REWIND -> { title = "Rewind"; body = "Go back  ${hms(rewindSteps * 30L)}"; hint = "Left: +30 s   Right: −30 s   Enter: confirm   Esc: cancel" }
            Ui.QUALITY -> { title = "Quality"; body = listOf("High", "Low").mapIndexed { i, s -> (if (i == dialogIndex) "▶ " else "   ") + s + (if ((i == 0) == (snap.quality == "high")) "   (active)" else "") }.joinToString("\n"); hint = "Up/Down: choose   Enter: select   Esc: close" }
            Ui.LIST -> { title = "Services" + (if (ReceiverHost.catalogueStale) " (stale - last valid list)" else ""); val s = services(); body = window(s.map { "${it.number}  ${it.name}" }); hint = "Up/Down: choose   Enter: tune   Esc: close" }
            Ui.GUIDE -> {
                val rows = guideRows()
                title = "Live guide"
                body = if (rows.isEmpty()) "No live programme information available" else window(rows)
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
        Ui.GUIDE -> guideRows().size
        else -> 0
    }

    // ---- keyboard (FR-04.05) ----
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        val key = event.keyCode
        // Android 13+ dispatches Back through the window callback. Keep it
        // registered until the system completes the Back action.
        if (key == KeyEvent.KEYCODE_BACK && Build.VERSION.SDK_INT >= 33) {
            return super.dispatchKeyEvent(event)
        }
        if (event.action == KeyEvent.ACTION_UP && key == dismissKey) {
            dismissKey = null
            return true
        }
        if (event.action == KeyEvent.ACTION_DOWN &&
            (key == KeyEvent.KEYCODE_ESCAPE || key == KeyEvent.KEYCODE_BACK) &&
            (ui != Ui.NORMAL || key == dismissKey)
        ) {
            dismissKey = key
            closeDialog()
            return true
        }
        return super.dispatchKeyEvent(event)
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        if (keyCode == KeyEvent.KEYCODE_BACK && Build.VERSION.SDK_INT >= 33) {
            return super.onKeyDown(keyCode, event)
        }
        val handled = if (ui == Ui.NORMAL) normalKey(keyCode) else dialogKey(keyCode)
        return handled || super.onKeyDown(keyCode, event)
    }

    private fun normalKey(k: Int): Boolean {
        when (k) {
            KeyEvent.KEYCODE_DPAD_UP -> relative(+1)
            KeyEvent.KEYCODE_DPAD_DOWN -> relative(-1)
            KeyEvent.KEYCODE_DPAD_RIGHT -> setVolume(snap.volume + 0.1f)
            KeyEvent.KEYCODE_DPAD_LEFT -> setVolume(snap.volume - 0.1f)
            KeyEvent.KEYCODE_M -> private_(SessionBridge.ACTION_MUTE, SessionBridge.muteArgs(!snap.muted))
            KeyEvent.KEYCODE_SPACE -> { if (snap.active != null) private_(SessionBridge.ACTION_GO_LIVE) }
            KeyEvent.KEYCODE_G -> openDialog(Ui.GUIDE)
            KeyEvent.KEYCODE_Q -> openDialog(Ui.QUALITY)
            KeyEvent.KEYCODE_L -> openDialog(Ui.LIST)
            KeyEvent.KEYCODE_I -> showInfo(details = true)
            KeyEvent.KEYCODE_DEL -> openDialog(Ui.REWIND)          // first Backspace: 30 s
            KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER, KeyEvent.KEYCODE_DPAD_CENTER -> confirmNumber()
            KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_BACK -> {
                digits.clear(); updateNumber()
                if (v(R.id.panelInfo).visibility == View.VISIBLE) { main.removeCallbacks(hideInfo); hideInfo.run() }   // manual dismissal (FR-02.06)
                return k == KeyEvent.KEYCODE_ESCAPE
            }
            else -> {
                val d = digitOf(k) ?: return false
                if (digits.length < 4) digits.append(d)    // committed only by Enter (FR-02.03)
                updateNumber()
            }
        }
        return true
    }
    private fun digitOf(k: Int): Int? = when (k) { in KeyEvent.KEYCODE_0..KeyEvent.KEYCODE_9 -> k - KeyEvent.KEYCODE_0; in KeyEvent.KEYCODE_NUMPAD_0..KeyEvent.KEYCODE_NUMPAD_9 -> k - KeyEvent.KEYCODE_NUMPAD_0; else -> null }

    private fun confirmNumber() {
        if (digits.isEmpty()) {
            if (ReceiverHost.catalogue == null) ReceiverHost.retryMetadata()        // retry is available after a metadata failure (FR-08.05)
            else if (v(R.id.panelInfo).visibility == View.VISIBLE) { main.removeCallbacks(hideInfo); hideInfo.run() }
            return
        }
        val n = digits.toString().toIntOrNull(); digits.clear(); updateNumber()
        val svc = services().firstOrNull { it.number == n } ?: return      // invalid number: silently ignored
        tuneService(svc.id)
    }
    private fun setVolume(x: Float) = private_(SessionBridge.ACTION_VOLUME, SessionBridge.volumeArgs(x.coerceIn(0f, 1f)))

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

    override fun onDestroy() {
        closeDialog()
        ReceiverHost.removeListener(modelListener)
        main.removeCallbacksAndMessages(null)
        super.onDestroy()
    }
}
