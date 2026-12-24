// Waiting for a look's files and putting it on (core/look_wait.h).

#include "core/look_wait.h"

#include "check.h"

using namespace gta6d;

int main() {
  // Before the start nothing is asked for and nothing tried.
  LookWait wait;
  CHECK(!wait.AskNow(5.0, false));
  CHECK(!wait.TryNow(5.0, true));
  CHECK(!wait.Over(100.0));

  // The files are asked for at once, then once a second while they are not in.
  wait.Begin(10.0);
  CHECK(wait.AskNow(10.0, false));
  wait.Asked(10.0, true);
  CHECK(!wait.AskNow(10.5, false));
  CHECK(wait.AskNow(11.0, false));
  // Files that are in are not asked for again.
  CHECK(!wait.AskNow(11.0, true));

  // The first try waits three quarters of a second unless the files are in already.
  CHECK(!wait.TryNow(10.5, false));
  CHECK(wait.TryNow(10.5, true));
  CHECK(wait.TryNow(10.75, false));
  // After a try the game said not yet to, the next is a quarter of a second later, files in or not.
  wait.Tried(10.75);
  CHECK(!wait.TryNow(10.9, true));
  CHECK(wait.TryNow(11.0, true));
  CHECK(wait.tries == 1);

  // Ten seconds and it is over.
  CHECK(!wait.Over(19.9));
  CHECK(wait.Over(20.0));

  // Three asks in a row turned away end it; an ask that is taken starts the count again.
  LookWait refused;
  refused.Begin(0.0);
  refused.Asked(0.0, false);
  refused.Asked(1.0, false);
  CHECK(!refused.Refused());
  refused.Asked(2.0, true);
  refused.Asked(3.0, false);
  refused.Asked(4.0, false);
  CHECK(!refused.Refused());
  refused.Asked(5.0, false);
  CHECK(refused.Refused());
  CHECK(refused.asks == 6);

  // A new start forgets the last one.
  refused.Begin(50.0);
  CHECK(!refused.Refused());
  CHECK(refused.asks == 0 && refused.tries == 0);
  CHECK(refused.AskNow(50.0, false));

  // One the game did not take is asked for again for two minutes, but never under clothes that are on by then.
  CHECK(!LookAskedAgain(false, false, 11.0));
  CHECK(LookAskedAgain(true, false, 11.0));
  CHECK(LookAskedAgain(true, false, 119.0));
  CHECK(!LookAskedAgain(true, false, 120.0));
  CHECK(!LookAskedAgain(true, true, 11.0));
  return test::Finish("look_wait_tests");
}
