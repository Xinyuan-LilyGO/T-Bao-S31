#include "../main/glass_art.h"
#include "../main/glass_scene.h"
constexpr bool glass_pixels_stay_in_stage() {
    uint16_t words[glass_art::kWidth*glass_art::kHeight+2]{};
    words[0]=0x1234; words[glass_art::kWidth*glass_art::kHeight+1]=0x5678;
    glass_art::Canvas c{words+1};
    glass_art::draw(c,96,20,100,true,false);
    glass_art::draw(c,151,-15,500,true,true);
    glass_art::draw(c,-20,55,3100,false,true);
    glass_art::draw(c,127,55,700,true,false);
    return words[0]==0x1234 && words[glass_art::kWidth*glass_art::kHeight+1]==0x5678 &&
        words[(29*2)*256+((96-11)*2)+1]==glass_art::rgb(36,39,41);
}
static_assert(glass_pixels_stay_in_stage(),"眼镜待机/入场/转圈和边缘裁剪不得覆盖舞台外内存");
static_assert(glass_scene::mode(false,true,false,true,5)==glass_scene::Mode::Waiting,"失联优先于动作动画");
static_assert(glass_scene::mode(true,false,false,true,5)==glass_scene::Mode::Stopped,"禁止控制时不能显示驾驶");
static_assert(glass_scene::mode(true,true,false,true,5)==glass_scene::Mode::Spin360,"转圈演出");
static_assert(glass_scene::mode(true,true,false,false,2)==glass_scene::Mode::Backward,"倒车演出");
