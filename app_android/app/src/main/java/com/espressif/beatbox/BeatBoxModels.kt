package com.espressif.beatbox

import com.google.gson.annotations.SerializedName

data class TrackItem(
    @SerializedName("index") val index: Int = 0,
    @SerializedName("name") val name: String = ""
)

data class PlaylistResponse(
    @SerializedName("total") val total: Int = 0,
    @SerializedName("page") val page: Int = 0,
    @SerializedName("limit") val limit: Int = 10,
    @SerializedName("sd_mounted") val sdMounted: Boolean = false,
    @SerializedName("tracks") val tracks: List<TrackItem> = emptyList()
)

data class BeatBoxState(
    @SerializedName("is_playing") val isPlaying: Boolean = false,
    @SerializedName("current_track") val currentTrack: Int = 0,
    @SerializedName("track_count") val trackCount: Int = 0,
    @SerializedName("track_name") val trackName: String = "",
    @SerializedName("sd_mounted") val sdMounted: Boolean = false,
    @SerializedName("sd_status") val sdStatus: String = "Unknown",
    @SerializedName("volume") val volume: Int = 70,
    @SerializedName("led_power") val ledPower: Boolean = true,
    @SerializedName("led_mode") val ledMode: String = "Beat Sync",
    @SerializedName("hue") val hue: Int = 0,
    @SerializedName("saturation") val saturation: Int = 100,
    @SerializedName("brightness") val brightness: Int = 80,
    @SerializedName("beat_custom_color") val beatCustomColor: Boolean = false,
    @SerializedName("pcf8574_ready") val pcf8574Ready: Boolean = false,
    @SerializedName("free_heap") val freeHeap: Long = 0,
    @SerializedName("uptime_s") val uptimeSeconds: Long = 0,
    @SerializedName("pm_mode") val pmMode: String = "ACTIVE",
    @SerializedName("ip") val ip: String = "0.0.0.0"
) {
    companion object {
        fun initialDemo(): BeatBoxState = BeatBoxState(
            isPlaying = false,
            currentTrack = 0,
            trackCount = 3,
            trackName = "01_EDM_Bass_Drop.wav",
            sdMounted = true,
            sdStatus = "Demo Mode (5 bai .wav)",
            volume = 70,
            ledPower = true,
            ledMode = "Beat Sync",
            hue = 195,
            saturation = 100,
            brightness = 80,
            beatCustomColor = false,
            pcf8574Ready = true,
            freeHeap = 173472L,
            uptimeSeconds = 120L,
            pmMode = "ACTIVE (160MHz)",
            ip = "192.168.1.50 (Demo)"
        )
    }
}

