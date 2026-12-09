# DAT12 音频名称表 —— 结构、与 PSPSND / PSPBGM 的对应关系、中文译名与用法

> **本版修订（v0.12.2）的要点**
>
> 1. 旧版第 3 节「Sec0（3013 项）→ PSPSND（2923 样本）按序一对一对齐」**是错的**。
>    用户指出「PSPSND 并非直接按 DAT12 顺序排列」，经复核后确认成立：
>    从 section 19 开始序数映射就整体错位。
> 2. 真正的「名称 → 样本」映射来自 **DAT10**（3013 条 cue 记录）
>    + 每个 PSPSND 段内的 **PPTN 程序表**（note 区间 → PPVA 记录号）。
> 3. DAT12 头部两处计数以前读错（把指针当成了计数），本版一并修正。
> 4. 解析结果：**2977 条 cue 指向真实音频**、7 条指向全零记录槽、29 条为占位符
>    （28 条名字含 `DUMMY` 的占位 + 1 条 `section_id = 0xFFFF`）。

---

## 1. DAT12 在 DAT.BIN 里的位置与容器结构

`DAT.BIN` 第 12 号槽（社区编号 DAT12），解码后 **78,704 字节**。

> 槽号约定：本文件用**容器槽号**（0 起，小端那份）。社区 `.map` 里把它叫
> `DAT[14] TXT_..._Audio_Names` 之类的编号是 `槽号 + 2`，两者只差 2，
> 本文一律用容器槽号。

### 1.1 头部（16 字节，小端）

| 偏移 | 类型 | 值（实测） | 含义 |
|---|---|---|---|
| `+0x00` | u32 | `2` | 段数 |
| `+0x04` | u32 | `0x103BC` | 尾部重定位表的偏移 |
| `+0x08` | u32 | `0x1C` | 段 0 的负载偏移 = 名称指针表 |
| `+0x0C` | u32 | `0x1C` | （与 `+0x08` 相同，段 0 的描述符首字段） |
| `+0x10` | u32 | `3013` | **段 0 的项数** |
| `+0x14` | u32 | `0x10078` | 段 1 的负载偏移 = BGM 名指针表 |
| `+0x18` | u32 | `41` | **段 1 的项数** |
| `+0x1C` | — | — | 段 0 负载开始 |

> 旧版把 `+0x0C`、`+0x10` 一起读成一个大数（12080 / 65656），那是把
> 「指针」当成了「计数」。真正可用的读法是
> `ShadeSectionDesc { u32 section_offset; u32 item_count; }`，
> 段 0 = `(0x1C, 3013)`、段 1 = `(0x10078, 41)`。

### 1.2 段 0：3013 个名称指针

`0x1C` 起 **3013 个 u32**，每个都是「相对文件头、需要在加载时加基址」的指针，
指向 `0x2F44` 之后的字符串池。字符串以 `\0` 结尾，编码是 **CP932（Shift-JIS）**。

样例：

```
names[0]    = SE_SYS_CMN_CURSOR
names[1]    = SE_SYS_CMN_OK
names[8]    = SE_INDEX_CHRSEL_PAPER
names[508]  = VCE_TOMA_IDENTIFY
names[1385] = S1_2B_0050_KANZ
names[2922] = VCE_BTLSPC_KANZ_TSUC_1
names[2923] = VCE_BTLSPC_KANZ_ITSU_0
names[3012] = ""                       ← 空串（指针非 0，但长度为 0）
```

### 1.3 段 1：41 个 BGM 名指针

`0x10078` 起 41 个 u32，指向 `0x1011C..0x103B0` 的短字符串：

```
BGM_INDEX_TITLE, BGM_INDEX_MENU, BGM_INDEX_CHRSEL,
BGM_INDEX_BTL01 … BGM_INDEX_BTL07,
BGM_INDEX_TRAINING, BGM_INDEX_FINISH, BGM_INDEX_BTLWON, BGM_INDEX_BTLLOST,
BGM_INDEX_VS, BGM_INDEX_LOADEND, BGM_INDEX_ENDING,
BGM_INDEX_ADV01_DAYS … BGM_INDEX_ADV16_FLOAT,
BGM_INDEX_DUMMY06 … BGM_INDEX_DUMMY10,
（第 41 项：指针为 0）
```

