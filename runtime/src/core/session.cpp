#include "session.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace dia {

namespace {

// Time limits in ms, see docs/architecture.md.
constexpr double kCreateMs = 30000;    // for a surface, before its script begins
constexpr double kHelloMs = 5000;
constexpr double kLoadErrorMs = 250;   // after an error while loading, hello isn't likely to come any more
constexpr double kStateMs = 500;       // for the old UI's state during a swap
constexpr double kAnswerMs = 2000;     // for the state otherwise, when nobody is waiting for another UI
constexpr double kMountMs = 3000;
constexpr double kPaintMs = 3000;
constexpr double kWakeMs = 1000;       // for a sleeping UI to paint again, before its package is loaded instead
constexpr double kCaptureMs = 10000;
constexpr double kPingMs = 1000;
constexpr int kMaxMissed = 3;          // pings in a row
constexpr double kSlowMs = 1000;       // a healthy browser process answers in 1 ms, whatever its pages do
constexpr double kHungMs = 3000;
constexpr double kSettleMs = 100;      // how long a covered UI stays in place, in case the system is a frame behind
constexpr double kStandbyMs = 30000;
constexpr double kGoodMs = 3000;       // after this long on screen, a UI counts as running well
constexpr double kTwiceMs = 2000;      // between two presses of the reserved key

constexpr int kMaxTries = 3;           // for the built-in UI, and for a browser that keeps ending
constexpr double kLongestPauseMs = 30000;  // between two tries

// What a UI may send, see also flood.h.
constexpr size_t kMaxMessage = 16u << 20;
constexpr size_t kMaxOpenCalls = 1000;
constexpr size_t kMaxHeldCalls = 1000;

constexpr size_t kMaxLogLines = 1000;
constexpr size_t kMaxLogText = 4000;

constexpr char kHangs[] = "it blocked the browser process, maybe with requests in an endless loop";

std::string string_json(std::string_view text) {
  std::string out;
  append_json_string(out, text);
  return out;
}

// An empty state can't be the reason why a UI fails.
bool has_content(const std::string& state) { return state != "null" && state != "{}"; }

std::string again_after(double pause) {
  return pause == 0 ? ", trying again" : ", trying again in " + std::to_string(std::lround(pause / 1000)) + " s";
}

std::string shorten(std::string text) {
  if (text.size() <= kMaxLogText) return text;
  size_t end = kMaxLogText;
  while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;  // not in the middle of a character
  text.resize(end);
  return text + " [cut off]";
}

}  // namespace

// ---- one UI -------------------------------------------------------------------------------------------------------

Session::Instance::Instance(Session& s, std::shared_ptr<const Package> p, bool b)
    : session(s), package(std::move(p)), builtin(b), serial(++s.serial_) {}

void Session::Instance::surface_loading() { session.on_loading(*this); }
void Session::Instance::surface_message(std::string text) { session.on_message(*this, std::move(text)); }
void Session::Instance::surface_lost(Loss loss, std::string why) { session.on_lost(*this, loss, why); }

// ---- requests -----------------------------------------------------------------------------------------------------

Session::Session(SessionHost& host, DataStore& store, Library& library, Config config)
    : host_(host), store_(store), library_(library), config_(std::move(config)) {}

Session::~Session() = default;

void Session::launch() {
  Turn turn(*this);
  jobs_.push_back({Job::Kind::kLaunch, "", "", nullptr});
}

void Session::push(std::string path, Done done) {
  Turn turn(*this);
  jobs_.push_back({Job::Kind::kPush, std::move(path), "", std::move(done)});
}

bool Session::rollback(std::string why, Done done) {
  Turn turn(*this);
  // A push that hasn't finished may still become the UI to go back from.
  if (!library_.can_go_back() && !swap_ && jobs_.empty()) return false;
  jobs_.push_back({Job::Kind::kBack, "", std::move(why), std::move(done)});
  return true;
}

void Session::reset(std::string why, Done done) {
  Turn turn(*this);
  jobs_.push_back({Job::Kind::kReset, "", std::move(why), std::move(done)});
}

void Session::rescue() {
  Turn turn(*this);
  const double now = host_.now();
  const bool twice = now - last_rescue_ < kTwiceMs;
  last_rescue_ = now;

  if (swap_ && (swap_->job.kind == Job::Kind::kReset || (swap_->job.kind == Job::Kind::kBack && !twice))) return;
  // Someone is in trouble. Whatever is going on has to wait for the next request.
  const char* why = "the reserved key was pressed";
  if (swap_) abandon(why);
  for (Job& job : std::exchange(jobs_, {})) {
    Swap swap;
    swap.began = now;
    swap.job = std::move(job);
    refuse(std::move(swap), why);
  }
  builtin_failures_ = 0;
  jobs_.push_back({twice ? Job::Kind::kReset : Job::Kind::kBack, "", why, nullptr});
}

void Session::close() {
  if (live_runs() && live_->missed == 0) library_.mark_good();
  closed_ = true;
}

