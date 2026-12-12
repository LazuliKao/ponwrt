# 10 · 没有串口、没有密码，怎么拿到 root

刷完机 `root` 是空密码，`dropbear` 拒绝空口令，SSH 一开始进不去。这块板又没有可用的 TTL 排针（见 docs/05），所以需要一个不走控制台的提权路径。

下面这条是**实测走通**的，全程只用 HTTP。

## 0. 前提

设备在 `192.168.1.1`，Lan 侧可达。`ubus` 端点就是 LuCI 用的那个：`POST http://192.168.1.1/ubus`。

## 1. 空口令拿 ubus 会话

`dropbear` 拒空口令，但 **`rpcd` 不拒**：

```json
{"jsonrpc":"2.0","id":1,"method":"call",
 "params":["00000000000000000000000000000000","session","login",
           {"username":"root","password":""}]}
```

返回一个 session id。这个会话 ACL 是 root 的，能读 `uci`，但 `file` 对象会返回 6（PERMISSION_DENIED）。

## 2. 关掉首次配置向导

新系统 `netwiz` 默认 `global.configured=0`、`main.wizard_enable=1`，**任何 LuCI 页面请求都会被一个 804 字节的自动提交页劫持**，看起来像登录失败，其实是向导：

```json
["<sid>","uci","set",{"config":"netwiz","section":"global","values":{"configured":"1"}}]
["<sid>","uci","set",{"config":"netwiz","section":"main","values":{"wizard_enable":"0"}}]
["<sid>","uci","commit",{"config":"netwiz"}]
```

改完之后 `/cgi-bin/luci/` 才会正常露出 403 登录页。

## 3. 改 rpcd 的登录口令，拿全权限会话

`rpcd` 每次登录都重新读 `/etc/config/rpcd` 的 `@login[1].password`。把它换成一个自己生成的 md5crypt 哈希，commit，然后用明文登录：

```
$1$eBLa9/xT$xP0T.hKW8hBnBOs/KTYMW1   ->   nbakobe8
```

```json
["<sid>","uci","set",{"config":"rpcd","section":"@login[1]",
  "values":{"password":"$1$eBLa9/xT$xP0T.hKW8hBnBOs/KTYMW1"}}]
["<sid>","uci","commit",{"config":"rpcd"}]
```

再 `session.login root / nbakobe8`，拿到的会话 ACL 就全了：`luci.setPassword`、`file` 读写执行（带路径白名单）、`uci *`、`rc`、`system.reboot`、`service`。

## 4. 把真密码写进 shadow

```json
["<sid>","luci","setPassword",{"username":"root","password":"nbakobe8"}]
-> [0,{"result":true}]
```

之后 `/etc/shadow` 变成：

```
root:$5$XOvxl4em2W7UQJAT$rCFbaOY9nVRGXEiODPeFx8jbeLsh75QECyjtl9PL6/B:20796:0:99999:7:::
```

`/etc/shadow` 落在 `/overlay`（`/dev/ubi0_4`，ubifs，rw），`/etc/uci-defaults/` 已空——所以这个改动是持久的，重启不会被 `50-root-passwd` 冲掉。SSH 密码登录随即可用。

## 5. 副作用（重要）

- 第 3 步改的是 `rpcd` 的后门口令，**会被任何一次配置恢复/重刷覆盖**。自己记得。
- 如果之后要交回给别人用，把 `@login[1].password` 改回 `$p$root`：

```sh
uci set rpcd.@login[1].password='$p$root'
uci commit rpcd
/etc/init.d/rpcd restart
```

- `luci.setPassword` 返回 `true` 不等于 SSH 立刻能登。若返回 true 但仍 `auth failed`，先确认 `rc` 里 `dropbear` 是否 reload 过，再确认 shadow 真的写进去了（我们这次是写入成功、SSH 直接可用的）。

## 6. 这套路径的通用性

它不是这块板独有的——任何 OpenWrt 只要满足"`rpcd` 开着空口令可登录 + LuCI 未配置"，都能这么进。真正的门槛是第 3 步：**知道 `rpcd` 的密码来自 uci 而不是 shadow**。很多人卡在这里，以为是 `passwd` 没生效。