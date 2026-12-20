# IndexPSPAudioEditor

[![ci](https://github.com/ArmorXzz/IndexPSPAudioEditor/actions/workflows/ci.yml/badge.svg)](https://github.com/ArmorXzz/IndexPSPAudioEditor/actions/workflows/ci.yml)
[![release](https://img.shields.io/github/v/release/ArmorXzz/IndexPSPAudioEditor)](https://github.com/ArmorXzz/IndexPSPAudioEditor/releases)

[English](README.md) | **简体中文** | [日本語](README.ja.md)

《魔法禁书目录 PSP》音频查看 / 修改工具：**PSPSND**（`PSP SOUND`，音效与语音）与
**PSPBGM**（背景音乐，RIFF 容器内的 ATRAC3plus，带循环点）。
单个 `.exe`，无需任何运行库。

![PSPSND](docs/img/gui_snd_zh.png)
![PSPBGM](docs/img/gui_bgm_zh.png)
![A-B 循环点窗口](docs/img/ab_editor_zh.png)
![加载窗口](docs/img/loading_zh.png)
![响度匹配](docs/img/loudness_zh.png)
![快照](docs/img/snapshots_zh.png)
![电平表](docs/img/meter_zh.png)

## 功能

- **按循环点导出 WAV**：所选样本/曲目有循环点时，*导出 WAV…* 会先询问「按循环点循环几次」（默认 0 = 只导出一次），
  并把上次填写值记在 ini 里；命令行对应 `--loop N`（`dump`、`bgmwav`）
- **导出默认文件名与伴随 AT3**：*导出 WAV…* 的默认文件名优先取该行的**备注**，没有备注则用**名称**
  （音效取第一个别名、BGM 取曲名；非法字符替换成 `_`）；在 PSPSND 页导出的是**当前选中的音效样本**，
  不会再误取 BGM；在 PSPBGM 页 *导出 WAV…* 会询问**是否同时导出 AT3**（默认不导出），不导出时不会在输出目录
  留下 `.src.at3` 临时文件；含中文的路径也能正常导出
- **导出结果提示**：每次导出/保存成功都会弹窗（并写日志）告知写出的路径，失败也会弹窗说明原因；
  PSPSND 页不再出现两个重复的「导出 WAV…」按钮；外部格式页改为紧凑布局（不再留空的状态/操作列），
  名称列加宽，备注行按「备注 → 保存备注 → A/B 循环点 → 采样率」排布；没有循环点的样本可在
  A-B 编辑窗口里新建或清除循环，行末尾的「还原」只会作用于改过的行
- **列表保持滚动位置**：保存备注/循环、替换/追加、应用、保存、还原、标记等修改条目后，列表保持当前滚动位置
  与选中行，不再跳回顶端；`PSPSND` / `PSPBGM` / 外部格式三个页面各自记住上次的滚动位置与选中行，切换页签来回也
  不丢位置；只有打开新文件时才回到顶端
- 按容器真实的索引表解析（`count / chunk 2048 / shift 15`），不依赖写死的偏移
- 可打开整份 `PSPSND.BIN` / `PSPBGM.BIN`，也可打开**单独一段**或任意改名的文件 —— 按内容识别，
  不看文件名与扩展名
- 顶部有 **两个导航页**（`PSPSND` / `PSPBGM`）：两边各自保留自己的文档、选中行与暂存修改，
  可以同时处理一个音效文件和一个音乐文件，随时来回切换，不用重新打开
- 列出每个段 / 样本 / 轨的 **DAT12 名称**、采样率、字节数、时长与**循环点**
- **试听**：PS-ADPCM 走 `waveOut` 流式后端播放；ATRAC3+ 由**编进程序内部**的解码器解（约 1.2 MB，
  FFmpeg 7.1 只保留 `atrac3p`，作为 Win32 资源嵌入，首次使用时释放），**不需要安装任何东西**
- **播放器式传输条**：扁平浅色界面，大号圆角播放/暂停按钮、停止按钮、已播放/总时长时钟，以及一条
  占满宽度的进度条；拖动进度条可跳转正在播放的音频，也可用键盘微调（见下）
- **空闲时进度条跟随选中条目**：未播放时进度条、`已播放 / 总时长` 时钟与进度条上的 A–B 循环区按
  当前选中行（PSPSND 样本 / PSPBGM 轨道 / 外部文件）显示，点选列表即可看到该条目的时长与循环标记；
  点播放后由播放过程接管，停止或播完自动回到选中条目
- **A-B 循环点编辑窗口**（*A/B 循环点…*）：每个样本与 BGM 轨道都有一个独立的循环点编辑窗口 ——
  完整波形、可拖动的 A/B 手柄、点击定位、采样数/秒/`m:ss.mmm` 数值输入、**保存前试听这段 A/B 区间**、
  「设 A = 当前位置 / 设 B = 当前位置」、「还原」、「清除循环」。原本**没有循环点**的样本也能直接创建循环
  （PSPSND 重写标志字节，BGM 自动插入 `smpl` 块）；替换带循环样本的音频时，旧区间按新长度等比保留。
  它取代了旧版的内联循环输入框与进度条上的“循环点模式”（旧版 A/B 改动只停在暂存层，从未写进音频）
- **异步加载窗口**：*替换 WAV…*、*追加 WAV…*、解码 BGM 波形、*保存并导出…* 都在工作线程里执行，
  并弹出带动画的加载卡片（旋转弧、进度条、当前阶段与百分比），界面不再卡死无响应
- **导入音频自动响度匹配**：*响度条件…*（A/B 循环点按钮旁）为每次导入的 WAV 定义可选增益，使其落在目标响度上——
  指标可选有效值（RMS，默认）或峰值，目标值（默认 `-18 dBFS`）、允许误差（`±1 dB`）、最大提升（`+12 dB`）、
  最大衰减（`-24 dB`）、可选的峰值上限（`-1 dBFS`），以及四个作用范围开关（PSPSND 替换 / 追加、PSPBGM 替换 / 追加）。
  增益在 16 位源 PCM 上测量（重采样 / ATRAC3+ 编码之前）；最近一次检查结果显示在对话框、状态栏（如 `响度 +3.20 dB`）
  和日志里。手动增益自 v0.17.0 起只对当前选中的已导入条目生效（每条独立）；PSPBGM 替换 / 追加音频支持任意可解码格式（MP3、MP4、FLAC 等）
- **电平表**：播放时传输条卡片显示**峰值**与**有效值**电平条（-60…0 dBFS，绿 / 黄 / 红三段）与 dBFS 读数；
  停止后回落为 `—`
- **快照**：*暂存 / 恢复…* 把整个内存中的工作状态（打开的文件、页面与选中行、暂存的 PSPSND 样本 / 采样率 / 追加记录、
  暂存的 PSPBGM 轨道（含追加）、备注、标记、应用状态、开关与响度条件）保存为 `snapshots\<名称>.json`，之后可恢复，
  不会改动磁盘上的音频文件
- **键盘微调**：焦点在进度条上时，←/→ 为 ±1 帧，Shift 为 ±10，Ctrl 为 ±100
- 无闪烁绘制（进度条与按钮行双缓冲，时钟标签不再逐帧擦除重绘）
- **导入任意 WAV**（PSPSND）：读取源格式（8/16/24/32 位整数、32/64 位浮点、单/双声道），
  下混为 **16 位单声道**，重采样到**该样本自身的采样率**，再编码为 **PS-ADPCM**，只替换裸音频流
- **单样本采样率可选（实时生效）**：PSPSND 页「采样率」下拉可在「与原音频一致」（默认，替换时保持原记录采样率；
  切回它即撤销未应用的改率）和「自定义」之间切换；自定义时输入 4000–96000 Hz 的目标采样率，**改完数值立即**
  把当前选中的样本重编码到该率并暂存——列表马上显示新的采样率/字节数/时长（循环点等比缩放，带 `*` 表示暂存改动），
  再点「应用并保存…」/「保存并导出…」写入容器，不需要先替换 WAV；非法输入输入时忽略、失焦还原为有效值。
  替换/追加的音频也会重采样到该率并把记录里的采样率一并改写（追加时选「与原音频一致」= 沿用 WAV 自身的采样率）
- **修复替换/追加后同组音频杂音**：PSPSND 样本区起点由条目头 desc2 描述符决定（游戏端按它定位），
  重建时同步重写 desc1/desc2 并按 32 字节对齐布局；此前不更新描述符导致同一段内其它样本在游戏里
  识别错位/出现杂音（细节见 `docs/PSPSND.md` 第 13 节）
- **「应用」与「保存」分离**：*替换* 只是暂存，*应用* 只做标记（**序号变绿**），
  *保存并导出* 才一次性重建索引并写出 BIN。已改但未应用的行序号为**红色**，暂存行带 `*`。
  每行末尾有 **还原** 按钮（右键菜单里也有），可单独把该条目恢复原状
- **标记**：右键行序号可用颜色标记 —— **待更改**、**待探明**、**有意思**，写在侧车文件里，
  重启后仍在
- 被选中的行即使列表失去焦点也**保持蓝色高亮**
- `check` 校验每个段与样本（越过段尾检测、content-length / audio-base 不变式）
- 运行时切换语言：English / 简体中文 / 日本語，记在 `IndexPSPAudioEditor.ini`
- 详细运行日志写在 exe 旁（`IndexPSPAudioEditor.log`），另有 `diag` 命令

### PSPBGM（背景音乐）

同一个窗口也能打开 `PSPBGM.BIN`（同样按内容识别），`PSPBGM` 页显示：

- 40 条轨道，每条都是完整的 RIFF/WAVE ATRAC3plus 文件；逐轨列出采样率、时长、采样数、
  循环起点、循环终点与循环体长度
- **循环点可编辑**（在 **A-B 循环点编辑窗口**里，使用*音乐坐标*，即 `at3tool -loop S E` 接受的那套数字）。
  编辑器按 `loop = music + fact[1]` 写进 RIFF 的 `smpl` 块，游戏的 `sceAtracSetLoopNum(-1)`
  照常生效并循环新区间 —— **不需要改 EBOOT**；原本没有 `smpl` 块（单次播放）的轨道在第一次应用时
  自动插入 `smpl`
- **试听**用内置解码器解码并按 `fact[0]` 截断后播放，RIFF 块尾填充不会进扬声器。
  *导出 AT3* 写原始成员，*导出 WAV* 写解码后的 WAV（导出前会询问是否把该 AT3 一并保留）
- **替换** AT3 成员（会校验 RIFF/WAVE + ATRAC3plus GUID + `fact` + `data`），与 PSPSND 一样先暂存，
  最后统一重建一次容器表
- **也可从 WAV 替换**：先把文件重采样到该轨的采样率（44100 Hz），转成 `at3tool` 要的 16 位立体声，
  再用 **Sony 的 `at3tool -e`** 编码 ATRAC3+，并用 `-loop S E` 带过循环点。ATRAC3+ 没有免费编码器，
  所以这条路径必须提供 `at3tool.exe`（只需指定一次，之后记在 ini 里）；`ffmpeg` 能解 ATRAC3+ 但
  不能编码 —— 见 [docs/ENCODE.md](docs/ENCODE.md)
- 容器按原版布局规则重建，**未编辑过的文件重封后逐字节相同**（`bgmrebuild` / `check` 可验证）

### PSPSND 的循环点

PS-ADPCM 样本的循环点**不在记录表里**，而在**每一帧 16 字节的标志字节**（`frame[1]`）：

| 标志 | 含义 |
|---|---|
| `0x02` | 属于循环样本（从第 0 帧到循环终点） |
| `0x06` | **循环起点**（每个循环样本恰一个） |
| `0x03` | **循环终点**（恰一个，其后 1–3 帧 `0x00` 填充） |
| `0x00` | 循环之外 / 填充 |
| `0x07` | **单次播放终结帧**（恰一个，落在最后一帧） |

共 `2923` 条样本，其中 `10` 条带循环，其余 `2913` 条各有一个 `0x07`。**A-B 循环点编辑窗口**用音乐
时间显示循环点，支持三种输入（采样数 / 秒 / `m:ss.mmm`）或直接在波形上拖 A/B 手柄，保存时写回标志
字节；替换带循环样本的音频时会按新旧帧数等比保留循环。点「清除循环」即改回单次播放。

### 备注与标记（侧车文件）

备注（自定义名称）与标记（颜色状态）都存在数据文件旁边，随容器一起走，也能用文本编辑器手改：

- `PSPSND.BIN.notes.txt` —— `# IndexPSPAudioEditor notes v1`，其后每行
  `类型 <TAB> 序号 <TAB> 子序号 <TAB> 文本`
- `PSPSND.BIN.marks.txt` —— `# IndexPSPAudioEditor marks v1`，其后每行
  `类型 <TAB> 序号 <TAB> 子序号 <TAB> 值`（1 = 待更改，2 = 待探明，3 = 有意思）

```
indexpspaudio other-list "E:\路径\vaw"          # 可以是文件夹或单个文件
  #  name          kind      rate   ch  bits   length      size
  0  ame.vaw       VAW      22050    1    16   6.555s    289228
  1  aruki1.vaw    VAW      22050    1    16   2.794s    123406
indexpspaudio other-wav "E:\路径\vaw\ame.vaw" -o ame.wav
```
同样的文件也可以用上面的命令行参数试听与导出。

### 修改记录：所有修改渠道（v0.16.6）

* **每次修改都会在日志里留下一条「修改记录」**：日志与程序同目录（`IndexPSPAudioEditor.log`，UTF-8），每条形如
  `修改记录 | 何时=2026-12-19 23:53:08 | 何地=PSPSND · 文件 "PSPSND.BIN" · 段 5 #1 "SE_INDEX_PNOTE_SCOREUP" | 增改=设置循环：… | 删除=原循环点：…`
  ——何时、何地（页面 · 文件 · 行/轨/快照/响度条件/待应用修改）、增改了什么、删除了什么。
* **覆盖渠道**：PSPSND / PSPBGM 的替换音频与追加音频（记录里含本次响度处理选择；PSPSND 支持 WAV/MP3/FLAC/MP4 等，
  PSPBGM 支持 WAV→ATRAC3+ 与直接 AT3 镜像）、采样率/重采样（即时输入合并为一条，切回原值记录「取消自定义采样率」）、
  应用并保存、保存并导出、放弃修改 / 还原该行、快照保存/覆盖/删除/恢复、响度条件（只记改动字段）、
  A-B 循环点设置/清除（A/B 未变化不记录）、打开文件（含丢弃的暂存修改列表）、备注、标记。
* 对话框「确定」只暂存，真正应用时才记录（取消不产生记录）；只读操作（导出 WAV…、导出循环 WAV…、日志、帮助、语言切换）不记录。
* **验证**：新增 `--edittest <PSPSND.BIN>` 探针（21 项全 PASS，`build\edittest.txt`）；`--abtest` 验证改循环有记录、同帧循环无记录；
  回归 `--v17test/--loudtest/--snaptest/--playtest` 全部 `RESULT pass=1`，`tests.exe` 与 `bgm_test.exe`（真实文件 70 checks）全过。

### 导入后可反复调整增益（v0.16.7）

* **导入的音频不再被「定型」**：在 PSPSND / PSPBGM 页替换或追加音频后，原始源文件会另存到程序目录的
  `gain_src\gNNN.wav`。之后在「响度条件…」里修改条件或手动增益并点「确定」，所有受影响的已导入条目会按
  新条件重新生成——手动增益 = 源文件原始电平 + 该增益；关闭响度条件 = 回到原始电平；再次开启 = 重新按
  自动响度匹配。
* 替换与追加都支持；PSPBGM 保持总时长与循环点，PSPSND 保持采样率与循环标记且不新增/删除样本；未导入过
  的原版行不受影响。每次重算在日志写一条 `重新应用增益` 修改记录（含上一版条件）。
* 放弃修改 / 还原该行 / 打开其它文件后不再重算这些条目；v0.17.1 起恢复快照会重新登记恢复的暂存条目并保存
  每行的增益状态与加增益前的源文件，恢复行同样可以再次调节增益（见 v0.17.1 节）。
* **验证**：`--gaintest` 探针 22 项全 PASS（`build\gaintest.txt`）；`tests.exe`、`bgm_test.exe`（70 checks）与
  `--edittest / --loudtest / --snaptest / --v17test / --playtest` 回归全部通过。
  （v0.17.0 起手动增益改为按条目独立，见上节；自动响度条件只重算未设手动增益的条目。）

### 恢复快照后仍可手动调节增益（v0.17.1）

* **恢复暂存音频 / 音乐后不再丢失手动增益**：快照恢复会把恢复出来的暂存条目重新登记为增益跟踪项，
  选中恢复行后打开「响度条件…」即可勾选「手动增益（仅对选中条目）」并填写 dB，点「确定」只重算该行
  （此前恢复行不是已导入条目，手动增益控件是禁用的）。
* **快照保存增益状态与加增益前的源文件**：每个暂存条目在快照里新增 `gain: {on, man, man_db, item, src}`
  （`src` 为加增益前的源 WAV，base64 保存）。恢复后该行与刚导入时完全一致：手动增益状态保留、手动增益
  按「相对源文件绝对电平」重算（如源 −15.26 dBFS + 手动 −12 dB → −27.27 dBFS）、自动状态保留（自动行
  跟随之后自动条件变化，手动行不受影响）、循环标记与时长保持；v0.17.1 之前保存的快照（无 `gain` 字段）
  回退为「恢复后的音频作源、无手动增益」。
* **验证**：新增 `--resttest <PSPSND.BIN> <PSPBGM.BIN>` 探针 25 项全 PASS（`build\resttest.txt`）；
  `--gaintest` 32、`--edittest` 21、`tests.exe`、`bgm_test.exe`（70 checks）与
  `--loudtest / --snaptest / --v17test / --playtest` 回归全过。

### 按条目手动增益、PSPBGM 任意格式导入（v0.17.0）

* **手动增益只对单条音频生效**：在「响度条件…」勾选「手动增益（仅对选中条目）」并填写增益 (dB) 后，
  只作用于当前选中的那条已导入音频（替换 / 追加均可）；点「确定」只重新渲染这一条，其它已导入条目
  不变。每条导入的音频各自保存自己的手动增益——换一行选中再打开窗口即可单独调节；当前选中的不是
  已导入条目时控件禁用，并显示「（未选中已导入条目）」。
* **自动响度条件仍是全局的**：目标值 / 允许范围 / 最大提升 / 最大衰减 / 峰值上限 / 应用范围 对所有
  未设手动增益的已导入条目生效，修改后只重算这些条目；手动增益在自动响度关闭时也生效，并仍受
  「限制峰值不超过上限」约束。
* **PSPBGM 支持任意可解码音频**：*替换音频…* / *追加音频…* 不再只认 WAV / AT3——MP3、MP4、FLAC、
  OGG、AAC、M4A、WMA 等先解码为临时 WAV 再编码为 ATRAC3+（PSPSND 页自 v0.16.1 起已走同一条路径）。
  替换保持总时长与循环点（循环按新时长缩放），追加作为新轨道加入；两者都会跟踪来源，之后仍可重新
  调整增益。
* **修复**：加载 PSPBGM 容器时优先使用内置解码器（`ensureEmbeddedDecoder`），不再先选中外部
  `at3tool.exe` / `ffmpeg`，修复 PSPBGM 页非 WAV 音频解码失败的问题。
* **记录**：替换 / 追加写 `替换音频（MP3→WAV）：…` / `追加音频（MP4→WAV）：…`；手动增益记录为
  `手动增益 -12.00 dB（优先于自动响度）`；重算记录带新旧条件。
* **验证**：`--gaintest <PSND> <PBGM> <mp3> <mp4>` 49 项全 PASS（逐行手动增益只影响选中行、自动条件
  只重算非手动行、自动关闭保留手动增益、非 WAV 替换 / 追加及再次调增益）；`--edittest` 21、
  `tests.exe`、`bgm_test.exe`（70 checks）、`--loudtest / --snaptest / --v17test / --playtest` 全过。

### 取消同目录 PSPBGM 检测（v0.16.5）

* **导入始终走音频文件对话框**：在 PSPSND 页「替换 WAV…」/「追加 WAV…」不再检测同目录 `PSPBGM.BIN`，也不再打开曲目选择窗；
  文件对话框仍支持 WAV / MP3 / FLAC / MP4 / AT3 等格式并自动解码。PSPBGM 曲目选择窗、曲目解码辅助函数及相关字符串一并删除。

### 切换页面不再询问、PSPBGM 选曲窗直达（v0.16.4）

* **切换页面不再弹询问框**：`PSPSND` / `PSPBGM` / 外部格式之间切换时，未保存的修改默认留在内存，切回即恢复，不会询问；
  需要写盘时用「保存并导出…」。
* **同目录有 `PSPBGM.BIN` 时直接打开选曲窗**（v0.16.4；v0.16.5 已移除）：在 PSPSND 页「替换 WAV…」/「追加 WAV…」曾直接进入曲目列表。

### 关闭弹窗不再闪屏，拖动列宽数据跟随（v0.16.3）

* **关闭模态窗口不再闪一下桌面**：关闭响度条件、A/B 循环点、快照、分支选择、循环导出等窗口时，先重新启用并激活主窗口、同步重绘，再销毁弹窗，不再出现一帧“其它窗口盖住编辑器”的闪屏。
* **拖动列表表头分隔线后数据随列宽移动**：`paint_row()` 改为读取 `ListView_GetColumnWidth()` 的实时列宽，不再使用缓存的默认列宽。

### A-B 试听无缝循环（v0.16.2）

* **A-B 试听 B→A 不再有延迟**：试听播放引擎改为事件驱动（`CALLBACK_EVENT` + `WaitForSingleObject`，
  10 ms 小块 × 8 缓冲，`timeBeginPeriod(1)`），并从 A 点起播而不是从 0 起播（`AudioClip::start_frame`）；
  回绕本身仍按样本精确拼接。`--ablat` 实测 1.500 s 循环均值 1500.9 ms（抖动 1.2 ms，速率误差 0.01 %）、
  0.550 s 循环均值 550.0 ms（抖动 2.1 ms）。
* **`--ablat <文件> <段> <序号> <A> <B> [毫秒]`** 无头延迟探针，写 `ablat.txt`（`wraps`、`mean_wrap_gap`、
  `min/max`、`jitter`、`eff_rate`、`max_pos_gap_ms`、`RESULT pass=`）。

### 手动增益、跨页保留与导入改进（v0.16.1）

* **响度手动增益**：在「响度条件…」窗口勾选「手动增益（优先于自动响度）」并填写 dB 值，导入音频即按该增益处理
  （跳过目标值/允许范围，但仍受最大提升/最大衰减与峰值上限约束，状态栏、日志与「最近一次导入检查」照常报告，
  如 `手动 +3.00 dB`）；保存在 ini 的 `loud_manual` / `loud_manual_db`。
* **切换板块不再丢修改**：`PSPSND` / `PSPBGM` / 外部格式三个页面各自保留暂存修改、滚动位置、选中行与应用标记；
  切页时未保存的修改默认留在内存、不再询问（v0.16.4 起；v0.16.1 曾提供 保存/保留/取消 询问框）。打开外部格式
  文件夹不再清空 PSPSND/PSPBGM 的暂存；「放弃修改」只清理当前页（PSPSND 会重载原文件以还原循环标记与追加条目）。
* **PSPSND 导入支持任意音频**（WAV / MP3 / FLAC / MP4(M4A) / OGG / WMA / AIFF / AAC / AT3 / AT9）：非 WAV 源在加载
  窗口中先解码为临时 16-bit WAV，再按 WAV 导入（已用 MP4/AAC 48 kHz、FLAC 96 kHz 实测）。
* **同目录 PSPBGM 选曲**（v0.16.1–v0.16.4，**v0.16.5 已移除**）：此前导入会检测同目录 `PSPBGM.BIN` 并打开曲目选择窗；
  v0.16.5 起全部移除，导入始终直接打开音频文件对话框。
* **修复外部格式页无法播放**：列表中的 MP3 / FLAC / MP4 可正常解码试听（解码有加载动画，失败会写日志并弹窗；
  进度条显示真实时长）。
* **对话框记住上次目录**：打开、外部格式、导入、导出、保存都从上次用过的目录开始（ini 的 `dir_open`、`dir_other`、
  `dir_import`、`dir_export`、`dir_save`）；快照额外保存/恢复外部格式文件夹、当前页与选中行、响度与电平设置以及这些
  目录（`audio.other_dir`、`other.root`、`other.dirs`），恢复时含重新打开外部格式文件夹。
* 无头自检：`--v17test <PSPSND.BIN> [额外音频]`（跨页保留、外部格式往返、快照目录字段、非 WAV 导入链路）、
  `--playtest <文件> <bmp>`（短音频也按“位置前进且有电平”判定通过）。

### 响度自动匹配、电平表与快照（v0.16.0）

* 响度条件保存在程序目录的 ini（`loud_enabled`、`loud_use_peak`、`loud_target_db`、`loud_tolerance_db`、
  `loud_max_boost_db`、`loud_max_cut_db`、`loud_ceiling`、`loud_ceiling_db`、`loud_snd_replace`、`loud_snd_append`、
  `loud_bgm_replace`、`loud_bgm_append`）。测量与施加由 `src/loudness.{hpp,cpp}` 的 `loudness_apply()` 完成：
  在 16 位交织 PCM 上算峰值 / 有效值，增益钳制在 `[max_cut, max_boost]`，峰值不超过上限，并返回施加的增益；
  状态栏追加如 ` · 响度 +3.20 dB`（在范围内时 ` · 响度已在允许范围`），日志写入详细结果。
* 快照是普通 JSON（`src/json.hpp`，无依赖的 JSON + base64 小工具），每个快照一个文件，存在 exe 旁的 `snapshots\`；
  恢复需要原始音频文件（磁盘上的 BIN 不会被修改）；恢复后会重载底包并重新套用暂存内容。
* 无头自检：`--loudtest <文件>`（用合成音替换一条样本并报告响度结果）、`--snaptest <文件>`、`--playtest <文件> <bmp>`、
  `--loudshot <文件> <bmp>`、`--snapshot <文件> <bmp>`。

## 底包（原版 BIN）

未修改的原版容器已作为 **Release 资产** 发布，便于从干净底包出发（同一样本反复重编码会有累积损失）：

<https://github.com/ArmorXzz/IndexPSPAudioEditor/releases/latest>

请仅配合你合法拥有的游戏副本使用；包内只有音频容器，不含任何代码。

## 追加新条目

选中一行 → 在「采样率」下拉选「与原音频一致」（沿用 WAV 自身采样率）或「自定义」并填目标采样率 → 点「追加 WAV…」：

* PSPSND —— 新样本编码为 PS-ADPCM，追加到所选行所在的段末；
* PSPBGM —— 先按目标采样率重采样，再用 `at3tool` 编码成 ATRAC3+，作为新轨道追加。

追加出的新条目默认是单次播放：选中新行后点 **A/B 循环点…** 给它设循环即可。

新条目只存在于内存，按「保存并导出…」时才一次性重建索引并写盘。

## 名称表（DAT12）

游戏把每个音效/语音的可读名称存在 **DAT12**（`DAT.BIN` 第 12 槽，3013 条字符串
+ 41 条 BGM 名称表）。编辑器已内嵌这张表，所以每一行都会显示真实名称：

```
indexpspaudio PSPSND.BIN list --seg 0
  #0  off=0       rate=22050  size=528     0.04s  SE_SYS_CMN_CURSOR
  #2  off=528     rate=16000  size=12224   1.34s  SE_SYS_CMN_OK
indexpspaudio PSPSND.BIN sndnames --q BTLSPC      # 命中 49 条
indexpspaudio PSPBGM.BIN sndnames --bgm           # BGM_INDEX_TITLE ...
```

- **3013 条名称与解码后的样本不是同一顺序**。名称的解析方式和引擎一致：DAT12 给名字，
  **DAT10** 给 cue 记录（`u16 section_id` 1 基、`u16 kind`、`u16 note`），再由目标段内的
  **PPTN 程序表**（`note_lo <= note <= note_hi` → PPVA 记录号）定位样本；
  `kind == 1`（语音）时 `note` 字段本身就是记录号。同一 note 命中多条程序时，引擎会播放
  **全部**命中项（编辑器和 `sndnames` 也报告全部命中，记录号按绝对编号）；PPVA 头
  `+0x10` 是记录起始号（零售版 4 个段从 1 开始，其余为 0）。
- 在零售版文件上的解析结果：**2984 条映射成功**、0 条指向空记录、29 条无法解析
  （28 条音符超出程序区间 + 1 条 section id 非法）。覆盖 2779 个不同样本；
  22 个样本被多条 cue 共用（显示为 `A / B / C`）；144 个样本没有任何名称（列表留空，
  `list` 显示 `-`）。
- 41 条 BGM 名称表与 40 条 PSPBGM 轨道确实 **1:1** 对齐。
- `sndnames --q <文本>` 同时搜索两张表，`--limit N` 限制输出条数。
- 全部名称的中文译名、交叉对照表与格式说明见 [docs/DAT12.md](docs/DAT12.md)
  与 `docs/dat12/*.csv`。

## 其他格式

**外部格式** 是主窗口的第三个页签（与 PSPSND、PSPBGM 并列）。该页的 `打开…`
用于选择文件夹（也可以在命令行直接传目录：`indexpspaudio-gui.exe "D:\music\se"`），
递归扫描后按「名称 / 格式 / 采样率 / 声道 / 比特 / 时长」列出全部音频。

双击或点 `播放` 即可试听：纯 WAV 与 YuzuSoft 风格的 `.vaw`（64 字节 ASCII 字母头 +
完整 RIFF/WAVE）直接取载荷，其余交给内嵌 FFmpeg（26 个解复用器：OGG、MP3、FLAC、
M4A/AAC、WMA、AIFF、AU、CAF、ADX、VAG、HCA、TTA、APE、WV、DSF、裸 PS-ADPCM…）。
`导出 WAV…` 另存为普通 WAV，绝不修改源文件。

只列出音频：MP3 判定要求真实的 MPEG 帧头（版本 / 层 / 码率 / 采样率索引全部有效），
并且一个帧长之后必须还有第二个同步字；只有在魔数无法判定时才看扩展名黑名单
（`.txt`、`.log`、`.ini`、图片、可执行文件、压缩包…），因此 UTF-16 文本不会再被当成 MP3。

另外支持两种非常见封装：

- **`.vpk`**（`SDB\cdvaw\aa.vpk` 等）—— 带字母头的 Ogg Vorbis 串联：每条记录是
  108 字节头（64 字节 ASCII `IF PACKTYPE==2 …` 加一个 44 字节的**假** RIFF，其 `data`
  长度是解码后的字节数）＋一个完整 Ogg 流；每条记录对应一行（`aa.vpk#1`），播放时只切
  该流。『狂之血』三个包共 856 + 501 + 401 = **1,758 轨**。
- **`.wgq`** —— 64 字节字母头（`"OGG "`）＋ Ogg 流，时长从最后一页读取，扫描时不解码。

若所选文件夹下还有子文件夹，列表上方会出现一排**分支页签**：第一个是 `← 上级`，
其余每个子文件夹一个按钮，于是像 `SDB\vaw`（`se/`、`sys/`）这样的音效库不必反复
重开对话框即可切换。`打开…` 使用经典文件夹树对话框。

该页是只读的：没有容器可重建，因此备注、标记、应用与保存按钮都会隐藏。

![外部格式页](docs/img/gui_other_zh.png)

## 运行要求

- 无运行时依赖：PSPSND 编辑、PSPBGM 试听、WAV 导出、循环点编辑、容器重建在干净系统上即可用 ——
  ATRAC3+ 解码器已嵌进两个 exe。
- 可选：PSPBGM 的「从 WAV 替换」需要 Sony 的 `at3tool.exe`；也可用自己的 `ffmpeg.exe` 替代内置
  解码器（`--decoder <路径>`，或在试听对话框里选一次，记作 ini 的 `decoder=<路径>`）。

## 字体

界面中文与英文用 **OPPO Sans 4.0**，日文用系统日文字体（**Yu Gothic UI** → *Meiryo UI* →
*MS Gothic* 回退），使 CJK 字形符合各自语言习惯。

按 OPPO Sans 授权要求，`OPPO Sans 4.0` 以**未修改**形式随包放在 `fonts/` 并附授权文件；程序在
运行时用 `AddFontResourceExW(FR_PRIVATE)` 私有加载，绝不做修改、实例化或子集化。字体文件缺失时
回退到 `Microsoft YaHei UI`（中文）/ `Segoe UI`（英文），并记录到日志。

本软件使用了 OPPO Sans。Copyright © OPPO. All rights reserved.
详见 `fonts/OPPO Sans 4.0 License Notice.txt`。

## 构建

```bat
:: MinGW-w64（w64devkit）—— 产出 build\indexpspaudio.exe 与 build\indexpspaudio-gui.exe
build_mingw.bat

:: 或 MSVC
build_msvc.bat

:: 或 CMake
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```

## 命令行

```
indexpspaudio check  PSPSND.BIN
indexpspaudio list   PSPSND.BIN
indexpspaudio dump   PSPSND.BIN --seg 5 --idx 1 -o out.wav
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --wav in.wav -o mod.BIN     :: 长度不同则重建
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --wav in.wav --same -o mod.BIN :: 仅原地
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --wav in.wav --keep-rate -o mod.BIN  :: 保留 WAV 自有采样率
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --rate 32000 -o mod.BIN           :: 只改现有音频的采样率
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --silence -o mod.BIN
indexpspaudio rebuild PSPSND.BIN -o canon.BIN        :: 规范重排，不做修改
indexpspaudio vag    PSPSND.BIN --seg 5 --idx 1 -o sample.vag
indexpspaudio diag   PSPSND.BIN                      :: 打不开时的诊断信息

indexpspaudio info       PSPBGM.BIN                  :: 容器类型 + 轨道数
indexpspaudio bgmlist    PSPBGM.BIN [--json]         :: 逐轨采样率 / 采样数 / 循环点
indexpspaudio bgmcheck   PSPBGM.BIN
indexpspaudio bgmextract PSPBGM.BIN --idx 15 -o t15.at3
indexpspaudio bgmwav     PSPBGM.BIN --idx 15 -o t15.wav [--decoder ffmpeg.exe|at3tool.exe]
indexpspaudio bgmloop    PSPBGM.BIN --idx 15 --start 26473 --end 202871 -o mod.BIN
indexpspaudio bgmreplace PSPBGM.BIN --idx 15 --at3 new.at3 -o mod.BIN
indexpspaudio bgmreplace PSPBGM.BIN --idx 15 --wav in.wav --loop 26473 202871 -o mod.BIN
indexpspaudio bgmencode  --wav in.wav --loop 0 132299 --at3tool at3tool.exe -o out.at3
indexpspaudio bgmrebuild PSPBGM.BIN -o canon.BIN

indexpspaudio notes      PSPSND.BIN                  :: 列出该容器的备注
indexpspaudio note-set   PSPSND.BIN 5 1 "菜单点击"
indexpspaudio note-get   PSPSND.BIN 5 1
```

界面：运行 `indexpspaudio-gui.exe`。*替换* 只暂存，*应用* 只标绿，*保存并导出* 才重建索引并写盘一次，
*还原*（单行）或 *放弃修改*（全部）用于回滚。

## 实测数字

| 项目 | 数值 |
|---|---|
| 原版 `PSPSND.BIN` | 149,792,768 字节 |
| 段 / 样本 / 问题 | **2124 / 2923 / 0** |
| `seg 5 #1` | 22,045 Hz，38,064 字节 → **66,612 采样** |
| `dump` 的 WAV | 133,268 字节，多次构建逐字节相同 |
| 规范 `rebuild` | 2923/2923 样本逐字节相同，幂等 |
| 长度 2× 的替换 | 仅 1 条变化，2922 条不动，`check` 干净 |
| 真实音频导入 | 44.1 kHz 立体声 → 22.045 kHz PS-ADPCM，对源 **14.0 dB** SNR |
| 编码→解码往返 SNR | 固定预测 21.2 dB，逐帧搜索 **46.9 dB** |
| 带循环样本 | 2923 条中 10 条（其余各有一个 `0x07` 终结帧） |
| 原版 `PSPBGM.BIN` | 22,953,984 字节，**40 轨**，`bgmcheck` 干净 |
| PSPBGM 重封 | 未编辑时重建与原文件**逐字节相同** |
| PSPBGM 改循环点 | 只差 2 个循环字段，邻轨与文件大小不变 |
| 核心 + BGM 测试 | `test_core` 全绿，`bgm_test` **70 项 / 0 失败**（真实 `PSPBGM.BIN`；无文件时 33 项） |

## 格式说明

- 头 `0x14` 字节小端：`count / chunk(2048) / scale(64) / shift(15) / mask(0x7FFF)`
- 表在 `0x14`，`count * u32`，`段起始 = (entry >> 15) * 2048`
- 段：32 字节前缀，`+0x20` 是 `PPHD`（56 B），`+0x14`→`PPTN`，`+0x18`→`PPVA`
- `PPVA`：`+0x04` 长度，`+0x08` = 16（记录长度），`+0x10` 元记录 `(0, last, -1, -1)`，
  `+0x20` 起 `(last+1)` 条 16 字节记录 `(off, rate, size, -1)`
- **音频基址 = 段起始 + (content_len − max(off+size))**，`content_len` 为表项低位 × 64。
  全部 **2124** 段验证：基址始终 16 字节对齐。每条记录 `off/size` 都是 16 的倍数，因此重建时可在
  记录表与音频之间（0…63 字节）补空隙，让 `content_len` 变成 64 的倍数而保持
  `content_len − maxend == audio_off` —— 这正是 `rebuild` 能逐字节幂等、且未编辑样本不受影响的
  原因。
- 音频 = 裸 PS-ADPCM：16 字节 = 头（shift/filter）+ 标志 + 14 字节 = 28 采样
- 样本音频之后有一帧终结帧 `00 07` + 14 × `0x77`；它永不被解码（否则是满幅噪声），写盘时重新生成

### PSPBGM 格式说明

- 头 `0x14` 字节小端：`count / chunk(2048) / scale(16) / shift(18) / mask(0x3FFFF)`；
  `成员偏移 = (entry >> 18) * 2048`，`成员容量 = (entry & 0x3FFFF) * 16`
- 每个成员是完整 RIFF/WAVE：`fmt `（52 B，`0xFFFE` 扩展格式，GUID
  `{E923AABF-CB58-4471-A119-FFFA01E4CE62}` = ATRAC3plus，block align 744 = 2048 采样）→
  `fact` → `smpl` → `data`
- `fact` = `(总采样数, bias)`；`smpl` 的循环区间是**闭区间 (start, end)**，位于*解码流坐标*：
  `start = 音乐起点 + bias`，`end = 音乐终点 + bias`。故 **`音乐坐标 = smpl − fact[1]`** —— bias
  由 Sony 编码器写入、每次编码都不同（本作实测 2048…4042），所以读时减、写时加
- 11 / 14 / 16 没有 `smpl`（单次播放），其余循环。15/29/30/35–39 是同一首，12 ≡ 13，25 ≡ 34
- 布局规则（40 轨全部精确成立）：首槽 `align2048(0x14 + 4*(count+1))`，下一槽
  `align2048(off + align16(riff_size+8))`，文件长 `align2048(末槽 off + cap)` ——
  这是未编辑重建能逐字节相同的原因

### 采样率：低采样换成高采样能做到什么

采样率是逐条存的（PSPSND 的 `PPVA` 条目、PSPBGM 每轨的 RIFF `fmt`），容器本身不限制。
真正的限制来自硬件与编码器：

| 容器 | 采样率可自由存吗 | 实测 |
|---|---|---|
| PSPSND | 可以，每条样本一个 `u32` | 44,100 与 96,000 Hz 都重建成功（`problems 0`），其余样本逐字节不变 |
| PSPBGM | 可以，每轨 RIFF `fmt` | `at3tool` **永远**输出 44,100 Hz：96 kHz 输入 → 44,100 Hz / 66,150 帧（1.5 秒），等于重采样 |

结论：把 16 kHz / 22 kHz / 26 kHz 的音效换成 **44.1 kHz** 是实打实的提升（`--keep-rate` 已支持）；
**超过 44.1 kHz** 在 PSP 上没有收益（PSP 音频输出上限 44.1 kHz）。PSPBGM 是 ATRAC3+，固定 44.1 kHz。

v0.14.0 起界面改率即生效：选中一行 → 「采样率」切到「自定义」并输入目标值，样本立刻重编码并暂存，
列表马上显示新的采样率/字节数/时长，再按「应用并保存…」/「保存并导出…」写入。

## 已知限制

1. 段 2 与段 4 有些记录的 `off + size` 略微越过段尾，已被过滤
2. `frame[1] == 7` 会出现在流中间（与普通 VAG 不同），所以解码只在终结帧之前停，绝不在中途标志处停
3. ADPCM 舍入与 MFAudio 相差 ≤ 1 LSB（MFAudio 用浮点 + 0.5）
4. `check` 把样本按*记录*计数，所以界面的行数等于记录数
5. 重编码有损：同一样本每过一遍都会略微劣化，请保留原版 BIN（见 *底包*）并从它重新改，
   不要在改过的文件上继续改
6. 内置 ATRAC3+ 解码器是 FFmpeg 7.1（LGPL-2.1-or-later），以独立进程运行。
   `at3tool.exe` **不**随包分发（Sony 工具不可再分发）
7. `fact[1]`（循环偏置）由 Sony 编码器内部产生；编辑器只读取它并做 `音乐 = smpl − bias`。
   替换进来的 AT3 会自带它的 bias

早期 Python 原型在 `python-legacy` 分支（编辑器不使用）。

## 第三方组件

| 组件 | 版本 | 许可 | 用途 |
| --- | --- | --- | --- |
| OPPO Sans 4.0 | 4.0 | OPPO Sans 授权（未修改随包，见 `fonts/`） | 中英文界面字体 |
| Yu Gothic UI / Meiryo UI / MS Gothic | 系统 | Microsoft | 日文界面字体（系统字体，不随包） |
| FFmpeg，作为 `at3dec.exe` | 7.1 | LGPL-2.1-or-later | ATRAC3+ 解码器，作为资源嵌入 |

FFmpeg 为最小构建（`--disable-everything` 只留 `atrac3p` 解码器、`wav` 解封装、`file` 协议与
`swresample`），并以**独立进程**运行，因此编辑器保持 MIT 许可而 FFmpeg 仍可替换 —— LGPL 第 6 条
通过「说明源码位置 + 提供精确构建脚本（`tools/build_at3dec.sh`）」满足。许可全文随包
`licenses/FFMPEG_LGPLv2.1.txt`；FFmpeg 源码见 <https://ffmpeg.org/download.html>。FFmpeg 本身未修改。

## 致谢

格式先后与 `MFAudio.exe`（UPX 解壳；解码函数 `0x402110`）、`PSound.exe`、以及
`at3tool.exe`（SCEI ATRAC3plus Codec Tool 2.0.0.0）交叉验证，尤其是 ATRAC3plus 的循环/偏置行为。
