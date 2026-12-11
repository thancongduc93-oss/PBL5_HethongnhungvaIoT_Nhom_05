package com.espressif.beatbox

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class BeatBoxApiClientTest {

    @Test
    fun demoPlaybackAndPlaylistFlow() {
        val client = BeatBoxApiClient(demoMode = true)

        val initial = client.fetchStatus()
        assertFalse(initial.isPlaying)
        assertEquals(0, initial.currentTrack)
        assertEquals("01_EDM_Bass_Drop.wav", initial.trackName)
        assertEquals("Beat Sync", initial.ledMode)

        val playing = client.sendControl(mapOf("action" to "toggle"))
        assertTrue(playing.isPlaying)

        val nextTrack = client.sendControl(mapOf("action" to "next"))
        assertEquals(1, nextTrack.currentTrack)
        assertEquals("02_Lofi_Chill_Beat.wav", nextTrack.trackName)

        val prevTrack = client.sendControl(mapOf("action" to "prev"))
        assertEquals(0, prevTrack.currentTrack)

        val volUpdated = client.sendControl(mapOf("volume" to 45))
        assertEquals(45, volUpdated.volume)

        val page0 = client.fetchPlaylist(page = 0, limit = 3)
        assertEquals(5, page0.total)
        assertEquals(3, page0.tracks.size)
        val page1 = client.fetchPlaylist(page = 1, limit = 3)
        assertEquals(2, page1.tracks.size)
        assertEquals(3, page1.tracks[0].index)

        val selected = client.sendControl(mapOf("track" to 2))
        assertEquals(2, selected.currentTrack)
        assertEquals("03_Party_Pulse_140BPM.wav", selected.trackName)
        assertTrue(selected.isPlaying)
    }

    @Test
    fun demoColorSelectionUxRules() {
        val client = BeatBoxApiClient(demoMode = true)

        // Picking color while in Beat Sync preserves Beat Sync and enables custom beat color
        val beatColor = client.sendControl(mapOf("hue" to 120, "saturation" to 100))
        assertEquals("Beat Sync", beatColor.ledMode)
        assertTrue(beatColor.beatCustomColor)
        assertEquals(120, beatColor.hue)

        // Switching to Rainbow then picking a color automatically enters Chill mode
        val rainbow = client.sendControl(mapOf("led_mode" to "Rainbow"))
        assertEquals("Rainbow", rainbow.ledMode)

        val chillColor = client.sendControl(mapOf("hue" to 0, "saturation" to 100))
        assertEquals("Chill", chillColor.ledMode)
        assertTrue(chillColor.ledPower)
        assertEquals(0, chillColor.hue)
    }

    @Test
    fun parsesFirmwareStatusAndPlaylistJson() {
        val client = BeatBoxApiClient(demoMode = false)
        val statusJson = """
            {
              "is_playing": true,
              "current_track": 1,
              "track_count": 3,
              "track_name": "02_Lofi_Chill_Beat.wav",
              "sd_mounted": true,
              "sd_status": "San sang (3 bai .wav)",
              "volume": 85,
              "led_power": true,
              "led_mode": "Beat Sync",
              "hue": 240,
              "saturation": 100,
              "brightness": 90,
              "beat_custom_color": true,
              "pcf8574_ready": true,
              "free_heap": 173472,
              "uptime_s": 42,
              "pm_mode": "ACTIVE (160MHz)",
              "ip": "192.168.1.88"
            }
        """.trimIndent()
        val st = client.parseStatusJson(statusJson)
        assertTrue(st.isPlaying)
        assertEquals("02_Lofi_Chill_Beat.wav", st.trackName)
        assertEquals(85, st.volume)
        assertEquals(90, st.brightness)
        assertTrue(st.pcf8574Ready)
        assertEquals("192.168.1.88", st.ip)

        val plJson = """
            {"total":3,"page":0,"limit":10,"sd_mounted":true,"tracks":[{"index":0,"name":"01_EDM_Bass_Drop.wav"}]}
        """.trimIndent()
        val pl = client.parsePlaylistJson(plJson)
        assertEquals(3, pl.total)
        assertTrue(pl.sdMounted)
        assertEquals("01_EDM_Bass_Drop.wav", pl.tracks[0].name)
    }
}

