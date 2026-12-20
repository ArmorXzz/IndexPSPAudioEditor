# PSPSND.BIN 结构（实测）与 snd修改器2.py 的错误清单

样本：`E:\PPSSPP\魔法禁书目录系列\魔禁PSP解包\PSPSND\PSPSND.BIN`（149,792,768 B）

## 1. 容器

```
+0x00  u32 count   2125        （表项数，含末尾哨兵）
+0x04  u32 chunk   2048
+0x08  u32 scale   64
+0x0C  u32 shift   15
+0x10  u32 mask    0x7FFF
+0x14  u32 table[count]
```

* 段起始地址 = `(e >> 15) * 2048`
* 段结束 = 下一个段起始；最后一段结束 = 文件大小（尾部余 2048 B）
* 实测得到 **2124 个有效段**（第 2125 项是哨兵）

## 2. 段内布局

```
+0x000  0x20 B 条目头（+0x04 / +0x08 = desc1 / desc2 段描述符，见第 3 节与第 13 节）
+0x020  PPHD  56 B
          +0x04  u32 0x38（本块长）
          +0x08  u16 0 / u16 1
          +0x10  u32 64
          +0x14  u32 → PPTN（相对段起始）
          +0x18  u32 → PPVA（相对段起始，指向目录头，不是记录表）
+0x060  PPPG
...     PPTN（程序表：头 8×u32，+0x14 = prog_last，其后 prog_last+1 项 × 0x60）
...     PPVA 目录头（+0x10 = base 记录起始号，+0x14 = last，是最后一条记录的**下标**，不是条数）
PPVA+0x20  16 字节记录表（记录号 base..last，共 last-base+1 条：off / rate / size / -1）
...     音频数据（起点见第 3 节）
```

> `PPHD+0x14` 指向的是 **PPTN**，不是 PPVA —— 这是旧工具最致命的一处错位。

> **PPTN 的 `+0x14` 是 `prog_last`（最后一条的下标），不是条数** —— 和 PPVA 的 `last`
> 同一套惯例，所以程序项有 `prog_last + 1` 条。对全部 2124 段测
> `PPVA − PPTN − 0x20`：2121 段正好等于 `(prog_last+1) × 0x60`。按条数读会丢掉每段
> 最后一条程序项，表现为一部分 `SE_HIT_*` / `SE_FOOT_*` 的 cue 解析不到样本。

## 3. 记录与音频起点

记录表从 **`PPVA+0x20`** 开始，记录号是 `base..last`，共 `last-base+1` 条 16 字节记录。
`base` 在 `PPVA+0x10`，`last` 在 `PPVA+0x14`（**最后一条记录的下标，不是条数**）；
记录 `k` 的槽位在 `PPVA+0x20+16*(k-base)`，`Sample.index` 是 **绝对记录号** `k`。
零售版只有 4 个段 `base = 1`（段 20 / 24 / 41 / 42），其余 2120 段 `base = 0`；
对 4 个 `base = 1` 的段核对 `PPVA 负载 == 0x18 + (last-base+1)×0x10` 全部成立
（见 `docs/DAT12.md` §9.7）：

```
u32 off   （相对 audio_base；0xFFFFFFFF 表示空槽）
u32 rate  （采样率，如 16000 / 22050 / 26000）
u32 size  （字节数，通常 %16==0；0xFFFFFFFF 表示空槽）
u32 unk   （常为 -1 / 0xFFFFFFFF）
```

> v0.14.0 之前 loader 固定从记录 0 读 `last+1` 条，把 `base` 当成保留 0；于是在这 4 段上
> 每个样本都错位一位、还从相邻内存多读一条记录。表现为 `sndnames` 里 7 条 cue 指向
> 「全零槽」（`SE_TOMA_ATK_FOOTSTEP` 等）。现在 `load()` / `load_raw()` / `rebuild()` 都以
> `rec_base` 为起点，重建时保留头部的 `base` 与 `last`，段 24 的 base=1 往返有单元测试覆盖
>（`tests/test_core.cpp`）。

**音频起点 = 段起始 + desc2_off**（v0.14.0 起；由条目头 `+0x08` 的 desc2 描述符给出）。
desc1/desc2 格式相同：`u32 = (off >> 5) << 16 | (len >> 5)`，即
`off = (u32 >> 16) * 0x20`、`len = (u32 & 0xFFFF) * 0x20`；`desc1`（`+0x04`）覆盖
PPHD…记录表（原版恒 `off=0x20`、`len=desc2_off−0x20`），`desc2` 覆盖样本区。
`off`/`size` 都相对 `desc2_off`。

原版 2123 个正常段的全量规则（`_chk_fields` 统计；段 41 是原版自带的唯一怪癖）：

* `desc2_off == align32(记录表末尾)`：2122/2123（例外段 41：desc2_off=0x4A0 < align32=0x4B0）
* `desc2_len == align32(max(off+size))`：1118 段 `== maxend`，1005 段 `== align32(maxend)`，合 2123
* `content_len == align64(desc2_off + desc2_len)`：2123/2123；`content_len = (表项 & 0x7FFF) * 64`

游戏侧证据：`Shade_SeRegist`（EBOOT label `0x08926660`）只把 desc1/desc2 两段拷进 64B 对齐堆；
`SND_Sub_1487B4`（label `0x089487B4`）取样本地址 = `*(页+4) + PPVA.off`，页的 +4 正是 desc2 副本
（页表 label `0x08A6BEAC`，128 项）——所以**运行时音频基址就是 desc2_off**，与 `content_len` 无关。

> 旧版（v0.14.0 之前）用 `content_len − max(off+size)` 当基址，在有段尾 padding 的 1534 段上和真值
> 差 16/32/48 字节；`rebuild()` 又没重写条目头 desc1/desc2：替换使样本区变长/移动后，游戏仍按旧
> desc2_len 拷贝，同一段内后面的样本就被读成越界垃圾（同组音频杂音/识别错误）。修复见第 13 节。

> 旧版本曾用 `seg + 0x800` 作为基址：对 2923 条记录做「帧头合法率」统计只有 1.2% 坏帧，
> 看起来很像，实际每个样本都偏了几百字节（段 5 偏 848 B ≈ 53 帧）。原因就是
> `seg + 0x800` 恰好接近多数段的音频起点，但不是精确值。

段 2 / 段 4 各有一条尾记录的 `off+size` 略越段尾（段 2 约 480 B），读取时按
`abs_off + size <= seg_end` 过滤即可。v0.14.0 起 `load()` 优先按 desc2 定位样本区，
desc2 校验失败才回退旧公式（记日志，`check` 报 problem）。

## 4. 音频编码

* PS-ADPCM 裸帧，**16 字节 = 28 个样本**，帧头 2 字节 + 14 字节数据
* 帧头 byte0：低 4 位 = `shift`，高 4 位 = `filter`（0..4，对应标准系数表
  `(0,0) (60,0) (115,-52) (98,-55) (122,-60)`，除以 64 后使用）
* 帧头 byte1：`flag`。**`flag == 7` 是「终结帧」标记**：该帧本身不是音频，原版用
  `00 07` + 14 × `0x77` 填充（`shift=0` 时每样本约 +28672 ⇒ 解出来是满幅噪声 = 听到的爆破音）。
  ⇒ 解码必须在**解该帧之前**停止，编码写回时在音频帧之后**追加**一帧同样的终结帧
* 全部 2923 条样本的终结帧位置：825 条正好在最后一帧、2088 条后面还有 1~3 帧（其中尾随
  内容 RMS>500 的仅 44 条，其余是全零填充）、10 条没有终结帧（解到 `size` 末尾）
