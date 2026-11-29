package rs.m14.iptv

import android.content.Context
import android.media.tv.TvInputService
import android.net.Uri
import android.util.Log
import android.view.Surface

class IptvInputService : TvInputService() {
    override fun onCreateSession(inputId: String): Session = IptvSession(this, inputId)
}

class IptvSession(private val ctx: Context, private val inputId: String) : TvInputService.Session(ctx) {
    private val tag = "IptvSession"
    override fun onRelease() { Log.i(tag, "release") }
    override fun onSetSurface(surface: Surface?): Boolean { Log.i(tag, "surface=$surface"); return true }
    override fun onSetStreamVolume(volume: Float) { Log.i(tag, "volume=$volume") }
    override fun onTune(channelUri: Uri): Boolean { Log.i(tag, "tune $channelUri"); return true }
    override fun onSetCaptionEnabled(enabled: Boolean) {}
}
