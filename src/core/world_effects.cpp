#include "core/world_effects.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace gta6d {
namespace {

bool Finite3(const float v[3]) {
  return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]) &&
         std::fabs(v[0]) < 1e6f && std::fabs(v[1]) < 1e6f && std::fabs(v[2]) < 1e6f;
}

void Sanitize(WorldEffect* e) {
  e->frame = std::max(0, e->frame);
  e->duration = std::clamp(e->duration, 0, kMaxEffectDurationFrames);
  e->scale = std::isfinite(e->scale) ? std::clamp(e->scale, kLeastEffectScale, kMostEffectScale) : 1.0f;
  e->intensity = std::isfinite(e->intensity) ? std::clamp(e->intensity, kLeastEffectIntensity, kMostEffectIntensity) : 1.0f;
  e->shake = std::isfinite(e->shake) ? std::clamp(e->shake, 0.0f, 2.0f) : 0.5f;
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(e->rotation[i])) e->rotation[i] = 0.0f;
  }
  if (static_cast<int>(e->attach_bone) < 0 || static_cast<int>(e->attach_bone) >= kEffectAttachBoneCount) {
    e->attach_bone = EffectAttachBone::Root;
  }
  if (e->attach_item < 0) e->attach_item = 0;
}

}  // namespace