* 采样率逐条记录不同（16000 / 22045 / 26000 / 26045 …），不能用全局值
* 相邻样本之间**不重叠**（799 对样本的「尾部 vs 下一条头部」逐字节全不等）

## 5. snd修改器2.py 的 8 条错误

1. 写死 `0x3110 / 0x32F0` 当首个段偏移 —— 应读容器表
2. 按 `0x20` 字节「分隔符」切段 —— 应走容器表 `(e>>15)*2048`
3. 把 `PPHD+0x14` 当 PPVA（实际指向 PPTN）
4. `patch_ppva` 读 `off@+0`、`size@+8` —— 实际 `off@+4`、`rate@+8`、`size@+12`，
   会把采样率当长度写回，直接破坏样本
5. `structural_scan_audio_start` 用 `find(b'PPVA')` 兜底 —— 2124 段必错
6. 立体声强制 `samples[0::2]` —— 源就是单声道，白丢一半
7. 忽略每条记录的 `rate`，统一按 44100 写 —— 变调
8. 编码后追加 84 个零并凭空插入分隔符/前缀 —— 文件线性膨胀、段对齐破坏

## 6. 新工具 `pspsnd2.py`

```bash
python pspsnd2.py <PSPSND.BIN> check
python pspsnd2.py <PSPSND.BIN> list
python pspsnd2.py <PSPSND.BIN> dump  --seg 5 --idx 1 -o out/seg5_1.wav
python pspsnd2.py <PSPSND.BIN> repl  --seg 5 --idx 1 --wav new.wav -o out/_mod.BIN
```

* `repl` 默认**允许变长**：长度不同就整份重建索引（段偏移、记录 `off/size`、下一段表项），
  未改样本逐字节不变；`--same` 退回等长替换，`--relayout` 强制重建
* 重建后的不变式（`check` 会逐段校验；v0.14.0 起）：
  `content_len % 64 == 0`、`desc2_off % 32 == 0`、`desc2_len % 32 == 0`、
  `desc2_off + desc2_len <= content_len`、`desc2_len >= maxend`；做法是样本区紧跟记录表
  （`desc2_off = align32(记录表末尾)`），`desc2_len = align32(maxend)`，段尾补 0 到 64 对齐，
  并同步重写条目头的 desc1/desc2
* 写盘后自动回读自检（段数 / 样本数 / 结构问题）
* 实测：`check` → `{'sections': 2124, 'samples': 2923, 'problems': []}`；
  canonical `rebuild` → 2923/2923 样本逐字节相同、二次重建幂等；
  把 `段5#1` 换成 2× 长 → 仅 1 个样本变化、其余 2922 全部一致

## 7. 已知不确定项

1. **ADPCM 数学未与第三方解码器比对**：本机 ffmpeg 无 `adpcm_psx` 解复用器，
   只能自证（帧头合法率 98.8% + 波形统计合理）。请用 `out/seg5_1.wav` 试听确认；
   若声音是噪声，把帧头 nibble 顺序（`shift`/`filter` 高低 4 位互换）改一行即可
2. 记录区里 `unk != -1` 的项语义未定（部分段出现 0）
3. 段 2 / 段 4 的越界尾记录是否真为音频未确认（当前按越界过滤）

## 8. 导入 WAV 的转换规则（c++ 版 `stage_wav`）

1. **读源格式**：遍历 `RIFF` 下的所有 chunk（顺序任意），`fmt ` 与 `data` 都要找；
   `wFormatTag == 0xFFFE`（`WAVE_FORMAT_EXTENSIBLE`）时取 `fmt+0x18` 起 16 字节
   SubFormat GUID 的前 2 字节当真实 tag
2. **支持**：整数 PCM 8 / 16 / 24 / 32 bit；IEEE float 32 / 64 bit；单声道或任意声道数
3. **下混为 16 bit 单声道**：整型走 `(累加 ± 声道数/2) / 声道数`（**平均**，不是取第 0 声道）；
   float 先归一到 [-1,1] 再 ×32767 并夹取
4. **重采样到目标采样率**：默认是该样本自己的 `Sample.rate`（「与原音频一致」）；PSPSND 页也可用
   采样率下拉选「自定义」（4000–96000 Hz，替换/追加时重采样到该率并把记录里的 rate 一并改写）。
   算法：Blackman 窗 sinc（半宽 12 抽头），降采样时 `cutoff = dst/src` 兼作抗混叠低通；
   采样率相同则原样拷贝
5. **编码成 PS-ADPCM 裸帧**：逐帧穷举 `filter 0..4 × shift 0..12`（65 组），取平方误差最小者，
   胜者的解码样本作为下一帧的 `hist1/hist2`（实测同一段素材 1.4 dB → 41.5 dB）；
   输出 16 字节/帧 + 1 帧终结帧
6. **按 16 字节对齐**后只替换该样本的裸音频流，容器其余字节不动；GUI 上该行标 `●`

## 9. 延迟提交与一次性重建索引（c++ 版 `stage_*` / `commit`）

* 每次「替换」只做 `stage`：编码结果存进 `over[{seg,index}]`，**不写 `data`、不改容器**
* 列表用 `●` + 行首 `*` 标出待定项，状态栏显示「源 44.1k/2ch/16bit → 目标 22.05k，帧数 a → b」
* 试听优先播放暂存的字节，所以能先听再存
* 「应用并保存」→ `commit()`：`rebuild()` 一次 → 写盘 → **重新 `load()`** → 清空 `over`
  ⇒ 索引只重建一次，**乱序修改也不会互相破坏**（同一批修改顺序对调，产物逐字节相同，
  已有测试 `order: byte-identical regardless of edit order` 覆盖）
* 「放弃修改」→ `clear_pending()`，容器一个字节都没动过
* 未编辑的段在 `rebuild()` 里整段原样复制，`content_len` 沿用原值 ⇒ 逐字节不变

## 10. 循环点（帧标志字节）

循环点**不在**记录表里（PPVA 记录的第 4 个 u32 在 2923 条样本中 2923 条是 `0xFFFFFFFF`、4 条是 `0`），
而是写在每 16 字节帧的第 2 个字节（`frame[1]`）：

| 标志 | 含义 |
|---|---|
| `0x02` | 属于循环样本（第 0 帧到循环终点） |
| `0x06` | **循环起点**（每个带循环的样本恰一个） |
| `0x03` | **循环终点**（恰一个，其后 1~3 帧为 `0x00` 填充） |
| `0x00` | 循环外 / 填充 |
| `0x07` | **单次播放终结帧**（恰一个，落在最后一帧） |

全量统计：`2923` 条样本中 `2913` 条只有一个 `0x07`（单次），`10` 条带循环。
循环点在**采样坐标**里等于 `loop_start_frame*28` 与 `loop_end_frame*28+27`。

实测的 10 条（seg, idx, frames, rate, S, E，前奏/循环体秒）：

```
(5,1,2379,22045,1197,2377,1.52,1.50)   (25,6,695,16000,128,692,0.22,0.99)
(28,4,1094,16000,770,1091,1.35,0.56)   (33,3,1117,16000,390,1114,0.68,1.27)
(46,0,1336,16006,511,1333,0.89,1.44)   (47,1,1335,15997,511,1332,0.89,1.44)
(47,3,1820,16000,878,1817,1.54,1.65)   (184,11,3110,16000,1679,3107,2.94,2.50)
(184,12,1178,15991,387,1175,0.68,1.38) (206,0,1107,15996,-,-,只有 0x03、无 0x06 ⇒ 视为无循环)
```

