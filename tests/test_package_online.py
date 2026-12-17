"""在线包的破坏性场景只使用合成数据与临时目录。"""
import hashlib
import json

import pytest

from tools import package_online as pack


def build(tmp_path, monkeypatch):
    cfg = dict(flash_files=pack.FILES, extra_esptool_args={'chip': 'esp32c3'})
    for key, offset in zip(['bootloader', 'partition-table', 'app'], pack.FILES, strict=True):
        cfg[key] = dict(offset=offset, file=pack.FILES[offset], encrypted='false')
    (tmp_path / 'flasher_args.json').write_text(json.dumps(cfg))
    boot = bytearray(128)
    boot[0], boot[3], boot[12], boot[23] = 0xe9, 0x3f, 5, 1
    path = tmp_path / pack.FILES['0x0']
    path.parent.mkdir()
    path.write_bytes(boot + hashlib.sha256(boot).digest())
    monkeypatch.setattr(pack, 'verify', lambda _: ('2.0.0-dev', b'PART', b'APP'))
    return path


def test_empty_image_and_overwrite(tmp_path, monkeypatch):
    build(tmp_path, monkeypatch)
    pack.package(tmp_path)
    folder = tmp_path / 'package'
    data = next(folder.glob('*.bin')).read_bytes()
    assert len(data) == 8388608 and data[0x10000:0x10003] == b'APP'
    assert data[0x9000:0x10000] == b'\xff' * 0x7000
    assert data[0x710000:] == b'\xff' * 0xf0000
    assert (folder / 'SHA256SUMS').read_text().startswith(hashlib.sha256(data).hexdigest())
    with pytest.raises(SystemExit, match='保留已有产物'):
        pack.package(tmp_path)


@pytest.mark.parametrize('address', [0x9000, 0xf000, 0x710000, 0x10001])
def test_reject_nonblank_or_corrupt(tmp_path, monkeypatch, address):
    build(tmp_path, monkeypatch)
    image, meta = pack.assemble(tmp_path)
    image[address] ^= 1
    meta['sha256'] = pack.digest(image)
    with pytest.raises(SystemExit):
        pack.validate(image, meta)


def test_reject_custom_segment(tmp_path, monkeypatch):
    build(tmp_path, monkeypatch)
    path = tmp_path / 'flasher_args.json'
    cfg = json.loads(path.read_text())
    cfg['flash_files']['0x9000'] = 'nvs.bin'
    path.write_text(json.dumps(cfg))
    with pytest.raises(SystemExit, match='三段布局'):
        pack.assemble(tmp_path)


def test_reject_broken_bootloader(tmp_path, monkeypatch):
    path = build(tmp_path, monkeypatch)
    path.write_bytes(path.read_bytes()[:-1])
    with pytest.raises(SystemExit, match='引导镜像'):
        pack.assemble(tmp_path)


def test_reject_device_test_build(tmp_path, monkeypatch):
    build(tmp_path, monkeypatch)
    (tmp_path / 'CMakeCache.txt').write_text('EVA_DEVICE_TEST:UNINITIALIZED=ON\n')
    with pytest.raises(SystemExit, match='串口测试'):
        pack.assemble(tmp_path)


def test_reject_test_app_without_cache(tmp_path, monkeypatch):
    build(tmp_path, monkeypatch)
    monkeypatch.setattr(pack, 'verify', lambda _: ('2.0.0-dev', b'PART', b'EVA!\x00'))
    with pytest.raises(SystemExit, match='串口测试'):
        pack.assemble(tmp_path)
