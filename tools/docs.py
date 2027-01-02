#!/usr/bin/env python3
"""Rebuild source links, configuration tables and Markdown checks."""

import argparse
import ast
import re
import subprocess
from pathlib import Path
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
DOC = ROOT / "docs/IPTV-TECH-SHARE.md"
README = ROOT / "README.md"


def link(name, start, end, title=None):
    assert 1 <= start <= end <= len((ROOT / name).read_text().splitlines()), name
    label = (title or name) + f" L{start}" + (f"–{end}" if start != end else "")
    url = "../" + name
    if name.startswith(("third_party/rtp2httpd/", "third_party/zlib/")):
        _, module, file = name.split("/", 2)
        path = "third_party/" + module
        sha = subprocess.check_output(
            ["git", "ls-files", "-s", path], cwd=ROOT, text=True
        ).split()[1]
        repo = {"rtp2httpd": "stackia/rtp2httpd", "zlib": "madler/zlib"}[module]
        url = f"https://github.com/{repo}/blob/{sha}/{file}"
    return f"[{label}]({url}#L{start}" + (f"-L{end}" if end != start else "") + ")"


def ref(item):
    name, _, key = item.partition("@")
    text = (ROOT / name).read_text()
    if not key:
        return link(name, 1, len(text.splitlines()))
    if re.fullmatch(r"\d+-\d+", key):
        return link(name, *map(int, key.split("-")))
    if name.endswith(".py"):
        func = next(n for n in ast.parse(text).body if getattr(n, "name", None) == key)
        start, end = func.lineno, func.end_lineno
    else:
        match = re.search(
            r"^[\w *]+\b" + re.escape(key) + r"\s*\([^;{}]*\)\s*\{", text, re.M
        )
        if not match:
            raise ValueError(item)
        start = text.count("\n", 0, match.start()) + 1
        end = next(
            i
            for i, line in enumerate(text.splitlines(), 1)
            if i >= start and (line == "}" or (i == start and line.endswith("}")))
        )
    return link(name, start, end, f"{Path(name).name} · {key}")


