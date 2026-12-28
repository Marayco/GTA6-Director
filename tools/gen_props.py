"""Makes data/props.txt, the list of objects the Props picker offers.

  python tools/gen_props.py <DrawableList.ini> <FragmentList.ini> [data/props.txt]

The two lists are the model names of the game's files as gta-vi-data-dumps publishes them (THIRD_PARTY_NOTICES.md).
Kept are the objects that stand by themselves: no far-away versions, broken pieces, parts of buildings or things made
for one mission. Each is sorted into a category by the first word of its name, and of a family (the same name with
other numbers and letters) only the first few are listed. A model may be in
two categories. Every other object can still be placed by its model name.
"""
import re
import sys

PREFIX = "prop_am_"
MOST_OF_A_FAMILY = 5

# A name with one of these words is a far-away version, a broken piece or a helper, not an object to place.
LEFT_OUT = set("""batchlod batch slod batchslod lod hi vlod alpha debris dmg damaged broken destroyed burnt shard shards
piece pieces chunk parts part cableatt decal decals filler tilable collision col proxy shadow anim emp code dest ic ie
breakable frag frags gib gibs shell int nc ld cs mission rtfce card cash ped scrp off ragdoll hinge slave master
cherenkov prices price bez clbfut""".split())

# What a film set is dressed with, picked by hand: the first category of the picker.
FILM_SET = """light_studio_softbox_01a light_studio_01a stage_light_01a stage_light_01b stage_light_02a stage_light_02b
stage_light_array_01a light_stage_01a light_stage_02a camera_reflector_01a camera_shoulderrig_01a
camera_studio_desk_01a camera_video_01a camera_video_02a rod_tripod_01a tv_greenscreen_01a
wall_concrete_backdrop_01a wall_concrete_backdrop_01b microphone_stand_01a microphone_stand_02a
microphone_tabletop_02a studio_desk_mixing_01a studio_mixing_01a studio_equipmentcart_01a speaker_stage_01a
speaker_stage_01b speaker_stage_01c speaker_stage_02a speaker_megaphone_01a flightcase_01a flightcase_01b
flightcase_01c cablespool_01a cablespool_02a barrier_rope_01a barrier_metal_01a roadcone_01a roadcone_light_01a
gazebo_01a coolbox_01a""".split()

# Objects with a screen a video can be shown on, picked by hand: the category, the model they are listed after, and their
# whole names. They are listed whatever the two files and the rules above say of them.
SCREENS = [
    ("Film set", "prop_am_tv_greenscreen_01a",
     """prop_am_excon_outdoor_movie_screen_01a prop_am_scaffold_screen_01a prop_am_cs_csc_stu_stadm_int_rt_01a
        prop_am_vertical_monitor_lcd_01a prop_am_vertical_monitor_lcd_02a"""),
    ("Electronics and office", "prop_am_tv_02c",
     """prop_am_tv_02d prop_am_tv_03a prop_am_tv_03b prop_am_tv_04a prop_am_tv_04b prop_am_tv_05a prop_am_tv_06a
        prop_am_tv_06b prop_am_tv_07a prop_am_tv_08a prop_am_tv_08b prop_am_tv_09a prop_am_tv_10a prop_am_tv_11a
        prop_am_ld_tv_sn42_01a"""),
    ("Stage and music", "prop_am_turntable_box_01c",
     """le_screen_b_club_large_a_01 le_screen_b_club_large_b_01 le_screen_b_club_small_a_01
        le_screen_b_club_nine1nine_16x9_01 le_z_dn02b_clb_1_screen_01 le_z_sb01_screen_vip_01 le_screen_diodes_large_01a
        le_screen_b_megamundo_02a le_screen_b_ocean_view_hotel_04a le_screen_b_sb_13_bld2_structure1a
        le_screen_b_sb_40_tower2_01"""),
]

