package com.rawr.camera.integration

import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.os.Handler
import android.os.HandlerThread

/** Follows the phone's turning with the gyroscope while MFSR is in use, on a thread of its own. */
class HandMotion(private val context: Context) {
    private val lock = Any()
    private var path = MotionPath()
    private var listener: SensorEventListener? = null
    private var thread: HandlerThread? = null

    @Synchronized
    fun setActive(active: Boolean) {
        if (active == (listener != null)) return
        val manager = context.getSystemService(SensorManager::class.java) ?: return
        if (!active) {
            manager.unregisterListener(listener)
            listener = null
            thread?.quitSafely()
            thread = null
            synchronized(lock) { path = MotionPath() }
            return
        }
        val sensor = manager.getDefaultSensor(Sensor.TYPE_GYROSCOPE) ?: return
        val next = object : SensorEventListener {
            override fun onSensorChanged(event: SensorEvent) =
                synchronized(lock) { path.add(event.timestamp, event.values[0], event.values[1]) }

            override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) = Unit
        }
        val worker = HandlerThread("rawr-hand-motion").apply { start() }
        // 200 Hz: the fastest rate that needs no permission.
        if (manager.registerListener(next, sensor, 5_000, Handler(worker.looper))) {
            listener = next
            thread = worker
        } else {
            worker.quitSafely()
        }
    }

    fun <T> read(block: MotionPath.() -> T): T = synchronized(lock) { path.block() }
}