### 1.4 尾部重定位表

`0x103BC`：

```
u32 count = 3052
u32 slots[3052]        ← 升序、唯一的「需要加基址」的 u32 槽位偏移
```

其中 **3012 个**落在 `0x1C..0x2F28`（名称指针表，`names[3012]` 的指针为 0 故未登记），
**40 个**落在 `0x10078..0x10114`（BGM 指针表，最后一项为 0 故未登记）。

> 这就是引擎加载 DAT 时的 `DAT_Sub_47E0` 那两行做的事：
> `for (i=0;i<N;i++) *(block + 0x0C + 8*i) = block + *(block + 0x0C + 8*i);`
> ——把相对偏移改成绝对指针。

### 1.5 关于 `0xBC5` 那张「41 项平行表」

旧版曾把它记成「与 BGM 平行的第二张表」，**这个观察是错的**：
`0xBC5` 一带其实是段 0 指针表的中间部分（`0xBC8` = `T1[747]` = `VCE_ACEL_OD_1`），
那些 `6a 00 00 40` 只是因为按 3 字节错位切开而看着像「bank + offset」。

---

## 2. Sec1（41 项）→ PSPBGM（40 轨）：**下标一一对应**

`PSPBGM.BIN` 有 40 条轨道，DAT12 段 1 有 41 个 BGM 名（末项为空）。
`BGM_INDEX_*` 的第 n 项即 PSPBGM 的第 n 轨 —— 这条**没有变**，仍然成立。

| PSPBGM 轨 | DAT12 名 | 备注 |
|---|---|---|
| 0 | `BGM_INDEX_TITLE` | 标题 |
| 1 | `BGM_INDEX_MENU` | 菜单 |
| 2 | `BGM_INDEX_CHRSEL` | 角色选择 |
| 3–9 | `BGM_INDEX_BTL01..07` | 战斗曲 7 首 |
| 10 | `BGM_INDEX_TRAINING` | 训练 |
| 11 | `BGM_INDEX_FINISH` | 决胜 |
| 12 | `BGM_INDEX_BTLWON` | 胜利 |
| 13 | `BGM_INDEX_BTLLOST` | 败北 |
| 14 | `BGM_INDEX_VS` | 对战 |
| 15 | `BGM_INDEX_LOADEND` | 读盘结束 |
| 16 | `BGM_INDEX_ENDING` | 结局 |
| 17–32 | `BGM_INDEX_ADV01_DAYS` … `ADV16_FLOAT` | 剧情 16 首 |
| 33–37 | `BGM_INDEX_DUMMY06..10` | 空槽 |
| 38–39 | （空） | 末轨无名 |

> 第 15 轨的音频在容器里出现了 8 份拷贝（轨 15/29/30/35–39 内容完全相同），
> 那是游戏为多个场景复用同一首曲子做的冗余，不是 DAT12 的问题。

---

## 3. Sec0（3013 项）→ PSPSND（2124 段 / 2923 样本）：**不是按序一一对应**

### 3.1 为什么旧结论看起来像是成立的

旧版用了三条「粗粒度自洽」的证据：

1. `SE_` 前缀共 508 条，而序数 508 之后恰好全是 `VCE_` 开头；
2. `VCE_` 段里每个「角色 + 动作」的组合恰好出现一次；
3. `S1_..S7_` 段全是 `rate = 32000`。

这三条都成立，**但只说明「名称表按 SE → 语音 → 剧情 分段排序」，
不说明「第 n 个名字 = 第 n 个样本」**。

