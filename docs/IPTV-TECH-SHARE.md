# 从零看懂天津联通 IPTV，按一下遥控器，电视背后发生了什么？

[返回项目 README](../README.md)

**适用范围与免责声明**

在已验证的天津联通中兴平台环境中，网关可以替代机顶盒完成 IPTV 鉴权、直播和回看。华为平台的机顶盒尚未测试，认证方式是否一致、能否正常使用均待验证。

本项目仅供获授权的用户学习和技术验证。使用前请确认线路、账号和设备都在授权范围内，并遵守运营商的服务协议。软件按现状提供，项目不对兼容性或服务可用性作保证。

假如你今天刚办完天津联通宽带，顺便开通了 IPTV，也就是我们常说的“宽带电视”。

装维师傅在客厅接好光猫和机顶盒，打开电视，递给你一个遥控器。你随手试了试。

- 点一下“天津卫视”，电视里正在播什么，你就看到什么。
- 按一下“节目单”，屏幕上列出了今天从早到晚的节目。
- 往前翻一天，找到昨晚没看完的新闻，按“确定”，新闻又从头开始播了。

到这里，一切都很平常。

你低头看了看电视柜上的小盒子，忽然想到一个问题。

> 我家这台智能电视，自己就能上网、装应用、放视频。为什么看联通电视，还得接个机顶盒？如果想把这几件事放到电视里的软件上来做，到底要搬走什么？

**先说结论。** 电视会放视频，只解决了最后一步。电视还得知道这户人家开通了什么、天津卫视在哪里、昨晚那条新闻几点开始，以及找谁要这半个小时的画面。这些事，以前大多是机顶盒里的软件替你做了。

这篇文章就顺着你刚才按遥控器的顺序，一件一件拆开看。