def config():
    spec = (ROOT / "src/gw.h").read_text()
    names = set(re.findall(r"X\((\w+),", spec))
    ranges = {
        k: (lo, hi.replace("MAX_ROWS", "512"))
        for k, lo, hi in re.findall(r"X\((\w+), (-?\d+), (\w+)\)", spec)
    }
    code = {
        str(p.relative_to(ROOT)): p.read_text().splitlines()
        for p in sorted((ROOT / "src").rglob("*.c"))
    }
    preferred = {
        "host4": "src/gateway/server.c@listener",
        "host6": "src/gateway/server.c@listener",
        "lan": "src/auth/access.c@playback_access",
        "interface": "src/auth/access.c@origin",
        "iptv_interface": "src/common/common.c@bind_iptv_interface",
        "suffix6": "src/auth/access.c@origin",
        "port4": "src/gateway/server.c@listener",
        "port6": "src/gateway/server.c@listener",
        "diagnostics": "src/gateway/server.c@diagnostics_allowed",
        "access4": "src/auth/access.c@playback_access",
        "access6": "src/auth/access.c@playback_access",
        "public_base4": "src/auth/access.c@origin",
        "public_base6": "src/auth/access.c@origin",
        "runtime": "src/config/config.c@configure",
        "clients": "src/gateway/server.c@serve",
        "aux_clients": "src/gateway/server.c@serve",
        "buffers": "src/stream/media.c@start_media",
        "workers": "src/stream/media.c@start_media",
        "recv_buffer": "src/stream/media.c@start_media",
        "max_files": "src/main.c@run",
        "timeout": "src/stream/transport.c@open_source",
        "refresh": "src/scheduler/timer.c@scheduler",
        "net_retry": "src/scheduler/timer.c@source_delay",
        "channel_numbers": "src/platform/tianjin.c@configure_numbers",
        "operator_retry": "src/archive/auth.c@auth_worker",
        "logo_mode": "src/logo/logo.c@logo_address",
        "logo_max_bytes": "src/logo/logo.c@load_image",
        "logo_ttl": "src/logo/logo.c@load_image",
        "logo_retry": "src/logo/logo.c@load_image",
        "epg_hour": "src/scheduler/timer.c@next_epg",
        "epg_minute": "src/scheduler/timer.c@next_epg",
        "epg_retry": "src/scheduler/timer.c@scheduler",
        "epg_rate_kib": "src/epg/guide.c@guide_write",
        "epg_deadline": "src/epg/guide.c@calendar",
        "epg_days_back": "src/epg/guide.c@calendar",
        "epg_days_ahead": "src/epg/guide.c@calendar",
        "min_channels": "src/channel/catalog.c@build_catalog",
        "min_programmes": "src/epg/guide.c@inspect",
        "max_failures": "src/epg/guide.c@calendar",
        "fallback_offset": "src/playlist/playlist.c@stream_url",
        "default_duration": "src/playlist/playlist.c@stream_url",
        "min_duration": "src/playlist/playlist.c@stream_url",
        "max_duration": "src/playlist/playlist.c@stream_url",
        "utc_offset": "src/config/config.c@configure",
        "log_level": "src/common/common.c@note",
        "user_id": "src/archive/auth.c@try_auth_dynamic",
        "stbid": "src/archive/auth.c@try_auth_dynamic",
        "stbtype": "src/archive/auth.c@try_auth_dynamic",
        "stb_ua": "src/archive/auth.c@stb_ua_header",
        "mac": "src/archive/auth.c@try_auth_dynamic",
        "lan_ip": "src/archive/auth.c@try_auth_dynamic",
        "stb_ip": "src/archive/auth.c@try_auth_dynamic",
        "easip": "src/archive/auth.c@try_auth_dynamic",
        "networkid": "src/archive/auth.c@try_auth_dynamic",
        "serterminalno": "src/archive/auth.c@try_auth_dynamic",
        "des_key": "src/archive/auth.c@try_auth_dynamic",
    }
    groups = {
        "host4": "家庭网络和播放端口",
        "public_base4": "外部访问地址",
        "channel_numbers": "频道号和运行目录",
        "clients": "并发与缓冲",
        "timeout": "网络与重试",
        "logo_mode": "台标",
        "epg_hour": "节目表",
        "fallback_offset": "回看时间与日志",
        "user_id": "私有资料与设备资料",
    }
    roles = {
        "user_id": "区分哪一户开通了电视业务。",
        "stbid": "区分哪一台设备在使用业务。",
        "stbtype": "取挑战和门户激活请求中的型号原值。不参与加密签名。",
        "stb_ua": "抓包请求头中的完整 User-Agent，用于平台 HTTP 和 RTSP 请求。不参与加密签名。",
        "mac": "用来标识设备的网卡。",
        "lan_ip": "设备在家里网络中的地址。",
        "stb_ip": "不参与加密签名。按抓包中登录表单的 StbIP 如实填写。",
        "easip": "不参与加密签名。按抓包中登录请求地址的 easip 如实填写。",
        "networkid": "不参与加密签名。按抓包中登录请求地址的 networkid 如实填写。",
        "serterminalno": "不参与加密签名。按抓包中的 serterminalno 如实填写，示例 105 不应照抄。",
        "des_key": "本户业务密码。网关用它算签名，密码本身不拼进签名原文。",
    }
    lines = []
    for file in ("config/defaults.conf", "config/user.conf.example"):
        public = file.endswith("defaults.conf")
        section = "8.4" if public else "8.5"
        group = 0
        lines.append(f"#### {section} {file}")
        if not public:
            lines.append("")
            lines.append("这十一项初始化时留空。点左列查看虚构示例，按第三章说明填写本户资料。")
        overrides = {}
        desc = cost = ""
        for n, line in enumerate((ROOT / file).read_text().splitlines(), 1):
            if line.startswith("# 【"):
                assert not desc, (file, n, "unmatched comment")
                desc = line[2:]
                first = n
            elif line.startswith("# 开销："):
                cost = line[5:]
            elif re.match(r"^# @\d+ ", line):
                profile, key, value = re.fullmatch(
                    r"# @(\d+) (\w+)=(\d+)", line
                ).groups()
                overrides.setdefault(key, {})[profile] = value
            elif line and not line.startswith("#"):
                key, value = line.split("=", 1)
                assert desc and cost and key in names, key
                names.remove(key)
                if key in ranges:
                    lo, hi = ranges[key]
                    assert f"范围 {lo} 至 {hi}。" in desc, key
                    assert all(
                        int(lo) <= int(v) <= int(hi)
                        for v in [value, *overrides.get(key, {}).values()]
                    )
                uses = [
                    (f, i)
                    for f, src in code.items()
                    if f != "src/config/config.c"
                    for i, s in enumerate(src, 1)
                    if re.search(r"\bcfg\." + key + r"\b", s)
                ]
                if not uses:
                    uses = [
                        (f, i)
                        for f, src in code.items()
                        for i, s in enumerate(src, 1)
                        if re.search(r"\bcfg\." + key + r"\b", s)
                    ]
                use = uses[0]
                custom = preferred.get(key)
                if custom:
                    use = ("@", custom)
                if key in groups:
                    group += 1
                    lines.extend(
                        [
                            "",
                            f"##### {section}.{group} {groups[key]}",
                            "",
                            "| 参数与模板行 | 怎么选，影响什么 |",
                            "|---|---|",
                        ]
                    )
                target = ref(use[1]) if use[0] == "@" else link(*use, use[1])
                code_link = re.sub(r" · [\w]+ L", " L", target)
                desc = desc.replace("；", "。").replace("|", "\\|").replace("【", "**").replace("】", "** ")
                # Bare links in GFM swallow adjacent Chinese punctuation and text.
                desc = re.sub(r"https?://[^\s，。；]+", r"`\g<0>`", desc)
                cost = cost.replace("；", "。").replace("|", "\\|")
                if public:
                    base = f"`{value}`" if value else "留空"
                    setting = "默认 " + base if value else "默认留空"
                    if key in overrides:
                        assert set(overrides[key]) == {"64", "128", "256"}
                        setting = (
                            "桌面 "
                            + base
                            + "，路由器 "
                            + " / ".join(
                                f"`{overrides[key][p]}`" for p in ("64", "128", "256")
                            )
                        )
                    detail = f"{desc} {setting}。{cost}"
                else:
                    # Document the role, never copy a local value or key into the guide.
                    role = desc.split("**")[1]
                    detail = f"**{role}**　{roles[key]}{cost}"
                lines.append(
                    f"| {link(file, first, n, f'`{key}`')} | {detail} {code_link} |"
                )
                desc = cost = ""
        lines.append("")
    assert not names, names
    return "\n".join(lines).strip()