const std::vector<EffectPreset>& EffectCatalog() {
  static const std::vector<EffectPreset> catalog = {
      // =========================================================================
      // 1. FIREWORKS & PYROTECHNICS (16 presets — verified GTA VI 1.0.2.1!)
      // =========================================================================
      {"firework_burst_boom", "Firework burst + boom", "Instant · Burst + native firework audio",
       EffectCategory::Fireworks, EffectKind::PtfxOnce, "core", "exp_grd_firework", 21, 0, 1.35f,
       {255, 210, 75}, false, "", true, true, true},
      {"firework_barrage", "Multi-color firework barrage", "Instant · Staggered colorful sky bursts + boom",
       EffectCategory::Fireworks, EffectKind::PtfxOnce, "core", "sp_exp_grd_firework_burst", 21, 300, 1.45f,
       {255, 95, 165}, false, "", true, true, true},
      {"firework_show_launch", "Firework launch show", "Streamed · Full shell launches + aerial bursts",
       EffectCategory::Fireworks, EffectKind::PtfxLooped, "scr_csc_psp", "scr_csc_psp_launch_firework", 21, 360, 1.25f,
       {255, 215, 90}, false, "", false, true, true},
      {"firework_sky_burst", "Sky firework starburst", "Streamed · Cinematic aerial starburst + flash",
       EffectCategory::Fireworks, EffectKind::PtfxOnce, "anm_fire", "anm_fire_firework_burst", 21, 240, 1.4f,
       {120, 215, 255}, false, "lightintensity", false, true, true},
      {"firework_loop_shells", "Looping firework shells", "Streamed · Continuous launching sky shells",
       EffectCategory::Fireworks, EffectKind::PtfxLooped, "scr_placeholder", "scr_placeholder_firework", 21, 300, 1.2f,
       {255, 175, 70}, false, "", false, true, true},
      {"firework_star_points", "Sparkling sky stars", "Streamed · Lingering glittering star field",
       EffectCategory::Fireworks, EffectKind::PtfxLooped, "scr_placeholder", "scr_placeholder_firework_points", -1, 240, 1.2f,
       {255, 235, 150}, false, "", false, false, false},
      {"firework_trail_launch", "Ascending shell trail", "Instant · Bright rising firework mortar trail",
       EffectCategory::Fireworks, EffectKind::PtfxOnce, "core", "sp_exp_grd_firework_trail", -1, 0, 1.2f,
       {255, 220, 110}, false, "", true, false, false},
      {"firework_fountain_pyro", "Pyro fountain jets", "Streamed · Tall stage/ramp spark fountains",
       EffectCategory::Fireworks, EffectKind::PtfxLooped, "anm_csc_psp", "anm_csc_psp_launch_ramp_pyro", -1, 300, 1.15f,
       {255, 200, 90}, false, "pyroHeight", false, false, false},
      {"firework_stage_pyro", "Stage flame pyro", "Streamed · Concert DJ flame pillar jet",
       EffectCategory::Fireworks, EffectKind::PtfxLooped, "anm_fire", "anm_fire_dj_pyro", -1, 240, 1.15f,
       {255, 145, 50}, false, "light_intensity", false, false, false},
      {"firework_sparkler", "Handheld sparkler", "Instant · Continuous bright sparkler (great on hands)",
       EffectCategory::Fireworks, EffectKind::PtfxLooped, "core", "ent_amb_fire_sparkler", -1, 300, 1.0f,
       {255, 230, 155}, false, "", true, false, false},
      {"firework_flare", "Signal flare", "Instant · Burning flare flame & smoke (attachable)",
       EffectCategory::Fireworks, EffectKind::PtfxLooped, "core", "ent_amb_fire_flare", -1, 360, 1.0f,
       {255, 70, 70}, false, "effectspeed", true, false, false},
      {"firework_confetti_cannon", "Confetti cannon", "Streamed · Nightclub directional confetti blast",
       EffectCategory::Fireworks, EffectKind::PtfxLooped, "anm_story0_club_lp", "anm_confetti_cannon_dir", -1, 240, 1.2f,
       {255, 255, 255}, false, "", false, false, false},
      {"firework_confetti_cash", "Confetti & cash shower", "Streamed · Festive confetti + flying bills",
       EffectCategory::Fireworks, EffectKind::PtfxLooped, "anm_ig_media", "anm_igm_confetti", -1, 300, 1.2f,
       {255, 255, 255}, false, "confetti", false, false, false},
      {"firework_champagne", "Champagne spray", "Streamed · Pressurized celebration champagne stream",
       EffectCategory::Fireworks, EffectKind::PtfxLooped, "anm_liquid", "anm_liquid_spray_bottle_champagne", -1, 180, 1.0f,
       {255, 245, 210}, false, "pressure", false, false, false},
      {"firework_balloon_pop", "Party balloon pop", "Streamed · Exploding powder celebration balloon",
       EffectCategory::Fireworks, EffectKind::PtfxOnce, "scr_csc_msi_gr", "scr_csc_msi_gr_exp_balloon", -1, 0, 1.25f,
       {255, 110, 210}, false, "", false, false, false},
      {"firework_balloons", "Floating party balloons", "Instant · Rising colorful celebration balloons",
       EffectCategory::Fireworks, EffectKind::PtfxLooped, "core", "ent_amb_balloon_fly", -1, 360, 1.0f,
       {255, 255, 255}, false, "wind", true, false, false},

      // =========================================================================
      // 2. SMOKE, FOG & STEAM (12 presets)
      // =========================================================================
      {"smoke_plume", "Rising smoke plume", "Instant · Tall rising fire smoke column",
       EffectCategory::Smoke, EffectKind::PtfxLooped, "core", "ent_amb_fire_smoke_plume", -1, 360, 1.0f,
       {215, 215, 215}, false, "outwardSpeed", true, false, false},
      {"smoke_grenade", "Colored smoke grenade", "Instant · Thick tintable tactical smoke cloud",
       EffectCategory::Smoke, EffectKind::PtfxLooped, "core", "exp_grd_smoke_grenade", -1, 360, 1.0f,
       {220, 75, 255}, true, "effectspeed", true, false, false},
      {"smoke_thick_region", "Thick battle smoke", "Instant · Wide billowing battlefield smoke",
       EffectCategory::Smoke, EffectKind::PtfxLooped, "core", "region_smoke_thick", -1, 360, 1.0f,
       {200, 200, 200}, false, "wind", true, false, false},
      {"smoke_whispy", "Wispy atmosphere smoke", "Instant · Soft drifting cinematic haze",
       EffectCategory::Smoke, EffectKind::PtfxLooped, "core", "region_smoke_whispy", -1, 360, 1.0f,
       {225, 230, 240}, false, "wind", true, false, false},
      {"smoke_factory", "Heavy industrial stack", "Instant · Large dark chimney smoke column",
       EffectCategory::Smoke, EffectKind::PtfxLooped, "core", "ent_amb_smoke_factory_stack_thick_lrg", -1, 360, 1.0f,
       {140, 140, 145}, false, "wind", true, false, false},
      {"fog_ambient", "Rolling ground fog", "Instant · Atmospheric low-lying mist bank",
       EffectCategory::Smoke, EffectKind::PtfxLooped, "core", "env_fog", -1, 480, 1.25f,
       {215, 225, 235}, false, "fog", true, false, false},
      {"fog_freezer", "Cold freezer mist", "Instant · Heavy sinking dry-ice / cold mist",
       EffectCategory::Smoke, EffectKind::PtfxLooped, "core", "ent_amb_mist_freezer", -1, 360, 1.2f,
       {210, 235, 255}, false, "density", true, false, false},
      {"fog_machine", "Club fog machine", "Streamed · Directional nightclub haze jet",
       EffectCategory::Smoke, EffectKind::PtfxLooped, "anm_fog", "anm_fog_machine_dir", -1, 360, 1.15f,
       {220, 230, 255}, false, "", false, false, false},
      {"fog_volume", "Volumetric fog bank", "Streamed · Soft volumetric scene fog pocket",
       EffectCategory::Smoke, EffectKind::PtfxLooped, "anm_fire", "anm_fog_volume", -1, 360, 1.2f,
       {225, 230, 240}, false, "density", false, false, false},
      {"steam_jet", "Pressurized steam jet", "Instant · High-pressure industrial steam blast",
       EffectCategory::Smoke, EffectKind::PtfxLooped, "core", "ent_amb_steam_jet", -1, 300, 1.0f,
       {245, 248, 255}, false, "pressure", true, false, false},
      {"steam_vent", "Large street steam vent", "Instant · Rising street grate steam column",
       EffectCategory::Smoke, EffectKind::PtfxLooped, "core", "ent_amb_steam_vent_round_lrg", -1, 360, 1.0f,
       {240, 245, 255}, false, "speed", true, false, false},
      {"smoke_coal_roll", "Diesel coal roll", "Instant · Heavy black exhaust plume (attach to exhaust)",
       EffectCategory::Smoke, EffectKind::PtfxLooped, "core", "veh_exhaust_coal_roll", -1, 240, 1.1f,
       {60, 60, 65}, false, "throttle", true, false, false},

      // =========================================================================
      // 3. FIRE, FLAMES & BURNING (12 presets)
      // =========================================================================
      {"fire_bonfire", "Roaring bonfire", "Instant · Large crackling open bonfire",
       EffectCategory::Fire, EffectKind::PtfxLooped, "core", "ent_amb_fire_bonfire", -1, 360, 1.0f,
       {255, 145, 45}, false, "rage", true, false, false},
      {"fire_campfire", "Campfire flames", "Instant · Medium cozy campfire blaze",
       EffectCategory::Fire, EffectKind::PtfxLooped, "core", "ent_amb_fire_campfire", -1, 360, 1.0f,
       {255, 155, 55}, false, "", true, false, false},
      {"fire_barrel", "Burning oil barrel", "Instant · Street barrel fire & heat smoke",
       EffectCategory::Fire, EffectKind::PtfxLooped, "core", "ent_amb_fire_barrel", -1, 360, 1.0f,
       {255, 130, 40}, false, "burnrate", true, false, false},
      {"fire_tiki", "Tiki torch flame", "Instant · Compact flickering torch flame",
       EffectCategory::Fire, EffectKind::PtfxLooped, "core", "ent_amb_fire_tiki_torch", -1, 360, 1.0f,
       {255, 170, 65}, false, "size", true, false, false},
      {"fire_refinery", "Giant flare stack flame", "Instant · Massive industrial flame column",
       EffectCategory::Fire, EffectKind::PtfxLooped, "core", "ent_amb_fire_refinery_flare", -1, 360, 1.0f,
       {255, 130, 35}, false, "size", true, false, false},
      {"fire_blowtorch", "Blowtorch jet", "Instant · Focused blue-orange cutting torch",
       EffectCategory::Fire, EffectKind::PtfxLooped, "core", "ent_anm_fire_blow_torch", -1, 240, 1.0f,
       {255, 165, 80}, false, "size", true, false, false},
      {"fire_flame_jet", "Directed flamethrower jet", "Instant · Pressurized shooting flame stream",
       EffectCategory::Fire, EffectKind::PtfxLooped, "core", "exp_sht_flame", -1, 240, 1.0f,
       {255, 120, 30}, false, "radius", true, false, false},
      {"fire_petrol_pool", "Burning petrol pool", "Instant · Ground fuel fire puddle",
       EffectCategory::Fire, EffectKind::PtfxLooped, "core", "fire_petrol_pool", -1, 360, 1.0f,
       {255, 135, 35}, false, "strength", true, false, false},
      {"fire_wreck", "Burning vehicle wreck", "Instant · Heavy car wreck fire (attach to vehicle)",
       EffectCategory::Fire, EffectKind::PtfxLooped, "core", "ent_amb_kit_amo_veh_wreck_fire", -1, 360, 1.0f,
       {255, 125, 35}, false, "strength", true, false, false},
      {"fire_stunt_ring", "Blazing stunt fire ring", "Streamed · Ring of fire for vehicle stunts",
       EffectCategory::Fire, EffectKind::PtfxLooped, "scr_story0_csc_psp", "scr_story0_csc_psp_fire_stunt_ring", -1, 360, 1.0f,
       {255, 135, 35}, false, "spread", false, false, false},
      {"fire_flame_cannon", "Stage flame cannon", "Streamed · Sudden vertical fire cannon burst",
       EffectCategory::Fire, EffectKind::PtfxOnce, "anm_story0_bil_pent", "anm_story0_bil_pent_flame_cannon", -1, 0, 1.25f,
       {255, 140, 40}, false, "", false, false, false},
      {"fire_script_real", "Real spreading fire", "Native · Real engine fire (cleans up on rewind)",
       EffectCategory::Fire, EffectKind::ScriptFire, "core", "", -1, 360, 1.0f,
       {255, 120, 30}, false, "", true, true, false},

      // =========================================================================
      // 4. ELECTRICAL SPARKS, WELDING & EMBERS (10 presets)
      // =========================================================================
      {"sparks_welding", "Welding spark shower", "Instant · Bright industrial welding arc sparks",
       EffectCategory::Sparks, EffectKind::PtfxLooped, "core", "ent_anm_tool_welding_sparks", -1, 240, 1.0f,
       {255, 220, 140}, false, "", true, false, false},
      {"sparks_grinder", "Angle grinder sparks", "Instant · Directional high-speed grinder shower",
       EffectCategory::Sparks, EffectKind::PtfxLooped, "core", "ent_anm_tool_angle_grinder_sparks", -1, 240, 1.0f,
       {255, 200, 110}, false, "grinder", true, false, false},
      {"sparks_electric", "Electrical arc sparks", "Instant · Faulty transformer / wire spark loop",
       EffectCategory::Sparks, EffectKind::PtfxLooped, "core", "ent_amb_electric_sparks", -1, 240, 1.0f,
       {160, 220, 255}, false, "overthetopsparks", true, false, false},
      {"sparks_electric_lrg", "Heavy power-box sparks", "Instant · Large substation electrical blowout",
       EffectCategory::Sparks, EffectKind::PtfxLooped, "core", "ent_amb_electric_sparks_lrg", -1, 240, 1.15f,
       {150, 215, 255}, false, "overthetopsparks", true, false, false},
      {"sparks_crackle", "Live wire crackle", "Instant · High-voltage crackling arc discharges",
       EffectCategory::Sparks, EffectKind::PtfxLooped, "core", "ent_amb_electric_crackle", -1, 240, 1.0f,
       {140, 210, 255}, false, "", true, false, false},
      {"sparks_scrape", "Metal scrape sparks", "Instant · Vehicle chassis / rim grinding sparks",
       EffectCategory::Sparks, EffectKind::PtfxLooped, "core", "ent_amb_scrape_sparks_loop", -1, 240, 1.0f,
       {255, 210, 120}, false, "velocity", true, false, false},
      {"sparks_ev_battery", "EV battery thermal sparks", "Instant · Electric vehicle battery runaway arcs",
       EffectCategory::Sparks, EffectKind::PtfxLooped, "core", "veh_engine_sparks_battery_ev", -1, 300, 1.0f,
       {165, 225, 255}, false, "", true, false, false},
      {"embers_rising", "Rising fire embers", "Instant · Glowing drifting upward fire embers",
       EffectCategory::Sparks, EffectKind::PtfxLooped, "core", "ent_amb_fire_embers", -1, 360, 1.1f,
       {255, 160, 60}, false, "size", true, false, false},
      {"embers_falling", "Drifting ash & embers", "Instant · Atmospheric falling burning ash",
       EffectCategory::Sparks, EffectKind::PtfxLooped, "core", "ent_amb_fire_falling_embers", -1, 360, 1.1f,
       {255, 145, 55}, false, "count", true, false, false},
      {"sparks_lightning_arc", "Tesla lightning arc", "Streamed · Sustained sci-fi / substation arc",
       EffectCategory::Sparks, EffectKind::PtfxLooped, "anm_puzz_substn", "anm_puzz_substn_lightning_arc", -1, 240, 1.1f,
       {140, 200, 255}, false, "size", false, false, false},

      // =========================================================================
      // 5. VEHICLE EXPLOSIONS, FLASHBANGS & BREACHES (11 presets)
      // =========================================================================
      {"exp_flashbang_vfx", "Flashbang pop (safe VFX)", "Instant · Non-destructive bright flashbang burst",
       EffectCategory::Explosions, EffectKind::PtfxOnce, "core", "exp_grd_flashbang", -1, 0, 1.1f,
       {255, 255, 245}, false, "", true, false, false},
      {"exp_flashbang_blast", "Flashbang blast (native)", "Native · Tag 53 flashbang with sound & shock",
       EffectCategory::Explosions, EffectKind::Explosion, "core", "", 53, 0, 1.0f,
       {255, 255, 245}, false, "", true, true, false},
      {"exp_car_vfx", "Car fireball (safe VFX)", "Instant · Non-destructive vehicle fireball (no wreck)",
       EffectCategory::Explosions, EffectKind::PtfxOnce, "core", "exp_grd_veh_car", -1, 0, 1.0f,
       {255, 150, 50}, false, "", true, false, false},
      {"exp_car_ev_vfx", "EV battery blast (safe VFX)", "Instant · Non-destructive electric car arc blast",
       EffectCategory::Explosions, EffectKind::PtfxOnce, "core", "exp_grd_veh_car_ev", -1, 0, 1.0f,
       {150, 225, 255}, false, "", true, false, false},
      {"exp_breach_vfx", "Breach charge (safe VFX)", "Instant · Tactical door/wall breach blast",
       EffectCategory::Explosions, EffectKind::PtfxOnce, "core", "exp_grd_breach", -1, 0, 1.0f,
       {255, 185, 85}, false, "", true, false, false},
      {"exp_breach_cash", "Vault breach + cash", "Instant · Explosive breach spraying dollar bills",
       EffectCategory::Explosions, EffectKind::PtfxOnce, "core", "exp_grd_breach_cash", -1, 0, 1.15f,
       {145, 235, 150}, false, "", true, false, false},
      {"exp_tannerite", "Tannerite shockwave", "Instant · White concussion shockwave detonation",
       EffectCategory::Explosions, EffectKind::PtfxOnce, "core", "exp_grd_tannerite", -1, 0, 1.0f,
       {240, 240, 240}, false, "", true, false, false},
      {"exp_water_plume", "Water column blast", "Instant · Massive underwater geyser plume",
       EffectCategory::Explosions, EffectKind::PtfxOnce, "core", "exp_water", -1, 0, 1.0f,
       {210, 240, 255}, false, "", true, false, false},
      {"exp_tanker_blast", "Tanker fireball (native)", "Native · Tag 39 massive tanker explosion + audio",
       EffectCategory::Explosions, EffectKind::Explosion, "core", "", 39, 0, 1.0f,
       {255, 130, 35}, false, "", true, true, false},
      {"exp_rpg_blast", "RPG rocket blast (native)", "Native · Tag 38 RPG impact explosion + audio",
       EffectCategory::Explosions, EffectKind::Explosion, "core", "", 38, 0, 1.0f,
       {255, 145, 45}, false, "", true, true, false},
      {"exp_lightning_strike", "Lightning strike (native)", "Native · Bolt, sky flash & thunder at target",
       EffectCategory::Explosions, EffectKind::Lightning, "core", "", 33, 0, 1.0f,
       {156, 210, 255}, false, "", true, true, false},

      // =========================================================================
      // 6. WATER FOUNTAINS, JETS & SPLASHES (10 presets)
      // =========================================================================
      {"water_fountain_jet", "Tall fountain jet", "Instant · Classic vertical plaza fountain column",
       EffectCategory::Water, EffectKind::PtfxLooped, "core", "ent_amb_fountain_jet", -1, 360, 1.0f,
       {215, 242, 255}, false, "pressure", true, false, false},
      {"water_fountain_ring", "Circular fountain ring", "Instant · Perimeter ring of spraying fountain jets",
       EffectCategory::Water, EffectKind::PtfxLooped, "core", "ent_amb_fountain_ring", -1, 360, 1.0f,
       {215, 242, 255}, false, "wind", true, false, false},
      {"water_fountain_jump", "Jumping laminar arch", "Instant · Sleek arcing resort fountain stream",
       EffectCategory::Water, EffectKind::PtfxLooped, "core", "ent_amb_fountain_jumping", -1, 360, 1.0f,
       {215, 242, 255}, false, "pressure", true, false, false},
      {"water_hydrant", "Gushing fire hydrant", "Instant · Broken street hydrant water geyser",
       EffectCategory::Water, EffectKind::PtfxLooped, "core", "exp_grd_fire_hydrant", -1, 360, 1.0f,
       {220, 245, 255}, false, "radius", true, false, false},
      {"water_cannon", "Riot water cannon jet", "Instant · High-force directional water cannon",
       EffectCategory::Water, EffectKind::PtfxLooped, "core", "water_cannon_jet", -1, 300, 1.0f,
       {220, 245, 255}, false, "speed", true, false, false},
      {"water_sprinkler_lawn", "360-deg lawn sprinkler", "Instant · Rotating turf sprinkler spray",
       EffectCategory::Water, EffectKind::PtfxLooped, "core", "ent_amb_fountain_sprinkler_lawn_360", -1, 360, 1.0f,
       {220, 245, 255}, false, "range", true, false, false},
      {"water_sprinkler_fire", "Ceiling fire sprinkler", "Instant · Indoor emergency sprinkler rain",
       EffectCategory::Water, EffectKind::PtfxLooped, "core", "ent_amb_liq_wtr_sprinkler_fire_on", -1, 360, 1.0f,
       {220, 245, 255}, false, "", true, false, false},
      {"water_waterfall", "Cascading waterfall", "Instant · Heavy rushing waterfall sheet & mist",
       EffectCategory::Water, EffectKind::PtfxLooped, "core", "ent_amb_liq_wtr_waterfall_lrg", -1, 360, 1.0f,
       {215, 242, 255}, false, "speed", true, false, false},
      {"water_pressure_wash", "Pressure washer spray", "Instant · Crisp directional high-pressure mist",
       EffectCategory::Water, EffectKind::PtfxLooped, "core", "ent_anm_tool_pressure_washer", -1, 240, 1.0f,
       {230, 248, 255}, false, "effectspeed", true, false, false},
      {"water_jacuzzi", "Bubbling jacuzzi jets", "Instant · Foaming hot-tub water turbulence",
       EffectCategory::Water, EffectKind::PtfxLooped, "core", "ent_amb_water_jacuzzi", -1, 360, 1.0f,
       {210, 245, 255}, false, "pressure", true, false, false},

      // =========================================================================
      // 7. BLOWING LEAVES, FLYING CASH & PAPER (11 presets)
      // =========================================================================
      {"cash_make_it_rain", "Make it rain cash", "Instant · Continuous raining dollar bills",
       EffectCategory::LeavesCash, EffectKind::PtfxLooped, "core", "ent_anm_paper_cash_make_it_rain", -1, 300, 1.1f,
       {145, 230, 145}, false, "spawn", true, false, false},
      {"cash_rain_wide", "Wide flying cash storm", "Instant · Broad swirling banknotes in the air",
       EffectCategory::LeavesCash, EffectKind::PtfxLooped, "core", "ent_anm_paper_cash_make_it_rain_v3", -1, 300, 1.15f,
       {145, 230, 145}, false, "spread", true, false, false},
      {"cash_burst", "Cash stack burst", "Instant · Explosive shower of flying bills",
       EffectCategory::LeavesCash, EffectKind::PtfxOnce, "core", "ent_dst_cash", -1, 0, 1.25f,
       {145, 230, 145}, false, "count", true, false, false},
      {"cash_heist_flutter", "Heist burning cash swirl", "Streamed · Swirling cash + embers & ash",
       EffectCategory::LeavesCash, EffectKind::PtfxLooped, "anm_story0_bh_fin", "anm_story0_bh_fin_cash_fluttering", -1, 360, 1.15f,
       {200, 225, 160}, false, "cash_count", false, false, false},
      {"paper_office_burst", "Flying office papers", "Instant · Burst of scattering loose paper sheets",
       EffectCategory::LeavesCash, EffectKind::PtfxOnce, "core", "ent_dst_paper_office", -1, 0, 1.25f,
       {245, 245, 240}, false, "count", true, false, false},
      {"leaves_palm", "Falling palm leaves", "Instant · Tropical Vice City falling palm leaves",
       EffectCategory::LeavesCash, EffectKind::PtfxLooped, "core", "ent_amb_veg_falling_leaves_palm", -1, 360, 1.1f,
       {140, 210, 115}, false, "wind", true, false, false},
      {"leaves_oak", "Blowing autumn leaves", "Instant · Drifting deciduous oak leaves",
       EffectCategory::LeavesCash, EffectKind::PtfxLooped, "core", "ent_amb_veg_falling_leaves_oak", -1, 360, 1.1f,
       {215, 165, 95}, false, "wind", true, false, false},
      {"leaves_petals", "Drifting flower petals", "Instant · Romantic falling petals in the breeze",
       EffectCategory::LeavesCash, EffectKind::PtfxLooped, "core", "ent_amb_veg_falling_leaves_flower_petals", -1, 360, 1.1f,
       {255, 170, 200}, false, "wind", true, false, false},
      {"wind_feathers", "Floating feathers", "Instant · Drifting cinematic wind-blown feathers",
       EffectCategory::LeavesCash, EffectKind::PtfxLooped, "core", "ent_amb_wind_feathers", -1, 360, 1.1f,
       {245, 245, 245}, false, "wind", true, false, false},
      {"insects_fireflies", "Glowing fireflies", "Instant · Magical night firefly swarm",
       EffectCategory::LeavesCash, EffectKind::PtfxLooped, "core", "ent_amb_insects_fireflies", -1, 480, 1.15f,
       {215, 255, 130}, false, "count", true, false, false},
      {"insects_butterflies", "Colorful butterflies", "Instant · Fluttering tropical butterflies",
       EffectCategory::LeavesCash, EffectKind::PtfxLooped, "core", "ent_amb_insects_butterflies_v1", -1, 480, 1.1f,
       {255, 210, 120}, false, "count", true, false, false},

      // =========================================================================
      // 8. BONUS CINEMATIC FX (10 presets)
      // =========================================================================
      {"bonus_snow_machine", "Snow machine flurries", "Instant · Falling artificial snow particles",
       EffectCategory::Bonus, EffectKind::PtfxLooped, "core", "ent_amb_snowmachine", -1, 480, 1.2f,
       {240, 248, 255}, false, "effectspeed", true, false, false},
      {"bonus_dust_motes", "Sunbeam dust motes", "Instant · Floating cinematic interior dust motes",
       EffectCategory::Bonus, EffectKind::PtfxLooped, "core", "ent_amb_dust_motes", -1, 480, 1.2f,
       {255, 240, 210}, false, "count", true, false, false},
      {"bonus_glass_smash", "Shattering glass burst", "Instant · Crisp exploding glass shards",
       EffectCategory::Bonus, EffectKind::PtfxOnce, "core", "glass_smash", -1, 0, 1.25f,
       {220, 242, 255}, false, "force", true, false, false},
      {"bonus_neon_shatter", "Shattering neon tube", "Instant · Breaking neon glass + sparks",
       EffectCategory::Bonus, EffectKind::PtfxOnce, "core", "ent_dst_glass_neon", -1, 0, 1.2f,
       {255, 110, 235}, false, "speed", true, false, false},
      {"bonus_spray_paint", "Spray paint mist", "Instant · Tintable aerosol spray cloud",
       EffectCategory::Bonus, EffectKind::PtfxLooped, "core", "exp_sht_spray_paint_can", -1, 240, 1.0f,
       {255, 70, 190}, true, "effectspeed", true, false, false},
      {"bonus_bubbles", "Floating soap bubbles", "Instant · Iridescent rising bubbles",
       EffectCategory::Bonus, EffectKind::PtfxLooped, "core", "ent_amb_bath_bubbles", -1, 360, 1.15f,
       {210, 240, 255}, false, "", true, false, false},
      {"bonus_afterburner", "Jet afterburner plume", "Instant · Roaring jet exhaust (attach to plane)",
       EffectCategory::Bonus, EffectKind::PtfxLooped, "core", "veh_plane_afterburner", -1, 300, 1.0f,
       {255, 165, 70}, false, "throttle", true, false, false},
      {"bonus_focus_aura", "Focus mode golden aura", "Instant · Stylized glowing character aura",
       EffectCategory::Bonus, EffectKind::PtfxLooped, "core", "focus_mode_player", -1, 300, 1.0f,
       {255, 215, 110}, false, "effectspeed", true, false, false},
      {"bonus_portal", "Sci-fi energy portal", "Streamed · Swirling substation vortex portal",
       EffectCategory::Bonus, EffectKind::PtfxLooped, "anm_puzz_substn", "anm_puzz_substn_portal", -1, 360, 1.0f,
       {115, 185, 255}, false, "grow", false, false, false},
      {"bonus_ghost_haze", "Spectral ghost haze", "Streamed · Eerie supernatural mist aura",
       EffectCategory::Bonus, EffectKind::PtfxLooped, "anm_sec_lm", "anm_sec_lm_ghost_haze", -1, 360, 1.15f,
       {150, 255, 215}, false, "size", false, false, false},
  };
  return catalog;
}

