
#include "led.h"
#include "exe_servo_mosfet.h"

int client_ms_since_rx(void);
#define NO_DATA_TIMEOUT_MS 5000
bool sensor_finger_present(void);
#define I2C_SDA     2
#define I2C_SCL     3
#define HUSB238_ADDR 0x08

void setup_husb238_max_power() {
    i2c_init(i2c1, 100 * 1000);
    gpio_set_function(I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(I2C_SDA);
    gpio_pull_up(I2C_SCL);
    uint8_t buf[3] = {0x30, 0x14, 0x05};
    i2c_write_blocking(i2c1, HUSB238_ADDR, buf, 3, false);
}

int main() {
    setup_husb238_max_power();
    stdio_init_all();
    init_led();
    init_client_wifi();
    printf("Client läuft...\n");
    max30102_init();

    Servo servos[SERVO_COUNT];
    servo_init_and_default(servos);
    Mosfet mosfets[MOSFET_COUNT];
    mosfet_init_all(mosfets);

    while (true) {
        poll_client_wifi(&client);
        int new_bpm = 0;
        if (client_take_bpm(&new_bpm) && new_bpm > 0) {
            servo_set_bpm(servos, new_bpm);
        }

        bool have_recent_data = (client_ms_since_rx() <= NO_DATA_TIMEOUT_MS);
        bool finger_on = sensor_finger_present();
        set_have_data(have_recent_data);

        if (!(have_recent_data && finger_on)) {
            servo_center_all(servos);
            servo_set_actuation_enabled(false);
            led_off();
        } else {
            servo_set_actuation_enabled(true);
        }
        if (have_recent_data) led_on();

        servo_mosfet(servos, mosfets);
        sleep_ms(5);
    }
}
