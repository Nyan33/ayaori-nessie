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
RESERVED={'CON','PRN','AUX','NUL',*(f'COM{i}' for i in range(1,10)),*(f'LPT{i}' for i in range(1,10))}

def need(ok,why):
    if not ok: raise ValueError(why)

def sha(data): return hashlib.sha256(data).hexdigest()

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

def validate_zip(path,repo,commit,tag,target):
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
        need(re.fullmatch(r'[0-9a-f]{40}',meta.get('sdk_commit','')),'missing exact SDK source pin')
        manifest=json.loads(read(package+'/manifest.json'),object_pairs_hook=pairs)
        abi=1 if name in ('Nessie','Ginny') else 2
        need(manifest.get('format')=='ayplug' and manifest.get('abi')==abi and meta.get('abi')==abi,'native ABI changed')
        need(manifest.get('id')=='org.ayaori.'+name.lower() and manifest.get('target')==target,'native identity/target mismatch')
        module=name+('.dll' if target.startswith('windows') else '.so')
        need(manifest.get('module')==module,'unexpected native module name')
        binary=read(package+'/'+module);digest=sha(binary)
        need(manifest.get('sha256')==digest and meta.get('module_sha256')==digest,'module digest mismatch')
        need(read(package+'.sha256').decode().strip()==digest,'native trust pin mismatch')
        if abi==2: need(manifest.get('version')==version,'native manifest semantic version mismatch')
        if target.startswith('windows'):
            need(binary[:2]==b'MZ' and len(binary)>=64,'not a PE module')
            offset=struct.unpack_from('<I',binary,0x3c)[0]
            need(offset+6<=len(binary) and binary[offset:offset+4]==b'PE\x00\x00' and struct.unpack_from('<H',binary,offset+4)[0]==0x8664,'not an x86-64 PE module')
        else:
            need(binary[:6]==b'\x7fELF\x02\x01' and len(binary)>=64 and struct.unpack_from('<H',binary,18)[0]==62,'not an x86-64 ELF module')
        source='Source/'+repo+'/'
        cmake=read(source+'CMakeLists.txt').decode()
        need(re.search(r'project\('+name+r' VERSION '+re.escape(version)+r' LANGUAGES',cmake),'source project version mismatch')
        read(source+'LICENSE');read(source+'.github/scripts/build.py');read(source+'.github/scripts/release.py')
        if abi==1:
            read('Source/ayaori-native-sdk/LICENSE')
            read('Source/ayaori-native-sdk/native/Package.cmake')
            read('Source/ayaori-native-sdk/native/include/ayplug.h')
            read(source+'LICENSES/AGPL-3.0-only.txt')
            read(source+'Resources/chassis.jpg')
        else:
            read('Source/ayaori-plugin-sdk/LICENSE')
            read('Source/ayaori-plugin-sdk/include/ayaori/ayplug_v2.h')
            need(b'NOREF_VERSION' in read(source+'plugin/player.cpp'),'API must share project version')
        if name=='Ginny':
            read(source+'NOTICE');read(source+'RELINK.md')
            read(source+'third_party/nuked-opn2/ym3438.c')
            read(source+'LICENSES/LGPL-3.0-only.txt')
    return {'path':str(path),'name':path.name,'size':len(data),'sha256':sha(data),'target':target,'abi':abi}

def validate_assets(directory,repo,commit,tag):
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
        out.append(validate_zip(matches[0],repo,commit,tag,target))
    expected={x['name'] for x in out}|{x['name']+'.sha256' for x in out}
    need({p.name for p in files}==expected,'unexpected artifact file')
    return out

def tracked_source(checkout,paths=()):
    raw=subprocess.check_output(['git','archive','HEAD',*paths],cwd=checkout)
    with tarfile.open(fileobj=io.BytesIO(raw)) as archive:
        return {m.name:archive.extractfile(m).read() for m in archive if m.isfile()}

def verify_sources(assets,repo,commit,checkout):
    head=subprocess.check_output(['git','rev-parse','HEAD'],cwd=checkout).decode().strip()
    need(head==commit,'release checkout commit mismatch')
    legacy=repo in ('ayaori-nessie','ayaori-ginny')
    sdk=checkout/'.dependencies/sdk'
    sdk_head=subprocess.check_output(['git','rev-parse','HEAD'],cwd=sdk).decode().strip()
    paths=('native','LICENSE','engine.cpp','engine.hpp','automation.cpp','automation.hpp','project.cpp','project.hpp') if legacy else ()
    prefix='Source/'+('ayaori-native-sdk/' if legacy else 'ayaori-plugin-sdk/')
    expected={'Source/'+repo+'/'+n:v for n,v in tracked_source(checkout).items()}
    expected.update({prefix+n:v for n,v in tracked_source(sdk,paths).items()})
    for asset in assets:
        with zipfile.ZipFile(asset['path']) as z:
            meta=json.loads(z.read('BUILD.json'),object_pairs_hook=pairs)
            need(meta['sdk_commit']==sdk_head and meta['sdk_repository']==('Nyan33/ayaori' if legacy else 'Nyan33/ayaori-plugin-sdk'),'SDK source commit mismatch')
            names={n for n in z.namelist() if n.startswith('Source/')}
            need(names==set(expected),'corresponding source file set mismatch')
            for name,data in expected.items():
                need(z.read(name)==data,'corresponding source bytes mismatch: '+name)

