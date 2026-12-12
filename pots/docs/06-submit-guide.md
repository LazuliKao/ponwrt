# 06 · 如何把这批成果提给上游

## 建议顺序：先 issue，后 PR

原因：我们的代码目前只能**复现失败**，不能**解决问题**。PR 一个不工作的 DTS 节点，等于把别人机器也送进锁死状态。

## 一、给 `openwrt-fttr` 提 issue（可直接粘贴）

标题：

```
hm2004-du: POTS/FXS (PEF31001) 现状与一个会锁死整机的访问点
```

正文骨架：

```markdown
### 背景
HM2004-DU 板载 RJ11 走 Intel/MaxLinear PEF31001（QFN-48，丝印 SLLUQ），
原厂 profile.cfg 为 TCSUPPORT_VOIP_SLIC_PEF31001=y，voip_loader 加载 slic3_intel.ko，
传输层为 CSI（不是 ZSI/Le964x）。

### 当前上游状态
- an7581-h3c-hm2004-du.dtsi / .dts 中已无 pcm/zsi/slic 节点；
- 2026-12-12 固件 manifest(340) 与 kmods(130) 中无任何语音相关包；
- 历史 DTS 里的 compatible = "microsemi,le9641" 与本机硬件不符。

### 一个实测现象（可能对你有用）
在 PonWrt 6.18.60 上读 chip_scu 的 0x1c4（mainline clk-en7523 中为
REG_SPI_CLK_DIV_SEL，DTS 声明 chip_scu 长度 0x388 覆盖该地址）会导致
SoC 软锁死：loadavg 升到 10+，只能断电。pc 端表现为 SSH 卡住。
同样的锁死也发生在 insmod 自带 an7581-pcm.ko 时——它的 probe 前导正是
写 chip_scu 0x214/0x1d0/0x1c4。

复现步骤与地址清单见：<repo>/docs/03-fatal-access-map.md

### 想请教
1. 原厂固件里这块寄存器是在什么前置条件下访问的？（时钟域/ATF/别名）
2. 是否有已知的 0xb0xxxxxx uncached 别名在 ARM 侧可用？

完整记录：<repo 链接>
```

## 二、适合独立成库的东西

| 内容 | 理由 |
|---|---|
| `tools/patch_modsize.py` | 任何给 OpenWrt 自编模块遇到 `struct module section size must match` 的人都用得上，跟本机无关 |
| `tools/slicdiag/` | 最小、可读、按窗口隔离的寄存器探针，适合当"锁死现场复现器" |
| `docs/05-serial-and-jtag.md` | 拆机后第一个需要的信息，社区目前完全没有 |

## 三、暂时不要提交

- 复位寄存器 `0x834` 的位极性（未验证）
- chip_scu `0x1d0`/`0x214`/`0x218` 的语义推断（未验证）
- 任何形式的 DTS 语音节点

## 四、真正跑通之后才值得 PR 的东西

1. `an7581-fxs` / `slic-pef31001` 驱动或 userspace 桥接守护进程
2. DTS 节点 + kmod 包定义（`kmod-airoha-pots`）
3. 一份 `voip` 相关的 UCI 配置约定

## 五、发布方式（已实施）

不能直接往别人仓库的 Branches 推——这是权限问题，不是姿势问题。正确路径是 fork + PR：

```sh
git clone https://github.com/LazuliKao/ponwrt.git
cd ponwrt
git checkout feat/merge-wed-with-fttr-ppe
git checkout -b pots/an7581-bringup
# 拷入本仓库内容
git push -u origin pots/an7581-bringup
```

PR：`https://github.com/LazuliKao/ponwrt/pull/3`
- 标题：`experimental: AN7581 POTS bring-up notes for H3C HM2004-DU (docs only, no functional change)`
- 状态：draft，base = `feat/merge-wed-with-fttr-ppe`，mergeable clean
- 描述里明确写"仅文档与工具，不含可工作的语音驱动"

对应的现状 issue：`https://github.com/LazuliKao/openwrt-fttr/issues/15`

## 六、注意：`openwrt-fttr` 不是设备树的地方

`openwrt-fttr` 是 FTTR 管理 agent（Rust）+ `h3c-fmcs` 内核模块；**设备树和固件在 `ponwrt`**。往 `openwrt-fttr` 提 POTS 相关代码会被拒，那个仓库只适合放"现状 + 现象 + 提问"。

## 七、2026-12-12 更新：维护者已经在做语音了

新固件（`26.12.12_16.38.05`）里出现了完整的语音用户态（`/etc/init.d/voice`、`/usr/libexec/voice-apply`、`/etc/config/onu-voice`、LuCI `voice.js`），但公开仓库里搜不到（0 提交、0 分支、0 文件）。详见 docs/09。

这意味着第 4 节的判断要收窄：**不要提"完整语音支持"，只提"FXS 驱动这一层"**，并且严格照 `/etc/config/onu-voice` 注释里那个契约来写（`/dev/en75xx-fxs0`、`PCM0`、`EN75XX/0`）。维护者那边缺的正好就是这块胶水，对上的可能性比之前高得多。