#!/usr/bin/env python3
"""Writes data/performances.txt: the game's own clips a film maker plays on an actor (src/core/game_performances.h).

The plugin reads a dictionary's clips and their lengths out of the game's memory (`gta6 cmd anim clips <dictionary>`,
plugin/clip_player.h). A scan of many dictionaries is a file of JSON lines, one a dictionary:

    {"dict": "<name>", "clips": [["<clip>", <seconds>], ...], "loaded": true}

The dictionary names come from the game's list of animation dictionaries (DurtyFree's GTA VI data dumps,
animDicts.json). This keeps the clips that make a performance (not a first-person copy, a camera's, a face's or a
prop's part, a turn or a step of a walk), puts them in folders a person looks in (Guns, Money, Gang signs, Gestures,
Flexing, Dances, On a car...) and names each as a person would say it:

    python tools/gen_performances.py <scan.jsonl> [<scan.jsonl>...] > data/performances.txt

Each line is <folder>|<title>|<dictionary>|<clip>|<seconds>|<tags> (src/core/game_performances.h). The tags say
"loop" for a clip made to start over, and the kinds of weapon one is made for.
"""

import json
import re
import sys
from collections import OrderedDict, defaultdict

PISTOL = 'pistol revolver'
MOST_ALIKE = 4   # variants of one title kept in a folder
LONG = 'rifle smg shotgun sniper'

# A clip of these is not a performance: a first-person copy, a camera's, a face's, a prop's or an object's part.
SKIP_CLIP = re.compile(r'(_fp$|^fp_|(^|_)cam(\d*(_|$)|era)|_rag$|facial|(^|_)face($|_)|_prop|prop_|object|(^|_)obj(_|$)|_veh$|^veh_|door|'
                       r'_chalk$|cash_pile|attachhelper|_add$|_add_|_ref$|(^|_)lod$|^dummy|_mover|^mover|_ik$|^ik_|(^|_)vehicle(_\d+)?$|contact)')

# One drives off 110 m in a taxi. The others kill whoever plays them (health 0, invincible or not): the actor would take
# nothing the film gives it from then on.
SKIP_ONE = {('scripted@non_interactive_events@vehicle@taxi_load_luggage@load_2g', 'action_ped_01'),
            ('scripted@non_interactive_events@vehicle@gang@lean_in_window@drug_deal_shooting@skittish@skittish_dealer_botched_2g',
             'skittish_dealer_botched_2g_action_male01'),
            ('scripted@non_interactive_events@vehicle@paramedic_load@stretcher@g', 'action_ped_02')}


def lower_words(text):
    return [w for w in re.split(r'[_@\s]+', text.lower()) if w]


def number_of(text):
    """The trailing number of a clip's name ("idle_v01" -> 1, "throw_c" -> 3), or None."""
    m = re.search(r'(\d+)$', text)
    if m:
        return int(m.group(1))
    m = re.search(r'_([a-j])$', text)
    if m:
        return ord(m.group(1)) - ord('a') + 1
    return None


def with_number(title, text):
    n = number_of(text)
    return title if n is None else '%s %d' % (title, n)


def gender_of(parts):
    for p in parts:
        if p.startswith('female') or p in ('f', 'fem'):
            return 'Woman'
        if p.startswith('male') or p == 'm':
            return 'Man'
    return None


class Out:
    def __init__(self):
        self.rows = OrderedDict()   # (folder, title) -> (dict, clip, seconds, tags)
        self.seen = set()           # (dict, clip)

    def add(self, folder, title, d, clip, seconds, tags=''):
        if (d, clip) in self.seen or seconds <= 0:
            return
        title = title.replace('/', '-').replace('|', '-').strip()
        title = title[0].upper() + title[1:]
        base, n = title, 2
        while (folder, title) in self.rows:
            title = '%s (%d)' % (base, n)
            n += 1
        self.seen.add((d, clip))
        self.rows[(folder, title)] = (d, clip, seconds, tags)

    def cap(self, most):
        """At most `most` of a title and its numbered variants in a folder ("Make a point, calm, in front 1", "... 2")."""
        counts = defaultdict(int)
        kept = OrderedDict()
        for (folder, title), row in self.rows.items():
            base = re.sub(r'( \d+)?( \(\d+\))?$', '', title)
            counts[(folder, base)] += 1
            if counts[(folder, base)] <= most:
                kept[(folder, title)] = row
        self.rows = kept

    def write(self, stream):
        stream.write('# GTA VI performances: the game\'s own clips, as tools/gen_performances.py chose and named them from the\n'
                     '# clips the plugin read out of the game (`anim clips`). <folder>|<title>|<dictionary>|<clip>|<seconds>|<tags>;\n'
                     '# the tags: "loop" for a clip made to start over, and the kinds of weapon one is made for.\n'
                     '# src/core/game_performances.h reads it.\n')
        def key(item):
            (folder, title) = item[0]
            return (folder.lower(), natural(title))
        for (folder, title), (d, clip, seconds, tags) in sorted(self.rows.items(), key=key):
            stream.write('%s|%s|%s|%s|%.3f|%s\n' % (folder, title, d, clip, seconds, tags))


