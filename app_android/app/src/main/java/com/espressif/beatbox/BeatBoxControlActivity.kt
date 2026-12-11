package com.espressif.beatbox

import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.View
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.SeekBar
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.appcompat.widget.SwitchCompat
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.espressif.rainmaker.R
import com.google.android.material.appbar.MaterialToolbar
import com.larswerkman.holocolorpicker.ColorPicker
import java.util.concurrent.Executors

class BeatBoxControlActivity : AppCompatActivity() {

    companion object {
        const val EXTRA_HOST = "extra_beatbox_host"
        private const val POLL_INTERVAL_MS = 1500L
        private const val PAGE_LIMIT = 8
    }

    private val api = BeatBoxApiClient()
    private val executor = Executors.newSingleThreadExecutor()
    private val mainHandler = Handler(Looper.getMainLooper())

    private lateinit var tvConnBadge: TextView
    private lateinit var swDemoMode: SwitchCompat
    private lateinit var etHost: EditText
    private lateinit var btnConnect: Button
    private lateinit var tvConnError: TextView

    private lateinit var tvNowPlaying: TextView
    private lateinit var tvSdStatus: TextView
    private lateinit var btnPrev: Button
    private lateinit var btnPlayPause: Button
    private lateinit var btnNext: Button
    private lateinit var sbVolume: SeekBar
    private lateinit var tvVolumeVal: TextView

    private lateinit var swLedPower: SwitchCompat
    private lateinit var btnModeBeat: Button
    private lateinit var btnModeRainbow: Button
    private lateinit var btnModeChill: Button
    private lateinit var btnModeOff: Button
    private lateinit var sbBrightness: SeekBar
    private lateinit var tvBrightnessVal: TextView
    private lateinit var colorPicker: ColorPicker
    private lateinit var llSwatches: LinearLayout

    private lateinit var tvPlaylistHeader: TextView
    private lateinit var btnRescanSd: Button
    private lateinit var rvPlaylist: RecyclerView
    private lateinit var btnPagePrev: Button
    private lateinit var tvPageInfo: TextView
    private lateinit var btnPageNext: Button
    private lateinit var tvSysInfo: TextView
    private lateinit var btnDiagTest: Button

    private lateinit var trackAdapter: BeatBoxTrackAdapter

    private var currentState: BeatBoxState = BeatBoxState.initialDemo()
    private var currentPage: Int = 0
    private var totalPages: Int = 1
    private var lastError: String? = null
    private var suppressUiEvents = false

    private var sending = false
    private val queuedPayload = LinkedHashMap<String, Any>()

    private val pollRunnable = object : Runnable {
        override fun run() {
            if (!api.demoMode && !sending && queuedPayload.isEmpty()) {
                refreshStatus()
            }
            mainHandler.postDelayed(this, POLL_INTERVAL_MS)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_beatbox_control)

        bindViews()
        setupToolbar()
        setupColorSwatches()
        setupListeners()

        val passedHost = intent.getStringExtra(EXTRA_HOST)?.trim().orEmpty()
        if (passedHost.isNotEmpty()) {
            etHost.setText(passedHost)
            api.host = passedHost
            api.demoMode = false
            swDemoMode.isChecked = false
        }

        renderState(currentState)
        refreshAll(0)
    }

    override fun onResume() {
        super.onResume()
        mainHandler.postDelayed(pollRunnable, POLL_INTERVAL_MS)
    }

    override fun onPause() {
        super.onPause()
        mainHandler.removeCallbacks(pollRunnable)
    }

    override fun onDestroy() {
        mainHandler.removeCallbacks(pollRunnable)
        executor.shutdownNow()
        super.onDestroy()
    }

