# DAT12 音频名称表 —— 结构、与 PSPSND / PSPBGM 的对应关系、中文译名与用法

> 结论先行：**DAT12 是整套音频的「名字表」**。
> - `Sec1` 的 41 项 = **PSPBGM 的 40 条 BGM 名字**（第 41 项为空），**按下标一一对应**。
> - `Sec0` 的 3013 项 = **PSPSND 全部样本的名字**，按「段号升序、段内样本号升序」**一对一对应**：
>   前 **2923** 条落在那 2923 个样本上；后 **90** 条（全部是 `VCE_BTLSPC_*` 战斗协击语音的成对项）在本作数据里**没有对应音频**。
> - PSPSND 文件自身**不含任何名称字符串**，名字只能从 DAT12 带过来。

本文所有数字均由 `PSM0_EDITOR/_dat12_report.py` 直接从 `DAT.BIN` / `PSPSND.BIN` / `PSPBGM.BIN` 现算，
产物在 `PSM0_EDITOR/out/dat12/`。

---

## 1. DAT12 在 DAT.BIN 里的位置与容器结构

| 项 | 值 |
|---|---|
| 所在槽 | `SF.Archive.data_of(12)`（slot 12；slot 13 是同一张表的大端孪生） |
| 解压后大小 | **78,704 B（0x13370）** |
| 头部大小 | `0x1C` |
| 段数 | 2 |
| 段 0 | `off=0x1C, count=3013`（名称指针数组） |
| 段 1 | `off=0x10078, count=41`（BGM 名称指针数组） |
| 重定位表 | `0x103BC`，count 3052 |

头部逐字段（小端）：

```
+0x00 u32 version     = 2
+0x04 u32 reloc_off   = 0x103BC     ; 重定位表
+0x08 u32 sec00_ptr   = 0x1C        ; 指向段 0 的项数组
+0x0C u32 sec0_off    = 0x1C
+0x10 u32 sec0_count  = 3013
+0x14 u32 sec1_off    = 0x10078
+0x18 u32 sec1_count  = 41
```

段 0 / 段 1 的每一项都是 **u32 偏移**（相对 DAT12 的 blob 头），指向一个以 `\0` 结尾的 ASCII 字符串。
解析到此即可拿到全部名字，无需理会重定位表（重定位表是给引擎把「偏移」改成「绝对指针」用的）。

社区 IDA 库（`DAT.BIN.lst`）对同一份数据给出的注释与此完全一致，可交叉验证：

```
.shade_dat:0A015000 g_DAT_12_SND_LE_Sound_Effect_SE_And_Voice_Cue_Names:.word 2
   # Decompressed: 0x13370 (78704 B) | HeaderSize: 0x1C
   # Sections (2): Sec0(off=0x1C, cnt=3013), Sec1(off=0x10078, cnt=41)
   # RelocTable: 0x103BC (count=3052)
```

最小复现：

```python
import struct
import shade_formats as SF

d = SF.Archive(open(DAT, "rb").read()).data_of(12)
sec0_off, sec0_cnt = struct.unpack_from("<2I", d, 0x0C)
sec1_off, sec1_cnt = struct.unpack_from("<2I", d, 0x14)

def name(off):
    return d[off:d.find(b"\x00", off)].decode("ascii")

names = [name(struct.unpack_from("<I", d, sec0_off + i*4)[0]) for i in range(sec0_cnt)]
bgm   = [name(struct.unpack_from("<I", d, sec1_off + i*4)[0]) for i in range(sec1_cnt)]
```

---

## 2. Sec1（41 项）→ PSPBGM（40 轨）：**下标一一对应**

