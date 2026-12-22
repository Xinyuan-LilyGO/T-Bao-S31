#include "game_glass_control.h"
#include "glass_scene.h"
#include "glass_art.h"
#include "PixelRenderer.h"
#include "CompanionScene.h"

namespace {
pet::CompanionScene scene;
using glass_art::rgb;

}
extern "C" void glass_companion_reset(void) { scene=pet::CompanionScene(); }
extern "C" void glass_companion_avatar(uint16_t *pixels,const app_glasslink_state_t *s,uint32_t ms) {
    if(!pixels || !s) return;
    pet::CompanionInput input;
    input.car=true; input.connected=s->link.connected; input.generation=s->link.generation;
    input.driving=s->gesture!=0;
    input.linear=s->link.linear; input.angular=s->link.angular;
    auto frame=scene.update(input,ms);
    const auto mode=glass_scene::mode(s->link.connected,s->enabled,s->link.phase==2 || s->link.phase==3,s->spinning,s->gesture);
    if(mode==glass_scene::Mode::Spin360) {
        frame.mode=pet::CompanionMode::Run; frame.eyes=1;
        frame.roverLift=int8_t((ms/120)%3); frame.effect=2;
        frame.roverX+=int16_t(int((ms/90)%7)-3);
    }
    const bool waiting=!frame.partner;
    if(waiting) frame.roverX=32;
    if(mode==glass_scene::Mode::Backward) frame.walk=uint8_t(3-frame.walk);
    if(mode==glass_scene::Mode::Stopped) { frame.walk=0; frame.eyes=0; }
    const int x=waiting ? 96 : frame.sproutX;
    const int lift=frame.sproutLift;
    frame.partner=false; // 复用宝仔和场景，不绘制芽伴，不改同步组件。
    pet::PixelRenderer renderer; pet::State unused{};
    glass_art::Canvas c{pixels};
    renderer.renderCompanionStage(unused,frame,pixels,GLASS_STAGE_WIDTH,GLASS_STAGE_HEIGHT);
    // Glass Gesture keeps its original companion/gesture scene.
    // The perspective driving scene belongs only to SUB_GLASS_BLE.
    glass_art::draw(c,x,21-lift-int((ms/700)%2),ms,s->link.connected,s->spinning);
    if(waiting || mode==glass_scene::Mode::Pairing) {
        for(int i=0;i<3;++i) c.box(65+i*6,28,2,2,(ms/250)%3==unsigned(i) ? rgb(117,174,104) : rgb(218,204,170));
    }
}
