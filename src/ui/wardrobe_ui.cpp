// The store: a window of its own where a C Actor
// (Item::custom) is dressed piece by piece from everything the game's people can wear (core/wardrobe_data.h) and its
// person is chosen. Its left column chooses what the list shows: the person (a model of the game and one of its
// looks), what it wears now, the clothes by category as the game's shops sort them, hair and body, and the gear of the
// game's people by theme. The search narrows all of them at once, and the counts beside the rows say where what is
// searched for is. A garment chosen shows its colours as chips under the list; a chip clicked puts that piece on at
// once, one undo step, and the window stays open, so the person clicks through as in the game's shops. The film's
// list is the truth (Item::dress and Item::undress, core/dress.h): the host puts it on the actor's person whenever that
// is made and tells what it wears now (Host::WardrobeOf), which the window shows; the window never asks the game.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

#include "core/dress.h"
#include "core/wardrobe_data.h"
#include "imgui_internal.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

// A row with a button over it (a worn piece's remove button): the row takes no press while the pointer was on that
// button in the frame before, as anim_browser.cpp's rows do.
constexpr ImGuiButtonFlags kOverlapped =
    static_cast<int>(ImGuiButtonFlags_MouseButtonLeft) | static_cast<int>(ImGuiButtonFlags_AllowItemOverlap);

// The heads of the Person view's two parts, among its rows.
constexpr int kSuggestedRow = -1;
constexpr int kEveryoneRow = -2;

// How often the Person view asks the host for its people again (a mod's people can come and go).
constexpr double kPeopleSeconds = 3.0;

const char* const kDot = " \xC2\xB7 ";

// The footer's buttons: the framings, and the trip to the store and back.
constexpr DressView kFramings[] = {DressView::Body, DressView::Head, DressView::Top, DressView::Legs, DressView::Feet};
const char* const kGoLabel = "Go to the store";
const char* const kBackLabel = "Back to the set";
const char* const kOnTheWay = "On the way\xE2\x80\xA6";

// Plain people of the game who can be dressed whole, with a body under their clothes (Kerosene's wardrobe notes:
// both base layers), offered first on the Person view in this order; only those the host offers. Lucia and Jason last.
const char* const kSuggestedPeople[] = {
    "a_m_y_aa_hiphop_casual_mixed_mid_00",
    "a_m_y_aa_hipsterarty_casual_mixed_mid_00",
    "a_m_y_aa_genpopcuban_casual_mixed_mid_00",
    "a_m_y_aa_skatewear_casual_mixed_mid_00",
    "a_m_x_aa_genpopbasic_mixed_mixed_low_00",
    "a_m_x_aa_genpop_casual_mixed_mid_00",
    "a_m_x_aa_localdaywear_casual_mixed_mid_00",
    "a_m_m_aa_corporate_formal_mixed_high_00",
    "a_m_o_aa_genpopretireecasual_mixed_mixed_mid_00",
    "a_f_y_aa_hiphop_casual_mixed_mid_00",
    "a_f_y_aa_hipsterarty_casual_mixed_mid_00",
    "a_f_y_aa_genpop_casual_mixed_mid_00",
    "a_f_y_aa_streetwear_casual_mixed_mid_00",
    "a_f_x_aa_genpopbasic_mixed_mixed_low_00",
    "a_f_x_aa_localdaywear_casual_mixed_mid_00",
    "a_f_x_aa_daywear_casual_mixed_mid_00",
    "a_f_m_aa_corporate_formal_mixed_high_00",
    "a_f_o_aa_genpopretireecasual_mixed_mixed_mid_00",
    "player_story000_00",
    "player_story000_01",
};

// The part of the actor the camera comes to when a category is chosen (core/dress.h DressCameraFor), by its key.
const char* const kHeadKeys[] = {"Hats & Caps", "Helmets", "Masks", "Glasses", "Headphones & Earbuds", "Hairstyles",
                                 "Hair Color", "Facial Hair", "Facial Hair & Brow Color", "Eyebrows", "Makeup",
                                 "Piercings & Earrings", "Grills"};
const char* const kTopKeys[] = {"T-Shirts & Tops", "Shirts", "Sweatshirts", "Hoodies", "Jackets & Coats", "Vests & Gilets",
                                "Bras & Bikini Tops", "Necklaces & Chains", "Body Armor", "Chest Hair"};
const char* const kLegsKeys[] = {"Pants", "Shorts", "Skirts", "Bikini Bottoms & Leggings", "Leggings"};
const char* const kFeetKeys[] = {"Shoes", "Socks"};

template <size_t N>
bool Among(const std::string& key, const char* const (&keys)[N]) {
  return std::any_of(std::begin(keys), std::end(keys), [&key](const char* one) { return key == one; });
}

DressView ViewOf(const WardrobeCategory& category) {
  if (Among(category.key, kHeadKeys)) return DressView::Head;
  if (Among(category.key, kTopKeys)) return DressView::Top;
  if (Among(category.key, kLegsKeys)) return DressView::Legs;
  if (Among(category.key, kFeetKeys)) return DressView::Feet;
  return DressView::Body;
}

// A framing's name in boxes() ("frame:head") and in the actions ("frame-head").
const char* ViewKey(DressView view) {
  switch (view) {
    case DressView::Body: return "body";
    case DressView::Head: return "head";
    case DressView::Top: return "top";
    case DressView::Legs: return "legs";
    case DressView::Feet: return "feet";
  }
  return "body";
}

std::string Lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

bool SameText(const std::string& a, const char* b) {
  size_t i = 0;
  for (; i < a.size() && b[i] != '\0'; ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
  }
  return i == a.size() && b[i] == '\0';
}

// The words of a search, lower case: each must be found.
std::vector<std::string> Words(const std::string& text) {
  std::vector<std::string> words;
  std::string word;
  for (const char c : Lower(text)) {
    if (c == ' ' || c == ',') {
      if (!word.empty()) words.push_back(word);
      word.clear();
    } else {
      word += c;
    }
  }
  if (!word.empty()) words.push_back(word);
  return words;
}

bool HoldsAll(const std::string& text, const std::vector<std::string>& words) {
  const std::string lower = Lower(text);
  return std::all_of(words.begin(), words.end(), [&lower](const std::string& word) { return lower.find(word) != std::string::npos; });
}

const Item* ActorIn(const Shot& shot, int item_id) {
  for (const Item& item : shot.items) {
    if (item.id == item_id && item.kind == ItemKind::Actor) return &item;
  }
  return nullptr;
}

PieceSource SourceOf(const WardrobeData& data, const WardrobeGarment& garment) {
  if (garment.pieces.empty()) return PieceSource::Catalog;
  return data.pieces[static_cast<size_t>(garment.pieces.front())].source;
}

// The store's choice of pieces: 0 the catalog's (what the game's shops sell), 1 the rest (the gear of the game's
// people, story outfits, shop displays), 2 both.
bool FromSource(PieceSource source, int choice) { return choice == 2 || (choice == 0) == (source == PieceSource::Catalog); }

unsigned ThemesOf(const WardrobeData& data, const WardrobeGarment& garment) {
  unsigned bits = 0;
  for (const int p : garment.pieces) bits |= data.pieces[static_cast<size_t>(p)].themes;
  return bits;
}

bool InTheme(unsigned bits, int theme) { return theme >= 0 && theme < 8 && ((bits >> static_cast<unsigned>(theme)) & 1u) != 0; }

// A chip's words: the piece's colour or style, or its place among the garment's when the game names none.
std::string StyleText(const WardrobePiece& piece, size_t index) {
  return piece.variant.empty() ? "Style " + std::to_string(index + 1) : piece.variant;
}

bool Listed(const Item& actor, uint32_t item, uint32_t pack) {
  return std::find(actor.dress.begin(), actor.dress.end(), DressPiece{item, pack}) != actor.dress.end();
}

// Whether the host read the piece on the actor's person: itself, or one of the items that hold its look.
bool WornNow(const WardrobeNow* now, const WardrobePiece& piece) {
  if (!now) return false;
  for (const WornPiece& worn : now->worn) {
    if (worn.item == piece.item && worn.pack == piece.pack) return true;
    if (worn.listed && std::find(piece.alts.begin(), piece.alts.end(), worn.item) != piece.alts.end()) return true;
  }
  return false;
}

bool GivenUp(const WardrobeNow* now, uint32_t item, uint32_t pack) {
  return now && std::find(now->given_up.begin(), now->given_up.end(), PieceKey(item, pack)) != now->given_up.end();
}

// Whether a category's clothes cover the body (tops, legs, shoes...; core/wardrobe_data.h IsCoveringCategory): on a
// person with no body under its clothes, one of its own look comes off only when another takes its place.
bool CoversBody(const WardrobeCategory& category) {
  return std::any_of(category.parts.begin(), category.parts.end(),
                     [](const std::string& part) { return IsCoveringCategory(Joaat(part)); });
}

// Why only accessories change on an actor whose person has no body under its clothes (WardrobeNow::body).
std::string BareNote(const std::string& name) {
  return name + "'s person has no body under its clothes, so only accessories change: choose a Suggested person on "
                "Person to dress " + name + " whole.";
}