| 轨 | 名字 | 时长 | 说明 |
|---:|---|---:|---|
| 0 | `BGM_INDEX_TITLE` | 30.857 s | 标题 |
| 1 | `BGM_INDEX_MENU` | 28.729 s | 主菜单 |
| 2 | `BGM_INDEX_CHRSEL` | 28.940 s | 角色选择 |
| 3 | `BGM_INDEX_BTL01` | 60.343 s | 战斗 1 |
| 4 | `BGM_INDEX_BTL02` | 63.288 s | 战斗 2 |
| 5 | `BGM_INDEX_BTL03` | 61.026 s | 战斗 3 |
| 6 | `BGM_INDEX_BTL04` | 61.796 s | 战斗 4 |
| 7 | `BGM_INDEX_BTL05` | 64.225 s | 战斗 5 |
| 8 | `BGM_INDEX_BTL06` | 66.087 s | 战斗 6 |
| 9 | `BGM_INDEX_BTL07` | 65.393 s | 战斗 7 |
| 10 | `BGM_INDEX_TRAINING` | 34.491 s | 训练 |
| 11 | `BGM_INDEX_FINISH` | 15.092 s | 终结演出 |
| 12 | `BGM_INDEX_BTLWON` | 13.139 s | 战斗胜利 |
| 13 | `BGM_INDEX_BTLLOST` | 13.139 s | 战斗失败 |
| 14 | `BGM_INDEX_VS` | 12.574 s | 对战开场 |
| 15 | `BGM_INDEX_LOADEND` | 10.045 s | 读取结束 |
| 16 | `BGM_INDEX_ENDING` | 100.457 s | 结局 |
| 17 | `BGM_ADV01_DAYS` | 57.692 s | 剧情·日常 |
| 18 | `BGM_ADV02_FOOL` | 38.242 s | 剧情·滑稽 |
| 19 | `BGM_ADV03_MERRY` | 43.390 s | 剧情·欢快 |
| 20 | `BGM_ADV04_TENSION` | 28.281 s | 剧情·紧张 |
| 21 | `BGM_ADV05_DANGER` | 41.739 s | 剧情·危机 |
| 22 | `BGM_ADV06_SAD` | 28.800 s | 剧情·悲伤 |
| 23 | `BGM_ADV07_CALM` | 59.178 s | 剧情·平静 |
| 24 | `BGM_ADV08_JOY` | 25.430 s | 剧情·喜悦 |
| 25 | `BGM_ADV09_CHEERFUL` | 30.720 s | 剧情·开朗 |
| 26 | `BGM_ADV10_INTRIGUE` | 38.020 s | 剧情·悬疑 |
| 27 | `BGM_ADV11_IMPRESS` | 68.182 s | 剧情·感动 |
| 28 | `BGM_ADV12_LADY` | 37.233 s | 剧情·淑女 |
| 29 | `BGM_INDEX_BTL` | 10.045 s | 战斗（占位） |
| 30 | `BGM_INDEX_SONG` | 10.045 s | 歌曲（占位） |
| 31 | `BGM_ADV13_OVERRUN` | 20.000 s | 剧情·奔走 |
| 32 | `BGM_ADV14_SLUG` | 28.657 s | 剧情·缓行 |
| 33 | `BGM_ADV15_AGAIN` | 50.055 s | 剧情·再会 |
| 34 | `BGM_ADV16_FLOAT` | 30.720 s | 剧情·漂浮 |
| 35–39 | `BGM_DUMMY06`…`BGM_DUMMY10` | 10.045 s ×5 | 占位（与 15/29/30 同一段音频） |
| 40 | *(空串)* | — | 无 |

**证据**：①数量 40 轨 ↔ 40 个非空名字；②语义完全吻合（`TITLE/MENU/CHRSEL` 都是 28–31 s 的界面曲，
`BTL01..07` 全是 60–66 s 的战斗曲，`ENDING` 是 100 s 的长曲）；③`BGM_DUMMY06..10` 与 `LOADEND`/`BTL`/`SONG`
**指向同一段 442,986 样本、10.045 s 的占位音频** —— 名字说「占位」，数据也确实是同一份占位。

> 因此改 BGM 时：改 PSPBGM 第 i 轨，就等于改 DAT12 Sec1 第 i 个名字对应的曲目。

---

## 3. Sec0（3013 项）→ PSPSND（2124 段 / 2923 样本）：**按序一对一**

### 3.1 对应规则

```
把 PSPSND 的样本按（段号升序, 段内样本号升序）排成一列，得到 2923 项；
DAT12 Sec0 的第 0..2922 项，依次就是它们的名字。
```

### 3.2 三条独立证据

**证据 A：段内连续性。** 名字序列开头是系统 UI 音效，而 PSPSND 的段 0 恰好是一组 UI 音效：

