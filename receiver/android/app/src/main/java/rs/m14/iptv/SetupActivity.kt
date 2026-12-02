package rs.m14.iptv

import android.app.Activity
import android.os.Bundle

/** Channel setup entry point required by TIF; publication happens via ProviderProjector. */
class SetupActivity : Activity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setResult(RESULT_OK)
        finish()
    }
}
