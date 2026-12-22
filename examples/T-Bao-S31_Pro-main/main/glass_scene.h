#pragma once
#include <stdint.h>
namespace glass_scene {
enum class Mode : uint8_t { Waiting, Pairing, Welcome, Idle, Forward, Backward, Left, Right, Spin360, Stopped };
constexpr Mode mode(bool connected,bool enabled,bool pairing,bool spinning,uint8_t gesture) {
    if(pairing) return Mode::Pairing;
    if(!connected) return Mode::Waiting;
    if(!enabled) return Mode::Stopped;
    if(spinning) return Mode::Spin360;
    switch(gesture) {
        case 1: return Mode::Forward; case 2: return Mode::Backward;
        case 3: return Mode::Left; case 4: return Mode::Right;
        default: return Mode::Idle;
    }
}
}
