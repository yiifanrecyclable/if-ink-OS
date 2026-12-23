#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate the Pico city catalog from a compiled IANA tzdb directory."""
import argparse
from datetime import datetime, timezone
from pathlib import Path
import re
from zoneinfo import ZoneInfo

# Region order matches app_time_zone_region_t. Beijing stays first for the
# factory default. Saved settings use the IANA name, independently of order.
CITIES = (
    ("APP_ZONE_ASIA", (
        ("Asia/Shanghai", "北京", "Beijing"),
        ("Asia/Hong_Kong", "香港", "Hong Kong"),
        ("Asia/Taipei", "台北", "Taipei"),
        ("Asia/Tokyo", "东京", "Tokyo"),
        ("Asia/Seoul", "首尔", "Seoul"),
        ("Asia/Manila", "马尼拉", "Manila"),
        ("Asia/Singapore", "新加坡", "Singapore"),
        ("Asia/Kuala_Lumpur", "吉隆坡", "Kuala Lumpur"),
        ("Asia/Bangkok", "曼谷", "Bangkok"),
        ("Asia/Ho_Chi_Minh", "胡志明市", "Ho Chi Minh City"),
        ("Asia/Jakarta", "雅加达", "Jakarta"),
        ("Asia/Makassar", "望加锡", "Makassar"),
        ("Asia/Jayapura", "查亚普拉", "Jayapura"),
        ("Asia/Yangon", "仰光", "Yangon"),
        ("Asia/Dhaka", "达卡", "Dhaka"),
        ("Asia/Kathmandu", "加德满都", "Kathmandu"),
        ("Asia/Kolkata", "新德里", "New Delhi"),
        ("Asia/Colombo", "科伦坡", "Colombo"),
        ("Asia/Karachi", "卡拉奇", "Karachi"),
        ("Asia/Kabul", "喀布尔", "Kabul"),
        ("Asia/Tashkent", "塔什干", "Tashkent"),
        ("Asia/Almaty", "阿拉木图", "Almaty"),
        ("Asia/Dubai", "迪拜", "Dubai"),
        ("Asia/Tehran", "德黑兰", "Tehran"),
        ("Asia/Riyadh", "利雅得", "Riyadh"),
        ("Asia/Baghdad", "巴格达", "Baghdad"),
        ("Asia/Jerusalem", "耶路撒冷", "Jerusalem"),
        ("Asia/Gaza", "加沙", "Gaza"),
        ("Asia/Beirut", "贝鲁特", "Beirut"),
        ("Asia/Vladivostok", "符拉迪沃斯托克", "Vladivostok"),
    )),
    ("APP_ZONE_EUROPE", (
        ("Europe/London", "伦敦", "London"),
        ("Europe/Dublin", "都柏林", "Dublin"),
        ("Atlantic/Reykjavik", "雷克雅未克", "Reykjavik"),
        ("Europe/Lisbon", "里斯本", "Lisbon"),
        ("Europe/Paris", "巴黎", "Paris"),
        ("Europe/Berlin", "柏林", "Berlin"),
        ("Europe/Madrid", "马德里", "Madrid"),
        ("Europe/Rome", "罗马", "Rome"),
        ("Europe/Amsterdam", "阿姆斯特丹", "Amsterdam"),
        ("Europe/Zurich", "苏黎世", "Zurich"),
        ("Europe/Stockholm", "斯德哥尔摩", "Stockholm"),
        ("Europe/Warsaw", "华沙", "Warsaw"),
        ("Europe/Athens", "雅典", "Athens"),
        ("Europe/Helsinki", "赫尔辛基", "Helsinki"),
        ("Europe/Kyiv", "基辅", "Kyiv"),
        ("Europe/Istanbul", "伊斯坦布尔", "Istanbul"),
        ("Europe/Moscow", "莫斯科", "Moscow"),
    )),
    ("APP_ZONE_AFRICA", (
        ("Africa/Cairo", "开罗", "Cairo"),
        ("Africa/Casablanca", "卡萨布兰卡", "Casablanca"),
        ("Africa/Algiers", "阿尔及尔", "Algiers"),
        ("Africa/Tunis", "突尼斯", "Tunis"),
        ("Africa/Lagos", "拉各斯", "Lagos"),
        ("Africa/Accra", "阿克拉", "Accra"),
        ("Africa/Nairobi", "内罗毕", "Nairobi"),
        ("Africa/Johannesburg", "约翰内斯堡", "Johannesburg"),
        ("Indian/Mauritius", "毛里求斯", "Mauritius"),
    )),
    ("APP_ZONE_NORTH_AMERICA", (
        ("America/New_York", "纽约", "New York"),
        ("America/Toronto", "多伦多", "Toronto"),
        ("America/Chicago", "芝加哥", "Chicago"),
        ("America/Denver", "丹佛", "Denver"),
        ("America/Phoenix", "菲尼克斯", "Phoenix"),
        ("America/Los_Angeles", "洛杉矶", "Los Angeles"),
        ("America/Vancouver", "温哥华", "Vancouver"),
        ("America/Anchorage", "安克雷奇", "Anchorage"),
        ("America/Halifax", "哈利法克斯", "Halifax"),
        ("America/St_Johns", "圣约翰斯", "St. John's"),
        ("America/Mexico_City", "墨西哥城", "Mexico City"),
        ("America/Tijuana", "蒂华纳", "Tijuana"),
        ("America/Guatemala", "危地马拉城", "Guatemala City"),
        ("America/Puerto_Rico", "圣胡安", "San Juan"),
        ("America/Havana", "哈瓦那", "Havana"),
        ("America/Nuuk", "努克", "Nuuk"),
    )),
    ("APP_ZONE_SOUTH_AMERICA", (
        ("America/Bogota", "波哥大", "Bogota"),
        ("America/Lima", "利马", "Lima"),
        ("America/Caracas", "加拉加斯", "Caracas"),
        ("America/La_Paz", "拉巴斯", "La Paz"),
        ("America/Santiago", "圣地亚哥", "Santiago"),
        ("America/Argentina/Buenos_Aires", "布宜诺斯艾利斯", "Buenos Aires"),
        ("America/Sao_Paulo", "圣保罗", "Sao Paulo"),
        ("America/Asuncion", "亚松森", "Asuncion"),
        ("America/Montevideo", "蒙得维的亚", "Montevideo"),
    )),
    ("APP_ZONE_OCEANIA", (
        ("Australia/Perth", "珀斯", "Perth"),
        ("Australia/Eucla", "尤克拉", "Eucla"),
        ("Australia/Darwin", "达尔文", "Darwin"),
        ("Australia/Adelaide", "阿德莱德", "Adelaide"),
        ("Australia/Brisbane", "布里斯班", "Brisbane"),
        ("Australia/Sydney", "悉尼", "Sydney"),
        ("Australia/Lord_Howe", "豪勋爵岛", "Lord Howe Island"),
        ("Pacific/Guam", "关岛", "Guam"),
        ("Pacific/Port_Moresby", "莫尔兹比港", "Port Moresby"),
        ("Pacific/Noumea", "努美阿", "Noumea"),
        ("Pacific/Auckland", "奥克兰", "Auckland"),
        ("Pacific/Chatham", "查塔姆群岛", "Chatham Islands"),
        ("Pacific/Fiji", "斐济", "Fiji"),
        ("Pacific/Apia", "阿皮亚", "Apia"),
        ("Pacific/Kiritimati", "圣诞岛（基里巴斯）", "Kiritimati"),
        ("Pacific/Honolulu", "檀香山", "Honolulu"),
        ("Pacific/Tahiti", "塔希提", "Tahiti"),
        ("Pacific/Marquesas", "马克萨斯群岛", "Marquesas Islands"),
        ("Pacific/Pago_Pago", "帕果帕果", "Pago Pago"),
    )),
)

