// The two directions use different headers (reversed from libgame.so).
//
//   client -> server: [u16 BE total_len][u8 flag][u16 BE cmd][payload]
//   server -> client: [u32 BE total_len][u8 kind][u16 BE cmd][payload]
//
// The client's recv thread (0x112a744 in libgame.so) reads a 32-bit big-endian
// total length from the first four bytes, then a kind byte, then the command id;
// its send path builds the 16-bit header above. A server reply in the send-side
// layout is read as a bogus multi-hundred-kilobyte length, the body read stalls
// with EAGAIN (the client logs "error get <that number>") and the frame never
// reaches the dispatcher.
#ifndef PKQ_FRAME_HPP_
#define PKQ_FRAME_HPP_

#include <cstdint>
#include <span>
#include <vector>

namespace pkq {

inline constexpr size_t kHeaderSize = 5;      // len(2) + flag(1) + cmd(2)
inline constexpr uint16_t kMaxFrameSize = 0xFFFF;

// Server -> client header: len(4) + kind(1) + cmd(2).
inline constexpr size_t kResponseHeaderSize = 7;
// kind 0 = plain body; kind 1 = zlib body ([u32 BE raw size][deflate data]).
inline constexpr uint8_t kResponseKindPlain = 0;

struct Frame {
  uint8_t flag = 0;
  uint16_t cmd = 0;
  std::vector<uint8_t> payload;
};

// Response command id is normally request command id + 1, but the client's
// request object stores the id it actually waits for, and a few pairs are not
// consecutive. `TK_GerManager::cs_ger_info` sends 0x28A1 and registers 0x28BB
// for `sc_ger_info`; answering 0x28A2 leaves that callback (and the loading
// scene's index counter) waiting forever.
inline constexpr uint16_t ResponseCommandFor(uint16_t request_cmd) {
  if (request_cmd == 0x28A1) return 0x28BB;
  // 特殊副本列表 (M8): PM_AbsolvedInterface::cs_battle_elite @0x11888c0 sends
  // 0x27FE and registers 0x2800 (sc_battle_elite); 0x27FF is not a reply id.
  if (request_cmd == 0x27FE) return 0x2800;
  // 宝典 (M20_GERBOOK.md) is the one family whose replies are not request+1: the
  // client's cs_/sc_ pairs skip ids it uses for other commands, so the table has
  // to be listed. Anything not in it keeps the generic +1.
  switch (request_cmd) {
    case 0x5BCD: return 0x5BCE;  // cs_special_training_info -> sc_special_training_info
    case 0x5BCF: return 0x5BD0;  // cs_special_training_refresh -> sc_special_training_refresh
    case 0x5BD1: return 0x5BD2;  // cs_special_training_fight -> sc_special_training_fight
    case 0x5BD3: return 0x5BD4;  // cs_special_training_study -> sc_special_training_study
    case 0x5BD5: return 0x5BD6;  // cs_special_training_retrieve -> sc_special_training_retrieve
    case 0x502A: return 0x502B;  // cs_generalteam_info -> sc_generalteam_info
    case 0x52D3: return 0x52D4;  // cs_doublematch_lineup -> sc_doublematch_lineup
    case 0x52D8: return 0x52D9;  // cs_doublematch_update_lineup -> sc_doublematch_update_lineup
    case 0x52DB: return 0x52DC;  // cs_doublematch_sign -> sc_doublematch_sign
    case 0x52DD: return 0x52DE;  // cs_doublematch_cancel -> sc_doublematch_cancel
    case 0x52DF: return 0x52E0;  // cs_doublematch_times_buy -> sc_doublematch_times_buy
    case 0x52E1: return 0x52E2;  // cs_doublematch_roleinfo -> sc_doublematch_roleinfo
    case 0x52E3: return 0x52E4;  // cs_doublematch_rankinfo -> sc_doublematch_rankinfo
    case 0x52E7: return 0x52E8;  // cs_doublematch_record_list -> sc_doublematch_record_list
    case 0x52E9: return 0x52EA;  // cs_doublematch_replay -> sc_doublematch_replay
    case 0x5AA1: return 0x5AA3;  // cs_gerBook_info -> sc_gerBook_info
    case 0x5AA4: return 0x5AA6;  // cs_gerBook_rank -> sc_gerBook_rank
    case 0x5AA7: return 0x5AA9;  // cs_gerBook_task -> sc_gerBook_task
    case 0x5AAA: return 0x5AAB;  // cs_gerBook_commitTask -> sc_gerBook_commitTask
    case 0x5AAF: return 0x5AB1;  // cs_gerBook_rankReward -> sc_gerBook_rankReward
    case 0x5AB2: return 0x5AB4;  // cs_gerBook_ability -> sc_gerBook_ability
    case 0x5141: return 0x5142;  // cs_home_info -> sc_home_info
    case 0x5143: return 0x5144;  // cs_home_build -> sc_home_build
    case 0x5149: return 0x514A;  // cs_home_get_friend -> sc_home_get_friend
    case 0x5152: return 0x5153;  // cs_home_cirrus_info -> sc_home_cirrus_info
    case 0x4EED: return 0x4EEE;  // cs_homestead_get_info -> sc_homestead_get_info
    case 0x4EFF: return 0x4F00;  // cs_homestead_addenergy -> sc_homestead_addenergy
    case 0x4F02: return 0x4F03;  // cs_homestead_get_log -> sc_homestead_get_log
    case 0x4EF3: return 0x4EF4;  // cs_homestead_uproot_seed -> ...
    case 0x4EF5: return 0x4EF6;  // cs_homestead_harvest -> ...
    case 0x4EF7: return 0x4EF8;  // cs_homestead_seeding -> ...
    case 0x4EEF: return 0x4EF0;  // cs_homestead_get_friend_info -> ...
    case 0x4EF1: return 0x4EF2;  // cs_homestead_unlock_machine -> ...
    case 0x4EFA: return 0x4EFB;  // cs_homestead_change_ger -> ...
    case 0x4EFC: return 0x4EFD;  // cs_homestead_mating -> ...
    case 0x4F04: return 0x4F05;  // cs_homestead_get_friend_log -> ...
    case 0x4F09: return 0x4F0A;  // cs_homestead_compose -> ...
    case 0x4F0B: return 0x4F0C;  // cs_homestead_compose_list -> ...
    case 0x3A0F: return 0x3A10;  // cs_carlos_relic_info -> sc_carlos_relic_info
    case 0x3A11: return 0x3A12;  // cs_carlos_relic_war_base_info -> ...
    case 0x3A0D: return 0x3A0E;  // cs_carlos_relic_sign -> sc_carlos_relic_sign
    case 0x3A18: return 0x3A19;  // cs_carlos_relic_attack -> sc_carlos_relic_attack
    case 0x3A1C: return 0x3A1D;  // cs_carlos_relic_open_reward_box -> ...
    case 0x3A1F: return 0x3A20;  // cs_carlos_relic_buy -> sc_carlos_relic_buy
    case 0x3A21: return 0x3A22;  // cs_carlos_relic_unrequest -> ...
    // 龙穴飞行/聊天 (M23 slice 5): mov/mov_stop keep +1; talk 0x3a2b answers
    // 0x3a2e and get_talk 0x3a2c answers 0x3a2d, so both are listed explicitly.
    case 0x3A14: return 0x3A15;  // cs_carlos_relic_mov -> sc_carlos_relic_mov
    case 0x3A16: return 0x3A17;  // cs_carlos_relic_mov_stop -> sc_carlos_relic_mov_stop
    case 0x3A2B: return 0x3A2E;  // cs_carlos_relic_talk -> sc_carlos_relic_talk
    case 0x3A2C: return 0x3A2D;  // cs_carlos_relic_get_talk -> sc_carlos_relic_get_talk
    case 0x5ABC: return 0x5ABD;  // cs_gerBook_limitRankReward -> sc_gerBook_limitRankReward
    case 0x5AB8: return 0x5ABB;  // cs_gerBook_timeLimitRank -> sc_gerBook_timeLimitRank
    // 好友送体力: 一键领取 0x2de3 is answered with the same frame as the per-row
    // claim 0x2de0 (both are 0x2de1), so it cannot use request+1.
    case 0x2DE3: return 0x2DE1;  // cs_friend_give_all_enargy -> sc_friend_give_energy
    // 招财/多倍买体力: 0x279a is answered with 0x279c, not +1.
    case 0x279A: return 0x279C;  // cs_role_multi_buy_energy -> sc_role_multi_buy_energy
    // 精灵一键强化: 0x29ab registers 0x29ad
    // (ItemManager::cs_item_auto_max_reinforce_for_ger writes 0x29ad), not +1.
    case 0x29AB: return 0x29AD;
    // 装备附魔 keeps the normal +1 pair (0x299f -> 0x29a0); listed so the
    // explicit wire table cannot drift from ItemManager::cs_item_enchant.
    case 0x299F: return 0x29A0;
    // 一键换装 keeps the normal +1 pair (0x2990 -> 0x2991).
    case 0x2990: return 0x2991;
    // 符石吞噬 keeps the normal +1 pair (0x2992 -> 0x2993).
    case 0x2992: return 0x2993;
    // 宝物精炼 (cs_item_eat 0x2989 -> sc_item_eat 0x298A).
    case 0x2989: return 0x298A;
    // 装备兑换 (cs_item_x_get 0x29A2 -> sc_item_x_get 0x29A3).
    case 0x29A2: return 0x29A3;
    // 技能宝石合成 keeps the normal +1 pair (0x5462 -> 0x5463).
    case 0x5462: return 0x5463;
    // 技能宝石批量合成 keeps the normal +1 pair (0x5471 -> 0x5472).
    case 0x5471: return 0x5472;
    // 装备退化 (cs_item_down_rank 0x29A4 -> sc_item_down_rank 0x29A5).
    case 0x29A4: return 0x29A5;
    // 粉色装备升星 keeps the normal +1 pair (0x5b0f -> 0x5b10).
    case 0x5B0F: return 0x5B10;
    // 装备升品 keeps the normal +1 pair (0x2981 -> 0x2982).
    case 0x2981: return 0x2982;
    // 装备完美精炼 keeps the normal +1 pair (0x29a6 -> 0x29a7).
    case 0x29A6: return 0x29A7;
    case 0x29A8: return 0x29A9;  // cs_item_stone_uprank -> sc_item_stone_uprank
    // 传奇装备锻造 keeps the normal +1 pair (0x29ae -> 0x29af).
    case 0x29AE: return 0x29AF;
    case 0x29B0: return 0x29B1;
    case 0x29B2: return 0x29B3;  // cs_item_stone_legend -> sc_item_stone_legend
    case 0x29B6: return 0x29B7;  // cs_item_up_rank_pink -> sc_item_up_rank_pink
    case 0x29B8: return 0x29B9;  // cs_item_god_forge -> sc_item_god_forge
    // 喇叭最近列表: 0x38a8 is answered by 0x38ad (sc_trumpet_recent_list), not +1.
    case 0x38A8: return 0x38AD;
    // 概率公示 (B6): cs_rate_info 0x5b69 waits for 0x5b6b (+2) and
    // cs_rate_class 0x5b6c waits for 0x5b6f (+3); cs_rate_search 0x5b70
    // keeps the normal +1 (0x5b71).
    case 0x5B69: return 0x5B6B;  // cs_rate_info -> sc_rate_info
    case 0x5B6C: return 0x5B6F;  // cs_rate_class -> sc_rate_class
    // 飞机特殊飞机 (B4 tail): select 0x3a06 -> 0x3a07 and change plane
    // 0x3a31 -> 0x3a32 both keep the normal +1 wire pair, spelled out here so
    // the two sides of the manager's signed-char wire cannot drift.
    case 0x3A06: return 0x3A07;  // cs_carlos_plane_select -> sc_carlos_plane_select
    case 0x3A31: return 0x3A32;  // cs_carlos_plane_change_plane -> sc_carlos_plane_change_plane
    // 飞机战场剩余报告/聊天/复活命令 (B4 tail 3): chat 0x39f6 is answered by
    // 0x39fb (not +1); the rest keep the normal +1 pair, spelled out so the
    // manager's signed-char dispatch and ResponseCommandFor cannot drift.
    case 0x39ED: return 0x39EE;  // cs_carlos_role_dtl -> sc_carlos_role_dtl
    case 0x39EF: return 0x39F0;  // cs_carlos_replay -> sc_carlos_replay
    case 0x39F6: return 0x39FB;  // cs_carlos_talk -> sc_carlos_talk
    case 0x39F7: return 0x39F8;  // cs_carlos_get_talk -> sc_carlos_get_talk
    case 0x39F9: return 0x39FA;  // cs_carlos_get_rank -> sc_carlos_get_rank
    case 0x39FD: return 0x39FE;  // cs_carlos_reborn -> sc_carlos_reborn
    case 0x3A04: return 0x3A05;  // cs_carlos_season_info -> sc_carlos_season_info
    // 成长主线任务 (PM_SevenGrowManager): info/draw are adjacent pairs, listed
    // so the mapping stays explicit next to the rest of the table.
    case 0x4011: return 0x4012;  // cs_maintask_info -> sc_maintask_info
    case 0x4013: return 0x4014;  // cs_maintask_draw -> sc_maintask_draw
    // 充值扩展信息 (PM_ChargeInterface::cs_activity_get_payExt_info 0x2EBC):
    // stores 0x2793 into request+0x20 and the reply is consumed by
    // TK_RoleData::onServerMsgRecv (setPayInfoId, +0x160), so it is not +1.
    case 0x2EBC: return 0x2793;  // cs_activity_get_payExt_info -> sc_role_update_pay_info
    // 旧版扭蛋面板 (TK_ShopBoxTemplete legacy, M27): view/refresh/get/free_get
    // all answer with request + 1; spelled out so the pair cannot drift.
    case 0x2EF6: return 0x2EF7;  // cs_box_shop_view -> sc_box_shop_view
    case 0x2EF8: return 0x2EF9;  // cs_box_shop_refresh -> sc_box_shop_refresh
    case 0x2EFA: return 0x2EFB;  // cs_box_shop_get -> sc_box_shop_get
    case 0x2EFC: return 0x2EFD;  // cs_box_free_get -> sc_box_free_get
    // 飞机装配 (PM_PlaneEquipManager): every request answers with +1.
    case 0x5B05: return 0x5B06;  // cs_plane_equip -> sc_plane_equip
    case 0x5B07: return 0x5B08;  // cs_plane_down_equip -> sc_plane_down_equip
    case 0x5B09: return 0x5B0A;  // cs_plane_item_equip -> sc_plane_item_equip (sc_item_equip layout)
    case 0x5B0B: return 0x5B0C;  // cs_plane_equip_info -> sc_plane_equip_info
    case 0x5B0D: return 0x5B0E;  // cs_plane_equip_compose_batch -> sc_plane_equip_compose_batch
    // 精灵二转升星 (PM_NodeGerRankUpNewPanel): cs_ger_second_up_rank answers
    // with sc_ger_second_up_rank 0x28F9 (TK_GerManager::onServerMsgRecv).
    case 0x28F8: return 0x28F9;  // cs_ger_second_up_rank -> sc_ger_second_up_rank
    // 精灵二转换体 (PM_NodeGerRankUpNewPanel): cs_ger_second_transmigration
    // answers with sc_ger_second_transmigration 0x28FD.
    case 0x28FC: return 0x28FD;  // cs_ger_second_transmigration -> sc_ger_second_transmigration
    // 普通批量升星 (PM_NodeGerRankUpNewPanel): cs_ger_batch_uprank answers
    // with sc_ger_batch_uprank 0x28FB.
    case 0x28FA: return 0x28FB;  // cs_ger_batch_uprank -> sc_ger_batch_uprank
    // 闪光升阶 (PM_NodeGerRankUpNewPanel): cs_pinkger_up_rank 0x35e9 answers
    // with sc_pinkger_up_rank 0x35ea.
    case 0x35E9: return 0x35EA;  // cs_pinkger_up_rank -> sc_pinkger_up_rank
    // 闪光分支升阶: cs_pinkger_branch_up_rank 0x35fd answers 0x35fe.
    case 0x35FD: return 0x35FE;  // cs_pinkger_branch_up_rank -> sc_pinkger_branch_up_rank
    // 饲育 (PM_BroodManager): all five pairs keep the normal +1 mapping;
    // listed explicitly so the client's request/response table cannot drift.
    case 0x41A1: return 0x41A2;  // cs_trainerRear_brief -> sc_trainerRear_brief
    case 0x41A3: return 0x41A4;  // cs_trainerRear_info -> sc_trainerRear_info
    case 0x41A6: return 0x41A7;  // cs_trainerRear_insert -> sc_trainerRear_insert
    case 0x41A8: return 0x41A9;  // cs_trainerRear_mature -> sc_trainerRear_mature
    case 0x41AA: return 0x41AB;  // cs_trainerRear_accelerate -> sc_trainerRear_accelerate
    // 协调训练师 (PM_BalanceTrainerManager): both pairs keep normal +1.
    case 0x54D8: return 0x54D9;  // cs_balancetrainer_info -> sc_balancetrainer_info
    case 0x54DA: return 0x54DB;  // cs_balancetrainer_levelup -> sc_balancetrainer_levelup
    // 精灵养成 (PM_RaiseManager): all 15 pairs keep the client's explicit
    // request->response mapping (some skip numbers, e.g. 0x571d -> 0x5722).
    case 0x571D: return 0x5722;  // cs_petRaise_info -> sc_petRaise_info
    case 0x5723: return 0x5724;  // cs_petRaise_get_pet -> sc_petRaise_get_pet
    case 0x5725: return 0x5726;  // cs_petRaise_free -> sc_petRaise_free
    case 0x5727: return 0x5728;  // cs_petRaise_feed -> sc_petRaise_feed
    case 0x5729: return 0x572A;  // cs_petRaise_upgrade_info -> sc_petRaise_upgrade_info
    case 0x572B: return 0x572C;  // cs_petRaise_upgrade -> sc_petRaise_upgrade
    case 0x572D: return 0x572E;  // cs_petRaise_all_pet -> sc_petRaise_all_pet
    case 0x572F: return 0x5732;  // cs_petRaise_pet_master -> sc_petRaise_pet_master
    case 0x5733: return 0x5736;  // cs_petRaise_my_pet -> sc_petRaise_my_pet
    case 0x5737: return 0x5739;  // cs_petRaise_rank -> sc_petRaise_rank
    case 0x573A: return 0x573B;  // cs_petRaise_adventure -> sc_petRaise_adventure
    case 0x573C: return 0x573D;  // cs_petRaise_adventure_award -> sc_petRaise_adventure_award
    case 0x5743: return 0x5744;  // cs_petRaise_end_reward -> sc_petRaise_end_reward
    case 0x5745: return 0x5746;  // cs_petRaise_unlock_scene -> sc_petRaise_unlock_scene
    case 0x5747: return 0x5748;  // cs_petRaise_replace -> sc_petRaise_replace
    // 小百变怪换体 (PM_LayerGerExchangeMain): cs_ger2_exchange 0x47e7 answers
    // with sc_ger2_exchange 0x47e8.
    case 0x47E7: return 0x47E8;  // cs_ger2_exchange -> sc_ger2_exchange
    // 水晶 (TK_GerManager): info 0x533a->0x533b, uplevel 0x5335->0x5336,
    // uprank 0x5337->0x5338.
    case 0x533A: return 0x533B;  // cs_crystal_info -> sc_crystal_info
    case 0x5335: return 0x5336;  // cs_crystal_uplevel -> sc_crystal_uplevel
    case 0x5337: return 0x5338;  // cs_crystal_uprank -> sc_crystal_uprank
    // 灵源装备额外属性 (TK_GerManager): cs_soulEquip_extra_z_attr 0x60ed ->
    // sc_soulEquip_extra_z_attr 0x60ee.
    case 0x60ED: return 0x60EE;  // cs_soulEquip_extra_z_attr -> sc_soulEquip_extra_z_attr
    // 专属装备 (PM_ExcluEquipManager): flag 0x27a0 -> 0x27a1 and level-up
    // 0x2985 -> 0x2986 both keep request+1; listed explicitly so the client's
    // request/response pairs cannot drift.
    case 0x2AF9: return 0x2AFA;  // cs_daily_get_list -> sc_daily_get_list
    case 0x2AFD: return 0x2AFE;  // cs_daily_draw -> sc_daily_draw
    // Z 纯晶 (PM_ZEquipManager): advance/refine_attr/confirm keep +1, while
    // cs_zequip_refine 0x29c4 shares 0x29c3 with cs_zequip_refine_attr.
    case 0x29C0: return 0x29C1;  // cs_zequip_advance -> sc_zequip_advance
    case 0x29C2: return 0x29C3;  // cs_zequip_refine_attr -> sc_zequip_refine_attr
    case 0x29C4: return 0x29C3;  // cs_zequip_refine -> sc_zequip_refine_attr
    case 0x29C5: return 0x29C6;  // cs_zequip_confirm_attr -> sc_zequip_confirm_attr
    // Formation equipment (PM_FormationEquipManager): refine_attr/refine share
    // 0x46b8, confirm answers 0x46bb.
    case 0x46B7: return 0x46B8;  // cs_formationequip_refine_attr -> 0x46b8
    case 0x46B9: return 0x46B8;  // cs_formationequip_refine -> 0x46b8
    case 0x46BA: return 0x46BB;  // cs_formationequip_confirm_attr -> 0x46bb
    case 0x27A0: return 0x27A1;  // cs_exclue_equip_flag -> sc_exclue_equip_flag
    case 0x2985: return 0x2986;  // cs_exclue_equip_levelup -> sc_exclue_equip_levelup
    // Alpha-spirit formation (PM_AlphaGerManager): bagList 0x48a9 waits for
    // 0x48ab (+2); attr/up_fight/down_fight keep request+1. Listed explicitly
    // because the bagList pair is non-consecutive.
    case 0x48A9: return 0x48AB;  // cs_alphaGer_bagList -> sc_alphaGer_bagList
    case 0x48AD: return 0x48AE;  // cs_alphaGer_attr -> sc_alphaGer_attr
    case 0x48B1: return 0x48B2;  // cs_alphaGer_up_fight -> sc_alphaGer_up_fight
    case 0x48B3: return 0x48B4;  // cs_alphaGer_down_fight -> sc_alphaGer_down_fight
    case 0x48C7: return 0x48C8;  // cs_alphaGer_up_enormous_exp -> 0x48c8
    // Alpha equipment (PM_AlphaGerManager): bagList 0x490d waits for 0x4910
    // (+3, the IM->ItemManager full parser). Listed explicitly so the pair and
    // ItemManager::onServerMsgRecv's 0x4910 route cannot drift.
    case 0x490D: return 0x4910;  // cs_alphaEquip_bagList -> 0x4910
    // Alpha equipment diamond inlay (PM_AlphaGerManager): keeps the normal +1
    // pair (0x4913 -> 0x4914), listed explicitly so the socket protocol cannot
    // drift.
    case 0x4913: return 0x4914;  // cs_alphaEquip_inlay_diamond -> 0x4914
    // Alpha equipment up_equip (PM_AlphaGerManager): 0x4915 -> 0x4916.
    case 0x4915: return 0x4916;  // cs_alphaEquip_up_equip -> 0x4916
    // Alpha equipment diamond reinforce cost (PM_AlphaGerManager): the reply
    // command this+0x20 is 0x491a, not 0x4918.
    case 0x4917: return 0x491A;  // cs_alphaEquip_diamond_reinforce_cost -> 0x491a
    // Alpha equipment diamond reinforce (PM_AlphaGerManager): keeps the normal
    // +1 pair (0x491b -> 0x491c), listed explicitly so the socket protocol
    // cannot drift.
    case 0x491B: return 0x491C;  // cs_alphaEquip_reinforce_diamond -> 0x491c
    // Alpha equipment rank query/upgrade (PM_AlphaGerManager): 0x491e ->
    // 0x491f and 0x4920 -> 0x4921 keep the normal +1 pair.
    case 0x491E: return 0x491F;  // cs_alphaEquip_alphaRank -> 0x491f
    case 0x4920: return 0x4921;  // cs_alphaEquip_alphaRankUp -> 0x4921
    // Alpha equipment down_equip_pos (PM_AlphaGerManager): 0x4922 -> 0x4923
    // keeps the normal +1 pair; spelled out so the route cannot drift.
    case 0x4922: return 0x4923;  // cs_alphaEquip_down_equip_pos -> 0x4923
    // Alpha equipment spirit (PM_AlphaGerManager): 0x4925 -> 0x4926 keeps the
    // normal +1 pair; spelled out so the route cannot drift.
    case 0x4925: return 0x4926;  // cs_alphaEquip_spirit -> 0x4926
    // 新签到 lottery pool / slot machine / chip exchange: all answer with +1,
    // listed explicitly so the manager's signed-char dispatch stays in lockstep.
    case 0x4212: return 0x4213;  // cs_dSign_draw -> sc_dSign_draw
    case 0x4214: return 0x4215;  // cs_dSign_laohuji -> sc_dSign_laohuji
    case 0x4216: return 0x4217;  // cs_dSign_convert_chip -> sc_dSign_convert_chip
    // 传奇扭蛋 (PM_TicketInterface): info 0x2f00 -> 0x2f01 and shop 0x2efe ->
    // 0x2eff both keep request+1; listed explicitly so the pair cannot drift.
    case 0x2F00: return 0x2F01;  // cs_box_ticket_info -> sc_box_ticket_info
    case 0x2EFE: return 0x2EFF;  // cs_box_ticket_shop -> sc_box_ticket_shop
    // 旧签到 (PM_DailyRewardDataManager): info 0x50dd -> 0x50de and sign 0x50e0
    // -> 0x50e1 both keep request+1; listed so the pair cannot drift.
    case 0x50DD: return 0x50DE;  // cs_sign_reward_info -> sc_sign_reward_info
    case 0x50E0: return 0x50E1;  // cs_sign_reward -> sc_sign_reward
    // 膜拜钻石兽 (404, TK_LayerUnionOrz / TK_UnionManager): all four pairs keep
    // request+1; listed so the client's worship ids cannot drift.
    case 0x343A: return 0x343B;  // cs_family_worship -> sc_family_worship
    case 0x343C: return 0x343D;  // cs_family_worship_fight -> sc_family_worship_fight
    case 0x343E: return 0x343F;  // cs_family_worship_info -> sc_family_worship_info
    case 0x3443: return 0x3444;  // cs_family_worship_limit -> sc_family_worship_limit
    // 赏金/史诗副本 (PM_BountyManager): all five pairs keep request+1; listed
    // explicitly so the manager's fixed response ids stay in lockstep.
    case 0x3BC7: return 0x3BC8;  // cs_bounty_self_info -> sc_bounty_self_info
    case 0x3BCA: return 0x3BCB;  // cs_bounty_changllenge -> sc_bounty_changllenge
    case 0x3BCC: return 0x3BCD;  // cs_bounty_buy_times -> sc_bounty_buy_times
    case 0x3BCE: return 0x3BCF;  // cs_bounty_buy_get_reward -> sc_bounty_buy_get_reward
    case 0x3BD3: return 0x3BD4;  // cs_bounty_get_unlock -> sc_bounty_get_unlock
    default: break;
  }
  return static_cast<uint16_t>(request_cmd + 1);
}

// Encodes a frame with the client -> server header.
std::vector<uint8_t> EncodeFrame(const Frame& frame);

// Encodes a frame with the server -> client header. `total_len` counts itself.
std::vector<uint8_t> EncodeResponseFrame(const Frame& frame);

// `packet` is a complete frame including the 2-byte length prefix.
bool DecodeFrame(std::span<const uint8_t> packet, Frame* out);

// Reads the total length from the first two bytes.
bool PeekFrameLength(std::span<const uint8_t> first_bytes, uint16_t* length);

}  // namespace pkq

#endif  // PKQ_FRAME_HPP_