| 你想弄明白什么？             | 从哪儿看起                                |
| -------------------- | ------------------------------------ |
| 平时没留意，机顶盒替我干了这么多事？   | [第一部分 · 看三分钟电视](#第一部分-科普跟着新用户看三分钟电视) |
| 同一个台，为什么能直播，回看却有时不行？ | [第二部分 · 拆开看原理](#第二部分-原理拆开刚才那几次按键)    |
| 这套软件放在哪儿？家里的路由器带得动吗？ | [第三部分 · 动手搭一套](#第三部分-落地实践)           |
| 现在做到哪一步了？还有哪些项目需要测？  | [第四部分 · 看实测结果](#第四部分-实际测到了什么)        |
| 工程有哪些文件，各平台用哪个安装包？   | [第五部分 · 文件清单](#第五部分-工程文件与编译产物)       |

## 第一部分 科普，跟着新用户看三分钟电视

### 1. 开机，为什么没填账号就能看？

你第一次打开电视里的视频应用，常常要掏出手机扫码登录。换成机顶盒，插好线，等一会儿就能看。那它登录了吗？

**登录了。只不过有人替你办了。**

开通业务后，平台有这户人家的业务记录。机顶盒开机时会和平台打个招呼，平台核实这次使用的资格。这个过程，技术人员管它叫**鉴权**。

打个比方，你办了一张年卡。年卡说明你有资格进场，今天来到门口，工作人员核实后再给你一张临时通行证。有了这张通行证，接下来办事就方便了。通行证有有效期，到期前后还得再确认一下。

放到电视上，你看到的可能只是开机时转了几秒钟的圈。背后，终端正在跟平台确认这件事。以后文中再说“通行证”，都指平台认可的这次使用资格。

### 2. 点开天津卫视，画面是从哪儿来的？

先想一个问题。你在客厅看天津卫视，楼上的邻居也看天津卫视。两家人看的都是同一场晚会，平台有必要从头到尾，给每家单独发一份吗？

直播有个很巧的办法。平台把这一套节目送进网络，走到需要分给不同观众的地方，再由网络设备分发。你想看哪套节目，终端就去接收哪一路。这叫**组播**。

可以把它想成听广播。你把收音机调到一个台，就从人家正在播的地方开始听。你晚上七点十分打开电视，七点开始的新闻已经播了十分钟，不会因为你刚打开，主持人就重新说一遍开场白。

那么，遥控器上按的是“天津卫视”，终端怎么知道该接哪一路？它手里先得有一张**频道表**。上面把频道名字和取视频的位置对了起来。换台，就是照着这张表，换一路节目接收。

### 3. 按下节目单，为什么能看到明天的节目预告？

电视能显示“明天晚上七点播新闻”，总不能说明明天的新闻已经录好了吧？

这里其实有两张表。

| 你在屏幕上想找什么      | 终端查哪张表                    |
| -------------- | ------------------------- |
| 天津卫视在哪儿？我想打开它  | 频道表，告诉终端有哪些台、到哪里取画面       |
| 天津卫视昨晚七点播的是什么？ | 节目单，告诉终端哪个台、哪一天、几点到几点播了什么 |

技术人员常把第一张表叫 **M3U 播放列表**，把第二张叫 **EPG 电子节目指南**。频道名字旁边那张小图叫**台标**，它是单独取回来的一张图片。

所以，电视上有时能看到台名和节目预告，点进去却没画面。此时我们已经知道，播放器手里至少有这两张表，可能是上一次保存下来的。下一步该查的是视频能不能送到电视上。

### 4. 翻到昨天，新闻怎么又能从头播了？

假设现在是周二晚上八点。你点进天津卫视，看到的是周二晚上的直播。你又往前翻了一天，点了周一晚七点的新闻。

两次点的都是天津卫视，区别在哪儿？

- 第一次，你说的是“**我想看天津卫视现在播的节目**”。
- 第二次，你说的是“**我想看天津卫视周一晚上七点到七点半这一段**”。

广播没法往回调。第二次，终端得先从节目单里找出起止时间，再带着通行证，去问平台能不能提供那一段。平台允许，终端才有地方去取这半小时的视频。这就是**回看**。

这也解释了为什么家里的路由器没插硬盘，却能回看好几天的节目。视频由平台提供。家里的设备只需要记住节目排期，等你点了再去取。

还有一个容易忽略的地方。节目单上有这条新闻，说明这段时间有过安排。频道旁边有回看标志，说明这个台有回看入口。至于周一的这条新闻能不能从头看到尾，还得真点进去试一试。

### 5. 这些事交给软件来做，电视柜上能少一个盒子吗？

先把过去那个盒子做的事摊开。

| 用户做的事     | 原来机顶盒在忙什么         | 这个项目里由谁来做               |
| --------- | ----------------- | ----------------------- |
| 打开电视      | 向平台确认本户资格，维护通行证   | 网关软件与联通IPTV业务平台配合       |
| 找台、看预告    | 对齐频道号、台标和节目时间     | 网关整理资料，提供标准接口，电视播放器负责显示 |
| 点直播       | 找到对应的一路广播，接收画面    | 网关收流，播放器解码并显示           |
| 点回看       | 查时间、确认能不能看、取那一段视频 | 播放器告诉网关选了哪一段，网关向平台请求    |
| 按暂停、快进、换台 | 响应遥控器，控制播放器       | 需要用户在电视播放器上逐项验证         |

我们把中间负责联系平台、整理节目和接收视频的这套软件叫**网关**。它可以先跑在一台常开的电脑或路由器上。电视和手机里的播放器只需要向网关要频道表和视频。

**拿掉一个盒子，原来由它做的事一件也不能漏。** 这个工程已经把网关这一段串了起来。电视应用好不好用、按键灵不灵、换台快不快、4K 画面卡不卡，还需要用户在电视播放器上逐项验证。

如果只想知道这次做的是什么，读到这里就可以了。想知道为什么有时能直播却不能回看，接着看第二部分。想看实际测了多少路、还缺哪几项，直接看[第四部分](#第四部分-实际测到了什么)。

---

## 第二部分 原理，拆开刚才那几次按键

### 一、家里能上网，怎么还看不了电视？

家里有一根光纤接进光猫。平时上网和看 IPTV 都可能经过这台光猫，但去的地方不同。打开网页走的是普通互联网，看天津联通的直播、查节目、取台标，还需要能到达本户开通的 IPTV 业务网络。

就像一条路能开到商场，不代表这条路也通到电视台。联调时，先分别确认业务平台能否联系上、节目单能否取到、直播组播能否收到。三件事能分别检查，出了问题就不用从头猜。

```text
以前    联通平台 → 机顶盒接收和播放 → 电视显示
现在    联通平台 → 网关接收并整理 → 电视里的播放器解码和显示
```

从用户按键的方向看，电视先告诉网关“我要看哪一个台”。从视频传输的方向看，画面才是从平台一路送到电视。下面这张表，把两个方向分开看。

| 电视发出去的请求   | 网关送回来的内容       |
| ---------- | -------------- |
| 有哪些台？      | 一份频道表          |
| 昨晚七点播了什么？  | 节目名称和起止时间      |
| 给我看看这个台的图标 | 图片，或让电视直接取图的地址 |
| 现在看天津卫视    | 持续到达的视频数据      |
| 看昨天的晚间新闻   | 平台允许提供的那段视频    |

### 二、电视和网关怎么说话？

电视向网关要东西，用的是浏览网页也会用到的 HTTP。后台接收直播和回看可能用不同协议。网关把两边衔接起来，所以电视不必知道运营商内部每一路视频怎么接收。

网关内部有两个程序。`iptv-gateway` 管业务，决定请求该去哪里。`rtp2httpd` 专门收媒体数据。两者通过本机的 `media.sock` 通信。管理员查看状态和停止程序则通过 `ctl.sock`。可以把这两条内部通信通道理解成同一栋楼里的两部分机，用户不用知道分机号码。

播放器只看到两个网络入口，分别给 IPv4 和 IPv6 使用。即便电视用 IPv6 连进来，网关接收直播的一侧仍可以是 IPv4。测试报告中的“双栈”指播放器到网关的这段路。

对应代码见 [media.c · start_media L11–38](../src/stream/media.c#L11-L38) · [server.c · listener L166–195](../src/gateway/server.c#L166-L195) · [server.c · control L196–211](../src/gateway/server.c#L196-L211) · [transport.c · open_source L40–151](../src/stream/transport.c#L40-L151)。

#### 为什么有的资料写在程序里，有的要留在家里？

想想刚才那张频道表。天津卫视对应哪一路，是这套天津平台共用的资料。家里网关的地址和本户的业务资料，却是各家自己的事。程序把它们分开存放。

| 资料       | 由谁维护                                                     | 搬家时怎么处理                  |
| -------- | -------------------------------------------------------- | ------------------------ |
| 天津平台固定资料 | `src/platform/tianjin.c` 的只读 `platform` 和 `stations.inc` | 随版本一起带走。平台调整后由维护者统一更新    |
| 应用设置     | `defaults.conf`                                          | 按新设备的内存、家庭地址、端口和使用方式重设   |
| 本户业务资料   | `user.conf`                                              | 由项目授权人员在新设备独立配置，不复制原家庭资料 |
| 播放器访问凭据  | `viewer.token`                                           | 新设备初始化生成，重新分发给本户播放器      |
| 临时数据     | 频道快照、压缩节目表、台标、当前会话                                       | 可重新生成。运行目录和日志留在原设备       |

比如电视正在下载频道表，后台刚好更新了一遍。下载到一半，前面的台会不会突然换了顺序？程序会先把原来那份传完。下次电视要新表时，再把更新好的那份交给它。

**对照代码看这个细节。** 主程序把生效配置保存在全局 `cfg`，用 `state` 记录服务状态，当前频道目录由 `catalog` 指向。读取目录时先增加引用计数，使用完再释放。这样更新频道时，正在生成的列表仍能读完原来的目录。专网节目单、图片及字段名集中在平台模块。认证与回看另有各自的业务模块，平台变更时也需检查这两处。

对应代码见 [src/common/common.c L1–6](../src/common/common.c#L1-L6) · [src/gw.h L63–103](../src/gw.h#L63-L103) · [src/platform/tianjin.c L6–23](../src/platform/tianjin.c#L6-L23) · [src/platform/stations.inc L1–119](../src/platform/stations.inc#L1-L119) · [catalog.c · catalog_acquire L63–70](../src/channel/catalog.c#L63-L70) · [catalog.c · catalog_release L82–90](../src/channel/catalog.c#L82-L90)。

### 三、网关和平台怎么说话？

#### 鉴权流程（挑战 → DES → JSESSIONID）

目标：让网关主机**代替这台已授权机顶盒**，向平台换一个新的 `JSESSIONID`，之后就能用这个会话去要回看。

> 类比：你要借书，得先证明"你就是这本书的合法读者"。平台要两样东西：**会员卡**（JSESSIONID）和**一次性签名**（Authenticator）。签名是根据每次开机之后,向服务器请求挑战之后拿到的,算出来的一个值,用来让服务器确认自己是授权用户,签名每次开机都会现算一次,有点像是图书馆门禁,你站在门禁机前,请求人脸认证(challenge),机器用带特殊水印(EncryToken)的照相机拍照并回传照片(Authenticator),确认本人之后打开门禁,同时给你一张会员卡JSESSIONID,会员卡有效期长达好几天.用这个会员卡,在有效期内可以任意取书.

#### 3.1 第一步，向平台要"挑战"（challenge）

机顶盒先向 **Portal 服务器**要一个随机挑战码：

```http
GET http://61.240.8.81:8082/iptvepg/platform/getencrypttoken.jsp
    ?UserID=000000000000&Action=Login&TerminalFlag=1&TerminalOsType=0
    &STBID=CC0000000000000000000000000000AB&stbtype=<型号>
User-Agent: <抓包得到的机顶盒 UA>
```

> 平台会校验 `User-Agent`，型号也随请求上报。两者随设备和固件变化，不是所有机顶盒通用的常量；本版本不再把它们写死在程序里，而是用抓包工具写入 `user.conf` 的 `stbtype` 和 `stb_ua`。

平台返回一段 HTML，里面 JS 长这样：

```js
GetAuthInfo('@@00000002<时间戳><序列>')
```

这串 `@@00000002...` 就是**挑战**（EncryToken）。它是随机的，每次登录不一样。

> **这一步在干嘛**：平台说"证明你是机顶盒，先算个签名给我看"。

对应代码见 [auth.c · try_auth_dynamic L820–902](../src/archive/auth.c#L820-L902)。

#### 3.2 第二步，本地计算"签名"（Authenticator）—— 核心加密

机顶盒用本地中间件 `Authentication.CTCGetAuthInfo` / `CUGetAuthInfo` 把挑战算成一个 **256 个十六进制字符（=128 字节）** 的签名。我们已经把这个算法**完整反推出来并逐字节验证**：

```text
算法：单 DES（DES-ECB），PKCS#7 填充，输出大写十六进制

payload = Random \$ EncryToken \$ UserID \$ STBID \$ lan_ip \$ MAC   \$  \$ CTC
          │        │            │        │        │       │     │    │
          │        │            │        │        │       │     │    └ 固定后缀 "CTC"
          │        │            │        │        │       │     └ 两个 \$ 之间的"保留"字段为空
          │        │            │        │        │       └ MAC 带冒号，如 00:11:22:33:44:55
          │        │            │        │        └ 机顶盒的 LAN IP（注意：不是 auth.jsp 里的 StbIP）
          │        │            │        └ STBID（32 位十六进制）
          │        │            └ UserID（12 位数字）
          │        └ 挑战串（@@00000002…）
          └ 8 位十进制随机数（机顶盒每次开机随机生成，开头不为0的任意 8 位都行）

密钥 key = 8 位 ASCII 数字 = 运营商分配给这个账号的 IPTV 业务密码
```

Python 参考实现（PyCryptodome）：

```python
from Crypto.Cipher import DES
import random

def mac_colon(mac):
    m = "".join(c for c in mac.upper() if c in "0123456789ABCDEF")
    return ":".join(m[i:i+2] for i in range(0, len(m), 2))

def compute_authenticator(challenge, user_id, stbid, lan_ip, mac,
                          key="00000000", rnd=None):
    if rnd is None:
        rnd = f"{random.randint(10000000, 99999999)}"
    else:
        rnd = f"{int(rnd):08d}"
    payload = "$".join((rnd, challenge, user_id, stbid, lan_ip,
                        mac_colon(mac), "", "CTC")).encode("ascii")
    pad = 8 - len(payload) % 8
    payload += bytes([pad]) * pad
    return DES.new(key.encode("ascii"), DES.MODE_ECB).encrypt(payload).hex().upper()

# 示例（全部是假数据）
auth = compute_authenticator(
    challenge="@@000000020261204120000123456789",  # 从 getencrypttoken 拿到的挑战（32 字符）
    user_id="000000000000",
    stbid="CC0000000000000000000000000000AB",
    lan_ip="192.168.18.10",
    mac="001122334455",
    key="13572468",                           # 完整算例的虚构业务密码
    rnd=12345678,                             # 固定随机数，便于复算
)
print(auth)   # 256 个大写十六进制字符
```

**完整算例（全部为假数据，格式与真实一致）**

平台提供的一个值和机顶盒随机生成的一个值,这两个值都参与签名运算

| 运行时输入           | 本次算例的值                                                                                              |
| --------------- | --------------------------------------------------------------------------------------------------- |
| 平台挑战 EncryToken | `@@000000020261204120000123456789`，由 `@@00000002`、`0`、时间 `261204120000` 和序列 `123456789` 拼成，共 32 个字符 |
| 8 位随机数          | `12345678`                                                                                          |

用户信息相关的 11 个值与注释、[user.conf.example](../config/user.conf.example) 同步。其中用户编号、机顶盒编号、机顶盒局域网 IPv4、机顶盒网卡地址和业务密钥共 5 项参与签名运算；其余 6 项明文发送或放进请求头。

<!-- user-example:start -->

```ini
# 天津联通 IPTV · 与技术说明第 3.2 节的完整算例一致，以下全部为假数据。
# init 生成的本户 user.conf 保留注释，十一项值均为空。
# 根据本户获授权的机顶盒首次鉴权抓包填写十一项资料，或用 iptv-provision 生成。
# 请只在本机保存，目录权限 0700，文件权限 0600，切勿上传。

# 【用户编号】 机顶盒业务账号编号。算例为 12 位数字 000000000000。
# 开销：仅保存一个定长字符串，运行时不写闪存。
user_id=000000000000

# 【机顶盒编号】 32 位十六进制设备编号。算例为 CC0000000000000000000000000000AB。
# 开销：仅保存一个定长字符串，运行时不写闪存。
stbid=CC0000000000000000000000000000AB

# 【机顶盒型号】 取挑战和门户激活请求中上报的机型原值。按首次鉴权抓包填写，不参与加密签名；换机后必须与 UA 一起重新生成。示例为 DEMO-BOX 47。
# 开销：仅保存一个定长字符串，运行时不写闪存。
stbtype=DEMO-BOX 47

# 【机顶盒 User-Agent】 取挑战、登录、回看和媒体请求使用的完整 UA。按首次鉴权抓包原样填写，不参与加密签名。示例为 ExampleTV/1.0 (Linux; Android 7.1; DEMO-BOX 47 Build/EXAMPLE) ExampleBrowser/1.0。
# 开销：仅保存一个定长字符串，运行时随 HTTP 头和临时媒体配置使用。
stb_ua=ExampleTV/1.0 (Linux; Android 7.1; DEMO-BOX 47 Build/EXAMPLE) ExampleBrowser/1.0

# 【机顶盒局域网 IPv4】 算例为 192.168.18.10。这里填机顶盒自己的地址，网关电脑的地址另填 host4。
# 开销：仅保存一个定长字符串，不修改系统网络。
lan_ip=192.168.18.10

# 【机顶盒网卡地址】 12 位十六进制，可带冒号或短横线。算例为 001122334455，程序组装签名原文时转为 00:11:22:33:44:55。
# 开销：仅保存一个定长字符串，运行时不写闪存。
mac=001122334455

# 【机顶盒业务 IPv4】 不参与加密签名。按抓包中登录表单的 StbIP 如实填写，不要用 lan_ip 或网关电脑地址代替。198.51.100.47 仅为虚构示例，不是家庭 192.168.18.x 地址。
# 开销：仅保存一个定长字符串，不修改设备网卡或系统路由。
stb_ip=198.51.100.47

# 【业务终端编号】 不参与加密签名。按抓包中登录请求地址的 serterminalno 如实填写。示例 105 仅作演示，不保证各型号相同。
# 开销：仅保存一个定长字符串，运行时不写闪存。
serterminalno=105

# 【业务入口 IPv4】 不参与加密签名。按抓包中登录请求地址的 easip 如实填写。203.0.113.86 仅为虚构示例，不是家庭局域网地址。
# 开销：仅保存一个定长字符串，不修改设备网卡或系统路由。
easip=203.0.113.86

# 【业务网络编号】 不参与加密签名。按抓包中登录请求地址的 networkid 如实填写。示例 1207，不要照抄。
# 开销：仅保存一个定长字符串，运行时不写闪存。
networkid=1207

# 【业务密钥】 用于本地计算 Authenticator，填写本户获授权的 8 字节业务密钥。算例为 8 位数字 13572468。
# 开销：保存一个定长字符串，运行时不写闪存。不要上传真实密钥。
des_key=13572468
```

<!-- user-example:end -->



**第 1 步：拼明文 payload**（`$` 分隔，末尾 `$$CTC`）：

```text
12345678$@@000000020261204120000123456789$000000000000$CC0000000000000000000000000000AB$192.168.18.10$00:11:22:33:44:55$$CTC
```

**第 2 步：PKCS7 填充**（明文 124 字节，补 4 个 `0x04` 到 128 字节，即 8 的倍数）：

```text
313233343536373824404030303030303030323032363132303431323030303031323334353637383924303030303030303030303030244343303030303030303030303030303030303030303030303030303030304142243139322e3136382e31382e31302430303a31313a32323a33333a34343a3535242443544304040404
```

**第 3 步：DES-ECB 加密，输出大写十六进制**（256 字符 = 128 字节，就是提交给 `auth.jsp` 的 `Authenticator`）：

```text
4DD39B1A2C1BFD89F47ED0F9F2968700B035A8C6BA8E689E980DA628BC18D0554DD39B1A2C1BFD89D88E10D7547E44CACE57A6D69559982A48D31F6D294E7A0AA7FC1588F9D36BA4A7FC1588F9D36BA4D96E5C4DB875C61AD25438C7F3CFD203EF177F27301D2B22D6B3DFD4949D8B28D7F947EE1DC9BAA54E5CCAD5608DC99A
```

> 上例可直接用前面的 Python 脚本复算验证；把输入换成**你自己的真实值**，算出来的就是你要提交的 Authenticator。

> **这一步在干嘛**：机顶盒本地把"挑战 + 自己的身份 + 密码"用 DES 加密成签名。平台收到后用同样规则验算，对得上就认你是正版机顶盒。**密码就是密钥**，所以这套东西不能外泄。

对应代码见 [auth.c · try_auth_dynamic L820–902](../src/archive/auth.c#L820-L902)。

##### 3.2.1 怎么从抓包拿到密钥？（先纠正一个常见误解）

**DES 是可逆的，但"逆"必须要有密钥，而密钥就是你要找的密码本身——所以不能"直接逆运算"得到密码，只能暴力枚举密钥空间。**

先看抓包能拿到什么：

| 东西                                    | 在抓包里是明文还是密文                  |
| ------------------------------------- | ---------------------------- |
| 挑战 EncryToken                         | **明文**（getencrypttoken 响应）   |
| UserID / STBID / MAC / lan_ip / StbIP | **明文**（auth.jsp / Portal 请求） |
| JSESSIONID / UserToken                | **明文**（响应头/体）                |
| Authenticator                         | **密文**（256 hex）              |
| 8 位随机数                                | 密文里的第 0 块（有密钥才能解出）           |
| **业务密码（DES key）**                     | **不在任何明文里，它就是密钥**            |

所以"各个字段的真实值"里，**绝大部分直接就是明文，抄下来即可**；真正需要"反推"的只有**业务密码**这一个。

**为什么能暴力破：** 密码是 8 位数字（10^8 = 1 亿种），而且 payload 第 2 个 8 字节块是**固定已知明文** `\$@@00000`（因为挑战固定以 `@@00000002` 开头）。DES-ECB 每 8 字节独立加密，于是：

```text
对每个候选密码 key ∈ 00000000 .. 99999999：
    if DES_encrypt(key, "\$@@00000") == Authenticator 的第 2 个 8 字节块：
        key 就是业务密码
```

1 亿次单 DES 加密，多进程 + libcrypto 硬件加速，几分钟就能跑完。

**拿到密钥之后：**

2. 用 key 解密整个 Authenticator → 得到完整 payload（含那次的 8 位随机数），逐字段核对；
3. 以后每次拿到新挑战都能本地现算 Authenticator（动态鉴权），不必再抓包。

> 一句话：**"暴力反推" = 暴力枚举密钥（10^8），不是对密文做逆运算。** 没有密钥做不了逆运算，因为密钥就是目标密码本身。

##### 3.2.2 服务器端怎么知道密钥？是不是所有人密钥都一样？

**服务器怎么知道密钥**：密钥就是你的 **IPTV 业务密码**（办宽带电视时运营商给账号分配的 8 位密码）。它存在运营商的 IPTV 平台账号库里，按 `UserID`（IPTV 账号）索引；机顶盒里也存着同一个密码。服务器收到 `auth.jsp`（带 `UserID` + `Authenticator`）后，按 `UserID` 查库拿到密码，用它解密/验算 `Authenticator`，核对身份字段，通过就发 `JSESSIONID`。

**请求挑战时上报了什么**（`getencrypttoken.jsp` 的 URL 参数，抓包里可见）：

```http
GET .../getencrypttoken.jsp?UserID=<12位IPTV账号>&Action=Login&TerminalFlag=1
    &TerminalOsType=0&STBID=<32位设备号>&stbtype=<型号>
```

- `UserID`：**IPTV 账号**（关键，服务器据此查账号/密钥）
- `STBID`：设备号
- `stbtype`：机型，按本户机顶盒首次鉴权抓包填入 `user.conf`，网关会在取挑战和门户激活时上报
- `Action/TerminalFlag/TerminalOsType`：协议固定字段
- **没有明文密码**：密码只在本地当 DES 密钥用，从不上传。

#### 3.3 第三步，把签名交给 EPG 平台

机顶盒把签名 POST 给 **EPG 平台**（注意：挑战是 Portal 给的，签名验算是 EPG 平台做的）：

```http
POST http://10.2.36.20:33200/iptvepg/platform/auth.jsp
    ?easip=203.0.113.86&ipVersion=4&networkid=1207&serterminalno=105
Content-Type: application/x-www-form-urlencoded
User-Agent: <机顶盒 UA>
Referer: http://61.240.8.81:8082/iptvepg/platform/getencrypttoken.jsp?...

UserID=000000000000&Authenticator=<256个十六进制字符>&StbIP=198.51.100.47
```

平台验算通过后返回：

```http
HTTP/1.1 200 OK
Set-Cookie: JSESSIONID=0123456789ABCDEF0123456789ABCDEF; Path=/iptvepg; HttpOnly
X-Frame-UserToken: <EPG token>
X-Frame-SessionID: 0123456789ABCDEF0123456789ABCDEF
```

**这个 JSESSIONID 就是会员卡**，后面回看全靠它。

> **这一步在干嘛**：平台说"签名验过了，给你一张会员卡"。
>
> **安全观察**：该平台对挑战新鲜度的校验较宽松（实测同一份旧 `Authenticator` 在有效期内可重复使用）。这是平台侧的一个安全弱点，也说明**业务密码属于敏感信息、每户应保持独立**。本文仅作技术记录，不提供利用方法。

对应代码见 [auth.c · try_auth_dynamic L820–902](../src/archive/auth.c#L820-L902)。

#### 3.4 第四步，完成登录链（拿 EPG 会话）

拿到 JSESSIONID 后，机顶盒还要走一条固定链路，把 EPG 会话真正建起来（否则后面调回看接口会返回空）：

```text
1) GET  /iptvepg/frame1030/index.jsp                → 302 + 新 JSESSIONID（未认证）
2) GET  /iptvepg/platform/ssoresponse.jsp            → 返回 UserToken / TokenExpiredTime
3) GET  /iptvepg/function/setUserInfo.jsp            → 记录用户信息
4) GET  /iptvepg/function/index.jsp                  → 页面 onload 自动提交表单
5) POST /iptvepg/function/funcportalauth.jsp         → 建立 frame 会话
        form: UserToken, UserID, STBID（其余中间件字段可空）
6) GET  /iptvepg/frame1030/TVOD_URLS.jsp             → 回看可用（拿 playUrl）
```

> **这一步在干嘛**：会员卡只是"身份"，还要在 EPG 系统里"激活"一下，回看接口才认。第 5 步 `funcportalauth.jsp` 是关键，漏了它 TVOD 会返回 200 但空内容。

对应代码见 [auth.c · finish_login L715–818](../src/archive/auth.c#L715-L818)。

#### 3.5 会话（JSESSIONID）能活多久？怎么续？

JSESSIONID 像平台发给终端的临时通行证，不需要用户抄进配置。网关在后台每 6 小时检查会话，每 24 小时尝试更新。更新失败时保留仍有效的会话，按网络或平台拒绝的重试间隔再试。确认会话失效后重新登录。登录、维护会话和读取回看资格都在 `iptv-gateway` 内完成。

对应代码见 [auth.c · auth_worker L1001–1090](../src/archive/auth.c#L1001-L1090) · [auth.c · auth_start L1092–1121](../src/archive/auth.c#L1092-L1121) · [auth.c · auth_health L1209–1218](../src/archive/auth.c#L1209-L1218) · [server.c · wait_for_auth L249–267](../src/gateway/server.c#L249-L267)。

#### 3.6 用户到底要填哪些资料？这些资料在哪一步使用？

`user.conf` 有十一项。把它想成办业务时带来的资料袋：用户编号、机顶盒编号、局域网地址、网卡地址和业务密钥用来证明身份并制作封签；业务入口、终端编号、型号和 UA 告诉平台这次登录属于哪台设备和哪个业务。型号和 UA 不是所有用户通用的常量，必须和其余资料来自同一台已授权机顶盒的首次鉴权抓包。资料袋不是临时通行证，平台发回的挑战、程序生成的随机数，以及签名和会话都不需要填在这里。

| 配置项           | 用在什么地方                                      | 是否参与加密签名       |
| ------------- | ------------------------------------------- | -------------- |
| user_id       | 业务用户编号，用于挑战请求、签名原文和登录                       | 是，写入原文         |
| stbid         | 设备编号，用于挑战请求和签名原文                            | 是，写入原文         |
| stbtype       | 机顶盒型号，用于取挑战和门户激活                            | 否，按抓包如实填写      |
| stb_ua        | 完整 User-Agent，用于取挑战、登录、回看取址和 RTSP              | 否，按抓包如实填写      |
| lan_ip        | 机顶盒在家庭 192.168.18.x 网段中的地址，示例 192.168.18.10 | 是，写入原文         |
| mac           | 机顶盒网卡地址                                     | 是，写入原文         |
| des_key       | 本户获授权的 8 字节业务密钥                             | 是，作为加密密钥，不写入原文 |
| stb_ip        | 登录表单中的 StbIP，不是网关电脑的地址                      | 否，按抓包如实填写      |
| serterminalno | 登录请求地址中的业务终端编号                              | 否，按抓包如实填写      |
| easip         | 登录请求地址中的业务入口 IPv4                           | 否，按抓包如实填写      |
| networkid     | 登录请求地址中的业务网络编号                              | 否，按抓包如实填写      |

##### 用户填写配置时的规则

1. **`user_id`、`stbid` 和 `des_key` 在平台侧强绑定，必须来自同一户、同一台已获授权的机顶盒。** 不要借用他人的抓包资料，也不要把不同设备的字段拼在一起。
   - `user_id` 或 `des_key` 填错，平台会报「账号不存在或密码错误」。
   - `stbid` 必须与平台绑定的设备一致，填错会报「绑定序列号错误」。
2. **请使用本户的 `user_id`、`des_key` 和 `stbid`。** 不同用户的 `des_key` 和 `stbid` 不同。即使知道自己的账号，也不要修改 `user_id` 试探相邻账号。
3. **`stbtype` 和 `stb_ua` 必须来自这台机顶盒的首次鉴权抓包。** 平台会校验 User-Agent；换型号或固件后继续用旧值可能被拒绝。较早测试中，`lan_ip`、`mac`、`stb_ip`、`easip`、`networkid` 和 `serterminalno` 改动后仍可通过 EPG 鉴权；这不能推广到型号和 UA。
4. **`des_key` 就是业务密码。** 私有配置目录权限设为 `0700`，`user.conf` 文件权限设为 `0600`。请勿转发或上传真实配置，也不要把它贴到截图或聊天记录里。
5. **一份 `user.conf` 只对应一个授权账号和一台设备。** 更换用户或机顶盒时，重新从该设备首次鉴权请求生成配置。旧版九项配置没有型号和 UA，本版本会拒绝使用。

`TerminalFlag=1`、`TerminalOsType=0`、`Action=Login` 和 `ipVersion=4` 是当前支持流程的固定协议参数；`stbinfo`、`prmid`、`drmsupplier` 在当前验证的流程中为空，平台接受空值。它们不随住户变化，不放进 `user.conf`。抓包工具若发现这些已捕获的固定参数与当前支持值不一致，会拒绝生成配置，避免把一份无法复现的请求交给网关。

回看取址和节目播放阶段，网关向平台发 HTTP 请求时继续使用 `stb_ua`；交给 rtp2httpd 接收视频后，它发出的 RTSP 请求也使用同一个 User-Agent，而不再使用媒体程序自己的名称。RTSP 地址中的一次性令牌由平台在本次播放前签发，只在内存中交给媒体进程，不写入配置、日志或公开文件。直播组播请求没有型号、账号或 UA 字段。

##### easip 和 networkid 是谁先发的？

第一次，网关向 `getencrypttoken.jsp` 请求挑战，这次请求不携带 easip 和 networkid。平台返回挑战后，网关计算签名。第二次，网关向 `auth.jsp` 提交登录请求，才把本机配置的 easip、networkid 和 serterminalno 放进请求地址，把 StbIP 和签名放进表单。

后续门户激活继续使用配置中的 easip 和 networkid。这条登录链不会自动从服务器返回值替换它们。用户应从本户机顶盒的登录请求中抄录，不要等待挑战响应给出它们，也不要照抄模板中的虚构地址 203.0.113.86 和编号 1207。

六项不参与签名的资料仍是登录和播放所需的信息。它们像信封上的投递信息，不在封签里，却不能省略。stb_ip 不是 lan_ip 的另一个名字，serterminalno、easip 和 networkid 也不是同一个参数；型号与 UA 不能互相代替。

对应代码见 [auth.c · try_auth_dynamic L820–902](../src/archive/auth.c#L820-L902) · [auth.c · finish_login L715–818](../src/archive/auth.c#L715-L818)。

对应代码见 [config.c · parse L122–234](../src/config/config.c#L122-L234)。

### 四、直播/回看流程

#### 4.1 回看，先选昨天的哪一档

用户翻到昨天的新闻，播放器从节目单取出开始和结束时间，向网关提交平台频道号及这段时间。`playlist.m3u` 的 `catchup-source` 告诉播放器怎样填写这些时间。

网关检查日期、时长和本频道回看能力，向平台取得可用媒体目标。视频由媒体进程接收，再经网关当前的连接送回播放器。播放器始终使用网关对外的两个端口。

对应代码见 [playlist.c · playlist_get L3–55](../src/playlist/playlist.c#L3-L55) · [playlist.c · stream_url L75–116](../src/playlist/playlist.c#L75-L116) · [transport.c · open_source L40–151](../src/stream/transport.c#L40-L151) · [transport.c · relay L212–244](../src/stream/transport.c#L212-L244)。

#### 4.2 直播，接上现在正在播的一路

用户只选择频道，没有指定过去的时间，网关按内置对照表找直播源。组播经 `rtp2httpd` 接收，网关按块把视频送到电视。视频源的组播收流方式与播放器入口的访问检查各有分工。当前程序首次启动仍会等待平台认证，播放入口的令牌与来源检查也继续生效。

对应代码见 [tianjin.c · platform_catalog L174–217](../src/platform/tianjin.c#L174-L217) · [server.c · handle L69–155](../src/gateway/server.c#L69-L155) · [access.c · allowed L27–40](../src/auth/access.c#L27-L40)。

#### 4.3 遥控器按的是 001，程序怎么去找 301？

拿天津卫视高清来说。你在电视上看到它排在 `001`，联通平台给它的编号却是 `301`。就像班里的一号同学，到了全校还有自己的学号。今天要给全班重新排座，学号照样能找到这个人。

再想想节目单。负责排节目的系统也得知道你问的是哪个台。于是，网关把三套编号记在同一行。只要有一列没对上，就可能出现台名是对的，节目预告却是别的台的情况。

下面编一个叫“海河测试高清”的台，给它排在第七位。后面算回看时间、做节目单，都用这个例子。

| 你要做什么      | 查哪个号               | 程序里能在哪儿见到                                         |
| ---------- | ------------------ | ------------------------------------------------- |
| 在电视上找第七个台  | 显示号 `007`          | 播放器看 `tvg-chno`。节目单另外按 `tvg-id` 和 `channel id` 对齐 |
| 让网关开始播放    | 平台号 `9001`         | 播放器请求 `/tv?ch=9001`                               |
| 问这个台昨晚播了什么 | 节目单编号 `DEMO-EPG-7` | 网关用它去查每天的排期                                       |

读取在线索引时，程序按平台号更新节目 ID、别名和图片。优先取 `type58`，依次尝试 `type0`、`type100`、`type2`、`type1`，本频道没有图片再查备选号。`new_channels` 是索引里尚未收录的条目数，不能把它直接当成可播频道数。在线索引不可用时保留编译进来的资料。

对应代码见 [tianjin.c · picture L75–86](../src/platform/tianjin.c#L75-L86) · [tianjin.c · parse_index L88–172](../src/platform/tianjin.c#L88-L172) · [src/platform/stations.inc L1–2](../src/platform/stations.inc#L1-L2)。

#### 4.4 检查说收到视频了，为什么电视还是黑的？

把一场晚会拆成许多小包送到家。门口的人拆开第一包，看到包装对得上，就知道有东西送到了。电视还得把后面的小包接起来，读懂里面的图像和声音，才能让你看到晚会。后面测试里提到的“首包”，只回答了前一个问题。

直播请求先找频道。组播交给媒体进程，HTTP MPEG-TS 由主程序读取，第一包至少取满 188 字节并检查同步字节 `47`（十六进制）。视频按块转发，路由器无需保存整部节目。IPv6 播放器可以用 `/tv6` 看同一套频道，接收专网组播的一侧仍可使用 IPv4。

对应代码见 [transport.c · open_source L40–151](../src/stream/transport.c#L40-L151) · [transport.c · relay L212–244](../src/stream/transport.c#L212-L244) · [playlist.c · stream_url L75–116](../src/playlist/playlist.c#L75-L116)。

#### 4.5 按一下天津卫视，电视究竟发了哪句话？

以天津卫视高清为例，电视先下载 `/playlist.m3u`。每个频道占两行，第一行是名称、分组和台标等说明，第二行是播放器实际请求的地址。下例只展示本地直播字段，省略了节目单、访问凭据和回看信息。

```text
#EXTM3U
#EXTINF:-1 tvg-id="001" tvg-chno="001" group-title="天津",天津卫视高清
http://127.0.0.1:31090/tv?ch=301
```

播放器选中频道后，网关按平台号查目录。电视这头用的是 HTTP，网关背后有三种常见方式。

- **组播**好比大家同时收听同一场广播。RTP 是给实时媒体分包的协议，UDP 是常见的传输方式。网关的媒体进程把收到的数据交给每台正在观看的电视。
- **RTSP** 用来控制媒体播放，常用于按节目时间取回指定内容。网关取得可用媒体目标后交给媒体进程。
- **HTTP MPEG-TS** 是通过 HTTP 连续发送的小视频包。程序按块转发，不把整部影片存入路由器。这里没有 HLS 分片转换，也不替终端做视频转码。

`clients` 限制同时播放路数。达到上限时新请求会收到 503。节目表、台标和健康检查共用额外的连接余量。媒体进程异常退出时主程序会尝试重新启动，受影响的电视可能需要重新选台。

对应代码见 [server.c · handle L69–155](../src/gateway/server.c#L69-L155) · [transport.c · relay L212–244](../src/stream/transport.c#L212-L244) · [media.c · monitor_media L39–54](../src/stream/media.c#L39-L54)。

#### 4.6 要看昨晚的新闻，电视还得多说哪两句话？

“从昨天晚上七点开始。”还有一句是“到七点半结束”。这两句话少了第一句，网关就有可能把今天的直播送过来。

假设“海河测试高清”昨晚 19:00 至 19:30 播放《海河晚间新闻》。播放器查节目单，把选中的时间交给网关。网关再向平台确认能否取出这一段。列表里的 `catchup-source` 只是一张供播放器填写的时间表格，不是网关录下的视频。

| 参数   | 播放器填入的例子         | 计算方法                            |
| ---- | ---------------- | ------------------------------- |
| `ch` | `9001`           | 用平台号查频道。这里是虚构编号                 |
| `b`  | `20261214190000` | 2026 年 12 月 14 日 19 点整，年月日时分秒连写 |
| `e`  | `20261214193000` | 同日 19 点 30 分                    |
| `d`  | `1800`           | 30 分钟 × 60 秒。起止时间齐全时以二者的差为准     |

1. 缺少 `b` 且有直播源时直接走直播。只有回看源的频道才能用 `fallback_offset` 从当前时间默认回退两小时。这与验收脚本选择“两小时前所在的节目”是两个不同动作。
2. 给出 `b`、未给 `e` 时按 `d` 算结束时间。未给 `d` 用默认 3600 秒，显式时长按上下限约束。无效日期、结束不晚于开始、时段超过最长限制都会失败。
3. 网关后台按频道收集回看能力。播放器点播时按节目时间请求可用目标。某频道列有回看，仍可能因为节目尚未结束、内容限制或上游异常而失败。
4. 电视收到正确时段的节目，才算回看验证通过。只看 `catchup` 计数或检查视频包头，无法证明画面对应昨天的新闻。

对应代码见 [playlist.c · playlist_get L3–55](../src/playlist/playlist.c#L3-L55) · [playlist.c · stream_url L75–116](../src/playlist/playlist.c#L75-L116) · [catchup.c · archive_available L251–263](../src/archive/catchup.c#L251-L263) · [catchup.c · operator_archive_status L384–401](../src/archive/catchup.c#L384-L401) · [unit.c · main L5–114](../tests/unit.c#L5-L114)。

#### 4.7 为什么没有“频道来源”让用户选？

你家第一次安装天津联通的盒子，装维师傅没有问过你“去哪儿下载频道表”。机顶盒固件已经带了这张对照表。这个项目也把从机顶盒逐台抄下来的号码整理进了 [stations.inc](../src/platform/stations.inc)。天津卫视高清就在第 2 行。

开机后，网关按平台号到天津联通官方平台更新节目信息和台标。直播、节目单和回看都沿用这套业务。你不用另外找个人订阅、下载 XMLTV 或另外部署服务给它供节目。播放器里看到的 M3U 和 XMLTV 是网关整理好交给电视的两张表。

对应代码见 [tianjin.c · platform_catalog L174–217](../src/platform/tianjin.c#L174-L217) · [catalog.c · build_catalog L245–329](../src/channel/catalog.c#L245-L329) · [guide.c · guide_build L206–222](../src/epg/guide.c#L206-L222)。

#### 4.8 想把天津卫视放到 801，改哪一项？

要改播放器里显示的频道号，只需要在 `defaults.conf` 里改 `channel_numbers` 这一行。下面三种写法选一种。

| 想怎么排                         | 这一行怎样写                            |
| ---------------------------- | --------------------------------- |
| 和机顶盒一样                       | `channel_numbers=builtin`         |
| 把平台号 301 的天津卫视高清从 001 改到 801 | `channel_numbers=301:801`         |
| 让前两个频道互换位置                   | `channel_numbers=301:002,302:001` |

冒号左边填平台号，可以从播放地址的 `ch=301` 读出来。右边是想让电视显示的三位数字，从 `001` 到 `999`。多项之间用英文逗号，不加空格。只写 `301:002`，原来占 002 的台还在，两家就撞号了，`check` 会提醒你。未知平台号、一个台写两次也会被拒绝。

改好后重启网关，让电视重新载入频道表。单独修改天津卫视的例子会把 `tvg-chno` 变成 `801`，`tvg-id` 仍为 `001`，播放地址里仍是 `ch=301`。所以昨晚的新闻还在原来的节目单上，视频也还是天津卫视。只按文件先后顺序排列、忽略 `tvg-chno` 的播放器可能仍显示原顺序。

频道来源固定为天津联通官方平台。`channel_numbers` 只替换播放器的显示号，不改变平台频道编号、组播地址、节目单关联和回看身份。修改前保留配置副本，重启后重新加载播放列表。

对应代码见 [tianjin.c · configure_numbers L34–63](../src/platform/tianjin.c#L34-L63) · [playlist.c · playlist_get L3–55](../src/playlist/playlist.c#L3-L55) · [config.c · parse L122–234](../src/config/config.c#L122-L234) · [migrate.py · upgrade L16–85](../tools/migrate.py#L16-L85)。

### 五、电视里那张节目单，是谁每天排好的？

#### 你还在睡觉，谁把今天的节目排好了？

想象桌上放着一摞纸。最上面那张写着天津卫视今天的节目，下一张是天津卫视明天的节目。换一个台，又是一摞。联通平台提供这些排期，网关每天把它们收起来，按频道和日期装订成一本电视能翻的节目单。

昨天那页也得留下。否则，即便平台还保留着新闻录像，你在电视上连那条新闻都点不到。

EPG 就是电子节目指南。每天默认 04:30，程序取一份频道目录快照，按频道、日期逐份读取日节目。假设今天是 12 月 14 日，过去七天是 7 至 13 日，再加今天和明天，共九个日期。64 MiB 档的 118 路全有节目 ID 时，一轮最多需要 118 × 9 = 1,062 次日节目请求。程序逐份处理，单份响应上限 768 KiB。无须把所有频道的所有日期同时放入内存。

以《海河晚间新闻》为例，原始开始时间 `2026-12-14 19:00:00` 去掉分隔符，补上天津时区 `+0800`，再用固定的节目单关联号 `007` 对齐频道。电视读到的是这样的 XMLTV 记录。

```xml
<channel id="007"><display-name>海河测试高清</display-name></channel>
<programme channel="007" start="20261214190000 +0800" stop="20261214193000 +0800"><title>海河晚间新闻</title></programme>
```

程序边抓取边写入压缩临时文件。遇到某日 404 按空日处理。连续失败达到上限、超时、频道或节目数未达门槛、缺少结束标记时保留上次成功文件。检查通过后再重命名。这里的检查只涵盖基本结构和数量。`min_programmes=1` 只能拦住空表，不能保证每个频道每一天都完整。

对应代码见 [guide.c · day_address L27–51](../src/epg/guide.c#L27-L51) · [guide.c · write_programmes L63–101](../src/epg/guide.c#L63-L101) · [guide.c · emit_day L102–114](../src/epg/guide.c#L102-L114) · [guide.c · from_days L115–173](../src/epg/guide.c#L115-L173) · [guide.c · inspect L175–204](../src/epg/guide.c#L175-L204) · [guide.c · guide_build L206–222](../src/epg/guide.c#L206-L222)。

电视需要 `/epgiptv.xml` 时，主程序边解压边输出。需要 `/epgiptv.gz` 时，还会按访问入口替换已有频道图标，再边压缩边输出。这样同一份节目表可以给家庭 IPv4 和外部 HTTPS 两个入口使用。

对应代码见 [guide.c · guide_get L229–314](../src/epg/guide.c#L229-L314) · [guide.c · emit L223–228](../src/epg/guide.c#L223-L228)。

#### 凌晨更新到一半断网，早上还有节目单吗？

如果昨天已经成功存过一本，早上还能翻那一本。翻得到昨天的节目，不代表今天的预告已经更新，排查时要看上一次成功的时间。

频道目录、回看能力和节目表由不同后台任务维护。目录成功后默认每 6 小时更新，节目表按天津本地时间每天 04:30 更新。`refresh` 会把频道和节目表更新提前排入队列。命令返回 `queued` 只表示已收到请求。观察 `refreshing`、`epg_busy`、`source_age` 与 `epg_age` 可确认是否完成。

目录索引最多读 1 MiB，单个日期响应最多读 768 KiB。解析器先找对应字段，再解码字符串、处理转义，写 XML 时把特殊字符转义。例如标题里的 `&` 在 XML 文件中写作 `&amp;`，播放器读回后仍显示 `&`。程序对节目数量和结束标记做基本检查，不能据此保证全天都没有缺档。

对应代码见 [timer.c · request_refresh L3–7](../src/scheduler/timer.c#L3-L7) · [timer.c · next_epg L13–25](../src/scheduler/timer.c#L13-L25) · [timer.c · scheduler L28–84](../src/scheduler/timer.c#L28-L84) · [parser.h · json_decode L32–141](../src/epg/parser.h#L32-L141) · [parser.h · xml_escape L199–222](../src/epg/parser.h#L199-L222)。

#### 家里有台标，一出门怎么只剩下台名了？

在家时，手机也许能按图片地址直接去专网取图。关掉 Wi-Fi 后，手机还能联系到家里的网关，却未必找得到那张图片。最省心的办法是让网关把常用图片留在内存里，手机统一找网关要。

同一设备只选一种模式。IPv4 和 IPv6 都可能用于内网或外网，不能据此猜测手机在哪里。当前代码提供两种模式。家里和外面都要看，选 `cache`。只在家看，并且每台设备都能打开专网图片，才考虑 `direct`。

| 选择         | 一张图怎样到达屏幕                     | 成本与限制                          |
| ---------- | ----------------------------- | ------------------------------ |
| `cache`，默认 | 第一次由网关下载。其他电视再要同一张图就从内存取      | 内外混用首选。按地址共享，最多 116 项，还受字节预算限制 |
| `direct`   | 网关把原图片链接放进 M3U 和 XMLTV，由电视自己取 | 不存图。每台设备都要能到达专网，设置外部地址后禁止使用    |

同一张图被两个频道共用时，用户看到两个台标，内存只保存一份。实测列表 118 路、去重后 116 张，图片本体共 1,482,293 字节，约 1.41 MiB。`logo_ready` 表示可以提供台标的频道数，`image_count` 是缓存中的图片数。直连时缓存为零可以是正常现象。

缓存优先淘汰最近最少用的图。只有一个下载任务处理缓存未命中，图片刷新失败时优先保留旧图，等 `logo_retry` 后再尝试。下载单图上限 128 KiB。回复播放器时还有临时副本，所以 `logo_max_bytes` 不代表整个进程的上限。若预算小于一张图，该图可能无法进入缓存。

对应代码见 [logo.c · logo_address L29–37](../src/logo/logo.c#L29-L37) · [logo.c · logo_stats L59–77](../src/logo/logo.c#L59-L77) · [logo.c · serve_cached L80–99](../src/logo/logo.c#L80-L99) · [logo.c · load_image L100–144](../src/logo/logo.c#L100-L144) · [logo.c · logo_get L145–164](../src/logo/logo.c#L145-L164)。

### 六、哪些是我们做的，哪些用了现成的软件？

电视能播，背后有两件很费工夫的事。一件是把不同方式送来的视频接稳，另一件是把几万条节目压小。前一件交给 rtp2httpd，后一件交给 zlib。我们自己负责把本户业务资格、选台、节目时间和播放器的请求连起来。

Git 子模块可以理解为在工程里附上两张软件的版本卡。卡上写明从哪里取、取哪一版。天津联通项目还改了哪些地方，可以逐一看补丁。

先看 `git submodule status` 的两个提交号。CMake 在构建目录复制媒体源码，按文件名顺序严格套用补丁，任何一处应用失败就停止配置。这样 `git diff --submodule=log` 展示版本变更，`third_party/patches/rtp2httpd` 展示本地修改。切勿只改 `build/release/media-src`，下次配置会重建该目录。

对应代码见 [.gitmodules L1–6](../.gitmodules#L1-L6) · [CMakeLists.txt L20–55](../CMakeLists.txt#L20-L55)。

#### rtp2httpd v3.17.2，负责媒体接收

上游提交 `ec7808b813d4595dff890713993bc46b82f72fc2`。主程序用 `posix_spawn` 启动同目录的 `rtp2httpd --config …/media.ini`。生成的 `[global]` 设置日志、并发、工作进程、缓冲池和组播接收缓冲。`[bind]` 只写本地套接字，`[services]` 留空。用户无需手工维护这份临时文件。

| 主程序的输入            | 实际使用的接口与结果                                  |
| ----------------- | ------------------------------------------- |
| `rtp://`、`udp://` | 通过本地套接字发给 `/rtp/目标`，媒体进程处理组播、RTP 包及输出队列     |
| `rtsp://`         | 通过 `/rtsp/目标` 交给媒体进程处理会话及媒体封装，主程序取得 MPEG-TS |
| `http://` 或本地节目文件 | HTTP 由主程序直接请求，本地文件直接读取。没有调用媒体进程的通用 HTTP 代理  |
| 主程序监测到媒体进程退出      | 清理进程组，延迟后重新启动。播放器可能需要重新打开频道                 |

上游编译清单还包含网页、管理状态、截图、M3U、EPG、HTTP 代理以及 FCC 快速换台、FEC 纠错、STUN 等代码。网关只向播放器开放自己定义的路径，不把上游任意路径或管理页面映射出来。内置频道表没有专门配置 FCC、FEC 或 STUN，不能据此宣称这些能力已在天津线路验收。上游内部的 picohttpparser 用于 HTTP 解析，hashmap 用于查表，MD5 可用于上游缓存标识。自研代码没有把它们用作运营商签名算法。

对应代码见 [media.c · start_media L11–38](../src/stream/media.c#L11-L38) · [transport.c · open_source L40–151](../src/stream/transport.c#L40-L151) · [third_party/rtp2httpd/src/service.c L1262–1273](https://github.com/stackia/rtp2httpd/blob/ec7808b813d4595dff890713993bc46b82f72fc2/src/service.c#L1262-L1273) · [third_party/rtp2httpd/CMakeLists.txt L38–73](https://github.com/stackia/rtp2httpd/blob/ec7808b813d4595dff890713993bc46b82f72fc2/CMakeLists.txt#L38-L73) · [third_party/rtp2httpd/src/http.c L471–473](https://github.com/stackia/rtp2httpd/blob/ec7808b813d4595dff890713993bc46b82f72fc2/src/http.c#L471-L473) · [third_party/rtp2httpd/src/m3u.c L862–866](https://github.com/stackia/rtp2httpd/blob/ec7808b813d4595dff890713993bc46b82f72fc2/src/m3u.c#L862-L866)。

四个本地补丁可以逐个打开核对。

1. `0001` 检查 ZX 标记、偏移 8 字节处的 TS 同步字节及 188 字节对齐，符合时移除 8 字节前缀。测试覆盖裸 ZX 和 RTP 内的 ZX。
2. `0002` 把组播无数据等待从 1 秒改为 5 秒。测试副本中相应的客户端等待从 5 秒改为 9 秒，避免与服务端同时超时。
3. `0003` 隐去命中 URL、查询串和部分敏感请求头特征的媒体日志。仍需把日志当作私有文件保管。
4. `0004` 仅在路由器构建中把控制池上限从 4096 条降到 256 条，缩小理论容量。桌面保持上游值。

对应代码见 [third_party/patches/rtp2httpd/0001-zx-frame.patch L1–41](../third_party/patches/rtp2httpd/0001-zx-frame.patch#L1-L41) · [third_party/patches/rtp2httpd/0002-multicast-timeout.patch L1–11](../third_party/patches/rtp2httpd/0002-multicast-timeout.patch#L1-L11) · [tests/media-timeout.patch L1–11](../tests/media-timeout.patch#L1-L11) · [third_party/patches/rtp2httpd/0003-log-redaction.patch L1–15](../third_party/patches/rtp2httpd/0003-log-redaction.patch#L1-L15) · [third_party/patches/rtp2httpd/0004-router-control-pool.patch L1–10](../third_party/patches/rtp2httpd/0004-router-control-pool.patch#L1-L10)。

##### 为什么回看已经连上了，播放器却还是黑屏？ZX 补丁做了什么？

假设你点开昨晚的新闻，平台确认你有回看权限，网关也接通了回看服务器，视频数据正一批批地传过来。播放器还得从每一批数据里找准视频包的起点，才能把画面放出来。天津联通中兴平台的部分回看流就多了一层包装，叫作 **ZX 私有头**。

把一批视频数据想成一箱书。每本书都是 188 页，第一页都有同一个标记。中兴在这箱书最前面加了一张装箱单。如果把装箱单当作第一页，后面每本书的起点就都算偏了。ZX 补丁负责认出这张装箱单，跳过它，再把原来的书交给播放器。

这里的每本书就是一个 MPEG-TS 包，长 188 字节，第一个字节是同步标记 `0x47`。以一批装 7 个包为例，下面只画视频负载，外层如有 RTP 包头，程序会先解析它。

```text
标准负载    [TS 1][TS 2][TS 3][TS 4][TS 5][TS 6][TS 7]    7 × 188 = 1316 字节
中兴负载    [ZX 头 8 字节][TS 1][TS 2] ... [TS 7]          8 + 1316 = 1324 字节
补丁输出    [TS 1][TS 2][TS 3][TS 4][TS 5][TS 6][TS 7]    7 × 188 = 1316 字节
```

**为什么有时收不到数据，有时收到数据却解不出画面？** 项目引用的 `rtp2httpd` 会根据外面有没有 RTP 包头，走两条不同的处理路径。

| 收到的封装 | 上游代码如何处理 | 加上补丁后的结果 |
| --- | --- | --- |
| 直接发送 TS，或 RTP 里装 TS | 正常转发 TS | 沿用原处理流程 |
| ZX 头 + TS | 开头不符合 TS 格式，整批丢弃 | 跳过 ZX 头，按标准 TS 转发 |
| RTP 头 + ZX 头 + TS | 解析 RTP 后仍带着 ZX 头，播放器可能找不准 TS 包的边界 | 解析 RTP 后再跳过 ZX 头，交给原有的排序和转发流程 |

**程序怎么认出这 8 个字节？** 它先确认这批数据至少能放下 8 字节的头和一个完整的 TS 包，再检查前两个字节是不是 `Z`、`X`（十六进制为 `5A 58`），第 9 个字节是不是 `0x47`，以及扣掉 8 字节后能否被 188 整除。全部满足才跳过这 8 字节。因此一批里可以有不同数量的 TS 包。程序只调整读取起点和长度，无需复制整批数据或重新编码，适合内存有限的路由器。

**只有天津联通需要吗？** 判断依据是回看服务器发出的视频格式。仅凭省份、运营商或家里机顶盒的品牌，无法确定有没有 ZX 头。本项目在天津联通中兴平台的回看流中遇到过这种封装。其他地区若采用相同封装，补丁也会自动生效，无需填写地区参数。天津联通华为平台和其他地区的实际线路仍待验证。

项目的模拟测试分别发送带 RTP 和不带 RTP 的两种 ZX 数据，再从网关的 HTTP 播放地址读回 70 个 TS 包，逐字节核对内容。这样既能发现残留的 ZX 头，也能发现误删的视频数据。其他地区是否采用这种封装，还要靠当地线路的实际样本确认。

代码位置见 [上游分流与转发 stream.c L320–371](https://github.com/stackia/rtp2httpd/blob/ec7808b813d4595dff890713993bc46b82f72fc2/src/stream.c#L320-L371) · [ZX 识别与跳过前缀 L14–24](../third_party/patches/rtp2httpd/0001-zx-frame.patch#L14-L24) · [补丁接入位置 L35–41](../third_party/patches/rtp2httpd/0001-zx-frame.patch#L35-L41) · [模拟发送与输出核对 rtsp.py L17–62](../tests/rtsp.py#L17-L62)。

#### zlib v1.3.1，负责节目单压缩

上游提交 `51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf`，由 CMake 编成静态库 `gwz`。程序只直接调用下列八个 gzip 接口。

| 位置    | 直接调用                                   | 实际用途                           |
| ----- | -------------------------------------- | ------------------------------ |
| 抓取和写入 | `gzopen`、`gzputs`、`gzprintf`、`gzclose` | 按频道、节目逐条写入，文件压缩等级 6            |
| 校验和恢复 | `gzopen`、`gzgets`、`gzclose`            | 按行检查频道、节目和结束标签                 |
| 回复播放器 | `gzread`、`gzdopen`、`gzwrite`、`gzclose` | 分块读文件，把复制的套接字描述符包装成等级 3 的压缩输出流 |

静态库里还有 `deflate`、`inflate` 和 `crc32` 等内部实现。网关在上述位置直接使用 gzip 接口，没有在自研节目单代码中直接调用 `compress`、`uncompress` 或 `inflateBack`。发布时保留 [rtp2httpd 许可](../LICENSES/rtp2httpd.txt)、[zlib 许可](../LICENSES/zlib.txt) 和相应源码、构建方式及补丁。

对应代码见 [guide.c · from_days L115–173](../src/epg/guide.c#L115-L173) · [guide.c · inspect L175–204](../src/epg/guide.c#L175-L204) · [guide.c · guide_get L229–314](../src/epg/guide.c#L229-L314) · [third_party/zlib/zlib.h L1308](https://github.com/madler/zlib/blob/51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf/zlib.h#L1308) · [third_party/zlib/zlib.h L1345](https://github.com/madler/zlib/blob/51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf/zlib.h#L1345) · [third_party/zlib/zlib.h L1395](https://github.com/madler/zlib/blob/51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf/zlib.h#L1395) · [third_party/zlib/zlib.h L1451](https://github.com/madler/zlib/blob/51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf/zlib.h#L1451) · [third_party/zlib/zlib.h L1471](https://github.com/madler/zlib/blob/51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf/zlib.h#L1471) · [third_party/zlib/zlib.h L1486](https://github.com/madler/zlib/blob/51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf/zlib.h#L1486) · [third_party/zlib/zlib.h L1494](https://github.com/madler/zlib/blob/51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf/zlib.h#L1494) · [third_party/zlib/zlib.h L1634](https://github.com/madler/zlib/blob/51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf/zlib.h#L1634)。

---

## 第三部分 落地实践

如果只是看原理，可以跳到[实测结果](#第四部分-实际测到了什么)。这一部分留给在电脑、家庭网关和路由器上做联调的同事。

### 七、构建与部署

从 [工程文件清单](#第五部分-工程文件与编译产物) 可以查到每个源码、配置、部署脚本和二进制目录的用途。

回到刚装好宽带的客厅。电视里的播放器等着拿频道表，谁给它送呢？联调时，可以先把网关装在一台常开的电脑上。等电视能选台、能回看，再考虑把网关搬到路由器上。下面的命令在运行网关的设备或构建机上执行，电视用户不用敲命令。

#### 在空目录先验证能否编译

准备 Git、C11 编译器、CMake 3.20 或更高版本、patch、Python 3.10 或更高版本，以及离线 TLS 测试所需的 OpenSSL 命令行。下面是新设备的操作说明。执行到 `init` 只创建配置，不会启动服务。

```sh
git submodule update --init --recursive
tools/build.sh
GW="$PWD/build/release/iptv-gateway"
"$GW" init
```

编译阶段不需要真实账号。`tools/embed.py` 按编译档位生成公开设置，把个人示例的赋值部分清空后嵌入程序。安装目录的 `bin` 下应有 `iptv-gateway` 和 `rtp2httpd`。测试构建另有一个仅供本地回归的目标，正式安装不包含该目标。**编译通过、设备配好和业务开通是三件事。**

`init` 在选定的配置目录中补齐缺失文件。下面说明各平台默认会选哪个目录，以及系统服务如何指定目录。

对应代码见 [tools/build.sh L1–17](../tools/build.sh#L1-L17) · [tools/embed.py L1–48](../tools/embed.py#L1-L48) · [CMakeLists.txt L51–90](../CMakeLists.txt#L51-L90) · [main.c · main L106–145](../src/main.c#L106-L145) · [config.c · init_config L54–72](../src/config/config.c#L54-L72)。

#### 各平台的配置存在哪里

| 平台      | 命令没有指定 `-C` 时             | 系统服务启动时                                                                 |
| ------- | ------------------------- | ----------------------------------------------------------------------- |
| macOS   | `~/.config/iptv-gateway/` | 默认 LaunchAgent 使用同一目录。`--profile tj` 选择独立的 `~/.config/iptv-gateway-tj/` |
| Linux   | `~/.config/iptv-gateway/` | systemd 用户服务在启动命令中传入 `%h/.config/iptv-gateway`，其中 `%h` 是服务用户的 home 目录   |
| OpenWrt | `/etc/iptv-gateway/`      | procd 启动脚本传入 `-C /etc/iptv-gateway`。64、128、256 MiB 档共用这一配置路径            |

程序先看有没有 `-C`，再按上表选默认目录。选定后，同一目录下的 `defaults.conf`、`user.conf` 和 `viewer.token` 分别用于应用设置、本户认证和播放器访问。比如手动运行 `iptv-gateway init -C /绝对路径` 后，后续检查、运行、查询和停止都要传相同的 `-C`。通过系统服务管理时，查服务启动命令中的 `-C` 就能找到正在使用的文件。给手动命令换目录不会改动已安装的服务。

OpenWrt 默认把节目单、媒体临时配置和管理套接字放在 `/tmp/iptv-gateway/`。需要维护业务资料时编辑 `/etc/iptv-gateway/user.conf`。

对应代码见 [main.c · main L106–145](../src/main.c#L106-L145) · [config.c · configure L346–442](../src/config/config.c#L346-L442) · [deploy/macos/service.py L19–31](../deploy/macos/service.py#L19-L31) · [deploy/linux/iptv-gateway.service L7](../deploy/linux/iptv-gateway.service#L7) · [deploy/openwrt/iptv-gateway.init L5–12](../deploy/openwrt/iptv-gateway.init#L5-L12)。

#### 配置完成后怎么管理

由项目授权人员在本机完成业务配置后，先用 `check` 检查，再选择手动运行或操作系统托管。同一目录同时只能运行一个实例。

| 命令        | 发生了什么                                 |
| --------- | ------------------------------------- |
| `check`   | 检查格式、权限、文件和媒体程序，不向平台发业务请求             |
| `run`     | 前台运行，适合由系统服务管理                        |
| `start`   | 后台运行。看到管理套接字后返回，平台认证可能尚未完成            |
| `status`  | 通过本机套接字查询，播放端口未开时也能用                  |
| `refresh` | 安排频道和节目表更新，不会重读全部配置                   |
| `stop`    | 请求退出并等待运行锁释放，最长约 30 秒。媒体连接会中断，请避开观看时段 |

```sh
# macOS / Linux 手动运行示例
C="$HOME/.config/iptv-gateway"
"$GW" check -C "$C"
"$GW" start -C "$C"
"$GW" status -C "$C"
```

改运行目录之前先用原目录停服务。家庭播放令牌单独保存在 `viewer.token`，与 `user.conf` 中的运营商资料分开管理。更换配置目录前备份整个私有目录，并保持目录 `0700`、文件 `0600` 权限。`tools/migrate.py` 检查并复制两份配置，有未知键会退出；它不复制令牌，因此迁移配置后还需核对播放令牌。

对应代码见 [main.c · run L29–105](../src/main.c#L29-L105) · [server.c · control_request L212–248](../src/gateway/server.c#L212-L248) · [server.c · serve L269–392](../src/gateway/server.c#L269-L392) · [migrate.py · upgrade L16–85](../tools/migrate.py#L16-L85)。

#### macOS 和 Linux

macOS 登录后自启由 `deploy/macos/service.py` 管理。`install` 安装，`status` 查状态，`stop`、`start`、`restart` 控制运行，`uninstall` 移除登录项和安装副本并保留私有配置。独立档案使用 `--profile tj`，操作时保持同一个选项。脚本会轮询就绪情况，超时只代表尚未确认就绪，先查状态再决定下一步。需要由系统托管时，请先停止手动实例。

对应代码见 [service.py · start L49–68](../deploy/macos/service.py#L49-L68) · [service.py · main L78–135](../deploy/macos/service.py#L78-L135)。

Linux 用户服务示例使用默认目录，先停止手动实例。两个程序必须放在同一目录。

```sh
mkdir -p "$HOME/.local/bin" "$HOME/.config/systemd/user"
install -m755 build/release/iptv-gateway build/release/rtp2httpd "$HOME/.local/bin/"
install -m644 deploy/linux/iptv-gateway.service "$HOME/.config/systemd/user/"
systemctl --user daemon-reload
systemctl --user enable --now iptv-gateway.service
```

对应代码见 [deploy/linux/iptv-gateway.service L1–16](../deploy/linux/iptv-gateway.service#L1-L16) · [main.c · media_path L10–28](../src/main.c#L10-L28)。

#### OpenWrt 路由器

在构建机上准备 Docker。表中名称对应 SDK 的目标，安装前用路由器的 `ubus call system board` 和 `opkg print-architecture` 核对。两个 MIPS 包的名称相同，务必按目录拿取。

| 构建参数      | SDK 版本与目标                | 包架构                      |
| --------- | ------------------------ | ------------------------ |
| `mt7620`  | 23.05.5 ramips/mt7620    | mipsel_24kc              |
| `mt7621`  | 24.10.2 ramips/mt7621    | mipsel_24kc              |
| `mt7623`  | 24.10.2 mediatek/mt7623  | arm_cortex-a7+neon-vfpv4 |
| `filogic` | 24.10.2 mediatek/filogic | aarch64_cortex-a53       |

```sh
docker build --platform linux/amd64 -t iptv-builder:amd64 -f tools/Builder.Dockerfile tools
tools/openwrt.sh mt7621
# 内存较大的设备可选其他档位，例如
MEMORY_PROFILE=128 tools/openwrt.sh filogic
```

脚本检查 SDK 的 SHA-256，交叉编译静态程序，检查 ELF 架构和动态依赖，成品在 `dist/openwrt-目标名-内存档mib/`，例如 `dist/openwrt-filogic-128mib/`。复制对应的一个 IPK 到路由器的 `/tmp`，再在路由器上执行下面几行。确认剩余空间能容纳安装包和解包后的两个程序。

```sh
opkg install /tmp/iptv-gateway_*.ipk
iptv-gateway init
# 先由项目人员完成本机业务配置，并按家庭网络修改 host4 和 lan
# 确认下面的 check 成功后，再启用服务
iptv-gateway check
/etc/init.d/iptv-gateway enable
/etc/init.d/iptv-gateway start
iptv-gateway status
```

路由器由 procd 看护，重启用 `/etc/init.d/iptv-gateway restart`。`init` 创建的配置在 `/etc/iptv-gateway`，建议自行加密备份。程序内有定时任务，无需再加 cron。系统日志若另行配置为写入闪存，仍会产生写入。

对应代码见 [tools/get-sdk.sh L1–12](../tools/get-sdk.sh#L1-L12) · [deploy/openwrt/sdk.lock L1–4](../deploy/openwrt/sdk.lock#L1-L4) · [tools/openwrt.sh L1–13](../tools/openwrt.sh#L1-L13) · [deploy/openwrt/build.sh L1–53](../deploy/openwrt/build.sh#L1-L53) · [deploy/openwrt/iptv-gateway.init L1–14](../deploy/openwrt/iptv-gateway.init#L1-L14)。

#### 电脑上能看，换成客厅电视或外面的手机，地址怎么填？

假设你坐在书房，用电脑打开频道表，顺手把同一条链接发给客厅的电视。电视却说找不到。看一眼地址，如果写的是 `127.0.0.1`，它的意思就是“找我自己”。电脑看见它就找电脑，电视看见它就找电视。所以要把电视该去找的那台设备的地址告诉它。

先把两个问题分开。`host4` 回答“电视该去找哪台设备”，`lan` 回答“哪些 IPv4 设备可以来找我”。假设网关装在家里那台固定地址的电脑上，路由器给它预留了尾号 200，家里的子网掩码是 `255.255.255.0`。这是天津联通家庭网络的一种例子，自己家用别的网段就跟着改。

**一、只在装网关的电脑上试。** 保留 `host4=127.0.0.1` 和 `lan=127.0.0.0/8`，`public_base4=` 留空。在这台电脑上打开 `http://127.0.0.1:31090/playlist.m3u`。

**二、让客厅电视也能看。** 在 `defaults.conf` 里找到原来的两行，改为下面的值。`public_base4=` 继续留空。

```ini
# 示例，下面两行替换原有配置
host4=192.168.18.200
lan=192.168.18.0/24
```

电视用 `http://192.168.18.200:31090/playlist.m3u`，电脑还可以用原来的回环地址。`/24` 表示这户人家网络地址的前三段相同。只填一条 `lan` 就够了，程序单独放行来自本机的回环请求。家里若只给一台设备看，也可以按实际地址填一个 `/32`。

“非回环”在这里的意思很简单，家里另一台设备已经需要它，跟公网 IP 变不变没有关系。`host4` 改为内网地址后，网关在全部 IPv4 接口上接收连接，再按 `lan` 判断来源。若网关和光猫是两台设备，填运行网关那台设备的地址。

**三、出门用固定公网 IP。** 先确认业务允许、家里具备入站条件。下面两种外网例子都假设 HTTPS 代理就装在网关这台电脑上，外部 TCP 35443 转到代理 443，代理再去找 `127.0.0.1:31090`。

- `host4=127.0.0.1`、`lan=127.0.0.0/8` 可以保留，填 `public_base4=https://203.0.113.18:35443`。
- 手机打开 `https://203.0.113.18:35443/playlist.m3u?token=YOUR_TOKEN`。这里举的是文档地址，替换为自己的公网地址。证书必须覆盖这个 IP。没有合适证书时可以用家庭 VPN，或者用下一种域名方案。
- 代理若转到 `[::1]:31096`，保留 `host6=::1`，改填 `public_base6`。公网 IPv6 地址写在网址里要加方括号，例如 `https://[2001:db8::47]:35443`。

**四、出门用域名。** 同样的代理和转发，改填 `public_base4=https://tv.example.org:35443`。手机打开 `https://tv.example.org:35443/playlist.m3u?token=YOUR_TOKEN`。域名要指向家里实际可达的公网地址，证书也要覆盖这个域名。公网地址经常变，交给动态 DNS 更新域名记录，家里的 `host4` 和 `lan` 可以保持原样。

**家里和外面一起用。** 同一个网关入口生成的整张播放列表共用一个对外地址。举例说，填了 `public_base4` 后，即使在家用内网地址下载列表，里面的视频也会指向那个外部地址，IPv4 请求还要带令牌。要让家里也能打开这个地址，或者让电视用家庭 IPv4 入口，外面的代理转到另一个 IPv6 入口并只填 `public_base6`。选 4 还是 6，看代理最后访问网关的哪个端口。台标统一用 `cache`。

##### IPv6 地址这么长，后半截还要再写一次吗？

不用。只在本机试就保留 `host6=::1`，其他两项留空。下面拿同一台设备举例。

| 自己家的情况                   | host6                               | interface       | suffix6               |
| ------------------------ | ----------------------------------- | --------------- | --------------------- |
| 完整地址固定                   | `2001:db8:18:7:1234:5678:9abc:def0` | 留空              | 留空                    |
| 前半段会变，后四组固定              | 留空                                  | `br-lan`，换成实际网卡 | `1234:5678:9abc:def0` |
| 指定网卡上只有一个稳定的全球单播 /128 地址 | 留空                                  | 例如 `en0`        | 留空                    |

自动模式只会从设备已经拿到的地址里挑一个，不能给网卡分配新地址。留空后缀也不会随便选一个普通的 /64 地址。找到零个或多个匹配时，状态里的 `v6_ready` 为假。填了 `public_base6` 时优先用它生成链接，`host6` 仍控制监听范围。`host6` 只要不等于 `::1`，包括留空，都会监听所有 IPv6 接口。

这些地址是说明用的例子。`YOUR_TOKEN` 指本户播放器凭据，不要把含真实令牌的链接发到工单、截图或日志里。普通 HTTP 仅用于可信环境。IPv4 检查来源网段，配置 `public_base4` 后还要令牌，IPv6 始终需要令牌。

域名访问经过三站。第一站是 DNS，A 记录给出公网 IPv4，AAAA 记录给出可达 IPv6。第二站是家庭入口，例如外部 TCP 35443 转到 HTTPS 代理的 443。第三站是同机代理，再把请求交给 `127.0.0.1:31090` 或 `[::1]:31096`。保留原路径和查询参数。外部域名要填手机看到的端口，否则手机可能下载到了列表，却打不开其中的节目、图片和视频。

两个地址族共用域名时，外部端口要在两边都可达。若只经 IPv6 后端回源，就配置对应的 `public_base6`。家庭公网地址变化时更新动态 DNS。共享公网 IPv4 没有入站映射时，本户只改端口转发可能仍不通。域名外面能用、屋里失败，要检查路由器回环和内网 DNS。高位端口不能代替访问控制。证书和转发示例见[快速上手](../README.md#公网访问域名和端口转发)。

对应代码见 [config.c · valid_origin L266–311](../src/config/config.c#L266-L311) · [access.c · allowed L27–40](../src/auth/access.c#L27-L40) · [access.c · origin L78–121](../src/auth/access.c#L78-L121) · [config.c · valid_origin L266–311](../src/config/config.c#L266-L311) · [server.c · listener L166–195](../src/gateway/server.c#L166-L195) · [forward.py · forward L57–126](../tests/forward.py#L57-L126)。

### 八、两份配置逐项对照

第一次打开设置，看到几十行，先别急着从第一行改到最后一行。只在客厅看，先看“家庭网络和播放端口”。打算在外面看，再读“外部访问地址”和“台标”。家里第二台电视一开就卡，看看是不是同时播放的路数已经用完。

#### 第一次打开配置目录

先按第七章的[平台配置路径](#各平台的配置存在哪里)找到服务正在使用的目录。

目录里有两份可编辑配置和一份自动生成的凭据。`defaults.conf` 管应用，`user.conf` 管本户业务资料，`viewer.token` 给播放器使用。目录建议用 `0700`，私有文件用 `0600`，即仅属主可以读取和写入。配置按 `键=值` 书写，解释另起一行以 `#` 开头，值不加引号。一个字段只写一次。私有资料缺项或重复会被拒绝。

**为什么有的等号右边留空？** 没设置外部地址，就用本机公布的地址和端口。没有指定自动选址网卡，就从所有网卡中查找。只需家里看，按上一节改 `host4` 和 `lan`，其他保留默认。在文件里写成 `public_base4=` 就表示留空，别把“留空”两个字也填进去。

**网关运行时的东西放在哪儿？** 填写 `runtime=auto`。桌面版在当前配置目录下建 `run`，例如 `~/.config/iptv-gateway/run`。OpenWrt 自动用 `/tmp/iptv-gateway`，只允许在内存文件系统的 `/tmp` 下建一级目录。换位置前先用原目录停止程序，多个实例要分开存放。

对应代码见 [config.c · parse L122–234](../src/config/config.c#L122-L234) · [config.c · load L236–262](../src/config/config.c#L236-L262) · [config.c · load_token L320–344](../src/config/config.c#L320-L344) · [config.c · configure L346–442](../src/config/config.c#L346-L442) · [docs.py · config L56–232](../tools/docs.py#L56-L232)。

#### 怎样读下面的表

左列点开是原模板行，右列点开是关联代码。路由器有三个数时，依次表示 **64、128、256 MiB**。如果只写一个默认值，四档相同。数值是编译后首次初始化的起点，改模板并重新编译不会覆盖设备已有配置。私有字段的公开示例仅用于理解格式，真实值不得出现在汇报中。

#### config/defaults.conf

##### 家庭网络和播放端口

| 参数与模板行 | 怎么选，影响什么 |
|---|---|
| [`host4` L5–7](../config/defaults.conf#L5-L7) | **家庭 IPv4 地址**  本机用 127.0.0.1。客厅电视也看，就填运行网关那台设备的固定内网地址，示例 host4=192.168.18.200。不要填电视、光猫或公网地址。 默认 `127.0.0.1`。无额外缓存。改成内网地址后监听所有 IPv4 接口，本机仍能用 127.0.0.1。 [server.c L166–195](../src/gateway/server.c#L166-L195) |
| [`lan` L9–11](../config/defaults.conf#L9-L11) | **家庭允许网段**  只在本机看保留默认。上例若子网掩码是 255.255.255.0，填 lan=192.168.18.0/24。只填一段，程序始终允许回环来源，不用再加 127。 默认 `127.0.0.0/8`。仅保存一个网段。它控制谁能访问，不能代替路由器的防火墙。 [access.c L27–40](../src/auth/access.c#L27-L40) |
| [`host6` L13–15](../config/defaults.conf#L13-L15) | **IPv6 地址**  本机用 ::1。固定地址举例 2001:db8:18:7:1234:5678:9abc:def0，此时下面两项都留空。想自动寻找地址才清空本项。 默认 `::1`。无额外缓存。除 ::1 以外（包括留空）监听全部 IPv6 接口，播放请求都要令牌。 [server.c L166–195](../src/gateway/server.c#L166-L195) |
| [`interface` L17–19](../config/defaults.conf#L17-L19) | **自动选择 IPv6 的网卡**  仅在 host6 和 public_base6 都留空时筛选地址。Mac 例如 en0，路由器例如 br-lan，留空检查全部网卡。 默认 留空。只在生成地址时临时读取网卡列表。 [access.c L78–121](../src/auth/access.c#L78-L121) |
| [`suffix6` L21–23](../config/defaults.conf#L21-L23) | **稳定 IPv6 后缀**  自动选址时可填设备地址最后四组，如 1234:5678:9abc:def0。前缀变化后仍按后半段找已有地址。固定地址不用填，自动模式留空则只找唯一稳定的 /128 地址。 默认 留空。无持久内存增量。 [access.c L78–121](../src/auth/access.c#L78-L121) |
| [`port4` L25–27](../config/defaults.conf#L25-L27) | **IPv4 服务端口**  例如 31090，播放器中写 http://127.0.0.1:31090/playlist.m3u。 范围 1 至 65535。 默认 `31090`。每个入口使用一个监听套接字。 [server.c L166–195](../src/gateway/server.c#L166-L195) |
| [`port6` L29–31](../config/defaults.conf#L29-L31) | **IPv6 服务端口**  例如 31096，必须和 port4 不同。所有请求需要令牌。 范围 1 至 65535。 默认 `31096`。每个入口使用一个监听套接字。 [server.c L166–195](../src/gateway/server.c#L166-L195) |

##### 外部访问地址

| 参数与模板行 | 怎么选，影响什么 |
|---|---|
| [`public_base4` L33–35](../config/defaults.conf#L33-L35) | **IPv4 外部访问地址**  本机和家里看留空。同机 HTTPS 代理可保留默认 host4、lan。固定公网 IP 示例 https://203.0.113.18:35443，域名示例 https://tv.example.org:35443。用手机看到的端口，不加路径。证书要匹配该 IP 或域名。 默认 留空。地址本身无额外缓存，代理资源另算。填后本机与内网 IPv4 也要令牌，仍检查来源网段。 [access.c L78–121](../src/auth/access.c#L78-L121) |
| [`public_base6` L37–39](../config/defaults.conf#L37-L39) | **IPv6 外部访问地址**  代理转到网关 IPv6 端口时可填 https://tv.example.org:35443，固定 IPv6 举例 https://[2001:db8::47]:35443。留空才按 host6 或自动选址生成链接。按代理连网关用的端口选 public_base4 或 public_base6。 默认 留空。地址本身无额外缓存，代理资源另算。 [access.c L78–121](../src/auth/access.c#L78-L121) |

##### 频道号和运行目录

| 参数与模板行 | 怎么选，影响什么 |
|---|---|
| [`channel_numbers` L41–43](../config/defaults.conf#L41-L43) | **遥控器显示号**  builtin 使用手抄机顶盒号表。天津卫视高清从 001 改到 801 可写 301:801。互换前两台写 301:002,302:001。冒号左边是平台号，右边是三位显示号。只改 tvg-chno，不改节目单和视频来源。 默认 `builtin`。配置最多 1023 字节，118 台的显示号表占 472 字节。播放器需支持 tvg-chno。 [tianjin.c L34–63](../src/platform/tianjin.c#L34-L63) |
| [`runtime` L45–47](../config/defaults.conf#L45-L47) | **运行目录**  auto 让程序自动建目录。电脑放在当前配置目录下的 run，OpenWrt 放在 /tmp/iptv-gateway。指定位置可用 /tmp/iptv-test，勿用空格，多个实例要分开。 默认 `auto`。路由器只允许 /tmp 下一级独立内存目录，重启清空。刷新节目单时新旧文件短暂共存。 [config.c L346–442](../src/config/config.c#L346-L442) |

##### 并发与缓冲

| 参数与模板行 | 怎么选，影响什么 |
|---|---|
| [`clients` L49–54](../config/defaults.conf#L49-L54) | **同时播放上限**  每台正在播放的电视占 1 路。例如客厅和卧室同时播放填 2。 范围 1 至 256。 桌面 `80`，路由器 `2` / `4` / `8`。每个活跃连接预留 256 KiB 线程栈地址空间，实际驻留按需增长，另计媒体和网络缓冲。 [server.c L269–392](../src/gateway/server.c#L269-L392) |
| [`aux_clients` L56–61](../config/defaults.conf#L56-L61) | **非播放连接余量**  给取台标、节目单和健康检查留位置，例如 4。总连接上限为 clients 加本项。 范围 2 至 32。 桌面 `24`，路由器 `4` / `6` / `8`。每增加 1 个活跃请求最多增加一个 256 KiB 线程栈预留。 [server.c L269–392](../src/gateway/server.c#L269-L392) |
| [`buffers` L63–68](../config/defaults.conf#L63-L68) | **媒体普通缓冲池条数**  例如 1024，网络波动容易卡顿时先检查资源再逐级调高。 范围 128 至 262144。 桌面 `65536`，路由器 `1024` / `2048` / `4096`。每工作进程普通池 1536 字节/条，1024 条上限 1.5 MiB。组播批量池另约 1.5 MiB，控制池和管理结构另计，按需增长。 [media.c L11–38](../src/stream/media.c#L11-L38) |
| [`workers` L70–72](../config/defaults.conf#L70-L72) | **媒体工作进程数**  例如 1。小路由器保留 1 即可。 范围 1 至 32。 默认 `1`。每增加一个工作进程增加一套独立缓冲池和进程开销，路由器 1024 条档两池约 3 MiB，另计控制池约 384 KiB。 [media.c L11–38](../src/stream/media.c#L11-L38) |
| [`max_files` L74–76](../config/defaults.conf#L74-L76) | **文件描述符目标上限**  例如 4096，用于打开文件和网络连接，受系统上限约束。 范围 128 至 1048576。 默认 `4096`。调整上限不会预分配等量文件，实际开销取决于系统和活跃连接。 [main.c L29–105](../src/main.c#L29-L105) |
| [`recv_buffer` L78–83](../config/defaults.conf#L78-L83) | **组播接收缓冲请求字节数**  例如 262144 代表 256 KiB。增大可能改善突发丢包。 范围 65536 至 16777216。 桌面 `1048576`，路由器 `262144` / `524288` / `1048576`。每个组播接收套接字独立申请，实际值由内核限制及记账方式决定。 [media.c L11–38](../src/stream/media.c#L11-L38) |

##### 网络与重试

| 参数与模板行 | 怎么选，影响什么 |
|---|---|
| [`timeout` L85–87](../config/defaults.conf#L85-L87) | **网络读写超时秒数**  例如 12。线路慢时可适当延长。 范围 1 至 180。 默认 `12`。不增加单次缓冲，延长慢连接持有内存的时间。 [transport.c L40–151](../src/stream/transport.c#L40-L151) |
| [`refresh` L89–91](../config/defaults.conf#L89-L91) | **频道刷新间隔秒数**  例如 21600 等于 6 小时，无人观看也会刷新。 范围 1 至 604800。 默认 `21600`。刷新时新旧目录短暂共存，索引下载最多 1 MiB，缩短间隔增加网络和 CPU 开销。 [timer.c L28–84](../src/scheduler/timer.c#L28-L84) |
| [`net_retry` L93–95](../config/defaults.conf#L93-L95) | **网络失败重试秒数**  例如 60，失败后等一分钟再试。鉴权时遇到网络故障也用这个间隔。 范围 1 至 86400。 默认 `60`。不额外分配常驻缓存。 [timer.c L8–12](../src/scheduler/timer.c#L8-L12) |
| [`operator_retry` L97–99](../config/defaults.conf#L97-L99) | **挑战鉴权被拒后的重试秒数**  例如 900，运营商明确拒绝后等 15 分钟，不要频繁尝试登录。 范围 1 至 86400。 默认 `900`。失败重试只保留状态，不保存额外请求内容。 [auth.c L1001–1090](../src/archive/auth.c#L1001-L1090) |

##### 台标

| 参数与模板行 | 怎么选，影响什么 |
|---|---|
| [`logo_mode` L101–103](../config/defaults.conf#L101-L103) | **台标显示方式**  只选一种。家里和外面都看，保留 cache，网关按需把图片放在内存里。仅在家看且所有播放器都能直接访问专网图片，才选 direct，同时留空 public_base4 和 public_base6。 默认 `cache`。cache 的图片总量受下一项限制。direct 不缓存图片。两种方式都不把图片写入闪存。 [logo.c L29–37](../src/logo/logo.c#L29-L37) |
| [`logo_max_bytes` L105–110](../config/defaults.conf#L105-L110) | **台标缓存上限字节数**  cache 模式保存的图片合计不超过此值，超出按最久未用淘汰。 范围 65536 至 33554432。 桌面 `2097152`，路由器 `524288` / `1048576` / `1572864`。本次 118 个频道共用 116 张图，约 1.41 MiB。64 MiB 档建议 524288 字节，放不下的图按需重新获取。 [logo.c L100–144](../src/logo/logo.c#L100-L144) |
| [`logo_ttl` L112–114](../config/defaults.conf#L112-L114) | **台标有效期秒数**  例如 86400 为一天。到期后下次使用才重新获取，direct 忽略。 范围 60 至 604800。 默认 `86400`。不额外预分配图片，更新时临时保留旧图，单次下载最多另占 128 KiB。 [logo.c L100–144](../src/logo/logo.c#L100-L144) |
| [`logo_retry` L116–118](../config/defaults.conf#L116-L118) | **台标失败重试间隔秒数**  例如 300 等于 5 分钟，间隔内优先用上次成功的图片。 范围 1 至 86400。 默认 `300`。失败计时随缓存条目保存。 [logo.c L100–144](../src/logo/logo.c#L100-L144) |

##### 节目表

| 参数与模板行 | 怎么选，影响什么 |
|---|---|
| [`epg_hour` L120–122](../config/defaults.conf#L120-L122) | **节目单更新时间的小时**  例如 4，配合下一项表示凌晨四点半。 范围 0 至 23。 默认 `4`。更新时 gzip 新旧文件短暂共存，建议避开观看高峰。 [timer.c L13–25](../src/scheduler/timer.c#L13-L25) |
| [`epg_minute` L124–126](../config/defaults.conf#L124-L126) | **节目单更新时间的分钟**  例如 30，与上一项一起使用。 范围 0 至 59。 默认 `30`。时间本身无额外内存开销。 [timer.c L13–25](../src/scheduler/timer.c#L13-L25) |
| [`epg_retry` L128–130](../config/defaults.conf#L128-L130) | **节目单失败重试秒数**  例如 600 表示等 10 分钟。 范围 1 至 86400。 默认 `600`。间隔过短增加网络和 CPU 开销。 [timer.c L28–84](../src/scheduler/timer.c#L28-L84) |
| [`epg_deadline` L132–134](../config/defaults.conf#L132-L134) | **单次节目单更新期限秒数**  例如 900 表示 15 分钟，超期保留原节目单。 范围 1 至 7200。 默认 `900`。限制更新工作区占用时长。 [guide.c L115–173](../src/epg/guide.c#L115-L173) |
| [`epg_days_back` L136–138](../config/defaults.conf#L136-L138) | **过去几天的节目单**  例如 7，可浏览过去七天的节目。减少天数会缩短可选回看范围，各档推荐 7 天。 范围 0 至 30。 默认 `7`。每减少一天约省 50 KiB 压缩缓存。未来 1/2/3 天时，7 天约 480/524/564 KiB，3 天约 284/324/368 KiB，1 天约 180/224/264 KiB。 [guide.c L115–173](../src/epg/guide.c#L115-L173) |
| [`epg_days_ahead` L140–145](../config/defaults.conf#L140-L145) | **提前几天预告**  例如 1 可查看明天节目。小路由器优先缩短预告。 范围 0 至 30。 桌面 `3`，路由器 `1` / `2` / `3`。历史 7 天时，预告从 3 天换到 1 天约省 84 KiB，减少两天的抓取量。 [guide.c L115–173](../src/epg/guide.c#L115-L173) |
| [`min_channels` L147–149](../config/defaults.conf#L147-L149) | **最少有效频道数**  例如 100，少于该数量拒绝发布，自己只有一路测试源时填 1。 范围 1 至 512。 默认 `1`。只是检查门槛，不预留相应数量。 [catalog.c L245–329](../src/channel/catalog.c#L245-L329) |
| [`min_programmes` L151–153](../config/defaults.conf#L151-L153) | **最少有效节目条数**  例如 20000，缩短天数后应同步核对门槛。测试源填 1。 范围 1 至 10000000。 默认 `1`。流式计数，不按条目数量预分配。 [guide.c L175–204](../src/epg/guide.c#L175-L204) |
| [`max_failures` L155–157](../config/defaults.conf#L155-L157) | **连续失败上限**  例如 40，日节目连续请求失败到达该值后终止本轮更新。 范围 1 至 512。 默认 `40`。限制无效请求和工作区使用时长。 [guide.c L115–173](../src/epg/guide.c#L115-L173) |

##### 回看时间与日志

| 参数与模板行 | 怎么选，影响什么 |
|---|---|
| [`fallback_offset` L159–161](../config/defaults.conf#L159-L161) | **缺少直播源时回退秒数**  例如 7200，频道有回看入口时从两小时前开始。 范围 60 至 604800。 默认 `7200`。只改变请求时间，不缓存视频。 [catchup.c L339–382](../src/archive/catchup.c#L339-L382) |
| [`default_duration` L163–165](../config/defaults.conf#L163-L165) | **默认回看时长秒数**  例如 3600 表示一小时。 范围 1 至 604800。 默认 `3600`。只改变时间参数，不预先下载视频。 [playlist.c L75–116](../src/playlist/playlist.c#L75-L116) |
| [`min_duration` L167–169](../config/defaults.conf#L167-L169) | **最短请求时长秒数**  例如 60，限制用时长发起的回看。 范围 1 至 604800。 默认 `60`。无额外内存开销。 [playlist.c L75–116](../src/playlist/playlist.c#L75-L116) |
| [`max_duration` L171–173](../config/defaults.conf#L171-L173) | **最长请求时长秒数**  例如 21600 表示六小时。 范围 1 至 604800。 默认 `21600`。不预分配视频空间，长时间播放持续占用一路连接。 [playlist.c L75–116](../src/playlist/playlist.c#L75-L116) |
| [`utc_offset` L175–177](../config/defaults.conf#L175-L177) | **本地时间与 UTC 的分钟差**  天津填 480，即东八区。 范围 -720 至 840。 默认 `480`。仅调整时间换算。 [config.c L346–442](../src/config/config.c#L346-L442) |
| [`log_level` L179–184](../config/defaults.conf#L179-L184) | **日志详细程度**  0 关闭网关事件，1 到 4 逐步提高媒体日志等级。小路由器建议 1。 范围 0 至 4。 桌面 `2`，路由器 `1` / `1` / `1`。级别越高输出越多，路由器使用系统内存日志，勿开启持久化日志。 [common.c L35–38](../src/common/common.c#L35-L38) |

#### config/user.conf.example

这十一项初始化时留空。点左列查看虚构示例，按第三章说明填写本户资料。

##### 私有资料与设备资料

| 参数与模板行 | 怎么选，影响什么 |
|---|---|
| [`user_id` L6–8](../config/user.conf.example#L6-L8) | **用户编号**　区分哪一户开通了电视业务。仅保存一个定长字符串，运行时不写闪存。 [config.c L122–234](../src/config/config.c#L122-L234) |
| [`stbid` L10–12](../config/user.conf.example#L10-L12) | **机顶盒编号**　区分哪一台设备在使用业务。仅保存一个定长字符串，运行时不写闪存。 [config.c L122–234](../src/config/config.c#L122-L234) |
| [`stbtype` L14–16](../config/user.conf.example#L14-L16) | **机顶盒型号**　取挑战和门户激活请求中的型号原值；不参与加密签名。仅保存一个定长字符串，运行时不写闪存。 [auth.c L820–902](../src/archive/auth.c#L820-L902) |
| [`stb_ua` L18–20](../config/user.conf.example#L18-L20) | **机顶盒 User-Agent**　抓包请求头中的完整 User-Agent，用于平台 HTTP 和 RTSP 请求；不参与加密签名。仅保存一个定长字符串，运行时随 HTTP 头和临时媒体配置使用。 [auth.c L660–664](../src/archive/auth.c#L660-L664) |
| [`lan_ip` L22–24](../config/user.conf.example#L22-L24) | **机顶盒局域网 IPv4**　设备在家里网络中的地址。仅保存一个定长字符串，不修改系统网络。 [config.c L122–234](../src/config/config.c#L122-L234) |
| [`mac` L26–28](../config/user.conf.example#L26-L28) | **机顶盒网卡地址**　用来标识设备的网卡。仅保存一个定长字符串，运行时不写闪存。 [config.c L122–234](../src/config/config.c#L122-L234) |
| [`stb_ip` L30–32](../config/user.conf.example#L30-L32) | **机顶盒业务 IPv4**　不参与加密签名。按抓包中登录表单的 StbIP 如实填写。仅保存一个定长字符串，不修改设备网卡或系统路由。 [config.c L122–234](../src/config/config.c#L122-L234) |
| [`serterminalno` L34–36](../config/user.conf.example#L34-L36) | **业务终端编号**　不参与加密签名。按抓包中的 serterminalno 如实填写，示例 105 不应照抄。仅保存一个定长字符串，运行时不写闪存。 [config.c L122–234](../src/config/config.c#L122-L234) |
| [`easip` L38–40](../config/user.conf.example#L38-L40) | **业务入口 IPv4**　不参与加密签名。按抓包中登录请求地址的 easip 如实填写。仅保存一个定长字符串，不修改设备网卡或系统路由。 [config.c L122–234](../src/config/config.c#L122-L234) |
| [`networkid` L42–44](../config/user.conf.example#L42-L44) | **业务网络编号**　不参与加密签名。按抓包中登录请求地址的 networkid 如实填写。仅保存一个定长字符串，运行时不写闪存。 [config.c L122–234](../src/config/config.c#L122-L234) |
| [`des_key` L46–48](../config/user.conf.example#L46-L48) | **业务密钥**　用于本次身份核验，应由授权人员保管。保存一个定长字符串，运行时不写闪存。不要上传真实密钥。 [config.c L122–234](../src/config/config.c#L122-L234) |

### 九、怎样照顾老路由器的内存和闪存

#### 客厅看直播，卧室看回放，路由器得记住多少东西？

先算一笔最容易算错的账。两台电视各看了两个小时，路由器里会存下四个小时的录像吗？不会。它一边接收，一边往电视送，手里只需暂时留一小段。两台电视同时开着，要给两路视频都留周转的地方。再留一点位置给节目单和台标。

`clients` 是画面路数，`aux_clients` 是总连接上限额外加的余量，取节目表和图片也会占连接。默认一个媒体工作进程。下面列的是可用容量上限，池子按需增长。桌面档不适合直接装在老路由器上。

| 档位      | 播放与余量   | 普通池条数 | 普通池与批量池的容量    |
| ------- | ------- | ----- | ------------- |
| 64 MiB  | 2 + 4   | 1024  | 1.5 + 1.5 MiB |
| 128 MiB | 4 + 6   | 2048  | 3 + 3 MiB     |
| 256 MiB | 8 + 8   | 4096  | 6 + 6 MiB     |
| 桌面      | 80 + 24 | 65536 | 96 + 96 MiB   |

每条普通缓冲是 1536 字节。64 MiB 档按 `1024 × 1536` 得到 1,572,864 字节。批量池每块 65,536 字节，最多 `max(4, 普通池字节数整除 65536)` 块，该档共 24 块。控制池另计 `256 × 1536 = 384 KiB`。桌面控制池上限 6 MiB。每增加一个工作进程，都增加一套池。元数据、套接字、线程栈、压缩工作区以及其他系统服务仍需内存。每连接的 256 KiB 是线程栈预留空间，不能直接当成物理内存已用量。

对应代码见 [server.c · serve L269–392](../src/gateway/server.c#L269-L392) · [third_party/rtp2httpd/src/buffer_pool.h L9–24](https://github.com/stackia/rtp2httpd/blob/ec7808b813d4595dff890713993bc46b82f72fc2/src/buffer_pool.h#L9-L24) · [third_party/rtp2httpd/src/buffer_pool.c L291–298](https://github.com/stackia/rtp2httpd/blob/ec7808b813d4595dff890713993bc46b82f72fc2/src/buffer_pool.c#L291-L298) · [third_party/rtp2httpd/src/send_queue.c L48–62](https://github.com/stackia/rtp2httpd/blob/ec7808b813d4595dff890713993bc46b82f72fc2/src/send_queue.c#L48-L62)。

#### 把七天节目单缩成三天，值得吗？

在这次样本里，少四天只省下约 200 KiB，却让用户少了四天可以翻。老路由器上建议先少留两天未来预告，再考虑减少历史天数。

以 12 月 15 日 04:30 的真实 XMLTV 为例。按节目开始日期筛选，用 gzip 等级 6 重压，按 4 KiB 页向上取整。原文件展开是 7,993,766 字节，压缩后为 570,887 字节，减少约 92.86%。这是文件大小，不能当作进程内存。

| 历史  | 预告 1 天  | 预告 2 天  | 预告 3 天  |
| --- | ------- | ------- | ------- |
| 7 天 | 476 KiB | 520 KiB | 560 KiB |
| 5 天 | 380 KiB | 420 KiB | 460 KiB |
| 3 天 | 280 KiB | 320 KiB | 360 KiB |
| 1 天 | 172 KiB | 212 KiB | 256 KiB |

各档推荐先留七天历史。预告从三天减到一天，本次省 84 KiB。还不够，再把历史从七天减到三天，另省约 196 至 200 KiB，但电视里会少四天可选节目。模板给的是另一批样本的约数。缩短历史不会改变平台保存录像的期限。

64 MiB 档台标预算为 512 KiB，不能同时留住全套约 1.41 MiB 的图。模拟负载实际留下 41 张，剩余图片再次需要时再下载。若每台电视都能直达专网，可以选 `direct`。有外网设备时统一使用 `cache` 最容易维护。

#### 每天存节目单，会不会把路由器的闪存写坏？

可以把内存想成一块白板，关了电字就没了。闪存像一本留底的笔记本，关了电还能翻。经常擦了重写的节目单放在白板上，重启后再取一份。需要长期留下的设置才记到本子上。

路由器版读取配置时检查 `/tmp` 和运行目录是否为 tmpfs。可以把 tmpfs 理解成用内存搭出来的临时文件柜，断电就清空。节目表、媒体进程配置和套接字留在这里。会话和台标缓存留在进程内。安装、修改配置和另行启用持久日志仍可能写闪存。桌面版默认的 `run` 在配置目录下，不保证驻留在内存里。

**当前代码仍会写临时文件。** 节目表每次成功都写临时文件并重命名，更新期间新旧文件会短暂共存。不能承诺“相同内容零写入”。保护路由器闪存主要靠把日常运行目录放在内存文件系统中。

对应代码见 [config.c · configure L346–442](../src/config/config.c#L346-L442) · [catalog.c · build_catalog L245–329](../src/channel/catalog.c#L245-L329) · [guide.c · inspect L175–204](../src/epg/guide.c#L175-L204) · [guide.c · guide_build L206–222](../src/epg/guide.c#L206-L222)。

#### 64 MiB 压力测试怎样读

测试把网关、媒体进程、假平台、模拟播放器和采样工具放进同一台限制为 64 MiB 的 Linux 容器。根目录只读，`/tmp` 限 12 MiB。两路模拟 RTSP 连续收包，第三路按预期收到 503。其间请求 118 路台标，刷新三次包含 56,426 条模拟记录的节目表。

就像给一家人算水电费，同名的邻居不能算进来，家里人的名字太长也不能漏掉。脚本从实际启动的进程号出发，逐层找子进程，不依靠可能被系统截短的程序名。主程序或媒体子进程没有采到，整轮就报错。共享物理内存按使用者分摊，这种统计叫 PSS。

| 这次 ARM64 容器实测        | 采样峰值                   |
| -------------------- | ---------------------- |
| 网关主程序                | 2,551 KiB              |
| 媒体子进程合计              | 1,640 KiB              |
| 主程序和子进程一起算           | 4,191 KiB              |
| 加上运行文件和容器内的网络套接字     | 5,027 KiB，约 4.91 MiB   |
| 整个容器，包括模拟平台、播放器和测试工具 | 20,776 KiB，约 20.29 MiB |

每一项在 182 个采样点里取最大值。合计先在同一时刻相加，再找峰值。两路同时播放、第三路被拒和三次刷新都符合预期。这些数字只代表这轮短时模拟，实际路由器还要测无线转发、处理器负载和两路高码率节目。详见[本机线路验收](#第四部分-实际测到了什么)。

对应代码见 [tools/router-test.sh L1–19](../tools/router-test.sh#L1-L19) · [router.py · process_pss L71–102](../tests/router.py#L71-L102) · [router.py · sample L105–126](../tests/router.py#L105-L126) · [router.py · exercise L129–251](../tests/router.py#L129-L251)。

---

## 第四部分 实际测到了什么

### 十、把真实资料填进去，在本机接上天津联通线路

本次不是用模拟节目做演示。2026 年 12 月 15 日，我们在本机天津联通开发网络上，重新编译了当前工程，把本户真实认证资料填入私有配置，再启动网关，请它实际收直播和回看视频。

把过程想成去柜台办业务。先带齐本户资料，平台核对后发临时通行证；拿到通行证，网关再整理频道和节目时间，最后替播放器取回视频。这次四步都实际走了。**登录成功不等于每次播放都成功，下面分别列出结果。**

#### 10.1 这次运行的到底是哪一份程序？

| 核对项    | 本次实际情况                                                               |
| ------ | -------------------------------------------------------------------- |
| 代码基线   | `82dcf93`，本次编译未修改业务代码                                                |
| 开发机    | macOS 15.4.1，Apple Silicon arm64                                     |
| 编译器    | Apple Clang 17.0.0，Release 原生构建                                      |
| 编译与回归  | `tools/build.sh` 完成，四组 CTest 全部通过，用时 36.07 秒                         |
| 正式程序   | `dist/macos-arm64/bin/iptv-gateway` 和同目录 `rtp2httpd`，均为 Mach-O arm64 |
| 本机安装位置 | `~/.local/lib/iptv-gateway/`                                         |
| 服务     | 当前登录用户的 LaunchAgent `local.iptv-gateway`                             |
| 本次播放策略 | 最多两路；IPv4 `127.0.0.1:31090`，IPv6 `[::1]:31096`；台标使用内存缓存              |

编译产物和安装后的两个文件逐一核对，SHA-256 相同。也检查了二进制中没有本户账号、设备编号、MAC、业务密钥和两个机顶盒地址的明文值。真实资料通过运行时配置读取，不需要编进程序。

对应代码见 [tools/build.sh L1–17](../tools/build.sh#L1-L17) · [service.py · main L78–135](../deploy/macos/service.py#L78-L135) · [main.c · main L106–145](../src/main.c#L106-L145)。

#### 10.2 后续维护时，真实资料到哪里改？

| 文件或目录                                             | 用户怎么理解、怎么维护                             |
| ------------------------------------------------- | --------------------------------------- |
| `~/.config/iptv-gateway/user.conf`                | 本户真实认证和设备资料（当前版本十一项）。运行时读取这里，后续只在本机修改这一份，不要提交 Git |
| `~/.config/iptv-gateway/defaults.conf`            | 端口、允许网段、并发、台标和节目单等应用策略                  |
| `~/.config/iptv-gateway/viewer.token`             | 播放器访问 IPv6 等受保护入口所需的家庭令牌，不是运营商认证密钥      |
| `~/.config/iptv-gateway/run/`                     | 节目单、频道快照、管理套接字和媒体临时配置，由程序维护             |
| `~/.config/iptv-gateway/launch.log`               | 本机服务日志，排查时查看，不随工程公开                     |
| `~/Library/LaunchAgents/local.iptv-gateway.plist` | macOS 启动项，指定已安装程序和上述配置目录                |

2026 年 12 月 15 日这次运行从 `iptv` 目录提取了当时已有的九项真实资料，并与其中的部署配置逐项核对一致，再按本项目的注释模板写入 `user.conf`。没有导入 Cookie、Authenticator、SID 或现成回看链接。私有目录权限为 `0700`，配置及令牌为 `0600`。首次上线后 `auth=ready`，说明这九项已经实际参与当时的挑战和登录。

当时的机顶盒型号和 User-Agent 仍写在程序里，没有放进 `user.conf`。本版本已把这两项改为必填，并由首次鉴权抓包生成；上述 12 月 15 日的九项运行不能当作十一项配置的实测记录。升级后需要用新版抓包工具重新生成配置，再在本户线路验证登录、回看和 RTSP 请求。

`stb_ip`、`serterminalno`、`easip`、`networkid`、`stbtype` 和 `stb_ua` 不参与加密签名，却仍是平台登录和媒体请求需要提交的资料，应按本户首次鉴权抓包填写。填哪些项、每项在哪一步使用，见[第三章](#三网关和平台怎么说话)。

修改资料前先停服务，保存后检查配置，再启动。把下面的路径替换成你实际存放仓库的位置，本机仓库在 `~/iptv-gateway`。

```sh
python3 ~/iptv-gateway/deploy/macos/service.py stop
# 在本机编辑 ~/.config/iptv-gateway/user.conf 或 defaults.conf
~/.local/lib/iptv-gateway/iptv-gateway check -C ~/.config/iptv-gateway
python3 ~/iptv-gateway/deploy/macos/service.py start
python3 ~/iptv-gateway/deploy/macos/service.py status
```

`check` 只核对本地格式，启动后还要看 `auth=ready`。只改完文件而不重启，正在运行的进程不会重新读入认证资料。

对应代码见 [config.c · parse L122–234](../src/config/config.c#L122-L234) · [config.c · configure L346–442](../src/config/config.c#L346-L442) · [auth.c · try_auth_dynamic L820–902](../src/archive/auth.c#L820-L902) · [auth.c · finish_login L715–818](../src/archive/auth.c#L715-L818)。

#### 10.3 频道、节目单和台标拿到了什么？

这次主动请求平台刷新节目单，等更新完成后再做全量播放检查。刷新后的 `epg_age` 约一秒，排除了只靠留存节目单判断平台可用的情况。

| 项目          | 本次结果                                                   |
| ----------- | ------------------------------------------------------ |
| 官方频道目录      | 118 路                                                  |
| 节目单         | 118 个频道、56,072 条节目，覆盖 12 月 8 日至 18 日                   |
| 带回看入口的频道    | 115 路                                                  |
| 本次未列回看的频道   | 719 号 4K 直播频道、256 号发现之旅、645 号精彩影视                      |
| 能选出已播完的回看时段 | 115/115，均附带明确的开始和结束时间                                  |
| 台标          | 118 路都可取图，共享去重后缓存 116 张，图片本体合计 1,482,293 字节，约 1.41 MiB |
| 双栈一致性       | IPv4、IPv6 的频道身份、回看标记、节目单、台标对应关系一致                      |
| 入口令牌        | IPv6 不带令牌或带错误令牌，节目单、播放列表及视频请求均按预期返回 401                |

118 路频道不代表要缓存 118 张不同的图。有的频道共用台标，程序按图片来源去重，所以“118 路能显示”和“116 张缓存”可以同时成立。节目单里有七天历史，也不自动代表七天的每一档视频都已验收。

对应代码见 [verify.py · main L106–318](../tools/verify.py#L106-L318) · [logo.c · logo_stats L59–77](../src/logo/logo.c#L59-L77) · [access.c · allowed L27–40](../src/auth/access.c#L27-L40)。

#### 10.4 全频道拉流，第一次就全过了吗？

全量测试在北京时间 14:35 至 14:39 进行。每路至少读取 188,000 字节，按 188 字节一个传输包检查同步字节；回看只选已经结束、时长有效的真实节目，缺排期不会改请求直播。

| 入口   | 直播                      | 回看                       |
| ---- | ----------------------- | ------------------------ |
| IPv4 | 117/118，通过之外有 1 路返回 503 | 105/115，通过之外有 10 路返回 503 |
| IPv6 | 118/118                 | 115/115                  |

**第一轮全量验收未通过。** 不是把没收到的视频算成功，也没有把复测结果填回第一轮。直播失败的是 301 号天津卫视高清；回看失败的平台号为 41、357、653、649、647、38、356、379、418、651，均为 IPv4 请求。没有因缺少节目时间跳过的回看项。

代表性频道另用 `ffprobe` 识别编码、分辨率和音轨。天津新闻高清及天津卫视高清回看为 H.264、1920×1080、AAC；天津卫视 4K 和 719 号 4K 直播为 HEVC、3840×2160、MP2；CCTV-4K 为 HEVC、3840×2160、AAC。识别出这些信息，说明收到的不是只有 HTTP 200 的空响应。

对应代码见 [verify.py · get L31–39](../tools/verify.py#L31-L39) · [verify.py · inspect_video L42–82](../tools/verify.py#L42-L82) · [verify.py · catchup_query L85–103](../tools/verify.py#L85-L103)。

#### 10.5 失败项单独再试，结果怎样？

随后在 14:39 至 14:42，把失败的 11 项逐项重新请求。每次先等网关活跃播放数归零，再间隔约 3.5 秒，让前一路结束。**11/11 都取到有效视频包。** 回看沿用同一批已结束节目的起止时间，复测时没有更换认证资料或重编译程序。

这说明失败项并非完全不能播放，也不能因此把第一轮的 503 抹掉。IPv4 与 IPv6 只是播放器访问网关的两种入口，不能据此断言联通专网的一种 IP 协议更稳定。当前证据还不足以把原因归到平台瞬时拒绝、视频源等待或快速切换时的连接回收中的某一项。

另外，选择天津卫视高清和天津卫视 4K，分别从 IPv4、IPv6 请求直播和回看，共八个代表性样本。除了识别编码，还让解码器实际输出视频帧，结果见本节末尾。部分截取片段开头有解码诊断，因此这轮不能当成零丢包或长时间无卡顿的证明。

为了验证“回看”不是偷偷变成直播，再对天津卫视高清做了两组明确日期的请求。

| 请求的历史节目时间，北京时间              | IPv4   | IPv6   | 收到的内容格式             |
| --------------------------- | ------ | ------ | ------------------- |
| 12 月 14 日 18:14–18:30，16 分钟 | 取得有效视频 | 取得有效视频 | H.264，1920×1080，AAC |
| 12 月 8 日 18:12–18:30，18 分钟  | 取得有效视频 | 取得有效视频 | H.264，1920×1080，AAC |

这两组测试明确传了过去的开始和结束时间。请求日期与视频能取到已经核实，尚未逐帧对照真实节目画面与标题，不能把它扩展成所有频道七天内每一档节目都通过。

需要在本机重跑全量检查时，可以执行以下命令。正常返回 `PASS` 才表示该轮所选项目全过，本次首轮因上述 503 返回未通过。

```sh
cd ~/iptv-gateway
python3 tools/verify.py -C ~/.config/iptv-gateway \
  --full --probe 301,302,658,646,719 \
  --expected 118 --catchup 115 --expected-logos 118
```

这里 `--expected-logos 118` 检查的是频道里可访问的台标链接数量；去重后的内存图片数量另外看 `image_count=116`，两者不能混用。

帧数核对在 14:42 至 14:43 完成。八个样本全部由解码器明确输出 30 帧，共 240 帧，均正常退出。这是短片段的实际解码结果，不是仅凭识别到分辨率判定可解码。

#### 10.6 现在可以怎样使用，结论到哪一步？

本机服务已经部署并保持运行。电脑上的播放器可以导入下面的 IPv4 列表。

```text
http://127.0.0.1:31090/playlist.m3u
```

IPv6 使用 `http://[::1]:31096/playlist.m3u?token=你的家庭令牌`，从本机 `viewer.token` 读取令牌，不要把实际链接写进报告。当前监听地址用于本机验收；客厅电视访问要按第七章设置网关内网地址和允许网段。

本次确认了真实资料读取、平台挑战登录、官方目录、实时刷新节目单、内存台标、双栈拉流和代表性视频解析。首次全量仍出现 503，短时复测不能替代稳定性验收。跨天会话更新、连续数日观看、实体 OpenWrt 路由器、公网手机及域名端口转发不属于本轮已通过项目。

本地保留了本次全量日志、失败项复测、节目单快照、运行状态、时间及二进制摘要，文件权限按私有资料管理。报告只公布统计和频道、时间等业务测试信息，不公布真实认证值、家庭令牌或运营商媒体地址。

发布前审计仍对文档中的内网地址、网卡地址和凭据格式示例给出人工复核提示。本次扫描没有报告本户真实配置值或本次二进制的命中。工程尚未据此标记为可以直接公开发布，真实运行配置和本地测试记录继续留在私有目录。

## 第五部分 工程文件与编译产物

本清单逐项列出项目自行维护的文件。第三方源码以两个 Git 子模块管理，模块内部的文件按上游自己的目录组织。发布后的二进制在仓库根目录的 dist 中，私人配置和服务日志在各平台的安装目录。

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
| `src/gateway/server.c`      | 双栈监听、请求分发、并发控制和状态接口         |
| `src/logo/logo.c`           | 台标直连地址生成、内存缓存和图片响应          |
| `src/platform/platform.h`   | 天津联通业务数据结构与平台接口             |
| `src/platform/stations.inc` | 内置频道映射，包括平台号、显示号、节目单编号和直播数据 |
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
| `deploy/openwrt/build.sh`                                      | 在 SDK 中交叉编译、核对 ELF 架构并制作 IPK  |
| `deploy/openwrt/iptv-gateway.init`                             | OpenWrt 的 procd 启动脚本          |
| `deploy/openwrt/sdk.lock`                                      | 固定各路由器目标的 SDK 版本和 SHA-256     |
| `third_party/rtp2httpd/`                                       | 媒体收流子模块，处理组播与 RTSP            |
| `third_party/zlib/`                                            | 压缩库子模块，用于节目单压缩和解压             |
| `third_party/patches/rtp2httpd/0001-zx-frame.patch`            | 增加本线路媒体使用的 ZX 帧处理             |
| `third_party/patches/rtp2httpd/0002-multicast-timeout.patch`   | 调整组播超时处理                      |
| `third_party/patches/rtp2httpd/0003-log-redaction.patch`       | 限制媒体日志中的敏感请求信息                |
| `third_party/patches/rtp2httpd/0004-router-control-pool.patch` | 降低路由器媒体控制缓冲的分配开销              |

### 构建与验收代码

| 路径                          | 用途                           |
| --------------------------- | ---------------------------- |
| `tools/Builder.Dockerfile`  | 为 Linux 和 OpenWrt 构建准备容器工具链  |
| `tools/audit.py`            | 检查源码、Git 对象和发布产物中的敏感数据       |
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
| `tests/auth_protocol.py`    | 使用本地模拟平台检查会话建立和更新            |
| `tests/forward.py`          | 验证 HTTPS 代理与双栈网关入口的连接        |
| `tests/integration.py`      | 离线验证网关的配置、频道、媒体和双栈接口         |
| `tests/media-timeout.patch` | 给媒体测试使用的超时时间补丁               |
| `tests/router.py`           | 模拟 64 MiB 设备、并发播放和内存采样       |
| `tests/rtsp.py`             | 验证媒体组件对 RTSP 和两种 ZX 封装的处理    |
| `tests/unit.c`              | 检查时间、索引和频道号等纯逻辑              |

### 成品目录与内存档

| 成品目录                          | 系统、CPU 或 SDK 目标                                          | 内存档     |
| ----------------------------- | -------------------------------------------------------- | ------- |
| `dist/macos-arm64/`           | macOS Apple Silicon                                      | desktop |
| `dist/macos-amd64/`           | macOS Intel x86-64                                       | desktop |
| `dist/linux-arm64/`           | Linux AArch64，glibc                                      | desktop |
| `dist/linux-amd64/`           | Linux x86-64，glibc                                       | desktop |
| `dist/openwrt-mt7620-64mib/`  | OpenWrt 23.05.5 ramips/mt7620，mipsel_24kc                | 64 MiB  |
| `dist/openwrt-mt7621-64mib/`  | OpenWrt 24.10.2 ramips/mt7621，mipsel_24kc                | 64 MiB  |
| `dist/openwrt-mt7623-64mib/`  | OpenWrt 24.10.2 mediatek/mt7623，arm_cortex-a7+neon-vfpv4 | 64 MiB  |
| `dist/openwrt-filogic-64mib/` | OpenWrt 24.10.2 mediatek/filogic，aarch64_cortex-a53      | 64 MiB  |

四个 IPK 的文件名按成品目录对应如下。

| 成品目录                          | 安装包文件                                               |
| ----------------------------- | --------------------------------------------------- |
| `dist/openwrt-mt7620-64mib/`  | `iptv-gateway_1.1.0-1_mipsel_24kc.ipk`              |
| `dist/openwrt-mt7621-64mib/`  | `iptv-gateway_1.1.0-1_mipsel_24kc.ipk`              |
| `dist/openwrt-mt7623-64mib/`  | `iptv-gateway_1.1.0-1_arm_cortex-a7+neon-vfpv4.ipk` |
| `dist/openwrt-filogic-64mib/` | `iptv-gateway_1.1.0-1_aarch64_cortex-a53.ipk`       |

每个桌面目录中的 `bin/iptv-gateway` 是主程序，`bin/rtp2httpd` 是配套媒体程序，运行时两者应留在同一目录。`share/iptv-gateway/LICENSES/rtp2httpd.txt` 和 `share/iptv-gateway/LICENSES/zlib.txt` 随桌面成品附带各自的第三方许可。每个 OpenWrt 成品目录有一个 IPK，内含这两个程序、procd 启动脚本、命令入口和许可。`dist/SHA256SUMS` 列出发布压缩包和各目标 IPK 的摘要，可在 `dist` 中执行 `shasum -a 256 -c SHA256SUMS`。

同一系统、同一 CPU 架构及 ABI 兼容的设备可以使用同一套二进制。64、128、256 MiB 是 `init` 生成配置时采用的默认策略。相同目标按不同档位编译，嵌入的配置内容会变，所以主程序的文件摘要可能不同。运行时使用设备上已有的 `defaults.conf`，换包或再次运行 `init` 会保留原配置。内存较大的同目标路由器可以安装 64 MiB 包，按需调整配置。较小设备应选保守设置，实际用量还取决于码率、同时播放路数和系统余量。

| 初始化档位   | 同时播放 | 台标缓存预算  | 预告天数 | 历史排期天数 |
| ------- | ----:| -------:| ----:| ------:|
| 64 MiB  | 2    | 512 KiB | 1    | 7      |
| 128 MiB | 4    | 1 MiB   | 2    | 7      |
| 256 MiB | 8    | 1.5 MiB | 3    | 7      |
| desktop | 80   | 2 MiB   | 3    | 7      |

desktop 档面向 macOS 和 Linux 主机，不设一个固定内存档。64 MiB 是路由器整机内存的目标档，表中并发数是初始配置上限，持续承载能力要按实际设备测量。选 IPK 时还要核对 SDK 目标及固件的包架构。mt7620 和 mt7621 的包文件名相同，通过目录区分。更高档可用 `MEMORY_PROFILE=128 tools/openwrt.sh filogic` 或 `MEMORY_PROFILE=256 tools/openwrt.sh filogic` 生成，分别输出到对应的 `128mib` 或 `256mib` 目录。

Git 保存源码、脚本、文档、许可和子模块引用。本机的成品和校验清单由构建生成，保留在 `dist/`。再次编译时，工具会生成临时 `build/` 目录。

<!-- file-inventory:end -->