# Additional standing carries verified through anim clips on build 1.0.2.1.
def carries(out):
    out.add('Guns/Carry', 'Cradle the rifle',
            'gameplay@ai_combat@amb_m@longarm@base@standing@hold@idle@stance_lw@rh_2h',
            'idle_v01', 7.533, 'rifle loop')
    out.add('Guns/Carry', 'Shotgun across the waist',
            'gameplay@ai_combat@gang_m@shotgun@base@standing@hold@idle@stance_lw@rh_2h',
            'idle_v01', 7.533, 'shotgun loop')
    out.add('Guns/Carry', 'Compact SMG held low',
            'gameplay@ai_combat@gang_m@smg_compact@base@standing@hold@idle@stance_lw@rh_2h',
            'idle_v01', 8.267, 'smg loop')
    out.add('Guns/Carry', 'Micro SMG at the side',
            'gameplay@ai_combat@gang_m@smg_micro@base@standing@hold@idle@stance_rw@rh_1h',
            'idle_v01', 4.567, 'smg loop')
    out.add('Guns/Carry', 'Pistol by the thigh',
            'gameplay@combat@generic@normal@stand@loco@normal@neutral@handgun@1h_hip@rh@idle',
            'idle', 4.667, 'pistol loop')
    out.add('Guns/Carry', 'Rest against the hip',
            'gameplay@combat@generic@normal@stand@loco@normal@neutral@handgun@1h_hip_front@rh@idle',
            'idle', 7.233, 'pistol revolver loop')
    out.add('Guns/Carry', 'Two hands at the chest',
            'gameplay@combat@generic@normal@stand@loco@normal@neutral@handgun@2h_front_high@rh@idle',
            'idle', 4.967, 'pistol revolver loop')
    out.add('Guns/Carry', 'Relaxed low hold',
            'gameplay@combat@generic@normal@stand@loco@normal@neutral@handgun@2h_front_low@rh@idle',
            'idle', 7.067, 'pistol revolver loop')
    out.add('Guns/Carry', 'Carry by the hip',
            'gameplay@combat@generic@normal@stand@loco@normal@neutral@long_gun@1h_hip@rh@idle',
            'idle', 7.167, 'rifle shotgun sniper heavy loop')
    out.add('Guns/Carry', 'Tucked in at the waist',
            'gameplay@combat@generic@normal@stand@loco@normal@neutral@long_gun@1h_retention@rh@idle',
            'idle', 11.433, 'rifle smg loop')
    out.add('Guns/Carry', 'Shoulder carry',
            'gameplay@combat@generic@normal@stand@loco@normal@neutral@long_gun@1h_shldr_hi@rh@idle',
            'idle', 7.9, 'sniper loop')
    out.add('Guns/Carry', 'Upright beside the face',
            'gameplay@combat@generic@normal@stand@loco@normal@neutral@long_gun@1h_shldr_higher@rh@idle',
            'idle', 7.9, 'gun loop')
    out.add('Guns/Carry', 'Over the shoulder',
            'gameplay@combat@generic@normal@stand@loco@normal@neutral@long_gun@1h_shldr_lo@rh@idle',
            'idle', 5.233, 'rifle sniper loop')
    out.add('Guns/Carry', 'Muzzle down at the side',
            'gameplay@combat@generic@normal@stand@loco@normal@neutral@long_gun@1h_trso_stok_up@rh@idle',
            'idle', 17.1, 'rifle smg shotgun sniper heavy loop')
    out.add('Guns/Carry', 'High across the chest',
            'gameplay@combat@generic@normal@stand@loco@normal@neutral@long_gun@2h_carry_high@rh@idle',
            'idle', 12.033, 'rifle shotgun sniper heavy loop')
    out.add('Guns/Carry', 'Out to the side',
            'gameplay@combat@generic@normal@stand@loco@normal@neutral@long_gun@water_wading@1h_shldr_mid_bottom_horizontal@rh@idle',
            'idle', 4.3, 'rifle shotgun loop')
    out.add('Guns/Carry', 'One hand out front',
            'gameplay@combat@generic@normal@stand@loco@normal@neutral@long_gun@water_wading@1h_shldr_mid_top_horizontal@rh@idle',
            'idle', 4.3, 'smg sniper loop')


def natural(text):
    return [int(t) if t.isdigit() else t.lower() for t in re.split(r'(\d+)', text)]


# --- guns ---------------------------------------------------------------------------------------------------------

INSPECT = {
    'front_base': 'Inspect it, looking it over',
    'back_base': 'Inspect its other side',
    'flip_to_front': 'Inspect it, turning it to the front',
    'flip_to_back': 'Inspect it, turning it over',
    'front_sweep_extents': 'Inspect it, tilting it this way and that',
    'back_sweep_extents': 'Inspect its other side, tilting it',
    'putaway_front': 'Inspect it, then put it away',
    'putaway_back': 'Inspect its other side, then put it away',
    'pickup_cut': 'Pick it up to inspect it',
}

AIM_MOOD = {
    'fwd': 'Aim', 'aggro': 'Aim, aggressive', 'chinup': 'Aim, chin up', 'come': 'Aim, come here', 'neg': 'Aim, refusing',
    'nod': 'Aim, nodding', 'dismiss': 'Aim, waving them off', 'stop': 'Aim, stop right there', 'headpoint': 'Aim, pointing at the head',
    'headpointside': 'Aim, pointing at the head from the side', 'pointall': 'Aim, pointing at everyone', 'pos': 'Aim, agreeing',
    'calmdown': 'Aim, calm down', 'shout': 'Aim, shouting', 'getdown': 'Aim, get down', 'handsup': 'Aim, hands up',
    'getback': 'Aim, get back', 'move': 'Aim, move', 'threat': 'Aim, threatening',
}
AIM_GUN = {
    'gunfwd': 'gun forward', 'gunup': 'gun up', 'gundown': 'gun down', 'gunlow': 'gun low', 'gunrotation': 'waving the gun around',
    'gundrotation': 'waving the gun around', 'gunbck': 'gun pulled back', 'gunside': 'gun to the side', 'gunshake': 'shaking the gun',
    'gunmove': 'moving the gun across',
}


def aiming_gesture(out, d, parts, clip, seconds):
    # gameplay@gestures@common@aiming@pistol@1h[@lt]: gestures with a gun aimed: "aim_aggro_gunfwd_007".
    kind = 'Pistol' if 'pistol' in parts else 'Rifle'
    tags = PISTOL if kind == 'Pistol' else LONG
    words = clip.split('_')
    # Left-handed copies (mirrors of these) and the "opposite" set are left out.
    if len(words) < 3 or words[0] != 'aim' or 'left' in parts or 'opposite' in parts:
        return
    mood = AIM_MOOD.get(words[1], 'Aim, ' + words[1])
    gun = AIM_GUN.get(words[2], words[2])
    rest = [w for w in words[3:] if not w.isdigit() and w not in ('lt', 'rt')]
    if 'low' in rest:
        gun += ' low'
    title = with_number('%s, %s' % (mood, gun), clip)
    if kind == 'Pistol':
        title += ', two hands' if '2h' in parts else ', one hand'
    if 'lt' in parts:
        title += ', other hand free'
    out.add('Guns/%s/Aim and gesture' % kind, title, d, clip, seconds, tags)


def police_radio(out, d, parts, clip, seconds):
    # ambient@iteminteraction@policeradio@pistol|rifle@lh|rh@male: on the radio with the gun in the other hand.
    kind = 'Pistol' if 'pistol' in parts else 'Rifle'
    tags = PISTOL if kind == 'Pistol' else LONG
    words = clip.split('_')
    what = {'base': 'On the radio', 'intro': 'Raise the radio', 'outro': 'Lower the radio'}.get(words[0])
    if not what:
        return
    how = []
    if 'crouch' in words:
        how.append('kneeling' if 'knee' in words else 'crouched')
    if 'aim' in words:
        how.append('aiming')
    elif 'combat' in words:
        how.append('gun ready')
    hand = 'radio in the left hand' if 'lh' in parts else 'radio in the right hand'
    title = what + (', ' + ', '.join(how) if how else '') + ' (%s)' % hand
    out.add('Guns/%s/Radio' % kind, title, d, clip, seconds, tags + (' loop' if words[0] == 'base' else ''))