真正的反例（旧文档里就有、但被忽略了）：若按序数映射，
`section 5` 的第 0 个样本（**0.08 秒**的短促音）会被命名成
`SE_INDEX_CHRSEL_DUMMY10`，而 DAT10 明确说这一段是
`SE_INDEX_PNOTE_COUNTUP / SCOREUP / RANKUP` —— 显然 0.08 秒的「计数上升音」
才是 `COUNTUP`。

从 `section 19` 起错位开始放大：那一段的 15 个样本实际上是
`SE_BTL_INDEX_BLOCK_OK / UNISON_START / UNISON_LOOP / CRACK / ODOK / ODLVUP /
OVERDRIVE / FINISH / ASSIST_OK / IDENTIFY / DOR_START / DOR_LOOP / GLASS /
BLOCK / FASTTRICK`，而序数映射会把 `SE_HIT_*` 之类塞进来。

**结论：用户是对的 —— PSPSND 的样本顺序与 DAT12 的名称顺序无关。**

### 3.2 真正的映射：DAT10 cue 记录 + PPTN 程序表

#### 3.2.1 DAT10

`DAT.BIN` 第 10 号槽，解码 **48,896 字节**：

```
+0x00  u32  2           段数
+0x04  u32  0xBEFC      尾部表偏移
+0x08  u32  0x1C        段 0 负载（= 3013 条 cue 记录）
+0x0C  u32  0xBC6C      段 1 负载（= 41 条 BGM 属性）
+0x10  u32  41          段 1 项数
+0x14  u32  0x1C
+0x18  u32  0xBC5       ← 段 0 的「项数 × 16 + 1」= 3013*16+1，不是 count
+0x1C  ...   3013 × 16 字节 cue 记录
```

> `0x1C + 3013*16 = 0xBC6C`，与段 1 的偏移精确吻合 —— 这是布局正确的硬证据。

每条 cue 记录 16 字节（小端）：

| 偏移 | 类型 | 含义 |
|---|---|---|
| `+0x00` | u16 | `section_id` —— **1 基**的 PSPSND 段号 |
| `+0x02` | u16 | `kind` —— `0` = SE（509 条）、`1` = 语音/剧情（2504 条） |
| `+0x04` | u16 | `prgno` —— 恒 0 |
| `+0x06` | u16 | `note` —— SE：用于在程序表里查区间；语音：直接是 PPVA 记录号 |
| `+0x08` | u16 | 恒 0 |
| `+0x0A` | u16 | `volume` —— 100 或 200 |
| `+0x0C` | u16 | `pitch` —— 127 为正常，另有 120 / 110 / 102 / 85 等 |
| `+0x0E` | u16 | 恒 0 |

原始字节样例：

```
SE_SYS_CMN_CURSOR     01 00 | 00 00 | 00 00 | 24 00 | 00 00 | 64 00 | 78 00 | 00 00
VCE_TOMA_BLOCK        38 00 | 01 00 | 00 00 | 00 00 | 00 00 | C8 00 | 7F 00 | 00 00
VCE_TOMA_CALL_TSUC    4F 00 | 01 00 | 00 00 | 01 00 | 00 00 | C8 00 | 7F 00 | 00 00
S1_4A_0200_TOMA       65 02 | 01 00 | 00 00 | 00 00 | 00 00 | C8 00 | 7F 00 | 00 00
```

> 警示：这 16 字节极易看错位（我最初连续 5 次把 volume/pitch 当成 slot）。
> 要按字节序号打印后再下结论。

#### 3.2.2 PSPSND 段内的 PPTN 程序表

每个 PSPSND 段的布局：

```
段起始 +0x00  0x20 字节前缀
段起始 +0x20  PPHD（56 字节）      +0x14 → PPTN 相对偏移
                                   +0x18 → PPVA 相对偏移
             PPTN                  'PPTN' | size | 0x60 | -1 | 0 | prog_last | -1 | -1
                                   +0x20 起：prog_last+1 个程序项，每项 0x60 字节
             PPVA                  目录头 + 16 字节记录表（off / rate / size / -1）
             音频                   起点 = 段起始 + (content_len − max(off+size))
```

