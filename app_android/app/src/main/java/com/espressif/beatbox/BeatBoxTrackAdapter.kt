package com.espressif.beatbox

import android.graphics.Color
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import androidx.recyclerview.widget.RecyclerView
import com.espressif.rainmaker.R

class BeatBoxTrackAdapter(
    private val onTrackClick: (TrackItem) -> Unit
) : RecyclerView.Adapter<BeatBoxTrackAdapter.TrackViewHolder>() {

    private var tracks: List<TrackItem> = emptyList()
    private var currentTrackIndex: Int = 0
    private var isPlaying: Boolean = false

    fun submitList(items: List<TrackItem>, activeIndex: Int, playing: Boolean) {
        tracks = items
        currentTrackIndex = activeIndex
        isPlaying = playing
        notifyDataSetChanged()
    }

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): TrackViewHolder {
        val view = LayoutInflater.from(parent.context)
            .inflate(R.layout.item_beatbox_track, parent, false)
        return TrackViewHolder(view)
    }

    override fun onBindViewHolder(holder: TrackViewHolder, position: Int) {
        val item = tracks[position]
        val isActive = item.index == currentTrackIndex
        holder.bind(item, isActive, isPlaying, onTrackClick)
    }

    override fun getItemCount(): Int = tracks.size

    class TrackViewHolder(itemView: View) : RecyclerView.ViewHolder(itemView) {
        private val tvIndex: TextView = itemView.findViewById(R.id.tv_track_index)
        private val tvName: TextView = itemView.findViewById(R.id.tv_track_name)
        private val tvState: TextView = itemView.findViewById(R.id.tv_track_state)

        fun bind(
            item: TrackItem,
            isActive: Boolean,
            playing: Boolean,
            onClick: (TrackItem) -> Unit
        ) {
            tvIndex.text = "${item.index + 1}."
            tvName.text = item.name
            if (isActive) {
                itemView.setBackgroundColor(Color.parseColor("#1E3A5F"))
                tvName.setTextColor(Color.parseColor("#38BDF8"))
                tvState.text = if (playing) "ĐANG PHÁT" else "ĐÃ CHỌN"
                tvState.setTextColor(Color.parseColor("#38BDF8"))
            } else {
                itemView.setBackgroundColor(Color.parseColor("#0F172A"))
                tvName.setTextColor(Color.parseColor("#F8FAFC"))
                tvState.text = "Phát"
                tvState.setTextColor(Color.parseColor("#94A3B8"))
            }
            itemView.setOnClickListener { onClick(item) }
        }
    }
}

