# SPDX-License-Identifier: AGPL-3.0-only
"""Validate exact native .ayplug ZIPs; publish only verified tag assets.
No format conversion, package installation or native code execution occurs here.
"""
from pathlib import Path
import argparse, hashlib, io, json, os, re, stat, struct, subprocess, tarfile, tempfile, zipfile

TARGETS=('linux-x86_64','windows-x86_64')
MAX_ARCHIVE=64*1024*1024
MAX_TOTAL=128*1024*1024
MAX_FILE=32*1024*1024
BINARY_LAYOUT='binary-only-v1'
SOURCE_LAYOUT='bundled-source-v0'
HISTORICAL_TAGS={'v1.0.0','v1.1.0'}
RESERVED={'CON','PRN','AUX','NUL',*(f'COM{i}' for i in range(1,10)),*(f'LPT{i}' for i in range(1,10))}

def need(ok,why):
    if not ok: raise ValueError(why)

def sha(data): return hashlib.sha256(data).hexdigest()

def source_url(repo,commit):
    need(repo in ('ayaori-ginny','ayaori-nessie') and re.fullmatch(r'[0-9a-f]{40}',commit),
         'exact corresponding source required')
    return 'https://github.com/Nyan33/'+repo+'/archive/'+commit+'.zip'

def source_notice(repo,commit):
    return ('Corresponding source, including the vendored SDK, licenses and build scripts:\n'
            +source_url(repo,commit)+'\n').encode('ascii')

def pairs(items):
    result={}
    for key,value in items:
        need(key not in result,'duplicate JSON field')
        result[key]=value
    return result

def safe_path(name):
    need(name and len(name)<=240 and '\\' not in name and ':' not in name,'unsafe ZIP path')
    parts=name.split('/')
    for part in parts:
        need(part not in ('','.','..') and re.fullmatch(r'[A-Za-z0-9._-]+',part),'unsafe ZIP component')
        need(not part.endswith('.') and part.split('.')[0].upper() not in RESERVED,'Windows-reserved ZIP path')

def native_machine(binary,target):
    if target=='windows-x86_64':
        need(binary[:2]==b'MZ' and len(binary)>=64,'not a PE module')
        offset=struct.unpack_from('<I',binary,0x3c)[0]
        need(offset+6<=len(binary) and binary[offset:offset+4]==b'PE\x00\x00' and struct.unpack_from('<H',binary,offset+4)[0]==0x8664,'not an x86-64 PE module')
    else:
        need(target=='linux-x86_64' and binary[:6]==b'\x7fELF\x02\x01' and len(binary)>=64 and struct.unpack_from('<H',binary,18)[0]==62,'not an x86-64 ELF module')


NESSIE_FACTORY = (
    "01-Square-lead", "02-Reed-25pct", "03-Arcade-pluck", "04-Minor-coin",
    "05-Dive", "06-Hollow-bass", "07-Octave-steps", "08-Short-triangle",
    "09-Closed-hat", "10-Metal-spring", "11-Snare-fizz", "12-Kick-native-rate",
    "13-Kick-tape-down", "14-Drum-roll", "15-Four-pad-kit",
)