// Under a garment's name: how many colours, where it comes from when not from the game's shops, and whose it is when
// the actor's body is not known.
std::string GarmentCaption(const WardrobeData& data, const WardrobeGarment& garment, Sex sex) {
  std::string caption;
  const auto add = [&caption](const std::string& part) {
    if (!part.empty()) caption += (caption.empty() ? "" : kDot) + part;
  };
  const size_t count = garment.pieces.size();
  if (count == 1) {
    add(data.pieces[static_cast<size_t>(garment.pieces.front())].variant);
  } else if (count > 1) {
    bool styles = false;
    for (const int p : garment.pieces) {
      const std::string& variant = data.pieces[static_cast<size_t>(p)].variant;
      styles = styles || variant.empty() || Lower(variant).rfind("style", 0) == 0;
    }
    add(std::to_string(count) + (styles ? " styles" : " colours"));
  }
  switch (SourceOf(data, garment)) {
    case PieceSource::NpcKit: add("NPC gear"); break;
    case PieceSource::Story: add("story outfit"); break;
    case PieceSource::KitTable: add("shop display"); break;
    case PieceSource::Catalog: break;
  }
  if (sex == Sex::Any && garment.sex == Sex::Man) add("for men");
  if (sex == Sex::Any && garment.sex == Sex::Woman) add("for women");
  if (!caption.empty()) caption[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(caption[0])));
  return caption;
}

int CategoryIndexOf(const WardrobeData& data, uint32_t item, uint32_t pack) {
  const WardrobePiece* piece = FindPiece(data, item, pack);
  if (!piece) piece = FindPiece(data, item);
  const WardrobeCategory* category = piece ? CategoryOf(data, *piece) : nullptr;
  return category ? category->index : -1;
}

bool SameWardrobeNow(const WardrobeNow* a, const WardrobeNow* b) {
  if (a == b) return true;
  if (!a || !b) return false;
  if (a->ready != b->ready || a->given_up != b->given_up || a->worn.size() != b->worn.size()) return false;
  for (size_t i = 0; i < a->worn.size(); ++i) {
    const WornPiece& x = a->worn[i];
    const WornPiece& y = b->worn[i];
    if (x.item != y.item || x.pack != y.pack || x.category != y.category || x.listed != y.listed || x.hair != y.hair ||
        x.name != y.name) {
      return false;
    }
  }
  return true;
}

}  // namespace

// What the actor wears as the host read it, the film's pieces first; then the film's pieces it does not wear yet (on
// their way, or refused by the game); then the pieces of its own look taken off (Item::undress). Cached per actor and
// film revision + wardrobe snapshot so DrawWardrobe and DrawWearingRows share one build.
const std::vector<DirectorUi::WearingRow>& DirectorUi::CachedWearingRows(const WardrobeData& data, const Item& actor,
                                                                         const WardrobeNowPtr& held, int* wearing_count) {
  const uint64_t serial = doc_->serial();
  const uint64_t rev = doc_->revision();
  const int shot_index = doc_->shot_index();
  if (!wearing_cache_.valid || wearing_cache_.doc_serial != serial || wearing_cache_.doc_rev != rev ||
      wearing_cache_.shot_index != shot_index || wearing_cache_.actor_id != actor.id || wearing_cache_.data != &data ||
      !SameWardrobeNow(wearing_cache_.now.get(), held.get())) {
    const WardrobeNow* now = held.get();
    std::vector<WearingRow>& rows = wearing_cache_.rows;
    rows.clear();
    const auto undressed = [&actor](uint32_t item) {
      return std::find(actor.undress.begin(), actor.undress.end(), item) != actor.undress.end();
    };
    if (now && now->ready) {
      for (const WornPiece& worn : now->worn) {
        if (!worn.listed && undressed(worn.item)) continue;   // on its way off: shown as taken off
        WearingRow row;
        row.item = worn.item;
        row.pack = worn.pack;
        row.name = worn.name.empty() ? ItemName(data, worn.item, worn.pack) : worn.name;
        row.category = worn.category >= 0 ? worn.category : CategoryIndexOf(data, worn.item, worn.pack);
        row.listed = worn.listed;
        row.state = worn.listed ? WearingRow::State::Worn : worn.hair ? WearingRow::State::Hair : WearingRow::State::Own;
        rows.push_back(std::move(row));
      }
    }
    for (const DressPiece& piece : actor.dress) {
      const WardrobePiece* known = FindPiece(data, piece);
      const bool shown = std::any_of(rows.begin(), rows.end(), [&piece, known](const WearingRow& other) {
        return other.listed && (other.item == piece.item ||
                                (known && std::find(known->alts.begin(), known->alts.end(), other.item) != known->alts.end()));
      });
      if (shown) continue;
      WearingRow row;
      row.item = piece.item;
      row.pack = piece.pack;
      row.name = ItemName(data, piece.item, piece.pack);
      row.category = CategoryIndexOf(data, piece.item, piece.pack);
      row.listed = true;
      row.state = GivenUp(now, piece.item, piece.pack) ? WearingRow::State::Refused : WearingRow::State::Coming;
      rows.push_back(std::move(row));
    }
    for (const uint32_t item : actor.undress) {
      WearingRow row;
      row.item = item;
      row.name = ItemName(data, item);
      row.category = CategoryIndexOf(data, item, 0);
      row.state = WearingRow::State::TakenOff;
      rows.push_back(std::move(row));
    }
    int count = 0;
    for (const WearingRow& row : rows) count += row.state == WearingRow::State::TakenOff ? 0 : 1;
    wearing_cache_.doc_serial = serial;
    wearing_cache_.doc_rev = rev;
    wearing_cache_.shot_index = shot_index;
    wearing_cache_.actor_id = actor.id;
    wearing_cache_.data = &data;
    wearing_cache_.now = held;
    wearing_cache_.wearing_count = count;
    wearing_cache_.valid = true;
  }
  if (wearing_count) *wearing_count = wearing_cache_.wearing_count;
  return wearing_cache_.rows;
}

// --- opening, closing, and what it shows -----------------------------------------------------------------------

std::string DirectorUi::FreeCustomActorName(const Shot& shot) {
  for (int n = 1;; ++n) {
    const std::string name = "C Actor " + std::to_string(n);
    const bool used = std::any_of(shot.items.begin(), shot.items.end(),
                                  [&name](const Item& item) { return item.kind == ItemKind::Actor && item.name == name; });
    if (!used) return name;
  }
}

Sex DirectorUi::SexOfModel(const std::string& kit) {
  std::string model = Lower(kit);
  const size_t slash = model.find_last_of('/');
  if (slash != std::string::npos) model = model.substr(slash + 1);
  if (model.rfind("player_story000_00", 0) == 0) return Sex::Woman;   // Lucia
  if (model.rfind("player_story000_01", 0) == 0) return Sex::Man;     // Jason
  // The game's people are named by kind, sex, age...: a_m_y_..., s_f_y_...
  if (model.size() > 3 && model[1] == '_' && model[3] == '_') {
    if (model[2] == 'f') return Sex::Woman;
    if (model[2] == 'm') return Sex::Man;
  }
  return Sex::Any;
}

int DirectorUi::WardrobeActor() const {
  if (wardrobe_open_) return wardrobe_item_;
  const int shown = picks_.size() == 1 ? *picks_.begin() : ShownActor();
  const Item* actor = ActorIn(doc_->shot(), shown);
  return actor && actor->custom ? shown : 0;
}

void DirectorUi::OpenWardrobe(int item_id) {
  const Item* actor = ActorIn(doc_->shot(), item_id);
  if (!actor) {
    Notify("Add a C Actor first: + and C Actor, then click the ground.", 2);
    return;
  }
  if (!host_->CanDress()) {
    Notify("People cannot be dressed piece by piece here.", 2);
    return;
  }
  if (!actor->custom) {
    Notify(actor->name + " is dressed as the game dresses its person. A C Actor is dressed in the store: add one with +, "
                         "or recast " + actor->name + " as one (right-click it).",
           2);
    return;
  }
  if (item_id != wardrobe_item_) {
    CloseWardrobe();   // for another actor: the one it was open for comes back from the store
    wardrobe_garment_ = -1;
    wardrobe_person_.clear();
  }
  const bool opening = !wardrobe_open_;
  wardrobe_item_ = item_id;
  wardrobe_open_ = true;
  wardrobe_focus_ = true;
  NotePopOut(kStoreWindow, true);   // in front of the windows of their own: Esc closes it first
  // The actor in full, in the picture beside the window (WardrobeAcross), for the clothes to be seen as they go on.
  if (opening) {
    wardrobe_left_ = -1;
    FrameWardrobe(item_id, DressView::Body, true);
  }
}

// However it closes (its X, Esc, the action, its actor gone), an actor at the store or on its way there goes back to
// its mark and the camera where it was: outside the window nothing says it is away.
void DirectorUi::CloseWardrobe() {
  if (!wardrobe_open_) return;
  wardrobe_open_ = false;
  wardrobe_note_.clear();
  NotePopOut(kStoreWindow, false);
  const StoreNow store = host_->StoreState();
  if (store.item == 0 || store.item != wardrobe_item_ || (!store.at_store && !store.going)) return;
  const Item* actor = ActorIn(doc_->shot(), store.item);
  const std::string name = actor ? actor->name : std::string("The actor");
  std::string error;
  if (!host_->GoToStore(store.item, false, &error)) {
    Notify((error.empty() ? std::string("The store cannot be left now") : error) + ".", 2);
    return;
  }
  Notify(name + " goes back to its mark, and the camera where it was.", 1);
}

std::string DirectorUi::wardrobe_view() const {
  switch (wardrobe_view_) {
    case WardrobeView::Person: return "person";
    case WardrobeView::Wearing: return "wearing";
    case WardrobeView::Category: return "category:" + std::to_string(wardrobe_index_);
    case WardrobeView::Theme: return "theme:" + std::to_string(wardrobe_index_);
  }
  return "wearing";
}

