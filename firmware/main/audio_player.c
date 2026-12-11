#include "audio_player.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <math.h>
#include <dirent.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "driver/i2s_std.h"
#include "sdmmc_cmd.h"

#include "board_beatbox_c3.h"
#include "player_state.h"
#include "led_controller.h"

static const char *TAG = "audio_player";

#define AUDIO_READ_BUF_BYTES    4096
#define BEAT_COOLDOWN_US        120000LL

typedef struct {
    uint32_t sample_rate;
    uint16_t num_channels;
    uint16_t bits_per_sample;
    uint32_t data_offset;
    uint32_t data_size;
} wav_info_t;

static i2s_chan_handle_t s_tx_chan = NULL;
static uint32_t s_current_i2s_rate = 44100;
static bool s_i2s_enabled = false;
static sdmmc_card_t *s_sd_card = NULL;
static bool s_spi_bus_init = false;
static volatile bool s_rescan_requested = false;

static int cmp_track_names(const void *a, const void *b)
{
    const char *sa = (const char *)a;
    const char *sb = (const char *)b;
    return strcasecmp(sa, sb);
}

static bool has_wav_extension(const char *name)
{
    size_t len = strlen(name);
    if (len < 5) return false;
    if (name[0] == '.') return false; /* Skip hidden/macOS metadata files */
    return (strcasecmp(name + len - 4, ".wav") == 0);
}

static esp_err_t mount_sd_and_scan(void)
{
    if (!s_spi_bus_init) {
        spi_bus_config_t bus_cfg = {
            .mosi_io_num = BEATBOX_SD_MOSI_GPIO,
            .miso_io_num = BEATBOX_SD_MISO_GPIO,
            .sclk_io_num = BEATBOX_SD_SCK_GPIO,
            .quadwp_io_num = -1,
            .quadhd_io_num = -1,
            .max_transfer_sz = 4096,
        };
        esp_err_t err = spi_bus_initialize(BEATBOX_SD_HOST, &bus_cfg, SDSPI_DEFAULT_DMA);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "SPI bus init failed: %s", esp_err_to_name(err));
            player_state_set_sd_tracks(false, "Loi khoi tao SPI", NULL, 0, true);
            return err;
        }
        s_spi_bus_init = true;
    }

    if (s_sd_card) {
        esp_vfs_fat_sdcard_unmount(BEATBOX_SD_MOUNT_POINT, s_sd_card);
        s_sd_card = NULL;
    }

    esp_vfs_fat_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,
        .max_files = 4,
        .allocation_unit_size = 16 * 1024,
        .disk_status_check_enable = true,
    };

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = BEATBOX_SD_HOST;
    host.max_freq_khz = BEATBOX_SD_MAX_FREQ_KHZ;

    sdspi_device_config_t slot_cfg = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_cfg.gpio_cs = BEATBOX_SD_CS_GPIO;
    slot_cfg.host_id = BEATBOX_SD_HOST;

    esp_err_t err = esp_vfs_fat_sdspi_mount(BEATBOX_SD_MOUNT_POINT, &host, &slot_cfg, &mount_cfg, &s_sd_card);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Khong the doc the nho SD (%s) - Che do cho san sang", esp_err_to_name(err));
        player_state_set_sd_tracks(false, "Khong co the SD", NULL, 0, true);
        return err;
    }

    DIR *dir = opendir(BEATBOX_SD_MOUNT_POINT);
    if (!dir) {
        ESP_LOGE(TAG, "Khong mo duoc thu muc %s", BEATBOX_SD_MOUNT_POINT);
        player_state_set_sd_tracks(false, "Loi thu muc SD", NULL, 0, true);
        return ESP_FAIL;
    }

    static char tracks[BEATBOX_MAX_TRACKS][BEATBOX_TRACK_NAME_MAX];
    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL && count < BEATBOX_MAX_TRACKS) {
        if (entry->d_type == DT_DIR) {
            continue;
        }
        if (has_wav_extension(entry->d_name)) {
            snprintf(tracks[count], BEATBOX_TRACK_NAME_MAX, "%.*s", BEATBOX_TRACK_NAME_MAX - 1, entry->d_name);
            count++;
        }
    }
    closedir(dir);

    if (count > 1) {
        qsort(tracks, count, BEATBOX_TRACK_NAME_MAX, cmp_track_names);
    }

    if (count == 0) {
        player_state_set_sd_tracks(true, "SD trong (chua co .wav)", NULL, 0, true);
        ESP_LOGW(TAG, "The SD da gan nhung khong co file .wav nao!");
    } else {
        char status_msg[48];
        snprintf(status_msg, sizeof(status_msg), "San sang (%d bai .wav)", count);
        player_state_set_sd_tracks(true, status_msg, tracks, count, true);
        ESP_LOGI(TAG, "Da quet duoc %d bai nhac .wav tu the SD", count);
    }
    return ESP_OK;
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static bool parse_wav_header(FILE *f, wav_info_t *info)
{
    uint8_t riff[12];
    if (fread(riff, 1, 12, f) != 12) return false;
    if (memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) {
        return false;
    }

    bool got_fmt = false;
    bool got_data = false;
    uint8_t chunk_hdr[8];

    while (fread(chunk_hdr, 1, 8, f) == 8) {
        uint32_t chunk_size = read_le32(chunk_hdr + 4);
        if (memcmp(chunk_hdr, "fmt ", 4) == 0) {
            if (chunk_size < 16) return false;
            uint8_t fmt[16];
            if (fread(fmt, 1, 16, f) != 16) return false;
            uint16_t audio_fmt = read_le16(fmt + 0);
            info->num_channels = read_le16(fmt + 2);
            info->sample_rate = read_le32(fmt + 4);
            info->bits_per_sample = read_le16(fmt + 14);
            if (audio_fmt != 1 || info->bits_per_sample != 16 ||
                (info->num_channels != 1 && info->num_channels != 2) ||
                info->sample_rate < 8000 || info->sample_rate > 48000) {
                ESP_LOGW(TAG, "Unsupported WAV format: fmt=%u ch=%u bits=%u rate=%lu",
                         audio_fmt, info->num_channels, info->bits_per_sample,
                         (unsigned long)info->sample_rate);
                return false;
            }
            if (chunk_size > 16) {
                fseek(f, chunk_size - 16, SEEK_CUR);
            }
            got_fmt = true;
        } else if (memcmp(chunk_hdr, "data", 4) == 0) {
            info->data_offset = (uint32_t)ftell(f);
            info->data_size = chunk_size;
            got_data = true;
            break;
        } else {
            fseek(f, chunk_size + (chunk_size & 1), SEEK_CUR);
        }
    }
    return got_fmt && got_data;
}

