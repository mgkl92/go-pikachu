# 数据表索引（`decoded_xb/`，1,033 个）

合计 1033 个表 / 36 MB；
格式：XML 832、TSV 193、其它 8。

解密：`out = nibble_swap(b) ^ 0x1A`（见 `NATIVE_FINDINGS.md` §9）。
> 注：少数 TSV 首列显示成 `锘縤d` 是 UTF-8 BOM 被按 GBK 解读所致，实际是 `id`。

## 目录分布

| 目录 | 表数 | 典型内容 |
|---|---|---|
| `xml/chapter` | 514 | 关卡/章节/奖励/剧情对话 |
| `xml` | 175 | 全局表（精灵 general、图鉴、活动、星座等） |
| `xml/item` | 85 | 道具/装备/强化/消耗 |
| `xml/description` | 69 | 图鉴与文字说明 |
| `xml/pic` | 13 | 图片资源映射 |
| `xml/shop` | 10 | 商店/充值档位 |
| `xml/rpgmap` | 10 | RPG 地图与事件 |
| `xml/pet` | 10 | 宠物规则 |
| `xml/alpha_ger_equip` | 8 | 超进化装备 |
| `xml/action` | 8 | 技能/特效动作 |
| `xml/prayger` | 7 | 图腾祈愿 |
| `xml/camp` | 7 | 营地 |
| `xml/campaign` | 7 | 战役 |
| `xml/union` | 7 | 公会 |
| `xml/campdefense` | 6 | 营地防守 |
| `xml/maze` | 6 | 迷宫 |
| `xml/secret` | 6 | 秘籍 |
| `xml/ger_exclusive` | 5 | 专属装备 |
| `xml/themeboss` | 5 | 主题 BOSS |
| `xml/alphager_enormous` | 5 | 巨型进化 |
| `xml/home` | 4 | 家园 |
| `xml/mineisland` | 4 | 矿岛 |
| `xml/happyland` | 4 | 捕捉乐园 |
| `xml/profession_coordination` | 4 | 职业协同 |
| `xml/foods` | 4 | 烹饪 |
| `xml/crossfog` | 4 | 跨服迷雾 |
| `xml/church_reprint` | 4 | 教堂券 |
| `xml/lucky_dice` | 3 | 幸运骰 |
| `xml/tutorial` | 3 | 新手引导 |
| `xml/skill` | 3 | 技能 |
| `xml/farmbattle` | 3 | 农场战 |
| `xml/formation` | 3 | 阵容 |
| `xml/medal` | 3 | 勋章 |
| `xml/technic_match` | 3 | 技巧赛 |
| `xml/bounty` | 2 | 赏金 |
| `xml/animation_state` | 2 | 动画状态 |
| `xml/airplane_skill` | 2 | 飞机技能 |
| `xml/dictionary` | 2 | 字典 |
| `xml/sPractice` | 2 | 修炼 |
| `xml/wchat` | 2 | 聊天表情 |
| `xml/elimination` | 2 | 消除玩法 |
| `xml/ger_intelligence` | 2 | 精灵智力 |
| `xml/evilorg` | 1 | 邪恶组织 |
| `xml/mirage` | 1 | 蜃楼 |
| `xml/ger_evolution` | 1 | 进化 |
| `xml/blackgold` | 1 | 黑金 |
| `xml/subsystem` | 1 | 子系统 |

## 关键表的字段（前 3 行样例）

### `xml/general`
```
<?xml version="1.0" encoding="UTF-8"?>
```
```
<generals>
```
```
<general gertypeid="2010" gername="鑽変紛甯�" gername2="鑽夌簿鐏�" gername3="鑽夌簿鐏典娇" gername4="鑽夌簿鐏典娇" gerface="ico_ger/ico_ger_12011.pvr.ccz" gerface2="ico_ger/ico_ger_12012.pvr.ccz" gerface3="ico_ger/ico_ger_12013.pvr.ccz" gerface4="ico_ger/ico_ger_12013.pvr.ccz" gercard="car_ger/car_ger_12011.pvr.ccz" ge
```
### `xml/item/item`
```
<?xml version="1.0" encoding="UTF-8"?>
```
```
<Items>
```
```
  <Item Id="10101" Type="1" Name="鏈ㄦ��" Desc="鏈ㄨ川鐨勬�嶅瓙锛岃櫧鐒跺仛宸ョ矖绯欙紝浣嗘槸鐢ㄨ捣鏉ヨ繕绠楃粨瀹炪��" Icon="ico_itm/ico_item_10101.pvr.ccz" Card="ico_itm/ico_item_10101.pvr.ccz" Star="1" RankMax="10" Cost="100" Stack="1" ComposeItemID="0" ComposeNeedNum="0" SType="0" SubStar="0" effect="" recycle="0" >
```
### `xml/skill/skill`
```
skillID	skillName	skillIcon	damageType	skillDescription
```
```
鎶�鑳絀D	鎶�鑳藉悕瀛�	鎶�鑳藉浘鏍�	浼ゅ�崇被鍨�	鎶�鑳芥弿杩�
```
```
INT	STRING	STRING	INT	STRING
```
### `xml/chapter/chapterlist`
```
<?xml version="1.0" encoding="UTF-8"?>
```
```
<chapters>
```
```
<chapter id="1001"  number="1"  name="绗�1绔�  [鏅�閫歖濡栫簿涓栫晫"  description=""  icon="ico_chaptertype_1.png"  dialog="0"  type="0"  closetime="-1"  activeneedlevel="1"  activeneedpass="0"  coin="0"  goldbonus="0"  reputation="0"  pos="75.3,40"/>
```
### `xml/shop/goods`
```
<?xml version="1.0" encoding="UTF-8"?>
```
```
<Goods>
```
```
  <GoodsItem GoodsID = "11001" GoodsName = "姝﹀皢鎷涘嫙" GoodsType = "0" GoodsDescription = "" GoodsIcon = "" Star = "4" BuyNum = "1" MoneyType = "3" Price = "38200" OldPrice = "0" needVipLevel = "-1">
```
### `xml/platform_config`
```
id	name	srctype	bundlename	isshowauthor	isrxjlw	skipsplash
```
```
渠道ID	渠道名称	渠道号	包名	是否显示	是否使用热血精灵王Logo	是否去掉闪屏
```
```
INT	STRING	INT	STRING	INT	INT	INT
```

## 各目录明细（每个目录按行数取前 6）