def nessie_bundle(z, read, manifest, target, digest, read_source, notice=None):
    package='Nessie.ayplug/'
    need(set(manifest)=={'format','abi','id','name','vendor','version','role','target',
                         'module','sha256','inputs','outputs','midi'},'processor manifest shape')
    need(manifest['name']=='Nessie' and manifest['vendor']=='Ayaori' and
         manifest['role']=='instrument' and manifest['inputs']==0 and manifest['outputs']==2 and
         manifest['midi'] is True,'processor must accept MIDI and output stereo')
    editor='NessieEditor.'+('dll' if target=='windows-x86_64' else 'so')
    asset='resources/Nessie.glb'
    notices={'LICENSE','NOTICE'} | {
        'LICENSES/'+stem+'.txt' for stem in ('AGPL-3.0-only',
        'GPL-3.0-only','OFL-1.1')}
    factory={'Presets/'+name+'.aypreset' for name in NESSIE_FACTORY}
    if notice is not None:
        need(read(package+'SOURCE.txt')==notice,'corresponding source link mismatch')
        notices_available=notices | {'SOURCE.txt'}
    else:
        notices_available=notices
    expected={'manifest.json',manifest['module'],'editor.json',editor,asset} | notices_available | factory
    need({p for p in z.namelist() if p.startswith(package)}=={package+p for p in expected},
         'package must contain exactly the processor, editor, artwork, 15 factory patches and notices')
    for path in notices:
        need(read(package+path).replace(b'\r\n',b'\n')==read_source(path).replace(b'\r\n',b'\n'),
             'licensing files differ from source')
    descriptor=json.loads(read(package+'editor.json'),object_pairs_hook=pairs)
    gui=read(package+editor)
    native_machine(gui,target)
    plate=read(package+asset)
    need(plate==read_source("Resources/Nessie.glb"),"runtime texture differs from its source")
    need(plate[:8]==b'glTF\x02\x00\x00\x00' and len(plate)>=20 and
         struct.unpack_from('<I',plate,8)[0]==len(plate),'invalid faceplate')
    need(descriptor=={'format':'ayeditor','abi':1,'id':manifest['id'],'backend':'qt6-widgets',
                      'processorSha256':digest,'module':editor,'sha256':sha(gui),
                      'asset':asset,'assetSha256':sha(plate)},'processor/editor/artwork identity mismatch')
    patches=set()
    for path in factory:
        patch=read(package+path)
        identifier=manifest['id'].encode("ascii")
        start=16+len(identifier)
        need(patch[:12]==struct.pack("<4sHHI",b"AYP3",257,0,len(identifier)) and
             patch[16:start]==identifier and patch[start:start+8]==struct.pack("<4sI",b"NES2",1),
             'expected internal SDK 2.2 Nessie preset without external media')
        length=struct.unpack_from('<I',patch,12)[0]
        need(length==18988 and len(patch)==start+length+64 and
             sha(patch[:-64]).encode()==patch[-64:],'bad preset size or digest')
        patches.add(patch[-64:])
    need(len(patches)==len(factory),'duplicate factory patches')
    for path in ('src/plugin.cpp','src/v2.hpp','tools/factory.cpp','editor/entry.cpp',
                 'editor/panel.cpp','Resources/chassis.jpg','src/legacy/aychip.hpp',
                 'sdk/vendor/include/ayaori/ayplug_v2.h','sdk/vendor/include/ayaori/aypreset.hpp',
                 'sdk/vendor/include/ayaori/ay_editor_state_v1.h'):
        need(read_source(path),'incomplete corresponding source')