static esp_err_t i2s_init_driver(void)
{
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = 12;
    chan_cfg.dma_frame_num = 512;
    chan_cfg.auto_clear = true;

    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, &s_tx_chan, NULL));

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(44100),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = BEATBOX_I2S_BCLK_GPIO,
            .ws = BEATBOX_I2S_LRC_GPIO,
            .dout = BEATBOX_I2S_DIN_GPIO,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_tx_chan, &std_cfg));
    s_current_i2s_rate = 44100;
    s_i2s_enabled = false;
    return ESP_OK;
}

static void i2s_ensure_rate_and_enable(uint32_t sample_rate)
{
    if (!s_tx_chan) return;
    if (sample_rate != s_current_i2s_rate) {
        if (s_i2s_enabled) {
            i2s_channel_disable(s_tx_chan);
            s_i2s_enabled = false;
        }
        i2s_std_clk_config_t clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate);
        if (i2s_channel_reconfig_std_clock(s_tx_chan, &clk_cfg) == ESP_OK) {
            s_current_i2s_rate = sample_rate;
        }
    }
    if (!s_i2s_enabled) {
        i2s_channel_enable(s_tx_chan);
        s_i2s_enabled = true;
    }
}

static void i2s_pause_output(void)
{
    if (s_tx_chan && s_i2s_enabled) {
        i2s_channel_disable(s_tx_chan);
        s_i2s_enabled = false;
    }
}