# Rich-text Markdown editors can remove unused reference definitions. Read
# function names from the visible source links and leave the prose alone.
REFERENCE = re.compile(r"^对应代码见 (.+)。$", re.M)
SOURCE = re.compile(r"\[([^\]]+) L(\d+)(?:–(\d+))?\]\(([^)]+)#L\d+(?:-L\d+)?\)")
CONFIG = re.compile(
    r"^#### 8\.4 config/defaults\.conf\n.*?^#### 8\.5 config/user\.conf\.example\n"
    r".*?^\|[^\n]*\[`des_key`[^\n]*\|[ \t]*$", re.M | re.S
)


def render(match):
    items = []
    for label, first, last, href in SOURCE.findall(match[1]):
        if " · " in label:
            assert href.startswith("../")
            item = href[3:] + "@" + label.split(" · ")[1]
        else:
            item = label
            # Whole-file references start at 1. Preserve explicit excerpts.
            if first != "1" or (label, last) in {
                ("src/platform/stations.inc", "3"), ("src/common/common.c", "9")
            }:
                item += f"@{first}-{last or first}"
        items.append(ref(item))
    assert items and len(items) == match[1].count("]("), match[1]
    return "对应代码见 " + " · ".join(items) + "。"


def validate(text):
    fenced = False
    columns = 0
    rows = text.splitlines()
    for n, row in enumerate(rows, 1):
        if row.startswith("```"):
            fenced = not fenced
            continue
        if fenced:
            continue
        if row.startswith("|"):
            if not columns:
                assert n < len(rows) and re.fullmatch(
                    r"\|(?: *:?-+:? *\|)+", rows[n]
                ), f"请检查第 {n} 行的表头和分隔行"
            size = len(re.split(r"(?<!\\)\|", row))
            assert row.endswith("|") and (not columns or size == columns), n
            columns = size
        else:
            columns = 0
        assert row.count("`") % 2 == 0, n
    assert not fenced


def markdown_body(text):
    return re.sub(r"^\s*```[^\n]*\n.*?^\s*```[ \t]*$", "", text, flags=re.M | re.S)


def heading_slug(title):
    return re.sub(r"[^\w -]", "", title.strip().lower()).replace(" ", "-")


def contents(text):
    # Only headings in the five parts, never Markdown examples or the TOC itself.
    body = markdown_body(text.split("<!-- contents:end -->", 1)[1])
    links = []
    seen = set()
    for marks, title in re.findall(r"^(#{2,6}) (.+)", body, flags=re.M):
        anchor = heading_slug(title)
        assert anchor not in seen, f"重复标题 {title}"
        seen.add(anchor)
        depth = len(marks) - 2
        if not depth and links:
            links.append("")
        links.append("  " * depth + f"- [{title}](#{anchor})")
    return "\n".join(links)