> `prog_last` 与 PPVA 头里的 `last` 是同一套惯例：**它是「最后一条的下标」，不是条数**，
> 所以程序项实际有 `prog_last + 1` 条。证据：对全部 2124 段检查 `PPVA − PPTN − 0x20`，
> **2121 段正好等于 `(prog_last+1) × 0x60`**（另 2 段等于 `prog_last × 0x60`，
> section 26 为 `0x180`）。早期按 `prog_last` 条读取会**丢掉每段最后一条程序项**，
> 这正是「一部分 `SE_HIT_*` / `SE_FOOT_*` / `SE_BTL_INDEX_*` 找不到名字」的根因。

程序项（`PPTN+0x20 + 0x60*k`）用到两个字段：

| 偏移 | 类型 | 含义 |
|---|---|---|
| `+0x00` | u32 | **PPVA 记录号** |
| `+0x04` | u32 | 音量 |
| `+0x10` | s16 | `note_lo` |
| `+0x14` | s16 | `note_hi` |

#### 3.2.3 解析规则（与引擎一致）

```
cue = DAT10[i]
sec = 段[cue.section_id - 1]

if cue.kind == 1:                 # 语音 / 剧情
    record = cue.note
else:                             # SE
    record = None
    for prg in sec.programs:      # 逐项比较，取第一个命中
        if prg.note_lo <= cue.note <= prg.note_hi:
            record = prg.record
            break

sample = sec.samples[record]      # 按记录号（PPVA 索引）取，不是按序数
```

**关键点**：`record` 是 **PPVA 记录号**，也就是 `Sample.index`；
而列表里显示的「段内第几个样本」是 `real_index`（`samples` 数组下标）。
两者不同 —— 段 0 的真实记录号是 `0,2,3,4,5,12,13,14,15`（中间有空洞）。

### 3.3 引擎代码证据

| 函数 | vaddr | 关键行为 |
|---|---|---|
| `SND_LoadSe` | — | `rec = *(0x08844AB64 + seno*16)`；`lh s5,0(v1)` 取 `section_id`；`FSYS_SafeReadFile(file_id=5, asset_id=section_id)` 整页读入；`Shade_SeRegist` 后句柄存 `0x0884A740 + page*8` |
| `SND_PlaySe` / `SND_PlaySe_2` | — | `lh a1,4(v1)` = prgno、`lh a2,6(v1)` = note → `PSP_SeGetPhdAttr_2(page, prgno, note, …)` |
| `PSP_SeGetPhdAttr` / `_2` | — | 校验 `PPHD/PPTN/PPVA` 魔数；**程序表在 `PPTN+0x20`、每项 `0x60`**；比较 `note_lo <= note <= note_hi`；命中项首字段 = PPVA 记录号 |
| `SND_PlayVoice` | — | 只用 `lh a1,0(v1)` = `section_id`，**不查程序表**（对应 `kind == 1`） |

段 184 的程序表是最直观的证据：

```
record: 0  1  2  3  4  2  5  1  6  ...
note:   0  1  2  3  4  5  6  7  8  ...
```

于是 `SE_ADV_02_BLOW2`（note 2）与 `SE_ADV_05_PUSH`（note 5）**共用同一个记录 2**，
`SE_ADV_07_DOWN2`（note 7）与 `SE_ADV_01_BLOW1`（note 1）共用记录 1。

### 3.4 统计与边界情况

| 分类 | 条数 | 说明 |
|---|---|---|
| **mapped** | **2977** | program（或 `kind == 1` 直接用的 note）指向真实存在且有音频的 PPVA 记录 |
| empty-record | 7 | program 指向的记录是「全零槽」（`off = 0`、`size = 0`）——数据里本来就是静音 |
| placeholder | 28 | 名字含 `DUMMY` 的占位 cue：它们的 note 在该段程序表里没有条目（真的没有音频），同时按约定也不参与显示名 |
| no-section | 1 | `section_id = 0xFFFF`（表尾终结记录） |

