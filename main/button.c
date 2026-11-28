#include "button.h"

void button_init(void) {
    gpio_config_t buttonConfig = {
        .pin_bit_mask = (1ULL << BUTTON_MODE_PIN) |
                        (1ULL << BUTTON_LED_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE
    };

    // Configure both buttons
    esp_err_t ret = gpio_config(&buttonConfig);

    if (ret != ESP_OK) {
        printf("Failed to configure button GPIO: %s\n",
               esp_err_to_name(ret));
        return;
    }

    // Install ISR service only once
    ret = gpio_install_isr_service(0);

    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        printf("Failed to install ISR service: %s\n",
               esp_err_to_name(ret));
        return;
    }

    printf("Button GPIO configuration successful!\n");
}