// ---- turns --------------------------------------------------------------------------------------------------------

void Session::end_turn() {
  ++turns_;  // what happens here is still part of this turn
  while (!closed_ && !swap_ && !jobs_.empty()) {
    Job job = std::move(jobs_.front());
    jobs_.pop_front();
    begin(std::move(job));
  }
  // What a UI was asked for goes with it.
  for (size_t i = 0; i < requests_.size();) {
    if (live_runs() && live_->serial == requests_[i].instance) {
      ++i;
      continue;
    }
    const auto fail = std::move(requests_[i].fail);
    requests_.erase(requests_.begin() + static_cast<std::ptrdiff_t>(i));
    fail("the UI was replaced meanwhile");
  }
  if (live_runs()) {
    const bool wanted = visible_ || std::any_of(requests_.begin(), requests_.end(), [](const Request& r) { return r.needs_frames; });
    if (wanted && !live_->awake) wake(*live_);
    if (!wanted && live_->awake) sleep(*live_);
  }
  trash_.clear();
  double next = std::min({leaving_until_, standby_until_, good_at_, next_ping_, swap_ ? swap_->deadline.at : retry_at_});
  for (const Request& r : requests_) next = std::min(next, r.deadline.at);
  if (!closed_) host_.set_alarm(next);
  --turns_;
}

void Session::trash(Owned& instance) {
  if (instance && instance->serial == asked_through_) asked_at_ = kNever;  // its answer won't come any more
  if (instance && instance->surface->in_browser() && !is_gone(*instance)) leftovers_ = true;
  if (instance) trash_.push_back(std::move(instance));
  instance.reset();
}

void Session::tick() {
  Turn turn(*this);
  const double now = host_.now();

  if (swap_ && swap_->deadline.over(now)) next_is_late();
  if (retry_ && !swap_ && now >= retry_at_) {
    retry_at_ = kNever;
    jobs_.push_front(*std::exchange(retry_, std::nullopt));
  }
  if (now >= next_ping_) watch_live();
  if (now >= good_at_) {
    if (live_runs() && live_->missed == 0) {
      good_at_ = kNever;
      if (live_->builtin) builtin_failures_ = 0;
      library_.mark_good();
    } else {
      good_at_ = now + kPingMs;
    }
  }
  if (now >= leaving_until_) settle();
  if (now >= standby_until_) {
    standby_until_ = kNever;
    trash(standby_);
  }
  for (size_t i = 0; i < requests_.size();) {
    if (!requests_[i].deadline.over(now)) {
      ++i;
      continue;
    }
    const auto fail = std::move(requests_[i].fail);
    requests_.erase(requests_.begin() + static_cast<std::ptrdiff_t>(i));
    fail("the UI didn't answer in time: its script is stuck, or very busy");
  }
}

// ---- a swap, from the start ---------------------------------------------------------------------------------------

void Session::begin(Job job) {
  Swap s;
  s.began = host_.now();
  s.job = std::move(job);
  const auto kind = s.job.kind;
  std::string error;

  if (kind == Job::Kind::kPush) {
    s.package = Package::read(path_from_utf8(s.job.path), error);
    if (s.package) error = config_.contract->missing_for(*s.package);
    if (!error.empty()) return refuse(std::move(s), error);
    s.ask_live = live_runs();
    s.state_reset = live_ && !s.ask_live;
  } else if (kind == Job::Kind::kRestart) {
    s.package = live_->package;
    s.builtin = live_->builtin;
    s.state = live_->state;
  } else {
    std::string id;  // empty: the built-in UI
    if (kind == Job::Kind::kLaunch && !config_.fresh) id = library_.choose_first();
    if (kind == Job::Kind::kBack && library_.can_go_back()) id = library_.previous();
    if (kind == Job::Kind::kBack) {
      // It may still be there: only just covered, or asleep.
      Owned* const old = leaving_ && keep_leaving_ && leaving_->key() == id ? &leaving_ : standby_ && standby_->key() == id ? &standby_ : nullptr;
      if (old) {
        (old == &leaving_ ? leaving_until_ : standby_until_) = kNever;
        swap_ = std::move(s);
        return bring_back(std::move(*old));
      }
    }
    s.builtin = id.empty();
    s.package = s.builtin ? Package::read(path_from_utf8(config_.builtin_ui), error) : library_.open(id, error);
    if (s.package) error = config_.contract->missing_for(*s.package);
    if (!error.empty()) {
      if (s.builtin) {
        write_log("error", "the built-in UI can't be used: " + error);
        host_.emit({EventType::kRejected, 0, "", to_json(Json::object().set("reason", "the built-in UI can't be used: " + error))});
        s.package = nullptr;
        return refuse(std::move(s), "the built-in UI can't be used: " + error);
      }
      write_log("warn", "the UI " + id + " can't come back: " + error);
      library_.mark_bad(id, error);
      jobs_.push_front(std::move(s.job));  // picks the one before
      return;
    }
    if (kind == Job::Kind::kBack)
      if (const auto it = states_.find(id); it != states_.end()) s.state = it->second;
  }
  if (s.job.without_state) {
    s.ask_live = false;
    s.state = "null";
    s.state_reset = true;
  }
  swap_ = std::move(s);
  create_next();
}

