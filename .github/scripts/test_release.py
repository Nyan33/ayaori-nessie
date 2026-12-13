# SPDX-License-Identifier: AGPL-3.0-only
import hashlib, importlib.util, json, stat, struct, tempfile, unittest, zipfile
from pathlib import Path
from unittest.mock import patch
spec=importlib.util.spec_from_file_location('release',Path(__file__).with_name('release.py'))
r=importlib.util.module_from_spec(spec);spec.loader.exec_module(r)
COMMIT='a'*40

def fixture(path,name='Nessie',target='linux-x86_64'):
    abi=2 if name=='NoRef' else 1;repo='ayaori-'+name.lower();package=name+'.ayplug'
    module=name+('.dll' if target.startswith('windows') else '.so')
    binary=bytearray(128)
    if target.startswith('windows'):
        binary[:2]=b'MZ';struct.pack_into('<I',binary,0x3c,64);binary[64:68]=b'PE\x00\x00';struct.pack_into('<H',binary,68,0x8664)
    else: binary[:6]=b'\x7fELF\x02\x01';struct.pack_into('<H',binary,18,62)
    digest=r.sha(binary)
    m={'format':'ayplug','abi':abi,'id':'org.ayaori.'+name.lower(),'target':target,'module':module,'sha256':digest}
    if abi==2:m['version']='1.0.0'
    source='Source/'+repo+'/'
    d={package+'/manifest.json':json.dumps(m).encode(),package+'/'+module:bytes(binary),package+'.sha256':digest.encode(),
       'BUILD.json':json.dumps({'plugin':name,'plugin_version':'1.0.0','commit':COMMIT,'target':target,'tests':'passed','abi':abi,'sdk_commit':'b'*40,'module_sha256':digest}).encode(),
       source+'CMakeLists.txt':f'project({name} VERSION 1.0.0 LANGUAGES CXX)'.encode(),source+'LICENSE':b'fixture',
       source+'.github/scripts/build.py':b'fixture',source+'.github/scripts/release.py':b'fixture'}
    if abi==1:
        for p in ['LICENSE','native/Package.cmake','native/include/ayplug.h']:d['Source/ayaori-native-sdk/'+p]=b'fixture'
        d[source+'LICENSES/AGPL-3.0-only.txt']=b'fixture';d[source+'Resources/chassis.jpg']=b'fixture'
    else:
        d['Source/ayaori-plugin-sdk/LICENSE']=b'fixture';d['Source/ayaori-plugin-sdk/include/ayaori/ayplug_v2.h']=b'fixture'
        d[source+'plugin/player.cpp']=b'NOREF_VERSION'
    if name=='Ginny':
        for p in ['NOTICE','RELINK.md','third_party/nuked-opn2/ym3438.c','LICENSES/LGPL-3.0-only.txt']:d[source+p]=b'fixture'
    write(path,d);return d

def write(path,entries,extra=None):
    with zipfile.ZipFile(path,'w',zipfile.ZIP_DEFLATED) as z:
        for n,b in entries.items():
            info=zipfile.ZipInfo(n)
            # Keep the deliberately malformed bytes on Windows too: the default
            # ZipInfo constructor otherwise normalizes OS-native separators.
            info.filename=n;info.orig_filename=n
            z.writestr(info,b,compress_type=zipfile.ZIP_DEFLATED)
        if extra:extra(z)
    pin(path)

def pin(path):path.with_name(path.name+'.sha256').write_text(r.sha(path.read_bytes())+'  '+path.name+'\n')