按名字覆盖的样本数：

- 命名到 **2772 个样本**（`2772 / 2923`）；
- **21 个样本被多条 cue 共用**，例如：
  - `(16, 0)`/`(17, 0)`/`(18, 0)` 各被 **22 条** cue 共用 —— `SE_FOOT_MUD_*` /
    `SE_FOOT_GRASS_*` / `SE_FOOT_SHALLOWS_*` 的 walk / run / landing / down 全是
    同一个样本，靠播放参数区分；
  - `(15, 0)`/`(15, 1)` 各 10 条（`SE_FOOT_STONE_WALK/RUN00..09` 交替两个样本）；
  - `(55, 0)` 6 条、`(19, 0)` 3 条（`SE_BTL_INDEX_BLOCK_OK` / `HEATUP` /
    `UNISON_CUTIN` 共用）；
  - `(55, 10)`..`(55, 19)` 是 `VCE_TOMA_ACT_01` / `VCE_TOMA_ACT_1` 这类**新旧别名**。
- **151 个样本没有任何名称**（例如段 5 的 `#3`、段 20 的 `#0..#3`、段 22 的
  `#8/#10/#11`）：原版数据里就没有非占位 cue 引用它们，或只被 `DUMMY` 引用。

7 条指向全零槽的 cue（**真实数据如此，不做回退猜测**）：

| cue 序号 | 段（1 基） | note | program 记录号 | 名字 |
|---|---|---|---|---|
| 204 | 21 | 42 | 4 | `SE_TOMA_ATK_FOOTSTEP` |
| 228 | 25 | 36 | 6 | `SE_ACEL_ATK_STEP` |
| 229 | 25 | 37 | 3 | `SE_ACEL_ATK_KICK` |
| 364 | 42 | 40 | 4 | `SE_ITSU_PART_ROLL_SPEAR` |
| 371 | 43 | 37 | 1 | `SE_KAZA_ATK_FLIP` |
| 374 | 43 | 40 | 4 | `SE_KAZA_ATK_SHOT_IMPACT` |
| 378 | 43 | 44 | 8 | `SE_KAZA_ATK_POD_BURST` |

> 这不是解析缺陷：原版数据里就是「多名字共用一个音频」+「一部分音频没有被任何
> cue 引用」。编辑器里前者显示为 `A / B / C`，后者显示 `-`。

### 3.5 已验证样例

| DAT12 名 | 解析结果 | 时长 |
|---|---|---|
| `SE_SYS_CMN_CURSOR` | sec 0 record 0 | 0.042 s |
| `SE_SYS_CMN_OK` | sec 0 record 2 | 1.337 s |
| `SE_INDEX_CHRSEL_PAPER` | sec 1 record 0 | 0.50 s |
| `SE_INDEX_PNOTE_COUNTUP` | sec 5 record 0 | 0.08 s |
| `SE_HIT_BLOW_A..D` | sec 6 record 0..3 | 0.36 / 0.42 / 0.60 / 0.82 s |
| `SE_HIT_SLASH_A/B` | sec 7 record 0/1 | — |
| `VCE_TOMA_BLOCK` | sec 55 record 0 | 0.50 s |
| `VCE_TOMA_CALL_TSUC` | sec 78 record 0 | — |
| `S1_4A_0200_TOMA` | sec 612 record 0 | 5.62 s |
| `VCE_BTLSPC_KANZ_TSUC_1` | sec 2034 record 0 | 6.19 s |

---

## 4. 命名文法

### 4.1 四类前缀

| 前缀 | 条数 | 含义 |
|---|---|---|
| `SE_` | 508 | 音效（系统、UI、战斗、命中、剧情环境音…） |
| `VCE_` | 877 | 角色语音（按角色 + 动作命名） |
| `S<章>_` | 1627 | 剧情语音（`S1_..S7_`，随章节） |
| `DUMMY` | 138 | 空槽占位（无音频） |

### 4.2 `SE_` 的构成