bool DirectorUi::ShowWardrobeView(const std::string& view) {
  if (view == "person") {
    ShowWardrobe(WardrobeView::Person, -1);
    return true;
  }
  if (view == "wearing") {
    ShowWardrobe(WardrobeView::Wearing, -1);
    return true;
  }
  const WardrobePtr data = host_->Wardrobe();
  if (!data) return false;
  // The digits after a prefix, all of them; -1 for anything else.
  const auto number = [&view](size_t from) {
    if (from >= view.size()) return -1;
    int n = 0;
    for (size_t i = from; i < view.size(); ++i) {
      if (view[i] < '0' || view[i] > '9' || n > 100000) return -1;
      n = n * 10 + (view[i] - '0');
    }
    return n;
  };
  if (view.rfind("category:", 0) == 0) {
    const int n = number(9);
    if (n < 0 || n >= static_cast<int>(data->categories.size())) return false;
    ShowWardrobe(WardrobeView::Category, n);
    return true;
  }
  if (view.rfind("theme:", 0) == 0) {
    const int n = number(6);
    if (n < 0 || n >= static_cast<int>(data->themes.size())) return false;
    ShowWardrobe(WardrobeView::Theme, n);
    return true;
  }
  for (const WardrobeCategory& category : data->categories) {
    if (SameText(category.key, view.c_str())) {
      ShowWardrobe(WardrobeView::Category, category.index);
      return true;
    }
  }
  return false;
}

void DirectorUi::ShowWardrobe(WardrobeView view, int index) {
  if (view != wardrobe_view_ || index != wardrobe_index_) wardrobe_garment_ = -1;
  wardrobe_view_ = view;
  wardrobe_index_ = view == WardrobeView::Category || view == WardrobeView::Theme ? index : -1;
  // The camera comes to the part of the actor the view dresses, once, as a shop's does when a rail is chosen; the
  // person moves it freely after (not while a trip to the store is on its way: FrameWardrobe).
  const WardrobePtr data = wardrobe_data_ ? wardrobe_data_ : host_->Wardrobe();
  DressView part = DressView::Body;
  if (view == WardrobeView::Category && data && index >= 0 && static_cast<size_t>(index) < data->categories.size()) {
    part = ViewOf(data->categories[static_cast<size_t>(index)]);
  }
  if (wardrobe_open_) FrameWardrobe(wardrobe_item_, part, true);
}

// --- what the store changes ------------------------------------------------------------------------------------

void DirectorUi::PutOnPiece(int item_id, const WardrobeData& data, const WardrobePiece& piece) {
  const Item* actor = ActorIn(doc_->shot(), item_id);
  if (!actor || Listed(*actor, piece.item, piece.pack)) return;   // on its list already: no step for nothing
  const DressPiece wanted{piece.item, piece.pack};
  // A piece that goes on with another (an animal costume's head with its body) goes on with it, in the same step.
  const WardrobePiece* with = piece.with_item != 0 ? FindPiece(data, piece.with_item, piece.with_pack) : nullptr;
  if (Item* edit = doc_->EditItem(item_id, "Dress " + actor->name + " in " + PieceName(data, piece))) {
    edit->dress = WithPiece(data, edit->dress, wanted, &edit->undress);
    if (with) edit->dress = WithPiece(data, edit->dress, DressPiece{with->item, with->pack}, &edit->undress);
  }
}

void DirectorUi::TakeOffPiece(int item_id, const WardrobeData& data, const DressPiece& piece) {
  const Item* actor = ActorIn(doc_->shot(), item_id);
  if (!actor || std::find(actor->dress.begin(), actor->dress.end(), piece) == actor->dress.end()) return;
  if (Item* edit = doc_->EditItem(item_id, "Take " + ItemName(data, piece.item, piece.pack) + " off " + actor->name)) {
    edit->dress = WithoutPiece(edit->dress, piece);
  }
}

void DirectorUi::TakeOffOwn(int item_id, const WardrobeData& data, uint32_t item) {
  const Item* actor = ActorIn(doc_->shot(), item_id);
  if (!actor || std::find(actor->undress.begin(), actor->undress.end(), item) != actor->undress.end()) return;
  if (Item* edit = doc_->EditItem(item_id, "Take " + ItemName(data, item) + " off " + actor->name)) {
    edit->undress = WithUndressed(edit->undress, item);
  }
}

void DirectorUi::PutBackOwn(int item_id, const WardrobeData& data, uint32_t item) {
  const Item* actor = ActorIn(doc_->shot(), item_id);
  if (!actor || std::find(actor->undress.begin(), actor->undress.end(), item) == actor->undress.end()) return;
  if (Item* edit = doc_->EditItem(item_id, "Put " + ItemName(data, item) + " back on " + actor->name)) {
    edit->undress = WithoutUndressed(edit->undress, item);
  }
}

// Another of the game's people under the same clothes: as RecastActor does (actor_menu.cpp), but it stays a C Actor,
// its list stays as it is, and it wears its new model's first look.
void DirectorUi::ChangePerson(int item_id, const SoldierKind& kind) {
  const Item* actor = ActorIn(doc_->shot(), item_id);
  if (!actor || kind.kit.empty() || actor->kit == kind.kit) return;
  // The keeper makes a person only for an actor with a mark: one who has none gets one where it stands.
  float feet[3];
  const bool marked = actor->marked;
  if (!marked && !ActorFeet(*actor, feet)) {
    Notify(actor->name + " stands nowhere yet: drag it in the picture first.", 2);
    return;
  }
  const std::string name = actor->name;
  if (Item* edit = doc_->EditItem(item_id, "Change " + name + "'s person")) {
    edit->kit = kind.kit;
    edit->outfit = 1;   // its new model's first look: its face, skin, body and hair
    if (!marked) {
      for (int i = 0; i < 3; ++i) edit->position[i] = feet[i];
      edit->marked = true;
    }
  }
  host_->LetGoOfSoldier(item_id);
  host_->MarksChanged();
  actors_ = host_->Actors();
  Notify(name + " is " + kind.name + " now, in the same clothes: the person is made again on its mark.", 1);
}

void DirectorUi::ChangeLook(int item_id, int look) {
  const Item* actor = ActorIn(doc_->shot(), item_id);
  if (!actor || look < 1 || actor->outfit == look) return;
  if (Item* edit = doc_->EditItem(item_id, "Change " + actor->name + "'s look")) edit->outfit = look;
}

// Where across the picture the store's camera puts the actor (core/dress.h DressCameraFor's `across`): in the middle of
// what the window leaves of the picture, on its left. The preview of the clothes is on the left.
// The middle when the window leaves less than a third of the picture, or stands off it.
float DirectorUi::WardrobeAcross() const {
  const Rect& picture = layout_.picture;
  if (picture.w <= 0) return 0;
  const float left = wardrobe_left_ >= 0 ? wardrobe_left_ : in_->width - px(10) - std::min(px(720), in_->width);
  if (left >= picture.right()) return 0;
  const float open = std::max(0.0f, left - picture.x);
  if (open < picture.w / 3) return 0;
  const float middle = picture.x + open * 0.5f;
  return std::clamp((middle - (picture.x + picture.w * 0.5f)) / (picture.w * 0.5f), -1.0f, 0.0f);
}

void DirectorUi::FrameWardrobe(int item_id, DressView view, bool quiet) {
  if (item_id == 0) {
    if (!quiet) Notify("Add a C Actor first: the store's camera shows one.", 2);
    return;
  }
  // While a trip to the store is on its way the camera is there first, for the store's ground to stream in around it,
  // and the actor still stands on the set: framing it would take the camera away. The store frames it once there.
  if (host_->StoreState().going) {
    if (!quiet) Notify("On the way to the store: the camera frames the actor there once it has arrived.", 2);
    return;
  }
  if (!host_->FrameDress(item_id, view, WardrobeAcross()) && !quiet) {
    Notify("The camera cannot show it now: the free camera is off, or its person is not made yet.", 2);
  }
}

void DirectorUi::StoreTrip(int item_id, bool go) {
  if (doc_->playing()) {
    Notify("Stop the film first: the store is visited while the film stands.", 2);
    return;
  }
  const StoreNow store = host_->StoreState();
  if (!go && !store.at_store && !store.going) {
    Notify("Nobody is at the store or on the way there.");
    return;
  }
  // Back from the store: whoever is there, or on the way there (the trip is called off).
  const int who = go ? item_id : store.item != 0 ? store.item : item_id;
  const Item* actor = ActorIn(doc_->shot(), who);
  if (go && (!actor || !actor->custom)) {
    Notify("Add a C Actor first: it is the one who goes to the store.", 2);
    return;
  }
  const std::string name = actor ? actor->name : std::string("The actor");
  std::string error;
  if (!host_->GoToStore(who, go, &error)) {
    Notify((error.empty() ? std::string("The store cannot be reached now") : error) + ".", 2);
    return;
  }
  Notify(go ? name + " goes to " + (store.name.empty() ? std::string("the store") : store.name) +
                  ", and the camera with it: its mark on the set does not change."
            : name + " goes back to its mark, and the camera where it was.",
         1);
}

void DirectorUi::DressLikeTheLead(int item_id) {
  const Item* actor = ActorIn(doc_->shot(), item_id);
  if (!actor || !actor->custom) {
    Notify("Add a C Actor first: it is the one dressed like the character you play.", 2);
    return;
  }
  if (!host_->CanDress()) {
    Notify("People cannot be dressed piece by piece here.", 2);
    return;
  }
  const WardrobeNowPtr now = host_->WardrobeOf(item_id);
  const std::string lead = now && !now->lead.empty() ? now->lead : std::string("the character you play");
  const std::string name = actor->name;   // the edit changes the document the actor lies in
  std::string error;
  if (!host_->DressLikeLead(item_id, &error)) {
    Notify((error.empty() ? std::string("There is no character to copy here") : error) + ".", 2);
    return;
  }
  Notify(name + " wears what " + lead + " wears now, piece by piece.", 1);
}

// --- the window --------------------------------------------------------------------------------------------------