void Session::create_next() {
  Swap& s = *swap_;
  s.next = std::make_unique<Instance>(*this, s.package, s.builtin);
  s.next->surface = host_.create_surface(s.package, *s.next);
  // If the UI on screen uses the same browser, we hear of it when that hangs. So on a busy PC the new one can take its time.
  const bool watched = s.next->surface->in_browser() && live_runs() && live_->surface->in_browser();
  s.deadline.start(host_.now(), watched ? kCreateMs : host_.start_limit());
  if (live_runs()) ask_browser(*live_);
}

// The old UI still exists, so it only has to learn what it missed and paint again.
void Session::bring_back(Owned old) {
  Swap& s = *swap_;
  s.woken = true;
  s.next = std::move(old);
  s.package = s.next->package;
  s.builtin = s.next->builtin;
  s.next->phase = Phase::kPainting;
  ask_browser(*s.next);  // if it doesn't wake up, we want to know why
  s.deadline.start(host_.now(), kWakeMs);
  wake(*s.next);
  s.next->surface->after_paint([this, serial = s.next->serial] {
    Turn turn(*this);
    if (swap_ && swap_->next && swap_->next->serial == serial) present();
  });
}

void Session::on_loading(Instance& who) {
  Turn turn(*this);
  if (!swap_ || swap_->next.get() != &who || who.phase != Phase::kCreating) return;
  who.phase = Phase::kLoading;
  who.began = host_.now();
  swap_->deadline.start(who.began, kHelloMs);
  ask_browser(who);
}

void Session::start_next(std::string state) {
  Swap& s = *swap_;
  Instance& next = *s.next;
  const std::string missing = store_.never_set();
  if (!missing.empty()) write_log("warn", "the app hasn't set all its data yet: " + missing);

  // The copy of the data and the changes before it belong to the same moment. From here on both UIs get everything.
  const auto update = store_.update(true);
  send_changes(update.changes, update.version);
  next.synced = true;
  next.version = update.version;
  next.state = std::move(state);
  next.phase = Phase::kMounting;
  s.deadline.start(host_.now(), kMountMs);

  const auto kind = s.job.kind;
  const char* reason = kind == Job::Kind::kPush ? "swap" : kind == Job::Kind::kBack || kind == Job::Kind::kReset ? "rollback" : "launch";
  next.surface->send_streams();
  next.surface->send(R"({"t":"start","data":)" + update.snapshot + R"(,"state":)" + next.state + R"(,"reason":")" + reason + "\"}");
}

void Session::present() {
  Swap s = std::move(*swap_);
  swap_.reset();
  settle();
  const bool old_runs = live_runs();

  retry_.reset();
  retry_at_ = kNever;

  Owned old = std::move(live_);
  live_ = std::move(s.next);
  Instance& now_live = *live_;
  host_.show(*now_live.surface, old ? old->surface.get() : nullptr);
  now_live.phase = Phase::kLive;
  now_live.surface->send(R"({"t":"shown"})");

  const auto kind = s.job.kind;
  const bool back = kind == Job::Kind::kBack || kind == Job::Kind::kReset;
  const double now = host_.now();
  const std::string old_name = old ? old->package->id() : std::string();
  if (old) {
    keep_leaving_ = kind == Job::Kind::kPush && old_runs && old->key() != now_live.key();
    old->phase = Phase::kLeaving;
    old->synced = false;
    leaving_ = std::move(old);
    leaving_until_ = now + kSettleMs;
  }
  live_failed_ = false;
  live_failure_.clear();
  now_live.missed = 0;
  now_live.ping_open = false;
  library_.shown(now_live.builtin ? nullptr : now_live.package.get(), back || (kind == Job::Kind::kLaunch && now_live.builtin));
  std::erase_if(states_, [&](const auto& entry) {
    return !entry.first.empty() && !library_.find(entry.first);
  });

  next_ping_ = visible_ ? now : kNever;
  good_at_ = visible_ ? now + kGoodMs : kNever;

  Outcome outcome;
  outcome.swapped = true;
  outcome.reason = s.job.why;
  outcome.package = now_live.package->id();
  outcome.ms = std::round((now - s.began) * 10) / 10;
  outcome.state_reset = s.state_reset;
  outcome.log = std::move(s.log);

  Json details = Json::object();
  details.set("name", now_live.package->name());
  if (back) {
    details.set("reason", s.job.why).set("from", old_name);
    write_log("warn", "back to the UI \"" + now_live.package->name() + "\": " + s.job.why);
  } else {
    details.set("reason", kind == Job::Kind::kPush ? "swap" : kind == Job::Kind::kLaunch ? "launch" : "restart");
    details.set("stateReset", s.state_reset);
  }
  details.set("ms", outcome.ms);
  host_.emit({back ? EventType::kRolledBack : EventType::kSwapped, 0, outcome.package, to_json(details)});
  if (s.job.done) s.job.done(outcome);

  release_held(now_live);
}

