#include "main.h"

// Data Structure

QueueHandle_t xQueue;
static TaskHandle_t xBuzzerTaskHandle = NULL;

static TimerHandle_t xDisplayTimer;
static TaskHandle_t xDisplayTaskHandle = NULL;

static EventGroupHandle_t xButtonEventGroup = NULL;


typedef enum {
    LIGHT_MODE_AUTO,
    LIGHT_MODE_MANUAL
} LightMode_t;
static LightMode_t currentLightMode = LIGHT_MODE_AUTO;
static bool manualLedOn = true;


typedef enum {
    DISPLAY_TEMP_HUMIDITY,
    DISPLAY_LIGHT
} DisplayMode_t;
static DisplayMode_t currentDisplayMode = DISPLAY_TEMP_HUMIDITY;

typedef enum {
    temp,
    humidity,
    light
} DataSource_t;

typedef struct
{
    uint32_t ucValue;
    DataSource_t eDataSource;
} Data_t;

DHT11_Data_t dht11_data;

static uint32_t currentTemp = 0;
static uint32_t currentHumidity = 0;
static uint32_t currentLight = 0;

static bool tempValid = false;
static bool humidityValid = false;
static bool lightValid = false;

static int64_t last_mode_interrupt_time_us = 0;
static int64_t last_led_interrupt_time_us = 0;

// Support Function

void oled_dht11_update(uint32_t temperature, uint32_t humidity)
{
    oled_clear();

    // Temperature
    int temp_int = temperature / 10;
    int temp_decimal = temperature % 10;

    oled_draw_large_char(1, 10, 'T');
    oled_draw_large_char(1, 26, ':');
    oled_draw_large_char(1, 42, (temp_int / 10) + '0');
    oled_draw_large_char(1, 58, (temp_int % 10) + '0');
    oled_draw_large_char(1, 74, '.');
    oled_draw_large_char(1, 88, temp_decimal + '0');
    oled_draw_large_char(1, 104, 'C');

    // Humidity
    int hum_int = humidity / 10;
    int hum_decimal = humidity % 10;

    oled_draw_large_char(4, 10, 'H');
    oled_draw_large_char(4, 26, ':');
    oled_draw_large_char(4, 42, (hum_int / 10) + '0');
    oled_draw_large_char(4, 58, (hum_int % 10) + '0');
    oled_draw_large_char(4, 74, '.');
    oled_draw_large_char(4, 88, hum_decimal + '0');
    oled_draw_large_char(4, 104, '%');
}

void oled_light_update(uint32_t lightPercent)
{
    oled_clear();

    oled_draw_large_char(2, 10, 'L');
    oled_draw_large_char(2, 26, ':');

    if (lightPercent == 100) {
        oled_draw_large_char(2, 42, 1 + '0');
        oled_draw_large_char(2, 58, '0');
        oled_draw_large_char(2, 74, '0');
        oled_draw_large_char(2, 90, '%');
    } else {
        oled_draw_large_char(2, 42, (lightPercent / 10) + '0');
        oled_draw_large_char(2, 58, ((lightPercent) % 10) + '0');
        oled_draw_large_char(2, 90, '%');
    }
    
}

static void lightAdjust(const Data_t *data)
{
    static int smoothed = -1;
    static int last_brightness = -1;

    int v = (data->ucValue > 4095) ? 4095 : (int)data->ucValue;
    smoothed = (smoothed < 0) ? v : (smoothed * 3 + v) / 4;         // Tinh trung binh chung voi 3 mau truoc
    int percent = (smoothed * 100) / 4095;
    if (percent < 20) percent = 0;

    if (currentLightMode == LIGHT_MODE_AUTO) {
        if (last_brightness < 0 || abs(percent - last_brightness) >= 3) {
            led_set_brightness(percent);
            last_brightness = percent;
        }
    }
}

static void checkTempAlarm(uint32_t temperature)
{
    static bool alarm_active = true;

    if (alarm_active && temperature > TEMP_ALARM_ON) {
        alarm_active = false;
        xTaskNotifyGive(xBuzzerTaskHandle);
        printf("ALARM: temp too high!\r\n");
    }
    else {
        alarm_active = true;
    }
}