void DirectorUi::PrepareWardrobe(const WardrobeData& data, Sex sex) {
  char base_key[64];
  std::snprintf(base_key, sizeof(base_key), "%p|%d|%d", static_cast<const void*>(&data), static_cast<int>(sex), wardrobe_source_);
  const std::string rows_for = std::string(base_key) + "|" + std::to_string(static_cast<int>(wardrobe_view_)) + "|" +
                               std::to_string(wardrobe_index_) + "|" + wardrobe_search_;
  if (rows_for == wardrobe_rows_for_) return;
  wardrobe_rows_for_ = rows_for;
  const size_t categories = data.categories.size();
  const size_t themes = data.themes.size();
  // The garments of the actor's body (a regular one: every piece of the shops is made for it) the source offers and
  // the search leaves, counted by category and theme.
  const auto count = [&](const std::string& search, std::vector<int>* by_category, std::vector<int>* by_theme,
                         std::vector<int>* garments) {
    by_category->assign(categories, 0);
    by_theme->assign(themes, 0);
    GarmentFilter filter;
    filter.category = -1;
    filter.sex = sex;
    filter.build = Build::Regular;
    filter.kit_gear = true;
    filter.search = search;
    for (const int g : FindGarments(data, filter)) {
      const WardrobeGarment& garment = data.garments[static_cast<size_t>(g)];
      if (!FromSource(SourceOf(data, garment), wardrobe_source_)) continue;
      if (garment.category >= 0 && static_cast<size_t>(garment.category) < categories) {
        ++(*by_category)[static_cast<size_t>(garment.category)];
      }
      const unsigned bits = ThemesOf(data, garment);
      for (size_t t = 0; t < themes; ++t) {
        if (InTheme(bits, static_cast<int>(t))) ++(*by_theme)[t];
      }
      if (garments) garments->push_back(g);
    }
  };
  if (wardrobe_base_for_ != base_key) {
    wardrobe_base_for_ = base_key;
    count(std::string(), &wardrobe_present_, &wardrobe_theme_present_, nullptr);
  }
  std::vector<int> found;
  count(wardrobe_search_, &wardrobe_counts_, &wardrobe_theme_counts_, &found);
  wardrobe_rows_.clear();
  for (const int g : found) {
    const WardrobeGarment& garment = data.garments[static_cast<size_t>(g)];
    const bool shown = wardrobe_view_ == WardrobeView::Category ? garment.category == wardrobe_index_
                       : wardrobe_view_ == WardrobeView::Theme  ? InTheme(ThemesOf(data, garment), wardrobe_index_)
                                                                : false;
    if (shown) wardrobe_rows_.push_back(g);
  }
}

void DirectorUi::DrawWardrobe() {
  if (!wardrobe_open_) return;
  const Item* found = ActorIn(doc_->shot(), wardrobe_item_);
  if (!found || !found->custom || !host_->CanDress()) {
    CloseWardrobe();   // the actor went (an undo), or is no C Actor now
    return;
  }
  // What the store needs of the actor, copied: its edits change the document the item lies in.
  Item actor;
  actor.id = found->id;
  actor.kind = found->kind;
  actor.name = found->name;
  actor.kit = found->kit;
  actor.outfit = found->outfit;
  actor.marked = found->marked;
  actor.custom = found->custom;
  actor.dress = found->dress;
  actor.undress = found->undress;

  const WardrobePtr data = host_->Wardrobe();
  if (data != wardrobe_data_) {
    wardrobe_data_ = data;
    wardrobe_rows_for_.clear();
    wardrobe_base_for_.clear();
    wardrobe_garment_ = -1;
  }
  const WardrobeNowPtr held = host_->WardrobeOf(actor.id);
  const WardrobeNow* now = held.get();
  const Sex sex = now && now->ready && now->sex != Sex::Any ? now->sex : SexOfModel(actor.kit);

  const std::string title = "Dress " + actor.name;
  const ImVec2 size(px(720), px(600));
  // At the right, over the properties: the store's camera shows the actor in what it leaves of the picture (WardrobeAcross).
  const ImVec2 anchor(in_->width - px(10), layout_.picture.y + px(10));
  Rect area;
  bool open = true;
  const bool room = BeginPopOut("##wardrobe", title.c_str(), size, ImVec2(px(520), px(420)), &open, wardrobe_focus_, &area, &anchor);
  wardrobe_focus_ = false;
  wardrobe_left_ = ImGui::GetWindowPos().x;
  if (!open) CloseWardrobe();   // its X: the actor comes back from the store with it
  if (!room) {
    EndPopOut();
    return;
  }
  if (!data || data->categories.empty()) {
    Note(fonts_.body, area.x, area.y + px(6), area.w, "The game's wardrobe could not be read.");
    EndPopOut();
    return;
  }
  ImDrawList* list = ImGui::GetWindowDrawList();
  int wearing = 0;
  CachedWearingRows(*data, actor, held, &wearing);

  // The search across the top, and which pieces: the store's, the gear of the game's people, or both.
  float y = area.y;
  bool searched = false;   // a search began on the Wearing view: the list goes where it finds something
  {
    const float height = px(30);
    const float choice_width = std::round(std::min(px(210), area.w * 0.4f));
    const ImVec2 min(area.x, y);
    const ImVec2 max(area.right() - choice_width - px(8), y + height);
    const bool active = ImGui::GetActiveID() == ImGui::GetID("##wardrobe-search");
    Recessed(list, min, max, px(6), active || ImGui::IsMouseHoveringRect(min, max) ? color::kInsetHover : color::kInset);
    if (active) FocusRim(list, min, max, px(6));
    DrawIcon(list, Icon::Search, ImVec2(min.x + px(16), min.y + height * 0.5f), px(14), color::kTextDim);
    if (wardrobe_search_.empty()) {
      DrawTextFit(list, fonts_.body, ImVec2(min.x + px(30), min.y + std::round((height - fonts_.body->FontSize) * 0.5f)),
                  max.x - min.x - px(38), color::kTextFaint,
                  wardrobe_view_ == WardrobeView::Person ? "Search: hiphop, corporate, Lucia\xE2\x80\xA6"
                                                         : "Search: hoodie, white, sneakers\xE2\x80\xA6");
    }
    const std::string before = wardrobe_search_;
    ImGui::SetCursorScreenPos(ImVec2(min.x + px(22), min.y));
    PushWellStyle(px(8), height);
    ImGui::SetNextItemWidth(max.x - min.x - px(22));
    InputString("##wardrobe-search", &wardrobe_search_);
    PopWellStyle();
    if (record_boxes_) NoteBox("wardrobe-search");
    searched = before.empty() && !wardrobe_search_.empty() && wardrobe_view_ == WardrobeView::Wearing;

    const ImVec2 well_min(max.x + px(8), y);
    const ImVec2 well_max(area.right(), y + height);
    Recessed(list, well_min, well_max, px(5), color::kInset);
    const char* labels[3] = {"Store", "Gear", "All"};
    const char* tips[3] = {"Clothes, hair and make-up the game's shops sell, in all their colours",
                           "What the game's people wear: police and military gear, uniforms, costumes",
                           "The shops' and the people's together"};
    const float inset = px(2) + Pixel();
    const float cell = (well_max.x - well_min.x) / 3.0f;
    for (int i = 0; i < 3; ++i) {
      const ImVec2 cell_min(std::round(well_min.x + cell * static_cast<float>(i)), well_min.y);
      const ImVec2 cell_max(std::round(well_min.x + cell * static_cast<float>(i + 1)), well_max.y);
      ImGui::SetCursorScreenPos(cell_min);
      ImGui::PushID(i);
      const bool clicked = ImGui::InvisibleButton("##source", ImVec2(std::max(1.0f, cell_max.x - cell_min.x), height));
      const bool hovered = ImGui::IsItemHovered();
      ImGui::PopID();
      if (record_boxes_) NoteBox("wardrobe-source:" + std::to_string(i));
      const bool lit = wardrobe_source_ == i;
      if (lit) {
        ButtonFace(list, ImVec2(cell_min.x + inset, cell_min.y + inset), ImVec2(cell_max.x - inset, cell_max.y - inset), px(4),
                   Face::Rest);
      }
      const float text_width = std::min(cell_max.x - cell_min.x - px(8), TextWidth(fonts_.caption, labels[i]));
      DrawTextFit(list, fonts_.caption,
                  ImVec2(std::round((cell_min.x + cell_max.x - text_width) * 0.5f),
                         cell_min.y + std::round((height - fonts_.caption->FontSize) * 0.5f)),
                  cell_max.x - cell_min.x - px(8), lit ? color::kText : hovered ? color::kTextDim : color::kTextFaint, labels[i]);
      if (hovered) Tooltip(tips[i], {});
      if (clicked) wardrobe_source_ = i;
    }
    y = max.y + px(8);
  }
  PrepareWardrobe(*data, sex);
  if (searched) {
    // The first place in the left column's order the search finds something.
    int category = -1;
    for (size_t c = 0; c < wardrobe_counts_.size() && category < 0; ++c) {
      if (wardrobe_counts_[c] > 0) category = static_cast<int>(c);
    }
    int theme = -1;
    for (size_t t = 0; t < wardrobe_theme_counts_.size() && category < 0 && theme < 0; ++t) {
      if (wardrobe_theme_counts_[t] > 0) theme = static_cast<int>(t);
    }
    if (category >= 0) ShowWardrobe(WardrobeView::Category, category);
    if (theme >= 0) ShowWardrobe(WardrobeView::Theme, theme);
  }

  // The views on the left, what the one chosen shows on the right, and the camera and the note along the bottom.
  const float buttons = px(28);
  const float note_height = fonts_.caption->FontSize + px(8);
  // Dress like <lead> goes on the row of buttons when the framings and the store's leave it room, else on a row of
  // its own above them.
  bool lead_row = false;
  if (now && !now->lead.empty()) {
    float needed = px(8) + std::round(TextWidth(fonts_.body, "Dress like " + now->lead) + px(24));
    for (const DressView view : kFramings) needed += std::round(TextWidth(fonts_.body, DressViewName(view)) + px(18)) + px(4);
    if (host_->StoreState().can) {
      float widest = 0;
      for (const char* label : {kGoLabel, kBackLabel, kOnTheWay}) widest = std::max(widest, TextWidth(fonts_.body, label));
      needed += px(8) + std::round(widest + px(24));
    }
    lead_row = needed > area.w;
  }
  const float footer_top = area.bottom() - buttons - note_height - (lead_row ? buttons + px(6) : 0.0f);
  const float bottom = footer_top - px(8);
  if (bottom - y > px(60)) {
    const ImGuiWindowFlags lists = ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse;
    const float views_width = std::round(std::min(px(220), std::max(px(150), area.w * 0.3f)));
    const ImVec2 views_min(area.x, y);
    const ImVec2 views_max(area.x + views_width, bottom);
    Recessed(list, views_min, views_max, px(6), color::kInset);
    ImGui::SetCursorScreenPos(ImVec2(views_min.x + px(4), views_min.y + px(4)));
    ImGui::BeginChild("##wardrobe-views", ImVec2(views_width - px(8), bottom - y - px(8)), false, lists);
    SmoothScrolling();
    const std::string bare = now && now->ready && !now->body ? BareNote(actor.name) : std::string();
    DrawWardrobeViews(*data, sex, wearing, bare, ImGui::GetContentRegionAvail().x);
    ImGui::EndChild();
    PrepareWardrobe(*data, sex);   // a view chosen just now shows its own rows at once

    const ImVec2 right_min(views_max.x + px(10), y);
    const ImVec2 right_max(area.right(), bottom);
    if (wardrobe_view_ == WardrobeView::Person) {
      DrawPersonView(actor, now, right_min, right_max);
    } else if (wardrobe_view_ == WardrobeView::Wearing) {
      Recessed(list, right_min, right_max, px(6), color::kInset);
      ImGui::SetCursorScreenPos(ImVec2(right_min.x + px(4), right_min.y + px(4)));
      ImGui::BeginChild("##wardrobe-wearing", ImVec2(right_max.x - right_min.x - px(8), right_max.y - right_min.y - px(8)), false,
                        lists);
      SmoothScrolling();
      DrawWearingRows(*data, actor, held, ImGui::GetContentRegionAvail().x);
      ImGui::EndChild();
    } else {
      // The garments, and under them the colours of the one chosen.
      const float strip = std::round(std::min(px(104), (right_max.y - right_min.y) * 0.4f));
      const float list_bottom = right_max.y - strip - px(8);
      Recessed(list, right_min, ImVec2(right_max.x, list_bottom), px(6), color::kInset);
      ImGui::SetCursorScreenPos(ImVec2(right_min.x + px(4), right_min.y + px(4)));
      ImGui::BeginChild("##wardrobe-garments", ImVec2(right_max.x - right_min.x - px(8), list_bottom - right_min.y - px(8)), false,
                        lists);
      SmoothScrolling();
      DrawGarmentRows(*data, actor, now, sex, ImGui::GetContentRegionAvail().x);
      ImGui::EndChild();
      DrawGarmentChips(*data, actor, now, ImVec2(right_min.x, list_bottom + px(8)), right_max);
    }
  }
  DrawWardrobeFooter(actor, now, ImVec2(area.x, footer_top), ImVec2(area.right(), area.bottom()), lead_row);
  EndPopOut();
}