STANCE = {'stance_lw': 'stance L', 'stance_nw': 'stance N', 'stance_rw': 'stance R', 'stance_n': 'stance N'}


def gang_combat(out, d, parts, clip, seconds):
    # gameplay@ai_combat@gang_m@shortarm|longarm|heavy_mg|knife@...: how the city's gangs hold and draw their guns.
    arm = parts[3]
    kind, tags = {'shortarm': ('Pistol', PISTOL), 'longarm': ('Rifle', LONG), 'heavy_mg': ('Heavy', 'heavy'),
                  'knife': ('Knife', 'melee')}.get(arm, (None, None))
    if not kind:
        return
    folder = 'Guns/%s/Gang stances' % kind if kind != 'Knife' else 'Melee/Knife'
    rest = parts[4:]
    stance = next((STANCE[p] for p in rest if p in STANCE), None)
    if any(p in rest for p in ('run_start', 'run_transition', 'cover', 'reposition', 'idle_turn', 'react', 'loco', 'run',
                                'run_slow', 'run_accelerate', 'run_decelerate', 'walk_stop', 'step', 'one_shot', 'flinch',
                                'crouch', 'crouch_low', 'crouch_knee', 'suppressed', 'panic_reload')):
        return
    if 'weapon_swap' in rest:
        where = 'from the back of the belt' if 'belt_back' in rest else 'from the front of the belt'
        if 'unholster' in rest:
            title = 'Draw it ' + where
        elif 'holster' in rest:
            title = 'Put it away ' + where.replace('from', 'at')
        elif 'knife_to_sh' in rest:
            title = 'Swap the knife for the pistol ' + where
        else:
            return
        if 'rh_2h' in rest:
            title += ', two hands'
        out.add(folder, title, d, clip, seconds, tags)
        return
    if 'holstering' in rest or 'unholstering' in rest:
        draw = 'unholstering' in rest
        where = 'back of the belt' if 'belt_back' in rest else 'front of the belt'
        what = ('Draw it from the ' if draw else 'Put it away at the ') + where
        what += ' in a confrontation' + (' with a knife' if 'confront_knife' in rest else '')
        what += ', on the spot' if 'on_spot' in rest or clip == 'on_spot' else ', stepping ' + ('in' if draw else 'back')
        out.add(folder, with_number(what, clip) if clip not in ('on_spot', 'bwd_0', 'fwd_0') else what, d, clip, seconds, tags)
        return
    if 'idle' in rest and clip.startswith(('idle_v', 'idle_rh_v', 'hb_idle')):
        held = 'Aim' if 'aim' in rest else 'Hold it'
        title = '%s, %s' % (held, stance or 'gang stance')
        if clip.startswith('hb_idle'):
            title += {'hb_idle_def': ', low ready', 'hb_idle_max': ', held high', 'hb_idle_min': ', held low'}.get(clip, '')
        elif clip.startswith('idle_rh'):
            title += ', right hand'
        if 'zero_int' in rest:
            title += ', on edge'
        out.add(folder, with_number(title, clip.replace('hb_idle_def', '').replace('hb_idle_max', '').replace('hb_idle_min', '')) if clip.startswith('idle') else title, d, clip, seconds, tags + ' loop')
        return
    if 'idle' in rest and 'aim' in rest and 'trans' not in rest:
        m = re.match(r'aim_(def|max|min|mid)(?:_(\d))?_front$', clip)
        if m:
            level = {'def': 'level', 'max': 'high', 'min': 'low', 'mid': 'halfway up'}[m.group(1)]
            title = 'Aim pose, %s, %s' % (stance or 'gang stance', level) + (' %s' % m.group(2) if m.group(2) else '')
            out.add(folder + '/Poses', title, d, clip, seconds, tags + ' loop')
        return
    if 'trans' in rest and 'fast' in rest:
        m = re.match(r'idle(?:_(high|low))?_to_aim_def_front$', clip)
        if m:
            out.add(folder, 'Raise to aim from %s, %s' % ({'high': 'high ready', 'low': 'low ready', None: 'the hip'}[m.group(1)],
                                                            stance or 'gang stance'), d, clip, seconds, tags)
        m = re.match(r'aim_def_to_idle(?:_(high|low))?_front$', clip)
        if m:
            out.add(folder, 'Lower from aim to %s, %s' % ({'high': 'high ready', 'low': 'low ready', None: 'the hip'}[m.group(1)],
                                                           stance or 'gang stance'), d, clip, seconds, tags)
        return
    if 'confront' in rest or 'confront_knife' in rest:
        out.add(folder, with_number('Confront', clip), d, clip, seconds, tags)


# --- money --------------------------------------------------------------------------------------------------------

MONEY = [
    (r'make_it_rain', 'Make it rain'),
    (r'throw_single', 'Throw a bill'), (r'throw_double', 'Throw two bills'), (r'throw_triple', 'Throw three bills'),
    (r'throw_touchpad', 'Flick a bill'), (r'throw_[a-j]$', 'Throw bills'),
    (r'release_finish', 'Let the last bills go'), (r'release_[a-d]$', 'Let the bills fly'),
    (r'chug_loop', 'Make it rain, spreading the stack again and again'), (r'chug_intro', 'Start making it rain, spreading the stack'),
    (r'chug_outro', 'Stop making it rain'), (r'chug_finish', 'Make it rain to the last bill'),
    (r'chug_from_1h', 'Make it rain from one hand, spreading the stack'), (r'^chug$', 'Make it rain, spreading the stack'),
    (r'^single_from', 'Peel off a bill'), (r'^single$', 'Peel off a bill'),
    (r'^sweep$', 'Spread the stack in a fan'), (r'base_max_hold|^max_hold$', 'Show off a big stack'),
    (r'1h_to_2h_max_hold|1h_to_max_2h_hold|2h_to_max_hold', 'Take a big stack in both hands'),
    (r'1h_to_max_hold|1h_to_max_1h_hold', 'Raise a big stack'), (r'1h_to_2h', 'Take the stack in both hands'),
    (r'2h_to_1h', 'Take the stack in one hand'), (r'lh_to_rh|rh_to_lh', 'Pass the stack to the other hand'),
    (r'^intro_front$', 'Take out the stack'), (r'^intro_back$', 'Take out the stack from behind'), (r'^intro$', 'Take out the stack'),
    (r'^putaway', 'Put the stack away'), (r'^base$', 'Hold the stack'), (r'^finish$', 'Done with the stack'),
    (r'^abort$', 'Put the stack down'),
]


