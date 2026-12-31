package org.meo.shared

import android.app.Activity
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.widget.TextView

class MainActivity : Activity() {
    private val handler = Handler(Looper.getMainLooper())
    private val pending = Runnable { error("Stale activity callback") }

    override fun onDestroy() {
        handler.removeCallbacks(pending)
        check(!handler.hasCallbacks(pending))
        super.onDestroy()
    }

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        val text = TextView(this)
        setContentView(text)
        for (invalid in listOf(null, "", "!", "a".repeat(257))) {
            try {
                Bridge.report(invalid)
                error("Expected rejection")
            } catch (_: IllegalArgumentException) {}
        }
        check(Bridge.report("Méo") == """["M\u00e9o",42]""")
        check(Bridge.report("a\u0000b") == """["a\u0000b",42]""")
        val file = filesDir.resolve("résumé.json")
        if (state == null) {
            file.writeText(Bridge.report("Méo"))
            check(file.setReadOnly())
            try {
                file.outputStream().use { error("Opened a read-only report for writing") }
            } catch (_: java.io.FileNotFoundException) {
                check(file.isFile && !file.canWrite())
            }
            check(handler.postDelayed(pending, 60000))
            recreate()
        } else {
            check(file.readText() == """["M\u00e9o",42]""")
            check(file.delete())
            text.text = "Shared OK"
            android.util.Log.i("MeoShared", "shared OK")
        }
    }
}
