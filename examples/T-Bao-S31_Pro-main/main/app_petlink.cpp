#include "app_petlink.h"
#include "app_glasslink.h"
#include "motion_behavior.h"
#include <new>
#include <cmath>
#include "PetLink.h"
#include "PetLinkDrive.h"
#include "app_face_follow.h"
#include "battery_monitor.h"
#include "motion_manager.h"
#include "actuator_control.h"
#include "wifi_provisioning.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"

namespace {
using petlink::Profile;
bool workerLive=false; // 与 desiredOpen 的启动/退出交接由 viewMux 保护。
uint32_t commands=0;
uint8_t requestedEvent=0;
bool blocked=true,opened=false,desiredOpen=false,gated=false;
esp_err_t initError=ESP_OK;
int16_t cachedBattery=-1;
bool cachedProtection=false;
uint32_t lastBattery=0;
Profile desiredProfile=Profile::Ring;
bool glassMode=false,keyboardMode=false,glassAllowed=false;
bool spinning=false;
uint32_t spinStarted=0;
portMUX_TYPE viewMux=portMUX_INITIALIZER_UNLOCKED;
petlink::Snapshot ringView,glassView,keyboardView;
app_glasslink_state_t glassExtra{};
void request(uint32_t mask) { __atomic_fetch_or(&commands,mask,__ATOMIC_RELEASE); }
bool arm() {
    if(!opened || !__atomic_load_n(&desiredOpen,__ATOMIC_ACQUIRE) ||
        (glassMode && !__atomic_load_n(&glassAllowed,__ATOMIC_ACQUIRE)) ||
        (__atomic_load_n(&commands,__ATOMIC_ACQUIRE)&(2|16)) ||
        (glassMode ? motion_manager_glass_arm() : motion_manager_ring_arm())!=ESP_OK) return false;
    __atomic_store_n(&blocked,false,__ATOMIC_RELEASE);
    return true;
}
void stop() {
    __atomic_store_n(&blocked,true,__ATOMIC_RELEASE);
    __atomic_store_n(&spinning,false,__ATOMIC_RELEASE);
    // Keyboard and ring share the mutually exclusive handheld drive slot.
    motion_manager_ring_stop();
    if(__atomic_load_n(&desiredProfile,__ATOMIC_ACQUIRE)==Profile::Glass) motion_manager_glass_stop();
}
bool control(int16_t linear,int16_t angular) {
    if(__atomic_load_n(&blocked,__ATOMIC_ACQUIRE) || !opened) return false;
    // 指环保留完整量程，键盘和眼镜分别限速。
    motion_request_t r{};
    r.linear=float(linear)*petlink::kRingLinearScale;
    r.angular=float(angular)*petlink::kRingAngularScale;
    r.ttl_ms=petlink::kControlTimeout; r.ramp_ms=150;
    r.servo_pulse_us=ACTUATOR_SERVO_PULSE_CENTER_US;
    if(glassMode) {
        if(!__atomic_load_n(&glassAllowed,__ATOMIC_ACQUIRE)) return false;
        // 普通手势限速；Spin360 单独沿用已有动作参数，不修改 Ring 全量程。
        r.linear=fmaxf(-0.35f,fminf(0.35f,r.linear));
        r.angular=fmaxf(-0.35f,fminf(0.35f,r.angular));
        if(__atomic_load_n(&spinning,__ATOMIC_ACQUIRE)) return false;
    }
    if(keyboardMode) {
        r.linear=fmaxf(-0.55f,fminf(0.55f,r.linear));
        // KEY2 为正角速度。保留右转与直行的响应，只减小左转差速和起步冲击。
        // 手持遥控的起转补偿为 40%，原地左转 0.20 对应目标 PWM 52%。
        constexpr float leftLimit=0.20f;
        r.angular=fmaxf(-0.45f,fminf(leftLimit,r.angular));
        if(r.angular>0.0f) r.ramp_ms=360;
    }
    return motion_manager_submit(glassMode ? MOTION_SOURCE_GLASS : MOTION_SOURCE_RING,&r)==ESP_OK;
}
petlink::CarInfo info() {
    motion_state_t motion{}; motion_manager_get_state(&motion);
    const uint32_t now=uint32_t(esp_timer_get_time()/1000);
    if(now-lastBattery>=1000) {
        lastBattery=now; battery_monitor_state_t battery{};
        const bool fresh=battery_monitor_get_state(&battery)==ESP_OK && battery.valid && !battery.data_stale;
        cachedBattery=fresh && battery.battery_percent>=0 && battery.battery_percent<=100 ? battery.battery_percent : -1;
        if(fresh) cachedProtection=battery.low_voltage_warning || battery.shutdown_countdown_active;
    }
    return {cachedBattery,motion.available && gated && !cachedProtection && (!glassMode || __atomic_load_n(&glassAllowed,__ATOMIC_ACQUIRE)),motion.faulted || cachedProtection};
}
bool event(uint8_t value) {
    if(!opened || keyboardMode || value<1 || value>(glassMode ? 7 : 6) || (__atomic_load_n(&commands,__ATOMIC_ACQUIRE)&(2|16|32))) return false;
    if(glassMode) {
        if(value!=7 || !gated || cachedProtection ||
            !__atomic_load_n(&glassAllowed,__ATOMIC_ACQUIRE)) return false;
        if(__atomic_load_n(&spinning,__ATOMIC_ACQUIRE)) return true;
        if(motion_manager_glass_arm()!=ESP_OK) return false;
        spinStarted=uint32_t(esp_timer_get_time()/1000);
        __atomic_store_n(&spinning,true,__ATOMIC_RELEASE);
        if(motion_behavior_glass_spin_step(0)!=ESP_OK) { stop(); return false; }
        return true;
    }
    // 跑跑、拥抱、悄悄话等只在屏幕演出，绝不自动驱动车轮。
    // 没有运动权限也能正常打招呼，只省略实体点头。
    if(value!=1 || !gated || cachedProtection) return true;
    motion_segment_t segments[3]{};
    motion_state_t current{}; motion_manager_get_state(&current);
    int center=current.current_servo_pulse_us;
    if(center<ACTUATOR_SERVO_PULSE_MIN_US || center>ACTUATOR_SERVO_PULSE_MAX_US) center=1500;
    for(int i=0;i<3;++i) {
        segments[i].servo_enabled=true;
        int pulse=center+(i==1 ? -80 : i==0 ? 80 : 0);
        if(pulse<ACTUATOR_SERVO_PULSE_MIN_US) pulse=ACTUATOR_SERVO_PULSE_MIN_US;
        if(pulse>ACTUATOR_SERVO_PULSE_MAX_US) pulse=ACTUATOR_SERVO_PULSE_MAX_US;
        segments[i].servo_pulse_us=pulse; segments[i].duration_ms=350; segments[i].ramp_ms=150;
    }
    const esp_err_t result=motion_manager_start_sequence(MOTION_SOURCE_RING,segments,3);
    if(result!=ESP_OK) ESP_LOGW("PETLINK","head wave skipped: %s",esp_err_to_name(result));
    return true; // 屏幕招手不因实体舵机不可用而失去反馈。
}
void run(void* context) {
    petlink::Endpoint* endpoint=static_cast<petlink::Endpoint*>(context);
    bool initialized=false,closing=false;
    esp_err_t err=ESP_OK;
    uint32_t retryAt=0;
    TickType_t wake=xTaskGetTickCount();
    for(;;) {
        const uint32_t now=uint32_t(esp_timer_get_time()/1000);
        const uint32_t cmd=__atomic_exchange_n(&commands,0,__ATOMIC_ACQ_REL);
        const bool wanted=__atomic_load_n(&desiredOpen,__ATOMIC_ACQUIRE);
        const Profile profile=__atomic_load_n(&desiredProfile,__ATOMIC_ACQUIRE);
        const bool targetGlass=profile==Profile::Glass;
        const bool switching=glassMode!=targetGlass || keyboardMode!=(profile==Profile::Keyboard);
        if((cmd&2) || (opened && (!wanted || switching))) {
            stop();
            if(initialized) {
                /* Close the ESP-NOW endpoint once, then poll only while its
                 * radio teardown is pending. The old code polled here and
                 * again below, and continued polling forever after the page
                 * had already exited. */
                endpoint->close();
                closing=true;
            }
            opened=false;
            if(glassMode) motion_manager_glass_session(false);
            else motion_manager_ring_session(false);
            gated=false;
        }
        if(closing) {
            endpoint->poll();
            if(endpoint->radioIdle()) {
                closing=false;
                wifi_petlink_leave();
            }
        }
        // Do not deliver commands from the retiring page to the next profile.
        if(wanted && !(cmd&2) && !opened && !closing && int32_t(now-retryAt)>=0) {
            err=wifi_prepare_petlink();
            petlink::Callbacks cb; cb.arm=arm; cb.control=control; cb.stop=stop; cb.info=info; cb.event=event;
            if(err==ESP_OK) {
                if(!initialized) { err=endpoint->begin(true,cb,profile); initialized=err==ESP_OK; }
                else err=endpoint->selectProfile(profile);
            }
            if(err==ESP_OK && __atomic_load_n(&desiredOpen,__ATOMIC_ACQUIRE) &&
                profile==__atomic_load_n(&desiredProfile,__ATOMIC_ACQUIRE)) {
                glassMode=targetGlass;
                keyboardMode=profile==Profile::Keyboard;
                app_face_follow_stop();
                gated=(glassMode ? motion_manager_glass_session(true) : motion_manager_ring_session(true))==ESP_OK;
                const esp_err_t radio=wifi_petlink_enter();
                if(radio!=ESP_OK) {
                    if(glassMode) motion_manager_glass_session(false);
                    else motion_manager_ring_session(false);
                    gated=false; wifi_petlink_leave(); err=radio; retryAt=now+3000;
                } else { opened=true; endpoint->open(); }
            }
            __atomic_store_n(&initError,err,__ATOMIC_RELEASE);
            if(err!=ESP_OK) retryAt=now+3000;
        }
        if(initialized && opened) {
            if(cmd&4) endpoint->pair();
            if(cmd&8) endpoint->confirm();
            if(cmd&16) endpoint->stop();
            if(cmd&32) endpoint->forget();
            const uint8_t action=__atomic_exchange_n(&requestedEvent,0,__ATOMIC_ACQ_REL);
            if(action && !(cmd&(2|16|32))) endpoint->event(action);
            endpoint->poll();
        }
        if(!opened) {
            if(!closing && !wanted) {
                // Finish the Goodbye window before removing Wi-Fi callbacks.
                // A quick re-entry either reuses this worker or starts a new one
                // after teardown, never two simultaneous ESP-NOW owners.
                if(initialized) {
                    endpoint->shutdownRadio();
                    initialized=false;
                }
                portENTER_CRITICAL(&viewMux);
                const bool retire=!__atomic_load_n(&desiredOpen,__ATOMIC_ACQUIRE);
                if(retire) workerLive=false;
                portEXIT_CRITICAL(&viewMux);
                endpoint->~Endpoint();
                if(retire) {
                    heap_caps_free(endpoint);
                    vTaskDeleteWithCaps(nullptr);
                    return;
                }
                new(endpoint) petlink::Endpoint();
                retryAt=0;
            }
            vTaskDelayUntil(&wake,pdMS_TO_TICKS(50));
            continue;
        }
        auto snapshot=endpoint->snapshot();
        const uint32_t spinNow=uint32_t(esp_timer_get_time()/1000);
        if(__atomic_load_n(&spinning,__ATOMIC_ACQUIRE)) {
            const bool expired=spinNow-spinStarted>=motion_behavior_spin_duration_ms();
            if(expired || !opened || !snapshot.connected || snapshot.businessAge>=700 ||
                cachedProtection || !__atomic_load_n(&glassAllowed,__ATOMIC_ACQUIRE) ||
                motion_behavior_glass_spin_step(spinNow-spinStarted)!=ESP_OK) {
                stop(); endpoint->stop();
            }
        }
        portENTER_CRITICAL(&viewMux);
        if(glassMode) {
            glassView=snapshot;
            glassExtra.enabled=__atomic_load_n(&glassAllowed,__ATOMIC_ACQUIRE);
            glassExtra.spinning=__atomic_load_n(&spinning,__ATOMIC_ACQUIRE);
            glassExtra.spin_elapsed_ms=glassExtra.spinning ? spinNow-spinStarted : 0;
            glassExtra.spin_duration_ms=motion_behavior_spin_duration_ms();
            glassExtra.gesture=glassExtra.spinning ? 5 : snapshot.linear>0 ? 1 : snapshot.linear<0 ? 2 : snapshot.angular>0 ? 3 : snapshot.angular<0 ? 4 : 0;
        } else if(keyboardMode) keyboardView=snapshot;
        else ringView=snapshot;
        portEXIT_CRITICAL(&viewMux);
        static petlink::Phase lastPhase=petlink::Phase::Off;
        static petlink::StopReason lastReason=petlink::StopReason::None;
        static uint8_t lastHandshake=0;
        static bool lastPaused=false;
        const petlink::Snapshot state=endpoint->snapshot();
        if(state.phase!=lastPhase || state.reason!=lastReason || state.handshake!=lastHandshake || state.inputPaused!=lastPaused) {
            ESP_LOGI("PETLINK","phase=%u stop=%u hs=%u paused=%u reconnects=%lu TX=%lu noMem=%lu err=%ld RXdrop=%lu auth=%lu bus_age=%lu ack=%lu/%lums gap=%lu",
                unsigned(state.phase),unsigned(state.reason),unsigned(state.handshake),unsigned(state.inputPaused),
                static_cast<unsigned long>(state.reconnects),static_cast<unsigned long>(state.txFailed),static_cast<unsigned long>(state.txNoMem),
                static_cast<long>(state.lastTxError),static_cast<unsigned long>(state.rxDropped),static_cast<unsigned long>(state.authFailed),
                static_cast<unsigned long>(state.businessAge),static_cast<unsigned long>(state.controlAck),static_cast<unsigned long>(state.ackAge),
                static_cast<unsigned long>(state.pollMaxGap));
            lastPhase=state.phase; lastReason=state.reason; lastHandshake=state.handshake; lastPaused=state.inputPaused;
        }
        if(xTaskGetTickCount()-wake>pdMS_TO_TICKS(100)) wake=xTaskGetTickCount();
        vTaskDelayUntil(&wake,pdMS_TO_TICKS(10));
    }
}
}
static esp_err_t open_link(Profile profile) {
    portENTER_CRITICAL(&viewMux);
    const bool launch=!workerLive;
    workerLive=true;
    if(profile==Profile::Keyboard) keyboardView={};
    if(profile==Profile::Glass) __atomic_store_n(&glassAllowed,false,__ATOMIC_RELEASE);
    __atomic_store_n(&initError,ESP_OK,__ATOMIC_RELEASE);
    __atomic_store_n(&desiredProfile,profile,__ATOMIC_RELEASE);
    __atomic_store_n(&desiredOpen,true,__ATOMIC_RELEASE);
    portEXIT_CRITICAL(&viewMux);
    if(!launch) return ESP_OK;

    // 此任务执行 NVS/Flash 路径，栈必须留在内部 RAM；队列和上下文优先 PSRAM。
    void* memory=heap_caps_calloc(1,sizeof(petlink::Endpoint),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(memory) {
        auto* link=new(memory) petlink::Endpoint();
        if(xTaskCreatePinnedToCoreWithCaps(run,"petlink",6144,link,4,nullptr,
                tskNO_AFFINITY,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)==pdPASS) return ESP_OK;
        link->~Endpoint();
        heap_caps_free(memory);
    }
    portENTER_CRITICAL(&viewMux);
    workerLive=false;
    __atomic_store_n(&desiredOpen,false,__ATOMIC_RELEASE);
    __atomic_store_n(&initError,ESP_ERR_NO_MEM,__ATOMIC_RELEASE);
    portEXIT_CRITICAL(&viewMux);
    return ESP_ERR_NO_MEM;
}
extern "C" esp_err_t app_petlink_open(void) { return open_link(Profile::Ring); }
extern "C" esp_err_t app_keyboard_open(void) { return open_link(Profile::Keyboard); }
extern "C" bool app_keyboard_active(void) {
    return __atomic_load_n(&desiredOpen,__ATOMIC_ACQUIRE) &&
           __atomic_load_n(&desiredProfile,__ATOMIC_ACQUIRE)==Profile::Keyboard;
}
extern "C" void app_petlink_close(void) {
    __atomic_store_n(&desiredOpen,false,__ATOMIC_RELEASE);
    __atomic_store_n(&requestedEvent,0,__ATOMIC_RELEASE);
    __atomic_store_n(&commands,2,__ATOMIC_RELEASE);
    stop();
    // BLE may claim the motors in the same UI callback; don't wait for Goodbye.
    if(__atomic_load_n(&desiredProfile,__ATOMIC_ACQUIRE)==Profile::Keyboard)
        motion_manager_ring_session(false);
}
extern "C" void app_petlink_pair(void) { request(4); }
extern "C" void app_petlink_confirm(void) { request(8); }
extern "C" void app_petlink_stop(void) {
    if(__atomic_load_n(&desiredProfile,__ATOMIC_ACQUIRE)==Profile::Glass)
        __atomic_store_n(&glassAllowed,false,__ATOMIC_RELEASE);
    __atomic_store_n(&requestedEvent,0,__ATOMIC_RELEASE); request(16); stop();
}
extern "C" void app_petlink_forget(void) {
    __atomic_store_n(&requestedEvent,0,__ATOMIC_RELEASE); request(32|16); stop();
}
extern "C" void app_petlink_event(uint8_t event) {
    if(event>=1 && event<=6) __atomic_store_n(&requestedEvent,event,__ATOMIC_RELEASE);
}
static void get_state(app_petlink_state_t* out,Profile profile) {
    if(!out) return;
    *out={}; out->battery=-1;
    {
        portENTER_CRITICAL(&viewMux);
        const petlink::Snapshot s=profile==Profile::Glass ? glassView :
                                  profile==Profile::Keyboard ? keyboardView : ringView;
        portEXIT_CRITICAL(&viewMux);
        out->phase=uint8_t(s.phase); out->bound=s.bound; out->connected=s.connected;
        out->active=s.active; out->confirmed=s.confirmed; out->locked=s.locked; out->fault=s.fault;
        out->code=s.code; out->linear=s.linear; out->angular=s.angular; out->battery=s.battery;
        out->stage=s.stage; out->form=s.form; out->nature=s.nature; out->event=s.event; out->error=s.error;
        out->mismatch=s.mismatch; out->reason=uint8_t(s.reason); out->unpair=uint8_t(s.unpair);
        out->generation=s.generation; out->event_revision=s.eventRevision; out->event_id=s.eventId;
        out->event_seed=s.eventSeed; out->event_started=s.eventStarted; out->event_origin=s.eventOrigin;
        out->event_result=s.eventResult; out->tx_failed=s.txFailed; out->rx_dropped=s.rxDropped;
        out->reconnects=s.reconnects; out->ack_age=s.ackAge;
        out->input_paused=s.inputPaused; out->handshake=s.handshake;
        out->business_age=s.businessAge; out->auth_failed=s.authFailed; out->tx_nomem=s.txNoMem;
        out->poll_max_gap=s.pollMaxGap; out->last_tx_error=s.lastTxError; out->ack_seq=s.controlAck;
    }
    const esp_err_t error=__atomic_load_n(&initError,__ATOMIC_ACQUIRE);
    if(error!=ESP_OK) { out->error=error; out->phase=7; out->fault=true; }
}

extern "C" void app_petlink_get_state(app_petlink_state_t* out) { get_state(out,Profile::Ring); }
extern "C" void app_keyboard_get_state(app_petlink_state_t* out) { get_state(out,Profile::Keyboard); }
extern "C" esp_err_t app_glasslink_open(void) { return open_link(Profile::Glass); }
extern "C" void app_glasslink_close(void) { app_glasslink_stop(); app_petlink_close(); }
extern "C" void app_glasslink_pair(void) { app_petlink_pair(); }
extern "C" void app_glasslink_confirm(void) { app_petlink_confirm(); }
extern "C" void app_glasslink_enable(void) {
    // 页面必须显式允许；远端的新手势才可重新申请运动授权。
    if(__atomic_load_n(&desiredProfile,__ATOMIC_ACQUIRE)!=Profile::Glass ||
       !__atomic_load_n(&desiredOpen,__ATOMIC_ACQUIRE)) return;
    __atomic_store_n(&glassAllowed,true,__ATOMIC_RELEASE);
}
extern "C" void app_glasslink_stop(void) {
    __atomic_store_n(&glassAllowed,false,__ATOMIC_RELEASE);
    app_petlink_stop();
}
extern "C" void app_glasslink_forget(void) { app_glasslink_stop(); app_petlink_forget(); }
extern "C" void app_glasslink_get_state(app_glasslink_state_t* out) {
    if(!out) return;
    portENTER_CRITICAL(&viewMux); *out=glassExtra; portEXIT_CRITICAL(&viewMux);
    get_state(&out->link,Profile::Glass);
}