def validate_zip(path,repo,commit,tag,target,source_checkout=None):
    need(path.is_file() and not path.is_symlink(),'regular archive required')
    need(0<path.stat().st_size<=MAX_ARCHIVE,'archive size limit')
    data=path.read_bytes()
    need(data[:4]==b'PK\x03\x04' and data[-22:-18]==b'PK\x05\x06','ordinary ZIP without trailing data required')
    expected=path.with_name(path.name+'.sha256')
    need(expected.is_file() and expected.read_text().strip()==sha(data)+'  '+path.name,'archive checksum mismatch')
    version=tag.removeprefix('v')
    need(re.fullmatch(r'(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)',version),'numeric version tag required')
    name=repo.removeprefix('ayaori-').title() if repo!='ayaori-noref' else 'NoRef'
    need(path.name==f'{name}-{version}-{target}.ayplug.zip','wrong archive name')
    package=name+'.ayplug'
    with zipfile.ZipFile(path) as z:
        need(not z.comment,'ZIP comments are not allowed')
        entries=z.infolist();need(1<=len(entries)<=512,'ZIP entry limit')
        seen=set();total=0
        for item in entries:
            safe_path(item.orig_filename)
            need(item.filename==item.orig_filename,'normalized ZIP filename forbidden')
            safe_path(item.filename)
            folded=item.filename.casefold();need(folded not in seen,'case-fold duplicate ZIP entry');seen.add(folded)
            mode=item.external_attr>>16
            need(stat.S_IFMT(mode) in (0,stat.S_IFREG) and not item.is_dir(),'links and directory entries forbidden')
            need(not item.flag_bits&1 and item.compress_type in (zipfile.ZIP_STORED,zipfile.ZIP_DEFLATED),'unsupported ZIP encoding')
            need(0<=item.file_size<=MAX_FILE,'entry size limit');total+=item.file_size
            need(total<=MAX_TOTAL,'ZIP expansion limit')
            allowed=item.filename.startswith(package+'/') or item.filename.startswith('Source/') or item.filename in (package+'.sha256','BUILD.json','INSTALL.txt')
            need(allowed,'unexpected ZIP root')
            need(not item.filename.endswith('.blend') and Path(item.filename).name!='make_knob.py','unrelated modelling sources forbidden')
        def read(name):
            item=z.getinfo(name)
            with z.open(item) as f: content=f.read(MAX_FILE+1)
            need(len(content)==item.file_size and len(content)<=MAX_FILE,'entry length mismatch')
            return content
        # Read all entries, not only the module: validate CRCs and bounded expansion.
        for item in entries: read(item.filename)
        meta=json.loads(read('BUILD.json'),object_pairs_hook=pairs)
        need(meta.get('plugin')==name and meta.get('plugin_version')==version,'build name/version mismatch')
        need(meta.get('commit')==commit and meta.get('target')==target and meta.get('tests')=='passed','build provenance mismatch')
        modern=name=='Nessie' and version!='1.0.0'
        layout=meta.get('package_layout',SOURCE_LAYOUT)
        need(layout in (SOURCE_LAYOUT,BINARY_LAYOUT),'unknown package layout')
        binary_only=layout==BINARY_LAYOUT
        need(binary_only or 'v'+version in HISTORICAL_TAGS,'future packages must not embed sources')
        if binary_only:
            need(modern and source_checkout is not None,'binary-only verification needs exact tagged source')
            need(not any(n.startswith('Source/') for n in z.namelist()),'source embedded in binary ZIP')
            head=subprocess.check_output(['git','rev-parse','HEAD'],cwd=source_checkout).decode().strip()
            need(head==commit,'binary-only source checkout commit mismatch')
            canonical=tracked_source(source_checkout)
            def read_source(relative):
                need(relative in canonical,'missing corresponding source: '+relative)
                return canonical[relative]
        else:
            def read_source(relative): return read('Source/'+repo+'/'+relative)
        need(re.fullmatch(r'[0-9a-f]{40}',meta.get('sdk_tree' if modern else 'sdk_commit','')),'missing exact SDK source pin')
        manifest=json.loads(read(package+'/manifest.json'),object_pairs_hook=pairs)
        abi=1 if name in ('Nessie','Ginny') and not modern else 2
        need(manifest.get('format')=='ayplug' and manifest.get('abi')==abi and meta.get('abi')==abi,'native ABI changed')
        need(manifest.get('id')=='org.ayaori.'+name.lower() and manifest.get('target')==target,'native identity/target mismatch')
        module=name+('.dll' if target.startswith('windows') else '.so')
        need(manifest.get('module')==module,'unexpected native module name')
        binary=read(package+'/'+module);digest=sha(binary)
        need(manifest.get('sha256')==digest and meta.get('module_sha256')==digest,'module digest mismatch')
        need(read(package+'.sha256').decode().strip()==digest,'native trust pin mismatch')
        if abi==2: need(manifest.get('version')==version,'native manifest semantic version mismatch')
        native_machine(binary,target)
        cmake=read_source('CMakeLists.txt').decode()
        need(re.search(r'project\('+name+r' VERSION '+re.escape(version)+r' LANGUAGES',cmake),'source project version mismatch')
        read_source('LICENSE');read_source('.github/scripts/build.py');read_source('.github/scripts/release.py')
        if abi==1:
            read('Source/ayaori-native-sdk/LICENSE')
            read('Source/ayaori-native-sdk/native/Package.cmake')
            read('Source/ayaori-native-sdk/native/include/ayplug.h')
            read_source('LICENSES/AGPL-3.0-only.txt')
            read_source('Resources/chassis.jpg')
        elif modern:
            nessie_bundle(z,read,manifest,target,digest,read_source,
                          source_notice(repo,commit) if binary_only else None)
        else:
            read('Source/ayaori-plugin-sdk/LICENSE')
            read('Source/ayaori-plugin-sdk/include/ayaori/ayplug_v2.h')
            need(b'NOREF_VERSION' in read_source('plugin/player.cpp'),'API must share project version')
        if name=='Ginny':
            read_source('NOTICE');read_source('RELINK.md')
            read_source('third_party/nuked-opn2/ym3438.c')
            read_source('LICENSES/LGPL-3.0-only.txt')
    return {'path':str(path),'name':path.name,'size':len(data),'sha256':sha(data),'target':target,'abi':abi,'layout':layout}