// Callback function 
static void displayTimerCallback(TimerHandle_t xTimer)
{
    if (currentDisplayMode == DISPLAY_TEMP_HUMIDITY) {
        currentDisplayMode = DISPLAY_LIGHT;
    }
    else {
        currentDisplayMode = DISPLAY_TEMP_HUMIDITY;
    }

    xTaskNotifyGive(xDisplayTaskHandle);
}

// ISR
static void IRAM_ATTR vButtonModeHandler(void *pvParameters)
{
    // BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    int64_t current_time_us = esp_timer_get_time();

    if ((current_time_us - last_mode_interrupt_time_us) >= DEBOUNCE_TIME_US) {
        last_mode_interrupt_time_us = current_time_us;

        xEventGroupSetBitsFromISR(xButtonEventGroup, BUTTON_MODE_BIT, &xHigherPriorityTaskWoken);
    }

    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

static void IRAM_ATTR vButtonLedHandler(void *pvParameters)
{
    // BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    int64_t current_time_us = esp_timer_get_time();

    if ((current_time_us - last_led_interrupt_time_us) >= DEBOUNCE_TIME_US) {
        last_led_interrupt_time_us = current_time_us;

        xEventGroupSetBitsFromISR(xButtonEventGroup, BUTTON_LED_BIT, &xHigherPriorityTaskWoken);
    }

    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}


// Ouput task
static void buzzerTask(void *pvParameters)
{
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        printf("BUZZER: Alarm activated!\r\n");

        buzzer_beep_5s();

        printf("BUZZER: Alarm completed.\r\n");
    }
}

static void displayTask(void *pvParameters)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        oled_clear();

        if (currentDisplayMode == DISPLAY_TEMP_HUMIDITY) {

            if (tempValid && humidityValid) {
                oled_dht11_update(currentTemp, currentHumidity);
            }

        } else if (currentDisplayMode == DISPLAY_LIGHT) {

            if (lightValid) {
                uint32_t lightPercent = (currentLight * 100) / 4095;
                oled_light_update(lightPercent);
            }
        }
    }
}


// Input task
static void buttonTask(void *pvParameters)
{
    EventBits_t uxBits;
    const EventBits_t xBitsToWaitFor = (BUTTON_MODE_BIT | BUTTON_LED_BIT);

    for (;;) {
        uxBits = xEventGroupWaitBits(xButtonEventGroup, xBitsToWaitFor, pdTRUE, pdFALSE, portMAX_DELAY);

        // Handle MODE button
        if (uxBits & BUTTON_MODE_BIT) {
            if (currentLightMode == LIGHT_MODE_AUTO) {
                currentLightMode = LIGHT_MODE_MANUAL;

                manualLedOn = true;
                led_set_brightness(MANUAL_BRIGHTNESS);
                printf("=========== LIGHT MODE: MANUAL ===========\r\n");
            }
            else {
                currentLightMode = LIGHT_MODE_AUTO;
                printf("=========== LIGHT MODE: AUTO ===========\r\n");
            }
        }

        // Handle LED button
        if (uxBits & BUTTON_LED_BIT) {
            if (currentLightMode == LIGHT_MODE_MANUAL) {
                manualLedOn = !manualLedOn;
                if (manualLedOn) {
                    led_set_brightness(MANUAL_BRIGHTNESS);
                    printf("MANUAL LED: ON\r\n");
                }
                else {
                    led_set_brightness(0);
                    printf("MANUAL LED: OFF\r\n");
                }
            }
            else {
                printf("LED button ignored in AUTO mode.\r\n");
            }
        }
    }
}

