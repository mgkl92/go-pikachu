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

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <random>
#include <string>
#include <thread>
#include <chrono>
#include <vector>

#include "pkq/battle.hpp"
#include "pkq/catalog.hpp"
#include "pkq/frame.hpp"
#include "pkq/http_gateway.hpp"
#include "pkq/repository.hpp"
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
  expect(pkq::ResponseCommandFor(0x2796) == 0x2797,
         "cs_role_suggest reply is 0x2797");
  // cs_ger_info is the one known pair the client waits for under a non-adjacent
  // id: request 0x28A1, registered reply 0x28BB.
  expect(pkq::ResponseCommandFor(0x28A1) == 0x28BB, "cs_ger_info reply is 0x28BB");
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
  expect(pkq::ResponseCommandFor(0x5B0B) == 0x5B0C, "cs_plane_equip_info reply is 0x5B0C");
  expect(pkq::ResponseCommandFor(0x5B0D) == 0x5B0E,
         "cs_plane_equip_compose_batch reply is 0x5B0E");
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
