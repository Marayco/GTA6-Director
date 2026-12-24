#!/usr/bin/env python3
"""Writes data/faces.txt: the game's own face clips a film maker gives an actor (src/core/face_track.h).

The input is a scan as tools/gen_performances.py reads it, JSON lines with a dictionary's clips and their seconds
(`gta6 cmd anim clips <dictionary>`):

    python tools/gen_faces.py <scan.jsonl> [<scan.jsonl>...] > data/faces.txt

A face is picked by hand here, with the name a person would give it. A clip the scans lack is said on the way and left out.
"""

import json
import sys

M = 'face@face_human@gen_male@'
W = 'face@face_human@gen_female@'
J = 'face@face_human@jason@selfies@loop'
L = 'face@face_human@lucia@'
RAP = 'scripted@story@clb_scuff@ig29_rapper_performance'
LOOP, ONCE = 'loop', ''

FACES = [
    ('Rapping', [
        ('Rap a whole song', RAP, 'action_dwnply_face', LOOP),
        ('Hype man', RAP, 'action_lavaughn_face', LOOP),
    ]),
    ('In the crowd', [
        ('Feel the music', RAP, 'action_ped_01_face', LOOP),
        ('Feel the music 2', RAP, 'action_ped_02_face', LOOP),
        ('Watch the show', RAP, 'action_ped_05_face', LOOP),
        ('Watch the show 2', RAP, 'action_ped_06_face', LOOP),
        ('Watch the show 3', RAP, 'action_ped_07_face', LOOP),
        ('On stage, dancing', RAP, 'action_monalisa_face', LOOP),
    ]),
    ('Talking', [
        ('Talk', M + 'moods@layering', 'gm_talking_01_m', LOOP),
        ('Talk 2', M + 'moods@layering', 'gm_talking_02_m', LOOP),
        ('Mouth opening and closing', M + 'moods@layering', 'gm_mouthopen_and_close_02_m', LOOP),
        ('Mouth opening and closing 2', M + 'moods@layering', 'gm_mouthopen_and_close_03', LOOP),
        ('Chewing', M + 'moods@layering', 'gm_chewing_mouthclose_01', LOOP),
    ]),
    ('Moods', [
        ('Calm', M + 'moods@base', 'gm_normal_base_01', LOOP),
        ('Happy', M + 'moods@base', 'gm_happy_base_01', LOOP),
        ('Excited', M + 'moods@base', 'gm_excited_base_01', LOOP),
        ('Contented', M + 'moods@base', 'gm_contented_base_01', LOOP),
        ('Brave', M + 'moods@base', 'gm_brave_base_01', LOOP),
        ('Dancing, cool', M + 'moods@base', 'gm_dancinglowcool_base_01', LOOP),
        ('Dancing', M + 'moods@base', 'gm_dancingmed_base_01', LOOP),
        ('Dancing, all in', M + 'moods@base', 'gm_dancinghigh_base_01', LOOP),
        ('Head banging', M + 'moods@base', 'gm_dancingheadbanging_base_01', LOOP),
        ('Flirty', M + 'moods@base', 'gm_flirtymedium_base_01', LOOP),
        ('Very flirty', M + 'moods@base', 'gm_flirtyhigh_base_01', LOOP),
        ('Curious', M + 'moods@base', 'gm_curious_base_01', LOOP),
        ('Concentrated', M + 'moods@base', 'gm_concentration_base_01', LOOP),
        ('Judging', M + 'moods@base', 'gm_judgy_base_01', LOOP),
        ('Disapproving', M + 'moods@base', 'gm_disapproving_base_01', LOOP),
        ('Agitated', M + 'moods@base', 'gm_agitated_base_01', LOOP),
        ('Angry', M + 'moods@base', 'gm_angry_base_01', LOOP),
        ('Furious', M + 'moods@base', 'gm_furious_base_01', LOOP),
        ('Frustrated', M + 'moods@base', 'gm_frustrated_base_01', LOOP),
        ('Disgusted', M + 'moods@base', 'gm_disgust_base_01', LOOP),
        ('Bored', M + 'moods@base', 'gm_bored_base_01', LOOP),
        ('Tired', M + 'moods@base', 'gm_tired_base_01', LOOP),
        ('Exhausted', M + 'moods@base', 'gm_exhausted_base_01', LOOP),
        ('Sad', M + 'moods@base', 'gm_sad_base_01', LOOP),
        ('Concerned', M + 'moods@base', 'gm_concerned_base_01', LOOP),
        ('Nervous', M + 'moods@base', 'gm_nervous_base_01', LOOP),
        ('Scared', M + 'moods@base', 'gm_scared_base_01', LOOP),
        ('Panicked', M + 'moods@base', 'gm_panic_base_01', LOOP),
        ('Shocked', M + 'moods@base', 'gm_shocked_base_01', LOOP),
        ('Dazed', M + 'moods@base', 'gm_dazed_base_01', LOOP),
        ('Drunk', M + 'moods@base', 'gm_drunkmedium_base_01', LOOP),
        ('Meditating', M + 'moods@base', 'gm_meditation_base_01', LOOP),
        ('Working out', M + 'moods@base', 'gm_exerciselift_base_01', LOOP),
        ('In pain', M + 'moods@base', 'gm_injuredmedium_base_01', LOOP),
        ('Asleep', M + 'moods@base', 'gm_sleeping_base_01', LOOP),
        ('Eyes closed', M + 'moods@base', 'gm_eyesclosednoreactions_base_01', LOOP),
    ]),
    ('Moods, woman', [
        ('Calm', L + 'moods@base', 'lu_normal_base_01', LOOP),
        ('Happy', L + 'moods@base', 'lu_happy_base_01', LOOP),
        ('Contented', L + 'moods@base', 'lu_contented_base_01', LOOP),
        ('Brave', L + 'moods@base', 'lucia_brave_base_01', LOOP),
        ('Dancing', L + 'moods@base', 'lu_dancinglow_base_01', LOOP),
        ('Dancing, cool', L + 'moods@base', 'lu_dancinglowcool_base_01', LOOP),
        ('Flirty', W + 'moods@base', 'gf_flirtymedium_base_01', LOOP),
        ('Very flirty', W + 'moods@base', 'gf_flirtyhigh_base_01', LOOP),
        ('Concentrated', W + 'moods@base', 'gf_concentration_base_01', LOOP),
        ('Agitated', W + 'moods@base', 'gf_agitated_base_01', LOOP),
        ('Nervous', W + 'moods@base', 'gf_nervous_base_01', LOOP),
        ('Scared', W + 'moods@base', 'gf_scared_base_01', LOOP),
        ('Sad', W + 'moods@base', 'gf_sad_base', LOOP),
    ]),
    ('Expressions', [
        ('Smile', M + 'moods@layering', 'gm_closed_smile_01', ONCE),
        ('Smile, open', M + 'moods@layering', 'gm_opensmile_03', ONCE),
        ('Big smile', M + 'moods@layering', 'gm_opensmile_big_01', ONCE),
        ('Big smile 2', M + 'moods@layering', 'gm_opensmile_big_02', ONCE),
        ('Awkward smile', M + 'moods@layering', 'gm_awkwardsmile_mouthopen_01', ONCE),
        ('Smirk', M + 'moods@layering', 'gm_smirk_01', ONCE),
        ('Smirk, to one side', M + 'moods@layering', 'gm_smirk_r_01', ONCE),
        ('Sneer', M + 'moods@layering', 'gm_sneer_01', ONCE),
        ('Snarl', M + 'moods@layering', 'gm_snarl_01', ONCE),
        ('Bare the teeth', M + 'moods@layering', 'gm_st_bareteeth_01', ONCE),
        ('Grit the teeth', M + 'moods@layering', 'gm_gritteeth_03_long', ONCE),
        ('Clench the jaw', M + 'moods@layering', 'gm_jawclench_01', ONCE),
        ('Bite the lip', M + 'moods@layering', 'gm_lipbite_01', ONCE),
        ('Bite the lip, smiling', M + 'moods@layering', 'gm_smilebitelip_01', ONCE),
        ('Lick the lips', M + 'moods@layering', 'gm_liplick_03', ONCE),
        ('Suck the teeth', M + 'moods@layering', 'gm_teethlick_01', ONCE),
        ('Purse the lips to the beat', M + 'moods@layering', 'gm_pursedlips_grooving_01', ONCE),
        ('Chin up', M + 'moods@layering', 'gm_chinup_01', ONCE),
        ('Frown', M + 'moods@layering', 'gm_browsfurrow_01', ONCE),
        ('Raise the brows', M + 'moods@layering', 'gm_browsup_eyeswide_01_u', ONCE),
        ('Raise one brow', M + 'moods@layering', 'gm_browup_l_02', ONCE),
        ('Squint, focused', M + 'moods@layering', 'gm_focused_squint_01', ONCE),
        ('Scrunch the face', M + 'moods@layering', 'gm_scrunch_02', ONCE),
        ('Grimace', M + 'moods@layering', 'gm_grimmace_01_long', ONCE),
        ('Cheer', M + 'moods@layering', 'gm_cheer_03', ONCE),
        ('Cheer, eyes closed', M + 'moods@layering', 'gm_closedeyescheer_01', ONCE),
        ('Puff the cheeks', M + 'moods@layering', 'gm_cheekspuff_medium_01_long_m', ONCE),
        ('Blow out', M + 'moods@layering', 'gm_lipblow_01', ONCE),
        ('Yawn', M + 'oneshots', 'gm_os_yawnlong_01', ONCE),
    ]),
    ('Reactions', [
        ('Approve', M + 'oneshots', 'gm_os_approving_01', ONCE),
        ('Disapprove', M + 'oneshots', 'gm_os_disapproving_01', ONCE),
        ('Happy', M + 'oneshots', 'gm_os_happy_long_01', ONCE),
        ('Happily surprised', M + 'oneshots', 'gm_os_surprised_happy_02', ONCE),
        ('Angry', M + 'oneshots', 'gm_os_angry_03', ONCE),
        ('Annoyed', M + 'oneshots', 'gm_os_annoyed_03', ONCE),
        ('Appalled', M + 'oneshots', 'gm_os_appalled_02', ONCE),
        ('Judge', M + 'oneshots', 'gm_os_judgy_01', ONCE),
        ('Leer', M + 'oneshots', 'gm_os_leer_long_01', ONCE),
        ('Curious', M + 'oneshots', 'gm_os_curious_long_01', ONCE),
        ('Relief', M + 'oneshots', 'gm_os_relief_01', ONCE),
        ('Disgust', M + 'oneshots', 'gm_os_disgust_long_01', ONCE),
        ('Shocked', M + 'oneshots', 'gm_os_recoilshocked_02', ONCE),
        ('Scared', M + 'oneshots', 'gm_os_surprised_scared_01', ONCE),
        ('Sad', M + 'oneshots', 'gm_os_sad_01', ONCE),
    ]),
    ('For the camera', [
        ('Stare', J, 'ja_stoic_01_loop', LOOP),
        ('Smirk', J, 'ja_smirk_02_loop', LOOP),
        ('Smirk, open', J, 'ja_smirk_open_01_loop', LOOP),
        ('Smile', J, 'ja_smile_02_loop', LOOP),
        ('Smile, open', J, 'ja_smile_open_01_loop', LOOP),
        ('Bite the tongue', J, 'ja_smile_bitetongue_01_loop', LOOP),
        ('Tongue out', J, 'ja_tongue_out_01_loop', LOOP),
        ('Mean mug', J, 'ja_fake_angry_01_loop', LOOP),
        ('Mean mug 2', J, 'ja_fake_angry_02_loop', LOOP),
        ('Wink', J, 'ja_wink_01_loop', LOOP),
        ('Kiss', J, 'ja_pucker_kiss_01_loop', LOOP),
    ]),
    ('For the camera, woman', [
        ('Smirk', L + 'selfies@loop', 'lu_smirk_02_loop', LOOP),
        ('Smile', L + 'selfies@loop', 'lu_smile_01_loop', LOOP),
        ('Smile, open', L + 'selfies@loop', 'lu_smile_open_01_loop', LOOP),
        ('Excited', L + 'selfies@loop', 'lu_excited_01_loop', LOOP),
        ('Tongue out', L + 'selfies@loop', 'lu_tongue_out_01_loop', LOOP),
        ('Bite the tongue', L + 'selfies@loop', 'lu_smile_bitetongue_01_loop', LOOP),
        ('Mean mug', L + 'selfies@loop', 'lu_fake_angry_01_loop', LOOP),
        ('Wink', L + 'selfies@loop', 'lu_wink_01_loop', LOOP),
        ('Kiss', L + 'selfies@loop', 'lu_pucker_kiss_01_loop', LOOP),
        ('Pout', L + 'faceposes', 'lu_duck_face_loop_01', LOOP),
        ('Show the grill', L + 'faceposes', 'lu_show_grill_loop_1', LOOP),
    ]),
]


def main():
    seconds = {}
    for path in sys.argv[1:]:
        with open(path, encoding='utf-8') as lines:
            for line in lines:
                one = json.loads(line)
                for name, length in one['clips']:
                    seconds[one['dict'], name] = length
    out = ['# The face clips of the game an actor can be given: folder|title|dictionary|clip|seconds|tags.',
           '# Made by tools/gen_faces.py; read by src/core/face_track.h as performances are.']
    for folder, faces in FACES:
        for title, dictionary, clip, tags in faces:
            length = seconds.get((dictionary, clip), 0)
            if not length > 0:
                print('not in the scans: %s %s' % (dictionary, clip), file=sys.stderr)
                continue
            out.append('|'.join((folder, title, dictionary, clip, '%.3f' % length, tags)))
    sys.stdout.reconfigure(encoding='utf-8', newline='\n')
    print('\n'.join(out))


if __name__ == '__main__':
    main()
