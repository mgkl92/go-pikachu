// World: tick loop, session registry and the MVP command handlers.
#ifndef PKQ_WORLD_HPP_
#define PKQ_WORLD_HPP_

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "pkq/battle.hpp"
#include "pkq/catalog.hpp"
#include "pkq/domain.hpp"
#include "pkq/frame.hpp"
#include "pkq/repository.hpp"
#include "pkq/dispatcher.hpp"
#include "pkq/ser_buffer.hpp"
#include "pkq/skill_engine.hpp"

namespace pkq {

// Command ids recovered from the client (see protocol.yaml).
inline constexpr uint16_t kCmdVersion = 0x300D;
inline constexpr uint16_t kCmdAccountHeart = 0x271D;  // keep-alive, reply is status only
inline constexpr uint16_t kCmdAccountLogin = 0x2711;
inline constexpr uint16_t kCmdAccountCreate = 0x2713;
inline constexpr uint16_t kCmdRoleNameCheck = 0x2720;
inline constexpr uint16_t kCmdRoleSelectGer = 0x27C6;
inline constexpr uint16_t kCmdHistGetList = 0x2CED;
inline constexpr uint16_t kCmdRoleInfo = 0x2775;
// 110 联系GM (PM_FeedBackInterface, function type 0x6e). The client's role-info
// 「联系GM」 entry queries whether the feedback panel is open, then submits a
// title + content pair through cs_role_suggest. Both replies are request + 1:
//   0x2794 cs_role_suggest_open -> 0x2795 sc_role_suggest_open {u8 open}
//   0x2796 cs_role_suggest {string title, string content} -> 0x2797
//          sc_role_suggest {u8 status} (0 = accepted, 1 = refused)
// The client's own canFeedBack() gates on FeedBackTime (set from server time on
// status 0) with a 600s window; the server keeps the same window per role and
// persists the accepted rows in the `feedback` table.
inline constexpr uint16_t kCmdRoleSuggestOpen = 0x2794;
inline constexpr uint16_t kScRoleSuggestOpen = 0x2795;
inline constexpr uint16_t kCmdRoleSuggest = 0x2796;
inline constexpr uint16_t kScRoleSuggest = 0x2797;
inline constexpr uint8_t kFeedbackAccepted = 0;
inline constexpr uint8_t kFeedbackRefused = 1;
inline constexpr int64_t kFeedbackCooldownSeconds = 600;
// cs_role_buy_energy (0x2779) is {u8 count}; the reply 0x277A
// (TK_RoleData::sc_role_buy_energy @0x1e2fefc) is u8 status, then on non-zero a
// u8 flag, and when both are 1 a u16 energy and a u16 buyTimes.
inline constexpr uint16_t kCmdRoleBuyEnergy = 0x2779;
// 天赋树 (M46i). The legacy cs_role_buy_energy u8 is the client's type enum;
// type 7 buys 研习次数 (sc_role_buy_energy case 7 sets +0x166).
//   0x3909 cs_talent_get_info -> 0x390A sc_talent_get_info
//          {u16 count, count x {u32 point_id, u32 cd_time}, u16 restPoint,
//           u32 unLockLevel}
//   0x390C cs_talnet_study {u32 talentId} -> 0x390D sc_talent_study
//          {u8 code, u32 pointId, u32, u32 needGold, u16 canBuyTimes}
//   0x390E cs_talent_undo {u32 talentId} -> 0x390F sc_talent_undo {u8 code}
//   0x3910 cs_talent_cooldown {u32 talentId} -> 0x3911 sc_talent_cooldown {u8}
//   0x2799 sc_talent_update_rest_point {u16 restPoint}
inline constexpr uint16_t kCmdTalentGetInfo = 0x3909;
inline constexpr uint16_t kScTalentGetInfo = 0x390A;
inline constexpr uint16_t kCmdTalentStudy = 0x390C;
inline constexpr uint16_t kScTalentStudy = 0x390D;
inline constexpr uint16_t kCmdTalentUndo = 0x390E;
inline constexpr uint16_t kScTalentUndo = 0x390F;
inline constexpr uint16_t kCmdTalentCooldown = 0x3910;
inline constexpr uint16_t kScTalentCooldown = 0x3911;
inline constexpr uint16_t kScTalentRestPoint = 0x2799;
inline constexpr uint16_t kTalentUnlockLevel = 30;
// xml/commonconfig roletelant_costtype1/2/3.
inline constexpr uint32_t kTalentCostItem1 = 20035;  // 神奇果实
inline constexpr uint32_t kTalentCostItem2 = 20148;  // 奇异方块
inline constexpr uint32_t kTalentCostItem3 = 20147;  // 智慧装置
inline constexpr uint16_t kTalentStudyCanBuyTimes = 10;
inline constexpr int64_t kTalentCooldownGoldPerSecond = 10;
inline constexpr int64_t kTalentStudyBuyDiamondCost = 50;
// B2 活动中心/日常. Every request below is a local stub reply that keeps the
// shipped activity/daily panels open without modelling remote operations:
//   0x2E7D cs_activity_get_list -> 0x2E7E {u16 n, n x p_activity}
//   0x2E86 cs_activity_info -> 0x2E87 {u32 id, u8 type, string title,
//                                    u16 units, u32 start, u32 stop, u16 n,
//                                    n x u32, u8, u8}
//   0x2EA9 cs_activity_sign_emperor_info -> 0x2EAA {u8 isSign, u8 signDay,
//                                    u8 isGetBox, u8 isEmperor, string name}
//   0x4971 cs_idolking_info -> 0x4972 {u32 status, u16 n, n x u32}
//   0x5A45 cs_gerPark_time -> 0x5A46: only u8 param == 2 reads the payload
//                                    {u8 2, u32 start, u32 end, u16 unlockLevel}
//   0x2649 cs_questionnaire_info -> 0x264A 5 x u32 (last = current id)
//   0x3AFD cs_tvcard_info -> 0x3AFE {u32 id, u32 end, u16 cards, cards x
//                                    (u8 turnedOver + PM_RewardInfo),
//                                    u16 costs, costs x PM_RewardInfo}
//   0x3B00 cs_tvcard_select -> 0x3B01 {u8 status, u16 cards, cards x
//                                    PM_TvCard_Info, PM_TvCard_Info reward}
//   0x2790 cs_role_buy_coin_value -> 0x2791 {u32 value, u16 multiTimes}
//   0x279A cs_role_multi_buy_energy -> 0x279C {u8 status, u8 type, u16 field1,
//                                    u16 coinBuyTimes, u16 n, n x (u32 value,
//                                    u16 crit)}
//   0x278E cs_role_get_energy -> 0x278F {u8 status}
//   0x2EA7 cs_activity_energy -> 0x2EA8 {u16 n, n x (u32 start, u32 end,
//                                    u8 energy, u8 isGet)}
inline constexpr uint16_t kCmdActivityGetList = 0x2E7D;
inline constexpr uint16_t kCmdActivityInfo = 0x2E86;
inline constexpr uint16_t kCmdActivitySignEmperorInfo = 0x2EA9;
inline constexpr uint16_t kCmdIdolkingInfo = 0x4971;
inline constexpr uint16_t kCmdGerParkTime = 0x5A45;
inline constexpr uint16_t kCmdQuestionnaireInfo = 0x2649;
inline constexpr uint16_t kCmdTvcardInfo = 0x3AFD;
inline constexpr uint16_t kCmdTvcardSelect = 0x3B00;
inline constexpr uint16_t kCmdRoleBuyCoinValue = 0x2790;
inline constexpr uint16_t kCmdRoleMultiBuyEnergy = 0x279A;
inline constexpr uint16_t kCmdRoleGetEnergy = 0x278E;
inline constexpr uint16_t kCmdActivityEnergy = 0x2EA7;
// 招财 (0x1F6 / activatys 502): role_vip_config root `coinrecovery="30000"` and
// the multi-buy count shown by TK_LayerEventChangeCoin.
inline constexpr uint32_t kCoinRecoveryValue = 30000;
inline constexpr uint16_t kCoinMultiBuyTimes = 10;
inline constexpr uint32_t kCoinBuyVipLevel = 0;
// 活动中心 four daily energy slots (0x2EA7/0x2EA8). Each slot pays 60 energy.
inline constexpr uint32_t kEnergySlotEnergy = 60;
// tvcard (0x1FA / activatys 506): four clickable cards, each a coin reward.
inline constexpr uint32_t kTvCardActivityId = 0x1FA;
inline constexpr uint16_t kTvCardCount = 4;
inline constexpr uint32_t kTvCardCoinRewards[kTvCardCount] = {1000, 2000, 3000, 5000};
inline constexpr uint32_t kTvCardCostDiamond = 50;
inline constexpr uint32_t kTvCardWindowSeconds = 7 * 86400;
// 0x279C multi-buy statuses (same meaning as 0x277A where they overlap).
inline constexpr uint8_t kMultiBuyOk = 1;
inline constexpr uint8_t kMultiBuyNoDiamond = 2;
inline constexpr uint8_t kMultiBuyLimit = 3;
inline constexpr uint8_t kMultiBuyRefused = 4;
inline constexpr uint8_t kGetEnergyOk = 1;
inline constexpr uint8_t kGetEnergyFull = 2;
inline constexpr uint8_t kGetEnergyClaimed = 3;
inline constexpr uint8_t kGetEnergyRefused = 4;
inline constexpr uint16_t kCmdGerInfo = 0x28A1;
inline constexpr uint16_t kCmdTrSpecialInfo = 0x3B61;    // -> 0x3B62
inline constexpr uint16_t kCmdTrSpecialSelect = 0x3B63;  // -> 0x3B64
inline constexpr uint16_t kCmdTrSpecialClear = 0x3B65;   // -> 0x3B66
inline constexpr uint16_t kCmdMirageGerList = 0x4DBD;   // -> 0x4DBE
inline constexpr uint16_t kCmdMirageStandup = 0x4DC1;   // -> 0x4DC2
inline constexpr uint16_t kCmdMirageUnload = 0x4DC3;    // -> 0x4DC4
inline constexpr uint16_t kCmdMirageMovePos = 0x4DC5;   // -> 0x4DC6
inline constexpr uint16_t kCmdTrainerProfInfo = 0x40D9;  // -> 0x40DA
inline constexpr uint16_t kCmdTrainerProfUpLevel = 0x40DC;  // -> 0x40DD
inline constexpr uint16_t kCmdTrainerBattleInfo = 0x410B;  // -> 0x410C
inline constexpr uint16_t kCmdTrainerBattleUpLevel = 0x410E;  // -> 0x410F
inline constexpr uint16_t kCmdTrainerBattleUnlock = 0x4110;  // -> 0x4111
// Status bytes of the three trainer profession answers (0x40DD/0x410F/0x4111).
inline constexpr uint8_t kTrainerUpOk = 1;
inline constexpr uint8_t kTrainerUpInvalid = 2;
inline constexpr uint8_t kTrainerUpMax = 3;
inline constexpr uint8_t kTrainerUpLocked = 4;
inline constexpr uint8_t kTrainerUpNeedItems = 5;  // career 0x40DD only
inline constexpr uint16_t kCmdGerPosList = 0x28AB;
inline constexpr uint16_t kScGerPosList = 0x28AC;
inline constexpr uint16_t kCmdGerStandup = 0x28A7;   // -> 0x28A8
inline constexpr uint16_t kCmdGerMovePos = 0x28A9;   // -> 0x28AA
inline constexpr uint16_t kCmdGerUnload = 0x28ED;    // -> 0x28EE
inline constexpr uint16_t kCmdGerDetail = 0x28B0;
// PM_AlphaGerManager formation/attribute protocol for 8-star super spirits:
//   cs_alphaGer_bagList 0x48A9 {} -> 0x48AB {u16 n, n x (u64 uid +
//       GerData::copyAlphaData record)}
//   cs_alphaGer_attr 0x48AD {u64 gerUID, u8 mode} -> 0x48AE {u64 gerUID,
//       u8 mode, u16 n, n x {u16 serverAttr, u64 value}}
//   cs_alphaGer_up_fight 0x48B1 {u64 gerUID, u8 pos, u8 mode} -> 0x48B2
//       {u8 status, u64 gerUID, u8 pos, u8 mode}
//   cs_alphaGer_down_fight 0x48B3 {u64 gerUID, u8 mode} -> 0x48B4
//       {u8 status, u64 gerUID, u8 mode}
inline constexpr uint16_t kCmdAlphaGerBagList = 0x48A9;
inline constexpr uint16_t kScAlphaGerBagList = 0x48AB;
inline constexpr uint16_t kCmdAlphaGerAttr = 0x48AD;
inline constexpr uint16_t kScAlphaGerAttr = 0x48AE;
inline constexpr uint16_t kCmdAlphaGerUpFight = 0x48B1;
inline constexpr uint16_t kScAlphaGerUpFight = 0x48B2;
inline constexpr uint16_t kCmdAlphaGerDownFight = 0x48B3;
inline constexpr uint16_t kScAlphaGerDownFight = 0x48B4;
inline constexpr uint8_t kAlphaGerFightModeTeam = 1;
inline constexpr uint8_t kAlphaGerUpFightOk = 0;
inline constexpr uint8_t kAlphaGerUpFightInvalid = 1;
inline constexpr uint8_t kAlphaGerUpFightBadSlot = 2;
inline constexpr uint8_t kAlphaGerUpFightFailed = 3;
inline constexpr uint8_t kAlphaGerDownFightOk = 0;
inline constexpr uint8_t kAlphaGerDownFightInvalid = 1;
inline constexpr uint8_t kAlphaGerDownFightNotFielded = 2;
inline constexpr uint8_t kAlphaGerDownFightFailed = 3;
inline constexpr uint16_t kAlphaGerAttrAttack = 101;
inline constexpr uint16_t kAlphaGerAttrHp = 102;
// Alpha equipment family (神装): xml/item Type 125..130 are the six equipment
// slots and 131..136 are their modification chips (diamonds). cs_alphaEquip_bagList
// 0x490d answers 0x4910 with {u16 n, n x (u64 uid + ReadFromAlphaEquipSteam body)}.
inline constexpr uint16_t kCmdAlphaEquipBagList = 0x490D;
inline constexpr uint16_t kScAlphaEquipBagList = 0x4910;
inline constexpr uint16_t kAlphaEquipItemTypeMin = 125;
inline constexpr uint16_t kAlphaEquipItemTypeMax = 136;
inline constexpr uint16_t kAlphaEquipGearTypeMin = 125;
inline constexpr uint16_t kAlphaEquipGearTypeMax = 130;
inline constexpr uint16_t kAlphaEquipDiamondTypeMin = 131;
inline constexpr uint16_t kAlphaEquipDiamondTypeMax = 136;
// cs_alphaEquip_inlay_diamond 0x4913 {u64 equipUID, u8 slot, u64 diamondUID}
//   -> 0x4914 {u8 status, u64 equipUID, u8 slot, u64 diamondUID,
//              u64 oldDiamondUID, u64 oldEquipUID}
// status 0 = inlaid, 1 = bad equipment/slot, 2 = bad diamond/type mismatch,
// 3 = save failure (rolled back). Slot is one of 0x2d..0x2f; xml/diamond_choose
// decides which 131..136 chip type each 125..130 gear type accepts.
inline constexpr uint16_t kCmdAlphaEquipInlayDiamond = 0x4913;
inline constexpr uint16_t kScAlphaEquipInlayDiamond = 0x4914;
inline constexpr uint8_t kAlphaEquipInlayOk = 0;
inline constexpr uint8_t kAlphaEquipInlayInvalid = 1;
inline constexpr uint8_t kAlphaEquipInlayBadDiamond = 2;
inline constexpr uint8_t kAlphaEquipInlayFailed = 3;
// cs_alphaEquip_up_equip 0x4915 {u64 gerUID, u8 pos, u64 itemUID, u8 mode}
//   -> 0x4916 {u8 status, u64 gerUID, u8 pos, u64 itemUID, u8 mode}.
// PM_AlphaGerManager::cs_alphaEquip_up_equip accepts exactly three item
// families on 8-star (template star 8) spirits:
//   Type 125..130 -> fixed slots 0x27..0x2c (gear type 125 maps to 0x27);
//   Type 139     -> AncientMyth slots 0x30..0x32;
//   Type 142     -> EX mini-equip slots 0x36..0x41.
// mode 1 is the normal formation equip (role.equips / item_equip); mode 2 is
// the world-rank largefight team equip, which has no server state yet and is
// refused with kAlphaEquipUpFailed. Every reply echoes all five fixed fields.
// Status values mirror sc_alphaEquip_up_equip @0x12af214: 0 success, 1 invalid
// request/spirit, 2 item missing, 3 unsupported item type, 4 spirit/slot does
// not accept this item, 5 operation failed (save rollback or mode 2), 6 slot
// locked (reserved for the AncientMyth unlock protocol).
inline constexpr uint16_t kCmdAlphaEquipUpEquip = 0x4915;
inline constexpr uint16_t kScAlphaEquipUpEquip = 0x4916;
inline constexpr uint8_t kAlphaEquipUpOk = 0;
inline constexpr uint8_t kAlphaEquipUpInvalid = 1;
inline constexpr uint8_t kAlphaEquipUpNoItem = 2;
inline constexpr uint8_t kAlphaEquipUpBadType = 3;
inline constexpr uint8_t kAlphaEquipUpBadSlot = 4;
inline constexpr uint8_t kAlphaEquipUpFailed = 5;
inline constexpr uint8_t kAlphaEquipUpSlotLocked = 6;
inline constexpr uint8_t kAlphaEquipSlotMin = 0x27;
inline constexpr uint8_t kAlphaEquipSlotMax = 0x2C;
inline constexpr uint8_t kAlphaEquipAncientSlotMin = 0x30;
inline constexpr uint8_t kAlphaEquipAncientSlotMax = 0x32;
inline constexpr uint8_t kAlphaEquipMiniSlotMin = 0x36;
inline constexpr uint8_t kAlphaEquipMiniSlotMax = 0x41;
inline constexpr uint16_t kAlphaEquipTotemType = 139;
inline constexpr uint16_t kAlphaEquipMiniType = 142;
// cs_alphaEquip_diamond_reinforce_cost 0x4917 (no request body) -> 0x491a
// {u32 materialItemID, u16 qualityCount, qualityCount x
//  {u8 star, u16 levelCount, levelCount x {u8 level, u32 cost}}}.
// sc_alphaEquip_diamond_reinforce_cost @0x12af854 stores the first u32 into
// PM_AlphaGerManager+0x44 (getItemTypeID) and the groups into +0x48;
// getAlphaEquipLevelCostNum selects a group by ItemData::getTemplateStar and a
// level row by ItemData::getItemLevel. Level 10 is the cap, so rows cover 1..9.
inline constexpr uint16_t kCmdAlphaEquipDiamondReinforceCost = 0x4917;
inline constexpr uint16_t kScAlphaEquipDiamondReinforceCost = 0x491A;
inline constexpr uint32_t kAlphaEquipDiamondReinforceMaterial = 21225;
inline constexpr uint8_t kAlphaEquipDiamondReinforceMaxLevel = 10;
// cs_alphaEquip_reinforce_diamond 0x491b {u64 diamondUID} -> 0x491c.
// PM_AlphaGerManager::sc_alphaEquip_reinforce_diamond @0x12af9dc reads only
// {u8 status, u64 diamondUID} on a non-zero status. On status 0 it then reads
// {u16 newLevel, u16 oldAttrCount, oldAttrCount x {u16 type, u64 value},
//  u16 newAttrCount, newAttrCount x {u16 type, u64 value}}. Status values:
//   0 reinforced, 1 invalid/missing/non-diamond chip or unknown quality,
//   2 already at level 10, 3 missing/short material 21225, 4 save failure.
// One success consumes AlphaDiamondReinforceCost(star, level) material and
// raises ItemLevel by one; material count is pre-pushed via 0x2976/0x297b.
inline constexpr uint16_t kCmdAlphaEquipReinforceDiamond = 0x491B;
inline constexpr uint16_t kScAlphaEquipReinforceDiamond = 0x491C;
inline constexpr uint8_t kAlphaEquipReinforceOk = 0;
inline constexpr uint8_t kAlphaEquipReinforceInvalid = 1;
inline constexpr uint8_t kAlphaEquipReinforceLevelCap = 2;
inline constexpr uint8_t kAlphaEquipReinforceNoMaterial = 3;
inline constexpr uint8_t kAlphaEquipReinforceFailed = 4;
// cs_alphaEquip_alphaRank 0x491e {u64 itemUID} -> 0x491f.
// PM_AlphaGerManager::sc_alphaEquip_alphaRank @0x12afc84 reads {u64 itemUID,
// u16 nextAttrCount, nextAttrCount x {u16 type, u64 value}, u32 materialItemID,
// u16 materialCount}. It clears ItemData+0x98 (the "next attr" panel) and fills
// it with the next rank's attributes, then stores the base rank-up material id
// and required count in PM_AlphaGerManager+0xa0. The next attrs are derived
// deterministically as floor(template attr value * nextRank / 10); the rank-up
// material is 32185 with cost 10 * (currentRank + 1), and both are zero at max
// rank (alphaequip_rankrate rows 1..20).
inline constexpr uint16_t kCmdAlphaEquipAlphaRank = 0x491E;
inline constexpr uint16_t kScAlphaEquipAlphaRank = 0x491F;
inline constexpr uint32_t kAlphaEquipAlphaRankMaterial = 32185;
// 0x4922 cs_alphaEquip_down_equip_pos {u64 gerUID, u8 pos, u8 mode} -> 0x4923
// sc_alphaEquip_down_equip: status byte only on failure, and on status 0 the
// echoed {u64 gerUID, u64 itemUID, u8 pos, u8 mode}. mode 1 is the normal
// equipped-gear team slot; mode 2 belongs to the separate world-rank largefight
// team and is refused without touching role.equips.
inline constexpr uint16_t kCmdAlphaEquipDownEquip = 0x4922;
inline constexpr uint16_t kScAlphaEquipDownEquip = 0x4923;
inline constexpr uint8_t kAlphaEquipDownOk = 0;
inline constexpr uint8_t kAlphaEquipDownInvalid = 1;
inline constexpr uint8_t kAlphaEquipDownNoItem = 2;
inline constexpr uint8_t kAlphaEquipDownFailed = 3;
// cs_alphaEquip_spirit 0x4925 {u64 equipUID, u16 materialItemID} -> 0x4926.
// PM_AlphaGerManager::sc_alphaEquip_spirit @0x12b02bc reads only {u8 status}
// unless status==1, then {u64 equipUID, u16 alphaSoulID, u16 attrCount,
// attrCount x {u16 type, u64 value}}. One material (Type 140, ids 42001..42012;
// quality 1..3 x families 自然/强攻/守护/灵魂) is consumed to roll one soul
// from alphaequip_soul_information (uniformly across the family's candidates).
// Status values: 1 success, 2 invalid equipment/material/config, 3 missing
// material stack, 4 save failure (rolled back).
inline constexpr uint16_t kCmdAlphaEquipSpirit = 0x4925;
inline constexpr uint16_t kScAlphaEquipSpirit = 0x4926;
inline constexpr uint8_t kAlphaEquipSpiritOk = 1;
inline constexpr uint8_t kAlphaEquipSpiritInvalid = 2;
inline constexpr uint8_t kAlphaEquipSpiritNoMaterial = 3;
inline constexpr uint8_t kAlphaEquipSpiritSaveFailed = 4;
// cs_alphaEquip_alphaRankUp 0x4920 {u64 itemUID, u16 selectCount,
// selectCount x {u32 itemID, u16 count}} -> 0x4921.
// PM_AlphaGerManager::sc_alphaEquip_alphaRankUp @0x12afe24 reads {u8 status,
// u64 itemUID} first and, only on status 1, {u16 newRank, u16 attrCount,
// attrCount x {u16 type, u64 value}}. Status: 1 success, 2 probability roll
// failed (materials still consumed), 3 invalid request/selection, 4 missing
// 32185 or selected scrolls, 5 save failure (rolled back). Selection is capped
// at 4 scrolls and, when any scroll is selected, total rate <= 9999 (per
// 10000); alphaequip_rankrate and scroll_rate supply the rates. Success raises
// ItemAlphaRank and reports the new rank's derived attrs.
inline constexpr uint16_t kCmdAlphaEquipAlphaRankUp = 0x4920;
inline constexpr uint16_t kScAlphaEquipAlphaRankUp = 0x4921;
inline constexpr uint8_t kAlphaEquipAlphaRankUpOk = 1;
inline constexpr uint8_t kAlphaEquipAlphaRankUpFailed = 2;
inline constexpr uint8_t kAlphaEquipAlphaRankUpInvalid = 3;
inline constexpr uint8_t kAlphaEquipAlphaRankUpNoMaterial = 4;
inline constexpr uint8_t kAlphaEquipAlphaRankUpSaveFailed = 5;
inline constexpr uint16_t kAlphaEquipAlphaRankMaxSelected = 4;
//   cs_alphaGer_up_enormous_exp 0x48C7 {u64 gerUID, u16 materialTID, u16 count}
//       -> 0x48C8 {u64 gerUID, u8 status}; on success the server pre-pushes
//       0x48B0 {u8 1, u64 gerUID + copyAlphaData body} plus item count frames.
//   0x48B0 is a push only (PM_AlphaGerManager::sc_alphaGer_update is an empty
//   shell; TK_GerManager::sc_alphaGer_update parses it), so it has no request.
inline constexpr uint16_t kScAlphaGerUpdate = 0x48B0;
inline constexpr uint16_t kCmdAlphaGerUpEnormousExp = 0x48C7;
inline constexpr uint16_t kScAlphaGerUpEnormousExp = 0x48C8;
inline constexpr uint8_t kAlphaGerUpEnormousOk = 0;
inline constexpr uint8_t kAlphaGerUpEnormousNoGer = 1;
inline constexpr uint8_t kAlphaGerUpEnormousNoConfig = 2;
inline constexpr uint8_t kAlphaGerUpEnormousMaxLevel = 3;
inline constexpr uint8_t kAlphaGerUpEnormousMismatch = 4;
inline constexpr uint8_t kAlphaGerUpEnormousNoMaterial = 5;
inline constexpr uint8_t kAlphaGerUpEnormousFailed = 6;
// cs_ger_sell (0x28AE) sends {u16 count, count x u64 gerUID}; 0x28AF answers
// {u8 status, [u16 n, n x {u8 kind=2, u16 typeID, u32 count}]}.
inline constexpr uint16_t kCmdGerSell = 0x28AE;   // -> 0x28AF
inline constexpr uint16_t kScGerSell = 0x28AF;
// ItemManager::sc_item_sell and TK_GerManager::sc_ger_sell share the three
// xml/description/item_sell_result status codes.
inline constexpr uint8_t kSellOk = 1;
inline constexpr uint8_t kSellMissing = 2;
inline constexpr uint8_t kSellUnsellable = 3;
inline constexpr uint16_t kSellMaxUids = 1000;
// cs_ger_intelligence_up_preview (0x2902) is {u64 gerUID} (the spirit's uid, not
// its type id; TK_GerManager::cs_ger_intelligence_up_preview @0x1ea34d4 writes
// one WriteUINT64). 0x2903 sc_ger_intelligence_up_preview @0x1ea35a4 reads
//   u64 gerUID (must echo the request: getGerDataByUID(uid) then
//                `ldr x0,[x0,#0x120]` with no null check, so a zero/unknown uid
//                is a SIGSEGV at 0x120 - the 2026-11-11 详情 crash),
//   u16 count, count x TK_ZItemAttribute::Read @0x1c91684 =
//                {u8 serverAttrType, u8 serverAttrId, u32 value}.
// The rows are the attribute gains the 资质 level grants: {u8 slotIndex,
// u8 clientAttrId, u32 value}, where clientAttrId goes through
// PM_DataHelper::serverAttrToClientAttr (which passes non-2..29 ids through) and
// is then looked up in xml/description/itematrribute.xml (1 = 攻击, 2 = 生命);
// see M18_GROWTH.md §4.2.
inline constexpr uint16_t kCmdGerIntelligencePreview = 0x2902;

// cs_ger_up_intelligence (0x2900) is the 资质 confirm button. TK_GerManager::
// cs_ger_up_intelligence @0x1fa31d0 writes {u64 gerUID, u64 materialGerUID,
// u32 itemId} -- the call site PM_NodeGerIntelligence::goIntelligenceUp
// @0x1b41f4c passes the panel's target spirit, the sacrificed spirit picked in
// the second card slot, and the item id of the exp item in the third slot.
// sc_ger_up_intelligence @0x1fa3070 reads
//   u8 status (0 = success -- the opposite of 0x28b7/0x28b9), then when 0
//   u64 gerUID, u8 intelligenceLv, u64 intelligenceExp
// and stores the two 资质 fields into the GerData; PM_NodeGerIntelligence::
// onServerMsgRecv then replays the "shengji" animation when the level grew.
inline constexpr uint16_t kCmdGerUpIntelligence = 0x2900;
// The 资质 upgrade needs ten of this item: PM_NodeGerIntelligence::onResetWnd
// @0x1b40d2c prints ItemManager::getItemEntityCount(0x4f66) as "%d/10" and
// greys the label out below ten, and PM_DataHelper::canIntelligenceUp
// @0x13504a4 bails when it is not above nine.
inline constexpr uint32_t kGerIntelligenceMaterialItemId = 0x4F66;  // 20326
inline constexpr uint32_t kGerIntelligenceMaterialCount = 10;

// cs_ger_eat (0x28b6) is the 升级 confirm button: TK_GerManager::cs_ger_eat
// @0x1fa24b0 writes {u64 gerUID, u32 berryItemId, u32 count}.  The call site
// TK_LayerBerryItemUse::addNum passes the tapped spirit's uid, the berry's item
// id and the use-count from the item node.  sc_ger_eat @0x1fad*** replies
// {u8 status, u64 gerUID}; status 1 is success and every other value shows a
// message, so only 1 is ever useful here.
inline constexpr uint16_t kCmdGerEat = 0x28B6;

// cs_ger_up_rank (0x28b8) is the 升星 confirm button.  TK_GerManager::
// cs_ger_up_rank @0x1fa2fec writes {u64 gerUID, u64 materialGerUID} -- the
// second value is the duplicate spirit sacrificed as material (0 from
// onRankUpClick, i.e. "not chosen yet").  sc_ger_up_rank @0x1fad5b0 replies
// {u8 status, u64 gerUID, u64 materialGerUID} and on status 1 the client calls
// removeGerByUID(material) and then re-requests cs_ger_detail for the kept uid.
inline constexpr uint16_t kCmdGerUpRank = 0x28B8;

// cs_ger_second_up_rank (0x28f8) is the 二转升星 button for spirits at quality
// 20..28 other than the transmigration segment 24. TK_GerManager::
// cs_ger_second_up_rank writes {u64 gerUID, u16 foodCount, foodCount x u64
// foodUID}; PM_NodeGerRankUpNewPanel fills the food list with non-light
// same-star quality-0 bodies and pays the `ger_rank_second` row selected by the
// template's `spconst` (7001/7002/7003) and the target's current quality.
// sc_ger_second_up_rank (0x28f9) is {u8 status, u64 gerUID} on status 1 and
// just {u8 status} on failure.
inline constexpr uint16_t kCmdGerSecondUpRank = 0x28F8;
inline constexpr uint8_t kGerSecondUpRankOk = 1;
inline constexpr uint8_t kGerSecondUpRankFailed = 2;

// cs_ger_second_transmigration (0x28fc) is the milestone 二转换体 button for
// spirits at quality 24 or 29 (the gaps in `ger_rank_second`). TK_GerManager::
// cs_ger_second_transmigration writes {u64 gerUID}; the template's
// `general.rankgod1` (quality 24) or `general.ranksaint1` (quality 29) selects
// one `xml/ger_rank_god` row whose items are all consumed to raise star by 1.
// sc_ger_second_transmigration (0x28fd) is the single status byte (1 success,
// 2 failure).
inline constexpr uint16_t kCmdGerSecondTransmigration = 0x28FC;
inline constexpr uint8_t kGerSecondTransmigrationOk = 1;
inline constexpr uint8_t kGerSecondTransmigrationFailed = 2;

// cs_ger_batch_uprank (0x28fa) is the multi-food ordinary evolution button
// for spirits below quality 20. TK_GerManager::cs_ger_batch_uprank writes
// {u64 gerUID, u16 materialCount, materialCount x u64 materialGerUID};
// PM_NodeGerRankUpNewPanel fills the list with quality-0, level<=1,
// non-light same-gestar spirits and `xml/ger_rank` charges the coin plus
// 20071 星之砂 (itemcost) for every quality step crossed. sc_ger_batch_uprank
// (0x28fb) is {u8 status, u64 gerUID} on status 1 and {u8 status} otherwise.
inline constexpr uint16_t kCmdGerBatchUpRank = 0x28FA;
inline constexpr uint8_t kGerBatchUpRankOk = 1;
inline constexpr uint8_t kGerBatchUpRankFailed = 2;
inline constexpr uint32_t kGerRankSandItemId = 20071;

// cs_pinkger_up_rank (0x35e9) is the 闪光升阶 button for supergeneral spirits
// (xml/supergeneral `super_star` != 0). TK_GerManager::cs_pinkger_up_rank
// writes {u64 gerUID, u16 foodCount, foodCount x u64 foodUID}; the selected
// row of `xml/superger_rank` by (target type, current quality) charges coin
// 20007, item stacks, and matching super-spirit food. sc_pinkger_up_rank
// (0x35ea) is {u8 status, u64 gerUID} on status 1 and {u8 status} otherwise.
inline constexpr uint16_t kCmdGerPinkGerUpRank = 0x35E9;
inline constexpr uint8_t kGerPinkGerUpRankOk = 1;
inline constexpr uint8_t kGerPinkGerUpRankFailed = 2;

// 闪光分支升阶 cs_pinkger_branch_up_rank (0x35fd): PM_NodeGerRankUpNewPanel
// sends {u64 gerUID, u16 branchTypeID, u16 foodCount, foodCount x u64 foodUID}
// after the evolution_more branch card is chosen. The target keeps the
// superger_rank cost of its current (type, quality), is replaced by a new uid
// of branchTypeID at star+1, and sc_pinkger_branch_up_rank (0x35fe) answers
// {u8 status, u64 oldUID, u64 newUID} on success or {u8 status} otherwise.
inline constexpr uint16_t kCmdGerPinkGerBranchUpRank = 0x35FD;
inline constexpr uint8_t kGerPinkGerBranchUpRankOk = 1;
inline constexpr uint8_t kGerPinkGerBranchUpRankFailed = 2;

// 小百变怪换体 cs_ger2_exchange (0x47e7) is the SR exchange panel: the
// request is {u64 gerUID, u32 targetGerTypeID}; sc_ger2_exchange (0x47e8)
// is {u8 status} (1 success, anything else rejected). Only 小百变怪 (37350)
// can be transformed, it must not be in the formation, on the homestead or in
// home_cirrus, and the target must be one of getSRGerListByRank's candidates.
inline constexpr uint16_t kCmdGer2Exchange = 0x47E7;
inline constexpr uint8_t kGer2ExchangeOk = 1;
inline constexpr uint8_t kGer2ExchangeFailed = 2;
inline constexpr uint32_t kGerExchangeSourceTypeId = 37350;

// 水晶 (cs_crystal_info 0x533a -> 0x533b, cs_crystal_uplevel 0x5335 -> 0x5336,
// cs_crystal_uprank 0x5337 -> 0x5338). Crystals are per-spirit entries from
// xml/crystal; slot 5 is type 6 for physical spirits and type 12 otherwise.
// info replies {u8 status, u64 gerUID, u8 physicsFlag, u16 count, rows}, where
// a row is {u8 type, u8 rank, u16 level, u64 levelExp, u64 rankExp}. uplevel /
// uprank requests are {u8 crystalType, u64 amount, u64 gerUID}: amount is gold
// for level (1 gold = 1 level exp) or count of item 32024 for rank. Success
// replies {u8 status, u8 selection, u64 gerUID, row}.
inline constexpr uint16_t kCmdGerCrystalInfo = 0x533A;
inline constexpr uint16_t kCmdGerCrystalUpLevel = 0x5335;
inline constexpr uint16_t kCmdGerCrystalUpRank = 0x5337;
inline constexpr uint8_t kGerCrystalOk = 1;
inline constexpr uint8_t kGerCrystalFailed = 2;
inline constexpr uint32_t kGerCrystalMaterialItemId = 32024;
inline constexpr uint8_t kGerCrystalMaxRank = 7;
inline constexpr uint8_t kGerCrystalSlotCount = 11;

// 灵源装备额外 Z 属性 (TK_GerManager::cs_soulEquip_extra_z_attr 0x60ED ->
// sc_soulEquip_extra_z_attr 0x60EE). Request {u64 targetID, u8 src}; reply
// {u8 src, u64 targetID, u16 count, count x {u8 slot, u8 serverAttr, u32 value}}.
// src == 1 targets the formation extra-attr map (every spirit or trainer 1000);
// src == 2 targets the world-rank map. Every equipped Type 115..118 item on
// trainer slots 111..114 contributes its six `item_soul_attr` word rows to each
// spirit, summed by server attribute id.
inline constexpr uint16_t kCmdSoulEquipExtraZAttr = 0x60ED;
inline constexpr uint16_t kScSoulEquipExtraZAttr = 0x60EE;
inline constexpr uint64_t kSoulEquipTrainerId = 1000;
inline constexpr uint8_t kSoulEquipSlotMin = 111;
inline constexpr uint8_t kSoulEquipSlotMax = 114;

// 觉醒 (M46f phase 2): four client commands from TK_GerManager. Each reply is
// {u8 status, ...} where status 1 means success.
//   cs_awake_ger 0x5079 {u64 gerUID, u8 slot} -> sc_awake_ger 0x507A
//     {u8 status, u32 skillID, u64 gerUID, u8 slot}
//   cs_awake_recast_ger 0x507B {u64 gerUID, u8 slot, u8 count} -> 0x507C
//     {u8 status, u16 count, count x u32 skillID, u64 gerUID, u8 slot}
//   cs_awake_exchange_skill 0x507D {u64 gerUID, u8 slot, u32 skillID} -> 0x507E
//     {u8 status, u64 gerUID, u8 slot, u32 skillID}
//   cs_awake_cancel_skill 0x5080 {u64 gerUID, u8 slot} -> 0x5081
//     {u8 status, u64 gerUID, u8 slot}
inline constexpr uint16_t kCmdAwakeGer = 0x5079;
inline constexpr uint16_t kCmdAwakeRecastGer = 0x507B;
inline constexpr uint16_t kCmdAwakeExchangeSkill = 0x507D;
inline constexpr uint16_t kCmdAwakeCancelSkill = 0x5080;

// 奖章 (M46g): PM_MedalManager client commands and replies. `p_medal_info` is
// {u64 uid, u64 wornGerUid, u8 slot, u32 itemId, u16 x3, u8 kind,
//  u16 n×{u8,u64}, u16 n×u32, u16 n×{u8,u64}, u16 n×{u16,u64}}.
inline constexpr uint16_t kCmdMedalInfo = 0x4D59;
inline constexpr uint16_t kScMedalInfo = 0x4D5A;
inline constexpr uint16_t kCmdMedalHandbook = 0x4D5B;
inline constexpr uint16_t kScMedalHandbook = 0x4D5C;
inline constexpr uint16_t kCmdMedalGetList = 0x4D5D;
inline constexpr uint16_t kScMedalGetList = 0x4D5E;
inline constexpr uint16_t kCmdMedalGet = 0x4D5F;
inline constexpr uint16_t kScMedalGet = 0x4D60;
inline constexpr uint16_t kScMedalTaskProgress = 0x4D61;
inline constexpr uint16_t kCmdMedalPsionics = 0x4D62;
inline constexpr uint16_t kScMedalPsionics = 0x4D63;
inline constexpr uint16_t kCmdMedalActive = 0x4D64;
inline constexpr uint16_t kScMedalAdd = 0x4D66;
inline constexpr uint16_t kScMedalRemove = 0x4D67;
inline constexpr uint16_t kCmdMedalWear = 0x4D68;
inline constexpr uint16_t kScMedalWear = 0x4D69;
inline constexpr uint16_t kCmdMedalTrans = 0x4D6A;
inline constexpr uint16_t kScMedalTrans = 0x4D6B;
inline constexpr uint16_t kCmdMedalUp = 0x4D6C;
inline constexpr uint16_t kCmdMedalBreak = 0x4D6E;
inline constexpr uint16_t kCmdMedalDestroy = 0x4D70;
inline constexpr uint16_t kScMedalDurable = 0x4D72;

// Server-side growth curve.  The real per-level table has not been located yet
// (xml/general carries the base stats but no exp curve), so this slice uses one
// documented rule and the client just renders whatever level/exp we report.
inline constexpr uint32_t kGerExpPerBerry = 100;
inline constexpr uint16_t kGerMaxLevel = 100;
inline constexpr uint16_t kCmdGerLieuPosList = 0x28D2;
inline constexpr uint16_t kCmdGerLieuInfoList = 0x28DB;
// 队伍标签/图标 (M54 A2 切片 13, PM_NewTeamManager, schema v81):
//   0x28C0 cs_ger_set_icon {u16 n, n x (u8 tag, u8 icon)} -> 0x28C1 empty
//   0x28C2 cs_ger_buy_tag {u8 tag} -> 0x28C3 {u8 status} (1 ok, 2 diamond
//       short, 3 invalid/max; 0x28C3 also ends the client's waiting toast)
//   0x28C4 cs_ger_set_tag {u8 tag, u16 main n, rows, u16 lieu n, rows,
//       u8 formationType} -> 0x28C5 {u8 status} (1 saved, 2/3 invalid)
//   0x28C6 cs_ger_change_tag {u8 tag} -> 0x28C7 {u8 status, posList,
//       lieuList, u8 formationType} (1 applied, 2 invalid)
//   0x28CF cs_ger_saved_tag {u8 tag} -> 0x28D0 {u16 main n, rows, u16 lieu n,
//       rows, u8 formationType} or {u16 0} when the tag has no saved team
// The four request->reply pairs are all generic request+1.
inline constexpr uint16_t kCmdGerSetIcon = 0x28C0;
inline constexpr uint16_t kScGerSetIcon = 0x28C1;
inline constexpr uint16_t kCmdGerBuyTag = 0x28C2;
inline constexpr uint16_t kScGerBuyTag = 0x28C3;
inline constexpr uint16_t kCmdGerSetTag = 0x28C4;
inline constexpr uint16_t kScGerSetTag = 0x28C5;
inline constexpr uint16_t kCmdGerChangeTag = 0x28C6;
inline constexpr uint16_t kScGerChangeTag = 0x28C7;
inline constexpr uint16_t kCmdGerSavedTag = 0x28CF;
inline constexpr uint16_t kScGerSavedTag = 0x28D0;
inline constexpr uint8_t kTeamTagSetOk = 1;
inline constexpr uint8_t kTeamTagSetFailed = 2;
inline constexpr uint8_t kTeamTagBuyOk = 1;
inline constexpr uint8_t kTeamTagBuyNoDiamond = 2;
inline constexpr uint8_t kTeamTagBuyInvalid = 3;
inline constexpr uint8_t kTeamTagChangeOk = 1;
inline constexpr uint8_t kTeamTagChangeFailed = 2;
// Local closed-loop cost: the client reads text 23000002 into
// PM_NodeNewTeamChooseIcon+0x200 and gates cs_ger_buy_tag on
// getGold()+getGoldBoune() >= cost; the language asset is not present in the
// reverse bundle, so the server uses one documented constant per unlocked tag.
inline constexpr int64_t kTeamTagBuyDiamondCost = 100;
inline constexpr size_t kTeamTagMaxMainMembers = 8;
inline constexpr size_t kTeamTagMaxLieuMembers = 128;
inline constexpr size_t kTeamTagMaxItemRows = 128;
inline constexpr size_t kTeamTagMaxDiamondRows = 16;
// 精灵皮肤 (M54 A2 切片 14, PM_GerSkinManager, schema v82):
//   0x28BC cs_ger_skin_list {u64 gerUID} -> 0x28BD sc_ger_skin_list
//     {u64 gerUID, u16 n, n x u32 skinID, u16 n, n x u32 state}
//     (state 0 unowned, 1 owned, 2 selected; the client re-forces 2 on the
//     selected skin)
//   0x28F6 cs_ger_skin_select {u64 gerUID, u32 skinID} -> 0x28F7
//     {u8 status, [u64 gerUID, u32 skinID] when status == 1}
//   0x28D1 sc_ger_skin_unlock {u32 skinID} is a push sent after cs_item_use
//     unlocks a skin item; there is no working cs_ger_skin_unlock caller.
// 0x28F6 collides with TK_GerManager::cs_ger_set_body (u64,u8, callers=0)
// and 0x2900 collides with cs_ger_up_intelligence (already implemented), so
// only the two active skin commands are wired; the collision is frozen in
// M54_CLOSURE_SCOPE.md §6.
inline constexpr uint16_t kCmdGerSkinList = 0x28BC;
inline constexpr uint16_t kScGerSkinList = 0x28BD;
inline constexpr uint16_t kCmdGerSkinSelect = 0x28F6;
inline constexpr uint16_t kScGerSkinSelect = 0x28F7;
inline constexpr uint16_t kScGerSkinUnlock = 0x28D1;
inline constexpr uint8_t kGerSkinOk = 1;
inline constexpr uint8_t kGerSkinFailed = 2;
// 精灵特训 (M54 A3 切片 15, PM_SpecialTrainingManager, xml/sPractice). Every
// reply is request + 1. The client's `sc_special_training_info` 0x5BCE is also
// pre-pushed before a state-changing reply so the open panels rebuild the room
// roster/buff list before applying the animation check in 0x5BD4.
//   0x5BCD cs_special_training_info {u64 gerUID} -> 0x5BCE
//          {u64 gerUID, u16 roomCount, rooms, u32 retrieveCost,
//           u32 refreshCost, u32 refreshTime}
//   0x5BCF cs_special_training_refresh {u64,u8 room} -> 0x5BD0
//          {u64,u8 room,u8 status}
//   0x5BD1 cs_special_training_fight {u64,u8 room,u32 instructor,u32 token,
//           u8 index} -> 0x5BD2 {u64,u8,u32,u8,u8 status[, u16 fights +
//           structDatas, u16 rewards + p_rewardValue]}
//   0x5BD3 cs_special_training_study {u64,u8,u32,u32,u8} -> 0x5BD4
//          {u64,u8,u32,u8,u8 status}
//   0x5BD5 cs_special_training_retrieve {u64,u8 room,u32 instructor,
//           u32 count} -> 0x5BD6 {u64,u8,u32,u8 status,u32 count}
// Room record: u8 roomId, u16 masters, masters, u16 buffs, buffs,
// u32 proficiency, u32 levelThreshold, u8 level. Master record: u32
// instructorId, u32 monsterTid, u8 quality, u16 rewards + p_rewardValue,
// u16 costs + p_rewardValue, u8 active. Buff record: u32 instructorId,
// u32 stack.
inline constexpr uint16_t kCmdSpecialTrainingInfo = 0x5BCD;
inline constexpr uint16_t kScSpecialTrainingInfo = 0x5BCE;
inline constexpr uint16_t kCmdSpecialTrainingRefresh = 0x5BCF;
inline constexpr uint16_t kScSpecialTrainingRefresh = 0x5BD0;
inline constexpr uint16_t kCmdSpecialTrainingFight = 0x5BD1;
inline constexpr uint16_t kScSpecialTrainingFight = 0x5BD2;
inline constexpr uint16_t kCmdSpecialTrainingStudy = 0x5BD3;
inline constexpr uint16_t kScSpecialTrainingStudy = 0x5BD4;
inline constexpr uint16_t kCmdSpecialTrainingRetrieve = 0x5BD5;
inline constexpr uint16_t kScSpecialTrainingRetrieve = 0x5BD6;
// No decoded table carries the 特训 costs/thresholds; the client renders the
// values the server puts on the wire (getRefreshCost/getRetrieveCost/
// getRefreshTime and room+0x40/+0x44/+0x48) and only checks them against the
// role diamond balance and the tutorial rule text in functionType 847.
inline constexpr uint32_t kSpecialTrainingStudyItemId = 20323;  // 特训学习器
inline constexpr uint32_t kSpecialTrainingStudyItemCount = 1;
inline constexpr uint32_t kSpecialTrainingMonsterTid = 5020;
inline constexpr uint8_t kSpecialTrainingMonsterQuality = 0;
inline constexpr uint32_t kSpecialTrainingRefreshDiamondCost = 50;
inline constexpr uint32_t kSpecialTrainingRetrieveDiamondCost = 20;
inline constexpr int64_t kSpecialTrainingRefreshIntervalSeconds = 6 * 3600;
inline constexpr uint8_t kSpecialTrainingMaxLevel = 10;
inline constexpr uint32_t kSpecialTrainingProficiencyPerLevel = 10;
inline constexpr uint32_t kSpecialTrainingMaxProficiency =
    static_cast<uint32_t>(kSpecialTrainingMaxLevel) *
    kSpecialTrainingProficiencyPerLevel;
inline constexpr uint32_t kSpecialTrainingNormalFightItemCount = 1;
inline constexpr uint32_t kSpecialTrainingUltimateFightItemCount = 3;
// 双打联赛 (M54 A3 切片 16, PM_DoubleBattleManager + TK_GroupData).
// Requests/replies (all request+1 except the 0x52EC match push):
//   0x502A cs_generalteam_info {} -> 0x502B sc_generalteam_info
//   0x52D3 cs_doublematch_lineup {} -> 0x52D4 sc_doublematch_lineup
//   0x52D8 cs_doublematch_update_lineup {u16 n, n x {u64 gerUID, u32 pos}}
//          -> 0x52D9 sc_doublematch_update_lineup
//   0x52DB cs_doublematch_sign {} -> 0x52DC sc_doublematch_sign {u8 status}
//   0x52DD cs_doublematch_cancel {} -> 0x52DE sc_doublematch_cancel {u8 status}
//   0x52DF cs_doublematch_times_buy {} -> 0x52E0 {u8 status[,u16 can,u32 cost]}
//   0x52E1 cs_doublematch_roleinfo {} -> 0x52E2 {u8 status, u8 rankType,
//          u16 rankLevel, u32 score, u32 canBattleTime, u32 nextBuyCost,
//          u32 seasonTime, u32 rankNum, u32 maxTime, u32 localRank,
//          u32 lastRank, u8 lastGrade, u16 lastGradeLevel, u32 lastScore}
//   0x52E3 cs_doublematch_rankinfo {u8 listType, u32 page, u32 count}
//          -> 0x52E4 {u8 status[,u8 listType,u32 page,u16 n,n x roleRow,u32 total]}
//   0x52E7 cs_doublematch_record_list {u32 cursor, u8 listType, u32 count}
//          -> 0x52E8 {u8 status[,u16 n, n x matchUnit], u32 nextCursor,
//          u8 listType, u32 total}
//   0x52E9 cs_doublematch_replay {u64 recordID} -> 0x52EA {u8 status
//          [, fightStruct, u8 flag0, u8 flag1]}
//   0x52EC sc_doublematch_fight push {u16 4, 4 x roleRow, u8 flag0, u8 flag1,
//          fightStruct, u32 timestamp}
// roleRow: u32 roleID, string name, u8 sex, u8 title, u8 head? (u32),
//   u16 level, u32 serverID, u8 rankType, u16 rankLevel, u32 score,
//   u32 rankNum, u32 scoreChange, u8 vip.
inline constexpr uint16_t kCmdGeneralTeamInfo = 0x502A;
inline constexpr uint16_t kScGeneralTeamInfo = 0x502B;
inline constexpr uint16_t kCmdDoubleMatchLineup = 0x52D3;
inline constexpr uint16_t kScDoubleMatchLineup = 0x52D4;
inline constexpr uint16_t kCmdDoubleMatchUpdateLineup = 0x52D8;
inline constexpr uint16_t kScDoubleMatchUpdateLineup = 0x52D9;
inline constexpr uint16_t kCmdDoubleMatchSign = 0x52DB;
inline constexpr uint16_t kScDoubleMatchSign = 0x52DC;
inline constexpr uint16_t kCmdDoubleMatchCancel = 0x52DD;
inline constexpr uint16_t kScDoubleMatchCancel = 0x52DE;
inline constexpr uint16_t kCmdDoubleMatchTimesBuy = 0x52DF;
inline constexpr uint16_t kScDoubleMatchTimesBuy = 0x52E0;
inline constexpr uint16_t kCmdDoubleMatchRoleInfo = 0x52E1;
inline constexpr uint16_t kScDoubleMatchRoleInfo = 0x52E2;
inline constexpr uint16_t kCmdDoubleMatchRankInfo = 0x52E3;
inline constexpr uint16_t kScDoubleMatchRankInfo = 0x52E4;
inline constexpr uint16_t kCmdDoubleMatchRecordList = 0x52E7;
inline constexpr uint16_t kScDoubleMatchRecordList = 0x52E8;
inline constexpr uint16_t kCmdDoubleMatchReplay = 0x52E9;
inline constexpr uint16_t kScDoubleMatchReplay = 0x52EA;
inline constexpr uint16_t kScDoubleMatchFight = 0x52EC;
// No decoded table carries the double-battle daily count, gold price or
// score delta: the client renders them from the wire and compares the price
// against role gold + bound gold (onBuyClick). Closed-loop constants:
inline constexpr uint32_t kDoubleBattleDailyTimes = 5;
inline constexpr uint32_t kDoubleBattleMaxTimesCap = 20;
inline constexpr uint32_t kDoubleBattleBuyCostBase = 10000;
inline constexpr uint32_t kDoubleBattleBuyCostStep = 5000;
inline constexpr uint32_t kDoubleBattleWinScore = 30;
inline constexpr uint32_t kDoubleBattleLoseScore = 10;
inline constexpr int64_t kDoubleBattleSeasonSeconds = 7 * 24 * 3600;
inline constexpr size_t kDoubleBattleRecordLimit = 20;
inline constexpr size_t kDoubleBattleLineupLimit = 6;
inline constexpr uint8_t kDoubleBattleSignOk = 1;
inline constexpr uint8_t kDoubleBattleSignAlready = 3;
inline constexpr uint8_t kDoubleBattleSignNoTimes = 5;
inline constexpr uint8_t kDoubleBattleSignNoLineup = 7;
inline constexpr uint8_t kDoubleBattleBuyOk = 1;
inline constexpr uint8_t kDoubleBattleBuyNoGold = 2;
inline constexpr uint8_t kDoubleBattleBuyMax = 3;
// 赏金/史诗副本 (M54 A3 切片 17, PM_BountyManager 0x3BC7..0x3BD4).
// Requests/replies (all request+1):
//   0x3BC7 cs_bounty_self_info {} -> 0x3BC8 {u16 3,
//          3 x {u8 remaining, u8 bought, u8 type},
//          u16 n, n x {u16 chapterID, u8 opened, u8 passed, u8 rewarded},
//          u16 priceCount, priceCount x u16 price, u32 freshTime,
//          u16 m, m x {u16 chapterID, u64 nowBlood, u64 totalBlood}}
//   0x3BCA cs_bounty_changllenge {u16 chapterID, u8 type} -> 0x3BCB
//          {u8 status[, u16 chapterID, fightStruct, u16 chapterID,
//           u64 nowBlood, u64 totalBlood]}
//   0x3BCC cs_bounty_buy_times {u8 type, u8 count} -> 0x3BCD
//          {u8 status[, u8 type, u32 remaining, u32 bought]}
//   0x3BCE cs_bounty_buy_get_reward {u16 rewardID, u8 type} -> 0x3BCF
//          {u8 status[, u16 rewardRows, rewardRows x PM_RewardInfo]}
//   0x3BD3 cs_bounty_get_unlock {} -> 0x3BD4 {u8 unlockedTier}
inline constexpr uint16_t kCmdBountySelfInfo = 0x3BC7;
inline constexpr uint16_t kScBountySelfInfo = 0x3BC8;
inline constexpr uint16_t kCmdBountyChallenge = 0x3BCA;
inline constexpr uint16_t kScBountyChallenge = 0x3BCB;
inline constexpr uint16_t kCmdBountyBuyTimes = 0x3BCC;
inline constexpr uint16_t kScBountyBuyTimes = 0x3BCD;
inline constexpr uint16_t kCmdBountyBuyGetReward = 0x3BCE;
inline constexpr uint16_t kScBountyBuyGetReward = 0x3BCF;
inline constexpr uint16_t kCmdBountyGetUnlock = 0x3BD3;
inline constexpr uint16_t kScBountyGetUnlock = 0x3BD4;
// No local table carries the bounty attempt price ladder: the client fills its
// 100-entry short array straight from sc_bounty_self_info (+0x120) and
// getBuyNeed indexes it with the bought count (+0x208), while the generic
// 买次数 dialog checks the returned number against role gold. Closed-loop
// constant: 10 gold per purchase for 10 purchases, +5 every ten, capped at 50.
inline constexpr uint32_t kBountyPriceCount = 100;
inline constexpr uint32_t kBountyFreeTimes = 10;
inline constexpr uint32_t kBountyBossHp = 1000;
inline constexpr int64_t kBountyCycleSeconds = 3 * 24 * 3600;
inline constexpr uint8_t kBountyStatusOk = 1;
inline constexpr uint8_t kBountyStatusNoTimes = 2;
inline constexpr uint8_t kBountyStatusLocked = 3;
inline constexpr uint8_t kBountyStatusInvalid = 4;
inline constexpr uint8_t kBountyStatusSaveFailed = 5;
inline uint32_t BountyPriceForIndex(uint32_t index) {
  const uint32_t price = 10 + (index / 10) * 5;
  return price > 50 ? 50 : price;
}
inline constexpr uint16_t kCmdFormationEffect = 0x46BC;
inline constexpr uint16_t kCmdBattleProgress = 0x27D9;
// cs_battle_info (0x27DB) is {u8 type, u16 chapterId}. The second field is the
// chapter id (PM_ChapterInterface::onEntryClicked @0x120fe48 reads +0x2c of the
// chapter interface and passes it to cs_battle_info @0x1189c88); the reply
// 0x27DC is u8 type, u16 chapterId, u8 perfect, u16 n × PM_DungeonInfo, u16
// totalDungeon, u16 starRewarded (PM_ChapterInterface::sc_battle_info).
inline constexpr uint16_t kCmdBattleInfo = 0x27DB;
inline constexpr uint16_t kCmdBattleChallenge = 0x27DE;
inline constexpr uint16_t kCmdBattleStarReward = 0x27E9;
inline constexpr uint16_t kCmdBattleObtainBossReward = 0x27F1;
inline constexpr uint16_t kCmdBattleResetDungeon = 0x27EB;
// Special dungeons (xml/chapter/chapter_special.xml: elite/treasure/adventure)
// use their own family instead of cs_battle_info. The client sends 0x27FE with
// an empty body and gets the whole list on 0x2800
// (PM_AbsolvedInterface::sc_battle_elite @0x118a894); 0x2801/0x2803 ask for one
// dungeon's reward preview (0x2802) or a refresh (0x2804).
inline constexpr uint16_t kCmdBattleElite = 0x27FE;
inline constexpr uint16_t kCmdBattleEliteGet = 0x2801;
inline constexpr uint16_t kCmdBattleEliteRefresh = 0x2803;
// Sweeping a cleared dungeon: cs_battle_dungeon_raids (0x27E6) is {u16
// dungeonId} (PM_LayerDungeonUnit::onSweepClicked @0x149b06c), reply 0x27E7
// (PM_LayerDungeonUnit::sc_battle_dungeon_raids @0x149b568) is u8 status, and on
// status 1 a u8 attempt decrement (the client subtracts it from leftTime and
// restTimes, not from energy -- energy arrives via 0x2782) plus u16 n and n
// p_reward blocks. The status codes are the text ids the client maps them to.
inline constexpr uint16_t kCmdBattleDungeonRaids = 0x27E6;
inline constexpr uint8_t kRaidStatusOk = 1;
inline constexpr uint8_t kRaidStatusNoEnergy = 2;   // 体力不足
inline constexpr uint8_t kRaidStatusNoTimes = 3;    // 冒险次数不足
inline constexpr uint8_t kRaidStatusNotPerfect = 4; // 该关卡没完成3星通过
inline constexpr uint8_t kRaidStatusLocked = 5;     // 该关卡未解锁
inline constexpr uint8_t kRaidStatusNoVip = 6;      // vip等级不足
inline constexpr uint8_t kRaidStatusNoLevel = 7;    // 等级不足

// Shop (M9 slice 2). cs_shop_buy_num (0x29CD, empty body) is sent once from// PM_LoadingManager::onEnterGame and the reply 0x29CE
// (TK_ShopManager::sc_shop_buy_num @0x1e62cc8) is u16 n followed by n records:
// u16 shopId, u16 goodsId, u16 bought, u16 limit, u8 refreshType. The 4th u16 is
// read into a stack slot and dropped by this client; send the table's BuyNum so
// the record keeps its shape. cs_shop_buy (0x29D0) is {u16 shopId, u16 goodsId,
// u16 num} (TK_ShopManager::cs_shop_buy @0x1e62dfc) and 0x29D1
// (sc_shop_buy @0x1e62ffc) reads a single u8 status: 1 = success (the client then
// adds num to its local counter), 2..18 = a text from the purchase error block.
inline constexpr uint16_t kCmdShopBuyNum = 0x29CD;
inline constexpr uint16_t kCmdShopBuy = 0x29D0;
// Remaining TK_ShopManager commands (109 商店补齐):
//   cs_shop_encounter 0x29D6 (empty) -> 0x29D7
//   cs_shop_refresh 0x29E0 {u16 shopId} -> 0x29E1
//   cs_shop_family_limit_info 0x29E2 (empty) -> 0x29E3
//   cs_shop_family_lilmit_buy 0x29E4 {signed char shopId} -> 0x29E5
//   cs_shop_seed 0x29E7 (empty) -> 0x29E8
//   cs_shop_set_pay_type 0x29EC {u32,u32,u16 n + n u32} -> 0x29ED (empty)
//   cs_role_newLimit_all 0x2657 (empty) -> 0x2658
//   cs_activity_get_payExt_info 0x2EBC (empty) -> 0x2793 {u32 payInfoId}
inline constexpr uint16_t kCmdShopEncounter = 0x29D6;
inline constexpr uint16_t kCmdShopRefresh = 0x29E0;
inline constexpr uint16_t kCmdShopFamilyLimitInfo = 0x29E2;
inline constexpr uint16_t kCmdShopFamilyLimitBuy = 0x29E4;
inline constexpr uint16_t kCmdShopSeed = 0x29E7;
inline constexpr uint16_t kCmdShopSetPayType = 0x29EC;
inline constexpr uint16_t kCmdRoleNewLimitAll = 0x2657;
inline constexpr uint16_t kCmdActivityGetPayExtInfo = 0x2EBC;
// The two synthesized encounter shops (see catalog.hpp) plus the refresh costs
// and cooldown this server uses. 6666's quick refresh is gated client-side on
// 50 diamonds + bound gold (`TK_ShopMystery::onQuickFreeClick`); 50000's refresh
// is gated on getCurrency(6) >= getUnionCoinRefresh(), which is the trailing
// u32 of sc_shop_encounter. Both are server-side costs: a paid refresh deducts
// them and advances the persisted countdown.
inline constexpr uint32_t kUnionShopRefreshCost = 50;
inline constexpr uint32_t kMysteryShopRefreshCostDiamond = 50;
inline constexpr uint32_t kShopRefreshCooldownSec = 6 * 3600;
// Guild-limit shop (cs_shop_family_limit_info / cs_shop_family_lilmit_buy)
// status bytes. Only 1 has a success payload (1 byte for buy, rows for info).
inline constexpr uint8_t kFamilyLimitOk = 1;
inline constexpr uint8_t kFamilyLimitUseLimit = 2;
inline constexpr uint8_t kFamilyLimitNoUnionCoin = 3;
inline constexpr uint8_t kFamilyLimitNoRow = 6;
// 扭蛋/宝箱商店 (`TK_ShopManager`, function type 68 gashapon panel):
// cs_box_shop_info 0x2EE7 builds the three box cards, cs_box_get_spirit_equip_count
// 0x2EEB fills their currency item ids, cs_box_free_info 0x2EEF carries the daily
// free counts, cs_box_free_open 0x2EF1 takes one free pull, and cs_box_shop
// 0x2EE3 is the paid pull. Replies are request + 1.
inline constexpr uint16_t kCmdBoxShop = 0x2EE3;
inline constexpr uint16_t kCmdBoxShopInfo = 0x2EE7;
inline constexpr uint16_t kCmdBoxGetSpiritEquipCount = 0x2EEB;
inline constexpr uint16_t kCmdBoxFreeInfo = 0x2EEF;
inline constexpr uint16_t kCmdBoxFreeOpen = 0x2EF1;
// 礼盒开箱 / 奖池刷新时间 (M27 slice 2): cs_box_item 0x2EE1 {u16 itemId}
// -> 0x2EE2, cs_box_item_multi 0x2EED {u16 itemId, u32 count} -> 0x2EEE,
// cs_box_shopboxdtl 0x2EF4 (empty) -> 0x2EF5 (9 x u32 refresh timestamps).
inline constexpr uint16_t kCmdBoxItem = 0x2EE1;
inline constexpr uint16_t kCmdBoxItemMulti = 0x2EED;
inline constexpr uint16_t kCmdBoxShopBoxDtl = 0x2EF4;
// 旧版扭蛋面板剩余四条 (M27 legacy): 0x2EF6 cs_box_shop_view -> 0x2EF7,
// 0x2EF8 cs_box_shop_refresh -> 0x2EF9, 0x2EFA cs_box_shop_get -> 0x2EFB,
// 0x2EFC cs_box_free_get -> 0x2EFD. The old PM_LayerCardBoxShop UI is dead in
// this client build (see M27_GACHA.md §7); the frames are served at protocol
// level with deterministic offers keyed by role_daily 17..25.
inline constexpr uint16_t kCmdBoxShopView = 0x2EF6;
inline constexpr uint16_t kCmdBoxShopRefresh = 0x2EF8;
inline constexpr uint16_t kCmdBoxShopGet = 0x2EFA;
inline constexpr uint16_t kCmdBoxFreeGet = 0x2EFC;
// 传奇扭蛋 (function type 802, PM_TicketInterface):
//   cs_box_ticket_info 0x2F00 (empty) -> sc_box_ticket_info 0x2F01
//     {u16 costOne, u16 costTen} (PM_TicketInterface::sc_box_ticket_info
//     @0x1d08cac stores them at +0x30/+0x32; PM_LayerTicketMain prints X %d).
//   cs_box_ticket_shop 0x2EFE {u8 mode} -> sc_box_ticket_shop 0x2EFF
//     {u8 status, on 1: u16 count, count x {u8 type, u32 value}}.
//     mode 1 = one pull, mode 2 = ten pulls; status 2 is the client's failure
//     branch. type 7 is a spirit row (packed id << 16 | count), type 6 an item
//     row, and types 1..5 the fixed currencies the parser maps to 20007/8/6/5/4.
//   sc_role_update_ticket 0x27B3 = {u32 ticket} (TK_RoleData::sc_role_update_ticket
//     @0x1f3b938 writes +0x19c), pushed before the shop reply so the panel's
//     onResetWnd redraws the wallet immediately.
// The shipped client has no ticket price/reward table (only the banner spirit
// list xml/item/showGer), so the costs and draw pool are the server's own model
// documented in M27_GACHA.md §8.
inline constexpr uint16_t kCmdBoxTicketInfo = 0x2F00;
inline constexpr uint16_t kCmdBoxTicketShop = 0x2EFE;
inline constexpr uint16_t kScBoxTicketInfo = 0x2F01;
inline constexpr uint16_t kScBoxTicketShop = 0x2EFF;
inline constexpr uint16_t kScRoleUpdateTicket = 0x27B3;
inline constexpr uint16_t kTicketCostOne = 280;
inline constexpr uint16_t kTicketCostTen = 2800;
// 概率公示 (PM_RateManager): cs_rate_info 0x5B69 -> sc_rate_info 0x5B6B
// (u16 count + {u8 classId, string name}), cs_rate_class 0x5B6C -> 0x5B6F
// ({u8 classId, u16 groupCount, group...}), cs_rate_search 0x5B70 -> 0x5B71
// (echo {u16 idCount, u32 ids[], string keyword} + u16 groupCount + groups).
// A group row carries {u32 id, string name, u16 itemCount, item...}; an item
// row carries {u32 id, string name, u16 probability (0.01% units), u32 count,
// u8 type (1=item, else spirit)}. The shipped client has no local probability
// table, so this serves the self-built gacha/box model documented in M27_GACHA.
inline constexpr uint16_t kCmdRateInfo = 0x5B69;
inline constexpr uint16_t kCmdRateClass = 0x5B6C;
inline constexpr uint16_t kCmdRateSearch = 0x5B70;
// Tutorial state (M12 slice). TK_TutorialManager keeps three commands:
//   cs_role_get_guide_state (0x27A9, empty; @0x1e8566c) is answered with
//     0x27AA = one u16 (TK_TutorialManager::sc_role_get_guide_state @0x1e89a38
//     reads a single ReadUINT16 and stores it at +0x28 before initData()).
//   cs_role_log_guide_state (0x2798, u16; @0x1e857fc) expects **no reply**
//     (expected cmd 0), and the client sends its own progress marker (189 after
//     「跳过引导」).
//   cs_role_set_guide_state (0x27AB, u16; @0x1e8572c) is answered with
//     0x27AC = u8 status (only 1 is silent; @0x1e858c8).
// The server used to answer the get with a hard-coded 0, so every cold start
// replayed the tutorial from step 1. It now stores whatever the client logged.
inline constexpr uint16_t kCmdRoleGetGuideState = 0x27A9;
inline constexpr uint16_t kCmdRoleLogGuideState = 0x2798;
inline constexpr uint16_t kCmdRoleSetGuideState = 0x27AB;

// 新签到 (function type 818 「新签到」, xml/sign). The panel is
// PM_NewDailyRewardMainLayer (ccbfiles/gui_reward_daily_new.ccbi) and the data
// manager is PM_NewDailyRewardDataManager. Slice 1 implements the two commands
// that draw the current month and pay one day:
//   cs_dSign_info (0x4206, empty; @0x123e198) -> 0x4207
//     sc_dSign_info @0x123e258 reads
//       u32 BirthDay, u32 SevenConDays, u32 HistroySignTotal,
//       u16 monthCount, monthCount x { u32 startTime, u32 signBitmap,
//                                      u16 signedDays, u8 monthRewardClaimed },
//       u8 TodaySignedMon (1 = today is signed), u32 LastMonSignDate,
//       u16 monthRewardCount, monthRewardCount x p_rewardValue,
//       u16 LeftDrawCount, u16 PoolLv, u16 PoolLvUpLeftTimes, u32 ChipNum.
//     findMonthData @0x1241b34 matches an entry by localtime(startTime).tm_year /
//     tm_mon; signBitmap bit (mday-1) is today's check mark. The day cards and
//     their rewards come from the client's own xml/sign table.
//   cs_dSign_sign (0x4208, empty; @0x123e524) -> 0x4209
//     sc_dSign_sign @0x123e5e4 reads u8 status (1 only), u16 rewardCount,
//     rewardCount x p_rewardValue, u32 ChipNum. Any other status shows the
//     client's generic failure text, so "already signed today" is status 2.
// p_rewardValue is PM_RewardView::readRewardTemplateValue @0x1bc9a58, not the
// p_reward block: u8 type 1 = 金币 (id 20007) / 2 = 钻石 (20008) / 3 = 徽章
// (20006) / 4 = 20005 / 5 = 20004, each followed by a u32 amount; and two
// packed types whose single u32 carries id<<16 | count:
//   type 6 -> RewardTempleteValue type 1 = 道具 (id = item id)
//   type 7 -> RewardTempleteValue type 2 = 精灵 (id = ger type id)
// The 6/7 split matters: 0x420D/0x420F build their icons by branching on that
// inner type (`getItemTempleteByID` vs `TK_GerManager::getGerRealNameWithType`
// in sc_dSign_get_sevenReward @0x123f450), so sending an item as 7 draws an
// empty spirit icon. See WriteDailySignReward.
inline constexpr uint16_t kCmdDSignInfo = 0x4206;
inline constexpr uint16_t kCmdDSignSign = 0x4208;
// cs_dSign_reSign (0x420A) is the 补签 dialog's commit: request
// {u32 monthStartTime, u16 day} (PM_NewNodeDailyReward::commit @0x1985e2c reads
// the month data's +0x18 start time and the card's +0x23c day), answered by
// 0x420B sc_dSign_reSign @0x123ed1c: {u8 status, u16 n, n x p_rewardValue, u32
// chips}. Status 1 = paid, 2 = 钻石不足, 3 = 已经补签过; every other byte is
// silent. The client already checked the wallet against the card's xml/sign
// `price`, so the server re-checks and charges that same price.
inline constexpr uint16_t kCmdDSignReSign = 0x420A;
// Status byte of sc_dSign_sign. The client only branches on 1; 2 is the value
// its own "签到失败" path shows for every other case.
inline constexpr uint8_t kDSignOk = 1;
inline constexpr uint8_t kDSignRefused = 2;
// sc_dSign_reSign's two named failures (strings at 0x2370c28 / 0x2379c58).
inline constexpr uint8_t kDSignReSignNoDiamond = 2;
inline constexpr uint8_t kDSignReSignAlready = 3;
// Slice 3: the 7-day box, the monthly box and 喂养. All three requests are
// empty-bodied (`WriteBegin/WriteUINT8(0)/WriteUINT16(cmd)/WriteEnd` at
// 0x123f390 / 0x123f904 / 0x1240344).
//   cs_dSign_get_sevenReward 0x420C -> 0x420D
//     sc_dSign_get_sevenReward @0x123f450: u8 status (1 only) + u16 n +
//     n x p_rewardValue. Any other status is silent (the parser returns before
//     reading the count), so a refusal must not append anything.
//   cs_dSign_get_monReward 0x420E -> 0x420F
//     sc_dSign_get_monReward @0x123f9c4: u8 status + on 1 a u16 n and n x
//     p_rewardValue. 2 = 已经领取 (0x2379c68), 3 = 没有该月信息 (0x2379c78),
//     4 = 签到天数不足最低奖励 (0x2379c90).
//   cs_dSign_mark_mon 0x4210 -> 0x4211
//     sc_dSign_mark_mon @0x1240404: u8 status only; 2 shows 已经签到过
//     (0x2379c30, the same string 0x4209 uses).
inline constexpr uint16_t kCmdDSignGetSevenReward = 0x420C;
inline constexpr uint16_t kCmdDSignGetMonReward = 0x420E;
inline constexpr uint16_t kCmdDSignMarkMon = 0x4210;
inline constexpr uint8_t kDSignMonAlreadyClaimed = 2;
inline constexpr uint8_t kDSignMonNoMonth = 3;
inline constexpr uint8_t kDSignMonNotEnoughDays = 4;
// The monthly box opens at the client's own lowest tier: `changeMonthRewardBox`
// starts its first progress segment at 2 signed days (`cmp w23,#0x2` @0x1249f68)
// and the box's reward rows in xml/sign have no threshold column of their own.
inline constexpr uint32_t kDSignMonthMinDays = 2;
// xml/sign's `<senvenreward>` pays one box per 7 consecutive signed days, which
// is also the denominator of the client's own 7-day progress bar
// (`changeBoxStatus` @0x124ad24 computes SevenConDays * 100 / 7).
inline constexpr uint32_t kDSignSevenDays = 7;

// 新签到 slice 4 (PM_NewDailyRewardDataManager): lottery pool draw 0x4212,
// slot machine 0x4214 and chip exchange 0x4216. The pool panel has no create
// caller in the shipped client (dead UI), but the protocol and the 0x4206 info
// slots are modelled so the frame shapes are verified.
inline constexpr uint16_t kCmdDSignDraw = 0x4212;
inline constexpr uint16_t kCmdDSignLaohuji = 0x4214;
inline constexpr uint16_t kCmdDSignConvertChip = 0x4216;
// xml/sign_lottery has no threshold column, so the server defines the pool
// cadence: one free pool draw per local day, and three draws per pool level
// (levels 1..6 from the table's `<lottery typeid>` blocks).
inline constexpr uint16_t kDSignPoolDailyDraws = 1;
inline constexpr uint16_t kDSignPoolDrawsPerLevel = 3;

// 旧签到 (113, PM_DailyRewardDataManager, M15 sibling): cs_sign_reward_info
// 0x50dd -> sc_sign_reward_info 0x50de carries both the month list (days of the
// current local month, signed in order 1..N) and the cumulative box list
// (thresholds 5/10/15/20/25/30 capped at the month's length); cs_sign_reward
// 0x50e0 {u8 type, u8 signCount} -> 0x50e1 claims either the next day (type 1)
// or one cumulative threshold (type 2).
inline constexpr uint16_t kCmdSignRewardInfo = 0x50DD;
inline constexpr uint16_t kCmdSignReward = 0x50E0;

// 查看他人信息 (M35_VIEW_OTHER.md). Four command ids shared by TK_TeamData and
// PM_SpriteKingInterface; every reply is request+1 so frame.hpp stays generic.
// The two client requests append a trailing u8 server/flag byte after the
// (u32 roleID, u16 serverID) pair that protocol.yaml models.
inline constexpr uint16_t kCmdGerViewOther = 0x28B3;
inline constexpr uint16_t kCmdGerViewOtherDtl = 0x28CA;
inline constexpr uint16_t kCmdTeamViewOther = 0x34D7;
inline constexpr uint16_t kCmdTeamViewOtherDtl = 0x34D9;

// 任务 (M16_TASK.md). Two commands, both owned by PM_TaskSystemInterface:
//   cs_task_get_info (0x4E87, empty body; @0x1bf99a4 writes
//     WriteUINT8(0) + WriteUINT16(0x4E87) + WriteEnd) -> 0x4E88
//     sc_task_get_info @0x1bfb170 is six sections in the order
//     main / daily / achievement / union / wor / positive, each
//       u16 count, count x { u32 taskId, u8 status, u32 value }
//     where the 9-byte record is PM_TaskServerData::read @0x1bf8110
//     (taskId -> +0x18, status -> +0x1c, value -> +0x20). The six sections are
//     told apart only by position: the client appends each to its own CCArray
//     (+0xa0 main / +0xd8 daily / +0x68 achievement / +0x110 union / +0x180 wor /
//     +0x1b8 positive) and then sorts each list by `sort`.
//   cs_task_operate (0x4E89, body { u8 op, u32 taskId }; @0x1bf9a6c) -> 0x4E8A
//     sc_task_operate is read by four different layers and they all agree on
//       u8 type, u32 taskId, u8 status, u16 count, count x p_rewardValue
//     (PM_TaskSystemInterface::sc_task_operate @0x1bfc134 reads only the first
//     three and stores `status` into the task; PM_LayerTaskMain::sc_task_operate
//     @0x1821100 compares `type` against the visible tab, skips the status byte
//     and then builds the reward icons; TK_LayerUnionOrz::sc_task_operate
//     @0x1d61ca4 reads all five). There is no second status field, so "the claim
//     was accepted" and "the task is now 2 = 已领取" are the same byte.
// Status values are the client's own task states, measured on device (M16_TASK.md
// §2.4): 1 = 可接受, **2 = 进行中**, **3 = 可提交（可领取）**, **4 = 已完成（已领取）**,
// 0 is not a valid state at all (`未知状态` in PM_NodeTaskItem). The achievement
// list renders 3 as a working 领取 button, 4 as the green 「已领取」 label and 2 as
// a `value/target` progress line; tapping 领取 on a status-3 card pays through
// cs_task_operate and the reply's status byte becomes the new state, so a paid
// claim must answer **4**.
inline constexpr uint16_t kCmdTaskGetInfo = 0x4E87;
inline constexpr uint16_t kCmdTaskOperate = 0x4E89;
// sc_task_notify_change, a push and not a reply: PM_TaskSystemInterface and
// PM_LayerTaskMain both parse `u8 (ignored), u16 n, n x {u32 id, u8 status,
// u32 value}, u16 removed, removed x u32 id` (M16_TASK.md §4). The manager caches
// the new state, so the next panel build reads it without a cs_task_get_info;
// the layer updates the open cells and, for ids 70001-70020, repaints the box
// sprites (updateOneTaskBoxStatus). Pushed only after the session has asked for
// the list once, see World::PushTaskChange.
inline constexpr uint16_t kScTaskNotifyChange = 0x4E8C;
inline constexpr uint8_t kTaskInProgress = 2;
inline constexpr uint8_t kTaskClaimable = 3;
inline constexpr uint8_t kTaskClaimed = 4;

// 图鉴收藏 (M17, PM_PokedexManager / PM_LayerPokedex). The panel builds its cells
// from the client's own xml/description/pokedex table (346 rows, one per 形态);
// the server only answers which forms the role owns and which of the six
// 图鉴宝箱 (xml/pokedex_reward) can be claimed.
//
// The same `p_collect_unit` record is used for two different things, and telling
// them apart matters because the ids land in different tables:
//   * a **box** row - `taskID` is a `xml/pokedex_reward` `rewardid` and `type`
//     says which mode it belongs to (1 = the five normal tabs, 2 = 闪光).
//     PM_LayerPokedex::checkOne @0x1865ed0 paints the per-tab box sprite from the
//     entry whose `tag` equals the tab, PM_LayerPokedex::onResetWnd @0x1866a54
//     paints the shared box from the **first** type-1 (or type-2 in 闪光 mode)
//     entry of the global list, and onBox2 @0x1863e18 hands that id to
//     getChapterRewardByID @0x1c8eb2c for the preview before claiming.
//   * a collect-task row would be drawn nowhere: getTotalCollecList and the five
//     GatherData collect lists are read by those same box routines only. The
//     83 xml/ger_handbook_task rows belong to 宝典 (PM_GerHandBookManager), so
//     they are no longer sent here - see M17_POKEDEX.md §2.5.
//   cs_gather_manual_info 0x2D59 (empty; PM_PokedexManager @0x1b8e6fc) -> 0x2D5A
//     sc_gather_manual_info @0x1b8e7c8 reads
//       u16 n, n x p_collect_unit, u16 m, m x u8 (claim flags, m capped at 4
//     mid-loop, they land in manager+0x40..0x43; the units go to manager+0x78,
//     getTotalCollecList @0x1762ef8).
//   cs_gather_manual_info_for_tag 0x2D54 {u8 tag} (>5 returns before parsing;
//     @0x1b8dfc0) -> 0x2D55 sc_gather_manual_info_for_tag @0x1b8e09c reads
//       u8 tag (echoed), u16 n, n x p_ger_manual_unit, u16 m,
//       m x p_collect_unit
//     into GatherData{tag @+0x18, manual list @+0x20, collect list @+0x28} at
//     manager+0x18+8*(tag-1). The parser only fills a slot that is still null, so
//     the five tabs are answered once per session.
//   cs_gather_manual_collect_draw 0x2D5B {u32 box id} -> 0x2D5C
//     sc_gather_manual_collect_draw @0x1c8e99c reads `u8 status`, and only when
//     it is 1 continues with `u16 n, n x p_rewardValue`
//     (PM_RewardView::readRewardTemplateValue @0x1cc9a58: u8 kind + u32, the same
//     packing as sc_task_operate) to build the 获得 popup. 2/3/4 only pop a
//     message. PM_LayerPokedex::onServerMsgRecv @0x18641f4 sets the claimed unit
//     to state 2 on success and re-runs onResetWnd, so the reply is enough for
//     the panel that asked; 0x2D57 announces the same rows to a second session.
//   0x2D57 sc_gather_manual_update @0x1c8e250 reads
//       u16 n, n x p_ger_manual_unit, u16 m, m x p_collect_unit
//     and merges each row into the per-tab arrays by (gerTypeID / taskID), so a
//     pushed box row updates in place instead of appending.
// p_collect_unit::create @0x1b8de7c reads u32 taskID, u32 finish, u8 state,
// u8 type, u8 tag (getters @0x1762e90-0x1762ebc read +0x18/+0x1c/+0x20/+0x21/
// +0x22), and p_ger_manual_unit::create @0x1b8ddec reads u32 gerTypeID,
// u8 gerManual, u8 tag (getters +0x18/+0x1c/+0x1d). `shapecount` (1..4) is the
// form index inside one spirit, so `gerManual` is kept as a bitmask of collected
// forms (bit 0 = form 1): with only the base form modelled the server sends 1 for
// every spirit the role owns. See M17_POKEDEX.md.
inline constexpr uint16_t kCmdGatherManualInfo = 0x2D59;
inline constexpr uint16_t kCmdGatherManualInfoForTag = 0x2D54;
inline constexpr uint16_t kCmdGatherManualCollectDraw = 0x2D5B;
// Push, not a reply: a second socket learns that a box was claimed.
inline constexpr uint16_t kScGatherManualUpdate = 0x2D57;
// The client indexes five GatherData slots and loops the flags at most four times.
inline constexpr uint8_t kPokedexAreas = 5;
inline constexpr uint8_t kPokedexClaimFlags = 4;
// `state` of a box row, as PM_LayerPokedex reads it (onServerMsgRecv sets 2 on a
// successful claim, onBox2 enables the 领取 button only for 1, and checkOne picks
// one of three box sprite frames per value).
inline constexpr uint8_t kPokedexBoxOpen = 0;       // 未达成: the progress line
inline constexpr uint8_t kPokedexBoxClaimable = 1;  // 可领取: the button works
inline constexpr uint8_t kPokedexBoxClaimed = 2;    // 已领取
// Answer codes of 0x2D5C. Only 1 is acted on (pay + state 2); 2/3/4 just show a
// message, so this mapping is this server's model and not measured.
inline constexpr uint8_t kPokedexClaimOk = 1;
inline constexpr uint8_t kPokedexClaimNotComplete = 2;
inline constexpr uint8_t kPokedexClaimAlready = 3;
inline constexpr uint8_t kPokedexClaimUnknown = 4;
// xml/pokedex_reward ids: 1001 = the box that needs every 形态 of all five tabs,
// 1002-1006 = the box of tab 1-5, and 2001-2006 the same six for the 闪光 tabs
// (the ids PM_LayerPokedex resolves for mode 0x25c != 0). See M17_POKEDEX.md §2.6.
inline constexpr uint32_t kPokedexBoxAllNormal = 1001;
inline constexpr uint32_t kPokedexBoxAreaBase = 1001;  // + area (1..5)
inline constexpr uint32_t kPokedexBoxAllLight = 2001;
inline constexpr uint32_t kPokedexBoxLightBase = 2001;  // + area (1..5)
// `type` byte of a box row: 1 = counted on the normal tabs, 2 = on the 闪光 ones.
inline constexpr uint8_t kPokedexBoxNormal = 1;
inline constexpr uint8_t kPokedexBoxLight = 2;
// 宝典 (精灵图册), M20_GERBOOK.md. Eight tabs, each addressed by the `type` byte
// the window's buttons send:
//   cs_gerBook_info 0x5AA1 {u8 type, u8 always-1} -> 0x5AA3
//   cs_gerBook_rank 0x5AA4 {u8 page}              -> 0x5AA6
//   cs_gerBook_task 0x5AA7 {}                     -> 0x5AA9
//   cs_gerBook_commitTask 0x5AAA {u16 task id}    -> 0x5AAB
//   cs_gerBook_timeLimitInfo 0x5AB6 {}            -> 0x5AB7
//   cs_gerBook_timeLimitRank 0x5AB8 {u8 page}     -> 0x5ABB
//   cs_gerBook_rankReward 0x5AAF {}               -> 0x5AB1
//   cs_gerBook_limitRankReward 0x5ABC {}          -> 0x5ABD
// The reply ids are not request+1 (`ResponseCommandFor` has the table): the
// client's own cs_/sc_ pairs are 0x5AA1/0x5AA3, 0x5AA4/0x5AA6, 0x5AA7/0x5AA9,
// 0x5AAA/0x5AAB, 0x5AAF/0x5AB1 (+2), 0x5AB6/0x5AB7 (+1, the only generic one),
// 0x5AB8/0x5ABB (+3), 0x5ABC/0x5ABD (+1).
inline constexpr uint16_t kCmdGerBookInfo = 0x5AA1;
inline constexpr uint16_t kScGerBookInfo = 0x5AA3;
inline constexpr uint16_t kScGerBookUnlock = 0x5AAC;
inline constexpr uint16_t kCmdGerBookGer = 0x5AAD;
inline constexpr uint16_t kScGerBookGer = 0x5AAE;
inline constexpr uint16_t kScGerBookAbilityLvUp = 0x5AB5;
inline constexpr uint16_t kCmdGerBookRank = 0x5AA4;
inline constexpr uint16_t kScGerBookRank = 0x5AA6;
inline constexpr uint16_t kCmdGerBookTask = 0x5AA7;
inline constexpr uint16_t kScGerBookTask = 0x5AA9;
inline constexpr uint16_t kCmdGerBookCommitTask = 0x5AAA;
inline constexpr uint16_t kScGerBookCommitTask = 0x5AAB;
inline constexpr uint16_t kCmdGerBookTimeLimitInfo = 0x5AB6;
inline constexpr uint16_t kScGerBookTimeLimitInfo = 0x5AB7;
inline constexpr uint16_t kCmdGerBookTimeLimitRank = 0x5AB8;
inline constexpr uint16_t kScGerBookTimeLimitRank = 0x5ABB;
inline constexpr uint16_t kCmdGerBookRankReward = 0x5AAF;
inline constexpr uint16_t kScGerBookRankReward = 0x5AB1;
inline constexpr uint16_t kCmdGerBookLimitRankReward = 0x5ABC;
inline constexpr uint16_t kScGerBookLimitRankReward = 0x5ABD;
// B3: 其余高命中桩.
//   cs_gather_get_list 0x2D51 {u32 param? -> observed u8 kind} -> 0x2D52
//      TK_DataShowPic::sc_gather_get_list: {u8 kind, u16 count, count x u32}
//      kind 1 = owned spirit portraits (star*10000000 + gerId -> +0x38)
//      kind 2 = owned items (+0x48)         kind 3 = item equipped pools (+0x40/+0x50)
//      kind 4 = role skins (+0x58)          kind 5 = head frames (+0x60, frame id)
//   cs_pkqBook_bit_flag 0x608E {u64 key} -> 0x608F: {u64 key, u8 value} sets flag
//      cs_pkqBook_set_bit_flag 0x6090 {u64 key,u8 value} -> 0x6091 same frame
//   cs_maintask_bit_flag 0x4015 {u64 key} -> 0x4016: {u64 key, u8 value}
//      cs_maintask_set_bit_flag 0x4017 {u64 key,u8 value} -> 0x4018
//   cs_race2_knockout_fighter 0x348B {u8 0,u16 cmd,u32 param} -> 0x348C
//      sc_race2_knockout_fighter: {u16 count, count x race2_fight_info}
//   cs_trumpet_recent_list 0x38A8 {u8 kind} -> 0x38AD:
//      sc_trumpet_recent_list: {u8 kind, u16 count, count x TK_HornData}
//   cs_trainerRear_info 0x41A3 {u8 which} -> 0x41A4:
//      sc_trainerRear_info: {u8 1, u8 clearWhich, u16 count, rows}.
inline constexpr uint16_t kCmdGatherGetList = 0x2D51;
inline constexpr uint16_t kScGatherGetList = 0x2D52;
inline constexpr uint16_t kCmdPkqBookBitFlag = 0x608E;
inline constexpr uint16_t kScPkqBookBitFlag = 0x608F;
inline constexpr uint16_t kCmdPkqBookSetBitFlag = 0x6090;
inline constexpr uint16_t kScPkqBookSetBitFlag = 0x6091;
// M16 slice 6 成长主线任务 (PM_SevenGrowManager, NOT the TK_TutorialManager
// 0x4015/0x4017 flag chain below):
//   cs_maintask_info 0x4011 (empty) -> sc_maintask_info 0x4012
//      {u32 taskID, u64 finish, u8 state} - always one row, and the client's
//      sc_maintask_info @0x1ccb400 clears the array before adding it.
//   cs_maintask_draw 0x4013 {u32 taskID} -> sc_maintask_draw 0x4014
//      {u8 status}; only status == 1 continues with {u16 n, n x p_rewardValue}.
//      1 成功 / 2 任务不存在 / 3 已经领取 / 4 未完成 / 5 未开启.
inline constexpr uint16_t kCmdMaintaskInfo = 0x4011;
inline constexpr uint16_t kScMaintaskInfo = 0x4012;
inline constexpr uint16_t kCmdMaintaskDraw = 0x4013;
inline constexpr uint16_t kScMaintaskDraw = 0x4014;
inline constexpr uint16_t kCmdMaintaskBitFlag = 0x4015;
inline constexpr uint16_t kScMaintaskBitFlag = 0x4016;
inline constexpr uint16_t kCmdMaintaskSetBitFlag = 0x4017;
inline constexpr uint16_t kScMaintaskSetBitFlag = 0x4018;
inline constexpr uint16_t kCmdRace2KnockoutFighter = 0x348B;
inline constexpr uint16_t kScRace2KnockoutFighter = 0x348C;
// M36 王者争霸基础帧 (PM_LayerKingRaceInterface): all three pairs are +1.
//   cs_race2_openclose 0x3485 {u8 open} -> 0x3486 {u8 open} (client discards)
//   cs_race2_info 0x3481 (empty) -> 0x3482 {u8 stage, u16 groupCount,
//      groupCount x u32, u8 signupFlag, u8 stageFlag, u16 fighterCount,
//      fighterCount x arena_fighter, u32 lastReplayID}
//   cs_race2_get_fight_rec 0x3496 {u32 recID} -> 0x3497 (empty body; the
//      reply itself makes PM_LayerKingRaceReplay reload its cached list)
inline constexpr uint16_t kCmdRace2OpenClose = 0x3485;
inline constexpr uint16_t kScRace2OpenClose = 0x3486;
inline constexpr uint16_t kCmdRace2Info = 0x3481;
inline constexpr uint16_t kScRace2Info = 0x3482;
inline constexpr uint16_t kCmdRace2GetFightRec = 0x3496;
inline constexpr uint16_t kScRace2GetFightRec = 0x3497;
inline constexpr uint16_t kCmdTrumpetRecentList = 0x38A8;
inline constexpr uint16_t kScTrumpetRecentList = 0x38AD;
// 饲育 (PM_BroodManager, M54 A2 切片 10). All five pairs are request+1:
//   0x41a1 cs_trainerRear_brief      -> 0x41a2 {u8 produceState, u8 broodState}
//   0x41a3 cs_trainerRear_info       -> 0x41a4 {u8 1, u8 which, u16 count, rows}
//   0x41a6 cs_trainerRear_insert     -> 0x41a7 {u8 status, u8 slot, u8 kind, row}
//   0x41a8 cs_trainerRear_mature     -> 0x41a9 {u8 status, u8 kind, u8 slot, ...}
//   0x41aa cs_trainerRear_accelerate -> 0x41ab {u8 status, u8 kind, u8 slot, u32}
// The client's cs_trainerRear_insert has two overloads on the wire:
//   product select (ProductData*) sends {u8 slot, u8 1, u16 2, u64 uidA, u64 uidB}
//   brood select   (BroodData*)   sends {u8 slot, u8 2, u16 1, u64 eggItemId}
// and accelerate is {u8 kind, u8 slot, u16 minutes} (the generated stub wrongly
// read minutes as u32, so this handler is explicit).
inline constexpr uint16_t kCmdTrainerRearInfo = 0x41A3;
inline constexpr uint16_t kScTrainerRearInfo = 0x41A4;
inline constexpr uint16_t kCmdTrainerRearBrief = 0x41A1;
inline constexpr uint16_t kScTrainerRearBrief = 0x41A2;
inline constexpr uint16_t kCmdTrainerRearInsert = 0x41A6;
inline constexpr uint16_t kScTrainerRearInsert = 0x41A7;
inline constexpr uint16_t kCmdTrainerRearMature = 0x41A8;
inline constexpr uint16_t kScTrainerRearMature = 0x41A9;
inline constexpr uint16_t kCmdTrainerRearAccelerate = 0x41AA;
inline constexpr uint16_t kScTrainerRearAccelerate = 0x41AB;
inline constexpr uint8_t kBroodOk = 1;
inline constexpr uint8_t kBroodFailed = 2;
inline constexpr uint8_t kBroodNotReady = 3;
inline constexpr uint8_t kBroodNoResource = 4;
inline constexpr uint8_t kBroodSaveFailed = 5;
inline constexpr uint32_t kBroodAccelerateDiamondPerMinute = 5;
// 协调训练师 (PM_BalanceTrainerManager, M54 A2 切片 11):
//   0x54d8 cs_balancetrainer_info    -> 0x54d9 {u16 count, records}
//   0x54da cs_balancetrainer_levelup -> 0x54db {u32 status, [u32 gerType,
//                                                 u32 position, record]}
// The record is {u32 gerTypeID, u32 tableID, u16 bodyCount, body parts}.
// Status 1 = success, 2 = client text 21200147 (levelup failed), 3 = text
// 21200152 (already at max level).
inline constexpr uint16_t kCmdBalanceTrainerInfo = 0x54D8;
inline constexpr uint16_t kScBalanceTrainerInfo = 0x54D9;
inline constexpr uint16_t kCmdBalanceTrainerLevelup = 0x54DA;
inline constexpr uint16_t kScBalanceTrainerLevelup = 0x54DB;
inline constexpr uint32_t kBalanceTrainerOk = 1;
inline constexpr uint32_t kBalanceTrainerFailed = 2;
inline constexpr uint32_t kBalanceTrainerMaxLevel = 3;
inline constexpr uint32_t kBalanceTrainerBreakthroughItemCount = 1;
// 精灵养成 (PM_RaiseManager, M54 A2 切片 12). The manager registers 15
// request/response pairs plus three server pushes (0x573F/0x5741/0x5742). Every
// cs_* guard requires the in-flight counter +0x16c == 0 and every sc_* immediately
// decrements it, so each accepted request has to get exactly one reply.
//   0x571d cs_petRaise_info            -> 0x5722 {u8 state, u16 scenes, ...}
//   0x5723 cs_petRaise_get_pet         -> 0x5724 {u8 status, [u16 petUid,
//                                                 u16 gerId, u8 quality]}
//   0x5725 cs_petRaise_free            -> 0x5726 {u8 status}
//   0x5727 cs_petRaise_feed            -> 0x5728 {u16 petUid, u16 attrs, ...}
//   0x5729 cs_petRaise_upgrade_info    -> 0x572a {u16 petUid, 3 task lists}
//   0x572b cs_petRaise_upgrade         -> 0x572c {u8 status, [u16 petUid, ...]}
//   0x572d cs_petRaise_all_pet         -> 0x572e {u16 count, count x u16 gerId}
//   0x572f cs_petRaise_pet_master      -> 0x5732 {u16 count, rows}
//   0x5733 cs_petRaise_my_pet          -> 0x5736 {u16 count, rows}
//   0x5737 cs_petRaise_rank            -> 0x5739 {u8 type, u16 count, rows+self}
//   0x573a cs_petRaise_adventure       -> 0x573b {u8 status, ...}
//   0x573c cs_petRaise_adventure_award -> 0x573d {u8 status, ...}
//   0x5743 cs_petRaise_end_reward      -> 0x5744 {u8 status, ...}
//   0x5745 cs_petRaise_unlock_scene    -> 0x5746 empty
//   0x5747 cs_petRaise_replace         -> 0x5748 {u8 status}
inline constexpr uint16_t kCmdPetRaiseInfo = 0x571D;
inline constexpr uint16_t kScPetRaiseInfo = 0x5722;
inline constexpr uint16_t kCmdPetRaiseGetPet = 0x5723;
inline constexpr uint16_t kScPetRaiseGetPet = 0x5724;
inline constexpr uint16_t kCmdPetRaiseFree = 0x5725;
inline constexpr uint16_t kScPetRaiseFree = 0x5726;
inline constexpr uint16_t kCmdPetRaiseFeed = 0x5727;
inline constexpr uint16_t kScPetRaiseFeed = 0x5728;
inline constexpr uint16_t kCmdPetRaiseUpgradeInfo = 0x5729;
inline constexpr uint16_t kScPetRaiseUpgradeInfo = 0x572A;
inline constexpr uint16_t kCmdPetRaiseUpgrade = 0x572B;
inline constexpr uint16_t kScPetRaiseUpgrade = 0x572C;
inline constexpr uint16_t kCmdPetRaiseAllPet = 0x572D;
inline constexpr uint16_t kScPetRaiseAllPet = 0x572E;
inline constexpr uint16_t kCmdPetRaisePetMaster = 0x572F;
inline constexpr uint16_t kScPetRaisePetMaster = 0x5732;
inline constexpr uint16_t kCmdPetRaiseMyPet = 0x5733;
inline constexpr uint16_t kScPetRaiseMyPet = 0x5736;
inline constexpr uint16_t kCmdPetRaiseRank = 0x5737;
inline constexpr uint16_t kScPetRaiseRank = 0x5739;
inline constexpr uint16_t kCmdPetRaiseAdventure = 0x573A;
inline constexpr uint16_t kScPetRaiseAdventure = 0x573B;
inline constexpr uint16_t kCmdPetRaiseAdventureAward = 0x573C;
inline constexpr uint16_t kScPetRaiseAdventureAward = 0x573D;
inline constexpr uint16_t kCmdPetRaiseEndReward = 0x5743;
inline constexpr uint16_t kScPetRaiseEndReward = 0x5744;
inline constexpr uint16_t kCmdPetRaiseUnlockScene = 0x5745;
inline constexpr uint16_t kScPetRaiseUnlockScene = 0x5746;
inline constexpr uint16_t kCmdPetRaiseReplace = 0x5747;
inline constexpr uint16_t kScPetRaiseReplace = 0x5748;
inline constexpr uint16_t kPushPetRaiseSatiety = 0x573F;
inline constexpr uint16_t kPushPetRaisePetUpdate = 0x5741;
inline constexpr uint16_t kPushPetRaiseState = 0x5742;
inline constexpr uint8_t kPetRaiseOk = 0;
inline constexpr uint8_t kPetRaiseFailed = 1;
inline constexpr uint8_t kPetRaiseNoResource = 2;
inline constexpr uint16_t kPetRaiseAdventureSeconds = 3600;
inline constexpr uint32_t kPetRaiseSatietyFullSeconds = 3600;
// 家园 (batch 4, first self-built module). cs_home_info 0x5141 -> 0x5142 and
// cs_home_build 0x5143 -> 0x5144; both are request+1 because
// PM_HomeLandManager::onServerMsgRecv registers them that way.
inline constexpr uint16_t kCmdHomeInfo = 0x5141;
inline constexpr uint16_t kScHomeInfo = 0x5142;
inline constexpr uint16_t kCmdHomeBuild = 0x5143;
inline constexpr uint16_t kScHomeBuild = 0x5144;
// Browsing a friend's home from the side arrows of PM_LayerHomeLandMain:
// cs_home_get_friend 0x5149 -> sc_home_get_friend 0x514a (u8 stage, u16 n,
// n x {u32 buildType, u32 curLevel, u32 maxLevel}, u32 friendLevel);
// cs_home_cirrus_info 0x5152 -> 0x5153 (empty home-cirrus model: u32 0, u16 0).
// sc_home_get_friend then calls goFriendStead -> cs_homestead_get_friend_info.
inline constexpr uint16_t kCmdHomeGetFriend = 0x5149;
inline constexpr uint16_t kScHomeGetFriend = 0x514A;
inline constexpr uint16_t kCmdHomeCirrusInfo = 0x5152;
inline constexpr uint16_t kScHomeCirrusInfo = 0x5153;
// 家园任务 / 悬赏 / 魔藤 / 家园点兑换 (M33). All seven pairs are request+1:
//   0x5145 cs_home_up_stage        -> 0x5146 {u8 status}
//   0x514b cs_home_task_info       -> 0x514c {u16 n, n x PM_HomeTaskData}
//   0x514d cs_home_task_operate    -> 0x514e {u8 status}
//   0x5150 cs_home_bounty_task_info-> 0x5151 {u16 n, rows, u32 acceptNum, u32 acceptMax}
//   0x5154 cs_home_cirrus_fight    -> 0x5155 {u8 status[, u16 + fight struct]}
//   0x5156 cs_home_cirrus_operate  -> 0x5157 {u8 status}
//   0x5159 cs_home_exchange        -> 0x515a {u8 status}
inline constexpr uint16_t kCmdHomeUpStage = 0x5145;
inline constexpr uint16_t kScHomeUpStage = 0x5146;
inline constexpr uint16_t kCmdHomeTaskInfo = 0x514B;
inline constexpr uint16_t kScHomeTaskInfo = 0x514C;
inline constexpr uint16_t kCmdHomeTaskOperate = 0x514D;
inline constexpr uint16_t kScHomeTaskOperate = 0x514E;
inline constexpr uint16_t kCmdHomeBountyTaskInfo = 0x5150;
inline constexpr uint16_t kScHomeBountyTaskInfo = 0x5151;
inline constexpr uint16_t kCmdHomeCirrusFight = 0x5154;
inline constexpr uint16_t kScHomeCirrusFight = 0x5155;
inline constexpr uint16_t kCmdHomeCirrusOperate = 0x5156;
inline constexpr uint16_t kScHomeCirrusOperate = 0x5157;
inline constexpr uint16_t kCmdHomeExchange = 0x5159;
inline constexpr uint16_t kScHomeExchange = 0x515A;
// Server-initiated push (TK_RoleData::onServerMsgRecv registers 0x279f):
// sc_role_update_homeland reads one u32 and stores it at TK_RoleData+0xb8
// (setHomelandPoint / getHomelandPoint); 0x279f is not in protocol.yaml.
inline constexpr uint16_t kScRoleUpdateHomeland = 0x279F;
inline constexpr uint8_t kHomeUpStageOk = 1;
inline constexpr uint8_t kHomeUpStageFail = 2;
inline constexpr uint8_t kHomeTaskOpStart = 1;
inline constexpr uint8_t kHomeTaskOpCommit = 2;
inline constexpr uint8_t kHomeTaskOpStop = 3;
inline constexpr uint8_t kHomeTaskStatusOk = 1;
inline constexpr uint8_t kHomeTaskStatusFail = 2;
inline constexpr uint8_t kHomeTaskStatusNoResource = 4;
inline constexpr uint8_t kHomeTaskStatusWinRate = 5;
inline constexpr uint8_t kHomeTaskStatusAcceptMax = 6;
inline constexpr uint32_t kHomeTaskAcceptMax = 3;
inline constexpr uint32_t kHomeTaskDurationSeconds = 3600;
inline constexpr uint32_t kHomeTaskPointPerQuality = 200000;
inline constexpr uint8_t kHomeCirrusOpTili = 1;
inline constexpr uint8_t kHomeCirrusOpGold = 2;
inline constexpr uint8_t kHomeCirrusOpClaim = 3;
inline constexpr uint8_t kHomeCirrusStatusOk = 1;
inline constexpr uint8_t kHomeCirrusStatusFail = 2;
inline constexpr uint8_t kHomeCirrusStatusNoResource = 3;
inline constexpr uint8_t kHomeExchangeOk = 1;
inline constexpr uint8_t kHomeExchangeFail = 2;
inline constexpr uint32_t kHomeExchangeUnitCost = 100;
inline constexpr uint32_t kHomeExchangeMaxUnits = 1000;
// PM_HomeLandManager::getLocalBuildTypeByServerBuildType @0x13f4xxx indexes
// rodata 0x2380d60, dumped straight out of libgame_arm64.so: server ids 1..8 are
// 任务大厅 / 种植园 / 魔藤 / 行政大厅 / 扭蛋 / 商店 / 合成炉 / 时空要塞.
inline constexpr uint32_t kHomeBuildLocalType[9] = {0, 713, 805, 716, 804,
                                                    801, 109, 103, 708};
// Cost of the next level: base * (current level + 1), paid in gold. Prices are a
// client-side table we do not model, so this is the server's own ladder.
inline constexpr int64_t kHomeBuildGoldPerLevel = 5000;
// sc_home_build result byte: 1 = ok (followed by the changed rows), 2 = not
// enough gold, 3 = already at max level. The client shows its own message for
// everything that is not 1 (PM_HomeLandManager::sc_home_build @0x13f6xxx).
inline constexpr uint8_t kHomeBuildOk = 1;
inline constexpr uint8_t kHomeBuildNoGold = 2;
inline constexpr uint8_t kHomeBuildMaxed = 3;
// 家园种植 (PM_HomeLandInterface). Request ids and their replies are not a fixed
// offset: 0x4eed->0x4eee (+1), 0x4ef3->0x4ef4, 0x4ef5->0x4ef6, 0x4ef7->0x4ef8.
inline constexpr uint16_t kCmdHomesteadInfo = 0x4EED;
inline constexpr uint16_t kScHomesteadInfo = 0x4EEE;
inline constexpr uint16_t kCmdHomesteadUproot = 0x4EF3;
inline constexpr uint16_t kScHomesteadUproot = 0x4EF4;
inline constexpr uint16_t kCmdHomesteadHarvest = 0x4EF5;
inline constexpr uint16_t kScHomesteadHarvest = 0x4EF6;
inline constexpr uint16_t kCmdHomesteadSeeding = 0x4EF7;
inline constexpr uint16_t kScHomesteadSeeding = 0x4EF8;
// sc_homestead_update_machine 0x4ef9: a server push with one machine row. The
// client's PM_HomeSteadMachine::isMature @0x13f9fac only returns true when
// endSecond == 0, so the tick clears end_sec on the row when a planted plot
// ripens and pushes it here; without the push the plot reaches 100% but cannot
// be clicked.
inline constexpr uint16_t kScHomesteadUpdateMachine = 0x4EF9;
// Slice 2: 加能量 0x4eff -> 0x4f00 and 家园日志 0x4f02 -> 0x4f03.
inline constexpr uint16_t kCmdHomesteadAddEnergy = 0x4EFF;
inline constexpr uint16_t kScHomesteadAddEnergy = 0x4F00;
inline constexpr uint16_t kCmdHomesteadGetLog = 0x4F02;
inline constexpr uint16_t kScHomesteadGetLog = 0x4F03;
// 家园收尾 (A10-A14): friend home, plot unlock, guardian + mating and compose.
// All seven pairs are request+1, but they are listed in ResponseCommandFor too
// so the family reads at a glance.
inline constexpr uint16_t kCmdHomesteadFriendInfo = 0x4EEF;
inline constexpr uint16_t kScHomesteadFriendInfo = 0x4EF0;
inline constexpr uint16_t kCmdHomesteadUnlockMachine = 0x4EF1;
inline constexpr uint16_t kScHomesteadUnlockMachine = 0x4EF2;
inline constexpr uint16_t kCmdHomesteadChangeGer = 0x4EFA;
inline constexpr uint16_t kScHomesteadChangeGer = 0x4EFB;
inline constexpr uint16_t kCmdHomesteadMating = 0x4EFC;
inline constexpr uint16_t kScHomesteadMating = 0x4EFD;
inline constexpr uint16_t kCmdHomesteadFriendLog = 0x4F04;
inline constexpr uint16_t kScHomesteadFriendLog = 0x4F05;
inline constexpr uint16_t kCmdHomesteadCompose = 0x4F09;
inline constexpr uint16_t kScHomesteadCompose = 0x4F0A;
inline constexpr uint16_t kCmdHomesteadComposeList = 0x4F0B;
inline constexpr uint16_t kScHomesteadComposeList = 0x4F0C;
// M53 HomeBoss (PM_HomeBossManager): request+1 pairs for info/self/attack/
// buy_times/get_reward. 0x3D56 always carries two PM_HomeBossData rows; row 1
// is the live/finished boss of the target home and row 2 is the closed slot.
inline constexpr uint16_t kCmdHomeBossInfo = 0x3D55;
inline constexpr uint16_t kScHomeBossInfo = 0x3D56;
inline constexpr uint16_t kCmdHomeBossAttack = 0x3D59;
inline constexpr uint16_t kScHomeBossAttack = 0x3D5A;
inline constexpr uint16_t kCmdHomeBossSelf = 0x3D5B;
inline constexpr uint16_t kScHomeBossSelf = 0x3D5C;
inline constexpr uint16_t kCmdHomeBossBuyTimes = 0x3D5D;
inline constexpr uint16_t kScHomeBossBuyTimes = 0x3D5E;
inline constexpr uint16_t kCmdHomeBossGetReward = 0x3D5F;
inline constexpr uint16_t kScHomeBossGetReward = 0x3D60;
inline constexpr uint8_t kHomeBossTypeRocket = 1;
inline constexpr uint8_t kHomeBossTypeFriend = 2;
inline constexpr uint8_t kHomeBossTypeKing = 3;
inline constexpr uint8_t kHomeBossClosedDungeonId = 1;
inline constexpr uint8_t kHomeBossStages = 15;
inline constexpr uint8_t kHomeBossDailyFights = 3;
inline constexpr uint8_t kHomeBossMaxBuyTimes = 3;
inline constexpr uint8_t kHomeBossOk = 1;
inline constexpr uint8_t kHomeBossRefused = 2;
inline constexpr uint8_t kHomeBossInvalid = 3;
// Error toast channel sc_homestead_error (0x4eec): one u8 whose remainder mod 28
// selects the client text (getHomeSteadError @0x12f960c). The codes stay below
// 0x10 so none hits the (error & ~2) == 0x10 friend-info special case.
inline constexpr uint16_t kScHomesteadError = 0x4EEC;
inline constexpr uint8_t kHomeErrNotNextPlot = 2;
inline constexpr uint8_t kHomeErrLevel = 3;
inline constexpr uint8_t kHomeErrDiamond = 4;
inline constexpr uint8_t kHomeErrAlreadyUnlocked = 5;
inline constexpr uint8_t kHomeErrInvalidPlot = 6;
inline constexpr uint8_t kHomeErrUnknownRole = 7;
inline constexpr uint8_t kHomeErrNoGuardian = 8;
inline constexpr uint8_t kHomeErrCooling = 9;
inline constexpr uint8_t kHomeErrBadGer = 10;
// One mating sets the target guardian's cooldown and its displayed add percent.
inline constexpr uint32_t kHomeMatingCooldown = 3600;
inline constexpr uint8_t kHomeMatingAddPercent = 10;
// Sync pushes the friend list manager understands (TK_FriendManager::
// sc_homestead_sync_*): new mating cooldown and the guardian row of a friend.
inline constexpr uint16_t kScHomesteadSyncMatingCool = 0x4F06;
inline constexpr uint16_t kScHomesteadSyncGer = 0x4F07;
inline constexpr size_t kHomePlotCount = 6;
// The information block's first u8 (+0x20 of PM_HomeSteadInformation) is
// `energyTimes`, NOT the role level: getEnergyTimes/setEnergyTimes @0x13f9xxx both
// touch byte +0x20, and PM_LayerHomeLandMain::updateHomeLandBaseInfo prints it next
// to `matingTimes` (+0x21) above 金币/声望. It is "how many adds this role has
// left today", so the ladder is the server's own.
inline constexpr uint8_t kHomeEnergyPerDay = 3;
// One add-energy is a **harvest bonus in percent**, not a timer: the machine
// information panel renders getAddEnergy (+0x28) as "%d%%" and folds it into the
// yield as `base + (a + b + addEnergy) * base / 100`
// (PM_LayerMachineInformation::updateMonster @0x17afxxx). The harvested coins are
// scaled by the same percent here, so the number the panel shows is the number that
// gets paid.
inline constexpr uint32_t kHomeEnergyPercent = 10;
// How long one machine refuses the next add (`canAddEnergy` requires
// addEnergyStop < now). Nothing in xml/homeland carries it.
inline constexpr uint32_t kHomeEnergyCooldown = 30;
// Rows the log frame carries. The client keeps at most 0x13 of them
// (pushLogWithSerbuffer) and drops the oldest, so sending more would be wasted.
inline constexpr uint16_t kHomeLogMaxRows = 19;
// `type` of a log row (PM_HomeSteadLog::format @0x13f98xx switches on it): 1 is the
// 收获 wording (text 20000245, which formats the product count), 2 is the generic
// one (200000246). `mark` is a timestamp suffix the client appends to both.
inline constexpr uint8_t kHomeLogHarvest = 1;
inline constexpr uint8_t kHomeLogOther = 2;
// Ripe time of one seed, in seconds. xml/homeland's `ripeTime` is 0 for every seed
// (the real game derives it from the seed item), so this is the server's own
// ladder; two minutes keeps the plant -> ripe -> harvest loop observable.
inline constexpr uint32_t kHomeSeedRipeSeconds = 120;
// 龙穴 (PM_DragonManager, batch 4's third self-built module). Both commands are
// request+1: cs_carlos_relic_info 0x3a0f -> sc_carlos_relic_info 0x3a10 and
// cs_carlos_relic_war_base_info 0x3a11 -> sc_carlos_relic_war_base_info 0x3a12.
inline constexpr uint16_t kCmdDragonInfo = 0x3A0F;
inline constexpr uint16_t kScDragonInfo = 0x3A10;
inline constexpr uint16_t kCmdDragonWarInfo = 0x3A11;
inline constexpr uint16_t kScDragonWarInfo = 0x3A12;
// The write half of the module. Every one of them is also request+1, but unlike
// the two queries above none of them can be replayed for free:
//   cs_carlos_relic_sign 0x3a0d -> 0x3a0e  body: u8 island slot (1-based)
//   cs_carlos_relic_attack 0x3a18 -> 0x3a19  body: u32 targID
//   cs_carlos_relic_open_reward_box 0x3a1c -> 0x3a1d  body: u8 box index (0-based)
//   cs_carlos_relic_buy 0x3a1f -> 0x3a20  body: empty
//   cs_carlos_relic_unrequest 0x3a21 -> 0x3a22  body: empty
inline constexpr uint16_t kCmdDragonSign = 0x3A0D;
inline constexpr uint16_t kScDragonSign = 0x3A0E;
inline constexpr uint16_t kCmdDragonAttack = 0x3A18;
inline constexpr uint16_t kScDragonAttack = 0x3A19;
inline constexpr uint16_t kCmdDragonOpenBox = 0x3A1C;
inline constexpr uint16_t kScDragonOpenBox = 0x3A1D;
inline constexpr uint16_t kCmdDragonBuy = 0x3A1F;
inline constexpr uint16_t kScDragonBuy = 0x3A20;
inline constexpr uint16_t kCmdDragonUnrequest = 0x3A21;
inline constexpr uint16_t kScDragonUnrequest = 0x3A22;
// cs_carlos_relic_self 0x3a23 -> 0x3a24. The reply is PM_Carlos_Player::update:
// u32 roleID, u32 serverID, u16 startX/Y, u16 endX/Y, u8 fly/type/target/blood,
// u32 rebornSec, string name, u32 startSec, u128 power, u16 level, u16 speed,
// u16 skill count + rows, u32, u32. The client's PM_LayerUnionPlaneSign creates
// PM_LayerDragonMain on 0x3a24, so this is the panel's entry frame.
inline constexpr uint16_t kCmdDragonSelf = 0x3A23;
inline constexpr uint16_t kScDragonSelf = 0x3A24;
// 公会 (TK_UnionManager). cs_family_get_info 0x3405 is the loading-time probe:
// the reply is a *full* PM_FamilyInfo::update even when the role has no guild,
// and its first byte is 1 for "no union" (TK_UnionManager::sc_family_get_info
// calls setIsHasUnion(0) on 1 and starts the create/list flow).
// The four commands that turn that probe into a closed loop are all request+1:
//   cs_family_create 0x33fb -> 0x33fc  body: string name, u8 payWithDiamond
//   cs_family_get_list 0x33f9 -> 0x33fa  body: u8 type, u16 start, u16 count
//   cs_family_request_join 0x33fd -> 0x33fe  body: u32 familyID
//   cs_family_leacve 0x340b -> 0x340c  body: empty
// plus the two cost/member queries: cs_family_create_consume 0x3409 -> 0x340a
// and cs_family_get_member_list 0x3445 -> 0x3446.
inline constexpr uint16_t kCmdFamilyInfo = 0x3405;
inline constexpr uint16_t kScFamilyInfo = 0x3406;
inline constexpr uint16_t kCmdFamilyCreate = 0x33FB;
inline constexpr uint16_t kScFamilyCreate = 0x33FC;
inline constexpr uint16_t kCmdFamilyCreateConsume = 0x3409;
inline constexpr uint16_t kScFamilyCreateConsume = 0x340A;
inline constexpr uint16_t kCmdFamilyGetList = 0x33F9;
inline constexpr uint16_t kScFamilyGetList = 0x33FA;
inline constexpr uint16_t kCmdFamilyRequestJoin = 0x33FD;
inline constexpr uint16_t kScFamilyRequestJoin = 0x33FE;
inline constexpr uint16_t kCmdFamilyLeave = 0x340B;
inline constexpr uint16_t kScFamilyLeave = 0x340C;
// 公会管理写命令 (M38, TK_UnionManager). All replies are request+1:
//   0x3407 cs_family_kick -> 0x3408 sc_family_kick
//          body u32 roleID; reply u8 status, and on 0 u8 + full family row
//   0x340d cs_family_change_notice -> 0x340e sc_family_change_notice
//          body string text; reply u8 status, on 0 u8 + string notice
//   0x341d cs_family_change_member_power -> 0x341e sc_family_change_member_power
//          body u32 roleID, u16 power/title (1 transfer, 2 vice, 3 member);
//          reply u8 status (1 = success)
//   0x3434 cs_family_owner_impeach -> 0x3435 sc_family_owner_impeach
//          empty body; reply u8 status (1 = success)
//   0x3438 cs_family_change_slogan -> 0x3439 sc_family_change_slogan
//          body string text; reply u8 status, on 0 u8 + string slogan
inline constexpr uint16_t kCmdFamilyKick = 0x3407;
inline constexpr uint16_t kScFamilyKick = 0x3408;
inline constexpr uint16_t kCmdFamilyChangeNotice = 0x340D;
inline constexpr uint16_t kScFamilyChangeNotice = 0x340E;
inline constexpr uint16_t kCmdFamilyChangeMemberPower = 0x341D;
inline constexpr uint16_t kScFamilyChangeMemberPower = 0x341E;
inline constexpr uint16_t kCmdFamilyOwnerImpeach = 0x3434;
inline constexpr uint16_t kScFamilyOwnerImpeach = 0x3435;
inline constexpr uint16_t kCmdFamilyChangeSlogan = 0x3438;
inline constexpr uint16_t kScFamilyChangeSlogan = 0x3439;
// 公会申请/搜索/日志/邀请 (M39, TK_UnionManager). All replies are request+1:
//   0x3412 cs_family_get_log_list -> 0x3413 (empty body)
//   0x341b cs_family_search_by_family_name -> 0x341c
//          body raw name bytes (no u16 prefix); reply u8 status, on 1 u16 count +
//          count x PM_FamilySummary
//   0x3401 cs_family_agree_join -> 0x3402
//          body u32 roleID; reply u8 status, on 0 u8 + full family row
//   0x3403 cs_family_refuse_join -> 0x3404
//          body u32 roleID; reply u8 status, on 0 u8
//   0x33ff cs_family_cancel_join -> 0x3400
//          body u32 familyID; reply u8 status, u8 flag, u32 familyID
//   0x3451 cs_family_invite_request -> 0x3452
//          body u32 roleID; reply u8 status
inline constexpr uint16_t kCmdFamilyCancelJoin = 0x33FF;
inline constexpr uint16_t kScFamilyCancelJoin = 0x3400;
inline constexpr uint16_t kCmdFamilyAgreeJoin = 0x3401;
inline constexpr uint16_t kScFamilyAgreeJoin = 0x3402;
inline constexpr uint16_t kCmdFamilyRefuseJoin = 0x3403;
inline constexpr uint16_t kScFamilyRefuseJoin = 0x3404;
inline constexpr uint16_t kCmdFamilyGetLogList = 0x3412;
inline constexpr uint16_t kScFamilyGetLogList = 0x3413;
inline constexpr uint16_t kCmdFamilySearchByName = 0x341B;
inline constexpr uint16_t kScFamilySearchByName = 0x341C;
inline constexpr uint16_t kCmdFamilyInviteRequest = 0x3451;
inline constexpr uint16_t kScFamilyInviteRequest = 0x3452;
// cs_family_get_member_list is sent by TK_NodeUnionRank::onCheckClick with the
// rank row's roleID; the reply is u32 (read and dropped), u16 n, n x
// PM_FamilyMember::create. TK_NodeUnionRank sorts the array by power itself.
inline constexpr uint16_t kCmdFamilyMemberList = 0x3445;
inline constexpr uint16_t kScFamilyMemberList = 0x3446;
// 公会成员权限与弹劾列表 (M37, TK_UnionManager), all read-only:
//   0x340f cs_family_request_list -> 0x3410 sc_family_request_list
//          {u8 status, u16 n, n x PM_FamilyReuest} (this server: 0/0)
//   0x3426 cs_family_get_member_power -> 0x3427 sc_family_get_member_power
//          {u16 count, count x u8 code}; owner 1..7, vice 2/4, member none
//   0x344c cs_family_impeach_list -> 0x344d sc_family_impeach_list
//          {u8 allowed[, u16 count, count x u32 roleID]} (only when allowed=1)
inline constexpr uint16_t kCmdFamilyRequestList = 0x340F;
inline constexpr uint16_t kScFamilyRequestList = 0x3410;
inline constexpr uint16_t kCmdFamilyGetMemberPower = 0x3426;
inline constexpr uint16_t kScFamilyGetMemberPower = 0x3427;
inline constexpr uint16_t kCmdFamilyImpeachList = 0x344C;
inline constexpr uint16_t kScFamilyImpeachList = 0x344D;
// 膜拜钻石兽 (404, TK_LayerUnionOrz / TK_UnionManager). The two generated STUBs
// 0x343e / 0x3443 only cover the info/limit probes; the client also sends the
// worship action 0x343a {u8 type} and the challenge 0x343c (empty).
//   0x343a cs_family_worship -> 0x343b sc_family_worship
//          {u8 reqType, u8 result}, result 1 also carries u32 taskId
//   0x343c cs_family_worship_fight -> 0x343d sc_family_worship_fight
//          {u8 status, u16 ignored, sc_fight structDatas, u32 reward} on 1/2
//   0x343e cs_family_worship_info -> 0x343f sc_family_worship_info
//          {u8 personalTimes, u8 guildTimes, u32 rewardPool}
//   0x3443 cs_family_worship_limit -> 0x3444 sc_family_worship_limit
//          {u8 personalLimit, u8 guildLimit, u16 refreshCost}
// Push frames: 0x3440 {u8 personalTimes}, 0x3441 {u32 fightReward},
// 0x3442 {u8 guildTimes, u32 rewardPool}.
inline constexpr uint16_t kCmdFamilyWorship = 0x343A;
inline constexpr uint16_t kScFamilyWorship = 0x343B;
inline constexpr uint16_t kCmdFamilyWorshipFight = 0x343C;
inline constexpr uint16_t kScFamilyWorshipFight = 0x343D;
inline constexpr uint16_t kCmdFamilyWorshipInfo = 0x343E;
inline constexpr uint16_t kScFamilyWorshipInfo = 0x343F;
inline constexpr uint16_t kScFamilyWorshipSelf = 0x3440;
inline constexpr uint16_t kScFamilyWorshipRefreshFightReward = 0x3441;
inline constexpr uint16_t kScFamilyWorshipFamily = 0x3442;
inline constexpr uint16_t kCmdFamilyWorshipLimit = 0x3443;
inline constexpr uint16_t kScFamilyWorshipLimit = 0x3444;
// sc_family_worship result codes (the client maps each to a text id; only
// result 1 reads the trailing u32 taskId).
inline constexpr uint8_t kWorshipResultOk = 1;
inline constexpr uint8_t kWorshipResultNoGuild = 2;
inline constexpr uint8_t kWorshipResultPersonalLimit = 3;
inline constexpr uint8_t kWorshipResultGuildLimit = 4;
inline constexpr uint8_t kWorshipResultNoReward = 5;   // type1: no eligible task; type2: not enough gold
inline constexpr uint8_t kWorshipResultRefreshEmpty = 6;  // type2: no eligible task
// Daily worship limits / shared pool. No xml table carries these numbers, so
// this server picks a small ladder: 3 personal worships, 10 guild worships and
// 5 diamonds added to the guild pool per worship; a refresh costs 1000 gold.
inline constexpr uint8_t kWorshipPersonalLimit = 3;
inline constexpr uint8_t kWorshipGuildLimit = 10;
inline constexpr uint16_t kWorshipRefreshCost = 1000;
inline constexpr uint32_t kWorshipRewardPerWorship = 5;
// The diamond reward promised by cs_family_worship_fight is damage / this rate,
// clamped to the guild pool; any hit (damage > 0) yields at least one diamond
// when the pool is non-empty so the result screen is not always empty.
inline constexpr uint32_t kWorshipDamagePerDiamond = 100;
// 钻石兽 is xml/general 7020 (帝牙卢卡) in the generated tables; the panel's
// boss preview and the challenge fight both resolve the same row.
inline constexpr uint16_t kWorshipBossTypeId = 7020;
inline constexpr uint16_t kWorshipFightTaskId = 64001;
// sc_family_create status: 0 is the only value that sets isHasUnion(1) and the
// seven permission flags; anything else leaves the role guild-less. The reply
// always carries the full family row (PM_FamilyInfo::update) and a u32 request id.
inline constexpr uint8_t kFamilyCreateOk = 0;
inline constexpr uint8_t kFamilyCreateAlready = 1;
inline constexpr uint8_t kFamilyCreateBadName = 2;
inline constexpr uint8_t kFamilyCreateNameTaken = 3;
inline constexpr uint8_t kFamilyCreateNoMoney = 4;
// sc_family_request_join: status 0 + flag 1 is the "申请已发送" path (the client
// only marks the list row as 已申请); status 0 + flag 0 would send
// cs_family_request_list instead. Statuses 1.. pop text 2000....
inline constexpr uint8_t kFamilyJoinOk = 0;
inline constexpr uint8_t kFamilyJoinAlready = 1;
inline constexpr uint8_t kFamilyJoinNoGuild = 2;
inline constexpr uint8_t kFamilyJoinFull = 3;
// sc_family_leacve: 0 is the only status that reads the family row that follows.
inline constexpr uint8_t kFamilyLeaveOk = 0;
inline constexpr uint8_t kFamilyLeaveNoGuild = 1;
// 公会 creation cost the create page charges (TK_LayerUnionCreate::onCreateClick
// compares 金币+钻石 against getNeedGold, the second u32 of 0x340a). No xml table
// carries either number, so this is the server's own ladder, picked to be an
// affordable sink for a fresh role that has been through the arena/道馆 rewards.
inline constexpr uint32_t kGuildCreateCoin = 100000;
inline constexpr uint32_t kGuildCreateDiamond = 300;
// PM_FamilyMember::create's `title`/`familyTitle` bytes. 1 is the 会长 badge the
// panel paints next to the owner's name; 0 is a plain member.
inline constexpr uint8_t kGuildTitleMember = 0;
inline constexpr uint8_t kGuildTitleOwner = 1;
inline constexpr uint8_t kGuildTitleVice = 2;
// cs_family_change_member_power sends 3 when demoting a vice back to member.
inline constexpr uint8_t kGuildTitleMemberRequest = 3;
// Upper bound for notice/slogan edits (the client's edit box caps at 51 UTF-8
// characters; 200 bytes keeps CJK input safe without an unbounded frame).
inline constexpr size_t kGuildTextMaxBytes = 200;
// 客户端聊天行的 CCB 没有 m_pTitle；无称号行必须发这个 id。
inline constexpr uint8_t kTalkNoTitle = 0xFF;
// Name limits. TK_LayerUnionCreate::init sets the edit box's max length from the
// same panel, so the server only has to refuse an empty/oversized name.
inline constexpr size_t kGuildNameMax = 12;
inline constexpr size_t kGuildListPageMax = 10;
// 聊天（批 5 切片 2，`PM_TalkDataSource`）。两个命令都是 request+1：
//   cs_talk_world 0x3139 -> 0x313a  body: u8 channel, string text  reply: u8 status
//   cs_talk_recent_list 0x3140 -> 0x3141  body: u8 channel
//          reply: u8 channel, u16 n, n x PM_TalkMessage::read（见 domain.hpp）
// `PM_TalkDataSource::onLoadingScene` 每次进场景都会把 1（世界）和 2（公会）两个频道
// 各问一次，所以历史环就是面板上那两条 tab 的内容。
// status 只有 0 是静默的：2..6 会让客户端把上一条 TK_Message 再弹一次
// （`PM_TalkDataSource::sc_talk_world @0x1cf41c4` 没有读任何文本），所以服务端只在
// 文本真的不可用时才回非 0。
inline constexpr uint16_t kCmdTalkWorld = 0x3139;
inline constexpr uint16_t kScTalkWorld = 0x313A;
inline constexpr uint16_t kCmdTalkRecentList = 0x3140;
inline constexpr uint16_t kScTalkRecentList = 0x3141;
inline constexpr uint8_t kTalkChannelWorld = 1;
inline constexpr uint8_t kTalkChannelGuild = 2;
inline constexpr uint8_t kTalkStatusOk = 0;
inline constexpr uint8_t kTalkStatusEmpty = 2;
inline constexpr uint8_t kTalkStatusTooLong = 3;
inline constexpr uint8_t kTalkStatusBadChannel = 4;
inline constexpr uint8_t kTalkStatusNoGuild = 5;
// One ring per channel. 20 行是面板一屏的高度；再多也只会把顶上的刷掉。
inline constexpr size_t kTalkRingSize = 20;
// 输入框的长度上界。客户端自己也有一个（CCEditBox::setMaxLength），服务端只是别
// 让 4 KB 的字符串进来。UTF-8 按字节算。
inline constexpr size_t kTalkTextMax = 120;
// 好友送体力 (batch 5 slice 3, TK_FriendManager). The friend list, energy loop,
// add-list inquiry and explore search are implemented; add / delete stay
// unanswered on purpose.
//   0x2dba cs_friend_get_add_list  body: empty
//         -> 0x2dbb u16 n, n x parseExploreFriend row
//   0x2dc8 cs_friend_explore  body: string
//         -> 0x2dc9 u16 n, n x parseExploreFriend row
//   0x2db5 cs_friend_get_list  body: u8 type (1 = 好友, 2 = 申请)
//         -> 0x2db6 u8 type, u16 n, n x PM_FriendRow, u8 已领, u8 上限
//   0x2ddd cs_friend_send_energy  body: u32 roleID
//         -> 0x2dde u8 status (1 = 成功) + u32 roleID
//   0x2de0 cs_friend_give_energy  body: u16 n + n x u32 roleID (batch claim)
//         -> 0x2de1 u8 status (0 = 成功, 1..4 = 客户端自己的提示), u16 m + m x u32
//            (these rows get canGiveEnergy=0 / canSendEnergy=2), u8 已领次数
//   0x2de3 cs_friend_give_all_enargy  body: empty -> 0x2de1 (same frame)
//   0x2de5 cs_friend_send_all_enargy  body: empty -> 0x2de6 u8 status, u16 n + n x u32
//   0x2ddf sc_friend_send_energy_me (push, no request): u32 roleID -> that friend's
//         row becomes canGiveEnergy=1, i.e. "somebody sent you energy"
// A friend is every other persisted role, exactly like the arena roster, so the
// slice needs no 申请/同意 flow -- see Repository::LoadFriendEnergy.
inline constexpr uint16_t kCmdFriendGetAddList = 0x2DBA;
inline constexpr uint16_t kScFriendGetAddList = 0x2DBB;
inline constexpr uint16_t kCmdFriendExplore = 0x2DC8;
inline constexpr uint16_t kScFriendExplore = 0x2DC9;
inline constexpr uint16_t kCmdFriendGetList = 0x2DB5;
inline constexpr uint16_t kScFriendGetList = 0x2DB6;
inline constexpr uint16_t kCmdFriendSendEnergy = 0x2DDD;
inline constexpr uint16_t kScFriendSendEnergy = 0x2DDE;
inline constexpr uint16_t kCmdFriendGiveEnergy = 0x2DE0;
inline constexpr uint16_t kScFriendGiveEnergy = 0x2DE1;
inline constexpr uint16_t kCmdFriendGiveAllEnergy = 0x2DE3;
inline constexpr uint16_t kCmdFriendSendAllEnergy = 0x2DE5;
inline constexpr uint16_t kScFriendSendAllEnergy = 0x2DE6;
inline constexpr uint16_t kScFriendSendEnergyMe = 0x2DDF;
// 王者 Boss 折扣券 (PM_ThemeBossManager). cs_titleboss_discount_ticket_info
// 0x4895 takes a u32 selector (every caller passes 0) and 0x4896 answers
// `u32 scalar, u16 active_count + rows, u16 used_count + rows`, each row
// `{u64 ticketID, u32 dataID, u32 flag, u32 field3, u32 field4, u8 state}`.
// No ticket table is modelled, so both lists are empty.
inline constexpr uint16_t kCmdTitlebossDiscountTicketInfo = 0x4895;
inline constexpr uint16_t kScTitlebossDiscountTicketInfo = 0x4896;
// Punch activity (PM_PunchManager). cs_punch_info 0x5cf9 has no body and
// 0x5cfa answers `u32 startTime, u32 endTime, u8 fightCount, u16 rankCount +
// rows, u16 iconCount + rows`; rank rows are `{u64 roleID}` and icon rows are
// `{u32 monsterID, u8 param1, u8 param2, u8 visible}`. The event is closed, so
// both lists are empty and start/end/fightCount are zero.
inline constexpr uint16_t kCmdPunchInfo = 0x5CF9;
inline constexpr uint16_t kScPunchInfo = 0x5CFA;
// cs_friend_send_energy: 1 = 送出（客户端把该好友置 canSendEnergy=2；仅 status 1
// 会去读后面的 u32 roleID），2 = 今天已经送过 / 不能送自己，3 = 找不到这个角色。
// sc_friend_give_energy 反过来用 0 = 成功（它的 1..4 全是错误提示），所以两边不是
// 同一套数字。领取没有拒绝分支：好友送的体力可以溢过挂机上限。
inline constexpr uint8_t kFriendSendOk = 1;
inline constexpr uint8_t kFriendSendRefused = 2;
inline constexpr uint8_t kFriendSendNoRole = 3;
inline constexpr uint8_t kFriendGiveOk = 0;
// 一次领取给多少体力、每天能送/能领几个好友。表里没有任何配置（xml 里没有
// friend 表），原版数值拿不到，这是本服写明的模型。
inline constexpr uint16_t kFriendEnergyPerClaim = 5;
inline constexpr uint8_t kFriendEnergyDailyLimit = 20;
// 飞机战场 (PM_KarosManager). cs_carlos_info 0x39d7 -> 0x39d8 carries the
// challenge ladder, the buy counters, the plane level and the owned-mine list;
// the airport page reads it as soon as its plane tab is opened.
//   cs_carlos_sign 0x39d1 -> 0x39d2  body: empty  reply: u8 status, u32 battlesLeft
//   cs_carlos_attack 0x39e8 -> 0x39e9  body: u32 roleID, u32 serverID, u8 targetID
//   cs_carlos_unrequest 0x39ff -> 0x3a00  body: empty  reply: u8 status
inline constexpr uint16_t kCmdKarosInfo = 0x39D7;
inline constexpr uint16_t kScKarosInfo = 0x39D8;
inline constexpr uint16_t kCmdKarosSign = 0x39D1;
inline constexpr uint16_t kScKarosSign = 0x39D2;
// 飞机升级/技能 (B4). Both are request+1 on the wire:
//   cs_carlos_plane_uplevel 0x39d3 (empty) -> 0x39d4 (u8 status; 0 = success)
//   cs_carlos_use_plane_skill 0x3a08 (u8 skillPos, u32 arg, u32 arg)
//     -> 0x3a09 (u8 status; on 0, u8 skillPos + u32 useTime)
inline constexpr uint16_t kCmdKarosPlaneUplevel = 0x39D3;
inline constexpr uint16_t kScKarosPlaneUplevel = 0x39D4;
inline constexpr uint16_t kCmdKarosUsePlaneSkill = 0x3A08;
inline constexpr uint16_t kScKarosUsePlaneSkill = 0x3A09;
// B4 尾: 特殊飞机解锁/选择 and the state push.
//   cs_carlos_plane_select 0x3a06 {u8 planeID} -> 0x3a07 {u8 status}:
//       status 0 = applied (manager is silent); status 1 = error toast.
//       Success also pushes 0x3a33 so the manager updates specialDisplayType.
//   cs_carlos_plane_change_plane 0x3a31 {u64 itemUID} -> 0x3a32 {u8 status}:
//       the client's PM_LayerUnionPlaneSign::onServerMsgRecv plays the unlock
//       animation and follows with 0x3a06 only when status == 1; 2..5 are the
//       four error toasts. It consumes the key item from the bag.
//   0x3a33 (server -> client state): {u16 n, n x {u8 planeID, u32 validTime},
//       u8 specialDisplayType}. PM_KarosManager::onServerMsgRecv inserts/updates
//       those (planeID -> validTime, -1 = permanent) and writes +0x210.
inline constexpr uint16_t kCmdKarosPlaneSelect = 0x3A06;
inline constexpr uint16_t kScKarosPlaneSelect = 0x3A07;
inline constexpr uint16_t kCmdKarosPlaneChange = 0x3A31;
inline constexpr uint16_t kScKarosPlaneChange = 0x3A32;
inline constexpr uint16_t kScKarosPlaneState = 0x3A33;
inline constexpr uint8_t kKarosPlaneSelectOk = 0;
inline constexpr uint8_t kKarosPlaneSelectRejected = 1;
inline constexpr uint8_t kKarosPlaneChangeOk = 1;
inline constexpr uint8_t kKarosPlaneChangeNoItem = 2;
inline constexpr uint8_t kKarosPlaneChangeUnknownKey = 3;
inline constexpr uint8_t kKarosPlaneChangeOwned = 4;
inline constexpr int64_t kKarosPlanePermanent = -1;
inline constexpr uint32_t kKarosPlaneRental7Days = 7U * 24U * 60U * 60U;
// 飞机装配/改装 (PM_PlaneEquipManager, B4 tail). All four requests answer with
// request+1:
//   cs_plane_equip_info 0x5b0b (empty) -> 0x5b0c
//       {u16 planeCount, planeCount x {u16 planeID, u16 slotCount,
//        slotCount x {u8 slot, u8 state, u64 itemUID}}}. PM_PlaneEquipManager::
//       sc_plane_equip_info clears its map and inserts one PlaneEquipSlot per
//       row; slot state 2 is hidden by PM_LayerUnionPlaneSign::refreshPlaneEquip
//       and state 1 renders the slot (itemUID 0 = empty slot). Only templates
//       with a plane_equip_sign row (6..55) are emitted: the slot cell draws the
//       equipped item's plane icon from that table and crashes on a missing row.
//       Each emitted template gets four slots. The item's planeID is written on
//       every non-zero row.
//   cs_plane_equip 0x5b05 {u16 planeID, u16 slot, u64 itemUID,
//       u16 oldPlaneID} -> 0x5b06 {u8 status, on 0: u16 planeID, u16 slot,
//       u64 itemUID}. Non-zero status shows text 21200161/21200162.
//   cs_plane_down_equip 0x5b07 {u16 planeID, u16 slot} -> 0x5b08
//       {u8 status, on 0: u16 planeID, u16 slot, u64 itemUID}.
//   cs_plane_item_equip 0x5b09 {} -> 0x5b0a (sc_item_equip layout):
//       TK_SceneLoading::initDataOnFrame requests the plane-equipped ItemData
//       rows right after cs_item_equip; ItemManager::onServerMsgRecv routes
//       both 0x296d and 0x5b0a through sc_item_equip, so the reply is
//       {u16 count, count x EquipRecord} with the slot in ItemData+0x48.
//   cs_plane_equip_compose_batch 0x5b0d {u8 mode, u64 itemUID} -> 0x5b0e
//       {u8 status}: 0 = done (PM_LayerPlaneEquipList redraws), 2 = missing
//       gold (23000424), 3 = invalid item (21200164), 4 = not enough copies
//       (21200165). mode 0 consumes five of the selected id; mode 1 groups all
//       Type-105 items sharing the selected item's Star/SubStar and composes
//       every full set of five. Each target id is the source id + 100 and both
//       the cost and the target line come from xml/plane_equip_combine.
inline constexpr uint16_t kCmdPlaneEquip = 0x5B05;
inline constexpr uint16_t kScPlaneEquip = 0x5B06;
inline constexpr uint16_t kCmdPlaneDownEquip = 0x5B07;
inline constexpr uint16_t kScPlaneDownEquip = 0x5B08;
inline constexpr uint16_t kCmdPlaneItemEquip = 0x5B09;
inline constexpr uint16_t kScPlaneItemEquip = 0x5B0A;
inline constexpr uint16_t kCmdPlaneEquipInfo = 0x5B0B;
inline constexpr uint16_t kScPlaneEquipInfo = 0x5B0C;
inline constexpr uint16_t kCmdPlaneEquipComposeBatch = 0x5B0D;
inline constexpr uint16_t kScPlaneEquipComposeBatch = 0x5B0E;
inline constexpr uint16_t kPlaneEquipItemType = 105;
inline constexpr uint8_t kPlaneEquipSlots = 4;
inline constexpr uint8_t kPlaneEquipSlotPresent = 1;
// Deterministic synthetic bag uid for Type-105 copies after the first: row 0
// keeps the legacy uid == item id; row i>=1 is 0x1_0000_0000 | (item_id << 16) | i.
// The client stores each row in its own ItemData, which is what lets the plane
// equip panel count copies by array length instead of the stack number.
inline constexpr uint64_t kPlaneCopyUidBase = 0x100000000ULL;
inline constexpr uint32_t kPlaneCopyMaxRows = 500;
inline constexpr uint8_t kPlaneEquipOk = 0;
inline constexpr uint8_t kPlaneEquipRejected = 1;
inline constexpr uint8_t kPlaneEquipComposeNoGold = 2;
inline constexpr uint8_t kPlaneEquipComposeInvalid = 3;
inline constexpr uint8_t kPlaneEquipComposeNotEnough = 4;
// M41 exclusive-equipment level-up (PM_ExcluEquipManager):
//   cs_exclue_equip_flag 0x27A0 {} -> 0x27A1 {u8 flag}: 0 = the client has not
//       upgraded an exclusive equipment yet (show the first-time hint), 1 = it
//       has. The byte lives in PM_ExcluEquipManager+0x18 and gates the level-up
//       panel's opening prompt.
//   cs_exclue_equip_levelup 0x2985 {u64 itemUID, u32 costID, u16 count} -> 0x2986
//       {u8 status}: count is the number of 34100 能量源石 consumed; each adds
//       excluisve_item_exp (10) exp. costID is the fixed excluisve_item_id
//       (34100) from PM_ExcluEquipManager::getExcluEquipCostID. Levels and
//       thresholds come from xml/ger_exclusive/equip_exp (star 4..7, max level
//       100). Success pre-pushes 0x2984 + 0x296D so the client's ItemData has the
//       new level/exp before 0x2986 plays the animation.
// M41 日常奖励面板 (TK_LayerDailyReward / PM_ChampionshipFunctionDialog):
//   cs_daily_get_list 0x2AF9 {} -> 0x2AFA {u16 n, n x {u8 type, u8 value, u8 isGet}}
//       (ItemManager::sc_daily_get_list). The two rows are type 1 = title reward
//       (`reward_title` row for the role title, 0 here, `value` = row id) and
//       type 2 = daily login reward (`reward_daily` row id, 1..30 then the
//       repeating 5-day loop 31..90). isGet flips to 1 once claimed.
//   cs_daily_draw 0x2AFD {u8 type} -> 0x2AFE: success reads {u8 status=1,
//       u8 type, u8 value, u8 isGet=1}; any other status is one byte and the
//       client logs "Daily reward failed. errcode:%d".
inline constexpr uint16_t kCmdDailyGetList = 0x2AF9;
inline constexpr uint16_t kScDailyGetList = 0x2AFA;
inline constexpr uint16_t kCmdDailyDraw = 0x2AFD;
inline constexpr uint16_t kScDailyDraw = 0x2AFE;
inline constexpr uint8_t kDailyDrawOk = 1;
inline constexpr uint8_t kDailyDrawInvalid = 2;
inline constexpr uint8_t kDailyDrawAlready = 3;
inline constexpr uint8_t kDailyDrawNoConfig = 4;
inline constexpr uint8_t kDailyDrawFailed = 5;
inline constexpr uint8_t kDailyRewardTypeTitle = 1;
inline constexpr uint8_t kDailyRewardTypeDaily = 2;
inline constexpr uint8_t kDailyRewardTitleId = 0;
inline constexpr uint8_t kDailyRewardLastId = 90;
inline constexpr uint8_t kDailyRewardLoopStart = 31;
// M41 Z 纯晶 (PM_ZEquipManager / PM_LayerGerZEquipGrow /
// PM_LayerGerZEquipRefine / PM_LayerZEquipUpgrade):
//   cs_zequip_advance 0x29C0 {u64 itemUID, u16 count, count x u64 costUIDs,
//       u64 gerID} -> 0x29C1 {u8 status}: 0 success, 1 invalid target/no
//       config, 2 material mismatch/short, 3 coin short, 4 refine pending,
//       5 save failed, 6 malformed.
//   cs_zequip_refine_attr 0x29C2 {u64 itemUID} -> 0x29C3: status 0 carries
//       {u64 itemUID, u16 count, count x TK_ZItemAttribute{u8 idx, u8 server
//       attr, u32 value}, u8 oldSlot}; failures 1 invalid item, 2 invalid slot,
//       3 material short, 4 save/system failed. The same 0x29C3 frame answers
//       cs_zequip_refine 0x29C4 {u64 itemUID, u8 slot, u8 count(1|10)} and is
//       replayed by 0x29C2 after a relog while a pending roll exists.
//   cs_zequip_confirm_attr 0x29C5 {u64 itemUID, u8 choice} -> 0x29C6 {u8
//       status}: choice 0 cancels the pending roll, 1..N commits the matching
//       candidate. 0 success, 1 invalid/no pending/bad choice, 2 save failed.
inline constexpr uint16_t kCmdZEquipAdvance = 0x29C0;
inline constexpr uint16_t kScZEquipAdvance = 0x29C1;
inline constexpr uint16_t kCmdZEquipRefineAttr = 0x29C2;
inline constexpr uint16_t kScZEquipRefineAttr = 0x29C3;
inline constexpr uint16_t kCmdZEquipRefine = 0x29C4;
inline constexpr uint16_t kCmdZEquipConfirmAttr = 0x29C5;
inline constexpr uint16_t kScZEquipConfirmAttr = 0x29C6;
inline constexpr uint8_t kZEquipAttrSlots = 4;
inline constexpr uint8_t kZEquipAdvanceOk = 0;
inline constexpr uint8_t kZEquipAdvanceInvalid = 1;
inline constexpr uint8_t kZEquipAdvanceNoMaterial = 2;
inline constexpr uint8_t kZEquipAdvanceNoGold = 3;
inline constexpr uint8_t kZEquipAdvancePending = 4;
inline constexpr uint8_t kZEquipAdvanceFailed = 5;
inline constexpr uint8_t kZEquipAdvanceMalformed = 6;
inline constexpr uint8_t kZEquipRefineOk = 0;
inline constexpr uint8_t kZEquipRefineInvalid = 1;
inline constexpr uint8_t kZEquipRefineBadSlot = 2;
inline constexpr uint8_t kZEquipRefineNoMaterial = 3;
inline constexpr uint8_t kZEquipRefineFailed = 4;
inline constexpr uint8_t kZEquipConfirmOk = 0;
inline constexpr uint8_t kZEquipConfirmInvalid = 1;
inline constexpr uint8_t kZEquipConfirmFailed = 2;
inline constexpr uint8_t kZEquipCrystalItemType = 95;
// M41 formation equipment (PM_FormationEquipManager 0x46B7/0x46B9/0x46BA):
//   cs_formationequip_refine_attr 0x46B7 {u64 itemUID} and cs_formationequip_refine
//       0x46B9 {u64 itemUID, u8 slot, u8 count(1|10)} both answer 0x46B8:
//       status 1 carries {u64 itemUID, u16 n, n x TK_ZItemAttribute{u8 idx,
//       u8 server attr, u32 value}, u8 oldSlot}; failure statuses 2 invalid
//       item, 3 invalid slot/pending, 4 material short, 5 system failure.
//   cs_formationequip_confirm_attr 0x46BA {u64 itemUID, u8 choice} -> 0x46BB
//       {u8 status}: 1 success, 2 invalid/no pending/bad choice, 3 save failed.
inline constexpr uint16_t kCmdFormationEquipRefineAttr = 0x46B7;
inline constexpr uint16_t kCmdFormationEquipRefine = 0x46B9;
inline constexpr uint16_t kScFormationEquipRefineAttr = 0x46B8;
inline constexpr uint16_t kCmdFormationEquipConfirmAttr = 0x46BA;
inline constexpr uint16_t kScFormationEquipConfirmAttr = 0x46BB;
inline constexpr uint16_t kFormationEquipItemType = 106;
inline constexpr uint8_t kFormationEquipRefineOk = 1;
inline constexpr uint8_t kFormationEquipRefineInvalid = 2;
inline constexpr uint8_t kFormationEquipRefineBadSlot = 3;
inline constexpr uint8_t kFormationEquipRefineNoMaterial = 4;
inline constexpr uint8_t kFormationEquipRefineFailed = 5;
inline constexpr uint8_t kFormationEquipConfirmOk = 1;
inline constexpr uint8_t kFormationEquipConfirmInvalid = 2;
inline constexpr uint8_t kFormationEquipConfirmFailed = 3;
inline constexpr uint16_t kCmdExclueEquipFlag = 0x27A0;
inline constexpr uint16_t kScExclueEquipFlag = 0x27A1;
inline constexpr uint16_t kCmdExclueEquipLevelUp = 0x2985;
inline constexpr uint16_t kScExclueEquipLevelUp = 0x2986;
inline constexpr uint16_t kExclusiveEquipTypeMin = 101;
inline constexpr uint16_t kExclusiveEquipTypeMax = 104;
inline constexpr uint8_t kExclueEquipLevelUpOk = 0;
inline constexpr uint8_t kExclueEquipLevelUpInvalid = 1;
inline constexpr uint8_t kExclueEquipLevelUpNoItem = 2;
inline constexpr uint8_t kExclueEquipLevelUpNoCost = 3;
inline constexpr uint8_t kExclueEquipLevelUpMaxLevel = 4;
inline constexpr uint8_t kExclueEquipLevelUpFailed = 5;
inline constexpr uint16_t kCmdKarosAttack = 0x39E8;
inline constexpr uint16_t kScKarosAttack = 0x39E9;
inline constexpr uint16_t kCmdKarosUnrequest = 0x39FF;
inline constexpr uint16_t kScKarosUnrequest = 0x3A00;
// The battlefield itself. PM_Carlos_Player::update / PM_Carlos_Mine::update are the
// only two row parsers involved, so every frame below is those rows in the order
// the decompiled readers walk them:
//   0x39df -> 0x39e0  body: empty. PM_KarosManager::sc_carlos_war_base_info
//                     @0x14134e0: u8 status, u32 endTime (+0x1d8),
//                     4 x u16 米 (A.x, A.y, D.x, D.y as +0x78..+0x84 floats /10),
//                     u16 n + n x PM_Carlos_Mine (27B),
//                     u16 n + n x PM_Carlos_Player,
//                     u16 n + n x PM_Carlos_Bomb.
//                     status 1 is the whole point: it sets isInWar (+0x20a) and
//                     toShowTip creates PM_LayerKarosOpen 0.5s later, which asks
//                     0x39e4 and then creates PM_LayerKarosMain.
//   0x39e4 -> 0x39e5  body: empty. One PM_Carlos_Player row (mine) + u16 n + n x
//                     PM_Carlos_BaseSkill (11B). PM_LayerKarosOpen::onServerMsgRecv
//                     @0x175xxx creates the war layer on this reply.
//   0x39d5 -> 0x39d6  body: empty. sc_carlos_buy @0x140eb24: u8 status,
//                     u16 curBuyTimes, u16 buyLeft; 0 also bumps canBattleTime.
//   0x39ea -> 0x39eb  body: u8 mineID. sc_carlos_ownMine @0x140bb10 reads nothing
//                     and returns 1, i.e. a bare ack.
inline constexpr uint16_t kCmdKarosWarBaseInfo = 0x39DF;
inline constexpr uint16_t kScKarosWarBaseInfo = 0x39E0;
inline constexpr uint16_t kCmdKarosSelf = 0x39E4;
inline constexpr uint16_t kScKarosSelf = 0x39E5;
inline constexpr uint16_t kCmdKarosBuy = 0x39D5;
inline constexpr uint16_t kScKarosBuy = 0x39D6;
inline constexpr uint16_t kCmdKarosOwnMine = 0x39EA;
inline constexpr uint16_t kScKarosOwnMine = 0x39EB;
inline constexpr uint16_t kKarosBattlesPerDay = 3;
inline constexpr uint16_t kKarosBuyMax = 3;
inline constexpr uint16_t kKarosPlaneLevel = 1;
// sc_carlos_buy status: 0 花钻成功 (the client then bumps canBattleTime), 1 is
// 文字 20000408 and 2 is 20000409. PM_LayerKarosSign::onAddClick shows the price
// with getNeedGold(getCurBuyTimes), which indexes the array 0x39d8 fills, so the
// ladder below is both what the panel prints and what a buy charges.
inline constexpr uint8_t kKarosBuyStatusOk = 0;
inline constexpr uint8_t kKarosBuyNoDiamond = 1;
inline constexpr uint8_t kKarosBuyFull = 2;
inline constexpr std::array<uint32_t, kKarosBuyMax> kKarosBuyPrices = {100, 200, 300};
// The mine map. xml/item/megamine.xml holds exactly five <mine Id> rows (1..5) and
// PM_KarosManager::getMineTempleteBy returns null for anything else, which
// PM_NodeResoucePoint::setData dereferences without a check - so a targID outside
// 1..5 crashes the war layer. Positions are ours: PM_Carlos_Mine::update decodes
// posX/posY with an **unsigned** /10 (disassembly: umull + lsr #35), so a negative
// coordinate cannot round-trip and the map's own +-260 design grid from
// xml/mineisland/mineresource is unusable here. The values are map units, sent
// x10, spread over the obj_megawar_map scroll container.
struct KarosMineSpot {
  uint8_t targ_id = 0;
  uint16_t x = 0;
  uint16_t y = 0;
};
inline constexpr std::array<KarosMineSpot, 5> kKarosMineSpots = {{
    {1, 120, 380}, {2, 260, 460}, {3, 400, 360}, {4, 180, 220}, {5, 360, 160}}};
// Where my plane and the defender spawn (A/D positions of 0x39e0). The plane's
// start position is what PM_NodeResoucePoint::setData compares against a mine's
// posX/posY once targetID matches, so A sits at a corner of the same grid.
inline constexpr uint16_t kKarosAttackerPosX = 120;
inline constexpr uint16_t kKarosAttackerPosY = 520;
inline constexpr uint16_t kKarosDefenderPosX = 460;
inline constexpr uint16_t kKarosDefenderPosY = 120;
// One war session, in seconds. 0x39e0's endTime is the countdown the war layer
// prints; the sign-up is what opens the map (see OnKarosWarBaseInfo).
inline constexpr uint32_t kKarosWarSeconds = 1800;
// PM_Carlos_Mine::update: u8 targID, u8 owner, u8 attackerNum, u8 defenderNum,
// u32 gas, u32 nowGas, u32 aGas, u32 dGas, u32 ownSec, u16 posX/10, u16 posY/10.
// owner 1 = 已占领 (whenTickOver draws imageOuring/oured inside ownSec and
// imageNormal otherwise); gas is the mine's total resource. The attacker plane's
// speed comes from xml/item/megaaircraft (滑翔机 60), sent x10.
inline constexpr uint32_t kKarosMineGas = 3000;
// 资源 target of the war HUD: PM_LayerKarosRab::tikctime divides aGas by it for the
// "资源：x/y" bar at the top of the map, so 0 makes the panel print 0/0. One full
// mine is the goal, and the collection itself (cs_carlos_mov 0x39e6 / ownMine
// 0x39ea) is not modelled yet, which is why aGas stays 0.
inline constexpr uint32_t kKarosWinNeedRes = kKarosMineGas;
inline constexpr uint8_t kKarosOwnerFree = 0;
inline constexpr uint8_t kKarosOwnerMine = 1;
inline constexpr uint8_t kKarosPlaneSpeed = 60;
inline constexpr uint8_t kKarosPlaneBlood = 100;
// 0x39d4: 0 success, nonzero = text 20000393 + status in PM_LayerPlaneUpdate.
// 0x3a09: 0 success; nonzero statuses select the client's 20000605.. message
// table. The exact wording of each code is client-side, so these are the
// server's own stable reason codes.
inline constexpr uint8_t kKarosUplevelOk = 0;
inline constexpr uint8_t kKarosUplevelNoNext = 1;
inline constexpr uint8_t kKarosUplevelNoRes = 2;
inline constexpr uint8_t kKarosSkillOk = 0;
inline constexpr uint8_t kKarosSkillNotSigned = 1;
inline constexpr uint8_t kKarosSkillInvalid = 2;
inline constexpr uint8_t kKarosSkillPassive = 3;
inline constexpr uint8_t kKarosSkillCooldown = 4;
// 9-byte PM_Carlos_BaseSkill row of sc_carlos_self 0x39e5:
// u8 skillPos, u16 skillID, u32 useTime, u16 skillCDTime.
inline constexpr size_t kKarosMaxSkillSlots = 4;
inline constexpr uint32_t kKarosSkillItemMin = 23101;
inline constexpr uint32_t kKarosSkillItemMax = 23415;
// PM_Carlos_Player's `type`: 1 = 攻方 (attacker), 2 = 守方. The war layer mirrors
// the attack/defender sprites when the type is 2 and refreshes a mine's number
// with attackerNum or defenderNum depending on it, so a single-player session
// always sits on the attacking side.
inline constexpr uint8_t kKarosPlayerTypeAttacker = 1;
// 移动. cs_carlos_mov 0x39e6 = one u8 mine id (PM_NodeResoucePoint::onGoClick),
// reply sc_carlos_move 0x39e7 = one u8: 3 prints text 20000604 (不可前往) and every
// other value is silent, and PM_LayerKarosMain's own case 0x39e7 only flips
// `setWillNeedShow(1)` on my craft node.
//   cs_carlos_mov_stop 0x39f1 -> 0x39f2  body empty, reply empty (stub returns 1)
// The flight itself is animated by the client from the player row: ticktime()
// interpolates start -> end over `distance / speed` seconds counted from
// startSec, so moving my plane means re-sending sc_carlos_self 0x39e5 (myPlayer)
// plus sc_carlos_update 0x39ec with my id, which makes PM_LayerKarosMain call
// upDatePlane() and recompute the node's duration.
// The `fly` byte of a PM_Carlos_Player row is NOT a flight flag: getFly() returns
// it (+0x90) and PM_NodeKarosAirCraft::setData feeds it to
// PM_KarosManager::getAirCraftTempleteByID, which is the aircraft table of
// xml/item/megaaircraft.xml (Id 1 滑翔机 speed 60, 2 直升机 78, ...). Zero means "no
// template", and setTemplete then dereferences the null template and takes the
// client down. So every row carries a real aircraft id; the 走路 animation is
// implied by start != end plus startSec.
inline constexpr uint8_t kKarosAircraftId = 1;
inline constexpr uint16_t kCmdKarosMove = 0x39E6;
inline constexpr uint16_t kScKarosMove = 0x39E7;
inline constexpr uint16_t kCmdKarosMoveStop = 0x39F1;
inline constexpr uint16_t kScKarosMoveStop = 0x39F2;
inline constexpr uint8_t kKarosMoveOk = 0;
inline constexpr uint8_t kKarosMoveRefused = 3;
// sc_carlos_update 0x39ec @0x14126b0: u16 n + n x {u32 roleID, u32 serverID,
// PM_Carlos_Player::updatePart}, then u16 n + n x {u8 targID,
// PM_Carlos_Mine::updatePart}. Both parts are the full row minus its key, and the
// layer walks them to call upDatePlane() / updateRes(), which is the only path
// that moves a sprite already on the map.
inline constexpr uint16_t kScKarosUpdate = 0x39EC;
// 矿详情. cs_carlos_mine_detail 0x39e2 = one u8 mine id, and ticktime() sends it
// the moment a flight animation ends (that is the only automatic arrival signal the
// client gives us). The reply PM_LayerKarosMain's case 0x39e3 reads:
//   u8 targID, PM_Carlos_Mine::updatePart (27B), u8 (read and unused),
//   u16 n + n x {u32 roleID, u32 serverID, PM_Carlos_Player::updatePart}  attackers,
//   u16 n + n x {the same}                                                defenders,
// and then creates PM_LayerKarosRab (the 抢夺 panel) with setMine(id, owner).
inline constexpr uint16_t kCmdKarosMineDetail = 0x39E2;
inline constexpr uint16_t kScKarosMineDetail = 0x39E3;
// 排行榜. cs_carlos_rank_list 0x3a01 = one u8 season (1 = 本赛季 from
// PM_LayerKarosRank::onNowSeasonClick, 2 = 上赛季 from onFontSeasonClick), the
// reply 0x3a02 is parsed by PM_LayerKarosRank::onServerMsgRecv @0x175319c and by
// PM_LayerKarosSign::onServerMsgRecv (the sign page opens the panel itself):
//   u8 status (only 1 enters the success branch; anything else prints a text),
//   u8 season,
//   u32 year, u32 season number (the panel's "YYYY年第N赛季" header; we send the
//                        local year and quarter),
//   u16 n + n x PM_Carlos_RankData row,
//   one extra PM_Carlos_RankData row = 自己 (always read).
// PM_Carlos_RankData::create @0x140ef58 reads 14 fields, in this order:
//   u32 roleID, string name, u8 isMale, u32 head, u8 roleTitle, u16 level,
//   u64 score, u32 winCount, u32 failCount, u32 equalCount, u32 rank,
//   u32 serverID, u8 planeType, u8 vip.
// The board comes from the `karos` rows (score = cumulative damage), so the win
// and fail counters this server does not track are sent as 0.
inline constexpr uint16_t kCmdKarosRankList = 0x3A01;
inline constexpr uint16_t kScKarosRankList = 0x3A02;
inline constexpr uint8_t kKarosRankSeasonNow = 1;
inline constexpr uint8_t kKarosRankSeasonLast = 2;
inline constexpr uint8_t kKarosRankStatusOk = 1;
inline constexpr uint32_t kKarosRankServerId = 1;
// B4 尾巴 3: the remaining PM_KarosManager report/chat/season/reborn commands.
// All are request+1 except cs_carlos_talk 0x39f6 -> sc_carlos_talk 0x39fb:
//   0x39ed cs_carlos_role_dtl {u32 roleID, u32 serverID} -> 0x39ee
//       {u16 n + n x PM_Carlos_Fairy (17B),
//        u16 n + n x PM_Carlos_Replay_Dtl (u8 win, u64 uid, string attack,
//                                          string defend),
//        u16 value, u16 n + n x u16}. Empty rows are valid; the layer opens
//       PM_LayerKarosPlayerReport with the arrays.
//   0x39ef cs_carlos_replay {u64 replayUID} -> 0x39f0 u8 status (2 = toast
//       30000041; any other status continues with u16 + fight block).
//   0x39f6 cs_carlos_talk {raw string bytes, no length prefix} -> 0x39fb
//       one PM_Carlos_Talk row: u32 roleID, string name, string text, u8 ext.
//   0x39f7 cs_carlos_get_talk (empty) -> 0x39f8 u16 n + n x PM_Carlos_Talk.
//   0x39f9 cs_carlos_get_rank (empty) -> 0x39fa u16 n + n x PM_Carlos_Rank_Dtl
//       (u32 roleID, u32 serverID, u16 level, u16 get, u16 score, u16 kill,
//        string name, u8 type). The manager handler ignores the payload.
//   0x39fd cs_carlos_reborn (empty) -> 0x39fe u8 status (1 clears rebornSec).
//   0x3a04 cs_carlos_season_info (empty) -> 0x3a05 u8 status==1 + u32 endTime.
inline constexpr uint16_t kCmdKarosRoleDtl = 0x39ED;
inline constexpr uint16_t kScKarosRoleDtl = 0x39EE;
inline constexpr uint16_t kCmdKarosReplay = 0x39EF;
inline constexpr uint16_t kScKarosReplay = 0x39F0;
inline constexpr uint16_t kCmdKarosTalk = 0x39F6;
inline constexpr uint16_t kScKarosTalk = 0x39FB;
inline constexpr uint16_t kCmdKarosGetTalk = 0x39F7;
inline constexpr uint16_t kScKarosGetTalk = 0x39F8;
inline constexpr uint16_t kCmdKarosGetRank = 0x39F9;
inline constexpr uint16_t kScKarosGetRank = 0x39FA;
inline constexpr uint16_t kCmdKarosReborn = 0x39FD;
inline constexpr uint16_t kScKarosReborn = 0x39FE;
inline constexpr uint16_t kCmdKarosSeasonInfo = 0x3A04;
inline constexpr uint16_t kScKarosSeasonInfo = 0x3A05;
inline constexpr uint8_t kKarosRebornOk = 1;
inline constexpr uint8_t kKarosRebornRejected = 0;
inline constexpr uint8_t kKarosReplayUnavailable = 2;
// 采集: standing on a mine fills its aGas at this rate (resource units per
// second), and `kKarosWinNeedRes` is the HUD's denominator, so one held mine
// fills the bar in `kKarosWinNeedRes / kKarosGasPerSecond` seconds.
inline constexpr uint32_t kKarosGasPerSecond = 50;
// Flight time floor. travel = distance / kKarosPlaneSpeed, but never under this,
// so a hop between two neighbouring mines is still visible.
inline constexpr uint32_t kKarosTravelMinSeconds = 2;
// 飞机战场里的位置. Session state, not a role column: the map is re-entered from the
// spawn point, and none of the client's frames carry a "where am I" that would
// survive a restart anyway. `target` is the mine we are flying to and `arrive_at`
// the second the server lets the arrival through; `at_mine`/`arrived_at` drive the
// aGas ramp the HUD's 资源 bar reads.
struct KarosPlaneState {
  uint16_t x = kKarosAttackerPosX;
  uint16_t y = kKarosAttackerPosY;
  uint8_t target = 0;       // mine targID being flown to, 0 = idle
  uint8_t at_mine = 0;      // mine we stand on, 0 = none
  uint32_t arrive_at = 0;   // unix seconds; 0 = no flight in progress
  uint32_t arrived_at = 0;  // unix seconds we landed, drives aGas
  // Skill cooldowns live in Role::KarosState::plane_skill_cd (schema v43), keyed
  // by unlocked skill id, so reconnecting keeps the countdown.
};
// sc_carlos_sign status. 0 is 报名成功 (text 20000429 + setIsSign(1)); 5/6/7 are
// 20000420/20000421/20000422, the only other three with real text. The reply also
// carries the remaining challenges as a u32 into PM_KarosManager+0x240.
inline constexpr uint8_t kKarosSignOk = 0;
inline constexpr uint8_t kKarosSignAlready = 5;
inline constexpr uint8_t kKarosSignNoBattle = 6;
// sc_carlos_attack. Only `(byte)(status - 1) < 2` parses the u16 + fight block;
// every other value shows text. 1 = 打赢 (the mine is taken), 2 = 打输.
inline constexpr uint8_t kKarosAttackWin = 1;
inline constexpr uint8_t kKarosAttackLose = 2;
inline constexpr uint8_t kKarosAttackNotSigned = 3;
inline constexpr uint8_t kKarosAttackNoBattle = 4;
inline constexpr uint8_t kKarosAttackBadTarget = 5;
inline constexpr uint8_t kKarosAttackSelf = 6;
// sc_carlos_unrequest: 0 clears the sign-up and prints 20000430, 1 clears it
// silently. Both take the same setIsSign(0) branch.
inline constexpr uint8_t kKarosUnrequestOk = 1;
inline constexpr uint8_t kKarosUnrequestIdle = 0;
// The plane fight's NPC defender: xml/mineisland's `mapid` names the map and
// xml/mineresource's `resourcesize` (1..3) the mine's tier, so the defender's
// level is `tier * 2` capped by the attacker's front spirit - the same "the
// island can always be dented" rule the 龙穴 islands use.
inline constexpr uint32_t kKarosEnemyType = 5020;
// What one won attack pays, in 金币 per point of damage dealt. Same rate as the
// 龙穴 board (kDragonGoldPerDamage) so the two war maps read alike.
inline constexpr uint32_t kKarosGoldPerDamage = 10;
// How long a captured mine stays owned, in seconds. The client counts the mine's
// ownSec down and 0x39eb re-arms it; one minute keeps the loop observable.
inline constexpr uint32_t kKarosMineOwnSeconds = 60;
// The remaining dragon commands the client registers. 0x3a1a 激活一座岛 is the
// only one with a body: `u32 targID`; the reply 0x3a1b is `u8 status` and, when
// status is 1, the same `u32 targID` + 25-byte island part the attack reply uses.
// 0x3a25 角色详情 and 0x3a29 岛屿详情 are parsed by stubs that read nothing and
// return 1, so their replies are empty.
inline constexpr uint16_t kCmdDragonActive = 0x3A1A;
inline constexpr uint16_t kScDragonActive = 0x3A1B;
inline constexpr uint16_t kCmdDragonRoleDtl = 0x3A25;
inline constexpr uint16_t kScDragonRoleDtl = 0x3A26;
inline constexpr uint16_t kCmdDragonIslandDetail = 0x3A29;
inline constexpr uint16_t kScDragonIslandDetail = 0x3A2A;
// Push after an attack: sc_carlos_relic_war_update 0x3a13 refreshes the aircraft
// list and the two numbers at the bottom of the war map (attack / damage), which
// is exactly what one attack changes and what the attack reply does not carry.
inline constexpr uint16_t kScDragonWarUpdate = 0x3A13;
// Broadcast after an attack: sc_carlos_relic_update 0x3a2f carries the same
// attack/damage counters plus the island rows and the 大boss deadline, so every
// connected client sees the shared pool move, not only the attacker.
inline constexpr uint16_t kScDragonUpdate = 0x3A2F;
// 龙穴 plane movement and chat (M23 slice 5). All four are request/reply pairs:
//   cs_carlos_relic_mov 0x3a14 {u32 targID} -> 0x3a15 u8 status (0 = ok,
//       2 = 50000108, the client's refusal text)
//   cs_carlos_relic_mov_stop 0x3a16 {} -> 0x3a17 empty
//   cs_carlos_relic_talk 0x3a2b {string text} -> 0x3a2e one PM_Carlos_Talk row
//       (u32 roleID, string name, string text, u8 ext)
//   cs_carlos_relic_get_talk 0x3a2c {} -> 0x3a2d u16 n + n x PM_Carlos_Talk
inline constexpr uint16_t kCmdDragonMove = 0x3A14;
inline constexpr uint16_t kScDragonMove = 0x3A15;
inline constexpr uint16_t kCmdDragonMoveStop = 0x3A16;
inline constexpr uint16_t kScDragonMoveStop = 0x3A17;
inline constexpr uint16_t kCmdDragonTalk = 0x3A2B;
inline constexpr uint16_t kScDragonTalk = 0x3A2E;
inline constexpr uint16_t kCmdDragonGetTalk = 0x3A2C;
inline constexpr uint16_t kScDragonGetTalk = 0x3A2D;
inline constexpr uint8_t kDragonMoveOk = 0;
inline constexpr uint8_t kDragonMoveRefused = 2;
// sc_carlos_relic_sign status. 1 is the only value that reaches the "报名成功"
// branch (text 50000110 + setIsSign(1)); 2 is 20000390 and 3 is 50000119, the two
// other statuses that print real text. 0 and 4..0x16 only show a message.
inline constexpr uint8_t kDragonSignOk = 1;
inline constexpr uint8_t kDragonSignAlready = 2;
inline constexpr uint8_t kDragonSignBadSlot = 3;
// sc_carlos_relic_buy status: 0 pays out (the parser bumps canBattleTime +1 and
// reads the rest of the frame), 1 is 20000408 (买不了) and everything else 20000409.
inline constexpr uint8_t kDragonBuyOk = 0;
inline constexpr uint8_t kDragonBuyMaxed = 1;
inline constexpr uint8_t kDragonBuyNoGold = 2;
// sc_carlos_relic_attack status: only 1 and 2 take the `(byte)(status - 1) < 2`
// branch that reads the fight block, the island part and the reward; every other
// value just pops a message. 1 = 打赢 (the island loses HP), 2 = 打输 (the island
// keeps its HP, the role still spends the attempt).
inline constexpr uint8_t kDragonAttackWin = 1;
inline constexpr uint8_t kDragonAttackLose = 2;
inline constexpr uint8_t kDragonAttackNotSigned = 3;
inline constexpr uint8_t kDragonAttackNoBattle = 4;
inline constexpr uint8_t kDragonAttackNoIsland = 5;
// sc_carlos_relic_open_reward_box: 1 = the reward list follows, anything else is
// silently ignored (the parser only calls removeAllObjects).
inline constexpr uint8_t kDragonBoxOk = 1;
inline constexpr uint8_t kDragonBoxBad = 0;
// What one attack pays, in 金币 per point of damage. Mirrors the world boss rate
// (kNanmGoldPerDamage) so the two damage boards read the same way; the number is
// this server's own, no table carries it.
inline constexpr uint32_t kDragonGoldPerDamage = 10;
// What the three boxes pay, as multipliers of the row's `quality` (5/4/3 in
// xml/item/dragonBox): 金币, then 钻石, then 徽章. The 徽章 goes out as item 20006
// because PM_LayerDragonReward::onServerMsgRecv @0x1590408 special-cases that id
// and pops the "获得 徽章 x N" title-with-detail window.
inline constexpr uint32_t kDragonBoxGoldPerQuality = 1000;
inline constexpr uint32_t kDragonBoxDiamondPerQuality = 10;
inline constexpr uint32_t kDragonBoxBadgePerQuality = 100;
// The island's "spirit". xml/item/dragonmine names a 矿 and a resource, not a
// general, so the fight frame borrows the world boss's default type (5020) at the
// role's level; MakeEnemy falls back to its table-less stats if the id is missing.
inline constexpr uint32_t kDragonEnemyType = 5020;
// Challenges a role gets per local day (`canBattleTime`), and the paid refills on
// top of them (`buyLeft`). Nothing in xml/item/dragon* carries either number, so
// both ladders are this server's own; 3/3 keeps the panel's `N/1` badge and the
// `+` button meaningful.
inline constexpr uint16_t kDragonBattlesPerDay = 3;
inline constexpr uint32_t kDragonBuyMax = 3;
// Price of one refill, in gold: PM_LayerDragonSign::onAddClick @0x1591xxx compares
// `getGold() + getGoldBoune()` against it before calling goBuy() (0x3a1f), so the
// currency has to be 金币 and the number has to fit a u32.
inline constexpr uint32_t kDragonBuyGold = 20000;
// Gold price of the three box rows, in the order xml/item/dragonBox lists them
// (龙灵 / 龙魂 / 龙髓). PM_LayerDragonReward::onRewardClick0..2 @0x1591xxx compare
// the role's gold against this and then send cs_carlos_relic_open_reward_box.
inline constexpr uint32_t kDragonBoxGold[3] = {50000, 20000, 10000};
// sc_carlos_relic_info reads the reward rows' star level **once**, before the
// name list, and hands the same value to every row (`setRank`), so all three boxes
// are painted with one colour; 5 is the best (龙灵宝箱's own quality).
inline constexpr uint8_t kDragonBoxRank = 5;
// Box rows the frame carries. PM_LayerDragonReward::setData @0x1591838 only draws
// `i < 3`, so a fourth row would never show.
inline constexpr uint8_t kDragonBoxSlots = 3;
// sc_carlos_relic_war_base_info's first byte: 1 tells the client the war is
// running (PM_DragonManager::sc_carlos_relic_war_base_info sets isSign/isInWar and
// clears isInReady only for 1). This server runs one always-open window.
inline constexpr uint8_t kDragonWarStatusRunning = 1;
// `islandState` of an island nobody has killed yet. PM_NodeSmallBossPoint::
// onResetWnd @0x1c168xx maps 1 = 可攻打 (play "show"), 2 = 刚倒下, 3 = 复活等待,
// 5 = 蛋, 6 = 存活并带血条; 1 is the only value that leaves the island attackable.
inline constexpr uint32_t kDragonIslandStateActive = 1;
// `islandState` of an island whose pool someone emptied. PM_NodeSmallBossPoint::
// onResetWnd pairs 2 with the "刚倒下" animation; nothing on this server revives an
// island except the schema reset, so 2 is terminal here.
inline constexpr uint32_t kDragonIslandStateDead = 2;
// Every island's HP pool. `maxHp`/`nowHp` are the two u64 the frame carries and
// the client prints `nowHp * 100 / maxHp` as a percentage; no table has the
// number, so this is the server's ladder, deliberately large enough to survive a
// whole evening of attacks.
inline constexpr uint64_t kDragonIslandMaxHp = 100000;
// `targID` of an island is the client's island-map key (cast to signed char) and
// the index into `PM_LayerDragonMain`'s CCB arrays. `gui_main_dragon.ccbi` only
// owns five normal boss slots (m_pBossAtt1..5, m_pBossHpPercent1..5, ...), and
// `PM_LayerDragonMain::init @0x148bf8c` branches on key 6 for the 大boss node
// before indexing those arrays, so the wire must carry five normal slots 1..5
// plus the 大boss slot 6. The 20 `xml/item/dragonmine` rows are nature templates:
// a slot's `natureType` picks the template while its `targID` is the slot key.
inline constexpr uint8_t kDragonNormalIslandSlots = 5;
inline constexpr uint32_t kDragonBigBossTargId = 6;
inline constexpr uint8_t kDragonActiveIslandRows = kDragonNormalIslandSlots + 1;
// Zone of every row of the damage ranking. One process serves one zone, the same
// assumption sc_gerBook_rank makes (kGerBookRankZone).
inline constexpr uint32_t kDragonZone = 1;
// 龙穴 plane row (PM_Carlos_Player::update) uses the same ship templates the
// client loads through PM_DragonManager::initAirCraftTemplete from
// xml/item/megaaircraft: id 1 滑翔机 at speed 60. Positions are design pixels x10
// on the wire; the client divides both by 10. The spawn sits in the open middle
// of the 640x1223 map, clear of the HUD so the plane's stop button is tappable;
// island rows carry their own map coordinates (DragonIslandPosX/Y in world.cpp),
// so a hop still animates for kDragonTravelMinSeconds at least.
inline constexpr uint8_t kDragonAircraftId = 1;
inline constexpr uint16_t kDragonPlaneSpeed = 60;
inline constexpr uint8_t kDragonPlaneBlood = 100;
inline constexpr uint8_t kDragonPlayerType = 0;
inline constexpr uint16_t kDragonPlaneSpawnX = 300;
inline constexpr uint16_t kDragonPlaneSpawnY = 420;
inline constexpr uint32_t kDragonTravelMinSeconds = 2;
// PM_NodeSmallBossPoint::onGoClick @0x1c18e28 only sends cs_carlos_relic_mov while
// endTime - serverTime < 0x961 (2401s); PM_LayerDragonTimeCount treats the 2400s
// before endTime as the active war window and shows the pre-war countdown before
// it. The server therefore keeps a rolling active window ending kDragonWarWindow
// seconds ahead instead of pinning endTime to midnight (which would lock movement
// until the last 40 minutes of the day).
inline constexpr uint32_t kDragonWarWindowSeconds = 2400;
// Talk ring limits, matching the Karos chat (PM_LayerDragonChat uses the same
// PM_Carlos_Talk rows and the client's edit box caps input at 150 bytes).
inline constexpr size_t kDragonChatMaxLines = 50;
inline constexpr size_t kDragonChatMaxBytes = 200;
// 龙穴战场里的飞机位置. Session state like KarosPlaneState: none of the wire
// frames carries a persisted "where am I", so the map starts from the spawn point
// after a restart. `target` is the island targID flown to / stood on (0 = idle)
// and `arrive_at` is the unix second the hop lands (0 = not flying).
struct DragonPlaneState {
  uint16_t x = kDragonPlaneSpawnX;
  uint16_t y = kDragonPlaneSpawnY;
  uint8_t target = 0;
  uint32_t start_sec = 0;
  uint32_t arrive_at = 0;
};
inline constexpr uint16_t kCmdGerBookAbility = 0x5AB2;
inline constexpr uint16_t kScGerBookAbility = 0x5AB4;
// 闪光能力 value of one level, in hundredths of a percent: the client prints
// `createWithFormat("%s%.1f%%", value * 0.01, des)` for a percent-typed entry
// (setInfo @0x169fe50), so 100 renders "1.0%". Nothing in the client or in
// xml/ger_handbook_flash carries this number, so it is this server's own rate.
inline constexpr uint16_t kGerBookFlashPercentPerLevel = 100;
// sc_gerBook_rank / sc_gerBook_timeLimitRank rows per page. The client's
// CCTableView scrolls whatever it is handed and `onButtonClick2 @0x16a4cd0` just
// asks for page+1, so the size is the server's choice; 10 fills the CCB table
// without scrolling.
inline constexpr uint8_t kGerBookRankPageSize = 10;
// The `u32` early in every row is the zone the player is on: setInfo1 @0x1b3b268
// and setinfo2 @0x1b3b460 render it with "[%d区]". One process serves one zone,
// so every row says 1.
inline constexpr uint32_t kGerBookRankZone = 1;
// Window and description of the 限时图册 (cs_gerBook_timeLimitInfo 0x5AB6). The
// client only shows its two extra sub-tabs while
// `PM_GerHandBookManager::isOpenLimitRank()` finds start < now < end, so this
// server runs one always-open weekly season: Monday 00:00 to Sunday 23:59:59 of
// the host's local week. `des` is rendered next to the date range.
inline constexpr uint32_t kGerBookLimitSeasonSeconds = 7 * 86400;
inline constexpr char kGerBookLimitRankDes[] =
    "限时图册：每周一 00:00 重置，按已收集图册排名";
// Tabs 2-7 send their own number; the two 限时 tabs send 'G' (0x47) and 'H' (0x48).
// `PM_LayerGerHandBookMain::onButtonClick1..8 @0x16a3f00..0x16a4160` pass
// 2,3,4,5,6,7,0x47,0x48 and `initConfig @0x13cdf94` files xml/ger_handbook rows by
// `label_id`, so the mapping is type -> label: 2..7 -> itself, 0x47 -> 1,
// 0x48 -> 8 (labels 1 and 8 have their own arrays at manager+0x108/+0x110).
inline constexpr uint8_t kGerBookTypePink = 0x47;  // label 1
inline constexpr uint8_t kGerBookTypeDark = 0x48;  // label 8
inline constexpr uint8_t kGerBookTabs = 8;
inline constexpr unsigned kGerBookTabTypes[kGerBookTabs] = {2, 3, 4, 5, 6, 7, kGerBookTypePink,
                                                            kGerBookTypeDark};
// `source_id` of an xml/ger_handbook_source row, shown as 来自【...】 in the detail
// panel. 30 is its first row (来自【创建角色】) and is the only one that can be told
// for a spirit this server never timestamped - 宝典 stores no obtain time, so
// GerInfo.obtain_time goes out as 0 (see M20_GERBOOK.md §4).
inline constexpr uint16_t kGerBookSourceCreated = 30;
// `status` of 0x5AAB (sc_gerBook_commitTask @0x13d0f00): 0 = paid, then the task
// id and the p_reward_info2 popup; 1 and 2 only pop a message.
inline constexpr uint8_t kGerBookClaimOk = 0;
inline constexpr uint8_t kGerBookClaimNotComplete = 1;
inline constexpr uint8_t kGerBookClaimUnknown = 2;
// xml/ger_handbook_task carries no reward column, so these are this server's
// numbers (M20_GERBOOK.md §2.3): a task pays 10 钻石 and 5000 金币 per collect
// unit, e.g. 1101 (18 forms) -> 180 钻石 + 90000 金币.
inline constexpr uint32_t kGerBookGoldPerUnit = 5000;
inline constexpr uint32_t kGerBookDiamondPerUnit = 10;
// `xml/task` condition 300 = 等级达到 (value = the level). Every other condition
// type needs a counter the server does not track yet (see M16_TASK.md §4), so
// those tasks stay at 0 progress instead of silently paying out.
inline constexpr uint16_t kTaskConditionLevel = 300;
// 104 = 通关整章: target is the chapter id (1001-1100) and value is 1. The 100
// rows are the 战无不胜N series ("通关第N章"), and "cleared" is what
// World's ChapterCompleted already answers for the star boxes.
inline constexpr uint16_t kTaskConditionChapter = 104;
// 2222 = 活跃度达到 (value = the amount). 活跃度 is not a role field: it is the bag
// stack of `xml/item/item` 20038 (Type 19, Name 活跃度), which the daily tasks pay
// (xml/task 40019-40080, `<reward typeid="20038" rewardType="6"/>`) and the 任务
// page reads back from the client's own bag (PM_LayerTaskMain::onResetWnd
// @0x1820798 calls ItemManager::getItemEntityCount(20038) for the 活跃值 bar and
// the progress animation), so counting the stack is exactly the number the panel
// shows. The 20 rows carrying it are the 5 boxes of every level band:
// xml/task 70001-70020, name 宝箱1-5, display 0 (never listed as a task row).
inline constexpr uint16_t kTaskConditionActivity = 2222;
inline constexpr uint32_t kActivityItemId = 20038;
// 2011 = 在竞技场中挑战1位对手. The counter is the same arena day row the panel's
// 「剩余次数」 already uses (ArenaDaily), so this daily family needs no new state.
// It is also the only *reachable* 活跃度 source today: 2011 is the sole daily
// condition whose counter the server tracks (the other 18 families are
// 家园/招财/膜拜/充值/好友体力/... and stay stubs), and the four rows that carry
// it (40021/40035/40049/40067) pay 20 活跃度 each.
inline constexpr uint16_t kTaskConditionArenaFight = 2011;
// 131 = 购买 N 次体力 (the row's description says 购买1次体力) and 145 = 消耗 N 钻
// (消耗1000钻). Neither is a role field: 体力购买次数 is cumulative since the
// first purchase and the diamond spend of a day has no owner, so both come from
// the per-day counters below (schema v24). The other daily families are left as
// stubs because their features do not exist here at all (好友体力 / 充值 /
// 家园种植 / 招财 / 膜拜 / 活动中心领体力 / 龙穴·双子·排位赛 / 符文争夺战 /
// 世界首领时段), see M16_TASK.md §4.
inline constexpr uint16_t kTaskConditionBuyEnergy = 131;
inline constexpr uint16_t kTaskConditionSpendDiamond = 145;
// 2012 = 招财 N 次 (xml/task 20068-20076 and the four daily rows 40022/40036/
// 40050/40068). 130 = 在活动中心领取 N 次体力 (40025/40039/40057/40077): the
// four daily meal slots sit on role_daily keys 14..16, so a claimed slot bumps
// both the bitmask and the day's claim count.
inline constexpr uint16_t kTaskConditionCoinBuy = 2012;
inline constexpr uint16_t kTaskConditionActivityEnergy = 130;
// 3004 = 12:30-13:30 挑战一次世界首领 and 3003 = 20:00-21:00 挑战一次世界首领. These
// are the only two 世界首领 daily families (xml/task 40019/40033/40047/40065 and
// 40020/40034/40048/40066; 活跃度 20/20/15/10 + 500000 金币 each). Unlike the arena
// family there is no pre-existing counter, so each fight writes one of the two
// role_daily keys below when the local clock is inside that window. The window is
// judged at fight time, not at display time: the row asks whether a challenge was
// made then, while the boss panel itself is open around the clock here.
inline constexpr uint16_t kTaskConditionNanmNoon = 3004;
inline constexpr uint16_t kTaskConditionNanmNight = 3003;
// 膜拜钻石兽 (404): 125 = 每日膜拜一次精灵王 (daily 40023/40037/40051/40069);
// 800 = 膜拜赠礼 (immediate); 801/802 = 收集 target 星 0 阶精灵/装备 value 个;
// 803 = 挑战钻石兽一次 (the fight marks progress, claim consumes the task).
inline constexpr uint16_t kTaskConditionWorship = 125;
inline constexpr uint16_t kTaskConditionWorGift = 800;
inline constexpr uint16_t kTaskConditionWorCollectGer = 801;
inline constexpr uint16_t kTaskConditionWorCollectEquip = 802;
inline constexpr uint16_t kTaskConditionWorFight = 803;
// 3009 = 向 N 位好友赠送体力 (xml/task 40024/40038/40056/40076, targets 5/10/15/
// 20). The friend-energy handlers already keep today's count in role_daily key 6,
// so the daily row reads that same counter.
inline constexpr uint16_t kTaskConditionFriendSend = 3009;
// 600 = 在家园进行 1 次种植 (xml/task 40031/40045/40063). Only a successful
// cs_homestead_seeding bumps key 27; refused seeds (unknown/busy plot, missing
// seed) leave the daily row untouched.
inline constexpr uint16_t kTaskConditionHomePlant = 600;
// `role_daily.key` values (schema v24). 购买体力 counts refills, 消耗钻石 counts the
// diamonds themselves, so a 3-refill purchase moves both by 3 and by its price.
// 3/4 count world-boss challenges made inside the 12:30-13:30 / 20:00-21:00 window.
inline constexpr uint32_t kDailyBuyEnergy = 1;
inline constexpr uint32_t kDailySpendDiamond = 2;
inline constexpr uint32_t kDailyNanmNoon = 3;
inline constexpr uint32_t kDailyNanmNight = 4;
// 家园加能量 (M22 slice 2): `energyTimes` in the homestead information block is
// `kHomeEnergyPerDay - this counter`.
inline constexpr uint32_t kDailyHomeEnergy = 5;
// 好友送体力：今天送出几个好友 / 今天领了几次（0x2db6 尾巴那两个 u8 就来自这里）。
inline constexpr uint32_t kDailyFriendSend = 6;
inline constexpr uint32_t kDailyFriendClaim = 7;
// 扭蛋 daily free pulls: layer 0 (精灵), 1 (精灵装备), 2 (训练师装备) each track
// the item-mode free counter and the diamond-mode free counter in the eight
// bytes of sc_box_free_info (gerTime1/2, itemTime1/2, trainerTime1/2). The
// maxima are fixed constants (itemfreeTimeMax = 5, buyfreeTimeMax = 1).
inline constexpr uint32_t kDailyBoxFreeSpiritItem = 8;
inline constexpr uint32_t kDailyBoxFreeSpiritDiamond = 9;
inline constexpr uint32_t kDailyBoxFreeEquipItem = 10;
inline constexpr uint32_t kDailyBoxFreeEquipDiamond = 11;
inline constexpr uint32_t kDailyBoxFreeTrainerItem = 12;
inline constexpr uint32_t kDailyBoxFreeTrainerDiamond = 13;
// 招财 daily counter (2012) and the four 活动中心 energy slots: key 16 is a
// bitmask (bit i = slot i claimed), key 15 counts claims for condition 130.
inline constexpr uint32_t kDailyCoinBuy = 14;
inline constexpr uint32_t kDailyEnergyGetCount = 15;
inline constexpr uint32_t kDailyEnergyClaimedMask = 16;
// Legacy 扭蛋 offer counters (M27 legacy 4 commands): key = 17 + layer*3 + slot
// with slot 0 = item (mode 0/3/4), 1 = diamond single (mode 1), 2 = diamond ten
// (mode 2). view/refresh/get/free_get share the counter so the rows returned by
// view/refresh are exactly what get/free_get pays.
inline constexpr uint32_t kDailyBoxOfferBase = 17;
// 膜拜钻石兽 personal daily count (404): key 26 counts today's successful
// worships for condition 125 and the personal limit; the legacy box offer keys
// end at 25 (17 + 3*3 - 1).
inline constexpr uint32_t kDailyWorship = 26;
// Home planting counter for condition 600 (xml/task daily rows): one bump per
// successful cs_homestead_seeding, stored next to the other role_daily keys.
inline constexpr uint32_t kDailyHomePlant = 27;
// HomeBoss attack counter for condition 601 (xml/task 40032/40046/40064):
// one bump per status-1 cs_homeboss_attack.
inline constexpr uint16_t kTaskConditionHomeBossAttack = 601;
inline constexpr uint32_t kDailyHomeBossAttack = 28;
// 900 = 成功参与卡洛斯 1 次 (xml/task 40052/40070) and 902 = 成功参与巨龙遗迹 1 次
// (40054/40072). Both module sign-up commands answer 报名成功 on success
// (cs_carlos_sign 0x39d1 status 0, cs_carlos_relic_sign 0x3a0d status 1), so each
// successful sign-up bumps its own role_daily key. 901/903/950 stay at 0 until
// the Galactica / Twins / DoubleBattle command families exist.
inline constexpr uint16_t kTaskConditionKarosJoin = 900;
inline constexpr uint16_t kTaskConditionDragonRelicJoin = 902;
inline constexpr uint32_t kDailyKarosJoin = 29;
inline constexpr uint32_t kDailyDragonRelicJoin = 30;
inline constexpr uint8_t kBoxFreeItemMax = 5;
inline constexpr uint8_t kBoxFreeDiamondMax = 1;
// `xml/shop/box` ids used by the gacha cards (24003 is remapped to 24100 by
// TK_ShopManager::cs_box_shop before the wire, but both are accepted here).
inline constexpr uint32_t kBoxSpiritId = 24001;
inline constexpr uint32_t kBoxSpiritEquipId = 24002;
inline constexpr uint32_t kBoxTrainerEquipId = 24100;
// Currency items reported by cs_box_get_spirit_equip_count (`0x4e21`/`0x4e22`/
// `0x4e47` in TK_ShopManager::onResetWnd): 精灵球 / 装备神石 / 能量陀螺.
inline constexpr uint32_t kBoxSpiritItemId = 20001;
inline constexpr uint32_t kBoxSpiritEquipItemId = 20002;
inline constexpr uint32_t kBoxTrainerEquipItemId = 20039;
// 礼盒 (xml/item Type 24) opened by cs_box_item / cs_box_item_multi. Rewards
// are the server's deterministic model (M27_GACHA.md slice 2): 21510 pays
// 金币*1000, equipment boxes 11..17 / trainer 70..76 / Z纯晶 134..137 /
// 钥石 158..161 draw matching-star items, spirit eggs 21..26 draw matching-star
// non-light spirits, and every other Type 24 row pays 100*star 金币.
inline constexpr uint16_t kBoxItemType = 24;
inline constexpr uint32_t kBoxCoin1000Id = 21510;
inline constexpr uint32_t kBoxCoin1000Amount = 1000;
inline constexpr uint32_t kBoxItemOpenMax = 100;
inline constexpr uint8_t kBoxItemOk = 1;
inline constexpr uint8_t kBoxItemRefused = 2;
// `xml/task` type 2 = 每日任务. Their claims carry the local day they were paid
// on (schema v23) and read as unclaimed once that day is over; every other type
// is a one-off. Nothing else resets, because the other daily conditions are
// still stubs.
inline constexpr uint8_t kTaskTypeDaily = 2;
// `xml/task` type 6 = 膜拜钻石兽 tasks (61001..64001). Only the one active row is
// listed in sc_task_get_info; claims reset daily through role.task_claims' day.
inline constexpr uint8_t kTaskTypeWor = 6;
// `xml/task` type 3 = 成就 (205 rows, PM_TaskSystemInterface+0x68 and
// PM_LayerAchievementWnd). These reuse cs_task_get_info/cs_task_operate; the
// client paints them in the 个人成就 tab and in the PM_LayerAchievementCommon
// popups selected by `display` (1/3/4/5/6), and PM_TaskSystemInterface::
// updateTask plays the 成就完成 popup for any pushed row with status 3.
inline constexpr uint8_t kTaskTypeAchievement = 3;
// Achievement-only xml/task condition types (M34_ACHIEVEMENT.md §3.1). The
// numeric ids are PM_TaskCondition::getType values straight out of the XML:
//   409  = 完美精炼 N 星装备 1 件 (equipment refine not modelled -> stays 0)
//   2001 = 战斗力达到 N (FightPowerOf, the same first-spirit power sc_role_info
//          and the arena ladder advertise)
//   2002 = 竞技场名次达到 N (role.pvp_best_rank; the ladder starts at 2000)
//   2005 = 同时出战 N 只精灵 (this server fields one spirit -> progress 1)
//   2201 = 同时上阵 N 个小伙伴 (partners not modelled -> 0)
//   2202 = 晚间的世界首领伤害前 N (today's 20:00-21:00 counter +
//          NanmRankOfRole <= N)
//   2203 = 午间的世界首领伤害前 N (today's 12:30-13:30 counter + same rank)
//   2207/2208/2225 = 精灵 1/2/3 转 (per-spirit transmigration not modelled -> 0)
//   2224 = VIP 等级达到 N (no recharge/VIP model -> 0)
inline constexpr uint16_t kTaskConditionPerfectRefine = 409;
inline constexpr uint16_t kTaskConditionFightPower = 2001;
inline constexpr uint16_t kTaskConditionArenaRank = 2002;
inline constexpr uint16_t kTaskConditionFieldedGers = 2005;
inline constexpr uint16_t kTaskConditionPartnerCount = 2201;
inline constexpr uint16_t kTaskConditionNanmNightRank = 2202;
inline constexpr uint16_t kTaskConditionNanmNoonRank = 2203;
inline constexpr uint16_t kTaskConditionGerTurn1 = 2207;
inline constexpr uint16_t kTaskConditionGerTurn2 = 2208;
inline constexpr uint16_t kTaskConditionVipLevel = 2224;
inline constexpr uint16_t kTaskConditionGerTurn3 = 2225;
// One derived/claim status row of an xml/task task: shape of EvaluateTask.
struct TaskState {
  uint8_t status = kTaskInProgress;
  uint32_t value = 0;
};
// The 20 活跃度 boxes of `xml/task_box` (5 per level band). The client resolves
// band -> id itself (PM_LayerTaskMain::updateTaskBoxStatus @0x182016c reads
// TK_RoleData's level: <=24 -> 70001-70005, 25-44 -> +5, 45-59 -> +10, 60+ ->
// +15) and paints close/open/empty from the *task status* of that row (status 3
// = open, 1/2 = close, anything else = empty). A tap opens the reward preview
// popup (PM_LayerTaskMain::onMenu1Click..onMenu5Click ->
// TK_LayerRewardMore::createTaskBox with the row id in its +0x260) and the
// popup's 领取 is what sends cs_task_operate (TK_LayerRewardMore::onCommitClicked
// @0x1d34158 -> PM_TaskSystemInterface::cs_task_operate(2, +0x260)), i.e. boxes
// claim through the same command as an ordinary task and need no new packet.
inline constexpr uint32_t kTaskBoxFirstId = 70001;
inline constexpr uint32_t kTaskBoxLastId = 70020;
// The client's op byte of cs_task_operate. PM_NodeTaskItem::onStatusClicked and
// the two panels' own status buttons all send 2 (the tail call at 0x1b2c098 into
// PM_LayerUnionTaskMain::onStatusClicked); TK_LayerRewardMore::onCommitClicked
// sends 101 after the reward popup. Slice 1 treats every op as "claim" and only
// logs the byte, because the only claim path this client exercises is 2.
inline constexpr uint8_t kTaskOpClaim = 2;

// 竞技场 (function type 724 「赛场」, M13_ARENA.md). cs_pvp_get_list (0x2A31,
// empty body; TK_DataPVPManager::cs_pvp_get_list @0x1c760bc) is answered by
// 0x2A32 (TK_DataPVPManager::sc_pvp_get_list @0x1c764dc) with:
//   u16 当前排名  -> TK_DataPVPManager+0x18 (setRoleRank)
//   u16 count
//   count x { u32 roleID, u8 isMale, u16 level, u8 title, string name,
//             u128 fightPower (high 64 first), u16 rank, u32 head, u8 vip }
//   u16 历史最高  -> TK_DataPVPManager+0x1a (setBestRank)
// The field order comes from the read sequence; each destination is a
// TK_DataPVPRank setter (+0x18 roleID, +0x1c isMale, +0x1e level, +0x20 title,
// +0x28 fightPower, +0x38 rank, +0x3c head, +0x40 vip). best_rank is read even
// when count is 0. PM_ChampionshipFunctionDialog::OnClickScramble @0x12036e4
// sends the request when the panel opens.
// TK_DataPVPManager::canFight @0x1d76488 decides whether a row's 挑战 button is
// live, and the exact rule matters for which rows are worth sending:
//   own > 15  -> target > 10 (any rank below the top ten is fair game, including
//                one that ties with ours)
//   own 7..15 -> (u16)(own - target - 1) < 5, i.e. target sits 1..5 places above
//   own <= 6  -> target < 7 && target != own
// With the default rank (2000 > 15) every real rival is clickable, so the panel no
// longer needs fabricated neighbours to be playable.
inline constexpr uint16_t kCmdPvpGetList = 0x2A31;
// sc_pvp_get_list: the only frame in this family that carries 当前排名, which is why
// a role whose place was taken gets this body rather than a one-field update.
inline constexpr uint16_t kScPvpGetList = 0x2A32;
// cs_pvp_get_list answers with the fabricated ladder rows under synthetic ids so a
// 0x2A34 for one of them can never be confused with a real role. Role ids come
// from an AUTOINCREMENT column, so anything at or above this base is a ladder row.
inline constexpr uint32_t kArenaSyntheticIdBase = 900001;

// 转生 (rebirth). cs_role_can_transmigration (0x27b7) has an empty body and
// sc_role_can_transmigration @0x1f3b130 reads SEVEN u32 into TK_RoleData:
//   +0x1a8 getCanRoleRank      canRank: 1 = the 转生 button is live
//   +0x1ac getBattleNormal     normal-page dungeons cleared
//   +0x1b0 getBattleHard       hard-page dungeons cleared
//   +0x1b4 getRoleRankNeedLevel threshold for the current rank band
//   +0x1b8 getRoleRankNeedGer  mega spirits required
//   +0x1bc getRoleRankNeedNormal normal dungeons required
//   +0x1c0 getRoleRankNeedHard   hard dungeons required
// PM_LayerMainTrainerRank::onResetWnd @0x17d8c00 renders them as
// "(battleNormal/needNormal)", "(level%300/needLevel)" and "(megaGerNum/needGer)"
// with a tick or a cross each, and copies canRank into its own +0x208, which is
// what PM_LayerMainTrainerRank::onRankClicked @0x17d84ac checks before sending
// the request. The panel is only asked for when getRoleRank() == 0
// (PM_LayerFormationMain::init @0x1636a10), so a role that looks transmigrated
// never sees the conditions at all.
inline constexpr uint16_t kCmdRoleCanTransmigration = 0x27B7;
// cs_role_do_transmigration (0x27b5, empty body) -> sc_role_do_transmigration
// @0x1f3af80: one u32, 1 = success. The client then sets its own
// getRoleRank (+0x1a4) to 1, getCanRoleRank to 2, shows a message and -- because
// getRoleRank() == 1 -- re-requests cs_battle_progress, i.e. it expects the world
// to have changed (the 转生 chapter list). The official requirement table is not
// in any decoded file, so the model is ours and documented in M19_TRANSMIGRATION.md.
inline constexpr uint16_t kCmdRoleDoTransmigration = 0x27B5;
inline constexpr uint8_t kTransmigrationOk = 1;
inline constexpr uint8_t kTransmigrationRefused = 2;
// The three conditions the panel shows. needGer stays 0 because mega spirits are
// not modelled yet: the client compares 0 < megaGerNum, so a 0 requirement always
// draws its tick without the server having to know the count.
inline constexpr uint32_t kRoleRankNeedLevel = kRoleBaseMaxLevel;  // reach the 300 cap
inline constexpr uint32_t kRoleRankNeedGer = 0;
inline constexpr uint32_t kRoleRankNeedNormal = 1;  // one normal dungeon cleared
// 道馆 chapters from here on belong to the second story block: their table
// `lockdesc` says 通关转生后普通副本第N章解锁, and this server has one chapter set,
// so the stand-in for "the post-转生 story" is role_rank > 0 (M19.md §3).
inline constexpr uint32_t kDojangFirstTransmigrationChapter = 11;
// The panel's 「剩余次数: %d/15」 line reads TK_RoleData::getPVPTimes (+0xf0),
// and 15 is hard-coded by PM_ChampionshipFunctionDialog::init @0x1205af4.
// The snapshot carries it as field 20 (setPVPTimes); the 当前排名 number the panel
// shows is the 0x2A32 head, NOT a snapshot field (field 55 is setRoleRank =
// 转生 rank, +0x1a4 -- see kCmdRoleDoTransmigration). sc_role_update_pvptimes
// (0x2784) rewrites {u16 times, u32 next refill time} at runtime (13.2).
inline constexpr uint16_t kArenaDailyTimes = 15;
// Everyone starts in the > 6 bracket, which is also the branch where the
// client appends the player's own TK_DataPVPRank to the list (0x1c7699c).
inline constexpr uint16_t kArenaDefaultRank = 2000;
// How many fabricated opponents cs_pvp_get_list answers with (single-player
// server: no other real roles exist). Their ranks are rank-1 .. rank-N so the
// client's canFight window accepts every one of them.
inline constexpr uint16_t kArenaOpponentCount = 5;

// cs_pvp_fight (0x2A34): TK_DataPVPManager::cs_pvp_fight @0x1c7617c writes
// {u32 targetRoleID, u16 targetRank} and waits for 0x2A35.
//
// `targetRank` is the rank the row displayed (TK_NodePVPInfo::onFightClicked
// @0x1dee674 passes TK_DataPVPRank+0x18 and +0x38), so a mismatch means the
// ladder moved before the click. Reply 0x2A35
// (TK_DataPVPManager::sc_pvp_fight @0x1c76278) reads:
//   u8 status
//   status 1 only:
//     u16 flag (0 aborts without a scene; 1 = the fight packet follows)
//     structDatas (u16 count + fighters, i.e. WriteStructDatas)
//     u16 new rank (stored in TK_DataPVPManager+0x18 and shown on the result
//                  page, together with the target's name/level, only on a win)
//     u32 竞技场奖章, u32 徽章 (TK_SceneGame::setReward; the result page draws
//                             them with the currency-11 and currency-3 icons)
//     u32 reward gold     (TK_DataPVPManager+0x1c getRewardGold)
// Status meanings come from the strings the branches print:
//   2 = 发起决斗失败，对方训练师的排位已经变化，请重新选择。
//   3 = silent (returns 1, no scene)
//   4 = generic "sc_pvp_fight fail. errcode:%d" log
//   5 = 发起决斗失败，不能决斗自己
//   6 = 发起决斗失败，点的太快了，上一次战斗还在计算中
// The panel's 剩余次数 label is TK_RoleData::getPVPTimes (+0xf0), refreshed by
// sc_role_update_pvptimes (0x2784) = {u16 times, u32 next refill time}.
inline constexpr uint16_t kCmdPvpFight = 0x2A34;
// PVP 前八战报 / 回放 (M13 13.7). Both TK_PvpTable and PM_Championship send the
// same pair: cs_pvp_get_first_eight_replays (0x2A36, empty) -> 0x2A37 read by
// TK_LyaerReportTop8::setData/installSingleData as u16 count + count x
// {string winner, string loser, u16 winnerRank, u16 unused, u64 reportUid,
// u32 timestamp}; cs_pvp_eight_replay (0x2A39, u64 uid) -> 0x2A3A read by
// TK_PvpTable/PM_ChampionshipFunctionDialog::sc_pvp_eight_replay as u8 status
// (2 = showMessage; otherwise the rest is sc_fight_request/structDatas, no
// flag/rank/reward fields). TK_NodeReportBox::setReportInfo formats the email
// text with tid 301 ("winner defeated loser; winner rank rose to: %d") using
// the two names and winnerRank, and stores reportUid/timestamp separately.
// The shipped client never reads the second u16; the server sends 0 there.
inline constexpr uint16_t kCmdPvpGetFirstEightReplays = 0x2A36;
inline constexpr uint16_t kCmdPvpEightReplay = 0x2A39;
inline constexpr uint8_t kPvpEightReplayOk = 1;
inline constexpr uint8_t kPvpEightReplayFailed = 2;
inline constexpr uint16_t kScRoleUpdatePvpTimes = 0x2784;
inline constexpr uint8_t kPvpFightOk = 1;
inline constexpr uint8_t kPvpFightRankChanged = 2;
inline constexpr uint8_t kPvpFightSilent = 3;  // no UI at all
inline constexpr uint8_t kPvpFightFailed = 4;

// 免费挑战 (M13 13.6): TK_DataPVPManager::cs_pvp_free_fight @0x1d76ce0 writes
// {u32 targetRoleID, u32 zoneOrZero}; the std::string in its C++ signature is
// kept client-side for the scene's opponent name and is not on the wire.
// sc_pvp_free_fight @0x1d76e08 reads only u8 status and, when status == 1,
// runs TK_NetStructFight::sc_fight_request immediately (no flag, rank, reward
// or trailing fields) with the fight type set to 0xf. A free fight is a friendly
// replay: it never spends arena attempts, changes rank or pays currencies.
inline constexpr uint16_t kCmdPvpFreeFight = 0x2A3B;
// cs_pvp_get_free_fight_level @0x1d76ed4 is empty; sc_pvp_get_free_fight_level
// reads one u32 into TK_DataPVPManager+0x30 (getFreeFightNeedLv). The chat
// board hides the PK button while role level < this value; xml/functions has
// `<restrict type="503" name="聊天" level="45"/>`, so the official threshold
// is 45.
inline constexpr uint16_t kCmdPvpGetFreeFightLevel = 0x2A3D;
inline constexpr uint32_t kFreeFightNeedLevel = 45;
// The arena tables carry no reward columns, so a win pays 100 徽章 and 20 竞技场
// 奖章 per opponent level. 竞技场奖章 is currency type 11 (TK_RoleData+0xa0,
// setPvpPoint) and 徽章 is type 3 (+0x80, setReputation); the result page labels
// the reply's two u32 with exactly those two icons.
inline constexpr uint32_t kArenaBadgePerLevel = 100;
inline constexpr uint32_t kArenaMedalPerLevel = 20;

// 符石争夺 (function type 205, 0xCD). cs_stone_info (0x2A95, empty) is shared
// by PM_StoneWarData and PM_StoneWarInterface; 0x2A96 is read by
// PM_StoneWarData::sc_stone_info as:
//   u8 isopen, u32 protectEndTime, u16 restAttackTimes, u16 maxAttackTimes,
//   u32 nextRestTime, u16 restProtectTimes,
//   u16 count + count x StoneChips {u32 targetID, u16 first..fourth},
//   u16 tenFightUnlockLv.
// No StoneWar state is persisted yet, so the honest initial frame is all zero.
inline constexpr uint16_t kCmdStoneInfo = 0x2A95;
inline constexpr uint16_t kScStoneInfo = 0x2A96;

// 道馆 (function type 813, xml/dojangchapter). cs_battle_dojang_info (0x27F5,
// empty body; PM_DojangManager::cs_battle_dojang_info @0x1261438) is answered by
// 0x27F6 (sc_battle_dojang_info @0x1262bc8) with exactly four fields:
//   u32 剩余扫荡次数  -> PM_DojangManager+0x1c (the panel's 「剩余扫荡次数:%d」
//                        line is sprintf'ed from it at 0x1465b70)
//   u32 今日已买次数  -> +0x24
//   u16 n + n x {u8 chapterId, u8 state} -> std::map<int,int> at +0x78
//   u32 今日可买次数  -> +0x20
// There is no trailing openLayer field, despite the `+0x2c` read at 0x1262d54:
// that is the manager's own flag (setOpenLayer), and when it is non-zero the
// handler builds PM_LayerDojangMain itself instead of the entrance doing it.
// The 16-byte zero stub this replaced left the state map empty, so every card
// fell into PM_NodeDojangUnit::onResetWnd's default branch (no lock node, no
// buttons) and clicks were dropped.
inline constexpr uint16_t kCmdDojangInfo = 0x27F5;
// Chapter states, read by PM_NodeDojangUnit::onResetWnd @0x1992584 through
// PM_DojangManager::getChapterState (a missing key inserts 0, which behaves like
// "locked"):
//   1 = locked:      m_pNodeLocked (+0x1e0) visible, m_pTTFLockDesc (+0x220) set
//                    to the row's `lockdesc`, trainer art and 精灵卡 hidden
//   2 = not passed:  m_pNodeUnPassed (+0x1e8) + m_pNodeReward (+0x208) visible,
//                    which is where the 挑战/扫荡 controls live
//   3 = passed:      m_pNodePassed (+0x1f0) instead of m_pNodeUnPassed
// Only 2 and 3 make a card clickable: 0/1 leave every control hidden.
inline constexpr uint8_t kDojangStateLocked = 1;
inline constexpr uint8_t kDojangStateOpen = 2;
inline constexpr uint8_t kDojangStatePassed = 3;
// Daily sweep allowance (the card in 试炼窟 renders 「剩余次数: 0/3」 from its own
// CCB, and PM_LayerDojangMain's 剩余扫荡次数 label is the same counter). The
// counters live in dojang_daily (schema v14) and reset when LocalDay() changes;
// cs_battle_dojang_buy (0x27FB) raises the allowance through the same row. The
// buy price ladder is `xml/allbuy` row 1 (200/400/600 钻石), see kCmdDojangBuy.
inline constexpr uint32_t kDojangSweepPerDay = 3;
inline constexpr uint32_t kDojangBuyPerDay = 3;
// cs_battle_dojang_fight (0x27F7) is a **one byte** body, not the `int`
// protocol.yaml claims: PM_DojangManager::cs_battle_dojang_fight @0x1261508
// writes the command and then WriteUINT8(chapterId). cs_battle_dojang_harvest
// (0x27F9) is the same u8; cs_battle_dojang_buy (0x27FB) is the only u32. The
// device log agrees: `cmd=0x27f7 in=1B`.
// Reply 0x27F8 (PM_DojangManager::sc_battle_dojang_fight @0x126289c):
//   u8 status    (only 1 continues; anything else returns without UI)
//   u8 chapterId (echo; also the key whose map value is replaced)
//   u8 state     (the chapter's new state -> 3 after a win, 2 after a loss)
//   u16 1 + PM_RewardInfo   (5 x u32 + item table + spirit table). The block is
//                           converted into the pushed scene's reward array
//                           (0x1262ac4), so this is the settlement loot.
//   u16 1 + structDatas     (sc_fight_request: u16 mode, u32 count, u8 win)
//   u16 0                   (the third flag gates PM_LayerDoubleBattle = 2v2)
// Sending 1 + 1 + 0 is the single-battle shape: the handler builds
// TK_SceneGame::create from the second block and pushes it.
inline constexpr uint16_t kCmdDojangFight = 0x27F7;
inline constexpr uint8_t kDojangFightOk = 1;
inline constexpr uint8_t kDojangFightRefused = 2;  // locked / already passed
// Sweeping a passed chapter: cs_battle_dojang_harvest (0x27F9) is the same one
// byte body (PM_DojangManager::cs_battle_dojang_harvest @0x12615e8 does
// WriteUINT8(chapterId)), and reply 0x27FA
// (PM_DojangManager::sc_battle_dojang_harvest @0x12616c8) reads:
//   u8 status    - anything but 1 returns without UI
//   if status == 1:
//     the handler decrements its own 剩余扫荡次数 (+0x1c) by one,
//     u16          - read into a stack slot and never loaded again (a leftover
//                    count from the shared reward frame; the client ignores it),
//     p_reward     - one TK_RewardData block (TK_RewardData::init @0x1e2c97c:
//                    five u32, u16 item rows{u16 id,u16 level,u8 rank,u16
//                    count}, u16 spirit rows{u16 type,u16 level,u16 star}),
//                    which the handler turns into TK_LayerRewardMore.
// The server decrements its own copy first, so the panel's counter and the
// stored one cannot drift.
inline constexpr uint16_t kCmdDojangHarvest = 0x27F9;
inline constexpr uint8_t kDojangHarvestOk = 1;
inline constexpr uint8_t kDojangHarvestRefused = 2;  // not passed / no sweep left
// Buying sweep attempts: cs_battle_dojang_buy (0x27FB) is the only dojang
// request with a u32 body (PM_DojangManager::cs_battle_dojang_buy @0x12617e8
// writes a UINT32), and it is the **number of purchases**, not a price:
// PM_LayerDojangMain::onConfirmBuy @0x14658b8 forwards the argument of
// PM_LayerBuyChance's callback unchanged. The dialog itself
// (PM_LayerDojangMain::onBuyChance @0x1465bdc) opens PM_LayerBuyChance with
// id 1 of `xml/allbuy`: costType 20008 = 钻石, costArray 200/400/600, indexed by
// how many were already bought today (PM_BuyChanceManager::getCost @0x11f0fac).
// Reply 0x27FC (PM_DojangManager::sc_battle_dojang_buy @0x12618b4):
//   u8 status
//   status 1 -> u32 剩余扫荡次数 (+0x1c), u32 今日已买 (+0x24), u32 今日可买
//               (+0x20), then the success text 21000073.
//   status 2 -> text 10000127 (钻石不足); anything else is silent.
inline constexpr uint16_t kCmdDojangBuy = 0x27FB;
inline constexpr uint8_t kDojangBuyOk = 1;
inline constexpr uint8_t kDojangBuyNoDiamond = 2;  // client shows its 钻石不足 text
// Anything else makes sc_battle_dojang_buy return without UI. The client guards
// the dialog itself (PM_LayerBuyChance::onMultiBuyClick checks the price against
// the wallet and the per-day cap), so 0 only answers protocol misuse.
inline constexpr uint8_t kDojangBuyRefused = 0;
// PM_LayerDojangMain::onBuyChance always uses this `xml/allbuy` row.
inline constexpr uint32_t kDojangBuyChanceId = 1;
// The dojang tables carry no enemy stats, only the 馆长's picture (`gerImage`,
// which Catalog::FindGerByCardImage maps onto a `general` row: chapter 1's
// car_ger_17183 is 大翼黑龙 = 7200). The duel is therefore "your own spirit level
// against the 馆长's spirit, weakened": the game's hall rules describe hall
// bosses as weakened copies of a player's team (常磐 99% ... 红莲 70%,
// xml/function_rule functionType 859), and a 7-star spirit at full strength
// (attack 1156 / hp 10380) cannot be beaten by anyone who can reach the first
// dojo. Keeping 1/8 of attack and HP makes a same-level duel winnable.
inline constexpr uint32_t kDojangBossWeakening = 8;
// Used when a row's `gerImage` does not resolve. 妙蛙种子, the same stand-in the
// world boss uses.
inline constexpr uint32_t kDojangBossFallbackTypeId = 5020;
// sc_shop_buy status bytes. The client's switch maps each of them to its own
// text id; the meanings come from xml/description/shopresult (`Type`):
//   1 成功, 2 元宝/钻石不足, 3 银两/金币不足, 4 声望不足, 5 积分不足,
//   6 其它货币不足, 7 vip等级不足, 8 购买次数超过上限, 9 奇遇商店, 10 位置错误.
// 0 and anything above 18 fall through to the generic 60000002 message.
inline constexpr uint8_t kShopBuyOk = 1;
inline constexpr uint8_t kShopBuyNoDiamond = 2;
inline constexpr uint8_t kShopBuyNoGold = 3;
inline constexpr uint8_t kShopBuyNoReputation = 4;
inline constexpr uint8_t kShopBuyNoPoints = 5;
inline constexpr uint8_t kShopBuyNoOtherCurrency = 6;
inline constexpr uint8_t kShopBuyNoVip = 7;
inline constexpr uint8_t kShopBuyLimit = 8;

// Shop currency ids, i.e. xml/shop/goods `MoneyType` == xml/description/currency
// `Type` == kmCurrency_Type of TK_RoleData::getCurrency @0x1e2f7c8. The role
// only models three of them so far; the rest are refused with
// kShopBuyNoOtherCurrency until they get a field of their own.
inline constexpr uint8_t kCurrencyDiamond = 1;  // 钻石, Role::diamond
inline constexpr uint8_t kCurrencyGold = 2;     // 金币, Role::gold
// 竞技场奖章 is kmCurrency_Type 11: xml/description/currency row 11 is
// `Icon = ico_jjc_0.png, Name = 竞技场奖章`, the icon the shop card draws, and
// TK_RoleData::getCurrency @0x1e2f7c8 maps 11 onto +0xa0 (getPvpPoint). The only
// goods that use it are 竞技场商店's 30 rows: ShopId 20000 of xml/shop/shop, every
// row MoneyType 11 (price 30..5750, BuyNum -1..3).
//
// The panel opens it through PM_ChampionshipFunctionDialog::OnClickPvpShop
// @0x13037c0, which is nothing but `PM_LayerCommonShop::create(20000)`, and the
// card's 购买 button is PM_CommonShopUnit::onBuy @0x1500860 -- the same
// cs_shop_buy (0x29D0) the 金币/钻石 shops already send, so the arena shop needs
// no command of its own. The layer builds its list from the local tables
// (PM_LayerCommonShop::init @0x1501e9c stores 20000 into +0x1f0 and
// PM_ShopPageBase::onResetWnd looks it up with TK_ShopManager::getShopInfoByID)
// and asks the server for nothing until a purchase.
inline constexpr uint8_t kCurrencyPvpPoint = 11;  // 竞技场奖章, Role::pvp_point
inline constexpr uint8_t kCurrencyBadge = 3;         // 徽章, Role::badge
inline constexpr uint8_t kCurrencyUnionCoin = 6;     // 公会货币, Role::union_coin
inline constexpr uint8_t kCurrencyResolveCoin = 9;   // 奥义结晶, Role::resolve_coin
inline constexpr uint8_t kCurrencyHonor = 10;        // 荣誉, Role::honor
inline constexpr uint8_t kCurrencyFlyStone = 13;     // 飞行石, Role::fly_stone
inline constexpr uint8_t kCurrencyPracticeland = 14; // 修行积分, Role::practiceland_point

// Mail (M9 slice 3). cs_mail_unread_num (0x2C9C, empty body) is sent once by
// PM_LoadingManager::onEnterGame; reply 0x2C9D
// (TK_MailData::sc_mail_unread_num @0x1d80d2c) is u16 n + n u8 unread counters,
// one per mailbox table 1..5 (n > 5 is ignored past the fifth).
// cs_mail_info is sent when the mail panel opens and when a tab is clicked:
// TK_MailData::cs_mail_info @0x1d7fc28 writes {u8 table, u64 cursor} and reads
// 0x2C89. `cursor` is the id of the first mail the client already cached for that
// table (0 when it has none), i.e. an incremental-sync hint; the server ignores
// it and always answers with the whole box, which insert()'s remove-by-id makes
// harmless. The reply (TK_MailData::sc_mail_info @0x1d7fe5c) is
//   u8 status   (anything but 1 aborts the parse)
//   u8 table    (1..5, selects the TK_MailsOperator instance)
//   u8 flag     (1 = a mail list follows, anything else leaves the box alone)
//   u16 n + n mail records  (TK_MailsOperator::insert @0x1d8b48c)
//   u16 n + n u8 unread counters (same shape as 0x2C9D)
// One record, in this order (offsets are into the client's 184-byte sMailCell):
//   u64 id (+0x00), u8 kind (+0x08, 2 selects the 好友 mail title), u32 (+0x0c,
//   non-zero skips the title/content fallback), string title (+0x10), string
//   content (+0x18), u32 send_time (+0x20, rendered as the list row's time),
//   u16 tid (+0x24, xml/email_system), param list (+0x28, u16 count then the
//   ParamListParser entries), u16 has_reward, and, when has_reward is non-zero,
//   u16 n_items + n_items x {u16 itemId, u32 count} (map at +0x48) and
//   u16 n_gers + n_gers x {u16 gerTypeId, u32 count} (map at +0x78), then
//   u32 (+0xac) and u8 (+0xb0). insert() drops any earlier mail with the same
//   id and re-sorts by id.
// tid 0 leaves queryMailDataByMailTid empty, and PM_LayerMailDetail then shows
// the fixed title 系统信息 plus the record's own content string, which is how a
// server-authored mail gets arbitrary text without a template.
// cs_mail_draw_reward (0x2C8E, `u64 mailId`; TK_MailData::cs_mail_draw_reward
// @0x1d7ffc4) is answered by 0x2C8F (sc_mail_draw_reward @0x1d8019c) with one
// u8 status: 1 = success, 2 = text 2 of xml/description/mail_rewardget_result
// ("该邮件不存在、或者已被领过了"), 3 = the same lookup with id 3. Any status
// other than 3 makes the client drop the mail from its list.
inline constexpr uint16_t kCmdMailUnreadNum = 0x2C9C;
inline constexpr uint16_t kCmdMailInfo = 0x2C89;
inline constexpr uint16_t kCmdMailDrawReward = 0x2C8E;
inline constexpr uint8_t kMailDrawOk = 1;
inline constexpr uint8_t kMailDrawMissing = 2;  // already claimed / gone
// cs_mail_delete (0x2C90, {u64 mailId, u8 table}) is what the detail view's 删除
// button sends (TK_MailSubItem::OnClickDelete @0x1d8976c; the table byte comes
// from queryMailTabel). Reply 0x2C91 (sc_mail_delete @0x1d80570) is one u8
// status: 1 删除成功, 2 该邮件不存在, 3 该邮件不能删除 (xml/description/
// mail_delete_result). The client drops the mail from its list whatever the
// status is, so answering 3 would leave a row that reappears on the next
// cs_mail_info -- the server only ever sends 1 or 2.
inline constexpr uint16_t kCmdMailDelete = 0x2C90;
inline constexpr uint8_t kMailDeleteOk = 1;
inline constexpr uint8_t kMailDeleteMissing = 2;
// cs_mail_draw_all (0x2CB6, empty body) is the panel's 批量领取 button
// (TK_MailMainView::onOneKeyClick @0x1d86910, which registers 0x2CB7).
// The reply (the 0x2CB7 branch of TK_MailMainView::onServerMsgRecv @0x1d874a8)
// is u16 n followed by n p_reward blocks (TK_RewardData::create per block); a
// trailing u8 is only read when n == 0, where 2 shows the 没有邮件可领取了 tip.
// The branch calls removeALLMessage first, so the panel goes blank either way and
// only refetches cs_mail_info when it is reopened -- the red dot then still
// carries the pre-claim count until the whole panel is rebuilt.
inline constexpr uint16_t kCmdMailDrawAll = 0x2CB6;
inline constexpr uint8_t kMailDrawAllNothing = 2;
// Top-bar currency pushes. TK_RoleData::onServerMsgRecv @0x1e3bbd8 dispatches
// 0x277D to sc_role_update_coin @0x1e31e54 and 0x277F to sc_role_update_gold
// @0x1e31f7c. Neither has an entry in protocol.yaml: they are pure server pushes,
// which is how the bag/coin labels refresh without another cs_role_info.
// Widths and slot names come from TK_RoleData::getCurrency @0x1e2f7c8, whose jump
// table at 0x23fea60 maps kmCurrency_Type 1..9 onto the role struct:
//   1 钻石 +0x88 u32, 2 金币 +0x78 u64, 3 徽章 +0x80 u64, 4 积分 +0x90 u32,
//   6 公会货币 +0x94 u32, 9 奥义结晶 +0x98 u32; 5/7/8 fall through to 0.
// So 0x277D = {u64 金币, u64 徽章} and 0x277F = {u32 钻石}. Note the client's
// naming is the mirror of ours: its "gold" handler carries 钻石 and its "coin"
// handler carries 金币.
inline constexpr uint16_t kScRoleUpdateCoin = 0x277D;  // {u64 金币, u64 徽章}
inline constexpr uint16_t kScRoleUpdateGold = 0x277F;  // {u32 钻石}
// TK_RoleData::onServerMsgRecv @0x1e3bbd8 dispatches 0x277B to
// sc_role_update_level @0x1f3423c (u16 level -> +0x68) and 0x277C to
// sc_role_update_exp @0x1f31c98 (u64 exp -> +0x70). 转生 resets both on the
// server, so they are pre-pushed with the 0x27B6 reply to keep the cached
// trainer level on the role panel / main HUD in sync without a relog.
inline constexpr uint16_t kScRoleUpdateLevel = 0x277B;  // {u16 level}
inline constexpr uint16_t kScRoleUpdateExp = 0x277C;    // {u64 exp}
// TK_RoleData::onServerMsgRecv @0x1e3bbd8 dispatches 0x2782 to
// sc_role_update_energy @0x1e32140, which reads {u16 energy (-> +0xc4),
// u32 nextEnergyTime (-> +0xdc)}. nextEnergyTime is an absolute server
// timestamp (see NextEnergyTime in world.cpp), so the top bar renders a real
// countdown instead of keeping a stale number after a battle spends energy.
inline constexpr uint16_t kScRoleUpdateEnergy = 0x2782;  // {u16 体力, u32 下一点时间}
// TK_RoleData::onServerMsgRecv @0x1e3bbd8 dispatches 0x27C3 to
// sc_role_update_pvppoint @0x1f3265c, which reads one u32 into +0xa0
// (setPvpPoint) -- the same slot getCurrency(11) and the arena shop's 拥有 label
// read. Like 0x277D/0x277F it has no protocol.yaml entry: it is a pure push. The
// shop's 拥有 number is written by PM_LayerCommonShop::onResetWnd @0x150202c
// (sprintf of getPvpPoint into the node at +0x220), i.e. only when the panel is
// rebuilt, so a purchase needs this frame to carry the new balance.
inline constexpr uint16_t kScRoleUpdatePvpPoint = 0x27C3;  // {u32 竞技场奖章}
// The five shop-only wallets have their own onServerMsgRecv branches in
// TK_RoleData::onServerMsgRecv @0x1e3bbd8; each reads one u32 into the same
// field getCurrency returns.
inline constexpr uint16_t kScRoleUpdateUnionCoin = 0x2778;      // {u32 公会货币}
inline constexpr uint16_t kScRoleUpdateResolveCoin = 0x27D8;    // {u32 奥义结晶}
inline constexpr uint16_t kScRoleUpdateHonor = 0x27CB;          // {u32 荣誉}
inline constexpr uint16_t kScRoleUpdateFlyStone = 0x27B4;       // {u32 飞行石}
inline constexpr uint16_t kScRoleUpdatePracticeland = 0x27C0;   // {u32 修行积分}
// Do NOT bother pushing 0x27CB. TK_RoleData::sc_role_base_config @0x1e346f4
// would read (the dispatch chain above maps it to 0x27CA, not 0x27CB -- whoever
// sends 0x27CB reaches sc_role_update_honor instead, which is the other half of
// why the cap never landed) {u8 energyMax -> +0x100 (u16 store), u8 discoveryTimesMax -> +0x102}
// and +0x100 is the denominator of the header's 体力：%hd/%d label
// (TK_LayerRoleInfoHeader::updateBuffs @0x1d446e4), but the frame never reaches
// that handler: frida shows sc_role_update_energy (0x2782) firing while
// sc_role_base_config stays silent, even though TK_RoleData::C2 @0x1e37a4c does
// registerResponseObject(0x27CB). Countersign: PM_LayerHonorShop::C2 @0x16279b8
// registers 0x27CB as well, so the slot is contested. The cap is seeded on the
// client side instead -- `patch_client_loading.py --m10` stores 120 into +0x100
// in TK_RoleData::C2, and the 真机 bar now reads 120/120.
inline constexpr uint16_t kScRoleBaseConfig = 0x27CB;  // 未接: 推了也不 dispatch
// Mailbox categories (kmMailsTable). Only the width matters for now: the server
// hands every mail a box and the client asks for one box at a time.
inline constexpr uint8_t kMailBoxCount = 5;
// Test-only hook used by tools/vertical_slice.py: body is
// {u8 box, u16 tid, string content, u16 itemId, u32 itemCount}; the reply is
// {u8 status, u64 mailId}. Keeping it a separate command means the checks can
// drive a real claim without the server inventing mail out of thin air.
inline constexpr uint16_t kCmdMailGrant = 0xF004;
// Test-only hook used by tools: drives the same medal-task battle damage path
// as a real resolved battle so vertical/persistence checks can cross the large
// type 17/21 thresholds quickly. Body {u64 damage}; reply {u8 status}.
inline constexpr uint16_t kCmdMedalBattleGrant = 0xF005;

// 线上产出渠道 (M10 gap 7): the mailbox as the delivery channel of the online
// loop. Two producers have no panel that can claim them, so their reward is
// mailed instead of being dropped:
//   * 竞技场每日排名奖励 - the panel renders 「今日奖励 80 钻石 / 20 / 20」 and a
//     「距离下次领奖」 countdown, but the client never sends a claim command
//     (M13_ARENA.md §6.3), so the day the role last fought on is settled into its
//     mailbox;
//   * 世界首领赛季结算 - when a season ends the board is cleared, and a chest
//     that was never opened (0x30A4) used to vanish with it; the season reward of
//     every unclaimed participant is mailed instead.
// Both go through World::DeliverMail, which also reaches a role that is offline
// (the row is written straight into `mail`); the client's cs_mail_unread_num
// (0x2C9C) picks the red dot up on its next login, and the panel refetches
// cs_mail_info whenever it opens.
inline constexpr uint32_t kMailExpireSeconds = 30u * 24u * 3600u;  // same 30 days as the demo mail
// 徽章 and 竞技场奖章 are rows of `xml/item` (20006 Type 19, 20041 Type 19), so a
// mail attachment - or any reward list - can name them. GrantRewards routes them
// onto the two role fields the currency slots live in (徽章 = currency 3,
// TK_RoleData+0x80; 竞技场奖章 = currency 11, +0xa0) instead of the bag: the
// arena shop spends pvp_point, and nothing in the client spends a 20041 stack.
inline constexpr uint32_t kBadgeItemId = 20006;
inline constexpr uint32_t kArenaMedalItemId = 20041;
// The 竞技场 daily reward: exactly the numbers PM_ChampionshipFunctionDialog
// renders at the default bracket (「今日奖励 80 钻石 / 20 / 20」). The client has no
// table behind them, so the server pays what the panel advertises.
inline constexpr uint32_t kArenaDailyDiamond = 80;
inline constexpr uint32_t kArenaDailyMedal = 20;
inline constexpr uint32_t kArenaDailyBadge = 20;

// sc_battle_challenge status bytes, from the switch in
// TK_NetStructFight::sc_battle_challenge @0x1d9bfa4: 1 = resolved battle plus
// reward, 2 = "此关卡已经达到今日的冒险上限", 3 = recharge window,
// 4 = "训练师，您还不能挑战这个关卡！". Status 0 has no branch in that switch
// (it falls through to `return nullptr`), so the only reply that actually
// starts a fight is 1.
inline constexpr uint8_t kBattleStatusOk = 0;
inline constexpr uint8_t kBattleStatusEnergy = 3;
inline constexpr uint8_t kBattleStatusLocked = 4;
// Status 1 is the settlement reply: sc_fight_request (the replay payload),
// sc_fight_reward (the loot) and sc_fight_sore (the star rating) are read in
// that order before TK_SceneGame::scene is pushed.
inline constexpr uint8_t kBattleStatusSettle = 1;
// Status 2 is the "此关卡已经达到今日的冒险上限" branch of
// TK_NetStructFight::sc_battle_challenge @0x1d9bfa4.
inline constexpr uint8_t kBattleStatusDailyLimit = 2;

// sc_battle_star_reward status byte (PM_LayerDungeonUnit::onServerMsgRecv
// @0x159e85c case 0x27ea): 1 = success, followed by the post-claim rewardState
// bitmask and a u16 count of p_reward_info2 rows; any other value is turned
// into a text id (19997290 + status), so 2 is a generic "cannot claim" message.
inline constexpr uint8_t kStarRewardOk = 1;
inline constexpr uint8_t kStarRewardRefused = 2;

// sc_battle_reset_dungeon status (PM_ChapterInterface::sc_battle_reset_dungeon
// @0x12103f8): 1 = success plus a u16 echo, anything else maps to a text id.
inline constexpr uint8_t kResetDungeonOk = 1;
inline constexpr uint8_t kResetDungeonRefused = 2;

// sc_battle_obtain_boss_reward (0x27F2) is u8 status, u8 ok-flag, u16 chapterId,
// u16 dungeonId, u16 rewardRows, then rewardRows x p_reward_info2/TK_RewardData;
// PM_AbsolvedInterface::sc_battle_obtain_boss_reward @0x1189d6c only acts when
// status and flag are both 1, and PM_NodeAbsolvedIland::onServerMsgRecv
// @0x1a2d284 reads all three u16s before using the last as the reward row count.
//
// PM_ChapterRewardState.hasBossReward (last byte of a sc_battle_progress reward
// row) is not a bool: sc_battle_progress copies it straight into
// PM_ChapterInterface::setBossBoxState. 4 = cleared/claimable, 5 = claimed,
// 6 = locked/not ready.
inline constexpr uint8_t kBossBoxClaimable = 4;
inline constexpr uint8_t kBossBoxClaimed = 5;
inline constexpr uint8_t kBossBoxLocked = 6;
inline constexpr uint8_t kBossRewardOk = 1;
inline constexpr uint8_t kBossRewardRefused = 2;
inline constexpr uint16_t kCmdItemBag = 0x2969;
// cs_item_sell (0x296F) sends {u16 count, count x u64 itemUID}; 0x2970 answers
// {u8 status, [u16 n, n x {u8 kind=1, u16 itemID, u32 count}, u32 totalGold]}.
inline constexpr uint16_t kCmdItemSell = 0x296F;  // -> 0x2970
inline constexpr uint16_t kScItemSell = 0x2970;
// Server-initiated full bag refresh that mirrors cs_item_bag's reply payload
// (TK_SceneLoading::initData also waits for this during loading).
inline constexpr uint16_t kScItemBag = 0x2984;
// sc_item_new (0x2975) is the *incremental* item frame: ItemManager::onServerMsgRecv
// @0x1db01c0 dispatches 0x2975 (the only command id in the `0x2974 < cmd < 0x2976`
// branch) to sc_item_new @0x1daa6f8 after setting ItemManager+0x58 = 1, which is
// the flag that marks the parsed ItemData as "new". The frame is
//   u16 count, then per item u64 uid + ItemData::ReadFromItemSteam(buf, b=1),
// i.e. exactly the per-item half of the bag frame (see WriteItemRecord). Unlike
// 0x2984/sc_item_bag it does not call removeAllObjects/_M_erase first: it looks
// the uid up and rewrites the ItemData it finds, creating one when the uid is
// unknown (the getItemDataByUID miss at 0x1daa7b0 allocates a fresh ItemData).
// That is why a grant can ride on this frame
// while a panel is open -- the full bag refresh would drop every ItemData a
// panel is holding. The MVP keeps uid == itemID, so a stack update is just
// (itemID, new count).
//
// **but it duplicates the entry**: sc_item_new @0x1caa6f8 always ends with
// `[ItemManager+0x170]->addObject(ItemData)` (0x1caa808) on both the found and
// the create path, so sending an existing uid a second time appends the same
// ItemData pointer to the bag array again. `ItemManager::getItemEntityCount
// @0x1c926b0` sums `+0x30` over that array without deduplicating, so the 活跃值
// label read 290 and then 600 while the bag really held 145 and 200 (device,
// 2026-11-11). Count changes therefore ride on **0x2976** instead.
//
// sc_item_update (0x2976) = `{u16 count, count x {u64 uid, u32 number}}`
// (ItemManager::sc_item_update @0x1ca3b14, dispatched from the 0x2976 branch of
// ItemManager::onServerMsgRecv @0x1cb01c0): it looks the uid up in the
// `std::map<u64, ItemData*>` at +0x478 and overwrites `number` (a larger value
// also plays the new-item counter animation); a zero clears a spent stack
// without touching the array. `b.hs` only gates the animation branch, not the
// setItemNumber call.
inline constexpr uint16_t kScItemNew = 0x2975;
inline constexpr uint16_t kScItemUpdate = 0x2976;
// sc_item_delete_notify (0x297b): {u16 count, count x u64 uid}. ItemManager::
// sc_item_delete_notify @0x1dadd68 calls removeItemByUID, which drops the
// ItemData from both the bag array and the uid map; a spent stack has to ride
// on this frame rather than 0x2976 (which would leave a zero-count ghost row).
inline constexpr uint16_t kScItemDeleteNotify = 0x297B;
// sc_ger_del (0x28be): {u16 count, count x u64 gerUID}. TK_GerManager::sc_ger_del
// @0x1fad514 calls removeGerByUID for each uid, and PM_NodeGerIntelligence::
// onServerMsgRecv relies on it after 0x2901 -- it re-reads the sacrificed spirit
// with getGerDataByUID and clears its slot when the lookup fails.
inline constexpr uint16_t kScGerDel = 0x28BE;
// sc_ger_new_list (0x28ea): {u16 count, count x (u64 gerUID + GerData record)}.
// TK_GerManager::sc_ger_new_list @0x1faf6dc inserts each missing UID into the
// array/map, marks it new, and bumps the new-spirit badge counter; without it a
// spirit won from a box stays invisible in the bag until the next relog.
inline constexpr uint16_t kScGerNewList = 0x28EA;
inline constexpr uint16_t kCmdItemEquip = 0x296C;      // reply 0x296D = sc_item_equip
inline constexpr uint16_t kScItemEquip = 0x296D;
// M41 装备升/降装 (ItemManager, adjacent request+1):
//   0x2971 cs_item_down_equip {u64 gerID, u8 pos}
//          -> 0x2972 {u8 status, status==1: u64 gerID, u8 pos}
//   0x2973 cs_item_up_equip {u64 gerID, u8 pos, u64 itemUID, u64 oldGerID}
//          -> 0x2974 {u8 status, status==1: u64 gerID, u8 pos, u64 itemUID}
inline constexpr uint16_t kCmdItemDownEquip = 0x2971;
inline constexpr uint16_t kScItemDownEquip = 0x2972;
inline constexpr uint16_t kCmdItemUpEquip = 0x2973;
inline constexpr uint16_t kScItemUpEquip = 0x2974;
inline constexpr uint8_t kItemEquipOk = 1;
inline constexpr uint8_t kItemEquipNoItem = 2;
inline constexpr uint8_t kItemEquipNoGer = 3;
inline constexpr uint8_t kItemEquipBadPos = 4;
inline constexpr uint8_t kItemEquipFail = 5;
inline constexpr uint8_t kMaxSpiritEquipPos = 65;
// 一键换装 (ItemManager cs_item_auto_up_equip 0x2990 -> sc_item_auto_up_equip
// 0x2991). Request {u64 gerUID, u8 mode}; the reply is a single u8 status that
// PM_LayerFormationGerEquip/PM_LayerFormationTrainerEquip::onServerMsgRecv
// reads directly (0 = refresh equip/gem/attr, 1 = 60000001, 2/3 = per-page
// 60000010..60000025 messages). `mode` is the UI subpage:
//   1 normal gear (DAT_0249b080 / trainer DAT_0249cbc0)
//   2 spirit runes (DAT_0249b040) / trainer gems (DAT_0249cba0)
//   3 god equip (separate layer) / trainer Z keystones (client blocked)
//   4 Z crystals (slots 20..22) / unused trainer page
//   5 exclusive gear (separate layer), 6 alpha (client rewrites to 1),
//   7 mini equip (separate layer).
// Only modes 1, 2 and 4 on a spirit and 1/2 on the trainer (gerID 1000) map to
// a slot page; other modes answer status 1. The slot tables and item-type
// buckets come from PM_LayerGeneralItemList::filterItemList and
// ItemManager::updateSubArray; unlock levels come from
// xml/description/equiptype.
inline constexpr uint16_t kCmdItemAutoUpEquip = 0x2990;
inline constexpr uint16_t kScItemAutoUpEquip = 0x2991;
inline constexpr uint8_t kItemAutoUpEquipOk = 0;
inline constexpr uint8_t kItemAutoUpEquipInvalid = 1;
inline constexpr uint8_t kItemAutoUpEquipNoCandidate = 2;
inline constexpr uint8_t kItemAutoUpEquipNoUpgrade = 3;
// 装备兑换 (ItemManager cs_item_x_get 0x29A2 -> sc_item_x_get 0x29A3).
// Request {u16 targetID, u16 count, count x u64 cost}; the grand exchange panel
// PM_LayerExchangeEquipMain sends:
//   mode 5 (key stone)  : count=1, cost = (costItemID << 32) | 1; costs one
//                         other key stone 7010..7080 + 500 diamonds.
//   mode 6/7/9 (Apollo/Genesis/Kryss suit): count=4, cost = four item UIDs of
//                         rank-0 non-pink same-star spirit gear (Types
//                         1/2/3/33..36, not legendary forge results); any four
//                         can be exchanged for one target part 10719..10724 /
//                         10725..10730 / 10750..10755.
//   mode 8 (trainer)    : count=4, cost = four item UIDs of rank-0 non-pink
//                         same-star trainer gear (Types 47..55); adds 100
//                         tickets and yields 15813..15818 or 6061..6063.
// The reply is one status byte; sc_item_x_get status strings at
// 0x23eed48/0x23eed68/0x23762e0/0x23eed80/0x23eed98:
//   1 success (client removes the sent UIDs locally), 2 target unavailable,
//   3 cost item missing, 4 not enough cost items/currency, 5 cost type wrong,
//   6 cost item already has rank > 0.
inline constexpr uint16_t kCmdItemXGet = 0x29A2;
inline constexpr uint16_t kScItemXGet = 0x29A3;
inline constexpr uint8_t kItemXGetOk = 1;
inline constexpr uint8_t kItemXGetNoTarget = 2;
inline constexpr uint8_t kItemXGetNoCost = 3;
inline constexpr uint8_t kItemXGetNotEnough = 4;
inline constexpr uint8_t kItemXGetBadCostType = 5;
inline constexpr uint8_t kItemXGetCostRanked = 6;
inline constexpr uint16_t kItemXGetSuitCostCount = 4;
inline constexpr int64_t kItemXGetKeyStoneDiamondCost = 500;
inline constexpr uint32_t kItemXGetTrainerTicketCost = 100;
// 技能宝石合成 (ItemManager cs_diamond_combine 0x5462 -> sc_diamond_combine
// 0x5463). Request {u16 materialTypeID, u16 count}; PM_NodeDiamondComposeUnit::
// onComposeClick sends count=1. Three copies of materialTypeID combine into the
// row's NextID and pay the target row's coin from xml/item/skillstone. Reply is
// one status byte: 1 合成成功, 2 没有对应的目标技能宝石, 3 技能宝石不足,
// 4 异常, 5 消耗金币不足.
inline constexpr uint16_t kCmdDiamondCombine = 0x5462;
inline constexpr uint16_t kScDiamondCombine = 0x5463;
inline constexpr uint8_t kDiamondCombineOk = 1;
inline constexpr uint8_t kDiamondCombineNoTarget = 2;
inline constexpr uint8_t kDiamondCombineNoMaterial = 3;
inline constexpr uint8_t kDiamondCombineInvalid = 4;
inline constexpr uint8_t kDiamondCombineNoGold = 5;
inline constexpr uint32_t kDiamondCombineMaterialCost = 3;
// 技能宝石批量合成 (ItemManager cs_diamond_batch_combine 0x5471 ->
// sc_diamond_batch_combine 0x5472). Request {u16 count, count x u64 itemUID};
// the client selects every non-final gem stack in the current Type/SType tab.
// Reply is one status byte: 1 技能宝石批量合成成功, 2 没有对应的目标技能宝石,
// 3 技能宝石不足, 4 异常, 5 消耗金币不足, 8 技能宝石部分合成成功. The server
// cascades 3-for-1 from the chain root upward, spending as much on the next
// level's coin as the role can afford; a shortfall after some combines is 8.
inline constexpr uint16_t kCmdDiamondBatchCombine = 0x5471;
inline constexpr uint16_t kScDiamondBatchCombine = 0x5472;
inline constexpr uint8_t kDiamondBatchCombineOk = 1;
inline constexpr uint8_t kDiamondBatchCombineNoTarget = 2;
inline constexpr uint8_t kDiamondBatchCombineNoMaterial = 3;
inline constexpr uint8_t kDiamondBatchCombineInvalid = 4;
inline constexpr uint8_t kDiamondBatchCombineNoGold = 5;
inline constexpr uint8_t kDiamondBatchCombinePartial = 8;
// M41 equipment reinforcement (ItemManager cs_item_reinforce 0x297C ->
// sc_item_reinforce 0x297D). Request {u64 itemUID, u64 gerID}; reply status 1
// carries {u64 itemUID, u16 newLevel}. Status codes mirror
// xml/description/enhance_item_result: 2 银两不足, 3 装备等级>=角色等级,
// 4 装备不存在, 5 未知错误.
inline constexpr uint16_t kCmdItemReinforce = 0x297C;
inline constexpr uint16_t kScItemReinforce = 0x297D;
inline constexpr uint8_t kItemReinforceOk = 1;
inline constexpr uint8_t kItemReinforceNoGold = 2;
inline constexpr uint8_t kItemReinforceLevelCap = 3;
inline constexpr uint8_t kItemReinforceNoItem = 4;
inline constexpr uint8_t kItemReinforceFail = 5;
// 一键强化 (adjacent request+1): request {u64 itemUID, u64 gerID}; status 1
// answers {u64 itemUID, u16 count, count x u16 newLevel} where newLevel is the
// cumulative level after each paid step. Failure statuses match 0x297D.
inline constexpr uint16_t kCmdItemMaxReinforce = 0x297E;
inline constexpr uint16_t kScItemMaxReinforce = 0x297F;
// 精灵一键强化 (ItemManager.cs_item_auto_max_reinforce_for_ger @0x1d95048):
// request {u64 gerID, u8 mode}; mode 1 = spirit equipment, 2 = trainer gear
// (PM_LayerAllItemEnhance::cs_item_auto_max_reinforce_for_ger sends 1 or 2).
// Reply 0x29AD {u64 gerID, u8 status, u16 count, count x ItemReinforeResult}:
// each row {u64 equipID, u16 equipTypeID, u8 result, u16 count,
// count x u16 level increment}. Increments are each 1 so ItemReinforeResult::
// init (which walks them backwards) lands every item on its new level.
inline constexpr uint16_t kCmdItemAutoMaxReinforceForGer = 0x29AB;
inline constexpr uint16_t kScItemAutoMaxReinforceForGer = 0x29AD;
// 装备附魔 (M41 切片 5, ItemManager cs_item_enchant 0x299F -> 0x29A0):
// request {u8 enchantType, u64 gerID, u64 itemUID}; success reply is the full
// ItemData record fields sc_item_enchant @0x1da8e9c copies:
// {u8 status=1, u64 itemUID, u16 itemID, u16 itemLevel, u8 itemRank,
//  u64 gerID, u8 pos, u32 rankOverTim, u32 exp, u8 enchantType,
//  u8 enchantLevel}. Status texts 60000058..60000063 map 2..7 below;
// kEnchantUnlockRoleLevel mirrors the 元素法阵 function (type 117) needLevel.
inline constexpr uint16_t kCmdItemEnchant = 0x299F;
inline constexpr uint16_t kScItemEnchant = 0x29A0;
inline constexpr uint8_t kItemEnchantOk = 1;
inline constexpr uint8_t kItemEnchantNoItem = 2;       // 60000058 附魔装备不存在
inline constexpr uint8_t kItemEnchantBadType = 3;      // 60000059 附魔类型不合法
inline constexpr uint8_t kItemEnchantMaxLevel = 4;     // 60000060 附魔等级达到最大
inline constexpr uint8_t kItemEnchantNoConsume = 5;    // 60000061 附魔消耗不足
inline constexpr uint8_t kItemEnchantUnsupported = 6;  // 60000062 这是不能进行附魔的道具
inline constexpr uint8_t kItemEnchantLowLevel = 7;     // 60000063 等级不足
inline constexpr uint16_t kEnchantUnlockRoleLevel = 150;
// 粉色装备升星 (M41 切片 6, ItemManager cs_item_up_star @0x1d97b30 ->
// sc_item_up_star @0x1d9cbac):
//   request  {u64 itemUID}
//   reply    0x5B10 {u8 status; status==0: u64 itemUID, u16 newUpStar}
// The client only reads status 0 (success) and 4 (60000008 道具不足); all
// refusals answer 4 with no trailing fields. Cost comes from
// xml/pink_equip_starup via PM_DataHelper::getUpStarConfigID(itemID, lv+1):
// tableid = idmap[itemID], row = tableid*100 + targetLevel, item 20425.
inline constexpr uint16_t kCmdItemUpStar = 0x5B0F;
inline constexpr uint16_t kScItemUpStar = 0x5B10;
inline constexpr uint8_t kItemUpStarOk = 0;
inline constexpr uint8_t kItemUpStarRefused = 4;
// 装备升品 (M41 切片 7, ItemManager cs_item_up_rank @0x1d954ec ->
// sc_item_up_rank @0x1dae5f4):
//   request  {u64 itemUID, u64 costUID, u64 itemGerID, u64 costGerID}
//   reply    0x2982 {u8 status; status==1: u64 itemUID, u64 costUID,
//                    u16 itemLevel, u8 newRank}
// Status codes match the client's sc_item_up_rank strings (0x23eebb8..):
// 2 最高品阶, 3 主道具不存在, 4 材料道具不存在, 5 不同道具不能吞噬,
// 6 金币不足, 7 非装备, 8 未知错误, 9 徽章不足, 10 完美精炼材料.
inline constexpr uint16_t kCmdItemUpRank = 0x2981;
inline constexpr uint16_t kScItemUpRank = 0x2982;
inline constexpr uint8_t kItemUpRankOk = 1;
inline constexpr uint8_t kItemUpRankMaxRank = 2;
inline constexpr uint8_t kItemUpRankNoItem = 3;
inline constexpr uint8_t kItemUpRankNoMaterial = 4;
inline constexpr uint8_t kItemUpRankBadMaterial = 5;
inline constexpr uint8_t kItemUpRankNoGold = 6;
inline constexpr uint8_t kItemUpRankNotEquip = 7;
inline constexpr uint8_t kItemUpRankUnknownError = 8;
inline constexpr uint8_t kItemUpRankNoBadge = 9;
inline constexpr uint8_t kItemUpRankPerfectMaterial = 10;
// 传奇装备锻造 (M41, ItemManager cs_item_make_legend @0x1c95324 ->
// sc_item_make_legend @0x1ca4078):
//   request  0x29AE {u64 itemUID, u64 itemGerID}
//   reply    0x29AF {u8 status; status==1: u64 itemUID, u16 newItemID}
// `xml/description/legendary_item` maps a rank>=10 pink precursor (item)
// to its legendary form (legitem) with costtype 1/2/5 selecting the
// `xml/legendary` consume block; costtype -1 marks the reverse rows. The
// client's sc_item_make_legend strings map statuses 2..6:
// 2 失败,没找到主道具, 3 失败,消耗材料不满足条件,
// 4 失败,主材料不满足打造传奇条件, 5 失败,已经是传奇, 6 锻造材料不足.
inline constexpr uint16_t kCmdItemMakeLegend = 0x29AE;
inline constexpr uint16_t kScItemMakeLegend = 0x29AF;
inline constexpr uint8_t kItemMakeLegendOk = 1;
inline constexpr uint8_t kItemMakeLegendNoItem = 2;
inline constexpr uint8_t kItemMakeLegendBadConsume = 3;
inline constexpr uint8_t kItemMakeLegendBadMain = 4;
inline constexpr uint8_t kItemMakeLegendAlready = 5;
inline constexpr uint8_t kItemMakeLegendNoMaterial = 6;
// 符文传奇锻造 (M41, ItemManager cs_item_stone_legend @0x1c95240 ->
// sc_item_stone_legend @0x1cae228):
//   request  0x29B2 {u64 itemUID, u64 itemGerID}
//   reply    0x29B3 {u8 status; status==1: u64 newUID, u64 oldUID,
//                    u8 pos, u64 gerID}
// PM_NodeEquipmentTrainLayerLegendMain::selectLegendCost @0x19d59f8 lists a
// source only when its template Star == 7 and rank > 9; costtype 3 (normal
// runes 41..44) maps to god Type 73..76 and costtype 4 (essences 57..60) maps
// to god Type 77..80. xml/legendary typeID 3/4 consumes 32066/32067 x200.
// sc_item_stone_legend copies the old item's equip gerID/pos and world-rank
// team equip state onto the new item, then removes the old UID.
inline constexpr uint16_t kCmdItemStoneLegend = 0x29B2;
inline constexpr uint16_t kScItemStoneLegend = 0x29B3;
inline constexpr uint8_t kItemStoneLegendOk = 1;
inline constexpr uint8_t kItemStoneLegendNoItem = 2;
inline constexpr uint8_t kItemStoneLegendBadConsume = 3;
inline constexpr uint8_t kItemStoneLegendBadMain = 4;
inline constexpr uint8_t kItemStoneLegendAlready = 5;
inline constexpr uint8_t kItemStoneLegendNoMaterial = 6;
inline constexpr uint16_t kItemStoneLegendNormalCostType = 3;
inline constexpr uint16_t kItemStoneLegendEssenceCostType = 4;
// 粉色装备升品 (M41, ItemManager cs_item_up_rank_pink @0x19c955c ->
// sc_item_up_rank_pink @0x19d1088):
//   request  0x29B6 {u64 itemUID, u64 itemGerID, u16 materialItemID,
//                    u32 materialCount}
//   reply    0x29B7 {u8 status; status==1: u64 itemUID, u8 newRank,
//                    u32 rankOverTim}
// PM_NodePinkEquipmentTrainEnhance::confirm reads the u16/u32 from members
// +0x66e/+0x670 (selected material and count). initConfig selects one of six
// level tables (super_equip, speed, stone equip/essence, trainer, blackgold)
// and ItemManager supplies the matching material exp map; RankOverTim is the
// cumulative threshold from that table. sc_item_up_rank_pink applies
// ItemData+0x2c setItemRank and +0x4c setItemRankOverTim on success, and
// shows text 23001443 + status on refusal (2..6 below).
inline constexpr uint16_t kCmdItemUpRankPink = 0x29B6;
inline constexpr uint16_t kScItemUpRankPink = 0x29B7;
inline constexpr uint8_t kItemUpRankPinkOk = 1;
inline constexpr uint8_t kItemUpRankPinkNoItem = 2;
inline constexpr uint8_t kItemUpRankPinkMaxRank = 3;
inline constexpr uint8_t kItemUpRankPinkNoMaterial = 4;
inline constexpr uint8_t kItemUpRankPinkBadMaterial = 5;
inline constexpr uint8_t kItemUpRankPinkNoConfig = 6;
inline constexpr uint32_t kLegendaryBadgeItemId = 20006;
inline constexpr uint32_t kLegendaryCoinItemId = 20007;
inline constexpr uint32_t kLegendaryDiamondItemId = 20008;
// 装备完美精炼 (M41, ItemManager cs_item_pft_uprank @0x1ca3eb8 ->
// sc_item_pft_uprank @0x1cadf00):
//   request  0x29A6 {u64 itemUID, u64 itemGerID, u16 count,
//                    count x u64 materialUID}
//   reply    0x29A7 {u8 status; status==1: u8 newRank, u64 itemUID,
//                    u16 count, count x u16 materialItemID}
// PM_PerfectEnhanceManager loads xml/item/rank_item_perfect; main itemRank
// must be 10..14 (stage key itemRank-9, newRank itemRank+1 up to 15). Cost
// is coin (Role::gold), `rankstone` 20044 and `item` duplicate copies of the
// current id (or precursor legitem when description/legendary_item costtype<0).
// Statuses mirror sc_item_pft_uprank's strings 0x23eeac0..:
// 2 没找到主道具, 3 没找打材料道具, 4 材料道具已经升品, 5 完美精炼已满级,
// 6 完美精炼材料不足, 7 不满足升品条件, 8 该道具已无法继续升品.
inline constexpr uint16_t kCmdLegendUpRank = 0x29B0;
inline constexpr uint16_t kScLegendUpRank = 0x29B1;
inline constexpr uint8_t kLegendUpRankNotOpen = 0;
inline constexpr uint8_t kLegendUpRankOk = 1;
inline constexpr uint8_t kLegendUpRankNoItem = 2;
inline constexpr uint8_t kLegendUpRankCannot = 3;
inline constexpr uint8_t kLegendUpRankMaxLevel = 4;
inline constexpr uint8_t kLegendUpRankNeedPerfect = 5;
inline constexpr uint8_t kLegendUpRankNoMaterial = 6;
// 神赐锻造 / 超凡锻造 / 训练师粉装锻造 (M41, ItemManager cs_item_god_forge
// @0x1c95408 -> sc_item_god_forge @0x1cab30c):
//   request  0x29B8 {u64 itemUID, u64 itemGerID}
//   reply    0x29B9 {u8 status; status==1: u64 itemUID, u16 newItemID}
// Three tables share the command: xml/item/transformpink (kind 1, source
// RankMax + legendary level 5 gate for legendary forms), xml/blackgold_forge
// (kind 2, rank 100 gate) and xml/pink_trainer_pink (kind 3, rank 10 gate).
// sc_item_god_forge status strings at 0x23ee980..0x23ee9d8:
// 2 失败,不是神装, 3 失败,精炼等级不足, 4 失败,传奇锻造等级不足,
// 5 失败,材料不足.
// 符文精炼升品 (M41, ItemManager cs_item_stone_uprank @0x1c95c20 ->
// sc_item_stone_uprank @0x1caeda4):
//   request  0x29A8 {u64 mainUID, u64 mainGerID, u64 costUID}
//   reply    0x29A9 {u8 status; status==1: 38-byte ItemData record,
//                    u64 mainUID, u64 costUID}
// A new rank is min(RankMax, mainRank + costRank + 1). The coin cost is the
// cumulative stone_level_consume row for the new rank minus the current main
// and material cumulative rows (client getCostItem). The response record
// carries the updated ItemData+0x2a level, +0x2c rank and +0x5c exp; the
// client copies those three fields onto the item and removes costUID.
// sc_item_stone_uprank status strings at 0x23eee10..0x23eef18:
// 2 没有找到主符文, 3 被精炼的不是符文, 4 主符文已达到最大品阶, 5 没有找到材料符文,
// 6 材料符文与主符文不是同种符文, 7 需要的金币不足, 8 精炼的等级没有对应的消耗配置.
// 符石吞噬 / 符石升级 (M41, ItemManager cs_stone_eat @0x1ca41d0 ->
// sc_stone_eat @0x1caf01c):
//   request  0x2992 {u64 itemUID, u64 itemGerID, u16 count,
//                    count x u64 materialUID}
//   reply    0x2993 {u8 status; status==1: u64 itemUID, 38-byte ItemData
//                    record, u64 newExp, u8 newLevel}
// PM_NodeEquipmentTrainStoneUpdate::onLevelUp collects selected bag runes and
// calls cs_stone_eat; sc_stone_eat replaces the target ItemData, removes the
// eaten UIDs and ignores the trailing u64/u8. caculateAddExp adds
// material.exp + baseExp(star,type) * (rank + 1) for each material, then
// lookups the target's level from stone_exp / stone_essence_exp.
// sc_stone_eat status strings at 0x23eef50..0x23ef028:
// 2 被吞噬符文中有已上阵符文, 3 被吞噬符文数量不正确,
// 4 被吞噬符文在背包里找不到, 5 该符文不存在, 6 该符文经验已满,
// 7 未知原因, 8 经验卡牌不能吞噬其他卡牌.
// 宝物精炼 / 吞噬 (M41, ItemManager cs_item_eat @0x1c95890 ->
// sc_item_eat @0x1caeb78):
//   request  0x2989 {u64 itemUID, u64 itemGerID, u16 count,
//                    count x u64 materialUID}
//   reply    0x298A {u8 status; status==1: u64 itemUID, u8 newRank,
//                    u16 newExp}
// TK_LayerTreasureEnhance sends the target treasure UID, its gerID and up to
// four selected material UIDs; sc_item_eat patches ItemData+0x2c rank and
// +0x5c exp then removes the material UIDs locally. Each material contributes
// its current exp + 10; the target rank is derived from xml/item/treasure_exp
// cumulative thresholds (rank 0..9, star 5 uses the exp5 column) and exp is
// capped at the rank-9 threshold. sc_item_eat strings at
// 0x23eedb0..0x23eee00:
// 2/3 被精炼宝物中有已装备宝物, 4 该宝物已满阶, 5 数据不存在.
inline constexpr uint16_t kCmdItemEat = 0x2989;
inline constexpr uint16_t kScItemEat = 0x298A;
inline constexpr uint8_t kItemEatOk = 1;
inline constexpr uint8_t kItemEatMaterialEquipped = 2;
inline constexpr uint8_t kItemEatBadMaterial = 3;
inline constexpr uint8_t kItemEatTargetFull = 4;
inline constexpr uint8_t kItemEatNoData = 5;
inline constexpr uint8_t kItemEatMaxRank = 9;
inline constexpr uint16_t kItemEatMaxMaterials = 4;
inline constexpr uint32_t kItemEatMaterialBonusExp = 10;
inline constexpr uint16_t kCmdStoneEat = 0x2992;
inline constexpr uint16_t kScStoneEat = 0x2993;
inline constexpr uint8_t kStoneEatOk = 1;
inline constexpr uint8_t kStoneEatMaterialEquipped = 2;
inline constexpr uint8_t kStoneEatBadCount = 3;
inline constexpr uint8_t kStoneEatNoMaterial = 4;
inline constexpr uint8_t kStoneEatNoTarget = 5;
inline constexpr uint8_t kStoneEatTargetFull = 6;
inline constexpr uint8_t kStoneEatUnknown = 7;
inline constexpr uint8_t kStoneEatExpCardTarget = 8;
inline constexpr uint8_t kStoneEatExpCardType = 40;
inline constexpr uint16_t kStoneEatMaxMaterials = 8;
inline constexpr uint16_t kCmdItemStoneUpRank = 0x29A8;
inline constexpr uint16_t kScItemStoneUpRank = 0x29A9;
inline constexpr uint8_t kItemStoneUpRankOk = 1;
inline constexpr uint8_t kItemStoneUpRankNoMain = 2;
inline constexpr uint8_t kItemStoneUpRankNotRune = 3;
inline constexpr uint8_t kItemStoneUpRankMaxRank = 4;
inline constexpr uint8_t kItemStoneUpRankNoCost = 5;
inline constexpr uint8_t kItemStoneUpRankCostKind = 6;
inline constexpr uint8_t kItemStoneUpRankNoGold = 7;
inline constexpr uint8_t kItemStoneUpRankNoConfig = 8;
inline constexpr uint16_t kCmdItemGodForge = 0x29B8;
inline constexpr uint16_t kScItemGodForge = 0x29B9;
inline constexpr uint8_t kItemGodForgeOk = 1;
inline constexpr uint8_t kItemGodForgeNotGod = 2;
inline constexpr uint8_t kItemGodForgeLowRefine = 3;
inline constexpr uint8_t kItemGodForgeLowLegend = 4;
inline constexpr uint8_t kItemGodForgeNoMaterial = 5;
inline constexpr uint8_t kForgeUniqueRank = 100;
inline constexpr uint8_t kForgeTrainerRank = 10;
inline constexpr uint8_t kForgeMaxLegendLevel = 5;
inline constexpr uint16_t kCmdItemPftUpRank = 0x29A6;
inline constexpr uint16_t kScItemPftUpRank = 0x29A7;
inline constexpr uint8_t kItemPftUpRankOk = 1;
inline constexpr uint8_t kItemPftUpRankNoItem = 2;
inline constexpr uint8_t kItemPftUpRankNoMaterial = 3;
inline constexpr uint8_t kItemPftUpRankMaterialRanked = 4;
inline constexpr uint8_t kItemPftUpRankMaxLevel = 5;
inline constexpr uint8_t kItemPftUpRankNoConsume = 6;
inline constexpr uint8_t kItemPftUpRankNotReady = 7;
inline constexpr uint8_t kItemPftUpRankCannot = 8;
// 装备退化 / 还原 (`cs_item_down_rank` 0x29A4 -> `0x29A5`,
// PM_LayerItemRestore::cs_item_down_rank / PM_NodeEquipmentTrainRestore::
// cs_item_down_rank). Request {u64 itemUID, u64 itemGerID}; reply first reads
// u8 status and only when status==1 reads:
//   u16 count, count x PM_RewardView::readRewardTemplateValue (kind 6 =
//   packed item id<<16|count), u64 itemUID, u8 newRank.
// One rank is removed and the client shows a star+10 equipment box reward
// (11..17 = 1..7星装备箱). The client status strings at
// 0x23a9038/0x23a9050/0x23762e0/0x23a9068 are: 2 装备品阶为0, 3 没有这个装备,
// 4 消耗品不足, 5 道具类型不符合.
inline constexpr uint16_t kCmdItemDownRank = 0x29A4;
inline constexpr uint16_t kScItemDownRank = 0x29A5;
inline constexpr uint8_t kItemDownRankOk = 1;
inline constexpr uint8_t kItemDownRankRankZero = 2;
inline constexpr uint8_t kItemDownRankNoItem = 3;
inline constexpr uint8_t kItemDownRankNoConsume = 4;
inline constexpr uint8_t kItemDownRankBadType = 5;
inline constexpr uint32_t kItemDownRankBoxBaseId = 10;
inline constexpr uint32_t kPerfectEnhanceRankStoneItemId = 20044;
inline constexpr uint8_t kPerfectEnhanceStartRank = 10;
inline constexpr uint8_t kMaxPerfectEnhanceRank = 15;
inline constexpr uint16_t kCmdItemUse = 0x2979;
// 分解炉 (115, ItemManager). All five pairs are adjacent request+1:
//   0x2994 cs_item_decompose {u16 n, n x (u8 kind, u64 uid)}
//          -> 0x2995 {u8 status, status==1: u64 decomposeID, u16 n, rewards}
//   0x2997 cs_item_decompose_by_money (empty)
//          -> 0x2998 {u8 status, status==1: u16 n, rewards}
//   0x2999 cs_item_decompose_again {u64 decomposeID}
//          -> 0x299A {u8 status, status==1: u64 newID, u16 n, rewards}
//   0x299B cs_item_decompose_by_money_cost (empty) -> 0x299C {u8 status, u32 cost}
//   0x299D cs_item_decompose_again_cost (empty)
//          -> 0x299E {u8 status, status==1: u16 n, rewards}
// Rewards are reward-template rows: type 3 = 徽章 (u32 amount), type 6 = item
// packed as id<<16 | count. 奥义结晶 is the Role::resolve_coin wallet (shown by
// the client as synthetic bag item 20037): the popup row is item 20037 and its
// real balance moves by push 0x27D8.
inline constexpr uint16_t kCmdItemDecompose = 0x2994;
inline constexpr uint16_t kCmdItemDecomposeByMoney = 0x2997;
inline constexpr uint16_t kCmdItemDecomposeAgain = 0x2999;
inline constexpr uint16_t kCmdItemDecomposeByMoneyCost = 0x299B;
inline constexpr uint16_t kCmdItemDecomposeAgainCost = 0x299D;
inline constexpr uint16_t kScItemDecompose = 0x2995;
inline constexpr uint16_t kScItemDecomposeByMoney = 0x2998;
inline constexpr uint16_t kScItemDecomposeAgain = 0x299A;
inline constexpr uint16_t kScItemDecomposeByMoneyCost = 0x299C;
inline constexpr uint16_t kScItemDecomposeAgainCost = 0x299E;
inline constexpr uint8_t kDecomposeOk = 1;
inline constexpr uint8_t kDecomposeFail = 2;
inline constexpr uint8_t kDecomposeNoPotion = 5;  // 20036 还原药剂 missing
inline constexpr uint8_t kDecomposeMaxFurnaceItems = 10;  // function_rule 115
inline constexpr uint16_t kDecomposeMaxEntries = 1000;    // cs_item_decompose cap
inline constexpr uint32_t kDecomposePotionItemId = 20036;
inline constexpr uint32_t kDecomposeResolveItemId = 20037;
inline constexpr uint32_t kDecomposeMagicFruitItemId = 20035;
inline constexpr uint32_t kDecomposeMoonStoneItemId = 32106;
inline constexpr uint32_t kDecomposeSourceStoneItemId = 34100;
inline constexpr uint32_t kDecomposeOreBaseItemId = 20101;    // 20101..20104
inline constexpr uint32_t kDecomposeRuneEnergyBaseItemId = 21176;  // 21176..21179
// cs_item_decompose_by_money_cost returns the diamond price of using 0x2997
// instead of a 还原药剂; the main panel compares it with 钻石 (TK_RoleData::
// getGold at +0x88 + getGoldBoune), so the wallet spent is Role::diamond.
inline constexpr uint32_t kDecomposeResolveDiamondCost = 30;

// 分解炉 pending roll per role. Rerolling (0x2999 with decomposeID or 0x2997
// by money) replaces the previous reward set, so the original inputs' value
// summary plus the last paid reward rows are kept here. Process-local by
// design: a restart invalidates pending decomposeIDs, while all item/spirit/
// wallet changes are already persisted by SaveRole.
struct PendingDecompose {
  uint64_t id = 0;
  uint64_t nonce = 0;
  uint32_t input_count = 0;
  double total_exp = 0.0;
  double ger_exp = 0.0;
  uint32_t ger_count = 0;
  double exclusive_exp = 0.0;
  uint32_t exclusive_count = 0;
  std::array<double, 4> gear_tier_exp{};
  std::array<uint32_t, 4> gear_tier_count{};
  std::array<double, 4> rune_tier_exp{};
  std::array<uint32_t, 4> rune_tier_count{};
  std::array<double, 4> trainer_tier_exp{};
  std::array<uint32_t, 4> trainer_tier_count{};
  uint8_t grade = 0;
  std::unordered_map<uint32_t, uint32_t> fixed_book_items;
  std::unordered_map<uint32_t, uint32_t> last_items;
  uint32_t last_badge = 0;
  uint32_t last_resolve = 0;
};

// 镜像转换 pending (cs_ger_mirror_convert -> sc_ger_mirror_convert -> commit).
// Process-local like PendingDecompose: the client has to confirm the animation
// with cs_ger_mirror_commit before the spirit type changes and the diamonds are
// charged, so a restart simply drops the preview. Keyed by role id.
struct PendingMirror {
  uint64_t old_uid = 0;
  uint16_t old_type_id = 0;
  uint16_t new_type_id = 0;
  uint8_t star = 0;
  uint32_t cost = 0;
};
// 合成炉 (103, PM_ComposeInterface / PM_ComposeMgr / PM_NirvanaRoleMainLayer):
//   0x3391 cs_combine_do        {u8 kind, u16 param2, u8 param3, u16 n,
//                                 n x u64 uid}
//          -> 0x3392 sc_combine_fail {u8 code} (0 = accepted)
//   0x3393 sc_combine_ger  push {u16 count, count x {u16 typeID, u16 level,
//                                 u8 rank}, u32 extra}
//   0x3394 sc_combine_equip push {u16 count, count x {u16 itemID, u16 num,
//                                 u16 level, u8 rank}, u32 extra}
//   0x3397 cs_combine_info (empty) -> 0x3398 sc_combine_info
//          {u32 luckyDeadline, string luckyName, u16 n, n x u8 gerStars,
//           u16 m, m x u8 itemStars}
//   0x3399 cs_combine_mega_info (empty) -> 0x339A sc_combine_mega_info
//          {u16 count, count x {u16 megaGerID, u64 x3, u16 itemRows,
//           itemRows x {u32 x4}, u16 gerRows, gerRows x {u32 x4}}}
//   0x339C cs_combine_do_mega {u16 megaGerID, u64 baseGerUID}
//          -> 0x339D sc_combine_do_mega {u8 status}
//   0x339E cs_combine_decompose_birds {u16 tabTypeID, u16 n, n x u64 gerUID}
//          -> 0x339F sc_combine_decompose_birds {u8 status, status==1: u16 num}
//   0x33A0 cs_combine_evolution (empty) -> 0x33A1 sc_combine_evolution
//          {u16 count, count x {u64 uid, u16 flag}}
//   0x28EF cs_ger_mirror_info (empty) -> 0x28F0 sc_ger_mirror_info
//          {u64 oldUID, u16 newTypeID, u16 count, count x u32 cost}
//   0x28F1 cs_ger_mirror_convert {u64 gerUID} -> 0x28F2 sc_ger_mirror_convert
//          {u8 code, code==1: u16 newTypeID}
//   0x28F3 cs_ger_mirror_commit {i8 choice} -> 0x28F4 sc_ger_mirror_commit
//          {u8 code}
// Note 0x339E is shared on wire: the live client sends cs_combine_decompose_birds
// (PM_NirvanaRoleMainLayer) while protocol.yaml names the legacy un-routed
// cs_combine_do_mega2; both expect 0x339F, and the legacy {u16,u64} shape fails
// the bird parser (its second u16 is treated as an out-of-range count).
inline constexpr uint16_t kCmdCombineDo = 0x3391;
inline constexpr uint16_t kScCombineFail = 0x3392;
inline constexpr uint16_t kScCombineGer = 0x3393;
inline constexpr uint16_t kScCombineEquip = 0x3394;
inline constexpr uint16_t kCmdCombineInfo = 0x3397;
inline constexpr uint16_t kScCombineInfo = 0x3398;
inline constexpr uint16_t kCmdCombineMegaInfo = 0x3399;
inline constexpr uint16_t kScCombineMegaInfo = 0x339A;
inline constexpr uint16_t kCmdCombineDoMega = 0x339C;
inline constexpr uint16_t kScCombineDoMega = 0x339D;
inline constexpr uint16_t kCmdCombineDecomposeBirds = 0x339E;
inline constexpr uint16_t kScCombineDecomposeBirds = 0x339F;
inline constexpr uint16_t kCmdCombineEvolution = 0x33A0;
inline constexpr uint16_t kScCombineEvolution = 0x33A1;
inline constexpr uint16_t kCmdGerMirrorInfo = 0x28EF;
inline constexpr uint16_t kScGerMirrorInfo = 0x28F0;
inline constexpr uint16_t kCmdGerMirrorConvert = 0x28F1;
inline constexpr uint16_t kScGerMirrorConvert = 0x28F2;
inline constexpr uint16_t kCmdGerMirrorCommit = 0x28F3;
inline constexpr uint16_t kScGerMirrorCommit = 0x28F4;
// cs_combine_do failure codes (>0; 0 means the request was accepted). The client
// switches 0..10/12 to its localized messages; the mapping below is the server's
// model and is documented in M30_COMBINE.md.
inline constexpr uint8_t kCombineFailNone = 0;
inline constexpr uint8_t kCombineFailBadRequest = 1;   // malformed / unknown material
inline constexpr uint8_t kCombineFailNoCoin = 2;       // not enough 金币
inline constexpr uint8_t kCombineFailNoDiamond = 3;    // not enough 钻石
inline constexpr uint8_t kCombineFailBadTarget = 4;    // recipe/target/category/star
inline constexpr uint8_t kCombineFailNoGer = 5;        // selected spirit missing
inline constexpr uint8_t kCombineFailUnsupported = 6;  // unknown combine kind
inline constexpr uint8_t kCombineFailItemShort = 7;    // required item/mat missing
inline constexpr uint16_t kCombineMaxUids = 100;       // request guard
inline constexpr uint16_t kCombineNirvanaBaseTypeId = 47150;   // 暗金.七夕苍鸾
inline constexpr uint16_t kCombineNirvanaTargetTypeId = 38060;  // 神宠.浴火凤凰
inline constexpr uint32_t kCombineNirvanaFragmentItemId = 22057;  // 凤凰灰烬石碎片
inline constexpr uint32_t kCombineNirvanaCompleteItemId = 22058;  // 完整的凤凰灰烬石
inline constexpr uint32_t kCombineNirvanaEvolveItemId = 22056;   // 凤凰精血石
inline constexpr uint8_t kCombineBirdOk = 1;
inline constexpr uint8_t kCombineBirdFail = 0;
// Mirror conversion costs by star (5/6/7): the client reads three u32 and
// indexes them by getConvertCostByStar (5->+0x84, 6->+0x88, 7->+0x8c).
inline constexpr std::array<uint32_t, 3> kMirrorConvertDiamondCost = {{500, 1000, 2000}};
inline constexpr uint8_t kMirrorConvertOk = 1;
inline constexpr uint8_t kMirrorConvertNoDiamond = 2;
inline constexpr uint8_t kMirrorConvertInvalidGer = 3;
inline constexpr uint8_t kMirrorConvertBadStar = 4;
inline constexpr uint8_t kMirrorConvertNoTarget = 5;
inline constexpr uint8_t kMirrorCommitDone = 1;
inline constexpr uint8_t kMirrorCommitAbandoned = 2;
inline constexpr uint8_t kMirrorCommitFailed = 3;

inline constexpr uint16_t kHeartbeat = 0xF001;       // server-local extension
inline constexpr uint16_t kCmdBattleReplay = 0xF003;  // test-only: rerun with a seed
inline constexpr uint16_t kCmdNanmOpen = 0x3071;      // world boss panel open
inline constexpr uint16_t kCmdNanmFight = 0x308F;     // world boss battle request
inline constexpr uint16_t kCmdNanmLastInfo = 0x307B;  // world boss 战报 request
inline constexpr uint16_t kCmdNanmGetReward = 0x30A4;  // world boss 领奖
// 勇气鼓舞 (world-boss buff). cs_nanm_buff (0x3075) is
// TK_EventManager::cs_nanm_buff @0x1c69a3c: WriteBegin -> WriteUINT8(0) ->
// WriteUINT16(0x3075) -> WriteUINT8(tier) -> WriteEnd, and it registers 0x3076.
// The three tiers are the panel's 鼓舞 buttons
// (TK_NodeNanMan::onBufferOne/Two/ThreeClick @0x1de36f8/0x1de37e4/0x1de38d0,
// which write 1/2/3 and remember the tier at node+0x35c).
// Reply 0x3076 (TK_NodeNanMan::sc_nanm_buff @0x1de6358) is
//   u8 (read and discarded), u8 status
// where 1/2/3 pick the three "cannot buff" texts and anything else is success;
// the panel then re-renders 全体加攻 from data+0x4c. That number is fed by
// sc_nanm_buff_sync (0x3088, TK_EventManager::sc_nanm_buff_sync @0x1c6a3e8 reads
// one u16 into data+0x4c, then the node re-formats it with "+%d%%" and plays an
// animation) and by sc_nanm_open's own +0x4c slot, so a purchase pushes 0x3088
// and a reopen reads the stored percent back out of the role row.
inline constexpr uint16_t kCmdNanmBuff = 0x3075;
inline constexpr uint16_t kScNanmBuff = 0x3076;
inline constexpr uint16_t kScNanmBuffSync = 0x3088;
// The three cards of the 勇气鼓舞 dialog (the layer TK_NodeNanMan::onAddBuffClick
// opens) advertise their own numbers, read straight off the device with
// tools/frida_ui_text.py:
//   全体攻击+1%  消耗金币 3000   奖励徽章:100
//   全体攻击+5%  消耗钻石 98     奖励徽章:1000
//   全体攻击+30% 消耗钻石 980    奖励徽章:10000
// so the server charges exactly that and pays the 徽章 on top (currency 3, which
// GrantRewards/role.badge already models). `percent` is what the panel prints as
// 全体加攻+%d%% and what OnNanmFight multiplies the damage with; `currency` is a
// kmCurrency_Type (2 = 金币, 1 = 钻石), the same numbering cs_shop_buy uses.
struct NanmBuffTier {
  uint16_t percent;
  uint8_t currency;
  uint32_t price;
  uint32_t badge;  // 徽章 paid on top of the buff
};
inline constexpr std::array<NanmBuffTier, 3> kNanmBuffTiers = {{
    {1, kCurrencyGold, 3000, 100},
    {5, kCurrencyDiamond, 98, 1000},
    {30, kCurrencyDiamond, 980, 10000},
}};
// Status bytes of 0x3076. **1 is success**: TK_EventManager::sc_nanm_buff
// @0x1c69b0c only stores the buff flag (data+0x4a = 1, which is what flips the
// panel's 未鼓舞 to 已鼓舞) when the second byte is 1, and
// TK_NodeNanMan::sc_nanm_buff then takes the 0x1de66d4 branch that closes the
// pending dialog (node+0x2f8) and bumps data+0x4c. 2 and 3 are the two
// "cannot buff" texts.
inline constexpr uint8_t kNanmBuffOk = 1;
inline constexpr uint8_t kNanmBuffLowerTier = 2;
inline constexpr uint8_t kNanmBuffNoMoney = 3;
// cs_nanm_last_info is answered with one of these instead of request+1: the
// client dispatch keys on the frame cmd and subscribes to both, see
// TK_NodeHuLaoPreReport::onServerMsgRecv.
inline constexpr uint16_t kScNanmLastInfoIgnore = 0x307C;  // no record yet
inline constexpr uint16_t kScNanmLastInfoWin = 0x307D;     // record + ranking
// 当前排名 line. TK_EventManager::sc_nanm_rank_sync @0x1c6a354 reads a single
// u16 into TK_RoleData+0x60 and TK_NodeNanMan::sc_nanm_rank_sync @0x1de68fc
// re-renders the label from it. 0x3082 is NOT this line: that handler
// (TK_NodeNanMan::sc_nanm_cur_info @0x1de6184) calls TK_Message::removeALLMessage
// and then builds TK_NodeHuLaoPreReport, i.e. it tears the panel down and shows
// the 战报 window - pushing it was what made the panel unreachable.
// Season damage snapshot. TK_EventManager::sc_nanm_init_state @0x1c6967c reads
//   u64 -> data+0x50  (damage already taken off the shared pool; the HP bar)
//   u64 -> data+0x58  (this role's 累计伤害)
//   u32 -> data+0x60  then u32 -> data+0x64 (the "boss already killed" flag)
// The panel renders 累计伤害 in onResetWnd from +0x58 (0x1de85e0), i.e. only when
// the layer is built, while the HP bar is re-rendered live by sc_nanm_hp_sync
// (0x1de6b04). Without this frame +0x58 stays 0 and the panel says 累计伤害:0
// even though the bar and the 战报 show the real number.
inline constexpr uint16_t kScNanmInitState = 0x3073;
inline constexpr uint16_t kScNanmRankSync = 0x308B;        // 当前排名 line
inline constexpr uint16_t kScNanmGetReward = 0x30A5;       // reward icons

// The world boss is one fixed encounter for M6. These values are shared by
// sc_nanm_open, sc_nanm_fight and sc_nanm_last_info_win so the panel, the health
// bars and the 战报 agree.
inline constexpr uint32_t kNanmBossTypeId = 5020;  // 妙蛙种子, present in xml/general
inline constexpr uint16_t kNanmBossLevel = 10;
// The HP pool is a multiple of the same-level spirit's table HP, because a
// world boss is a shared target rather than a single duel: 妙蛙种子 has
// gerHpMax 986, so level 10 is 1,695 and the pool is 12 * 1,695 = 20,340.
// One challenge deals ~1,000, so one role needs about twenty fights and the
// panel's percentage stays meaningful across a 60 minute season.
inline constexpr uint32_t kNanmBossHpScale = 12;
// Per-challenge pay-out: one gold per this much damage, and only while the
// season pool still has HP. A level-1 spirit deals ~1,000 per challenge, so one
// fight pays ~100 gold (a 樱桃果 in the item shop costs 500) and a whole season
// is capped at 20,340 / 10 = 2,034 gold on top of the 5,000 claim reward.
inline constexpr uint32_t kNanmGoldPerDamage = 10;
// Used only when xml/general has no row for kNanmBossTypeId.
inline constexpr uint64_t kNanmBossMaxHpFallback = 20000;
inline constexpr uint32_t kNanmDurationSec = 3600;

// Claimed once per session lifetime when the 领奖 reply comes back: the client's
// status codes for "already claimed" are only known by text id, so the server
// stays idempotent instead of guessing a code.
inline constexpr int64_t kNanmRewardGold = 5000;

inline constexpr uint32_t kStarterTypeId = 5020;      // 妙蛙种子
// PM_LayerSelectMonster::init @0x018e836c seeds the starter picker default
// (+0x460) from PM_TrainerData::getSpecailID: 1001 water 5100 (0x13ec),
// 1002 fire 5120 (0x1400), 1003 grass 5020 (0x139c), 1004 electric 5130
// (0x140a). 0/unknown keeps the generic starter.
inline uint16_t DefaultStarterTypeIdForTrainerSpecial(uint16_t special_id) {
  switch (special_id) {
    case 1001: return 5100;
    case 1002: return 5120;
    case 1003: return 5020;
    case 1004: return 5130;
    default: return static_cast<uint16_t>(kStarterTypeId);
  }
}
inline constexpr uint32_t kExpPotionItemId = 32128;   // 经验果
inline constexpr uint32_t kExpPotionValue = 500;
// 7级眩晕宝石: Type 65 / SType 1 / Star 5 in xml/item (3105 is the Star 1 one).
// PM_NodeFormationTeamEffect::onResetWnd collects the Star of every item equipped
// at position 33 whose template SType is 1, keeps the highest
// formation_effect.stypeneed1 (4 for 阵型 1) of them and sums them into 有效星级,
// so the gem's Star is exactly what the team screen shows. A 5-star gem turns the
// old 有效星级:1 into 5 with a single fielded spirit.
inline constexpr uint32_t kFormationGemItemId = 3503;
// The two currency items of `xml/item/item`: chapter rewards hand out 20007
// (金币) and 20008 (钻石) as role fields, not as bag stacks.
// Resetting a dungeon's daily attempts has no client-side price table (only the
// `resetTimes` counter is sent), so this MVP charges a flat 1000 金币. Revisit
// once the real confirmation dialog text is read off the device.
inline constexpr int64_t kDungeonResetCost = 1000;
inline constexpr uint32_t kGoldItemId = 20007;
inline constexpr uint32_t kDiamondItemId = 20008;
inline constexpr uint8_t kFormationGemPos = 33;
inline constexpr uint16_t kEnergyCap = 120;
// One diamond refill tops the bar up by a full tank. role_buyenergy only prices
// the refill (times -> gold), it does not say how much energy one buys.
inline constexpr uint16_t kEnergyPerBuy = 120;
// One energy point per six minutes, online or off: the tick and the login path
// both call World::RegenerateEnergy, which divides the elapsed wall time by this.
inline constexpr int64_t kEnergyRegenSeconds = 360;
inline constexpr uint64_t kTicksPerAutosave = 20;            // 1 s

class World {
 public:
  World(const Catalog* catalog, Repository* repository);
  ~World();

  void Start();
  void Stop();

  // Blocks the calling IO thread until the tick thread produced the response.
  // `reply` is false for commands we deliberately leave unanswered: several
  // loading-time handlers dereference objects built from the reply, so a
  // half-implemented answer is worse than silence (see ShouldAnswer).
  std::vector<uint8_t> Submit(uint64_t session_id, uint16_t cmd, std::span<const uint8_t> payload,
                              bool* ok, bool* reply = nullptr);

  // Frames queued by a handler that must follow the normal reply on the same
  // socket (the client waits for a few server-initiated `sc_*` messages that
  // have no matching `cs_*`). The IO thread drains and writes them after the
  // reply so the wire order matches the real server.
  std::vector<Frame> TakePushes(uint64_t session_id);
  // Frames that must be written *before* the reply to the command currently
  // being handled: 0x3a24 creates PM_LayerDragonMain synchronously, so the
  // five-island 0x3a12 snapshot for that panel has to arrive first.
  std::vector<Frame> TakePrePushes(uint64_t session_id);

  // Frames that have to leave on the server's own clock. TakePushes only reaches
  // the wire when the client sends the next request, which is fine for everything
  // the client then asks about - but the 飞机 war map is not one of those: once a
  // plane sits on a mine the client sends nothing at all, and PM_LayerKarosMain's
  // 资源 bar is summed from the mine rows the manager already holds
  // (PM_LayerKarosMain::tikctime -> PM_Carlos_Mine::getAGas), so the bar only moves
  // if 0x39EC is pushed. The IO thread installs a writer that goes through the same
  // per-session lock as its replies, so a timed frame never splits another frame.
  // The writer returns false once the socket is gone; the session then stops
  // receiving timed frames.
  using TimedPushWriter = std::function<bool(const std::vector<uint8_t>& frame)>;
  void AttachTimedPush(uint64_t session_id, TimedPushWriter writer);

  void OpenSession(uint64_t session_id, std::string peer);
  void CloseSession(uint64_t session_id);

 private:
  struct Request {
    uint64_t session_id = 0;
    uint16_t cmd = 0;
    std::vector<uint8_t> payload;
    std::vector<uint8_t> response;
    bool ok = false;
    bool reply = true;
    bool done = false;
  };

  // Commands whose reply layout is not implemented yet. Answering them with a
  // stub makes the shipped client build half-empty objects and crash (e.g.
  // TK_MailsOperator::sort on a null mail); staying silent keeps it alive.
  static bool ShouldAnswer(uint16_t cmd);

  void TickLoop();
  void HandleRequest(Request* request);
  void HandleCommand(SessionState* session, uint16_t cmd, SerBuffer* in, SerBuffer* out);

  // Command handlers.
  void OnVersion(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnAccountHeart(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnLogin(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRoleNameCheck(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnAccountCreate(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRoleSelectGer(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHistGetList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRoleInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 110 联系GM: open probe and persisted feedback submission.
  void OnRoleSuggestOpen(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRoleSuggest(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRoleBuyEnergy(SessionState* session, SerBuffer* in, SerBuffer* out);
  // B2 活动中心/日常 local stub replies; see the command block above.
  void OnActivityGetList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnActivityInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnActivitySignEmperorInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnIdolkingInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnStoneInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerParkTime(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnQuestionnaireInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTvcardInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTvcardSelect(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRoleBuyCoinValue(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRoleMultiBuyEnergy(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRoleGetEnergy(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnActivityEnergy(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 精灵资质预览: echoes the requested spirit uid and lists the attribute rows the
  // 资质 level grants (see M18_GROWTH.md §4.2).
  void OnGerIntelligencePreview(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 提升资质: spends the material item + the sacrificed spirit and raises the
  // target's 资质 level.
  void OnGerUpIntelligence(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 觉醒: unlock slot, paid recast, pick a candidate, cancel a pending recast.
  void OnAwakeGer(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 天赋树 (M46i).
  void OnTalentGetInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTalentStudy(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTalentUndo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTalentCooldown(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTalentStudyBuy(SessionState* session, SerBuffer* out);
  void PushTalentRestPoint(SessionState* session, bool pre_push = false);
  // 奖章 (M46g).
  void OnMedalInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMedalHandbook(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMedalGetList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMedalGet(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMedalBattleGrant(SessionState* session, SerBuffer* in, SerBuffer* out);
  void RecordBattleDamage(SessionState* session, uint64_t damage);
  void OnMedalPsionics(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMedalActive(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMedalWear(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMedalTrans(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMedalUp(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMedalBreak(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMedalDestroy(SessionState* session, SerBuffer* in, SerBuffer* out);
  void WriteMedalInfo(const Role& role, const Medal& medal, SerBuffer* out);
  void WriteMedalList(const Role& role, SerBuffer* out);
  void PushMedalAdd(SessionState* session, const std::vector<Medal>& added);
  void OnAwakeRecastGer(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnAwakeExchangeSkill(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnAwakeCancelSkill(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 转生: the 训练师RANK panel's conditions (0x27b7 -> 0x27b8) and its confirm
  // button (0x27b5 -> 0x27b6).
  void OnRoleCanTransmigration(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRoleDoTransmigration(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerEat(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerUpRank(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerSecondUpRank(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerSecondTransmigration(SessionState* session, SerBuffer* in,
                                 SerBuffer* out);
  void OnGerBatchUpRank(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerPinkGerUpRank(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerPinkGerBranchUpRank(SessionState* session, SerBuffer* in,
                                SerBuffer* out);
  void OnGer2Exchange(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerCrystalInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerCrystalUpLevel(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerCrystalUpRank(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnSoulEquipExtraZAttr(SessionState* session, SerBuffer* in,
                             SerBuffer* out);
  void OnTrSpecialInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTrSpecialSelect(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTrSpecialClear(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMirageGerList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMirageStandup(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMirageUnload(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMirageMovePos(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTrainerProfInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTrainerProfUpLevel(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTrainerBattleInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTrainerBattleUpLevel(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTrainerBattleUnlock(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerPosList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerStandup(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerMovePos(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerUnload(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerSetIcon(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerBuyTag(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerSetTag(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerChangeTag(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerSavedTag(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerSkinList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerSkinSelect(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 精灵特训 (M54 A3 切片 15, PM_SpecialTrainingManager 0x5BCD..0x5BD6).
  void OnSpecialTrainingInfo(SessionState* session, SerBuffer* in,
                             SerBuffer* out);
  void OnSpecialTrainingRefresh(SessionState* session, SerBuffer* in,
                                SerBuffer* out);
  void OnSpecialTrainingFight(SessionState* session, SerBuffer* in,
                              SerBuffer* out);
  void OnSpecialTrainingStudy(SessionState* session, SerBuffer* in,
                              SerBuffer* out);
  void OnSpecialTrainingRetrieve(SessionState* session, SerBuffer* in,
                                 SerBuffer* out);
  bool IsSpecialTrainingGerEligible(const Ger& ger) const;
  bool EnsureSpecialTrainingRoster(Role* role, int64_t now);
  void RollSpecialTrainingRoom(Role* role,
                               const SpecialTrainingRoomProto& room);
  uint32_t SpecialTrainingTotal(const Role& role, int64_t ger_id,
                                uint8_t room_id) const;
  uint8_t SpecialTrainingPrereqRoom(uint8_t room_id) const;
  void WriteSpecialTrainingInfo(Role* role, const Ger& ger, SerBuffer* out);
  // 双打联赛 (M54 A3 切片 16, PM_DoubleBattleManager 0x52DB..0x52EA and the
  // TK_GroupData lineup/team-info entry 0x502A/0x52D3/0x52D8).
  void OnGeneralTeamInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDoubleMatchLineup(SessionState* session, SerBuffer* in,
                           SerBuffer* out);
  void OnDoubleMatchUpdateLineup(SessionState* session, SerBuffer* in,
                                 SerBuffer* out);
  void OnDoubleMatchSign(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDoubleMatchCancel(SessionState* session, SerBuffer* in,
                           SerBuffer* out);
  void OnDoubleMatchTimesBuy(SessionState* session, SerBuffer* in,
                             SerBuffer* out);
  void OnDoubleMatchRoleInfo(SessionState* session, SerBuffer* in,
                             SerBuffer* out);
  void OnDoubleMatchRankInfo(SessionState* session, SerBuffer* in,
                             SerBuffer* out);
  void OnDoubleMatchRecordList(SessionState* session, SerBuffer* in,
                               SerBuffer* out);
  void OnDoubleMatchReplay(SessionState* session, SerBuffer* in,
                           SerBuffer* out);
  // 赏金/史诗副本 (M54 A3 切片 17, PM_BountyManager 0x3BC7..0x3BD4).
  void OnBountySelfInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBountyChallenge(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBountyBuyTimes(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBountyBuyGetReward(SessionState* session, SerBuffer* in,
                            SerBuffer* out);
  void OnBountyGetUnlock(SessionState* session, SerBuffer* in, SerBuffer* out);
  bool EnsureBountyCycle(Role* role, int64_t now);
  bool EnsureDoubleBattlePeriod(Role* role, int64_t now);
  bool EnsureDoubleBattleLineup(Role* role);
  void WriteDoubleBattleRoleRow(const Role& role, uint32_t rank_num,
                                uint32_t score_change, SerBuffer* out) const;
  void WriteDoubleBattleLineupPayload(Role* role, uint8_t status,
                                      SerBuffer* out);
  // Writes the sc_ger_pos_list payload (0x28AC) for the role's current team.
  void WriteGerPosListPayload(const Role* role, SerBuffer* out);
  // Pushes sc_ger_pos_list after the team roster changes so the client clears
  // slots that pointed at removed spirits before redrawing the formation.
  void PushGerPosList(SessionState* session, bool pre_push = false);
  void OnGerDetail(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnAlphaGerBagList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnAlphaGerAttr(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnAlphaGerUpFight(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnAlphaGerDownFight(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnAlphaGerUpEnormousExp(SessionState* session, SerBuffer* in,
                               SerBuffer* out);
  void OnAlphaEquipBagList(SessionState* session, SerBuffer* in,
                           SerBuffer* out);
  void OnAlphaEquipInlayDiamond(SessionState* session, SerBuffer* in,
                                SerBuffer* out);
  void OnAlphaEquipDiamondReinforceCost(SessionState* session, SerBuffer* in,
                                        SerBuffer* out);
  void OnAlphaEquipReinforceDiamond(SessionState* session, SerBuffer* in,
                                    SerBuffer* out);
  void OnAlphaEquipAlphaRank(SessionState* session, SerBuffer* in,
                             SerBuffer* out);
  void OnAlphaEquipAlphaRankUp(SessionState* session, SerBuffer* in,
                               SerBuffer* out);
  void OnAlphaEquipUpEquip(SessionState* session, SerBuffer* in,
                           SerBuffer* out);
  void OnAlphaEquipDownEquip(SessionState* session, SerBuffer* in,
                             SerBuffer* out);
  void OnAlphaEquipSpirit(SessionState* session, SerBuffer* in,
                          SerBuffer* out);
  void OnGerLieuPosList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerLieuInfoList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFormationEffect(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBattleProgress(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBattleInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBattleChallenge(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBattleStarReward(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBattleObtainBossReward(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBattleResetDungeon(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBattleElite(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBattleEliteGet(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBattleEliteRefresh(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBattleDungeonRaids(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRoleGetGuideState(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRoleLogGuideState(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRoleSetGuideState(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPvpGetList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPvpFight(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPvpGetFirstEightReplays(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPvpEightReplay(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPvpFreeFight(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPvpGetFreeFightLevel(SessionState* session, SerBuffer* in, SerBuffer* out);
  // The 0x2A32 body: real roles of this database first, the fabricated ladder rows
  // filling the rest. Shared by the reply and by the frame the beaten role gets.
  std::vector<uint8_t> PvpListBody(const Role& role);
  // cs_pvp_fight against a real role id (the arena ladder's first slice). Returns
  // false when the id is not a persisted role, so the caller keeps its own error.
  bool FightRealRival(SessionState* session, Role& role, uint32_t target_id,
                      uint16_t target_rank, SerBuffer* out);
  void OnDojangInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDojangFight(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDojangHarvest(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDojangBuy(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnShopBuyNum(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnShopBuy(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnShopRefresh(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnShopEncounter(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnShopSeed(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnShopSetPayType(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnShopFamilyLimitInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnShopFamilyLimitBuy(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRoleNewLimitAll(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnActivityGetPayExtInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBoxShop(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBoxShopInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBoxGetSpiritEquipCount(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBoxFreeInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBoxFreeOpen(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBoxItem(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBoxItemMulti(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OpenBoxItems(SessionState* session, SerBuffer* out, uint32_t item_id,
                    uint32_t count);
  void OnBoxShopBoxDtl(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBoxShopView(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBoxShopRefresh(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBoxShopGet(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBoxFreeGet(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 传奇扭蛋 (PM_TicketInterface): info costs + deterministic ticket draw.
  void OnBoxTicketInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBoxTicketShop(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRateInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRateClass(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRateSearch(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 新签到: 0x4206 draws the current month from the local date + the persisted
  // daily_sign rows, 0x4208 pays today's xml/sign rewards once.
  void OnDSignInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDSignSign(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 补签: charges the day's xml/sign `price` and pays its rewards for any past
  // day of any month the client sends; a second claim answers 3.
  void OnDSignReSign(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 7-day box (0x420C): pays xml/sign's `<senvenreward>` once per completed
  // 7-day streak; a refusal is a bare status byte because 0x420D's parser stops
  // on anything but 1.
  void OnDSignGetSevenReward(SessionState* session, SerBuffer* in, SerBuffer* out);
  // Monthly box (0x420E): one claim per local month, at least
  // kDSignMonthMinDays signed days, paying the month's `<rewardmouth>` items.
  void OnDSignGetMonReward(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 喂养 report (0x4210): one per local day, status-only reply.
  void OnDSignMarkMon(SessionState* session, SerBuffer* in, SerBuffer* out);
  // Lottery pool draw (0x4212 -> 0x4213): consumes the daily free draw and pays
  // one row from xml/sign_lottery for the current pool level.
  void OnDSignDraw(SessionState* session, SerBuffer* in, SerBuffer* out);
  // Slot machine (0x4214 -> 0x4215): request {u32 bet}; response replays 3 reel
  // symbols, ratio_x100 and the chip payout (triple equal pays bet * symbol).
  void OnDSignLaohuji(SessionState* session, SerBuffer* in, SerBuffer* out);
  // Chip exchange (0x4216 -> 0x4217): request {u8 type, u32 amount}; type 1
  // spends diamonds for chips at dtoc, type 2 sells chips for diamonds at ctod.
  void OnDSignConvertChip(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 旧签到 (PM_DailyRewardDataManager): 0x50dd info and 0x50e0 sign.
  void OnSignRewardInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnSignReward(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 查看他人信息 (M35): 0x28B3/0x34D7 answer the 8-slot team compare frame
  // (TK_DataTeamCompare::read), 0x28CA answers PM_RoleCompareDataMgr::Read's
  // trainer/ger/equip crystal payload, and 0x34D9 has an empty body.
  void OnGerViewOther(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerViewOtherDtl(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTeamViewOther(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTeamViewOtherDtl(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 任务: 0x4E87 answers the six lists (main/daily/achievement/union/wor/
  // positive) with each xml/task row's status and progress; 0x4E89 pays one
  // claimable task through GrantRewards and answers the same
  // {type, taskId, status, rewards} frame the reward popup reads.
  void OnTaskGetInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTaskOperate(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 成长主线任务 (M16 slice 6, PM_SevenGrowManager, xml/maintasks): 0x4011 answers
  // the single current row {taskID, finish, state} the 主线任务 card draws, and
  // 0x4013 pays one finished row through GrantRewards (status 1/2/3/4/5 = 成功/
  // 任务不存在/已领取/未完成/未开启) and pushes the next row as 0x4012.
  void OnMaintaskInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMaintaskDraw(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 图鉴收藏: 0x2D59 answers the six boxes' shared progress (1001/2001) plus the
  // four claim flags, 0x2D54 answers one tab's manual units and that tab's two
  // boxes, and 0x2D5B pays one box through xml/pokedex_reward.
  void OnGatherManualInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGatherManualInfoForTag(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGatherManualCollectDraw(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 宝典: 0x5AA1 answers one tab's owned rows out of xml/ger_handbook, 0x5AA7 the
  // 83 collect tasks with their progress, 0x5AAA pays one of them.
  void OnGerBookInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerBookGer(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerBookRank(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerBookTimeLimitInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerBookTimeLimitRank(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerBookRankReward(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerBookLimitRankReward(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerBookAbility(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomeInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomeBuild(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomeGetFriend(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomeUpStage(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomeTaskInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomeTaskOperate(SessionState* session, SerBuffer* in, SerBuffer* out);
  void PushHomeTaskInfo(SessionState* session, const Role& role);
  void OnHomeBountyTaskInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomeCirrusInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomeCirrusFight(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomeCirrusOperate(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomeExchange(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomesteadInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomesteadSeeding(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomesteadHarvest(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomesteadUproot(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 0x4eff 加能量 (a harvest-bonus percent) and 0x4f02 家园日志.
  void OnHomesteadAddEnergy(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomesteadGetLog(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomesteadUnlockMachine(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomesteadFriendInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomesteadFriendLog(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomesteadComposeList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomesteadCompose(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomesteadChangeGer(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomesteadMating(SessionState* session, SerBuffer* in, SerBuffer* out);
  // M53 HomeBoss: info/self/attack/buy_times/get_reward (0x3D55..0x3D60).
  void OnHomeBossInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomeBossSelf(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomeBossAttack(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomeBossBuyTimes(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHomeBossGetReward(SessionState* session, SerBuffer* in, SerBuffer* out);
  // Writes PM_HomeSteadInformation::read: role name, energyTimes, matingTimes,
  // matingCoolSecond, matingAdd, guardian type/uid/quality/level, refresh and
  // skin. Shared by 0x4eee and the friend frame 0x4ef0.
  void WriteHomeInformation(const Role* role, SerBuffer* out);
  // Looks up a live role first, otherwise loads it into `storage` (offline friend).
  Role* ResolveHomeRole(int64_t role_id, std::optional<Role>* storage);
  // Broadcasts a TK_FriendManager sync push to every online session.
  void BroadcastHomesteadSync(uint16_t cmd, SerBuffer& payload);
  // TickLoop: once a planted plot reaches end_sec, clear end_sec (the client's
  // isMature tests for 0) and push 0x4ef9 to the owner's sessions. The same
  // endSecond==0 shape is what get_info / friend_info must write for a ripened
  // row, so reloading a scene also sees it as ready.
  void SettleHomesteadRipe(int64_t now);
  // 龙穴: 0x3A0F answers the sign-up page (challenge count, buy ladder, three
  // boxes), 0x3A11 the war map (islands, aircraft, damage ranking). The write
  // half is 0x3A0D 报名 / 0x3A21 取消报名 / 0x3A1F 买次数 / 0x3A18 打岛 /
  // 0x3A1C 开箱; only the attack and the box pay anything out.
  void OnDragonInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDragonWarBaseInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDragonSign(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDragonUnrequest(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDragonBuy(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDragonAttack(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDragonOpenBox(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 0x3a1a 激活岛屿 -> 0x3a1b: `u32 targID`, answered with the current island
  // row. 0x3a25 角色详情 -> 0x3a26 and 0x3a29 岛屿详情 -> 0x3a2a are client-side
  // stubs, so the replies are empty.
  void OnDragonSelf(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 0x3a14 飞行 / 0x3a16 停止 / 0x3a2b 聊天 / 0x3a2c 拉历史聊天。
  void OnDragonMove(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDragonMoveStop(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDragonTalk(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDragonGetTalk(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 0x3a12/0x3a13/0x3a2f 共用的一行飞机行（PM_Carlos_Player 的完整 row，收尾带
  // u16 属性表计数 0）。`now` 会先把到点的 hop 落地，再按飞行起终点写行。
  void WriteDragonPlaneRow(SerBuffer* out, Role& role, uint32_t now);
  DragonPlaneState& DragonPlane(const Role& role);
  bool DragonArriveIfDue(Role* role, uint32_t now);
  void OnFamilyInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyRequestList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyGetMemberPower(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyImpeachList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyKick(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyChangeNotice(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyChangeMemberPower(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyOwnerImpeach(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyChangeSlogan(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyGetLogList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilySearchByName(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyAgreeJoin(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyRefuseJoin(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyCancelJoin(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyInviteRequest(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyCreate(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyCreateConsume(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyGetList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyRequestJoin(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyLeave(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 膜拜钻石兽 (404, schema v49): sc_family_worship_info 0x343e,
  // sc_family_worship_limit 0x3443, cs_family_worship 0x343a and
  // cs_family_worship_fight 0x343c all run through these helpers.
  void OnFamilyWorshipInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyWorshipLimit(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyWorship(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyWorshipFight(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFamilyMemberList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTalkWorld(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTalkRecentList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFriendGetList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFriendGetAddList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFriendExplore(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTitlebossDiscountTicketInfo(SessionState* session, SerBuffer* in,
                                     SerBuffer* out);
  void OnPunchInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFriendSendEnergy(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFriendGiveEnergy(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFriendSendAllEnergy(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFriendGiveAllEnergy(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 飞机赛季排行榜 (0x3a01 -> 0x3a02). The board is the `karos` rows ordered by
  // cumulative damage; the last row of every frame is always the caller itself,
  // even when it has not signed up yet (rank 0).
  void OnKarosRankList(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 好友列表的一行（PM_FriendRow 的 22 个字段，读序来自 parseFriend @0x1d722a8）。
  void WriteFriendRow(const Repository::ArenaRival& friend_role,
                      const Repository::FriendEnergy& state, SerBuffer* out);
  // 好友搜索的一行（parseExploreFriend 的 10 个字段，canAdd=0：本服其它 role 都已是好友）。
  void WriteExploreFriendRow(const Repository::ArenaRival& friend_role,
                             uint8_t can_add, SerBuffer* out);
  // 领取窗口：把 pending 的角色一次结清，返回实际领到的条数（回包和推送共用）。
  std::vector<uint32_t> ClaimFriendEnergy(Role& role, int64_t day,
                                          const std::vector<uint32_t>& role_ids,
                                          bool all);
  // The live session of a role, or nullptr when it is offline. Callers must
  // already hold mutex_ (every handler does), because it walks sessions_ and the
  // result is only good until the next CloseSession.
  SessionState* SessionForRole(int64_t role_id);
  void OnKarosInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosSign(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosAttack(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosUnrequest(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosWarBaseInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosSelf(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosPlaneUplevel(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosPlaneSelect(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosPlaneChange(SessionState* session, SerBuffer* in, SerBuffer* out);
  void PushKarosPlaneState(SessionState* session, Role& role, uint32_t now);
  void OnPlaneEquipInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPlaneItemEquip(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDailyGetList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDailyDraw(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnZEquipAdvance(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnZEquipRefineAttr(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnZEquipRefine(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnZEquipConfirmAttr(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnFormationEquipRefineAttr(SessionState* session, SerBuffer* in,
                                  SerBuffer* out);
  void OnFormationEquipRefine(SessionState* session, SerBuffer* in,
                              SerBuffer* out);
  void OnFormationEquipConfirmAttr(SessionState* session, SerBuffer* in,
                                   SerBuffer* out);
  void OnExclueEquipFlag(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnExclueEquipLevelUp(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPlaneEquip(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPlaneDownEquip(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPlaneEquipComposeBatch(SessionState* session, SerBuffer* in, SerBuffer* out);
  void WritePlaneEquipInfo(const Role& role, SerBuffer* out);
  void OnKarosUsePlaneSkill(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosBuy(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosOwnMine(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosMove(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosMoveStop(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosMineDetail(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosRoleDtl(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosReplay(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosTalk(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosGetTalk(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosGetRank(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosReborn(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnKarosSeasonInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  // Lands the plane when its flight is due. Both cs_carlos_mine_detail (the client's
  // own arrival signal) and cs_carlos_ownMine (the 抢夺 panel's poll) call it, and it
  // is idempotent: `at_mine` is only set once per flight.
  bool KarosArriveIfDue(Role* role, uint32_t now);
  // The war layer only moves a sprite it already has when sc_carlos_update 0x39ec
  // is what it reads, and only myPlayer (0x39e5) is the truth PM_NodeResoucePoint
  // compares against, so a move re-sends both.
  KarosPlaneState& KarosPlane(const Role& role);
  void PushKarosSelf(SessionState* session);
  void PushKarosUpdate(SessionState* session);
  // The full 0x39EC body: my plane plus every mine row. 0x39ec replaces both of
  // PM_KarosManager's row arrays instead of patching them, so a caller can never
  // send a subset (see the definition).
  std::vector<uint8_t> KarosUpdateBody(Role& role, uint32_t now);
  // Called from the tick loop once a second: re-announces every collecting mine
  // (0x39EC) so the war map's 资源 bar and collection ring follow the server clock
  // without the client asking, and drops a capture whose 60 s window is over.
  void PushKarosCollectionTick();
  void OnDragonActive(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDragonRoleDtl(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDragonIslandDetail(SessionState* session, SerBuffer* in, SerBuffer* out);
  // Shared island state (schema v32). Loaded once, then kept in step with
  // dragon_island; `nullptr` means the targID is not one of the war map's islands.
  Repository::DragonIslandPool* DragonIslandAt(uint32_t targ_id);
  // Rolling war deadline: refreshed to now + kDragonWarWindowSeconds when it is
  // missing or already past, so endTime - serverTime stays in the client's active
  // window (< 2401s) all day and broadcasts keep the same value until refresh.
  uint32_t DragonWarEnd(int64_t now);
  // 公会 storage (schema v33), loaded on first use like the island pools. The
  // guild rows are world state, so they live here and not in Role; the role only
  // carries `guild_id`.
  void LoadGuildsIfNeeded();
  Guild* GuildOf(const Role& role);
  Guild* GuildById(int64_t guild_id);
  Guild* GuildByName(const std::string& name);
  // Adds `role` to `guild` (title 1 for the owner), persists both the member row
  // and the role's new guild_id, and marks the guild as the role's own.
  bool JoinGuild(Guild& guild, Role& role, uint8_t title);
  // Writes the full PM_FamilyInfo::update row (`u8 noUnion` is the caller's job).
  // `guild == nullptr` writes the empty row the no-union probe expects.
  void WriteFamilyInfo(const Guild* guild, SerBuffer* out);
  void WriteGuildMemberRow(const Guild& guild, const GuildMember& member, SerBuffer* out);
  void WriteGuildSummaryRow(const Guild& guild, bool is_request, SerBuffer* out);
  // 飞机 (schema v34): the daily rollover plus the plane's own counters. `mine`
  // 0 = no mine held; a stale `mine_until` clears it on read. Mine ids come from
  // xml/mineresource through Catalog (Catalog::FindKarosMine).
  // 0x3a13: the war map's aircraft list + the 攻打/伤害 counters under it.
  void PushDragonWarUpdate(SessionState* session, Role& role);
  // 聊天。`TalkListBody` 是 0x3140 历史回包的整帧（频道 + 整个环）；广播只带
  // **新行**（`talk_outbox_`），因为客户端的 `sc_talk_recent_list` 是纯追加，重复
  // 发整环会让原面板出现重复行。`PushTalkList` 只记待发行，调用方必须已经持有
  // mutex_（handler 本来就在锁里）。
  [[nodiscard]] std::vector<uint8_t> TalkListBody(uint8_t channel) const;
  [[nodiscard]] std::vector<uint8_t> TalkRowsBody(
      uint8_t channel, const std::deque<TalkMessage>& rows) const;
  void PushTalkList(uint8_t channel);
  // TickLoop 里把上面攒下的新行发出去：有 timed writer 的直接写（<100 ms，见
  // TickLoop），其余走 QueuePush，等客户端下一次请求带走。真正写帧在锁外。
  void FlushTalkBroadcast();
  // 0x3a2f: one aircraft row (the caller), optionally one island row, plus the
  // 大boss deadline and the role's counters. `island == nullptr` sends no island
  // row (used by a move stop, which changes only the plane).
  void PushDragonUpdate(const SessionState& session, Role& role, uint32_t targ_id,
                        const Repository::DragonIslandPool* island,
                        uint32_t big_boss_end);
  // 0x3a2f to every logged-in session so the shared pool is visible to the whole
  // war map, not only to the attacker.
  void BroadcastDragonIslandUpdate(uint32_t targ_id,
                                   const Repository::DragonIslandPool& island,
                                   uint32_t big_boss_end);
  void OnGerBookTask(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerBookCommitTask(SessionState* session, SerBuffer* in, SerBuffer* out);
  // 0x2D57 sc_gather_manual_update for the listed boxes (empty `boxes` = the two
  // shared ones). Gated on the session having asked for 0x2D5A, because the frame
  // merges into the manager's list and there is nothing to merge into before it.
  void PushPokedexUpdate(SessionState* session, const std::vector<uint32_t>& boxes);
  void OnMailUnreadNum(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMailInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMailDrawReward(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMailDrawAll(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMailDelete(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMailGrant(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemBag(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemEquip(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemDownEquip(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemUpEquip(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemAutoUpEquip(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemXGet(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDiamondCombine(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnDiamondBatchCombine(SessionState* session, SerBuffer* in,
                             SerBuffer* out);
  void OnItemReinforce(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemMaxReinforce(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemEnchant(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemUpStar(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemUpRank(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemUpRankPink(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemPftUpRank(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemDownRank(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemLegendUpRank(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemStoneUpRank(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemEat(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnStoneEat(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemGodForge(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemMakeLegend(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemStoneLegend(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemAutoMaxReinforceForGer(SessionState* session, SerBuffer* in,
                                    SerBuffer* out);
  void OnItemUse(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemSell(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemDecompose(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemDecomposeByMoney(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemDecomposeAgain(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemDecomposeByMoneyCost(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnItemDecomposeAgainCost(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnCombineDo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnCombineInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnCombineMegaInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnCombineDoMega(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnCombineDecomposeBirds(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnCombineEvolution(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerSell(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerMirrorInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerMirrorConvert(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnGerMirrorCommit(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnHeartbeat(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnBattleReplay(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnNanmOpen(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnNanmFight(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnNanmLastInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnNanmGetReward(SessionState* session, SerBuffer* in, SerBuffer* out);
  // cs_nanm_buff (0x3075): 勇气鼓舞. Charges the tier's currency, raises
  // Role::nanm_buff_percent and answers 0x3076, then pushes 0x3088 so the panel
  // can redraw 全体加攻 without reopening.
  void OnNanmBuff(SessionState* session, SerBuffer* in, SerBuffer* out);
  // B3 handlers: loading-time panels whose requests used to hit the generated
  // zeroed stubs. Each writes the real reply shape (see kCmd* comments).
  void OnGatherGetList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPkqBookBitFlag(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPkqBookSetBitFlag(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMaintaskBitFlag(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnMaintaskSetBitFlag(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRace2KnockoutFighter(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRace2OpenClose(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRace2Info(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnRace2GetFightRec(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTrumpetRecentList(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTrainerRearInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTrainerRearBrief(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTrainerRearInsert(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTrainerRearMature(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnTrainerRearAccelerate(SessionState* session, SerBuffer* in,
                               SerBuffer* out);
  void OnBalanceTrainerInfo(SessionState* session, SerBuffer* in,
                            SerBuffer* out);
  void OnBalanceTrainerLevelup(SessionState* session, SerBuffer* in,
                               SerBuffer* out);
  void OnPetRaiseInfo(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPetRaiseGetPet(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPetRaiseFree(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPetRaiseFeed(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPetRaiseUpgradeInfo(SessionState* session, SerBuffer* in,
                             SerBuffer* out);
  void OnPetRaiseUpgrade(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPetRaiseAllPet(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPetRaisePetMaster(SessionState* session, SerBuffer* in,
                           SerBuffer* out);
  void OnPetRaiseMyPet(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPetRaiseRank(SessionState* session, SerBuffer* in, SerBuffer* out);
  void OnPetRaiseAdventure(SessionState* session, SerBuffer* in,
                           SerBuffer* out);
  void OnPetRaiseAdventureAward(SessionState* session, SerBuffer* in,
                                SerBuffer* out);
  void OnPetRaiseEndReward(SessionState* session, SerBuffer* in,
                           SerBuffer* out);
  void OnPetRaiseUnlockScene(SessionState* session, SerBuffer* in,
                             SerBuffer* out);
  void OnPetRaiseReplace(SessionState* session, SerBuffer* in, SerBuffer* out);
  // The season's HP pool. A season row may pin it (`max_hp != 0`); otherwise it
  // is `MakeActor(boss, level).max_hp * kNanmBossHpScale`, i.e. derived from
  // xml/general instead of a magic number. The panel bar, the fight frame and
  // the accumulated-damage cap all read this one function.
  uint64_t NanmMaxHp() const;
  // Total damage every role dealt to the current boss, capped at the pool.
  uint64_t NanmTakenDamage() const;
  // Pushes sc_nanm_init_state (+0x50/+0x58) and sc_nanm_hp_sync so the panel's
  // HP bar and 累计伤害 line agree with the season board.
  void PushNanmDamageState(SessionState* session);

  // Normal chapter that opens the 道馆 chain: xml/dojangchapter's
  // `unlockchapterid` has to be fully cleared (World::ChapterCompleted). Returns
  // false when the table names a chapter the stage list does not have.
  [[nodiscard]] bool DojangFeatureOpen(const Role* role) const;
  // State of one dojang chapter for this role, walking the table in order: 3 when
  // the role beat it, 2 when it is the next one on the chain (the first needs
  // DojangFeatureOpen), 1 otherwise. 0 when the id is not in the table.
  [[nodiscard]] uint8_t DojangChapterState(const Role* role, uint32_t chapter_id) const;
  // The 馆长's spirit, weakened (kDojangBossWeakening) and fought at `level`.
  [[nodiscard]] BattleActor DojangBossActor(const DojangChapterProto& chapter,
                                           uint16_t level) const;

  Role* RoleOf(SessionState* session);
  // A socket that skips cs_account_login (the forced loading scene does) has no
  // role, so every role-based reply degrades to the one-byte error stub. Bind
  // the first persisted role so a fresh socket can load real data.
  void EnsureRoleBound(SessionState* session);
  void QueuePush(uint64_t session_id, uint16_t cmd, std::vector<uint8_t> payload);
  // Frames that must reach the client *before* the reply to the command being
  // handled. The airport's 0x3a23 -> 0x3a24 path is the first user: 0x3a24
  // synchronously creates PM_LayerDragonMain, and the panel reads the island
  // map inside the constructor, so the 0x3a12 snapshot has to be parsed first.
  void QueuePrePush(uint64_t session_id, uint16_t cmd, std::vector<uint8_t> payload);
  void QueueStatePush(uint64_t session_id, uint16_t cmd,
                      std::vector<uint8_t> payload, bool pre_push);
  // Queues 0x277D (金币 + 徽章) and 0x277F (钻石) for the session's role. Every
  // handler that spends or pays 金币/钻石 calls this right before returning, so
  // the top bar follows the numbers without waiting for the next cs_role_info.
  // pre_push=true sends the frames ahead of the reply, so a reply handler that
  // immediately redraws its panel (M27 gacha) renders the new numbers.
  void PushCurrency(SessionState* session, bool pre_push = false);
  void PushWalletCurrency(SessionState* session, uint8_t money_type, bool pre_push = false);
  // Queues 0x27B3 sc_role_update_ticket with the role's 点券 wallet.
  void PushTicket(SessionState* session, bool pre_push = false);
  // Queues 0x2782 (体力 + 下一点体力到达的绝对时间) so the top bar's energy
  // counter and its countdown follow a spent or bought refill immediately.
  void PushEnergy(SessionState* session, bool pre_push = false);
  void WriteRoleSummary(const Role& role, SerBuffer* out);
  // Full 62-field snapshot matching TK_RoleData::sc_role_info.
  void WriteRoleSnapshot(const Role& role, SerBuffer* out);
  // 31-field spirit record matching GerData::copyData.
  void WriteGerSnapshot(const Role& role, const Ger& ger, SerBuffer* out);
  // 8-star alpha-spirit record for TK_GerManager::sc_alphaGer_bagList
  // (u64 uid + GerData::copyAlphaData with param_2=true).
  void WriteGerAlphaSnapshot(const Role& role, const Ger& ger, SerBuffer* out);
  // The copyAlphaData body after the u64 uid (shared by bagList and 0x48B0).
  void WriteGerAlphaData(const Role& role, const Ger& ger, SerBuffer* out);
  // Alpha online-attribute rows shared by copyAlphaData and cs_alphaGer_attr:
  // u16 count followed by (u16 serverAttr, u64 value) pairs.
  void WriteGerAlphaAttrs(const Role& role, const Ger& ger, SerBuffer* out);
  // 查看他人信息 (M35): resolve a live or persisted target role, then write the
  // two compare payloads shared by the view-other commands.
  Role* ResolveViewRole(SessionState* session, uint32_t role_id,
                        std::optional<Role>* storage);
  void WriteTeamCompare(const Role* target, uint32_t requested_id, SerBuffer* out);
  void WriteRoleCompareDetail(const Role* target, uint32_t requested_id,
                              SerBuffer* out);
  // 15-field item record matching ItemData::ReadFromItemSteam(buf, b=1).
  void WriteItemRecord(uint64_t uid, const ItemStack& stack, uint16_t level,
                       uint8_t rank, uint8_t enchant_type, uint8_t enchant_level,
                       uint16_t up_star, uint8_t legend_level, uint32_t exp,
                       uint32_t rank_over_tim, SerBuffer* out,
                       const Role* role = nullptr);
  // Effective four Z-crystal attributes (slots 1..4): persisted overrides
  // win over the deterministic default derived from item id / star / slot.
  std::array<ZEquipAttr, kZEquipAttrSlots> EffectiveZEquipAttrs(
      const Role* role, uint32_t item_id) const;
  // Effective formation-gem attributes (slot 1..Star), using persisted
  // overrides first and otherwise deterministic rolls from the configured
  // xml/formation/formation_slot + formation_poor pools.
  std::vector<FormationEquipAttr> EffectiveFormationEquipAttrs(
      const Role* role, uint32_t item_id) const;
  // Aggregate of every equipped Type 115..118 soul-equipment word row on the
  // trainer's 111..114 slots, summed by server attribute id (slot field 0).
  std::vector<ZEquipAttr> EffectiveSoulEquipExtraAttrs(
      const Role& role) const;
  // Full bag payload: the u16 pair ItemManager::sc_item_bag reads followed by
  // the sc_item_new list (u16 count + one WriteItemRecord per item).
  void WriteItemBag(const Role& role, SerBuffer* out);
  // Alpha equipment record body (ItemData::ReadFromAlphaEquipSteam with
  // param_2=true, after the u64 uid): itemID/level/exp/rank, equip fields,
  // base attributes, diamonds, alpha rank, alpha soul and mini tails.
  void WriteAlphaEquipData(const Role& role, const ItemStack& stack,
                           SerBuffer* out);
  // True for xml/item Type 105 (飞机装配/技能道具). Every copy is announced as
  // its own 1-count row with a deterministic uid (see PlaneCopyUid) so the
  // client's PM_LayerPlaneEquipList counts idle copies by array length instead
  // of the stack's number field.
  [[nodiscard]] bool IsPlaneSplitItem(uint32_t item_id) const;
  // Type-94 trainer Z stones are unique pieces in the client UI: the compose
  // panels demand three distinct ItemData UIDs, so a stack is split on the wire
  // like Type-105 plane copies.
  [[nodiscard]] bool IsBagCopySplitItem(uint32_t item_id) const;
  // Full 0x2984 sc_item_bag refresh (the same payload as cs_item_bag's reply).
  // Used instead of per-uid 0x2975/0x2976 when a Type-105 stack changed, because
  // those frames cannot split one uid into N rows without duplicating records.
  void PushBagRefresh(SessionState* session, bool pre_push);
  // Reattaches the persisted item_equip rows after a full bag refresh wiped
  // every ItemData on the client (0x296D is the only frame carrying ItemData
  // +0x48 gerID/pos).
  void PushEquips(SessionState* session, bool pre_push);
  // Announces a credited reward to an already-open bag panel without the bag
  // wipe: 0x2975 sc_item_new for the ids in `new_items` (stacks the client does
  // not have yet) and 0x2976 sc_item_update for the rest (see kScItemNew).
  // Announces new counts for stacks the client already has (0x2976 sc_item_update)
  // and drops spirits it no longer owns (0x28be sc_ger_del). 资质 spends both.
  void PushItemCounts(SessionState* session, const std::vector<uint32_t>& item_ids,
                      bool pre_push = false);
  void PushGerRemoved(SessionState* session, uint64_t ger_uid);
  // 宝典: after a spirit is appended to `role.gers`, queue sc_gerBook_unlock
  // (0x5AAC) + a refreshed sc_gerBook_info (0x5AA3) for each socket of that
  // role, and sc_gerBook_ability_lv_up (0x5AB5) for every department whose
  // flash-ability level rose. `before_rows` / `before_levels` come from the
  // snapshot taken before the acquisition.
  void PushGerBookAcquired(int64_t role_id,
                           const std::unordered_set<uint32_t>& before_rows,
                           const std::array<uint8_t, 9>& before_levels, const Role& role);
  void PushGersNew(SessionState* session, const Role& role,
                   const std::vector<size_t>& indices, bool pre_push = false);
  // 合成炉 (103) result frames: 0x3393 sc_combine_ger {u16 count, count x
  // {u16 typeID, u16 level, u8 rank}, u16 tailCount} and 0x3394 sc_combine_equip
  // {u16 count, count x {u16 itemID, u32 number, u16 level, u8 rank},
  // u16 tailCount}. `tailCount` is always 0 on this server.
  void PushCombineGers(SessionState* session, const std::vector<Ger>& gers);
  void PushCombineEquips(SessionState* session,
                         const std::vector<std::pair<uint32_t, uint32_t>>& items);
  void PushItems(SessionState* session, const std::vector<const RewardEntry*>& items,
                 const std::vector<uint32_t>& new_items, bool pre_push = false);
  // 0x4E8C sc_task_notify_change for the daily rows whose single xml/task
  // condition is listed in `condition_types`, plus (when `boxes`) the 20 活跃度
  // boxes, whose open/empty sprite follows the 活跃度 stack. No-op until the
  // session has sent cs_task_get_info, because the client's task cache is what
  // the frame updates.
  void PushTaskChange(SessionState* session, std::initializer_list<uint16_t> condition_types,
                      bool boxes, bool pre_push = false);
  // 0x4E8C for the achievement rows (xml/task type 3) whose condition is listed
  // and which just became claimable (2 -> 3) on this socket. Sending a status-3
  // row again would replay the client's 成就完成 popup (updateTask has no
  // transition check), so SessionState::achievement_claimable deduplicates.
  // No-op until the session has fetched cs_task_get_info, like PushTaskChange.
  void PushAchievementChange(SessionState* session,
                             std::initializer_list<uint16_t> condition_types);
  // 0x4E8C for the single active 膜拜钻石兽 task: adds `row` when `task_id != 0`
  // and sends it in `removed` when `removed` is true. No-op until the session
  // has fetched cs_task_get_info, like PushTaskChange.
  void PushWorTaskChange(SessionState* session, uint32_t task_id, TaskState state,
                         bool removed, bool pre_push = false);
  // 膜拜钻石兽 push fan-out: 0x3442 {u8 guildTimes, u32 pool} + 0x3441
  // {u32 fightReward} to every online member of the guild (and 0x3440
  // {u8 personalTimes} to the acting session).
  void PushGuildWorship(SessionState* session, Guild* guild, bool personal);
  // 16-field item record matching ItemData::ReadFromEquipSteam(buf, b=0).
  void WriteEquipRecord(const Role& role, uint64_t item_uid, uint16_t item_id,
                        uint64_t ger_id, uint8_t pos, SerBuffer* out);
  // 0x296D payload: u16 count + count x WriteEquipRecord, filtered to items
  // still owned and spirits still present.
  void WriteEquipList(const Role& role, SerBuffer* out);
  // Gives the bound role the MVP starter stack; roles persisted before the
  // formation gem existed are backfilled so the 布阵 screen scores something.
  void EnsureStarterInventory(Role* role);
  // Plants one claimable mail when PKQ_MAIL_DEMO is set, so a real device can
  // exercise 0x2C8A/0x2C8F without a mail source in the game loop.
  void EnsureDemoMail(Role* role);
  // The one door a reward takes to reach a mailbox (see kMailExpireSeconds):
  // fills the defaults (box 1, tid 0 = 系统信息, send/expire time), persists the
  // row and keeps the in-memory mailbox of a loaded role in sync with it.
  void DeliverMail(int64_t role_id, Mail mail, const char* source);
  // Settles the 竞技场 daily reward into the mailbox once per day the role fought
  // on. Called on login and from the tick, so an offline day still gets paid.
  void SettleRoleMailbox(Role* role);
  // Mails the season reward of every participant that never opened its chest;
  // RollNanmSeasonIfDue calls it right before the board is cleared.
  void SettleNanmSeasonBoard();
  [[nodiscard]] size_t generated_command_count() const { return generated_.size(); }

  Dispatcher generated_;
  const Catalog* catalog_;
  Repository* repository_;
  SkillCatalog skill_catalog_;

  std::mutex mutex_;
  std::condition_variable cv_;
  std::deque<std::shared_ptr<Request>> inbox_;
  std::unordered_map<uint64_t, SessionState> sessions_;
  std::unordered_map<uint64_t, std::vector<Frame>> pushes_;
  std::unordered_map<uint64_t, std::vector<Frame>> pre_pushes_;
  std::unordered_map<uint64_t, TimedPushWriter> timed_pushes_;
  // Unix second of the last karos collection push, so a collecting plane is
  // re-announced once per real second whatever rate the tick loop manages.
  int64_t last_karos_push_ = 0;
  // 聊天历史环（下标 = 频道：1 世界 / 2 公会）与待广播的新行。0x3141 同时是
  // 0x3140 的回包和广播帧：历史回包发整环，广播只发 outbox 里的新行。
  // 只活在内存里：聊天不入库，重启后从空开始（规格 M25_CHAT.md §3）。
  std::array<std::deque<TalkMessage>, 3> talk_ring_;
  std::array<std::deque<TalkMessage>, 3> talk_outbox_;
  uint8_t talk_dirty_mask_ = 0;  // bit(channel)
  // 飞机战场聊天 (0x39f6/0x39f7). In-memory ring only, like the world chat:
  // PM_Carlos_Talk rows are u32 roleID + string name + string text + u8 ext.
  struct KarosChatLine {
    uint32_t role_id = 0;
    std::string name;
    std::string text;
    uint8_t ext = 0;
  };
  std::deque<KarosChatLine> karos_chat_;
  // 龙穴聊天 (0x3a2b/0x3a2c), same PM_Carlos_Talk row shape and in-memory ring.
  std::deque<KarosChatLine> dragon_chat_;
  std::unordered_map<int64_t, std::shared_ptr<Role>> roles_;
  std::unordered_map<int64_t, PendingDecompose> pending_decomposes_;
  uint64_t next_decompose_serial_ = 0;
  std::unordered_map<int64_t, PendingMirror> pending_mirrors_;
  uint64_t next_combine_serial_ = 0;
  // World-boss leaderboard. The name is captured when the role fights because
  // an idle role is no longer in roles_, and 0x307D has to name every row.
  struct NanmRankEntry {
    std::string name;
    uint64_t damage = 0;
    bool claimed = false;
  };
  // Accumulated damage per role, reported through TK_EventManager::
  // sc_nanm_hp_sync (0x3084) on the next cs_nanm_open and used as the report's
  // contribution ranking (0x307D). Mirrored into the world_boss table so a
  // restart keeps both the ranking and the reward claim.
  std::unordered_map<int64_t, NanmRankEntry> nanm_ranks_;
  // Role that ran cs_nanm_fight most recently: the report's 最后一击 row.
  int64_t nanm_last_hitter_ = 0;
  // Unix seconds at which the season hands out its reward (0 = not loaded yet).
  // Persisted together with nanm_last_hitter_ so a restart neither restarts the
  // countdown nor forgets who fought last.
  int64_t nanm_end_time_ = 0;
  // Season parameters, loaded from world_boss_season (schema v3). The kNanm*
  // constants in this header are only the defaults a brand-new season starts
  // with; everything below reads these members, so editing the row is enough to
  // change the boss without a rebuild.
  uint32_t nanm_boss_type_ = kNanmBossTypeId;
  uint16_t nanm_boss_level_ = kNanmBossLevel;
  uint64_t nanm_max_hp_ = 0;  // 0 = derive from the boss table, see NanmMaxHp()
  uint32_t nanm_duration_ = kNanmDurationSec;
  int64_t nanm_reward_gold_ = kNanmRewardGold;
  // Fight counter, only used to seed the deterministic boss battle.
  uint64_t nanm_fights_ = 0;
  // 家园日志, one ring of kHomeLogMaxRows per role. Volatile on purpose: the log is
  // a UI convenience (PM_HomeSteadLog rows are formatted strings), so it is not
  // worth a table and a pruner job like `mail` has. A restart starts it empty.
  struct HomeLogEntry {
    // The role whose action produced the row (a friend adding energy shows up
    // under their own name in the owner's ring).
    std::string role_name;
    uint8_t type = kHomeLogOther;
    uint8_t mark = 0;
    std::string target;
    uint8_t machine = 0;
    uint32_t time = 0;
  };
  std::unordered_map<int64_t, std::deque<HomeLogEntry>> homeland_logs_;
  // One 家园日志 row (PM_HomeSteadLog::read).
  void WriteHomeLogRow(const HomeLogEntry& entry, SerBuffer* out);
  void PushHomeLog(Role* owner, std::string_view actor_name, uint8_t type,
                   std::string_view target, uint8_t machine, uint32_t now);
  // 龙穴 island pools, keyed by wire targID. Loaded on the first 0x3a11/0x3a18
  // (not in the constructor: a world with no dragon traffic never touches the
  // table) and written back one island at a time as they are hit.
  std::unordered_map<uint32_t, Repository::DragonIslandPool> dragon_islands_;
  bool dragon_islands_loaded_ = false;
  uint32_t dragon_war_end_ = 0;
  // 公会 (schema v33). Loaded lazily from `guild` + `guild_member`; `guilds_` is
  // keyed by guild id and `guild_of_role_` is the reverse index the info frame and
  // the loading probe need.
  std::unordered_map<int64_t, Guild> guilds_;
  std::unordered_map<int64_t, int64_t> guild_of_role_;
  bool guilds_loaded_ = false;
  // Fight counter, 膜拜钻石兽 challenge (404).
  uint64_t worship_fights_ = 0;
  // Fight counter, only used to seed the deterministic island battle.
  uint64_t dragon_fights_ = 0;
  // Same for the 飞机 mine fights.
  uint64_t karos_fights_ = 0;
  std::unordered_map<int64_t, KarosPlaneState> karos_planes_;
  std::unordered_map<int64_t, DragonPlaneState> dragon_planes_;
  // Restores nanm_ranks_ and the season state; called from the constructor.
  void LoadNanmState();
  // 1 + the number of roles with strictly more accumulated world-boss damage, or
  // 0 when the role has no damage on the board yet. This is the same ordering
  // OnNanmOpen uses for 当前排名, but returns 0 instead of a phantom rank 1 for a
  // role that never fought, so achievement 2202/2203 cannot be claimed without
  // a real hit.
  uint32_t NanmRankOfRole(int64_t role_id) const;
  void SaveNanmEntry(int64_t role_id);
  void SaveNanmSeason();
  // Tops the bar up from the wall clock: same math for the online tick and the
  // login path, so offline time regenerates energy exactly like online time.
  static void RegenerateEnergy(Role* role, int64_t now);
  // Ends the season when end_time is due: the board and its claims belong to one
  // season, so both restart from empty.
  void RollNanmSeasonIfDue(bool force);

  std::atomic<bool> running_{false};
  std::thread tick_thread_;
  uint64_t tick_ = 0;
  uint64_t next_ger_id_ = 1;
};

}  // namespace pkq

#endif  // PKQ_WORLD_HPP_
