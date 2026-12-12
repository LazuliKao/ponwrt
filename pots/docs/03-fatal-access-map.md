# 03 · 访问即挂死的地址清单（可复现）

## 现象

读（或写）下列地址，SoC 会**软锁死**：SSH 已有会话失去响应，`loadavg` 一路升到 10 以上，`lsmod`/`rmmod` 被 `module_mutex` 拖住，`dmesg` 里出现 `do_mem_abort` / `el1_abort` / RCU stall。**只能断电重启，`reboot` 命令也救不回来**。

| 地址 | 块 | 首次发现 | 复现次数 |
|---|---|---|---|
| `0x1fbd0000` | PCM/AFE | 诊断模块 v1 | 多次 |
| `0x1fbd1010` | ZSI/CSI port0 | 寄存器实验 | 多次 |
| `0x1fb00094` | scuclk | 寄存器实验 | 多次 |
| `0x1fa20834` | chip_scu `RST_CTRL1` | 复位实验 | 多次 |
| `0x1fa201c4` | chip_scu `SPI_CLK_DIV_SEL` | 本轮 | **2 次（含单点复测）** |

## 安全可读（对照）

- `0x1fbf0000`（UART1）：正常，`[0]=0,[4]=0x5,[8]=0x1,[0xc]=0x13`
- `0x1fa20000..0x1fa2003c`（chip_scu 前 0x40）：可读
- `0x1fb0096f` 以内被 `/proc/iomem` 声明为 `clock-controller`

## 复现步骤

```sh
# 1. 上传模块（每次重启 /tmp 清空）
scp slicdiag.ko root@<device>:/tmp/

# 2. 只映射 chip_scu 窗口，避免 cat 时误碰 PCM
insmod /tmp/slicdiag.ko win_index=3        # 3 = chip_scu 0x1fa20000

# 3. 单点读
echo 'r 1fa201c4' > /proc/slicdiag
dmesg | tail -3        # 若这条命令回不来，就是锁死了

# 恢复：断电重启，等待 75~90 秒
```

## 一条重要的反证

同一块芯片上，`insmod an7581-pcm.ko` 也会以完全相同的方式锁死（load 冲到 13，`lsmod` 挂住）。而它的前导正是"写 chip_scu `0x214/0x1d0/0x1c4` → 再写 AFE"。

所以**锁死点在 chip_scu，不在 AFE**。这一条解释了为什么"照着原厂写序抄一遍"必然失败。

## 排除过的假设

| 假设 | 结论 | 依据 |
|---|---|---|
| 是 ioremap/readl 用法错误 | 排除 | 同一模块读 UART 窗口完全正常 |
| 是 `w` 命令先读后写导致的 | 排除 | 加纯写命令 `W` 盲写 `0x834` 依旧锁死 |
| 是 PCM 块没时钟 | 部分成立 | `slic` 5MHz 时钟存在且硬件使能；但 `spi` 时钟被 SPI Flash 控制器占用 |
| 是复位没释放 | 未验证 | `0x834` 位极性未知，盲写风险太高，未做 |

## 怀疑方向（中等强度，未验证）

Airoha/Mtk 系 SoC 在模块时钟被门控时，访问其寄存器会**挂总线**而不是报 abort。若如此，则需要在访问前把对应时钟/电源域打开——但打开动作本身又要写 chip_scu，形成自锁。破解点可能在：

1. 用 clk 框架（`clk_get("slic"/"spi")` + `clk_prepare_enable`）而不是裸写寄存器；
2. 确认原厂是否走 `0xb0xxxxxx` 的 uncached 别名访问（MIPS 时代遗留，ARM 侧是否保留解码未知）；
3. 从 U-Boot 阶段读（U-Boot 里没有 Linux 的 mmio 保护，读失败会直接 aborts 而不是 stall）。