代码侧：`Sample::scan_loop()` 解析标志，`decode()` 在解到 `0x03` 帧后停止（其后是填充），
`set_sample_loop(seg, index, startFrame, endFrame)` 重写整段标志（`start<0` = 取消循环，
写回单个 `0x07`），`stage_wav()` 会用新帧数等比换算旧循环区间以保住循环。

## 11. 「应用」与「保存」的语义（v0.10.0）

界面把「改完」拆成两步，目的是**只重建一次索引**：

| 动作 | 内部行为 | 界面表现 |
|---|---|---|
| 替换 WAV / 替换 AT3 / A/B 循环点 | 写 `over[{seg,index}]`（暂存），不碰 `data` | 序号前加 `*`、序号红色 |
| 改采样率（Rate 选自定义，v0.14.0） | `stage_rate()` 重编码并写 `over` + `over_rate`（仅改率时记 `rate_only`，回原值撤销） | 行内 rate/bytes/时长立即变、序号红色；切回「与原音频一致」即撤销 |
| 应用（Apply） | 只收集当前暂存集合进 `g_applied`，不写盘 | 序号变绿、状态栏「已应用 N 项（尚未保存）」 |
| 保存并导出（Save） | `commit(path)` = `rebuild()` → 写盘 → 重新 `load()` → `over.clear()`，随后保存 notes/marks | 序号恢复正常、状态栏「已保存：…（N 字节）」 |
| 还原（每行） | `unstage()` 单条 + 清该条 applied | 该行回到原状 |
| 放弃修改（全部） | `clear_pending()` + 清 applied | 全部回到原状 |

不变式（由 `tests/test_core.cpp` 的 loop/stage 块覆盖）：
- `commit()` 之后文件里未暂存的样本逐字节不变（`relayout: 2922 other samples, 0 changed`）
- 一次 `commit()` 与「逐个条目分别 `commit()`」的最终字节相同（顺序无关）
- `commit()` 会重新 `load()`，所以**旧的 `const Sample*` 全部失效**；调用方需先缓存 `rate/size` 等值

## 12. 备注与标记的侧车文件格式

侧车文件放在数据文件旁边，随容器一起移动，也能用文本编辑器直接改：

```
PSPSND.BIN.notes.txt     # IndexPSPAudioEditor notes v1
                          pspsnd<TAB>5<TAB>1<TAB>菜单点击音

PSPSND.BIN.marks.txt     # IndexPSPAudioEditor marks v1
                          pspsnd<TAB>5<TAB>1<TAB>1
```

- 四列：`kind` / `index` / `sub` / 值，TAB 分隔，UTF-8（读入时也接受 BOM 与 CRLF）
- `kind` 取 `pspsnd`（`index`=段、`sub`=样本序号）或 `bgm`（`index`=轨、`sub`=-1）
- notes 的第 4 列是自由文本，转义规则 `\\` `\t` `\n` `\r`
- marks 的第 4 列是 `1`=待更改（红）、`2`=待探明（黄）、`3`=有意思（绿），其它值视为无标记
- 写入按 key 排序，保证 diff 稳定；`load()` 缺文件不算错

## 13. 条目头 desc1/desc2 与重排规则（v0.14.0 修正）

### 13.1 字段

段内 `+0x00` 起 0x20 字节条目头里有两个段描述符（其余字节：`+0x00` 实测恒 2、`+0x0C` 起为 0）：

```
+0x04  u32  desc1 = (off_hi16 << 16) | len_lo16   （单位 0x20；原版 off=0x20, len=desc2_off−0x20）
+0x08  u32  desc2 = (off_hi16 << 16) | len_lo16   （样本区起点 desc2_off、长度 desc2_len）
```

### 13.2 原版统计（见第 3 节）

`content_len = align64(desc2_off + desc2_len)`、`desc2_off = align32(记录表末尾)`、
`desc2_len = align32(maxend)`；2123 个正常段里只有段 41 的 `desc2_off`（0x4A0）比
`align32(记录表末尾)`（0x4B0）小 0x10（原版就如此，`check` 对这条怪癖不报错）。

### 13.3 游戏端行为（EBOOT 反汇编）

* `Shade_SeRegist`（label `0x08926660`）：读出 desc1、desc2，各自 memcpy 到堆上 64B 对齐块；
  调 `0x08946864` 把 `{desc1 副本, desc2 副本}` 挂到页表 `0x08A6BEAC`（128 项）的空槽，返回页号。
* `SND_Sub_1487B4`（label `0x089487B4`）：样本地址 = `*(页+4) + PPVA.off`
  （`lw t7,0x4(t9); addu t5,t7,s1`），rate/size 取自 PPVA 记录。
* ⇒ 运行时**只认 desc2** 作为样本区：desc2_len 之外的数据不会被拷贝，desc2_off 之外的旧数据仍留在堆里。

### 13.4 修复（v0.14.0）

* `load()`：用条目的 desc2 定位样本区（校验 `desc2_off>=0x20`、`desc2_off+desc2_len<=content_len`、
  `desc2_len>=maxend`）；不满足才回退旧公式 `content_len−maxend`（`check` 会给出 problem）。
* `rebuild()`（`pspsnd.cpp`）：`desc2_off = align32(记录表末尾)`、`desc2_len = align32(maxend)`、
  `content_len = align64(desc2_off + desc2_len)`；写回 `+0x04`/`+0x08`；样本紧随记录表，段尾补 0。
* `check()`：按 13.2 的规则校验；违规样例：`section 19: desc2 length 213376 is smaller than audio end 229664`。
* 旧版产物（`PSPSND_mod.BIN`，更早版本生成）正好命中这条：把 `+0x08` 的低 16 位从 `0x1A0C` 改成
  `0x1C09`（全文件唯一违规段）后 `check` 通过，且与游戏端读取一致（修好的副本见
  `PSPSND_mod_fixed.BIN`，149,809,152 B）。

### 13.5 实跑（修复后）

* `list` 原版 seg 19：`audio 0xAB1A0..`（desc2_off=0x9A0）；旧版按 `clen−maxend` 得 0xAB1C0（偏 0x20）。
* `check PSPSND_mod_fixed.BIN`：`"sections": 2124, "problems": []`。
* `tests.exe`：`sections 2124 samples 2923 problems 0`；`rebuild` 2923/0 differ；`relayout` 2922/0 changed。

## 14. 实时改采样率（v0.14.0）

v0.14.0 之前，「采样率」下拉/输入框只影响**替换 WAV / 追加 WAV**：改完数值点「应用并保存…」
或「保存并导出…」不会改到任何样本，列表仍显示内存里的旧 `rate/size`；`updateEditors()` 每次刷新
还会把下拉重置回「与原音频一致」。v0.14.0 改为**选「自定义」即改即生效**：

* `stage_rate(seg, index, new_rate, &si, &err)`（`pspsnd.cpp`）：
  - 源音频：该样本有暂存音频（替换/追加/先前改率的结果，`over`）就用它并沿用 `over_rate`，
    否则用原始样本；
  - 解码 → 重采样（`4000..96000`，否则报错）→ `encode_best` → 按 `new_size/old_size` 等比缩放
    loop 标记（帧回退）→ 写入 `over`/`over_rate`；不碰 `data`；
  - 只有改率、没有暂存音频时记入 `rate_only`；`new_rate` 回到原值时 `unstage()` 撤销（等价于
    把下拉切回「与原音频一致」）；否则按普通暂存处理；
  - 若源音频自身的 `src_rate` 已等于 `new_rate` 则什么也不做（不重采样）。