def validate_assets(directory,repo,commit,tag,source_checkout=None):
    need(re.fullmatch(r'ayaori-(nessie|ginny|noref)',repo),'unexpected repository')
    need(re.fullmatch(r'[0-9a-f]{40}',commit),'exact commit required')
    files=[p for p in directory.rglob('*') if p.is_file()]
    need(len(files)==4,'exactly two platform ZIPs and two SHA-256 files required')
    name=repo.removeprefix('ayaori-').title() if repo!='ayaori-noref' else 'NoRef'
    out=[]
    for target in TARGETS:
        leaf=f'{name}-{tag.removeprefix("v")}-{target}.ayplug.zip'
        matches=[p for p in files if p.name==leaf]
        need(len(matches)==1,'missing or duplicate platform artifact')
        out.append(validate_zip(matches[0],repo,commit,tag,target,source_checkout))
    need(len({x['layout'] for x in out})==1,'platform package layouts differ')
    expected={x['name'] for x in out}|{x['name']+'.sha256' for x in out}
    need({p.name for p in files}==expected,'unexpected artifact file')
    return out

def tracked_source(checkout,paths=(),windows=False):
    # Match the exact, known Git archive encoding used by the build platform.
    raw=subprocess.check_output(['git','-c','core.autocrlf='+str(windows).lower(),'archive','HEAD',*paths],cwd=checkout)
    with tarfile.open(fileobj=io.BytesIO(raw)) as archive:
        return {m.name:archive.extractfile(m).read() for m in archive if m.isfile()}

def verify_sources(assets,repo,commit,checkout):
    head=subprocess.check_output(['git','rev-parse','HEAD'],cwd=checkout).decode().strip()
    need(head==commit,'release checkout commit mismatch')
    # Nessie 1.0.0 used the external ABI 1 SDK. New builds use the audited,
    # vendored subset so neither compilation nor verification needs a moving ref.
    modern=repo=='ayaori-nessie' and assets and all(asset['abi']==2 for asset in assets)
    legacy=repo in ('ayaori-nessie','ayaori-ginny') and not modern
    sdk=checkout/'.dependencies/sdk'
    sdk_head=subprocess.check_output(['git','rev-parse','HEAD:sdk/vendor' if modern else 'HEAD'],
                                     cwd=checkout if modern else sdk).decode().strip()
    layouts={asset.get('layout',SOURCE_LAYOUT) for asset in assets}
    need(len(layouts)==1,'platform package layouts differ')
    if layouts=={BINARY_LAYOUT}:
        need(modern,'binary-only verification needs the matching vendored SDK')
        for asset in assets:
            with zipfile.ZipFile(asset['path']) as z:
                meta=json.loads(z.read('BUILD.json'),object_pairs_hook=pairs)
                need(meta['sdk_tree']==sdk_head and meta['sdk_repository']=='Nyan33/ayaori-plugin-sdk',
                     'SDK source commit mismatch')
                need(z.read(repo.rsplit('-',1)[1].title()+'.ayplug/SOURCE.txt')==source_notice(repo,commit),
                     'corresponding source link mismatch')
        return
    paths=('native','LICENSE','engine.cpp','engine.hpp','automation.cpp','automation.hpp','project.cpp','project.hpp') if legacy else ()
    prefix='Source/'+('ayaori-native-sdk/' if legacy else 'ayaori-plugin-sdk/')
    canonical={'Source/'+repo+'/'+n:v for n,v in tracked_source(checkout).items()}
    if not modern:canonical.update({prefix+n:v for n,v in tracked_source(sdk,paths).items()})
    for asset in assets:
        windows=asset['target']=='windows-x86_64'
        expected={'Source/'+repo+'/'+n:v for n,v in tracked_source(checkout,windows=windows).items()}
        if not modern:expected.update({prefix+n:v for n,v in tracked_source(sdk,paths,windows=windows).items()})
        need(set(expected)==set(canonical),'source encoding changed file set')
        for name,data in expected.items():
            if data!=canonical[name]:
                need(windows and b'\0' not in data and data.replace(b'\r\n',b'\n')==canonical[name],
                     'non-CRLF source transformation: '+name)
                data.decode('utf-8')  # Binary sources may never take a text conversion path.
        with zipfile.ZipFile(asset['path']) as z:
            meta=json.loads(z.read('BUILD.json'),object_pairs_hook=pairs)
            need(meta['sdk_tree' if modern else 'sdk_commit']==sdk_head and meta['sdk_repository']==('Nyan33/ayaori' if legacy else 'Nyan33/ayaori-plugin-sdk'),'SDK source commit mismatch')
            names={n for n in z.namelist() if n.startswith('Source/')}
            need(names==set(expected),'corresponding source file set mismatch')
            for name,data in expected.items():
                need(z.read(name)==data,'corresponding source bytes mismatch: '+name)