const EffectPreset* FindEffectPreset(std::string_view id) {
  for (const EffectPreset& preset : EffectCatalog()) {
    if (id == preset.id) return &preset;
  }
  return nullptr;
}

const char* EffectCategoryName(EffectCategory category) {
  switch (category) {
    case EffectCategory::Fireworks: return "Fireworks & Pyro";
    case EffectCategory::Smoke: return "Smoke, Fog & Steam";
    case EffectCategory::Fire: return "Fire & Flames";
    case EffectCategory::Sparks: return "Sparks & Embers";
    case EffectCategory::Explosions: return "Explosions & Flash";
    case EffectCategory::Water: return "Water & Splashes";
    case EffectCategory::LeavesCash: return "Leaves, Cash & Paper";
    case EffectCategory::Bonus: return "Bonus Cinematic FX";
    default: return "Effects";
  }
}

const char* EffectAttachBoneName(EffectAttachBone bone, bool vehicle) {
  switch (bone) {
    case EffectAttachBone::Root: return vehicle ? "Center / Chassis" : "Root / Feet";
    case EffectAttachBone::Head: return vehicle ? "Roof" : "Head";
    case EffectAttachBone::ChestOrRoof: return vehicle ? "Cabin / Roof" : "Chest";
    case EffectAttachBone::LeftHandOrFront: return vehicle ? "Hood / Front" : "Left Hand";
    case EffectAttachBone::RightHandOrExhaust: return vehicle ? "Exhaust / Rear" : "Right Hand";
    default: return "Root";
  }
}

