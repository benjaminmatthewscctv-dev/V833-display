package com.bimo.mirror

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.graphics.Bitmap
import android.graphics.PixelFormat
import android.hardware.display.DisplayManager
import android.hardware.display.VirtualDisplay
import android.media.ImageReader
import android.media.projection.MediaProjection
import android.media.projection.MediaProjectionManager
import android.os.Build
import android.os.Handler
import android.os.HandlerThread
import android.os.IBinder
import android.util.Log
import org.json.JSONObject
import java.io.BufferedOutputStream
import java.io.ByteArrayOutputStream
import java.io.DataInputStream
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetSocketAddress
import java.net.Socket
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.concurrent.thread

/**
 * The phone's link to the display: screen mirror (MediaProjection -> JPEG -> framed BMR1 on 5833),
 * media audio (AudioStreamer -> 5835) and live sensors / GPS (SensorHub -> 5834). Each part is
 * optional. The target is either the display itself ("direct") or the cyberdeck Pi, which relays
 * all three ports to the display and mixes the audio with its own voice ("via cyberdeck").
 */
class MirrorService : Service() {
    companion object {
        const val TAG = "BimoMirror"
        const val EXTRA_CODE = "code"; const val EXTRA_DATA = "data"; const val EXTRA_HOST = "host"
        const val EXTRA_WIDTH = "width"; const val EXTRA_QUALITY = "quality"; const val EXTRA_FPS = "fps"
        const val EXTRA_MIRROR = "mirror"; const val EXTRA_AUDIO = "audio"; const val EXTRA_SENSORS = "sensors"
        const val ACTION_STOP = "com.bimo.mirror.STOP"
        @Volatile var status: String = "idle"
        @Volatile var running = false
        var onStatus: ((String) -> Unit)? = null
        private fun setStatus(s: String) { status = s; onStatus?.invoke(s); Log.i(TAG, s) }
    }