def heading_ids(text):
    anchors = set()
    for title in re.findall(r"^#{1,6} (.+)", markdown_body(text), flags=re.M):
        base = heading_slug(title)
        anchor = base
        index = 1
        while anchor in anchors:
            anchor = f"{base}-{index}"
            index += 1
        anchors.add(anchor)
    return anchors


def validate_links(documents):
    count = 0
    upstream = {"stackia/rtp2httpd": "rtp2httpd", "madler/zlib": "zlib"}
    for source, content in documents.items():
        for href in re.findall(r"\]\(([^)]+)\)", markdown_body(content)):
            url = urlsplit(href)
            anchor = unquote(url.fragment)
            if url.scheme or url.netloc:
                # Repository homepages have no local checkout. Check their URL form offline.
                if re.fullmatch(r"https://github\.com/[A-Za-z0-9-]+/(?!\.{1,2}/?$)[A-Za-z0-9_.-]+/?", href):
                    count += 1
                    continue
                # Release and source links share the same version tag, created after validation.
                if re.fullmatch(r"https://github\.com/haoshuhu/iptv-gateway/(?:releases/tag|tree)/v[0-9]+\.[0-9]+\.[0-9]+", href):
                    count += 1
                    continue
                blob = re.fullmatch(r"/([^/]+/[^/]+)/blob/([0-9a-f]{40})/(.+)", url.path)
                assert url.netloc == "github.com" and blob and blob[1] in upstream, (source, href)
                module = ROOT / "third_party" / upstream[blob[1]]
                target = subprocess.check_output(
                    ["git", "-C", str(module), "show", f"{blob[2]}:{unquote(blob[3])}"],
                    text=True,
                )
            else:
                path = (source.parent / unquote(url.path)).resolve() if url.path else source
                assert path.is_relative_to(ROOT) and path.exists(), (source, href)
                if not anchor:
                    count += 1
                    continue
                target = documents[path] if path in documents else path.read_text()
                if path.suffix == ".md":
                    assert anchor in heading_ids(target), (source, href)
                    count += 1
                    continue
            line_range = re.fullmatch(r"L(\d+)(?:-L(\d+))?", anchor)
            assert line_range, (source, href)
            start = int(line_range[1])
            end = int(line_range[2] or start)
            assert 1 <= start <= end <= len(target.splitlines()), (source, href)
            count += 1
    return count


def replace_block(text, name, body):
    start = f"<!-- {name}:start -->\n"
    end = f"<!-- {name}:end -->"
    assert text.count(start) == text.count(end) == 1, name
    before, rest = text.split(start)
    _, after = rest.split(end)
    return before + start + "\n" + body.rstrip() + "\n\n" + end + after


def check_inventory(doc):
    # Git lists each submodule once. Its internal files belong to the upstream project.
    start, end = "<!-- file-inventory:start -->", "<!-- file-inventory:end -->"
    assert doc.count(start) == doc.count(end) == 1
    inventory = doc.split(start, 1)[1].split(end, 1)[0]
    body, sep, _ = inventory.partition("#### 11.5 成品目录与内存档")
    assert sep, "找不到成品目录与内存档"
    paths = [p.rstrip("/") for p in re.findall(r"^\| `([^`]+)`", body, re.M)]
    tracked = set(subprocess.check_output(
        ["git", "ls-files", "-z"], cwd=ROOT, text=True
    ).rstrip("\0").split("\0"))
    assert len(paths) == len(set(paths)), "文件清单有重复项"
    assert tracked == set(paths), f"请核对技术文档的文件清单 {sorted(tracked ^ set(paths))}"
    return len(paths)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    old = DOC.read_text()
    new, count = REFERENCE.subn(render, old)
    new, tables = CONFIG.subn(lambda _: config(), new)
    assert tables == 1, "missing or duplicated configuration tables"
    example = (ROOT / "config/user.conf.example").read_text().rstrip()
    new = replace_block(new, "user-example", f"```ini\n{example}\n```")
    assert new.count("对应代码见 ") == count and count >= 30
    new = replace_block(new, "contents", contents(new))
    files = check_inventory(new)
    readme = README.read_text()
    documents = {DOC: new, README: readme}
    for content in documents.values():
        validate(content)
    links = validate_links(documents)
    if new != old:
        if args.check:
            raise SystemExit(f"{DOC.name} 已过期，请执行 python3 tools/docs.py")
        DOC.write_text(new)
    print(f"PASS: {count} source sections, {files} tracked files, {links} links in README and technical guide")


if __name__ == "__main__":
    main()
