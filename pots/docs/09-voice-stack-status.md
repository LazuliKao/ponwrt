# 09 · 语音栈现状：用户态做完了，内核态一行没有

这是本轮最重要的发现，直接改变 POTS 这条线的判断：**"语音网关没有"是错的，正确说法是"配置层和网络承载层已经做完，FXS 驱动层完全空缺"。**

## 1. 证据一：新固件带了一整套语音用户态

固件 `26.12.12_16.38.05_lk_h3c_hm2004_du`（rootfs 构建于 `Dec 9 21:45`，比上一版 `Dec 9 13:45` 晚 8 小时）里有：

```
/etc/init.d/voice            S18voice，procd 托管，start_service 调 /usr/libexec/voice-apply boot
/usr/libexec/voice-apply     19122 B，shell，只负责网络承载
/etc/config/onu-voice        3867 B，完整语音配置
/www/luci-static/resources/view/onu/voice.js   LuCI 语音页
```

旧固件里 `uci get voice` 返回 4（不存在），`service list` 里 `voice` 对象为空未运行——所以这一套是这次更新带进来的，不是一直都有。

## 2. 证据二：配置文件注释就是接口契约

`/etc/config/onu-voice` 开头这段注释，等于维护者已经把接口定死了：

> The board has one FXS port: `/dev/en75xx-fxs0` on PCM channel `PCM0`, reported to the softswitch as the termination `EN75XX/0`. There is no second port to choose, so the port has no section of its own.

翻译成人话，这是三个硬约束：

| 项 | 值 | 含义 |
|---|---|---|
| 设备节点 | `/dev/en75xx-fxs0` | 驱动必须提供这个字符设备 |
| 音频通道 | `PCM0` | 走 SoC 的 PCM/AFE，不是 USB 声卡 |
| 软交换标识 | `EN75XX/0` | H.248 终结点名，SIP 模式下是分机号来源 |

`en75xx` 是 Airoha/EcoNet 同源的内部代号（AN7581 / EN7581 一族）。也就是说维护者预期这块板用 **SoC 内置的 FXS 接口**，而不是外挂 SPI/I2C 的独立 SLIC 控制器。

## 3. 证据三：`voice-apply` 明确划了边界

`/usr/libexec/voice-apply` 头部注释：

> The IP connectivity and L2 hand-over are all this script provides. SIP registration and call control are the voice service's job; the FXS port is bound to SIP accounts through `voice.line` and `voice.codec`, which this script never touches.

它只干三件事，对应三种交付模式：

- `route`：ONU 自己终结语音 VLAN，建 `ct-voice`（`pon0.<vlan>`）→ 逻辑接口 `voice`（DHCP/static）→ 独立防火墙区域，input/forward 全 drop。**ONU 侧 SIP/H.248 就注册在这个口上。**
- `bridge`：机顶盒式，把一个 LAN 口从 br-lan 摘出来，`br-voice` 无标签桥到 `pon0.<vlan>`。
- `trunk`：单线复用，`voice-up`(pon0) 与 `voice-dn`(trunk 口) 用 `br-voice-mux` 对接，VLAN 带标签送出，trunk 口仍留在 br-lan。

配置里默认 `protocol='h248'`，但 `sip` 段是完整的（5060/udp、register_period 3600、四路 codec：g722 优先、g711a、g711u、g729），`network.enabled='0'` 是总开关。

## 4. 证据四：内核侧是真的什么都没有

在跑起来的系统上逐项查过：

| 检查项 | 结果 |
|---|---|
| `/dev/en75xx-fxs0` | 不存在（`/dev/en75xx*`、`/dev/pcm*` 全部不存在） |
| `/sys/class/fxs`、`/sys/class/slic`、`/sys/class/pcm` | 不存在 |
| `/proc/asound/cards` | 不存在（整个 ALSA 声卡子系统没起来） |
| `/lib/modules/6.18.60/` 共 176 个 ko | 无 `fxs` / `slic` / `pcm` / `zsi`，只有 `airoha-en7572.ko`（交换机） |
| 设备树 `/proc/device-tree/sound/` | `compatible = "airoha,an7581-wm8960-sound"`，**`status = "disabled"`** |
| 全设备树搜 `slic\|pef\|infineon\|zsi\|voice\|pcm` | **0 命中** |
| `logread \| grep voice` | 只有一句 `Voice network disabled` |
| `/etc/init.d/voice` 状态 | enabled，`voice-apply boot` 返回 0（因为总开关关着，什么都不做） |

