#include "bluetooth.h"

#include <inttypes.h>
#include <stdint.h>

#include "esp_bt.h"
#include "esp_check.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_log.h"
#include "esp_spp_api.h"
#include "nvs_flash.h"

#define BT_DEVICE_NAME  "DrLock"
#define SPP_SERVER_NAME "DrLock_SPP"

static const char *TAG = "BLUETOOTH";

static volatile bool s_connected = false;
static volatile bool s_tx_busy = false;
static volatile bool s_congested = false;
static uint32_t s_spp_handle = 0;
static uint8_t s_tx_byte = 0;

static void spp_callback(esp_spp_cb_event_t event, esp_spp_cb_param_t *param)
{
    switch (event) {
        case ESP_SPP_INIT_EVT:
            if (param->init.status == ESP_SPP_SUCCESS) {
                ESP_LOGI(TAG, "SPP initialized");
                esp_err_t err = esp_spp_start_srv(
                    ESP_SPP_SEC_AUTHENTICATE,
                    ESP_SPP_ROLE_SLAVE,
                    0,
                    SPP_SERVER_NAME
                );
                if (err != ESP_OK) {
                    ESP_LOGE(TAG, "esp_spp_start_srv failed: %s", esp_err_to_name(err));
                }
            } else {
                ESP_LOGE(TAG, "SPP init failed, status=%d", param->init.status);
            }
            break;

        case ESP_SPP_START_EVT:
            if (param->start.status == ESP_SPP_SUCCESS) {
                ESP_ERROR_CHECK(esp_bt_gap_set_device_name(BT_DEVICE_NAME));
                ESP_ERROR_CHECK(
                    esp_bt_gap_set_scan_mode(
                        ESP_BT_CONNECTABLE,
                        ESP_BT_GENERAL_DISCOVERABLE
                    )
                );
                ESP_LOGI(TAG, "SPP server started; device name: %s", BT_DEVICE_NAME);
            } else {
                ESP_LOGE(TAG, "SPP server start failed, status=%d", param->start.status);
            }
            break;

        case ESP_SPP_SRV_OPEN_EVT:
            if (param->srv_open.status == ESP_SPP_SUCCESS) {
                s_spp_handle = param->srv_open.handle;
                s_connected = true;
                s_tx_busy = false;
                s_congested = false;
                ESP_LOGI(TAG, "SPP client connected, handle=%" PRIu32, s_spp_handle);
            }
            break;

        case ESP_SPP_CLOSE_EVT:
            s_connected = false;
            s_tx_busy = false;
            s_congested = false;
            s_spp_handle = 0;
            ESP_LOGI(TAG, "SPP client disconnected");
            break;

        case ESP_SPP_WRITE_EVT:
            s_congested = param->write.cong;
            s_tx_busy = false;
            break;

        case ESP_SPP_CONG_EVT:
            s_congested = param->cong.cong;
            break;

        case ESP_SPP_DATA_IND_EVT:
            /* For now, phone -> DrLock traffic is diagnostic only. */
            ESP_LOGI(TAG, "RX from phone: %d byte(s)", param->data_ind.len);
            if (param->data_ind.len > 0) {
                ESP_LOG_BUFFER_HEXDUMP(TAG,
                                       param->data_ind.data,
                                       param->data_ind.len,
                                       ESP_LOG_INFO);
            }
            break;

        default:
            break;
    }
}

static void gap_callback(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    switch (event) {
        case ESP_BT_GAP_AUTH_CMPL_EVT:
            if (param->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS) {
                ESP_LOGI(TAG, "Bluetooth authentication successful");
            } else {
                ESP_LOGW(TAG, "Bluetooth authentication failed, status=%d",
                         param->auth_cmpl.stat);
            }
            break;

        /*
         * Development mode: SSP Just Works / NoInputNoOutput.
         * This is intentionally simple for bring-up and is NOT the final
         * security model for a door-lock product.
         */
        case ESP_BT_GAP_CFM_REQ_EVT:
            esp_bt_gap_ssp_confirm_reply(param->cfm_req.bda, true);
            break;

        default:
            break;
    }
}

esp_err_t bluetooth_init(void)
{
    esp_err_t ret;

    ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
        ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_RETURN_ON_ERROR(nvs_flash_erase(), TAG, "NVS erase failed");
        ret = nvs_flash_init();
    }
    ESP_RETURN_ON_ERROR(ret, TAG, "NVS init failed");

    /* Current firmware uses Bluetooth Classic only. */
    ret = esp_bt_controller_mem_release(ESP_BT_MODE_BLE);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "BLE memory release returned: %s", esp_err_to_name(ret));
    }

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();

    ESP_RETURN_ON_ERROR(
        esp_bt_controller_init(&bt_cfg),
        TAG,
        "BT controller init failed"
    );

    ESP_RETURN_ON_ERROR(
        esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT),
        TAG,
        "BT controller enable failed"
    );

    esp_bluedroid_config_t bluedroid_cfg = BT_BLUEDROID_INIT_CONFIG_DEFAULT();

    ESP_RETURN_ON_ERROR(
        esp_bluedroid_init_with_cfg(&bluedroid_cfg),
        TAG,
        "Bluedroid init failed"
    );

    ESP_RETURN_ON_ERROR(
        esp_bluedroid_enable(),
        TAG,
        "Bluedroid enable failed"
    );

    ESP_RETURN_ON_ERROR(
        esp_bt_gap_register_callback(gap_callback),
        TAG,
        "BT GAP callback registration failed"
    );

    ESP_RETURN_ON_ERROR(
        esp_spp_register_callback(spp_callback),
        TAG,
        "SPP callback registration failed"
    );

    esp_spp_cfg_t spp_cfg = {
        .mode = ESP_SPP_MODE_CB,
        .enable_l2cap_ertm = true,
        .tx_buffer_size = 0
    };

    ESP_RETURN_ON_ERROR(
        esp_spp_enhanced_init(&spp_cfg),
        TAG,
        "SPP init failed"
    );

    /* Development pairing: SSP Just Works. */
    esp_bt_io_cap_t io_cap = ESP_BT_IO_CAP_NONE;
    ESP_RETURN_ON_ERROR(
        esp_bt_gap_set_security_param(
            ESP_BT_SP_IOCAP_MODE,
            &io_cap,
            sizeof(io_cap)
        ),
        TAG,
        "BT security parameter setup failed"
    );

    ESP_LOGI(TAG, "Bluetooth Classic SPP initialization started");
    return ESP_OK;
}

bool bluetooth_is_connected(void)
{
    return s_connected;
}

esp_err_t bluetooth_send_char(char c)
{
    if (!s_connected || s_spp_handle == 0) {
        return ESP_ERR_INVALID_STATE;
    }

    if (s_tx_busy || s_congested) {
        return ESP_ERR_INVALID_STATE;
    }

    s_tx_busy = true;
    s_tx_byte = (uint8_t)c;

    esp_err_t ret = esp_spp_write(
        s_spp_handle,
        1,
        &s_tx_byte
    );

    if (ret != ESP_OK) {
        s_tx_busy = false;
    }

    return ret;
}