// The left column: the person, what it wears, the categories of clothes, of hair and body, and the gear's themes,
// each with how many garments the search leaves in it. A category with nothing for this body is not listed; one of
// covering clothes is dimmed, and says why, when the actor's person has no body under its clothes (`bare`).
void DirectorUi::DrawWardrobeViews(const WardrobeData& data, Sex sex, int wearing, const std::string& bare, float width) {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float height = px(26);
  const auto row = [&](const std::string& box, const std::string& label, const std::string& count, bool current, bool faint,
                       const std::string& tip) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushID(box.c_str());
    const bool clicked = ImGui::InvisibleButton("##view", ImVec2(std::max(1.0f, width), height));
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    if (record_boxes_) NoteBox(box);
    RowPlate(list, ImVec2(at.x + px(2), at.y + px(1)), ImVec2(at.x + width - px(2), at.y + height - px(1)), current, hovered);
    const float number_width = count.empty() ? 0.0f : TextWidth(fonts_.caption, count);
    const float text_x = at.x + px(10);
    DrawTextFit(list, fonts_.body, ImVec2(text_x, at.y + std::round((height - fonts_.body->FontSize) * 0.5f)),
                at.x + width - px(10) - number_width - px(8) - text_x,
                current ? color::Accent() : faint ? color::kTextFaint : color::kText, label);
    if (!count.empty()) {
      list->AddText(fonts_.caption, fonts_.caption->FontSize,
                    ImVec2(at.x + width - px(10) - number_width, at.y + std::round((height - fonts_.caption->FontSize) * 0.5f)),
                    color::kTextFaint, count.c_str());
    }
    if (hovered && !tip.empty()) Tooltip(tip, {});
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
    return clicked;
  };
  // A quiet groove between the parts, and the part's name under it.
  const auto part = [&](const char* name) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    EtchH(list, at.x + px(8), at.x + width - px(8), at.y + px(5));
    if (name) {
      list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(at.x + px(10), at.y + px(12)), color::kTextFaint, name);
    }
    ImGui::Dummy(ImVec2(width, name ? px(12) + fonts_.caption->FontSize + px(6) : px(10)));
  };
  if (row("wardrobe-person", "Person", std::string(), wardrobe_view_ == WardrobeView::Person, false, std::string())) {
    ShowWardrobe(WardrobeView::Person, -1);
  }
  if (row("wardrobe-wearing", "Wearing", std::to_string(wearing), wardrobe_view_ == WardrobeView::Wearing, false, std::string())) {
    ShowWardrobe(WardrobeView::Wearing, -1);
  }
  for (int group = 0; group < 2; ++group) {
    bool any = false;
    for (const WardrobeCategory& category : data.categories) {
      const size_t c = static_cast<size_t>(category.index);
      if (category.group != group || c >= wardrobe_present_.size() || wardrobe_present_[c] == 0) continue;
      if (!any) part(group == 0 ? nullptr : "Hair & body");
      any = true;
      const int count = c < wardrobe_counts_.size() ? wardrobe_counts_[c] : 0;
      const bool current = wardrobe_view_ == WardrobeView::Category && wardrobe_index_ == category.index;
      const bool covered = !bare.empty() && CoversBody(category);
      if (row("wardrobe-category:" + std::to_string(category.index), CategoryTitle(category, sex), std::to_string(count), current,
              count == 0 || covered, covered ? bare : std::string())) {
        ShowWardrobe(WardrobeView::Category, category.index);
      }
    }
  }
  bool any = false;
  for (size_t t = 0; t < data.themes.size() && t < wardrobe_theme_present_.size(); ++t) {
    if (wardrobe_theme_present_[t] == 0) continue;
    if (!any) part("Gear");
    any = true;
    const int theme = static_cast<int>(t);
    const int count = t < wardrobe_theme_counts_.size() ? wardrobe_theme_counts_[t] : 0;
    if (row("wardrobe-theme:" + std::to_string(t), data.themes[t], std::to_string(count),
            wardrobe_view_ == WardrobeView::Theme && wardrobe_index_ == theme, count == 0, std::string())) {
      ShowWardrobe(WardrobeView::Theme, theme);
    }
  }
}

void DirectorUi::DrawGarmentRows(const WardrobeData& data, const Item& actor, const WardrobeNow* now, Sex sex, float width) {
  wardrobe_listed_ = static_cast<int>(wardrobe_rows_.size());
  const ImVec2 start = ImGui::GetCursorScreenPos();
  if (wardrobe_rows_.empty()) {
    const std::string note = !wardrobe_search_.empty() ? std::string("Nothing here has those words in its name or its colours.")
                                                       : "Nothing here for " + actor.name + ".";
    Note(fonts_.body, start.x + px(8), start.y + px(8), width - px(16), note.c_str());
    return;
  }
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float height = px(40);
  int put_on = -1;   // a garment clicked twice: its first piece goes on, after the rows
  ImGuiListClipper clipper;
  clipper.Begin(static_cast<int>(wardrobe_rows_.size()), height);
  while (clipper.Step()) {
    for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r) {
      const int g = wardrobe_rows_[static_cast<size_t>(r)];
      const WardrobeGarment& garment = data.garments[static_cast<size_t>(g)];
      const ImVec2 at = ImGui::GetCursorScreenPos();
      ImGui::PushID(g);
      const bool clicked = ImGui::InvisibleButton("##garment", ImVec2(std::max(1.0f, width), height));
      const bool hovered = ImGui::IsItemHovered();
      const bool twice = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
      ImGui::PopID();
      if (record_boxes_) NoteBox("wardrobe-garment:" + std::to_string(g));
      // What of it the actor wears, and what the game would not put on it.
      size_t on = 0, refused = 0;
      for (const int p : garment.pieces) {
        const WardrobePiece& piece = data.pieces[static_cast<size_t>(p)];
        if (Listed(actor, piece.item, piece.pack) || WornNow(now, piece)) ++on;
        if (GivenUp(now, piece.item, piece.pack)) ++refused;
      }
      const bool none_go_on = refused > 0 && refused == garment.pieces.size();
      const bool chosen = g == wardrobe_garment_;
      const ImVec2 min(at.x + px(2), at.y + px(1));
      const ImVec2 max(at.x + width - px(2), at.y + height - px(1));
      const int first = list->VtxBuffer.Size;
      RowPlate(list, min, max, chosen, hovered);
      if (on > 0) list->AddRect(min, max, color::Accent(), px(5), 0, std::max(1.0f, Pixel()));
      DrawTextFit(list, fonts_.body, ImVec2(at.x + px(10), at.y + px(4)), width - px(20),
                  on > 0 ? color::Accent() : hovered || chosen ? color::kText : Hex(0xD0D0D0), garment.name);
      DrawTextFit(list, fonts_.caption, ImVec2(at.x + px(10), at.y + px(6) + fonts_.body->FontSize), width - px(20),
                  color::kTextFaint, GarmentCaption(data, garment, sex));
      if (none_go_on) Fade(list, first, 0.45f);
      if (hovered) {
        Tooltip(none_go_on ? "The game would not put this on " + actor.name
                           : "Its colours show under the list; a double click puts the first on " + actor.name,
                {});
      }
      ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
      if (hovered && on == 0 && !none_go_on && !garment.pieces.empty()) {
        RestOnPiece(actor.id, data.pieces[static_cast<size_t>(garment.pieces.front())]);
      }
      if (clicked) wardrobe_garment_ = g;
      if (twice) put_on = g;
    }
  }
  if (put_on < 0) return;
  // The first of its pieces the game has not refused, unless one of them is on already.
  const WardrobeGarment& garment = data.garments[static_cast<size_t>(put_on)];
  for (const int p : garment.pieces) {
    const WardrobePiece& piece = data.pieces[static_cast<size_t>(p)];
    if (Listed(actor, piece.item, piece.pack)) return;
  }
  for (const int p : garment.pieces) {
    const WardrobePiece& piece = data.pieces[static_cast<size_t>(p)];
    if (GivenUp(now, piece.item, piece.pack)) continue;
    PutOnPiece(actor.id, data, piece);
    return;
  }
}

