#pragma once

// The weathers the World page offers: the game's main list of weather types (33 of the 168 in its
// weather.xml; the rest are seasonal copies of these, older types the game maps onto these, and
// ones made for single missions). The names are the game's own, the ones SET_WEATHER_TYPE hashes
// (Joaat, core/model_key.h); the list and what each is were worked out by Kerosene
// (github.com/ACDevkit/Kerosene, MIT: research/weather).

#include <string_view>

namespace gta6d {

struct WeatherKind {
  const char* id;      // the game's name for it
  const char* label;   // what the page calls it
};

inline constexpr WeatherKind kWeatherKinds[] = {
    {"am_highpressure", "High pressure"},
    {"am_highpressure_cool", "High pressure, cool"},
    {"am_clear", "Clear"},
    {"am_clear_cool", "Clear, cool"},
    {"am_sunny", "Sunny"},
    {"am_scattered_clouds", "Scattered clouds"},
    {"am_clouds", "Cloudy"},
    {"am_mixed", "Mixed clouds"},
    {"am_mixed_heavy", "Heavy clouds"},
    {"am_overcast_light", "Light overcast"},
    {"am_overcast_bright", "Bright overcast"},
    {"am_overcast", "Overcast"},
    {"am_haze", "Haze"},
    {"am_haze_cool", "Haze, cool"},
    {"am_veryhaze", "Heavy haze"},
    {"am_misty", "Misty"},
    {"am_patchymist", "Patchy mist"},
    {"am_fog", "Fog"},
    {"am_veryfoggy", "Thick fog"},
    {"am_seafog", "Sea fog"},
    {"am_drizzle", "Drizzle"},
    {"am_shower", "Showers"},
    {"am_heavyshowera", "Heavy showers"},
    {"am_heavyshowerb", "Heavy showers 2"},
    {"am_rain", "Rain"},
    {"am_heavyrain", "Heavy rain"},
    {"am_convection", "Storm clouds building"},
    {"am_thunder", "Thunder"},
    {"am_thunder_lightning", "Thunder and lightning"},
    {"am_thunder_storm", "Thunderstorm"},
    {"am_tropical_storm", "Tropical storm"},
    {"am_hurricane", "Hurricane"},
    {"sandstorm", "Sandstorm"},
};
inline constexpr int kWeatherKindCount = static_cast<int>(sizeof(kWeatherKinds) / sizeof(kWeatherKinds[0]));

// A weather as a film keeps it (core/film.h FilmWorld): its id, or this for the game's own, as it changes.
inline constexpr std::string_view kOwnWeather = "own";
// Its place in the list; -1 for one that is not in it.
constexpr int WeatherKindOf(std::string_view id) {
  for (int i = 0; i < kWeatherKindCount; ++i) {
    if (id == kWeatherKinds[i].id) return i;
  }
  return -1;
}

}  // namespace gta6d
