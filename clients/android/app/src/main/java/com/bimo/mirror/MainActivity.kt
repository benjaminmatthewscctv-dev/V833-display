package com.bimo.mirror

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.media.projection.MediaProjectionManager
import android.os.Bundle
import android.provider.Settings
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.EditText
import android.widget.SeekBar
import android.widget.Spinner
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity

class MainActivity : AppCompatActivity() {
    private lateinit var status: TextView
    private lateinit var host: EditText
    private lateinit var width: Spinner
    private lateinit var quality: SeekBar
    private lateinit var fps: SeekBar
    private val widths = listOf(540, 720, 900, 1080)

    private val projectionLauncher = registerForActivityResult(
        androidx.activity.result.contract.ActivityResultContracts.StartActivityForResult()) { res ->
        if (res.resultCode == Activity.RESULT_OK && res.data != null) {
            val i = Intent(this, MirrorService::class.java)
                .putExtra(MirrorService.EXTRA_CODE, res.resultCode)
                .putExtra(MirrorService.EXTRA_DATA, res.data)
                .putExtra(MirrorService.EXTRA_HOST, host.text.toString().trim())
                .putExtra(MirrorService.EXTRA_WIDTH, widths[width.selectedItemPosition])
                .putExtra(MirrorService.EXTRA_QUALITY, quality.progress.coerceAtLeast(20))
                .putExtra(MirrorService.EXTRA_FPS, fps.progress.coerceAtLeast(1))
            getSharedPreferences("bimo", Context.MODE_PRIVATE).edit()
                .putString("host", host.text.toString().trim()).putInt("width", width.selectedItemPosition)
                .putInt("quality", quality.progress).putInt("fps", fps.progress).apply()
            startForegroundService(i)
        } else status.text = "capture permission denied"
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)
        status = findViewById(R.id.status); host = findViewById(R.id.host)
        width = findViewById(R.id.width); quality = findViewById(R.id.quality); fps = findViewById(R.id.fps)
        width.adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item, widths.map { "$it px" })
        val sp = getSharedPreferences("bimo", Context.MODE_PRIVATE)
        host.setText(sp.getString("host", "192.168.43.1"))
        width.setSelection(sp.getInt("width", 1)); quality.progress = sp.getInt("quality", 60); fps.progress = sp.getInt("fps", 15)

        findViewById<Button>(R.id.start).setOnClickListener {
            val mpm = getSystemService(Context.MEDIA_PROJECTION_SERVICE) as MediaProjectionManager
            projectionLauncher.launch(mpm.createScreenCaptureIntent())
        }
        findViewById<Button>(R.id.stop).setOnClickListener {
            startService(Intent(this, MirrorService::class.java).setAction(MirrorService.ACTION_STOP))
        }
        findViewById<Button>(R.id.touch).setOnClickListener {
            startActivity(Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS))
        }
        MirrorService.onStatus = { s -> runOnUiThread { status.text = s + if (TouchService.instance != null) "  ·  touch enabled" else "  ·  touch off" } }
        status.text = MirrorService.status
    }

    override fun onDestroy() { MirrorService.onStatus = null; super.onDestroy() }
}