// The mouse is on a piece that may go on next: once it stays there for a moment the host is told, so its files are in
// when it is clicked. Not each one it passes over.
void DirectorUi::RestOnPiece(int item_id, const WardrobePiece& piece) {
  constexpr double kRest = 0.12, kAgain = 10.0;   // told again while it stays: the host holds it for a time only
  const DressPiece it{piece.item, piece.pack};
  const double now = ImGui::GetTime();
  if (rested_on_ != it || rested_for_ != item_id || now - rested_last_ > 0.5 || (rest_told_ && now - rested_since_ > kAgain)) {
    rested_on_ = it;
    rested_for_ = item_id;
    rested_since_ = now;
    rest_told_ = false;
  }
  rested_last_ = now;
  if (rest_told_ || now - rested_since_ < kRest) return;
  rest_told_ = true;
  host_->BringPiece(item_id, it);
}

// Under the list: the chosen garment's colours or styles as chips; one clicked goes on the actor at once.
void DirectorUi::DrawGarmentChips(const WardrobeData& data, const Item& actor, const WardrobeNow* now, ImVec2 min, ImVec2 max) {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float width = max.x - min.x;
  if (wardrobe_garment_ < 0 || static_cast<size_t>(wardrobe_garment_) >= data.garments.size()) {
    if (!wardrobe_rows_.empty()) {
      const std::string note = "Choose a garment: its colours show here, and a click on one puts it on " + actor.name + ".";
      Note(fonts_.caption, min.x + px(2), min.y + px(4), width - px(4), note.c_str());
    }
    return;
  }
  const WardrobeGarment& garment = data.garments[static_cast<size_t>(wardrobe_garment_)];
  DrawTextFit(list, fonts_.body, ImVec2(min.x + px(2), min.y), width - px(4), color::kText, garment.name);
  const float chips_top = min.y + fonts_.body->FontSize + px(8);
  if (max.y - chips_top < px(20)) return;
  ImGui::SetCursorScreenPos(ImVec2(min.x, chips_top));
  ImGui::BeginChild("##wardrobe-variants", ImVec2(width, max.y - chips_top), false,
                    ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
  SmoothScrolling();
  ImDrawList* chips = ImGui::GetWindowDrawList();
  const float room = ImGui::GetContentRegionAvail().x;
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const float height = px(24);
  const float gap = px(6);
  float x = origin.x, y = origin.y;
  int chosen = -1;
  for (size_t i = 0; i < garment.pieces.size(); ++i) {
    const WardrobePiece& piece = data.pieces[static_cast<size_t>(garment.pieces[i])];
    const std::string text = StyleText(piece, i);
    const float w = std::min(room, TextWidth(fonts_.caption, text) + px(20));
    if (x > origin.x && x + w > origin.x + room) {
      x = origin.x;
      y += height + gap;
    }
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::PushID(static_cast<int>(i));
    const bool clicked = ImGui::InvisibleButton("##variant", ImVec2(std::max(1.0f, w), height));
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    if (record_boxes_) NoteBox("wardrobe-variant:" + std::to_string(i));
    const bool on = Listed(actor, piece.item, piece.pack) || WornNow(now, piece);
    const bool refused = GivenUp(now, piece.item, piece.pack);
    const int first = chips->VtxBuffer.Size;
    chips->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + height), on ? color::kRaised : hovered ? color::kInsetHover : color::kInset,
                         height * 0.5f);
    if (on) chips->AddRect(ImVec2(x, y), ImVec2(x + w, y + height), color::Accent(), height * 0.5f, 0, std::max(1.0f, Pixel()));
    DrawTextFit(chips, fonts_.caption, ImVec2(x + px(10), y + std::round((height - fonts_.caption->FontSize) * 0.5f)), w - px(20),
                on ? color::Accent() : hovered ? color::kText : color::kTextDim, text);
    if (refused) Fade(chips, first, 0.45f);
    if (hovered) {
      Tooltip(refused ? "The game would not put this on " + actor.name
              : on    ? actor.name + " wears it: it comes off under Wearing"
                      : "Put it on " + actor.name,
              {});
    }
    if (hovered && !on && !refused) RestOnPiece(actor.id, piece);
    if (clicked && !on) chosen = static_cast<int>(i);
    x += w + gap;
  }
  ImGui::SetCursorScreenPos(ImVec2(origin.x, y + height));
  ImGui::Dummy(ImVec2(room, 0));
  ImGui::EndChild();
  if (chosen >= 0) PutOnPiece(actor.id, data, data.pieces[static_cast<size_t>(garment.pieces[static_cast<size_t>(chosen)])]);
}