| index | 名字 | 落在 |
|---:|---|---|
| 0 | `SE_SYS_CMN_CURSOR` | 段 0 #0 |
| 1 | `SE_SYS_CMN_OK` | 段 0 #2 |
| 2 | `SE_SYS_CMN_OK2` | 段 0 #3 |
| 3 | `SE_SYS_CMN_CANCEL` | 段 0 #4 |
| 4 | `SE_SYS_CMN_CURSOR_MAIN` | 段 0 #5 |
| 5 | `SE_SYS_CMN_WINDOW_OPNE` | 段 0 #12 |
| 6 | `SE_SYS_CMN_ERROR` | 段 0 #13 |
| 7 | `SE_SYS_CMN_SLIDE_IN` | 段 0 #14 |
| 8 | `SE_SYS_CMN_SLIDE_OUT` | 段 0 #15 |
| 9 | `SE_INDEX_CHRSEL_PAPER` | 段 1 #0 |
| 10–15 | `SE_INDEX_CHRSEL_DUMMY1..6` | 段 2 #0..#5（连续） |

**证据 B：尾部自然延续，无漂移。** 第 2922 项（最后一个样本）是 `VCE_BTLSPC_KANZ_TSUC_1`，
落在**最后一段（段 2123）**；而它后面紧跟的 90 个未映射项正好是 `VCE_BTLSPC_KANZ_ITSU_0/1`、
`KANZ_AQUA_0/1`、`ACEL_MISA_0/1`… 同一套「协击语音成对」序列的延续 —— 如果中间有任何错位，
这种成对结构不可能刚好接上。

**证据 C：类别与段结构统计自洽。**

| 类别 | 条数 | index 范围 | 所在段范围 |
|---|---:|---|---|
| `SE_`（音效） | 508 | 0 – 507 | 段 **0 – 113**（段 0–112 共 113 段**只含 SE**；段 113 是过渡段） |
| `VCE_`（语音） | 794 | 508 – 2922 | 段 113 – 2123 |
| `S7_`（剧情语音） | 1621 | 1268 – 2888 | 段 469 – 2089，**每段恰好 1 个样本**（已逐段校验：1621/1621 成立） |

- 段 0–112（113 段）是 **SE 音效库**，里面一个语音都没有；
- **段 113 是过渡段**：`#0..#3` 是最后 4 条 `SE_ADV_*`，`#4` 起进入语音（`VCE_TOMA_BLOCK / IDENTIFY / ODLVUP`）；
- **段 114 之后（2010 段）全部是语音段**，其中 1621 个 `S7_` 段每段恰好 1 个样本（一句台词一段）；
- 时长分布与类别吻合：`SE_` 中位 **0.942 s**、`VCE_` 中位 **1.276 s**、`S7_` 中位 **4.013 s**。

> 这也解释了为什么「PSPSND 有 2124 段」：113 段音效库 + 2011 段语音（多数一段一句）。

### 3.3 那 90 条对不上的名字

`index 2923 – 3012`，共 **90 条，全部是 `VCE_BTLSPC_<角色A>_<角色B>_<0|1>`**（45 对），例如：

```
VCE_BTLSPC_KANZ_ITSU_0/1, VCE_BTLSPC_KANZ_AQUA_0/1, VCE_BTLSPC_ACEL_MISA_0/1,
VCE_BTLSPC_ACEL_TSUC_0/1, VCE_BTLSPC_TOMA_KANZ_0/1, …
```

它们是「战斗协击（双人合体技）语音」的成对条目，**本作 PSPSND 里没有对应音频**（制作时裁掉或未使用）。
在 `DAT12_to_PSPSND.csv` 里标为 `state=unmapped`。

---

## 4. 命名文法

### 4.1 四类前缀

| 前缀 | 含义 | 条数 | 例 |
|---|---|---:|---|
| `SE_` | 音效（Sound Effect） | 508 | `SE_SYS_CMN_CURSOR` |
| `VCE_` | 语音（Voice，战斗/系统台词） | 794 | `VCE_TOMA_CALL_KURO` |
| `S<章>_` | 剧情语音（Story，第 n 章） | 1621 | `S1_4A_0200_TOMA` |
| `BGM_` | 音乐（在 Sec1） | 40 | `BGM_INDEX_BTL01` |

### 4.2 `SE_` 的构成