* GUI（`gui_win32.cpp`）：
  - 改 Rate 下拉或输入框（`EN_CHANGE`）且值有效时立即调用 `stage_rate`，随后 `fillList` 刷新
    该行（采样率/字节/时长/循环点），不需要先替换 WAV；`EN_KILLFOCUS` 时把非法文本还原为有效值；
    `applyRateField(hwnd, true)` 供「应用/保存」调用并弹错误框；
  - 有效的暂存 `stage_rate` 会从 `g_applied` 中移除该行（重新算未应用）；「应用」把行号变绿，
    「保存并导出」一次性 `commit()`（循环点已缩放、索引重排）；
  - `updateEditors()` 使用有效值（`snd_eff_rate/snd_eff_bytes/snd_eff_loop`，优先 `over`/`over_rate`）
    而不是内存旧值；有 `over_rate` 的行刷新后仍保持「自定义」；
  - 改率触发 `fillList` 后按当前行重新选中，`LVN_ITEMCHANGED` 会把编辑器恢复成该行的有效值。
* CLI：`indexpspaudio PSPSND.BIN repl --seg N --idx N --rate R -o OUT.BIN`（不带 `--wav/--silence`）
  只改采样率；与 `--wav`/`--silence` 同用则先重采样到 R 再写入（`--keep-rate` 仍保留）。
* 验证（真实 `PSPSND.BIN`，2124 段 / 2923 样本）：
  - `tests.exe`：`stage_rate` 暂存/撤销/区间校验、循环点缩放、WAV 导入 + 改率叠加、重建重载；
  - GUI `--rateprobe <PSPSND>`：自定义→32000 后行立即 `rate=32000 size=768` 且
    `pending=1 staged=1 overRate=32000`；应用后 `applied=1`；切回「与原音频一致」恢复
    `rate=22050 size=528` 且 `pending=0`；非法输入忽略；
  - CLI `repl --seg 0 --idx 0 --rate 32000` → 写出 768 B、`check` 问题 0、回读 `#0 rate=32000 size=768`，
    其余样本 offset 顺移、逐字节不变。

## 15. A-B 循环点窗口与加载窗口（v0.15.0）

* **A-B 循环点编辑窗口**：选中行后点备注行的「A/B 循环点…」按钮弹出（`openLoopDialog()`）。
  窗口显示整段波形与当前循环区（A..B 高亮），可拖 A/B 手柄、点击波形定位/播放、输入采样数/秒/`m:ss.mmm`，
  「试听 A-B」循环播放选区。窗口内的所有编辑都只改窗口状态，「确定」时才调用暂存层：
  - PSPSND：`set_sample_loop(seg, index, startFrame, endFrame)`（帧 = 采样 / 28）。它取**暂存中的音频**
    （`over` 里的替换 / 改率结果，否则原样本），重写整段标志（`0x02` 循环体内、`0x06` 起点、`0x03` 终点），
    写回 `over` 并更新 `Sample` 的 `has_loop/loop_*`。原本没有循环点的样本也能直接新建循环；
    「清除循环」传 `start<0`，写回单个 `0x07`（单次播放）。若样本已被替换/改率，循环写在新音频上，
    之后刷新 `updateEditors()` 也能看到（`snd_eff_loop()` 优先取暂存循环）。
  - 旧版备注行的「循环起点/循环终点/保存循环」输入框与进度条上的「循环点模式」已删除：它们只改瞬时
    编辑器状态，从未写进样本，这就是“旧版 AB 改动不生效”的根因。
* **加载窗口**：`runWithLoading()` 在工作线程中执行替换/追加/保存以及 BGM 波形解码（`PROG_WAVE=100`），
  主窗口禁用但继续重绘；`WM_LOAD_PROGRESS` 回调更新旋转弧、渐变进度条、阶段文字与百分比
  （`PROG_READ/RESAMPLE/ENCODE/ENCODE_AT3/WRITE/OTHER`）。进度回调 `ProgressFn` 由
  `stage_wav / stage_rate / commit / append_sample / encode_best / resample` 与
  `bgm::replace_from_wav / append_track / encode_at3 / wav_to_at3_input` 提供。

## 16. 空闲时传输条跟随选中行（v0.15.1）

* 根因：`g_seekTotal/g_seekRate/g_loopA/g_loopB` 只在 `doPlay()` 里由 `syncTransport()` 赋值，
  未播放时一直是 0 或上一次播放的值，所以切换列表行后进度条与 `已播放 / 总时长` 时钟不变。
* 修复：新增 `syncTransportToSelection()`（`doPlay()` 开始播放后提前返回，不抢进度条）：
  PSPSND 用 `snd_eff_rate / snd_eff_bytes / snd_eff_loop`（暂存替换/改率后的有效值），PSPBGM 用
  `track().total_samples / rate` 与 `has_smpl` 的 `music_loop_start / music_loop_end`，外部文件用
  `OtherEntry` 的 `rate / frames / duration`；勾选「循环播放」时按有效循环点画 A–B 区（与播放一致）。
  调用点：`updateEditors()` 末尾（所有选行/编辑刷新）、`doStop()`、播完计时器分支、
  「循环播放」复选框切换；`doPlay()` 开始后仍由 `syncTransport()` 接管。
* 验证：`--uiprobe` 输出 `seekstate`（首行）与 `selstate`（选中带循环行后）：PSPSND 行 0
  `total=924 rate=22050`，行 20（5/1）`total=66612 rate=22045 A=33544 B=66611`；PSPBGM 行 0
  `total=1360799 A=75588 B=1360798`，行 4 `total=2790987 A=2211042 B=2790986`；外部页
  `total=133120 rate=44100`。`--shotrow <n>` 可指定截图时选中的行。

## 17. 响度自动匹配、电平表与快照（v0.16.0）

* 响度条件（`LoudnessCond`，`src/loudness.{hpp,cpp}`）：`enabled / use_peak / target_db(-18) / tolerance_db(1) /
  max_boost_db(12) / max_cut_db(-24) / ceiling(true) / ceiling_db(-1) / snd_replace / snd_append / bgm_replace / bgm_append`。
  测量对象是 16 位源 PCM（PSPSND 单声道、PSPBGM 立体声），**在重采样 / ATRAC3+ 编码之前**施加增益，因此编码结果直接带
  正确响度。增益 = 目标 − 测量值；`|增益| ≤ 容差` → 不调整；先钳制 `[max_cut, max_boost]`，再受峰值上限约束
  （`room = ceiling_db − peak_before`）；逐样本乘增益并限制在 ±`ceiling_db`（无上限时 ±32767）；结果含
  `gain_db / peak_before / rms_before / peak_after / rms_after / ceiling_hit`，状态栏后缀与日志据此生成。
  PSPSND 的 `stage_wav` / `append_sample` 与 PSPBGM 的 `replace_from_wav` / `append_track` 通过可选参数
  `const LoudnessCond*, LoudnessResult*` 接入（`nullptr` = 不处理）。
* 电平表：`audio_out` 新增 `ao_levels(double* peak_db, double* rms_db)`，在播放位置取约 40 ms 窗口的 16 位交织 PCM
  计算峰值 / 有效值（dBFS）；界面用 `WM_TIMER 1`（33 ms）刷新，未播放时衰减回 `—`。
