# 01 · SLIC 硬件判定

## 结论

板载 FXS 驱动芯片为 **Intel / MaxLinear PEF31001**（SmartSLIC 系列），通过 **CSI**（一种 SPI 变体）与 AN7581 通信。不是 Zarlink/Microsemi Le9641/Le9642。

## 证据（强）

1. **丝印**：QFN-48、7×7mm，丝印 `SLLUQ`（Intel sSpec 编号）+ `2403.Y`（批次）。`SLLUQ` 对应 PEF31001。
2. **外围**：100µH 电感（VR45）+ VR64/VR65 构成 VBAT 升压馈电，符合 SLIC 的负压供电拓扑。
3. **软件侧交叉验证**：
   - 原厂 `/userfs/profile.cfg`：`TCSUPPORT_VOIP_SLIC_PEF31001=y`
   - 原厂 `/userfs/bin/voip_loader` 模块表点名 `/lib/modules/slic3_intel.ko`
   - 原厂 `voip_load.sh` 走 `type=CSI slic="pef31001"` 分支；`type=ZSI slic="le9642"` 是 else 兜底，不代表本机
4. **反汇编**：`slic3_intel.ko` 内含 `lantiq_slic_verify_device`（cmd `0xBE`、reg `0x18`、len `0x0A`、判据 `cmp w0,#0x10`、重试 100 次），与 PEF31001 的数据手册寄存器一致。

## 一个容易走错的分支

PonWrt 社区 DTS 里曾出现过 `compatible = "microsemi,le9641"` 的 `slic0` 节点，以及 `/* POTS: Microsemi Le9642 over ZSI + AN7581 PCM */` 的注释。这是照抄原厂 else 兜底分支得出的猜测，与本机硬件不符。当前上游已把这些节点删除。

## 供电与复位

- 复位由 GPIO 控制，原厂在 `SPI_Reset @0x1f50` 里直接写 GPIO 寄存器 + `msleep`，不是通过 SCU 复位位。
- `CSI_reset_gpio` 只是 procfs 可写全局变量（调试口），不是复位时序本身。