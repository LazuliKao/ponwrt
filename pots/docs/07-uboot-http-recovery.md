# 07 · U-Boot HTTP 恢复口（实测可用，本仓库唯一验证过的刷机通道）

本轮在 HM2004-DU 上把这条通道完整跑通并刷入固件成功。以下每一条都有设备侧日志或返回体作为证据。

## 1. 它是什么

设备 `fip` 卷（`ubi0_0`，331776 B）偏移 `0xb400` 处是 LZMA 压缩的 U-Boot 本体，解开 789368 B：

```
U-Boot 2026.07-g339ff442536a (Nov 16 2026 - 12:09:48 +0000)
CPU: Airoha AN7581
```

这份 U-Boot 是为本板专门编的，内建环境变量直接写死（不是从 `ubootenv` 卷读的默认值）：

```
bootmenu_title = U-Boot HM2004-DU
httpd_ipaddr   = 192.168.0.1/24
serverip       = 192.168.0.254
loadaddr       = 0x90000000
boot_recovery  = httpd dhcp
bootcmd        = run boot_ubi
bootmenu_1     = Web recovery
bootfile       = ponwrt-airoha-an7581-h3c_hm2004-du-initramfs-recovery.itb
```

启动失败时它会自己打印 `System boot failed, starting Web recovery` 并进恢复口——**所以这块板基本不会真砖**，前提是 BL2 和 `fip` 没被写坏。

## 2. 三种进法

| 方式 | 操作 | 串口会打印 |
|---|---|---|
| 按键 | 按住 RESET 再上电 | `Reset held: entering HTTP recovery` |
| 菜单 | 上电 3 秒内在串口按键 | `U-Boot HM2004-DU` 菜单，选 1 = Web recovery |
| 兜底 | 正常启动失败自动进 | `System boot failed, starting Web recovery` |

进去以后 U-Boot 自带 DHCP 服务，PC 网卡设自动获取即可（实测分到 `192.168.0.101`），浏览器开 `http://192.168.0.1`。

## 3. HTTP API（完整）

从 `u-boot.bin` 里抠出的网页后台 JS 反推，全部经实测：

```
GET  /api/device                 -> model / ram_bytes / flash_bytes / version / ubi / rebuild / board_data
GET  /api/storage                -> targets[]（mtd 与 ubi 卷，含 size、whole）
POST /api/upload                 -> 裸 body 上传，非 multipart；返回 {"upload_id":N}
POST /api/task                   -> JSON {"operation":"flash","upload_id":N}，返回任务 id
GET  /api/task                   -> 轮询 state / phase / code / output
GET  /api/download/<id>/<offset>/<length>
```

`operation` 可取：

```
flash  flash-bl2  flash-uboot  flash-board-data  flash-all
ubi-rebuild  nand-scrub  env-set  command  reboot
boot-production  boot-upload  write  backup
```

`backup` 的写法：`{"operation":"backup","kind":"ubi","target":"fit"}`。

## 4. 一次真实刷机的时序

```
1. PC 从 U-Boot DHCP 拿到 192.168.0.101
2. POST /api/upload  裸 body 47 MB  ->  upload_id=3999，耗时 2.9 s
3. SHA256 校验通过  FEF47289B93B28A05C574BFB46E92955D20F98E1849DDC5376F8A033BB481CBB
4. POST /api/task {"operation":"flash","upload_id":3999}
5. 设备开始写 NAND，httpd 是单线程，写期间完全无响应
   -> 轮询 GET /api/task 必然超时，这是正常现象，不要重发
6. 几分钟后返回 state=done code=0
7. POST /api/task {"operation":"boot-production"}
```

设备侧写 flash 的日志：

```
Firmware FIT verified for h3c,hm2004-du (49393920 bytes)
Remove UBI volume rootfs_data (id 5)
Creating dynamic volume fit.new
Remove UBI volume fit (id 4)
Rename fit.new to fit
readback CRC 5713f560
```

注意第 2 行——**它把你的配置卷删了**，详见 docs/08。

## 5. 红线（碰了才真变砖）

网页上有这几项，**不要点**：

- `刷写 BL2`（`Preloader.bin`）——写坏就彻底不开机，只能上编程器
- `刷写 U-Boot bl31-uboot.fip`
- `Restore entire Flash`
- 红色的「重建 UBI」

刷系统只走「刷写系统 sysupgrade.bin/.itb」一项。

## 6. 为什么值得记下来

这条通道的 API 是纯 HTTP + JSON，没有签名、没有认证、没有 CSRF，也不需要串口。也就是说：**只要设备能进恢复口，PC 上随便一个脚本就能全自动刷机**，不用装串口驱动、不用开串口终端。后面做批量或回滚，这是唯一可靠的路径。