* 快照：`snapshots\<名称>.json`（`src/json.hpp` 序列化，base64 存音频数据；`format=1`、`version="0.16.1"`）。字段：
  `audio{path,rate_mode,loop_play}`、`loudness{...}`、`pspsnd{over[{seg,index,rate,data,appended,has_loop,loop_start_frame,
  loop_end_frame}], rate_only[[seg,index]], notes[], marks[]}`、`psbgm{over[{index,data}], notes[], marks[]}`、`applied{...}`
  （由暂存重建）。恢复：校验 `app`/`format` → 若原文件缺失则中止 → 重载底包 → 恢复 PSPSND `over/over_rate/rate_only`
  （追加样本用新增的 `Pspsnd::restore_sample_meta(seg,index,rate,size,has_loop,ls,le,err)` 补回记录）→
  `Psbgm::restore_staged(index, image, err)` 按索引升序恢复（含追加轨）→ 备注 / 标记 / 应用状态 / 开关 / 设置 → 重绘。
* 验证：`tests.exe` 新增 21 项 JSON / 响度检查（真实文件实跑仍 OK）；`--loudtest`（+7.02 dB：RMS -25.02→-18.00、
  peak -22.01→-14.99）、`--snaptest`（json 14668 B；恢复后 pending=1、loop=[50,200]、rate=22050、bytes=10096、loud -20/1.5
  一致，磁盘写读 same=1）、`--playtest`（playing=1、seek 0→17408→47104、levels peak=-2.26 rms=-8.83 dBFS）全部 PASS。


## 18. 手动增益、跨页保留、任意格式导入与目录记忆（v0.16.1）

* **手动增益**：`LoudnessCond` 新增 `manual` / `manual_db`（ini 键 `loud_manual` / `loud_manual_db`）。开启时
  `loudness_apply()` 直接取 `manual_db` 为增益（跳过目标值/容差，仍先钳制 `[max_cut, max_boost]` 再受峰值上限约束），
  结果文本 `手动 +x.xx dB（RMS: a → b dBFS）`，状态后缀 `· 手动 +x.xx dB`，日志同样记录；对话框新增「手动增益（优先于
  自动响度）」复选框与 dB 输入（`kLoudIdManual` / `kLoudIdManualDb`），`--loudtest` 增加 manual 用例，`tests.exe`
  新增 4 组手动增益检查。
* **跨页保留与切换提示**（v0.16.5 备注：切页询问在 v0.16.4 已取消，见 §21；下方描述为 v0.16.1 原始实现）：`v17_park_tab()` 在切页/打开外部目录/打开容器前把当前页的 `g_kind_* / g_rows_* /
  g_applied_* / g_top_tab / g_sel_tab` 存好；`v17_confirm_switch()` 在 `pendingCount()>0` 时弹出「保存并继续 / 不保存
  继续 / 取消」（保存走 `v17_save_current()`，与「保存并导出…」同路径）；`switchTab()` 与 `openOtherDir()` 不再
  调用 `closeCurrent()` 清空两个容器的暂存，切回时恢复列表、选中行与应用标记。`doOpen()` 打开容器时：提示统计
  `g_ps.pending()+g_bg.pending()`，只清除即将被替换的那个容器的暂存（`v17_park_tab()` 保留另一页），`doRevert()`
  只对当前页生效（PSPSND 重新 `load()` 原文件，sample 循环标记与追加记录回到盘上状态）。
* **任意音频导入**：导入文件对话框改为 `filter_audio()`（`wav;mp3;flac;mp4;m4a;ogg;wma;aiff;aac;at3;at9`）；
  `v17_to_wav()` 对非 `.wav` 用 `ensureDecoder()` + `Psbgm::decode_file()` 在加载窗内解码成临时 WAV（`ipsaudio_import.wav`），
  `v17_choose_snd_source()` 统一「同目录 PSPBGM 选曲 / 本地音频」流程（v0.16.5 起同目录分支已删除，只剩文件对话框）；实测 MP4/AAC 48 kHz→22050 与 FLAC 96 kHz→22050
  都能成功 stage（`--v17test <PSPSND.BIN> <extra.flac>`：`import used=1 converted=1 frames=... ch=2 staged=1`）。
* **同目录 PSPBGM 选曲**（v0.16.5 已全部移除，见 §22；下方为 v0.16.1 原始实现）：`v17_sibling_pspbgm()` 检查 `g_ps.path` 同目录的 `PSPBGM.BIN`；存在时 `v17_choose_snd_source()`
  弹 `S_PSPBGM_FOUND`（是=选曲 / 否=选音频文件 / 取消）；`pick_pspbgm_track()` 为 660×440 模态窗口（列表：序/名称/采样率/
  时长/循环，双击或确定选曲，取消返回），`v17_decode_pspbgm_track()` 在加载窗内用 `Psbgm::decode_wav()` 解码所选轨到
  临时 WAV（`ipsaudio_bgmsrc.wav`）。
* **外部格式播放修复**：OTHER 页 `doPlay` 解码失败时记录日志并弹出 `S_OTHER_PLAYFAIL`（带原因）；`runPlayProbe` 的
  通过条件改为 `got && peak > -50.0 && pos_mid > 0`（短 clip 播完不再误判）。`--playtest <目录> <bmp>` 已验证
  `01_ok01.wav` 等与 MP4 行可播放。
* **目录记忆与快照**：ini 新增 `dir_open` / `dir_other` / `dir_import` / `dir_export` / `dir_save`；
  `v17_remember_dir()` 在每次文件/文件夹选择后写入，`v17_init_dir()` 给 `OPENFILENAME::lpstrInitialDir` 与
  `pick_folder()` 设初值。快照 JSON 的 `audio.other_dir`、`other.root`、`other.dirs{open,other,import,export,save}` 保存
  这些路径；恢复时调用 `v17_remember_dir` 写回 ini，若快照是 OTHER 页则重新 `openOtherDir()` 打开文件夹；`S_SNAP_HINT`
  三语同步更新。
* 验证：`tests.exe build\data\PSPSND.BIN` OK（真实文件）；`bgm_test.exe PSPBGM.BIN` 70 checks OK；`--v17test` 输出
  `RESULT pass=1`（跨页保留、外部格式往返、快照目录字段 `dirs=1 other_dir=1`）；`--loudtest`/`--snaptest`/`--playtest`
  均 pass；`--playtest <外部格式目录>` `RESULT pass=1`。

## 19. A-B 试听低延迟（v0.16.2）

* **问题**：A-B 循环试听在 B 点跳回 A 点时听感延迟明显。`fill()` 本身一直按样本精确回绕，延迟来自播放层：
  旧 `audio_out.cpp` 用 `CALLBACK_NULL` + 5 ms 轮询 `Sleep(5)` 补缓冲，22 kHz 下每块 1024 帧（46 ms）× 4 块，
  且 `ab_start_preview()` 从样本 0 起播（A 点不靠近开头时先放前奏），也没有 1 ms 定时精度。
* **修复**：`audio_out.cpp` 改为事件驱动（`waveOutOpen` 带 `CALLBACK_EVENT`、每播放器一个事件、`WaitForSingleObject(ev,4)`），
  缓冲改为 10 ms/块（`rate/100`，钳 256..2048）× 8 块，`ao_play` 时 `timeBeginPeriod(1)` / 停止时 `timeEndPeriod(1)`；
  `AudioClip` 新增 `start_frame`，`ab_start_preview()` 在有循环时 `clip.start_frame = wa`，试听从 A 开始。
* **无头测量**：新增 `--ablat <file> <seg> <idx> <A> <B> [ms]`（`runAbLatProbe`，写 `ablat.txt`）：播放 A-B 循环，
  每 1 ms 读 `ao_position()` 统计回绕间隔与位置更新间隔、有效速率：
  * PSPSND 5/1（1.522–3.022 s，1.500 s 循环）：`period_ms=1499.7 wraps=3 mean_wrap_gap=1500.9 min=1500.3 max=1501.5
    jitter=1.2 eff_rate=22047.7 (+0.01 %) max_pos_gap_ms=21.9 RESULT pass=1`。
  * PSPBGM 0（0.300–0.850 s，0.550 s 循环）：`period_ms=550.0 wraps=10 mean_wrap_gap=550.0 min=548.9 max=551.0
    jitter=2.1 eff_rate=44106.6 (+0.01 %) max_pos_gap_ms=13.0 RESULT pass=1`。
