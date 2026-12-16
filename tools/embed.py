"""Generate compiled defaults and the empty local profile from their single references."""

import re
import sys
from pathlib import Path

settings = Path("config/defaults.conf").read_text().rstrip("\n") + "\n"
profile = sys.argv[2]
if profile not in ("desktop", "64", "128", "256"):
    raise SystemExit("Unknown profile")
for key, value in re.findall(rf"^# @{profile} (\w+)=(\d+)$", settings, re.M):
    settings = re.sub(rf"^{key}=.*$", f"{key}={value}", settings, flags=re.M)

example = Path("config/user.conf.example").read_text()
fields = {}
for line in example.splitlines():
    if not line or line.startswith("#"):
        continue
    name, sep, value = line.partition("=")
    if not sep or not name or name in fields or not value:
        raise SystemExit("user.conf.example must have one non-empty synthetic value per field")
    fields[name] = value

required = {
    "user_id", "stbid", "stbtype", "stb_ua", "lan_ip", "mac", "stb_ip",
    "serterminalno", "easip", "networkid", "des_key",
}
if set(fields) != required:
    raise SystemExit("The user-facing template must contain exactly eleven fields")

template_lines = []
for line in example.splitlines():
    if line and not line.startswith("#") and "=" in line:
        name, _, _ = line.partition("=")
        template_lines.append(name + "=")
    else:
        template_lines.append(line)
template = "\n".join(template_lines) + "\n"

with Path(sys.argv[1]).open("w") as f:
    for name, data in [("builtin", settings), ("user_template", template)]:
        f.write(f"static const char {name}[]={{")
        f.write(",".join(map(str, data.encode())))
        if name == "builtin":
            # Only the isolated integration target reads synthetic feeds.
            fixture = "catalogue=tianjin\nchannels=\nplaylist=\nxmltv=\n"
            f.write("\n#ifdef GW_TEST_FEED\n," + ",".join(map(str, fixture.encode())) + "\n#endif\n")
        f.write(",0};\n")
