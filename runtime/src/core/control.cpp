#include "control.h"

#include <algorithm>
#include <cmath>

namespace dia {

namespace {

double rounded(double value, double steps) { return std::round(value * steps) / steps; }

// The value that a share of all values doesn't exceed. The list must be sorted.
double percentile(const std::vector<double>& sorted, double share) {
  if (sorted.empty()) return 0;
  const auto last = static_cast<double>(sorted.size() - 1);
  return sorted[static_cast<size_t>(std::ceil(last * share))];
}

// Relative paths would depend on where the app was started.
bool is_absolute(const std::string& path) { return !path.empty() && path_from_utf8(path).is_absolute(); }

Json outcome_fields(const Outcome& o) {
  Json out = Json::object();
  out.set("package", o.package).set("reason", o.reason).set("ms", o.ms).set("stateReset", o.state_reset).set("log", o.log);
  return out;
}

}  // namespace

Control::Control(ControlHost& host, Session& session, DataStore& store, const Contract& contract, std::string app_id)
    : host_(host), session_(session), store_(store), contract_(contract), app_id_(std::move(app_id)) {}

void Control::handle(std::string_view line, Reply reply) {
  Json request;
  std::string why;
  const bool ok = parse_json(line, request, &why) && request.is_object();
  const Json* id = request.find("id");
  const auto answer = [reply = std::move(reply), id = id ? *id : Json()](bool success, Json fields) {
    Json out = Json::object();
    out.set("id", id).set("ok", success);
    for (JsonMember& m : fields.members()) out.set(m.key, std::move(m.value));
    reply(to_json(out));
  };
  const auto done = [answer](Json fields = Json::object()) { answer(true, std::move(fields)); };
  const auto fail = [answer](const std::string& error) { answer(false, Json::object().set("error", error)); };
  if (!ok) return fail("the request isn't a JSON object" + (why.empty() ? why : ": " + why));

  const std::string op = request.text("op");
  const std::string path = request.text("path");

  if (op == "info") {
    const auto window = host_.window();
    Json out = session_.describe();
    out.set("app", app_id_).set("contract", contract_.json());
    out.set("size", Json::array().push(rounded(window.width, 100)).push(rounded(window.height, 100))).set("scale", window.scale);
    out.set("backend", window.backend);
    return done(std::move(out));
  }

  if (op == "push") {
    if (!is_absolute(path)) return fail("'path' must be the full path of a package");
    return session_.push(path, [done](const Outcome& o) { done(outcome_fields(o).set("result", o.swapped ? "swapped" : "rejected")); });
  }

  if (op == "rollback" || op == "reset") {
    const auto finished = [done, fail](const Outcome& o) { return o.swapped ? done(outcome_fields(o)) : fail(o.reason); };
    if (op == "reset") return session_.reset("asked for through the control pipe", finished);
    if (!session_.rollback("asked for through the control pipe", finished)) fail("there is no earlier UI");
    return;
  }

  if (op == "pull") {
    const auto package = session_.package();
    if (!package) return fail("no UI is running");
    return done(Json::object().set("path", session_.package_file()).set("package", package->id()));
  }

  if (op == "data") {
    // It's text already. Reading it back is the price for one simple way to build answers.
    Json data;
    parse_json(store_.all(), data);
    const std::vector<float> values = host_.stream_values();
    Json streams = Json::object();
    for (const auto& s : contract_.streams()) {
      Json list = Json::array();
      for (size_t i = s.offset; i < s.offset + s.length && i < values.size(); ++i) list.push(rounded(values[i], 1e6));
      streams.set(s.name, std::move(list));
    }
    return done(Json::object().set("data", std::move(data)).set("streams", std::move(streams)));
  }

  if (op == "state")
    return session_.ask_state([done, fail](std::string json, std::string error) {
      if (!error.empty()) return fail(error);
      Json state;
      parse_json(json, state);
      done(Json::object().set("state", std::move(state)));
    });

  if (op == "log") {
    const double since = request.num("since");
    Json lines = Json::array();
    double last = since;
    for (const auto& l : session_.log()) {
      last = static_cast<double>(l.number);
      if (last <= since) continue;
      lines.push(Json::object().set("n", l.number).set("l", l.level).set("m", l.text).set("ui", l.package.empty() ? Json() : Json(l.package)));
    }
    return done(Json::object().set("log", std::move(lines)).set("last", last));
  }

  if (op == "capture") {
    if (!is_absolute(path)) return fail("'path' must be the full path of the picture to write");
    return session_.capture(path, [done, fail, path](std::string error) {
      if (!error.empty()) return fail(error);
      done(Json::object().set("path", path));
    });
  }

  if (op == "perf") {
    // Counting frames makes the UI draw all the time, even if it has nothing to do. So look at the processor first.
    const double ms = std::clamp(request.num("ms", 1000), 100.0, 60000.0);
    const double quiet = ms * 0.6;
    const auto before = host_.usage();
    const double began = host_.now();
    return host_.call_after(quiet, [this, done, fail, before, began, rest = ms - quiet] {
      const auto after = host_.usage();
      Json out = Json::object();
      out.set("cpuPercent", rounded(std::max(after.cpu_ms - before.cpu_ms, 0.0) / std::max(host_.now() - began, 1.0) * 100, 10));
      out.set("memoryMB", rounded(after.memory_mb, 10));
      session_.measure(rest, [done, fail, out](std::vector<double> frames, std::string error) {
        if (!error.empty()) return fail(error);
        double sum = 0;
        for (const double f : frames) sum += f;
        std::sort(frames.begin(), frames.end());
        Json all = Json::object();
        all.set("fps", sum > 0 ? rounded(1000 * static_cast<double>(frames.size()) / sum, 10) : 0.0);
        all.set("frameMsMedian", rounded(percentile(frames, 0.5), 100)).set("frameMsP95", rounded(percentile(frames, 0.95), 100));
        for (const JsonMember& m : out.members()) all.set(m.key, m.value);
        done(std::move(all));
      });
    });
  }

  fail("unknown op '" + op + "'");
}

}  // namespace dia