* 回归：`tests.exe build\data\PSPSND.BIN` OK；`bgm_test.exe PSPBGM.BIN` 70 checks OK；`--v17test` / `--snaptest` /
  `--loudtest` 均 `RESULT pass=1`；`--abtest` 循环值与输入一致。

## 20. 弹窗关闭闪屏与列宽跟随（v0.16.3）

* **问题 1（闪黑屏）**：关闭「响度条件…」等模态窗口时，主窗口会短暂消失一帧、桌面/其它应用透出来。原因是这些窗口都
  是 `WS_POPUP` 模态弹窗（`v16_make_dialog()`，主窗口为 owner、打开期间 owner 被 `EnableWindow(parent, FALSE)`
  禁用），关闭路径直接 `DestroyWindow(d)`；销毁活动弹窗时 Windows 会先激活上一个前台窗口（另一个应用），
  造成一帧"别家窗口盖住编辑器"。抓帧复现：取消后约 0.01–0.07 s 出现暗帧（亮度 228→124），画面为主窗口消失、响度窗口仍在。
* **修复 1**：新增 `v16_close_dialog(HWND d)`（在 `loop_ask_proc` 前）：先 `EnableWindow(owner, TRUE)`、
  `SetActiveWindow(owner)`、`SetForegroundWindow(owner)`，再 `RedrawWindow(owner, nullptr, nullptr,
  RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN)`，最后 `DestroyWindow(d)`；`ask_loop_export`、`ab_*`、
  `pick_*`、`runWithLoading`、`loud_*`、`snap_*` 的 `DestroyWindow` 全部改用该函数；各模态尾部在
  `EnableWindow(parent, TRUE)` 后追加 `RedrawWindow(parent, ... RDW_UPDATENOW | RDW_ALLCHILDREN)`。
  复测：关闭响度窗口期间抓帧 25 帧，最小亮度 237.6（旧版暗帧 124），无暗帧。
* **问题 2（列宽不跟随）**：列表为 owner-draw（`LVS_OWNERDRAWFIXED` + `paint_row()`），单元格按静态缓存
  `g_colW` 排版；`rebuildColumns()` 只在列表重建时填默认列宽。拖动表头分隔线后表头变宽/变窄，但 `g_colW`
  不变，行数据仍按旧列宽绘制。
* **修复 2**：`paint_row()` 的列宽改为 `ListView_GetColumnWidth(g_list, col)` 实时读取；用
  `LVM_SETCOLUMNWIDTH` 改列宽后截图验证：表头与行内容同步移动。
* 回归：`tests.exe build\data\PSPSND.BIN` OK；`bgm_test.exe PSPBGM.BIN` 70 checks OK；`--v17test` /
  `--snaptest` / `--loudtest` 均 `RESULT pass=1`；`--abtest` 一致。

## 21. 切换页面不再询问、PSPBGM 选曲窗直达（v0.16.4）

* **切换页面不再询问**：`switchTab()` / `openOtherDir()` 不再调用 `v17_confirm_switch()`（原「保存到 mod 文件并继续 /
  保留内存 / 取消」询问框）；切页时总是把当前页的暂存修改、滚动位置、选中行与应用标记留在内存（`v17_park_tab()`），
  拍平后离开的页面暂存仍保存在 `g_ps` / `g_bg` 的 `over` 与 `g_applied_*` 中，切回即恢复。同时删除不再使用的
  `v17_save_current()`、`v17_confirm_switch()`、`g_lastSavePath`、`g_lastSaveBytes`、`g_v17Quiet` 及其前向声明/探测赋值；
  `--v17test` 的跨页保留断言保持 `RESULT pass=1`。
* **同目录 `PSPBGM.BIN` 选曲窗直达**（v0.16.5 已整个移除，见 §22）：`v17_choose_snd_source()` 去掉询问框（原「是否从 PSPBGM 中选择曲目？」MessageBox），
  改为：同目录找到 `PSPBGM.BIN` → 直接打开曲目选择窗；窗口加「选择本地音频…」按钮（`kPickIdLocal = 3211`），选择后回到
  本地音频文件对话框（任意格式，自动转临时 WAV）。选择窗返回值：0=取消/关闭，1=选中 PSPBGM 曲目（`file_wav` 临时 WAV），
  2=选择本地音频（`file_wav` 置空，调用方改走文件对话框）。i18n 新增 `S_PSPBGM_LOCAL`（三语）。
* **无头验证**（`build\tmp\test_picker.py`，ctypes 驱动真实 GUI）：打开同目录含 22,953,984 B `PSPBGM.BIN` 的
  `build\data\PSPSND.BIN`，对 ListView 发 WM_LBUTTONDOWN/UP 选中第 0 行后 PostMessage `WM_COMMAND 1005`（替换 WAV…）：
  顶层窗口为 `IPSAudioPspBgmPickClass`「从 PSPBGM 选曲」+ 主窗口（无任何 `#32770` 询问框）；发 `3010`（取消）后选择窗消失；
  再次打开后发 `3211`（选择本地音频…）→ 出现系统「打开」对话框（`#32770`），关闭后主窗口仍存活。
  截图：`build\tmp\v4_picker.png`（选择窗：曲目列表 + 左下「选择本地音频…」+ 取消/确定）。
* 回归：`tests.exe build\data\PSPSND.BIN` OK；`bgm_test.exe PSPBGM.BIN` 70 checks / 0 failed；`--v17test` `RESULT pass=1`。

## 22. 取消同目录 PSPBGM 检测（v0.16.5）

* 需求：用户要求「取消检测同目录 PSPBGM 的所有衍生操作」——连同 v0.16.4 的「选曲窗直达」一起移除。
* `src/gui_win32.cpp` 删除：`v17_sibling_pspbgm()`（原来按 `g_ps.path` 同目录找 `PSPBGM.BIN`，L3820 起）；
  曲目选择窗整段（`PspBgmPick` 结构、`kPickIdLocal`/`g_pickDlg`/`g_pickAutoShot`/`kPickDlgClass`、
  `pick_dlg_proc()`、`pick_pspbgm_track()`，原 L3859–4100）；`v17_decode_pspbgm_track()`（原 L4103）；
  以及 `v17_choose_snd_source()` 内的同目录分支（原 L4139–4168）。`v17_choose_snd_source()` 现在只做：
  打开音频文件对话框（`filter_audio()`，初始目录 `dir_import`）→ 记目录 → `v17_to_wav()` 解码非 WAV → 填 `desc`。
  调用方 `doReplace()` / `doAppend()` 无需改动（签名不变）。前向声明 `pick_pspbgm_track` /
  `v17_decode_pspbgm_track` / `v17_sibling_pspbgm` 同步删除；保留 `v17_to_wav()`（任意格式导入）。
* `src/i18n.hpp/.cpp` 删除枚举项 `S_SWITCH_ASK`（v0.16.4 后已无引用）与 `S_PSPBGM_FOUND`、`S_PSPBGM_PICK`、
  `S_PSPBGM_COL_IDX/NAME/RATE/DUR/LOOP`、`S_PSPBGM_ERR`、`S_PSPBGM_SRC`、`S_PSPBGM_LOCAL`，三张表各删 11 行（保持枚举与表索引对齐）。
