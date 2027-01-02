# 天津联通 IPTV 网关

想看天津卫视正在播的节目，直接选台。错过了昨晚的新闻，翻到昨天的节目单，点开就能回看。把网关装在家里常开的电脑或路由器上，电视、手机用支持 M3U 和回看的播放器订阅即可。

**v1.3.0**　[下载安装包](https://github.com/haoshuhu/iptv-gateway/releases/tag/v1.3.0) · [查看本版源码](https://github.com/haoshuhu/iptv-gateway/tree/v1.3.0) · [技术文档详细目录](docs/IPTV-TECH-SHARE.md#详细目录) · [直播与回看故障排查](docs/IPTV-TECH-SHARE.md#第四部分-直播与回看故障排查) · [每个文件的用途](docs/IPTV-TECH-SHARE.md#第五部分-工程文件与编译产物)

[已经在用 v1.2.8？查看升级步骤](#从-v128-升级到-v130) · [第一次安装？从快速上手开始](#快速上手)

## 先看家里能不能用

已在天津联通中兴平台验证，网关可以替代机顶盒完成鉴权、直播和回看。家里要开通 IPTV，运行网关的设备要能访问联通 IPTV 专网、收到直播组播。**能上网不一定能收电视。** 华为平台的机顶盒尚未测试，不能据此推断鉴权方式相同。

**免责声明**　本项目仅供本户获授权的用户学习和验证。请遵守运营商协议，勿对外转播、商用或使用他人资料。软件按现状提供，不保证所有设备和线路都能使用。

## 快速上手

### 1. 下载安装包，或自己编译

- **Mac** 用 M 系列芯片选 `macos-arm64`，Intel 选 `macos-amd64`。**Linux** 按处理器选 `linux-arm64` 或 `linux-amd64`。
- **OpenWrt** 的 K2P B1 用 128 MiB 档静态包，小米路由 mini 用 64 MiB 档 IPK。请直接按[路由器安装步骤](docs/IPTV-TECH-SHARE.md#79-openwrt-路由器)操作。选包先看芯片和系统，内存档影响默认配置和节目单缓存。K2P 兼做主路由时建议先开一路。

想自己编译，直接看[各平台的编译命令](#从源码编译)。Mac 和 Linux 用户在解压目录或编译出的成品目录打开终端，应该能看到 `bin`。里面的两个程序要放在一起。

```sh
./bin/iptv-gateway --version
./bin/iptv-gateway init
```

### 2. 填好本户资料

Mac 和 Linux 默认用 `~/.config/iptv-gateway/`，OpenWrt 用 `/etc/iptv-gateway/`。如果启动命令带 `-C`，就改它指定的目录。再次执行 `init` 会补齐缺少的文件，保留已填的内容。

- **`user.conf`** 填本户机顶盒的十一项资料。已有本户授权机顶盒的首次鉴权抓包，可以用 [iptv-provision 抓包配置工具](https://github.com/haoshuhu/iptv-provision) 在本机生成这份文件。手动填写时对照[虚构示例](config/user.conf.example)和[每一项的用途](docs/IPTV-TECH-SHARE.md#36-用户到底要填哪些资料这些资料在哪一步使用)。初次生成的值为空，示例不能登录。
- **`defaults.conf`** 管家庭地址、端口、播放路数和外部访问地址。只在本机或家里看，保留 `public_base4=` 和 `public_base6=` 两行为空。详见[配置逐项说明](docs/IPTV-TECH-SHARE.md#八两份配置逐项对照)。
- **`viewer.token`** 是网关自动生成的播放器访问令牌。新安装默认双栈本机 HTTP 免令牌。开放监听前请设置 `access4` 和 `access6`。请把带令牌的链接也当作密码保管。

一份配置只给一户、一台获授权的机顶盒用。`user_id`、`stbid`、`des_key` 要配套，型号、完整 User-Agent 和其余字段也要照本机资料填写。换机请重新核对全部资料。不要试探其他账号。`des_key` 是业务密码，目录权限用 `0700`，私有文件用 `0600`，不要上传、转发或截图。

### 3. 启动，先在电脑上看

```sh
./bin/iptv-gateway check
./bin/iptv-gateway start
./bin/iptv-gateway status
```

`check` 只检查本机配置。`start` 返回时可能还在登录。**首次登录和回看取址校验通过后，播放端口才会打开。** 等 `auth` 显示 `ready`、`channels` 大于零，再把下面的地址填进播放器的订阅栏。

```text
http://127.0.0.1:31090/playlist.m3u
```

节目单和台标地址已写在订阅里。先试直播，再等 `catchup` 大于零后刷新订阅，选一档已经播完的节目试回看。

### 4. 让客厅电视也能看

假设家里的子网掩码是 `255.255.255.0`。先执行 `./bin/iptv-gateway stop`，在 `defaults.conf` 中设置 `access4=lan`，再修改下面两行。示例里电脑的地址尾号是 200，按你家的实际地址填。

```ini
# 示例，下面两行替换原有配置
host4=192.168.18.200
lan=192.168.18.0/24
```

重新执行 `check` 和 `start`。电视用 `http://192.168.18.200:31090/playlist.m3u`，电脑仍能用 `127.0.0.1`。已经交给系统托管的网关，请用[对应的服务命令](docs/IPTV-TECH-SHARE.md#77-配置完成后怎么管理)停启。`refresh` 只安排更新频道表和节目单。网关默认每 6 小时核对平台在播名单。已下架频道仍出现在电视上时，请刷新播放器的订阅和节目单。

## 从 v1.2.8 升级到 v1.3.0

**想继续用原来的播放地址和令牌？保留旧配置，更新程序就行。** 不用重新填写机顶盒资料，也不用给配置文件补上新参数。

1. **备份配置目录。** Mac 和 Linux 默认在 `~/.config/iptv-gateway/`，OpenWrt 在 `/etc/iptv-gateway/`。如果启动时用过 `-C`，请备份它指定的目录。保留里面的 `user.conf`（账号资料）、`defaults.conf`（网络和播放设置）和 `viewer.token`（播放器令牌）。
2. **停服务，更新两个程序。** 从同一个 v1.3.0 安装包更新 `iptv-gateway` 和 `rtp2httpd`。不要用新版示例覆盖旧配置。使用系统服务的用户请按[服务管理说明](docs/IPTV-TECH-SHARE.md#77-配置完成后怎么管理)操作，OpenWrt 用户请按[路由器升级步骤](docs/IPTV-TECH-SHARE.md#79-openwrt-路由器)操作。
3. **检查并启动。** 执行 `iptv-gateway check`，通过后按原方式启动。用 `iptv-gateway status` 确认 `auth` 为 `ready`、`channels` 大于零，再在播放器里刷新原来的订阅和节目单。

### 以前能看的设备，升级后还需要令牌吗？

沿用 v1.2.8 的 `defaults.conf` 时，访问规则不变。可以按下表核对，最后一列仅供想手动设置的用户参考。

| 原来的访问方式 | 升级后谁能看 | 对应的新版设置 |
| --- | --- | --- |
| IPv4，`public_base4` 留空 | 本机和 `lan` 指定的家庭网段免令牌，其他来源不能访问 | `access4=lan` |
| IPv4，填了 `public_base4` | 仍限本机和家庭网段，访问时还要带令牌 | `access4=lan_token` |
| IPv6 | 所有能连到 IPv6 端口的设备都要带令牌 | `access6=token` |

**全新安装**默认只允许本机通过 IPv4 和 IPv6 免令牌访问。要让家里和外面的设备都能看，或想让内网免令牌、外网带令牌，请先看[公网访问、域名和端口转发](#公网访问域名和端口转发)。

## 公网访问、域名和端口转发

IPv4 和 IPv6 独立设置。新配置的 `access4=open` 和 `access6=open` 允许任何能连到相应端口的设备免令牌播放。改为 `token` 就要求令牌。两项外部地址均支持 HTTP 和 HTTPS，填写地址不会自动开启授权或 TLS。

**内网直连、外网带令牌**可用 `access4=wan_token`，将 `lan` 设为真实家庭网段，`public_base4` 填手机访问的完整入口，例如 `http://tv.example.org:45190`。端口转发须保留来源 IP。[同一端口的配置示例](docs/IPTV-TECH-SHARE.md#7105-家里和外面一起用)

HTTP 传输的令牌可被链路上的人读取。出门看电视，优先用家庭 VPN。如果已配置 HTTPS 反向代理，在网关实际使用的 **`defaults.conf`** 里填写播放器访问的外部地址。网关用它生成订阅里的播放、节目单和台标链接。

代理会改变网关看到的来源地址。代理到 IPv4 时设 `access4=token`，代理到 IPv6 时设 `access6=token`，并阻止代理访问诊断页。下面两个例子任选一个，台标用 `logo_mode=cache`。

| 代理转发到 | 在 `defaults.conf` 里填写 |
| --- | --- |
| IPv4 入口，例如 `127.0.0.1:31090` | `public_base4=https://tv.example.org:35443` |
| IPv6 入口，例如 `[::1]:31096` | `public_base6=https://tv.example.org:35443` |

把域名和外部端口换成自己的。配置值只写到域名或端口，末尾不加 `/`。检查配置并重启网关后，播放器订阅地址才加上路径和令牌，例如 `https://tv.example.org:35443/playlist.m3u?token=YOUR_TOKEN`。[地址格式和长度限制](docs/IPTV-TECH-SHARE.md#82-外部访问地址怎么填最长能写多少)

[本机、局域网、公网 IP 和域名的完整示例](docs/IPTV-TECH-SHARE.md#710-电脑上能看换成客厅电视或外面的手机地址怎么填) · [IPv6 地址怎么选](docs/IPTV-TECH-SHARE.md#7106-ipv6-地址这么长后半截还要再写一次吗)

## 从源码编译

先取 v1.3.0 和它配套的两个子模块。已有源码时，在仓库根目录执行 `git submodule update --init --recursive` 即可补齐依赖。

```sh
git clone --branch v1.3.0 --recurse-submodules https://github.com/haoshuhu/iptv-gateway.git
cd iptv-gateway
```

**Mac 和 Linux 本机编译**　准备 Git、C11 编译器、CMake 3.20+、Make、patch、Python 3.10+ 和 OpenSSL 命令行。M 系列、Intel、Linux ARM64 和 x86-64 都可以用同一条命令。测试通过后进入 [`dist` 下对应的目录](docs/IPTV-TECH-SHARE.md#115-成品目录与内存档)，回到[第一步](#1-下载安装包或自己编译)执行 `init`。

```sh
JOBS=2 tools/build.sh
```

**用 Docker 编译 Linux 或 OpenWrt**　按目标选一组。两款路由器共用第一组的编译镜像。

```sh
# Linux x86-64 或 OpenWrt，先建镜像，再选下面一条编译命令
docker build --platform linux/amd64 -t iptv-builder:amd64 -f tools/Builder.Dockerfile tools
tools/linux.sh amd64                         # Linux x86-64
MEMORY_PROFILE=128 tools/openwrt.sh k2pb1   # K2P B1，保留压缩节目单缓存
MEMORY_PROFILE=64 tools/openwrt.sh mt7620   # 小米路由 mini，节省内存

# Linux ARM64
docker build --platform linux/arm64 -t iptv-builder:arm64 -f tools/Builder.Dockerfile tools
tools/linux.sh arm64
```

`JOBS=2` 只管编译时同时做几件事。想让家里的电视最多同时看两路，改设备上 `defaults.conf` 里的 `clients=2`，重启即可。K2P 兼做主路由或小米 mini 初次试用，建议从 `clients=1`、`workers=1` 开始。K2P 另有 `tools/openwrt.sh --aggressive k2pb1` 供对比，模拟测试中的收益随码率变化，日常先用常规包。

[在 M 系列 Mac 上编 Intel 版](docs/IPTV-TECH-SHARE.md#72-用-m-系列-mac-编译-intel-版) · [其他 OpenWrt 芯片](docs/IPTV-TECH-SHARE.md#73-用-docker-编译-linux-和-openwrt) · [哪些优化需要重新编译](docs/IPTV-TECH-SHARE.md#74-改配置还是重新编译) · [各平台的配置示例](docs/IPTV-TECH-SHARE.md#75-家里只看一两台电视配置怎么调) · [设置自动启动](docs/IPTV-TECH-SHARE.md#77-配置完成后怎么管理)

## 播不出来，先看哪里？

- **连订阅都打不开**　在解压目录执行 `./bin/iptv-gateway status`，OpenWrt 上执行 `iptv-gateway status`。打开输出里的 `diagnostics_url`。首次登录失败时，这个地址使用临时端口。看到 `70116206`「您的用户帐号或密码不正确」，请核对 `user.conf` 中的 `user_id` 和 `des_key`。[鉴权报错对照表](docs/IPTV-TECH-SHARE.md#362-诊断页上的鉴权错误怎么看)
- **有台名，点进去没画面**　在网关电脑打开 `http://127.0.0.1:31090/diagnostics`，端口换成自己的 `port4`。默认仅允许本机查看。路由器可在 `defaults.conf` 设 `diagnostics=lan`，重启后用家庭网段内的设备访问 `http://网关内网IPv4:端口/diagnostics`。`diagnostics=off` 关闭页面。[路由器怎么查、503 怎么看](docs/IPTV-TECH-SHARE.md#94-换台卡住时怎么查播放记录)
- **直播正常，回看不见了**　核对 `auth`、`archive_status` 和 `catchup`，等回看目录恢复后重新加载订阅。[一个台为什么有回看标记](docs/IPTV-TECH-SHARE.md#41-一个台为什么有回看标记)