**xml/chapter**（514）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `chapterreward` | XML | 661 | 4 | rewardid,rewardtype,rewardvalue,rewardnum |
| `adventurelist` | XML | 249 | 24 | id,number,name,description,icon,dialog,type,Chapter_IsGiveup,activenee |
| `chapterlist` | XML | 101 | 14 | id,number,name,description,icon,dialog,type,closetime,activeneedlevel, |
| `chapterlist3` | XML | 91 | 14 | id,number,name,description,icon,dialog,type,closetime,activeneedlevel, |
| `chapterlist2` | XML | 41 | 14 | id,number,name,description,icon,dialog,type,closetime,activeneedlevel, |
| `chapterpage1` | XML | 20 | 16 | id,name,description,bg,battlebg,number,activateIcon,disableIcon,icon,d |
| `chapterpage4` | XML | 18 | 16 | id,name,description,bg,battlebg,number,activateIcon,disableIcon,icon,d |
| `chapterpage5` | XML | 16 | 17 | id,name,description,bg,battlebg,number,activateIcon,disableIcon,icon,d |
| `chapter_3027` | XML | 11 | 0 |  |
| `chapter_4030` | XML | 11 | 0 |  |
| `chapter_3018` | XML | 11 | 0 |  |
| `chapter_4037` | XML | 11 | 0 |  |
| `chapter_3020` | XML | 11 | 0 |  |
| `chapter_4008` | XML | 11 | 0 |  |
| `chapter_4001` | XML | 11 | 0 |  |
| `chapter_3016` | XML | 11 | 0 |  |
| `chapter_3029` | XML | 11 | 0 |  |
| `chapter_3011` | XML | 11 | 0 |  |
| `chapter_4006` | XML | 11 | 0 |  |
| `chapter_4039` | XML | 11 | 0 |  |
| `chapter_4052` | XML | 11 | 0 |  |
| `chapter_3045` | XML | 11 | 0 |  |
| `chapter_3089` | XML | 11 | 0 |  |
| `chapter_3042` | XML | 11 | 0 |  |
| `chapter_4055` | XML | 11 | 0 |  |
| `chapter_3080` | XML | 11 | 0 |  |
| `chapter_3074` | XML | 11 | 0 |  |
| `chapter_4063` | XML | 11 | 0 |  |
| `chapter_4064` | XML | 11 | 0 |  |
| `chapter_3073` | XML | 11 | 0 |  |
| `chapter_3087` | XML | 11 | 0 |  |
| `chapter_4007` | XML | 11 | 0 |  |
| `chapter_3010` | XML | 11 | 0 |  |
| `chapter_4038` | XML | 11 | 0 |  |
| `chapter_3017` | XML | 11 | 0 |  |
| `chapter_3028` | XML | 11 | 0 |  |
| `chapter_3021` | XML | 11 | 0 |  |
| `chapter_4036` | XML | 11 | 0 |  |
| `chapter_4009` | XML | 11 | 0 |  |
| `chapter_4031` | XML | 11 | 0 |  |
| `chapter_3026` | XML | 11 | 0 |  |
| `chapter_3019` | XML | 11 | 0 |  |
| `chapter_3086` | XML | 11 | 0 |  |
| `chapter_3072` | XML | 11 | 0 |  |
| `chapter_4065` | XML | 11 | 0 |  |
| `chapter_4062` | XML | 11 | 0 |  |
| `chapter_3075` | XML | 11 | 0 |  |
| `chapter_3081` | XML | 11 | 0 |  |
| `chapter_3088` | XML | 11 | 0 |  |
| `chapter_4054` | XML | 11 | 0 |  |
| `chapter_3043` | XML | 11 | 0 |  |
| `chapter_3044` | XML | 11 | 0 |  |
| `chapter_4053` | XML | 11 | 0 |  |
| `chapter_1037` | XML | 11 | 0 |  |
| `chapter_2010` | XML | 11 | 0 |  |
| `chapter_1008` | XML | 11 | 0 |  |
| `chapter_2017` | XML | 11 | 0 |  |
| `chapter_1030` | XML | 11 | 0 |  |
| `chapter_2028` | XML | 11 | 0 |  |
| `chapter_2021` | XML | 11 | 0 |  |
| `chapter_1039` | XML | 11 | 0 |  |
| `chapter_2026` | XML | 11 | 0 |  |
| `chapter_2019` | XML | 11 | 0 |  |
| `chapter_1055` | XML | 11 | 0 |  |
| `chapter_1099` | XML | 11 | 0 |  |
| `chapter_1052` | XML | 11 | 0 |  |
| `chapter_1090` | XML | 11 | 0 |  |
| `chapter_1064` | XML | 11 | 0 |  |
| `chapter_1063` | XML | 11 | 0 |  |
| `chapter_1097` | XML | 11 | 0 |  |
| `chapter_2027` | XML | 11 | 0 |  |
| `chapter_2018` | XML | 11 | 0 |  |
| `chapter_1007` | XML | 11 | 0 |  |
| `chapter_2020` | XML | 11 | 0 |  |
| `chapter_1038` | XML | 11 | 0 |  |
| `chapter_1031` | XML | 11 | 0 |  |
| `chapter_2016` | XML | 11 | 0 |  |
| `chapter_2029` | XML | 11 | 0 |  |
| `chapter_2011` | XML | 11 | 0 |  |
| `chapter_1036` | XML | 11 | 0 |  |
| `chapter_1009` | XML | 11 | 0 |  |
| `chapter_1096` | XML | 11 | 0 |  |
| `chapter_1062` | XML | 11 | 0 |  |
| `chapter_1065` | XML | 11 | 0 |  |
| `chapter_1091` | XML | 11 | 0 |  |
| `chapter_1098` | XML | 11 | 0 |  |
| `chapter_1053` | XML | 11 | 0 |  |
| `chapter_1054` | XML | 11 | 0 |  |
| `chapter_1082` | XML | 11 | 0 |  |
| `chapter_1076` | XML | 11 | 0 |  |
| `chapter_1049` | XML | 11 | 0 |  |
| `chapter_1071` | XML | 11 | 0 |  |
| `chapter_1085` | XML | 11 | 0 |  |
| `chapter_1047` | XML | 11 | 0 |  |
| `chapter_1078` | XML | 11 | 0 |  |
| `chapter_1040` | XML | 11 | 0 |  |
| `chapter_2033` | XML | 11 | 0 |  |
| `chapter_1014` | XML | 11 | 0 |  |
| `chapter_1013` | XML | 11 | 0 |  |
| `chapter_2034` | XML | 11 | 0 |  |
| `chapter_1025` | XML | 11 | 0 |  |
| `chapter_2002` | XML | 11 | 0 |  |
| `chapter_2005` | XML | 11 | 0 |  |
| `chapter_1022` | XML | 11 | 0 |  |
| `chapter_1041` | XML | 11 | 0 |  |
| `chapter_1046` | XML | 11 | 0 |  |
| `chapter_1079` | XML | 11 | 0 |  |
| `chapter_1084` | XML | 11 | 0 |  |
| `chapter_1070` | XML | 11 | 0 |  |
| `chapter_1077` | XML | 11 | 0 |  |
| `chapter_1083` | XML | 11 | 0 |  |
| `chapter_1048` | XML | 11 | 0 |  |
| `chapter_1023` | XML | 11 | 0 |  |
| `chapter_2004` | XML | 11 | 0 |  |
| `chapter_2003` | XML | 11 | 0 |  |
| `chapter_1024` | XML | 11 | 0 |  |
| `chapter_2035` | XML | 11 | 0 |  |
| `chapter_1012` | XML | 11 | 0 |  |
| `chapter_1015` | XML | 11 | 0 |  |
| `chapter_2032` | XML | 11 | 0 |  |
| `chapter_4071` | XML | 11 | 0 |  |
| `chapter_3066` | XML | 11 | 0 |  |
| `chapter_3059` | XML | 11 | 0 |  |
| `chapter_3061` | XML | 11 | 0 |  |
| `chapter_4076` | XML | 11 | 0 |  |
| `chapter_4049` | XML | 11 | 0 |  |
| `chapter_3057` | XML | 11 | 0 |  |
| `chapter_4040` | XML | 11 | 0 |  |
| `chapter_3068` | XML | 11 | 0 |  |
| `chapter_4047` | XML | 11 | 0 |  |
| `chapter_3050` | XML | 11 | 0 |  |
| `chapter_4078` | XML | 11 | 0 |  |
| `chapter_3004` | XML | 11 | 0 |  |
| `chapter_4013` | XML | 11 | 0 |  |
| `chapter_4014` | XML | 11 | 0 |  |
| `chapter_3003` | XML | 11 | 0 |  |
| `chapter_4022` | XML | 11 | 0 |  |
| `chapter_3035` | XML | 11 | 0 |  |
| `chapter_3032` | XML | 11 | 0 |  |
| `chapter_4025` | XML | 11 | 0 |  |
| `chapter_3051` | XML | 11 | 0 |  |
| `chapter_4046` | XML | 11 | 0 |  |
| `chapter_4079` | XML | 11 | 0 |  |
| `chapter_4041` | XML | 11 | 0 |  |
| `chapter_3056` | XML | 11 | 0 |  |
| `chapter_3069` | XML | 11 | 0 |  |
| `chapter_4077` | XML | 11 | 0 |  |
| `chapter_3060` | XML | 11 | 0 |  |
| `chapter_4048` | XML | 11 | 0 |  |
| `chapter_3067` | XML | 11 | 0 |  |
| `chapter_4070` | XML | 11 | 0 |  |
| `chapter_3058` | XML | 11 | 0 |  |
| `chapter_4024` | XML | 11 | 0 |  |
| `chapter_3033` | XML | 11 | 0 |  |
| `chapter_3034` | XML | 11 | 0 |  |
| `chapter_4023` | XML | 11 | 0 |  |
| `chapter_3002` | XML | 11 | 0 |  |
| `chapter_4015` | XML | 11 | 0 |  |
| `chapter_4012` | XML | 11 | 0 |  |
| `chapter_3005` | XML | 11 | 0 |  |
| `chapter_4069` | XML | 11 | 0 |  |
| `chapter_4056` | XML | 11 | 0 |  |
| `chapter_3041` | XML | 11 | 0 |  |
| `chapter_3079` | XML | 11 | 0 |  |
| `chapter_3046` | XML | 11 | 0 |  |
| `chapter_4051` | XML | 11 | 0 |  |
| `chapter_4058` | XML | 11 | 0 |  |
| `chapter_3070` | XML | 11 | 0 |  |
| `chapter_4067` | XML | 11 | 0 |  |
| `chapter_3084` | XML | 11 | 0 |  |
| `chapter_3048` | XML | 11 | 0 |  |
| `chapter_3083` | XML | 11 | 0 |  |
| `chapter_4060` | XML | 11 | 0 |  |
| `chapter_3077` | XML | 11 | 0 |  |
| `chapter_3023` | XML | 11 | 0 |  |
| `chapter_4034` | XML | 11 | 0 |  |
| `chapter_4033` | XML | 11 | 0 |  |
| `chapter_3024` | XML | 11 | 0 |  |
| `chapter_4005` | XML | 11 | 0 |  |
| `chapter_3012` | XML | 11 | 0 |  |
| `chapter_3015` | XML | 11 | 0 |  |
| `chapter_4002` | XML | 11 | 0 |  |
| `chapter_3049` | XML | 11 | 0 |  |
| `chapter_3076` | XML | 11 | 0 |  |
| `chapter_4061` | XML | 11 | 0 |  |
| `chapter_3082` | XML | 11 | 0 |  |
| `chapter_4059` | XML | 11 | 0 |  |
| `chapter_3085` | XML | 11 | 0 |  |
| `chapter_4066` | XML | 11 | 0 |  |
| `chapter_3071` | XML | 11 | 0 |  |
| `chapter_3078` | XML | 11 | 0 |  |
| `chapter_4050` | XML | 11 | 0 |  |
| `chapter_3047` | XML | 11 | 0 |  |
| `chapter_4068` | XML | 11 | 0 |  |
| `chapter_3040` | XML | 11 | 0 |  |
| `chapter_4057` | XML | 11 | 0 |  |
| `chapter_4003` | XML | 11 | 0 |  |
| `chapter_3014` | XML | 11 | 0 |  |
| `chapter_3013` | XML | 11 | 0 |  |
| `chapter_4004` | XML | 11 | 0 |  |
| `chapter_3025` | XML | 11 | 0 |  |
| `chapter_4032` | XML | 11 | 0 |  |
| `chapter_4035` | XML | 11 | 0 |  |
| `chapter_3022` | XML | 11 | 0 |  |
| `chapter_1051` | XML | 11 | 0 |  |
| `chapter_1069` | XML | 11 | 0 |  |
| `chapter_1056` | XML | 11 | 0 |  |
| `chapter_1060` | XML | 11 | 0 |  |
| `chapter_1094` | XML | 11 | 0 |  |
| `chapter_1058` | XML | 11 | 0 |  |
| `chapter_1093` | XML | 11 | 0 |  |
| `chapter_2040` | XML | 11 | 0 |  |
| `chapter_1067` | XML | 11 | 0 |  |
| `chapter_2014` | XML | 11 | 0 |  |
| `chapter_1033` | XML | 11 | 0 |  |
| `chapter_1034` | XML | 11 | 0 |  |
| `chapter_2013` | XML | 11 | 0 |  |
| `chapter_2025` | XML | 11 | 0 |  |
| `chapter_2022` | XML | 11 | 0 |  |
| `chapter_1059` | XML | 11 | 0 |  |
| `chapter_1066` | XML | 11 | 0 |  |
| `chapter_1092` | XML | 11 | 0 |  |
| `chapter_1095` | XML | 11 | 0 |  |
| `chapter_1061` | XML | 11 | 0 |  |
| `chapter_1068` | XML | 11 | 0 |  |
| `chapter_1057` | XML | 11 | 0 |  |
| `chapter_1050` | XML | 11 | 0 |  |
| `chapter_2023` | XML | 11 | 0 |  |
| `chapter_2024` | XML | 11 | 0 |  |
| `chapter_2012` | XML | 11 | 0 |  |
| `chapter_1035` | XML | 11 | 0 |  |
| `chapter_1032` | XML | 11 | 0 |  |
| `chapter_2015` | XML | 11 | 0 |  |
| `chapter_2008` | XML | 11 | 0 |  |
| `chapter_1010` | XML | 11 | 0 |  |
| `chapter_2037` | XML | 11 | 0 |  |
| `chapter_1028` | XML | 11 | 0 |  |
| `chapter_2030` | XML | 11 | 0 |  |
| `chapter_1017` | XML | 11 | 0 |  |
| `chapter_2039` | XML | 11 | 0 |  |
| `chapter_2006` | XML | 11 | 0 |  |
| `chapter_1021` | XML | 11 | 0 |  |
| `chapter_1019` | XML | 11 | 0 |  |
| `chapter_1026` | XML | 11 | 0 |  |
| `chapter_2001` | XML | 11 | 0 |  |
| `chapter_1072` | XML | 11 | 0 |  |
| `chapter_1086` | XML | 11 | 0 |  |
| `chapter_1081` | XML | 11 | 0 |  |
| `chapter_1075` | XML | 11 | 0 |  |
| `chapter_1043` | XML | 11 | 0 |  |
| `chapter_1088` | XML | 11 | 0 |  |
| `chapter_1044` | XML | 11 | 0 |  |
| `chapter_1018` | XML | 11 | 0 |  |
| `chapter_1027` | XML | 11 | 0 |  |
| `chapter_2038` | XML | 11 | 0 |  |
| `chapter_1020` | XML | 11 | 0 |  |
| `chapter_2007` | XML | 11 | 0 |  |
| `chapter_1029` | XML | 11 | 0 |  |
| `chapter_1016` | XML | 11 | 0 |  |
| `chapter_2031` | XML | 11 | 0 |  |
| `chapter_2009` | XML | 11 | 0 |  |
| `chapter_2036` | XML | 11 | 0 |  |
| `chapter_1011` | XML | 11 | 0 |  |
| `chapter_1045` | XML | 11 | 0 |  |
| `chapter_1042` | XML | 11 | 0 |  |
| `chapter_1089` | XML | 11 | 0 |  |
| `chapter_1074` | XML | 11 | 0 |  |
| `chapter_1080` | XML | 11 | 0 |  |
| `chapter_1087` | XML | 11 | 0 |  |
| `chapter_1073` | XML | 11 | 0 |  |
| `chapter_4028` | XML | 11 | 0 |  |
| `chapter_4017` | XML | 11 | 0 |  |
| `chapter_3038` | XML | 11 | 0 |  |
| `chapter_4010` | XML | 11 | 0 |  |
| `chapter_3007` | XML | 11 | 0 |  |
| `chapter_4019` | XML | 11 | 0 |  |
| `chapter_4026` | XML | 11 | 0 |  |
| `chapter_3031` | XML | 11 | 0 |  |
| `chapter_3009` | XML | 11 | 0 |  |
| `chapter_3036` | XML | 11 | 0 |  |
| `chapter_4021` | XML | 11 | 0 |  |
| `chapter_4075` | XML | 11 | 0 |  |
| `chapter_3062` | XML | 11 | 0 |  |
| `chapter_3065` | XML | 11 | 0 |  |
| `chapter_4072` | XML | 11 | 0 |  |
| `chapter_3053` | XML | 11 | 0 |  |
| `chapter_4044` | XML | 11 | 0 |  |
| `chapter_4043` | XML | 11 | 0 |  |
| `chapter_3054` | XML | 11 | 0 |  |
| `chapter_3008` | XML | 11 | 0 |  |
| `chapter_4020` | XML | 11 | 0 |  |
| `chapter_3037` | XML | 11 | 0 |  |
| `chapter_4018` | XML | 11 | 0 |  |
| `chapter_3030` | XML | 11 | 0 |  |
| `chapter_4027` | XML | 11 | 0 |  |
| `chapter_3039` | XML | 11 | 0 |  |
| `chapter_3006` | XML | 11 | 0 |  |
| `chapter_4011` | XML | 11 | 0 |  |
| `chapter_4029` | XML | 11 | 0 |  |
| `chapter_1100` | XML | 11 | 0 |  |
| `chapter_4016` | XML | 11 | 0 |  |
| `chapter_3001` | XML | 11 | 0 |  |
| `chapter_3055` | XML | 11 | 0 |  |
| `chapter_4042` | XML | 11 | 0 |  |
| `chapter_4045` | XML | 11 | 0 |  |
| `chapter_3052` | XML | 11 | 0 |  |
| `chapter_4073` | XML | 11 | 0 |  |
| `chapter_3064` | XML | 11 | 0 |  |
| `chapter_3090` | XML | 11 | 0 |  |
| `chapter_4080` | XML | 11 | 0 |  |
| `chapter_3063` | XML | 11 | 0 |  |
| `chapter_4074` | XML | 11 | 0 |  |
| `chapter_1006` | XML | 9 | 0 |  |
| `chapter_1005` | XML | 9 | 0 |  |
| `chapterpage3` | XML | 8 | 16 | id,name,description,bg,battlebg,number,activateIcon,disableIcon,icon,d |
| `chapterpage2` | XML | 8 | 16 | id,name,description,bg,battlebg,number,activateIcon,disableIcon,icon,d |
| `chapter_1004` | XML | 5 | 0 |  |
| `chapter_1003` | XML | 4 | 0 |  |
| `chapter_1001` | XML | 3 | 0 |  |
| `chapter_1002` | XML | 3 | 0 |  |
| `chapter_8` | XML | 2 | 0 |  |
| `chapter_6` | XML | 2 | 0 |  |
| `chapter_1` | XML | 2 | 0 |  |
| `chapter_7` | XML | 2 | 0 |  |
| `chapter_9` | XML | 2 | 0 |  |
| `chapter_99` | XML | 2 | 0 |  |
| `chapter_171` | XML | 2 | 0 |  |
| `chapter_185` | XML | 2 | 0 |  |
| `chapter_52` | XML | 2 | 0 |  |
| `chapter_149` | XML | 2 | 0 |  |
| `chapter_55` | XML | 2 | 0 |  |
| `chapter_182` | XML | 2 | 0 |  |
| `chapter_176` | XML | 2 | 0 |  |
| `chapter_63` | XML | 2 | 0 |  |
| `chapter_97` | XML | 2 | 0 |  |
| `chapter_140` | XML | 2 | 0 |  |
| `chapter_178` | XML | 2 | 0 |  |
| `chapter_147` | XML | 2 | 0 |  |
| `chapter_90` | XML | 2 | 0 |  |
| `chapter_64` | XML | 2 | 0 |  |
| `chapter_113` | XML | 2 | 0 |  |
| `chapter_30` | XML | 2 | 0 |  |
| `chapter_37` | XML | 2 | 0 |  |
| `chapter_114` | XML | 2 | 0 |  |
| `chapter_122` | XML | 2 | 0 |  |
| `chapter_125` | XML | 2 | 0 |  |
| `chapter_39` | XML | 2 | 0 |  |
| `chapter_179` | XML | 2 | 0 |  |
| `chapter_65` | XML | 2 | 0 |  |
| `chapter_146` | XML | 2 | 0 |  |
| `chapter_91` | XML | 2 | 0 |  |
| `chapter_96` | XML | 2 | 0 |  |
| `chapter_141` | XML | 2 | 0 |  |
| `chapter_62` | XML | 2 | 0 |  |
| `chapter_148` | XML | 2 | 0 |  |
| `chapter_177` | XML | 2 | 0 |  |
| `chapter_54` | XML | 2 | 0 |  |
| `chapter_183` | XML | 2 | 0 |  |
| `chapter_98` | XML | 2 | 0 |  |
| `chapter_184` | XML | 2 | 0 |  |
| `chapter_53` | XML | 2 | 0 |  |
| `chapter_170` | XML | 2 | 0 |  |
| `chapter_124` | XML | 2 | 0 |  |
| `chapter_38` | XML | 2 | 0 |  |
| `chapter_123` | XML | 2 | 0 |  |
| `chapter_115` | XML | 2 | 0 |  |
| `chapter_36` | XML | 2 | 0 |  |
| `chapter_31` | XML | 2 | 0 |  |
| `chapter_112` | XML | 2 | 0 |  |
| `chapter_13` | XML | 2 | 0 |  |
| `chapter_130` | XML | 2 | 0 |  |
| `chapter_108` | XML | 2 | 0 |  |
| `chapter_137` | XML | 2 | 0 |  |
| `chapter_14` | XML | 2 | 0 |  |
| `chapter_101` | XML | 2 | 0 |  |
| `chapter_22` | XML | 2 | 0 |  |
| `chapter_139` | XML | 2 | 0 |  |
| `chapter_25` | XML | 2 | 0 |  |
| `chapter_106` | XML | 2 | 0 |  |
| `chapter_71` | XML | 2 | 0 |  |
| `chapter_152` | XML | 2 | 0 |  |
| `chapter_85` | XML | 2 | 0 |  |
| `chapter_82` | XML | 2 | 0 |  |
| `chapter_155` | XML | 2 | 0 |  |
| `chapter_76` | XML | 2 | 0 |  |
| `chapter_49` | XML | 2 | 0 |  |
| `chapter_163` | XML | 2 | 0 |  |
| `chapter_40` | XML | 2 | 0 |  |
| `chapter_190` | XML | 2 | 0 |  |
| `chapter_47` | XML | 2 | 0 |  |
| `chapter_164` | XML | 2 | 0 |  |
| `chapter_78` | XML | 2 | 0 |  |
| `chapter_138` | XML | 2 | 0 |  |
| `chapter_107` | XML | 2 | 0 |  |
| `chapter_24` | XML | 2 | 0 |  |
| `chapter_23` | XML | 2 | 0 |  |
| `chapter_100` | XML | 2 | 0 |  |
| `chapter_109` | XML | 2 | 0 |  |
| `chapter_15` | XML | 2 | 0 |  |
| `chapter_136` | XML | 2 | 0 |  |
| `chapter_131` | XML | 2 | 0 |  |
| `chapter_12` | XML | 2 | 0 |  |
| `chapter_165` | XML | 2 | 0 |  |
| `chapter_191` | XML | 2 | 0 |  |
| `chapter_46` | XML | 2 | 0 |  |
| `chapter_79` | XML | 2 | 0 |  |
| `chapter_41` | XML | 2 | 0 |  |
| `chapter_162` | XML | 2 | 0 |  |
| `chapter_77` | XML | 2 | 0 |  |
| `chapter_83` | XML | 2 | 0 |  |
| `chapter_154` | XML | 2 | 0 |  |
| `chapter_48` | XML | 2 | 0 |  |
| `chapter_153` | XML | 2 | 0 |  |
| `chapter_84` | XML | 2 | 0 |  |
| `chapter_70` | XML | 2 | 0 |  |
| `chapter_2` | XML | 2 | 0 |  |
| `chapter_5` | XML | 2 | 0 |  |
| `chapter_4` | XML | 2 | 0 |  |
| `chapter_3` | XML | 2 | 0 |  |
| `chapter_34` | XML | 2 | 0 |  |
| `chapter_117` | XML | 2 | 0 |  |
| `chapter_128` | XML | 2 | 0 |  |
| `chapter_110` | XML | 2 | 0 |  |
| `chapter_33` | XML | 2 | 0 |  |
| `chapter_126` | XML | 2 | 0 |  |
| `chapter_119` | XML | 2 | 0 |  |
| `chapter_121` | XML | 2 | 0 |  |
| `chapter_69` | XML | 2 | 0 |  |
| `chapter_56` | XML | 2 | 0 |  |
| `chapter_181` | XML | 2 | 0 |  |
| `chapter_175` | XML | 2 | 0 |  |
| `chapter_172` | XML | 2 | 0 |  |
| `chapter_186` | XML | 2 | 0 |  |
| `chapter_51` | XML | 2 | 0 |  |
| `chapter_58` | XML | 2 | 0 |  |
| `chapter_144` | XML | 2 | 0 |  |
| `chapter_93` | XML | 2 | 0 |  |
| `chapter_67` | XML | 2 | 0 |  |
| `chapter_188` | XML | 2 | 0 |  |
| `chapter_60` | XML | 2 | 0 |  |
| `chapter_94` | XML | 2 | 0 |  |
| `chapter_143` | XML | 2 | 0 |  |
| `chapter_120` | XML | 2 | 0 |  |
| `chapter_127` | XML | 2 | 0 |  |
| `chapter_118` | XML | 2 | 0 |  |
| `chapter_32` | XML | 2 | 0 |  |
| `chapter_111` | XML | 2 | 0 |  |
| `chapter_116` | XML | 2 | 0 |  |
| `chapter_35` | XML | 2 | 0 |  |
| `chapter_129` | XML | 2 | 0 |  |
| `chapter_189` | XML | 2 | 0 |  |
| `chapter_95` | XML | 2 | 0 |  |
| `chapter_142` | XML | 2 | 0 |  |
| `chapter_61` | XML | 2 | 0 |  |
| `chapter_59` | XML | 2 | 0 |  |
| `chapter_66` | XML | 2 | 0 |  |
| `chapter_145` | XML | 2 | 0 |  |
| `chapter_92` | XML | 2 | 0 |  |
| `chapter_187` | XML | 2 | 0 |  |
| `chapter_50` | XML | 2 | 0 |  |
| `chapter_173` | XML | 2 | 0 |  |
| `chapter_68` | XML | 2 | 0 |  |
| `chapter_174` | XML | 2 | 0 |  |
| `chapter_57` | XML | 2 | 0 |  |
| `chapter_180` | XML | 2 | 0 |  |
| `chapter_81` | XML | 2 | 0 |  |
| `chapter_156` | XML | 2 | 0 |  |
| `chapter_75` | XML | 2 | 0 |  |
| `chapter_169` | XML | 2 | 0 |  |
| `chapter_72` | XML | 2 | 0 |  |
| `chapter_151` | XML | 2 | 0 |  |
| `chapter_86` | XML | 2 | 0 |  |
| `chapter_44` | XML | 2 | 0 |  |
| `chapter_167` | XML | 2 | 0 |  |
| `chapter_158` | XML | 2 | 0 |  |
| `chapter_160` | XML | 2 | 0 |  |
| `chapter_43` | XML | 2 | 0 |  |
| `chapter_88` | XML | 2 | 0 |  |
| `chapter_28` | XML | 2 | 0 |  |
| `chapter_134` | XML | 2 | 0 |  |
| `chapter_17` | XML | 2 | 0 |  |
| `chapter_10` | XML | 2 | 0 |  |
| `chapter_133` | XML | 2 | 0 |  |
| `chapter_19` | XML | 2 | 0 |  |
| `chapter_26` | XML | 2 | 0 |  |
| `chapter_105` | XML | 2 | 0 |  |
| `chapter_102` | XML | 2 | 0 |  |
| `chapter_21` | XML | 2 | 0 |  |
| `chapter_42` | XML | 2 | 0 |  |
| `chapter_161` | XML | 2 | 0 |  |
| `chapter_89` | XML | 2 | 0 |  |
| `chapter_166` | XML | 2 | 0 |  |
| `chapter_192` | XML | 2 | 0 |  |
| `chapter_45` | XML | 2 | 0 |  |
| `chapter_159` | XML | 2 | 0 |  |
| `chapter_150` | XML | 2 | 0 |  |
| `chapter_87` | XML | 2 | 0 |  |
| `chapter_73` | XML | 2 | 0 |  |
| `chapter_74` | XML | 2 | 0 |  |
| `chapter_80` | XML | 2 | 0 |  |
| `chapter_157` | XML | 2 | 0 |  |
| `chapter_168` | XML | 2 | 0 |  |
| `chapter_20` | XML | 2 | 0 |  |
| `chapter_103` | XML | 2 | 0 |  |
| `chapter_18` | XML | 2 | 0 |  |
| `chapter_104` | XML | 2 | 0 |  |
| `chapter_27` | XML | 2 | 0 |  |
| `chapter_132` | XML | 2 | 0 |  |
| `chapter_11` | XML | 2 | 0 |  |
| `chapter_29` | XML | 2 | 0 |  |
| `chapter_16` | XML | 2 | 0 |  |
| `chapter_135` | XML | 2 | 0 |  |
| `chapter_special` | XML | 0 | 0 |  |
| `boss_reward` | XML | 0 | 6 | chapterID,dungeonID,gerid,rewardtype,rewardvalue,rewardnum |