static void dht11SenderTask(void *pvParameters)
{
    BaseType_t xStatus;
    const TickType_t xTicksToWait = pdMS_TO_TICKS(250);

    for (;;)
    {
        if (dht11_read(&dht11_data))
        {
            // Send humidity
            Data_t humidityData = {
                .eDataSource = humidity,
                .ucValue = dht11_data.humidity
            };

            xStatus = xQueueSendToBack(
                xQueue,
                &humidityData,
                xTicksToWait
            );

            if (xStatus != pdPASS)
            {
                printf("Could not send HUMIDITY to the queue.\r\n");
            }

            // Send temperature
            Data_t tempData = {
                .eDataSource = temp,
                .ucValue = dht11_data.temperature
            };

            xStatus = xQueueSendToBack(
                xQueue,
                &tempData,
                xTicksToWait
            );

            if (xStatus != pdPASS)
            {
                printf("Could not send TEMPERATURE to the queue.\r\n");
            }
        }
        else
        {
            printf("ERROR: Failed to read DHT11 data.\r\n");
        }

        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

static void lightSenderTask( void *pvParameters )
{
    BaseType_t xStatus;
    const TickType_t xTicksToWait = pdMS_TO_TICKS( 250 );

    for( ;; )
    {
        uint32_t ligthValue = readLight();

        Data_t lightData = {
            .eDataSource = light,
            .ucValue = ligthValue
        };

        xStatus = xQueueSendToBack( xQueue, &lightData, xTicksToWait );

        if( xStatus != pdPASS )
        {
            printf( "Could not send LIGHT to the queue.\r\n" );
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void vReceiverTask( void *pvParameters )
{
    Data_t xReceivedStructure;
    BaseType_t xStatus;

    // static uint32_t currentTemp = 0;
    // static uint32_t currentHumidity = 0;

    for( ;; )
    {
        xStatus = xQueueReceive(xQueue, &xReceivedStructure, portMAX_DELAY);

        if( xStatus == pdPASS )
        {
            switch (xReceivedStructure.eDataSource) {
                case temp:
                    currentTemp = xReceivedStructure.ucValue;
                    printf("Temperature = %" PRIu32 "\n", currentTemp);
                    tempValid = true;
                    checkTempAlarm(currentTemp);
                    break;
                
                case humidity:
                    currentHumidity = xReceivedStructure.ucValue;
                    printf("Humidity = %" PRIu32 "\n", currentHumidity);
                    humidityValid = true;
                    break;

                case light:
                    currentLight = xReceivedStructure.ucValue;
                    printf("Light = %" PRIu32 "\n", xReceivedStructure.ucValue);
                    lightValid = true;
                    lightAdjust(&xReceivedStructure);
                    break;

                default:
                    break;
            }
        }
        else
        {
            printf( "Could not receive from the queue.\r\n" );
        }
    }
}

void app_main ()
{
    xQueue = xQueueCreate( 5, sizeof( Data_t ) );
    
    xButtonEventGroup = xEventGroupCreate();


    button_init();
    ldr_init();
    dht11_init();
    oled_init();
    led_init();
    buzzer_init();

    xTaskCreate( displayTask, "Display", 4096, NULL, 2, &xDisplayTaskHandle );
    xTaskCreate(buttonTask, "Button", 2048, NULL, 5, NULL);

    xDisplayTimer = xTimerCreate(
        "DisplayTimer",
        pdMS_TO_TICKS(2000),    // periodic timer
        pdTRUE,
        NULL,
        displayTimerCallback
    );

    if (xDisplayTimer != NULL) {
        xTimerStart(xDisplayTimer, 0);
    }

    xTaskCreate( buzzerTask, "Buzzer", 2048, NULL, 6, &xBuzzerTaskHandle );

    xTaskCreate( dht11SenderTask, "DHT11Sender", 4096, NULL, 2, NULL );
    xTaskCreate( lightSenderTask, "LightSender", 4096, NULL, 2, NULL );


    xTaskCreate( vReceiverTask, "Receiver", 4096, NULL, 1, NULL );

    if (gpio_isr_handler_add(BUTTON_MODE_PIN, vButtonModeHandler, NULL) != ESP_OK) 
    {
        printf("Failed to add handler to button mode interrupt. \n");
        return;
    }

    if (gpio_isr_handler_add(BUTTON_LED_PIN, vButtonLedHandler, NULL) != ESP_OK) 
    {
        printf("Failed to add handler to button led interrupt. \n");
        return;
    }
}