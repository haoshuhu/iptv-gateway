# K2P B1（BCM47189 / Cortex-A7 单核）4K 中转开销实测与 splice 优化

> 这是性能分支的真机记录。v1.2.0 合并时复用了统一的 HTTP 响应解析和首包检查，补上管道回退处理及超高清并发限制。下文数据来自分支测试，最终配置请看[技术说明](IPTV-TECH-SHARE.md)。

2026-12-19，基于 `main@fe0f280`，设备为 OpenWrt 25.12-SNAPSHOT、`arm_cortex-a9`、
118,576 kB 可用内存、无 swap、无 cpufreq。只测 IPv4 局域网播放，所有测试前
`/health.active=0`，每轮 `active_max` 与本轮发起的流数一致（没有其他访问者）。

## 问题

新版 `/tv` 对 rtp2httpd 的本地 HTTP 响应走通用 `relay()`：解析响应头，然后
`fread()` 到主进程的 12 KiB 缓冲，再 `write()` 给客户端。旧版 tokend 是给
播放器 302 到 5140 上的 rtp2httpd，播放器直接连接媒体进程，没有主网关这一跳。
在单核 K2P 上这一跳的开销很明显。

## 测量方法

- 在 `/tmp` 放一个静态 C 采样器，直接读 `/proc/meminfo`、`/proc/stat`、
  `/proc/<pid>/stat`，每秒采样。空闲时自身 CPU 开销约 0.55%（此前用
  「每秒开一个 SSH exec」采样的版本本身占 15–24%，会改变结果，已弃用）。
- PC 侧并发拉取选定的不同 4K 频道，丢弃数据并检查每 188 字节的 TS 同步字节；
  同时由 PC 每秒请求一次 `/health`（仅 353 字节 JSON），确认 `active` 与本轮
  发起数一致。
- 4K 直播选 658（天津卫视4K，入流约 26–40 Mbps）、668（CCTV-16 4K）、
  646（CCTV-4K）、648（广东卫视4K）。4K 回看用 EPG 中已结束的节目窗口。

### 候选配置的结论

在改动代码前先把 `clients` 4→8、`aux_clients` 6→8、`buffers` 2048→4096
或 16384、`recv_buffer` 512 KiB→1 MiB 都试过（含旧版配置原有的
`buffers=16384`、`maxclients=8`、`udp-rcvbuf=1 MiB`）：

- 单路 4K：26.3 Mbps → 26.1 Mbps（没有收益）
- 2 路 4K：3.2 Mbps/路 → 3.2 Mbps/路（没有收益）
- 内存虽然还有约 40 MiB `MemAvailable`，但瓶颈不是内存，而是 CPU/softirq。

所以**这些 128 MiB 档默认缓冲值不是必须改的**；本次不把它们写进配置改动。

## 前后对比（同为 `clients=4, buffers=2048, recv_buffer=512 KiB, workers=1`）

| 场景 | 总吞吐 | CPU 忙（/proc/stat 平均） | 主要 CPU | 健康检查 p95 | 结果 |
|---|---:|---:|---|---:|---|
| 新版基线，1×4K 直播 | 26.3 Mbps | 93.9% | softirq 55.3%，gateway 45.8% ticks，rtp2httpd 36.0% ticks | 42 ms | 200，TS 0 错 |
| 新版基线，2×4K 直播 | 6.4 Mbps（3.2/路） | 94.7% | softirq 76.7% | 170 ms | 都 200，但速度不够 4K |
| 旧版直连，1×4K 直播 | 38.4 Mbps | 91.3% | 只有 rtp2httpd（64.2% ticks）；softirq 54.7% | — | TS 同步异常 21 字节* |
| 旧版直连，2×4K 直播 | 13.6 Mbps（6.9/6.8/路） | 96.2% | softirq 76.2% | — | 都 200，但远低于 4K 码率 |
| **本补丁 splice，1×4K 直播** | **39.6 Mbps** | **76.3%** | gateway 25.0% ticks，rtp2httpd 35.0% ticks；softirq 47.8%，idle 23.5% | 33 ms | 200，TS 0 错 |
| **本补丁 splice，2×4K 直播** | 11.2 Mbps（5.5/5.7/路） | 95.7% | softirq 76.9% | 106 ms | 都 200，但仍扛不住 2 路 |
| 本补丁 splice，1×4K 回看（RTSP） | 40.1 Mbps | 56.4% | — | 19 ms | 200，TS 0 错 |

\* 旧二进制在它的直连测试里同时出现 TS 同步字节异常（1 路 21 个、2 路各 4 个）；
所以旧直连只可作性能参考，不能当成完全等价的画质/完整性基线。新版两个路径
TS 同步均 0 异常。

补充：
- 本补丁 + 旧版大缓冲（`buffers=16384, recv_buffer=1 MiB`）2 路 4K 仍是
  5.5/5.6 Mbps、CPU 94.3%，没有额外收益。
- 最终配置下 **1×4K + 1×1080p 直播** 可同时满速：39.9 + 9.9 Mbps，CPU 89.2%，
  health p95 47 ms。
- 最终配置下 **4×4K 同时开**：4 路都能建立（200），但合计仅约 0.6 Mbps、
  CPU 97.5%、softirq 占绝大部分；health p95 327 ms（路由器没有死机，但画面
  无法正常观看）。因此 `clients` 保留 4 并不能意味着能同时看 4 路 4K。

## 改动

`src/stream/transport.c`：

- 对 url 以 `rtp://` 或 `rtsp://` 开头的本地 rtp2httpd 响应增加
  `relay_local_splice()` 快路径。
- 逐字节读取 HTTP 响应头（避免 stdio 预读吃掉 body），校验 200、读取并校验
  首 188 字节 TS 包；然后发送原响应头并把首包发给客户端。
- 其余数据用 `splice(2)` 经 pipe 从 Unix socket 零拷贝送到客户端 socket，
  不再经过用户态 12 KiB 缓冲。rtp2httpd 的流响应没有 `Content-Length` /
  `Transfer-Encoding`（close-delimited），所以可安全这样做。
- 非 200 状态码沿用原来的错误映射（503 原样，其他非 200 → 502）；
  `http://` 的远端上游仍走原来的通用 relay，行为不变。
- 因为不经过用户态缓冲，`stopping` 时会直接关闭两端；和原 relay 一样没有
  额外的 keep-alive 承诺。

## 结论 / 待讨论

- `splice` 把新版单路 4K 吞吐从 26.3 Mbps 提到 39.6 Mbps（约 +50%），
  CPU 忙从 93.9% 降到 76.3%，已经达到/略高于旧版直连的 38.4 Mbps。
  1 路 4K + 1 路 1080p 也能同时满速。
- **2 路以上 4K 的瓶颈在内核网络栈的 softirq**：2 路时 softirq 占 77%、
  CPU 已满但总吞吐掉到约 11 Mbps。旧版直连同样会被这条单核上限卡住
  （2 路 13.6 Mbps，softirq 76%）。要支持多路 4K，仅靠配置或这个用户态
  中转优化不够；需要硬件加速/多核设备/降低入流处理成本等其他方向。
- 配置改动没有写入本轮提交的代码。设备上的 `defaults.conf` 只调大了
  `logo_max_bytes=2 MiB`（可放下实际约 1.41 MiB 的全量台标），并设置
  `min_channels=100`、`min_programmes=20000` 作为 EPG 质量护栏；其余恢复
  基线值。这些是配置，不在仓库里。