// The covered UI has been covered for a moment. Now it can go to sleep, or away.
void Session::settle() {
  leaving_until_ = kNever;
  if (!leaving_) return;
  if (!keep_leaving_) return trash(leaving_);
  trash(standby_);
  standby_ = std::move(leaving_);
  standby_->phase = Phase::kStandby;
  sleep(*standby_);
  standby_until_ = host_.now() + kStandbyMs;
}

// ---- failures -----------------------------------------------------------------------------------------------------

void Session::next_is_late() {
  const Instance& next = *swap_->next;
  const bool in_browser = next.surface->in_browser();
  if (next.phase == Phase::kCreating) {
    // Its script hasn't even begun. If the UI on screen is fine in the same browser, it's only this one surface.
    const bool browser_works = live_runs() && live_->surface->in_browser() && !browser_hangs();
    if (!in_browser || browser_works) return next_failed("its surface didn't start");
    return start_over("the browser process hangs, because no surface starts any more", true);
  }
  if (next.phase == Phase::kAsking) {
    write_log("warn", "the old UI didn't hand over its view state in time");
    swap_->state_reset = true;
    return start_next("null");
  }
  if (in_browser && browser_hangs()) return start_over(kHangs, true);
  if (next.phase == Phase::kLoading)
    return next_failed(next.load_error.empty() ? "it didn't say hello within 5 s: its script didn't load, or never got to the end"
                                               : "its script failed while loading: " + next.load_error);
  if (next.phase == Phase::kMounting) return next_failed("it didn't mount within 3 s: its script is stuck, or waits for something");
  next_failed("it mounted, but never drew a frame");
}

void Session::failed(Instance& who, const std::string& why) {
  if (swap_ && swap_->next.get() == &who) return next_failed(why);
  if (live_.get() == &who) return live_failed(why);
  // Nobody sees the others. They just won't be there any more.
  if (leaving_.get() == &who) keep_leaving_ = false;
  if (standby_.get() == &who) {
    standby_until_ = kNever;
    trash(standby_);
  }
}

void Session::next_failed(const std::string& why) {
  Swap& s = *swap_;
  const std::string name = "\"" + s.package->name() + "\"";

  if (has_content(s.next->state) && !s.job.without_state && !s.woken) {
    write_log("warn", "the UI " + name + " failed with the old view state, trying again without it: " + why);
    s.job.without_state = true;
    s.state_reset = true;
    s.ask_live = false;
    s.state = "null";
    trash(s.next);
    return create_next();
  }

  Swap over = std::move(*swap_);
  swap_.reset();
  const bool began = over.next->phase != Phase::kCreating;
  trash(over.next);
  const auto kind = over.job.kind;
  if (kind == Job::Kind::kPush) {
    refuse(std::move(over), why);
    if (live_failed_) jobs_.push_front({Job::Kind::kBack, "", live_failure_, nullptr});
    return;
  }
  if (!began) {
    // It can't be the UI's fault, so nobody is marked as bad for it.
    const double pause = pause_before_retry();
    write_log("warn", "the UI " + name + " couldn't start" + again_after(pause) + ": " + why);
    return try_again(std::move(over), why, pause);
  }
  if (over.woken) {
    // It's gone now, so the next attempt loads its package.
    write_log("warn", "the UI " + name + " didn't wake up, loading it again: " + why);
    jobs_.push_front(std::move(over.job));
    return;
  }
  if (!over.builtin) {
    // Take the one before it.
    library_.mark_bad(over.package->id(), why);
    write_log("error", "the UI " + name + " didn't start: " + why);
    if (kind == Job::Kind::kLaunch)
      host_.emit({EventType::kRejected, 0, over.package->id(), to_json(Json::object().set("reason", why))});
    if (kind == Job::Kind::kRestart) over.job = {Job::Kind::kBack, "", why, nullptr};
    over.job.without_state = false;
    jobs_.push_front(std::move(over.job));
    return;
  }
  if (++builtin_failures_ < kMaxTries) {
    write_log("error", "the built-in UI didn't start, trying again: " + why);
    jobs_.push_front(std::move(over.job));
    return;
  }
  refuse(std::move(over), "the built-in UI doesn't start: " + why);
}

void Session::live_failed(const std::string& why) {
  if (live_failed_) return;
  live_failed_ = true;
  live_failure_ = why;
  live_->synced = false;
  next_ping_ = good_at_ = kNever;
  write_log("error", "the UI \"" + live_->package->name() + "\" failed: " + why);
  if (!live_->builtin) {
    library_.mark_bad(live_->package->id(), why);
  } else if (++builtin_failures_ >= kMaxTries) {
    write_log("error", "the built-in UI keeps failing, so it isn't loaded again");
    stop(*live_);  // it may be stuck, and would keep the PC busy for nothing
    return;
  }

  if (swap_) {
    // Its successor is on the way already. If that one works out, all is well.
    if (swap_->next->phase == Phase::kAsking) {
      swap_->state_reset = true;
      start_next("null");
    }
    return;
  }
  jobs_.push_front({Job::Kind::kBack, "", why, nullptr});
}