CATEGORIES = [
    ("Furniture",
     """chair sofa table bench bed desk cabinet shelf shelves shelving drawers drawer cupboard wardrobe counter
        lounger armchair stool bookcase coatrack rug cushion mattress headboard bedpillow doghouse curtain blinds
        partition towelrack bedtray winerack"""),
    ("Home and kitchen",
     """fridge microwave cooker kettle toaster blender oven dishwasher washing washer dryer vacuum fan clock vase
        candle candles candlestick book books magazine magazines picture painting paintings art wallart poster
        mirror pan pot plate plates cup glass bowl jug cutlery utensils kitchen kitchroll napkin tissue toilet
        toiletroll towel towels bathtub bathroom faucet soap shampoo toothbrush toothpaste toiletries laundry
        laundrybasket iron birdcage umbrella basket jar juicer chopping sock clothes clothpile coat hat backpack bag
        luggage shoe shoes shopping tote cleaning cleaner mopbucket broom bucket birdhouse watercooler ashtray
        lighter board"""),
    ("Electronics and office",
     """tv monitor laptop desktop pc phone smartphone mobile tablet printer copier scanner radio stereo speaker
        projector camera cctv server keypad intercom headphones harddrive usb fax shredder whiteboard clipboard
        folder notepad notebook pen pencil envelope paper files safe till atm player game dvd cd vinyl arcade
        arcadegame jukebox console display screen battery"""),
    ("Lights",
     """light ceilinglight walllight floorlight pathlight floodlight worklight lamp lantern torch lighttower
        fairylight festoonlight ropelightpole neon disco exitlight beacon chandelier lighting bridgelight studio"""),
    ("Stage and music",
     """microphone mic guitar piano drum drums dj turntable saxophone analoguemixer music flightcase stage lectern
        megaphone amp truss mannequin"""),
    ("Food and drink",
     """food beer wine champagne soda coke water juice coffee coctel cocktail drink drinks drinkable vodka whiskey
        rum gin tequila spirit liquor bottle bottles bread cake candy chips crisp snack snacks sandwich pizza fruit
        produce grocery canned cereal deli eat icecream cheese donut bun popcorn sauce sugar milk energy smoothie
        bbq grill coolbox cooler keg tray pumpkin watermelon banana orange chicken lobster fish readymeal sweet
        gumball vending seltzer cocktails"""),
    ("Street",
     """streetlight trafficlight trafficbarricade trafficdrum roadcone cone barrier bollard bin dumpster binbag
        rubbish recycle trash mailbox newsbox firehydrant phonebox busstop bikerack kiosk billboard signboard
        advertsign flag flagpole utilitypole electricbox parking gaspump gas pedcrossing roadside wavingflag statue
        sculpture clutter impactbarrier cart stall trolley sandbag protest turnstile viewingscope bikehire"""),
    ("Fences, doors and gates", "fence gate door rail wall tyrewall windsock flap grille"),
    ("Building site and tools",
     """construction scaffold pallet crate box barrel cement concrete wood woodpile plywood lumber log pipe pipes
        brick breezeblock drywall ladder stepladder tool toolbox tools workbench wheelbarrow welder compressor
        generator cablespool rope wire chain container crane const sack shovel paint spraypaint tape insulation
        girder steel rebar plasticpipe tarp safety hardcase storage tank silo fuel jerrycan oil machinery auto
        postlift trafficpaddle digger portobog chainsaw loader glassstillage"""),
    ("Beach and boats",
     """beach parasol surfboard boogie beachball inflatable pool paddlingpool lifering buoy boat dock marina anchor
        kayak fishing fishingnet lobstertrap oar outboard wetsuit suncream sunscreen sunshade boatlift ship barge
        pontoon flipflop palm sea jetski"""),
    ("Garden and farm",
     """garden plant tree hedge patio gazebo gazeebo tent camping firepit haybale farm lawnmower weedwacker sprayer
        horse livestock animal apiary feedbag terrarium gnome tikiman fountain chiminea firewood turfbale irrigation
        compost flower dog pigsty windpump canvas aframe awning carport"""),
    ("Sport and gym",
     """gym weight barbell dumbbell benchpress punching boxing treadmill basketball football soccer tennis
        tennisball volleyball golf bowling pooltable chess boardgame domino training exercise sport target
        skateboard bike swissball squat deadlift yoga trophy helmet toy cannon playing racing"""),
    ("Shops and bars",
     """bar bartop retail shopfront supermarket barber tattoo jewel jewelry watch watchface clothing thrift tshirt
        tshirts dispenser conveyor conv cigarettes cigarette cigarbox tobacco vape weed bong flyers flyer leaflet
        leaflets elevator escalator shaker maitre waiter"""),
    ("Medical",
     """medical medicine surgical wheelchair gurney defibrillator oxygencylinder pill pills crutch bandage sterile
        vials lab stretcher mobility"""),
    ("Decoration",
     """decor deco decoration orn balloon balloons halloween christmas banner headstone cemetery crypt boxtomb cross
        plaque horn trophyhead bird skull ufo tropical"""),
    ("Guns and military", "gun guncase gunstore ammo weapon weapons military knife grenade holster"),
    ("Vehicles and parts",
     """car truck trailer tyre tyres wheel engine wreck scrap railcar runway airport cargo uld coupe motorbike
        transmission forklift carwash licenceplate towbar vehdis bicycle tractor solarpanel"""),
]