另外：SoC 有 `afe@1fbe2200` 节点（Audio Front End，PCM 控制器）在设备树里，但**没有任何从设备挂上去**。i2c0 上挂的是 `0x50 = en7572`（交换机）和 `0x51 = dummy`，不是 SLIC。

## 5. 结论：缺的是哪一层

```
LuCI 语音页 (voice.js)          ✅ 有
/etc/config/onu-voice           ✅ 有，含 SIP/H.248/codec 全参数
voice-apply 网络承载            ✅ 有，三种模式
─────────────────────────────────────────
DTS 里的 SLIC / FXS 节点         ❌ 没有
FXS 控制器驱动 (PCM + 时隙)      ❌ 没有
/dev/en75xx-fxs0                ❌ 没有
SIP/H.248 协议栈本体             ❓ 未验证（voice 服务对象为空，无进程）
```

`/etc/config/onu-voice` 里 `voice.line`、`voice.codec` 这两类 section 在这个板子的配置里**一个都没有**（注释解释了原因：只有一个口，参数内联在 profile 里）。而 `voice-apply` 说 FXS 口"通过 voice.line 和 voice.codec 绑定到 SIP 账户"——说明**协议栈那一层也是后加的**，配置文件目前是预埋的空壳。

## 6. 公开仓库里查不到

| 查询 | 结果 |
|---|---|
| `search/code filename:voice-apply repo:LazuliKao/ponwrt` | 0 |
| `search/code filename:onu-voice repo:LazuliKao/ponwrt` | 0 |
| `search/commits repo:LazuliKao/ponwrt voice` | 0 |
| 分支列表（7 条） | 无 voice 相关分支 |
| 默认分支 `feat/merge-wed-with-fttr-ppe` 头部提交 | `8d9a4bb2 chore: sync changes`，2026-12-09 13:45 |

也就是说：**固件里有，源码里没有。** 这套语音用户态是维护者用未公开的工作树构建的。这不是"被挂起"，是"正在做、但只放二进制不放代码"。

## 7. 对我们的意义

原来的判断是"语音功能没做，得自己从零写驱动+协议栈"。现在的判断应该改成：

- **协议栈和配置层不用我们写**，维护者已经写好了，而且写得挺完整（`voice-apply` 三种交付模式、codec 优先级、DTMF、CLIP、传真协商都覆盖了）；
- **要补的只有最底下一层**：DTS 节点 + FXS 控制器驱动 + `/dev/en75xx-fxs0` + PCM 时隙对接 `afe@1fbe2200`；
- 接口契约是现成的（`/dev/en75xx-fxs0`、`PCM0`、`EN75XX/0`），照它写就能对上，不用猜。

这和本仓库 docs/02 里逆向出来的原厂 `an7581-pcm.ko` 初始化序列（含 16 项时隙表）正好是同一件事的两端。缺的是中间那块把 PEF31001 接上 CSI 的胶水层。

## 8. 建议的提交切入点

不要一上来提"完整语音支持"。最小可评审单元是：

1. DTS：`afe@1fbe2200` 下补一个 `pcm` 从设备节点 + 时隙表，`status = "okay"`；
2. 一个只做 probe / 时钟 / 时隙配置、不碰 `0x1c4` 的驱动骨架，能创出 `/dev/en75xx-fxs0`；
3. 把 docs/03 的致命地址清单写进驱动注释，避免别人踩。

先让 `voice-apply boot` 之后 `logread` 里不再只有 `Voice network disabled`，再谈通话。