* 验证（`build\tmp\test_picker.py`，v0.16.5 版）：打开同目录含 `PSPBGM.BIN` 的 `build\data\PSPSND.BIN`，选中第 0 行后
  PostMessage `WM_COMMAND 1005`（替换 WAV…）：顶层窗口只有主窗口 + 系统「打开」对话框（`#32770`），不存在
  `IPSAudioPspBgmPickClass` 选曲窗，也无任何提示框；关闭对话框后主窗口存活。
* 回归：`tests.exe build\data\PSPSND.BIN` OK；`bgm_test.exe PSPBGM.BIN` 70 checks / 0 failed；`--v17test` `RESULT pass=1`。

## 23. 修改记录（v0.16.6）

* **目的**：编辑器的每一次修改写一条可追溯的记录（何时 / 何地 / 增改 / 删除），对应需求 m16700
  「现在大部分操作都有修改记录，但部分修改没有，请检查所有可能的修改渠道并添加修改记录，修改记录要带上何时、何地、增改了什么、删除了什么」。
* **位置与格式**：与其它 `logf()` 行同写 `IndexPSPAudioEditor.log`（exe 同目录，UTF-8，行首 `[YYYY-MM-DD HH:MM:SS] `），
  记录主体为
  `修改记录 | 何时=<YYYY-MM-DD HH:MM:SS> | 何地=<页面>[ · 文件 "<文件名>"][ · <目标>] | 增改=<内容> | 删除=<内容>`；
  空内容写 `（无）`。`何地` 的页面为 `PSPSND` / `PSPBGM` / `外部格式` / `未打开`，目标如
  `段 5 #1 "SE_INDEX_PNOTE_SCOREUP"`、`轨 4 "BGM_INDEX_BTL02"`、`快照`、`响度条件`、`待应用修改`、`导出容器`。
* **实现**（`src/gui_win32.cpp`）：`edit_stamp()` / `edit_page()` / `edit_file_of()` / `edit_where()` / `edit_where_row()`
  / `edit_row_label()` / `edit_pending_list()` / `edit_loud_choice()` / `edit_loud_diff_text()` 等辅助；
  `edit_record_write()`（约 L1115）拼行，`edit_record()`（约 L1122）写日志并在写前 `flush_rate_record()`；
  `edit_record_rate()` + `flush_rate_record()` 处理采样率即时输入的合并；`record_open()`（约 L1224）
  统一 `doOpen()` 的打开记录并与 `--edittest` 共用；`v16_load_audio_path()` 的无对话框加载单独记录。
* **覆盖渠道**：

| 渠道 | 增改 | 删除 |
|---|---|---|
| 备注（失焦/切行） | `备注：（空） → "…"` | `备注："…"` |
| 采样率 / 重采样 | `重采样：采样率 A → B Hz（原采样率 A Hz）`；`取消自定义采样率：采样率 A → B Hz` | `原采样率 A Hz` / `自定义采样率 A Hz` |
| 替换音频（PSPSND） | `替换音频：<src> → <行>（old Hz / old B → new Hz / new B）[ + 响度选择]` | 原音频 / 原循环点 |
| 替换音频（PSPBGM，WAV→AT3） | `替换音频（WAV）：<src> → <行>（N 采样 / B）[ + 响度选择]` | 原音频 / 原循环点 |
| 替换音频（PSPBGM，AT3 镜像） | `替换音频（AT3 镜像）：<src> → <行>（N 采样 / B）` | 原音频 / 原循环点 |
| 追加音频（PSPSND / PSPBGM） | `追加音频：<src> → 段 a 新条目 #b（…）` / `→ 新轨 i（…）` | （无） |
| 应用并保存 | `应用并保存：确认 N 处待应用修改（<列表>）` | （无） |
| 保存并导出 | `保存并导出：<文件名>（PSPSND_mod.BIN，N B，含 N 处修改）：<列表>` | （无） |
| 放弃修改 / 还原该行 | `放弃修改：回退到已保存内容` / `还原该行：撤销待应用的修改（放弃修改）` | 丢弃的暂存修改列表 |
| 快照 保存/覆盖 | `保存快照："<名>"（暂存 N 处，文件 <path>，N 字节）` | 覆盖时：`同名旧快照 "<名>"` |
| 快照 删除 / 恢复 | `恢复快照："<名>"（…）` | `删除快照："<名>"（文件 …）`；恢复时入口丢弃的暂存修改或（无） |
| 响度条件设置 | 仅字段差异（`目标值：-18.00 → -20.00 dBFS`、`手动增益：开` 等） | （无） |
| A-B 循环点 | `设置循环：<旧> → <新>（帧 a–b / 采样 a–b）`、`取消循环：改为单次播放` | 原循环点（无则空）；A/B 未变化不记录 |
| 打开文件（`doOpen`） | `打开文件：<文件名>（PSPSND，N 段 / M 样本 · PSPBGM，K 轨）` | 丢弃未保存的暂存修改（`段 a #b` / `轨 i` 列表） |
| 打开文件（`v16_load_audio_path`） | `打开文件：<完整路径>` | `丢弃未保存的暂存修改 N 处` |
| 标记（右键） | `标记：无 → 待改` 等 | `标记：<旧标记>` |

* **不记录**：对话框「确定」只暂存（A/B、响度、备注/标记在应用或落盘时记录），取消不产生记录；只读导出（导出 WAV…、导出循环 WAV…）、
  日志、帮助、语言切换不记录；v0.16.4 起切页只是暂存（不丢弃，因此无记录）。
* **验证**：`--edittest build\data\PSPSND.BIN` → `build\edittest.txt` 21 项全 PASS（格式、备注增删、采样率合并/幂等、应用、保存、放弃、
  快照保存/覆盖/删除、打开丢弃、`record_open` SND/BGM）；`--abtest` 改循环有记录、同帧循环无记录（实测）；回归
  `--v17test / --loudtest / --snaptest / --playtest` 均 `RESULT pass=1`；`tests.exe build\data\PSPSND.BIN` 全过；
  `bgm_test.exe` 真实 PSPBGM.BIN `OK: 70 checks, 0 failed`。

## 24. 导入后可反复调整增益（v0.16.7）

* **问题**：v0.16.1 起响度条件只在「替换/追加音频」那一刻生效，导入之后再去「响度条件…」改条件/手动增益，
  已导入音频的音量不会再变。对应需求 m16490「当音频导入后，每次调整音频增益该音频的音量将被调整，而不是再也修改不了了」。
* **方案**：导入时把源 WAV 另存到 `gain_src\gNNN.wav` 并记 `GainItem`（kind、目标 `(a,b)`、是否追加、条目名、
  上次生效的条件 `cond`、`gain_on`、源文件路径）；响度窗口确定后（或 `--loudshot` 探针后）调用 `gain_apply_all()`：
  对每个「当前条件/范围」与上次生效状态不同的条目从源文件重新生成：替换条目走 `stage_wav()`（保持采样率与
  循环标记、不增删样本），追加条目走 `Pspsnd::restage_appended()`（原地更新 `over[{seg,index}]` 与 `sp->size`，
  保留循环标记），PSPBGM 条目走 `replace_from_wav(…, 当前轨音乐循环点, scale_from_total=0)`（同一轨原地
  重编码，保持总时长与循环点）。
* **条件语义**：`want = g_loud.enabled && gain_scope_on(kind, appended)`；`gain_on` 记录条目当前是否带增益；
  `want==gain_on` 且条件相同 → 跳过；`want=false` → 从源文件恢复原始电平；范围关闭（PSPSND/PSPBGM × 替换/追加）
  同样触发恢复。