def money(out, d, parts, clip, seconds):
    if re.search(r'_(l|r)(90|180)$|trans_base|high_to|mid_to|low_to|_close$|_far$', clip):
        return
    what = next((t for p, t in MONEY if re.search(p, clip)), None)
    if not what:
        return
    if re.search(r'_[a-j]$', clip) and what in ('Throw bills', 'Let the bills fly'):
        what = with_number(what, clip)
    hand = 'left hand' if 'lefthand' in parts else 'right hand'
    how = [hand if '1h' in parts else 'both hands, from the ' + hand]
    for p in ('high', 'mid', 'low'):
        if p in parts:
            how.append({'high': 'held high', 'mid': 'at the chest', 'low': 'held low'}[p])
    folder = 'Money/Sitting' if 'sit' in parts else 'Money'
    gender = gender_of(parts) if 'storyped' in parts else None
    if gender:
        how.append(gender)
    loop = ' loop' if clip in ('base', 'chug_loop') or 'max_hold' in clip and not clip.startswith(('1h', '2h')) else ''
    out.add(folder, '%s (%s)' % (what, ', '.join(how)), d, clip, seconds, loop.strip())


# --- dances -------------------------------------------------------------------------------------------------------

STYLE = {'techno': 'Techno', 'rock': 'Rock', 'hiphop': 'Hip hop', 'latin': 'Latin', 'sexy': 'Sexy', 'twerk': 'Twerk', 'drunk': 'Drunk'}
ENERGY = {'low': 'low energy', 'med': 'medium energy', 'high': 'high energy', 'max': 'all out'}


def dance(out, d, parts, clip, seconds):
    # ambient@scenarios@stand@dance@<style>[@<flavour>]@<energy>@<gender>_a@average@base|idles@idle_lo|idle_med
    i = parts.index('dance')
    style = STYLE.get(parts[i + 1])
    if not style or '@lod' in d or 'react_look' in parts or 'stand_enter' in parts or 'stand_exit' in parts or 'trans' in parts:
        return
    rest = parts[i + 2:]
    flavour = [p for p in rest if p in ('cringe', 'cool', 'sexy', 'bad', 'good')]
    energy = next((ENERGY[p] for p in rest if p in ENERGY), None)
    who = gender_of(rest)
    what = []
    if energy:
        what.append(energy)
    if flavour:
        what.append({'cringe': 'awkward'}.get(flavour[0], flavour[0]))
    head = ', '.join(what) if what else 'dance'
    if 'base' in rest and clip == 'base':
        title = '%s, groove (%s)' % (head, who or 'anyone')
        out.add('Dances/' + style, title, d, clip, seconds, 'loop')
    elif 'idles' in rest and clip.startswith('idle_'):
        title = '%s, move %d (%s)' % (head, number_of(clip) or 1, who or 'anyone')
        out.add('Dances/' + style, title, d, clip, seconds)


# --- on a car -----------------------------------------------------------------------------------------------------

CAR_ACTION = [
    ('sit@onhood', 'Sit on the hood'), ('sit@ontrunk', 'Sit on the trunk'), ('sitting@onhood', 'Sit on the hood'),
    ('sitting@bedside', 'Sit on the side of the bed'), ('lying@onhood', 'Lie back on the hood'), ('lean@backonhood', 'Lean back on the hood'),
    ('lean@backonsidepanel@left', 'Lean back on the side, left'), ('lean@backonsidepanel', 'Lean back on the side'),
    ('lean@overroof@left', 'Lean over the roof, left'), ('lean@overroof@right', 'Lean over the roof, right'),
    ('lean@overroof', 'Lean over the roof'), ('lean@truckbedsides', 'Lean on the side of the bed'),
    ('standing@onroof', 'Stand on the roof'), ('admire', 'Admire it'), ('buff@hood@withrag', 'Polish the hood'),
    ('buff@roof@withrag@right', 'Polish the roof, right'), ('buff@roof@withrag', 'Polish the roof'),
    ('buff@sidepanels@withrag@left', 'Polish the side, left'), ('buff@sidepanels@withrag', 'Polish the side'),
    ('clean@rims@left_rear', 'Clean a rim, left rear'), ('clean@rims@right_rear', 'Clean a rim, right rear'),
    ('clean@rims@right', 'Clean a rim, right'), ('clean@rims', 'Clean a rim'), ('clean@windshield@left', 'Clean the windshield, left'),
    ('clean@windshield@right', 'Clean the windshield, right'), ('lying@tinker', 'Work under it'), ('tinker@left', 'Tinker with it, left'),
    ('tinker@right', 'Tinker with it, right'), ('tinker', 'Tinker with it'), ('inspect@engine', 'Look at the engine'),
    ('drink@left', 'Drink by it, left'), ('drink@right', 'Drink by it, right'),
]


def on_vehicle(out, d, parts, clip, seconds):
    # ambient@scenarios@vehicle@exterior@<vehicle>@<action...>@<gender>_a@average@base|idles@...|stand_enter|stand_exit
    # ambient@scenarios@shared@vehicle@truck@...
    if 'lod' in parts or 'react_look' in parts or 'trans' in parts:
        return
    vehicle = next((p for p in parts if p in ('car', 'truck', 'motorcycle', 'atv')), None)
    if not vehicle:
        return
    joined = '@'.join(parts)
    action = next((t for k, t in CAR_ACTION if '@%s@' % k in '@' + joined + '@'), None)
    if not action:
        return
    who = gender_of(parts) or 'anyone'
    folder = {'car': 'On a car', 'truck': 'On a truck', 'motorcycle': 'By a motorcycle', 'atv': 'By an ATV'}[vehicle]
    if 'base' in parts and clip == 'base':
        out.add(folder, '%s (%s)' % (action, who), d, clip, max(seconds, 0.3), 'loop')
    elif 'idles' in parts and clip.startswith('idle_'):
        out.add(folder, '%s, idle %d (%s)' % (action, number_of(clip) or 1, who), d, clip, seconds)
    elif 'stand_enter' in parts and clip.startswith(('stand_enter', 'enter')):
        side = ', right foot first' if clip.endswith('_rf') else ', left foot first' if clip.endswith('_lf') else ''
        where = ', from behind' if 'back' in clip else ''
        out.add(folder, '%s, getting there%s%s (%s)' % (action, where, side, who), d, clip, seconds)
    elif 'stand_exit' in parts and clip.startswith(('stand_exit', 'exit')):
        out.add(folder, '%s, getting off%s (%s)' % (action, ', to the back' if 'back' in clip else '', who), d, clip, seconds)


# --- gestures -----------------------------------------------------------------------------------------------------