**xml**（175）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `dirtyword_new` | OTHER | 292825 | 0 |  |
| `actiontime` | XML | 3307 | 3 | actionType1,actionType2,time |
| `destiny` | XML | 2483 | 8 | destinyID,destinyName,destinyType,destinyNeed1,destinyNeed2,destinyNee |
| `general` | XML | 2388 | 37 | gertypeid,gername,gername2,gername3,gername4,gerface,gerface2,gerface3 |
| `general_songshen` | XML | 2361 | 33 | gertypeid,gername,gername2,gername3,gername4,gerface,gerface2,gerface3 |
| `role_name` | XML | 1575 | 1 | type |
| `toplevel_materialenergy` | TSV | 1529 | 2 | itemid	energy |
| `pink_equip_starup` | TSV | 1299 | 44 | id	level	cost_item	cost_num	attrType1	attrValue1	attrType2	attrValue2	 |
| `card_rect` | TSV | 918 | 4 | id	state_check	card	height |
| `ger_handbook` | TSV | 800 | 7 | id	ger_id	rank	normal_id	label_id	spine_file	ger_name_type |
| `general_exp_light` | XML | 600 | 1 | exp |
| `role_level_exp` | XML | 600 | 1 | exp |
| `general_exp_super` | XML | 600 | 1 | exp |
| `general_exp` | XML | 600 | 1 | exp |
| `general_effect` | XML | 473 | 14 | standalone,gertypeid,effect0,effect1,effect2,effect21,effect3,effect31 |
| `SuperGer_Skin_action` | TSV | 347 | 6 | effect_id	skin_id	type_id	spine_action	effect_name	bg_effect_name |
| `ger_trianed` | XML | 346 | 9 | unlocklv,chapterid,coin,exp,targethp,scarecrowtype,rewardtype,rewardva |
| `synopsis` | XML | 335 | 5 | dungeonID,condition,headPos,text,sound |
| `maintasks` | XML | 332 | 9 | id,desc,funtype,funtype1,value,bgImg,type,typeid,num |
| `task` | XML | 309 | 15 | id,type,display,name,quality,description,distype,sort,changePage,Icon |
| `pink_trainerequip_rank_add` | XML | 300 | 2 | rank,type |
| `superger_rank` | XML | 289 | 5 | gerid,rank,rewardtype,rewardvalue,rewardnum |
| `gertype_remap` | TSV | 277 | 4 | id	functionid	srcid	dstid |
| `vip_content` | OTHER | 267 | 0 |  |
| `ger_handbook_source` | TSV | 247 | 2 | source_id	source_mode |
| `pink_equip_starup_idmap` | TSV | 225 | 2 | Qitemid	tableid |
| `commonconfig` | OTHER | 222 | 0 |  |
| `peak_level_nature` | TSV | 205 | 24 | level	exp	nature1	value1	nature2	value2	nature3	value3	nature4	value4	 |
| `ger_peak_level_nature` | TSV | 204 | 27 | id	level	exp	attrType1	attrValue1	attrType2	attrValue2	attrType3	attrV |
| `huarong_dungeon` | XML | 192 | 0 |  |
| `feature` | XML | 176 | 12 | plist,plist2,itemid,featureid,enchant,type,gerid,reject,star,skillicon |
| `decompose_book` | XML | 158 | 4 | itemid,rewardtype,itemtid,num |
| `ger_rank` | XML | 158 | 3 | quality,type,itemcost |
| `ger_rank_light` | XML | 158 | 3 | quality,type,itemcost |
| `mini_destiny` | TSV | 123 | 12 | id	type	name	number	addAttr	value1 	subAttr 	value2	icon	icon2	icon3	a |
| `role_head_frame` | TSV | 119 | 3 | id	path	circle |
| `no_background_item` | TSV | 110 | 2 | id	des |
| `zequip` | TSV | 110 | 5 | id	energy	power_level	ger_id	skill_id |
| `platform_config` | TSV | 110 | 7 | id	name	srctype	bundlename	isshowauthor	isrxjlw	skipsplash |
| `blackgold_forge` | TSV | 104 | 4 | oldid	newid	item1	itemnumb1 |
| `mini_faculty` | TSV | 103 | 3 | itemid	type1	type2 |
| `gercost_remap` | TSV | 101 | 6 | id	functionid	srcid	dstid	rank_min	rank_max |
| `zequip_trainer_compose` | TSV | 98 | 7 | aim_id	need_id1	need_num1	need_id2	need_num2	need_id3	need_num3 |
| `zskill_des` | TSV | 98 | 5 | id	skill_id	skill_level	skill_name	skill_des |
| `springconversion_config` | TSV | 85 | 4 | action_id	item_id	entrance_ccb	main_ccb |
| `ger_handbook_task` | TSV | 85 | 4 | task_id	task_type	sum_max	task_des |
| `soulequip_book` | TSV | 79 | 3 | id	type	bookid |
| `foodie_language` | TSV | 77 | 6 | ID	type	event	description	showCD	disappearCD |
| `develop` | XML | 76 | 3 | gerid,type,value |
| `damage_number` | TSV | 73 | 6 | id	res	miss	crit	real	title |
| `mini_rankup` | TSV | 63 | 5 | ID	rank	exp	rankAttr	ranktype |
| `mirgeneral` | XML | 62 | 19 | gertypeid,gerface,gerSpine,gercard,gername,gerdescription,gestar,gerki |
| `damage_number_item` | TSV | 60 | 6 | skinid	item_id1	item_id2	skinname	skindes	skinicon |
| `magic_furnace` | TSV | 58 | 4 | ID	item	min	point |
| `airport_nature` | TSV | 57 | 25 | id	attrtype1	attrvalue1	attrtype2	attrvalue2	attrtype3	attrvalue3	attr |
| `ger_handbook_flash` | TSV | 55 | 6 | id	department_id	department_name	level	exp_max	effect_des |
| `exchapter` | TSV | 53 | 36 | chapter_id	monster_id1	monster_rank1	monster_id2	monster_rank2	monster |
| `mini_break` | TSV | 53 | 4 | ID	itemID	itemnum	conversionID |
| `plane_equip_sign` | TSV | 52 | 2 | plane_id	plane_icon |
| `supergeneral` | XML | 45 | 54 | gertypeid,gername,gername2,gername3,gername4,gername5,gerface,gerface2 |
| `SuperGer_Skin` | TSV | 42 | 25 | skinid	image	spine	front_effect	behind_effect	background	icon	icon_cir |
| `agreement` | TSV | 42 | 3 | id	content	rowNum |
| `SuperGer_Skin_2` | TSV | 41 | 2 | skinid	ger_id  |
| `ger_rank_god` | XML | 40 | 3 | id,typeid,num |
| `guandu_map` | XML | 38 | 7 | moveId,moveName,moveType,buildingType,startPoint,endPoint,moveValue |
| `ger_fightNum_to_buff` | XML | 37 | 3 | pos,fightpower,toadd |
| `worldcup` | TSV | 34 | 4 | countryId	countryName	countryIcon	group |
| `worldrankmatch_reward` | TSV | 33 | 31 | id	ranklevel	icon	bigicon	bg1	levelup	start	end	name	namepic	neednum	r |
| `general_2` | XML | 32 | 29 | gertypeid,gername,gername2,gername3,gername4,gerface,gerface2,gerface3 |
| `voncher_description` | TSV | 31 | 7 | id	name	item	des	price1	price2	sort |
| `huarong_pass_reward` | XML | 31 | 1 | levelreward |
| `activity` | TSV | 29 | 4 | id	node_id	activity_id	activity_name |
| `reinbox_value` | TSV | 27 | 2 | id	value |
| `plane_equip_combine` | TSV | 26 | 2 | id	coin_use |
| `ger_peak_level_cost` | TSV | 23 | 5 | id	itemid	type	rank	exp |
| `fight_buff_show` | TSV | 23 | 8 | id	actionId	effectId	sourceImg	buffId	isOverlying	isDebuff	common |
| `role_sound` | XML | 22 | 0 |  |
| `destinytype` | XML | 21 | 5 | type,index,destinyid1,destinyid2,destinyid3 |
| `viphead` | XML | 20 | 2 | level,ccbfile |
| `attribute_trans` | TSV | 18 | 5 | attribute	attribute1	formula1	attribute2	formula2 |
| `practiceland` | TSV | 18 | 3 | id	name	power |
| `dojangchapter` | XML | 17 | 12 | unlockchapterid,res1,res2,id,reward1,reward2,spine,animation,gerImage, |
| `activatys` | XML | 16 | 10 | resource,type,name,openlable,closelable,level,enable,disable,group,act |
| `ex_label` | TSV | 15 | 10 | id	type	content	param	width	height	color	fontname	fontsize	comment |
| `pink_trainer_pink` | TSV | 15 | 4 | ID	NewID	StuffID	Num |
| `medicine_item` | TSV | 15 | 10 | ItemID	Level	Buff1	Value1	Buff2	Value2	Buff3	Value3	Buff4	Value4 |
| `magicbook_box` | XML | 13 | 0 |  |
| `pokedex_reward` | XML | 13 | 4 | rewardid,rewardtype,rewardvalue,rewardnum |
| `practiceland_event` | TSV | 12 | 3 | id	name	icon |
| `title` | XML | 11 | 6 | titleId,titleName,mface,mcard,fface,fcard |
| `zequip_ger_upgrade` | TSV | 11 | 9 | main_id	aim_id	aim_num	need_id1	need_num1	need_id2	need_num2	need_id3	 |
| `secretplace_boss` | XML | 11 | 5 | id,name,icon,res,desc |
| `car_change` | XML | 10 | 8 | star,substar,cardFrame,MonsterHeadFrame,headFrameColor,rankFrame1,rank |
| `idolKing_giftConfig` | TSV | 10 | 7 | gid	price	value	payid	chargeSp	chargeNameSp	chargePriceSp |
| `idolKing_statusConfig` | TSV | 10 | 3 | status	status_name	status_risedRank |
| `weather` | XML | 10 | 6 | actionID,actionNodeID,weatherName1,weatherName2,weatherIcon,weatherBg |
| `mini_exp` | TSV | 10 | 2 | quality	exp |
| `ger_shop` | XML | 10 | 8 | id,type,building,name,title,bg,column,buybottom |
| `foodie_task` | TSV | 9 | 3 | ID	des	rewardnum |
| `friendship_competition` | TSV | 9 | 7 | task_id	task_type	task_describe_1	task_describe_2	task_describe_3	task |
| `candy_weight` | TSV | 9 | 4 | id	level	num	weight |
| `activity_vending_machine` | TSV | 9 | 5 | id	skin_name	title_img	skin_bg	skin_entrance |
| `reward` | XML | 9 | 7 | function_type,reward_type,main_title,rank,itemID,num,mark_title |
| `buildings_up_level` | XML | 9 | 14 | res1,res2,type,name,desc1,desc2,title,level,num1,num2 |
| `diamond_choose` | TSV | 9 | 2 | equip	diamond1 |
| `magicbook` | XML | 8 | 5 | name,value,num,gertype,attributetype |
| `dojang_rank_reward` | XML | 8 | 10 | res,type,ico1,ico2,ico3,rank1,rank2,value1,value2,value3 |
| `world_eight_pvpranks_reward` | XML | 8 | 15 | res,res1,reward_last_rank,type,icon1,icon2,icon3,airport,reward_itemid |
| `doublebattle` | XML | 8 | 9 | type,name,icon,boxicon,roleIcon,score,rewardtype,rewardvalue,rewardnum |
| `mystery_key` | TSV | 8 | 2 | id	gerid |
| `adventurev2_bg` | TSV | 7 | 8 | id	BackImage	Mid1Image	Mid2Image	FrontImage	RewardImage	BtnImage	Timel |
| `crystal_change` | XML | 7 | 3 | resource,star,cardFrame |
| `medicine` | TSV | 7 | 5 | ID	BuffId	Value	IconImage	Desc |
| `functions` | XML | 7 | 19 | resource,resource1,name,type,level,vip,openlable,closelable,enable,sel |
| `energybox_level` | TSV | 7 | 4 | levelid	energy	item	num |
| `allbuy` | XML | 7 | 3 | id,costType,costArray |
| `sign_lottery` | XML | 6 | 10 | min,max,ctod,dtoc,typeid,id,type,itemid,num,effect |
| `king_box` | XML | 6 | 1 | open |
| `task_box` | XML | 6 | 0 |  |
| `saleitem` | OTHER | 6 | 0 |  |
| `foodie_resource` | TSV | 5 | 18 | ID	entrance	map_resource	ui_resource	building1	building2	building3	res |
| `chooseger` | XML | 5 | 6 | recourse,typeid,name_main,name_advanced_0,name_advanced_1,name_advance |
| `support_cross` | XML | 5 | 0 |  |
| `seemoon_npc` | TSV | 4 | 9 | BOXID	BOXBG	BOXNAMEPIC	BOXWORDS	BOXIMG	BOXINTRO	BOXNAMETEXT	UITITLE	TR |
| `dungeon_box` | XML | 4 | 0 |  |
| `ger_choice` | XML | 4 | 4 | typeid,megaid,nameico,des |
| `new_summon` | XML | 4 | 7 | resource,type,tag_pic,cartoon_1,cartoon_10,Id,show_pic |
| `main_city_skin` | TSV | 4 | 8 | skin_id	skin	skin_new	item_use	item_use_num	city_img	city_pian	des |
| `ger_init` | XML | 4 | 1 | typeid |
| `new_summon2` | XML | 4 | 7 | resource,type,tag_pic,cartoon_1,cartoon_10,Id,show_pic |
| `alphager_breakskill` | TSV | 4 | 5 | id	skillID	skillName	skillIcon	skillDes |
| `huarong_star_reward` | XML | 4 | 1 | rank |
| `ger_rank_second` | XML | 4 | 4 | id,quility,coin,gerconstnum |
| `role_weibo_appstore` | XML | 4 | 0 |  |
| `mirror` | XML | 4 | 3 | star,minTID,maxTID |
| `talk_interval` | XML | 3 | 0 |  |
| `role_create` | XML | 3 | 3 | recourse,sex,label |
| `race` | OTHER | 3 | 0 |  |
| `book_decompose` | XML | 2 | 4 | itemid,rewardtype,rewardvalue,rewardnum |
| `artifact` | XML | 2 | 20 | Resource1,Resource2,Resource3,name,slotnum,entereff,entericon,selectic |
| `worldekill` | XML | 1 | 1 | kill |
| `fishing` | XML | 1 | 15 | lv,exp,desc,maxlevel,name,icon,iconsmall,desc1,desc2,time1 |
| `homeland` | XML | 1 | 28 | level,resource,lock,normal,productingCoin,matureCoin,productingReputat |
| `fishingmatch` | XML | 1 | 6 | itemid,istarget,startRank,endRank,Rankicon,strings |
| `crystal` | XML | 1 | 2 | plist,pinkrank |
| `3v3Match` | XML | 1 | 3 | Pileumrecourse,Backgroundrecourse,Ordersrecourse |
| `exchapterreward` | XML | 1 | 7 | reward_type,startRank,endRank,Rankicon,strings,itemID,num |
| `role_buyenergy` | XML | 0 | 1 | times |
| `dirtywords2` | XML | 0 | 0 |  |
| `email_system` | XML | 0 | 0 |  |
| `dirtywords` | XML | 0 | 0 |  |
| `king_help_content` | XML | 0 | 0 |  |
| `partner_attribute` | XML | 0 | 7 | res,attackicon,hpicon,icon,bgImg,leveldivten,precent |
| `king_buff` | XML | 0 | 0 |  |
| `courtmoudle` | XML | 0 | 9 | resource1,resource2,resource3,resource4,type,name,guiccbi,sprite,unloc |
| `role_level_limit` | XML | 0 | 1 | vip |
| `kingup_help_content` | XML | 0 | 0 |  |
| `specialday` | XML | 0 | 0 |  |
| `key_compose` | XML | 0 | 4 | targetid,itemnum,itemid,Num1 |
| `head_notice_message` | XML | 0 | 2 | mesid,messtr |
| `function_rule` | XML | 0 | 4 | level,functionType,richText,content |
| `ger_compose` | XML | 0 | 3 | itemid,costnum,gerID |
| `titles` | XML | 0 | 19 | plist1,plist2,plist3,plist4,plist5,plist6,id,name,icon_bg,icon |
| `kingsever_help_content` | XML | 0 | 0 |  |
| `weiboconfig` | XML | 0 | 4 | appkey,secret,url,name |
| `role_weibo` | XML | 0 | 0 |  |
| `legendary` | XML | 0 | 3 | typeID,itemId,num |
| `reincarnatetask` | XML | 0 | 6 | taskid,star,chapter,taskname,taskdes,need |
| `role_vip_config` | XML | 0 | 0 |  |
| `charge_reward` | XML | 0 | 13 | type,maintitle,title,rank1,rank2,icon,bgimg,text1,text2,text3 |
| `halls` | XML | 0 | 12 | plistHall,plistMap,ID,mapId,name,nameres,hallres,hallname,badge,badger |
| `growtask` | XML | 0 | 14 | tasktype,res,day,id,value1,value2,item,funtype,name,des |
| `sign` | XML | 0 | 6 | type,day,price,rewardtype,rewardvalue,rewardnum |
| `role_unlock_money` | XML | 0 | 0 |  |
| `pink_trainer_item_add` | XML | 0 | 2 | type,Id |

