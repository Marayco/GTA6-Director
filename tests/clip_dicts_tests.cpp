// The dictionaries of the film's clips: asked for once, let go when nothing needs them, and asked for anew in another script.

#include <set>
#include <vector>

#include "check.h"
#include "core/clip_dicts.h"

using namespace gta6d;

namespace {

// The game: a dictionary asked for is there `reads` asks for it later, and is the running script's until that ends.
struct FakeGame : ClipDicts::Game {
  std::set<uint32_t> here;
  std::vector<uint32_t> asked, let_go;
  bool slow = false;
  void Ask(uint32_t dict) override {
    asked.push_back(dict);
    if (!slow) here.insert(dict);
  }
  bool Has(uint32_t dict) override { return here.count(dict) != 0; }
  void LetGo(uint32_t dict) override {
    let_go.push_back(dict);
    here.erase(dict);
  }
  void TheScriptEnds() { here.clear(); }
};

bool Ready(ClipDicts& dicts, uint32_t dict, uint64_t now, FakeGame& game, ClipDicts::News* news = nullptr) {
  ClipDicts::News none;
  return dicts.Ready(dict, now, game, news ? news : &none);
}

// In the logs, 2026-12: the script the ticks ran in ended while the editor was closed. Fails if what the last script had is taken for
// there: the actor then kept the pose it had, and an export did not wait.
void AskedForAnewInAnotherScript() {
  FakeGame game;
  ClipDicts dicts;
  CHECK(!dicts.RunsIn(7));
  CHECK(Ready(dicts, 1, 1000, game) && Ready(dicts, 1, 1016, game) && Ready(dicts, 2, 1016, game));
  CHECK(game.asked.size() == 2);   // once each
  game.TheScriptEnds();
  game.slow = true;                // and what is gone has to be read in again
  CHECK(dicts.RunsIn(78) && !dicts.RunsIn(78));
  ClipDicts::News news;
  CHECK(!Ready(dicts, 1, 90000, game, &news) && news.asked && !news.came);
  CHECK(game.asked.size() == 3 && !Ready(dicts, 1, 90016, game) && game.asked.size() == 3);
  game.here.insert(1);
  news = {};
  CHECK(Ready(dicts, 1, 90093, game, &news) && news.came && news.after_ms == 93);
  // One the new script never asked for is not let go in its name.
  dicts.Tidy(90100, game);
  dicts.Tidy(90093 + ClipDicts::kKeepFor - 1, game);
  CHECK(game.let_go.empty());
  dicts.Tidy(90093 + ClipDicts::kKeepFor, game);
  CHECK(game.let_go == std::vector<uint32_t>{1});
}

// Asked for once a second while it does not come, and kept however long nothing looked (the camera off), as long as it is needed first.
void AskedAgainAndKept() {
  FakeGame game;
  game.slow = true;
  ClipDicts dicts;
  dicts.RunsIn(7);
  for (uint64_t now = 1000; now < 4000; now += 16) CHECK(!Ready(dicts, 5, now, game));
  CHECK(game.asked.size() == 3);
  game.here.insert(5);
  CHECK(Ready(dicts, 5, 4000, game));
  CHECK(Ready(dicts, 5, 400000, game));   // the first tick after a long while
  dicts.Tidy(400000, game);
  CHECK(game.let_go.empty() && game.asked.size() == 3);
}

}  // namespace

int main() {
  AskedForAnewInAnotherScript();
  AskedAgainAndKept();
  return test::Finish("clip_dicts_tests");
}