```
SE_<领域>_<子领域>_<具体>
SE_SYS_CMN_CURSOR        系统·通用·光标
SE_INDEX_CHRSEL_PAPER    UI·角色选择·纸张
SE_BTL_INDEX_BLOCK_OK    战斗·UI·格挡成功
SE_HIT_BLOW_A            命中·打击·A
SE_ADV_02_BLOW2          剧情·第2章·呼气
```

### 4.3 `VCE_` 的构成

```
VCE_<角色三字母>_<动作>[_<变体>]
VCE_TOMA_IDENTIFY
VCE_TOMA_CALL_TSUC       当麻叫土御门
VCE_BTLSPC_KANZ_TSUC_1   战斗特殊·神裂→土御门·1
```

### 4.4 `S<章>_` 的构成

```
S<章>_<话>_<序号>_<角色>
S1_4A_0200_TOMA
```

### 4.5 角色三字母代码

| 代码 | 角色 | 代码 | 角色 |
|---|---|---|---|
| `TOMA` | 上条当麻 | `MIKO` | 御坂美琴 |
| `INDE` / `INDX` | 茵蒂克丝 | `KURO` | 白井黑子 |
| `STYL` | 史提尔 | `KANZ` | 神裂火织 |
| `ITSU` | 五和 | `ACEL` | 一方通行 |
| `MISA` | 御坂妹 | `LAST` | 最后之作 |
| `TSUC` | 土御门 | `MUGI` | 麦野沉利 |
| `SASH` | 莎夏 | `ORIA` | 奥莉安娜 |
| `AQUA` | 阿库亚 | `KAZA` | 风斩冰华 |

---

## 5. 中文译名

`docs/dat12/DAT12_zh.csv` 给了逐条的「前缀 → 中文」拆解表（不是整句翻译）：

```
SE_SYS_CMN_CURSOR   → 音效·系统·通用·光标移动
SE_INDEX_CHRSEL_PAPER → 界面·角色选择·翻页
VCE_TOMA_BLOCK      → 语音·上条当麻·格挡
S1_4A_0200_TOMA     → 剧情·第1章·第4话A·上条当麻
```

译名规则：按 `_` 切开，逐段查词表（`docs/dat12/DAT12_zh.csv` 里同时给了
「原词 → 中文」的对照），未知段保留原文。

---

## 6. 使用说明

### 6.1 用名字定位 PSPSND 的某个样本

```bash
# 列出所有 cue 及其解析结果（段号用 0 基，record 是 PPVA 记录号）
indexpspaudio PSPSND.BIN sndnames

# 只查某几个
indexpspaudio PSPSND.BIN sndnames --q COUNTUP
indexpspaudio PSPSND.BIN sndnames --q VCE_TOMA

# 导出完整映射表（本项目 docs/dat12/DAT12_to_PSPSND.csv 就是这么生成的）
indexpspaudio PSPSND.BIN sndnames --csv DAT12_to_PSPSND.csv
```

CSV 列：

```
index,name,kind,section,note,record,real_index,rate,bytes,dur,state
```

- `section`：0 基段号
- `record`：PPVA 记录号（= `Sample.index`）
- `real_index`：该记录在「段内样本数组」里的下标（列表里的显示序号）
- `dur`：时长（秒），按 PS-ADPCM 的 `frames × 28 / rate` 计算
- `state`：`mapped` / `empty-record` / `note-out-of-range` / `no-section`

### 6.2 在编辑器里

- **浏览器界面**（`--web`）：列表直接显示名称；一个样本被多个 cue 引用时显示 `A / B / C`；
  无名称显示 `-`。
- **原生窗口**：`list` 命令与脚本用同样的名字来源。

### 6.3 想按名字替换 / 追加音频

1. 先用 `sndnames --q <关键词>` 找到目标 `section` 与 `record`；
2. 用编辑器替换该样本（`repl --seg S --idx R --wav in.wav -o out.BIN`）；
3. 替换不会改动名称表 —— 名字与 cue 的关系是 `DAT10 + PPTN`，只要
   **段号与记录号不变**，名字自然沿用。