GESTURE_KIND = [
    ('Insults', ('midfinger', 'slowmidfinger', 'bird', 'kissbird', 'cutneck', 'jerk', 'insult')),
    ('Threats', ('pointthreaten', 'threaten', 'shoot', 'fist', 'fistpunct')),
    ('Point', ('point', 'pointself', 'pointdown', 'pointside', 'pointback', 'pointall', 'headpoint', 'headpointside')),
    ('Wave', ('wave', 'slowwave', 'defusewave', 'dismisswave', 'waveinpunct')),
    ('Come here', ('wavein', 'comeon', 'comehere', 'come', 'hurryup', 'callout')),
    ('Shrug', ('shrug',)),
    ('Cheer', ('cheer', 'fistpump')),
    ('Calm down', ('calmdown', 'defuse', 'appease', 'openarms', 'handsup')),
    ('Stop', ('stop',)),
    ('Laugh', ('laugh', 'chuckle', 'laughpunct')),
    ('Yes and no', ('nod', 'headshake', 'disagree')),
    ('Look around', ('lookaround', 'lookover', 'lookat', 'lookside', 'lookup')),
    ('Hands to the face', ('coverface', 'touchface', 'headtouch', 'facepalm')),
    ('Hand on the chest', ('touchchest',)),
    ('Talking', ('punct', 'puncthold', 'punc', 'talkside', 'firm', 'stern', 'chinup', 'taphands', 'crossmid', 'crosshigh')),
    ('Storm off', ('stormoff',)),
]
MOOD = {
    'pos': 'happy', 'positive': 'happy', 'hap': 'happy', 'neg': 'annoyed', 'negative': 'annoyed', 'neut': 'calm', 'neutr': 'calm',
    'neu': 'calm', 'neutral': 'calm', 'ang': 'angry', 'angry': 'angry', 'frustr': 'frustrated', 'frust': 'frustrated', 'agg': 'aggressive',
    'aggro': 'aggressive', 'mock': 'mocking', 'dismiss': 'dismissive', 'desp': 'desperate', 'scar': 'scared', 'scared': 'scared',
    'sca': 'scared', 'cur': 'curious', 'ann': 'annoyed', 'surp': 'surprised', 'surpr': 'surprised', 'disg': 'disgusted', 'emb': 'embarrassed',
    'conf': 'confused', 'nerv': 'nervous', 'rel': 'relieved', 'prov': 'provoking', 'ins': 'insulting', 'bored': 'bored',
}
PLACE = {'frontmid': 'in front', 'fronthigh': 'high in front', 'frontlow': 'low in front', 'frontmed': 'in front', 'sidemid': 'to the side',
         'sidehigh': 'high to the side', 'sidelow': 'low to the side', 'frontside': 'in front and to the side'}
STYLE_OF = {'street': 'street', 'neutral': 'plain', 'common': 'plain', 'effeminate': 'flamboyant', 'shouter': 'loud', 'shover': 'pushy',
            'aggro': 'tough', 'karen': 'entitled', 'jason': 'Jason', 'lucia': 'Lucia', 'kai': 'Kai', 'wyman': 'Wyman', 'silent': 'silent',
            'cops': 'cop', 'italian': 'Italian'}


def gesture(out, d, parts, clip, seconds, kinds_seen):
    # gameplay@gestures@amb|common@...: "aggro_agg_midfinger_fronthigh_r_001".
    if any(p in parts for p in ('sitting', 'in_vehicle', 'bike', 'scuba', 'leaning_out', 'aiming', 'listener_negative', 'listener_neutral',
                                'listener_positive', 'target_behind', 'animal_interaction', 'conversational_idles')):
        return
    words = clip.split('_')
    kind = None
    action = None
    for w in words:
        for k, actions in GESTURE_KIND:
            if w in actions:
                kind, action = k, w
                break
        if kind:
            break
    if not kind:
        return
    mood = next((MOOD[w] for w in words if w in MOOD), None)
    place = next((PLACE[w] for w in words if w in PLACE), None)
    hands = 'both hands' if 'lr' in words else None
    style = next((STYLE_OF[p] for p in parts if p in STYLE_OF and p not in ('common', 'neutral')), None)
    gender = gender_of(parts)
    name = {'midfinger': 'Middle finger', 'slowmidfinger': 'Slow middle finger', 'bird': 'Flip the bird', 'kissbird': 'Kiss and flip the bird',
            'cutneck': 'Cut-throat', 'jerk': 'Jerk-off sign', 'pointthreaten': 'Point, threatening', 'shoot': 'Finger gun to the head',
            'fist': 'Fist', 'fistpunct': 'Fist, punching the air', 'wavein': 'Wave them over', 'comeon': 'Come on', 'comehere': 'Come here',
            'hurryup': 'Hurry up', 'callout': 'Call out', 'defuse': 'Easy now', 'appease': 'Settle down', 'openarms': 'Open arms',
            'handsup': 'Hands up', 'coverface': 'Cover the face', 'touchface': 'Touch the face', 'headtouch': 'Hand to the head',
            'touchchest': 'Hand on the chest', 'punct': 'Make a point', 'puncthold': 'Make a point and hold it', 'punc': 'Make a point',
            'talkside': 'Talk to the side', 'firm': 'Firm', 'stern': 'Stern', 'chinup': 'Chin up', 'taphands': 'Tap the hands',
            'crossmid': 'Arms crossed', 'crosshigh': 'Arms crossed high', 'stormoff': 'Storm off', 'headshake': 'Shake the head',
            'nod': 'Nod', 'disagree': 'Disagree', 'lookaround': 'Look around', 'lookover': 'Look over', 'lookat': 'Look at them',
            'lookside': 'Look to the side', 'lookup': 'Look up', 'laughpunct': 'Laugh', 'pointself': 'Point at self',
            'pointdown': 'Point down', 'pointside': 'Point to the side', 'pointback': 'Point back', 'pointall': 'Point at everyone',
            'headpoint': 'Point at the head', 'headpointside': 'Point at the head', 'slowwave': 'Slow wave', 'defusewave': 'Wave it off',
            'dismisswave': 'Wave them off', 'waveinpunct': 'Wave them over'}.get(action, action.capitalize())
    bits = [b for b in (mood, place, hands) if b]
    title = name + (', ' + ', '.join(bits) if bits else '')
    who = [b for b in (style, gender) if b]
    if who:
        title += ' (%s)' % ', '.join(who)
    key = (kind, title, round(seconds, 1))
    if key in kinds_seen:
        return
    kinds_seen.add(key)
    folder = 'Gang signs' if kind in ('Insults', 'Threats') else 'Gestures/' + kind
    # Talking is most of the game's gestures: the plain and street ones only.
    if kind == 'Talking' and style not in (None, 'street', 'tough', 'pushy'):
        return
    out.add(folder, with_number(title, clip), d, clip, seconds)


# --- held at gunpoint ---------------------------------------------------------------------------------------------

