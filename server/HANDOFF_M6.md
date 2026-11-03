# M6 交接：主城、试炼窟与世界BOSS

M5 已达成（主城可进），本文件从 M6 开始。先读 `HANDOFF_M5.md` 0.5 和本节。

## 1. 当前状态

- 一键启动：`bash tools/m5_launch.sh`，成功判据 `TK_SceneMain::init loading time` + `error get=0`。
- 客户端补丁：`tools/patch_client_loading.py` 从 fix12 生成 fix20
  （allowShow=0、setRoleHeadFrame=ret、lazyInitThreadSemphore CAS）。
  **不要再用 fix21–25**，那些自然流程自动入口的尝试都失败了，记录在 `NEXT_STEP.md` 续七十二。
- 服务端正常模式（不要 `PKQ_LOADING_SILENT`），`src/world.cpp` 的 `OnNanmOpen`
  已实现世界BOSS的 24B 应答。

## 2. 主城可交互性

已实测：

- “试炼”（右下）→ “试炼窟”面板：世界BOSS / 道馆 / 挑战 / 无尽深渊 / 次元空间 / 史诗副本。
- 点“世界BOSS” → `cs_nanm_open 0x3071` → `sc_nanm_open 0x3072` 24B。
- 点“队伍”（左下）→ 客户端崩溃在
  `PM_LayerFormationMain::RefreshCurrentLayer+3904`（空 vtable），
  需要补阵型/队伍数据，优先级低于世界BOSS战斗。

## 3. 世界BOSS 字段（`TK_EventManager::sc_nanm_open @0x1c693d0`）

```
u8  -> this+0x32
u32 -> this+0x34
u64 -> this+0x40
u16 -> this+0x48   ; 客户端显示 Lv
u8  -> this+0x4a
u16 -> this+0x4c   ; 客户端显示 HP 的另一半
u8  -> this+0x4e / this+0x38
u32 -> this+0x6c   ; 倒计时
u8  -> this+0x70
```

`OnNanmOpen` 目前写：state=1、bossId=1、maxHp=1,000,000、level=10、
curHp=1,000,000、endTime=now+3600。面板实测显示 `Lv:100`、
`100000000/10000000`、`20:58:39`，说明**客户端对 HP/等级有 10/100 倍显示倍率**，
且当前值大于最大值时 HP 条为空。

下一步：

1. 把 bossId 换成配置里真实的世界BOSS类型（看 `xml/` 或 `PM_...` 配置表的 boss 列表）；
2. 调整 HP 字段，让显示为 `max/max`（先试 maxHp=100、curHp=100 这种小值观察倍率）；
3. 找到“挑战”按钮出现条件（可能需要 boss 存活/HP>0/排名数据），点它抓
   `cs_nanm_attack` / `cs_nanm_fight` 等新命令，补战斗回包；
4. 再处理“队伍”阵型崩溃（`PM_LayerFormationMain` 需要 `TK_TeamData` 的
   `sc_ger_lieu_pos_list` / `sc_ger_lieu_info_list` 完整数据）。

## 4. 工具

- `bash tools/m5_launch.sh`：一键进主城。
- `tools/frida_dump_labels.py`：读当前场景文字（找面板标题/按钮）。
- `tools/frida_dump_scene.py`：场景树/RTTI。
- `tools/frida_probe_loading_stage.py`：看加载 idx/recv（M5 调试用）。
- 红包弹窗：点“立即领取” → `adb shell am start -n net.crimoon.pm.quickgame/com.crimoon.common.ProjectTK`
  把游戏拉回前台，弹窗消失；不要按 BACK（会弹退出确认）。
- “跳过引导”在左上角，点掉后主城按钮才可正常点。
