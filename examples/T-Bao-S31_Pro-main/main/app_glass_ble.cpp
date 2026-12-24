#include "app_glass_ble.h"
#include <algorithm>
#include <cstring>
#include "actuator_control.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_ble_api.h"
#include "esp_gatts_api.h"
#include "esp_gatt_common_api.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "motion_manager.h"

namespace {
constexpr uint16_t kAppId=0x31;
constexpr uint32_t kTimeout=700;
constexpr uint8_t kVersion=1;
enum { SVC, CTRL_DECL, CTRL_VAL, STATE_DECL, STATE_VAL, STATE_CCC, COUNT };
const uint16_t primary=ESP_GATT_UUID_PRI_SERVICE, decl=ESP_GATT_UUID_CHAR_DECLARE, ccc=ESP_GATT_UUID_CHAR_CLIENT_CONFIG;
const uint8_t ctrl_props=ESP_GATT_CHAR_PROP_BIT_WRITE|ESP_GATT_CHAR_PROP_BIT_WRITE_NR;
const uint8_t state_props=ESP_GATT_CHAR_PROP_BIT_READ|ESP_GATT_CHAR_PROP_BIT_NOTIFY;
const uint8_t uuid_svc[16]={0x11,0,0,0,0x1a,0x5a,0x12,0x93,0xaa,0x41,0x87,0x31,0x50,0x52,0x54,0x41};
const uint8_t uuid_ctrl[16]={0x12,0,0,0,0x1a,0x5a,0x12,0x93,0xaa,0x41,0x87,0x31,0x50,0x52,0x54,0x41};
const uint8_t uuid_state[16]={0x13,0,0,0,0x1a,0x5a,0x12,0x93,0xaa,0x41,0x87,0x31,0x50,0x52,0x54,0x41};
const uint8_t zero16[16]={}, zero2[2]={};
const uint8_t adv_raw[]={0x02,ESP_BLE_AD_TYPE_FLAG,0x06,0x04,ESP_BLE_AD_TYPE_NAME_CMPL,'C','A','R',0x11,ESP_BLE_AD_TYPE_128SRV_CMPL,0x11,0,0,0,0x1a,0x5a,0x12,0x93,0xaa,0x41,0x87,0x31,0x50,0x52,0x54,0x41};
esp_ble_gap_ext_adv_params_t adv_params = {
    .type = ESP_BLE_GAP_SET_EXT_ADV_PROP_LEGACY_IND,
    .interval_min = ESP_BLE_GAP_ADV_ITVL_MS(20),
    .interval_max = ESP_BLE_GAP_ADV_ITVL_MS(40),
    .channel_map = ADV_CHNL_ALL,
    .own_addr_type = BLE_ADDR_TYPE_PUBLIC,
    .peer_addr_type = BLE_ADDR_TYPE_PUBLIC,
    .peer_addr = {},
    .filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY,
    .tx_power = EXT_ADV_TX_PWR_NO_PREFERENCE,
    .primary_phy = ESP_BLE_GAP_PHY_1M,
    .max_skip = 0,
    .secondary_phy = ESP_BLE_GAP_PHY_1M,
    .sid = 0,
    .scan_req_notif = false,
};

esp_gatts_attr_db_t db[COUNT]={
 {{ESP_GATT_AUTO_RSP},{ESP_UUID_LEN_16,(uint8_t*)&primary,ESP_GATT_PERM_READ,16,16,(uint8_t*)uuid_svc}},
 {{ESP_GATT_AUTO_RSP},{ESP_UUID_LEN_16,(uint8_t*)&decl,ESP_GATT_PERM_READ,1,1,(uint8_t*)&ctrl_props}},
 {{ESP_GATT_RSP_BY_APP},{ESP_UUID_LEN_128,(uint8_t*)uuid_ctrl,ESP_GATT_PERM_WRITE_ENCRYPTED|ESP_GATT_PERM_WRITE_ENC_MITM,16,16,(uint8_t*)zero16}},
 {{ESP_GATT_AUTO_RSP},{ESP_UUID_LEN_16,(uint8_t*)&decl,ESP_GATT_PERM_READ,1,1,(uint8_t*)&state_props}},
 {{ESP_GATT_AUTO_RSP},{ESP_UUID_LEN_128,(uint8_t*)uuid_state,ESP_GATT_PERM_READ_ENCRYPTED,16,16,(uint8_t*)zero16}},
 {{ESP_GATT_AUTO_RSP},{ESP_UUID_LEN_16,(uint8_t*)&ccc,ESP_GATT_PERM_READ|ESP_GATT_PERM_WRITE_ENCRYPTED,2,2,(uint8_t*)zero2}}
};
esp_gatt_if_t gif=ESP_GATT_IF_NONE; uint16_t handles[COUNT]{}, conn=0xffff; bool registered=false,open=false,attrs_ready=false,adv_started=false,notify=false,authorized=false; uint32_t last_control=0;
bool controller_owned=false, bluedroid_owned=false, shutdown_requested=false, disconnect_requested=false;
app_glass_ble_state_t state{};
uint32_t now(){return uint32_t(esp_timer_get_time()/1000);}
uint32_t get32(const uint8_t*p){return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;}
int16_t get16(const uint8_t*p){return int16_t(uint16_t(p[0])|uint16_t(p[1])<<8);}
// The BLE callback, LVGL and the control worker share exactly one session.
SemaphoreHandle_t mutex = nullptr;
TaskHandle_t control_worker = nullptr;
struct Guard {
    Guard() { xSemaphoreTake(mutex, portMAX_DELAY); }
    ~Guard() { xSemaphoreGive(mutex); }
};
struct Control {
    bool pending, enabled, paused, nod;
    uint32_t seq, at;
    int16_t linear, angular;
} latest{};
bool can_arm = false;
bool nod_mode = false;
uint32_t last_state_notify = 0;
void stop(bool close) {
    latest = {};
    can_arm = false;
    if (authorized) motion_manager_glass_stop();
    authorized = false;
    if (close && open) motion_manager_glass_session(false);
    state.linear = state.angular = 0;
    state.input_paused = false;
}
void reset_link() {
    stop(false);
    notify = state.encrypted = state.authenticated = false;
    state.bound = false;
    state.rx_sequence = state.ack_sequence = 0;
    state.fault = false;
    state.nod_mode = false;
    nod_mode = false;
    last_control = 0;
    last_state_notify = 0;
}
void shutdown_stack_locked() {
    if (registered && gif != ESP_GATT_IF_NONE) {
        const esp_err_t e = esp_ble_gatts_app_unregister(gif);
        if (e != ESP_OK) ESP_LOGW("glass_ble", "GATT unregister failed: %s", esp_err_to_name(e));
    }
    registered = false;
    attrs_ready = false;
    adv_started = false;
    gif = ESP_GATT_IF_NONE;
    if (bluedroid_owned) {
        if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED)
            esp_bluedroid_disable();
        if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_INITIALIZED)
            esp_bluedroid_deinit();
        bluedroid_owned = false;
    }
    if (controller_owned) {
        if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_ENABLED)
            esp_bt_controller_disable();
        if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_INITED)
            esp_bt_controller_deinit();
        controller_owned = false;
    }
    shutdown_requested = false;
    disconnect_requested = false;
}
void advertise(){
    if(!open || !attrs_ready || adv_started) return;
    const esp_err_t e = esp_ble_gap_ext_adv_set_params(0, &adv_params);
    if (e != ESP_OK) {
        ESP_LOGW("glass_ble", "set advertising params failed: %s", esp_err_to_name(e));
        return;
    }
    ESP_LOGI("glass_ble", "config extended legacy advertising, service=...0011");
}
void start_adv_data(){
    const esp_err_t e = esp_ble_gap_config_ext_adv_data_raw(
        0, sizeof(adv_raw), adv_raw);
    if (e != ESP_OK)
        ESP_LOGW("glass_ble", "config advertising data failed: %s", esp_err_to_name(e));
}
void gap(esp_gap_ble_cb_event_t e,esp_ble_gap_cb_param_t*p){
 Guard guard;
 if(e==ESP_GAP_BLE_EXT_ADV_SET_PARAMS_COMPLETE_EVT){
     if(p->ext_adv_set_params.status==ESP_BT_STATUS_SUCCESS) start_adv_data();
     else ESP_LOGW("glass_ble","advertising params rejected, status=%d",p->ext_adv_set_params.status);
 }else if(e==ESP_GAP_BLE_EXT_ADV_DATA_SET_COMPLETE_EVT){
     if(p->ext_adv_data_set.status!=ESP_BT_STATUS_SUCCESS){ESP_LOGW("glass_ble","advertising data rejected, status=%d",p->ext_adv_data_set.status);return;}
     if(!open||!attrs_ready)return;
     esp_ble_gap_ext_adv_t adv{0,0,0};
     const esp_err_t r=esp_ble_gap_ext_adv_start(1,&adv);
     if(r!=ESP_OK) ESP_LOGW("glass_ble","start advertising failed: %s",esp_err_to_name(r));
 }else if(e==ESP_GAP_BLE_EXT_ADV_START_COMPLETE_EVT){
     adv_started = p->ext_adv_start.status == ESP_BT_STATUS_SUCCESS;
     if (adv_started) ESP_LOGI("glass_ble","advertising started");
     else ESP_LOGE("glass_ble","advertising start failed, status=%d",p->ext_adv_start.status);
 } else if (e == ESP_GAP_BLE_SEC_REQ_EVT) {
     esp_ble_gap_security_rsp(p->ble_security.ble_req.bd_addr, open && conn != 0xffff);
 } else if (e == ESP_GAP_BLE_NC_REQ_EVT) {
     esp_ble_confirm_reply(p->ble_security.ble_req.bd_addr, open && conn != 0xffff);
 } else if (e == ESP_GAP_BLE_AUTH_CMPL_EVT && open && conn != 0xffff) {
     state.encrypted = state.authenticated = p->ble_security.auth_cmpl.success;
     state.bound = state.encrypted;
     state.error = state.encrypted ? ESP_OK : ESP_FAIL;
     ESP_LOGI("glass_ble", "auth complete success=%d", int(state.encrypted));
     if (!state.encrypted) {
         // Remove only the failed peer bond. This lets the next central
         // connection start a fresh numeric-comparison exchange instead of
         // getting stuck on a stale key until both UIs are reopened.
         esp_ble_remove_bond_device(p->ble_security.auth_cmpl.bd_addr);
         stop(false);
     }
 }
}
void notify_state() {
    if (!notify || conn == 0xffff || !state.authenticated) return;
    uint8_t b[16] = {'G','L','A','S',kVersion,
        uint8_t(((state.fault || state.locked) ? 1 : 0) | (authorized ? 2 : 0) |
                (state.input_paused ? 4 : 0) | (nod_mode ? 8 : 0))};
    for (int i = 0; i < 4; ++i) {
        b[6+i] = uint8_t(state.rx_sequence >> (8*i));
        b[10+i] = uint8_t(state.ack_sequence >> (8*i));
    }
    // Signed percentages, not the truncated low bytes of a +/-1000 command.
    b[14] = uint8_t(state.linear / 10);
    b[15] = uint8_t(state.angular / 10);
    const auto rc = esp_ble_gatts_send_indicate(gif, conn, handles[STATE_VAL], sizeof(b), b, false);
    last_state_notify = now();
    if (rc != ESP_OK) ESP_LOGW("glass_ble", "ACK failed: %s", esp_err_to_name(rc));
}
void gatts(esp_gatts_cb_event_t e, esp_gatt_if_t f, esp_ble_gatts_cb_param_t* p) {
 Guard guard;
 if(e==ESP_GATTS_REG_EVT){gif=f;ESP_LOGI("glass_ble","GATT registered, app=%u",unsigned(kAppId));esp_ble_gap_set_device_name("T-Bao Glass Car");esp_ble_gatts_create_attr_tab(db,f,COUNT,0);return;}
 if(e==ESP_GATTS_CREAT_ATTR_TAB_EVT){
     if(p->add_attr_tab.status!=ESP_GATT_OK){
         ESP_LOGE("glass_ble","GATT attr table failed, status=%d",p->add_attr_tab.status);
         return;
     }
     memcpy(handles,p->add_attr_tab.handles,sizeof(handles));
     esp_ble_gatts_start_service(handles[SVC]);
     attrs_ready=true;
     ESP_LOGI("glass_ble","GATT service ready, handle=%u",unsigned(handles[SVC]));
     if(open)advertise();
     return;
 }
 if (e == ESP_GATTS_CONNECT_EVT) {
     // A legacy advertisement is consumed by the connection, but the
     // controller may still report the instance as active. Stop exactly the
     // instance that was configured so a later disconnect can restart it.
     if (adv_started) {
         uint8_t instance = 0;
         esp_ble_gap_ext_adv_stop(1, &instance);
     }
     adv_started = false;
     if (!open || conn != 0xffff) {
         esp_ble_gatts_close(f, p->connect.conn_id);
         return;
     }
     reset_link();
     conn = p->connect.conn_id;
     state.error = ESP_OK;
     esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_DEFAULT, ESP_PWR_LVL_P9);
     esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, ESP_PWR_LVL_P9);
     esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_CONN_HDL0, ESP_PWR_LVL_P9);
     ESP_LOGI("glass_ble", "central connected, conn=%u", unsigned(conn));
     return;
 }
 if (e == ESP_GATTS_DISCONNECT_EVT) {
     if (p->disconnect.conn_id != conn) return;
     ESP_LOGI("glass_ble", "central disconnected, reason=%u", unsigned(p->disconnect.reason));
     conn = 0xffff;
     disconnect_requested = false;
     reset_link();
     advertise();
     return;
 }
 if (e != ESP_GATTS_WRITE_EVT) return;
 const auto& w = p->write;
 if (w.handle == handles[STATE_CCC]) {
     if (w.conn_id != conn) return;
     notify = open && !w.is_prep && !w.offset && w.len == 2 && w.value[0] == 1 && !w.value[1];
     if (!notify) stop(false);
     ESP_LOGI("glass_ble", "state notifications=%d", int(notify));
     return;  // CCCD uses stack AUTO_RSP
 }
 if (w.handle != handles[CTRL_VAL]) return;
 auto respond = [&](esp_gatt_status_t status) {
     if (w.need_rsp) esp_ble_gatts_send_response(f, w.conn_id, w.trans_id, status, nullptr);
 };
 if (!open || w.conn_id != conn || !notify || !state.authenticated || !state.encrypted) {
     respond(ESP_GATT_ERROR);
     return;
 }
 const auto* v = w.value;
 if (w.is_prep || w.offset || w.len != 16 || !v || memcmp(v, "GLAS", 4) ||
     v[4] != kVersion || v[5] > 1 || v[6] > 1 || v[7] > 1) {
     stop(false);
     respond(ESP_GATT_INVALID_ATTR_LEN);
     return;
 }
 const Control frame{true, bool(v[5]), bool(v[6]), bool(v[7]), get32(v+8), now(), get16(v+12), get16(v+14)};
 if (!frame.seq) {
     respond(ESP_GATT_ERROR);
     return;
 }
 if (state.rx_sequence && int32_t(frame.seq - state.rx_sequence) <= 0) {
     // Re-send the current state for a duplicate sequence. This recovers a
     // lost notification without refreshing the motion watchdog.
     if (frame.seq == state.rx_sequence) notify_state();
     respond(ESP_GATT_OK);
     return;
 }
 if (frame.linear < -1000 || frame.linear > 1000 || frame.angular < -1000 || frame.angular > 1000 ||
     ((!frame.enabled || frame.paused) && (frame.linear || frame.angular))) {
     stop(false);
     respond(ESP_GATT_ERROR);
     return;
 }
 // Never replace an unprocessed STOP with motion. Notification arrives only
 // after the motion worker has accepted or rejected this sequence.
 if (latest.pending && !latest.enabled && frame.enabled) {
     respond(ESP_GATT_ERROR);
     return;
 }
 state.rx_sequence = frame.seq;
 latest = frame;
 respond(ESP_GATT_OK);
 xTaskNotifyGive(control_worker);
}