# Cover the clock's full supported epoch range and the preceding local day.
START = int(datetime(2023, 12, 30, tzinfo=timezone.utc).timestamp()) // 60
END = int(datetime(2100, 1, 2, tzinfo=timezone.utc).timestamp()) // 60


def zone_rules(zone_root, name):
    with (zone_root / name).open("rb") as tzif:
        zone = ZoneInfo.from_file(tzif, key=name)

    def offset(minute):
        delta = datetime.fromtimestamp(minute * 60, zone).utcoffset()
        assert delta is not None and delta.total_seconds() % 60 == 0, name
        return int(delta.total_seconds()) // 60

    scan = START
    initial = last = offset(scan)
    changes = []
    # Six-hour probes, then bisect at minute precision. Also assert transition
    # separation for unambiguous inversion of local time in the firmware.
    while scan < END:
        following = min(scan + 360, END)
        next_offset = offset(following)
        if next_offset != last:
            low, high = scan, following
            while high - low > 1:
                middle = (low + high) // 2
                if offset(middle) == last:
                    low = middle
                else:
                    high = middle
            previous_second = datetime.fromtimestamp(high * 60 - 1, zone).utcoffset()
            assert previous_second.total_seconds() == last * 60, name
            assert not changes or high - changes[-1][0] > 2 * 1440, name
            changes.append((high, next_offset))
            last = next_offset
        scan = following
    return initial, tuple(changes)


def generate(zone_root, version):
    spans = {(): 0}
    minutes, offsets, entries = [], [], []
    for region, cities in CITIES:
        for name, zh, en in cities:
            initial, changes = zone_rules(zone_root, name)
            if changes not in spans:
                spans[changes] = len(minutes)
                for minute, offset in changes:
                    minutes.append(minute)
                    offsets.append(offset)
            entries.append(f'    {{"{name}", "{zh}", "{en}", {region}, {initial}, '
                           f'{spans[changes]}, {len(changes)}}},')
    assert len(minutes) < 65536 and len(entries) < 256
    lines = [
        "/* IANA Time Zone Database (public domain). Generated by tools/gen_time_zones.py. */",
        f"/* tzdb {version}, 2023-12-30 through 2100-01-02 UTC. */",
    ]
    for ctype, member, values in (("uint32_t", "s_transition_minutes", minutes),
                                   ("int16_t", "s_transition_offsets", offsets)):
        lines.append(f"static const {ctype} {member}[] = {{")
        for index in range(0, len(values), 12):
            lines.append("    " + ", ".join(map(str, values[index:index + 12])) + ",")
        lines.append("};")
    lines.extend(("static const city_t s_cities[] = {", *entries, "};"))
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zoneinfo", type=Path, default=Path("/usr/share/zoneinfo"))
    parser.add_argument("--output", type=Path, default=Path(__file__).resolve().parents[1] /
                        "main/time_zone_data.inc")
    args = parser.parse_args()
    version = (args.zoneinfo / "tzdata.zi").read_text().splitlines()[0].split()[2]
    if not re.fullmatch(r"\d{4}[a-z]+(?:-[a-z]+)?", version):
        raise ValueError(f"Unknown IANA release: {version}")
    args.output.write_text(generate(args.zoneinfo, version), encoding="utf-8")


if __name__ == "__main__":
    main()