// What it wears: each piece with the way to take it off (a piece of its own look too: hair only changes with another
// hairstyle), the film's pieces not on yet, and what was taken off with the way to put it back. A click on a row
// shows the piece in its category.
void DirectorUi::DrawWearingRows(const WardrobeData& data, const Item& actor, const WardrobeNowPtr& held, float width) {
  using State = WearingRow::State;
  const WardrobeNow* now = held.get();
  const std::vector<WearingRow>& rows = CachedWearingRows(data, actor, held);
  wardrobe_listed_ = static_cast<int>(rows.size());
  const ImVec2 start = ImGui::GetCursorScreenPos();
  if (rows.empty()) {
    std::string note;
    if (!now) {
      note = actor.name + " is dressed once its person is made: choose its clothes on the left.";
    } else if (!now->ready) {
      // Before the person is read: the host's word on why (the camera is off, the person is on its way...) when it
      // has one.
      note = now->note.empty() ? "Reading what " + actor.name + " wears\xE2\x80\xA6" : now->note;
    } else {
      note = actor.name + " wears nothing the store knows of. Choose its clothes on the left.";
    }
    Note(fonts_.body, start.x + px(8), start.y + px(8), width - px(16), note.c_str());
    return;
  }
  const Sex sex = now && now->ready && now->sex != Sex::Any ? now->sex : SexOfModel(actor.kit);
  // A person with no body under its clothes: a covering piece of its own look comes off only when another takes its
  // place (a piece whose category the store does not know is taken for one).
  const bool bare = now && now->ready && !now->body;
  const auto stays = [&](const WearingRow& row) {
    if (!bare || row.state != State::Own) return false;
    return row.category < 0 || static_cast<size_t>(row.category) >= data.categories.size() ||
           CoversBody(data.categories[static_cast<size_t>(row.category)]);
  };
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float height = px(40);
  const float button = px(26);
  enum class Did { Nothing, TakeOff, PutBack, Show };
  Did did = Did::Nothing;
  size_t did_row = 0;
  for (size_t i = 0; i < rows.size(); ++i) {
    const WearingRow& row = rows[i];
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushID(static_cast<int>(i));
    const bool clicked = ImGui::InvisibleButton("##worn", ImVec2(std::max(1.0f, width), height), kOverlapped);
    ImGui::SetItemAllowOverlap();   // its button, at its right end, is a button of its own
    const bool hovered = ImGui::IsItemHovered();
    if (record_boxes_) NoteBox("wardrobe-worn:" + std::to_string(i));
    RowPlate(list, ImVec2(at.x + px(2), at.y + px(1)), ImVec2(at.x + width - px(2), at.y + height - px(1)), false, hovered);
    const ImVec2 button_at(at.x + width - button - px(6), at.y + std::round((height - button) * 0.5f));
    float right = at.x + width - px(10);
    bool on_button = false;
    if (row.state == State::TakenOff) {
      const float w = std::round(TextWidth(fonts_.body, "Put back") + px(20));
      const ImVec2 back_min(at.x + width - w - px(6), button_at.y);
      const ImVec2 back_max(at.x + width - px(6), button_at.y + button);
      if (TextButton("##back", "Put back", back_min, back_max, "Put " + row.name + " back on " + actor.name)) {
        did = Did::PutBack;
        did_row = i;
      }
      if (record_boxes_) boxes_["wardrobe-back:" + std::to_string(i)] = Rect{back_min.x, back_min.y, back_max.x - back_min.x, button};
      on_button = ImGui::IsMouseHoveringRect(back_min, back_max);
      right = back_min.x - px(8);
    } else if (row.state != State::Hair && !stays(row)) {
      if (IconButton("##take-off", Icon::Close, button_at, button, "Take " + row.name + " off " + actor.name, {})) {
        did = Did::TakeOff;
        did_row = i;
      }
      if (record_boxes_) boxes_["wardrobe-remove:" + std::to_string(i)] = Rect{button_at.x, button_at.y, button, button};
      on_button = ImGui::IsMouseHoveringRect(button_at, ImVec2(button_at.x + button, button_at.y + button));
      right = button_at.x - px(8);
    }
    const bool faint = row.state == State::TakenOff || row.state == State::Refused;
    DrawTextFit(list, fonts_.body, ImVec2(at.x + px(10), at.y + px(4)), right - at.x - px(10),
                faint ? color::kTextFaint : hovered ? color::kText : Hex(0xD0D0D0), row.name);
    std::string caption = row.category >= 0 && static_cast<size_t>(row.category) < data.categories.size()
                              ? CategoryTitle(data.categories[static_cast<size_t>(row.category)], sex)
                              : std::string("Not in the store's lists");
    switch (row.state) {
      case State::Worn: break;
      case State::Coming: caption += kDot + std::string(now && now->busy ? "going on\xE2\x80\xA6" : "not on yet"); break;
      case State::Refused: caption += kDot + std::string("the game would not put this on"); break;
      case State::Own: caption += kDot + std::string(stays(row) ? "of its own look, changed only by another" : "of its own look"); break;
      case State::Hair: caption += kDot + std::string("its own"); break;
      case State::TakenOff: caption += kDot + std::string("taken off"); break;
    }
    DrawTextFit(list, fonts_.caption, ImVec2(at.x + px(10), at.y + px(6) + fonts_.body->FontSize), right - at.x - px(10),
                row.state == State::Refused ? color::kTextDim : color::kTextFaint, caption);
    if (hovered && !on_button) {
      Tooltip(row.state == State::Hair      ? std::string("Hair changes with another hairstyle")
              : row.state == State::Refused ? "The game would not put this on " + actor.name
              : stays(row)                  ? "Shows it in its category. " + BareNote(actor.name)
                                            : std::string("Shows it in its category"),
              {});
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
    if (clicked && !on_button && did == Did::Nothing) {
      did = Did::Show;
      did_row = i;
    }
  }
  if (did == Did::Nothing) return;
  const WearingRow& row = rows[did_row];
  if (did == Did::TakeOff) {
    if (row.listed) {
      // The film's piece this row stands for: exact item+pack, else the piece whose alt it holds, else same item.
      DressPiece listed{row.item, row.pack};
      bool matched = false;
      for (const DressPiece& piece : actor.dress) {
        if (piece.item == row.item && piece.pack == row.pack) {
          listed = piece;
          matched = true;
          break;
        }
      }
      if (!matched) {
        for (const DressPiece& piece : actor.dress) {
          const WardrobePiece* known = FindPiece(data, piece);
          if (known && std::find(known->alts.begin(), known->alts.end(), row.item) != known->alts.end()) {
            listed = piece;
            matched = true;
            break;
          }
        }
      }
      if (!matched) {
        for (const DressPiece& piece : actor.dress) {
          if (piece.item == row.item) {
            listed = piece;
            break;
          }
        }
      }
      TakeOffPiece(actor.id, data, listed);
    } else {
      TakeOffOwn(actor.id, data, row.item);
    }
    return;
  }
  if (did == Did::PutBack) {
    PutBackOwn(actor.id, data, row.item);
    return;
  }
  // Shown in its category, chosen, with the search out of its way and the pieces it is among.
  const WardrobePiece* piece = FindPiece(data, row.item, row.pack);
  if (!piece) piece = FindPiece(data, row.item);
  if (!piece || piece->garment < 0 || static_cast<size_t>(piece->garment) >= data.garments.size()) return;
  const WardrobeGarment& garment = data.garments[static_cast<size_t>(piece->garment)];
  if (!FromSource(SourceOf(data, garment), wardrobe_source_)) wardrobe_source_ = 2;
  wardrobe_search_.clear();
  ShowWardrobe(WardrobeView::Category, garment.category);
  wardrobe_garment_ = piece->garment;
}

// The person: one of its model's looks (its face, skin, body and hair), and another of the game's people under the
// same clothes.
void DirectorUi::DrawPersonView(const Item& actor, const WardrobeNow* now, ImVec2 min, ImVec2 max) {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const double seconds = ImGui::GetTime();
  if (wardrobe_people_at_ < 0 || seconds - wardrobe_people_at_ > kPeopleSeconds) {
    wardrobe_people_at_ = seconds;
    std::vector<SoldierKind> people;
    for (SoldierKind& kind : host_->SoldierKinds()) {
      if (kind.id != kCustomActorKind && !kind.kit.empty()) people.push_back(std::move(kind));
    }
    // The rows are found again only when someone came, went or was named anew: the rest of a kind changes often.
    const bool same = std::equal(people.begin(), people.end(), wardrobe_people_.begin(), wardrobe_people_.end(),
                                 [](const SoldierKind& a, const SoldierKind& b) {
                                   return a.kit == b.kit && a.name == b.name && a.group == b.group;
                                 });
    if (!same) wardrobe_people_rows_for_.clear();
    wardrobe_people_ = std::move(people);
  }
  const float width = max.x - min.x;
  float y = min.y;

  // Its look, stepped through.
  const OutfitNow outfit = host_->Outfit(actor.id);
  const int looks = outfit.count > 0 ? outfit.count : now ? now->looks : 0;
  if (looks > 0) {
    const float height = px(30);
    const int current = std::min(actor.outfit, looks);
    const std::string text = current >= 1 ? "Look " + std::to_string(current) + " of " + std::to_string(looks)
                                          : "The game's own look, of " + std::to_string(looks);
    const float text_room = width - 2.0f * (height + px(8));
    const float text_width = std::min(text_room, TextWidth(fonts_.body, text));
    DrawTextFit(list, fonts_.body,
                ImVec2(std::round(min.x + (width - text_width) * 0.5f), y + std::round((height - fonts_.body->FontSize) * 0.5f)),
                text_room, color::kText, text);
    const auto step = [&](const char* id, const char* box, float x, bool back) {
      const ImVec2 b_min(x, y);
      const ImVec2 b_max(x + height, y + height);
      const bool clicked = TextButton(id, "", b_min, b_max, back ? "The look before" : "The next look");
      if (record_boxes_) boxes_[box] = Rect{b_min.x, b_min.y, height, height};
      const ImVec2 c(std::round((b_min.x + b_max.x) * 0.5f), std::round((b_min.y + b_max.y) * 0.5f));
      const float r = px(4);
      // Clockwise, as Dear ImGui's edge softening wants.
      if (back) {
        list->AddTriangleFilled(ImVec2(c.x + r * 0.6f, c.y - r), ImVec2(c.x + r * 0.6f, c.y + r), ImVec2(c.x - r * 0.75f, c.y),
                                color::kTextDim);
      } else {
        list->AddTriangleFilled(ImVec2(c.x - r * 0.6f, c.y - r), ImVec2(c.x + r * 0.75f, c.y), ImVec2(c.x - r * 0.6f, c.y + r),
                                color::kTextDim);
      }
      return clicked;
    };
    if (step("##look-back", "wardrobe-look-prev", min.x, true)) ChangeLook(actor.id, current <= 1 ? looks : current - 1);
    if (step("##look-next", "wardrobe-look-next", max.x - height, false)) ChangeLook(actor.id, current >= looks ? 1 : current + 1);
    y += height + px(4);
    DrawTextFit(list, fonts_.caption, ImVec2(min.x + px(2), y), width - px(4), color::kTextFaint,
                "Its face, skin, body and hair: one of the looks its model has in the game.");
    y += fonts_.caption->FontSize + px(10);
  }

  // The people: those who can be dressed whole first, then everyone the host can make. Found again only when the
  // search or the people changed (thousands of them).
  const std::string rows_for = "|" + wardrobe_search_;
  if (rows_for != wardrobe_people_rows_for_) {
    wardrobe_people_rows_for_ = rows_for;
    const std::vector<std::string> words = Words(wardrobe_search_);
    const auto matches = [&words](const SoldierKind& kind) {
      return words.empty() || HoldsAll(kind.name + " " + kind.kit + " " + kind.group, words);
    };
    std::vector<bool> suggested(wardrobe_people_.size(), false);
    std::vector<int> first_part;
    for (const char* model : kSuggestedPeople) {
      for (size_t k = 0; k < wardrobe_people_.size(); ++k) {
        if (suggested[k] || !SameText(wardrobe_people_[k].kit, model)) continue;
        suggested[k] = true;
        if (matches(wardrobe_people_[k])) first_part.push_back(static_cast<int>(k));
      }
    }
    wardrobe_people_rows_.clear();
    if (!first_part.empty()) {
      wardrobe_people_rows_.push_back(kSuggestedRow);
      wardrobe_people_rows_.insert(wardrobe_people_rows_.end(), first_part.begin(), first_part.end());
    }
    bool headed = false;
    for (size_t k = 0; k < wardrobe_people_.size(); ++k) {
      if (suggested[k] || !matches(wardrobe_people_[k])) continue;
      if (!headed) wardrobe_people_rows_.push_back(kEveryoneRow);
      headed = true;
      wardrobe_people_rows_.push_back(static_cast<int>(k));
    }
  }
  int listed = 0;
  for (const int k : wardrobe_people_rows_) listed += k >= 0 ? 1 : 0;
  wardrobe_listed_ = listed;

  const float button_height = px(30);
  const float list_bottom = max.y - button_height - px(8);
  if (list_bottom - y < px(40)) return;
  Recessed(list, ImVec2(min.x, y), ImVec2(max.x, list_bottom), px(6), color::kInset);
  ImGui::SetCursorScreenPos(ImVec2(min.x + px(4), y + px(4)));
  ImGui::BeginChild("##wardrobe-people", ImVec2(width - px(8), list_bottom - y - px(8)), false,
                    ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
  SmoothScrolling();
  ImDrawList* rows = ImGui::GetWindowDrawList();
  const float inner = ImGui::GetContentRegionAvail().x;
  const float row_height = px(30);
  int change_to = -1;
  if (wardrobe_people_rows_.empty()) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    Note(fonts_.body, at.x + px(8), at.y + px(8), inner - px(16),
         wardrobe_people_.empty() ? "The game offers no people to choose from here." : "Nobody here has those words in their name.");
  }
  ImGuiListClipper clipper;
  clipper.Begin(static_cast<int>(wardrobe_people_rows_.size()), row_height);
  while (clipper.Step()) {
    for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r) {
      const int k = wardrobe_people_rows_[static_cast<size_t>(r)];
      const ImVec2 at = ImGui::GetCursorScreenPos();
      if (k < 0) {
        rows->AddText(fonts_.caption, fonts_.caption->FontSize,
                      ImVec2(at.x + px(10), at.y + row_height - fonts_.caption->FontSize - px(6)), color::kTextFaint,
                      k == kSuggestedRow ? "Suggested: they can be dressed whole" : "Everyone");
        ImGui::Dummy(ImVec2(inner, row_height));
        ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + row_height));
        continue;
      }
      const SoldierKind& kind = wardrobe_people_[static_cast<size_t>(k)];
      ImGui::PushID(k);
      const bool clicked = ImGui::InvisibleButton("##person", ImVec2(std::max(1.0f, inner), row_height));
      const bool hovered = ImGui::IsItemHovered();
      const bool twice = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
      ImGui::PopID();
      if (record_boxes_) NoteBox("wardrobe-person-row:" + std::to_string(k));
      const bool current = kind.kit == actor.kit;
      const bool picked = kind.kit == wardrobe_person_;
      RowPlate(rows, ImVec2(at.x + px(2), at.y + px(1)), ImVec2(at.x + inner - px(2), at.y + row_height - px(1)), picked, hovered);
      const std::string aside = current ? std::string("Now") : kind.group;
      const float aside_width = aside.empty() ? 0.0f : std::min(inner * 0.4f, TextWidth(fonts_.caption, aside));
      DrawTextFit(rows, fonts_.body, ImVec2(at.x + px(10), at.y + std::round((row_height - fonts_.body->FontSize) * 0.5f)),
                  inner - px(20) - aside_width - px(8),
                  current ? color::Accent() : hovered || picked ? color::kText : Hex(0xD0D0D0), kind.name);
      if (!aside.empty()) {
        DrawTextFit(rows, fonts_.caption,
                    ImVec2(at.x + inner - px(10) - aside_width, at.y + std::round((row_height - fonts_.caption->FontSize) * 0.5f)),
                    aside_width, color::kTextFaint, aside);
      }
      if (hovered) {
        Tooltip(kind.kit + (current ? "\n" + actor.name + " is this person now" : "\nA double click makes " + actor.name + " this person"),
                {});
      }
      ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + row_height));
      if (clicked) wardrobe_person_ = kind.kit;
      if (twice && !current) change_to = k;
    }
  }
  ImGui::EndChild();

  // The one chosen made the actor's person.
  const SoldierKind* picked = nullptr;
  for (const SoldierKind& kind : wardrobe_people_) {
    if (kind.kit == wardrobe_person_) picked = &kind;
  }
  const bool can = picked && picked->kit != actor.kit;
  const std::string label = can ? "Change to " + picked->name : picked ? actor.name + " is " + picked->name : std::string("Choose a person above");
  const ImVec2 b_min(min.x, max.y - button_height);
  const int first = list->VtxBuffer.Size;
  if (TextButton("##change-person", label.c_str(), b_min, max,
                 can ? "Makes " + actor.name + " this person, made again on its mark: its clothes go on the new one"
                     : std::string("Choose a person in the list first"))) {
    if (can) change_to = static_cast<int>(picked - wardrobe_people_.data());
  }
  if (record_boxes_) boxes_["wardrobe-change-person"] = Rect{b_min.x, b_min.y, max.x - b_min.x, button_height};
  if (!can) Fade(list, first, 0.45f);
  if (change_to >= 0 && static_cast<size_t>(change_to) < wardrobe_people_.size()) {
    const SoldierKind kind = wardrobe_people_[static_cast<size_t>(change_to)];
    ChangePerson(actor.id, kind);
  }
}

