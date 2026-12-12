# 08 · 升级路径实测：为什么这块板"保留配置升级"不成立

这是本轮最容易被误解、也最该提前知道的一条。任何在这块板上刷机的人都会踩。

## 1. 在线 sysupgrade：必失败，别试第四次

在旧固件（`PonWrt SNAPSHOT r0-8f419bf`，内核 `Wed Dec 9 13:45:33 2026`）上执行 `sysupgrade /tmp/fw.itb`，连试三次，每次约 3 秒就重启回原系统，版本纹丝不动，日志只有一句：

```
corrupted sysupgrade tar file
```

已定位的根因链（实测，不是推测）：

1. `sysupgrade` 末尾调 `ubus call system sysupgrade`，`/sbin/upgraded` fork 后 **chroot 进 RAM 根**再跑 stage2；
2. 在这个 chroot 里，`/tmp/fw.itb` 是**不可见**的；
3. 于是 `identify` 读到空 magic，落到 `nand_do_flash_file` 的兜底分支，报"损坏"；
4. 第二道坎：`nand_upgrade_prepare_ubi` 要释放 `ubiblock0_4`，而 `/rom` 正挂在它上面，**运行中释放不掉**。

反证：同一个文件在活系统里 `identify` 返回 `fit`（magic `d00dfeed`），说明识别逻辑没问题，是 chroot 后的路径失效。

**结论：这条板子不能在线刷机，只能从 U-Boot 恢复口刷。**

## 2. U-Boot 刷机会删掉 rootfs_data

设备侧日志写得很清楚：

```
Remove UBI volume rootfs_data (id 5)
```

`rootfs_data` 就是 `/overlay`，也就是你所有的配置、密码、装过的包。它被删掉后重新创建，于是一次"升级"等于一次恢复出厂。

刷完的卷表（实测）：

```
mtd0 bl2          131072
mtd1 ubi        268304384
  ubi0_0 fip         331776   static
  ubi0_1 ubootenv    126976
  ubi0_2 ubootenv2   126976
  ubi0_3 factory    1142784
  ubi0_4 rootfs_data  动态，192.4 MiB
  ubi0_5 fit        49520640
  ubi0_6 provisioning 253952
```

## 3. 所以正确的升级姿势

刷之前，先从活系统把配置带走：

```sh
# 标准备份（不含装过的包）
sysupgrade -b /tmp/cfg-$(date +%Y%m%d-%H%M).tar.gz

# 整个 /etc 全量（推荐，包在 /overlay/upper 里，重建更完整）
tar czf /tmp/etc-full-$(date +%Y%m%d-%H%M).tar.gz /etc
```

用 `scp` 拷出来，刷完再解回去。**不要指望 `sysupgrade -r`**——恢复时 U-Boot 已经把你的卷换成新的了，那个 tar 是给"配置和固件版本配套"的场景用的。

还有一个坑：旧配置里 `wan` 是 `lan1`（设备当普通路由器用时），新固件 `wan` 是 `pon0`（当 ONU 用时）。**整包覆盖 `/etc/config/network` 会直接没网**，要挑着恢复（`system`、`dhcp`、`wireless`、`firewall` 的自定义部分）。

## 4. 刷完为什么"失联"，以及真相

刷完 `boot-production` 后设备确实起来了，但从 PC 完全访问不到。排查过程：

- 设备拿到 `192.168.10.10`（MAC `fa:85:4f:68:a0:4e`），1–1024 端口全关 —— 那是 **WAN 侧**，默认防火墙 drop input，正常；
- `192.168.1.1` 一度被上游 ONT 占用（页面带 `data-interface-type="SLP"`，TTL=62 两跳），造成误判；
- 最后把 lan1 的网线拔了，PC 立刻从设备 DHCP 拿到 `192.168.1.135`，`192.168.1.1` 反解 `ponwrt.lan`，22/80 都通。

原因是新固件默认网络：

```
br-lan = bridge(lan1, lan2, lan3, lan4)
lan    = static 192.168.1.1/24, ip6assign 60
wan    = pon0, dhcp
```

**四个 LAN 口全桥在一起，WAN 是 PON。** 所以当 lan1 接在上游路由器上时，整个 LAN 被并进上游网段，两头打架。

想把它当普通路由器用，得自己改：

```sh
uci set network.wan.device='lan1'
uci del network.br-lan.ports        # 或只留 lan2 lan3 lan4
uci commit network
/etc/init.d/network restart
```

## 5. 刷机后第一件事：拿回 root

新系统 `root` 是空密码，`dropbear` 拒绝空口令，所以 SSH 一开始进不去。不用拆机、不用串口，走 ubus 即可，见 docs/10。