def gh(*args,check=True):
    result=subprocess.run(['gh',*map(str,args)],capture_output=True,check=check)
    if check and result.stderr: print(result.stderr.decode(errors='replace'),end='')
    return result

def api(path): return json.loads(gh('api',path).stdout)

def publish(repo_full,tag,commit,assets):
    def check_remote_tag():
        ref=api('repos/'+repo_full+'/git/ref/tags/'+tag)['object']
        for _ in range(4):
            if ref['type']=='commit': break
            need(ref['type']=='tag','tag does not resolve to a commit')
            ref=api('repos/'+repo_full+'/git/tags/'+ref['sha'])['object']
        need(ref['type']=='commit' and ref['sha']==commit,'remote tag changed or targets another commit')
    check_remote_tag()
    all_files=[]
    for asset in assets:
        p=Path(asset['path']);all_files.extend([p,p.with_name(p.name+'.sha256')])
    expected={p.name:(p.stat().st_size,sha(p.read_bytes())) for p in all_files}
    # gh release view failure is not treated as absence: query releases read-only.
    releases=json.loads(gh('api','--paginate','--slurp','repos/'+repo_full+'/releases?per_page=100').stdout)
    existing=[r for page in releases for r in page if r['tag_name']==tag]
    need(len(existing)<=1,'ambiguous existing release')
    if not existing:
        notes=('Native .ayplug plug-in packages for Windows x86-64 and Linux x86-64.\n\n'
          'Extract the ZIP and keep the .ayplug folder intact. These are native Ayaori modules, not VST2/VST3. '
          'Each platform ZIP includes its module, manifest, trust pin, matching sources and license notices. '
          'A SHA-256 checksum detects corruption, not an independent signature.\n\n'
          'NoRef assets contain the native bank player, not a prebuilt recording editor.\n\n'
          'Source commit: '+commit+'\n')
        if repo_full!='Nyan33/ayaori-noref': notes=notes.replace('NoRef assets contain the native bank player, not a prebuilt recording editor.\n\n','')
        with tempfile.TemporaryDirectory() as work:
            text=Path(work)/'notes.md';text.write_text(notes)
            gh('release','create',tag,'--repo',repo_full,'--verify-tag','--draft','--title',tag,'--notes-file',text)
    release=api('repos/'+repo_full+'/releases/tags/'+tag)
    need(release['tag_name']==tag,'wrong release tag')
    actual={x['name']:x for x in release['assets']}
    need(set(actual)<=set(expected),'existing unrelated release assets; refusing mutation')
    missing=[p for p in all_files if p.name not in actual]
    need(release['draft'] or not missing,'published release is incomplete; refusing mutation')
    if missing: gh('release','upload',tag,*missing,'--repo',repo_full)
    release=api('repos/'+repo_full+'/releases/tags/'+tag)
    actual={x['name']:x for x in release['assets']}
    need(set(actual)==set(expected),'release asset set mismatch')
    # Download server bytes and verify every asset before changing draft status.
    with tempfile.TemporaryDirectory() as work:
        for name,(size,digest) in expected.items():
            need(actual[name]['size']==size,'server asset size mismatch')
            gh('release','download',tag,'--repo',repo_full,'--pattern',name,'--dir',work)
            p=Path(work)/name
            need(p.stat().st_size==size and sha(p.read_bytes())==digest,'server asset checksum mismatch')
    check_remote_tag()
    if release['draft']: gh('release','edit',tag,'--repo',repo_full,'--draft=false')
    release=api('repos/'+repo_full+'/releases/tags/'+tag)
    need(not release['draft'],'release remained a draft')
    print(json.dumps({'release':release['html_url'],'commit':commit,'assets':assets},indent=2))

def main():
    p=argparse.ArgumentParser();p.add_argument('--verify-only',action='store_true')
    p.add_argument('--artifacts',type=Path,default=Path('release-artifacts'))
    p.add_argument('--repository',default=os.getenv('GITHUB_REPOSITORY',''))
    p.add_argument('--commit',default=os.getenv('GITHUB_SHA',''))
    p.add_argument('--tag',default=os.getenv('GITHUB_REF_NAME',''))
    a=p.parse_args();need(a.repository.startswith('Nyan33/'),'unexpected owner')
    assets=validate_assets(a.artifacts,a.repository.split('/')[1],a.commit,a.tag)
    verify_sources(assets,a.repository.split('/')[1],a.commit,Path(__file__).resolve().parents[2])
    if a.verify_only: print(json.dumps(assets,indent=2));return
    need(os.getenv('GITHUB_EVENT_NAME')=='push' and os.getenv('GITHUB_REF')=='refs/tags/'+a.tag,'tag push only')
    need(os.getenv('GITHUB_ACTIONS')=='true','publication only in the bounded GitHub Actions job')
    publish(a.repository,a.tag,a.commit,assets)
if __name__=='__main__': main()