    private fun bindViews() {
        tvConnBadge = findViewById(R.id.tv_conn_badge)
        swDemoMode = findViewById(R.id.sw_demo_mode)
        etHost = findViewById(R.id.et_host)
        btnConnect = findViewById(R.id.btn_connect)
        tvConnError = findViewById(R.id.tv_conn_error)

        tvNowPlaying = findViewById(R.id.tv_now_playing)
        tvSdStatus = findViewById(R.id.tv_sd_status)
        btnPrev = findViewById(R.id.btn_prev)
        btnPlayPause = findViewById(R.id.btn_play_pause)
        btnNext = findViewById(R.id.btn_next)
        sbVolume = findViewById(R.id.sb_volume)
        tvVolumeVal = findViewById(R.id.tv_volume_val)

        swLedPower = findViewById(R.id.sw_led_power)
        btnModeBeat = findViewById(R.id.btn_mode_beat)
        btnModeRainbow = findViewById(R.id.btn_mode_rainbow)
        btnModeChill = findViewById(R.id.btn_mode_chill)
        btnModeOff = findViewById(R.id.btn_mode_off)
        sbBrightness = findViewById(R.id.sb_brightness)
        tvBrightnessVal = findViewById(R.id.tv_brightness_val)
        colorPicker = findViewById(R.id.beatbox_color_picker)
        llSwatches = findViewById(R.id.ll_color_swatches)

        tvPlaylistHeader = findViewById(R.id.tv_playlist_header)
        btnRescanSd = findViewById(R.id.btn_rescan_sd)
        rvPlaylist = findViewById(R.id.rv_playlist)
        btnPagePrev = findViewById(R.id.btn_page_prev)
        tvPageInfo = findViewById(R.id.tv_page_info)
        btnPageNext = findViewById(R.id.btn_page_next)
        tvSysInfo = findViewById(R.id.tv_sys_info)
        btnDiagTest = findViewById(R.id.btn_diag_test)

        trackAdapter = BeatBoxTrackAdapter { track ->
            sendCommand(mapOf("track" to track.index))
        }
        rvPlaylist.layoutManager = LinearLayoutManager(this)
        rvPlaylist.adapter = trackAdapter
    }

    private fun setupToolbar() {
        val toolbar: MaterialToolbar = findViewById(R.id.toolbar_beatbox)
        setSupportActionBar(toolbar)
        supportActionBar?.setDisplayHomeAsUpEnabled(true)
        supportActionBar?.setDisplayShowTitleEnabled(false)
        toolbar.setNavigationIcon(R.drawable.ic_arrow_left)
        toolbar.setNavigationOnClickListener { finish() }
    }

    private fun setupColorSwatches() {
        val presets = listOf(
            0 to 100,    // Red
            30 to 100,   // Orange
            60 to 100,   // Yellow
            120 to 100,  // Green
            195 to 100,  // Cyan
            240 to 100,  // Blue
            285 to 100,  // Purple
            0 to 0       // White
        )
        val sizePx = (28 * resources.displayMetrics.density).toInt()
        val marginPx = (5 * resources.displayMetrics.density).toInt()

        presets.forEach { (h, s) ->
            val dot = View(this)
            val lp = LinearLayout.LayoutParams(sizePx, sizePx)
            lp.setMargins(marginPx, 0, marginPx, 0)
            dot.layoutParams = lp
            val rgb = Color.HSVToColor(floatArrayOf(h.toFloat(), s / 100f, 1f))
            dot.background = GradientDrawable().apply {
                shape = GradientDrawable.OVAL
                setColor(rgb)
                setStroke(3, Color.parseColor("#64748B"))
            }
            dot.setOnClickListener {
                sendCommand(mapOf("hue" to h, "saturation" to s))
            }
            llSwatches.addView(dot)
        }
    }

