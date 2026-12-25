#include "Agent.h"

namespace {
constexpr uint32_t kPostMs = 1000;         // két küldés között; lemaradásnál ennyi idő alatt megy egy teli köteg
constexpr uint32_t kRetryMs = 2000;
constexpr uint32_t kBusyMs = 10000;        // 429 után
constexpr uint32_t kRejectedMs = 60000;    // 401 és 403 után
constexpr uint32_t kSilenceMs = 60000;     // ennyi után számít elveszettnek a szerver
constexpr uint32_t kHelpMs = 10000;        // plusz legfeljebb 20 mp véletlen, hogy ne egyszerre kérdezzenek
constexpr uint32_t kPausedMs = 300000;
}  // namespace

Agent::Agent(DeviceConfig& config, Telemetry& telemetry, const Identity& me, const std::string& version,
             const std::string& bootId)
    : config_(config), telemetry_(telemetry), me_(me), version_(version), bootId_(bootId) {
  if (config_.failedRev()) telemetry_.event(0, "config_reverted", "\"rev\":%lu", (unsigned long)config_.failedRev());
}

std::string Agent::hello() const {
  const Settings& s = config_.active();
  JsonDocument json;
  json["uuid"] = me_.uuid;
  json["mac"] = me_.mac;
  json["fw"] = version_;
  if (me_.keyed()) json["proof"] = provision::proof(me_, bootId_);
  JsonObject cfg = json["cfg"].to<JsonObject>();
  cfg["rev"] = s.rev;
  cfg["hostname"] = s.hostname;
  cfg["ssid"] = s.ssid;
  cfg["ssid2"] = s.ssid2;
  cfg["ip"] = s.ip;
  cfg["mask"] = s.mask;
  cfg["gateway"] = s.gateway;
  cfg["dns"] = s.dns;
  cfg["host"] = s.host;
  cfg["port"] = s.port;
  std::string out;
  serializeJson(json, out);
  return out;
}

bool Agent::postDue(uint64_t now) {
  return now >= nextPost_ && !config_.active().token.empty() && !config_.active().host.empty() &&
         (helloDue_ || !telemetry_.empty());
}

std::string Agent::body(uint64_t now) {
  helloSent_ = helloDue_;
  return telemetry_.batch(bootId_, now, helloDue_ ? hello() : "");
}

bool Agent::answered(uint64_t now, int status, const std::string& reply) {
  if (status > 0) lastContact_ = now;
  if (status != 200) telemetry_.failed();
  JsonDocument json;
  bool readable = !deserializeJson(json, reply);
  rejected_ = status == 401 || status == 403;
  if (rejected_) {
    std::string why = readable && json["reason"].is<const char*>() ? json["reason"].as<std::string>() : "";
    // szünetben és letiltva nincs mit kérni: csak várunk
    trouble_ = why == "bad_token" || why == "expired" || why == "ip_mismatch" ? why : "";
    nextPost_ = now + kRejectedMs;
    return false;
  }
  if (status != 200) {
    if (status == 400) telemetry_.settle();  // hibás köteg: újraküldve is az lenne
    if (status == 413) telemetry_.shrink();
    nextPost_ = now + (status == 429 ? kBusyMs : kRetryMs);
    return false;
  }
  telemetry_.settle();
  trouble_.clear();
  movedAt_ = 0;
  nextPost_ = now + kPostMs;
  if (helloSent_) {
    helloDue_ = helloSent_ = false;
    config_.confirm();
    confirmed_ = true;
  }
  if (!readable || held_) return false;
  JsonObjectConst box = json["config"];
  std::string plain;
  if (!box.isNull() && provision::open(me_, "", box, plain)) return config_.accept(box["rev"], plain);
  Offer offer;
  if (provision::readOffer(me_, json["update"], offer)) offer_ = offer;
  return false;
}

std::string Agent::reason(uint64_t now) const {
  if (config_.active().token.empty()) return "no_config";
  if (!trouble_.empty()) return trouble_;
  return now - lastContact_ > kSilenceMs ? "no_server" : "";
}

bool Agent::helpDue(uint64_t now) const {
  return me_.keyed() && !held_ && !config_.onTrial() && now >= nextHelp_ && !reason(now).empty();
}

std::string Agent::help(uint64_t now) {
  nonce_ = provision::hex(platform::randomBytes(16));
  std::string dice = platform::randomBytes(2);
  nextHelp_ = now + kHelpMs + ((uint8_t)dice[0] << 8 | (uint8_t)dice[1]) % 20000;
  return provision::helpRequest(me_, version_, reason(now), config_.maxRev(), nonce_);
}

bool Agent::heard(uint64_t now, const std::string& datagram) {
  JsonDocument json;
  HelpReply reply;
  if (held_ || !provision::readReply(me_, nonce_, datagram, json, reply)) return false;
  std::string nonce = nonce_;
  nonce_.clear();  // egy kérésre egy válasz: a visszajátszott másolat már nem számít
  if (reply.status == "paused") nextHelp_ = now + kPausedMs;
  if (reply.status == "here" && (reply.host != config_.active().host || reply.port != config_.active().port)) {
    if (!movedAt_) {
      homeHost_ = config_.active().host;
      homePort_ = config_.active().port;
    }
    config_.tryServer(reply.host, reply.port);  // a siker után a confirm() menti el
    movedAt_ = lastContact_ = now;
    nextPost_ = now;
    helloDue_ = true;
  }
  std::string plain;
  JsonObjectConst box = json["box"];
  return reply.status == "ready" && provision::open(me_, nonce, box, plain) &&
         config_.accept(box["rev"], plain, reply.host, reply.port);
}

bool Agent::trialOver(uint64_t now) {
  if (movedAt_ && now - movedAt_ > kSilenceMs) {  // az új szervercím sem jó: vissza az eredetihez
    config_.tryServer(homeHost_, homePort_);
    movedAt_ = 0;
  }
  if (!config_.onTrial() || now < DeviceConfig::kTrialMs) return false;
  config_.revert();
  return true;
}

Offer Agent::takeOffer() {
  Offer offer = offer_;
  offer_ = Offer();
  return offer;
}
