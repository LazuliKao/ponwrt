# HM2004-DU POTS（板载 FXS）逆向与移植笔记

对象：H3C HM2004-DU（Airoha AN7581，XG-PON FTTR 主网关）
目标：让板载 RJ11（PEF31001 SLIC）在 OpenWrt/PonWrt 上工作，接普通模拟话机并注册到 SIP 服务器。

本仓库记录**已验证**的事实、**可复现**的失败现场，以及**尚未验证**的假设。所有结论都标注证据强度，请按强度使用。

---

## 一、当前结论速览

| # | 结论 | 证据强度 | 状态 |
|---|---|---|---|
| 1 | 板载语音芯片是 Intel/MaxLinear **PEF31001**，走 CSI（SPI 类）总线，不是 Zarlink/Microsemi Le964x | 强 | 已定 |
| 2 | `0x1fbd0000` 是 **AFE 音频前端**，不是 SLIC 控制器，也不是 CSI 传输层 | 强 | 已定 |
| 3 | 原厂 `an7581-pcm.ko` 的完整初始化序列已从反汇编还原（含 16 项时隙表） | 强 | 已定 |
| 4 | 该序列在 PonWrt 6.18.60 上**跑不通**：其中对 chip_scu `0x1c4` 的访问会让整机锁死 | 强 | 已实测 2 次 |
| 5 | PonWrt 内核里**没有** AFE 驱动（`/proc/kallsyms` 匹配 0 条），ASoC RFC 未合入 | 强 | 已实测 |
| 6 | 上游 PonWrt/openwrt-fttr 完全没有 POTS 支持（DTS 无节点、固件无包、issue 无记录） | 强 | 已核查 |
| 7 | 读 chip_scu/FE 寄存器即挂死，是因为对应模块**时钟/电源域未就绪**（假设） | 中 | 待验证 |
| 8 | 复位寄存器 `0x834` 的位极性（1=复位/1=释放） | 弱 | **未验证，勿盲写** |
| 9 | 2026-12-12 固件已带**完整语音用户态**（`voice` init 脚本、`voice-apply`、`onu-voice` UCI、LuCI 语音页） | 强 | 已实测 |
| 10 | 但内核侧**完全空缺**：无 `/dev/en75xx-fxs0`、无 `slic/fxs/pcm` 模块、DTS 全树无语音节点、`sound` 节点 `status=disabled` | 强 | 已实测 |
| 11 | 接口契约已由维护者写死在 `onu-voice` 注释里：`/dev/en75xx-fxs0` / `PCM0` / `EN75XX/0` | 强 | 已实测 |
| 12 | 这块板**不能在线 sysupgrade**，只能从 U-Boot HTTP 恢复口刷；且刷机必删 `rootfs_data`（配置全丢） | 强 | 已实测 |

## 二、不要做的事

- 不要读 `0x1fa201c4`、`0x1fa20834`、`0x1fb00094`、`0x1fbd0000`、`0x1fbd1010`——这五个地址在当前固件上会让 SoC 软锁死（load 飙到 10+，只能掉电重启）。
- 不要盲写 `0x834`（复位控制）。位语义未知，且同 bank 里有别的模块。
- 不要把本仓库的 DTS 片段直接合进主线固件。语音节点目前加了也不工作，只会让别人的板子在 `insmod` 时锁死。

## 三、目录

```
docs/01-slic-hardware.md     硬件判定：丝印、封装、供电、走线
docs/02-afe-and-vendor-init.md  AFE 寄存器映射 + 原厂初始化序列（重点）
docs/03-fatal-access-map.md  访问即挂死的地址清单与复现步骤
docs/04-upstream-status.md   上游生态现状（PonWrt / ASoC / 固件包）
docs/05-serial-and-jtag.md   串口与 JTAG 排针定义（拆机后可直接用）
docs/06-submit-guide.md      怎么提给上游：fork + PR 的完整路径与话术
docs/07-uboot-http-recovery.md  U-Boot HTTP 恢复口完整协议（唯一可用的刷机通道）
docs/08-upgrade-and-config.md   升级路径实测：为什么"保留配置升级"不成立
docs/09-voice-stack-status.md   语音栈现状：用户态做完了，内核态一行没有（核心）
docs/10-root-without-console.md 无串口无密码拿 root 的完整路径
tools/slicdiag/              最小寄存器诊断模块（可 insmod，按窗口隔离）
tools/patch_modsize.py       自编模块 struct module 尺寸不匹配的通用修法
tools/serial_capture.ps1     Windows 串口抓启动日志脚本
```

## 四、复现环境

- 设备：HM2004-DU，PonWrt SNAPSHOT，内核 `6.18.60 SMP mod_unload aarch64`
- 主机：Linux/WSL，交叉编译器 `aarch64-linux-gnu-gcc 12.3.0`
- 编译：`KBUILD_MODPOST_WARN=1 make` + `patch_modsize.py`（必须，见 tools/）
- 上机：`insmod /tmp/slicdiag.ko win_index=<N>`，N 见 docs/03

## 五、悬而未决

1. chip_scu `0x1c4` 为何在原厂可用、在 Linux 不可用（时钟域？ATF？访问别名？）
2. `0x1d0` bit18/19 的语义（原厂置位，mainline 无定义）
3. `0x214 / 0x218` 掩码 `0x3f3300 → 0x3f1200` 的语义（按 HIR 版本选路）
4. 复位位极性
5. PEF31001 的 CSI 帧序列（寄存器初始化脚本来自 `slic3_intel.ko` 反汇编，尚未在硬件上跑通）
6. `afe@1fbe2200` 已出现在 DTS 里，但没有任何从设备挂上去——PCM 时隙表要怎么配才对上 `/dev/en75xx-fxs0`，未验证
7. `onu-voice` 里 `voice.line` / `voice.codec` 两类 section 在配置里一个都没有，SIP/H.248 协议栈本体是否存在、叫什么名字，未验证

欢迎接手。可复现的现场比结论更有价值——请优先复现 docs/03 的表格，再讨论方案。

如果只想帮一件事：`docs/09` 第 8 节那个"最小可评审单元"是目前性价比最高的切口——维护者把上面三层都写好了，只差底下这一层胶水。