    private fun setupListeners() {
        swDemoMode.setOnCheckedChangeListener { _, isChecked ->
            if (suppressUiEvents) return@setOnCheckedChangeListener
            api.demoMode = isChecked
            api.host = etHost.text.toString()
            refreshAll(0)
        }

        btnConnect.setOnClickListener {
            api.host = etHost.text.toString()
            api.demoMode = false
            suppressUiEvents = true
            swDemoMode.isChecked = false
            suppressUiEvents = false
            refreshAll(0)
        }

        btnPrev.setOnClickListener { sendCommand(mapOf("action" to "prev")) }
        btnPlayPause.setOnClickListener { sendCommand(mapOf("action" to "toggle")) }
        btnNext.setOnClickListener { sendCommand(mapOf("action" to "next")) }
        btnRescanSd.setOnClickListener { sendCommand(mapOf("action" to "rescan_sd")) }

        sbVolume.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(seekBar: SeekBar?, progress: Int, fromUser: Boolean) {
                if (fromUser) {
                    sendCommand(mapOf("volume" to progress))
                }
            }
            override fun onStartTrackingTouch(seekBar: SeekBar?) {}
            override fun onStopTrackingTouch(seekBar: SeekBar?) {}
        })

        swLedPower.setOnCheckedChangeListener { _, isChecked ->
            if (!suppressUiEvents) {
                sendCommand(mapOf("led_power" to isChecked))
            }
        }

        btnModeBeat.setOnClickListener { sendCommand(mapOf("led_mode" to "Beat Sync")) }
        btnModeRainbow.setOnClickListener { sendCommand(mapOf("led_mode" to "Rainbow")) }
        btnModeChill.setOnClickListener { sendCommand(mapOf("led_mode" to "Chill")) }
        btnModeOff.setOnClickListener { sendCommand(mapOf("led_mode" to "Off")) }

        sbBrightness.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(seekBar: SeekBar?, progress: Int, fromUser: Boolean) {
                if (fromUser) {
                    val safe = progress.coerceAtLeast(5)
                    sendCommand(mapOf("brightness" to safe))
                }
            }
            override fun onStartTrackingTouch(seekBar: SeekBar?) {}
            override fun onStopTrackingTouch(seekBar: SeekBar?) {}
        })

        colorPicker.setShowOldCenterColor(false)
        colorPicker.setOnColorSelectedListener { color ->
            if (!suppressUiEvents) {
                val hsv = FloatArray(3)
                Color.colorToHSV(color, hsv)
                sendCommand(
                    mapOf(
                        "hue" to hsv[0].toInt().coerceIn(0, 360),
                        "saturation" to (hsv[1] * 100f).toInt().coerceIn(0, 100)
                    )
                )
            }
        }

        btnPagePrev.setOnClickListener {
            if (currentPage > 0) refreshPlaylist(currentPage - 1)
        }
        btnPageNext.setOnClickListener {
            if (currentPage + 1 < totalPages) refreshPlaylist(currentPage + 1)
        }
        btnDiagTest.setOnClickListener {
            sendCommand(mapOf("action" to "diag_test"))
        }
    }

    private fun refreshAll(page: Int) {
        refreshStatus()
        refreshPlaylist(page)
    }

    private fun refreshStatus() {
        executor.execute {
            try {
                val st = api.fetchStatus()
                mainHandler.post {
                    if (isFinishing || isDestroyed) return@post
                    if (!sending && queuedPayload.isEmpty()) {
                        lastError = null
                        currentState = st
                        renderState(st)
                    }
                }
            } catch (e: Exception) {
                mainHandler.post {
                    if (isFinishing || isDestroyed) return@post
                    lastError = e.message ?: "Khong ket noi duoc"
                    renderConnectionBanner()
                }
            }
        }
    }

    private fun refreshPlaylist(page: Int) {
        executor.execute {
            try {
                val pl = api.fetchPlaylist(page = page, limit = PAGE_LIMIT)
                mainHandler.post {
                    if (isFinishing || isDestroyed) return@post
                    currentPage = pl.page
                    totalPages = if (pl.limit > 0) {
                        ((pl.total + pl.limit - 1) / pl.limit).coerceAtLeast(1)
                    } else 1
                    tvPlaylistHeader.text = if (pl.sdMounted) {
                        "Danh sách nhạc SD (${pl.total} bài .wav)"
                    } else {
                        "Chưa gắn thẻ nhớ SD"
                    }
                    tvPageInfo.text = "Trang ${currentPage + 1} / $totalPages"
                    btnPagePrev.isEnabled = currentPage > 0
                    btnPageNext.isEnabled = (currentPage + 1) < totalPages
                    cachedTracks = pl.tracks
                    trackAdapter.submitList(cachedTracks, currentState.currentTrack, currentState.isPlaying)
                }
            } catch (e: Exception) {
                mainHandler.post {
                    if (isFinishing || isDestroyed) return@post
                    lastError = e.message ?: "Loi tai danh sach"
                    renderConnectionBanner()
                }
            }
        }
    }

    private fun applyOptimistic(payload: Map<String, Any>) {
        var st = currentState
        (payload["volume"] as? Number)?.toInt()?.let { st = st.copy(volume = it.coerceIn(0, 100)) }
        (payload["brightness"] as? Number)?.toInt()?.let { st = st.copy(brightness = it.coerceIn(5, 100)) }
        (payload["led_power"] as? Boolean)?.let { pwr ->
            st = st.copy(ledPower = pwr, ledMode = if (pwr && st.ledMode == "Off") "Beat Sync" else st.ledMode)
        }
        (payload["led_mode"] as? String)?.let { mode ->
            st = st.copy(ledMode = mode, ledPower = mode != "Off")
        }
        if (payload.containsKey("hue") || payload.containsKey("saturation")) {
            val h = (payload["hue"] as? Number)?.toInt() ?: st.hue
            val s = (payload["saturation"] as? Number)?.toInt() ?: st.saturation
            st = st.copy(
                hue = h,
                saturation = s,
                ledPower = true,
                ledMode = if (st.ledMode == "Beat Sync") "Beat Sync" else "Chill"
            )
        }
        currentState = st
        renderState(st)
    }

    private fun sendCommand(payload: Map<String, Any>) {
        applyOptimistic(payload)

        if (sending) {
            queuedPayload.putAll(payload)
            return
        }

        sending = true
        sendNextInQueue(LinkedHashMap(payload))
    }

    private fun sendNextInQueue(currentPayload: Map<String, Any>) {
        executor.execute {
            try {
                val next = api.sendControl(currentPayload)
                val rescan = currentPayload["action"] == "rescan_sd"
                mainHandler.post {
                    if (isFinishing || isDestroyed) return@post
                    lastError = null
                    if (queuedPayload.isEmpty()) {
                        currentState = next
                        renderState(next)
                        sending = false
                    } else {
                        val nextBatch = LinkedHashMap(queuedPayload)
                        queuedPayload.clear()
                        sendNextInQueue(nextBatch)
                    }
                    if (rescan) {
                        mainHandler.postDelayed({ refreshPlaylist(0) }, 300)
                    } else {
                        trackAdapter.submitList(
                            getCurrentListSnapshot(),
                            currentState.currentTrack,
                            currentState.isPlaying
                        )
                    }
                }
            } catch (e: Exception) {
                mainHandler.post {
                    queuedPayload.clear()
                    sending = false
                    if (isFinishing || isDestroyed) return@post
                    lastError = e.message ?: "Loi gui lenh"
                    renderConnectionBanner()
                }
            }
        }
    }

    private var cachedTracks: List<TrackItem> = emptyList()

    private fun getCurrentListSnapshot(): List<TrackItem> {
        return cachedTracks
    }

    private fun renderConnectionBanner() {
        when {
            api.demoMode -> {
                tvConnBadge.text = "Demo"
                tvConnBadge.backgroundTintList = ColorStateList.valueOf(Color.parseColor("#334155"))
                tvConnError.visibility = View.GONE
            }
            lastError == null -> {
                tvConnBadge.text = "Online"
                tvConnBadge.backgroundTintList = ColorStateList.valueOf(Color.parseColor("#166534"))
                tvConnError.visibility = View.GONE
            }
            else -> {
                tvConnBadge.text = "Offline"
                tvConnBadge.backgroundTintList = ColorStateList.valueOf(Color.parseColor("#9A3412"))
                tvConnError.text = "Lỗi kết nối: $lastError"
                tvConnError.visibility = View.VISIBLE
            }
        }
    }

    private fun renderState(st: BeatBoxState) {
        suppressUiEvents = true
        renderConnectionBanner()

        tvNowPlaying.text = if (st.trackName.isEmpty()) "Chưa có file .wav trên thẻ SD" else st.trackName
        val playTxt = if (st.isPlaying) "Đang phát" else "Tạm dừng"
        tvSdStatus.text = "$playTxt • ${st.sdStatus}"
        btnPlayPause.text = if (st.isPlaying) "Tạm dừng" else "Phát nhạc"

        sbVolume.progress = st.volume.coerceIn(0, 100)
        tvVolumeVal.text = "${st.volume}%"

        swLedPower.isChecked = st.ledPower
        sbBrightness.progress = st.brightness.coerceIn(5, 100)
        tvBrightnessVal.text = "${st.brightness}%"

        val modeColorActive = ColorStateList.valueOf(Color.parseColor("#0284C7"))
        val modeColorIdle = ColorStateList.valueOf(Color.parseColor("#334155"))
        btnModeBeat.backgroundTintList = if (st.ledMode == "Beat Sync") modeColorActive else modeColorIdle
        btnModeRainbow.backgroundTintList = if (st.ledMode == "Rainbow") modeColorActive else modeColorIdle
        btnModeChill.backgroundTintList = if (st.ledMode == "Chill") modeColorActive else modeColorIdle
        btnModeOff.backgroundTintList = if (st.ledMode == "Off") modeColorActive else modeColorIdle

        val rgb = Color.HSVToColor(floatArrayOf(st.hue.toFloat(), st.saturation / 100f, 1f))
        colorPicker.color = rgb

        val heapKb = st.freeHeap / 1024L
        val pcfStr = if (st.pcf8574Ready) "Đã kết nối" else "Dùng BOOT GPIO9"
        tvSysInfo.text = "IP: ${st.ip} | Free Heap: $heapKb KB\n" +
            "Uptime: ${st.uptimeSeconds} s | PM: ${st.pmMode}\n" +
            "Nút vật lý PCF8574: $pcfStr"

        suppressUiEvents = false
    }
}
