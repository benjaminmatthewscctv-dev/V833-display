package com.bimo.mirror

import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.location.Location
import android.location.LocationListener
import android.location.LocationManager
import android.os.BatteryManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.util.Log
import org.json.JSONArray
import org.json.JSONObject
import java.io.BufferedWriter
import java.io.OutputStreamWriter
import java.net.InetSocketAddress
import java.net.Socket
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.concurrent.thread
import kotlin.math.sqrt

/**
 * Live phone sensors on the display's hub bus (TCP 5834, JSON lines, role "phone"):
 * accelerometer / gyro magnitude, compass heading, pressure, light, battery, and the phone's GPS as a
 * position source (src "phone": the display's GPS view can pick it over the deck's receivers).
 * One telemetry batch + one gps message per second. In "via cyberdeck" mode the host is the Pi,
 * which relays the connection to the display (display_audio.py).
 */
class SensorHub(private val ctx: Context, private val host: String, private val onStatus: (String) -> Unit) : SensorEventListener, LocationListener {
    companion object { const val PORT = 5834 }
    private val stop = AtomicBoolean(false)
    private val sm = ctx.getSystemService(Context.SENSOR_SERVICE) as SensorManager
    private val lm = ctx.getSystemService(Context.LOCATION_SERVICE) as LocationManager
    @Volatile private var accel = 0f; @Volatile private var gyro = 0f; @Volatile private var pressure = 0f; @Volatile private var light = -1f
    @Volatile private var heading = -1f
    private val gravity = FloatArray(3); private val geomag = FloatArray(3); private var haveG = false; private var haveM = false
    @Volatile private var loc: Location? = null
    private val utc = SimpleDateFormat("HH:mm:ss", Locale.US).apply { timeZone = TimeZone.getTimeZone("UTC") }
    @Volatile var connected = false

    fun start() {
        for (t in intArrayOf(Sensor.TYPE_ACCELEROMETER, Sensor.TYPE_GYROSCOPE, Sensor.TYPE_MAGNETIC_FIELD, Sensor.TYPE_PRESSURE, Sensor.TYPE_LIGHT))
            sm.getDefaultSensor(t)?.let { sm.registerListener(this, it, SensorManager.SENSOR_DELAY_UI) }
        Handler(Looper.getMainLooper()).post {
            try { lm.requestLocationUpdates(LocationManager.GPS_PROVIDER, 1000L, 0f, this) }
            catch (e: Exception) { Log.w(MirrorService.TAG, "gps: $e") }      // no location permission: sensors still flow
        }
        thread(name = "bimo-hub") { loop() }
    }
    fun stop() { stop.set(true); sm.unregisterListener(this); try { lm.removeUpdates(this) } catch (_: Exception) {} }

