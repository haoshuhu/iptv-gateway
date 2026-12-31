# 天津联通 IPTV 网关

> **正式版 v1.2.7** · [下载安装包](https://github.com/haoshuhu/iptv-gateway/releases/tag/v1.2.7) · [查看本版源码](https://github.com/haoshuhu/iptv-gateway/tree/v1.2.7)　运行 `iptv-gateway --version` 核对版本。在 Mac 使用 Clash 虚拟网卡时，可在 `defaults.conf` 把 `iptv_interface` 设为接入天津联通的网卡，例如 `en0`。留空跟随系统路由。它独立于选择 IPv6 地址的 `interface`。

本机浏览器打开 `http://127.0.0.1:31090/diagnostics` 可查看当前播放、最近 16 次请求、起播失败原因和节目缺失日期。端口换成自己的 `port4`。诊断页仅允许本机 IPv4 回环访问，每 5 秒刷新。Mac 和 K2P B1 都可从 `main` 构建。OpenWrt 编译时自动启用路由器优化，`k2p_test` 保留作对照。

> **回看修复**　v1.0.0 至 v1.2.2 在会话失效后可能出现直播正常、回看消失。请升级到 v1.2.3 或更新版本，保留原配置，重启网关后刷新播放列表。

点开天津卫视，看的是现在的直播。翻到昨天，点同一个台的新闻，电视怎么知道该从哪一秒开始播？[跟着新用户看三分钟电视](docs/IPTV-TECH-SHARE.md)，看看这套软件接手了机顶盒的哪些工作。

网关运行在能接入天津联通 IPTV 业务网络的电脑或路由器上。主程序负责核对开通资格、整理频道、节目单和台标、处理回看，随包的 rtp2httpd 负责接收组播和 RTSP 视频。播放器通过 IPv4 或 IPv6 访问网关。

**这个程序必须使用已开通iptv权限的用户的授权配置信息。授权信息是随设备和固件变化的资料，不能从本项目的假样本推导；字段和获取方式见技术文档第三章，由 [`iptv-provision`](https://github.com/haoshuhu/iptv-provision) 从本户首次鉴权抓包生成。本项目不提供任何真实用户信息，避免误用，仅供授权用户个人学习技术探索使用。** 仓库里的 `config/user.conf.example` 是一套可以读格式、但不能登录任何真实账号的假数据。没有填好本机 `user.conf`，`check` 会失败；首次挑战登录成功前，两个播放端口不会打开。仓库、编译产物、安装包和文档都不保存真实资料。

[技术说明](docs/IPTV-TECH-SHARE.md) · [实测结果](docs/IPTV-TECH-SHARE.md#第四部分-实际测到了什么) · [应用策略参考](config/defaults.conf) · [公开假数据样本](config/user.conf.example) · [上游补丁](third_party/patches/rtp2httpd/)

## 适用范围与免责声明

在已验证的天津联通中兴平台环境中，网关可以替代机顶盒完成 IPTV 鉴权、直播和回看。华为平台的机顶盒尚未测试，认证方式是否一致、能否正常使用均待验证。

本项目仅供获授权的用户学习和技术验证。使用前请确认线路、账号和设备都在授权范围内，并遵守运营商的服务协议。软件按现状提供，项目不对兼容性或服务可用性作保证。

## 快速上手

### 认识工程目录

| 目录                         | 内容                           |
| -------------------------- | ---------------------------- |
| `src/`                     | 网关源码，包括鉴权、频道、节目单、台标和播放转发     |
| `config/`                  | 应用默认策略与虚构用户资料模板              |
| `deploy/`                  | macOS、Linux、OpenWrt 的安装和运行脚本 |
| `third_party/`、`LICENSES/` | 上游子模块、本项目补丁和第三方许可            |
| `tools/`、`tests/`          | 编译、验收、检查工具和测试代码              |
| `docs/`                    | 技术说明、实测记录和逐文件说明              |
| `.github/`                 | 自动编译和测试工作流                   |
| `dist/`                    | 本机构建成品和 SHA-256 校验清单         |

每个源码文件、脚本和成品的用途见本页[逐文件说明](#逐文件说明)。macOS 和 Linux 各有 `arm64`、`amd64` 两份 desktop 成品，使用同目录的 `iptv-gateway` 和 `rtp2httpd`。默认发布的路由器包为 K2P B1（128 MiB 档）和小米路由 mini（64 MiB 保守档）。同目标且系统 ABI 兼容时，内存不同的机器可以使用同一个包，按需要调整运行配置。64、128、256 MiB 档决定首次初始化生成的并发、缓冲和缓存等默认值。选包和调档见[成品目录与内存档](#成品目录与内存档)。

### 从源码编译

在 macOS 或 Linux 准备 C11 编译器、Git、CMake 3.20+、patch、Python 3.10+ 和 OpenSSL 命令行。进入仓库根目录：

```sh
git submodule update --init --recursive
tools/build.sh
GW="$PWD/dist/$(uname -s | tr A-Z a-z | sed 's/darwin/macos/')-$(uname -m | sed 's/x86_64/amd64/' | sed 's/aarch64/arm64/')/bin/iptv-gateway"
"$GW" init
```

### 各平台从哪里读取配置

| 平台      | 程序的默认配置目录                 | 随项目提供的系统服务                                                                                |
| ------- | ------------------------- | ----------------------------------------------------------------------------------------- |
| macOS   | `~/.config/iptv-gateway/` | 默认 LaunchAgent 使用这个目录。用 `--profile tj` 安装的独立服务读取 `~/.config/iptv-gateway-tj/`   (登陆自启动使用) |
| Linux   | `~/.config/iptv-gateway/` | systemd 用户服务使用服务用户的 home 目录下的 `.config/iptv-gateway/`                                     |
| OpenWrt | `/etc/iptv-gateway/`      | procd 启动脚本使用这个目录，64、128、256 MiB 档相同                                                       |

这里的 `~` 指运行网关的用户的 home 目录。`init` 在选定目录中补齐缺失的文件。编辑 `defaults.conf` 可调整端口、并发等应用策略，在 `user.conf` 填写本户认证资料，`viewer.token` 用于播放器访问。

命令行的 `-C /绝对路径` 优先于程序按平台选择的默认目录。手动运行时，给 `init`、`check`、`start`、`status` 和 `stop` 传同一个目录。由系统服务启动时，以启动命令里的 `-C` 为准。OpenWrt 的 `/tmp/iptv-gateway/` 用于运行临时文件，业务资料保存在 `/etc/iptv-gateway/user.conf`。

### 填写本户挑战资料

用本机的 [`iptv-provision`](https://github.com/haoshuhu/iptv-provision) 工具（GitHub 仓库 `haoshuhu/iptv-provision`）读取本户已授权机顶盒的首次鉴权请求，直接生成上表对应目录中的 `user.conf`。十一项为 `user_id`、`stbid`、`stbtype`、`stb_ua`、`lan_ip`、`mac`、`stb_ip`、`serterminalno`、`easip`、`networkid` 和 `des_key`。其中 `stbtype` 是取挑战和门户激活请求里的机顶盒型号；`stb_ua` 是抓包请求头里的完整 User-Agent，取挑战、登录、回看取址和 rtp2httpd 的 RTSP 请求都会使用。家庭网段是 192.168.18.x，模板中的机顶盒地址示例为 192.168.18.10。公开模板是假数据，初始化后各项为空。

**从九项配置升级到十一项** 时，如果仍用同一户、同一台机顶盒，请先停服务，再按[配置升级步骤](docs/IPTV-TECH-SHARE.md#从九项配置升级到十一项)补录型号和完整 User-Agent。迁移工具会校验新配置并备份原文件。已有十一项的用户可直接沿用，更换用户或设备时请重新填写全部资料。

挑战、随机数、Authenticator 和 SID 由程序处理，各配置项的用途和代码位置见[技术文档的用户资料说明](docs/IPTV-TECH-SHARE.md#36-用户到底要填哪些资料这些资料在哪一步使用)。

#### 用户填写配置时的规则

1. **`user_id`、`stbid` 和 `des_key` 在平台侧强绑定，必须来自同一户、同一台已获授权的机顶盒。** 不要借用他人的抓包资料，也不要把不同设备的字段拼在一起。
   - `user_id` 或 `des_key` 填错，平台会报「账号不存在或密码错误」。
   - `stbid` 必须与平台绑定的设备一致，填错会报「绑定序列号错误」。
2. **请使用本户的 `user_id`、`des_key` 和 `stbid`。** 不同用户的 `des_key` 和 `stbid` 不同。即使知道自己的账号，也不要修改 `user_id` 试探相邻账号。
3. **其余资料也必须来自同一台机顶盒的同一次抓包。** 较早测试中，`lan_ip`、`mac`、`stb_ip`、`easip`、`networkid` 和 `serterminalno` 改动后仍可通过 EPG 鉴权；这不能推广到 `stbtype` 和 `stb_ua`，平台会校验 User-Agent。型号和 UA 由抓包工具提取，协议固定字段由工具核对，不要从旧配置或别的机型照抄。
4. **`des_key` 就是业务密码。** 私有配置目录权限设为 `0700`，`user.conf` 文件权限设为 `0600`。请勿转发或上传真实配置，也不要把它贴到截图或聊天记录里。
5. **一份 `user.conf` 只对应一个授权账号和一台设备。** 更换用户或机顶盒时，重新获取该设备的首次鉴权抓包资料并生成配置。

macOS 和 Linux 使用默认目录时，填写完成后运行以下命令。OpenWrt 的命令见技术说明的[路由器安装步骤](docs/IPTV-TECH-SHARE.md#openwrt-路由器)。

```sh
"$GW" check -C "$HOME/.config/iptv-gateway"
```

`check` 只做本地格式检查，不会联网，也不能证明平台会接受你的资料。启动后查看 `status` 的 `auth` 字段；首次登录成功之前不会开放两个播放端口。首次登录失败时，打开本机 `status` 输出的 `diagnostics_url` 查看平台错误码和原提示。平台拒绝时修正资料后先 `stop` 再 `start`，不要反复重启。

### 启动和访问

```sh
"$GW" start -C "$HOME/.config/iptv-gateway"
"$GW" status -C "$HOME/.config/iptv-gateway"
```

默认端口是 IPv4 `31090`、IPv6 `31096`。`start` 在看到本机管理套接字后就返回，不等运营商认证完成；认证过程可在 `status` 中看到。成功后可打开：

```text
http://127.0.0.1:31090/playlist.m3u
http://[::1]:31096/playlist.m3u?token=你的viewer令牌
```

IPv6 入口和配置了 `public_base4` 后的 IPv4 入口都要令牌。令牌保存在当前配置目录的 `viewer.token` 中，权限为 `0600`。请妥善保管令牌以及包含令牌的播放链接。

IPv6 监听是可选的。系统没有 IPv6 或 IPv6 端口无法绑定时，网关会继续只提供 IPv4，`status` 中的 `v6_ready` 为 `false`，不会因此阻止启动；IPv4 监听失败仍会使启动失败。

- **电视访问** 把网关电脑的内网地址固定下来。示例 host4=192.168.18.200。如果子网掩码是 `255.255.255.0`，填 lan=192.168.18.0/24。只需一条允许网段，本机回环仍然能用。四种使用场景和 IPv6 选址见[第七章的地址示例](docs/IPTV-TECH-SHARE.md#电脑上能看换成客厅电视或外面的手机地址怎么填)。
- **频道和目录** 正式版只使用天津联通平台和项目内置的机顶盒频道号。`channel_numbers=builtin` 显示 133 台，按频道号升序输出。16 组高清和 4K 同时提供，4K 频道贴近所在分组的边界：天津卫视4K 为 000（排最前），CCTV-16 4K 为 077（紧跟 CCTV-4K 076），4K直播频道为 8100（紧邻广东卫视4K 8101），多彩文体4K 为 631（付费组末尾）；两个测试频道为 9984、9986（排最后）。原有频道的 `tvg-id`、节目单和播放地址不变。要把天津卫视高清改为 801，设 `channel_numbers=301:801`，重启并重载列表。`runtime=auto` 在电脑上使用配置目录下的 `run`，OpenWrt 使用 `/tmp/iptv-gateway`。
- **修改配置** 先 `stop`，确认退出后再改文件，然后 `start`。`refresh` 只重新安排频道和节目单刷新，不代替重启。
- **登录自启** 先停止手动实例，再执行 `python3 deploy/macos/service.py install`；后续使用同目录脚本的 `status`、`restart`、`stop`、`start`、`uninstall`。Linux 和 OpenWrt 的安装方式见[技术说明](docs/IPTV-TECH-SHARE.md#七构建与部署)。
- **公网访问** 优先使用家庭 VPN。需要域名直连时，在网关主机前放带证书的反向代理，只把公网流量转给代理；不要把免令牌的内网入口直接映射到公网。详见[公网访问](#公网访问域名和端口转发)。

## 公网访问、域名和端口转发

普通 HTTP 会明文传输访问令牌，只适合可信内网。公网建议由同一台主机上的 HTTPS 反向代理对外，采用同机代理时可以让网关只监听回环。须把外部地址设置在代理实际连接的网关入口上。

| 外部入口      | DNS 和端口                                                       | 代理回源              | `defaults.conf`                              |
| --------- | ------------------------------------------------------------- | ----------------- | -------------------------------------------- |
| 固定公网 IPv4 | 使用覆盖实际 IP 的证书，外部 TCP 35443 转至代理 443                           | `127.0.0.1:31090` | `public_base4=https://203.0.113.18:35443`    |
| IPv4 域名   | `tv4.example.org` 的 A 记录指向可入站公网地址；外部 TCP 35443 转到代理内网 TCP 443 | `127.0.0.1:31090` | `public_base4=https://tv4.example.org:35443` |
| IPv6 域名   | `tv6.example.org` 的 AAAA 记录指向可达 IPv6；允许到代理的 TCP 443           | `[::1]:31096`     | `public_base6=https://tv6.example.org`       |

1. 保留本机 `host4=127.0.0.1`、`lan=127.0.0.0/8`、`host6=::1`，填写实际的外部 HTTPS 地址，末尾不要加 `/`、路径或参数。设置 `public_base4` 后 IPv4 家庭入口也要令牌。来源网段检查仍然生效。
2. 给代理配置覆盖域名的有效证书。以下示例使用已有证书，域名和路径只是示例：

```caddyfile
tv4.example.org {
    tls /etc/caddy/tv4.crt /etc/caddy/tv4.key
    reverse_proxy 127.0.0.1:31090
}
tv6.example.org {
    tls /etc/caddy/tv6.crt /etc/caddy/tv6.key
    reverse_proxy [::1]:31096
}
```

3. 手机关闭 Wi-Fi，导入 `https://tv4.example.org:35443/playlist.m3u?token=你的viewer令牌`。核对未带令牌为 401。同一个双栈域名可同时配置 A 和 AAAA，两个地址都能到达同一个外部端口。地址变化时更新 DDNS。
4. 运营商共享 IPv4 且没有入站映射时，只在本户路由器上做端口转发不能建立公网入口。外网能访问但内网域名失败时，检查 NAT 回环和内网 DNS。

首次认证还没成功时，播放端口保持关闭。成功过一次后，不能靠端口判断当前是否可用。看到 `channels=0`，先查专网连接和频道表。看到 `media_up=0`，先看媒体进程。即使 `ok=true`，也要实际选台并核对回看的节目时间。

## 回看、节目单和台标

只有挑战已登录时才会出现回看。回看地址在网关内部解析，播放器只看到网关的两个端口；运营商 URL 和会话不会出现在播放列表或日志里。频道有回看时，列表带 `catchup-source`；没有回看的频道只提供直播。认证续期、回看目录和节目单刷新都在后台执行，不依赖播放器请求触发。

播放列表中的节目单地址带有当前成功节目单的内容版本。节目单或频道目录更新并成功发布后，版本随之变化，播放器会按新地址重新下载；同一份节目单在网关重启后保持原地址，无需手动清缓存。

回看只按平台主号取址。以天津体育高清为例，播放器显示 006，网关向平台查 306。若平台暂时返回空结果，网关可以尝试本次登录期间缓存的 306 地址。只有备选号可用时，频道可能只显示直播。排查时可临时设 `log_level=3`，查看回看取址来源。

整台网关在 `defaults.conf` 里选一种台标模式。

- `cache`：默认。第一次需要时下载，按 `logo_max_bytes` 限制的 LRU 保存；适合内网与公网混用。
- `direct`：列表直接给专网图片地址。只适合每台播放器都能直达专网且没有公网入口的内网。公网配这个模式会被配置检查拒绝。

64 MiB 档默认编译为两路播放，并降低节目单预告和台标预算；实际数值见[技术说明](docs/IPTV-TECH-SHARE.md#九怎样照顾老路由器的内存和闪存)。

## 路由器

**先按用途选并发。** 只在家看电视的电脑可从 `clients=2`、`uhd_clients=1` 开始。专门录制的电脑可保留桌面版 `clients=80`、`uhd_clients=0`，按实际带宽限制录制器的分片并发。80 路只验证了模拟连接，真实线路验证了两路同时下载。M1 单路 4K 中转对照测试中，调整本地收发缓冲后，单核 CPU 占用从 5.71% 降到 4.58%，详见 [Mac 对照与后台任务开销](docs/IPTV-TECH-SHARE.md#mac-上多走一步也有代价吗)。

1.2.7 的路由器版在普通组播首次提前发送后，等包序号对齐就转入共享批量发送。内部媒体网页已裁掉，网关诊断页保留。参见[K2P 换台策略和测试结果](docs/IPTV-TECH-SHARE.md#k2p-换台时怎么少做重复工作)。

K2P B1 的 128 MiB 档按需复用压缩节目单，IPv4、IPv6 各最多缓存 1 MiB，不写闪存。小米 mini 的 64 MiB 档继续按请求压缩。Mac 的本机套接字调整只用于 macOS，K2P 继续使用 Linux `splice`。

K2P B1 使用 `arm_cortex-a9` 静态压缩包，小米路由 mini 使用 `mipsel_24kc` IPK。两者默认各允许 2 路连接，其中超高清限 1 路。K2P B1 单路 4K 直播实测 CPU 忙 76.3%，同时再看一路高清约 89.2%。兼做主路由时建议 `clients=1` 起步。小米 mini 建议先试一路高清，性能须在本机验证。参见[安装步骤](docs/IPTV-TECH-SHARE.md#openwrt-路由器)和[单核 CPU 实测](docs/IPTV-TECH-SHARE.md#为什么还有空闲内存电视却卡了)。

必须先在本机完成 `user.conf`，否则路由器上的服务不会开放端口。初始化生成的个人字段为空，注释中保留了虚构的格式示例。

## 发布前

```sh
python3 tools/docs.py --check
python3 tools/audit.py
git status --short
git submodule status
```

真实资料只保存在本机私有配置目录。审计会检查 Git 历史、索引、工作树和 `dist`，并与本机已知真实资料比较，包括机顶盒型号和完整 User-Agent。若出现 REVIEW，请在发布前核对命中内容。不要提交 `user.conf`、`viewer.token`、日志、缓存或 SDK。保留上游许可和对应源码、版本、补丁；本程序只应被用于自己获授权的线路和设备。

## 逐文件说明

<!-- file-inventory:start -->

### 顶层与文档

| 路径                            | 用途                       |
| ----------------------------- | ------------------------ |
| `README.md`                   | 项目入口、成品选择、安装与访问说明        |
| `CMakeLists.txt`              | 配置编译目标、第三方补丁、测试和安装规则     |
| `.gitignore`                  | 排除成品、构建目录、本机配置和缓存        |
| `.gitmodules`                 | 记录媒体程序和压缩库的上游仓库          |
| `.dockerignore`               | 限制 Docker 镜像构建上下文        |
| `.github/workflows/build.yml` | 在 CI 编译、测试并上传 OpenWrt 成品 |
| `docs/K2P-B1-SPLICE-PERF-20261219.md` | K2P B1 原始测量条件、吞吐和 CPU 占用 |
| `docs/IPTV-TECH-SHARE.md`     | 工作原理、配置、部署、实测结果和逐文件说明    |
| `LICENSES/rtp2httpd.txt`      | 媒体组件的上游许可                |
| `LICENSES/zlib.txt`           | 压缩库的上游许可                 |

### 运行源码

| 路径                          | 用途                          |
| --------------------------- | --------------------------- |
| `src/main.c`                | 命令行入口、初始化、启动和管理命令           |
| `src/gw.h`                  | 网关共享类型、配置字段和函数声明            |
| `src/archive/auth.c`        | 平台会话建立、后台检查和续期              |
| `src/archive/auth.h`        | 平台鉴权模块接口                    |
| `src/archive/catchup.c`     | 回看目录刷新、时间校验和媒体请求解析          |
| `src/archive/catchup.h`     | 回看模块接口                      |
| `src/auth/access.c`         | 播放入口的令牌和访问网段检查，以及播放地址生成     |
| `src/channel/catalog.c`     | 整理、发布和读取频道目录快照              |
| `src/common/common.c`       | 日志、字符串、HTTP 响应及套接字等公用工具     |
| `src/config/config.c`       | 生成配置、读取配置、校验字段和准备运行目录       |
| `src/epg/guide.c`           | 下载节目排期，生成和提供压缩或原始 XMLTV     |
| `src/epg/parser.h`          | 节目单解析辅助代码                   |
| `src/gateway/diagnostics.c` | 统计起播结果，生成本机诊断页及 Mac 发送质量数据 |
| `src/gateway/diagnostics.h` | 播放事件分类和计时接口 |
| `src/gateway/server.c`      | 双栈监听、请求分发、并发控制和状态接口         |
| `src/logo/logo.c`           | 台标直连地址生成、内存缓存和图片响应          |
| `src/platform/platform.h`   | 天津联通业务数据结构与平台接口             |
| `src/platform/stations.inc` | 内置频道映射，包括平台号、显示号、固定节目单标识和直播数据 |
| `src/platform/tianjin.c`    | 天津联通平台入口、频道索引解析和显示号覆盖       |
| `src/playlist/playlist.c`   | M3U 输出、回看标签及直播或回看媒体目标选择     |
| `src/scheduler/timer.c`     | 频道目录和节目单的后台刷新计划             |
| `src/stream/media.c`        | 生成媒体子进程配置并监控其运行             |
| `src/stream/transport.c`    | 与运营商或媒体子进程建立连接，读取并转送视频      |

### 配置、部署及依赖

| 路径                                                             | 用途                            |
| -------------------------------------------------------------- | ----------------------------- |
| `config/defaults.conf`                                         | 公共运行策略及各档默认值。编译时嵌入，初始化时生成实际配置 |
| `config/user.conf.example`                                     | 十一项用户资料的虚构示例和填写注释             |
| `deploy/linux/iptv-gateway.service`                            | Linux 的 systemd 用户服务          |
| `deploy/macos/service.py`                                      | 安装和管理 macOS LaunchAgent       |
| `deploy/openwrt/build.sh`                                      | 在 SDK 中交叉编译、核对 ELF 架构，制作 IPK 或静态包  |
| `deploy/openwrt/iptv-gateway.init`                             | OpenWrt 的 procd 启动脚本          |
| `deploy/openwrt/sdk.lock`                                      | 固定各路由器目标的 SDK 版本和 SHA-256     |
| `third_party/rtp2httpd/`                                       | 媒体收流子模块，处理组播与 RTSP            |
| `third_party/zlib/`                                            | 压缩库子模块，用于节目单压缩和解压             |
| `third_party/patches/rtp2httpd/0001-zx-frame.patch`            | 增加本线路媒体使用的 ZX 帧处理             |
| `third_party/patches/rtp2httpd/0002-multicast-timeout.patch`   | 调整组播超时处理                      |
| `third_party/patches/rtp2httpd/0003-log-redaction.patch`       | 限制媒体日志中的敏感请求信息                |
| `third_party/patches/rtp2httpd/0004-router-control-pool.patch` | 降低路由器媒体控制缓冲的分配开销              |
| `third_party/patches/rtp2httpd/0005-macos-local-batch.patch` | macOS 本机视频发送缓冲 |
| `third_party/patches/rtp2httpd/0006-router-multicast-start.patch` | 路由器普通组播首次提前发送后，序号对齐就转入共享批次 |
| `third_party/patches/rtp2httpd/0007-router-headless.patch` | 去掉路由器内部媒体网页、网页日志副本和状态推送 |

### 构建与验收代码

| 路径                          | 用途                           |
| --------------------------- | ---------------------------- |
| `tools/Builder.Dockerfile`  | 为 Linux 和 OpenWrt 构建准备容器工具链  |
| `tools/audit.py`            | 检查源码、Git 对象和发布产物中的敏感数据       |
| `tools/release.sh` | 构建六份默认成品，生成 SHA256SUMS 并审计 |
| `tools/build.sh`            | 原生编译、回归测试和安装成品               |
| `tools/channels.py`         | 合并本地频道数据，供数据整理和集成测试使用        |
| `tools/docs.py`             | 更新配置对照表、代码行号并检查 Markdown     |
| `tools/embed.py`            | 生成默认配置及空白用户资料的 C 头文件         |
| `tools/get-sdk.sh`          | 下载并校验目标 OpenWrt SDK          |
| `tools/linux.sh`            | 在对应架构的容器中编译和测试 Linux 成品      |
| `tools/media-test.sh`       | 启动第三方媒体组件与本项目补丁的回归测试         |
| `tools/migrate.py`          | 检查、备份并更新已停止实例的本地配置           |
| `tools/openwrt.sh`          | 选择 OpenWrt 目标和内存档，并把成品写入独立目录 |
| `tools/router-test.sh`      | 在限额容器中执行路由器播放和内存测试           |
| `tools/verify.py`           | 核对真实或本地实例的双栈节目单、台标、直播与回看     |
| `tests/acceptance.py`       | 检查验收工具的时间筛选和进程内存统计           |
| `tests/auth_protocol.py`    | 模拟会话建立、更新和回看主号取址，核对不向备选号取址 |
| `tests/forward.py`          | 验证 HTTPS 代理与双栈网关入口的连接        |
| `tests/integration.py`      | 离线验证网关的配置、频道、媒体和双栈接口         |
| `tests/media-timeout.patch` | 给媒体测试使用的超时时间补丁               |
| `tests/router.py`           | 模拟 64、128 MiB 设备、并发播放和内存采样       |
| `tests/rtsp.py`             | 验证媒体组件对 RTSP 和两种 ZX 封装的处理    |
| `tests/unit.c`              | 检查时间、索引和频道号等纯逻辑              |

### 成品目录与内存档

| 成品目录                          | 系统、CPU 或 SDK 目标                                          | 内存档     |
| ----------------------------- | -------------------------------------------------------- | ------- |
| `dist/macos-arm64/`           | macOS Apple Silicon                                      | desktop |
| `dist/macos-amd64/`           | macOS Intel x86-64                                       | desktop |
| `dist/linux-arm64/`           | Linux AArch64，glibc                                      | desktop |
| `dist/linux-amd64/`           | Linux x86-64，glibc                                       | desktop |
| `dist/openwrt-k2pb1-128mib/` | K2P B1，arm_cortex-a9 静态 tar.gz | 128 MiB |
| `dist/openwrt-mt7620-64mib/` | 小米路由 mini，mipsel_24kc IPK | 64 MiB |

桌面包的 `bin/` 存放相互配套的 `iptv-gateway` 和 `rtp2httpd`，`share/iptv-gateway/LICENSES/` 存放第三方许可。路由器包另带 procd 服务脚本。发布时在 Apple Silicon Mac 准备 Rosetta、Docker 和两个架构的构建镜像，运行 `tools/release.sh`。六个安装包与摘要放入 `dist/v<版本号>/`，在该目录执行 `shasum -a 256 -c SHA256SUMS` 复核。

同一系统、同一 CPU 架构及 ABI 兼容的设备可以使用同一套二进制。64、128、256 MiB 是 `init` 生成配置时采用的默认策略。相同目标按不同档位编译，嵌入的配置内容会变，所以主程序的文件摘要可能不同。运行时使用设备上已有的 `defaults.conf`，换包或再次运行 `init` 会保留原配置。内存较大的同目标路由器可以安装 64 MiB 包，按需调整配置。较小设备应选保守设置，实际用量还取决于码率、同时播放路数和系统余量。

| 初始化档位   | 同时播放 | 台标缓存预算  | 预告天数 | 历史排期天数 |
| ------- | ----:| -------:| ----:| ------:|
| 64 MiB  | 2    | 512 KiB | 1    | 7      |
| 128 MiB | 2    | 2 MiB   | 2    | 7      |
| 256 MiB | 4    | 2 MiB | 3    | 7      |
| desktop | 80   | 2 MiB   | 3    | 7      |

桌面档面向 macOS 和 Linux。64、128、256 MiB 档超高清连接上限分别为 1、1、2，实际承载能力取决于 CPU、节目码率和网络负载。其他 OpenWrt 目标可按需手动构建，例如 `MEMORY_PROFILE=128 tools/openwrt.sh filogic`。

Git 保存源码、脚本、文档、许可和子模块引用。本机的成品和校验清单由构建生成，保留在 `dist/`。再次编译时，工具会生成临时 `build/` 目录。

<!-- file-inventory:end -->
