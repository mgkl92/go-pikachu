// pkq-server: minimal viable server for the reversed wire protocol.
//
// The client's login exchange is plain HTTP on the *game* port; only afterwards
// does it switch to framed packets on the same connection. Both are handled here:
// the first bytes decide which one a connection is (see LooksLikeHttp).
//
//   client -> server: [u16 BE total_len][u8 flag][u16 BE cmd][payload]
//   server -> client: [u32 BE total_len][u8 kind][u16 BE cmd][payload]
//   response cmd = request cmd + 1
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <thread>
#include <chrono>
#include <vector>

#include "pkq/battle.hpp"
#include "pkq/battle_replay.hpp"
#include "pkq/catalog.hpp"
#include "pkq/fight_codec.hpp"
#include "pkq/frame.hpp"
#include "pkq/http_gateway.hpp"
#include "pkq/repository.hpp"
#include "pkq/skill_engine.hpp"
#include "pkq/tables.hpp"
#include "pkq/world.hpp"

namespace {

std::atomic<uint64_t> g_session_counter{1};

bool ReadExactly(int fd, uint8_t* buffer, size_t size) {
  size_t done = 0;
  while (done < size) {
    const ssize_t got = ::read(fd, buffer + done, size - done);
    if (got == 0) return false;
    if (got < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    done += static_cast<size_t>(got);
  }
  return true;
}

bool WriteExactly(int fd, const uint8_t* buffer, size_t size) {
  size_t done = 0;
  while (done < size) {
    const ssize_t put = ::write(fd, buffer + done, size - done);
    if (put <= 0) {
      if (put < 0 && errno == EINTR) continue;
      return false;
    }
    done += static_cast<size_t>(put);
  }
  return true;
}

// A server-timed frame (see World::AttachTimedPush) is written from the world tick,
// so it must never park the whole server on one client that stopped reading. Try
// once without blocking and drop the frame when the socket takes nothing - the next
// second sends a fresh one anyway. A partial write still finishes through the
// blocking path, because half a frame desynchronises the client's parser.
bool WriteTimed(int fd, const uint8_t* buffer, size_t size) {
  size_t done = 0;
  while (done < size) {
    const ssize_t put = ::send(fd, buffer + done, size - done, MSG_DONTWAIT);
    if (put > 0) {
      done += static_cast<size_t>(put);
      continue;
    }
    if (put < 0 && errno == EINTR) continue;
    if (put < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      return done == 0 ? true : WriteExactly(fd, buffer + done, size - done);
    }
    return false;
  }
  return true;
}

std::string MakeToken(const std::string& seed) {
  std::random_device device;
  std::mt19937_64 rng(device() ^ std::hash<std::string>{}(seed));
  static constexpr char kAlphabet[] = "0123456789abcdef";
  std::string token;
  token.reserve(32);
  for (int i = 0; i < 32; ++i) token.push_back(kAlphabet[rng() % 16]);
  return token;
}

// --- HTTP side ---------------------------------------------------------------

pkq::HttpResponse RouteHttp(const pkq::HttpRequest& request, pkq::Repository* repository,
                            uint16_t game_port, const std::string& advertise_ip) {
  pkq::HttpResponse response;
  const std::string& path = request.path;
  std::fprintf(stderr, "[dbg] route path=%s\n", path.c_str());

  // Resource manifest: a bare object means "nothing to download".
  if (path == "/pm/chn/NewRes/minres.json") {
    response.body = "{}";
    return response;
  }
  // Version check on the account service. The client only looks at `result`.
  if (path == "/update_new") {
    response.body = pkq::BuildVersionReply();
    return response;
  }
  // `/select` is sent with no response callback at all - the client ignores the
  // body, it only matters that the request succeeds.
  if (path == "/select") {
    response.body = "{}";
    return response;
  }
  if (path == "/notice" || path == "/privacy_policy") {
    response.body = "{}";
    return response;
  }
  // Account-service server list, same 4-field string as the login reply.
  if (path == "/server_list") {
    response.body = "{\"result\":0,\"server_list\":\"" +
                    pkq::BuildServerListField(game_port, advertise_ip) + "\"}";
    return response;
  }
  // Login: "/&devid=<uni>&version=<ver>&qdevid=<qdevid>".
  //
  // TK_SDKManager::getLOGIN_SERVER_URL (+0x38) is http://127.0.0.1:12380/, and the
  // client's flow ends with GET /loginquick?uid=...&access_code=... -- the
  // "quick login" that trades the channel identity for a game ticket. Both
  // endpoints answer with the same envelope, only the account parameter differs
  // (`devid` for the raw login, `uid` for loginquick).
  if (path == "/" || path == "/loginquick" || path == "/guest") {
    const std::string* devid = request.Query(path == "/" ? "devid" : "uid");
    std::string accid = (devid != nullptr && !devid->empty()) ? *devid : "guest";

    // Reuse the same account the binary protocol logs in with, so HTTP and framed
    // sessions agree on the identity and the ticket stays valid.
    std::string ticket;
    if (const auto existing = repository->FindAccount(accid); existing.has_value()) {
      ticket = existing->token;
    } else if (const auto created = repository->CreateAccount(accid, MakeToken(accid));
               created.has_value()) {
      ticket = created->token;
    } else {
      response.status = 500;
      response.body = "{\"result\":1}";
      return response;
    }

    const int64_t valid_time =
        static_cast<int64_t>(std::time(nullptr)) + 24 * 60 * 60;
    response.body = pkq::BuildLoginReply(accid, ticket, game_port, advertise_ip, valid_time);
    return response;
  }

  // Account-service bootstrap endpoints the client calls before it opens the game
  // socket: POST /v1/api/init and POST /v2/users/checkVersion. Both are native
  // side calls (CCHttpClient); a 404 makes TK_AccountManager log "couldn't
  // connect to the account server" and it never dials us, so answer with the
  // minimal success envelope. The client only inspects `result` for these.
  if (path.rfind("/v1/", 0) == 0 || path.rfind("/v2/", 0) == 0) {
    // ApiResult calls getBoolean("result") and then getJSONObject("error"); the
    // first throws on a number and the second throws when the key is missing, and
    // either way the channel SDK reports `init failed:net erro`.
    // ApiResult also reads "data" (JSONArray, JSONObject or String depending on the
    // overload), so it has to be present as well.
    // InitManager$1.onSuccess chains InitData.getProductconfig().getLogo(), so a
    // null productconfig throws NPE right after a successful init.
    const char* qg_user =
        "{\"id\":1,\"uAge\":18,\"checkRealName\":1,\"isAdult\":true,\"guestRealName\":1,"
        "\"message\":\"\",\"ckPlayTime\":0,"
        "\"authToken\":\"pkq_auth_token_0123456789abcdef0123456789abcdef\","
        "\"userData\":{\"uid\":\"guest\",\"username\":\"guest\","
        "\"upwd\":\"pkq_upwd_0123456789abcdef0123456789abcdef\","
        "\"token\":\"pkq_user_token_0123456789abcdef0123456789abcdef\","
        "\"isGuest\":1,\"isMbUser\":0,\"mobile\":\"\",\"siId\":\"0\","
        "\"needActive\":0,\"activeTips\":\"\",\"bindUsers\":[]}}";
    if (path == "/v1/user/registerVisitor" || path == "/v1/user/getUserInfo" ||
        path.rfind("/v1/user/", 0) == 0) {
      response.body =
          std::string("{\"result\":true,\"error\":{},\"data\":") + qg_user + "}";;
      return response;
    }
    response.body =
        "{\"result\":true,\"error\":{},\"data\":{\"payTypes\":[],\"appAuthInfo\":{\"appLogo\":\"\",\"appPackage\":\"net.crimoon.pm.quickgame\",\"defaultAvatar\":\"\",\"theme\":\"0\"},\"productConfig\":{\"autoOpenAgreement\":\"0\",\"fcmTips\":{},\"floatLogo\":\"\",\"gift\":\"0\",\"idverifyTipTit\":\"\",\"isShowFloat\":\"0\",\"logo\":\"\",\"mainLoginType\":\"\",\"regVerifyCode\":\"0\",\"rpDialogSwitch\":\"0\",\"rpScrollSwitch\":\"0\",\"serviceInfo\":\"\",\"skinStyle\":\"\",\"switchWxAppPlug\":\"0\",\"title\":\"\",\"ucentUrl\":\"\",\"useAppAuth\":\"0\",\"useBBS\":\"0\",\"useCpLogin\":\"0\",\"useServiceCenter\":\"0\",\"useSms\":\"0\"}}}";
    return response;
  }

  // User-center webview page: a 404 here makes the channel SDK treat the
  // post-login handshake as failed and abort the process. Serve a stub page.
  if (path.rfind("/userCenter/", 0) == 0) {
    response.status = 200;
    response.content_type = "text/html";
    response.body =
        "<html><body><h3>PKQ</h3><p>local user center stub</p></body></html>";
    return response;
  }
  // QuickSDK server-ip config: GET /<productCode>[-]<channelType>.html must
  // answer a JSON array of API server base URLs; the first entry is prepended
  // to the API server list, so point it at our own gateway.
  if (path.size() >= 8 && path.size() <= 64 &&
      path.find(".html") == path.size() - 5) {
    response.status = 200;
    response.body = "[\"http://127.0.0.1:12380\"]";
    return response;
  }
  if (path == "/generate_204" || path == "/gen_204") {
    // Google's connectivity probe is /gen_204; until it answers 204 the
    // ConnectivityManager marks the network unvalidated and the channel SDK's
    // QGSdkUtils.isNetworkAvailable() returns false -> "init failed:net erro".
    response.status = 204;
    return response;
  }

  response.status = 404;
  response.body = "{}";
  return response;
}

// `head` holds the bytes already read from the socket.
void ServeHttpConnection(int fd, const uint8_t* head, size_t head_size, const std::string& peer,
                         pkq::Repository* repository, uint16_t game_port, std::string advertise_ip,
                         bool http_only) {
  std::string pending(reinterpret_cast<const char*>(head), head_size);
  char buffer[8192];

  while (true) {
    pkq::HttpRequest request;
    size_t consumed = 0;
    while (!pkq::ParseHttpRequest(pending, &request, &consumed)) {
      if (pending.size() > 64 * 1024) return;
      const ssize_t got = ::read(fd, buffer, sizeof(buffer));
      if (got <= 0) return;
      pending.append(buffer, static_cast<size_t>(got));
    }
    pending.erase(0, consumed);

    const pkq::HttpResponse response = RouteHttp(request, repository, game_port, advertise_ip);
    const std::string encoded = pkq::EncodeHttpResponse(response);
    if (!WriteExactly(fd, reinterpret_cast<const uint8_t*>(encoded.data()), encoded.size())) {
      return;
    }
    std::printf("[http] %s %s -> %d (%zuB) peer=%s\n", request.method.c_str(),
                request.target.c_str(), response.status, response.body.size(), peer.c_str());
    (void)http_only;
  }
}

// --- framed game protocol ----------------------------------------------------

void ServeFramedConnection(int fd, const uint8_t* head, size_t head_size, const std::string& peer,
                           pkq::World* world) {
  const uint64_t session_id = g_session_counter.fetch_add(1);
  world->OpenSession(session_id, peer);
  std::printf("[net] session %llu open from %s\n",
              static_cast<unsigned long long>(session_id), peer.c_str());

  std::vector<uint8_t> packet;
  bool first_packet = true;

  // One lock per socket, shared by the reply path here and by the tick loop's
  // timed pushes (World::AttachTimedPush): the client reads with several recv
  // threads on the same fd, so a frame that got written in two halves would be
  // shredded. A dead peer makes every later write fail fast instead of blocking
  // the tick thread on a full buffer.
  auto write_lock = std::make_shared<std::mutex>();
  auto write_dead = std::make_shared<std::atomic<bool>>(false);
  // Both writers take the same per-socket lock, and every `write_all` call site is
  // already inside `std::lock_guard<std::mutex> wire(*write_lock)` (the reply
  // block and the no-reply push block below), so this lambda must NOT take it
  // again -- the mutex is not recursive.
  auto write_all = [fd, write_dead](const uint8_t* data, size_t size) {
    if (write_dead->load()) return false;
    if (!WriteExactly(fd, data, size)) {
      write_dead->store(true);
      return false;
    }
    return true;
  };
  // The tick loop's writer never waits: if the reply path is mid-frame the tick
  // drops this frame instead of stalling the world (a collecting plane is
  // re-announced next second, and a dropped chat row is queued for the next
  // request instead of being lost).
  auto write_timed = [fd, write_lock, write_dead](const uint8_t* data, size_t size) {
    std::unique_lock<std::mutex> guard(*write_lock, std::try_to_lock);
    if (!guard.owns_lock()) return false;
    if (write_dead->load()) return false;
    if (!WriteTimed(fd, data, size)) {
      write_dead->store(true);
      return false;
    }
    return true;
  };

  // Server-initiated frames queued by a handler (0x2984 full bag, 0x296D item
  // equipment, 0x3B67 team fight power, 0x3084 hp sync) follow the reply on the
  // same socket, in the order the handlers queued them. They must also go out
  // when the reply itself is suppressed: cs_nanm_last_info is answered with
  // 0x307C or 0x307D instead of request+1, which is exactly why ShouldAnswer()
  // silences the generic reply for it. Returns false when the socket died.
  auto flush_pre_pushes = [world, write_all](uint64_t session) {
    int sent = 0;
    for (const pkq::Frame& push : world->TakePrePushes(session)) {
      std::vector<uint8_t> push_encoded = pkq::EncodeResponseFrame(push);
      std::printf("[net] session %llu pre-push cmd=0x%04x out=%zuB\n",
                  static_cast<unsigned long long>(session), push.cmd,
                  push.payload.size());
      if (!write_all(push_encoded.data(), push_encoded.size())) return -1;
      ++sent;
    }
    return sent;
  };
  auto flush_pushes = [world, write_all](uint64_t session) {
    for (const pkq::Frame& push : world->TakePushes(session)) {
      std::vector<uint8_t> push_encoded = pkq::EncodeResponseFrame(push);
      std::printf("[net] session %llu push cmd=0x%04x out=%zuB\n",
                  static_cast<unsigned long long>(session), push.cmd,
                  push.payload.size());
      if (!write_all(push_encoded.data(), push_encoded.size())) return false;
    }
    return true;
  };
  // The 飞机 war map is the first frame family that has to leave on the server's
  // own clock: a collecting plane keeps its socket silent, and the map's 资源 bar
  // is summed client-side from what it already holds (see PushKarosCollectionTick).
  world->AttachTimedPush(session_id, [write_timed](const std::vector<uint8_t>& frame) {
    return write_timed(frame.data(), frame.size());
  });

  while (true) {
    bool push_failed = false;
    uint8_t length_bytes[2];
    if (first_packet) {
      // The sniffing step already consumed the start of this packet.
      std::memcpy(length_bytes, head, 2);
    } else if (!ReadExactly(fd, length_bytes, 2)) {
      break;
    }
    const uint16_t total = static_cast<uint16_t>((length_bytes[0] << 8) | length_bytes[1]);
    if (total < pkq::kHeaderSize) break;

    packet.assign(total, 0);
    if (first_packet) {
      if (head_size > total) break;
      std::memcpy(packet.data(), head, head_size);
      if (!ReadExactly(fd, packet.data() + head_size, total - head_size)) break;
      first_packet = false;
    } else {
      std::memcpy(packet.data(), length_bytes, 2);
      if (!ReadExactly(fd, packet.data() + 2, total - 2)) break;
    }

    pkq::Frame request;
    if (!pkq::DecodeFrame(packet, &request)) break;

    bool ok = false;
    bool reply = true;
    std::vector<uint8_t> payload;
    // Answer the keep-alive on the IO thread. During the loading burst the world
    // tick can sit behind dozens of handlers, and a heartbeat that misses its
    // window makes the client close the socket and reconnect, which wipes every
    // registered loading callback (see SocketHeartBit::cs_autoconnect). The env
    // override keeps the old delayed path available for timing experiments.
    if (request.cmd == pkq::kCmdAccountHeart &&
        std::getenv("PKQ_HEART_DELAY_MS") == nullptr) {
      pkq::SerBuffer heartbeat;
      heartbeat.WriteU32(static_cast<uint32_t>(std::time(nullptr)));
      payload = heartbeat.raw();
      ok = true;
    } else {
      payload = world->Submit(session_id, request.cmd, request.payload, &ok, &reply);
    }
    if (!ok) break;
    if (!reply) {
      // Deliberately unanswered: the client's handler for this command crashes on
      // a stub payload, and staying silent is safer than a wrong answer.
      std::printf("[net] session %llu cmd=0x%04x in=%zuB -> (no reply)\n",
                  static_cast<unsigned long long>(session_id), request.cmd,
                  request.payload.size());
      // PKQ_LOADING_SILENT also silences every push, otherwise the offline
      // loading harness gets the same recv-thread burst it is avoiding.
      if (std::getenv("PKQ_LOADING_SILENT") == nullptr) {
        std::lock_guard<std::mutex> wire(*write_lock);
        if (!flush_pushes(session_id)) break;
      }
      continue;
    }

    // The client often bundles cs_version and the first heartbeat into one TCP
    // segment; delaying only the heartbeat reply makes the version reply arrive on
    // its own, which is one of the hypotheses for the immediate disconnect.
    if (request.cmd == pkq::kCmdAccountHeart) {
      if (const char* delay = std::getenv("PKQ_HEART_DELAY_MS"); delay != nullptr) {
        const int milliseconds = std::atoi(delay);
        if (milliseconds > 0) {
          std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
        }
      }
    }

    // The client registers its 12302 handler while the login scene is being
    // built; a reply that arrives first is dropped. PKQ_REPLY_DELAY_MS lets us
    // wait that out.
    if (const char* delay = std::getenv("PKQ_REPLY_DELAY_MS"); delay != nullptr) {
      const int milliseconds = std::atoi(delay);
      if (milliseconds > 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
      }
    }

    pkq::Frame response;
    // The flag byte only exists in the client -> server header; PKQ_REPLY_FLAG
    // keeps the legacy encoder tweakable for experiments.
    response.flag = 0;
    if (const char* flag = std::getenv("PKQ_REPLY_FLAG"); flag != nullptr) {
      response.flag = static_cast<uint8_t>(std::atoi(flag));
    }
    response.cmd = pkq::ResponseCommandFor(request.cmd);
    response.payload = std::move(payload);
    // Replies must use the header the client's recv thread parses:
    // [u32 BE total_len][u8 kind][u16 BE cmd][payload]. PKQ_REPLY_FRAME=legacy
    // restores the old [u16 len][u8 flag] header for tooling that needs it.
    std::vector<uint8_t> encoded;
    const char* reply_frame = std::getenv("PKQ_REPLY_FRAME");
    if (reply_frame != nullptr && std::strcmp(reply_frame, "legacy") == 0) {
      encoded = pkq::EncodeFrame(response);
    } else {
      encoded = pkq::EncodeResponseFrame(response);
    }
    std::printf("[net] session %llu cmd=0x%04x in=%zuB -> out=%zuB\n",
                static_cast<unsigned long long>(session_id), request.cmd,
                request.payload.size(), response.payload.size());
    if (std::getenv("PKQ_DUMP") != nullptr) {
      std::printf("[raw] in :");
      for (size_t i = 0; i < packet.size() && i < 24; ++i) std::printf(" %02x", packet[i]);
      std::printf("\n[raw] out:");
      for (size_t i = 0; i < encoded.size() && i < 24; ++i) std::printf(" %02x", encoded[i]);
      std::printf("\n");
    }
    // Everything this request writes goes out under one lock, so a timed push from
    // the tick thread cannot land between a pre-push and the reply it belongs to.
    std::lock_guard<std::mutex> wire(*write_lock);
    const int pre_pushed = flush_pre_pushes(session_id);
    if (pre_pushed < 0) break;
    // The client's recv threads share the socket fd, so a pre-push and its reply
    // written back-to-back can be parsed by two threads in the opposite order.
    // The panel-creating 0x3a24 needs the five-island 0x3a12 snapshot first.
    if (pre_pushed > 0) std::this_thread::sleep_for(std::chrono::milliseconds(120));
    if (!write_all(encoded.data(), encoded.size())) break;

    // A few protocol steps are server-initiated: the client's loading scene
    // registers them but never sends a matching cs_* request (full item bag
    // 0x2984, team fight power 0x3B67). They must follow the normal reply on the
    // same socket, in the order the handlers queued them.
    if (!flush_pushes(session_id)) push_failed = true;
    if (push_failed) break;

    // Optional pacing for the 200-reply loading burst: the client has one slow
    // render thread and several recv threads that share its socket fd, so a
    // smaller backlog makes the stream corruption much less likely.
    if (const char* pace = std::getenv("PKQ_REPLY_PACE_MS"); pace != nullptr) {
      const int milliseconds = std::atoi(pace);
      if (milliseconds > 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
      }
    }
  }

  // Retire the socket under the write lock before the fd is closed: a timed push
  // that the tick thread already picked up would otherwise write into a recycled
  // descriptor. After this block no timed write is in flight and every later one
  // bails out on write_dead.
  {
    std::lock_guard<std::mutex> wire(*write_lock);
    write_dead->store(true);
  }
  world->CloseSession(session_id);
  std::printf("[net] session %llu closed\n", static_cast<unsigned long long>(session_id));
}

void ServeConnection(int fd, std::string peer, pkq::World* world, pkq::Repository* repository,
                     uint16_t game_port, std::string advertise_ip, bool http_only) {
  uint8_t head[4];
  if (!ReadExactly(fd, head, sizeof(head))) {
    ::close(fd);
    return;
  }

  const std::span<const uint8_t> head_span(head, sizeof(head));
  if (pkq::LooksLikeHttp(head_span)) {
    ServeHttpConnection(fd, head, sizeof(head), peer, repository, game_port, advertise_ip,
                        http_only);
  } else if (!http_only) {
    ServeFramedConnection(fd, head, sizeof(head), peer, world);
  }
  ::close(fd);
}

int SelfTest() {
  int failures = 0;
  auto expect = [&failures](bool condition, const char* what) {
    if (!condition) {
      std::fprintf(stderr, "FAIL: %s\n", what);
      ++failures;
    }
  };

  pkq::SerBuffer buffer;
  buffer.WriteBegin();
  buffer.WriteU8(0);
  buffer.WriteU16(pkq::kCmdBattleChallenge);
  buffer.WriteU16(1);
  buffer.WriteU64(0x1122334455667788ULL);
  buffer.WriteU32(0xAABBCCDDu);
  buffer.WriteString("hello");
  buffer.WriteEnd();

  const auto encoded = buffer.data();
  const size_t declared = (static_cast<size_t>(encoded[0]) << 8) | encoded[1];
  expect(encoded.size() == declared, "length prefix equals total size");

  pkq::Frame frame;
  frame.cmd = pkq::kCmdBattleChallenge;
  frame.payload = {0x00, 0x02, 0x00, 0x01};
  const auto packet = pkq::EncodeFrame(frame);
  pkq::Frame decoded;
  expect(pkq::DecodeFrame(packet, &decoded), "frame round trip");
  expect(decoded.cmd == frame.cmd, "cmd preserved");
  expect(pkq::ResponseCommandFor(0x27DE) == 0x27DF, "response cmd = request + 1");
  expect(pkq::ResponseCommandFor(0x2794) == 0x2795,
         "cs_role_suggest_open reply is 0x2795");
  expect(pkq::ResponseCommandFor(0x29AB) == 0x29AD,
         "cs_item_auto_max_reinforce_for_ger reply is 0x29AD");
  expect(pkq::ResponseCommandFor(0x299F) == 0x29A0,
         "cs_item_enchant reply is 0x29A0");
  expect(pkq::ResponseCommandFor(0x5B0F) == 0x5B10,
         "cs_item_up_star reply is 0x5B10");
  expect(pkq::ResponseCommandFor(0x2796) == 0x2797,
         "cs_role_suggest reply is 0x2797");
  // cs_ger_info is the one known pair the client waits for under a non-adjacent
  // id: request 0x28A1, registered reply 0x28BB.
  expect(pkq::ResponseCommandFor(0x28A1) == 0x28BB, "cs_ger_info reply is 0x28BB");
  expect(pkq::ResponseCommandFor(0x27FE) == 0x2800,
         "cs_battle_elite reply is 0x2800");
  expect(pkq::ResponseCommandFor(0x41A1) == 0x41A2,
         "cs_trainerRear_brief reply is 0x41A2");
  expect(pkq::ResponseCommandFor(0x41A3) == 0x41A4,
         "cs_trainerRear_info reply is 0x41A4");
  expect(pkq::ResponseCommandFor(0x41A6) == 0x41A7,
         "cs_trainerRear_insert reply is 0x41A7");
  expect(pkq::ResponseCommandFor(0x41A8) == 0x41A9,
         "cs_trainerRear_mature reply is 0x41A9");
  expect(pkq::ResponseCommandFor(0x41AA) == 0x41AB,
         "cs_trainerRear_accelerate reply is 0x41AB");
  expect(pkq::ResponseCommandFor(0x54D8) == 0x54D9,
         "cs_balancetrainer_info reply is 0x54D9");
  expect(pkq::ResponseCommandFor(0x54DA) == 0x54DB,
         "cs_balancetrainer_levelup reply is 0x54DB");
  expect(pkq::ResponseCommandFor(0x571D) == 0x5722,
         "cs_petRaise_info reply is 0x5722");
  expect(pkq::ResponseCommandFor(0x5723) == 0x5724,
         "cs_petRaise_get_pet reply is 0x5724");
  expect(pkq::ResponseCommandFor(0x5725) == 0x5726,
         "cs_petRaise_free reply is 0x5726");
  expect(pkq::ResponseCommandFor(0x5727) == 0x5728,
         "cs_petRaise_feed reply is 0x5728");
  expect(pkq::ResponseCommandFor(0x5729) == 0x572A,
         "cs_petRaise_upgrade_info reply is 0x572A");
  expect(pkq::ResponseCommandFor(0x572B) == 0x572C,
         "cs_petRaise_upgrade reply is 0x572C");
  expect(pkq::ResponseCommandFor(0x572D) == 0x572E,
         "cs_petRaise_all_pet reply is 0x572E");
  expect(pkq::ResponseCommandFor(0x572F) == 0x5732,
         "cs_petRaise_pet_master reply is 0x5732");
  expect(pkq::ResponseCommandFor(0x5733) == 0x5736,
         "cs_petRaise_my_pet reply is 0x5736");
  expect(pkq::ResponseCommandFor(0x5737) == 0x5739,
         "cs_petRaise_rank reply is 0x5739");
  expect(pkq::ResponseCommandFor(0x573A) == 0x573B,
         "cs_petRaise_adventure reply is 0x573B");
  expect(pkq::ResponseCommandFor(0x573C) == 0x573D,
         "cs_petRaise_adventure_award reply is 0x573D");
  expect(pkq::ResponseCommandFor(0x5743) == 0x5744,
         "cs_petRaise_end_reward reply is 0x5744");
  expect(pkq::ResponseCommandFor(0x5745) == 0x5746,
         "cs_petRaise_unlock_scene reply is 0x5746");
  expect(pkq::ResponseCommandFor(0x5747) == 0x5748,
         "cs_petRaise_replace reply is 0x5748");
  expect(pkq::ResponseCommandFor(0x28C0) == 0x28C1,
         "cs_ger_set_icon reply is 0x28C1");
  expect(pkq::ResponseCommandFor(0x28C2) == 0x28C3,
         "cs_ger_buy_tag reply is 0x28C3");
  expect(pkq::ResponseCommandFor(0x28C4) == 0x28C5,
         "cs_ger_set_tag reply is 0x28C5");
  expect(pkq::ResponseCommandFor(0x28C6) == 0x28C7,
         "cs_ger_change_tag reply is 0x28C7");
  expect(pkq::ResponseCommandFor(0x28CF) == 0x28D0,
         "cs_ger_saved_tag reply is 0x28D0");
  expect(pkq::ResponseCommandFor(0x28BC) == 0x28BD,
         "cs_ger_skin_list reply is 0x28BD");
  expect(pkq::ResponseCommandFor(0x28F6) == 0x28F7,
         "cs_ger_skin_select reply is 0x28F7");
  expect(pkq::ResponseCommandFor(0x5BCD) == 0x5BCE,
         "cs_special_training_info reply is 0x5BCE");
  expect(pkq::ResponseCommandFor(0x5BCF) == 0x5BD0,
         "cs_special_training_refresh reply is 0x5BD0");
  expect(pkq::ResponseCommandFor(0x5BD1) == 0x5BD2,
         "cs_special_training_fight reply is 0x5BD2");
  expect(pkq::ResponseCommandFor(0x5BD3) == 0x5BD4,
         "cs_special_training_study reply is 0x5BD4");
  expect(pkq::ResponseCommandFor(0x5BD5) == 0x5BD6,
         "cs_special_training_retrieve reply is 0x5BD6");
  expect(pkq::ResponseCommandFor(0x502A) == 0x502B,
         "cs_generalteam_info reply is 0x502B");
  expect(pkq::ResponseCommandFor(0x52D3) == 0x52D4,
         "cs_doublematch_lineup reply is 0x52D4");
  expect(pkq::ResponseCommandFor(0x52D8) == 0x52D9,
         "cs_doublematch_update_lineup reply is 0x52D9");
  expect(pkq::ResponseCommandFor(0x52DB) == 0x52DC,
         "cs_doublematch_sign reply is 0x52DC");
  expect(pkq::ResponseCommandFor(0x52DD) == 0x52DE,
         "cs_doublematch_cancel reply is 0x52DE");
  expect(pkq::ResponseCommandFor(0x52DF) == 0x52E0,
         "cs_doublematch_times_buy reply is 0x52E0");
  expect(pkq::ResponseCommandFor(0x52E1) == 0x52E2,
         "cs_doublematch_roleinfo reply is 0x52E2");
  expect(pkq::ResponseCommandFor(0x52E3) == 0x52E4,
         "cs_doublematch_rankinfo reply is 0x52E4");
  expect(pkq::ResponseCommandFor(0x52E7) == 0x52E8,
         "cs_doublematch_record_list reply is 0x52E8");
  expect(pkq::ResponseCommandFor(0x52E9) == 0x52EA,
         "cs_doublematch_replay reply is 0x52EA");
  expect(pkq::ResponseCommandFor(0x3BC7) == 0x3BC8,
         "cs_bounty_self_info reply is 0x3BC8");
  expect(pkq::ResponseCommandFor(0x3BCA) == 0x3BCB,
         "cs_bounty_changllenge reply is 0x3BCB");
  expect(pkq::ResponseCommandFor(0x3BCC) == 0x3BCD,
         "cs_bounty_buy_times reply is 0x3BCD");
  expect(pkq::ResponseCommandFor(0x3BCE) == 0x3BCF,
         "cs_bounty_buy_get_reward reply is 0x3BCF");
  expect(pkq::ResponseCommandFor(0x3BD3) == 0x3BD4,
         "cs_bounty_get_unlock reply is 0x3BD4");
  expect(pkq::ResponseCommandFor(0x5B69) == 0x5B6B, "cs_rate_info reply is 0x5B6B");
  expect(pkq::ResponseCommandFor(0x5B6C) == 0x5B6F, "cs_rate_class reply is 0x5B6F");
  expect(pkq::ResponseCommandFor(0x5B70) == 0x5B71, "cs_rate_search reply is 0x5B71");
  expect(pkq::ResponseCommandFor(0x3A06) == 0x3A07, "cs_carlos_plane_select reply is 0x3A07");
  expect(pkq::ResponseCommandFor(0x3A31) == 0x3A32,
         "cs_carlos_plane_change_plane reply is 0x3A32");
  expect(pkq::ResponseCommandFor(0x39ED) == 0x39EE,
         "cs_carlos_role_dtl reply is 0x39EE");
  expect(pkq::ResponseCommandFor(0x39EF) == 0x39F0,
         "cs_carlos_replay reply is 0x39F0");
  expect(pkq::ResponseCommandFor(0x39F6) == 0x39FB,
         "cs_carlos_talk reply is 0x39FB");
  expect(pkq::ResponseCommandFor(0x39F7) == 0x39F8,
         "cs_carlos_get_talk reply is 0x39F8");
  expect(pkq::ResponseCommandFor(0x39F9) == 0x39FA,
         "cs_carlos_get_rank reply is 0x39FA");
  expect(pkq::ResponseCommandFor(0x39FD) == 0x39FE,
         "cs_carlos_reborn reply is 0x39FE");
  expect(pkq::ResponseCommandFor(0x3A04) == 0x3A05,
         "cs_carlos_season_info reply is 0x3A05");
  expect(pkq::ResponseCommandFor(0x5B05) == 0x5B06, "cs_plane_equip reply is 0x5B06");
  expect(pkq::ResponseCommandFor(0x5B07) == 0x5B08, "cs_plane_down_equip reply is 0x5B08");
  expect(pkq::ResponseCommandFor(0x5B09) == 0x5B0A,
         "cs_plane_item_equip reply is 0x5B0A");
  expect(pkq::ResponseCommandFor(0x5B0B) == 0x5B0C, "cs_plane_equip_info reply is 0x5B0C");
  expect(pkq::ResponseCommandFor(0x5B0D) == 0x5B0E,
         "cs_plane_equip_compose_batch reply is 0x5B0E");
  expect(pkq::ResponseCommandFor(0x2AF9) == 0x2AFA,
         "cs_daily_get_list reply is 0x2AFA");
  expect(pkq::ResponseCommandFor(0x2AFD) == 0x2AFE,
         "cs_daily_draw reply is 0x2AFE");
  expect(pkq::ResponseCommandFor(0x29C0) == 0x29C1,
         "cs_zequip_advance reply is 0x29C1");
  expect(pkq::ResponseCommandFor(0x29C2) == 0x29C3,
         "cs_zequip_refine_attr reply is 0x29C3");
  expect(pkq::ResponseCommandFor(0x29C4) == 0x29C3,
         "cs_zequip_refine reply is 0x29C3");
  expect(pkq::ResponseCommandFor(0x29C5) == 0x29C6,
         "cs_zequip_confirm_attr reply is 0x29C6");
  expect(pkq::ResponseCommandFor(0x46B7) == 0x46B8,
         "cs_formationequip_refine_attr reply is 0x46B8");
  expect(pkq::ResponseCommandFor(0x46B9) == 0x46B8,
         "cs_formationequip_refine reply is 0x46B8");
  expect(pkq::ResponseCommandFor(0x46BA) == 0x46BB,
         "cs_formationequip_confirm_attr reply is 0x46BB");
  expect(pkq::ResponseCommandFor(0x27A0) == 0x27A1,
         "cs_exclue_equip_flag reply is 0x27A1");
  expect(pkq::ResponseCommandFor(0x2985) == 0x2986,
         "cs_exclue_equip_levelup reply is 0x2986");
  expect(pkq::ResponseCommandFor(0x48A9) == 0x48AB,
         "cs_alphaGer_bagList reply is 0x48AB");
  expect(pkq::ResponseCommandFor(0x48AD) == 0x48AE,
         "cs_alphaGer_attr reply is 0x48AE");
  expect(pkq::ResponseCommandFor(0x48B1) == 0x48B2,
         "cs_alphaGer_up_fight reply is 0x48B2");
  expect(pkq::ResponseCommandFor(0x48B3) == 0x48B4,
         "cs_alphaGer_down_fight reply is 0x48B4");
  expect(pkq::ResponseCommandFor(0x48C7) == 0x48C8,
         "cs_alphaGer_up_enormous_exp reply is 0x48C8");
  expect(pkq::ResponseCommandFor(0x490D) == 0x4910,
         "cs_alphaEquip_bagList reply is 0x4910");
  expect(pkq::ResponseCommandFor(0x4913) == 0x4914,
         "cs_alphaEquip_inlay_diamond reply is 0x4914");
  expect(pkq::ResponseCommandFor(0x4915) == 0x4916,
         "cs_alphaEquip_up_equip 0x4915 answers 0x4916");
  expect(pkq::ResponseCommandFor(0x4917) == 0x491A,
         "cs_alphaEquip_diamond_reinforce_cost 0x4917 answers 0x491A");
  expect(pkq::ResponseCommandFor(0x491B) == 0x491C,
         "cs_alphaEquip_reinforce_diamond 0x491b answers 0x491c");
  expect(pkq::ResponseCommandFor(0x491E) == 0x491F,
         "cs_alphaEquip_alphaRank 0x491e answers 0x491f");
  expect(pkq::ResponseCommandFor(0x4920) == 0x4921,
         "cs_alphaEquip_alphaRankUp 0x4920 answers 0x4921");
  expect(pkq::ResponseCommandFor(0x4922) == 0x4923,
         "cs_alphaEquip_down_equip_pos 0x4922 answers 0x4923");
  expect(pkq::ResponseCommandFor(0x4925) == 0x4926,
         "cs_alphaEquip_spirit 0x4925 answers 0x4926");
  expect(pkq::ResponseCommandFor(0x28F8) == 0x28F9,
         "cs_ger_second_up_rank 0x28f8 answers 0x28f9");
  expect(pkq::ResponseCommandFor(0x28FC) == 0x28FD,
         "cs_ger_second_transmigration 0x28fc answers 0x28fd");
  expect(pkq::ResponseCommandFor(0x28FA) == 0x28FB,
         "cs_ger_batch_uprank 0x28fa answers 0x28fb");
  expect(pkq::ResponseCommandFor(0x35E9) == 0x35EA,
         "cs_pinkger_up_rank 0x35e9 answers 0x35ea");
  expect(pkq::ResponseCommandFor(0x35FD) == 0x35FE,
         "cs_pinkger_branch_up_rank 0x35fd answers 0x35fe");
  expect(pkq::ResponseCommandFor(0x47E7) == 0x47E8,
         "cs_ger2_exchange 0x47e7 answers 0x47e8");
  expect(pkq::ResponseCommandFor(0x533A) == 0x533B,
         "cs_crystal_info reply is 0x533B");
  expect(pkq::ResponseCommandFor(0x5335) == 0x5336,
         "cs_crystal_uplevel reply is 0x5336");
  expect(pkq::ResponseCommandFor(0x5337) == 0x5338,
         "cs_crystal_uprank reply is 0x5338");
  expect(pkq::ResponseCommandFor(0x60ED) == 0x60EE,
         "cs_soulEquip_extra_z_attr reply is 0x60EE");
  expect(pkq::ResponseCommandFor(0x4011) == 0x4012,
         "cs_maintask_info reply is 0x4012");
  expect(pkq::ResponseCommandFor(0x4013) == 0x4014,
         "cs_maintask_draw reply is 0x4014");
  expect(pkq::ResponseCommandFor(0x3A14) == 0x3A15,
         "cs_carlos_relic_mov reply is 0x3A15");
  expect(pkq::ResponseCommandFor(0x3A16) == 0x3A17,
         "cs_carlos_relic_mov_stop reply is 0x3A17");
  expect(pkq::ResponseCommandFor(0x3A2B) == 0x3A2E,
         "cs_carlos_relic_talk reply is 0x3A2E");
  expect(pkq::ResponseCommandFor(0x3A2C) == 0x3A2D,
         "cs_carlos_relic_get_talk reply is 0x3A2D");
  expect(pkq::ResponseCommandFor(0x2EF6) == 0x2EF7,
         "cs_box_shop_view reply is 0x2EF7");
  expect(pkq::ResponseCommandFor(0x2EF8) == 0x2EF9,
         "cs_box_shop_refresh reply is 0x2EF9");
  expect(pkq::ResponseCommandFor(0x2EFA) == 0x2EFB,
         "cs_box_shop_get reply is 0x2EFB");
  expect(pkq::ResponseCommandFor(0x2EFC) == 0x2EFD,
         "cs_box_free_get reply is 0x2EFD");
  expect(pkq::ResponseCommandFor(0x4212) == 0x4213,
         "cs_dSign_draw reply is 0x4213");
  expect(pkq::ResponseCommandFor(0x4214) == 0x4215,
         "cs_dSign_laohuji reply is 0x4215");
  expect(pkq::ResponseCommandFor(0x4216) == 0x4217,
         "cs_dSign_convert_chip reply is 0x4217");
  expect(pkq::ResponseCommandFor(0x2F00) == 0x2F01,
         "cs_box_ticket_info reply is 0x2F01");
  expect(pkq::ResponseCommandFor(0x2EFE) == 0x2EFF,
         "cs_box_ticket_shop reply is 0x2EFF");
  expect(pkq::ResponseCommandFor(0x50DD) == 0x50DE,
         "cs_sign_reward_info reply is 0x50DE");
  expect(pkq::ResponseCommandFor(0x50E0) == 0x50E1,
         "cs_sign_reward reply is 0x50E1");
  expect(pkq::ResponseCommandFor(0x2EBC) == 0x2793,
         "cs_activity_get_payExt_info reply is 0x2793");
  expect(pkq::ResponseCommandFor(0x2994) == 0x2995,
         "cs_item_decompose reply is 0x2995");
  expect(pkq::ResponseCommandFor(0x2997) == 0x2998,
         "cs_item_decompose_by_money reply is 0x2998");
  expect(pkq::ResponseCommandFor(0x2999) == 0x299A,
         "cs_item_decompose_again reply is 0x299A");
  expect(pkq::ResponseCommandFor(0x299B) == 0x299C,
         "cs_item_decompose_by_money_cost reply is 0x299C");
  expect(pkq::ResponseCommandFor(0x299D) == 0x299E,
         "cs_item_decompose_again_cost reply is 0x299E");
  expect(pkq::ResponseCommandFor(0x3391) == 0x3392,
         "cs_combine_do reply is 0x3392 sc_combine_fail");
  expect(pkq::ResponseCommandFor(0x3397) == 0x3398,
         "cs_combine_info reply is 0x3398 sc_combine_info");
  expect(pkq::ResponseCommandFor(0x3399) == 0x339A,
         "cs_combine_mega_info reply is 0x339A sc_combine_mega_info");
  expect(pkq::ResponseCommandFor(0x339C) == 0x339D,
         "cs_combine_do_mega reply is 0x339D sc_combine_do_mega");
  expect(pkq::ResponseCommandFor(0x339E) == 0x339F,
         "cs_combine_decompose_birds reply is 0x339F");
  expect(pkq::ResponseCommandFor(0x33A0) == 0x33A1,
         "cs_combine_evolution reply is 0x33A1");
  expect(pkq::ResponseCommandFor(0x28EF) == 0x28F0,
         "cs_ger_mirror_info reply is 0x28F0");
  expect(pkq::ResponseCommandFor(0x28F1) == 0x28F2,
         "cs_ger_mirror_convert reply is 0x28F2");
  expect(pkq::ResponseCommandFor(0x28F3) == 0x28F4,
         "cs_ger_mirror_commit reply is 0x28F4");
  expect(pkq::ResponseCommandFor(0x343A) == 0x343B,
         "cs_family_worship reply is 0x343B");
  expect(pkq::ResponseCommandFor(0x343C) == 0x343D,
         "cs_family_worship_fight reply is 0x343D");
  expect(pkq::ResponseCommandFor(0x343E) == 0x343F,
         "cs_family_worship_info reply is 0x343F");
  expect(pkq::ResponseCommandFor(0x3443) == 0x3444,
         "cs_family_worship_limit reply is 0x3444");

  // Server -> client header: 32-bit length, kind byte, then the command id.
  const auto reply_packet = pkq::EncodeResponseFrame(frame);
  const size_t reply_total = reply_packet.size();
  expect(reply_total == pkq::kResponseHeaderSize + frame.payload.size(),
         "response frame size");
  expect((static_cast<uint32_t>(reply_packet[0]) << 24 |
          static_cast<uint32_t>(reply_packet[1]) << 16 |
          static_cast<uint32_t>(reply_packet[2]) << 8 | reply_packet[3]) == reply_total,
         "response length prefix counts itself");
  expect(reply_packet[4] == pkq::kResponseKindPlain, "response kind is plain");
  expect((static_cast<uint16_t>(reply_packet[5]) << 8 | reply_packet[6]) == frame.cmd,
         "response cmd placed after kind");

  expect(pkq::ExpToNext(1) > 0, "exp curve positive");
  expect(pkq::TotalExpToLevel(50) > pkq::TotalExpToLevel(10), "exp curve monotonic");
  // 转生 real rules (B5): base cap 300, +300 per rank, 600 table ceiling.
  expect(pkq::RoleLevelCapForRank(0) == 300, "role level cap starts at 300");
  expect(pkq::RoleLevelCapForRank(1) == 600, "the first 转生 raises the cap to 600");
  expect(pkq::RoleLevelCapForRank(2) == 600, "the client exp table caps the role at 600");
  pkq::Role cap_role;
  cap_role.level = 299;
  cap_role.exp = pkq::ExpToNext(299) - 1;
  cap_role.AddExp(1, &pkq::ExpToNext);
  expect(cap_role.level == 300 && cap_role.exp == 0, "role levels up to the base cap");
  cap_role.AddExp(1000000000u, &pkq::ExpToNext);
  expect(cap_role.level == 300, "role stops at the base cap");
  cap_role.role_rank = 1;
  cap_role.level = 599;
  cap_role.exp = pkq::ExpToNext(599) - 1;
  cap_role.AddExp(1, &pkq::ExpToNext);
  expect(cap_role.level == 600 && cap_role.exp == 0,
         "post-转生 role levels past 300 up to 600");
  cap_role.AddExp(1000000000u, &pkq::ExpToNext);
  expect(cap_role.level == 600, "post-转生 role stops at the 600 table ceiling");

  // Star rating: no stars for a loss, otherwise the HP the team kept.
  pkq::BattleResult star_result;
  star_result.win = true;
  star_result.player_max_hp = 100;
  star_result.player_hp_left = 80;
  expect(pkq::BattleStars(star_result) == 3, "three stars at 80% hp");
  star_result.player_hp_left = 79;
  expect(pkq::BattleStars(star_result) == 2, "two stars below 80% hp");
  star_result.player_hp_left = 39;
  expect(pkq::BattleStars(star_result) == 1, "one star below 40% hp");
  star_result.win = false;
  expect(pkq::BattleStars(star_result) == 0, "no stars for a loss");

  // M46b-0: shared p_action codec. A hurt action targeting slot -1 with a
  // negative HP delta must emit the signed target bit, the u16 flags, and a
  // two-byte two's-complement big-endian varint (FF 85 for -123).
  expect(pkq::SignedVarintSelector(0) == 0, "varint zero has selector 0");
  expect(pkq::SignedVarintSelector(1) == 1, "varint +1 is two bytes");
  expect(pkq::SignedVarintSelector(-1) == 1, "varint -1 is two bytes");
  expect(pkq::SignedVarintSelector(32767) == 1, "varint +32767 fits two bytes");
  expect(pkq::SignedVarintSelector(-32768) == 1, "varint -32768 fits two bytes");
  expect(pkq::SignedVarintSelector(32768) == 2, "varint +32768 needs three bytes");
  expect(pkq::SignedVarintSelector(-32769) == 2, "varint -32769 needs three bytes");
  {
    pkq::FightActionWire hurt;
    hurt.action_id = 51;
    hurt.target = -1;
    hurt.has_flags = true;
    hurt.flags = 0x0020;
    hurt.hp_delta = -123;
    pkq::SerBuffer action_buffer;
    pkq::FightFrameEncoder::WriteAction(&action_buffer, hurt);
    const auto bytes = action_buffer.data();
    const std::vector<uint8_t> expected = {0x00, 0x33, 0x85, 0x08,
                                           0x00, 0x20, 0xFF, 0x85};
    expect(std::vector<uint8_t>(bytes.begin(), bytes.end()) == expected,
           "hurt action encodes target -1, flags 0x20 and delta -123");

    pkq::FightActionWire aoe;
    aoe.action_id = 7;
    aoe.target = 2;
    aoe.target_list = {1, -1, 3};
    pkq::SerBuffer aoe_buffer;
    pkq::FightFrameEncoder::WriteAction(&aoe_buffer, aoe);
    const auto aoe_bytes = aoe_buffer.data();
    const std::vector<uint8_t> aoe_expected = {0x00, 0x07, 0x08, 0x80,
                                              0x03, 0x01, 0xFF, 0x03};
    expect(std::vector<uint8_t>(aoe_bytes.begin(), aoe_bytes.end()) == aoe_expected,
           "action target list selector 2 encodes count and signed slots");
  }

  // M46b-0: a 6v6 frame carries all 12 p_fighter records (62 bytes each) and
  // keeps the player slots positive / enemy slots negative.
  {
    std::vector<pkq::FightActorWire> fighters;
    for (int i = 0; i < 6; ++i) {
      pkq::FightActorWire actor;
      actor.uid = static_cast<uint64_t>(i + 1);
      actor.type_id = static_cast<uint16_t>(2000 + i);
      actor.slot = static_cast<int8_t>(i + 1);
      actor.hp = actor.max_hp = 1000 + i;
      actor.attack = 100 + i;
      actor.speed = 200 + i;
      actor.pos1 = static_cast<uint16_t>(i + 1);
      actor.pos2 = static_cast<uint16_t>(i + 1);
      actor.camp = 0;
      actor.extra = 10 + i;
      fighters.push_back(actor);
    }
    for (int i = 0; i < 6; ++i) {
      pkq::FightActorWire actor;
      actor.uid = static_cast<uint64_t>(100 + i);
      actor.type_id = static_cast<uint16_t>(3000 + i);
      actor.slot = static_cast<int8_t>(-(i + 1));
      actor.hp = actor.max_hp = 900 + i;
      actor.attack = 90 + i;
      actor.speed = 190 + i;
      actor.pos1 = static_cast<uint16_t>(i + 1);
      actor.pos2 = static_cast<uint16_t>(i + 1);
      actor.camp = 1;
      actor.extra = 20 + i;
      fighters.push_back(actor);
    }
    std::vector<pkq::FightActionWire> actions;
    pkq::FightActionWire marker;
    marker.action_id = 10;
    actions.push_back(marker);
    pkq::FightActionWire attack;
    attack.action_id = 21;
    attack.target = 1;
    actions.push_back(attack);
    pkq::FightActionWire hurt;
    hurt.action_id = 51;
    hurt.target = -1;
    hurt.has_flags = true;
    hurt.flags = 0x0020;
    hurt.hp_delta = -77;
    actions.push_back(hurt);

    pkq::SerBuffer frame_buffer;
    pkq::FightFrameEncoder::WriteFightRequest(&frame_buffer, fighters, actions, true);
    pkq::SerBuffer reader;
    reader.raw() = frame_buffer.raw();
    uint16_t count = 0;
    expect(reader.ReadU16(&count) && count == 12, "6v6 frame header counts 12 fighters");
    bool actors_ok = true;
    for (int i = 0; i < 12; ++i) {
      uint64_t uid = 0, hp = 0, max_hp = 0, attack = 0, speed = 0, extra = 0;
      uint16_t type_id = 0, pos1 = 0, pos2 = 0;
      uint8_t slot = 0, camp = 0, field_a = 0, field_b = 0;
      uint32_t harm = 1;
      actors_ok &= reader.ReadU64(&uid) && reader.ReadU16(&type_id) &&
                   reader.ReadU8(&slot) && reader.ReadU64(&hp) &&
                   reader.ReadU64(&max_hp) && reader.ReadU64(&attack) &&
                   reader.ReadU64(&speed) && reader.ReadU16(&pos1) &&
                   reader.ReadU16(&pos2) && reader.ReadU8(&camp) &&
                   reader.ReadU8(&field_a) && reader.ReadU8(&field_b) &&
                   reader.ReadU32(&harm) && reader.ReadU64(&extra);
      actors_ok &= harm == 0;
      if (i < 6) {
        actors_ok &= slot == static_cast<uint8_t>(i + 1) && camp == 0;
      } else {
        actors_ok &= slot == static_cast<uint8_t>(-(i - 5)) && camp == 1;
      }
    }
    expect(actors_ok, "6v6 fighter records preserve slot, camp and 62-byte layout");
    uint32_t action_count = 0;
    expect(reader.ReadU32(&action_count) && action_count == 3, "6v6 frame action count");
    expect(reader.Skip(4 + 4 + 8), "6v6 frame action bytes present");
    uint8_t win = 0;
    expect(reader.ReadU8(&win) && win == 1, "6v6 frame win byte");
    expect(reader.eof(), "6v6 frame has no trailing bytes");
  }

  // M46b-0: deterministic team simulation, buff-aware stats resolver, and slot
  // helpers. Player side is faster so every member acts before the enemy.
  // M46b-1: generated skill metadata covers the full 1483-row table and drives
  // the first effect-primitive planner.
  {
    const pkq::SkillCatalog skill_catalog;
    expect(skill_catalog.skills().size() == 1483, "skill catalog covers 1483 rows");
    expect(skill_catalog.GeneratedOnlyCount() == 0 &&
               skill_catalog.CatalogOnlyCount() == 0,
           "skill catalog has no unmatched rows without a table");
    const pkq::GeneratedSkillEffect* damage =
        pkq::FindGeneratedSkill(12011);
    expect(damage != nullptr &&
               damage->primary_family == pkq::SkillFamily::kDamageSingle &&
               damage->target_shape == pkq::SkillTargetShape::kSingle &&
               damage->ratio_bp == 10000 &&
               (damage->family_mask & pkq::kSkillFamilyMask_DamageSingle) != 0,
           "12011 classified as single damage with 100% ratio");
    const pkq::GeneratedSkillEffect* aoe = pkq::FindGeneratedSkill(15041);
    expect(aoe != nullptr &&
               aoe->primary_family == pkq::SkillFamily::kDamageAoe &&
               aoe->target_shape == pkq::SkillTargetShape::kAoe &&
               aoe->ratio_bp == 7000,
           "15041 classified as AoE damage with 70% ratio");
    const pkq::GeneratedSkillEffect* multi = pkq::FindGeneratedSkill(37154);
    expect(multi != nullptr &&
               (multi->family_mask & pkq::kSkillFamilyMask_MultiHit) != 0 &&
               multi->times == 2,
           "37154 carries multi_hit times=2");
    const pkq::GeneratedSkillEffect* revive = pkq::FindGeneratedSkill(1025);
    expect(revive != nullptr &&
               revive->primary_family == pkq::SkillFamily::kRevive &&
               (revive->family_mask & pkq::kSkillFamilyMask_Heal) != 0 &&
               (revive->family_mask & pkq::kSkillFamilyMask_Energy) != 0,
           "1025 carries revive/heal/energy families");
    const pkq::GeneratedSkillEffect* lifesteal = pkq::FindGeneratedSkill(17061);
    expect(lifesteal != nullptr &&
               (lifesteal->family_mask & pkq::kSkillFamilyMask_Lifesteal) != 0 &&
               lifesteal->ratio_bp == 10000 && lifesteal->percent2_bp == 1000,
           "17061 carries damage and 10% lifesteal");
    const pkq::GeneratedSkillEffect* buff_debuff = pkq::FindGeneratedSkill(43027);
    expect(buff_debuff != nullptr &&
               (buff_debuff->family_mask & pkq::kSkillFamilyMask_BuffDebuff) != 0 &&
               buff_debuff->chance_bp == 3000 && buff_debuff->percent2_bp == 1000 &&
               buff_debuff->duration == 3,
           "43027 carries 30% chance DoT and duration 3");
    const pkq::GeneratedSkillEffect* charge_amaterasu =
        pkq::FindGeneratedSkill(37202);
    const pkq::GeneratedSkillEffect* charge_ougi =
        pkq::FindGeneratedSkill(47199);
    expect(charge_amaterasu != nullptr && charge_ougi != nullptr &&
               (charge_amaterasu->tag_mask & pkq::kSkillTagMask_Charge) != 0 &&
               charge_amaterasu->charge_turns == 1 &&
               charge_amaterasu->times == 20 &&
               charge_amaterasu->percent2_bp == 2500 &&
               (charge_amaterasu->tag_mask &
                pkq::kSkillTagMask_AntiRevive) != 0 &&
               (charge_ougi->tag_mask & pkq::kSkillTagMask_Charge) != 0 &&
               charge_ougi->charge_turns == 1 && charge_ougi->times == 20,
           "37202/47199 carry charge 1 turn, 20 hits, 25% burn and anti-revive");
    const pkq::GeneratedSkillEffect* phoenix_flame =
        pkq::FindGeneratedSkill(38064);
    expect(phoenix_flame != nullptr &&
               phoenix_flame->primary_family ==
                   pkq::SkillFamily::kStatDebuff &&
               phoenix_flame->ratio_bp == 500 &&
               phoenix_flame->ratio2_bp == 38000 &&
               phoenix_flame->percent2_bp == 26000 &&
               phoenix_flame->duration == 2 &&
               (phoenix_flame->condition_mask &
                pkq::kSkillConditionMask_Stack) != 0 &&
               (phoenix_flame->timing_mask &
                (pkq::kSkillTimingMask_BeforeAction |
                 pkq::kSkillTimingMask_AfterAction)) ==
                   (pkq::kSkillTimingMask_BeforeAction |
                    pkq::kSkillTimingMask_AfterAction),
           "38064 carries 5% speed/stack, 260% pre-action burn and 380% marked damage");
    const pkq::GeneratedSkillEffect* chakra13 =
        pkq::FindGeneratedSkill(37213);
    const pkq::GeneratedSkillEffect* chakra17 =
        pkq::FindGeneratedSkill(37217);
    const pkq::GeneratedSkillEffect* chakra20 =
        pkq::FindGeneratedSkill(37220);
    const pkq::GeneratedSkillEffect* chakra23 =
        pkq::FindGeneratedSkill(37223);
    const pkq::GeneratedSkillEffect* chakra15 =
        pkq::FindGeneratedSkill(47215);
    expect(chakra13 != nullptr && chakra17 != nullptr &&
               chakra20 != nullptr && chakra23 != nullptr &&
               chakra15 != nullptr &&
               chakra13->chakra_max == 100 &&
               chakra13->chakra_cost_attack == 15 &&
               chakra13->chakra_cost_damaged == 10 &&
               chakra17->chakra_cost_attack == 30 &&
               chakra17->chakra_cost_damaged == 20 &&
               chakra20->chakra_cost_attack == 50 &&
               chakra20->chakra_cost_damaged == 30 &&
               chakra23->chakra_cost_attack == 120 &&
               chakra23->chakra_cost_damaged == 80 &&
               chakra15->chakra_cost_attack == 0 &&
               chakra15->chakra_cost_damaged == 80,
           "37213/37217/37220/37223/47215 carry parsed chakra caps and costs");
    const pkq::GeneratedSkillEffect* ghost_mark =
        pkq::FindGeneratedSkill(37173);
    const pkq::GeneratedSkillEffect* ghost_chance =
        pkq::FindGeneratedSkill(37174);
    const pkq::GeneratedSkillEffect* ghost_power =
        pkq::FindGeneratedSkill(37175);
    const pkq::GeneratedSkillEffect* ghost_mark_ii =
        pkq::FindGeneratedSkill(47174);
    expect(ghost_mark != nullptr && ghost_chance != nullptr &&
               ghost_power != nullptr && ghost_mark_ii != nullptr &&
               ghost_mark->ratio_bp == 3000 &&
               ghost_mark->chance_bp == 5000 &&
               ghost_mark->duration == 2 &&
               ghost_chance->percent_bp == 10000 &&
               ghost_power->ratio_bp == 5000 &&
               ghost_mark_ii->ratio_bp == 7500,
           "37173/37174/37175/47174 carry ghost mark chance/power/duration");
    const pkq::GeneratedSkillEffect* edo_body =
        pkq::FindGeneratedSkill(47193);
    const pkq::GeneratedSkillEffect* edo_super =
        pkq::FindGeneratedSkill(38085);
    const pkq::GeneratedSkillEffect* star_core =
        pkq::FindGeneratedSkill(37236);
    const pkq::GeneratedSkillEffect* star_core_ii =
        pkq::FindGeneratedSkill(47234);
    expect(edo_body != nullptr && edo_super != nullptr &&
               star_core != nullptr && star_core_ii != nullptr &&
               edo_body->primary_family == pkq::SkillFamily::kRevive &&
               edo_super->primary_family == pkq::SkillFamily::kRevive &&
               star_core->primary_family == pkq::SkillFamily::kRevive &&
               star_core_ii->primary_family == pkq::SkillFamily::kRevive &&
               (edo_body->condition_mask &
                pkq::kSkillConditionMask_State) != 0 &&
               (edo_super->condition_mask &
                pkq::kSkillConditionMask_State) != 0 &&
               (star_core->condition_mask &
                pkq::kSkillConditionMask_State) != 0 &&
               (star_core_ii->condition_mask &
                pkq::kSkillConditionMask_State) != 0 &&
               edo_super->multiplier_bp == 50000 &&
               (star_core->stat_mask & pkq::kSkillStatMask_Hp) != 0 &&
               (star_core_ii->stat_mask & pkq::kSkillStatMask_Hp) != 0,
           "47193/38085/37236/47234 carry state-gated special revive metadata");
    const pkq::GeneratedSkillEffect* shadow_dodge =
        pkq::FindGeneratedSkill(37176);
    const pkq::GeneratedSkillEffect* shadow_up =
        pkq::FindGeneratedSkill(37178);
    const pkq::GeneratedSkillEffect* shadow_curse =
        pkq::FindGeneratedSkill(37177);
    const pkq::GeneratedSkillEffect* twilight_stand =
        pkq::FindGeneratedSkill(47175);
    expect(shadow_dodge != nullptr && shadow_up != nullptr &&
               shadow_curse != nullptr && twilight_stand != nullptr &&
               shadow_dodge->primary_family == pkq::SkillFamily::kPassive &&
               shadow_up->primary_family == pkq::SkillFamily::kPassive &&
               (shadow_dodge->stat_mask & pkq::kSkillStatMask_Dodge) != 0 &&
               (shadow_dodge->condition_mask &
                pkq::kSkillConditionMask_Dodge) != 0 &&
               shadow_dodge->percent_bp == 2000 &&
               shadow_up->percent_bp == 3000 &&
               (shadow_curse->timing_mask &
                pkq::kSkillTimingMask_OnDodge) != 0 &&
               shadow_curse->multiplier_bp == 20000 &&
               (twilight_stand->stat_mask &
                pkq::kSkillStatMask_Dodge) != 0 &&
               twilight_stand->percent_bp == 5500 &&
               (twilight_stand->timing_mask &
                pkq::kSkillTimingMask_OnDodge) != 0 &&
               twilight_stand->multiplier_bp == 20000,
           "37176/37178 grant dodge chance and 37177/47175 redirect dodged hits");
    const pkq::GeneratedSkillEffect* sun_summon =
        pkq::FindGeneratedSkill(37237);
    const pkq::GeneratedSkillEffect* sun_flare =
        pkq::FindGeneratedSkill(37238);
    const pkq::GeneratedSkillEffect* sun_attack_up =
        pkq::FindGeneratedSkill(37240);
    const pkq::GeneratedSkillEffect* sun_attack_up_ii =
        pkq::FindGeneratedSkill(37241);
    const pkq::GeneratedSkillEffect* super_sun =
        pkq::FindGeneratedSkill(47235);
    const uint32_t sun_timing = pkq::kSkillTimingMask_OnEnter |
                                pkq::kSkillTimingMask_AfterAction |
                                pkq::kSkillTimingMask_NormalAttack;
    expect(sun_summon != nullptr && sun_flare != nullptr &&
               sun_attack_up != nullptr && sun_attack_up_ii != nullptr &&
               super_sun != nullptr &&
               sun_summon->primary_family == pkq::SkillFamily::kTrigger &&
               (sun_summon->timing_mask & sun_timing) == sun_timing &&
               sun_summon->multiplier_bp == 30000 &&
               sun_flare->multiplier_bp == 50000 &&
               sun_attack_up->primary_family ==
                   pkq::SkillFamily::kComboChase &&
               sun_attack_up_ii->primary_family ==
                   pkq::SkillFamily::kComboChase &&
               super_sun->primary_family == pkq::SkillFamily::kTrigger &&
               (super_sun->timing_mask & sun_timing) == sun_timing &&
               super_sun->multiplier_bp == 50000 &&
               super_sun->times == 2,
           "37237/37238/37240/37241/47235 carry sun summon metadata");
    const pkq::GeneratedSkillEffect* link_50 =
        pkq::FindGeneratedSkill(15034);
    const pkq::GeneratedSkillEffect* link_70 =
        pkq::FindGeneratedSkill(17254);
    const pkq::GeneratedSkillEffect* link_100 =
        pkq::FindGeneratedSkill(27254);
    const pkq::GeneratedSkillEffect* link_100_alt =
        pkq::FindGeneratedSkill(27146);
    const pkq::GeneratedSkillEffect* link_amp_50 =
        pkq::FindGeneratedSkill(17255);
    const pkq::GeneratedSkillEffect* link_amp_100 =
        pkq::FindGeneratedSkill(27255);
    const pkq::GeneratedSkillEffect* link_plus_one =
        pkq::FindGeneratedSkill(17256);
    const pkq::GeneratedSkillEffect* link_all =
        pkq::FindGeneratedSkill(27256);
    expect(link_50 != nullptr && link_70 != nullptr &&
               link_100 != nullptr && link_100_alt != nullptr &&
               link_amp_50 != nullptr && link_amp_100 != nullptr &&
               link_plus_one != nullptr && link_all != nullptr &&
               link_50->percent_bp == 5000 &&
               (link_50->timing_mask & pkq::kSkillTimingMask_Ultimate) != 0 &&
               link_70->percent_bp == 7000 &&
               link_100->percent_bp == 10000 &&
               link_100_alt->percent_bp == 10000 &&
               link_amp_50->ratio_bp == 5000 &&
               link_amp_100->multiplier_bp == 20000 &&
               link_plus_one->primary_family == pkq::SkillFamily::kPassive &&
               link_all->target_shape == pkq::SkillTargetShape::kAoe,
           "15034/17254/27254/27146 and link upgrades carry metadata");
    const pkq::GeneratedSkillEffect* duel_base =
        pkq::FindGeneratedSkill(37132);
    const pkq::GeneratedSkillEffect* duel_old =
        pkq::FindGeneratedSkill(47134);
    const pkq::GeneratedSkillEffect* duel_chase =
        pkq::FindGeneratedSkill(37134);
    const pkq::GeneratedSkillEffect* duel_crit =
        pkq::FindGeneratedSkill(37135);
    const pkq::GeneratedSkillEffect* duel_always_crit =
        pkq::FindGeneratedSkill(37138);
    const pkq::GeneratedSkillEffect* duel_contest =
        pkq::FindGeneratedSkill(47136);
    expect(duel_base != nullptr && duel_old != nullptr &&
               duel_chase != nullptr && duel_crit != nullptr &&
               duel_always_crit != nullptr && duel_contest != nullptr &&
               duel_base->primary_family == pkq::SkillFamily::kComboChase &&
               duel_old->primary_family == pkq::SkillFamily::kComboChase &&
               (duel_base->timing_mask &
                pkq::kSkillTimingMask_NormalAttack) != 0 &&
               (duel_base->condition_mask &
                pkq::kSkillConditionMask_Round) != 0 &&
               duel_base->times == 15 && duel_old->times == 15 &&
               duel_chase->chance_bp == 1000 &&
               duel_crit->percent_bp == 3000 &&
               (duel_always_crit->stat_mask &
                pkq::kSkillStatMask_Crit) != 0 &&
               duel_contest->chance_bp == 3500 &&
               (duel_contest->timing_mask &
                pkq::kSkillTimingMask_AfterAttack) != 0,
           "37132/47134 and duel upgrades carry metadata");
    const pkq::GeneratedSkillEffect* moon_self =
        pkq::FindGeneratedSkill(37257);
    const pkq::GeneratedSkillEffect* moon_super =
        pkq::FindGeneratedSkill(47255);
    const pkq::GeneratedSkillEffect* sun_scorch =
        pkq::FindGeneratedSkill(47238);
    expect(moon_self != nullptr && moon_super != nullptr &&
               sun_scorch != nullptr &&
               (moon_self->tag_mask & pkq::kSkillTagMask_ControlImmune) != 0 &&
               (moon_self->timing_mask & pkq::kSkillTimingMask_OnEnter) != 0 &&
               (moon_super->tag_mask &
                pkq::kSkillTagMask_ControlImmune) != 0 &&
               (moon_super->tag_mask & pkq::kSkillTagMask_TargetAlly) != 0 &&
               (moon_super->stat_mask & pkq::kSkillStatMask_Speed) != 0 &&
               sun_scorch->multiplier_bp == 40000 &&
               (sun_scorch->timing_mask &
                pkq::kSkillTimingMask_NormalAttack) != 0 &&
               (sun_scorch->condition_mask & pkq::kSkillConditionMask_Stack) !=
                   0 &&
               (sun_scorch->tag_mask & pkq::kSkillTagMask_Dot) != 0,
           "37257/47255 moon guards and 47238 sun scorch carry metadata");
    const pkq::GeneratedSkillEffect* ultimate_moon =
        pkq::FindGeneratedSkill(38014);
    expect(ultimate_moon != nullptr &&
               ultimate_moon->target_shape == pkq::SkillTargetShape::kAoe &&
               (ultimate_moon->timing_mask &
                pkq::kSkillTimingMask_OnEnter) != 0 &&
               (ultimate_moon->condition_mask &
                pkq::kSkillConditionMask_State) != 0,
           "38014 ultimate moon carries on-enter state metadata");
    const pkq::GeneratedSkillEffect* ultimate_day =
        pkq::FindGeneratedSkill(38015);
    expect(ultimate_day != nullptr &&
               ultimate_day->multiplier_bp == 100000 &&
               (ultimate_day->timing_mask &
                (pkq::kSkillTimingMask_NormalAttack |
                 pkq::kSkillTimingMask_OnDamaged)) ==
                   (pkq::kSkillTimingMask_NormalAttack |
                    pkq::kSkillTimingMask_OnDamaged) &&
               (ultimate_day->condition_mask &
                (pkq::kSkillConditionMask_State |
                 pkq::kSkillConditionMask_Stack)) ==
                   (pkq::kSkillConditionMask_State |
                    pkq::kSkillConditionMask_Stack),
           "38015 ultimate day carries 10x sun metadata");
    const pkq::GeneratedSkillEffect* flame_space =
        pkq::FindGeneratedSkill(38073);
    expect(flame_space != nullptr &&
               flame_space->times == 15 &&
               flame_space->percent_bp == 3500 &&
               (flame_space->timing_mask &
                (pkq::kSkillTimingMask_NormalAttack |
                 pkq::kSkillTimingMask_AfterAttack |
                 pkq::kSkillTimingMask_OnDamaged)) ==
                   (pkq::kSkillTimingMask_NormalAttack |
                    pkq::kSkillTimingMask_AfterAttack |
                    pkq::kSkillTimingMask_OnDamaged) &&
               (flame_space->condition_mask &
                (pkq::kSkillConditionMask_State |
                 pkq::kSkillConditionMask_Round)) ==
                   (pkq::kSkillConditionMask_State |
                    pkq::kSkillConditionMask_Round),
           "38073 flame space carries 15-hit and 35% metadata");
    const pkq::GeneratedSkillEffect* flame_boost =
        pkq::FindGeneratedSkill(38074);
    expect(flame_boost != nullptr && flame_boost->multiplier_bp == 30000 &&
               flame_boost->times == 10,
           "38074 flame boost carries 3x damage and 10-attack metadata");
    const pkq::GeneratedSkillEffect* flame_curse =
        pkq::FindGeneratedSkill(38075);
    expect(flame_curse != nullptr && flame_curse->duration == 2 &&
               flame_curse->ratio2_bp == 40000 &&
               (flame_curse->timing_mask & pkq::kSkillTimingMask_OnDeath) != 0,
           "38075 flame curse carries 2-round ghost and 400% metadata");
    const pkq::GeneratedSkillEffect* star_core_38013 =
        pkq::FindGeneratedSkill(38013);
    expect(star_core_38013 != nullptr && star_core_38013->percent_bp == 7000 &&
               (star_core_38013->timing_mask & pkq::kSkillTimingMask_OnDeath) != 0 &&
               (star_core_38013->condition_mask & pkq::kSkillConditionMask_State) != 0,
           "38013 ultimate star core carries 70% mitigation metadata");
    for (uint16_t id : {uint16_t{17337}, uint16_t{27337}}) {
      const pkq::GeneratedSkillEffect* clone = pkq::FindGeneratedSkill(id);
      expect(clone != nullptr &&
                 clone->primary_family == pkq::SkillFamily::kPassive &&
                 (clone->timing_mask & pkq::kSkillTimingMask_OnEnter) != 0 &&
                 (clone->stat_mask & pkq::kSkillStatMask_AdvanceLevel) != 0,
             "17337/27337 clone I carry on-enter advance-level metadata");
    }
    for (uint16_t id : {uint16_t{17333}, uint16_t{17334}, uint16_t{17335},
                        uint16_t{17336}, uint16_t{17338}, uint16_t{27333},
                        uint16_t{27334}, uint16_t{27335}, uint16_t{27336},
                        uint16_t{27338}}) {
      const pkq::GeneratedSkillEffect* upgrade = pkq::FindGeneratedSkill(id);
      expect(upgrade != nullptr &&
                 upgrade->primary_family == pkq::SkillFamily::kPassive &&
                 (upgrade->stat_mask & pkq::kSkillStatMask_AdvanceLevel) != 0,
             "clone II-VI upgrades carry advance-level metadata");
    }
    const pkq::GeneratedSkillEffect* duel_last_stand =
        pkq::FindGeneratedSkill(37137);
    const pkq::GeneratedSkillEffect* duel_last_stand_ii =
        pkq::FindGeneratedSkill(47137);
    const pkq::GeneratedSkillEffect* duel_courage =
        pkq::FindGeneratedSkill(37140);
    const pkq::GeneratedSkillEffect* duel_again =
        pkq::FindGeneratedSkill(37142);
    const pkq::GeneratedSkillEffect* duel_veteran =
        pkq::FindGeneratedSkill(47139);
    expect(duel_last_stand != nullptr && duel_last_stand_ii != nullptr &&
               duel_courage != nullptr && duel_again != nullptr &&
               duel_veteran != nullptr &&
               duel_last_stand->primary_family ==
                   pkq::SkillFamily::kRevive &&
               duel_last_stand_ii->primary_family ==
                   pkq::SkillFamily::kRevive &&
               duel_last_stand->times == 3 &&
               duel_last_stand_ii->times == 3 &&
               duel_courage->multiplier_bp == 20000 &&
               (duel_courage->condition_mask &
                pkq::kSkillConditionMask_Stack) != 0 &&
               duel_again->primary_family ==
                   pkq::SkillFamily::kComboChase &&
               duel_veteran->multiplier_bp == 25000 &&
               (duel_veteran->condition_mask &
                pkq::kSkillConditionMask_Stack) != 0,
           "37137/47137/37140/37142/47139 duel upgrades carry metadata");
    const pkq::GeneratedSkillEffect* lunar_stance =
        pkq::FindGeneratedSkill(37259);
    expect(lunar_stance != nullptr &&
               lunar_stance->primary_family == pkq::SkillFamily::kControl &&
               lunar_stance->target_shape == pkq::SkillTargetShape::kAoe &&
               (lunar_stance->timing_mask &
                pkq::kSkillTimingMask_RoundStart) != 0 &&
               (lunar_stance->condition_mask &
                pkq::kSkillConditionMask_State) != 0 &&
               (lunar_stance->condition_mask &
                pkq::kSkillConditionMask_Round) != 0,
           "37259 lunar stance carries round-start state metadata");
    const pkq::GeneratedSkillEffect* control = pkq::FindGeneratedSkill(27203);
    expect(control != nullptr &&
               (control->family_mask & pkq::kSkillFamilyMask_Control) != 0 &&
               control->chance_bp == 2000,
           "27203 carries 20% control chance");
    const pkq::GeneratedSkillEffect* shield = pkq::FindGeneratedSkill(43028);
    expect(shield != nullptr &&
               (shield->family_mask & pkq::kSkillFamilyMask_Shield) != 0 &&
               shield->ratio_bp == 3000 && shield->duration == 3,
           "43028 carries 30% shield for 3 rounds");
    const pkq::GeneratedSkillEffect* energy = pkq::FindGeneratedSkill(1003);
    expect(energy != nullptr &&
               energy->primary_family == pkq::SkillFamily::kEnergy,
           "1003 classified as energy");
    const pkq::GeneratedSkillEffect* energy_max = pkq::FindGeneratedSkill(1005);
    const pkq::GeneratedSkillEffect* energy_restore = pkq::FindGeneratedSkill(17214);
    const pkq::GeneratedSkillEffect* energy_drain = pkq::FindGeneratedSkill(15024);
    const pkq::GeneratedSkillEffect* self_mitigation = pkq::FindGeneratedSkill(37233);
    const pkq::GeneratedSkillEffect* lightning_double = pkq::FindGeneratedSkill(37293);
    const pkq::GeneratedSkillEffect* always_double = pkq::FindGeneratedSkill(38033);
    const pkq::GeneratedSkillEffect* negate_passive = pkq::FindGeneratedSkill(37195);
    const pkq::GeneratedSkillEffect* jade7 = pkq::FindGeneratedSkill(37053);
    const pkq::GeneratedSkillEffect* jade8 = pkq::FindGeneratedSkill(47054);
    const pkq::GeneratedSkillEffect* negate_stun = pkq::FindGeneratedSkill(43021);
    const pkq::GeneratedSkillEffect* invuln_enter = pkq::FindGeneratedSkill(38033);
    const pkq::GeneratedSkillEffect* invuln_ult = pkq::FindGeneratedSkill(17213);
    const pkq::GeneratedSkillEffect* heal_reduce = pkq::FindGeneratedSkill(17224);
    const pkq::GeneratedSkillEffect* heal_proc = pkq::FindGeneratedSkill(2003);
    const pkq::GeneratedSkillEffect* silence_skill = pkq::FindGeneratedSkill(37282);
    expect(silence_skill != nullptr &&
               (silence_skill->tag_mask & pkq::kSkillTagMask_Silence) != 0 &&
               heal_reduce != nullptr &&
               heal_reduce->primary_family == pkq::SkillFamily::kDamageSingle &&
               (heal_reduce->tag_mask & pkq::kSkillTagMask_HealReduction) != 0 &&
               heal_proc != nullptr &&
               heal_proc->primary_family == pkq::SkillFamily::kHeal &&
               heal_proc->chance_bp == 200 && heal_proc->percent2_bp == 1000,
           "17224 is damage + heal reduction and 2003 carries 2% proc / 10% heal");
    expect(jade7 != nullptr && jade7->charge_count == 7 &&
               (jade7->tag_mask & pkq::kSkillTagMask_JadeShield) != 0 &&
               jade8 != nullptr && jade8->charge_count == 8 &&
               negate_stun != nullptr &&
               (negate_stun->tag_mask & pkq::kSkillTagMask_NegateStun) != 0 &&
               invuln_enter != nullptr &&
               (invuln_enter->tag_mask & pkq::kSkillTagMask_Invulnerable) != 0 &&
               invuln_enter->duration == 1 && invuln_ult != nullptr &&
               (invuln_ult->tag_mask & pkq::kSkillTagMask_Invulnerable) != 0 &&
               invuln_ult->duration == 1,
           "37053/47054 carry 7/8 龙之宝玉 charges");
    expect(negate_passive != nullptr &&
               (negate_passive->tag_mask &
                pkq::kSkillTagMask_DamageNegate) != 0 &&
               negate_passive->chance_bp == 1000,
           "37195 carries the damage_negate tag and 10% chance");
    expect(energy_max != nullptr &&
               (energy_max->stat_mask & pkq::kSkillStatMask_EnergyMax) != 0 &&
               energy_restore != nullptr && energy_restore->energy_value == 25 &&
               energy_drain != nullptr && energy_drain->energy_value == -50 &&
               energy_drain->chance_bp == 5000 &&
               self_mitigation != nullptr &&
               (self_mitigation->tag_mask &
                pkq::kSkillTagMask_SelfMitigation) != 0 &&
               lightning_double != nullptr &&
               lightning_double->multiplier_bp == 20000 &&
               lightning_double->chance_bp == 2000 &&
               always_double != nullptr &&
               always_double->multiplier_bp == 20000,
           "energy metadata carries EnergyMax stat and signed N点能量 deltas");
    const pkq::GeneratedSkillEffect* reflect3 = pkq::FindGeneratedSkill(27233);
    const pkq::GeneratedSkillEffect* reflect2 = pkq::FindGeneratedSkill(17233);
    const pkq::GeneratedSkillEffect* reflect_aura = pkq::FindGeneratedSkill(21301);
    expect(reflect3 != nullptr && reflect3->reflect_bp == 30000 &&
               reflect2 != nullptr && reflect2->reflect_bp == 20000 &&
               reflect_aura != nullptr && reflect_aura->reflect_bp == 2100,
           "reflect-family descriptions carry 3x/2x/21% reflect_bp");
    const pkq::GeneratedSkillEffect* pre_ult = pkq::FindGeneratedSkill(17243);
    const pkq::GeneratedSkillEffect* chase_normal = pkq::FindGeneratedSkill(43017);
    const pkq::GeneratedSkillEffect* chase_ult = pkq::FindGeneratedSkill(17328);
    const pkq::GeneratedSkillEffect* post_ult_control = pkq::FindGeneratedSkill(43024);
    const pkq::GeneratedSkillEffect* dispel_both = pkq::FindGeneratedSkill(17284);
    const pkq::GeneratedSkillEffect* low_hp_cond = pkq::FindGeneratedSkill(17263);
    expect(pre_ult != nullptr &&
               (pre_ult->timing_mask & pkq::kSkillTimingMask_BeforeUltimate) != 0 &&
               chase_normal != nullptr &&
               (chase_normal->timing_mask & pkq::kSkillTimingMask_NormalAttack) != 0 &&
               chase_ult != nullptr &&
               (chase_ult->timing_mask & pkq::kSkillTimingMask_Ultimate) != 0 &&
               post_ult_control != nullptr &&
               (post_ult_control->timing_mask &
                pkq::kSkillTimingMask_AfterUltimate) != 0 &&
               dispel_both != nullptr &&
               (dispel_both->timing_mask & pkq::kSkillTimingMask_BeforeUltimate) != 0 &&
               low_hp_cond != nullptr &&
               (low_hp_cond->condition_mask &
                pkq::kSkillConditionMask_LowHpTarget) != 0,
           "generated timing/condition masks cover before/after ultimate and normal attacks");
    const pkq::GeneratedSkillEffect* ult_coeff = pkq::FindGeneratedSkill(12013);
    expect(ult_coeff != nullptr && ult_coeff->primary_family == pkq::SkillFamily::kPassive &&
               (ult_coeff->stat_mask & pkq::kSkillStatMask_DamageCoefficient) != 0 &&
               ult_coeff->ratio_bp == 21200 &&
               low_hp_cond != nullptr && low_hp_cond->percent_bp == 2000 &&
               low_hp_cond->multiplier_bp == 30000,
           "12013 carries the 212% ultimate coefficient and 17263 the 20% 3x conditional");
    const pkq::GeneratedSkillEffect* aura_stats = pkq::FindGeneratedSkill(1028);
    const pkq::GeneratedSkillEffect* aura_hp = pkq::FindGeneratedSkill(1040);
    const pkq::GeneratedSkillEffect* flat_hp_aura = pkq::FindGeneratedSkill(5000);
    const pkq::GeneratedSkillEffect* flat_attack_aura = pkq::FindGeneratedSkill(5001);
    const pkq::GeneratedSkillEffect* aura_damage = pkq::FindGeneratedSkill(8004);
    const pkq::GeneratedSkillEffect* aura_mitigation = pkq::FindGeneratedSkill(8006);
    const pkq::GeneratedSkillEffect* aura_phoenix = pkq::FindGeneratedSkill(38063);
    expect(aura_stats != nullptr &&
               (aura_stats->stat_mask & pkq::kSkillStatMask_Attack) != 0 &&
               (aura_stats->stat_mask & pkq::kSkillStatMask_Hp) != 0 &&
               aura_hp != nullptr &&
               (aura_hp->stat_mask & pkq::kSkillStatMask_Hp) != 0 &&
               aura_damage != nullptr &&
               (aura_damage->stat_mask & pkq::kSkillStatMask_DamageValue) != 0 &&
               aura_mitigation != nullptr &&
               (aura_mitigation->timing_mask & pkq::kSkillTimingMask_OnEnter) != 0 &&
               aura_phoenix != nullptr &&
               (aura_phoenix->stat_mask & pkq::kSkillStatMask_DamageValue) != 0 &&
               flat_hp_aura != nullptr && flat_hp_aura->flat_value == 20000000 &&
               flat_attack_aura != nullptr &&
               flat_attack_aura->flat_value == 8000000,
           "on-enter aura stat masks cover attack/HP/outgoing damage/mitigation and flat values");
    const pkq::GeneratedSkillEffect* combo = pkq::FindGeneratedSkill(43001);
    expect(combo != nullptr &&
               combo->primary_family == pkq::SkillFamily::kComboChase &&
               combo->chance_bp == 1000 && combo->times == 1,
           "43001 carries 10% combo chase trigger");
    const pkq::GeneratedSkillEffect* reflect_link =
        pkq::FindGeneratedSkill(27235);
    const pkq::GeneratedSkillEffect* dodge_charge =
        pkq::FindGeneratedSkill(43029);
    const pkq::GeneratedSkillEffect* crit_proc =
        pkq::FindGeneratedSkill(17204);
    const pkq::GeneratedSkillEffect* crit_buff =
        pkq::FindGeneratedSkill(17173);
    const pkq::GeneratedSkillEffect* resource_balance =
        pkq::FindGeneratedSkill(37122);
    const pkq::GeneratedSkillEffect* resource_balance2 =
        pkq::FindGeneratedSkill(47118);
    expect(reflect_link != nullptr &&
               (reflect_link->timing_mask & pkq::kSkillTimingMask_OnDamaged) != 0 &&
               (reflect_link->tag_mask & pkq::kSkillTagMask_ReflectLink) != 0 &&
               reflect_link->percent_bp == 5000 &&
               dodge_charge != nullptr &&
               (dodge_charge->timing_mask & pkq::kSkillTimingMask_OnDodge) != 0 &&
               (dodge_charge->tag_mask & pkq::kSkillTagMask_DodgeCharge) != 0 &&
               dodge_charge->multiplier_bp == 20000 &&
               crit_proc != nullptr &&
               (crit_proc->timing_mask & pkq::kSkillTimingMask_OnCrit) != 0 &&
               crit_proc->energy_value == 100 && crit_proc->times == 4 &&
               (crit_proc->condition_mask & pkq::kSkillConditionMask_Crit) != 0 &&
               crit_buff != nullptr &&
               (crit_buff->timing_mask & pkq::kSkillTimingMask_OnCrit) == 0 &&
               (crit_buff->timing_mask & pkq::kSkillTimingMask_Ultimate) != 0 &&
               (crit_buff->condition_mask & pkq::kSkillConditionMask_Crit) != 0 &&
               resource_balance != nullptr && resource_balance2 != nullptr &&
               (resource_balance->timing_mask & pkq::kSkillTimingMask_RoundEnd) != 0 &&
               (resource_balance->tag_mask &
                pkq::kSkillTagMask_ResourceEqualize) != 0,
           "on_damaged/on_crit/on_dodge/round_end metadata and tags generated");
    expect(pkq::FindGeneratedSkill(static_cast<uint16_t>(65535)) == nullptr,
           "unknown generated skill id returns null");

    const pkq::SkillDef* skill12011 = skill_catalog.Find(12011);
    const auto primitives12011 = pkq::BuildSkillPrimitives(*skill12011);
    expect(primitives12011.size() == 1 &&
               primitives12011[0].kind == pkq::SkillPrimitiveKind::kDamage &&
               primitives12011[0].basis_points == 10000 &&
               primitives12011[0].target_shape == pkq::SkillTargetShape::kSingle,
           "12011 primitive plan is one 100% single damage");
    const auto primitives15041 =
        pkq::BuildSkillPrimitives(*skill_catalog.Find(15041));
    expect(primitives15041.size() == 1 &&
               primitives15041[0].kind == pkq::SkillPrimitiveKind::kDamage &&
               primitives15041[0].basis_points == 7000 &&
               primitives15041[0].target_shape == pkq::SkillTargetShape::kAoe,
           "15041 primitive plan is one 70% AoE damage");
    const auto primitives37154 =
        pkq::BuildSkillPrimitives(*skill_catalog.Find(37154));
    bool has_multi_hit = false;
    for (const pkq::SkillPrimitive& p : primitives37154) {
      has_multi_hit |= p.kind == pkq::SkillPrimitiveKind::kMultiHit &&
                       p.times == 2 && p.basis_points == 0;
    }
    expect(has_multi_hit, "37154 primitive plan has a 2-hit multi-hit");
    const auto primitives17061 =
        pkq::BuildSkillPrimitives(*skill_catalog.Find(17061));
    bool has_lifesteal = false;
    for (const pkq::SkillPrimitive& p : primitives17061) {
      has_lifesteal |= p.kind == pkq::SkillPrimitiveKind::kLifesteal &&
                       p.basis_points == 1000;
    }
    expect(has_lifesteal, "17061 primitive plan has a 10% lifesteal");
    const auto primitives1007 =
        pkq::BuildSkillPrimitives(*skill_catalog.Find(1007));
    bool has_attack_buff = false;
    for (const pkq::SkillPrimitive& p : primitives1007) {
      has_attack_buff |= p.kind == pkq::SkillPrimitiveKind::kStatBuff &&
                         p.basis_points == 1000 &&
                         (p.stat_mask & pkq::kSkillStatMask_Attack) != 0;
    }
    expect(has_attack_buff, "1007 primitive plan has +10% attack stat buff");
    const auto primitives43027 =
        pkq::BuildSkillPrimitives(*skill_catalog.Find(43027));
    bool has_dot = false;
    for (const pkq::SkillPrimitive& p : primitives43027) {
      has_dot |= p.kind == pkq::SkillPrimitiveKind::kBuffDebuff &&
                 p.basis_points == 1000 && p.chance_bp == 3000 &&
                 p.duration == 3;
    }
    expect(has_dot, "43027 primitive plan has chance-based 3-round DoT");
  }

  // M46b-0: GerProto skill slots flow into BattleActor for the future engine.
  {
    pkq::GerProto proto;
    proto.type_id = 2010;
    proto.name = "草伊布";
    proto.hp = 239;
    proto.attack = 24;
    proto.skill_ids = {12011, 12012, 0, 0, 12013, 0, 1003, 0, 0, 0, 0, 0, 1024};
    const pkq::BattleActor actor = pkq::MakeActor(proto, 1);
    expect(actor.skill_ids.size() == 5 && actor.skill_ids[0] == 12011 &&
               actor.skill_ids[2] == 12013 && actor.skill_ids[3] == 1003 &&
               actor.skill_ids[4] == 1024,
           "MakeActor carries non-zero general skill slots");
    expect(proto.SkillId(1) == 12011 && proto.SkillId(5) == 12013 &&
               proto.SkillId(7) == 1003 && proto.SkillId(100) == 1024,
           "GerProto exposes skill1/skill5/skill7/skill100 slots");
  }

  // M46d: awakeSkill / roletalent / medal_skill metadata merge. Auxiliary
  // sources stay separated in their own lookups so overlapping ids cannot
  // shadow main skill rows or change existing seeded battles.
  {
    const pkq::SkillCatalog skill_catalog;
    expect(skill_catalog.AwakeCount() == 191 && skill_catalog.TalentPointCount() == 4920 &&
               skill_catalog.MedalSkillCount() == 30,
           "SkillCatalog exposes all awake, talent point and medal metadata");
    const pkq::SkillDef* main_1101 = skill_catalog.Find(1101);
    const pkq::SkillDef* awake_1101 = skill_catalog.FindAwake(1101);
    expect(main_1101 != nullptr && awake_1101 != nullptr && main_1101 != awake_1101,
           "awake 1101 is distinct from main skill 1101");
    expect(main_1101 != nullptr && main_1101->source == pkq::SkillSource::kMain &&
               main_1101->flat_value == 12000 && !main_1101->HasSource(pkq::SkillSource::kMedal),
           "main 1101 keeps its own stats and namespace");
    expect(awake_1101 != nullptr && awake_1101->source == pkq::SkillSource::kAwake &&
               !awake_1101->HasSource(pkq::SkillSource::kMain) &&
               awake_1101->primary_family == pkq::SkillFamily::kStatBuff &&
               awake_1101->flat_value == 5000 &&
               awake_1101->HasStat(pkq::kSkillStatMask_Attack),
           "awake 1101 carries its own attack flat buff");
    const pkq::GeneratedAwakeSkillEffect* generated_awake =
        pkq::FindGeneratedAwakeSkill(1101);
    expect(generated_awake != nullptr && generated_awake->rank == 1 &&
               generated_awake->value1 == 5000.0f && generated_awake->value2 == 0.0f,
           "generated awake row keeps raw rank and value columns");
    const pkq::SkillDef* awake_1201 = skill_catalog.FindAwake(1201);
    expect(awake_1201 != nullptr && awake_1201->flat_value == 50000 &&
               awake_1201->HasStat(pkq::kSkillStatMask_Hp),
           "awake 1201 converts 血量 description to a 生命 flat buff");
    const pkq::SkillDef* awake_3101 = skill_catalog.FindAwake(3101);
    expect(awake_3101 != nullptr && awake_3101->primary_family == pkq::SkillFamily::kAura &&
               awake_3101->percent_bp == 3000 &&
               awake_3101->HasTiming(pkq::kSkillTimingMask_OnEnter),
           "awake 3101 keeps its enter-battle 30% team attack aura");
    const pkq::SkillDef* awake_5101 = skill_catalog.FindAwake(5101);
    expect(awake_5101 != nullptr && awake_5101->primary_family == pkq::SkillFamily::kControl &&
               awake_5101->percent_bp == 200 && awake_5101->duration == 1,
           "awake 5101 keeps its ultimate freeze chance and duration");
    expect(skill_catalog.FindAwake(12011) == nullptr && skill_catalog.Find(9999) == nullptr,
           "auxiliary lookups stay restricted to their own namespaces");

    const pkq::SkillDef* talent_51001 = skill_catalog.FindTalentPoint(51001);
    const pkq::SkillDef* talent_81001 = skill_catalog.FindTalentPoint(81001);
    expect(talent_51001 != nullptr &&
               talent_51001->source == pkq::SkillSource::kTalentPoint &&
               talent_51001->primary_family == pkq::SkillFamily::kAura &&
               talent_51001->percent_bp == 100 &&
               talent_51001->HasStat(pkq::kSkillStatMask_Attack),
           "talent point 51001 carries its 1% team attack aura");
    expect(talent_81001 != nullptr &&
               talent_81001->primary_family == pkq::SkillFamily::kEnergy &&
               talent_81001->energy_value == -10,
           "talent point 81001 carries its -10 round energy drain");
    expect(skill_catalog.FindTalentPoint(11001) != nullptr &&
               skill_catalog.FindTalentPoint(999999) == nullptr,
           "talent point lookup handles 32-bit point ids");
    const pkq::GeneratedTalentPointEffect* generated_talent =
        pkq::FindGeneratedTalentPoint(11001);
    expect(generated_talent != nullptr && generated_talent->talent_id == 11000 &&
               generated_talent->level == 1 && generated_talent->update_need == 2 &&
               generated_talent->flat_value == 1,
           "generated talent row keeps its parent tree and level columns");
    const pkq::SkillDef* talent_12001 = skill_catalog.FindTalentPoint(12001);
    const pkq::SkillDef* talent_12201 = skill_catalog.FindTalentPoint(12201);
    const pkq::SkillDef* talent_41001 = skill_catalog.FindTalentPoint(41001);
    const pkq::SkillDef* talent_72001 = skill_catalog.FindTalentPoint(72001);
    const pkq::SkillDef* talent_111001 = skill_catalog.FindTalentPoint(111001);
    const pkq::SkillDef* talent_121001 = skill_catalog.FindTalentPoint(121001);
    const pkq::GeneratedTalentPointEffect* generated_12201 =
        pkq::FindGeneratedTalentPoint(12201);
    expect(talent_12001 != nullptr && talent_12001->flat_value == 100 &&
               generated_12201 != nullptr && generated_12201->rank == 1 &&
               talent_12201 != nullptr && talent_12201->flat_value == 22200 &&
               talent_41001 != nullptr && talent_41001->flat_value == 5000 &&
               talent_72001 != nullptr && talent_72001->flat_value == 1 &&
               talent_111001 != nullptr && talent_111001->flat_value == 6 &&
               talent_121001 != nullptr && talent_121001->flat_value == 20,
           "talent flat values survive varied description wording");
    pkq::BattleTeam talent_team;
    talent_team.camp = 0;
    pkq::BattleActor talent_hero;
    talent_hero.max_hp = 10000;
    talent_hero.hp = 10000;
    talent_hero.attack = 1000;
    talent_hero.speed = 1000;
    talent_hero.slot = 1;
    talent_hero.talent_point_ids = {11001, 12001, 13001, 14001, 21001,
                                    24001, 33001, 51001, 73001};
    talent_team.Add(talent_hero);
    pkq::ApplyTalentPassives(skill_catalog, talent_team);
    const pkq::BattleStats talent_stats =
        pkq::StatsResolver().Resolve(talent_team.members[0]);
    expect(talent_stats.attack == 1110 && talent_stats.max_hp == 11000 &&
               talent_team.members[0].hp == 11000 &&
               talent_stats.armor == 1 && talent_stats.magic_resist == 1 &&
               talent_stats.armor_break == 1 && talent_stats.magic_pen == 1 &&
               talent_stats.hit_bp == 1 && talent_stats.tenacity_bp == 1 &&
               talent_stats.stun_resist_bp == 1 &&
               talent_stats.dodge_bp == 0 && talent_team.members[0].dodge_bp == 0,
           "ApplyTalentPassives applies unconditional flat/percent stats and "
           "skips conditional rows");

    {
      // Conditional/per-round talent rows use live battle state and are
      // deduplicated across team members sharing the account talent list.
      auto make_talent_actor = [](uint32_t hp, int8_t slot, uint8_t camp) {
        pkq::BattleActor actor;
        actor.max_hp = hp;
        actor.hp = hp;
        actor.attack = 100;
        actor.speed = 100;
        actor.slot = slot;
        actor.camp = camp;
        return actor;
      };
      pkq::BattleTeam positional;
      positional.camp = 0;
      pkq::BattleActor front = make_talent_actor(10000, 1, 0);
      front.talent_point_ids = {32001, 34001};
      pkq::BattleActor back = make_talent_actor(10000, 5, 0);
      back.talent_point_ids = {31001, 33001};
      positional.Add(front);
      positional.Add(back);
      pkq::BattleTeam empty_foe;
      empty_foe.camp = 1;
      empty_foe.Add(make_talent_actor(10000, -1, 1));
      pkq::ApplyTalentBattlePassives(skill_catalog, positional, empty_foe,
                                     pkq::TalentPassivePhase::kOnEnter, 0,
                                     nullptr);
      const pkq::BattleStats front_pos =
          pkq::StatsResolver().Resolve(positional.members[0]);
      const pkq::BattleStats back_pos =
          pkq::StatsResolver().Resolve(positional.members[1]);
      expect(front_pos.crit == 1 && front_pos.dodge_bp == 1 &&
                 back_pos.crit == 1 && back_pos.dodge_bp == 1,
             "talent front/back row crit and dodge rows apply by formation slot");

      pkq::BattleTeam condition_own;
      condition_own.camp = 0;
      for (int i = 0; i < 3; ++i) {
        pkq::BattleActor ally =
            make_talent_actor(100000, static_cast<int8_t>(i + 1), 0);
        if (i == 0) {
          ally.talent_point_ids = {22001, 23001, 62001, 81001, 101001};
        }
        condition_own.Add(ally);
      }
      pkq::BattleTeam condition_foe;
      condition_foe.camp = 1;
      for (int i = 0; i < 4; ++i) {
        pkq::BattleActor enemy =
            make_talent_actor(100000, static_cast<int8_t>(-(i + 1)), 1);
        enemy.anger = static_cast<uint32_t>(50 * (i + 1));
        condition_foe.Add(enemy);
      }
      pkq::ApplyTalentBattlePassives(
          skill_catalog, condition_own, condition_foe,
          pkq::TalentPassivePhase::kOnEnter, 0, nullptr);
      pkq::BattleStats cond_stats =
          pkq::StatsResolver().Resolve(condition_own.members[1]);
      expect(cond_stats.armor == 1 && cond_stats.magic_resist == 1 &&
                 cond_stats.armor_break == 0 && cond_stats.magic_pen == 0,
             "23000 activates with three allies while 22000 stays off vs four foes");
      condition_foe.members[0].hp = 0;
      pkq::ApplyTalentBattlePassives(
          skill_catalog, condition_own, condition_foe,
          pkq::TalentPassivePhase::kRoundStart, 1, nullptr);
      cond_stats = pkq::StatsResolver().Resolve(condition_own.members[1]);
      expect(cond_stats.armor_break == 3 && cond_stats.magic_pen == 3 &&
                 condition_own.members[1].anger == 10 &&
                 condition_foe.members[1].anger == 90 &&
                 condition_foe.members[2].anger == 140 &&
                 condition_foe.members[3].anger == 190,
             "22000 activates at <=3 foes and round rows add pen/energy once per team");
      condition_own.members[2].hp = 0;
      pkq::ApplyTalentBattlePassives(
          skill_catalog, condition_own, condition_foe,
          pkq::TalentPassivePhase::kRoundStart, 2, nullptr);
      cond_stats = pkq::StatsResolver().Resolve(condition_own.members[1]);
      expect(cond_stats.armor == 0 && cond_stats.magic_resist == 0 &&
                 cond_stats.armor_break == 5 && cond_stats.magic_pen == 5 &&
                 condition_own.members[1].anger == 20,
             "23000 turns off below three allies while 62000 accumulates per round");

      pkq::BattleTeam enter_own;
      enter_own.camp = 0;
      for (int i = 0; i < 2; ++i) {
        pkq::BattleActor ally =
            make_talent_actor(10000, static_cast<int8_t>(i + 1), 0);
        ally.talent_point_ids = {91001, 94001};
        enter_own.Add(ally);
      }
      pkq::BattleTeam enter_foe;
      enter_foe.camp = 1;
      for (int i = 0; i < 2; ++i) {
        enter_foe.Add(
            make_talent_actor(10000, static_cast<int8_t>(-(i + 1)), 1));
      }
      pkq::ApplyTalentBattlePassives(
          skill_catalog, enter_own, enter_foe,
          pkq::TalentPassivePhase::kOnEnter, 0, nullptr);
      int reflect_debuffs = 0;
      int lifesteal_debuffs = 0;
      for (const pkq::BattleBuff& buff : enter_foe.members[0].buffs) {
        if (buff.buff_id == pkq::TalentPointBuffId(91001)) {
          ++reflect_debuffs;
          expect(buff.reflect_percent == -100,
                 "91001 reduces enemy reflect by 1%");
        }
        if (buff.buff_id == pkq::TalentPointBuffId(94001)) {
          ++lifesteal_debuffs;
          expect(buff.lifesteal_percent == -100,
                 "94001 reduces enemy lifesteal by 1%");
        }
      }
      expect(reflect_debuffs == 1 && lifesteal_debuffs == 1,
             "on-enter enemy debuffs apply once per team despite shared talents");

      pkq::BattleTeam heal_own;
      heal_own.camp = 0;
      for (int i = 0; i < 2; ++i) {
        pkq::BattleActor ally =
            make_talent_actor(4000, static_cast<int8_t>(i + 1), 0);
        ally.hp = 1000;
        if (i == 0) ally.talent_point_ids = {63001};
        heal_own.Add(ally);
      }
      std::vector<pkq::BattleLogEntry> heal_log;
      pkq::ApplyTalentBattlePassives(
          skill_catalog, heal_own, empty_foe,
          pkq::TalentPassivePhase::kRoundEnd, 1, &heal_log);
      expect(heal_own.members[0].hp == 1010 && heal_own.members[1].hp == 1010 &&
                 heal_log.size() == 2 && heal_log[0].skill_id == 63001 &&
                 heal_log[0].heal == 10,
             "63000 heals every ally 0.25% max HP once per round and logs it");

      pkq::BattleTeam pipeline_player;
      pipeline_player.camp = 0;
      pkq::BattleActor player_hero = make_talent_actor(1000000, 1, 0);
      player_hero.hp = 500000;
      player_hero.attack = 1;
      player_hero.speed = 1;
      player_hero.talent_point_ids = {63001};
      pipeline_player.Add(player_hero);
      pkq::BattleTeam pipeline_enemy;
      pipeline_enemy.camp = 1;
      pkq::BattleActor enemy_unit = make_talent_actor(1000000, -1, 1);
      enemy_unit.attack = 1;
      enemy_unit.speed = 1;
      pipeline_enemy.Add(enemy_unit);
      const pkq::BattleResult pipeline_result = pkq::ResolveTeamBattle(
          pipeline_player, pipeline_enemy, 7, 0, 0, &skill_catalog);
      bool pipeline_heal_seen = false;
      for (const pkq::BattleLogEntry& entry : pipeline_result.log) {
        if (entry.skill_id == 63001 && entry.heal == 2500) {
          pipeline_heal_seen = true;
          break;
        }
      }
      expect(pipeline_heal_seen,
             "ResolveTeamBattle runs conditional round-end talent healing");
    }

    {
      const pkq::SkillDef* talent_71001 =
          skill_catalog.FindTalentPoint(71001);
      expect(talent_71001 != nullptr &&
                 talent_71001->HasCondition(
                     pkq::kSkillConditionMask_LowHpTarget) &&
                 talent_71001->percent_bp == 3000 &&
                 talent_71001->flat_value == 2 &&
                 talent_71001->HasStat(pkq::kSkillStatMask_ArmorBreak) &&
                 talent_71001->HasStat(pkq::kSkillStatMask_MagicPen),
             "talent 71001 tracks the 30% target HP break/pen threshold");

      // Zero penetration keeps the original roll formula; physical damage
      // consumes armor_break, magic damage consumes magic_pen, and special
      // damage consumes neither. Penetration floors mitigation at zero.
      expect(pkq::DamageFromRoll(1000, 4000, 100, 0) == 500 &&
                 pkq::DamageFromRoll(1000, 4000, 100, 0, 0, 0, 6) == 500 &&
                 pkq::DamageFromRoll(1000, 4000, 100, 0, 30, 0, 6) == 530 &&
                 pkq::DamageFromRoll(1000, 4000, 100, 0, 0, 100, 2) == 600 &&
                 pkq::DamageFromRoll(1000, 4000, 100, 0, 30, 100, 2) == 600 &&
                 pkq::DamageFromRoll(1000, 4000, 100, 0, 100, 0, 2) == 500 &&
                 pkq::DamageFromRoll(1000, 4000, 100, 0, 30, 100, 0) == 500 &&
                 pkq::DamageFromRoll(1000, 4000, 100, 0, 500, 0, 6) == 600,
             "DamageFromRoll consumes armor_break/magic_pen by damage type "
             "without changing the zero-penetration path");

      auto run_basic_damage = [&](uint32_t defender_hp, bool with_talent,
                                  bool with_catalog) -> uint32_t {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero;
        hero.max_hp = 100000;
        hero.hp = 100000;
        hero.attack = 1000;
        hero.speed = 1000;
        hero.slot = 1;
        if (with_talent) hero.talent_point_ids = {71001};
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        pkq::BattleActor target;
        target.max_hp = 4000;
        target.hp = defender_hp;
        target.attack = 1;
        target.speed = 1;
        target.slot = -1;
        enemy.Add(target);
        const pkq::BattleResult result = pkq::ResolveTeamBattle(
            player, enemy, 7, 0, 0, with_catalog ? &skill_catalog : nullptr);
        for (const pkq::BattleLogEntry& entry : result.log) {
          if (entry.action_id == 21 && entry.actor == 0 && entry.damage > 0) {
            return entry.damage;
          }
        }
        return 0;
      };
      const uint32_t low_base = run_basic_damage(1000, false, true);
      const uint32_t low_talent = run_basic_damage(1000, true, true);
      const uint32_t low_no_catalog = run_basic_damage(1000, true, false);
      const uint32_t exact_threshold_base =
          run_basic_damage(1200, false, true);
      const uint32_t exact_threshold_talent =
          run_basic_damage(1200, true, true);
      expect(low_base > 1 && low_talent == low_base + 2 &&
                 low_no_catalog == low_base &&
                 exact_threshold_talent == exact_threshold_base,
             "71000 adds dynamic break/pen only below 30% target HP when the "
             "skill catalog is available");
    }

    {
      const pkq::SkillDef* talent_112001 =
          skill_catalog.FindTalentPoint(112001);
      const pkq::SkillDef* talent_113001 =
          skill_catalog.FindTalentPoint(113001);
      const pkq::SkillDef* talent_114001 =
          skill_catalog.FindTalentPoint(114001);
      expect(talent_112001 != nullptr && talent_112001->percent_bp == 400 &&
                 talent_112001->HasStat(pkq::kSkillStatMask_Attack) &&
                 talent_113001 != nullptr &&
                 talent_113001->percent_bp == 400 &&
                 talent_113001->HasStat(pkq::kSkillStatMask_Hp) &&
                 talent_114001 != nullptr && talent_114001->flat_value == 6 &&
                 talent_114001->HasStat(pkq::kSkillStatMask_Tenacity),
             "111000..114000 friendship trees expose crit/attack/HP/tenacity");

      auto friendship_stats = [&](uint8_t enchant_type, uint16_t spec,
                                  std::initializer_list<uint32_t> points) {
        pkq::BattleTeam team;
        team.camp = 0;
        pkq::BattleActor actor;
        actor.max_hp = 10000;
        actor.hp = 10000;
        actor.attack = 1000;
        actor.speed = 1000;
        actor.slot = 1;
        actor.camp = 0;
        actor.enchant_type = enchant_type;
        actor.trainer_special_id = spec;
        actor.talent_point_ids.assign(points.begin(), points.end());
        team.Add(actor);
        pkq::ApplyTalentPassives(skill_catalog, team);
        return pkq::StatsResolver().Resolve(team.members[0]);
      };

      const auto same_water =
          friendship_stats(1, 1001, {111001, 112001, 113001, 114001});
      const auto same_flying =
          friendship_stats(5, 1001, {111001, 112001, 113001, 114001});
      const auto diff_water =
          friendship_stats(2, 1001, {111001, 112001, 113001, 114001});
      const auto no_spec =
          friendship_stats(1, 0, {111001, 112001, 113001, 114001});
      expect(same_water.crit == 6 && same_water.attack == 1040 &&
                 same_water.max_hp == 10400 && same_water.hp == 10400 &&
                 same_water.tenacity_bp == 6 &&
                 same_flying.crit == 6 && same_flying.attack == 1040 &&
                 same_flying.max_hp == 10400 &&
                 diff_water.crit == 3 && diff_water.attack == 1020 &&
                 diff_water.max_hp == 10200 && diff_water.hp == 10200 &&
                 diff_water.tenacity_bp == 3 &&
                 no_spec.crit == 0 && no_spec.attack == 1000 &&
                 no_spec.max_hp == 10000 && no_spec.tenacity_bp == 0,
             "friendship trees pay full stats for matching enchantType, "
             "half for other spirits, and stay inactive without a "
             "specialization");
      expect(friendship_stats(7, 1002, {111001}).crit == 6 &&
                 friendship_stats(3, 1003, {111001}).crit == 6 &&
                 friendship_stats(8, 1003, {111001}).crit == 6 &&
                 friendship_stats(4, 1004, {111001}).crit == 6 &&
                 friendship_stats(6, 1004, {111001}).crit == 6 &&
                 friendship_stats(6, 1004, {111001, 112001, 113001, 114001})
                         .attack == 1040 &&
                 friendship_stats(6, 1004, {111001, 112001, 113001, 114001})
                         .max_hp == 10400 &&
                 friendship_stats(6, 1004, {111001, 112001, 113001, 114001})
                         .tenacity_bp == 6,
             "all four specialization pairs (water/flying, fire/psychic, "
             "grass/rock, electric/fighting) match their two enchantTypes");

      auto make_friendship_battle = [&](bool with_talent,
                                        uint16_t spec) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero;
        hero.max_hp = 5000;
        hero.hp = 5000;
        hero.attack = 500;
        hero.speed = 500;
        hero.slot = 1;
        hero.camp = 0;
        hero.enchant_type = 1;
        hero.trainer_special_id = spec;
        if (with_talent) hero.talent_point_ids = {111001};
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        pkq::BattleActor foe;
        foe.max_hp = 5000;
        foe.hp = 5000;
        foe.attack = 500;
        foe.speed = 500;
        foe.slot = -1;
        foe.camp = 1;
        enemy.Add(foe);
        return pkq::ResolveTeamBattle(player, enemy, 42, 0, 0, &skill_catalog);
      };
      const pkq::BattleResult base_battle =
          make_friendship_battle(false, 0);
      const pkq::BattleResult empty_spec_battle =
          make_friendship_battle(true, 0);
      auto same_battle_log = [](const pkq::BattleResult& a,
                                const pkq::BattleResult& b) {
        if (a.win != b.win || a.rounds != b.rounds ||
            a.log.size() != b.log.size()) {
          return false;
        }
        for (size_t i = 0; i < a.log.size(); ++i) {
          const pkq::BattleLogEntry& x = a.log[i];
          const pkq::BattleLogEntry& y = b.log[i];
          if (x.round != y.round || x.actor != y.actor ||
              x.damage != y.damage || x.hp_left != y.hp_left ||
              x.target_slot != y.target_slot ||
              x.action_id != y.action_id || x.flags != y.flags ||
              x.heal != y.heal || x.lethal != y.lethal ||
              x.skill_id != y.skill_id || x.critical != y.critical) {
            return false;
          }
        }
        return true;
      };
      expect(!base_battle.log.empty() &&
                 same_battle_log(base_battle, empty_spec_battle),
             "empty trainer specialization keeps seeded battle logs and RNG "
             "identical");
    }

    {
      pkq::GerProto proto;
      proto.type_id = 5020;
      proto.name = "皮卡丘";
      proto.hp = 10000;
      proto.attack = 1000;
      const pkq::BattleActor base = pkq::MakeActor(proto, 10);
      pkq::Catalog empty_catalog;
      pkq::Role role;
      const pkq::BattleActor no_career =
          pkq::MakePlayerActor(empty_catalog, role, proto, 10, 1);
      role.SetTrainerCareerLevel(1, 3);
      role.SetTrainerSkillLevel(1, 2);
      role.SetTrainerSkillLevel(2, 2);
      const pkq::BattleActor no_table =
          pkq::MakePlayerActor(empty_catalog, role, proto, 10, 1);
      expect(no_career.attack == base.attack &&
                 no_career.max_hp == base.max_hp &&
                 no_career.hp == base.hp && no_career.buffs.empty() &&
                 no_table.attack == base.attack &&
                 no_table.max_hp == base.max_hp &&
                 no_table.buffs.empty(),
             "trainer battle passives are a no-op without a battle career or "
             "battle_trainer_attr rows");

      const std::filesystem::path fixture =
          std::filesystem::temp_directory_path() /
          ("pkq_trainer_selftest_" + std::to_string(::getpid()));
      std::filesystem::remove_all(fixture);
      std::filesystem::create_directories(fixture / "xml/item");
      std::filesystem::create_directories(fixture / "xml/alpha_ger_equip");
      std::filesystem::create_directories(fixture / "xml/description");
      std::filesystem::create_directories(fixture / "xml/ger_intelligence");
      std::filesystem::create_directories(fixture / "xml/shop");
      {
        std::ofstream general(fixture / "xml/general");
        general << "<general gertypeid=\"5020\" gername=\"皮卡丘\" "
                   "gerAttack=\"1000\" gerHpMax=\"10000\"/>\n";
        std::ofstream saleitem(fixture / "xml/saleitem");
        saleitem << "saleitem\n物品id\nINT\n33107\n33108\n";
        std::ofstream items(fixture / "xml/item/item");
        items << "<Items>"
                 "<Item Id=\"33107\" Type=\"19\" Star=\"5\" Cost=\"100\" "
                 "Name=\"赛球\">"
                 "<Attribute Type=\"101\" Value=\"750\"/>"
                 "<Attribute Type=\"103\" Value=\"25\"/>"
                 "</Item>"
                 "<Item Id=\"33108\" Type=\"19\" Star=\"5\" Cost=\"250\" "
                 "Name=\"奖杯\"/>"
                 "<Item Id=\"40001\" Type=\"125\" Star=\"8\" "
                 "Cost=\"100\" Name=\"光辉大剑\"/>"
                 "<Item Id=\"41001\" Type=\"131\" Star=\"2\" "
                 "Cost=\"100\" Name=\"A型改造芯片(普通)\"/>"
                 "</Items>\n";
        std::ofstream diamond_choose(fixture / "xml/diamond_choose");
        diamond_choose << "equip\tdiamond1\n"
                          "装备类型\t对应类型\n"
                          "INT\tINT\n"
                          "125\t131\n"
                          "128\t132\n"
                          "126\t133\n"
                          "127\t134\n"
                          "129\t135\n"
                          "130\t136\n";
        std::ofstream diamond_quality(fixture / "xml/item/diamond_quality");
        diamond_quality << "id\ttitle\tstar\n"
                            "品质序号\t品质名称\t对应星级\n"
                            "INT\tSTRING\tINT\n"
                            "1\t普通\t2\n"
                            "2\t稀有\t3\n"
                            "3\t罕见\t4\n"
                            "4\t传奇\t5\n"
                            "5\t神话\t7\n";
        std::ofstream rankrate(
            fixture / "xml/alpha_ger_equip/alphaequip_rankrate");
        rankrate << "level\tsuccess\n"
                    "装备等级\t成功率\n"
                    "INT\tINT\n"
                    "1\t10000\n"
                    "2\t10000\n"
                    "3\t9900\n";
        std::ofstream scroll_rate(
            fixture / "xml/alpha_ger_equip/scroll_rate");
        scroll_rate << "id\tsuccess\n"
                       "道具id\t成功率\n"
                       "INT\tINT\n"
                       "41050\t100\n"
                       "41059\t2000\n";
        std::ofstream soul_info(
            fixture /
            "xml/alpha_ger_equip/alphaequip_soul_information");
        soul_info << "id\ttype\tquality\n"
                     "编号\t类型\t品质\n"
                     "INT\tINT\tINT\n";
        for (uint32_t quality = 1; quality <= 3; ++quality) {
          for (uint32_t type = 1; type <= 10; ++type) {
            soul_info << ((quality - 1) * 10 + type) << "\t" << type
                      << "\t" << quality << "\n";
          }
        }
        std::ofstream goods(fixture / "xml/shop/goods");
        for (uint32_t i = 0; i < 8; ++i) {
          goods << "<GoodsItem GoodsID = \"" << (12001 + i)
                << "\" GoodsName = \"g\" GoodsType = \"0\" Star = \"4\" "
                   "BuyNum = \"1\" MoneyType = \"2\" Price = \"500\" "
                   "needVipLevel = \"-1\"></GoodsItem>\n";
        }
        std::ofstream attrs(fixture / "xml/item/battle_trainer_attr");
        attrs << "<skills>"
                 "<skill type=\"1\" unlocklv=\"1\">"
                 "<points name=\"a\" trainerlv=\"3\" lvmax=\"100\" "
                 "value1=\"800\" value2=\"2\" value3=\"2\" value4=\"2\"/>"
                 "</skill>"
                 "<skill type=\"2\" unlocklv=\"1\">"
                 "<points name=\"b\" trainerlv=\"3\" lvmax=\"100\" "
                 "value1=\"8000\" value2=\"2\" value3=\"2\" value4=\"2\"/>"
                 "</skill>"
                 "<skill type=\"3\" unlocklv=\"2\">"
                 "<points name=\"c\" trainerlv=\"5\" lvmax=\"120\" "
                 "value1=\"0.07\" addvalue1=\"1\"/>"
                 "</skill>"
                 "<skill type=\"4\" unlocklv=\"3\">"
                 "<points name=\"d\" trainerlv=\"5\" lvmax=\"120\" "
                 "value1=\"0.1\" addvalue1=\"1\"/>"
                 "</skill>"
                 "<skill type=\"5\" unlocklv=\"4\">"
                 "<points name=\"e\" trainerlv=\"5\" lvmax=\"200\" "
                 "value1=\"2\" addvalue1=\"0\"/>"
                 "</skill>"
                 "<skill type=\"6\" unlocklv=\"5\">"
                 "<points name=\"f\" trainerlv=\"5\" lvmax=\"100\" "
                 "value1=\"0.02\" addvalue1=\"1\"/>"
                 "</skill>"
                 "</skills>\n";
        std::ofstream intel_levels(
            fixture / "xml/ger_intelligence/ger_intelligence_level");
        intel_levels << "level\texp\tdesc\tattr_addition\n"
                        "等级\t经验值\t等级描述\t加成系数(万分比)\n"
                        "INT\tINT\tSTRING \tINT\n"
                        "1\t100\t普通I\t0\n"
                        "2\t260\t普通II\t1800\n"
                        "3\t480\t普通III\t2500\n";
        std::ofstream trspecail(fixture / "xml/description/trspecail");
        trspecail << "<trskills resource=\"pic_role.plist\">"
                     "<trskill trid = \"1\" normal = \"icon_n.png\" "
                     "selected = \"icon_s.png\"/>"
                     "<trskill trid = \"101\" normal = \"n101.png\" "
                     "selected = \"s101.png\" trname = \"圣光恩惠\" "
                     "trdes=\"治疗效果提高%%d%%%%\" "
                     "trcondition=\"被动技能\" "
                     "treffect=\"水、飞行系训练师专属\"/>"
                     "<trskill trid = \"406\" normal = \"n406.png\" "
                     "selected = \"s406.png\" trname = \"毒伤\" "
                     "trdes=\"造成%%d点伤害\" "
                     "trcondition=\"偶数回合\" treffect=\"消耗2点能量核心\"/>"
                     "</trskills>\n";
        std::ofstream trchars(
            fixture / "xml/description/trspecail_character");
        trchars << "<trscharacters>"
                   "<trskill trid = \"1\">"
                   "<trcharacter id = \"101\" pic = \"p101.png\" "
                   "chades=\"water\"/>"
                   "<trcharacter id = \"102\" pic = \"p102.png\" "
                   "chades=\"heal\"/>"
                   "</trskill>"
                   "<trskill trid = \"4\">"
                   "<trcharacter id = \"103\" pic = \"p403.png\" "
                   "chades=\"poison\"/>"
                   "</trskill>"
                   "</trscharacters>\n";
      }
      pkq::Catalog catalog;
      const bool loaded = catalog.LoadFrom(fixture.string());
      std::filesystem::remove_all(fixture);
      expect(loaded, "trainer fixture catalog loads");
      expect(catalog.sale_item_count() == 2 &&
                 catalog.IsSaleItem(33107) && catalog.IsSaleItem(33108) &&
                 !catalog.IsSaleItem(10101) && !catalog.IsSaleItem(99999) &&
                 catalog.FindItem(33107) != nullptr &&
                 catalog.FindItem(33107)->cost == 100 &&
                 catalog.FindItem(33108) != nullptr &&
                 catalog.FindItem(33108)->cost == 250 &&
                 catalog.FindItem(33107)->attributes.size() == 2 &&
                 catalog.FindItem(33107)->attributes[0].type == 101 &&
                 catalog.FindItem(33107)->attributes[0].value == 750 &&
                 catalog.FindItem(33107)->attributes[1].type == 103 &&
                 catalog.FindItem(33107)->attributes[1].value == 25 &&
                 catalog.FindItem(33108)->attributes.empty() &&
                 catalog.alpha_diamond_choose_count() == 6 &&
                 catalog.AlphaDiamondTypeForEquip(125) == 131 &&
                 catalog.AlphaDiamondTypeForEquip(128) == 132 &&
                 catalog.AlphaDiamondTypeForEquip(126) == 133 &&
                 catalog.AlphaDiamondTypeForEquip(127) == 134 &&
                 catalog.AlphaDiamondTypeForEquip(129) == 135 &&
                 catalog.AlphaDiamondTypeForEquip(130) == 136 &&
                 catalog.AlphaDiamondTypeForEquip(19) == 0 &&
                 catalog.alpha_diamond_quality_count() == 5 &&
                 catalog.alpha_diamond_qualities().size() == 5 &&
                 catalog.alpha_diamond_qualities()[0].id == 1 &&
                 catalog.alpha_diamond_qualities()[0].star == 2 &&
                 catalog.alpha_diamond_qualities()[4].id == 5 &&
                 catalog.alpha_diamond_qualities()[4].star == 7 &&
                 catalog.AlphaDiamondReinforceCost(2, 1) == 10 &&
                 catalog.AlphaDiamondReinforceCost(7, 9) == 450 &&
                 catalog.AlphaDiamondReinforceCost(2, 0) == 0 &&
                 catalog.AlphaDiamondReinforceCost(6, 1) == 0 &&
                 catalog.alpha_rank_rate_count() == 3 &&
                 catalog.alpha_scroll_rate_count() == 2 &&
                 catalog.alpha_rank_max_level() == 3 &&
                 catalog.AlphaRankRateForLevel(0) == 10000 &&
                 catalog.AlphaRankRateForLevel(1) == 10000 &&
                 catalog.AlphaRankRateForLevel(2) == 9900 &&
                 catalog.AlphaRankRateForLevel(3) == 0 &&
                 catalog.AlphaScrollRateForItem(41050) == 100 &&
                 catalog.AlphaScrollRateForItem(41059) == 2000 &&
                 catalog.AlphaScrollRateForItem(99999) == 0 &&
                 catalog.AlphaRankUpCost(0) == 10 &&
                 catalog.AlphaRankUpCost(1) == 20 &&
                 catalog.AlphaRankUpCost(2) == 30 &&
                 catalog.AlphaRankUpCost(3) == 0 &&
                 catalog.alpha_soul_count() == 30 &&
                 catalog.FindAlphaSoul(1) != nullptr &&
                 catalog.FindAlphaSoul(1)->attr_type == 113 &&
                 catalog.FindAlphaSoul(1)->attr_value == 600 &&
                 catalog.FindAlphaSoul(7)->attr_type == 108 &&
                 catalog.FindAlphaSoul(9)->attr_type == 115 &&
                 catalog.FindAlphaSoul(9)->attr_value == 6 &&
                 catalog.FindAlphaSoul(10)->attr_type == 116 &&
                 catalog.FindAlphaSoul(10)->attr_value == 6 &&
                 catalog.FindAlphaSoul(11)->attr_type == 113 &&
                 catalog.FindAlphaSoul(11)->attr_value == 900 &&
                 catalog.FindAlphaSoul(21)->attr_value == 1200 &&
                 catalog.FindAlphaSoul(29)->attr_type == 115 &&
                 catalog.FindAlphaSoul(29)->attr_value == 12 &&
                 catalog.FindAlphaSoul(30)->attr_type == 116 &&
                 catalog.FindAlphaSoul(30)->attr_value == 12 &&
                 catalog.FindAlphaSoul(31) == nullptr &&
                 catalog.AlphaSoulCandidatesForMaterial(42001).size() == 3 &&
                 catalog.AlphaSoulCandidatesForMaterial(42001)[0] == 1 &&
                 catalog.AlphaSoulCandidatesForMaterial(42001)[2] == 3 &&
                 catalog.AlphaSoulCandidatesForMaterial(42002)[0] == 4 &&
                 catalog.AlphaSoulCandidatesForMaterial(42003).size() == 2 &&
                 catalog.AlphaSoulCandidatesForMaterial(42003)[0] == 7 &&
                 catalog.AlphaSoulCandidatesForMaterial(42004)[1] == 10 &&
                 catalog.AlphaSoulCandidatesForMaterial(42005)[0] == 11 &&
                 catalog.AlphaSoulCandidatesForMaterial(42012)[0] == 29 &&
                 catalog.AlphaSoulCandidatesForMaterial(42000).empty() &&
                 catalog.AlphaSoulCandidatesForMaterial(42013).empty() &&
                 catalog.AlphaSoulForMaterial(42001, 1) == 2 &&
                 catalog.AlphaSoulForMaterial(42004, 3) == 10 &&
                 catalog.AlphaSoulForMaterial(42012, 1) == 30 &&
                 catalog.AlphaSoulForMaterial(42013, 0) == 0 &&
                 catalog.AlphaSoulAttrs(10).size() == 1 &&
                 catalog.AlphaSoulAttrs(10)[0].type == 116 &&
                 catalog.AlphaSoulAttrs(10)[0].value == 6 &&
                 catalog.AlphaSoulAttrs(0).empty() &&
                 catalog.GerSalePrice(2) == 500 &&
                 catalog.GerSalePrice(9) == 500 &&
                 catalog.GerSalePrice(1) == 0 &&
                 catalog.GerSalePrice(10) == 0 &&
                 catalog.GerSalePrice(5020) == 0,
             "saleitem whitelist, item Cost and getSalePrice goods map load");
      const pkq::TrainerSpecialSkillProto* trs_icon =
          catalog.FindTrainerSpecialSkill(1);
      const pkq::TrainerSpecialSkillProto* trs_101 =
          catalog.FindTrainerSpecialSkill(101);
      const pkq::TrainerSpecialSkillProto* trs_406 =
          catalog.FindTrainerSpecialSkill(406);
      expect(catalog.ger_intelligence_levels() == 3 &&
                 catalog.GerIntelligenceAttr(1) == 0 &&
                 catalog.GerIntelligenceAttr(2) == 1800 &&
                 catalog.GerIntelligenceAttr(3) == 2500 &&
                 catalog.GerIntelligenceAttr(4) == 0,
             "ger_intelligence fixture loads attr_addition by 1-based level");
      expect(catalog.trainer_special_skills().size() == 3 &&
                 trs_icon != nullptr && trs_icon->normal == "icon_n.png" &&
                 trs_icon->selected == "icon_s.png" && trs_icon->name.empty() &&
                 trs_101 != nullptr && trs_101->name == "圣光恩惠" &&
                 trs_101->condition == "被动技能" &&
                 trs_101->effect == "水、飞行系训练师专属" &&
                 trs_101->description.find("%%d%%") != std::string::npos &&
                 trs_406 != nullptr && trs_406->name == "毒伤" &&
                 trs_406->condition == "偶数回合" &&
                 catalog.FindTrainerSpecialSkill(102) == nullptr,
             "trspecail parser keeps icon rows and raw %%d%% skill "
             "placeholders");
      const pkq::TrainerSpecialCharacterProto* trc_1_101 =
          catalog.FindTrainerSpecialCharacter(1, 101);
      const pkq::TrainerSpecialCharacterProto* trc_4_103 =
          catalog.FindTrainerSpecialCharacter(4, 103);
      expect(catalog.trainer_special_characters().size() == 3 &&
                 trc_1_101 != nullptr && trc_1_101->trainer_id == 1 &&
                 trc_1_101->id == 101 && trc_1_101->pic == "p101.png" &&
                 trc_1_101->description == "water" &&
                 trc_4_103 != nullptr && trc_4_103->trainer_id == 4 &&
                 trc_4_103->id == 103 && trc_4_103->description == "poison" &&
                 catalog.FindTrainerSpecialCharacter(5, 101) == nullptr &&
                 catalog.FindTrainerSpecialCharacter(1, 103) == nullptr,
             "trspecail_character groups cards under their parent trid");
      expect(pkq::DefaultStarterTypeIdForTrainerSpecial(0) == 5020 &&
                 pkq::DefaultStarterTypeIdForTrainerSpecial(1000) == 5020 &&
                 pkq::DefaultStarterTypeIdForTrainerSpecial(1001) == 5100 &&
                 pkq::DefaultStarterTypeIdForTrainerSpecial(1002) == 5120 &&
                 pkq::DefaultStarterTypeIdForTrainerSpecial(1003) == 5020 &&
                 pkq::DefaultStarterTypeIdForTrainerSpecial(1004) == 5130 &&
                 pkq::DefaultStarterTypeIdForTrainerSpecial(1005) == 5020,
             "trainer specialization maps to the client's starter default");
      const pkq::BattleActor boosted =
          pkq::MakePlayerActor(catalog, role, proto, 10, 1);
      const pkq::BattleStats stats = pkq::StatsResolver().Resolve(boosted);
      expect(base.attack == 1720 && base.max_hp == 17200 &&
                 boosted.attack == 3388 && boosted.max_hp == 33888 &&
                 boosted.hp == 33888 && stats.armor_break == 4 &&
                 stats.magic_pen == 4 && stats.armor == 4 &&
                 stats.magic_resist == 4,
             "trainer battle skills apply x1.04+flat attack/HP and "
             "armor/break/pen/resist passives");

      role.SetTrainerSkillLevel(1, 150);
      const pkq::BattleActor capped =
          pkq::MakePlayerActor(catalog, role, proto, 10, 1);
      expect(capped.attack == 1720 * 300 / 100 + 80000,
             "trainer battle skills clamp the skill level to attrs lvmax");

      // M49b: types 3..6 derive crush / shield reduction / round slow /
      // control cleanse from the same attr table, capped at lvmax.
      role.SetTrainerCareerLevel(1, 5);
      role.SetTrainerSkillLevel(3, 10);
      role.SetTrainerSkillLevel(4, 10);
      role.SetTrainerSkillLevel(5, 10);
      role.SetTrainerSkillLevel(6, 10);
      const pkq::BattleActor special =
          pkq::MakePlayerActor(catalog, role, proto, 10, 1);
      expect(special.trainer_crush_chance_bp == 170 &&
                 special.trainer_crush_multiplier == 4 &&
                 special.trainer_shield_reduction_bp == 200 &&
                 special.trainer_round_slow_points == 20 &&
                 special.trainer_round_slow_targets == 4 &&
                 special.trainer_control_cleanse_bp == 120,
             "trainer battle skills types 3..6 derive special passives");
      role.SetTrainerSkillLevel(3, 200);
      role.SetTrainerSkillLevel(5, 300);
      role.SetTrainerSkillLevel(6, 200);
      const pkq::BattleActor capped_special =
          pkq::MakePlayerActor(catalog, role, proto, 10, 1);
      expect(capped_special.trainer_crush_chance_bp == 940 &&
                 capped_special.trainer_round_slow_points == 400 &&
                 capped_special.trainer_control_cleanse_bp == 300,
             "trainer battle skills types 3..6 clamp to attrs lvmax");

      // M50 aptitude bonus: attr_addition is a per-10000 multiplier on the
      // level-scaled base attack/HP, applied before trainer percent/flat
      // bonuses. Speed stays the base attack-derived value; unknown levels are
      // a no-op.
      pkq::Role intel_only_role;
      const pkq::BattleActor intel_fresh =
          pkq::MakePlayerActor(catalog, intel_only_role, proto, 10, 1);
      const pkq::BattleActor intel_lv2 =
          pkq::MakePlayerActor(catalog, intel_only_role, proto, 10, 2);
      const pkq::BattleActor intel_lv3 =
          pkq::MakePlayerActor(catalog, intel_only_role, proto, 10, 3);
      const pkq::BattleActor intel_unknown =
          pkq::MakePlayerActor(catalog, intel_only_role, proto, 10, 9);
      expect(intel_fresh.attack == 1720 && intel_fresh.max_hp == 17200 &&
                 intel_fresh.hp == 17200 && intel_fresh.speed == 1720 &&
                 intel_lv2.attack == 2029 && intel_lv2.max_hp == 20296 &&
                 intel_lv2.hp == 20296 && intel_lv2.speed == 1720 &&
                 intel_lv3.attack == 2150 && intel_lv3.max_hp == 21500 &&
                 intel_lv3.hp == 21500 &&
                 intel_unknown.attack == 1720 &&
                 intel_unknown.max_hp == 17200 &&
                 intel_unknown.hp == 17200,
             "spirit aptitude attr_addition boosts attack and HP with the "
             "preview's truncating per-10000 formula and leaves speed untouched");
      pkq::Role intel_trainer_role;
      intel_trainer_role.SetTrainerCareerLevel(1, 3);
      intel_trainer_role.SetTrainerSkillLevel(1, 2);
      intel_trainer_role.SetTrainerSkillLevel(2, 2);
      const pkq::BattleActor intel_stacked = pkq::MakePlayerActor(
          catalog, intel_trainer_role, proto, 10, 2);
      expect(intel_stacked.attack == 3710 &&
                 intel_stacked.max_hp == 37107 &&
                 intel_stacked.hp == 37107 &&
                 intel_stacked.speed == 1720,
             "spirit aptitude boosts apply before trainer percent and flat "
             "bonuses");

      // Type 3 applies to basic attacks and skill casts (3x / 4x).
      auto duel_actor = [](uint32_t hp, uint32_t attack, uint32_t speed,
                           uint8_t camp) {
        pkq::BattleActor actor;
        actor.max_hp = hp;
        actor.hp = hp;
        actor.attack = attack;
        actor.speed = speed;
        actor.camp = camp;
        actor.slot = camp == 0 ? 1 : -1;
        return actor;
      };
      auto basic_crush_damage = [&](int32_t crush_bp) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = duel_actor(100000, 10000, 1000, 0);
        hero.trainer_crush_chance_bp = crush_bp;
        hero.trainer_crush_multiplier = crush_bp > 0 ? 3 : 0;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        enemy.Add(duel_actor(100000, 1, 1, 1));
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, 77, 0, 0, &skill_catalog);
        for (const pkq::BattleLogEntry& entry : result.log) {
          if (entry.actor == 0 && entry.damage > 0) return entry.damage;
        }
        return uint32_t{0};
      };
      const uint32_t plain_hit = basic_crush_damage(0);
      expect(plain_hit > 0 && basic_crush_damage(10000) == plain_hit * 3,
             "trainer type 3 triples non-crushing basic attack damage");
      auto skill_crush_damage = [&](int32_t crush_bp) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = duel_actor(100000, 10000, 1000, 0);
        hero.skill_slots[0] = 12011;
        hero.trainer_crush_chance_bp = crush_bp;
        hero.trainer_crush_multiplier = crush_bp > 0 ? 4 : 0;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        enemy.Add(duel_actor(100000, 1, 1, 1));
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, 78, 0, 0, &skill_catalog);
        for (const pkq::BattleLogEntry& entry : result.log) {
          if (entry.actor == 0 && entry.skill_id == 12011 &&
              entry.damage > 0) {
            return entry.damage;
          }
        }
        return uint32_t{0};
      };
      const uint32_t plain_skill = skill_crush_damage(0);
      expect(plain_skill > 0 &&
                 skill_crush_damage(10000) == plain_skill * 4,
             "trainer type 3 quadruples a 4x crush skill hit");
      auto legacy_crush_damage = [&](int32_t crush_bp) {
        pkq::BattleActor player = duel_actor(100000, 10000, 1000, 0);
        player.trainer_crush_chance_bp = crush_bp;
        player.trainer_crush_multiplier = crush_bp > 0 ? 3 : 0;
        const pkq::BattleActor enemy = duel_actor(100000, 1, 1, 1);
        const pkq::BattleResult result =
            pkq::ResolveBattle(player, enemy, 77, 0, 0);
        for (const pkq::BattleLogEntry& entry : result.log) {
          if (entry.actor == 0 && entry.damage > 0) return entry.damage;
        }
        return uint32_t{0};
      };
      const uint32_t legacy_plain = legacy_crush_damage(0);
      expect(legacy_plain > 0 &&
                 legacy_crush_damage(10000) == legacy_plain * 3,
             "trainer type 3 triples legacy 1v1 basic attack damage");

      // Type 4 halves damage taken only while an active shield is present.
      pkq::BattleActor shield_target;
      shield_target.max_hp = 100000;
      shield_target.hp = 100000;
      pkq::BattleBuff shield;
      shield.buff_id = 1234;
      shield.shield_hp = 10000;
      shield.shield_hp_max = 10000;
      shield.shield_charges = 10;
      shield_target.buffs.push_back(shield);
      const pkq::StatsResolver resolver;
      pkq::BattleActor reduced_target = shield_target;
      reduced_target.trainer_shield_reduction_bp = 5000;
      pkq::BattleActor unreduced_target = shield_target;
      pkq::BattleActor no_shield_target;
      no_shield_target.max_hp = 100000;
      no_shield_target.hp = 100000;
      no_shield_target.trainer_shield_reduction_bp = 5000;
      const auto reduced_hit =
          resolver.ApplyDamage(reduced_target, 20000, false);
      const auto unreduced_hit =
          resolver.ApplyDamage(unreduced_target, 20000, false);
      const auto exposed_hit =
          resolver.ApplyDamage(no_shield_target, 20000, false);
      pkq::BattleActor pierced_target = shield_target;
      pierced_target.trainer_shield_reduction_bp = 5000;
      const auto pierced_hit =
          resolver.ApplyDamage(pierced_target, 20000, true);
      expect(reduced_hit.shield_absorbed == 10000 &&
                 reduced_hit.hp_loss == 0 && unreduced_hit.hp_loss == 10000 &&
                 exposed_hit.hp_loss == 20000 &&
                 pierced_hit.hp_loss == 10000,
             "trainer type 4 halves shield-mitigated damage and is bypassed "
             "by ignore_mitigation");

      // Type 5 slows random enemy targets at round start (2 or 4).
      auto round_slow_first_actor = [&](bool legacy) {
        pkq::BattleActor player = duel_actor(1000, 10, 100, 0);
        player.trainer_round_slow_points = 20;
        player.trainer_round_slow_targets = 2;
        pkq::BattleActor enemy = duel_actor(1000, 100, 110, 1);
        if (!legacy) {
          pkq::BattleTeam team;
          team.camp = 0;
          team.Add(player);
          pkq::BattleTeam foes;
          foes.camp = 1;
          foes.Add(enemy);
          const pkq::BattleResult result =
              pkq::ResolveTeamBattle(team, foes, 21, 0, 0, &skill_catalog);
          return result.log.empty() ? -1 : int(result.log.front().actor);
        }
        const pkq::BattleResult result =
            pkq::ResolveBattle(player, enemy, 21, 0, 0);
        return result.log.empty() ? -1 : int(result.log.front().actor);
      };
      auto baseline_first_actor = [&](bool legacy) {
        pkq::BattleActor player = duel_actor(1000, 10, 100, 0);
        pkq::BattleActor enemy = duel_actor(1000, 100, 110, 1);
        if (!legacy) {
          pkq::BattleTeam team;
          team.camp = 0;
          team.Add(player);
          pkq::BattleTeam foes;
          foes.camp = 1;
          foes.Add(enemy);
          const pkq::BattleResult result =
              pkq::ResolveTeamBattle(team, foes, 21, 0, 0, &skill_catalog);
          return result.log.empty() ? -1 : int(result.log.front().actor);
        }
        const pkq::BattleResult result =
            pkq::ResolveBattle(player, enemy, 21, 0, 0);
        return result.log.empty() ? -1 : int(result.log.front().actor);
      };
      expect(baseline_first_actor(false) == 1 &&
                 round_slow_first_actor(false) == 0 &&
                 baseline_first_actor(true) == 1 &&
                 round_slow_first_actor(true) == 0,
             "trainer type 5 round slow flips turn order in team and legacy "
             "battles");
      pkq::BattleActor slow_target;
      slow_target.max_hp = 1000;
      slow_target.hp = 1000;
      slow_target.speed = 300;
      pkq::BattleBuff slow_buff;
      slow_buff.buff_id = pkq::TrainerProfBuffId(5);
      slow_buff.is_debuff = true;
      slow_buff.turns_left = 1;
      slow_buff.speed_flat = -20;
      slow_target.buffs.push_back(slow_buff);
      expect(pkq::StatsResolver().Resolve(slow_target).speed == 280,
             "trainer type 5 speed_flat reduces resolved speed");

      // Type 6 cleanses control buffs when the owner is hit; only after real
      // damage and only while control is present.
      pkq::BattleActor cleanser;
      cleanser.max_hp = 1000;
      cleanser.hp = 1000;
      cleanser.trainer_control_cleanse_bp = 10000;
      pkq::BattleBuff stun;
      stun.buff_id = 901;
      stun.is_stun = true;
      stun.is_debuff = true;
      stun.turns_left = 2;
      cleanser.buffs.push_back(stun);
      pkq::BattleBuff silence = stun;
      silence.buff_id = 902;
      silence.is_stun = false;
      silence.is_silence = true;
      cleanser.buffs.push_back(silence);
      std::mt19937_64 cleanse_rng(5);
      pkq::ApplyTrainerControlCleanse(cleanser, cleanse_rng);
      expect(cleanser.buffs.empty(),
             "trainer type 6 cleanses stun and silence on proc");
      pkq::BattleActor hit_cleanse = duel_actor(1000, 100, 100, 0);
      hit_cleanse.trainer_control_cleanse_bp = 10000;
      hit_cleanse.buffs.push_back(stun);
      auto round_one_actor_hit = [&](bool with_cleanse) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = hit_cleanse;
        if (!with_cleanse) hero.trainer_control_cleanse_bp = 0;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        enemy.Add(duel_actor(1000, 100, 200, 1));
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, 33, 0, 0, &skill_catalog);
        for (const pkq::BattleLogEntry& entry : result.log) {
          if (entry.round == 1 && entry.actor == 0 && entry.damage > 0) {
            return true;
          }
        }
        return false;
      };
      expect(!round_one_actor_hit(false) && round_one_actor_hit(true),
             "trainer type 6 cleanses stun after the first incoming hit so "
             "the owner acts in round one");
    }

    const pkq::SkillDef* medal_43028 = skill_catalog.FindMedalSkill(43028);
    expect(medal_43028 != nullptr && medal_43028->id == 43028 &&
               medal_43028->source == pkq::SkillSource::kMain &&
               medal_43028->HasSource(pkq::SkillSource::kMedal) &&
               medal_43028->source_mask ==
                   (pkq::SkillSourceBit(pkq::SkillSource::kMain) |
                    pkq::SkillSourceBit(pkq::SkillSource::kMedal)),
           "medal_skill 43028 aliases the existing main skill row");
    expect(skill_catalog.FindMedalSkillByRow(1) != nullptr &&
               skill_catalog.FindMedalSkillByRow(1)->id == 43001 &&
               skill_catalog.FindMedalSkillByRow(30) != nullptr &&
               skill_catalog.FindMedalSkillByRow(30)->id == 43030 &&
               skill_catalog.FindMedalSkillByRow(31) == nullptr,
           "medal row ids map to their main skill ids");
    expect(skill_catalog.FindMedalSkill(12011) == nullptr &&
               pkq::FindGeneratedMedalSkill(43030) != nullptr &&
               pkq::FindGeneratedMedalSkill(43030)->row_id == 30 &&
               pkq::FindGeneratedMedalSkill(12011) == nullptr,
           "medal lookups reject ids outside medal_skill");

    pkq::BattleActor actor;
    actor.skill_slots[2] = 1007;
    actor.medal_skill_ids = {43028};
    actor.awake_skill_ids = {3101};
    bool saw_slot = false;
    bool saw_medal = false;
    bool saw_awake_as_main = false;
    for (uint32_t id : pkq::CollectPassiveSkillIds(actor)) {
      if (id == 1007) saw_slot = true;
      if (id == 43028) saw_medal = true;
      if (id == 3101) saw_awake_as_main = true;
    }
    const std::vector<uint16_t> awake_ids = pkq::CollectAwakeSkillIds(actor);
    expect(saw_slot && saw_medal && !saw_awake_as_main && awake_ids.size() == 1 &&
               awake_ids[0] == 3101,
           "passive collection keeps awake ids out of the main passive namespace");
  }

  // M46h: zskill_des / zequip metadata in their own namespace (24 ids absent
  // from the main table; 96 raw Z rows and 96 key-stone item mappings).
  {
    const pkq::SkillCatalog skill_catalog;
    expect(skill_catalog.ZSkillCount() == 96 &&
               skill_catalog.z_skills().size() == 96,
           "SkillCatalog exposes all 96 raw Z-skill level rows");
    const pkq::SkillDef* z27130 = skill_catalog.FindZSkill(27130, 1);
    expect(z27130 != nullptr && z27130->source == pkq::SkillSource::kZSkill &&
               z27130->row_id == 1 && z27130->level == 1 &&
               z27130->primary_family == pkq::SkillFamily::kDamageAoe &&
               z27130->ratio_bp == 16000 && z27130->times == 6 &&
               !z27130->HasSource(pkq::SkillSource::kMain) &&
               skill_catalog.Find(27130) == nullptr,
           "Z skill 27130 level 1 stays out of the main table namespace");
    const pkq::SkillDef* z27250 = skill_catalog.FindZSkill(27250, 1);
    expect(z27250 != nullptr && z27250->percent_bp == 13500 &&
               z27250->multiplier_bp == 20000,
           "Z skill 27250 level 1 keeps its 135% ougi and 2x HP damage");
    const pkq::SkillDef* z37010 = skill_catalog.FindZSkill(37010, 1);
    expect(z37010 != nullptr && z37010->ratio_bp == 7500 &&
               z37010->times == 13 &&
               z37010->HasFamily(pkq::SkillFamily::kMultiHit) &&
               z37010->HasFamily(pkq::SkillFamily::kDamageAoe),
           "Z skill 37010 level 1 carries 13 hits at 75% AoE damage");
    const pkq::SkillDef* placeholder = skill_catalog.FindZSkill(27260, 1);
    expect(placeholder != nullptr &&
               placeholder->primary_family == pkq::SkillFamily::kSpecial &&
               placeholder->HasTag(pkq::kSkillTagMask_Placeholder) &&
               placeholder->percent_bp == 0 && placeholder->times == 0,
           "placeholder Z skill descriptions are marked special/placeholder");
    const pkq::SkillDef* dup_level = skill_catalog.FindZSkill(27350, 1);
    const pkq::SkillDef* row29 = skill_catalog.FindZSkillByRow(29);
    expect(dup_level != nullptr && dup_level->row_id == 13 &&
               row29 != nullptr && row29->row_id == 29 &&
               row29->HasTag(pkq::kSkillTagMask_Placeholder),
           "duplicate 27350 level-1 row 29 stays queryable by row id");
    expect(skill_catalog.FindZSkill(27360, 1) == nullptr &&
               skill_catalog.FindZSkill(27130, 5) == nullptr &&
               skill_catalog.FindZSkill(12011, 1) == nullptr,
           "Z-skill lookups reject missing levels and main-table ids");
    const pkq::GeneratedZSkillEffect* generated_z =
        pkq::FindGeneratedZSkill(37);
    expect(generated_z != nullptr && generated_z->skill_id == 37010 &&
               generated_z->level == 1 && generated_z->ratio_bp == 7500 &&
               generated_z->times == 13,
           "generated Z-skill row keeps raw row id, level and fields");
    const pkq::GeneratedZEquipItem* equip_first =
        pkq::FindGeneratedZEquip(16401);
    const pkq::GeneratedZEquipItem* equip_last =
        pkq::FindGeneratedZEquip(16724);
    expect(pkq::kGeneratedZEquipItemCount == 96 &&
               equip_first != nullptr && equip_first->energy == 5 &&
               equip_first->power_level == 1 && equip_first->ger_id == 27130 &&
               equip_first->skill_id == 27130 &&
               equip_last != nullptr && equip_last->energy == 8 &&
               equip_last->power_level == 4 && equip_last->skill_id == 37290 &&
               pkq::FindGeneratedZEquip(99999) == nullptr,
           "zequip key-stone items map to all 24 Z skills and levels 1..4");
  }

  // M46e: medal formations (灵能阵) and medal passive behavior.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    expect(skill_catalog.MedalCombinationCount() == 7,
           "SkillCatalog exposes all 7 medal formations");
    const pkq::MedalCombinationProto* combo1_proto =
        nullptr;  // catalog-free tests still resolve generated metadata
    (void)combo1_proto;
    const pkq::SkillDef* combo1 = skill_catalog.FindMedalCombination(1);
    const pkq::SkillDef* combo2 = skill_catalog.FindMedalCombination(2);
    const pkq::SkillDef* combo3 = skill_catalog.FindMedalCombination(3);
    const pkq::SkillDef* combo4 = skill_catalog.FindMedalCombination(4);
    const pkq::SkillDef* combo5 = skill_catalog.FindMedalCombination(5);
    const pkq::SkillDef* combo6 = skill_catalog.FindMedalCombination(6);
    const pkq::SkillDef* combo7 = skill_catalog.FindMedalCombination(7);
    expect(combo1 != nullptr && combo1->source == pkq::SkillSource::kMedalCombination &&
               combo1->flat_value == 500 &&
               combo1->HasStat(pkq::kSkillStatMask_ArmorBreak) &&
               combo1->target_shape == pkq::SkillTargetShape::kAoe,
           "formation 1 is a team-wide +500 armor-break effect");
    expect(combo2 != nullptr && combo2->flat_value == 1000 &&
               combo2->HasStat(pkq::kSkillStatMask_Attack) &&
               combo3 != nullptr && combo3->flat_value == 1000 &&
               combo3->HasStat(pkq::kSkillStatMask_Armor),
           "formation 2/3 grant +1000 attack/armor to the team");
    expect(combo4 != nullptr && combo4->primary_family == pkq::SkillFamily::kShield &&
               combo4->percent_bp == 1000 &&
               combo5 != nullptr && combo5->primary_family == pkq::SkillFamily::kStatBuff &&
               combo5->percent_bp == 500 &&
               combo5->HasStat(pkq::kSkillStatMask_DamageValue),
           "formation 4/5 apply -10% damage taken and +5% damage dealt");
    expect(combo6 != nullptr && combo6->primary_family == pkq::SkillFamily::kShield &&
               combo6->percent_bp == 2000 &&
               combo6->HasTiming(pkq::kSkillTimingMask_OnEnter) &&
               combo6->HasStat(pkq::kSkillStatMask_Hp),
           "formation 6 is an on-enter 20% max-HP team shield");
    expect(combo7 != nullptr && combo7->primary_family == pkq::SkillFamily::kComboChase &&
               combo7->times == 2 && combo7->duration == 3 &&
               combo7->HasTiming(pkq::kSkillTimingMask_OnEnter),
           "formation 7 grants two attacks per round for 3 rounds");
    expect(skill_catalog.FindMedalCombination(8) == nullptr,
           "formation lookup rejects unknown ids");

    pkq::BattleTeam formation_team;
    formation_team.camp = 0;
    pkq::BattleActor hero = actor_of(10000, 1000, 1000, 1, 0);
    hero.medal_combination_ids = {1, 2, 3, 4, 5, 6, 7, 7};
    pkq::BattleActor ally = actor_of(10000, 500, 500, 2, 0);
    formation_team.Add(hero);
    formation_team.Add(ally);
    pkq::ApplyMedalCombinations(skill_catalog, formation_team);
    const pkq::BattleStats hero_stats =
        pkq::StatsResolver().Resolve(formation_team.members[0]);
    const pkq::BattleStats ally_stats =
        pkq::StatsResolver().Resolve(formation_team.members[1]);
    expect(hero_stats.attack == 2000 && ally_stats.attack == 1500 &&
               hero_stats.armor == 1000 && hero_stats.armor_break == 500 &&
               hero_stats.damage_taken_percent == -10 &&
               hero_stats.damage_dealt_percent == 5,
           "ApplyMedalCombinations applies team stats to every living member");
    uint64_t shield_pool = 0;
    int shield_buffs = 0;
    int combo7_buffs = 0;
    int combo7_turns = 0;
    int combo7_attacks = 0;
    for (const pkq::BattleBuff& buff : formation_team.members[0].buffs) {
      if (buff.buff_id == pkq::MedalCombinationBuffId(6)) {
        shield_pool = buff.shield_hp;
        ++shield_buffs;
      }
      if (buff.buff_id == pkq::MedalCombinationBuffId(7)) {
        ++combo7_buffs;
        combo7_turns = buff.turns_left;
        combo7_attacks = buff.attacks_per_turn;
      }
    }
    expect(shield_buffs == 1 && shield_pool == 2000 &&
               combo7_buffs == 1 && combo7_turns == 3 &&
               combo7_attacks == 2,
           "formation 6/7 install one HP shield and one 2-attack buff per member");

    pkq::BattleTeam shield_team;
    shield_team.camp = 0;
    pkq::BattleActor shielded = actor_of(10000, 100, 100, 1, 0);
    shielded.medal_combination_ids = {6};
    shield_team.Add(shielded);
    pkq::ApplyMedalCombinations(skill_catalog, shield_team);
    const pkq::StatsResolver::DamageResult shield_hit =
        pkq::StatsResolver().ApplyDamage(shield_team.members[0], 3000);
    expect(shield_hit.shield_absorbed == 2000 && shield_hit.hp_loss == 1000 &&
               shield_team.members[0].hp == 9000,
           "formation 6 HP shield absorbs 20% max HP before HP loss");

    auto run_formation_skill = [&](bool player_combo5, bool enemy_combo4) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor p = actor_of(10000, 1000, 2000, 1, 0);
      p.skill_slots[0] = 12011;
      if (player_combo5) p.medal_combination_ids = {5};
      player.Add(p);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor e = actor_of(10000, 1, 1, -1, 1);
      if (enemy_combo4) e.medal_combination_ids = {4};
      enemy.Add(e);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 901, 0, 0, &skill_catalog);
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.actor == 0 && entry.skill_id == 12011) return entry.damage;
      }
      return 0u;
    };
    expect(run_formation_skill(true, false) == 1050 &&
               run_formation_skill(false, true) == 900,
           "formation 5 raises outgoing damage 5% and formation 4 cuts damage taken 10%");

    pkq::BattleTeam combo7_player;
    combo7_player.camp = 0;
    pkq::BattleActor combo7_hero = actor_of(20000, 1000, 2000, 1, 0);
    combo7_hero.medal_combination_ids = {7};
    combo7_player.Add(combo7_hero);
    pkq::BattleTeam combo7_enemy;
    combo7_enemy.camp = 1;
    combo7_enemy.Add(actor_of(200000, 1, 1, -1, 1));
    const pkq::BattleResult combo7_result = pkq::ResolveTeamBattle(
        combo7_player, combo7_enemy, 903, 0, 0, &skill_catalog);
    int combo7_round1_hits = 0;
    int combo7_round4_hits = 0;
    for (const pkq::BattleLogEntry& entry : combo7_result.log) {
      if (entry.actor != 0 || entry.action_id != 21) continue;
      if (entry.round == 1) ++combo7_round1_hits;
      if (entry.round == 4) ++combo7_round4_hits;
    }
    expect(combo7_round1_hits == 2 && combo7_round4_hits == 1,
           "formation 7 adds a second basic attack for exactly 3 rounds");

    auto run_medal_ultimate = [&](uint16_t medal_id, uint32_t seed,
                                  int8_t target_slot, bool with_medal) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor p = actor_of(20000, 1000, 2000, 1, 0);
      p.anger = 100;
      p.skill_slots[0] = 12011;
      p.skill_slots[1] = 12012;
      if (with_medal) p.medal_skill_ids = {medal_id};
      player.Add(p);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor e = actor_of(200000, 1, 1, target_slot, 1);
      enemy.Add(e);
      return pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
    };
    const pkq::BattleResult debuff_with =
        run_medal_ultimate(43003, 906, -1, true);
    const pkq::BattleResult debuff_without =
        run_medal_ultimate(43003, 906, -1, false);
    auto round2_skill_damage = [](const pkq::BattleResult& result) -> uint32_t {
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.actor == 0 && entry.round == 2 &&
            entry.skill_id == 12011) {
          return entry.damage;
        }
      }
      return 0;
    };
    expect(round2_skill_damage(debuff_with) == 1050 &&
               round2_skill_damage(debuff_without) == 1000,
           "medal 43003 applies its post-ultimate -5% defense debuff");

    int trio_hits = 0;
    int quint_hits = 0;
    for (const pkq::BattleLogEntry& entry :
         run_medal_ultimate(43015, 904, -1, true).log) {
      if (entry.actor == 0 && entry.round == 1 && entry.action_id == 21 &&
          entry.skill_id == 43015) {
        ++trio_hits;
      }
    }
    for (const pkq::BattleLogEntry& entry :
         run_medal_ultimate(43019, 904, -1, true).log) {
      if (entry.actor == 0 && entry.round == 1 && entry.action_id == 21 &&
          entry.skill_id == 43019) {
        ++quint_hits;
      }
    }
    expect(trio_hits == 3 && quint_hits == 5,
           "medals 43015/43019 fire 3/5 follow-up attacks after the ultimate");

    auto first_enemy_basic_damage = [&](bool with_43010) -> uint32_t {
      const pkq::BattleResult result =
          run_medal_ultimate(43010, 905, -1, with_43010);
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.actor == 1 && entry.action_id == 21) return entry.damage;
      }
      return 0;
    };
    const uint32_t hit_with = first_enemy_basic_damage(true);
    const uint32_t hit_without = first_enemy_basic_damage(false);
    expect(hit_without > 0 && hit_with == hit_without * 85 / 100,
           "medal 43010 reduces the next incoming hit by 15%");

    int executes_found = 0;
    for (uint32_t seed = 1; seed <= 400 && executes_found == 0; ++seed) {
      const pkq::BattleResult result =
          run_medal_ultimate(43020, seed, -1, true);
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.actor == 0 && entry.skill_id == 43020 &&
            entry.lethal) {
          ++executes_found;
          break;
        }
      }
    }
    expect(executes_found == 1,
           "medal 43020 can execute its ultimate victim on a lethal roll");

    pkq::BattleTeam revive_player;
    revive_player.camp = 0;
    pkq::BattleActor revive_hero = actor_of(20000, 1000, 2000, 1, 0);
    revive_hero.revive_charges = 1;
    revive_hero.revive_hp_percent = 50;
    revive_hero.revive_anger_percent = 50;
    revive_hero.energy_max = 200;
    revive_player.Add(revive_hero);
    const pkq::StatsResolver::DamageResult revive_hit =
        pkq::StatsResolver().ApplyDamage(revive_player.members[0], 50000);
    expect(revive_hit.revived && revive_player.members[0].hp == 10000 &&
               revive_player.members[0].anger == 100,
           "revive restores configured HP and anger percentages (43022: 50%)");

    pkq::BattleTeam penalty_player;
    penalty_player.camp = 0;
    pkq::BattleActor penalty_hero = actor_of(20000, 1000, 2000, 1, 0);
    penalty_hero.skill_slots[0] = 12011;
    penalty_hero.medal_skill_ids = {43023};
    penalty_player.Add(penalty_hero);
    pkq::BattleTeam penalty_enemy;
    penalty_enemy.camp = 1;
    pkq::BattleActor victim = actor_of(10000, 1, 1, -1, 1);
    victim.hp = 500;
    victim.revive_charges = 1;
    victim.revive_hp_percent = 100;
    penalty_enemy.Add(victim);
    penalty_enemy.Add(actor_of(200000, 1, 1, -2, 1));
    const pkq::BattleResult penalty_result = pkq::ResolveTeamBattle(
        penalty_player, penalty_enemy, 908, 0, 0, &skill_catalog);
    bool victim_revived = false;
    uint32_t next_round_damage = 0;
    for (const pkq::BattleLogEntry& entry : penalty_result.log) {
      if (entry.actor == 1 && entry.revived && entry.target_slot == -1) {
        victim_revived = true;
      }
      if (entry.actor == 0 && entry.round == 2 &&
          entry.skill_id == 12011 && entry.target_slot == -2) {
        next_round_damage = entry.damage;
      }
    }
    expect(!victim_revived && next_round_damage == 500,
           "medal 43023 blocks revive and halves the wearer's later damage");

    int interrupt_seen = 0;
    for (uint32_t seed = 1; seed <= 200 && interrupt_seen == 0; ++seed) {
      pkq::BattleTeam low_player;
      low_player.camp = 0;
      pkq::BattleActor fragile = actor_of(100, 1, 1, 1, 0);
      fragile.medal_skill_ids = {43021};
      low_player.Add(fragile);
      pkq::BattleTeam killer_enemy;
      killer_enemy.camp = 1;
      killer_enemy.Add(actor_of(100000, 1000, 2000, -1, 1));
      const pkq::BattleResult result = pkq::ResolveTeamBattle(
          low_player, killer_enemy, seed, 0, 0, &skill_catalog);
      bool enemy_damaged_round1 = false;
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.round == 1 && entry.actor == 1 && entry.damage > 0) {
          enemy_damaged_round1 = true;
        }
      }
      if (!enemy_damaged_round1) ++interrupt_seen;
    }
    expect(interrupt_seen > 0,
           "medal 43021 team passive can interrupt an incoming attack");

    pkq::BattleTeam hot_player;
    hot_player.camp = 0;
    pkq::BattleActor fallen = actor_of(1000, 1, 1, 1, 0);
    fallen.medal_skill_ids = {43030};
    pkq::BattleActor mourner = actor_of(2000, 1, 1, 2, 0);
    mourner.hp = 1000;
    hot_player.Add(fallen);
    hot_player.Add(mourner);
    pkq::BattleTeam hot_enemy;
    hot_enemy.camp = 1;
    hot_enemy.Add(actor_of(100000, 10000, 2000, -1, 1));
    const pkq::BattleResult hot_result = pkq::ResolveTeamBattle(
        hot_player, hot_enemy, 909, 0, 0, &skill_catalog);
    uint64_t hot_heal = 0;
    for (const pkq::BattleLogEntry& entry : hot_result.log) {
      if (entry.actor == 0 && entry.skill_id == 43030 && entry.heal > 0) {
        hot_heal = entry.heal;
        break;
      }
    }
    expect(hot_heal == 200,
           "medal 43030 heals living allies 10% max HP per turn after death");
  }

  // M46f: awakeSkill runtime (phase 1, synthetic awake_skill_ids).
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    const pkq::SkillDef* awake_4101 = skill_catalog.FindAwake(4101);
    const pkq::SkillDef* awake_4201 = skill_catalog.FindAwake(4201);
    const pkq::SkillDef* awake_4301 = skill_catalog.FindAwake(4301);
    const pkq::SkillDef* awake_5501 = skill_catalog.FindAwake(5501);
    const pkq::SkillDef* awake_1301 = skill_catalog.FindAwake(1301);
    expect(awake_4101 != nullptr &&
               awake_4101->HasTiming(pkq::kSkillTimingMask_NormalAttack) &&
               !awake_4101->HasTiming(pkq::kSkillTimingMask_Ultimate),
           "awake 4101 is a normal-skill damage coefficient passive");
    expect(awake_4201 != nullptr &&
               awake_4201->HasTiming(pkq::kSkillTimingMask_Ultimate) &&
               awake_4301 != nullptr &&
               awake_4301->HasTiming(pkq::kSkillTimingMask_NormalAttack) &&
               awake_4301->HasTiming(pkq::kSkillTimingMask_Ultimate),
           "awake 4201/4301 expose ultimate-only and both-skill coefficients");
    expect(awake_5501 != nullptr &&
               awake_5501->HasTiming(pkq::kSkillTimingMask_Ultimate) &&
               !awake_5501->HasTiming(pkq::kSkillTimingMask_NormalAttack),
           "awake 5501 extra-attack trigger fires only after the ultimate");
    expect(awake_1301 != nullptr && awake_1301->value1 == 2500.0f &&
               awake_1301->value2 == 25000.0f,
           "awake 1301 keeps both raw stat values (attack and HP)");

    pkq::BattleTeam stat_team;
    stat_team.camp = 0;
    pkq::BattleActor stat_hero = actor_of(100000, 1000, 1000, 1, 0);
    stat_hero.awake_skill_ids = {1101, 1201, 1301, 2101,
                                 2201, 2301, 2401};
    stat_team.Add(stat_hero);
    pkq::ApplyAwakeStartup(skill_catalog, stat_team);
    const pkq::BattleStats stat_result =
        pkq::StatsResolver().Resolve(stat_team.members[0]);
    expect(stat_result.attack == 8500 && stat_result.max_hp == 175000 &&
               stat_team.members[0].hp == 175000 &&
               stat_result.armor == 20 && stat_result.armor_break == 40 &&
               stat_result.magic_pen == 40 && stat_result.magic_resist == 20 &&
               stat_result.crit == 40,
           "ApplyAwakeStartup applies flat attack/HP/armor/magic/crit passives");

    pkq::BattleTeam aura_team;
    aura_team.camp = 0;
    pkq::BattleActor aura_hero = actor_of(10000, 1000, 1000, 1, 0);
    aura_hero.awake_skill_ids = {3101, 3301};
    pkq::BattleActor aura_ally = actor_of(10000, 500, 500, 2, 0);
    aura_team.Add(aura_hero);
    aura_team.Add(aura_ally);
    pkq::ApplyAwakeStartup(skill_catalog, aura_team);
    const pkq::BattleStats aura_hero_stats =
        pkq::StatsResolver().Resolve(aura_team.members[0]);
    const pkq::BattleStats aura_ally_stats =
        pkq::StatsResolver().Resolve(aura_team.members[1]);
    expect(aura_hero_stats.attack == 1450 && aura_hero_stats.max_hp == 11500 &&
               aura_team.members[0].hp == 11500 &&
               aura_ally_stats.attack == 725 &&
               aura_ally_stats.max_hp == 11500 &&
               aura_team.members[1].hp == 11500,
           "awake 3101/3301 attack and HP auras cover every living ally");

    auto run_awake_battle = [&](std::vector<uint16_t> awake_ids,
                                uint32_t seed, bool ultimate,
                                uint32_t enemy_hp, uint32_t enemy_attack,
                                uint32_t enemy_speed, uint32_t hero_hp,
                                uint32_t hero_attack, uint32_t hero_speed) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero =
          actor_of(hero_hp, hero_attack, hero_speed, 1, 0);
      if (hero_hp != 20000) hero.hp = hero_hp / 2;
      if (ultimate) hero.anger = 100;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 12012;
      hero.awake_skill_ids = std::move(awake_ids);
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(enemy_hp, enemy_attack, enemy_speed, -1, 1));
      return pkq::ResolveTeamBattle(player, enemy, seed, 0, 0,
                                   &skill_catalog);
    };

    auto normal_damage = [&](uint16_t awake_id) -> uint32_t {
      const pkq::BattleResult result = run_awake_battle(
          {awake_id}, 1, false, 200000, 1, 1, 20000, 1000, 2000);
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.actor == 0 && entry.skill_id == 12011) {
          return entry.damage;
        }
      }
      return 0;
    };
    auto ultimate_damage = [&](uint16_t awake_id) -> uint32_t {
      const pkq::BattleResult result = run_awake_battle(
          {awake_id}, 1, true, 200000, 1, 1, 20000, 1000, 2000);
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.actor == 0 && entry.skill_id == 12012) {
          return entry.damage;
        }
      }
      return 0;
    };
    expect(normal_damage(4101) == 1090 && ultimate_damage(4101) == 1700,
           "awake 4101 raises only normal-skill damage by 9%");
    expect(ultimate_damage(4201) == 1853 && normal_damage(4201) == 1000,
           "awake 4201 raises only ultimate damage by 9%");
    expect(normal_damage(4301) == 1045 && ultimate_damage(4301) == 1776,
           "awake 4301 raises both normal and ultimate damage by 4.5%");

    bool control_seen = false;
    for (uint32_t seed = 1; seed <= 100 && !control_seen; ++seed) {
      const pkq::BattleResult result = run_awake_battle(
          {5307}, seed, true, 200000, 10000, 1000, 20000, 1, 2000);
      bool enemy_hit_round1 = false;
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.round == 1 && entry.actor == 1 &&
            entry.action_id == 21) {
          enemy_hit_round1 = true;
        }
      }
      if (!enemy_hit_round1) control_seen = true;
    }
    expect(control_seen,
           "awake 5307 can stun the ultimate victim for one round");

    bool explosion_seen = false;
    for (uint32_t seed = 1; seed <= 100 && !explosion_seen; ++seed) {
      const pkq::BattleResult result = run_awake_battle(
          {5217}, seed, true, 200000, 1, 1, 20000, 1000, 2000);
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.skill_id == 5217 && entry.action_id == 51 &&
            entry.damage == 850) {
          explosion_seen = true;
          break;
        }
      }
    }
    expect(explosion_seen,
           "awake 5217 explodes for 50% of the ultimate's damage");

    bool chase_seen = false;
    for (uint32_t seed = 1; seed <= 100 && !chase_seen; ++seed) {
      const pkq::BattleResult result = run_awake_battle(
          {5507}, seed, true, 200000, 1, 1, 20000, 1000, 2000);
      int extras = 0;
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.round == 1 && entry.actor == 0 &&
            entry.action_id == 21 && entry.skill_id == 5507) {
          ++extras;
        }
      }
      if (extras == 1) chase_seen = true;
    }
    expect(chase_seen,
           "awake 5507 triggers one extra basic attack after the ultimate");

    bool heal_seen = false;
    for (uint32_t seed = 1; seed <= 100 && !heal_seen; ++seed) {
      const pkq::BattleResult result = run_awake_battle(
          {5417}, seed, true, 200000, 1, 1, 10000, 1000, 2000);
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.skill_id == 5417 && entry.heal == 1000) {
          heal_seen = true;
          break;
        }
      }
    }
    expect(heal_seen,
           "awake 5417 heals 10% max HP after the ultimate");

    bool bleed_seen = false;
    for (uint32_t seed = 1; seed <= 100 && !bleed_seen; ++seed) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(20000, 1000, 2000, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 12012;
      hero.skill_slots[2] = 17173;  // +30% ultimate crit chance
      hero.awake_skill_ids = {5701};
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(200000, 1, 1, -1, 1));
      const pkq::BattleResult result = pkq::ResolveTeamBattle(
          player, enemy, seed, 0, 0, &skill_catalog);
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.skill_id == 5701 && entry.action_id == 51 &&
            entry.damage == 170) {
          bleed_seen = true;
          break;
        }
      }
    }
    expect(bleed_seen,
           "awake 5701 applies a 10% ultimate-damage bleed on critical ultimates");
  }

  // M46b-1: first skill executor pass across the basic effect families.
  {
    const pkq::SkillCatalog skill_catalog;
    auto make_fighter = [](uint32_t type_id, uint32_t hp, uint32_t attack,
                           int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.type_id = type_id;
      actor.name = "unit";
      actor.level = 1;
      actor.max_hp = hp;
      actor.hp = hp;
      actor.attack = attack;
      actor.speed = attack;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    auto make_team = [&make_fighter](uint8_t camp, int count, uint32_t hp,
                                     uint32_t attack) {
      pkq::BattleTeam team;
      team.camp = camp;
      for (int i = 0; i < count; ++i) {
        pkq::BattleActor actor = make_fighter(
            static_cast<uint32_t>(1000 + i), hp, attack,
            static_cast<int8_t>(camp == 0 ? i + 1 : -(i + 1)), camp);
        team.Add(actor);
      }
      return team;
    };

    {
      pkq::BattleTeam allies = make_team(0, 1, 5000, 1000);
      pkq::BattleTeam enemies = make_team(1, 1, 5000, 100);
      std::mt19937_64 rng(1);
      const pkq::SkillCastResult cast =
          pkq::CastSkill(*skill_catalog.Find(12011), allies.members[0], allies,
                         enemies, rng, 1);
      expect(cast.cast && enemies.members[0].hp == 4000,
             "12011 deals 100% attack to one enemy");
      expect(cast.log.size() == 1 && cast.log[0].skill_id == 12011 &&
                 cast.log[0].target_slot == -1,
             "12011 logs one hurt entry with skill id and target slot");
    }

    {
      pkq::BattleTeam allies = make_team(0, 1, 5000, 1000);
      pkq::BattleTeam enemies = make_team(1, 2, 5000, 100);
      std::mt19937_64 rng(2);
      const pkq::SkillCastResult cast =
          pkq::CastSkill(*skill_catalog.Find(15041), allies.members[0], allies,
                         enemies, rng, 1);
      expect(cast.cast && enemies.members[0].hp == 4300 &&
                 enemies.members[1].hp == 4300,
             "15041 deals 70% attack to both front-row enemies");
      expect(cast.total_damage == 1400 && cast.log.size() == 2,
             "15041 reports total damage across targets");
    }

    {
      pkq::BattleTeam allies = make_team(0, 2, 1000, 100);
      pkq::BattleTeam enemies = make_team(1, 1, 1000, 100);
      std::mt19937_64 rng(3);
      const pkq::SkillCastResult cast =
          pkq::CastSkill(*skill_catalog.Find(1007), allies.members[0], allies,
                         enemies, rng, 1);
      expect(cast.cast && allies.members[0].buffs.size() == 1 &&
                 allies.members[1].buffs.size() == 1 &&
                 allies.members[0].buffs[0].attack_percent == 10,
             "1007 applies +10% attack to every ally");
      const pkq::BattleStats stats =
          pkq::StatsResolver().Resolve(allies.members[0]);
      expect(stats.attack == 110, "attack buff changes effective stats");
    }

    {
      pkq::BattleTeam allies = make_team(0, 1, 1000, 100);
      pkq::BattleTeam enemies = make_team(1, 1, 1000, 100);
      std::mt19937_64 rng(4);
      const pkq::SkillCastResult cast =
          pkq::CastSkill(*skill_catalog.Find(43003), allies.members[0], allies,
                         enemies, rng, 1);
      expect(cast.cast && enemies.members[0].buffs.size() == 1 &&
                 enemies.members[0].buffs[0].damage_taken_percent == 5 &&
                 enemies.members[0].buffs[0].turns_left == 2,
             "43003 applies +5% damage taken for 2 rounds");
      const pkq::StatsResolver::DamageResult applied =
          pkq::StatsResolver().ApplyDamage(enemies.members[0], 100);
      expect(applied.hp_loss == 105, "vulnerability debuff raises damage by 5%");
    }

    {
      pkq::BattleTeam allies = make_team(0, 2, 1000, 100);
      pkq::BattleTeam enemies = make_team(1, 1, 1000, 100);
      std::mt19937_64 rng(5);
      const pkq::SkillCastResult cast =
          pkq::CastSkill(*skill_catalog.Find(43028), allies.members[0], allies,
                         enemies, rng, 1);
      int shielded = 0;
      pkq::BattleActor* target = nullptr;
      for (size_t i = 0; i < allies.count; ++i) {
        if (!allies.members[i].buffs.empty()) {
          ++shielded;
          target = &allies.members[i];
        }
      }
      expect(cast.cast && shielded == 1 && target != nullptr &&
                 target->buffs[0].shield_percent == 30 &&
                 target->buffs[0].turns_left == 3,
             "43028 gives one ally a 30% 3-round shield");
      if (target != nullptr) {
        const pkq::StatsResolver::DamageResult applied =
            pkq::StatsResolver().ApplyDamage(*target, 100);
        expect(applied.hp_loss == 70 && applied.shield_absorbed == 30 &&
                   target->buffs.empty(),
               "shield absorbs 30% of the next hit and is consumed");
      }
    }

    {
      pkq::BattleTeam allies = make_team(0, 1, 1000, 100);
      pkq::BattleTeam base_enemies = make_team(1, 1, 1000, 100);
      int landed = 0;
      for (uint64_t seed = 1; seed <= 100 && landed == 0; ++seed) {
        pkq::BattleTeam enemies = base_enemies;
        std::mt19937_64 rng(seed);
        const pkq::SkillCastResult cast =
            pkq::CastSkill(*skill_catalog.Find(43027), allies.members[0], allies,
                           enemies, rng, 1);
        if (cast.cast && !enemies.members[0].buffs.empty() &&
            enemies.members[0].buffs[0].dot_percent_per_turn == 10 &&
            enemies.members[0].buffs[0].turns_left == 3) {
          landed = 1;
        }
      }
      expect(landed == 1, "43027 applies 10% DoT for 3 rounds when chance lands");
    }

    {
      pkq::BattleTeam allies = make_team(0, 1, 1000, 1000);
      allies.members[0].hp = 500;
      pkq::BattleTeam enemies = make_team(1, 4, 10000, 100);
      std::mt19937_64 rng(6);
      const pkq::SkillCastResult cast =
          pkq::CastSkill(*skill_catalog.Find(17061), allies.members[0], allies,
                         enemies, rng, 1);
      int hit = 0;
      for (size_t i = 0; i < enemies.count; ++i) {
        if (enemies.members[i].hp < 10000) ++hit;
      }
      expect(cast.cast && hit == 3 && cast.total_damage == 3000 &&
                 allies.members[0].hp == 800 && cast.total_heal == 300,
             "17061 hits 3 of 4 targets and leeches 10% damage");
      pkq::BattleBuff lifesteal_down;
      lifesteal_down.buff_id = pkq::TalentPointBuffId(94001);
      lifesteal_down.is_debuff = true;
      lifesteal_down.is_permanent = true;
      lifesteal_down.lifesteal_percent = -10000;
      allies.members[0].buffs.push_back(lifesteal_down);
      std::mt19937_64 rng_down(6);
      const pkq::SkillCastResult debuffed =
          pkq::CastSkill(*skill_catalog.Find(17061), allies.members[0], allies,
                         enemies, rng_down, 1);
      expect(debuffed.cast && debuffed.total_heal == 0,
             "94001 lifesteal debuff suppresses lifesteal healing");
    }

    {
      const pkq::SkillDef* control = skill_catalog.Find(27203);
      int stuns = 0;
      for (uint64_t seed = 1; seed <= 100; ++seed) {
        pkq::BattleTeam allies = make_team(0, 1, 1000, 100);
        pkq::BattleTeam enemies = make_team(1, 1, 1000, 100);
        std::mt19937_64 rng(seed);
        const pkq::SkillCastResult cast =
            pkq::CastSkill(*control, allies.members[0], allies, enemies, rng, 1);
        if (cast.cast && !enemies.members[0].buffs.empty() &&
            enemies.members[0].buffs[0].is_stun) {
          ++stuns;
        }
      }
      expect(stuns > 0 && stuns < 100, "27203 stun chance is probabilistic");
    }

    {
      const pkq::SkillDef* control = skill_catalog.Find(27203);
      int base_stuns = 0;
      int resist_stuns = 0;
      int tenacity_stuns = 0;
      for (uint64_t seed = 1; seed <= 100; ++seed) {
        pkq::BattleTeam allies = make_team(0, 1, 1000, 100);
        pkq::BattleTeam enemies = make_team(1, 1, 1000, 100);
        std::mt19937_64 rng(seed);
        pkq::CastSkill(*control, allies.members[0], allies, enemies, rng, 1);
        if (!enemies.members[0].buffs.empty() &&
            enemies.members[0].buffs[0].is_stun) {
          ++base_stuns;
        }
        pkq::BattleTeam enemies_resist = make_team(1, 1, 1000, 100);
        enemies_resist.members[0].stun_resist_bp = 10000;
        std::mt19937_64 rng_resist(seed);
        pkq::CastSkill(*control, allies.members[0], allies, enemies_resist,
                       rng_resist, 1);
        if (!enemies_resist.members[0].buffs.empty() &&
            enemies_resist.members[0].buffs[0].is_stun) {
          ++resist_stuns;
        }
        pkq::BattleTeam enemies_tenacity = make_team(1, 1, 1000, 100);
        enemies_tenacity.members[0].tenacity_bp = 10000;
        std::mt19937_64 rng_tenacity(seed);
        pkq::CastSkill(*control, allies.members[0], allies, enemies_tenacity,
                       rng_tenacity, 1);
        if (!enemies_tenacity.members[0].buffs.empty() &&
            enemies_tenacity.members[0].buffs[0].is_stun) {
          ++tenacity_stuns;
        }
      }
      expect(base_stuns > 0 && resist_stuns == 0 && tenacity_stuns == 0,
             "stun resistance and tenacity remove stun chance at 100%");

      const pkq::SkillDef* silence = skill_catalog.Find(37282);
      pkq::BattleTeam allies = make_team(0, 1, 1000, 100);
      pkq::BattleTeam enemies = make_team(1, 1, 1000, 100);
      enemies.members[0].stun_resist_bp = 10000;
      std::mt19937_64 rng_silence(1);
      pkq::CastSkill(*silence, allies.members[0], allies, enemies, rng_silence,
                     1);
      const bool silence_ignores_stun_resist =
          !enemies.members[0].buffs.empty() &&
          enemies.members[0].buffs[0].is_silence;
      pkq::BattleTeam enemies_silenced = make_team(1, 1, 1000, 100);
      enemies_silenced.members[0].tenacity_bp = 10000;
      std::mt19937_64 rng_tenacity(1);
      pkq::CastSkill(*silence, allies.members[0], allies, enemies_silenced,
                     rng_tenacity, 1);
      expect(silence_ignores_stun_resist &&
                 enemies_silenced.members[0].buffs.empty(),
             "silence ignores stun resistance but is blocked by tenacity");

      pkq::SkillDef guaranteed = *control;
      guaranteed.id = 17203;
      guaranteed.percent_bp = 0;
      pkq::BattleTeam plain_allies = make_team(0, 1, 1000, 100);
      pkq::BattleTeam plain_enemies = make_team(1, 1, 1000, 100);
      std::mt19937_64 rng_plain(1);
      pkq::CastSkill(guaranteed, plain_allies.members[0], plain_allies,
                     plain_enemies, rng_plain, 1);
      pkq::BattleTeam resist_allies = make_team(0, 1, 1000, 100);
      pkq::BattleTeam resist_enemies = make_team(1, 1, 1000, 100);
      resist_enemies.members[0].stun_resist_bp = 10000;
      std::mt19937_64 rng_guaranteed(1);
      pkq::CastSkill(guaranteed, resist_allies.members[0], resist_allies,
                     resist_enemies, rng_guaranteed, 1);
      expect(!plain_enemies.members[0].buffs.empty() &&
                 resist_enemies.members[0].buffs.empty(),
             "guaranteed control is scaled to zero by full control resistance");
    }

    {
      pkq::BattleTeam allies = make_team(0, 1, 1000, 100);
      pkq::BattleTeam enemies = make_team(1, 1, 1000, 100);
      std::mt19937_64 rng(7);
      const pkq::SkillCastResult cast =
          pkq::CastSkill(*skill_catalog.Find(1003), allies.members[0], allies,
                         enemies, rng, 1);
      expect(cast.cast && cast.energy_gain == 100 && allies.members[0].anger == 100,
             "1003 grants +100 initial energy");
    }

    {
      pkq::BattleTeam allies = make_team(0, 1, 1000, 100);
      allies.members[0].energy_max = 100;
      pkq::BattleTeam enemies = make_team(1, 1, 1000, 100);
      std::mt19937_64 rng(9);
      const pkq::SkillCastResult cast =
          pkq::CastSkill(*skill_catalog.Find(1005), allies.members[0], allies,
                         enemies, rng, 1);
      expect(cast.cast && allies.members[0].energy_max == 200 &&
                 allies.members[0].anger == 0,
             "1005 raises energy_max by +100 without granting initial anger");
    }

    {
      pkq::BattleTeam allies = make_team(0, 1, 1000, 100);
      pkq::BattleTeam enemies = make_team(1, 1, 1000, 100);
      pkq::BattleBuff buff_up;
      buff_up.is_debuff = false;
      pkq::BattleBuff buff_down;
      buff_down.is_debuff = true;
      enemies.members[0].buffs = {buff_up, buff_down};
      std::mt19937_64 rng(8);
      const pkq::SkillCastResult cast =
          pkq::CastSkill(*skill_catalog.Find(43025), allies.members[0], allies,
                         enemies, rng, 1);
      expect(cast.cast && enemies.members[0].buffs.size() == 1 &&
                 enemies.members[0].buffs[0].is_debuff,
             "43025 dispels enemy buffs and keeps debuffs");
    }

    {
      pkq::BattleTeam allies = make_team(0, 1, 500, 100);
      allies.members[0].hp = 0;
      pkq::BattleTeam enemies = make_team(1, 1, 500, 100);
      std::mt19937_64 rng(9);
      const pkq::SkillCastResult cast =
          pkq::CastSkill(*skill_catalog.Find(1025), allies.members[0], allies,
                         enemies, rng, 1);
      expect(cast.cast && allies.members[0].hp == 500,
             "1025 revives a dead caster at full HP");
    }
  }

  {
    // M46b-3: formation slot unlock levels come from xml/description/formation
    // and a spirit can occupy only one slot.
    pkq::Role role;
    role.level = 1;
    expect(role.FormationSlotLimit() == 2, "level 1 unlocks formation slots 1-2");
    role.level = 20;
    expect(role.FormationSlotLimit() == 3, "level 20 unlocks formation slot 3");
    role.level = 80;
    expect(role.FormationSlotLimit() == 6, "level 80 unlocks formation slot 6");
    role.level = 240;
    expect(role.FormationSlotLimit() == 7, "level 240 unlocks formation slot 7");
    role.level = 301;
    expect(role.FormationSlotLimit() == 8, "level 301 unlocks formation slot 8");
    pkq::Ger first;
    first.id = 11;
    pkq::Ger second;
    second.id = 22;
    role.gers = {first, second};
    role.SetFormationSlot(1, 11);
    role.SetFormationSlot(2, 22);
    expect(role.FormationGerAt(1) == 11 && role.FormationGerAt(2) == 22,
           "formation slots keep the assigned spirit ids");
    role.SetFormationSlot(4, 11);
    expect(role.FormationGerAt(1) == 0 && role.FormationGerAt(4) == 11,
           "standup moves a spirit out of its previous slot");
    role.SetFormationSlot(5, 999);
    role.NormalizeFormation();
    expect(role.FormationGerAt(5) == 0 && role.FormationGerAt(4) == 11,
           "NormalizeFormation prunes spirits the role does not own");
  }

  {
    pkq::BattleTeam player;
    player.camp = 0;
    for (int i = 0; i < 6; ++i) {
      pkq::BattleActor actor;
      actor.type_id = static_cast<uint32_t>(2000 + i);
      actor.max_hp = 100;
      actor.hp = 100;
      actor.attack = 500;
      actor.speed = 1000 + i;
      expect(player.Add(actor), "player team accepts six members");
    }
    expect(!player.Add(pkq::BattleActor{}), "team rejects a seventh member");
    expect(player.FindBySlot(3) != nullptr && player.FindBySlot(3)->type_id == 2002,
           "FindBySlot finds the third player");
    pkq::BattleTeam enemy;
    enemy.camp = 1;
    for (int i = 0; i < 6; ++i) {
      pkq::BattleActor actor;
      actor.type_id = static_cast<uint32_t>(3000 + i);
      actor.max_hp = 80;
      actor.hp = 80;
      actor.attack = 5;
      actor.speed = 1;
      expect(enemy.Add(actor), "enemy team accepts six members");
    }
    expect(enemy.FindBySlot(-6) != nullptr, "FindBySlot finds the enemy slot");
    const pkq::BattleResult first = pkq::ResolveTeamBattle(player, enemy, 424242, 120, 240);
    const pkq::BattleResult second = pkq::ResolveTeamBattle(player, enemy, 424242, 120, 240);
    expect(first.win && first.exp == 120 && first.gold == 240, "team battle wins and pays");
    expect(first.log.size() == second.log.size(), "team battle replay is deterministic");
    bool logs_equal = first.log.size() == second.log.size();
    for (size_t i = 0; logs_equal && i < first.log.size(); ++i) {
      logs_equal = first.log[i].round == second.log[i].round &&
                   first.log[i].actor == second.log[i].actor &&
                   first.log[i].damage == second.log[i].damage &&
                   first.log[i].hp_left == second.log[i].hp_left &&
                   first.log[i].actor_slot == second.log[i].actor_slot;
    }
    expect(logs_equal, "team battle logs match for the same seed");
    bool attacker_slots[6] = {false, false, false, false, false, false};
    for (const pkq::BattleLogEntry& entry : first.log) {
      if (entry.actor == 0 && entry.actor_slot >= 1 && entry.actor_slot <= 6) {
        attacker_slots[entry.actor_slot - 1] = true;
      }
    }
    int acted_slots = 0;
    for (bool acted : attacker_slots) acted_slots += acted ? 1 : 0;
    expect(acted_slots == 6, "all six player slots act in a 6v6 battle");
    expect(first.player_hp_left == first.player_max_hp && first.player_max_hp == 600,
           "winning team keeps its aggregate HP");

    pkq::BattleActor buffed;
    buffed.max_hp = 1000;
    buffed.hp = 1000;
    buffed.attack = 100;
    buffed.speed = 100;
    pkq::BattleBuff buff;
    buff.attack_percent = 50;
    buff.stacks = 2;
    buff.speed_percent = -20;
    buffed.buffs.push_back(buff);
    const pkq::BattleStats stats = pkq::StatsResolver().Resolve(buffed);
    expect(stats.attack == 200, "stacked attack buff scales by percent");
    expect(stats.speed == 60, "negative speed buff scales by percent");
    expect(pkq::StatsResolver::ScaleByPercent(100, -100) == 0,
           "percent scaling clamps at zero");

    const pkq::TeamReplayFrame replay =
        pkq::BuildTeamReplay(player, enemy, first);
    expect(replay.fighters.size() == 12 && replay.win,
           "team replay carries all 12 fighters and win flag");
    bool replay_actions_ok = !replay.actions.empty();
    for (const pkq::FightActionWire& action : replay.actions) {
      if (action.action_id == 21) {
        replay_actions_ok &= action.target >= 1 && action.target <= 6;
      } else if (action.action_id == 51) {
        replay_actions_ok &= action.target <= -1 && action.target >= -6 &&
                             action.has_flags && action.hp_delta < 0;
      } else if (action.action_id == 10) {
        replay_actions_ok &= action.target == 0 && !action.has_flags;
      } else {
        replay_actions_ok = false;
      }
    }
    expect(replay_actions_ok,
           "team replay attack/hurt actions address the correct signed slots");
    pkq::SerBuffer replay_buffer;
    pkq::WriteTeamReplay(&replay_buffer, replay);
    pkq::SerBuffer replay_reader;
    replay_reader.raw() = replay_buffer.raw();
    uint16_t replay_fighter_count = 0;
    expect(replay_reader.ReadU16(&replay_fighter_count) &&
               replay_fighter_count == 12,
           "written team replay starts with 12 fighters");
    expect(replay_reader.Skip(12 * 62), "written team replay has 12 p_fighter records");
    uint32_t replay_action_count = 0;
    expect(replay_reader.ReadU32(&replay_action_count) &&
               replay_action_count == replay.actions.size(),
           "written team replay action count matches");
    // structDatas prepends each wire action, so the client plays the stream
    // backwards; WriteTeamReplay must reverse the logical log to compensate.
    pkq::SerBuffer ordered_buffer;
    pkq::FightFrameEncoder::WriteFightRequest(
        &ordered_buffer, replay.fighters,
        std::vector<pkq::FightActionWire>(replay.actions.rbegin(),
                                          replay.actions.rend()),
        replay.win);
    expect(replay_buffer.raw() == ordered_buffer.raw(),
           "written team replay reverses wire actions for client playback");
  }

  // M46b-2: team battle consumes active skills from BattleActor::skill_ids.
  {
    const pkq::SkillCatalog skill_catalog;
    auto make_actor = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                         int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.type_id = 2010;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = make_actor(10000, 1000, 1000, 1, 0);
      hero.skill_ids = {12011, 12012};
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(make_actor(16000, 5, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 101, 0, 0, &skill_catalog);
      expect(result.win, "skill-driven team battle finishes with a win");
      expect(!result.log.empty() && result.log[0].skill_id == 12011,
             "team battle uses slot 0 normal skill first");
      bool saw_ultimate = false;
      for (const pkq::BattleLogEntry& entry : result.log) {
        saw_ultimate |= entry.skill_id == 12012;
      }
      expect(saw_ultimate, "team battle spends anger to use slot 1 ultimate");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = make_actor(10000, 1000, 1000, 1, 0);
      hero.skill_ids = {12011, 12012, 0, 0, 0, 0, 1003};
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(make_actor(5000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 102, 0, 0, &skill_catalog);
      expect(result.win && !result.log.empty() && result.log[0].skill_id == 12012,
             "1003 initial +100 energy makes the ultimate available in round 1");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      player.Add(make_actor(10000, 10, 1000, 1, 0));
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor target = make_actor(1000, 1, 1, -1, 1);
      pkq::BattleBuff dot;
      dot.buff_id = 43027;
      dot.is_debuff = true;
      dot.dot_percent_per_turn = 10;
      dot.turns_left = 2;
      target.buffs.push_back(dot);
      enemy.Add(target);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 103, 0, 0, &skill_catalog);
      int dot_logs = 0;
      uint64_t dot_damage = 0;
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.skill_id == 43027) {
          ++dot_logs;
          dot_damage += entry.damage;
        }
      }
      expect(dot_logs == 2 && dot_damage == 200,
             "round-end DoT ticks twice for 10% max HP and expires");
    }
  }

  // M46b-2: reflect, revive and passive aura scheduling in team battles.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    {
      pkq::BattleTeam allies;
      allies.camp = 0;
      pkq::BattleTeam enemies;
      enemies.camp = 1;
      pkq::BattleActor caster = actor_of(10000, 100, 10, 1, 0);
      pkq::BattleActor victim = actor_of(10000, 1000, 1, -1, 1);
      allies.Add(caster);
      enemies.Add(victim);
      std::mt19937_64 rng(11);
      const pkq::SkillCastResult buff_cast =
          pkq::CastSkill(*skill_catalog.Find(27233), allies.members[0], allies,
                         enemies, rng, 1);
      expect(buff_cast.cast && allies.members[0].buffs.size() == 1 &&
                 allies.members[0].buffs[0].reflect_percent == 30000,
             "27233 installs a 300% reflect buff");
      const pkq::SkillCastResult hit_cast =
          pkq::CastSkill(*skill_catalog.Find(12011), enemies.members[0], enemies,
                         allies, rng, 1);
      expect(hit_cast.cast && allies.members[0].hp == 9000 &&
                 enemies.members[0].hp == 7000 &&
                 hit_cast.log.size() == 2 &&
                 hit_cast.log.back().skill_id == 27233,
             "reflect returns 3x a normal hit to the attacker");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(10000, 1000, 1000, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 1007;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(5000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 104, 0, 0, &skill_catalog);
      int normal_hits = 0;
      int full_hits = 0;
      bool all_buffed = true;
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.skill_id == 12011) {
          ++normal_hits;
          if (entry.damage == 1100) ++full_hits;
          all_buffed &= entry.damage == 1100 || entry.lethal;
        }
      }
      expect(result.win && normal_hits == 5 && full_hits == 4 && all_buffed,
             "passive 1007 aura stays active and raises all normal hits by 10%");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(100, 1, 1, 1, 0);
      hero.skill_slots[6] = 1025;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000, 1000, 1000, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 105, 0, 0, &skill_catalog);
      bool revived = false;
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.skill_id == 1025 && entry.heal == 100) revived = true;
      }
      expect(revived && result.rounds == 2 && !result.win,
             "passive 1025 revives once at full HP and logs the revive");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 10, 1000, 1, 0);
      hero.skill_slots[6] = 27233;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(100, 1000, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 106, 0, 0, &skill_catalog);
      bool reflected = false;
      for (const pkq::BattleLogEntry& entry : result.log) {
        if (entry.skill_id == 27233 && entry.actor == 0 &&
            entry.target_slot == -1 && entry.damage > 0) {
          reflected = true;
        }
      }
      expect(result.win && reflected,
             "passive 27233 reflects basic-attack damage in team battle");
    }
  }

  // M46b-2: event-scheduled passive triggers and two-sided dispel.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(10000, 1000, 1000, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 43017;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(5000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 201, 0, 0, &skill_catalog);
      expect(result.win && result.log.size() >= 2 &&
                 result.log[0].skill_id == 12011 &&
                 result.log[0].damage == 1000 &&
                 result.log[1].skill_id == 43017 &&
                 result.log[1].damage > 0,
             "43017 triggers a guaranteed extra normal attack after a normal skill");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(10000, 100, 1000, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 12012;
      hero.skill_slots[6] = 17243;
      hero.skill_slots[7] = 17328;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(50000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 202, 0, 0, &skill_catalog);
      bool ult_logged = false;
      bool chase_logged = false;
      bool round1_enemy_acted = false;
      bool round2_enemy_acted = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.skill_id == 12012) ult_logged = true;
        if (e.round == 1 && e.skill_id == 17328) chase_logged = true;
        if (e.round == 1 && e.actor == 1) round1_enemy_acted = true;
        if (e.round == 2 && e.actor == 1) round2_enemy_acted = true;
      }
      expect(ult_logged && chase_logged && !round1_enemy_acted &&
                 round2_enemy_acted,
             "17243 before-ultimate stun skips round 1 and 17328 follows the ultimate");
    }

    {
      pkq::BattleTeam allies;
      allies.camp = 0;
      pkq::BattleActor caster = actor_of(1000, 100, 10, 1, 0);
      pkq::BattleActor friend_actor = actor_of(1000, 100, 10, 2, 0);
      pkq::BattleBuff ally_buff;
      ally_buff.buff_id = 1007;
      ally_buff.is_debuff = false;
      pkq::BattleBuff ally_debuff;
      ally_debuff.buff_id = 43027;
      ally_debuff.is_debuff = true;
      friend_actor.buffs.push_back(ally_buff);
      friend_actor.buffs.push_back(ally_debuff);
      allies.Add(caster);
      allies.Add(friend_actor);
      pkq::BattleTeam enemies;
      enemies.camp = 1;
      pkq::BattleActor enemy_actor = actor_of(1000, 100, 10, -1, 1);
      pkq::BattleBuff enemy_buff;
      enemy_buff.buff_id = 1007;
      enemy_buff.is_debuff = false;
      pkq::BattleBuff enemy_debuff;
      enemy_debuff.buff_id = 43003;
      enemy_debuff.is_debuff = true;
      enemy_actor.buffs.push_back(enemy_buff);
      enemy_actor.buffs.push_back(enemy_debuff);
      enemies.Add(enemy_actor);
      std::mt19937_64 rng(203);
      const pkq::SkillCastResult cast =
          pkq::CastSkill(*skill_catalog.Find(17284), allies.members[0], allies,
                         enemies, rng, 1);
      const auto& ally_buffs = allies.members[1].buffs;
      const auto& enemy_buffs = enemies.members[0].buffs;
      expect(cast.cast && ally_buffs.size() == 1 && !ally_buffs[0].is_debuff &&
                 enemy_buffs.size() == 1 && enemy_buffs[0].is_debuff,
             "17284 removes enemy buffs and ally debuffs in one cast");
    }
  }

  // M46b-2: conditional low-HP damage and passive ultimate coefficient.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    auto run_ult = [&](bool with_12013) -> uint32_t {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(10000, 1000, 1000, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 12012;
      if (with_12013) hero.skill_slots[6] = 12013;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(10000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 301, 0, 0, &skill_catalog);
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.skill_id == 12012) return e.damage;
      }
      return 0;
    };
    expect(run_ult(false) == 1700 && run_ult(true) == 3604,
           "passive 12013 scales the ultimate damage to 212%");

    auto run_low_hp = [&](uint32_t enemy_hp) -> uint32_t {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(10000, 1000, 1000, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 12011;
      hero.skill_slots[6] = 17263;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor foe = actor_of(100000, 1, 1, -1, 1);
      foe.hp = enemy_hp;
      enemy.Add(foe);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 302, 0, 0, &skill_catalog);
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.skill_id == 12011) return e.damage;
      }
      return 0;
    };
    expect(run_low_hp(19000) == 3000 && run_low_hp(21000) == 1000,
           "17263 triples ultimate damage only below the 20% HP threshold");
  }

  // M46b-2: on-enter attack/HP/outgoing-damage/mitigation auras.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 1000, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 1028;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(5000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 401, 0, 0, &skill_catalog);
      expect(result.player_max_hp == 1500 && !result.log.empty() &&
                 result.log[0].skill_id == 12011 && result.log[0].damage == 1500,
             "1028 adds 50% attack and 50% max HP to all allies");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 1000, 1, 0);
      hero.skill_slots[6] = 1040;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 402, 0, 0, &skill_catalog);
      expect(result.win && result.player_max_hp == 1800 &&
                 result.player_hp_left == 1800,
             "1040 raises max HP and current HP by 80% at battle start");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(10000, 1000, 1000, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 8004;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(5000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 403, 0, 0, &skill_catalog);
      expect(!result.log.empty() && result.log[0].skill_id == 12011 &&
                 result.log[0].damage == 1150,
             "8004 increases outgoing skill damage by 15%");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(10000, 1, 1, 1, 0);
      hero.skill_slots[6] = 8006;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor foe = actor_of(10000, 1000, 1000, -1, 1);
      foe.skill_slots[0] = 12011;
      enemy.Add(foe);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 404, 0, 0, &skill_catalog);
      bool mitigated = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 1 && e.skill_id == 12011) {
          mitigated = e.damage == 850;
          break;
        }
      }
      expect(mitigated, "8006 reduces incoming skill damage by 15%");
    }
  }

  // M46b-2: flat on-enter auras (Chinese 万 units).
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 1000, 1, 0);
      hero.skill_slots[6] = 5000;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 501, 0, 0, &skill_catalog);
      expect(result.win && result.player_max_hp == 20001000 &&
                 result.player_hp_left == 20001000,
             "5000 adds a flat 20,000,000 max HP to the whole team");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(10000, 1000, 1000, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 5001;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(20000000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 502, 0, 0, &skill_catalog);
      expect(!result.log.empty() && result.log[0].skill_id == 12011 &&
                 result.log[0].damage == 8001000,
             "5001 adds a flat 8,000,000 attack to the whole team");
    }
  }

  // M46b-2: passive energy deltas and before/after-ultimate stat effects.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(100000, 1000, 1000, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 12012;
      hero.skill_slots[6] = 17185;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(100000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 601, 0, 0, &skill_catalog);
      bool marked = !result.log.empty() && result.log[0].skill_id == 12012 &&
                    result.log[0].damage == 5100;
      bool no_lingering_dot = true;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.skill_id == 17185 && e.damage != 0) no_lingering_dot = false;
      }
      expect(marked && no_lingering_dot,
             "17185 marks one target before the ultimate for +200% damage");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(100000, 1000, 1000, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 12012;
      hero.skill_slots[6] = 15144;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(100000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 602, 0, 0, &skill_catalog);
      bool round1_ult = false;
      bool round2_buffed = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.skill_id == 12012 && e.damage == 1700) {
          round1_ult = true;
        }
        if (e.round == 2 && e.skill_id == 12011 && e.damage == 1200) {
          round2_buffed = true;
        }
      }
      expect(round1_ult && round2_buffed,
             "15144 adds +20% damage for the round after an ultimate");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(100000, 1000, 1000, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12021;
      hero.skill_slots[1] = 12022;
      hero.skill_slots[6] = 15104;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(100000, 1000, 2000, -1, 1);
      rival.skill_slots[0] = 12021;
      rival.skill_slots[1] = 12022;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 603, 0, 0, &skill_catalog);
      bool mitigated_round2 = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 2 && e.actor == 1 && e.skill_id == 12021 &&
            e.damage == 800) {
          mitigated_round2 = true;
        }
      }
      expect(mitigated_round2,
             "15104 reduces incoming damage by 20% during the next round");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(100000, 100, 1000, 1, 0);
      hero.anger = 20;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 12012;
      hero.skill_slots[6] = 17214;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(100000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 604, 0, 0, &skill_catalog);
      uint8_t first_ult_round = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.skill_id == 12012 && first_ult_round == 0) {
          first_ult_round = e.round;
        }
      }
      expect(first_ult_round == 3,
             "17214 does not grant initial anger and restores 25 after ultimate");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000000, 1000, 1000, 1, 0);
      hero.skill_slots[0] = 12021;
      hero.skill_slots[6] = 37156;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 605, 0, 0, &skill_catalog);
      std::vector<uint32_t> damages;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 0 && e.skill_id == 12021) damages.push_back(e.damage);
      }
      expect(damages.size() >= 5 && damages[0] == 1000 && damages[1] == 1300 &&
                 damages[2] == 1600 && damages[3] == 1900 &&
                 damages[4] == 2200,
             "37156 adds +30% damage after each normal/ultimate up to 4 stacks");
    }

    {
      bool drained = false;
      for (uint64_t seed = 700; seed <= 740 && !drained; ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(100000, 1000, 2000, 1, 0);
        hero.anger = 100;
        hero.skill_slots[0] = 12021;
        hero.skill_slots[1] = 12022;
        hero.skill_slots[6] = 15024;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        pkq::BattleActor rival = actor_of(100000, 1000, 1000, -1, 1);
        rival.anger = 100;
        rival.skill_slots[0] = 12021;
        rival.skill_slots[1] = 12022;
        enemy.Add(rival);
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.round == 1 && e.actor == 1 && e.skill_id == 12021) {
            drained = true;
            break;
          }
        }
      }
      expect(drained,
             "15024 drains 50 enemy energy after an ultimate so the rival skips its own ultimate");
    }
  }

  // M46b-2: startup sanitization, self mitigation and enemy field auras.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(100000, 1, 1, 1, 0);
      hero.skill_slots[6] = 37233;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(100000, 1000, 2000, -1, 1);
      rival.skill_slots[0] = 12021;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 801, 0, 0, &skill_catalog);
      bool mitigated = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 1 && e.skill_id == 12021) {
          mitigated = e.damage == 900;
          break;
        }
      }
      expect(mitigated, "37233 installs a permanent 10% self mitigation buff");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(100000, 1, 1, 1, 0);
      hero.skill_slots[6] = 37113;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(100000, 1000, 2000, -1, 1);
      rival.skill_slots[0] = 12021;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 802, 0, 0, &skill_catalog);
      bool weakened = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 1 && e.skill_id == 12021) {
          weakened = e.damage == 900;
          break;
        }
      }
      expect(weakened, "37113 field aura lowers enemy outgoing damage by 10%");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(10000, 1, 1, 1, 0);
      hero.skill_slots[6] = 37081;
      pkq::BattleBuff dot;
      dot.buff_id = 43027;
      dot.is_debuff = true;
      dot.dot_percent_per_turn = 10;
      dot.turns_left = 3;
      hero.buffs.push_back(dot);
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(100000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 804, 0, 0, &skill_catalog);
      bool dot_ticked = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.skill_id == 43027) dot_ticked = true;
      }
      expect(!dot_ticked,
             "37081 cleanses ally debuffs at round start before DoT ticks");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(100000, 1, 1, 1, 0);
      hero.skill_slots[6] = 47078;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(100000, 1000, 2000, -1, 1);
      rival.skill_slots[0] = 12021;
      pkq::BattleBuff enemy_buff;
      enemy_buff.buff_id = 1007;
      enemy_buff.is_debuff = false;
      enemy_buff.attack_percent = 100;
      rival.buffs.push_back(enemy_buff);
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 805, 0, 0, &skill_catalog);
      bool dispelled = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 1 && e.skill_id == 12021) {
          dispelled = e.damage == 1000;
          break;
        }
      }
      expect(dispelled,
             "47078 dispels enemy buffs at round start so the attack is not doubled");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 1000, 1, 0);
      hero.skill_slots[0] = 12021;
      hero.skill_slots[6] = 38093;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 803, 0, 0, &skill_catalog);
      expect(result.win && !result.log.empty() &&
                 result.log[0].skill_id == 12021,
             "38093 startup only installs its aura and never deals silent damage");
    }
  }

  // M46b-2: before-action attack doubling and on-attacked counters.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(100000, 1000, 1000, 1, 0);
      hero.skill_slots[0] = 12021;
      hero.skill_slots[6] = 38033;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(100000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 901, 0, 0, &skill_catalog);
      expect(!result.log.empty() && result.log[0].skill_id == 12021 &&
                 result.log[0].damage == 2000,
             "38033 doubles attack before every action");
    }

    {
      bool saw_normal = false;
      bool saw_doubled = false;
      for (uint64_t seed = 1; seed <= 100 && !(saw_normal && saw_doubled);
           ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(100000, 1000, 1000, 1, 0);
        hero.skill_slots[0] = 12021;
        hero.skill_slots[6] = 37293;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        enemy.Add(actor_of(100000, 1, 1, -1, 1));
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        if (result.log.empty() || result.log[0].skill_id != 12021) continue;
        if (result.log[0].damage == 1000) saw_normal = true;
        if (result.log[0].damage == 2000) saw_doubled = true;
      }
      expect(saw_normal && saw_doubled,
             "37293 doubles attack with a 20% roll before each action");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(100000, 1000, 1000, 1, 0);
      hero.skill_slots[0] = 12021;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(100000, 1000, 1, -1, 1);
      rival.skill_slots[6] = 47237;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 902, 0, 0, &skill_catalog);
      int counters = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 1 && e.skill_id == 47237 &&
            e.damage > 0 && e.target_slot == 1) {
          ++counters;
        }
      }
      expect(counters == 1,
             "47237 counterattacks once after being hit by an enemy action");
    }
  }

  // M46b-2: damage negation passives.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    {
      bool saw_negated = false;
      bool saw_hit = false;
      for (uint64_t seed = 1; seed <= 100 && !(saw_negated && saw_hit); ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(100000, 1, 1, 1, 0);
        hero.skill_slots[6] = 37195;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        pkq::BattleActor rival = actor_of(100000, 1000, 2000, -1, 1);
        rival.skill_slots[0] = 12021;
        enemy.Add(rival);
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        bool hit = false;
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.round == 1 && e.actor == 1 && e.skill_id == 12021 &&
              e.damage > 0) {
            hit = true;
            break;
          }
        }
        if (hit) {
          saw_hit = true;
        } else {
          saw_negated = true;
        }
      }
      expect(saw_negated && saw_hit,
             "37195 negates incoming damage with a 10% roll and lets other hits through");
    }
  }

  // M46b-2: multi-charge rechargeable jade shields.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(10000, 1, 1, 1, 0);
      hero.skill_slots[6] = 37053;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(1000000, 1000, 2000, -1, 1);
      rival.skill_slots[0] = 12021;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 1001, 0, 0, &skill_catalog);
      std::vector<uint32_t> damages;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 1 && e.skill_id == 12021) damages.push_back(e.damage);
      }
      expect(damages.size() >= 9 && damages[0] == 600 &&
                 damages[6] == 600 && damages[7] == 1000 &&
                 damages[8] == 600,
             "37053 blocks 40% with 7 charges, recharges after 2 rounds and blocks again");
    }
  }

  // M46b-2: negate reactions can also interrupt the attacker.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    {
      bool saw_interrupted = false;
      for (uint64_t seed = 1; seed <= 100 && !saw_interrupted; ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(100000, 1, 1, 1, 0);
        hero.skill_slots[6] = 43021;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        pkq::BattleActor rival = actor_of(100000, 1000, 2000, -1, 1);
        rival.skill_slots[0] = 12021;
        enemy.Add(rival);
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        bool round1_hit = false;
        bool round2_hit = false;
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.actor != 1 || e.skill_id != 12021) continue;
          if (e.round == 1) round1_hit = true;
          if (e.round == 2) round2_hit = true;
        }
        if (!round1_hit && !round2_hit) saw_interrupted = true;
      }
      expect(saw_interrupted,
             "43021 negates an attack and stuns the attacker for the next round");
    }
  }

  // M46b-2: invulnerability windows on entry and after ultimate.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(100000, 1000, 1000, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12021;
      hero.skill_slots[1] = 12022;
      hero.skill_slots[6] = 17213;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(100000, 1000, 2000, -1, 1);
      rival.skill_slots[0] = 12021;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 1101, 0, 0, &skill_catalog);
      bool round2_hit = false;
      bool round3_hit = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor != 1 || e.skill_id != 12021) continue;
        if (e.round == 2 && e.damage > 0) round2_hit = true;
        if (e.round == 3 && e.damage == 1000) round3_hit = true;
      }
      expect(!round2_hit && round3_hit,
             "17213 makes the caster invulnerable for one round after the ultimate");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(100000, 1, 1, 1, 0);
      hero.skill_slots[6] = 38033;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(100000, 1000, 2000, -1, 1);
      rival.skill_slots[0] = 12021;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 1102, 0, 0, &skill_catalog);
      bool round1_damage = false;
      bool round2_damage = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor != 1 || e.skill_id != 12021) continue;
        if (e.round == 1 && e.damage > 0) round1_damage = true;
        if (e.round == 2 && e.damage == 1000) round2_damage = true;
      }
      expect(!round1_damage && round2_damage,
             "38033 ignores damage during round 1 then takes normal damage in round 2");
    }
  }

  // M46b-2: timed team mitigation aura (38093).
  {
    const pkq::SkillCatalog skill_catalog;
    pkq::BattleTeam player;
    player.camp = 0;
    pkq::BattleActor hero;
    hero.max_hp = 100000;
    hero.hp = 100000;
    hero.attack = 1;
    hero.speed = 1;
    hero.slot = 1;
    hero.skill_slots[6] = 38093;
    player.Add(hero);
    pkq::BattleTeam enemy;
    enemy.camp = 1;
    pkq::BattleActor rival;
    rival.max_hp = 1000000;
    rival.hp = 1000000;
    rival.attack = 1000;
    rival.speed = 2000;
    rival.slot = -1;
    rival.skill_slots[0] = 12021;
    enemy.Add(rival);
    const pkq::BattleResult result =
        pkq::ResolveTeamBattle(player, enemy, 1201, 0, 0, &skill_catalog);
    std::vector<uint32_t> damages;
    for (const pkq::BattleLogEntry& e : result.log) {
      if (e.actor == 1 && e.skill_id == 12021) damages.push_back(e.damage);
    }
    expect(damages.size() >= 4 && damages[0] == 800 && damages[1] == 800 &&
               damages[2] == 800 && damages[3] == 1000,
           "38093 applies 20% team mitigation for 3 rounds then expires");
  }

  // M46b-2: revive refreshes on-enter invulnerability (37302).
  {
    const pkq::SkillCatalog skill_catalog;
    pkq::BattleTeam player;
    player.camp = 0;
    pkq::BattleActor hero;
    hero.max_hp = 1000;
    hero.hp = 1000;
    hero.attack = 1;
    hero.speed = 1;
    hero.slot = 1;
    hero.skill_slots[6] = 37302;
    player.Add(hero);
    pkq::BattleTeam enemy;
    enemy.camp = 1;
    pkq::BattleActor rival;
    rival.max_hp = 1000000;
    rival.hp = 1000000;
    rival.attack = 1000;
    rival.speed = 2000;
    rival.slot = -1;
    rival.skill_slots[0] = 12021;
    enemy.Add(rival);
    const pkq::BattleResult result =
        pkq::ResolveTeamBattle(player, enemy, 1301, 0, 0, &skill_catalog);
    bool revived = false;
    bool round3_hit = false;
    bool round4_hit = false;
    for (const pkq::BattleLogEntry& e : result.log) {
      if (e.revived && e.heal == 1000) revived = true;
      if (e.actor == 1 && e.skill_id == 12021) {
        if (e.round == 3 && e.damage > 0) round3_hit = true;
        if (e.round == 4 && e.damage == 1000) round4_hit = true;
      }
    }
    expect(revived && !round3_hit && round4_hit,
           "37302 revives once and refreshes its one-round invulnerability");
  }

  // M46b-2: on-death heal-over-time (43030) on surviving allies.
  {
    const pkq::SkillCatalog skill_catalog;
    pkq::BattleTeam player;
    player.camp = 0;
    pkq::BattleActor carrier;
    carrier.max_hp = 100;
    carrier.hp = 100;
    carrier.attack = 1;
    carrier.speed = 1;
    carrier.slot = 1;
    carrier.skill_slots[6] = 43030;
    player.Add(carrier);
    pkq::BattleActor ally;
    ally.max_hp = 10000;
    ally.hp = 10000;
    ally.attack = 1;
    ally.speed = 2;
    ally.slot = 2;
    player.Add(ally);
    pkq::BattleTeam enemy;
    enemy.camp = 1;
    pkq::BattleActor rival;
    rival.max_hp = 1000000;
    rival.hp = 1000000;
    rival.attack = 1000;
    rival.speed = 2000;
    rival.slot = -1;
    rival.skill_slots[0] = 15041;
    enemy.Add(rival);
    const pkq::BattleResult result =
        pkq::ResolveTeamBattle(player, enemy, 1401, 0, 0, &skill_catalog);
    int hot_ticks = 0;
    uint64_t hot_heal = 0;
    for (const pkq::BattleLogEntry& e : result.log) {
      if (e.skill_id == 43030 && e.heal > 0) {
        ++hot_ticks;
        hot_heal += e.heal;
      }
    }
    expect(hot_ticks == 3 && hot_heal == 2100,
           "43030 applies a 10% HoT for 3 rounds to surviving allies on death");
  }

  // M46b-2: heal reduction and post-ultimate heal procs.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    {
      pkq::BattleTeam allies;
      allies.camp = 0;
      pkq::BattleTeam enemies;
      enemies.camp = 1;
      pkq::BattleActor caster = actor_of(10000, 1000, 10, 1, 0);
      pkq::BattleActor victim = actor_of(10000, 10, 1, -1, 1);
      allies.Add(caster);
      enemies.Add(victim);
      std::mt19937_64 rng(1501);
      const pkq::SkillCastResult cast =
          pkq::CastSkill(*skill_catalog.Find(17224), allies.members[0], allies,
                         enemies, rng, 1);
      const bool reduced = !enemies.members[0].buffs.empty() &&
                           enemies.members[0].buffs[0].heal_taken_percent == -50 &&
                           enemies.members[0].buffs[0].turns_left == 2;
      expect(cast.cast && enemies.members[0].hp == 9500 && reduced,
             "17224 deals 500 damage and applies -50% healing taken for 2 rounds");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1, 1000, 1, 0);
      hero.hp = 500;
      pkq::BattleBuff hot;
      hot.buff_id = 43030;
      hot.heal_percent_per_turn = 10;
      hot.turns_left = 1;
      hero.buffs.push_back(hot);
      pkq::BattleBuff reduce;
      reduce.buff_id = 17224;
      reduce.is_debuff = true;
      reduce.heal_taken_percent = -50;
      reduce.turns_left = 2;
      hero.buffs.push_back(reduce);
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(100000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 1502, 0, 0, &skill_catalog);
      uint64_t hot_heal = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.skill_id == 43030 && e.heal > 0) hot_heal += e.heal;
      }
      expect(hot_heal == 50,
             "heal reduction halves HoT ticks from 100 to 50");
    }

    {
      bool proc_found = false;
      for (uint64_t seed = 1; seed <= 500 && !proc_found; ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(1000, 100, 1000, 1, 0);
        hero.hp = 500;
        hero.skill_slots[0] = 12021;
        hero.skill_slots[1] = 12022;
        hero.skill_slots[6] = 2003;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        enemy.Add(actor_of(1000000, 1, 1, -1, 1));
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.skill_id == 2003 && e.heal == 100) {
            proc_found = true;
            break;
          }
        }
      }
      expect(proc_found,
             "2003 procs a 10% max HP heal after an ultimate and grants +100 initial energy");
    }

    // 2001 冰冻 / 2004 麻痹: initial +100 energy and a 2% post-ultimate stun
    // that skips the victim's first action.
    for (uint16_t passive_id : {static_cast<uint16_t>(2001),
                                static_cast<uint16_t>(2004)}) {
      bool stunned_seed = false;
      bool acted_seed = false;
      bool ult_first = true;
      for (uint64_t seed = 1; seed <= 1000; ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(1000000, 1000, 1000, 1, 0);
        hero.skill_slots[0] = 12021;
        hero.skill_slots[1] = 12022;
        hero.skill_slots[6] = passive_id;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        bool first_ult = false;
        bool enemy_round1 = false;
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.round == 1 && e.actor == 0 && e.skill_id == 12022 &&
              e.damage > 0) {
            first_ult = true;
          }
          if (e.round == 1 && e.actor == 1 && e.action_id == 21) {
            enemy_round1 = true;
          }
        }
        if (!first_ult) ult_first = false;
        if (first_ult && !enemy_round1) stunned_seed = true;
        if (first_ult && enemy_round1) acted_seed = true;
        if (stunned_seed && acted_seed) break;
      }
      expect(ult_first && stunned_seed && acted_seed,
             passive_id == 2001
                 ? "2001 grants +100 energy and 2% post-ultimate freeze stun"
                 : "2004 grants +100 energy and 2% post-ultimate paralysis stun");
    }

    // 2002 爆炸: 2% chance to deal 50% of the ultimate damage as extra burst.
    {
      bool burst_ok = false;
      bool no_burst = false;
      for (uint64_t seed = 1; seed <= 1000; ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(1000000, 1000, 1000, 1, 0);
        hero.skill_slots[0] = 12021;
        hero.skill_slots[1] = 12022;
        hero.skill_slots[6] = 2002;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        uint64_t ult_damage = 0;
        uint64_t burst_damage = 0;
        int bursts = 0;
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.round != 1 || e.actor != 0 || e.damage == 0) continue;
          if (e.skill_id == 12022) ult_damage += e.damage;
          if (e.skill_id == 2002) {
            ++bursts;
            burst_damage += e.damage;
          }
        }
        if (bursts > 0) {
          const uint64_t expected =
              std::max<uint64_t>(1, ult_damage * 5000 / 10000);
          if (bursts == 1 && burst_damage == expected) burst_ok = true;
        } else {
          no_burst = true;
        }
        if (burst_ok && no_burst) break;
      }
      expect(burst_ok && no_burst,
             "2002 procs a one-time burst equal to 50% of ultimate damage");
    }

    // 2005 连击: 2% chance to make one extra basic attack after the ultimate.
    {
      bool combo_ok = false;
      bool no_combo = false;
      for (uint64_t seed = 1; seed <= 1000; ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(1000000, 1000, 1000, 1, 0);
        hero.skill_slots[0] = 12021;
        hero.skill_slots[1] = 12022;
        hero.skill_slots[6] = 2005;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        int extra_attacks = 0;
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.round == 1 && e.actor == 0 && e.skill_id == 2005 &&
              e.damage > 0) {
            ++extra_attacks;
          }
        }
        if (extra_attacks == 1) combo_ok = true;
        if (extra_attacks == 0) no_combo = true;
        if (combo_ok && no_combo) break;
      }
      expect(combo_ok && no_combo,
             "2005 procs one extra post-ultimate basic attack");
    }

    // 2006 流血: a critical ultimate applies 10% of its damage as a 2-round DoT.
    {
      auto run_bleed = [&](bool force_crit) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(1000000, 1000, 1000, 1, 0);
        hero.skill_slots[0] = 12021;
        hero.skill_slots[1] = 12022;
        hero.skill_slots[6] = 2006;
        if (force_crit) {
          pkq::BattleBuff crit;
          crit.buff_id = 99999;
          crit.is_permanent = true;
          crit.crit_flat = 10000;
          hero.buffs.push_back(crit);
        }
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, 4242, 0, 0, &skill_catalog);
        uint64_t ult_damage = 0;
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.round == 1 && e.actor == 0 && e.skill_id == 12022 &&
              e.damage > 0) {
            ult_damage += e.damage;
          }
        }
        int ticks = 0;
        bool amounts_ok = true;
        const uint64_t expected =
            std::max<uint64_t>(1, ult_damage * 1000 / 10000);
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.skill_id != 2006 || e.damage == 0) continue;
          if (e.round <= 2) {
            ++ticks;
            if (e.damage != expected) amounts_ok = false;
          }
        }
        return ticks == 2 && amounts_ok;
      };
      expect(run_bleed(true) && !run_bleed(false),
             "2006 crit ultimate applies 10% bleed for two rounds only on crit");
    }

    // 2007 回复: 2% chance to heal all living allies for 5% max HP.
    {
      bool team_heal_ok = false;
      bool no_proc = false;
      for (uint64_t seed = 1; seed <= 1000; ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(1000, 1000, 1000, 1, 0);
        hero.hp = 500;
        hero.skill_slots[0] = 12021;
        hero.skill_slots[1] = 12022;
        hero.skill_slots[6] = 2007;
        player.Add(hero);
        pkq::BattleActor ally = actor_of(1000, 1, 1, 2, 0);
        ally.hp = 500;
        player.Add(ally);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        bool hero_healed = false;
        bool ally_healed = false;
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.skill_id != 2007 || e.heal == 0) continue;
          if (e.target_slot == 1 && e.heal == 50) hero_healed = true;
          if (e.target_slot == 2 && e.heal == 50) ally_healed = true;
        }
        if (hero_healed && ally_healed) team_heal_ok = true;
        if (!hero_healed && !ally_healed) no_proc = true;
        if (team_heal_ok && no_proc) break;
      }
      expect(team_heal_ok && no_proc,
             "2007 procs a 5% max HP heal on all living allies");
    }

    // 2008 石化: 2% chance to take 10% less damage for 2 rounds.
    {
      bool dr_seen = false;
      bool expired_seen = false;
      for (uint64_t seed = 1; seed <= 2000; ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(40, 1, 1000, 1, 0);
        hero.skill_slots[0] = 12021;
        hero.skill_slots[1] = 12022;
        hero.skill_slots[6] = 2008;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        enemy.Add(actor_of(1000000000, 0, 1, -1, 1));
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        bool zero_hit = false;
        bool later_full_hit = false;
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.actor != 1 || e.action_id != 21) continue;
          if (e.damage == 0) zero_hit = true;
          if (zero_hit && e.damage == 1) later_full_hit = true;
        }
        if (zero_hit && later_full_hit) {
          dr_seen = true;
          expired_seen = true;
          break;
        }
      }
      expect(dr_seen && expired_seen,
             "2008 procs 10% damage reduction for two rounds then expires");
    }
  }

  // M46b-2: silence blocks skills while leaving basic attacks available.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    {
      pkq::BattleTeam allies;
      allies.camp = 0;
      pkq::BattleTeam enemies;
      enemies.camp = 1;
      pkq::BattleActor caster = actor_of(10000, 100, 10, 1, 0);
      pkq::BattleActor victim = actor_of(10000, 100, 1, -1, 1);
      allies.Add(caster);
      enemies.Add(victim);
      std::mt19937_64 rng(1601);
      const pkq::SkillCastResult cast =
          pkq::CastSkill(*skill_catalog.Find(37282), allies.members[0], allies,
                         enemies, rng, 1);
      expect(cast.cast && !enemies.members[0].buffs.empty() &&
                 enemies.members[0].buffs[0].is_silence &&
                 !enemies.members[0].buffs[0].is_stun,
             "37282 applies silence rather than a full stun");
    }

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(100000, 1000, 1000, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12021;
      hero.skill_slots[1] = 12022;
      pkq::BattleBuff silence;
      silence.buff_id = 37282;
      silence.is_debuff = true;
      silence.is_silence = true;
      silence.turns_left = 2;
      hero.buffs.push_back(silence);
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 1602, 0, 0, &skill_catalog);
      uint16_t round1 = 0xFFFF;
      uint16_t round2 = 0xFFFF;
      uint16_t round3 = 0xFFFF;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor != 0 || e.damage == 0) continue;
        if (e.round == 1) round1 = e.skill_id;
        if (e.round == 2) round2 = e.skill_id;
        if (e.round == 3) round3 = e.skill_id;
      }
      expect(round1 == 0 && round2 == 0 && round3 == 12022,
             "silence forces basic attacks for two rounds then the ultimate returns");
    }
  }

  // M46b-2e: trigger timing family on_damaged / on_crit / on_dodge / round_end.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    // 27235 reflect link: on_damaged while a reflect buff is active.
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor carrier = actor_of(10000, 10, 10, 1, 0);
      carrier.skill_slots[6] = 27233;
      carrier.skill_slots[7] = 27235;
      player.Add(carrier);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(100000, 1000, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 1701, 0, 0, &skill_catalog);
      uint32_t hit = 0;
      uint32_t linked = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round != 1) continue;
        if (e.actor == 1 && e.target_slot == 1 && e.damage > 0) hit = e.damage;
        if (e.actor == 0 && e.skill_id == 27235 && e.damage > 0) {
          linked = e.damage;
        }
      }
      expect(hit > 1 && linked == hit / 2,
             "27235 deals 50% linked damage to a random enemy on damage taken");
    }

    // 43029 dodge charge: successful 37195 negation doubles the next attack.
    {
      bool saw_dodge = false;
      bool saw_normal = false;
      bool ok = true;
      for (uint64_t seed = 1; seed <= 300; ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(1000000, 1000, 100, 1, 0);
        hero.skill_slots[0] = 12011;
        hero.skill_slots[6] = 37195;
        hero.skill_slots[7] = 43029;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        enemy.Add(actor_of(1000000, 1, 1, -1, 1));
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        bool enemy_round1_hit = false;
        uint32_t round1 = 0;
        uint32_t round2 = 0;
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.round == 1 && e.actor == 1 && e.damage > 0) {
            enemy_round1_hit = true;
          }
          if (e.actor == 0 && e.skill_id == 12011 && e.damage > 0) {
            if (e.round == 1) round1 = e.damage;
            if (e.round == 2) round2 = e.damage;
          }
        }
        if (round1 != 1000) ok = false;
        if (!enemy_round1_hit) {
          saw_dodge = true;
          if (round2 != 2000) ok = false;
        } else {
          saw_normal = true;
          if (round2 != 1000) ok = false;
        }
      }
      expect(saw_dodge && saw_normal && ok,
             "43029 doubles the next attack after a successful dodge");
    }

    // 17204 on_crit: 17173 grants 30% ultimate crit -> +100 anger and an extra
    // ultimate, capped at four triggers.
    {
      bool saw_crit = false;
      bool saw_no_crit = false;
      bool ok = true;
      for (uint64_t seed = 1; seed <= 200; ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(10000000, 1000, 100, 1, 0);
        hero.anger = 100;
        hero.skill_slots[0] = 12011;
        hero.skill_slots[1] = 12022;
        hero.skill_slots[6] = 17173;
        hero.skill_slots[7] = 17204;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        std::vector<const pkq::BattleLogEntry*> ults;
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.round == 1 && e.actor == 0 && e.skill_id == 12022 &&
              e.damage > 0) {
            ults.push_back(&e);
          }
        }
        if (ults.empty()) {
          ok = false;
          continue;
        }
        if (ults.front()->critical) {
          saw_crit = true;
          if (ults.size() < 2 || ults.size() > 5) ok = false;
        } else {
          saw_no_crit = true;
          if (ults.size() != 1) ok = false;
        }
      }
      expect(saw_crit && saw_no_crit && ok,
             "17204 adds 100 anger and an extra ultimate on ultimate crit");
    }

    // 37122 round_end: equalizes a random enemy's hp + anger total with the
    // global lowest total after DoT/HoT/shield/buff decrement.
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1, 100, 1, 0);
      hero.skill_slots[6] = 37122;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(5000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 1901, 0, 0, &skill_catalog);
      uint32_t equalize_damage = 0;
      uint32_t hp_left = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 0 && e.skill_id == 37122) {
          equalize_damage = e.damage;
          hp_left = e.hp_left;
        }
      }
      expect(equalize_damage == 3950 && hp_left == 1049,
             "37122 equalizes enemy hp+anger at round end");
    }
  }

  // M46c-1: stacking marks (38064), post-ultimate DoT (43027), and charge
  // release skills (37202/47199) with burn + anti-revive.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    // 43027: 30% chance after an ultimate; 10% max HP for 3 rounds.
    {
      bool saw_applied = false;
      bool saw_skipped = false;
      bool ok = true;
      for (uint64_t seed = 1; seed <= 60; ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(1000000, 1000, 1000, 1, 0);
        hero.anger = 100;
        hero.skill_slots[0] = 12021;
        hero.skill_slots[1] = 12022;
        hero.skill_slots[6] = 43027;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        uint32_t ticks = 0;
        uint64_t total = 0;
        bool per_tick_ok = true;
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.actor == 0 && e.skill_id == 43027 && e.action_id == 51 &&
              e.target_slot == -1 && e.damage > 0) {
            ++ticks;
            total += e.damage;
            if (e.damage > 100000000ULL) per_tick_ok = false;
            if (e.damage < 100000000ULL &&
                !(e.lethal && e.hp_left == 0)) {
              per_tick_ok = false;
            }
          }
        }
        if (ticks == 3 && total == 300000000ULL) {
          saw_applied = true;
        } else if (ticks == 0) {
          saw_skipped = true;
        } else if (ticks < 3 || !per_tick_ok) {
          ok = false;
        }
      }
      expect(ok && saw_applied && saw_skipped,
             "43027 procs after ultimate for 3 rounds of 10% max HP DoT");
    }

    // 38064: stacking mark (max 5), -5% speed per stack, 260% ATK pre-action
    // burn per stack, and 380% damage on already marked targets.
    {
      pkq::BattleActor dummy = actor_of(100000, 1000, 100, -1, 1);
      for (int i = 0; i < 7; ++i) {
        pkq::FindOrAddMarkBuff(dummy, 38064, -5, 260, 2, 5, 1, 1000);
      }
      const pkq::StatsResolver resolver;
      expect(dummy.buffs.size() == 1 && dummy.buffs[0].stacks == 5 &&
                 dummy.buffs[0].max_stacks == 5 &&
                 dummy.buffs[0].speed_percent == -5 &&
                 dummy.buffs[0].turns_left == 2 &&
                 resolver.Resolve(dummy).speed == 75,
             "38064 mark caps at 5 stacks and reduces speed by 5% per stack");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 38064;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2101, 0, 0, &skill_catalog);
      std::array<uint32_t, 6> hero_hits{};
      std::array<uint32_t, 6> mark_ticks{};
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round < 1 || e.round > 6) continue;
        if (e.actor != 0 || e.target_slot != -1) continue;
        if (e.skill_id == 12011 && e.damage > 0) {
          hero_hits[e.round - 1] += e.damage;
        }
        if (e.skill_id == 38064 && e.action_id == 51 && e.damage > 0) {
          mark_ticks[e.round - 1] += e.damage;
        }
      }
      expect(hero_hits[0] == 1000 && hero_hits[1] == 3800 &&
                 hero_hits[2] == 3800 &&
                 mark_ticks[0] == 2600 && mark_ticks[1] == 5200 &&
                 mark_ticks[2] == 7800 && mark_ticks[3] == 10400 &&
                 mark_ticks[4] == 13000 && mark_ticks[5] == 13000,
             "38064 marks stack before action and boost marked target damage to 380%");
    }
    {
      auto run_basic = [&](bool marked) -> uint32_t {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(100000, 1000000, 100, 1, 0);
        hero.skill_slots[6] = 38064;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        pkq::BattleActor victim = actor_of(10000000, 1, 1, -1, 1);
        if (marked) {
          pkq::BattleBuff mark;
          mark.buff_id = 38064;
          mark.is_debuff = true;
          mark.speed_percent = -5;
          mark.mark_attack_percent_per_stack = 260;
          mark.source_slot = 1;
          mark.source_attack = 1000000;
          mark.turns_left = 2;
          mark.max_stacks = 5;
          victim.buffs.push_back(mark);
        }
        enemy.Add(victim);
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, 2102, 0, 0, &skill_catalog);
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.round == 1 && e.actor == 0 && e.damage > 0) return e.damage;
        }
        return 0;
      };
      const uint32_t normal_damage = run_basic(false);
      const uint32_t marked_damage = run_basic(true);
      expect(normal_damage > 0 &&
                 marked_damage == normal_damage * 380 / 100,
             "38064 marked targets take 380% basic attack damage");
    }

    // 37202: one turn of charge, then 20 hits x 50% ATK ignoring mitigation,
    // permanent 25% energy-cap burn, and repeat charge on the next turn.
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 37202;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(1000000000, 1, 1, -1, 1);
      rival.energy_max = 80;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2103, 0, 0, &skill_catalog);
      std::array<uint32_t, 31> hit_counts{};
      uint32_t burn_ticks = 0;
      uint64_t burn_total = 0;
      bool bad_hit = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor != 0 || e.skill_id != 37202) continue;
        if (e.damage == 500) {
          if (e.round <= 30) ++hit_counts[e.round];
        } else if (e.damage == 20 && e.action_id == 51 &&
                   e.target_slot == -1) {
          ++burn_ticks;
          burn_total += e.damage;
        } else if (e.damage > 0) {
          bad_hit = true;
        }
      }
      bool rounds_ok = true;
      for (uint8_t r = 1; r <= 30; ++r) {
        const uint32_t want = (r % 2 == 0) ? 20u : 0u;
        if (hit_counts[r] != want) rounds_ok = false;
      }
      expect(rounds_ok && !bad_hit && burn_ticks == 29 &&
                 burn_total == 580,
             "37202 charges 1 round, hits 20x500 every other round and burns 25% energy cap");
    }

    // 37202 ignores invulnerability and blocks the target's revive passive.
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 37202;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(1000, 1, 1, -1, 1);
      rival.revive_charges = 1;
      rival.revive_hp_percent = 100;
      pkq::BattleBuff invuln;
      invuln.buff_id = 37213;
      invuln.turns_left = 5;
      invuln.damage_taken_percent = -100;
      rival.buffs.push_back(invuln);
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2104, 0, 0, &skill_catalog);
      uint32_t hits = 0;
      bool all_500 = true;
      bool any_revive = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 0 && e.skill_id == 37202 && e.damage > 0) {
          ++hits;
          if (e.damage != 500) all_500 = false;
        }
        if (e.revived || e.heal > 0) any_revive = true;
      }
      expect(result.win && hits == 2 && all_500 && !any_revive,
             "37202 ignores invulnerability and prevents the target from reviving");
    }

    // 47199: ultimate-slot charge skill consumes anger on release and then
    // returns to the normal skill.
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000000, 1000, 100, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 47199;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(1000000000, 1, 1, -1, 1);
      rival.energy_max = 80;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2105, 0, 0, &skill_catalog);
      uint32_t round1_ougi = 0;
      uint32_t round2_ougi = 0;
      bool round3_normal = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor != 0) continue;
        if (e.skill_id == 47199 && e.damage == 500) {
          if (e.round == 1) ++round1_ougi;
          if (e.round == 2) ++round2_ougi;
        }
        if (e.round == 3 && e.skill_id == 12011 && e.damage == 1000) {
          round3_normal = true;
        }
      }
      expect(round1_ougi == 0 && round2_ougi == 20 && round3_normal,
             "47199 charges in round 1, releases in round 2 and resets anger");
    }
  }

  // M46c-2: chakra resource costs and ghost-mark state (37173/37174/37175/47174).
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    // 37213: 100 chakra, -15 per attack with 2x damage, -10 per incoming hit
    // for 10% mitigation, and no attacks once chakra drops below 15.
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 37213;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(1000000000, 1000, 1, -1, 1);
      rival.skill_slots[0] = 12011;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2201, 0, 0, &skill_catalog);
      std::array<uint32_t, 7> hero_hits{};
      std::array<uint32_t, 7> hero_taken{};
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round < 1 || e.round > 6) continue;
        if (e.actor == 0 && e.target_slot == -1 && e.skill_id == 12011 &&
            e.damage > 0) {
          hero_hits[e.round - 1] += e.damage;
        }
        if (e.actor == 1 && e.target_slot == 1 && e.skill_id == 12011 &&
            e.damage > 0) {
          hero_taken[e.round - 1] += e.damage;
        }
      }
      expect(hero_hits[0] == 2000 && hero_hits[1] == 2000 &&
                 hero_hits[2] == 2000 && hero_hits[3] == 2000 &&
                 hero_hits[4] == 0 && hero_hits[5] == 0 &&
                 hero_taken[0] == 900 && hero_taken[1] == 900 &&
                 hero_taken[2] == 900 && hero_taken[3] == 900 &&
                 hero_taken[4] == 1000 && hero_taken[5] == 1000,
             "37213 spends chakra on attacks and damage, then stops attacking when empty");
    }

    // 47215: 80 chakra mitigates a whole incoming hit, then stops working when
    // the pool cannot pay the cost.
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000000, 1000, 100, 1, 0);
      hero.skill_slots[6] = 47215;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(1000000000, 1000, 1, -1, 1);
      rival.skill_slots[0] = 12011;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2202, 0, 0, &skill_catalog);
      std::array<uint32_t, 4> taken{};
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round < 1 || e.round > 3) continue;
        if (e.actor == 1 && e.target_slot == 1 && e.damage > 0) {
          taken[e.round - 1] += e.damage;
        }
      }
      expect(taken[0] == 0 && taken[1] == 1000 && taken[2] == 1000,
             "47215 spends 80 chakra to negate one hit completely then stops mitigating");
    }

    auto run_ghost_damage = [&](uint16_t upgrade, bool enemy_immune) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 37173;
      hero.skill_slots[7] = 37174;
      if (upgrade != 0) hero.skill_slots[8] = upgrade;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(1000000000, 1, 1, -1, 1);
      if (enemy_immune) {
        rival.skill_slots[6] = 37173;
        rival.skill_slots[7] = 37174;
      }
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2203, 0, 0, &skill_catalog);
      uint32_t round2 = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 2 && e.actor == 0 && e.target_slot == -1 &&
            e.skill_id == 12011 && e.damage > 0) {
          round2 += e.damage;
        }
      }
      return round2;
    };
    expect(run_ghost_damage(0, false) == 1300 &&
               run_ghost_damage(37175, false) == 1500 &&
               run_ghost_damage(47174, false) == 1750 &&
               run_ghost_damage(0, true) == 1000,
           "37173 ghost mark boosts damage 30/50/75% and ghost owners are immune");

    // The source's death clears every ghost mark it applied.
    auto run_ghost_death = [&](uint32_t ghost_hp) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor ghost = actor_of(ghost_hp, 1000, 100, 1, 0);
      ghost.skill_slots[0] = 12011;
      ghost.skill_slots[6] = 37173;
      ghost.skill_slots[7] = 37174;
      player.Add(ghost);
      pkq::BattleActor ally = actor_of(1000000, 1000, 90, 2, 0);
      ally.skill_slots[0] = 12011;
      player.Add(ally);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(1000000000, 1000, 95, -1, 1);
      rival.skill_slots[0] = 12011;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2204, 0, 0, &skill_catalog);
      uint32_t ally_damage = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 0 && e.target_slot == -1 &&
            e.skill_id == 12011 && e.actor_slot == 2 && e.damage > 0) {
          ally_damage += e.damage;
        }
      }
      return ally_damage;
    };
    expect(run_ghost_death(2000) == 1300 && run_ghost_death(500) == 1000,
           "37173 ghost marks clear when their ghost owner dies");

    // At most two ghost marks can be active at once.
    {
      bool saw_two = false;
      bool ok = true;
      for (uint64_t seed = 1; seed <= 6; ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        for (int i = 0; i < 3; ++i) {
          pkq::BattleActor ghost = actor_of(1000000, 1000, 100 - i,
                                            static_cast<int8_t>(1 + i), 0);
          ghost.skill_slots[0] = 15041;
          ghost.skill_slots[6] = 37173;
          ghost.skill_slots[7] = 37174;
          player.Add(ghost);
        }
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        for (int i = 0; i < 3; ++i) {
          pkq::BattleActor rival = actor_of(1000000000, 1, 1,
                                            static_cast<int8_t>(-(i + 1)), 1);
          enemy.Add(rival);
        }
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        for (uint8_t round = 2; round <= 8; ++round) {
          std::array<bool, 3> boosted{};
          for (const pkq::BattleLogEntry& e : result.log) {
            if (e.round != round || e.actor != 0 || e.damage != 910) continue;
            const int idx = -e.target_slot - 1;
            if (idx >= 0 && idx < 3) boosted[idx] = true;
          }
          int count = 0;
          for (bool b : boosted) count += b ? 1 : 0;
          if (count > 2) ok = false;
          if (count == 2) saw_two = true;
        }
      }
      expect(ok && saw_two,
             "37173 caps active ghost marks at two on the field");
    }
  }

  // M46c-3: special on-death forms (47193/38085/37236/47234).
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    // 47193: first death -> broken body with full HP/anger, second death ->
    // one-turn repair state (cannot act, takes no damage), then full restore.
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 47193;
      player.Add(hero);
      pkq::BattleActor ally = actor_of(1000000, 1, 90, 2, 0);
      player.Add(ally);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(1000000000, 1000, 95, -1, 1);
      rival.skill_slots[0] = 12011;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2301, 0, 0, &skill_catalog);
      uint32_t revive_logs = 0;
      uint64_t revive_heal = 0;
      uint32_t round3_hero_damage = 0;
      uint32_t round3_hero_taken = 0;
      uint32_t round4_hero_damage = 0;
      bool repair_heal = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.revived && e.skill_id == 47193 &&
            e.heal == 1000) {
          ++revive_logs;
          revive_heal = e.heal;
        }
        if (e.round == 3 && e.actor == 0 && e.skill_id == 12011 &&
            e.damage > 0) {
          round3_hero_damage += e.damage;
        }
        if (e.round == 3 && e.actor == 1 && e.target_slot == 1 &&
            e.damage > 0) {
          round3_hero_taken += e.damage;
        }
        if (e.round == 3 && e.actor == 0 && e.skill_id == 47193 &&
            e.heal == 999 && e.hp_left == 1000) {
          repair_heal = true;
        }
        if (e.round == 4 && e.actor == 0 && e.skill_id == 12011 &&
            e.damage > 0) {
          round4_hero_damage += e.damage;
        }
      }
      expect(revive_logs == 1 && revive_heal == 1000 && repair_heal &&
                 round3_hero_damage == 0 && round3_hero_taken == 0 &&
                 round4_hero_damage == 1000,
             "47193 revives as a broken body then repairs for one untargetable round");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 47193;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(1000000000, 1000, 95, -1, 1);
      rival.skill_slots[0] = 12011;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2302, 0, 0, &skill_catalog);
      uint32_t revived = 0;
      bool repaired = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.revived && e.skill_id == 47193) ++revived;
        if (!e.revived && e.skill_id == 47193 && e.heal > 0) repaired = true;
      }
      expect(revived == 1 && !repaired && !result.win && result.rounds == 2,
             "47193 repair fails and dies when no other ally is alive");
    }

    // 38085: death enters repair and launches a 5x hit on three random
    // enemies; repair restores HP after one skipped round.
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 38085;
      player.Add(hero);
      pkq::BattleActor ally = actor_of(1000000, 1, 90, 2, 0);
      player.Add(ally);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      for (int i = 0; i < 3; ++i) {
        pkq::BattleActor rival = actor_of(1000000000, 1000, 1,
                                          static_cast<int8_t>(-(i + 1)), 1);
        rival.skill_slots[0] = 12011;
        enemy.Add(rival);
      }
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2303, 0, 0, &skill_catalog);
      uint32_t volley_hits = 0;
      uint64_t volley_total = 0;
      std::array<bool, 3> volley_targets{};
      uint32_t round2_taken = 0;
      bool repair_heal = false;
      uint32_t round3_hero_damage = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 0 && e.skill_id == 38085 &&
            e.damage > 0) {
          ++volley_hits;
          volley_total += e.damage;
          if (e.target_slot >= -3 && e.target_slot <= -1) {
            volley_targets[-e.target_slot - 1] = true;
          }
        }
        if (e.round == 2 && e.actor == 1 && e.target_slot == 1 &&
            e.damage > 0) {
          round2_taken += e.damage;
        }
        if (e.round == 2 && e.actor == 0 && e.skill_id == 38085 &&
            e.heal == 999 && e.hp_left == 1000) {
          repair_heal = true;
        }
        if (e.round == 3 && e.actor == 0 && e.skill_id == 12011 &&
            e.damage > 0) {
          round3_hero_damage += e.damage;
        }
      }
      expect(volley_hits == 3 && volley_total == 15000 &&
                 volley_targets[0] && volley_targets[1] &&
                 volley_targets[2] && round2_taken == 0 && repair_heal &&
                 round3_hero_damage == 1000,
             "38085 repairs after one untargetable round and fires a 3x 5x-ATK volley");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 38085;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(1000000000, 1000, 95, -1, 1);
      rival.skill_slots[0] = 12011;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2304, 0, 0, &skill_catalog);
      bool any_38085 = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.skill_id == 38085) any_38085 = true;
      }
      expect(!any_38085 && !result.win && result.rounds == 1,
             "38085 repair fails immediately when no other ally is alive");
    }

    // 37236/47234 star core: destroyed inside one round = permanent death.
    auto star_core_destroyed = [&](uint16_t skill_id) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = skill_id;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      for (int i = 0; i < 2; ++i) {
        pkq::BattleActor rival = actor_of(1000000000, 1000, 99 - i,
                                          static_cast<int8_t>(-(i + 1)), 1);
        rival.skill_slots[0] = 12011;
        enemy.Add(rival);
      }
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2305, 0, 0, &skill_catalog);
      uint32_t revives = 0;
      uint32_t round2_hero_damage = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.revived && e.skill_id == skill_id) ++revives;
        if (e.round == 2 && e.actor == 0 && e.damage > 0) {
          round2_hero_damage += e.damage;
        }
      }
      return revives == 1 && round2_hero_damage == 0 && !result.win &&
             result.rounds == 1;
    };
    expect(star_core_destroyed(37236) && star_core_destroyed(47234),
           "37236/47234 star cores die permanently if destroyed within one round");

    // 37236/47234 survive the core round, evolve and dispel debuffs.
    auto star_core_survives = [&](uint16_t skill_id) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 100, 1, 0);
      hero.hp = 400;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = skill_id;
      pkq::BattleBuff silence;
      silence.buff_id = 37282;
      silence.is_debuff = true;
      silence.is_silence = true;
      silence.turns_left = 10;
      hero.buffs.push_back(silence);
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1000, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2306, 0, 0, &skill_catalog);
      uint32_t revives = 0;
      uint32_t early_skill = 0;
      uint32_t round3_skill = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.revived && e.skill_id == skill_id && e.round == 1 &&
            e.heal == 1000) {
          ++revives;
        }
        if ((e.round == 1 || e.round == 2) && e.actor == 0 &&
            e.skill_id == 12011 && e.damage > 0) {
          early_skill += e.damage;
        }
        if (e.round == 3 && e.actor == 0 && e.skill_id == 12011 &&
            e.damage > 0) {
          round3_skill += e.damage;
        }
      }
      return revives == 1 && early_skill == 0 && round3_skill == 1000;
    };
    expect(star_core_survives(37236) && star_core_survives(47234),
           "37236/47234 star cores evolve after one round and dispel silence");

    // Anti-revive blocks the special on-death form entirely.
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 47193;
      hero.revive_blocked = true;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(1000000000, 1000, 95, -1, 1);
      rival.skill_slots[0] = 12011;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2307, 0, 0, &skill_catalog);
      bool revived = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.revived && e.skill_id == 47193) revived = true;
      }
      expect(!revived && !result.win && result.rounds == 1,
             "revive_blocked prevents special on-death revive forms");
    }
  }

  // M46c-4: dodge percentage + ghost-marked damage redirect (37177/47175).
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    auto add_ghost_mark = [](pkq::BattleActor& actor) {
      pkq::BattleBuff mark;
      mark.buff_id = 37173;
      mark.is_debuff = true;
      mark.turns_left = 2;
      actor.buffs.push_back(mark);
    };
    auto run_redirect = [&](uint16_t passive_id) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1, 1, 1, 0);
      hero.skill_slots[6] = passive_id;
      hero.dodge_bp = 10000;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor striker = actor_of(1000000000, 1000, 100, -1, 1);
      striker.skill_slots[0] = 12011;
      enemy.Add(striker);
      pkq::BattleActor marked = actor_of(1000000000, 1, 99, -2, 1);
      add_ghost_mark(marked);
      enemy.Add(marked);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2401, 0, 0, &skill_catalog);
      uint32_t redirect_logs = 0;
      uint32_t hero_damage = 0;
      bool skill_redirect_2000 = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 0 && e.skill_id == passive_id &&
            e.action_id == 51 && e.target_slot == -2 && e.damage > 0) {
          ++redirect_logs;
          if (e.damage == 2000 && e.hp_left == 1000000000 - 2000) {
            skill_redirect_2000 = true;
          }
        }
        if (e.actor == 1 && e.target_slot == 1 && e.damage > 0) {
          hero_damage += e.damage;
        }
      }
      return redirect_logs >= 2 && hero_damage == 0 &&
             skill_redirect_2000;
    };
    expect(run_redirect(37177) && run_redirect(47175),
           "37177/47175 redirect dodged skill and basic hits to a ghost-marked actor at 2x");

    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1, 1, 1, 0);
      hero.skill_slots[6] = 37177;
      hero.dodge_bp = 10000;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor striker = actor_of(1000000000, 1000, 100, -1, 1);
      striker.skill_slots[0] = 12011;
      enemy.Add(striker);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2402, 0, 0, &skill_catalog);
      uint32_t redirect_logs = 0;
      uint32_t hero_damage = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 0 && e.skill_id == 37177) ++redirect_logs;
        if (e.actor == 1 && e.target_slot == 1 && e.damage > 0) {
          hero_damage += e.damage;
        }
      }
      expect(redirect_logs == 0 && hero_damage == 0,
             "37177 dodge without a ghost-marked target avoids damage normally");
    }
  }

  // M46c-5: sun summon follow-up (37237/37238/37240/37241/47235).
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    auto run_sun = [&](std::initializer_list<uint16_t> passives,
                       bool use_skill, uint16_t log_skill_id) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 100, 1, 0);
      if (use_skill) hero.skill_slots[0] = 12011;
      size_t slot = 6;
      for (uint16_t id : passives) {
        hero.skill_slots[slot++] = id;
      }
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2501, 0, 0, &skill_catalog);
      uint32_t round1_hits = 0;
      uint64_t round1_damage = 0;
      bool slots_ok = true;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round != 1 || e.actor != 0 || e.skill_id != log_skill_id ||
            e.damage == 0) {
          continue;
        }
        ++round1_hits;
        round1_damage += e.damage;
        if (e.action_id != 51 || e.target_slot != -1) slots_ok = false;
      }
      return std::array<uint64_t, 3>{
          static_cast<uint64_t>(round1_hits), round1_damage,
          slots_ok ? 1ULL : 0ULL};
    };
    const auto base_skill = run_sun({37237}, true, 37237);
    const auto base_basic = run_sun({37237}, false, 37237);
    const auto flare = run_sun({37237, 37238}, true, 37237);
    const auto plus_one = run_sun({37237, 37240}, true, 37237);
    const auto plus_two = run_sun({37237, 37241}, true, 37237);
    const auto plus_replace =
        run_sun({37237, 37240, 37241}, true, 37237);
    const auto super_sun_result = run_sun({47235}, true, 47235);
    expect(base_skill[0] == 1 && base_skill[1] == 3000 &&
               base_skill[2] == 1 &&
               base_basic[0] == 1 && base_basic[1] == 3000 &&
               base_basic[2] == 1,
           "37237 fires one 3x-ATK sun hit after both skill and basic actions");
    expect(flare[0] == 1 && flare[1] == 5000 && flare[2] == 1,
           "37238 raises the summoned sun multiplier from 3x to 5x");
    expect(plus_one[0] == 2 && plus_one[1] == 6000 &&
               plus_one[2] == 1 && plus_two[0] == 3 &&
               plus_two[1] == 9000 && plus_two[2] == 1 &&
               plus_replace[0] == 3 && plus_replace[1] == 9000 &&
               plus_replace[2] == 1,
           "37240/37241 add one/two sun hits and 37241 replaces 37240");
    expect(super_sun_result[0] == 4 && super_sun_result[1] == 20000 &&
               super_sun_result[2] == 1,
           "47235 summons two suns each firing two 5x-ATK hits per action");
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 47235;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
      enemy.Add(actor_of(1000000000, 1, 1, -2, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2502, 0, 0, &skill_catalog);
      uint32_t hits = 0;
      uint64_t damage = 0;
      bool targets_ok = true;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round != 1 || e.actor != 0 || e.skill_id != 47235 ||
            e.damage == 0) {
          continue;
        }
        ++hits;
        damage += e.damage;
        if (e.target_slot != -1 && e.target_slot != -2) targets_ok = false;
      }
      expect(hits == 4 && damage == 20000 && targets_ok,
             "47235 sun hits pick random living enemy targets");
    }
  }

  // M46c-6: life links (ultimate hit links, 17256/27256 target upgrades,
  // 17255/27255 damage amplification).
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    struct LinkRun {
      uint64_t basic_damage = 0;
      uint32_t round1_link_logs = 0;
      std::vector<std::pair<int8_t, uint64_t>> link_hits;
    };
    auto run_link = [&](uint16_t link_skill, bool plus_one, bool all_enemies,
                        uint16_t amp_skill, int enemy_count, uint32_t seed) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 100, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 12011;
      size_t slot = 6;
      hero.skill_slots[slot++] = link_skill;
      if (plus_one) hero.skill_slots[slot++] = 17256;
      if (all_enemies) hero.skill_slots[slot++] = 27256;
      if (amp_skill != 0) hero.skill_slots[slot++] = amp_skill;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      for (int i = 0; i < enemy_count; ++i) {
        pkq::BattleActor rival = actor_of(1000000000, 1, 1,
                                          static_cast<int8_t>(-(i + 1)), 1);
        enemy.Add(rival);
      }
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
      LinkRun out;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.action_id == 51 &&
            e.skill_id == link_skill) {
          ++out.round1_link_logs;
        }
        if (e.round != 2 || e.actor != 0) continue;
        if (e.action_id == 51 && e.skill_id == 12011 &&
            e.target_slot == -1 && e.damage > 0) {
          out.basic_damage += e.damage;
        }
        if (e.action_id == 51 && e.skill_id == link_skill &&
            e.damage > 0) {
          out.link_hits.emplace_back(e.target_slot, e.damage);
        }
      }
      return out;
    };
    const auto base = run_link(15034, true, false, 0, 3, 2601);
    bool base_target_ok = base.link_hits.size() == 1 &&
                          base.link_hits[0].first != -1 &&
                          base.link_hits[0].first >= -3 &&
                          base.link_hits[0].first <= -2;
    expect(base.round1_link_logs == 0 && base.basic_damage > 0 &&
               base_target_ok &&
               base.link_hits[0].second == base.basic_damage * 50 / 100,
           "15034 ultimate links hit target plus one extra with 50% cascade");

    const auto all = run_link(27254, false, true, 0, 3, 2602);
    bool all_targets_ok = all.link_hits.size() == 2;
    for (const auto& [slot, damage] : all.link_hits) {
      if ((slot != -2 && slot != -3) || damage != all.basic_damage) {
        all_targets_ok = false;
      }
    }
    expect(all_targets_ok && all.basic_damage > 0,
           "27254/27256 links all enemies and cascades 100% to both allies");

    const auto amp_base = run_link(15034, true, false, 0, 2, 2603);
    const auto amp_100 = run_link(15034, true, false, 27255, 2, 2603);
    bool amp_ok = amp_100.link_hits.size() == 1 &&
                  amp_100.link_hits[0].first == -2 &&
                  amp_base.basic_damage > 0 &&
                  amp_100.basic_damage == amp_base.basic_damage * 2 &&
                  amp_100.link_hits[0].second == amp_100.basic_damage;
    expect(amp_ok,
           "27255 doubles damage taken by linked units and their cascade hits");
  }

  // M46c-7: duel (37132/47134 + 37134/37135/37138/47136).
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    struct DuelRun {
      uint32_t hero_hits = 0;
      uint32_t hero_crits = 0;
      uint32_t enemy_hits = 0;
      uint32_t hero_skills = 0;
      std::vector<int8_t> hero_targets;
    };
    auto run_duel_case = [&](uint16_t duel_id,
                             std::initializer_list<uint16_t> passives,
                             uint32_t seed, int enemies = 1) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(15000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 12011;
      size_t slot = 6;
      hero.skill_slots[slot++] = duel_id;
      for (uint16_t id : passives) hero.skill_slots[slot++] = id;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      for (int i = 0; i < enemies; ++i) {
        enemy.Add(actor_of(15000, 1000, 1,
                           static_cast<int8_t>(-(i + 1)), 1));
      }
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
      DuelRun out;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round != 1) continue;
        if (e.actor == 0 && e.skill_id == 12011) ++out.hero_skills;
        if (e.action_id != 21 || e.skill_id != duel_id) continue;
        if (e.actor == 0) {
          ++out.hero_hits;
          if (e.critical) ++out.hero_crits;
          out.hero_targets.push_back(e.target_slot);
        } else if (e.actor == 1) {
          ++out.enemy_hits;
        }
      }
      return out;
    };
    const auto duel_base_run = run_duel_case(37132, {}, 2701);
    const auto duel_old_run = run_duel_case(47134, {}, 2702);
    expect(duel_base_run.hero_hits == 15 && duel_base_run.enemy_hits == 15 &&
               duel_base_run.hero_skills == 0 &&
               duel_old_run.hero_hits == 15 && duel_old_run.enemy_hits == 15 &&
               duel_old_run.hero_skills == 0,
           "37132/47134 duel replaces the turn action with 15 basic hits each side");

    const auto duel_chase_run = run_duel_case(37132, {37134}, 2703);
    const auto duel_contest_run = run_duel_case(37132, {47136}, 2704);
    expect(duel_chase_run.hero_hits > 15 &&
               duel_chase_run.hero_hits < 15 * 2 &&
               duel_contest_run.hero_hits > 15 &&
               duel_contest_run.hero_crits > 0 &&
               duel_contest_run.hero_crits ==
                   duel_contest_run.hero_hits - 15,
           "37134/47136 add extra duel hits with 47136 extra hits always crit");

    const auto duel_crit_run = run_duel_case(37132, {37138}, 2705);
    expect(duel_crit_run.hero_hits == 15 &&
               duel_crit_run.hero_crits == duel_crit_run.hero_hits,
           "37138 makes every duel attack crit");

    const auto duel_multi = run_duel_case(37132, {}, 2706, 2);
    bool one_target = !duel_multi.hero_targets.empty();
    for (int8_t slot : duel_multi.hero_targets) {
      if (slot != duel_multi.hero_targets.front() ||
          (slot != -1 && slot != -2)) {
        one_target = false;
      }
    }
    expect(one_target && duel_multi.hero_hits == 15,
           "duel picks one random living enemy as its target");

    // M46c-19: 37133/47135 restore pre-duel HP/anger after a surviving duel.
    struct RestoreRun {
      bool hero_duel = false;
      bool enemy_duel = false;
      bool hero_skill = false;
      uint32_t hp_left = 0;
      bool win = false;
    };
    auto run_duel_restore = [&](uint16_t duel_id, uint16_t restore_id,
                                uint32_t seed, bool active_ultimate,
                                bool lethal) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero =
          actor_of(lethal ? 100 : 5000, 1000, 100, 1, 0);
      hero.hp = lethal ? 100 : 3000;
      hero.skill_slots[0] = 12011;
      if (active_ultimate) {
        hero.skill_slots[1] = duel_id;
        hero.anger = 100;
      } else {
        hero.skill_slots[6] = duel_id;
      }
      if (restore_id != 0) hero.skill_slots[7] = restore_id;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(lethal ? actor_of(1000000, 10000, 1, -1, 1)
                        : actor_of(2000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, seed, 0, 0,
                                 &skill_catalog);
      RestoreRun out;
      out.hp_left = result.player_hp_left;
      out.win = result.win;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round != 1) continue;
        if (e.action_id == 21 && e.skill_id == duel_id) {
          if (e.actor == 0) out.hero_duel = true;
          if (e.actor == 1) out.enemy_duel = true;
        }
        if (e.actor == 0 && e.skill_id == 12011) out.hero_skill = true;
      }
      return out;
    };
    const auto restore_37133 =
        run_duel_restore(37132, 37133, 2707, false, false);
    const auto restore_47135 =
        run_duel_restore(47134, 47135, 2708, false, false);
    const auto restore_active =
        run_duel_restore(37132, 37133, 2709, true, false);
    const auto restore_lethal =
        run_duel_restore(37132, 37133, 2710, false, true);
    const auto no_restore =
        run_duel_restore(37132, 0, 2711, false, false);
    expect(restore_37133.hero_duel && restore_37133.enemy_duel &&
               !restore_37133.hero_skill && restore_37133.win &&
               restore_37133.hp_left == 3000 &&
               restore_47135.hero_duel && restore_47135.enemy_duel &&
               !restore_47135.hero_skill && restore_47135.win &&
               restore_47135.hp_left == 3000,
           "37133/47135 restore pre-duel HP after a surviving duel");
    expect(restore_active.hero_duel && restore_active.enemy_duel &&
               !restore_active.hero_skill && restore_active.win &&
               restore_active.hp_left == 3000,
           "active 37132 ultimate duel restores with passive 37133");
    expect(no_restore.hero_duel && no_restore.enemy_duel &&
               no_restore.win && no_restore.hp_left < 3000,
           "duel without 37133/47135 keeps damage instead of restoring");
    expect(restore_lethal.hero_duel && restore_lethal.enemy_duel &&
               !restore_lethal.win && restore_lethal.hp_left == 0,
           "37133/47135 do not restore after a lethal duel");
  }

  // M46c-8: moon guard/control immunity (37257/47255) and sun scorch (47238).
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 1, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 37257;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor striker = actor_of(1000000000, 1000, 100, -1, 1);
      striker.skill_slots[0] = 12011;
      enemy.Add(striker);
      pkq::BattleActor silencer = actor_of(1000000000, 1, 99, -2, 1);
      silencer.skill_slots[0] = 37282;
      enemy.Add(silencer);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2801, 0, 0, &skill_catalog);
      bool guarded_to_one = false;
      bool acted_while_silenced = false;
      bool acted_next_round = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 1 && e.skill_id == 12011 &&
            e.target_slot == 1 && e.damage == 999 && e.hp_left == 1 &&
            !e.lethal) {
          guarded_to_one = true;
        }
        if (e.round == 1 && e.actor == 0 && e.skill_id == 12011 &&
            e.damage > 0) {
          acted_while_silenced = true;
        }
        if (e.round == 2 && e.actor == 0 && e.skill_id == 12011 &&
            e.damage > 0) {
          acted_next_round = true;
        }
      }
      expect(guarded_to_one && acted_while_silenced && acted_next_round,
             "37257 guards self to 1 HP and blocks control/silence");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 3000, 1, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 47255;
      player.Add(hero);
      player.Add(actor_of(1000, 1, 1, 2, 0));
      player.Add(actor_of(1000, 1, 1, 3, 0));
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor bomber = actor_of(1000000000, 3000, 300, -1, 1);
      bomber.skill_slots[0] = 15041;
      enemy.Add(bomber);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2802, 0, 0, &skill_catalog);
      bool hero_went_first = false;
      std::array<bool, 3> guarded{};
      for (const pkq::BattleLogEntry& e : result.log) {
        if (!hero_went_first && e.round == 1 && e.damage > 0) {
          hero_went_first =
              e.actor == 0 && e.skill_id == 12011 && e.target_slot == -1;
        }
        if (e.round == 1 && e.actor == 1 && e.skill_id == 15041 &&
            e.damage == 999 && e.hp_left == 1 && !e.lethal &&
            e.target_slot >= 1 && e.target_slot <= 3) {
          guarded[e.target_slot - 1] = true;
        }
      }
      expect(hero_went_first && guarded[0] && guarded[1] && guarded[2] &&
                 result.player_hp_left == 3 &&
                 result.player_max_hp == 3000,
             "47255 grants +350 speed and moon guard to self plus two allies");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 47235;
      hero.skill_slots[7] = 47238;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 2803, 0, 0, &skill_catalog);
      uint64_t burn_round1 = 0;
      uint64_t burn_round2 = 0;
      uint64_t max_burn = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor != 0 || e.skill_id != 47238 || e.damage == 0) continue;
        if (e.round == 1) burn_round1 += e.damage;
        if (e.round == 2) burn_round2 += e.damage;
        max_burn = std::max<uint64_t>(max_burn, e.damage);
      }
      expect(burn_round1 == 16000 && burn_round2 == 32000 &&
                 max_burn == 100000,
             "47238 sun scorch stacks 4x-ATK burn with 25-stack cap");
    }
    {
      pkq::BattleTeam allies;
      allies.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 43026;
      allies.Add(hero);
      pkq::BattleBuff burn;
      burn.buff_id = 47238;
      burn.is_debuff = true;
      burn.is_permanent = true;
      burn.is_undispellable = true;
      burn.dot_attack_percent_per_stack = 400;
      pkq::BattleBuff silence;
      silence.buff_id = 43003;
      silence.is_debuff = true;
      silence.is_silence = true;
      silence.turns_left = 2;
      allies.members[0].buffs = {burn, silence};
      pkq::BattleTeam enemies;
      enemies.camp = 1;
      enemies.Add(actor_of(1000, 1, 1, -1, 1));
      std::mt19937_64 rng(2804);
      const pkq::SkillCastResult cast =
          pkq::CastSkill(*skill_catalog.Find(43026), allies.members[0], allies,
                         enemies, rng, 1);
      const auto& buffs = allies.members[0].buffs;
      bool kept_burn = false;
      bool removed_silence = true;
      for (const pkq::BattleBuff& buff : buffs) {
        if (buff.buff_id == 47238 && buff.is_undispellable) kept_burn = true;
        if (buff.is_silence) removed_silence = false;
      }
      expect(cast.cast && kept_burn && removed_silence,
             "47238 burn is undispellable while normal debuffs are dispelled");
    }
  }

  // M46c-9: duel last stand, win buffs and chain duels.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    auto run_last_stand = [&](uint16_t guard_skill, uint32_t seed) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(15000, 1000, 100, 1, 0);
      hero.skill_slots[6] = 37132;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(2000, 1000, 1, -1, 1);
      rival.skill_slots[6] = guard_skill;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
      uint32_t zero_hits = 0;
      bool trigger_to_one = false;
      bool lethal_after = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round != 1 || e.actor != 0 || e.skill_id != 37132) continue;
        if (e.damage == 0 && !e.lethal) ++zero_hits;
        if (e.damage > 0 && e.hp_left == 1 && !e.lethal) {
          trigger_to_one = true;
        }
        if (e.lethal && e.hp_left == 0) lethal_after = true;
      }
      return zero_hits == 3 && trigger_to_one && lethal_after;
    };
    expect(run_last_stand(37137, 2901) && run_last_stand(47137, 2902),
           "37137/47137 duel last stand keeps 1 HP then ignores 3 hits");

    auto run_two_enemy_duel = [&](std::initializer_list<uint16_t> passives,
                                  uint32_t seed) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(15000, 1000, 100, 1, 0);
      size_t slot = 6;
      hero.skill_slots[slot++] = 37132;
      for (uint16_t id : passives) hero.skill_slots[slot++] = id;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(3000, 1, 1, -1, 1));
      enemy.Add(actor_of(3000, 1, 1, -2, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
      struct RunStats {
        uint32_t round1_hits = 0;
        uint64_t round1_max = 0;
        uint32_t round2_hits = 0;
        uint64_t round2_max = 0;
        std::array<bool, 2> round1_targets{};
        bool won = false;
        uint8_t rounds = 0;
      } out;
      out.won = result.win;
      out.rounds = result.rounds;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor != 0 || e.skill_id != 37132 || e.action_id != 21) continue;
        if (e.round == 1) {
          ++out.round1_hits;
          out.round1_max = std::max<uint64_t>(out.round1_max, e.damage);
          if (e.target_slot >= -2 && e.target_slot <= -1) {
            out.round1_targets[static_cast<size_t>(-e.target_slot - 1)] = true;
            out.round1_max = std::max<uint64_t>(out.round1_max, e.damage);
          }
        }
        if (e.round == 2) {
          ++out.round2_hits;
          out.round2_max = std::max<uint64_t>(out.round2_max, e.damage);
        }
      }
      return out;
    };
    const auto courage = run_two_enemy_duel({37140}, 2903);
    expect(courage.won && courage.rounds == 2 &&
               (courage.round1_targets[0] != courage.round1_targets[1]) &&
               courage.round2_hits > 0 && courage.round2_max >= 900,
           "37140 doubles attack after a duel win and stacks across duels");

    const auto veteran = run_two_enemy_duel({47139}, 2904);
    expect(veteran.won && veteran.rounds == 1 &&
               veteran.round1_targets[0] && veteran.round1_targets[1] &&
               veteran.round1_max >= 900,
           "47139 buffs duel damage and immediately chain-duels another enemy");

    const auto again = run_two_enemy_duel({37142}, 2905);
    expect(again.won && again.rounds == 1 && again.round1_targets[0] &&
               again.round1_targets[1] && again.round1_max <= 675,
           "37142 immediately chain-duels another enemy without a damage buff");
  }

  // M46c-17: 修养生息 (37141/47139) and K.O upgrades (37139/47138).
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };

    auto basic_hits_taken = [&](uint16_t passive, bool enemy_divine,
                                uint32_t seed) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(20000, 1, 1, 1, 0);
      if (passive != 0) hero.skill_slots[6] = passive;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor foe = actor_of(20000, 1000, 1000, -1, 1);
      foe.is_divine = enemy_divine;
      enemy.Add(foe);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
      uint32_t hits = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 1 && e.action_id == 21 && e.damage > 0) ++hits;
      }
      return hits;
    };
    const uint32_t rest_baseline_hits = basic_hits_taken(0, false, 4101);
    bool rest_baseline_full = rest_baseline_hits > 0;
    bool rest_37141_reduced = false;
    bool rest_47139_reduced = false;
    bool rest_37141_vs_divine_reduced = false;
    bool rest_divine_source_blocks = true;
    for (uint32_t seed = 4101; seed < 4121; ++seed) {
      if (basic_hits_taken(0, false, seed) != rest_baseline_hits) {
        rest_baseline_full = false;
      }
      if (basic_hits_taken(37141, false, seed) < rest_baseline_hits) {
        rest_37141_reduced = true;
      }
      if (basic_hits_taken(47139, false, seed) < rest_baseline_hits) {
        rest_47139_reduced = true;
      }
      if (basic_hits_taken(37141, true, seed) < rest_baseline_hits) {
        rest_37141_vs_divine_reduced = true;
      }
      if (basic_hits_taken(47139, true, seed) != rest_baseline_hits) {
        rest_divine_source_blocks = false;
      }
    }
    expect(rest_baseline_full && rest_37141_reduced && rest_47139_reduced &&
               rest_divine_source_blocks && rest_37141_vs_divine_reduced,
           "37141/47139 negate half of basic attacks outside duel; "
           "47139 cannot negate a divine source while 37141 can");

    auto ultimate_total = [&](uint16_t passive, bool caster_divine,
                              bool is_ultimate, uint32_t seed) {
      pkq::BattleTeam caster_team;
      caster_team.camp = 1;
      pkq::BattleActor caster = actor_of(10000, 1000, 500, -1, 1);
      caster.is_divine = caster_divine;
      caster_team.Add(caster);
      pkq::BattleTeam target_team;
      target_team.camp = 0;
      pkq::BattleActor target = actor_of(100000, 1, 1, 1, 0);
      target.skill_slots[6] = passive;
      target.rest_recovery_mode = passive == 47139 ? 2 : 1;
      target_team.Add(target);
      pkq::SkillCastModifiers mods;
      mods.is_ultimate = is_ultimate;
      std::mt19937_64 rng(seed);
      const pkq::SkillCastResult cast = pkq::CastSkill(
          *skill_catalog.Find(12011), caster, caster_team, target_team, rng, 1,
          &mods);
      return cast.total_damage;
    };
    bool ult_some_blocked = false;
    bool ult_some_hit = false;
    bool normal_never_blocked = true;
    bool divine_source_always_hits = true;
    for (uint32_t seed = 4201; seed < 4221; ++seed) {
      if (ultimate_total(37141, false, true, seed) == 0) ult_some_blocked = true;
      else ult_some_hit = true;
      if (ultimate_total(37141, false, false, seed) == 0) {
        normal_never_blocked = false;
      }
      if (ultimate_total(47139, true, true, seed) == 0) {
        divine_source_always_hits = false;
      }
    }
    expect(ult_some_blocked && ult_some_hit && normal_never_blocked &&
               divine_source_always_hits,
           "rest recovery negates 50% of ultimate damage but not normal "
           "skills, and 47139 never negates a divine source");

    // In a duel the passive must not block the opponent's duel exchanges.
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 100, 100, 1, 0);
      hero.skill_slots[6] = 37132;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor rival = actor_of(1000000000, 100, 1, -1, 1);
      rival.skill_slots[6] = 37141;
      enemy.Add(rival);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 4301, 0, 0, &skill_catalog);
      uint32_t rival_duel_hits = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 1 && e.action_id == 21 &&
            e.skill_id == 37132) {
          ++rival_duel_hits;
        }
      }
      expect(rival_duel_hits == 15,
             "37141 does not activate inside a duel's direct exchanges");
    }

    // 37139: 1% instant kill on each duel attack.
    bool ko_37139_seen = false;
    for (uint32_t seed = 4401; seed < 4701 && !ko_37139_seen; ++seed) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 100, 100, 1, 0);
      hero.skill_slots[6] = 37132;
      hero.skill_slots[7] = 37139;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 0 && e.action_id == 21 && e.skill_id == 37132 &&
            e.damage >= 1000000 && e.lethal) {
          ko_37139_seen = true;
        }
      }
    }
    expect(ko_37139_seen,
           "37139 K.O executes on a duel attack with its 1% roll");

    // 47138: 5% ignore invulnerability works on non-divine targets only.
    auto ko_47138_probe = [&](bool target_divine, uint32_t seed) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 100, 100, 1, 0);
      hero.skill_slots[6] = 37132;
      hero.skill_slots[7] = 47138;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor target = actor_of(1000000000, 1, 1, -1, 1);
      target.is_divine = target_divine;
      pkq::BattleBuff invulnerable;
      invulnerable.buff_id = 999999;
      invulnerable.is_permanent = true;
      invulnerable.damage_taken_percent = -100;
      target.buffs.push_back(invulnerable);
      enemy.Add(target);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
      bool normal_break = false;
      bool divine_normal_break = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor != 0 || e.action_id != 21 || e.skill_id != 37132) continue;
        if (e.damage > 0 && e.damage < 1000000) {
          if (target_divine) divine_normal_break = true;
          else normal_break = true;
        }
      }
      return target_divine ? divine_normal_break : normal_break;
    };
    bool ko_ignore_non_divine = false;
    bool ko_ignore_divine_blocked = true;
    for (uint32_t seed = 4801; seed < 4821; ++seed) {
      if (ko_47138_probe(false, seed)) ko_ignore_non_divine = true;
      if (ko_47138_probe(true, seed)) ko_ignore_divine_blocked = false;
    }
    expect(ko_ignore_non_divine && ko_ignore_divine_blocked,
           "47138 5% ignore-invulnerability breaks non-divine invulnerability "
           "but is disabled against divine targets");

    // 47138: attack counter executes after 10 hits and resets after trigger.
    bool ko_reset_ok = false;
    for (uint32_t seed = 4901; seed < 5101 && !ko_reset_ok; ++seed) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 100, 100, 1, 0);
      hero.skill_slots[6] = 37132;
      hero.skill_slots[7] = 47138;
      hero.ko_hits = 990;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor first = actor_of(100000, 1, 1, -1, 1);
      pkq::BattleActor second = actor_of(1000000000, 1, 0, -2, 1);
      enemy.Add(first);
      enemy.Add(second);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
      const pkq::BattleLogEntry* r1_first = nullptr;
      const pkq::BattleLogEntry* r2_first = nullptr;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor != 0 || e.action_id != 21 || e.skill_id != 37132) continue;
        if (e.round == 1 && r1_first == nullptr) r1_first = &e;
        if (e.round == 2 && r2_first == nullptr) r2_first = &e;
      }
      if (r1_first != nullptr && r1_first->target_slot == -1 &&
          r1_first->lethal && r2_first != nullptr &&
          r2_first->target_slot == -2 && r2_first->damage < 1000000) {
        ko_reset_ok = true;
      }
    }
    expect(ko_reset_ok,
           "47138 K.O counter triggers a guaranteed execute at 991 attacks "
           "and resets to 1% for the next round");
  }

  // M46c-18: skill5 residuals 1001/1002/1007/1009/1010/17348/27348.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    auto run_no_skill_battle = [&](uint16_t passive, uint32_t hero_hp,
                                   uint32_t hero_attack, uint32_t enemy_hp,
                                   uint32_t seed) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(hero_hp, hero_attack, 1000, 1, 0);
      if (passive != 0) hero.skill_slots[6] = passive;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(enemy_hp, 1, 1, -1, 1));
      return pkq::ResolveTeamBattle(player, enemy, seed, 0, 0,
                                    &skill_catalog);
    };

    // 1001 愈战愈勇: +10% per round from round 2, capped at 4 stacks.
    const pkq::BattleResult fury_base =
        run_no_skill_battle(0, 100000, 2000000, 20000000, 5201);
    const pkq::BattleResult fury_1001 =
        run_no_skill_battle(1001, 100000, 2000000, 20000000, 5201);
    auto first_hero_damage_by_round = [](const pkq::BattleResult& result) {
      std::array<uint32_t, 8> out{};
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor != 0 || e.action_id != 21 || e.damage == 0) continue;
        if (e.round >= out.size()) continue;
        if (out[e.round] == 0) out[e.round] = e.damage;
      }
      return out;
    };
    const auto fury_base_dmg = first_hero_damage_by_round(fury_base);
    const auto fury_1001_dmg = first_hero_damage_by_round(fury_1001);
    bool fury_ok = fury_base_dmg[1] > 0;
    const std::array<int, 8> fury_pct = {0, 100, 110, 120, 130, 140, 140, 140};
    for (size_t round = 1; round < 8; ++round) {
      if (fury_base_dmg[round] == 0) {
        fury_ok = false;
        break;
      }
      const int64_t expected =
          static_cast<int64_t>(fury_base_dmg[round]) * fury_pct[round] / 100;
      if (fury_1001_dmg[round] < static_cast<uint32_t>(expected - 2) ||
          fury_1001_dmg[round] > static_cast<uint32_t>(expected + 2)) {
        fury_ok = false;
      }
    }
    expect(fury_ok,
           "1001 愈战愈勇 adds +10% damage per round up to four stacks");

    // 1002 涅槃重生: one full-HP revive.
    bool revive_1002_ok = false;
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1, 1, 1, 0);
      hero.skill_slots[6] = 1002;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000, 1000000, 1000, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 5301, 0, 0, &skill_catalog);
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.revived && e.skill_id == 1002 && e.actor == 0 && e.heal == 1000) {
          revive_1002_ok = true;
        }
      }
    }
    expect(revive_1002_ok,
           "1002 涅槃重生 revives once at 100% HP");

    // 1007/1009 attack auras and 1010 HP aura.
    auto round1_hero_damage = [](const pkq::BattleResult& result) {
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 0 && e.action_id == 21 && e.damage > 0) {
          return e.damage;
        }
      }
      return uint32_t{0};
    };
    auto mean_round1_damage = [&](uint16_t passive) {
      uint64_t total = 0;
      uint32_t samples = 0;
      for (uint32_t seed = 6400; seed < 6528; ++seed) {
        total += round1_hero_damage(run_no_skill_battle(
            passive, 10000, 100000, 1000000, seed));
        ++samples;
      }
      return total / samples;
    };
    const uint64_t aura_base = mean_round1_damage(0);
    const uint64_t aura_1007 = mean_round1_damage(1007);
    const uint64_t aura_1009 = mean_round1_damage(1009);
    const pkq::BattleResult hp_base =
        run_no_skill_battle(0, 10000, 1, 20000, 5402);
    const pkq::BattleResult hp_1010 =
        run_no_skill_battle(1010, 10000, 1, 20000, 5402);
    expect(aura_base > 0 && aura_1007 > aura_base + 4500 &&
               aura_1007 < aura_base + 8000 &&
               aura_1009 > aura_base + 15000 &&
               aura_1009 < aura_base + 22000 &&
               hp_1010.player_max_hp == hp_base.player_max_hp * 110 / 100,
           "1007/1009 raise team attack by 10/30% and 1010 raises HP by 10%");

    // 17348/27348 凛冬: +100 starting energy and a stacking self damage buff
    // after each ultimate (max 3; +30% or +50% per stack).
    auto winter_damages = [&](uint16_t winter_id) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000000, 1000000, 1000, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 12012;
      hero.skill_slots[6] = winter_id;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(20000000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 5501, 0, 0, &skill_catalog);
      std::vector<std::pair<uint8_t, uint32_t>> ults;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 0 && e.skill_id == 12012 && e.damage > 0) {
          if (ults.empty() || ults.back().first != e.round) {
            ults.emplace_back(e.round, e.damage);
          }
        }
      }
      return ults;
    };
    const auto winter_17348 = winter_damages(17348);
    const auto winter_27348 = winter_damages(27348);
    auto winter_ok = [](const std::vector<std::pair<uint8_t, uint32_t>>& ults,
                        uint32_t pct) {
      if (ults.size() < 2 || ults[0].second == 0) return false;
      const int64_t expected =
          static_cast<int64_t>(ults[0].second) * (100 + pct) / 100;
      return ults[1].second >= static_cast<uint32_t>(expected - 2) &&
             ults[1].second <= static_cast<uint32_t>(expected + 2);
    };
    expect(winter_ok(winter_17348, 30) && winter_ok(winter_27348, 50),
           "17348/27348 凛冬 stack +30%/+50% damage after each ultimate");
  }

  // M46c-10: 37259 lunar stance (full-moon skip/protect, new-moon AOE).
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 37259;
      player.Add(hero);
      player.Add(actor_of(1000, 1, 1, 2, 0));
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor bomber = actor_of(1000000000, 3000, 50, -1, 1);
      bomber.skill_slots[0] = 15041;
      enemy.Add(bomber);
      enemy.Add(actor_of(1000000000, 1, 1, -2, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3001, 0, 0, &skill_catalog);
      bool round1_no_attack = true;
      bool ally_guarded_round1 = false;
      bool round2_aoe_1 = false;
      bool round2_aoe_2 = false;
      bool ally_died_round2 = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 0 && e.actor_slot == 1 &&
            e.damage > 0) {
          round1_no_attack = false;
        }
        if (e.round == 1 && e.actor == 1 && e.skill_id == 15041 &&
            e.target_slot == 2 && e.damage == 999 && e.hp_left == 1 &&
            !e.lethal) {
          ally_guarded_round1 = true;
        }
        if (e.round == 2 && e.actor == 0 && e.skill_id == 12011 &&
            e.damage == 1000) {
          if (e.target_slot == -1) round2_aoe_1 = true;
          if (e.target_slot == -2) round2_aoe_2 = true;
        }
        if (e.round == 2 && e.actor == 1 && e.skill_id == 15041 &&
            e.target_slot == 2 && e.lethal && e.hp_left == 0) {
          ally_died_round2 = true;
        }
      }
      expect(round1_no_attack && ally_guarded_round1 && round2_aoe_1 &&
                 round2_aoe_2 && ally_died_round2,
             "37259 full moon skips attack and guards an ally until new moon");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
      hero.skill_slots[6] = 37259;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
      enemy.Add(actor_of(1000000000, 1, 1, -2, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3002, 0, 0, &skill_catalog);
      bool round1_no_attack = true;
      bool round2_basic_all = false;
      bool hit_1 = false;
      bool hit_2 = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 0 && e.damage > 0) {
          round1_no_attack = false;
        }
        if (e.round == 2 && e.actor == 0 && e.action_id == 21 &&
            e.skill_id == 0 && e.damage > 0) {
          if (e.target_slot == -1) hit_1 = true;
          if (e.target_slot == -2) hit_2 = true;
          if (hit_1 && hit_2) round2_basic_all = true;
        }
      }
      expect(round1_no_attack && round2_basic_all,
             "37259 new moon makes a basic attack hit every living enemy");
    }
  }

  // M46c-11: life-link cascade on DoT, pre-action marks, reflection.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 12011;
      hero.skill_slots[6] = 27254;
      hero.skill_slots[7] = 27256;
      hero.skill_slots[8] = 37237;
      hero.skill_slots[9] = 47238;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
      enemy.Add(actor_of(1000000000, 1, 1, -2, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3101, 0, 0, &skill_catalog);
      bool burn_4000 = false;
      bool link_pair = false;
      for (const pkq::BattleLogEntry& burn : result.log) {
        if (burn.round != 1 || burn.actor != 0 || burn.skill_id != 47238 ||
            burn.damage != 4000) {
          continue;
        }
        burn_4000 = true;
        for (const pkq::BattleLogEntry& cascade : result.log) {
          if (cascade.round == 1 && cascade.actor == 0 &&
              cascade.skill_id == 27254 && cascade.damage == 4000 &&
              cascade.target_slot != burn.target_slot) {
            link_pair = true;
          }
        }
      }
      expect(burn_4000 && link_pair,
             "life link cascades from round-end sun scorch DoT ticks");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 12011;
      hero.skill_slots[6] = 27254;
      hero.skill_slots[7] = 27256;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor marked = actor_of(1000000000, 1, 1, -1, 1);
      pkq::BattleBuff mark;
      mark.buff_id = 38064;
      mark.is_debuff = true;
      mark.mark_attack_percent_per_stack = 260;
      mark.source_attack = 1000;
      mark.source_slot = 1;
      mark.stacks = 1;
      mark.max_stacks = 1;
      marked.buffs.push_back(mark);
      enemy.Add(marked);
      enemy.Add(actor_of(1000000000, 1, 1, -2, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3102, 0, 0, &skill_catalog);
      bool tick_2600 = false;
      bool cascade_2600 = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.skill_id == 38064 && e.target_slot == -1 &&
            e.damage == 2600) {
          tick_2600 = true;
        }
        if (e.round == 1 && e.skill_id == 27254 && e.target_slot == -2 &&
            e.damage == 2600) {
          cascade_2600 = true;
        }
      }
      expect(tick_2600 && cascade_2600,
             "life link cascades from pre-action mark ticks");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
      hero.anger = 100;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 12011;
      hero.skill_slots[6] = 27254;
      hero.skill_slots[7] = 27256;
      pkq::BattleBuff reflect;
      reflect.buff_id = 27235;
      reflect.is_permanent = true;
      reflect.reflect_percent = 5000;
      hero.buffs.push_back(reflect);
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor caster = actor_of(1000000000, 1000, 1, -1, 1);
      caster.skill_slots[0] = 12011;
      enemy.Add(caster);
      enemy.Add(actor_of(1000000000, 1000, 1, -2, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3103, 0, 0, &skill_catalog);
      std::vector<std::pair<int8_t, uint64_t>> reflects;
      std::vector<std::pair<int8_t, uint64_t>> cascades;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round != 1) continue;
        if (e.skill_id == 27235 && e.damage > 0) {
          reflects.emplace_back(e.target_slot, e.damage);
        }
        if (e.skill_id == 27254 && e.damage > 0) {
          cascades.emplace_back(e.target_slot, e.damage);
        }
      }
      bool found_forward = false;
      bool found_backward = false;
      for (const auto& [slot, damage] : reflects) {
        if (slot == -1) {
          for (const auto& [cslot, cdamage] : cascades) {
            if (cslot == -2 && cdamage == damage) found_forward = true;
          }
        }
        if (slot == -2) {
          for (const auto& [cslot, cdamage] : cascades) {
            if (cslot == -1 && cdamage == damage) found_backward = true;
          }
        }
      }
      const bool both_directions = found_forward && found_backward;
      expect(both_directions,
             "life link cascades from both skill and basic reflection damage");
    }
  }

  // M46c-12: 17337/27337 clone I copy enemy appearance and active skills.
  {
    const pkq::SkillCatalog skill_catalog;
    auto clone_level = [](uint16_t base, std::initializer_list<uint16_t> extra) {
      pkq::BattleActor actor;
      size_t slot = 6;
      actor.skill_slots[slot++] = base;
      for (uint16_t id : extra) actor.skill_slots[slot++] = id;
      return pkq::ResolveCloneAdvanceLevel(actor);
    };
    expect(clone_level(17337, {}) == 5 &&
               clone_level(17337, {17338}) == 10 &&
               clone_level(17337, {17333}) == 15 &&
               clone_level(17337, {17334}) == 20 &&
               clone_level(17337, {17335}) == 25 &&
               clone_level(17337, {17336}) == 30 &&
               clone_level(27337, {}) == 5 &&
               clone_level(27337, {27338}) == 10 &&
               clone_level(27337, {27336}) == 30,
           "clone II-VI upgrades set copied advance level 10..30");
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero;
      hero.max_hp = 5000;
      hero.hp = 5000;
      hero.attack = 1000;
      hero.speed = 100;
      hero.slot = 1;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[1] = 12011;
      hero.skill_slots[6] = 17337;
      hero.skill_slots[7] = 17338;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor source;
      source.max_hp = 1000000000;
      source.hp = 1000000000;
      source.attack = 1;
      source.speed = 1;
      source.slot = -1;
      source.skill_slots[0] = 15041;
      enemy.Add(source);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3201, 0, 0, &skill_catalog);
      bool copied_skill = false;
      bool original_skill = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round != 1 || e.actor != 0) continue;
        if (e.skill_id == 15041 && e.damage == 700) copied_skill = true;
        if (e.skill_id == 12011) original_skill = true;
      }
      expect(copied_skill && !original_skill,
             "17337 clone I replaces active skills with the copied enemy's");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero;
      hero.max_hp = 5000;
      hero.hp = 5000;
      hero.attack = 1000;
      hero.speed = 100;
      hero.slot = 1;
      hero.skill_slots[0] = 15041;
      hero.skill_slots[6] = 27337;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor source;
      source.max_hp = 1000000000;
      source.hp = 1000000000;
      source.attack = 1;
      source.speed = 1;
      source.slot = -1;
      source.skill_slots[0] = 12011;
      enemy.Add(source);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3202, 0, 0, &skill_catalog);
      bool copied_skill = false;
      bool original_skill = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round != 1 || e.actor != 0) continue;
        if (e.skill_id == 12011 && e.damage == 1000) copied_skill = true;
        if (e.skill_id == 15041) original_skill = true;
      }
      expect(copied_skill && !original_skill,
             "27337 clone I copies the enemy's active skills for flash form");
    }
  }

  // M46c-13: 38014/38015 Necrozma ultimate moon/day forms.
  {
    const pkq::SkillCatalog skill_catalog;
    {
      pkq::BattleActor blessed;
      blessed.max_hp = 5000;
      blessed.hp = 5000;
      blessed.necrozma_blessed = true;
      const pkq::StatsResolver resolver;
      const pkq::StatsResolver::DamageResult applied =
          resolver.ApplyDamage(blessed, 99999);
      expect(blessed.hp == 1 && !applied.lethal &&
                 applied.hp_loss == 4999,
             "38014 blessed units are clamped to 1 HP on lethal damage");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero;
      hero.max_hp = 5000;
      hero.hp = 5000;
      hero.attack = 1000;
      hero.speed = 100;
      hero.slot = 1;
      hero.skill_slots[6] = 38014;
      hero.skill_slots[7] = 38015;
      player.Add(hero);
      pkq::BattleActor ally;
      ally.max_hp = 1000;
      ally.hp = 1000;
      ally.attack = 1;
      ally.speed = 1;
      ally.slot = 2;
      player.Add(ally);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor target;
      target.max_hp = 100000;
      target.hp = 100000;
      target.attack = 1000;
      target.speed = 50;
      target.slot = -1;
      enemy.Add(target);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3301, 0, 0, &skill_catalog);
      bool round1_no_day_summon = true;
      bool switch_heal = false;
      bool day_summon = false;
      bool mark_tick = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.skill_id == 38015 && e.damage > 0) {
          round1_no_day_summon = false;
        }
        if (e.round == 2 && e.actor == 0 && e.actor_slot == 1 &&
            e.target_slot == 1 && e.skill_id == 38014 && e.heal == 250) {
          switch_heal = true;
        }
        if (e.round == 2 && e.actor == 0 && e.actor_slot == 1 &&
            e.target_slot == -1 && e.skill_id == 38015 &&
            e.damage == 10000) {
          day_summon = true;
        }
        if (e.round == 2 && e.actor == 0 && e.actor_slot == 1 &&
            e.target_slot == -1 && e.skill_id == 38015 &&
            e.damage == 16000) {
          mark_tick = true;
        }
      }
      expect(round1_no_day_summon && switch_heal && day_summon && mark_tick,
             "38014/38015 switch to day, heal blessed allies, summon sun and tick marks");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero;
      hero.max_hp = 5000;
      hero.hp = 5000;
      hero.attack = 1000;
      hero.speed = 100;
      hero.slot = 1;
      hero.skill_slots[0] = 12011;
      hero.skill_slots[6] = 38014;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor marked;
      marked.max_hp = 1000000000;
      marked.hp = 1000000000;
      marked.attack = 1;
      marked.speed = 1;
      marked.slot = -1;
      pkq::BattleBuff sun_mark;
      sun_mark.buff_id = 38015;
      sun_mark.is_debuff = true;
      sun_mark.is_permanent = true;
      sun_mark.stacks = 3;
      sun_mark.max_stacks = 20;
      sun_mark.mark_attack_percent_per_stack = 800;
      sun_mark.source_attack = 1000;
      sun_mark.source_slot = 1;
      marked.buffs.push_back(sun_mark);
      enemy.Add(marked);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3302, 0, 0, &skill_catalog);
      bool round1_1000 = false;
      bool round2_1240 = false;
      bool consumed_mark = true;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 0 && e.skill_id == 12011 &&
            e.damage == 1000) {
          round1_1000 = true;
        }
        if (e.round == 2 && e.actor == 0 && e.skill_id == 12011 &&
            e.damage == 1240) {
          round2_1240 = true;
        }
        if (e.skill_id == 38015 && e.damage > 0) consumed_mark = false;
      }
      expect(round1_1000 && round2_1240 && consumed_mark,
             "38014 moon hits consume sun marks into permanent 8%-per-stack resistance down");
    }
  }

  // M46c-14: 38073-38075 flame space duel engine.
  {
    const pkq::SkillCatalog skill_catalog;
    expect(pkq::FlameExecuteChanceBp(1) == 100 &&
               pkq::FlameExecuteChanceBp(10) == 100 &&
               pkq::FlameExecuteChanceBp(11) == 200 &&
               pkq::FlameExecuteChanceBp(21) == 300 &&
               pkq::FlameExecuteChanceBp(991) == 10000,
           "38074 execute chance starts at 1% and grows 1% per 10 attacks");
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
      hero.skill_slots[6] = 38073;
      hero.skill_slots[7] = 38074;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3401, 0, 0, &skill_catalog);
      int hero_duel_hits = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 0 && e.skill_id == 38073 &&
            e.damage > 0) {
          ++hero_duel_hits;
        }
      }
      int chase_hits = hero_duel_hits - 15;
      bool explosion_ok = false;
      if (chase_hits > 0) {
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.round == 1 && e.actor == 0 && e.skill_id == 38074 &&
              e.target_slot == -1 &&
              e.damage == static_cast<uint32_t>(1000 * chase_hits)) {
            explosion_ok = true;
          }
        }
      }
      expect(hero_duel_hits >= 15 && chase_hits > 0 && explosion_ok,
             "38073 duel gives 35% guaranteed-crit follow-ups and 38074 AOE scales with chase count");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
      hero.skill_slots[6] = 38073;
      hero.skill_slots[7] = 38074;
      hero.flame_hits = 990;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3402, 0, 0, &skill_catalog);
      bool executed = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 0 && e.skill_id == 38073 &&
            e.damage >= 999999000 && e.lethal) {
          executed = true;
        }
      }
      expect(executed,
             "38074 guaranteed execute kills a high-HP target on the next duel hit");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
      hero.hp = 3000;
      hero.skill_slots[6] = 38073;
      hero.skill_slots[7] = 38074;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(2000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3403, 0, 0, &skill_catalog);
      bool enemy_hit_hero = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 1 && e.skill_id == 38073 &&
            e.damage > 0) {
          enemy_hit_hero = true;
        }
      }
      expect(result.win && enemy_hit_hero && result.player_hp_left == 3000,
             "38074 restores the pre-duel HP after a surviving duel");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
      hero.skill_slots[6] = 38073;
      hero.skill_slots[7] = 38075;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3404, 0, 0, &skill_catalog);
      bool round1_one = false;
      bool round2_two = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 0 && e.skill_id == 38073 && e.damage > 0) {
          if (e.round == 1 && e.damage == 1) round1_one = true;
          if (e.round == 2 && e.damage == 2) round2_two = true;
        }
      }
      expect(round1_one && round2_two,
             "38075 ghost mark amplifies a surviving duel target's damage taken by 100%");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
      hero.hp = 3000;
      hero.skill_slots[6] = 38073;
      hero.skill_slots[7] = 38074;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1500, 1, 1, -1, 1));
      enemy.Add(actor_of(1500, 1, 1, -2, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3405, 0, 0, &skill_catalog);
      bool hit_1 = false;
      bool hit_2 = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 0 && e.skill_id == 38073 &&
            e.damage > 0) {
          if (e.target_slot == -1) hit_1 = true;
          if (e.target_slot == -2) hit_2 = true;
        }
      }
      expect(result.win && hit_1 && hit_2,
             "38074 chains an immediate second duel after winning the first");
    }
  }

  // M46c-15: 38013 star core, 38075 ghost bomb and curse.
  {
    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
      hero.skill_slots[6] = 38013;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 12000, 50, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3501, 0, 0, &skill_catalog);
      bool revived_5000 = false;
      bool reduced_hit = false;
      bool evolved_heal = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 0 && e.skill_id == 38013 &&
            e.revived && e.heal == 5000 && e.hp_left == 5000) {
          revived_5000 = true;
        }
        if (e.round == 2 && e.actor == 1 && e.target_slot == 1 &&
            e.damage > 0 && e.damage < 5000 && e.hp_left > 0) {
          reduced_hit = true;
        }
        if (e.round == 2 && e.actor == 0 && e.skill_id == 38013 &&
            e.heal > 0 && e.hp_left == 5000) {
          evolved_heal = true;
        }
      }
      expect(revived_5000 && reduced_hit && evolved_heal,
             "38013 revives at full HP with 70% damage reduction then re-evolves after one round");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(1000, 1000, 100, 1, 0);
      hero.skill_slots[6] = 38073;
      hero.skill_slots[7] = 38075;
      pkq::BattleBuff dot;
      dot.buff_id = 9999;
      dot.is_debuff = true;
      dot.is_permanent = true;
      dot.dot_percent_per_turn = 100;
      hero.buffs.push_back(dot);
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(5000, 1, 1, -1, 1));
      enemy.Add(actor_of(5000, 1, 1, -2, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3502, 0, 0, &skill_catalog);
      bool bomb_4000 = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.skill_id == 38075 && e.actor == 0 && e.damage == 4000) {
          bomb_4000 = true;
        }
      }
      expect(bomb_4000,
             "38075 ghost servant releases a 400% ghost bomb when Dezai dies");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(100, 1, 100, 1, 0);
      hero.skill_slots[6] = 38075;
      player.Add(hero);
      player.Add(actor_of(5000, 1, 1, 2, 0));
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1000, 80, -1, 1));
      enemy.Add(actor_of(5000, 1, 1, -2, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3503, 0, 0, &skill_catalog);
      bool cursed_attacks_ally = false;
      bool cursed_hits_player = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 2 && e.actor == 1 && e.actor_slot == -1 &&
            e.damage > 0) {
          if (e.target_slot == -2) cursed_attacks_ally = true;
          if (e.target_slot == 2) cursed_hits_player = true;
        }
      }
      expect(cursed_attacks_ally && !cursed_hits_player,
             "38075 killer is cursed for two rounds and only attacks its own ally");
    }
  }

  // M46c-16: 38016/38018 究极之光, 38017 神之领域 and 38074 5% ignore
  // invulnerability against 神宠.
  {
    const pkq::GeneratedSkillEffect* light16 =
        pkq::FindGeneratedSkill(38016);
    const pkq::GeneratedSkillEffect* light18 =
        pkq::FindGeneratedSkill(38018);
    const pkq::GeneratedSkillEffect* domain =
        pkq::FindGeneratedSkill(38017);
    expect(light16 != nullptr && light18 != nullptr &&
               light16->primary_family == pkq::SkillFamily::kDamageSingle &&
               light18->primary_family == pkq::SkillFamily::kDamageSingle &&
               light16->ratio_bp == 30000 && light18->ratio_bp == 30000 &&
               (light16->condition_mask & pkq::kSkillConditionMask_State) != 0 &&
               (light18->condition_mask & pkq::kSkillConditionMask_State) != 0,
           "38016/38018 holy light carry 300% state-gated single-target metadata");
    expect(domain != nullptr &&
               (domain->tag_mask & pkq::kSkillTagMask_Passive) != 0,
           "38017 divine domain exists as passive metadata");

    pkq::GerProto divine_proto;
    divine_proto.type_id = 38010;
    divine_proto.name = "Ultra Necrozma";
    divine_proto.attack = 1000;
    divine_proto.hp = 5000;
    divine_proto.is_divine = true;
    const pkq::BattleActor divine_actor = pkq::MakeActor(divine_proto, 1);
    pkq::GerProto normal_proto;
    normal_proto.type_id = 2010;
    normal_proto.attack = 100;
    normal_proto.hp = 500;
    const pkq::BattleActor normal_actor = pkq::MakeActor(normal_proto, 1);
    expect(divine_actor.is_divine && !normal_actor.is_divine,
           "MakeActor carries the supergeneral 神宠 marker");

    const pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    {
      // Clone I must skip a super/神宠 enemy because no eligible target exists.
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 100, 100, 1, 0);
      hero.skill_slots[0] = 15041;
      hero.skill_slots[6] = 27337;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor divine = actor_of(1000000000, 1, 1, -1, 1);
      divine.is_divine = true;
      divine.skill_slots[0] = 12011;
      enemy.Add(divine);
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3610, 0, 0, &skill_catalog);
      bool copied = false;
      bool used_own = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor != 0) continue;
        if (e.skill_id == 12011 && e.damage > 0) copied = true;
        if (e.skill_id == 15041 && e.damage > 0) used_own = true;
      }
      expect(!copied && used_own,
             "27337 clone I excludes 神宠 targets and keeps its own skills");
    }
    {
      // Without moon/day state the 38016 skill is unavailable and basic
      // attacks take over.
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 38016;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3611, 0, 0, &skill_catalog);
      bool used_light = false;
      bool used_basic = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor != 0 || e.damage == 0) continue;
        if (e.skill_id == 38016) used_light = true;
        if (e.skill_id == 0) used_basic = true;
      }
      expect(!used_light && used_basic,
             "38016 holy light is unavailable without moon/day state");
    }
    {
      // Moon form enables 38016; day form enables 38018. The false-positive
      // stat-buff family bits must not inflate the 300% damage.
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 38016;
      hero.skill_slots[6] = 38014;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3612, 0, 0, &skill_catalog);
      bool moon_3000 = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.round == 1 && e.actor == 0 && e.skill_id == 38016 &&
            e.damage == 3000) {
          moon_3000 = true;
        }
      }
      expect(moon_3000,
             "38016 holy light deals 300% single-target damage in moon state");
    }
    {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
      hero.skill_slots[0] = 38018;
      hero.skill_slots[6] = 38014;
      hero.skill_slots[7] = 38015;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      enemy.Add(actor_of(1000000000, 1, 1, -1, 1));
      const pkq::BattleResult result =
          pkq::ResolveTeamBattle(player, enemy, 3613, 0, 0, &skill_catalog);
      bool moon_3000 = false;
      bool day_3000 = false;
      bool early_inflated = false;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor != 0 || e.skill_id != 38018) continue;
        if (e.round == 1 && e.damage == 3000) moon_3000 = true;
        if (e.round == 2 && e.damage == 3000) day_3000 = true;
        // Later rounds legitimately scale from moon-form permanent
        // resistance-down marks; only the first two actions prove there is
        // no leaked +300% self attack buff.
        if (e.round <= 2 && e.damage > 3000) early_inflated = true;
      }
      expect(moon_3000 && day_3000 && !early_inflated,
             "38018 holy light deals 300% in day state without stat-buff leakage");
    }
    {
      // 38017 blocks hostile control and stat debuffs from non-divine sources.
      auto make_teams = [&](bool divine_source) {
        pkq::BattleTeam allies;
        allies.camp = 0;
        pkq::BattleActor caster = actor_of(5000, 100, 100, 1, 0);
        caster.is_divine = divine_source;
        allies.Add(caster);
        pkq::BattleTeam enemies;
        enemies.camp = 1;
        pkq::BattleActor target = actor_of(5000, 100, 100, -1, 1);
        target.divine_domain = true;
        enemies.Add(target);
        return std::make_pair(allies, enemies);
      };
      pkq::SkillDef control;
      control.id = 17203;
      control.primary_family = pkq::SkillFamily::kControl;
      control.family_mask = pkq::kSkillFamilyMask_Control;
      control.target_shape = pkq::SkillTargetShape::kSingle;
      control.duration = 1;
      pkq::SkillDef stat_down;
      stat_down.id = 17253;
      stat_down.primary_family = pkq::SkillFamily::kStatDebuff;
      stat_down.family_mask = pkq::kSkillFamilyMask_StatDebuff;
      stat_down.target_shape = pkq::SkillTargetShape::kSingle;
      stat_down.percent_bp = 1500;
      stat_down.duration = 2;
      auto [allies0, enemies0] = make_teams(false);
      std::mt19937_64 rng0(3620);
      const pkq::SkillCastResult blocked_control =
          pkq::CastSkill(control, allies0.members[0], allies0, enemies0, rng0, 1);
      const bool no_stun = enemies0.members[0].buffs.empty();
      const pkq::SkillCastResult blocked_down =
          pkq::CastSkill(stat_down, allies0.members[0], allies0, enemies0, rng0, 1);
      const bool no_debuff = enemies0.members[0].buffs.empty();
      auto [allies1, enemies1] = make_teams(true);
      std::mt19937_64 rng1(3621);
      pkq::CastSkill(control, allies1.members[0], allies1, enemies1, rng1, 1);
      const bool divine_stun =
          !enemies1.members[0].buffs.empty() &&
          enemies1.members[0].buffs.front().is_stun;
      enemies1.members[0].buffs.clear();
      pkq::CastSkill(stat_down, allies1.members[0], allies1, enemies1, rng1, 1);
      const bool divine_debuff =
          !enemies1.members[0].buffs.empty() &&
          enemies1.members[0].buffs.front().is_debuff;
      expect(blocked_control.cast && blocked_down.cast && no_stun && no_debuff &&
                 divine_stun && divine_debuff,
             "38017 blocks non-divine control/stat debuffs but allows divine sources");

      pkq::BattleActor mark_target = actor_of(5000, 100, 100, -1, 1);
      mark_target.divine_domain = true;
      pkq::BattleActor non_divine = actor_of(5000, 100, 100, 1, 0);
      pkq::AddSunMark(mark_target, non_divine, 1);
      const bool blocked_mark = mark_target.buffs.empty();
      pkq::BattleActor divine_owner = actor_of(5000, 100, 100, 1, 0);
      divine_owner.is_divine = true;
      pkq::AddSunMark(mark_target, divine_owner, 1);
      const bool allowed_mark = mark_target.buffs.size() == 1 &&
                                mark_target.buffs[0].buff_id == 38015;
      expect(blocked_mark && allowed_mark,
             "38017 blocks non-divine sun marks but allows divine marks");
    }
    {
      // 38017 installed from slot 6 stops a non-divine enemy's control skill.
      int without_stun_loss = 0;
      bool with_never_stunned = true;
      for (uint64_t seed = 3622; seed < 3642; ++seed) {
        for (int installed = 0; installed < 2; ++installed) {
          pkq::BattleTeam player;
          player.camp = 0;
          pkq::BattleActor hero = actor_of(1000000000, 1, 100, 1, 0);
          hero.is_divine = true;
          if (installed != 0) hero.skill_slots[6] = 38017;
          player.Add(hero);
          pkq::BattleTeam enemy;
          enemy.camp = 1;
          pkq::BattleActor caster = actor_of(1000000000, 1, 50, -1, 1);
          caster.skill_slots[0] = 17203;
          enemy.Add(caster);
          const pkq::BattleResult result = pkq::ResolveTeamBattle(
              player, enemy, seed, 0, 0, &skill_catalog);
          int hero_actions = 0;
          for (const pkq::BattleLogEntry& e : result.log) {
            if (e.actor == 0 && e.damage > 0) ++hero_actions;
          }
          if (installed == 0 && hero_actions < 30) ++without_stun_loss;
          if (installed != 0 && hero_actions != 30) with_never_stunned = false;
        }
      }
      expect(without_stun_loss > 0 && with_never_stunned,
             "38017 passive blocks non-divine control across the seeded baseline");
    }
    {
      // 38074: per-action 5% ignores invulnerability only against 神宠.
      int divine_success = 0;
      int divine_fail = 0;
      for (uint64_t seed = 3701; seed < 3761; ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
        hero.skill_slots[6] = 38074;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        pkq::BattleActor target = actor_of(10000, 1, 1, -1, 1);
        target.is_divine = true;
        pkq::BattleBuff invulnerable;
        invulnerable.buff_id = 17213;
        invulnerable.is_permanent = true;
        invulnerable.damage_taken_percent = -100;
        target.buffs.push_back(invulnerable);
        enemy.Add(target);
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        bool breakthrough = false;
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.actor == 0 && e.damage > 0) breakthrough = true;
        }
        if (breakthrough) {
          ++divine_success;
        } else {
          ++divine_fail;
        }
      }
      bool non_divine_never = true;
      for (uint64_t seed = 3701; seed < 3741; ++seed) {
        pkq::BattleTeam player;
        player.camp = 0;
        pkq::BattleActor hero = actor_of(5000, 1000, 100, 1, 0);
        hero.skill_slots[6] = 38074;
        player.Add(hero);
        pkq::BattleTeam enemy;
        enemy.camp = 1;
        pkq::BattleActor target = actor_of(10000, 1, 1, -1, 1);
        pkq::BattleBuff invulnerable;
        invulnerable.buff_id = 17213;
        invulnerable.is_permanent = true;
        invulnerable.damage_taken_percent = -100;
        target.buffs.push_back(invulnerable);
        enemy.Add(target);
        const pkq::BattleResult result =
            pkq::ResolveTeamBattle(player, enemy, seed, 0, 0, &skill_catalog);
        for (const pkq::BattleLogEntry& e : result.log) {
          if (e.actor == 0 && e.damage > 0) non_divine_never = false;
        }
      }
      expect(divine_success > 0 && divine_fail > 0 && non_divine_never,
             "38074 5% action ignore-invulnerability works on 神宠 only");
    }
  }

  // Chapter dungeon tables write `ID = "30001"` (spaces around the '=') and wrap
  // the rows in `<Dungeons>`: both used to leave the attribute names empty and
  // make the container parse as a row.
  const auto dungeon_rows = pkq::ParseXmlRows(
      "<Dungeons>\n<Dungeon ID = \"30001\" Name = \"阿柏蛇\" dungeon_icon = \"22125\"/>"
      "\n</Dungeons>",
      "Dungeon");
  expect(dungeon_rows.size() == 1 && dungeon_rows[0].Get("ID") != nullptr &&
             *dungeon_rows[0].Get("ID") == "30001" &&
             dungeon_rows[0].Get("dungeon_icon") != nullptr &&
             *dungeon_rows[0].Get("dungeon_icon") == "22125",
         "xml rows survive spaces around '=' and the container tag");

  const auto decoded_xb = pkq::DecodeXb(std::vector<uint8_t>{0x62, 0x52, 0x26, 0x77});
  expect(decoded_xb.size() == 4 && decoded_xb[0] == '<', "xb decode nibble swap + xor");

  // M46l: 神之领域 variants and 全神贯注 dodge auras.
  {
    pkq::SkillCatalog skill_catalog;
    const uint16_t domain_ids[] = {38017, 38026, 38036, 38047, 38057,
                                   38066, 38076, 38086, 38096};
    bool all_domain_meta = true;
    for (uint16_t id : domain_ids) {
      const pkq::SkillDef* def = skill_catalog.Find(id);
      if (def == nullptr || !def->HasTag(pkq::kSkillTagMask_Passive)) {
        all_domain_meta = false;
      }
    }
    expect(all_domain_meta, "all nine 神之领域 ids carry passive metadata");

    bool all_domain_block = true;
    for (uint16_t id : domain_ids) {
      pkq::BattleTeam player;
      player.camp = 0;
      pkq::BattleActor hero;
      hero.max_hp = 1000000000;
      hero.hp = hero.max_hp;
      hero.attack = 1;
      hero.speed = 100;
      hero.slot = 1;
      hero.camp = 0;
      hero.is_divine = true;
      hero.skill_slots[6] = id;
      player.Add(hero);
      pkq::BattleTeam enemy;
      enemy.camp = 1;
      pkq::BattleActor caster;
      caster.max_hp = 1000000000;
      caster.hp = caster.max_hp;
      caster.attack = 1;
      caster.speed = 50;
      caster.slot = -1;
      caster.camp = 1;
      caster.skill_slots[0] = 17203;
      enemy.Add(caster);
      const pkq::BattleResult result = pkq::ResolveTeamBattle(
          player, enemy, 3622, 0, 0, &skill_catalog);
      int hero_actions = 0;
      for (const pkq::BattleLogEntry& e : result.log) {
        if (e.actor == 0 && e.damage > 0) ++hero_actions;
      }
      if (hero_actions != 30) all_domain_block = false;
    }
    expect(all_domain_block,
           "each 神之领域 variant blocks non-divine control across the seeded baseline");

    auto make_dodge_team = [](uint8_t dodge_holder, uint16_t skill_id) {
      pkq::BattleTeam team;
      team.camp = 0;
      pkq::BattleActor holder;
      holder.max_hp = 1000;
      holder.hp = 1000;
      holder.attack = 10;
      holder.speed = 10;
      holder.slot = 1;
      holder.camp = 0;
      holder.skill_slots[6] = skill_id;
      team.Add(holder);
      pkq::BattleActor ally;
      ally.max_hp = 1000;
      ally.hp = 1000;
      ally.attack = 10;
      ally.speed = 10;
      ally.slot = 2;
      ally.camp = 0;
      ally.dodge_bp = dodge_holder;
      team.Add(ally);
      pkq::BattleActor divine;
      divine.max_hp = 1000;
      divine.hp = 1000;
      divine.attack = 10;
      divine.speed = 10;
      divine.slot = 3;
      divine.camp = 0;
      divine.is_divine = true;
      divine.dodge_bp = 50;
      team.Add(divine);
      return team;
    };
    const uint16_t dodge_ids[] = {5008, 5016, 6008, 6015};
    const int dodge_values[] = {200, 100, 300, 200};
    bool all_dodge_meta = true;
    bool all_dodge_applied = true;
    for (size_t i = 0; i < 4; ++i) {
      const pkq::SkillDef* def = skill_catalog.Find(dodge_ids[i]);
      if (def == nullptr ||
          (def->stat_mask & pkq::kSkillStatMask_Dodge) == 0 ||
          def->flat_value != dodge_values[i] ||
          def->primary_family != pkq::SkillFamily::kAura) {
        all_dodge_meta = false;
        continue;
      }
      pkq::SkillDef aura = *def;
      aura.family_mask = pkq::kSkillFamilyMask_StatBuff;
      pkq::BattleTeam team = make_dodge_team(100, dodge_ids[i]);
      pkq::BattleTeam dummy;
      dummy.camp = 1;
      pkq::BattleActor foe;
      foe.max_hp = 1000;
      foe.hp = 1000;
      foe.attack = 10;
      foe.speed = 10;
      foe.slot = -1;
      foe.camp = 1;
      dummy.Add(foe);
      std::mt19937_64 rng(3630 + i);
      pkq::CastSkill(aura, team.members[0], team, dummy, rng, 0, nullptr);
      if (team.members[0].dodge_bp != dodge_values[i] ||
          team.members[1].dodge_bp != 100 + dodge_values[i] ||
          team.members[2].dodge_bp != 50) {
        all_dodge_applied = false;
      }
    }
    expect(all_dodge_meta && all_dodge_applied,
           "5008/5016/6008/6015 grant team flat dodge but skip 神宠 targets");
  }

  // M46k: armor/magic resist flat mitigation (typed damage only).
  {
    pkq::StatsResolver resolver;
    auto fresh_target = [](uint32_t armor, uint32_t resist) {
      pkq::BattleActor target;
      target.max_hp = 10000;
      target.hp = 10000;
      target.attack = 100;
      target.speed = 100;
      target.slot = 1;
      target.camp = 0;
      if (armor != 0 || resist != 0) {
        pkq::BattleBuff buff;
        buff.buff_id = 91001;
        buff.is_permanent = true;
        buff.armor_flat = static_cast<int32_t>(armor);
        buff.magic_resist_flat = static_cast<int32_t>(resist);
        target.buffs.push_back(buff);
      }
      return target;
    };
    pkq::BattleActor armored = fresh_target(300, 150);
    const auto phys = resolver.ApplyDamage(armored, 1000, false, 6);
    const auto magic = resolver.ApplyDamage(armored, 1000, false, 3);
    const auto special = resolver.ApplyDamage(armored, 1000, false, 0);
    const auto ignored = resolver.ApplyDamage(armored, 1000, true, 6);
    pkq::BattleActor floored = fresh_target(300, 0);
    const auto floor_hit = resolver.ApplyDamage(floored, 100, false, 6);
    expect(phys.hp_loss == 700 && magic.hp_loss == 850 &&
               special.hp_loss == 1000 && ignored.hp_loss == 1000 &&
               floor_hit.hp_loss == 1,
           "armor/magic_resist subtract from typed hits, ignore special/ignore-mitigation and floor at 1");

    pkq::SkillCatalog skill_catalog;
    const pkq::SkillDef* skill_12011 = skill_catalog.Find(12011);
    pkq::BattleTeam player;
    player.camp = 0;
    pkq::BattleActor caster;
    caster.max_hp = 10000;
    caster.hp = 10000;
    caster.attack = 1000;
    caster.speed = 1000;
    caster.slot = 1;
    caster.camp = 0;
    player.Add(caster);
    pkq::BattleTeam enemy;
    enemy.camp = 1;
    enemy.Add(fresh_target(0, 200));
    std::mt19937_64 rng(91002);
    const pkq::SkillCastResult cast =
        skill_12011 == nullptr
            ? pkq::SkillCastResult{}
            : pkq::CastSkill(*skill_12011, player.members[0], player, enemy,
                             rng, 1, nullptr);
    expect(skill_12011 != nullptr && cast.total_damage == 800,
           "active magic skill damage consumes defender magic_resist");

    pkq::BattleTeam combo_team;
    combo_team.camp = 0;
    pkq::BattleActor hero = fresh_target(0, 0);
    hero.medal_combination_ids = {3};
    combo_team.Add(hero);
    pkq::ApplyMedalCombinations(skill_catalog, combo_team);
    const pkq::BattleStats combo_stats =
        resolver.Resolve(combo_team.members[0]);
    const auto combo_hit =
        resolver.ApplyDamage(combo_team.members[0], 2500, false, 6);
    expect(combo_stats.armor == 1000 && combo_hit.hp_loss == 1500,
           "formation 3 armor +1000 now mitigates physical damage");
  }

  // M46m: 38075 curse falls back to normal targeting when no ally is alive.
  {
    pkq::SkillCatalog skill_catalog;
    auto actor_of = [](uint32_t max_hp, uint32_t attack, uint32_t speed,
                       int8_t slot, uint8_t camp) {
      pkq::BattleActor actor;
      actor.max_hp = max_hp;
      actor.hp = max_hp;
      actor.attack = attack;
      actor.speed = speed;
      actor.slot = slot;
      actor.camp = camp;
      return actor;
    };
    pkq::BattleTeam player;
    player.camp = 0;
    pkq::BattleActor cursed_source = actor_of(100, 1, 100, 1, 0);
    cursed_source.skill_slots[6] = 38075;
    player.Add(cursed_source);
    player.Add(actor_of(5000, 1, 1, 2, 0));
    pkq::BattleTeam enemy;
    enemy.camp = 1;
    pkq::BattleActor killer = actor_of(1000000000, 1000, 80, -1, 1);
    enemy.Add(killer);
    const pkq::BattleResult result =
        pkq::ResolveTeamBattle(player, enemy, 3503, 0, 0, &skill_catalog);
    bool cursed_hit_player = false;
    for (const pkq::BattleLogEntry& e : result.log) {
      if (e.round == 2 && e.actor == 1 && e.actor_slot == -1 &&
          e.target_slot == 2 && e.damage > 0) {
        cursed_hit_player = true;
      }
    }
    expect(cursed_hit_player,
           "38075 curse without a living ally falls back to normal targeting");
  }

  // --- HTTP front end, contract measured from the shipped client ------------
  const std::string login_request =
      "GET /&devid=pkqtest001&version=9.7.1&qdevid=abc HTTP/1.1\r\n"
      "Host: 10.0.2.2:12380\r\n"
      "Accept: */*\r\n\r\n";
  pkq::HttpRequest request;
  size_t consumed = 0;
  expect(pkq::ParseHttpRequest(login_request, &request, &consumed), "parse login request");
  expect(request.path == "/", "params appended without '?' still yield path /");
  expect(request.Query("devid") != nullptr && *request.Query("devid") == "pkqtest001",
         "devid query parsed");
  expect(request.Query("qdevid") != nullptr && *request.Query("qdevid") == "abc",
         "qdevid query parsed");

  const std::string select_request = "GET /select?accid=0&serverID=1 HTTP/1.1\r\n\r\n";
  expect(pkq::ParseHttpRequest(select_request, &request, &consumed), "parse select request");
  expect(request.path == "/select", "select path");

  const std::string reply = pkq::BuildLoginReply("acc1", "tok", 12380, "127.0.0.1", 1000);
  // `accounttype` is read with getString() and no fallback by
  // SDKManager.toGetLoginRepost (classes2.dex, SDKManager.java:408).
  for (const char* key : {"\"result\":0", "\"accid\":\"acc1\"", "\"uid\":\"acc1\"",
                          "\"valid_time\":1000", "\"server_list\":\"2,1,1,12380,127.0.0.1\"",
                          "\"accounttype\":\"0\"", "\"login_history\":\"\"", "\"age\":0",
                          "\"login_ticket\":\"tok\""}) {
    expect(reply.find(key) != std::string::npos, key);
  }
  // The version reply must carry `type`: the client calls atoi() on it without a
  // null check, so a reply without that key segfaults it.
  {
    pkq::HttpRequest version_request;
    version_request.path = "/update_new";
    const pkq::HttpResponse version_reply = RouteHttp(version_request, nullptr, 12380, "127.0.0.1");
    expect(version_reply.status == 200, "update_new answered");
    expect(version_reply.body.find("\"type\":\"0\"") != std::string::npos,
           "update_new reply carries type");
  }
  expect(pkq::LooksLikeHttp(std::span<const uint8_t>(
             reinterpret_cast<const uint8_t*>("GET "), 4)),
         "http sniff positive");
  expect(!pkq::LooksLikeHttp(std::vector<uint8_t>{0x00, 0x05, 0x00, 0x27}), "http sniff negative");

  if (failures == 0) std::printf("self-test: all checks passed\n");
  return failures == 0 ? 0 : 1;
}

void PrintUsage(const char* argv0) {
  std::printf(
      "usage: %s [--port N] [--http-ports 80,11010] [--db PATH] [--tables DIR]\n"
      "         [--self-test]\n"
      "  --port        game port; serves both the HTTP login and framed packets\n"
      "  --http-ports  extra HTTP-only ports (resource CDN, account service)\n"
      "  --db          SQLite file (default data/pkq.db)\n"
      "  --tables      decoded .xb directory\n",
      argv0);
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  int port = 12380;
  std::string db_path = "data/pkq.db";
  std::string tables_dir =
      std::string(std::getenv("HOME") == nullptr ? "." : std::getenv("HOME")) +
      "/pi-cwd/20261023/pkq/reverse/work/decoded_xb";
  std::vector<int> http_ports;
  std::string advertise_ip = "127.0.0.1";

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--self-test") return SelfTest();
    if (arg == "--port" && i + 1 < argc) port = std::atoi(argv[++i]);
    else if (arg == "--http-ports" && i + 1 < argc) {
      std::string list = argv[++i];
      size_t start = 0;
      while (start < list.size()) {
        const size_t comma = list.find(',', start);
        const std::string item =
            comma == std::string::npos ? list.substr(start) : list.substr(start, comma - start);
        if (!item.empty()) http_ports.push_back(std::atoi(item.c_str()));
        if (comma == std::string::npos) break;
        start = comma + 1;
      }
    } else if (arg == "--advertise-ip" && i + 1 < argc) advertise_ip = argv[++i];
    else if (arg == "--db" && i + 1 < argc) db_path = argv[++i];
    else if (arg == "--tables" && i + 1 < argc) tables_dir = argv[++i];
    else if (arg == "--help" || arg == "-h") { PrintUsage(argv[0]); return 0; }
  }

  pkq::Catalog catalog;
  if (!catalog.LoadFrom(tables_dir)) {
    std::fprintf(stderr, "cannot load data tables from %s\n", tables_dir.c_str());
    return 1;
  }

  std::filesystem::create_directories(std::filesystem::path(db_path).parent_path());
  pkq::Repository repository;
  if (!repository.Open(db_path)) {
    std::fprintf(stderr, "cannot open database %s\n", db_path.c_str());
    return 1;
  }

  pkq::World world(&catalog, &repository);
  world.Start();

  auto listen_on = [](int listen_port) -> int {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    int reuse = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(static_cast<uint16_t>(listen_port));
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) return -1;
    if (::listen(fd, 16) < 0) return -1;
    return fd;
  };

  auto serve_forever = [&](int listen_fd, bool http_only, const char* label) {
    while (true) {
      sockaddr_in peer{};
      socklen_t peer_len = sizeof(peer);
      const int fd = ::accept(listen_fd, reinterpret_cast<sockaddr*>(&peer), &peer_len);
      if (fd < 0) {
        if (errno == EINTR) continue;
        std::perror("accept");
        return;
      }
      char peer_text[64];
      ::inet_ntop(AF_INET, &peer.sin_addr, peer_text, sizeof(peer_text));
      std::thread(ServeConnection, fd, std::string(peer_text), &world, &repository,
                  static_cast<uint16_t>(port), advertise_ip, http_only)
          .detach();
      (void)label;
    }
  };

  const int game_fd = listen_on(port);
  if (game_fd < 0) {
    std::perror("bind game port");
    return 1;
  }
  std::printf("pkq-server listening on 0.0.0.0:%d (http + framed)  db=%s  tables=%s\n", port,
              db_path.c_str(), tables_dir.c_str());

  for (const int http_port : http_ports) {
    if (http_port == port) continue;
    const int fd = listen_on(http_port);
    if (fd < 0) {
      std::perror("bind http port");
      continue;
    }
    std::printf("pkq-server http listener on 0.0.0.0:%d\n", http_port);
    // These listeners also have to accept framed traffic. The client derives its
    // account URL from TK_SDKManager::getLOGIN_SERVER_URL (which is
    // http://127.0.0.1:12380/) and then dials what it believes to be the game
    // server on that same port; with an HTTP-only listener the frames are eaten
    // and the client logs "socket recv thread start" immediately followed by
    // "socketRecvThread Error: 0 0". ServeConnection already tells the two
    // apart by the first four bytes, so simply stop forbidding frames here.
    std::thread(serve_forever, fd, false, "http").detach();
  }

  serve_forever(game_fd, false, "game");

  world.Stop();
  ::close(game_fd);
  return 0;
}