**xml/item**（85）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `accelerate` | XML | 5978 | 3 | id,rank,type |
| `item` | XML | 5944 | 16 | Id,Type,Name,Desc,Icon,Card,Star,RankMax,Cost,Stack |
| `itemsource` | XML | 5941 | 4 | Id,Type,Value,DescID |
| `pink_equip_rank_add` | XML | 2980 | 2 | rank,type |
| `skillstone` | XML | 254 | 11 | resouse,id,NextID,DESC,PreID,gerID,coin,skillicon,skilllock,type |
| `general_partner_addpresent` | XML | 187 | 5 | star,ranklevel,hp_addpersent,attack_addpersent,enhance_addpercent |
| `LiBoxTemlete` | XML | 163 | 6 | liid,type,name,icon,star,value |
| `suit` | XML | 124 | 4 | id,name,type,group |
| `stone_exp` | XML | 120 | 2 | isgod,ispink |
| `speed_equip` | XML | 119 | 17 | id,speed,lvspeed,rankspeed,speedrate,lvspeedrate,rankspeedrate,atk,hp, |
| `super_trainer_equip_rank_level` | XML | 102 | 2 | levelid,needexp |
| `super_equip_rank_level` | XML | 102 | 2 | levelid,needexp |
| `super_stone_equip_rank_level` | XML | 102 | 2 | levelid,needexp |
| `super_stone_essence_rank_level` | XML | 102 | 2 | levelid,needexp |
| `super_speed_equip_rank_level` | XML | 102 | 2 | levelid,needexp |
| `reward_daily` | XML | 90 | 0 |  |
| `compose` | XML | 83 | 0 |  |
| `stone_essence_exp` | XML | 80 | 3 | isgod,ispink,type |
| `item_rank` | XML | 78 | 1 | quality |
| `trainer_item_rank` | XML | 78 | 1 | quality |
| `accelerate_rank` | XML | 78 | 1 | quality |
| `showGer` | XML | 57 | 2 | gertypeid,base |
| `rank_item_addpresent` | XML | 45 | 4 | star,ranklevel,hp_addpersent,attack_addpersent |
| `megaGer` | XML | 41 | 2 | gertypeid,iscanmega |
| `speed_equip_compose` | TSV | 37 | 6 | id	itemid1	itemid2	num	itemid3	gerid |
| `bg_speed_equip` | TSV | 36 | 3 | itemid	levelrate	rankrate |
| `showGerEffect` | XML | 35 | 2 | gertypeid,base |
| `blackgold_equip_rank_level` | XML | 32 | 2 | levelid,needexp |
| `trainer_skin` | XML | 29 | 21 | resource,Id,Male,Name,Head,Desc,Icon,roleResource,roleResource2,spineR |
| `trainer_skin_active2` | XML | 25 | 10 | Id,id,des,skill_icon,name,num1,num2,num3,num4,num5 |
| `trainer_skin_active1` | XML | 25 | 10 | Id,id,des,skill_icon,name,num1,num2,num3,num4,num5 |
| `dragonmine` | XML | 25 | 12 | resource1,resource2,resource3,enchant,gerResource,islandResource,resou |
| `trainer_skin_compose` | XML | 24 | 0 |  |
| `EnchantConsume` | XML | 20 | 4 | value,counsumeStoneNum,itemtypeid,number |
| `reward_level` | XML | 20 | 0 |  |
| `blackgold_equip_rank_cost` | XML | 18 | 2 | itemid,exp |
| `Item_UseTimes` | XML | 16 | 0 |  |
| `stone` | XML | 14 | 2 | index,level |
| `ger_assistant` | XML | 11 | 2 | index,level |
| `reward_title` | XML | 10 | 0 |  |
| `treasure_exp` | XML | 9 | 2 | exp,exp5 |
| `dragonaircraft` | XML | 9 | 8 | Id,Name,Desc,Icon,speed,nextid,typeid,num |
| `alubsiland` | XML | 8 | 2 | resource,Id |
| `conquerisland` | XML | 8 | 18 | start_our,start_enemy,boss_our,boss_our_name,boss_enemy_name,boss_enem |
| `diamond_quality` | TSV | 8 | 3 | id	title	star |
| `battle_trainer_attr` | XML | 7 | 17 | plist,type,unlocklv,name,trainerlv,lockdes,lvmax,des1,Icon,value1 |
| `battle_trainer` | XML | 7 | 5 | plist,type,unlocklv,lv,upcost |
| `dragonBox` | XML | 6 | 3 | Id,Name,Time |
| `item_hangup_use` | XML | 6 | 0 |  |
| `super_equip_rank_cost` | XML | 6 | 2 | itemid,exp |
| `megamine` | XML | 6 | 12 | attackImge,defenderImage,imageNormal,imageOuring,imageOured,imageEning |
| `super_trainer_equip_rank_cost` | XML | 5 | 2 | itemid,exp |
| `super_stone_rank_cost` | XML | 5 | 2 | itemid,exp |
| `ResetAwakeConsume` | XML | 5 | 3 | value,itemtypeid,number |
| `equip_dec_grade` | XML | 5 | 1 | exp |
| `ger_assistant_lock` | XML | 4 | 3 | pos,costnum,gold |
| `treasure_protected_item` | XML | 4 | 0 |  |
| `AwakeConsume` | XML | 3 | 4 | value,ConsumeSameGerNum,itemtypeid,number |
| `equip_decompose` | XML | 3 | 0 |  |
| `stone_z_essence_rank` | XML | 1 | 0 |  |
| `stone_level` | XML | 1 | 1 | isgod |
| `stone_essence_rank` | XML | 1 | 5 | level,star,value,isgod,ispink |
| `EnchantData` | XML | 1 | 2 | level,value |
| `stone_rank` | XML | 1 | 5 | level,star,value,isgod,ispink |
| `stone_z_essence_level` | XML | 1 | 0 |  |
| `EnchantTypeIcon` | XML | 1 | 6 | plist,typeFlag,name,IconFile,effect_equip,effect_general |
| `stone_essence_level` | XML | 1 | 1 | isgod |
| `stone_z_rank` | XML | 1 | 0 |  |
| `stone_z_level` | XML | 1 | 0 |  |
| `treasure_rank` | XML | 1 | 2 | level,value |
| `badge` | XML | 1 | 9 | areaid,name,badge,item,icon,bufftype,num,type,desc |
| `rank_item_perfect` | XML | 0 | 4 | Id,rank,des,item |
| `trainer_career` | XML | 0 | 10 | res1,type,lvmax,descimg,desc,lv,rank,num1,num2,icon |
| `legendary_item` | XML | 0 | 1 | itemid |
| `combine` | XML | 0 | 4 | coin,type,target,material |
| `stone_level_consume` | XML | 0 | 0 |  |
| `transformpink` | XML | 0 | 4 | itemid,pinkitemid,itemtype,itemnum |
| `egg_cultivate` | XML | 0 | 6 | res,star1,star2,time,itemid,img |
| `RandomCombine` | XML | 0 | 2 | star,cost |
| `ablusboat` | XML | 0 | 10 | Id,Name,Desc,Icon,speed,nextid,iconres,maxmember,typeid,num |
| `galacticamine` | XML | 0 | 6 | Id,Name,Resource,posx,posy,speed |
| `megaaircraft` | XML | 0 | 10 | limit,Id,Name,Desc,Icon,speed,nextid,iconres,typeid,num |
| `fruits` | XML | 0 | 3 | itemid,exp,isalpha |
| `pink_item_add` | XML | 0 | 2 | type,Id |
| `super_equip` | XML | 0 | 2 | type,value |

