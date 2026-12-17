"""生成本地 8 MiB 空白在线版镜像。写入整包会清除用户数据。"""
import argparse
import hashlib
import json
from pathlib import Path
from tempfile import TemporaryDirectory

if __package__:
    from .check_online_build import require, verify
else:
    from check_online_build import require, verify

SIZE = 8 * 1024 * 1024
FILES = {'0x0': 'bootloader/bootloader.bin', '0x8000': 'partition_table/partition-table.bin',
         '0x10000': 'FoloToy-AI-Passport.bin'}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def assemble(root):
    cache = root / 'CMakeCache.txt'
    if cache.exists():
        for line in cache.read_text().splitlines():
            if line.startswith('EVA_DEVICE_TEST:'):
                require(line.partition('=')[2].strip().upper() in ('', 'OFF', 'FALSE', '0', 'NO'),
                        '禁止打包带串口测试入口的固件')
    args = json.loads((root / 'flasher_args.json').read_text())
    require(args['extra_esptool_args']['chip'] == 'esp32c3' and args['flash_files'] == FILES,
            '需要 ESP32-C3 标准在线版三段布局')
    for name, offset in [('bootloader', '0x0'), ('partition-table', '0x8000'), ('app', '0x10000')]:
        item = args[name]
        require(item['offset'] == offset and item['file'] == FILES[offset] and
                item.get('encrypted') == 'false', f'{name} 配置异常')
    version, table, app = verify(root)
    require(b'seq=%u page=%d focus=%d' not in app and b'EVA!\x00' not in app,
            '禁止打包带串口测试入口的固件')
    boot = (root / FILES['0x0']).read_bytes()
    require(64 <= len(boot) <= 0x8000 and boot[0] == 0xe9 and boot[3] >> 4 == 3 and
            boot[12:14] == b'\x05\x00' and boot[23] == 1 and
            hashlib.sha256(boot[:-32]).digest() == boot[-32:], '引导镜像不匹配或损坏')
    image = bytearray(b'\xff') * SIZE
    segments = []
    for offset, data in zip(FILES, (boot, table, app), strict=True):
        start = int(offset, 16)
        image[start:start + len(data)] = data
        segments.append(dict(file=FILES[offset], offset=offset, size=len(data), sha256=digest(data)))
    metadata = dict(version=version, chip='esp32c3', size=SIZE, offset='0x0', sha256=digest(image),
                    blank_user_data=True, segments=segments)
    validate(image, metadata)
    return image, metadata


def validate(image, metadata):
    require(len(image) == SIZE, '镜像长度不符')
    end = 0
    for segment in metadata['segments']:
        start = int(segment['offset'], 16)
        require(end <= start and image.count(b'\xff', end, start) == start - end, '镜像空白区异常')
        end = start + segment['size']
        require(digest(image[start:end]) == segment['sha256'], '镜像分段校验失败')
    require(end <= 0x710000 and image.count(b'\xff', end) == SIZE - end, '数据区非空')
    require(digest(image) == metadata['sha256'], '整包摘要不匹配')


def package(root):
    image, metadata = assemble(root)
    target = root / 'package'
    require(not target.exists(), f'保留已有产物，请使用新构建目录 {target}')
    name = 'EVA-online-blank-8MiB.bin'
    with TemporaryDirectory(dir=root) as tmp:
        staging = Path(tmp)
        binary = staging / name
        binary.write_bytes(image)
        validate(binary.read_bytes(), metadata)
        (staging / 'manifest.json').write_text(json.dumps(metadata, indent=2) + '\n')
        (staging / 'SHA256SUMS').write_text(f"{metadata['sha256']}  {name}\n")
        staging.rename(target)
    print('仅供空白安装，写入将清除用户数据', target / name, metadata['sha256'])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', nargs='?', default='build_online', type=Path)
    package(parser.parse_args().build)