def intimidation(out, d, parts, clip, seconds):
    # gameplay@interaction_ped@intimidation@on_foot|on_knees|on_ass[_tough|_female]@idle|flinch|react|transition|back_away...
    state = parts[3]
    base = state.replace('_tough', '').replace('_female', '')
    where = {'on_foot': 'Standing', 'on_knees': 'On the knees', 'on_ass': 'On the ground'}.get(base)
    if not where:
        return
    how = []
    if '_tough' in state:
        how.append('tough')
    if '_female' in state:
        how.append('Woman')
    rest = parts[4:]
    group = rest[0] if rest else ''
    what = None
    loop = ''
    if group == 'idle' and clip == 'idle' and len(rest) == 1:
        what, loop = 'Held at gunpoint', 'loop'
    elif group == 'idle_hostage' and clip == 'idle':
        what, loop = 'Held hostage', 'loop'
    elif group == 'idle_hunker' and clip == 'idle':
        what, loop = 'Hunkered down', 'loop'
    elif group == 'idle' and clip.startswith('fidget_'):
        what = with_number('Nervous fidget', clip)
    elif group == 'flinch' and clip.startswith('flinch_'):
        what = with_number('Flinch', clip)
    elif group == 'react' and re.match(r'react_[a-j]$', clip):
        what = with_number('React to a threat', clip)
    elif group == 'transition' and re.match(r'(to_on_\w+?)_[a-j]$', clip):
        to = re.match(r'to_(on_\w+?)_[a-j]$', clip).group(1)
        what = with_number({'on_foot': 'Get up', 'on_knees': 'Get down on the knees', 'on_ass': 'Fall back to the ground'}.get(to, to), clip)
    elif group == 'back_away' and clip in ('back_away_fwd_0', 'back_away_fwd_-0'):
        what = 'Back away'
    elif group == 'reposition' and clip.startswith('var_'):
        what = with_number('Shuffle round', clip)
    if not what:
        return
    out.add('Held at gunpoint/' + where, what + (' (%s)' % ', '.join(how) if how else ''), d, clip, seconds, loop)


# --- the rest: scripted events, performances, hangouts, businesses, activities, poses --------------------------------

def scripted(out, d, parts, clip, seconds):
    # scripted@non_interactive_events|performances|hang_outs|businesses|activities@<event>@...: a clip per person in it
    # ("action_ped_00", "loop_ped_01"); a camera's or a prop's are left out by SKIP_CLIP.
    family = parts[1]
    if family == 'non_interactive_events' and len(parts) > 2 and parts[2] in ('creatures',):
        return
    # The story's own hangouts (a barbecue, a breakfast with its people and things) and the arcade's and races' scenes are
    # left out: each is one moment of the story with what it needs around it.
    if family == 'hang_outs' or (family == 'activities' and len(parts) > 2 and parts[2] in ('arcade', 'racing', 'drone', 'golf')):
        return
    # A gun looked over: with the other inspections.
    if 'gun_examine' in parts:
        if seconds >= 0.8 and re.search(r'(^|_)action(_|$)', clip):
            how = ['sitting' if 'sit_chair' in parts else 'standing', 'two hands' if '2h' in parts else 'one hand']
            who = gender_of(parts[parts.index('gun_examine'):])
            if who:
                how.append(who)
            out.add('Guns/Pistol/Inspect', 'Look the gun over (%s)' % ', '.join(how), d, clip, seconds, PISTOL)
        return
    if seconds < 0.8:
        return
    event = parts[2] if len(parts) > 2 else family
    folder = EVENT_FOLDER.get(event)
    if folder is None:
        folder = {'non_interactive_events': 'Street moments', 'performances': 'Shows', 'hang_outs': 'Hanging out',
                  'businesses': 'Work', 'activities': 'Activities'}.get(family, 'Other')
    if not re.search(r'(ped|player|male|female|man|woman|lucia|jason|_p\d|^p\d|dancer|guard|base|idle|loop|action|enter|exit|intro|outro)',
                     clip):
        return
    # What needs another body or a thing that is not there, or only takes one place to another: a transition, a helper of
    # an attachment, clothes put on and off, a part played with the person's own character.
    if re.search(r'(attach|helper|cloth|(^|_)to(_|$)|trans|^cc_|player_interaction|placemoney|_cam$|camera)', clip) or \
            any(p in parts for p in ('player_interaction', 'transitions_and_positionloops', 'clockwise', 'counterclockwise', 'approach')):
        return
    # A clip for a thing the people use (a DJ's turntable and headphones, a pump's hose, a pool cue, a chair, a car): the
    # thing's own, not a person's. Such a clip ends with the thing's name.
    last = re.sub(r'_\d+[a-z]?$', '', clip).split('_')[-1]
    if '^' in clip or (last in PROP_WORDS and '_dj_' not in clip):
        return
    if family in ('activities', 'businesses') and event != 'strip_club' and \
            not re.search(r'(^|_)(loop|base|idle|action)(_|$)', clip):
        return
    words = [w for w in re.split(r'[_@]+', clip) if w and not re.match(r'(ped|p)?\d+$', w) and w not in ('ped', 'player')
             and not re.match(r'^\d[mfg]?(\d[mfg])*$', w) and not re.match(r'^v?\d+$', w)]
    clip_words = ' '.join(words) or 'action'
    sub = [p for p in parts[3:] if p not in ('m', 'f', 'male', 'female', 'a', 'b', 'c', 'base', 'var_a', 'var_b', 'delights', 'prototype',
                                              'joh', 'generic', 'stand', 'standing') and not re.match(r'^\d+[mfg]', p)
           and not re.match(r'^(ig|pfr|ho|prf)\d*', p)]
    what = EVENT_NAME.get(event, event.replace('_', ' ').capitalize())
    if sub:
        what += ', ' + ' '.join(s.replace('_', ' ') for s in sub[:2])
    who = re.search(r'ped_?(\d+)', clip)
    title = '%s: %s' % (what, clip_words)
    if who:
        title += ' (person %d)' % (int(who.group(1)) + 1)
    loop = 'loop' if re.search(r'(^|_)(loop|base|idle)(_|$)', clip) else ''
    out.add(folder, title, d, clip, seconds, loop)