uint32_t EffectCategoryColor(EffectCategory category) {
  switch (category) {
    case EffectCategory::Fireworks: return 0xFF5CA8u;   // festive neon magenta-gold
    case EffectCategory::Smoke: return 0x9FB0C2u;       // slate mist
    case EffectCategory::Fire: return 0xFF6B35u;        // blazing orange
    case EffectCategory::Sparks: return 0xFFD24Cu;      // electric gold
    case EffectCategory::Explosions: return 0xF28C28u;  // blast amber
    case EffectCategory::Water: return 0x4EC5FFu;       // aqua blue
    case EffectCategory::LeavesCash: return 0x62D98Au;  // cash/leaf green
    case EffectCategory::Bonus: return 0xB882FFu;       // cinematic violet
    default: return 0xF28C28u;
  }
}

WorldEffect MakeWorldEffect(std::string_view preset_id, int frame, const float at[3], int fps) {
  const EffectPreset* p = FindEffectPreset(preset_id);
  if (!p) p = &EffectCatalog().front();
  WorldEffect e;
  e.frame = std::max(0, frame);
  e.duration = p->default_duration > 0 ? std::max(1, static_cast<int>(std::lround(static_cast<double>(p->default_duration) * std::max(1, fps) / 60.0))) : 0;
  e.preset = p->id;
  if (at) {
    e.at[0] = at[0];
    e.at[1] = at[1];
    e.at[2] = at[2];
  }
  e.scale = p->default_scale;
  e.color[0] = p->default_color[0];
  e.color[1] = p->default_color[1];
  e.color[2] = p->default_color[2];
  e.tint = p->default_tint;
  e.intensity = 1.0f;
  e.audible = true;
  e.shake = p->kind == EffectKind::Explosion ? 0.65f : 0.0f;
  Sanitize(&e);
  return e;
}

