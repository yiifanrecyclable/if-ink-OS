# SPDX-License-Identifier: Apache-2.0
"""坚果云设置备份使用临时卡与假钥匙串。 / Backup round trips use a private card and fake Keychain."""
from pathlib import Path
import json,os,struct,subprocess,sys,tempfile
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/simulator'))
from cloud_client import CloudController,CloudError

class FakeKeychain:
    def __init__(self):self.values={}
    def get(self,account):return self.values.get(account)
    def save(self,account,secret):self.values[account]=secret
    def forget(self,account):self.values.pop(account,None)

def daily_record(seconds):
    fields=struct.pack('<3I',0x49485231,20454,seconds)
    checksum=2166136261
    for byte in fields:
        checksum=((checksum^byte)*16777619)&0xffffffff
    return fields+struct.pack('<I',checksum)

with tempfile.TemporaryDirectory(dir=ROOT/'build',prefix='cloud-settings-test-') as tmp:
    work=Path(tmp);card=work/'card';card.mkdir();build=work/'build/simulator';build.mkdir(parents=True)
    keychain=FakeKeychain();controller=CloudController(private_dir=work/'cloud',keychain_factory=lambda:keychain)
    expected={'folder':'测试/PicoBox','account':'backup-only@example.invalid','password':'test-"\\中文'}
    controller.configure(expected)
    assert controller.backup_export()==expected
    assert expected['password'] not in controller.config_file.read_text()
    assert 'password' not in controller.snapshot()
    (build/'titles.txt').write_text('')
    env={**os.environ,'PICO_SIM_CARD_ROOT':str(card),'PICO_SIM_CLOUD_BACKUP_INPUT':'1'}
    (card/'books').mkdir()
    (card/'books/Weight.txt').write_text('阅读测试。清风明月，阅读此刻。\n'*20)
    def render(events,reading=False):
        (work/'ui.json').write_text(json.dumps(controller.snapshot(),ensure_ascii=False))
        view,path,panel=('book-1','/sdcard/books/Weight.txt','2') if reading else (
            'settings-11',str(work/'ui.json'),'0')
        args=[str(ROOT/'build/simulator/render'),view,path,'0','48',
              str(build/'frame.bin'),str(build/'titles.txt'),panel,'0,0,0,0,0,0,0','builtin',events,'']
        p=subprocess.run(args,cwd=work,env=env,input=json.dumps(controller.backup_export(),ensure_ascii=False),
                         capture_output=True,text=True,timeout=30)
        assert p.returncode==0,'isolated backup render failed'
        return json.loads(p.stdout)
    save='t,340,263,340,263'
    restore='t,340,567,340,567;t,340,567,340,567'
    daily=card/'.readpico/reading/2026.bin'
    daily.parent.mkdir(parents=True)
    original_day=daily_record(321)
    newer_day=daily_record(654)
    daily.write_bytes(original_day+bytes(16))
    assert render('t,574,287,574,287',reading=True)['reader_weight']==2
    saved=render(save);assert 'cloud_restore' not in saved
    file=card/'Pico-settings.backup';raw=file.read_bytes()
    assert raw[:8]==b'PICOSETC' and expected['password'].encode() in raw
    assert b'RPHIST2\0' in raw and original_day not in raw
    assert b'\x02builtin\0' in raw
    assert render('t,300,287,300,287',reading=True)['reader_weight']==1
    daily.write_bytes(original_day+newer_day)
    controller.configure({**expected,'password':'changed-test-only'})
    result=render(restore)
    assert result['cloud_restore']==expected
    assert render('',reading=True)['reader_weight']==2
    assert daily.read_bytes()==original_day+newer_day
    controller.backup_restore(result.pop('cloud_restore'))
    assert keychain.get(expected['account'])==expected['password']
    assert 'password' not in controller.snapshot() and expected['password'] not in controller.config_file.read_text()
    revision=controller.snapshot()['revision'];controller.backup_restore(expected)
    assert controller.snapshot()['revision']==revision
    raw=bytearray(raw);at=raw.index(expected['password'].encode());raw[at]^=1;file.write_bytes(raw)
    result=render(restore)
    assert 'cloud_restore' not in result
    file.write_bytes(bytes(raw));controller.forget()
    render(save)
    controller.configure(expected)
    result=render(restore)
    controller.backup_restore(result.pop('cloud_restore'))
    assert not controller.snapshot()['configured'] and not keychain.values
    controller.configure(expected);keychain.values.clear()
    try:controller.backup_export()
    except CloudError:pass
    else:raise AssertionError('missing saved secret must not create an incomplete backup')
print('PASS isolated native backup round trips, corruption rejection, Keychain restore and secret-free snapshots')
