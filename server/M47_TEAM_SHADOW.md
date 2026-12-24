# M47 幻影队伍 / TeamShadow（0x4DBD/0x4DC1/0x4DC3/0x4DC5）

> 状态：**协议 + 持久化 + 切片断言已落地**（schema **v58**）。
> 四个 STUB 替换为 `World::OnMirage*`；`stub_report --no-log` 289 implemented / 967 stubs。
> 验证：`vertical_slice.py` 436 → **437 PASS**，`persistence_check.py` 298 → **302 PASS**。

## 1. 反编译依据

- `PM_TeamShadowManager/registerMsg.c`：注册 `0x4DBE/0x4DC2/0x4DC4/0x4DC6` 到
  `onServerMsgRecv`，分别分发到 `sc_miriage_gerlist`、`sc_mirage_standup`、
  `sc_mirage_unload`、`sc_mirage_move_pos`。
- 队伍容量客户端硬编码 8 槽（断言 `idx < 8`，成员对象 `+0x18` uid、`+0x20` index、
  `+0x30` 奖章数组）。`getTeamMemberByUId @0x1bfdb88` 跳过槽 0，
  `loadTeamData` 只遍历槽 1..7，因此服务端只使用 **槽 1..7**（共 7 个幻影队员）。
- 幻影精灵来源是 `xml/mirgeneral` 的 62 个 `is_mirage` 精灵（50000.. / 60000..）；
  `PM_LayerGeneralItemList` type 12 按 `GerData::getTemplateIsMirage` 过滤列表。
- `TK_SceneLoading::initDataOnFrame` 发 `cs_mirage_gerlist`；
  `TK_NodeNewWorldMirageGerUnit::onChangeClick/onDownClick` 发上阵/下阵；
  `PM_LayerTeamShadowTeam::ccDragEnded` 发换位（from/to 均为 1-based `getIndex()+1`）。
- 关键 UI 提示：`PM_LayerShadowTransMain::onTeamClick` 无队员按文本
  `80920001`；`PM_LayerGeneralItemList` 上阵失败 50000045 / 60000079 / 80920002，
  下阵失败 50000045 / 80920003 / 80920004。

## 2. 请求 / 响应布局

| 命令 | 请求 | 响应 | 说明 |
|---|---|---|---|
| `cs_mirage_gerlist 0x4DBD` | 无 | `0x4DBE` | `u16 count`，然后每成员 `{u64 uid, u8 slot, u16 extra}`；`extra` 个占位对象全 0 且无 wire 字段，服务端恒发 `0` |
| `cs_mirage_standup 0x4DC1` | `u8 slot, u64 uid` | `0x4DC2` | `u8 status`；0 后重复该成员块 `{u64 uid, u8 slot, u16 0}` |
| `cs_mirage_unload 0x4DC3` | `u8 slot` | `0x4DC4` | `u8 status`；0 后 `u8 slot` |
| `cs_mirage_move_pos 0x4DC5` | `u8 from, u8 to` | `0x4DC6` | `u8 status`；0 后 `u8 from, u8 to`（空目标槽允许） |

状态码：standup `1` 非法槽/重复上阵/未知、`2` 非己有或非幻影精灵、`3` 目标槽已占用；
unload `1` 非法槽、`2` 槽位非己有幻影、`3` 不允许下阵最后一只；
move `1` 非法槽、`2` 来源槽非己有幻影（目标槽允许为空，便于拖到空位）。

## 3. 服务端模型与持久化（schema v58）

- `Role::mirage_team[8]`（数组索引即线序槽位，1..7 有效，值为 `Ger.id` 或 0），
  `mirage_team_dirty`；常量 `kMirageTeamSlots=8 / kMirageTeamMinSlot=1 /
  kMirageTeamMaxSlot=7`。
- schema v58 表 `role_mirage_team(role_id, slot, ger_id, PRIMARY KEY(role_id,slot))`；
  v57→v58 幂等 `CREATE TABLE IF NOT EXISTS`。`LoadMirageTeam` 丢弃越界槽、非己有
  ger 和重复 ger；`SaveMirageTeam` 在 `mirage_team_dirty` 时整表 DELETE+INSERT，
  同事务随 `SaveRole` 落库并清理脏值。
- `WriteMirageTeamPayload` 仅输出槽 1..7 中仍己有的幻影精灵，按槽升序。
- `cs_mirage_gerlist` 的 `u16 count` 是空队时唯一读取字段，故旧切片「仅含 u16 0」
  断言升级为完整成员块解析（空队仍 `count=0` 且恰好消费整帧）。
- **Catalog 修复**：`xml/mirgeneral` 的 `<general ...>` 行没有 `</general>` 结束标签
  （每行后直接是 `<Atrributes>/<skills>` 与下一个 `<general>`）。旧解析用
  `find("</general>")` 把整文件当成第一个 block，实际只载入 50000；
  现改为在下一个 `<general` 处切块，62 个幻影模板均进入 `mirage_gers_`，
  `FindAnyGer` 可解析 50010 等全部 type id。

## 4. 测试

- `tools/vertical_slice.py`：旧 `cs_mirage_gerlist (u16 count only)` 升级为完整记录解析；
  新角色新增 M47 校验切片：空列表、非法槽 0/8、未知 uid、非幻影 starter、空槽 unload/move
  状态码。
- `tools/persistence_check.py` phase 84（+4 → 302）：
  1. 新角色 + seed `xml/mirgeneral` 50000/50010 两精灵，空列表与非法请求拒绝；
  2. standup/重复/占槽/列表/移到空位/交换/非法来源/下阵/保护最后一只/跨 SIGKILL
     持久化（`role_mirage_team` 仅剩槽 2 的 50010）；
  3. 重启后最后一只仍拒绝下阵；
  4. 删除表并回拨 `user_version=57` 后重启，迁移到 58 且列序 `role_id, slot, ger_id`。

## 5. 明确未建模

- `sc_mirage_*` 成员块里的奖章子列表：`PM_TeamShadowManager/sc_miriage_gerlist.c`
  与 `sc_mirage_standup.c` 只读取 `u16 extraCount`，随后为每个 count 创建
  `p_mirage_medal` 占位对象，内层循环没有任何 `SerBuffer::Read*` 调用，
  `+0x28`（槽位）/`+0x2c`（奖章 id）/`+0x30` 全为零初始化。消费方
  `isHaveFreeMedalByGerUId`、`PM_LayerTeamShadowMain::showMedal`、
  `PM_LayerTeamShadowMedal::onResetWnd` 只读这些从未被线数据填充的字段，所以
  官方响应中该子列表没有可选线字段；服务端恒发 `extraCount=0` 即为完整语义，
  不建立幻影奖章关联。
- `PM_TeamShadowManager::getLeftPowerByUId` 客户端为空桩返回 0；
  官方幻影队伍战力/属性加成和镜像约束未在服务端计算。
- 幻影上阵/下阵是否需联动主阵容或奖章系统尚未见客户端服务端硬校验，保持现状不联动。