PROP_WORDS = {
    'vehicle', 'chair', 'table', 'laptop', 'cue', 'headphones', 'bottle', 'stool', 'pumphose', 'gaspump', 'gaspumphose', 'beer',
    'mixer', 'turntable', 'stack', 'pumphandle', 'tequila', 'sedan', 'glass', 'cigarette', 'cash', 'ashtray', 'reverb',
    'delay', 'bike', 'vape', 'sprunk', 'shot', 'mic', 'suv', 'motorbike', 'cellphone', 'phone', 'phone1', 'target',
    'turntable', '02b', 'cup', 'bag', 'box', 'can', 'lighter', 'joint', 'plate', 'tray', 'guitar', 'ball', 'board', 'camera',
    'remote', 'controller', 'drill', 'hammer', 'broom', 'mop', 'bucket', 'sponge', 'rag', 'hose', 'nozzle', 'pen', 'paper',
    'clipboard', 'book', 'magazine', 'newspaper', 'menu', 'card', 'cards', 'dice', 'chips', 'coin', 'wallet', 'keys', 'key',
    'umbrella', 'leash', 'dog', 'cat', 'bench', 'sofa', 'couch', 'bed', 'door', 'gate', 'counter', 'register', 'atm', 'truck',
}

EVENT_FOLDER = {
    'street_flexing': 'Flexing', 'influencer': 'Flexing', 'pose_for_photo': 'Flexing', 'selfie': 'Flexing', 'ped_selfie': 'Flexing',
    'workout': 'Flexing', 'gang': 'Gang', 'insult': 'Gang signs', 'party': 'Party', 'club': 'Party', 'ped_twerk': 'Dances/Twerk',
    'bored_youth': 'Hanging out', 'hangouts': 'Hanging out', 'count_cash': 'Money', 'sugar_daddy_atm': 'Money', 'strip_club': 'Party',
    'drugs': 'Street moments', 'homeless': 'Street moments', 'tourist': 'Street moments', 'police': 'Street moments',
}
EVENT_NAME = {
    'street_flexing': 'Street flexing', 'influencer': 'Influencer', 'pose_for_photo': 'Pose for a photo', 'selfie': 'Selfie',
    'ped_selfie': 'Selfie', 'workout': 'Workout', 'gang': 'Gang', 'insult': 'Insult', 'party': 'Party', 'club': 'Club',
    'ped_twerk': 'Twerk', 'bored_youth': 'Bored kids', 'hangouts': 'Hangout', 'count_cash': 'Count cash', 'sugar_daddy_atm': 'ATM',
    'strip_club': 'Strip club', 'check_hair_mirror': 'Check the hair', 'strange_meditation': 'Meditate', 'rage_machine': 'Rage at a machine',
    'sore_joints': 'Sore joints', 'gas_huffing': 'Huff gas', 'finish_haircut': 'Finish a haircut', 'eavesdrop': 'Eavesdrop',
    'prf_delig': 'DJ at a club', 'prf_johdj01': 'DJ set', 'prf_vltdj01': 'DJ set, the second',
}


def poses(out, d, parts, clip, seconds):
    # standard_poses@human|male|mannequin@...: poses a body is put in.
    if 'creatures' in parts:
        return
    sub = ' '.join(p.replace('_', ' ') for p in parts[1:] if p not in ('human', 'gen_male', 'male'))
    title = clip.replace('_', ' ')
    if sub:
        title = '%s, %s' % (title, sub)
    out.add('Poses', title, d, clip, max(seconds, 0.1), 'loop')


def inventory(out, d, parts, clip, seconds):
    # gameplay@inventory@weapons|gen@...: taking things out and putting them away.
    if seconds < 0.6:
        return
    words = clip.replace('_', ' ')
    sub = ' '.join(p.replace('_', ' ') for p in parts[3:6])
    folder = 'Guns/Draw and put away' if parts[2] == 'weapons' else 'Hands/Take out and put away'
    out.add(folder, '%s (%s)' % (words, sub) if sub else words, d, clip, seconds)


def inspect_weapon(out, d, parts, clip, seconds):
    what = INSPECT.get(clip)
    if not what:
        return
    if '2h' in parts:
        what += ', two hands'
    loop = ' loop' if clip.endswith('_base') else ''
    out.add('Guns/Pistol/Inspect', what, d, clip, seconds, PISTOL + loop)


def selfie_pose(out, d, parts, clip, seconds):
    # ambient@iteminteraction@cellphone@lh|rh@portrait@camera@selfie@poses@...: hand signs for a selfie (the phone is not there).
    if seconds < 0.8 or '_to_' in clip:
        return
    words = clip.replace('_base', '').replace('_', ' ')
    who = gender_of(parts) or 'anyone'
    hand = 'phone in the left hand' if 'lh' in parts else 'phone in the right hand'
    out.add('Flexing/Selfie poses', '%s (%s, %s)' % (words.capitalize(), who, hand), d, clip, seconds,
            'loop' if clip.endswith('base') else '')


ITEM_THINGS = {
    'bottle': 'beer bottle', 'bottlelarge': 'large bottle', 'cafecito': 'cafecito', 'can': 'can', 'champagnebottle': 'champagne bottle',
    'cocktailglass': 'cocktail glass', 'coffeetogocup': 'takeaway coffee', 'fastfoodcup': 'fast food cup', 'glass': 'glass',
    'hurricane': 'hurricane glass', 'mug': 'mug', 'shotglass': 'shot glass', 'tequila': 'tequila', 'travelmug': 'travel mug',
    'tumblerstraw': 'tumbler with a straw', 'waterbottle': 'water bottle', 'wine': 'wine glass',
    'cigar': 'cigar', 'cigarette': 'cigarette', 'ecigarette': 'vape', 'joint': 'joint', 'vapemod': 'box vape'}
PHONE_WAYS = [('portrait@camera@selfie', 'Selfie, upright'), ('landscape@camera@selfie', 'Selfie, sideways'),
              ('portrait@camera@spectate', 'Film what goes on, upright'), ('portrait@camera@regular', 'Film with the phone, upright'),
              ('portrait@camera@relaxed', 'Film with the phone, relaxed'), ('landscape@camera@regular', 'Film with the phone, sideways'),
              ('landscape@generic', 'Look at the phone, sideways'), ('portrait@generic', 'Look at the phone'), ('voicecallurgent', 'On the phone, urgent'),
              ('voicecall@speaker', 'On the phone, speaker'), ('voicecall', 'On the phone'), ('flashlight@sweep', 'Light the way with the phone'),
              ('heldatside', 'Phone held at the side')]
ITEM_MOVES = {'base': '', 'sweep': 'panning', 'sweep_low': 'panning low', 'sweep_high': 'panning high', 'pullout': 'taking it out',
              'putaway': 'putting it away', 'loop': ''}