void Session::refuse(Swap swap, const std::string& why) {
  if (swap.package || swap.job.kind == Job::Kind::kPush) {
    const std::string id = swap.package ? swap.package->id() : std::string();
    const std::string name = swap.package ? "\"" + swap.package->name() + "\"" : swap.job.path;
    write_log("error", "the UI " + name + " was refused: " + why);
    host_.emit({EventType::kRejected, 0, id, to_json(Json::object().set("reason", why))});
  }
  if (!swap.job.done) return;
  Outcome outcome;
  outcome.reason = why;
  outcome.package = live_ ? live_->package->id() : std::string();
  outcome.ms = std::round((host_.now() - swap.began) * 10) / 10;
  outcome.log = std::move(swap.log);
  swap.job.done(outcome);
}

void Session::abandon(const std::string& why) {
  Swap over = std::move(*swap_);
  swap_.reset();
  trash(over.next);
  if (over.job.kind != Job::Kind::kPush) over.package = nullptr;  // not the UI's fault: only tell who asked
  refuse(std::move(over), why);
}

void Session::on_lost(Instance& who, Loss loss, const std::string& why) {
  Turn turn(*this);
  if (is_gone(who)) return;  // another one has told it already
  if (loss == Loss::kBrowser) return start_over(why, false);
  stop(who);  // it may still be at work
  if (loss == Loss::kEngine && host_.give_up_engine() && swap_ && swap_->next.get() == &who) {
    // No fault of this UI, so the same swap goes on with a browser.
    write_log("warn", why + ", so a web view draws the UI");
    trash(swap_->next);
    return create_next();
  }
  failed(who, why);
}

// The browser process ended and took every UI in it along. Or it hangs, and then it has to end. The UIs load again as if
// nothing had happened, except for the one that made it hang.
void Session::start_over(const std::string& why, bool hangs) {
  const auto in_browser = [](const Owned& ui) { return ui && ui->surface->in_browser(); };
  const bool live_ran = live_runs() && in_browser(live_);
  // The newest UI is the likely reason, unless the trouble was there before its script.
  const bool next_did_it = hangs && swap_ && !swap_->woken && in_browser(swap_->next) && swap_->next->began != kNever &&
                           swap_->next->began <= trouble_since();
  const bool live_did_it = hangs && !swap_ && live_ran && !leftovers_;

  if (hangs) host_.end_browser();
  lost_serial_ = serial_;
  asked_at_ = kNever;
  slow_until_ = -kNever;
  if (in_browser(leaving_)) {
    leaving_until_ = kNever;
    trash(leaving_);
  }
  if (in_browser(standby_)) {
    standby_until_ = kNever;
    trash(standby_);
  }
  if (in_browser(live_)) {
    live_->synced = false;
    next_ping_ = good_at_ = kNever;
  }
  leftovers_ = false;
  if (live_did_it) return live_failed(why);

  const double pause = next_did_it ? 0 : pause_before_retry();
  write_log("warn", (hangs ? "the browser process didn't answer any more and had to be ended" : why) + again_after(pause));
  if (next_did_it) {
    swap_->job.without_state = true;  // once is enough
    next_failed(why);
  } else if (swap_ && (in_browser(swap_->next) || in_browser(live_))) {
    Swap over = std::move(*swap_);
    swap_.reset();
    trash(over.next);
    try_again(std::move(over), why, pause);
  }

  // The one that was on screen, unless it was about to go anyway.
  const auto goes_back = [](const Job& job) { return job.kind == Job::Kind::kBack || job.kind == Job::Kind::kReset; };
  if (!live_ran || (!jobs_.empty() && goes_back(jobs_.front())) || (retry_ && goes_back(*retry_))) return;
  Swap again;
  again.began = host_.now();
  again.job = {Job::Kind::kRestart, "", "", nullptr};
  again.package = live_->package;
  try_again(std::move(again), why, pause);
}

// After trouble that isn't a UI's fault: how long to wait before the next try. Not at all for the first few in a minute.
double Session::pause_before_retry() {
  const double now = host_.now();
  if (now - last_retry_ > 60000) retries_ = 0;
  last_retry_ = now;
  const int more = ++retries_ - kMaxTries;
  return more <= 0 ? 0 : std::min(kLongestPauseMs, 1000.0 * (1 << std::min(more - 1, 10)));
}

// Another go at something that failed through no fault of a UI. While nothing is on screen this never ends: without a UI
// the app is of no use, and the trouble may be over at any time.
void Session::try_again(Swap over, const std::string& why, double pause) {
  if (pause == 0) return jobs_.push_front(std::move(over.job));
  // Whoever sent a UI wants an answer now, not some time.
  const bool later = over.job.kind != Job::Kind::kPush && !live_runs();
  if (later) {
    retry_ = over.job;
    retry_->done = nullptr;
    retry_at_ = host_.now() + pause;
  }
  if (!later || over.job.done || retries_ == kMaxTries + 1) refuse(std::move(over), why);  // tells the app, but only once
}

