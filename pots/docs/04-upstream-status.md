# 04 · 上游生态现状（2026-12-12 核查）

## 一、PonWrt / openwrt-fttr：没有语音支持

| 检查项 | 结果 |
|---|---|
| `ponwrt` 默认分支 | `feat/merge-wed-with-fttr-ppe`，最后 push 2026-12-09 |
| `an7581-h3c-hm2004-du.dtsi`（501 行） | 搜 `pcm`/`slic`/`zsi`/`1fbd` → **0 命中** |
| `an7581-h3c-hm2004-du.dts`（47 行） | 同上，0 命中 |
| 固件 manifest（340 个包） | 无 `slic`/`fxs`/`pcm`/`zsi`/`asterisk` |
| kmods 归档（130 个包） | 同上，0 命中 |
| issues/PR（openwrt-fttr 14 / ponwrt 2 / wrt_release 5） | 无一条涉及语音或 POTS |
| 2026-12-12 发布的插件清单（17 个） | 无语音相关 |

**结论**：不是"挂起"，是从未进入维护者视野。他做的是 FTTR 组网、OMCI 纳管、NPU 卸载。

> 顺带：社区 DTS 里曾经出现的 `slic0`（`microsemi,le9641`）节点，在当前上游已被删除。参数是照抄原厂 else 兜底分支得到的，与本机 PEF31001 硬件不符。

## 二、内核：AFE 驱动只有 RFC，没有落地

- 补丁：`[RFC RESEND PATCH 2/2] ASoC: airoha: Add AFE driver for Airoha AN7581`（linux-mediatek，2025-08-01）
- 兼容串：`airoha,an7581-afe`；文件名 `sound/soc/airoha/an7581/an7581-afe-pcm.c`
- 现状：主树无 `sound/soc/airoha`（404）；设备 `/proc/kallsyms` 搜 `an7581_afe|afe_pcm` **0 条**
- 缺件：无 DT binding、无 clk/reset 处理

**结论**：加一个 DTS 节点不会让它绑定，需要整份补丁进内核树。

## 三、硬件本身是有语音能力的

H3C 官方产品页对 HM2004-DU 的 POTS 口标注：G.711A/u、G.729a/b、G.722、T.30/T.38/G.711 传真、DTMF、H.248、SIP 紧急呼叫。Airoha AN7581 的 IO 列表里也含 VoIP。

所以这不是"没有硬件"，是"开源侧没人做"。

## 四、可以贡献什么（按形态分）

| 形态 | 建议 | 原因 |
|---|---|---|
| 一份 bring-up 记录（本仓库） | ✅ 立即可提 | 客观、可复现、不承诺结论 |
| `patch_modsize.py`（自编模块尺寸修复） | ✅ 独立仓库或 PR | 通用性强，很多人会被这个坑住 |
| `slicdiag` 最小诊断模块 | ✅ 随文档 | 让别人能复现"哪个地址会挂死" |
| DTS 语音节点 | ❌ 现在别提 | 节点本身不工作，会让别人 `insmod` 就锁死 |
| 复位位语义、时钟假设 | ❌ 先别写进 PR | 未验证，属推测 |

## 五、证据链接

- 发布页：`https://github.com/LazuliKao/wrt_release/releases`
- 源码：`https://github.com/LazuliKao/ponwrt`
- FTTR 管理栈：`https://github.com/LazuliKao/openwrt-fttr`
- AFE RFC：`https://lists.infradead.org/pipermail/linux-mediatek/2025-August/096417.html`
- 产品页：`https://www.h3c.com/cn/Products_And_Solution/InterConnect/Products/Switches/Products/EPON/FTTR/Unicom/HM2004_DU/`