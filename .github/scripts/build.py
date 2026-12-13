# SPDX-License-Identifier: AGPL-3.0-only
"""Build the real module, exercise its tests, archive binaries and exact source.
No signing credentials, network publishing or generated model sources are used.
"""
from pathlib import Path
import argparse, hashlib, io, json, os, platform, re, shutil, subprocess, tarfile, zipfile
ROOT = Path(__file__).resolve().parents[2]
NAME = 'Nessie'
LEGACY = True
SDK_REV = '744f7f974b471d0cc4f55874758da1ed91fc5f8f'
SDK_REPO = 'Nyan33/ayaori'

def run(*args, **kw):
    subprocess.run([str(x) for x in args], check=True, **kw)

def git(*args, cwd=ROOT):
    return subprocess.check_output(['git', *args], cwd=cwd).decode().strip()

def archive_tree(z, checkout, prefix, paths=()):
    # Git-tracked source only: never .git, local data, caches or signing keys.
    raw = subprocess.check_output(['git','-c','core.autocrlf='+str(platform.system()=='Windows').lower(),'archive','HEAD',*paths], cwd=checkout)
    with tarfile.open(fileobj=io.BytesIO(raw)) as t:
        for member in t:
            if member.isfile():
                z.writestr(prefix+'/'+member.name, t.extractfile(member).read())

def main():
    p=argparse.ArgumentParser(); p.add_argument('--target', required=True,
        choices=['linux-x86_64','windows-x86_64']); a=p.parse_args()
    os.chdir(ROOT)
    windows=platform.system()=='Windows'
    expected='windows-x86_64' if windows else 'linux-x86_64'
    if a.target != expected or platform.machine().lower() not in ('x86_64','amd64'):
        raise SystemExit('Native x86-64 build required; no relabelled binaries')
    sdk=ROOT/'.dependencies/sdk'
    if git('rev-parse','HEAD',cwd=sdk)!=SDK_REV: raise SystemExit('Wrong SDK revision')
    build=ROOT/'build'; install=ROOT/'.dependencies/sdk-prefix'
    args=['-A','x64'] if windows else []
    config=['-DCMAKE_BUILD_TYPE=Release', '-DBUILD_TESTING=ON']
    # No CRT DLL dependency in the native module. Editor deployment below includes Qt.
    if windows: config += ['-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded$<$<CONFIG:Debug>:Debug>']
    if LEGACY:
        run('cmake','-S','.', '-B',build,*args,*config, '-DAYAORI_SDK='+str(sdk/'native'))
    else:
        run('cmake','-S',sdk,'-B',ROOT/'.dependencies/sdk-build',*args,
            '-DCMAKE_BUILD_TYPE=Release','-DBUILD_TESTING=OFF','-DAY_BUILD_EXAMPLES=OFF',
            '-DCMAKE_INSTALL_PREFIX='+str(install))
        run('cmake','--build',ROOT/'.dependencies/sdk-build','--config','Release','--parallel','3')
        run('cmake','--install',ROOT/'.dependencies/sdk-build','--config','Release')
        qt=ROOT/'.dependencies/Qt/6.8.2/gcc_64'
        run('cmake','-S','.', '-B',build,*args,*config,'-DNOREF_PLUGIN=ON',
            '-DAyaoriSDK_DIR='+str(install/'lib/cmake/AyaoriSDK'),
            '-DNOREF_EDITOR='+('OFF' if windows else 'ON'),'-DCMAKE_PREFIX_PATH='+str(qt))
    run('cmake','--build',build,'--config','Release','--parallel','3')
    package=build/(NAME+'.ayplug') if LEGACY else build/'plugin'/(NAME+'.ayplug')
    descriptor=package/'manifest.json'
    manifest=json.loads(descriptor.read_text())
    # CMake file(WRITE) on Windows may use CRLF. ABI 1's strict loader
    # requires canonical LF bytes; retain every field and verify before use.
    raw=descriptor.read_bytes()
    canonical=(json.dumps(manifest,separators=(',',':'))+'\n').encode()
    if raw.replace(b'\r\n',b'\n') != canonical:
        raise SystemExit('Noncanonical package descriptor: '+repr(raw))
    if raw!=canonical: descriptor.write_bytes(canonical)
    print('Package descriptor:',repr(descriptor.read_bytes()),flush=True)

    module=package/manifest['module']
    actual=hashlib.sha256(module.read_bytes()).hexdigest()
    if manifest['target']!=a.target or manifest['sha256']!=actual:
        raise SystemExit('Target or module digest mismatch')
    if package.with_suffix('.ayplug.sha256').read_text().strip()!=actual:
        raise SystemExit('External build pin mismatch')
    run('ctest','--test-dir',build,'-C','Release','--output-on-failure','--no-tests=error')
    head=git('rev-parse','HEAD')
    version=re.search(r'project\('+re.escape(NAME)+r' VERSION ([0-9]+\.[0-9]+\.[0-9]+) LANGUAGES',(ROOT/'CMakeLists.txt').read_text()).group(1)
    dist=ROOT/'dist'/head; dist.mkdir(parents=True,exist_ok=True)
    stem=f'{NAME}-{version}-{a.target}.ayplug'
    output=dist/(stem+'.zip')
    metadata={'plugin':NAME,'plugin_version':version,'commit':head,'sdk_repository':SDK_REPO,
              'sdk_commit':SDK_REV,'target':a.target,'module_sha256':actual,
              'abi':manifest['abi'],'tests':'passed'}
    with zipfile.ZipFile(output,'w',zipfile.ZIP_DEFLATED) as z:
        for path in sorted(package.rglob('*')):
            if path.is_file(): z.write(path,path.relative_to(package.parent))
        z.write(package.with_suffix('.ayplug.sha256'),NAME+'.ayplug.sha256')
        z.writestr('BUILD.json',json.dumps(metadata,indent=2)+'\n')
        archive_tree(z,ROOT,'Source/'+ROOT.name)
        archive_tree(z,sdk,'Source/'+('ayaori-native-sdk' if LEGACY else 'ayaori-plugin-sdk'),
            ('native','LICENSE','engine.cpp','engine.hpp','automation.cpp','automation.hpp',
             'project.cpp','project.hpp') if LEGACY else ())
        z.writestr('INSTALL.txt',
            'Extract the entire archive. Keep the .ayplug directory intact.\n'
            'This is an Ayaori native module, not VST2/VST3. Select a host that supports ABI '+str(manifest['abi'])+'.\n'
            'Use the SHA-256 pin only after verifying the build source.\n'
            'Exact corresponding source and license notices are in Source/.\n'
            'Linux builds target Ubuntu 24.04 x86-64 or compatible newer systems.\n')
    for path in sorted(dist.glob('*.zip')):
        (dist/(path.name+'.sha256')).write_text(hashlib.sha256(path.read_bytes()).hexdigest()+'  '+path.name+'\n')
    print(json.dumps(metadata,indent=2))
if __name__=='__main__': main()