// Along the bottom: what the host is doing (or why a piece did not go on), the camera brought to a part of the actor,
// the trip to the store and back, and the clothes of the character the person plays put on the actor.
void DirectorUi::DrawWardrobeFooter(const Item& actor, const WardrobeNow* now, ImVec2 min, ImVec2 max, bool lead_row) {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const StoreNow store = host_->StoreState();
  const bool mine = store.item == actor.id;
  const bool here = store.at_store && mine;
  const bool coming = store.going && mine;   // on its way to the store: the way back calls the trip off
  std::string note;
  if (store.going) {
    note = kOnTheWay;
  } else if (!now) {
    note = actor.name + " is dressed when its person is made.";
  } else if (!now->note.empty()) {
    note = now->note;   // the host's word first, read or not: why it cannot read the person yet, or what it does
  } else if (!now->ready) {
    note = "Reading what " + actor.name + " wears\xE2\x80\xA6";
  } else if (now->busy) {
    note = "Dressing\xE2\x80\xA6";
  } else if (!now->body) {
    note = BareNote(actor.name);
  } else if (!store.note.empty()) {
    note = store.note;
  }
  wardrobe_note_ = note;
  const float width = max.x - min.x;
  const std::string where = here ? "At " + (store.name.empty() ? std::string("the store") : store.name) : std::string();
  const float where_width = where.empty() ? 0.0f : std::min(width * 0.45f, TextWidth(fonts_.caption, where));
  if (!note.empty()) {
    DrawTextFit(list, fonts_.caption, ImVec2(min.x + px(2), min.y + px(2)), width - where_width - px(14), color::kTextDim, note);
    if (ImGui::IsMouseHoveringRect(min, ImVec2(max.x - where_width, min.y + fonts_.caption->FontSize + px(4)))) Tooltip(note, {});
  }
  if (!where.empty()) {
    DrawTextFit(list, fonts_.caption, ImVec2(max.x - where_width, min.y + px(2)), where_width, color::kTextFaint, where);
  }

  const float height = px(28);
  const float top = max.y - height;
  float x = min.x;
  for (const DressView view : kFramings) {
    const char* label = DressViewName(view);
    const float w = std::round(TextWidth(fonts_.body, label) + px(18));
    const std::string key = ViewKey(view);
    const ImVec2 b_min(x, top);
    const ImVec2 b_max(x + w, top + height);
    const std::string tip = view == DressView::Body ? "The camera shows the whole of " + actor.name
                                                    : "The camera comes to " + actor.name + "'s " + Lower(label);
    if (TextButton(("##frame-" + key).c_str(), label, b_min, b_max, tip)) FrameWardrobe(actor.id, view, false);
    if (record_boxes_) boxes_["frame:" + key] = Rect{b_min.x, b_min.y, w, height};
    x += w + px(4);
  }
  float right = max.x;   // where the buttons at the right end begin
  if (store.can) {
    const bool back = here || coming;
    const char* label = back ? kBackLabel : store.going ? kOnTheWay : kGoLabel;
    const float w = std::round(TextWidth(fonts_.body, label) + px(24));
    const ImVec2 b_min(std::max(x + px(8), right - w), top);
    const ImVec2 b_max(right, top + height);
    const bool can = !doc_->playing() && (back || !store.going);
    const std::string store_name = store.name.empty() ? std::string("the store") : store.name;
    const std::string tip = coming            ? "Calls the trip off: " + actor.name + " stays on its mark, and the camera goes back"
                            : store.going     ? "Another actor is on the way to " + store_name
                            : doc_->playing() ? std::string("Stop the film first: the store is visited while the film stands")
                            : here            ? "Back to " + actor.name + "'s mark on the set, and the camera where it was"
                                              : "Takes " + actor.name + " to " + store_name +
                                         ", and the camera with it: its mark on the set does not change";
    const int first = list->VtxBuffer.Size;
    if (TextButton("##store-go", label, b_min, b_max, tip) && can) StoreTrip(actor.id, !back);
    if (!can) Fade(list, first, 0.45f);
    if (record_boxes_) boxes_["store-go"] = Rect{b_min.x, b_min.y, b_max.x - b_min.x, height};
    right = b_min.x - px(8);
  }
  // Dress like <lead>: before the store's button, or at the right of a row of its own above the others.
  if (now && !now->lead.empty()) {
    const std::string label = "Dress like " + now->lead;
    const float w = std::round(TextWidth(fonts_.body, label) + px(24));
    const float lead_top = lead_row ? top - height - px(6) : top;
    const float lead_right = lead_row ? max.x : right;
    const ImVec2 b_min(lead_row ? lead_right - w : std::max(x + px(8), lead_right - w), lead_top);
    const ImVec2 b_max(lead_right, lead_top + height);
    const std::string tip = "Puts on " + actor.name + " what " + now->lead + " wears now, piece by piece. The game's own " +
                            "shops and closets dress " + now->lead + ": what is chosen there comes onto " + actor.name +
                            " this way";
    if (TextButton("##like-lead", label.c_str(), b_min, b_max, tip)) DressLikeTheLead(actor.id);
    if (record_boxes_) boxes_["wardrobe-like-lead"] = Rect{b_min.x, b_min.y, b_max.x - b_min.x, height};
  }
}

}  // namespace gta6d::ui
