package com.bimo.mirror

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioPlaybackCaptureConfiguration
import android.media.AudioRecord
import android.media.projection.MediaProjection
import android.util.Log
import java.io.BufferedOutputStream
import java.net.InetSocketAddress
import java.net.Socket
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.concurrent.thread

/**
 * The phone's media audio (music, navigation apps, calls are excluded by Android) captured with
 * AudioPlaybackCapture and streamed as raw S16LE mono 16 kHz to TCP 5835: the display plays it on its
 * speaker and the car line-out (audio.c), or the cyberdeck mixes it into its bimo_display sink and
 * forwards it (display_audio.py). Silence is not sent so the car input idles between tracks.
 * Apps that opt out of capture (some streaming services) stay silent here.
 */
class AudioStreamer(private val projection: MediaProjection, private val host: String, private val onStatus: (String) -> Unit) {
    companion object { const val PORT = 5835; const val RATE = 16000; const val CHUNK = 640 /* 20 ms */; const val SILENCE = 180 }
    private val stop = AtomicBoolean(false)
    private var record: AudioRecord? = null
    @Volatile var kbSent = 0L; @Volatile var connected = false

    fun start() { thread(name = "bimo-audio") { loop() } }
    fun stop() { stop.set(true); try { record?.stop() } catch (_: Exception) {} }

    private fun open(): AudioRecord {
        val cfg = AudioPlaybackCaptureConfiguration.Builder(projection)
            .addMatchingUsage(AudioAttributes.USAGE_MEDIA)
            .addMatchingUsage(AudioAttributes.USAGE_GAME)
            .addMatchingUsage(AudioAttributes.USAGE_UNKNOWN)
            .addMatchingUsage(AudioAttributes.USAGE_ASSISTANCE_NAVIGATION_GUIDANCE)
            .build()
        val fmt = AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_16BIT)
            .setSampleRate(RATE).setChannelMask(AudioFormat.CHANNEL_IN_MONO).build()
        return AudioRecord.Builder().setAudioFormat(fmt).setAudioPlaybackCaptureConfig(cfg)
            .setBufferSizeInBytes(RATE * 2).build()
    }

    private fun loud(b: ByteArray, n: Int): Boolean {
        var i = 1
        while (i < n) { val v = b[i].toInt(); if (v > (SILENCE shr 8) || v < -(SILENCE shr 8) - 1) return true; i += 8 }
        return false
    }

    private fun loop() {
        while (!stop.get()) {
            try {
                val rec = open(); record = rec
                rec.startRecording()
                val s = Socket(); s.tcpNoDelay = true
                s.connect(InetSocketAddress(host, PORT), 5000)
                connected = true; onStatus("audio -> $host")
                val out = BufferedOutputStream(s.getOutputStream(), 8192)
                val buf = ByteArray(CHUNK); var lastSound = 0L; var lastKeep = System.currentTimeMillis()
                while (!stop.get()) {
                    val n = rec.read(buf, 0, CHUNK)
                    if (n <= 0) { Thread.sleep(10); continue }
                    val now = System.currentTimeMillis()
                    if (loud(buf, n)) lastSound = now
                    if (now - lastSound < 400) { out.write(buf, 0, n); out.flush(); kbSent += n / 1024 }
                    else if (now - lastKeep > 30000) { out.write(byteArrayOf(0, 0)); out.flush(); lastKeep = now }  // the display drops idle clients after 60 s
                }
                s.close()
            } catch (e: Exception) {
                Log.i(MirrorService.TAG, "audio: $e"); onStatus("audio link: ${e.message}")
                try { Thread.sleep(2000) } catch (_: InterruptedException) {}
            } finally {
                connected = false
                try { record?.stop(); record?.release() } catch (_: Exception) {}
                record = null
            }
        }
    }
}