**xml/description**（69）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `enhance_level_cost` | XML | 600 | 1 | exp |
| `enhance_level_cost_pink` | XML | 600 | 1 | exp |
| `pokedex` | XML | 346 | 5 | id,gerID,area,shapecount,gerlight |
| `pokedex2` | XML | 346 | 5 | id,gerID,area,shapecount,gerlight |
| `accelerate_consume` | XML | 300 | 2 | value,exp |
| `enhance_pink_trianer_level_cost` | XML | 300 | 1 | exp |
| `enhance_trianer_level_cost` | XML | 300 | 1 | exp |
| `accelerate_consume_pink` | XML | 300 | 2 | value,exp |
| `skillstone_sort` | XML | 255 | 2 | itemid,lv |
| `ger_bgimg` | XML | 104 | 5 | gerid,gercard1,gercard2,gercard3,gercard4 |
| `tasklink` | XML | 100 | 0 |  |
| `email_content` | XML | 82 | 0 |  |
| `itematrribute` | XML | 80 | 3 | esouse,rgb,transformAttr |
| `itemtype` | OTHER | 67 | 0 |  |
| `equiptype` | XML | 61 | 0 |  |
| `config` | XML | 60 | 0 |  |
| `traineratrribute` | XML | 58 | 0 |  |
| `background_music` | XML | 37 | 0 |  |
| `legendary_item` | XML | 36 | 3 | item,legitem,costtype |
| `gameinfo` | XML | 33 | 0 |  |
| `general_atrribute` | XML | 18 | 0 |  |
| `ranking_overtime` | XML | 18 | 0 |  |
| `partner_unlock` | XML | 16 | 1 | descimage |
| `ger_skill_index_icon` | XML | 14 | 0 |  |
| `currency` | XML | 14 | 0 |  |
| `quality` | XML | 13 | 0 |  |
| `shopresult` | XML | 11 | 0 |  |
| `formation` | XML | 8 | 2 | descimage,desc |
| `enhance_star_ratio` | XML | 8 | 0 |  |
| `shop_setting` | XML | 7 | 0 |  |
| `treasure` | XML | 7 | 2 | ID,icon |
| `callgeneral_state_des` | XML | 6 | 0 |  |
| `taketreasure_result` | XML | 6 | 0 |  |
| `callgeneral_cost` | XML | 6 | 0 |  |
| `compose_state_animation` | XML | 6 | 0 |  |
| `mail_send_result` | XML | 6 | 0 |  |
| `mail_agree_friend_result` | XML | 6 | 0 |  |
| `fight_result` | XML | 6 | 0 |  |
| `enhance_item_result` | XML | 6 | 0 |  |
| `tasklinktype` | XML | 6 | 0 |  |
| `sp_color` | XML | 6 | 3 | r,g,b |
| `callgeneral_take_result` | XML | 5 | 0 |  |
| `compose_result` | XML | 5 | 0 |  |
| `callgeneral_refresh_result` | XML | 5 | 0 |  |
| `scramble_result` | XML | 5 | 0 |  |
| `useitem_result` | XML | 4 | 0 |  |
| `mail_more_result` | XML | 4 | 0 |  |
| `item_sell_result` | XML | 4 | 0 |  |
| `mail_quest_result` | XML | 4 | 0 |  |
| `chat_content` | XML | 4 | 0 |  |
| `countrytype` | XML | 4 | 0 |  |
| `cancelbreak_result` | XML | 4 | 0 |  |
| `item_quality_pic` | XML | 4 | 0 |  |
| `mail_delete_result` | XML | 4 | 0 |  |
| `mail_replay_result` | XML | 3 | 0 |  |
| `awakeunlock` | XML | 3 | 5 | UnlockGerRank1,UnlockGerRank2,UnlockGerRank3,UnlockGerRank4,UnlockGerR |
| `mail_rewardget_result` | XML | 3 | 0 |  |
| `callgeneral_openall_viplevel` | XML | 2 | 0 |  |
| `trspecail` | XML | 0 | 3 | trdes,trcondition,treffect |
| `activityFestival` | XML | 0 | 3 | FestivalID,FestivalIcon,festivalicon2 |
| `topone_chat` | XML | 0 | 0 |  |
| `springcharge` | XML | 0 | 5 | id,plist,icon,btnimg,img_bg |
| `farmbattle_message` | XML | 0 | 0 |  |
| `trimage` | XML | 0 | 2 | icon_normal,icon_change |
| `mega` | XML | 0 | 3 | gerID,megaGerID,rank |
| `team_richbox` | XML | 0 | 0 |  |
| `homeemail` | XML | 0 | 9 | type,name,bosscard,bosshead,emailhead,emailcontent1,emailcontent2,isen |
| `slots` | XML | 0 | 5 | id,num1,num2,num3,times |
| `trspecail_character` | XML | 0 | 1 | chades |