void apply(const Control& frame, uint32_t age) {
    const bool was_armed = authorized;
    const bool first = !state.ack_sequence;
    const bool was_moving = state.linear || state.angular;
    const bool was_paused = state.input_paused;
    if (!frame.enabled) {
        stop(false);
        state.fault = false;
        state.error = ESP_OK;
        can_arm = !state.locked;
    } else {
        esp_err_t rc = ESP_OK;
     if (state.locked || age >= 80 || (frame.nod && !nod_mode) ||
         (frame.nod && frame.angular)) rc = ESP_ERR_INVALID_STATE;
        if (rc == ESP_OK && !authorized) {
            // A fresh disabled probe followed by an explicit neutral arm.
            if (!can_arm || frame.paused || frame.linear || frame.angular)
                rc = ESP_ERR_INVALID_STATE;
            else rc = motion_manager_glass_arm();
            can_arm = false;
            authorized = rc == ESP_OK;
        }
        if (rc == ESP_OK) {
            motion_request_t r{};
            if (frame.nod) {
                r.linear = 0;
                r.angular = 0;
                const int pulse = ACTUATOR_SERVO_PULSE_CENTER_US +
                    std::clamp(int(frame.linear) * 400 / 1000, -400, 400);
                r.servo_pulse_us = pulse;
            } else {
                r.linear = std::clamp(frame.linear * .001f, -.35f, .35f);
                r.angular = std::clamp(frame.angular * .001f, -.35f, .35f);
                r.servo_pulse_us = ACTUATOR_SERVO_PULSE_CENTER_US;
            }
            r.ttl_ms = kTimeout - age;
            r.ramp_ms = 150;
            r.servo_enabled = frame.nod;
            rc = motion_manager_submit(MOTION_SOURCE_GLASS, &r);
        }
        state.error = rc;
        state.fault = rc != ESP_OK;
        if (state.fault) {
            stop(false);
            ESP_LOGW("glass_ble", "motion rejected seq=%lu: %s", (unsigned long)frame.seq, esp_err_to_name(rc));
        } else {
            state.linear = frame.linear;
            state.angular = frame.angular;
            state.input_paused = frame.paused;
            state.nod_mode = frame.nod;
            last_control = frame.at;
        }
    }
    state.ack_sequence = frame.seq;
    notify_state();
    if (first || was_armed != authorized || was_paused != state.input_paused ||
        was_moving != bool(state.linear || state.angular)) {
        ESP_LOGI("glass_ble", "control rx seq=%lu enabled=%d authorized=%d paused=%d L=%d A=%d",
            (unsigned long)frame.seq, int(frame.enabled), int(authorized), int(frame.paused),
            int(state.linear), int(state.angular));
    }
}
void watchdog(void*) {
    for (;;) {
        /* While the Glass page is closed, do not wake at the control cadence.
         * The task remains allocated so reopening the page is cheap, but it
         * becomes effectively dormant and no longer touches the BLE stack. */
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(registered ? 20 : 1000));
        Guard guard;
        if (!registered) continue;
        if (shutdown_requested) {
            if (adv_started) {
                uint8_t instance = 0;
                esp_ble_gap_ext_adv_stop(1, &instance);
                adv_started = false;
            }
            if (conn != 0xffff) {
                if (!disconnect_requested) {
                    disconnect_requested = true;
                    esp_ble_gatts_close(gif, conn);
                }
                continue;
            }
            shutdown_stack_locked();
            continue;
        }
        const auto t = now();
        if (authorized && t - last_control >= kTimeout) {
            stop(false);
            ESP_LOGW("glass_ble", "control timeout; parked");
        }
        if (authorized && notify && t - last_state_notify >= 100)
            notify_state();
        if (!latest.pending) continue;
        const Control frame = latest;
        latest = {};
        if (open && notify && conn != 0xffff && state.authenticated) apply(frame, t - frame.at);
    }
}
}
extern "C" esp_err_t app_glass_ble_init(void){
 if(registered)return ESP_OK;
 shutdown_requested = false;
 esp_err_t e=ESP_OK;
 const auto bt_status=esp_bt_controller_get_status();
 if(bt_status==ESP_BT_CONTROLLER_STATUS_IDLE){
     esp_bt_controller_config_t cfg=BT_CONTROLLER_INIT_CONFIG_DEFAULT();
     e=esp_bt_controller_init(&cfg);
     if(e!=ESP_OK && e!=ESP_ERR_INVALID_STATE)return e;
     controller_owned = true;
 }
 if(esp_bt_controller_get_status()==ESP_BT_CONTROLLER_STATUS_INITED){
     e=esp_bt_controller_enable(ESP_BT_MODE_BTDM);
     if(e!=ESP_OK && e!=ESP_ERR_INVALID_STATE)return e;
 }
 const auto bd_status=esp_bluedroid_get_status();
 if(bd_status==ESP_BLUEDROID_STATUS_UNINITIALIZED){
     e=esp_bluedroid_init();
     if(e!=ESP_OK && e!=ESP_ERR_INVALID_STATE)return e;
     bluedroid_owned = true;
 }
 if(esp_bluedroid_get_status()==ESP_BLUEDROID_STATUS_INITIALIZED){
     e=esp_bluedroid_enable();
     if(e!=ESP_OK && e!=ESP_ERR_INVALID_STATE)return e;
 }
 if(esp_bluedroid_get_status()!=ESP_BLUEDROID_STATUS_ENABLED)return ESP_ERR_INVALID_STATE;
 esp_ble_auth_req_t auth_req = ESP_LE_AUTH_REQ_SC_MITM_BOND;
 esp_ble_io_cap_t iocap = ESP_IO_CAP_IO;
 uint8_t key_size = 16;
 uint8_t init_key = ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK;
 uint8_t rsp_key = ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK;
 if ((e=esp_ble_gap_set_security_param(ESP_BLE_SM_AUTHEN_REQ_MODE, &auth_req, sizeof(auth_req))) != ESP_OK) return e;
 if ((e=esp_ble_gap_set_security_param(ESP_BLE_SM_IOCAP_MODE, &iocap, sizeof(iocap))) != ESP_OK) return e;
 if ((e=esp_ble_gap_set_security_param(ESP_BLE_SM_MAX_KEY_SIZE, &key_size, sizeof(key_size))) != ESP_OK) return e;
 if ((e=esp_ble_gap_set_security_param(ESP_BLE_SM_SET_INIT_KEY, &init_key, sizeof(init_key))) != ESP_OK) return e;
 if ((e=esp_ble_gap_set_security_param(ESP_BLE_SM_SET_RSP_KEY, &rsp_key, sizeof(rsp_key))) != ESP_OK) return e;
 if (!mutex) mutex = xSemaphoreCreateMutex();
 if (!mutex) return ESP_ERR_NO_MEM;
 if (!control_worker && xTaskCreate(watchdog, "glass_ble", 4096, nullptr, 4, &control_worker) != pdPASS)
     return ESP_ERR_NO_MEM;
 e=esp_ble_gap_register_callback(gap);if(e!=ESP_OK)return e;
 e=esp_ble_gatts_register_callback(gatts);if(e!=ESP_OK)return e;
 e=esp_ble_gatt_set_local_mtu(64);if(e!=ESP_OK)return e;
 e=esp_ble_gatts_app_register(kAppId);if(e!=ESP_OK)return e;
 registered=true;
 return ESP_OK;
}
extern "C" esp_err_t app_glass_ble_open(void) {
    /* BLE is page-scoped: initialize the controller/GATT only when the Glass
     * IMU driving page is entered. */
    if (!registered) {
        const esp_err_t init_ret = app_glass_ble_init();
        if (init_ret != ESP_OK) return init_ret;
    }
    Guard guard;
    if (open) return ESP_OK;
    shutdown_requested = false;
    disconnect_requested = false;
    state.error = motion_manager_glass_session(true);
    if (state.error != ESP_OK) return state.error;
    state.locked = false;
    open = true;
    if (conn == 0xffff) advertise();
    return ESP_OK;
}
extern "C" void app_glass_ble_close(void) {
    if (!registered) return;
    {
        Guard guard;
        stop(true);
        open = notify = false;
        shutdown_requested = true;
        /* BLE API calls are deliberately deferred to the BLE worker. This
         * function is called from an LVGL event/page-switch callback; closing
         * GATT or deinitializing Bluedroid here can wait for a callback that
         * needs the same mutex and freeze the UI task. */
    }
    if (control_worker != nullptr) xTaskNotifyGive(control_worker);
}
extern "C" void app_glass_ble_set_nod_mode(bool enabled_mode) {
    if (!registered) return;
    Guard guard;
    nod_mode = enabled_mode;
    state.nod_mode = nod_mode;
    if (!nod_mode && authorized) {
        stop(false);
        state.error = ESP_OK;
    }
    notify_state();
}
extern "C" void app_glass_ble_stop(void) {
    if (!registered) return;
    Guard guard;
    state.locked = true;  // Local STOP persists until the user reopens the card.
    stop(false);
    notify_state();
}
extern "C" void app_glass_ble_forget(void) { app_glass_ble_stop(); }
extern "C" void app_glass_ble_get_state(app_glass_ble_state_t* out) {
    if (!out) return;
    if (!registered) {
        *out = {};
        out->error = ESP_ERR_INVALID_STATE;
        return;
    }
    Guard guard;
    *out = state;
    out->initialized = true;
    out->open = open;
    out->connected = conn != 0xffff;
    out->authorized = authorized;
    out->last_control_age_ms = authorized ? now() - last_control : UINT32_MAX;
}
