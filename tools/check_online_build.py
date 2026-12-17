"""只读检查在线版构建目录内的应用、分区和链接符号，不访问串口。"""
import argparse
import hashlib
from pathlib import Path
import struct
import subprocess


def require(condition, reason):
    if not condition:
        raise SystemExit(reason)


def verify(root):
    expected = {
        'nvs': (1, 2, 0x9000, 0x6000),
        'phy_init': (1, 1, 0xf000, 0x1000),
        'factory': (0, 0, 0x10000, 0x700000),
        'eva_data': (1, 2, 0x710000, 0xf0000),
    }
    table = (root / 'partition_table/partition-table.bin').read_bytes()
    require(len(table) == 0xc00, '分区表长度异常')
    partitions = {}
    for offset in range(0, len(table), 32):
        entry = table[offset:offset + 32]
        if entry[:2] == b'\xeb\xeb':
            require(hashlib.md5(table[:offset]).digest() == entry[16:], '分区表校验失败')
            require(table[offset + 32:] == b'\xff' * (len(table) - offset - 32), '分区表尾部非空')
            break
        magic, kind, subtype, start, size, label, flags = struct.unpack('<HBBII16sI', entry)
        label = label.rstrip(b'\0').decode('ascii')
        require(magic == 0x50aa and not flags and label not in partitions, '分区条目异常')
        partitions[label] = (kind, subtype, start, size)
    else:
        raise SystemExit('分区表缺少校验值')
    require(partitions == expected, f'分区不匹配 {partitions}')
    app = (root / 'FoloToy-AI-Passport.bin').read_bytes()
    require(256 <= len(app) <= expected['factory'][3] and app[0] == 0xe9, '应用不适配分区')
    require(app[12:14] == b'\x05\x00' and app[3] >> 4 == 3, '目标应为 ESP32-C3 8 MiB')
    require(app[23] == 1 and hashlib.sha256(app[:-32]).digest() == app[-32:], '应用校验失败')
    version = app[48:80].split(b'\0')[0].decode('ascii')
    require(version.startswith('2.'), '应用版本异常')
    require(app[80:112].split(b'\0')[0] == b'FoloToy-AI-Passport', '项目名不匹配')
    elf = root / 'FoloToy-AI-Passport.elf'
    require(hashlib.sha256(elf.read_bytes()).digest() == app[176:208], 'ELF 与应用不匹配')
    raw = subprocess.check_output(['riscv32-esp-elf-nm', '--defined-only',
                                   root / 'FoloToy-AI-Passport.elf'], text=True)
    names = {line.split()[-1] for line in raw.splitlines() if line.strip()}
    required = {'app_main', 'eva_present_mask', 'eva_music_tick', 'eva_radio_open',
                'eva_station_play', 'music_provider_open', 'audio_stream_start', 'qrcodegen_encodeText'}
    forbidden = {'lv_init', 'lv_timer_handler', 'eva_radio_station_at', 'eva_player_start',
                 'esp_vfs_fat_spiflash_mount_rw_wl', '_binary_web_ui_html_start'}
    require(required <= names, f'缺少符号 {required - names}')
    require(not (names & forbidden), f'意外链接 {names & forbidden}')
    print(version, len(app), 'bytes, free', expected['factory'][3] - len(app))
    print('sha256', hashlib.sha256(app).hexdigest())
    print('ESP32-C3, 8 MiB, partition table, app digest and linked symbols OK')
    return version, table, app


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('build', nargs='?', default='build_online', type=Path)
    verify(parser.parse_args().build)


if __name__ == '__main__':
    main()