```
SE_<区域>_<对象>_<动作/编号>
```
- 区域：`SYS`(系统) `CMN`(通用) `INDEX`(主索引/角色选择) `ADV`(剧情) `BTL`(战斗) `FOOT`(脚步) `HIT`(命中) …
- 对象/动作：`CURSOR` `OK` `CANCEL` `WINDOW_OPNE`(原文拼写) `SLIDE_IN/OUT` `ERROR` `DUMMY1..`
- 脚步音是最大一族：`SE_FOOT_<地面>_<WALK|RUN><nn>`（地面含 `STONE/MUD/GRASS/SHALLOWS/WATER/SAND/…`，走 `WALK00..09`、跑 `RUN00..09`）

### 4.3 `VCE_` 的构成

```
VCE_<角色>_<场景>[_<角色B>][_<编号>]
VCE_BTLSPC_<角色A>_<角色B>_<0|1>        ← 战斗协击（双人）语音
```
例：`VCE_TOMA_CALL_KURO`（当麻呼叫黑子）、`VCE_MIKO_BTLWON_0`（美琴战斗胜利 0）。

### 4.4 `S<章>_` 的构成

```
S<章号>_<场景码>_<序号>_<说话人>
```
例：`S1_4A_0200_TOMA` = 第 1 章 4A 场景 序号 0200 当麻。
说话人不一定是可操作角色，也可能是：`PLYR`（玩家角色）、`LBOS`（最终 Boss）、`KOMO`（杂兵）、`ANNO`（播报）。

### 4.5 角色三字母代码

| 代码 | 角色 | 代码 | 角色 |
|---|---|---|---|
| `TOMA` | 上条当麻 | `MIKO` | 御坂美琴 |
| `MISA` | 御坂妹 | `ACEL` | 一方通行 |
| `KANZ` | 神裂火织 | `STYL` | 史提尔 |
| `KURO` | 白井黑子 | `TSUC` | 土御门元春 |
| `SASH` | 莎夏 | `ORIA` | 奥莉安娜 |
| `ITSU` | 五和 | `KAZA` | 风斩冰华 |
| `AQUA` | 阿库亚 | `MUGI` | 麦野沈利 |
| `INDX` | 茵蒂克丝 | `LAST` | 最后之作 |
| `KIHA` | 木原 | `PLYR` | 玩家角色（非角色） |
| `LBOS` | 最终 Boss | `KOMO` | 杂兵 |

---

## 5. 中文译名

`out/dat12/DAT12_zh.csv` 给出 3013 条译名，规则化生成（**机械翻译，用于检索定位，不是官方译名**）：

| 原名 | 中文 |
|---|---|
| `SE_SYS_CMN_CURSOR` | 音效·系统·通用·光标移动 |
| `SE_FOOT_STONE_RUN03` | 音效·脚步·石·跑03 |
| `VCE_TOMA_CALL_TSUC` | 语音·上条当麻·呼叫·土御门 |
| `S1_4A_0200_TOMA` | 剧情语音·第1章 4A #0200 · 上条当麻 |
| `S6_01_0010_LBOS` | 剧情语音·第6章 01 #0010 · 最终Boss |
| `VCE_BTLSPC_KANZ_TSUC_1` | 战斗协击语音·神裂火织×土御门元春·第1句 |
| `BGM_INDEX_TITLE` | 音乐·标题（主索引） |
| `BGM_ADV01_DAYS` | 音乐·剧情·日常 |

说明：
- 场景码（`4A`、`1A`、`01`、`82`）是剧本里的事件编号，**原样保留**，不做臆测翻译。
- 少数低频词（如 `FIULL1`、`SAWHIT`、`HAKKE`）按上下文猜译，已在字典里标注；遇到可疑项直接看「原名」列即可。

---

## 6. 使用说明（怎么用 DAT12 找音频 / 改音频）

### 6.1 用名字定位 PSPSND 的某一段

1. 在 `out/dat12/DAT12_to_PSPSND.csv` 里搜索名字关键字（例如 `OK`、`BTLWON`、`S1_4A`、`TOMA`）；
2. 读该行的 `section` 与 `sample` 两列 —— 这就是 PSPSND 里的「段号 / 段内样本号」；
3. 二者也能反查：`index` 即「按序第几个样本」。

