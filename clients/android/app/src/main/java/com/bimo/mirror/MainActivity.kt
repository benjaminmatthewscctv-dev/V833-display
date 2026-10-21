package com.bimo.mirror

import android.Manifest
import android.app.Activity
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.media.projection.MediaProjectionManager
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.CheckBox
import android.widget.EditText
import android.widget.SeekBar
import android.widget.Spinner
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.core.app.ActivityCompat
import androidx.core.content.ContextCompat

class MainActivity : AppCompatActivity() {
    private lateinit var status: TextView
    private lateinit var host: EditText
    private lateinit var deckHost: EditText
    private lateinit var target: Spinner
    private lateinit var width: Spinner
    private lateinit var quality: SeekBar
    private lateinit var fps: SeekBar
    private lateinit var cbMirror: CheckBox
    private lateinit var cbAudio: CheckBox
    private lateinit var cbSensors: CheckBox
    private val widths = listOf(540, 720, 900, 1080)
    private val targets = listOf("Display direct (wifi / BIMO-DECK)", "Via cyberdeck (the Pi relays + mixes)")

    private fun serviceIntent(code: Int, data: Intent?): Intent {
        val viaDeck = target.selectedItemPosition == 1
        val h = if (viaDeck) deckHost.text.toString().trim() else host.text.toString().trim()
        getSharedPreferences("bimo", Context.MODE_PRIVATE).edit()
            .putString("host", host.text.toString().trim()).putString("deck", deckHost.text.toString().trim())
            .putInt("target", target.selectedItemPosition).putInt("width", width.selectedItemPosition)
            .putInt("quality", quality.progress).putInt("fps", fps.progress)
            .putBoolean("mirror", cbMirror.isChecked).putBoolean("audio", cbAudio.isChecked).putBoolean("sensors", cbSensors.isChecked).apply()
        return Intent(this, MirrorService::class.java)
            .putExtra(MirrorService.EXTRA_CODE, code).putExtra(MirrorService.EXTRA_DATA, data)
            .putExtra(MirrorService.EXTRA_HOST, h)
            .putExtra(MirrorService.EXTRA_WIDTH, widths[width.selectedItemPosition])
            .putExtra(MirrorService.EXTRA_QUALITY, quality.progress.coerceAtLeast(20))
            .putExtra(MirrorService.EXTRA_FPS, fps.progress.coerceAtLeast(1))
            .putExtra(MirrorService.EXTRA_MIRROR, cbMirror.isChecked)
            .putExtra(MirrorService.EXTRA_AUDIO, cbAudio.isChecked)
            .putExtra(MirrorService.EXTRA_SENSORS, cbSensors.isChecked)
    }

    private val projectionLauncher = registerForActivityResult(
        androidx.activity.result.contract.ActivityResultContracts.StartActivityForResult()) { res ->
        if (res.resultCode == Activity.RESULT_OK && res.data != null) startForegroundService(serviceIntent(res.resultCode, res.data))
        else status.text = "capture permission denied"
    }

    private fun askPermissions() {
        val want = mutableListOf<String>()
        if (cbAudio.isChecked) want += Manifest.permission.RECORD_AUDIO
        if (cbSensors.isChecked) want += Manifest.permission.ACCESS_FINE_LOCATION
        if (Build.VERSION.SDK_INT >= 33) want += Manifest.permission.POST_NOTIFICATIONS
        val missing = want.filter { ContextCompat.checkSelfPermission(this, it) != PackageManager.PERMISSION_GRANTED }
        if (missing.isNotEmpty()) ActivityCompat.requestPermissions(this, missing.toTypedArray(), 7)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)
        status = findViewById(R.id.status); host = findViewById(R.id.host); deckHost = findViewById(R.id.deck_host)
        target = findViewById(R.id.target); width = findViewById(R.id.width); quality = findViewById(R.id.quality); fps = findViewById(R.id.fps)
        cbMirror = findViewById(R.id.cb_mirror); cbAudio = findViewById(R.id.cb_audio); cbSensors = findViewById(R.id.cb_sensors)
        width.adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item, widths.map { "$it px" })
        target.adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item, targets)
        val sp = getSharedPreferences("bimo", Context.MODE_PRIVATE)
        host.setText(sp.getString("host", "192.168.43.1")); deckHost.setText(sp.getString("deck", "10.57.95.199"))
        target.setSelection(sp.getInt("target", 0))
        width.setSelection(sp.getInt("width", 1)); quality.progress = sp.getInt("quality", 60); fps.progress = sp.getInt("fps", 15)
        cbMirror.isChecked = sp.getBoolean("mirror", true); cbAudio.isChecked = sp.getBoolean("audio", true); cbSensors.isChecked = sp.getBoolean("sensors", true)

        findViewById<Button>(R.id.start).setOnClickListener {
            askPermissions()
            if (cbMirror.isChecked || cbAudio.isChecked) {
                val mpm = getSystemService(Context.MEDIA_PROJECTION_SERVICE) as MediaProjectionManager
                projectionLauncher.launch(mpm.createScreenCaptureIntent())       // one prompt covers screen + media audio
            } else startForegroundService(serviceIntent(0, null))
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