// Ends a UI's script, while its picture may still be needed.
void Session::stop(Instance& who) {
  who.surface->stop();
  if (who.serial == asked_through_) asked_at_ = kNever;
}

// ---- messages from a UI -------------------------------------------------------------------------------------------

void Session::on_message(Instance& who, std::string text) {
  Turn turn(*this);
  const double now = host_.now();
  if (who.meter.add(text.size(), now)) {
    // Even ignoring its messages would take all of this thread's time, and the previous UI couldn't come back.
    stop(who);
    return failed(who, "it flooded the app with messages");
  }

  const bool starting = swap_ && swap_->next.get() == &who;
  // The user may have clicked something just before the UI was covered. Otherwise it has no say any more.
  const bool leaving = leaving_.get() == &who && keep_leaving_;
  if (!starting && !leaving && (live_.get() != &who || !live_runs())) return;
  if (text.size() > kMaxMessage)
    return write_log("error", "it sent a message of " + std::to_string(text.size() >> 20) + " MB, which was ignored", &who);

  Json m;
  std::string why;
  if (!parse_json(text, m, &why) || !m.is_object())
    return write_log("error", "it sent something that isn't a message: " + (why.empty() ? "not an object" : why), &who);

  const std::string type = m.text("t");
  if (leaving && type != "call") return;
  if (type == "pong") {
    if (m.num("n") == who.ping) {
      who.ping_open = false;
      who.missed = 0;
    }
  } else if (type == "call") {
    on_call(who, m);
  } else if (type == "state") {
    on_state(who, m);
  } else if (type == "log") {
    const std::string level = m.text("l");
    write_log(level == "error" || level == "warn" ? level.c_str() : "info", m.text("m"), &who);
  } else if (type == "fatal") {
    failed(who, "it gave up: " + shorten(m.text("m", "without saying why")));
  } else if (type == "blank") {
    failed(who, "it went blank");
  } else if (type == "_warn") {
    write_log("warn", m.text("m"), &who);
  } else if (!starting) {
    return;
  } else if (type == "_error") {
    // Comes from the surface, not from the UI: until hello, the UI can't report errors itself.
    if (who.phase != Phase::kLoading) return;
    write_log("error", m.text("m"), &who);
    if (who.load_error.empty()) {
      who.load_error = shorten(m.text("m"));
      if (now + kLoadErrorMs < swap_->deadline.at) swap_->deadline.start(now, kLoadErrorMs);
    }
  } else if (type == "hello") {
    if (who.phase != Phase::kLoading) return;
    if (m.num("v") != 1) return failed(who, "it was built for another version of the runtime");
    if (!swap_->ask_live || !live_runs()) return start_next(swap_->state);
    who.phase = Phase::kAsking;
    swap_->deadline.start(now, kStateMs);
    live_->surface->send(R"({"t":"keep"})");
  } else if (type == "mounted") {
    if (who.phase != Phase::kMounting) return;
    if (!(m.num("marks") >= 1)) return failed(who, "it mounted, but shows nothing");
    who.phase = Phase::kPainting;
    swap_->deadline.start(now, kPaintMs);
    who.surface->after_paint([this, serial = who.serial] {
      Turn inner(*this);
      if (swap_ && swap_->next && swap_->next->serial == serial) present();
    });
  }
}

void Session::on_state(Instance& who, const Json& message) {
  if (&who != live_.get()) return;
  const Json* value = message.find("v");
  const std::string state = value ? to_json(*value) : "null";
  states_[who.key()] = who.state = state;
  if (swap_ && swap_->next->phase == Phase::kAsking) start_next(state);
  for (const auto& request : std::exchange(state_requests_, {}))
    if (fulfil(request.number)) request.done(state, "");
}

void Session::on_call(Instance& who, const Json& message) {
  const std::string name = message.text("m");
  const Json* id = message.find("id");
  if (id && !id->is_number() && !(id->is_string() && id->string().size() <= 100))
    return write_log("warn", "it made a call with a bad id", &who);
  const auto deny = [&](const std::string& why) {
    write_log("warn", why, &who);
    if (id) who.surface->send(R"({"t":"fail","id":)" + to_json(*id) + R"(,"e":)" + string_json(why) + "}");
  };

  const Contract::Command* command = config_.contract->find_command(name);
  if (!command) return deny("it called '" + shorten(name) + "', which the app doesn't have");
  const Json* given = message.find("a");
  Json args = given ? *given : Json::array();
  std::string why;
  if (!config_.contract->check_call(*command, args, why)) return deny("it made a wrong call: " + shorten(why));

  Event event{EventType::kCall, 0, name, to_json(args)};
  if (command->returns && id) {
    if (who.open_calls >= kMaxOpenCalls) return deny("too many commands are waiting for an answer");
    ++who.open_calls;
    std::lock_guard lock(calls_mutex_);
    event.call_id = ++next_call_;
    calls_[event.call_id] = {who.serial, *id, command};
  } else if (id) {
    who.surface->send(R"({"t":"ret","id":)" + to_json(*id) + R"(,"v":null})");  // nobody will answer this one
  }

  if (who.phase == Phase::kLive || who.phase == Phase::kLeaving) return host_.emit(std::move(event));
  // It isn't on screen yet, and may never be. What it only wants done can wait, so that a UI that is refused, or
  // started twice, changes nothing. A question can't wait, and the commands before it have to come first.
  who.held.push_back(std::move(event));
  if (who.held.back().call_id) return release_held(who);
  if (who.held.size() > kMaxHeldCalls) failed(who, "it called too many commands while starting");
}