**xml/pic**（13）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `monster` | XML | 949 | 0 |  |
| `equip` | XML | 308 | 0 |  |
| `rolequip` | XML | 178 | 0 |  |
| `equip_weapon` | XML | 136 | 0 |  |
| `ger_qun` | XML | 108 | 0 |  |
| `ger_wei` | XML | 108 | 0 |  |
| `treasure` | XML | 87 | 0 |  |
| `stoneshow` | XML | 34 | 0 |  |
| `ger_shu` | XML | 28 | 0 |  |
| `ger_wu` | XML | 28 | 0 |  |
| `equip_treasure` | XML | 25 | 0 |  |
| `equip_defence` | XML | 19 | 0 |  |
| `equip_horse` | XML | 19 | 0 |  |

**xml/shop**（10）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `goods` | XML | 1336 | 0 |  |
| `shop` | XML | 101 | 0 |  |
| `payApp` | OTHER | 12 | 0 |  |
| `pay` | XML | 8 | 0 |  |
| `payzhibo` | XML | 8 | 0 |  |
| `payzww` | XML | 6 | 0 |  |
| `firstpay` | XML | 5 | 0 |  |
| `union_shop` | XML | 4 | 4 | Resource,GoodsType,GoodsPrice,GoodsTypeDes |
| `box` | XML | 0 | 0 |  |
| `shop_buy_coin` | XML | 0 | 3 | type,reward_typeid,value |