### 6.4 注意事项

- **不要**用「第 n 个名字 → 第 n 个样本」做批处理，这个假设在本作不成立。
- 追加新样本（`append`）后，新样本**没有名字**（DAT10 里没有对应 cue），
  编辑器显示 `-`；这是正常现象。
- `empty-record` 的 6 条 cue 在原版里就是「有名字、无音频」，
  不要误以为是解析失败。

---

## 7. 产物清单

| 文件 | 内容 |
|---|---|
| `docs/dat12/DAT12_names.csv` | 3013 条名字（index + 原文 + 中文拆解） |
| `docs/dat12/DAT12_to_PSPBGM.csv` | 41 条 BGM 名 ↔ PSPBGM 轨号 |
| `docs/dat12/DAT12_to_PSPSND.csv` | **3013 条 cue ↔ (section, record, real_index)**，含 rate/bytes/dur/state |
| `docs/dat12/DAT12_zh.csv` | 词表（原词 ↔ 中文） |

生成命令：

```bash
indexpspaudio PSPSND.BIN sndnames --csv docs/dat12/DAT12_to_PSPSND.csv
```

---

## 8. 仍未确定的部分

1. **~~125 条 `note-out-of-range`~~ → 已解决**：根因不是音符越界，而是 PPTN 的
   `+0x14` 是「最后一条的下标」，旧代码按条数读，**每段少读最后一条程序项**。
   修正后 unknown 只剩 28 条 `DUMMY` 占位 + 1 条表尾 `0xFFFF`。
2. **7 条 `empty-record`**：program 指向的 PPVA 记录是 `off = 0 / size = 0` 的全零槽，
   数据本身就是空槽（见 §3.4 表），不再猜测回退到别的样本。
3. **151 个无名样本**：一部分是 `SE` 的变体（例如同一音效的多档音量版本），
   一部分可能是未使用的残留。它们是否由别的表（如 `DAT30` 的动作表、
   `EVT` 脚本）直接按记录号引用，尚未查。
4. **`kind` 的完整语义**：目前确认 `0` = 走程序表（SE），`1` = 直接用记录号（语音）。
   是否存在其它取值，3013 条里没出现。
5. **DAT10 段 1（41 条）**：应是 BGM 的音量 / 音高属性，
   布局与 cue 相同（16 字节），但字段语义（尤其 `note` 位）未逐条验证。

## 9. v0.13 修正与补充（本轮查证）

### 9.1 文件定位：DAT10 是 DAT.BIN 的第 7 个容器条目

`DAT.BIN` 的条目编号与社区编号差 3（社区 `DAT[n]` = 容器条目 `n-3`）：

| 社区编号 | 容器条目 | 长度 | 内容 |
|---|---|---|---|
| DAT[10] | **7** | 48,896 B | 本文件（cue 属性 + BGM 属性） |
| DAT[11] | 8 | 48,896 B | 同上的大端孪生（不使用） |
| DAT[12] | 9 | 78,704 B | 3013 条名称 + 41 条 BGM 名称 |
| DAT[13] | 10 | 78,704 B | 同上的大端孪生（不使用） |

> 早期脚本把「条目 10」当成 DAT10，实际读到的是 DAT[13]（名称表）。凡是按 `DAT[n]` 讨论时必须先做 `-3` 换算。

### 9.2 DAT10 头部（小端）

```
+0x00 u32 2           段数
+0x04 u32 0xBEFC      数据区结束偏移
+0x08 u32 0x1C        段0 指针（cue 记录）
+0x0C u32 0xBC6C      段1 指针（BGM 属性记录）
+0x10 u32 41          段1 条数
+0x14 u32 0x1C        段0 指针（重复）
+0x18 u32 0xBC5=3013  段0 条数
+0x1C ...             段0：3013 × 16 B cue 记录
+0xBC6C ...           段1：41 × 16 B BGM 属性记录
```
`0x1C + 3013 × 16 = 0xBC6C`、`0xBC6C + 41 × 16 = 0xBEFC`，与头部字段精确吻合。