# The names of one family: without its numbers and letters ("chair_wood_08a" -> "chair_wood").
VARIANT = re.compile(r"_(\d+[a-z]*|[a-z])$")


def family(name):
    while True:
        shorter = VARIANT.sub("", name)
        if shorter == name:
            return name
        name = shorter


def names_of(path):
    with open(path, encoding="utf-8", errors="replace") as lines:
        for line in lines:
            name = line.strip().lower()
            if name.startswith(PREFIX) and re.fullmatch(r"[a-z0-9_]+", name):
                yield name


def with_screens(title, listed):
    for category, after, screens in SCREENS:
        if category == title:
            screens = screens.split()
            listed = [name for name in listed if name not in screens]
            at = listed.index(after) + 1 if after in listed else len(listed)
            listed = listed[:at] + screens + listed[at:]
    return listed


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    where = {}
    for index, (_, words) in enumerate(CATEGORIES):
        for word in words.split():
            where.setdefault(word, index)
    kept = [[] for _ in CATEGORIES]
    seen = {}
    names = set(names_of(sys.argv[1])) | set(names_of(sys.argv[2]))
    film_set = [PREFIX + name for name in FILM_SET if PREFIX + name in names]
    for name in sorted(names):
        words = name[len(PREFIX):].split("_")
        if words[0] not in where or LEFT_OUT.intersection(words):
            continue
        key = family(name)
        seen[key] = seen.get(key, 0) + 1
        if seen[key] <= MOST_OF_A_FAMILY:
            kept[where[words[0]]].append(name)
    out = sys.argv[3] if len(sys.argv) > 3 else "data/props.txt"
    with open(out, "w", encoding="utf-8", newline="\n") as lines:
        lines.write("# The objects of the game the Props picker offers, one a line: category|model name.\n")
        lines.write("# Made by tools/gen_props.py, read by src/core/prop_list.h; the names' source is in THIRD_PARTY_NOTICES.md.\n")
        lists = [("Film set", film_set)] + [(title, listed) for (title, _), listed in zip(CATEGORIES, kept)]
        lists = [(title, with_screens(title, listed)) for title, listed in lists]
        for title, listed in lists:
            for name in listed:
                lines.write(f"{title}|{name}\n")
    print(", ".join(f"{title} {len(listed)}" for title, listed in lists), "total", sum(len(l) for _, l in lists))


main()