def with_item(out, d, parts, clip, seconds):
    # ambient@iteminteraction@cellphone|drink|smoke@...: someone with a phone, a drink or a smoke in one hand.
    if seconds < 0.8 or 'transitions' in parts or 'sitting' in parts or 'interrupt' in parts or 'hud' in parts or 'bike' in parts:
        return
    left = 'lh' in parts or 'lefthand' in parts
    hand = 'left hand' if left else 'right hand'
    loop = 'loop' if clip in ('base', 'sweep', 'loop') or clip.startswith(('base', 'sweep')) else ''
    if parts[2] == 'cellphone':
        if not ('lh' in parts or 'rh' in parts) or clip not in ITEM_MOVES or 'breakout' in parts or 'notification' in parts or 'zoom' in parts:
            return
        rest = '@'.join(parts[4:])
        way = next((title for key, title in PHONE_WAYS if rest == key), None)
        if way:
            move = ITEM_MOVES[clip]
            out.add('Phone', '%s%s (%s)' % (way, ', ' + move if move else '', hand), d, clip, seconds, loop)
        return
    thing = ITEM_THINGS.get(parts[3])
    if not thing or 'storyped' in parts or '2h' in parts:
        return
    folder = 'Drinks' if parts[2] == 'drink' else 'Smoking'
    height = next((h for h in ('low', 'mid', 'high', 'xhigh') if h in parts), None)
    who = gender_of(parts)
    end = '(%s%s)' % (who + ', ' if who == 'Woman' else '', hand)
    more = ' ' + {'low': 'at the side', 'mid': 'at the waist', 'high': 'up', 'xhigh': 'high up'}[height] if height else ''
    m = re.fullmatch(r'(drink|chug|sip|smoke|drag)(?:_([a-z]+|\d))?', clip)
    if clip in ('base', 'base_low'):
        title = 'Hold a %s%s %s' % (thing, more or (' at the side' if clip == 'base_low' else ''), end)
        if (folder, title) not in out.rows:
            out.add(folder, title, d, clip, seconds, loop)
    elif m and m.group(2) not in ('discard', 'putaway', 'ash'):
        what = {'drink': 'Drink from', 'chug': 'Chug from', 'sip': 'Sip from', 'smoke': 'Smoke', 'drag': 'Drag on'}[m.group(1)]
        if folder == 'Smoking' and what == 'Chug from':
            what = 'Take a long pull on'
        title = '%s a %s %s' % (what, thing, end)
        if (folder, title) not in out.rows:   # one of each: the others differ by where the hand comes from
            out.add(folder, title, d, clip, seconds)


RULES = [
    (re.compile(r'^ambient@iteminteraction@inspection@weapons@'), inspect_weapon),
    (re.compile(r'^ambient@iteminteraction@policeradio@(pistol|rifle)@'), police_radio),
    (re.compile(r'^gameplay@gestures@common@aiming@(pistol|rifle)'), aiming_gesture),
    (re.compile(r'^gameplay@ai_combat@gang_m@'), gang_combat),
    (re.compile(r'^ambient@iteminteraction@(scenarios@sit@sofa@vip@joh@)?misc@moneystack@'), money),
    (re.compile(r'^ambient@scenarios@stand@dance@'), dance),
    (re.compile(r'^ambient@scenarios@(vehicle@exterior|shared@vehicle)@'), on_vehicle),
    (re.compile(r'^gameplay@interaction_ped@intimidation@'), intimidation),
    (re.compile(r'^ambient@iteminteraction@cellphone@(lh|rh)@portrait@camera@selfie@poses@'), selfie_pose),
    (re.compile(r'^ambient@iteminteraction@(cellphone|drink|smoke)@'), with_item),
    (re.compile(r'^scripted@(non_interactive_events|performances|hang_outs|businesses|activities)@'), scripted),
    (re.compile(r'^standard_poses@(human|male|mannequin)'), poses),
    (re.compile(r'^gameplay@inventory@weapons@'), inventory),
]


def main(paths):
    out = Out()
    kinds_seen = set()
    rows = []
    for path in paths:
        with open(path, encoding='utf-8') as f:
            for line in f:
                line = line.strip()
                if line:
                    rows.append(json.loads(line))
    # Standing gestures before others of the same name, and the game's own order otherwise.
    rows.sort(key=lambda r: r['dict'])
    unused = defaultdict(int)
    for row in rows:
        d = row['dict']
        parts = d.split('@')
        if any(p.endswith('_fp') or p == 'fp' for p in parts):
            continue
        rule = next((fn for pat, fn in RULES if pat.search(d)), None)
        if not rule:
            unused['@'.join(parts[:3])] += 1
            continue
        names = {clip for clip, _ in row['clips']}
        for clip, seconds in row['clips']:
            if SKIP_CLIP.search(clip) or seconds <= 0 or (d, clip) in SKIP_ONE:
                continue
            # "action" beside "action_ped_00" is the clip of the thing they handle, or of the whole scene.
            if any(name.startswith(clip + '_ped') and re.fullmatch(r'(_\d+)?', name[len(clip) + 4:]) for name in names):
                continue
            if rule is gesture:
                gesture(out, d, parts, clip, seconds, kinds_seen)
            else:
                rule(out, d, parts, clip, seconds)
    carries(out)
    # An alternate title in the weapon shortcut. Preserve the original gesture path for existing films.
    out.rows[('Guns/Carry', 'Raise overhead, one hand')] = (
        'gameplay@gestures@amb@male@neutral@standing', 'mnu_pos_cheer_fronthigh_r_003', 3.8, 'gun')
    out.rows[('Guns/Carry', 'On back, pistol raised')] = (
        'scripted@non_interactive_events@selfie@regular@ground@laying_back@m', 'action_ped_00', 9.167, 'pistol revolver')
    # Two rappers' show out of the game's own story: the only clips where someone performs with a microphone.
    show = 'cin@clb_party_mcs9_security_remove_rapper_'
    for title, scene, who, seconds in (
            ('out to the edge', 'p2_t03', 'baelux', 24.933), ('to the side', 'p2_t03', 'roxyrashad', 24.933),
            ('on the spot', 'p3_pr1_t08', 'baelux', 26.633), ('on the spot, low', 'p3_pr1_t08', 'roxyrashad', 26.633),
            ('hands going', 'p3_t03', 'baelux', 24.9), ('across the stage', 'p3_t03', 'roxyrashad', 24.9)):
        out.rows[('Shows', 'Rap on stage, %s (microphone, right hand)' % title)] = (show + scene, who, seconds, '')
    out.cap(MOST_ALIKE)
    out.write(sys.stdout)
    folders = defaultdict(int)
    for (folder, _title) in out.rows:
        folders[folder] += 1
    for folder in sorted(folders):
        sys.stderr.write('%6d  %s\n' % (folders[folder], folder))
    sys.stderr.write('%6d  in all\n' % len(out.rows))


RULES.insert(3, (re.compile(r'^gameplay@gestures@(amb|common|scripted)@'), gesture))

if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    # The list is kept with LF line ends, on Windows too.
    sys.stdout.reconfigure(newline='\n')
    main(sys.argv[1:])