### 9.3 cue 记录（16 B，小端）

```
+0 u16 section_id   PSPSND 段号，1 基（0xFFFF = 无段）
+2 u16 kind         0 = SE（走 PPTN 程序表），1 = 语音（note 即 PPVA 记录号）
+4 u16 prgno        本作恒 0
+6 u16 note         SE：音符；语音：记录号
+8 u16 恒 0
+10 u16 volume      100 / 200
+12 u16 pitch       127 = 原速
+14 u16 恒 0
```

### 9.4 PPTN 程序表（`Shade_SeGetPhdAttr` 读的就是它）

```
PPTN 头 8 × u32：magic / size / 0x60（项长）/ -1 / 0 / prog_last / -1 / -1
项：+0x20 起，共 prog_last+1 项，每项 0x60 字节
    +0x00 u32 record     目标 PPVA 记录号
    +0x04 u32 volume
    +0x10 u16 note_lo
    +0x14 u16 note_hi    **本作恒 0**
```
**关键修正**：`note_hi` 恒为 0，所以匹配**不是区间**，而是 `note_lo == note` 的**精确相等**。
`note_lo` 的取值规律是 `base + 项序号`，`base` 因段而异：多数 SE 段用 36（即 note 36 起），
少数段用 0（例如段 184 的 `0..13`）。

铁证（段 184，`SE_ADV_*`）：程序表 `note 0..13`，其中 `prg5 → record 2 (note 5)`、
`prg7 → record 1 (note 7)`，因此 `SE_ADV_05_PUSH` 与 `SE_ADV_02_BLOW2` 共用同一段音频，
`SE_ADV_08_WALK` 落在 `record 6` —— 与 DTALK 事件里的用法一致。

### 9.5 DAT10 段 1：BGM 属性表（41 条，本作是占位）

41 条记录全部是同一个模式：`sid = 1..40`（第 41 条 `0xFFFF` 结尾）、`kind 0`、
`prg 0`、`note 455`、`vol 0`、`pitch 0`。也就是说这一版游戏**没有为任何 BGM 写入
单独的增益/音高属性**，字段结构保留但内容为占位值。

### 9.6 占位符 28 条与空记录 7 条：数据本身如此，不是解析错误

* **28 条 `DUMMY` 占位**：名字里带 `DUMMY`（`SE_INDEX_RESULT_DUMMY1..6`、
  `SE_INDEX_SCENESEL_DUMMY1..6`、`SE_INDEX_PNOTE_DUMMY1..7`、`SE_ITSU_PART_ROLL_DUMMY1..5`、
  `SE_KAZA_ATK_DUMMY01/02`、`SE_MUGI_DUMMY04/05`）。它们的 note 在该段程序表里**没有对应
  程序项**（`note-out-of-range`），也就是原版就没给它们音频；编辑器也不把它们当作显示名。
* **1 条 `no-section`**：`section_id = 0xFFFF` 的表尾终结记录（名字字段为 `'\x02'`）。
* **7 条 `empty-record`**（`SE_TOMA_ATK_FOOTSTEP` / `SE_ACEL_ATK_STEP` /
  `SE_ACEL_ATK_KICK` / `SE_ITSU_PART_ROLL_SPEAR` / `SE_KAZA_ATK_FLIP` /
  `SE_KAZA_ATK_SHOT_IMPACT` / `SE_KAZA_ATK_POD_BURST`）指向段 21 / 25 / 42 / 43 的
  **全零记录槽**（`off = 0`、`rate = 0`、`size = 0`）——本作导出时这些槽位就是空的。
* 结论：这 36 条**在本作里不会发声**；编辑器把它们显示为空白/`-` 是正确行为，
  不需要回退猜测到别的样本。若要补齐，只能新增对应音频（编辑器已支持
  「追加 WAV…」+ 手工采样率）。