例（index 600）：

```
index,name,zh,section,sample,rate,bytes,dur,state
600,VCE_TOMA_CALL_TSUC,语音·上条当麻·呼叫·土御门,127,7,16000,12128,1.327,mapped
```

即：`VCE_TOMA_CALL_TSUC` 在 PSPSND 的**段 127、段内第 7 个样本**，16000 Hz、12,128 B、1.327 s。
在编辑器 PSPSND 页把「段」定到 127、「#」定到 7 就是同一条音频。

### 6.2 在编辑器里做

- **PSPSND 页**：按「段/样本」定位（编辑器列表的 `段` 与 `#` 两列与上面 CSV 完全一致）；
  改完点「应用并保存」才会重建索引。
- **PSPBGM 页**：第 i 轨就是 DAT12 Sec1 的第 i 个名字（对照本文第 2 节表格），
  改循环点或替换 AT3 后同样要点保存。
- **想改某句台词**：先在 CSV 里按角色 + 章节号搜（如「第1章」「当麻」），拿到 section 后到 PSPSND 页定位。

### 6.3 想按名字替换/追加音频

1. 找到目标项的 `section` / `sample` 与 `rate`；
2. 准备同内容的 WAV（任意采样率、单/双声道都可以，编辑器会重采样到该样本的采样率并编成 PS-ADPCM）；
3. 编辑器里选该项 → 「替换 WAV…」→ 应用 → 保存；
4. 若要在末尾**追加**新音效：`append`（网页版「追加 WAV 为新条目…」），需指定采样率与可选 A/B 循环点，
   保存时统一重建索引。

### 6.4 注意事项

- **名字只用于定位，不影响播放**：引擎按「段号/样本号」取音频，名字表是给开发/工具链用的；
  因此**改名字不会改变音频**，改音频也不会改变名字。
- **不要改变 DAT12 的条目数量**：名称表的下标与 PSPSND 样本顺序是隐式约定，
  删/插条目会让后续所有名字与音频错位。
- **90 条 `VCE_BTLSPC_*` 无音频**：它们在 DAT12 里有名字但 PSPSND 里没有对应样本，
  不要试图按 index 去 PSPSND 找它们。
- **跨版本差异**：汉化版/日文版/英文版的 DAT12 长度一致（78,704 B），PSPSND 也一致（149,792,768 B），
  但若换成别的改版包，需重新跑一次 `_dat12_report.py` 校验 `mapped / unmapped` 两个数字是否仍是 2923 / 90。

---

## 7. 产物清单

| 文件 | 内容 |
|---|---|
| `out/dat12/DAT12_names.csv` | 3013 条：`index,name,category,character` |
| `out/dat12/DAT12_zh.csv` | 3013 条：`index,name,zh,category,character` |
| `out/dat12/DAT12_to_PSPSND.csv` | 3013 条：`index,name,zh,section,sample,rate,bytes,dur,state`（2923 mapped + 90 unmapped） |
| `out/dat12/DAT12_to_PSPBGM.csv` | 40 条：`track,name,zh,rate,samples,dur` |
| `out/dat12/DAT12_summary.json` | 统计摘要（数量、类别、未映射样例） |
| `out/dat12/names_raw.json` | 3013 条原始名称（无翻译） |

复现：

```powershell
cd PSM0_EDITOR
python _dat12_report.py
```

---

## 8. 仍未确定的部分

1. **EBOOT 侧是否另有「cue 号 → 段/样本」的显式表**：目前的对齐结论完全来自数据侧三条证据，
   尚未在 `SND_PlaySe` / `SND_PlayVoice` 里找到等价的映射表。若日后能找到，可把「推定」升级为「表驱动确定」。
2. **DAT10（`SND_LE_Audio_Cue_And_BGM_Acoustic_Properties`，3013 项）** 与 DAT12 同索引，
   其 16 B 记录里的字段（疑似音量/声像/衰减）尚未逐位确认，可作为后续「按名字调音量」的基础。
3. **场景码语义**（`4A`/`1A`/`82`…）对应剧本哪一段，需要结合 EVT/DLG 才能定死。
4. 少数低频词译名（`FIULL1`、`SAWHIT`、`HAKKE`、`GAISER`）为猜译，待实机听感校正。