**xml/rpgmap**（10）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `rpg_conversation` | XML | 22 | 12 | conversationid,condition,actionname,text,sound,time,icon,name,eventid, |
| `rpg_shield` | XML | 6 | 1 | chapterid |
| `rpg_dungeon` | XML | 2 | 1 | dungeonid |
| `map_reouse` | XML | 0 | 2 | id,reouse |
| `map_event` | XML | 0 | 16 | eventtype,type,tyoe,id,posx,posy,nextchapterid,nextposx,nextposy,icon |
| `map_10002` | XML | 0 | 8 | type,chapterid,line,data,pos,id,itemid,num |
| `rpgicon` | XML | 0 | 3 | type,itemid,png |
| `rpgtrainer` | XML | 0 | 3 | type,eventid,spine |
| `rpgmaps` | XML | 0 | 6 | type,mapid,area,chapterid,name,ccbi |
| `map_10001` | XML | 0 | 10 | type,chapterid,pos_x,pos_y,line,data,pos,id,itemid,num |

**xml/pet**（10）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `pet_ger_exp` | TSV | 102 | 2 | level	exp |
| `pet_ger` | TSV | 53 | 7 | gerId	gerType	gerName	gerCard	gerDirection	gerSpine	gerIcon |
| `pet_ger_effect` | TSV | 53 | 3 | gerId	effectType	Desc |
| `pet_ger_rule` | TSV | 46 | 2 | ruleId	description |
| `pet_ger_uprank` | TSV | 31 | 8 | gerId	newGerId	task1	task2	task3	task4	task5	task6 |
| `pet_ger_eat` | TSV | 14 | 3 | itemid	Desc	FullValue |
| `pet_ger_raise_reward` | TSV | 12 | 10 | rewardid	rank2	reward1	rewardnum1	reward2	rewardnum2	reward3	rewardnum |
| `pet_ger_rank_reward` | TSV | 12 | 11 | rewardid	rank1	rank2	reward1	rewardnum1	reward2	rewardnum2	reward3	rew |
| `pet_ger_map` | TSV | 6 | 3 | mapId	unlockLv	Name |
| `pet_ger_unlock_ground` | TSV | 6 | 6 | groundId	groundName	groundRes	conditionType1	description	conditionValu |

**xml/alpha_ger_equip**（8）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `alphager_exp` | XML | 600 | 1 | exp |
| `alphaequip_soul_information` | TSV | 32 | 12 | id	type	quality	name	des1	num1	des2	num2	icon	effect		 |
| `alphaequip_rankrate` | TSV | 23 | 2 | level	success |
| `scroll_rate` | TSV | 13 | 2 | id	success |
| `alphager_breakMenuConfig` | TSV | 12 | 2 | gerTypeID	menuPic |
| `alphager_effect` | TSV | 11 | 4 | id	background	fronteffect	backeffect |
| `alphager_compose` | TSV | 10 | 8 | id	ger1	itemid1	itemnum1	ger2	itemid2	itemnum2	target |
| `alphaequip_soul_star` | TSV | 6 | 3 | quality	des	icon |

**xml/action**（8）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `skill_effect` | TSV | 834 | 6 | id	effect_id	ger_shape	skin_id	effect_name	effect_logic |
| `effect_spine_action` | TSV | 481 | 6 | id	action_id	ger_shape	skin_id	effect_name	back_effect_name |
| `action_change_show` | TSV | 241 | 13 | id	action_id	ger_shape	skin_id	sprite	spine	spine_ani	spine_ani_loop	f |
| `action_logic` | TSV | 102 | 4 | id	actionID	logicName	comment |
| `effect_logic` | TSV | 20 | 4 | id	effectID	logicName	comment |
| `action_change_show_alphager` | TSV | 11 | 4 | id	action_id	ger_typeid	skin_id |
| `action_ext` | TSV | 4 | 2 | actionid	isresetcontinue |
| `action` | XML | 0 | 19 | actionID,actionFlipName,moveTime,moveType,actionName,actionTime,action |

**xml/prayger**（7）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `prayger_totem_lv` | TSV | 53 | 11 | totem_lv	lvup_cost_item	lvup_cost_num	totem_1_attr_id	totem_1_attr_val |
| `prayger_ger_lv` | TSV | 30 | 2 | ger_star	starup_cost |
| `prayger_ger_skill` | TSV | 30 | 7 | skill_type	skill_name	skill_desc	value_type	skill_effect_value	skill_v |
| `prayger_totem_position` | TSV | 10 | 2 | totem_id	totem_position |
| `prayger_totem_resonance` | TSV | 7 | 5 | resonance_lv	condition	affect_1	affect_2	max_up |
| `prayger_gers` | TSV | 6 | 4 | ger_id	ger_name	ger_path	ger_fragment |
| `prayger_totem_type` | TSV | 6 | 3 | totem_type	totem_name	totem_path |

**xml/camp**（7）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `camp_level` | TSV | 73 | 2 | id	des |
| `camp_sale` | TSV | 26 | 14 | id	name	typeid	icon	price	time	sale	cuttime	output	level	des	gerid	ico |
| `camp_land` | TSV | 18 | 5 | landID	typeID	level	coin	manure |
| `buff_des` | TSV | 10 | 3 | id	des	nubtype |
| `camp_mission` | TSV | 8 | 2 | id	picture |
| `camp_choose` | TSV | 6 | 3 | id	icon	des1 |
| `camp_adventer` | TSV | 5 | 3 | id	level	coin |

**xml/campaign**（7）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `campaign_chapter` | XML | 347 | 18 | ID,name,speedback,speedfloor,speednear,backmusic,path,des,dungeonid,ge |
| `campaign_conversation` | XML | 42 | 7 | conversationid,condition,target,actionname,text,sound,time |
| `campaign_conversation_songshen` | XML | 42 | 7 | conversationid,condition,target,actionname,text,sound,time |
| `campaign_area` | XML | 5 | 8 | res1,res2,res3,areaid,name,back,backlock,chapterid |
| `campaign_reward_icon` | XML | 4 | 0 |  |
| `campaign_event` | XML | 0 | 6 | eventtype,actionname,res,rewardtype,rewardvalue,rewardnum |
| `campaign_event_songshen` | XML | 0 | 6 | eventtype,actionname,res,rewardtype,rewardvalue,rewardnum |

**xml/union**（7）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `union_technology` | XML | 2004 | 10 | techid,techtype,techname,union_level,level,maxlevel,techicon,techdescr |
| `union_dungeon` | XML | 41 | 7 | dun_id,dun_name,dun_ico,description,id,boss_name,boss_ico1 |
| `union_technology_typedes` | XML | 24 | 0 |  |
| `union_technology_grade` | XML | 16 | 0 |  |
| `union_level_exp` | XML | 8 | 1 | exp |
| `unionwar_report_richbox` | XML | 0 | 0 |  |
| `union_logo_richbox` | XML | 0 | 0 |  |

**xml/campdefense**（6）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `campdefense_monster` | TSV | 14 | 11 | monsterid	class	name	spine	defaultskin	skin1	skin2	skin3	skin4	default |
| `campdefense_skill` | TSV | 14 | 8 | skillid	skillname	skilldesc	cast_effect	bullet_effect	bullet_logic	hit |
| `campdefense_buff` | TSV | 13 | 3 | id	name	desc |
| `campdefense_classcounter` | TSV | 10 | 9 | class	class1	class2	class3	class4	class5	class6	class7	class8 |
| `campdefense_effect` | TSV | 10 | 10 | id	effect	tips	heart1	heart4	heart8	heartimg	debuffeffect	tipsbg	heart |
| `campdefense_classadd` | TSV | 8 | 5 | num	damageadd	counteradd	vdamageadd	vcounteradd |

**xml/maze**（6）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `maze_landform` | TSV | 213 | 376 | mapID	101	201	301	401	501	601	701	801	901	1001	1101	1201	1301	1401	150 |
| `maze_landform_survival` | TSV | 213 | 376 | mapID	101	201	301	401	501	601	701	801	901	1001	1101	1201	1301	1401	150 |
| `maze_mapInfo` | TSV | 212 | 4 | mapId	countX	countY	themeId |
| `maze_resource` | TSV | 138 | 6 | resID	sprite	spine	effect1	effect2	deadAnimation |
| `maze_eventdes` | TSV | 23 | 5 | 锘縤d	type1	type2	des1	des2 |
| `maze_theme` | TSV | 9 | 4 | themeId	effect_1	effect_2	effect_3 |

**xml/secret**（6）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `secret_ico_frame` | TSV | 114 | 2 | item_id	item_frame |
| `secret_exp` | TSV | 114 | 3 | item_id	item_base_exp	item_quality |
| `secret_levelup` | TSV | 62 | 5 | item_level	item_exp1	item_exp2	item_exp3	item_exp4 |
| `secret_attrup` | TSV | 30 | 6 | attrt_type	attr_formula	coefficient1	coefficient2	coefficient3	coeffic |
| `secret_star` | TSV | 6 | 2 | item_star	rarity |
| `pay_totem` | TSV | 4 | 3 | 锘縤d	payid	price |