void Session::release_held(Instance& who) {
  for (Event& event : std::exchange(who.held, {})) host_.emit(std::move(event));
}

bool Session::reply(uint64_t call_id, const Json& value, std::string& error) { return answer(call_id, &value, {}, error); }

bool Session::fail(uint64_t call_id, std::string_view message, std::string& error) { return answer(call_id, nullptr, message, error); }

bool Session::answer(uint64_t call_id, const Json* value, std::string_view message, std::string& error) {
  std::lock_guard lock(calls_mutex_);
  const auto it = calls_.find(call_id);
  if (it == calls_.end()) {
    error = "no command waits for an answer under the id " + std::to_string(call_id);
    return false;
  }
  Call& call = it->second;
  if (value && config_.check_data && !config_.contract->check(*call.command->returns, *value, "the answer of " + call.command->name + "()", error))
    return false;
  std::string text = R"({"t":")" + std::string(value ? "ret" : "fail") + R"(","id":)" + to_json(call.id);
  text += value ? R"(,"v":)" + to_json(*value) : R"(,"e":)" + string_json(message);
  answers_.push_back({std::move(call), text + "}"});
  calls_.erase(it);
  return true;
}

void Session::flush_answers() {
  Turn turn(*this);
  std::vector<Answer> answers;
  {
    std::lock_guard lock(calls_mutex_);
    answers.swap(answers_);
  }
  if (answers.empty()) return;
  flush();  // what the app changed before it answered should be there when the answer arrives
  for (const Answer& a : answers) {
    Instance* who = live_ && live_->serial == a.call.instance                          ? live_.get()
                    : swap_ && swap_->next && swap_->next->serial == a.call.instance ? swap_->next.get()
                                                                                       : nullptr;
    if (!who) continue;  // the UI that asked is gone
    --who->open_calls;
    who->surface->send(a.message);
  }
}

uint64_t Session::expect(double ms, bool needs_frames, std::function<void(std::string error)> fail) {
  Deadline deadline;
  deadline.start(host_.now(), ms);
  requests_.push_back({++request_number_, live_->serial, deadline, needs_frames, std::move(fail)});
  if (needs_frames && !live_->awake) wake(*live_);
  return request_number_;
}

// False if the request has failed already.
bool Session::fulfil(uint64_t number) {
  return std::erase_if(requests_, [number](const Request& r) { return r.number == number; }) > 0;
}

void Session::ask_state(std::function<void(std::string json, std::string error)> done) {
  Turn turn(*this);
  if (!live_runs()) return done("", "no UI is running");
  const uint64_t number = expect(kAnswerMs, false, [done](std::string error) { done("", std::move(error)); });
  state_requests_.push_back({number, std::move(done)});
  live_->surface->send(R"({"t":"keep"})");
}

void Session::capture(const std::string& path, std::function<void(std::string error)> done) {
  Turn turn(*this);
  if (!live_runs()) return done("no UI is running");
  const uint64_t number = expect(kCaptureMs, true, done);
  // A UI that was asleep has to paint what it missed.
  live_->surface->after_paint([this, number, path, done = std::move(done)] {
    Turn inner(*this);
    const bool wanted = std::any_of(requests_.begin(), requests_.end(), [&](const Request& r) { return r.number == number; });
    if (!wanted) return;
    live_->surface->capture(path, [this, number, done](std::string error) {
      Turn last(*this);
      if (fulfil(number)) done(std::move(error));
    });
  });
}

void Session::measure(double ms, std::function<void(std::vector<double> frames, std::string error)> done) {
  Turn turn(*this);
  if (!live_runs()) return done({}, "no UI is running");
  const uint64_t number = expect(ms + kCaptureMs, true, [done](std::string error) { done({}, std::move(error)); });
  live_->surface->measure(ms, [this, number, done = std::move(done)](std::vector<double> frames, std::string error) {
    Turn inner(*this);
    if (fulfil(number)) done(std::move(frames), std::move(error));
  });
}

// ---- the live UI --------------------------------------------------------------------------------------------------