int NextEffectId(const std::vector<WorldEffect>& effects) {
  int max_id = 0;
  for (const WorldEffect& e : effects) {
    if (e.id > max_id) max_id = e.id;
  }
  return max_id + 1;
}

void SortEffects(std::vector<WorldEffect>* effects) {
  if (!effects) return;
  std::stable_sort(effects->begin(), effects->end(), [](const WorldEffect& a, const WorldEffect& b) {
    if (a.frame != b.frame) return a.frame < b.frame;
    return a.id < b.id;
  });
}

int PlaceEffect(std::vector<WorldEffect>* effects, WorldEffect one, int replace_index) {
  if (!effects || !Finite3(one.at) || one.preset.empty()) return -1;
  const bool replaces = replace_index >= 0 && replace_index < static_cast<int>(effects->size());
  if (!replaces && static_cast<int>(effects->size()) >= kMostWorldEffects) return -1;
  Sanitize(&one);
  if (replaces) {
    if (one.id <= 0) one.id = (*effects)[static_cast<size_t>(replace_index)].id;
    (*effects)[static_cast<size_t>(replace_index)] = std::move(one);
  } else {
    if (one.id <= 0) one.id = NextEffectId(*effects);
    effects->push_back(std::move(one));
  }
  const int target_id = replaces ? (*effects)[static_cast<size_t>(replace_index)].id : effects->back().id;
  SortEffects(effects);
  for (size_t i = 0; i < effects->size(); ++i) {
    if ((*effects)[i].id == target_id) return static_cast<int>(i);
  }
  return -1;
}

