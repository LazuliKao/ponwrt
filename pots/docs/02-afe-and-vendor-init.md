# 02 · AFE 寄存器映射与原厂初始化序列

## 一、`0x1fbd0000` 是什么（强证据）

内核邮件列表里有一份 **Airoha AN7581 ASoC AFE 驱动 RFC**（`sound/soc/airoha/an7581/an7581-afe-pcm.c`，2025-08-01 投递，未合入主线），其寄存器定义与原厂 `an7581-pcm.ko` 的写序**逐条对应**：

| 符号 | 偏移 | 说明 |
|---|---|---|
| `AFE_DAC_CON0` | `0x000` | DAC 主控制 |
| `AFE_DL1_BASE` | `0x0a8` | 下行通道 1 起始地址 |
| `AFE_DL1_END` | `0x0ac` | 下行通道 1 结束地址 |
| `AFE_DL1_CUR` | `0x0b0` | 当前指针 |
| `AFE_UL1_BASE/END/CUR` | `0x0c4/0x0c8/0x0cc` | 上行通道 1 |
| `AFE_IRQ0_CON0` | `0x0e4` | 中断 0 控制 |
| `AFE_IRQ_STS` | `0x0f8` | 中断状态（bit0 录音、bit1 播放） |
| `AFE_IRQ1_CON0` | `0x100` | 中断 1 控制 |

原厂 `an7581-pcm.ko` 里那句"写 `base+0xac = 1`，再写 `base[0] = 0xf1051306 → 0xf5071306`"，正是 `DL1_END` + `DAC_CON0`。

**结论**：这块是音频前端，SLIC 不在里面。真正接 PEF31001 的是它后面的 PCM/CSI 串行口（DTS 里的 `pcm1_pins`，地址窗口 `0x1fbd1000`）。

> 注意：该 RFC 没有 clk/reset 处理、没有 DT binding，不能直接用来点亮硬件，只适合当寄存器字典。

## 二、原厂初始化序列（完整还原，强证据）

来源：`an7581-pcm.ko` 的 `.text` 反汇编 + `.rodata` 表解析。

前置条件：`n = regmap_lookup("airoha,scu")` —— **即 chip_scu（`0x1fa20000`，DTS 声明长度 `0x388`）**。

```
1) 读接口版本 HIR/mode：
     mode == 0x0a 或 0x0c  -> 目标寄存器 0x214
     mode in 0x0e..0x10    -> 目标寄存器 0x218
     其它                  -> -EINVAL
2) regmap_update_bits(0x214|0x218, mask=0x3f3300, val=0x3f1200)
3) regmap_update_bits(0x1d0,        mask=0x000c0000, val=0x000c0000)   // 置 bit18/19
4) regmap_update_bits(0x1c4,        mask=0x00010000, val=0x00010000)   // 置 bit16
   （另一条分支走：0x218 置 bit20 → 0x1d0 置 bit0/18/19 → 0x1c4 置 bit16）
5) 16 项时隙映射表，逐项写两个副本：
     for i in 0..15:  base[off1[i]] = val[i];  base[off2[i]] = val[i]
6) base[0x04] = 0x10301020;  base[0x14] = 0x10301020
7) base[0xac] = 1                       // AFE_DL1_END
8) base[0x00] = 0xf1051306; usleep(1000..2000)
9) base[0x00] = 0xf5071306; usleep(1000..2000)
10) 读 base[0x00] 校验，dev_info 打印
```

### 16 项时隙表（从 `.rodata` 解出，原样）

| i | val | off1 | off2 |
|---|---|---|---|
| 0 | `0x10101000` | `0x004` | `0x014` |
| 1 | `0x10301020` | `0x008` | `0x018` |
| 2 | `0x10501040` | `0x00c` | `0x01c` |
| 3 | `0x10701060` | `0x010` | `0x020` |
| 4 | `0x10901080` | `0x048` | `0x078` |
| 5 | `0x10b010a0` | `0x04c` | `0x07c` |
| 6 | `0x10d010c0` | `0x050` | `0x080` |
| 7 | `0x10f010e0` | `0x054` | `0x084` |
| 8 | `0x11101100` | `0x058` | `0x088` |
| 9 | `0x11301120` | `0x05c` | `0x08c` |
| 10 | `0x11501140` | `0x060` | `0x090` |
| 11 | `0x11701160` | `0x064` | `0x094` |
| 12 | `0x11901180` | `0x068` | `0x098` |
| 13 | `0x11b011a0` | `0x06c` | `0x09c` |
| 14 | `0x11d011c0` | `0x070` | `0x0a0` |
| 15 | `0x11f011e0` | `0x074` | `0x0a4` |

规律：高 16 位每次 +2（`0x0101,0x0103,...`），低 16 位每次 +0x20（`0x1000,0x1020,...`）。判断为时隙→通道指针映射（中等强度，未在硬件上验证）。

## 三、这份序列为什么在 PonWrt 上跑不通

第 2~4 步动的是 chip_scu，而 **chip_scu 的 `0x1c4` 在 PonWrt 上读一下就整机锁死**（实测 2 次，见 docs/03）。

也就是说：`an7581-pcm.ko` 一 `insmod` 就挂死，**不是死在 AFE 寄存器上，而是死在它自己的前导里**。这一点推翻了此前"AFE 块不可访问"的判断。

### 寄存器语义对照（强）

mainline `drivers/clk/clk-en7523.c` 对 EN7581 的定义：

- `REG_SPI_CLK_DIV_SEL = 0x1c4`：bit[8..12] = `spi` 时钟分频；bit[24..28] = `slic` 时钟分频
- `REG_SPI_CLK_FREQ_SEL = 0x1c8`：bit0 = `slic` 基准频率选择
- 该驱动通过 `syscon_regmap_lookup_by_compatible("airoha,en7581-chip-scu")` 取 chip_scu

原厂置的 `0x1c4` bit16 不在上述任何字段内，**语义未知**（可能是"PCM/SPI 主时钟使能"，未验证）。