    private var projection: MediaProjection? = null
    private var vdisplay: VirtualDisplay? = null
    private var reader: ImageReader? = null
    private var socket: Socket? = null
    private var audio: AudioStreamer? = null
    private var sensors: SensorHub? = null
    private val stop = AtomicBoolean(false)
    private var handlerThread: HandlerThread? = null
    @Volatile private var latest: ByteArray? = null
    private val frameLock = Object()
    private var screenW = 0; private var screenH = 0
    @Volatile private var resolvedHost = ""

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) { stopSelf(); return START_NOT_STICKY }
        if (intent == null) return START_NOT_STICKY
        startForegroundWithNotification()
        val code = intent.getIntExtra(EXTRA_CODE, 0)
        val data = intent.getParcelableExtra<Intent>(EXTRA_DATA)
        val host = intent.getStringExtra(EXTRA_HOST) ?: ""
        val targetW = intent.getIntExtra(EXTRA_WIDTH, 720)
        val quality = intent.getIntExtra(EXTRA_QUALITY, 60)
        val maxFps = intent.getIntExtra(EXTRA_FPS, 15)
        val wantMirror = intent.getBooleanExtra(EXTRA_MIRROR, true)
        val wantAudio = intent.getBooleanExtra(EXTRA_AUDIO, false)
        val wantSensors = intent.getBooleanExtra(EXTRA_SENSORS, false)
        running = true; stop.set(false)
        if ((wantMirror || wantAudio) && data != null) {
            val mpm = getSystemService(Context.MEDIA_PROJECTION_SERVICE) as MediaProjectionManager
            projection = mpm.getMediaProjection(code, data)
            projection?.registerCallback(object : MediaProjection.Callback() { override fun onStop() { stopSelf() } }, null)
        }
        thread(name = "bimo-start") {
            var h = host
            if (h.isBlank()) { setStatus("discovering display..."); while (!stop.get() && h.isBlank()) h = discover() ?: "" }
            if (stop.get()) return@thread
            resolvedHost = h
            if (wantMirror && projection != null) { startCapture(targetW, quality); thread(name = "bimo-net") { netLoop(h, maxFps) } }
            if (wantAudio && projection != null) { audio = AudioStreamer(projection!!, h) { setStatus(it) }.also { it.start() } }
            if (wantSensors) { sensors = SensorHub(this, h) { setStatus(it) }.also { it.start() } }
            if (!wantMirror && !wantAudio && !wantSensors) { setStatus("nothing selected"); stopSelf() }
        }
        return START_NOT_STICKY
    }

    private fun startCapture(targetW: Int, quality: Int) {
        val dm = resources.displayMetrics
        screenW = dm.widthPixels; screenH = dm.heightPixels
        val scale = if (screenW > targetW) targetW.toDouble() / screenW else 1.0
        val w = (screenW * scale).toInt() and 0x7ffe
        val h = (screenH * scale).toInt() and 0x7ffe
        handlerThread = HandlerThread("bimo-capture").also { it.start() }
        val handler = Handler(handlerThread!!.looper)
        reader = ImageReader.newInstance(w, h, PixelFormat.RGBA_8888, 2)
        reader!!.setOnImageAvailableListener({ r ->
            val img = r.acquireLatestImage() ?: return@setOnImageAvailableListener
            try {
                val plane = img.planes[0]
                val stride = plane.rowStride / plane.pixelStride
                val bmp = Bitmap.createBitmap(stride, img.height, Bitmap.Config.ARGB_8888)
                bmp.copyPixelsFromBuffer(plane.buffer)
                val cropped = if (stride != img.width) Bitmap.createBitmap(bmp, 0, 0, img.width, img.height) else bmp
                val bos = ByteArrayOutputStream(256 * 1024)
                cropped.compress(Bitmap.CompressFormat.JPEG, quality, bos)
                synchronized(frameLock) { latest = bos.toByteArray(); frameLock.notifyAll() }
            } catch (e: Exception) { Log.w(TAG, "frame: $e") } finally { img.close() }
        }, handler)
        vdisplay = projection!!.createVirtualDisplay("bimo", w, h, dm.densityDpi,
            DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR, reader!!.surface, null, handler)
        setStatus("capturing ${w}x${h}")
    }

    private fun discover(): String? {
        return try {
            DatagramSocket(null).use { s ->
                s.reuseAddress = true; s.bind(InetSocketAddress(Proto.PORT_BEACON)); s.soTimeout = 8000
                val buf = ByteArray(1024); val p = DatagramPacket(buf, buf.size)
                s.receive(p)
                val j = JSONObject(String(p.data, 0, p.length))
                j.optString("ip", p.address.hostAddress)
            }
        } catch (e: Exception) { null }
    }

    private fun netLoop(host: String, maxFps: Int) {
        while (!stop.get()) {
            try {
                setStatus("connecting to $host")
                val s = Socket(); s.tcpNoDelay = true
                s.connect(InetSocketAddress(host, Proto.PORT_MIRROR), 5000)
                socket = s
                val out = BufferedOutputStream(s.getOutputStream(), 256 * 1024)
                val inp = DataInputStream(s.getInputStream())
                val hello = JSONObject().put("name", Build.MODEL).put("role", "phone")
                    .put("w", screenW).put("h", screenH).put("touch", TouchService.instance != null)
                Proto.write(out, Proto.T_HELLO, hello.toString().toByteArray()); out.flush()
                setStatus("streaming to $host")
                thread(name = "bimo-rx") {
                    try {
                        while (!stop.get()) {
                            val (t, p) = Proto.read(inp) ?: break
                            when (t) {
                                Proto.T_TOUCH -> { val j = JSONObject(String(p)); TouchService.instance?.touch(j.getDouble("x"), j.getDouble("y"), j.getInt("s")) }
                                Proto.T_KEY -> { val j = JSONObject(String(p)); TouchService.instance?.key(j.getString("k")) }
                                Proto.T_ACK -> Log.i(TAG, "ack ${String(p)}")
                                Proto.T_BYE -> { setStatus("session ended by the display"); stop.set(true); stopSelf() }
                            }
                        }
                    } catch (e: Exception) { Log.i(TAG, "rx end: $e") }
                    try { s.close() } catch (_: Exception) {}
                }
                val minInterval = 1000L / maxFps.coerceIn(1, 30)
                var lastSent = 0L; var sentSeq: ByteArray? = null; var lastPing = System.currentTimeMillis()
                while (!stop.get() && !s.isClosed) {
                    val f: ByteArray? = synchronized(frameLock) {
                        if (latest === sentSeq) frameLock.wait(200)
                        latest
                    }
                    val now = System.currentTimeMillis()
                    if (f != null && f !== sentSeq && now - lastSent >= minInterval) {
                        Proto.write(out, Proto.T_JPEG, f); out.flush(); sentSeq = f; lastSent = now
                    }
                    if (now - lastPing > 5000) { Proto.write(out, Proto.T_PING, ByteArray(0)); out.flush(); lastPing = now }
                }
            } catch (e: Exception) {
                setStatus("link error: ${e.message}")
                try { Thread.sleep(2000) } catch (_: InterruptedException) {}
            } finally { try { socket?.close() } catch (_: Exception) {} }
        }
        setStatus("stopped")
    }

    private fun startForegroundWithNotification() {
        val nm = getSystemService(NotificationManager::class.java)
        val ch = NotificationChannel("mirror", "BIMO Mirror", NotificationManager.IMPORTANCE_LOW)
        nm.createNotificationChannel(ch)
        val stopIntent = PendingIntent.getService(this, 1, Intent(this, MirrorService::class.java).setAction(ACTION_STOP),
            PendingIntent.FLAG_IMMUTABLE)
        val n: Notification = Notification.Builder(this, "mirror")
            .setContentTitle("BIMO Mirror").setContentText("Linked to the BIMO display")
            .setSmallIcon(android.R.drawable.ic_menu_view)
            .addAction(Notification.Action.Builder(null, "Stop", stopIntent).build())
            .setOngoing(true).build()
        val types = ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION or ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION
        if (Build.VERSION.SDK_INT >= 29) startForeground(1, n, types) else startForeground(1, n)
    }

    override fun onDestroy() {
        stop.set(true); running = false
        synchronized(frameLock) { frameLock.notifyAll() }
        try { socket?.close() } catch (_: Exception) {}
        audio?.stop(); sensors?.stop()
        vdisplay?.release(); reader?.close(); projection?.stop(); handlerThread?.quitSafely()
        setStatus("stopped")
        super.onDestroy()
    }
}