int MoveEffect(std::vector<WorldEffect>* effects, int effect_id, int new_frame) {
  if (!effects || effect_id <= 0) return -1;
  for (WorldEffect& e : *effects) {
    if (e.id == effect_id) {
      e.frame = std::max(0, new_frame);
      SortEffects(effects);
      for (size_t i = 0; i < effects->size(); ++i) {
        if ((*effects)[i].id == effect_id) return static_cast<int>(i);
      }
      return -1;
    }
  }
  return -1;
}

bool ResizeEffect(std::vector<WorldEffect>* effects, int effect_id, int new_duration) {
  if (!effects || effect_id <= 0) return false;
  for (WorldEffect& e : *effects) {
    if (e.id == effect_id) {
      e.duration = std::clamp(new_duration, 0, kMaxEffectDurationFrames);
      return true;
    }
  }
  return false;
}

bool RemoveEffect(std::vector<WorldEffect>* effects, int effect_id) {
  if (!effects || effect_id <= 0) return false;
  const size_t before = effects->size();
  effects->erase(std::remove_if(effects->begin(), effects->end(), [effect_id](const WorldEffect& e) { return e.id == effect_id; }),
                 effects->end());
  return effects->size() != before;
}

void TrimEffects(std::vector<WorldEffect>* effects, int first, int end) {
  if (!effects) return;
  std::vector<WorldEffect> kept;
  for (WorldEffect e : *effects) {
    if (e.duration <= 0) {
      if (e.frame < first || e.frame >= end) continue;
      e.frame -= first;
      kept.push_back(std::move(e));
    } else {
      const int e_end = e.frame + e.duration;
      const int cut_start = std::max(e.frame, first);
      const int cut_end = std::min(e_end, end);
      if (cut_end <= cut_start) continue;
      e.frame = cut_start - first;
      e.duration = cut_end - cut_start;
      kept.push_back(std::move(e));
    }
  }
  *effects = std::move(kept);
  SortEffects(effects);
}

