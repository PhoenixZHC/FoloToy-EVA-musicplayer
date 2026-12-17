"""主机收流测试须同时检查解码时长和输出间隙。"""
from email.message import Message
from types import SimpleNamespace
from unittest.mock import MagicMock
import importlib.util
from pathlib import Path
import pytest

spec = importlib.util.spec_from_file_location(
    'probe_online_radio', Path(__file__).parents[1] / 'tools' / 'probe_online_radio.py')
probe = importlib.util.module_from_spec(spec)
spec.loader.exec_module(probe)


@pytest.mark.parametrize('times,pcm,expected', [
    ([0, 1, 3, 5, 7, 9, 11], 10, True),
    ([0, 1, 3, 5, 7, 9, 11], 6, False),
    ([0, 1, 5, 7, 9, 11], 11, False),
])
def test_sustained(monkeypatch, times, pcm, expected):
    response = MagicMock()
    response.__enter__.return_value = response
    response.headers = Message()
    response.headers['Content-Type'] = 'audio/mpeg'
    response.status = 200
    response.read.return_value = b'x' * 1024
    monkeypatch.setattr(probe, 'urlopen', lambda *a, **kw: response)
    monkeypatch.setattr(probe, 'monotonic', iter(times).__next__)
    monkeypatch.setattr(probe.subprocess, 'run',
                        lambda *a, **kw: SimpleNamespace(stdout=bytes(16000 * pcm)))
    station = SimpleNamespace(name=b'Test', url=b'https://example.invalid/live')
    assert probe.check(station, 10) is expected
    response.read.assert_called_with(1024)