def gh(*args,check=True,input_data=None):
    result=subprocess.run(['gh',*map(str,args)],capture_output=True,input=input_data)
    if result.stderr: print(result.stderr.decode(errors='replace'),end='')
    if check: result.check_returncode()
    return result

def api(path): return json.loads(gh('api',path).stdout)

# One-off, reviewed recovery of the original immutable v1.0.0 builds only.
RECOVERY={
 'Nyan33/ayaori-nessie':('e19025a3f5084188ba6291501f4ea4d3ae62e58a','49059909655'),
 'Nyan33/ayaori-ginny':('dcf795943e98b005a8eca41384b8530d8eb2118c','49059914746'),
 'Nyan33/ayaori-noref':('1a788896092beef2273a2ead111e137abf1bc87a','49060000880'),
}

def resolve_tag(repo,tag):
    ref=api('repos/'+repo+'/git/ref/tags/'+tag)['object']
    for _ in range(4):
        if ref['type']=='commit': break
        need(ref['type']=='tag','tag does not resolve to a commit')
        ref=api('repos/'+repo+'/git/tags/'+ref['sha'])['object']
    need(ref['type']=='commit','unresolved tag')
    return ref['sha']

def check_recovery(repo):
    need(repo in RECOVERY,'repository not approved for recovery')
    need(os.getenv('GITHUB_ACTIONS')=='true' and os.getenv('GITHUB_EVENT_NAME')=='push' and
         os.getenv('GITHUB_REF')=='refs/heads/release-recovery/v1.0.0','manual recovery branch only')
    current=os.getenv('GITHUB_SHA','')
    need(re.fullmatch(r'[0-9a-f]{40}',current),'exact recovery commit required')
    main=api('repos/'+repo+'/git/ref/heads/main')['object']
    need(main['type']=='commit' and main['sha']==current,'recovery branch must be exactly trusted main')
    checkout=Path(__file__).resolve().parents[2]
    head=subprocess.check_output(['git','rev-parse','HEAD'],cwd=checkout).decode().strip()
    need(head==current,'recovery code checkout mismatch')
    commit,run=RECOVERY[repo]
    need(resolve_tag(repo,'v1.0.0')==commit,'original v1.0.0 tag changed')
    original=api('repos/'+repo+'/actions/runs/'+run)
    need(original['head_sha']==commit and original['head_branch']=='v1.0.0' and
         original['event']=='push' and original['status']=='completed' and
         original['path']=='.github/workflows/build.yml','wrong original tag build')
    jobs=api('repos/'+repo+'/actions/runs/'+run+'/jobs?filter=latest&per_page=100')['jobs']
    for target in TARGETS:
        matching=[j for j in jobs if j['name']==target]
        need(len(matching)==1 and matching[0]['status']=='completed' and matching[0]['conclusion']=='success',
             'original native platform build was not successful')
    return commit,run