std::vector<size_t> ActiveEffectsAt(const std::vector<WorldEffect>& effects, double frame) {
  std::vector<size_t> out;
  for (size_t i = 0; i < effects.size(); ++i) {
    const WorldEffect& e = effects[i];
    if (e.duration <= 0) continue;
    if (frame >= static_cast<double>(e.frame) && frame <= static_cast<double>(e.frame + e.duration)) {
      out.push_back(i);
    }
  }
  return out;
}

bool EffectBurstTriggered(const WorldEffect& effect, double before, double now, int fps, int* burst_index) {
  if (now < before || now - before > std::max(30.0, static_cast<double>(fps))) return false;
  if (effect.duration <= 0) {
    const double f = static_cast<double>(effect.frame);
    const bool hit = (before <= 0.0 && effect.frame == 0 && now >= 0.0) || (f > before && f <= now);
    if (hit && burst_index) *burst_index = 0;
    return hit;
  }
  // Multi-burst one-shot effect over [frame, frame + duration] (e.g., staggered firework barrage).
  // Higher intensity packs bursts closer together (0.35s..1.4s spacing).
  const double rate = static_cast<double>(std::max(1, fps));
  const double base_sec = 0.72 / std::clamp(static_cast<double>(effect.intensity), 0.35, 2.0);
  const double interval = std::max(6.0, base_sec * rate);
  const double start = static_cast<double>(effect.frame);
  const double stop = static_cast<double>(effect.frame + effect.duration);
  if (now < start || before > stop) return false;
  const int idx_now = static_cast<int>(std::floor((std::min(now, stop) - start) / interval));
  const int idx_before = before < start ? -1 : static_cast<int>(std::floor((before - start) / interval));
  if (idx_now > idx_before && idx_now >= 0) {
    if (burst_index) *burst_index = idx_now;
    return true;
  }
  return false;
}

void FireworkCycleColor(int index, float out_rgb[3]) {
  static constexpr float kPalette[][3] = {
      {1.00f, 0.82f, 0.25f},  // Festival Gold
      {1.00f, 0.24f, 0.38f},  // Crimson Ruby
      {0.20f, 0.84f, 1.00f},  // Vice Cyan
      {0.96f, 0.30f, 0.92f},  // Neon Magenta
      {0.28f, 0.96f, 0.56f},  // Emerald Spark
      {1.00f, 0.52f, 0.16f},  // Tangerine Burst
      {0.70f, 0.50f, 1.00f},  // Electric Violet
      {1.00f, 0.96f, 0.82f},  // Silver Flash
  };
  const size_t n = sizeof(kPalette) / sizeof(kPalette[0]);
  const size_t i = static_cast<size_t>((index % static_cast<int>(n) + static_cast<int>(n)) % static_cast<int>(n));
  out_rgb[0] = kPalette[i][0];
  out_rgb[1] = kPalette[i][1];
  out_rgb[2] = kPalette[i][2];
}

}  // namespace gta6d
