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
    def nessie22(self, target):
        path=self.root/f'Nessie-1.1.0-{target}.ayplug.zip'
        data=fixture(path,'Nessie',target)
        data={k:v for k,v in data.items() if not k.startswith('Source/ayaori-native-sdk/')}
        src='Source/ayaori-nessie/'
        root='Nessie.ayplug/'
        meta=json.loads(data['BUILD.json'])
        meta.update(plugin_version='1.1.0',abi=2,sdk_tree=meta.pop('sdk_commit'),sdk_repository='Nyan33/ayaori-plugin-sdk')
        data['BUILD.json']=json.dumps(meta).encode()
        data[src+'CMakeLists.txt']=b'project(Nessie VERSION 1.1.0 LANGUAGES C CXX)'
        manifest=json.loads(data[root+'manifest.json'])
        manifest.update(abi=2,name='Nessie',vendor='Ayaori',version='1.1.0',role='instrument',inputs=0,outputs=2,midi=True)
        data[root+'manifest.json']=json.dumps(manifest).encode()
        editor=manifest['module'].replace('Nessie','NessieEditor')
        data[root+editor]=data[root+manifest['module']]+b'editor'
        data[root+'resources/Nessie.glb']=struct.pack('<4sIIII',b'glTF',2,20,0,0)
        data[src+'Resources/Nessie.glb']=data[root+'resources/Nessie.glb']
        data[root+'editor.json']=json.dumps({'format':'ayeditor','abi':1,'id':manifest['id'],
            'backend':'qt6-widgets','processorSha256':manifest['sha256'],'module':editor,
            'sha256':r.sha(data[root+editor]),'asset':'resources/Nessie.glb',
            'assetSha256':r.sha(data[root+'resources/Nessie.glb'])}).encode()
        for p in ['LICENSE','NOTICE']+['LICENSES/'+stem+'.txt' for stem in
           ['AGPL-3.0-only','GPL-3.0-only','OFL-1.1']]:
            data[root+p]=data[src+p]=b'fixture'
        for p in ['src/plugin.cpp','src/v2.hpp','tools/factory.cpp','editor/entry.cpp','editor/panel.cpp',
                  'src/legacy/aychip.hpp','sdk/vendor/include/ayaori/ayplug_v2.h',
                  'sdk/vendor/include/ayaori/aypreset.hpp','sdk/vendor/include/ayaori/ay_editor_state_v1.h']:
            data[src+p]=b'fixture'
        for i,name in enumerate(r.NESSIE_FACTORY):
            payload=struct.pack('<4sII',b'NES2',1,i)+bytes(18976)
            prefix=struct.pack('<4sHHII',b'AYP3',257,0,17,len(payload))+b'org.ayaori.nessie'+payload
            data[root+'Presets/'+name+'.aypreset']=prefix+r.sha(prefix).encode()
        write(path,data)
        return path,data

    def test_native_nessie_sdk22(self):
        for target in r.TARGETS:
            path,data=self.nessie22(target)
            self.assertEqual(r.validate_zip(path,'ayaori-nessie',COMMIT,'v1.1.0',target)['abi'],2)

    def test_nessie_wrong_package_rejected_even_with_fresh_zip_hash(self):
        target='linux-x86_64'
        root='Nessie.ayplug/'
        first='Presets/'+r.NESSIE_FACTORY[0]+'.aypreset'
        def wrong_id(b):
            altered=b[:-64].replace(b'org.ayaori.nessie',b'org.ayaori.otherz')
            return altered+r.sha(altered).encode()
        for file,mutate in [('NessieEditor.so',lambda b:b+b'!'),('resources/Nessie.glb',lambda b:b+b'!'),
                            ('editor.json',lambda b:b.replace(b'processorSha256',b'incorrect')),
                            ('NOTICE',lambda b:b'wrong'),('extra.so',lambda b:b'wrong'),
                            (first,wrong_id),(first,lambda b:b[:-64]+b'Z'*64),
                            (first,lambda b:b'legacy raw patch')]:
            with self.subTest(file=file):
                path,data=self.nessie22(target)
                data[root+file]=mutate(data.get(root+file,b''))
                write(path,data)
                with self.assertRaises(ValueError):
                    r.validate_zip(path,'ayaori-nessie',COMMIT,'v1.1.0',target)

    def source_free(self,target):
        path,old=self.nessie22(target)
        source='Source/ayaori-nessie/'
        checkout=self.root
        canonical={key.removeprefix(source):value for key,value in old.items() if key.startswith(source)}
        data={key:value for key,value in old.items() if not key.startswith('Source/')}
        meta=json.loads(data['BUILD.json'])
        meta['package_layout']=r.BINARY_LAYOUT
        meta['plugin_version']='1.1.1'
        data['BUILD.json']=json.dumps(meta).encode()
        root='Nessie.ayplug/'
        manifest=json.loads(data[root+'manifest.json'])
        manifest['version']='1.1.1'
        data[root+'manifest.json']=json.dumps(manifest).encode()
        canonical['CMakeLists.txt']=b'project(Nessie VERSION 1.1.1 LANGUAGES C CXX)'
        data[root+'SOURCE.txt']=r.source_notice('ayaori-nessie',COMMIT)
        path=self.root/f'Nessie-1.1.1-{target}.ayplug.zip'
        return path,data,canonical

    def test_source_free_exact_version_source_and_installed_notices(self):
        for target in r.TARGETS:
            path,data,canonical=self.source_free(target)
            write(path,data)
            with self.assertRaises(ValueError):
                r.validate_zip(path,'ayaori-nessie',COMMIT,'v1.1.1',target)
            with patch.object(r,'tracked_source',return_value=canonical), \
                 patch.object(r.subprocess,'check_output',return_value=(COMMIT+'\n').encode()):
                got=r.validate_zip(path,'ayaori-nessie',COMMIT,'v1.1.1',target,self.root)
                self.assertEqual(got['layout'],r.BINARY_LAYOUT)
                with zipfile.ZipFile(path) as z:
                    self.assertFalse(any(n.startswith('Source/') for n in z.namelist()))
                    self.assertIn('Nessie.ayplug/LICENSE',z.namelist())
                    self.assertIn('Nessie.ayplug/NOTICE',z.namelist())
                    self.assertEqual(z.read('Nessie.ayplug/SOURCE.txt'),r.source_notice('ayaori-nessie',COMMIT))
                for key in ('Nessie.ayplug/SOURCE.txt','Nessie.ayplug/NOTICE','Source/CMakeLists.txt',
                            'Nessie.ayplug/private.blend','Nessie-source.zip'):
                    bad=dict(data);bad[key]=b'Wrong or unwanted'
                    write(path,bad)
                    with self.assertRaises(ValueError,msg=key):
                        r.validate_zip(path,'ayaori-nessie',COMMIT,'v1.1.1',target,self.root)
            # A future build cannot remove its layout marker to smuggle in legacy Source/.
            legacy=dict(data)
            meta=json.loads(legacy['BUILD.json'])
            del meta['package_layout']
            legacy['BUILD.json']=json.dumps(meta).encode()
            del legacy['Nessie.ayplug/SOURCE.txt']
            legacy.update({'Source/ayaori-nessie/'+k:v for k,v in canonical.items()})
            write(path,legacy)
            with self.assertRaisesRegex(ValueError,'future packages must not embed sources'):
                r.validate_zip(path,'ayaori-nessie',COMMIT,'v1.1.1',target)
            write(path,data)
            with patch.object(r.subprocess,'check_output',return_value=b'b'*40):
                with self.assertRaises(ValueError):
                    r.validate_zip(path,'ayaori-nessie',COMMIT,'v1.1.1',target,self.root)

    def test_no_binary_repack_publication_at_historical_tag(self):
        for version in ('v1.0.0','v1.1.0'):
            with patch.object(r,'resolve_tag',side_effect=AssertionError('no network access')):
                with self.assertRaisesRegex(ValueError,'new version'):
                    r.publish('Nyan33/ayaori-nessie',version,COMMIT,[{'layout':r.BINARY_LAYOUT}])
        notes=r.release_notes('Nyan33/ayaori-nessie',COMMIT,True)
        self.assertIn(r.source_url('ayaori-nessie',COMMIT),notes)
        self.assertNotIn('matching sources and license notices',notes)

    def test_manual_historical_dispatch_rejects_repack_before_any_tag_access(self):
        args=['release.py','--dispatch','--repository','Nyan33/ayaori-nessie',
              '--tag','v1.1.0','--commit',COMMIT]
        with patch('sys.argv',args), patch.dict(r.os.environ,{'GITHUB_ACTIONS':'true'}), \
             patch.object(r,'validate_assets',return_value=[{'layout':r.BINARY_LAYOUT}]), \
             patch.object(r,'verify_sources'), \
             patch.object(r,'api',side_effect=AssertionError('no tag read should occur')), \
             patch.object(r,'api_write',side_effect=AssertionError('no tag write should occur')):
            with self.assertRaisesRegex(ValueError,'new version'):
                r.main()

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
    def run_publisher_fixture(self,corrupt=False,create=False,published=False,extra=False,private_notes=False,require_existing=False):
        p,_=self.package();assets=[{'path':str(p),'name':p.name,'size':p.stat().st_size,'sha256':r.sha(p.read_bytes())}]
        pinfile=p.with_name(p.name+'.sha256');payloads={p.name:p.read_bytes(),pinfile.name:pinfile.read_bytes()}
        repo='Nyan33/ayaori-nessie';endpoint='repos/'+repo+'/releases/101'
        state={'id':101,'tag_name':'v1.0.0','name':'v1.0.0','body':r.release_notes(repo,COMMIT),
               'draft':not published,'url':'https://api.github.com/'+endpoint,
               'html_url':'https://github.com/'+repo+'/releases/tag/v1.0.0','assets':[]}
        byid={};calls=[];created=[not create]
        if private_notes:state['body']='Private owner note; not approved for publication'
        if not create:
            for i,(name,raw) in enumerate(payloads.items(),201):
                state['assets'].append({'id':i,'name':name,'size':len(raw)});byid[i]=raw
        if extra:state['assets'].append({'id':999,'name':'unrelated.txt','size':1})
        def api(path):
            calls.append(('get',path))
            if '/releases/tags/' in path:raise AssertionError('Draft lookup by tag is forbidden')
            if '/git/ref/' in path:return {'object':{'type':'commit','sha':COMMIT}}
            if path==endpoint:return state.copy()
            raise AssertionError(path)
        def gh(*args,**kw):
            calls.append(('gh',*args))
            if args[:2]==('api','--paginate'):
                return type('R',(),{'stdout':json.dumps([[state] if created[0] else []]).encode()})()
            if '--method' in args and args[args.index('--method')+1]=='POST':
                path=Path(args[args.index('--input')+1]);raw=path.read_bytes();i=201+len(state['assets'])
                item={'id':i,'name':path.name,'size':len(raw)};state['assets'].append(item);byid[i]=raw
                return type('R',(),{'stdout':json.dumps(item).encode()})()
            if args[:1]==('api',) and '/releases/assets/' in str(args[-1]):
                i=int(str(args[-1]).rsplit('/',1)[1]);raw=b'corrupt' if corrupt else byid[i]
                return type('R',(),{'stdout':raw})()
            raise AssertionError(args)
        def write(path,method,body):
            calls.append(('write',method,path,body))
            if method=='POST':created[0]=True;state.update(body)
            elif method=='PATCH':self.assertEqual(path,endpoint);state['draft']=body['draft']
            else:raise AssertionError(method)
            return state.copy()
        with patch.object(r,'api',api),patch.object(r,'gh',gh),patch.object(r,'api_write',write):
            if corrupt or extra or private_notes or (create and require_existing):
                with self.assertRaises(ValueError):r.publish(repo,'v1.0.0',COMMIT,assets,require_existing=require_existing)
            else:r.publish(repo,'v1.0.0',COMMIT,assets,require_existing=require_existing)
        return calls,state
    def test_corrupt_release_never_publishes(self):
        calls,state=self.run_publisher_fixture(corrupt=True)
        self.assertTrue(state['draft']);self.assertFalse(any(c[:2]==('write','PATCH') for c in calls))
    def test_existing_draft_downloads_before_publication(self):
        calls,state=self.run_publisher_fixture()
        self.assertFalse(state['draft'])
        self.assertFalse(any(c[:2]==('write','POST') for c in calls),'exact draft must be reused')
        downloads=[i for i,c in enumerate(calls) if c[:2]==('gh','api') and '/releases/assets/' in str(c[-1])]
        self.assertEqual(len(downloads),2)
        self.assertLess(max(downloads),next(i for i,c in enumerate(calls) if c[:2]==('write','PATCH')))
    def test_created_draft_uses_returned_id(self):
        calls,state=self.run_publisher_fixture(create=True)
        self.assertFalse(state['draft'])
        self.assertEqual(len([c for c in calls if c[:2]==('write','POST')]),1)
        self.assertTrue(any(c==('get','repos/Nyan33/ayaori-nessie/releases/101') for c in calls))
    def test_missing_recovery_draft_never_creates_another(self):
        calls,state=self.run_publisher_fixture(create=True,require_existing=True)
        self.assertTrue(state['draft']);self.assertFalse(any(c[0]=='write' for c in calls))
    def test_published_exact_assets_are_idempotent(self):
        calls,state=self.run_publisher_fixture(published=True)
        self.assertFalse(state['draft']);self.assertFalse(any(c[0]=='write' for c in calls))
    def test_unrelated_release_assets_never_mutate(self):
        calls,state=self.run_publisher_fixture(extra=True)
        self.assertTrue(state['draft']);self.assertFalse(any(c[0]=='write' for c in calls))
    def test_private_draft_notes_never_publish(self):
        calls,state=self.run_publisher_fixture(private_notes=True)
        self.assertTrue(state['draft']);self.assertFalse(any(c[0]=='write' for c in calls))
    def test_wrong_remote_tag_never_mutates(self):
        with patch.object(r,'api',return_value={'object':{'type':'commit','sha':'c'*40}}),patch.object(r,'gh') as gh:
            with self.assertRaises(ValueError):r.publish('Nyan33/ayaori-nessie','v1.0.0',COMMIT,[])
            gh.assert_not_called()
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