def release_notes(repo,commit,binary_only=False):
    notes=('Native .ayplug plug-in packages for Windows x86-64 and Linux x86-64.\n\n'
      'Extract the ZIP and keep the .ayplug folder intact. These are native Ayaori modules, not VST2/VST3. '
      'Each platform ZIP includes its module, manifest, trust pin, matching sources and license notices. '
      'A SHA-256 checksum detects corruption, not an independent signature.\n\n'
      'NoRef assets contain the native bank player, not a prebuilt recording editor.\n\n'
      'Source commit: '+commit+'\n')
    if repo!='Nyan33/ayaori-noref':notes=notes.replace('NoRef assets contain the native bank player, not a prebuilt recording editor.\n\n','')
    if repo=='Nyan33/ayaori-nessie' and commit!=RECOVERY[repo][0]:
        notes+='\nChoose Nessie in Add Instrument in ABI 2 Studio. Trust the processor and editor separately. SDK 2.2 editor-state support enables full patch editing. The 15 factory .aypreset files are ready to play. No ROM or separate player is needed.\n'
    if binary_only:
        notes=notes.replace('matching sources and license notices','license notices and an exact source pointer')
        notes+='\n[Corresponding Source at this exact commit]('+source_url(repo.split('/')[1],commit)+'). '
        notes+='The automatic GitHub Source code download for this tag contains the same project and vendored SDK.\n'
    return notes

def api_write(path,method,payload):
    return json.loads(gh('api','--method',method,path,'--input','-',input_data=json.dumps(payload).encode()).stdout)

def release_layout(tag,assets):
    layouts={item.get('layout',SOURCE_LAYOUT) for item in assets}
    need(layouts in ({BINARY_LAYOUT},{SOURCE_LAYOUT}),'mixed, empty or unknown release artifact layout')
    binary_only=layouts=={BINARY_LAYOUT}
    # Never use the new layout for a historical tag, even if it is missing.
    need(not binary_only or tag not in HISTORICAL_TAGS,'binary-only packages require a new version')
    need(binary_only or tag in HISTORICAL_TAGS,'future packages must not embed sources')
    return binary_only

def publish(repo_full,tag,commit,assets,guard=None,require_existing=False):
    notes=release_notes(repo_full,commit,release_layout(tag,assets))
    def check_remote_tag():
        need(resolve_tag(repo_full,tag)==commit,'remote tag changed or targets another commit')
        if guard: guard()
    check_remote_tag()
    all_files=[]
    for asset in assets:
        p=Path(asset['path']);all_files.extend([p,p.with_name(p.name+'.sha256')])
    expected={p.name:(p.stat().st_size,sha(p.read_bytes())) for p in all_files}
    releases=json.loads(gh('api','--paginate','--slurp','repos/'+repo_full+'/releases?per_page=100').stdout)
    existing=[r for page in releases for r in page if r['tag_name']==tag]
    need(len(existing)<=1,'ambiguous existing release; do not create another draft')
    if existing:
        release_id=existing[0]['id']
    else:
        need(not require_existing,'expected recovery draft is missing; owner review required, no new draft created')
        # Save the created record's numeric identity; unpublished drafts are not
        # reliably returned by GitHub's published-release-by-tag endpoint.
        created=api_write('repos/'+repo_full+'/releases','POST',
            {'tag_name':tag,'target_commitish':commit,'name':tag,'body':notes,'draft':True})
        need(created['tag_name']==tag and created['draft'] is True,'unexpected created release')
        release_id=created['id']
    need(type(release_id) is int and release_id>0,'invalid release identity')
    endpoint='repos/'+repo_full+'/releases/'+str(release_id)
    def record():
        value=api(endpoint)
        need(value['id']==release_id and value['tag_name']==tag,'release identity/tag mismatch')
        need(value['url']=='https://api.github.com/'+endpoint,'release belongs to another repository')
        need(value['html_url'].startswith('https://github.com/'+repo_full+'/releases/'),'unexpected release URL')
        return value
    release=record()
    if release['draft']:
        need(release['name']==tag and release['body'].strip()==notes.strip(),
             'existing draft notes/title require owner review; refusing publication')
    actual={x['name']:x for x in release['assets']}
    need(len(actual)==len(release['assets']),'duplicate release asset names')
    need(set(actual)<=set(expected),'existing unrelated release assets; refusing mutation')
    missing=[p for p in all_files if p.name not in actual]
    need(release['draft'] or not missing,'published release is incomplete; refusing mutation')
    for path in missing:
        content_type='application/zip' if path.name.endswith('.zip') else 'text/plain'
        url='https://uploads.github.com/repos/'+repo_full+'/releases/'+str(release_id)+'/assets?name='+path.name
        response=gh('api','--hostname','github.com','--method','POST',url,
                    '--header','Content-Type: '+content_type,'--input',path)
        item=json.loads(response.stdout)
        need(item['name']==path.name and item['size']==path.stat().st_size,'uploaded asset identity mismatch')
    release=record();actual={x['name']:x for x in release['assets']}
    need(set(actual)==set(expected),'release asset set mismatch')
    for name,(size,digest) in expected.items():
        item=actual[name]
        need(type(item['id']) is int and item['id']>0 and item['size']==size,'server asset identity/size mismatch')
        raw=gh('api','--header','Accept: application/octet-stream',
               'repos/'+repo_full+'/releases/assets/'+str(item['id'])).stdout
        need(len(raw)==size and sha(raw)==digest,'server asset checksum mismatch')
    check_remote_tag()
    if release['draft']:
        updated=api_write(endpoint,'PATCH',{'draft':False})
        need(updated['id']==release_id and updated['tag_name']==tag and not updated['draft'],'unexpected publication response')
    release=record();need(not release['draft'],'release remained a draft')
    print(json.dumps({'release':release['html_url'],'release_id':release_id,'commit':commit,'assets':assets},indent=2))

