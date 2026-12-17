"""仅供主机实测。用固件 M3U 解析器选台，支持抽样解码和持续收流对照。"""
import argparse
import ctypes as c
import json
import re
import os
from pathlib import Path
import subprocess
from time import monotonic
from functools import partial
from http.client import HTTPException
from urllib.parse import urlencode
from urllib.request import Request, urlopen
from concurrent.futures import ThreadPoolExecutor


class Station(c.Structure):
    _fields_ = [('uuid', c.c_char * 37), ('name', c.c_char * 96),
                ('city', c.c_char * 24), ('url', c.c_char * 384)]


def fetch(url, limit):
    req = Request(url, headers={'User-Agent': 'FoloToy-EVA/2.0'})
    with urlopen(req, timeout=10) as res:
        if res.status != 200:
            raise ValueError(f'HTTP {res.status}')
        return res.headers.get_content_type(), res.read(limit)


def sustained(station, seconds):
    """以 1 KiB 为单位计时，只在内存保留有限的压缩数据。"""
    req = Request(station.url.decode(), headers={'User-Agent': 'FoloToy-EVA/2.0', 'Icy-MetaData': '0'})
    data = bytearray()
    start = monotonic()
    with urlopen(req, timeout=10) as res:
        if res.status != 200 or res.headers.get_content_type() not in ('audio/mpeg', 'audio/mp3'):
            raise ValueError('unexpected response')
        if res.headers.get('icy-metaint', '0') != '0':
            raise ValueError('interleaved ICY metadata')
        connected = previous = monotonic()
        gap = 0
        while previous - connected < seconds:
            block = res.read(1024)
            if not block or len(data) + len(block) > 8 * 1024 * 1024:
                raise ValueError('premature EOF or sample limit')
            data.extend(block)
            now = monotonic()
            gap = max(gap, now - previous)
            previous = now
    elapsed = previous - connected
    decoded = subprocess.run(
        ['ffmpeg', '-v', 'error', '-f', 'mp3', '-i', 'pipe:0', '-ac', '1', '-ar', '8000',
         '-f', 's16le', 'pipe:1'], input=data, capture_output=True, timeout=15, check=True)
    pcm = len(decoded.stdout) / 16000
    print(f'{station.name.decode()} connect={connected-start:.2f}s elapsed={elapsed:.2f}s '
          f'bytes={len(data)} pcm={pcm:.2f}s max_read_gap={gap:.2f}s')
    return pcm >= elapsed and gap < 3


def check(station, seconds=0):
    name = station.name.decode()
    try:
        if seconds:
            return sustained(station, seconds)
        kind, data = fetch(station.url.decode(), 16384)
        decoded = subprocess.run(
            ['ffmpeg', '-v', 'error', '-f', 'mp3', '-i', 'pipe:0', '-f', 's16le', 'pipe:1'],
            input=data, capture_output=True, timeout=10, check=True)
        print(name, kind, len(data), 'MP3 bytes,', len(decoded.stdout), 'PCM bytes')
        return kind in ('audio/mpeg', 'audio/mp3') and bool(decoded.stdout)
    except (HTTPException, OSError, ValueError, subprocess.SubprocessError) as err:
        print(name, type(err).__name__)
        return False


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument('city', help='中文城市名')
    cli.add_argument('--catalog', type=Path, help='已保存的 M3U 目录文件')
    cli.add_argument('--seconds', type=int, default=0, help='持续收流秒数，10–120，默认仅取短样本')
    args = cli.parse_args()
    if args.seconds and not 10 <= args.seconds <= 120:
        cli.error('持续收流需指定 10–120 秒')
    root = Path(__file__).resolve().parents[1]
    so = root / 'build_online/host/directory.so'
    so.parent.mkdir(parents=True, exist_ok=True)
    cc = [os.environ['ZIG'], 'cc'] if 'ZIG' in os.environ else [os.getenv('CC', 'cc')]
    subprocess.run([*cc, '-fPIC', '-shared', 'main/eva_directory.c', '-o', so], cwd=root, check=True)
    parser = c.CDLL(str(so)).eva_m3u
    parser.argtypes = [c.c_char_p, c.c_char_p, c.POINTER(Station)]
    if args.catalog:
        data = args.catalog.read_bytes()
    else:
        query = urlencode(dict(countrycode='CN', name=args.city, codec='MP3', hidebroken='true',
                               limit=7, offset=0))
        hosts = ['de1.api.radio-browser.info', 'de2.api.radio-browser.info']
        for host in hosts:
            try:
                _, data = fetch(f'https://{host}/m3u/stations/search?{query}', 8192)
                if not data.startswith(b'#EXTM3U') or len(data) >= 8192:
                    raise ValueError('无效目录')
                print(host, len(data), 'directory bytes')
                break
            except (ValueError, OSError) as err:
                print(host, err)
                if host == hosts[0]:
                    try:
                        _, listing = fetch(f'https://{hosts[1]}/json/servers', 8192)
                        for item in json.loads(listing):
                            name = item.get('name', '') if isinstance(item, dict) else ''
                            if (isinstance(name, str) and len(name) < 64 and
                                    re.fullmatch(r'[a-z0-9-]+\.api\.radio-browser\.info', name)
                                    and name not in hosts and len(hosts) < 6):
                                hosts.append(name)
                    except (OSError, ValueError, TypeError) as exc:
                        print('备用节点发现失败', exc)
        else:
            raise SystemExit('目录不可达')
    if len(data) >= 8192:
        raise SystemExit('目录超出固件上限')
    stations = (Station * 6)()
    count = parser(c.create_string_buffer(data), args.city.encode(), stations)
    if not count:
        raise SystemExit('没有兼容结果')
    with ThreadPoolExecutor(max_workers=3) as pool:
        passed = sum(pool.map(partial(check, seconds=args.seconds), stations[:count]))
    print(f'{args.city} {passed}/{count}')
    return int(count != passed)


if __name__ == '__main__':
    raise SystemExit(main())