    private fun mag(v: FloatArray) = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    private fun updateHeading() {
        if (!haveG || !haveM) return
        val r = FloatArray(9); val o = FloatArray(3)
        if (SensorManager.getRotationMatrix(r, null, gravity, geomag)) {
            SensorManager.getOrientation(r, o)
            var h = Math.toDegrees(o[0].toDouble()).toFloat(); if (h < 0) h += 360f
            heading = h
        }
    }
    override fun onSensorChanged(e: SensorEvent) {
        when (e.sensor.type) {
            Sensor.TYPE_ACCELEROMETER -> { System.arraycopy(e.values, 0, gravity, 0, 3); haveG = true; accel = mag(e.values); updateHeading() }
            Sensor.TYPE_GYROSCOPE -> gyro = mag(e.values)
            Sensor.TYPE_MAGNETIC_FIELD -> { System.arraycopy(e.values, 0, geomag, 0, 3); haveM = true; updateHeading() }
            Sensor.TYPE_PRESSURE -> pressure = e.values[0]
            Sensor.TYPE_LIGHT -> light = e.values[0]
        }
    }
    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) {}
    override fun onLocationChanged(l: Location) { loc = l }
    @Deprecated("Deprecated in Java") override fun onStatusChanged(provider: String?, status: Int, extras: Bundle?) {}
    override fun onProviderEnabled(provider: String) {}
    override fun onProviderDisabled(provider: String) {}

    private fun battery(): Pair<Int, Boolean> {
        val i = ctx.registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED)) ?: return Pair(-1, false)
        val lvl = i.getIntExtra(BatteryManager.EXTRA_LEVEL, -1); val scale = i.getIntExtra(BatteryManager.EXTRA_SCALE, 100)
        val st = i.getIntExtra(BatteryManager.EXTRA_STATUS, -1)
        return Pair(if (lvl >= 0) lvl * 100 / scale else -1, st == BatteryManager.BATTERY_STATUS_CHARGING || st == BatteryManager.BATTERY_STATUS_FULL)
    }

    private fun item(k: String, label: String, v: Double, u: String, min: Double? = null, max: Double? = null): JSONObject {
        val j = JSONObject().put("k", k).put("label", label).put("v", Math.round(v * 100.0) / 100.0).put("u", u)
        if (min != null) j.put("min", min)
        if (max != null) j.put("max", max)
        return j
    }

    private fun loop() {
        while (!stop.get()) {
            var s: Socket? = null
            try {
                s = Socket(); s.tcpNoDelay = true
                s.connect(InetSocketAddress(host, PORT), 5000)
                val w = BufferedWriter(OutputStreamWriter(s.getOutputStream()))
                fun send(j: JSONObject) { w.write(j.toString()); w.write("\n"); w.flush() }
                send(JSONObject().put("t", "hello").put("name", Build.MODEL).put("role", "phone").put("ver", "1.1"))
                connected = true; onStatus("sensors -> $host")
                val sock = s
                thread(name = "bimo-hub-rx") {       // drain the display's ctrl/pong lines; a closed socket ends the loop below
                    try { val b = ByteArray(1024); val inp = sock.getInputStream(); while (!stop.get() && inp.read(b) >= 0) {} } catch (_: Exception) {}
                    try { sock.close() } catch (_: Exception) {}
                }
                while (!stop.get() && !s.isClosed) {
                    val (bat, chg) = battery()
                    val items = JSONArray()
                        .put(item("accel", "Accel", accel.toDouble(), "m/s2", 0.0, 30.0))
                        .put(item("gyro", "Gyro", gyro.toDouble(), "rad/s", 0.0, 10.0))
                        .put(item("batt", "Battery", bat.toDouble(), "%", 0.0, 100.0))
                        .put(item("chg", "Charging", if (chg) 1.0 else 0.0, ""))
                    if (heading >= 0) items.put(item("hdg", "Compass", heading.toDouble(), "deg", 0.0, 360.0))
                    if (pressure > 0) items.put(item("baro", "Pressure", pressure.toDouble(), "hPa"))
                    if (light >= 0) items.put(item("light", "Light", light.toDouble(), "lx"))
                    send(JSONObject().put("t", "telemetry").put("items", items))
                    val l = loc
                    if (l != null && System.currentTimeMillis() - l.time < 10000) {
                        val g = JSONObject().put("t", "gps").put("src", "phone").put("fix", 1).put("recv", Build.MODEL)
                            .put("lat", l.latitude).put("lon", l.longitude).put("mph", l.speed * 2.23694)
                            .put("acc", l.accuracy.toDouble()).put("utc", utc.format(Date(l.time)))
                            .put("sats", l.extras?.getInt("satellites", 0) ?: 0)
                        if (l.hasAltitude()) g.put("alt", l.altitude)
                        if (l.hasBearing()) g.put("course", l.bearing.toDouble())
                        if (heading >= 0) g.put("hdg", heading.toDouble())
                        send(g)
                    } else send(JSONObject().put("t", "gps").put("src", "phone").put("fix", 0).put("recv", Build.MODEL))
                    Thread.sleep(1000)
                }
            } catch (e: Exception) {
                Log.i(MirrorService.TAG, "hub: $e"); onStatus("sensor link: ${e.message}")
                try { Thread.sleep(2000) } catch (_: InterruptedException) {}
            } finally { connected = false; try { s?.close() } catch (_: Exception) {} }
        }
    }
}
