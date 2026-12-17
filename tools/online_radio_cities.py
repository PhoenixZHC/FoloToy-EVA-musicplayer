"""从 AreaCity-JsSpider-StatsGov 的 src/采集到的数据/ok_data_level3.csv 提取城市与首字母。"""
import csv
import sys
from pathlib import Path
rows=list(csv.DictReader(Path(sys.argv[1]).read_text(encoding='utf-8-sig').splitlines()))
provinces={r['id']:r for r in rows if r['deep']=='0'}
places={}
for row in rows:
    if row['deep']!='1':continue
    province=provinces[row['pid']]
    if row['pid'] in ('11','12','31','50'):row=province
    name=row['name']
    initials=''.join(s[0] for s in row['pinyin'].split()).upper()
    if not (initials.isascii() and initials.isalpha()):continue
    places[row['id']]=(initials,name,province['name'])
assert {'深圳','苏州','宿州','随州','朔州'}<={n for k,n,p in places.values() if k=='SZ'}
assert all(len(n.encode())<24 and len(p.encode())<24 for k,n,p in places.values())
Path('main/eva_cities.inc').write_text('// AreaCity-JsSpider-StatsGov · tools/online_radio_cities.py\n'+
    ''.join('{"%s","%s","%s"},\n'%entry for entry in sorted(places.values())))
print(len(places),'cities')