void Session::watch_live() {
  if (!live_runs() || !visible_) {
    next_ping_ = kNever;
    return;
  }
  const double now = host_.now();
  // If this tick is late, the app's own thread was busy, and the answers may be waiting right behind it. But not twice in
  // a row: then it may be the UI that keeps the thread busy.
  const bool behind = now - next_ping_ > kPingMs / 2;
  const bool late = behind && !was_behind_;
  was_behind_ = behind;
  if (!late && now - asked_at_ >= kHungMs) {
    start_over(kHangs, true);
    if (!live_runs() || next_ping_ > now) return;
  }
  if (live_->ping_open && !late && ++live_->missed >= kMaxMissed)
    return browser_hangs() && live_->surface->in_browser() ? start_over(kHangs, true) : live_failed("it didn't answer for 3 s: its script is stuck");
  live_->ping_open = true;
  live_->surface->send(R"({"t":"ping","n":)" + std::to_string(++live_->ping) + "}");
  // The browser may be in use by the new UI only.
  const bool ask_through_next = swap_ && swap_->next->began != kNever && !live_->surface->in_browser();
  ask_browser(ask_through_next ? *swap_->next : *live_);
  next_ping_ = now + kPingMs;
}

// A UI can keep the browser process so busy that no other one gets through. Then it isn't enough to replace the UI.
void Session::ask_browser(Instance& through) {
  if (asked_at_ != kNever || !through.surface->in_browser()) return;
  asked_at_ = host_.now();
  asked_through_ = through.serial;
  through.surface->ask_browser([this, asked = asked_at_] {
    if (asked != asked_at_) return;
    const double now = host_.now();
    if (now - asked >= kSlowMs) {
      slow_since_ = asked;
      slow_until_ = now + kHungMs;
    }
    asked_at_ = kNever;
    leftovers_ = false;
  });
}

// Since when the browser has been too busy to answer, or kNever if it's fine.
double Session::trouble_since() const {
  const double now = host_.now();
  return now - asked_at_ >= kSlowMs ? asked_at_ : now < slow_until_ ? slow_since_ : kNever;
}

void Session::set_visible(bool visible) {
  Turn turn(*this);
  if (visible_ == visible) return;
  visible_ = visible;
  if (!live_runs()) return;
  live_->missed = 0;
  live_->ping_open = false;
  next_ping_ = visible ? host_.now() : kNever;
  good_at_ = visible ? host_.now() + kGoodMs : kNever;
}

// Asleep, a UI gets no data either. It catches up when it wakes.
void Session::sleep(Instance& who) {
  who.awake = who.synced = false;
  who.surface->set_awake(false);
}

void Session::wake(Instance& who) {
  who.awake = true;
  who.surface->set_awake(true);
  const auto update = store_.update(false, who.version);
  send_changes(update.changes, update.version);
  if (!update.catch_up.empty()) who.surface->send(update.catch_up);
  who.synced = true;
  who.version = update.version;
}

void Session::flush() {
  const bool heard = (live_ && live_->synced) || (swap_ && swap_->next && swap_->next->synced);
  if (!heard) return;  // the store keeps it
  const auto update = store_.update();
  send_changes(update.changes, update.version);
}

void Session::send_changes(const std::string& changes, uint64_t version) {
  for (Instance* who : {live_.get(), swap_ ? swap_->next.get() : nullptr}) {
    if (!who || !who->synced) continue;
    if (!changes.empty()) who->surface->send(changes);
    who->version = version;
  }
}

// ---- for the tools ------------------------------------------------------------------------------------------------

void Session::warn(std::string text) {
  Turn turn(*this);
  write_log("warn", std::move(text));
}

void Session::write_log(const char* level, std::string text, const Instance* from) {
  text = shorten(std::move(text));
  if (from && swap_ && swap_->next.get() == from && swap_->log.items().size() < 200)
    swap_->log.push(Json::object().set("l", level).set("m", text));
  host_.emit({EventType::kLog, 0, level, string_json(text)});
  log_.push_back({++log_number_, level, std::move(text), from ? from->package->id() : std::string()});
  if (log_.size() > kMaxLogLines) log_.pop_front();
}

std::string Session::package_file() const {
  if (!live_) return {};
  return live_->builtin ? config_.builtin_ui : path_to_utf8(library_.file(live_->package->id()));
}

Json Session::describe() const {
  const auto entry = [](const std::string& id, const std::string& name, const std::string& created, const char* status, const std::string& reason) {
    Json e = Json::object();
    e.set("id", id).set("name", name).set("created", created).set("status", status);
    if (!reason.empty()) e.set("reason", reason);
    return e;
  };
  Json out = Json::object();
  Json history = Json::array();
  for (const Library::Entry& e : library_.entries()) history.push(entry(e.id, e.name, e.created, status_name(e.status), e.reason));
  if (live_) {
    const Library::Entry* known = live_->builtin ? nullptr : library_.find(live_->package->id());
    out.set("current", entry(live_->package->id(), live_->package->name(), live_->package->created(),
                             live_->builtin ? "builtin" : status_name(known ? known->status : Library::Status::kNew), live_failure_));
  } else {
    out.set("current", Json());
  }
  out.set("history", std::move(history));
  return out;
}

}  // namespace dia
