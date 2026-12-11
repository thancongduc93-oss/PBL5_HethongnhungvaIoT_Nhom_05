package com.espressif.beatbox

import com.google.gson.Gson
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import java.io.IOException
import java.util.concurrent.TimeUnit

class BeatBoxApiClient(
    @Volatile var host: String = "beatbox.local",
    @Volatile var demoMode: Boolean = true
) {
    private val gson = Gson()
    private val jsonMediaType = "application/json; charset=utf-8".toMediaType()
    private val httpClient = OkHttpClient.Builder()
        .connectTimeout(2500, TimeUnit.MILLISECONDS)
        .readTimeout(2500, TimeUnit.MILLISECONDS)
        .writeTimeout(2500, TimeUnit.MILLISECONDS)
        .build()

    private val demoTracks = listOf(
        "01_EDM_Bass_Drop.wav",
        "02_Lofi_Chill_Beat.wav",
        "03_Party_Pulse_140BPM.wav",
        "04_Acoustic_Sunrise.wav",
        "05_Synthwave_Night.wav"
    )
    private var demoState = BeatBoxState.initialDemo()

    private fun buildUrl(path: String): String {
        val cleanHost = host.trim()
            .removePrefix("http://")
            .removePrefix("https://")
            .trimEnd('/')
            .ifEmpty { "beatbox.local" }
        return "http://$cleanHost$path"
    }

    @Throws(IOException::class)
    fun fetchStatus(): BeatBoxState {
        if (demoMode) {
            synchronized(this) {
                demoState = demoState.copy(
                    trackCount = demoTracks.size,
                    trackName = demoTracks[demoState.currentTrack],
                    uptimeSeconds = demoState.uptimeSeconds + 1
                )
                return demoState
            }
        }

        val req = Request.Builder()
            .url(buildUrl("/api/status"))
            .get()
            .build()
        httpClient.newCall(req).execute().use { resp ->
            if (!resp.isSuccessful) {
                throw IOException("HTTP ${resp.code}")
            }
            val body = resp.body?.string() ?: "{}"
            return parseStatusJson(body)
        }
    }

    @Throws(IOException::class)
    fun fetchPlaylist(page: Int = 0, limit: Int = 10): PlaylistResponse {
        if (demoMode) {
            val safePage = page.coerceAtLeast(0)
            val safeLimit = limit.coerceAtLeast(1)
            val start = safePage * safeLimit
            val end = (start + safeLimit).coerceAtMost(demoTracks.size)
            val list = if (start < demoTracks.size) {
                (start until end).map { idx -> TrackItem(index = idx, name = demoTracks[idx]) }
            } else {
                emptyList()
            }
            return PlaylistResponse(
                total = demoTracks.size,
                page = safePage,
                limit = safeLimit,
                sdMounted = true,
                tracks = list
            )
        }

        val req = Request.Builder()
            .url(buildUrl("/api/playlist?page=$page&limit=$limit"))
            .get()
            .build()
        httpClient.newCall(req).execute().use { resp ->
            if (!resp.isSuccessful) {
                throw IOException("HTTP ${resp.code}")
            }
            val body = resp.body?.string() ?: "{}"
            return parsePlaylistJson(body)
        }
    }

    @Throws(IOException::class)
    fun sendControl(payload: Map<String, Any>): BeatBoxState {
        if (demoMode) {
            return applyDemoControl(payload)
        }

        val json = gson.toJson(payload)
        val req = Request.Builder()
            .url(buildUrl("/api/control"))
            .post(json.toRequestBody(jsonMediaType))
            .build()
        httpClient.newCall(req).execute().use { resp ->
            if (!resp.isSuccessful) {
                throw IOException("HTTP ${resp.code}")
            }
            val body = resp.body?.string() ?: "{}"
            return parseStatusJson(body)
        }
    }

    fun parseStatusJson(json: String): BeatBoxState {
        return gson.fromJson(json, BeatBoxState::class.java)
    }

    fun parsePlaylistJson(json: String): PlaylistResponse {
        return gson.fromJson(json, PlaylistResponse::class.java)
    }

    @Synchronized
    private fun applyDemoControl(payload: Map<String, Any>): BeatBoxState {
        var st = demoState.copy(trackCount = demoTracks.size)

        when (payload["action"] as? String) {
            "play" -> st = st.copy(isPlaying = true)
            "pause" -> st = st.copy(isPlaying = false)
            "toggle" -> st = st.copy(isPlaying = !st.isPlaying)
            "next" -> {
                val next = (st.currentTrack + 1) % demoTracks.size
                st = st.copy(currentTrack = next, trackName = demoTracks[next])
            }
            "prev" -> {
                val prev = (st.currentTrack - 1 + demoTracks.size) % demoTracks.size
                st = st.copy(currentTrack = prev, trackName = demoTracks[prev])
            }
            "rescan_sd" -> {
                st = st.copy(sdStatus = "Demo Mode (${demoTracks.size} bai .wav)")
            }
        }

        (payload["track"] as? Number)?.toInt()?.let { rawIdx ->
            val idx = rawIdx.coerceIn(0, demoTracks.lastIndex)
            st = st.copy(currentTrack = idx, trackName = demoTracks[idx], isPlaying = true)
        }
        (payload["volume"] as? Number)?.toInt()?.let { vol ->
            st = st.copy(volume = vol.coerceIn(0, 100))
        }
        (payload["led_power"] as? Boolean)?.let { pwr ->
            val mode = if (pwr && st.ledMode == "Off") "Beat Sync" else st.ledMode
            st = st.copy(ledPower = pwr, ledMode = mode)
        }
        (payload["led_mode"] as? String)?.let { mode ->
            st = st.copy(
                ledMode = mode,
                ledPower = mode != "Off",
                beatCustomColor = if (mode == "Beat Sync") false else st.beatCustomColor
            )
        }
        if (payload.containsKey("hue") || payload.containsKey("saturation")) {
            val h = (payload["hue"] as? Number)?.toInt()?.coerceIn(0, 360) ?: st.hue
            val s = (payload["saturation"] as? Number)?.toInt()?.coerceIn(0, 100) ?: st.saturation
            val nextMode = if (st.ledMode == "Beat Sync") "Beat Sync" else "Chill"
            st = st.copy(
                hue = h,
                saturation = s,
                ledPower = true,
                ledMode = nextMode,
                beatCustomColor = if (st.ledMode == "Beat Sync") true else st.beatCustomColor
            )
        }
        (payload["brightness"] as? Number)?.toInt()?.let { bri ->
            st = st.copy(brightness = bri.coerceIn(5, 100))
        }

        val active = st.isPlaying || (st.ledPower && st.ledMode != "Off")
        st = st.copy(pmMode = if (active) "ACTIVE (160MHz)" else "LIGHT-SLEEP (10MHz)")
        demoState = st
        return demoState
    }
}