def main():
    p=argparse.ArgumentParser();p.add_argument('--verify-only',action='store_true')
    p.add_argument('--artifacts',type=Path,default=Path('release-artifacts'))
    p.add_argument('--repository',default=os.getenv('GITHUB_REPOSITORY',''))
    p.add_argument('--commit',default=os.getenv('GITHUB_SHA',''))
    p.add_argument('--tag',default=os.getenv('GITHUB_REF_NAME',''))
    p.add_argument('--dispatch',action='store_true')
    p.add_argument('--recover',action='store_true')
    p.add_argument('--check-recovery-only',action='store_true')
    p.add_argument('--source-checkout',type=Path,default=Path(__file__).resolve().parents[2])
    a=p.parse_args();need(a.repository.startswith('Nyan33/'),'unexpected owner')
    if a.recover or a.check_recovery_only:
        a.commit,_=check_recovery(a.repository);a.tag='v1.0.0'
        if a.check_recovery_only:
            print('Approved original tag build:',a.repository,a.commit);return
    assets=validate_assets(a.artifacts,a.repository.split('/')[1],a.commit,a.tag,a.source_checkout)
    verify_sources(assets,a.repository.split('/')[1],a.commit,a.source_checkout)
    if a.verify_only: print(json.dumps(assets,indent=2));return
    need(os.getenv('GITHUB_ACTIONS')=='true','publication only in the bounded GitHub Actions job')
    if a.dispatch:
        release_layout(a.tag,assets)  # Reject a historical repack before any tag API call.
        need(not a.recover and a.repository=='Nyan33/ayaori-nessie' and a.tag=='v1.1.0' and
             os.getenv('GITHUB_REPOSITORY')==a.repository and
             os.getenv('GITHUB_EVENT_NAME')=='workflow_dispatch' and os.getenv('GITHUB_REF')=='refs/heads/main' and
             a.commit==os.getenv('GITHUB_SHA')==os.getenv('NESSIE_RELEASE_COMMIT') and
             re.fullmatch(r'[0-9a-f]{40}',a.commit), 'exact release dispatch on Nessie main required')
        current=api('repos/'+a.repository+'/git/ref/heads/main')['object']
        need(current['type']=='commit' and current['sha']==a.commit,'Nessie main advanced')
        matches=api('repos/'+a.repository+'/git/matching-refs/tags/'+a.tag)
        exact=[ref for ref in matches if ref['ref']=='refs/tags/'+a.tag]
        if not exact:
            api_write('repos/'+a.repository+'/git/refs','POST',{'ref':'refs/tags/'+a.tag,'sha':a.commit})
        need(resolve_tag(a.repository,a.tag)==a.commit,'existing tag differs; do not move it')
    else:
        need(a.recover or (os.getenv('GITHUB_EVENT_NAME')=='push' and os.getenv('GITHUB_REF')=='refs/tags/'+a.tag),'tag push or approved recovery only')
    publish(a.repository,a.tag,a.commit,assets,(lambda:check_recovery(a.repository)) if a.recover else None,require_existing=a.recover)
if __name__=='__main__': main()