static void audio_player_task(void *arg)
{
    (void)arg;
    uint8_t *read_buf = malloc(AUDIO_READ_BUF_BYTES);
    int16_t *out_buf = malloc(AUDIO_READ_BUF_BYTES);
    if (!read_buf || !out_buf) {
        ESP_LOGE(TAG, "Out of memory allocating audio buffers!");
        vTaskDelete(NULL);
        return;
    }

    float avg_energy = 12.0f;
    int64_t last_beat_us = 0;

    while (1) {
        if (s_rescan_requested) {
            s_rescan_requested = false;
            i2s_pause_output();
            mount_sd_and_scan();
        }

        player_status_t st;
        player_state_get_status(&st);

        if (!st.sd_mounted || st.track_count == 0 || !st.is_playing) {
            i2s_pause_output();
            led_controller_post_beat(0.0f, false);
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        int track_idx = st.current_track;
        uint32_t playing_gen = st.track_generation;
        char path[128];
        snprintf(path, sizeof(path), "%s/%s", BEATBOX_SD_MOUNT_POINT, st.current_track_name);

        FILE *f = fopen(path, "rb");
        if (!f) {
            ESP_LOGE(TAG, "Khong mo duoc file: %s", path);
            i2s_pause_output();
            player_state_set_sd_tracks(false, "Mat ket noi the SD", NULL, 0, true);
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        setvbuf(f, NULL, _IONBF, 0);

        wav_info_t wav = {0};
        if (!parse_wav_header(f, &wav)) {
            ESP_LOGW(TAG, "File WAV khong hop le: %s", st.current_track_name);
            fclose(f);
            if (st.track_count > 1) {
                player_state_next_track(true);
            } else {
                player_state_set_playing(false, true);
            }
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        ESP_LOGI(TAG, "Phat bai [%d]: %s (%lu Hz, %u ch)",
                 track_idx + 1, st.current_track_name,
                 (unsigned long)wav.sample_rate, wav.num_channels);

        i2s_ensure_rate_and_enable(wav.sample_rate);

        uint32_t bytes_left = wav.data_size;
        bool aborted_by_user = false;
        bool io_error = false;

        while (bytes_left > 0) {
            player_state_get_status(&st);
            if (s_rescan_requested || st.current_track != track_idx ||
                st.track_generation != playing_gen || !st.sd_mounted) {
                aborted_by_user = true;
                break;
            }

            if (!st.is_playing) {
                i2s_pause_output();
                led_controller_post_beat(0.0f, false);
                ESP_LOGI(TAG, "Tam dung bai [%d] (con %lu bytes)", track_idx + 1, (unsigned long)bytes_left);
                while (1) {
                    vTaskDelay(pdMS_TO_TICKS(80));
                    if (s_rescan_requested) {
                        aborted_by_user = true;
                        break;
                    }
                    player_state_get_status(&st);
                    if (st.current_track != track_idx || st.track_generation != playing_gen || !st.sd_mounted) {
                        aborted_by_user = true;
                        break;
                    }
                    if (st.is_playing) {
                        i2s_ensure_rate_and_enable(wav.sample_rate);
                        ESP_LOGI(TAG, "Tiep tuc phat bai [%d]", track_idx + 1);
                        break;
                    }
                }
                if (aborted_by_user) {
                    break;
                }
                continue;
            }

            size_t to_read = (bytes_left > AUDIO_READ_BUF_BYTES) ? AUDIO_READ_BUF_BYTES : bytes_left;
            size_t bytes_read = fread(read_buf, 1, to_read, f);
            if (bytes_read == 0) {
                if (ferror(f)) {
                    io_error = true;
                }
                break;
            }
            bytes_left -= (uint32_t)bytes_read;

            int16_t *pcm_in = (int16_t *)read_buf;
            size_t total_samples = bytes_read / sizeof(int16_t);
            size_t mono_samples = (wav.num_channels == 2) ? (total_samples / 2) : total_samples;
            if (mono_samples == 0) {
                continue;
            }

            /* Quadratic gain (0..220, ~-1.3dB headroom) for perceptual volume control */
            uint32_t vol_u = (uint32_t)st.volume;
            int32_t gain_q8 = (int32_t)((vol_u * vol_u * 220U) / 10000U);

            uint64_t sum_sq = 0;
            for (size_t i = 0; i < mono_samples; i++) {
                int32_t s;
                if (wav.num_channels == 2) {
                    s = ((int32_t)pcm_in[2 * i] + (int32_t)pcm_in[2 * i + 1]) / 2;
                } else {
                    s = pcm_in[i];
                }
                /* Analyze unscaled signal so LED reacts even at low speaker volume */
                int64_t s64 = s;
                sum_sq += (uint64_t)(s64 * s64);

                int32_t scaled = (s * gain_q8) >> 8;
                if (scaled > 32767) scaled = 32767;
                if (scaled < -32768) scaled = -32768;
                out_buf[i] = (int16_t)scaled;
            }

            /* RMS + adaptive Peak Detection */
            float rms = sqrtf((float)(sum_sq / (uint64_t)mono_samples));
            float energy_norm = (rms / 14000.0f) * 100.0f;
            if (energy_norm > 100.0f) energy_norm = 100.0f;

            avg_energy = avg_energy * 0.90f + energy_norm * 0.10f;
            int64_t now_us = esp_timer_get_time();
            bool is_beat = false;
            if (energy_norm > avg_energy * 1.32f && energy_norm > 16.0f &&
                (now_us - last_beat_us) > BEAT_COOLDOWN_US) {
                is_beat = true;
                last_beat_us = now_us;
            }
            led_controller_post_beat(energy_norm, is_beat);

            size_t bytes_written = 0;
            i2s_channel_write(s_tx_chan, out_buf, mono_samples * sizeof(int16_t), &bytes_written, pdMS_TO_TICKS(500));
        }

        fclose(f);

        if (io_error) {
            ESP_LOGE(TAG, "Loi doc SD giua chung (the nho bi rut?)");
            i2s_pause_output();
            player_state_set_sd_tracks(false, "The SD da bi rut", NULL, 0, true);
        } else if (!aborted_by_user) {
            /* Track finished naturally -> advance to next track */
            player_state_next_track(true);
        }
    }
}

esp_err_t audio_player_rescan_sd(void)
{
    s_rescan_requested = true;
    return ESP_OK;
}

esp_err_t audio_player_init(void)
{
    ESP_ERROR_CHECK(i2s_init_driver());
    mount_sd_and_scan();

    BaseType_t ret = xTaskCreate(audio_player_task, "audio_task", 5120, NULL, 10, NULL);
    if (ret != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "Audio player task started (I2S BCLK=%d, LRC=%d, DIN=%d | SD CS=%d)",
             BEATBOX_I2S_BCLK_GPIO, BEATBOX_I2S_LRC_GPIO, BEATBOX_I2S_DIN_GPIO, BEATBOX_SD_CS_GPIO);
    return ESP_OK;
}