**xml/ger_exclusive**（5）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `equip_exp` | TSV | 402 | 5 | id	star_id	level	max_exp	acc_exp |
| `ger_pink_equip` | TSV | 295 | 6 | equip_id	ger_typeid1	ger_typeid2	ger_typeid3	ger_typeid4	ger_typeid5 |
| `equip_attr` | TSV | 274 | 10 | item_id	resource	type_1	formula_1	type_2	formula_2	type_3	formula_3	ty |
| `equip_to_ger` | TSV | 274 | 2 | item_id	ger_id |
| `suit_attr` | TSV | 70 | 10 | id	ger_id	suit_star	des	skill_name	spine_name	spine_skin	spine_up	spin |

**xml/themeboss**（5）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `themeboss_equip` | TSV | 311 | 2 | itemid	typeid |
| `themeboss_donate` | TSV | 16 | 11 | id	photo	type	star	typeid	pink	title	point	red	green	BLUE |
| `themeboss_activity` | TSV | 12 | 7 | id	name	ccb	boss	ccb2	ccb3	ccb4 |
| `themeboss_qte` | TSV | 10 | 3 | id	percentage	point |
| `themeboss_boss` | TSV | 4 | 2 | id	boss |

**xml/alphager_enormous**（5）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `enormous_exp` | TSV | 153 | 2 | level	exp |
| `enormous_attr` | TSV | 152 | 23 | level	attr_type1	attr1	attr_type2	attr2	attr_type3	attr3	attr_type4	at |
| `enormous_materials` | TSV | 30 | 4 | id	ger_typeid	materials	exp |
| `enormous_skill` | TSV | 12 | 5 | id	ger_typeid	skill_des	skill_des3	unlock_third |
| `enormous_skin` | TSV | 12 | 2 | id	ger_skinid |

**xml/home**（4）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `homecirrus` | XML | 9 | 15 | pos,id,Name,rolelv,cirruslv,minlv,ger1,ger2,ger3,ger4 |
| `hometask` | XML | 8 | 5 | Quility,id,Name,name,Desc |
| `home` | XML | 4 | 9 | state,type,name,label,level,function,image,typeid,num |
| `home_state` | XML | 3 | 4 | state,background,typeid,num |

**xml/mineisland**（4）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `mineresource` | TSV | 95 | 6 | resurceid	resouceimage	resourcename	resourcesize	resx	resy |
| `mineisland` | TSV | 13 | 12 | mapid	mapccb	resource1	resource2	resource3	resource4	resource5	resourc |
| `minerankreward` | TSV | 12 | 13 | 锘縤d	rankstart	rankend	icon	name	rewarditemid1	rewarditemcount1	rewardi |
| `minerankreward_union` | TSV | 11 | 13 | id	rankstart	rankend	icon	name	rewarditemid1	rewarditemcount1	rewardit |

**xml/happyland**（4）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `general` | TSV | 113 | 3 | ger_id	ger_zone	ger_weight |
| `zone` | TSV | 16 | 4 | zone_id	zone_name	zone_node	zone_bgpath |
| `newball` | TSV | 6 | 6 | ball_id	ball_name	ball_icon	ball_probability	use_warning	ball_skin |
| `ball` | TSV | 6 | 6 | ball_id	ball_name	ball_icon	ball_probability	use_warning	ball_skin |

**xml/profession_coordination**（4）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `position_level` | TSV | 608 | 8 | id	position_id	level	level_exp	rank	level_max	attr_type	attr_value |
| `position_to_ger` | TSV | 59 | 26 | 锘縤d	ger_id	position_id_1	position_name_1	position_image_1	level_up_tal |
| `item_exp` | TSV | 8 | 2 | type_id	type_exp |
| `ger_exp` | TSV | 7 | 63 | gerimportance	ger_rank_0	ger_0_exp	ger_rank_1	ger_1_exp	ger_rank_2	ger |

**xml/foods**（4）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `cooking` | XML | 0 | 5 | type,lv,exp,itemid,value |
| `moods` | XML | 0 | 4 | id,desc1,desc2,desc3 |
| `talks` | XML | 0 | 2 | id,desc |
| `foods` | XML | 0 | 5 | foodid,exp,type,itemid,value |

**xml/crossfog**（4）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `fog_exploration` | TSV | 53 | 4 | id	time	speed	scene_speed |
| `fog_achievement_reward` | TSV | 35 | 13 | id	scene	type	num	name	rewarditemid1	rewarditemcount1	rewarditemid2	re |
| `fog_rank_reward` | TSV | 10 | 13 | id	rankstart	rankend	icon	name	rewarditemid1	rewarditemcount1	rewardit |
| `fog_exploration_main` | TSV | 8 | 12 | id	scene	itemId1	itemId2	Invincible_time	Invincible_point	integral5	in |

**xml/church_reprint**（4）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `churchReprint_exp` | TSV | 795 | 5 | id	item_id	item_num	isGer	max_exp |
| `churchReprint_ballexp` | TSV | 10 | 4 | id	ball_id	ball_exp	ball_spine |
| `churchReprint_recharge` | TSV | 9 | 7 | id	recharge	ball_1_num	ball_2_num	payid	img_1	img_2 |
| `churchReprint_compose` | TSV | 8 | 6 | id	ball_1	ball_1_num	compose_item	compose_item_num	ball_2 |

**xml/lucky_dice**（3）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `lucky_dice_grid_2` | TSV | 30 | 4 | id	level	location_x	location_y |
| `lucky_dice_grid_1` | TSV | 17 | 4 | id	level	location_x	location_y |
| `lucky_dice_game` | TSV | 5 | 6 | id	show_icon	choose_bg_1	choose_bg_2	scene_bg	choose_down_bg |

**xml/tutorial**（3）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `tutorial_init` | OTHER | 5 | 0 |  |
| `tutorial` | XML | 0 | 5 | standalone,id,part,sound,comp |
| `functionTutorial` | XML | 0 | 7 | standalone,firstid,endid,part,id,sound,comp |

**xml/skill**（3）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `skill` | TSV | 1485 | 5 | skillID	skillName	skillIcon	damageType	skillDescription |
| `awakeSkill` | XML | 192 | 7 | skillID,skillName,skillRank,skillIcon,skillDescription,value1,value2 |
| `roletalent` | XML | 40 | 17 | talentid,posx,posy,icon,icon1,rankcost,name,name1,needid,needpoint |

**xml/farmbattle**（3）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `farmbattle_buff` | TSV | 89 | 13 | ID	buffid	payID	area	icon	charge_num	duration	Description	rate	name	De |
| `farmbattle_resource` | TSV | 9 | 39 | ID	entrance	chooseteam	choosemanul	manual	manualunit	rank	bird_message |
| `farmbattle_charge` | TSV | 6 | 3 | charge	energybuy	bufftime |

**xml/formation**（3）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `formation_slot` | TSV | 31 | 10 | id	stype	star	slot1	slot2	slot3	slot4	slot5	slot6	slot7 |
| `formation_effect` | TSV | 22 | 10 | ID	formationid	effectid	desc0	desc1	stype1	stypeneed1	stype2	stypeneed |
| `formation_poor` | TSV | 18 | 28 | id	attr1	min_val1	max_val1	attr2	min_val2	max_val2	attr3	min_val3	max_ |

**xml/medal**（3）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `medal_handbook_list` | TSV | 93 | 21 | id	medal_id	item_id	type	quality	mystic	subtype	name	des	effect_type	e |
| `medal_skill` | TSV | 33 | 6 | id	action_id	skill_id	skill_name	damage_type	skill_description |
| `medal_combination` | TSV | 10 | 5 | id	combination_type	combination_name	combination_compose_medal	combina |

**xml/technic_match**（3）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `technic_match_recharge` | TSV | 10 | 6 | id	payid	recharge	send_num1	send_num2	img |
| `technic_match_game` | TSV | 7 | 10 | id	main	scene	itemId1	itemId2	itemId3	itemId4	itemId5	itemId6	rod |
| `technic_match` | TSV | 4 | 34 | id	time	player_speed	item_speed1	item_speed2	item_speed3	item_speed4	a |

**xml/bounty**（2）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `bountyrreward` | XML | 31 | 4 | rewardid,rewardtype,rewardvalue,rewardnum |
| `bounty_dungeon` | XML | 4 | 12 | resource,dun_id,dun_name,dun_ico,description,id,boss_name,boss_ico1,re |

**xml/animation_state**（2）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `animation1` | TSV | 5 | 6 | id	name	isloop	rate	translate	condition |
| `all_animation` | TSV | 3 | 3 | id	res	startAni |

**xml/airplane_skill**（2）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `airplane_skill` | XML | 60 | 14 | Pileumrecourse,id,name,icon,icon1,level,desc,passive,bufftype,ccbfiles |
| `plane_couple_effect` | TSV | 3 | 8 | id	plane1	plane2	effect1	effect2	effect3	same_side	distance |

**xml/dictionary**（2）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `pokemen_des` | TSV | 15 | 3 | 锘縤d	description1	description2 |
| `pay_dictionary` | TSV | 5 | 7 | 锘縤d	payid	icon	gold	extreward	bonus	price |

**xml/sPractice**（2）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `instructor` | TSV | 48 | 2 | instructor_id	instructor_attr |
| `sPractice` | TSV | 9 | 6 | sPractice_id	sPractice_name	camp_name	camp_icon	camp_bg	camp_effect_co |

**xml/wchat**（2）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `wchat` | TSV | 110 | 9 | id	type_id	emo_type	emo_id	key	bt_pic	emo_bt	emo_pic	emo_ccb |
| `wchat_pao` | TSV | 20 | 15 | id	pao_id	pao_icon	9sprite	left_1_0	left_1_1	left_2_0	left_2_1	right_1 |

**xml/elimination**（2）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `chapter` | TSV | 22 | 8 | chapter_id	zone_name	chapter_name	chapter_openLevel	chapter_img	chapte |
| `block` | TSV | 16 | 6 | block_id	block_name	block_img	block_bottom	block_sound	block_effect |

**xml/ger_intelligence**（2）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `ger_intelligence_level` | TSV | 88 | 4 | level	exp	desc	attr_addition |
| `ger_intelligence_item` | TSV | 4 | 2 | itemid	exp_addition |

**xml/evilorg**（1）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `evilorg_bossType` | XML | 8 | 0 |  |

**xml/mirage**（1）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `mirage_expend` | TSV | 6 | 3 | mGerRank	itemID	needCount |

**xml/ger_evolution**（1）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `evolution_more` | TSV | 5 | 4 | id	gerTypeID1	gerTypeID2	rank |

**xml/blackgold**（1）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `blackgold_general` | TSV | 20 | 18 | targetGerID	sourceGerID	sourceType1	sourceID1	sourceRank	sourceNum1	so |

**xml/subsystem**（1）

| 表 | 格式 | 行≈ | 列/属性 | 首行/字段 |
|---|---|---|---|---|
| `god_list` | XML | 17 | 2 | pos,DungeonID |

