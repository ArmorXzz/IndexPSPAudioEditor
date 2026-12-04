# PSound.exe 逆向笔记

样本：`C:\Users\asus\Desktop\魔禁相关\Fmodel汉化版\plugins\PSound.exe`（107,008 B）

## 1. 程序形态

* 原生 **PE32 / MSVC C++**（不是 .NET）：节表只有 `.rdata`(vsize 5,034) / `.data`(96,212) / `.rsrc`(7,636)，
  运行时串里有完整的 MSVC 运行库错误文本（`runtime error`、`TLOSS error`、`Microsoft Visual C++ Runtime Library`）
* ImageBase 0x400000，entry RVA 0x14400
* 自带播放列表格式：`PSound Playlist files (.ppl)`、`PSound Playlist file (.ppl)`
* 字符串格式模板 `%s | %05u`（列表项显示）

## 2. 支持的输入/输出

| 证据 | 含义 |
|---|---|
| `*.vag` | 读 VAG |
| `=VAG1` `VAG2` `VAG2;` | PS1 VAG（VAG1）与 PS2 VAG（VAG2） |
| `=VAGp` `VAGpu` `VAGpj` | VAGp（PS2，p/u/j 为区域变体） |
| `*.wav` / `WAVE files (.wav)` / `=RIFF` / `WAVE` | 写/读 WAV |
| `smpl` | 写 WAV 的 `smpl` 循环块（保留 loop start/end） |

**没有** 任何 `PSPSND` / `PPHD` / `PPVA` / `PPTN` / `ATRAC3` 相关的字符串
⇒ **它不认 PSPSND 容器**，只认 VAG 家族 + WAV。

## 3. 与 PSPSND 修改器的关系

* PSPSND 的音频编码与 VAG 同源（PS-ADPCM，16 B 帧 = 28 样本，同 5 组系数），
  但容器完全不同（容器表 + 段 + PPHD/PPVA 目录），PSound 无法直接打开
* 可行用法：**把 PSPSND 的裸帧套一个 0x30 字节 VAGp 头**，让 PSound 解码成 WAV，
  再与我们的解码结果逐样本比对 —— 这是一条独立第三方校验路径
  （本机 ffmpeg 没有 `adpcm_psx`，MFAudio 只认 VAG，PSound 正好补这个缺口）

VAGp 头（已按此生成测试文件）：

```
0x00 "VAGp"      0x04 u32 0x20（版本）   0x08 u32 0
0x0C u32 数据字节数                       0x10 u32 采样率
0x14 char[16] 名称
0x30 起：16 字节帧流
```

* `out/seg5_1_as-is.vag`：帧内 flag 字节原样
* `out/seg5_1_flagfix.vag`：flag 归一化（末帧 7，其余 0），排除 flag 语义干扰
* 对照文件：`out/seg5_1.wav`（我方解码结果，66,612 样本 / 22,045 Hz）

## 4. 未完成 / 未定

* 导入表落在一个没有节覆盖的 RVA 区间（0x16D8），常规方式取不到函数名
* 是否支持命令行批处理未确认（PE 里有 `.ppl` 播放列表与 GUI 字符串，但没找到 Usage 文本）
* 没有在二进制里找到明文 ADPCM 系数表（可能被内联成立即数或运行时生成），
  因此未能直接对比它的滤波器实现