* **生命周期**：`closeCurrent()`（打开其它文件/切换容器）→ `gain_clear()`；`doRevert()`（放弃修改）→
  `gain_forget_kind(g_kind)`；`revertRow()`（还原该行）→ `gain_forget(a,b)`；`v16_snapshot_restore()` 开头
  `gain_clear()`（快照恢复的待应用音频不保留源文件，不参与后续重算）。同一行再次导入时 `gain_track()` 先
  `gain_forget()` 覆盖旧来源。
* **记录**：`重新应用增益：<条目>；<新条件> | 删除=上一版：<旧条件>`，`何地` 由 `gain_where_row()` 按条目自身页面
  与文件生成（跟踪跨页共享）；条件未改变不写记录。
* **附带修复**：PSPSND 追加的真实索引 `Sample::index = sec->last+1` 与样本列表位置不同，v0.16.7 起追加条目
  的跟踪/记录/状态改用真实索引（此前记录里写的是列表位置）；`stage_wav()` 循环缩放改为读取当前待应用字节的
  0x06/0x03 帧标记（第一次重算采样率/内容变化后循环点随之缩放，多轮重算不再累积漂移）。
* **验证**：`--gaintest <PSPSND.BIN> [PSPBGM.BIN]` → `build\gaintest.txt` 22 项全 PASS（自动 -18 dBFS、手动 -12/+6、
  关闭恢复源电平、再开启自动、追加条目 -12→-6 不增样本且循环保持、放弃修改清除跟踪且不再暂存、PSPBGM 替换后
  -12 保持 total=35280 与循环 1960..35279、日志含 `重新应用增益`）；`tests.exe` / `bgm_test.exe`（70）/ `--edittest`
  （21 项）/ `--loudtest / --snaptest / --v17test / --playtest` 全过。

## 25. 按条目手动增益与 PSPBGM 任意格式（v0.17.0）

* **手动增益按条目**：`GainItem` 新增 `man_on` / `man_db`。`loudness_apply()` 语义不变，但由
  `gain_effective(it)` 为每条已导入条目生成生效条件：`c = g_loud`（`manual` 清零）；若 `it.man_on`
  → `c.manual = true; c.manual_db = it.man_db; c.enabled = true`，否则
  `c.enabled = g_loud.enabled && gain_scope_on(it.kind, it.appended)`。`g_loud.manual` 不再被导入 /
  重算使用（`loud_load_prefs()` 与 `v16_loud_from_json()` 读入后清零）。
* **对话框**：`openLoudnessDialog()` 打开时用 `gain_selected()`（当前选中行匹配 `GainItem`）确定目标
  条目 `st.gain_item`；手动增益控件只在目标存在时启用，标签显示 `手动增益目标：<条目>` 或
  `（未选中已导入条目）`；OK 把手动值存入 `st.gain_man_on/gain_man_db` 并清零 `g_loud.manual`，关闭后
  写回目标 `GainItem`，调用方再 `gain_apply_all()`——逐条按 `gain_effective()` 与上次生效条件比较，
  只重算变化的那一行。
* **自动条件全局**：修改目标值 / 允许范围 / 最大提升 / 最大衰减 / 峰值上限 / 应用范围 后，无手动增益的
  条目按新条件重算；带手动增益的条目不跟着变（除非清掉勾选）。关闭自动响度时手动增益仍生效，仍受
  峰值上限约束。
* **PSPBGM 任意格式**：PSPBGM 页的 `doReplace` / `doAppend` 对非 WAV 源统一走 `v17_to_wav()`（解码器
  `ensureDecoder` → `decode_file`）；`ensureEmbeddedDecoder()` 优先于外部 `at3tool` / `ffmpeg`，且
  `doOpen` / `v16_load_audio_path` 加载 PSPBGM 时都走内嵌解码器。替换用
  `replace_from_wav(..., 旧轨音乐循环点, old_total)` 缩放循环点，追加用 `append_track()`；两者成功后
  `gain_track()` 记录来源并保留解码后的 WAV 副本（临时文件随后删除）。
* **记录 / 文案**：替换 / 追加条目名带源格式（`MP3→WAV` 等）；`edit_loud_choice()` 对手动增益仍输出
  「手动增益 ±x dB（优先于自动响度）」；响度窗口提示文案按条目语义改写；i18n 新增 `S_LOUD_MANUAL_TARGET`
  与 `S_LOUD_MANUAL_NONE`。
* **验证**：`--gaintest <PSND> <PBGM> <mp3> <mp4>` → 49 项全 PASS（逐行手动增益只影响选中行、自动条件
  只重算非手动行、关闭自动保留手动增益、BGM 替换 / 追加非 WAV 及再调增益保持时长与循环、日志记录）；
  `--edittest` 21、`tests.exe`、`bgm_test.exe`（70）、`--loudtest / --snaptest / --v17test / --playtest`
  全过；`docs/img/loudness_*.png` 已按新界面重截。

## 26. 恢复快照后仍可手动调节增益（v0.17.1）

* **原因**：`v16_snapshot_restore()` 先 `gain_clear()`，恢复暂存条目后只做 `gain_track_restored()`（把恢复音频
  解码写进 `gain_src\` 作为源），没有保存/恢复每行的 `man_on` / `man_db`；而且源是「已加过增益的恢复音频」，
  再次手动调增益只能叠加（相对已渲染音频的 delta）。旧版本快照没有 `gain` 信息，无法还原原始源。
* **快照格式**：`snd.over[]` 与 `bgm.over[]` 每个条目新增 `gain` 对象：`{on, man, man_db, item, src}`，其中
  `on` / `man` / `man_db` / `item` 为该行增益状态与条目名，`src` 为加增益前的源 WAV（base64）。
  生成见 `gain_find_item()` + `v16_snapshot_json()`。
* **恢复流程**：`v16_snapshot_restore()` 用 `struct GainRestore` 收集每个条目的 `gain` 信息
  （`snd_gains` / `bgm_gains`）；跟踪循环（`gain_track_restored()`）之后，按条目覆盖保存的 `src`
  （`v16_write_file(it.src, gr->src)`）、`item`、`man_on` / `man_db` / `gain_on` 与 `cond`
  （`it.cond = gr->on ? gain_effective(it) : LoudnessCond()`）。旧快照无 `gain` 时保留「解码恢复音频作源、
  无手动增益」的兼容路径。
* **语义**：恢复后与刚导入一致——手动增益按源文件绝对电平重算（如源 −15.26 dBFS + 手动 −12 dB → −27.27 dBFS），
  自动行跟随自动条件变化、手动行不受影响，循环标记与时长保持；`gain_selected()` 可命中恢复行，对话框
  自动启用「手动增益（仅对选中条目）」并显示条目名。
* **验证**：`--resttest <PSPSND.BIN> <PSPBGM.BIN>` → 25 项全 PASS（`build\resttest.txt`）：
  `snapshot saves gain state and source`、`restored row keeps its manual gain state`、
  `restored auto row keeps its automatic state`、`restored row manual gain re-applies`（r0 −23.27 → −27.27，
  另一行保持 −17.99）、`restored manual row survives an automatic change`、`restored automatic row follows the
  automatic change`、`restored manual row keeps loop markers`、`restored bgm row keeps its manual gain state`、
  `restored bgm manual gain changes bytes`、`restored bgm manual gain keeps length`（total 35280）与
  `keeps loop markers`（1960..35279）；回归 `--gaintest` 32、`--edittest` 21、`tests.exe`、`bgm_test.exe`（70）、
  `--loudtest / --snaptest / --v17test / --playtest` 全过。
