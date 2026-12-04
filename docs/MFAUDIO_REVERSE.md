# MFAudio.exe 逆向笔记

样本：`E:\PPSSPP\魔法禁书目录系列\魔禁PSP解包\PSPSND\MFAudio.exe`（58,368 B）

## 1. 外壳

* **UPX 打包**（节 `UPX0` vsize 237,568 / raw 0；`UPX1` raw 53,248），`upx -d` 解包后
  **118,784 B**，落盘在 `PSM0_EDITOR/out/MFAudio_unpacked.exe`
* 原生 Win32（PE32, machine 0x014C, ImageBase 0x400000, entry 0x40B7A3），**不是 .NET**
* 节：`.text` RVA 0x1000 / 71,294 B、`.rdata` 0x13000、`.data` 0x17000（vsize 171,680，
  大部分是 BSS）、`.rsrc` 0x41000

## 2. 能做什么

* 导入 **WINMM**（`waveOutOpen` 等）⇒ 自带播放
* 会写 **RIFF/WAVE**：代码里可见 `RIFF` `WAVE` `fmt ` `data` `LIST` `INFO` `INAM` `MICRD`
* 出现 `VAG` 字符串（VA 0x40233A）⇒ 面向 **PS1/PS2 VAG（PS-ADPCM）**

## 3. 核心解码函数 `0x402110`

参数：`(mode, index, ptr, size)`；`mode` 选 3 套通道状态（每通道 **0x70 = 112 字节**，
基址 `[0x417db0]`，`state = base + index*112 (+2)`）。

```
帧循环（16 字节一帧）：
  b0 = frame[0]
  shift  = b0 & 0x0F
  filter = b0 >> 4            → 之后 ×16 作为系数表下标
  if (frame[1] == 7) return   ← 遇到 flag 7 立即结束
  14 字节数据 → 28 个样本：
    for i in 0..13:
        byte = frame[2+i]
        低 4 位先出：v = (int16)((byte << 12) >> shift)
        高 4 位后出：v = (int16)(((byte & 0xF0) << 8) >> shift)
        y = v + c1*prev1 + c2*prev2 + 0.5        ← 浮点预测
        prev2 = prev1; prev1 = y
```

* 系数表 `0x417048`，**每个 filter 16 字节 = 两个 double**（已预除 64）：

| filter | c1 | c2 | ×64 |
|---|---|---|---|
| 0 | 0.0 | 0.0 | 0 / 0 |
| 1 | 0.9375 | 0.0 | 60 / 0 |
| 2 | 1.796875 | −0.8125 | 115 / −52 |
| 3 | 1.53125 | −0.859375 | 98 / −55 |
| 4 | 1.90625 | −0.9375 | 122 / −60 |
| 5 | 0.0 | 0.0 | 0 / 0 |

* 舍入常数 `0x413298 = 0.5`；上一帧两个样本存全局 `0x417de0 / 0x417de8`
  （`0x417de0` 是 prev1 的副本区，`0x417de8` 是 prev2）

**结论：MFAudio 用的就是标准 PS-ADPCM 系数与帧布局，预测用 double，最后 +0.5 取整。**

## 4. 重采样函数 `0x403810`

* 固定 **28 抽头**FIR（循环 `esi = 0x1C`），输入/输出步长由 `mode` 决定
  （`[esp+0x18] = 2*步长`，输出步长 `0x28`）
* 三套系数集：`0x417e00` / `0x417e10` / `0x417e30…`，配套双精度速率表
  `0x417e30…0x417e58`
* 带饱和钳位（`0x40ddffc0` / `0xc0de0000` 两个魔数常量写入样本）
* 栈帧 `and esp,-8` + `sub esp,0x5ac`，SSE 未用，纯 x87

即：**先解码到 double，再 28 抽头 FIR 重采样到输出采样率**（转 44100 用）。

## 5. 对我们的用处 / 冲突点

1. 系数与我的 `pspsnd2.py` 完全一致（60/0、115/−52、98/−55、122/−60，`>>6` 预测），
   差别只在**舍入**：MFAudio 是 `+0.5` 取整，我的是算术右移（向下取整）。
   要逐比特一致，把 `s += (h1*c1 + h2*c2) >> 6` 改成 `(h1*c1 + h2*c2 + 32) >> 6`
2. **flag == 7 在 MFAudio 里是终止符**；但 PSPSND 的样本里 `frame[1]==7` 会出现在流中间
   ⇒ 说明 PSPSND 的 `frame[1]` 不是 VAG 的 flag 语义（或某些段的音频基址仍不对），
   两者不能直接套用
3. MFAudio 是 **VAG 专用**（`VAGp` 头 + 16 字节帧），不认 PSPSND 容器 ⇒ 不能拿它当
   PSPSND 的基准解码器，但可以拿它的数学当基准

## 6. 未做/未定

* 导入表名字解析脚本有 bug（只列出 DLL，未取到函数名），未逐一列全 API
* 是否有命令行模式未确认（有 `waveOutOpen`，更像 GUI 播放器）
* 重采样三套系数的具体数值未 dump（只确认了地址与用途）
