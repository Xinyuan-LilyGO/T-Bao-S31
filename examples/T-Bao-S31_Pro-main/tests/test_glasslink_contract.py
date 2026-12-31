"""Glass 游戏页、运动授权和协议隔离的源码合约，不执行固件。"""
from pathlib import Path
import hashlib
import json
import unittest

ROOT=Path(__file__).resolve().parents[1]
def source(name):
    return (ROOT/name).read_text(encoding='utf-8')

class GlassLinkContractTest(unittest.TestCase):
    def test_independent_game_card_and_cleanup(self):
        game=source('main/page_game.c')
        for marker in ('SUB_GLASS','game_glass_control_build','game_glass_control_tick(ms)'):
            self.assertIn(marker,game)
        self.assertEqual(game.count('game_glass_control_exit()'),2)
        page=source('main/game_glass_control.c')
        self.assertIn('14,266,292,46',page)
        self.assertIn('LV_EVENT_PRESSED',page)
        self.assertLess(page.index('lv_image_set_src(s_image,NULL)'),page.index('heap_caps_free(s_pixels)'))
        self.assertIn('MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT',page)
        self.assertNotIn('LV_LABEL_LONG_SCROLL',page)

    def test_one_endpoint_and_idle_profile_switch(self):
        app=source('main/app_petlink.cpp')
        self.assertEqual(app.count('petlink::Endpoint* endpoint='),1)
        self.assertIn('endpoint->radioIdle()',app)
        self.assertIn('endpoint->selectProfile(profile)',app)
        protocol=source('components/petlink/src/PetLink.cpp')
        switch=protocol[protocol.index('esp_err_t Endpoint::selectProfile'):protocol.index('void Endpoint::receive')]
        self.assertLess(switch.index('!radioIdle()'),switch.index('shutdownRadio()'))
        self.assertNotIn('esp_now_init(',app)

    def test_spin_is_finite_and_renewed(self):
        app=source('main/app_petlink.cpp')
        motion=source('main/motion_behavior.c')
        self.assertIn('snapshot.businessAge>=700',app)
        self.assertIn('motion_behavior_glass_spin_step(spinNow-spinStarted)',app)
        self.assertIn('make_request(0.0f, 1.0f, 120U)',motion)
        self.assertIn('elapsed_ms >= MOTION_SPIN_360_DURATION_MS',motion)
        self.assertIn('motion_manager_submit(MOTION_SOURCE_GLASS',motion)
        manager=source('main/motion_manager.c')
        self.assertIn('source == MOTION_SOURCE_GLASS && !s_glass_authorized',manager)
        self.assertIn('s_calibrating || s_ring_exclusive || s_glass_exclusive',manager)

    def test_protocol_namespaces_and_fresh_action(self):
        h=source('components/petlink/src/PetLink.h')
        rt=source('components/petlink/src/PetLinkRuntime.inc')
        self.assertIn('Profile::Glass ? "glass_bond" : "petlink"',h)
        self.assertIn('Profile::Glass ? 7 : 6',h)
        self.assertIn('p.data[4]==7 && age>500',rt)
        self.assertIn('id==lastEvent_',rt)
        self.assertIn('get32(p.data+12)!=sceneEpoch_',rt)

    def test_manifest_matches_protocol_sources(self):
        manifest=json.loads(source('components/petlink/shared-manifest.json'))
        for name in ('PetLink.h','PetLink.cpp','PetLinkCore.h','PetLinkDrive.h','PetLinkRuntime.inc'):
            relative='components/petlink/src/'+name
            self.assertEqual(manifest[relative],hashlib.sha256((ROOT/relative).read_bytes()).hexdigest())

if __name__=='__main__':
    unittest.main()
