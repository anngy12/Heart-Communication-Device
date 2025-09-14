#include "exe_servo_mosfet.h"

#define LAST_DELAY_MS         5100
#define M_OSC_ON_MS           5000u
#define M_OSC_OFF_MS          6000u

static int last_sent_bpm = -1;
static absolute_time_t last_send_time;

static uint32_t ir_buffer[MOVING_AVG_SIZE] = {0};
static uint8_t ir_idx = 0, ir_count = 0;

static volatile bool sensor_finger_on = false;
bool sensor_finger_present(void) { return sensor_finger_on; }

static float bpm_buffer[BPM_AVG_SIZE] = {0};
static uint8_t bpm_idx = 0, bpm_count = 0;

static bool prev_above_avg = false;
static absolute_time_t last_peak_time;
static absolute_time_t last_sensor_read;

static bool actuation_enabled = false;
void servo_set_actuation_enabled(bool en) { actuation_enabled = en; }

static bool have_data = false;
void set_have_data(bool en) { have_data = en; }

float bpm_avg = 0;
static bool init_done = false;
static bool mosfets_running = false;
static absolute_time_t group_cycle_end = 0;

static bool finger_on_prev = false;

void servo_mosfet(Servo servos[], Mosfet mosfets[]) {
    if (!init_done) {
        last_peak_time    = get_absolute_time();
        last_sensor_read  = get_absolute_time();
        last_send_time    = get_absolute_time();
        init_done         = true;
    }

    if (absolute_time_diff_us(last_sensor_read, get_absolute_time()) / 1000 > 20) {
        last_sensor_read = get_absolute_time();

        if (max30102_fifo_available() > 0) {
            uint32_t ir = max30102_read_ir_sample();
            if (ir > 0) {
                // Moving Average über IR
                ir_buffer[ir_idx] = ir;
                ir_idx = (ir_idx + 1) % MOVING_AVG_SIZE;
                if (ir_count < MOVING_AVG_SIZE) ir_count++;

                uint64_t sum = 0;
                for (uint8_t i = 0; i < ir_count; i++) sum += ir_buffer[i];
                uint32_t ir_avg = (ir_count ? (sum / ir_count) : 0);

                bool finger_on = (ir_avg >= FINGER_ON_THRESHOLD);
                sensor_finger_on = (ir_avg > FINGER_ON_THRESHOLD);

                if (!finger_on) {
                    if (finger_on_prev) {
                        servo_set_actuation_enabled(false);
                        servo_center_all(servos);
                        prev_above_avg = false;
                    }
                    finger_on_prev = false;
                } else {
                    bool curr_above_avg = ir > ir_avg;
                    if (curr_above_avg && !prev_above_avg) {
                        absolute_time_t now = get_absolute_time();
                        int32_t diff_ms = absolute_time_diff_us(last_peak_time, now) / 1000;
                        if (diff_ms > MIN_PEAK_INTERVAL_MS) {
                            float bpm_instant = 60000.0f / diff_ms;
                            if (bpm_instant >= MIN_VALID_BPM && bpm_instant <= MAX_VALID_BPM) {
                                bpm_buffer[bpm_idx] = bpm_instant;
                                bpm_idx = (bpm_idx + 1) % BPM_AVG_SIZE;
                                if (bpm_count < BPM_AVG_SIZE) bpm_count++;

                                float sum_bpm = 0;
                                for (uint8_t i = 0; i < bpm_count; i++) sum_bpm += bpm_buffer[i];
                                bpm_avg = sum_bpm / bpm_count;

                                printf("Herzfrequenz: %.1f BPM\n", bpm_avg);
                                int bpm_to_send = (int)(bpm_avg + 0.5f);
                                int32_t ms_since = absolute_time_diff_us(last_send_time, now) / 1000;
                                if (bpm_to_send != last_sent_bpm || ms_since >= 1000) {
                                    tcp_server_send_bpm(bpm_to_send);
                                    last_sent_bpm  = bpm_to_send;
                                    last_send_time = now;
                                }
                            }
                            last_peak_time = now;
                        }
                    }
                    prev_above_avg = curr_above_avg;
                    finger_on_prev = true;
                }
            }
        }
    }

    if (have_data) {
        if (!mosfets_running) {
            mosfet_start_oscillate_delayed(mosfets, 0, M_OSC_ON_MS, M_OSC_OFF_MS, 0);
            mosfet_start_oscillate_delayed(mosfets, 1, M_OSC_ON_MS, M_OSC_OFF_MS, 0);
            mosfet_start_oscillate_delayed(mosfets, 2, M_OSC_ON_MS, 500, LAST_DELAY_MS);

            group_cycle_end = delayed_by_ms(get_absolute_time(), LAST_DELAY_MS + M_OSC_ON_MS + M_OSC_OFF_MS);
            printf("Mosfet\n");
            mosfets_running = true;
        } else {
            if (absolute_time_diff_us(get_absolute_time(), group_cycle_end) <= 0) {
                for (int i = 0; i < MOSFET_COUNT; i++) mosfet_stop(mosfets, i);
                mosfets_running = false;
            }
        }
    } else {
        if (mosfets_running) {
            for (int i = 0; i < MOSFET_COUNT; i++) mosfet_stop(mosfets, i);
            mosfets_running = false;
        }
    }

    mosfet_update_all(mosfets);
    if (actuation_enabled)
        servo_tick(servos);
}