class Distribution(unittest.TestCase):
    def setUp(self):self.tmp=tempfile.TemporaryDirectory();self.root=Path(self.tmp.name)
    def tearDown(self):self.tmp.cleanup()
    def package(self,name='Nessie',target='linux-x86_64'):
        p=self.root/f'{name}-1.0.0-{target}.ayplug.zip';return p,fixture(p,name,target)
    def check(self,p,name='Nessie',target='linux-x86_64'):
        return r.validate_zip(p,'ayaori-'+name.lower(),COMMIT,'v1.0.0',target)
    def test_existing_format_all_plugins_both_targets(self):
        for name in ['Nessie','Ginny','NoRef']:
            for target in r.TARGETS:
                p,_=self.package(name,target);self.assertEqual(self.check(p,name,target)['target'],target)
    def test_outer_digest(self):
        p,_=self.package();p.write_bytes(p.read_bytes()+b'x')
        with self.assertRaises(ValueError):self.check(p)
    def test_inner_digest(self):
        p,d=self.package();d['Nessie.ayplug/Nessie.so']+=b'changed';write(p,d)
        with self.assertRaises(ValueError):self.check(p)
    def test_paths(self):
        for bad in ['../bad','/absolute','C:/drive','Source/a:stream','Source/CON.txt','Source/a./x','Source/a\\x','Source//x','Source/null\x00suffix']:
            p,d=self.package();d[bad]=b'x';write(p,d)
            with self.assertRaises(ValueError,msg=bad):self.check(p)
    def test_case_duplicate(self):
        p,d=self.package();d['nessie.ayplug/manifest.json']=d['Nessie.ayplug/manifest.json'];write(p,d)
        with self.assertRaises(ValueError):self.check(p)
    def test_symlink(self):
        p,d=self.package()
        def extra(z):
            i=zipfile.ZipInfo('Source/link');i.create_system=3;i.external_attr=(stat.S_IFLNK|0o777)<<16;z.writestr(i,b'/tmp/target')
        write(p,d,extra)
        with self.assertRaises(ValueError):self.check(p)
    def test_version_and_source(self):
        p,d=self.package();d['Source/ayaori-nessie/CMakeLists.txt']=b'project(Nessie VERSION 0.1.0 LANGUAGES CXX)';write(p,d)
        with self.assertRaises(ValueError):self.check(p)
    def test_abi2_manifest_version(self):
        p,d=self.package('NoRef');m=json.loads(d['NoRef.ayplug/manifest.json']);m['version']='0.1.0';d['NoRef.ayplug/manifest.json']=json.dumps(m).encode();write(p,d)
        with self.assertRaises(ValueError):self.check(p,'NoRef')
    def test_source_commit(self):
        p,d=self.package();m=json.loads(d['BUILD.json']);m['commit']='c'*40;d['BUILD.json']=json.dumps(m).encode();write(p,d)
        with self.assertRaises(ValueError):self.check(p)
    def test_modelling_source(self):
        p,d=self.package();d['Source/ayaori-native-sdk/make_knob.py']=b'x';write(p,d)
        with self.assertRaises(ValueError):self.check(p)
    def test_bounds(self):
        p,_=self.package()
        for key in ['MAX_ARCHIVE','MAX_TOTAL','MAX_FILE']:
            with patch.object(r,key,1):
                with self.assertRaises(ValueError):self.check(p)
    def test_wrong_binary_target(self):
        p,d=self.package();blob=bytearray(d['Nessie.ayplug/Nessie.so']);struct.pack_into('<H',blob,18,183);d['Nessie.ayplug/Nessie.so']=bytes(blob)
        digest=r.sha(blob);m=json.loads(d['Nessie.ayplug/manifest.json']);m['sha256']=digest;d['Nessie.ayplug/manifest.json']=json.dumps(m).encode()
        m=json.loads(d['BUILD.json']);m['module_sha256']=digest;d['BUILD.json']=json.dumps(m).encode();d['Nessie.ayplug.sha256']=digest.encode();write(p,d)
        with self.assertRaises(ValueError):self.check(p)
    def test_exact_asset_set(self):
        for target in r.TARGETS:self.package(target=target)
        self.assertEqual(len(r.validate_assets(self.root,'ayaori-nessie',COMMIT,'v1.0.0')),2)
        (self.root/'unexpected.txt').write_text('x')
        with self.assertRaises(ValueError):r.validate_assets(self.root,'ayaori-nessie',COMMIT,'v1.0.0')
    def test_corrupt_release_never_publishes(self):
        p,_=self.package();assets=[{'path':str(p),'name':p.name,'size':p.stat().st_size,'sha256':r.sha(p.read_bytes())}]
        draft={'tag_name':'v1.0.0','draft':True,'assets':[{'name':p.name,'size':p.stat().st_size}, {'name':p.name+'.sha256','size':p.with_name(p.name+'.sha256').stat().st_size}]}
        calls=[]
        def api(path):return {'object':{'type':'commit','sha':COMMIT}} if '/git/ref/' in path else draft
        def gh(*args,**kw):
            calls.append(args)
            if args[:4]==('api','--paginate','--slurp','repos/Nyan33/ayaori-nessie/releases?per_page=100'):
                return type('R',(),{'stdout':json.dumps([[draft]]).encode()})()
            if args[:2]==('release','download'):
                out=Path(args[args.index('--dir')+1]);name=args[args.index('--pattern')+1];(out/name).write_bytes(b'corrupt')
            return type('R',(),{'stdout':b''})()
        with patch.object(r,'api',api),patch.object(r,'gh',gh):
            with self.assertRaises(ValueError):r.publish('Nyan33/ayaori-nessie','v1.0.0',COMMIT,assets)
        self.assertFalse(any(c[:2]==('release','edit') for c in calls))
    def test_existing_draft_downloads_before_publication(self):
        p,_=self.package();assets=[{'path':str(p),'name':p.name,'size':p.stat().st_size,'sha256':r.sha(p.read_bytes())}]
        pinfile=p.with_name(p.name+'.sha256');payloads={p.name:p.read_bytes(),pinfile.name:pinfile.read_bytes()}
        state={'tag_name':'v1.0.0','draft':True,'html_url':'https://example.test/release','assets':[{'name':n,'size':len(data)} for n,data in payloads.items()]}
        calls=[]
        def api(path):return {'object':{'type':'commit','sha':COMMIT}} if '/git/ref/' in path else state.copy()
        def gh(*args,**kw):
            calls.append(args)
            if args[:2]==('api','--paginate'):
                return type('R',(),{'stdout':json.dumps([[state]]).encode()})()
            if args[:2]==('release','download'):
                out=Path(args[args.index('--dir')+1]);name=args[args.index('--pattern')+1];(out/name).write_bytes(payloads[name])
            if args[:2]==('release','edit'):state['draft']=False
            return type('R',(),{'stdout':b''})()
        with patch.object(r,'api',api),patch.object(r,'gh',gh):r.publish('Nyan33/ayaori-nessie','v1.0.0',COMMIT,assets)
        self.assertFalse(state['draft'])
        self.assertEqual(len([c for c in calls if c[:2]==('release','download')]),2)
        self.assertLess(max(i for i,c in enumerate(calls) if c[:2]==('release','download')),next(i for i,c in enumerate(calls) if c[:2]==('release','edit')))
    def test_wrong_remote_tag_never_mutates(self):
        with patch.object(r,'api',return_value={'object':{'type':'commit','sha':'c'*40}}),patch.object(r,'gh') as gh:
            with self.assertRaises(ValueError):r.publish('Nyan33/ayaori-nessie','v1.0.0',COMMIT,[])
            gh.assert_not_called()
    def test_unrelated_release_assets_never_mutate(self):
        state={'tag_name':'v1.0.0','draft':True,'assets':[{'name':'user-file.txt','size':1}]}
        def api(path):return {'object':{'type':'commit','sha':COMMIT}} if '/git/ref/' in path else state
        def gh(*args,**kw):return type('R',(),{'stdout':json.dumps([[state]]).encode()})()
        with patch.object(r,'api',api),patch.object(r,'gh',side_effect=gh) as call:
            with self.assertRaises(ValueError):r.publish('Nyan33/ayaori-nessie','v1.0.0',COMMIT,[])
        self.assertFalse(any(c.args[:1]==('release',) for c in call.call_args_list))
    def recovery_fixture(self,change=None):
        repo='Nyan33/ayaori-nessie';commit,run=r.RECOVERY[repo];current='d'*40
        main={'object':{'type':'commit','sha':current}}
        tag={'object':{'type':'commit','sha':commit}}
        original={'head_sha':commit,'head_branch':'v1.0.0','event':'push','status':'completed','path':'.github/workflows/build.yml'}
        jobs={'jobs':[{'name':t,'status':'completed','conclusion':'success'} for t in r.TARGETS]}
        if change:change(main,tag,original,jobs)
        def api(path):
            if '/git/ref/heads/' in path:return main
            if '/git/ref/tags/' in path:return tag
            if '/jobs?' in path:return jobs
            return original
        env={'GITHUB_ACTIONS':'true','GITHUB_EVENT_NAME':'push','GITHUB_REF':'refs/heads/release-recovery/v1.0.0','GITHUB_SHA':current}
        with patch.dict(r.os.environ,env,clear=False),patch.object(r,'api',api),patch.object(r.subprocess,'check_output',return_value=current.encode()):
            return r.check_recovery(repo)
    def test_pinned_recovery_allows_only_green_original_builds(self):
        self.assertEqual(self.recovery_fixture(),r.RECOVERY['Nyan33/ayaori-nessie'])
    def test_recovery_rejects_moved_main(self):
        with self.assertRaises(ValueError):self.recovery_fixture(lambda m,t,o,j:m['object'].update(sha='e'*40))
    def test_recovery_rejects_moved_tag(self):
        with self.assertRaises(ValueError):self.recovery_fixture(lambda m,t,o,j:t['object'].update(sha='e'*40))
    def test_recovery_rejects_other_run_source(self):
        with self.assertRaises(ValueError):self.recovery_fixture(lambda m,t,o,j:o.update(head_branch='main'))
    def test_recovery_requires_both_native_jobs(self):
        with self.assertRaises(ValueError):self.recovery_fixture(lambda m,t,o,j:j['jobs'][0].update(conclusion='failure'))
    def test_recovery_rejects_other_repo(self):
        with self.assertRaises(ValueError):r.check_recovery('Nyan33/other')
    def test_git_archive_encoding_preserves_binary_sources(self):
        import subprocess
        work=self.root/'git-fixture';work.mkdir()
        (work/'script.py').write_bytes(b'line one\nline two\n')
        (work/'image.bin').write_bytes(b'\x00\x01\r\n\xff\x00')
        subprocess.run(['git','init','-q',str(work)],check=True)
        subprocess.run(['git','add','.'],cwd=work,check=True)
        subprocess.run(['git','-c','user.name=Fixture','-c','user.email=fixture@example.invalid','commit','-qm','fixture'],cwd=work,check=True)
        canonical=r.tracked_source(work);windows=r.tracked_source(work,windows=True)
        self.assertEqual(canonical['script.py'],b'line one\nline two\n')
        self.assertEqual(windows['script.py'],b'line one\r\nline two\r\n')
        self.assertEqual(windows['image.bin'],canonical['image.bin'])
if __name__=='__main__':unittest.main()
