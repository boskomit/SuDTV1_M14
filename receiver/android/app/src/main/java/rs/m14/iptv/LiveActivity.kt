package rs.m14.iptv

import android.app.Activity
import android.media.tv.TvView
import android.os.Bundle
import android.util.Log

class LiveActivity : Activity() {
    private lateinit var tv: TvView
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        tv = TvView(this)
        setContentView(tv)
        Log.i("LiveActivity", NativeBridge.coreSelfTest())
    }
}
